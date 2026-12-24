/* File > Export PDF for a sheet: the cells in use and what floats over them, as many columns and rows to a page as
   fit, landscape when they are wider than the page. A chart or picture that crosses a page edge is carried on over it.
 */
#include <time.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "pdf.h"
#include "pdfw.h"

#define EDGE   36.0f
#define SCALE  0.75f /* screen pixels to points */
#define TEXT   10.0f
#define ACROSS 64

typedef struct {
    Sheet *sh;
    float w, h;
    int ncols, nrows;            /* pages across and down */
    int col0[ACROSS], row0[512]; /* where each starts */
    int lastc, lastr;
    float paper_w, paper_h;
    float ml, mr, mt, mb;  /* margins, as the cells see the page */
    float pl, pr;          /* and left and right on the paper itself */
    float hw, hh;          /* the room the row numbers and column letters take, when printed */
    float scale;           /* below 1 when shrunk to take every column */
    float tw;              /* the width the repeated columns take */
    float th;              /* how tall the repeated rows are, 0 for none */
    int used[1024], nused; /* the pages with something on them */
    void (*chart)(PdfOut *o, Chart *ch, float w, float h); /* draws one at the origin, as on screen */
    int before, of;                                        /* pages of other sheets ahead of it, and in all */
    RuleSeen seen[MAXRULES];                               /* what each rule found in its range */
} Job;

static float col_pt(const Sheet *sh, int c)
{
    return sh->colw[c] * SCALE; /* a hidden one has no width */
}

static float row_pt(const Sheet *sh, int r)
{
    return sh->rowh[r] * SCALE;
}

static const RuleSeen *seen_by; /* those of the sheet whose page is being made */

static float text_wide(const char *s, int n, int face, float pt)
{
    float wide = 0;
    for (const u8 *p = (const u8 *)s; n > 0 && *p; p++, n--)
        if ((*p & 0xC0) != 0x80) wide += gfx_adv_em(face, *p < 128 ? *p : 'x') * pt;
    return wide;
}

/* the lines under and through a run of text that starts at x and is long points wide */
static void decorate(PdfOut *o, float x, float base, float length, float pt, int flags, u32 rgb)
{
    if (flags & (S_U | S_DBLU)) pdfw_box(o, x, base + 1.5f, length, 0.6f, rgb);
    if (flags & S_DBLU) pdfw_box(o, x, base + 3.5f, length, 0.6f, rgb);
    if (flags & S_STRIKE) pdfw_box(o, x, base - pt * 0.3f, length, 0.6f, rgb);
}

/* the text in lines no wider than the cell, spread to both sides when it is justified */
static void wrapped_out(PdfOut *o, const char *t, float pt, float x, float y, float wide, int how, int face, int metric,
                        int spread, int flags, u32 rgb)
{
    for (float base = y + pt; *t; base += pt * 1.15f) {
        int n = 0, space = 0;
        float used = 0;
        while (t[n] && t[n] != '\n' && n < 120) {
            int len = 1;
            while ((t[n + len] & 0xC0) == 0x80)
                len++;
            float one = text_wide(t + n, len, metric, pt);
            if (used + one > wide && n) {
                if (space) n = space; /* leave the word for the next line */
                break;
            }
            used += one;
            n += len;
            if (t[n - 1] == ' ') space = n;
        }
        char line[128];
        memcpy(line, t, n);
        line[n] = 0;
        t += n;
        int last = !*t || *t == '\n';
        if (*t == '\n') t++;
        while (n && line[n - 1] == ' ')
            line[--n] = 0;
        int gaps = 0;
        for (int i = 0; i < n; i++)
            gaps += line[i] == ' ';
        float extra = spread && !last && gaps ? (wide - text_wide(line, n, metric, pt)) / gaps : 0;
        if (extra > 0) {
            float at = x + 2, gap = gfx_adv_em(metric, ' ') * pt + extra;
            for (char *word = line, *end; word; word = end) {
                if ((end = strchr(word, ' '))) *end++ = 0;
                pdfw_label(o, word, pt, at, base, 0, face, rgb);
                at += text_wide(word, 127, metric, pt) + gap;
            }
            decorate(o, x + 2, base, wide, pt, flags, rgb);
        } else {
            float length = text_wide(line, n, metric, pt);
            float to = how == 1 ? x + 2 + wide / 2 : how == 2 ? x + 2 + wide : x + 2;
            pdfw_label(o, line, pt, to, base, how, face, rgb);
            decorate(o, how == 1 ? to - length / 2 : how == 2 ? to - length : to, base, length, pt, flags, rgb);
        }
    }
}

