#ifndef DOC_H
#define DOC_H
#include <gccore.h>

typedef struct {
    u16 flags;
    u16 size2;
    u8 font;
    u8 link; /* 1 + the address it goes to, or 0; see link_url */
    u8 hl;   /* which colour F_HL marks in, an index into hl_colors; 0 is yellow */
    u8 foot; /* 1 + the footnote this is the number of, or 0; see doc_feet. Also keeps the struct free of gaps */
    u32 color;
    s16 track;  /* extra room after each letter, in twentieths of a point */
    u8 uline;   /* which kind of underline F_U is, an index into the names in docx.c; 0 is single */
    u8 effects; /* bits in the order of effect_names in docx.c; drawn on screen and in the PDF */
    u16 scale;  /* letter width in percent, 0 is the usual; kept for the file only */
    u16 face;   /* 1 + the typeface the file named, where font is only the nearest of ours; see docx.c */
    u16 lang;   /* 1 + the language the file gave it, kept for the file only; see docx.c */
    u16 rtl;    /* kept for the file only: 1 marked as reading right to left, 2 on a break that is a column break;
                   the rest is 1 + the field the text came out of, or 0, shifted up by two; see docx.c */
    u16 extra;  /* 1 + other things the file said about the letters, written back as they were */
    u16 rev; /* a tracked change: 1 + who put it in, in the low byte, and who struck it out, in the high; see doc_revs
              */
} Fmt;       /* size2 = half-points */
enum {
    F_B = 1,
    F_I = 2,
    F_U = 4,
    F_S = 8,
    F_HL = 16,
    F_SUP = 32,
    F_SUB = 64,
    F_CAPS = 128,
    F_SMALL = 256,
    F_DBLU = 512 /* two lines under it */,
    F_DSTRIKE = 1024,
    F_HIDDEN = 2048 /* a file hides it: shown here with dots under it, left off the PDF */
};
float char_pt(u32 c, Fmt f); /* fmt_pt, smaller for a letter that small capitals raise */

/* the size text is set at: raised and lowered text is smaller */
static inline float fmt_pt(Fmt f)
{
    return f.size2 / 2.0f * (f.flags & (F_SUP | F_SUB) ? 0.62f : 1.0f);
}
/* how a tracked change is shown: put in, blue with a line under; struck out, red with a line through */
static inline Fmt fmt_shown(Fmt f)
{
    if (f.rev >> 8)
        f.flags |= F_S, f.color = 0xC00000;
    else if (f.rev)
        f.flags |= F_U, f.uline = 0, f.color = 0x1F5FBF;
    return f;
}
enum { ST_NORMAL, ST_TITLE, ST_H1, ST_H2, ST_H3, ST_COUNT };
/* tight: no space between it and its own kind. The last three are only kept for the file */
enum { KEEP_NEXT = 1, KEEP_LINES = 2, KEEP_TIGHT = 4, KEEP_BIDI = 8, KEEP_NOHYPH = 16, KEEP_NOWIDOW = 32 };
enum { AL_LEFT, AL_CENTER, AL_RIGHT, AL_JUSTIFY };

typedef struct {
    int start, end;
    float w, h, asc, x, absy;
    float yoff; /* in a table row, how far below the row's top */
    u8 col;     /* and which cell the line is in */
    float cx0;  /* how far right its column of the page starts; 0 in the first */

    float sp; /* in a justified line, what each space before jend is widened by */
    int jend;
} Ln;

static inline float ln_stretch(const Ln *l, u32 c, int idx)
{
    return c == ' ' && idx < l->jend ? l->sp : 0;
}

