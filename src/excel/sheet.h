#ifndef SHEET_H
#define SHEET_H
#include <gccore.h>

#define MAXR      1000
#define MAXC      52
#define MAXSHEETS 8
#define DEF_COLW  64.f
#define DEF_ROWH  20.f

enum {
    AL_GENERAL,
    AL_LEFT,
    AL_CENTER,
    AL_RIGHT,
    AL_ACROSS,
    AL_BOTH, /* spread to both sides in a file; shown wrapped, each full line reaching both sides */
}; /* across: centred over the empty cells to its right too */
enum {
    NF_GENERAL,
    NF_2DEC,
    NF_THOUSANDS,
    NF_PERCENT0,
    NF_CURRENCY,
    NF_PERCENT2,
    NF_DATE,
    NF_INT,
    NF_THOUSANDS2,
    NF_TIME,
    NF_SCI,
    NF_LONGDATE,
    NF_FRACTION,
    NF_NEGRED, /* thousands, with a loss in red and brackets */
    NF_COUNT
};
enum {
    S_B = 1,
    S_I = 2,
    S_U = 4,
    S_WRAP = 8,
    S_STRIKE = 16,
    S_SHRINK = 32,
    S_DBLU = 64 /* two lines under it */,
    S_OPEN = 128 /* a file lets it be typed in when its sheet is protected */
};
enum { V_EMPTY, V_NUM, V_STR, V_BOOL, V_ERR, V_RANGE };

typedef struct {
    u8 flags, align, numfmt, hasfill;
    u32 fill, color;
    u8 border;
    u8 size;   /* points; 0 is the usual 11 */
    u8 valign; /* 0 bottom, 1 top, 2 middle */
    u8 indent; /* steps in from the side the text is aligned to */
    u8 turn;   /* how a file angles the text; written back, not drawn here */
    u8 code;   /* 1 + a number format of the workbook's own, or 0; numfmt is then the nearest built-in one */
    u16 src;   /* 1 + what the file said that this cannot, which saving gives back; see xlsx.c */
} CStyle;      /* colors 0xRRGGBB; color 0 = auto */
enum { BD_L = 1, BD_T = 2, BD_R = 4, BD_B = 8, BD_ALL = 15, BD_DBL = 16 /* the bottom one is two lines */ };

typedef struct {
    u8 type; /* V_EMPTY / V_NUM / V_STR for constants; formulas set isf */
    u8 isf;
    u16 style;
    double num;
    char *text; /* string constant, or formula source without '=' */
    /* cached formula result */
    u8 vt;
    double vn;
    char *vs;
    u32 gen;
    u8 busy;
    u16 rich; /* 1 + the formatted runs the text had in the file, which saving puts back while the words match */
    /* an array formula a file entered across a block: its first cell has the formula and the block's size; the
     * others are members, holding INDEX() of it and how far they are from the first */
    u16 arows, acols;
    u8 member;
} Cell; /* type: V_EMPTY, V_NUM, V_STR, or for a typed or loaded constant V_BOOL (in num) or V_ERR (in text) */

/* A picture on a sheet is kept as one of its objects, beside the charts: type CHART_PICTURE, r1 its place in the
   workbook's picture store, sheet -1 so that nothing treats it as data */
#define CHART_PICTURE 100
#define MAXCHARTS     8
#define MAXPICTURES   16
typedef struct {
    int type, sheet, r1, c1, r2, c2;
    int values;     /* each bar, point or slice is labelled with its number */
    char title[64]; /* empty: named after the column charted */
    int x, y, w, h;
    char alt[200]; /* and its description */
    int crop[4];   /* a picture's cut sides: left, top, right, bottom, in 100000ths */
} Chart;           /* type 0 bar, 1 line, 2 pie; x,y,w,h in 100% pixels */

/* colouring a range by its own values: bars in the cells, or red through green */
#define MAXRULES 8
enum {
    RULE_BAR,
    RULE_SCALE,
    RULE_GT,
    RULE_LT,
    RULE_DUP,
    RULE_ABOVE,
    RULE_BELOW,
    RULE_EQ,
    RULE_TOP,
    RULE_BOTTOM /* the val largest or smallest */,
    RULE_BLANK,
    RULE_UNIQUE,
    RULE_FORMULA, /* val: which formula, written as for the first cell of the range */
    RULE_ICONS    /* val: which set, as "name|reverse|values shown;kind:value;..."; kept like a formula */
};
typedef struct {
    s16 r1, c1, r2, c2;
    u8 type;
    double val;    /* what RULE_GT and RULE_LT compare with */
    u32 fill, ink; /* the file's own colours, with the top byte set, 0 for none: a formula rule's, a data bar's
                      (fill), or a colour scale's low (fill) and high (ink) */
    u32 mid;       /* and a three-colour scale's middle */
} Rule;
/* formulas of highlighting rules are kept once each; keep returns 0 when there is no room */
int rule_formula_keep(const char *f);
const char *rule_formula(int id);