static void cell_out(PdfOut *o, Sheet *sh, int r, int c, float x, float y, float w, float h)
{
    Cell *cell = sheet_cell(sh, r, c, 0);
    CStyle st = style_get(cell ? cell->style : 0);
    if (st.hasfill) pdfw_box(o, x, y, w, h, st.fill & 0xFFFFFF);
    for (int n = 0; n < sh->nrule * 2; n++) { /* the colouring that goes by what the cells hold, icons last */
        int i = n % sh->nrule;
        if ((sh->rules[i].type == RULE_ICONS) != (n >= sh->nrule)) continue;
        u32 rgb;
        float part;
        int how = rule_paint(sh, &sh->rules[i], &seen_by[i], r, c, &rgb, &part);
        if (how == PAINT_FILL) pdfw_box(o, x, y, w, h, rgb);
        if (how == PAINT_BAR) pdfw_box(o, x + 1, y + 2, (w - 3) * part, h - 4, rgb);
        if (how == PAINT_ICON) {
            float box[8][4], size = h * 0.6f;
            for (int n = icon_boxes((int)part, size, box); n--;)
                pdfw_box(o, x + 3 + box[n][0], y + (h - size) / 2 + box[n][1], box[n][2], box[n][3], rgb);
        }
    }
    if (st.border & BD_T) pdfw_box(o, x, y, w, 0.7f, 0);
    if (st.border & BD_B) pdfw_box(o, x, y + h, w, 0.7f, 0);
    if (st.border & BD_L) pdfw_box(o, x, y, 0.7f, h, 0);
    if (st.border & BD_R) pdfw_box(o, x + w, y, 0.7f, h, 0);
    if (!cell) return;
    char t[128];
    Val v = cell_value(sh, r, c);
    cell_display(sh, r, c, t, sizeof t);
    if (sh->no_zero && v.t == V_NUM && v.n == 0) return;
    if (v.t == V_NUM && icons_alone(sh, r, c)) return;
    if (!t[0]) return;
    int face = (st.flags & S_B ? 1 : 0) + (st.flags & S_I ? 2 : 0);
    float pt = st.size ? st.size * SCALE : TEXT;
    float wide = 0;
    for (const u8 *p = (const u8 *)t; *p; p++)
        if ((*p & 0xC0) != 0x80) wide += gfx_adv_em(FACE(0, st.flags & S_B, st.flags & S_I), *p < 128 ? *p : 'x') * pt;
    int how = st.align == AL_CENTER || st.align == AL_ACROSS                  ? 1
              : st.align == AL_RIGHT || (st.align != AL_LEFT && v.t == V_NUM) ? 2
                                                                              : 0;
    float in = st.indent * 9.0f * SCALE; /* steps in from the side it is aligned to */
    float at = how == 1 ? x + w / 2 : how == 2 ? x + w - 2 - in : x + 2 + in;
    float base = st.valign == 1              ? y + pt * 0.85f + 1
                 : st.valign == 0 && st.size ? y + h - pt * 0.25f - 1
                                             : y + h - (h - pt * 0.72f) / 2;
    u32 ink = st.color & 0xFFFFFF;
    if (v.t == V_NUM && st.numfmt == NF_NEGRED && !st.code && t[0] == '(') ink = 0xC00000;
    if (v.t == V_NUM && st.code && code_colour(st.code, v.n)) ink = code_colour(st.code, v.n);
    const char *url = NULL;
    for (int i = 0; i < sh->nlinks && !url; i++)
        if (sh->links[i].r == r && sh->links[i].c == c) url = sh->links[i].url;
    if (st.turn) {
        PDFW_PUT(o, "q %.2f %.2f %.2f %.2f re W n\n", x, o->high - y - h, w, h);
        if (st.turn == 255) { /* one letter above the next */
            int letters = 0;
            for (const char *p = t; *p; p++)
                letters += (*p & 0xC0) != 0x80;
            float down = st.valign == 1 ? y + pt : y + h - (letters - 1) * pt - pt * 0.3f;
            if (down < y + pt) down = y + pt;
            for (const char *p = t; *p;) {
                char one[5];
                int n = 0;
                do
                    one[n++] = *p++;
                while (n < 4 && (*p & 0xC0) == 0x80);
                one[n] = 0;
                pdfw_label(o, one, pt, x + w / 2, down, 1, face, ink);
                down += pt;
            }
        } else {
            float ox, oy;
            float deg = turned_place(st.turn, wide, pt, x, y, w, h, st.align, st.valign == 1, &ox, &oy);
            float c = cosf(deg * 0.017453293f), s = sinf(deg * 0.017453293f), px = ox, py = o->high - oy;
            PDFW_PUT(o, "%.5f %.5f %.5f %.5f %.2f %.2f cm\n", c, s, -s, c, px - c * px + s * py, py - s * px - c * py);
            pdfw_label(o, t, pt, ox, oy, 0, face, ink);
        }
        PDFW_PUT(o, "Q\n");
        if (url) pdfw_link(o, x, y, w, h, url);
        return;
    }
    if (((st.flags & S_WRAP) || st.align == AL_BOTH) && v.t != V_NUM) {
        PDFW_PUT(o, "q %.2f %.2f %.2f %.2f re W n\n", x, o->high - y - h, w, h);
        wrapped_out(o, t, pt, x, y, w - 4, how, face, FACE(0, st.flags & S_B, st.flags & S_I), st.align == AL_BOTH,
                    url ? st.flags | S_U : st.flags, url ? 0x0563C1 : ink);
        if (url) pdfw_link(o, x, y, w, h, url);
        PDFW_PUT(o, "Q\n");
        return;
    }
    PDFW_PUT(o, "q %.2f %.2f %.2f %.2f re W n\n", x, o->high - y - h,
             how == 0 && wide > w - 4 && v.t != V_NUM ? wide + 4 : w, h); /* long words run on to the right */
    if (url) ink = 0x0563C1;
    pdfw_label(o, t, pt, at, base, how, face, ink);
    float line = fminf(wide, how == 0 && v.t != V_NUM ? wide : w - 4);
    decorate(o,
             how == 1   ? at - line / 2
             : how == 2 ? at - line
                        : at,
             base, line, pt, url ? st.flags | S_U : st.flags, ink);
    if (url) pdfw_link(o, x, y, w, h, url); /* the whole cell clicks through */
    PDFW_PUT(o, "Q\n");
}