typedef struct {
    u32 *t;
    u16 *f;
    int len, cap;
    u8 align, style, list, pagebreak;
    u8 keep; /* KEEP_NEXT, KEEP_LINES: not to be parted at a page break */
    u8 pic;  /* 1 + picture number when the paragraph is a picture */
    float pw, ph;
    int crop[4];    /* what is cut off the picture: left, top, right, bottom, in 100000ths */
    u8 spread;      /* line spacing in tenths; 0 is single */
    u16 rind;       /* how far its lines stop short of the right margin, in twentieths of a point */
    u8 indent;      /* steps of half an inch */
    u8 hr;          /* 1 a line across the page under it, 2 a box round it */
    u8 drop;        /* its first letter stands three lines tall */
    u16 inw, hangw; /* the file's own left and hanging indents, in twentieths of a point */
    u8 inq, inkind; /* what indent and first became of them: while those stay, the file's own are used */
    u16 firstw; /* how far in the first line starts, in twentieths of a point, when the file said; 0 is half an inch */
    u8 first;   /* 1 its first line starts half an inch in, 2 all the lines after it do */
    u32 shade;  /* 0xRRGGBB behind it, with the top byte set; 0 is none */
    u8 note;    /* 1 + its comment in doc_notes, or 0 */
    u8 tabs;    /* 1 + its own tab stops in doc_tabs, or 0 */

    u16 mark; /* 1 + the names of the bookmarks on it, see mark_keep; 0 is none */
    u16 sect; /* 1 + the section that ends with it, as the file wrote it; see docx.c. 0 is none */
    u16 box;  /* 1 + the content box of the file that wraps it with its neighbours; 0 is none */
    u16 prev; /* a tracked change to the break that ends it, as Fmt.rev; 0 is none */

    u8 tbl;            /* a table row of this many cells, separated by tabs */
    u16 colw[32];      /* how wide each column is, against the others; all 0 is even */
    u8 fill[32];       /* each cell's own shading, as fill_add numbered it; 0 is none */
    u32 joinl, joinup; /* cells merged with the one to their left, or above: bit per column; honoured while empty */
    float rowh;        /* its height, set by layout */
    u16 minh;          /* the least height the file gave the row, in twentieths of a point */
    u32 vmid, vend;    /* cells whose text sits in the middle, or at the foot: bit per column */
    u8 heads;          /* on a table's first row: it is shown again at the top of each page the table runs onto */
    int repeat;        /* set by layout: 1 + the heading row to draw above this one, or 0 */
                       /* its size in points */
    float before, after;
    Ln *ln;
    int nln, lncap;
    int dirty;
} Para;

typedef struct {
    Para *p;
    int n, cap;
} Doc;
typedef struct {
    int p, i;
} Pos;

typedef struct {
    float w, h, mt, mb, ml, mr;
    int pagenum;
    char header[256]; /* text centred at the top of every page */
                      /* a number centred at the foot of every page */
    u32 bg;           /* page colour 0xRRGGBB with the top byte set; 0 is white */
    int border;       /* a box around every page */
    int linenums;     /* every line numbered in the margin, on through the document */
    char footer[256]; /* text centred at the foot of every page */
    int two;          /* the text runs in two columns */
    int mark;         /* a faint word across every page: 0 none, else an entry of WATERMARKS */
    int titlepg;      /* the first page is a title page: no header, footer or number on it */
    u8 runs_on;       /* the last section begins without a new page */
    int numfmt;       /* how page numbers are written: 0 1,2 1 i,ii 2 I,II 3 a,b 4 A,B */
    int numfrom;      /* 1 + the number of the first page, or 0 to start at one */
    u16 gutter;       /* extra room at the binding, in twentieths of a point, and */
    u8 ncols, colsep; /* three or more columns, and lines between them: shown as two, kept for the file */
    char valign[8];   /* how a page's text sits from top to bottom: both kept for the file */
} Page;
#define NWATERMARKS 4
extern const char *const WATERMARKS[NWATERMARKS];

#define PAGE_GAP  14.0f
#define COL_GAP   24.0f
#define LINE_MULT 1.08f

extern Doc D;
extern Page PG;
extern Pos caret, anchor;
extern Fmt curfmt;
extern int doc_modified;
extern int doc_pages;
extern float doc_height; /* total scrollable height in points */

