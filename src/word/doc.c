#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include "doc.h"
#include <time.h>
#include "docx.h"
#include "spell.h"
#include "autofix.h"
#include "gfx.h"

Doc D;
const char *const WATERMARKS[NWATERMARKS] = {"", "DRAFT", "CONFIDENTIAL", "SAMPLE"};
Page PG = {595.f, 842.f, 72.f, 72.f, 72.f, 72.f};
Pos caret, anchor;
Fmt curfmt;
int doc_modified;
int doc_pages = 1;
float doc_height;

/* ------------------------------------------------------------ format table */
#define MAXFMT 4096
static Fmt ftab[MAXFMT];
static int nfmt;

Fmt fmt_default(void)
{
    Fmt f = {.size2 = 22};
    return f;
}
Fmt fmt_of(u16 id)
{
    return id < nfmt ? ftab[id] : ftab[0];
}
int fmt_face(Fmt f)
{
    return FACE(f.font & 1, f.flags & F_B, f.flags & F_I);
} /* fonts: 0 Calibri 1 Times 2 Arial 3 Cambria */

u16 fmt_intern(Fmt f)
{
    if (!nfmt) {
        ftab[0] = fmt_default();
        nfmt = 1;
    }
    for (int i = 0; i < nfmt; i++)
        if (!memcmp(&ftab[i], &f, sizeof f)) return i;
    if (nfmt >= MAXFMT) return 0;
    ftab[nfmt] = f;
    return nfmt++;
}

/* --------------------------------------------------------------- paragraphs */
DocPic doc_pics[MAXPICS];
int doc_npics;
char doc_notes[MAXNOTES][NOTELEN];
char doc_authors[MAXNOTES][AUTHORLEN];
static int nnotes;
char *doc_feet[MAXFEET];
u8 doc_feet_end[MAXFEET];
static int nfeet;

int doc_foot_add(const char *text, int end)
{
    if (nfeet >= MAXFEET) return 0;
    char *copy = strdup(text);
    if (!copy) return 0;
    doc_feet[nfeet] = copy;
    doc_feet_end[nfeet] = end != 0;
    return ++nfeet;
}

u8 doc_note_add(const char *s)
{
    if (nnotes >= MAXNOTES) return 0;
    snprintf(doc_notes[nnotes], NOTELEN, "%s", s);
    doc_authors[nnotes][0] = 0;
    return (u8)++nnotes;
}

int ed_set_note(const char *s)
{
    u8 n = 0;
    u8 had = D.p[caret.p].note;
    if (*s && !(n = doc_note_add(s))) return 0;
    if (n && had) memcpy(doc_authors[n - 1], doc_authors[had - 1], AUTHORLEN);
    D.p[caret.p].note = n;
    doc_modified = 1;
    return 1;
}

int pic_add(u8 *data, long n)
{
    if (doc_npics >= MAXPICS) {
        free(data);
        return 0;
    }
    doc_pics[doc_npics] = (DocPic){data, n};
    return ++doc_npics;
}

static void para_init(Para *p)
{
    memset(p, 0, sizeof *p);
    p->cap = 16;
    p->t = malloc(p->cap * 4);
    p->f = malloc(p->cap * 2);
    if (!p->t || !p->f) {
        free(p->t);
        free(p->f);
        p->t = NULL;
        p->f = NULL;
        p->cap = 0;
    }
    p->after = 8.f;
    p->dirty = 1;
}

static void para_free(Para *p)
{
    free(p->t);
    free(p->f);
    free(p->ln);
}

static int para_reserve(Para *p, int need)
{
    if (need <= p->cap) return 1;
    int nc = p->cap ? p->cap : 16;
    while (nc < need)
        nc *= 2;
    u32 *t = realloc(p->t, nc * 4);
    if (!t) return 0;
    p->t = t;
    u16 *f = realloc(p->f, nc * 2);
    if (!f) return 0;
    p->f = f;
    p->cap = nc;
    return 1;
}

static void para_copy_props(Para *d, const Para *s)
{
    d->align = s->align;
    d->spread = s->spread;
    d->indent = s->indent;
    d->inw = s->inw, d->hangw = s->hangw, d->inq = s->inq, d->inkind = s->inkind;
    d->first = s->first;
    d->firstw = s->firstw;
    d->drop = s->drop;
    d->tabs = s->tabs;

    d->tbl = s->tbl;

    d->style = s->style;
    d->list = s->list;
    d->before = s->before;
    d->after = s->after;
}

int doc_ins_para(int at)
{
    if (D.n + 1 > D.cap) {
        int nc = D.cap ? D.cap * 2 : 64;
        Para *p = realloc(D.p, nc * sizeof(Para));
        if (!p) return 0;
        D.p = p;
        D.cap = nc;
    }
    memmove(&D.p[at + 1], &D.p[at], (D.n - at) * sizeof(Para));
    para_init(&D.p[at]);
    D.n++;
    return 1;
}

static void doc_del_para(int at)
{
    para_free(&D.p[at]);
    memmove(&D.p[at], &D.p[at + 1], (D.n - at - 1) * sizeof(Para));
    D.n--;
}

static char *links[255];
static int nlinks;

#define MAXMARKS 4000
static char *marks[MAXMARKS];
static int nmarks;

int mark_keep(const char *names)
{
    for (int i = 0; i < nmarks; i++)
        if (!strcmp(marks[i], names)) return i + 1;
    if (!names[0] || nmarks >= MAXMARKS || !(marks[nmarks] = strdup(names))) return 0;
    return ++nmarks;
}

const char *mark_names(int id)
{
    return id > 0 && id <= nmarks ? marks[id - 1] : "";
}

int mark_find(const char *name, int len)
{
    for (int i = 0; i < D.n; i++)
        for (const char *m = mark_names(D.p[i].mark); *m;) {
            int n = (int)strcspn(m, " ");
            if ((int)strcspn(m, " ~") == len && !strncmp(m, name, len)) return i;
            m += n + (m[n] == ' ');
        }
    return -1;
}

int link_add(const char *url)
{
    if (!url || !url[0]) return 0;
    for (int i = 0; i < nlinks; i++)
        if (!strcmp(links[i], url)) return i + 1;
    if (nlinks >= 255 || !(links[nlinks] = strdup(url))) return 0;
    return ++nlinks;
}

const char *link_url(int id)
{
    return id > 0 && id <= nlinks ? links[id - 1] : "";
}

int link_count(void)
{
    return nlinks;
}

TabSet doc_tabs[MAXTABSETS];
static int ntabsets;

static int doc_generation; /* goes up with every new or opened document */

void doc_reset(void)
{
    doc_tracking = 0, ed_rev = 0;
    ntabsets = 0;
    while (nlinks)
        free(links[--nlinks]);
    for (int i = 0; i < D.n; i++)
        para_free(&D.p[i]);
    D.n = 0;
    for (int i = 0; i < doc_npics; i++)
        free(doc_pics[i].data);
    doc_npics = 0;
    nnotes = 0;
    while (nfeet) {
        free(doc_feet[--nfeet]);
        doc_feet[nfeet] = NULL;
    }
    doc_generation++;
    PG = (Page){595.f, 842.f, 72.f, 72.f, 72.f, 72.f};
    doc_ins_para(0);
    caret.p = caret.i = anchor.p = anchor.i = 0;
    curfmt = fmt_default();
    if (!nfmt) fmt_intern(curfmt);
    doc_modified = 0;
    doc_layout();
}

/* ---------------------------------------------------------------- styles */
static void style_props(int st, float *before, float *after, int *size2, int *bold, u32 *color)
{
    *before = 0;
    *after = 8;
    *size2 = 22;
    *bold = 0;
    *color = 0;
    switch (st) {
    case ST_TITLE:
        *after = 4;
        *size2 = 56;
        break;
    case ST_H1:
        *before = 12;
        *after = 0;
        *size2 = 32;
        *color = 0x2F5496;
        break;
    case ST_H2:
        *before = 2;
        *after = 0;
        *size2 = 26;
        *color = 0x2F5496;
        break;
    case ST_H3:
        *before = 2;
        *after = 0;
        *size2 = 24;
        *color = 0x1F3763;
        break;
    }
}

/* ---------------------------------------------------------------- layout */
int indent_from_file(const Para *p)
{
    return !p->list && (p->inw || p->hangw) && p->indent == p->inq && p->first == p->inkind;
}
float para_indent(const Para *p)
{
    if (indent_from_file(p)) {
        int tw = p->inw - (p->first == 2 ? p->hangw : 0);
        return tw > 0 ? tw / 20.0f : 0;
    }
    return (p->list ? 36.f : 0.f) + p->indent * 36.f;
}

static u32 up(u32 c);
static struct {
    char font[32];
    u32 code;
} syms[SYM_LAST - SYM_FIRST + 1]; /* for the whole run: copied text may outlive its document */
static int nsyms;

u32 sym_char(const char *font, u32 code)
{
    if (!font || strlen(font) >= sizeof syms[0].font) return 0;
    for (int i = 0; i < nsyms; i++)
        if (syms[i].code == code && !strcmp(syms[i].font, font)) return SYM_FIRST + i;
    if (nsyms >= (int)(sizeof syms / sizeof syms[0])) return 0;
    snprintf(syms[nsyms].font, sizeof syms[0].font, "%s", font);
    syms[nsyms].code = code;
    return SYM_FIRST + nsyms++;
}

int sym_named(u32 cp, const char **font, u32 *code)
{
    if (cp < SYM_FIRST || cp >= SYM_FIRST + nsyms) return 0;
    *font = syms[cp - SYM_FIRST].font;
    *code = syms[cp - SYM_FIRST].code;
    return 1;
}

u32 shown_char(u32 c, Fmt f)
{
    const char *font;
    u32 code;
    if (sym_named(c, &font, &code)) /* we have none of those fonts: an arrow for their arrows, else a bullet */
        return code == 0xF0E0 || code == 0xF0E8 || code == 0xF0D8 || code == 0xF0AE ? 0x2192 : 0x2022;
    if (c == 0x2011) return '-';                   /* the hyphen a line may not break at */
    if (c == 0x2610) return 0x25A1;                /* our typefaces have no tick boxes: hollow for empty, */
    if (c == 0x2611 || c == 0x2612) return 0x25A0; /* solid for ticked */
    return f.flags & (F_CAPS | F_SMALL) ? up(c) : c;
}

float char_pt(u32 c, Fmt f)
{
    return fmt_pt(f) * (f.flags & F_SMALL && !(f.flags & F_CAPS) && up(c) != c ? 0.75f : 1.0f);
}


int tabset_add(const TabSet *t)
{
    if (!t->n) return 0;
    for (int i = 0; i < ntabsets; i++)
        if (!memcmp(&doc_tabs[i], t, sizeof *t)) return i + 1;
    if (ntabsets >= MAXTABSETS) return 0;
    doc_tabs[ntabsets] = *t;
    return ++ntabsets;
}

/* the paragraph's first stop past xcur, or -1 */
static int stop_after(const Para *p, float xcur)
{
    if (!p->tabs || p->tbl) return -1;
    const TabSet *t = &doc_tabs[p->tabs - 1];
    int best = -1;
    for (int k = 0; k < t->n; k++)
        if (t->pos[k] / 20.0f - p->indent * 36.0f > xcur + 0.5f && (best < 0 || t->pos[k] < t->pos[best])) best = k;
    return best;
}

int tab_leader(const Para *p, int i, float xcur)
{
    int k = p->t[i] == '\t' ? stop_after(p, xcur) : -1;
    return k < 0 ? 0 : doc_tabs[p->tabs - 1].lead[k];
}

static float adv_at(const Para *p, int i, float xcur);

/* how far the tab at i has to reach: to its own stop, else to the next half inch */
float tab_adv(const Para *p, int i, float xcur)
{
    int k = stop_after(p, xcur);
    if (k < 0) return (floorf(xcur / 36.f) + 1.f) * 36.f - xcur;
    const TabSet *t = &doc_tabs[p->tabs - 1];
    float to = t->pos[k] / 20.0f - p->indent * 36.0f - xcur;
    if (t->kind[k] != TAB_LEFT) { /* what follows is set against the stop */
        float w = 0;
        for (int j = i + 1; j < p->len && p->t[j] != '\t' && p->t[j] != '\n'; j++) {
            if (t->kind[k] == TAB_DECIMAL && p->t[j] == '.') break;
            w += adv_at(p, j, 0);
        }
        to -= t->kind[k] == TAB_CENTER ? w / 2 : w;
    }
    return to > 0 ? to : 0;
}

static void touch(int p);

/* the height of one of the lines beside a drop cap, going by the letter after it */
static float drop_line(const Para *p)
{
    Fmt f = fmt_of(p->f[1]);
    int face = fmt_face(f);
    return (gfx_ascent_em(face) + gfx_descent_em(face)) * char_pt(p->t[1], f) * LINE_MULT *
           (p->spread ? p->spread / 10.0f : 1);
}

float drop_fall(const Para *p)
{
    return 2 * drop_line(p);
}

float drop_size(const Para *p)
{
    if (!p->drop || p->tbl || p->list || p->pic || p->len < 2 || p->t[0] <= ' ' || p->t[1] == '\n') return 0;
    return (drop_fall(p) + 0.7f * char_pt(p->t[1], fmt_of(p->f[1]))) / 0.72f; /* capitals stand 0.72 of the size */
}

int ed_drop_cap(void)
{
    Para *p = &D.p[caret.p];
    if (p->tbl || p->list || p->pic || (!p->drop && (p->len < 2 || p->t[0] <= ' '))) return -1;
    p->drop = !p->drop;
    touch(caret.p);
    return p->drop;
}

static float adv_at(const Para *p, int i, float xcur)
{
    u32 c = p->t[i];
    float big = i ? 0 : drop_size(p);
    if (big) return gfx_adv_em(fmt_face(fmt_of(p->f[0])), shown_char(c, fmt_of(p->f[0]))) * big + 3;
    Fmt f = fmt_of(p->f[i]);
    if (c == '\t') return tab_adv(p, i, xcur);
    if (c == '\n') return 0;
    if (c == 0xAD) return 0; /* a hyphen only for when the word is split, which we do not do */
    return gfx_adv_em(fmt_face(f), shown_char(c, f)) * char_pt(c, f) * fmt_widen(f) + f.track / 20.0f;
}

static u32 fills[255];
static int nfills;

u8 fill_add(u32 rgb)
{
    rgb = (rgb & 0xFFFFFF) | 0x1000000;
    for (int i = 0; i < nfills; i++)
        if (fills[i] == rgb) return i + 1;
    if (nfills >= 255) return 0;
    fills[nfills++] = rgb;
    return nfills;
}

u32 cell_fill(const Para *p, int col)
{
    return p->tbl && col >= 0 && col < 32 && p->fill[col] ? fills[p->fill[col] - 1] : 0;
}

float cell_x(const Para *p, int col, float total)
{
    long before = 0, all = 0;
    for (int k = 0; k < p->tbl && k < 32; k++) {
        if (!p->colw[k]) return total * col / p->tbl; /* not all known: even */
        if (k < col) before += p->colw[k];
        all += p->colw[k];
    }
    return p->tbl <= 32 && all ? total * before / all : total * col / p->tbl;
}

int cell_joined(const Para *p, int col, int up)
{
    if (!p->tbl || col < 0 || col >= p->tbl || col >= 32 || !(((up ? p->joinup : p->joinl) >> col) & 1)) return 0;
    if (!up && !col) return 0;
    int at = 0;
    for (int k = 0; k < col; k++) {
        while (at < p->len && p->t[at] != '\t')
            at++;
        at++;
    }
    return at >= p->len || (p->t[at] == '\t' && col < p->tbl - 1); /* something typed in it stands on its own */
}

int cell_across(const Para *p, int col)
{
    int n = 1;
    while (cell_joined(p, col + n, 0))
        n++;
    return n;
}

/* the cells of a table row side by side, each wrapping in its own width */
static void table_break(Para *p, float avail)
{
    float inner, tallest = 0, high[32];
    int at = 0;
    p->nln = 0;
    for (int col = 0; col < p->tbl && at <= p->len; col++) {
        int end = at;
        while (end < p->len && (p->t[end] != '\t' || col == p->tbl - 1))
            end++;
        float left = cell_x(p, col, avail);
        inner = cell_x(p, col + cell_across(p, col), avail) - left - 2 * CELL_PAD;
        if (inner < 4) inner = 4;
        float yoff = CELL_PAD;
        int start = at, hard;
        do {
            float x = 0, asc = 0, desc = 0;
            int i = start, brk = -1;
            hard = 0;
            for (; i < end; i++) {
                if (p->t[i] == '\n') {
                    i++;
                    hard = 1;
                    break;
                }
                float w = adv_at(p, i, x);
                if (x + w > inner && i > start && p->t[i] != ' ') {
                    if (brk > start) i = brk;
                    break;
                }
                x += w;
                if (p->t[i] == ' ') brk = i + 1;
            }
            float wvis = 0;
            for (int k = start; k < i; k++) {
                Fmt f = fmt_of(p->f[k]);
                int face = fmt_face(f);
                float pt = fmt_pt(f);
                float ka = gfx_ascent_em(face) * pt, kd = gfx_descent_em(face) * pt;
                if (ka > asc) asc = ka;
                if (kd > desc) desc = kd;
                if (p->t[k] != '\n') wvis += adv_at(p, k, wvis);
            }
            if (asc == 0) {
                Fmt f = start > 0 && start <= p->len ? fmt_of(p->f[start - 1]) : fmt_default();
                asc = gfx_ascent_em(fmt_face(f)) * fmt_pt(f);
                desc = gfx_descent_em(fmt_face(f)) * fmt_pt(f);
            }
            if (p->nln + 1 > p->lncap) {
                int nc = p->lncap ? p->lncap * 2 : 8;
                Ln *l = realloc(p->ln, nc * sizeof(Ln));
                if (!l) return;
                p->ln = l;
                p->lncap = nc;
            }
            Ln *l = &p->ln[p->nln++];
            float space = inner - wvis;
            if (space < 0) space = 0;
            *l = (Ln){start,
                      hard ? i - 1 : i,
                      wvis,
                      (asc + desc) * LINE_MULT,
                      asc * LINE_MULT,
                      left + CELL_PAD +
                          (p->align == AL_CENTER  ? space / 2
                           : p->align == AL_RIGHT ? space
                                                  : 0),
                      0,
                      yoff,
                      (u8)col};
            yoff += l->h;
            start = i;
        } while (start < end || hard);
        if (yoff + CELL_PAD > tallest) tallest = yoff + CELL_PAD;
        if (col < 32) high[col] = yoff + CELL_PAD;
        at = end + 1;
    }
    if (p->minh / 20.0f > tallest) tallest = p->minh / 20.0f;
    for (int i = 0; i < p->nln; i++) { /* text set in the middle or at the foot of a cell moves down */
        Ln *l = &p->ln[i];
        if (l->col >= 32 || !((p->vmid | p->vend) >> l->col & 1)) continue;
        l->yoff += (tallest - high[l->col]) * (p->vend >> l->col & 1 ? 1.0f : 0.5f);
    }
    p->rowh = tallest;
    p->dirty = 0;
}