/* whether a page across and down has any cell to show or anything floating over it */
static int has_something(const Job *j, int across, int down)
{
    Sheet *sh = j->sh;
    int c1 = across + 1 < j->ncols ? j->col0[across + 1] - 1 : j->lastc;
    int r1 = down + 1 < j->nrows ? j->row0[down + 1] - 1 : j->lastr;
    for (int r = j->row0[down]; r <= r1; r++)
        for (int c = j->col0[across]; c <= c1; c++) {
            const Cell *x = sheet_cell(sh, r, c, 0);
            if (!x || !row_pt(sh, r) || !col_pt(sh, c)) continue;
            CStyle st = style_get(x->style);
            if (x->isf || x->type != V_EMPTY || st.hasfill || st.border) return 1;
        }
    float left = 0, top = 0, wide = 0, deep = 0;
    for (int c = 0; c <= c1; c++)
        *(c < j->col0[across] ? &left : &wide) += col_pt(sh, c);
    for (int r = 0; r <= r1; r++)
        *(r < j->row0[down] ? &top : &deep) += row_pt(sh, r);
    for (int i = 0; j->chart && i < sh->nchart; i++) {
        const Chart *ch = &sh->charts[i];
        float x = ch->x * SCALE - left, y = ch->y * SCALE - top;
        if (x + ch->w * SCALE > 0 && y + ch->h * SCALE > 0 && x < wide && y < deep) return 1;
    }
    return 0;
}

/* the faint frame of a cell, when gridlines are printed */
static void grid_box(PdfOut *o, const Sheet *sh, float x, float y, float w, float h)
{
    if (!sh->grid_print) return;
    pdfw_box(o, x, y, w, 0.4f, 0xB0B0B0);
    pdfw_box(o, x, y + h, w, 0.4f, 0xB0B0B0);
    pdfw_box(o, x, y, 0.4f, h, 0xB0B0B0);
    pdfw_box(o, x + w, y, 0.4f, h, 0xB0B0B0);
}