/* the width text is set to: the page between its margins, or one of its two columns */
static inline float col_width(void)
{
    float w = PG.w - PG.ml - PG.mr;
    return PG.two ? (w - COL_GAP) / 2 : w;
}
Fmt fmt_default(void);
u16 fmt_intern(Fmt f);
int link_add(const char *url); /* the number for an address, 0 if there is no room */
const char *link_url(int id);
/* a paragraph's bookmark names, parted by spaces, kept once each; mark_find gives the paragraph with a name, or -1 */
int mark_keep(const char *names);
const char *mark_names(int id);
int mark_find(const char *name, int len);
int link_count(void);
void ed_set_link(int id); /* on the selection */
int ed_link_at_caret(void);
int ed_box_at_caret(void);                /* 1 when the caret is beside a tick box */
void ed_box_tick(void);                   /* ticks or unticks it */
void ed_box_new(void);                    /* puts an unticked one at the caret */
int ed_next_box(int back);                /* selects the next fill-in box, or the one before; 0 when there is none */
int ed_choices(char (*out)[64], int max); /* of the drop-down list the caret is in */
void ed_choose(const char *text);         /* puts one of them there */
void ed_link_change(int id, const char *url); /* every place that goes there; "" unlinks them */
Fmt fmt_of(u16 id);
/* a character a file names by its number in a symbol font stands in the text as SYM_FIRST + where it is kept */
#define SYM_FIRST 0x100000u
#define SYM_LAST  0x1000FFu
u32 sym_char(const char *font, u32 code); /* 0 when the table is full */
int sym_named(u32 cp, const char **font, u32 *code);
/* how much wider or narrower than usual this text's letters are drawn */
static inline float fmt_widen(Fmt f)
{
    return f.scale ? f.scale / 100.0f : 1.0f;
}
/* the pieces of one character's underline, of the kind the file named (Fmt.uline), from x for w with its top at y;
 * k is how big a point is in those units, thin how thick a plain line is */
typedef void (*BoxFn)(void *ud, float x, float y, float w, float h);
void uline_draw(int kind, int blank, float x, float w, float y, float k, float thin, BoxFn box, void *ud);
#define HL_COUNT 15                          /* the highlighters Word has */
extern const u32 hl_colors[HL_COUNT];        /* 0xRRGGBB */
extern const char *const hl_names[HL_COUNT]; /* as the menu calls them */
extern const char *const hl_words[HL_COUNT]; /* as a file does */
void ed_highlight(int which);                /* -1 takes it off */
int fmt_face(Fmt f);

void doc_reset(void);
void doc_layout(void);

/* tracked changes */
typedef struct {
    char who[48], when[24];
} Rev;
#define MAXREV 255
extern Rev doc_revs[MAXREV];
extern int doc_nrevs, doc_tracking; /* doc_tracking: what is typed and deleted from now on is marked */
extern u16 ed_rev;                  /* the mark newly typed letters get */
u16 doc_rev_keep(const char *who, const char *when);
int ed_changes_resolve(int accept, int all); /* all, or the selection or the change at the caret; how many letters */
/* paragraphs from first on are a later version of those before it: folds them in as tracked changes. Returns
 * how many lines differ, or -1 if there are too many to compare */
