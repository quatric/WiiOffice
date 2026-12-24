#ifndef DECK_H
#define DECK_H
#include <gccore.h>

#define COLOR_AUTO   0x1000000u /* theme text color */
#define COLOR_ACCENT 0x1000001u /* theme accent fill */
#define COLOR_NONE   0x2000000u

enum {
    OB_TEXT,
    OB_RECT,
    OB_RRECT,
    OB_OVAL,
    OB_TRI,
    OB_LINE,
    OB_ARROW,
    OB_PIC,
    OB_DIAMOND,
    OB_PENTA,
    OB_HEXA,
    OB_STAR,
    OB_TABLE,
    OB_BLOCKARROW,
    OB_CHEVRON,
    OB_PARA,
    OB_CALLOUT,
    OB_PLUS,
    OB_HEART
};
enum { PH_NONE, PH_TITLE, PH_BODY, PH_SUBTITLE };
enum { AL_L, AL_C, AL_R, AL_J };
enum { F_B = 1, F_I = 2, F_U = 4, F_S = 8 };
enum { VA_TOP, VA_MID, VA_BOT };
enum { TR_NONE, TR_FADE, TR_PUSH, TR_WIPE, TR_COVER, TR_ZOOM, TR_SPLIT, TR_BLINDS };

enum { NUM_ARABIC, NUM_ALPHA_LC, NUM_ALPHA_UC, NUM_ROMAN_LC, NUM_ROMAN_UC };
enum { NUM_PERIOD, NUM_PAREN, NUM_BOTH, NUM_PLAIN };

#define SHADE_OWN 0xFFFF /* Obj.paint of a shading chosen here, which saving writes out itself */

typedef struct {
    char *s;
    u8 flags, align, font, bullet;
    u8 spread; /* line spacing in tenths; 0 is single */
    u16 rich;  /* 1 + the runs it had in the file, which saving puts back while it is unchanged */
    u16 face;  /* 1 + the typeface the file named, where font is only the nearest of ours */
    u16 size2;
    u32 color;
    u8 level;         /* how deep in the list, 0 to 8 */
    u16 frame;        /* 1 + the list and spacing settings the file gave it; see pptx.c */
    u16 mark, from;   /* the bullet character, 0 for a dot; the number a list starts at, 0 for one */
    u8 numbering;     /* NUM_ kind in the low three bits, NUM_ punctuation above */
    u8 filled, cellv; /* a table cell: whether it has a colour of its own, and 0 top, 1 middle, 2 foot */
    u32 cfill;        /* that colour, as Obj.fill */
    u8 lit;           /* highlighted, in hl, a colour as Obj.fill */
    u32 hl;
} SPara; /* font: 0 Calibri 1 Times 2 Arial 3 Cambria */

