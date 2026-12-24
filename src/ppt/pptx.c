/* .pptx (Office Open XML presentation) reader and writer. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <expat.h>
#include "zipio.h"
#include "deck.h"
#include "gfx.h"
#include "follow.h"

#define EMU     12700.0f
/* A length from the file in points, kept within +-LIM (so x * EMU still fits a 32-bit long) and never NaN/inf. */
#define EMU_LIM 100000.0
static float emu_pt(const char *s)
{
    double v = atof(s) / EMU;
    if (!(v > -EMU_LIM)) v = v != v ? 0 : -EMU_LIM;
    if (v > EMU_LIM) v = EMU_LIM;
    return (float)v;
}
#define NOXF (-1e9f) /* geometry not given: inherit from layout */

static const char *attr(const char **a, const char *name)
{
    for (; a && a[0]; a += 2) {
        const char *c = strrchr(a[0], ':');
        if (!strcmp(c ? c + 1 : a[0], name)) return a[1];
    }
    return NULL;
}
static const char *local(const char *n)
{
    const char *c = strrchr(n, ':');
    return c ? c + 1 : n;
}
static int parse_xml(const u8 *d, long n, XML_StartElementHandler s, XML_EndElementHandler e,
                     XML_CharacterDataHandler c, void *ud)
{
    XML_Parser p = XML_ParserCreate(NULL);
    if (!p) return 0;
    XML_SetUserData(p, ud);
    XML_SetElementHandler(p, s, e);
    if (c) XML_SetCharacterDataHandler(p, c);
    int ok = XML_Parse(p, (const char *)d, n, 1) != XML_STATUS_ERROR;
    XML_ParserFree(p);
    return ok;
}

/* ============================================================== rels */
typedef struct {
    char id[24], type[160], target[600];
} Rel;
typedef struct {
    Rel *r;
    int n, cap;
} Rels; /* freed with rels_free */
static void rels_free(Rels *r)
{
    free(r->r);
    memset(r, 0, sizeof *r);
}
static void rel_start(void *ud, const char *el, const char **a)
{
    Rels *r = ud;
    if (strcmp(local(el), "Relationship")) return;
    const char *i = attr(a, "Id"), *t = attr(a, "Type"), *g = attr(a, "Target");
    if (!i || !g) return;
    if (r->n >= r->cap) { /* a presentation has one per slide */
        int nc = r->cap ? r->cap * 2 : 16;
        Rel *p = nc <= 4096 ? realloc(r->r, nc * sizeof(Rel)) : NULL;
        if (!p) return;
        r->r = p;
        r->cap = nc;
    }
    Rel *x = &r->r[r->n++];
    snprintf(x->id, sizeof x->id, "%s", i);
    snprintf(x->type, sizeof x->type, "%s", t ? t : "");
    snprintf(x->target, sizeof x->target, "%s", g);
}
static void noop_end(void *u, const char *e)
{
    (void)u;
    (void)e;
}
static const Rel *rel_find(const Rels *r, const char *id)
{
    for (int i = 0; id && i < r->n; i++)
        if (!strcmp(r->r[i].id, id)) return &r->r[i];
    return NULL;
}
static const Rel *rel_type(const Rels *r, const char *suffix)
{
    for (int i = 0; i < r->n; i++) {
        int tl = strlen(r->r[i].type), sl = strlen(suffix);
        if (tl >= sl && !strcmp(r->r[i].type + tl - sl, suffix)) return &r->r[i];
    }
    return NULL;
}
/* resolve target relative to the directory of `base` (a part name) */
static void resolve(const char *base, const char *target, char *out, int cap)
{
    char tmp[400];
    if (target[0] == '/') {
        snprintf(out, cap, "%s", target + 1);
        return;
    }
    snprintf(tmp, sizeof tmp, "%s", base);
    char *sl = strrchr(tmp, '/');
    if (sl)
        sl[1] = 0;
    else
        tmp[0] = 0;
    size_t l = strlen(tmp);
    snprintf(tmp + l, sizeof tmp - l, "%s", target);
    /* normalise ../ */
    char *parts[32];
    int np = 0;
    for (char *t = strtok(tmp, "/"); t && np < 32; t = strtok(NULL, "/")) {
        if (!strcmp(t, "..")) {
            if (np) np--;
        } else if (strcmp(t, "."))
            parts[np++] = t;
    }
    out[0] = 0;
    for (int i = 0; i < np; i++) {
        size_t k = strlen(out);
        snprintf(out + k, cap - k, "%s%s", i ? "/" : "", parts[i]);
    }
}
static void rels_path(const char *part, char *out, int cap)
{
    const char *sl = strrchr(part, '/');
    if (sl)
        snprintf(out, cap, "%.*s/_rels/%s.rels", (int)(sl - part), part, sl + 1);
    else
        snprintf(out, cap, "_rels/%s.rels", part);
}
static void load_rels(const u8 *z, long zn, const char *part, Rels *r)
{
    char rp[300];
    long n;
    memset(r, 0, sizeof *r);
    rels_path(part, rp, sizeof rp);
    u8 *x = zip_extract(z, zn, rp, &n);
    if (x) {
        parse_xml(x, n, rel_start, noop_end, NULL, r);
        free(x);
    }
}

/* ============================================================== slide parser */
typedef struct {
    Slide *sl;
    const u8 *z;
    long zn;
    const Rels *rels;
    const char *part;
    int alt_objs, alt_math; /* what a newer form of something gave us, so its older copy is not read too */
    size_t math_at[8];
    int math_depth;
    int nopics, skip, kind, cur;
    int in_spPr, in_ln, in_tx, in_bg, in_p, in_r, in_rPr, in_pPr, in_t, fctx, in_end, in_lnSpc;
    int in_tcpr, in_edge, filled, cellv; /* a table cell's properties */
    u32 cfill;
    char geom[600], body[240], fit[120]; /* a shape's outline and text box settings, as they came */
    int in_geom, in_body_pr;
    s32 rot;
    int quarter, flipH, flipV, istx, geom_line, arrow, ctr, anchor_set, has_buNone, has_buChar, drop_obj, run_in_para,
        p_has_text;
    int cx_set;
    /* groups: how places inside each open one map onto the slide */
    struct {
        float sx, sy, tx, ty;
    } grp[9];
    int ngrp, in_gpr;
    int groups; /* outermost groups met so far on this slide */
    float gx, gy, gw, gh, gcx, gcy, gcw, gch;
    float ox, oy, ow, oh;
    Buf runs, words; /* the paragraph's runs as they came, and the words in them */
    Buf frame;       /* the spacing and bullet elements of its pPr, as they came */
    int framing;     /* how deep in one of those we are */
    int margin, hang, level, have_margin;
    int in_run, bad_run, hide, run_t, styled;
    char ends[200]; /* how the line of the object being read begins and ends */
    Buf raw;        /* a filling or outline of its own being kept as written */
    int stop_at;    /* where along a shading the colour being read sits */
    int in_glow;    /* the next colour is a glow\'s */
    int raw_depth, raw_coloured, raw_shading;
    u32 *tone, tone_of; /* the colour just read, which shades that follow it change */
} P;

#define MAXFRAMES 32
static int frame_at[MAXFRAMES], frame_grp[MAXFRAMES],
    nframes; /* how many objects stood below each graphic frame of the slide */

static Obj *cur(P *p)
{
    return p->cur >= 0 && p->cur < p->sl->n ? &p->sl->o[p->cur] : NULL;
}

/* the file's own theme colours: dk1, lt1, dk2, lt2, accent1 to 6; none when it has no theme */
static u32 file_clr[10];
static int have_clr;

static void theme_clrs(const char *theme)
{
    static const char *const name[10] = {"dk1",     "lt1",     "dk2",     "lt2",     "accent1",
                                         "accent2", "accent3", "accent4", "accent5", "accent6"};
    have_clr = 0;
    for (int i = 0; theme && i < 10; i++) {
        char open[16], close[16];
        snprintf(open, sizeof open, "<a:%s>", name[i]);
        snprintf(close, sizeof close, "</a:%s>", name[i]);
        const char *from = strstr(theme, open), *to = from ? strstr(from, close) : NULL;
        if (!to) return;
        const char *v = strstr(from, "lastClr=\"");
        if (!v || v > to) v = strstr(from, "srgbClr val=\"");
        if (!v || v > to) return;
        file_clr[i] = (u32)strtoul(strchr(v, '"') + 1, NULL, 16) & 0xFFFFFF;
    }
    have_clr = theme != NULL;
}

/* the lighter and darker shades of a colour: its lightness scaled by mod and moved by off */
static u32 shaded(u32 rgb, double mod, double off)
{
    double c[3] = {(rgb >> 16 & 255) / 255.0, (rgb >> 8 & 255) / 255.0, (rgb & 255) / 255.0};
    double hi = c[0], lo = c[0];
    for (int i = 1; i < 3; i++)
        hi = c[i] > hi ? c[i] : hi, lo = c[i] < lo ? c[i] : lo;
    double l = (hi + lo) / 2, to = l * mod + off;
    to = to < 0 ? 0 : to > 1 ? 1 : to;
    double room = 1 - (l > 0.5 ? 2 * l - 1 : 1 - 2 * l), then = 1 - (to > 0.5 ? 2 * to - 1 : 1 - 2 * to);
    u32 out = 0;
    for (int i = 0; i < 3; i++) {
        double x = to + (c[i] - l) * (room > 0 ? then / room : 0);
        out = out << 8 | (u32)(x < 0 ? 0 : x > 1 ? 255 : (int)(x * 255 + 0.5));
    }
    return out;
}

static u32 parse_clr(const char *el, const char **a)
{
    if (!strcmp(el, "srgbClr")) {
        const char *v = attr(a, "val");
        return v ? (u32)strtoul(v, NULL, 16) & 0xFFFFFF : 0;
    }
    const char *v = attr(a, "val");
    if (v && (!strcmp(v, "tx1") || !strcmp(v, "dk1") || !strcmp(v, "tx2") || !strcmp(v, "dk2"))) return COLOR_AUTO;
    if (v && !strcmp(v, "accent1")) /* the app's own accent, unless the file's theme has another */
        return have_clr && file_clr[4] != THEMES[DK.theme].accent[0] ? file_clr[4] : COLOR_ACCENT;
    if (v && (!strcmp(v, "bg1") || !strcmp(v, "lt1"))) return 0xFFFFFF;
    if (v && !strncmp(v, "accent", 6) && v[6] >= '2' && v[6] <= '6')
        return have_clr ? file_clr[4 + v[6] - '1'] : THEMES[DK.theme].accent[v[6] - '1'];
    return COLOR_AUTO;
}

static SPara *cur_para(P *p)
{
    Obj *o = cur(p);
    return o && o->np ? &o->p[o->np - 1] : NULL;
}

static int has_ci(const char *h, const char *n)
{
    size_t nl = strlen(n);
    for (; *h; h++)
        if (!strncasecmp(h, n, nl)) return 1;
    return 0;
}
static int font_map(const char *f)
{
    if (!f) return 0;
    if (has_ci(f, "times") || has_ci(f, "georgia") || has_ci(f, "garamond") || has_ci(f, "palatino") ||
        strstr(f, "Serif"))
        return 1;
    if (has_ci(f, "cambria")) return 3;
    if (has_ci(f, "arial") || has_ci(f, "helvetica")) return 2;
    return 0;
}

static const char *const JUMPS[5] = {"nextslide", "previousslide", "firstslide", "lastslide", "endshow"};

/* the text of the paragraph being read, with s put in at "at" (or at the end) */
static void para_insert(P *p, size_t at, const char *s, size_t n)
{
    SPara *sp = cur_para(p);
    if (!sp) return;
    size_t l = sp->s ? strlen(sp->s) : 0;
    if (at > l) at = l;
    char *ns = realloc(sp->s, l + n + 1);
    if (!ns) return;
    memmove(ns + at + n, ns + at, l - at);
    memcpy(ns + at, s, n);
    ns[l + n] = 0;
    sp->s = ns;
}

/* equations are kept as one line of ordinary characters; this puts in what keeps them readable */
static void math_part(P *p, const char *el, int opening)
{
    SPara *sp = cur_para(p);
    if (!sp || !p->in_p) return;
    size_t l = sp->s ? strlen(sp->s) : 0;
    if (!strcmp(el, "m:d")) {
        para_insert(p, l, opening ? "(" : ")", 1);
    } else if (!strcmp(el, "m:rad")) {
        if (opening) para_insert(p, l, "\xe2\x88\x9a", 3);
    } else if (!strcmp(el, "m:num") || !strcmp(el, "m:den") || !strcmp(el, "m:sup") || !strcmp(el, "m:sub")) {
        if (opening) {
            if (!strcmp(el, "m:den")) para_insert(p, l, "/", 1), l++;
            if (!strcmp(el, "m:sup")) para_insert(p, l, "^", 1), l++;
            if (!strcmp(el, "m:sub")) para_insert(p, l, "_", 1), l++;
            if (p->math_depth < 8) p->math_at[p->math_depth] = l;
            p->math_depth++;
        } else if (p->math_depth) {
            if (--p->math_depth >= 8) return;
            size_t from = p->math_at[p->math_depth];
            if (l < from + 2) return; /* one character needs no brackets */
            para_insert(p, l, ")", 1);
            para_insert(p, from, "(", 1);
        }
    }
}

/* ------------------------------------------------ runs as they came */
/* A paragraph has one look here, but in the file a word in it may have its own. The runs are remembered as they
 * are, and go back out as long as the paragraph's own format has not been changed. Once its words have been, the
 * runs follow them: what is still there keeps its format, and what is typed takes that of the letter before it */
#define MAXRICH 1500
#define MAXRUNS 40
static struct {
    u32 look;          /* the paragraph's format as read */
    char *plain, *xml; /* its words and runs as read */
    SRun *runs;        /* the same, read for drawing when first asked for */
    int nruns;         /* -1 once it has turned out there is nothing to show */
    u32 now;           /* the words the two below were worked out for */
    SRun *now_runs;
    char *now_xml;
    int nnow;
} rich[MAXRICH];
static int nrich;

static u32 mix(u32 h, const void *p, size_t n)
{
    for (const u8 *c = p; n; n--)
        h = (h ^ *c++) * 16777619u;
    return h;
}

static u32 para_look(const SPara *s)
{
    u32 h = mix(2166136261u, &s->flags, sizeof s->flags);
    h = mix(h, &s->font, sizeof s->font);
    h = mix(h, &s->size2, sizeof s->size2);
    h = mix(h, &s->color, sizeof s->color);
    h = mix(h, &s->lit, sizeof s->lit);
    return s->lit ? mix(h, &s->hl, sizeof s->hl) : h;
}

/* What a paragraph's pPr says beyond what is edited here: its margins and its spacing and bullet elements. They are
 * given back while it still has the kind of bullet it was read with */
#define MAXFRAME 300
static struct {
    u8 bullet, level;
    int margin, hang;
    char *xml;
} pfmts[MAXFRAME];
static int npfmt;

/* strings kept for objects, so that an object can name one in two bytes */
#define MAXKEPT 3000
static char *kept_xml[MAXKEPT];
static int nkept;

static u16 keep_xml(const char *x)
{
    if (!x[0]) return 0;
    for (int i = 0; i < nkept; i++)
        if (!strcmp(kept_xml[i], x)) return i + 1;
    if (nkept >= MAXKEPT || !(kept_xml[nkept] = strdup(x))) return 0;
    return ++nkept;
}

/* adds <el name="value"...> to what is being collected, all or nothing */
static void add_tag(char *to, size_t size, const char *el, const char **a, const char *end)
{
    char t[300];
    size_t n = 0;
    n += snprintf(t, sizeof t, "<%s", el);
    for (int k = 0; a[k] && n < sizeof t; k += 2) {
        if (strpbrk(a[k + 1], "<>&\"")) continue; /* nothing these hold needs them */
        n += snprintf(t + n, sizeof t - n, " %s=\"%s\"", a[k], a[k + 1]);
    }
    if (n < sizeof t) n += snprintf(t + n, sizeof t - n, "%s", end);
    size_t have = strlen(to);
    if (n < sizeof t && have + n < size) strcpy(to + have, t);
}

static void rich_clear(void)
{
    while (nkept)
        free(kept_xml[--nkept]);
    while (npfmt)
        free(pfmts[--npfmt].xml);
    while (nrich) {
        --nrich;
        free(rich[nrich].plain);
        free(rich[nrich].xml);
        free(rich[nrich].runs);
        free(rich[nrich].now_runs);
        free(rich[nrich].now_xml);
    }
}