int ed_compare(int first);
int ed_change_next(void); /* selects the next marked change after the caret */
void ed_insert_cp(u32 cp);
void ed_insert_utf8(const char *s);
void ed_newline(void);
void ed_backspace(void);
void ed_delete(void);
int ed_has_sel(void);
void ed_sel_range(Pos *a, Pos *b);
void ed_delete_sel(void);
enum {
    MV_LEFT,
    MV_RIGHT,
    MV_UP,
    MV_DOWN,
    MV_HOME,
    MV_END,
    MV_PGUP,
    MV_PGDN,
    MV_DOCSTART,
    MV_DOCEND,
    MV_WORDL,
    MV_WORDR
};
void ed_move(int dir, int extend);
void ed_select_all(void);
void ed_toggle(int flag);
/* underline the selection with a kind from Fmt.uline; -1 takes it off, -2 is a double line */
void ed_underline(int kind);
u32 shown_char(u32 c, Fmt f); /* what is drawn: capitals under All Caps */
void ed_clear_format(void);
void ed_change_case(void); /* lower -> UPPER -> Title Case */
void ed_apply(Fmt f);      /* format painter: give the selection this format */
void ed_size_delta(int half_pts);
void ed_size_set(int half_pts);
void ed_font(int fam);
void ed_color(u32 rgb);
void ed_align(int a);
void ed_line_spacing(int tenths);
void ed_indent(int by);
void ed_hanging(void);  /* a hanging indent on the selected paragraphs, or off again */
void ed_spacing(int s); /* space around paragraphs: 0 none, 1 normal, 2 open */
void ed_style(int st);
void ed_list(int l);
void ed_pagebreak(void);
int ed_text_to_table(void);
int ed_table_heading(void);    /* turns the repeated heading row on or off; 1 when it is now on */
void ed_cell_align(int where); /* the text of the cells picked: 0 at the top, 1 in the middle, 2 at the foot */
void ed_row_height(int step);  /* makes the rows picked taller (1) or shorter (-1) */
void ed_table_to_text(void);
int ed_table_sort(int skip_first); /* the rows by the caret's column; 0 when there is nothing to sort */
int ed_table_sum(void);            /* the numbers above, written into this cell; 0 when there are none */
int ed_insert_cover(const char *date);
void ed_copy(void);
void ed_cut(void);
void ed_paste(void);
int ed_move_sel(Pos to);  /* put the selection, within one paragraph, at `to`; 0 if it cannot go there */
void ed_paste_text(void); /* the words only, taking the looks of where they land */
void ed_set_pagenum(int on);
/* the number printed on the page that is k on from the first */
void page_label(int k, char *out, int size);
void ed_set_header(const char *s);
void ed_set_footer(const char *s);

#define MAXPICS   24

/* comment texts. A slot is never changed once made, so undo only has to restore the number */
#define MAXNOTES  200
#define NOTELEN   480
#define AUTHORLEN 48
extern char doc_notes[MAXNOTES][NOTELEN];
/* a paragraph's own tab stops, as a file sets them; alike sets are stored once */
#define MAXTABSETS 64
#define MAXSTOPS   12
enum { TAB_LEFT, TAB_CENTER, TAB_RIGHT, TAB_DECIMAL };
typedef struct {
    u8 n, kind[MAXSTOPS], lead[MAXSTOPS]; /* lead: 0 nothing, 1 dots, 2 hyphens, 3 a rule */
    s16 pos[MAXSTOPS];                    /* twentieths of a point from the left margin */
} TabSet;
extern TabSet doc_tabs[MAXTABSETS];
int tabset_add(const TabSet *t);
/* gives the selected paragraphs one more stop, this far (twentieths of a point) from the margin; -1 clears them */
void ed_tab_stop(int pos, int kind, int lead);    /* 1 + its place, 0 when empty or out of room */
int tab_leader(const Para *p, int i, float xcur); /* what fills the tab at i, which starts xcur into its line */
float tab_adv(const Para *p, int i, float xcur);  /* and how far it reaches */
#define MAXFEET 250
extern char *doc_feet[MAXFEET];              /* the words of each footnote and endnote */
extern u8 doc_feet_end[MAXFEET];             /* 1 it is an endnote */
int doc_foot_add(const char *text, int end); /* its number for Fmt.foot, or 0 */
void ed_number_feet(void);                   /* makes the numbers in the text run in order */
int ed_insert_caption(const char *words);
int ed_update_contents(void); /* the contents list and the table of figures, as F9 does */
int ed_update_toc(void);
int ed_insert_figures(void);
int ed_update_figures(void);
int ed_spell_next(char *word, int size); /* selects it; 0 when all are known */
void ed_spell_replace(const char *with);
int ed_misspelt(const Para *p, int from, int to, int *start, int *end, int max);
int doc_ins_para(int at); /* a new empty paragraph */
int ed_foot_here(void);   /* the note whose number the caret is at, or 0 */
int ed_foot_insert(const char *text, int end);
void ed_foot_remove(void);
void ed_foot_set(int id, const char *text);
void foot_label(int n, int end, char *out, int size);
extern char doc_authors[MAXNOTES][AUTHORLEN]; /* empty: written here */
u8 doc_note_add(const char *s);               /* 1 + the slot, or 0 when they are all used */
int ed_set_note(const char *s);               /* the caret paragraph's comment; empty removes it */
typedef struct {
    u8 *data; /* the PNG or JPEG file as it was read */
    long n;
    char alt[200]; /* its description, for those who cannot see it */
} DocPic;
extern DocPic doc_pics[MAXPICS];
extern int doc_npics;
int pic_add(u8 *data, long n);                 /* takes the memory; 0 when full */
void ed_insert_pic(int pic, float w, float h); /* a paragraph of its own */
void ed_pic_scale(float k);
int ed_pic_crop(int side); /* 0 to 3 trims the left, top, right or bottom, 4 shows it all; 0 if it will not */
void ed_autocorrect(void);
#define CELL_PAD 4.0f
void ed_insert_table(int rows, int cols);
void ed_table_tab(int back); /* to the next or previous cell, growing the table */
void ed_table_row(int add);  /* 0 delete, 1 below or right, 2 above or left */
void ed_table_col(int add);  /* 0 delete, 1 below or right, 2 above or left */
void ed_table_remove(void);  /* tidy the word just finished */
void ed_set_margins(float t, float b, float l, float r);
void ed_set_page(float w, float h);