static void para_break(Para *p)
{
    float avail = col_width() - para_indent(p) - p->rind / 20.0f;
    if (avail < 20) avail = 20;
    p->nln = 0;
    if (p->tbl) {
        table_break(p, avail);
        return;
    }
    if (p->pic) {
        float k = p->pw > avail ? avail / p->pw : 1, high = (PG.h - PG.mt - PG.mb);
        if (p->ph * k > high) k = high / p->ph;
        if (!p->lncap) {
            p->ln = malloc(sizeof(Ln));
            if (!p->ln) return;
            p->lncap = 1;
        }
        float w = p->pw * k;
        float lx = p->align == AL_CENTER ? (avail - w) / 2 : p->align == AL_RIGHT ? avail - w : 0;
        p->ln[0] = (Ln){0, 0, w, p->ph * k, p->ph * k, lx, 0};
        p->nln = 1;
        p->dirty = 0;
        return;
    }
    int start = 0, hard = 0;
    do {
        float x = 0, brkx = 0;
        /* the first line's indent, or a hanging one on the lines after it */
        float big = drop_size(p);
        float lead = !big && !p->list && (p->first == 1 ? !start : p->first == 2 && start)
                         ? p->first == 1 && p->firstw             ? p->firstw / 20.0f
                           : p->first == 2 && indent_from_file(p) ? p->hangw / 20.0f
                                                                  : 36
                         : 0;
        if (big && (p->nln == 1 || p->nln == 2)) lead = adv_at(p, 0, 0); /* beside the tall letter */
        float room = avail - lead > 20 ? avail - lead : 20;
        int brk = -1;
        hard = 0;
        float asc = 0, desc = 0;
        int i = start, end = -1;
        for (; i < p->len; i++) {
            u32 c = p->t[i];
            Fmt f = fmt_of(p->f[i]);
            int face = fmt_face(f);
            float pt = fmt_pt(f);
            float a = gfx_ascent_em(face) * pt, d = gfx_descent_em(face) * pt;
            if (c == '\n') {
                end = i + 1;
                hard = 1;
                break;
            }
            float adv = adv_at(p, i, x);
            if (x + adv > room + 0.01f && i > start && c != ' ') {
                if (brk >= 0) {
                    end = brk;
                    i = brk;
                    x = brkx; /* rewind metrics */
                } else
                    end = i;
                break;
            }
            x += adv;
            if (a > asc) asc = a;
            if (d > desc) desc = d;
            if (c == ' ' || c == '\t' || c == '-') {
                brk = i + 1;
                brkx = x;
            }
        }
        if (end < 0) end = i;
        /* an overlong space run stays on the line */
        if (end > p->len) end = p->len;
        /* recompute width, ascent and descent for the chosen range */
        x = 0;
        asc = desc = 0;
        float wvis = 0;
        for (int k = start; k < end; k++) {
            Fmt f = fmt_of(p->f[k]);
            int face = fmt_face(f);
            float pt = fmt_pt(f);
            float a = gfx_ascent_em(face) * pt, d = gfx_descent_em(face) * pt;
            if (a > asc && !(big && !k)) asc = a;
            if (d > desc && !(big && !k)) desc = d;
            if (p->t[k] == '\n') continue;
            x += adv_at(p, k, x);
            if (p->t[k] != ' ') wvis = x;
        }
        if (asc == 0) { /* empty line: use the format at the paragraph end */
            Fmt f = p->len ? fmt_of(p->f[p->len - 1]) : fmt_default();
            int face = fmt_face(f);
            float pt = fmt_pt(f);
            asc = gfx_ascent_em(face) * pt;
            desc = gfx_descent_em(face) * pt;
        }
        if (p->nln + 1 > p->lncap) {
            int nc = p->lncap ? p->lncap * 2 : 4;
            Ln *l = realloc(p->ln, nc * sizeof(Ln));
            if (!l) break;
            p->ln = l;
            p->lncap = nc;
        }
        Ln *l = &p->ln[p->nln++];
        l->start = start;
        l->end = end;
        l->w = wvis;
        l->asc = asc * LINE_MULT;
        l->h = (asc + desc) * LINE_MULT * (p->spread ? p->spread / 10.0f : 1);
        l->x = p->align == AL_CENTER ? (room - wvis) / 2 : p->align == AL_RIGHT ? room - wvis : 0;
        if (l->x < 0) l->x = 0;
        l->x += lead;
        l->absy = 0;
        l->sp = 0;
        l->jend = 0;
        /* justified: every line but the last, and one broken by hand, reaches both margins */
        if (p->align == AL_JUSTIFY && end > start && end < p->len && p->t[end - 1] != '\n') {
            int jend = end, spaces = 0, tabs = 0;
            while (jend > start && p->t[jend - 1] == ' ')
                jend--;
            for (int k = start; k < jend; k++)
                spaces += p->t[k] == ' ', tabs += p->t[k] == '\t';
            if (spaces && !tabs && room > wvis) {
                l->sp = (room - wvis) / spaces;
                l->jend = jend;
                l->w = room;
            }
        }
        /* skip the spaces the break left at the start of the next line */
        start = end;
    } while (start < p->len || hard);
    p->dirty = 0;
}

void foot_label(int n, int end, char *out, int size);

void page_label(int k, char *out, int size)
{
    int n = k + (PG.numfrom ? PG.numfrom - 1 : 1);
    if ((PG.numfmt == 1 || PG.numfmt == 2) && n > 0 && n < 400) {
        foot_label(n, 1, out, size);
        for (char *c = out; PG.numfmt == 2 && *c; c++)
            *c -= 'a' - 'A';
    } else if (PG.numfmt >= 3 && n > 0 && n <= 26 * 8 && size > 9) { /* z, then aa, bb */
        int len = (n - 1) / 26 + 1;
        memset(out, (PG.numfmt == 4 ? 'A' : 'a') + (n - 1) % 26, len);
        out[len] = 0;
    } else
        snprintf(out, size, "%d", n);
}

void foot_label(int n, int end, char *out, int size)
{
    if (!end) {
        snprintf(out, size, "%d", n);
        return;
    }
    static const char *const unit[] = {"c", "xc", "l", "xl", "x", "ix", "v", "iv", "i"}; /* endnotes go i, ii */
    static const int worth[] = {100, 90, 50, 40, 10, 9, 5, 4, 1};
    int at = 0;
    out[0] = 0;
    for (int i = 0; i < 9; i++)
        while (n >= worth[i] && at + 3 < size) {
            at += snprintf(out + at, size - at, "%s", unit[i]);
            n -= worth[i];
        }
}

static int foot_of(const Para *p, int k)
{
    return fmt_of(p->f[k]).foot;
}

void ed_number_feet(void)
{
    if (!nfeet) return;
    int count[2] = {0, 0};
    for (int i = 0; i < D.n; i++) {
        Para *p = &D.p[i];
        for (int k = 0; k < p->len;) {
            int id = foot_of(p, k), m = k + 1;
            if (!id || id > nfeet) {
                k++;
                continue;
            }
            while (m < p->len && foot_of(p, m) == id)
                m++;
            int end = doc_feet_end[id - 1];
            char label[16];
            foot_label(++count[end], end, label, sizeof label);
            int len = (int)strlen(label), same = len == m - k;
            for (int j = 0; same && j < len; j++)
                same = p->t[k + j] == (u32)label[j];
            if (!same) {
                u16 fid = p->f[k];
                if (!para_reserve(p, p->len - (m - k) + len)) return;
                memmove(p->t + k + len, p->t + m, (p->len - m) * sizeof *p->t);
                memmove(p->f + k + len, p->f + m, (p->len - m) * sizeof *p->f);
                for (int j = 0; j < len; j++)
                    p->t[k + j] = (u8)label[j], p->f[k + j] = fid;
                p->len += len - (m - k);
                p->dirty = 1;
                Pos *at[2] = {&caret, &anchor};
                for (int a = 0; a < 2; a++)
                    if (at[a]->p == i && at[a]->i > k) at[a]->i = at[a]->i >= m ? at[a]->i + len - (m - k) : k + len;
            }
            k += len;
        }
    }
}

int ed_foot_here(void)
{
    const Para *p = &D.p[caret.p];
    int id = caret.i < p->len ? foot_of(p, caret.i) : 0;
    if (!id && caret.i > 0 && caret.i <= p->len) id = foot_of(p, caret.i - 1);
    return id <= nfeet ? id : 0;
}

int ed_foot_insert(const char *text, int end)
{
    int id = doc_foot_add(text, end);
    if (!id) return 0;
    Fmt was = curfmt, mark = curfmt;
    mark.foot = id;
    mark.link = 0;
    mark.flags = (mark.flags & ~F_SUB) | F_SUP;
    curfmt = mark;
    ed_insert_cp('1');
    curfmt = was;
    ed_number_feet();
    doc_modified = 1;
    return id;
}

/* takes away the number the caret is at, and so the note */
void ed_foot_remove(void)
{
    int id = ed_foot_here();
    if (!id) return;
    const Para *p = &D.p[caret.p];
    int k = caret.i < p->len && foot_of(p, caret.i) == id ? caret.i : caret.i - 1, m = k + 1;
    while (k > 0 && foot_of(p, k - 1) == id)
        k--;
    while (m < p->len && foot_of(p, m) == id)
        m++;
    anchor.p = caret.p, anchor.i = k;
    caret.i = m;
    ed_delete_sel();
    ed_number_feet();
}

/* a note's words are never changed once made, so that Undo only has to restore the number that points at them */
void ed_foot_set(int id, const char *text)
{
    if (id < 1 || id > nfeet || !strcmp(doc_feet[id - 1], text)) return;
    int to = doc_foot_add(text, doc_feet_end[id - 1]);
    if (!to) return;
    for (int i = 0; i < D.n; i++)
        for (int k = 0; k < D.p[i].len; k++) {
            Fmt f = fmt_of(D.p[i].f[k]);
            if (f.foot != id) continue;
            f.foot = to;
            D.p[i].f[k] = fmt_intern(f);
            D.p[i].dirty = 1;
        }
    doc_modified = 1;
}

/* whether two neighbouring paragraphs close up: the same kind, and the one asking for it */
static int closes_up(int asks, int other)
{
    return other >= 0 && other < D.n && D.p[asks].keep & KEEP_TIGHT && D.p[asks].style == D.p[other].style &&
           D.p[asks].list == D.p[other].list;
}

static int keeps_next(const Para *p)
{
    return (p->style >= ST_H1 && p->style <= ST_H3) || p->keep & KEEP_NEXT;
}

/* what a heading needs under it on the same page: any headings after it, then two lines of what they head */
static float heading_keeps(int pi)
{
    float need = 0;
    for (int i = pi; i < D.n && i < pi + 6; i++) {
        Para *p = &D.p[i];
        if (i > pi && (p->pagebreak || p->tbl)) return i == pi + 1 ? 0 : need;
        if (p->dirty || !p->nln) para_break(p);
        int head = keeps_next(p);
        if (i > pi) need += p->before;
        /* text of three lines or fewer cannot be split, so all of it has to follow */
        for (int li = 0; li < p->nln && (head || li < 2 || p->nln <= 3 || p->keep & KEEP_LINES); li++)
            need += p->ln[li].h;
        if (!head) return need;
        need += p->after;
    }
    return need;
}

/* The line to start the next column before, going on from line li at height y; past the last when the rest fits.
 * No line of a paragraph is left alone at the foot or the head of a column, as Word does by default. */
static int column_break(const Para *p, int li, float y, float high)
{
    int k = li;
    while (k < p->nln && !(y + p->ln[k].h > high + 0.01f && y > 0))
        y += p->ln[k++].h;
    if (k == p->nln) return k;
    if (p->nln - k < 2) k = p->nln - 2; /* take one more over, so that two go together */
    if (k - li < 2) return li;          /* too few would be left: take them all over */
    return k;
}

void doc_layout(void)
{
    ed_number_feet();
    float contentH = PG.h - PG.mt - PG.mb;
    float y = 0;
    int page = 0, column = 0;
    float across = col_width() + COL_GAP;
#define NEXT_COLUMN()                                                                                                  \
    do {                                                                                                               \
        if (PG.two && !column)                                                                                         \
            column = 1;                                                                                                \
        else                                                                                                           \
            page++, column = 0;                                                                                        \
        y = 0;                                                                                                         \
    } while (0)
    int heading = -1; /* the row to repeat, while inside a table that asks for it */
    for (int pi = 0; pi < D.n; pi++) {
        Para *p = &D.p[pi];
        if (p->dirty || !p->nln) para_break(p);
        p->repeat = 0;
        if (!p->tbl)
            heading = -1;
        else if (!pi || D.p[pi - 1].tbl != p->tbl)
            heading = p->heads ? pi : -1;
        if ((p->pagebreak || (!p->tbl && docx_starts_page(pi))) && (y > 0 || column)) {
            page++;
            y = 0;
            column = 0;
        }
        if (p->tbl) { /* a row stays on one page */
            if (y + p->rowh > contentH + 0.01f && y > 0) {
                NEXT_COLUMN();
                if (heading >= 0 && pi != heading && D.p[heading].rowh + p->rowh <= contentH) {
                    p->repeat = heading + 1;
                    y = D.p[heading].rowh;
                }
            }
            for (int li = 0; li < p->nln; li++) {
                p->ln[li].absy = page * (PG.h + PAGE_GAP) + PG.mt + y + p->ln[li].yoff;
                p->ln[li].cx0 = column * across;
            }
            y += p->rowh;
            continue;
        }
        if (y > 0 && !closes_up(pi, pi - 1)) y += p->before;
        /* a drop cap and the three lines beside it stay together, even when the paragraph is shorter */
        float tall = drop_size(p) ? 3 * drop_line(p) : 0, used = 0;
        if (tall && y > 0 && y + tall > contentH + 0.01f) NEXT_COLUMN();
        if (y > 0 && p->keep & KEEP_LINES) {
            float all = 0;
            for (int li = 0; li < p->nln; li++)
                all += p->ln[li].h;
            if (all <= contentH && y + all > contentH + 0.01f) NEXT_COLUMN();
        }
        if (y > 0 && keeps_next(p)) {
            float need = heading_keeps(pi);
            if (need <= contentH && y + need > contentH + 0.01f) NEXT_COLUMN();
        }
        int brk = tall || p->pic ? p->nln : column_break(p, 0, y, contentH);
        if (!brk && y > 0) { /* none of it may stay behind */
            NEXT_COLUMN();
            brk = column_break(p, 0, y, contentH);
        }
        for (int li = 0; li < p->nln; li++) {
            Ln *l = &p->ln[li];
            if (y > 0 && (li == brk || y + l->h > contentH + 0.01f)) {
                NEXT_COLUMN();
                brk = tall || p->pic ? p->nln : column_break(p, li, y, contentH);
            }
            l->cx0 = column * across;
            l->absy = page * (PG.h + PAGE_GAP) + PG.mt + y;
            y += l->h;
            used += l->h;
        }
        if (used < tall) y += tall - used;
        if (!closes_up(pi, pi + 1)) y += p->after;
    }
    doc_pages = page + 1;
    doc_height = doc_pages * (PG.h + PAGE_GAP);
#undef NEXT_COLUMN
}

float line_x_at(const Para *p, const Ln *l, int idx)
{
    float x = 0;
    for (int k = l->start; k < idx && k < l->end; k++)
        x += adv_at(p, k, x) + ln_stretch(l, p->t[k], k);
    return PG.ml + l->cx0 + para_indent(p) + l->x + x;
}

/* a list item's place among its neighbours on the same level; deeper ones do not count or interrupt */
int para_number(int pi)
{
    int n = 1, level = D.p[pi].indent;
    for (int i = pi - 1; i >= 0 && D.p[i].list; i--) {
        if (D.p[i].indent > level) continue;
        if (D.p[i].indent < level || D.p[i].list != 2) break;
        n++;
    }
    return n;
}

static int find_ln(const Para *p, int idx)
{
    for (int i = 0; i < p->nln - 1; i++) {
        if (idx < p->ln[i].end) return i;
        /* a line's end is the next one's start when it only wrapped; at a line break or a cell wall it is its own */
        if (idx == p->ln[i].end && p->ln[i + 1].start != idx) return i;
    }
    return p->nln - 1;
}

int pos_to_view(Pos pos, float *x, float *absy, float *h)
{
    if (pos.p < 0 || pos.p >= D.n) return 0;
    Para *p = &D.p[pos.p];
    if (!p->nln) return 0;
    int li = find_ln(p, pos.i);
    Ln *l = &p->ln[li];
    if (x) *x = line_x_at(p, l, pos.i);
    if (absy) *absy = l->absy;
    if (h) *h = l->h;
    return 1;
}

/* the line under a point when the page has two columns: lines run down one, then the other */
static int two_col_hit(float x, float absy, int *pi, int *li)
{
    float step = PG.h + PAGE_GAP;
    int want = (int)floorf(absy / step) * 2 + (x > PG.ml + col_width() + COL_GAP / 2);
    int found = 0;
    for (int i = 0; i < D.n; i++)
        for (int k = 0; k < D.p[i].nln; k++) {
            const Ln *l = &D.p[i].ln[k];
            int at = (int)floorf(l->absy / step) * 2 + (l->cx0 > 0);
            if (at < want || (at == want && l->absy <= absy) || !found) *pi = i, *li = k, found = 1;
        }
    return found;
}

Pos view_to_pos(float x, float absy)
{
    Pos r = {0, 0};
    if (!D.n) return r;
    /* binary search the last paragraph whose first line starts at or above absy */
    int lo = 0, hi = D.n - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (D.p[mid].nln && D.p[mid].ln[0].absy <= absy)
            lo = mid;
        else
            hi = mid - 1;
    }
    int hit_li = 0;
    if (PG.two && !two_col_hit(x, absy, &lo, &hit_li)) return r;
    Para *p = &D.p[lo];
    if (!p->nln) return r;
    int li = 0;
    if (p->tbl) {
        int col = 0;
        while (col + 1 < p->tbl && x - PG.ml - p->ln[0].cx0 >= cell_x(p, col + 1, col_width()))
            col++;
        while (cell_joined(p, col, 0)) /* a click anywhere on a merged cell goes to its words */
            col--;
        li = p->nln - 1;
        for (int i = 0, found = 0; i < p->nln; i++)
            if (p->ln[i].col == col && (!found || p->ln[i].absy <= absy)) li = i, found = 1;
    } else
        for (int i = 0; i < p->nln; i++)
            if (p->ln[i].absy <= absy) li = i;
    if (PG.two && !p->tbl) li = hit_li;
    Ln *l = &p->ln[li];
    float cx = PG.ml + l->cx0 + para_indent(p) + l->x;
    int idx = l->start;
    for (; idx < l->end && idx < p->len; idx++) {
        if (p->t[idx] == '\n') break;
        float a = adv_at(p, idx, cx - PG.ml - l->cx0 - para_indent(p) - l->x) + ln_stretch(l, p->t[idx], idx);
        if (x < cx + a / 2) break;
        cx += a;
    }
    /* past the end of a wrapped line: that position is the next line's start, so stop a letter short */
    if (li + 1 < p->nln && idx == l->end && idx > l->start && p->ln[li + 1].start == idx && p->t[idx - 1] != '\n' &&
        (!p->tbl || p->ln[li + 1].col == l->col))
        idx--;
    r.p = lo;
    r.i = idx > p->len ? p->len : idx; /* the lines may be from before the last edit */
    return r;
}

/* ---------------------------------------------------------------- undo */
typedef struct {
    Doc d;
    Pos c, a;
    Page pg;
} Snap;
#define MAXUNDO 24
static Snap ustack[MAXUNDO], rstack[MAXUNDO];
static int nu, nr;

