/* .docx (Office Open XML) reader and writer: zip container via zlib, XML via expat. */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <strings.h>
#include <zlib.h>
#include <expat.h>
#include "doc.h"
#include "docx.h"
#include "filesave.h"
#include "gfx.h"

void text_copy(char *to, int cap, const char *s); /* zipio.c; its header would clash with the Buf here */

const char *font_names[4] = {"Calibri", "Times New Roman", "Arial", "Cambria"};
/* typefaces that files have named and we draw in one of the four above, so that saving can name them again. Kept for
 * the whole run: copied text may outlive its document */
#define MAXFACE 200
static char faces[MAXFACE][48];
static int nfaces;

static u16 face_keep(const char *name)
{
    if (!name[0] || strlen(name) >= sizeof faces[0]) return 0;
    for (int i = 0; i < 4; i++)
        if (!strcmp(name, font_names[i])) return 0;
    for (int i = 0; i < nfaces; i++)
        if (!strcmp(name, faces[i])) return i + 1;
    if (nfaces >= MAXFACE) return 0;
    snprintf(faces[nfaces], sizeof faces[0], "%s", name);
    return ++nfaces;
}


/* underlines other than single and double are kept by name and drawn as single */
static const char *const ulines[] = {
    "single",        "words",   "thick",        "dotted",     "dottedHeavy",     "dash", "dashedHeavy", "dashLong",
    "dashLongHeavy", "dotDash", "dashDotHeavy", "dotDotDash", "dashDotDotHeavy", "wave", "wavyHeavy",   "wavyDouble"};
static const char *const effect_names[4] = {"outline", "shadow", "emboss", "imprint"};
#define NULINES ((int)(sizeof ulines / sizeof ulines[0]))


/* a number from a file, kept small enough that sums with it cannot overflow */
static int whole(const char *s)
{
    long v = strtol(s, NULL, 10);
    return v > 100000000 ? 100000000 : v < -100000000 ? -100000000 : (int)v;
}

/* ================================================================== zip */
static u32 rd16(const u8 *p)
{
    return p[0] | (p[1] << 8);
}
static u32 rd32(const u8 *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24);
}

static u8 *file_read(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (*n <= 0 || *n > 48 * 1024 * 1024) {
        fclose(f);
        return NULL;
    }
    u8 *b = malloc(*n);
    if (b && fread(b, 1, *n, f) != (size_t)*n) {
        free(b);
        b = NULL;
    }
    fclose(f);
    return b;
}

/* Extract one entry; returns malloc'd buffer (NUL-terminated) or NULL. */
static u8 *zip_extract(const u8 *z, long zn, const char *name, long *outn)
{
    if (!z || zn < 22) return NULL;
    long e = zn - 22;
    while (e >= 0 && e > zn - 22 - 65536 && rd32(z + e) != 0x06054b50)
        e--;
    if (e < 0 || rd32(z + e) != 0x06054b50) return NULL;
    int count = rd16(z + e + 10);
    uint64_t cd =
        rd32(z + e + 16); /* unsigned 64-bit: a long is 32 bits on the Wii, where an offset >= 2 GiB went negative */
    for (int k = 0; k < count && cd + 46 <= (uint64_t)zn && rd32(z + cd) == 0x02014b50; k++) {
        int method = rd16(z + cd + 10);
        u32 csize = rd32(z + cd + 20), usize = rd32(z + cd + 24);
        int nl = rd16(z + cd + 28), xl = rd16(z + cd + 30), cl = rd16(z + cd + 32);
        u32 lho = rd32(z + cd + 42);
        if (cd + 46 + nl > (uint64_t)zn) break;
        if (nl == (int)strlen(name) && !memcmp(z + cd + 46, name, nl)) {
            if (zn < 0 || (uint64_t)lho + 30 > (uint64_t)zn || rd32(z + lho) != 0x04034b50) return NULL;
            uint64_t ds = (uint64_t)lho + 30 + rd16(z + lho + 26) + rd16(z + lho + 28);
            if (ds + (uint64_t)csize > (uint64_t)zn || usize > 64u * 1024 * 1024) return NULL;
            u8 *out = malloc(usize + 1);
            if (!out) return NULL;
            if (method == 0 && csize == usize)
                memcpy(out, z + ds, usize);
            else if (method == 8) {
                z_stream s;
                memset(&s, 0, sizeof s);
                if (inflateInit2(&s, -15) != Z_OK) {
                    free(out);
                    return NULL;
                }
                s.next_in = (Bytef *)(z + ds);
                s.avail_in = csize;
                s.next_out = out;
                s.avail_out = usize;
                int r = inflate(&s, Z_FINISH);
                uLong got = s.total_out;
                inflateEnd(&s);
                if (r != Z_STREAM_END) {
                    free(out);
                    return NULL;
                }
                usize = (u32)got; /* the stream can be shorter than the directory says: never return unwritten bytes */
            } else {
                free(out);
                return NULL;
            }
            out[usize] = 0;
            *outn = usize;
            return out;
        }
        cd += 46 + nl + xl + cl;
    }
    return NULL;
}

typedef struct {
    u8 *b;
    long n, cap;
    int bad;
} Buf;
static int buf_put(Buf *b, const void *d, long n)
{
    if (b->bad || n < 0 || b->n > LONG_MAX - n - 1) {
        b->bad = 1;
        return 0;
    }
    long need = b->n + n + 1;
    if (need > b->cap) {
        long nc = b->cap ? b->cap : 4096;
        while (nc < need) {
            if (nc > LONG_MAX / 2) {
                nc = LONG_MAX;
                break;
            }
            nc *= 2;
        }
        if (nc < need) {
            b->bad = 1;
            return 0;
        }
        u8 *p = realloc(b->b, nc);
        if (!p) {
            b->bad = 1;
            return 0;
        }
        b->b = p;
        b->cap = nc;
    }
    memcpy(b->b + b->n, d, n);
    b->n += n;
    b->b[b->n] = 0;
    return 1;
}
static void buf_s(Buf *b, const char *s)
{
    buf_put(b, s, strlen(s));
}
static void buf_esc(Buf *b, const char *s, int n)
{
    for (int i = 0; i < n; i++) {
        switch (s[i]) {
        case '&':
            buf_s(b, "&amp;");
            break;
        case '<':
            buf_s(b, "&lt;");
            break;
        case '>':
            buf_s(b, "&gt;");
            break;
        case '"':
            buf_s(b, "&quot;");
            break;
        default:
            buf_put(b, &s[i], 1);
        }
    }
}
static void buf_u8(Buf *b, u32 cp)
{
    char t[4];
    int n;
    if (cp < 0x80) {
        t[0] = cp;
        n = 1;
    } else if (cp < 0x800) {
        t[0] = 0xC0 | (cp >> 6);
        t[1] = 0x80 | (cp & 63);
        n = 2;
    } else if (cp < 0x10000) {
        t[0] = 0xE0 | (cp >> 12);
        t[1] = 0x80 | ((cp >> 6) & 63);
        t[2] = 0x80 | (cp & 63);
        n = 3;
    } else {
        t[0] = 0xF0 | (cp >> 18);
        t[1] = 0x80 | ((cp >> 12) & 63);
        t[2] = 0x80 | ((cp >> 6) & 63);
        t[3] = 0x80 | (cp & 63);
        n = 4;
    }
    buf_put(b, t, n);
}

typedef struct {
    char name[48];
    u32 crc, csize, usize, off;
    int method;
} ZEnt;

static void w16(Buf *b, u32 v)
{
    u8 t[2] = {v, v >> 8};
    buf_put(b, t, 2);
}
static void w32(Buf *b, u32 v)
{
    u8 t[4] = {v, v >> 8, v >> 16, v >> 24};
    buf_put(b, t, 4);
}

