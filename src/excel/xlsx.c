/* .xlsx (Office Open XML spreadsheet) reader and writer, plus CSV. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>
#include <expat.h>
#include "zipio.h"
#include "filesave.h"
#include "sheet.h"
#include "xlsx.h"
#include "follow.h"

static const char *attr(const char **a, const char *name)
{
    for (; a && a[0]; a += 2)
        if (!strcmp(a[0], name)) return a[1];
    return NULL;
}

/* strip namespace prefix: "x:foo" -> "foo" */
static const char *local(const char *n)
{
    const char *c = strrchr(n, ':');
    return c ? c + 1 : n;
}

typedef int (*PartFn)(void);
static int parse_xml(const u8 *data, long n, XML_StartElementHandler s, XML_EndElementHandler e,
                     XML_CharacterDataHandler c, void *ud)
{
    XML_Parser p = XML_ParserCreate(NULL);
    if (!p) return 0;
    XML_SetUserData(p, ud);
    XML_SetElementHandler(p, s, e);
    if (c) XML_SetCharacterDataHandler(p, c);
    int ok = XML_Parse(p, (const char *)data, n, 1) != XML_STATUS_ERROR;
    XML_ParserFree(p);
    return ok;
}

/* ================================================================ workbook + rels */
typedef struct {
    char name[32], rid[16];
    u8 hidden;
} SheetRef;
typedef struct {
    SheetRef s[MAXSHEETS];
    int n, dropped;
    struct {
        char name[32], ref[64];
    } names[MAXNAMES];
    int nnames, in_name;
    char area[MAXSHEETS][64];    /* each sheet's print area, as written */
    char titles[MAXSHEETS][200]; /* and its repeated rows and columns */
    int in_area, in_titles;      /* the sheet being read, plus one */
    int front;                   /* the sheet that was showing */
    int iterate;                 /* times round a circular formula may go, 0 is none */
} WbInfo;

static void wb_start(void *ud, const char *el, const char **a)
{
    WbInfo *w = ud;
    if (!strcmp(local(el), "calcPr")) {
        const char *on = attr(a, "iterate"), *n = attr(a, "iterateCount");
        int times = n ? atoi(n) : 100;
        if (on && (*on == '1' || *on == 't')) w->iterate = times < 1 ? 1 : times > 32767 ? 32767 : times;
    }
    if (!strcmp(local(el), "definedName")) {
        const char *nm = attr(a, "name");
        /* of those that belong to a single sheet only its print area is kept */
        const char *own = attr(a, "localSheetId");
        if (nm && own && !strcmp(nm, "_xlnm.Print_Area") && atoi(own) >= 0 && atoi(own) < MAXSHEETS)
            w->in_area = atoi(own) + 1;
        if (nm && own && !strcmp(nm, "_xlnm.Print_Titles") && atoi(own) >= 0 && atoi(own) < MAXSHEETS)
            w->in_titles = atoi(own) + 1;
        if (nm && !attr(a, "localSheetId") && w->nnames < MAXNAMES && strlen(nm) < 32) {
            snprintf(w->names[w->nnames].name, 32, "%s", nm);
            w->in_name = 1;
        }
    } else if (!strcmp(local(el), "workbookView")) {
        const char *tab = attr(a, "activeTab");
        w->front = tab ? atoi(tab) : 0;
    } else if (!strcmp(local(el), "sheet") && w->n >= MAXSHEETS)
        w->dropped++;
    else if (!strcmp(local(el), "sheet")) {
        const char *nm = attr(a, "name"), *rid = attr(a, "r:id");
        if (!rid) rid = attr(a, "id");
        snprintf(w->s[w->n].name, 32, "%s", nm ? nm : "Sheet");
        snprintf(w->s[w->n].rid, 16, "%s", rid ? rid : "");
        const char *state = attr(a, "state");
        w->s[w->n].hidden = state && strstr(state, "idden") != NULL; /* hidden, or veryHidden */
        w->n++;
    }
}
static void wb_end(void *ud, const char *el)
{
    WbInfo *w = ud;
    if (w->in_name && !strcmp(local(el), "definedName")) w->in_name = 0, w->nnames++;
    if (!strcmp(local(el), "definedName")) w->in_area = w->in_titles = 0;
}
static void wb_chars(void *ud, const char *t, int n)
{
    WbInfo *w = ud;
    if (!w->in_name && !w->in_area && !w->in_titles) return;
    char *ref = w->in_area     ? w->area[w->in_area - 1]
                : w->in_titles ? w->titles[w->in_titles - 1]
                               : w->names[w->nnames].ref;
    int have = (int)strlen(ref);
    if (have + n < (w->in_titles ? 200 : 64)) memcpy(ref + have, t, n), ref[have + n] = 0;
}
/* 'My Sheet'!$A$1:$B$4 */
static void load_name(const char *name, const char *ref)
{
    const char *bang = strrchr(ref, '!');
    if (!bang) return;
    char sheet[64], cells[32];
    int n = 0, sn = (int)(bang - ref);
    if (sn > 1 && ref[0] == '\'')
        for (int i = 1; i < sn - 1 && n < 63; i++) {
            sheet[n++] = ref[i];
            if (ref[i] == '\'' && ref[i + 1] == '\'') i++;
        }
    else
        for (int i = 0; i < sn && n < 63; i++)
            sheet[n++] = ref[i];
    sheet[n] = 0;
    n = 0;
    for (const char *p = bang + 1; *p && n < 31; p++)
        if (*p != '$') cells[n++] = *p;
    cells[n] = 0;
    char *colon = strchr(cells, ':');
    if (colon) *colon++ = 0;
    int r1, c1, r2, c2, si = -1;
    if (ref_parse(cells, &r1, &c1) != 0) return;
    r2 = r1, c2 = c1;
    if (colon && ref_parse(colon, &r2, &c2) != 0) return;
    for (int i = 0; i < B.n; i++)
        if (!strcasecmp(B.s[i]->name, sheet)) si = i;
    if (si >= 0 && r1 >= 0 && c1 >= 0 && r2 >= r1 && c2 >= c1 && r2 < MAXR && c2 < MAXC)
        name_set(name, si, r1, c1, r2, c2);
}
/* empty a buffer, text included: an element left out must not read the previous one's text */
static void buf_clear(Buf *b)
{
    b->n = 0;
    if (b->b) b->b[0] = 0;
}
static void noop_end(void *ud, const char *el)
{
    (void)ud;
    (void)el;
}

typedef struct {
    char id[16], target[96], type[96];
} Rel;
typedef struct {
    Rel r[64];
    int n;
} Rels;
static void rel_start(void *ud, const char *el, const char **a)
{
    Rels *r = ud;
    if (!strcmp(local(el), "Relationship") && r->n < 64) {
        const char *id = attr(a, "Id"), *t = attr(a, "Target"), *ty = attr(a, "Type");
        snprintf(r->r[r->n].id, 16, "%s", id ? id : "");
        snprintf(r->r[r->n].target, 96, "%s", t ? t : "");
        snprintf(r->r[r->n].type, 96, "%s", ty ? ty : "");
        r->n++;
    }
}
static const char *rel_find(Rels *r, const char *id)
{
    for (int i = 0; i < r->n; i++)
        if (!strcmp(r->r[i].id, id)) return r->r[i].target;
    return NULL;
}

/* resolve target relative to base dir ("xl/") unless absolute */
static void resolve(const char *base, const char *target, char *out, int n)
{
    if (target[0] == '/') {
        snprintf(out, n, "%s", target + 1);
        return;
    }
    char tmp[160];
    snprintf(tmp, sizeof tmp, "%s%s", base, target);
    /* collapse ../ */
    char *p;
    while ((p = strstr(tmp, "/../"))) {
        char *q = p;
        while (q > tmp && q[-1] != '/')
            q--;
        if (q == p) break;
        /* remove "dir/../" */
        memmove(q, p + 4, strlen(p + 4) + 1);
    }
    snprintf(out, n, "%s", tmp);
}

/* a character written as _xHHHH_ is how the file spells what XML cannot hold */
static int coded(const char *s)
{
    if (s[0] != '_' || s[1] != 'x') return 0;
    for (int i = 2; i < 6; i++)
        if (!isxdigit((unsigned char)s[i])) return 0;
    return s[6] == '_';
}

static void decode_text(char *s)
{
    char *w = s;
    for (const char *r = s; *r;) {
        unsigned u = 0;
        if (coded(r)) sscanf(r + 2, "%4x", &u);
        if (!u || (u >= 0xD800 && u < 0xE000)) {
            *w++ = *r++;
            continue;
        }
        r += 7;
        if (u == '\r') continue;
        if (u < 0x80)
            *w++ = u;
        else if (u < 0x800)
            *w++ = 0xC0 | u >> 6, *w++ = 0x80 | (u & 63);
        else
            *w++ = 0xE0 | u >> 12, *w++ = 0x80 | (u >> 6 & 63), *w++ = 0x80 | (u & 63);
    }
    *w = 0;
}

/* 2026-03-05T14:30:00, or just one half of it, as the day number a sheet keeps; 0 if it is neither */
static int iso_serial(const char *s, double *out)
{
    int y = 0, m = 0, d = 0, h = 0, mi = 0;
    double sec = 0, days = 0;
    const char *time = strchr(s, 'T');
    if (sscanf(s, "%d-%d-%d", &y, &m, &d) == 3) {
        if (y < 1 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31) return 0;
        long yy = y - (m <= 2), era = yy / 400, yoe = yy - era * 400;
        long doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
        days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468 + 25569;
        time = time ? time + 1 : NULL;
    } else
        time = s;
    if (time && sscanf(time, "%d:%d:%lf", &h, &mi, &sec) >= 2 && h >= 0 && h < 24 && mi >= 0 && mi < 60)
        days += (h * 3600 + mi * 60 + sec) / 86400.0;
    else if (!y)
        return 0;
    *out = days;
    return 1;
}

/* ================================================================ formatted runs */
/* Text with bold or colour on only part of it is shown plain, but its runs are remembered as they came, so that
 * saving a cell whose words are unchanged gives them back */
#define MAXRICH 600
static struct {
    char *plain, *xml; /* the words and runs as read */
    u32 now;           /* the words now_xml was worked out for */
    char *now_xml;
} rich[MAXRICH];
static int nrich;

static void rich_clear(void)
{
    while (nrich)
        nrich--, free(rich[nrich].plain), free(rich[nrich].xml), free(rich[nrich].now_xml);
}

static int parse_runs(const char *xml, const char *text, RichRun *out, int max)
{
    const char *p = xml;
    int n = 0, at = 0, len = (int)strlen(text);
    while (n < max && (p = strstr(p, "<r>")) != NULL) {
        const char *end = strstr(p, "</r>"), *t = strstr(p, "<t");
        if (!end || !t || t > end) break;
        t = strchr(t, '>');
        const char *close = t ? strstr(t, "</t>") : NULL;
        if (!close || close > end) break;
        RichRun *r = &out[n];
        memset(r, 0, sizeof *r);
        const char *pr = strstr(p, "<rPr>"), *pe = strstr(p, "</rPr>");
        if (pr && pe && pe < end) {
            r->own = 1;
            char part[400];
            snprintf(part, sizeof part, "%.*s", (int)(pe - pr), pr);
            if (strstr(part, "<b/>") || strstr(part, "<b val=\"1\"")) r->flags |= S_B;
            if (strstr(part, "<i/>") || strstr(part, "<i val=\"1\"")) r->flags |= S_I;
            if (strstr(part, "<u/>") || strstr(part, "<u val=\"single\"") || strstr(part, "<u val=\"double\""))
                r->flags |= S_U;
            if (strstr(part, "<strike/>") || strstr(part, "<strike val=\"1\"")) r->flags |= S_STRIKE;
            const char *c = strstr(part, "<color rgb=\"");
            if (c && strlen(c) > 20) r->color = strtoul(c + 14, NULL, 16) & 0xFFFFFF; /* past the opacity */
        }
        /* the words, counted as they stand once unescaped */
        int took = 0;
        for (const char *q = t + 1; q < close; took++) {
            if (*q == '&') {
                const char *semi = memchr(q, ';', close - q);
                if (!semi) return 0;
                q = semi + 1;
            } else
                q++;
        }
        r->start = at;
        r->len = took;
        at += took;
        if (at > len) return 0;
        n++;
        p = end + 4;
    }
    return at == len ? n : 0;
}

/* The runs to use for a cell whose words are text now: as read while they are unchanged; after an edit, what is
 * still there keeps its format and what was typed takes that of the letter before it. NULL if there are none */
static const char *rich_xml(int id, const char *text)
{
    if (id <= 0 || id > nrich) return NULL;
    int e = id - 1, nn = (int)strlen(text), nw = (int)strlen(rich[e].plain);
    if (!strcmp(rich[e].plain, text)) return rich[e].xml;
    u32 key = 2166136261u;
    for (int i = 0; i < nn; i++)
        key = (key ^ (u8)text[i]) * 16777619u;
    key |= 1;
    if (rich[e].now == key) return rich[e].now_xml;
    rich[e].now = key;
    free(rich[e].now_xml);
    rich[e].now_xml = NULL;
    enum { RUNS = 40 };
    RichRun was[RUNS];
    int nr = nn && nn < 6000 ? parse_runs(rich[e].xml, rich[e].plain, was, RUNS) : 0;
    const char *open[RUNS];
    int len[RUNS], k = 0;
    for (const char *p = rich[e].xml; k < nr && (p = strstr(p, "<r>")) != NULL; p++) {
        const char *t = strstr(p, "<t"), *gt = t ? strchr(t, '>') : NULL;
        if (!gt) break;
        open[k] = p;
        len[k++] = (int)(gt + 1 - p);
    }
    int *map = nr && k == nr ? matched(rich[e].plain, nw, text, nn) : NULL;
    if (!map) return NULL;
    Buf x = {0};
    for (int at = 0, start = 0, src = 0; at <= nn; at++) {
        int mine = src;
        if (at < nn && ((u8)text[at] & 0xC0) != 0x80 && map[at] >= 0)
            for (int r = 0; r < nr; r++)
                if (map[at] >= was[r].start && map[at] < was[r].start + was[r].len) mine = r;
        if (at > start && (at == nn || mine != src)) { /* a stretch in one format has ended */
            buf_put(&x, open[src], len[src]);
            buf_esc(&x, text + start, at - start);
            buf_s(&x, "</t></r>");
            start = at;
        }
        src = mine;
    }
    free(map);
    if (x.n > 0 && x.n < 12000)
        rich[e].now_xml = (char *)x.b;
    else
        free(x.b);
    return rich[e].now_xml;
}

int xlsx_rich_runs(int id, const char *text, RichRun *out, int max)
{
    const char *xml = rich_xml(id, text);
    return xml ? parse_runs(xml, text, out, max) : 0;
}

typedef struct {
    Buf xml, run;
    int in_r, in_rpr, styled;
} Runs;

static void runs_reset(Runs *r)
{
    buf_clear(&r->xml);
    buf_clear(&r->run);
    r->in_r = r->in_rpr = r->styled = 0;
}

static void runs_start(Runs *r, const char *l, const char **a)
{
    if (!strcmp(l, "r"))
        r->in_r = 1, buf_s(&r->xml, "<r>");
    else if (r->in_r && !strcmp(l, "rPr"))
        r->in_rpr = r->styled = 1, buf_s(&r->xml, "<rPr>");
    else if (r->in_rpr) {
        buf_f(&r->xml, "<%.20s", l);
        for (int k = 0; a[k]; k += 2) {
            buf_f(&r->xml, " %.20s=\"", local(a[k]));
            buf_esc(&r->xml, a[k + 1], strlen(a[k + 1]));
            buf_s(&r->xml, "\"");
        }
        buf_s(&r->xml, "/>");
    }
}

static void runs_end(Runs *r, const char *l)
{
    if (r->in_rpr && !strcmp(l, "rPr"))
        r->in_rpr = 0, buf_s(&r->xml, "</rPr>");
    else if (r->in_r && !strcmp(l, "r")) {
        buf_s(&r->xml, "<t xml:space=\"preserve\">");
        buf_esc(&r->xml, r->run.b ? (char *)r->run.b : "", r->run.n);
        buf_s(&r->xml, "</t></r>");
        buf_clear(&r->run);
        r->in_r = 0;
    }
}

/* the number for a cell's text, once it is all in; 0 when it was plain */
static u16 runs_keep(const Runs *r, const char *plain)
{
    if (!r->styled || !plain || nrich >= MAXRICH || r->xml.n <= 0 || r->xml.n > 6000) return 0;
    rich[nrich].now = 0;
    rich[nrich].now_xml = NULL;
    rich[nrich].plain = strdup(plain);
    rich[nrich].xml = strdup((char *)r->xml.b);
    if (!rich[nrich].plain || !rich[nrich].xml) return 0;
    return ++nrich;
}

/* ================================================================ shared strings */
typedef struct {
    char **s;
    int n, cap;
    int in_si, in_t, in_rph;
    Buf cur;
    Runs runs;
    u16 *ri; /* each string's runs */
} SS;
static void ss_start(void *ud, const char *el, const char **a)
{
    SS *s = ud;
    const char *l = local(el);
    if (s->in_si) runs_start(&s->runs, l, a);
    if (!strcmp(l, "si")) {
        s->in_si = 1;
        buf_clear(&s->cur);
        runs_reset(&s->runs);
    } else if (!strcmp(l, "rPh"))
        s->in_rph = 1;
    else if (!strcmp(l, "t") && s->in_si && !s->in_rph)
        s->in_t = 1;
}
static void ss_end(void *ud, const char *el)
{
    SS *s = ud;
    const char *l = local(el);
    if (s->in_si) runs_end(&s->runs, l);
    if (!strcmp(l, "t"))
        s->in_t = 0;
    else if (!strcmp(l, "rPh"))
        s->in_rph = 0;
    else if (!strcmp(l, "si")) {
        if (s->n >= s->cap) {
            int nc = s->cap ? s->cap * 2 : 256;
            char **p = realloc(s->s, nc * sizeof(char *));
            if (!p) {
                s->in_si = 0;
                return;
            }
            s->s = p;
            u16 *q = realloc(s->ri, nc * sizeof *q);
            if (!q) {
                s->in_si = 0;
                return;
            }
            s->ri = q;
            s->cap = nc;
        }
        char *copy = strdup(s->cur.b ? (char *)s->cur.b : "");
        if (copy) decode_text(copy);
        if (copy) s->ri[s->n] = runs_keep(&s->runs, copy), s->s[s->n++] = copy;
        s->in_si = 0;
    }
}
static void ss_chars(void *ud, const char *t, int n)
{
    SS *s = ud;
    if (s->in_t) buf_put(&s->cur, t, n);
    if (s->in_t && s->runs.in_r) buf_put(&s->runs.run, t, n);
}

/* ================================================================ styles */
/* A font, fill or border says more than a cell style here can: a typeface, a pattern, the kind and colour of a
 * line. Those that would lose something are kept as written and given back while the style is unchanged */
#define MAXSRC 500
static struct {
    char *part[4]; /* font, fill, border, alignment and protection; NULL where nothing would be lost */
    CStyle was;    /* what the style looked like as read */
} srcs[MAXSRC];
static int nsrcs;

static void xml_open(Buf *b, const char *name, const char **a)
{
    buf_f(b, "<%.40s", name);
    for (int k = 0; a[k]; k += 2) {
        if (strchr(a[k], ':')) continue;
        buf_f(b, " %.40s=\"", a[k]);
        buf_esc(b, a[k + 1], strlen(a[k + 1]));
        buf_s(b, "\"");
    }
    buf_s(b, ">");
}

/* is there a colour here that is not a plain one, or the usual black or background? */
static int odd_colour(const char *x)
{
    for (const char *p = x; (p = strstr(p, "theme=\"")); p++)
        if (strncmp(p + 7, "1\"", 2)) return 1;
    for (const char *p = x; (p = strstr(p, "indexed=\"")); p++)
        if (strncmp(p + 9, "64\"", 3)) return 1;
    return 0;
}

static int font_says_more(const char *x)
{
    const char *n = strstr(x, "<name val=\"");
    return (n && strncmp(n + 11, "Calibri\"", 8)) || strstr(x, "<vertAlign") || strstr(x, "Accounting") ||
           odd_colour(x);
}
static int fill_says_more(const char *x)
{
    const char *p = strstr(x, "patternType=\"");
    if (strstr(x, "<gradientFill") || odd_colour(x)) return 1;
    return p && strncmp(p + 13, "none\"", 5) && strncmp(p + 13, "solid\"", 6) && strncmp(p + 13, "gray125\"", 8);
}
static int border_says_more(const char *x)
{
    static const char *const kinds[8] = {"thick", "dashed", "medium", "hair", "dotted", "ashDot", "rgb=", "diagonal"};
    for (int i = 0; i < 7; i++)
        if (strstr(x, kinds[i])) return 1;
    return strstr(x, "diagonalUp=") || strstr(x, "diagonalDown=") || odd_colour(x);
}
static int tail_says_more(const char *x)
{
    return strstr(x, "distributed") || strstr(x, "vertical=\"justify\"") || strstr(x, "hidden=") ||
           strstr(x, "readingOrder") || strstr(x, "justifyLastLine");
}

/* the number for a style read from these, 0 when the style alone says it all */
static u16 src_keep(CStyle was, const char *font, const char *fill, const char *border, const char *tail)
{
    const char *part[4] = {font && font_says_more(font) ? font : NULL, fill && fill_says_more(fill) ? fill : NULL,
                           border && border_says_more(border) ? border : NULL,
                           tail && tail_says_more(tail) ? tail : NULL};
    if (!part[0] && !part[1] && !part[2] && !part[3]) return 0;
    was.src = 0;
    for (int i = 0; i < nsrcs; i++) { /* the same file opened again must not fill the table */
        int same = !memcmp(&srcs[i].was, &was, sizeof was);
        for (int k = 0; k < 4 && same; k++)
            same = part[k] ? srcs[i].part[k] && !strcmp(srcs[i].part[k], part[k]) : !srcs[i].part[k];
        if (same) return i + 1;
    }
    if (nsrcs >= MAXSRC) return 0;
    for (int k = 0; k < 4; k++)
        srcs[nsrcs].part[k] = part[k] ? strdup(part[k]) : NULL;
    srcs[nsrcs].was = was;
    return ++nsrcs;
}