static int snap_take(Snap *s)
{
    s->d.n = s->d.cap = D.n;
    s->d.p = malloc(D.n * sizeof(Para));
    if (!s->d.p) {
        s->d.n = s->d.cap = 0;
        return 0;
    }
    for (int i = 0; i < D.n; i++) {
        Para *a = &D.p[i], *b = &s->d.p[i];
        *b = *a;
        b->t = malloc(a->len * 4 + 4);
        b->f = malloc(a->len * 2 + 2);
        if (!b->t || !b->f) {
            free(b->t);
            free(b->f);
            s->d.n = i;
            for (int k = 0; k < i; k++) {
                free(s->d.p[k].t);
                free(s->d.p[k].f);
            }
            free(s->d.p);
            s->d.p = NULL;
            s->d.n = s->d.cap = 0;
            return 0;
        }
        if (a->len > 0) {
            memcpy(b->t, a->t, a->len * 4);
            memcpy(b->f, a->f, a->len * 2);
        }
        b->cap = a->len;
        if (!b->cap) b->cap = 1;
        b->ln = NULL;
        b->nln = b->lncap = 0;
        b->dirty = 1;
    }
    s->c = caret;
    s->a = anchor;
    s->pg = PG;
    return 1;
}

static void snap_free(Snap *s)
{
    for (int i = 0; i < s->d.n; i++) {
        free(s->d.p[i].t);
        free(s->d.p[i].f);
    }
    free(s->d.p);
    s->d.p = NULL;
    s->d.n = 0;
}

static void snap_restore(Snap *s)
{
    for (int i = 0; i < D.n; i++)
        para_free(&D.p[i]);
    free(D.p);
    D = s->d;
    for (int i = 0; i < D.n; i++) {
        Para *p = &D.p[i];
        if (p->cap < 16) { /* keep the doubling invariant in para_reserve */
            u32 *nt = realloc(p->t, 16 * 4);
            u16 *nf = realloc(p->f, 16 * 2);
            if (nt) p->t = nt;
            if (nf) p->f = nf;
            if (nt && nf) p->cap = 16;
        }
    }
    s->d.p = NULL;
    s->d.n = 0;
    caret = s->c;
    anchor = s->a;
    PG = s->pg;
    doc_layout();
}

void undo_clear(void)
{
    for (int i = 0; i < nu; i++)
        snap_free(&ustack[i]);
    for (int i = 0; i < nr; i++)
        snap_free(&rstack[i]);
    nu = nr = 0;
}

static void drop_oldest(Snap *st, int *n)
{
    snap_free(&st[0]);
    memmove(&st[0], &st[1], (*n - 1) * sizeof(Snap));
    (*n)--;
}

void undo_checkpoint(void)
{
    for (int i = 0; i < nr; i++)
        snap_free(&rstack[i]);
    nr = 0;
    if (nu == MAXUNDO) drop_oldest(ustack, &nu);
    if (snap_take(&ustack[nu])) nu++;
}

void undo(void)
{
    if (!nu) return;
    if (nr == MAXUNDO) drop_oldest(rstack, &nr);
    if (!snap_take(&rstack[nr])) return;
    nr++;
    nu--;
    snap_restore(&ustack[nu]);
    doc_modified = 1;
}

void redo(void)
{
    if (!nr) return;
    if (nu == MAXUNDO) drop_oldest(ustack, &nu);
    if (!snap_take(&ustack[nu])) return;
    nu++;
    nr--;
    snap_restore(&rstack[nr]);
    doc_modified = 1;
}

int can_undo(void)
{
    return nu > 0;
}
int can_redo(void)
{
    return nr > 0;
}

/* ------------------------------------------------------------------- editing */
static int pos_cmp(Pos a, Pos b)
{
    return a.p != b.p ? a.p - b.p : a.i - b.i;
}
int ed_has_sel(void)
{
    return pos_cmp(caret, anchor) != 0;
}

void ed_sel_range(Pos *a, Pos *b)
{
    if (pos_cmp(caret, anchor) <= 0) {
        *a = caret;
        *b = anchor;
    } else {
        *a = anchor;
        *b = caret;
    }
}

static void touch(int pi)
{
    if (pi >= 0 && pi < D.n) D.p[pi].dirty = 1;
    doc_modified = 1;
}

static int raw_insert(Pos at, u32 cp, u16 fid)
{
    Para *p = &D.p[at.p];
    if (!para_reserve(p, p->len + 1)) return 0;
    memmove(p->t + at.i + 1, p->t + at.i, (p->len - at.i) * 4);
    memmove(p->f + at.i + 1, p->f + at.i, (p->len - at.i) * 2);
    p->t[at.i] = cp;
    p->f[at.i] = fid;
    p->len++;
    touch(at.p);
    return 1;
}

static int raw_split(Pos at)
{
    if (!doc_ins_para(at.p + 1)) return 0;
    Para *a = &D.p[at.p], *b = &D.p[at.p + 1];
    para_copy_props(b, a);
    if (a->style != ST_NORMAL && at.i == a->len) {
        b->style = ST_NORMAL;
        b->before = 0;
        b->after = 8;
    }
    int rest = a->len - at.i;
    if (!para_reserve(b, rest ? rest : 1)) {
        doc_del_para(at.p + 1);
        return 0;
    }
    if (rest > 0) {
        memcpy(b->t, a->t + at.i, rest * 4);
        memcpy(b->f, a->f + at.i, rest * 2);
    }
    b->len = rest;
    a->len = at.i;
    a->dirty = b->dirty = 1;
    b->pagebreak = 0;
    /* cut in two, the line stays under the lower half; Enter at the end leaves it where it is */
    b->hr = rest || a->hr == 2 ? a->hr : 0; /* both halves of a boxed paragraph stay boxed */
    if (rest && a->hr != 2) a->hr = 0;
    b->shade = a->shade;
    /* the tall letter stays with the first one */
    b->drop = !a->len && rest ? a->drop : 0;
    if (b->drop) a->drop = 0;
    /* split at its very start, the comment goes with the text */
    b->note = !a->len && rest ? a->note : 0;
    if (b->note) a->note = 0;
    b->mark = !a->len && rest ? a->mark : 0; /* a bookmark goes with the text it is on */
    b->box = a->box;
    b->prev = a->prev, a->prev = 0; /* the break there was goes on ending the second half */
    b->sect = a->sect, a->sect = 0; /* and a section ends where its last line does */
    if (b->mark) a->mark = 0;
    doc_modified = 1;
    return 1;
}

static int raw_join(int pi) /* merge paragraph pi+1 into pi */
{
    Para *a = &D.p[pi], *b = &D.p[pi + 1];
    if (!para_reserve(a, a->len + b->len + 1)) return 0;
    if (!a->len && !a->pic && !a->tbl && !b->tbl) { /* only an empty line goes: the one below keeps its looks */
        para_copy_props(a, b);
        a->mark = a->mark ? a->mark : b->mark;
        a->pagebreak |= b->pagebreak;
        a->hr = b->hr;
        a->shade = b->shade;
        a->drop = b->drop;
        a->heads = 0;
        a->box = b->box;
    }
    memcpy(a->t + a->len, b->t, b->len * 4);
    memcpy(a->f + a->len, b->f, b->len * 2);
    a->len += b->len;
    if (!a->note) a->note = b->note;
    if (!a->mark) a->mark = b->mark;
    if (b->sect) a->sect = b->sect;
    a->prev = b->prev;
    if (a->len)
        a->pic = 0;
    else if (!a->pic)
        a->pic = b->pic, a->pw = b->pw, a->ph = b->ph, a->align = b->align;
    memcpy(a->crop, b->crop, sizeof a->crop);
    a->dirty = 1;
    doc_del_para(pi + 1);
    doc_modified = 1;
    return 1;
}

static int raw_delete_range(Pos a, Pos b)
{
    if (a.p == b.p) {
        Para *p = &D.p[a.p];
        if (p->tbl) {
            int k = a.i;
            for (int i = a.i; i < p->len; i++)
                if (i >= b.i || p->t[i] == '\t') p->t[k] = p->t[i], p->f[k] = p->f[i], k++;
            p->len = k;
            touch(a.p);
            return 1;
        }
        memmove(p->t + a.i, p->t + b.i, (p->len - b.i) * 4);
        memmove(p->f + a.i, p->f + b.i, (p->len - b.i) * 2);
        p->len -= b.i - a.i;
        touch(a.p);
        return 1;
    }
    int table = 0;
    for (int k = a.p; k <= b.p; k++)
        table |= D.p[k].tbl;
    if (table) {
        /* A row is never joined to anything: what is selected in the two end paragraphs is emptied out of them (a
           row keeps its walls), whole paragraphs and rows in between go, and so does an end row selected entirely. */
        int whole_a = a.i == 0, whole_b = b.i == D.p[b.p].len;
        for (int k = b.p - 1; k > a.p; k--)
            doc_del_para(k);
        Para *first = &D.p[a.p], *last = &D.p[a.p + 1];
        if (first->tbl) {
            int n = a.i;
            for (int i = a.i; i < first->len; i++)
                if (first->t[i] == '\t') first->t[n] = first->t[i], first->f[n] = first->f[i], n++;
            first->len = n;
        } else
            first->len = a.i;
        int n = 0;
        for (int i = 0; i < last->len; i++)
            if (i >= b.i || (last->tbl && last->t[i] == '\t')) last->t[n] = last->t[i], last->f[n] = last->f[i], n++;
        last->len = n;
        touch(a.p);
        touch(a.p + 1);
        if (last->tbl && whole_b) doc_del_para(a.p + 1);
        if (D.p[a.p].tbl && whole_a && D.n > 1) doc_del_para(a.p);
        doc_modified = 1;
        return 1;
    }
    Para *pa = &D.p[a.p], *pb = &D.p[b.p];
    int rest = pb->len - b.i;
    if (!para_reserve(pa, a.i + rest + 1)) return 0;
    if (!a.i && !b.i && !pa->tbl && !pb->tbl) { /* whole lines went: the one left keeps its looks */
        para_copy_props(pa, pb);
        pa->pagebreak |= pb->pagebreak;
        pa->hr = pb->hr;
        pa->shade = pb->shade;
        pa->drop = pb->drop;
        pa->pic = pb->pic, pa->pw = pb->pw, pa->ph = pb->ph;
        memcpy(pa->crop, pb->crop, sizeof pa->crop);
        pa->note = pb->note;
        pa->mark = pb->mark;
        pa->sect = pb->sect;
        pa->box = pb->box;
        pa->heads = 0;
    }
    pa->len = a.i;
    if (rest > 0) {
        memcpy(pa->t + a.i, pb->t + b.i, rest * 4);
        memcpy(pa->f + a.i, pb->f + b.i, rest * 2);
    }
    pa->len = a.i + rest;
    if (pa->len) pa->pic = 0;
    pa->dirty = 1;
    for (int k = b.p; k > a.p; k--)
        doc_del_para(k);
    doc_modified = 1;
    return 1;
}

static int raw_join(int pi);
static void strike(Pos a, Pos *b);

void ed_delete_sel(void)
{
    if (!ed_has_sel()) return;
    Pos a, b;
    ed_sel_range(&a, &b);
    if (doc_tracking) {
        strike(a, &b);
        caret = anchor = b; /* what was struck out is still there, so typing goes after it */
        return;
    }
    if (!raw_delete_range(a, b)) return;
    if (a.p >= D.n) a = (Pos){D.n - 1, D.p[D.n - 1].len}; /* the rows it began in are gone */
    if (a.i > D.p[a.p].len) a.i = D.p[a.p].len;
    caret = anchor = a;
}

static Fmt fmt_at_caret(void)
{
    Para *p = &D.p[caret.p];
    if (p->len == 0) return curfmt;
    Fmt f = fmt_of(p->f[caret.i > 0 ? caret.i - 1 : 0]);
    /* typing carries a link on only from inside it */
    if (f.link && (caret.i <= 0 || caret.i >= p->len || fmt_of(p->f[caret.i]).link != f.link)) f.link = 0;
    /* and a field likewise: what is typed after it is not part of it */
    if (f.rtl >> 2 && (caret.i <= 0 || caret.i >= p->len || fmt_of(p->f[caret.i]).rtl >> 2 != f.rtl >> 2)) f.rtl &= 3;
    if (f.foot) f.foot = 0, f.flags &= ~F_SUP;
    return f;
}

Rev doc_revs[MAXREV];
int doc_nrevs, doc_tracking;
u16 ed_rev;

u16 doc_rev_keep(const char *who, const char *when)
{
    for (int i = 0; i < doc_nrevs; i++)
        if (!strcmp(doc_revs[i].who, who) && !strncmp(doc_revs[i].when, when, sizeof doc_revs[i].when - 1))
            return i + 1;
    if (doc_nrevs == MAXREV) return MAXREV; /* a very long history shares its last entry */
    snprintf(doc_revs[doc_nrevs].who, sizeof doc_revs[0].who, "%s", who);
    snprintf(doc_revs[doc_nrevs].when, sizeof doc_revs[0].when, "%s", when);
    return ++doc_nrevs;
}

#define ME "WiiWord"
/* the mark for what is typed or struck out now */
static u16 cur_mark(void)
{
    if (!doc_tracking) return ed_rev;
    char day[24] = "";
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    if (tm) strftime(day, sizeof day, "%Y-%m-%dT00:00:00Z", tm);
    return doc_rev_keep(ME, day);
}

static void set_rev(Para *p, int i, u16 rev)
{
    Fmt f = fmt_of(p->f[i]);
    f.rev = rev;
    p->f[i] = fmt_intern(f);
    p->dirty = 1;
    doc_modified = 1;
}

/* takes letter i of a paragraph out, with nothing recorded */
static void drop_letter(Para *p, int i)
{
    memmove(p->t + i, p->t + i + 1, (p->len - i - 1) * sizeof *p->t);
    memmove(p->f + i, p->f + i + 1, (p->len - i - 1) * sizeof *p->f);
    p->len--;
    p->dirty = 1;
    doc_modified = 1;
}

/* strikes a range out while changes are tracked: what was typed as a change itself really goes, the rest stays
 * with a line through it. Ends of lines are not tracked, so the lines stay apart. Returns the letters that went */
static int mine_only(u16 rev)
{
    return (rev & 255) && !(rev >> 8) && !strcmp(doc_revs[(rev & 255) - 1].who, ME);
}

/* the break after line k is taken out while tracking: one typed as a change really goes. 1 if the lines joined */
static int strike_break(int k)
{
    if (k + 1 >= D.n || D.p[k].tbl || D.p[k + 1].tbl) return 0;
    if (mine_only(D.p[k].prev)) return raw_join(k);
    if (!(D.p[k].prev >> 8)) {
        D.p[k].prev |= (cur_mark() & 255) << 8;
        D.p[k].dirty = 1;
        doc_modified = 1;
    }
    return 0;
}

static void strike(Pos a, Pos *end)
{
    Pos b = *end;
    u16 mine = cur_mark();
    for (int k = a.p; k <= b.p && k < D.n; k++) {
        Para *p = &D.p[k];
        int from = k == a.p ? a.i : 0, to = k == b.p ? b.i : p->len;
        for (int i = (to > p->len ? p->len : to) - 1; i >= from; i--) {
            if (p->tbl && p->t[i] == '\t') continue;
            u16 rev = fmt_of(p->f[i]).rev;
            if (mine_only(rev)) {
                drop_letter(p, i);
                if (k == b.p) end->i--;
            } else if (!(rev >> 8))
                set_rev(p, i, rev | (mine & 255) << 8);
        }
    }
    for (int k = b.p - 1; k >= a.p; k--) {
        int len = D.p[k].len;
        if (!strike_break(k)) continue;
        if (end->p == k + 1) end->i += len;
        end->p--;
    }
}

static int mark_of(Pos at)
{
    if (at.i >= D.p[at.p].len || (D.p[at.p].tbl && D.p[at.p].t[at.i] == '\t')) return 0;
    return fmt_of(D.p[at.p].f[at.i]).rev;
}

int ed_changes_resolve(int accept, int all)
{
    Pos a = {0, 0}, b = {D.n - 1, D.p[D.n - 1].len};
    if (!all && ed_has_sel())
        ed_sel_range(&a, &b);
    else if (!all) { /* the run of one change round the caret */
        a = b = caret;
        int rev = mark_of(caret);
        if (!rev && caret.i > 0) a.i = b.i = caret.i - 1, rev = mark_of(a);
        if (!rev && !(caret.i >= D.p[caret.p].len && D.p[caret.p].prev)) return 0;
        if (!rev) a = b = caret;
        while (rev && a.i > 0 && mark_of((Pos){a.p, a.i - 1}) == rev)
            a.i--;
        while (rev && b.i < D.p[b.p].len && mark_of(b) == rev)
            b.i++;
    }
    int n = 0;
    /* the breaks: those inside what is taken in, and the one the change at the cursor reaches */
    int upto = all || b.i >= D.p[b.p].len ? b.p : b.p - 1;
    if (ed_has_sel() && !all) upto = b.p - 1;
    for (int k = b.p; k >= a.p; k--) {
        Para *p = &D.p[k];
        int from = k == a.p ? a.i : 0, to = k == b.p ? b.i : p->len;
        int went = 0;
        for (int i = (to > p->len ? p->len : to) - 1; i >= from; i--) {
            u16 rev = mark_of((Pos){k, i});
            if (!rev) continue;
            n++;
            if (accept ? rev >> 8 : rev & 255)
                drop_letter(p, i), went++;
            else
                set_rev(p, i, 0);
        }
        if (p->tbl && went && D.n > 1) { /* a row that was nothing but the change goes with it */
            int left = 0;
            while (left < p->len && p->t[left] == '\t')
                left++;
            if (left == p->len) {
                doc_del_para(k);
                continue;
            }
        }
        if (k <= upto && p->prev) {
            n++;
            if ((accept ? p->prev >> 8 : p->prev & 255) && k + 1 < D.n && !p->tbl && !D.p[k + 1].tbl)
                raw_join(k);
            else
                p->prev = 0, p->dirty = 1, doc_modified = 1;
        }
    }
    if (a.p >= D.n) a.p = D.n - 1;
    if (a.i > D.p[a.p].len) a.i = D.p[a.p].len;
    if (n) caret = anchor = a;
    return n;
}

int ed_change_next(void)
{
    Pos at = caret.p > anchor.p || (caret.p == anchor.p && caret.i > anchor.i) ? caret : anchor;
    for (int step = 0; step <= D.n; step++) {
        int k = (at.p + step) % D.n;
        int i;
        for (i = step ? 0 : at.i; i < D.p[k].len; i++) {
            int rev = mark_of((Pos){k, i});
            if (!rev) continue;
            anchor = (Pos){k, i};
            while (i < D.p[k].len && mark_of((Pos){k, i}) == rev)
                i++;
            caret = (Pos){k, i};
            return 1;
        }
        if (D.p[k].prev && k + 1 < D.n && !(step == 0 && anchor.p == k && anchor.i >= D.p[k].len)) {
            anchor = (Pos){k, D.p[k].len};
            caret = (Pos){k + 1, 0};
            return 1;
        }
    }
    return 0;
}

void ed_insert_cp(u32 cp)
{
    if (cp < 32 && cp != '\t' && cp != '\n') return;
    ed_delete_sel();
    if (D.p[caret.p].tbl && cp == '\t') cp = ' '; /* a tab would be another wall */
    if (D.p[caret.p].pic) ed_newline();           /* text goes under a picture, not in it */
    Fmt f = curfmt;
    f.rev = cur_mark(); /* never the mark of the letters beside it */
    if (!raw_insert(caret, cp, fmt_intern(f))) return;
    caret.i++;
    anchor = caret;
}

void ed_insert_utf8(const char *s)
{
    u32 c;
    while ((c = gfx_utf8_next(&s))) {
        if (D.p[caret.p].tbl && (c == '\n' || c == '\t'))
            ed_insert_cp(c == '\t' ? ' ' : '\n');
        else if (c == '\n')
            ed_newline();
        else if (c == '\r')
            continue;
        else
            ed_insert_cp(c);
    }
}