typedef struct {
    int type, ph;
    float x, y, w, h;
    u32 fill, line;
    u8 clear;      /* how see-through the fill is, in percent */
    u32 clearfill; /* the fill that goes for; another colour chosen since is solid */
    float linew;
    u8 dash; /* the outline: 0 solid, 1 dashed, 2 dotted */
    u8 valign;
    u8 rows, cols;            /* a table: one paragraph per cell, row by row */
    u16 tcw[12], trh[30];     /* its columns' widths and rows' heights against each other; all 0 is even */
    u16 joinl[30], joinu[30]; /* cells merged with the one to their left, or above: bit per column, by row */
    u8 anim;                  /* in the show it appears on a click */
    u8 anim0;                 /* what anim was when the file was read */
    u16 paint;                /* a shaded or patterned filling, as the file wrote it, and the colour that */
    u32 paint_for;            /* stands for it here: once another is chosen it no longer goes */
    u16 ends, dashx;          /* the file's own line ends and dash pattern, and what they stood for here */
    u8 ends_for, dash_for;
    u16 effects, depth; /* glows, reflections and the like, and 3-D settings, as the file wrote them */
    u8 effects_shadow;  /* whether it had a shadow then: switched since, the effects no longer go */
    u8 shade_way;       /* a shaded filling runs: 1 to the right, 2 down, 3 to the left, 4 up; 0 is flat */
    u32 shade_to;       /* and ends in this colour */
    u8 nmid, mid_at[4]; /* colours a file placed between the two, and how far along, in percent */
    u32 mid[4];
    u8 glow; /* how far a glow the file gave reaches, in points; 0 for none */
    u32 glow_c;
    u8 shadow;      /* a filled shape casts one */
    u8 flip;        /* 1 mirrored left to right, 2 top to bottom */
    u16 xid;        /* its id in the file that was loaded */
    u8 marked;      /* one of several selected together (editor only) */
    u16 grp;        /* objects of a slide with the same number are grouped; 0 is on its own */
    u16 geom, body; /* 1 + the outline and text box settings the file gave it; see pptx.c */
    u8 geom_for;    /* the type it was when it was read: reshaped since, the outline no longer fits */
    SPara *p;
    int np, pcap;
    u8 *img;
    long imgn;
    char imgext[8];
    char label[32];
    u8 link;       /* what a click on it does in the show: 0 nothing, 1 next, 2 back, 3 first, 4 last slide, 5 ends it,
                      LINK_WEB and up: a web address, see deck_url */
    s32 rot;       /* the angle the file gave that is not shown here, in 60000ths of a degree; saving keeps it */
    u8 turn;       /* quarter turns clockwise a picture is shown at; x, y, w, h is the box it fills */
    char alt[200]; /* its description, for those who cannot see it */
    int crop[4];   /* what is cut off a picture: left, top, right, bottom before turning, in 100000ths */
} Obj;

typedef struct {
    Obj *o;
    int n, cap;
    u32 bg;
    u8 fade;    /* the background shades downwards into fade_colour() */
    u8 trans;   /* slide show transition into this slide: TR_* */
    u8 speed;   /* and how long it takes: 0 fast, 1 medium, 2 slow */
    u8 after;   /* seconds before the show moves on by itself; 0 waits for a click */
    u8 hidden;  /* left out of the show */
    u8 noclick; /* the file says only the timer moves on from it; kept for saving */
    char *notes;
    u16 timing;       /* the file's own animations, as written; see put_timing */
    char section[48]; /* the name of the section that starts at this slide; empty when none does */
} Slide;

typedef struct {
    const char *name;
    u32 bg, text, title, accent[6];
} Theme;

typedef struct {
    Slide **s;
    int n, cap;
    float w, h;
    int theme;
    char headfont[48], bodyfont[48]; /* the theme typefaces the file came with; empty for our Calibri */
    int numbers;                     /* slide numbers in the corner */
    int date;                        /* today's date along the foot */
    int loop;                        /* the show starts again after the last slide, until Esc */
    char footer[256];
} Deck;
extern Deck DK;
extern const Theme THEMES[];
#define NTHEMES 10
/* how many of a slide's appearing objects are drawn; -1 for all */
extern int deck_reveal;
void deck_today(char *out, int n);
extern float deck_fly; /* how far the object just revealed has come in, 0 to 1 */
extern int deck_modified;
extern int deck_dropped; /* unsupported objects dropped on load */

void deck_reset(void);
Slide *slide_new(int at);                    /* empty slide */
Slide *slide_new_layout(int at, int layout); /* 0 title slide, 1 title+content, 2 title only, 3 blank,
                                                4 two content, 5 section header, 6 comparison */