/* the file's own words for one part of a style, NULL when it has none or that part has been changed since */
static const char *src_part(CStyle s, int k)
{
    if (!s.src || s.src > nsrcs || !srcs[s.src - 1].part[k]) return NULL;
    const CStyle *w = &srcs[s.src - 1].was;
    u8 look = S_B | S_I | S_U | S_DBLU | S_STRIKE, lay = S_WRAP | S_SHRINK | S_OPEN;
    int same = k == 0   ? (s.flags & look) == (w->flags & look) && s.color == w->color && s.size == w->size
               : k == 1 ? s.hasfill == w->hasfill && s.fill == w->fill
               : k == 2 ? s.border == w->border
                        : s.align == w->align && s.valign == w->valign && s.indent == w->indent && s.turn == w->turn &&
                              (s.flags & lay) == (w->flags & lay);
    return same ? srcs[s.src - 1].part[k] : NULL;
}

typedef struct {
    u8 flags, size;
    u32 color;
} XFont;
typedef struct {
    int numfmt, font, fill, border;
    u8 align, wrap, valign, indent, shrink, turn;
    int open;   /* not locked */
    char *tail; /* the alignment and protection elements as written */
} XXf;
/* as many as the editor keeps (1024), plus the two fills every file starts with */
#define MAXXF 1026
typedef struct {
    Buf rec; /* the font, fill, border or xf being read, as written */
    int own; /* inside a cell xf whose alignment and protection are being copied */
    char *fontx[MAXXF], *fillx[MAXXF], *borderx[MAXXF];
    XFont fonts[MAXXF];
    int nfonts;
    struct {
        int has;
        u32 rgb;
    } fills[MAXXF];
    int nfills;
    u8 borders[64];
    int nborders;
    struct {
        int id;
        char code[64];
    } nfm[64];
    int nnf;
    XXf xf[MAXXF];
    int nxf;
    int in_fonts, in_fills, in_borders, in_xfs, in_font, in_fill, in_border, in_xf;
    int in_numfmts, in_cellxfs;
    int in_dxfs, ndxf; /* the looks highlighting rules give */
} Styles;

/* their colours, with the top byte set where one is given; kept past the reading of the styles for the sheets */
#define MAXDXF 64
static struct {
    u32 fill, ink;
} file_dxf[MAXDXF];

static u32 parse_rgb(const char *s)
{
    if (!s) return 0;
    size_t n = strlen(s);
    if (n == 8) return strtoul(s + 2, NULL, 16) & 0xFFFFFF;
    if (n == 6) return strtoul(s, NULL, 16);
    return 0;
}

/* The workbook's theme, in the order a colour names it by number. Without one, Excel's usual */
static u32 theme_rgb[10];

static void theme_read(const char *xml)
{
    static const char *const name[10] = {"lt1",     "dk1",     "lt2",     "dk2",     "accent1",
                                         "accent2", "accent3", "accent4", "accent5", "accent6"};
    static const u32 usual[10] = {0xFFFFFF, 0x000000, 0xEEECE1, 0x1F497D, 0x4F81BD,
                                  0xC0504D, 0x9BBB59, 0x8064A2, 0x4BACC6, 0xF79646};
    for (int i = 0; i < 10; i++) {
        theme_rgb[i] = usual[i];
        char open[16], close[16];
        snprintf(open, sizeof open, "<a:%s>", name[i]);
        snprintf(close, sizeof close, "</a:%s>", name[i]);
        const char *from = xml ? strstr(xml, open) : NULL, *to = from ? strstr(from, close) : NULL;
        if (!to) continue;
        const char *v = strstr(from, "lastClr=\"");
        if (!v || v > to) v = strstr(from, "srgbClr val=\"");
        if (v && v < to) theme_rgb[i] = (u32)strtoul(strchr(v, '"') + 1, NULL, 16) & 0xFFFFFF;
    }
}

/* lighter (up to 1) or darker (down to -1) by the lightness, as a tint is defined */
static u32 tinted(u32 rgb, double by)
{
    double r = (rgb >> 16 & 255) / 255.0, g = (rgb >> 8 & 255) / 255.0, b = (rgb & 255) / 255.0;
    double hi = r > g ? (r > b ? r : b) : g > b ? g : b, lo = r < g ? (r < b ? r : b) : g < b ? g : b;
    double l = (hi + lo) / 2;
    if (by < -1 || by > 1) by = 0;
    double to = by < 0 ? l * (1 + by) : l * (1 - by) + by;
    /* the same hue and saturation at the new lightness: scale the distance from grey by what room there is */
    double room = 1 - fabs(2 * l - 1), then = 1 - fabs(2 * to - 1), k = room > 0 ? then / room : 0;
    double c[3] = {to + (r - l) * k, to + (g - l) * k, to + (b - l) * k};
    u32 out = 0;
    for (int i = 0; i < 3; i++)
        out = out << 8 | (u32)(c[i] < 0 ? 0 : c[i] > 1 ? 255 : (int)(c[i] * 255 + 0.5));
    return out;
}

/* attributes with a theme or numbered colour turned into the colour itself, so it is shown, and saved as it looks */
static const char **themed(const char **a, const char **out, char *rgb)
{
    /* the palette a number names, from 8 up; 64 and 65 are whatever the system's text and paper are */
    static const u32 palette[56] = {0x000000, 0xFFFFFF, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0xFF00FF, 0x00FFFF,
                                    0x800000, 0x008000, 0x000080, 0x808000, 0x800080, 0x008080, 0xC0C0C0, 0x808080,
                                    0x9999FF, 0x993366, 0xFFFFCC, 0xCCFFFF, 0x660066, 0xFF8080, 0x0066CC, 0xCCCCFF,
                                    0x000080, 0xFF00FF, 0xFFFF00, 0x00FFFF, 0x800080, 0x800000, 0x008080, 0x0000FF,
                                    0x00CCFF, 0xCCFFFF, 0xCCFFCC, 0xFFFF99, 0x99CCFF, 0xFF99CC, 0xCC99FF, 0xFFCC99,
                                    0x3366FF, 0x33CCCC, 0x99CC00, 0xFFCC00, 0xFF9900, 0xFF6600, 0x666699, 0x969696,
                                    0x003366, 0x339966, 0x003300, 0x333300, 0x993300, 0x993366, 0x333399, 0x333333};
    const char *which = attr(a, "theme"), *number = attr(a, "indexed"), *tint = attr(a, "tint");
    int i = which ? atoi(which) : -1, k = number ? atoi(number) : -1;
    u32 from;
    if (i >= 0 && i <= 9)
        from = theme_rgb[i];
    else if (k >= 0 && k < 64)
        from = palette[k < 8 ? k : k - 8];
    else
        return a;
    int n = 0;
    for (int j = 0; a[j] && n < 20; j += 2)
        if (strcmp(a[j], "theme") && strcmp(a[j], "indexed") && strcmp(a[j], "tint") && strcmp(a[j], "rgb"))
            out[n++] = a[j], out[n++] = a[j + 1];
    snprintf(rgb, 12, "FF%06X", (unsigned)tinted(from, tint ? strtod(tint, NULL) : 0));
    out[n++] = "rgb", out[n++] = rgb;
    out[n] = NULL;
    return out;
}

static void rec_reset(Buf *b)
{
    b->n = 0;
    if (b->b) b->b[0] = 0;
}

static void styles_free(Styles *s)
{
    if (!s) return;
    for (int i = 0; i < MAXXF; i++) {
        free(s->fontx[i]);
        free(s->fillx[i]);
        free(s->borderx[i]);
        free(s->xf[i].tail);
    }
    free(s->rec.b);
    free(s);
}

static void st_start(void *ud, const char *el, const char **a)
{
    const char *swapped[24];
    char colour[12];
    a = themed(a, swapped, colour);
    Styles *s = ud;
    const char *l = local(el);
    if (!strcmp(l, "dxfs"))
        s->in_dxfs = 1;
    else if (s->in_dxfs && !strcmp(l, "dxf"))
        s->ndxf++;
    else if (s->in_dxfs && s->ndxf > 0 && s->ndxf <= MAXDXF && (!strcmp(l, "color") || !strcmp(l, "bgColor"))) {
        const char *rgb = attr(a, "rgb");
        if (rgb && strlen(rgb) >= 6) {
            u32 v = parse_rgb(rgb) | 0x1000000;
            if (l[0] == 'b')
                file_dxf[s->ndxf - 1].fill = v;
            else
                file_dxf[s->ndxf - 1].ink = v;
        }
    }
    if (s->in_font || s->in_fill || s->in_border || s->own)
        xml_open(&s->rec, l, a);
    else if ((!strcmp(l, "font") && s->in_fonts) || (!strcmp(l, "fill") && s->in_fills) ||
             (!strcmp(l, "border") && s->in_borders)) {
        rec_reset(&s->rec);
        xml_open(&s->rec, l, a);
    } else if (!strcmp(l, "xf") && s->in_cellxfs) {
        rec_reset(&s->rec);
        s->own = 1;
    }
    if (!strcmp(l, "numFmt")) {
        const char *id = attr(a, "numFmtId"), *c = attr(a, "formatCode");
        if (id && c && s->nnf < 64) {
            s->nfm[s->nnf].id = atoi(id);
            snprintf(s->nfm[s->nnf].code, 64, "%s", c);
            s->nnf++;
        }
    } else if (!strcmp(l, "fonts"))
        s->in_fonts = 1;
    else if (!strcmp(l, "fills"))
        s->in_fills = 1;
    else if (!strcmp(l, "borders"))
        s->in_borders = 1;
    else if (!strcmp(l, "cellXfs"))
        s->in_cellxfs = 1;
    else if (!strcmp(l, "font") && s->in_fonts && s->nfonts < MAXXF) {
        s->in_font = 1;
        memset(&s->fonts[s->nfonts], 0, sizeof(XFont));
    } else if (s->in_font) {
        XFont *f = &s->fonts[s->nfonts];
        const char *v = attr(a, "val");
        int off = v && (!strcmp(v, "0") || !strcmp(v, "false"));
        if (!strcmp(l, "sz") && v) {
            double pt = atof(v);
            int n = pt >= 4 && pt <= 96 ? (int)(pt + 0.5) : 0; /* a wild size does not fit an int */
            f->size = n >= 4 && n <= 96 && n != 11 ? (u8)n : 0;
        }
        if (!strcmp(l, "b") && !off)
            f->flags |= S_B;
        else if (!strcmp(l, "i") && !off)
            f->flags |= S_I;
        else if (!strcmp(l, "u") && !(v && !strcmp(v, "none")))
            f->flags |= v && !strncmp(v, "double", 6) ? S_DBLU : S_U;
        else if (!strcmp(l, "strike") && !off)
            f->flags |= S_STRIKE;
        else if (!strcmp(l, "color"))
            f->color = parse_rgb(attr(a, "rgb"));
    } else if (!strcmp(l, "fill") && s->in_fills && s->nfills < MAXXF) {
        s->in_fill = 1;
        s->fills[s->nfills].has = 0;
        s->fills[s->nfills].rgb = 0;
    } else if (s->in_fill && !strcmp(l, "patternFill")) {
        const char *t = attr(a, "patternType");
        s->fills[s->nfills].has = t && !strcmp(t, "solid");
    } else if (s->in_fill && !strcmp(l, "fgColor"))
        s->fills[s->nfills].rgb = parse_rgb(attr(a, "rgb"));
    else if (!strcmp(l, "border") && s->in_borders && s->nborders < 64) {
        s->in_border = 1;
        s->borders[s->nborders] = 0;
    } else if (s->in_border &&
               (!strcmp(l, "left") || !strcmp(l, "right") || !strcmp(l, "top") || !strcmp(l, "bottom"))) {
        const char *how = attr(a, "style");
        if (how) s->borders[s->nborders] |= l[0] == 'l' ? BD_L : l[0] == 't' ? BD_T : l[0] == 'r' ? BD_R : BD_B;
        if (how && l[0] == 'b' && !strcmp(how, "double")) s->borders[s->nborders] |= BD_DBL;
    } else if (!strcmp(l, "xf") && s->in_cellxfs && s->nxf < MAXXF) {
        XXf *x = &s->xf[s->nxf];
        memset(x, 0, sizeof *x);
        const char *v;
        if ((v = attr(a, "numFmtId"))) x->numfmt = atoi(v);
        if ((v = attr(a, "fontId"))) x->font = atoi(v);
        if ((v = attr(a, "fillId"))) x->fill = atoi(v);
        if ((v = attr(a, "borderId"))) x->border = atoi(v);
        s->in_xf = 1;
    } else if (s->in_xf && !strcmp(l, "protection")) {
        const char *locked = attr(a, "locked");
        if (locked && (!strcmp(locked, "0") || !strcmp(locked, "false"))) s->xf[s->nxf].open = 1;
    } else if (s->in_xf && !strcmp(l, "alignment")) {
        XXf *x = &s->xf[s->nxf];
        const char *h = attr(a, "horizontal"), *w = attr(a, "wrapText");
        if (h)
            x->align = !strcmp(h, "left")                                   ? AL_LEFT
                       : !strcmp(h, "center")                               ? AL_CENTER
                       : !strcmp(h, "centerContinuous")                     ? AL_ACROSS
                       : !strcmp(h, "right")                                ? AL_RIGHT
                       : !strcmp(h, "justify") || !strcmp(h, "distributed") ? AL_BOTH
                                                                            : 0;
        if (w && (!strcmp(w, "1") || !strcmp(w, "true"))) x->wrap = 1;
        if (x->align == AL_BOTH) x->wrap = 1; /* as Excel does with these */
        const char *vt = attr(a, "vertical");
        const char *sf = attr(a, "shrinkToFit");
        if (sf && (!strcmp(sf, "1") || !strcmp(sf, "true"))) x->shrink = 1;
        const char *in = attr(a, "indent"), *tr = attr(a, "textRotation");
        if (tr) { /* 0..180 degrees, or 255 for letters stacked */
            int d = atoi(tr);
            x->turn = (d > 0 && d <= 180) || d == 255 ? d : 0;
        }
        if (in) x->indent = atoi(in) > 0 ? (atoi(in) > 15 ? 15 : atoi(in)) : 0;
        if (vt) x->valign = !strcmp(vt, "top") ? 1 : !strcmp(vt, "center") ? 2 : 0;
    }
}
static void st_end(void *ud, const char *el)
{
    Styles *s = ud;
    const char *l = local(el);
    if (!strcmp(l, "dxfs")) s->in_dxfs = 0;
    if (s->own && !strcmp(l, "xf")) {
        s->own = 0;
        if (s->nxf > 0 && s->nxf <= MAXXF && s->rec.n > 0 && s->rec.n < 600) /* the one just counted */
            s->xf[s->nxf - 1].tail = strdup((char *)s->rec.b);
    } else if (s->in_font || s->in_fill || s->in_border || s->own) {
        buf_f(&s->rec, "</%.40s>", l);
        const char *x = s->rec.n > 0 && s->rec.n < 900 ? (const char *)s->rec.b : NULL;
        if (x && s->in_font && !strcmp(l, "font")) s->fontx[s->nfonts] = strdup(x);
        if (x && s->in_fill && !strcmp(l, "fill")) s->fillx[s->nfills] = strdup(x);
        if (x && s->in_border && !strcmp(l, "border") && s->nborders < MAXXF) s->borderx[s->nborders] = strdup(x);
    }
    if (!strcmp(l, "fonts"))
        s->in_fonts = 0;
    else if (!strcmp(l, "fills"))
        s->in_fills = 0;
    else if (!strcmp(l, "borders"))
        s->in_borders = 0;
    else if (!strcmp(l, "cellXfs"))
        s->in_cellxfs = 0;
    else if (!strcmp(l, "font") && s->in_font) {
        s->in_font = 0;
        s->nfonts++;
    } else if (!strcmp(l, "fill") && s->in_fill) {
        s->in_fill = 0;
        s->nfills++;
    } else if (!strcmp(l, "border") && s->in_border) {
        s->in_border = 0;
        s->nborders++;
    } else if (!strcmp(l, "xf") && s->in_xf) {
        s->in_xf = 0;
        s->nxf++;
    }
}

/* day and month alone, as in "m/d" or "d-m": no digit places, outside quotes and brackets */
static int is_short_date(const char *c)
{
    int quote = 0, bracket = 0, day = 0;
    for (; *c; c++) {
        if (*c == '"')
            quote = !quote;
        else if (quote)
            continue;
        else if (*c == '\\' && c[1])
            c++;
        else if (*c == '[')
            bracket = 1;
        else if (*c == ']')
            bracket = 0;
        else if (!bracket) {
            if (*c == '0' || *c == '#' || *c == '?' || *c == '@') return 0;
            day |= *c == 'd' || *c == 'D';
        }
    }
    return day;
}

static int map_numfmt(Styles *s, int id)
{
    switch (id) {
    case 0:
        return NF_GENERAL;
    case 1:
        return NF_INT;
    case 2:
        return NF_2DEC;
    case 3:
        return NF_THOUSANDS;
    case 4:
        return NF_THOUSANDS2;
    case 38:
    case 39:
    case 40:
        return NF_NEGRED;
    case 9:
        return NF_PERCENT0;
    case 10:
        return NF_PERCENT2;
    case 5:
    case 6:
    case 7:
    case 8:
    case 41:
    case 42:
    case 43:
    case 44:
        return NF_CURRENCY;
    case 11:
    case 48:
        return NF_SCI;
    case 12:
    case 13:
        return NF_FRACTION;
    case 18:
    case 19:
    case 20:
    case 21:
    case 45:
    case 46:
    case 47:
        return NF_TIME;
    case 14:
    case 15:
    case 16:
    case 17:
    case 22:
        return NF_DATE;
    }
    for (int i = 0; i < s->nnf; i++)
        if (s->nfm[i].id == id) {
            const char *c = s->nfm[i].code;
            if (strchr(c, '%')) return strchr(c, '.') ? NF_PERCENT2 : NF_PERCENT0;
            if (strstr(c, "mmmm")) return NF_LONGDATE;
            if (strstr(c, "yy") || strstr(c, "mmm") || strstr(c, "dd")) return NF_DATE;
            if (strstr(c, "h:") || strstr(c, "mm:ss")) return NF_TIME;
            if (strstr(c, "E+")) return NF_SCI;
            if (strstr(c, "?/")) return NF_FRACTION;
            if (strchr(c, '$')) return NF_CURRENCY;
            if (strstr(c, "[Red]") && strstr(c, "#,##0")) return NF_NEGRED;
            if (strstr(c, "#,##0.00")) return NF_THOUSANDS2;
            if (strstr(c, "#,##0")) return NF_THOUSANDS;
            if (strstr(c, "0.00")) return NF_2DEC;
            if (!strcmp(c, "0")) return NF_INT;
            if (is_short_date(c)) return NF_DATE;
        }
    return NF_GENERAL;
}

/* ================================================================ sheet */
typedef struct {
    Sheet *sh;
    long split_x, split_y; /* where a split's bars are, in twips, until the rows' heights are known */
    int rule;
    int tinting, ntints; /* 1 + the bar or scale rule whose colours are being read */
    u32 tints[3];
    char icons[200];                /* the icon set being read; empty when none is */
    int iconing; /* 1 + its rule */ /* the conditional format being read, or -1 */
    Rule pend;
    int in_formula;                  /* the number a highlight rule compares with */
    int ranged;                      /* the block of rules being read names cells the sheet has */
    char ranges[400];                /* everything a rule or data-entry rule covers: several ranges, parted by spaces */
    int rules_from, lists_from;      /* what the sheet had before them */
    char cell_op[20], first_of[200]; /* a comparison rule's operator, and the first of two bounds */
    int in_band;                     /* 1 reading the page header, 2 the footer */
    int spark;                       /* inside a group of sparklines: 1 lines, 2 columns */
    int spark_text;                  /* collecting one's range or its cell */
    int spark_from[4];
    int in_filter; /* inside autoFilter; 2 once its choices proved too long to keep */
    int in_breaks; /* 1 reading the row page breaks, 2 the column ones */
    int in_list;   /* the choices of a drop-down list */
    int limits;    /* the validation being read holds numbers between two */
    PickList list;
    Buf cf;
    SS *ss;
    Runs runs;
    u16 *xf2style;
    int nxf;
    int in_c, in_v, in_f, in_t, in_is, in_rph, r, c, row_ht_set;
    char type[16];
    u16 style;
    Buf v, f, t;
    char ftype[12];
    int si;
    int arows, acols; /* the block of the array formula being read */
    int arrays;       /* this sheet has some */
    struct {
        int r, c;
        char *f;
    } shared[256];
    int nshared;
    char drawing_rid[16];
    int in_cols;
} SX;

/* the elements that say what a filter has picked */
static int filter_part(const char *l)
{
    static const char *const parts[] = {"filterColumn", "filters",       "filter", "customFilters",
                                        "customFilter", "dynamicFilter", "top10",  "dateGroupItem"};
    for (int i = 0; i < (int)(sizeof parts / sizeof parts[0]); i++)
        if (!strcmp(l, parts[i])) return 1;
    return 0;
}

/* all of the choices or none of them: half a list would hide the wrong rows */
static void filter_keep(SX *x, Buf *v)
{
    char *to = x->sh->fcrit;
    size_t have = strlen(to);
    if (x->in_filter == 1 && !v->bad && have + v->n < sizeof x->sh->fcrit) {
        memcpy(to + have, v->b, v->n);
        to[have + v->n] = 0;
    } else {
        x->in_filter = 2;
        to[0] = 0;
    }
    free(v->b);
}

/* "C4" for row 3, column 2 */
static void spark_ref(char *out, int r, int c)
{
    int n = 0;
    if (c >= 26) out[n++] = 'A' + c / 26 - 1;
    out[n++] = 'A' + c % 26;
    snprintf(out + n, 8, "%d", r + 1);
}

/* the cell at the start of s, past any $; returns what follows, or NULL */
static const char *spark_cell(const char *s, int *r, int *c)
{
    long col = 0, row = 0;
    if (*s == '$') s++;
    while (isalpha((u8)*s) && col <= MAXC)
        col = col * 26 + (toupper((u8)*s++) - 'A' + 1);
    if (*s == '$') s++;
    while (isdigit((u8)*s) && row <= MAXR)
        row = row * 10 + (*s++ - '0');
    if (col < 1 || col > MAXC || row < 1 || row > MAXR) return NULL;
    *c = col - 1, *r = row - 1;
    return s;
}

/* a range on this sheet, as "'Sheet1'!A1:C1"; other sheets are not charted here */
static int spark_range(const Sheet *sh, const char *s, int out[4])
{
    const char *bang = strrchr(s, '!');
    if (bang) {
        char name[128];
        int n = 0, quoted = *s == '\'';
        for (const char *p = s + quoted; p < bang - quoted && n < 127; p++) {
            name[n++] = *p;
            if (quoted && *p == '\'' && p[1] == '\'') p++;
        }
        name[n] = 0;
        if (strcasecmp(name, sh->name)) return 0;
        s = bang + 1;
    }
    if (!(s = spark_cell(s, &out[0], &out[1]))) return 0;
    out[2] = out[0], out[3] = out[1];
    if (*s == ':' && !(s = spark_cell(s + 1, &out[2], &out[3]))) return 0;
    return out[2] >= out[0] && out[3] >= out[1];
}