void ed_newline(void)
{
    if (ed_has_sel()) {
        ed_delete_sel();
        if (D.p[caret.p].tbl) { /* the selection went back into a cell: a new line of the cell */
            ed_insert_cp('\n');
            return;
        }
    }
    if (!raw_split(caret)) return;
    if (doc_tracking && !D.p[caret.p].tbl) D.p[caret.p].prev = cur_mark() & 255;
    caret.p++;
    caret.i = 0;
    anchor = caret;
}

void ed_backspace(void)
{
    if (ed_has_sel()) {
        ed_delete_sel();
        return;
    }
    if (!D.p[caret.p].tbl && caret.i == 0 && caret.p > 0 && D.p[caret.p - 1].tbl) {
        /* an empty line under a table goes; text does not join the last row */
        if (!D.p[caret.p].len && caret.p + 1 < D.n) doc_del_para(caret.p), doc_modified = 1;
        caret.p--;
        caret.i = D.p[caret.p].len;
        anchor = caret;
        doc_layout();
        return;
    }
    if (D.p[caret.p].tbl && (caret.i == 0 || D.p[caret.p].t[caret.i - 1] == '\t')) {
        ed_move(MV_LEFT, 0); /* never through a cell wall */
        return;
    }
    if (D.p[caret.p].pic) { /* the picture goes, its empty line stays */
        D.p[caret.p].pic = 0;
        D.p[caret.p].dirty = 1;
        doc_modified = 1;
    } else if (caret.i > 0) {
        Pos a = {caret.p, caret.i - 1};
        if (doc_tracking)
            strike(a, &caret);
        else if (!raw_delete_range(a, caret))
            return;
        caret = anchor = a;
    } else if (caret.p > 0) {
        int len = D.p[caret.p - 1].len;
        if (doc_tracking && !D.p[caret.p - 1].tbl && !D.p[caret.p].tbl) {
            strike_break(caret.p - 1);
            caret.p--;
            caret.i = len;
            anchor = caret;
            return;
        }
        if (!raw_join(caret.p - 1)) return;
        caret.p--;
        caret.i = len;
        anchor = caret;
    }
}

void ed_delete(void)
{
    if (ed_has_sel()) {
        ed_delete_sel();
        return;
    }
    Para *p = &D.p[caret.p];
    if (p->tbl && (caret.i >= p->len || p->t[caret.i] == '\t')) return;
    if (!p->tbl && caret.i >= p->len && p->len && caret.p + 1 < D.n && D.p[caret.p + 1].tbl) return;
    if (p->pic) {
        p->pic = 0;
        p->dirty = 1;
        doc_modified = 1;
    } else if (caret.i < p->len) {
        Pos b = {caret.p, caret.i + 1};
        if (!doc_tracking)
            raw_delete_range(caret, b);
        else {
            int had = p->len;
            strike(caret, &b);
            if (p->len == had) caret.i++, anchor = caret; /* struck through: on to the next */
        }
    } else if (caret.p + 1 < D.n) {
        if (doc_tracking && !p->tbl && !D.p[caret.p + 1].tbl) {
            if (!strike_break(caret.p)) caret.p++, caret.i = 0, anchor = caret;
        } else
            raw_join(caret.p);
    }
}

static float goalx = -1;

static int is_word(u32 c)
{
    return c > ' ' && c != '.' && c != ',' && c != ';' && c != ':' && c != '!' && c != '?';
}

Pos word_bounds(Pos p, Pos *end)
{
    Para *pa = &D.p[p.p];
    int a = p.i, b = p.i;
    if (a >= pa->len && a > 0) a = b = pa->len - 1 < 0 ? 0 : pa->len - 1;
    int w = a < pa->len && is_word(pa->t[a]);
    while (a > 0 && (is_word(pa->t[a - 1]) == w) && pa->t[a - 1] != '\n')
        a--;
    while (b < pa->len && (is_word(pa->t[b]) == w) && pa->t[b] != '\n')
        b++;
    Pos s = {p.p, a};
    *end = (Pos){p.p, b};
    return s;
}

void ed_move(int dir, int extend)
{
    doc_layout(); /* a key before this one in the same frame may have changed the text */
    Para *p = &D.p[caret.p];
    float x, y, h;
    int keepgoal = 0;
    switch (dir) {
    case MV_LEFT:
        if (!extend && ed_has_sel()) {
            Pos a, b;
            ed_sel_range(&a, &b);
            caret = a;
            break;
        }
        if (caret.i > 0)
            caret.i--;
        else if (caret.p > 0) {
            caret.p--;
            caret.i = D.p[caret.p].len;
        }
        break;
    case MV_RIGHT:
        if (!extend && ed_has_sel()) {
            Pos a, b;
            ed_sel_range(&a, &b);
            caret = b;
            break;
        }
        if (caret.i < p->len)
            caret.i++;
        else if (caret.p + 1 < D.n) {
            caret.p++;
            caret.i = 0;
        }
        break;
    case MV_WORDL:
        while (caret.i > 0 && !is_word(p->t[caret.i - 1]))
            caret.i--;
        while (caret.i > 0 && is_word(p->t[caret.i - 1]))
            caret.i--;
        break;
    case MV_WORDR:
        while (caret.i < p->len && is_word(p->t[caret.i]))
            caret.i++;
        while (caret.i < p->len && !is_word(p->t[caret.i]))
            caret.i++;
        break;
    case MV_UP:
    case MV_DOWN: {
        if (!pos_to_view(caret, &x, &y, &h)) break;
        int li = find_ln(p, caret.i);
        if (goalx < 0) goalx = x - p->ln[li].cx0; /* measured within the column */
        int tp = caret.p, tli = li;
        if (dir == MV_UP) {
            if (li > 0)
                tli = li - 1;
            else if (caret.p > 0) {
                tp = caret.p - 1;
                tli = D.p[tp].nln - 1;
            } else {
                caret.i = 0;
                break;
            }
        } else {
            if (li + 1 < p->nln)
                tli = li + 1;
            else if (caret.p + 1 < D.n) {
                tp = caret.p + 1;
                tli = 0;
            } else {
                caret.i = p->len;
                break;
            }
        }
        int cell = p->tbl && p->nln ? p->ln[li].col : -1; /* in a table, up and down stay in their column */
        int in_cell = cell >= 0 && tli != li && tp == caret.p && p->ln[tli].col == cell;
        if (cell < 0 && D.p[tp].tbl) { /* coming in from the text: the cell under where the caret was */
            int c = 0;
            for (int q = 0; q < D.p[tp].nln; q++)
                if (D.p[tp].ln[q].col > c && PG.ml + D.p[tp].ln[q].x <= goalx + 8) c = D.p[tp].ln[q].col;
            for (int q = 0; q < D.p[tp].nln; q++)
                if (D.p[tp].ln[q].col == c) {
                    tli = q;
                    if (dir == MV_DOWN) break;
                }
        }
        if (cell >= 0 && !in_cell) { /* off the top or bottom of the cell: the same cell of the next row */
            tp = caret.p + (dir == MV_UP ? -1 : 1);
            if (tp < 0 || tp >= D.n) break;
            tli = dir == MV_UP ? D.p[tp].nln - 1 : 0;
            for (int q = 0; D.p[tp].tbl && q < D.p[tp].nln; q++)
                if (D.p[tp].ln[q].col == cell) {
                    tli = q;
                    if (dir == MV_DOWN) break;
                }
        }
        if (tli >= 0 && tli < D.p[tp].nln) {
            Ln *tl = &D.p[tp].ln[tli];
            if (D.p[tp].tbl) { /* as far along the cell's line as before */
                int along = cell >= 0 ? caret.i - p->ln[li].start : 0;
                if (along > tl->end - tl->start) along = tl->end - tl->start;
                caret = (Pos){tp, tl->start + (along > 0 ? along : 0)};
            } else
                caret = view_to_pos(goalx + tl->cx0, tl->absy + tl->h * 0.5f);
        }
        keepgoal = 1;
        break;
    }
    case MV_PGUP:
    case MV_PGDN: {
        if (!pos_to_view(caret, &x, &y, &h)) break;
        if (goalx < 0) goalx = x;
        float dy = dir == MV_PGUP ? -(PG.h - PG.mt - PG.mb) : (PG.h - PG.mt - PG.mb);
        float ny = y + dy;
        if (ny < 0) {
            caret.p = caret.i = 0;
            break;
        }
        caret = view_to_pos(goalx, ny);
        keepgoal = 1;
        break;
    }
    case MV_HOME: {
        if (!p->nln) doc_layout();
        int li = find_ln(p, caret.i);
        caret.i = (li >= 0) ? p->ln[li].start : 0;
        break;
    }
    case MV_END: {
        if (!p->nln) doc_layout();
        int li = find_ln(p, caret.i);
        if (li < 0) {
            caret.i = p->len;
            break;
        }
        caret.i = p->ln[li].end;
        /* the end of a wrapped line is the next one's start, so stop a letter (usually the space) short */
        if (li + 1 < p->nln && caret.i > p->ln[li].start && p->ln[li + 1].start == caret.i &&
            p->t[caret.i - 1] != '\n' && (!p->tbl || p->ln[li + 1].col == p->ln[li].col))
            caret.i--;
        if (caret.i > 0 && p->t[caret.i - 1] == '\n') caret.i--;
        break;
    }
    case MV_DOCSTART:
        caret.p = caret.i = 0;
        break;
    case MV_DOCEND:
        caret.p = D.n - 1;
        caret.i = D.p[caret.p].len;
        break;
    }
    if (!keepgoal) goalx = -1;
    if (!extend) anchor = caret;
    if (D.p[caret.p].len) curfmt = fmt_at_caret();
}

void ed_select_all(void)
{
    anchor.p = anchor.i = 0;
    caret.p = D.n - 1;
    caret.i = D.p[caret.p].len;
}

/* ---------------------------------------------------------------- formatting */
typedef void (*FmtFn)(Fmt *f, void *arg);

static void apply_fmt(FmtFn fn, void *arg)
{
    if (!ed_has_sel()) {
        fn(&curfmt, arg);
        return;
    }
    Pos a, b;
    ed_sel_range(&a, &b);
    for (int pi = a.p; pi <= b.p; pi++) {
        Para *p = &D.p[pi];
        int s = pi == a.p ? a.i : 0, e = pi == b.p ? b.i : p->len;
        for (int i = s; i < e; i++) {
            Fmt f = fmt_of(p->f[i]);
            fn(&f, arg);
            p->f[i] = fmt_intern(f);
        }
        touch(pi);
    }
    Pos c = caret;
    if (c.i > 0 || c.p > 0) curfmt = fmt_at_caret();
}

static int sel_all_have(int flag)
{
    if (!ed_has_sel()) return curfmt.flags & flag;
    Pos a, b;
    ed_sel_range(&a, &b);
    for (int pi = a.p; pi <= b.p; pi++) {
        Para *p = &D.p[pi];
        int s = pi == a.p ? a.i : 0, e = pi == b.p ? b.i : p->len;
        for (int i = s; i < e; i++)
            if (!(fmt_of(p->f[i]).flags & flag)) return 0;
    }
    return 1;
}

const u32 hl_colors[HL_COUNT] = {0xFFF05A, 0x00FF00, 0x00FFFF, 0xFF00FF, 0x0000FF, 0xFF0000, 0x000080, 0x008080,
                                 0x008000, 0x800080, 0x800000, 0x808000, 0x808080, 0xC0C0C0, 0x000000};
const char *const hl_names[HL_COUNT] = {"Yellow",   "Bright green", "Turquoise", "Pink",       "Blue",
                                        "Red",      "Dark blue",    "Teal",      "Green",      "Violet",
                                        "Dark red", "Olive",        "Grey",      "Light grey", "Black"};
const char *const hl_words[HL_COUNT] = {"yellow",  "green",      "cyan",     "magenta",   "blue",
                                        "red",     "darkBlue",   "darkCyan", "darkGreen", "darkMagenta",
                                        "darkRed", "darkYellow", "darkGray", "lightGray", "black"};

static void fn_flag(Fmt *f, void *arg)
{
    int v = *(int *)arg;
    if (v > 0)
        f->flags |= v;
    else
        f->flags &= ~(-v);
    if (!(f->flags & F_HL)) f->hl = 0;
}
static void fn_hl(Fmt *f, void *arg)
{
    int which = *(int *)arg;
    if (which < 0 || which >= HL_COUNT) {
        f->flags &= ~F_HL;
        f->hl = 0;
    } else {
        f->flags |= F_HL;
        f->hl = which;
    }
}
void ed_highlight(int which)
{
    apply_fmt(fn_hl, &which);
}
static void fn_size(Fmt *f, void *arg)
{
    f->size2 = *(int *)arg;
}
static void fn_font(Fmt *f, void *arg)
{
    f->font = *(int *)arg;
    f->face = 0;
}
static void fn_color(Fmt *f, void *arg)
{
    f->color = *(u32 *)arg;
}

void ed_toggle(int flag)
{
    int v = sel_all_have(flag) ? -flag : flag;
    if (flag == F_U) { /* the plain button gives a plain line, whatever kind was there before */
        ed_underline(v > 0 ? 0 : -1);
        return;
    }
    if (v > 0 && (flag == F_SUP || flag == F_SUB)) { /* one or the other */
        int other = -(flag == F_SUP ? F_SUB : F_SUP);
        apply_fmt(fn_flag, &other);
    }
    apply_fmt(fn_flag, &v);
}

static void fn_uline(Fmt *f, void *arg)
{
    int kind = *(const int *)arg;
    f->flags &= ~(F_U | F_DBLU);
    f->uline = 0;
    if (kind == -2)
        f->flags |= F_DBLU;
    else if (kind >= 0)
        f->flags |= F_U, f->uline = kind;
}

void ed_underline(int kind)
{
    apply_fmt(fn_uline, &kind);
}

static void fn_set(Fmt *f, void *arg)
{
    u8 link = f->link, foot = f->foot; /* a format given to text does not move its links or notes */
    *f = *(Fmt *)arg;
    f->link = link;
    f->foot = foot;
    if (foot) f->flags |= F_SUP;
}

static void fn_link(Fmt *f, void *arg)
{
    f->link = (u8) * (const int *)arg;
}

void ed_set_link(int id)
{
    if (ed_has_sel()) apply_fmt(fn_link, &id);
}

int ed_link_at_caret(void)
{
    const Para *p = &D.p[caret.p];
    int id = caret.i < p->len ? fmt_of(p->f[caret.i]).link : 0;
    return id ? id : caret.i > 0 && caret.i <= p->len ? fmt_of(p->f[caret.i - 1]).link : 0;
}

/* where the tick box beside the caret is in its line, or -1; its new number and mark are given back */
static int box_beside(int *field, unsigned *mark)
{
    const Para *p = &D.p[caret.p];
    for (int i = caret.i; i >= caret.i - 1; i--) {
        if (i < 0 || i >= p->len) continue;
        int now = docx_tick(fmt_of(p->f[i]).rtl >> 2, mark);
        if (now) {
            if (field) *field = now;
            return i;
        }
    }
    return -1;
}

/* the run of the line that the drop-down list beside the caret covers; 0 when there is none */
static int list_at(int *from, int *to, char (*out)[64], int max)
{
    const Para *p = &D.p[caret.p];
    for (int i = caret.i; i >= caret.i - 1; i--) {
        if (i < 0 || i >= p->len) continue;
        int field = fmt_of(p->f[i]).rtl >> 2, n = field ? docx_choices(field, out, max) : 0;
        if (!n) continue;
        int a = i, b = i + 1;
        while (a > 0 && fmt_of(p->f[a - 1]).rtl >> 2 == field)
            a--;
        while (b < p->len && fmt_of(p->f[b]).rtl >> 2 == field)
            b++;
        if (from) *from = a, *to = b;
        return n;
    }
    return 0;
}

int ed_choices(char (*out)[64], int max)
{
    return list_at(NULL, NULL, out, max);
}

void ed_choose(const char *text)
{
    static char spare[32][64];
    int from, to;
    if (!list_at(&from, &to, spare, 32)) return;
    Fmt f = fmt_of(D.p[caret.p].f[from]), was = curfmt;
    int dated = docx_dated(f.rtl >> 2); /* a date box says which day it now holds */
    if (dated) f.rtl = (u16)((f.rtl & 3) | dated << 2);
    anchor = (Pos){caret.p, from};
    caret = (Pos){caret.p, to};
    curfmt = f;
    ed_insert_utf8(text);
    curfmt = was;
}

/* the box a place in the text is in, 0 for none */
static int box_at(int p, int i)
{
    int field = i >= 0 && i < D.p[p].len ? fmt_of(D.p[p].f[i]).rtl >> 2 : 0;
    return docx_is_box(field) ? field : 0;
}

static int tick_mark(u32 c)
{
    return c == 0x2610 || c == 0x2611 || c == 0x2612;
}

int ed_next_box(int back)
{
    Pos a, b;
    ed_sel_range(&a, &b);
    int p = back ? a.p : b.p, i = back ? a.i - 1 : b.i;
    int here = ed_has_sel() ? 0 : box_at(caret.p, caret.i - 1);
    if (here && (here == box_at(caret.p, caret.i) || tick_mark(D.p[caret.p].t[caret.i - 1]))) /* past the one in hand */
        while (box_at(p, i) == here)
            i += back ? -1 : 1;
    for (int seen = 0; seen <= D.n; seen++) {
        for (; i >= 0 && i < D.p[p].len; i += back ? -1 : 1) {
            int field = box_at(p, i);
            if (!field) continue;
            int from = i, to = i + 1;
            while (box_at(p, from - 1) == field)
                from--;
            while (box_at(p, to) == field)
                to++;
            caret = (Pos){p, to};
            curfmt = fmt_of(D.p[p].f[from]);
            if (tick_mark(D.p[p].t[from])) { /* not selected: typing would take the box away */
                anchor = caret;
                curfmt.rtl &= 3;
            } else
                anchor = (Pos){p, from}; /* what is typed over it goes into the box */
            return 1;
        }
        p = back ? (p + D.n - 1) % D.n : (p + 1) % D.n;
        i = back ? D.p[p].len - 1 : 0;
    }
    return 0;
}

void ed_box_new(void)
{
    int field = docx_new_box();
    if (!field) return;
    Fmt was = curfmt;
    curfmt.link = 0, curfmt.rtl = (u16)((curfmt.rtl & 3) | field << 2);
    ed_insert_utf8("\u2610");
    curfmt = was;
}

int ed_box_at_caret(void)
{
    unsigned mark;
    return box_beside(NULL, &mark) >= 0;
}

void ed_box_tick(void)
{
    int field;
    unsigned mark;
    int at = box_beside(&field, &mark);
    if (at < 0) return;
    Para *p = &D.p[caret.p];
    Fmt f = fmt_of(p->f[at]);
    f.rtl = (u16)((f.rtl & 3) | field << 2);
    p->f[at] = fmt_intern(f);
    p->t[at] = mark;
    touch(caret.p);
}

void ed_link_change(int id, const char *url)
{
    if (id <= 0 || id > nlinks) return;
    if (url[0]) {
        char *n = strdup(url);
        if (n) free(links[id - 1]), links[id - 1] = n;
    } else
        for (int pi = 0; pi < D.n; pi++) {
            Para *p = &D.p[pi];
            for (int i = 0; i < p->len; i++) {
                Fmt f = fmt_of(p->f[i]);
                if (f.link != id) continue;
                f.link = 0;
                p->f[i] = fmt_intern(f);
                touch(pi);
            }
        }
    curfmt.link = 0;
    doc_modified = 1;
}