Slide *slide_dup(int at);
void slide_delete(int at);
int slide_set_layout(int at, int layout); /* another layout for a slide that has things on it */
int slide_reset(int at); /* its placeholders back where and how the layout has them; 0 when it has none */
void slide_move(int from, int to);
Obj *slide_add(Slide *s, int type, float x, float y, float w, float h);
void obj_free(Obj *o);
void slide_del_obj(Slide *s, int i);
void slide_to_front(Slide *s, int i);
void slide_to_back(Slide *s, int i);
SPara *obj_add_para(Obj *o, const char *text);
/* a stretch of a paragraph with a format of its own, from the file */
typedef struct {
    u16 start, len; /* bytes of the text */
    u8 flags;       /* F_B, F_I, F_U, F_S */
    u32 color;      /* as SPara.color */
    u32 mark;       /* the colour highlighted behind it, as SPara.color; COLOR_NONE for none */
} SRun;
/* the stretches of a paragraph that still is what the file formatted; NULL and 0 otherwise */
const SRun *deck_runs(const SPara *p, int *n);
/* typeface names for SPara.face: 0 for none or when the table is full; names last for the whole run */
int deck_face(const char *name);
const char *deck_face_name(int face);
/* how far across (or down) a table its column c (row r) starts, from 0 to 1 */
float table_left(const Obj *o, int c);
float table_top(const Obj *o, int r);
/* the colour of lettering that shows on a cell of this one */
u32 table_ink(u32 back);
/* how many rows and columns the cell at (r, c) covers; 0 and 0 if it is under another */
void table_span(const Obj *o, int r, int c, int *rows, int *cols);
/* the cell showing at this place, both from 0 to 1 */
int table_at(const Obj *o, float across, float down);
/* joins the cell at i with the one to its right, or below; 0 if the two would not make a rectangle */
int table_merge(Obj *o, int i, int down);
int table_split(Obj *o, int i);              /* 0 if that cell is not a merged one */
void obj_set_text(Obj *o, const char *text); /* replaces text; keeps first paragraph format */
/* a box's text as it is edited: each level a bulleted line is indented by shows as two leading spaces */
char *obj_get_outline(Obj *o);
void obj_set_outline(Obj *o, const char *text);
char *obj_get_text(Obj *o);          /* malloc'd, '\n' separated */
u32 theme_color(u32 c, int is_fill); /* resolve AUTO/ACCENT */
void fmt_default_para(SPara *p, int ph);

/* snapshot undo */
#define LINK_WEB 6
int deck_url_add(const char *url); /* the link code for an address, 0 if there is no room */
const char *deck_url(int link);
void deck_urls_clear(void);

typedef struct DeckSnap DeckSnap;
DeckSnap *deck_snap(void);
void deck_snap_restore(DeckSnap *s);
void deck_snap_free(DeckSnap *s);

/* text layout inside an object */
typedef struct {
    int para, start, end;
    float x, y, w, h, asc;
    float sp; /* in a justified line, what each space before jend is widened by */
    int jend;
} TLine;
typedef struct {
    TLine ln[256];
    int n;
    float scale, total_h, top;
} TLayout;
void obj_layout(const Obj *o, TLayout *L);
int obj_hit_text(const Obj *o, float lx, float ly, int *para, int *idx); /* local point in pts relative to object */
int obj_caret_pos(const Obj *o, int para, int idx, float *x, float *y, float *h);

/* rendering. k = pixels per point; (ox,oy) = slide top-left in pixels */
extern const Obj *deck_typing;     /* the box being typed in, whose unfinished word is not marked */
enum { R_THUMB = 1, R_SPELL = 2 }; /* R_SPELL: underline unknown words, in the editing view */
void slide_render(const Slide *s, float ox, float oy, float k, int flags, const Obj *editing, int cp, int ci);
void obj_render(const Obj *o, float ox, float oy, float k, int flags, int edit, int cp, int ci);
float font_adv(int face, u32 cp, float pt);

int pptx_load(const char *path);
int pptx_save(const char *path);
extern int pptx_keep_urls;
/* the slides of another presentation, put in after slide `after`; how many came, 0 if it could not be read */
int deck_reuse(const char *path, int after);
u32 fade_colour(u32 bg); /* 0xRRGGBB at the foot of a faded background */
#endif