/* The cell at r,c, placed at x,y, among rows r0..r1 and columns c0..c1 of the page. A merged block
 * is drawn once, from its own first cell at its full size, cut to the part that falls here. */
static void spark_line_pdf(void *ud, float x1, float y1, float x2, float y2, u32 rgb)
{
    pdfw_line(ud, x1, y1, x2, y2, (rgb << 8) | 255);
}

static void spark_box_pdf(void *ud, float x, float y, float w, float h, u32 rgb)
{
    pdfw_box(ud, x, y, w, h, rgb);
}

static void put_cell(PdfOut *o, Sheet *sh, int r, int c, float x, float y, int r0, int r1, int c0, int c1)
{
    const Merge *m = NULL;
    for (int i = 0; i < sh->nmerge && !m; i++) {
        const Merge *q = &sh->merges[i];
        if (r >= q->r1 && r <= q->r2 && c >= q->c1 && c <= q->c2) m = q;
    }
    if (!m) {
        grid_box(o, sh, x, y, col_pt(sh, c), row_pt(sh, r));
        cell_out(o, sh, r, c, x, y, col_pt(sh, c), row_pt(sh, r));
        const Spark *s = spark_at(sh, r, c);
        if (s) {
            SparkPen pen = {spark_line_pdf, spark_box_pdf, o};
            spark_plot(sh, s, x, y, col_pt(sh, c), row_pt(sh, r), &pen);
        }
        return;
    }
    for (int k = m->r1 > r0 ? m->r1 : r0; k < r; k++)
        if (row_pt(sh, k)) return; /* drawn from an earlier row */
    for (int k = m->c1 > c0 ? m->c1 : c0; k < c; k++)
        if (col_pt(sh, k)) return;
    float wide = 0, tall = 0, left = 0, up = 0, seen_w = 0, seen_h = 0;
    for (int k = m->c1; k <= m->c2; k++) {
        wide += col_pt(sh, k);
        if (k < c) left += col_pt(sh, k);
        if (k >= c && k <= c1) seen_w += col_pt(sh, k);
    }
    for (int k = m->r1; k <= m->r2; k++) {
        tall += row_pt(sh, k);
        if (k < r) up += row_pt(sh, k);
        if (k >= r && k <= r1) seen_h += row_pt(sh, k);
    }
    PDFW_PUT(o, "q %.2f %.2f %.2f %.2f re W n\n", x - 0.7f, o->high - y - seen_h - 0.7f, seen_w + 1.4f, seen_h + 1.4f);
    grid_box(o, sh, x - left, y - up, wide, tall);
    cell_out(o, sh, m->r1, m->c1, x - left, y - up, wide, tall);
    PDFW_PUT(o, "Q\n");
}

#define HEAD_W 28.0f
#define HEAD_H 14.0f

/* a grey box with a column's letter or a row's number in it */
static void head_box(PdfOut *o, float x, float y, float w, float h, const char *text)
{
    pdfw_box(o, x, y, w, h, 0xE8E8E8);
    pdfw_box(o, x, y, w, 0.5f, 0x909090);
    pdfw_box(o, x, y + h, w, 0.5f, 0x909090);
    pdfw_box(o, x, y, 0.5f, h, 0x909090);
    pdfw_box(o, x + w, y, 0.5f, h, 0x909090);
    pdfw_label(o, text, 8, x + w / 2, y + h / 2 + 3, 1, 0, 0x404040);
}

static void column_heads(PdfOut *o, const Sheet *sh, int from, int upto, float *x, float top)
{
    for (int c = from; c <= upto; *x += col_pt(sh, c), c++) {
        char name[8];
        col_name(c, name);
        if (col_pt(sh, c)) head_box(o, *x, top, col_pt(sh, c), HEAD_H, name);
    }
}

static void row_heads(PdfOut *o, const Sheet *sh, int from, int upto, float *y, float left)
{
    for (int r = from; r <= upto; *y += row_pt(sh, r), r++) {
        char num[12];
        snprintf(num, sizeof num, "%d", r + 1);
        if (row_pt(sh, r)) head_box(o, left, *y, HEAD_W, row_pt(sh, r), num);
    }
}