void undo_checkpoint(void);
void undo_clear(void);
void undo(void);
void redo(void);
int can_undo(void);
int can_redo(void);

/* view helpers, in document points (x from page left, y continuous over pages) */
int pos_to_view(Pos p, float *x, float *absy, float *h);
Pos view_to_pos(float x, float absy);
int doc_word_count(void);
int doc_sel_words(void);
void ed_cross_ref(int heading); /* that heading's words and page number, as they are now, at the caret */
int ed_insert_contents(void);   /* 0 when there are no headings */
int ed_sort_paras(
    int desc); /* the selected paragraphs A to Z, or Z to A, or all; 0 if a table or picture is in the way */
int cell_joined(const Para *p, int col, int up); /* whether that cell is part of its neighbour */
int cell_across(const Para *p, int col);         /* how many columns the cell covers */
int ed_merge_cells(int down); /* joins the caret's cell and the one to its right, or below; 0 when it can't */
int ed_split_cell(void);      /* 0 when the caret's cell is not a merged one */
/* One copy of the document for each row of a CSV file, a new page each, with {Heading} or <<Heading>> (in
 * guillemets) replaced by that row's value. Returns how many copies, or a MERGE_* reason for none. */
enum { MERGE_NO_ROWS = -1, MERGE_NO_FIELDS = -2, MERGE_FEET = -3, MERGE_TOO_BIG = -4 };
int ed_mail_merge(const char *csv);
u8 fill_add(u32 rgb);                              /* the number for a cell colour; 0 when there is no room */
u32 cell_fill(const Para *p, int col);             /* 0xRRGGBB with the top byte set, or 0 */
float cell_x(const Para *p, int col, float total); /* where a column starts, in a table that wide */
int ed_column_width(int wider);                    /* the caret's column, taking from or giving to the one beside it */
void ed_keep(int which);        /* turns KEEP_NEXT or KEEP_LINES on or off for the paragraphs selected */
float drop_size(const Para *p); /* the size in points of its tall first letter, or 0 when it has none */
float drop_fall(const Para *p); /* how far below the first baseline that letter stands */
int ed_drop_cap(void);          /* 1 on, 0 off, -1 when this paragraph can't have one */
int ed_first_line(int on);      /* 0 when the caret is not at the start of a paragraph that can take it */
void ed_shade(u32 rgb);         /* the selected paragraphs' background; 0 removes it */
void ed_toggle_line(void);      /* a line under the caret's paragraph */
void ed_toggle_box(void);       /* a box round the selected paragraphs, or off again */
void ed_move_para(int by);      /* the caret's paragraph up or down */
Pos word_bounds(Pos p, Pos *end);
float line_x_at(const Para *p, const Ln *l, int idx); /* from page left */
float para_indent(const Para *p);
int indent_from_file(const Para *p); /* are the file's own indents still the ones in force? */
int para_number(int pi);
#endif