/* what a data-entry rule says to the person typing */
static u16 msg_of(const char **a)
{
    static const char *const name[] = {"showInputMessage", "errorStyle", "promptTitle",
                                       "prompt",           "errorTitle", "error"};
    const char *prompt = attr(a, "prompt"), *error = attr(a, "error"), *shown = attr(a, "showErrorMessage");
    int stops = shown && (shown[0] == '1' || shown[0] == 't'); /* left out, the file lets anything in */
    if (!prompt && !error && !attr(a, "errorStyle") && stops) return 0;
    Buf b = {0};
    buf_f(&b, " showErrorMessage=\"%d\"", stops);
    for (int i = 0; i < 6; i++) {
        const char *v = attr(a, name[i]);
        if (!v || strlen(v) > 260) continue;
        buf_f(&b, " %s=\"", name[i]);
        for (const char *c = v; *c; c++) /* a line break in an attribute has to be written as one */
            if (*c == '\n')
                buf_s(&b, "&#10;");
            else
                buf_esc(&b, c, 1);
        buf_s(&b, "\"");
    }
    int id = b.b && !b.bad ? list_msg_keep((char *)b.b, prompt ? prompt : "", error ? error : "") : 0;
    free(b.b);
    return id;
}

/* the next range of a list of them; 0 when there are no more that the sheet has room for */
static int next_range(const char **s, int *r1, int *c1, int *r2, int *c2)
{
    while (**s) {
        char one[2][16] = {"", ""};
        int part = 0, n = 0;
        while (**s == ' ')
            (*s)++;
        for (; **s && **s != ' '; (*s)++)
            if (**s == ':')
                part = 1, n = 0;
            else if (n < 15)
                one[part][n++] = **s, one[part][n] = 0;
        if (!one[0][0] || ref_parse(one[0], r1, c1) != 0) continue;
        *r2 = *r1, *c2 = *c1;
        if (one[1][0] && ref_parse(one[1], r2, c2) != 0) continue;
        if (*r1 >= 0 && *c1 >= 0 && *r2 < MAXR && *c2 < MAXC && *r2 >= *r1 && *c2 >= *c1) return 1;
    }
    return 0;
}

/* what was read for the first range goes for each of the others too */
static void spread_rules(SX *x)
{
    const char *s = x->ranges;
    int r1, c1, r2, c2, end = x->sh->nrule;
    if (!next_range(&s, &r1, &c1, &r2, &c2)) return;
    while (next_range(&s, &r1, &c1, &r2, &c2))
        for (int i = x->rules_from; i < end && x->sh->nrule < MAXRULES; i++) {
            Rule q = x->sh->rules[i];
            if (q.type == RULE_FORMULA) { /* written for the first cell of the first range: moved to this one's */
                char *f = shift_formula(rule_formula((int)q.val), r1 - q.r1, c1 - q.c1);
                int id = f ? rule_formula_keep(f) : 0;
                free(f);
                if (!id) continue;
                q.val = id;
            }
            q.r1 = r1, q.c1 = c1, q.r2 = r2, q.c2 = c2;
            x->sh->rules[x->sh->nrule++] = q;
        }
}

static void spread_lists(SX *x)
{
    const char *s = x->ranges;
    int r1, c1, r2, c2;
    if (x->sh->nlists != x->lists_from + 1 || !next_range(&s, &r1, &c1, &r2, &c2)) return;
    while (next_range(&s, &r1, &c1, &r2, &c2) && x->sh->nlists < MAXLISTS) {
        PickList l = x->sh->lists[x->lists_from];
        l.r1 = r1, l.c1 = c1, l.r2 = r2, l.c2 = c2;
        x->sh->lists[x->sh->nlists++] = l;
    }
}

static void sx_start(void *ud, const char *el, const char **a)
{
    const char *swapped[24];
    char colour[12];
    a = themed(a, swapped, colour);
    SX *x = ud;
    const char *l = local(el), *v;
    if (!strcmp(l, "sparklineGroup")) {
        const char *t = attr(a, "type");
        x->spark = t && strcmp(t, "line") ? 2 : 1;
        return;
    }
    if (x->spark) { /* its "f" is a range, not a cell's formula */
        if (!strcmp(l, "sparkline")) x->spark_from[2] = -1;
        if (!strcmp(l, "f") || !strcmp(l, "sqref")) x->spark_text = 1, x->cf.n = 0;
        return;
    }
    if (!strcmp(l, "dataValidation")) {
        const char *t = attr(a, "type"), *ref = attr(a, "sqref");
        x->lists_from = x->sh->nlists;
        snprintf(x->ranges, sizeof x->ranges, "%s", ref ? ref : "");
        char one[16], two[16];
        int r1, c1, r2, c2, n = 0;
        memset(&x->list, 0, sizeof x->list);
        x->list.r1 = -1;
        const char *op = attr(a, "operator");
        x->limits = t && (!strcmp(t, "whole") || !strcmp(t, "decimal")) && (!op || !strcmp(op, "between"));
        if (!t || (strcmp(t, "list") && !x->limits) || !ref) return;
        x->list.msg = msg_of(a);
        while (*ref && *ref != ':' && *ref != ' ' && n < 15)
            one[n++] = *ref++;
        one[n] = 0;
        n = 0;
        if (*ref == ':')
            for (ref++; *ref && *ref != ' ' && n < 15;)
                two[n++] = *ref++;
        two[n] = 0;
        if (ref_parse(one, &r1, &c1) != 0) return;
        r2 = r1, c2 = c1;
        if (two[0] && ref_parse(two, &r2, &c2) != 0) return;
        if (r1 >= 0 && c1 >= 0 && r2 < MAXR && c2 < MAXC && r2 >= r1 && c2 >= c1)
            x->list = (PickList){r1, c1, r2, c2, "", x->list.msg};
    } else if ((!strcmp(l, "formula1") || (x->limits && !strcmp(l, "formula2"))) && x->list.r1 >= 0) {
        x->in_list = 1;
        buf_clear(&x->cf);
    } else if (!strcmp(l, "mergeCell")) {
        const char *ref = attr(a, "ref"), *colon = ref ? strchr(ref, ':') : NULL;
        char one[16];
        int r1, c1, r2, c2;
        if (colon && colon - ref < 15) {
            snprintf(one, sizeof one, "%.*s", (int)(colon - ref), ref);
            if (ref_parse(one, &r1, &c1) == 0 && ref_parse(colon + 1, &r2, &c2) == 0 && r1 >= 0 && c1 >= 0 &&
                r2 >= r1 && c2 >= c1 && r2 < MAXR && c2 < MAXC && x->sh->nmerge < MAXMERGE)
                x->sh->merges[x->sh->nmerge++] = (Merge){r1, c1, r2, c2};
        }
    } else if (!strcmp(l, "conditionalFormatting")) {
        x->rule = -1;
        x->ranged = 0;
        const char *ref = attr(a, "sqref");
        x->rules_from = x->sh->nrule;
        snprintf(x->ranges, sizeof x->ranges, "%s", ref ? ref : "");
        char one[16];
        int n = 0, r1, c1, r2, c2;
        while (ref && *ref && *ref != ':' && *ref != ' ' && n < 15)
            one[n++] = *ref++;
        one[n] = 0;
        if (ref_parse(one, &r1, &c1) == 0) {
            r2 = r1, c2 = c1;
            if (*ref == ':') {
                for (n = 0, ref++; *ref && *ref != ' ' && n < 15;)
                    one[n++] = *ref++;
                one[n] = 0;
                if (ref_parse(one, &r2, &c2) != 0) return;
            }
            if (r1 >= 0 && c1 >= 0 && r2 < MAXR && c2 < MAXC && x->sh->nrule < MAXRULES) {
                x->rule = x->sh->nrule;
                x->pend = (Rule){r1, c1, r2, c2, 0};
                x->ranged = 1;
            }
        }
    } else if (!strcmp(l, "cfRule")) {
        if (x->ranged && x->sh->nrule < MAXRULES) x->rule = x->sh->nrule; /* each of the block's rules in turn */
        x->pend.type = 0, x->pend.val = 0, x->pend.fill = x->pend.ink = x->pend.mid = 0;
        x->cell_op[0] = x->first_of[0] = 0;
        const char *t = attr(a, "type");
        if (x->rule >= 0 && t && (!strcmp(t, "dataBar") || !strcmp(t, "colorScale"))) {
            x->pend.type = !strcmp(t, "dataBar") ? RULE_BAR : RULE_SCALE;
            x->pend.fill = x->pend.ink = x->pend.mid = 0;
            x->tinting = x->sh->nrule + 1, x->ntints = 0; /* its colours follow */
            x->sh->rules[x->sh->nrule++] = x->pend;
            x->rule = -1;
        } else if (x->rule >= 0 && t && !strcmp(t, "duplicateValues")) {
            x->pend.type = RULE_DUP;
            x->sh->rules[x->sh->nrule++] = x->pend;
            x->rule = -1;
        } else if (x->rule >= 0 && t && !strcmp(t, "aboveAverage")) {
            const char *above = attr(a, "aboveAverage");
            x->pend.type = above && (above[0] == '0' || above[0] == 'f') ? RULE_BELOW : RULE_ABOVE;
            x->sh->rules[x->sh->nrule++] = x->pend;
            x->rule = -1;
        } else if (x->rule >= 0 && t && !strcmp(t, "uniqueValues")) {
            x->pend.type = RULE_UNIQUE;
            x->sh->rules[x->sh->nrule++] = x->pend;
            x->rule = -1;
        } else if (x->rule >= 0 && t && !strcmp(t, "containsBlanks")) {
            x->pend.type = RULE_BLANK;
            x->sh->rules[x->sh->nrule++] = x->pend;
            x->rule = -1;
        } else if (x->rule >= 0 && t && !strcmp(t, "top10")) {
            const char *bottom = attr(a, "bottom"), *rank = attr(a, "rank"), *percent = attr(a, "percent");
            if (!percent || percent[0] == '0' || percent[0] == 'f') { /* a percentage is not a count */
                x->pend.type = bottom && (bottom[0] == '1' || bottom[0] == 't') ? RULE_BOTTOM : RULE_TOP;
                x->pend.val = rank ? atoi(rank) : 10;
                x->sh->rules[x->sh->nrule++] = x->pend;
            }
            x->rule = -1;
        } else if (x->rule >= 0 && t && !strcmp(t, "iconSet")) {
            x->pend.type = RULE_ICONS;
            x->pend.fill = x->pend.ink = x->pend.mid = 0;
            x->pend.val = 0;
            x->iconing = x->sh->nrule + 1; /* added when its thresholds are in */
            x->icons[0] = 0;
        } else if (x->rule >= 0 && t &&
                   (!strcmp(t, "expression") || !strcmp(t, "containsText") || !strcmp(t, "notContainsText") ||
                    !strcmp(t, "beginsWith") || !strcmp(t, "endsWith") || !strcmp(t, "notContainsBlanks") ||
                    !strcmp(t, "containsErrors") || !strcmp(t, "notContainsErrors") || !strcmp(t, "timePeriod"))) {
            /* each of these comes with the formula that says what it means */
            const char *id = attr(a, "dxfId");
            int d = id ? atoi(id) : -1;
            x->pend.type = RULE_FORMULA;
            x->pend.fill = d >= 0 && d < MAXDXF ? file_dxf[d].fill : 0;
            x->pend.ink = d >= 0 && d < MAXDXF ? file_dxf[d].ink : 0;
        } else if (x->rule >= 0 && t && !strcmp(t, "cellIs")) {
            const char *op = attr(a, "operator");
            if (op && (!strcmp(op, "greaterThan") || !strcmp(op, "lessThan")))
                x->pend.type = !strcmp(op, "greaterThan") ? RULE_GT : RULE_LT;
            else if (op && !strcmp(op, "equal"))
                x->pend.type = RULE_EQ;
            else
                x->pend.type = RULE_FORMULA;
            if (op && strlen(op) < sizeof x->cell_op) strcpy(x->cell_op, op);
            const char *id = attr(a, "dxfId");
            int d = id ? atoi(id) : -1;
            x->pend.fill = d >= 0 && d < MAXDXF ? file_dxf[d].fill : 0;
            x->pend.ink = d >= 0 && d < MAXDXF ? file_dxf[d].ink : 0;
        }
    } else if (!strcmp(l, "formula") && x->rule >= 0 && x->pend.type >= RULE_GT) {
        x->in_formula = 1;
        buf_clear(&x->cf);
    } else if (!strcmp(l, "iconSet") && x->iconing) {
        const char *name = attr(a, "iconSet"), *rev = attr(a, "reverse"), *shown = attr(a, "showValue");
        if (!name || strlen(name) > 30 || strpbrk(name, "<>&\"|;")) name = "3TrafficLights1";
        snprintf(x->icons, sizeof x->icons, "%s|%d|%d", name, rev && (rev[0] == '1' || rev[0] == 't'),
                 !shown || shown[0] == '1' || shown[0] == 't');
    } else if (!strcmp(l, "cfvo") && x->iconing && x->icons[0]) {
        const char *kind = attr(a, "type"), *val = attr(a, "val");
        char *end = NULL;
        double v = val ? strtod(val, &end) : 0;
        size_t have = strlen(x->icons);
        if (val && (end == val || *end)) /* a threshold taken from a cell or formula is not one this can use */
            x->iconing = 0;
        else
            snprintf(x->icons + have, sizeof x->icons - have, ";%s:%.15g",
                     kind && !strcmp(kind, "num")          ? "num"
                     : kind && !strcmp(kind, "percentile") ? "percentile"
                                                           : "percent",
                     v);
    } else if (!strcmp(l, "color") && x->tinting) {
        const char *rgb = attr(a, "rgb");
        if (x->ntints < 3)
            x->tints[x->ntints] =
                rgb && strlen(rgb) >= 6 ? (u32)strtoul(rgb + strlen(rgb) - 6, NULL, 16) | 0x1000000 : 0;
        x->ntints++;
    } else if (!strcmp(l, "tabColor")) {
        const char *rgb = attr(a, "rgb");
        if (rgb && strlen(rgb) >= 6) x->sh->tab = (u32)strtoul(rgb + strlen(rgb) - 6, NULL, 16) | 0x1000000;
    } else if (!strcmp(l, "oddHeader") || !strcmp(l, "oddFooter")) {
        x->in_band = l[3] == 'H' ? 1 : 2;
        buf_clear(&x->cf);
    } else if (!strcmp(l, "sheetProtection")) {
        char *to = x->sh->protect;
        size_t most = sizeof x->sh->protect, have = 0;
        for (int i = 0; a[i] && a[i + 1]; i += 2) {
            Buf v = {0};
            buf_esc(&v, a[i + 1], strlen(a[i + 1]));
            int n = snprintf(to + have, most - have, " %s=\"%.*s\"", a[i], (int)v.n, v.b ? (char *)v.b : "");
            free(v.b);
            if (n < 0 || (size_t)n >= most - have) { /* half a password would lock the sheet for good */
                snprintf(to, most, " sheet=\"1\"");
                break;
            }
            have += n;
        }
    } else if (x->in_filter && filter_part(l)) {
        Buf v = {0};
        buf_f(&v, "<%s", l);
        for (int i = 0; a[i] && a[i + 1]; i += 2) {
            buf_f(&v, " %s=\"", a[i]);
            buf_esc(&v, a[i + 1], strlen(a[i + 1]));
            buf_s(&v, "\"");
        }
        buf_s(&v, ">");
        filter_keep(x, &v);
    } else if (x->in_filter && (!strcmp(l, "colorFilter") || !strcmp(l, "iconFilter"))) {
        x->in_filter = 2; /* these lean on styles that are not kept */
        x->sh->fcrit[0] = 0;
    } else if (!strcmp(l, "autoFilter")) {
        x->in_filter = 1;
        x->sh->fcrit[0] = 0;
        const char *ref = attr(a, "ref"), *colon = ref ? strchr(ref, ':') : NULL;
        char first[12];
        int r1, c1, r2, c2;
        if (colon && colon - ref < (int)sizeof first) {
            snprintf(first, sizeof first, "%.*s", (int)(colon - ref), ref);
            if (!ref_parse(first, &r1, &c1) && !ref_parse(colon + 1, &r2, &c2) && r1 >= 0 && c1 >= 0 && r1 < MAXR &&
                c2 >= c1 && c2 < MAXC && r2 >= r1) {
                x->sh->afilter[0] = (Merge){r1, c1, r2 < MAXR ? r2 : MAXR - 1, c2};
                x->sh->nafilter = 1;
            }
        }
    } else if (!strcmp(l, "rowBreaks") || !strcmp(l, "colBreaks")) {
        x->in_breaks = l[0] == 'r' ? 1 : 2;
    } else if (!strcmp(l, "brk") && x->in_breaks) {
        const char *id = attr(a, "id"); /* how many come before the break */
        int n = id ? atoi(id) : 0;
        if (x->in_breaks == 1 && n > 0 && n < MAXR) x->sh->rbreak[n] = 1;
        if (x->in_breaks == 2 && n > 0 && n < MAXC) x->sh->cbreak[n] = 1;
    } else if (!strcmp(l, "outlinePr")) {
        const char *below = attr(a, "summaryBelow"), *right = attr(a, "summaryRight");
        x->sh->sum_first = (below && (*below == '0' || *below == 'f')) | (right && (*right == '0' || *right == 'f'))
                                                                             << 1;
    } else if (!strcmp(l, "pageMargins")) {
        const char *hd = attr(a, "header"), *ft = attr(a, "footer");
        float h = hd ? (float)strtod(hd, NULL) : 0.3f, f = ft ? (float)strtod(ft, NULL) : 0.3f;
        x->sh->hf[0] = h >= 0 && h < 3 && h != 0.3f ? (h ? h : 0.001f) : 0;
        x->sh->hf[1] = f >= 0 && f < 3 && f != 0.3f ? (f ? f : 0.001f) : 0;
        static const char *const side[4] = {"left", "right", "top", "bottom"};
        float *m = x->sh->marg;
        for (int i = 0; i < 4; i++) {
            const char *v = attr(a, side[i]);
            float in = v ? (float)strtod(v, NULL) : 0;
            m[i] = in > 0 && in < 3 ? in : 0.01f; /* none at all is kept as next to none */
        }
        if (m[0] == 0.7f && m[1] == 0.7f && m[2] == 0.75f && m[3] == 0.75f) memset(m, 0, sizeof x->sh->marg);
    } else if (!strcmp(l, "printOptions")) {
        const char *grid = attr(a, "gridLines");
        x->sh->grid_print = grid && (grid[0] == '1' || grid[0] == 't');
        const char *heads = attr(a, "headings");
        x->sh->head_print = heads && (heads[0] == '1' || heads[0] == 't');
        const char *mid = attr(a, "horizontalCentered");
        x->sh->centred = mid && (mid[0] == '1' || mid[0] == 't');
        const char *down = attr(a, "verticalCentered");
        x->sh->vcentred = down && (down[0] == '1' || down[0] == 't');
    } else if (!strcmp(l, "pageSetup")) {
        const char *notes = attr(a, "cellComments");
        x->sh->note_print = notes && !strcmp(notes, "atEnd");
        const char *way = attr(a, "orientation"), *size = attr(a, "paperSize");
        int paper = size ? atoi(size) : 0;
        x->sh->paper = paper == 1 || paper == 5 || paper == 8 || paper == 9 ? (u8)paper : 0;
        const char *by = attr(a, "scale");
        int pct = by ? atoi(by) : 0;
        x->sh->pscale = pct >= 10 && pct <= 400 && pct != 100 ? pct : 0;
        x->sh->turned = !way ? 0 : !strcmp(way, "portrait") ? 1 : !strcmp(way, "landscape") ? 2 : 0;
        static const char *const other[] = {"fitToWidth",         "fitToHeight", "pageOrder",
                                            "blackAndWhite",      "draft",       "firstPageNumber",
                                            "useFirstPageNumber", "errors",      "copies"};
        char *out = x->sh->psextra;
        out[0] = 0;
        for (int i = 0; i < 10; i++) {
            const char *name = i < 9 ? other[i] : "cellComments", *v = attr(a, name);
            size_t have = strlen(out);
            if (i == 9 && (!v || strcmp(v, "asDisplayed"))) continue;
            if (!v || strlen(v) > 16 || strpbrk(v, "<>&\"") ||
                have + strlen(name) + strlen(v) + 5 >= sizeof x->sh->psextra)
                continue;
            snprintf(out + have, sizeof x->sh->psextra - have, " %s=\"%s\"", name, v);
        }
    } else if (!strcmp(l, "pageSetUpPr")) {
        const char *fit = attr(a, "fitToPage");
        x->sh->fit = fit && (fit[0] == '1' || fit[0] == 't');
    } else if (!strcmp(l, "sheetView")) {
        const char *grid = attr(a, "showGridLines"), *head = attr(a, "showRowColHeaders");
        x->sh->no_grid = grid && (grid[0] == '0' || grid[0] == 'f');
        x->sh->no_head = head && (head[0] == '0' || head[0] == 'f');
        const char *first = attr(a, "topLeftCell"); /* where the upper left pane starts, if there is a split */
        int fr, fc;
        if (first && !ref_parse(first, &fr, &fc) && fr >= 0 && fc >= 0 && fr < MAXR && fc < MAXC)
            x->sh->lead_r = (u16)fr, x->sh->lead_c = (u16)fc;
        const char *rtl = attr(a, "rightToLeft");
        x->sh->rtl = rtl && (*rtl == '1' || *rtl == 't');
        const char *size = attr(a, "zoomScale");
        int pct = size ? atoi(size) : 0;
        x->sh->zoompct = pct >= 10 && pct <= 400 && pct != 100 ? pct : 0;
        const char *zeros = attr(a, "showZeros");
        x->sh->no_zero = zeros && (zeros[0] == '0' || zeros[0] == 'f');
    } else if (!strcmp(l, "selection")) {
        const char *at = attr(a, "activeCell"); /* the last one is the pane in use */
        int r, c;
        if (at && !ref_parse(at, &r, &c) && r >= 0 && c >= 0 && r < MAXR && c < MAXC)
            x->sh->cur_r = r, x->sh->cur_c = c;
    } else if (!strcmp(l, "pane")) {
        const char *state = attr(a, "state");
        if (!state || !strcmp(state, "split")) { /* bars placed by distance: see split_panes */
            x->split_x = (v = attr(a, "xSplit")) ? atol(v) : 0;
            x->split_y = (v = attr(a, "ySplit")) ? atol(v) : 0;
        } else if (!strncmp(state, "frozen", 6)) {
            int across = (v = attr(a, "xSplit")) ? atoi(v) : 0, down = (v = attr(a, "ySplit")) ? atoi(v) : 0;
            x->sh->frozen_c = across > 0 && across < 64 ? across : 0;
            x->sh->frozen_r = down > 0 && down < 64 ? down : 0;
        }
    } else if (!strcmp(l, "sheetFormatPr")) { /* comes before the columns and rows that differ from it */
        double w = (v = attr(a, "defaultColWidth")) ? atof(v) : 0;
        double h = (v = attr(a, "defaultRowHeight")) ? atof(v) : 0;
        if (w > 0 && w <= 255) {
            x->sh->defw = (float)floor(w * 7 + 5);
            for (int c = 0; c < MAXC; c++)
                x->sh->colw[c] = x->sh->defw;
        }
        if (h > 0 && h <= 409 && fabs(h - 15) > 0.5) { /* 15 points is what rows are anyway */
            x->sh->defh = (float)(h * 4.0 / 3.0);
            for (int r = 0; r < MAXR; r++)
                x->sh->rowh[r] = x->sh->defh;
        }
    } else if (!strcmp(l, "col")) {
        int mn = (v = attr(a, "min")) ? atoi(v) : 0, mx = (v = attr(a, "max")) ? atoi(v) : 0;
        double w = (v = attr(a, "width")) ? atof(v) : 0;
        const char *hid = attr(a, "hidden");
        if (w > 255) w = 255; /* Excel's widest column; an unbounded width would poison every position sum */
        float px = hid && !strcmp(hid, "1") ? 0 : (float)floor(w * 7 + 5);
        if (mn < 1) mn = 1;
        if (w > 0)
            for (int c = mn - 1; c < mx && c < MAXC; c++) {
                x->sh->colw[c] = px;
                x->sh->hidw[c] = px ? 0 : (u16)floor(w * 7 + 5);
            }
        int deep = (v = attr(a, "outlineLevel")) ? atoi(v) : 0;
        if (deep > 0 && deep <= 7)
            for (int c = mn - 1; c < mx && c < MAXC; c++)
                x->sh->clevel[c] = deep;
    } else if (!strcmp(l, "row")) {
        int rv = (v = attr(a, "r")) ? atoi(v) : 0;
        int r = rv > 0 ? rv - 1 : -1;
        const char *ht = attr(a, "ht");
        double hpt = ht ? atof(ht) : 0;
        if (hpt > 409.5) hpt = 409.5; /* Excel's tallest row */
        if (r >= 0 && r < MAXR && ht && hpt >= 0) x->sh->rowh[r] = (float)(hpt * 4.0 / 3.0);
        const char *gone = attr(a, "hidden");
        if (r >= 0 && r < MAXR && gone && !strcmp(gone, "1")) x->sh->rowh[r] = 0;
        int deep = (v = attr(a, "outlineLevel")) ? atoi(v) : 0;
        if (r >= 0 && r < MAXR && deep > 0 && deep <= 7) x->sh->rlevel[r] = deep;
    } else if (!strcmp(l, "c")) {
        x->in_c = 1;
        x->r = x->c = -1;
        x->type[0] = 0;
        x->style = 0;
        buf_clear(&x->v);
        buf_clear(&x->f);
        buf_clear(&x->t);
        x->ftype[0] = 0;
        x->si = -1;
        if ((v = attr(a, "r"))) ref_parse(v, &x->r, &x->c);
        if ((v = attr(a, "t"))) snprintf(x->type, sizeof x->type, "%s", v);
        if ((v = attr(a, "s"))) {
            int i = atoi(v);
            x->style = (i >= 0 && i < x->nxf) ? x->xf2style[i] : 0;
        }
    } else if (x->in_c && !strcmp(l, "v"))
        x->in_v = 1;
    else if (x->in_c && !strcmp(l, "f")) {
        x->in_f = 1;
        if ((v = attr(a, "t"))) snprintf(x->ftype, sizeof x->ftype, "%s", v);
        if ((v = attr(a, "si"))) x->si = atoi(v);
        x->arows = x->acols = 0;
        const char *kind = attr(a, "t"), *ref = attr(a, "ref"), *colon = ref ? strchr(ref, ':') : NULL;
        if (kind && !strcmp(kind, "array") && colon) {
            char one[16];
            int r1, c1, r2, c2;
            snprintf(one, sizeof one, "%.*s", (int)(colon - ref), ref);
            if (!ref_parse(one, &r1, &c1) && !ref_parse(colon + 1, &r2, &c2) && r2 >= r1 && c2 >= c1 && r2 < MAXR &&
                c2 < MAXC && (r2 - r1 + 1) * (c2 - c1 + 1) > 1 && (r2 - r1 + 1) * (c2 - c1 + 1) <= 500)
                x->arows = r2 - r1 + 1, x->acols = c2 - c1 + 1;
        }
    } else if (x->in_c && !strcmp(l, "is"))
        x->in_is = 1, runs_reset(&x->runs);
    else if (x->in_is && !x->in_rph && strcmp(l, "rPh") && strcmp(l, "t"))
        runs_start(&x->runs, l, a);
    else if (x->in_c && !strcmp(l, "rPh"))
        x->in_rph = 1;
    else if (x->in_c && x->in_is && !x->in_rph && !strcmp(l, "t"))
        x->in_t = 1;
    else if (!strcmp(l, "drawing")) {
        v = attr(a, "r:id");
        if (v) snprintf(x->drawing_rid, sizeof x->drawing_rid, "%s", v);
    }
}