/* one row of a page: the repeated columns if it has them, then its own */
static void row_out(PdfOut *o, const Job *j, int r, int r0, int r1, int from, int upto, float tw, float y)
{
    Sheet *sh = j->sh;
    float x = j->ml + j->hw;
    int last = sh->tcol + sh->ntcols - 1;
    for (int c = sh->tcol; tw && c <= last; x += col_pt(sh, c), c++)
        if (col_pt(sh, c)) put_cell(o, sh, r, c, x, y, r0, r1, sh->tcol, last);
    for (int c = from; c <= upto; x += col_pt(sh, c), c++)
        if (col_pt(sh, c)) put_cell(o, sh, r, c, x, y, r0, r1, from, upto);
}

/* The comments, listed by cell on pages after the cells. Draws those on page `want` when there is
 * somewhere to draw them, and gives how many pages the list takes. */
static int note_pages(const Job *j, PdfOut *o, int want)
{
    const Sheet *sh = j->sh;
    const float pt = 10, step = 14, wide = j->paper_w - j->pl - j->pr, deep = j->paper_h - j->mb * j->scale;
    const float top = j->mt * j->scale;
    float y = top;
    int page = 0, before = -1;
    for (int n = 0; sh->note_print && n < sh->nnotes; n++) {
        const Note *q = NULL; /* the next one, reading along the rows */
        for (int i = 0; i < sh->nnotes; i++) {
            const Note *m = &sh->notes[i];
            int at = m->r * MAXC + m->c;
            if (at > before && (!q || at < q->r * MAXC + q->c)) q = m;
        }
        if (!q) break;
        before = q->r * MAXC + q->c;
        char col[8], text[sizeof q->text + 24];
        col_name(q->c, col);
        snprintf(text, sizeof text, "%s%d: %s", col, q->r + 1, q->text);
        for (const char *s = text; *s;) {
            int len = 0, space = 0;
            float used = 0;
            while (s[len] && s[len] != '\n' && len < 240) {
                int one = 1;
                while ((s[len + one] & 0xC0) == 0x80)
                    one++;
                used += text_wide(s + len, one, FACE(0, 0, 0), pt);
                if (used > wide && len) {
                    if (space) len = space; /* leave the word for the next line */
                    break;
                }
                len += one;
                if (s[len - 1] == ' ') space = len;
            }
            char line[256];
            memcpy(line, s, len);
            line[len] = 0;
            s += len;
            if (*s == '\n') s++;
            if (y + step > deep) page++, y = top;
            y += step;
            if (o && page == want) pdfw_label(o, line, pt, j->pl, y, 0, 0, 0);
        }
        y += step / 2;
    }
    return before < 0 ? 0 : page + 1;
}

/* A header or footer as a file writes it: &L, &C and &R start the three parts, &P is the page, &N the
 * number of pages, &A the sheet, &D the date, && an ampersand. The codes for looks are passed over. */
static void band_out(PdfOut *o, const Job *j, const char *s, float y, int page)
{
    char part[3][256] = {{0}};
    int at = 1;
    while (*s) {
        char add[64] = {0};
        if (*s != '&') {
            add[0] = *s++;
        } else {
            int code = s[1];
            s += code ? 2 : 1;
            if (code == 'L' || code == 'C' || code == 'R') {
                at = code == 'L' ? 0 : code == 'C' ? 1 : 2;
                continue;
            }
            if (code == 'P')
                snprintf(add, sizeof add, "%d", page);
            else if (code == 'N')
                snprintf(add, sizeof add, "%d", j->of);
            else if (code == 'A')
                snprintf(add, sizeof add, "%s", j->sh->name);
            else if (code == 'D') {
                time_t now = time(NULL);
                strftime(add, sizeof add, "%Y-%m-%d", localtime(&now));
            } else if (code == '&')
                add[0] = '&';
            else if (code == '"') { /* a font's name */
                while (*s && *s++ != '"') {
                }
            } else if (code >= '0' && code <= '9') { /* a size */
                while (*s >= '0' && *s <= '9')
                    s++;
            } else if (code == 'K') { /* a colour */
                for (int i = 0; i < 6 && *s; i++)
                    s++;
            }
        }
        size_t have = strlen(part[at]);
        snprintf(part[at] + have, sizeof part[at] - have, "%s", add);
    }
    const float right = j->w * j->scale - j->pr;
    for (int i = 0; i < 3; i++)
        if (part[i][0])
            pdfw_label(o, part[i], 8, i == 0 ? j->pl : i == 1 ? (j->pl + right) / 2 : right, y, i, 0, 0x404040);
}

