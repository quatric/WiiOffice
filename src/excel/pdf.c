/* File > Export PDF for a sheet: the cells in use, as many columns and rows to a page as fit, landscape when
   they are wider than the page. Charts and pictures are left out. */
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
} Job;

static float col_pt(const Sheet *sh, int c)
{
    return sh->colw[c] * SCALE; /* a hidden one has no width */
}

static float row_pt(const Sheet *sh, int r)
{
    return sh->rowh[r] * SCALE;
}

static void cell_out(PdfOut *o, Sheet *sh, int r, int c, float x, float y, float w, float h)
{
    Cell *cell = sheet_cell(sh, r, c, 0);
    if (!cell) return;
    CStyle st = style_get(cell->style);
    if (st.hasfill) pdfw_box(o, x, y, w, h, st.fill & 0xFFFFFF);
    if (st.border & BD_T) pdfw_box(o, x, y, w, 0.7f, 0);
    if (st.border & BD_B) pdfw_box(o, x, y + h, w, 0.7f, 0);
    if (st.border & BD_L) pdfw_box(o, x, y, 0.7f, h, 0);
    if (st.border & BD_R) pdfw_box(o, x + w, y, 0.7f, h, 0);
    char t[128];
    Val v = cell_value(sh, r, c);
    cell_display(sh, r, c, t, sizeof t);
    if (!t[0]) return;
    int face = (st.flags & S_B ? 1 : 0) + (st.flags & S_I ? 2 : 0);
    float pt = st.size ? st.size * SCALE : TEXT;
    float wide = 0;
    for (const u8 *p = (const u8 *)t; *p; p++)
        if ((*p & 0xC0) != 0x80) wide += gfx_adv_em(FACE(0, st.flags & S_B, st.flags & S_I), *p < 128 ? *p : 'x') * pt;
    int how = st.align == AL_CENTER || st.align == AL_ACROSS                  ? 1
              : st.align == AL_RIGHT || (st.align != AL_LEFT && v.t == V_NUM) ? 2
                                                                              : 0;
    float at = how == 1 ? x + w / 2 : how == 2 ? x + w - 2 : x + 2;
    float base = y + h - (h - pt * 0.72f) / 2;
    PDFW_PUT(o, "q %.2f %.2f %.2f %.2f re W n\n", x, o->high - y - h,
             how == 0 && wide > w - 4 && v.t != V_NUM ? wide + 4 : w, h); /* long words run on to the right */
    pdfw_label(o, t, pt, at, base, how, face, st.color & 0xFFFFFF);
    PDFW_PUT(o, "Q\n");
}

static void draw_page(PdfOut *o, int k, void *ud)
{
    const Job *j = ud;
    Sheet *sh = j->sh;
    int across = k / j->nrows, down = k % j->nrows;
    int c1 = across + 1 < j->ncols ? j->col0[across + 1] - 1 : j->lastc;
    int r1 = down + 1 < j->nrows ? j->row0[down + 1] - 1 : j->lastr;
    float y = EDGE;
    for (int r = j->row0[down]; r <= r1; y += row_pt(sh, r), r++) {
        if (!row_pt(sh, r)) continue;
        float x = EDGE;
        for (int c = j->col0[across]; c <= c1; x += col_pt(sh, c), c++) {
            if (!col_pt(sh, c)) continue;
            cell_out(o, sh, r, c, x, y, col_pt(sh, c), row_pt(sh, r));
        }
    }
    char num[24];
    snprintf(num, sizeof num, "%d / %d", k + 1, j->ncols * j->nrows);
    pdfw_label(o, sh->name, 8, EDGE, j->h - 18, 0, 0, 0x808080);
    pdfw_label(o, num, 8, j->w - EDGE, j->h - 18, 2, 0, 0x808080);
}

int sheet_pdf_save(Sheet *sh, const char *path)
{
    static Job j;
    memset(&j, 0, sizeof j);
    j.sh = sh;
    j.lastc = sh->maxc < 0 ? 0 : sh->maxc;
    j.lastr = sh->maxr < 0 ? 0 : sh->maxr;
    float total = 0;
    for (int c = 0; c <= j.lastc; c++)
        total += col_pt(sh, c);
    int wide = total > 595 - 2 * EDGE;
    j.w = wide ? 842 : 595;
    j.h = wide ? 595 : 842;
    float used = 0;
    j.ncols = j.nrows = 1;
    for (int c = 0; c <= j.lastc; used += col_pt(sh, c), c++)
        if (used && used + col_pt(sh, c) > j.w - 2 * EDGE && j.ncols < ACROSS) j.col0[j.ncols++] = c, used = 0;
    used = 0;
    for (int r = 0; r <= j.lastr; used += row_pt(sh, r), r++)
        if (used && used + row_pt(sh, r) > j.h - 2 * EDGE && j.nrows < 512) j.row0[j.nrows++] = r, used = 0;
    return pdfw_save(path, j.ncols * j.nrows, j.w, j.h, draw_page, &j, NULL, 0);
}