#define MAXMERGE 32
#define MAXNOTES 32

/* cells that take one of a few choices: "a,b,c", or "=A1:A5" for what those cells hold */
#define MAXLISTS 16
typedef struct {
    s16 r1, c1, r2, c2;
    char items[128];
    u16 msg; /* 1 + what the file says about it; see list_msg_keep */
} PickList;
/* the prompt and error text of a data-entry rule, with the attributes that carry them, kept once each */
int list_msg_keep(const char *attrs, const char *prompt, const char *error);
const char *list_msg_attrs(int id);
const char *list_msg_prompt(int id);
const char *list_msg_error(int id);
int list_stops(const PickList *l); /* whether a value it does not allow is kept out, not just remarked on */
typedef struct {
    s16 r1, c1, r2, c2;
} Merge;
typedef struct {
    s16 r, c;
    char text[2048]; /* as much as the keyboard holds */
} Note;              /* a cell comment */
#define MAXLINKS 64
typedef struct {
    s16 r, c;
    char url[512]; /* an address, or #Sheet!A1 for a place in the workbook */
} Link;

#define MAXSPARKS 128
typedef struct {
    s16 r, c;           /* the cell it is drawn in */
    s16 r1, c1, r2, c2; /* the cells it charts, on the same sheet */
    u8 type;            /* 0 a line, 1 columns */
} Spark;

typedef struct {
    char name[32];
    Cell *cells[MAXR][MAXC];
    float colw[MAXC], rowh[MAXR];
    float hf[2];       /* header and footer margins from the file, in inches; 0 is the usual */
    u8 rtl, sum_first; /* kept for the file: right to left; bit 0 summary rows above, bit 1 summary columns left */
    float defw, defh;  /* what a column or row is unless said otherwise */
    u16 hidw[MAXC];    /* the width a hidden column had in the file, 0 when it was not said */
    Chart charts[MAXCHARTS];
    int nchart;
    Rule rules[MAXRULES];
    int nrule;
    Merge merges[MAXMERGE];
    int nmerge;
    Merge parea[1]; /* the part that Export PDF prints, when there is one */
    int nparea;
    int trow, ntrows;              /* rows repeated at the top of every page it prints */
    int tcol, ntcols;              /* columns repeated at the left of them */
    u8 turned;                     /* how its pages stand: 0 as they best fit, 1 upright, 2 on their side */
    u8 fit;                        /* shrunk until every column is on one page */
    u8 grid_print;                 /* the lines between cells are printed too */
    u8 note_print;                 /* the comments are listed after the last page */
    u8 head_print;                 /* row numbers and column letters are printed */
    u8 centred;                    /* each page's cells sit in the middle of its width */
    float marg[4];                 /* page margins in inches: left, right, top, bottom; all 0 is the usual */
    char head[256], foot[256];     /* what a file puts over and under its pages, with its & codes */
    u8 rbreak[MAXR], cbreak[MAXC]; /* 1 where a printed page is made to start */
    u16 zoompct;                   /* how large the sheet is shown, 0 being 100 */
    s16 cur_r, cur_c;              /* the cell the cursor was in, as a file has it */
    u16 pscale;                    /* printed size as a percentage, 0 being full size; unused while fit is on */
    u8 rlevel[MAXR], clevel[MAXC]; /* how deeply a row or column is grouped, 0 to 7 */
    u8 paper;                      /* a file's paper number: 1 Letter, 5 Legal, 8 A3, 9 or 0 A4 */
    char psextra[192];             /* page setup the app has no use for, written back as it was */
    u8 vcentred;                   /* printed in the middle of the page from top to bottom; kept for the file */
    Merge afilter[1];              /* the range a file puts filter arrows on */
    int nafilter;
    char protect[512]; /* how a file protects the sheet, written back as it was; not enforced here */
    char fcrit[1024];  /* what the filter arrows have picked, as the file words it */
    Note notes[MAXNOTES];
    Link links[MAXLINKS];
    int nlinks;
    Spark sparks[MAXSPARKS];
    int nsparks;
    int nnotes;
    u32 tab; /* the tab's colour, 0xRRGGBB; 0 for none */
    PickList lists[MAXLISTS];
    int nlists;


    u8 hidden;             /* its tab is put away */
    u8 no_grid, no_head;   /* gridlines, and row and column headings, switched off */
    u8 no_zero;            /* cells that come to nought are left blank */
    u8 frozen_r, frozen_c; /* rows and columns kept in view at the top and left */
    u8 split;              /* they are the upper and left panes of a split instead, and scroll */
    u16 lead_r, lead_c;    /* the row and column those panes start at; 0 while frozen */

    int maxr, maxc; /* used extents (0-based inclusive, -1 when empty) */
} Sheet;