void ed_apply(Fmt f)
{
    apply_fmt(fn_set, &f);
    curfmt = f;
}

void ed_clear_format(void)
{
    ed_apply(fmt_default());
}

static u32 up(u32 c)
{
    return (c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) ? c - 32 : c;
}

static u32 down(u32 c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? c + 32 : c;
}

void ed_change_case(void)
{
    Pos a, b;
    if (!ed_has_sel()) { /* the word under the caret */
        Pos e, s = word_bounds(caret, &e);
        anchor = s;
        caret = e;
    }
    ed_sel_range(&a, &b);
    int lowers = 0, uppers = 0;
    for (int pi = a.p; pi <= b.p; pi++) {
        Para *p = &D.p[pi];
        for (int i = pi == a.p ? a.i : 0; i < (pi == b.p ? b.i : p->len); i++) {
            if (down(p->t[i]) != p->t[i]) uppers++;
            if (up(p->t[i]) != p->t[i]) lowers++;
        }
    }
    int mode = !uppers ? 1 : !lowers ? 2 : 0; /* all lower -> UPPER, all upper -> Title, mixed -> lower */
    for (int pi = a.p; pi <= b.p; pi++) {
        Para *p = &D.p[pi];
        for (int i = pi == a.p ? a.i : 0; i < (pi == b.p ? b.i : p->len); i++) {
            int first = i == 0 || p->t[i - 1] == ' ' || p->t[i - 1] == '\t' || p->t[i - 1] == '\n';
            p->t[i] = mode == 1 || (mode == 2 && first) ? up(p->t[i]) : down(p->t[i]);
        }
        touch(pi);
    }
}

static int sel_size(void)
{
    if (ed_has_sel()) {
        Pos a, b;
        ed_sel_range(&a, &b);
        if (a.i < D.p[a.p].len) return fmt_of(D.p[a.p].f[a.i]).size2;
    }
    return curfmt.size2;
}

void ed_size_set(int s2)
{
    if (s2 < 2) s2 = 2;
    if (s2 > 400) s2 = 400;
    apply_fmt(fn_size, &s2);
}

void ed_size_delta(int d)
{
    /* Word-style steps: 8 9 10 10.5 11 12 14 16 18 20 24 28 36 48 72 */
    static const int steps[] = {16, 18, 20, 21, 22, 24, 28, 32, 36, 40, 48, 56, 72, 96, 144};
    int n = sizeof steps / sizeof steps[0], cur = sel_size(), i;
    if (d > 0) {
        for (i = 0; i < n && steps[i] <= cur; i++)
            ;
        ed_size_set(i < n ? steps[i] : cur + 2);
    } else {
        for (i = n - 1; i >= 0 && steps[i] >= cur; i--)
            ;
        ed_size_set(i >= 0 ? steps[i] : cur - 2);
    }
}

void ed_font(int fam)
{
    apply_fmt(fn_font, &fam);
}
void ed_color(u32 rgb)
{
    apply_fmt(fn_color, &rgb);
}

static void for_sel_paras(void (*fn)(Para *, int), int arg)
{
    Pos a, b;
    ed_sel_range(&a, &b);
    for (int pi = a.p; pi <= b.p; pi++) {
        fn(&D.p[pi], arg);
        touch(pi);
    }
}

static void fn_align(Para *p, int a)
{
    p->align = a;
}
static void fn_list(Para *p, int l)
{
    if (p->tbl) return;
    p->list = p->list == l ? 0 : l;
}

static void fn_spacing(Para *p, int s)
{
    p->before = s == 2 ? 12 : 0;
    p->after = s == 0 ? 0 : s == 1 ? 8 : 12;
}

void ed_spacing(int s)
{
    for_sel_paras(fn_spacing, s);
}

static void fn_spread(Para *p, int tenths)
{
    p->spread = tenths == 10 ? 0 : tenths;
}
static void fn_indent(Para *p, int by)
{
    int v = p->indent + by;
    if (!p->tbl) p->indent = v < 0 ? 0 : v > 8 ? 8 : v;
}
void ed_line_spacing(int tenths)
{
    for_sel_paras(fn_spread, tenths);
}
static void fn_hang(Para *p, int on)
{
    if (!p->tbl && !p->list && !p->pic) p->first = on, p->firstw = 0;
}

void ed_hanging(void)
{
    for_sel_paras(fn_hang, D.p[caret.p].first == 2 ? 0 : 2);
}

void ed_indent(int by)
{
    for_sel_paras(fn_indent, by);
}

void ed_align(int a)
{
    for_sel_paras(fn_align, a);
}
void ed_list(int l)
{
    for_sel_paras(fn_list, l);
}

static void fn_style(Para *p, int st)
{
    float before, after;
    int size2, bold;
    u32 color;
    style_props(st, &before, &after, &size2, &bold, &color);
    p->style = st;
    p->before = before;
    p->after = after;
    for (int i = 0; i < p->len; i++) {
        Fmt f = fmt_of(p->f[i]);
        f.size2 = size2;
        f.color = color;
        if (st == ST_NORMAL)
            f.flags &= ~F_B;
        else if (st == ST_H1 || st == ST_H2 || st == ST_H3)
            f.flags |= F_B;
        p->f[i] = fmt_intern(f);
    }
}

void ed_style(int st)
{
    for_sel_paras(fn_style, st);
    float before, after;
    int size2, bold;
    u32 color;
    style_props(st, &before, &after, &size2, &bold, &color);
    curfmt.size2 = size2;
    curfmt.color = color;
}

void ed_pagebreak(void)
{
    ed_delete_sel();
    if (D.p[caret.p].tbl) return; /* a row cannot be split */
    ed_newline();
    D.p[caret.p].pagebreak = 1;
    touch(caret.p);
}

int ed_first_line(int on)
{
    Para *p = &D.p[caret.p];
    if (caret.i || ed_has_sel() || p->tbl || p->list || p->pic || p->first == on) return 0;
    p->first = on;
    p->firstw = 0;
    touch(caret.p);
    return 1;
}

void ed_keep(int which)
{
    int from = caret.p < anchor.p ? caret.p : anchor.p, to = caret.p < anchor.p ? anchor.p : caret.p;
    int on = !(D.p[caret.p].keep & which);
    for (int i = from; i <= to && i < D.n; i++)
        D.p[i].keep = on ? D.p[i].keep | which : D.p[i].keep & ~which;
    doc_modified = 1;
}

void ed_shade(u32 rgb)
{
    Pos a = caret, b = anchor;
    int from = a.p < b.p ? a.p : b.p, to = a.p < b.p ? b.p : a.p;
    Para *here = &D.p[caret.p];
    if (here->tbl && from == to) { /* one row: the cells the selection runs over */
        int lo = 0, hi = 0, first = a.i < b.i ? a.i : b.i, last = a.i < b.i ? b.i : a.i;
        for (int k = 0; k < last && k < here->len; k++)
            if (here->t[k] == '\t') hi++, lo += k < first;
        for (int col = lo; col <= hi && col < here->tbl && col < 32; col++)
            here->fill[col] = rgb ? fill_add(rgb) : 0;
    } else
        for (int i = from; i <= to && i < D.n; i++)
            if (D.p[i].tbl)
                for (int col = 0; col < D.p[i].tbl && col < 32; col++)
                    D.p[i].fill[col] = rgb ? fill_add(rgb) : 0;
            else
                D.p[i].shade = rgb ? rgb | 0x1000000 : 0;
    doc_modified = 1;
}

void ed_toggle_box(void)
{
    Pos a, b;
    if (ed_has_sel())
        ed_sel_range(&a, &b);
    else
        a = b = caret;
    int on = D.p[a.p].hr != 2;
    for (int i = a.p; i <= b.p && i < D.n; i++) {
        if (D.p[i].tbl) continue;
        D.p[i].hr = on ? 2 : 0;
        touch(i);
        doc_modified = 1;
    }
}

void ed_tab_stop(int pos, int kind, int lead)
{
    Pos a, b;
    ed_sel_range(&a, &b);
    for (int pi = a.p; pi <= b.p && pi < D.n; pi++) {
        Para *p = &D.p[pi];
        if (p->tbl) continue; /* a tab there is the wall between two cells */
        TabSet t = {0};
        if (pos >= 0) {
            if (p->tabs) { /* keep the others */
                const TabSet *was = &doc_tabs[p->tabs - 1];
                for (int k = 0; k < was->n && t.n < MAXSTOPS - 1; k++)
                    if (abs(was->pos[k] - pos) > 20)
                        t.pos[t.n] = was->pos[k], t.kind[t.n] = was->kind[k], t.lead[t.n] = was->lead[k], t.n++;
            }
            t.pos[t.n] = pos, t.kind[t.n] = kind, t.lead[t.n] = lead, t.n++;
        }
        p->tabs = tabset_add(&t);
        p->dirty = 1;
    }
    doc_modified = 1;
}

void ed_toggle_line(void)
{
    if (D.p[caret.p].tbl) return;
    D.p[caret.p].hr = !D.p[caret.p].hr;
    touch(caret.p);
}

void ed_set_header(const char *s)
{
    snprintf(PG.header, sizeof PG.header, "%s", s);
    doc_modified = 1;
}

void ed_set_footer(const char *s)
{
    snprintf(PG.footer, sizeof PG.footer, "%s", s);
    doc_modified = 1;
}

/* pictures and lists go under a table the caret is in, not inside it */
static void leave_table(void)
{
    if (!D.p[caret.p].tbl) return;
    while (caret.p + 1 < D.n && D.p[caret.p].tbl)
        caret.p++;
    if (D.p[caret.p].tbl) {
        if (!doc_ins_para(D.n)) return;
        caret.p = D.n - 1;
    }
    caret.i = 0;
    anchor = caret;
}

void ed_insert_pic(int pic, float w, float h)
{
    ed_delete_sel();
    leave_table();
    if (D.p[caret.p].len || D.p[caret.p].pic) ed_newline();
    Para *p = &D.p[caret.p];
    memset(p->crop, 0, sizeof p->crop);
    p->pic = pic;
    p->pw = w;
    p->ph = h;
    p->list = 0;
    p->dirty = 1;
    ed_newline();
    doc_modified = 1;
}

void ed_pic_scale(float k)
{
    Para *p = &D.p[caret.p];
    if (!p->pic || p->pw * k < 20 || p->pw * k > 1200) return;
    p->pw *= k;
    p->ph *= k;
    p->dirty = 1;
    doc_modified = 1;
}

int ed_pic_crop(int side)
{
    Para *p = &D.p[caret.p];
    if (!p->pic) return 0;
    int d[4];
    memcpy(d, p->crop, sizeof d);
    float wide = 1 - (d[0] + d[2]) / 100000.0f, high = 1 - (d[1] + d[3]) / 100000.0f;
    if (wide <= 0.05f || high <= 0.05f) wide = high = 1;
    float fw = p->pw / wide, fh = p->ph / high; /* the size the whole picture would be */
    if (side == 4) {
        if (!(d[0] || d[1] || d[2] || d[3])) return 0;
        memset(d, 0, sizeof d);
    } else {
        if ((side & 1 ? high : wide) < 0.15f) return 0;
        d[side] += 5000;
    }
    memcpy(p->crop, d, sizeof d);
    p->pw = fw * (1 - (d[0] + d[2]) / 100000.0f); /* what stays keeps its shape */
    p->ph = fh * (1 - (d[1] + d[3]) / 100000.0f);
    p->dirty = 1;
    doc_modified = 1;
    return 1;
}

void ed_autocorrect(void)
{
    Para *p = &D.p[caret.p];
    int end = caret.i - 1, start; /* the character just typed ended the word */
    if (ed_has_sel() || p->pic || end < 1) return;
    for (start = end; start > 0 && p->t[start - 1] != ' ' && p->t[start - 1] != '\t' && p->t[start - 1] != '\n';
         start--) {
    }
    while (start < end && (p->t[start] == 0x2018 || p->t[start] == 0x201C))
        start++; /* a word may follow an opening quote */
    int n = end - start;
    if (n < 1 || n > 12) return;
    char w[16];
    for (int i = 0; i < n; i++) {
        if (p->t[start + i] > 126) return;
        w[i] = (char)p->t[start + i];
    }
    w[n] = 0;
    u16 f = p->f[start];
    u32 last = p->t[end];
    int upper = w[0] >= 'A' && w[0] <= 'Z';
    for (int k = 0; k < (int)(sizeof autofix / sizeof autofix[0]); k++) {
        if (strcasecmp(w, autofix[k][0]) || (upper && !strcasecmp(w, autofix[k][1]))) continue;
        const char *r = autofix[k][1];
        Pos a = {caret.p, start}, b = {caret.p, end};
        if (!raw_delete_range(a, b)) return;
        u32 c;
        int at = start;
        while ((c = gfx_utf8_next(&r))) {
            if (c == '\'') c = 0x2019; /* the apostrophe of don't, curled like a typed one */
            if (at == start && upper && c >= 'a' && c <= 'z') c -= 32;
            if (!raw_insert((Pos){caret.p, at}, c, f)) break;
            at++;
        }
        caret.i = at + 1;
        anchor = caret;
        break;
    }
    /* a capital at the start of a sentence */
    int at = start;
    while (at > 0 && p->t[at - 1] == ' ')
        at--;
    int first = at == 0 || p->t[at - 1] == '\t' || p->t[at - 1] == '\n' || p->t[at - 1] == '.' || p->t[at - 1] == '!' ||
                p->t[at - 1] == '?';
    if (first && last != '(' && p->t[start] >= 'a' && p->t[start] <= 'z') {
        p->t[start] -= 32;
        touch(caret.p);
    }
}

static void make_row(int at, int cols)
{
    Para *p = &D.p[at];
    if (!para_reserve(p, cols + 1)) return;
    u16 f = fmt_intern(fmt_default());
    for (int k = 0; k < cols - 1; k++)
        p->t[k] = '\t', p->f[k] = f;
    p->len = cols - 1;
    p->tbl = cols;
    p->list = p->pic = p->style = p->align = p->heads = p->drop = 0;
    p->before = p->after = 0;
    p->dirty = 1;
}

void ed_insert_table(int rows, int cols)
{
    ed_delete_sel();
    if (D.p[caret.p].tbl) return;
    if (D.p[caret.p].len || D.p[caret.p].pic) ed_newline();
    int at = caret.p;
    for (int r = 0; r < rows; r++)
        if (!doc_ins_para(at + r)) return;
    for (int r = 0; r < rows; r++)
        make_row(at + r, cols);
    D.p[at + rows].dirty = 1;
    caret.p = at;
    caret.i = 0;
    anchor = caret;
    doc_modified = 1;
    doc_layout();
}

/* the selected lines become table rows, cells split at tabs, or at commas when there are no tabs; 0 when none can */
static int cell_from(const Para *p, int col)
{
    int at = 0;
    for (int k = 0; k < col; k++) {
        while (at < p->len && p->t[at] != '\t')
            at++;
        if (at < p->len) at++;
    }
    return at;
}

static int cell_end(const Para *p, int col)
{
    int at = cell_from(p, col);
    while (at < p->len && (p->t[at] != '\t' || col == p->tbl - 1))
        at++;
    return at;
}

/* the row and column of the merged cell the caret is in */
static void cell_home(int *row, int *col)
{
    const Para *p = &D.p[caret.p];
    int k = 0;
    for (int i = 0; i < caret.i && i < p->len; i++)
        if (p->t[i] == '\t' && k < p->tbl - 1) k++;
    int r = caret.p;
    while (r > 0 && D.p[r - 1].tbl == p->tbl && cell_joined(&D.p[r], k, 1))
        r--;
    while (cell_joined(&D.p[r], k, 0))
        k--;
    *row = r, *col = k;
}

/* the rows the cell at (r, k) runs down to */
static int cell_bottom(int r, int k)
{
    while (r + 1 < D.n && D.p[r + 1].tbl == D.p[r].tbl && cell_joined(&D.p[r + 1], k, 1))
        r++;
    return r;
}

/* takes the words out of one cell and puts them at the end of another, on a new line of it */
static int cell_pour(int from_row, int from_col, int to_row, int to_col)
{
    Para *s = &D.p[from_row];
    int a = cell_from(s, from_col), n = cell_end(s, from_col) - a;
    if (n <= 0) return 1;
    u32 *t = malloc(n * sizeof *t);
    u16 *f = malloc(n * sizeof *f);
    if (!t || !f) {
        free(t), free(f);
        return 0;
    }
    memcpy(t, s->t + a, n * sizeof *t);
    memcpy(f, s->f + a, n * sizeof *f);
    memmove(s->t + a, s->t + a + n, (s->len - a - n) * sizeof *s->t);
    memmove(s->f + a, s->f + a + n, (s->len - a - n) * sizeof *s->f);
    s->len -= n;
    Pos at = {to_row, cell_end(&D.p[to_row], to_col)};
    if (at.i > cell_from(&D.p[to_row], to_col) && raw_insert(at, '\n', f[0])) at.i++;
    for (int i = 0; i < n; i++, at.i++)
        if (!raw_insert(at, t[i], f[i])) break;
    free(t), free(f);
    return 1;
}

int ed_merge_cells(int down)
{
    if (!D.p[caret.p].tbl) return 0;
    int r, k;
    cell_home(&r, &k);
    int wide = cell_across(&D.p[r], k), last = cell_bottom(r, k);
    if (down) {
        int below = last + 1;
        if (below >= D.n || D.p[below].tbl != D.p[r].tbl || cell_joined(&D.p[below], k, 0) ||
            cell_across(&D.p[below], k) != wide || k + wide > 32)
            return 0;
        int end = cell_bottom(below, k);
        if (!cell_pour(below, k, r, k)) return 0;
        for (int j = k; j < k + wide; j++)
            D.p[below].joinup |= 1u << j;
        for (int i = r; i <= end; i++)
            D.p[i].dirty = 1;
    } else {
        int next = k + wide;
        if (next >= D.p[r].tbl || next >= 32 || last != r || cell_bottom(r, next) != r) return 0;
        int more = cell_across(&D.p[r], next);
        if (!cell_pour(r, next, r, k)) return 0;
        for (int j = next; j < next + more && j < 32; j++)
            D.p[r].joinl |= 1u << j;
        D.p[r].dirty = 1;
    }
    caret = anchor = (Pos){r, cell_end(&D.p[r], k)};
    doc_modified = 1;
    return 1;
}

int ed_column_width(int wider)
{
    int at = caret.p, cols = D.p[at].tbl, col = 0;
    if (cols < 2 || cols > 32) return 0;
    for (int k = 0; k < caret.i && k < D.p[at].len; k++)
        col += D.p[at].t[k] == '\t';
    if (col >= cols) col = cols - 1;
    int other = col + 1 < cols ? col + 1 : col - 1;
    long wide[32], all = 0, known = 1;
    for (int k = 0; k < cols; k++)
        known &= D.p[at].colw[k] != 0;
    for (int k = 0; k < cols; k++)
        all += wide[k] = known ? D.p[at].colw[k] : 1000;
    long step = all / 20, least = all / 20; /* a twentieth of the table at a time */
    if (wider < 0) {                        /* all the same again */
        if (!known) return 0;
        step = 0;
        memset(wide, 0, sizeof wide);
    }
    int from = wider ? other : col, to = wider ? col : other;
    if (wide[from] - step < least) step = wide[from] - least;
    if (wider >= 0) {
        if (step <= 0) return 0;
        wide[from] -= step, wide[to] += step;
    }
    int first = at, last = at;
    while (first > 0 && D.p[first - 1].tbl == cols)
        first--;
    while (last + 1 < D.n && D.p[last + 1].tbl == cols)
        last++;
    for (int i = first; i <= last; i++) {
        for (int k = 0; k < cols; k++)
            D.p[i].colw[k] = wide[k] > 65535 ? 65535 : wide[k];
        D.p[i].dirty = 1;
    }
    doc_modified = 1;
    return 1;
}