static void draw_job(PdfOut *o, int k, const Job *j)
{
    seen_by = j->seen;
    if (k >= j->nused) {
        note_pages(j, o, k - j->nused);
        return;
    }
    Sheet *sh = j->sh;
    int across = j->used[k] / j->nrows, down = j->used[k] % j->nrows;
    int c1 = across + 1 < j->ncols ? j->col0[across + 1] - 1 : j->lastc;
    int r1 = down + 1 < j->nrows ? j->row0[down + 1] - 1 : j->lastr;
    float paper = o->high;
    if (j->scale < 1) { /* the cells on a larger page, shrunk; the foot stays full size */
        PDFW_PUT(o, "q %.4f 0 0 %.4f 0 0 cm\n", j->scale, j->scale);
        o->high = j->h;
        o->zoom = j->scale;
    }
    float y = j->mt + j->hh;
    float th = j->th && j->row0[down] >= sh->trow + sh->ntrows ? j->th : 0; /* not where they are already */
    float tw = j->tw && j->col0[across] >= sh->tcol + sh->ntcols ? j->tw : 0;
    float over = 0; /* how far the page's cells move right to sit in the middle */
    if (sh->centred) {
        float used = j->hw + tw;
        for (int c = j->col0[across]; c <= c1; c++)
            used += col_pt(sh, c);
        over = fmaxf(0, (j->w - j->ml - j->mr - used) / 2);
        PDFW_PUT(o, "q 1 0 0 1 %.2f 0 cm\n", over);
        o->shift = over;
    }
    if (th)
        for (int r = sh->trow; r < sh->trow + sh->ntrows; y += row_pt(sh, r), r++)
            if (row_pt(sh, r)) row_out(o, j, r, sh->trow, sh->trow + sh->ntrows - 1, j->col0[across], c1, tw, y);
    for (int r = j->row0[down]; r <= r1; y += row_pt(sh, r), r++)
        if (row_pt(sh, r)) row_out(o, j, r, j->row0[down], r1, j->col0[across], c1, tw, y);
    if (j->hw) {
        float hx = j->ml + j->hw, hy = j->mt + j->hh;
        if (tw) column_heads(o, sh, sh->tcol, sh->tcol + sh->ntcols - 1, &hx, j->mt);
        column_heads(o, sh, j->col0[across], c1, &hx, j->mt);
        if (th) row_heads(o, sh, sh->trow, sh->trow + sh->ntrows - 1, &hy, j->ml);
        row_heads(o, sh, j->row0[down], r1, &hy, j->ml);
    }
    /* where this page's cells start on the sheet, and how far they go, in points */
    float left = 0, top = 0, wide = 0, deep = 0;
    for (int c = 0; c <= c1; c++)
        *(c < j->col0[across] ? &left : &wide) += col_pt(sh, c);
    for (int r = 0; r <= r1; r++)
        *(r < j->row0[down] ? &top : &deep) += row_pt(sh, r);
    for (int i = 0; j->chart && i < sh->nchart; i++) {
        Chart *ch = &sh->charts[i];
        float x = ch->x * SCALE - left, y = ch->y * SCALE - top;
        /* the part of it that falls among this page's cells */
        if (x + ch->w * SCALE <= 0 || y + ch->h * SCALE <= 0 || x >= wide || y >= deep) continue;
        float high = o->high;
        PDFW_PUT(o, "q %.2f %.2f %.2f %.2f re W n\n", j->ml + j->hw + tw - 1, high - j->mt - j->hh - th - deep - 1,
                 wide + 2, deep + 2);
        /* the screen's pixels, scaled and moved to where it goes */
        PDFW_PUT(o, "q %.2f 0 0 %.2f %.2f %.2f cm\n", SCALE, SCALE, j->ml + j->hw + tw + x,
                 high - j->mt - j->hh - th - y);
        o->high = 0;
        j->chart(o, ch, ch->w, ch->h);
        pdfw_unclip(o);
        o->high = high;
        PDFW_PUT(o, "Q\nQ\n");
    }
    if (sh->centred) PDFW_PUT(o, "Q\n");
    o->shift = 0;
    if (j->scale < 1) {
        PDFW_PUT(o, "Q\n");
        o->high = paper;
        o->zoom = 0;
    }
    if (sh->head[0]) band_out(o, j, sh->head, 20, j->before + k + 1);
    if (sh->foot[0]) {
        band_out(o, j, sh->foot, paper - 18, j->before + k + 1);
        return;
    }
    char num[24];
    snprintf(num, sizeof num, "%d / %d", j->before + k + 1, j->of);
    pdfw_label(o, sh->name, 8, j->pl, paper - 18, 0, 0, 0x808080);
    pdfw_label(o, num, 8, j->w * j->scale - j->pr, paper - 18, 2, 0, 0x808080);
}