const Spark *spark_at(const Sheet *sh, int r, int c);
int spark_add(Sheet *sh, int r, int c, int r1, int c1, int r2, int c2, int type); /* replaces the cell's own */
int spark_remove(Sheet *sh, int r1, int c1, int r2, int c2);                      /* how many went */
/* the bars and lines of one, inside the given box; colour is 0xRRGGBB */
typedef struct {
    void (*line)(void *ud, float x1, float y1, float x2, float y2, u32 rgb);
    void (*box)(void *ud, float x, float y, float w, float h, u32 rgb);
    void *ud;
} SparkPen;
void spark_plot(Sheet *sh, const Spark *s, float x, float y, float w, float h, const SparkPen *pen);

/* a range that formulas can call by a name */
#define MAXNAMES 32
typedef struct {
    char name[32];
    s16 sheet, r1, c1, r2, c2;
} Name;

/* a cell pinned to the watch window; id tells it from the others when undo puts positions back */
#define MAXWATCH 6
typedef struct {
    char sheet[64];
    int r, c, id;
} Watch;

typedef struct {
    Sheet *s[MAXSHEETS];
    int n, active;
    Name names[MAXNAMES];
    int nnames;
    Watch watch[MAXWATCH];
    int nwatch;
    int iterate; /* circular formulas are allowed this many times round, as the file asked; 0 is not at all */
} Book;

extern Book B;
extern u32 sheet_gen;
extern int book_modified;
extern int book_dropped; /* cells and sheets a loaded file has beyond the limits above */

u16 style_intern(CStyle s);
CStyle style_get(u16 id);
#define NF_OWN   128 /* and up: a format of the workbook's own */
#define MAXCODES 64
int code_add(const char *code, int nearest); /* what goes in CStyle.code; 0 when there is no room */
const char *code_text(int code);             /* the format as written, or NULL */
int code_count(void);
u32 code_colour(int code, double v); /* the colour the format asks for this number, or 0 */
int code_shows(const char *code);    /* whether numbers can be shown the way it asks */
static inline int style_nf(CStyle s) /* what to show a number with */
{
    return s.code ? NF_OWN + s.code - 1 : s.numfmt;
}
int style_count(void);

void book_reset(void);
extern int book_gen; /* counts the workbooks opened: what was copied from an earlier one is stale */
Sheet *book_add_sheet(const char *name);
void sheet_set_input(Sheet *sh, int r, int c, const char *txt); /* parses numbers, '=' formulas */
Cell *sheet_cell(Sheet *sh, int r, int c, int create);
void sheet_clear_cell(Sheet *sh, int r, int c);
void sheet_set_style(Sheet *sh, int r, int c, u16 st);
void book_touch(void);

typedef struct {
    int t;
    double n;
    char s[256];
} Val;
Val cell_value(Sheet *sh, int r, int c);
/* what a formula (without its =) would give if typed at r, c; 0 if that is an error */
int sheet_preview(Sheet *sh, int r, int c, const char *formula, char *out, int n);
/* whether working the formula out builds a list, which Excel only does in a formula marked as an array one */
int formula_makes_lists(Sheet *sh, const char *f);
/* lays the list a cell's formula makes into it and the cells below and right, each as INDEX of that formula.
   Writes them only when apply is set. Returns how many cells, 0 if the formula makes no list, -1 if something is in the
   way, -2 if it is too long */
int sheet_spill(Sheet *sh, int r, int c, int apply);
/* the formula of a member of the array formula f, i rows and j columns from its first cell; 0 if too long */
int array_member(const char *f, int i, int j, char *out, int n);
/* makes the formula in (r, c) an array formula over its block of arows by acols cells */
void sheet_array_fill(Sheet *sh, int r, int c);
void val_text(const Val *v, u8 numfmt, char *out, int n); /* display string */
void cell_display(Sheet *sh, int r, int c, char *out, int n);
/* Flash Fill: works out how the typed cells of column c come from the columns to their left, and fills the rest.
 * Returns how many cells it filled; 0 when there is no pattern to follow. r is any row of the block.
 * With apply 0 nothing is written: it only counts, so an undo step is taken for a real change alone. */
int sheet_flash_fill(Sheet *sh, int r, int c, int apply);
void cell_input_text(Sheet *sh, int r, int c, char *out, int n); /* what the formula bar shows */