int ed_split_cell(void)
{
    if (!D.p[caret.p].tbl) return 0;
    int r, k;
    cell_home(&r, &k);
    int wide = cell_across(&D.p[r], k), last = cell_bottom(r, k);
    if (wide == 1 && last == r) return 0;
    for (int i = r; i <= last; i++) {
        for (int j = k; j < k + wide && j < 32; j++) {
            if (j > k) D.p[i].joinl &= ~(1u << j);
            if (i > r) D.p[i].joinup &= ~(1u << j);
        }
        D.p[i].dirty = 1;
    }
    caret = anchor = (Pos){r, cell_end(&D.p[r], k)};
    doc_modified = 1;
    return 1;
}

int ed_table_heading(void)
{
    int first = caret.p, cols = D.p[first].tbl;
    if (!cols) return 0;
    while (first > 0 && D.p[first - 1].tbl == cols)
        first--;
    D.p[first].heads = !D.p[first].heads;
    doc_modified = 1;
    return D.p[first].heads;
}

int ed_text_to_table(void)
{
    enum { MOST = 8 };
    Pos a, b;
    ed_sel_range(&a, &b);
    u32 sep = ',';
    for (int i = a.p; i <= b.p; i++)
        for (int k = 0; k < D.p[i].len; k++)
            if (D.p[i].t[k] == '\t') sep = '\t';
    int cols = 0;
    for (int i = a.p; i <= b.p; i++) {
        const Para *p = &D.p[i];
        if (p->tbl || p->pic || !p->len) continue;
        int n = 1;
        for (int k = 0; k < p->len; k++)
            n += p->t[k] == sep;
        if (n > cols) cols = n;
    }
    if (cols < 2) return 0;
    if (cols > MOST) cols = MOST;
    for (int i = a.p; i <= b.p; i++) {
        Para *p = &D.p[i];
        if (p->tbl || p->pic || !p->len || !para_reserve(p, p->len + cols)) continue;
        int out = 0, tabs = 0;
        for (int k = 0; k < p->len; k++) {
            u32 ch = p->t[k];
            u16 f = p->f[k];
            if (ch == sep) {
                if (tabs < cols - 1) {
                    ch = '\t', tabs++;
                    if (sep == ',' && k + 1 < p->len && p->t[k + 1] == ' ') k++; /* "a, b" */
                } else if (sep == '\t')
                    ch = ' '; /* past the last column the cells run together */
            }
            p->t[out] = ch, p->f[out] = f, out++;
        }
        u16 f = fmt_intern(fmt_default());
        for (; tabs < cols - 1; tabs++)
            p->t[out] = '\t', p->f[out] = f, out++;
        p->len = out;
        p->tbl = cols;
        p->list = p->style = p->align = p->indent = p->inw = p->hangw = 0;
        p->before = p->after = 0;
        p->dirty = 1;
    }
    caret = anchor = (Pos){a.p, 0};
    doc_modified = 1;
    doc_layout();
    return 1;
}

/* the table the caret is in becomes ordinary lines, a tab between what were cells */
void ed_table_to_text(void)
{
    if (!D.p[caret.p].tbl) return;
    int from = caret.p, to = caret.p;
    while (from > 0 && D.p[from - 1].tbl)
        from--;
    while (to + 1 < D.n && D.p[to + 1].tbl)
        to++;
    for (int i = from; i <= to; i++) {
        D.p[i].tbl = 0;
        D.p[i].dirty = 1;
    }
    anchor = caret;
    doc_modified = 1;
    doc_layout();
}

void ed_table_row(int add)
{
    int cols = D.p[caret.p].tbl;
    if (!cols) return;
    if (add) {
        int at = caret.p + (add != 2); /* 2 is above */
        if (!doc_ins_para(at)) return;
        make_row(at, cols);
        int beside = add == 2 ? at + 1 : at - 1;
        if (beside >= 0 && beside < D.n && D.p[beside].tbl == cols)
            memcpy(D.p[at].colw, D.p[beside].colw, sizeof D.p[at].colw),
                D.p[at].minh = D.p[beside].minh, D.p[at].vmid = D.p[beside].vmid, D.p[at].vend = D.p[beside].vend;
        if (add == 2 && D.p[at + 1].heads) { /* put above a repeated heading, the new row is the heading now */
            D.p[at].heads = 1;
            D.p[at + 1].heads = 0;
        }
        caret.p = at;
    } else {
        if (D.n < 2) return;
        if (caret.p + 1 < D.n && D.p[caret.p + 1].tbl == cols) { /* a merge that began here has no top now */
            D.p[caret.p + 1].joinup &= D.p[caret.p].joinup;
            D.p[caret.p + 1].dirty = 1;
        }
        doc_del_para(caret.p);
        if (caret.p >= D.n) caret.p = D.n - 1;
    }
    caret.i = 0;
    anchor = caret;
    doc_modified = 1;
    doc_layout();
}

/* cell k of a row runs from *s to the wall at *e */
static void cell_range(const Para *p, int k, int *s, int *e)
{
    int i = 0, seen = 0;
    while (i < p->len && seen < k)
        seen += p->t[i++] == '\t';
    *s = i;
    while (i < p->len && p->t[i] != '\t')
        i++;
    *e = i;
}

static int cell_column(void)
{
    int k = 0;
    for (int i = 0; i < caret.i && i < D.p[caret.p].len; i++)
        k += D.p[caret.p].t[i] == '\t';
    return k;
}

static int column_at(Pos at)
{
    int k = 0;
    for (int i = 0; i < at.i && i < D.p[at.p].len; i++)
        k += D.p[at.p].t[i] == '\t';
    return k;
}

/* the two ends of what is picked, first one first; 0 unless the caret is in a table */
static int picked_cells(Pos *from, Pos *to)
{
    int turned = anchor.p > caret.p || (anchor.p == caret.p && anchor.i > caret.i);
    *from = turned ? caret : anchor;
    *to = turned ? anchor : caret;
    return D.p[caret.p].tbl != 0;
}

void ed_cell_align(int where)
{
    Pos from, to;
    if (!picked_cells(&from, &to)) return;
    for (int r = from.p; r <= to.p && r < D.n; r++) {
        Para *p = &D.p[r];
        int first = r == from.p ? column_at(from) : 0, last = r == to.p ? column_at(to) : p->tbl - 1;
        for (int k = first; p->tbl && k <= last && k < 32; k++) {
            p->vmid &= ~(1u << k), p->vend &= ~(1u << k);
            if (where == 1) p->vmid |= 1u << k;
            if (where == 2) p->vend |= 1u << k;
            p->dirty = 1;
        }
    }
    doc_modified = 1;
    doc_layout();
}

void ed_row_height(int step)
{
    Pos from, to;
    if (!picked_cells(&from, &to)) return;
    for (int r = from.p; r <= to.p && r < D.n; r++) {
        Para *p = &D.p[r];
        if (!p->tbl) continue;
        int high = (int)(p->rowh * 20) + step * 360; /* a quarter of an inch at a time */
        p->minh = high < 0 ? 0 : high > 31680 ? 31680 : high;
        p->dirty = 1;
    }
    doc_modified = 1;
    doc_layout();
}

/* "$1,250.50" and "-3%" are numbers too; 0 when the cell is not one */
static int cell_number(const Para *p, int k, double *v)
{
    int s, e, n = 0;
    cell_range(p, k, &s, &e);
    char t[40];
    for (int i = s; i < e && n < (int)sizeof t - 1; i++) {
        u32 c = p->t[i];
        if (c == ' ' || c == ',' || c == '$' || c == '%' || c == 0xA3 || c == 0x20AC) continue;
        if (c > 126) return 0;
        t[n++] = (char)c;
    }
    t[n] = 0;
    char *end;
    *v = strtod(t, &end);
    return n && !*end;
}

static int sort_col;
static int row_order(const void *x, const void *y)
{
    const Para *a = x, *b = y;
    double m, n;
    int na = cell_number(a, sort_col, &m), nb = cell_number(b, sort_col, &n);
    if (na && nb) return m < n ? -1 : m > n;
    if (na != nb) return na ? -1 : 1; /* numbers before words */
    int s, e, u, v;
    cell_range(a, sort_col, &s, &e);
    cell_range(b, sort_col, &u, &v);
    for (; s < e && u < v; s++, u++) {
        u32 c = a->t[s], d = b->t[u];
        if (c >= 'A' && c <= 'Z') c += 32;
        if (d >= 'A' && d <= 'Z') d += 32;
        if (c != d) return c < d ? -1 : 1;
    }
    return (s < e) - (u < v);
}

int ed_table_sort(int skip_first)
{
    if (!D.p[caret.p].tbl) return 0;
    int a = caret.p, b = caret.p;
    while (a > 0 && D.p[a - 1].tbl)
        a--;
    while (b + 1 < D.n && D.p[b + 1].tbl)
        b++;
    a += skip_first || D.p[a].heads; /* a repeated heading stays on top */
    if (b - a < 1) return 0;
    sort_col = cell_column();
    for (int i = a + 1; i <= b; i++) /* insertion sort: rows that tie keep their order */
        for (int j = i; j > a && row_order(&D.p[j - 1], &D.p[j]) > 0; j--) {
            Para swap = D.p[j - 1];
            D.p[j - 1] = D.p[j];
            D.p[j] = swap;
        }
    for (int i = a; i <= b; i++)
        touch(i);
    caret = anchor = (Pos){a, 0};
    doc_modified = 1;
    return 1;
}

int ed_table_sum(void)
{
    if (!D.p[caret.p].tbl) return 0;
    int k = cell_column(), found = 0;
    double sum = 0, v;
    for (int r = caret.p - 1; r >= 0 && D.p[r].tbl; r--)
        if (cell_number(&D.p[r], k, &v)) sum += v, found = 1;
    if (!found) return 0;
    int s, e;
    cell_range(&D.p[caret.p], k, &s, &e);
    u16 f = D.p[caret.p].len ? D.p[caret.p].f[s < D.p[caret.p].len ? s : D.p[caret.p].len - 1] : 0;
    if (e > s && !raw_delete_range((Pos){caret.p, s}, (Pos){caret.p, e})) return 0;
    char t[40];
    snprintf(t, sizeof t, "%.10g", sum);
    for (int i = 0; t[i]; i++)
        if (!raw_insert((Pos){caret.p, s + i}, (u32)t[i], f)) break;
    caret = anchor = (Pos){caret.p, s + (int)strlen(t)};
    touch(caret.p);
    doc_modified = 1;
    return 1;
}

void ed_table_col(int add)
{
    int cols = D.p[caret.p].tbl;
    if (!cols || (add ? cols >= 10 : cols < 2)) return;
    int k = 0;
    for (int i = 0; i < caret.i && i < D.p[caret.p].len; i++)
        k += D.p[caret.p].t[i] == '\t';
    int a = caret.p, b = caret.p, at = 0;
    while (a > 0 && D.p[a - 1].tbl)
        a--;
    while (b + 1 < D.n && D.p[b + 1].tbl)
        b++;
    for (int r = a; r <= b; r++) {
        Para *p = &D.p[r];
        if (p->tbl != cols) continue;
        int s = 0, e, seen = 0; /* cell k runs from s to the wall at e */
        while (s < p->len && seen < k)
            seen += p->t[s++] == '\t';
        for (e = s; e < p->len && p->t[e] != '\t'; e++)
            ;
        if (add) {
            if (!para_reserve(p, p->len + 2)) continue;
            if (add == 2) e = s; /* to the left: the wall goes where this cell begins */
            u16 f = e ? p->f[e - 1] : fmt_intern(fmt_default());
            memmove(p->t + e + 1, p->t + e, (p->len - e) * sizeof *p->t);
            memmove(p->f + e + 1, p->f + e, (p->len - e) * sizeof *p->f);
            p->t[e] = '\t', p->f[e] = f;
            p->len++;
            p->tbl = cols + 1;
            p->joinl = p->joinup = p->vmid = p->vend = 0; /* the columns moved */
            memset(p->colw, 0, sizeof p->colw);
            int new_col = add == 2 ? k : k + 1;
            if (new_col < 32) {
                memmove(p->fill + new_col + 1, p->fill + new_col, 31 - new_col);
                p->fill[new_col] = 0;
            }
            if (r == caret.p) at = add == 2 ? e : e + 1;
        } else {
            /* the last column takes the wall before it, any other the one after */
            int from = k == cols - 1 && s ? s - 1 : s, to = k == cols - 1 ? e : e + 1;
            if (to > p->len) to = p->len;
            memmove(p->t + from, p->t + to, (p->len - to) * sizeof *p->t);
            memmove(p->f + from, p->f + to, (p->len - to) * sizeof *p->f);
            p->len -= to - from;
            p->tbl = cols - 1;
            p->joinl = p->joinup = p->vmid = p->vend = 0;
            memset(p->colw, 0, sizeof p->colw);
            if (k < 32) {
                memmove(p->fill + k, p->fill + k + 1, 31 - k);
                p->fill[31] = 0;
            }
            if (r == caret.p) at = from;
        }
        p->dirty = 1;
    }
    caret.i = at;
    anchor = caret;
    doc_modified = 1;
    doc_layout();
}

void ed_table_remove(void)
{
    int a = caret.p, b = caret.p;
    if (!D.p[a].tbl) return;
    while (a > 0 && D.p[a - 1].tbl)
        a--;
    while (b + 1 < D.n && D.p[b + 1].tbl)
        b++;
    for (int k = b; k >= a && D.n > 1; k--)
        doc_del_para(k);
    if (D.n == 1 && D.p[0].tbl) D.p[0].tbl = 0, D.p[0].len = 0, D.p[0].dirty = 1;
    caret.p = a < D.n ? a : D.n - 1;
    caret.i = 0;
    anchor = caret;
    doc_modified = 1;
    doc_layout();
}

void ed_table_tab(int back)
{
    Para *p = &D.p[caret.p];
    if (!p->tbl) return;
    if (back) {
        int i = caret.i - 1;
        while (i >= 0 && p->t[i] != '\t')
            i--; /* the wall on the left */
        if (i < 0) {
            if (caret.p == 0 || !D.p[caret.p - 1].tbl) return;
            caret.p--;
            i = D.p[caret.p].len + 1;
        }
        for (i--; i > 0 && D.p[caret.p].t[i - 1] != '\t'; i--) {
        }
        caret.i = i < 0 ? 0 : i;
    } else {
        int i = caret.i;
        while (i < p->len && p->t[i] != '\t')
            i++;
        if (i < p->len)
            caret.i = i + 1;
        else if (caret.p + 1 < D.n && D.p[caret.p + 1].tbl)
            caret.p++, caret.i = 0;
        else {
            ed_table_row(1);
            return;
        }
    }
    anchor = caret;
}

void ed_set_pagenum(int on)
{
    PG.pagenum = on;
    doc_modified = 1;
}

void ed_set_margins(float t, float b, float l, float r)
{
    PG.mt = t;
    PG.mb = b;
    PG.ml = l;
    PG.mr = r;
    for (int i = 0; i < D.n; i++)
        D.p[i].dirty = 1;
    doc_modified = 1;
}

void ed_set_page(float w, float h)
{
    PG.w = w;
    PG.h = h;
    for (int i = 0; i < D.n; i++)
        D.p[i].dirty = 1;
    doc_modified = 1;
}

/* ------------------------------------------------------------------ clipboard */
static u32 *clip_t[64];
static u16 *clip_f[64];
static int clip_len[64];
static Para clip_looks[64]; /* each paragraph's formatting; only the fields about its looks are meant */
static u8 clip_whole[64];   /* it was copied from its start */
static int clip_n;
/* the notes and addresses the copied text refers to, so that it can be pasted into another document */
static int clip_from;
static char *clip_note[MAXFEET], *clip_url[256];
static u8 clip_note_end[MAXFEET];

static void clip_keep(void)
{
    clip_from = doc_generation;
    for (int k = 0; k < clip_n; k++)
        for (int i = 0; i < clip_len[k]; i++) {
            Fmt f = fmt_of(clip_f[k][i]);
            if (f.foot && !clip_note[f.foot - 1] && doc_feet[f.foot - 1]) {
                clip_note[f.foot - 1] = strdup(doc_feet[f.foot - 1]);
                clip_note_end[f.foot - 1] = doc_feet_end[f.foot - 1];
            }
            if (f.link && !clip_url[f.link] && link_url(f.link)) clip_url[f.link] = strdup(link_url(f.link));
        }
}

/* copied text that came from another document brings its notes and addresses with it */
static void clip_bring(void)
{
    if (clip_from == doc_generation) return;
    u8 note_now[MAXFEET + 1] = {0}, link_now[256] = {0};
    for (int k = 0; k < clip_n; k++)
        for (int i = 0; i < clip_len[k]; i++) {
            Fmt f = fmt_of(clip_f[k][i]);
            if (!f.foot && !f.link) continue;
            if (f.foot) {
                if (!note_now[f.foot] && clip_note[f.foot - 1])
                    note_now[f.foot] = doc_foot_add(clip_note[f.foot - 1], clip_note_end[f.foot - 1]);
                if (!note_now[f.foot]) f.flags &= ~F_SUP;
                f.foot = note_now[f.foot];
            }
            if (f.link) {
                if (!link_now[f.link] && clip_url[f.link]) link_now[f.link] = link_add(clip_url[f.link]);
                f.link = link_now[f.link];
            }
            clip_f[k][i] = fmt_intern(f);
        }
    /* what is on the clipboard now speaks of this document */
    for (int i = 0; i < MAXFEET; i++)
        free(clip_note[i]), clip_note[i] = NULL;
    for (int i = 0; i < 256; i++)
        free(clip_url[i]), clip_url[i] = NULL;
    clip_keep();
}

static void clip_clear(void)
{
    for (int i = 0; i < MAXFEET; i++)
        free(clip_note[i]), clip_note[i] = NULL;
    for (int i = 0; i < 256; i++)
        free(clip_url[i]), clip_url[i] = NULL;
    for (int i = 0; i < clip_n; i++) {
        free(clip_t[i]);
        free(clip_f[i]);
    }
    clip_n = 0;
}

void ed_copy(void)
{
    if (!ed_has_sel()) return;
    Pos a, b;
    ed_sel_range(&a, &b);
    clip_clear();
    for (int pi = a.p; pi <= b.p && clip_n < 64; pi++) {
        Para *p = &D.p[pi];
        int s = pi == a.p ? a.i : 0, e = pi == b.p ? b.i : p->len;
        clip_len[clip_n] = e - s;
        clip_looks[clip_n] = *p;
        clip_whole[clip_n] = s == 0;
        clip_t[clip_n] = malloc((e - s) * 4 + 4);
        clip_f[clip_n] = malloc((e - s) * 2 + 2);
        if (!clip_t[clip_n] || !clip_f[clip_n]) {
            free(clip_t[clip_n]);
            free(clip_f[clip_n]);
            clip_t[clip_n] = NULL;
            clip_f[clip_n] = NULL;
            break;
        }
        if (e > s) {
            memcpy(clip_t[clip_n], p->t + s, (e - s) * 4);
            memcpy(clip_f[clip_n], p->f + s, (e - s) * 2);
        }
        clip_n++;
    }
    clip_keep();
}