/* works out where one sheet's pages fall, and how many there are, comments and all */
static int prepare(Job *out, Sheet *sh, void (*chart)(PdfOut *, Chart *, float, float))
{
    static Job j;
    memset(&j, 0, sizeof j);
    j.sh = sh;
    j.chart = chart;
    j.lastc = sh->maxc < 0 ? 0 : sh->maxc;
    j.lastr = sh->maxr < 0 ? 0 : sh->maxr;
    for (int i = 0; chart && i < sh->nchart; i++) { /* the pages reach as far as what floats over the cells */
        const Chart *ch = &sh->charts[i];
        float x = 0, y = 0;
        int c = 0, r = 0;
        while (c < MAXC - 1 && x + sh->colw[c] < ch->x + ch->w)
            x += sh->colw[c++];
        while (r < MAXR - 1 && y + sh->rowh[r] < ch->y + ch->h)
            y += sh->rowh[r++];
        if (c > j.lastc) j.lastc = c;
        if (r > j.lastr) j.lastr = r;
    }
    int firstc = 0, firstr = 0;
    if (sh->nparea) { /* only what was chosen to be printed */
        const Merge *m = &sh->parea[0];
        firstc = m->c1, firstr = m->r1, j.lastc = m->c2, j.lastr = m->r2;
        j.col0[0] = firstc, j.row0[0] = firstr;
    }
    if (sh->head_print) j.hw = HEAD_W, j.hh = HEAD_H;
    int own = sh->marg[0] || sh->marg[1] || sh->marg[2] || sh->marg[3];
    j.pl = own ? sh->marg[0] * 72 : EDGE;
    j.pr = own ? sh->marg[1] * 72 : EDGE;
    float total = j.hw;
    for (int c = firstc; c <= j.lastc; c++)
        total += col_pt(sh, c);
    /* the sheet's paper standing upright, in points */
    float across_it = sh->paper == 1 || sh->paper == 5 ? 612 : sh->paper == 8 ? 842 : 595;
    float down_it = sh->paper == 1 ? 792 : sh->paper == 5 ? 1008 : sh->paper == 8 ? 1191 : 842;
    int wide = sh->turned ? sh->turned == 2 : total > across_it - j.pl - j.pr;
    float paper_w = wide ? down_it : across_it, paper_h = wide ? across_it : down_it;
    j.scale = sh->pscale ? sh->pscale / 100.0f : 1;
    if (sh->fit && total > paper_w - j.pl - j.pr) j.scale = fmaxf(0.1f, (paper_w - j.pl - j.pr) / total - 0.001f);
    j.w = paper_w / j.scale; /* the page as the cells see it */
    j.h = paper_h / j.scale;
    /* the usual margin shrinks with the cells; a chosen one stays the size it says on the paper */
    j.ml = own ? j.pl / j.scale : EDGE;
    j.mr = own ? j.pr / j.scale : EDGE;
    j.mt = own ? sh->marg[2] * 72 / j.scale : EDGE;
    j.mb = own ? sh->marg[3] * 72 / j.scale : EDGE;
    float used = 0;
    j.ncols = j.nrows = 1;
    for (int c = sh->tcol; c < sh->tcol + sh->ntcols && c < MAXC; c++)
        j.tw += col_pt(sh, c);
    if (j.tw > (j.w - j.ml - j.mr - j.hw) / 2) j.tw = 0; /* too wide to be worth repeating */
    float across = j.w - j.ml - j.mr - j.hw;
    for (int c = firstc; c <= j.lastc; used += col_pt(sh, c), c++)
        if (used && (used + col_pt(sh, c) > across || sh->cbreak[c]) && j.ncols < ACROSS) {
            j.col0[j.ncols++] = c, used = 0;
            across = j.w - j.ml - j.mr - j.hw - (c >= sh->tcol + sh->ntcols ? j.tw : 0);
        }
    for (int r = sh->trow; r < sh->trow + sh->ntrows && r < MAXR; r++)
        j.th += row_pt(sh, r);
    if (j.th > (j.h - j.mt - j.mb) / 2) j.th = 0; /* too tall to be worth repeating */
    used = 0;
    float room = j.h - j.mt - j.mb - j.hh;
    for (int r = firstr; r <= j.lastr; used += row_pt(sh, r), r++)
        if (used && (used + row_pt(sh, r) > room || sh->rbreak[r]) && j.nrows < 512) {
            j.row0[j.nrows++] = r, used = 0;
            room = j.h - j.mt - j.mb - j.hh - (r >= sh->trow + sh->ntrows ? j.th : 0);
        }
    for (int k = 0; k < j.ncols * j.nrows && j.nused < 1024; k++)
        if (has_something(&j, k / j.nrows, k % j.nrows)) j.used[j.nused++] = k;
    if (!j.nused) j.used[j.nused++] = 0; /* an empty sheet still makes a page */
    for (int k = 0; k < sh->nrule; k++)
        rule_look(sh, &sh->rules[k], &j.seen[k]);
    j.paper_w = paper_w, j.paper_h = paper_h;
    *out = j;
    return j.nused + note_pages(out, NULL, 0);
}