/* gives the cells under an array formula's block their share of it, over the values the file cached for them */
static void fill_arrays(Sheet *sh)
{
    for (int r = 0; r < MAXR; r++)
        for (int c = 0; c < MAXC; c++)
            sheet_array_fill(sh, r, c);
}

/* is every member of the block still what was put there? Only then can it be saved as one formula again */
static int array_intact(Sheet *sh, int r, int c)
{
    const Cell *x = sheet_cell(sh, r, c, 0);
    if (!x || !x->isf || x->member || !x->arows) return 0;
    for (int i = 0; i < x->arows; i++)
        for (int j = 0; j < x->acols; j++) {
            if (!i && !j) continue;
            char f[520];
            const Cell *m = r + i < MAXR && c + j < MAXC ? sheet_cell(sh, r + i, c + j, 0) : NULL;
            if (!m || !m->member || !m->isf || m->arows != i || m->acols != j ||
                !array_member(x->text, i, j, f, sizeof f) || strcmp(f, m->text))
                return 0;
        }
    return 1;
}

/* files mark functions newer than Excel 2007 with _xlfn., which is not shown here */
static void plain_names(char *f)
{
    char *w = f, quote = 0;
    for (const char *r = f; *r;) {
        if (!quote && (!strncasecmp(r, "_xlfn.", 6) || !strncasecmp(r, "_xlws.", 6) || !strncasecmp(r, "_xlpm.", 6))) {
            r += 6;
            continue;
        }
        if (*r == quote)
            quote = 0;
        else if (!quote && (*r == '"' || *r == '\''))
            quote = *r;
        *w++ = *r++;
    }
    *w = 0;
}

static void sx_end(void *ud, const char *el)
{
    SX *x = ud;
    const char *l = local(el);
    if (x->spark) {
        if (!strcmp(l, "sparklineGroup")) x->spark = 0;
        if (x->spark_text && (!strcmp(l, "f") || !strcmp(l, "sqref"))) {
            char ref[200];
            snprintf(ref, sizeof ref, "%.*s", (int)x->cf.n, x->cf.b ? (char *)x->cf.b : "");
            int at[4];
            x->spark_text = 0;
            if (*l == 'f') {
                if (!spark_range(x->sh, ref, x->spark_from)) x->spark_from[2] = -1;
            } else if (x->spark_from[2] >= 0 && spark_range(x->sh, ref, at))
                spark_add(x->sh, at[0], at[1], x->spark_from[0], x->spark_from[1], x->spark_from[2], x->spark_from[3],
                          x->spark == 2);
        }
        return;
    }
    if (!strcmp(l, "v"))
        x->in_v = 0;
    else if (x->limits && (!strcmp(l, "formula1") || !strcmp(l, "formula2")) && x->in_list) {
        x->in_list = 0;
        const char *f = x->cf.b ? (char *)x->cf.b : "";
        int at = (int)strlen(x->list.items);
        if (!strcmp(l, "formula1"))
            snprintf(x->list.items, sizeof x->list.items, "%s", f);
        else {
            double lo, hi;
            snprintf(x->list.items + at, sizeof x->list.items - at, "..%s", f);
            if (list_limits(&x->list, &lo, &hi) && x->sh->nlists < MAXLISTS) x->sh->lists[x->sh->nlists++] = x->list;
            x->list.r1 = -1;
        }
    } else if (!strcmp(l, "formula1") && x->in_list) {
        x->in_list = 0;
        const char *f = x->cf.b ? (char *)x->cf.b : "";
        int n = (int)strlen(f);
        if (n > 1 && f[0] == '"' && f[n - 1] == '"')
            snprintf(x->list.items, sizeof x->list.items, "%.*s", n - 2, f + 1);
        else if (n && !strchr(f, '!')) /* a list on another sheet is beyond this */
            snprintf(x->list.items, sizeof x->list.items, "=%s", f);
        if (x->list.items[0] && x->sh->nlists < MAXLISTS) x->sh->lists[x->sh->nlists++] = x->list;
        x->list.r1 = -1;
    } else if (x->in_filter && !strcmp(l, "autoFilter")) {
        x->in_filter = 0;
    } else if (x->in_filter && filter_part(l)) {
        Buf v = {0};
        buf_f(&v, "</%s>", l);
        filter_keep(x, &v);
    } else if (x->in_band && (!strcmp(l, "oddHeader") || !strcmp(l, "oddFooter"))) {
        char *to = x->in_band == 1 ? x->sh->head : x->sh->foot;
        snprintf(to, sizeof x->sh->head, "%.*s", (int)x->cf.n, x->cf.b ? (char *)x->cf.b : "");
        x->in_band = 0;
    } else if (x->tinting && (!strcmp(l, "colorScale") || !strcmp(l, "dataBar"))) {
        Rule *q = &x->sh->rules[x->tinting - 1];
        if (q->type == RULE_BAR && x->ntints == 1)
            q->fill = x->tints[0];
        else if (q->type == RULE_SCALE && x->ntints == 2 && x->tints[0] && x->tints[1])
            q->fill = x->tints[0], q->ink = x->tints[1];
        else if (q->type == RULE_SCALE && x->ntints == 3 && x->tints[0] && x->tints[1] && x->tints[2])
            q->fill = x->tints[0], q->mid = x->tints[1], q->ink = x->tints[2];
        x->tinting = 0;
    } else if (x->iconing && !strcmp(l, "iconSet")) {
        int kept = x->icons[0] ? rule_formula_keep(x->icons) : 0;
        if (kept && x->sh->nrule < MAXRULES) {
            x->pend.val = kept;
            x->sh->rules[x->sh->nrule++] = x->pend;
        }
        x->iconing = 0;
        x->rule = -1;
    } else if (!strcmp(l, "conditionalFormatting")) {
        spread_rules(x);
    } else if (!strcmp(l, "dataValidation")) {
        spread_lists(x);
    } else if (!strcmp(l, "formula") && x->in_formula) {
        x->in_formula = 0;
        char *end = NULL, *txt = x->cf.b ? (char *)x->cf.b : "";
        double v = strtod(txt, &end);
        if (x->rule < 0 || !x->cf.n || x->cf.n >= sizeof x->first_of) {
            x->rule = -1;
            return;
        }
        int two = !strcmp(x->cell_op, "between") || !strcmp(x->cell_op, "notBetween");
        if (two && !x->first_of[0]) {
            strcpy(x->first_of, txt);
            return;
        }
        char built[512];
        if (x->cell_op[0] && !(x->pend.type != RULE_FORMULA && end != txt && !*end)) {
            /* compared with another cell, text or a sum, or in a way only a formula says */
            static const char *const op[][2] = {
                {"greaterThan", ">"},         {"lessThan", "<"},        {"equal", "="}, {"notEqual", "<>"},
                {"greaterThanOrEqual", ">="}, {"lessThanOrEqual", "<="}};
            char at[16];
            ref_str(x->pend.r1, x->pend.c1, at);
            built[0] = 0;
            if (two)
                snprintf(built, sizeof built, x->cell_op[0] == 'b' ? "AND(%s>=(%s),%s<=(%s))" : "OR(%s<(%s),%s>(%s))",
                         at, x->first_of, at, txt);
            for (int k = 0; !two && k < 6; k++)
                if (!strcmp(x->cell_op, op[k][0])) snprintf(built, sizeof built, "%s%s(%s)", at, op[k][1], txt);
            x->pend.type = RULE_FORMULA;
            txt = built;
        }
        if (x->pend.type == RULE_FORMULA) {
            int kept = txt[0] ? rule_formula_keep(txt) : 0;
            if (kept && x->sh->nrule < MAXRULES) {
                x->pend.val = kept;
                x->sh->rules[x->sh->nrule++] = x->pend;
            }
        } else if (end != txt && !*end && x->sh->nrule < MAXRULES) {
            x->pend.val = v;
            x->sh->rules[x->sh->nrule++] = x->pend;
        }
        x->rule = -1;
    } else if (!strcmp(l, "f"))
        x->in_f = 0;
    else if (!strcmp(l, "t"))
        x->in_t = 0;
    else if (x->in_is && !x->in_rph && (!strcmp(l, "r") || !strcmp(l, "rPr")))
        runs_end(&x->runs, l);
    else if (!strcmp(l, "is"))
        x->in_is = 0;
    else if (!strcmp(l, "rPh"))
        x->in_rph = 0;
    else if (!strcmp(l, "c")) {
        x->in_c = 0;
        if (x->r < 0 || x->r >= MAXR || x->c < 0 || x->c >= MAXC) {
            if (x->v.n > 0 || x->f.n > 0 || x->t.n > 0) book_dropped++;
            return;
        }
        sheet_clear_cell(x->sh, x->r, x->c); /* a damaged file can list a cell twice */
        Cell *c = sheet_cell(x->sh, x->r, x->c, 1);
        if (!c) return;
        c->style = x->style;
        const char *vt = x->v.b ? (const char *)x->v.b : "";
        const char *ft = x->f.b ? (const char *)x->f.b : "";
        if (x->f.n > 0 || x->ftype[0]) {
            char *out = NULL;
            if (!strcmp(x->ftype, "shared") && x->si >= 0 && x->si < 256) {
                if (x->f.n > 0) {
                    x->shared[x->si].r = x->r;
                    x->shared[x->si].c = x->c;
                    free(x->shared[x->si].f);
                    x->shared[x->si].f = strdup(ft);
                    if (x->si >= x->nshared) x->nshared = x->si + 1;
                    out = strdup(ft);
                } else if (x->shared[x->si].f)
                    out = shift_formula(x->shared[x->si].f, x->r - x->shared[x->si].r, x->c - x->shared[x->si].c);
            } else
                out = strdup(ft);
            if (out) plain_names(out);
            if (out && out[0]) {
                c->text = out;
                c->isf = 1;
                c->arows = x->arows, c->acols = x->acols;
                if (x->arows) x->arrays = 1;
                x->arows = x->acols = 0;
                return;
            }
            free(out);
        }
        if (!strcmp(x->type, "s")) {
            int i = atoi(vt);
            if (i >= 0 && i < x->ss->n && x->ss->s[i]) {
                c->type = V_STR;
                c->text = strdup(x->ss->s[i]);
                c->rich = x->ss->ri[i];
            }
        } else if (!strcmp(x->type, "e")) {
            c->type = V_ERR;
            c->text = strdup(vt);
        } else if (!strcmp(x->type, "str")) {
            c->type = V_STR;
            c->text = strdup(vt);
            if (c->text) decode_text(c->text);
        } else if (!strcmp(x->type, "inlineStr")) {
            c->type = V_STR;
            c->text = strdup(x->t.b ? (char *)x->t.b : "");
            if (c->text) decode_text(c->text);
            c->rich = runs_keep(&x->runs, c->text);
        } else if (!strcmp(x->type, "d") && iso_serial(vt, &c->num)) {
            c->type = V_NUM;
            CStyle st = style_get(c->style);
            if (st.numfmt == NF_GENERAL) {
                st.numfmt = c->num < 1 ? NF_TIME : NF_DATE;
                c->style = style_intern(st);
            }
        } else if (!strcmp(x->type, "b")) {
            c->type = V_BOOL;
            c->num = atoi(vt) ? 1 : 0;
        } else if (x->v.n > 0) {
            c->type = V_NUM;
            c->num = atof(vt);
        }
    }
}
static void sx_chars(void *ud, const char *t, int n)
{
    SX *x = ud;
    if (x->in_formula || x->in_list || x->in_band || x->spark_text)
        buf_put(&x->cf, t, n);
    else if (x->in_v)
        buf_put(&x->v, t, n);
    else if (x->in_f)
        buf_put(&x->f, t, n);
    else if (x->in_t && x->runs.in_r && x->in_is)
        buf_put(&x->t, t, n), buf_put(&x->runs.run, t, n);
    else if (x->in_t)
        buf_put(&x->t, t, n);
}

/* ================================================================ charts */
typedef struct {
    int values;
    int type;
    char refs[12][96];
    int nrefs;
    int in_f;
    Buf f;
    int ser_open;
    int in_title, in_t, seen_plot; /* the chart's own title, ahead of the axes' */
    char title[64];
} CX;
static void cx_start(void *ud, const char *el, const char **a)
{
    CX *c = ud;
    const char *l = local(el);
    if (!strcmp(l, "plotArea")) c->seen_plot = 1;
    if (!strcmp(l, "title") && !c->seen_plot) c->in_title = 1;
    if (c->in_title && !strcmp(l, "t")) c->in_t = 1;
    if (!strcmp(l, "barChart"))
        c->type = 0;
    else if (!strcmp(l, "lineChart"))
        c->type = 1;
    else if (!strcmp(l, "pieChart"))
        c->type = 2;
    else if (!strcmp(l, "areaChart"))
        c->type = 4;
    else if (!strcmp(l, "doughnutChart"))
        c->type = 5;
    else if (!strcmp(l, "scatterChart"))
        c->type = 6;
    else if (!strcmp(l, "showVal")) {
        const char *v = attr(a, "val");
        if (!v || !strcmp(v, "1") || !strcmp(v, "true")) c->values = 1;
    } else if (!strcmp(l, "barDir")) {
        for (int i = 0; a[i]; i += 2)
            if (!strcmp(a[i], "val") && !strcmp(a[i + 1], "bar")) c->type = 3;
    } else if (!strcmp(l, "f")) {
        c->in_f = 1;
        buf_clear(&c->f);
    }
}
static void cx_end(void *ud, const char *el)
{
    CX *c = ud;
    if (!strcmp(local(el), "title")) c->in_title = 0;
    if (!strcmp(local(el), "t")) c->in_t = 0;
    if (!strcmp(local(el), "f") && c->in_f) {
        c->in_f = 0;
        if (c->nrefs < 12) snprintf(c->refs[c->nrefs++], 96, "%s", c->f.b ? (char *)c->f.b : "");
    }
}
static void cx_chars(void *ud, const char *t, int n)
{
    CX *c = ud;
    int have = (int)strlen(c->title);
    if (c->in_t && have + n < (int)sizeof c->title) memcpy(c->title + have, t, n), c->title[have + n] = 0;
    if (c->in_f) buf_put(&c->f, t, n);
}

/* "'Sheet 1'!$A$2:$A$5" -> sheet index, r1,c1,r2,c2 */
static int parse_range_ref(const char *s, int *sheet, int *r1, int *c1, int *r2, int *c2)
{
    char name[40];
    const char *bang = strrchr(s, '!');
    if (!bang) return -1;
    int n = (int)(bang - s);
    const char *st = s;
    if (*st == '\'') {
        st++;
        n -= 2;
    }
    if (n <= 0) return -1;
    if (n > 39) n = 39;
    memcpy(name, st, n);
    name[n] = 0;
    *sheet = -1;
    for (int i = 0; i < B.n; i++)
        if (!strcasecmp(B.s[i]->name, name)) *sheet = i;
    if (*sheet < 0) return -1;
    char a[24], b[24];
    const char *rng = bang + 1;
    const char *colon = strchr(rng, ':');
    snprintf(a, sizeof a, "%.*s", colon ? (int)(colon - rng) : 20, rng);
    snprintf(b, sizeof b, "%s", colon ? colon + 1 : a);
    if (ref_parse(a, r1, c1) || ref_parse(b, r2, c2)) return -1;
    return 0;
}

typedef struct {
    int fc, fr, tc, tr;
    int fco, fro, tco, tro; /* how far into those cells, in EMU */
    char rid[16];
    int in_from, in_to, in_col, in_row, pic;
    int crop[4];
    char alt[200];
    Buf t;
} DX;
typedef struct {
    DX d[8];
    int n;
    int cur;
    int in;
} DrawX;
static void dr_start(void *ud, const char *el, const char **a)
{
    DrawX *x = ud;
    const char *l = local(el);
    if (!strcmp(l, "twoCellAnchor")) {
        if (x->n < 8) {
            x->cur = x->n++;
            memset(&x->d[x->cur], 0, sizeof(DX));
            x->d[x->cur].tc = 8;
            x->d[x->cur].tr = 15;
        } else {
            x->cur = -1;
            x->in = 0;
        }
    } else if (x->n == 0 || x->cur < 0)
        return;
    else if (!strcmp(l, "from"))
        x->in = 1;
    else if (!strcmp(l, "to"))
        x->in = 2;
    else if (!strcmp(l, "col") || !strcmp(l, "colOff") || !strcmp(l, "rowOff"))
        x->d[x->cur].in_col = 1;
    else if (!strcmp(l, "row"))
        x->d[x->cur].in_row = 1;
    else if (!strcmp(l, "cNvPr"))
        text_copy(x->d[x->cur].alt, sizeof x->d[x->cur].alt, attr(a, "descr"));
    else if (!strcmp(l, "srcRect")) {
        static const char *const side[4] = {"l", "t", "r", "b"};
        for (int i = 0; i < 4; i++) {
            const char *v = attr(a, side[i]);
            x->d[x->cur].crop[i] = v ? atoi(v) : 0;
        }
    } else if (!strcmp(l, "blip")) { /* a picture */
        const char *v = attr(a, "r:embed");
        if (v) snprintf(x->d[x->cur].rid, 16, "%s", v), x->d[x->cur].pic = 1;
    } else if (!strcmp(l, "chart")) {
        const char *v = attr(a, "r:id");
        if (v) snprintf(x->d[x->cur].rid, 16, "%s", v);
    }
}
static void dr_end(void *ud, const char *el)
{
    DrawX *x = ud;
    const char *l = local(el);
    if (x->n == 0 || x->cur < 0) return;
    DX *d = &x->d[x->cur];
    if (!strcmp(l, "colOff") || !strcmp(l, "rowOff")) {
        int v = d->t.b && d->t.n ? atoi((char *)d->t.b) : 0;
        if (l[0] == 'c')
            *(x->in == 1 ? &d->fco : &d->tco) = v;
        else
            *(x->in == 1 ? &d->fro : &d->tro) = v;
        d->in_col = 0;
        d->t.n = 0;
    } else if (!strcmp(l, "col") || !strcmp(l, "row")) {
        int v = d->t.b && d->t.n ? atoi((char *)d->t.b) : 0; /* an empty element must not reuse the last text */
        if (!strcmp(l, "col")) {
            if (x->in == 1)
                d->fc = v;
            else
                d->tc = v;
            d->in_col = 0;
        } else {
            if (x->in == 1)
                d->fr = v;
            else
                d->tr = v;
            d->in_row = 0;
        }
        d->t.n = 0;
    } else if (!strcmp(l, "from") || !strcmp(l, "to"))
        x->in = 0;
}
static void dr_chars(void *ud, const char *t, int n)
{
    DrawX *x = ud;
    if (x->n && x->cur >= 0 && (x->d[x->cur].in_col || x->d[x->cur].in_row)) buf_put(&x->d[x->cur].t, t, n);
}