void ed_cut(void)
{
    ed_copy();
    ed_delete_sel();
}

/* the paragraph at pi takes the formatting that copied paragraph k had */
static void paste_looks(int pi, int k)
{
    Para *d = &D.p[pi];
    const Para *s = &clip_looks[k];
    if (d->tbl || s->tbl) return;
    para_copy_props(d, s);
    d->hr = s->hr;
    d->shade = s->shade;
    d->drop = s->drop;
    if (s->pic && !d->len && clip_from == doc_generation) {
        d->pic = s->pic, d->pw = s->pw, d->ph = s->ph;
        memcpy(d->crop, s->crop, sizeof d->crop);
    }
    d->dirty = 1;
}

static void paste(int plain)
{
    if (!clip_n) return;
    clip_bring();
    ed_delete_sel();
    int at_start = !caret.i;
    u8 drop = D.p[caret.p].drop; /* stays with the words it was put in front of */
    for (int k = 0; k < clip_n; k++) {
        int cell = D.p[caret.p].tbl;
        if (k > 0) {
            if (cell) { /* a new line in the cell, not a new row */
                if (raw_insert(caret, '\n', fmt_intern(curfmt))) caret.i++;
            } else {
                if (!raw_split(caret)) break;
                if (!plain && clip_whole[k - 1] && (k > 1 || at_start)) paste_looks(caret.p, k - 1);
                caret.p++;
                caret.i = 0;
            }
        }
        for (int i = 0; i < clip_len[k]; i++) {
            u32 c = clip_t[k][i] == '\t' && D.p[caret.p].tbl ? ' ' : clip_t[k][i]; /* no new cells */
            if (!raw_insert(caret, c, plain ? fmt_intern(curfmt) : clip_f[k][i])) break;
            caret.i++;
        }
    }
    if (at_start && clip_n > 1 && !D.p[caret.p].tbl) D.p[caret.p].drop = drop, D.p[caret.p].dirty = 1;
    anchor = caret;
}

/* what is pasted is a change of its own while they are tracked, and otherwise is not one */
static void paste_marked(int plain)
{
    ed_delete_sel();
    Pos at = caret;
    paste(plain);
    u16 mine = cur_mark();
    for (int k = at.p; k <= caret.p && k < D.n; k++) {
        int from = k == at.p ? at.i : 0, to = k == caret.p ? caret.i : D.p[k].len;
        for (int i = from; i < to && i < D.p[k].len; i++) {
            if (D.p[k].tbl && D.p[k].t[i] == '\t') continue;
            if (fmt_of(D.p[k].f[i]).rev != mine) set_rev(&D.p[k], i, mine);
        }
    }
}

void ed_paste(void)
{
    paste_marked(0);
}

void ed_paste_text(void)
{
    paste_marked(1);
}

int ed_move_sel(Pos to)
{
    Pos a, b;
    ed_sel_range(&a, &b);
    if (!ed_has_sel() || a.p != b.p || (to.p == a.p && to.i >= a.i && to.i <= b.i)) return 0;
    u32 *t[64];
    u16 *f[64];
    int len[64], n = clip_n; /* what the user copied stays on the clipboard */
    memcpy(t, clip_t, sizeof t);
    memcpy(f, clip_f, sizeof f);
    memcpy(len, clip_len, sizeof len);
    Para looks = clip_looks[0];
    u8 whole = clip_whole[0];
    clip_n = 0;
    ed_copy();
    int moved = clip_n == 1;
    /* whole words keep one space between them wherever they go */
    const Para *src = &D.p[a.p];
    int words = src->t[a.i] != ' ' && src->t[b.i - 1] != ' ' && (a.i == 0 || src->t[a.i - 1] == ' ') &&
                (b.i == src->len || src->t[b.i] == ' ');
    if (moved) {
        ed_delete_sel();
        if (to.p == a.p && to.i > a.i) to.i -= b.i - a.i;
        if (words) { /* drop the space the words leave behind */
            Para *p = &D.p[a.p];
            int gap = -1;
            if (a.i < p->len && p->t[a.i] == ' ' && (a.i == 0 || p->t[a.i - 1] == ' '))
                gap = a.i;
            else if (a.i > 0 && a.i == p->len && p->t[a.i - 1] == ' ')
                gap = a.i - 1;
            if (gap >= 0) {
                caret = (Pos){a.p, gap}, anchor = (Pos){a.p, gap + 1};
                ed_delete_sel();
                if (to.p == a.p && to.i > gap) to.i--;
            }
        }
        const Para *p = &D.p[to.p];
        int before = words && to.i > 0 && p->t[to.i - 1] != ' ', after = words && to.i < p->len && p->t[to.i] != ' ';
        u16 gap_look = fmt_intern(curfmt);
        if (before && raw_insert(to, ' ', gap_look)) to.i++;
        caret = anchor = to;
        paste(0);
        Pos end = caret;
        if (after) raw_insert(end, ' ', gap_look);
        anchor = to;
        caret = end;
    }
    clip_clear();
    memcpy(clip_t, t, sizeof t);
    memcpy(clip_f, f, sizeof f);
    memcpy(clip_len, len, sizeof len);
    clip_looks[0] = looks;
    clip_whole[0] = whole;
    clip_n = n;
    return moved;
}

int doc_sel_words(void)
{
    if (!ed_has_sel()) return 0;
    Pos a, b;
    ed_sel_range(&a, &b);
    int n = 0;
    for (int pi = a.p; pi <= b.p; pi++) {
        const Para *p = &D.p[pi];
        int in = 0;
        for (int i = pi == a.p ? a.i : 0; i < (pi == b.p ? b.i : p->len); i++) {
            int w = p->t[i] > ' ';
            if (w && !in) n++;
            in = w;
        }
    }
    return n;
}

static void set_text(int pi, const char *text)
{
    Para *p = &D.p[pi];
    int n = (int)strlen(text);
    if (!para_reserve(p, n + 1)) return;
    u16 f = fmt_intern(fmt_default());
    for (int k = 0; k < n; k++)
        p->t[k] = (u8)text[k], p->f[k] = f;
    p->len = n;
    p->dirty = 1;
}

/* a title page ahead of everything: a title, a subtitle and the date, centred, the text moved to page two. The title is
   left selected, ready to be typed over; 0 when there is no room */
int ed_insert_cover(const char *date)
{
    enum { TOP = 6 };                                    /* empty lines that push the title down the page */
    int spare = D.p[0].tbl ? 1 : 0, n = TOP + 3 + spare; /* a table row cannot start a page itself */
    for (int i = 0; i < n; i++)
        if (!doc_ins_para(i)) return 0;
    for (int i = 0; i < n; i++) {
        Para *p = &D.p[i];
        p->style = ST_NORMAL;
        p->before = p->after = 0;
        p->list = p->tbl = p->pic = p->align = p->indent = p->pagebreak = p->keep = p->rind = p->inw = p->hangw = 0;
    }
    D.p[n - spare].pagebreak = 1;
    D.p[n - spare].dirty = 1;
    set_text(TOP, "Document Title");
    set_text(TOP + 1, "Subtitle");
    set_text(TOP + 2, date);
    for (int i = 0; i < 3; i++) {
        caret = anchor = (Pos){TOP + i, 0};
        caret.i = D.p[TOP + i].len;
        if (!i) ed_style(ST_TITLE);
        ed_align(AL_CENTER);
    }
    anchor = (Pos){TOP, 0};
    caret = (Pos){TOP, D.p[TOP].len};
    return 1;
}

static int contents_line(const Para *p);

/* "Figure 3: ..." as the number it should be, counting down the document; tables are counted apart */
static void number_captions(const char *kind)
{
    int count = 0, k = (int)strlen(kind);
    for (int i = 0; i < D.n; i++) {
        Para *p = &D.p[i];
        if (p->tbl || p->len < k + 3 || contents_line(p)) continue; /* a line of the table of figures is no caption */
        int j = 0;
        while (j < k && p->t[j] == (u8)kind[j])
            j++;
        if (j < k || p->t[k] != ' ') continue;
        int from = k + 1, to = from;
        while (to < p->len && p->t[to] >= '0' && p->t[to] <= '9')
            to++;
        if (to == from || to >= p->len || p->t[to] != ':') continue;
        char num[12];
        int len = snprintf(num, sizeof num, "%d", ++count), was = to - from;
        u16 fid = p->f[from];
        if (!para_reserve(p, p->len - was + len)) return;
        memmove(p->t + from + len, p->t + to, (p->len - to) * sizeof *p->t);
        memmove(p->f + from + len, p->f + to, (p->len - to) * sizeof *p->f);
        for (j = 0; j < len; j++)
            p->t[from + j] = (u8)num[j], p->f[from + j] = fid;
        p->len += len - was;
        p->dirty = 1;
    }
}

/* a numbered line under the picture or table the caret is in */
int ed_insert_caption(const char *words)
{
    int at = caret.p, table = D.p[at].tbl != 0;
    while (table && at + 1 < D.n && D.p[at + 1].tbl)
        at++;
    if (!doc_ins_para(++at)) return 0;
    Para *p = &D.p[at];
    p->style = ST_NORMAL;
    p->list = p->tbl = p->pic = p->pagebreak = p->indent = p->keep = p->rind = p->inw = p->hangw = 0;
    p->align = D.p[at - 1].pic ? D.p[at - 1].align : AL_LEFT;
    const char *kind = table ? "Table" : "Figure";
    char line[NOTELEN];
    snprintf(line, sizeof line, "%s 1: %s", kind, words);
    Fmt was = curfmt, small = fmt_default();
    small.flags |= F_I;
    small.size2 = 18;
    curfmt = small;
    caret = anchor = (Pos){at, 0};
    ed_insert_utf8(line);
    curfmt = was;
    number_captions(kind);
    caret = anchor = (Pos){at, D.p[at].len};
    doc_modified = 1;
    return 1;
}

/* a line made by Insert > Caption: "Figure 3: ..." or "Table 2: ..." */
static int is_caption(const Para *p)
{
    for (int w = 0; w < 2; w++) {
        const char *kind = w ? "Table " : "Figure ";
        int i = 0;
        while (kind[i] && i < p->len && p->t[i] == (u8)kind[i])
            i++;
        if (kind[i]) continue;
        int d = i;
        while (i < p->len && p->t[i] >= '0' && p->t[i] <= '9')
            i++;
        return i > d && i < p->len && p->t[i] == ':';
    }
    return 0;
}

static int contents_line(const Para *p);

/* does this paragraph belong in the contents list (figures 0) or in the table of figures (1)? */
static int listed_in(const Para *p, int figures)
{
    if (p->tbl || !p->len || contents_line(p)) return 0;
    return figures ? is_caption(p) : p->style >= ST_H1;
}

static const char *const list_title[2] = {"Contents", "Figures"};

/* the lines of a contents list that starts at `at`, one for each of these headings */
static void number_contents(int at, const int *head, int n)
{
    for (int pass = 0; pass < 2; pass++) { /* the second knows which page each heading landed on */
        for (int k = 0; k < n; k++) {
            const Para *q = &D.p[head[k]];
            char line[128];
            int len = 0;
            for (int i = 0; i < q->len && len < 70; i++)
                line[len++] = q->t[i] >= 32 && q->t[i] < 127 ? (char)q->t[i] : '?';
            int page = pass && q->nln ? (int)(q->ln[0].absy / (PG.h + PAGE_GAP)) + 1 : 1;
            line[len++] = ' ';
            while (len < 80)
                line[len++] = '.';
            snprintf(line + len, sizeof line - len, " %d", page);
            D.p[at + 1 + k].indent = q->style >= ST_H1 ? q->style - ST_H1 : 0;
            set_text(at + 1 + k, line);
        }
        doc_layout();
    }
}

/* text put in as a link to a bookmark, coming out of a field Word can work out again */
static void insert_ref(const char *text, const char *name, const char *kind)
{
    char instr[64], to[48];
    snprintf(instr, sizeof instr, " %s %s \\h ", kind, name);
    snprintf(to, sizeof to, "#%s", name);
    Fmt was = curfmt;
    curfmt.link = (u8)link_add(to);
    curfmt.rtl = (u16)((curfmt.rtl & 3) | docx_field(instr) << 2);
    ed_insert_utf8(text);
    curfmt = was;
}

/* the first of a heading's bookmarks, giving it one if it has none */
static int ref_name(int heading, char *name, int size)
{
    const char *have = mark_names(D.p[heading].mark);
    if (have[0]) {
        snprintf(name, size, "%.*s", (int)strcspn(have, " ~"), have);
        return 1;
    }
    int n = 1;
    do
        snprintf(name, size, "_Ref%06d", n++);
    while (mark_find(name, (int)strlen(name)) >= 0);
    D.p[heading].mark = (u16)mark_keep(name);
    return D.p[heading].mark != 0;
}

void ed_cross_ref(int heading)
{
    if (heading < 0 || heading >= D.n) return;
    const Para *q = &D.p[heading];
    char line[240];
    int len = 0;
    for (int i = 0; i < q->len && len < 200; i++) {
        u32 c = q->t[i];
        if (c < 32) c = ' ';
        if (c < 0x80)
            line[len++] = c;
        else if (c < 0x800)
            line[len++] = 0xC0 | c >> 6, line[len++] = 0x80 | (c & 63);
        else
            line[len++] = 0xE0 | (c >> 12 & 15), line[len++] = 0x80 | (c >> 6 & 63), line[len++] = 0x80 | (c & 63);
    }
    int page = q->nln ? (int)(q->ln[0].absy / (PG.h + PAGE_GAP)) + 1 : 1;
    line[len] = 0;
    char name[40], number[16];
    snprintf(number, sizeof number, "%d", page);
    if (!ref_name(heading, name, sizeof name)) { /* no room for another bookmark: the words alone */
        snprintf(line + len, sizeof line - len, " (page %d)", page);
        ed_insert_utf8(line);
        return;
    }
    Fmt plain = curfmt;
    plain.link = 0, plain.rtl &= 3; /* not part of a link or field the caret stood in */
    curfmt = plain;
    insert_ref(line, name, "REF");
    ed_insert_utf8(" (page ");
    insert_ref(number, name, "PAGEREF");
    ed_insert_utf8(")");
}

void uline_draw(int kind, int blank, float x, float w, float y, float k, float thin, BoxFn box, void *ud)
{
    /* the names in docx.c: single words thick dotted dottedHeavy dash dashedHeavy dashLong dashLongHeavy dotDash
     * dashDotHeavy dotDotDash dashDotDotHeavy wave wavyHeavy wavyDouble */
    static const u8 heavy[16] = {0, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0};
    static const u8 runs[16][6] = {{0},
                                   {0},
                                   {0},
                                   {2, 2},
                                   {2, 2},
                                   {6, 4},
                                   {6, 4},
                                   {12, 4},
                                   {12, 4},
                                   {2, 2, 6, 2},
                                   {2, 2, 6, 2},
                                   {2, 2, 2, 2, 6, 2},
                                   {2, 2, 2, 2, 6, 2}}; /* on, off, ... in half points */
    if (kind < 0 || kind > 15) kind = 0;
    if (kind == 1 && blank) return; /* words only */
    float h = heavy[kind] ? thin * 2 : thin;
    if (kind >= 13) { /* wavy: short steps up and down, in time with the page rather than the letter */
        float step = k, end = x + w;
        for (float at = x; at < end - 0.01f;) {
            int n = (int)floorf(at / step + 0.001f);
            float next = fminf((n + 1) * step, end);
            int ph = ((n % 4) + 4) % 4;
            float dy = (ph == 0 ? -1 : ph == 2 ? 1 : 0) * k;
            box(ud, at, y + dy, next - at, h);
            if (kind == 15) box(ud, at, y + dy + 3 * k, next - at, h);
            at = next > at ? next : end;
        }
        return;
    }
    float period = 0;
    for (int i = 0; i < 6; i++)
        period += runs[kind][i] * k / 2;
    if (period <= 0) {
        box(ud, x, y, w, h);
        return;
    }
    for (float start = floorf(x / period) * period; start < x + w; start += period) {
        float at = start;
        for (int i = 0; i < 6; i++) {
            float len = runs[kind][i] * k / 2;
            if (!(i & 1)) {
                float a = fmaxf(at, x), b = fminf(at + len, x + w);
                if (b > a) box(ud, a, y, b - a, h);
            }
            at += len;
        }
    }
}

/* ------------------------------------------------------------ spelling */
/* a letter that can be part of a word; a curly apostrophe counts as a straight one */
static int word_letter(u32 c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
           (c >= 0xC0 && c < 0x250 && c != 0xD7 && c != 0xF7);
}

static int apostrophe(u32 c)
{
    return c == '\'' || c == 0x2019;
}

/* part of an address: the run without spaces it sits in has "://", "@" or starts "www." */
static int in_address(const Para *p, int from)
{
    int a = from, b = from;
    while (a > 0 && p->t[a - 1] != ' ' && p->t[a - 1] != '\t' && p->t[a - 1] != '\n')
        a--;
    while (b < p->len && p->t[b] != ' ' && p->t[b] != '\t' && p->t[b] != '\n')
        b++;
    for (int i = a; i < b; i++)
        if (p->t[i] == '@' || (i + 2 < b && p->t[i] == ':' && p->t[i + 1] == '/' && p->t[i + 2] == '/')) return 1;
    return b - a > 4 && p->t[a] == 'w' && p->t[a + 1] == 'w' && p->t[a + 2] == 'w' && p->t[a + 3] == '.';
}

/* the word that starts at i ends at the return value; *bad when the list doesn't have it */
static int word_at_i(const Para *p, int i, char w[64], int *bad)
{
    int j = i + 1;
    while (j < p->len && (word_letter(p->t[j]) || (apostrophe(p->t[j]) && j + 1 < p->len && word_letter(p->t[j + 1]))))
        j++;
    int n = 0, plain = j - i < 46;
    for (int k = i; k < j && plain; k++) {
        u32 c = apostrophe(p->t[k]) ? '\'' : p->t[k];
        Fmt f = fmt_of(p->f[k]);
        if (c >= 0x80 || f.foot || f.link)
            plain = 0; /* other alphabets, note numbers and link text are left alone */
        else
            w[n++] = (char)c;
    }
    w[n] = 0;
    *bad = plain && !spell_ok(w) && !in_address(p, i);
    return j;
}

/* where the unknown words touching from..to begin and end, for underlining */
int ed_misspelt(const Para *p, int from, int to, int *start, int *end, int max)
{
    int n = 0, i = from;
    while (i > 0 && i < p->len && word_letter(p->t[i]) && word_letter(p->t[i - 1]))
        i--;
    while (i < to && i < p->len && n < max) {
        if (!word_letter(p->t[i])) {
            i++;
            continue;
        }
        char w[64];
        int bad, j = word_at_i(p, i, w, &bad);
        if (bad) start[n] = i, end[n++] = j;
        i = j;
    }
    return n;
}

/* Selects the next word the list doesn't have, from the caret on and round to where it began. */
int ed_spell_next(char *out, int size)
{
    Pos from;
    Pos to;
    ed_sel_range(&from, &to);
    int start = from.p;
    for (int turn = 0; turn <= D.n; turn++) {
        int pi = (start + turn) % D.n;
        const Para *p = &D.p[pi];
        int i = turn == 0 ? from.i : 0, stop = turn == D.n ? from.i : p->len;
        while (turn == 0 && i > 0 && i < p->len && word_letter(p->t[i]) && word_letter(p->t[i - 1]))
            i--; /* the caret was inside a word */
        while (i < stop) {
            if (!word_letter(p->t[i])) {
                i++;
                continue;
            }
            char w[64];
            int bad, j = word_at_i(p, i, w, &bad);
            if (bad) {
                anchor = (Pos){pi, i};
                caret = (Pos){pi, j};
                snprintf(out, size, "%s", w);
                return 1;
            }
            i = j;
        }
    }
    return 0;
}