void col_name(int c, char *out);
int ref_parse(const char *s, int *r, int *c); /* "B12" -> 0 on success */
void ref_str(int r, int c, char *out);
char *shift_formula(const char *src, int dr, int dc);             /* malloc'd; NULL when out of memory */
void adjust_for_insert(int sheet, int is_row, int at, int delta); /* delta +1 insert, -1 delete */
/* make room for (or remove) just these cells, the others in their columns (down) or rows moving. 0 when a merged
   cell or the edge of the sheet is in the way; with test_only nothing changes */
int sheet_shift_cells(Sheet *sh, int r1, int c1, int r2, int c2, int down, int del, int test_only);
void sheet_insert(Sheet *sh, int is_row, int at);
int book_pic_add(u8 *data, long n); /* takes the memory; the picture's number, or -1 when the store is full */
const u8 *book_pic(int i, long *n); /* NULL when there is no such picture */
void sheet_move(Sheet *from, int r1, int c1, int r2, int c2, Sheet *to, int to_r, int to_c); /* references follow */
void sheet_delete(Sheet *sh, int is_row, int at);
/* rows r1..r2 with nothing typed in them; deletes them when apply is set, and returns how many there are */
/* Data > Subtotal: a total row under each run of the same key in column c1, and a grand total; r1 is the headings.
   Returns the number of groups, 0 if there is nothing to total, -1 if the sheet has no room; adds rows when apply */
int sheet_subtotal(Sheet *sh, int r1, int c1, int r2, int c2, int apply);
/* the rows Subtotal added within r1..r2: a label ending in "Total" beside a SUBTOTAL; deletes them when apply */
int sheet_remove_subtotals(Sheet *sh, int r1, int r2, int apply);
int sheet_delete_blank_rows(Sheet *sh, int r1, int r2, int apply);
/* typed cells with spare spaces, tidied as TRIM() would when apply is set; returns how many there are */
int sheet_trim_spaces(Sheet *sh, int r1, int c1, int r2, int c2, int apply);
void sheet_sort(Sheet *sh, int r1, int c1, int r2, int c2, int key_col, int desc);
/* brings the rows whose cell in key_col is filled as style "like" is to the top, otherwise keeping their order */
void sheet_sort_fill(Sheet *sh, int r1, int c1, int r2, int c2, int key_col, u16 like);
void sheet_extent(Sheet *sh);
double date_serial_today(void);
/* where to start a line of text tw long and size tall, turned as a cell's textRotation says, inside a box:
   gives the start of its baseline and returns the angle anticlockwise in degrees */
float turned_place(int turn, float tw, float size, float x, float y, float w, float h, int align, int top, float *ox,
                   float *oy);

/* undo: sparse whole-book snapshots */
int name_valid(const char *s); /* a letter or _ first, and not something that reads as a cell */
int name_find(const char *s);  /* its index, or -1 */
int name_set(const char *s, int sheet, int r1, int c1, int r2, int c2); /* adds or moves it; 0 when full or invalid */
void name_remove(int i);
void names_sheet_removed(int idx);
void names_sheets_swapped(int i, int j);

const PickList *list_at(const Sheet *sh, int r, int c); /* NULL when the cell takes anything */
int list_choices(Sheet *sh, const PickList *l, char out[][40], int max);
int list_allows(Sheet *sh, const PickList *l, const char *text);
int list_limits(const PickList *l, double *lo, double *hi); /* "1..10": numbers from one to the other, no choices */

/* conditional colouring: what a rule makes of its range, then how it paints each cell of it */
typedef struct {
    double lo, hi, sum, cut; /* cut: what a value must reach to be one of the top or bottom few */
    int count, nkeys;
    u32 *keys; /* what the range holds, sorted, so that a repeat is two neighbours */
} RuleSeen;
enum { PAINT_NONE, PAINT_FILL, PAINT_BAR, PAINT_ICON };
/* for PAINT_ICON, part is the shape; this gives it as boxes (x, y, wide, high) within a square of this size */
enum { ICON_DOT, ICON_UP, ICON_SIDE, ICON_DOWN };
int icon_boxes(int shape, float size, float box[8][4]);
int icons_alone(const Sheet *sh, int r, int c); /* an icon set there stands in place of the number */
void rule_look(Sheet *sh, const Rule *q, RuleSeen *seen);
int rule_paint(Sheet *sh, const Rule *q, const RuleSeen *seen, int r, int c, u32 *rgb, float *part);
void rule_done(RuleSeen *seen);

typedef struct BookSnap BookSnap;
BookSnap *book_snap(void);
void book_snap_restore(BookSnap *s); /* replaces the current book; the snapshot stays valid */
void book_snap_free(BookSnap *s);
#endif