/* the sheets going into one file */
typedef struct {
    Job job[MAXSHEETS];
    int n, first[MAXSHEETS + 1];
} Pages;

static const Job *job_of(const Pages *p, int *k)
{
    int i = 0;
    while (i + 1 < p->n && *k >= p->first[i + 1])
        i++;
    *k -= p->first[i];
    return &p->job[i];
}

static void page_size(int k, float *w, float *h, void *ud)
{
    const Job *j = job_of(ud, &k);
    *w = j->paper_w, *h = j->paper_h;
}

static void draw_page(PdfOut *o, int k, void *ud)
{
    const Job *j = job_of(ud, &k);
    int was = B.active; /* charts and pictures are drawn from the sheet in front */
    for (int i = 0; i < B.n; i++)
        if (B.s[i] == j->sh) B.active = i;
    draw_job(o, k, j);
    B.active = was;
}

static int pages_save(Sheet *const *sheets, int count, const char *path, void (*chart)(PdfOut *, Chart *, float, float),
                      const PdfPic *pics, int npics)
{
    static Pages p;
    static PdfMark marks[MAXSHEETS];
    static u32 names[MAXSHEETS][40];
    int total = 0;
    p.n = 0;
    for (int i = 0; i < count && i < MAXSHEETS; i++) {
        p.first[p.n] = total;
        total += prepare(&p.job[p.n], sheets[i], chart);
        p.n++;
    }
    for (int i = 0, ahead = 0, of = 0; i < 2; i++) { /* the cell pages are numbered right through */
        for (int s = 0; s < p.n; s++) {
            if (!i)
                of += p.job[s].nused;
            else
                p.job[s].before = ahead, p.job[s].of = of, ahead += p.job[s].nused;
        }
    }
    if (p.n > 1) {
        for (int s = 0; s < p.n; s++) {
            int len = 0;
            for (const char *t = p.job[s].sh->name; *t && len < 40;)
                names[s][len++] = gfx_utf8_next(&t);
            marks[s] = (PdfMark){names[s], len, 0, p.first[s], p.job[s].paper_h};
        }
        pdfw_outline(marks, p.n);
    }
    pdfw_sizes(page_size);
    int ok = pdfw_save(path, total, p.job[0].paper_w, p.job[0].paper_h, draw_page, &p, pics, npics);
    for (int s = 0; s < p.n; s++)
        for (int k = 0; k < p.job[s].sh->nrule; k++)
            rule_done(&p.job[s].seen[k]);
    return ok;
}

int sheet_pdf_save(Sheet *sh, const char *path, void (*chart)(PdfOut *, Chart *, float, float), const PdfPic *pics,
                   int npics)
{
    return pages_save(&sh, 1, path, chart, pics, npics);
}

int book_pdf_save(const char *path, void (*chart)(PdfOut *, Chart *, float, float), const PdfPic *pics, int npics)
{
    Sheet *shown[MAXSHEETS];
    int n = 0;
    for (int i = 0; i < B.n && n < MAXSHEETS; i++)
        if (!B.s[i]->hidden) shown[n++] = B.s[i];
    return pages_save(shown, n, path, chart, pics, npics);
}