/* the selected word becomes this one, keeping its look */
void ed_spell_replace(const char *with)
{
    Pos a, b;
    ed_sel_range(&a, &b);
    if (a.p != b.p || a.i >= D.p[a.p].len) return;
    Fmt was = curfmt, f = fmt_of(D.p[a.p].f[a.i]);
    curfmt = f;
    ed_insert_utf8(with);
    curfmt = was;
}

static int insert_list(int figures)
{
    enum { MAXH = 40 };
    int head[MAXH], n = 0, any = 0;
    for (int i = 0; i < D.n; i++)
        any |= listed_in(&D.p[i], figures);
    if (!any) return 0;
    ed_delete_sel();
    /* the list goes above the line the caret is at the start of, else after it */
    leave_table();
    if (caret.i > 0) ed_newline();
    int at = caret.p;
    for (int i = 0; i < D.n && n < MAXH; i++)
        if (listed_in(&D.p[i], figures)) head[n++] = i;
    for (int k = 0; k <= n; k++)
        if (!doc_ins_para(at + k)) return 0;
    for (int k = 0; k <= n; k++) {
        Para *p = &D.p[at + k];
        p->style = ST_NORMAL;
        p->before = p->after = 0;
        p->list = p->tbl = p->pic = p->align = 0;
    }
    for (int k = 0; k < n; k++)
        if (head[k] >= at) head[k] += n + 1;
    set_text(at, list_title[figures]);
    u16 bold;
    {
        Fmt f = fmt_default();
        f.flags |= F_B;
        f.size2 = 32;
        bold = fmt_intern(f);
    }
    for (int k = 0; k < D.p[at].len; k++)
        D.p[at].f[k] = bold;
    number_contents(at, head, n);
    caret.p = at + n + 1 < D.n ? at + n + 1 : at + n;
    caret.i = 0;
    anchor = caret;
    doc_modified = 1;
    return 1;
}

/* a line of a contents list: words, a run of dots and a page number */
static int contents_line(const Para *p)
{
    int i = p->len, digits = 0, dots = 0;
    if (p->tbl || p->style != ST_NORMAL) return 0;
    while (i > 0 && p->t[i - 1] >= '0' && p->t[i - 1] <= '9')
        i--, digits++;
    if (!digits || i == 0 || p->t[--i] != ' ') return 0;
    while (i > 0 && p->t[i - 1] == '.')
        i--, dots++;
    return dots >= 5;
}

/* rebuilds the first contents list from the headings as they are now; 0 when there is none to update */
static int update_list(int figures)
{
    enum { MAXH = 40 };
    int at = -1, old = 0;
    for (int i = 0; i + 1 < D.n && at < 0; i++) {
        const Para *p = &D.p[i];
        const char *title = list_title[figures];
        int k = 0;
        while (k < p->len && title[k] && p->t[k] == (u8)title[k])
            k++;
        if (!title[k] && p->len == k && contents_line(&D.p[i + 1])) at = i;
    }
    if (at < 0) return 0;
    while (at + 1 + old < D.n && contents_line(&D.p[at + 1 + old]))
        old++;
    int head[MAXH], n = 0;
    for (int i = at + 1 + old; i < D.n && n < MAXH; i++) /* headings after the list, then any before it */
        if (listed_in(&D.p[i], figures)) head[n++] = i;
    for (int i = 0; i < at && n < MAXH; i++)
        if (listed_in(&D.p[i], figures)) head[n++] = i;
    if (!n) return 0;
    for (; old < n; old++) {
        if (!doc_ins_para(at + 1)) return 0;
        Para *p = &D.p[at + 1];
        p->style = ST_NORMAL;
        p->before = p->after = 0;
        p->list = p->tbl = p->pic = p->align = 0;
        for (int k = 0; k < n; k++)
            if (head[k] > at) head[k]++;
    }
    for (; old > n; old--) {
        doc_del_para(at + 1);
        for (int k = 0; k < n; k++)
            if (head[k] > at) head[k]--;
    }
    number_contents(at, head, n);
    caret = anchor = (Pos){at, 0};
    doc_modified = 1;
    return 1;
}

int ed_insert_contents(void)
{
    return insert_list(0);
}

int ed_insert_figures(void)
{
    return insert_list(1);
}

/* brings the contents list and the table of figures up to date; 0 when the document has neither */
int ed_update_contents(void)
{
    int contents = update_list(0), figures = update_list(1);
    return contents || figures;
}

int ed_update_figures(void)
{
    return update_list(1);
}

int ed_update_toc(void)
{
    return update_list(0);
}

static int para_cmp(const void *a, const void *b)
{
    const Para *x = a, *y = b;
    for (int i = 0; i < x->len && i < y->len; i++) {
        u32 p = x->t[i], q = y->t[i];
        p = down(p), q = down(q);
        if (p != q) return p < q ? -1 : 1;
    }
    return x->len - y->len;
}

static int para_cmp_down(const void *a, const void *b)
{
    return para_cmp(b, a);
}

int ed_sort_paras(int desc)
{
    int from = 0, to = D.n - 1;
    if (ed_has_sel()) {
        Pos a, b;
        ed_sel_range(&a, &b);
        from = a.p, to = b.p;
        if (to > from && b.i == 0) to--; /* a selection that only reaches the next line's start */
    }
    while (to > from && !D.p[to].len)
        to--; /* empty lines at the end stay there */
    for (int i = from; i <= to; i++)
        if (D.p[i].tbl || D.p[i].pic || D.p[i].pagebreak) return 0;
    qsort(D.p + from, to - from + 1, sizeof(Para), desc ? para_cmp_down : para_cmp);
    for (int i = from; i <= to; i++)
        D.p[i].dirty = 1;
    caret.p = from, caret.i = 0;
    anchor = caret;
    doc_modified = 1;
    doc_layout();
    return 1;
}

void ed_move_para(int by)
{
    int to = caret.p + by;
    if (to < 0 || to >= D.n) return;
    Para t = D.p[to];
    D.p[to] = D.p[caret.p];
    D.p[caret.p] = t;
    D.p[to].dirty = D.p[caret.p].dirty = 1;
    caret.p = to;
    anchor = caret;
    doc_modified = 1;
    doc_layout();
}

int doc_word_count(void)
{
    int n = 0;
    for (int pi = 0; pi < D.n; pi++) {
        Para *p = &D.p[pi];
        int in = 0;
        for (int i = 0; i < p->len; i++) {
            int w = p->t[i] > ' ';
            if (w && !in) n++;
            in = w;
        }
    }
    return n;
}

/* ------------------------------------------------------------- mail merge */
enum { MERGE_COLS = 32, MERGE_CELL = 200, MERGE_ROWS = 200, MERGE_PARAS = 4000 };

/* what parts the columns, going by the heading row: whichever of comma, semicolon and tab it has most of */
static char csv_sep(const char *p)
{
    int commas = 0, semis = 0, tabs = 0, quoted = 0;
    while (*p == '\r' || *p == '\n')
        p++;
    for (; *p && (quoted || (*p != '\r' && *p != '\n')); p++) {
        if (*p == '"') quoted = !quoted;
        if (quoted) continue;
        commas += *p == ',', semis += *p == ';', tabs += *p == '\t';
    }
    return tabs > commas && tabs > semis ? '\t' : semis > commas ? ';' : ',';
}

/* the next row of a CSV file into cells; returns how many, 0 at the end */
static int csv_row(const char **at, char sep, char cell[MERGE_COLS][MERGE_CELL])
{
    const char *p = *at;
    while (*p == '\r' || *p == '\n') /* blank lines are not records */
        p++;
    if (!*p) return 0;
    int n = 0, len = 0, quoted = 0;
    for (;;) {
        char c = *p;
        if (quoted && c == '"' && p[1] == '"')
            p++;
        else if (c == '"' && (quoted || !len)) {
            quoted = !quoted;
            p++;
            continue;
        } else if (!c || (!quoted && (c == sep || c == '\r' || c == '\n'))) {
            if (n < MERGE_COLS) cell[n][len] = 0, n++;
            len = 0, quoted = 0;
            if (c != sep) break;
            p++;
            continue;
        }
        if (n < MERGE_COLS && len < MERGE_CELL - 1) cell[n][len++] = (u8)*p < ' ' ? ' ' : *p;
        p++;
    }
    *at = p;
    return n;
}

/* the field starting at i: which heading it names, and where it ends; -1 when it isn't one */
static int merge_field(const Para *p, int i, char head[MERGE_COLS][MERGE_CELL], int cols, int *end)
{
    u32 open = p->t[i];
    if (open != '{' && open != 0xAB) return -1;
    char name[MERGE_CELL];
    int n = 0, j = i + 1;
    for (; j < p->len && p->t[j] != (open == '{' ? '}' : 0xBB); j++) {
        u32 c = p->t[j];
        if (c < ' ' || n >= MERGE_CELL - 5) return -1;
        if (c < 0x80)
            name[n++] = c;
        else if (c < 0x800)
            name[n++] = 0xC0 | c >> 6, name[n++] = 0x80 | (c & 63);
        else
            name[n++] = 0xE0 | ((c >> 12) & 15), name[n++] = 0x80 | ((c >> 6) & 63), name[n++] = 0x80 | (c & 63);
    }
    if (j >= p->len) return -1;
    name[n] = 0;
    for (int k = 0; k < cols; k++)
        if (!strcasecmp(head[k], name)) {
            *end = j + 1;
            return k;
        }
    return -1;
}

static void merge_fill(int pi, char head[MERGE_COLS][MERGE_CELL], char value[MERGE_COLS][MERGE_CELL], int cols,
                       int given)
{
    for (int i = 0; i < D.p[pi].len; i++) {
        Para *p = &D.p[pi];
        int end, k = merge_field(p, i, head, cols, &end);
        if (k < 0) continue;
        u16 fid = p->f[i];
        memmove(p->t + i, p->t + end, (p->len - end) * sizeof *p->t);
        memmove(p->f + i, p->f + end, (p->len - end) * sizeof *p->f);
        p->len -= end - i;
        Pos at = {pi, i};
        for (const char *v = k < given ? value[k] : ""; *v; at.i++)
            if (!raw_insert(at, gfx_utf8_next(&v), fid)) break;
        D.p[pi].dirty = 1;
        i = at.i - 1; /* a value is not searched for fields of its own */
    }
}

/* a copy of paragraph from at place to */
static int merge_copy(int from, int to)
{
    if (!doc_ins_para(to)) return 0;
    Para *s = &D.p[from], *d = &D.p[to];
    u32 *t = malloc(s->len * sizeof *t + 16 * 4);
    u16 *f = malloc(s->len * sizeof *f + 16 * 2);
    if (!t || !f) {
        free(t), free(f);
        return 0;
    }
    memcpy(t, s->t, s->len * sizeof *t);
    memcpy(f, s->f, s->len * sizeof *f);
    para_free(d);
    *d = *s;
    d->t = t, d->f = f, d->cap = s->len + 16;
    d->ln = NULL;
    d->nln = d->lncap = 0;
    d->dirty = 1;
    d->note = 0; /* a comment stays with the first copy, and so does a bookmark */
    d->mark = 0;
    d->sect = 0;
    d->prev = 0;
    return 1;
}

int ed_mail_merge(const char *csv)
{
    static char head[MERGE_COLS][MERGE_CELL], value[MERGE_COLS][MERGE_CELL];
    if (!strncmp(csv, "\xEF\xBB\xBF", 3)) csv += 3;
    const char *at = csv;
    char sep = csv_sep(at);
    int cols = csv_row(&at, sep, head), rows = 0, len = D.n, fields = 0;
    for (const char *p = at; cols && rows <= MERGE_ROWS && csv_row(&p, sep, value);)
        rows++;
    if (!cols || !rows) return MERGE_NO_ROWS;
    if (rows > MERGE_ROWS || (long)rows * len > MERGE_PARAS) return MERGE_TOO_BIG;
    for (int i = 0; i < len; i++)
        for (int k = 0, end; k < D.p[i].len; k++) {
            if (fmt_of(D.p[i].f[k]).foot) return MERGE_FEET;
            fields += merge_field(&D.p[i], k, head, cols, &end) >= 0;
        }
    if (!fields) return MERGE_NO_FIELDS;
    /* copies first, so that each starts from the unfilled original */
    int made = 1;
    for (; made < rows; made++) {
        int i = 0;
        while (i < len && merge_copy(i, made * len + i))
            i++;
        if (i < len) {
            while (i--)
                doc_del_para(made * len + i);
            break;
        }
        D.p[made * len].pagebreak = 1;
    }
    for (int r = 0; r < made; r++) {
        int given = csv_row(&at, sep, value);
        for (int i = 0; i < len; i++)
            merge_fill(r * len + i, head, value, cols, given);
    }
    caret = anchor = (Pos){0, 0};
    doc_modified = 1;
    doc_layout();
    return made;
}

/* ---------------------------------------------------------------- comparing two versions */
#define CMP_WORDS 800
#define CMP_PARAS 1500

/* a word with the spaces after it: where the next one starts */
static int word_end(const Para *p, int i)
{
    while (i < p->len && p->t[i] != ' ')
        i++;
    while (i < p->len && p->t[i] == ' ')
        i++;
    return i;
}

static int word_same(const Para *a, int i, const Para *b, int j)
{
    int n = word_end(a, i) - i;
    return n == word_end(b, j) - j && !memcmp(a->t + i, b->t + j, n * sizeof *a->t);
}

static int para_same(const Para *a, const Para *b)
{
    return a->len == b->len && a->tbl == b->tbl && !a->pic == !b->pic &&
           (!a->len || !memcmp(a->t, b->t, a->len * sizeof *a->t));
}

/* the longest common run of choices: len[i * (m + 1) + j] is what is shared from i and j on */
static u16 *common(int n, int m, int (*same)(int, int))
{
    u16 *len = calloc((size_t)(n + 1) * (m + 1), sizeof *len);
    for (int i = n - 1; len && i >= 0; i--)
        for (int j = m - 1; j >= 0; j--) {
            u16 *at = &len[i * (m + 1) + j];
            u16 down = len[(i + 1) * (m + 1) + j], over = len[i * (m + 1) + j + 1];
            *at = same(i, j) ? len[(i + 1) * (m + 1) + j + 1] + 1 : down > over ? down : over;
        }
    return len;
}

static const Para *cmp_a, *cmp_b;
static int cmp_at[CMP_WORDS], cmp_bt[CMP_WORDS], cmp_first;
static int same_word(int i, int j)
{
    return word_same(cmp_a, cmp_at[i], cmp_b, cmp_bt[j]);
}
static int same_para(int i, int j)
{
    return para_same(&D.p[i], &D.p[cmp_first + j]);
}

static int words_of(const Para *p, int *at)
{
    int n = 0;
    for (int i = 0; i < p->len; i = word_end(p, i)) {
        if (n == CMP_WORDS) return -1;
        at[n++] = i;
    }
    return n;
}

/* makes one paragraph of an old and a new one, word by word. 0 if they have too little to do with each other */
static int blend(Para *a, const Para *b, u16 ins, u16 del)
{
    if (a->tbl || b->tbl || a->pic || b->pic || !a->len || !b->len) return 0;
    int n = words_of(a, cmp_at), m = words_of(b, cmp_bt);
    if (n < 0 || m < 0) return 0;
    cmp_a = a, cmp_b = b;
    u16 *len = common(n, m, same_word);
    if (!len) return 0;
    if (len[0] * 5 < (n + m)) { /* under two words in five shared */
        free(len);
        return 0;
    }
    int size = a->len + b->len, k = 0;
    u32 *t = malloc(size * sizeof *t);
    u16 *f = malloc(size * sizeof *f);
    if (!t || !f) {
        free(len), free(t), free(f);
        return 0;
    }
    for (int i = 0, j = 0; i < n || j < m;) {
        const Para *from;
        int s, mark = 0;
        if (i < n && j < m && same_word(i, j))
            from = a, s = cmp_at[i++], j++;
        else if (i < n && (j >= m || len[(i + 1) * (m + 1) + j] >= len[i * (m + 1) + j + 1]))
            from = a, s = cmp_at[i++], mark = del << 8;
        else
            from = b, s = cmp_bt[j++], mark = ins;
        for (int e = word_end(from, s); s < e; s++, k++) {
            Fmt look = fmt_of(from->f[s]);
            look.rev = (u16)mark;
            t[k] = from->t[s], f[k] = fmt_intern(look);
        }
    }
    free(len);
    if (para_reserve(a, k + 1)) {
        memcpy(a->t, t, k * sizeof *t);
        memcpy(a->f, f, k * sizeof *f);
        a->len = k;
        a->dirty = 1;
    }
    free(t), free(f);
    return 1;
}

static void mark_whole(Para *p, u16 mark)
{
    for (int i = 0; i < p->len; i++)
        if (!(p->tbl && p->t[i] == '\t')) set_rev(p, i, mark);
    if (!p->tbl) p->prev = mark;
    p->dirty = 1;
}

int ed_compare(int first)
{
    while (D.n > first && !D.p[D.n - 1].len && !D.p[D.n - 1].pic) /* what reading it in leaves at the end */
        doc_del_para(D.n - 1);
    int tail = 0; /* empty lines the first version ends with: not compared, and kept at the end */
    while (tail < first - 1 && !D.p[first - 1 - tail].len && !D.p[first - 1 - tail].pic)
        tail++;
    int n = first - tail, m = D.n - first;
    if (n < 1 || n > CMP_PARAS || m > CMP_PARAS) return -1;
    cmp_first = first;
    u16 *len = common(n, m, same_para);
    Para *out = malloc((size_t)(n + tail + m) * sizeof *out);
    if (!len || !out) {
        free(len), free(out);
        return -1;
    }
    int was = doc_tracking;
    doc_tracking = 1;
    u16 ins = cur_mark() & 255, del = ins;
    doc_tracking = was;
    int k = 0, changes = 0;
    for (int i = 0, j = 0; i < n || j < m;) {
        if (i < n && j < m && same_para(i, j)) {
            out[k++] = D.p[i++];
            para_free(&D.p[first + j++]);
            continue;
        }
        /* the run of lines on either side up to the next one they share */
        int i1 = i, j1 = j;
        while ((i1 < n || j1 < m) && !(i1 < n && j1 < m && same_para(i1, j1))) {
            if (i1 < n && (j1 >= m || len[(i1 + 1) * (m + 1) + j1] >= len[i1 * (m + 1) + j1 + 1]))
                i1++;
            else
                j1++;
        }
        while (i < i1 || j < j1) {
            changes++;
            if (i < i1 && j < j1 && blend(&D.p[i], &D.p[first + j], ins, del)) {
                out[k++] = D.p[i++];
                para_free(&D.p[first + j++]);
            } else if (i < i1) {
                mark_whole(&D.p[i], (u16)(del << 8));
                out[k++] = D.p[i++];
            } else {
                mark_whole(&D.p[first + j], ins);
                out[k++] = D.p[first + j++];
            }
        }
    }
    for (int i = n; i < first; i++)
        out[k++] = D.p[i];
    memcpy(D.p, out, k * sizeof *out);
    D.n = k;
    free(out), free(len);
    caret.p = caret.i = 0;
    anchor = caret;
    doc_modified = 1;
    return changes;
}