static void run_start(P *p, const char *el, const char **a)
{
    if (p->hide) {
        p->hide++;
        return;
    }
    if (!p->in_run) {
        if (strcmp(el, "a:r") && strcmp(el, "a:br") && strcmp(el, "a:fld")) return;
    } else if (!strncmp(el, "a:hlink", 7)) { /* points into a part that is written anew */
        p->hide = 1;
        return;
    }
    if (strncmp(el, "a:", 2)) p->bad_run = 1;
    p->in_run++;
    if (!strcmp(el, "a:rPr")) p->styled = 1;
    if (!strcmp(el, "a:t")) p->run_t = 1;
    if (!strcmp(el, "a:br")) buf_s(&p->words, "\n");
    buf_f(&p->runs, "<%.40s", el);
    for (int k = 0; a[k]; k += 2) {
        if (!strncmp(a[k], "r:", 2)) p->bad_run = 1;
        buf_f(&p->runs, " %.40s=\"", a[k]);
        buf_esc(&p->runs, a[k + 1], strlen(a[k + 1]));
        buf_s(&p->runs, "\"");
    }
    buf_s(&p->runs, ">");
}

/* the character to draw for a bullet; those of the symbol typefaces are turned into what they look like */
static u16 bullet_mark(const char *c, const char *frame)
{
    if (!c || !*c) return 0;
    const char *q = c;
    u32 cp = gfx_utf8_next(&q);
    if (strstr(frame, "Wingdings") || strstr(frame, "Symbol") || (cp >= 0xF000 && cp < 0xF100)) {
        switch (cp & 0xFF) {
        case 'l':
            return 0x25CF;
        case 'n':
        case 0xA7:
            return 0x25AA;
        case 'q':
            return 0x25A1;
        case 'u':
            return 0x25C6;
        case 0xD8:
            return 0x00BB; /* the typefaces here have no arrowhead or tick: the nearest they do */
        case 0xFC:
            return 0x221A;
        default:
            return 0;
        }
    }
    return cp > 32 && cp < 0x10000 && cp != 0x2022 ? cp : 0;
}

static u8 numbering_of(const char *t)
{
    if (!t) return 0;
    int kind = !strncmp(t, "alphaLc", 7)   ? NUM_ALPHA_LC
               : !strncmp(t, "alphaUc", 7) ? NUM_ALPHA_UC
               : !strncmp(t, "romanLc", 7) ? NUM_ROMAN_LC
               : !strncmp(t, "romanUc", 7) ? NUM_ROMAN_UC
                                           : NUM_ARABIC;
    int mark = strstr(t, "ParenBoth") ? NUM_BOTH
               : strstr(t, "ParenR")  ? NUM_PAREN
               : strstr(t, "Plain")   ? NUM_PLAIN
                                      : NUM_PERIOD;
    return kind | mark << 3;
}

/* collects the parts of pPr that are kept */
static void frame_start(P *p, const char *el, const char **a)
{
    static const char *const kept[10] = {"a:spcBef",  "a:spcAft", "a:buClr",  "a:buClrTx",   "a:buSzPct",
                                         "a:buSzPts", "a:buFont", "a:buChar", "a:buAutoNum", "a:buNone"};
    if (!p->framing) {
        int i = 0;
        while (i < 10 && strcmp(el, kept[i]))
            i++;
        if (i == 10) return;
    }
    p->framing++;
    buf_f(&p->frame, "<%.40s", el);
    for (int k = 0; a[k]; k += 2) {
        if (strchr(a[k], ':')) continue;
        buf_f(&p->frame, " %.40s=\"", a[k]);
        buf_esc(&p->frame, a[k + 1], strlen(a[k + 1]));
        buf_s(&p->frame, "\"");
    }
    buf_s(&p->frame, ">");
}

static void frame_keep(P *p, SPara *s)
{
    if (!s || (!p->have_margin && !p->frame.n) || p->frame.n > 1500) return;
    const char *xml = p->frame.n ? (const char *)p->frame.b : "";
    int i = 0;
    while (i < npfmt && !(pfmts[i].bullet == s->bullet && pfmts[i].level == s->level && pfmts[i].margin == p->margin &&
                          pfmts[i].hang == p->hang && !strcmp(pfmts[i].xml, xml)))
        i++;
    if (i == npfmt) {
        if (npfmt >= MAXFRAME || !(pfmts[i].xml = strdup(xml))) return;
        pfmts[i].bullet = s->bullet;
        pfmts[i].level = s->level;
        pfmts[i].margin = p->margin;
        pfmts[i].hang = p->hang;
        npfmt++;
    }
    s->frame = i + 1;
}

static void run_end(P *p, const char *el)
{
    if (p->hide) {
        p->hide--;
        return;
    }
    if (!p->in_run) return;
    p->in_run--;
    if (!strcmp(el, "a:t")) p->run_t = 0;
    buf_f(&p->runs, "</%.40s>", el);
}

/* the value of an attribute within [from, to), 0 when it is not there */
static int run_attr(const char *from, const char *to, const char *name, char *out, int cap)
{
    const char *v = strstr(from, name);
    if (!v || v >= to) return 0;
    v += strlen(name);
    int n = 0;
    while (v < to && *v != '"' && n < cap - 1)
        out[n++] = *v++;
    out[n] = 0;
    return 1;
}

/* a theme colour as the colour it is, ready to be made lighter or darker */
static u32 clr_solid(u32 c, const char *which)
{
    if (c != COLOR_ACCENT && c != COLOR_AUTO) return c;
    if (c == COLOR_ACCENT) return have_clr ? file_clr[4] : THEMES[DK.theme].accent[0];
    return have_clr && which ? file_clr[which[strlen(which) - 1] == '2' ? 2 : 0] : 0;
}

/* one of the elements inside a colour that changes its shade */
static u32 clr_tone(u32 c, const char *el, double by)
{
    if (by < 0 || by > 10) return c;
    return !strcmp(el, "lumOff") ? shaded(c, 1, by) : !strcmp(el, "tint") ? shaded(c, by, 1 - by) : shaded(c, by, 0);
}

/* the colour a <a:solidFill> written in a run gives its words */
static u32 run_colour(const char *fill, u32 was)
{
    static const char *const mods[] = {"lumMod", "lumOff", "tint", "shade"};
    const char *at = fill + strlen("<a:solidFill>");
    const char *el = !strncmp(at, "<a:srgbClr val=\"", 16)     ? "srgbClr"
                     : !strncmp(at, "<a:schemeClr val=\"", 18) ? "schemeClr"
                                                               : NULL;
    const char *end = strstr(at, "</a:solidFill>");
    if (!el || !end) return was;
    char val[16];
    at = strchr(at, '"') + 1;
    int n = 0;
    while (at + n < end && at[n] != '"' && n < 15)
        val[n] = at[n], n++;
    val[n] = 0;
    const char *attrs[] = {"val", val, NULL};
    u32 c = parse_clr(el, attrs);
    for (at += n; (at = strstr(at, "<a:")) != NULL && at < end; at += 3)
        for (int i = 0; i < 4; i++) {
            size_t len = strlen(mods[i]);
            if (strncmp(at + 3, mods[i], len) || strncmp(at + 3 + len, " val=\"", 6)) continue;
            c = clr_tone(clr_solid(c, !strcmp(el, "schemeClr") ? val : NULL), mods[i], atoi(at + len + 9) / 100000.0);
        }
    return c;
}