static float col_x(Sheet *sh, int c)
{
    float x = 0;
    for (int i = 0; i < c && i < MAXC; i++)
        x += sh->colw[i];
    return x;
}
static float row_y(Sheet *sh, int r)
{
    float y = 0;
    for (int i = 0; i < r && i < MAXR; i++)
        y += sh->rowh[i];
    return y;
}

static void load_charts(const u8 *z, long zn, Sheet *sh, int sheet_idx, const char *sheet_path, const char *drawing_rid)
{
    /* sheet rels -> drawing */
    char relp[160];
    const char *sl = strrchr(sheet_path, '/');
    if (!sl) return;
    snprintf(relp, sizeof relp, "%.*s/_rels/%s.rels", (int)(sl - sheet_path), sheet_path, sl + 1);
    long n;
    u8 *x = zip_extract(z, zn, relp, &n);
    if (!x) return;
    Rels rl;
    memset(&rl, 0, sizeof rl);
    parse_xml(x, n, rel_start, noop_end, NULL, &rl);
    free(x);
    const char *dt = rel_find(&rl, drawing_rid);
    if (!dt) return;
    char dpath[160];
    resolve("xl/worksheets/", dt, dpath, sizeof dpath);
    u8 *dx = zip_extract(z, zn, dpath, &n);
    if (!dx) return;
    DrawX *dw = calloc(1, sizeof *dw);
    if (!dw) {
        free(dx);
        return;
    }
    parse_xml(dx, n, dr_start, dr_end, dr_chars, dw);
    free(dx);
    /* drawing rels */
    const char *dsl = strrchr(dpath, '/');
    if (!dsl) {
        for (int i = 0; i < dw->n; i++)
            free(dw->d[i].t.b);
        free(dw);
        return;
    }
    snprintf(relp, sizeof relp, "%.*s/_rels/%s.rels", (int)(dsl - dpath), dpath, dsl + 1);
    Rels dr;
    memset(&dr, 0, sizeof dr);
    u8 *rx = zip_extract(z, zn, relp, &n);
    if (rx) {
        parse_xml(rx, n, rel_start, noop_end, NULL, &dr);
        free(rx);
    }
    for (int i = 0; i < dw->n && sh->nchart < MAXCHARTS; i++) {
        const char *ct = rel_find(&dr, dw->d[i].rid);
        if (!ct) continue;
        char cpath[160];
        resolve("xl/drawings/", ct, cpath, sizeof cpath);
        u8 *cx = zip_extract(z, zn, cpath, &n);
        if (!cx) continue;
        if (dw->d[i].pic) {
            /* only the two kinds that can be drawn */
            int png = n > 8 && cx[0] == 0x89 && cx[1] == 'P', jpg = n > 8 && cx[0] == 0xFF && cx[1] == 0xD8;
            if (!png && !jpg) {
                free(cx);
                continue;
            }
            int at = book_pic_add(cx, n);
            if (at < 0) continue;
            Chart *ch = &sh->charts[sh->nchart++];
            memset(ch, 0, sizeof *ch);
            ch->type = CHART_PICTURE;
            ch->sheet = -1;
            memcpy(ch->crop, dw->d[i].crop, sizeof ch->crop);
            memcpy(ch->alt, dw->d[i].alt, sizeof ch->alt);
            ch->r1 = at;
            float left = col_x(sh, dw->d[i].fc) + dw->d[i].fco / 9525.0f,
                  top = row_y(sh, dw->d[i].fr) + dw->d[i].fro / 9525.0f;
            ch->x = (int)(left + 0.5f);
            ch->y = (int)(top + 0.5f);
            ch->w = (int)(col_x(sh, dw->d[i].tc) + dw->d[i].tco / 9525.0f - left + 0.5f);
            ch->h = (int)(row_y(sh, dw->d[i].tr) + dw->d[i].tro / 9525.0f - top + 0.5f);
            if (ch->w < 8) ch->w = 160;
            if (ch->h < 8) ch->h = 120;
            continue;
        }
        CX c;
        memset(&c, 0, sizeof c);
        parse_xml(cx, n, cx_start, cx_end, cx_chars, &c);
        free(cx);
        free(c.f.b);
        /* series: refs come as [tx?, cat, val] per series; find first and last value range */
        int sheet = 0, r1 = 0, c1 = 0, r2 = 0, c2 = 0, found = 0;
        int fr1 = 0, fc1 = 0, fr2 = 0, fc2 = 0, fs = 0;
        for (int k = 0; k < c.nrefs; k++) {
            int s_, a1, b1, a2, b2;
            if (parse_range_ref(c.refs[k], &s_, &a1, &b1, &a2, &b2)) continue;
            if (!found) {
                sheet = s_;
                fr1 = a1;
                fc1 = b1;
                fr2 = a2;
                fc2 = b2;
                fs = s_;
                found = 1;
                r1 = a1;
                c1 = b1;
                r2 = a2;
                c2 = b2;
            } else {
                if (a1 < r1) r1 = a1;
                if (b1 < c1) c1 = b1;
                if (a2 > r2) r2 = a2;
                if (b2 > c2) c2 = b2;
            }
        }
        (void)fr1;
        (void)fc1;
        (void)fr2;
        (void)fc2;
        (void)fs;
        if (!found) continue;
        Chart *ch = &sh->charts[sh->nchart++];
        memset(ch, 0, sizeof *ch);
        ch->type = c.type;
        ch->values = c.values;
        ch->sheet = sheet;
        ch->r1 = r1;
        ch->c1 = c1;
        ch->r2 = r2;
        ch->c2 = c2;
        ch->x = (int)col_x(sh, dw->d[i].fc);
        ch->y = (int)row_y(sh, dw->d[i].fr);
        ch->w = (int)(col_x(sh, dw->d[i].tc) - ch->x);
        ch->h = (int)(row_y(sh, dw->d[i].tr) - ch->y);
        if (ch->w < 120) ch->w = 240;
        if (ch->h < 80) ch->h = 160;
        snprintf(ch->title, sizeof ch->title, "%s", c.title);
        (void)sheet_idx;
    }
    for (int i = 0; i < dw->n; i++)
        free(dw->d[i].t.b);
    free(dw);
}