static int zip_add(Buf *out, ZEnt *ents, int *ne, const char *name, const void *data, long n)
{
    ZEnt *e = &ents[*ne];
    memset(e, 0, sizeof *e);
    snprintf(e->name, sizeof e->name, "%s", name);
    e->crc = crc32(0, data, n);
    e->usize = n;
    e->off = out->n;
    uLongf cap = compressBound(n) + 16;
    u8 *tmp = malloc(cap);
    if (!tmp) return 0;
    z_stream s;
    memset(&s, 0, sizeof s);
    if (deflateInit2(&s, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        free(tmp);
        return 0;
    }
    s.next_in = (Bytef *)data;
    s.avail_in = n;
    s.next_out = tmp;
    s.avail_out = cap;
    int r = deflate(&s, Z_FINISH);
    e->csize = s.total_out;
    e->method = 8;
    deflateEnd(&s);
    if (r != Z_STREAM_END) {
        free(tmp);
        return 0;
    }
    w32(out, 0x04034b50);
    w16(out, 20);
    w16(out, 0);
    w16(out, e->method);
    w16(out, 0);
    w16(out, 0x21);
    w32(out, e->crc);
    w32(out, e->csize);
    w32(out, e->usize);
    w16(out, strlen(e->name));
    w16(out, 0);
    buf_s(out, e->name);
    buf_put(out, tmp, e->csize);
    free(tmp);
    if (out->bad) return 0;
    (*ne)++;
    return 1;
}

static void zip_finish(Buf *out, ZEnt *ents, int ne)
{
    u32 cd = out->n;
    for (int i = 0; i < ne; i++) {
        ZEnt *e = &ents[i];
        w32(out, 0x02014b50);
        w16(out, 20);
        w16(out, 20);
        w16(out, 0);
        w16(out, e->method);
        w16(out, 0);
        w16(out, 0x21);
        w32(out, e->crc);
        w32(out, e->csize);
        w32(out, e->usize);
        w16(out, strlen(e->name));
        w16(out, 0);
        w16(out, 0);
        w16(out, 0);
        w16(out, 0);
        w32(out, 0);
        w32(out, e->off);
        buf_s(out, e->name);
    }
    u32 cdn = out->n - cd;
    w32(out, 0x06054b50);
    w16(out, 0);
    w16(out, 0);
    w16(out, ne);
    w16(out, ne);
    w32(out, cdn);
    w32(out, cd);
    w16(out, 0);
}

/* ================================================================= reader */
typedef struct {
    int in_body, in_ppr, in_rpr, in_r, in_t, in_tbl;
    int cropping;  /* 1 + the picture just read, for the crop that follows it */
    char alt[200]; /* the description met ahead of the picture it belongs to */
    int in_tabs;   /* inside a paragraph's list of tab stops */
    TabSet stops;
    const char *footxml, *endxml;
    const char *styles; /* styles.xml, for the tab stops a style sets */
    int first_para, cell_idx;
    int dropped;          /* the paragraph just read was a drop cap: the next one continues it */
    int head_row;         /* this table row asked to be repeated */
    int row_high, valign; /* its least height; where the cell being read puts its text: 1 middle, 2 foot */
    int span, vmerged;    /* of the cell being read */
    int in_tcpr;
    u16 grid[32];
    int ngrid;
    u32 cellrgb;
    int row_new, cell_pars;
    u8 bold_head[3]; /* the file's heading styles are bold */
    Fmt base, rf;
    Fmt dflt; /* the typeface and size the document gives text that names none */
    u8 link;  /* the hyperlink being read */
    int style, align, list, pbbefore, pbdr, hr, keep, rind;
    int sp_before, sp_after; /* the paragraph's own, in twentieths of a point; -1 is what the style says */
    u32 shade;
    int depth_skip;                        /* inside w:instrText / drawing etc. */
    int field, nest, in_instr, collecting; /* the field whose result is being read */
    char instr[160];
    const char *numxml; /* word/numbering.xml, for bullet vs. numbered lists */
    Buf text;
    const u8 *zip; /* the whole file, for the pictures in it */
    long zipn;
    const char *rels; /* word/_rels/document.xml.rels */
    long ext_cx, ext_cy;
    /* equations, which are laid out here as one line of ordinary characters */
    int math_at[8], math_depth;
    Buf sect; /* and a section break within the text */
    Buf sdt;  /* what a fill-in box within a line says about itself */
    int sdt_depth, sdt_ready, sdt_on, in_line;
    struct {
        int from, to;
        u16 box;
    } boxed[256]; /* put on the paragraphs once all is read: a new line takes the box of the one before */
    int nboxed;
    int ins, del; /* the tracked change being read, in doc_revs */
    struct {
        int para;
        u16 rev;
    } ends[512]; /* changes to the breaks, put on their lines once all is read */
    int nends, first_read;
    int box, box_nest, box_from; /* the content box round the paragraphs being read, and where they start */
    int sect_depth, sect_done;
    struct {
        int para;
        u16 id;
    } breaks[256]; /* put on their lines once all is read: a new line at the end would take a break along */
    int nbreaks;
    Buf omml; /* the equation being read, as written */
    int omml_depth, omml_p, omml_i;
    char mark[200]; /* bookmarks begun, for the paragraph that ends next */
} RS;

static void math_part(RS *s, const char *el, int opening);
static void note_words(const char *notes, const char *tag, int id, Buf *out);
static void list_feet(Buf *b);

static void add_stop(TabSet *t, const char *kind, const char *pos, const char *lead)
{
    int tw = pos ? atoi(pos) : 0;
    if (!kind || tw <= 0 || tw >= 32000) return;
    if (!strcmp(kind, "clear")) { /* takes away one the style set */
        for (int i = 0; i < t->n; i++)
            if (t->pos[i] == tw) {
                t->n--;
                for (int k = i; k < t->n; k++)
                    t->pos[k] = t->pos[k + 1], t->kind[k] = t->kind[k + 1], t->lead[k] = t->lead[k + 1];
                break;
            }
        return;
    }
    if (t->n >= MAXSTOPS) return;
    t->pos[t->n] = tw;
    t->kind[t->n] = !strcmp(kind, "center")                          ? TAB_CENTER
                    : !strcmp(kind, "right") || !strcmp(kind, "end") ? TAB_RIGHT
                    : !strcmp(kind, "decimal")                       ? TAB_DECIMAL
                                                                     : TAB_LEFT;
    t->lead[t->n] = !lead || !strcmp(lead, "none") ? 0
                    : !strcmp(lead, "hyphen")      ? 2
                    : !strcmp(lead, "underscore")  ? 3
                                                   : 1;
    t->n++;
}

/* the value of name="..." inside the tag running from tag to end */
static const char *tag_value(const char *tag, const char *end, const char *name, char *out, int size)
{
    const char *at = strstr(tag, name);
    if (!at || at >= end) return NULL;
    at += strlen(name);
    int n = 0;
    while (at < end && *at != '"' && n < size - 1)
        out[n++] = *at++;
    out[n] = 0;
    return out;
}

/* the tab stops a named style gives its paragraphs, after those of the style it is based on */
static void style_stops(const char *styles, const char *id, TabSet *t, int depth)
{
    char find[100];
    if (!styles || depth > 8 || strlen(id) > 60) return;
    snprintf(find, sizeof find, "w:styleId=\"%s\"", id);
    const char *at = strstr(styles, find), *end = at ? strstr(at, "</w:style>") : NULL;
    if (!end) return;
    const char *based = strstr(at, "<w:basedOn w:val=\"");
    if (based && based < end) {
        char up[64];
        if (tag_value(based, end, "w:val=\"", up, sizeof up)) style_stops(styles, up, t, depth + 1);
    }
    for (const char *q = at; (q = strstr(q, "<w:tab ")) && q < end; q++) {
        const char *close = strchr(q, '>');
        char k[16], v[16], l[16];
        if (!close || close > end) break;
        add_stop(t, tag_value(q, close, "w:val=\"", k, sizeof k), tag_value(q, close, "w:pos=\"", v, sizeof v),
                 tag_value(q, close, "w:leader=\"", l, sizeof l));
    }
}

static const char *attr(const char **a, const char *name)
{
    for (; a && a[0]; a += 2)
        if (!strcmp(a[0], name)) return a[1];
    return NULL;
}

static int font_id(const char *n)
{
    if (!n) return 0;
    char l[64];
    int i;
    for (i = 0; n[i] && i < 63; i++)
        l[i] = (n[i] >= 'A' && n[i] <= 'Z') ? n[i] + 32 : n[i];
    l[i] = 0;
    if (strstr(l, "times")) return 1;
    if (strstr(l, "cambria") || strstr(l, "georgia") || strstr(l, "garamond") || strstr(l, "palatino") ||
        strstr(l, "book") || strstr(l, "tinos") || (strstr(l, "serif") && !strstr(l, "sans")))
        return 3;
    if (strstr(l, "arial") || strstr(l, "helvet") || strstr(l, "arimo") || strstr(l, "liberation sans") ||
        strstr(l, "verdana") || strstr(l, "tahoma"))
        return 2;
    return 0;
}

/* the value of one attribute of the first such element between from and end */
static int xml_value(const char *from, const char *end, const char *el, const char *name, char *out, int cap)
{
    const char *e = from ? strstr(from, el) : NULL;
    if (!e || (end && e >= end)) return 0;
    const char *close = strchr(e, '>'), *v = strstr(e, name);
    if (!close || !v || v > close) return 0;
    v += strlen(name);
    const char *q = strchr(v, '"');
    if (!q || q - v >= cap) return 0;
    memcpy(out, v, q - v);
    out[q - v] = 0;
    return 1;
}

/* what the document's defaults and then its Normal style say about the typeface and size of ordinary text */
static void read_default(const char *styles, const char *theme, Fmt *f)
{
    if (!styles) return;
    const char *from[2], *end[2];
    from[0] = strstr(styles, "<w:rPrDefault");
    end[0] = from[0] ? strstr(from[0], "</w:rPrDefault>") : NULL;
    from[1] = strstr(styles, "w:styleId=\"Normal\"");
    end[1] = from[1] ? strstr(from[1], "</w:style>") : NULL;
    for (int k = 0; k < 2; k++) {
        char v[64];
        if (!from[k] || !end[k]) continue;
        if (xml_value(from[k], end[k], "<w:sz ", "w:val=\"", v, sizeof v)) {
            int n = atoi(v);
            if (n >= 8 && n <= 192) f->size2 = n;
        }
        int got = xml_value(from[k], end[k], "<w:rFonts", "w:ascii=\"", v, sizeof v);
        char how[24];
        if (!got && theme && xml_value(from[k], end[k], "<w:rFonts", "w:asciiTheme=\"", how, sizeof how)) {
            const char *set = strstr(theme, strncmp(how, "major", 5) ? "<a:minorFont" : "<a:majorFont");
            got = xml_value(set, NULL, "<a:latin", "typeface=\"", v, sizeof v) && v[0] && !strchr(v, '&');
        }
        if (got && !strchr(v, '&')) f->font = font_id(v), f->face = face_keep(v);
    }
}

/* 1 = bullet, 2 = numbered, for a w:numId; 1 when unknown. */
static int num_kind(const char *nx, const char *id)
{
    char key[64], abs[16];
    if (!nx || !id || strlen(id) > 12) return 1;
    snprintf(key, sizeof key, "<w:num w:numId=\"%s\"", id);
    const char *p = strstr(nx, key);
    if (!p) return 1;
    p = strstr(p, "<w:abstractNumId w:val=\"");
    if (!p) return 1;
    p += strlen("<w:abstractNumId w:val=\"");
    int i = 0;
    while (*p && *p != '"' && i < 15)
        abs[i++] = *p++;
    abs[i] = 0;
    snprintf(key, sizeof key, "<w:abstractNum w:abstractNumId=\"%s\"", abs);
    p = strstr(nx, key);
    if (!p) return 1;
    const char *end = strstr(p, "</w:abstractNum>");
    p = strstr(p, "<w:numFmt w:val=\"");
    if (!p || (end && p > end)) return 1;
    p += strlen("<w:numFmt w:val=\"");
    return strncmp(p, "bullet", 6) ? 2 : 1;
}

/* things said about the letters that are of no use here, each run's together as written */
#define MAXEXTRA 1000
static char extras[MAXEXTRA][240];
static int nextras;

static u16 extra_add(u16 had, const char *el, const char **a)
{
    char all[240];
    snprintf(all, sizeof all, "%s", had && had <= nextras ? extras[had - 1] : "");
    size_t n = strlen(all);
    n += snprintf(all + n, sizeof all - n, "<%s", el);
    for (int k = 0; a[k] && n < sizeof all; k += 2)
        if (!strncmp(a[k], "w:", 2) && !strpbrk(a[k + 1], "<>&\""))
            n += snprintf(all + n, sizeof all - n, " %s=\"%s\"", a[k], a[k + 1]);
    if (n < sizeof all) n += snprintf(all + n, sizeof all - n, "/>");
    if (n >= sizeof all) return had; /* all or nothing */
    for (int i = 0; i < nextras; i++)
        if (!strcmp(extras[i], all)) return i + 1;
    if (nextras >= MAXEXTRA) return had;
    strcpy(extras[nextras], all);
    return ++nextras;
}

/* one of them, in the place the file format wants it */
static void put_extra(Buf *b, u16 id, const char *name)
{
    if (!id || id > nextras) return;
    char find[24];
    snprintf(find, sizeof find, "<w:%s", name);
    for (const char *at = extras[id - 1]; (at = strstr(at, find)) != NULL; at++) {
        char after = at[strlen(find)];
        if (after != ' ' && after != '/') continue;
        const char *end = strchr(at, '>');
        if (end) buf_put(b, at, end - at + 1);
        return;
    }
}

/* the language settings of runs, as the attributes of their w:lang */
#define MAXLANG 64
static char langs[MAXLANG][96];
static int nlangs;

static u16 lang_keep(const char **at)
{
    char t[96] = "";
    static const char *const name[3] = {"w:val", "w:eastAsia", "w:bidi"};
    for (int k = 0; k < 3; k++) {
        const char *v = attr(at, name[k]);
        /* a language tag is letters, digits and hyphens: anything else is not worth escaping */
        if (!v || !v[0] || strlen(v) > 20 ||
            strspn(v, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != strlen(v))
            continue;
        size_t n = strlen(t);
        snprintf(t + n, sizeof t - n, " %s=\"%s\"", name[k], v);
    }
    if (!t[0]) return 0;
    for (int i = 0; i < nlangs; i++)
        if (!strcmp(t, langs[i])) return i + 1;
    if (nlangs >= MAXLANG) return 0;
    snprintf(langs[nlangs], sizeof langs[0], "%s", t);
    return ++nlangs;
}

static int onoff(const char **a)
{
    const char *v = attr(a, "w:val");
    return !(v && (!strcmp(v, "0") || !strcmp(v, "false") || !strcmp(v, "off") || !strcmp(v, "none")));
}

/* the address an outside link's relationship gives, as its number; 0 for a place within the document */
static int load_link(RS *s, const char *rid)
{
    char key[64], url[1024];
    if (!s->rels || !rid || strlen(rid) > 48) return 0;
    snprintf(key, sizeof key, "Id=\"%s\"", rid);
    const char *at = strstr(s->rels, key);
    if (!at) return 0;
    const char *open = at;
    while (open > s->rels && *open != '<')
        open--;
    const char *close = strchr(at, '>'), *t = strstr(open, "Target=\""), *out = strstr(open, "External");
    if (!close || !t || t > close || !out || out > close) return 0;
    int n = 0;
    for (t += 8; *t && *t != '"' && n < (int)sizeof url - 1;) {
        static const struct {
            const char *code;
            char c;
        } ent[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
        int k = 0;
        while (k < 5 && strncmp(t, ent[k].code, strlen(ent[k].code)))
            k++;
        url[n++] = k < 5 ? ent[k].c : *t;
        t += k < 5 ? strlen(ent[k].code) : 1;
    }
    url[n] = 0;
    return link_add(url);
}

/* the picture that relationship points at, put into the document */
static void load_pic(RS *s, const char *rid)
{
    char key[64];
    if (!s->rels || !rid || strlen(rid) > 48) return;
    snprintf(key, sizeof key, "Id=\"%s\"", rid);
    const char *at = strstr(s->rels, key);
    if (!at) return;
    const char *open = at;
    while (open > s->rels && *open != '<')
        open--;
    const char *close = strchr(at, '>'), *t = strstr(open, "Target=\"");
    if (!close || !t || t > close) return;
    t += 8;
    char name[200] = "word/";
    int n = 5;
    if (*t == '/') t++, n = 0;
    while (*t && *t != '"' && n < (int)sizeof name - 1)
        name[n++] = *t++;
    name[n] = 0;
    long len = 0;
    u8 *data = zip_extract(s->zip, s->zipn, name, &len);
    if (!data) return;
    if (len < 8 || (data[0] != 0x89 && data[0] != 0xFF)) { /* only PNG and JPEG can be shown */
        free(data);
        return;
    }
    int pic = pic_add(data, len);
    if (!pic) return;
    float w = s->ext_cx > 0 ? s->ext_cx / 12700.0f : 200, h = s->ext_cy > 0 ? s->ext_cy / 12700.0f : 150;
    Para *p = &D.p[caret.p];
    if (p->len || p->pic) {
        ed_newline();
        p = &D.p[caret.p];
        p->align = D.p[caret.p - 1].align;
    }
    memset(p->crop, 0, sizeof p->crop);
    p->pic = pic;
    p->pw = w;
    p->ph = h;
    p->list = 0;
    p->dirty = 1;
}

/* comments.xml is read first; the body then refers to them by id */
static struct {
    int id;
    char text[NOTELEN], author[AUTHORLEN];
} got[MAXNOTES];
static int ngot, got_in_t, got_open;

static void XMLCALL note_start(void *ud, const char *el, const char **a)
{
    (void)ud;
    if (!strcmp(el, "w:comment") && ngot < MAXNOTES) {
        const char *id = attr(a, "w:id");
        got[ngot].id = id ? whole(id) : -1;
        got[ngot].text[0] = 0;
        const char *who = attr(a, "w:author");
        snprintf(got[ngot].author, AUTHORLEN, "%s", who && strcmp(who, "WiiWord") ? who : "");
        got_open = 1;
    } else if (!strcmp(el, "w:t"))
        got_in_t = 1;
    else if (!strcmp(el, "w:p") && got_open && got[ngot].text[0])
        strncat(got[ngot].text, " ", NOTELEN - 1 - strlen(got[ngot].text));
}
static void XMLCALL note_end(void *ud, const char *el)
{
    (void)ud;
    if (!strcmp(el, "w:t"))
        got_in_t = 0;
    else if (!strcmp(el, "w:comment") && got_open)
        ngot++, got_open = 0;
}
static void XMLCALL note_chars(void *ud, const char *t, int n)
{
    (void)ud;
    if (!got_in_t || !got_open) return;
    int have = (int)strlen(got[ngot].text), room = NOTELEN - 1 - have;
    if (n > room) { /* cut between characters, not inside one */
        n = room;
        while (n > 0 && ((u8)t[n] & 0xC0) == 0x80)
            n--;
    }
    memcpy(got[ngot].text + have, t, n);
    got[ngot].text[have + n] = 0;
}
static void read_notes(const u8 *z, long zn)
{
    ngot = got_in_t = got_open = 0;
    long n = 0;
    u8 *x = zip_extract(z, zn, "word/comments.xml", &n);
    XML_Parser p = x ? XML_ParserCreate(NULL) : NULL;
    if (p) {
        XML_SetElementHandler(p, note_start, note_end);
        XML_SetCharacterDataHandler(p, note_chars);
        XML_Parse(p, (const char *)x, (int)n, 1);
        XML_ParserFree(p);
    }
    free(x);
}
/* a paragraph with several comments keeps them all in one */
static void take_note(int id)
{
    for (int i = 0; i < ngot; i++) {
        if (got[i].id != id) continue;
        char both[NOTELEN * 2];
        u8 had = D.p[caret.p].note;
        snprintf(both, sizeof both, "%s%s%s", had ? doc_notes[had - 1] : "", had ? " / " : "", got[i].text);
        u8 slot = doc_note_add(both);
        if (slot) {
            memcpy(doc_authors[slot - 1], had ? doc_authors[had - 1] : got[i].author, AUTHORLEN);
            D.p[caret.p].note = slot;
        }
        return;
    }
}

/* the text of every run in a header or footer part */
static void part_text(const char *xml, char *out, int cap)
{
    static const struct {
        const char *name;
        char c;
    } ent[5] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
    int len = 0;
    for (const char *c = strstr(xml, "<w:t"); c; c = strstr(c, "<w:t")) {
        c += 4;
        if (*c != '>' && *c != ' ') continue;
        c = strchr(c, '>');
        if (!c) break;
        if (c[-1] == '/') continue;
        for (c++; *c && *c != '<' && len < cap - 1;) {
            int k = 0;
            while (k < 5 && strncmp(c, ent[k].name, strlen(ent[k].name)))
                k++;
            if (k < 5)
                out[len++] = ent[k].c, c += strlen(ent[k].name);
            else
                out[len++] = *c++;
        }
    }
    out[len] = 0;
}

static u8 mark_done[4001]; /* bookmarks already written: a name may only be once in a file */
static int mark_ids;

/* The fields kept: ones whose result Word can work out again from the document by itself. A cross-reference is
 * only written where its bookmark is, since without it Word would put an error message there */
#define MAXFIELD 3000
static char fields[MAXFIELD][160];
static int nfields;

/* Equations are shown as a line of text. Each is also kept as written, and goes back that way while its line is
 * still what was made of it */
#define MAXEQ 1000
static struct {
    char *xml;
    u32 *text;
    int len;
} eqs[MAXEQ];
static int neqs;

static int eq_keep(const char *xml, const u32 *text, int len)
{
    char id[16];
    int e = 0;
    while (e < neqs && (strcmp(eqs[e].xml, xml) || eqs[e].len != len || memcmp(eqs[e].text, text, len * 4)))
        e++;
    if (e == neqs) {
        if (neqs >= MAXEQ || nfields >= MAXFIELD) return 0;
        eqs[e].xml = strdup(xml);
        eqs[e].text = malloc(len * 4);
        if (!eqs[e].xml || !eqs[e].text) return 0;
        memcpy(eqs[e].text, text, len * 4);
        eqs[e].len = len;
        neqs++;
    }
    snprintf(id, sizeof id, "\001%d", e);
    for (int k = 0; k < nfields; k++)
        if (!strcmp(fields[k], id)) return k + 1;
    if (nfields >= MAXFIELD) return 0;
    strcpy(fields[nfields], id);
    return ++nfields;
}

/* the equation a field stands for, or -1 */
static int field_eq(int field)
{
    if (field < 1 || field > nfields || fields[field - 1][0] != 1) return -1;
    int e = atoi(fields[field - 1] + 1);
    return e >= 0 && e < neqs ? e : -1;
}

/* The settings of a section that ends part way through a document, kept as written */
#define MAXSECT 1000
static char *sects[MAXSECT];
static int nsects;

static u16 sect_keep(const char *xml)
{
    for (int i = 0; i < nsects; i++)
        if (!strcmp(sects[i], xml)) return i + 1;
    if (nsects >= MAXSECT || !(sects[nsects] = strdup(xml))) return 0;
    return ++nsects;
}

/* Content boxes that hold whole paragraphs, such as a cover page or a list of contents: their settings as read */
#define MAXBOX 500
static char *boxes[MAXBOX];
static int nboxes;

static u16 box_keep(const char *xml)
{
    for (int i = 0; i < nboxes; i++)
        if (!strcmp(boxes[i], xml)) return i + 1;
    if (nboxes >= MAXBOX || !(boxes[nboxes] = strdup(xml))) return 0;
    return ++nboxes;
}

/* The headers and footers of sections that end part way through, each kept as the part it was */
#define MAXHPART 100
#define MAXHPIC  4
static struct {
    u8 footer, npic;
    char *xml;
    char *was, *rels; /* its own relationships as read, and as they are to be written; NULL with none */
    struct {
        u8 *data;
        long n;
        char name[24];
    } pic[MAXHPIC];
} hparts[MAXHPART];
static int nhparts;

/* the part a relationship of the document names, as its path in the zip */
static int part_of(const char *rels, const char *rid, char *name, int size)
{
    char key[64];
    if (!rels || !rid || strlen(rid) > 48) return 0;
    snprintf(key, sizeof key, "Id=\"%s\"", rid);
    const char *at = strstr(rels, key);
    if (!at) return 0;
    const char *open = at;
    while (open > rels && *open != '<')
        open--;
    const char *close = strchr(at, '>'), *t = strstr(open, "Target=\"");
    if (!close || !t || t > close) return 0;
    t += 8;
    int n = snprintf(name, size, "%s", *t == '/' ? "" : "word/");
    if (*t == '/') t++;
    while (*t && *t != '"' && n < size - 1)
        name[n++] = *t++;
    name[n] = 0;
    return 1;
}

/* the value of an attribute within one relationship, "" without it */
static void rel_value(const char *at, const char *end, const char *name, char *out, int size)
{
    out[0] = 0;
    const char *v = strstr(at, name);
    if (!v || v > end) return;
    v += strlen(name);
    int n = 0;
    while (*v && *v != '"' && n < size - 1)
        out[n++] = *v++;
    out[n] = 0;
}

/* A part's own relationships, for part number k: links are kept as they are, pictures are taken along under
 * names of their own. 0 if it names anything else, which could not be carried */
static int part_rels(int k, const char *was, const u8 *z, long zn)
{
    Buf out = {0};
    buf_s(&out, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
                "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">");
    int ok = 1;
    static long held; /* of pictures kept this way, all told */
    for (const char *at = was; ok && (at = strstr(at, "<Relationship ")) != NULL; at++) {
        const char *end = strchr(at, '>');
        char id[64], type[160], target[1024], mode[16];
        if (!end) break;
        rel_value(at, end, " Id=\"", id, sizeof id);
        rel_value(at, end, " Type=\"", type, sizeof type);
        rel_value(at, end, " Target=\"", target, sizeof target);
        rel_value(at, end, " TargetMode=\"", mode, sizeof mode);
        if (!strcmp(mode, "External")) { /* the values are still escaped, as they were */
            {
                char line[400];
                snprintf(line, sizeof line, "<Relationship Id=\"%s\" Type=\"%s\" TargetMode=\"External\" Target=\"", id,
                         type);
                buf_s(&out, line);
            }
            buf_s(&out, target);
            buf_s(&out, "\"/>");
            continue;
        }
        const char *dot = strrchr(target, '.');
        int j = hparts[k].npic;
        static const char *const kinds[] = {"png", "jpg", "jpeg", "gif", "emf", "wmf", "tif", "tiff"};
        int kind = 0;
        while (kind < 8 && (!dot || strcasecmp(dot + 1, kinds[kind])))
            kind++;
        ok = kind < 8 && strstr(type, "/image") && j < MAXHPIC;
        if (!ok) break;
        char name[1100];
        snprintf(name, sizeof name, "%s%s", *target == '/' ? "" : "word/", *target == '/' ? target + 1 : target);
        long n = 0;
        u8 *data = zip_extract(z, zn, name, &n);
        ok = data && n > 0 && held + n < 4 * 1024 * 1024;
        if (!ok) {
            free(data);
            break;
        }
        held += n;
        hparts[k].pic[j].data = data;
        hparts[k].pic[j].n = n;
        snprintf(hparts[k].pic[j].name, sizeof hparts[k].pic[j].name, "sec%d_%d.%s", k, j, kinds[kind]);
        {
            char line[400];
            snprintf(line, sizeof line, "<Relationship Id=\"%s\" Type=\"%s\" Target=\"media/%s\"/>", id, type,
                     hparts[k].pic[j].name);
            buf_s(&out, line);
        }
        hparts[k].npic++;
    }
    buf_s(&out, "</Relationships>");
    if (ok && !out.bad) {
        hparts[k].rels = (char *)out.b;
        return 1;
    }
    free(out.b);
    while (hparts[k].npic > 0) {
        int j = --hparts[k].npic;
        held -= hparts[k].pic[j].n;
        free(hparts[k].pic[j].data);
    }
    return 0;
}

/* whether something kept to be written back is XML that can be read: a damaged part would spoil the file */
static int well_formed(const void *data, long n)
{
    XML_Parser p = XML_ParserCreate(NULL);
    int ok = p && XML_Parse(p, data, (int)n, 1) != XML_STATUS_ERROR;
    if (p) XML_ParserFree(p);
    return ok;
}

/* a reference written again to name the kept copy */
static void sect_ref(Buf *b, const char *rels, const u8 *z, long zn, const char *el, const char **a)
{
    char name[200], own[240], x[160];
    if (!part_of(rels, attr(a, "r:id"), name, sizeof name)) return;
    long len = 0, rn = 0;
    u8 *data = zip_extract(z, zn, name, &len);
    if (!data) return;
    const char *base = strrchr(name, '/');
    base = base ? base + 1 : name;
    snprintf(own, sizeof own, "%.*s_rels/%s.rels", (int)(base - name), name, base);
    int needs = strstr((char *)data, "r:id=") || strstr((char *)data, "r:embed=");
    u8 *was = needs ? zip_extract(z, zn, own, &rn) : NULL;
    int footer = !strcmp(el, "w:footerReference");
    if (len > 0 && len < 100000 && well_formed(data, len) && (!needs || (was && rn < 100000 && well_formed(was, rn)))) {
        int k = 0;
        while (k < nhparts && (hparts[k].footer != footer || strcmp(hparts[k].xml, (char *)data) ||
                               strcmp(hparts[k].was ? hparts[k].was : "", was ? (char *)was : "")))
            k++;
        if (k == nhparts && nhparts < MAXHPART) {
            memset(&hparts[k], 0, sizeof hparts[k]);
            if ((hparts[k].xml = strdup((char *)data)) != NULL &&
                (!was || ((hparts[k].was = strdup((char *)was)) != NULL && part_rels(k, (char *)was, z, zn)))) {
                hparts[k].footer = (u8)footer;
                nhparts++;
            } else {
                free(hparts[k].xml);
                free(hparts[k].was);
            }
        }
        const char *type = attr(a, "w:type");
        if (k < nhparts) {
            snprintf(x, sizeof x, "<%s w:type=\"%s\" r:id=\"rSec%d\"></%s>", el,
                     type && !strcmp(type, "first")  ? "first"
                     : type && !strcmp(type, "even") ? "even"
                                                     : "default",
                     k, el);
            buf_s(b, x);
        }
    }
    free(data);
    free(was);
}

/* what of a section's settings is written as it was read; the references are written by sect_ref */
static int sect_wants(const char *el)
{
    return !strncmp(el, "w:", 2) && strcmp(el, "w:headerReference") && strcmp(el, "w:footerReference") &&
           strcmp(el, "w:printerSettings") && strcmp(el, "w:sectPrChange");
}

/* the part the last section's ordinary header or footer is in */
static const char *default_part(const char *sect, const u8 *rels, const char *tag, const char *usual)
{
    static char name[200];
    for (const char *at = sect; (at = strstr(at, tag)) != NULL; at++) {
        const char *end = strchr(at, '>'), *type = strstr(at, "w:type=\"default\""), *id = strstr(at, "r:id=\"");
        if (!end || !type || type > end || !id || id > end) continue;
        char rid[52];
        snprintf(rid, sizeof rid, "%.*s", (int)strcspn(id + 6, "\""), id + 6);
        if (part_of((const char *)rels, rid, name, sizeof name)) return name;
    }
    return usual;
}

static void sect_tag(Buf *b, const char *el, const char **a)
{
    buf_s(b, "<");
    buf_s(b, el);
    for (int k = 0; a[k]; k += 2) {
        if (strncmp(a[k], "w:", 2)) continue;
        buf_s(b, " ");
        buf_s(b, a[k]);
        buf_s(b, "=\"");
        buf_esc(b, a[k + 1], strlen(a[k + 1]));
        buf_s(b, "\"");
    }
    buf_s(b, ">");
}

/* Fill-in boxes and tick boxes. Their words are ordinary ones here; what makes them a box is kept beside */
#define MAXSDT 1000
static char *sdts[MAXSDT];
static int nsdts;

static int sdt_keep(const char *xml)
{
    char id[16];
    int k = 0;
    while (k < nsdts && strcmp(sdts[k], xml))
        k++;
    if (k == nsdts) {
        if (nsdts >= MAXSDT || nfields >= MAXFIELD || !(sdts[nsdts] = strdup(xml))) return 0;
        nsdts++;
    }
    snprintf(id, sizeof id, "\002%d", k);
    for (int f = 0; f < nfields; f++)
        if (!strcmp(fields[f], id)) return f + 1;
    if (nfields >= MAXFIELD) return 0;
    strcpy(fields[nfields], id);
    return ++nfields;
}

/* the start and end of what a field's number stands for around its runs */
static void open_field(Buf *b, int field)
{
    if (fields[field - 1][0] == 2) {
        int k = atoi(fields[field - 1] + 1);
        buf_s(b, k >= 0 && k < nsdts ? sdts[k] : "<w:sdt><w:sdtPr></w:sdtPr>");
        buf_s(b, "<w:sdtContent>");
    } else {
        buf_s(b, "<w:fldSimple w:instr=\"");
        buf_esc(b, fields[field - 1], strlen(fields[field - 1]));
        buf_s(b, "\">");
    }
}

static void close_field(Buf *b, int field)
{
    buf_s(b, field > 0 && field <= nfields && fields[field - 1][0] == 2 ? "</w:sdtContent></w:sdt>" : "</w:fldSimple>");
}

int docx_starts_page(int para)
{
    if (para <= 0 || para >= D.n || !D.p[para - 1].sect) return 0;
    for (int i = para; i < D.n; i++) /* how a section begins is said at its end */
        if (D.p[i].sect && D.p[i].sect <= nsects)
            return !strstr(sects[D.p[i].sect - 1], "<w:type w:val=\"continuous\"");
    return !PG.runs_on;
}

const char *docx_section_running(int end_para, int footer)
{
    int i = end_para;
    const char *tag = footer ? "<w:footerReference w:type=\"default\" r:id=\"rSec"
                             : "<w:headerReference w:type=\"default\" r:id=\"rSec";
    for (; i >= 0; i--) { /* a section without one carries on with the one before it */
        if (!D.p[i].sect || D.p[i].sect > nsects) continue;
        const char *at = strstr(sects[D.p[i].sect - 1], tag);
        if (!at) continue;
        int k = atoi(at + strlen(tag));
        static char words[2][256];
        if (k < 0 || k >= nhparts || strstr(hparts[k].xml, "PAGE")) return ""; /* the page number is drawn apart */
        part_text(hparts[k].xml, words[footer], sizeof words[footer]);
        return words[footer];
    }
    return "";
}

const char *docx_running(int page, int footer)
{
    const char *last = footer ? PG.footer : PG.header;
    if (!nhparts) return last;
    int i = 0;
    while (i < D.n &&
           (!D.p[i].nln || (int)(D.p[i].ln[D.p[i].nln - 1].absy / (PG.h + PAGE_GAP)) < page)) /* up to this page */
        i++;
    while (i < D.n && !D.p[i].sect) /* the break that closes the section the page is in */
        i++;
    if (i >= D.n) {
        if (*last) return last;
        i = D.n - 1; /* the last section, with none of its own, goes on with the one before */
    }
    return docx_section_running(i, footer);
}

int docx_section_of(int para)
{
    for (int i = para < 0 ? 0 : para; i < D.n; i++)
        if (D.p[i].sect && D.p[i].sect <= nsects) return i;
    return -1;
}

int docx_set_running(int end_para, int footer, const char *text)
{
    if (end_para < 0 || end_para >= D.n || !D.p[end_para].sect || D.p[end_para].sect > nsects) return 0;
    const char *tag = footer ? "ftr" : "hdr", *ref = footer ? "footerReference" : "headerReference";
    Buf part = {0}, out = {0};
    buf_s(&part, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<w:");
    buf_s(&part, tag);
    buf_s(&part, " xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
                 "<w:p><w:pPr><w:jc w:val=\"center\"/></w:pPr><w:r><w:t xml:space=\"preserve\">");
    buf_esc(&part, text, strlen(text));
    buf_s(&part, "</w:t></w:r></w:p></w:");
    buf_s(&part, tag);
    buf_s(&part, ">");
    int k = 0;
    while (!part.bad && k < nhparts &&
           (hparts[k].footer != footer || hparts[k].rels || strcmp(hparts[k].xml, (char *)part.b)))
        k++;
    if (!part.bad && k == nhparts && nhparts < MAXHPART) {
        memset(&hparts[k], 0, sizeof hparts[k]);
        if ((hparts[k].xml = strdup((char *)part.b)) != NULL) hparts[k].footer = (u8)footer, nhparts++;
    }
    int ok = 0;
    const char *was = sects[D.p[end_para].sect - 1];
    if (k < nhparts) {
        char mine[120], old[80];
        snprintf(mine, sizeof mine, "<w:%s w:type=\"default\" r:id=\"rSec%d\"></w:%s>", ref, k, ref);
        snprintf(old, sizeof old, "<w:%s w:type=\"default\"", ref);
        /* in place of the reference it had, or else first within the settings, where references belong */
        const char *at = strstr(was, old), *rest = NULL;
        if (at) {
            char close[32];
            snprintf(close, sizeof close, "</w:%s>", ref);
            const char *end = strstr(at, close);
            rest = end ? end + strlen(close) : NULL;
        } else if ((at = strchr(was, '>')) != NULL)
            rest = ++at;
        if (at && rest) {
            char *front = strndup(was, at - was);
            if (front) {
                buf_s(&out, front);
                buf_s(&out, mine);
                buf_s(&out, rest);
                free(front);
                u16 id = out.bad ? 0 : sect_keep((char *)out.b);
                if (id) D.p[end_para].sect = id, D.p[end_para].dirty = 1, ok = 1;
            }
        }
    }
    free(part.b);
    free(out.b);
    return ok;
}

int docx_choices(int field, char (*out)[64], int max)
{
    if (field < 1 || field > nfields || fields[field - 1][0] != 2) return 0;
    int k = atoi(fields[field - 1] + 1), n = 0;
    if (k < 0 || k >= nsdts) return 0;
    if (strstr(sdts[k], "<w:date ") || strstr(sdts[k], "<w:date>")) { /* a date box: today, written three ways */
        static const char *const month[12] = {"January", "February", "March",     "April",   "May",      "June",
                                              "July",    "August",   "September", "October", "November", "December"};
        time_t now = time(NULL);
        const struct tm *t = localtime(&now);
        if (!t || max < 3) return 0;
        snprintf(out[0], 64, "%d %s %d", t->tm_mday, month[t->tm_mon % 12], t->tm_year + 1900);
        snprintf(out[1], 64, "%02d/%02d/%d", t->tm_mday, t->tm_mon + 1, t->tm_year + 1900);
        snprintf(out[2], 64, "%02d/%02d/%d", t->tm_mon + 1, t->tm_mday, t->tm_year + 1900);
        return 3;
    }
    if (!strstr(sdts[k], "<w:dropDownList") && !strstr(sdts[k], "<w:comboBox")) return 0;
    for (const char *at = sdts[k]; n < max && (at = strstr(at, "<w:listItem ")) != NULL; at++) {
        const char *end = strchr(at, '>'), *v = strstr(at, "w:displayText=\"");
        if (!end) break;
        if (!v || v > end) v = strstr(at, "w:value=\""); /* shown by its value when it has no other words */
        if (!v || v > end) continue;
        v = strchr(v, '"') + 1;
        static const struct {
            const char *code;
            char c;
        } ent[5] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
        int len = 0;
        while (*v && *v != '"' && len < 63) {
            int e = 0;
            while (e < 5 && strncmp(v, ent[e].code, strlen(ent[e].code)))
                e++;
            out[n][len++] = e < 5 ? ent[e].c : *v;
            v += e < 5 ? strlen(ent[e].code) : 1;
        }
        while (len && ((u8)out[n][len - 1] & 0xC0) == 0x80 && *v && *v != '"') /* not half a character */
            len--;
        out[n][len] = 0;
        if (len) n++;
    }
    return n;
}

int docx_dated(int field)
{
    if (field < 1 || field > nfields || fields[field - 1][0] != 2) return 0;
    int k = atoi(fields[field - 1] + 1);
    if (k < 0 || k >= nsdts) return 0;
    const char *at = strstr(sdts[k], "<w:date ");
    if (!at) at = strstr(sdts[k], "<w:date>");
    const char *end = at ? strchr(at, '>') : NULL;
    time_t now = time(NULL);
    const struct tm *t = localtime(&now);
    if (!end || !t) return 0;
    const char *old = strstr(at, " w:fullDate=\""), *after = at + strlen("<w:date");
    if (old && old < end) after = strchr(old + strlen(" w:fullDate=\""), '"'), after = after ? after + 1 : end;
    char x[4600];
    if (snprintf(x, sizeof x, "%.*s<w:date w:fullDate=\"%04d-%02d-%02dT00:00:00Z\"%s", (int)(at - sdts[k]), sdts[k],
                 t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, after) >= (int)sizeof x)
        return 0;
    return sdt_keep(x);
}

int docx_is_box(int field)
{
    return field > 0 && field <= nfields && fields[field - 1][0] == 2;
}

int docx_new_box(void)
{
    static unsigned made;
    if (!made) made = 1000000000u + (unsigned)(time(NULL) % 1000000) * 64; /* each box has a number of its own */
    char x[400];
    snprintf(
        x, sizeof x,
        "<w:sdt><w:sdtPr><w:id w:val=\"%u\"></w:id><w14:checkbox><w14:checked w14:val=\"0\"></w14:checked>"
        "<w14:checkedState w14:val=\"2612\" w14:font=\"MS Gothic\"></w14:checkedState>"
        "<w14:uncheckedState w14:val=\"2610\" w14:font=\"MS Gothic\"></w14:uncheckedState></w14:checkbox></w:sdtPr>",
        made++);
    return sdt_keep(x);
}

int docx_tick(int field, unsigned *mark)
{
    if (field < 1 || field > nfields || fields[field - 1][0] != 2) return 0;
    int k = atoi(fields[field - 1] + 1);
    if (k < 0 || k >= nsdts) return 0;
    const char *at = strstr(sdts[k], "<w14:checked w14:val=\"");
    if (!at || !strstr(sdts[k], "<w14:checkbox>")) return 0;
    at += strlen("<w14:checked w14:val=\"");
    int was = *at == '1' || *at == 't';
    const char *end = strchr(at, '"');
    if (!end) return 0;
    /* the box says which mark stands for which way; without that, the usual two */
    const char *state = strstr(sdts[k], was ? "<w14:uncheckedState w14:val=\"" : "<w14:checkedState w14:val=\"");
    *mark = state ? (unsigned)strtoul(strchr(state, '"') + 1, NULL, 16) : 0;
    if (*mark < 32) *mark = was ? 0x2610 : 0x2612;
    char turned[4400];
    if (snprintf(turned, sizeof turned, "%.*s%d%s", (int)(at - sdts[k]), sdts[k], !was, end) >= (int)sizeof turned)
        return 0;
    return sdt_keep(turned);
}

/* parts of a box's description that would mislead once the words around them are not as Word left them */
static int sdt_wants(const char *el)
{
    return (!strncmp(el, "w:", 2) || !strncmp(el, "w14:", 4)) && strcmp(el, "w:showingPlcHdr") &&
           strcmp(el, "w:dataBinding");
}

static void omml_tag(RS *s, const char *el, const char **a)
{
    if (strncmp(el, "m:", 2) && strncmp(el, "w:", 2)) return; /* other spaces are not declared in what is written */
    buf_s(&s->omml, "<");
    buf_s(&s->omml, el);
    for (int k = 0; a[k]; k += 2) {
        if (strncmp(a[k], "m:", 2) && strncmp(a[k], "w:", 2) && strncmp(a[k], "xml:", 4)) continue;
        buf_s(&s->omml, " ");
        buf_s(&s->omml, a[k]);
        buf_s(&s->omml, "=\"");
        buf_esc(&s->omml, a[k + 1], strlen(a[k + 1]));
        buf_s(&s->omml, "\"");
    }
    buf_s(&s->omml, ">");
}

/* one equation has been read through: note what its text is */
static void omml_done(RS *s)
{
    if (s->omml.bad || !s->omml.n || s->omml.n > 20000 || caret.p != s->omml_p) return;
    Para *p = &D.p[caret.p];
    int from = s->omml_i, len = caret.i - from;
    if (from < 0 || len <= 0 || caret.i > p->len) return;
    int id = eq_keep((char *)s->omml.b, p->t + from, len);
    for (int i = from; id && i < caret.i; i++) {
        Fmt f = fmt_of(p->f[i]);
        f.rtl = (u16)((f.rtl & 3) | id << 2);
        p->f[i] = fmt_intern(f);
    }
}

static int field_keep(const char *instr)
{
    static const char *const kept[] = {"DATE",  "TIME",       "CREATEDATE", "SAVEDATE", "PRINTDATE", "AUTHOR",
                                       "TITLE", "SUBJECT",    "FILENAME",   "NUMPAGES", "NUMWORDS",  "PAGE",
                                       "SEQ",   "MERGEFIELD", "REF",        "PAGEREF"};
    if (!instr) return 0;
    const char *w = instr + strspn(instr, " ");
    size_t len = strcspn(w, " \\"), i = 0;
    while (i < sizeof kept / sizeof *kept && (strlen(kept[i]) != len || strncasecmp(w, kept[i], len)))
        i++;
    if (i == sizeof kept / sizeof *kept || strlen(instr) >= sizeof fields[0]) return 0;
    for (int k = 0; k < nfields; k++)
        if (!strcmp(fields[k], instr)) return k + 1;
    if (nfields >= MAXFIELD) return 0;
    strcpy(fields[nfields], instr);
    return ++nfields;
}

int docx_field(const char *instr)
{
    return field_keep(instr);
}

static void field_set(RS *s, int id)
{
    s->field = id;
    s->rf.rtl = (s->rf.rtl & 3) | id << 2;
}

static void XMLCALL on_start(void *ud, const char *el, const char **a)
{
    RS *s = ud;
    if (s->sdt_depth) {
        if (sdt_wants(el)) {
            buf_s(&s->sdt, "<");
            buf_s(&s->sdt, el);
            for (int k = 0; a[k]; k += 2) {
                if (strncmp(a[k], "w:", 2) && strncmp(a[k], "w14:", 4)) continue;
                buf_s(&s->sdt, " ");
                buf_s(&s->sdt, a[k]);
                buf_s(&s->sdt, "=\"");
                buf_esc(&s->sdt, a[k + 1], strlen(a[k + 1]));
                buf_s(&s->sdt, "\"");
            }
            buf_s(&s->sdt, ">");
        }
        s->sdt_depth++;
        return;
    }
    if (s->in_body && !strcmp(el, "w:p")) s->in_line = 1;
    if (s->in_body && !strcmp(el, "w:sdtContent") && !s->in_line && !s->sdt_ready && s->box) s->box_nest++;
    if (s->in_body && !strcmp(el, "w:sdtPr") && (s->in_line || (!s->in_tbl && !s->box))) {
        s->sdt.n = 0, s->sdt.bad = 0;
        buf_s(&s->sdt, "<w:sdt><w:sdtPr>");
        s->sdt_depth = 1;
        return;
    }
    if (s->sdt_ready && !strcmp(el, "w:sdtContent")) {
        s->sdt_ready = 0;
        if (s->in_line) {
            int id = s->sdt.bad || s->sdt.n > 4000 ? 0 : sdt_keep((char *)s->sdt.b);
            if (id) field_set(s, id), s->sdt_on = 1;
        } else { /* round whole paragraphs */
            s->box = s->sdt.bad || s->sdt.n > 4000 ? 0 : box_keep((char *)s->sdt.b);
            s->box_nest = 0, s->box_from = -1;
        }
    }
    if (s->sect_depth) {
        if (!strcmp(el, "w:headerReference") || !strcmp(el, "w:footerReference"))
            sect_ref(&s->sect, s->rels, s->zip, s->zipn, el, a);
        else if (sect_wants(el))
            sect_tag(&s->sect, el, a);
        s->sect_depth++;
        return;
    }
    if (s->in_body && s->in_ppr && !strcmp(el, "w:sectPr")) {
        s->sect.n = 0, s->sect.bad = 0;
        sect_tag(&s->sect, el, a);
        s->sect_depth = 1;
        return;
    }
    if (s->in_body && !s->omml_depth && !strcmp(el, "m:oMath")) {
        s->omml.n = 0, s->omml.bad = 0;
        s->omml_p = caret.p, s->omml_i = caret.i;
        omml_tag(s, el, a);
        s->omml_depth = 1;
    } else if (s->omml_depth) {
        omml_tag(s, el, a);
        s->omml_depth++;
    }
    if (!strncmp(el, "m:", 2)) {
        if (s->in_body) math_part(s, el, 1);
        return;
    }
    if (!strcmp(el, "w:tcPr")) s->in_tcpr = 1;
    if (!strcmp(el, "w:bookmarkStart")) {
        const char *name = attr(a, "w:name");
        size_t have = strlen(s->mark);
        int cell = 0; /* a table row is one paragraph here, so which cell it was in has to be noted */
        if (s->in_tbl && caret.p >= 0 && caret.p < D.n)
            for (int k = 0; k < caret.i && k < D.p[caret.p].len; k++)
                cell += D.p[caret.p].t[k] == '\t';
        if (name && name[0] && strcmp(name, "_GoBack") && !strpbrk(name, " ~<>&\"") &&
            have + strlen(name) + 6 < sizeof s->mark) {
            snprintf(s->mark + have, sizeof s->mark - have, "%s%s", have ? " " : "", name);
            if (cell > 0 && cell < 100) {
                have = strlen(s->mark);
                snprintf(s->mark + have, sizeof s->mark - have, "~%d", cell);
            }
        }
    }
    if (!strcmp(el, "w:fldSimple")) field_set(s, field_keep(attr(a, "w:instr")));
    if (!strcmp(el, "w:instrText")) s->in_instr = 1;
    if (!strcmp(el, "w:fldChar")) { /* begin, the instruction, separate, the result, end; fields may nest */
        const char *t = attr(a, "w:fldCharType");
        if (t && !strcmp(t, "begin")) {
            if (!s->nest++) s->instr[0] = 0, s->collecting = 1;
        } else if (t && !strcmp(t, "separate") && s->nest == 1) {
            s->collecting = 0;
            field_set(s, field_keep(s->instr));
        } else if (t && !strcmp(t, "end") && s->nest && !--s->nest) {
            s->collecting = 0;
            field_set(s, 0);
        }
    }
    if (!strcmp(el, "w:tblGrid") && s->in_tbl == 1) s->ngrid = 0;
    if (!strcmp(el, "w:gridCol") && s->in_tbl == 1 && s->ngrid < 32) {
        const char *v = attr(a, "w:w");
        int w = v ? atoi(v) : 0;
        s->grid[s->ngrid++] = w < 0 ? 0 : w > 60000 ? 60000 : w;
    }
    if (!strcmp(el, "w:shd") && s->in_tcpr && !s->in_ppr) {
        const char *f = attr(a, "w:fill");
        if (f && strlen(f) == 6 && strcmp(f, "auto")) s->cellrgb = (u32)strtoul(f, NULL, 16) | 0x1000000;
        return;
    }
    if (!strcmp(el, "w:shd") && s->in_ppr && !s->in_rpr) {
        const char *f = attr(a, "w:fill");
        if (f && strlen(f) == 6 && strcmp(f, "auto")) s->shade = (u32)strtoul(f, NULL, 16) | 0x1000000;
        return;
    }
    if (!strcmp(el, "w:commentReference")) {
        const char *id = attr(a, "w:id");
        if (id) take_note(whole(id));
        return;
    }
    if (!strcmp(el, "w:background")) {
        const char *c = attr(a, "w:color");
        if (c && strlen(c) == 6) PG.bg = (u32)strtoul(c, NULL, 16) | 0x1000000;
        return;
    }
    if (!strcmp(el, "w:body")) {
        s->in_body = 1;
        return;
    }
    if (!s->in_body) return;
    if (!strcmp(el, "wp:extent")) {
        const char *x = attr(a, "cx"), *y = attr(a, "cy");
        s->ext_cx = x ? atol(x) : 0;
        s->ext_cy = y ? atol(y) : 0;
        return;
    }
    if (!strcmp(el, "wp:docPr")) {
        text_copy(s->alt, sizeof s->alt, attr(a, "descr"));
        return;
    }
    if (!strcmp(el, "a:blip")) {
        int had = doc_npics;
        load_pic(s, attr(a, "r:embed"));
        s->cropping = 0;
        if (doc_npics > had) {
            memcpy(doc_pics[doc_npics - 1].alt, s->alt, sizeof s->alt);
            for (int i = D.n - 1; i >= 0 && !s->cropping; i--) /* the paragraph it went into */
                if (D.p[i].pic == doc_npics) s->cropping = i + 1;
        }
        s->alt[0] = 0;
        return;
    }
    if (!strcmp(el, "a:srcRect") && s->cropping) {
        static const char *const side[4] = {"l", "t", "r", "b"};
        for (int i = 0; i < 4; i++) {
            const char *v = attr(a, side[i]);
            D.p[s->cropping - 1].crop[i] = v ? atoi(v) : 0;
        }
        return;
    }
    if (!strcmp(el, "w:tbl")) {
        s->in_tbl++;
        return;
    }
    if (!strcmp(el, "w:tr")) {
        s->cell_idx = 0;
        s->head_row = 0;
        s->row_high = 0;
        s->row_new = 1;
        s->cell_pars = 0;
        return;
    }
    if (!strcmp(el, "w:trHeight")) {
        const char *v = attr(a, "w:val");
        int t = v ? whole(v) : 0;
        s->row_high = t > 0 ? t > 31680 ? 31680 : t : 0;
        return;
    }
    if (!strcmp(el, "w:vAlign") && s->in_tcpr) {
        const char *v = attr(a, "w:val");
        s->valign = !v ? 0 : !strcmp(v, "center") ? 1 : !strcmp(v, "bottom") ? 2 : 0;
        return;
    }
    if (!strcmp(el, "w:tblHeader")) {
        s->head_row = 1;
        return;
    }
    if (!strcmp(el, "w:gridSpan")) {
        const char *v = attr(a, "w:val");
        s->span = v ? atoi(v) : 1;
    } else if (!strcmp(el, "w:vMerge")) {
        const char *v = attr(a, "w:val");
        s->vmerged = !v || strcmp(v, "restart");
    }
    if (!strcmp(el, "w:tc")) {
        s->cell_pars = 0;
        s->span = 1;
        s->vmerged = 0;
        s->cellrgb = 0;
        if (s->cell_idx > 0) {
            curfmt = s->base;
            ed_insert_cp('\t');
        }
        return;
    }
    if (!strcmp(el, "w:p")) {
        /* paragraphs inside a table cell after the first cell continue the row's line */
        if (s->in_tbl && !s->row_new) { /* one paragraph holds a whole row */
            if (s->cell_pars++) {
                curfmt = s->base;
                ed_insert_cp('\n');
            }
        } else if (s->dropped && !s->in_tbl) {
            s->dropped = 0;
            Para *np = &D.p[caret.p];
            np->drop = 1;
            np->spread = np->indent = np->first = np->firstw = np->inw = np->hangw = 0;
            np->align = AL_LEFT;
            np->after = 8;
        } else if (!s->first_para) {
            s->dropped = 0;
            ed_newline();
            Para *np = &D.p[caret.p];
            np->style = ST_NORMAL;
            np->align = AL_LEFT;
            np->list = 0;
            np->before = 0;
            np->after = 8;
            np->pagebreak = 0;
            np->hr = 0;
            np->tbl = np->heads = 0;
            np->spread = np->indent = np->inw = np->hangw = 0;
            np->first = np->firstw = 0;
            /* Enter passes these on, but a paragraph in a file has only what it says itself */
            np->shade = 0;
            np->tabs = 0;
            np->keep = 0;
            np->rind = 0;
        }
        if (s->in_tbl && s->row_new) {
            D.p[caret.p].joinl = D.p[caret.p].joinup = D.p[caret.p].vmid = D.p[caret.p].vend = 0;
            memset(D.p[caret.p].fill, 0, sizeof D.p[caret.p].fill);
            memset(D.p[caret.p].colw, 0, sizeof D.p[caret.p].colw);
            s->row_new = 0;
            s->cell_pars = 1;
        }
        s->first_para = 0;
        s->style = ST_NORMAL;
        s->align = AL_LEFT;
        s->list = 0;
        s->pbbefore = 0;
        s->keep = s->rind = 0;
        s->sp_before = s->sp_after = -1;
        s->pbdr = s->hr = 0;
        s->shade = 0;
        s->base = s->dflt;
        curfmt = s->base;
        return;
    }
    if ((!s->in_rpr || (s->in_ppr && !s->in_r)) &&
        (!strcmp(el, "w:ins") || !strcmp(el, "w:moveTo") || !strcmp(el, "w:del") || !strcmp(el, "w:moveFrom"))) {
        const char *who = attr(a, "w:author"), *when = attr(a, "w:date");
        int id = doc_rev_keep(who ? who : "", when ? when : "");
        if (s->in_ppr) { /* the break that ends this paragraph, not the words */
            if (s->nends < 512 && s->in_body) {
                s->ends[s->nends].para = caret.p;
                s->ends[s->nends++].rev = (u16)(el[2] == 'i' || !strcmp(el, "w:moveTo") ? id : id << 8);
            }
        } else if (el[2] == 'i' || !strcmp(el, "w:moveTo"))
            s->ins = id;
        else
            s->del = id;
    }
    if (!strcmp(el, "w:pPr")) {
        s->in_ppr = 1;
        memset(&s->stops, 0, sizeof s->stops);
        return;
    }
    if (s->in_ppr && !strcmp(el, "w:tabs")) {
        s->in_tabs = 1;
        return;
    }
    if (s->in_tabs) {
        if (!strcmp(el, "w:tab")) add_stop(&s->stops, attr(a, "w:val"), attr(a, "w:pos"), attr(a, "w:leader"));
        return;
    }
    if (s->in_ppr && !s->in_rpr) {
        if (!strcmp(el, "w:pStyle")) {
            const char *v = attr(a, "w:val");
            if (v) {
                style_stops(s->styles, v, &s->stops, 0);
                if (!strcasecmp(v, "Title"))
                    s->style = ST_TITLE;
                else if (!strcasecmp(v, "Heading1"))
                    s->style = ST_H1;
                else if (!strcasecmp(v, "Heading2"))
                    s->style = ST_H2;
                else if (!strcasecmp(v, "Heading3") || !strncasecmp(v, "Heading", 7))
                    s->style = ST_H3;
                else if (!strncasecmp(v, "ListNumber", 10))
                    s->list = 2;
                else if (!strncasecmp(v, "ListBullet", 10) || !strncasecmp(v, "ListParagraph", 13))
                    s->list = 1;
            }
        } else if (!strcmp(el, "w:jc")) {
            const char *v = attr(a, "w:val");
            if (v)
                s->align = !strcmp(v, "center")                             ? AL_CENTER
                           : (!strcmp(v, "right") || !strcmp(v, "end"))     ? AL_RIGHT
                           : !strcmp(v, "both") || !strcmp(v, "distribute") ? AL_JUSTIFY
                                                                            : AL_LEFT;
        } else if (!strcmp(el, "w:ind")) {
            const char *v = attr(a, "w:left");
            if (!v) v = attr(a, "w:start");
            int tw = v ? whole(v) : 0;
            if (s->list) tw -= 720;
            const char *right = attr(a, "w:right");
            if (!right) right = attr(a, "w:end");
            if (right && whole(right) > 0) s->rind = whole(right) > 31680 ? 31680 : whole(right);
            D.p[caret.p].indent = tw >= 360 ? (tw + 360) / 720 > 8 ? 8 : (tw + 360) / 720 : 0;
            const char *first = attr(a, "w:firstLine"), *hang = attr(a, "w:hanging");
            D.p[caret.p].first = first && whole(first) > 0;
            D.p[caret.p].firstw = first && whole(first) > 0 && whole(first) <= 8640 ? whole(first) : 0;
            if (hang && !s->list && whole(hang) > 0) { /* w:left is where the later lines start */
                D.p[caret.p].first = 2;
                if (D.p[caret.p].indent) D.p[caret.p].indent--;
            }
            if (!s->list) { /* the sizes as written, which half inch steps would lose */
                Para *ip = &D.p[caret.p];
                const char *lw = attr(a, "w:left");
                if (!lw) lw = attr(a, "w:start");
                int l = lw ? whole(lw) : 0, h = ip->first == 2 ? whole(hang) : 0;
                ip->inw = l > 0 && l <= 31680 ? l : 0;
                ip->hangw = h > 0 && h <= 31680 ? h : 0;
                ip->inq = ip->indent, ip->inkind = ip->first;
            }
        } else if (!strcmp(el, "w:spacing")) {
            const char *b = attr(a, "w:before"), *f = attr(a, "w:after"), *line = attr(a, "w:line");
            if (b && whole(b) >= 0 && whole(b) <= 31680) s->sp_before = whole(b);
            if (f && whole(f) >= 0 && whole(f) <= 31680) s->sp_after = whole(f);
            int tenths = line ? (whole(line) + 12) / 24 : 0;
            if (tenths > 11 && tenths <= 40) D.p[caret.p].spread = tenths;
        } else if (!strcmp(el, "w:bidi")) {
            s->keep = onoff(a) ? s->keep | KEEP_BIDI : s->keep & ~KEEP_BIDI;
        } else if (!strcmp(el, "w:suppressAutoHyphens")) {
            s->keep = onoff(a) ? s->keep | KEEP_NOHYPH : s->keep & ~KEEP_NOHYPH;
        } else if (!strcmp(el, "w:widowControl")) { /* on unless it says not */
            s->keep = onoff(a) ? s->keep & ~KEEP_NOWIDOW : s->keep | KEEP_NOWIDOW;
        } else if (!strcmp(el, "w:contextualSpacing")) {
            const char *v = attr(a, "w:val");
            if (!v || (strcmp(v, "0") && strcmp(v, "false") && strcmp(v, "off"))) s->keep |= KEEP_TIGHT;
        } else if (!strcmp(el, "w:ilvl")) {
            const char *v = attr(a, "w:val");
            int lvl = v ? whole(v) : 0;
            D.p[caret.p].indent = lvl < 0 ? 0 : lvl > 8 ? 8 : lvl; /* a w:ind that follows has the last word */
        } else if (!strcmp(el, "w:numPr")) {
            if (!s->list) s->list = 1;
        } else if (!strcmp(el, "w:numId")) {
            const char *v = attr(a, "w:val");
            if (v && !strcmp(v, "0"))
                s->list = 0;
            else if (v)
                s->list = num_kind(s->numxml, v);
        } else if (!strcmp(el, "w:framePr")) {
            const char *d = attr(a, "w:dropCap");
            s->dropped = d && strcmp(d, "none");
        } else if (!strcmp(el, "w:keepNext") || !strcmp(el, "w:keepLines")) {
            const char *v = attr(a, "w:val");
            if (!v || (strcmp(v, "0") && strcmp(v, "false") && strcmp(v, "off")))
                s->keep |= el[6] == 'N' ? KEEP_NEXT : KEEP_LINES;
        } else if (!strcmp(el, "w:pageBreakBefore"))
            s->pbbefore = 1;
        else if (!strcmp(el, "w:pBdr"))
            s->pbdr = 1;
        else if (s->pbdr && (!strcmp(el, "w:top") || !strcmp(el, "w:bottom"))) {
            const char *v = attr(a, "w:val");
            if (!v || (strcmp(v, "nil") && strcmp(v, "none"))) { /* a line above as well makes it a box */
                if (el[2] == 't')
                    s->hr = 2;
                else if (s->hr != 2)
                    s->hr = 1;
            }
        } else if (!strcmp(el, "w:rPr"))
            s->in_rpr = 1;
        return;
    }
    if (!strcmp(el, "w:hyperlink")) {
        const char *to = attr(a, "w:anchor");
        char here[64];
        if (!attr(a, "r:id") && to && to[0] && strlen(to) < sizeof here - 1) { /* to a bookmark of its own */
            snprintf(here, sizeof here, "#%s", to);
            s->link = (u8)link_add(here);
        } else
            s->link = (u8)load_link(s, attr(a, "r:id"));
        return;
    }
    if (!strcmp(el, "w:r")) {
        s->in_r = 1;
        s->rf = s->base;
        ed_rev = (u16)(s->ins | s->del << 8);
        s->rf.link = s->link;
        field_set(s, s->field);
        return;
    }
    if (!strcmp(el, "w:rPr") && s->in_r) {
        s->in_rpr = 1;
        return;
    }
    if (s->in_rpr && s->in_r) {
        if (!strcmp(el, "w:b")) {
            if (onoff(a))
                s->rf.flags |= F_B;
            else
                s->rf.flags &= ~F_B;
        } else if (!strcmp(el, "w:i")) {
            if (onoff(a))
                s->rf.flags |= F_I;
            else
                s->rf.flags &= ~F_I;
        } else if (!strcmp(el, "w:u")) {
            const char *v = attr(a, "w:val");
            s->rf.flags &= ~(F_U | F_DBLU);
            if (onoff(a)) s->rf.flags |= v && !strncmp(v, "double", 6) ? F_DBLU : F_U;
            s->rf.uline = 0;
            for (int i = 1; v && i < NULINES; i++)
                if (!strcmp(v, ulines[i])) s->rf.uline = i;
        } else if (!strcmp(el, "w:spacing")) {
            const char *v = attr(a, "w:val");
            int tw = v ? whole(v) : 0;
            s->rf.track = tw > 1000 ? 1000 : tw < -100 ? -100 : tw;
        } else if (!strcmp(el, "w:strike")) {
            if (onoff(a))
                s->rf.flags |= F_S;
            else
                s->rf.flags &= ~F_S;
        } else if (!strcmp(el, "w:dstrike")) {
            if (onoff(a))
                s->rf.flags |= F_DSTRIKE;
            else
                s->rf.flags &= ~F_DSTRIKE;
        } else if (!strcmp(el, "w:outline") || !strcmp(el, "w:shadow") || !strcmp(el, "w:emboss") ||
                   !strcmp(el, "w:imprint")) {
            for (int i = 0; i < 4; i++)
                if (!strcmp(el + 2, effect_names[i]))
                    s->rf.effects = onoff(a) ? s->rf.effects | 1 << i : s->rf.effects & ~(1 << i);
        } else if (!strcmp(el, "w:position") || !strcmp(el, "w:kern") || !strcmp(el, "w:bdr") || !strcmp(el, "w:shd") ||
                   !strcmp(el, "w:em") || !strcmp(el, "w:noProof") || !strcmp(el, "w:webHidden")) {
            s->rf.extra = extra_add(s->rf.extra, el, a);
        } else if (!strcmp(el, "w:lang")) {
            s->rf.lang = lang_keep(a);
        } else if (!strcmp(el, "w:rtl")) {
            s->rf.rtl = onoff(a) ? s->rf.rtl | 1 : s->rf.rtl & ~1;
        } else if (!strcmp(el, "w:w")) {
            const char *v = attr(a, "w:val");
            int pct = v ? whole(v) : 0;
            s->rf.scale = pct >= 1 && pct <= 600 && pct != 100 ? pct : 0;
        } else if (!strcmp(el, "w:vanish")) {
            if (onoff(a))
                s->rf.flags |= F_HIDDEN;
            else
                s->rf.flags &= ~F_HIDDEN;
        } else if (!strcmp(el, "w:smallCaps")) {
            if (onoff(a))
                s->rf.flags |= F_SMALL;
            else
                s->rf.flags &= ~F_SMALL;
        } else if (!strcmp(el, "w:caps")) {
            if (onoff(a))
                s->rf.flags |= F_CAPS;
            else
                s->rf.flags &= ~F_CAPS;
        } else if (!strcmp(el, "w:highlight")) {
            const char *v = attr(a, "w:val");
            if (v && strcmp(v, "none")) {
                s->rf.flags |= F_HL;
                s->rf.hl = 0;
                for (int i = 1; i < HL_COUNT; i++)
                    if (!strcmp(v, hl_words[i])) s->rf.hl = i;
            } else if (v) {
                s->rf.flags &= ~F_HL;
                s->rf.hl = 0;
            }
        } else if (!strcmp(el, "w:vertAlign")) {
            const char *v = attr(a, "w:val");
            if (v && !strcmp(v, "superscript")) s->rf.flags |= F_SUP;
            if (v && !strcmp(v, "subscript")) s->rf.flags |= F_SUB;
        } else if (!strcmp(el, "w:sz")) {
            const char *v = attr(a, "w:val");
            if (v) {
                int sz = whole(v);
                if (sz > 0) s->rf.size2 = sz > 400 ? 400 : (sz < 2 ? 2 : sz);
            }
        } else if (!strcmp(el, "w:color")) {
            const char *v = attr(a, "w:val");
            if (v && strlen(v) == 6) s->rf.color = strtoul(v, NULL, 16);
        } else if (!strcmp(el, "w:rFonts")) {
            const char *v = attr(a, "w:ascii");
            if (!v) v = attr(a, "w:hAnsi");
            if (v) s->rf.font = font_id(v), s->rf.face = face_keep(v);
        }
        return;
    }
    if (s->in_r) {
        if (!strcmp(el, "w:t") || !strcmp(el, "w:delText")) {
            s->in_t = 1;
            s->text.n = 0;
            if (s->text.b) s->text.b[0] = 0;
        } else if (!strcmp(el, "w:footnoteReference") || !strcmp(el, "w:endnoteReference")) {
            const char *id = attr(a, "w:id");
            int end = el[2] == 'e';
            if (id && (end ? s->endxml : s->footxml)) {
                Buf words = {0};
                note_words(end ? s->endxml : s->footxml, end ? "endnote" : "footnote", atoi(id), &words);
                curfmt = s->rf;
                ed_foot_insert(words.b ? (char *)words.b : "", end);
                free(words.b);
            }
        } else if (!strcmp(el, "w:tab") || !strcmp(el, "w:ptab")) {
            curfmt = s->rf;
            ed_insert_cp('\t');
        } else if (!strcmp(el, "w:noBreakHyphen")) {
            curfmt = s->rf;
            ed_insert_cp(0x2011);
        } else if (!strcmp(el, "w:softHyphen")) {
            curfmt = s->rf;
            ed_insert_cp(0xAD);
        } else if (!strcmp(el, "w:cr")) {
            curfmt = s->rf;
            ed_insert_cp('\n');
        } else if (!strcmp(el, "w:sym")) { /* a character named by number, from a symbol font */
            const char *code = attr(a, "w:char");
            unsigned long c = code ? strtoul(code, NULL, 16) : 0;
            curfmt = s->rf;
            u32 kept = code ? sym_char(attr(a, "w:font"), (u32)c) : 0;
            if (kept)
                ed_insert_cp(kept);
            else if (c >= 0xF000 && c <= 0xF0FF) /* private to that font: a bullet stands for it */
                ed_insert_cp(0x2022);
            else if (c >= 32 && c < 0x10000)
                ed_insert_cp((u32)c);
        } else if (!strcmp(el, "w:br")) {
            const char *t = attr(a, "w:type");
            curfmt = s->rf;
            if (t && !strcmp(t, "page"))
                ed_pagebreak();
            else {
                if (t && !strcmp(t, "column")) curfmt.rtl |= 2;
                ed_insert_cp('\n');
            }
        }
    }
}

/* what goes in front of and behind the parts of an equation so that it still reads right on one line */
static void math_part(RS *s, const char *el, int opening)
{
    if (!strcmp(el, "m:t")) {
        if (opening) {
            s->in_t = 1;
        } else {
            s->in_t = 0;
            curfmt = s->base;
            ed_insert_utf8(s->text.b ? (char *)s->text.b : "");
        }
        s->text.n = 0;
        if (s->text.b) s->text.b[0] = 0;
        return;
    }
    curfmt = s->base;
    if (!strcmp(el, "m:d")) {
        ed_insert_utf8(opening ? "(" : ")");
    } else if (!strcmp(el, "m:rad")) {
        ed_insert_utf8(opening ? "\xe2\x88\x9a" : "");
    } else if (!strcmp(el, "m:num") || !strcmp(el, "m:den") || !strcmp(el, "m:sup") || !strcmp(el, "m:sub") ||
               !strcmp(el, "m:e")) {
        if (opening) {
            if (!strcmp(el, "m:den")) ed_insert_utf8("/");
            if (!strcmp(el, "m:sup")) ed_insert_utf8("^");
            if (!strcmp(el, "m:sub")) ed_insert_utf8("_");
            if (s->math_depth < 8) s->math_at[s->math_depth] = caret.i;
            s->math_depth++;
        } else if (s->math_depth) {
            if (--s->math_depth >= 8 || !strcmp(el, "m:e")) return;
            int from = s->math_at[s->math_depth], to = caret.i;
            if (to - from < 2) return; /* one character needs no brackets */
            ed_insert_utf8(")");
            caret.i = anchor.i = from;
            ed_insert_utf8("(");
            caret.i = anchor.i = to + 2;
        }
    }
}

static void XMLCALL on_end(void *ud, const char *el)
{
    RS *s = ud;
    int closing = 0;
    if (s->sdt_depth) {
        if (!--s->sdt_depth) {
            buf_s(&s->sdt, "</w:sdtPr>");
            s->sdt_ready = 1;
        } else if (sdt_wants(el)) {
            buf_s(&s->sdt, "</");
            buf_s(&s->sdt, el);
            buf_s(&s->sdt, ">");
        }
        return;
    }
    if (!strcmp(el, "w:p")) {
        s->in_line = 0;
        if (s->box && s->box_from < 0 && s->in_body) s->box_from = caret.p;
    }
    if (s->box && !s->in_line && s->in_body && !strcmp(el, "w:sdtContent")) {
        if (s->box_nest)
            s->box_nest--;
        else {
            if (s->box_from >= 0 && s->nboxed < 256) {
                s->boxed[s->nboxed].from = s->box_from, s->boxed[s->nboxed].to = caret.p;
                s->boxed[s->nboxed++].box = (u16)s->box;
            }
            s->box = 0;
        }
    }
    if (s->sdt_on && !strcmp(el, "w:sdtContent")) {
        s->sdt_on = 0;
        field_set(s, 0);
    }
    if (s->sect_depth) {
        if (sect_wants(el)) {
            buf_s(&s->sect, "</");
            buf_s(&s->sect, el);
            buf_s(&s->sect, ">");
        }
        if (!--s->sect_depth) s->sect_done = s->sect.n && !s->sect.bad && s->sect.n < 4000;
        return;
    }
    if (s->omml_depth) {
        if (!strncmp(el, "m:", 2) || !strncmp(el, "w:", 2)) {
            buf_s(&s->omml, "</");
            buf_s(&s->omml, el);
            buf_s(&s->omml, ">");
        }
        closing = !--s->omml_depth;
    }
    if (!strncmp(el, "m:", 2)) {
        if (s->in_body) math_part(s, el, 0);
        if (closing) omml_done(s);
        return;
    }
    if (!strcmp(el, "w:body")) {
        s->in_body = 0;
        return;
    }
    if (!strcmp(el, "w:tbl")) {
        if (s->in_tbl) s->in_tbl--;
        return;
    }
    if (!strcmp(el, "w:tcPr")) s->in_tcpr = 0;
    if (!strcmp(el, "w:tc")) {
        if (s->in_tbl == 1 && s->cellrgb && s->cell_idx < 32) D.p[caret.p].fill[s->cell_idx] = fill_add(s->cellrgb);
        int span = s->span < 1 ? 1 : s->span > 63 ? 63 : s->span;
        for (int k = 0; s->in_tbl == 1 && k < span; k++, s->cell_idx++) {
            if (k) ed_insert_cp('\t'); /* the columns a merged cell covers stay, empty */
            if (s->cell_idx >= 32) continue;
            if (k) D.p[caret.p].joinl |= 1u << s->cell_idx;
            if (s->vmerged) D.p[caret.p].joinup |= 1u << s->cell_idx;
            if (s->valign == 1) D.p[caret.p].vmid |= 1u << s->cell_idx;
            if (s->valign == 2) D.p[caret.p].vend |= 1u << s->cell_idx;
        }
        s->valign = 0;
        if (s->in_tbl != 1) s->cell_idx++;
        return;
    }
    if (!strcmp(el, "w:tr")) {
        if (s->in_tbl == 1 && s->cell_idx > 0) {
            D.p[caret.p].tbl = s->cell_idx > 63 ? 63 : s->cell_idx;
            D.p[caret.p].heads = s->head_row;
            D.p[caret.p].minh = s->row_high;
            if (s->ngrid == D.p[caret.p].tbl) memcpy(D.p[caret.p].colw, s->grid, s->ngrid * sizeof s->grid[0]);
            D.p[caret.p].before = D.p[caret.p].after = 0;
            D.p[caret.p].dirty = 1;
        }
        s->cell_idx = 0;
        return;
    }
    if (!strcmp(el, "w:rPr")) {
        s->in_rpr = 0;
        return;
    }
    if (!strcmp(el, "w:tabs")) {
        s->in_tabs = 0;
        return;
    }
    if (!strcmp(el, "w:pPr")) {
        s->in_ppr = 0;
        Para *p = &D.p[caret.p];
        p->tabs = tabset_add(&s->stops);
        /* paragraph properties apply to the paragraph the caret is in */
        ed_style(s->style);
        if (s->dflt.size2) { /* the style only knows our own typeface and size */
            curfmt.font = s->dflt.font;
            curfmt.face = s->dflt.face;
            if (s->style == ST_NORMAL) curfmt.size2 = s->dflt.size2;
        }
        if (s->style >= ST_H1 && s->style <= ST_H3 && s->bold_head[s->style - ST_H1]) curfmt.flags |= F_B;
        s->base = curfmt;
        p->align = s->align;
        p->list = s->list;
        p->pagebreak = s->pbbefore;
        p->keep = s->keep;
        p->rind = s->rind;
        if (s->sp_before >= 0) p->before = s->sp_before / 20.0f; /* over what the style just gave it */
        if (s->sp_after >= 0) p->after = s->sp_after / 20.0f;
        p->hr = s->hr;
        p->shade = s->shade;
        return;
    }
    if (!strcmp(el, "w:ins") || !strcmp(el, "w:moveTo")) s->ins = 0;
    if (!strcmp(el, "w:del") || !strcmp(el, "w:moveFrom")) s->del = 0;
    if (!strcmp(el, "w:t") || !strcmp(el, "w:delText")) {
        s->in_t = 0;
        curfmt = s->rf;
        ed_insert_utf8((char *)s->text.b ? (char *)s->text.b : "");
        s->text.n = 0;
        return;
    }
    if (!strcmp(el, "w:r")) {
        s->in_r = 0;
        ed_rev = 0;
        return;
    }
    if (!strcmp(el, "w:hyperlink")) s->link = 0;
    if (!strcmp(el, "w:p") && s->sect_done && s->in_body && caret.p >= 0 && caret.p < D.n) {
        if (s->nbreaks < 256) {
            s->breaks[s->nbreaks].para = caret.p;
            s->breaks[s->nbreaks++].id = sect_keep((char *)s->sect.b);
        }
        s->sect_done = 0;
    }
    if (!strcmp(el, "w:p") && s->mark[0] && s->in_body && caret.p >= 0 && caret.p < D.n) {
        Para *p = &D.p[caret.p];
        char all[400];
        const char *had = mark_names(p->mark); /* a table row gathers those of all its cells */
        snprintf(all, sizeof all, "%s%s%s", had, had[0] ? " " : "", s->mark);
        p->mark = (u16)mark_keep(all);
        s->mark[0] = 0;
    }
    if (!strcmp(el, "w:fldSimple")) field_set(s, 0);
    if (!strcmp(el, "w:instrText")) s->in_instr = 0;
}

static void XMLCALL on_chars(void *ud, const char *t, int n)
{
    RS *s = ud;
    if (s->in_t) buf_put(&s->text, t, n);
    if (s->omml_depth) buf_esc(&s->omml, t, n);
    if (s->in_instr && s->collecting && s->nest == 1) {
        size_t have = strlen(s->instr);
        if (have + n < sizeof s->instr) memcpy(s->instr + have, t, n), s->instr[have + n] = 0;
    }
}

/* Word stores a text box twice (mc:Choice and mc:Fallback) in the middle of a paragraph. Here the
 * second copy goes, and the box's paragraphs follow the paragraph that held it. */
static void lift_textboxes(char *x)
{
    /* a tracked move is in the file twice; where it was taken from goes */
    for (char *a = x; (a = strstr(a, "<w:moveFrom"));) {
        char *gt = strchr(a, '>');
        char *b = gt ? strstr(a, "</w:moveFrom>") : NULL;
        if ((a[11] != ' ' && a[11] != '>') || !gt || gt[-1] == '/' || !b) {
            a += 11; /* a range mark, or the mark on a paragraph's own end */
            continue;
        }
        b += 13;
        memmove(a, b, strlen(b) + 1);
    }
    for (char *a; (a = strstr(x, "<mc:Fallback>"));) {
        char *b = strstr(a, "</mc:Fallback>");
        if (!b) break;
        b += 14;
        memmove(a, b, strlen(b) + 1);
    }
    for (char *end, *from = x; (end = strstr(from, "</w:txbxContent>"));) {
        char *open = NULL, *q = from;
        while ((q = strstr(q, "<w:txbxContent>")) && q < end)
            open = q, q++;
        char *after = end + 16, *close = strstr(after, "</w:p>");
        if (!open || !close) break;
        close += 6;
        size_t inner = end - (open + 15), tail = close - after;
        char *keep = malloc(inner);
        if (!keep) break;
        memcpy(keep, open + 15, inner);
        memmove(open, after, tail);
        memcpy(open + tail, keep, inner);
        memmove(open + tail + inner, close, strlen(close) + 1);
        free(keep);
    }
}

/* the words of one footnote or endnote, a line for each of its paragraphs */
static void note_words(const char *notes, const char *tag, int id, Buf *out)
{
    char open[24], close[24];
    snprintf(open, sizeof open, "<w:%s ", tag);
    snprintf(close, sizeof close, "</w:%s>", tag);
    for (const char *at = notes; at && (at = strstr(at, open)); at++) {
        const char *body = strchr(at, '>'), *idat = strstr(at, "w:id=\""), *end = strstr(at, close);
        if (!body || !idat || !end || idat > body || atoi(idat + 6) != id || body > end) continue;
        int words = 0;
        for (const char *q = body + 1; q < end; q++) {
            if (!strncmp(q, "<w:tab/>", 8)) {
                buf_s(out, " ");
                continue;
            }
            if (!strncmp(q, "</w:p>", 6)) {
                if (words) buf_s(out, "\n");
                words = 0;
                continue;
            }
            if (strncmp(q, "<w:t", 4) || (q[4] != '>' && q[4] != ' ')) continue;
            const char *t = strchr(q, '>'), *te = t ? strstr(t, "</w:t>") : NULL;
            if (!te || te > end || t[-1] == '/') continue;
            for (t++; t < te;) {
                static const struct {
                    const char *as;
                    char is;
                } ent[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
                int k = 0;
                while (k < 5 && strncmp(t, ent[k].as, strlen(ent[k].as)))
                    k++;
                if (k < 5) {
                    buf_put(out, &ent[k].is, 1);
                    t += strlen(ent[k].as);
                } else
                    buf_put(out, t++, 1);
                words = 1;
            }
            q = te;
        }
        break;
    }
    while (out->n && (out->b[out->n - 1] == '\n' || out->b[out->n - 1] == ' '))
        out->b[--out->n] = 0;
    size_t lead = 0; /* the space Word leaves after the number */
    while (lead < (size_t)out->n && out->b[lead] == ' ')
        lead++;
    if (lead) {
        memmove(out->b, out->b + lead, out->n - lead + 1);
        out->n -= lead;
    }
}

static int inserting; /* the file is going into the document that is open, at the caret */

/* an empty paragraph at the caret for the loader to start in, with what followed the caret kept after it */
static void make_room(void)
{
    ed_delete_sel();
    int after = D.p[caret.p].pic != 0; /* a picture stays above what is put in */
    if (!after && caret.i > 0) ed_newline();
    if (!doc_ins_para(caret.p + after)) return;
    caret.p += after;
    Para *p = &D.p[caret.p];
    p->style = ST_NORMAL;
    p->align = p->list = p->pagebreak = p->keep = p->hr = p->tbl = p->pic = p->spread = p->indent = p->first = p->inw =
        p->hangw = p->firstw = p->note = 0;
    p->mark = 0;
    p->before = 0;
    p->after = 8;
    caret.i = 0;
    anchor = caret;
}

int docx_load(const char *path)
{
    int marking = doc_tracking; /* switched on only once all is read, so nothing read counts as typed */
    long zn;
    u8 *z = file_read(path, &zn);
    if (!z) return 0;
    long xn;
    u8 *xml = zip_extract(z, zn, "word/document.xml", &xn);
    if (!xml) {
        free(z);
        return 0;
    }
    lift_textboxes((char *)xml);
    xn = (long)strlen((char *)xml);
    if (inserting)
        make_room();
    else
        doc_reset();
    RS s;
    memset(&s, 0, sizeof s);
    s.first_para = 1;
    s.first_read = caret.p;
    long nxn = 0;
    u8 *numxml = zip_extract(z, zn, "word/numbering.xml", &nxn);
    s.numxml = (const char *)numxml;
    long rn = 0;
    u8 *rels = zip_extract(z, zn, "word/_rels/document.xml.rels", &rn);
    s.rels = (const char *)rels;
    s.zip = z;
    s.zipn = zn;
    long fn = 0, en = 0;
    u8 *footxml = zip_extract(z, zn, "word/footnotes.xml", &fn), *endxml = zip_extract(z, zn, "word/endnotes.xml", &en);
    s.footxml = (const char *)footxml;
    s.endxml = (const char *)endxml;
    {
        long sn = 0;
        u8 *st = zip_extract(z, zn, "word/styles.xml", &sn);
        for (int i = 0; st && i < 3; i++) {
            char id[32];
            snprintf(id, sizeof id, "w:styleId=\"Heading%d\"", i + 1);
            const char *at = strstr((const char *)st, id), *end = at ? strstr(at, "</w:style>") : NULL;
            const char *b = at ? strstr(at, "<w:b/>") : NULL;
            s.bold_head[i] = b && end && b < end;
        }
        s.styles = (const char *)st;
        long pn = 0;
        u8 *prefs = zip_extract(z, zn, "word/settings.xml", &pn);
        marking = prefs && strstr((const char *)prefs, "<w:trackRevisions") != NULL;
        free(prefs);
        long tn = 0;
        u8 *th = zip_extract(z, zn, "word/theme/theme1.xml", &tn);
        s.dflt = fmt_default();
        read_default((const char *)st, (const char *)th, &s.dflt);
        free(th);
        s.base = curfmt = s.dflt;
    }
    XML_Parser p = XML_ParserCreate(NULL);
    if (!p) {
        free(numxml);
        free(footxml);
        free(endxml);
        free((void *)s.styles);
        free(xml);
        free(z);
        return 0;
    }
    read_notes(z, zn);
    XML_SetUserData(p, &s);
    XML_SetElementHandler(p, on_start, on_end);
    XML_SetCharacterDataHandler(p, on_chars);
    int ok = XML_Parse(p, (char *)xml, xn, 1) != XML_STATUS_ERROR;
    XML_ParserFree(p);
    for (int i = 0; i < D.n; i++) { /* the tall letter is kept at the size of the words beside it */
        Para *q = &D.p[i];
        if (!q->drop || q->len < 2) continue;
        Fmt f = fmt_of(q->f[0]);
        f.size2 = fmt_of(q->f[1]).size2;
        q->f[0] = fmt_intern(f);
        q->dirty = 1;
    }
    if (!inserting && D.p[D.n - 1].tbl) { /* somewhere to type after a table */
        caret.p = D.n - 1;
        caret.i = D.p[caret.p].len;
        anchor = caret;
        ed_newline();
        D.p[caret.p].tbl = 0;
        D.p[caret.p].len = 0;
    }
    free(s.text.b);
    free(s.omml.b);
    free(s.sect.b);
    free(s.sdt.b);
    doc_tracking = marking, ed_rev = 0;
    /* only the lines just read: a file put into a document leaves the rest as it was */
    for (int i = s.first_read; i <= caret.p && i < D.n; i++)
        D.p[i].box = 0, D.p[i].prev = 0;
    for (int k = 0; k < s.nends; k++)
        if (s.ends[k].para < D.n) D.p[s.ends[k].para].prev |= s.ends[k].rev;
    for (int k = 0; k < s.nboxed; k++)
        for (int i = s.boxed[k].from; i <= s.boxed[k].to && i < D.n; i++)
            D.p[i].box = s.boxed[k].box;
    for (int i = 0; i < s.nbreaks; i++)
        if (s.breaks[i].para < D.n) D.p[s.breaks[i].para].sect = s.breaks[i].id;
    free(numxml);
    free(footxml);
    free(endxml);
    free((void *)s.styles);
    {
        char *sect = strstr((char *)xml, "<w:sectPr");
        while (sect) {
            char *n = strstr(sect + 1, "<w:sectPr");
            if (!n) break;
            sect = n;
        }
        char *e = sect ? strstr(sect, "</w:sectPr>") : NULL;
        if (e) {
            *e = 0;
            PG.pagenum = 0;
            PG.header[0] = 0;
            PG.mark = 0;
            PG.footer[0] = 0;
            if (strstr(sect, "headerReference")) {
                long hn = 0;
                u8 *hx =
                    zip_extract(z, zn, default_part((char *)sect, rels, "<w:headerReference", "word/header1.xml"), &hn);
                if (hx) {
                    const char *tp = strstr((char *)hx, "<v:textpath"), *str = tp ? strstr(tp, "string=\"") : NULL;
                    for (int i = 1; str && i < NWATERMARKS; i++)
                        if (!strncmp(str + 8, WATERMARKS[i], strlen(WATERMARKS[i]))) PG.mark = i;
                    part_text((char *)hx, PG.header, sizeof PG.header);
                }
                free(hx);
            }
            if (strstr(sect, "footerReference")) {
                long fn = 0;
                u8 *ft =
                    zip_extract(z, zn, default_part((char *)sect, rels, "<w:footerReference", "word/footer1.xml"), &fn);
                if (ft) {
                    if (strstr((char *)ft, "PAGE")) PG.pagenum = 1;
                    char *count = strstr((char *)ft, "NUMPAGES");
                    if (count) { /* "Page 3 of 7": the whole line is the number, none of it the footer's words */
                        PG.pagenum = 2;
                        char *from = count, *to = strstr(count, "</w:p>");
                        while (from > (char *)ft && strncmp(from, "<w:p>", 5) && strncmp(from, "<w:p ", 5))
                            from--;
                        if (to) memset(from, ' ', to + 6 - from);
                    }
                    /* a field's last result is not the footer's own words */
                    for (char *c = strstr((char *)ft, "<w:fldSimple"); c; c = strstr(c, "<w:fldSimple")) {
                        char *e = strstr(c, "</w:fldSimple>");
                        if (!e) break;
                        memset(c, ' ', e - c);
                        c = e;
                    }
                    for (char *c = strstr((char *)ft, "\"separate\""); c; c = strstr(c, "\"separate\"")) {
                        char *e = strstr(c, "\"end\"");
                        if (!e) break;
                        memset(c, ' ', e - c);
                        c = e;
                    }
                    part_text((char *)ft, PG.footer, sizeof PG.footer);
                }
                free(ft);
            }

            const char *pz = strstr(sect, "<w:pgSz");
            const char *pm = strstr(sect, "<w:pgMar");
            PG.border = strstr(sect, "<w:pgBorders") != NULL;
            PG.linenums = strstr(sect, "<w:lnNumType") != NULL;
            PG.titlepg = strstr(sect, "<w:titlePg") != NULL;
            PG.runs_on = strstr(sect, "<w:type w:val=\"continuous\"") != NULL;
            const char *gut = strstr(sect, "w:gutter=\""), *va = strstr(sect, "<w:vAlign w:val=\"");
            int wide = gut ? atoi(gut + 10) : 0;
            PG.gutter = wide > 0 && wide < 30000 ? (u16)wide : 0;
            PG.valign[0] = 0;
            if (va) {
                va += strlen("<w:vAlign w:val=\"");
                size_t len = strcspn(va, "\"<>&");
                if (va[len] == '"' && len < sizeof PG.valign) memcpy(PG.valign, va, len), PG.valign[len] = 0;
            }
            PG.numfmt = PG.numfrom = 0;
            char *nt = strstr(sect, "<w:pgNumType"), *ne = nt ? strchr(nt, '>') : NULL;
            if (ne) {
                *ne = 0; /* look no further than the tag itself */
                static const char *const style[4] = {"\"lowerRoman\"", "\"upperRoman\"", "\"lowerLetter\"",
                                                     "\"upperLetter\""};
                for (int i = 0; i < 4; i++)
                    if (strstr(nt, style[i])) PG.numfmt = i + 1;
                const char *st = strstr(nt, "w:start=\"");
                int from = st ? whole(st + 9) : -1;
                if (from >= 0 && from < 100000) PG.numfrom = from + 1;
                *ne = '>';
            }
            const char *pc = strstr(sect, "<w:cols ");
            const char *num = pc ? strstr(pc, "w:num=\"") : NULL;
            PG.two = num && num < strchr(pc, '>') && whole(num + 7) >= 2;
            int many = PG.two ? whole(num + 7) : 0;
            PG.ncols = many > 2 && many <= 45 ? (u8)many : 0;
            const char *sep = pc ? strstr(pc, "w:sep=\"") : NULL;
            PG.colsep = sep && sep < strchr(pc, '>') && (sep[7] == '1' || sep[7] == 't');
#define TW(str, key, dst)                                                                                              \
    do {                                                                                                               \
        const char *q = strstr(str, key);                                                                              \
        if (q) {                                                                                                       \
            q += strlen(key);                                                                                          \
            if (*q == '"') q++;                                                                                        \
            float v = atof(q);                                                                                         \
            if (v > 0) dst = v / 20.f;                                                                                 \
        }                                                                                                              \
    } while (0)
            if (pz) {
                TW(pz, "w:w=", PG.w);
                TW(pz, "w:h=", PG.h);
            }
            if (pm) {
                TW(pm, "w:top=", PG.mt);
                TW(pm, "w:bottom=", PG.mb);
                TW(pm, "w:left=", PG.ml);
                TW(pm, "w:right=", PG.mr);
            }
            /* Word's own limits: a page of 0.5 to 22 inches, margins that leave a text area. */
#define CLAMP(v, lo, hi)                                                                                               \
    do {                                                                                                               \
        if (!((v) >= (lo))) (v) = (lo);                                                                                \
        if ((v) > (hi)) (v) = (hi);                                                                                    \
    } while (0)
            CLAMP(PG.w, 36, 1584);
            CLAMP(PG.h, 36, 1584);
            CLAMP(PG.mt, 0, PG.h * 0.4f);
            CLAMP(PG.mb, 0, PG.h * 0.4f);
            CLAMP(PG.ml, 0, PG.w * 0.4f);
            CLAMP(PG.mr, 0, PG.w * 0.4f);
        }
    }
    free(rels);
    free(xml);
    free(z);
    for (int i = 0; i < D.n; i++)
        D.p[i].dirty = 1;
    if (inserting) /* the caret is left after what came in */
        doc_modified = 1;
    else {
        caret.p = caret.i = anchor.p = anchor.i = 0;
        curfmt = fmt_default();
        if (D.n && D.p[0].len) curfmt = fmt_of(D.p[0].f[0]);
        doc_modified = 0;
    }
    doc_layout();
    return ok;
}

int docx_insert(const char *path)
{
    if (D.p[caret.p].tbl) return 0; /* a document can't go inside a table */
    Page page = PG;                 /* the open document keeps its own paper, header and footer */
    Fmt fmt = curfmt;
    inserting = 1;
    int ok = docx_load(path);
    inserting = 0;
    PG = page;
    curfmt = fmt;
    doc_layout();
    return ok;
}

/* ================================================================= writer */
static void put_rpr(Buf *b, Fmt f)
{
    char t[96];
    buf_s(b, "<w:rPr>");
    if (f.link) buf_s(b, "<w:rStyle w:val=\"Hyperlink\"/>");
    const char *face = f.face && f.face <= nfaces ? faces[f.face - 1] : font_names[f.font & 3];
    static const char *const scripts[3] = {"<w:rFonts w:ascii=\"", "\" w:hAnsi=\"", "\" w:cs=\""};
    for (int i = 0; i < 3; i++) {
        buf_s(b, scripts[i]);
        buf_esc(b, face, strlen(face));
    }
    buf_s(b, "\"/>");
    if (f.flags & F_B) buf_s(b, "<w:b/>");
    if (f.flags & F_I) buf_s(b, "<w:i/>");
    if (f.flags & F_CAPS) buf_s(b, "<w:caps/>");
    if (f.flags & F_SMALL) buf_s(b, "<w:smallCaps/>");
    if (f.flags & F_S) buf_s(b, "<w:strike/>");
    if (f.flags & F_DSTRIKE) buf_s(b, "<w:dstrike/>");
    for (int i = 0; i < 4; i++)
        if (f.effects & 1 << i) {
            snprintf(t, sizeof t, "<w:%s/>", effect_names[i]);
            buf_s(b, t);
        }
    put_extra(b, f.extra, "noProof");
    if (f.flags & F_HIDDEN) buf_s(b, "<w:vanish/>");
    put_extra(b, f.extra, "webHidden");
    if (f.color) {
        snprintf(t, sizeof t, "<w:color w:val=\"%06X\"/>", (unsigned)(f.color & 0xFFFFFF));
        buf_s(b, t);
    }
    if (f.track) {
        snprintf(t, sizeof t, "<w:spacing w:val=\"%d\"/>", f.track);
        buf_s(b, t);
    }
    if (f.scale) {
        snprintf(t, sizeof t, "<w:w w:val=\"%d\"/>", f.scale);
        buf_s(b, t);
    }
    put_extra(b, f.extra, "kern");
    put_extra(b, f.extra, "position");
    snprintf(t, sizeof t, "<w:sz w:val=\"%d\"/><w:szCs w:val=\"%d\"/>", f.size2, f.size2);
    buf_s(b, t);
    if (f.flags & F_HL) {
        buf_s(b, "<w:highlight w:val=\"");
        buf_s(b, hl_words[f.hl < HL_COUNT ? f.hl : 0]);
        buf_s(b, "\"/>");
    }
    if (f.flags & F_DBLU)
        buf_s(b, "<w:u w:val=\"double\"/>");
    else if (f.flags & F_U) {
        snprintf(t, sizeof t, "<w:u w:val=\"%s\"/>", ulines[f.uline < NULINES ? f.uline : 0]);
        buf_s(b, t);
    }
    put_extra(b, f.extra, "bdr");
    put_extra(b, f.extra, "shd");
    if (f.flags & F_SUP) buf_s(b, "<w:vertAlign w:val=\"superscript\"/>");
    if (f.flags & F_SUB) buf_s(b, "<w:vertAlign w:val=\"subscript\"/>");
    if (f.rtl & 1) buf_s(b, "<w:rtl/>");
    put_extra(b, f.extra, "em");
    if (f.lang && f.lang <= nlangs) {
        buf_s(b, "<w:lang");
        buf_s(b, langs[f.lang - 1]);
        buf_s(b, "/>");
    }
    buf_s(b, "</w:rPr>");
}

static const char *style_ids[ST_COUNT] = {"Normal", "Title", "Heading1", "Heading2", "Heading3"};

static int pic_is_png(int i)
{
    return doc_pics[i].n > 4 && doc_pics[i].data[0] == 0x89;
}

static int drawn_n; /* drawings written so far: each needs a number of its own, even two of one picture */

static void write_pic(Buf *b, const Para *p)
{
    int own = ++drawn_n;
    char cut[120] = "";
    const int *cr = p->crop;
    if (cr[0] || cr[1] || cr[2] || cr[3])
        snprintf(cut, sizeof cut, "<a:srcRect l=\"%d\" t=\"%d\" r=\"%d\" b=\"%d\"/>", cr[0], cr[1], cr[2], cr[3]);
    char t[1400];
    long cx = (long)(p->pw * 12700), cy = (long)(p->ph * 12700);
    snprintf(t, sizeof t,
             "<w:r><w:drawing><wp:inline><wp:extent cx=\"%ld\" cy=\"%ld\"/><wp:docPr id=\"%d\" name=\"Picture %d\"", cx,
             cy, own, own);
    buf_s(b, t);
    const char *alt = doc_pics[p->pic - 1].alt;
    if (alt[0]) {
        buf_s(b, " descr=\"");
        buf_esc(b, alt, strlen(alt));
        buf_s(b, "\"");
    }
    snprintf(t, sizeof t,
             "/>"
             "<a:graphic xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\">"
             "<a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
             "<pic:pic xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
             "<pic:nvPicPr><pic:cNvPr id=\"%d\" name=\"Picture %d\"/><pic:cNvPicPr/></pic:nvPicPr>"
             "<pic:blipFill><a:blip r:embed=\"rIdP%d\"/>%s<a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
             "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"%ld\" cy=\"%ld\"/></a:xfrm>"
             "<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr></pic:pic>"
             "</a:graphicData></a:graphic></wp:inline></w:drawing></w:r>",
             own, own, p->pic, cut, cx, cy);
    buf_s(b, t);
}

static Buf notes_xml;   /* comments.xml, gathered as the paragraphs are written */
static Buf feet_xml[2]; /* footnotes.xml and endnotes.xml, the same way */
static int feet_n[2];
static int notes_n;

static int framing; /* writing the one-letter paragraph Word frames as a drop cap */

static int own_element(u32 c)
{
    const char *font;
    u32 code;
    return c == '\t' || c == '\n' || c == 0xAD || c == 0x2011 || sym_named(c, &font, &code);
}

/* whether what a cross-reference points at will be in the file */
static int field_target_there(const char *instr)
{
    const char *w = instr + strspn(instr, " ");
    if (strncasecmp(w, "REF ", 4) && strncasecmp(w, "PAGEREF ", 8)) return 1;
    w += strcspn(w, " ");
    w += strspn(w, " ");
    return mark_find(w, (int)strcspn(w, " \\")) >= 0;
}

static int rev_ids; /* numbers for the changes written */

static void open_rev(Buf *b, const char *tag, int id)
{
    if (id > doc_nrevs) id = 0;
    const Rev *r = id ? &doc_revs[id - 1] : NULL;
    char t[48];
    snprintf(t, sizeof t, "<%s w:id=\"%d\" w:author=\"", tag, ++rev_ids + 20000);
    buf_s(b, t);
    if (r) buf_esc(b, r->who, strlen(r->who));
    if (r && r->when[0]) {
        buf_s(b, "\" w:date=\"");
        buf_esc(b, r->when, strlen(r->when));
    }
    buf_s(b, "\">");
}

static void write_para(Buf *b, const Para *p, int from, int to)
{
    char t[160];
    if (!from && to > 1 && !framing && drop_size(p)) {
        Para letter = *p, rest = *p;
        u16 big[1];
        Fmt f = fmt_of(p->f[0]);
        f.size2 = (int)(drop_size(p) * 2 + 0.5f);
        big[0] = fmt_intern(f);
        letter.f = big;
        letter.len = 1;
        letter.drop = 0;
        letter.after = 0;
        framing = 1;
        write_para(b, &letter, 0, 1);
        framing = 0;
        rest.drop = 0;
        rest.before = 0;
        rest.pagebreak = 0;
        rest.note = 0;
        write_para(b, &rest, 1, to);
        return;
    }
    buf_s(b, "<w:p><w:pPr>");
    if (p->style > 0 && p->style < ST_COUNT) {
        snprintf(t, sizeof t, "<w:pStyle w:val=\"%s\"/>", style_ids[p->style]);
        buf_s(b, t);
    }
    if (p->keep & KEEP_NEXT && !framing) buf_s(b, "<w:keepNext/>");
    if (p->keep & KEEP_LINES && !framing) buf_s(b, "<w:keepLines/>");
    if (framing) buf_s(b, "<w:keepNext/>");
    if (p->pagebreak) buf_s(b, "<w:pageBreakBefore/>");
    if (framing)
        buf_s(b, "<w:framePr w:dropCap=\"drop\" w:lines=\"3\" w:wrap=\"around\" w:vAnchor=\"text\""
                 " w:hAnchor=\"text\"/>");
    if (p->keep & KEEP_NOWIDOW) buf_s(b, "<w:widowControl w:val=\"0\"/>");
    if (p->list) {
        snprintf(t, sizeof t, "<w:numPr><w:ilvl w:val=\"%d\"/><w:numId w:val=\"%d\"/></w:numPr>", p->indent, p->list);
        buf_s(b, t);
    }
    if (p->hr == 2)
        buf_s(b, "<w:pBdr><w:top w:val=\"single\" w:sz=\"6\" w:space=\"1\" w:color=\"auto\"/>"
                 "<w:left w:val=\"single\" w:sz=\"6\" w:space=\"4\" w:color=\"auto\"/>"
                 "<w:bottom w:val=\"single\" w:sz=\"6\" w:space=\"1\" w:color=\"auto\"/>"
                 "<w:right w:val=\"single\" w:sz=\"6\" w:space=\"4\" w:color=\"auto\"/></w:pBdr>");
    else if (p->hr)
        buf_s(b, "<w:pBdr><w:bottom w:val=\"single\" w:sz=\"6\" w:space=\"1\" w:color=\"auto\"/></w:pBdr>");
    if (p->shade) {
        snprintf(t, sizeof t, "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"%06X\"/>", p->shade & 0xFFFFFF);
        buf_s(b, t);
    }
    if (p->tabs && !p->tbl) {
        static const char *const kinds[] = {"left", "center", "right", "decimal"};
        static const char *const leads[] = {"", " w:leader=\"dot\"", " w:leader=\"hyphen\"",
                                            " w:leader=\"underscore\""};
        const TabSet *ts = &doc_tabs[p->tabs - 1];
        buf_s(b, "<w:tabs>");
        for (int k = 0; k < ts->n; k++) {
            snprintf(t, sizeof t, "<w:tab w:val=\"%s\"%s w:pos=\"%d\"/>", kinds[ts->kind[k] & 3],
                     leads[ts->lead[k] & 3], ts->pos[k]);
            buf_s(b, t);
        }
        buf_s(b, "</w:tabs>");
    }
    if (p->keep & KEEP_NOHYPH) buf_s(b, "<w:suppressAutoHyphens/>");
    if (p->keep & KEEP_BIDI) buf_s(b, "<w:bidi/>");
    snprintf(t, sizeof t, "<w:spacing w:before=\"%d\" w:after=\"%d\"", (int)(p->before * 20), (int)(p->after * 20));
    buf_s(b, t);
    if (p->spread) {
        snprintf(t, sizeof t, " w:line=\"%d\" w:lineRule=\"auto\"", p->spread * 24);
        buf_s(b, t);
    }
    buf_s(b, "/>");
    if (p->indent || p->first || p->rind || indent_from_file(p)) {
        char lead[32];
        snprintf(lead, sizeof lead, " w:firstLine=\"%d\"", p->firstw ? p->firstw : 720);
        int hang = p->first == 2 && !p->list;
        snprintf(t, sizeof t, "<w:ind w:left=\"%d\"%s/>", (p->indent + hang) * 720 + (p->list ? 720 : 0),
                 hang                   ? " w:hanging=\"720\""
                 : p->first && !p->list ? lead
                                        : "");
        if (indent_from_file(p)) {
            if (p->first == 2)
                snprintf(t, sizeof t, "<w:ind w:left=\"%d\" w:hanging=\"%d\"/>", p->inw, p->hangw);
            else
                snprintf(t, sizeof t, "<w:ind w:left=\"%d\"%s/>", p->inw, p->first ? lead : "");
        }
        if (p->rind) { /* into the element just written */
            char *end = strstr(t, "/>");
            if (end) snprintf(end, sizeof t - (end - t), " w:right=\"%d\"/>", p->rind);
        }
        buf_s(b, t);
    }
    if (p->keep & KEEP_TIGHT) buf_s(b, "<w:contextualSpacing/>");
    if (p->align) {
        snprintf(t, sizeof t, "<w:jc w:val=\"%s\"/>",
                 p->align == AL_CENTER  ? "center"
                 : p->align == AL_RIGHT ? "right"
                                        : "both");
        buf_s(b, t);
    }
    if (p->prev && !p->tbl && to >= p->len) { /* a tracked change to the break itself */
        buf_s(b, "<w:rPr>");
        if (p->prev & 255) open_rev(b, "w:ins", p->prev & 255), buf_s(b, "</w:ins>");
        if (p->prev >> 8) open_rev(b, "w:del", p->prev >> 8), buf_s(b, "</w:del>");
        buf_s(b, "</w:rPr>");
    }
    if (p->sect && !p->tbl && !from && p->sect <= nsects) buf_s(b, sects[p->sect - 1]); /* last in the list */
    buf_s(b, "</w:pPr>");
    int cell = 0;
    for (int k = 0; p->tbl && k < from && k < p->len; k++)
        cell += p->t[k] == '\t';
    static int skip_row; /* a copy of a row already written: its names are spoken for */
    int marked = p->mark && (p->tbl || !from) && p->mark < sizeof mark_done;
    if (marked && !cell) skip_row = mark_done[p->mark], mark_done[p->mark] = 1;
    marked = marked && !skip_row;
    int mark_from = mark_ids;
    if (marked)
        for (const char *m = mark_names(p->mark); *m;) {
            int n = (int)strcspn(m, " "), len = (int)strcspn(m, " ~");
            if ((len < n ? atoi(m + len + 1) : 0) == cell) {
                char t[260];
                snprintf(t, sizeof t, "<w:bookmarkStart w:id=\"%d\" w:name=\"%.*s\"/>", mark_ids++, len, m);
                buf_s(b, t);
            }
            m += n + (m[n] == ' ');
        }
    int note = p->note && !from ? ++notes_n : 0;
    if (note) {
        char m[160];
        snprintf(m, sizeof m, "<w:commentRangeStart w:id=\"%d\"/>", note - 1);
        buf_s(b, m);
        snprintf(m, sizeof m, "<w:comment w:id=\"%d\" w:author=\"", note - 1);
        buf_s(&notes_xml, m);
        const char *who = doc_authors[p->note - 1][0] ? doc_authors[p->note - 1] : "WiiWord";
        buf_esc(&notes_xml, who, strlen(who));
        buf_s(&notes_xml, "\"><w:p><w:r><w:t xml:space=\"preserve\">");
        const char *c = doc_notes[p->note - 1];
        buf_esc(&notes_xml, c, strlen(c));
        buf_s(&notes_xml, "</w:t></w:r></w:p></w:comment>");
    }
    int i = from;
    int open = 0;    /* the link the runs are inside */
    int infield = 0; /* and the field */
    while (i < to) {
        u16 fid = p->f[i];
        int j = i;
        while (j < to && p->f[j] == fid)
            j++;
        Fmt f = fmt_of(fid);
        if (f.foot && doc_feet[f.foot - 1]) { /* the number is Word's to make; only the reference goes */
            if (infield) close_field(b, infield), infield = 0;
            if (open) buf_s(b, "</w:hyperlink>"), open = 0;
            while (j < to && fmt_of(p->f[j]).foot == f.foot)
                j++;
            int end = doc_feet_end[f.foot - 1], id = ++feet_n[end];
            const char *tag = end ? "endnote" : "footnote";
            char m[240];
            snprintf(m, sizeof m,
                     "<w:r><w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr><w:%sReference w:id=\"%d\"/></w:r>", tag,
                     id);
            buf_s(b, m);
            Buf *to_part = &feet_xml[end];
            snprintf(m, sizeof m, "<w:%s w:id=\"%d\">", tag, id);
            buf_s(to_part, m);
            const char *words = doc_feet[f.foot - 1];
            for (int first = 1;; first = 0) {
                const char *nl = strchr(words, '\n');
                buf_s(to_part, "<w:p>");
                if (first) {
                    snprintf(m, sizeof m,
                             "<w:r><w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr><w:%sRef/></w:r>"
                             "<w:r><w:t xml:space=\"preserve\"> </w:t></w:r>",
                             tag);
                    buf_s(to_part, m);
                }
                buf_s(to_part, "<w:r><w:t xml:space=\"preserve\">");
                buf_esc(to_part, words, nl ? (int)(nl - words) : (int)strlen(words));
                buf_s(to_part, "</w:t></w:r></w:p>");
                if (!nl) break;
                words = nl + 1;
            }
            snprintf(m, sizeof m, "</w:%s>", tag);
            buf_s(to_part, m);
            i = j;
            continue;
        }
        int field = f.rtl >> 2 <= nfields ? f.rtl >> 2 : 0;
        int eq = field_eq(field);
        if (eq >= 0) {
            int len = eqs[eq].len;
            if (i + len <= to && !memcmp(p->t + i, eqs[eq].text, len * 4)) { /* still as it was made: put back */
                if (infield) close_field(b, infield), infield = 0;
                if (open) buf_s(b, "</w:hyperlink>"), open = 0;
                buf_s(b, eqs[eq].xml);
                i += len;
                continue;
            }
            for (int k = i + 1; k < j && k + len <= to; k++) /* typed before it: that goes as words first */
                if (!memcmp(p->t + k, eqs[eq].text, len * 4)) j = k;
        }
        if (field && fields[field - 1][0] == 1) field = 0;
        if (field && !field_target_there(fields[field - 1])) field = 0;
        if (infield && (field != infield || f.link != open)) close_field(b, infield), infield = 0;
        if (f.link != open) {
            if (open) buf_s(b, "</w:hyperlink>");
            if (f.link) {
                char h[48];
                const char *url = link_url(f.link);
                if (url[0] == '#') {
                    buf_s(b, "<w:hyperlink w:anchor=\"");
                    buf_esc(b, url + 1, strlen(url + 1));
                    buf_s(b, "\">");
                } else {
                    snprintf(h, sizeof h, "<w:hyperlink r:id=\"rIdL%d\">", f.link);
                    buf_s(b, h);
                }
            }
            open = f.link;
        }
        if (field && !infield) {
            open_field(b, field);
            infield = field;
        }
        if (f.rev & 255) open_rev(b, "w:ins", f.rev & 255);
        if (f.rev >> 8) open_rev(b, "w:del", f.rev >> 8);
        /* split the run at tabs, soft breaks and the characters that are elements of their own */
        int k = i;
        while (k < j) {
            if (own_element(p->t[k])) {
                buf_s(b, "<w:r>");
                put_rpr(b, f);
                const char *font;
                u32 code;
                if (sym_named(p->t[k], &font, &code)) {
                    buf_s(b, "<w:sym w:font=\"");
                    buf_esc(b, font, strlen(font));
                    char t[32];
                    snprintf(t, sizeof t, "\" w:char=\"%04X\"/>", (unsigned)code);
                    buf_s(b, t);
                } else
                    buf_s(b, p->t[k] == '\t'     ? "<w:tab/>"
                             : p->t[k] == 0xAD   ? "<w:softHyphen/>"
                             : p->t[k] == 0x2011 ? "<w:noBreakHyphen/>"
                             : f.rtl & 2         ? "<w:br w:type=\"column\"/>"
                                                 : "<w:br/>");
                buf_s(b, "</w:r>");
                k++;
                continue;
            }
            int m = k;
            Buf tx = {0};
            while (m < j && !own_element(p->t[m])) {
                buf_u8(&tx, p->t[m]);
                m++;
            }
            if (tx.bad) b->bad = 1;
            buf_s(b, "<w:r>");
            put_rpr(b, f);
            buf_s(b, f.rev >> 8 ? "<w:delText xml:space=\"preserve\">" : "<w:t xml:space=\"preserve\">");
            if (tx.b) buf_esc(b, (char *)tx.b, tx.n);
            buf_s(b, f.rev >> 8 ? "</w:delText></w:r>" : "</w:t></w:r>");
            free(tx.b);
            k = m;
        }
        if (f.rev >> 8) buf_s(b, "</w:del>");
        if (f.rev & 255) buf_s(b, "</w:ins>");
        i = j;
    }
    if (infield) close_field(b, infield);
    if (open) buf_s(b, "</w:hyperlink>");
    if (p->pic) write_pic(b, p);
    for (int id = mark_from; marked && id < mark_ids; id++) {
        char t[48];
        snprintf(t, sizeof t, "<w:bookmarkEnd w:id=\"%d\"/>", id);
        buf_s(b, t);
    }
    if (note) {
        char m[160];
        snprintf(m, sizeof m, "<w:commentRangeEnd w:id=\"%d\"/><w:r><w:commentReference w:id=\"%d\"/></w:r>", note - 1,
                 note - 1);
        buf_s(b, m);
    }
    buf_s(b, "</w:p>");
}

/* the rows that follow each other with the same number of cells */
static int write_table(Buf *b, int first)
{
    int cols = D.p[first].tbl, i = first;
    char t[96];
    float across = (PG.w - PG.ml - PG.mr) * 20; /* the table's width, in twentieths of a point */
    buf_s(b, "<w:tbl><w:tblPr><w:tblW w:w=\"0\" w:type=\"auto\"/><w:tblBorders>");
    static const char *side[] = {"top", "left", "bottom", "right", "insideH", "insideV"};
    for (int k = 0; k < 6; k++) {
        snprintf(t, sizeof t, "<w:%s w:val=\"single\" w:sz=\"4\" w:color=\"808080\"/>", side[k]);
        buf_s(b, t);
    }
    buf_s(b, "</w:tblBorders></w:tblPr><w:tblGrid>");
    for (int k = 0; k < cols; k++) {
        snprintf(t, sizeof t, "<w:gridCol w:w=\"%d\"/>",
                 (int)(cell_x(&D.p[first], k + 1, across) - cell_x(&D.p[first], k, across) + 0.5f));
        buf_s(b, t);
    }
    buf_s(b, "</w:tblGrid>");
    for (; i < D.n && D.p[i].tbl == cols; i++) {
        const Para *p = &D.p[i];
        int at = 0;
        buf_s(b, "<w:tr>");
        int heading = i == first && p->heads;
        if (heading || p->minh) {
            buf_s(b, "<w:trPr>");
            if (p->minh) {
                snprintf(t, sizeof t, "<w:trHeight w:val=\"%d\"/>", p->minh);
                buf_s(b, t);
            }
            if (heading) buf_s(b, "<w:tblHeader/>");
            buf_s(b, "</w:trPr>");
        }
        for (int k = 0; k < cols; k++) {
            int end = at < p->len ? at : p->len;
            while (end < p->len && (p->t[end] != '\t' || k == cols - 1))
                end++;
            if (cell_joined(p, k, 0)) { /* written as part of the cell it belongs to */
                at = end + 1;
                continue;
            }
            int span = cell_across(p, k);
            snprintf(t, sizeof t, "<w:tc><w:tcPr><w:tcW w:w=\"%d\" w:type=\"dxa\"/>",
                     (int)(cell_x(p, k + span, across) - cell_x(p, k, across) + 0.5f));
            buf_s(b, t);
            if (span > 1) {
                snprintf(t, sizeof t, "<w:gridSpan w:val=\"%d\"/>", span);
                buf_s(b, t);
            }
            if (cell_joined(p, k, 1))
                buf_s(b, "<w:vMerge/>");
            else if (i + 1 < D.n && D.p[i + 1].tbl == cols && cell_joined(&D.p[i + 1], k, 1))
                buf_s(b, "<w:vMerge w:val=\"restart\"/>");
            if (cell_fill(p, k)) {
                snprintf(t, sizeof t, "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"%06X\"/>",
                         cell_fill(p, k) & 0xFFFFFF);
                buf_s(b, t);
            }
            if (k < 32 && ((p->vmid | p->vend) >> k & 1))
                buf_s(b, p->vend >> k & 1 ? "<w:vAlign w:val=\"bottom\"/>" : "<w:vAlign w:val=\"center\"/>");
            buf_s(b, "</w:tcPr>");
            write_para(b, p, at < p->len ? at : p->len, end);
            buf_s(b, "</w:tc>");
            at = end + 1;
        }
        buf_s(b, "</w:tr>");
    }
    buf_s(b, "</w:tbl>");
    return i;
}

static const char *NS = "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
                        "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" "
                        "xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\" "
                        "xmlns:m=\"http://schemas.openxmlformats.org/officeDocument/2006/math\" "
                        "xmlns:w14=\"http://schemas.microsoft.com/office/word/2010/wordml\" "
                        "xmlns:mc=\"http://schemas.openxmlformats.org/markup-compatibility/2006\" mc:Ignorable=\"w14\"";

int docx_save(const char *path)
{
    memset(mark_done, 0, sizeof mark_done), mark_ids = 0, rev_ids = 0;
    static u8 box_done[MAXBOX + 1];
    memset(box_done, 0, sizeof box_done);
    Buf doc = {0}, out = {0};
    notes_xml.n = 0, notes_xml.bad = 0;
    notes_n = 0;
    drawn_n = 0;
    for (int end = 0; end < 2; end++) {
        const char *part = end ? "endnote" : "footnote";
        char m[520];
        feet_xml[end].n = 0, feet_xml[end].bad = 0, feet_n[end] = 0;
        snprintf(
            m, sizeof m,
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
            "<w:%ss xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
            "<w:%s w:type=\"separator\" w:id=\"-1\"><w:p><w:r><w:separator/></w:r></w:p></w:%s>"
            "<w:%s w:type=\"continuationSeparator\" w:id=\"0\"><w:p><w:r><w:continuationSeparator/></w:r></w:p></w:%s>",
            part, part, part, part, part);
        buf_s(&feet_xml[end], m);
    }
    buf_s(&notes_xml, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
                      "<w:comments xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">");
    static ZEnt ents[14 + MAXPICS + MAXHPART * (2 + MAXHPIC)];
    int ne = 0;
    char t[512];
    buf_s(&doc, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<w:document ");
    buf_s(&doc, NS);
    if (PG.bg) {
        snprintf(t, sizeof t, "><w:background w:color=\"%06X\"/><w:body>", PG.bg & 0xFFFFFF);
        buf_s(&doc, t);
    } else
        buf_s(&doc, "><w:body>");
    int box_end = -1; /* the last paragraph of the content box that is open */
    for (int i = 0; i < D.n;) {
        int box = D.p[i].box;
        if (box_end < 0 && box && box <= nboxes && !box_done[box]) {
            box_end = i;
            for (int k = i + 1; k < D.n && k - box_end <= 20; k++) /* lines pasted into it do not end it */
                if (D.p[k].box == box) box_end = k;
            box_done[box] = strstr(boxes[box - 1], "<w:id ") != NULL; /* one with a number of its own is once only */
            buf_s(&doc, boxes[box - 1]);
            buf_s(&doc, "<w:sdtContent>");
        }
        if (D.p[i].tbl)
            i = write_table(&doc, i);
        else {
            write_para(&doc, &D.p[i], 0, D.p[i].len);
            i++;
        }
        if (box_end >= 0 && i > box_end) buf_s(&doc, "</w:sdtContent></w:sdt>"), box_end = -1;
    }
    snprintf(
        t, sizeof t,
        "<w:sectPr>%s%s%s<w:pgSz w:w=\"%d\" w:h=\"%d\"/><w:pgMar w:top=\"%d\" w:right=\"%d\" w:bottom=\"%d\" w:left=\"%d\" w:header=\"708\" w:footer=\"708\" w:gutter=\"%d\"/>",
        PG.header[0] || PG.mark ? "<w:headerReference w:type=\"default\" r:id=\"rId4\"/>" : "",
        PG.pagenum || PG.footer[0] ? "<w:footerReference w:type=\"default\" r:id=\"rId3\"/>" : "",
        PG.runs_on ? "<w:type w:val=\"continuous\"/>" : "", (int)(PG.w * 20), (int)(PG.h * 20), (int)(PG.mt * 20),
        (int)(PG.mr * 20), (int)(PG.mb * 20), (int)(PG.ml * 20), PG.gutter);
    buf_s(&doc, t);
    if (PG.border) {
        buf_s(&doc, "<w:pgBorders w:offsetFrom=\"page\">");
        static const char *const side[4] = {"top", "left", "bottom", "right"};
        for (int i = 0; i < 4; i++) {
            snprintf(t, sizeof t, "<w:%s w:val=\"single\" w:sz=\"8\" w:space=\"24\" w:color=\"auto\"/>", side[i]);
            buf_s(&doc, t);
        }
        buf_s(&doc, "</w:pgBorders>");
    }
    if (PG.linenums) buf_s(&doc, "<w:lnNumType w:countBy=\"1\" w:restart=\"continuous\"/>");
    if (PG.numfmt || PG.numfrom) {
        static const char *const style[5] = {"decimal", "lowerRoman", "upperRoman", "lowerLetter", "upperLetter"};
        snprintf(t, sizeof t, "<w:pgNumType w:fmt=\"%s\"", style[PG.numfmt % 5]);
        buf_s(&doc, t);
        if (PG.numfrom) {
            snprintf(t, sizeof t, " w:start=\"%d\"", PG.numfrom - 1);
            buf_s(&doc, t);
        }
        buf_s(&doc, "/>");
    }
    if (PG.two) {
        snprintf(t, sizeof t, "<w:cols w:num=\"%d\" w:space=\"480\"%s/>", PG.ncols ? PG.ncols : 2,
                 PG.colsep ? " w:sep=\"1\"" : "");
        buf_s(&doc, t);
    }
    if (PG.valign[0]) {
        snprintf(t, sizeof t, "<w:vAlign w:val=\"%s\"/>", PG.valign);
        buf_s(&doc, t);
    }
    if (PG.titlepg) buf_s(&doc, "<w:titlePg/>");
    buf_s(&doc, "</w:sectPr></w:body></w:document>");

    static const char ct0[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
        "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
        "<Override PartName=\"/word/numbering.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.numbering+xml\"/>"
        "<Override PartName=\"/word/footer1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.footer+xml\"/>"
        "<Default Extension=\"png\" ContentType=\"image/png\"/>"
        "<Default Extension=\"jpg\" ContentType=\"image/jpeg\"/>"
        "<Override PartName=\"/word/comments.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.comments+xml\"/>"
        "<Override PartName=\"/word/settings.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.settings+xml\"/>"
        "<Override PartName=\"/word/header1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.header+xml\"/>"
        "</Types>";
    static const char rels[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
        "</Relationships>";
    static const char drels0[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/numbering\" Target=\"numbering.xml\"/>"
        "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/footer\" Target=\"footer1.xml\"/>"
        "<Relationship Id=\"rId91\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/comments\" Target=\"comments.xml\"/>"
        "<Relationship Id=\"rId90\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/settings\" Target=\"settings.xml\"/>"
        "<Relationship Id=\"rId4\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/header\" Target=\"header1.xml\"/>";
    static const char quiet[] = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
                                "<w:settings xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
                                "<w:displayBackgroundShape/></w:settings>";
    static const char marking[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<w:settings xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:displayBackgroundShape/><w:trackRevisions/></w:settings>";
    const char *settings = doc_tracking ? marking : quiet;
    Buf dr = {0}, hd = {0}, ftr = {0};
    buf_s(&ftr, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
                "<w:ftr xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">");
    if (PG.footer[0]) {
        buf_s(&ftr, "<w:p><w:pPr><w:jc w:val=\"center\"/></w:pPr><w:r><w:t xml:space=\"preserve\">");
        buf_esc(&ftr, PG.footer, strlen(PG.footer));
        buf_s(&ftr, "</w:t></w:r></w:p>");
    }
    if (PG.pagenum == 2)
        buf_s(&ftr, "<w:p><w:pPr><w:jc w:val=\"center\"/></w:pPr><w:r><w:t xml:space=\"preserve\">Page </w:t></w:r>"
                    "<w:fldSimple w:instr=\" PAGE \"><w:r><w:t>1</w:t></w:r></w:fldSimple>"
                    "<w:r><w:t xml:space=\"preserve\"> of </w:t></w:r>"
                    "<w:fldSimple w:instr=\" NUMPAGES \"><w:r><w:t>1</w:t></w:r></w:fldSimple></w:p>");
    else if (PG.pagenum)
        buf_s(&ftr,
              "<w:p><w:pPr><w:jc w:val=\"center\"/></w:pPr><w:fldSimple w:instr=\" PAGE \"><w:r><w:t>1</w:t></w:r>"
              "</w:fldSimple></w:p>");
    else if (!PG.footer[0])
        buf_s(&ftr, "<w:p/>");
    buf_s(&ftr, "</w:ftr>");
    buf_s(&dr, drels0);
    for (int i = 0; i < doc_npics; i++) {
        snprintf(
            t, sizeof t,
            "<Relationship Id=\"rIdP%d\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" Target=\"media/image%d.%s\"/>",
            i + 1, i + 1, pic_is_png(i) ? "png" : "jpg");
        buf_s(&dr, t);
    }
    for (int i = 1; i <= link_count(); i++) {
        const char *url = link_url(i);
        if (url[0] == '#') continue; /* within the document: no address to name */
        snprintf(
            t, sizeof t,
            "<Relationship Id=\"rIdL%d\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink\" TargetMode=\"External\" Target=\"",
            i);
        buf_s(&dr, t);
        buf_esc(&dr, url, strlen(url));
        buf_s(&dr, "\"/>");
    }
    buf_s(&dr, "</Relationships>");
    buf_s(&hd, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
               "<w:hdr xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
               "xmlns:v=\"urn:schemas-microsoft-com:vml\" xmlns:o=\"urn:schemas-microsoft-com:office:office\">"
               "<w:p><w:pPr><w:jc w:val=\"center\"/></w:pPr><w:r><w:t xml:space=\"preserve\">");
    for (const char *c = PG.header; *c; c++) {
        char one[2] = {*c, 0};
        buf_s(&hd, *c == '&' ? "&amp;" : *c == '<' ? "&lt;" : *c == '>' ? "&gt;" : one);
    }
    buf_s(&hd, "</w:t></w:r></w:p>");
    if (PG.mark) { /* the shape Word itself draws a text watermark with */
        buf_s(
            &hd,
            "<w:p><w:r><w:pict><v:shapetype id=\"_x0000_t136\" coordsize=\"21600,21600\" o:spt=\"136\" "
            "path=\"m,l21600,m,21600r21600,e\"><v:path textpathok=\"t\"/><v:textpath on=\"t\" fitshape=\"t\"/>"
            "</v:shapetype><v:shape id=\"PowerPlusWaterMarkObject\" type=\"#_x0000_t136\" "
            "style=\"position:absolute;margin-left:0;margin-top:0;width:440pt;height:110pt;z-index:-251654144;"
            "mso-position-horizontal:center;mso-position-horizontal-relative:margin;"
            "mso-position-vertical:center;mso-position-vertical-relative:margin\" fillcolor=\"silver\" "
            "stroked=\"f\"><v:fill opacity=\".5\"/><v:textpath style=\"font-family:&quot;Calibri&quot;;font-size:1pt\" "
            "string=\"");
        buf_s(&hd, WATERMARKS[PG.mark]);
        buf_s(&hd, "\"/></v:shape></w:pict></w:r></w:p>");
    }
    buf_s(&hd, "</w:hdr>");
    static const char styles[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"Calibri\" w:hAnsi=\"Calibri\"/><w:sz w:val=\"22\"/></w:rPr></w:rPrDefault></w:docDefaults>"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Title\"><w:name w:val=\"Title\"/><w:basedOn w:val=\"Normal\"/><w:rPr><w:sz w:val=\"56\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Heading1\"><w:name w:val=\"heading 1\"/><w:basedOn w:val=\"Normal\"/><w:pPr><w:keepNext/><w:outlineLvl w:val=\"0\"/></w:pPr><w:rPr><w:color w:val=\"2F5496\"/><w:sz w:val=\"32\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Heading2\"><w:name w:val=\"heading 2\"/><w:basedOn w:val=\"Normal\"/><w:pPr><w:keepNext/><w:outlineLvl w:val=\"1\"/></w:pPr><w:rPr><w:color w:val=\"2F5496\"/><w:sz w:val=\"26\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Heading3\"><w:name w:val=\"heading 3\"/><w:basedOn w:val=\"Normal\"/><w:pPr><w:keepNext/><w:outlineLvl w:val=\"2\"/></w:pPr><w:rPr><w:color w:val=\"1F3763\"/><w:sz w:val=\"24\"/></w:rPr></w:style>"
        "<w:style w:type=\"character\" w:styleId=\"Hyperlink\"><w:name w:val=\"Hyperlink\"/><w:rPr><w:color w:val=\"0563C1\"/><w:u w:val=\"single\"/></w:rPr></w:style>"
        "</w:styles>";
    static const char num_head[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<w:numbering xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">";
    Buf num = {0};
    buf_s(&num, num_head);
    for (int kind = 0; kind < 2; kind++) { /* bullets, then numbers, each nine levels deep */
        static const char *const dot[3] = {"&#8226;", "&#9702;", "&#9642;"};
        static const char *const fmt[3] = {"decimal", "lowerLetter", "lowerRoman"};
        char one[360];
        snprintf(one, sizeof one, "<w:abstractNum w:abstractNumId=\"%d\">", kind);
        buf_s(&num, one);
        for (int lvl = 0; lvl < 9; lvl++) {
            char text[12];
            if (kind)
                snprintf(text, sizeof text, "%%%d.", lvl + 1);
            else
                snprintf(text, sizeof text, "%s", dot[lvl % 3]);
            snprintf(one, sizeof one,
                     "<w:lvl w:ilvl=\"%d\"><w:start w:val=\"1\"/><w:numFmt w:val=\"%s\"/><w:lvlText w:val=\"%s\"/>"
                     "<w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\"%d\" w:hanging=\"360\"/></w:pPr></w:lvl>",
                     lvl, kind ? fmt[lvl % 3] : "bullet", text, 720 * (lvl + 1));
            buf_s(&num, one);
        }
        buf_s(&num, "</w:abstractNum>");
    }
    buf_s(&num, "<w:num w:numId=\"1\"><w:abstractNumId w:val=\"0\"/></w:num>"
                "<w:num w:numId=\"2\"><w:abstractNumId w:val=\"1\"/></w:num></w:numbering>");

    Buf ct = {0};
    buf_put(&ct, ct0, strlen(ct0) - strlen("</Types>"));
    int feet_ok = 1;
    for (int end = 0; end < 2; end++) {
        const char *part = end ? "endnotes" : "footnotes";
        char m[260];
        if (!feet_n[end]) continue;
        snprintf(m, sizeof m,
                 "<Override PartName=\"/word/%s.xml\" "
                 "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.%s+xml\"/>",
                 part, part);
        buf_s(&ct, m);
        snprintf(m, sizeof m,
                 "<Relationship Id=\"rId%d\" "
                 "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/%s\" Target=\"%s.xml\"/>",
                 92 + end, part, part);
        size_t cut = strlen("</Relationships>");
        if (dr.n >= (long)cut) dr.n -= cut;
        buf_s(&dr, m);
        buf_s(&dr, "</Relationships>");
        snprintf(m, sizeof m, "</w:%s>", part);
        buf_s(&feet_xml[end], m);
        snprintf(m, sizeof m, "word/%s.xml", part);
        feet_ok = feet_ok && !feet_xml[end].bad && zip_add(&out, ents, &ne, m, feet_xml[end].b, feet_xml[end].n);
    }
    for (int k = 0; k < nhparts; k++) {
        char m[300], id[32];
        snprintf(id, sizeof id, "r:id=\"rSec%d\"", k);
        if (doc.bad || !doc.b || !strstr((char *)doc.b, id)) continue;
        const char *kind = hparts[k].footer ? "footer" : "header";
        snprintf(m, sizeof m,
                 "<Override PartName=\"/word/sec%d.xml\" "
                 "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.%s+xml\"/>",
                 k, kind);
        buf_s(&ct, m);
        snprintf(m, sizeof m,
                 "<Relationship Id=\"rSec%d\" "
                 "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/%s\" "
                 "Target=\"sec%d.xml\"/>",
                 k, kind, k);
        size_t cut = strlen("</Relationships>");
        if (dr.n >= (long)cut) dr.n -= cut;
        buf_s(&dr, m);
        buf_s(&dr, "</Relationships>");
        snprintf(m, sizeof m, "word/sec%d.xml", k);
        feet_ok = feet_ok && zip_add(&out, ents, &ne, m, hparts[k].xml, strlen(hparts[k].xml));
        if (hparts[k].rels) {
            snprintf(m, sizeof m, "word/_rels/sec%d.xml.rels", k);
            feet_ok = feet_ok && zip_add(&out, ents, &ne, m, hparts[k].rels, strlen(hparts[k].rels));
        }
        for (int j = 0; j < hparts[k].npic; j++) {
            const char *ext = strrchr(hparts[k].pic[j].name, '.') + 1;
            snprintf(m, sizeof m, "word/media/%s", hparts[k].pic[j].name);
            feet_ok = feet_ok && zip_add(&out, ents, &ne, m, hparts[k].pic[j].data, hparts[k].pic[j].n);
            /* png and jpg are declared for the document's own pictures; any other kind once, here */
            snprintf(m, sizeof m, "<Default Extension=\"%s\"", ext);
            if (!strcmp(ext, "png") || !strcmp(ext, "jpg") || ct.bad || strstr((char *)ct.b, m)) continue;
            snprintf(m, sizeof m, "<Default Extension=\"%s\" ContentType=\"image/%s\"/>", ext,
                     !strcmp(ext, "tif")   ? "tiff"
                     : !strcmp(ext, "emf") ? "x-emf"
                     : !strcmp(ext, "wmf") ? "x-wmf"
                                           : ext);
            buf_s(&ct, m);
        }
    }
    buf_s(&ct, "</Types>");
    int ok = feet_ok && !ct.bad && !doc.bad && !num.bad &&
             zip_add(&out, ents, &ne, "[Content_Types].xml", ct.b, ct.n) &&
             zip_add(&out, ents, &ne, "_rels/.rels", rels, sizeof rels - 1) &&
             zip_add(&out, ents, &ne, "word/document.xml", doc.b, doc.n) &&
             zip_add(&out, ents, &ne, "word/_rels/document.xml.rels", dr.b, dr.n) &&
             zip_add(&out, ents, &ne, "word/styles.xml", styles, sizeof styles - 1) &&
             zip_add(&out, ents, &ne, "word/numbering.xml", num.b, num.n) && !ftr.bad &&
             zip_add(&out, ents, &ne, "word/footer1.xml", ftr.b, ftr.n) &&
             (buf_s(&notes_xml, "</w:comments>"), !notes_xml.bad) &&
             zip_add(&out, ents, &ne, "word/comments.xml", notes_xml.b, notes_xml.n) &&
             zip_add(&out, ents, &ne, "word/settings.xml", settings, strlen(settings)) &&
             zip_add(&out, ents, &ne, "word/header1.xml", hd.b, hd.n);
    for (int i = 0; ok && i < doc_npics; i++) {
        snprintf(t, sizeof t, "word/media/image%d.%s", i + 1, pic_is_png(i) ? "png" : "jpg");
        ok = zip_add(&out, ents, &ne, t, doc_pics[i].data, doc_pics[i].n);
    }
    if (ok) {
        zip_finish(&out, ents, ne);
        ok = !out.bad;
    }
    ok = ok && file_save(path, out.b, out.n);
    free(ct.b);
    free(dr.b);
    free(hd.b);
    free(ftr.b);
    free(doc.b);
    free(num.b);
    free(out.b);
    if (ok) doc_modified = 0;
    return ok;
}

/* ===================================================================== txt */
int txt_load(const char *path)
{
    long n;
    u8 *b = file_read(path, &n);
    if (!b) return 0;
    doc_reset();
    char *s = malloc(n + 1);
    if (!s) {
        free(b);
        return 0;
    }
    memcpy(s, b, n);
    s[n] = 0;
    free(b);
    curfmt = fmt_default();
    ed_insert_utf8(s);
    free(s);
    caret.p = caret.i = anchor.p = anchor.i = 0;
    doc_modified = 0;
    doc_layout();
    return 1;
}

/* one paragraph's words, with the marks Markdown has for bold, italic, struck out and linked text */
static void md_text(Buf *b, const Para *p, int from, int upto, int heading)
{
    int bold = 0, ital = 0, gone = 0, link = 0;
    for (int k = from; k <= upto; k++) {
        Fmt f = {0};
        if (k < upto) f = fmt_of(p->f[k]);
        u32 c = k < upto ? p->t[k] : 0;
        int nb = k < upto && !heading && (f.flags & F_B) != 0, ni = k < upto && (f.flags & F_I) != 0,
            ns = k < upto && (f.flags & F_S) != 0, nl = k < upto ? f.link : 0;
        int change = nb != bold || ni != ital || ns != gone || nl != link;
        if (change) { /* a closing mark goes before the spaces it would otherwise follow */
            size_t spaces = 0;
            while (b->n > spaces && b->b[b->n - 1 - spaces] == ' ')
                spaces++;
            b->n -= spaces;
            if (gone) buf_s(b, "~~");
            if (ital) buf_s(b, "*");
            if (bold) buf_s(b, "**");
            if (link && nl != link) {
                buf_s(b, "](");
                buf_s(b, link_url(link));
                buf_s(b, ")");
            }
            while (spaces--)
                buf_s(b, " ");
            while (c == ' ' && k < upto) { /* and an opening one after them */
                buf_s(b, " ");
                c = ++k < upto ? p->t[k] : 0;
            }
            if (nl && nl != link) buf_s(b, "[");
            if (nb) buf_s(b, "**");
            if (ni) buf_s(b, "*");
            if (ns) buf_s(b, "~~");
            bold = nb, ital = ni, gone = ns, link = nl;
        }
        if (k >= upto) break;
        if (c == '\n')
            buf_s(b, "  \n");
        else if (c < 128 && c && strchr("\\`*_[]|<", (int)c)) {
            buf_s(b, "\\");
            buf_u8(b, c);
        } else if (k == from && (c == '#' || c == '>' || c == '-' || c == '+')) {
            buf_s(b, "\\"); /* not a heading, a quote or a list of its own */
            buf_u8(b, c);
        } else
            buf_u8(b, c);
    }
}

int md_save(const char *path)
{
    static const char *const head[ST_COUNT] = {"", "# ", "# ", "## ", "### "};
    Buf b = {0};
    for (int i = 0; i < D.n && !b.bad; i++) {
        const Para *p = &D.p[i];
        if (p->tbl) { /* a row: its cells are parted by tabs */
            int first = !i || D.p[i - 1].tbl != p->tbl;
            buf_s(&b, "|");
            for (int from = 0, k = 0; k <= p->len; k++) {
                if (k < p->len && p->t[k] != '\t') continue;
                buf_s(&b, " ");
                md_text(&b, p, from, k, 0);
                buf_s(&b, " |");
                from = k + 1;
            }
            buf_s(&b, "\n");
            if (first) {
                buf_s(&b, "|");
                for (int k = 0; k < p->tbl; k++)
                    buf_s(&b, " --- |");
                buf_s(&b, "\n");
            }
            if (i + 1 >= D.n || D.p[i + 1].tbl != p->tbl) buf_s(&b, "\n");
            continue;
        }
        if (!p->len) {
            if (p->hr) buf_s(&b, "---\n\n");
            continue;
        }
        if (p->list) {
            for (int k = 0; k < p->indent; k++)
                buf_s(&b, "    ");
            char mark[16] = "- ";
            if (p->list != 1) snprintf(mark, sizeof mark, "%d. ", para_number(i));
            buf_s(&b, mark);
        } else
            buf_s(&b, head[p->style < ST_COUNT ? p->style : 0]);
        md_text(&b, p, 0, p->len, p->style != ST_NORMAL);
        /* the items of a list sit together; everything else is parted by an empty line */
        buf_s(&b, p->list && i + 1 < D.n && D.p[i + 1].list ? "\n" : "\n\n");
    }
    list_feet(&b);
    int ok = !b.bad && file_save(path, b.b, b.n);
    free(b.b);
    return ok;
}

/* the notes, after the words, under the numbers they have in them */
static void list_feet(Buf *b)
{
    int count[2] = {0, 0};
    for (int i = 0; i < D.n; i++)
        for (int k = 0; k < D.p[i].len; k++) {
            int id = fmt_of(D.p[i].f[k]).foot;
            if (!id || !doc_feet[id - 1] || (k && fmt_of(D.p[i].f[k - 1]).foot == id)) continue;
            int end = doc_feet_end[id - 1];
            char label[16];
            foot_label(++count[end], end, label, sizeof label);
            buf_s(b, "\n[");
            buf_s(b, label);
            buf_s(b, "] ");
            buf_s(b, doc_feet[id - 1]);
        }
    if (count[0] || count[1]) buf_s(b, "\n");
}

int txt_save(const char *path)
{
    Buf b = {0};
    for (int i = 0; i < D.n && !b.bad; i++) {
        for (int k = 0; k < D.p[i].len && !b.bad; k++)
            buf_u8(&b, D.p[i].t[k]);
        buf_s(&b, "\n");
    }
    list_feet(&b);
    int ok = !b.bad && file_save(path, b.b, b.n);
    free(b.b);
    if (ok) doc_modified = 0;
    return ok;
}