static int read_runs(const char *xml, int len, u32 color, SRun *out, int max)
{
    int n = 0, at = 0;
    const char *p = xml;
    while (*p) {
        if (!strncmp(p, "<a:br", 5)) {
            at++;
            p += 5;
            continue;
        }
        if (strncmp(p, "<a:r>", 5) && strncmp(p, "<a:r ", 5) && strncmp(p, "<a:fld", 6)) {
            p++;
            continue;
        }
        const char *end = strstr(p, p[3] == 'f' ? "</a:fld>" : "</a:r>"), *t = strstr(p, "<a:t>");
        if (!end || !t || t > end || n >= max) return 0;
        const char *close = strstr(t, "</a:t>");
        if (!close || close > end) return 0;
        SRun *r = &out[n];
        r->flags = 0;
        r->color = color;
        r->mark = COLOR_NONE;
        const char *pr = strstr(p, "<a:rPr"), *stop = pr ? strstr(pr, "</a:rPr>") : NULL;
        if (pr && stop && stop < end) {
            const char *open = strchr(pr, '>');
            char v[16];
            if (run_attr(pr, open, " b=\"", v, sizeof v) && (v[0] == '1' || v[0] == 't')) r->flags |= F_B;
            if (run_attr(pr, open, " i=\"", v, sizeof v) && (v[0] == '1' || v[0] == 't')) r->flags |= F_I;
            if (run_attr(pr, open, " u=\"", v, sizeof v) && strcmp(v, "none")) r->flags |= F_U;
            if (run_attr(pr, open, " strike=\"", v, sizeof v) && strcmp(v, "noStrike")) r->flags |= F_S;
            const char *line = strstr(open, "<a:ln"), *fill = strstr(open, "<a:solidFill>");
            if (fill && line && line < fill) { /* an outline's colour is not the words' */
                const char *after = strstr(line, "</a:ln>");
                fill = after ? strstr(after, "<a:solidFill>") : NULL;
            }
            if (fill && fill < stop) r->color = run_colour(fill, r->color);
            const char *hl = strstr(open, "<a:highlight>"), *done = hl ? strstr(hl, "</a:highlight>") : NULL;
            if (done && done < stop) { /* read as a filling would be, which is how the colour inside is written */
                char as[200];
                int inner = (int)(done - hl) - 13;
                if (inner > 0 && inner < 150) {
                    snprintf(as, sizeof as, "<a:solidFill>%.*s</a:solidFill>", inner, hl + 13);
                    r->mark = run_colour(as, COLOR_NONE);
                }
            }
        }
        int took = 0;
        for (const char *q = t + 5; q < close; took++) {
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
        p = end;
    }
    return at == len ? n : 0;
}

/* the runs as read, 0 when they cannot be made out */
static int rich_read(int i, u32 color)
{
    if (!rich[i].nruns) {
        SRun got[MAXRUNS];
        int k = read_runs(rich[i].xml, (int)strlen(rich[i].plain), color, got, MAXRUNS);
        rich[i].runs = k ? malloc(k * sizeof *got) : NULL;
        if (rich[i].runs) memcpy(rich[i].runs, got, k * sizeof *got);
        rich[i].nruns = rich[i].runs ? k : -1;
    }
    return rich[i].nruns > 0 ? rich[i].nruns : 0;
}


/* work out the runs of an edited paragraph, keeping the answer until its words change again */
static void rich_follow(int i, const char *now, u32 color)
{
    int nn = (int)strlen(now), nw = (int)strlen(rich[i].plain), nr = rich_read(i, color);
    u32 key = mix(2166136261u, now, nn) | 1;
    if (rich[i].now == key) return;
    rich[i].now = key;
    free(rich[i].now_runs);
    free(rich[i].now_xml);
    rich[i].now_runs = NULL, rich[i].now_xml = NULL, rich[i].nnow = 0;
    if (!nr || !nn || strstr(rich[i].xml, "<a:fld")) return; /* a field's words are not ours to change */
    /* where each run's opening is in the XML, up to and counting its <a:t> */
    const char *open[MAXRUNS];
    int len[MAXRUNS], k = 0;
    for (const char *p = rich[i].xml; k < nr && (p = strstr(p, "<a:r")) != NULL; p++) {
        if (p[4] != '>' && p[4] != ' ') continue; /* <a:rPr */
        const char *t = strstr(p, "<a:t>");
        if (!t) return;
        open[k] = p;
        len[k++] = (int)(t + 5 - p);
    }
    int *map = k == nr ? matched(rich[i].plain, nw, now, nn) : NULL;
    if (!map) return;
    SRun out[MAXRUNS];
    Buf x = {0};
    int n = 0, src = 0;
    for (int at = 0, start = 0; at <= nn; at++) {
        int mine = src;
        if (at < nn && now[at] != '\n' && ((u8)now[at] & 0xC0) != 0x80 && map[at] >= 0)
            for (int r = 0; r < nr; r++)
                if (map[at] >= rich[i].runs[r].start && map[at] < rich[i].runs[r].start + rich[i].runs[r].len) mine = r;
        int brk = at == nn || now[at] == '\n';
        if (at > start && (brk || mine != src)) { /* a stretch in one format has ended */
            if (n >= MAXRUNS) {
                n = 0;
                break;
            }
            out[n] = rich[i].runs[src];
            out[n].start = start;
            out[n].len = at - start;
            n++;
            buf_put(&x, open[src], len[src]);
            buf_esc(&x, now + start, at - start);
            buf_s(&x, "</a:t></a:r>");
            start = at;
        }
        src = mine;
        if (at < nn && now[at] == '\n') {
            buf_s(&x, "<a:br></a:br>");
            start = at + 1;
        }
    }
    free(map);
    if (n && x.b) {
        rich[i].now_runs = malloc(n * sizeof *out);
        if (rich[i].now_runs) {
            memcpy(rich[i].now_runs, out, n * sizeof *out);
            rich[i].now_xml = (char *)x.b;
            rich[i].nnow = n;
            return;
        }
    }
    free(x.b);
}

/* the entry of a paragraph whose format is still the one read, -1 if it has none */
static int rich_of(const SPara *s)
{
    return s->rich && s->rich <= nrich && s->s && rich[s->rich - 1].look == para_look(s) ? s->rich - 1 : -1;
}

const SRun *deck_runs(const SPara *s, int *n)
{
    *n = 0;
    int i = rich_of(s);
    if (i < 0) return NULL;
    if (!strcmp(rich[i].plain, s->s)) {
        *n = rich_read(i, s->color);
        return *n ? rich[i].runs : NULL;
    }
    rich_follow(i, s->s, s->color);
    *n = rich[i].nnow;
    return rich[i].now_runs;
}

/* at the end of a paragraph: keep its runs if they say the same words it ended up with */
static void run_keep(P *p, SPara *s)
{
    if (!s || !s->s || p->bad_run || !p->styled || nrich >= MAXRICH || p->runs.n <= 0 || p->runs.n > 4000) return;
    if (strcmp(s->s, p->words.b ? (char *)p->words.b : "")) return;
    char *x = strdup((char *)p->runs.b), *was = strdup(s->s);
    if (!x || !was) {
        free(x);
        free(was);
        return;
    }
    memset(&rich[nrich], 0, sizeof rich[nrich]);
    rich[nrich].xml = x;
    rich[nrich].plain = was;
    rich[nrich].look = para_look(s);
    s->rich = ++nrich;
}

/* one element of what is kept as written; theme colours go in as the colours they are in this file */
static void raw_tag(Buf *b, const char *el, const char **a)
{
    u32 c = 0;
    const char *which = !strcmp(el, "schemeClr") ? attr(a, "val") : NULL;
    if (which && have_clr && strcmp(which, "phClr")) {
        c = clr_solid(parse_clr(el, a), which);
        if (!strcmp(which, "bg1") || !strcmp(which, "lt1")) c = 0xFFFFFF;
        buf_f(b, "<a:srgbClr val=\"%06X\">", (unsigned)(c & 0xFFFFFF));
        return;
    }
    buf_f(b, "<a:%.40s", el);
    for (int k = 0; a[k]; k += 2) {
        if (strchr(a[k], ':')) continue;
        buf_f(b, " %.40s=\"", a[k]);
        buf_esc(b, a[k + 1], strlen(a[k + 1]));
        buf_s(b, "\"");
    }
    buf_s(b, ">");
}

static void sl_start(void *ud, const char *el0, const char **a)
{
    P *p = ud;
    const char *el = local(el0);
    Obj *o = cur(p);
    if (p->skip) {
        p->skip++;
        return;
    }
    if (!p->raw_depth && p->in_spPr && !p->in_ln && !p->in_tcpr && !p->in_rPr && o &&
        (!strcmp(el, "gradFill") || !strcmp(el, "pattFill") || !strcmp(el, "custGeom") || !strcmp(el, "effectLst") ||
         !strcmp(el, "sp3d") || !strcmp(el, "scene3d"))) {
        p->raw.n = 0, p->raw.bad = 0;
        p->raw_coloured = strcmp(el, "gradFill") && strcmp(el, "pattFill"); /* a filling's first colour stands for it */
        raw_tag(&p->raw, el, a);
        p->raw_depth = 1;
        p->raw_shading = !strcmp(el, "gradFill");
        if (p->raw_shading) o->nmid = 0, p->stop_at = 0;
        if (!strcmp(el, "effectLst")) o->glow = 0, p->in_glow = 0;
        if (p->raw_shading) o->shade_way = 2; /* one with no line of its own is shown top to bottom */
        return;
    }
    if (p->raw_depth) {
        raw_tag(&p->raw, el, a);
        p->raw_depth++;
        if (o && p->raw_shading) { /* the last colour is where the shading ends, "lin" says which way */
            if (!strcmp(el, "gs")) {
                const char *v = attr(a, "pos");
                p->stop_at = v ? atoi(v) / 1000 : 0;
            }
            if (!strcmp(el, "srgbClr") || !strcmp(el, "schemeClr")) {
                o->shade_to = parse_clr(el, a);
                if (p->stop_at > 0 && p->stop_at < 100 && o->nmid < 4)
                    o->mid_at[o->nmid] = (u8)p->stop_at, o->mid[o->nmid++] = o->shade_to;
            }
            if (!strcmp(el, "lin")) {
                const char *v = attr(a, "ang");
                int deg = v ? atoi(v) / 60000 : 0;
                o->shade_way = (u8)(1 + (deg % 360 + 360 + 45) % 360 / 90);
            }
        }
        if (o && !strcmp(el, "glow") && !p->raw_shading) {
            const char *v = attr(a, "rad");
            long r = v ? atol(v) / 12700 : 0;
            o->glow = (u8)(r < 0 ? 0 : r > 60 ? 60 : r);
            p->in_glow = 1;
        }
        if (o && p->in_glow && (!strcmp(el, "srgbClr") || !strcmp(el, "schemeClr")))
            o->glow_c = parse_clr(el, a), p->in_glow = 0;
        if (o && !strcmp(el, "outerShdw")) o->shadow = 1; /* the one effect that is drawn here */
        if (o && !p->raw_coloured && (!strcmp(el, "srgbClr") || !strcmp(el, "schemeClr"))) {
            o->fill = o->clearfill = parse_clr(el, a), o->clear = 0;
            p->raw_coloured = 1;
        }
        return;
    }
    if (p->in_p && !p->math_depth) run_start(p, el0, a);
    if (p->in_pPr && !p->math_depth) frame_start(p, el0, a);
    if (!strcmp(el, "Choice")) {
        p->alt_objs = p->sl ? p->sl->n : 0;
        p->alt_math = 0;
        return;
    }
    if (!strcmp(el, "Fallback") && (p->alt_math || (p->sl && p->sl->n > p->alt_objs))) {
        p->skip = 1;
        return;
    }
    if (!strncmp(el0, "m:", 2)) {
        p->alt_math = 1;
        math_part(p, el0, 1);
        if (strcmp(el0, "m:t")) return; /* m:t is read like any other text */
    }
    if (!strcmp(el, "graphicFrame")) {
        p->skip = 1;
        deck_dropped++;
        if (nframes < MAXFRAMES) {
            frame_grp[nframes] = p->ngrp ? p->groups : 0;
            frame_at[nframes++] = p->sl ? p->sl->n : 0;
        }
        return;
    }
    if (!strcmp(el, "bg")) {
        p->in_bg = 1;
        return;
    }
    if (!strcmp(el, "grpSp")) {
        if (!p->ngrp) p->groups++;
        if (p->ngrp < 8) {
            p->grp[p->ngrp + 1] = p->grp[p->ngrp];
            p->ngrp++;
        }
        return;
    }
    if (!strcmp(el, "grpSpPr")) {
        p->in_gpr = 1;
        p->gx = p->gy = p->gcx = p->gcy = p->gw = p->gh = p->gcw = p->gch = 0;
        return;
    }
    if (p->in_gpr) {
        int size = !strcmp(el, "ext") || !strcmp(el, "chExt"), child = el[0] == 'c';
        if (size || !strcmp(el, "off") || !strcmp(el, "chOff")) {
            const char *x = attr(a, size ? "cx" : "x"), *y = attr(a, size ? "cy" : "y");
            float *to_x = child ? (size ? &p->gcw : &p->gcx) : size ? &p->gw : &p->gx;
            float *to_y = child ? (size ? &p->gch : &p->gcy) : size ? &p->gh : &p->gy;
            if (x) *to_x = emu_pt(x);
            if (y) *to_y = emu_pt(y);
        }
        return;
    }
    if (!strcmp(el, "hlinkClick") && !p->skip && p->sl && p->cur >= 0 && p->cur < p->sl->n) {
        const char *act = attr(a, "action"), *jump = act ? strstr(act, "hlinkshowjump?jump=") : NULL;
        for (int i = 0; jump && i < 5; i++)
            if (!strcmp(jump + 19, JUMPS[i])) p->sl->o[p->cur].link = i + 1;
        const Rel *to = !act && p->rels ? rel_find(p->rels, attr(a, "id")) : NULL;
        size_t tl = to ? strlen(to->type) : 0; /* an address outside the file */
        if (to && tl >= 10 && !strcmp(to->type + tl - 10, "/hyperlink"))
            p->sl->o[p->cur].link = (u8)deck_url_add(to->target);
    }
    if (!strcmp(el, "cNvPr") && !p->skip && p->sl && p->cur >= 0 && p->cur < p->sl->n && !p->sl->o[p->cur].xid) {
        text_copy(p->sl->o[p->cur].alt, sizeof p->sl->o[p->cur].alt, attr(a, "descr"));
        const char *id = attr(a, "id");
        if (id) p->sl->o[p->cur].xid = (u16)atoi(id);
    }
    if (!strcmp(el, "sp") || !strcmp(el, "cxnSp") || !strcmp(el, "pic")) {
        int t = el[0] == 's' ? OB_TEXT : el[0] == 'c' ? OB_LINE : OB_PIC;
        o = slide_add(p->sl, t, 0, 0, NOXF, NOXF);
        if (o && p->ngrp) o->grp = (u16)p->groups; /* groups inside groups count as the outer one */
        if (!o) {
            p->skip = 1;
            return;
        }
        p->cur = p->sl->n - 1;
        o->xid = 0;
        p->kind = t == OB_TEXT ? 1 : t == OB_LINE ? 2 : 3;
        p->rot = 0;
        p->quarter = p->flipH = p->flipV = p->istx = p->arrow = p->geom_line = p->ctr = p->anchor_set = p->drop_obj = 0;
        o->fill = COLOR_NONE;
        o->line = COLOR_NONE;
        o->linew = 1;
        o->valign = VA_TOP;
        return;
    }
    if (!o) {
        return;
    }
    if (!strcmp(el, "cNvSpPr")) {
        const char *v = attr(a, "txBox");
        if (v && v[0] == '1') p->istx = 1;
    } else if (!strcmp(el, "ph")) {
        const char *t = attr(a, "type");
        if (!t || !strcmp(t, "body") || !strcmp(t, "obj"))
            o->ph = PH_BODY;
        else if (!strcmp(t, "title"))
            o->ph = PH_TITLE;
        else if (!strcmp(t, "ctrTitle")) {
            o->ph = PH_TITLE;
            p->ctr = 1;
        } else if (!strcmp(t, "subTitle"))
            o->ph = PH_SUBTITLE;
        else
            p->drop_obj = 1; /* date, footer, slide number */
        o->fill = COLOR_NONE;
    } else if (!strcmp(el, "spPr"))
        p->in_spPr = 1;
    else if (!strcmp(el, "xfrm") && p->in_spPr) {
        const char *v = attr(a, "rot");
        long rot = v ? strtol(v, NULL, 10) : 0;
        p->quarter = rot % 5400000 ? 0 : (int)(rot / 5400000 % 4 + 4) % 4;
        p->rot = (s32)(rot % 21600000);
        v = attr(a, "flipH");
        p->flipH = v && v[0] == '1';
        v = attr(a, "flipV");
        p->flipV = v && v[0] == '1';
    } else if (!strcmp(el, "off") && p->in_spPr) {
        const char *x = attr(a, "x"), *y = attr(a, "y");
        if (x) o->x = emu_pt(x);
        if (y) o->y = emu_pt(y);
    } else if (!strcmp(el, "ext") && p->in_spPr) {
        const char *x = attr(a, "cx"), *y = attr(a, "cy");
        if (x) o->w = emu_pt(x);
        if (y) o->h = emu_pt(y);
    } else if (!strcmp(el, "outerShdw") && p->in_spPr) {
        o->shadow = 1;
    } else if (p->in_geom && !strcmp(el, "gd")) {
        add_tag(p->geom, sizeof p->geom - 30, "a:gd", a, "/>");
    } else if (!strcmp(el, "prstGeom") && p->in_spPr) {
        const char *g = attr(a, "prst");
        p->geom[0] = 0;
        add_tag(p->geom, sizeof p->geom - 30, "a:prstGeom", a, "><a:avLst>");
        p->in_geom = p->geom[0] != 0;
        if (g && o->type != OB_LINE && o->type != OB_PIC && !o->ph) {
            if (!strcmp(g, "roundRect"))
                o->type = OB_RRECT;
            else if (!strcmp(g, "ellipse"))
                o->type = OB_OVAL;
            else if (!strcmp(g, "triangle") || !strcmp(g, "rtTriangle"))
                o->type = OB_TRI;
            else if (!strcmp(g, "rightArrow"))
                o->type = OB_BLOCKARROW;
            else if (!strcmp(g, "chevron"))
                o->type = OB_CHEVRON;
            else if (!strcmp(g, "parallelogram"))
                o->type = OB_PARA;
            else if (!strcmp(g, "plus") || !strcmp(g, "mathPlus"))
                o->type = OB_PLUS;
            else if (!strcmp(g, "heart"))
                o->type = OB_HEART;
            else if (!strcmp(g, "wedgeRectCallout") || !strcmp(g, "wedgeRoundRectCallout"))
                o->type = OB_CALLOUT;
            else if (!strcmp(g, "diamond"))
                o->type = OB_DIAMOND;
            else if (!strcmp(g, "pentagon"))
                o->type = OB_PENTA;
            else if (!strcmp(g, "hexagon"))
                o->type = OB_HEXA;
            else if (!strcmp(g, "star5"))
                o->type = OB_STAR;
            else if (!strcmp(g, "line") || !strcmp(g, "straightConnector1"))
                o->type = OB_LINE;
            else if (!strcmp(g, "rect"))
                o->type = p->istx ? OB_TEXT : OB_RECT;
            else
                o->type = OB_RECT;
            if (o->type != OB_TEXT && o->type != OB_LINE) {
                o->fill = COLOR_ACCENT;
                o->line = 0x2F528F;
                o->linew = 1;
                o->valign = VA_MID;
            }
        }
    } else if (!strcmp(el, "noFill") && p->in_spPr) {
        if (p->in_ln)
            o->line = COLOR_NONE;
        else
            o->fill = COLOR_NONE;
    } else if (!strcmp(el, "ln") && p->in_spPr) {
        p->in_ln = 1;
        const char *w = attr(a, "w");
        o->linew = w ? fabsf(emu_pt(w)) : 1;
        if (o->line == COLOR_NONE && o->type != OB_TEXT) o->line = COLOR_ACCENT;
    } else if (!strcmp(el, "prstDash") && p->in_ln) {
        const char *v = attr(a, "val");
        o->dash = !v || !strcmp(v, "solid") ? 0 : strstr(v, "ot") && !strstr(v, "ash") ? 2 : 1;
        if (o && v && strlen(v) < 24 && !strpbrk(v, "<>&\"")) o->dashx = keep_xml(v), o->dash_for = o->dash;
    } else if ((!strcmp(el, "tailEnd") || !strcmp(el, "headEnd")) && p->in_ln) {
        const char *t = attr(a, "type");
        if (t && strcmp(t, "none")) p->arrow = 1;
        char tag[24];
        snprintf(tag, sizeof tag, "a:%s", el);
        add_tag(p->ends, sizeof p->ends, tag, a, "/>");
    } else if (!strcmp(el, "tcPr")) {
        p->in_tcpr = 1;
        const char *v = attr(a, "anchor");
        p->cellv = v ? !strcmp(v, "ctr") ? 1 : !strcmp(v, "b") ? 2 : 0 : 0;
    } else if (p->in_tcpr && !strncmp(el, "ln", 2)) {
        p->in_edge = 1; /* a border, whose colour is not the cell's */
    } else if (!strcmp(el, "highlight") && (p->in_rPr || p->in_end)) {
        p->fctx = 7;
    } else if (!strcmp(el, "solidFill")) {
        p->fctx = p->in_tcpr   ? p->in_edge ? 0 : 6
                  : p->in_rPr  ? 3
                  : p->in_end  ? 3
                  : p->in_ln   ? 2
                  : p->in_bg   ? 5
                  : p->in_spPr ? 1
                               : 0;
    } else if ((!strcmp(el, "srgbClr") || !strcmp(el, "schemeClr")) && p->fctx) {
        u32 c = parse_clr(el, a);
        const char *which = attr(a, "val");
        p->tone = NULL;
        p->tone_of = c;
        if (!strcmp(el, "schemeClr") && which && have_clr && (c == COLOR_ACCENT || c == COLOR_AUTO))
            p->tone_of = file_clr[c == COLOR_ACCENT ? 4 : strstr(which, "2") ? 2 : 0];
        if (p->fctx == 6)
            p->cfill = c, p->filled = 1, p->tone = &p->cfill;
        else if (p->fctx == 1)
            o->fill = o->clearfill = c, o->clear = 0, p->tone = &o->fill;
        else if (p->fctx == 2)
            o->line = c, p->tone = &o->line;
        else if (p->fctx == 7) {
            SPara *s = cur_para(p);
            if (s && !p->p_has_text) s->hl = c, s->lit = 1, p->tone = &s->hl;
        } else if (p->fctx == 3) {
            SPara *s = cur_para(p);
            if (s && !p->p_has_text) s->color = c, p->tone = &s->color;
        }
    } else if (p->tone &&
               (!strcmp(el, "lumMod") || !strcmp(el, "lumOff") || !strcmp(el, "tint") || !strcmp(el, "shade"))) {
        const char *v = attr(a, "val");
        double by = v ? atoi(v) / 100000.0 : 1;
        if (by >= 0 && by <= 10) {
            p->tone_of = !strcmp(el, "lumOff") ? shaded(p->tone_of, 1, by)
                         : !strcmp(el, "tint") ? shaded(p->tone_of, by, 1 - by)
                                               : shaded(p->tone_of, by, 0);
            *p->tone = p->tone_of;
            if (p->fctx == 1 && cur(p)) cur(p)->clearfill = p->tone_of;
        }
    } else if (!strcmp(el, "alpha") && p->fctx == 1) {
        const char *v = attr(a, "val");
        int left = v ? atoi(v) / 1000 : 100;
        o->clear = left < 0 ? 100 : left > 100 ? 0 : 100 - left;
    } else if (!strcmp(el, "txBody"))
        p->in_tx = 1;
    else if (p->in_body_pr && (!strcmp(el, "normAutofit") || !strcmp(el, "spAutoFit") || !strcmp(el, "noAutofit"))) {
        char tag[20];
        snprintf(tag, sizeof tag, "a:%s", el);
        p->fit[0] = 0;
        add_tag(p->fit, sizeof p->fit, tag, a, "/>");
    } else if (!strcmp(el, "bodyPr") && p->in_tx) {
        const char *v = attr(a, "anchor");
        p->body[0] = p->fit[0] = 0;
        p->in_body_pr = 1;
        for (int k = 0; a[k]; k += 2) {
            if (!strcmp(a[k], "anchor") || strchr(a[k], ':') || strpbrk(a[k + 1], "<>&\"")) continue;
            size_t have = strlen(p->body), need = strlen(a[k]) + strlen(a[k + 1]) + 4;
            if (have + need < sizeof p->body) sprintf(p->body + have, " %s=\"%s\"", a[k], a[k + 1]);
        }
        if (v) {
            p->anchor_set = 1;
            o->valign = !strcmp(v, "ctr") ? VA_MID : !strcmp(v, "b") ? VA_BOT : VA_TOP;
        }
    } else if (!strcmp(el, "p") && p->in_tx) {
        p->runs.n = p->words.n = 0;
        p->frame.n = 0;
        if (p->frame.b) p->frame.b[0] = 0;
        p->framing = p->have_margin = 0;
        p->margin = -1;
        p->hang = 0;
        if (p->runs.b) p->runs.b[0] = 0;
        if (p->words.b) p->words.b[0] = 0;
        p->in_run = p->bad_run = p->hide = p->run_t = p->styled = 0;
        SPara *s = obj_add_para(o, "");
        if (s) {
            char *keep = s->s;
            fmt_default_para(s, o->ph);
            if (p->ctr) s->align = AL_C;
            s->s = keep;
        }
        p->has_buNone = p->has_buChar = 0;
        p->in_p = 1;
        p->p_has_text = 0;
    } else if (!strcmp(el, "pPr") && p->in_p) {
        SPara *s = cur_para(p);
        const char *v = attr(a, "algn");
        if (s && v)
            s->align = !strcmp(v, "ctr")                          ? AL_C
                       : !strcmp(v, "r")                          ? AL_R
                       : !strcmp(v, "just") || !strcmp(v, "dist") ? AL_J
                                                                  : AL_L;
        const char *lvl = attr(a, "lvl"), *mar = attr(a, "marL"), *ind = attr(a, "indent");
        int deep = lvl ? atoi(lvl) : 0;
        if (s) s->level = deep >= 0 && deep <= 8 ? deep : 0;
        p->have_margin = mar || ind;
        p->margin = mar ? atoi(mar) : -1;
        p->hang = ind ? atoi(ind) : 0;
        p->in_pPr = 1;
    } else if (!strcmp(el, "lnSpc") && p->in_pPr) {
        p->in_lnSpc = 1;
    } else if (!strcmp(el, "spcPct") && p->in_lnSpc) {
        SPara *s = cur_para(p);
        const char *v = attr(a, "val");
        int t = v ? (atoi(v) + 5000) / 10000 : 10;
        if (s) s->spread = t > 10 && t <= 40 ? t : 0;
    } else if (!strcmp(el, "buNone") && p->in_pPr) {
        SPara *s = cur_para(p);
        if (s) s->bullet = 0;
    } else if (!strcmp(el, "buChar") && p->in_pPr) {
        SPara *s = cur_para(p);
        if (s) s->bullet = 1, s->mark = bullet_mark(attr(a, "char"), p->frame.n ? (const char *)p->frame.b : "");
    } else if (!strcmp(el, "buAutoNum") && p->in_pPr) {
        SPara *s = cur_para(p);
        const char *kind = attr(a, "type"), *start = attr(a, "startAt");
        int from = start ? atoi(start) : 0;
        if (s) s->bullet = 2, s->numbering = numbering_of(kind), s->from = from > 1 && from < 32768 ? from : 0;
    } else if (!strcmp(el, "r") && p->in_p)
        p->in_r = 1;
    else if ((!strcmp(el, "rPr") || !strcmp(el, "endParaRPr")) && p->in_p) {
        p->in_rPr = !strcmp(el, "rPr");
        p->in_end = !p->in_rPr;
        SPara *s = cur_para(p);
        if (s && !p->p_has_text) {
            const char *v = attr(a, "sz");
            if (v) {
                int z = atoi(v) / 50;
                if (z >= 8 && z <= 800) s->size2 = z;
            }
            v = attr(a, "b");
            if (v) s->flags = (s->flags & ~F_B) | (v[0] == '1' ? F_B : 0);
            v = attr(a, "i");
            if (v) s->flags = (s->flags & ~F_I) | (v[0] == '1' ? F_I : 0);
            v = attr(a, "u");
            if (v) s->flags = (s->flags & ~F_U) | (strcmp(v, "none") ? F_U : 0);
            v = attr(a, "strike");
            if (v) s->flags = (s->flags & ~F_S) | (strcmp(v, "noStrike") ? F_S : 0);
        }
    } else if (!strcmp(el, "latin") && (p->in_rPr || p->in_end)) {
        SPara *s = cur_para(p);
        if (s && !p->p_has_text) {
            s->font = font_map(attr(a, "typeface"));
            s->face = deck_face(attr(a, "typeface"));
        }
    } else if (!strcmp(el, "t") && p->in_p)
        p->in_t = 1;
    else if (!strcmp(el, "br") && p->in_p) {
        SPara *s = cur_para(p);
        if (s && s->s) {
            size_t n = strlen(s->s);
            char *ns = realloc(s->s, n + 2);
            if (ns) {
                s->s = ns;
                s->s[n] = '\n';
                s->s[n + 1] = 0;
            }
        }
    } else if (!strcmp(el, "srcRect") && o->type == OB_PIC) {
        static const char *const side[4] = {"l", "t", "r", "b"};
        for (int i = 0; i < 4; i++) {
            const char *v = attr(a, side[i]);
            o->crop[i] = v ? atoi(v) : 0;
        }
    } else if (!strcmp(el, "blip") && o->type == OB_PIC && !p->nopics) {
        const Rel *r = rel_find(p->rels, attr(a, "embed"));
        if (r) {
            char name[300], *dot;
            long n;
            resolve(p->part, r->target, name, sizeof name);
            u8 *d = zip_extract(p->z, p->zn, name, &n);
            if (d && n < 4 * 1024 * 1024) {
                free(o->img);
                o->img = d;
                o->imgn = n;
                dot = strrchr(name, '.');
                snprintf(o->imgext, sizeof o->imgext, "%s", dot ? dot + 1 : "png");
                snprintf(o->label, sizeof o->label, "%.20s", strrchr(name, '/') ? strrchr(name, '/') + 1 : name);
            } else {
                free(d);
                deck_dropped++;
            }
        }
    }
}

static void sl_end(void *ud, const char *el0)
{
    P *p = ud;
    const char *el = local(el0);
    Obj *o = cur(p);
    if (p->skip) {
        p->skip--;
        return;
    }
    if (p->raw_depth) {
        /* a theme colour was put in as the colour itself */
        buf_f(&p->raw, "</a:%.40s>", !strcmp(el, "schemeClr") && have_clr ? "srgbClr" : el);
        if (!--p->raw_depth && o && !p->raw.bad && p->raw.n > 0 && p->raw.n < 8000) {
            if (!strcmp(el, "custGeom"))
                o->geom = keep_xml((char *)p->raw.b), o->geom_for = o->type;
            else if (!strcmp(el, "effectLst")) /* a list of one plain shadow is the app's own to write */
                o->effects = keep_xml((char *)p->raw.b);
            else if (!strcmp(el, "sp3d") || !strcmp(el, "scene3d")) { /* the two go side by side, scene first */
                char both[1200];
                snprintf(both, sizeof both, "%s%s", o->depth && o->depth <= nkept ? kept_xml[o->depth - 1] : "",
                         (char *)p->raw.b);
                if (strlen(both) < sizeof both - 1) o->depth = keep_xml(both);
            } else
                o->paint = keep_xml((char *)p->raw.b), o->paint_for = o->fill;
        }
        return;
    }
    if (!strncmp(el0, "m:", 2)) {
        math_part(p, el0, 0);
        if (strcmp(el0, "m:t")) return;
    }
    if (p->in_p && !p->math_depth) run_end(p, el0);
    if (p->framing && !p->math_depth) {
        p->framing--;
        buf_f(&p->frame, "</%.40s>", el0);
    }
    if (!strcmp(el, "bg"))
        p->in_bg = 0;
    else if (!strcmp(el, "srgbClr") || !strcmp(el, "schemeClr"))
        p->tone = NULL; /* the shades that change a colour are all inside it */
    else if (!strcmp(el, "solidFill"))
        p->fctx = 0;
    else if (!strcmp(el, "tcPr"))
        p->in_tcpr = 0;
    else if (p->in_tcpr && !strncmp(el, "ln", 2))
        p->in_edge = 0;
    else if (!strcmp(el, "prstGeom") && p->in_geom) {
        p->in_geom = 0;
        strcat(p->geom, "</a:avLst></a:prstGeom>");
    } else if (!strcmp(el, "bodyPr"))
        p->in_body_pr = 0;
    else if (!strcmp(el, "spPr")) {
        p->in_spPr = 0;
        p->in_ln = 0;
    } else if (!strcmp(el, "ln"))
        p->in_ln = 0;
    else if (!strcmp(el, "txBody"))
        p->in_tx = 0;
    else if (!strcmp(el, "highlight"))
        p->fctx = 0;
    else if (!strcmp(el, "lnSpc"))
        p->in_lnSpc = 0;
    else if (!strcmp(el, "pPr"))
        p->in_pPr = 0;
    else if (!strcmp(el, "rPr"))
        p->in_rPr = 0;
    else if (!strcmp(el, "endParaRPr"))
        p->in_end = 0;
    else if (!strcmp(el, "t"))
        p->in_t = 0;
    else if (!strcmp(el, "r"))
        p->in_r = 0;
    else if (!strcmp(el, "p") && p->in_p) {
        run_keep(p, cur_para(p));
        frame_keep(p, cur_para(p));
        p->in_p = 0;
    } else if (!strcmp(el, "grpSp")) {
        if (p->ngrp) p->ngrp--;
    } else if (!strcmp(el, "grpSpPr")) {
        p->in_gpr = 0;
        if (p->ngrp) { /* child space to the group's place, then on through the groups around it */
            float kx = p->gcw > 0 && p->gw > 0 ? p->gw / p->gcw : 1;
            float ky = p->gch > 0 && p->gh > 0 ? p->gh / p->gch : 1;
            float psx = p->grp[p->ngrp - 1].sx, psy = p->grp[p->ngrp - 1].sy;
            p->grp[p->ngrp].sx = psx * kx;
            p->grp[p->ngrp].sy = psy * ky;
            p->grp[p->ngrp].tx = p->grp[p->ngrp - 1].tx + psx * (p->gx - p->gcx * kx);
            p->grp[p->ngrp].ty = p->grp[p->ngrp - 1].ty + psy * (p->gy - p->gcy * ky);
        }
    } else if ((!strcmp(el, "sp") || !strcmp(el, "cxnSp") || !strcmp(el, "pic")) && o) {
        if (p->drop_obj) {
            slide_del_obj(p->sl, p->cur);
            p->geom[0] = p->body[0] = p->fit[0] = p->ends[0] = 0;
        } else {
            if (!p->in_geom && p->geom[0]) o->geom = keep_xml(p->geom); /* a drawn outline was kept already */
            o->geom_for = o->type;
            o->effects_shadow = o->shadow;
            if (p->ends[0]) o->ends = keep_xml(p->ends), o->ends_for = o->type, p->ends[0] = 0;
            if (p->body[0] || p->fit[0]) { /* two parts, split at a mark neither can hold */
                char both[400];
                snprintf(both, sizeof both, "%s|%s", p->body, p->fit);
                o->body = keep_xml(both);
            }
            p->geom[0] = p->body[0] = p->fit[0] = p->ends[0] = 0;
            if (p->ngrp && o->w > NOXF / 2 && o->h > NOXF / 2) {
                o->x = o->x * p->grp[p->ngrp].sx + p->grp[p->ngrp].tx;
                o->y = o->y * p->grp[p->ngrp].sy + p->grp[p->ngrp].ty;
                o->w *= p->grp[p->ngrp].sx;
                o->h *= p->grp[p->ngrp].sy;
            }
            if (!(o->type == OB_PIC && p->quarter)) o->rot = p->rot;
            if (o->type == OB_PIC && p->quarter && o->w > NOXF / 2 && o->h > NOXF / 2) {
                o->turn = p->quarter;
                if (o->turn & 1) { /* the file gives the box before turning, about the same middle */
                    float cx = o->x + o->w / 2, cy = o->y + o->h / 2, side = o->w;
                    o->w = o->h, o->h = side;
                    o->x = cx - o->w / 2, o->y = cy - o->h / 2;
                }
            }
            if (o->type == OB_LINE && p->arrow) o->type = OB_ARROW;
            o->ends_for = o->type; /* settled only now whether it is a line or an arrow */
            if (o->type != OB_LINE && o->type != OB_ARROW && o->type != OB_PIC)
                o->flip = (p->flipH ? 1 : 0) | (p->flipV ? 2 : 0);
            if (o->type == OB_LINE || o->type == OB_ARROW) {
                if (o->w > NOXF / 2 && o->h > NOXF / 2) {
                    if (p->flipH) {
                        o->x += o->w;
                        o->w = -o->w;
                    }
                    if (p->flipV) {
                        o->y += o->h;
                        o->h = -o->h;
                    }
                }
                if (o->line == COLOR_NONE) o->line = COLOR_ACCENT;
            }
            if (o->type == OB_TEXT && !o->ph && !p->istx && o->fill == COLOR_NONE && o->line == COLOR_NONE) {
            }
            if (o->ph && !p->anchor_set) o->valign = o->ph == PH_TITLE ? VA_MID : VA_TOP;
            if (o->ph == PH_BODY && o->np) { /* body placeholders default to bullets unless told otherwise */
            }
            /* a plain shape with no ph: fill default only if spPr gave none */
        }
        p->cur = -1;
        p->kind = 0;
        p->in_spPr = p->in_ln = p->in_tx = p->in_p = 0;
    }
}

static void sl_chars(void *ud, const char *s, int n)
{
    P *p = ud;
    if (p->skip) return;
    if (p->run_t && !p->hide) {
        buf_esc(&p->runs, s, n);
        buf_put(&p->words, s, n);
    }
    if (!p->in_t) return;
    SPara *sp = cur_para(p);
    if (!sp) return;
    size_t l = strlen(sp->s);
    char *ns = realloc(sp->s, l + n + 1);
    if (!ns) return;
    memcpy(ns + l, s, n);
    ns[l + n] = 0;
    sp->s = ns;
    p->p_has_text = 1;
}

static int parse_slide(const u8 *z, long zn, const char *part, Slide *out, int nopics)
{
    long n;
    u8 *x = zip_extract(z, zn, part, &n);
    if (!x) return 0;
    Rels rl;
    load_rels(z, zn, part, &rl);
    P p;
    memset(&p, 0, sizeof p);
    p.grp[0].sx = p.grp[0].sy = 1;
    p.sl = out;
    p.z = z;
    p.zn = zn;
    p.rels = &rl;
    p.part = part;
    p.nopics = nopics;
    p.cur = -1;
    nframes = 0;
    int ok = parse_xml(x, n, sl_start, sl_end, sl_chars, &p);
    free(x);
    free(p.runs.b);
    free(p.words.b);
    free(p.raw.b);
    rels_free(&rl);
    return ok;
}

/* background color needs the bg element handled: parse separately */
typedef struct {
    u32 bg;
    int in_bg, found, grad;
    u32 tone_of; /* a theme colour just read, which shades may change */
    int toning;
} BgP;
static void bg_start(void *ud, const char *el0, const char **a)
{
    BgP *b = ud;
    const char *el = local(el0);
    if (!strcmp(el, "bg"))
        b->in_bg = 1;
    else if (b->in_bg && !strcmp(el, "gradFill"))
        b->grad = 1;
    else if (b->in_bg && !b->found && b->grad && !strcmp(el, "schemeClr"))
        b->found = 2; /* starts from the theme's own background */
    else if (b->in_bg && !b->found && !b->grad && !strcmp(el, "schemeClr")) {
        const char *v = attr(a, "val");
        u32 c = parse_clr(el, a);
        b->toning = 1;
        b->tone_of = clr_solid(c, v);
        /* the plain theme background stays the theme's, so that another theme still changes it */
        if (v && strcmp(v, "bg1") && strcmp(v, "lt1") && c != COLOR_AUTO)
            b->bg = b->tone_of, b->found = 1;
        else if (v && (!strcmp(v, "bg1") || !strcmp(v, "lt1")))
            b->tone_of = 0xFFFFFF;
    } else if (b->toning &&
               (!strcmp(el, "lumMod") || !strcmp(el, "lumOff") || !strcmp(el, "tint") || !strcmp(el, "shade"))) {
        const char *v = attr(a, "val");
        b->tone_of = clr_tone(b->tone_of, el, v ? atoi(v) / 100000.0 : 1);
        b->bg = b->tone_of, b->found = 1;
    } else if (b->in_bg && !b->found && (!strcmp(el, "srgbClr"))) {
        const char *v = attr(a, "val");
        if (v) {
            b->bg = strtoul(v, NULL, 16);
            b->found = 1;
        }
    }
}
static void bg_end(void *ud, const char *el0)
{
    BgP *b = ud;
    if (!strcmp(local(el0), "bg")) b->in_bg = 0;
    if (!strcmp(local(el0), "schemeClr")) b->toning = 0;
}

/* ============================================================== load */
typedef struct {
    char path[200];
    Slide *s;
} LayCache;

static Slide *get_cached(const u8 *z, long zn, LayCache *c, int *nc, const char *path)
{
    for (int i = 0; i < *nc; i++)
        if (!strcmp(c[i].path, path)) return c[i].s;
    if (*nc >= 12) return NULL;
    Slide *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->bg = COLOR_NONE;
    int before = deck_dropped;
    parse_slide(z, zn, path, s, 1);
    deck_dropped = before;
    snprintf(c[*nc].path, sizeof c[*nc].path, "%s", path);
    c[*nc].s = s;
    (*nc)++;
    return s;
}

static Obj *find_ph(Slide *s, int ph, int idx_hint)
{
    (void)idx_hint;
    if (!s) return NULL;
    for (int i = 0; i < s->n; i++)
        if (s->o[i].ph == ph && s->o[i].w > NOXF / 2) return &s->o[i];
    return NULL;
}

static void free_slide_raw(Slide *s)
{
    if (!s) return;
    for (int i = 0; i < s->n; i++)
        obj_free(&s->o[i]);
    free(s->o);
    free(s);
}

typedef struct {
    float w, h;
    char ids[200][24];
    int n, dropped;
    long num[200]; /* each slide's own number, which sections go by */
    char sect[48]; /* a section whose first slide has not been seen yet */
    long first[64];
    char name[64][48];
    int nsect;
} PInfo;
static void pinfo_start(void *ud, const char *el0, const char **a)
{
    PInfo *info = ud;
    const char *el = local(el0);
    if (!strcmp(el, "sldSz")) {
        const char *x = attr(a, "cx"), *y = attr(a, "cy");
        if (x) info->w = emu_pt(x);
        if (y) info->h = emu_pt(y);
    } else if (!strcmp(el, "section")) {
        const char *v = attr(a, "name");
        snprintf(info->sect, sizeof info->sect, "%s", v && *v ? v : "Section");
    } else if (!strcmp(el, "sldId")) {
        const char *rid = NULL;
        for (const char **q = a; q[0]; q += 2) {
            const char *c = strrchr(q[0], ':');
            if (c && !strcmp(c + 1, "id")) rid = q[1];
        }
        const char *num = NULL;
        for (const char **q = a; q[0]; q += 2)
            if (!strcmp(q[0], "id")) num = q[1];
        if (!rid) { /* the list inside a section: its first names where the section starts */
            if (info->sect[0] && num && info->nsect < 64) {
                info->first[info->nsect] = atol(num);
                memcpy(info->name[info->nsect++], info->sect, sizeof info->sect);
                info->sect[0] = 0;
            }
        } else if (info->n >= 200)
            info->dropped++;
        else {
            info->num[info->n] = num ? atol(num) : 0;
            snprintf(info->ids[info->n++], 24, "%s", rid);
        }
    }
}

static const char *find_in(const char *s, const char *end, const char *what)
{
    size_t n = strlen(what);
    for (; s + n <= end; s++)
        if (!memcmp(s, what, n)) return s;
    return NULL;
}

static long num_after(const char *at, const char *end, const char *key)
{
    const char *v = find_in(at, end, key);
    return v ? atol(v + strlen(key)) : 0;
}

/* One cell, read as any text is; several paragraphs become lines of one, in the first one's format. */
static void read_cell(Obj *table, const char *tc, long n)
{
    Slide tmp;
    memset(&tmp, 0, sizeof tmp);
    P p;
    memset(&p, 0, sizeof p);
    p.grp[0].sx = p.grp[0].sy = 1;
    p.sl = &tmp;
    p.cur = 0;
    Obj *c = slide_add(&tmp, OB_TEXT, 0, 0, 0, 0);
    if (c && tc) parse_xml((const u8 *)tc, n, sl_start, sl_end, sl_chars, &p);
    SPara *cell = obj_add_para(table, "");
    if (cell && c && c->np) {
        free(cell->s);
        *cell = c->p[0];
        c->p[0].s = NULL;
        for (int i = 1; i < c->np; i++) {
            const char *more = c->p[i].s ? c->p[i].s : "";
            size_t have = cell->s ? strlen(cell->s) : 0;
            char *joined = realloc(cell->s, have + strlen(more) + 2);
            if (!joined) break;
            joined[have] = '\n';
            strcpy(joined + have + 1, more);
            cell->s = joined;
        }
        size_t len = cell->s ? strlen(cell->s) : 0;
        while (len && cell->s[len - 1] == '\n')
            cell->s[--len] = 0;
    }
    if (cell) cell->filled = p.filled, cell->cfill = p.cfill, cell->cellv = p.cellv;
    if (c) obj_free(c);
    free(tmp.o);
}

/* tables are read from the text of the part: the element parser skips graphic frames */
/* A table's widths or heights as parts of 30000. Rounding the running total, not each one, makes the parts
 * add up exactly, so that saving and opening again gives the same ones. */
static void table_shares(u16 *out, int n, const char *tbl, const char *stop, const char *tag, const char *name)
{
    double size[30], all = 0, before = 0;
    const char *at = tbl;
    for (int k = 0; k < n; k++) {
        at = at ? find_in(at, stop, tag) : NULL;
        long v = at ? num_after(at, stop, name) : 0;
        size[k] = v > 0 ? v : 0;
        all += size[k];
        if (at) at++;
    }
    long last = 0;
    for (int k = 0; all > 0 && k < n; k++) {
        before += size[k];
        long to = (long)(before * 30000 / all + 0.5);
        out[k] = (u16)(to - last);
        last = to;
    }
}

static void read_tables(Slide *s, const char *sx, long n)
{
    const char *end = sx + n, *g = sx;
    int frame = 0, placed = 0; /* frames passed, and tables already put back among the shapes */
    for (; (g = find_in(g, end, "<p:graphicFrame")); frame++) {
        const char *stop = find_in(g, end, "</p:graphicFrame>");
        if (!stop) return;
        const char *tbl = find_in(g, stop, "<a:tbl>");
        if (!tbl) tbl = find_in(g, stop, "<a:tbl ");
        if (!tbl) {
            g = stop;
            continue;
        }
        int cols = 0, rows = 0;
        for (const char *c = tbl; (c = find_in(c, stop, "<a:gridCol")); c++)
            cols++;
        for (const char *c = tbl; (c = find_in(c, stop, "<a:tr ")); c++)
            rows++;
        if (cols < 1 || rows < 1 || cols > 12 || rows > 30) {
            g = stop;
            continue;
        }
        Obj *o =
            slide_add(s, OB_TABLE, num_after(g, tbl, "<a:off x=\"") / (float)EMU,
                      num_after(find_in(g, tbl, "<a:off ") ? find_in(g, tbl, "<a:off ") : g, tbl, " y=\"") / (float)EMU,
                      num_after(g, tbl, "<a:ext cx=\"") / (float)EMU, num_after(g, tbl, " cy=\"") / (float)EMU);
        if (!o) return;
        o->rows = rows;
        o->cols = cols;
        if (frame < nframes) o->grp = (u16)frame_grp[frame];
        o->xid = (u16)num_after(g, tbl, "<p:cNvPr id=\"");
        table_shares(o->tcw, cols, tbl, stop, "<a:gridCol ", " w=\"");
        table_shares(o->trh, rows, tbl, stop, "<a:tr ", " h=\"");
        const char *c = tbl;
        for (int i = 0; i < rows * cols; i++) {
            const char *tc = c ? find_in(c, stop, "<a:tc") : NULL;
            while (tc && tc[5] != '>' && tc[5] != ' ') /* not <a:tcPr> or <a:tcW> */
                tc = find_in(tc + 5, stop, "<a:tc");
            const char *te = tc ? find_in(tc, stop, "</a:tc>") : NULL;
            const char *gt = te ? find_in(tc, te, ">") : NULL;
            if (gt && (find_in(tc, gt + 1, " hMerge=\"1\"") || find_in(tc, gt + 1, " hMerge=\"true\"")) && i % cols)
                o->joinl[i / cols] |= 1u << (i % cols);
            if (gt && (find_in(tc, gt + 1, " vMerge=\"1\"") || find_in(tc, gt + 1, " vMerge=\"true\"")) && i >= cols)
                o->joinu[i / cols] |= 1u << (i % cols);
            read_cell(o, te ? tc : NULL, te ? te + 7 - tc : 0);
            c = te;
        }
        if (deck_dropped) deck_dropped--;
        if (frame < nframes && frame_at[frame] + placed < s->n - 1) { /* it was added on top: move it down */
            int to = frame_at[frame] + placed;
            Obj moved = s->o[s->n - 1];
            memmove(&s->o[to + 1], &s->o[to], (s->n - 1 - to) * sizeof(Obj));
            s->o[to] = moved;
        }
        placed++;
        g = stop;
    }
}

/* Animations are far richer in a file than here, so a slide's are kept as written. They go back that way as long as
 * what appears on a click has not been changed. Anything that names another part of the file, or a space of names
 * that is not declared in what is written, cannot be kept */
static void keep_timing(Slide *s, const char *tm, const char *end)
{
    const char *stop = tm ? find_in(tm, end, "</p:timing>") : NULL;
    if (!stop || stop - tm > 100000) return;
    size_t n = stop - tm + 11;
    for (const char *c = tm; c < tm + n; c++)
        if (*c == '<') {
            const char *name = c + 1 + (c[1] == '/');
            if (strncmp(name, "p:", 2) && strncmp(name, "a:", 2)) return;
        }
    char *x = malloc(n + 1);
    if (!x) return;
    memcpy(x, tm, n), x[n] = 0;
    if (!strstr(x, " r:")) s->timing = keep_xml(x);
    free(x);
    for (int i = 0; i < s->n; i++)
        s->o[i].anim0 = s->o[i].anim;
}

/* hidden slides and appear-on-click objects */
static void read_extras(Slide *s, const char *sx, long n)
{
    const char *end = sx + n, *root = find_in(sx, end, "<p:sld ");
    if (root) {
        const char *close = find_in(root, end, ">");
        if (close && find_in(root, close, " show=\"0\"")) s->hidden = 1;
    }
    if (find_in(sx, end, "type=\"sldNum\"")) DK.numbers = 1;
    if (find_in(sx, end, "type=\"dt\"")) DK.date = 1;
    const char *ft = find_in(sx, end, "type=\"ftr\""), *stop = ft ? find_in(ft, end, "</p:sp>") : NULL;
    const char *at = stop ? find_in(ft, stop, "<a:t>") : NULL;
    if (at) {
        static const struct {
            const char *code;
            char c;
        } ent[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
        int len = 0;
        for (at += 5; at < stop && *at != '<' && len < (int)sizeof DK.footer - 1;) {
            int k = 0;
            while (k < 5 && strncmp(at, ent[k].code, strlen(ent[k].code)))
                k++;
            DK.footer[len++] = k < 5 ? ent[k].c : *at;
            at += k < 5 ? strlen(ent[k].code) : 1;
        }
        DK.footer[len] = 0;
    }
    const char *tm = find_in(sx, end, "<p:timing");
    for (const char *t = tm; t && (t = find_in(t, end, "<p:spTgt spid=\""));) {
        t += 15;
        int id = atoi(t);
        /* the effect this target belongs to is named just ahead of it */
        int preset = 1;
        for (const char *p = tm; (p = find_in(p, t, "presetID=\"")) != NULL; p += 10)
            preset = atoi(p + 10);
        for (int i = 0; i < s->n; i++)
            if (s->o[i].xid == id) s->o[i].anim = preset == 2 ? 2 : 1;
    }
    keep_timing(s, tm, end);
}

/* the text of the body placeholder of a notes page */
static char *read_notes(const char *sx, long n)
{
    static const struct {
        const char *code;
        char c;
    } ent[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
    const char *end = sx + n, *c = find_in(sx, end, "type=\"body\"");
    if (!c) return NULL;
    const char *stop = find_in(c, end, "</p:sp>");
    if (!stop) return NULL;
    char *out = malloc(stop - c + 1); /* never longer than the XML it comes from */
    int len = 0;
    if (!out) return NULL;
    while (c < stop) {
        if (stop - c >= 5 && !strncmp(c, "<a:t>", 5)) {
            for (c += 5; c < stop && *c != '<';) {
                int k = 0;
                while (k < 5 &&
                       ((size_t)(stop - c) < strlen(ent[k].code) || strncmp(c, ent[k].code, strlen(ent[k].code))))
                    k++;
                out[len++] = k < 5 ? ent[k].c : *c;
                c += k < 5 ? strlen(ent[k].code) : 1;
            }
        } else if (stop - c >= 6 && !strncmp(c, "</a:p>", 6)) {
            out[len++] = '\n';
            c += 6;
        } else
            c++;
    }
    while (len && out[len - 1] == '\n')
        len--;
    out[len] = 0;
    if (!len) {
        free(out);
        return NULL;
    }
    return out;
}

int pptx_keep_urls; /* slides are being added to a deck whose links must stay */

/* the Latin typeface of one of the theme's two fonts, "" when it is the one we would write anyway */
static void theme_face(const char *theme, const char *set, char *out)
{
    out[0] = 0;
    const char *at = theme ? strstr(theme, set) : NULL;
    at = at ? strstr(at, "<a:latin") : NULL;
    const char *v = at ? strstr(at, "typeface=\"") : NULL;
    if (!v || v > strchr(at, '>')) return;
    v += 10;
    const char *q = strchr(v, '"');
    /* kept as written, so it goes back without being escaped again */
    if (!q || q == v || q - v >= 48 || memchr(v, '<', q - v)) return;
    memcpy(out, v, q - v);
    out[q - v] = 0;
    if (!strcmp(out, "Calibri")) out[0] = 0;
}

int pptx_load(const char *path)
{
    long zn;
    u8 *z = zip_file_read(path, &zn);
    if (!z) return 0;
    if (!pptx_keep_urls) deck_urls_clear(), rich_clear();
    long n;
    int ok = 0;
    u8 *pr = zip_extract(z, zn, "ppt/presentation.xml", &n);
    if (!pr) {
        free(z);
        return 0;
    }
    Rels prels;
    load_rels(z, zn, "ppt/presentation.xml", &prels);

    /* slide size and order */
    PInfo info;
    memset(&info, 0, sizeof info);
    {
        XML_Parser xp = XML_ParserCreate(NULL);
        if (xp) {
            XML_SetUserData(xp, &info);
            XML_SetElementHandler(xp, pinfo_start, noop_end);
            ok = XML_Parse(xp, (const char *)pr, n, 1) != XML_STATUS_ERROR;
            XML_ParserFree(xp);
        } else
            ok = 0;
    }
    free(pr);
    if (!ok || !info.n) {
        rels_free(&prels);
        free(z);
        return 0;
    }

    deck_reset(); /* leaves one starter slide at index 0, removed once real slides are loaded */
    {
        long pn;
        u8 *props = zip_extract(z, zn, "ppt/presProps.xml", &pn);
        const char *sp = props ? strstr((char *)props, "showPr ") : NULL;
        const char *lp = sp ? strstr(sp, "loop=\"") : NULL;
        DK.loop = lp && lp < strchr(sp, '>') && (lp[6] == '1' || lp[6] == 't');
        free(props);
    }
    { /* a theme of ours is recognised by its name */
        long tn = 0;
        u8 *th = zip_extract(z, zn, "ppt/theme/theme1.xml", &tn);
        const char *at = th ? strstr((const char *)th, "<a:theme ") : NULL;
        at = at ? strstr(at, " name=\"") : NULL;
        DK.theme = 0;
        for (int i = 0; at && i < NTHEMES; i++) {
            size_t k = strlen(THEMES[i].name);
            if (!strncmp(at + 7, THEMES[i].name, k) && at[7 + k] == '"') DK.theme = i;
        }
        theme_clrs((const char *)th);
        theme_face((const char *)th, "<a:majorFont", DK.headfont);
        theme_face((const char *)th, "<a:minorFont", DK.bodyfont);
        free(th);
    }
    DK.w = info.w > 0 ? info.w : 960;
    DK.h = info.h > 0 ? info.h : 540;
    if (DK.w < 72) DK.w = 72;
    if (DK.w > 4032) DK.w = 4032; /* PowerPoint's own limits: 1 to 56 inches */
    if (DK.h < 72) DK.h = 72;
    if (DK.h > 4032) DK.h = 4032;
    deck_dropped += info.dropped;
    LayCache lc[12];
    int nlc = 0;
    int loaded = 0;
    for (int i = 0; i < info.n; i++) {
        const Rel *r = rel_find(&prels, info.ids[i]);
        if (!r) {
            deck_dropped++;
            continue;
        }
        char part[300];
        resolve("ppt/presentation.xml", r->target, part, sizeof part);
        Slide *s = slide_new(DK.n);
        if (!s) break;
        for (int k = 0; k < info.nsect; k++)
            if (info.first[k] == info.num[i]) memcpy(s->section, info.name[k], sizeof s->section);
        if (!parse_slide(z, zn, part, s, 0)) {
            slide_delete(DK.n - 1);
            deck_dropped++;
            continue;
        }
        /* background */
        {
            long bn;
            u8 *sx = zip_extract(z, zn, part, &bn);
            if (sx) {
                BgP b = {0, 0, 0};
                XML_Parser xp = XML_ParserCreate(NULL);
                if (xp) {
                    XML_SetUserData(xp, &b);
                    XML_SetElementHandler(xp, bg_start, bg_end);
                    XML_Parse(xp, (const char *)sx, bn, 1);
                    XML_ParserFree(xp);
                }
                if (b.found == 1) s->bg = b.bg;
                s->fade = b.grad;
                /* the transition is a short element of its own: look for it in the text */
                static const char *const tr[7] = {"<p:fade", "<p:push",  "<p:wipe",  "<p:cover",
                                                  "<p:zoom", "<p:split", "<p:blinds"};
                for (long at = 0; at + 14 < bn; at++)
                    if (!memcmp(sx + at, "<p:transition", 13)) {
                        for (long k = at; k + 7 < bn && k < at + 200; k++)
                            for (int t = 0; t < 7; t++)
                                if (k + (long)strlen(tr[t]) <= bn && !memcmp(sx + k, tr[t], strlen(tr[t])))
                                    s->trans = t + 1;
                        for (long k = at; k + 11 < bn && k < at + 80 && sx[k] != '>'; k++)
                            if (!memcmp(sx + k, "spd=\"med\"", 9))
                                s->speed = 1;
                            else if (!memcmp(sx + k, "spd=\"slow\"", 10))
                                s->speed = 2;
                            else if (!memcmp(sx + k, "advClick=\"0\"", 12))
                                s->noclick = 1;
                            else if (!memcmp(sx + k, "advTm=\"", 7)) {
                                long ms = 0;
                                for (long d = k + 7; d < bn && sx[d] >= '0' && sx[d] <= '9' && ms < 1000000; d++)
                                    ms = ms * 10 + sx[d] - '0';
                                s->after = ms > 255000 ? 255 : (ms + 999) / 1000;
                            }
                        break;
                    }
                read_tables(s, (const char *)sx, bn);
                read_extras(s, (const char *)sx, bn);
                free(sx);
            }
        }
        /* inherit geometry */
        Rels sr;
        load_rels(z, zn, part, &sr);
        {
            const Rel *nr = rel_type(&sr, "/notesSlide");
            if (nr) {
                char np[256];
                long nn = 0;
                resolve(part, nr->target, np, sizeof np);
                u8 *nx = zip_extract(z, zn, np, &nn);
                if (nx) {
                    free(s->notes);
                    s->notes = read_notes((const char *)nx, nn);
                    free(nx);
                }
            }
        }
        const Rel *lr = rel_type(&sr, "/slideLayout");
        Slide *lay = NULL, *mas = NULL;
        if (lr) {
            char lp[300];
            resolve(part, lr->target, lp, sizeof lp);
            lay = get_cached(z, zn, lc, &nlc, lp);
            Rels lrl;
            load_rels(z, zn, lp, &lrl);
            const Rel *mr = rel_type(&lrl, "/slideMaster");
            if (mr) {
                char mp[300];
                resolve(lp, mr->target, mp, sizeof mp);
                mas = get_cached(z, zn, lc, &nlc, mp);
            }
            rels_free(&lrl);
        }
        rels_free(&sr);
        for (int k = 0; k < s->n; k++) {
            Obj *o = &s->o[k];
            if (o->w < NOXF / 2 || o->h < NOXF / 2) {
                Obj *src = o->ph ? find_ph(lay, o->ph, 0) : NULL;
                if (!src) src = o->ph ? find_ph(mas, o->ph, 0) : NULL;
                if (!src && o->ph == PH_SUBTITLE) src = find_ph(lay, PH_BODY, 0);
                if (src) {
                    o->x = src->x;
                    o->y = src->y;
                    o->w = src->w;
                    o->h = src->h;
                } else if (o->ph == PH_TITLE || o->ph == PH_SUBTITLE || o->ph == PH_BODY) {
                    /* where a 960 x 540 slide has them, in proportion to this one */
                    float kx = DK.w / 960.f, ky = DK.h / 540.f;
                    o->x = (o->ph == PH_SUBTITLE ? 120 : 66) * kx;
                    o->y = (o->ph == PH_TITLE ? 28 : o->ph == PH_SUBTITLE ? 284 : 138) * ky;
                    o->w = (o->ph == PH_SUBTITLE ? 720 : 828) * kx;
                    o->h = (o->ph == PH_TITLE ? 100 : o->ph == PH_SUBTITLE ? 130 : 360) * ky;
                } else {
                    o->x = 100;
                    o->y = 100;
                    o->w = 300;
                    o->h = 100;
                }
            }
        }
        loaded++;
    }
    for (int i = 0; i < nlc; i++)
        free_slide_raw(lc[i].s);
    rels_free(&prels);
    free(z);
    if (!loaded) {
        deck_reset();
        return 0;
    }
    slide_delete(0);
    deck_modified = 0;
    return 1;
}

/* ============================================================== save */
static void put_color(Buf *b, u32 c)
{
    if (c == COLOR_AUTO)
        buf_s(b, "<a:schemeClr val=\"tx1\"/>");
    else if (c == COLOR_ACCENT)
        buf_s(b, "<a:schemeClr val=\"accent1\"/>");
    else
        buf_f(b, "<a:srgbClr val=\"%06X\"/>", c & 0xFFFFFF);
}
static void put_dash(Buf *b, const Obj *o)
{
    int dash = o->dash;
    if (o->dashx && o->dashx <= nkept && o->dash_for == dash) /* the very pattern the file named */
        buf_f(b, "<a:prstDash val=\"%s\"/>", kept_xml[o->dashx - 1]);
    else if (dash)
        buf_f(b, "<a:prstDash val=\"%s\"/>", dash == 1 ? "dash" : "sysDot");
}

static void put_fill(Buf *b, u32 c)
{
    if (c == COLOR_NONE)
        buf_s(b, "<a:noFill/>");
    else {
        buf_s(b, "<a:solidFill>");
        put_color(b, c);
        buf_s(b, "</a:solidFill>");
    }
}
static const char *font_name(int f)
{
    return f == 1 ? "Times New Roman" : f == 2 ? "Arial" : f == 3 ? "Cambria" : "Calibri";
}

static void put_xfrm(Buf *b, const Obj *o)
{
    float x = o->x, y = o->y, w = o->w, h = o->h;
    int fh = o->flip & 1, fv = (o->flip & 2) >> 1;
    if (w < 0) {
        x += w;
        w = -w;
        fh = 1;
    }
    if (h < 0) {
        y += h;
        h = -h;
        fv = 1;
    }
    char rot[24] = "";
    if (o->type == OB_PIC && o->turn) {
        snprintf(rot, sizeof rot, " rot=\"%d\"", o->turn * 5400000);
        if (o->turn & 1) { /* the box as it was before turning */
            float cx = x + w / 2, cy = y + h / 2, side = w;
            w = h, h = side;
            x = cx - w / 2, y = cy - h / 2;
        }
    }
    if (!rot[0] && o->rot) snprintf(rot, sizeof rot, " rot=\"%ld\"", (long)o->rot);
    buf_f(b, "<a:xfrm%s%s%s><a:off x=\"%ld\" y=\"%ld\"/><a:ext cx=\"%ld\" cy=\"%ld\"/></a:xfrm>", rot,
          fh ? " flipH=\"1\"" : "", fv ? " flipV=\"1\"" : "", (long)(x * EMU), (long)(y * EMU), (long)(w * EMU),
          (long)(h * EMU));
}

/* ordinary text in a deck with theme typefaces of its own names none, so that it takes the theme's */
static void put_face(Buf *b, const SPara *p)
{
    const char *name = deck_face_name(p->face);
    if (name && font_map(name) != p->font) name = NULL; /* another font has been chosen since */
    if (!name && !p->font && (DK.headfont[0] || DK.bodyfont[0])) return;
    if (!name) name = font_name(p->font);
    buf_s(b, "<a:latin typeface=\"");
    buf_esc(b, name, strlen(name));
    buf_s(b, "\"/>");
}

static void put_mark(Buf *b, const SPara *p)
{
    if (!p->lit) return;
    buf_s(b, "<a:highlight>");
    put_color(b, p->hl);
    buf_s(b, "</a:highlight>");
}

static void put_para(Buf *b, const SPara *p)
{
    buf_f(b, "<a:p><a:pPr algn=\"%s\"",
          p->align == AL_C   ? "ctr"
          : p->align == AL_R ? "r"
          : p->align == AL_J ? "just"
                             : "l");
    if (p->level) buf_f(b, " lvl=\"%d\"", p->level);
    char gap[72] = "";
    if (p->spread) snprintf(gap, sizeof gap, "<a:lnSpc><a:spcPct val=\"%d\"/></a:lnSpc>", p->spread * 10000);
    int f = p->frame && p->frame <= npfmt && pfmts[p->frame - 1].bullet == p->bullet ? p->frame - 1 : -1;
    if (f >= 0) {                   /* as the file had it */
        if (pfmts[f].margin >= 0) { /* moved to another level, the line moves with it */
            int margin = pfmts[f].margin + (p->level - pfmts[f].level) * 457200;
            buf_f(b, " marL=\"%d\" indent=\"%d\"", margin < 0 ? 0 : margin, pfmts[f].hang);
        }
        buf_s(b, ">");
        buf_s(b, gap);
        buf_s(b, pfmts[f].xml);
        if (!p->bullet && !strstr(pfmts[f].xml, "<a:buNone")) buf_s(b, "<a:buNone></a:buNone>");
        buf_s(b, "</a:pPr>");
    } else if (p->bullet == 2)
        buf_f(b,
              " marL=\"%d\" indent=\"-342900\">%s<a:buFont typeface=\"+mj-lt\"/><a:buAutoNum "
              "type=\"arabicPeriod\"/></a:pPr>",
              342900 + p->level * 457200, gap);
    else if (p->bullet)
        buf_f(b, " marL=\"%d\" indent=\"-342900\">%s<a:buFont typeface=\"Arial\"/><a:buChar char=\"&#8226;\"/></a:pPr>",
              342900 + p->level * 457200, gap);
    else
        buf_f(b, " marL=\"%d\" indent=\"0\">%s<a:buNone></a:buNone></a:pPr>", p->level * 457200, gap);
    const char *s = p->s;
    int len = strlen(s);
    int kept = rich_of(p);
    const char *runs = NULL;
    if (kept >= 0 && !strcmp(rich[kept].plain, p->s))
        runs = rich[kept].xml;
    else if (kept >= 0) {
        rich_follow(kept, p->s, p->color);
        runs = rich[kept].now_xml;
    }
    if (runs) {
        buf_s(b, runs);
        buf_s(b, "</a:p>");
        return;
    }
    char attrs[160];
    snprintf(attrs, sizeof attrs, "lang=\"en-US\" sz=\"%d\"%s%s%s dirty=\"0\"", p->size2 * 50,
             p->flags & F_B ? " b=\"1\"" : "", p->flags & F_I ? " i=\"1\"" : "", p->flags & F_U ? " u=\"sng\"" : "");
    if (p->flags & F_S) strncat(attrs, " strike=\"sngStrike\"", sizeof attrs - 1 - strlen(attrs));
    if (!len) {
        buf_f(b, "<a:endParaRPr %s>", attrs);
        put_fill(b, p->color);
        put_mark(b, p);
        put_face(b, p);
        buf_s(b, "</a:endParaRPr></a:p>");
        return;
    }
    int st = 0;
    for (int k = 0; k <= len; k++) {
        if (k == len || s[k] == '\n') {
            if (k > st || k == len) {
                buf_f(b, "<a:r><a:rPr %s>", attrs);
                put_fill(b, p->color);
                put_mark(b, p);
                put_face(b, p);
                buf_s(b, "</a:rPr><a:t>");
                buf_esc(b, s + st, k - st);
                buf_s(b, "</a:t></a:r>");
            }
            if (k < len) {
                buf_f(b, "<a:br><a:rPr %s/></a:br>", attrs);
            }
            st = k + 1;
        }
    }
    buf_s(b, "</a:p>");
}

static void put_text(Buf *b, const Obj *o)
{
    const char *anchor = o->valign == VA_MID ? "ctr" : o->valign == VA_BOT ? "b" : "t";
    const char *had = o->body && o->body <= nkept ? kept_xml[o->body - 1] : NULL, *bar = had ? strchr(had, '|') : NULL;
    if (bar) { /* as the file had it */
        buf_s(b, "<p:txBody><a:bodyPr");
        char attrs[240];
        snprintf(attrs, sizeof attrs, "%.*s", (int)(bar - had), had);
        buf_s(b, attrs);
        buf_f(b, " anchor=\"%s\">", anchor);
        buf_s(b, bar + 1);
        buf_s(b, "</a:bodyPr><a:lstStyle/>");
    } else
        buf_f(
            b,
            "<p:txBody><a:bodyPr wrap=\"square\" lIns=\"91440\" tIns=\"45720\" rIns=\"91440\" bIns=\"45720\" anchor=\"%s\"><a:normAutofit/></a:bodyPr><a:lstStyle/>",
            anchor);
    if (!o->np) buf_s(b, "<a:p><a:endParaRPr lang=\"en-US\"/></a:p>");
    for (int i = 0; i < o->np; i++)
        put_para(b, &o->p[i]);
    buf_s(b, "</p:txBody>");
}

static const char *NS =
    "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\"";
#define XMLHDR "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
#define GRPHDR                                                                                                         \
    "<p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/><a:chOff x=\"0\" y=\"0\"/><a:chExt cx=\"0\" cy=\"0\"/></a:xfrm></p:grpSpPr>"

static void put_fill(Buf *b, u32 c);

static void put_table(Buf *b, const Obj *o, int id)
{
    buf_f(
        b,
        "<p:graphicFrame><p:nvGraphicFramePr><p:cNvPr id=\"%d\" name=\"Table %d\"/><p:cNvGraphicFramePr/><p:nvPr/></p:nvGraphicFramePr>",
        id, id);
    buf_f(b, "<p:xfrm><a:off x=\"%ld\" y=\"%ld\"/><a:ext cx=\"%ld\" cy=\"%ld\"/></p:xfrm>", (long)(o->x * EMU),
          (long)(o->y * EMU), (long)(o->w * EMU), (long)(o->h * EMU));
    buf_s(
        b,
        "<a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/table\"><a:tbl>"
        "<a:tblPr firstRow=\"1\" bandRow=\"1\"><a:tableStyleId>{5C22544A-7EE6-4342-B048-85BDC9FD1C3A}</a:tableStyleId></a:tblPr><a:tblGrid>");
    for (int c = 0; c < o->cols; c++)
        buf_f(b, "<a:gridCol w=\"%ld\"/>", (long)((table_left(o, c + 1) - table_left(o, c)) * o->w * EMU));
    buf_s(b, "</a:tblGrid>");
    for (int r = 0; r < o->rows; r++) {
        buf_f(b, "<a:tr h=\"%ld\">", (long)((table_top(o, r + 1) - table_top(o, r)) * o->h * EMU));
        for (int c = 0; c < o->cols; c++) {
            int i = r * o->cols + c;
            int across = 1, down = 1;
            while (c + across < o->cols && o->joinl[r] >> (c + across) & 1)
                across++;
            while (r + down < o->rows && o->joinu[r + down] >> c & 1)
                down++;
            buf_s(b, "<a:tc");
            if (o->joinl[r] >> c & 1)
                buf_s(b, " hMerge=\"1\"");
            else if (across > 1)
                buf_f(b, " gridSpan=\"%d\"", across);
            if (o->joinu[r] >> c & 1)
                buf_s(b, " vMerge=\"1\"");
            else if (down > 1)
                buf_f(b, " rowSpan=\"%d\"", down);
            buf_s(b, "><a:txBody><a:bodyPr/><a:lstStyle/>");
            if (i < o->np)
                put_para(b, &o->p[i]);
            else
                buf_s(b, "<a:p><a:endParaRPr lang=\"en-US\"/></a:p>");
            const SPara *cell = i < o->np ? &o->p[i] : NULL;
            buf_s(b, "</a:txBody><a:tcPr");
            if (cell && cell->cellv) buf_s(b, cell->cellv == 1 ? " anchor=\"ctr\"" : " anchor=\"b\"");
            if (cell && cell->filled) {
                buf_s(b, ">");
                put_fill(b, cell->cfill);
                buf_s(b, "</a:tcPr></a:tc>");
            } else
                buf_s(b, "/></a:tc>");
        }
        buf_s(b, "</a:tr>");
    }
    buf_s(b, "</a:tbl></a:graphicData></a:graphic></p:graphicFrame>");
}

/* a grpSp round the objects from `first` that share its group number; their own places are the slide's */
static void group_open(Buf *b, const Slide *s, int first)
{
    float l = 1e9f, t = 1e9f, r = -1e9f, m = -1e9f;
    for (int i = first; i < s->n && s->o[i].grp == s->o[first].grp; i++) {
        const Obj *o = &s->o[i];
        l = fminf(l, fminf(o->x, o->x + o->w));
        t = fminf(t, fminf(o->y, o->y + o->h));
        r = fmaxf(r, fmaxf(o->x, o->x + o->w));
        m = fmaxf(m, fmaxf(o->y, o->y + o->h));
    }
    long x = (long)(l * 12700), y = (long)(t * 12700), cx = (long)((r - l) * 12700), cy = (long)((m - t) * 12700);
    buf_f(
        b,
        "<p:grpSp><p:nvGrpSpPr><p:cNvPr id=\"%d\" name=\"Group\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr><a:xfrm>"
        "<a:off x=\"%ld\" y=\"%ld\"/><a:ext cx=\"%ld\" cy=\"%ld\"/><a:chOff x=\"%ld\" y=\"%ld\"/><a:chExt cx=\"%ld\" cy=\"%ld\"/>"
        "</a:xfrm></p:grpSpPr>",
        1000 + first, x, y, cx, cy, x, y, cx, cy);
}

static void put_obj(Buf *b, const Obj *o, int id, int rid)
{
    char tail[128] = "/>"; /* how the object's name tag ends, with its click action inside if it has one */
    if (o->link && o->link <= 5)
        snprintf(tail, sizeof tail, "><a:hlinkClick r:id=\"\" action=\"ppaction://hlinkshowjump?jump=%s\"/></p:cNvPr>",
                 JUMPS[o->link - 1]);
    else if (o->link >= LINK_WEB)
        snprintf(tail, sizeof tail, "><a:hlinkClick r:id=\"rIdW%d\"/></p:cNvPr>", o->link);
    if (o->type == OB_TABLE) {
        put_table(b, o, id);
        return;
    }
    static const char *geoms[] = {
        "rect",    "rect",          "roundRect",        "ellipse", "triangle", "line", "straightConnector1",
        "rect",    "diamond",       "pentagon",         "hexagon", "star5",    "rect", "rightArrow",
        "chevron", "parallelogram", "wedgeRectCallout", "plus",    "heart"};
    char named[900] = ""; /* a description goes before the rest of the name element */
    if (o->type != OB_PIC && o->alt[0]) {
        Buf d = {0};
        buf_s(&d, " descr=\"");
        buf_esc(&d, o->alt, strlen(o->alt));
        buf_s(&d, "\"");
        if (d.b && d.n < (long)sizeof named - 1) memcpy(named, d.b, d.n + 1);
        free(d.b);
    }
    if (o->type == OB_PIC) {
        if (!o->img) return;
        buf_f(b, "<p:pic><p:nvPicPr><p:cNvPr id=\"%d\" name=\"Picture %d\"", id, id);
        if (o->alt[0]) {
            buf_s(b, " descr=\"");
            buf_esc(b, o->alt, strlen(o->alt));
            buf_s(b, "\"");
        }
        buf_f(b, "%s<p:cNvPicPr><a:picLocks noChangeAspect=\"1\"/></p:cNvPicPr><p:nvPr/></p:nvPicPr>", tail);
        buf_f(b, "<p:blipFill><a:blip r:embed=\"rId%d\"/>", rid);
        if (o->crop[0] || o->crop[1] || o->crop[2] || o->crop[3])
            buf_f(b, "<a:srcRect l=\"%d\" t=\"%d\" r=\"%d\" b=\"%d\"/>", o->crop[0], o->crop[1], o->crop[2],
                  o->crop[3]);
        buf_s(b, "<a:stretch><a:fillRect/></a:stretch></p:blipFill><p:spPr>");
        put_xfrm(b, o);
        buf_s(b, "<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></p:spPr></p:pic>");
        return;
    }
    if (o->type == OB_LINE || o->type == OB_ARROW) {
        buf_f(
            b,
            "<p:cxnSp><p:nvCxnSpPr><p:cNvPr id=\"%d\" name=\"Line %d\"%s%s<p:cNvCxnSpPr/><p:nvPr/></p:nvCxnSpPr><p:spPr>",
            id, id, named, tail);
        put_xfrm(b, o);
        buf_f(b, "<a:prstGeom prst=\"straightConnector1\"><a:avLst/></a:prstGeom><a:ln w=\"%ld\">",
              (long)(o->linew * EMU));
        put_fill(b, o->line == COLOR_NONE ? COLOR_ACCENT : o->line);
        put_dash(b, o);
        if (o->ends && o->ends <= nkept && o->ends_for == o->type)
            buf_s(b, kept_xml[o->ends - 1]);
        else if (o->type == OB_ARROW)
            buf_s(b, "<a:tailEnd type=\"triangle\"/>");
        buf_s(b, "</a:ln></p:spPr></p:cxnSp>");
        return;
    }
    buf_f(b, "<p:sp><p:nvSpPr><p:cNvPr id=\"%d\" name=\"Shape %d\"%s%s", id, id, named, tail);
    if (o->ph) {
        const char *t = o->ph == PH_TITLE      ? "type=\"title\""
                        : o->ph == PH_SUBTITLE ? "type=\"subTitle\" idx=\"1\""
                        : o->x > DK.w * 0.45f  ? "idx=\"2\"" /* the right-hand of two */
                                               : "idx=\"1\"";
        buf_f(b, "<p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr><p:nvPr><p:ph %s/></p:nvPr></p:nvSpPr><p:spPr>", t);
    } else
        buf_f(b, "<p:cNvSpPr%s/><p:nvPr/></p:nvSpPr><p:spPr>", o->type == OB_TEXT ? " txBox=\"1\"" : "");
    put_xfrm(b, o);
    if (o->geom && o->geom <= nkept && o->geom_for == o->type)
        buf_s(b, kept_xml[o->geom - 1]);
    else
        buf_f(b, "<a:prstGeom prst=\"%s\"><a:avLst/></a:prstGeom>", geoms[o->type]);
    int own = o->paint == SHADE_OWN && o->shade_way && o->fill == o->paint_for && o->fill != COLOR_NONE;
    int painted = own || (o->paint && o->paint <= nkept && o->fill == o->paint_for);
    if (own) { /* from the filling's colour to the other, the way it was asked for */
        buf_s(b, "<a:gradFill rotWithShape=\"1\"><a:gsLst><a:gs pos=\"0\">");
        put_color(b, o->fill);
        buf_s(b, "</a:gs><a:gs pos=\"100000\">");
        put_color(b, o->shade_to);
        buf_f(b, "</a:gs></a:gsLst><a:lin ang=\"%d\" scaled=\"0\"/></a:gradFill>", (o->shade_way - 1) * 5400000);
    } else if (painted)
        buf_s(b, kept_xml[o->paint - 1]);
    else
        put_fill(b, o->fill);
    if (!painted && o->clear && o->fill == o->clearfill && o->fill != COLOR_NONE && b->n > 14 && !b->bad) {
        /* the colour element is reopened to take how see-through it is */
        long at = b->n - 14; /* "/></a:solidFill>" without its first two characters */
        while (at > 0 && memcmp(b->b + at, "/></a:solidFill>", 16))
            at--;
        int scheme = o->fill == COLOR_AUTO || o->fill == COLOR_ACCENT;
        if (at > 0) {
            b->n = at, b->b[at] = 0;
            buf_f(b, "><a:alpha val=\"%d\"/></a:%s></a:solidFill>", (100 - o->clear) * 1000,
                  scheme ? "schemeClr" : "srgbClr");
        }
    }
    if (o->line == COLOR_NONE)
        buf_s(b, "<a:ln><a:noFill/></a:ln>");
    else {
        buf_f(b, "<a:ln w=\"%ld\">", (long)(o->linew * EMU));
        put_fill(b, o->line);
        put_dash(b, o);
        buf_s(b, "</a:ln>");
    }
    if (o->effects && o->effects <= nkept && o->shadow == o->effects_shadow)
        buf_s(b, kept_xml[o->effects - 1]);
    else if (o->shadow)
        buf_s(
            b,
            "<a:effectLst><a:outerShdw blurRad=\"40000\" dist=\"63500\" dir=\"2700000\" algn=\"tl\" rotWithShape=\"0\">"
            "<a:srgbClr val=\"000000\"><a:alpha val=\"40000\"/></a:srgbClr></a:outerShdw></a:effectLst>");
    if (o->depth && o->depth <= nkept) buf_s(b, kept_xml[o->depth - 1]);
    buf_s(b, "</p:spPr>");
    put_text(b, o);
    buf_s(b, "</p:sp>");
}

static void put_theme(Buf *b)
{
    const Theme *t = &THEMES[DK.theme];
    buf_s(b, XMLHDR "<a:theme xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" name=\"");
    buf_s(b, t->name);
    buf_s(b, "\"><a:themeElements><a:clrScheme name=\"Office\">");
    buf_f(
        b,
        "<a:dk1><a:srgbClr val=\"%06X\"/></a:dk1><a:lt1><a:srgbClr val=\"%06X\"/></a:lt1><a:dk2><a:srgbClr val=\"%06X\"/></a:dk2><a:lt2><a:srgbClr val=\"%06X\"/></a:lt2>",
        t->text, t->bg, t->text, t->bg);
    for (int i = 0; i < 6; i++)
        buf_f(b, "<a:accent%d><a:srgbClr val=\"%06X\"/></a:accent%d>", i + 1, t->accent[i], i + 1);
    buf_s(
        b,
        "<a:hlink><a:srgbClr val=\"0563C1\"/></a:hlink><a:folHlink><a:srgbClr val=\"954F72\"/></a:folHlink></a:clrScheme>");
    buf_s(b, "<a:fontScheme name=\"Office\"><a:majorFont><a:latin typeface=\"");
    buf_s(b, DK.headfont[0] ? DK.headfont : "Calibri");
    buf_s(b, "\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/></a:majorFont><a:minorFont><a:latin typeface=\"");
    buf_s(b, DK.bodyfont[0] ? DK.bodyfont : "Calibri");
    buf_s(b, "\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/></a:minorFont></a:fontScheme>");
    buf_s(
        b,
        "<a:fmtScheme name=\"Office\"><a:fillStyleLst><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill></a:fillStyleLst>"
        "<a:lnStyleLst><a:ln w=\"6350\"><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill></a:ln><a:ln w=\"12700\"><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill></a:ln><a:ln w=\"19050\"><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill></a:ln></a:lnStyleLst>"
        "<a:effectStyleLst><a:effectStyle><a:effectLst/></a:effectStyle><a:effectStyle><a:effectLst/></a:effectStyle><a:effectStyle><a:effectLst/></a:effectStyle></a:effectStyleLst>"
        "<a:bgFillStyleLst><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill></a:bgFillStyleLst></a:fmtScheme>"
        "</a:themeElements></a:theme>");
}

static void ph_shape(Buf *b, int id, const char *name, const char *ph, float x, float y, float w, float h,
                     const char *anchor)
{
    buf_f(
        b,
        "<p:sp><p:nvSpPr><p:cNvPr id=\"%d\" name=\"%s\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr><p:nvPr><p:ph %s/></p:nvPr></p:nvSpPr><p:spPr><a:xfrm><a:off x=\"%ld\" y=\"%ld\"/><a:ext cx=\"%ld\" cy=\"%ld\"/></a:xfrm></p:spPr>",
        id, name, ph, (long)(x * EMU), (long)(y * EMU), (long)(w * EMU), (long)(h * EMU));
    buf_f(
        b,
        "<p:txBody><a:bodyPr anchor=\"%s\"><a:normAutofit/></a:bodyPr><a:lstStyle/><a:p><a:r><a:rPr lang=\"en-US\"/><a:t>Click to edit</a:t></a:r></a:p></p:txBody></p:sp>",
        anchor);
}

/* writes the file's own animations, naming the shapes by their new numbers; 0 if they no longer fit the slide */
static int put_kept_timing(Buf *b, const Slide *s)
{
    if (!s->timing || s->timing > nkept) return 0;
    const char *x = kept_xml[s->timing - 1];
    u8 *aimed = calloc(s->n + 1, 1);
    if (!aimed) return 0;
    int fits = 1;
    for (const char *p = x; fits && (p = strstr(p, "spid=\"")) != NULL; p += 6) {
        int id = atoi(p + 6), k = 0;
        while (k < s->n && s->o[k].xid != id)
            k++;
        if (id <= 0 || k == s->n)
            fits = 0;
        else
            aimed[k] = 1;
    }
    for (int k = 0; fits && k < s->n; k++)
        fits = s->o[k].anim == (aimed[k] ? s->o[k].anim0 : 0);
    free(aimed);
    if (!fits) return 0;
    for (const char *p; (p = strstr(x, "spid=\"")) != NULL;) {
        p += 6;
        buf_put(b, x, p - x); /* too long for buf_f */
        int id = atoi(p), k = 0;
        while (s->o[k].xid != id)
            k++;
        buf_f(b, "%d", k + 2);
        x = p + strspn(p, "0123456789");
    }
    buf_s(b, x);
    return 1;
}

static void put_timing(Buf *b, const Slide *s)
{
    if (put_kept_timing(b, s)) return;
    int any = 0, id = 3;
    for (int k = 0; k < s->n; k++)
        any |= s->o[k].anim;
    if (!any) return;
    buf_s(
        b,
        "<p:timing><p:tnLst><p:par><p:cTn id=\"1\" dur=\"indefinite\" restart=\"never\" nodeType=\"tmRoot\"><p:childTnLst>"
        "<p:seq concurrent=\"1\" nextAc=\"seek\"><p:cTn id=\"2\" dur=\"indefinite\" nodeType=\"mainSeq\"><p:childTnLst>");
    for (int k = 0; k < s->n; k++) {
        if (!s->o[k].anim) continue;
        int fly = s->o[k].anim == 2;
        buf_f(
            b,
            "<p:par><p:cTn id=\"%d\" fill=\"hold\"><p:stCondLst><p:cond delay=\"indefinite\"/></p:stCondLst><p:childTnLst>"
            "<p:par><p:cTn id=\"%d\" fill=\"hold\"><p:stCondLst><p:cond delay=\"0\"/></p:stCondLst><p:childTnLst>",
            id, id + 1);
        buf_f(
            b,
            "<p:par><p:cTn id=\"%d\" presetID=\"%d\" presetClass=\"entr\" presetSubtype=\"%d\" fill=\"hold\" nodeType=\"clickEffect\">"
            "<p:stCondLst><p:cond delay=\"0\"/></p:stCondLst><p:childTnLst><p:set><p:cBhvr><p:cTn id=\"%d\" dur=\"1\" fill=\"hold\">"
            "<p:stCondLst><p:cond delay=\"0\"/></p:stCondLst></p:cTn><p:tgtEl><p:spTgt spid=\"%d\"/></p:tgtEl>",
            id + 2, fly ? 2 : 1, fly ? 8 : 0, id + 3, k + 2);
        buf_s(b, "<p:attrNameLst><p:attrName>style.visibility</p:attrName></p:attrNameLst></p:cBhvr>"
                 "<p:to><p:strVal val=\"visible\"/></p:to></p:set>");
        if (fly)
            buf_f(
                b,
                "<p:anim calcmode=\"lin\" valueType=\"num\"><p:cBhvr additive=\"base\"><p:cTn id=\"%d\" dur=\"500\" fill=\"hold\"/>"
                "<p:tgtEl><p:spTgt spid=\"%d\"/></p:tgtEl><p:attrNameLst><p:attrName>ppt_x</p:attrName></p:attrNameLst></p:cBhvr>"
                "<p:tavLst><p:tav tm=\"0\"><p:val><p:strVal val=\"0-#ppt_w/2\"/></p:val></p:tav><p:tav tm=\"100000\"><p:val>"
                "<p:strVal val=\"#ppt_x\"/></p:val></p:tav></p:tavLst></p:anim>",
                id + 4, k + 2);
        buf_s(b, "</p:childTnLst></p:cTn></p:par></p:childTnLst></p:cTn></p:par></p:childTnLst></p:cTn></p:par>");
        id += 5;
    }
    buf_s(
        b,
        "</p:childTnLst></p:cTn><p:prevCondLst><p:cond evt=\"onPrev\" delay=\"0\"><p:tgtEl><p:sldTgt/></p:tgtEl></p:cond></p:prevCondLst>"
        "<p:nextCondLst><p:cond evt=\"onNext\" delay=\"0\"><p:tgtEl><p:sldTgt/></p:tgtEl></p:cond></p:nextCondLst></p:seq>"
        "</p:childTnLst></p:cTn></p:par></p:tnLst></p:timing>");
}

static void put_escaped(Buf *b, const char *t, int n)
{
    for (int i = 0; i < n; i++) {
        char one[2] = {t[i], 0};
        buf_s(b, t[i] == '&' ? "&amp;" : t[i] == '<' ? "&lt;" : t[i] == '>' ? "&gt;" : one);
    }
}

int pptx_save(const char *path)
{
    ZipW *zw = calloc(1, sizeof *zw);
    if (!zw) return 0;
    Buf b;
    int ok = 1;
#define FLUSH(name)                                                                                                    \
    do {                                                                                                               \
        ok &= !b.bad && zipw_add(zw, name, b.b, b.n);                                                                  \
        b.n = 0;                                                                                                       \
    } while (0)
    memset(&b, 0, sizeof b);
    /* content types */
    int nimg = 0;
    int needpng = 0, needjpg = 0, needgif = 0;
    for (int i = 0; i < DK.n; i++)
        for (int k = 0; k < DK.s[i]->n; k++) {
            Obj *o = &DK.s[i]->o[k];
            if (o->type == OB_PIC && o->img) {
                nimg++;
                if (!strcasecmp(o->imgext, "png"))
                    needpng = 1;
                else if (!strcasecmp(o->imgext, "gif"))
                    needgif = 1;
                else
                    needjpg = 1;
            }
        }
    buf_s(
        &b, XMLHDR
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/>");
    if (needpng) buf_s(&b, "<Default Extension=\"png\" ContentType=\"image/png\"/>");
    if (needjpg)
        buf_s(
            &b,
            "<Default Extension=\"jpg\" ContentType=\"image/jpeg\"/><Default Extension=\"jpeg\" ContentType=\"image/jpeg\"/>");
    if (needgif) buf_s(&b, "<Default Extension=\"gif\" ContentType=\"image/gif\"/>");
    buf_s(
        &b,
        "<Override PartName=\"/ppt/presentation.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml\"/>"
        "<Override PartName=\"/ppt/slideMasters/slideMaster1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.slideMaster+xml\"/>"
        "<Override PartName=\"/ppt/slideLayouts/slideLayout1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.slideLayout+xml\"/>"
        "<Override PartName=\"/ppt/theme/theme1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.theme+xml\"/>");
    for (int i = 0; i < DK.n; i++)
        buf_f(
            &b,
            "<Override PartName=\"/ppt/slides/slide%d.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.slide+xml\"/>",
            i + 1);
    int nnotes = 0;
    for (int i = 0; i < DK.n; i++)
        if (DK.s[i]->notes) {
            nnotes++;
            buf_f(
                &b,
                "<Override PartName=\"/ppt/notesSlides/notesSlide%d.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.notesSlide+xml\"/>",
                i + 1);
        }
    if (nnotes)
        buf_s(
            &b,
            "<Override PartName=\"/ppt/notesMasters/notesMaster1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.notesMaster+xml\"/>"
            "<Override PartName=\"/ppt/theme/theme2.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.theme+xml\"/>");
    if (DK.loop)
        buf_s(&b, "<Override PartName=\"/ppt/presProps.xml\" "
                  "ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.presProps+xml\"/>");
    buf_s(&b, "</Types>");
    FLUSH("[Content_Types].xml");
    buf_s(
        &b, XMLHDR
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"ppt/presentation.xml\"/></Relationships>");
    FLUSH("_rels/.rels");
    /* presentation */
    buf_f(&b,
          XMLHDR
          "<p:presentation %s><p:sldMasterIdLst><p:sldMasterId id=\"2147483648\" r:id=\"rId1\"/></p:sldMasterIdLst>",
          NS);
    if (nnotes) buf_f(&b, "<p:notesMasterIdLst><p:notesMasterId r:id=\"rId%d\"/></p:notesMasterIdLst>", DK.n + 3);
    buf_s(&b, "<p:sldIdLst>");
    for (int i = 0; i < DK.n; i++)
        buf_f(&b, "<p:sldId id=\"%d\" r:id=\"rId%d\"/>", 256 + i, i + 3);
    buf_f(&b, "</p:sldIdLst><p:sldSz cx=\"%ld\" cy=\"%ld\"/><p:notesSz cx=\"6858000\" cy=\"9144000\"/>",
          (long)(DK.w * EMU), (long)(DK.h * EMU));
    int sections = 0;
    for (int i = 0; i < DK.n; i++)
        sections += DK.s[i]->section[0] != 0;
    if (sections) { /* every slide belongs to one, so those ahead of the first get one too */
        buf_s(&b, "<p:extLst><p:ext uri=\"{521415D9-36F7-43E2-AB2F-B90AF26B5E84}\">"
                  "<p14:sectionLst xmlns:p14=\"http://schemas.microsoft.com/office/powerpoint/2010/main\">");
        for (int i = 0, n = 0; i < DK.n;) {
            const char *name = DK.s[i]->section[0] ? DK.s[i]->section : "Default Section";
            buf_s(&b, "<p14:section name=\"");
            buf_esc(&b, name, (int)strlen(name));
            buf_f(&b, "\" id=\"{00000000-0000-4000-8000-%012d}\"><p14:sldIdLst>", ++n);
            do
                buf_f(&b, "<p14:sldId id=\"%d\"/>", 256 + i++);
            while (i < DK.n && !DK.s[i]->section[0]);
            buf_s(&b, "</p14:sldIdLst></p14:section>");
        }
        buf_s(&b, "</p14:sectionLst></p:ext></p:extLst>");
    }
    buf_s(&b, "</p:presentation>");
    FLUSH("ppt/presentation.xml");
    buf_s(
        &b, XMLHDR
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/slideMaster\" Target=\"slideMasters/slideMaster1.xml\"/><Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/theme\" Target=\"theme/theme1.xml\"/>");
    for (int i = 0; i < DK.n; i++)
        buf_f(
            &b,
            "<Relationship Id=\"rId%d\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/slide\" Target=\"slides/slide%d.xml\"/>",
            i + 3, i + 1);
    if (nnotes)
        buf_f(
            &b,
            "<Relationship Id=\"rId%d\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/notesMaster\" Target=\"notesMasters/notesMaster1.xml\"/>",
            DK.n + 3);
    if (DK.loop)
        buf_f(&b,
              "<Relationship Id=\"rId%d\" "
              "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/presProps\" "
              "Target=\"presProps.xml\"/>",
              DK.n + 4);
    buf_s(&b, "</Relationships>");
    FLUSH("ppt/_rels/presentation.xml.rels");
    if (DK.loop) {
        buf_f(&b, XMLHDR "<p:presentationPr %s><p:showPr loop=\"1\"><p:present/></p:showPr></p:presentationPr>", NS);
        FLUSH("ppt/presProps.xml");
    }
    if (nnotes) {
        put_theme(&b);
        FLUSH("ppt/theme/theme2.xml");
        buf_f(
            &b,
            XMLHDR
            "<p:notesMaster %s><p:cSld><p:spTree>" GRPHDR "</p:spTree></p:cSld>"
            "<p:clrMap bg1=\"lt1\" tx1=\"dk1\" bg2=\"lt2\" tx2=\"dk2\" accent1=\"accent1\" accent2=\"accent2\" accent3=\"accent3\" "
            "accent4=\"accent4\" accent5=\"accent5\" accent6=\"accent6\" hlink=\"hlink\" folHlink=\"folHlink\"/></p:notesMaster>",
            NS);
        FLUSH("ppt/notesMasters/notesMaster1.xml");
        buf_s(
            &b, XMLHDR
            "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
            "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/theme\" Target=\"../theme/theme2.xml\"/>"
            "</Relationships>");
        FLUSH("ppt/notesMasters/_rels/notesMaster1.xml.rels");
    }
    /* theme, master, layout */
    put_theme(&b);
    FLUSH("ppt/theme/theme1.xml");
    buf_f(
        &b,
        XMLHDR
        "<p:sldMaster %s><p:cSld><p:bg><p:bgPr><a:solidFill><a:schemeClr val=\"bg1\"/></a:solidFill><a:effectLst/></p:bgPr></p:bg><p:spTree>" GRPHDR,
        NS);
    ph_shape(&b, 2, "Title", "type=\"title\"", 66, 28, DK.w - 132, 100, "ctr");
    ph_shape(&b, 3, "Text", "type=\"body\" idx=\"1\"", 66, 138, DK.w - 132, DK.h - 180, "t");
    buf_s(
        &b,
        "</p:spTree></p:cSld><p:clrMap bg1=\"lt1\" tx1=\"dk1\" bg2=\"lt2\" tx2=\"dk2\" accent1=\"accent1\" accent2=\"accent2\" accent3=\"accent3\" accent4=\"accent4\" accent5=\"accent5\" accent6=\"accent6\" hlink=\"hlink\" folHlink=\"folHlink\"/>"
        "<p:sldLayoutIdLst><p:sldLayoutId id=\"2147483649\" r:id=\"rId1\"/></p:sldLayoutIdLst></p:sldMaster>");
    FLUSH("ppt/slideMasters/slideMaster1.xml");
    buf_s(
        &b, XMLHDR
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/slideLayout\" Target=\"../slideLayouts/slideLayout1.xml\"/><Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/theme\" Target=\"../theme/theme1.xml\"/></Relationships>");
    FLUSH("ppt/slideMasters/_rels/slideMaster1.xml.rels");
    buf_f(&b,
          XMLHDR "<p:sldLayout %s preserve=\"1\" userDrawn=\"1\"><p:cSld name=\"Title and Content\"><p:spTree>" GRPHDR,
          NS);
    ph_shape(&b, 2, "Title", "type=\"title\"", 66, 28, DK.w - 132, 100, "ctr");
    ph_shape(&b, 3, "Content", "idx=\"1\"", 66, 138, DK.w - 132, DK.h - 180, "t");
    buf_s(&b, "</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sldLayout>");
    FLUSH("ppt/slideLayouts/slideLayout1.xml");
    buf_s(
        &b, XMLHDR
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/slideMaster\" Target=\"../slideMasters/slideMaster1.xml\"/></Relationships>");
    FLUSH("ppt/slideLayouts/_rels/slideLayout1.xml.rels");
    /* slides */
    int img_no = 0;
    for (int i = 0; i < DK.n && ok; i++) {
        Slide *s = DK.s[i];
        Buf rl;
        memset(&rl, 0, sizeof rl);
        buf_s(
            &rl, XMLHDR
            "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/slideLayout\" Target=\"../slideLayouts/slideLayout1.xml\"/>");
        buf_f(&b, XMLHDR "<p:sld %s%s><p:cSld>", NS, s->hidden ? " show=\"0\"" : "");
        if (s->fade) {
            u32 from = s->bg != COLOR_NONE ? s->bg : THEMES[DK.theme].bg;
            buf_s(&b, "<p:bg><p:bgPr><a:gradFill rotWithShape=\"1\"><a:gsLst><a:gs pos=\"0\">");
            if (s->bg != COLOR_NONE)
                buf_f(&b, "<a:srgbClr val=\"%06X\"/>", from & 0xFFFFFF);
            else
                buf_s(&b, "<a:schemeClr val=\"bg1\"/>");
            buf_f(&b,
                  "</a:gs><a:gs pos=\"100000\"><a:srgbClr val=\"%06X\"/></a:gs></a:gsLst>"
                  "<a:lin ang=\"5400000\" scaled=\"0\"/></a:gradFill><a:effectLst/></p:bgPr></p:bg>",
                  fade_colour(from) & 0xFFFFFF);
        } else if (s->bg != COLOR_NONE)
            buf_f(&b,
                  "<p:bg><p:bgPr><a:solidFill><a:srgbClr val=\"%06X\"/></a:solidFill><a:effectLst/></p:bgPr></p:bg>",
                  s->bg & 0xFFFFFF);
        buf_s(&b, "<p:spTree>" GRPHDR);
        int rid = 2;
        for (int k = 0; k < s->n; k++) {
            Obj *o = &s->o[k];
            if (o->grp && (!k || s->o[k - 1].grp != o->grp)) group_open(&b, s, k);
            if (o->type == OB_PIC && o->img) {
                char nm[64];
                const char *ext = !strcasecmp(o->imgext, "png") ? "png" : !strcasecmp(o->imgext, "gif") ? "gif" : "jpg";
                snprintf(nm, sizeof nm, "ppt/media/image%d.%s", ++img_no, ext);
                ok &= zipw_add(zw, nm, o->img, o->imgn);
                buf_f(
                    &rl,
                    "<Relationship Id=\"rId%d\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" Target=\"../media/image%d.%s\"/>",
                    rid, img_no, ext);
                put_obj(&b, o, k + 2, rid);
                rid++;
            } else
                put_obj(&b, o, k + 2, 0);
            if (o->grp && (k + 1 == s->n || s->o[k + 1].grp != o->grp)) buf_s(&b, "</p:grpSp>");
        }
        if (DK.footer[0]) {
            buf_f(&b,
                  "<p:sp><p:nvSpPr><p:cNvPr id=\"%d\" name=\"Footer\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr>"
                  "<p:nvPr><p:ph type=\"ftr\" sz=\"quarter\" idx=\"11\"/></p:nvPr></p:nvSpPr><p:spPr><a:xfrm>"
                  "<a:off x=\"381000\" y=\"%ld\"/><a:ext cx=\"5486400\" cy=\"365125\"/></a:xfrm></p:spPr>"
                  "<p:txBody><a:bodyPr/><a:lstStyle/><a:p><a:r><a:rPr lang=\"en-US\" sz=\"1200\"/><a:t>",
                  s->n + 3, (long)(DK.h * 12700) - 501650);
            buf_esc(&b, DK.footer, strlen(DK.footer));
            buf_s(&b, "</a:t></a:r></a:p></p:txBody></p:sp>");
        }
        if (DK.date) {
            char d[24];
            deck_today(d, sizeof d);
            buf_f(&b,
                  "<p:sp><p:nvSpPr><p:cNvPr id=\"%d\" name=\"Date\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr>"
                  "<p:nvPr><p:ph type=\"dt\" sz=\"half\" idx=\"10\"/></p:nvPr></p:nvSpPr><p:spPr><a:xfrm>"
                  "<a:off x=\"%ld\" y=\"%ld\"/><a:ext cx=\"1828800\" cy=\"365125\"/></a:xfrm></p:spPr>"
                  "<p:txBody><a:bodyPr/><a:lstStyle/><a:p><a:fld id=\"{6F5E2A41-7B13-4C8E-9A44-2D1C5B8E0F37}\" "
                  "type=\"datetime1\"><a:rPr lang=\"en-US\" sz=\"1200\"/><a:t>%s</a:t></a:fld></a:p></p:txBody></p:sp>",
                  s->n + 5, (long)(DK.w * 12700 * 0.68f), (long)(DK.h * 12700) - 501650, d);
        }
        if (DK.numbers)
            buf_f(
                &b,
                "<p:sp><p:nvSpPr><p:cNvPr id=\"%d\" name=\"Slide Number\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/>"
                "</p:cNvSpPr><p:nvPr><p:ph type=\"sldNum\" sz=\"quarter\" idx=\"12\"/></p:nvPr></p:nvSpPr><p:spPr>"
                "<a:xfrm><a:off x=\"%ld\" y=\"%ld\"/><a:ext cx=\"1219200\" cy=\"365125\"/></a:xfrm></p:spPr>"
                "<p:txBody><a:bodyPr/><a:lstStyle/><a:p><a:pPr algn=\"r\"/><a:fld id=\"{B6F15528-21DE-4FAA-801E-634DDDAF4B2B}\" "
                "type=\"slidenum\"><a:rPr lang=\"en-US\" sz=\"1200\"/><a:t>%d</a:t></a:fld></a:p></p:txBody></p:sp>",
                s->n + 2, (long)(DK.w * 12700) - 1600200, (long)(DK.h * 12700) - 501650, i + 1);
        buf_s(&b, "</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr>");
        if (s->trans || s->after) {
            static const char *const kind[7] = {"fade", "push", "wipe", "cover", "zoom", "split", "blinds"};
            static const char *const spd[3] = {"", " spd=\"med\"", " spd=\"slow\""};
            buf_f(&b, "<p:transition%s", spd[s->speed % 3]);
            if (s->after && s->noclick) buf_s(&b, " advClick=\"0\"");
            if (s->after) buf_f(&b, " advTm=\"%d\"", s->after * 1000);
            if (s->trans && s->trans <= 7)
                buf_f(&b, "><p:%s/></p:transition>", kind[s->trans - 1]);
            else
                buf_s(&b, "/>");
        }
        put_timing(&b, s);
        buf_s(&b, "</p:sld>");
        u8 written[256] = {0};
        for (int k = 0; k < s->n; k++) {
            int l = s->o[k].link;
            if (l < LINK_WEB || written[l] || !deck_url(l)[0]) continue;
            written[l] = 1;
            buf_f(
                &rl,
                "<Relationship Id=\"rIdW%d\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink\" TargetMode=\"External\" Target=\"",
                l);
            buf_esc(&rl, deck_url(l), strlen(deck_url(l)));
            buf_s(&rl, "\"/>");
        }
        if (s->notes)
            buf_f(
                &rl,
                "<Relationship Id=\"rId%d\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/notesSlide\" Target=\"../notesSlides/notesSlide%d.xml\"/>",
                rid, i + 1);
        char nm[64];
        snprintf(nm, sizeof nm, "ppt/slides/slide%d.xml", i + 1);
        FLUSH(nm);
        buf_s(&rl, "</Relationships>");
        snprintf(nm, sizeof nm, "ppt/slides/_rels/slide%d.xml.rels", i + 1);
        ok &= !rl.bad && zipw_add(zw, nm, rl.b, rl.n);
        free(rl.b);
        if (!s->notes) continue;
        buf_f(
            &b,
            XMLHDR
            "<p:notes %s><p:cSld><p:spTree>" GRPHDR
            "<p:sp><p:nvSpPr><p:cNvPr id=\"2\" name=\"Notes\"/><p:cNvSpPr/><p:nvPr><p:ph type=\"body\" idx=\"1\"/></p:nvPr></p:nvSpPr>"
            "<p:spPr/><p:txBody><a:bodyPr/><a:lstStyle/>",
            NS);
        for (const char *t = s->notes; t;) {
            const char *e = strchr(t, '\n');
            buf_s(&b, "<a:p><a:r><a:t>");
            put_escaped(&b, t, e ? (int)(e - t) : (int)strlen(t));
            buf_s(&b, "</a:t></a:r></a:p>");
            t = e ? e + 1 : NULL;
        }
        buf_s(&b, "</p:txBody></p:sp></p:spTree></p:cSld></p:notes>");
        snprintf(nm, sizeof nm, "ppt/notesSlides/notesSlide%d.xml", i + 1);
        FLUSH(nm);
        buf_f(
            &b,
            XMLHDR
            "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
            "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/notesMaster\" Target=\"../notesMasters/notesMaster1.xml\"/>"
            "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/slide\" Target=\"../slides/slide%d.xml\"/>"
            "</Relationships>",
            i + 1);
        snprintf(nm, sizeof nm, "ppt/notesSlides/_rels/notesSlide%d.xml.rels", i + 1);
        FLUSH(nm);
    }
    free(b.b);
    if (!ok) {
        zipw_free(zw);
        free(zw);
        return 0;
    }
    ok = zipw_save(zw, path);
    free(zw);
    if (ok) deck_modified = 0;
    (void)nimg;
    return ok;
}