/* ================================================================ load */
/* copies an attribute's value from the element at tag (which ends at end), with its entities undone */
static int tag_value(const char *tag, const char *end, const char *name, char *out, int cap)
{
    static const struct {
        const char *code;
        char c;
    } ent[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
    const char *t = strstr(tag, name);
    int n = 0;
    out[0] = 0;
    if (!t || t >= end) return 0;
    for (t += strlen(name); t < end && *t != '"' && n < cap - 1;) {
        int k = 0;
        while (k < 5 && strncmp(t, ent[k].code, strlen(ent[k].code)))
            k++;
        out[n++] = k < 5 ? ent[k].c : *t;
        t += k < 5 ? strlen(ent[k].code) : 1;
    }
    out[n] = 0;
    return n;
}

/* the cells that are links, from the sheet's own list and the addresses in its relationships */
static void load_links(const u8 *z, long zn, Sheet *sh, const char *sheet_path)
{
    char relp[192];
    const char *sl = strrchr(sheet_path, '/');
    if (!sl) return;
    snprintf(relp, sizeof relp, "%.*s/_rels/%s.rels", (int)(sl - sheet_path), sheet_path, sl + 1);
    long n, rn = 0;
    u8 *sd = zip_extract(z, zn, sheet_path, &n);
    if (!sd) return;
    u8 *rx = zip_extract(z, zn, relp, &rn);
    for (const char *c = (const char *)sd; (c = strstr(c, "<hyperlink ")) && sh->nlinks < MAXLINKS; c++) {
        const char *end = strchr(c, '>');
        if (!end) break;
        char ref[24], rid[64], key[80];
        int r, col;
        if (!tag_value(c, end, " ref=\"", ref, sizeof ref)) continue;
        char *colon = strchr(ref, ':');
        if (colon) *colon = 0; /* a link over several cells stays on the first */
        if (ref_parse(ref, &r, &col) != 0 || r < 0 || col < 0 || r >= MAXR || col >= MAXC) continue;
        Link *q = &sh->links[sh->nlinks];
        q->url[0] = 0;
        if (rx && tag_value(c, end, " r:id=\"", rid, sizeof rid)) {
            snprintf(key, sizeof key, "Id=\"%s\"", rid);
            const char *at = strstr((const char *)rx, key);
            if (at) {
                const char *open = at;
                while (open > (const char *)rx && *open != '<')
                    open--;
                const char *close = strchr(at, '>');
                if (close) tag_value(open, close, "Target=\"", q->url, sizeof q->url);
            }
        } else if (tag_value(c, end, " location=\"", q->url + 1, sizeof q->url - 1))
            q->url[0] = '#';
        if (!q->url[0]) continue;
        q->r = r, q->c = col;
        sh->nlinks++;
    }
    free(rx);
    free(sd);
}

static void load_notes(const u8 *z, long zn, Sheet *sh, const char *sheet_path)
{
    char relp[192];
    const char *sl = strrchr(sheet_path, '/');
    if (!sl) return;
    snprintf(relp, sizeof relp, "%.*s/_rels/%s.rels", (int)(sl - sheet_path), sheet_path, sl + 1);
    long n;
    u8 *x = zip_extract(z, zn, relp, &n);
    if (!x) return;
    Rels *rl = calloc(1, sizeof *rl);
    if (!rl) {
        free(x);
        return;
    }
    parse_xml(x, n, rel_start, noop_end, NULL, rl);
    free(x);
    const char *target = NULL;
    for (int i = 0; i < rl->n; i++) {
        size_t L = strlen(rl->r[i].type);
        if (L >= 9 && !strcmp(rl->r[i].type + L - 9, "/comments")) target = rl->r[i].target;
    }
    char path[160];
    if (target) resolve("xl/worksheets/", target, path, sizeof path);
    u8 *cm = target ? zip_extract(z, zn, path, &n) : NULL;
    free(rl);
    if (!cm) return;
    for (const char *c = (const char *)cm; (c = strstr(c, "<comment ref=\"")) && sh->nnotes < MAXNOTES;) {
        c += 14;
        char ref[16];
        int k = 0, r, col, len = 0;
        while (*c && *c != '"' && k < 15)
            ref[k++] = *c++;
        ref[k] = 0;
        const char *stop = strstr(c, "</comment>");
        if (!stop || ref_parse(ref, &r, &col) != 0 || r < 0 || col < 0 || r >= MAXR || col >= MAXC) continue;
        Note *q = &sh->notes[sh->nnotes];
        for (const char *t = c; t < stop && len < (int)sizeof q->text - 1;) {
            if (!strncmp(t, "<t>", 3) || !strncmp(t, "<t ", 3)) {
                t = strchr(t, '>') + 1;
                while (t < stop && *t != '<' && len < (int)sizeof q->text - 1) {
                    if (!strncmp(t, "&amp;", 5))
                        q->text[len++] = '&', t += 5;
                    else if (!strncmp(t, "&lt;", 4))
                        q->text[len++] = '<', t += 4;
                    else if (!strncmp(t, "&gt;", 4))
                        q->text[len++] = '>', t += 4;
                    else if (!strncmp(t, "&quot;", 6))
                        q->text[len++] = '"', t += 6;
                    else if (!strncmp(t, "&apos;", 6))
                        q->text[len++] = '\'', t += 6;
                    else
                        q->text[len++] = *t++;
                }
            } else
                t++;
        }
        q->text[len] = 0;
        q->r = r;
        q->c = col;
        sh->nnotes++;
    }
    free(cm);
}

/* A split says where its bars are as distances, which take in the headings. Rows are 15 twips to each of our
 * units, as are columns. The starting cell means nothing without a split */
#define HEAD_TALL 300
#define HEAD_WIDE 520
static void split_panes(SX *x)
{
    Sheet *sh = x->sh;
    if (sh->frozen_r || sh->frozen_c || (x->split_x <= 0 && x->split_y <= 0)) {
        sh->lead_r = sh->lead_c = 0;
        return;
    }
    long to = x->split_y - HEAD_TALL, at = 0;
    int n = 0;
    while (x->split_y > 0 && n < 40 && sh->lead_r + n < MAXR && at + (long)(sh->rowh[sh->lead_r + n] * 15) / 2 < to)
        at += (long)(sh->rowh[sh->lead_r + n++] * 15);
    sh->frozen_r = (u8)n;
    to = x->split_x - HEAD_WIDE, at = 0, n = 0;
    while (x->split_x > 0 && n < 20 && sh->lead_c + n < MAXC && at + (long)(sh->colw[sh->lead_c + n] * 15) / 2 < to)
        at += (long)(sh->colw[sh->lead_c + n++] * 15);
    sh->frozen_c = (u8)n;
    sh->split = sh->frozen_r || sh->frozen_c;
    if (!sh->frozen_r) sh->lead_r = 0;
    if (!sh->frozen_c) sh->lead_c = 0;
}

int xlsx_load(const char *path)
{
    long zn;
    u8 *z = zip_file_read(path, &zn);
    if (!z) return 0;
    long n;
    u8 *wb = zip_extract(z, zn, "xl/workbook.xml", &n);
    if (!wb) {
        free(z);
        return 0;
    }
    WbInfo *info = calloc(1, sizeof *info);
    if (!info) {
        free(wb);
        free(z);
        return 0;
    }
    parse_xml(wb, n, wb_start, wb_end, wb_chars, info);
    free(wb);
    Rels *rels = calloc(1, sizeof *rels);
    if (!rels) {
        free(info);
        free(z);
        return 0;
    }
    u8 *rx = zip_extract(z, zn, "xl/_rels/workbook.xml.rels", &n);
    if (rx) {
        parse_xml(rx, n, rel_start, noop_end, NULL, rels);
        free(rx);
    }

    rich_clear();
    SS ss;
    memset(&ss, 0, sizeof ss);
    u8 *sx = zip_extract(z, zn, "xl/sharedStrings.xml", &n);
    if (sx) {
        parse_xml(sx, n, ss_start, ss_end, ss_chars, &ss);
        free(sx);
    }
    free(ss.cur.b);
    free(ss.runs.xml.b);
    free(ss.runs.run.b);

    Styles *st = calloc(1, sizeof *st);
    u16 *xf2style = calloc(MAXXF, sizeof(u16));
    int nxf = 0;
    if (!st || !xf2style) {
        for (int i = 0; i < ss.n; i++)
            free(ss.s[i]);
        free(ss.s);
        free(ss.ri);
        free(ss.ri);
        styles_free(st);
        free(xf2style);
        free(info);
        free(rels);
        free(z);
        return 0;
    }
    u8 *tx = zip_extract(z, zn, "xl/styles.xml", &n);
    if (tx) {
        memset(file_dxf, 0, sizeof file_dxf);
        long tn = 0; /* not n: that is the length of the styles */
        u8 *th = (u8 *)zip_extract(z, zn, "xl/theme/theme1.xml", &tn);
        theme_read((const char *)th);
        free(th);
        parse_xml(tx, n, st_start, st_end, NULL, st);
        free(tx);
        for (int i = 0; i < st->nxf && i < MAXXF; i++) {
            XXf *x = &st->xf[i];
            CStyle cs;
            memset(&cs, 0, sizeof cs);
            if (x->font >= 0 && x->font < st->nfonts) {
                cs.flags = st->fonts[x->font].flags;
                cs.color = st->fonts[x->font].color;
                cs.size = st->fonts[x->font].size;
            }
            if (x->fill >= 0 && x->fill < st->nfills && st->fills[x->fill].has) {
                cs.hasfill = 1;
                cs.fill = st->fills[x->fill].rgb;
            }
            if (x->border >= 0 && x->border < st->nborders && st->borders[x->border])
                cs.border = st->borders[x->border];
            if (x->wrap) cs.flags |= S_WRAP;
            if (x->shrink) cs.flags |= S_SHRINK;
            if (x->open) cs.flags |= S_OPEN;
            cs.align = x->align;
            cs.valign = x->valign;
            cs.indent = x->indent;
            cs.turn = x->turn;
            cs.numfmt = map_numfmt(st, x->numfmt);
            for (int i = 0; i < st->nnf; i++) { /* a format of the file's own is kept as written */
                const char *c = st->nfm[i].code;
                if (st->nfm[i].id != x->numfmt || x->numfmt < 50 || strlen(c) >= 63) continue;
                if (strcmp(c, "\"$\"#,##0.00") && strcmp(c, "d mmmm yyyy")) cs.code = code_add(c, cs.numfmt);
            }
            cs.src = src_keep(cs, x->font >= 0 && x->font < st->nfonts ? st->fontx[x->font] : NULL,
                              x->fill >= 0 && x->fill < st->nfills ? st->fillx[x->fill] : NULL,
                              x->border >= 0 && x->border < st->nborders ? st->borderx[x->border] : NULL, x->tail);
            xf2style[i] = style_intern(cs);
        }
        nxf = st->nxf;
    }

    book_reset();
    B.iterate = info->iterate;
    book_dropped = info->dropped;
    int ok = 0;
    for (int i = 0; i < info->n; i++) {
        const char *t = rel_find(rels, info->s[i].rid);
        if (!t) {
            book_dropped++;
            continue;
        }
        char sp[160];
        resolve("xl/", t, sp, sizeof sp);
        u8 *sd = zip_extract(z, zn, sp, &n);
        if (!sd) {
            book_dropped++;
            continue;
        }
        Sheet *sh = ok ? book_add_sheet(info->s[i].name) : B.s[0];
        if (!sh) {
            free(sd);
            break;
        }
        if (!ok) snprintf(sh->name, sizeof sh->name, "%s", info->s[i].name);
        SX *x = calloc(1, sizeof *x);
        if (!x) {
            free(sd);
            break;
        }
        sh->hidden = info->s[i].hidden;
        x->sh = sh;
        x->ss = &ss;
        x->xf2style = xf2style;
        x->nxf = nxf;
        x->arrays = 0;
        if (!parse_xml(sd, n, sx_start, sx_end, sx_chars, x)) book_dropped++; /* the rest of a damaged sheet */
        if (x->arrays) fill_arrays(sh);
        split_panes(x);
        free(sd);
        load_notes(z, zn, sh, sp);
        load_links(z, zn, sh, sp);
        if (x->drawing_rid[0]) load_charts(z, zn, sh, B.n - 1, sp, x->drawing_rid);
        for (int k = 0; k < 256; k++)
            free(x->shared[k].f);
        free(x->v.b);
        free(x->f.b);
        free(x->t.b);
        free(x->runs.xml.b);
        free(x->runs.run.b);
        free(x->cf.b);
        free(x);
        ok = 1;
    }
    for (int i = 0; i < ss.n; i++)
        free(ss.s[i]);
    free(ss.s);
    free(ss.ri);
    for (int i = 0; i < info->nnames; i++)
        load_name(info->names[i].name, info->names[i].ref);
    for (int i = 0; i < B.n; i++) {
        const char *bang = strrchr(info->area[i], '!'); /* the first of its areas, when there are several */
        char *comma = bang ? strchr(info->area[i], ',') : NULL;
        if (comma) *comma = 0, bang = strrchr(info->area[i], '!');
        if (!bang) continue;
        char cells[32];
        int n = 0, r1, c1, r2, c2;
        for (const char *p = bang + 1; *p && n < 31; p++)
            if (*p != '$') cells[n++] = *p;
        cells[n] = 0;
        char *colon = strchr(cells, ':');
        if (colon) *colon++ = 0;
        if (ref_parse(cells, &r1, &c1) || ref_parse(colon ? colon : cells, &r2, &c2)) continue;
        if (r1 < 0 || c1 < 0 || r2 < r1 || c2 < c1 || r2 >= MAXR || c2 >= MAXC) continue;
        B.s[i]->parea[0] = (Merge){r1, c1, r2, c2};
        B.s[i]->nparea = 1;
    }
    for (int i = 0; i < B.n; i++) /* rows are written $1:$2 and columns $A:$B */
        for (const char *p = info->titles[i]; (p = strstr(p, "!$")) != NULL; p += 2) {
            int a, b;
            char from[4], upto[4];
            if (sscanf(p, "!$%3[A-Z]:$%3[A-Z]", from, upto) == 2) {
                int r1, c1, r2, c2;
                char one[8], two[8];
                snprintf(one, sizeof one, "%s1", from);
                snprintf(two, sizeof two, "%s1", upto);
                if (!ref_parse(one, &r1, &c1) && !ref_parse(two, &r2, &c2) && c1 >= 0 && c2 >= c1 && c2 < MAXC) {
                    B.s[i]->tcol = c1;
                    B.s[i]->ntcols = c2 - c1 + 1;
                }
            }
            if (sscanf(p, "!$%d:$%d", &a, &b) == 2 && a >= 1 && b >= a && b <= MAXR) {
                B.s[i]->trow = a - 1;
                B.s[i]->ntrows = b - a + 1;
            }
        }
    int front = info->front; /* wanted after info has gone */
    styles_free(st);
    free(xf2style);
    free(info);
    free(rels);
    free(z);
    if (ok)
        for (int i = 0; i < B.n; i++)
            sheet_extent(B.s[i]);
    book_modified = 0;
    sheet_gen++;
    if (ok && front > 0 && front < B.n) B.active = front;
    return ok;
}

/* ================================================================ save */
static int nf_to_id(int nf)
{
    static const int m[NF_COUNT] = {0, 2, 3, 9, 164, 10, 14, 1, 4, 20, 11, 165, 12, 40};
    return m[nf];
}

static const char *sheet_xml_name(int i, char *b)
{
    sprintf(b, "xl/worksheets/sheet%d.xml", i + 1);
    return b;
}

static void put_ref_abs(Buf *b, Sheet *sh, int r, int c)
{
    char cn[8];
    col_name(c, cn);
    char nm[40];
    snprintf(nm, sizeof nm, "%s", sh->name);
    buf_s(b, "'");
    buf_esc(b, nm, strlen(nm));
    buf_f(b, "'!$%s$%d", cn, r + 1);
}

static void write_chart(Buf *b, Chart *ch)
{
    if (ch->sheet < 0 || ch->sheet >= B.n || !B.s[ch->sheet]) return;
    Sheet *sh = B.s[ch->sheet];
    buf_s(
        b,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<c:chartSpace xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><c:chart>");
    if (ch->title[0]) {
        buf_s(b, "<c:title><c:tx><c:rich><a:bodyPr/><a:p><a:r><a:t>");
        buf_esc(b, ch->title, strlen(ch->title));
        buf_s(b, "</a:t></a:r></a:p></c:rich></c:tx><c:overlay val=\"0\"/></c:title><c:autoTitleDeleted val=\"0\"/>");
    } else
        buf_s(b, "<c:autoTitleDeleted val=\"1\"/>");
    buf_s(b, "<c:plotArea><c:layout/>");
    static const char *const tags[7] = {"barChart",  "lineChart",     "pieChart",    "barChart",
                                        "areaChart", "doughnutChart", "scatterChart"};
    const char *tag = tags[ch->type >= 0 && ch->type < 7 ? ch->type : 0];
    int xy = ch->type == 6;
    int round = ch->type == 2 || ch->type == 5;
    buf_f(b, "<c:%s>", tag);
    if (ch->type == 0) buf_s(b, "<c:barDir val=\"col\"/><c:grouping val=\"clustered\"/>");
    if (ch->type == 3) buf_s(b, "<c:barDir val=\"bar\"/><c:grouping val=\"clustered\"/>");
    if (ch->type == 1 || ch->type == 4) buf_s(b, "<c:grouping val=\"standard\"/>");
    if (xy) buf_s(b, "<c:scatterStyle val=\"lineMarker\"/>");
    buf_s(b, "<c:varyColors val=\"0\"/>");
    int ncols = ch->c2 - ch->c1 + 1, first = ncols > 1 ? ch->c1 + 1 : ch->c1,
        dr1 = ncols > 1 || 1 ? ch->r1 + 1 : ch->r1;
    if (ch->r2 <= ch->r1) dr1 = ch->r1;
    int idx = 0;
    for (int c = first; c <= ch->c2; c++, idx++) {
        buf_f(b, "<c:ser><c:idx val=\"%d\"/><c:order val=\"%d\"/><c:tx><c:strRef><c:f>", idx, idx);
        put_ref_abs(b, sh, ch->r1, c);
        buf_s(b, "</c:f></c:strRef></c:tx>");
        if (xy) buf_s(b, "<c:spPr><a:ln><a:noFill/></a:ln></c:spPr>"); /* points, not joined up */
        if (ncols > 1) {
            buf_s(b, xy ? "<c:xVal><c:numRef><c:f>" : "<c:cat><c:strRef><c:f>");
            put_ref_abs(b, sh, dr1, ch->c1);
            char cn[8];
            col_name(ch->c1, cn);
            buf_f(b, ":$%s$%d</c:f>%s", cn, ch->r2 + 1, xy ? "</c:numRef></c:xVal>" : "</c:strRef></c:cat>");
        }
        buf_s(b, xy ? "<c:yVal><c:numRef><c:f>" : "<c:val><c:numRef><c:f>");
        put_ref_abs(b, sh, dr1, c);
        char cn[8];
        col_name(c, cn);
        buf_f(b, ":$%s$%d</c:f></c:numRef>%s</c:ser>", cn, ch->r2 + 1, xy ? "</c:yVal>" : "</c:val>");
        if (round) break;
    }
    if (ch->values)
        buf_s(b, "<c:dLbls><c:showLegendKey val=\"0\"/><c:showVal val=\"1\"/><c:showCatName val=\"0\"/>"
                 "<c:showSerName val=\"0\"/><c:showPercent val=\"0\"/><c:showBubbleSize val=\"0\"/></c:dLbls>");
    if (ch->type == 1) buf_s(b, "<c:marker val=\"1\"/>");
    if (ch->type == 5) buf_s(b, "<c:holeSize val=\"55\"/>");
    if (!round) buf_s(b, "<c:axId val=\"111\"/><c:axId val=\"222\"/>");
    buf_f(b, "</c:%s>", tag);
    if (xy) /* both ways are numbers */
        buf_s(
            b,
            "<c:valAx><c:axId val=\"111\"/><c:scaling><c:orientation val=\"minMax\"/></c:scaling><c:delete val=\"0\"/><c:axPos val=\"b\"/><c:crossAx val=\"222\"/></c:valAx>"
            "<c:valAx><c:axId val=\"222\"/><c:scaling><c:orientation val=\"minMax\"/></c:scaling><c:delete val=\"0\"/><c:axPos val=\"l\"/><c:majorGridlines/><c:crossAx val=\"111\"/></c:valAx>");
    else if (!round)
        buf_s(
            b,
            "<c:catAx><c:axId val=\"111\"/><c:scaling><c:orientation val=\"minMax\"/></c:scaling><c:delete val=\"0\"/><c:axPos val=\"b\"/><c:crossAx val=\"222\"/></c:catAx>"
            "<c:valAx><c:axId val=\"222\"/><c:scaling><c:orientation val=\"minMax\"/></c:scaling><c:delete val=\"0\"/><c:axPos val=\"l\"/><c:majorGridlines/><c:crossAx val=\"111\"/></c:valAx>");
    buf_s(
        b,
        "</c:plotArea><c:legend><c:legendPos val=\"r\"/></c:legend><c:plotVisOnly val=\"1\"/></c:chart></c:chartSpace>");
}

/* the names LET gives in a formula: the files mark each use of one */
static int let_names(const char *f, char names[16][32])
{
    int count = 0;
    char quote = 0;
    for (const char *p = f; *p; p++) {
        if (*p == quote)
            quote = 0;
        else if (!quote && (*p == '"' || *p == '\''))
            quote = *p;
        int lambda = !strncasecmp(p, "LAMBDA(", 7); /* LET: every other argument is a name; LAMBDA: all but the last */
        if (quote || (!lambda && strncasecmp(p, "LET(", 4)) ||
            (p > f && (isalnum((unsigned char)p[-1]) || p[-1] == '_')))
            continue;
        int depth = 0, arg = 0;
        char in = 0;
        const char *from = p + (lambda ? 7 : 4);
        for (const char *q = from; *q && depth >= 0; q++) {
            if (in) {
                if (*q == in) in = 0;
                continue;
            }
            if (*q == '"' || *q == '\'') in = *q;
            if (*q == '(' || *q == '{') depth++;
            if (*q == ')' || *q == '}') depth--;
            if (depth || (*q != ',' && *q != ';')) continue;
            if (lambda || !(arg++ & 1)) {
                while (*from == ' ')
                    from++;
                int len = (int)(q - from);
                while (len > 0 && from[len - 1] == ' ')
                    len--;
                if (len > 0 && len < 32 && count < 16) memcpy(names[count], from, len), names[count++][len] = 0;
            }
            from = q + 1;
        }
    }
    return count;
}

/* a formula as the file wants it: the mark goes back on the newer functions */
static void write_formula(Buf *b, const char *f)
{
    static const char *const newer[] = {"IFS",
                                        "SWITCH",
                                        "MAXIFS",
                                        "MINIFS",
                                        "CONCAT",
                                        "TEXTJOIN",
                                        "XLOOKUP",
                                        "XOR",
                                        "IFNA",
                                        "DAYS",
                                        "ISOWEEKNUM",
                                        "UNICHAR",
                                        "UNICODE",
                                        "ARABIC",
                                        "BASE",
                                        "DECIMAL",
                                        "ISFORMULA",
                                        "FORMULATEXT",
                                        "TEXTBEFORE",
                                        "TEXTAFTER",
                                        "STDEV.S",
                                        "STDEV.P",
                                        "VAR.S",
                                        "VAR.P",
                                        "PERCENTILE.INC",
                                        "QUARTILE.INC",
                                        "RANK.EQ",
                                        "MODE.SNGL",
                                        "COVARIANCE.P",
                                        "CEILING.MATH",
                                        "FLOOR.MATH",
                                        "FORECAST.LINEAR",
                                        "NORM.DIST",
                                        "NORM.S.DIST",
                                        "NORM.INV",
                                        "NORM.S.INV",
                                        "BINOM.DIST",
                                        "POISSON.DIST",
                                        "GAMMA",
                                        "BITAND",
                                        "BITOR",
                                        "BITXOR",
                                        "BITLSHIFT",
                                        "BITRSHIFT",
                                        "NETWORKDAYS.INTL",
                                        "WORKDAY.INTL",
                                        "AGGREGATE",
                                        "FILTER",
                                        "SORT",
                                        "UNIQUE",
                                        "SEQUENCE",
                                        "XMATCH",
                                        "MUNIT",
                                        "PERCENTILE.EXC",
                                        "QUARTILE.EXC",
                                        "RANK.AVG",
                                        "PERCENTRANK.INC",
                                        "PERCENTRANK.EXC",
                                        "BINOM.DIST.RANGE",
                                        "BINOM.INV",
                                        "CHISQ.DIST",
                                        "CHISQ.DIST.RT",
                                        "CHISQ.INV",
                                        "CHISQ.INV.RT",
                                        "CHISQ.TEST",
                                        "F.DIST",
                                        "F.DIST.RT",
                                        "F.INV",
                                        "F.INV.RT",
                                        "F.TEST",
                                        "T.DIST",
                                        "T.DIST.RT",
                                        "T.DIST.2T",
                                        "T.INV",
                                        "T.INV.2T",
                                        "T.TEST",
                                        "Z.TEST",
                                        "GAMMA.DIST",
                                        "GAMMA.INV",
                                        "GAMMALN.PRECISE",
                                        "BETA.DIST",
                                        "BETA.INV",
                                        "LOGNORM.DIST",
                                        "LOGNORM.INV",
                                        "EXPON.DIST",
                                        "WEIBULL.DIST",
                                        "NEGBINOM.DIST",
                                        "HYPGEOM.DIST",
                                        "CONFIDENCE.NORM",
                                        "CONFIDENCE.T",
                                        "COVARIANCE.S",
                                        "CEILING.PRECISE",
                                        "FLOOR.PRECISE",
                                        "ERF.PRECISE",
                                        "ERFC.PRECISE",
                                        "SEC",
                                        "CSC",
                                        "COT",
                                        "ACOT",
                                        "ACOTH",
                                        "SECH",
                                        "CSCH",
                                        "COTH",
                                        "COMBINA",
                                        "PERMUTATIONA",
                                        "SKEW.P",
                                        "PHI",
                                        "GAUSS",
                                        "RRI",
                                        "PDURATION",
                                        "SHEET",
                                        "SHEETS",
                                        "ENCODEURL",
                                        "NUMBERVALUE",
                                        "TAKE",
                                        "DROP",
                                        "CHOOSECOLS",
                                        "CHOOSEROWS",
                                        "HSTACK",
                                        "VSTACK",
                                        "TOCOL",
                                        "TOROW",
                                        "TEXTSPLIT",
                                        "SORTBY",
                                        "EXPAND",
                                        "WRAPROWS",
                                        "WRAPCOLS",
                                        "ARRAYTOTEXT",
                                        "VALUETOTEXT",
                                        "ERF.PRECISE",
                                        "ERFC.PRECISE",
                                        "GAMMALN.PRECISE",
                                        "MODE.MULT",
                                        "LET",
                                        "LAMBDA",
                                        "MAP",
                                        "REDUCE",
                                        "SCAN",
                                        "BYROW",
                                        "BYCOL",
                                        "MAKEARRAY",
                                        "GROUPBY",
                                        "REGEXTEST",
                                        "REGEXEXTRACT",
                                        "REGEXREPLACE",
                                        "PIVOTBY",
                                        "PERCENTOF"};
    char quote = 0;
    static char names[16][32];
    int nnames = let_names(f, names);
    const char *done = f;
    for (const char *p = f; *p; p++) {
        if (*p == quote)
            quote = 0;
        else if (!quote && (*p == '"' || *p == '\''))
            quote = *p;
        if (quote || !isalpha((unsigned char)*p) ||
            (p > f && (isalnum((unsigned char)p[-1]) || p[-1] == '.' || p[-1] == '_')))
            continue;
        int len = 1;
        while (isalnum((unsigned char)p[len]) || p[len] == '.')
            len++;
        for (int i = 0; p[len] != '(' && i < nnames; i++)
            if ((int)strlen(names[i]) == len && !strncasecmp(p, names[i], len)) {
                buf_esc(b, done, p - done);
                buf_s(b, "_xlpm.");
                done = p;
                break;
            }
        if (p[len] != '(') continue;
        for (int i = 0; i < (int)(sizeof newer / sizeof newer[0]); i++)
            if ((int)strlen(newer[i]) == len && !strncasecmp(p, newer[i], len)) {
                buf_esc(b, done, p - done);
                buf_s(b, "_xlfn.");
                if (!strcasecmp(newer[i], "FILTER") || !strcasecmp(newer[i], "SORT")) buf_s(b, "_xlws.");
                done = p;
                break;
            }
    }
    buf_esc(b, done, strlen(done));
}

static void anchor_cell(Sheet *sh, float px, int is_x, int *cell, int *off)
{
    float acc = 0;
    int n = is_x ? MAXC : MAXR;
    for (int i = 0; i < n; i++) {
        float w = is_x ? sh->colw[i] : sh->rowh[i];
        if (acc + w > px) {
            *cell = i;
            *off = (int)((px - acc) * 9525);
            return;
        }
        acc += w;
    }
    *cell = n - 1;
    *off = 0;
}

int xlsx_save(const char *path)
{
    ZipW zw;
    memset(&zw, 0, sizeof zw);
    Buf ct = {0}, wbx = {0}, wbr = {0}, stx = {0};
    char nm[96];
    int nchartfiles = 0, ndrawings = 0;
    int chart_of_sheet[MAXSHEETS][MAXCHARTS], npicfiles = 0;
    int drawing_of_sheet[MAXSHEETS];
    memset(drawing_of_sheet, 0, sizeof drawing_of_sheet);

    /* styles */
    int nst = style_count();
    int any_border = 0;
    for (int i = 0; i < nst; i++)
        if (style_get(i).border) any_border = 1;
    buf_s(
        &stx,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">");
    /* only the formats this workbook's cells use: the list is kept for the whole run, and another file's formats,
     * words and all, do not belong in this one */
    u8 used[MAXCODES + 1] = {0};
    int nused = 0;
    for (int k = 0; k < B.n; k++)
        for (int r = 0; r <= B.s[k]->maxr; r++)
            for (int c = 0; c <= B.s[k]->maxc; c++) {
                const Cell *x = sheet_cell(B.s[k], r, c, 0);
                int code = x ? style_get(x->style).code : 0;
                if (code && !used[code]) used[code] = 1, nused++;
            }
    buf_f(&stx, "<numFmts count=\"%d\">", 2 + nused);
    buf_s(&stx, "<numFmt numFmtId=\"164\" formatCode=\"&quot;$&quot;#,##0.00\"/>"
                "<numFmt numFmtId=\"165\" formatCode=\"d mmmm yyyy\"/>");
    for (int i = 1; i <= code_count(); i++) {
        if (!used[i]) continue;
        const char *c = code_text(i);
        buf_f(&stx, "<numFmt numFmtId=\"%d\" formatCode=\"", 199 + i);
        buf_esc(&stx, c, strlen(c));
        buf_s(&stx, "\"/>");
    }
    buf_s(&stx, "</numFmts>");
    buf_f(&stx, "<fonts count=\"%d\">", nst);
    for (int i = 0; i < nst; i++) {
        CStyle s = style_get(i);
        if (src_part(s, 0)) {
            buf_s(&stx, src_part(s, 0));
            continue;
        }
        buf_s(&stx, "<font>");
        if (s.flags & S_B) buf_s(&stx, "<b/>");
        if (s.flags & S_I) buf_s(&stx, "<i/>");
        if (s.flags & S_STRIKE) buf_s(&stx, "<strike/>");
        if (s.flags & S_DBLU)
            buf_s(&stx, "<u val=\"double\"/>");
        else if (s.flags & S_U)
            buf_s(&stx, "<u/>");
        buf_f(&stx, "<sz val=\"%d\"/>", s.size ? s.size : 11);
        if (s.color)
            buf_f(&stx, "<color rgb=\"FF%06X\"/>", s.color & 0xFFFFFF);
        else
            buf_s(&stx, "<color theme=\"1\"/>");
        buf_s(&stx, "<name val=\"Calibri\"/><family val=\"2\"/></font>");
    }
    buf_f(
        &stx,
        "</fonts><fills count=\"%d\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill>",
        nst + 2);
    for (int i = 0; i < nst; i++) {
        CStyle s = style_get(i);
        if (src_part(s, 1))
            buf_s(&stx, src_part(s, 1));
        else if (s.hasfill)
            buf_f(
                &stx,
                "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FF%06X\"/><bgColor indexed=\"64\"/></patternFill></fill>",
                s.fill & 0xFFFFFF);
        else
            buf_s(&stx, "<fill><patternFill patternType=\"none\"/></fill>");
    }
    buf_s(&stx, "</fills>");
    int own_lines = 0; /* borders given back as written go after the made ones */
    for (int i = 0; i < nst; i++)
        own_lines += src_part(style_get(i), 2) != NULL;
    buf_f(&stx, "<borders count=\"%d\">", (any_border ? 32 : 1) + own_lines);
    for (int m = 0; m < (any_border ? 32 : 1); m++) {
        static const char *const side[4] = {"left", "right", "top", "bottom"};
        static const int bit[4] = {BD_L, BD_R, BD_T, BD_B};
        buf_s(&stx, "<border>");
        for (int k = 0; k < 4; k++)
            if (m & bit[k])
                buf_f(&stx, "<%s style=\"%s\"><color auto=\"1\"/></%s>", side[k],
                      bit[k] == BD_B && m & BD_DBL ? "double" : "thin", side[k]);
            else
                buf_f(&stx, "<%s/>", side[k]);
        buf_s(&stx, "<diagonal/></border>");
    }
    for (int i = 0; i < nst; i++)
        if (src_part(style_get(i), 2)) buf_s(&stx, src_part(style_get(i), 2));
    buf_s(
        &stx,
        "</borders><cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>");
    buf_f(&stx, "<cellXfs count=\"%d\">", nst);
    int own_at = any_border ? 32 : 1;
    for (int i = 0; i < nst; i++) {
        CStyle s = style_get(i);
        static const char *al[6] = {"", "left", "center", "right", "centerContinuous", "justify"};
        buf_f(
            &stx,
            "<xf numFmtId=\"%d\" fontId=\"%d\" fillId=\"%d\" borderId=\"%d\" xfId=\"0\" applyNumberFormat=\"1\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" applyAlignment=\"1\">",
            s.code && used[s.code] ? 199 + s.code : nf_to_id(s.numfmt), i, s.hasfill || src_part(s, 1) ? i + 2 : 0,
            src_part(s, 2) ? own_at++
            : any_border   ? s.border & (BD_ALL | BD_DBL)
                           : 0);
        if (src_part(s, 3)) {
            buf_s(&stx, src_part(s, 3));
        } else {
            if (s.align || s.valign || s.indent || s.turn || (s.flags & (S_WRAP | S_SHRINK))) {
                buf_s(&stx, "<alignment");
                if (s.align || s.indent) /* an indent has to say which side it is from */
                    buf_f(&stx, " horizontal=\"%s\"", al[s.align ? s.align : AL_LEFT]);
                if (s.indent) buf_f(&stx, " indent=\"%d\"", s.indent);
                if (s.turn) buf_f(&stx, " textRotation=\"%d\"", s.turn);
                if (s.flags & S_WRAP) buf_s(&stx, " wrapText=\"1\"");
                if (s.flags & S_SHRINK) buf_s(&stx, " shrinkToFit=\"1\"");
                if (s.valign) buf_s(&stx, s.valign == 1 ? " vertical=\"top\"" : " vertical=\"center\"");
                buf_s(&stx, "/>");
            }
            if (s.flags & S_OPEN) buf_s(&stx, "<protection locked=\"0\"/>");
        }
        buf_s(&stx, "</xf>");
    }
    int looks = 3;
    for (int si = 0; si < B.n; si++)
        for (int k = 0; k < B.s[si]->nrule; k++)
            looks += B.s[si]->rules[k].type == RULE_FORMULA;
    buf_f(
        &stx,
        "</cellXfs><cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles><dxfs count=\"%d\">",
        looks);
    buf_s(
        &stx,
        "<dxf><font><color rgb=\"FF9C0006\"/></font><fill><patternFill><bgColor rgb=\"FFFFC7CE\"/></patternFill></fill></dxf>"
        "<dxf><font><color rgb=\"FF006100\"/></font><fill><patternFill><bgColor rgb=\"FFC6EFCE\"/></patternFill></fill></dxf>"
        "<dxf><font><color rgb=\"FF9C5700\"/></font><fill><patternFill><bgColor rgb=\"FFFFEB9C\"/></patternFill></fill></dxf>");
    for (int si = 0; si < B.n; si++) /* in the order the sheets count them */
        for (int k = 0; k < B.s[si]->nrule; k++) {
            const Rule *q = &B.s[si]->rules[k];
            if (q->type != RULE_FORMULA) continue;
            buf_s(&stx, "<dxf>");
            if (q->ink) buf_f(&stx, "<font><color rgb=\"FF%06X\"/></font>", q->ink & 0xFFFFFF);
            if (q->fill)
                buf_f(&stx, "<fill><patternFill><bgColor rgb=\"FF%06X\"/></patternFill></fill>", q->fill & 0xFFFFFF);
            buf_s(&stx, "</dxf>");
        }
    buf_s(&stx, "</dxfs></styleSheet>");

    buf_s(
        &ct,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/><Default Extension=\"png\" ContentType=\"image/png\"/><Default Extension=\"jpeg\" ContentType=\"image/jpeg\"/><Default Extension=\"vml\" ContentType=\"application/vnd.openxmlformats-officedocument.vmlDrawing\"/><Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/><Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>");
    buf_s(
        &wbx,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">");
    buf_f(&wbx, "<bookViews><workbookView activeTab=\"%d\"/></bookViews><sheets>", B.active);
    buf_s(
        &wbr,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">");

    int ok = 1;
    for (int si = 0; si < B.n && ok; si++) {
        Sheet *sh = B.s[si];
        Buf sx = {0};
        buf_s(
            &sx,
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">");
        sheet_extent(sh);
        buf_f(&sx, "<dimension ref=\"A1:%s\"/>", "A1");
        /* fix up dimension to real extent */
        {
            char last[16];
            ref_str(sh->maxr < 0 ? 0 : sh->maxr, sh->maxc < 0 ? 0 : sh->maxc, last);
            sx.n = 0;
            if (sx.b) sx.b[0] = 0;
            buf_s(
                &sx,
                "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">");
            if (sh->tab || sh->fit || sh->sum_first) {
                buf_s(&sx, "<sheetPr>");
                if (sh->tab) buf_f(&sx, "<tabColor rgb=\"FF%06X\"/>", sh->tab & 0xFFFFFF);
                if (sh->sum_first) {
                    buf_s(&sx, "<outlinePr");
                    if (sh->sum_first & 1) buf_s(&sx, " summaryBelow=\"0\"");
                    if (sh->sum_first & 2) buf_s(&sx, " summaryRight=\"0\"");
                    buf_s(&sx, "/>");
                }
                if (sh->fit) buf_s(&sx, "<pageSetUpPr fitToPage=\"1\"/>");
                buf_s(&sx, "</sheetPr>");
            }
            buf_f(&sx, "<dimension ref=\"A1:%s\"/>", last);
        }
        buf_s(&sx, "<sheetViews><sheetView");
        if (sh->no_grid) buf_s(&sx, " showGridLines=\"0\"");
        if (sh->no_head) buf_s(&sx, " showRowColHeaders=\"0\"");
        if (sh->no_zero) buf_s(&sx, " showZeros=\"0\"");
        if (sh->zoompct) buf_f(&sx, " zoomScale=\"%d\" zoomScaleNormal=\"%d\"", sh->zoompct, sh->zoompct);
        if (sh->rtl) buf_s(&sx, " rightToLeft=\"1\"");
        if (sh->split && (sh->lead_r || sh->lead_c)) {
            char first[16];
            ref_str(sh->lead_r, sh->lead_c, first);
            buf_f(&sx, " topLeftCell=\"%s\"", first);
        }
        buf_s(&sx, " workbookViewId=\"0\">");
        if (sh->split && (sh->frozen_r || sh->frozen_c)) {
            long tall = 0, wide = 0;
            for (int k = 0; k < sh->frozen_r && sh->lead_r + k < MAXR; k++)
                tall += (long)(sh->rowh[sh->lead_r + k] * 15);
            for (int k = 0; k < sh->frozen_c && sh->lead_c + k < MAXC; k++)
                wide += (long)(sh->colw[sh->lead_c + k] * 15);
            char corner[16];
            ref_str(sh->lead_r + sh->frozen_r, sh->lead_c + sh->frozen_c, corner);
            buf_s(&sx, "<pane");
            if (sh->frozen_c) buf_f(&sx, " xSplit=\"%ld\"", wide + HEAD_WIDE);
            if (sh->frozen_r) buf_f(&sx, " ySplit=\"%ld\"", tall + HEAD_TALL);
            buf_f(&sx, " topLeftCell=\"%s\" activePane=\"%s\"/>", corner,
                  !sh->frozen_c   ? "bottomLeft"
                  : !sh->frozen_r ? "topRight"
                                  : "bottomRight");
        } else if (sh->frozen_r || sh->frozen_c) {
            char corner[16];
            ref_str(sh->frozen_r, sh->frozen_c, corner);
            buf_s(&sx, "<pane");
            if (sh->frozen_c) buf_f(&sx, " xSplit=\"%d\"", sh->frozen_c);
            if (sh->frozen_r) buf_f(&sx, " ySplit=\"%d\"", sh->frozen_r);
            buf_f(&sx, " topLeftCell=\"%s\" activePane=\"%s\" state=\"frozen\"/>", corner,
                  !sh->frozen_c   ? "bottomLeft"
                  : !sh->frozen_r ? "topRight"
                                  : "bottomRight");
        }
        {
            char here[16];
            ref_str(sh->cur_r, sh->cur_c, here);
            buf_s(&sx, "<selection");
            if (sh->frozen_r || sh->frozen_c)
                buf_f(&sx, " pane=\"%s\"", !sh->frozen_c ? "bottomLeft" : !sh->frozen_r ? "topRight" : "bottomRight");
            buf_f(&sx, " activeCell=\"%s\" sqref=\"%s\"/>", here, here);
        }
        int deepr = 0, deepc = 0, lastr = sh->maxr;
        for (int r = 0; r < MAXR; r++)
            if (sh->rlevel[r]) {
                if (sh->rlevel[r] > deepr) deepr = sh->rlevel[r];
                if (r > lastr) lastr = r;
            }
        for (int c = 0; c < MAXC; c++)
            if (sh->clevel[c] > deepc) deepc = sh->clevel[c];
        buf_f(&sx, "</sheetView></sheetViews><sheetFormatPr defaultRowHeight=\"%.2f\"", sh->defh * 0.75);
        if (fabsf(sh->defw - DEF_COLW) > 0.5f) buf_f(&sx, " defaultColWidth=\"%.2f\"", (sh->defw - 5) / 7.0);
        if (fabsf(sh->defh - DEF_ROWH) > 0.5f) buf_s(&sx, " customHeight=\"1\"");
        if (deepr) buf_f(&sx, " outlineLevelRow=\"%d\"", deepr);
        if (deepc) buf_f(&sx, " outlineLevelCol=\"%d\"", deepc);
        buf_s(&sx, "/>");
        int ncol = 0;
        for (int c = 0; c < MAXC; c++)
            if (fabsf(sh->colw[c] - sh->defw) > 0.5f || sh->clevel[c]) ncol++;
        if (ncol) {
            buf_s(&sx, "<cols>");
            for (int c = 0; c < MAXC; c++) {
                int hid = sh->colw[c] <= 0;
                if (!hid && fabsf(sh->colw[c] - sh->defw) <= 0.5f && !sh->clevel[c]) continue;
                buf_f(&sx, "<col min=\"%d\" max=\"%d\" width=\"%.2f\" customWidth=\"1\"", c + 1, c + 1,
                      ((hid ? sh->hidw[c] ? sh->hidw[c] : sh->defw : sh->colw[c]) - 5) / 7.0);
                if (hid) buf_s(&sx, " hidden=\"1\"");
                if (sh->clevel[c]) buf_f(&sx, " outlineLevel=\"%d\"", sh->clevel[c]);
                buf_s(&sx, "/>");
            }
            buf_s(&sx, "</cols>");
        }
        buf_s(&sx, "<sheetData>");
        for (int r = 0; r <= lastr; r++) {
            int any = 0;
            for (int c = 0; c <= sh->maxc; c++)
                if (sh->cells[r][c]) {
                    any = 1;
                    break;
                }
            int custom = fabsf(sh->rowh[r] - sh->defh) > 0.5f;
            if (!any && !custom && !sh->rlevel[r]) continue;
            buf_f(&sx, "<row r=\"%d\"", r + 1);
            if (sh->rlevel[r]) buf_f(&sx, " outlineLevel=\"%d\"", sh->rlevel[r]);
            if (sh->rowh[r] <= 0)
                buf_s(&sx, " hidden=\"1\"");
            else if (custom)
                buf_f(&sx, " ht=\"%.2f\" customHeight=\"1\"", sh->rowh[r] * 0.75);
            buf_s(&sx, ">");
            for (int c = 0; c <= sh->maxc; c++) {
                Cell *x = sh->cells[r][c];
                if (!x) continue;
                char ref[16];
                ref_str(r, c, ref);
                buf_f(&sx, "<c r=\"%s\"", ref);
                if (x->style) buf_f(&sx, " s=\"%d\"", x->style);
                if (x->isf) {
                    Val v = cell_value(sh, r, c);
                    if (v.t == V_STR)
                        buf_s(&sx, " t=\"str\"");
                    else if (v.t == V_BOOL)
                        buf_s(&sx, " t=\"b\"");
                    else if (v.t == V_ERR)
                        buf_s(&sx, " t=\"e\"");
                    int part =
                        x->member && r >= x->arows && c >= x->acols && array_intact(sh, r - x->arows, c - x->acols);
                    if (part)
                        buf_s(&sx, ">");
                    else if (array_intact(sh, r, c)) {
                        char from[16], to[16];
                        ref_str(r, c, from);
                        ref_str(r + x->arows - 1, c + x->acols - 1, to);
                        buf_f(&sx, "><f t=\"array\" ref=\"%s:%s\">", from, to);
                    } else if (formula_makes_lists(sh, x->text)) {
                        char at[16];
                        ref_str(r, c, at);
                        buf_f(&sx, "><f t=\"array\" ref=\"%s\">", at);
                    } else
                        buf_s(&sx, "><f>");
                    if (!part) {
                        write_formula(&sx, x->text);
                        buf_s(&sx, "</f>");
                    }
                    if (v.t == V_STR || v.t == V_ERR) {
                        buf_s(&sx, "<v>");
                        buf_esc(&sx, v.s, strlen(v.s));
                        buf_s(&sx, "</v>");
                    } else if (v.t == V_NUM || v.t == V_BOOL)
                        buf_f(&sx, "<v>%.15g</v>", v.n);
                    buf_s(&sx, "</c>");
                } else if (x->type == V_BOOL)
                    buf_f(&sx, " t=\"b\"><v>%d</v></c>", x->num != 0);
                else if (x->type == V_ERR) {
                    const char *t = x->text ? x->text : "#N/A";
                    buf_s(&sx, " t=\"e\"><v>");
                    buf_esc(&sx, t, strlen(t));
                    buf_s(&sx, "</v></c>");
                } else if (x->type == V_NUM && isfinite(x->num))
                    buf_f(&sx, "><v>%.17g</v></c>", x->num);
                else if (x->type == V_STR) {
                    const char *t = x->text ? x->text : "";
                    const char *runs = x->rich ? rich_xml(x->rich, t) : NULL;
                    if (runs) {
                        buf_s(&sx, " t=\"inlineStr\"><is>");
                        buf_s(&sx, runs);
                        buf_s(&sx, "</is></c>");
                        continue;
                    }
                    buf_s(&sx, " t=\"inlineStr\"><is><t xml:space=\"preserve\">");
                    const char *done = t;
                    for (const char *u = t; *u; u++)
                        if (coded(u)) { /* typed as it stands, so it must not be read as a code */
                            buf_esc(&sx, done, u - done);
                            buf_s(&sx, "_x005F_");
                            done = u + 1; /* which stands for the underscore itself */
                        }
                    buf_esc(&sx, done, strlen(done));
                    buf_s(&sx, "</t></is></c>");
                } else
                    buf_s(&sx, "/>");
            }
            buf_s(&sx, "</row>");
        }
        buf_s(&sx, "</sheetData>");
        if (sh->protect[0]) buf_f(&sx, "<sheetProtection%s/>", sh->protect);
        if (sh->nafilter) {
            const Merge *m = &sh->afilter[0];
            char p1[12], p2[12];
            ref_str(m->r1, m->c1, p1);
            ref_str(m->r2, m->c2, p2);
            buf_f(&sx, "<autoFilter ref=\"%s:%s\">%s</autoFilter>", p1, p2, sh->fcrit);
        }
        if (sh->nmerge) {
            buf_f(&sx, "<mergeCells count=\"%d\">", sh->nmerge);
            for (int i = 0; i < sh->nmerge; i++) {
                char p1[16], p2[16];
                ref_str(sh->merges[i].r1, sh->merges[i].c1, p1);
                ref_str(sh->merges[i].r2, sh->merges[i].c2, p2);
                buf_f(&sx, "<mergeCell ref=\"%s:%s\"/>", p1, p2);
            }
            buf_s(&sx, "</mergeCells>");
        }
        for (int i = 0; i < sh->nrule; i++) {
            const Rule *q = &sh->rules[i];
            char p1[16], p2[16];
            ref_str(q->r1, q->c1, p1);
            ref_str(q->r2, q->c2, p2);
            buf_f(&sx, "<conditionalFormatting sqref=\"%s:%s\">", p1, p2);
            if (q->type == RULE_TOP || q->type == RULE_BOTTOM) {
                buf_f(&sx,
                      "<cfRule type=\"top10\" dxfId=\"%d\" priority=\"%d\" rank=\"%d\"%s/></conditionalFormatting>",
                      q->type == RULE_TOP, i + 1, (int)q->val, q->type == RULE_BOTTOM ? " bottom=\"1\"" : "");
                continue;
            }
            if (q->type == RULE_FORMULA) {
                int look = 3; /* after the three looks the built-in rules use */
                for (int k = 0; k < si; k++)
                    for (int j = 0; j < B.s[k]->nrule; j++)
                        look += B.s[k]->rules[j].type == RULE_FORMULA;
                for (int j = 0; j < i; j++)
                    look += sh->rules[j].type == RULE_FORMULA;
                const char *f = rule_formula((int)q->val);
                buf_f(&sx, "<cfRule type=\"expression\" dxfId=\"%d\" priority=\"%d\"><formula>", look, i + 1);
                buf_esc(&sx, f, strlen(f));
                buf_s(&sx, "</formula></cfRule></conditionalFormatting>");
                continue;
            }
            if (q->type == RULE_BLANK) {
                buf_f(&sx,
                      "<cfRule type=\"containsBlanks\" dxfId=\"2\" priority=\"%d\"><formula>LEN(TRIM(%s))=0</formula>"
                      "</cfRule></conditionalFormatting>",
                      i + 1, p1);
                continue;
            }
            if (q->type == RULE_UNIQUE) {
                buf_f(&sx, "<cfRule type=\"uniqueValues\" dxfId=\"1\" priority=\"%d\"/></conditionalFormatting>",
                      i + 1);
                continue;
            }
            if (q->type == RULE_DUP) {
                buf_f(&sx, "<cfRule type=\"duplicateValues\" dxfId=\"0\" priority=\"%d\"/></conditionalFormatting>",
                      i + 1);
                continue;
            }
            if (q->type == RULE_ABOVE || q->type == RULE_BELOW) {
                buf_f(&sx, "<cfRule type=\"aboveAverage\" dxfId=\"%d\" priority=\"%d\"%s/></conditionalFormatting>",
                      q->type == RULE_ABOVE, i + 1, q->type == RULE_BELOW ? " aboveAverage=\"0\"" : "");
                continue;
            }
            if (q->type == RULE_EQ) {
                buf_f(&sx,
                      "<cfRule type=\"cellIs\" dxfId=\"2\" priority=\"%d\" operator=\"equal\"><formula>%.15g</formula>"
                      "</cfRule></conditionalFormatting>",
                      i + 1, q->val);
                continue;
            }
            if (q->type == RULE_GT || q->type == RULE_LT) {
                buf_f(&sx,
                      "<cfRule type=\"cellIs\" dxfId=\"%d\" priority=\"%d\" operator=\"%s\"><formula>%.15g</formula>"
                      "</cfRule></conditionalFormatting>",
                      q->type == RULE_GT ? 1 : 0, i + 1, q->type == RULE_GT ? "greaterThan" : "lessThan", q->val);
                continue;
            }
            if (q->type == RULE_ICONS) {
                const char *set = rule_formula((int)q->val), *bar = strchr(set, '|');
                if (!bar) set = "3Arrows|0|1;percent:0;percent:33;percent:67", bar = strchr(set, '|');
                buf_f(&sx, "<cfRule type=\"iconSet\" priority=\"%d\"><iconSet iconSet=\"%.*s\"%s%s>", i + 1,
                      (int)(bar - set), set, bar[1] == '1' ? " reverse=\"1\"" : "",
                      bar[3] == '0' ? " showValue=\"0\"" : "");
                for (const char *at = strchr(set, ';'); at; at = strchr(at + 1, ';')) {
                    const char *colon = strchr(at, ':');
                    if (!colon) break;
                    buf_f(&sx, "<cfvo type=\"%.*s\" val=\"%.15g\"/>", (int)(colon - at - 1), at + 1,
                          strtod(colon + 1, NULL));
                }
                buf_s(&sx, "</iconSet></cfRule></conditionalFormatting>");
                continue;
            }
            if (q->type == RULE_SCALE && q->fill && q->ink) {
                buf_f(&sx, "<cfRule type=\"colorScale\" priority=\"%d\"><colorScale><cfvo type=\"min\"/>", i + 1);
                if (q->mid) buf_s(&sx, "<cfvo type=\"percentile\" val=\"50\"/>");
                buf_f(&sx, "<cfvo type=\"max\"/><color rgb=\"FF%06X\"/>", q->fill & 0xFFFFFF);
                if (q->mid) buf_f(&sx, "<color rgb=\"FF%06X\"/>", q->mid & 0xFFFFFF);
                buf_f(&sx, "<color rgb=\"FF%06X\"/></colorScale></cfRule></conditionalFormatting>", q->ink & 0xFFFFFF);
                continue;
            }
            if (q->type == RULE_BAR && q->fill) {
                buf_f(&sx,
                      "<cfRule type=\"dataBar\" priority=\"%d\"><dataBar><cfvo type=\"min\"/><cfvo type=\"max\"/>"
                      "<color rgb=\"FF%06X\"/></dataBar></cfRule></conditionalFormatting>",
                      i + 1, q->fill & 0xFFFFFF);
                continue;
            }
            buf_f(
                &sx,
                q->type == RULE_BAR
                    ? "<cfRule type=\"dataBar\" priority=\"%d\"><dataBar><cfvo type=\"min\"/><cfvo type=\"max\"/>"
                      "<color rgb=\"FF638EC6\"/></dataBar></cfRule></conditionalFormatting>"
                    : "<cfRule type=\"colorScale\" priority=\"%d\"><colorScale><cfvo type=\"min\"/>"
                      "<cfvo type=\"percentile\" val=\"50\"/><cfvo type=\"max\"/><color rgb=\"FFF8696B\"/>"
                      "<color rgb=\"FFFFEB84\"/><color rgb=\"FF63BE7B\"/></colorScale></cfRule></conditionalFormatting>",
                i + 1);
        }
        if (sh->nlists) {
            buf_f(&sx, "<dataValidations count=\"%d\">", sh->nlists);
            for (int i = 0; i < sh->nlists; i++) {
                const PickList *l = &sh->lists[i];
                char p1[16], p2[16];
                ref_str(l->r1, l->c1, p1);
                ref_str(l->r2, l->c2, p2);
                double lo, hi;
                const char *said = list_msg_attrs(l->msg);
                if (list_limits(l, &lo, &hi)) {
                    buf_f(&sx, "<dataValidation type=\"%s\" operator=\"between\" allowBlank=\"1\"",
                          lo == floor(lo) && hi == floor(hi) ? "whole" : "decimal");
                    buf_s(&sx, said[0] ? said : " showErrorMessage=\"1\"");
                    buf_f(&sx, " sqref=\"%s:%s\"><formula1>%.15g</formula1><formula2>%.15g</formula2></dataValidation>",
                          p1, p2, lo, hi);
                    continue;
                }
                buf_s(&sx, "<dataValidation type=\"list\" allowBlank=\"1\"");
                buf_s(&sx, said[0] ? said : " showInputMessage=\"1\" showErrorMessage=\"1\"");
                buf_f(&sx, " sqref=\"%s:%s\"><formula1>", p1, p2);
                if (l->items[0] == '=')
                    buf_esc(&sx, l->items + 1, strlen(l->items + 1));
                else {
                    buf_s(&sx, "\"");
                    buf_esc(&sx, l->items, strlen(l->items));
                    buf_s(&sx, "\"");
                }
                buf_s(&sx, "</formula1></dataValidation>");
            }
            buf_s(&sx, "</dataValidations>");
        }
        if (sh->nlinks) {
            buf_s(&sx, "<hyperlinks>");
            for (int i = 0; i < sh->nlinks; i++) {
                const Link *q = &sh->links[i];
                char ref[16];
                ref_str(q->r, q->c, ref);
                if (q->url[0] == '#') {
                    buf_f(&sx, "<hyperlink ref=\"%s\" location=\"", ref);
                    buf_esc(&sx, q->url + 1, strlen(q->url + 1));
                    buf_s(&sx, "\"/>");
                } else
                    buf_f(&sx, "<hyperlink ref=\"%s\" r:id=\"rIdH%d\"/>", ref, i + 1);
            }
            buf_s(&sx, "</hyperlinks>");
        }
        if (sh->grid_print || sh->head_print || sh->centred || sh->vcentred) {
            buf_s(&sx, "<printOptions");
            if (sh->centred) buf_s(&sx, " horizontalCentered=\"1\"");
            if (sh->vcentred) buf_s(&sx, " verticalCentered=\"1\"");
            if (sh->head_print) buf_s(&sx, " headings=\"1\"");
            if (sh->grid_print) buf_s(&sx, " gridLines=\"1\"");
            buf_s(&sx, "/>");
        }
        const float *mg = sh->marg;
        int own = mg[0] || mg[1] || mg[2] || mg[3];
        buf_f(&sx, "<pageMargins left=\"%g\" right=\"%g\" top=\"%g\" bottom=\"%g\" header=\"%g\" footer=\"%g\"/>",
              own ? mg[0] : 0.7, own ? mg[1] : 0.7, own ? mg[2] : 0.75, own ? mg[3] : 0.75, sh->hf[0] ? sh->hf[0] : 0.3,
              sh->hf[1] ? sh->hf[1] : 0.3);
        if (sh->turned || sh->fit || sh->note_print || sh->paper || sh->pscale || sh->psextra[0]) {
            buf_s(&sx, "<pageSetup");
            if (sh->paper) buf_f(&sx, " paperSize=\"%d\"", sh->paper);
            if (sh->pscale) buf_f(&sx, " scale=\"%d\"", sh->pscale);
            if (sh->note_print && !strstr(sh->psextra, "cellComments")) buf_s(&sx, " cellComments=\"atEnd\"");
            if (sh->turned) buf_f(&sx, " orientation=\"%s\"", sh->turned == 1 ? "portrait" : "landscape");
            buf_s(&sx, sh->psextra);
            if (sh->fit && !strstr(sh->psextra, "fitTo")) buf_s(&sx, " fitToWidth=\"1\" fitToHeight=\"0\"");
            buf_s(&sx, "/>");
        }
        if (sh->head[0] || sh->foot[0]) {
            buf_s(&sx, "<headerFooter>");
            if (sh->head[0]) {
                buf_s(&sx, "<oddHeader>");
                buf_esc(&sx, sh->head, strlen(sh->head));
                buf_s(&sx, "</oddHeader>");
            }
            if (sh->foot[0]) {
                buf_s(&sx, "<oddFooter>");
                buf_esc(&sx, sh->foot, strlen(sh->foot));
                buf_s(&sx, "</oddFooter>");
            }
            buf_s(&sx, "</headerFooter>");
        }
        for (int way = 0; way < 2; way++) {
            const u8 *brk = way ? sh->cbreak : sh->rbreak;
            int count = 0, most = way ? MAXC : MAXR;
            for (int i = 1; i < most; i++)
                count += brk[i] != 0;
            if (!count) continue;
            const char *tag = way ? "colBreaks" : "rowBreaks";
            buf_f(&sx, "<%s count=\"%d\" manualBreakCount=\"%d\">", tag, count, count);
            for (int i = 1; i < most; i++)
                if (brk[i]) buf_f(&sx, "<brk id=\"%d\" max=\"%d\" man=\"1\"/>", i, way ? 1048575 : 16383);
            buf_f(&sx, "</%s>", tag);
        }
        if (sh->nchart) {
            ndrawings++;
            drawing_of_sheet[si] = ndrawings;
            buf_s(&sx, "<drawing r:id=\"rId1\"/>");
        }
        if (sh->nnotes) buf_s(&sx, "<legacyDrawing r:id=\"rId3\"/>");
        if (sh->nsparks) { /* Excel keeps these in an extension at the end of the sheet */
            buf_s(&sx, "<extLst><ext uri=\"{05C60535-1F16-4fd2-B633-F4F36F0B64E0}\""
                       " xmlns:x14=\"http://schemas.microsoft.com/office/spreadsheetml/2009/9/main\">"
                       "<x14:sparklineGroups xmlns:xm=\"http://schemas.microsoft.com/office/excel/2006/main\">");
            for (int type = 0; type < 2; type++) {
                int any = 0;
                for (int i = 0; i < sh->nsparks; i++) {
                    const Spark *k = &sh->sparks[i];
                    if (k->type != type) continue;
                    if (!any++)
                        buf_f(&sx,
                              "<x14:sparklineGroup%s displayEmptyCellsAs=\"gap\"><x14:colorSeries rgb=\"FF376092\"/>"
                              "<x14:colorNegative rgb=\"FFC00000\"/><x14:sparklines>",
                              type ? " type=\"column\" negative=\"1\"" : "");
                    buf_s(&sx, "<x14:sparkline><xm:f>'");
                    for (const char *p = sh->name; *p; p++) {
                        buf_esc(&sx, p, 1);
                        if (*p == '\'') buf_esc(&sx, p, 1); /* a quote in a sheet's name is doubled */
                    }
                    char a1[16], a2[16], at[16];
                    spark_ref(a1, k->r1, k->c1), spark_ref(a2, k->r2, k->c2), spark_ref(at, k->r, k->c);
                    buf_f(&sx, "'!%s:%s</xm:f><xm:sqref>%s</xm:sqref></x14:sparkline>", a1, a2, at);
                }
                if (any) buf_s(&sx, "</x14:sparklines></x14:sparklineGroup>");
            }
            buf_s(&sx, "</x14:sparklineGroups></ext></extLst>");
        }
        buf_s(&sx, "</worksheet>");
        ok = !sx.bad && sx.b && zipw_add(&zw, sheet_xml_name(si, nm), sx.b, sx.n);
        free(sx.b);
        buf_f(
            &ct,
            "<Override PartName=\"/xl/worksheets/sheet%d.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>",
            si + 1);
        buf_f(&wbx, "<sheet name=\"");
        buf_esc(&wbx, sh->name, strlen(sh->name));
        buf_f(&wbx, "\" sheetId=\"%d\"%s r:id=\"rId%d\"/>", si + 1, sh->hidden ? " state=\"hidden\"" : "", si + 1);
        buf_f(
            &wbr,
            "<Relationship Id=\"rId%d\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet%d.xml\"/>",
            si + 1, si + 1);

        if (ok && sh->nchart) {
            int d = drawing_of_sheet[si];
            Buf dx = {0}, drel = {0};
            buf_s(
                &dx,
                "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<xdr:wsDr xmlns:xdr=\"http://schemas.openxmlformats.org/drawingml/2006/spreadsheetDrawing\" xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\">");
            buf_s(
                &drel,
                "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">");
            for (int k = 0; k < sh->nchart; k++) {
                Chart *ch = &sh->charts[k];
                int fc, fo, fr, fro, tc, to, tr, tro;
                anchor_cell(sh, ch->x, 1, &fc, &fo);
                anchor_cell(sh, ch->y, 0, &fr, &fro);
                anchor_cell(sh, ch->x + ch->w, 1, &tc, &to);
                anchor_cell(sh, ch->y + ch->h, 0, &tr, &tro);
                buf_f(
                    &dx,
                    "<xdr:twoCellAnchor><xdr:from><xdr:col>%d</xdr:col><xdr:colOff>%d</xdr:colOff><xdr:row>%d</xdr:row><xdr:rowOff>%d</xdr:rowOff></xdr:from><xdr:to><xdr:col>%d</xdr:col><xdr:colOff>%d</xdr:colOff><xdr:row>%d</xdr:row><xdr:rowOff>%d</xdr:rowOff></xdr:to>",
                    fc, fo, fr, fro, tc, to, tr, tro);
                if (ch->type == CHART_PICTURE) {
                    long pn = 0;
                    const u8 *data = book_pic(ch->r1, &pn);
                    const char *ext = data && data[0] == 0x89 ? "png" : "jpeg";
                    npicfiles++;
                    char cut[120] = "";
                    if (ch->crop[0] || ch->crop[1] || ch->crop[2] || ch->crop[3])
                        snprintf(cut, sizeof cut, "<a:srcRect l=\"%d\" t=\"%d\" r=\"%d\" b=\"%d\"/>", ch->crop[0],
                                 ch->crop[1], ch->crop[2], ch->crop[3]);
                    buf_f(&dx, "<xdr:pic><xdr:nvPicPr><xdr:cNvPr id=\"%d\" name=\"Picture %d\"", k + 2, k + 1);
                    if (ch->alt[0]) {
                        buf_s(&dx, " descr=\"");
                        buf_esc(&dx, ch->alt, strlen(ch->alt));
                        buf_s(&dx, "\"");
                    }
                    buf_f(
                        &dx,
                        "/><xdr:cNvPicPr/></xdr:nvPicPr>"
                        "<xdr:blipFill><a:blip xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" "
                        "r:embed=\"rId%d\"/>%s<a:stretch><a:fillRect/></a:stretch></xdr:blipFill><xdr:spPr><a:prstGeom "
                        "prst=\"rect\"><a:avLst/></a:prstGeom></xdr:spPr></xdr:pic><xdr:clientData/></xdr:twoCellAnchor>",
                        k + 1, cut);
                    buf_f(&drel,
                          "<Relationship Id=\"rId%d\" "
                          "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" "
                          "Target=\"../media/image%d.%s\"/>",
                          k + 1, npicfiles, ext);
                    snprintf(nm, sizeof nm, "xl/media/image%d.%s", npicfiles, ext);
                    ok = ok && data && zipw_add(&zw, nm, data, pn);
                    continue;
                }
                nchartfiles++;
                chart_of_sheet[si][k] = nchartfiles;
                buf_f(
                    &dx,
                    "<xdr:graphicFrame macro=\"\"><xdr:nvGraphicFramePr><xdr:cNvPr id=\"%d\" name=\"Chart %d\"/><xdr:cNvGraphicFramePr/></xdr:nvGraphicFramePr><xdr:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/></xdr:xfrm><a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/chart\"><c:chart xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" r:id=\"rId%d\"/></a:graphicData></a:graphic></xdr:graphicFrame><xdr:clientData/></xdr:twoCellAnchor>",
                    k + 2, k + 1, k + 1);
                buf_f(
                    &drel,
                    "<Relationship Id=\"rId%d\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/chart\" Target=\"../charts/chart%d.xml\"/>",
                    k + 1, nchartfiles);
                Buf cx = {0};
                write_chart(&cx, ch);
                snprintf(nm, sizeof nm, "xl/charts/chart%d.xml", nchartfiles);
                ok = ok && !cx.bad && zipw_add(&zw, nm, cx.b, cx.n);
                free(cx.b);
                buf_f(
                    &ct,
                    "<Override PartName=\"/xl/charts/chart%d.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.drawingml.chart+xml\"/>",
                    nchartfiles);
            }
            buf_s(&dx, "</xdr:wsDr>");
            buf_s(&drel, "</Relationships>");
            snprintf(nm, sizeof nm, "xl/drawings/drawing%d.xml", d);
            ok = ok && !dx.bad && zipw_add(&zw, nm, dx.b, dx.n);
            snprintf(nm, sizeof nm, "xl/drawings/_rels/drawing%d.xml.rels", d);
            ok = ok && !drel.bad && zipw_add(&zw, nm, drel.b, drel.n);
            buf_f(
                &ct,
                "<Override PartName=\"/xl/drawings/drawing%d.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.drawing+xml\"/>",
                d);
            free(dx.b);
            free(drel.b);
        }
    }
    for (int si = 0; si < B.n && ok; si++) { /* what each sheet points at: drawing, comments, links */
        const Sheet *sh = B.s[si];
        if (!sh->nchart && !sh->nnotes && !sh->nlinks) continue;
        Buf rl = {0};
        char nm[64];
        buf_s(&rl, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<Relationships "
                   "xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">");
#define REL "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
        if (sh->nchart)
            buf_f(&rl, "<Relationship Id=\"rId1\" Type=\"" REL "drawing\" Target=\"../drawings/drawing%d.xml\"/>",
                  drawing_of_sheet[si]);
        if (sh->nnotes)
            buf_f(&rl,
                  "<Relationship Id=\"rId2\" Type=\"" REL "comments\" Target=\"../comments%d.xml\"/>"
                  "<Relationship Id=\"rId3\" Type=\"" REL "vmlDrawing\" Target=\"../drawings/vmlDrawing%d.vml\"/>",
                  si + 1, si + 1);
        for (int i = 0; i < sh->nlinks; i++) {
            const Link *q = &sh->links[i];
            if (q->url[0] == '#') continue;
            buf_f(&rl, "<Relationship Id=\"rIdH%d\" Type=\"" REL "hyperlink\" TargetMode=\"External\" Target=\"",
                  i + 1);
            buf_esc(&rl, q->url, strlen(q->url));
            buf_s(&rl, "\"/>");
        }
#undef REL
        buf_s(&rl, "</Relationships>");
        snprintf(nm, sizeof nm, "xl/worksheets/_rels/sheet%d.xml.rels", si + 1);
        ok = !rl.bad && zipw_add(&zw, nm, rl.b, rl.n);
        free(rl.b);
    }
    for (int si = 0; si < B.n && ok; si++) { /* comments, and the shapes Excel shows them with */
        const Sheet *sh = B.s[si];
        if (!sh->nnotes) continue;
        Buf cm = {0}, vm = {0};
        char nm[64];
        buf_s(&cm, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
                   "<comments xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
                   "<authors><author>WiiExcel</author></authors><commentList>");
        buf_s(
            &vm,
            "<xml xmlns:v=\"urn:schemas-microsoft-com:vml\" xmlns:o=\"urn:schemas-microsoft-com:office:office\" "
            "xmlns:x=\"urn:schemas-microsoft-com:office:excel\"><v:shapetype id=\"_x0000_t202\" coordsize=\"21600,21600\" "
            "o:spt=\"202\" path=\"m,l,21600r21600,l21600,xe\"/>");
        for (int i = 0; i < sh->nnotes; i++) {
            const Note *q = &sh->notes[i];
            char ref[16];
            ref_str(q->r, q->c, ref);
            buf_f(&cm, "<comment ref=\"%s\" authorId=\"0\"><text><t>", ref);
            for (const char *t = q->text; *t; t++) {
                char one[2] = {*t, 0};
                buf_s(&cm, *t == '&' ? "&amp;" : *t == '<' ? "&lt;" : *t == '>' ? "&gt;" : one);
            }
            buf_s(&cm, "</t></text></comment>");
            buf_f(
                &vm,
                "<v:shape id=\"n%d\" type=\"#_x0000_t202\" style=\"position:absolute;width:120pt;height:60pt;visibility:hidden\" "
                "fillcolor=\"#ffffe1\"><x:ClientData ObjectType=\"Note\"><x:Row>%d</x:Row><x:Column>%d</x:Column></x:ClientData></v:shape>",
                i + 1, q->r, q->c);
        }
        buf_s(&cm, "</commentList></comments>");
        buf_s(&vm, "</xml>");
        snprintf(nm, sizeof nm, "xl/comments%d.xml", si + 1);
        ok = ok && !cm.bad && zipw_add(&zw, nm, cm.b, cm.n);
        snprintf(nm, sizeof nm, "xl/drawings/vmlDrawing%d.vml", si + 1);
        ok = ok && !vm.bad && zipw_add(&zw, nm, vm.b, vm.n);
        buf_f(
            &ct,
            "<Override PartName=\"/xl/comments%d.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.comments+xml\"/>",
            si + 1);
        free(cm.b);
        free(vm.b);
    }
    buf_s(&wbx, "</sheets>");
    int areas = 0;
    for (int i = 0; i < B.n; i++)
        areas += B.s[i]->nparea + (B.s[i]->ntrows || B.s[i]->ntcols);
    if (B.nnames || areas) {
        buf_s(&wbx, "<definedNames>");
        for (int i = 0; i < B.n; i++) {
            const Sheet *ts = B.s[i];
            if (!ts->ntrows && !ts->ntcols) continue;
            char sheet[80];
            int k = 0;
            for (const char *p = ts->name; *p && k < 76; p++) {
                sheet[k++] = *p;
                if (*p == '\'') sheet[k++] = '\'';
            }
            buf_f(&wbx, "<definedName name=\"_xlnm.Print_Titles\" localSheetId=\"%d\">", i);
            if (ts->ntcols) {
                char c1[8], c2[8];
                col_name(ts->tcol, c1);
                col_name(ts->tcol + ts->ntcols - 1, c2);
                buf_s(&wbx, "'");
                buf_esc(&wbx, sheet, k);
                buf_f(&wbx, "'!$%s:$%s", c1, c2);
            }
            if (ts->ntrows) {
                buf_s(&wbx, ts->ntcols ? ",'" : "'");
                buf_esc(&wbx, sheet, k);
                buf_f(&wbx, "'!$%d:$%d", ts->trow + 1, ts->trow + ts->ntrows);
            }
            buf_s(&wbx, "</definedName>");
        }
        for (int i = 0; i < B.n; i++) {
            if (!B.s[i]->nparea) continue;
            const Merge *m = &B.s[i]->parea[0];
            char sheet[80], c1[8], c2[8];
            int k = 0;
            for (const char *p = B.s[i]->name; *p && k < 76; p++) {
                sheet[k++] = *p;
                if (*p == '\'') sheet[k++] = '\'';
            }
            col_name(m->c1, c1);
            col_name(m->c2, c2);
            buf_f(&wbx, "<definedName name=\"_xlnm.Print_Area\" localSheetId=\"%d\">'", i);
            buf_esc(&wbx, sheet, k);
            buf_f(&wbx, "'!$%s$%d:$%s$%d</definedName>", c1, m->r1 + 1, c2, m->r2 + 1);
        }
        for (int i = 0; i < B.nnames; i++) {
            const Name *nm = &B.names[i];
            if (nm->sheet >= B.n) continue;
            char sheet[80], c1[8], c2[8];
            int k = 0;
            for (const char *p = B.s[nm->sheet]->name; *p && k < 76; p++) {
                sheet[k++] = *p;
                if (*p == '\'') sheet[k++] = '\'';
            }
            sheet[k] = 0;
            col_name(nm->c1, c1);
            col_name(nm->c2, c2);
            buf_f(&wbx, "<definedName name=\"%s\">'", nm->name);
            buf_esc(&wbx, sheet, k);
            buf_f(&wbx, "'!$%s$%d:$%s$%d</definedName>", c1, nm->r1 + 1, c2, nm->r2 + 1);
        }
        buf_s(&wbx, "</definedNames>");
    }
    if (B.iterate) buf_f(&wbx, "<calcPr iterate=\"1\" iterateCount=\"%d\"/>", B.iterate);
    buf_s(&wbx, "</workbook>");
    buf_f(
        &wbr,
        "<Relationship Id=\"rId%d\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/></Relationships>",
        B.n + 1);
    buf_s(&ct, "</Types>");
    static const char rels[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>";
    ok = ok && !ct.bad && !wbx.bad && !wbr.bad && !stx.bad && zipw_add(&zw, "[Content_Types].xml", ct.b, ct.n) &&
         zipw_add(&zw, "_rels/.rels", rels, sizeof rels - 1) && zipw_add(&zw, "xl/workbook.xml", wbx.b, wbx.n) &&
         zipw_add(&zw, "xl/_rels/workbook.xml.rels", wbr.b, wbr.n) && zipw_add(&zw, "xl/styles.xml", stx.b, stx.n);
    free(ct.b);
    free(wbx.b);
    free(wbr.b);
    free(stx.b);
    if (!ok) {
        zipw_free(&zw);
        return 0;
    }
    ok = zipw_save(&zw, path);
    if (ok) book_modified = 0;
    return ok;
}

/* ================================================================ CSV */
/* comma, semicolon or tab: whichever the first few lines use most, outside quotes */
static int csv_separator(const u8 *d, long n)
{
    long commas = 0, semis = 0, tabs = 0;
    for (long i = 0, q = 0, lines = 0; i < n && lines < 5; i++) {
        if (d[i] == '"')
            q = !q;
        else if (!q) {
            commas += d[i] == ',';
            semis += d[i] == ';';
            tabs += d[i] == '\t';
            lines += d[i] == '\n';
        }
    }
    return tabs > commas && tabs >= semis ? '\t' : semis > commas ? ';' : ',';
}

/* where ';' separates, a comma marks the decimals: 1.234,5 becomes 1234.5 */
static void decimal_comma(char *t)
{
    char *p = t + (*t == '-'), *comma = strchr(p, ',');
    if (!comma || p == comma) return;
    size_t after = strspn(comma + 1, "0123456789");
    if (!after || after > 2 || comma[1 + after] || strspn(p, "0123456789.") != (size_t)(comma - p)) return;
    char *w = p;
    for (const char *r = p; *r; r++)
        if (*r != '.') *w++ = *r == ',' ? '.' : *r;
    *w = 0;
}

/* type the file's rows into the sheet with its top left at r0, c0; how many rows it filled */
static int csv_read(const u8 *d, long n, Sheet *sh, int r0, int c0)
{
    int r = 0, c = 0, rows = 0;
    Buf f = {0};
    int q = 0;
    long i0 = (n >= 3 && d[0] == 0xEF && d[1] == 0xBB && d[2] == 0xBF) ? 3 : 0; /* skip UTF-8 BOM */
    int sep = csv_separator(d + i0, n - i0);
    for (long i = i0; i <= n; i++) {
        int ch = i < n ? d[i] : -1;
        int end_field = 0, end_row = 0;
        if (q) {
            if (ch == '"') {
                if (i + 1 < n && d[i + 1] == '"') {
                    buf_put(&f, "\"", 1);
                    i++;
                } else
                    q = 0;
            } else if (ch >= 0)
                buf_put(&f, &d[i], 1);
            else
                end_row = 1;
        } else if (ch == '"')
            q = 1;
        else if (ch == sep)
            end_field = 1;
        else if (ch == '\n' || ch == -1 || (ch == '\r' && !(i + 1 < n && d[i + 1] == '\n')))
            end_row = 1;
        else if (ch != '\r')
            buf_put(&f, &d[i], 1);
        if (end_field || end_row) {
            if (f.n > 0 && r0 + r < MAXR && c0 + c < MAXC) {
                if (sep == ';') decimal_comma((char *)f.b);
                sheet_set_input(sh, r0 + r, c0 + c, (char *)f.b);
                rows = r + 1;
            } else if (f.n > 0)
                book_dropped++;
            f.n = 0;
            if (f.b) f.b[0] = 0;
            if (end_row) {
                if (ch != -1 || c > 0) {
                    r++;
                }
                c = 0;
            } else
                c++;
        }
    }
    free(f.b);
    return rows;
}

int csv_load(const char *path)
{
    long n;
    u8 *d = zip_file_read(path, &n);
    if (!d) return 0;
    book_reset();
    csv_read(d, n, B.s[0], 0, 0);
    free(d);
    sheet_extent(B.s[0]);
    book_modified = 0;
    sheet_gen++;
    return 1;
}

int csv_import(const char *path, Sheet *sh, int r, int c)
{
    long n;
    u8 *d = zip_file_read(path, &n);
    if (!d) return -1;
    int rows = csv_read(d, n, sh, r, c);
    free(d);
    sheet_extent(sh);
    book_touch();
    return rows;
}

int csv_save(const char *path)
{
    Buf b = {0};
    Sheet *sh = B.s[B.active];
    sheet_extent(sh);
    for (int r = 0; r <= sh->maxr; r++) {
        for (int c = 0; c <= sh->maxc; c++) {
            char num[256];
            const Cell *x = sheet_cell(sh, r, c, 0);
            const char *t = num;
            if (x && !x->isf && x->type == V_STR)
                t = x->text ? x->text : ""; /* whole, where a Val holds 255 characters */
            else {
                Val v = cell_value(sh, r, c);
                /* a date or time goes out as one, written as it would be typed, so that nothing is lost */
                int as = x ? style_get(x->style).numfmt : 0;
                if (x && !x->isf && v.t == V_NUM && (as == NF_DATE || as == NF_LONGDATE || as == NF_TIME))
                    cell_input_text(sh, r, c, num, sizeof num);
                else {
                    int nf = 0; /* a formula's result: only when whole days or whole minutes say it all */
                    if (v.t == V_NUM && (as == NF_DATE || as == NF_LONGDATE) && v.n == floor(v.n) && v.n >= 1 &&
                        v.n < 2958466)
                        nf = NF_DATE;
                    else if (v.t == V_NUM && as == NF_TIME && v.n >= 0 && v.n < 1 &&
                             fabs(v.n * 1440 - floor(v.n * 1440 + 0.5)) < 1e-6)
                        nf = NF_TIME;
                    val_text(&v, nf, num, sizeof num);
                }
            }
            if (c) buf_s(&b, ",");
            if (strpbrk(t, ",\"\r\n")) {
                buf_s(&b, "\"");
                for (const char *p = t; *p; p++) {
                    if (*p == '"') buf_s(&b, "\"");
                    buf_put(&b, p, 1);
                }
                buf_s(&b, "\"");
            } else
                buf_s(&b, t);
        }
        buf_s(&b, "\n");
    }
    int ok = !b.bad && file_save(path, b.b, b.n);
    free(b.b);
    if (ok) book_modified = 0;
    return ok;
}
