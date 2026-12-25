/* WiiExcel - an Office-style spreadsheet for the Wii. */
#include <stdio.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <sys/stat.h>
#include <dirent.h>
#include <gccore.h>
#include <wiiuse/wpad.h>
#include <fat.h>
#include <input_wii.h>
#include <wiiosk.h>
#include <wiiupdate.h>
#include "ui.h"
#include "ribscroll.h"
#include "icons.h"
#include "help.h"
#include "symbols.h"
#include "recent.h"
#include <strings.h>
#include "image.h"
#include "autofix.h"
#include "sheet.h"
#include "spell.h"
#include "xlsx.h"
#include "pdf.h"
#include "utf8step.h"

#define APP_NAME    "WiiExcel"
#define APP_VERSION "0.4.0"
#define UPD_OWNER   "quatric"
#ifdef SUITE
#define UPD_REPO "WiiOffice"
#define main     excel_main
#else
#define UPD_REPO "WiiExcel"
#endif
#define DOC_DIR "/WiiExcel"

#define FB_H    20
#define HDR_H   18
#define HDR_W   34
#define TABS_H  20

#define C_GRID  RGB(218, 220, 224)
#define C_HDR   RGB(238, 238, 238)
#define C_GREEN RGB(33, 115, 70)

enum { TAB_FILE, TAB_HOME, TAB_INSERT, TAB_FORMULAS, TAB_DATA, TAB_VIEW, NTABS };
static const char *tab_names[NTABS] = {"File", "Home", "Insert", "Formulas", "Data", "View"};

enum {
    CMD_NONE,
    CMD_BOLD,
    CMD_ITALIC,
    CMD_UL,
    CMD_STRIKE,
    CMD_CLEARMENU,
    CMD_CLEARWHAT,
    CMD_CHARTVALUES,
    CMD_BORDERSET,
    CMD_TEXTSIZE,
    CMD_VALIGN,
    CMD_ASTABLE,
    CMD_FILL,
    CMD_FILLMENU,
    CMD_COLOR,
    CMD_COLORMENU,
    CMD_BORDER,
    CMD_ALIGN,
    CMD_WRAP,
    CMD_INDENT,
    CMD_NUMFMT,
    CMD_OWNFMT,
    CMD_NUMMENU,
    CMD_DEC,
    CMD_CUT,
    CMD_COPY,
    CMD_PASTE,
    CMD_UNDO,
    CMD_REDO,
    CMD_SAVE,
    CMD_PDF,
    CMD_CALC,
    CMD_ITERATE,
    CMD_SPELL,
    CMD_AUTOCORR,
    CMD_SPELLPICK,
    CMD_SPELLSKIP,
    CMD_SAVEAS,
    CMD_NEW,
    CMD_OPEN,
    CMD_UPDATE,
    CMD_ABOUT,
    CMD_EXIT,
    CMD_EXPORTCSV,
    CMD_INSERT,
    CMD_DELETE,
    CMD_SHIFTCELLS,
    CMD_INSMENU,
    CMD_DELMENU,
    CMD_DELBLANK,
    CMD_TRIM,
    CMD_SPILL,
    CMD_TRACE,
    CMD_WATCH,
    CMD_DATATABLE,
    CMD_SUBTOTAL,
    CMD_SUMMARY,
    CMD_AUTOSUM,
    CMD_AUTOMENU,
    CMD_SORT,
    CMD_SORTMENU,
    CMD_CLEAR,
    CMD_FILLDOWN,
    CMD_FILLRIGHT,
    CMD_CHART,
    CMD_SPARKMENU,
    CMD_SPARK,
    CMD_PICMENU,
    CMD_CSVMENU,
    CMD_CSVFILE,
    CMD_PICTURE,
    CMD_CROPMENU,
    CMD_ALTTEXT,
    CMD_CROP,
    CMD_FUNC,
    CMD_FUNCMENU,
    CMD_ZOOM,
    CMD_GRID,
    CMD_ZEROS,
    CMD_FORMULAS,
    CMD_ZOOMSEL,
    CMD_HEAD,
    CMD_RIBBON,
    CMD_EDIT_OSK,
    CMD_SHEETMENU,
    CMD_HIDESHEET,
    CMD_UNHIDESHEETS,
    CMD_RENAME,
    CMD_DELSHEET,
    CMD_ADDSHEET,
    CMD_SELALL,
    CMD_FIND,
    CMD_FINDMENU,
    CMD_FINDCASE,
    CMD_FINDENTIRE,
    CMD_REPLACE,
    CMD_REPLONE,
    CMD_GOTO,
    CMD_NAMEMENU,
    CMD_NAMEGO,
    CMD_NAMEDEF,
    CMD_NAMEMAKE,
    CMD_NAMEDEL,
    CMD_HELP,
    CMD_AUTOFIT,
    CMD_PASTEVAL,
    CMD_PASTESKIP,
    CMD_PAINTER,
    CMD_PASTEMENU,
    CMD_PASTEOP,
    CMD_PASTELINK,
    CMD_PASTEWIDTHS,
    CMD_PASTEFMT,
    CMD_SHEETSTEP,
    CMD_SELCOL,
    CMD_SELROW,
    CMD_RULE,
    CMD_RULEMENU,
    CMD_MERGE,
    CMD_HIDE,
    CMD_HIDEMENU,
    CMD_FILLSEL,
    CMD_FILLBACK, /* up (arg 1) or left (arg 0): from the far edge */
    CMD_COPYUP,
    CMD_COPYVALUP,
    CMD_REGION,
    CMD_TIME,
    CMD_GOALSEEK,
    CMD_FILTERMENU,
    CMD_FILTER,
    CMD_SHEETMOVE,
    CMD_UNHIDE,
    CMD_DUPSHEET,
    CMD_TABMENU,
    CMD_TABCOLOR,
    CMD_STYLEMENU,
    CMD_PRESET,
    CMD_SHRINK,
    CMD_DBLUNDER,
    CMD_NOTE,
    CMD_LINK,
    CMD_LINKGO,
    CMD_NEXTNOTE,
    CMD_LIST,
    CMD_PICK,
    CMD_FREEZE,
    CMD_PANES,
    CMD_AREAMENU,
    CMD_GROUPMENU,
    CMD_PROTMENU,
    CMD_TURNMENU,
    CMD_TURN,
    CMD_PROTECT,
    CMD_GROUP,
    CMD_AREA,
    CMD_SERIES,
    CMD_FLASH,
    CMD_DEDUPE,
    CMD_SPLIT,
    CMD_TRANSPOSE,
    CMD_TODAY,
    CMD_SYMBOLMENU,
    CMD_SYMBOL,
    CMD_FORMAT_MENU
};

/* ------------------------------------------------------------- state */
static int quit_req, cur_tab = TAB_HOME, backstage, bs_page, ribbon_open = 1;
static char path[256];
static int pdf_export(const char *file);
static int whole_book;     /* the next export takes every sheet */
static int ar, ac, sr, sc; /* active cell, selection anchor */
static int top_row, left_col;
#define nwatch  B.nwatch /* the watch window's cells, kept with the workbook so they move with it */
#define watched B.watch
static void watch_toggle(void);
static float zoom = 1.0f;
static int show_formulas;
static int show_trace; /* outline what the current cell reads, and what reads it */
static int editing, edit_enter;
static char ebuf[600];
static int ecur;
static int sel_chart = -1;
/* what the pointer is dragging on the grid */
static int drag;
enum {
    D_NONE,
    D_CELLS,
    D_COLS,
    D_ROWS,
    D_CHART_MOVE,
    D_CHART_SIZE,
    D_COLW,
    D_ROWH,
    D_FILL,
    D_MOVE,
    D_SPLITR,
    D_SPLITC
};
static int move_r, move_c, grab_r, grab_c;     /* where the block would land, and the cell pressed on */
static int fill_r1, fill_c1, fill_r2, fill_c2; /* what the fill handle was dragged from */
static struct {
    int top, left, ar, ac;
} sview[MAXSHEETS];
static int want_visible;

static Sheet *SH(void)
{
    return B.s[B.active];
}
#define show_grid (!SH()->no_grid)
#define show_head (!SH()->no_head)
static int view_top(void)
{
    return TITLE_H + TAB_H + (ribbon_open ? RIB_H : 0);
}
static int fb_y(void)
{
    return view_top();
}
static int grid_y0(void)
{
    return view_top() + FB_H + (show_head ? HDR_H : 0);
}
static int grid_x0(void)
{
    return show_head ? HDR_W : 0;
}
static int grid_w(void)
{
    return gfx_w() - SB_W - grid_x0();
}
static int grid_h(void)
{
    return gfx_h() - STATUS_H - TABS_H - grid_y0();
}

/* the merged block a cell lies in */
static const Merge *merge_at(int r, int c)
{
    Sheet *sh = SH();
    for (int i = 0; i < sh->nmerge; i++) {
        const Merge *m = &sh->merges[i];
        if (r >= m->r1 && r <= m->r2 && c >= m->c1 && c <= m->c2) return m;
    }
    return NULL;
}

static Link *link_at(int r, int c)
{
    Sheet *sh = SH();
    for (int i = 0; i < sh->nlinks; i++)
        if (sh->links[i].r == r && sh->links[i].c == c) return &sh->links[i];
    return NULL;
}

static Note *note_at(int r, int c)
{
    Sheet *sh = SH();
    for (int i = 0; i < sh->nnotes; i++)
        if (sh->notes[i].r == r && sh->notes[i].c == c) return &sh->notes[i];
    return NULL;
}

static int rmin(void)
{
    return ar < sr ? ar : sr;
}
static int rmax(void)
{
    return ar > sr ? ar : sr;
}
static int cmin(void)
{
    return ac < sc ? ac : sc;
}
static int cmax(void)
{
    return ac > sc ? ac : sc;
}

/* ranges picked besides the current one with Ctrl+click: formatting, clearing and the totals cover them too */
#define MAXEXTRA 16
static struct {
    int r1, r2, c1, c2;
} extra[MAXEXTRA];
static int nextra;
static int extra_sig[5]; /* sheet and selection they were picked with: moving elsewhere drops them */

/* said, not stopped: the file keeps its protection for Excel, but nothing here enforces it */
static void warn_locked(int r1, int c1, int r2, int c2)
{
    if (!SH()->protect[0]) return;
    for (int r = r1; r <= r2 && r < MAXR; r++)
        for (int c = c1; c <= c2 && c < MAXC; c++) {
            const Cell *x = sheet_cell(SH(), r, c, 0);
            if (x && (style_get(x->style).flags & S_OPEN)) continue;
            ui_toast(r1 == r2 && c1 == c2 ? "This cell is locked on a protected sheet."
                                          : "Some of these cells are locked on a protected sheet.");
            return;
        }
}

/* range 0 is the selection, the rest the extra ones */
static void range_at(int i, int *r1, int *r2, int *c1, int *c2)
{
    if (!i) {
        *r1 = rmin(), *r2 = rmax(), *c1 = cmin(), *c2 = cmax();
    } else
        *r1 = extra[i - 1].r1, *r2 = extra[i - 1].r2, *c1 = extra[i - 1].c1, *c2 = extra[i - 1].c2;
}

/* the next line of wrapped text: copies it out, moves *from past it and gives its bytes */
static int wrap_line(int face, int px, const char **from, float wide, char *line, int size)
{
    const char *p = *from, *space = NULL;
    int n = 0, at_space = 0;
    float used = 0;
    while (*p && *p != '\n' && n < size - 5) {
        const char *q = p;
        u32 c = gfx_utf8_next(&q);
        float cwid = gfx_adv_em(face, c) * px;
        if (used + cwid > wide && n > 0) {
            if (space) p = space, n = at_space; /* leave the word for the next line */
            break;
        }
        while (p < q)
            line[n++] = *p++;
        used += cwid;
        if (c == ' ') space = p, at_space = n;
    }
    if (*p == '\n') p++;
    *from = p;
    return n;
}

/* a wrapped line with its words pushed apart until it reaches both sides */
static void text_spread(int face, int px, char *line, float x, float y, float wide, u32 col)
{
    int n = (int)strlen(line), gaps = 0;
    while (n && line[n - 1] == ' ')
        line[--n] = 0;
    for (int i = 0; i < n; i++)
        gaps += line[i] == ' ';
    float extra = gaps ? (wide - gfx_text_w(face, px, line)) / gaps : 0;
    if (extra <= 0) {
        gfx_text(face, px, line, x, y, col);
        return;
    }
    float space = gfx_adv_em(face, ' ') * px + extra;
    for (char *word = line, *end; word; word = end) {
        if ((end = strchr(word, ' '))) *end++ = 0;
        gfx_text(face, px, word, x, y, col);
        x += gfx_text_w(face, px, word) + space;
    }
}

/* text broken into lines that fit a cell, each aligned as the cell is */
/* a cell whose text stands at an angle, or with its letters one above another */
static void text_turned(int face, int px, const char *s, const CStyle *st, float x, float y, float w, float h, u32 col)
{
    if (st->turn != 255) {
        float ox, oy;
        float deg =
            turned_place(st->turn, gfx_text_w(face, px, s), px, x, y, w, h, st->align, st->valign == 1, &ox, &oy);
        gfx_text_turned(face, px, s, ox, oy, deg, col);
        return;
    }
    int letters = 0;
    for (const char *p = s; *p; p++)
        letters += (*p & 0xC0) != 0x80;
    float at = st->valign == 1 ? y + px : y + h - (letters - 1) * px - px * 0.3f;
    if (at < y + px) at = y + px; /* too tall for the cell: it is the end that goes */
    while (*s) {
        char one[5];
        int n = 0;
        do
            one[n++] = *s++;
        while (n < 4 && (*s & 0xC0) == 0x80);
        one[n] = 0;
        gfx_text(face, px, one, x + (w - gfx_text_w(face, px, one)) / 2, at, col);
        at += px;
    }
}

/* one wrapped line of a cell with formatting on its words, from being where the line starts in the whole text; draws
 * it from x when draw, and returns its width either way */
static float rich_line(const RichRun *runs, int n, const char *line, int from, CStyle st, int px, float x, float base,
                       u32 col, int draw)
{
    float pen = x;
    int len = (int)strlen(line);
    for (int i = 0; i < n; i++) {
        int a = runs[i].start - from, b = a + runs[i].len;
        if (a < 0) a = 0;
        if (b > len) b = len;
        if (a >= b) continue;
        char part[128];
        snprintf(part, sizeof part, "%.*s", b - a, line + a);
        u8 look = runs[i].own ? runs[i].flags : st.flags;
        int face = FACE(0, look & S_B, look & S_I);
        float pw = gfx_text_w(face, px, part);
        if (draw) {
            u32 ink = runs[i].own && runs[i].color ? (runs[i].color << 8) | 255 : col;
            gfx_text(face, px, part, pen, base, ink);
            if (look & (S_U | S_DBLU)) gfx_rect(pen, base + 1.5f, pw, 1, ink);
            if (look & S_STRIKE) gfx_rect(pen, base - px * 0.3f, pw, 1, ink);
        }
        pen += pw;
    }
    return pen - x;
}

/* the cell's own underline and strikethrough under one of its wrapped lines */
static void line_marks(CStyle st, int px, float x, float base, float wide, u32 col)
{
    if (st.flags & (S_U | S_DBLU)) gfx_rect(x, base + 1.5f, wide, 1, col);
    if (st.flags & S_DBLU) gfx_rect(x, base + 3.5f, wide, 1, col);
    if (st.flags & S_STRIKE) gfx_rect(x, base - px * 0.3f, wide, 1, col);
}

static void text_wrapped(int face, int px, const char *t, float x, float y, float w, float h, int align, u32 col,
                         int rich, CStyle st)
{
    RichRun runs[24];
    const char *whole = t;
    int nr = rich ? xlsx_rich_runs(rich, t, runs, 24) : 0;
    for (float ly = y + px; *t && ly < y + h + px; ly += px + 2) {
        char line[128];
        const char *before = t;
        int n = wrap_line(face, px, &t, w - 6, line, sizeof line);
        line[n] = 0;
        if (align == AL_BOTH && *t && t[-1] != '\n') { /* not the last of a paragraph */
            text_spread(face, px, line, x + 3, ly, w - 6, col);
            line_marks(st, px, x + 3, ly, w - 6, col);
            continue;
        }
        while (n && line[n - 1] == ' ')
            line[--n] = 0;
        const char *found = nr ? strstr(before, line) : NULL;
        int from = found ? (int)(found - whole) : 0;
        float wide = found ? rich_line(runs, nr, line, from, st, px, 0, 0, col, 0) : gfx_text_w(face, px, line);
        float at = x + 3;
        if (align == AL_CENTER || align == AL_ACROSS)
            at = x + (w - wide) / 2;
        else if (align == AL_RIGHT)
            at = x + w - 3 - wide;
        if (found)
            rich_line(runs, nr, line, from, st, px, at, ly, col, 1);
        else {
            gfx_text(face, px, line, at, ly, col);
            line_marks(st, px, at, ly, wide, col);
        }
    }
}

static float cw(int c)
{
    return SH()->colw[c] * zoom;
}
static float rh(int r)
{
    return SH()->rowh[r] * zoom;
}
/* frozen panes: rows and columns above and left of these stay put */
#define FR (SH()->frozen_r)
#define FC (SH()->frozen_c)
/* a split is drawn the same way, its upper and left panes starting further on: LR and LC are where they start,
 * ER and EC the row and column after them */
#define LR (FR ? SH()->lead_r : 0)
#define LC (FC ? SH()->lead_c : 0)
#define ER (FR ? SH()->lead_r + FR : 0)
#define EC (FC ? SH()->lead_c + FC : 0)
static int first_row(void)
{
    return FR ? LR : top_row;
}
static int first_col(void)
{
    return FC ? LC : left_col;
}
static int next_row(int r)
{
    return FR && r + 1 == ER && top_row > ER ? top_row : r + 1;
}
static int next_col(int c)
{
    return FC && c + 1 == EC && left_col > EC ? left_col : c + 1;
}
static int row_shown(int r)
{
    return (r >= LR && r < ER) || r >= top_row;
}
static int col_shown(int c)
{
    return (c >= LC && c < EC) || c >= left_col;
}

static float abs_x(int c)
{
    float x = 0;
    for (int i = 0; i < c && i < MAXC; i++)
        x += SH()->colw[i];
    return x;
}
static float abs_y(int r)
{
    float y = 0;
    for (int i = 0; i < r && i < MAXR; i++)
        y += SH()->rowh[i];
    return y;
}
static float cell_sx(int c)
{
    float x = grid_x0();
    for (int i = first_col(); i < c; i = next_col(i))
        x += cw(i);
    return x;
}
static float cell_sy(int r)
{
    float y = grid_y0();
    for (int i = first_row(); i < r; i = next_row(i))
        y += rh(i);
    return y;
}

/* ------------------------------------------------------------ undo */
#define MAXU 16
static BookSnap *ustack[MAXU], *rstack[MAXU];
static int nu, nr;
static void ckpt(void)
{
    for (int i = 0; i < nr; i++)
        book_snap_free(rstack[i]);
    nr = 0;
    if (nu == MAXU) {
        book_snap_free(ustack[0]);
        memmove(ustack, ustack + 1, (MAXU - 1) * sizeof *ustack);
        nu--;
    }
    ustack[nu++] = book_snap();
}
static void do_undo(void)
{
    if (!nu) return;
    if (nr == MAXU) {
        book_snap_free(rstack[0]);
        memmove(rstack, rstack + 1, (MAXU - 1) * sizeof *rstack);
        nr--;
    }
    rstack[nr++] = book_snap();
    BookSnap *s = ustack[--nu];
    book_snap_restore(s);
    book_snap_free(s);
    sel_chart = -1;
    drag = D_NONE;
    want_visible = 1;
}
static void do_redo(void)
{
    if (!nr) return;
    if (nu == MAXU) {
        book_snap_free(ustack[0]);
        memmove(ustack, ustack + 1, (MAXU - 1) * sizeof *ustack);
        nu--;
    }
    ustack[nu++] = book_snap();
    BookSnap *s = rstack[--nr];
    book_snap_restore(s);
    book_snap_free(s);
    sel_chart = -1;
    drag = D_NONE;
    want_visible = 1;
}

/* ------------------------------------------------------------ files */
static const char *ext_of(const char *p)
{
    return ui_ext(p);
}
static int save_to(const char *p)
{
    mkdir(DOC_DIR, 0777);
    sview[B.active].ar = ar, sview[B.active].ac = ac;
    for (int i = 0; i < B.n; i++)
        B.s[i]->cur_r = sview[i].ar, B.s[i]->cur_c = sview[i].ac;
    int ok = !strcasecmp(ext_of(p), ".csv") ? csv_save(p) : xlsx_save(p);
    if (ok) {
        recent_add(DOC_DIR, p);
        if (strcasecmp(ext_of(p), ".csv") && p != path) snprintf(path, sizeof path, "%s", p);
        ui_toast("Saved.");
    } else
        ui_toast("Could not save (is an SD card inserted?).");
    return ok;
}
static void ensure_visible(void);
static void sheet_zoom(void);

static int load_from(const char *p)
{
    int ok = !strcasecmp(ext_of(p), ".csv") ? csv_load(p) : xlsx_load(p);
    if (ok) {
        recent_add(DOC_DIR, p);
        if (p != path) snprintf(path, sizeof path, "%s", p);
        ar = ac = sr = sc = top_row = left_col = 0;
        sel_chart = -1;
        drag = D_NONE;
        editing = 0;
        memset(sview, 0, sizeof sview);
        for (int i = 0; i < B.n; i++) { /* each sheet where it was left */
            int r = B.s[i]->cur_r, c = B.s[i]->cur_c;
            sview[i].ar = r, sview[i].ac = c;
            sview[i].top = r > 8 ? r - 4 : 0, sview[i].left = c > 6 ? c - 3 : 0;
        }
        ar = sr = sview[B.active].ar, ac = sc = sview[B.active].ac;
        top_row = sview[B.active].top, left_col = sview[B.active].left;
        sheet_zoom();
        ensure_visible();
        for (int i = 0; i < nu; i++)
            book_snap_free(ustack[i]);
        for (int i = 0; i < nr; i++)
            book_snap_free(rstack[i]);
        nu = nr = 0;
        if (book_dropped) ui_toast("This file has more cells or sheets than fit. Saving over it would lose them.");
    } else
        ui_toast("Could not open that file.");
    return ok;
}

static char flist[200][64];
static int fcount;
static int fsel; /* the file the keyboard is on */
static void scan_files(void)
{
    static char a[200][64], b[200][64];
    int na = ui_scan(DOC_DIR, ".xlsx", NULL, a, 200), nb = ui_scan(DOC_DIR, ".csv", NULL, b, 200);
    fcount = 0;
    for (int i = 0; i < na && fcount < 200; i++)
        strcpy(flist[fcount++], a[i]);
    for (int i = 0; i < nb && fcount < 200; i++)
        strcpy(flist[fcount++], b[i]);
    recent_order(DOC_DIR, flist, fcount);
    fsel = 0;
}

enum { A_NONE, A_NEW, A_OPEN, A_EXIT };
static int pending, pending_arg;
/* ------------------------------------------------------------- templates */
static const struct {
    const char *name;
    u32 accent;
} templates[6] = {{"Blank workbook", 0},    {"Monthly budget", 0x217346}, {"Invoice", 0x2F5496},
                  {"Grade book", 0xC55A11}, {"Timesheet", 0x7030A0},      {"Loan payments", 0x1F7A8C}};

static void tpl_style(int r, int c1, int c2, int flags, u32 fill, u32 color, int numfmt)
{
    CStyle s;
    memset(&s, 0, sizeof s);
    s.flags = flags;
    s.hasfill = fill != 0;
    s.fill = fill;
    s.color = color;
    s.numfmt = numfmt;
    s.code = 0;
    u16 id = style_intern(s);
    for (int c = c1; c <= c2; c++)
        sheet_set_style(SH(), r, c, id);
}

/* one row of cells from a '|' separated list */
static void tpl_row(int r, const char *cells)
{
    char t[80];
    for (int c = 0; *cells || c == 0; c++) {
        int n = (int)strcspn(cells, "|");
        snprintf(t, sizeof t, "%.*s", n, cells);
        if (t[0]) sheet_set_input(SH(), r, c, t);
        cells += n;
        if (!*cells) break;
        cells++;
    }
}

/* a week of hours, and what a loan costs */
static void build_small_template(int t, u32 accent)
{
    SH()->colw[0] = 150;
    for (int c = 1; c < 5; c++)
        SH()->colw[c] = 84;
    if (t == 4) {
        static const char *const day[5] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday"};
        tpl_row(0, "Timesheet");
        SH()->colw[3] = 108;
        tpl_row(2, "Day|Start|End|Break (hours)|Hours");
        for (int i = 0; i < 5; i++) {
            char line[96];
            snprintf(line, sizeof line, "%s|=TIME(9,0,0)|=TIME(17,30,0)|0.5|=(C%d-B%d)*24-D%d", day[i], i + 4, i + 4,
                     i + 4);
            tpl_row(3 + i, line);
            tpl_style(3 + i, 1, 2, 0, 0, 0, NF_TIME);
            tpl_style(3 + i, 4, 4, 0, 0, 0, NF_2DEC);
        }
        tpl_row(8, "Week total||||=SUM(E4:E8)");
        tpl_style(8, 0, 4, S_B, 0xEDE3F5, 0, NF_2DEC);
        tpl_style(2, 0, 4, S_B, accent, 0xFFFFFF, NF_GENERAL);
    } else {
        tpl_row(0, "Loan payments");
        tpl_row(2, "Amount borrowed|10000");
        tpl_row(3, "Yearly interest rate|0.06");
        tpl_row(4, "Years|3");
        tpl_row(6, "Monthly payment|=PMT(B4/12,B5*12,-B3)");
        tpl_row(7, "Paid in all|=B7*B5*12");
        tpl_row(8, "Of which interest|=B8-B3");
        tpl_style(2, 1, 1, 0, 0, 0, NF_CURRENCY);
        tpl_style(3, 1, 1, 0, 0, 0, NF_PERCENT2);
        for (int r = 6; r <= 8; r++)
            tpl_style(r, 1, 1, S_B, 0, 0, NF_CURRENCY);
    }
    tpl_style(0, 0, 0, S_B, 0, accent, NF_GENERAL);
    sheet_extent(SH());
    book_touch();
}

static void build_template(int t)
{
    if (t <= 0) return;
    u32 ac_ = templates[t].accent;
    if (t >= 4) {
        build_small_template(t, ac_);
        return;
    }
    SH()->colw[0] = 130;
    for (int c = 1; c < 5; c++)
        SH()->colw[c] = 84;
    if (t == 1) {
        tpl_row(0, "Monthly Budget");
        tpl_row(2, "Category|Planned|Actual|Difference");
        static const char *const rows[] = {"Rent|1200|1200", "Groceries|400|462", "Transport|150|118",
                                           "Utilities|180|175", "Fun|200|260"};
        for (int i = 0; i < 5; i++) {
            char line[80];
            snprintf(line, sizeof line, "%s|=B%d-C%d", rows[i], i + 4, i + 4);
            tpl_row(3 + i, line);
            tpl_style(3 + i, 1, 3, 0, 0, 0, NF_CURRENCY);
        }
        tpl_row(8, "Total|=SUM(B4:B8)|=SUM(C4:C8)|=SUM(D4:D8)");
        tpl_style(8, 0, 3, S_B, 0xE2EFDA, 0, NF_CURRENCY);
    } else if (t == 2) {
        tpl_row(0, "Invoice");
        tpl_row(1, "Date|=TODAY()");
        tpl_style(1, 1, 1, 0, 0, 0, NF_DATE);
        tpl_row(2, "Bill to|Customer name");
        tpl_row(4, "Item|Quantity|Price|Amount");
        static const char *const rows[] = {"Design work|10|45", "Hosting|12|8", "Support|3|60"};
        for (int i = 0; i < 3; i++) {
            char line[80];
            snprintf(line, sizeof line, "%s|=B%d*C%d", rows[i], i + 6, i + 6);
            tpl_row(5 + i, line);
            tpl_style(5 + i, 2, 3, 0, 0, 0, NF_CURRENCY);
        }
        tpl_row(9, "||Subtotal|=SUM(D6:D8)");
        tpl_row(10, "||Tax (8%)|=D10*0.08");
        tpl_row(11, "||Total|=D10+D11");
        for (int r = 9; r <= 10; r++)
            tpl_style(r, 3, 3, 0, 0, 0, NF_CURRENCY);
        tpl_style(11, 2, 3, S_B, 0xD9E1F2, 0, NF_CURRENCY);
    } else {
        tpl_row(0, "Grade Book");
        tpl_row(2, "Student|Test 1|Test 2|Test 3|Average");
        static const char *const rows[] = {"Alex|88|92|79", "Bailey|95|90|97", "Casey|72|81|85", "Drew|64|70|77"};
        for (int i = 0; i < 4; i++) {
            char line[80];
            snprintf(line, sizeof line, "%s|=AVERAGE(B%d:D%d)", rows[i], i + 4, i + 4);
            tpl_row(3 + i, line);
            tpl_style(3 + i, 4, 4, S_B, 0, 0, NF_2DEC);
        }
        tpl_row(7, "Class average|=AVERAGE(B4:B7)|=AVERAGE(C4:C7)|=AVERAGE(D4:D7)|=AVERAGE(E4:E7)");
        tpl_style(7, 0, 4, S_B, 0xFCE4D6, 0, NF_2DEC);
    }
    tpl_style(0, 0, 0, S_B, 0, ac_, NF_GENERAL);
    tpl_style(t == 2 ? 4 : 2, 0, t == 3 ? 4 : 3, S_B, ac_, 0xFFFFFF, NF_GENERAL);
    if (t != 2) { /* a chart beside the table */
        Sheet *sh = SH();
        Chart *ch = &sh->charts[sh->nchart++];
        memset(ch, 0, sizeof *ch);
        ch->sheet = B.active;
        ch->r1 = 2, ch->c1 = 0;
        ch->r2 = t == 1 ? 7 : 6, ch->c2 = t == 1 ? 2 : 3;
        snprintf(ch->title, sizeof ch->title, "%s", t == 1 ? "Planned vs actual" : "Test scores");
        ch->x = 40, ch->y = 200, ch->w = 420, ch->h = 170;
    }
    sheet_extent(SH());
    book_touch();
}

/* ------------------------------------------------------------- find */
static char find_s[64];
static int help_open, help_page, help_frame;

static const HelpRow help_rows[] = {
    {"Ctrl+N / O / S", "New, open, save"},
    {"F12", "Save as"},
    {"Ctrl+P", "Export PDF"},
    {"Ctrl+K", "Link"},
    {"Up / Down, Enter", "Pick a file (Open)"},
    {"Ctrl+Z / Y", "Undo, redo"},
    {"Ctrl+X / C / V", "Cut, copy, paste"},
    {"Ctrl+Shift+V", "Paste values"},
    {"Ctrl+Alt+V", "Paste special"},
    {"Ctrl+Shift+F", "Paste formatting"},
    {"Ctrl+Shift+T", "Paste transposed"},
    {"Ctrl+A", "Select all"},
    {"Ctrl+F / H", "Find, replace all"},
    {"F4 / Shift+F4", "Replace this match, or skip it"},
    {"Ctrl+G / F5", "Go to cell"},
    {"Ctrl+Shift+> <", "Bigger, smaller text"},
    {"Tab, in a formula", "Take the function suggested"},
    {"Ctrl+B / I / U", "Bold, italic, underline"},
    {"Ctrl+5", "Strikethrough"},
    {"Ctrl+Shift+& / _", "Outline border, none"},
    {"Alt+F1", "Chart the selection"},
    {"Ctrl+D / R", "Fill down, right"},
    {"Alt+=", "AutoSum"},
    {"Ctrl+;", "Today's date"},
    {"Ctrl+[ / ]", "Go to inputs, or a formula using it"},
    {"Alt+Enter, typing", "A new line in the cell"},
    {"Ctrl+Shift+;", "The time"},
    {"Ctrl+'", "Copy the cell above"},
    {"Ctrl+Shift+\"", "Copy the value above"},
    {"Ctrl+Shift+8", "Select the block of data"},
    {"Ctrl+Enter", "Fill the selection"},
    {"Ctrl+Shift+Enter", "Array formula over the selection"},
    {"Ctrl+E", "Flash Fill from examples"},
    {"F4 (editing)", "Fix a reference with $"},
    {"Alt+Down", "Filter, or a cell's choices"},
    {"Shift+F3", "Insert a function"},
    {"F7", "Spelling"},
    {"F9", "Recalculate"},
    {"F9 in a formula", "Turn it into its result"},
    {"Ctrl+Backspace", "Show the active cell"},
    {"Ctrl+F3", "Named ranges"},
    {"Ctrl+Shift+F3", "Names from headings"},
    {"Ctrl+Alt+arrows", "Scroll the upper, left pane"},
    {"Ctrl+`", "Show formulas"},
    {"Ctrl+Shift+~", "General format"},
    {"Ctrl+Shift+!", "Thousands format"},
    {"Ctrl+Shift+$", "Currency format"},
    {"Ctrl+Shift+%", "Percent format"},
    {"Ctrl+Shift+#", "Date format"},
    {"Ctrl+Shift+@ / ^", "Time, scientific format"},
    {"Ctrl+Shift+L E R", "Align left, centre, right"},
    {"Ctrl+Space", "Select column"},
    {"Shift+Space", "Select row"},
    {"Ctrl++ / -", "Insert, delete rows"},
    {"  (columns)", "with whole columns selected"},
    {"Ctrl+Shift+W", "Fit column widths"},
    {"Ctrl+PgUp / PgDn", "Previous, next sheet"},
    {"Shift+F11", "New sheet"},
    {"F2", "Edit cell"},
    {"Shift+F2", "Comment"},
    {"Ctrl+M", "Merge or split cells"},
    {"Ctrl+T", "Format as table"},
    {"Alt+Shift+Right / Left", "Group, ungroup"},
    {"Ctrl+9 / 0", "Hide rows, columns"},
    {"Ctrl+Shift+9 / 0", "Unhide them"},
    {"Enter / Tab", "Move down, right"},
    {"Ctrl+arrows", "Jump to the edge"},
    {"Ctrl+.", "Next corner of the selection"},
    {"Alt+PgUp / PgDn", "A screen left, right"},
    {"Ctrl+End", "Last used cell"},
    {"Drag the fill handle", "Copy or continue a series"},
    {"Double-click it", "Fill down beside the data"},
    {"Drag the border", "Move the cells; Ctrl copies"},
    {"Double-click a border", "Fit a column or row"},
    {"Ctrl+click", "Pick another range"},
    {"Ctrl+drag a sheet tab", "Copy the sheet there"},
    {"Arrows on a picture or chart", "Move it"},
    {"Shift+arrows", "Select"},
    {"Home / Ctrl+Home", "Column A, cell A1"},
    {"Delete", "Clear cells"},
    {"Ctrl+Q", "Exit"},
    {"Alt+F H N M A W", "Ribbon tabs"},
    {"Ctrl+F1", "Show or hide the ribbon"},
    {"F1", "This list"},
};
#define NHELP ((int)(sizeof help_rows / sizeof help_rows[0]))

static void select_sheet(int i);

static void go_range(int sheet, int r1, int c1, int r2, int c2)
{
    select_sheet(sheet);
    sr = r1, sc = c1, ar = r2, ac = c2;
    sel_chart = -1;
    want_visible = 1;
}

/* a cell, a range like B2:C9, or a name; 0 when it is none of those */
static int go_to_text(const char *s)
{
    int k = name_find(s);
    if (k >= 0) {
        const Name *n = &B.names[k];
        if (n->sheet < B.n) go_range(n->sheet, n->r1, n->c1, n->r2, n->c2);
        return 1;
    }
    char t[24], *second;
    int n = 0, r1, c1, r2, c2;
    for (; *s && n < 23; s++)
        if (*s != ' ' && *s != '$') t[n++] = *s >= 'a' && *s <= 'z' ? *s - 32 : *s;
    t[n] = 0;
    second = strchr(t, ':');
    if (second) *second++ = 0;
    if (ref_parse(t, &r1, &c1) != 0 || r1 < 0 || c1 < 0 || r1 >= MAXR || c1 >= MAXC) return 0;
    r2 = r1, c2 = c1;
    if (second && (ref_parse(second, &r2, &c2) != 0 || r2 < 0 || c2 < 0 || r2 >= MAXR || c2 >= MAXC)) return 0;
    go_range(B.active, r1, c1, r2, c2);
    return 1;
}

/* goes to the place a link within the workbook names: Sheet2!B5, 'My sheet'!A1, a cell or a name */
static void follow_link(const char *to)
{
    const char *bang = strrchr(to, '!');
    if (bang) {
        char name[64];
        int n = 0, len = (int)(bang - to), quoted = len > 1 && to[0] == '\'';
        for (int i = quoted; i < len - quoted && n < 63; i++) {
            name[n++] = to[i];
            if (quoted && to[i] == '\'' && to[i + 1] == '\'') i++; /* written twice inside quotes */
        }
        name[n] = 0;
        int k = 0;
        while (k < B.n && strcasecmp(B.s[k]->name, name))
            k++;
        if (k >= B.n || B.s[k]->hidden) {
            ui_toast(k >= B.n ? "That sheet is not in this workbook." : "That sheet is hidden.");
            return;
        }
        go_range(k, 0, 0, 0, 0);
        to = bang + 1;
    }
    if (!go_to_text(to)) ui_toast("That link goes nowhere this workbook knows.");
}

static void go_to(const char *s)
{
    if (!go_to_text(s)) ui_toast("That is not a cell, a range or a name.");
}

/* the name box: go somewhere, or give the selection a new name */
static void on_osk_format(const char *s);
static void on_osk_namebox(const char *s)
{
    if (!*s || go_to_text(s)) return;
    if (!name_valid(s)) {
        ui_toast("A name starts with a letter, has no spaces and is not a cell like B12.");
        return;
    }
    ckpt();
    if (!name_set(s, B.active, rmin(), cmin(), rmax(), cmax())) {
        ui_toast("This workbook has all the names it can hold.");
        return;
    }
    book_touch();
    ui_toast("Name added.");
}

/* a heading as a name: its spaces and signs become underscores; 0 if it still cannot be one */
static int heading_name(int r, int c, char *out, int size)
{
    char t[64];
    cell_display(SH(), r, c, t, sizeof t);
    int n = 0;
    for (const char *s = t; *s && n < size - 1 && n < 31; s++) {
        u8 ch = (u8)*s;
        if (isalnum(ch) || ch == '_' || ch == '.' || ch >= 0x80)
            out[n++] = *s;
        else if (n && out[n - 1] != '_')
            out[n++] = '_';
    }
    while (n && out[n - 1] == '_')
        n--;
    out[n] = 0;
    return n && name_valid(out);
}

/* a name for each column from its heading, or for each row from its label when the selection is one row or its
 * top is not headings */
static void names_from_selection(void)
{
    int r1 = rmin(), c1 = cmin(), r2 = rmax(), c2 = cmax(), made = 0;
    char name[40];
    for (; r2 > r1; r2--) { /* a whole column or row selected stops where the cells do */
        char t[8] = "";
        for (int c = c1; c <= c2 && !t[0]; c++)
            cell_display(SH(), r2, c, t, sizeof t);
        if (t[0]) break;
    }
    for (; c2 > c1; c2--) {
        char t[8] = "";
        for (int r = r1; r <= r2 && !t[0]; r++)
            cell_display(SH(), r, c2, t, sizeof t);
        if (t[0]) break;
    }
    int tops = r2 > r1 && heading_name(r1, c2, name, sizeof name); /* the last column's top, past any corner */
    if (!tops && c2 <= c1) {
        ui_toast("Select the headings together with the cells they head.");
        return;
    }
    ckpt();
    if (tops)
        for (int c = c1; c <= c2; c++)
            made += heading_name(r1, c, name, sizeof name) && name_set(name, B.active, r1 + 1, c, r2, c);
    else
        for (int r = r1; r <= r2; r++)
            made += heading_name(r, c1, name, sizeof name) && name_set(name, B.active, r, c1 + 1, r, c2);
    static char said[64];
    snprintf(said, sizeof said, made ? "%d name%s made." : "No heading there can be a name.", made,
             made == 1 ? "" : "s");
    if (made) book_touch();
    ui_toast(said);
}

/* the name that is exactly the selection, or -1 */
static int name_of_selection(void)
{
    for (int i = 0; i < B.nnames; i++) {
        const Name *n = &B.names[i];
        if (n->sheet == B.active && n->r1 == rmin() && n->c1 == cmin() && n->r2 == rmax() && n->c2 == cmax()) return i;
    }
    return -1;
}

/* a column as wide as its longest text */
static void autofit_cols(int from, int to)
{
    Sheet *sh = SH();
    char t[600];
    ckpt();
    for (int c = from; c <= to && c < MAXC; c++) {
        float w = 0;
        for (int r = 0; r <= sh->maxr; r++) {
            if (!sh->cells[r][c]) continue;
            cell_display(sh, r, c, t, sizeof t);
            CStyle st = style_get(sh->cells[r][c]->style);
            int px = st.size ? (14 * st.size + 5) / 11 : 14; /* as cells are drawn */
            float tw = gfx_text_w(FACE(0, st.flags & S_B ? 1 : 0, 0), px, t) + 10 + st.indent * 9;
            if (tw > w) w = tw;
        }
        if (w > 0) sh->colw[c] = w < 30 ? 30 : w > 400 ? 400 : w;
    }
    book_touch();
}
/* after a change of number format, columns too narrow for their numbers grow, as Excel's do; never shrink */
static void widen_for_numbers(int from, int to)
{
    Sheet *sh = SH();
    char t[600];
    for (int c = from; c <= to && c < MAXC; c++) {
        if (cw(c) <= 0) continue; /* hidden stays hidden */
        for (int r = rmin(); r <= rmax() && r <= sh->maxr; r++) {
            if (!sh->cells[r][c] || cell_value(sh, r, c).t != V_NUM) continue;
            CStyle st = style_get(sh->cells[r][c]->style);
            if (st.numfmt == NF_GENERAL || st.flags & S_SHRINK) continue; /* these fit themselves */
            cell_display(sh, r, c, t, sizeof t);
            int px = st.size ? (14 * st.size + 5) / 11 : 14;
            float w = gfx_text_w(FACE(0, st.flags & S_B ? 1 : 0, 0), px, t) + 10 + st.indent * 9;
            if (w > sh->colw[c]) sh->colw[c] = w > 400 ? 400 : w;
        }
    }
}
/* a row just tall enough for its largest text, wrapped cells taking as many lines as they need */
static void autofit_row(int r)
{
    Sheet *sh = SH();
    char t[600];
    float tall = DEF_ROWH;
    ckpt();
    for (int c = 0; c <= sh->maxc; c++) {
        if (!sh->cells[r][c]) continue;
        cell_display(sh, r, c, t, sizeof t);
        if (!t[0]) continue;
        CStyle st = style_get(sh->cells[r][c]->style);
        int px = st.size ? (14 * st.size + 5) / 11 : 14, lines = 1;
        if (st.flags & S_WRAP) {
            char line[128];
            const char *p = t;
            lines = 0;
            while (*p) {
                wrap_line(FACE(0, st.flags & S_B ? 1 : 0, 0), px, &p, sh->colw[c] - 6, line, sizeof line);
                lines++;
            }
        }
        float h = lines * (px + 2) + 4;
        if (h > tall) tall = h;
    }
    sh->rowh[r] = tall > 400 ? 400 : tall;
    book_touch();
}

static void autofit(void)
{
    autofit_cols(cmin(), cmax());
}

static int find_case, find_entire; /* mind capitals; take only a cell that holds nothing else */

/* does `what` sit at p within the text `all`, as the two options ask? */
static int found_at(const char *all, const char *p, const char *what, int n)
{
    if (find_entire && (p != all || (int)strlen(all) != n)) return 0;
    return find_case ? !strncmp(p, what, n) : !strncasecmp(p, what, n);
}

static void find_next(void)
{
    Sheet *sh = SH();
    char t[600];
    int n = (int)strlen(find_s);
    if (!n || sh->maxr < 0) {
        ui_toast("No matches found.");
        return;
    }
    int cols = sh->maxc + 1, cells = (sh->maxr + 1) * cols;
    /* row by row from the cell after the active one, round to it again */
    int from = ar <= sh->maxr ? ar * cols + (ac < cols ? ac : cols - 1) : -1;
    for (int k = 1; k <= cells; k++) {
        int i = (from + k) % cells, r = i / cols, c = i % cols;
        if (!sh->cells[r][c]) continue;
        cell_display(sh, r, c, t, sizeof t);
        for (const char *p = t; *p; p++)
            if (found_at(t, p, find_s, n)) {
                ar = sr = r;
                ac = sc = c;
                sel_chart = -1;
                want_visible = 1;
                return;
            }
    }
    ui_toast("No matches found.");
}

/* the word being offered a correction: the cell it is in, where, and what could go there */
static struct {
    int r, c, start, end;
    char word[SPELL_LEN], with[6][SPELL_LEN];
} spelling;

/* on to the next word of the sheet's text the list doesn't have, from byte `from` of a cell and round to it again */
static void spell_from(int r, int c, int from)
{
    Sheet *sh = SH();
    sheet_extent(sh);
    int rows = sh->maxr + 1, cols = sh->maxc + 1;
    if (rows < 1 || cols < 1) {
        ui_toast("No spelling mistakes found.");
        return;
    }
    if (r >= rows || c >= cols) r = c = from = 0;
    for (int k = 0, at = r * cols + c; k <= rows * cols; k++, at = (at + 1) % (rows * cols)) {
        const Cell *x = sheet_cell(sh, at / cols, at % cols, 0);
        if (!x || x->isf || x->type != V_STR || !x->text ||
            !spell_next(x->text, k ? 0 : from, &spelling.start, &spelling.end, spelling.word))
            continue;
        spelling.r = ar = sr = at / cols;
        spelling.c = ac = sc = at % cols;
        want_visible = 1;
        static char msg[96];
        int n = spell_suggest(spelling.word, spelling.with, 6);
        snprintf(msg, sizeof msg, "Not in the word list: %s%s", spelling.word, n ? "" : " (no suggestions)");
        ui_toast(msg);
        ui_popup_open(gfx_w() - 220, 130);
        for (int q = 0; q < n; q++)
            ui_popup_add(spelling.with[q], CMD_SPELLPICK, q, 0xFFFFFFFF, 0);
        ui_popup_add("Ignore All", CMD_SPELLSKIP, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Add to Dictionary", CMD_SPELLSKIP, 1, 0xFFFFFFFF, 0);
        return;
    }
    ui_toast("No spelling mistakes found.");
}

static void spell_pick(int which)
{
    Cell *x = sheet_cell(SH(), spelling.r, spelling.c, 0);
    if (!x || x->isf || !x->text) return;
    int len = (int)strlen(x->text), add = (int)strlen(spelling.with[which]);
    if (spelling.end > len) return;
    char *d = malloc(len + add + 1);
    if (!d) return;
    ckpt();
    x = sheet_cell(SH(), spelling.r, spelling.c, 0);
    memcpy(d, x->text, spelling.start);
    memcpy(d + spelling.start, spelling.with[which], add);
    strcpy(d + spelling.start + add, x->text + spelling.end);
    free(x->text);
    x->text = d;
    book_touch();
    spell_from(spelling.r, spelling.c, spelling.start + add);
}

static void on_osk_find(const char *s)
{
    snprintf(find_s, sizeof find_s, "%.63s", s);
    find_next();
}

static void on_osk_goto(const char *s)
{
    go_to(s);
}

static char repl_from[64];

/* replace the matches in one cell; 1 if it held any */
static int replace_cell(int r, int c, const char *with, int first)
{
    Sheet *sh = SH();
    int n = (int)strlen(repl_from), len = 0, hit = 0;
    char in[600], out[600];
    if (!n || !sh->cells[r][c]) return 0;
    cell_input_text(sh, r, c, in, sizeof in);
    for (const char *p = in; *p && len < (int)sizeof out - 1;) {
        if (found_at(in, p, repl_from, n)) {
            len += snprintf(out + len, sizeof out - len, "%s", with);
            p += n;
            hit = 1;
        } else
            out[len++] = *p++;
    }
    if (!hit) return 0;
    out[len < (int)sizeof out ? len : (int)sizeof out - 1] = 0;
    if (first) ckpt();
    sheet_set_input(sh, r, c, out);
    return 1;
}

static void on_osk_with(const char *with)
{
    Sheet *sh = SH();
    int count = 0;
    if (!repl_from[0]) return;
    for (int r = 0; r <= sh->maxr; r++)
        for (int c = 0; c <= sh->maxc; c++)
            count += replace_cell(r, c, with, !count);
    if (count) book_touch();
    static char msg[48];
    snprintf(msg, sizeof msg, "Replaced in %d cell%s.", count, count == 1 ? "" : "s");
    ui_toast(msg);
}

static void on_osk_replace(const char *s)
{
    snprintf(repl_from, sizeof repl_from, "%.63s", s);
    if (repl_from[0]) ui_osk("Replace all with", "", 0, 63, on_osk_with);
}

/* one match at a time: repl_from becomes repl_to in the active cell */
static char repl_to[64];
static int repl_ready;

static void replace_one(void)
{
    snprintf(find_s, sizeof find_s, "%s", repl_from);
    if (replace_cell(ar, ac, repl_to, 1)) book_touch();
    find_next();
}

static void on_osk_one_with(const char *with)
{
    char t[600];
    snprintf(repl_to, sizeof repl_to, "%.63s", with);
    snprintf(find_s, sizeof find_s, "%s", repl_from);
    repl_ready = 1;
    int here = 0;
    if (ar <= SH()->maxr && ac <= SH()->maxc && SH()->cells[ar][ac]) {
        cell_display(SH(), ar, ac, t, sizeof t);
        for (const char *p = t; *p && !here; p++)
            here = found_at(t, p, find_s, (int)strlen(find_s));
    }
    if (!here) find_next(); /* otherwise start with the cell already chosen */
    ui_toast("F4 replaces this one; Shift+F4 skips it.");
}

static void on_osk_one(const char *s)
{
    snprintf(repl_from, sizeof repl_from, "%.63s", s);
    if (repl_from[0]) ui_osk("Replace with", repl_to, 0, 63, on_osk_one_with);
}

static void select_sheet(int i)
{
    if (i < 0 || i >= B.n || i == B.active) return;
    sview[B.active].top = top_row;
    sview[B.active].left = left_col;
    sview[B.active].ar = ar;
    sview[B.active].ac = ac;
    B.active = i;
    top_row = sview[i].top;
    left_col = sview[i].left;
    ar = sr = sview[i].ar;
    ac = sc = sview[i].ac;
    sel_chart = -1;
    editing = 0;
}

/* a cell address at s: its length, or 0 */
static int ref_at(const char *s, int *r, int *c)
{
    const char *p = s;
    int col = 0, letters = 0;
    if (*p == '$') p++;
    for (; isalpha((unsigned char)*p); p++, letters++)
        col = col * 26 + toupper((unsigned char)*p) - 'A' + 1;
    if (*p == '$') p++;
    if (letters < 1 || letters > 3 || !isdigit((unsigned char)*p)) return 0;
    long row = 0;
    for (; isdigit((unsigned char)*p) && row <= MAXR; p++)
        row = row * 10 + *p - '0';
    if (isalnum((unsigned char)*p) || *p == '_' || *p == '(' || *p == '!' || row < 1 || row > MAXR || col > MAXC)
        return 0;
    *r = (int)row - 1;
    *c = col - 1;
    return (int)(p - s);
}

/* select the first cell or range the active cell's formula reads, on its sheet */
static void goto_precedent(void)
{
    char f[600];
    cell_input_text(SH(), ar, ac, f, sizeof f);
    const char *sheet = NULL;
    int sheet_len = 0;
    for (const char *p = f[0] == '=' ? f + 1 : ""; *p;) {
        int r, c, r2, c2, n;
        if (*p == '"') { /* text is not a reference */
            for (p++; *p && *p != '"'; p++)
                ;
            if (*p) p++;
            continue;
        }
        if (*p == '\'') { /* a quoted sheet name */
            const char *e = strchr(p + 1, '\'');
            if (!e) break;
            sheet = p + 1, sheet_len = (int)(e - sheet);
            p = e + 1;
            if (*p == '!') p++;
            continue;
        }
        if ((n = ref_at(p, &r, &c))) {
            r2 = r, c2 = c;
            if (p[n] == ':') ref_at(p + n + 1, &r2, &c2);
            for (int i = 0; sheet && i < B.n; i++)
                if ((int)strlen(B.s[i]->name) == sheet_len && !strncasecmp(B.s[i]->name, sheet, sheet_len)) {
                    select_sheet(i);
                    break;
                }
            sr = r2, sc = c2, ar = r, ac = c; /* the active cell at the top left */
            want_visible = 1;
            return;
        }
        if (isalnum((unsigned char)*p) || *p == '_' || *p == '$') { /* a name, a function or a sheet */
            const char *s = p;
            while (isalnum((unsigned char)*p) || *p == '_' || *p == '.' || *p == '$')
                p++;
            if (*p == '!')
                sheet = s, sheet_len = (int)(p - s), p++;
            else
                sheet = NULL;
            continue;
        }
        sheet = NULL;
        p++;
    }
    ui_toast("This cell's formula reads no other cells.");
}

/* does the formula read this cell of the active sheet? own: the formula is on that sheet */
static int formula_reads(const char *f, int row, int col, int own)
{
    int here = own; /* what an address with no sheet name means */
    for (const char *p = f; *p;) {
        int r, c, r2, c2, n;
        if (*p == '"') {
            for (p++; *p && *p != '"'; p++)
                ;
            if (*p) p++;
            continue;
        }
        if ((n = ref_at(p, &r, &c))) {
            r2 = r, c2 = c;
            if (p[n] == ':') {
                int m = ref_at(p + n + 1, &r2, &c2);
                if (m) n += m + 1;
            }
            if (here && row >= (r < r2 ? r : r2) && row <= (r > r2 ? r : r2) && col >= (c < c2 ? c : c2) &&
                col <= (c > c2 ? c : c2))
                return 1;
            p += n;
            here = own;
            continue;
        }
        const char *name = NULL;
        int len = 0;
        if (*p == '\'') {
            const char *e = strchr(p + 1, '\'');
            if (!e) break;
            name = p + 1, len = (int)(e - name), p = e + 1;
        } else if (isalnum((unsigned char)*p) || *p == '_' || *p == '$') {
            name = p;
            while (isalnum((unsigned char)*p) || *p == '_' || *p == '.' || *p == '$')
                p++;
            len = (int)(p - name);
        }
        if (name && *p == '!') {
            here = (int)strlen(SH()->name) == len && !strncasecmp(SH()->name, name, len);
            p++;
            continue;
        }
        here = own;
        if (!name) p++;
    }
    return 0;
}

/* go to a formula that reads the active cell: this sheet first, then the others */
static void goto_dependent(void)
{
    for (int k = 0; k < B.n; k++) {
        int i = (B.active + k) % B.n;
        Sheet *sh = B.s[i];
        for (int r = 0; r <= sh->maxr && r < MAXR; r++)
            for (int c = 0; c <= sh->maxc && c < MAXC; c++) {
                const Cell *x = sh->cells[r][c];
                if (!x || !x->isf || !x->text || (!k && r == ar && c == ac)) continue;
                if (!formula_reads(x->text, ar, ac, !k)) continue;
                select_sheet(i);
                ar = sr = r, ac = sc = c;
                want_visible = 1;
                return;
            }
    }
    ui_toast("No formula reads this cell.");
}

static void autorecover(void)
{
    static int since;
    if (!book_modified) {
        since = 0;
        return;
    }
    if (++since < 120 * 60) return;
    since = 0;
    mkdir(DOC_DIR, 0777);
    int ok = xlsx_save(DOC_DIR "/AutoRecover.xlsx");
    book_modified = 1;
    if (ok) ui_toast("AutoRecover copy saved.");
}

/* numbers carry on down each column of the selection, by the step of the first two */
static void fill_series(void)
{
    Sheet *sh = SH();
    int done = 0;
    for (int c = cmin(); c <= cmax(); c++) {
        Val a = cell_value(sh, rmin(), c), b = rmin() < rmax() ? cell_value(sh, rmin() + 1, c) : a;
        if (a.t != V_NUM) continue;
        double step = b.t == V_NUM && rmin() < rmax() ? b.n - a.n : 1;
        u16 st = sh->cells[rmin()][c] ? sh->cells[rmin()][c]->style : 0;
        if (!done++) ckpt();
        for (int r = rmin() + 1; r <= rmax(); r++) {
            char t[40];
            snprintf(t, sizeof t, "%.15g", a.n + step * (r - rmin()));
            sheet_set_input(sh, r, c, t);
            sheet_set_style(sh, r, c, st);
        }
    }
    if (done)
        book_touch();
    else
        ui_toast("Select a number and the cells below it.");
}

/* rows of the selection that repeat an earlier one are dropped, the rest move up */
static void remove_duplicates(void)
{
    Sheet *sh = SH();
    int r1 = rmin(), r2 = rmax(), c1 = cmin(), c2 = cmax(), kept = r1;
    if (r2 > sh->maxr) r2 = sh->maxr;
    if (r2 <= r1) {
        ui_toast("Select the rows to check first.");
        return;
    }
    ckpt();
    for (int r = r1; r <= r2; r++) {
        int dup = 0;
        for (int k = r1; k < kept && !dup; k++) {
            dup = 1;
            for (int c = c1; c <= c2; c++) {
                char x[600], y[600];
                cell_input_text(sh, r, c, x, sizeof x);
                cell_input_text(sh, k, c, y, sizeof y);
                if (strcasecmp(x, y)) dup = 0;
            }
        }
        if (dup) continue;
        if (kept != r)
            for (int c = c1; c <= c2; c++) {
                char x[600];
                u16 st = sh->cells[r][c] ? sh->cells[r][c]->style : 0;
                cell_input_text(sh, r, c, x, sizeof x);
                sheet_clear_cell(sh, kept, c);
                if (x[0]) sheet_set_input(sh, kept, c, x);
                if (st) sheet_set_style(sh, kept, c, st);
            }
        kept++;
    }
    static char msg[48];
    snprintf(msg, sizeof msg, "Removed %d duplicate row%s.", r2 - kept + 1, r2 - kept + 1 == 1 ? "" : "s");
    for (int r = kept; r <= r2; r++)
        for (int c = c1; c <= c2; c++)
            sheet_clear_cell(sh, r, c);
    book_touch();
    ui_toast(msg);
}

/* AutoComplete: the rest of a text already in this column */
static int ac_off;
static const char *ac_rest(void)
{
    static char found[128];
    int n = (int)strlen(ebuf);
    Sheet *sh = SH();
    if (ac_off || !editing || n < 1 || ecur != n || ebuf[0] == '=' || (ebuf[0] >= '0' && ebuf[0] <= '9')) return NULL;
    for (int d = 1; d <= sh->maxr + 1 + ar; d++) /* nearest first */
        for (int side = 0; side < 2; side++) {
            int r = side ? ar + d : ar - d;
            if (r < 0 || r >= MAXR || r > sh->maxr || !sh->cells[r][ac]) continue;
            Cell *q = sh->cells[r][ac];
            if (q->isf || q->type != V_STR || !q->text) continue;
            if ((int)strlen(q->text) > n && !strncasecmp(q->text, ebuf, n)) {
                snprintf(found, sizeof found, "%s", q->text);
                return found + n;
            }
        }
    return NULL;
}

/* every function, the everyday ones first: the first that starts with what was typed is offered */
static const char *const fn_names[] = {"BINOM.INV",
                                       "CELL",
                                       "COUPDAYBS",
                                       "COUPDAYS",
                                       "COUPDAYSNC",
                                       "COUPNCD",
                                       "COUPNUM",
                                       "COUPPCD",
                                       "DAVERAGE",
                                       "DCOUNT",
                                       "DCOUNTA",
                                       "DGET",
                                       "DMAX",
                                       "DMIN",
                                       "DPRODUCT",
                                       "DSUM",
                                       "DURATION",
                                       "MDURATION",
                                       "PERCENTILE.EXC",
                                       "PRICE",
                                       "QUARTILE.EXC",
                                       "RANDARRAY",
                                       "SHEET",
                                       "SKEW.P",
                                       "SUM",
                                       "AVERAGE",
                                       "COUNT",
                                       "IF",
                                       "MAX",
                                       "MIN",
                                       "ROUND",
                                       "SUMIF",
                                       "COUNTIF",
                                       "VLOOKUP",
                                       "CONCAT",
                                       "TODAY",
                                       "IFERROR",
                                       "AND",
                                       "OR",
                                       "LEN",
                                       "LEFT",
                                       "RIGHT",
                                       "MID",
                                       "INDEX",
                                       "MATCH",
                                       "XLOOKUP",
                                       "GROUPBY",
                                       "DATE",
                                       "MEDIAN",
                                       "ABS",
                                       "ACOS",
                                       "ADDRESS",
                                       "ARABIC",
                                       "ASIN",
                                       "ATAN",
                                       "ATAN2",
                                       "AVEDEV",
                                       "AVERAGEA",
                                       "AVERAGEIF",
                                       "AVERAGEIFS",
                                       "BASE",
                                       "BIN2DEC",
                                       "CEILING",
                                       "CHAR",
                                       "CHOOSE",
                                       "CLEAN",
                                       "CODE",
                                       "COLUMN",
                                       "COLUMNS",
                                       "NORM.DIST",
                                       "NORM.S.DIST",
                                       "NORM.INV",
                                       "NORM.S.INV",
                                       "STANDARDIZE",
                                       "BINOM.DIST",
                                       "POISSON.DIST",
                                       "ERF",
                                       "ERFC",
                                       "GAMMA",
                                       "GAMMALN",
                                       "FISHER",
                                       "FISHERINV",
                                       "FACTDOUBLE",
                                       "DELTA",
                                       "GESTEP",
                                       "BITAND",
                                       "BITOR",
                                       "BITXOR",
                                       "BITLSHIFT",
                                       "BITRSHIFT",
                                       "SYD",
                                       "MINA",
                                       "ISNONTEXT",
                                       "DEC2OCT",
                                       "OCT2DEC",
                                       "SUMX2MY2",
                                       "SUMX2PY2",
                                       "SUMXMY2",
                                       "YEARFRAC",
                                       "XNPV",
                                       "XIRR",
                                       "MIRR",
                                       "NETWORKDAYS.INTL",
                                       "WORKDAY.INTL",
                                       "AGGREGATE",
                                       "COMBIN",
                                       "CONCATENATE",
                                       "CORREL",
                                       "COS",
                                       "COSH",
                                       "COUNTA",
                                       "COUNTBLANK",
                                       "COUNTIFS",
                                       "COVAR",
                                       "DATEDIF",
                                       "DATEVALUE",
                                       "DAY",
                                       "DAYS",
                                       "DAYS360",
                                       "DDB",
                                       "DEC2BIN",
                                       "DEC2HEX",
                                       "DECIMAL",
                                       "DEGREES",
                                       "DEVSQ",
                                       "DOLLAR",
                                       "EDATE",
                                       "EFFECT",
                                       "EOMONTH",
                                       "ERROR.TYPE",
                                       "EVEN",
                                       "EXACT",
                                       "EXP",
                                       "FACT",
                                       "FALSE",
                                       "FIND",
                                       "FIXED",
                                       "FLOOR",
                                       "FORECAST",
                                       "FORECAST.LINEAR",
                                       "FORMULATEXT",
                                       "FV",
                                       "GCD",
                                       "GEOMEAN",
                                       "HARMEAN",
                                       "HEX2DEC",
                                       "HLOOKUP",
                                       "HOUR",
                                       "IFNA",
                                       "IFS",
                                       "INT",
                                       "INTERCEPT",
                                       "IPMT",
                                       "IRR",
                                       "ISBLANK",
                                       "ISERROR",
                                       "ISEVEN",
                                       "ISFORMULA",
                                       "ISLOGICAL",
                                       "ISNA",
                                       "ISNUMBER",
                                       "ISODD",
                                       "ISOWEEKNUM",
                                       "ISTEXT",
                                       "KURT",
                                       "LARGE",
                                       "LCM",
                                       "LN",
                                       "LOG",
                                       "LOG10",
                                       "LOWER",
                                       "MAXA",
                                       "MAXIFS",
                                       "MINIFS",
                                       "MINUTE",
                                       "MOD",
                                       "MODE",
                                       "MONTH",
                                       "MROUND",
                                       "MULTINOMIAL",
                                       "NA",
                                       "NETWORKDAYS",
                                       "NOMINAL",
                                       "NOT",
                                       "NOW",
                                       "NPER",
                                       "NPV",
                                       "ODD",
                                       "PERCENTILE",
                                       "PERCENTOF",
                                       "PERCENTRANK",
                                       "PERCENTRANK.EXC",
                                       "PRICEMAT",
                                       "TREND",
                                       "GROWTH",
                                       "MDETERM",
                                       "SHEETS",
                                       "YIELDMAT",
                                       "BINOM.DIST.RANGE",
                                       "PERMUT",
                                       "PI",
                                       "PIVOTBY",
                                       "PMT",
                                       "POWER",
                                       "PPMT",
                                       "PRODUCT",
                                       "PROPER",
                                       "PV",
                                       "QUARTILE",
                                       "QUOTIENT",
                                       "RADIANS",
                                       "RAND",
                                       "RANDBETWEEN",
                                       "RANK",
                                       "RATE",
                                       "REGEXEXTRACT",
                                       "REGEXREPLACE",
                                       "REGEXTEST",
                                       "REPLACE",
                                       "REPT",
                                       "ROMAN",
                                       "ROUNDDOWN",
                                       "ROUNDUP",
                                       "ROW",
                                       "ROWS",
                                       "RSQ",
                                       "SEARCH",
                                       "SECOND",
                                       "SERIESSUM",
                                       "SIGN",
                                       "SIN",
                                       "SINH",
                                       "SKEW",
                                       "SLN",
                                       "SLOPE",
                                       "SMALL",
                                       "SQRT",
                                       "SQRTPI",
                                       "STDEV",
                                       "STDEVP",
                                       "STEYX",
                                       "SUBSTITUTE",
                                       "SUBTOTAL",
                                       "SUMIFS",
                                       "SUMPRODUCT",
                                       "SUMSQ",
                                       "SWITCH",
                                       "TAN",
                                       "TANH",
                                       "TEXT",
                                       "TEXTAFTER",
                                       "TEXTBEFORE",
                                       "TEXTJOIN",
                                       "TIME",
                                       "TIMEVALUE",
                                       "TRIM",
                                       "TRIMMEAN",
                                       "TRUE",
                                       "TRUNC",
                                       "TYPE",
                                       "UNICHAR",
                                       "UNICODE",
                                       "UPPER",
                                       "VALUE",
                                       "VAR",
                                       "VARP",
                                       "WEEKDAY",
                                       "WEEKNUM",
                                       "WORKDAY",
                                       "XOR",
                                       "YEAR",
                                       "ACCRINT",
                                       "ACCRINTM",
                                       "ACOSH",
                                       "ASINH",
                                       "ATANH",
                                       "BETA.DIST",
                                       "BETA.INV",
                                       "BIN2HEX",
                                       "BIN2OCT",
                                       "CHIDIST",
                                       "CHIINV",
                                       "CHISQ.DIST",
                                       "CHISQ.DIST.RT",
                                       "CHISQ.INV",
                                       "CHISQ.INV.RT",
                                       "CHISQ.TEST",
                                       "COMBINA",
                                       "CONFIDENCE",
                                       "CONFIDENCE.NORM",
                                       "CONVERT",
                                       "COT",
                                       "COTH",
                                       "ACOT",
                                       "ACOTH",
                                       "SECH",
                                       "CSCH",
                                       "CSC",
                                       "CUMIPMT",
                                       "CUMPRINC",
                                       "DB",
                                       "DISC",
                                       "DOLLARDE",
                                       "DOLLARFR",
                                       "ENCODEURL",
                                       "EXPON.DIST",
                                       "F.DIST",
                                       "F.DIST.RT",
                                       "F.INV",
                                       "F.INV.RT",
                                       "F.TEST",
                                       "FDIST",
                                       "FINV",
                                       "FVSCHEDULE",
                                       "GAMMA.DIST",
                                       "GAMMA.INV",
                                       "GAUSS",
                                       "HEX2BIN",
                                       "HEX2OCT",
                                       "HYPERLINK",
                                       "HYPGEOM.DIST",
                                       "INDIRECT",
                                       "INTRATE",
                                       "ISPMT",
                                       "LOGNORM.DIST",
                                       "LOGNORM.INV",
                                       "LOOKUP",
                                       "NEGBINOM.DIST",
                                       "NUMBERVALUE",
                                       "OCT2BIN",
                                       "OCT2HEX",
                                       "OFFSET",
                                       "PDURATION",
                                       "PEARSON",
                                       "PERMUTATIONA",
                                       "PHI",
                                       "POISSON",
                                       "PRICEDISC",
                                       "PROB",
                                       "RANK.AVG",
                                       "RANK.EQ",
                                       "RECEIVED",
                                       "RRI",
                                       "SEC",
                                       "STDEVA",
                                       "STDEVPA",
                                       "T.DIST",
                                       "T.DIST.2T",
                                       "T.DIST.RT",
                                       "T.INV",
                                       "T.INV.2T",
                                       "T.TEST",
                                       "TBILLEQ",
                                       "TBILLPRICE",
                                       "TBILLYIELD",
                                       "TDIST",
                                       "TINV",
                                       "VARA",
                                       "VARPA",
                                       "WEIBULL",
                                       "WEIBULL.DIST",
                                       "XMATCH",
                                       "YIELD",
                                       "YIELDDISC",
                                       "Z.TEST"};

/* the rest of a function's name, and its bracket, as one is typed into a formula */
static const char *fn_rest(void)
{
    static char found[40];
    int n = (int)strlen(ebuf), quotes = 0;
    if (ac_off || !editing || ecur != n || ebuf[0] != '=') return NULL;
    for (int i = 0; i < n; i++)
        quotes += ebuf[i] == '"';
    int from = n;
    while (from > 1 && (isalnum((unsigned char)ebuf[from - 1]) || ebuf[from - 1] == '.'))
        from--;
    int len = n - from;
    if (quotes & 1 || len < 2 || !isalpha((unsigned char)ebuf[from]) || !strchr("=(,+-*/^&<> ", ebuf[from - 1]))
        return NULL;
    for (int i = 0; i < (int)(sizeof fn_names / sizeof fn_names[0]); i++)
        if (!strncasecmp(fn_names[i], ebuf + from, len)) {
            snprintf(found, sizeof found, "%s(", fn_names[i] + len);
            return found;
        }
    return NULL;
}

static void merge_cells(void);
/* drop-down lists: making one, and picking from it */
static void refused(const PickList *l)
{
    static char msg[96];
    double lo, hi;
    if (list_msg_error(l->msg)[0]) /* the file's own words */
        snprintf(msg, sizeof msg, "%.90s", list_msg_error(l->msg));
    else if (list_limits(l, &lo, &hi))
        snprintf(msg, sizeof msg, "This cell takes a %s from %g to %g.",
                 lo == floor(lo) && hi == floor(hi) ? "whole number" : "number", lo, hi);
    else
        snprintf(msg, sizeof msg, "That is not one of this cell's choices.");
    ui_toast(msg);
}

/* whether the current cell drops down a list of choices */
static int has_choices(Sheet *sh)
{
    const PickList *l = list_at(sh, ar, ac);
    double lo, hi;
    return l && !list_limits(l, &lo, &hi);
}

static void on_osk_list(const char *t)
{
    Sheet *sh = SH();
    ckpt();
    int k = 0; /* lists touching the selection give way */
    for (int i = 0; i < sh->nlists; i++) {
        const PickList *l = &sh->lists[i];
        if (l->r1 > rmax() || l->r2 < rmin() || l->c1 > cmax() || l->c2 < cmin()) sh->lists[k++] = *l;
    }
    sh->nlists = k;
    if (t[0]) {
        if (k >= MAXLISTS) {
            ui_toast("This sheet has all the lists it can hold.");
            return;
        }
        PickList *l = &sh->lists[sh->nlists++];
        *l = (PickList){rmin(), cmin(), rmax(), cmax(), ""};
        snprintf(l->items, sizeof l->items, "%s", t);
    }
    book_touch();
}

static char pick_items[15][40];

static void pick_menu(float x, float y)
{
    const PickList *l = list_at(SH(), ar, ac);
    if (!l) return;
    int n = list_choices(SH(), l, pick_items, 15);
    ui_popup_open(x, y);
    for (int i = 0; i < n; i++)
        ui_popup_add(pick_items[i], CMD_PICK, i, 0xFFFFFFFF, 0);
}

static void on_osk_alt(const char *t)
{
    Sheet *sh = SH();
    if (sel_chart < 0 || sel_chart >= sh->nchart) return;
    ckpt();
    snprintf(sh->charts[sel_chart].alt, sizeof sh->charts[0].alt, "%s", t);
    book_touch();
}

static void on_osk_chart_title(const char *t)
{
    Sheet *sh = SH();
    if (sel_chart < 0 || sel_chart >= sh->nchart) return;
    ckpt();
    snprintf(sh->charts[sel_chart].title, sizeof sh->charts[0].title, "%s", t);
    book_touch();
}

/* the address typed for the current cell; nothing takes its link away, and an empty cell shows the address */
static void on_osk_link(const char *t)
{
    Sheet *sh = SH();
    Link *q = link_at(ar, ac);
    if (!strcmp(t, "https://")) t = "";
    if (!t[0] && !q) return;
    if (t[0] && !q && sh->nlinks >= MAXLINKS) {
        ui_toast("This sheet has all the links it can hold.");
        return;
    }
    ckpt();
    q = link_at(ar, ac);
    if (!t[0])
        *q = sh->links[--sh->nlinks];
    else {
        if (!q) q = &sh->links[sh->nlinks++];
        q->r = ar, q->c = ac;
        snprintf(q->url, sizeof q->url, "%s", t);
        const Cell *x = sheet_cell(sh, ar, ac, 0);
        if (!x || (!x->isf && x->type == V_EMPTY)) sheet_set_input(sh, ar, ac, q->url);
    }
    book_touch();
}

static void on_osk_note(const char *t)
{
    Sheet *sh = SH();
    Note *q = note_at(ar, ac);
    ckpt();
    q = note_at(ar, ac);
    if (!t[0]) {
        if (q) *q = sh->notes[--sh->nnotes];
    } else {
        if (!q) {
            if (sh->nnotes >= MAXNOTES) {
                ui_toast("This sheet has all the comments it can hold.");
                return;
            }
            q = &sh->notes[sh->nnotes++];
            q->r = ar;
            q->c = ac;
        }
        snprintf(q->text, sizeof q->text, "%s", t);
    }
    book_touch();
}

/* rows or columns of the selection out of sight; their size comes back at the usual one */
static void hide_rc(int is_row, int hide)
{
    Sheet *sh = SH();
    ckpt();
    int lo = is_row ? rmin() : cmin(), hi = is_row ? rmax() : cmax(), n = is_row ? MAXR : MAXC;
    if (hide && hi - lo + 1 >= n) return;
    if (!hide) { /* also the ones just outside, which cannot be selected */
        while (lo > 0 && (is_row ? sh->rowh[lo - 1] : sh->colw[lo - 1]) <= 0)
            lo--;
        while (hi < n - 1 && (is_row ? sh->rowh[hi + 1] : sh->colw[hi + 1]) <= 0)
            hi++;
    }
    for (int i = lo; i <= hi; i++) {
        float *v = is_row ? &sh->rowh[i] : &sh->colw[i];
        if (hide)
            *v = 0;
        else if (*v <= 0)
            *v = is_row ? sh->defh : sh->hidw[i] ? sh->hidw[i] : sh->defw;
    }
    if (hide) { /* step off what has gone */
        int at = hi + 1 < n ? hi + 1 : lo - 1;
        if (is_row)
            ar = sr = at;
        else
            ac = sc = at;
    }
    book_touch();
}

static int by_key(const void *x, const void *y)
{
    const char *a = x, *b = y;
    char *ea, *eb;
    double na = strtod(a, &ea), nb = strtod(b, &eb);
    if (!*ea && !*eb) return (na > nb) - (na < nb);
    return strcasecmp(a, b);
}

/* Data > Summary: a new sheet with the sum, count and average of the last column for each thing named in the first,
   as formulas, so it keeps up with the table. r1 holds the headings. */
static void summarize(void)
{
    Sheet *from = SH();
    int one = rmin() == rmax() && cmin() == cmax();
    int r1 = one ? 0 : rmin(), r2 = one ? from->maxr : rmax(), c1 = one ? 0 : cmin(), c2 = one ? from->maxc : cmax();
    if (r2 > from->maxr) r2 = from->maxr;
    if (r2 <= r1 || c2 <= c1 || strchr(from->name, '\'')) {
        ui_toast("Select headings, a column of names and, last, a column of numbers.");
        return;
    }
    if (B.n >= MAXSHEETS) {
        ui_toast("The workbook is full.");
        return;
    }
    static char keys[500][64];
    int n = 0;
    for (int r = r1 + 1; r <= r2 && n < 500; r++) {
        char t[64];
        Val v = cell_value(from, r, c1);
        if (v.t == V_NUM)
            snprintf(t, sizeof t, "%.15g", v.n);
        else
            cell_display(from, r, c1, t, sizeof t);
        int k = 0;
        while (k < n && strcasecmp(keys[k], t))
            k++;
        if (t[0] && t[0] != '=' && k == n) snprintf(keys[n++], sizeof keys[0], "%s", t);
    }
    if (!n) {
        ui_toast("There are no names to group by.");
        return;
    }
    qsort(keys, n, sizeof keys[0], by_key);
    ckpt();
    char name[32], h[2][48], f[160], whose[48], cols[2][64];
    snprintf(name, sizeof name, "Summary");
    for (int k = 2, i = 0; i < B.n; i++)
        if (!strcasecmp(B.s[i]->name, name)) snprintf(name, sizeof name, "Summary %d", k++), i = -1;
    cell_display(from, r1, c1, h[0], sizeof h[0]);
    cell_display(from, r1, c2, h[1], sizeof h[1]);
    snprintf(whose, sizeof whose, "'%s'!", from->name);
    for (int k = 0; k < 2; k++) {
        char a1[12];
        col_name(k ? c2 : c1, a1);
        snprintf(cols[k], sizeof cols[k], "%s%s%d:%s%d", whose, a1, r1 + 2, a1, r2 + 1);
    }
    Sheet *to = book_add_sheet(name);
    if (!to) return;
    sheet_set_input(to, 0, 0, h[0][0] ? h[0] : "Name");
    snprintf(f, sizeof f, "Sum of %s", h[1]);
    sheet_set_input(to, 0, 1, f);
    sheet_set_input(to, 0, 2, "Count");
    sheet_set_input(to, 0, 3, "Average");
    for (int k = 0; k < n; k++) {
        int row = k + 2;
        sheet_set_input(to, k + 1, 0, keys[k]);
        snprintf(f, sizeof f, "=SUMIF(%s,A%d,%s)", cols[0], row, cols[1]);
        sheet_set_input(to, k + 1, 1, f);
        snprintf(f, sizeof f, "=COUNTIF(%s,A%d)", cols[0], row);
        sheet_set_input(to, k + 1, 2, f);
        snprintf(f, sizeof f, "=IFERROR(AVERAGEIF(%s,A%d,%s),0)", cols[0], row, cols[1]);
        sheet_set_input(to, k + 1, 3, f);
    }
    sheet_set_input(to, n + 1, 0, "Grand Total");
    snprintf(f, sizeof f, "=SUM(B2:B%d)", n + 1);
    sheet_set_input(to, n + 1, 1, f);
    snprintf(f, sizeof f, "=SUM(C2:C%d)", n + 1);
    sheet_set_input(to, n + 1, 2, f);
    snprintf(f, sizeof f, "=IFERROR(AVERAGE(%s),0)", cols[1]);
    sheet_set_input(to, n + 1, 3, f);
    for (int k = 0; k < 8; k++) { /* the headings and the totals in bold */
        Cell *x = sheet_cell(to, k < 4 ? 0 : n + 1, k % 4, 0);
        if (!x) continue;
        CStyle st = style_get(x->style);
        st.flags |= S_B;
        x->style = style_intern(st);
    }
    to->colw[0] = to->colw[1] = 130;
    sview[B.active].top = top_row;
    sview[B.active].left = left_col;
    sview[B.active].ar = ar;
    sview[B.active].ac = ac;
    B.active = B.n - 1;
    ar = ac = sr = sc = top_row = left_col = 0;
    sel_chart = -1;
    editing = 0;
    book_touch();
    ui_toast("Summary made on a new sheet.");
}

static void duplicate_sheet(void)
{
    Sheet *from = SH();
    if (B.n >= MAXSHEETS) {
        ui_toast("The workbook is full.");
        return;
    }
    ckpt();
    char name[64];
    snprintf(name, sizeof name, "%.24s (2)", from->name);
    Sheet *to = book_add_sheet(name);
    if (!to) return;
    for (int r = 0; r < MAXR; r++)
        for (int c = 0; c < MAXC; c++) {
            const Cell *s = from->cells[r][c];
            if (!s) continue;
            Cell *d = sheet_cell(to, r, c, 1);
            if (!d) continue;
            *d = *s;
            d->text = s->text ? strdup(s->text) : NULL;
            d->vs = NULL;
            d->gen = 0;
            d->busy = 0;
        }
    memcpy(to->colw, from->colw, sizeof to->colw);
    memcpy(to->hidw, from->hidw, sizeof to->hidw);
    to->defw = from->defw, to->defh = from->defh;
    memcpy(to->hf, from->hf, sizeof to->hf);
    to->rtl = from->rtl, to->sum_first = from->sum_first;
    memcpy(to->rowh, from->rowh, sizeof to->rowh);
    memcpy(to->rules, from->rules, sizeof to->rules);
    memcpy(to->merges, from->merges, sizeof to->merges);
    memcpy(to->notes, from->notes, sizeof to->notes);
    to->nrule = from->nrule;
    to->nmerge = from->nmerge;
    memcpy(to->parea, from->parea, sizeof to->parea);
    to->nparea = from->nparea;
    to->trow = from->trow, to->ntrows = from->ntrows;
    to->tcol = from->tcol, to->ntcols = from->ntcols;
    to->turned = from->turned, to->fit = from->fit, to->grid_print = from->grid_print;
    to->pscale = from->pscale;
    to->zoompct = from->zoompct;
    to->note_print = from->note_print;
    to->head_print = from->head_print;
    to->centred = from->centred;
    memcpy(to->marg, from->marg, sizeof to->marg);
    memcpy(to->head, from->head, sizeof to->head);
    memcpy(to->rbreak, from->rbreak, sizeof to->rbreak);
    memcpy(to->cbreak, from->cbreak, sizeof to->cbreak);
    memcpy(to->rlevel, from->rlevel, sizeof to->rlevel);
    memcpy(to->clevel, from->clevel, sizeof to->clevel);
    to->paper = from->paper;
    memcpy(to->psextra, from->psextra, sizeof to->psextra), to->vcentred = from->vcentred;
    to->afilter[0] = from->afilter[0], to->nafilter = from->nafilter;
    memcpy(to->protect, from->protect, sizeof to->protect);
    to->no_grid = from->no_grid, to->no_head = from->no_head, to->no_zero = from->no_zero;
    to->frozen_r = from->frozen_r, to->frozen_c = from->frozen_c;
    to->split = from->split, to->lead_r = from->lead_r, to->lead_c = from->lead_c;
    memcpy(to->fcrit, from->fcrit, sizeof to->fcrit);
    memcpy(to->foot, from->foot, sizeof to->foot);
    to->nnotes = from->nnotes;
    memcpy(to->links, from->links, sizeof to->links);
    to->nlinks = from->nlinks;
    memcpy(to->sparks, from->sparks, sizeof to->sparks);
    to->nsparks = from->nsparks;
    memcpy(to->lists, from->lists, sizeof to->lists);
    to->nlists = from->nlists;
    to->maxr = from->maxr;
    to->maxc = from->maxc;
    to->tab = from->tab;
    memcpy(to->charts, from->charts, sizeof to->charts);
    to->nchart = from->nchart;
    for (int i = 0; i < to->nchart; i++) /* a chart of its own cells reads the copy's */
        if (to->charts[i].sheet >= 0 && to->charts[i].sheet < B.n && B.s[to->charts[i].sheet] == from)
            to->charts[i].sheet = B.n - 1;
    select_sheet(B.n - 1);
    book_touch();
}

/* ready-made looks: text and background colour, weight */
static const struct {
    const char *name;
    u32 text, fill;
    u8 flags;
} presets[] = {{"Normal", 0, 0, 0},
               {"Good", 0x006100, 0xC6EFCE, 0},
               {"Bad", 0x9C0006, 0xFFC7CE, 0},
               {"Neutral", 0x9C5700, 0xFFEB9C, 0},
               {"Heading", 0x1F3763, 0xD9E1F2, S_B},
               {"Title bar", 0xFFFFFF, 0x217346, S_B},
               {"Note", 0x000000, 0xFFFFCC, 0},
               {"Total", 0x000000, 0xEDEDED, S_B}};
#define NPRESETS ((int)(sizeof presets / sizeof presets[0]))

static void st_preset(CStyle *s, int i)
{
    s->color = presets[i].text;
    s->fill = presets[i].fill;
    s->hasfill = presets[i].fill != 0;
    s->flags = (s->flags & ~S_B) | presets[i].flags;
}

static void do_cmd(int cmd, int arg);

/* Text to Columns: the selected cells of one column are cut at their commas (or tabs, semicolons, spaces) */
static void split_columns(void)
{
    Sheet *sh = SH();
    int c = cmin(), r2 = rmax() > sh->maxr ? sh->maxr : rmax();
    char t[600], sep = 0;
    const char *seps = "\t;, ";
    for (const char *s = seps; *s && !sep; s++)
        for (int r = rmin(); r <= r2; r++) {
            cell_input_text(sh, r, c, t, sizeof t);
            if (t[0] != '=' && strchr(t, *s)) sep = *s;
        }
    if (!sep) {
        ui_toast("Nothing to split: no commas, semicolons, tabs or spaces.");
        return;
    }
    for (int pass = 0; pass < 2; pass++) { /* first look that nothing would be written over */
        if (pass) ckpt();
        for (int r = rmin(); r <= r2; r++) {
            cell_input_text(sh, r, c, t, sizeof t);
            if (t[0] == '=' || !strchr(t, sep)) continue;
            char *part = t;
            for (int k = 0; part; k++) {
                char *next = strchr(part, sep);
                if (next) *next++ = 0;
                while (*part == ' ')
                    part++;
                if (!pass && (c + k >= MAXC || (k && sh->cells[r][c + k]))) {
                    ui_toast("Make room to the right first; nothing was changed.");
                    return;
                }
                if (pass) sheet_set_input(sh, r, c + k, part);
                part = next;
            }
        }
    }
    book_touch();
}

/* What-If data table. With one input cell, the selection's first column holds values to try and its top row
 * formulas. With two ("B1,B2": the one for the top row, then the one for the first column), the corner holds the
 * formula and the values run along the top and down the side. Results are written as plain values */
static int table_cell(const char *t, const char *end, int *r, int *c)
{
    char name[12];
    int n = 0;
    for (; t < end && n < 11; t++)
        if (*t != ' ' && *t != '$') name[n++] = *t >= 'a' && *t <= 'z' ? *t - 32 : *t;
    name[n] = 0;
    return !ref_parse(name, r, c) && *r >= 0 && *c >= 0 && *r < MAXR && *c < MAXC &&
           (*r < rmin() || *r > rmax() || *c < cmin() || *c > cmax());
}

/* puts what a cell of the table holds into an input cell; 0 if there is nothing there to try */
static int table_try(Sheet *sh, int from_r, int from_c, int r, int c)
{
    char value[600];
    cell_input_text(sh, from_r, from_c, value, sizeof value);
    if (!value[0]) return 0;
    Val v = cell_value(sh, from_r, from_c); /* what it shows, if it is itself worked out */
    if (value[0] == '=' && v.t == V_NUM) snprintf(value, sizeof value, "%.15g", v.n);
    sheet_set_input(sh, r, c, value);
    return 1;
}

static void table_put(Sheet *sh, int r, int c, Val got)
{
    char out[280] = "";
    if (got.t == V_NUM)
        snprintf(out, sizeof out, "%.15g", got.n);
    else if (got.t == V_BOOL)
        snprintf(out, sizeof out, "%s", got.n != 0 ? "TRUE" : "FALSE");
    else if (got.t == V_STR || got.t == V_ERR)
        snprintf(out, sizeof out, "%s%s", got.s[0] == '=' ? "'" : "", got.s);
    sheet_set_input(sh, r, c, out);
}

static void on_osk_table(const char *t)
{
    Sheet *sh = SH();
    int r, c, rb = 0, cb = 0, r1 = rmin(), c1 = cmin(), r2 = rmax(), c2 = cmax();
    const char *comma = strchr(t, ',');
    if (!table_cell(t, comma ? comma : t + strlen(t), &r, &c) ||
        (comma && !table_cell(comma + 1, comma + strlen(comma), &rb, &cb))) {
        ui_toast("Name a cell outside the table, or two as B1,B2.");
        return;
    }
    ckpt();
    char was[600], was_b[600] = "";
    cell_input_text(sh, r, c, was, sizeof was);
    if (comma) cell_input_text(sh, rb, cb, was_b, sizeof was_b);
    for (int i = r1 + 1; i <= r2; i++) {
        if (!comma) {
            if (!table_try(sh, i, c1, r, c)) continue;
            for (int k = c1 + 1; k <= c2; k++)
                table_put(sh, i, k, cell_value(sh, r1, k));
        } else
            for (int k = c1 + 1; k <= c2; k++)
                if (table_try(sh, r1, k, r, c) && table_try(sh, i, c1, rb, cb))
                    table_put(sh, i, k, cell_value(sh, r1, c1));
    }
    sheet_set_input(sh, r, c, was);
    if (comma) sheet_set_input(sh, rb, cb, was_b);
    sheet_extent(sh);
    book_touch();
}

/* Goal Seek: change one cell until the formula in another gives the number wanted */
static double goal_target;
static int goal_r, goal_c;

static int goal_try(int r, int c, double x, double *out)
{
    char t[40];
    snprintf(t, sizeof t, "%.15g", x);
    sheet_set_input(SH(), r, c, t);
    Val v = cell_value(SH(), goal_r, goal_c);
    if (v.t != V_NUM) return 0;
    *out = v.n - goal_target;
    return 1;
}

static void on_osk_goal_cell(const char *s)
{
    char t[16];
    int n = 0, r, c;
    for (; *s && n < 15; s++)
        if (*s != ' ' && *s != '$') t[n++] = *s >= 'a' && *s <= 'z' ? *s - 32 : *s;
    t[n] = 0;
    if (ref_parse(t, &r, &c) != 0 || r < 0 || c < 0 || r >= MAXR || c >= MAXC || (r == goal_r && c == goal_c)) {
        ui_toast("That is not a cell that can be changed.");
        return;
    }
    Val was = cell_value(SH(), r, c);
    ckpt();
    double x0 = was.t == V_NUM ? was.n : 0, x1 = x0 ? x0 * 1.01 : 1, f0, f1;
    if (!goal_try(r, c, x0, &f0) || !goal_try(r, c, x1, &f1)) {
        ui_toast("The formula does not give a number.");
        do_cmd(CMD_UNDO, 0);
        return;
    }
    for (int i = 0; i < 60 && fabs(f1) > 1e-7; i++) {
        if (f1 == f0) break;
        double x2 = x1 - f1 * (x1 - x0) / (f1 - f0);
        x0 = x1, f0 = f1, x1 = x2;
        if (!goal_try(r, c, x1, &f1)) break;
    }
    book_touch();
    if (fabs(f1) > 1e-4) {
        do_cmd(CMD_UNDO, 0);
        ui_toast("Goal Seek found no value that works.");
    } else
        ui_toast("Goal Seek found a solution.");
}

static void on_osk_goal(const char *s)
{
    char *end;
    goal_target = strtod(s, &end);
    if (end == s) {
        ui_toast("Type the number the formula should give.");
        return;
    }
    ui_osk("By changing which cell", "", 0, 15, on_osk_goal_cell);
}

static float px_, py_;

static u8 rule_kind;

/* a highlighting rule whose formula is written as for the first cell of the selection */
static void on_osk_formula(const char *s)
{
    Sheet *sh = SH();
    while (*s == ' ' || *s == '=')
        s++;
    if (!*s) return;
    if (sh->nrule >= MAXRULES) {
        ui_toast("This sheet has all the rules it can hold.");
        return;
    }
    int id = rule_formula_keep(s);
    if (!id) {
        ui_toast("No room for another formula.");
        return;
    }
    ckpt();
    Rule q = {rmin(), cmin(), rmax(), cmax(), RULE_FORMULA, id};
    q.fill = 0x1FFEB9C, q.ink = 0x19C5700; /* amber, in the file too */
    sh->rules[sh->nrule++] = q;
    book_touch();
}

/* shades the cells that have these words somewhere in them */
static void on_osk_contains(const char *s)
{
    if (!*s) return;
    char t[40], f[128], at[16];
    int n = 0;
    for (; *s && n < (int)sizeof t - 2; s++) {
        if (*s == '"') t[n++] = '"'; /* doubled inside a formula's text */
        t[n++] = *s;
    }
    t[n] = 0;
    ref_str(rmin(), cmin(), at);
    snprintf(f, sizeof f, "NOT(ISERROR(SEARCH(\"%s\",%s)))", t, at);
    on_osk_formula(f);
}

static void on_osk_rule(const char *s)
{
    char *end;
    double v = strtod(s, &end);
    Sheet *sh = SH();
    if (end == s) {
        ui_toast("Type a number.");
        return;
    }
    if (sh->nrule >= MAXRULES) {
        ui_toast("This sheet has all the rules it can hold.");
        return;
    }
    ckpt();
    sh->rules[sh->nrule++] = (Rule){rmin(), cmin(), rmax(), cmax(), rule_kind, v};
    book_touch();
}

/* AutoFilter: the first filled cell of the column is its heading */
static char filter_vals[300][40];
static int filter_col, filter_head;
static u16 filter_like; /* the style of the cell that was current when the list was opened */

static int filled_like(Sheet *sh, int r, int c)
{
    const Cell *x = sheet_cell(sh, r, c, 0);
    CStyle a = style_get(x ? x->style : 0), b = style_get(filter_like);
    return !a.hasfill == !b.hasfill && (!a.hasfill || a.fill == b.fill);
}

static void filter_menu(void)
{
    Sheet *sh = SH();
    int n = 0;
    filter_col = ac;
    const Cell *now = sheet_cell(sh, ar, ac, 0);
    filter_like = now ? now->style : 0;
    for (filter_head = 0; filter_head <= sh->maxr && !sh->cells[filter_head][ac]; filter_head++) {
    }
    if (filter_head >= sh->maxr) {
        ui_toast("Pick a column with a heading and values under it.");
        return;
    }
    ui_popup_open(px_, py_);
    ui_popup_add("(Show all)", CMD_FILTER, -1, 0xFFFFFFFF, 0);
    ui_popup_add("(This cell's colour)", CMD_FILTER, -2, 0xFFFFFFFF, 0);
    for (int r = filter_head + 1; r <= sh->maxr && n < 300; r++) {
        char t[40];
        cell_display(sh, r, ac, t, sizeof t);
        if (!t[0]) continue;
        int seen = 0;
        for (int k = 0; k < n; k++)
            seen |= !strcmp(filter_vals[k], t);
        if (seen) continue;
        snprintf(filter_vals[n], sizeof filter_vals[0], "%s", t);
        n++;
    }
    for (int k = 0; k < n; k++)
        ui_popup_add(filter_vals[k], CMD_FILTER, k, 0xFFFFFFFF, 0);
}

/* puts the choice where saving the workbook will find it */
static void keep_filter(Sheet *sh, int which)
{
    Merge *m = &sh->afilter[0];
    if (!sh->nafilter || filter_col < m->c1 || filter_col > m->c2 || m->r1 != filter_head) {
        if (which == -1) return;
        int c1 = filter_col, c2 = filter_col; /* the run of headings this one stands in */
        while (c1 > 0 && sheet_cell(sh, filter_head, c1 - 1, 0))
            c1--;
        while (c2 < MAXC - 1 && sheet_cell(sh, filter_head, c2 + 1, 0))
            c2++;
        *m = (Merge){filter_head, c1, sh->maxr < MAXR ? sh->maxr : MAXR - 1, c2};
        sh->nafilter = 1;
    }
    sh->fcrit[0] = 0;
    if (which < 0) return;
    char val[260];
    int n = 0;
    for (const char *t = filter_vals[which]; *t && n < (int)sizeof val - 8; t++) {
        const char *as = *t == '&' ? "&amp;" : *t == '<' ? "&lt;" : *t == '>' ? "&gt;" : *t == '"' ? "&quot;" : NULL;
        if (as)
            n += snprintf(val + n, sizeof val - n, "%s", as);
        else
            val[n++] = *t;
    }
    snprintf(sh->fcrit, sizeof sh->fcrit,
             "<filterColumn colId=\"%d\"><filters><filter val=\"%.*s\"></filter></filters></filterColumn>",
             filter_col - m->c1, n, val);
}

/* only the rows holding that value stay in sight; -1 brings them all back */
static void filter_apply(int which)
{
    Sheet *sh = SH();
    int shown = 0, total = 0;
    ckpt();
    for (int r = filter_head + 1; r <= sh->maxr && r < MAXR; r++) {
        char t[40];
        cell_display(sh, r, filter_col, t, sizeof t);
        int keep = which == -2 ? filled_like(sh, r, filter_col) : which < 0 || !strcmp(t, filter_vals[which]);
        total++;
        shown += keep;
        if (!keep)
            sh->rowh[r] = 0;
        else if (sh->rowh[r] <= 0)
            sh->rowh[r] = DEF_ROWH;
    }
    keep_filter(sh, which);
    ar = sr = filter_head;
    ac = sc = filter_col;
    top_row = ER;
    static char msg[48];
    snprintf(msg, sizeof msg, "%d of %d rows shown.", shown, total);
    ui_toast(msg);
    book_touch();
}

/* exchange two sheets; the one that was active stays active */
static void swap_sheets(int i, int j)
{
    Sheet *t = B.s[i];
    B.s[i] = B.s[j];
    B.s[j] = t;
    names_sheets_swapped(i, j);
    __typeof__(sview[0]) v = sview[i];
    sview[i] = sview[j];
    sview[j] = v;
    for (int k = 0; k < B.n; k++)
        for (int c = 0; c < B.s[k]->nchart; c++) {
            Chart *ch = &B.s[k]->charts[c];
            ch->sheet = ch->sheet == i ? j : ch->sheet == j ? i : ch->sheet;
        }
    B.active = j;
    sheet_gen++;
    book_touch();
}

static void move_sheet(int by)
{
    int i = B.active, j = i + by;
    if (j < 0 || j >= B.n) return;
    ckpt();
    swap_sheets(i, j);
}

static void perform(int act, int arg)
{
    switch (act) {
    case A_NEW:
        book_reset();
        path[0] = 0;
        ar = ac = sr = sc = top_row = left_col = 0;
        sel_chart = -1;
        drag = D_NONE;
        editing = 0;
        backstage = 0;
        memset(sview, 0, sizeof sview);
        for (int i = 0; i < nu; i++)
            book_snap_free(ustack[i]);
        for (int i = 0; i < nr; i++)
            book_snap_free(rstack[i]);
        nu = nr = 0;
        build_template(arg);
        book_modified = 0;
        break;
    case A_OPEN: {
        char p[256];
        snprintf(p, sizeof p, "%s/%s", DOC_DIR, flist[arg]);
        if (load_from(p)) backstage = 0;
        break;
    }
    case A_EXIT:
        quit_req = 1;
        break;
    }
}
static void do_cmd(int cmd, int arg);
static void on_osk_name(const char *t);
static void on_modal(int res)
{
    if (res == 0) {
        if (path[0]) {
            int a = pending;
            pending = 0;
            if (save_to(path)) perform(a, pending_arg);
        } else
            ui_osk("File name", "Book1.xlsx", OSK_FLAG_REQUIRE_TEXT, 80, on_osk_name);
    } else if (res == 1) {
        book_modified = 0;
        int a = pending;
        pending = 0;
        perform(a, pending_arg);
    } else {
        pending = 0;
    }
}
static void request(int act, int arg)
{
    if (!book_modified) {
        perform(act, arg);
        return;
    }
    pending = act;
    pending_arg = arg;
    ui_modal("WiiExcel", "Do you want to save changes to this workbook?", "Save", "Don't Save", "Cancel", on_modal);
}
static void fix_save_name(char *name, size_t cap)
{
    for (char *c = name; *c; c++)
        if (*c == '/' || *c == '\\' || *c == ':') *c = '_';
    if (!strcasecmp(ext_of(name), ".xlsx") || !strcasecmp(ext_of(name), ".csv")) return;
    if (!strcasecmp(ext_of(name), ".xls")) name[strlen(name) - 4] = 0;
    strncat(name, ".xlsx", cap - strlen(name) - 1);
}
static void on_osk_name(const char *t)
{
    char buf[200], p[300];
    snprintf(buf, sizeof buf, "%s", t);
    if (!buf[0]) {
        pending = 0;
        return;
    }
    fix_save_name(buf, sizeof buf);
    snprintf(p, sizeof p, "%s/%s", DOC_DIR, buf);
    int a = pending;
    pending = 0;
    if (save_to(p) && a) perform(a, pending_arg);
}
static void on_osk_csv(const char *t)
{
    char buf[200], p[300];
    snprintf(buf, sizeof buf, "%s", t);
    if (!buf[0]) {
        pending = 0;
        return;
    }
    for (char *c = buf; *c; c++)
        if (*c == '/' || *c == '\\' || *c == ':') *c = '_';
    if (strcasecmp(ext_of(buf), ".csv")) strncat(buf, ".csv", sizeof buf - strlen(buf) - 1);
    snprintf(p, sizeof p, "%s/%s", DOC_DIR, buf);
    int a = pending;
    pending = 0;
    if (save_to(p) && a) perform(a, pending_arg);
}

/* ------------------------------------------------------------ editing */
/* 0 when the cell refuses the entry */
static int autocorrect = 1;

/* The typed words with common typos put right; 0 when there are none. Only whole words of three letters or more:
 * a cell often holds codes and figures, so the signs and single letters Word changes are left as typed. */
static int corrected(const char *txt, char *out, size_t size)
{
    size_t used = 0;
    int changed = 0;
    for (const char *p = txt; *p;) {
        size_t n = strcspn(p, " ");
        const char *to = NULL;
        size_t core = n; /* without the stop or comma after it */
        while (core && strchr(".,;:!?", p[core - 1]))
            core--;
        for (int k = 0; core >= 3 && !to && k < (int)(sizeof autofix / sizeof autofix[0]); k++) {
            const char *from = autofix[k][0];
            if (strlen(from) == core && !strncasecmp(p, from, core) && ((from[0] | 32) - 'a') >= 0 &&
                ((from[0] | 32) - 'a') < 26)
                to = autofix[k][1];
            if (to && p[0] >= 'A' && p[0] <= 'Z' && !strcasecmp(from, to)) to = NULL; /* MONDAY stays */
        }
        size_t add = to ? strlen(to) : core;
        if (used + add + (n - core) + 2 >= size) return 0;
        memcpy(out + used, to ? to : p, add);
        if (to && p[0] >= 'A' && p[0] <= 'Z' && out[used] >= 'a' && out[used] <= 'z') out[used] -= 32;
        used += add;
        changed |= to != NULL;
        memcpy(out + used, p + core, n - core);
        used += n - core;
        p += n;
        while (*p == ' ' && used + 2 < size)
            out[used++] = *p++;
    }
    out[used] = 0;
    return changed;
}

static int commit_input(const char *txt)
{
    const PickList *pl = list_at(SH(), ar, ac);
    if (pl && !list_allows(SH(), pl, txt)) {
        if (list_stops(pl)) {
            refused(pl);
            return 0;
        }
        /* only a warning, or nothing at all: the value goes in */
        if (list_msg_error(pl->msg)[0] && strstr(list_msg_attrs(pl->msg), "showErrorMessage=\"1\"")) refused(pl);
    }
    ckpt();
    sheet_set_input(SH(), ar, ac, txt);
    static char fixed[600];
    const Cell *now = sheet_cell(SH(), ar, ac, 0);
    if (autocorrect && !pl && txt[0] != '=' && txt[0] != '\'' && now && now->type == V_STR &&
        corrected(txt, fixed, sizeof fixed)) {
        ckpt(); /* so that one Undo brings back what was typed */
        sheet_set_input(SH(), ar, ac, fixed);
    }
    if (txt[0] == '=') { /* a list shows as an error until it is given room, so say how */
        int n = sheet_spill(SH(), ar, ac, 0);
        if (n > 0)
            ui_toast("This makes a list: Formulas > Spill Out shows all of it.");
        else if (n == -1)
            ui_toast("This makes a list: clear the cells below and right, then Spill Out.");
    }
    return 1;
}
/* The editors hold 500 characters. Opening a longer cell in one would cut it, so it is left alone. */
static int cell_too_long(int r, int c)
{
    Cell *x = sheet_cell(SH(), r, c, 0);
    if (!x || !x->text || strlen(x->text) < 499) return 0;
    ui_toast("This cell is too long to edit here.");
    return 1;
}

static int fill_r1, fill_r2, fill_c1, fill_c2; /* what was selected when typing began */

static void stamp_today(void);
static void start_edit(int enter_mode, const char *initial)
{
    fill_r1 = fill_r2 = ar;
    fill_c1 = fill_c2 = ac;
    editing = 1;
    ac_off = 0;
    edit_enter = enter_mode;
    snprintf(ebuf, sizeof ebuf, "%s", initial);
    ecur = strlen(ebuf);
    warn_locked(ar, ac, ar, ac);
}
/* today's date, put in the cell to stay as it is */
static void stamp_today(void)
{
    char t[32];
    ckpt();
    snprintf(t, sizeof t, "%.0f", floor(date_serial_today()));
    sheet_set_input(SH(), ar, ac, t);
    CStyle st = style_get(SH()->cells[ar][ac] ? SH()->cells[ar][ac]->style : 0);
    st.numfmt = NF_DATE;
    st.code = 0;
    sheet_set_style(SH(), ar, ac, style_intern(st));
    if (SH()->colw[ac] < 84) SH()->colw[ac] = 84; /* wide enough to read it */
    sheet_extent(SH());
    book_touch();
}

static void move_active(int dr, int dc, int extend)
{
    const Merge *m = merge_at(ar, ac);
    if (m && !extend) { /* leave a merged block from its far side */
        if (dr > 0) ar = m->r2;
        if (dc > 0) ac = m->c2;
    }
    ar += dr;
    ac += dc;
    if (ar < 0) ar = 0;
    if (ar >= MAXR) ar = MAXR - 1;
    if (ac < 0) ac = 0;
    if (ac >= MAXC) ac = MAXC - 1;
    while (SH()->rowh[ar] <= 0 && ar + (dr < 0 ? -1 : 1) >= 0 && ar + (dr < 0 ? -1 : 1) < MAXR)
        ar += dr < 0 ? -1 : 1;
    while (SH()->colw[ac] <= 0 && ac + (dc < 0 ? -1 : 1) >= 0 && ac + (dc < 0 ? -1 : 1) < MAXC)
        ac += dc < 0 ? -1 : 1;
    if (!extend) {
        sr = ar;
        sc = ac;
    }
    want_visible = 1;
    sel_chart = -1;
}
static void end_edit(int commit, int dr, int dc);

/* Enter after tabbing along a row goes back under the cell the tabbing began in */
static int tab_from = -1, tab_r, tab_c;
static int tabbing(void)
{
    return tab_from >= 0 && tab_r == ar && tab_c == ac;
}
static void tab_note(int before)
{
    tab_from = before;
    tab_r = ar, tab_c = ac;
}
static void enter_back(int col)
{
    ac = sc = col;
    want_visible = 1;
    tab_from = -1;
}

/* wrap the cell just typed and make its row tall enough for the lines */
static void show_breaks(const char *text)
{
    int lines = 1;
    for (const char *p = text; *p; p++)
        lines += *p == '\n';
    Cell *q = SH()->cells[ar][ac];
    CStyle st = style_get(q ? q->style : 0);
    st.flags |= S_WRAP;
    sheet_set_style(SH(), ar, ac, style_intern(st));
    if (SH()->rowh[ar] < lines * 16 + 6) SH()->rowh[ar] = lines * 16 + 6;
    book_touch();
}

static void end_edit(int commit, int dr, int dc)
{
    if (!editing) return;
    const char *rest = commit ? ac_rest() : NULL; /* asked while still editing */
    editing = 0;
    if (commit) {
        if (rest) snprintf(ebuf, sizeof ebuf, "%s", rest - strlen(ebuf)); /* with its capitals */
        if (!commit_input(ebuf))
            dr = dc = 0; /* stay, to try again */
        else if (ebuf[0] != '=' && strchr(ebuf, '\n'))
            show_breaks(ebuf);
    }
    move_active(dr, dc, 0);
}
static void on_osk_cell(const char *t)
{
    if (commit_input(t)) move_active(1, 0, 0);
}

static void apply_style(void (*fn)(CStyle *, int), int arg, int toggle_flag)
{
    Sheet *sh = SH();
    int r1, r2, c1, c2, all = 1;
    if (toggle_flag) { /* off only when every cell picked already has it */
        for (int i = 0; i <= nextra && all; i++) {
            range_at(i, &r1, &r2, &c1, &c2);
            if ((long)(r2 - r1 + 1) * (c2 - c1 + 1) > 4000 && sh->maxr >= 0 && r2 > sh->maxr) r2 = sh->maxr;
            for (int r = r1; r <= r2 && all; r++)
                for (int c = c1; c <= c2; c++) {
                    Cell *x = sheet_cell(sh, r, c, 0);
                    if (!(style_get(x ? x->style : 0).flags & toggle_flag)) {
                        all = 0;
                        break;
                    }
                }
        }
        arg = all ? -toggle_flag : toggle_flag;
    }
    ckpt();
    for (int i = 0; i <= nextra; i++) {
        range_at(i, &r1, &r2, &c1, &c2);
        if ((long)(r2 - r1 + 1) * (c2 - c1 + 1) > 4000 && sh->maxr >= 0 && r2 > sh->maxr) r2 = sh->maxr;
        for (int r = r1; r <= r2; r++)
            for (int c = c1; c <= c2; c++) {
                Cell *x = sheet_cell(sh, r, c, 0);
                CStyle s = style_get(x ? x->style : 0);
                fn(&s, arg);
                sheet_set_style(sh, r, c, style_intern(s));
            }
    }
    book_touch();
}
/* a heading row, banded rows below it and thin borders, over the selection */
static void format_table(int which)
{
    static const u32 head[3] = {0x2F5496, 0x217346, 0xC55A11}, band[3] = {0xD9E1F2, 0xE2EFDA, 0xFCE4D6};
    Sheet *sh = SH();
    int r1 = rmin(), r2 = rmax(), c1 = cmin(), c2 = cmax();
    if ((long)(r2 - r1 + 1) * (c2 - c1 + 1) > 4000 && sh->maxr >= 0 && r2 > sh->maxr) r2 = sh->maxr;
    if (r2 < r1 || which < 0 || which > 2) return;
    ckpt();
    for (int r = r1; r <= r2; r++)
        for (int c = c1; c <= c2; c++) {
            Cell *x = sheet_cell(sh, r, c, 0);
            CStyle s = style_get(x ? x->style : 0);
            s.color = r == r1 ? 0xFFFFFF : 0;
            s.fill = r == r1 ? head[which] : (r - r1) % 2 ? band[which] : 0xFFFFFF;
            s.hasfill = 1;
            s.border = BD_ALL;
            s.flags = r == r1 ? s.flags | S_B : s.flags & ~S_B;
            sheet_set_style(sh, r, c, style_intern(s));
        }
    book_touch();
}

static void st_size(CStyle *s, int a)
{
    s->size = (u8)a;
}
static void st_valign(CStyle *s, int a)
{
    s->valign = (u8)a;
}
/* 0 none, 1 every side, 2 around the selection, 3 along its top, 4 along its bottom */
static void set_borders(int which)
{
    Sheet *sh = SH();
    int r1 = rmin(), r2 = rmax(), c1 = cmin(), c2 = cmax();
    if ((long)(r2 - r1 + 1) * (c2 - c1 + 1) > 4000 && sh->maxr >= 0 && r2 > sh->maxr) r2 = sh->maxr;
    if (r2 < r1) return;
    ckpt();
    for (int r = r1; r <= r2; r++)
        for (int c = c1; c <= c2; c++) {
            Cell *x = sheet_cell(sh, r, c, 0);
            CStyle s = style_get(x ? x->style : 0);
            u8 m = s.border;
            if (which == 0)
                m = 0;
            else if (which == 1)
                m = BD_ALL;
            else {
                if (which == 2) m |= (c == c1 ? BD_L : 0) | (c == c2 ? BD_R : 0);
                if (which == 2 || which == 3) m |= r == r1 ? BD_T : 0;
                if (which == 2 || which == 4) m |= r == r2 ? BD_B : 0;
                if (which == 5) m = r == r2 ? m | BD_B | BD_DBL : m;
            }
            if (m == s.border) continue;
            s.border = m;
            sheet_set_style(sh, r, c, style_intern(s));
        }
    book_touch();
}

static void draw_borders(float x, float y, float w, float h, int m)
{
    u32 ink = RGB(0, 0, 0); /* lines, as a frame draws: 1px bars drop out when the picture is narrowed to 640 */
    if (m & BD_L) gfx_line(x, y, x, y + h, ink);
    if (m & BD_T) gfx_line(x, y, x + w, y, ink);
    if (m & BD_R) gfx_line(x + w, y, x + w, y + h, ink);
    if (m & BD_B) gfx_line(x, y + h, x + w, y + h, ink);
    if (m & BD_DBL) gfx_line(x, y + h - 3, x + w, y + h - 3, ink);
}

static void st_flag(CStyle *s, int a)
{
    if (a > 0)
        s->flags |= a;
    else
        s->flags &= ~(-a);
}
static void st_fill(CStyle *s, int a)
{
    if (a < 0) {
        s->hasfill = 0;
        s->fill = 0;
    } else {
        s->hasfill = 1;
        s->fill = a;
    }
}
static void st_color(CStyle *s, int a)
{
    s->color = a < 0 ? 0 : a;
}
static void st_border(CStyle *s, int a)
{
    s->border = (u8)a;
}
/* the text size of a cell on screen */
static int cell_px(const CStyle *s, int usual)
{
    return s->size ? (usual * s->size + 5) / 11 : usual;
}

static void st_turn(CStyle *s, int a)
{
    s->turn = (u8)a;
}

/* rows grow to hold text that has just been stood at an angle; they are not shrunk again */
static void fit_turned(void)
{
    Sheet *sh = SH();
    for (int r = rmin(); r <= rmax() && r < MAXR; r++)
        for (int c = cmin(); c <= cmax() && c < MAXC; c++) {
            const Cell *x = sheet_cell(sh, r, c, 0);
            if (!x || !sh->rowh[r]) continue;
            CStyle st = style_get(x->style);
            char t[128];
            Val v = cell_value(sh, r, c);
            val_text(&v, style_nf(st), t, sizeof t);
            if (!st.turn || !t[0]) continue;
            int px = cell_px(&st, 14), letters = 0;
            float w = gfx_text_w(FACE(0, st.flags & S_B, st.flags & S_I), px, t), need;
            for (const char *p = t; *p; p++)
                letters += (*p & 0xC0) != 0x80;
            if (st.turn == 255)
                need = letters * px + 8;
            else if (st.turn % 90 == 0)
                need = w + 8;
            else
                need = (w + px) * 0.708f + 6;
            if (need > 400) need = 400;
            if (sh->rowh[r] < need) sh->rowh[r] = (int)need;
        }
}

/* one step through the usual sizes, making the rows tall enough to hold it */
static void grow_text(int dir)
{
    static const int sizes[] = {8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 36};
    Sheet *sh = SH();
    Cell *x = sheet_cell(sh, ar, ac, 0);
    int now = style_get(x ? x->style : 0).size;
    if (!now) now = 11;
    int i = 0, n = (int)(sizeof sizes / sizeof sizes[0]);
    while (i < n - 1 && sizes[i] < now)
        i++;
    i += dir;
    int to = sizes[i < 0 ? 0 : i >= n ? n - 1 : i];
    apply_style(st_size, to == 11 ? 0 : to, 0); /* takes the undo step, rows included */
    int r1 = rmin(), r2 = rmax();
    if (r2 - r1 > 500) r2 = r1 + 500;
    for (int r = r1; r <= r2 && r < MAXR; r++) {
        float need = DEF_ROWH * (to > 11 ? to : 11) / 11.f;
        if (sh->rowh[r] < need) sh->rowh[r] = need;
    }
}

static void st_align(CStyle *s, int a)
{
    s->align = a;
    if (a == AL_CENTER || a == AL_ACROSS) s->indent = 0;
}
static void st_indent(CStyle *s, int by)
{
    int to = s->indent + by;
    s->indent = to < 0 ? 0 : to > 15 ? 15 : to;
    if (s->indent && s->align != AL_RIGHT) s->align = AL_LEFT; /* an indent is from a side; the file says which */
}

static void merge_cells(void)
{
    Sheet *sh = SH();
    const Merge *m = merge_at(ar, ac);
    ckpt();
    if (m) { /* apart again */
        int i = (int)(m - sh->merges);
        sh->merges[i] = sh->merges[--sh->nmerge];
        sr = ar, sc = ac;
    } else if (rmin() == rmax() && cmin() == cmax())
        ui_toast("Select the cells to merge first.");
    else if (sh->nmerge >= MAXMERGE)
        ui_toast("This sheet has all the merged cells it can hold.");
    else {
        Merge n = {rmin(), cmin(), rmax(), cmax()};
        for (int r = n.r1; r <= n.r2; r++)
            for (int c = n.c1; c <= n.c2; c++)
                if (r != n.r1 || c != n.c1) sheet_clear_cell(sh, r, c);
        sh->merges[sh->nmerge++] = n;
        ar = n.r1, ac = n.c1, sr = n.r2, sc = n.c2;
        apply_style(st_align, AL_CENTER, 0);
    }
    book_touch();
}

static void st_numfmt(CStyle *s, int a)
{
    s->numfmt = a;
    s->code = 0;
}

static void st_ownfmt(CStyle *s, int a)
{
    s->code = a;
}
static void st_dec(CStyle *s, int a)
{
    static const int more[NF_COUNT] = {NF_2DEC,     NF_2DEC,     NF_THOUSANDS2, NF_PERCENT2,   NF_CURRENCY,
                                       NF_PERCENT2, NF_DATE,     NF_2DEC,       NF_THOUSANDS2, NF_TIME,
                                       NF_SCI,      NF_LONGDATE, NF_FRACTION,   NF_NEGRED};
    static const int less[NF_COUNT] = {NF_GENERAL,  NF_INT,      NF_THOUSANDS, NF_PERCENT0,  NF_CURRENCY,
                                       NF_PERCENT0, NF_DATE,     NF_INT,       NF_THOUSANDS, NF_TIME,
                                       NF_SCI,      NF_LONGDATE, NF_FRACTION,  NF_NEGRED};
    s->numfmt = a > 0 ? more[s->numfmt] : less[s->numfmt];
    s->code = 0;
}

/* ------------------------------------------------------------ clipboard */
static struct {
    int nr, nc, valid;
    Cell *c;
    int r0, c0, cut;
    const Sheet *from;       /* where cut cells were taken from */
    int book;                /* and in which workbook: a new one can put a sheet at the same address */
    Spark sparks[MAXSPARKS]; /* the sparklines that were in the copied cells */
    int nsparks;
} clip;
static void clip_free(void)
{
    if (clip.c) {
        for (int i = 0; i < clip.nr * clip.nc; i++) {
            free(clip.c[i].text);
        }
        free(clip.c);
    }
    clip.c = NULL;
    clip.valid = 0;
}
/* a copied chart or picture: it replaces copied cells on the clipboard, and they replace it */
static struct {
    Chart ch;
    const Sheet *data; /* the sheet a chart reads, found again by address if sheets move */
    int gen;           /* 0 nothing copied */
} obj_clip;

static Chart *picked_object(void)
{
    return sel_chart >= 0 && sel_chart < SH()->nchart ? &SH()->charts[sel_chart] : NULL;
}

static void delete_object(void)
{
    Sheet *sh = SH();
    ckpt();
    for (int i = sel_chart; i < sh->nchart - 1; i++)
        sh->charts[i] = sh->charts[i + 1];
    sh->nchart--;
    sel_chart = -1;
    drag = D_NONE;
    book_touch();
}

static void copy_object(void)
{
    Chart *ch = picked_object();
    obj_clip.ch = *ch;
    obj_clip.data = ch->sheet >= 0 && ch->sheet < B.n ? B.s[ch->sheet] : NULL;
    obj_clip.gen = book_gen;
    clip_free();
}

/* at these sheet coordinates */
static void place_object(Chart ch, int x, int y)
{
    Sheet *sh = SH();
    if (sh->nchart >= MAXCHARTS) {
        ui_toast("This sheet has all the charts and pictures it can hold.");
        return;
    }
    ckpt();
    ch.x = x;
    ch.y = y;
    sh->charts[sh->nchart++] = ch;
    sel_chart = sh->nchart - 1;
    book_touch();
}

/* side 0 to 3 is left, top, right, bottom and takes a twentieth more off it; 4 puts it all back. The box follows, so
   what stays does not stretch. */
static void crop_picture(Chart *ch, int side)
{
    int d[4];
    memcpy(d, ch->crop, sizeof d);
    float wide = 1 - (d[0] + d[2]) / 100000.0f, high = 1 - (d[1] + d[3]) / 100000.0f;
    if (wide <= 0.05f || high <= 0.05f) wide = high = 1;
    float fw = ch->w / wide, fh = ch->h / high; /* the box the whole picture would fill */
    float x0 = ch->x - d[0] / 100000.0f * fw, y0 = ch->y - d[1] / 100000.0f * fh;
    if (side == 4) {
        if (!(d[0] || d[1] || d[2] || d[3])) return;
    } else if ((side & 1 ? high : wide) < 0.15f) {
        ui_toast("That is as far as it crops.");
        return;
    }
    ckpt();
    if (side == 4)
        memset(d, 0, sizeof d);
    else
        d[side] += 5000;
    memcpy(ch->crop, d, sizeof d);
    ch->x = (int)(x0 + d[0] / 100000.0f * fw + 0.5f), ch->y = (int)(y0 + d[1] / 100000.0f * fh + 0.5f);
    ch->w = (int)(fw * (1 - (d[0] + d[2]) / 100000.0f) + 0.5f);
    ch->h = (int)(fh * (1 - (d[1] + d[3]) / 100000.0f) + 0.5f);
    if (ch->x < 0) ch->x = 0;
    if (ch->y < 0) ch->y = 0;
    book_touch();
}

static void paste_object(void)
{
    Chart ch = obj_clip.ch;
    if (ch.type != CHART_PICTURE) {
        int i = 0;
        while (i < B.n && B.s[i] != obj_clip.data)
            i++;
        if (i == B.n) {
            ui_toast("The data for that chart is gone.");
            return;
        }
        ch.sheet = i;
    }
    place_object(ch, (int)abs_x(ac), (int)abs_y(ar));
}

static void do_copy(int cut)
{
    obj_clip.gen = 0;
    clip_free();
    Sheet *sh = SH();
    int r1 = rmin(), r2 = rmax(), c1 = cmin(), c2 = cmax();
    if (r2 > sh->maxr && sh->maxr >= 0) r2 = sh->maxr < r1 ? r1 : sh->maxr;
    clip.nr = r2 - r1 + 1;
    clip.nc = c2 - c1 + 1;
    clip.c = calloc(clip.nr * clip.nc, sizeof(Cell));
    if (!clip.c) {
        clip.valid = 0;
        return;
    }
    for (int r = r1; r <= r2; r++)
        for (int c = c1; c <= c2; c++) {
            Cell *x = sheet_cell(sh, r, c, 0), *d = &clip.c[(r - r1) * clip.nc + (c - c1)];
            if (!x) continue;
            *d = *x;
            d->text = x->text ? strdup(x->text) : NULL;
            if (x->text && !d->text) {
                d->isf = 0;
                d->type = V_EMPTY;
            }
            d->vs = NULL;
            d->gen = 0;
        }
    clip.nsparks = 0;
    for (int i = 0; i < sh->nsparks; i++)
        if (sh->sparks[i].r >= r1 && sh->sparks[i].r <= r2 && sh->sparks[i].c >= c1 && sh->sparks[i].c <= c2)
            clip.sparks[clip.nsparks++] = sh->sparks[i];
    clip.r0 = r1;
    clip.c0 = c1;
    clip.valid = 1;
    clip.cut = cut;
    clip.from = sh;
    clip.book = book_gen;
    if (cut) {
        ckpt();
        for (int r = r1; r <= r2; r++)
            for (int c = c1; c <= c2; c++)
                sheet_clear_cell(sh, r, c);
        book_touch();
    }
}
/* only the looks of what was copied, repeated over a larger selection */
/* Format Painter: the formats of one block, put on the next cells clicked or dragged over */
#define BRUSH_R 32
#define BRUSH_C 16
static u16 brush[BRUSH_R][BRUSH_C];
static int brush_rows, brush_cols, painting;

static void brush_load(void)
{
    brush_rows = rmax() - rmin() + 1, brush_cols = cmax() - cmin() + 1;
    if (brush_rows > BRUSH_R) brush_rows = BRUSH_R;
    if (brush_cols > BRUSH_C) brush_cols = BRUSH_C;
    for (int i = 0; i < brush_rows; i++)
        for (int j = 0; j < brush_cols; j++) {
            const Cell *q = SH()->cells[rmin() + i][cmin() + j];
            brush[i][j] = q ? q->style : 0;
        }
    painting = 1;
    ui_toast("Click or drag over the cells to format.");
}

static void brush_paint(void)
{
    Sheet *sh = SH();
    int rows = rmax() - rmin() + 1, cols = cmax() - cmin() + 1, r0 = rmin(), c0 = cmin();
    if (rows < brush_rows) rows = brush_rows; /* one click takes the whole pattern */
    if (cols < brush_cols) cols = brush_cols;
    ckpt();
    for (int i = 0; i < rows && r0 + i < MAXR; i++)
        for (int j = 0; j < cols && c0 + j < MAXC; j++) {
            u16 style = brush[i % brush_rows][j % brush_cols];
            if (style || sh->cells[r0 + i][c0 + j]) sheet_set_style(sh, r0 + i, c0 + j, style);
        }
    sheet_extent(sh);
    book_touch();
    painting = 0;
}

static void paste_format(void)
{
    if (!clip.valid) {
        ui_toast("Copy a cell first.");
        return;
    }
    Sheet *sh = SH();
    int rows = rmax() - rmin() + 1, cols = cmax() - cmin() + 1, r0 = rmin(), c0 = cmin();
    if (rows < clip.nr) rows = clip.nr;
    if (cols < clip.nc) cols = clip.nc;
    ckpt();
    for (int i = 0; i < rows && r0 + i < MAXR; i++)
        for (int j = 0; j < cols && c0 + j < MAXC; j++) {
            u16 style = clip.c[(i % clip.nr) * clip.nc + j % clip.nc].style;
            if (style || sh->cells[r0 + i][c0 + j]) sheet_set_style(sh, r0 + i, c0 + j, style);
        }
    sheet_extent(sh);
    book_touch();
}

/* a cut being pasted is a move: references follow. 0 when it has to be an ordinary paste */
static int paste_as_move(void)
{
    Sheet *sh = NULL; /* where the cells were cut from, if that sheet is still there */
    for (int i = 0; i < B.n; i++)
        if (B.s[i] == clip.from) sh = B.s[i];
    if (!clip.cut || !sh || clip.book != book_gen || ar + clip.nr > MAXR || ac + clip.nc > MAXC) return 0;
    for (int i = 0; i < clip.nr; i++) /* only if nothing has been typed where they were */
        for (int j = 0; j < clip.nc; j++) {
            const Cell *x = sh->cells[clip.r0 + i][clip.c0 + j];
            if (x && (x->type || x->isf)) return 0;
        }
    ckpt();
    for (int i = 0; i < clip.nr; i++)
        for (int j = 0; j < clip.nc; j++) {
            const Cell *s = &clip.c[i * clip.nc + j];
            if (!s->type && !s->isf && !s->style) continue;
            Cell *d = sheet_cell(sh, clip.r0 + i, clip.c0 + j, 1);
            if (!d) continue;
            *d = *s;
            d->text = s->text ? strdup(s->text) : NULL;
            if (s->text && !d->text) d->type = V_EMPTY, d->isf = 0;
        }
    sheet_extent(sh);
    sheet_move(sh, clip.r0, clip.c0, clip.r0 + clip.nr - 1, clip.c0 + clip.nc - 1, SH(), ar, ac);
    sr = ar + clip.nr - 1;
    sc = ac + clip.nc - 1;
    clip_free();
    book_touch();
    return 1;
}

static void spark_copy(Sheet *sh, Spark s, int r, int c);
static int skip_blanks; /* set while pasting so that empty copied cells leave theirs alone */
static void do_paste(void)
{
    if (!clip.valid) return;
    warn_locked(ar, ac, ar + clip.nr - 1, ac + clip.nc - 1);
    if (paste_as_move()) return;
    Sheet *sh = SH();
    int dr = ar - clip.r0, dc = ac - clip.c0;
    ckpt();
    for (int i = 0; i < clip.nr; i++)
        for (int j = 0; j < clip.nc; j++) {
            Cell *s = &clip.c[i * clip.nc + j];
            int r = ar + i, c = ac + j;
            if (r >= MAXR || c >= MAXC) continue;
            if (skip_blanks && !s->type && !s->isf) continue;
            if (!s->type && !s->isf && !s->style) {
                sheet_clear_cell(sh, r, c);
                continue;
            }
            Cell *d = sheet_cell(sh, r, c, 1);
            if (!d) continue;
            free(d->text);
            free(d->vs);
            *d = *s;
            d->vs = NULL;
            d->gen = 0;
            d->busy = 0;
            if (s->isf && s->text) {
                d->text = shift_formula(s->text, clip.cut ? 0 : dr, clip.cut ? 0 : dc);
                if (!d->text) {
                    d->isf = 0;
                    d->type = V_EMPTY;
                }
            } else {
                d->text = s->text ? strdup(s->text) : NULL;
                if (s->text && !d->text) d->type = V_EMPTY;
            }
        }
    int down = ar - clip.r0, across = ac - clip.c0;
    if (!skip_blanks) spark_remove(sh, ar, ac, ar + clip.nr - 1, ac + clip.nc - 1);
    for (int i = 0; i < clip.nsparks; i++) {
        int r = clip.sparks[i].r + down, c = clip.sparks[i].c + across;
        if (r < MAXR && c < MAXC) spark_copy(sh, clip.sparks[i], r, c);
    }
    sheet_extent(sh);
    sr = ar + clip.nr - 1;
    if (sr >= MAXR) sr = MAXR - 1;
    sc = ac + clip.nc - 1;
    if (sc >= MAXC) sc = MAXC - 1;
    if (clip.cut) clip_free();
    book_touch();
}

/* the clipboard's values with rows and columns swapped */
static void paste_transposed(void)
{
    if (!clip.valid) {
        ui_toast("Copy some cells first.");
        return;
    }
    Sheet *sh = SH();
    ckpt();
    for (int i = 0; i < clip.nr; i++)
        for (int j = 0; j < clip.nc; j++) {
            Cell *s = &clip.c[i * clip.nc + j];
            char t[600] = "";
            if (ar + j >= MAXR || ac + i >= MAXC) continue;
            if (s->isf && s->vt == V_STR && s->vs)
                snprintf(t, sizeof t, "%s", s->vs);
            else if (s->isf)
                snprintf(t, sizeof t, "%.15g", s->vn);
            else if ((s->type == V_STR || s->type == V_ERR) && s->text)
                snprintf(t, sizeof t, "%s", s->text);
            else if (s->type == V_BOOL)
                snprintf(t, sizeof t, "%s", s->num != 0 ? "TRUE" : "FALSE");
            else if (s->type == V_NUM)
                snprintf(t, sizeof t, "%.15g", s->num);
            sheet_clear_cell(sh, ar + j, ac + i);
            if (t[0]) sheet_set_input(sh, ar + j, ac + i, t);
            if (s->style) sheet_set_style(sh, ar + j, ac + i, s->style);
        }
    book_touch();
}

/* what one cell holds, copied to another; formulas move their references along */
/* a copied sparkline at (r, c) charts the cells the same way off from it as before */
static void spark_copy(Sheet *sh, Spark s, int r, int c)
{
    int dr = r - s.r, dc = c - s.c;
    if (s.r1 + dr < 0 || s.r2 + dr >= MAXR || s.c1 + dc < 0 || s.c2 + dc >= MAXC) return;
    spark_add(sh, r, c, s.r1 + dr, s.c1 + dc, s.r2 + dr, s.c2 + dc, s.type);
}

static void copy_cell(Sheet *sh, int fr, int fc, int r, int c)
{
    const Spark *from = spark_at(sh, fr, fc);
    if (from) {
        Spark kept = *from; /* removing the old one below may move it */
        spark_remove(sh, r, c, r, c);
        spark_copy(sh, kept, r, c);
    } else
        spark_remove(sh, r, c, r, c);
    Cell *s = sheet_cell(sh, fr, fc, 0);
    if (!s) {
        sheet_clear_cell(sh, r, c);
        return;
    }
    Cell *d = sheet_cell(sh, r, c, 1);
    if (!d) return;
    free(d->text);
    free(d->vs);
    *d = *s;
    d->vs = NULL;
    d->gen = 0;
    if (s->isf && s->text) {
        d->text = shift_formula(s->text, r - fr, c - fc);
        if (!d->text) {
            d->isf = 0;
            d->type = V_EMPTY;
        }
    } else {
        d->isf = 0;
        d->text = s->text ? strdup(s->text) : NULL;
        if (s->text && !d->text) d->type = V_EMPTY;
    }
}

static void do_fill(int down, int back) /* back: from the last row or column instead of the first */
{
    Sheet *sh = SH();
    int r1 = rmin(), r2 = rmax(), c1 = cmin(), c2 = cmax();
    if (down ? r1 == r2 : c1 == c2) return;
    ckpt();
    for (int r = r1; r <= r2; r++)
        for (int c = c1; c <= c2; c++) {
            int fr = down ? (back ? r2 : r1) : r, fc = down ? c : (back ? c2 : c1);
            if (r == fr && c == fc) continue;
            copy_cell(sh, fr, fc, r, c);
        }
    book_touch();
}

static int cell_nonempty(int r, int c);

static const char *const fill_days[] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
static const char *const fill_months[] = {"January", "February", "March",     "April",   "May",      "June",
                                          "July",    "August",   "September", "October", "November", "December"};
static const struct {
    const char *const *names;
    int n, len; /* len: how much of each name is written, 0 for all of it */
} fill_lists[] = {{fill_days, 7, 3}, {fill_days, 7, 0}, {fill_months, 12, 3}, {fill_months, 12, 0}};

/* which name in a list the text is, or -1 */
static int fill_name_at(int l, const char *t)
{
    for (int i = 0; i < fill_lists[l].n; i++) {
        const char *s = fill_lists[l].names[i];
        size_t len = fill_lists[l].len ? (size_t)fill_lists[l].len : strlen(s);
        if (strlen(t) == len && !strncasecmp(s, t, len)) return i;
    }
    return -1;
}

/* "Item 3" or "Q1": where the number at the end of typed text starts, or -1 */
static int tail_number(const char *t, long *out)
{
    int len = (int)strlen(t), i = len;
    while (i && isdigit((u8)t[i - 1]))
        i--;
    if (!i || i == len || len - i > 9) return -1;
    *out = atol(t + i);
    return i;
}

/* a whole date in a cell formatted as one */
static int fill_date(Sheet *sh, int r, int c, int *y, int *m, int *d)
{
    char t[40];
    Cell *x = sh->cells[r][c];
    if (!x || x->isf || x->type != V_NUM) return 0;
    int nf = style_get(x->style).numfmt;
    if (nf != NF_DATE && nf != NF_LONGDATE) return 0;
    cell_input_text(sh, r, c, t, sizeof t);
    return sscanf(t, "%d/%d/%d", m, d, y) == 3 && !strchr(t, ' ');
}

/* carry the source block on to cover rows r1..r2 and columns c1..c2: numbers keep their step, day and month names
   follow on, anything else repeats */
static void fill_to(int r1, int r2, int c1, int c2)
{
    Sheet *sh = SH();
    int down = r1 < fill_r1 || r2 > fill_r2;
    if (!down && c1 >= fill_c1 && c2 <= fill_c2) return;
    ckpt();
    int lines = down ? fill_c2 - fill_c1 : fill_r2 - fill_r1;
    int n = down ? fill_r2 - fill_r1 + 1 : fill_c2 - fill_c1 + 1;
    int first = down ? fill_r1 : fill_c1, last = down ? fill_r2 : fill_c2;
    int lo = down ? r1 : c1, hi = down ? r2 : c2;
    for (int l = 0; l <= lines; l++) {
        int series = n > 1, list = -1, at0 = 0, step = 1;
        double v0 = 0, v1 = 0;
        for (int k = 0; k < n && series; k++) {
            int r = down ? fill_r1 + k : fill_r1 + l, c = down ? fill_c1 + l : fill_c1 + k;
            Cell *x = sh->cells[r][c];
            Val v = cell_value(sh, r, c);
            series = x && !x->isf && v.t == V_NUM;
            if (k == 0) v0 = v.n;
            v1 = v.n;
        }
        for (int t = 0; t < 4 && list < 0; t++) { /* every cell a name from one list, evenly spaced */
            int ok = 1, prev = 0;
            for (int k = 0; k < n && ok; k++) {
                int r = down ? fill_r1 + k : fill_r1 + l, c = down ? fill_c1 + l : fill_c1 + k;
                Cell *x = sh->cells[r][c];
                char text[16] = "";
                if (x && !x->isf) cell_input_text(sh, r, c, text, sizeof text);
                int i = fill_name_at(t, text), m = fill_lists[t].n;
                ok = i >= 0;
                if (k == 0)
                    at0 = i;
                else if (k == 1)
                    step = (i - prev + m) % m;
                else
                    ok = ok && (i - prev + m) % m == step;
                prev = i;
            }
            if (ok) list = t;
        }
        /* dates a whole number of months apart step by months; text ending in a number counts on */
        int months = 0, mstep = 0, y0 = 0, m0 = 0, d0 = 0;
        int counts = 0, stem = 0, width = 0; /* width: of a number written with leading zeros */
        long num0 = 0, nstep = 1;
        char head[200] = "";
        for (int k = 0; k < n; k++) {
            int r = down ? fill_r1 + k : fill_r1 + l, c = down ? fill_c1 + l : fill_c1 + k;
            int y, m, d;
            if (k == 0)
                months = fill_date(sh, r, c, &y0, &m0, &d0);
            else if (months && fill_date(sh, r, c, &y, &m, &d) && d == d0) {
                int apart = (y - y0) * 12 + m - m0;
                if (k == 1) mstep = apart;
                months = apart == mstep * k && mstep;
            } else
                months = 0;
            Cell *x = sh->cells[r][c];
            long num;
            int at = x && !x->isf && x->type == V_STR && x->text ? tail_number(x->text, &num) : -1;
            if (k == 0) {
                counts = at >= 0 && at < (int)sizeof head;
                if (counts) width = x->text[at] == '0' ? (int)strlen(x->text + at) : 0;
                if (counts) stem = at, num0 = num, snprintf(head, sizeof head, "%.*s", at, x->text);
            } else if (counts) {
                if (k == 1 && at >= 0) nstep = num - num0;
                counts = at == stem && !strncmp(x->text, head, at) && num - num0 == nstep * k;
            }
        }
        if (n == 1) months = 0; /* one date alone counts on a day at a time */
        /* one date or time counts on by a day or an hour */
        double lone = 0;
        {
            Cell *x = sh->cells[fill_r1 + (down ? 0 : l)][fill_c1 + (down ? l : 0)];
            int nf = x ? style_get(x->style).numfmt : 0;
            if (n == 1 && x && !x->isf && x->type == V_NUM && (nf == NF_DATE || nf == NF_LONGDATE || nf == NF_TIME)) {
                lone = nf == NF_TIME || x->num < 1 ? 1.0 / 24 : 1;
                v0 = x->num;
            }
        }
        for (int at = lo; at <= hi; at++) {
            if (at >= first && at <= last) continue;
            int from = first + ((at - first) % n + n) % n;
            int r = down ? at : fill_r1 + l, c = down ? fill_c1 + l : at;
            copy_cell(sh, down ? from : r, down ? c : from, r, c);
            u16 st = sh->cells[r][c] ? sh->cells[r][c]->style : 0;
            char t[240];
            if (lone)
                snprintf(t, sizeof t, "%.15g", v0 + lone * (at - first));
            else if (months) {
                int all = y0 * 12 + m0 - 1 + mstep * (at - first), y = all / 12, m = all % 12 + 1;
                static const int length[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
                int leap = y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
                int most = length[(m + 11) % 12] + (m == 2 && leap);
                if (y < 1901 || y > 9999) continue;
                snprintf(t, sizeof t, "%d/%d/%d", m, d0 < most ? d0 : most, y);
            } else if (series)
                snprintf(t, sizeof t, "%.15g", v0 + (v1 - v0) / (n - 1) * (at - first));
            else if (counts && list < 0)
                snprintf(t, sizeof t, "'%s%0*ld", head, width, labs(num0 + nstep * (at - first)));
            else if (list >= 0) {
                int m = fill_lists[list].n, i = (int)(((at0 + (long)(n > 1 ? step : 1) * (at - first)) % m + m) % m);
                int len = fill_lists[list].len ? fill_lists[list].len : (int)strlen(fill_lists[list].names[i]);
                snprintf(t, sizeof t, "%.*s", len, fill_lists[list].names[i]);
                char model[16] = ""; /* all capitals, or none, as the first one was typed */
                cell_input_text(sh, down ? first : r, down ? c : first, model, sizeof model);
                for (char *q = t; *q; q++)
                    if (islower((u8)model[0]))
                        *q = tolower((u8)*q);
                    else if (isupper((u8)model[1]))
                        *q = toupper((u8)*q);
            } else
                continue;
            sheet_set_input(sh, r, c, t);
            sheet_set_style(sh, r, c, st);
        }
    }
    sheet_extent(sh);
    book_touch();
}

static int cell_nonempty(int r, int c)
{
    Cell *x = sheet_cell(SH(), r, c, 0);
    return x && (x->isf || x->type);
}

/* the contiguous block around the active cell */
static void current_region(int *r1, int *c1, int *r2, int *c2)
{
    *r1 = *r2 = ar;
    *c1 = *c2 = ac;
    int ch = 1;
    while (ch) {
        ch = 0;
        for (int c = *c1 - 1; c <= *c2 + 1; c++) {
            if (c < 0 || c >= MAXC) continue;
            if (*r1 > 0 && cell_nonempty(*r1 - 1, c)) {
                (*r1)--;
                ch = 1;
                break;
            }
            if (*r2 < MAXR - 1 && cell_nonempty(*r2 + 1, c)) {
                (*r2)++;
                ch = 1;
                break;
            }
        }
        for (int r = *r1 - 1; r <= *r2 + 1; r++) {
            if (r < 0 || r >= MAXR) continue;
            if (*c1 > 0 && cell_nonempty(r, *c1 - 1)) {
                (*c1)--;
                ch = 1;
                break;
            }
            if (*c2 < MAXC - 1 && cell_nonempty(r, *c2 + 1)) {
                (*c2)++;
                ch = 1;
                break;
            }
        }
    }
}

/* the top row of a block is its headings: words throughout, and in bold or over figures */
static int has_header(int r, int c1, int c2)
{
    int heads = 0, bold = 0, figures = 0;
    for (int c = c1; c <= c2; c++) {
        const Cell *h = sheet_cell(SH(), r, c, 0), *d = sheet_cell(SH(), r + 1, c, 0);
        if (h && (h->isf || h->type == V_NUM)) return 0;
        if (h && h->type == V_STR) {
            heads++;
            bold += (style_get(h->style).flags & S_B) && !(d && (style_get(d->style).flags & S_B));
        }
        figures |= d && (d->type == V_NUM || d->isf);
    }
    return heads && (figures || bold == heads);
}

static void do_sort(int desc)
{
    int r1 = rmin(), r2 = rmax(), c1 = cmin(), c2 = cmax();
    if (r1 == r2 && c1 == c2) {
        current_region(&r1, &c1, &r2, &c2);
        if (r2 > r1 && has_header(r1, c1, c2)) r1++;
    }
    if (ac < c1 || ac > c2) return;
    ckpt();
    if (desc == 2) { /* by every column, the leftmost mattering most: the sort keeps ties in the order they were */
        for (int c = c2; c >= c1; c--)
            sheet_sort(SH(), r1, c1, r2, c2, c, 0);
    } else if (desc == 3) { /* the current cell's fill colour first */
        const Cell *at = sheet_cell(SH(), ar, ac, 0);
        sheet_sort_fill(SH(), r1, c1, r2, c2, ac, at ? at->style : 0);
    } else
        sheet_sort(SH(), r1, c1, r2, c2, ac, desc);
    sr = r1;
    sc = c1;
    ar = r2;
    ac = ac;
}

static const char *const auto_fns[5] = {"SUM", "AVERAGE", "COUNT", "MAX", "MIN"};
static void do_autosum(int which)
{
    const char *fn = auto_fns[which >= 0 && which < 5 ? which : 0];
    int r1 = rmin(), r2 = rmax(), c1 = cmin(), c2 = cmax();
    char f[64], a[16], b[16];
    if (r1 == r2 && c1 == c2) {
        int r = ar - 1;
        while (r >= 0 && cell_nonempty(r, ac) && sheet_cell(SH(), r, ac, 0)->type != V_STR)
            r--;
        if (r < ar - 1) {
            ref_str(r + 1, ac, a);
            ref_str(ar - 1, ac, b);
            snprintf(f, sizeof f, "=%s(%s:%s)", fn, a, b);
            commit_input(f);
            return;
        }
        int c = ac - 1;
        while (c >= 0 && cell_nonempty(ar, c) && sheet_cell(SH(), ar, c, 0)->type != V_STR)
            c--;
        if (c < ac - 1) {
            ref_str(ar, c + 1, a);
            ref_str(ar, ac - 1, b);
            snprintf(f, sizeof f, "=%s(%s:%s)", fn, a, b);
            commit_input(f);
            return;
        }
        snprintf(f, sizeof f, "=%s(", fn);
        start_edit(1, f);
        return;
    }
    ckpt();
    if (c1 == c2 || r2 - r1 >= c2 - c1) { /* sums below each column */
        for (int c = c1; c <= c2; c++) {
            ref_str(r1, c, a);
            ref_str(r2, c, b);
            snprintf(f, sizeof f, "=%s(%s:%s)", fn, a, b);
            sheet_set_input(SH(), r2 + 1, c, f);
        }
    } else
        for (int r = r1; r <= r2; r++) {
            ref_str(r, c1, a);
            ref_str(r, c2, b);
            snprintf(f, sizeof f, "=%s(%s:%s)", fn, a, b);
            sheet_set_input(SH(), r, c2 + 1, f);
        }
}

/* a picture from the documents folder, put at the active cell and no larger than a third of the screen or so */
static char pic_names[100][64];
static void insert_picture(int which)
{
    Sheet *sh = SH();
    char path[300];
    if (which < 0 || which >= 100) return;
    if (sh->nchart >= MAXCHARTS) {
        ui_toast("This sheet has all the charts and pictures it can hold.");
        return;
    }
    snprintf(path, sizeof path, DOC_DIR "/%s", pic_names[which]);
    FILE *f = fopen(path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    u8 *data = n > 8 && n < 6 * 1024 * 1024 ? malloc(n) : NULL;
    int ok = data && fread(data, 1, n, f) == (size_t)n, w = 0, h = 0;
    fclose(f);
    if (!ok || !image_size(data, n, &w, &h) || w < 1 || h < 1) {
        free(data);
        ui_toast("Could not read that picture.");
        return;
    }
    int at = book_pic_add(data, n);
    if (at < 0) {
        ui_toast("This workbook has all the pictures it can hold.");
        return;
    }
    float k = fminf(1, fminf(320.0f / w, 240.0f / h));
    ckpt();
    Chart *ch = &sh->charts[sh->nchart++];
    memset(ch, 0, sizeof *ch);
    ch->type = CHART_PICTURE;
    ch->sheet = -1;
    ch->r1 = at;
    ch->x = (int)abs_x(ac);
    ch->y = (int)abs_y(ar);
    ch->w = (int)fmaxf(w * k, 8);
    ch->h = (int)fmaxf(h * k, 8);
    sel_chart = sh->nchart - 1;
    book_touch();
}

static void picture_menu(void)
{
    DIR *d = opendir(DOC_DIR);
    int n = 0;
    struct dirent *e;
    while (d && n < 100 && (e = readdir(d))) {
        const char *dot = strrchr(e->d_name, '.');
        if (e->d_name[0] != '.' && dot && (!strcasecmp(dot, ".png") || !strcasecmp(dot, ".jpg")))
            snprintf(pic_names[n++], 64, "%s", e->d_name);
    }
    if (d) closedir(d);
    qsort(pic_names, n, 64, (int (*)(const void *, const void *))strcasecmp); /* by name, not as the card has them */
    int picked = sel_chart >= 0 && sel_chart < SH()->nchart && SH()->charts[sel_chart].type == CHART_PICTURE;
    if (!n && !picked) {
        ui_toast("Put .png or .jpg pictures in the /WiiExcel folder.");
        return;
    }
    ui_popup_open(px_, py_);
    if (picked) ui_popup_add("Crop...", CMD_CROPMENU, 0, 0xFFFFFFFF, 0);
    if (picked) ui_popup_add("Alt text...", CMD_ALTTEXT, 0, 0xFFFFFFFF, 0);
    for (int i = 0; i < n; i++)
        ui_popup_add(pic_names[i], CMD_PICTURE, i, 0xFFFFFFFF, 0);
}

static void do_chart(int type)
{
    Sheet *sh = SH();
    if (sh->nchart >= MAXCHARTS) {
        ui_toast("Too many charts on this sheet.");
        return;
    }
    int r1 = rmin(), r2 = rmax(), c1 = cmin(), c2 = cmax();
    if (r1 == r2 && c1 == c2) current_region(&r1, &c1, &r2, &c2);
    if (r1 == r2 && c1 == c2) {
        ui_toast("Select the data first, then insert a chart.");
        return;
    }
    ckpt();
    Chart *ch = &sh->charts[sh->nchart++];
    memset(ch, 0, sizeof *ch);
    ch->type = type;
    ch->sheet = B.active;
    ch->r1 = r1;
    ch->c1 = c1;
    ch->r2 = r2;
    ch->c2 = c2;
    ch->x = (int)abs_x(c2 + 2);
    ch->y = (int)abs_y(r1);
    ch->w = 300;
    ch->h = 200;
    ch->title[0] = 0;
    sel_chart = sh->nchart - 1;
    book_touch();
}

static void insert_rc(int is_row)
{
    ckpt();
    sheet_insert(SH(), is_row, is_row ? rmin() : cmin());
}
static void delete_rc(int is_row)
{
    ckpt();
    int n = is_row ? rmax() - rmin() + 1 : cmax() - cmin() + 1, at = is_row ? rmin() : cmin();
    for (int i = 0; i < n; i++)
        sheet_delete(SH(), is_row, at);
}

static void do_clear(void)
{
    warn_locked(rmin(), cmin(), rmax(), cmax());
    ckpt();
    Sheet *sh = SH();
    for (int i = 0; i <= nextra; i++) {
        int r1, r2, c1, c2;
        range_at(i, &r1, &r2, &c1, &c2);
        if (r2 > sh->maxr) r2 = sh->maxr;
        for (int r = r1; r <= r2; r++)
            for (int c = c1; c <= c2; c++) {
                Cell *x = sheet_cell(sh, r, c, 0);
                if (!x) continue;
                int st = x->style;
                sheet_clear_cell(sh, r, c);
                Cell *y = sheet_cell(sh, r, c, 0);
                if (y) y->style = st;
            }
    }
    book_touch();
}

/* 0 what the cells say, 1 how they look, 2 both */
static void clear_what(int what)
{
    if (what == 0) {
        do_clear();
        return;
    }
    ckpt();
    Sheet *sh = SH();
    if (what == 3) { /* the comments on the selected cells */
        int k = 0;
        for (int j = 0; j < sh->nnotes; j++) {
            int in = 0;
            for (int i = 0; i <= nextra && !in; i++) {
                int r1, r2, c1, c2;
                range_at(i, &r1, &r2, &c1, &c2);
                in = sh->notes[j].r >= r1 && sh->notes[j].r <= r2 && sh->notes[j].c >= c1 && sh->notes[j].c <= c2;
            }
            if (!in) sh->notes[k++] = sh->notes[j];
        }
        sh->nnotes = k;
        book_touch();
        return;
    }
    for (int i = 0; i <= nextra; i++) {
        int r1, r2, c1, c2;
        range_at(i, &r1, &r2, &c1, &c2);
        if (r2 > sh->maxr) r2 = sh->maxr;
        for (int r = r1; r <= r2; r++)
            for (int c = c1; c <= c2; c++) {
                if (!sheet_cell(sh, r, c, 0)) continue;
                if (what == 2) sheet_clear_cell(sh, r, c);
                if (sheet_cell(sh, r, c, 0)) sheet_set_style(sh, r, c, 0);
            }
    }
    book_touch();
}

static void set_zoom(float z)
{
    zoom = z < 0.5f ? 0.5f : z > 2.5f ? 2.5f : z;
    int pct = (int)(zoom * 100 + 0.5f);
    SH()->zoompct = pct == 100 ? 0 : pct; /* kept with the next save, but not a change worth asking about */
    want_visible = 1;
}

/* the sheet in front is shown at its own size */
static void sheet_zoom(void)
{
    int pct = SH()->zoompct ? SH()->zoompct : 100;
    zoom = pct < 50 ? 0.5f : pct > 250 ? 2.5f : pct / 100.0f;
}

static const u32 palette[8] = {0xFFFF00, 0x92D050, 0x00B0F0, 0xFFC000, 0xFF0000, 0xD9D9D9, 0x8EA9DB, 0xF4B084};
static const char *palette_names[8] = {"Yellow", "Light Green", "Light Blue", "Orange", "Red", "Gray", "Blue", "Peach"};
static const u32 fpalette[8] = {0x000000, 0xC00000, 0xED7D31, 0x548235, 0x2F5496, 0x7030A0, 0x7F7F7F, 0xFF0000};
static const char *fpalette_names[8] = {"Automatic", "Dark Red", "Orange", "Green", "Blue", "Purple", "Gray", "Red"};
static const char *nf_names[NF_COUNT] = {
    "General",         "Number (0.00)", "Comma (#,##0)", "Percent (0%)",     "Currency ($)",
    "Percent (0.00%)", "Date",          "Integer (0)",   "Comma (#,##0.00)", "Time",
    "Scientific",      "Long date",     "Fraction",      "Negatives in red"};
static const char *func_names[] = {"SUM",         "AVERAGE",   "COUNT",   "MAX",      "MIN",     "IF",
                                   "ROUND",       "CONCAT",    "VLOOKUP", "SUMIF",    "COUNTIF", "AND",
                                   "OR",          "LEN",       "LOOKUP",  "INDIRECT", "CONVERT", "OFFSET",
                                   "NUMBERVALUE", "HYPERLINK", "TODAY",   "IFERROR"};


static char csv_names[100][64]; /* the .csv files offered for importing */
/* what follows the copied cells: formulas that read them, or only the widths of their columns */
static void paste_from(int widths)
{
    const Sheet *from = NULL; /* if the sheet they were copied from is still there */
    for (int i = 0; i < B.n; i++)
        if (B.s[i] == clip.from && clip.book == book_gen) from = B.s[i];
    if (!clip.valid || !from) {
        ui_toast("Copy some cells first.");
        return;
    }
    Sheet *sh = SH();
    ckpt();
    if (widths) {
        for (int j = 0; j < clip.nc && ac + j < MAXC && clip.c0 + j < MAXC; j++)
            sh->colw[ac + j] = from->colw[clip.c0 + j];
        book_touch();
        return;
    }
    char sheet[80] = "";
    if (from != sh) { /* quoted, with any quote in the name doubled */
        int n = 0;
        sheet[n++] = '\'';
        for (const char *s = from->name; *s && n < (int)sizeof sheet - 5; s++) {
            if (*s == '\'') sheet[n++] = '\'';
            sheet[n++] = *s;
        }
        snprintf(sheet + n, sizeof sheet - n, "'!");
    }
    for (int i = 0; i < clip.nr && ar + i < MAXR; i++)
        for (int j = 0; j < clip.nc && ac + j < MAXC; j++) {
            char ref[16], f[120];
            ref_str(clip.r0 + i, clip.c0 + j, ref);
            snprintf(f, sizeof f, "=%s%s", sheet, ref);
            sheet_set_input(sh, ar + i, ac + j, f);
        }
    sr = ar + clip.nr - 1 < MAXR ? ar + clip.nr - 1 : MAXR - 1;
    sc = ac + clip.nc - 1 < MAXC ? ac + clip.nc - 1 : MAXC - 1;
    book_touch();
}

/* add, subtract, multiply or divide the copied numbers into the selected cells; a smaller copy repeats over a larger
   selection. A formula keeps being one, with the number worked onto it; text is left alone */
static void paste_op(int op)
{
    static const char sign[4] = {'+', '-', '*', '/'};
    if (!clip.valid) {
        ui_toast("Copy some numbers first.");
        return;
    }
    Sheet *sh = SH();
    int h = rmax() - rmin() + 1, w = cmax() - cmin() + 1;
    if (h < clip.nr) h = clip.nr;
    if (w < clip.nc) w = clip.nc;
    ckpt();
    for (int i = 0; i < h && rmin() + i < MAXR; i++)
        for (int j = 0; j < w && cmin() + j < MAXC; j++) {
            const Cell *s = &clip.c[(i % clip.nr) * clip.nc + j % clip.nc];
            double v;
            if (s->isf && s->vt == V_NUM)
                v = s->vn;
            else if (!s->isf && s->type == V_NUM)
                v = s->num;
            else
                continue;
            int r = rmin() + i, c = cmin() + j;
            const Cell *d = sheet_cell(sh, r, c, 0);
            char t[700];
            if (d && d->isf && d->text)
                snprintf(t, sizeof t, "=(%s)%c(%.15g)", d->text, sign[op], v);
            else if (d && d->type == V_STR)
                continue;
            else {
                double x = d && d->type == V_NUM ? d->num : 0;
                if (op == 3 && v == 0)
                    snprintf(t, sizeof t, "=%.15g/0", x); /* shows the error it is */
                else
                    snprintf(t, sizeof t, "%.15g", op == 0 ? x + v : op == 1 ? x - v : op == 2 ? x * v : x / v);
            }
            sheet_set_input(sh, r, c, t);
        }
    book_touch();
}

static void set_band(char *to, const char *s)
{
    if (!strcmp(to, s)) return;
    ckpt();
    snprintf(to, sizeof SH()->head, "%s", s);
    book_touch();
    ui_toast(s[0] ? "It will be on every PDF page" : "Removed");
}
static void on_osk_head(const char *s)
{
    set_band(SH()->head, s);
}
static void on_osk_foot(const char *s)
{
    set_band(SH()->foot, s);
}

static const char *paper_name(int paper)
{
    return paper == 1 ? "Paper: Letter" : paper == 5 ? "Paper: Legal" : paper == 8 ? "Paper: A3" : "Paper: A4";
}

static const char *margins_name(const Sheet *sh)
{
    const float *m = sh->marg;
    if (!m[0] && !m[1] && !m[2] && !m[3]) return "Margins: normal";
    if (m[0] == 0.25f && m[1] == 0.25f) return "Margins: narrow";
    if (m[0] == 1 && m[1] == 1) return "Margins: wide";
    return "Margins: from the file";
}

/* folds or unfolds the group the cursor is in or beside, of rows or of columns */
static void fold(int cols, int hide)
{
    Sheet *sh = SH();
    u8 *level = cols ? sh->clevel : sh->rlevel;
    float *size = cols ? sh->colw : sh->rowh;
    int at = cols ? ac : ar, max = cols ? MAXC : MAXR, i = at;
    if (!level[i] && i + 1 < max && level[i + 1]) i++; /* the line before or after a group */
    if (!level[i] && at > 0) i = at - 1;
    int deep = level[i], i1 = i, i2 = i;
    if (!deep) {
        ui_toast(cols ? "Put the cursor in or beside a group of columns."
                      : "Put the cursor in or beside a group of rows.");
        return;
    }
    while (i1 > 0 && level[i1 - 1] >= deep)
        i1--;
    while (i2 < max - 1 && level[i2 + 1] >= deep)
        i2++;
    ckpt();
    for (int k = i1; k <= i2; k++)
        if (hide)
            size[k] = 0;
        else if (size[k] <= 0)
            size[k] = cols ? DEF_COLW : DEF_ROWH;
    if (hide) { /* the cursor cannot stay in what is folded away */
        int out = i2 < max - 1 ? i2 + 1 : i1 > 0 ? i1 - 1 : 0;
        if (cols)
            ac = sc = out, sr = ar;
        else
            ar = sr = out, sc = ac;
    }
    book_touch();
}

/* 0 group rows, 1 ungroup, 2 and 3 fold and unfold; 4 to 7 the same for columns */
static void group_do(int what)
{
    Sheet *sh = SH();
    if ((what & 3) >= 2) {
        fold(what >= 4, (what & 3) == 2);
        return;
    }
    int cols = what >= 4, by = (what & 3) == 0 ? 1 : -1;
    u8 *level = cols ? sh->clevel : sh->rlevel;
    ckpt();
    for (int i = cols ? cmin() : rmin(); i <= (cols ? cmax() : rmax()); i++)
        if (by > 0 ? level[i] < 7 : level[i] > 0) level[i] += by;
    book_touch();
}

/* full size, every column on a page, then the sizes round in turn; one from a file goes back to full */
static void next_scale(Sheet *sh)
{
    static const int round[] = {90, 75, 50, 125, 150};
    if (sh->fit) {
        sh->fit = 0;
        sh->pscale = round[0];
        return;
    }
    if (!sh->pscale) {
        sh->fit = 1;
        return;
    }
    int i = 0;
    while (i < 5 && round[i] != sh->pscale)
        i++;
    sh->pscale = i < 4 ? round[i + 1] : 0;
}

static void on_osk_format(const char *s)
{
    if (!*s) return;
    int near = strpbrk(s, "0#") ? strchr(s, '%') ? NF_PERCENT2 : NF_2DEC : NF_DATE;
    int id = code_shows(s) ? code_add(s, near) : 0;
    if (!id) {
        ui_toast("That format cannot be shown here. Try 0.00, #,##0 or d-mmm-yy.");
        return;
    }
    apply_style(st_ownfmt, id, 0);
    widen_for_numbers(cmin(), cmax());
}


static void do_cmd(int cmd, int arg)
{
    switch (cmd) {
    case CMD_BOLD:
        apply_style(st_flag, 0, S_B);
        break;
    case CMD_ITALIC:
        apply_style(st_flag, 0, S_I);
        break;
    case CMD_TEXTSIZE:
        grow_text(arg);
        break;
    case CMD_VALIGN: {
        Cell *x = sheet_cell(SH(), ar, ac, 0);
        apply_style(st_valign, (style_get(x ? x->style : 0).valign + 1) % 3, 0);
        break;
    }
    case CMD_STRIKE:
        apply_style(st_flag, 0, S_STRIKE);
        break;
    case CMD_UL:
        apply_style(st_flag, 0, S_U);
        break;
    case CMD_WRAP:
        apply_style(st_flag, 0, S_WRAP);
        break;
    case CMD_FILL:
        apply_style(st_fill, arg, 0);
        break;
    case CMD_COLOR:
        apply_style(st_color, arg, 0);
        break;
    case CMD_BORDER: {
        static const char *const names[6] = {"No border",  "All borders",   "Outside border",
                                             "Top border", "Bottom border", "Double bottom border"};
        ui_popup_open(px_, py_);
        for (int i = 0; i < 6; i++)
            ui_popup_add(names[i], CMD_BORDERSET, i, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_BORDERSET:
        set_borders(arg);
        break;
    case CMD_ALIGN:
        apply_style(st_align, arg, 0);
        break;
    case CMD_INDENT:
        apply_style(st_indent, arg, 0);
        break;
    case CMD_OWNFMT: {
        const Cell *x = sheet_cell(SH(), ar, ac, 0);
        const char *was = x ? code_text(style_get(x->style).code) : NULL;
        ui_osk("Number format, e.g. 0.000 or #,##0\" kg\"", was ? was : "#,##0.00", 0, 63, on_osk_format);
        break;
    }
    case CMD_NUMFMT:
        apply_style(st_numfmt, arg, 0);
        widen_for_numbers(cmin(), cmax());
        break;
    case CMD_DEC:
        apply_style(st_dec, arg, 0);
        widen_for_numbers(cmin(), cmax());
        break;
    case CMD_FILLMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("No Fill", CMD_FILL, -1, 0xFFFFFFFF, 0);
        for (int i = 0; i < 8; i++)
            ui_popup_add(palette_names[i], CMD_FILL, palette[i], palette[i], 0);
        break;
    case CMD_COLORMENU:
        ui_popup_open(px_, py_);
        for (int i = 0; i < 8; i++)
            ui_popup_add(fpalette_names[i], CMD_COLOR, i ? fpalette[i] : -1, fpalette[i], 0);
        break;
    case CMD_NUMMENU:
        ui_popup_open(px_, py_);
        for (int i = 0; i < NF_COUNT; i++)
            ui_popup_add(nf_names[i], CMD_NUMFMT, i, 0xFFFFFFFF, 0);
        ui_popup_add("Custom format...", CMD_OWNFMT, 0, 0xFFFFFFFF, 0);
        break;
    case CMD_CUT:
        if (picked_object()) {
            copy_object();
            delete_object();
        } else
            do_copy(1);
        break;
    case CMD_COPY:
        if (picked_object())
            copy_object();
        else
            do_copy(0);
        ui_toast("Copied.");
        break;
    case CMD_PASTE:
        if (obj_clip.gen == book_gen)
            paste_object();
        else
            do_paste();
        break;
    case CMD_UNDO:
        do_undo();
        break;
    case CMD_REDO:
        do_redo();
        break;
    case CMD_SELALL:
        sr = sc = 0;
        ar = SH()->maxr < 0 ? 0 : SH()->maxr;
        ac = SH()->maxc < 0 ? 0 : SH()->maxc;
        break;
    case CMD_SAVE:
        if (path[0])
            save_to(path);
        else
            ui_osk("File name", "Book1.xlsx", OSK_FLAG_REQUIRE_TEXT, 80, on_osk_name);
        break;
    case CMD_SAVEAS:
        ui_osk("File name (.xlsx or .csv)", path[0] ? ui_base(path) : "Book1.xlsx", OSK_FLAG_REQUIRE_TEXT, 80,
               on_osk_name);
        break;
    case CMD_SPELL:
        if (!spell_load())
            ui_toast("words.txt is missing from the app's folder.");
        else
            spell_from(ar, ac, 0);
        break;
    case CMD_AUTOCORR:
        autocorrect = !autocorrect;
        pref_set_off(DOC_DIR, "autocorrect", !autocorrect);
        ui_toast(autocorrect ? "AutoCorrect is on." : "AutoCorrect is off.");
        break;
    case CMD_SPELLPICK:
        if (arg >= 0 && arg < 6) spell_pick(arg);
        break;
    case CMD_SPELLSKIP:
        if (arg != 1)
            spell_ignore(spelling.word);
        else if (!spell_add(spelling.word))
            ui_toast("Could not save it; it is accepted until you quit.");
        spell_from(spelling.r, spelling.c, spelling.end);
        break;
    case CMD_ITERATE:                    /* lets formulas refer round to themselves, saved with the workbook */
        B.iterate = B.iterate ? 0 : 100; /* a setting of the file, which Undo leaves alone */
        book_touch();
        ui_toast(B.iterate ? "Circular formulas now work, up to 100 rounds."
                           : "Circular formulas show an error again.");
        break;
    case CMD_CALC: /* works everything out again, for RAND, TODAY and NOW */
        sheet_gen++;
        ui_toast("Recalculated.");
        break;
    case CMD_PDF: { /* this sheet, beside the workbook and under its name */
        static char out[320], msg[96];
        snprintf(out, sizeof out, "%s", path[0] ? path : DOC_DIR "/Book1.xlsx");
        char *dot = strrchr(out, '.');
        if (dot && !strchr(dot, '/')) *dot = 0;
        strncat(out, ".pdf", sizeof out - strlen(out) - 1);
        mkdir(DOC_DIR, 0777);
        const char *name = strrchr(out, '/');
        snprintf(msg, sizeof msg, "%s %.60s", pdf_export(out) ? "Saved" : "Could not save", name ? name + 1 : out);
        ui_toast(msg);
        break;
    }
    case CMD_EXPORTCSV:
        ui_osk("CSV file name", "Sheet1.csv", OSK_FLAG_REQUIRE_TEXT, 80, on_osk_csv);
        break;
    case CMD_NEW:
        request(A_NEW, 0);
        break;
    case CMD_OPEN:
        scan_files();
        backstage = 1;
        bs_page = 1;
        break;
    case CMD_EXIT:
        request(A_EXIT, 0);
        break;
    case CMD_INSMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Insert Row", CMD_INSERT, 1, 0xFFFFFFFF, 0);
        ui_popup_add("Insert Column", CMD_INSERT, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Cells, shift down", CMD_SHIFTCELLS, 1, 0xFFFFFFFF, 0);
        ui_popup_add("Cells, shift right", CMD_SHIFTCELLS, 0, 0xFFFFFFFF, 0);
        break;
    case CMD_DELMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Delete Row", CMD_DELETE, 1, 0xFFFFFFFF, 0);
        ui_popup_add("Delete Column", CMD_DELETE, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Cells, shift up", CMD_SHIFTCELLS, 3, 0xFFFFFFFF, 0);
        ui_popup_add("Cells, shift left", CMD_SHIFTCELLS, 2, 0xFFFFFFFF, 0);
        ui_popup_add("Blank rows", CMD_DELBLANK, 0, 0xFFFFFFFF, 0);
        break;
    case CMD_SUMMARY:
        summarize();
        break;
    case CMD_SUBTOTAL: { /* the selected table, or the whole sheet from a single cell */
        int one = rmin() == rmax() && cmin() == cmax();
        int r1 = one ? 0 : rmin(), r2 = one ? MAXR - 1 : rmax(), c1 = one ? 0 : cmin(), c2 = one ? MAXC - 1 : cmax();
        static char msg[64];
        int old = sheet_remove_subtotals(SH(), r1, r2, 0);
        if (old) { /* a second go takes them away again */
            ckpt();
            sheet_remove_subtotals(SH(), r1, r2, 1);
            book_touch();
            snprintf(msg, sizeof msg, "Removed %d total row%s.", old, old == 1 ? "" : "s");
            ui_toast(msg);
            break;
        }
        int n = sheet_subtotal(SH(), r1, c1, r2, c2, 0);
        if (n > 0) {
            ckpt();
            sheet_subtotal(SH(), r1, c1, r2, c2, 1);
            for (int r = r1; r <= SH()->maxr; r++) { /* the bold labels should show in full */
                char t[128];
                if (!SH()->cells[r][c1] || cw(c1) <= 0) continue;
                cell_display(SH(), r, c1, t, sizeof t);
                float w = gfx_text_w(FACE(0, 1, 0), 14, t) + 10;
                if (w > SH()->colw[c1]) SH()->colw[c1] = w > 400 ? 400 : w;
            }
            book_touch();
            snprintf(msg, sizeof msg, "Added subtotals for %d group%s.", n, n == 1 ? "" : "s");
        } else
            snprintf(msg, sizeof msg, "%s",
                     n ? "There is no room for the total rows." : "Select headings, a column to group by and numbers.");
        ui_toast(msg);
        break;
    }
    case CMD_SPILL: { /* a list formula's results, out into the cells beside it */
        static char msg[64];
        int n = sheet_spill(SH(), ar, ac, 0);
        if (n > 0) {
            ckpt();
            sheet_spill(SH(), ar, ac, 1);
            book_touch();
            snprintf(msg, sizeof msg, "Spilled into %d cells.", n);
        } else
            snprintf(msg, sizeof msg, "%s",
                     n == -1   ? "Clear the cells below and to the right first."
                     : n == -2 ? "That result is too long to spill."
                               : "Pick a formula that makes a list, like =SEQUENCE(5).");
        ui_toast(msg);
        break;
    }
    case CMD_TRIM: { /* in the selection, or the whole sheet from a single cell */
        int one = rmin() == rmax() && cmin() == cmax();
        int r1 = one ? 0 : rmin(), r2 = one ? MAXR - 1 : rmax(), c1 = one ? 0 : cmin(), c2 = one ? MAXC - 1 : cmax();
        static char msg[40];
        int n = sheet_trim_spaces(SH(), r1, c1, r2, c2, 0);
        if (n) {
            ckpt();
            sheet_trim_spaces(SH(), r1, c1, r2, c2, 1);
            book_touch();
        }
        snprintf(msg, sizeof msg, "Trimmed %d cell%s.", n, n == 1 ? "" : "s");
        ui_toast(msg);
        break;
    }
    case CMD_DELBLANK: { /* in the selected rows, or the whole sheet from a single cell */
        int one = rmin() == rmax(), from = one ? 0 : rmin(), to = one ? MAXR - 1 : rmax();
        static char msg[40];
        int gaps = sheet_delete_blank_rows(SH(), from, to, 0);
        if (gaps) {
            ckpt();
            sheet_delete_blank_rows(SH(), from, to, 1);
            book_touch();
        }
        snprintf(msg, sizeof msg, "Deleted %d blank row%s.", gaps, gaps == 1 ? "" : "s");
        ui_toast(msg);
        break;
    }
    case CMD_SHIFTCELLS: { /* arg: bit 0 along rows, bit 1 delete */
        Sheet *sh = SH();
        int down = arg & 1, del = arg >> 1;
        if (!sheet_shift_cells(sh, rmin(), cmin(), rmax(), cmax(), down, del, 1)) {
            ui_toast("A merged cell or the edge of the sheet is in the way.");
            break;
        }
        ckpt();
        sheet_shift_cells(sh, rmin(), cmin(), rmax(), cmax(), down, del, 0);
        break;
    }
    case CMD_INSERT:
        insert_rc(arg);
        break;
    case CMD_DELETE:
        delete_rc(arg);
        break;
    case CMD_AUTOMENU: {
        static const char *const names[5] = {"Sum", "Average", "Count numbers", "Max", "Min"};
        ui_popup_open(px_, py_);
        for (int i = 0; i < 5; i++)
            ui_popup_add(names[i], CMD_AUTOSUM, i, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_AUTOSUM:
        do_autosum(arg);
        break;
    case CMD_SORT:
        do_sort(arg);
        break;
    case CMD_SORTMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Sort A to Z", CMD_SORT, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Sort Z to A", CMD_SORT, 1, 0xFFFFFFFF, 0);
        ui_popup_add("By columns, left first", CMD_SORT, 2, 0xFFFFFFFF, 0);
        ui_popup_add("This cell's colour on top", CMD_SORT, 3, 0xFFFFFFFF, 0);
        break;
    case CMD_CLEAR:
        do_clear();
        break;
    case CMD_CLEARMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Contents", CMD_CLEARWHAT, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Formats", CMD_CLEARWHAT, 1, 0xFFFFFFFF, 0);
        ui_popup_add("Everything", CMD_CLEARWHAT, 2, 0xFFFFFFFF, 0);
        ui_popup_add("Comments", CMD_CLEARWHAT, 3, 0xFFFFFFFF, 0);
        break;
    case CMD_CLEARWHAT:
        clear_what(arg);
        break;
    case CMD_FILLDOWN:
        do_fill(1, 0);
        break;
    case CMD_FILLRIGHT:
        do_fill(0, 0);
        break;
    case CMD_FILLBACK:
        do_fill(arg, 1);
        break;
    case CMD_CHARTVALUES:
        if (sel_chart >= 0 && sel_chart < SH()->nchart) {
            ckpt();
            SH()->charts[sel_chart].values ^= 1;
            book_touch();
        }
        break;
    case CMD_CHART:
        do_chart(arg);
        break;
    case CMD_CSVMENU: {
        DIR *d = opendir(DOC_DIR);
        int n = 0;
        struct dirent *e;
        while (d && n < 100 && (e = readdir(d))) {
            const char *dot = strrchr(e->d_name, '.');
            if (e->d_name[0] != '.' && dot && !strcasecmp(dot, ".csv")) snprintf(csv_names[n++], 64, "%s", e->d_name);
        }
        if (d) closedir(d);
        qsort(csv_names, n, 64,
              (int (*)(const void *, const void *))strcasecmp); /* by name, not as the card has them */
        if (!n) {
            ui_toast("Put .csv files in the /WiiExcel folder.");
            break;
        }
        ui_popup_open(px_, py_);
        for (int i = 0; i < n; i++)
            ui_popup_add(csv_names[i], CMD_CSVFILE, i, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_CSVFILE: {
        char p[300];
        if (arg < 0 || arg >= 100) break;
        snprintf(p, sizeof p, DOC_DIR "/%s", csv_names[arg]);
        ckpt();
        if (csv_import(p, SH(), ar, ac) < 0) ui_toast("Could not read that file.");
        break;
    }
    case CMD_PICMENU:
        picture_menu();
        break;
    case CMD_PICTURE:
        insert_picture(arg);
        break;
    case CMD_ALTTEXT:
        if (sel_chart >= 0 && sel_chart < SH()->nchart)
            ui_osk("What the picture shows, for those who cannot see it", SH()->charts[sel_chart].alt, 0,
                   sizeof SH()->charts[0].alt - 1, on_osk_alt);
        break;
    case CMD_CROPMENU: {
        static const char *const how[5] = {"Trim the left", "Trim the top", "Trim the right", "Trim the bottom",
                                           "Show it all again"};
        ui_popup_open(px_, py_);
        for (int i = 0; i < 5; i++)
            ui_popup_add(how[i], CMD_CROP, i, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_CROP:
        if (sel_chart >= 0 && sel_chart < SH()->nchart && SH()->charts[sel_chart].type == CHART_PICTURE)
            crop_picture(&SH()->charts[sel_chart], arg);
        break;
    case CMD_FUNC: {
        char t[40];
        snprintf(t, sizeof t, "=%s(", func_names[arg]);
        start_edit(1, t);
        break;
    }
    case CMD_FUNCMENU:
        ui_popup_open(px_, py_);
        for (int i = 0; i < 16; i++)
            ui_popup_add(func_names[i], CMD_FUNC, i, 0xFFFFFFFF, 0);
        break;
    case CMD_ZOOM:
        set_zoom(arg / 100.0f);
        break;
    case CMD_ZOOMSEL: {
        float w = 0, h = 0;
        for (int c = cmin(); c <= cmax() && c < MAXC; c++)
            w += SH()->colw[c];
        for (int r = rmin(); r <= rmax() && r < MAXR; r++)
            h += SH()->rowh[r];
        if (w > 0 && h > 0) {
            set_zoom(fminf((grid_w() - 4) / w, (grid_h() - 4) / h));
            left_col = cmin(), top_row = rmin();
            want_visible = 0;
        }
        break;
    }
    case CMD_WATCH:
        watch_toggle();
        break;
    case CMD_DATATABLE:
        if (rmax() <= rmin() || cmax() <= cmin() || rmax() - rmin() > 500 || cmax() - cmin() > 20)
            ui_toast("Select values down the left and formulas along the top, with room between.");
        else
            ui_osk("Input cell (two: top row, side, as B1,B2)", "", 0, 24, on_osk_table);
        break;
    case CMD_TRACE:
        show_trace = !show_trace;
        ui_toast(show_trace ? "Blue: what this cell reads. Red: what reads it." : "Trace off.");
        break;
    case CMD_FORMULAS:
        show_formulas = !show_formulas;
        break;
    case CMD_GRID:
        SH()->no_grid = !SH()->no_grid;
        book_touch();
        break;
    case CMD_ZEROS:
        SH()->no_zero = !SH()->no_zero;
        book_touch();
        break;
    case CMD_TURNMENU: {
        static const char *const how[6] = {"Level",        "Slant up",       "Slant down",
                                           "Read upwards", "Read downwards", "Letters stacked"};
        static const int turn[6] = {0, 45, 135, 90, 180, 255};
        ui_popup_open(px_, py_);
        for (int i = 0; i < 6; i++)
            ui_popup_add(how[i], CMD_TURN, turn[i], 0xFFFFFFFF, 0);
        break;
    }
    case CMD_TURN:
        apply_style(st_turn, arg, 0);
        fit_turned();
        break;
    case CMD_PROTMENU:
        ui_popup_open(px_, py_);
        ui_popup_add(SH()->protect[0] ? "Unprotect sheet" : "Protect sheet", CMD_PROTECT, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Unlock these cells", CMD_PROTECT, 1, 0xFFFFFFFF, 0);
        ui_popup_add("Lock these cells", CMD_PROTECT, 2, 0xFFFFFFFF, 0);
        break;
    case CMD_PROTECT:
        if (arg) { /* matters only while the sheet is protected */
            apply_style(st_flag, arg == 1 ? S_OPEN : -S_OPEN, 0);
            ui_toast(arg == 1 ? "These cells can be typed in on a protected sheet." : "These cells are locked again.");
        } else if (!SH()->protect[0]) {
            ckpt();
            strcpy(SH()->protect, " sheet=\"1\" objects=\"1\" scenarios=\"1\"");
            book_touch();
            ui_toast("Protected. Excel stops edits to locked cells; here you are warned.");
        } else if (strstr(SH()->protect, "password=") || strstr(SH()->protect, "hashValue=")) {
            ui_toast("A password protects this sheet. Take it off in Excel.");
        } else {
            ckpt();
            SH()->protect[0] = 0;
            book_touch();
            ui_toast("The sheet is no longer protected.");
        }
        break;
    case CMD_GROUPMENU: {
        static const char *const what[8] = {"Group rows",         "Ungroup rows",      "Hide row detail",
                                            "Show row detail",    "Group columns",     "Ungroup columns",
                                            "Hide column detail", "Show column detail"};
        ui_popup_open(px_, py_);
        for (int i = 0; i < 8; i++)
            ui_popup_add(what[i], CMD_GROUP, i, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_GROUP:
        group_do(arg);
        break;
    case CMD_HEAD:
        SH()->no_head = !SH()->no_head;
        book_touch();
        break;
    case CMD_RIBBON:
        ribbon_open = !ribbon_open;
        break;
    case CMD_REPLACE:
        ui_osk("Find what", "", 0, 63, on_osk_replace);
        break;
    case CMD_REPLONE:
        if (arg || !repl_ready)
            ui_osk("Find what", repl_from, 0, 63, on_osk_one);
        else
            replace_one();
        break;
    case CMD_NAMEMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Name the selection...", CMD_NAMEDEF, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Create from headings", CMD_NAMEMAKE, 0, 0xFFFFFFFF, 0);
        if (name_of_selection() >= 0) ui_popup_add("Delete this name", CMD_NAMEDEL, 0, 0xFFFFFFFF, 0);
        for (int i = 0; i < B.nnames && i < 100; i++)
            ui_popup_add(B.names[i].name, CMD_NAMEGO, i, 0xFFFFFFFF, 0);
        break;
    case CMD_NAMEGO:
        if (arg >= 0 && arg < B.nnames) go_to(B.names[arg].name);
        break;
    case CMD_NAMEMAKE:
        names_from_selection();
        break;
    case CMD_NAMEDEF:
        ui_osk("Name for the selected cells", "", 0, 31, on_osk_namebox);
        break;
    case CMD_NAMEDEL:
        if (name_of_selection() >= 0) {
            ckpt();
            name_remove(name_of_selection());
            book_touch();
            ui_toast("Name deleted.");
        }
        break;
    case CMD_GOTO:
        ui_osk("Go to cell", "", 0, 31, on_osk_goto);
        break;
    case CMD_HELP:
        help_open = 1;
        help_page = 0;
        help_frame = ui.frame;
        break;
    case CMD_AUTOFIT:
        autofit();
        break;
    case CMD_PAINTER:
        if (painting)
            painting = 0;
        else
            brush_load();
        break;
    case CMD_PASTEFMT:
        paste_format();
        break;
    case CMD_PASTEMENU: {
        static const char *const ops[4] = {"Add", "Subtract", "Multiply", "Divide"};
        ui_popup_open(px_, py_);
        ui_popup_add("Values", CMD_PASTEVAL, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Formatting", CMD_PASTEFMT, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Transposed", CMD_TRANSPOSE, 0, 0xFFFFFFFF, 0);
        for (int i = 0; i < 4; i++)
            ui_popup_add(ops[i], CMD_PASTEOP, i, 0xFFFFFFFF, 0);
        ui_popup_add("Link", CMD_PASTELINK, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Column widths", CMD_PASTEWIDTHS, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Skip blanks", CMD_PASTESKIP, 0, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_PASTELINK:
    case CMD_PASTEWIDTHS:
        paste_from(cmd == CMD_PASTEWIDTHS);
        break;
    case CMD_PASTEOP:
        paste_op(arg);
        break;
    case CMD_PASTESKIP:
        if (clip.valid && clip.cut) /* moving cells takes their blanks with them */
            ui_toast("Copy the cells, rather than cutting them, to skip blanks.");
        else {
            skip_blanks = 1;
            do_paste();
            skip_blanks = 0;
        }
        break;
    case CMD_PASTEVAL:
        if (clip.valid) { /* the numbers and text, without their formulas */
            Sheet *sh = SH();
            ckpt();
            for (int i = 0; i < clip.nr; i++)
                for (int j = 0; j < clip.nc; j++) {
                    Cell *s = &clip.c[i * clip.nc + j];
                    if (ar + i >= MAXR || ac + j >= MAXC) continue;
                    char t[600];
                    if (s->isf) {
                        if (s->vt == V_STR && s->vs)
                            snprintf(t, sizeof t, "%s", s->vs);
                        else
                            snprintf(t, sizeof t, "%.15g", s->vn);
                    } else if ((s->type == V_STR || s->type == V_ERR) && s->text)
                        snprintf(t, sizeof t, "%s", s->text);
                    else if (s->type == V_BOOL)
                        snprintf(t, sizeof t, "%s", s->num != 0 ? "TRUE" : "FALSE");
                    else if (s->type == V_NUM)
                        snprintf(t, sizeof t, "%.15g", s->num);
                    else
                        t[0] = 0;
                    if (t[0]) sheet_set_input(sh, ar + i, ac + j, t);
                }
            book_touch();
        }
        break;
    case CMD_SHEETSTEP:
        for (int i = B.active + arg; i >= 0 && i < B.n; i += arg)
            if (!B.s[i]->hidden) {
                select_sheet(i);
                break;
            }
        break;
    case CMD_SELCOL:
        sr = 0;
        ar = MAXR - 1;
        break;
    case CMD_SELROW:
        sc = 0;
        ac = MAXC - 1;
        break;
    case CMD_AREAMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Set to selection", CMD_AREA, 1, 0xFFFFFFFF, 0);
        if (SH()->nparea) ui_popup_add("Clear print area", CMD_AREA, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Repeat these rows", CMD_AREA, 2, 0xFFFFFFFF, 0);
        if (SH()->ntrows) ui_popup_add("Stop repeating rows", CMD_AREA, 3, 0xFFFFFFFF, 0);
        ui_popup_add("Repeat these columns", CMD_AREA, 6, 0xFFFFFFFF, 0);
        if (SH()->ntcols) ui_popup_add("Stop repeating columns", CMD_AREA, 7, 0xFFFFFFFF, 0);
        ui_popup_add(SH()->turned == 0   ? "Pages: automatic"
                     : SH()->turned == 1 ? "Pages: portrait"
                                         : "Pages: landscape",
                     CMD_AREA, 4, 0xFFFFFFFF, 0);
        static char scaled[32];
        snprintf(scaled, sizeof scaled, "Scale: %d%%", SH()->pscale ? SH()->pscale : 100);
        ui_popup_add(SH()->fit ? "Scale: all columns on a page" : scaled, CMD_AREA, 5, 0xFFFFFFFF, 0);
        ui_popup_add(SH()->grid_print ? "Print gridlines: on" : "Print gridlines", CMD_AREA, 8, 0xFFFFFFFF, 0);
        ui_popup_add(SH()->note_print ? "Print comments: on" : "Print comments", CMD_AREA, 9, 0xFFFFFFFF, 0);
        ui_popup_add(SH()->head_print ? "Print headings: on" : "Print headings", CMD_AREA, 10, 0xFFFFFFFF, 0);
        ui_popup_add(SH()->centred ? "Centre on page: on" : "Centre on page", CMD_AREA, 11, 0xFFFFFFFF, 0);
        ui_popup_add(margins_name(SH()), CMD_AREA, 12, 0xFFFFFFFF, 0);
        ui_popup_add(paper_name(SH()->paper), CMD_AREA, 16, 0xFFFFFFFF, 0);
        ui_popup_add("Page header...", CMD_AREA, 13, 0xFFFFFFFF, 0);
        ui_popup_add("Page footer...", CMD_AREA, 14, 0xFFFFFFFF, 0);
        if (B.n > 1) ui_popup_add("Export all sheets as PDF", CMD_AREA, 17, 0xFFFFFFFF, 0);
        ui_popup_add(SH()->rbreak[ar] || SH()->cbreak[ac] ? "Remove page break" : "Insert page break", CMD_AREA, 15,
                     0xFFFFFFFF, 0);
        break;
    case CMD_AREA:
        if (arg == 17) { /* the same export, taking every sheet; nothing in the book changes */
            whole_book = 1;
            do_cmd(CMD_PDF, 0);
            whole_book = 0;
            break;
        }
        if (arg == 16) { /* A4, Letter, Legal, A3 */
            ckpt();
            u8 *pa = &SH()->paper;
            *pa = *pa == 1 ? 5 : *pa == 5 ? 8 : *pa == 8 ? 9 : 1;
            book_touch();
            ui_toast(paper_name(*pa));
            break;
        }
        if (arg == 15) { /* above and left of the current cell */
            ckpt();
            int had = SH()->rbreak[ar] || SH()->cbreak[ac];
            if (!had && !ar && !ac) {
                ui_toast("Pick a cell below or right of where the new page should start.");
                break;
            }
            SH()->rbreak[ar] = !had && ar;
            SH()->cbreak[ac] = !had && ac;
            book_touch();
            ui_toast(had ? "Page break removed" : "A new PDF page starts at this cell");
            break;
        }
        if (arg >= 13) { /* typed; nothing changes until it comes back */
            ui_osk(arg == 13 ? "Page header (&P page, &N pages, &A sheet, &D date)"
                             : "Page footer (&P page, &N pages, &A sheet, &D date)",
                   arg == 13 ? SH()->head : SH()->foot, 0, sizeof SH()->head - 1,
                   arg == 13 ? on_osk_head : on_osk_foot);
            break;
        }
        ckpt();
        if (arg == 12) { /* usual, then narrow, then wide */
            static const float narrow[4] = {0.25f, 0.25f, 0.75f, 0.75f}, wide[4] = {1, 1, 1, 1};
            float *m = SH()->marg;
            if (!m[0])
                memcpy(m, narrow, sizeof narrow);
            else if (!memcmp(m, narrow, sizeof narrow))
                memcpy(m, wide, sizeof wide);
            else
                memset(m, 0, sizeof SH()->marg);
            book_touch();
            ui_toast(margins_name(SH()));
            break;
        }
        if (arg == 11) {
            SH()->centred = !SH()->centred;
            book_touch();
            ui_toast(SH()->centred ? "PDF pages will be centred" : "PDF pages will start at the left");
            break;
        }
        if (arg == 10) {
            SH()->head_print = !SH()->head_print;
            book_touch();
            ui_toast(SH()->head_print ? "PDF pages will show row and column headings" : "No headings will be printed");
            break;
        }
        if (arg == 9) {
            SH()->note_print = !SH()->note_print;
            book_touch();
            ui_toast(SH()->note_print ? "PDF pages will end with the comments" : "Comments will not be printed");
            break;
        }
        if (arg == 8) {
            SH()->grid_print = !SH()->grid_print;
            book_touch();
            ui_toast(SH()->grid_print ? "PDF pages will show gridlines" : "PDF pages will not show gridlines");
            break;
        }
        if (arg >= 6) { /* the columns at the left of every page */
            SH()->tcol = cmin();
            SH()->ntcols = arg == 6 ? cmax() - cmin() + 1 : 0;
            book_touch();
            ui_toast(arg == 6 ? "These columns will start every PDF page" : "No columns are repeated now");
            break;
        }
        if (arg >= 4) { /* how the pages are made */
            if (arg == 4)
                SH()->turned = (SH()->turned + 1) % 3;
            else
                next_scale(SH());
            book_touch();
            static char said[48];
            if (arg == 4)
                snprintf(said, sizeof said, "%s",
                         SH()->turned == 0   ? "PDF pages stand as they best fit"
                         : SH()->turned == 1 ? "PDF pages will be portrait"
                                             : "PDF pages will be landscape");
            else if (SH()->fit)
                snprintf(said, sizeof said, "PDF pages will take every column");
            else
                snprintf(said, sizeof said, "PDF pages will print at %d%%", SH()->pscale ? SH()->pscale : 100);
            ui_toast(said);
            break;
        }
        if (arg >= 2) { /* the rows at the head of every page */
            SH()->trow = rmin();
            SH()->ntrows = arg == 2 ? rmax() - rmin() + 1 : 0;
            book_touch();
            ui_toast(arg == 2 ? "These rows will head every PDF page" : "No rows are repeated now");
            break;
        }
        SH()->nparea = arg;
        if (arg) SH()->parea[0] = (Merge){rmin(), cmin(), rmax(), cmax()};
        book_touch();
        ui_toast(arg ? "Export PDF will print this area" : "Export PDF will print the whole sheet");
        break;
    case CMD_PANES:
        if (FR || FC) { /* one split or frozen arrangement at a time: this takes it away */
            if (SH()->split) top_row = LR, left_col = LC;
            FR = FC = 0;
            SH()->split = 0, SH()->lead_r = SH()->lead_c = 0;
            want_visible = 1; /* back to the cell being worked on, wherever its pane had got to */
        } else if ((ar > top_row && ar - top_row < 40) || (ac > left_col && ac - left_col < 20)) {
            /* above and left of the active cell become the other panes, so nothing moves as it is split */
            SH()->split = 1;
            if (ar > top_row && ar - top_row < 40) SH()->lead_r = (u16)top_row, FR = (u8)(ar - top_row), top_row = ar;
            if (ac > left_col && ac - left_col < 20)
                SH()->lead_c = (u16)left_col, FC = (u8)(ac - left_col), left_col = ac;
        } else
            ui_toast("Pick a cell in the middle of what is shown, to split there.");
        break;
    case CMD_FREEZE:
        if (FR || FC) {
            FR = FC = 0;
            SH()->split = 0, SH()->lead_r = SH()->lead_c = 0;
            want_visible = 1; /* back to the cell being worked on, wherever its pane had got to */
        } else if ((ar || ac) && ar < 12 && ac < 8) {
            FR = ar;
            FC = ac;
            top_row = ar;
            left_col = ac;
        } else
            ui_toast("Pick a cell near the top left; what is above and left of it stays.");
        break;
    case CMD_RULEMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Repeated values", CMD_RULE, RULE_DUP, 0xFFFFFFFF, 0);
        ui_popup_add("Unique values", CMD_RULE, RULE_UNIQUE, 0xFFFFFFFF, 0);
        ui_popup_add("Above average", CMD_RULE, RULE_ABOVE, 0xFFFFFFFF, 0);
        ui_popup_add("Below average", CMD_RULE, RULE_BELOW, 0xFFFFFFFF, 0);
        ui_popup_add("Top 10", CMD_RULE, RULE_TOP, 0xFFFFFFFF, 0);
        ui_popup_add("Bottom 10", CMD_RULE, RULE_BOTTOM, 0xFFFFFFFF, 0);
        ui_popup_add("Blank cells", CMD_RULE, RULE_BLANK, 0xFFFFFFFF, 0);
        ui_popup_add("Equal to...", CMD_RULE, RULE_EQ, 0xFFFFFFFF, 0);
        ui_popup_add("Icon arrows", CMD_RULE, RULE_ICONS, 0xFFFFFFFF, 0);
        ui_popup_add("Traffic lights", CMD_RULE, RULE_ICONS + 100, 0xFFFFFFFF, 0);
        ui_popup_add("Text contains...", CMD_RULE, RULE_FORMULA + 100, 0xFFFFFFFF, 0);
        ui_popup_add("Formula...", CMD_RULE, RULE_FORMULA, 0xFFFFFFFF, 0);
        break;
    case CMD_RULE: {
        Sheet *sh = SH();
        const char *icons = arg == RULE_ICONS + 100 ? "3TrafficLights1|0|1;percent:0;percent:33;percent:67"
                                                    : "3Arrows|0|1;percent:0;percent:33;percent:67";
        if (arg == RULE_ICONS + 100) arg = RULE_ICONS;
        if (arg == RULE_FORMULA + 100) {
            ui_osk("Colour cells containing", "", 0, 30, on_osk_contains);
            break;
        }
        if (arg == RULE_FORMULA) {
            ui_osk("Colour where this is true (for the first cell)", "=", 0, 80, on_osk_formula);
            break;
        }
        if (arg == RULE_GT || arg == RULE_LT || arg == RULE_EQ) {
            rule_kind = (u8)arg;
            ui_osk(arg == RULE_GT   ? "Highlight cells greater than"
                   : arg == RULE_LT ? "Highlight cells less than"
                                    : "Highlight cells equal to",
                   "", 0, 24, on_osk_rule);
            break;
        }
        ckpt();
        if (arg < 0) { /* take away the ones touching the selection */
            int k = 0;
            for (int i = 0; i < sh->nrule; i++) {
                Rule *q = &sh->rules[i];
                if (q->r1 > rmax() || q->r2 < rmin() || q->c1 > cmax() || q->c2 < cmin()) sh->rules[k++] = *q;
            }
            sh->nrule = k;
        } else if (rmin() == rmax() && cmin() == cmax())
            ui_toast("Select the cells to colour first.");
        else if (sh->nrule >= MAXRULES)
            ui_toast("This sheet has all the rules it can hold.");
        else
            sh->rules[sh->nrule++] = (Rule){rmin(), cmin(), rmax(), cmax(), (u8)arg};
        if ((arg == RULE_TOP || arg == RULE_BOTTOM) && sh->nrule) sh->rules[sh->nrule - 1].val = 10;
        if (arg == RULE_ICONS && sh->nrule && sh->rules[sh->nrule - 1].type == RULE_ICONS)
            sh->rules[sh->nrule - 1].val = rule_formula_keep(icons);
        book_touch();
        break;
    }
    case CMD_FILTERMENU:
        filter_menu();
        break;
    case CMD_FILTER:
        filter_apply(arg);
        break;
    case CMD_SHEETMOVE:
        move_sheet(arg);
        break;
    case CMD_GOALSEEK:
        goal_r = ar;
        goal_c = ac;
        if (!SH()->cells[ar][ac] || !SH()->cells[ar][ac]->isf)
            ui_toast("Pick the cell with the formula first.");
        else
            ui_osk("Set this cell to", "", 0, 24, on_osk_goal);
        break;
    case CMD_COPYUP: /* what the cell above holds, ready to edit */
        if (ar > 0) {
            char t[600];
            cell_input_text(SH(), ar - 1, ac, t, sizeof t);
            start_edit(0, t);
        }
        break;
    case CMD_COPYVALUP: /* as above, but a formula's answer in place of the formula */
        if (ar > 0 && SH()->cells[ar - 1][ac]) {
            char t[600];
            if (SH()->cells[ar - 1][ac]->isf) {
                Val v = cell_value(SH(), ar - 1, ac);
                val_text(&v, NF_GENERAL, t, sizeof t);
            } else
                cell_input_text(SH(), ar - 1, ac, t, sizeof t);
            start_edit(0, t);
        }
        break;
    case CMD_REGION: { /* the block of filled cells around the active one */
        int r1, c1, r2, c2;
        current_region(&r1, &c1, &r2, &c2);
        sr = r1, sc = c1, ar = r2, ac = c2;
        sel_chart = -1;
        break;
    }
    case CMD_TIME: {
        time_t now = time(NULL);
        struct tm *tm = localtime(&now);
        char t[16] = "";
        if (tm) strftime(t, sizeof t, "%H:%M", tm);
        start_edit(1, t);
        break;
    }
    case CMD_HIDEMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Hide rows", CMD_HIDE, 1, 0xFFFFFFFF, 0);
        ui_popup_add("Hide columns", CMD_HIDE, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Unhide rows", CMD_UNHIDE, 1, 0xFFFFFFFF, 0);
        ui_popup_add("Unhide columns", CMD_UNHIDE, 0, 0xFFFFFFFF, 0);
        break;
    case CMD_HIDE:
        hide_rc(arg, 1);
        break;
    case CMD_UNHIDE:
        hide_rc(arg, 0);
        break;
    case CMD_TABMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("No colour", CMD_TABCOLOR, -1, 0xFFFFFFFF, 0);
        for (int i = 0; i < 8; i++)
            ui_popup_add(palette_names[i], CMD_TABCOLOR, i, palette[i], 0);
        break;
    case CMD_TABCOLOR:
        ckpt();
        /* the top byte marks that there is a colour at all, black included */
        SH()->tab = arg >= 0 && arg < 8 ? palette[arg] | 0x1000000 : 0;
        book_touch();
        break;
    case CMD_DUPSHEET:
        duplicate_sheet();
        break;
    case CMD_STYLEMENU:
        ui_popup_open(px_, py_);
        for (int i = 0; i < NPRESETS; i++)
            ui_popup_add(presets[i].name, CMD_PRESET, i, presets[i].fill ? presets[i].fill : 0xFFFFFF, 0);
        {
            const Cell *q = SH()->cells[ar][ac];
            int on = style_get(q ? q->style : 0).flags & S_SHRINK;
            ui_popup_add(on ? "Shrink to fit: on" : "Shrink to fit: off", CMD_SHRINK, 0, 0xFFFFFFFF, 0);
            ui_popup_add("Paste formatting", CMD_PASTEFMT, 0, 0xFFFFFFFF, 0);
            int struck = style_get(q ? q->style : 0).flags & S_STRIKE;
            ui_popup_add(struck ? "Strikethrough: on" : "Strikethrough: off", CMD_STRIKE, 0, 0xFFFFFFFF, 0);
            int twice = style_get(q ? q->style : 0).flags & S_DBLU;
            ui_popup_add(twice ? "Double underline: on" : "Double underline: off", CMD_DBLUNDER, 0, 0xFFFFFFFF, 0);
            int over = style_get(q ? q->style : 0).align == AL_ACROSS;
            ui_popup_add(over ? "Center across: on" : "Center across selection", CMD_ALIGN, over ? 0 : AL_ACROSS,
                         0xFFFFFFFF, 0);
        }
        ui_popup_add("Table, blue", CMD_ASTABLE, 0, 0x2F5496, 0);
        ui_popup_add("Table, green", CMD_ASTABLE, 1, 0x217346, 0);
        ui_popup_add("Table, orange", CMD_ASTABLE, 2, 0xC55A11, 0);
        break;
    case CMD_ASTABLE:
        format_table(arg);
        break;
    case CMD_DBLUNDER:
        apply_style(st_flag, 0, S_DBLU);
        break;
    case CMD_SHRINK:
        apply_style(st_flag, 0, S_SHRINK);
        break;
    case CMD_PRESET:
        apply_style(st_preset, arg, 0);
        break;
    case CMD_MERGE:
        merge_cells();
        break;
    case CMD_LIST: {
        const PickList *l = list_at(SH(), ar, ac);
        ui_osk("a,b,c or =A1:A5, or 1..10 (empty removes)", l ? l->items : "", 0, 127, on_osk_list);
        break;
    }
    case CMD_PICK:
        if (arg >= 0 && arg < 15) {
            ckpt();
            sheet_set_input(SH(), ar, ac, pick_items[arg]);
        }
        break;
    case CMD_NEXTNOTE: { /* the next commented cell along the rows, then on through the other sheets */
        for (int k = 0; k <= B.n; k++) {
            int i = (B.active + k) % B.n;
            const Sheet *s = B.s[i];
            long here = k ? -1 : (long)ar * MAXC + ac, best = -1;
            for (int j = 0; j < s->nnotes; j++) {
                long at = (long)s->notes[j].r * MAXC + s->notes[j].c;
                if (at > here && (best < 0 || at < best)) best = at;
            }
            if (best < 0 || s->hidden) continue;
            select_sheet(i);
            ar = sr = (int)(best / MAXC), ac = sc = (int)(best % MAXC);
            want_visible = 1;
            goto found_note;
        }
        ui_toast("There are no comments.");
    found_note:
        break;
    }
    case CMD_SPARKMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Line in the next cell", CMD_SPARK, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Columns in the next cell", CMD_SPARK, 1, 0xFFFFFFFF, 0);
        ui_popup_add("Remove sparklines", CMD_SPARK, 2, 0xFFFFFFFF, 0);
        break;
    case CMD_SPARK: {
        Sheet *sh = SH();
        int r1 = rmin(), r2 = rmax(), c1 = cmin(), c2 = cmax(), made = 0;
        if (arg == 2) {
            ckpt();
            if (!spark_remove(sh, r1, c1, r2, c2)) ui_toast("There are no sparklines in the selection.");
            break;
        }
        if (r2 > sh->maxr) r2 = sh->maxr; /* whole columns or rows stop where the sheet does */
        if (c2 > sh->maxc) c2 = sh->maxc;
        if (r2 < r1 || c2 < c1 || (r1 == r2 && c1 == c2)) {
            ui_toast("Select the numbers to chart, then choose a sparkline.");
            break;
        }
        ckpt();
        if (c1 == c2) { /* one column: its chart goes underneath */
            if (r2 + 1 < MAXR) made = spark_add(sh, r2 + 1, c1, r1, c1, r2, c2, arg);
        } else /* one for each row, to the right of it */
            for (int r = r1; r <= r2 && c2 + 1 < MAXC; r++)
                made += spark_add(sh, r, c2 + 1, r, c1, r, c2, arg);
        sheet_extent(sh);
        if (!made) ui_toast("There is no room for a sparkline there.");
        break;
    }
    case CMD_LINK: {
        const Link *q = link_at(ar, ac);
        if (q && q->url[0] == '#' && !arg) { /* a place in the workbook can be gone to */
            ui_popup_open(px_, py_);
            ui_popup_add("Go there", CMD_LINKGO, 0, 0xFFFFFFFF, 0);
            ui_popup_add("Edit address", CMD_LINK, 1, 0xFFFFFFFF, 0);
            break;
        }
        ui_osk(q ? "Address (empty to remove the link)" : "Address", q ? q->url : "https://", 0, sizeof q->url - 1,
               on_osk_link);
        break;
    }
    case CMD_LINKGO: {
        const Link *q = link_at(ar, ac);
        if (q && q->url[0] == '#') follow_link(q->url + 1);
        break;
    }
    case CMD_NOTE: {
        Note *q = note_at(ar, ac);
        ui_osk("Comment (empty to delete)", q ? q->text : "", OSK_FLAG_MULTILINE, sizeof((Note *)0)->text - 1,
               on_osk_note);
        break;
    }
    case CMD_FLASH:
        if (!sheet_flash_fill(SH(), ar, ac, 0)) {
            ui_toast("Type an example or two beside the data first.");
            break;
        }
        ckpt();
        sheet_flash_fill(SH(), ar, ac, 1);
        book_touch();
        break;
    case CMD_SERIES:
        fill_series();
        break;
    case CMD_SPLIT:
        split_columns();
        break;
    case CMD_DEDUPE:
        remove_duplicates();
        break;
    case CMD_TRANSPOSE:
        paste_transposed();
        break;
    case CMD_FINDMENU:
        ui_popup_open(px_, py_);
        ui_popup_add(find_case ? "Match case: on" : "Match case: off", CMD_FINDCASE, 0, 0xFFFFFFFF, 0);
        ui_popup_add(find_entire ? "Whole cell only: on" : "Whole cell only: off", CMD_FINDENTIRE, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Replace one at a time...", CMD_REPLONE, 1, 0xFFFFFFFF, 0);
        if (repl_ready) ui_popup_add("Replace this one (F4)", CMD_REPLONE, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Select data block", CMD_REGION, 0, 0xFFFFFFFF, 0);
        break;
    case CMD_FINDCASE:
        find_case = !find_case;
        ui_toast(find_case ? "Find now minds capitals." : "Find ignores capitals.");
        break;
    case CMD_FINDENTIRE:
        find_entire = !find_entire;
        ui_toast(find_entire ? "Find now takes whole cells only." : "Find takes parts of cells too.");
        break;
    case CMD_FIND:
        ui_osk("Find", find_s, 0, 63, on_osk_find);
        break;
    case CMD_SYMBOLMENU:
        ui_popup_open(px_, py_);
        for (int i = 0; i < NSYMBOLS; i++)
            ui_popup_add(symbol_name[i], CMD_SYMBOL, symbol_cp[i], 0xFFFFFFFF, 0);
        break;
    case CMD_SYMBOL: { /* typed into the cell being edited, or onto the end of the chosen one */
        char t[4];
        symbol_utf8(arg, t);
        if (!editing) {
            char now[600];
            cell_input_text(SH(), ar, ac, now, sizeof now);
            start_edit(1, now);
        }
        size_t n = strlen(ebuf), m = strlen(t);
        if (n + m < sizeof ebuf) {
            memmove(ebuf + ecur + m, ebuf + ecur, n - ecur + 1);
            memcpy(ebuf + ecur, t, m);
            ecur += (int)m;
        }
        break;
    }
    case CMD_TODAY:
        start_edit(1, "=TODAY()");
        break;
    case CMD_UPDATE:
        ui_update_check(UPD_OWNER, UPD_REPO, APP_VERSION);
        backstage = 0;
        break;
    case CMD_ABOUT:
        bs_page = 0;
        backstage = 1;
        break;
    case CMD_ADDSHEET:
        if (B.n < MAXSHEETS) {
            ckpt();
            char n[32];
            snprintf(n, sizeof n, "Sheet%d", B.n + 1);
            book_add_sheet(n);
            sview[B.active].top = top_row;
            sview[B.active].left = left_col;
            sview[B.active].ar = ar;
            sview[B.active].ac = ac;
            B.active = B.n - 1;
            ar = ac = sr = sc = top_row = left_col = 0;
            sel_chart = -1;
            editing = 0;
            book_touch();
        }
        break;
    case CMD_SHEETMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Rename", CMD_RENAME, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Duplicate Sheet", CMD_DUPSHEET, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Tab Colour...", CMD_TABMENU, 0, 0xFFFFFFFF, 0);
        if (B.active > 0) ui_popup_add("Move Left", CMD_SHEETMOVE, -1, 0xFFFFFFFF, 0);
        if (B.active < B.n - 1) ui_popup_add("Move Right", CMD_SHEETMOVE, 1, 0xFFFFFFFF, 0);
        if (B.n > 1) ui_popup_add("Delete Sheet", CMD_DELSHEET, 0, 0xFFFFFFFF, 0);
        {
            int shown = 0;
            for (int i = 0; i < B.n; i++)
                shown += !B.s[i]->hidden;
            if (shown > 1) ui_popup_add("Hide Sheet", CMD_HIDESHEET, 0, 0xFFFFFFFF, 0);
            if (shown < B.n) ui_popup_add("Unhide All Sheets", CMD_UNHIDESHEETS, 0, 0xFFFFFFFF, 0);
        }
        break;
    case CMD_HIDESHEET:
        ckpt();
        SH()->hidden = 1; /* the tab row moves on to one that shows */
        book_touch();
        break;
    case CMD_UNHIDESHEETS:
        ckpt();
        for (int i = 0; i < B.n; i++)
            B.s[i]->hidden = 0;
        book_touch();
        break;
    case CMD_RENAME: {
        extern void rename_sheet_osk(void);
        rename_sheet_osk();
        break;
    }
    case CMD_DELSHEET:
        if (B.n > 1) {
            ckpt();
            /* rebuild book without this sheet via snapshot semantics */
            int dead_idx = B.active;
            Sheet *dead = B.s[dead_idx];
            for (int i = dead_idx; i < B.n - 1; i++) {
                B.s[i] = B.s[i + 1];
                sview[i] = sview[i + 1];
            }
            B.n--;
            B.s[B.n] = NULL;
            names_sheet_removed(dead_idx);
            for (int s = 0; s < B.n; s++) {
                Sheet *sh = B.s[s];
                for (int k = sh->nchart - 1; k >= 0; k--) {
                    if (sh->charts[k].sheet == dead_idx) {
                        for (int m = k; m < sh->nchart - 1; m++)
                            sh->charts[m] = sh->charts[m + 1];
                        sh->nchart--;
                    } else if (sh->charts[k].sheet > dead_idx) {
                        sh->charts[k].sheet--;
                    }
                }
            }
            /* free the removed sheet's cells */
            for (int r = 0; r < MAXR; r++)
                for (int c = 0; c < MAXC; c++)
                    if (dead->cells[r][c]) {
                        free(dead->cells[r][c]->text);
                        free(dead->cells[r][c]->vs);
                        free(dead->cells[r][c]);
                    }
            free(dead);
            if (B.active >= B.n) B.active = B.n - 1;
            ar = ac = sr = sc = top_row = left_col = 0;
            sel_chart = -1;
            drag = D_NONE;
            editing = 0;
            book_touch();
        }
        break;
    }
}

static void on_osk_rename(const char *t)
{
    if (!*t) return;
    ckpt();
    for (int i = 0; i < nwatch; i++) /* watched cells of this sheet go by its new name */
        if (!strcmp(watched[i].sheet, SH()->name)) snprintf(watched[i].sheet, sizeof watched[i].sheet, "%s", t);
    snprintf(SH()->name, sizeof SH()->name, "%s", t);
    book_touch();
}
void rename_sheet_osk(void)
{
    ui_osk("Sheet name", SH()->name, OSK_FLAG_REQUIRE_TEXT, 31, on_osk_rename);
}

/* ------------------------------------------------------------ ribbon */
static int cur_flag(int f)
{
    Cell *x = sheet_cell(SH(), ar, ac, 0);
    return (style_get(x ? x->style : 0).flags & f) != 0;
}
static CStyle cur_style(void)
{
    Cell *x = sheet_cell(SH(), ar, ac, 0);
    return style_get(x ? x->style : 0);
}

static void ribbon_draw(void)
{
    ui_ribbon_bg();
    static RibScroll rib;
    int took;
    float y = TITLE_H + TAB_H + 4, x0;
    float x = 5 - ribscroll_begin(&rib, cur_tab, TITLE_H + TAB_H, RIB_H, ui.mx, ui.my, ui.cursor_on && ui.click, &took);
    if (took) ui_consume();
    CStyle cs = cur_style();
    if (cur_tab == TAB_HOME) {
        x0 = x;
        if (ui_btn(x, y, 38, 54, NULL, 0, 11, 0, 1)) do_cmd(CMD_PASTE, 0);
        gfx_rect(x + 10, y + 7, 18, 22, RGB(190, 150, 90));
        gfx_rect(x + 13, y + 11, 12, 16, C_WHITE);
        gfx_rect(x + 14, y + 5, 10, 5, RGB(120, 120, 120));
        gfx_text(0, 11, "Paste", ui_cx(0, 11, "Paste", x, 38), y + 48, C_TEXT);
        if (ui_btn(x + 40, y, 42, 13, "Cut", 0, 10, 0, 1)) do_cmd(CMD_CUT, 0);
        if (ui_btn(x + 40, y + 14, 42, 13, "Copy", 0, 10, 0, 1)) do_cmd(CMD_COPY, 0);
        if (ui_btn(x + 40, y + 28, 42, 13, "Undo", 0, 10, 0, nu > 0)) do_cmd(CMD_UNDO, 0);
        if (ui_btn(x + 40, y + 42, 42, 13, "Painter", 0, 10, painting, 1)) do_cmd(CMD_PAINTER, 0);
        x += 86;
        ui_group_label(x0, x - x0, "Clipboard");
        ui_vsep(x, y, 62);
        x += 4;

        x0 = x;
        if (ui_btn(x, y, 24, 24, "B", FACE(0, 1, 0), 14, cs.flags & S_B, 1)) do_cmd(CMD_BOLD, 0);
        if (ui_btn(x + 26, y, 24, 24, "I", FACE(0, 0, 1), 14, cs.flags & S_I, 1)) do_cmd(CMD_ITALIC, 0);
        if (ui_btn(x + 52, y, 24, 24, "U", 0, 14, cs.flags & S_U, 1)) do_cmd(CMD_UL, 0);
        gfx_line(x + 58, y + 20, x + 69, y + 20, C_TEXT);
        if (ui_btn(x + 78, y, 24, 24, NULL, 0, 12, cs.border, 1)) {
            px_ = x + 78;
            py_ = y + 24;
            do_cmd(CMD_BORDER, 0);
        }
        gfx_frame(x + 84, y + 6, 12, 12, C_TEXT);
        gfx_line(x + 90, y + 6, x + 90, y + 18, C_TEXT);
        gfx_line(x + 84, y + 12, x + 96, y + 12, C_TEXT);
        float y2 = y + 28;
        if (ui_btn(x, y2, 50, 24, NULL, 0, 12, 0, 1)) {
            px_ = x;
            py_ = y2 + 24;
            do_cmd(CMD_FILLMENU, 0);
        }
        gfx_rect(x + 8, y2 + 5, 14, 10, cs.hasfill ? ((cs.fill << 8) | 255) : RGB(255, 255, 0));
        gfx_frame(x + 8, y2 + 5, 14, 10, RGB(120, 120, 120));
        gfx_text(0, 10, "Fill", x + 26, y2 + 16, C_TEXT);
        if (ui_btn(x + 52, y2, 50, 24, NULL, 0, 12, 0, 1)) {
            px_ = x + 52;
            py_ = y2 + 24;
            do_cmd(CMD_COLORMENU, 0);
        }
        gfx_text(0, 14, "A", x + 60, y2 + 15, C_TEXT);
        gfx_rect(x + 58, y2 + 18, 14, 3, cs.color ? ((cs.color << 8) | 255) : RGB(255, 0, 0));
        gfx_text(0, 10, "Color", x + 74, y2 + 16, C_TEXT);
        if (ui_btn(x + 104, y, 28, 24, "A+", 0, 12, 0, 1)) do_cmd(CMD_TEXTSIZE, 1);
        if (ui_btn(x + 104, y2, 28, 24, "A-", 0, 12, 0, 1)) do_cmd(CMD_TEXTSIZE, -1);
        x += 136;
        ui_group_label(x0, x - x0, "Font");
        ui_vsep(x, y, 62);
        x += 4;

        x0 = x;
        static const char *al[3] = {"L", "C", "R"};
        for (int i = 0; i < 3; i++) {
            if (ui_btn(x + i * 26, y, 24, 24, NULL, 0, 12, cs.align == i + 1, 1))
                do_cmd(CMD_ALIGN, cs.align == i + 1 ? 0 : i + 1);
            for (int k = 0; k < 4; k++) {
                float lw = (k % 2) ? 9 : 15, lx = i == 0   ? x + i * 26 + 5
                                                  : i == 1 ? x + i * 26 + 12 - lw / 2
                                                           : x + i * 26 + 19 - lw;
                gfx_rect(lx, y + 5 + k * 4, lw, 2, C_TEXT);
            }
        }
        (void)al;
        if (ui_btn(x, y + 28, 40, 24, "Wrap", 0, 10, cs.flags & S_WRAP, 1)) do_cmd(CMD_WRAP, 0);
        if (ui_btn(x + 41, y + 28, 40, 24, "Merge", 0, 10, merge_at(ar, ac) != NULL, 1)) do_cmd(CMD_MERGE, 0);
        if (ui_btn(x + 84, y + 28, 22, 24, "<", 0, 11, 0, cs.indent > 0)) do_cmd(CMD_INDENT, -1);
        if (ui_btn(x + 108, y + 28, 22, 24, ">", 0, 11, cs.indent > 0, 1)) do_cmd(CMD_INDENT, 1);
        if (ui_btn(x + 84, y, 46, 24,
                   cs.valign == 1   ? "Top"
                   : cs.valign == 2 ? "Middle"
                                    : "Bottom",
                   0, 10, cs.valign != 0, 1))
            do_cmd(CMD_VALIGN, 0);
        if (ui_btn(x + 134, y, 46, 24, "Angle v", 0, 10, cs.turn != 0, 1)) {
            px_ = x + 134;
            py_ = y + 24;
            do_cmd(CMD_TURNMENU, 0);
        }
        x += 182;
        ui_group_label(x0, x - x0, "Alignment");
        ui_vsep(x, y, 62);
        x += 4;

        x0 = x;
        if (ui_btn(x, y, 132, 22, cs.code ? "Custom" : nf_names[cs.numfmt], 0, 11, 0, 1)) {
            px_ = x;
            py_ = y + 22;
            do_cmd(CMD_NUMMENU, 0);
        }
        gfx_rect(x + 122, y + 9, 5, 3, C_TEXT);
        if (ui_btn(x, y + 28, 24, 24, "$", 0, 13, 0, 1)) do_cmd(CMD_NUMFMT, NF_CURRENCY);
        if (ui_btn(x + 26, y + 28, 24, 24, "%", 0, 13, 0, 1)) do_cmd(CMD_NUMFMT, NF_PERCENT0);
        if (ui_btn(x + 52, y + 28, 24, 24, ",", 0, 14, 0, 1)) do_cmd(CMD_NUMFMT, NF_THOUSANDS);
        if (ui_btn(x + 78, y + 28, 26, 24, ".0+", 0, 10, 0, 1)) do_cmd(CMD_DEC, 1);
        if (ui_btn(x + 106, y + 28, 26, 24, ".0-", 0, 10, 0, 1)) do_cmd(CMD_DEC, -1);
        x += 136;
        ui_group_label(x0, x - x0, "Number");
        ui_vsep(x, y, 62);
        x += 4;

        x0 = x;
        if (ui_btn(x, y, 58, 18, "Insert v", 0, 10, 0, 1)) {
            px_ = x;
            py_ = y + 18;
            do_cmd(CMD_INSMENU, 0);
        }
        if (ui_btn(x, y + 19, 58, 18, "Delete v", 0, 10, 0, 1)) {
            px_ = x;
            py_ = y + 37;
            do_cmd(CMD_DELMENU, 0);
        }
        if (ui_btn(x, y + 38, 58, 18, "Hide v", 0, 10, 0, 1)) {
            px_ = x;
            py_ = y + 56;
            do_cmd(CMD_HIDEMENU, 0);
        }
        x += 62;
        ui_group_label(x0, x - x0, "Cells");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 56, 52, "Styles v", 0, 11, 0, 1)) {
            px_ = x;
            py_ = y + 52;
            do_cmd(CMD_STYLEMENU, 0);
        }
        x += 60;
        ui_group_label(x0, x - x0, "Styles");
        ui_vsep(x, y, 62);
        x += 4;

        x0 = x;
        if (ui_btn(x, y, 56, 24, "AutoSum", 0, 10, 0, 1)) do_cmd(CMD_AUTOSUM, 0);
        if (ui_btn(x, y + 28, 56, 24, "Sort v", 0, 10, 0, 1)) {
            px_ = x;
            py_ = y + 52;
            do_cmd(CMD_SORTMENU, 0);
        }
        if (ui_btn(x + 58, y, 40, 24, "Clear", 0, 10, 0, 1)) {
            px_ = x + 58;
            py_ = y + 24;
            do_cmd(CMD_CLEARMENU, 0);
        }
        x += 100;
        ui_group_label(x0, x - x0, "Editing");
    } else if (cur_tab == TAB_INSERT) {
        x0 = x;
        int charted = sel_chart >= 0 && sel_chart < SH()->nchart && SH()->charts[sel_chart].type != CHART_PICTURE;
        if (ui_btn(x + 216, y, 50, 56, "Values", 0, 11, charted && SH()->charts[sel_chart].values, charted))
            do_cmd(CMD_CHARTVALUES, 0);
        static const char *more[4] = {"Bar", "Area", "Ring", "XY"};
        for (int i = 0; i < 4; i++)
            if (ui_btn(x + 170, y + i * 15, 44, 14, more[i], 0, 10, 0, 1)) do_cmd(CMD_CHART, 3 + i);
        static const char *cn[3] = {"Column", "Line", "Pie"};
        for (int i = 0; i < 3; i++) {
            float bx = x + i * 56;
            if (ui_btn(bx, y, 54, 56, NULL, 0, 11, 0, 1)) do_cmd(CMD_CHART, i);
            if (i == 0) {
                gfx_rect(bx + 12, y + 20, 7, 14, RGB(68, 114, 196));
                gfx_rect(bx + 22, y + 10, 7, 24, RGB(237, 125, 49));
                gfx_rect(bx + 32, y + 15, 7, 19, RGB(165, 165, 165));
            } else if (i == 1) {
                gfx_line(bx + 10, y + 32, bx + 20, y + 16, RGB(68, 114, 196));
                gfx_line(bx + 20, y + 16, bx + 30, y + 26, RGB(68, 114, 196));
                gfx_line(bx + 30, y + 26, bx + 42, y + 8, RGB(68, 114, 196));
            } else {
                icon_pie(bx + 27, y + 21, 15);
            }
            gfx_text(0, 11, cn[i], ui_cx(0, 11, cn[i], bx, 54), y + 50, C_TEXT);
        }
        x += 268; /* past Values, which only a chart can use */
        if (ui_btn(x, y, 50, 56, "Picture", 0, 11, 0, 1)) {
            px_ = x;
            py_ = y + 56;
            do_cmd(CMD_PICMENU, 0);
        }
        x += 52;
        ui_group_label(x0, x - x0, "Charts");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 56, 56, "Spark v", 0, 11, spark_at(SH(), ar, ac) != NULL, 1)) {
            px_ = x;
            py_ = y + 58;
            do_cmd(CMD_SPARKMENU, 0);
        }
        x += 60;
        ui_group_label(x0, x - x0, "Sparkline");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 96, 24, "Insert Row", 0, 11, 0, 1)) do_cmd(CMD_INSERT, 1);
        if (ui_btn(x, y + 28, 96, 24, "Insert Column", 0, 11, 0, 1)) do_cmd(CMD_INSERT, 0);
        x += 100;
        ui_group_label(x0, x - x0, "Cells");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 64, 25, "Today", 0, 11, 0, 1)) do_cmd(CMD_TODAY, 0);
        if (ui_btn(x, y + 27, 64, 25, "Time now", 0, 11, 0, 1)) do_cmd(CMD_TIME, 0);
        x += 68;
        ui_group_label(x0, x - x0, "Date");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 64, 25, "Symbol v", 0, 11, 0, 1)) {
            px_ = x;
            py_ = y + 25;
            do_cmd(CMD_SYMBOLMENU, 0);
        }
        if (ui_btn(x, y + 27, 64, 25, "Link", 0, 11, link_at(ar, ac) != NULL, 1)) {
            px_ = x;
            py_ = y + 52;
            do_cmd(CMD_LINK, 0);
        }
        x += 68;
        ui_group_label(x0, x - x0, "Text");
    } else if (cur_tab == TAB_FORMULAS) {
        x0 = x;
        if (ui_btn(x, y, 56, 34, "AutoSum", 0, 11, 0, 1)) do_cmd(CMD_AUTOSUM, 0);
        if (ui_btn(x, y + 36, 56, 16, "More v", 0, 10, 0, 1)) {
            px_ = x;
            py_ = y + 52;
            do_cmd(CMD_AUTOMENU, 0);
        }
        x += 60;
        ui_group_label(x0, x - x0, "Sum");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        for (int i = 0; i < 8; i++)
            if (ui_btn(x + (i % 4) * 66, y + (i / 4) * 28, 64, 26, func_names[i], 0, 11, 0, 1)) do_cmd(CMD_FUNC, i);
        if (ui_btn(x + 4 * 66 + 2, y, 70, 26, "More v", 0, 11, 0, 1)) {
            px_ = x + 4 * 66;
            py_ = y + 26;
            do_cmd(CMD_FUNCMENU, 0);
        }
        x += 4 * 66 + 74;
        ui_group_label(x0, x - x0, "Function Library");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 66, 52, "Goal Seek", 0, 11, 0, 1)) do_cmd(CMD_GOALSEEK, 0);
        if (ui_btn(x + 74, y + 28, 60, 24, "Calculate", 0, 11, 0, 1)) do_cmd(CMD_CALC, 0);
        if (ui_btn(x + 74, y, 60, 24, "Names v", 0, 11, 0, 1)) {
            px_ = x + 74;
            py_ = y + 52;
            do_cmd(CMD_NAMEMENU, 0);
        }
        if (ui_btn(x + 138, y, 56, 24, "Spill Out", 0, 11, 0, 1)) do_cmd(CMD_SPILL, 0);
        if (ui_btn(x + 138, y + 28, 56, 24, "Trace", 0, 11, show_trace, 1)) do_cmd(CMD_TRACE, 0);
        if (ui_btn(x + 198, y, 52, 24, "Iterate", 0, 11, B.iterate != 0, 1)) do_cmd(CMD_ITERATE, 0);
        if (ui_btn(x + 198, y + 28, 52, 24, "Watch", 0, 11, nwatch > 0, 1)) do_cmd(CMD_WATCH, 0);
        if (ui_btn(x + 254, y, 68, 52, "Data Table", 0, 11, 0, 1)) do_cmd(CMD_DATATABLE, 0);
        x += 326;
        ui_group_label(x0, x - x0, "What-If");
    } else if (cur_tab == TAB_DATA) {
        x0 = x;
        if (ui_btn(x, y, 80, 24, "Sort A to Z", 0, 11, 0, 1)) do_cmd(CMD_SORT, 0);
        if (ui_btn(x, y + 28, 80, 24, "Sort Z to A", 0, 11, 0, 1)) do_cmd(CMD_SORT, 1);
        x += 84;
        ui_group_label(x0, x - x0, "Sort");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 52, 52, "Filter v", 0, 11, 0, 1)) {
            px_ = x;
            py_ = y + 52;
            do_cmd(CMD_FILTERMENU, 0);
        }
        x += 56;
        ui_group_label(x0, x - x0, "Filter");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 39, 24, "Down", 0, 10, 0, 1)) do_cmd(CMD_FILLDOWN, 0);
        if (ui_btn(x + 41, y, 39, 24, "Right", 0, 10, 0, 1)) do_cmd(CMD_FILLRIGHT, 0);
        if (ui_btn(x, y + 28, 39, 24, "Up", 0, 10, 0, 1)) do_cmd(CMD_FILLBACK, 1);
        if (ui_btn(x + 41, y + 28, 39, 24, "Left", 0, 10, 0, 1)) do_cmd(CMD_FILLBACK, 0);
        x += 84;
        ui_group_label(x0, x - x0, "Fill");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 80, 18, "Clear Cells", 0, 10, 0, 1)) do_cmd(CMD_CLEAR, 0);
        if (ui_btn(x, y + 19, 80, 18, "Trim Spaces", 0, 10, 0, 1)) do_cmd(CMD_TRIM, 0);
        if (ui_btn(x, y + 38, 80, 18, "Subtotal", 0, 10, 0, 1)) do_cmd(CMD_SUBTOTAL, 0);
        x += 84;
        ui_group_label(x0, x - x0, "Clear");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 66, 52, "Summary", 0, 11, 0, 1)) do_cmd(CMD_SUMMARY, 0);
        if (ui_btn(x + 68, y, 56, 52, "Group v", 0, 11, 0, 1)) {
            px_ = x + 68;
            py_ = y + 52;
            do_cmd(CMD_GROUPMENU, 0);
        }
        x += 128;
        ui_group_label(x0, x - x0, "Analyze");
        ui_vsep(x, y, 62);
        x += 6;
        x0 = x;
        if (ui_btn(x, y, 118, 18, "Fill Series", 0, 10, 0, 1)) do_cmd(CMD_SERIES, 0);
        if (ui_btn(x, y + 19, 118, 18, "Remove Duplicates", 0, 10, 0, 1)) do_cmd(CMD_DEDUPE, 0);
        if (ui_btn(x + 119, y, 42, 18, "Split", 0, 10, 0, 1)) do_cmd(CMD_SPLIT, 0);
        if (ui_btn(x + 119, y + 19, 42, 18, "List", 0, 10, list_at(SH(), ar, ac) != NULL, 1)) do_cmd(CMD_LIST, 0);
        if (ui_btn(x + 119, y + 38, 42, 18, "Flash", 0, 10, 0, 1)) do_cmd(CMD_FLASH, 0);
        if (ui_btn(x, y + 38, 118, 18, "Paste Special v", 0, 10, 0, 1)) {
            px_ = x;
            py_ = y + 56;
            do_cmd(CMD_PASTEMENU, 0);
        }
        x += 165;
        ui_group_label(x0, x - x0, "Data Tools");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 80, 18, "Data Bars", 0, 10, 0, 1)) do_cmd(CMD_RULE, RULE_BAR);
        if (ui_btn(x, y + 19, 80, 18, "Colour Scale", 0, 10, 0, 1)) do_cmd(CMD_RULE, RULE_SCALE);
        if (ui_btn(x, y + 38, 80, 18, "Clear Colours", 0, 10, 0, 1)) do_cmd(CMD_RULE, -1);
        if (ui_btn(x + 82, y, 62, 18, "Over...", 0, 10, 0, 1)) do_cmd(CMD_RULE, RULE_GT);
        if (ui_btn(x + 82, y + 19, 62, 18, "Under...", 0, 10, 0, 1)) do_cmd(CMD_RULE, RULE_LT);
        if (ui_btn(x + 82, y + 38, 62, 18, "More v", 0, 10, 0, 1)) {
            px_ = x + 82;
            py_ = y + 56;
            do_cmd(CMD_RULEMENU, 0);
        }
        x += 148;
        ui_group_label(x0, x - x0, "Conditional");
        ui_vsep(x, y, 62);
        x += 4;
        if (ui_btn(x, y, 66, 18, "Comment", 0, 10, note_at(ar, ac) != NULL, 1)) do_cmd(CMD_NOTE, 0);
        if (ui_btn(x, y + 19, 66, 18, "Next note", 0, 10, 0, 1)) do_cmd(CMD_NEXTNOTE, 0);
        if (ui_btn(x, y + 38, 66, 18, "Import CSV", 0, 10, 0, 1)) {
            px_ = x;
            py_ = y + 52;
            do_cmd(CMD_CSVMENU, 0);
        }
        x += 68;
    } else if (cur_tab == TAB_VIEW) {
        x0 = x;
        static const int zs[] = {50, 75, 100, 125, 150, 200};
        for (int i = 0; i < 6; i++) {
            char b[8];
            snprintf(b, sizeof b, "%d%%", zs[i]);
            if (ui_btn(x + (i % 3) * 52, y + (i / 3) * 28, 50, 26, b, 0, 11, fabsf(zoom - zs[i] / 100.f) < 0.01f, 1))
                do_cmd(CMD_ZOOM, zs[i]);
        }
        if (ui_btn(x + 158, y, 62, 54, "Selection", 0, 10, 0, 1)) do_cmd(CMD_ZOOMSEL, 0);
        x += 224;
        ui_group_label(x0, x - x0, "Zoom");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 90, 18, "Gridlines", 0, 10, show_grid, 1)) do_cmd(CMD_GRID, 0);
        if (ui_btn(x + 92, y, 62, 18, "Formulas", 0, 10, show_formulas, 1)) do_cmd(CMD_FORMULAS, 0);
        if (ui_btn(x, y + 19, 90, 18, "Headings", 0, 10, show_head, 1)) do_cmd(CMD_HEAD, 0);
        if (ui_btn(x, y + 38, 90, 18, "Freeze Panes", 0, 10, (FR || FC) && !SH()->split, 1)) do_cmd(CMD_FREEZE, 0);
        if (ui_btn(x + 92, y + 38, 62, 18, "Zeros", 0, 10, !SH()->no_zero, 1)) do_cmd(CMD_ZEROS, 0);
        if (ui_btn(x + 92, y + 19, 62, 18, "Print Area", 0, 10, SH()->nparea, 1)) {
            px_ = x + 92;
            py_ = y + 37;
            do_cmd(CMD_AREAMENU, 0);
        }
        x += 158;
        ui_group_label(x0, x - x0, "Show");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 100, 18, "Collapse Ribbon", 0, 10, 0, 1)) do_cmd(CMD_RIBBON, 0);
        if (ui_btn(x, y + 38, 100, 18, "Split", 0, 10, SH()->split, 1)) do_cmd(CMD_PANES, 0);
        if (ui_btn(x, y + 19, 100, 18, "Protect v", 0, 10, SH()->protect[0] != 0, 1)) {
            px_ = x;
            py_ = y + 37;
            do_cmd(CMD_PROTMENU, 0);
        }
        x += 104;
        ui_group_label(x0, x - x0, "Window");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 76, 25, "Spelling", 0, 11, 0, 1)) do_cmd(CMD_SPELL, 0);
        if (ui_btn(x, y + 27, 76, 25, "AutoCorrect", 0, 10, autocorrect, 1)) do_cmd(CMD_AUTOCORR, 0);
        x += 80;
        ui_group_label(x0, x - x0, "Proofing");
        /* here, where there is room: at the end of the Data tab these were past the edge of the screen */
        ui_vsep(x, y, 62);
        x += 6;
        x0 = x;
        if (ui_btn(x, y, 56, 37, NULL, 0, 11, 0, 1)) do_cmd(CMD_FIND, 0);
        icon_find(x + 17, y + 3, RGB(80, 80, 80));
        gfx_text(0, 11, "Find", ui_cx(0, 11, "Find", x, 56), y + 33, C_TEXT);
        if (ui_btn(x, y + 38, 56, 18, "Options v", 0, 10, find_case || find_entire, 1)) {
            px_ = x;
            py_ = y + 56;
            do_cmd(CMD_FINDMENU, 0);
        }
        if (ui_btn(x + 58, y, 70, 18, "Replace", 0, 10, 0, 1)) do_cmd(CMD_REPLACE, 0);
        if (ui_btn(x + 58, y + 19, 70, 18, "Go to", 0, 10, 0, 1)) do_cmd(CMD_GOTO, 0);
        if (ui_btn(x + 58, y + 38, 70, 18, "Fit width", 0, 10, 0, 1)) do_cmd(CMD_AUTOFIT, 0);
        x += 132;
        ui_group_label(x0, x - x0, "Find");
    }
    ribscroll_end(&rib, x, TITLE_H + TAB_H, RIB_H);
}

/* ------------------------------------------------------------ charts */
static const u32 series_col[6] = {0x4472C4FF, 0xED7D31FF, 0xA5A5A5FF, 0xFFC000FF, 0x5B9BD5FF, 0x70AD47FF};

static double nice_max(double v)
{
    if (v <= 0) return 1;
    double e = pow(10, floor(log10(v))), f = v / e;
    double n = f <= 1 ? 1 : f <= 2 ? 2 : f <= 5 ? 5 : 10;
    return n * e;
}

/* a chart's number, centred over (cx, above) */
static void chart_label(double v, float cx, float above)
{
    char t[24];
    snprintf(t, sizeof t, v == floor(v) && fabs(v) < 1e9 ? "%.0f" : "%.4g", v);
    gfx_text(0, 9, t, cx - gfx_text_w(0, 9, t) / 2, above - 2, RGB(30, 30, 30));
}

static void draw_chart(Chart *ch, float x, float y, float w, float h, int selected)
{
    if (ch->type == CHART_PICTURE) {
        long n = 0;
        const u8 *data = book_pic(ch->r1, &n);
        if (!data || !image_draw_cropped(data, n, x, y, w, h, 0, ch->crop)) gfx_rect(x, y, w, h, RGB(217, 217, 217));
        if (selected) {
            gfx_frame(x, y, w, h, C_GREEN);
            gfx_rect(x + w - 6, y + h - 6, 6, 6, C_GREEN);
        }
        return;
    }
    if (ch->sheet < 0 || ch->sheet >= B.n || !B.s[ch->sheet]) return;
    Sheet *sh = B.s[ch->sheet];
    gfx_rect(x, y, w, h, C_WHITE);
    gfx_frame(x, y, w, h, selected ? C_GREEN : RGB(190, 190, 190));
    int ncols = ch->c2 - ch->c1 + 1, first = ncols > 1 ? ch->c1 + 1 : ch->c1;
    int dr1 = ch->r2 > ch->r1 ? ch->r1 + 1 : ch->r1, nrows = ch->r2 - dr1 + 1;
    int nser = ch->c2 - first + 1;
    int round = ch->type == 2 || ch->type == 5; /* pie or doughnut */
    if (round && nser > 1) nser = 1;
    if (nrows < 1 || nser < 1) return;
    if (nrows > 40) nrows = 40;
    char title[64];
    snprintf(title, sizeof title, "%s", ch->title[0] ? ch->title : "Chart Title");
    if (nser == 1 && !ch->title[0]) {
        cell_display(sh, ch->r1, first, title, sizeof title);
        if (!title[0]) strcpy(title, "Chart Title");
    }
    int tpx = (int)(h / 14);
    if (tpx < 9) tpx = 9;
    if (tpx > 14) tpx = 14;
    gfx_text(0, tpx, title, x + (w - gfx_text_w(0, tpx, title)) / 2, y + tpx + 3, RGB(89, 89, 89));
    float lx = x + 6, ty = y + tpx + 10, lw = (nser > 1 || round) ? 70 : 0;
    float px0 = x + 34, px1 = x + w - 8 - lw, py0 = ty + (ch->values ? 13 : 4), py1 = y + h - 20;
    double mx = 0, mn = 0;
    for (int s = 0; s < nser; s++)
        for (int i = 0; i < nrows; i++) {
            Val v = cell_value(sh, dr1 + i, first + s);
            if (v.t == V_NUM) {
                if (v.n > mx) mx = v.n;
                if (v.n < mn) mn = v.n;
            }
        }
    (void)lx;
    if (round) {
        float cx = (px0 + px1) / 2, cy = (py0 + py1) / 2, rad = fminf(px1 - px0, py1 - py0) / 2 - 2;
        double tot = 0;
        for (int i = 0; i < nrows; i++) {
            Val v = cell_value(sh, dr1 + i, first);
            if (v.t == V_NUM && v.n > 0) tot += v.n;
        }
        double a0 = -M_PI / 2;
        for (int i = 0; i < nrows && tot > 0; i++) {
            Val v = cell_value(sh, dr1 + i, first);
            if (v.t != V_NUM || v.n <= 0) continue;
            double a1 = a0 + v.n / tot * 2 * M_PI;
            int pieces = (int)((a1 - a0) / (M_PI / 2)) + 1;
            for (int p = 0; p < pieces; p++) {
                double s0 = a0 + (a1 - a0) * p / pieces, s1 = a0 + (a1 - a0) * (p + 1) / pieces;
                float poly[2 * 14];
                int n = 0;
                poly[n++] = cx;
                poly[n++] = cy;
                int steps = (int)((s1 - s0) / 0.2) + 2;
                for (int k = 0; k < steps; k++) {
                    double a = s0 + (s1 - s0) * k / (steps - 1);
                    poly[n++] = cx + cosf(a) * rad;
                    poly[n++] = cy + sinf(a) * rad;
                }
                gfx_poly(poly, n / 2, (series_col[i % 6]));
            }
            a0 = a1;
        }
        for (int q = 0; ch->type == 5 && q < 4; q++) { /* the hole */
            float hole[2 * 10];
            int n = 0;
            hole[n++] = cx;
            hole[n++] = cy;
            for (int k = 0; k <= 8; k++) {
                double a = (q + k / 8.0) * (M_PI / 2);
                hole[n++] = cx + cosf(a) * rad * 0.55f;
                hole[n++] = cy + sinf(a) * rad * 0.55f;
            }
            gfx_poly(hole, n / 2, RGB(255, 255, 255));
        }
        if (ch->values) {
            double at = -M_PI / 2;
            for (int i = 0; i < nrows; i++) {
                Val v = cell_value(sh, dr1 + i, first);
                if (v.t != V_NUM || v.n <= 0) continue;
                double span = v.n / tot * 2 * M_PI, mid = at + span / 2;
                chart_label(v.n, cx + cosf(mid) * rad * 0.77f, cy + sinf(mid) * rad * 0.77f + 6);
                at += span;
            }
        }
        for (int i = 0; i < nrows && i < 8; i++) {
            char t[40];
            if (ncols > 1)
                cell_display(sh, dr1 + i, ch->c1, t, sizeof t);
            else
                snprintf(t, sizeof t, "%d", i + 1);
            float ly = py0 + i * (tpx + 3);
            gfx_rect(px1 + 8, ly, 7, 7, series_col[i % 6]);
            gfx_text(0, 9, t, px1 + 18, ly + 8, RGB(89, 89, 89));
        }
        return;
    }
    double top = nice_max(mx);
    if (ch->type == 6) { /* scatter: the first column says how far along, the others how high */
        double lo = mn < 0 ? -nice_max(-mn) : 0, left = 0, right = 0;
        for (int i = 0; i < nrows; i++) {
            Val v = cell_value(sh, dr1 + i, ch->c1);
            double at = ncols > 1 ? v.n : i + 1;
            if (ncols > 1 && v.t != V_NUM) continue;
            if (at > right) right = at;
            if (at < left) left = at;
        }
        right = nice_max(right);
        if (left < 0) left = -nice_max(-left);
        for (int g = 0; g <= 4; g++) {
            float gy = py1 - (py1 - py0) * g / 4, gx = px0 + (px1 - px0) * g / 4;
            gfx_line(px0, gy, px1, gy, RGB(217, 217, 217));
            gfx_line(gx, py0, gx, py1, RGB(235, 235, 235));
            char t[24];
            double up = lo + (top - lo) * g / 4, along = left + (right - left) * g / 4;
            snprintf(t, sizeof t, "%.4g", up);
            gfx_text(0, 9, t, px0 - gfx_text_w(0, 9, t) - 3, gy + 3, RGB(89, 89, 89));
            snprintf(t, sizeof t, "%.4g", along);
            gfx_text(0, 9, t, gx - gfx_text_w(0, 9, t) / 2, py1 + 11, RGB(89, 89, 89));
        }
        for (int s = 0; s < nser; s++)
            for (int i = 0; i < nrows; i++) {
                Val u = cell_value(sh, dr1 + i, ch->c1), v = cell_value(sh, dr1 + i, first + s);
                if (v.t != V_NUM || (ncols > 1 && u.t != V_NUM)) continue;
                double at = ncols > 1 ? u.n : i + 1;
                float cx = px0 + (float)((at - left) / (right - left)) * (px1 - px0);
                float cy = py1 - (float)((v.n - lo) / (top - lo)) * (py1 - py0);
                gfx_rect(cx - 3, cy - 3, 6, 6, series_col[s % 6]);
                if (ch->values) chart_label(v.n, cx, cy - 4);
            }
        gfx_line(px0, py1, px1, py1, RGB(166, 166, 166));
        gfx_line(px0, py0, px0, py1, RGB(166, 166, 166));
        goto legend;
    }
    if (ch->type == 3) { /* bars lie on their side: names down the left */
        float bx0 = x + 56, slot = (py1 - py0) / nrows;
        for (int g = 0; g <= 4; g++) {
            float gx = bx0 + (px1 - bx0) * g / 4;
            gfx_line(gx, py0, gx, py1, RGB(217, 217, 217));
            char t[24];
            double val = top * g / 4;
            snprintf(t, sizeof t, val == floor(val) ? "%.0f" : "%.1f", val);
            gfx_text(0, 9, t, gx - gfx_text_w(0, 9, t) / 2, py1 + 11, RGB(89, 89, 89));
        }
        for (int i = 0; i < nrows; i++) {
            char t[24];
            if (ncols > 1)
                cell_display(sh, dr1 + i, ch->c1, t, sizeof t);
            else
                snprintf(t, sizeof t, "%d", i + 1);
            while (gfx_text_w(0, 9, t) > 46 && strlen(t) > 1)
                t[strlen(t) - 1] = 0;
            gfx_text(0, 9, t, bx0 - gfx_text_w(0, 9, t) - 3, py0 + slot * i + slot / 2 + 3, RGB(89, 89, 89));
            for (int s = 0; s < nser; s++) {
                Val v = cell_value(sh, dr1 + i, first + s);
                if (v.t != V_NUM || v.n <= 0) continue;
                float bh = slot * 0.7f / nser;
                gfx_rect(bx0, py0 + slot * i + slot * 0.15f + bh * s, (float)(v.n / top) * (px1 - bx0), bh,
                         series_col[s % 6]);
                if (ch->values)
                    chart_label(v.n, bx0 + (float)(v.n / top) * (px1 - bx0) + 12,
                                py0 + slot * i + slot * 0.15f + bh * s + bh / 2 + 6);
            }
        }
        gfx_line(bx0, py0, bx0, py1, RGB(166, 166, 166));
        goto legend;
    }
    for (int g = 0; g <= 4; g++) {
        float gy = py1 - (py1 - py0) * g / 4;
        gfx_line(px0, gy, px1, gy, RGB(217, 217, 217));
        char t[24];
        double val = top * g / 4;
        snprintf(t, sizeof t, val == floor(val) ? "%.0f" : "%.1f", val);
        gfx_text(0, 9, t, px0 - gfx_text_w(0, 9, t) - 3, gy + 3, RGB(89, 89, 89));
    }
    float slot = (px1 - px0) / nrows;
    for (int i = 0; i < nrows; i++) {
        char t[24];
        if (ncols > 1)
            cell_display(sh, dr1 + i, ch->c1, t, sizeof t);
        else
            snprintf(t, sizeof t, "%d", i + 1);
        while (gfx_text_w(0, 9, t) > slot - 1 && strlen(t) > 1)
            t[strlen(t) - 1] = 0;
        gfx_text(0, 9, t, px0 + slot * i + (slot - gfx_text_w(0, 9, t)) / 2, py1 + 11, RGB(89, 89, 89));
    }
    for (int s = 0; s < nser; s++) {
        float lastx = 0, lasty = 0;
        int has_prev = 0;
        for (int i = 0; i < nrows; i++) {
            Val v = cell_value(sh, dr1 + i, first + s);
            if (v.t != V_NUM) continue;
            float hh = (float)(v.n / top) * (py1 - py0);
            if (ch->type == 0) {
                float bw = slot * 0.7f / nser, bx = px0 + slot * i + slot * 0.15f + bw * s;
                if (hh >= 0)
                    gfx_rect(bx, py1 - hh, bw, hh, series_col[s % 6]);
                else
                    gfx_rect(bx, py1, bw, -hh, series_col[s % 6]);
                if (ch->values) chart_label(v.n, bx + bw / 2, hh >= 0 ? py1 - hh : py1);
            } else {
                float cx = px0 + slot * i + slot / 2, cy = py1 - hh;
                if (ch->type == 4 && has_prev) { /* area: fill down to the axis */
                    float quad[8] = {lastx, lasty, cx, cy, cx, py1, lastx, py1};
                    gfx_poly(quad, 4, series_col[s % 6]);
                }
                if (has_prev) {
                    gfx_line(lastx, lasty, cx, cy, series_col[s % 6]);
                    gfx_line(lastx, lasty + 1, cx, cy + 1, series_col[s % 6]);
                }
                gfx_rect(cx - 2, cy - 2, 5, 5, series_col[s % 6]);
                if (ch->values) chart_label(v.n, cx, cy - 3);
                lastx = cx;
                lasty = cy;
                has_prev = 1;
            }
        }
    }
    gfx_line(px0, py1, px1, py1, RGB(166, 166, 166));
legend:
    if (nser > 1)
        for (int s = 0; s < nser && s < 6; s++) {
            char t[40];
            cell_display(sh, ch->r1, first + s, t, sizeof t);
            float ly = py0 + s * (tpx + 3);
            gfx_rect(px1 + 8, ly, 7, 7, series_col[s % 6]);
            gfx_text(0, 9, t, px1 + 18, ly + 8, RGB(89, 89, 89));
        }
    if (selected) gfx_rect(x + w - 6, y + h - 6, 6, 6, C_GREEN);
}

static void pdf_chart_on(PdfOut *o, Chart *ch, float w, float h)
{
    gfx_to_pdf(o);
    draw_chart(ch, 0, 0, w, h, 0);
    gfx_to_pdf(NULL);
}

static int pdf_export(const char *file)
{
    static PdfPic pics[MAXPICTURES];
    int n = 0;
    for (int i = 0; i < MAXPICTURES; i++) {
        long len = 0;
        const u8 *data = book_pic(i, &len);
        if (data) pics[n++] = (PdfPic){data, len};
    }
    if (whole_book) return book_pdf_save(file, pdf_chart_on, pics, n);
    return sheet_pdf_save(SH(), file, pdf_chart_on, pics, n);
}

/* ------------------------------------------------------------ grid */
static void col_header_label(int c, char *o)
{
    col_name(c, o);
}

/* the in-cell editor while its text has line breaks: the box grows downwards */
static void draw_lines_editor(int fpx)
{
    float ax = cell_sx(ac), ay = cell_sy(ar), w = cw(ac), step = fpx + 2;
    int lines = 1;
    char one[600];
    for (const char *p = ebuf; *p;) {
        int n = (int)strcspn(p, "\n");
        snprintf(one, sizeof one, "%.*s", n, p);
        w = fmaxf(w, gfx_text_w(0, fpx, one) + 10);
        p += n;
        if (*p) p++, lines++;
    }
    float h = fmaxf(rh(ar), lines * step + 4);
    gfx_rect(ax, ay, w, h, C_WHITE);
    gfx_frame(ax, ay, w, h, C_GREEN);
    float y = ay + 2;
    for (const char *p = ebuf, *end;; p = end + 1, y += step) {
        end = p + strcspn(p, "\n");
        snprintf(one, sizeof one, "%.*s", (int)(end - p), p);
        gfx_text(0, fpx, one, ax + 3, y + fpx * 0.82f, RGB(0, 0, 0));
        if (ebuf + ecur >= p && ebuf + ecur <= end && (ui.frame / 30) % 2 == 0) {
            snprintf(one, sizeof one, "%.*s", (int)(ebuf + ecur - p), p);
            gfx_rect(ax + 3 + gfx_text_w(0, fpx, one), y, 1, fpx, RGB(0, 0, 0));
        }
        if (!*end) break;
    }
}

static const char *const fn_sigs[] = {"SUM(number1, number2, ...)",
                                      "AVERAGE(number1, number2, ...)",
                                      "COUNT(value1, value2, ...)",
                                      "COUNTA(value1, value2, ...)",
                                      "COUNTBLANK(range)",
                                      "MAX(number1, number2, ...)",
                                      "MIN(number1, number2, ...)",
                                      "MEDIAN(number1, number2, ...)",
                                      "PRODUCT(number1, number2, ...)",
                                      "IF(test, if_true, [if_false])",
                                      "IFERROR(value, if_error)",
                                      "IFNA(value, if_na)",
                                      "IFS(test1, value1, ...)",
                                      "SWITCH(value, match1, result1, ...)",
                                      "AND(test1, test2, ...)",
                                      "OR(test1, test2, ...)",
                                      "NOT(test)",
                                      "XOR(test1, test2, ...)",
                                      "CHOOSE(index, value1, value2, ...)",
                                      "SUMIF(range, criteria, [sum_range])",
                                      "SUMIFS(sum_range, range1, criteria1, ...)",
                                      "COUNTIF(range, criteria)",
                                      "COUNTIFS(range1, criteria1, ...)",
                                      "AVERAGEIF(range, criteria, [average_range])",
                                      "AVERAGEIFS(average_range, range1, criteria1, ...)",
                                      "MAXIFS(max_range, range1, criteria1, ...)",
                                      "MINIFS(min_range, range1, criteria1, ...)",
                                      "VLOOKUP(value, table, column, [approximate])",
                                      "HLOOKUP(value, table, row, [approximate])",
                                      "XLOOKUP(value, lookup, results, [if_missing])",
                                      "XMATCH(value, range, [match_mode], [search_mode])",
                                      "MATCH(value, range, [type])",
                                      "INDEX(range, row, [column])",
                                      "LOOKUP(value, lookup, [results])",
                                      "OFFSET(start, rows, columns, [height], [width])",
                                      "INDIRECT(text)",
                                      "ROW([cell])",
                                      "COLUMN([cell])",
                                      "ROWS(range)",
                                      "ROUND(number, digits)",
                                      "ROUNDUP(number, digits)",
                                      "ROUNDDOWN(number, digits)",
                                      "MROUND(number, multiple)",
                                      "CEILING(number, multiple)",
                                      "FLOOR(number, multiple)",
                                      "INT(number)",
                                      "ABS(number)",
                                      "MOD(number, divisor)",
                                      "POWER(number, power)",
                                      "SQRT(number)",
                                      "LOG(number, [base])",
                                      "LN(number)",
                                      "EXP(number)",
                                      "RANDBETWEEN(low, high)",
                                      "SUMPRODUCT(range1, range2, ...)",
                                      "SUBTOTAL(function, range1, ...)",
                                      "LARGE(range, k)",
                                      "SMALL(range, k)",
                                      "RANK(number, range, [ascending])",
                                      "LEFT(text, [count])",
                                      "RIGHT(text, [count])",
                                      "MID(text, start, count)",
                                      "LEN(text)",
                                      "UPPER(text)",
                                      "LOWER(text)",
                                      "PROPER(text)",
                                      "TRIM(text)",
                                      "FIND(find, within, [start])",
                                      "SEARCH(find, within, [start])",
                                      "SUBSTITUTE(text, old, new, [which])",
                                      "REPLACE(text, start, count, new)",
                                      "CONCAT(text1, text2, ...)",
                                      "TEXTJOIN(separator, skip_empty, text1, ...)",
                                      "TEXT(value, format)",
                                      "VALUE(text)",
                                      "REPT(text, times)",
                                      "EXACT(text1, text2)",
                                      "TODAY()",
                                      "NOW()",
                                      "DATE(year, month, day)",
                                      "TIME(hour, minute, second)",
                                      "YEAR(date)",
                                      "MONTH(date)",
                                      "DAY(date)",
                                      "WEEKDAY(date, [type])",
                                      "DATEDIF(start, end, unit)",
                                      "EDATE(start, months)",
                                      "EOMONTH(start, months)",
                                      "NETWORKDAYS(start, end, [holidays])",
                                      "WORKDAY(start, days, [holidays])",
                                      "PMT(rate, periods, loan, [final], [at_start])",
                                      "FV(rate, periods, payment, [present], [at_start])",
                                      "PV(rate, periods, payment, [final], [at_start])",
                                      "NPV(rate, value1, value2, ...)",
                                      "IRR(values, [guess])",
                                      "RATE(periods, payment, present, [final], [at_start])",
                                      "NPER(rate, payment, present, [final], [at_start])"};

/* under the cell: what the function around the cursor takes, the argument being typed picked out */
static void draw_arg_hint(float x, float y, float below_row)
{
    int open[16], commas[16], depth = 0, quoted = 0;
    if (ebuf[0] != '=') return;
    for (int i = 1; i < ecur && ebuf[i]; i++) {
        if (ebuf[i] == '"') quoted = !quoted;
        if (quoted) continue;
        if (ebuf[i] == '(' && depth < 16)
            open[depth] = i, commas[depth++] = 0;
        else if (ebuf[i] == ')' && depth)
            depth--;
        else if (ebuf[i] == ',' && depth)
            commas[depth - 1]++;
    }
    const char *sig = NULL;
    int arg = 0;
    while (depth && !sig) { /* brackets that only group are passed over */
        int end = open[--depth], from = end;
        while (from > 1 && (isalnum((unsigned char)ebuf[from - 1]) || ebuf[from - 1] == '.'))
            from--;
        for (int i = 0; from < end && i < (int)(sizeof fn_sigs / sizeof fn_sigs[0]); i++)
            if (!strncasecmp(fn_sigs[i], ebuf + from, end - from) && fn_sigs[i][end - from] == '(') {
                sig = fn_sigs[i];
                arg = commas[depth];
            }
        if (!sig && from < end) return; /* a function without a hint: do not show an outer one */
    }
    if (!sig) return;
    float w = gfx_text_w(0, 12, sig) + 12;
    if (x + w > gfx_w() - 4) x = fmaxf(4, gfx_w() - 4 - w);
    float top = y + below_row + 3;
    if (top + 20 > gfx_h() - 48) top = y - 23;
    gfx_rect(x, top, w, 20, RGB(255, 255, 225));
    gfx_frame(x, top, w, 20, RGB(90, 90, 90));
    const char *at = strchr(sig, '(') + 1;
    char part[64];
    snprintf(part, sizeof part, "%.*s", (int)(at - sig), sig);
    float tx = x + 6 + gfx_text(0, 12, part, x + 6, top + 14, RGB(0, 0, 0));
    for (int k = 0; *at && *at != ')'; k++) {
        int len = (int)strcspn(at, ",)"), last = at[len] != ',';
        snprintf(part, sizeof part, "%.*s", len, at);
        if (k == arg || (last && k < arg && !strcmp(part, "...")))
            gfx_rect(tx, top + 3, gfx_text_w(0, 12, part), 14, RGB(184, 212, 250));
        tx += gfx_text(0, 12, part, tx, top + 14, RGB(0, 0, 0));
        at += len;
        if (!last) tx += gfx_text(0, 12, ", ", tx, top + 14, RGB(0, 0, 0)), at += 2;
    }
    gfx_text(0, 12, ")", tx, top + 14, RGB(0, 0, 0));
}

/* a number standing for what a cell holds, the same for text that differs only in case; 0 for an empty one */

/* the next cell or range a formula names on its own sheet, from *p on; 0 when there are no more */
static int next_ref(const char **p, const char *start, int *r1, int *c1, int *r2, int *c2)
{
    for (const char *s = *p; *s; s++) {
        if (*s == '"' || *s == '\'') { /* words, or another sheet's name */
            char q = *s;
            while (s[1] && s[1] != q)
                s++;
            if (s[1]) s++;
            continue;
        }
        if (!isalpha((unsigned char)*s) && *s != '$') continue;
        const char *e = s;
        while (isalnum((unsigned char)*e) || *e == '$' || *e == '_' || *e == '.')
            e++;
        int elsewhere = s > start && s[-1] == '!', len = (int)(e - s);
        char id[16];
        if (len < 16 && *e != '(' && *e != '!' && !(s > start && (isalnum((unsigned char)s[-1]) || s[-1] == '_'))) {
            memcpy(id, s, len);
            id[len] = 0;
            if (ref_parse(id, r1, c1) == 0) {
                *r2 = *r1, *c2 = *c1;
                if (*e == ':') {
                    const char *f = e + 1, *g = f;
                    while (isalnum((unsigned char)*g) || *g == '$')
                        g++;
                    if (g - f < 16) {
                        memcpy(id, f, g - f);
                        id[g - f] = 0;
                        if (ref_parse(id, r2, c2) == 0)
                            e = g;
                        else
                            *r2 = *r1, *c2 = *c1;
                    }
                }
                *p = e;
                if (!elsewhere) return 1;
            }
        }
        s = e - 1;
    }
    return 0;
}

static void trace_frame(int r, int c, u32 col)
{
    if (r < 0 || r >= MAXR || c < 0 || c >= MAXC || !row_shown(r) || !col_shown(c) || !rh(r) || !cw(c)) return;
    float x = cell_sx(c), y = cell_sy(r);
    if (x > grid_x0() + grid_w() || y > grid_y0() + grid_h()) return;
    gfx_frame(x + 1, y + 1, cw(c) - 2, rh(r) - 2, col);
    gfx_frame(x + 2, y + 2, cw(c) - 4, rh(r) - 4, col);
}

/* the comment of the current cell beside it, wrapped, as many lines as the grid has room for */
static void draw_note(const char *text, float gx0, float gy0, float gw, float gh)
{
    static char line[32][128];
    int n = 0, len = 0, word = 0, most = (int)((gh - 8) / 16);
    float wide = 0;
    if (most > 32) most = 32;
    for (const char *p = text; n < most && (*p || len);) {
        const char *from = p;
        u32 cp = *p ? gfx_utf8_next(&p) : 0;
        int end = !cp || cp == '\n';
        if (!end) {
            memcpy(line[n] + len, from, p - from);
            len += (int)(p - from);
            if (cp == ' ') word = len;
            line[n][len] = 0;
            if ((gfx_text_w(0, 13, line[n]) <= 316 || cp == ' ') && len < 120) continue;
        }
        int cut = !end && word ? word : len; /* a wrapped line ends before its last word */
        int over = len - cut;
        char rest[128];
        memcpy(rest, line[n] + cut, over);
        line[n][cut] = 0;
        wide = fmaxf(wide, gfx_text_w(0, 13, line[n]));
        n++;
        if (n < 32) memcpy(line[n], rest, over);
        len = over;
        word = 0;
    }
    float bw = fminf(wide + 14, 330), bh = 8 + n * 16;
    float bx = cell_sx(ac) + cw(ac) + 6, by = cell_sy(ar);
    if (bx + bw > gx0 + gw) bx = cell_sx(ac) - bw - 6;
    if (by + bh > gy0 + gh) by = gy0 + gh - bh;
    gfx_rect(bx, by, bw, bh, RGB(255, 255, 225));
    gfx_frame(bx, by, bw, bh, RGB(90, 90, 90));
    for (int i = 0; i < n; i++)
        gfx_text(0, 13, line[i], bx + 7, by + 17 + i * 16, RGB(0, 0, 0));
}

static void draw_trace(Sheet *sh)
{
    int r1, c1, r2, c2;
    Cell *act = sheet_cell(sh, ar, ac, 0);
    if (act && act->isf) {
        int drawn = 0;
        for (const char *p = act->text; next_ref(&p, act->text, &r1, &c1, &r2, &c2);)
            for (int r = r1 < r2 ? r1 : r2; r <= (r1 < r2 ? r2 : r1) && drawn < 600; r++)
                for (int c = c1 < c2 ? c1 : c2; c <= (c1 < c2 ? c2 : c1); c++, drawn++)
                    trace_frame(r, c, RGB(30, 90, 230));
    }
    for (int r = 0; r < MAXR; r++)
        for (int c = 0; c < MAXC; c++) {
            Cell *x = sh->cells[r][c];
            if (!x || !x->isf) continue;
            for (const char *p = x->text; next_ref(&p, x->text, &r1, &c1, &r2, &c2);)
                if (ar >= (r1 < r2 ? r1 : r2) && ar <= (r1 < r2 ? r2 : r1) && ac >= (c1 < c2 ? c1 : c2) &&
                    ac <= (c1 < c2 ? c2 : c1)) {
                    trace_frame(r, c, RGB(220, 40, 40));
                    break;
                }
        }
}

static void spark_line_on(void *ud, float x1, float y1, float x2, float y2, u32 rgb)
{
    (void)ud;
    gfx_line(x1, y1, x2, y2, (rgb << 8) | 255);
    gfx_line(x1, y1 + 1, x2, y2 + 1, (rgb << 8) | 255);
}

static void spark_box_on(void *ud, float x, float y, float w, float h, u32 rgb)
{
    (void)ud;
    gfx_rect(x, y, w, h, (rgb << 8) | 255);
}

/* a cell's text in the formats of its parts, starting where the whole would have, at x and w wide; 0 to draw it
 * plain instead */
static int text_rich(int rich, const char *t, CStyle st, int spx, float x, float w, float base, u32 col)
{
    RichRun runs[24];
    int n = xlsx_rich_runs(rich, t, runs, 24);
    if (!n) return 0;
    float wide = 0;
    for (int pass = 0; pass < 2; pass++) {
        float pen = x;
        if (pass) /* kept to the side the cell is aligned to */
            pen += st.align == AL_RIGHT                             ? w - wide
                   : st.align == AL_CENTER || st.align == AL_ACROSS ? (w - wide) / 2
                                                                    : 0;
        for (int i = 0; i < n; i++) {
            char part[128];
            snprintf(part, sizeof part, "%.*s", runs[i].len, t + runs[i].start);
            u8 look = runs[i].own ? runs[i].flags : st.flags;
            int face = FACE(0, look & S_B, look & S_I);
            float pw = gfx_text_w(face, spx, part);
            if (pass) {
                u32 ink = runs[i].own && runs[i].color ? (runs[i].color << 8) | 255 : col;
                gfx_text(face, spx, part, pen, base, ink);
                /* the cell's own lines are drawn across the whole by the caller */
                if (runs[i].own && (look & S_U) && !(st.flags & (S_U | S_DBLU))) gfx_rect(pen, base + 1.5f, pw, 1, ink);
                if (runs[i].own && (look & S_STRIKE) && !(st.flags & S_STRIKE))
                    gfx_rect(pen, base - spx * 0.3f, pw, 1, ink);
            }
            pen += pw;
            if (!pass) wide += pw;
        }
    }
    return 1;
}

/* Watch Window: cells pinned to a panel over the corner of the grid, wherever one has got to. Kept by the sheet's
 * name, for as long as the workbook is open */

static int watch_sheet(int i)
{
    for (int k = 0; k < B.n; k++)
        if (!strcmp(B.s[k]->name, watched[i].sheet)) return k;
    return -1;
}

static void watch_toggle(void)
{
    for (int i = 0; i < nwatch; i++)
        if (watched[i].r == ar && watched[i].c == ac && watch_sheet(i) == B.active) {
            memmove(watched + i, watched + i + 1, (--nwatch - i) * sizeof *watched);
            ui_toast("No longer watched.");
            return;
        }
    if (nwatch == MAXWATCH) {
        ui_toast("The watch window is full; take one out first.");
        return;
    }
    snprintf(watched[nwatch].sheet, sizeof watched[0].sheet, "%s", SH()->name);
    static int ids;
    watched[nwatch].id = ++ids;
    watched[nwatch].r = ar, watched[nwatch++].c = ac;
}

#define WATCH_W   232
#define WATCH_ROW 17
static void watch_box(float *x, float *y)
{
    *x = grid_x0() + grid_w() - WATCH_W - 4;
    *y = grid_y0() + grid_h() - (nwatch + 1) * WATCH_ROW - 4;
}

static void draw_watches(void)
{
    if (!nwatch) return;
    float x, y;
    watch_box(&x, &y);
    gfx_rect(x - 1, y - 1, WATCH_W + 2, (nwatch + 1) * WATCH_ROW + 2, RGB(120, 120, 120));
    gfx_rect(x, y, WATCH_W, (nwatch + 1) * WATCH_ROW, RGB(255, 255, 255));
    gfx_rect(x, y, WATCH_W, WATCH_ROW, RGB(228, 240, 232));
    gfx_text(0, 11, "Watch Window", x + 6, y + 12, RGB(30, 90, 55));
    for (int i = 0; i < nwatch; i++) {
        float ry = y + (i + 1) * WATCH_ROW;
        int k = watch_sheet(i);
        char at[16], where[96], value[64] = "(sheet gone)";
        ref_str(watched[i].r, watched[i].c, at);
        snprintf(where, sizeof where, "%.12s!%s", watched[i].sheet, at);
        if (k >= 0) cell_display(B.s[k], watched[i].r, watched[i].c, value, 18);
        gfx_text(0, 11, where, x + 6, ry + 12, RGB(60, 60, 60));
        gfx_text(0, 11, value, x + 116, ry + 12, RGB(0, 0, 0));
        gfx_text(0, 11, "x", x + WATCH_W - 12, ry + 12, RGB(150, 40, 40));
    }
}

/* a click on the panel: the cross takes a line out, the rest of the line goes to its cell */
static int watch_click(float mx, float my)
{
    if (!nwatch) return 0;
    float x, y;
    watch_box(&x, &y);
    if (mx < x || mx >= x + WATCH_W || my < y || my >= y + (nwatch + 1) * WATCH_ROW) return 0;
    int i = (int)((my - y) / WATCH_ROW) - 1;
    if (i < 0) return 1;
    if (mx >= x + WATCH_W - 20)
        memmove(watched + i, watched + i + 1, (--nwatch - i) * sizeof *watched);
    else if (watch_sheet(i) >= 0) {
        char to[96], at[16];
        ref_str(watched[i].r, watched[i].c, at);
        snprintf(to, sizeof to, "'%s'!%s", watched[i].sheet, at);
        if (editing) end_edit(1, 0, 0);
        follow_link(to); /* which knows sheet names */
    }
    return 1;
}

static void draw_grid(void)
{
    Sheet *sh = SH();
    int gx0 = grid_x0(), gy0 = grid_y0(), gw = grid_w(), gh = grid_h();
    gfx_rect(gx0, gy0, gw, gh, C_WHITE);
    gfx_clip(gx0, gy0, gw, gh);
    int fpx = (int)(14 * zoom + 0.5f);
    /* visible extents */
    int lastc = left_col;
    float x = gx0;
    for (int c = first_col(); c < MAXC && x < gx0 + gw; c = next_col(c)) {
        x += cw(c);
        lastc = c;
    }
    int lastr = top_row;
    float y = gy0;
    for (int r = first_row(); r < MAXR && y < gy0 + gh; r = next_row(r)) {
        y += rh(r);
        lastr = r;
    }
    /* fills and text */
    y = gy0;
    for (int r = first_row(); r <= lastr; r = next_row(r)) {
        float h = rh(r);
        x = gx0;
        for (int c = first_col(); c <= lastc; c = next_col(c)) {
            float w = cw(c);
            Cell *cell = sh->cells[r][c];
            if (cell) {
                CStyle st = style_get(cell->style);
                if (st.hasfill) gfx_rect(x, y, w, h, (st.fill << 8) | 255);
            }
            x += w;
        }
        y += h;
    }
    y = gy0;
    for (int r = first_row(); sh->nsparks && r <= lastr; r = next_row(r)) {
        x = gx0;
        for (int c = first_col(); c <= lastc; c = next_col(c)) {
            static const SparkPen pen = {spark_line_on, spark_box_on, NULL};
            const Spark *s = spark_at(sh, r, c);
            if (s) spark_plot(sh, s, x, y, cw(c), rh(r), &pen);
            x += cw(c);
        }
        y += rh(r);
    }
    /* conditional colouring */
    for (int n = 0; n < sh->nrule * 2; n++) { /* icons go on last, so that no shading covers them */
        const Rule *q = &sh->rules[n % sh->nrule];
        if ((q->type == RULE_ICONS) != (n >= sh->nrule)) continue;
        RuleSeen seen;
        rule_look(sh, q, &seen);
        y = gy0;
        for (int r = first_row(); r <= lastr; r = next_row(r)) {
            x = gx0;
            for (int c = first_col(); c <= lastc; c = next_col(c)) {
                u32 rgb;
                float part;
                int how = rule_paint(sh, q, &seen, r, c, &rgb, &part);
                if (how == PAINT_FILL)
                    gfx_rect(x, y, cw(c), rh(r), (rgb << 8) | 255);
                else if (how == PAINT_BAR)
                    gfx_rect(x + 1, y + 2, (cw(c) - 3) * part, rh(r) - 4, (rgb << 8) | 255);
                else if (how == PAINT_ICON) {
                    float box[8][4], size = rh(r) * 0.6f;
                    for (int n = icon_boxes((int)part, size, box); n--;)
                        gfx_rect(x + 4 + box[n][0], y + (rh(r) - size) / 2 + box[n][1], box[n][2], box[n][3],
                                 (rgb << 8) | 255);
                }
                x += cw(c);
            }
            y += rh(r);
        }
        rule_done(&seen);
    }
    /* gridlines */
    if (show_grid) {
        x = gx0;
        gfx_line(x, gy0, x, gy0 + gh, C_GRID);
        for (int c = first_col(); c <= lastc; c = next_col(c)) {
            x += cw(c);
            gfx_line(x, gy0, x, gy0 + gh, C_GRID);
        }
        y = gy0;
        gfx_line(gx0, y, gx0 + gw, y, C_GRID);
        for (int r = first_row(); r <= lastr; r = next_row(r)) {
            y += rh(r);
            gfx_line(gx0, y, gx0 + gw, y, C_GRID);
        }
    }
    for (int r = first_row(); r <= lastr; r = next_row(r)) /* where printed pages are made to break */
        if (sh->rbreak[r]) gfx_rect(gx0, cell_sy(r) - 1, gw, 2, RGB(90, 90, 160));
    for (int c = first_col(); c <= lastc; c = next_col(c))
        if (sh->cbreak[c]) gfx_rect(cell_sx(c) - 1, gy0, 2, gh, RGB(90, 90, 160));
    y = gy0;
    for (int r = first_row(); r <= lastr; r = next_row(r)) {
        float h = rh(r);
        x = gx0;
        for (int c = first_col(); c <= lastc; c = next_col(c)) {
            float w = cw(c);
            Cell *cell = sh->cells[r][c];
            if (cell && w > 0 && h > 0 && !(editing && r == ar && c == ac)) {
                CStyle st = style_get(cell->style);
                if (st.border) draw_borders(x, y, w, h, st.border);
                char t[128];
                Val v = cell_value(sh, r, c);
                val_text(&v, style_nf(st), t, sizeof t);
                if (sh->no_zero && v.t == V_NUM && v.n == 0) t[0] = 0;
                if (v.t == V_NUM && icons_alone(sh, r, c)) t[0] = 0;
                if (show_formulas && cell->isf) {
                    cell_input_text(sh, r, c, t, sizeof t);
                    v.t = V_STR;
                }
                if (t[0]) {
                    int spx = cell_px(&st, fpx);
                    int face = FACE(0, st.flags & S_B, st.flags & S_I);
                    float tw = gfx_text_w(face, spx, t);
                    float room = w - 6 - st.indent * 9.0f;
                    if ((st.flags & S_SHRINK) && !(st.flags & S_WRAP) && tw > room && room > 0) {
                        spx = (int)(spx * room / tw); /* smaller letters rather than spilling over */
                        if (spx < 5) spx = 5;
                        tw = gfx_text_w(face, spx, t);
                    }
                    int num = v.t == V_NUM, err = v.t == V_ERR;
                    int al = st.align    ? st.align
                             : st.indent ? AL_LEFT
                                         : (num                      ? AL_RIGHT
                                            : (err || v.t == V_BOOL) ? AL_CENTER
                                                                     : AL_LEFT);
                    float in = st.indent * 9.0f, cx = x + 3 + in, clipw = w;
                    if (num && tw > w - 4 && st.numfmt == NF_GENERAL) {
                        for (int digits = 9; digits >= 1 && tw > w - 4; digits--) {
                            snprintf(t, sizeof t, "%.*g", digits, v.n);
                            tw = gfx_text_w(face, spx, t);
                        }
                    }
                    if (num && tw > w - 4 && !st.turn) {
                        strcpy(t, "###");
                        tw = gfx_text_w(face, spx, t);
                    }
                    if (al == AL_RIGHT)
                        cx = x + w - 3 - tw - in;
                    else if (al == AL_CENTER)
                        cx = x + (w - tw) / 2;
                    else if (al == AL_ACROSS) { /* over this cell and the empty ones set the same way after it */
                        for (int cc = c + 1; cc <= lastc; cc++) {
                            const Cell *next = sh->cells[r][cc];
                            if (!next || next->isf || next->type != V_EMPTY ||
                                style_get(next->style).align != AL_ACROSS)
                                break;
                            clipw += cw(cc);
                        }
                        cx = x + (clipw - tw) / 2;
                    } else if (!(st.flags & (S_WRAP | S_SHRINK))) {
                        int cc = c + 1;
                        while (tw + in > clipw - 6 && cc <= lastc && !sh->cells[r][cc]) {
                            clipw += cw(cc);
                            cc++;
                        }
                    }
                    u32 col = st.color ? ((st.color << 8) | 255) : (err ? RGB(192, 0, 0) : RGB(0, 0, 0));
                    int linked = link_at(r, c) != NULL;
                    if (linked) col = RGB(5, 99, 193);
                    if (num && st.numfmt == NF_NEGRED && !st.code && t[0] == '(') col = RGB(192, 0, 0);
                    u32 own = num && st.code && v.t == V_NUM ? code_colour(st.code, v.n) : 0;
                    if (own) col = (own << 8) | 255;
                    gfx_clip(fmaxf(x, gx0), y, fminf(clipw, gx0 + gw - x), h);
                    float base = y + h - (h - spx * 0.72f) / 2 - 1;
                    if (st.valign == 1)
                        base = y + spx * 0.85f + 1;
                    else if (st.valign == 0 && st.size)
                        base = y + h - spx * 0.25f - 1;
                    if (st.turn) {
                        gfx_clip(fmaxf(x, gx0), y, fminf(w, gx0 + gw - x), h);
                        text_turned(face, spx, t, &st, x, y, w, h, col);
                        gfx_clip(gx0, gy0, gw, gh);
                        x += w;
                        continue;
                    }
                    if ((st.flags & S_WRAP) || (st.align == AL_BOTH && !num)) {
                        CStyle marks = st;
                        if (linked) marks.flags |= S_U;
                        text_wrapped(face, spx, t, x, y, w, h, st.align, col, v.t == V_STR ? cell->rich : 0, marks);
                    } else if (!(cell->rich && v.t == V_STR && text_rich(cell->rich, t, st, spx, cx, tw, base, col)))
                        gfx_text(face, spx, t, cx, base, col);
                    if (!((st.flags & S_WRAP) || (st.align == AL_BOTH && !num))) {
                        if ((st.flags & (S_U | S_DBLU)) || linked) gfx_rect(cx, base + 1.5f, tw, 1, col);
                        if (st.flags & S_DBLU) gfx_rect(cx, base + 3.5f, tw, 1, col);
                        if (st.flags & S_STRIKE) gfx_rect(cx, base - rh(r) * 0.2f, tw, 1, col);
                    }
                    gfx_clip(gx0, gy0, gw, gh);
                }
            }
            x += w;
        }
        y += h;
    }
    if (FR) gfx_rect(gx0, cell_sy(ER - 1) + rh(ER - 1) - 1, gw, SH()->split ? 4 : 2, RGB(90, 90, 90));
    if (FC) gfx_rect(cell_sx(EC - 1) + cw(EC - 1) - 1, gy0, SH()->split ? 4 : 2, gh, RGB(90, 90, 90));
    for (int i = 0; i < sh->nmerge; i++) {
        const Merge *m = &sh->merges[i];
        if (!row_shown(m->r1) || !col_shown(m->c1)) continue;
        float mx0 = cell_sx(m->c1), my0 = cell_sy(m->r1);
        float mw = cell_sx(m->c2) + cw(m->c2) - mx0, mh = cell_sy(m->r2) + rh(m->r2) - my0;
        Cell *cell = sh->cells[m->r1][m->c1];
        CStyle st = style_get(cell ? cell->style : 0);
        gfx_rect(mx0 + 1, my0 + 1, mw - 1, mh - 1, st.hasfill ? (st.fill << 8) | 255 : C_WHITE);
        if (st.border) draw_borders(mx0, my0, mw, mh, st.border);
        if (!cell) continue;
        char t[128];
        Val v = cell_value(sh, m->r1, m->c1);
        val_text(&v, style_nf(st), t, sizeof t);
        if (sh->no_zero && v.t == V_NUM && v.n == 0 && !show_formulas) t[0] = 0;
        if (v.t == V_NUM && !show_formulas && icons_alone(sh, m->r1, m->c1)) t[0] = 0;
        const int spx = cell_px(&st, fpx);
        int face = FACE(0, st.flags & S_B, st.flags & S_I);
        float tw = gfx_text_w(face, spx, t);
        float tx = st.align == AL_CENTER || st.align == AL_ACROSS ? mx0 + (mw - tw) / 2
                   : st.align == AL_RIGHT                         ? mx0 + mw - 3 - tw - st.indent * 9.0f
                                                                  : mx0 + 3 + st.indent * 9.0f;
        gfx_clip(fmaxf(mx0, gx0), my0, fminf(mw, gx0 + gw - mx0), mh);
        u32 ink = st.color ? (st.color << 8) | 255 : RGB(0, 0, 0);
        if (st.turn)
            text_turned(face, spx, t, &st, mx0, my0, mw, mh, ink);
        else if (((st.flags & S_WRAP) || st.align == AL_BOTH) && v.t != V_NUM)
            text_wrapped(face, spx, t, mx0, my0, mw, mh, st.align, ink, v.t == V_STR ? cell->rich : 0, st);
        else {
            float base = st.valign == 1 ? my0 + spx * 0.85f + 1 : my0 + mh / 2 + spx * 0.36f;
            if (!(cell->rich && v.t == V_STR && text_rich(cell->rich, t, st, spx, tx, tw, base, ink)))
                gfx_text(face, spx, t, tx, base, ink);
        }
        gfx_clip(gx0, gy0, gw, gh);
    }
    if (!editing && has_choices(sh) && row_shown(ar) && col_shown(ac)) { /* the arrow beside a list cell */
        float bx = cell_sx(ac) + cw(ac), by = cell_sy(ar), bh = rh(ar);
        gfx_rect(bx, by, 14, bh, RGB(235, 235, 235));
        gfx_frame(bx, by, 14, bh, RGB(130, 130, 130));
        for (int k = 0; k < 4; k++)
            gfx_rect(bx + 3 + k, by + bh / 2 - 2 + k, 8 - 2 * k, 1, RGB(60, 60, 60));
    }
    for (int i = 0; i < sh->nnotes; i++) { /* a red corner marks a comment */
        const Note *q = &sh->notes[i];
        if (!row_shown(q->r) || !col_shown(q->c)) continue;
        float nx = cell_sx(q->c) + cw(q->c), ny = cell_sy(q->r);
        for (int k = 0; k < 7; k++)
            gfx_rect(nx - 7 + k, ny + k, 7 - k, 1, RGB(214, 40, 40));
    }
    /* charts */
    for (int i = 0; i < sh->nchart; i++) {
        Chart *ch = &sh->charts[i];
        float cx = gx0 + (ch->x - (abs_x(left_col) - (abs_x(EC) - abs_x(LC)))) * zoom,
              cy = gy0 + (ch->y - (abs_y(top_row) - (abs_y(ER) - abs_y(LR)))) * zoom;
        draw_chart(ch, cx, cy, ch->w * zoom, ch->h * zoom, i == sel_chart);
    }
    /* the extra ranges, while the selection they go with stands */
    if (nextra) {
        int now[5] = {B.active, sr, sc, ar, ac};
        if (drag == D_CELLS)
            memcpy(extra_sig, now, sizeof now);
        else if (memcmp(extra_sig, now, sizeof now))
            nextra = 0;
    }
    for (int i = 0; i < nextra; i++) {
        int y1 = extra[i].r1, y2 = extra[i].r2, x1 = extra[i].c1, x2 = extra[i].c2;
        if (!row_shown(y2) || !col_shown(x2)) continue;
        float ex = row_shown(y1) && col_shown(x1) ? cell_sx(x1) : gx0;
        float ey = row_shown(y1) ? cell_sy(y1) : gy0;
        gfx_rect(ex, ey, cell_sx(x2) + cw(x2) - ex, cell_sy(y2) + rh(y2) - ey, COL(33, 115, 70, 60));
    }
    /* selection */
    int r1 = rmin(), r2 = rmax(), c1 = cmin(), c2 = cmax();
    float sx1 = cell_sx(c1), sy1 = cell_sy(r1), sx2 = cell_sx(c2) + cw(c2), sy2 = cell_sy(r2) + rh(r2);
    if (!row_shown(r1)) sy1 = gy0 - 4000;
    if (!col_shown(c1)) sx1 = gx0 - 4000;
    /* an end scrolled away stops at the frozen edge, or is off the screen with the start */
    if (!row_shown(r2)) sy2 = row_shown(r1) ? cell_sy(r2) : gy0 - 4000;
    if (!col_shown(c2)) sx2 = col_shown(c1) ? cell_sx(c2) : gx0 - 4000;
    if ((r1 != r2 || c1 != c2) && !merge_at(ar, ac)) { /* a merged block is one cell */
        u32 tint = COL(33, 115, 70, 36);
        if (row_shown(ar) && col_shown(ac)) { /* around the active cell, which keeps its own looks */
            float ax = cell_sx(ac), ay = cell_sy(ar), bx = ax + cw(ac), by = ay + rh(ar);
            if (ay > sy1) gfx_rect(sx1, sy1, sx2 - sx1, ay - sy1, tint);
            if (sy2 > by) gfx_rect(sx1, by, sx2 - sx1, sy2 - by, tint);
            if (ax > sx1) gfx_rect(sx1, ay, ax - sx1, by - ay, tint);
            if (sx2 > bx) gfx_rect(bx, ay, sx2 - bx, by - ay, tint);
        } else
            gfx_rect(sx1, sy1, sx2 - sx1, sy2 - sy1, tint);
    }
    if (show_trace) draw_trace(sh);
    if (sel_chart < 0) {
        gfx_frame(sx1, sy1, sx2 - sx1, sy2 - sy1, C_GREEN);
        gfx_frame(sx1 + 1, sy1 + 1, sx2 - sx1 - 2, sy2 - sy1 - 2, C_GREEN);
        gfx_frame(sx1 - 1, sy1 - 1, sx2 - sx1 + 2, sy2 - sy1 + 2, C_GREEN);
        gfx_rect(sx2 - 3, sy2 - 3, 6, 6, C_GREEN);
    }
    if (drag == D_MOVE && (move_r != fill_r1 || move_c != fill_c1)) {
        float x = cell_sx(move_c), y = cell_sy(move_r);
        float x2 = cell_sx(move_c + fill_c2 - fill_c1) + cw(move_c + fill_c2 - fill_c1);
        float y2 = cell_sy(move_r + fill_r2 - fill_r1) + rh(move_r + fill_r2 - fill_r1);
        gfx_frame(x, y, x2 - x, y2 - y, RGB(120, 120, 120));
        gfx_frame(x + 1, y + 1, x2 - x - 2, y2 - y - 2, RGB(120, 120, 120));
    }
    if (SH()->nparea) {
        const Merge *m = &SH()->parea[0];
        float x = cell_sx(m->c1), y = cell_sy(m->r1);
        gfx_frame(x, y, cell_sx(m->c2) + cw(m->c2) - x, cell_sy(m->r2) + rh(m->r2) - y, RGB(110, 110, 110));
    }
    const Note *q = note_at(ar, ac);
    if (q && !editing && row_shown(ar) && col_shown(ac)) draw_note(q->text, gx0, gy0, gw, gh);
    /* in-cell editor */
    if (editing && row_shown(ar) && col_shown(ac)) {
        if (strchr(ebuf, '\n')) {
            draw_lines_editor(fpx);
        } else {
            float ax = cell_sx(ac), ay = cell_sy(ar), w = fmaxf(cw(ac), gfx_text_w(0, fpx, ebuf) + 10);
            gfx_rect(ax, ay, w, rh(ar), C_WHITE);
            gfx_frame(ax, ay, w, rh(ar), C_GREEN);
            float base = ay + rh(ar) - (rh(ar) - fpx * 0.72f) / 2 - 1;
            const char *rest = ac_rest();
            if (!rest) rest = fn_rest();
            if (rest) {
                float tw = gfx_text_w(0, fpx, ebuf), rw = gfx_text_w(0, fpx, rest);
                if (ax + tw + rw + 8 > ax + w) {
                    gfx_rect(ax + w, ay, tw + rw + 8 - w, rh(ar), C_WHITE);
                    gfx_frame(ax, ay, tw + rw + 8, rh(ar), C_GREEN);
                }
                gfx_rect(ax + 3 + tw, ay + 2, rw, rh(ar) - 4, RGB(184, 212, 250));
                gfx_text(0, fpx, rest, ax + 3 + tw, base, RGB(60, 60, 60));
            }
            gfx_text(0, fpx, ebuf, ax + 3, base, RGB(0, 0, 0));
            char tmp[600];
            snprintf(tmp, sizeof tmp, "%.*s", ecur, ebuf);
            if ((ui.frame / 30) % 2 == 0)
                gfx_rect(ax + 3 + gfx_text_w(0, fpx, tmp), ay + 2, 1, rh(ar) - 4, RGB(0, 0, 0));
            draw_arg_hint(ax, ay, rh(ar));
        }
    }
    gfx_unclip();
    /* headers */
    if (show_head) {
        gfx_rect(0, gy0 - HDR_H, gx0 + gw, HDR_H, C_HDR);
        gfx_rect(0, gy0, gx0, gh, C_HDR);
        x = gx0;
        gfx_clip(gx0, gy0 - HDR_H, gw, HDR_H);
        for (int c = first_col(); c <= lastc; c = next_col(c)) {
            float w = cw(c);
            char t[4];
            col_header_label(c, t);
            int in = c >= c1 && c <= c2;
            if (in) gfx_rect(x, gy0 - HDR_H, w, HDR_H, RGB(202, 224, 210));
            gfx_line(x + w, gy0 - HDR_H, x + w, gy0, RGB(190, 190, 190));
            for (int d = 0; d < sh->clevel[c] && d < 4 && w > 0; d++)
                gfx_rect(x, gy0 - HDR_H + 1 + d * 3, w, 2, RGB(16, 124, 65));
            if (w > 0)
                gfx_text(in ? FACE(0, 1, 0) : 0, 12, t, x + (w - gfx_text_w(0, 12, t)) / 2, gy0 - 5,
                         in ? RGB(23, 85, 50) : RGB(80, 80, 80));
            x += w;
        }
        gfx_clip(0, gy0, gx0, gh);
        y = gy0;
        for (int r = first_row(); r <= lastr; r = next_row(r)) {
            float h = rh(r);
            char t[8];
            snprintf(t, sizeof t, "%d", r + 1);
            int in = r >= r1 && r <= r2;
            if (in) gfx_rect(0, y, gx0, h, RGB(202, 224, 210));
            gfx_line(0, y + h, gx0, y + h, RGB(190, 190, 190));
            for (int d = 0; d < sh->rlevel[r] && d < 4 && h > 0; d++)
                gfx_rect(1 + d * 3, y, 2, h, RGB(16, 124, 65));
            if (h > 0)
                gfx_text(in ? FACE(0, 1, 0) : 0, 12, t, (gx0 - gfx_text_w(0, 12, t)) / 2, y + h / 2 + 4,
                         in ? RGB(23, 85, 50) : RGB(80, 80, 80));
            y += h;
        }
        gfx_unclip();
        gfx_line(0, gy0 - HDR_H, gx0 + gw, gy0 - HDR_H, RGB(190, 190, 190));
    }
}

static void draw_formula_bar(void)
{
    float y = fb_y(), W = gfx_w();
    gfx_rect(0, y, W, FB_H, C_RIBBON);
    gfx_line(0, y + FB_H - 1, W, y + FB_H - 1, C_LINE);
    char nm[24];
    ref_str(ar, ac, nm);
    if (rmin() != rmax() || cmin() != cmax()) {
        char a[16], b[16];
        ref_str(rmin(), cmin(), a);
        ref_str(rmax(), cmax(), b);
        snprintf(nm, sizeof nm, "%s:%s", a, b);
    }
    if (name_of_selection() >= 0) snprintf(nm, sizeof nm, "%.11s", B.names[name_of_selection()].name);
    if (ui_btn(4, y + 2, 76, FB_H - 4, "", 0, 11, 0, 1) && !editing) ui_osk("Name or cell", "", 0, 31, on_osk_namebox);
    gfx_rect(4, y + 2, 76, FB_H - 4, C_WHITE);
    gfx_frame(4, y + 2, 76, FB_H - 4, RGB(190, 190, 190));
    gfx_text(0, 12, nm, 8, y + 15, C_TEXT);
    gfx_text(0, 12, "fx", 90, y + 15, RGB(120, 120, 120));
    float fx = 108;
    gfx_rect(fx, y + 2, W - fx - 4, FB_H - 4, C_WHITE);
    gfx_frame(fx, y + 2, W - fx - 4, FB_H - 4, RGB(190, 190, 190));
    char t[600];
    if (editing)
        snprintf(t, sizeof t, "%s", ebuf);
    else
        cell_input_text(SH(), ar, ac, t, sizeof t);
    gfx_clip(fx + 2, y + 2, W - fx - 8, FB_H - 4);
    for (char *p = t; *p; p++)
        if (*p == '\n') *p = ' ';
    gfx_text(0, 12, t, fx + 5, y + 15, RGB(0, 0, 0));
    gfx_unclip();
    if (ui_hover(fx, y, W - fx, FB_H) && ui.click) {
        ui_consume();
        char cur[600];
        if (editing)
            snprintf(cur, sizeof cur, "%s", ebuf);
        else if (cell_too_long(ar, ac))
            return;
        else
            cell_input_text(SH(), ar, ac, cur, sizeof cur);
        editing = 0;
        ui_osk("Cell contents", cur, 0, 500, on_osk_cell);
    }
}

static void draw_sheet_tabs(void)
{
    float y = gfx_h() - STATUS_H - TABS_H, W = gfx_w();
    gfx_rect(0, y, W, TABS_H, RGB(240, 240, 240));
    gfx_line(0, y, W, y, C_LINE);
    float x = 6;
    if (B.s[B.active]->hidden) { /* hidden just now, or saved that way */
        int to = 0;
        while (to < B.n && B.s[to]->hidden)
            to++;
        if (to < B.n)
            select_sheet(to);
        else
            B.s[B.active]->hidden = 0;
    }
    static int tab_from = -1, tab_was_active;
    static float tab_x;
    int drop = -1;
    float drop_at = 0, menu_x = 0;
    float most = W; /* the widest a tab may be, so that they all stay within reach */
    int shown = 0;
    float room = W - 40, all = 0; /* 40 for the + button */
    for (int i = 0; i < B.n; i++)
        if (!B.s[i]->hidden) all += gfx_text_w(0, 12, B.s[i]->name) + 22, shown++;
    if (all > room && shown) most = room / shown;
    for (int i = 0; i < B.n; i++) {
        if (B.s[i]->hidden) continue;
        char label[sizeof B.s[i]->name + 3];
        snprintf(label, sizeof label, "%s", B.s[i]->name);
        float w = gfx_text_w(0, 12, label) + 22;
        const char *name = B.s[i]->name;
        int tail = (int)strlen(name) - 3; /* the end is what tells "Sales 1" from "Sales 2" */
        while (tail > 0 && (name[tail] & 0xC0) == 0x80)
            tail--;
        for (int n = tail; w > most && n > 1;) { /* cut from the middle, a whole character at a time */
            do
                n--;
            while (n > 1 && (name[n] & 0xC0) == 0x80);
            snprintf(label, sizeof label, "%.*s..%s", n, name, name + tail);
            w = gfx_text_w(0, 12, label) + 22;
        }
        if (tab_from >= 0 && ui.mx >= x && ui.mx < x + w) drop = i, drop_at = i > tab_from ? x + w - 1 : x - 2;
        if (i == tab_from) menu_x = x;
        int act = i == B.active, hv = ui_hover(x, y, w, TABS_H);
        if (act) {
            gfx_rect(x, y, w, TABS_H, C_WHITE);
            gfx_rect(x, y + TABS_H - 3, w, 3, C_GREEN);
        } else if (hv)
            gfx_rect(x, y, w, TABS_H, RGB(220, 220, 220));
        gfx_text(act ? FACE(0, 1, 0) : 0, 12, label, x + 11, y + 14, act ? RGB(23, 85, 50) : C_TEXT);
        if (B.s[i]->tab) gfx_rect(x + 2, y + 17, w - 4, 3, ((B.s[i]->tab & 0xFFFFFF) << 8) | 255);
        if (hv && ui.click) {
            ui_consume();
            tab_from = i;
            tab_was_active = act;
            tab_x = ui.mx;
            if (!act) {
                sview[B.active].top = top_row;
                sview[B.active].left = left_col;
                sview[B.active].ar = ar;
                sview[B.active].ac = ac;
                B.active = i;
                top_row = sview[i].top;
                left_col = sview[i].left;
                ar = sr = sview[i].ar;
                ac = sc = sview[i].ac;
                sel_chart = -1;
                editing = 0;
            }
        }
        x += w + 1;
    }
    if (tab_from >= 0) { /* dragged along the tabs it moves; pressed and let go on the open one gives its menu */
        int dragged = fabsf(ui.mx - tab_x) > 8;
        if (ui.held) {
            if (dragged && drop >= 0 && drop != tab_from) gfx_rect(drop_at, y, 3, TABS_H, RGB(23, 85, 50));
        } else {
            if (dragged && tab_from == B.active && ui.ctrl) { /* a copy, put there; onto itself or past the end too */
                int n = B.n, at = drop < 0 ? (ui.mx > tab_x ? n : 0) : drop >= tab_from ? drop + 1 : drop;
                duplicate_sheet();
                while (B.n > n && B.active > at)
                    swap_sheets(B.active, B.active - 1);
            } else if (dragged && drop >= 0 && drop != tab_from && tab_from == B.active) {
                ckpt();
                while (B.active != drop)
                    swap_sheets(B.active, B.active + (drop > B.active ? 1 : -1));
            } else if (!dragged && tab_was_active) {
                px_ = menu_x;
                py_ = y - 44;
                do_cmd(CMD_SHEETMENU, 0);
            }
            tab_from = -1;
        }
    }
    if (B.n < MAXSHEETS && ui_btn(x + 2, y + 2, 20, 16, "+", 0, 14, 0, 1)) do_cmd(CMD_ADDSHEET, 0);
}

static void status_draw(void)
{
    ui_statusbar_bg();
    float W = gfx_w(), y = gfx_h() - STATUS_H;
    char t[160];
    gfx_text(0, 11, editing ? (edit_enter ? "Enter" : "Edit") : "Ready", 8, y + 14, C_WHITE);
    int r1 = rmin(), r2 = rmax(), c1 = cmin(), c2 = cmax();
    const Link *to = link_at(ar, ac);
    const PickList *asks = r1 == r2 && c1 == c2 && !nextra ? list_at(SH(), ar, ac) : NULL;
    const char *prompt = asks ? list_msg_prompt(asks->msg) : "";
    if (prompt[0] && !to && !ui_toast_up()) { /* what the file says to type here */
        snprintf(t, sizeof t, "%.70s", prompt);
        for (char *c = t; *c; c++)
            if (*c == '\n') *c = ' ';
        gfx_text(0, 11, t, 60, y + 14, C_WHITE);
    } else if (to && r1 == r2 && c1 == c2 && !nextra) { /* where the current cell's link goes */
        snprintf(t, sizeof t, "%.56s", to->url);
        gfx_text(0, 11, t, 60, y + 14, C_WHITE);
    }
    if (r1 != r2 || c1 != c2 || nextra) {
        double sum = 0, lo = 0, hi = 0;
        int n = 0, filled = 0; /* numbers, and cells with anything in them */
        Sheet *sh = SH();
        for (int i = 0; i <= nextra; i++) {
            range_at(i, &r1, &r2, &c1, &c2);
            for (int r = r1; r <= r2 && r <= sh->maxr; r++)
                for (int c = c1; c <= c2 && c <= sh->maxc; c++)
                    if (sh->cells[r][c]) {
                        Val v = cell_value(sh, r, c);
                        filled += v.t != V_EMPTY;
                        if (v.t == V_NUM) {
                            sum += v.n;
                            if (!n || v.n < lo) lo = v.n;
                            if (!n || v.n > hi) hi = v.n;
                            n++;
                        }
                    }
        }
        if (!n && filled > 1) {
            snprintf(t, sizeof t, "Count: %d", filled);
            gfx_text(0, 11, t, 70, y + 14, C_WHITE);
        } else if (n) {
            snprintf(t, sizeof t, "Average: %.6g   Count: %d   Min: %.6g   Max: %.6g   Sum: %.10g", sum / n, filled, lo,
                     hi, sum);
            gfx_text(0, 11, t, 70, y + 14, C_WHITE);
        }
    } else {
        const char *ts = ui_toast_get();
        if (ts)
            gfx_text(0, 11, ts, 70, y + 14, RGB(255, 235, 150));
        else if (INPUT_KeyboardConnected())
            gfx_text(0, 11, "Keyboard", 70, y + 14, RGB(200, 255, 220));
    }
    float zx = W - 170;
    if (ui_btn(zx, y + 2, 16, 16, "-", 0, 12, 0, 1)) set_zoom(zoom - 0.1f);
    gfx_rect(zx + 20, y + 9, 90, 2, RGB(200, 230, 210));
    gfx_rect(zx + 20 + (zoom - 0.5f) / 2.0f * 90 - 2, y + 4, 4, 12, C_WHITE);
    if (ui_hover(zx + 20, y + 2, 90, 16) && ui.click) {
        set_zoom(0.5f + (ui.mx - zx - 20) / 90.0f * 2.0f);
        ui_consume();
    }
    if (ui_btn(zx + 114, y + 2, 16, 16, "+", 0, 12, 0, 1)) set_zoom(zoom + 0.1f);
    snprintf(t, sizeof t, "%d%%", (int)(zoom * 100 + 0.5f));
    gfx_text(0, 11, t, zx + 134, y + 14, C_WHITE);
}

/* ------------------------------------------------------------ pointer on grid */
static int drag_idx;
static float drag_ox, drag_oy;
static int drag_chart_x, drag_chart_y;
static int last_click_frame = -100, last_click_r, last_click_c;
static int vscroll_drag;

static int hit_col(float mx_)
{
    float x = grid_x0();
    for (int c = first_col(); c < MAXC; c = next_col(c)) {
        float w = cw(c);
        if (mx_ >= x && mx_ < x + w) return c;
        x += w;
        if (x > gfx_w()) break;
    }
    return -1;
}
static int hit_row(float my_)
{
    float y = grid_y0();
    for (int r = first_row(); r < MAXR; r = next_row(r)) {
        float h = rh(r);
        if (my_ >= y && my_ < y + h) return r;
        y += h;
        if (y > gfx_h()) break;
    }
    return -1;
}

/* is the pointer on the green outline, where a press picks the cells up? */
static int on_selection_border(float mx, float my)
{
    if (sel_chart >= 0 || editing || !row_shown(rmin()) || !col_shown(cmin())) return 0;
    float x1 = cell_sx(cmin()), y1 = cell_sy(rmin());
    float x2 = cell_sx(cmax()) + cw(cmax()), y2 = cell_sy(rmax()) + rh(rmax());
    if (mx < x1 - 3 || mx > x2 + 3 || my < y1 - 3 || my > y2 + 3) return 0;
    return mx <= x1 + 3 || mx >= x2 - 3 || my <= y1 + 3 || my >= y2 - 3;
}

static void ref_into_edit(int r, int c)
{
    char ref[16];
    ref_str(r, c, ref);
    int n = strlen(ebuf);
    if (n + (int)strlen(ref) < (int)sizeof ebuf - 1) {
        memmove(ebuf + ecur + strlen(ref), ebuf + ecur, n - ecur + 1);
        memcpy(ebuf + ecur, ref, strlen(ref));
        ecur += strlen(ref);
    }
}

static int formula_ref_mode(void)
{
    if (!editing || ebuf[0] != '=' || ecur == 0) return 0;
    return strchr("=+-*/(,:^&<>;", ebuf[ecur - 1]) != NULL;
}

/* a split's bar follows the pointer to the nearest edge of a row, and goes when it reaches the first; what the
 * lower pane shows stays where it is on the screen */
static void drag_split_rows(float my)
{
    Sheet *sh = SH();
    float y = grid_y0();
    int n = 0;
    while (n < 39 && sh->lead_r + n < MAXR - 2 && y + rh(sh->lead_r + n) / 2 < my)
        y += rh(sh->lead_r + n++);
    if (n == FR) return;
    top_row = FR ? top_row + n - FR : sh->lead_r + n;
    FR = (u8)n;
    if (!n)
        top_row = sh->lead_r;
    else if (top_row < sh->lead_r + n)
        top_row = sh->lead_r + n;
}
static void drag_split_cols(float mx)
{
    Sheet *sh = SH();
    float x = grid_x0();
    int n = 0;
    while (n < 19 && sh->lead_c + n < MAXC - 2 && x + cw(sh->lead_c + n) / 2 < mx)
        x += cw(sh->lead_c + n++);
    if (n == FC) return;
    left_col = FC ? left_col + n - FC : sh->lead_c + n;
    FC = (u8)n;
    if (!n)
        left_col = sh->lead_c;
    else if (left_col < sh->lead_c + n)
        left_col = sh->lead_c + n;
}
/* a bar that was dragged away takes its pane with it */
static void split_dropped(void)
{
    Sheet *sh = SH();
    if (!FR) sh->lead_r = 0;
    if (!FC) sh->lead_c = 0;
    if (!FR && !FC) sh->split = 0;
    want_visible = 1;
}
static void grid_pointer(void)
{
    if (ui.click && ui.cursor_on && watch_click(ui.mx, ui.my)) {
        ui_consume();
        return;
    }
    Sheet *sh = SH();
    float mx = ui.mx, my = ui.my;
    int gx0 = grid_x0(), gy0 = grid_y0(), gw = grid_w(), gh = grid_h();
    int in_grid = ui.cursor_on && mx >= gx0 && mx < gx0 + gw && my >= gy0 && my < gy0 + gh;
    int in_colh = show_head && ui.cursor_on && my >= gy0 - HDR_H && my < gy0 && mx >= gx0 && mx < gx0 + gw;
    int in_rowh = show_head && ui.cursor_on && mx < gx0 && my >= gy0 && my < gy0 + gh;
    int in_corner = show_head && ui.cursor_on && mx < gx0 && my >= gy0 - HDR_H && my < gy0;
    if (ui.click && sh->split && in_grid) {
        int over_r = FR && fabsf(my - (cell_sy(ER - 1) + rh(ER - 1))) <= 4;
        int over_c = FC && fabsf(mx - (cell_sx(EC - 1) + cw(EC - 1))) <= 4;
        if (over_r || over_c) {
            static unsigned bar_frame;
            static int bar_last;
            int which = over_r ? D_SPLITR : D_SPLITC;
            if (editing) end_edit(1, 0, 0);
            if (bar_last == which && ui.frame - bar_frame < 25) { /* a second click takes it away */
                if (over_r)
                    top_row = sh->lead_r, FR = 0;
                else
                    left_col = sh->lead_c, FC = 0;
                split_dropped();
                bar_last = D_NONE;
            } else {
                drag = which;
                bar_last = which;
                bar_frame = ui.frame;
            }
            ui_consume();
            return;
        }
    }
    if (ui.click) {
        if (in_corner) {
            sr = sc = 0;
            ar = sh->maxr < 0 ? 0 : sh->maxr;
            ac = sh->maxc < 0 ? 0 : sh->maxc;
            ui_consume();
        } else if (in_colh) {
            /* near a boundary -> resize */
            float x = gx0;
            int hit = -1, resize = -1;
            for (int c = first_col(); c < MAXC; c = next_col(c)) {
                float w = cw(c);
                if (fabsf(mx - (x + w)) < 4) resize = c;
                if (mx >= x && mx < x + w) hit = c;
                x += w;
                if (x > gx0 + gw) break;
            }
            if (resize >= 0) {
                static unsigned edge_frame;
                static int edge_col = -1;
                if (edge_col == resize && ui.frame - edge_frame < 25) { /* a second click fits it */
                    edge_col = -1;
                    autofit_cols(resize, resize);
                    return;
                }
                edge_col = resize;
                edge_frame = ui.frame;
                drag = D_COLW;
                drag_idx = resize;
                ckpt();
            } else if (hit >= 0) {
                editing = 0;
                sr = 0;
                ar = MAXR - 1;
                sc = ac = hit;
                drag = D_COLS;
                drag_idx = hit;
                sel_chart = -1;
            }
            ui_consume();
        } else if (in_rowh) {
            float y = gy0;
            int hit = -1, resize = -1;
            for (int r = first_row(); r < MAXR; r = next_row(r)) {
                float h = rh(r);
                if (fabsf(my - (y + h)) < 4) resize = r;
                if (my >= y && my < y + h) hit = r;
                y += h;
                if (y > gy0 + gh) break;
            }
            if (resize >= 0) {
                static unsigned edge_frame;
                static int edge_row = -1;
                if (edge_row == resize && ui.frame - edge_frame < 25) { /* a second click fits it */
                    edge_row = -1;
                    autofit_row(resize);
                    return;
                }
                edge_row = resize;
                edge_frame = ui.frame;
                drag = D_ROWH;
                drag_idx = resize;
                ckpt();
            } else if (hit >= 0) {
                editing = 0;
                sc = 0;
                ac = MAXC - 1;
                sr = ar = hit;
                drag = D_ROWS;
                drag_idx = hit;
                sel_chart = -1;
            }
            ui_consume();
        } else if (in_grid) {
            ui_consume();
            /* charts first (topmost last) */
            int hitc = -1, resz = 0;
            for (int i = sh->nchart - 1; i >= 0; i--) {
                Chart *ch = &sh->charts[i];
                float cx = gx0 + (ch->x - (abs_x(left_col) - (abs_x(EC) - abs_x(LC)))) * zoom,
                      cy = gy0 + (ch->y - (abs_y(top_row) - (abs_y(ER) - abs_y(LR)))) * zoom, w = ch->w * zoom,
                      h = ch->h * zoom;
                if (mx >= cx && mx < cx + w && my >= cy && my < cy + h) {
                    hitc = i;
                    resz = mx > cx + w - 12 && my > cy + h - 12;
                    drag_ox = mx - cx;
                    drag_oy = my - cy;
                    break;
                }
            }
            /* the arrow beside a list cell sits over its neighbour */
            if (hitc < 0 && !editing && has_choices(sh) && row_shown(ar) && col_shown(ac)) {
                float bx = cell_sx(ac) + cw(ac), by = cell_sy(ar);
                if (mx >= bx && mx < bx + 14 && my >= by && my < by + rh(ar)) {
                    pick_menu(bx, by + rh(ar));
                    return;
                }
            }
            if (hitc >= 0) {
                static unsigned last_chart_frame;
                int twice = sel_chart == hitc && ui.frame - last_chart_frame < 25;
                last_chart_frame = ui.frame;
                if (editing) end_edit(1, 0, 0);
                sel_chart = hitc;
                if (twice && sh->charts[hitc].type != CHART_PICTURE) { /* a second click renames it */
                    drag = D_NONE;
                    ui_osk("Chart title (empty for automatic)", sh->charts[hitc].title, 0, 63, on_osk_chart_title);
                    return;
                }
                ckpt();
                drag = resz ? D_CHART_SIZE : D_CHART_MOVE;
                drag_idx = hitc;
                drag_chart_x = sh->charts[hitc].x;
                drag_chart_y = sh->charts[hitc].y;
            } else if (sel_chart < 0 && !editing && row_shown(rmax()) && col_shown(cmax()) &&
                       fabsf(mx - (cell_sx(cmax()) + cw(cmax()))) <= 5 &&
                       fabsf(my - (cell_sy(rmax()) + rh(rmax()))) <= 5) {
                static unsigned last_handle_frame;
                int twice = ui.frame - last_handle_frame < 25;
                last_handle_frame = ui.frame;
                fill_r1 = rmin(), fill_r2 = rmax(), fill_c1 = cmin(), fill_c2 = cmax();
                drag = D_FILL;
                if (twice) { /* down as far as the column beside it goes */
                    int beside = fill_c1 > 0 && cell_nonempty(fill_r1, fill_c1 - 1) ? fill_c1 - 1 : fill_c2 + 1;
                    int end = fill_r2;
                    while (beside < MAXC && end + 1 < MAXR && cell_nonempty(end + 1, beside))
                        end++;
                    drag = D_NONE;
                    if (end > fill_r2) {
                        fill_to(fill_r1, end, fill_c1, fill_c2);
                        sr = fill_r1, sc = fill_c1, ar = end, ac = fill_c2;
                    }
                }
            } else if (on_selection_border(mx, my)) { /* pick the block up */
                fill_r1 = rmin(), fill_r2 = rmax(), fill_c1 = cmin(), fill_c2 = cmax();
                grab_r = hit_row(my), grab_c = hit_col(mx);
                move_r = fill_r1, move_c = fill_c1;
                drag = D_MOVE;
            } else {
                int c = hit_col(mx), r = hit_row(my);
                if (c >= 0 && r >= 0) {
                    sel_chart = -1;
                    if (formula_ref_mode()) {
                        ref_into_edit(r, c);
                    } else {
                        if (editing) end_edit(1, 0, 0);
                        int dbl = ui.frame - last_click_frame < 25 && r == last_click_r && c == last_click_c;
                        last_click_frame = ui.frame;
                        last_click_r = r;
                        last_click_c = c;
                        if (ui.ctrl && !ui.shift && nextra < MAXEXTRA) {
                            extra[nextra].r1 = rmin(), extra[nextra].r2 = rmax();
                            extra[nextra].c1 = cmin(), extra[nextra].c2 = cmax();
                            nextra++;
                        } else
                            nextra = 0;
                        ar = r;
                        ac = c;
                        if (!ui.shift) {
                            sr = r;
                            sc = c;
                        }
                        drag = D_CELLS;
                        if (dbl && !cell_too_long(r, c)) {
                            char cur[600];
                            cell_input_text(sh, r, c, cur, sizeof cur);
                            drag = D_NONE;
                            if (INPUT_KeyboardConnected())
                                start_edit(0, cur);
                            else
                                ui_osk("Cell contents", cur, 0, 500, on_osk_cell);
                        }
                    }
                }
            }
        }
    }
    if (drag) {
        if (!ui.held) {
            if (drag == D_FILL) fill_to(rmin(), rmax(), cmin(), cmax());
            if (drag == D_CELLS && painting) brush_paint();
            if (drag == D_MOVE) {
                if (move_r != fill_r1 || move_c != fill_c1) {
                    ckpt();
                    if (ui.ctrl) { /* a copy: work from the far side so an overlap is read before it is written */
                        Sheet *sh = SH();
                        int h = fill_r2 - fill_r1 + 1, w = fill_c2 - fill_c1 + 1;
                        for (int i = 0; i < h; i++)
                            for (int j = 0; j < w; j++) {
                                int y = move_r > fill_r1 ? h - 1 - i : i, x = move_c > fill_c1 ? w - 1 - j : j;
                                copy_cell(sh, fill_r1 + y, fill_c1 + x, move_r + y, move_c + x);
                            }
                        sheet_extent(sh);
                    } else
                        sheet_move(SH(), fill_r1, fill_c1, fill_r2, fill_c2, SH(), move_r, move_c);
                    book_touch();
                    sr = move_r, sc = move_c;
                    ar = move_r + fill_r2 - fill_r1, ac = move_c + fill_c2 - fill_c1;
                } else if (grab_r >= 0 && grab_c >= 0) /* not dragged: an ordinary click */
                    ar = sr = grab_r, ac = sc = grab_c;
            }
            if (drag == D_SPLITR || drag == D_SPLITC) split_dropped();
            drag = D_NONE;
            if (sh->nchart) {
            }
        } else
            switch (drag) {
            case D_SPLITR:
                drag_split_rows(my);
                break;
            case D_SPLITC:
                drag_split_cols(mx);
                break;
            case D_CELLS: {
                int c = hit_col(mx), r = hit_row(my);
                if (in_grid || my >= gy0) {
                    if (c >= 0) ac = c;
                    if (r >= 0) ar = r;
                }
                if (my < gy0 + 4 && top_row > 0) top_row--;
                if (my > gy0 + gh - 4 && top_row < MAXR - 2) top_row++;
                if (mx < gx0 + 4 && left_col > 0 && ui.frame % 6 == 0) left_col--;
                if (mx > gx0 + gw - 4 && left_col < MAXC - 2 && ui.frame % 6 == 0) left_col++;
                break;
            }
            case D_MOVE: {
                int c = hit_col(mx), r = hit_row(my);
                int h = fill_r2 - fill_r1, w = fill_c2 - fill_c1;
                if (r >= 0 && c >= 0 && grab_r >= 0 && grab_c >= 0) {
                    /* keep hold of the block by the same spot */
                    int from_r = grab_r < fill_r1 ? fill_r1 : grab_r > fill_r2 ? fill_r2 : grab_r;
                    int from_c = grab_c < fill_c1 ? fill_c1 : grab_c > fill_c2 ? fill_c2 : grab_c;
                    if (r != grab_r || c != grab_c) {
                        move_r = r - (from_r - fill_r1);
                        move_c = c - (from_c - fill_c1);
                    } else
                        move_r = fill_r1, move_c = fill_c1;
                    move_r = move_r < 0 ? 0 : move_r > MAXR - 1 - h ? MAXR - 1 - h : move_r;
                    move_c = move_c < 0 ? 0 : move_c > MAXC - 1 - w ? MAXC - 1 - w : move_c;
                }
                if (my < gy0 + 4 && top_row > 0) top_row--;
                if (my > gy0 + gh - 4 && top_row < MAXR - 2) top_row++;
                if (mx < gx0 + 4 && left_col > 0 && ui.frame % 6 == 0) left_col--;
                if (mx > gx0 + gw - 4 && left_col < MAXC - 2 && ui.frame % 6 == 0) left_col++;
                break;
            }
            case D_FILL: { /* grows whichever way the pointer has gone furthest */
                int c = hit_col(mx), r = hit_row(my);
                if (r >= 0 && c >= 0) {
                    /* how far outside the source, ignoring the few pixels the handle itself covers */
                    float below = my - (cell_sy(fill_r2) + rh(fill_r2)) - 6, above = cell_sy(fill_r1) - my - 6;
                    float right = mx - (cell_sx(fill_c2) + cw(fill_c2)) - 6, left = cell_sx(fill_c1) - mx - 6;
                    float v = fmaxf(below, above), h = fmaxf(right, left);
                    sr = fill_r1, sc = fill_c1, ar = fill_r2, ac = fill_c2;
                    if (v > 0 && v >= h) {
                        if (r > fill_r2)
                            ar = r;
                        else if (r < fill_r1)
                            sr = fill_r2, ar = r;
                    } else if (h > 0) {
                        if (c > fill_c2)
                            ac = c;
                        else if (c < fill_c1)
                            sc = fill_c2, ac = c;
                    }
                }
                if (my < gy0 + 4 && top_row > 0) top_row--;
                if (mx < gx0 + 4 && left_col > 0 && ui.frame % 6 == 0) left_col--;
                if (my > gy0 + gh - 4 && top_row < MAXR - 2) top_row++;
                if (mx > gx0 + gw - 4 && left_col < MAXC - 2 && ui.frame % 6 == 0) left_col++;
                break;
            }
            case D_COLS: {
                int c = hit_col(mx);
                if (c >= 0) ac = c;
                break;
            }
            case D_ROWS: {
                int r = hit_row(my);
                if (r >= 0) ar = r;
                break;
            }
            case D_COLW: {
                float x = cell_sx(drag_idx);
                float w = (mx - x) / zoom;
                if (w < 8) w = 8;
                if (w > 400) w = 400;
                sh->colw[drag_idx] = w;
                book_modified = 1;
                break;
            }
            case D_ROWH: {
                float y = cell_sy(drag_idx);
                float h = (my - y) / zoom;
                if (h < 8) h = 8;
                if (h > 300) h = 300;
                sh->rowh[drag_idx] = h;
                book_modified = 1;
                break;
            }
            case D_CHART_MOVE: {
                if (drag_idx < 0 || drag_idx >= sh->nchart) {
                    drag = D_NONE;
                    break;
                }
                Chart *ch = &sh->charts[drag_idx];
                ch->x = (int)((mx - drag_ox - gx0) / zoom + (abs_x(left_col) - (abs_x(EC) - abs_x(LC))));
                ch->y = (int)((my - drag_oy - gy0) / zoom + (abs_y(top_row) - (abs_y(ER) - abs_y(LR))));
                if (ch->x < 0) ch->x = 0;
                if (ch->y < 0) ch->y = 0;
                book_modified = 1;
                break;
            }
            case D_CHART_SIZE: {
                if (drag_idx < 0 || drag_idx >= sh->nchart) {
                    drag = D_NONE;
                    break;
                }
                Chart *ch = &sh->charts[drag_idx];
                float cx = gx0 + (ch->x - (abs_x(left_col) - (abs_x(EC) - abs_x(LC)))) * zoom,
                      cy = gy0 + (ch->y - (abs_y(top_row) - (abs_y(ER) - abs_y(LR)))) * zoom;
                if (ch->type == CHART_PICTURE) { /* keeps its shape */
                    int pw = 0, ph = 0, w = (int)((mx - cx) / zoom);
                    long n = 0;
                    const u8 *data = book_pic(ch->r1, &n);
                    if (w < 24) w = 24;
                    if (data && image_size(data, n, &pw, &ph) && pw > 0) {
                        ch->w = w;
                        ch->h = (int)fmaxf((float)w * ph / pw, 8);
                    }
                } else {
                    ch->w = (int)((mx - cx) / zoom);
                    ch->h = (int)((my - cy) / zoom);
                    if (ch->w < 100) ch->w = 100;
                    if (ch->h < 70) ch->h = 70;
                }
                book_modified = 1;
                break;
            }
            }
    }
    (void)drag_chart_x;
    (void)drag_chart_y;
}

/* ------------------------------------------------------------ keyboard */
static void edit_key(const input_key_event *ev)
{
    int ctrl = ev->mods & INPUT_MOD_CTRL, shift = ev->mods & INPUT_MOD_SHIFT;
    int n = strlen(ebuf);
    if (ev->code == 0x42 && ebuf[0] == '=') { /* F9: the formula becomes what it gives; Esc brings the old cell back */
        char got[256];
        if (sheet_preview(SH(), ar, ac, ebuf + 1, got, sizeof got)) {
            snprintf(ebuf, sizeof ebuf, "%s", got);
            ecur = strlen(ebuf);
        } else
            ui_toast("That formula has an error in it, so it has no value yet.");
        return;
    }
    if (ev->code == 0x3D && ebuf[0] == '=') { /* F4: A1 -> $A$1 -> A1 */
        int e = ecur, s = ecur;
        while (s > 0 && ((ebuf[s - 1] >= '0' && ebuf[s - 1] <= '9') || ebuf[s - 1] == '$' ||
                         ((ebuf[s - 1] | 32) >= 'a' && (ebuf[s - 1] | 32) <= 'z')))
            s--;
        char plain[24], out[32];
        int k = 0, had = 0, o = 0;
        for (int i = s; i < e && k < 20; i++)
            if (ebuf[i] == '$')
                had = 1;
            else
                plain[k++] = ebuf[i];
        plain[k] = 0;
        int r, c;
        if (!k || ref_parse(plain, &r, &c) != 0) return;
        for (int i = 0; i < k; i++) {
            if (!had && (i == 0 || (plain[i] <= '9' && plain[i - 1] > '9'))) out[o++] = '$';
            out[o++] = plain[i];
        }
        if (n - (e - s) + o >= (int)sizeof ebuf) return;
        memmove(ebuf + s + o, ebuf + e, n - e + 1);
        memcpy(ebuf + s, out, o);
        ecur = s + o;
        return;
    }
    if (ctrl && (ev->mods & INPUT_MOD_SHIFT) && (ev->code == 0x28 || ev->code == 0x58) && ebuf[0] == '=') {
        /* Ctrl+Shift+Enter: one formula across the selected block, each cell showing its share of the answer */
        int r2 = fill_r2 < MAXR ? fill_r2 : MAXR - 1, c2 = fill_c2 < MAXC ? fill_c2 : MAXC - 1;
        int rows = r2 - fill_r1 + 1, cols = c2 - fill_c1 + 1;
        if (rows * cols > 500) {
            ui_toast("An array formula can cover 500 cells at most.");
            return;
        }
        editing = 0;
        ckpt();
        sheet_set_input(SH(), fill_r1, fill_c1, ebuf);
        Cell *first = sheet_cell(SH(), fill_r1, fill_c1, 0);
        if (first && first->isf && rows * cols > 1) {
            first->arows = rows, first->acols = cols;
            sheet_array_fill(SH(), fill_r1, fill_c1);
        }
        sr = fill_r1, sc = fill_c1, ar = r2, ac = c2;
        book_touch();
        return;
    }
    if (ctrl && (ev->code == 0x28 || ev->code == 0x58)) { /* Ctrl+Enter: the same into every selected cell */
        editing = 0;
        ckpt();
        for (int r = fill_r1; r <= fill_r2 && r < MAXR; r++)
            for (int c = fill_c1; c <= fill_c2 && c < MAXC; c++)
                sheet_set_input(SH(), r, c, ebuf);
        sr = fill_r1, sc = fill_c1, ar = fill_r2, ac = fill_c2;
        book_touch();
        return;
    }
    switch (ev->code) {
    case 0x28:
    case 0x58: {
        if (ev->mods & INPUT_MOD_ALT) { /* a new line inside the cell */
            int len = (int)strlen(ebuf);
            if (len + 1 < (int)sizeof ebuf) {
                memmove(ebuf + ecur + 1, ebuf + ecur, len - ecur + 1);
                ebuf[ecur++] = '\n';
                edit_enter = 0;
            }
            return;
        }
        int back = !shift && tabbing() ? tab_from : -1;
        end_edit(1, shift ? -1 : 1, 0);
        if (back >= 0) enter_back(back);
        return;
    }
    case 0x2B: {
        const char *name = shift ? NULL : fn_rest();
        if (name && strlen(ebuf) + strlen(name) < sizeof ebuf) { /* Tab takes the suggestion */
            strcat(ebuf, name);
            ecur = (int)strlen(ebuf);
            return;
        }
        int from = tabbing() ? tab_from : ac;
        end_edit(1, 0, shift ? -1 : 1);
        tab_note(from);
        return;
    }
    case 0x29:
        end_edit(0, 0, 0);
        editing = 0;
        return;
    case 0x2A:
        if (ac_rest()) { /* first press drops the suggestion */
            ac_off = 1;
            return;
        }
        if (ecur > 0) {
            int from = char_left(ebuf, ecur);
            memmove(ebuf + from, ebuf + ecur, n - ecur + 1);
            ecur = from;
        }
        return;
    case 0x4C:
        ac_off = 1;
        if (ecur < n) {
            int to = char_right(ebuf, ecur);
            memmove(ebuf + ecur, ebuf + to, n - to + 1);
        }
        return;
    case 0x50:
        if (edit_enter)
            end_edit(1, 0, -1);
        else if (ecur > 0)
            ecur = char_left(ebuf, ecur);
        return;
    case 0x4F:
        if (edit_enter)
            end_edit(1, 0, 1);
        else if (ecur < n)
            ecur = char_right(ebuf, ecur);
        return;
    case 0x52:
        if (edit_enter) end_edit(1, -1, 0);
        return;
    case 0x51:
        if (edit_enter) end_edit(1, 1, 0);
        return;
    case 0x4A:
        ecur = 0;
        return;
    case 0x4D:
        ecur = n;
        return;
    }
    if (ev->ch >= 32 && ev->ch < 127 && !(ev->mods & (INPUT_MOD_CTRL | INPUT_MOD_ALT | INPUT_MOD_GUI)) &&
        n < (int)sizeof ebuf - 2) {
        memmove(ebuf + ecur + 1, ebuf + ecur, n - ecur + 1);
        ebuf[ecur++] = ev->ch;
        ac_off = 0;
    }
}

static void jump(int dr, int dc, int extend) /* ctrl+arrow: to the edge of the data block */
{
    int r = ar, c = ac;
    int here = cell_nonempty(r, c), next = cell_nonempty(r + dr, c + dc);
    int stop = 0;
    while (!stop) {
        int nr_ = r + dr, nc_ = c + dc;
        if (nr_ < 0 || nr_ >= MAXR || nc_ < 0 || nc_ >= MAXC) break;
        int ne = cell_nonempty(nr_, nc_);
        if (here && next) {
            if (!ne)
                stop = 1;
            else {
                r = nr_;
                c = nc_;
            }
        } else {
            r = nr_;
            c = nc_;
            if (ne) stop = 1;
        }
    }
    ar = r;
    ac = c;
    if (!extend) {
        sr = ar;
        sc = ac;
    }
    want_visible = 1;
}

static void handle_key(const input_key_event *ev)
{
    if (ui_modal_active()) {
        ui_modal_key(ev->code, ev->ch);
        return;
    }
    if (ui_osk_active()) return;
    if (help_open) {
        if (ev->code == 0x4F && help_page + 1 < help_pages(NHELP))
            help_page++;
        else if (ev->code == 0x50 && help_page > 0)
            help_page--;
        else
            help_open = 0;
        return;
    }
    if ((ev->mods & INPUT_MOD_ALT) && !(ev->mods & INPUT_MOD_CTRL) && ev->ch < 128) { /* Alt+letter: ribbon tabs */
        static const struct {
            u8 code, tab;
        } keys[] = {{0x09, TAB_FILE},     {0x0B, TAB_HOME}, {0x11, TAB_INSERT},
                    {0x10, TAB_FORMULAS}, {0x04, TAB_DATA}, {0x1A, TAB_VIEW}};
        for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; i++) {
            if (ev->code != keys[i].code) continue;
            if (keys[i].tab == TAB_FILE) {
                backstage = 1;
                bs_page = 0;
                scan_files();
            } else {
                cur_tab = keys[i].tab;
                backstage = 0;
                ribbon_open = 1;
            }
            return;
        }
    }
    if ((ev->mods & INPUT_MOD_CTRL) && ev->code == 0x3A) { /* Ctrl+F1 folds the ribbon */
        ribbon_open = !ribbon_open;
        return;
    }
    if (backstage) {
        if (ev->code == 0x29) backstage = 0;
        if (bs_page == 1 &&
            recent_key(ev->code, ev->mods & (INPUT_MOD_CTRL | INPUT_MOD_ALT | INPUT_MOD_GUI) ? 0 : (u8)ev->ch, flist,
                       fcount, &fsel))
            request(A_OPEN, fsel);
        return;
    }
    if (ui_popup_active()) {
        ui_popup_key(ev->code);
        return;
    }
    if (editing) {
        edit_key(ev);
        return;
    }
    if (painting && ev->code == 0x29) { /* Esc puts the brush down */
        painting = 0;
        return;
    }
    if (SH()->split && (ev->mods & INPUT_MOD_CTRL) && (ev->mods & INPUT_MOD_ALT) && ev->code >= 0x4F &&
        ev->code <= 0x52) { /* Ctrl+Alt+arrows: the upper or left pane, never past where the other one starts */
        int down = ev->code == 0x51 ? 1 : ev->code == 0x52 ? -1 : 0;
        int over = ev->code == 0x4F ? 1 : ev->code == 0x50 ? -1 : 0;
        if (FR && down) {
            int to = SH()->lead_r + down;
            if (to >= 0 && to <= top_row - FR) SH()->lead_r = (u16)to;
        }
        if (FC && over) {
            int to = SH()->lead_c + over;
            if (to >= 0 && to <= left_col - FC) SH()->lead_c = (u16)to;
        }
        return;
    }
    if ((ev->mods & INPUT_MOD_ALT) && (ev->mods & INPUT_MOD_SHIFT) && !(ev->mods & INPUT_MOD_CTRL) &&
        (ev->code == 0x4F || ev->code == 0x50)) {        /* Alt+Shift+Right, Left: group, ungroup */
        int columns = rmin() == 0 && rmax() == MAXR - 1; /* columns when whole ones are selected, else rows */
        do_cmd(CMD_GROUP, (columns ? 4 : 0) + (ev->code == 0x50));
        return;
    }
    int ctrl = ev->mods & INPUT_MOD_CTRL, shift = ev->mods & INPUT_MOD_SHIFT;
    if (ctrl) {
        char c = ev->ch >= 'A' && ev->ch <= 'Z' ? ev->ch + 32 : ev->ch;
        if (c == 'v' && (ev->mods & INPUT_MOD_ALT)) { /* paste special, by the active cell */
            px_ = gfx_w() / 2 - 60;
            py_ = TITLE_H + TAB_H + 40;
            do_cmd(CMD_PASTEMENU, 0);
            return;
        }
        if (shift && (c == 'f' || c == 't' || c == 'v' || c == 'l' || c == 'e' || c == 'r' || c == 'w')) {
            if (c == 'f')
                do_cmd(CMD_PASTEFMT, 0);
            else if (c == 't')
                do_cmd(CMD_TRANSPOSE, 0);
            else if (c == 'v')
                do_cmd(CMD_PASTEVAL, 0);
            else if (c == 'w')
                do_cmd(CMD_AUTOFIT, 0);
            else
                do_cmd(CMD_ALIGN, c == 'l' ? AL_LEFT : c == 'e' ? AL_CENTER : AL_RIGHT);
            return;
        }
        if (c == 't' && !(ev->mods & INPUT_MOD_ALT)) { /* Ctrl+T: the selection as a table */
            do_cmd(CMD_ASTABLE, 0);
            return;
        }
        switch (c) {
        case 'p': /* Office prints here; the Wii makes a PDF */
            do_cmd(CMD_PDF, 0);
            return;
        case 'k':
            px_ = 200, py_ = 120;
            do_cmd(CMD_LINK, 0);
            return;
        case 'e':
            do_cmd(CMD_FLASH, 0);
            return;
        case 's':
            do_cmd(CMD_SAVE, 0);
            return;
        case 'o':
            do_cmd(CMD_OPEN, 0);
            return;
        case 'n':
            do_cmd(CMD_NEW, 0);
            return;
        case 'b':
            do_cmd(CMD_BOLD, 0);
            return;
        case 'i':
            do_cmd(CMD_ITALIC, 0);
            return;
        case '>':
            do_cmd(CMD_TEXTSIZE, 1);
            return;
        case '<':
            do_cmd(CMD_TEXTSIZE, -1);
            return;
        case '5':
            do_cmd(CMD_STRIKE, 0);
            return;
        case 'u':
            do_cmd(CMD_UL, 0);
            return;
        case 'c':
            do_cmd(CMD_COPY, 0);
            return;
        case 'x':
            do_cmd(CMD_CUT, 0);
            return;
        case 'v':
            do_cmd(CMD_PASTE, 0);
            return;
        case 'z':
            do_cmd(CMD_UNDO, 0);
            return;
        case 'y':
            do_cmd(CMD_REDO, 0);
            return;
        case 'f':
            do_cmd(CMD_FIND, 0);
            return;
        case 'h':
            do_cmd(CMD_REPLACE, 0);
            return;
        case '9':
        case '(':
            do_cmd(shift ? CMD_UNHIDE : CMD_HIDE, 1);
            return;
        case '0':
        case ')':
            do_cmd(shift ? CMD_UNHIDE : CMD_HIDE, 0);
            return;
        case '\'':
            do_cmd(shift ? CMD_COPYVALUP : CMD_COPYUP, 0);
            return;
        case '"':
            do_cmd(CMD_COPYVALUP, 0);
            return;
        case '&':
            do_cmd(CMD_BORDERSET, 2); /* outline */
            return;
        case '_':
            do_cmd(CMD_BORDERSET, 0);
            return;
        case '*':
            do_cmd(CMD_REGION, 0);
            return;
        case '8':
            if (shift) do_cmd(CMD_REGION, 0);
            return;
        case ':':
            do_cmd(CMD_TIME, 0);
            return;
        case 'm':
            do_cmd(CMD_MERGE, 0);
            return;
        case 'g':
            do_cmd(CMD_GOTO, 0);
            return;
        case '[':
            goto_precedent();
            return;
        case ']':
            goto_dependent();
            return;
        case ';':
            if ((ev->mods & INPUT_MOD_SHIFT))
                do_cmd(CMD_TIME, 0);
            else
                stamp_today();
            return;
        case ' ':
            do_cmd(CMD_SELCOL, 0);
            return;
        case '`':
            if (!(ev->mods & INPUT_MOD_SHIFT)) {
                do_cmd(CMD_FORMULAS, 0);
                return;
            }
            /* fall through */
        case '~':
            do_cmd(CMD_NUMFMT, NF_GENERAL);
            return;
        case '!':
            do_cmd(CMD_NUMFMT, NF_THOUSANDS2);
            return;
        case '$':
            do_cmd(CMD_NUMFMT, NF_CURRENCY);
            return;
        case '%':
            do_cmd(CMD_NUMFMT, NF_PERCENT0);
            return;
        case '#':
            do_cmd(CMD_NUMFMT, NF_DATE);
            return;
        case '@':
            do_cmd(CMD_NUMFMT, NF_TIME);
            return;
        case '^':
            do_cmd(CMD_NUMFMT, NF_SCI);
            return;
        case '+':
        case '=':
            do_cmd(CMD_INSERT, !(rmin() == 0 && rmax() == MAXR - 1));
            return;
        case '-':
            if (rmin() == 0 && rmax() == MAXR - 1)
                do_cmd(CMD_DELETE, 0);
            else
                do_cmd(CMD_DELETE, 1);
            return;
        case 'a':
            do_cmd(CMD_SELALL, 0);
            return;
        case 'd':
            if (picked_object()) /* a second one, just off the first */
                place_object(*picked_object(), picked_object()->x + 16, picked_object()->y + 16);
            else
                do_cmd(CMD_FILLDOWN, 0);
            return;
        case 'r':
            do_cmd(CMD_FILLRIGHT, 0);
            return;
        case 'q':
            do_cmd(CMD_EXIT, 0);
            return;
        }
        switch (ev->code) {
        case 0x37: { /* Ctrl+.: round the corners of what is selected */
            int r1 = sr < ar ? sr : ar, r2 = sr < ar ? ar : sr, c1 = sc < ac ? sc : ac, c2 = sc < ac ? ac : sc;
            int top = ar == r1, left = ac == c1;
            int nr = top ? (left ? r1 : r2) : (left ? r1 : r2), nc = top ? c2 : c1;
            ar = nr, ac = nc;
            sr = nr == r1 ? r2 : r1, sc = nc == c1 ? c2 : c1;
            want_visible = 1;
            return;
        }
        case 0x4B:
            do_cmd(CMD_SHEETSTEP, -1);
            return;
        case 0x4E:
            do_cmd(CMD_SHEETSTEP, 1);
            return;
        case 0x52:
            jump(-1, 0, shift);
            return;
        case 0x51:
            jump(1, 0, shift);
            return;
        case 0x50:
            jump(0, -1, shift);
            return;
        case 0x4F:
            jump(0, 1, shift);
            return;
        case 0x4A:
            ar = ac = 0;
            if (!shift) sr = sc = 0;
            want_visible = 1;
            return;
        case 0x4D: /* the bottom right corner of what is in use */
            ar = SH()->maxr < 0 ? 0 : SH()->maxr;
            ac = SH()->maxc < 0 ? 0 : SH()->maxc;
            if (!shift) sr = ar, sc = ac;
            sel_chart = -1;
            want_visible = 1;
            return;
        }
    }
    if ((ev->mods & INPUT_MOD_CTRL) && ev->code == 0x2A) { /* Ctrl+Backspace: back to the active cell */
        want_visible = 1;
        return;
    }
    if ((ev->mods & INPUT_MOD_SHIFT) && !(ev->mods & INPUT_MOD_CTRL) &&
        ev->code == 0x3C) { /* Shift+F3: insert a function */
        px_ = 200;
        py_ = 120;
        do_cmd(CMD_FUNCMENU, 0);
        return;
    }
    if ((ev->mods & INPUT_MOD_CTRL) && (ev->mods & INPUT_MOD_SHIFT) && ev->code == 0x3C) { /* names from headings */
        do_cmd(CMD_NAMEMAKE, 0);
        return;
    }
    if ((ev->mods & INPUT_MOD_CTRL) && ev->code == 0x3C) { /* Ctrl+F3: names */
        px_ = 200;
        py_ = 120;
        do_cmd(CMD_NAMEMENU, 0);
        return;
    }
    if ((ev->mods & INPUT_MOD_ALT) && ev->code == 0x51 && has_choices(SH())) { /* Alt+Down: the choices */
        pick_menu(200, 120);
        return;
    }
    if ((ev->mods & INPUT_MOD_ALT) && ev->code == 0x51) { /* Alt+Down: filter this column */
        px_ = 200;
        py_ = 120;
        do_cmd(CMD_FILTERMENU, 0);
        return;
    }
    if (picked_object()) { /* arrows nudge it (Shift: a pixel at a time), Esc lets it go */
        if (ev->code >= 0x4F && ev->code <= 0x52) {
            int by = shift ? 1 : 8;
            ckpt();
            Chart *ch = picked_object();
            ch->x += ev->code == 0x4F ? by : ev->code == 0x50 ? -by : 0;
            ch->y += ev->code == 0x51 ? by : ev->code == 0x52 ? -by : 0;
            if (ch->x < 0) ch->x = 0;
            if (ch->y < 0) ch->y = 0;
            book_touch();
            return;
        }
        if (ev->code == 0x29) {
            sel_chart = -1;
            return;
        }
    }
    switch (ev->code) {
    case 0x52:
        move_active(-1, 0, shift);
        return;
    case 0x51:
        move_active(1, 0, shift);
        return;
    case 0x50:
        move_active(0, -1, shift);
        return;
    case 0x4F:
        move_active(0, 1, shift);
        return;
    case 0x4B:
        if (ev->mods & INPUT_MOD_ALT)
            move_active(0, -8, shift); /* a screen to the left */
        else
            move_active(-12, 0, shift);
        return;
    case 0x4E:
        if (ev->mods & INPUT_MOD_ALT)
            move_active(0, 8, shift);
        else
            move_active(12, 0, shift);
        return;
    case 0x4A:
        ac = 0;
        if (!shift) sc = 0;
        want_visible = 1;
        return;
    case 0x28:
    case 0x58: {
        int back = !shift && tabbing() ? tab_from : -1;
        move_active(shift ? -1 : 1, 0, 0);
        if (back >= 0) enter_back(back);
        return;
    }
    case 0x2B: {
        int from = tabbing() ? tab_from : ac;
        move_active(0, shift ? -1 : 1, 0);
        tab_note(from);
        return;
    }
    case 0x4C:
    case 0x2A:
        if (picked_object())
            delete_object();
        else
            do_clear();
        return;
    case 0x3D:
        if (repl_ready && shift) {
            snprintf(find_s, sizeof find_s, "%s", repl_from);
            find_next();
        } else if (repl_ready)
            do_cmd(CMD_REPLONE, 0);
        return;
    case 0x3F:
    case 0x3B: {
        if (shift && ev->code == 0x3B) { /* Shift+F2: comment */
            do_cmd(CMD_NOTE, 0);
            return;
        }
        char cur[600];
        if (cell_too_long(ar, ac)) return;
        cell_input_text(SH(), ar, ac, cur, sizeof cur);
        start_edit(0, cur);
        return;
    } /* F2 */
    case 0x29:
        ui_popup_close();
        return;
    case 0x3A:
        if (ev->mods & INPUT_MOD_ALT) break; /* Alt+F1 is the chart, below */
        do_cmd(CMD_HELP, 0);
        return;
    case 0x3E:
        do_cmd(CMD_GOTO, 0);
        return;
    case 0x40: /* F7, as in Office */
        do_cmd(CMD_SPELL, 0);
        return;
    case 0x42: /* F9: work everything out again, for RAND, TODAY and NOW */
        do_cmd(CMD_CALC, 0);
        return;
    case 0x44:
        if (shift) do_cmd(CMD_ADDSHEET, 0);
        return;
    case 0x45:
        do_cmd(CMD_SAVEAS, 0);
        return;
    }
    if (ev->ch == ' ' && shift) {
        do_cmd(CMD_SELROW, 0);
        return;
    }
    if (ev->code == 0x3A && (ev->mods & INPUT_MOD_ALT)) { /* Alt+F1: a column chart of the selection */
        do_cmd(CMD_CHART, 0);
        return;
    }
    if (ev->ch == '=' && (ev->mods & INPUT_MOD_ALT)) {
        do_cmd(CMD_AUTOSUM, 0);
        return;
    }
    if (ev->ch >= 32 && ev->ch < 127 && !(ev->mods & (INPUT_MOD_CTRL | INPUT_MOD_ALT | INPUT_MOD_GUI))) {
        char s[2] = {ev->ch, 0};
        sel_chart = -1;
        start_edit(1, s);
        fill_r1 = rmin(), fill_r2 = rmax(), fill_c1 = cmin(), fill_c2 = cmax(); /* for Ctrl+Enter */
        sr = ar;
        sc = ac;
    }
}

static void ensure_visible(void)
{
    if (SH()->split && FR && ar < LR) SH()->lead_r = (u16)ar; /* the upper pane follows it */
    if (SH()->split && FC && ac < LC) SH()->lead_c = (u16)ac;
    if (ar < top_row && ar >= ER) top_row = ar;
    if (ac < left_col && ac >= EC) left_col = ac;
    for (; ar >= ER && top_row < ar; top_row++) {
        float h = 0;
        for (int r = first_row(); r <= ar; r = next_row(r))
            h += rh(r);
        if (h <= grid_h()) break;
    }
    for (; ac >= EC && left_col < ac; left_col++) {
        float w = 0;
        for (int c = first_col(); c <= ac; c = next_col(c))
            w += cw(c);
        if (w <= grid_w()) break;
    }
}

static void backstage_draw(void)
{
    static const char *items[] = {"Info",       "New",        "Open",   "Save", "Save As",
                                  "Export CSV", "Export PDF", "Update", "Exit"};
    static const int cmds[] = {CMD_ABOUT,     CMD_NEW, CMD_OPEN,   CMD_SAVE, CMD_SAVEAS,
                               CMD_EXPORTCSV, CMD_PDF, CMD_UPDATE, CMD_EXIT};
    int r = ui_backstage(items, 9, bs_page == 0 ? 0 : bs_page == 1 ? 2 : 1);
    if (r == -2)
        backstage = 0;
    else if (r >= 0) {
        int c = cmds[r];
        if (c == CMD_NEW) {
            bs_page = 2;
            return;
        }
        if (c == CMD_SAVE || c == CMD_SAVEAS || c == CMD_EXPORTCSV || c == CMD_PDF) backstage = 0;
        do_cmd(c, 0);
    }
    float W = gfx_w();
    if (bs_page == 0) {
        char t[160];
        gfx_text(0, 24, "Info", 175, 50, C_GREEN);
        gfx_text(0, 13, path[0] ? path : "Not saved yet", 175, 86, C_TEXT);
        int filled = 0, formulas = 0;
        for (int i = 0; i < B.n; i++) { /* as Excel's Workbook Statistics counts them */
            const Sheet *s = B.s[i];
            for (int r = 0; r <= s->maxr; r++)
                for (int c = 0; c <= s->maxc; c++) {
                    const Cell *x = s->cells[r][c];
                    if (!x) continue;
                    formulas += x->isf != 0;
                    filled += x->isf || x->type != V_EMPTY;
                }
        }
        snprintf(t, sizeof t, "%d sheet%s", B.n, B.n == 1 ? "" : "s");
        gfx_text(0, 13, t, 175, 108, RGB(110, 110, 110));
        snprintf(t, sizeof t, "%d cell%s with data, %d formula%s, %d named range%s.", filled, filled == 1 ? "" : "s",
                 formulas, formulas == 1 ? "" : "s", B.nnames, B.nnames == 1 ? "" : "s");
        gfx_text(0, 13, t, 175, 126, RGB(110, 110, 110));
        gfx_text(0, 13, APP_NAME " " APP_VERSION, 175, 150, C_TEXT);
        gfx_text(0, 12, "Spreadsheet for the Wii. Opens and saves .xlsx and .csv.", 175, 172, RGB(110, 110, 110));
        gfx_text(0, 12, "Made with libwiiinput, libwiiosk and libwiiupdate.", 175, 190, RGB(110, 110, 110));
    } else if (bs_page == 2) {
        gfx_text(0, 24, "New", 175, 50, C_GREEN);
        float cw = (W - 175 - 3 * 14) / 3;
        for (int i = 0; i < 6; i++) {
            float x = 175 + (i % 3) * (cw + 14), y = 70 + (i / 3) * 170, ph = 130;
            int hv = ui_hover(x, y, cw, ph + 22);
            gfx_rect(x, y, cw, ph, C_WHITE);
            for (int k = 1; k < 8; k++)
                gfx_rect(x, y + k * 16, cw, 1, RGB(220, 220, 220));
            for (int k = 1; k < 4; k++)
                gfx_rect(x + k * cw / 4, y, 1, ph, RGB(220, 220, 220));
            if (i) gfx_rect(x, y + 16, cw, 16, (templates[i].accent << 8) | 255);
            gfx_frame(x, y, cw, ph, hv ? C_GREEN : RGB(190, 190, 190));
            if (hv) gfx_frame(x - 1, y - 1, cw + 2, ph + 2, C_GREEN);
            gfx_text(0, 12, templates[i].name, x, y + ph + 16, C_TEXT);
            if (hv && ui.click) {
                ui_consume();
                request(A_NEW, i);
            }
        }
    } else if (bs_page == 1) {
        gfx_text(0, 24, "Open", 175, 50, C_GREEN);
        gfx_text(0, 12, DOC_DIR, 175, 72, RGB(110, 110, 110));
        if (!fcount) gfx_text(0, 13, "No .xlsx or .csv files found.", 175, 100, RGB(110, 110, 110));
        for (int i = fsel >= RECENT_ROWS ? fsel - RECENT_ROWS + 1 : 0, row = 0; i < fcount && row < RECENT_ROWS;
             i++, row++) {
            float y = 84 + row * 24;
            if (ui_btn(170, y, W - 190, 22, NULL, 0, 12, 0, 1)) request(A_OPEN, i);
            gfx_text(0, 13, flist[i], 178, y + 16, C_TEXT);
            if (i == fsel) gfx_frame(170, y, W - 190, 22, RGB(90, 90, 90));
        }
        if (fcount > RECENT_ROWS) {
            char at[40];
            int top = fsel >= RECENT_ROWS ? fsel - RECENT_ROWS + 1 : 0;
            snprintf(at, sizeof at, "%d-%d of %d", top + 1, top + RECENT_ROWS, fcount);
            if (ui_btn(170, 426, 90, 24, "Previous", 0, 12, 0, top > 0)) recent_page(-1, fcount, &fsel);
            if (ui_btn(266, 426, 90, 24, "Next", 0, 12, 0, top + RECENT_ROWS < fcount)) recent_page(1, fcount, &fsel);
            gfx_text(0, 12, at, 370, 442, RGB(110, 110, 110));
        }
    }
}

static int rep(int id, int held)
{
    static int cnt[8];
    if (!held) {
        cnt[id] = 0;
        return 0;
    }
    int c = cnt[id]++;
    return c == 0 || (c > 18 && c % 3 == 0);
}

int main(int argc, char **argv)
{
    char fontdir[300] = "/apps/WiiExcel/fonts";
    if (argc > 0 && argv && argv[0]) {
        const char *sl = strrchr(argv[0], '/');
        if (sl && sl > argv[0]) snprintf(fontdir, sizeof fontdir, "%.*s/fonts", (int)(sl - argv[0]), argv[0]);
    }
    fatInitDefault();
    if (gfx_init(fontdir) != 0 && gfx_init("/apps/WiiExcel/fonts") != 0) {
        printf("Fonts not found in %s\n", fontdir);
        for (;;)
            VIDEO_WaitVSync();
    }
    INPUT_Init();
    INPUT_SetScreenSize(gfx_w(), gfx_h());
    INPUT_KeyboardMapClear();
    ui_init();
    ui_theme = (UITheme){RGB(33, 115, 70), RGB(23, 85, 50), RGB(210, 232, 218), RGB(160, 206, 176), RGB(76, 150, 105)};
    ui_set_handler(do_cmd);
    WIIUPDATE_SetAppPath(argc > 0 ? argv[0] : NULL);
    WIIUPDATE_Start(UPD_OWNER, UPD_REPO, APP_VERSION);
    book_reset();
    if (argc > 1 && argv[1] && argv[1][0]) load_from(argv[1]);

    autocorrect = !pref_off(DOC_DIR, "autocorrect");
    while (!quit_req) {
        ui_begin();
        autorecover();
        /* keyboard */
        input_key_event ev;
        while (ui_key(&ev))
            handle_key(&ev);
        int modal = ui_modal_active() || ui_osk_active();
        /* controller buttons */
        if (!modal && !backstage && !editing) {
            if (rep(0, ui.bheld & WPAD_BUTTON_UP)) move_active(-1, 0, 0);
            if (rep(1, ui.bheld & WPAD_BUTTON_DOWN)) move_active(1, 0, 0);
            if (rep(2, ui.bheld & WPAD_BUTTON_LEFT)) move_active(0, -1, 0);
            if (rep(3, ui.bheld & WPAD_BUTTON_RIGHT)) move_active(0, 1, 0);
            if (rep(4, ui.bheld & WPAD_BUTTON_B)) {
                if (sel_chart < 0) do_clear();
            }
            if ((ui.down & WPAD_BUTTON_1) && !cell_too_long(ar, ac)) {
                char cur[600];
                cell_input_text(SH(), ar, ac, cur, sizeof cur);
                ui_osk("Cell contents", cur, 0, 500, on_osk_cell);
            }
            if (ui.down & WPAD_BUTTON_2) do_undo();
            if (ui.down & WPAD_BUTTON_PLUS) set_zoom(zoom + 0.1f);
            if (ui.down & WPAD_BUTTON_MINUS) set_zoom(zoom - 0.1f);
        }
        if ((ui.down & WPAD_BUTTON_HOME) && !ui_modal_active()) {
            if (ui_osk_active()) {
                ui_osk_cancel();
                pending = 0;
            } else if (ui_popup_active())
                ui_popup_close();
            else {
                wiiupdate_popup up;
                if (!WIIUPDATE_Popup(0, &up)) {
                    if (editing) end_edit(1, 0, 0);
                    request(A_EXIT, 0);
                }
            }
        }
        if (ui.wheel && !modal) {
            if (SH()->split && FR && ui.my >= grid_y0() && ui.my < cell_sy(ER - 1) + rh(ER - 1)) {
                int to = SH()->lead_r - ui.wheel * 3; /* over the upper pane, it is the one that moves */
                if (to > top_row - FR) to = top_row - FR;
                SH()->lead_r = (u16)(to < 0 ? 0 : to);
            } else {
                top_row -= ui.wheel * 3;
                if (top_row < 0) top_row = 0;
                if (top_row > MAXR - 2) top_row = MAXR - 2;
            }
        }
        if (ar == sr && ac == sc && !editing) {
            const Merge *m = merge_at(ar, ac);
            if (m) ar = m->r1, ac = m->c1, sr = m->r2, sc = m->c2;
        }
        sheet_zoom(); /* after switching, undo or a new book */
        if (top_row < ER) top_row = ER;
        if (left_col < EC) left_col = EC;
        if (want_visible) {
            ensure_visible();
            want_visible = 0;
        }

        if (backstage) {
            ui_layers_content(modal);
            backstage_draw();
        } else {
            ui_layers_content(ui_overlay_active() || help_open);
            draw_grid();
            draw_watches();
            grid_pointer();
            /* vertical scroll over rows */
            float off = ui_vscroll(gfx_w() - SB_W, grid_y0(), SB_W, grid_h(), (float)top_row, 200.0f + SH()->maxr, 20,
                                   &vscroll_drag);
            if (vscroll_drag) {
                top_row = (int)off;
                if (top_row < 0) top_row = 0;
                if (top_row >= MAXR) top_row = MAXR - 1;
            }
            draw_formula_bar();
            int q = 0, clicked = ui_titlebar(path[0] ? ui_base(path) : "Book1", tab_names, NTABS, cur_tab, backstage,
                                             nu > 0, nr > 0, &q);
            static char title[200];
            snprintf(title, sizeof title, "%s%s - " APP_NAME, path[0] ? ui_base(path) : "Book1",
                     book_modified ? " *" : "");
            (void)title;
            if (q == 4) do_cmd(CMD_HELP, 0);
            if (q == 1)
                do_cmd(CMD_SAVE, 0);
            else if (q == 2)
                do_cmd(CMD_UNDO, 0);
            else if (q == 3)
                do_cmd(CMD_REDO, 0);
            if (clicked == TAB_FILE) {
                backstage = 1;
                bs_page = 0;
                scan_files();
            } else if (clicked > 0) {
                if (clicked == cur_tab && ui.frame - last_click_frame < 20)
                    ribbon_open = !ribbon_open;
                else
                    ribbon_open = 1;
                cur_tab = clicked;
                last_click_frame = ui.frame;
            }
            if (ribbon_open) ribbon_draw();
            draw_sheet_tabs();
            status_draw();
            if (help_open) {
                help_draw("WiiExcel keyboard shortcuts", C_GREEN, help_rows, NHELP, help_page);
                if (ui.click_raw && ui.frame != help_frame) help_open = 0;
            }
        }
        ui_end();
    }
#ifdef SUITE
    /* Back to the launcher: start clean next time, and keep the Remotes connected. */
    perform(A_NEW, 0);
    quit_req = 0;
#else
    INPUT_Shutdown();
#endif
    return 0;
}
