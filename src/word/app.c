/* WiiWord - an Office-style word processor for the Wii.
 * libwiiinput: pointer, keyboard, pads.  libwiiosk: on-screen keyboard.
 * libwiiupdate: GitHub release updates. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <math.h>
#include <dirent.h>
#include <sys/stat.h>
#include <gccore.h>
#include <wiiuse/wpad.h>
#include <fat.h>
#include <input_wii.h>
#include <wiiosk.h>
#include <wiiosk_input_wii.h>
#include <wiiupdate.h>
#include "gfx.h"
#include "ribscroll.h"
#include "doc.h"
#include "spell.h"
#include "docx.h"
#include "pdf.h"
#include "icons.h"
#include "help.h"
#include "symbols.h"
#include "image.h"
#include "recent.h"

#define APP_NAME    "WiiWord"
#define APP_VERSION "0.4.0"
#define UPD_OWNER   "quatric"
#ifdef SUITE
#define UPD_REPO "WiiOffice"
#define main     word_main
#else
#define UPD_REPO "WiiWord"
#endif
#define DOC_DIR  "/WiiWord"

/* ------------------------------------------------------------- palette */
#define C_BLUE   RGB(43, 87, 154)
#define C_BLUE_D RGB(30, 64, 120)
#define C_RIBBON RGB(243, 243, 243)
#define C_LINE   RGB(218, 219, 220)
#define C_HOVER  RGB(213, 225, 242)
#define C_PRESS  RGB(163, 189, 227)
#define C_ACTIVE RGB(201, 218, 241)
#define C_WORK   RGB(230, 230, 230)
#define C_TEXT   RGB(68, 68, 68)
#define C_WHITE  RGB(255, 255, 255)
#define C_SEL    COL(153, 201, 239, 255)

#define TITLE_H  22
#define TAB_H    22
#define RIB_H    78
#define STATUS_H 20
#define SB_W     12

enum { TAB_FILE, TAB_HOME, TAB_INSERT, TAB_LAYOUT, TAB_REVIEW, TAB_VIEW, NTABS };
static const char *tab_names[NTABS] = {"File", "Home", "Insert", "Layout", "Review", "View"};

enum {
    CMD_NONE,
    CMD_BOLD,
    CMD_ITALIC,
    CMD_UL,
    CMD_STRIKE,
    CMD_SIZEUP,
    CMD_SIZEDN,
    CMD_FONT,
    CMD_COLOR,
    CMD_ALIGN,
    CMD_BULLET,
    CMD_NUMBER,
    CMD_STYLE,
    CMD_CUT,
    CMD_COPY,
    CMD_PASTE,
    CMD_FIND,
    CMD_FINDNEXT,
    CMD_FINDCASE,
    CMD_FINDWHOLE,
    CMD_REPLMENU,
    CMD_REPLONE,
    CMD_REPLACE,
    CMD_COUNT,
    CMD_SPELL,
    CMD_SPELLPICK,
    CMD_SPELLSKIP,
    CMD_COMMENT,
    CMD_NEXTCOMMENT,
    CMD_NOCOMMENTS,
    CMD_TRACK,
    CMD_NEXTCHANGE,
    CMD_ACCEPT,
    CMD_REJECT,
    CMD_ACCEPTALL,
    CMD_REJECTALL,
    CMD_COMPARE,
    CMD_COMPAREWITH,
    CMD_SYMBOLMENU,
    CMD_SYMBOL,
    CMD_CHECKBOX,
    CMD_CHOOSE,
    CMD_SPACING,
    CMD_FLAG,
    CMD_CASE,
    CMD_CLEARFMT,
    CMD_PAINTER,
    CMD_GOTO,
    CMD_HELP,
    CMD_DELWORD,
    CMD_UNDO,
    CMD_REDO,
    CMD_SELALL,
    CMD_SORT,
    CMD_HLINE,
    CMD_PBOX,
    CMD_SHADEMENU,
    CMD_SHADE,
    CMD_MARKS,
    CMD_RULER,
    CMD_NAV,
    CMD_PAGEBG,
    CMD_PAGEBORDER,
    CMD_WATERMARK,
    CMD_LINENUMS,
    CMD_SETBG,
    CMD_SAVE,
    CMD_SAVEAS,
    CMD_PDF,
    CMD_NEW,
    CMD_OPEN,
    CMD_UPDATE,
    CMD_ABOUT,
    CMD_EXIT,
    CMD_PAGEBREAK,
    CMD_DROPCAP,
    CMD_BLANKPAGE,
    CMD_COVER,
    CMD_TXTMENU,
    CMD_TXTFILE,
    CMD_DATE,
    CMD_MARGIN,
    CMD_PAGENUM,
    CMD_PAGEMENU,
    CMD_PAGEFMT,
    CMD_PAGESTART,
    CMD_TITLEPAGE,
    CMD_PICMENU,
    CMD_PICTURE,
    CMD_PICSIZE,
    CMD_CROPMENU,
    CMD_ALTTEXT,
    CMD_FOOTNOTE,
    CMD_NOTEMENU,
    CMD_CAPTION,
    CMD_XREFMENU,
    CMD_XREF,
    CMD_ULMENU,
    CMD_ULSTYLE,
    CMD_CAPMENU,
    CMD_FIGURES,
    CMD_TABMENU,
    CMD_TABSTOP,
    CMD_CROP,
    CMD_HEADER,
    CMD_LINK,
    CMD_FOOTER,
    CMD_AUTOCORR,
    CMD_TABLEMENU,
    CMD_TOTABLE,
    CMD_TOTEXT,
    CMD_ROWSORT,
    CMD_HEADROW,
    CMD_READ,
    CMD_CELLSUM,
    CMD_CELLMERGE,
    CMD_CELLSPLIT,
    CMD_CELLALIGN,
    CMD_ROWHEIGHT,
    CMD_COLWIDTH,
    CMD_LINESP,
    CMD_INDENT,
    CMD_HANG,
    CMD_HEADINGS,
    CMD_CONTENTS,
    CMD_JUMP,
    CMD_TABLE,
    CMD_ROWADD,
    CMD_ROWABOVE,
    CMD_COLLEFT,
    CMD_ROWDEL,
    CMD_COLADD,
    CMD_COLDEL,
    CMD_TABLEDEL,
    CMD_PAGESIZE,
    CMD_ORIENT,
    CMD_COLUMNS,
    CMD_KEEPMENU,
    CMD_KEEP,
    CMD_ZOOM,
    CMD_FIT,
    CMD_TYPE,
    CMD_FONTMENU,
    CMD_COLORMENU,
    CMD_HLMENU,
    CMD_HIGHLIGHT,
    CMD_SIZEMENU,
    CMD_SIZE
};

/* ---------------------------------------------------------- app state */
static int quit_req;
static int cur_tab = TAB_HOME;
static int ribbon_open = 1;
static unsigned tab_click_frame;
static int backstage, bs_page; /* bs_page: 0 info, 1 open */
static char path[256];
static float zoom = 1.0f;
/* one letter with its effects: bits for outline, shadow, emboss and imprint, in that order */
static void effect_glyph(int effects, int face, int px, u32 cp, float x, float y, u32 ink, float wide)
{
    float d = zoom < 1 ? 1 : (float)(int)(zoom + 0.5f);
    if (effects & (4 | 8)) { /* raised or pressed in: a light edge one side, a dark one the other */
        float up = effects & 4 ? -d : d;
        gfx_glyph_wide(face, px, cp, x + up, y + up, RGB(200, 200, 200), wide);
        gfx_glyph_wide(face, px, cp, x - up, y - up, RGB(96, 96, 96), wide);
        gfx_glyph_wide(face, px, cp, x, y, RGB(255, 255, 255), wide);
        return;
    }
    if (effects & 2) gfx_glyph_wide(face, px, cp, x + d, y + d, RGB(160, 160, 160), wide);
    if (effects & 1) {
        for (int k = 0; k < 4; k++)
            gfx_glyph_wide(face, px, cp,
                           x + (k == 0   ? -d
                                : k == 1 ? d
                                         : 0),
                           y + (k == 2   ? -d
                                : k == 3 ? d
                                         : 0),
                           ink, wide);
        ink = RGB(255, 255, 255);
    }
    gfx_glyph_wide(face, px, cp, x, y, ink, wide);
}

static void uline_box(void *ud, float x, float y, float w, float h)
{
    gfx_rect(x, y, w, h, *(const u32 *)ud);
}
static int show_marks; /* spaces, tabs and paragraph ends drawn */ /* pixels per point */
static float scroll_y, scroll_x;
static int want_scroll;
static int frame;
static float mx, my;
static int cursor_on;
static int click_raw, held_raw, rel_raw, ui_click;
static int dbl_click;
static const char *toast;
static int toast_ttl;

static void set_toast(const char *m)
{
    toast = m;
    toast_ttl = 180;
}

static int show_nav; /* the list of headings down the left */
static int nav_w(void);
static int view_x(void)
{
    return nav_w();
}
#define RULER_H 14
static int show_ruler;
static int reading; /* Read Mode: the page fills the screen and nothing can change it */

static int nav_w(void)
{
    return show_nav && !reading ? 152 : 0;
}
static int view_y(void)
{
    if (reading) return 0;
    return TITLE_H + TAB_H + (ribbon_open ? RIB_H : 0) + (show_ruler ? RULER_H : 0);
}
static int view_w(void)
{
    return gfx_w() - SB_W;
}
static int view_h(void)
{
    return gfx_h() - STATUS_H - view_y();
}

/* ----------------------------------------------------------- UI widgets */
static int hover(float x, float y, float w, float h)
{
    return cursor_on && mx >= x && mx < x + w && my >= y && my < y + h;
}

static float text_cx(int face, int px, const char *s, float x, float w)
{
    return x + (w - gfx_text_w(face, px, s)) / 2;
}

/* returns 1 when clicked */
static int btn(float x, float y, float w, float h, const char *label, int face, int px, int active, int enabled)
{
    ribscroll_mark(x + w);
    int hv = enabled && hover(x, y, w, h);
    if (active) {
        gfx_rect(x, y, w, h, hv ? C_PRESS : C_ACTIVE);
        gfx_frame(x, y, w, h, RGB(98, 142, 205));
    } else if (hv) {
        gfx_rect(x, y, w, h, held_raw ? C_PRESS : C_HOVER);
        gfx_frame(x, y, w, h, RGB(163, 189, 227));
    }
    u32 col = enabled ? C_TEXT : RGB(160, 160, 160);
    if (label) gfx_text(face, px, label, text_cx(face, px, label, x, w), y + (h + px * 0.7f) / 2, col);
    if (hv && ui_click) {
        ui_click = 0;
        click_raw = 0;
        return 1;
    }
    return 0;
}

static void vsep(float x, float y, float h)
{
    gfx_line(x, y, x, y + h, C_LINE);
}

/* ------------------------------------------------------------- popups */
typedef struct {
    char label[40];
    int cmd, arg;
    u32 sw;
    int face;
} PItem;
#define POPUP_ROWS 20 /* a longer menu is shown a page at a time */
static PItem pitems[128];
static int pn, ppage, px_, py_, pw_;
static int psel = -1; /* the row of the menu the arrow keys are on */

static void popup_close(void)
{
    pn = ppage = 0;
    psel = -1;
}
static void popup_add(const char *l, int cmd, int arg, u32 sw, int face)
{
    if (pn >= 128) return;
    snprintf(pitems[pn].label, sizeof pitems[pn].label, "%s", l);
    pitems[pn].cmd = cmd;
    pitems[pn].arg = arg;
    pitems[pn].sw = sw;
    pitems[pn].face = face;
    pn++;
}

static void do_cmd(int cmd, int arg);

static void popup_draw(void)
{
    if (!pn) return;
    int rh = 20, paged = pn > POPUP_ROWS;
    int from = paged ? ppage * (POPUP_ROWS - 1) : 0;
    int rows = !paged ? pn : pn - from < POPUP_ROWS - 1 ? pn - from : POPUP_ROWS - 1;
    int h = (rows + paged) * rh + 4;
    float w = 0;
    for (int i = 0; i < pn; i++) {
        float t = gfx_text_w(pitems[i].face, 12, pitems[i].label) + 40;
        if (t > w) w = t;
    }
    pw_ = w < 90 ? 90 : w;
    if (px_ + pw_ > gfx_w()) px_ = gfx_w() - pw_ - 2;
    if (py_ + h > gfx_h()) py_ = gfx_h() - h - 2;
    gfx_rect(px_ + 2, py_ + 2, pw_, h, COL(0, 0, 0, 60));
    gfx_rect(px_, py_, pw_, h, C_WHITE);
    gfx_frame(px_, py_, pw_, h, RGB(171, 171, 171));
    int hit = -1;
    for (int i = from; i < from + rows; i++) {
        float y = py_ + 2 + (i - from) * rh;
        int hv = hover(px_ + 1, y, pw_ - 2, rh);
        if (hv || i == psel) gfx_rect(px_ + 1, y, pw_ - 2, rh, C_HOVER);
        if (hv && click_raw) hit = i;
        if (pitems[i].sw != 0xFFFFFFFF) {
            gfx_rect(px_ + 6, y + 4, 12, 12, (pitems[i].sw << 8) | 255);
            gfx_frame(px_ + 6, y + 4, 12, 12, RGB(120, 120, 120));
        }
        gfx_text(pitems[i].face, 12, pitems[i].label, px_ + (pitems[i].sw != 0xFFFFFFFF ? 24 : 8), y + 14, C_TEXT);
    }
    int more = 0;
    if (paged) { /* the last row turns to the next page */
        float y = py_ + 2 + rows * rh;
        if (hover(px_ + 1, y, pw_ - 2, rh)) {
            gfx_rect(px_ + 1, y, pw_ - 2, rh, C_HOVER);
            more = click_raw;
        }
        gfx_text(0, 12, "More...", px_ + 8, y + 14, C_TEXT);
    }
    if (more) {
        click_raw = 0;
        ppage = from + rows < pn ? ppage + 1 : 0;
        psel = -1;
    } else if (click_raw) {
        click_raw = 0;
        if (hit >= 0) {
            int c = pitems[hit].cmd, a = pitems[hit].arg;
            popup_close();
            do_cmd(c, a);
        } else
            popup_close();
    }
}

/* ------------------------------------------------------------- modal */
static struct {
    int active;
    char title[48], text[96], more[96], score[96]; /* more and score: optional further lines */
    const char *b[3];
    int act, arg;
} modal;
enum { A_NONE, A_NEW, A_OPEN, A_EXIT };
static int pending, pending_arg;

static void modal_open(const char *title, const char *text, const char *b1, const char *b2, const char *b3, int act)
{
    modal.active = 1;
    modal.score[0] = 0;
    modal.act = act;
    snprintf(modal.title, sizeof modal.title, "%s", title);
    snprintf(modal.text, sizeof modal.text, "%s", text);
    modal.more[0] = 0;
    modal.b[0] = b1;
    modal.b[1] = b2;
    modal.b[2] = b3;
}

/* ------------------------------------------------------- file handling */
static const char *ext_of(const char *p)
{
    const char *d = strrchr(p, '.');
    return d ? d : "";
}
static const char *base_of(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

/* The writer produces .docx (or plain .txt). Any other name, such as "letter.doc", would put docx data
 * in a file Word cannot open and the Open list would never show, so turn it into a .docx name. */
static void fix_save_name(char *name, size_t cap)
{
    for (char *c = name; *c; c++)
        if (*c == '/' || *c == '\\' || *c == ':') *c = '_';
    const char *ext = ext_of(name);
    if (!strcasecmp(ext, ".docx") || !strcasecmp(ext, ".txt") || !strcasecmp(ext, ".md")) return;
    if (!strcasecmp(ext_of(name), ".doc")) name[strlen(name) - 4] = 0;
    strncat(name, ".docx", cap - strlen(name) - 1);
}

static int save_to(const char *p)
{
    mkdir(DOC_DIR, 0777);
    if (!strcasecmp(ext_of(p), ".md")) { /* a copy to hand on; the document stays what it was */
        set_toast(md_save(p) ? "Exported as Markdown." : "Could not save (is an SD card inserted?).");
        return 0; /* not a save, so nothing waiting on one goes ahead */
    }
    int ok = !strcasecmp(ext_of(p), ".txt") ? txt_save(p) : docx_save(p);
    if (ok) {
        recent_add(DOC_DIR, p);
        snprintf(path, sizeof path, "%s", p);
        set_toast("Saved.");
    } else
        set_toast("Could not save (is an SD card inserted?).");
    return ok;
}

static int load_from(const char *p)
{
    int ok = !strcasecmp(ext_of(p), ".txt") ? txt_load(p) : docx_load(p);
    if (ok) {
        recent_add(DOC_DIR, p);
        snprintf(path, sizeof path, "%s", p);
        scroll_y = scroll_x = 0;
        undo_clear();
        undo_checkpoint();
        doc_modified = 0;
    } else {
        set_toast("Could not open that file.");
    }
    return ok;
}

static char flist[200][64];
static int fcount;
static int fsel; /* the file the keyboard is on */
static void scan_files(void)
{
    fcount = 0;
    DIR *d = opendir(DOC_DIR);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && fcount < 200) {
        const char *x = ext_of(e->d_name);
        if (strcasecmp(x, ".docx") && strcasecmp(x, ".txt")) continue;
        if (strlen(e->d_name) >= 64) continue;
        snprintf(flist[fcount++], 64, "%s", e->d_name);
    }
    closedir(d);
    recent_order(DOC_DIR, flist, fcount);
    fsel = 0;
}

/* ------------------------------------------------------------- OSK */
static osk_keyboard *osk;
void ui_osk_key(osk_input *in, const input_key_event *ev); /* common/ui.c */
static input_key_event oskq[16];                           /* keys pressed while the on-screen keyboard is up */
static int oskn;
static int osk_purpose;     /* 1 insert, 2 save-as name */
static int running_at = -1; /* the section break whose head or foot is being typed; -1 for the last section */

static void osk_open(int purpose, const char *title, const char *initial, unsigned flags)
{
    osk_config cfg;
    OSK_DefaultConfig(&cfg);
    cfg.title = title;
    cfg.initial = initial;
    cfg.max_chars = purpose == 2                   ? 80
                    : purpose == 8                 ? NOTELEN - 20
                    : purpose == 7 || purpose == 9 ? sizeof PG.header - 1
                                                   : 1024;
    cfg.layout = OSK_SystemLayout();
    cfg.flags = flags | OSK_FLAG_GX_READY | OSK_FLAG_PREDICT_OFF | (gfx_w() > 640 ? OSK_FLAG_WIDESCREEN : 0);
    cfg.screen_width = gfx_w();
    cfg.screen_height = gfx_h();
    oskn = 0;
    osk = OSK_Create(&cfg);
    osk_purpose = purpose;
}

/* ----------------------------------------------------- edit grouping */
static int last_kind, last_edit_frame;
static Pos edited = {-1, 0}; /* where the last change was made, for Shift+F5 */
static int edit_due;         /* one is being made: note where the caret ends up */

static void ck(int kind)
{
    edit_due = 1;
    if (kind == 0 || kind != last_kind || frame - last_edit_frame > 90) undo_checkpoint();
    last_kind = kind;
    last_edit_frame = frame;
    want_scroll = 1;
}

static void perform(int act, int arg);
static void build_template(int t);
static void request(int act, int arg)
{
    if (!doc_modified) {
        perform(act, arg);
        return;
    }
    pending = act;
    pending_arg = arg;
    modal_open("WiiWord", "Do you want to save changes to this document?", "Save", "Don't Save", "Cancel", act);
}

/* a copy of unsaved work every two minutes, for after a crash or a power cut */
static void autorecover(void)
{
    static int since;
    if (!doc_modified) {
        since = 0;
        return;
    }
    if (++since < 120 * 60) return;
    since = 0;
    mkdir(DOC_DIR, 0777);
    int ok = docx_save(DOC_DIR "/AutoRecover.docx");
    doc_modified = 1;
    if (ok) set_toast("AutoRecover copy saved.");
}

static int autocorrect = 1;
static char pics_list[100][64];

static void add_picture(int i)
{
    char p[300];
    snprintf(p, sizeof p, "%s/%s", DOC_DIR, pics_list[i]);
    FILE *f = fopen(p, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    u8 *data = n > 8 && n < 6 * 1024 * 1024 ? malloc(n) : NULL;
    int ok = data && fread(data, 1, n, f) == (size_t)n, w = 0, h = 0;
    fclose(f);
    if (!ok || !image_size(data, n, &w, &h)) {
        free(data);
        set_toast("Could not read that picture.");
        return;
    }
    int pic = pic_add(data, n);
    if (!pic) {
        set_toast("This document has all the pictures it can hold.");
        return;
    }
    float wide = col_width() * 0.75f, k = w > wide ? wide / w : 1;
    ck(0);
    ed_insert_pic(pic, w * k, h * k);
    want_scroll = 1;
}

/* a finished word gets tidied, as the space or full stop after it is typed */
static void typed(u32 c)
{
    if (autocorrect && c == ' ' && !ed_has_sel()) { /* "- ", "* " or "1. " opening a paragraph starts a list */
        const Para *p = &D.p[caret.p];
        const u32 *t = p->t;
        int kind = 0;
        if (!p->list && !p->tbl && !p->pic) {
            if (caret.i == 1 && (t[0] == '-' || t[0] == '*'))
                kind = 1;
            else if (caret.i == 2 && t[0] == '1' && (t[1] == '.' || t[1] == ')'))
                kind = 2;
        }
        if (kind) {
            ed_insert_cp(c);
            ck(0); /* so that Undo gives back what was typed */
            anchor = (Pos){caret.p, 0};
            ed_delete_sel();
            ed_list(kind);
            return;
        }
    }
    if (autocorrect && (c == '"' || c == '\'')) { /* curled to open or to close, by what is before it */
        Pos a, b;
        ed_sel_range(&a, &b);
        const Para *q = &D.p[a.p];
        u32 before = a.i > 0 && a.i <= q->len ? q->t[a.i - 1] : 0;
        int open = !before || before == ' ' || before == '\t' || before == '\n' || before == '(' || before == '[' ||
                   before == '{' || before == 0x2014 || before == 0x2013 || before == 0x2018 || before == 0x201C;
        c = c == '"' ? (open ? 0x201C : 0x201D) : (open ? 0x2018 : 0x2019);
    }
    ed_insert_cp(c);
    if (autocorrect && (c == ' ' || c == '.' || c == ',' || c == '!' || c == '?' || c == ':' || c == ';'))
        ed_autocorrect();
}

/* tidies the last word of a line, which no space or stop has followed */
static void end_word(void)
{
    if (!autocorrect || ed_has_sel() || !caret.i || D.p[caret.p].t[caret.i - 1] == ' ') return;
    ed_insert_cp(' ');
    ed_autocorrect();
    ed_backspace();
}

/* text from the on-screen keyboard is put in as if typed, so that AutoCorrect sees it */
static void type_text(const char *s)
{
    u32 c;
    while ((c = gfx_utf8_next(&s))) {
        if (c == '\n') end_word();
        if (c == '\n' || c == '\t' || c == '\r') {
            char one[2] = {(char)c, 0};
            ed_insert_utf8(one);
        } else
            typed(c);
    }
    end_word();
}

static void perform(int act, int arg)
{
    switch (act) {
    case A_NEW:
        doc_reset();
        path[0] = 0;
        scroll_y = 0;
        undo_clear();
        undo_checkpoint();
        backstage = 0;
        if (arg > 0) build_template(arg);
        undo_clear();
        undo_checkpoint();
        doc_modified = 0;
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

static const u32 palette[8] = {0x000000, 0xC00000, 0xED7D31, 0x548235, 0x2F5496, 0x7030A0, 0x7F7F7F, 0xFF0000};
static const char *palette_names[8] = {"Automatic", "Dark Red", "Orange", "Green", "Blue", "Purple", "Gray", "Red"};

static void set_zoom(float z)
{
    if (z < 0.3f) z = 0.3f;
    if (z > 4.0f) z = 4.0f;
    float cy = (scroll_y + view_h() / 2) / zoom;
    zoom = z;
    scroll_y = cy * zoom - view_h() / 2;
    if (scroll_y < 0) scroll_y = 0;
}

/* ------------------------------------------------------- find and replace */
static char find_s[64];
static char spell_list[8][SPELL_LEN], spell_word[64];
static int note_at_end; /* the note about to be written goes at the end */
static int help_open, help_page;
static int painting; /* the format painter is loaded */
static Fmt paint;

static const HelpRow help_rows[] = {
    {"Ctrl+N / O / S", "New, open, save"},
    {"F12", "Save as"},
    {"Ctrl+P", "Export PDF"},
    {"Up / Down, Enter", "Pick a file (Open)"},
    {"Ctrl+Z / Y", "Undo, redo"},
    {"Ctrl+X / C / V", "Cut, copy, paste"},
    {"Ctrl+Alt+V", "Paste text without formatting"},
    {"Drag selected text", "Move it"},
    {"Click in the left margin", "Select the line"},
    {"Double-click there", "Select the paragraph"},
    {"Ctrl+click", "Select the sentence"},
    {"Double-click top or bottom", "Edit header, footer"},
    {"Ctrl+Alt+C R T E", "Type \u00a9 \u00ae \u2122 \u20ac"},
    {"Alt+Shift+D / T", "Insert the date, the time"},
    {"Ctrl+A", "Select all"},
    {"Ctrl+F / G / H", "Find, next, replace"},
    {"F4", "Replace this match, find next"},
    {"Ctrl+B / I / U", "Bold, italic, underline"},
    {"Ctrl+D", "Next font"},
    {"Ctrl+] / [", "Bigger, smaller text"},
    {"Ctrl+Shift+> <", "Bigger, smaller text"},
    {"Ctrl+= / Shift +", "Subscript, superscript"},
    {"Ctrl+Shift+H", "Highlight"},
    {"Ctrl+Shift+X", "Strikethrough"},
    {"Shift+F3", "Change case"},
    {"Ctrl+Shift+A", "All caps"},
    {"Ctrl+Shift+K", "Small caps"},
    {"Ctrl+Shift+D", "Double underline"},
    {"Ctrl+Space", "Clear formatting"},
    {"Ctrl+Shift+Space", "Non-breaking space"},
    {"Ctrl+Alt+. / -", "Ellipsis, em dash"},
    {"Ctrl+Shift+C / V", "Copy, paint format"},
    {"Ctrl+L / E / R / J", "Align / justify"},
    {"Ctrl+K", "Link"},
    {"Ctrl+1 / 2 / 3", "Heading 1, 2, 3"},
    {"Ctrl+0", "Normal style"},
    {"Ctrl+Shift+L", "Bulleted list"},
    {"Ctrl+Shift+N", "Numbered list"},
    {"Ctrl+Shift+8", "Show formatting marks"},
    {"Ctrl+Enter", "Page break"},
    {"Shift+Enter", "Line break"},
    {"Ctrl+Backspace", "Delete word"},
    {"Ctrl+Delete", "Delete next word"},
    {"Ctrl+Left / Right", "Move by word"},
    {"Ctrl+Up / Down", "Move by paragraph"},
    {"Ctrl+Home / End", "Start, end of document"},
    {"Shift+arrows", "Select"},
    {"F5", "Go to page"},
    {"Shift+F5", "Back to the last change"},
    {"F7", "Spelling"},
    {"Ctrl+Alt+PgDn / PgUp", "Next, previous heading"},
    {"Ctrl+Shift+E", "Track changes"},
    {"Ctrl+Shift+G", "Word count"},
    {"F9", "Update the contents list"},
    {"F11 / Shift+F11", "Next, previous form field"},
    {"Ctrl+Alt+M", "Comment on a paragraph"},
    {"Ctrl+Alt+F / D", "Footnote, endnote"},
    {"Ctrl+Alt+B / X", "New check box, tick it"},
    {"F6", "Jump to a heading"},
    {"Alt+Shift+Up / Down", "Move paragraph"},
    {"Ctrl+4 / 5 / 6", "Lines: 1, 1.5, 2"},
    {"Ctrl+M / Shift+M", "Indent, outdent"},
    {"Ctrl+T", "Hanging indent"},
    {"Ctrl++ / -", "Zoom in, out"},
    {"Ctrl+F1", "Collapse the ribbon"},
    {"Ctrl+Q", "Exit"},
    {"Insert > Picture", "PNG or JPEG from /WiiWord"},
    {"Tab at line start", "Indent the first line"},
    {"Tab / Shift+Tab, in a list", "Level in, out"},
    {"Tab, in a table", "Next cell, or a new row"},
    {"Alt+F H N P R W", "Ribbon tabs"},
    {"F1", "This list"},
};
#define NHELP ((int)(sizeof help_rows / sizeof help_rows[0]))

static u32 lower(u32 c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? c + 32 : c; /* accented too */
}

/* a curled quote is found by the straight one that is typed to look for it */
static u32 plain(u32 c)
{
    return c == 0x2018 || c == 0x2019 ? '\'' : c == 0x201C || c == 0x201D ? '"' : c;
}

static int find_case, find_whole; /* Find minds capitals, and only takes whole words */

static int word_char(u32 c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c < 0x2000);
}

/* the first match at or after `from` in that paragraph, -1 for none */
static int find_in(const Para *p, int from, const u32 *s, int n)
{
    for (int i = from; i + n <= p->len; i++) {
        int k = 0;
        while (k < n &&
               (find_case ? plain(p->t[i + k]) == plain(s[k]) : lower(plain(p->t[i + k])) == lower(plain(s[k]))))
            k++;
        if (k < n) continue;
        for (k = 0; k < n && !(fmt_of(p->f[i + k]).rev >> 8); k++)
            ;
        if (k < n) continue; /* struck out: no longer part of the text */
        if (find_whole && ((i > 0 && word_char(p->t[i - 1])) || (i + n < p->len && word_char(p->t[i + n])))) continue;
        return i;
    }
    return -1;
}

static int find_cps(const char *s, u32 *out, int max)
{
    int n = 0;
    u32 c;
    while (n < max && (c = gfx_utf8_next(&s)))
        out[n++] = c;
    return n;
}

static void find_next(void)
{
    u32 s[64];
    int n = find_cps(find_s, s, 64);
    if (!n) return;
    Pos a, b;
    ed_sel_range(&a, &b);
    /* from the end of the selection, round to the start again */
    for (int k = 0; k <= D.n; k++) {
        int pi = (b.p + k) % D.n;
        int i = find_in(&D.p[pi], k ? 0 : b.i, s, n);
        if (i >= 0) {
            anchor = (Pos){pi, i};
            caret = (Pos){pi, i + n};
            want_scroll = 1;
            return;
        }
    }
    set_toast("No matches found.");
}

static char repl_s[64];
static int repl_one, repl_ready; /* asked for one at a time, and a replacement is at hand */

/* replace the match that is selected, if one is, and go on to the next */
static void replace_one(void)
{
    u32 s[64];
    int n = find_cps(find_s, s, 64);
    if (!n) return;
    Pos a, b;
    ed_sel_range(&a, &b);
    if (a.p == b.p && b.i - a.i == n && find_in(&D.p[a.p], a.i, s, n) == a.i) {
        ck(0);
        Fmt f = fmt_of(D.p[a.p].f[a.i]);
        ed_delete_sel();
        curfmt = f;
        if (repl_s[0]) ed_insert_utf8(repl_s);
        anchor = caret;
        doc_layout();
    }
    find_next();
}

static void replace_all(const char *with)
{
    static char msg[48];
    u32 s[64], r[64];
    int n = find_cps(find_s, s, 64), rn = find_cps(with, r, 64), count = 0;
    if (!n) return;
    for (int pi = 0; pi < D.n; pi++) {
        for (int at = 0, i; (i = find_in(&D.p[pi], at, s, n)) >= 0; at = caret.i) {
            if (!count) ck(0);
            Fmt f = fmt_of(D.p[pi].f[i]);
            anchor = (Pos){pi, i};
            caret = (Pos){pi, i + n};
            ed_delete_sel();
            curfmt = f;
            if (rn) ed_insert_utf8(with);
            count++;
        }
    }
    doc_layout();
    want_scroll = 1;
    snprintf(msg, sizeof msg, "Replaced %d match%s.", count, count == 1 ? "" : "es");
    set_toast(msg);
}

/* ------------------------------------------------------------- templates */
static const struct {
    const char *name;
    u32 accent;
} templates[6] = {{"Blank document", RGB(150, 150, 150)}, {"Letter", RGB(43, 87, 154)},
                  {"Resume", RGB(33, 115, 70)},           {"Report", RGB(210, 71, 38)},
                  {"To-do list", RGB(112, 48, 160)},      {"Meeting notes", RGB(31, 122, 140)}};

/* one paragraph of a template, then a new line */
static void tpl_line(int style, int align, int list, const char *text)
{
    curfmt = fmt_default();
    ed_insert_utf8(text);
    if (style != ST_NORMAL) ed_style(style);
    ed_align(align);
    if (D.p[caret.p].list != list) ed_list(list ? list : D.p[caret.p].list);
    ed_newline();
}

static void build_template(int t)
{
    const int N = ST_NORMAL, L = AL_LEFT;
    if (t == 1) {
        char date[48];
        time_t now = time(NULL);
        strftime(date, sizeof date, "%B %d, %Y", localtime(&now));
        tpl_line(N, L, 0, "Your Name");
        tpl_line(N, L, 0, "Street Address");
        tpl_line(N, L, 0, "City, State ZIP");
        tpl_line(N, L, 0, date);
        tpl_line(N, L, 0, "");
        tpl_line(N, L, 0, "Recipient Name");
        tpl_line(N, L, 0, "Street Address");
        tpl_line(N, L, 0, "City, State ZIP");
        tpl_line(N, L, 0, "");
        tpl_line(N, L, 0, "Dear Recipient,");
        tpl_line(N, L, 0, "I am writing to you about...");
        tpl_line(N, L, 0, "");
        tpl_line(N, L, 0, "Sincerely,");
        tpl_line(N, L, 0, "Your Name");
        anchor = (Pos){0, 0};
        caret = (Pos){D.n - 1, D.p[D.n - 1].len};
        ed_spacing(0);
    } else if (t == 2) {
        tpl_line(ST_TITLE, AL_CENTER, 0, "Your Name");
        tpl_line(N, AL_CENTER, 0, "email@example.com  |  555-0100  |  City, State");
        tpl_line(ST_H1, L, 0, "Experience");
        tpl_line(ST_H2, L, 0, "Job Title, Company (2024 - Present)");
        tpl_line(N, L, 1, "What you did and the difference it made.");
        tpl_line(N, L, 1, "Another achievement worth mentioning.");
        tpl_line(ST_H1, L, 0, "Education");
        tpl_line(N, L, 0, "School Name, Degree (2024)");
        tpl_line(ST_H1, L, 0, "Skills");
        tpl_line(N, L, 1, "Skill one");
        tpl_line(N, L, 1, "Skill two");
    } else if (t == 3) {
        tpl_line(ST_TITLE, L, 0, "Report Title");
        tpl_line(N, L, 0, "Author Name");
        tpl_line(ST_H1, L, 0, "Summary");
        tpl_line(N, L, 0, "A short overview of the report and its conclusions.");
        tpl_line(ST_H1, L, 0, "Findings");
        tpl_line(N, L, 2, "First finding");
        tpl_line(N, L, 2, "Second finding");
        tpl_line(ST_H1, L, 0, "Next Steps");
        tpl_line(N, L, 0, "What should happen now.");
    } else if (t == 4) {
        tpl_line(ST_TITLE, L, 0, "To-Do List");
        tpl_line(N, L, 2, "First task");
        tpl_line(N, L, 2, "Second task");
        tpl_line(N, L, 2, "Third task");
    } else if (t == 5) {
        char date[48];
        time_t now = time(NULL);
        strftime(date, sizeof date, "%B %d, %Y", localtime(&now));
        tpl_line(ST_TITLE, L, 0, "Meeting Notes");
        tpl_line(N, L, 0, date);
        tpl_line(ST_H1, L, 0, "Present");
        tpl_line(N, L, 0, "Names of those who attended");
        tpl_line(ST_H1, L, 0, "Agenda");
        tpl_line(N, L, 2, "First item");
        tpl_line(N, L, 2, "Second item");
        tpl_line(ST_H1, L, 0, "Decisions");
        tpl_line(N, L, 1, "What was agreed");
        tpl_line(ST_H1, L, 0, "Actions");
        tpl_line(N, L, 1, "Who does what, and by when");
    }
    curfmt = fmt_default();
    caret = anchor = (Pos){0, 0};
    doc_layout();
}

/* "under a minute", "about 4 min" */
static void say_minutes(char *out, size_t n, int words, int per_minute)
{
    if (words < per_minute)
        snprintf(out, n, "under a minute");
    else
        snprintf(out, n, "about %d min", (words + per_minute / 2) / per_minute);
}

/* Flesch's two scores, as Word's readability statistics give them; syllables are counted by vowel groups, which is
   near enough for English */
static void readability(char *out, size_t cap)
{
    int words = 0, sentences = 0, syllables = 0;
    for (int i = 0; i < D.n; i++) {
        const Para *p = &D.p[i];
        int len = 0, groups = 0, vowel = 0, open = 0; /* open: words since the last sentence ended */
        char last = 0, before = 0;
        for (int k = 0; k <= p->len; k++) {
            int c = k < p->len ? (int)p->t[k] : ' ';
            if (c >= 'A' && c <= 'Z') c += 32;
            if (c >= 'a' && c <= 'z') {
                int v = strchr("aeiouy", c) != NULL;
                groups += v && !vowel;
                vowel = v;
                before = last;
                last = (char)c;
                len++;
                continue;
            }
            if (c == '\'' || c == 0x2019) continue; /* don't is one word */
            if (len) {
                if (last == 'e' && before != 'l' && groups > 1 && !strchr("aeiouy", before)) groups--; /* a silent e */
                words++;
                syllables += groups ? groups : 1;
                open = 1;
                len = groups = vowel = 0;
                last = before = 0;
            }
            if ((c == '.' || c == '!' || c == '?') && open) {
                sentences++;
                open = 0;
            }
        }
        sentences += open; /* a heading or a list line ends without a full stop */
    }
    out[0] = 0;
    if (!words || !sentences) return;
    float per = (float)words / sentences, syl = (float)syllables / words;
    float ease = 206.835f - 1.015f * per - 84.6f * syl, grade = 0.39f * per + 11.8f * syl - 15.59f;
    ease = ease < 0 ? 0 : ease > 100 ? 100 : ease;
    snprintf(out, cap, "Sentences: %d.   Reading ease: %.0f of 100.   Grade level: %.1f.", sentences, ease,
             grade < 0 ? 0 : grade);
}

static void show_word_count(void)
{
    char t[96], read[24], say[24];
    int chars = 0, paras = 0;
    for (int i = 0; i < D.n; i++) {
        chars += D.p[i].len;
        if (D.p[i].len) paras++;
    }
    snprintf(t, sizeof t, "Pages: %d   Words: %d   Characters: %d   Paragraphs: %d", doc_pages, doc_word_count(), chars,
             paras);
    say_minutes(read, sizeof read, doc_word_count(), 200); /* silent reading, then reading out */
    say_minutes(say, sizeof say, doc_word_count(), 130);
    modal_open("Word Count", t, NULL, "Close", NULL, -1);
    snprintf(modal.more, sizeof modal.more, "To read: %s.   To say aloud: %s.", read, say);
    readability(modal.score, sizeof modal.score);
}

static char text_list[100][64]; /* the .txt files offered for inserting */
static int link_at;             /* the link being edited */

/* what was typed for a link: a new address for the one the caret is in, or a link on the selection; with nothing
   selected the address itself goes in as the link */
static void link_entered(const char *url)
{
    if (!strcmp(url, "https://")) url = "";
    if (link_at) {
        ck(0);
        ed_link_change(link_at, url);
        return;
    }
    if (!url[0]) return;
    int id = link_add(url);
    if (!id) {
        set_toast("This document has all the links it can hold.");
        return;
    }
    ck(0);
    if (!ed_has_sel()) {
        ed_insert_utf8(url);
        Pos end = caret;
        anchor = end;
        anchor.i -= (int)strlen(url) <= end.i ? (int)strlen(url) : end.i;
        ed_set_link(id);
        anchor = caret = end;
    } else
        ed_set_link(id);
    doc_modified = 1;
}

static void do_cmd(int cmd, int arg)
{
    switch (cmd) {
    case CMD_BOLD:
        ck(0);
        ed_toggle(F_B);
        break;
    case CMD_ITALIC:
        ck(0);
        ed_toggle(F_I);
        break;
    case CMD_UL:
        ck(0);
        ed_toggle(F_U);
        break;
    case CMD_STRIKE:
        ck(0);
        ed_toggle(F_S);
        break;
    case CMD_SIZEUP:
        ck(0);
        ed_size_delta(1);
        break;
    case CMD_SIZEDN:
        ck(0);
        ed_size_delta(-1);
        break;
    case CMD_SIZE:
        ck(0);
        ed_size_set(arg);
        break;
    case CMD_FONT:
        ck(0);
        ed_font(arg);
        break;
    case CMD_COLOR:
        ck(0);
        ed_color(arg);
        break;
    case CMD_ALIGN:
        ck(0);
        ed_align(arg);
        break;
    case CMD_BULLET:
        ck(0);
        ed_list(1);
        break;
    case CMD_NUMBER:
        ck(0);
        ed_list(2);
        break;
    case CMD_STYLE:
        ck(0);
        ed_style(arg);
        break;
    case CMD_CUT:
        ck(0);
        ed_cut();
        break;
    case CMD_COPY:
        ed_copy();
        set_toast("Copied.");
        break;
    case CMD_PASTE:
        ck(0);
        ed_paste();
        break;
    case CMD_UNDO:
        undo();
        want_scroll = 1;
        break;
    case CMD_REDO:
        redo();
        want_scroll = 1;
        break;
    case CMD_FLAG:
        ck(0);
        ed_toggle(arg);
        break;
    case CMD_HIGHLIGHT:
        ck(0);
        ed_highlight(arg);
        break;
    case CMD_CASE:
        ck(0);
        ed_change_case();
        break;
    case CMD_CLEARFMT:
        ck(0);
        ed_clear_format();
        ed_style(ST_NORMAL);
        break;
    case CMD_PAINTER:
        painting = !painting;
        paint = curfmt;
        if (painting) set_toast("Format copied: select text to paint it.");
        break;
    case CMD_GOTO:
        osk_open(6, "Go to page", "", 0);
        break;
    case CMD_HELP:
        help_open = 1;
        help_page = 0;
        break;
    case CMD_DELWORD:
        ck(0);
        if (!ed_has_sel()) ed_move(arg ? MV_WORDR : MV_WORDL, 1);
        ed_delete_sel();
        want_scroll = 1;
        break;
    case CMD_FIND:
        osk_open(3, "Find", find_s, 0);
        break;
    case CMD_FINDCASE:
        find_case = !find_case;
        set_toast(find_case ? "Find now minds capitals." : "Find ignores capitals.");
        break;
    case CMD_FINDWHOLE:
        find_whole = !find_whole;
        set_toast(find_whole ? "Find now takes whole words only." : "Find takes parts of words too.");
        break;
    case CMD_FINDNEXT:
        if (find_s[0])
            find_next();
        else
            osk_open(3, "Find", "", 0);
        break;
    case CMD_REPLMENU:
        popup_close();
        popup_add("Replace all...", CMD_REPLACE, 0, 0xFFFFFFFF, 0);
        popup_add("One at a time...", CMD_REPLONE, 1, 0xFFFFFFFF, 0);
        if (repl_ready) popup_add("Replace this one (F4)", CMD_REPLONE, 0, 0xFFFFFFFF, 0);
        break;
    case CMD_REPLONE:
        if (arg || !repl_ready || !find_s[0]) {
            repl_one = 1;
            osk_open(4, "Find", find_s, 0);
        } else
            replace_one();
        break;
    case CMD_REPLACE:
        repl_one = 0;
        osk_open(4, "Find", find_s, 0);
        break;
    case CMD_PAGEBG: {
        static const char *const names[7] = {"No colour", "Cream", "Light Blue", "Light Green",
                                             "Pink",      "Grey",  "Yellow"};
        static const u32 rgb[7] = {0xFFFFFF, 0xFFF2CC, 0xDEEBF7, 0xE2EFDA, 0xFCE4EC, 0xE7E6E6, 0xFFFF99};
        popup_close();
        for (int i = 0; i < 7; i++)
            popup_add(names[i], CMD_SETBG, i ? (int)rgb[i] : 0, rgb[i], 0);
        static const char *const marks[NWATERMARKS] = {"No watermark", "Watermark: Draft", "Watermark: Confidential",
                                                       "Watermark: Sample"};
        for (int i = 0; i < NWATERMARKS; i++)
            popup_add(marks[i], CMD_WATERMARK, i, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_WATERMARK:
        ck(0);
        PG.mark = arg;
        doc_modified = 1;
        break;
    case CMD_PAGEBORDER:
        PG.border = !PG.border;
        doc_modified = 1;
        break;
    case CMD_LINENUMS:
        PG.linenums = !PG.linenums;
        doc_modified = 1;
        break;
    case CMD_SETBG:
        PG.bg = arg ? (u32)arg | 0x1000000 : 0;
        doc_modified = 1;
        break;
    case CMD_NAV:
        show_nav = !show_nav;
        break;
    case CMD_RULER:
        show_ruler = !show_ruler;
        break;
    case CMD_MARKS:
        show_marks = !show_marks;
        break;
    case CMD_SHADEMENU: {
        static const char *const names[6] = {"No shading", "Grey", "Light Blue", "Light Green", "Cream", "Pink"};
        static const u32 rgb[6] = {0xFFFFFF, 0xD9D9D9, 0xDEEBF7, 0xE2EFDA, 0xFFF2CC, 0xFCE4EC};
        popup_close();
        for (int i = 0; i < 6; i++)
            popup_add(names[i], CMD_SHADE, i ? (int)rgb[i] : 0, rgb[i], 0);
        popup_add(D.p[caret.p].hr == 2 ? "Box border: on" : "Box border", CMD_PBOX, 0, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_SHADE:
        ck(0);
        ed_shade((u32)arg);
        break;
    case CMD_PBOX:
        ck(0);
        ed_toggle_box();
        break;
    case CMD_HLINE:
        ck(0);
        ed_toggle_line();
        break;
    case CMD_SORT:
        ck(0);
        if (!ed_sort_paras(arg)) set_toast("Tables, pictures and page breaks cannot be sorted.");
        want_scroll = 1;
        break;
    case CMD_COMMENT: {
        u8 n = D.p[caret.p].note;
        osk_open(8, "Comment on this paragraph (empty removes it)", n ? doc_notes[n - 1] : "", 0);
        break;
    }
    case CMD_NOCOMMENTS: {
        int any = 0;
        for (int i = 0; i < D.n && !any; i++)
            any = D.p[i].note;
        if (!any) {
            set_toast("There are no comments.");
            break;
        }
        ck(0);
        for (int i = 0; i < D.n; i++)
            D.p[i].note = 0;
        doc_modified = 1;
        set_toast("All comments deleted.");
        break;
    }
    case CMD_TRACK:
        doc_tracking = !doc_tracking;
        doc_modified = 1;
        set_toast(doc_tracking ? "Typing and deleting are now marked as changes." : "Changes are no longer marked.");
        break;
    case CMD_NEXTCHANGE:
        if (!ed_change_next()) set_toast("There are no tracked changes.");
        break;
    case CMD_ACCEPT:
    case CMD_REJECT:
    case CMD_ACCEPTALL:
    case CMD_REJECTALL: {
        ck(0);
        int all = cmd == CMD_ACCEPTALL || cmd == CMD_REJECTALL;
        if (!ed_changes_resolve(cmd == CMD_ACCEPT || cmd == CMD_ACCEPTALL, all))
            set_toast(all ? "There are no tracked changes." : "Put the cursor in a change, or select some.");
        break;
    }
    case CMD_NEXTCOMMENT:
        for (int k = 1; k <= D.n; k++) {
            int i = (caret.p + k) % D.n;
            if (!D.p[i].note) continue;
            caret.p = i, caret.i = 0;
            anchor = caret;
            want_scroll = 1;
            return;
        }
        set_toast("There are no comments.");
        break;
    case CMD_SPELL: {
        static char msg[96];
        char w[64];
        if (!spell_load()) {
            set_toast("words.txt is missing from the app's folder.");
            break;
        }
        popup_close();
        if (!ed_spell_next(w, sizeof w)) {
            set_toast("No spelling mistakes found.");
            break;
        }
        want_scroll = 1;
        int n = spell_suggest(w, spell_list, 6);
        snprintf(spell_word, sizeof spell_word, "%s", w);
        snprintf(msg, sizeof msg, "Not in the word list: %s%s", w, n ? "" : " (no suggestions)");
        set_toast(msg);
        for (int i = 0; i < n; i++)
            popup_add(spell_list[i], CMD_SPELLPICK, i, 0xFFFFFFFF, 0);
        popup_add("Ignore All", CMD_SPELLSKIP, 0, 0xFFFFFFFF, 0);
        popup_add("Add to Dictionary", CMD_SPELLSKIP, 1, 0xFFFFFFFF, 0);
        px_ = gfx_w() - 220; /* clear of the start of the line, where the word likely is */
        py_ = TITLE_H + TAB_H + RIB_H + 10;
        break;
    }
    case CMD_SPELLPICK:
        if (arg >= 0 && arg < 8) {
            ck(0);
            ed_spell_replace(spell_list[arg]);
            do_cmd(CMD_SPELL, 0); /* and on to the next */
        }
        break;
    case CMD_SPELLSKIP:
        if (arg != 1)
            spell_ignore(spell_word);
        else if (!spell_add(spell_word))
            set_toast("Could not save it; it is accepted until you quit.");
        caret = anchor = (Pos){caret.p, caret.i};
        do_cmd(CMD_SPELL, 0);
        break;
    case CMD_COUNT:
        show_word_count();
        break;
    case CMD_LINESP:
        ck(0);
        ed_line_spacing(arg);
        break;
    case CMD_HANG:
        ck(0);
        ed_hanging();
        break;
    case CMD_INDENT:
        ck(0);
        ed_indent(arg);
        break;
    case CMD_HEADINGS: {
        px_ = 200; /* where the key opens it; the button moves it */
        py_ = TITLE_H + TAB_H + 2;
        popup_close();
        int n = 0;
        for (int i = 0; i < D.n && n < 16; i++) {
            const Para *p = &D.p[i];
            if (p->style == ST_NORMAL || !p->len || p->tbl) continue;
            char name[48];
            int len = 0;
            for (int k = 0; k < (p->style >= ST_H2 ? 3 * (p->style - ST_H1) : 0); k++)
                name[len++] = ' ';
            for (int k = 0; k < p->len && len < 40; k++)
                name[len++] = p->t[k] >= 32 && p->t[k] < 127 ? (char)p->t[k] : '?';
            name[len] = 0;
            popup_add(name, CMD_JUMP, i, 0xFFFFFFFF, 0);
            n++;
        }
        if (!n) set_toast("Give a line a Title or Heading style to list it here.");
        break;
    }
    case CMD_ULMENU: {
        static const struct {
            const char *name;
            int kind;
        } styles[9] = {{"Single", 0}, {"Double", -2},  {"Words only", 1}, {"Thick", 2}, {"Dotted", 3},
                       {"Dashed", 5}, {"Dot dash", 9}, {"Wavy", 13},      {"None", -1}};
        popup_close();
        for (int i = 0; i < 9; i++)
            popup_add(styles[i].name, CMD_ULSTYLE, styles[i].kind, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_ULSTYLE:
        ck(0);
        ed_underline(arg);
        break;
    case CMD_XREFMENU: {
        popup_close();
        int n = 0;
        for (int i = 0; i < D.n && n < 100; i++) {
            const Para *p = &D.p[i];
            if (p->style == ST_NORMAL || !p->len || p->tbl) continue;
            char name[48];
            int len = 0;
            for (int k = 0; k < p->len && len < 40; k++)
                name[len++] = p->t[k] >= 32 && p->t[k] < 127 ? (char)p->t[k] : '?';
            name[len] = 0;
            popup_add(name, CMD_XREF, i, 0xFFFFFFFF, 0);
            n++;
        }
        if (!n) set_toast("Give a line a Title or Heading style to refer to it.");
        break;
    }
    case CMD_XREF:
        ck(0);
        ed_cross_ref(arg);
        want_scroll = 1;
        break;
    case CMD_CONTENTS:
        ck(0);
        if (ed_update_toc())
            set_toast("Contents updated.");
        else if (!ed_insert_contents())
            set_toast("Give some lines a Heading style first.");
        want_scroll = 1;
        break;
    case CMD_JUMP:
        if (arg < D.n) {
            caret.p = arg;
            caret.i = 0;
            anchor = caret;
            want_scroll = 1;
        }
        break;
    case CMD_SPACING:
        ck(0);
        ed_spacing(arg);
        break;
    case CMD_SYMBOL:
        ck(0);
        ed_insert_cp(arg);
        want_scroll = 1;
        break;
    case CMD_SYMBOLMENU:
        pn = 0;
        popup_add("Check box", CMD_CHECKBOX, 0, 0xFFFFFFFF, 0);
        for (int i = 0; i < NSYMBOLS; i++)
            popup_add(symbol_name[i], CMD_SYMBOL, symbol_cp[i], 0xFFFFFFFF, 0);
        break;
    case CMD_CHOOSE: {
        static char words[32][64];
        if (arg >= 0 && arg < ed_choices(words, 32)) {
            ck(0);
            ed_choose(words[arg]);
        }
        break;
    }
    case CMD_CHECKBOX:
        ck(0);
        ed_box_new();
        want_scroll = 1;
        break;
    case CMD_SELALL:
        ed_select_all();
        break;
    case CMD_SAVE:
        if (path[0])
            save_to(path);
        else
            osk_open(2, "File name", "Document1.docx", OSK_FLAG_REQUIRE_TEXT);
        break;
    case CMD_PDF: { /* beside the document, under its name */
        static char out[320];
        snprintf(out, sizeof out, "%s", path[0] ? path : DOC_DIR "/Document.docx");
        char *dot = strrchr(out, '.');
        if (dot && !strchr(dot, '/')) *dot = 0;
        strncat(out, ".pdf", sizeof out - strlen(out) - 1);
        mkdir(DOC_DIR, 0777);
        static char msg[96];
        const char *name = strrchr(out, '/');
        snprintf(msg, sizeof msg, "%s %.60s", pdf_save(out) ? "Saved" : "Could not save", name ? name + 1 : out);
        set_toast(msg);
        break;
    }
    case CMD_SAVEAS:
        osk_open(2, "File name", path[0] ? base_of(path) : "Document1.docx", OSK_FLAG_REQUIRE_TEXT);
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
    case CMD_BLANKPAGE: /* an empty page here: the text after the cursor starts the page beyond it */
        if (D.p[caret.p].tbl) {
            set_toast("Put the cursor outside the table first.");
            break;
        }
        ck(0);
        ed_pagebreak();
        ed_pagebreak();
        caret = anchor = (Pos){caret.p - 1, 0}; /* on the empty page, ready to type */
        want_scroll = 1;
        break;
    case CMD_PAGEBREAK:
        ck(0);
        ed_pagebreak();
        break;
    case CMD_COMPARE:
    case CMD_TXTMENU: {
        int versions = cmd == CMD_COMPARE; /* only documents, and picking one compares with it */
        DIR *d = opendir(DOC_DIR);
        int n = 0;
        struct dirent *e;
        while (d && n < 100 && (e = readdir(d))) {
            const char *dot = strrchr(e->d_name, '.');
            if (e->d_name[0] != '.' && dot &&
                (!strcasecmp(dot, ".docx") || (!versions && (!strcasecmp(dot, ".txt") || !strcasecmp(dot, ".csv")))))
                snprintf(text_list[n++], 64, "%s", e->d_name);
        }
        if (d) closedir(d);
        qsort(text_list, n, 64,
              (int (*)(const void *, const void *))strcasecmp); /* by name, not as the card has them */
        popup_close();
        for (int i = 0; i < n; i++) {
            static char label[100][80];
            snprintf(label[i], sizeof label[i], "%s%s", !strcasecmp(ext_of(text_list[i]), ".csv") ? "Mail merge: " : "",
                     text_list[i]);
            popup_add(label[i], versions ? CMD_COMPAREWITH : CMD_TXTFILE, i, 0xFFFFFFFF, 0);
        }
        if (!n)
            set_toast(versions ? "Put the other version in the /WiiWord folder."
                               : "Put .txt, .docx or .csv files in the /WiiWord folder.");
        break;
    }
    case CMD_COMPAREWITH: { /* the file picked is the later version of what is open */
        char p[300];
        static char said[80];
        if (arg < 0 || arg >= 100) break;
        snprintf(p, sizeof p, DOC_DIR "/%s", text_list[arg]);
        ck(0);
        int tracking = doc_tracking;
        doc_tracking = 0;
        caret.p = D.n - 1, caret.i = D.p[D.n - 1].len, anchor = caret;
        if (D.p[caret.p].tbl) doc_ins_para(D.n), caret.p = D.n - 1, caret.i = 0, anchor = caret;
        ed_newline();
        int first = caret.p;
        int found = docx_insert(p) ? ed_compare(first) : -1;
        if (found < 0) {
            undo();
            set_toast("That could not be compared: unreadable, or too long.");
        } else {
            snprintf(said, sizeof said, found ? "%d places differ. Review shows them as changes." : "No differences.",
                     found);
            set_toast(said);
        }
        doc_tracking = tracking;
        doc_layout();
        want_scroll = 1;
        break;
    }
    case CMD_TXTFILE: { /* the file's words, typed in at the caret */
        char p[300];
        if (arg < 0 || arg >= 100) break;
        snprintf(p, sizeof p, DOC_DIR "/%s", text_list[arg]);
        if (!strcasecmp(ext_of(p), ".docx")) {
            ck(0);
            if (!docx_insert(p))
                set_toast(D.p[caret.p].tbl ? "Move out of the table first." : "That document could not be read.");
            want_scroll = 1;
            break;
        }
        FILE *f = fopen(p, "rb");
        if (!f) break;
        enum { MOST = 64 * 1024 };
        char *all = malloc(MOST + 2);
        size_t n = all ? fread(all, 1, MOST + 1, f) : 0;
        fclose(f);
        if (!n || n > MOST)
            set_toast(n ? "That file is too long to insert (64 KB at most)." : "Nothing to insert.");
        else if (!strcasecmp(ext_of(p), ".csv")) {
            static char said[64];
            all[n] = 0;
            ck(0);
            int made = ed_mail_merge(all);
            snprintf(said, sizeof said, "Merged %d. Undo brings the template back.", made);
            set_toast(made > 0                  ? said
                      : made == MERGE_NO_FIELDS ? "Put {Heading} in the text, matching a column of the file."
                      : made == MERGE_FEET      ? "Take the footnotes out before merging."
                      : made == MERGE_TOO_BIG   ? "That is too many copies for one document."
                                                : "That file needs a heading row and at least one more.");
            want_scroll = 1;
        } else {
            if (all[n - 1] == '\n') n--; /* the file's last line end */
            all[n] = 0;
            ck(0);
            ed_insert_utf8(!strncmp(all, "\xEF\xBB\xBF", 3) ? all + 3 : all);
            want_scroll = 1;
        }
        free(all);
        break;
    }
    case CMD_COVER: {
        char b[48];
        time_t t = time(NULL);
        strftime(b, sizeof b, "%B %d, %Y", localtime(&t));
        ck(0);
        if (!ed_insert_cover(b)) set_toast("There is no room for a cover page.");
        want_scroll = 1;
        break;
    }
    case CMD_DATE: {
        char b[48];
        time_t t = time(NULL);
        strftime(b, sizeof b, arg ? "%I:%M %p" : "%B %d, %Y", localtime(&t));
        const char *from = arg && b[0] == '0' ? b + 1 : b; /* 9:05, not 09:05 */
        ck(0);
        ed_insert_utf8(from);
        break;
    }
    case CMD_TITLEPAGE:
        ck(0);
        PG.titlepg = !PG.titlepg;
        doc_modified = 1;
        set_toast(PG.titlepg ? "No header, footer or number on the first page." : "The first page is like the rest.");
        break;
    case CMD_PAGENUM:
        ck(0);
        ed_set_pagenum(arg); /* none, "3", "Page 3 of 7" */
        set_toast(PG.pagenum == 1 ? "Page numbers on." : PG.pagenum == 2 ? "Page X of Y." : "Page numbers off.");
        break;
    case CMD_PAGEMENU: {
        static const char *const style[5] = {"1, 2, 3", "i, ii, iii", "I, II, III", "a, b, c", "A, B, C"};
        popup_close();
        popup_add("Page numbers off", CMD_PAGENUM, 0, 0xFFFFFFFF, 0);
        popup_add("Number only", CMD_PAGENUM, 1, 0xFFFFFFFF, 0);
        popup_add("Page X of Y", CMD_PAGENUM, 2, 0xFFFFFFFF, 0);
        for (int i = 0; i < 5; i++)
            popup_add(style[i], CMD_PAGEFMT, i, 0xFFFFFFFF, 0);
        popup_add("Start at...", CMD_PAGESTART, 0, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_PAGEFMT:
        ck(0);
        PG.numfmt = arg;
        if (!PG.pagenum) ed_set_pagenum(1); /* a style is chosen to be seen */
        doc_modified = 1;
        break;
    case CMD_PAGESTART: {
        char now[16];
        snprintf(now, sizeof now, "%d", PG.numfrom ? PG.numfrom - 1 : 1);
        osk_open(14, "First page number", now, 0);
        break;
    }
    case CMD_MARGIN:
        ck(0);
        if (arg == 0)
            ed_set_margins(72, 72, 72, 72);
        else if (arg == 1)
            ed_set_margins(36, 36, 36, 36);
        else if (arg == 2)
            ed_set_margins(72, 72, 144, 144);
        else
            ed_set_margins(72, 72, 54, 54);
        break;
    case CMD_PAGESIZE:
        ck(0);
        {
            int land = PG.w > PG.h;
            float w, h;
            if (arg >= 4) { /* an envelope lies on its side, with narrow margins */
                ed_set_margins(36, 36, 36, 36);
                ed_set_page(arg == 4 ? 624 : 649, arg == 4 ? 312 : 459);
                break;
            }
            if (arg == 0) {
                w = 612;
                h = 792;
            } else if (arg == 1) {
                w = 595;
                h = 842;
            } else if (arg == 2) {
                w = 612;
                h = 1008;
            } else {
                w = 420;
                h = 595;
            }
            if (land)
                ed_set_page(h, w);
            else
                ed_set_page(w, h);
            break;
        }
    case CMD_ORIENT:
        ck(0);
        if ((arg == 1) != (PG.w > PG.h)) ed_set_page(PG.h, PG.w);
        break;
    case CMD_COLUMNS:
        ck(0);
        PG.two = !PG.two;
        for (int k = 0; k < D.n; k++)
            D.p[k].dirty = 1;
        doc_modified = 1;
        break;
    case CMD_ZOOM:
        set_zoom(arg / 100.0f * 1.3333f);
        break;
    case CMD_FIT:
        set_zoom(arg ? (view_h() - 20) / PG.h : (view_w() - nav_w() - 24) / PG.w);
        if (arg) { /* the page at the top of the window, all of it showing */
            int page = (int)(scroll_y / ((PG.h + PAGE_GAP) * zoom) + 0.5f);
            scroll_y = page * (PG.h + PAGE_GAP) * zoom;
        }
        break;
    case CMD_PICMENU: {
        DIR *d = opendir(DOC_DIR);
        int n = 0;
        struct dirent *e;
        while (d && n < 100 && (e = readdir(d))) {
            const char *dot = strrchr(e->d_name, '.');
            if (e->d_name[0] != '.' && dot && (!strcasecmp(dot, ".png") || !strcasecmp(dot, ".jpg")))
                snprintf(pics_list[n++], 64, "%s", e->d_name);
        }
        if (d) closedir(d);
        qsort(pics_list, n, 64,
              (int (*)(const void *, const void *))strcasecmp); /* by name, not as the card has them */
        popup_close();
        if (D.p[caret.p].pic) {
            popup_add("Bigger", CMD_PICSIZE, 1, 0xFFFFFFFF, 0);
            popup_add("Smaller", CMD_PICSIZE, -1, 0xFFFFFFFF, 0);
            popup_add("Crop...", CMD_CROPMENU, 0, 0xFFFFFFFF, 0);
            popup_add("Alt text...", CMD_ALTTEXT, 0, 0xFFFFFFFF, 0);
        }
        for (int i = 0; i < n; i++)
            popup_add(pics_list[i], CMD_PICTURE, i, 0xFFFFFFFF, 0);
        if (!n && !D.p[caret.p].pic) set_toast("Put .png or .jpg pictures in the /WiiWord folder.");
        break;
    }
    case CMD_TABLEMENU: {
        static const char *sizes[4] = {"2 x 2", "3 columns, 3 rows", "4 columns, 4 rows", "5 columns, 8 rows"};
        static const int code[4] = {202, 303, 404, 805};
        popup_close();
        if (D.p[caret.p].tbl) {
            popup_add("Insert row above", CMD_ROWABOVE, 0, 0xFFFFFFFF, 0);
            popup_add("Insert row below", CMD_ROWADD, 0, 0xFFFFFFFF, 0);
            popup_add("Delete row", CMD_ROWDEL, 0, 0xFFFFFFFF, 0);
            popup_add("Insert column left", CMD_COLLEFT, 0, 0xFFFFFFFF, 0);
            popup_add("Insert column right", CMD_COLADD, 0, 0xFFFFFFFF, 0);
            popup_add("Delete column", CMD_COLDEL, 0, 0xFFFFFFFF, 0);
            popup_add("Widen column", CMD_COLWIDTH, 1, 0xFFFFFFFF, 0);
            popup_add("Narrow column", CMD_COLWIDTH, 0, 0xFFFFFFFF, 0);
            popup_add("Even columns", CMD_COLWIDTH, -1, 0xFFFFFFFF, 0);
            popup_add("Delete table", CMD_TABLEDEL, 0, 0xFFFFFFFF, 0);
            popup_add("Table to text", CMD_TOTEXT, 0, 0xFFFFFFFF, 0);
            popup_add("Sort rows", CMD_ROWSORT, 0, 0xFFFFFFFF, 0);
            popup_add("Sort below heading", CMD_ROWSORT, 1, 0xFFFFFFFF, 0);
            popup_add("Repeat heading row", CMD_HEADROW, 0, 0xFFFFFFFF, 0);
            popup_add("Sum above", CMD_CELLSUM, 0, 0xFFFFFFFF, 0);
            popup_add("Merge with the right", CMD_CELLMERGE, 0, 0xFFFFFFFF, 0);
            popup_add("Merge with below", CMD_CELLMERGE, 1, 0xFFFFFFFF, 0);
            popup_add("Split merged cell", CMD_CELLSPLIT, 0, 0xFFFFFFFF, 0);
            popup_add("Cell text at the top", CMD_CELLALIGN, 0, 0xFFFFFFFF, 0);
            popup_add("Cell text in the middle", CMD_CELLALIGN, 1, 0xFFFFFFFF, 0);
            popup_add("Cell text at the foot", CMD_CELLALIGN, 2, 0xFFFFFFFF, 0);
            popup_add("Taller row", CMD_ROWHEIGHT, 1, 0xFFFFFFFF, 0);
            popup_add("Shorter row", CMD_ROWHEIGHT, -1, 0xFFFFFFFF, 0);
        } else {
            for (int i = 0; i < 4; i++)
                popup_add(sizes[i], CMD_TABLE, code[i], 0xFFFFFFFF, 0);
            popup_add("Text to table", CMD_TOTABLE, 0, 0xFFFFFFFF, 0);
        }
        break;
    }
    case CMD_COLWIDTH:
        ck(0);
        if (!ed_column_width(arg))
            set_toast(arg < 0 ? "The columns are even already." : "That column cannot go any further.");
        want_scroll = 1;
        break;
    case CMD_TOTABLE:
        ck(0);
        if (!ed_text_to_table()) set_toast("Select lines with tabs or commas between the cells.");
        want_scroll = 1;
        break;
    case CMD_ROWSORT:
        ck(0);
        if (!ed_table_sort(arg)) set_toast("There are not two rows to sort.");
        want_scroll = 1;
        break;
    case CMD_READ:
        popup_close();
        reading = 1;
        break;
    case CMD_DROPCAP: {
        ck(0);
        int on = ed_drop_cap();
        set_toast(on > 0    ? "Drop cap added."
                  : on == 0 ? "Drop cap removed."
                            : "Put the cursor in a paragraph of text for a drop cap.");
        break;
    }
    case CMD_HEADROW:
        ck(0);
        set_toast(ed_table_heading() ? "The first row now repeats on each page." : "The first row no longer repeats.");
        break;
    case CMD_CELLALIGN:
        ck(0);
        ed_cell_align(arg);
        break;
    case CMD_ROWHEIGHT:
        ck(0);
        ed_row_height(arg);
        break;
    case CMD_CELLMERGE:
        ck(0);
        if (!ed_merge_cells(arg)) set_toast("There is no cell there that would make a rectangle.");
        break;
    case CMD_CELLSPLIT:
        ck(0);
        if (!ed_split_cell()) set_toast("This cell is not a merged one.");
        break;
    case CMD_CELLSUM:
        ck(0);
        if (!ed_table_sum()) set_toast("There are no numbers above this cell.");
        break;
    case CMD_TOTEXT:
        ck(0);
        ed_table_to_text();
        want_scroll = 1;
        break;
    case CMD_TABLE:
        ck(0);
        ed_insert_table(arg / 100, arg % 100);
        want_scroll = 1;
        break;
    case CMD_ROWABOVE:
    case CMD_COLLEFT:
        ck(0);
        if (cmd == CMD_ROWABOVE)
            ed_table_row(2);
        else
            ed_table_col(2);
        want_scroll = 1;
        break;
    case CMD_ROWADD:
    case CMD_ROWDEL:
        ck(0);
        ed_table_row(cmd == CMD_ROWADD);
        want_scroll = 1;
        break;
    case CMD_COLADD:
    case CMD_COLDEL:
        ck(0);
        ed_table_col(cmd == CMD_COLADD);
        want_scroll = 1;
        break;
    case CMD_TABLEDEL:
        ck(0);
        ed_table_remove();
        break;
    case CMD_PICTURE:
        add_picture(arg);
        break;
    case CMD_KEEPMENU: {
        int k = D.p[caret.p].keep;
        popup_close();
        popup_add(k & KEEP_NEXT ? "Keep with next: on" : "Keep with next: off", CMD_KEEP, KEEP_NEXT, 0xFFFFFFFF, 0);
        popup_add(k & KEEP_LINES ? "Keep lines together: on" : "Keep lines together: off", CMD_KEEP, KEEP_LINES,
                  0xFFFFFFFF, 0);
        break;
    }
    case CMD_KEEP:
        ck(0);
        ed_keep(arg);
        break;
    case CMD_TABMENU: {
        static const char *const how[4] = {"Right, at the margin", "Right, with dots", "Centre, in the middle",
                                           "Clear tab stops"};
        pn = 0;
        for (int i = 0; i < 4; i++)
            popup_add(how[i], CMD_TABSTOP, i, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_TABSTOP: {
        int across = (int)(col_width() * 20);
        ck(0);
        if (arg == 3)
            ed_tab_stop(-1, 0, 0);
        else if (arg == 2)
            ed_tab_stop(across / 2, TAB_CENTER, 0);
        else
            ed_tab_stop(across, TAB_RIGHT, arg == 1);
        set_toast(arg == 3 ? "Tab stops cleared." : "Press Tab to reach the new stop.");
        break;
    }
    case CMD_NOTEMENU:
        popup_close();
        popup_add("Footnote", CMD_FOOTNOTE, 0, 0xFFFFFFFF, 0);
        popup_add("Endnote", CMD_FOOTNOTE, 1, 0xFFFFFFFF, 0);
        break;
    case CMD_FOOTNOTE: {
        int id = ed_foot_here();
        note_at_end = arg;
        osk_open(12, id ? "The note (empty removes it)" : arg ? "Endnote" : "Footnote", id ? doc_feet[id - 1] : "", 0);
        break;
    }
    case CMD_CAPMENU:
        popup_close();
        popup_add("Caption...", CMD_CAPTION, 0, 0xFFFFFFFF, 0);
        popup_add("Table of figures", CMD_FIGURES, 0, 0xFFFFFFFF, 0);
        popup_add("Cross-reference...", CMD_XREFMENU, 0, 0xFFFFFFFF, 0);
        break;
    case CMD_FIGURES:
        ck(0);
        if (ed_update_figures())
            set_toast("Table of figures updated.");
        else if (!ed_insert_figures())
            set_toast("Add some captions first.");
        break;
    case CMD_CAPTION:
        osk_open(13, "Caption", "", 0);
        break;
    case CMD_ALTTEXT:
        if (D.p[caret.p].pic)
            osk_open(11, "What the picture shows, for those who cannot see it", doc_pics[D.p[caret.p].pic - 1].alt, 0);
        break;
    case CMD_CROPMENU: {
        static const char *const how[5] = {"Trim the left", "Trim the top", "Trim the right", "Trim the bottom",
                                           "Show it all again"};
        pn = 0;
        for (int i = 0; i < 5; i++)
            popup_add(how[i], CMD_CROP, i, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_CROP:
        ck(0);
        if (!ed_pic_crop(arg) && arg < 4) set_toast("That is as far as it crops.");
        break;
    case CMD_PICSIZE:
        ck(0);
        ed_pic_scale(arg > 0 ? 1.2f : 1 / 1.2f);
        break;
    case CMD_LINK: { /* the link the caret is in, or a new one */
        link_at = ed_has_sel() ? 0 : ed_link_at_caret();
        osk_open(10, link_at ? "Address (empty to remove the link)" : "Address",
                 link_at ? link_url(link_at) : "https://", 0);
        break;
    }
    case CMD_HEADER:
        running_at = docx_section_of(caret.p);
        osk_open(7, "Header text", running_at < 0 ? PG.header : docx_section_running(running_at, 0), 0);
        break;
    case CMD_FOOTER:
        running_at = docx_section_of(caret.p);
        osk_open(9, "Footer text", running_at < 0 ? PG.footer : docx_section_running(running_at, 1), 0);
        break;
    case CMD_AUTOCORR:
        autocorrect = !autocorrect;
        pref_set_off(DOC_DIR, "autocorrect", !autocorrect);
        set_toast(autocorrect ? "AutoCorrect on" : "AutoCorrect off");
        break;
    case CMD_TYPE:
        osk_open(1, "Type text", "", OSK_FLAG_MULTILINE);
        break;
    case CMD_UPDATE:
        if (WIIUPDATE_State() == WIIUPDATE_CHECKING)
            set_toast("Already checking for updates...");
        else {
            WIIUPDATE_Start(UPD_OWNER, UPD_REPO, APP_VERSION);
            set_toast("Checking for updates...");
            backstage = 0;
        }
        break;
    case CMD_ABOUT:
        bs_page = 0;
        backstage = 1;
        break;
    case CMD_FONTMENU:
        pn = 0;
        for (int i = 0; i < 4; i++)
            popup_add(font_names[i], CMD_FONT, i, 0xFFFFFFFF, FACE(i & 1, 0, 0));
        break;
    case CMD_COLORMENU:
        pn = 0;
        for (int i = 0; i < 8; i++)
            popup_add(palette_names[i], CMD_COLOR, palette[i], palette[i], 0);
        break;
    case CMD_HLMENU:
        pn = 0;
        popup_add("No highlight", CMD_HIGHLIGHT, -1, 0xFFFFFFFF, 0);
        for (int i = 0; i < HL_COUNT; i++)
            popup_add(hl_names[i], CMD_HIGHLIGHT, i, hl_colors[i], 0);
        break;
    case CMD_SIZEMENU:
        pn = 0;
        {
            static const int s[] = {8, 9, 10, 11, 12, 14, 16, 18, 24, 36, 48};
            for (int i = 0; i < 11; i++) {
                char b[8];
                snprintf(b, sizeof b, "%d", s[i]);
                popup_add(b, CMD_SIZE, s[i] * 2, 0xFFFFFFFF, 0);
            }
        }
        break;
    }
}

/* --------------------------------------------------------- ribbon UI */
static void group_label(float x, float w, const char *s)
{
    float tw = gfx_text_w(0, 10, s);
    gfx_text(0, 10, s, x + (w - tw) / 2, TITLE_H + TAB_H + RIB_H - 4, RGB(100, 100, 100));
}

static int cur_flag(int f)
{
    return (curfmt.flags & f) != 0;
}

static void ribbon_draw(void)
{
    float ry = TITLE_H + TAB_H, W = gfx_w();
    gfx_rect(0, ry, W, RIB_H, C_RIBBON);
    gfx_line(0, ry + RIB_H - 1, W, ry + RIB_H - 1, C_LINE);
    static RibScroll rib;
    int took;
    float y = ry + 4;
    float x = 6 - ribscroll_begin(&rib, cur_tab, ry, RIB_H, mx, my, cursor_on && ui_click, &took);
    if (took) ui_click = 0, click_raw = 0;
    int target_menu = 0;
    (void)target_menu;

    if (cur_tab == TAB_HOME) {
        /* Clipboard */
        float x0 = x;
        if (btn(x, y, 44, 56, NULL, 0, 12, 0, 1)) do_cmd(CMD_PASTE, 0);
        icon_paste(x + 10, y + 6);
        gfx_text(0, 11, "Paste", text_cx(0, 11, "Paste", x, 44), y + 50, C_TEXT);
        if (btn(x + 48, y, 44, 18, "Cut", 0, 11, 0, ed_has_sel())) do_cmd(CMD_CUT, 0);
        if (btn(x + 48, y + 19, 44, 18, "Copy", 0, 11, 0, ed_has_sel())) do_cmd(CMD_COPY, 0);
        if (btn(x + 48, y + 38, 44, 18, "Undo", 0, 11, 0, can_undo())) do_cmd(CMD_UNDO, 0);
        x += 96;
        group_label(x0, x - x0, "Clipboard");
        vsep(x, y, 62);
        x += 6;

        /* Font */
        x0 = x;
        char fn[40];
        snprintf(fn, sizeof fn, "%s", font_names[curfmt.font & 3]);
        if (btn(x, y, 104, 22, fn, FACE(curfmt.font & 1, 0, 0), 11, 0, 1)) {
            do_cmd(CMD_FONTMENU, 0);
            px_ = x;
            py_ = y + 22;
        }
        gfx_rect(x + 94, y + 9, 5, 3, C_TEXT);
        char sz[12];
        snprintf(sz, sizeof sz, curfmt.size2 & 1 ? "%.1f" : "%.0f", curfmt.size2 / 2.0);
        if (btn(x + 106, y, 34, 22, sz, 0, 11, 0, 1)) {
            do_cmd(CMD_SIZEMENU, 0);
            px_ = x + 106;
            py_ = y + 22;
        }
        if (btn(x + 142, y, 22, 22, "A+", 0, 11, 0, 1)) do_cmd(CMD_SIZEUP, 0);
        if (btn(x + 166, y, 22, 22, "A-", 0, 10, 0, 1)) do_cmd(CMD_SIZEDN, 0);
        float y2 = y + 28;
        if (btn(x, y2, 24, 24, "B", FACE(0, 1, 0), 14, cur_flag(F_B), 1)) do_cmd(CMD_BOLD, 0);
        if (btn(x + 26, y2, 24, 24, "I", FACE(0, 0, 1), 14, cur_flag(F_I), 1)) do_cmd(CMD_ITALIC, 0);
        if (btn(x + 52, y2, 24, 24, "U", 0, 14, cur_flag(F_U), 1)) do_cmd(CMD_UL, 0);
        gfx_line(x + 58, y2 + 20, x + 69, y2 + 20, C_TEXT);
        if (btn(x + 78, y2, 24, 24, "ab", 0, 12, cur_flag(F_S), 1)) do_cmd(CMD_STRIKE, 0);
        gfx_line(x + 82, y2 + 12, x + 98, y2 + 12, C_TEXT);
        if (btn(x + 104, y2, 34, 24, NULL, 0, 12, 0, 1)) {
            do_cmd(CMD_COLORMENU, 0);
            px_ = x + 104;
            py_ = y2 + 24;
        }
        gfx_text(0, 14, "A", x + 114, y2 + 16, C_TEXT);
        gfx_rect(x + 108, y2 + 19, 18, 3, curfmt.color ? (curfmt.color << 8 | 255) : RGB(0, 0, 0));
        gfx_rect(x + 128, y2 + 10, 5, 3, C_TEXT);
        if (btn(x + 142, y2, 34, 24, "U v", 0, 12, 0, 1)) {
            do_cmd(CMD_ULMENU, 0);
            px_ = x + 142;
            py_ = y2 + 24;
        }
        x += 194;
        group_label(x0, x - x0, "Font");
        vsep(x, y, 62);
        x += 6;

        /* Paragraph */
        x0 = x;
        Para *p = &D.p[caret.p];
        if (btn(x, y, 26, 24, NULL, 0, 12, p->list == 1, 1)) do_cmd(CMD_BULLET, 0);
        for (int i = 0; i < 3; i++) {
            gfx_rect(x + 5, y + 6 + i * 6, 3, 3, C_TEXT);
            gfx_rect(x + 11, y + 7 + i * 6, 10, 2, C_TEXT);
        }
        if (btn(x + 28, y, 26, 24, NULL, 0, 12, p->list == 2, 1)) do_cmd(CMD_NUMBER, 0);
        for (int i = 0; i < 3; i++) {
            char d[2] = {'1' + i, 0};
            gfx_text(0, 8, d, x + 32, y + 9 + i * 6, C_TEXT);
            gfx_rect(x + 40, y + 7 + i * 6, 10, 2, C_TEXT);
        }
        for (int i = 0; i < 4; i++) { /* left, centre, right, justified */
            float bx = x + i * 21, by = y + 28;
            if (btn(bx, by, 20, 24, NULL, 0, 12, p->align == i, 1)) do_cmd(CMD_ALIGN, i);
            for (int k = 0; k < 4; k++) {
                float lw = i == AL_JUSTIFY ? 14 : (k % 2) ? 8 : 14;
                float lx = i == AL_CENTER ? bx + 10 - lw / 2 : i == AL_RIGHT ? bx + 17 - lw : bx + 3;
                gfx_rect(lx, by + 5 + k * 4, lw, 2, C_TEXT);
            }
        }
        x += 86;
        group_label(x0, x - x0, "Paragraph");
        vsep(x, y, 62);
        x += 6;

        /* Styles */
        x0 = x;
        static const char *sn[ST_COUNT] = {"Normal", "Title", "Heading 1", "Heading 2", "Heading 3"};
        for (int i = 0; i < ST_COUNT && i < 4; i++) {
            float bx = x + i * 58;
            int active = p->style == i;
            if (btn(bx, y, 56, 52, NULL, 0, 12, active, 1)) do_cmd(CMD_STYLE, i);
            float px = i == 1 ? 15 : i == 2 ? 13 : i == 3 ? 12 : 11;
            u32 col = i >= 2 ? RGB(47, 84, 150) : RGB(30, 30, 30);
            gfx_text(FACE(0, i == 2 || i == 3, 0), px, "AaBb", bx + 6, y + 24, col);
            float lw = gfx_text_w(0, 9, sn[i]);
            gfx_text(0, 9, sn[i], bx + (56 - lw) / 2, y + 46, RGB(90, 90, 90));
        }
        x += 4 * 58;
        group_label(x0, x - x0, "Styles");
        vsep(x, y, 62);
        x += 6;
        x0 = x;
        if (btn(x, y, 30, 24, "x\u00b2", 0, 13, cur_flag(F_SUP), 1)) do_cmd(CMD_FLAG, F_SUP);
        if (btn(x + 32, y, 30, 24, "x\u2082", 0, 13, cur_flag(F_SUB), 1)) do_cmd(CMD_FLAG, F_SUB);
        if (btn(x + 64, y, 30, 24, NULL, 0, 13, cur_flag(F_HL), 1)) {
            px_ = x + 64;
            py_ = y + 25;
            do_cmd(CMD_HLMENU, 0);
        }
        gfx_rect(x + 69, y + 5, 20, 14, RGB(255, 240, 90));
        gfx_text(0, 12, "ab", x + 72, y + 16, C_TEXT);
        if (btn(x, y + 28, 30, 24, "Aa", 0, 13, 0, 1)) do_cmd(CMD_CASE, 0);
        if (btn(x + 32, y + 28, 62, 24, "Clear", 0, 11, 0, 1)) do_cmd(CMD_CLEARFMT, 0);
        if (btn(x + 96, y, 56, 24, "Painter", 0, 11, painting, 1)) do_cmd(CMD_PAINTER, 0);
        if (btn(x + 96, y + 28, 56, 24, "Go to", 0, 11, 0, 1)) do_cmd(CMD_GOTO, 0);
        x += 154;
        group_label(x0, x - x0, "Tools");
    } else if (cur_tab == TAB_INSERT) {
        float x0 = x;
        if (btn(x, y, 72, 56, NULL, 0, 12, 0, 1)) do_cmd(CMD_PAGEBREAK, 0);
        icon_pagebreak(x + 21, y + 4);
        gfx_text(0, 11, "Page Break", text_cx(0, 11, "Page Break", x, 72), y + 54, C_TEXT);
        x += 76;
        if (btn(x, y, 40, 37, "Blank", 0, 11, 0, 1)) do_cmd(CMD_BLANKPAGE, 0);
        if (btn(x, y + 38, 40, 18, "Caption", 0, 11, 0, 1)) {
            do_cmd(CMD_CAPMENU, 0);
            px_ = x;
            py_ = TITLE_H + TAB_H + 2;
        }
        x += 42;
        group_label(x0, x - x0, "Pages");
        vsep(x, y, 62);
        x += 6;
        x0 = x;
        if (btn(x, y, 56, 56, NULL, 0, 12, 0, 1)) do_cmd(CMD_DATE, 0);
        icon_calendar(x + 16, y + 12);
        gfx_text(0, 11, "Date", text_cx(0, 11, "Date", x, 56), y + 54, C_TEXT);
        if (btn(x + 58, y, 56, 56, NULL, 0, 12, 0, 1)) {
            do_cmd(CMD_SYMBOLMENU, 0);
            px_ = x + 58;
            py_ = TITLE_H + TAB_H + 2;
        }
        gfx_text(0, 30, "\u03a9", text_cx(0, 30, "\u03a9", x + 58, 56), y + 34, C_TEXT);
        gfx_text(0, 11, "Symbol", text_cx(0, 11, "Symbol", x + 58, 56), y + 54, C_TEXT);
        x += 118;
        group_label(x0, x - x0, "Text");
        vsep(x, y, 62);
        x += 6;
        x0 = x;
        if (btn(x, y, 72, 56, NULL, 0, 12, 0, 1)) do_cmd(CMD_TYPE, 0);
        icon_keyboard(x + 21, y + 16);
        gfx_text(0, 11, "Type text", text_cx(0, 11, "Type text", x, 72), y + 54, C_TEXT);
        x += 76;
        group_label(x0, x - x0, "Input");
        vsep(x, y, 62);
        x += 6;
        x0 = x;
        if (btn(x, y, 60, 56, "Picture", 0, 11, 0, 1)) {
            do_cmd(CMD_PICMENU, 0);
            px_ = x;
            py_ = TITLE_H + TAB_H + 2;
        }
        if (btn(x + 62, y, 60, 56, "Header", 0, 11, PG.header[0] != 0, 1)) do_cmd(CMD_HEADER, 0);
        if (btn(x + 124, y, 60, 56, "Table", 0, 11, 0, 1)) {
            do_cmd(CMD_TABLEMENU, 0);
            px_ = x + 124;
            py_ = TITLE_H + TAB_H + 2;
        }
        if (btn(x + 186, y, 60, 37, "Contents", 0, 11, 0, 1)) do_cmd(CMD_CONTENTS, 0);
        if (btn(x + 186, y + 38, 60, 18, "Drop cap", 0, 11, D.p[caret.p].drop != 0, 1)) do_cmd(CMD_DROPCAP, 0);
        if (btn(x + 250, y, 44, 56, "Line", 0, 11, 0, 1)) do_cmd(CMD_HLINE, 0);
        if (btn(x + 298, y, 62, 56, "Shade v", 0, 11, D.p[caret.p].shade != 0, 1)) {
            px_ = x + 298;
            py_ = TITLE_H + TAB_H + 2;
            do_cmd(CMD_SHADEMENU, 0);
        }
        if (btn(x + 364, y, 60, 37, "Footer", 0, 11, PG.footer[0] != 0, 1)) do_cmd(CMD_FOOTER, 0);
        if (btn(x + 364, y + 38, 60, 18, "Footnote", 0, 11, ed_foot_here() != 0, 1)) {
            if (ed_foot_here()) /* the note the caret is at is edited straight away */
                do_cmd(CMD_FOOTNOTE, 0);
            else {
                do_cmd(CMD_NOTEMENU, 0);
                px_ = x + 364;
                py_ = TITLE_H + TAB_H + 2;
            }
        }
        if (btn(x + 426, y, 54, 18, "Cover", 0, 11, 0, 1)) do_cmd(CMD_COVER, 0);
        if (btn(x + 426, y + 19, 54, 18, "From File", 0, 11, 0, 1)) {
            do_cmd(CMD_TXTMENU, 0);
            px_ = x + 426;
            py_ = TITLE_H + TAB_H + 2;
        }
        if (btn(x + 426, y + 38, 54, 18, "Link", 0, 11, ed_link_at_caret() != 0, 1)) do_cmd(CMD_LINK, 0);
        x += 484;
        group_label(x0, x - x0, "Page");
    } else if (cur_tab == TAB_LAYOUT) {
        float x0 = x;
        static const char *mn[4] = {"Normal", "Narrow", "Wide", "Moderate"};
        for (int i = 0; i < 4; i++)
            if (btn(x + (i % 2) * 70, y + (i / 2) * 28, 68, 26, mn[i], 0, 11, 0, 1)) do_cmd(CMD_MARGIN, i);
        x += 144;
        group_label(x0, x - x0, "Margins");
        if (btn(x + 4, y, 70, 18, "Page No. v", 0, 10, PG.pagenum, 1)) {
            do_cmd(CMD_PAGEMENU, 0);
            px_ = x;
            py_ = TITLE_H + TAB_H + 2;
        }
        if (btn(x + 4, y + 38, 70, 18, "Title page", 0, 10, PG.titlepg, 1)) do_cmd(CMD_TITLEPAGE, 0);
        if (btn(x + 4, y + 19, 70, 18, "Colour v", 0, 10, PG.bg != 0 || PG.mark != 0, 1)) {
            px_ = x;
            py_ = y + 38;
            do_cmd(CMD_PAGEBG, 0);
        }
        if (btn(x + 78, y, 56, 25, "Border", 0, 11, PG.border, 1)) do_cmd(CMD_PAGEBORDER, 0);
        if (btn(x + 78, y + 27, 56, 25, "Line No.", 0, 11, PG.linenums, 1)) do_cmd(CMD_LINENUMS, 0);
        x += 138;
        vsep(x, y, 62);
        x += 6;
        x0 = x;
        static const char *sn2[6] = {"Letter", "A4", "Legal", "A5", "DL env.", "C5 env."};
        float less = fminf(PG.w, PG.h), more = fmaxf(PG.w, PG.h);
        int ps = fabsf(less - 420) < 2   ? 3
                 : fabsf(less - 312) < 2 ? 4
                 : fabsf(less - 459) < 2 ? 5
                 : fabsf(less - 612) < 2 ? (more > 900 ? 2 : 0)
                                         : 1;
        for (int i = 0; i < 6; i++) /* three columns of two */
            if (btn(x + (i / 2) * 54, y + (i % 2) * 28, 52, 26, sn2[i], 0, 11, ps == i, 1)) do_cmd(CMD_PAGESIZE, i);
        x += 164;
        group_label(x0, x - x0, "Page Size");
        vsep(x, y, 62);
        x += 6;
        x0 = x;
        if (btn(x, y, 80, 26, "Portrait", 0, 11, PG.w <= PG.h, 1)) do_cmd(CMD_ORIENT, 0);
        if (btn(x, y + 28, 80, 26, "Landscape", 0, 11, PG.w > PG.h, 1)) do_cmd(CMD_ORIENT, 1);
        x += 84;
        group_label(x0, x - x0, "Orientation");
        vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (btn(x, y, 56, 18, "Two", 0, 10, PG.two, 1)) do_cmd(CMD_COLUMNS, 0);
        if (btn(x, y + 19, 56, 18, "Tabs v", 0, 10, D.p[caret.p].tabs != 0, 1)) {
            px_ = x;
            py_ = y + 38;
            do_cmd(CMD_TABMENU, 0);
        }
        if (btn(x, y + 38, 56, 18, "Keep v", 0, 10, (D.p[caret.p].keep & (KEEP_NEXT | KEEP_LINES)) != 0, 1)) {
            px_ = x;
            py_ = y + 56;
            do_cmd(CMD_KEEPMENU, 0);
        }
        x += 60;
        group_label(x0, x - x0, "Columns");
        vsep(x, y, 62);
        x += 6;
        x0 = x;
        static const char *sp[3] = {"No space", "Normal", "Open"};
        for (int i = 0; i < 3; i++)
            if (btn(x, y + i * 19, 70, 18, sp[i], 0, 10, 0, 1)) do_cmd(CMD_SPACING, i);
        x += 74;
        group_label(x0, x - x0, "Spacing");
        vsep(x, y, 62);
        x += 6;
        x0 = x;
        static const char *ln[3] = {"Single", "1.5 lines", "Double"};
        static const int lv[3] = {10, 15, 20};
        for (int i = 0; i < 3; i++)
            if (btn(x, y + i * 19, 70, 18, ln[i], 0, 10, (D.p[caret.p].spread ? D.p[caret.p].spread : 10) == lv[i], 1))
                do_cmd(CMD_LINESP, lv[i]);
        x += 74;
        if (btn(x, y, 70, 18, "Indent", 0, 10, 0, 1)) do_cmd(CMD_INDENT, 1);
        if (btn(x, y + 19, 70, 18, "Outdent", 0, 10, 0, 1)) do_cmd(CMD_INDENT, -1);
        if (btn(x, y + 38, 70, 18, "Hanging", 0, 10, D.p[caret.p].first == 2, 1)) do_cmd(CMD_HANG, 0);
        x += 74;
        group_label(x0, x - x0, "Lines");
    } else if (cur_tab == TAB_REVIEW) {
        float x0 = x;
        if (btn(x, y, 56, 56, "Spelling", 0, 11, 0, 1)) do_cmd(CMD_SPELL, 0);
        x += 60;
        if (btn(x, y, 72, 56, NULL, 0, 12, 0, 1)) do_cmd(CMD_COUNT, 0);
        icon_wordcount(x + 24, y + 10);
        gfx_text(0, 11, "Word Count", text_cx(0, 11, "Word Count", x, 72), y + 54, C_TEXT);
        x += 76;
        group_label(x0, x - x0, "Proofing");
        vsep(x, y, 62);
        x += 6;
        x0 = x;
        if (btn(x, y, 74, 18, "Comment", 0, 11, D.p[caret.p].note != 0, 1)) do_cmd(CMD_COMMENT, 0);
        if (btn(x, y + 19, 74, 18, "Next", 0, 11, 0, 1)) do_cmd(CMD_NEXTCOMMENT, 0);
        if (btn(x, y + 38, 74, 18, "Delete All", 0, 11, 0, 1)) do_cmd(CMD_NOCOMMENTS, 0);
        x += 78;
        group_label(x0, x - x0, "Comments");
        vsep(x, y, 62);
        x += 6;
        x0 = x;
        if (btn(x, y, 86, 18, "Track Changes", 0, 10, doc_tracking, 1)) do_cmd(CMD_TRACK, 0);
        if (btn(x, y + 19, 86, 18, "Accept", 0, 11, 0, 1)) do_cmd(CMD_ACCEPT, 0);
        if (btn(x, y + 38, 86, 18, "Reject", 0, 11, 0, 1)) do_cmd(CMD_REJECT, 0);
        if (btn(x + 88, y, 70, 18, "Next", 0, 11, 0, 1)) do_cmd(CMD_NEXTCHANGE, 0);
        if (btn(x + 88, y + 19, 70, 18, "Accept All", 0, 10, 0, 1)) do_cmd(CMD_ACCEPTALL, 0);
        if (btn(x + 88, y + 38, 70, 18, "Reject All", 0, 10, 0, 1)) do_cmd(CMD_REJECTALL, 0);
        if (btn(x + 160, y, 74, 18, "Compare v", 0, 10, 0, 1)) {
            do_cmd(CMD_COMPARE, 0);
            px_ = x + 160;
            py_ = TITLE_H + TAB_H + 2;
        }
        x += 238;
        group_label(x0, x - x0, "Changes");
        vsep(x, y, 62);
        x += 6;
        x0 = x;
        static const char *en[3] = {"Find", "Replace", "Select All"};
        static const int ec[3] = {CMD_FIND, CMD_REPLACE, CMD_SELALL};
        for (int i = 0; i < 3; i++) {
            float bx = x + i * 62;
            if (btn(bx, y, 60, 56, NULL, 0, 12, 0, 1)) {
                px_ = bx;
                py_ = y + 56;
                do_cmd(ec[i] == CMD_REPLACE ? CMD_REPLMENU : ec[i], 0);
            }
            if (i == 0)
                icon_find(bx + 19, y + 12, RGB(80, 80, 80));
            else if (i == 1)
                icon_replace(bx + 19, y + 12);
            else
                icon_selectall(bx + 19, y + 12);
            gfx_text(0, 11, en[i], text_cx(0, 11, en[i], bx, 60), y + 54, C_TEXT);
        }
        if (btn(x + 186, y, 46, 26, "Aa =", 0, 11, find_case, 1)) do_cmd(CMD_FINDCASE, 0);
        if (btn(x + 186, y + 28, 46, 26, "Word", 0, 11, find_whole, 1)) do_cmd(CMD_FINDWHOLE, 0);
        x += 236;
        group_label(x0, x - x0, "Editing");
        vsep(x, y, 62);
        x += 6;
        if (btn(x + 74, y, 70, 26, "Sort A-Z", 0, 11, 0, 1)) do_cmd(CMD_SORT, 0);
        if (btn(x + 74, y + 28, 70, 26, "Sort Z-A", 0, 11, 0, 1)) do_cmd(CMD_SORT, 1);
        if (btn(x, y, 70, 56, "Headings", 0, 11, 0, 1)) {
            do_cmd(CMD_HEADINGS, 0);
            px_ = x;
            py_ = TITLE_H + TAB_H + 2;
        }
        x += 148;
        vsep(x, y, 62);
        x += 6;
        if (btn(x, y, 90, 56, "AutoCorrect", 0, 11, autocorrect, 1)) do_cmd(CMD_AUTOCORR, 0);
    } else if (cur_tab == TAB_VIEW) {
        float x0 = x;
        static const int zs[] = {50, 75, 100, 125, 150, 200};
        for (int i = 0; i < 6; i++) {
            char b[8];
            snprintf(b, sizeof b, "%d%%", zs[i]);
            if (btn(x + (i % 3) * 52, y + (i / 3) * 28, 50, 26, b, 0, 11, fabsf(zoom / 1.3333f - zs[i] / 100.f) < 0.01f,
                    1))
                do_cmd(CMD_ZOOM, zs[i]);
        }
        x += 160;
        group_label(x0, x - x0, "Zoom");
        vsep(x, y, 62);
        x += 6;
        x0 = x;
        if (btn(x, y, 80, 26, "Page Width", 0, 11, 0, 1)) do_cmd(CMD_FIT, 0);
        if (btn(x, y + 28, 80, 26, "Marks", 0, 11, show_marks, 1)) do_cmd(CMD_MARKS, 0);
        if (btn(x + 84, y, 60, 26, "Ruler", 0, 11, show_ruler, 1)) do_cmd(CMD_RULER, 0);
        if (btn(x + 84, y + 28, 100, 26, "Collapse Ribbon", 0, 10, 0, 1)) ribbon_open = 0;
        if (btn(x + 190, y, 80, 26, "Whole Page", 0, 11, 0, 1)) do_cmd(CMD_FIT, 1);
        if (btn(x + 190, y + 28, 80, 26, "Read Mode", 0, 11, 0, 1)) do_cmd(CMD_READ, 0);
        if (btn(x + 274, y, 80, 26, "Navigation", 0, 11, show_nav, 1)) do_cmd(CMD_NAV, 0);
        x += 362;
        group_label(x0, x - x0, "Fit");
    }
    ribscroll_end(&rib, x, ry, RIB_H);
}

/* ----------------------------------------------------------- chrome */
static void chrome_draw(void)
{
    float W = gfx_w();
    gfx_rect(0, 0, W, TITLE_H + TAB_H, C_BLUE);
    /* quick access toolbar */
    float qx = 4;
    if (btn(qx, 2, 22, 18, NULL, 0, 10, 0, 1)) do_cmd(CMD_SAVE, 0);
    if (btn(qx + 24, 2, 22, 18, NULL, 0, 10, 0, can_undo())) do_cmd(CMD_UNDO, 0);
    if (btn(qx + 48, 2, 22, 18, NULL, 0, 10, 0, can_redo())) do_cmd(CMD_REDO, 0);
    icon_qat(IC_SAVE, qx + 4, 4, C_WHITE);
    icon_qat(IC_UNDO, qx + 28, 4, can_undo() ? C_WHITE : COL(255, 255, 255, 100));
    icon_qat(IC_REDO, qx + 52, 4, can_redo() ? C_WHITE : COL(255, 255, 255, 100));
    if (btn(W - 26, 2, 22, 18, NULL, 0, 10, 0, 1)) do_cmd(CMD_HELP, 0);
    gfx_text(FACE(0, 1, 0), 14, "?", W - 19, 16, C_WHITE);
    char t[200];
    snprintf(t, sizeof t, "%s%s - " APP_NAME, path[0] ? base_of(path) : "Document1", doc_modified ? " *" : "");
    gfx_text(0, 12, t, text_cx(0, 12, t, 0, W), 16, C_WHITE);
    /* tabs */
    float tx = 4;
    for (int i = 0; i < NTABS; i++) {
        float w = gfx_text_w(0, 12, tab_names[i]) + 22;
        int sel = i == cur_tab && !backstage;
        float ty = TITLE_H;
        if (i == TAB_FILE) {
            gfx_rect(tx, ty, w, TAB_H, hover(tx, ty, w, TAB_H) ? RGB(60, 105, 175) : C_BLUE_D);
            gfx_text(0, 12, tab_names[i], tx + 11, ty + 15, C_WHITE);
        } else {
            if (sel) {
                gfx_rect(tx, ty + 2, w, TAB_H - 2, C_RIBBON);
                gfx_text(0, 12, tab_names[i], tx + 11, ty + 15, C_BLUE);
            } else {
                if (hover(tx, ty, w, TAB_H)) gfx_rect(tx, ty + 2, w, TAB_H - 2, RGB(60, 105, 175));
                gfx_text(0, 12, tab_names[i], tx + 11, ty + 15, C_WHITE);
            }
        }
        if (hover(tx, ty, w, TAB_H) && ui_click) {
            ui_click = 0;
            click_raw = 0;
            if (i == TAB_FILE) {
                backstage = 1;
                bs_page = 0;
                scan_files();
            } else {
                /* a second click on the open tab puts the ribbon away, and any later one brings it back */
                if (i == cur_tab && frame - tab_click_frame < 20)
                    ribbon_open = !ribbon_open;
                else
                    ribbon_open = 1;
                tab_click_frame = frame;
                cur_tab = i;
                backstage = 0;
            }
        }
        tx += w + 2;
    }
    if (ribbon_open) ribbon_draw();
}

/* ----------------------------------------------------------- document */
static float page_left(void)
{
    float pw = PG.w * zoom, vw = view_w() - nav_w();
    if (pw + 24 <= vw) return nav_w() + (vw - pw) / 2;
    return nav_w() + 12 - scroll_x;
}
static float sy(float absy)
{
    return view_y() + 10 + absy * zoom - scroll_y;
}

static void clamp_scroll(void)
{
    float maxy = doc_height * zoom + 20 - view_h();
    if (maxy < 0) maxy = 0;
    if (scroll_y > maxy) scroll_y = maxy;
    if (scroll_y < 0) scroll_y = 0;
    float maxx = PG.w * zoom + 24 - (view_w() - nav_w());
    if (maxx < 0) maxx = 0;
    if (scroll_x > maxx) scroll_x = maxx;
    if (scroll_x < 0) scroll_x = 0;
}

static void ensure_caret_visible(void)
{
    float x, y, h;
    if (!pos_to_view(caret, &x, &y, &h)) return;
    float top = y * zoom, bot = (y + h) * zoom + 20;
    if (top < scroll_y) scroll_y = top - 20;
    if (bot > scroll_y + view_h()) scroll_y = bot - view_h();
    float cx = x * zoom;
    if (PG.w * zoom + 24 > view_w() - nav_w()) {
        if (cx < scroll_x + 20) scroll_x = cx - 40;
        if (cx > scroll_x + view_w() - nav_w() - 30) scroll_x = cx - view_w() + nav_w() + 60;
    }
    clamp_scroll();
}

static void draw_line(int pi, const Para *p, int li, float plx, Pos sa, Pos sb, int has_sel)
{
    const Ln *l = &p->ln[li];
    float y = sy(l->absy);
    if (y > view_y() + view_h() || y + l->h * zoom < view_y()) return;
    if (p->pic) {
        float x = plx + line_x_at(p, l, 0) * zoom, w = l->w * zoom, h = l->h * zoom;
        const DocPic *pc = &doc_pics[p->pic - 1];
        if (!image_draw_cropped(pc->data, pc->n, x, y, w, h, 0, p->crop)) gfx_rect(x, y, w, h, RGB(217, 217, 217));
        if (caret.p == pi || (has_sel && pi >= sa.p && pi < sb.p)) gfx_frame(x - 2, y - 2, w + 4, h + 4, C_BLUE);
        return;
    }
    float x0 = plx + line_x_at(p, l, l->start) * zoom;
    float base = y + l->asc * zoom;
    float xcur = 0, pen = x0;
    if (p->shade) {
        float in = p->indent * 36 * zoom;
        gfx_rect(plx + (PG.ml + l->cx0) * zoom + in, y, col_width() * zoom - in - p->rind / 20.0f * zoom,
                 l->h * zoom + 0.5f, ((p->shade & 0xFFFFFF) << 8) | 255);
    }
    /* selection background first */
    if (has_sel) {
        int s = l->start, e = l->end;
        int in_sel = (pi > sa.p || (pi == sa.p)) && (pi < sb.p || pi == sb.p);
        if (in_sel) {
            int ss = pi == sa.p ? sa.i : 0, se = pi == sb.p ? sb.i : p->len + 1;
            float px = x0, c = 0;
            for (int i = s; i < e; i++) {
                Fmt f = fmt_of(p->f[i]);
                float adv = p->t[i] == '\t' ? ((floorf(c / 36.f) + 1.f) * 36.f - c)
                            : p->t[i] == '\n' || p->t[i] == 0xAD
                                ? 0
                                : gfx_adv_em(fmt_face(f), shown_char(p->t[i], f)) * char_pt(p->t[i], f) * fmt_widen(f) +
                                      f.track / 20.0f;
                adv += ln_stretch(l, p->t[i], i);
                if (i >= ss && i < se) gfx_rect(px, y, adv * zoom + (p->t[i] == '\n' ? 4 : 0), l->h * zoom, C_SEL);
                px += adv * zoom;
                c += adv;
            }
            /* the paragraph mark of selected lines */
            if (li == p->nln - 1 && pi < sb.p && ss <= p->len) gfx_rect(px, y, 5, l->h * zoom, C_SEL);
        }
    }
    int wrong_from[24], wrong_to[24], nwrong = 0, wrong = 0;
    if (spell_ready()) /* underlines start once Spelling has been used, so that nothing is read before then */
        nwrong = ed_misspelt(p, l->start, l->end, wrong_from, wrong_to, 24);
    for (int i = l->start; i < l->end; i++) {
        u32 cp = p->t[i];
        Fmt f = fmt_shown(fmt_of(p->f[i]));
        int face = fmt_face(f);
        float pt = char_pt(cp, f);
        float full = f.size2 / 2.0f;
        float by = base + (f.flags & F_SUP ? -full * 0.36f : f.flags & F_SUB ? full * 0.14f : 0) * zoom;
        float big = i ? 0 : drop_size(p);
        if (big) pt = big, by = base + drop_fall(p) * zoom;
        float adv;
        if (cp == '\t')
            adv = tab_adv(p, i, xcur);
        else if (cp == '\n' || cp == 0xAD)
            adv = 0;
        else
            adv = gfx_adv_em(face, shown_char(cp, f)) * pt * (big ? 1 : fmt_widen(f)) + (big ? 3 : 0) + f.track / 20.0f;
        adv += ln_stretch(l, cp, i);
        if (cp == '\t') {
            int lead = tab_leader(p, i, xcur);
            if (lead == 3)
                gfx_rect(pen, base + 1, adv * zoom, 1, RGB(0, 0, 0));
            else if (lead)
                for (float dx = 2 * zoom; dx < (adv - 1) * zoom; dx += 4 * zoom)
                    gfx_rect(pen + dx, base - (lead == 2 ? 3 * zoom : 1), lead == 2 ? 2 * zoom : 1, 1, RGB(0, 0, 0));
        }
        if ((f.flags & F_HL) && cp != '\n' && !has_sel)
            gfx_rect(pen, y, adv * zoom + 0.5f, l->h * zoom, (hl_colors[f.hl < HL_COUNT ? f.hl : 0] << 8) | 255);
        if (cp != '\t' && cp != '\n' && cp != ' ' && cp != 0xAD && pen + adv * zoom > 0 && pen < view_w()) {
            u32 col = f.link ? RGB(5, 99, 193) : f.color ? ((f.color << 8) | 255) : RGB(0, 0, 0);
            effect_glyph(f.effects, face, (int)(pt * zoom + 0.5f), shown_char(cp, f), (float)(int)(pen + 0.5f),
                         (float)(int)(by + 0.5f), col, big ? 1 : fmt_widen(f));
        }
        if ((f.flags & F_DBLU) && cp != '\n') {
            gfx_rect(pen, base + 1.5f * zoom, adv * zoom, 1, f.color ? ((f.color << 8) | 255) : RGB(0, 0, 0));
            gfx_rect(pen, base + 3.5f * zoom, adv * zoom, 1, f.color ? ((f.color << 8) | 255) : RGB(0, 0, 0));
        }
        if (((f.flags & F_U) || f.link) && cp != '\n') {
            u32 ink = f.link ? RGB(5, 99, 193) : f.color ? ((f.color << 8) | 255) : RGB(0, 0, 0);
            uline_draw(f.link ? 0 : f.uline, cp == ' ' || cp == '\t', pen, adv * zoom, base + 1.5f, zoom, 1, uline_box,
                       &ink);
        }
        if (f.flags & F_S)
            gfx_rect(pen, base - pt * zoom * 0.3f, adv * zoom, 1, f.color ? ((f.color << 8) | 255) : RGB(0, 0, 0));
        while (wrong < nwrong && i >= wrong_to[wrong])
            wrong++;
        /* a red zigzag, but not under the word still being typed */
        if (wrong < nwrong && i >= wrong_from[wrong] && !(caret.p == pi && caret.i == wrong_to[wrong] && !has_sel))
            for (float dx = 0; dx < adv * zoom; dx += 2)
                gfx_rect(pen + dx, base + 2 + (((int)(pen + dx) >> 1) & 1) * 2, 2, 1.5f, RGB(220, 40, 40));
        if (f.flags & F_DSTRIKE) {
            gfx_rect(pen, base - pt * zoom * 0.3f - 1, adv * zoom, 1, RGB(0, 0, 0));
            gfx_rect(pen, base - pt * zoom * 0.3f + 1, adv * zoom, 1, RGB(0, 0, 0));
        }
        if (f.flags & F_HIDDEN)
            for (float dx = 0; dx < adv * zoom; dx += 3)
                gfx_rect(pen + dx, base + 2, 1, 1, RGB(90, 90, 90));
        if (show_marks) {
            u32 grey = RGB(70, 110, 190);
            if (cp == ' ') gfx_rect(pen + adv * zoom / 2 - 1, base - pt * zoom * 0.28f, 2, 2, grey);
            if (cp == 0xA0) { /* a little ring, as Word shows a non-breaking space */
                float mx = pen + adv * zoom / 2 - 2, my = base - pt * zoom * 0.34f;
                gfx_rect(mx, my, 4, 1, grey);
                gfx_rect(mx, my + 3, 4, 1, grey);
                gfx_rect(mx, my, 1, 4, grey);
                gfx_rect(mx + 3, my, 1, 4, grey);
            }
            if (cp == '\t') gfx_glyph(face, (int)(pt * zoom + 0.5f), 0x2192, pen + 2, by, grey);
            if (cp == '\n') { /* a bent arrow: the font has none */
                float ax = pen + 3, ay = base - pt * zoom * 0.25f;
                gfx_rect(ax + 7, ay - 5, 1, 6, grey);
                gfx_rect(ax, ay, 8, 1, grey);
                gfx_line(ax, ay, ax + 3, ay - 3, grey);
                gfx_line(ax, ay, ax + 3, ay + 3, grey);
            }
        }
        pen += adv * zoom;
        xcur += adv;
    }
    if ((show_marks || p->prev) && li == p->nln - 1) { /* where the paragraph ends */
        Fmt f = p->len ? fmt_of(p->f[p->len - 1]) : curfmt;
        gfx_glyph(fmt_face(f), (int)(fmt_pt(f) * zoom + 0.5f), 0x00B6, (float)(int)(pen + 2), (float)(int)(base + 0.5f),
                  p->prev >> 8 ? RGB(192, 0, 0) : RGB(70, 110, 190));
    }
    if (li == 0 && p->note) { /* a speech bubble in the right margin */
        float bx = plx + (PG.w - PG.mr + 14) * zoom;
        gfx_rect(bx, y + 2, 16, 11, RGB(255, 199, 44));
        gfx_line(bx + 4, y + 13, bx + 4, y + 17, RGB(255, 199, 44));
        gfx_line(bx + 4, y + 17, bx + 9, y + 13, RGB(255, 199, 44));
    }
    if (li == 0 && p->list) {
        Fmt f = p->len ? fmt_of(p->f[0]) : curfmt;
        int face = fmt_face(f);
        float pt = f.size2 / 2.0f;
        int px = (int)(pt * zoom + 0.5f);
        float bx = plx + (PG.ml + l->cx0 + 18) * zoom;
        bx += p->indent * 36 * zoom; /* the mark moves in with its level */
        if (p->list == 1) {
            static const u32 dot[3] = {0x2022, 0x25E6, 0x25AA};
            gfx_glyph(face, px, dot[p->indent % 3], bx, base, RGB(0, 0, 0));
        } else { /* 1. then a. then i. */
            char b[16];
            int n = para_number(pi), kind = p->indent % 3;
            if (kind == 1)
                snprintf(b, sizeof b, "%c.", 'a' + (n - 1) % 26);
            else if (kind == 2) {
                static const int val[] = {10, 9, 5, 4, 1};
                static const char *const sym[] = {"x", "ix", "v", "iv", "i"};
                int k = 0;
                for (int i = 0, left = n % 40; i < 5; i++)
                    for (; left >= val[i]; left -= val[i])
                        k += snprintf(b + k, sizeof b - k, "%s", sym[i]);
                snprintf(b + k, sizeof b - k, ".");
            } else
                snprintf(b, sizeof b, "%d.", n);
            gfx_text(face, px, b, bx - 2, base, RGB(0, 0, 0));
        }
    }
}

static int moving; /* selected text is being dragged: 1 pressed, 2 moved off where it was pressed */
static Pos moving_from, moving_to;

/* inches across the page, counted from the left margin; the margins are shaded */
static void ruler_draw(float pl, float y)
{
    float wide = PG.w * zoom, left = PG.ml * zoom, right = (PG.w - PG.mr) * zoom;
    gfx_rect(0, y, gfx_w(), RULER_H, C_WORK);
    gfx_rect(pl, y + 2, wide, RULER_H - 4, RGB(200, 200, 200));
    gfx_rect(pl + left, y + 2, right - left, RULER_H - 4, C_WHITE);
    for (int i = (int)(-PG.ml / 9); i * 9 <= PG.w - PG.ml; i++) { /* every eighth of an inch */
        float x = pl + (PG.ml + i * 9) * zoom;
        if (i % 8 == 0 && i) {
            char num[8];
            snprintf(num, sizeof num, "%d", abs(i / 8));
            gfx_text(0, 9, num, x - gfx_text_w(0, 9, num) / 2, y + 10, RGB(80, 80, 80));
        } else if (i % 4 == 0)
            gfx_rect(x, y + 4, 1, 6, RGB(130, 130, 130));
        else
            gfx_rect(x, y + 6, 1, 2, RGB(150, 150, 150));
    }
}

/* a header or footer on the page at pl, centred, made smaller when it would not fit between the edges */
static void running_text(const char *text, float pl, float base)
{
    int px = (int)(11 * zoom + 0.5f);
    float wide = gfx_text_w(0, px, text), most = (PG.w - 72) * zoom;
    if (wide > most && px > 1) px = (int)(px * most / wide), wide = gfx_text_w(0, px, text);
    if (px > 0) gfx_text(0, px, text, pl + PG.w * zoom / 2 - wide / 2, base, RGB(89, 89, 89));
}

static void row_borders(const Para *p, float pl)
{
    float top = sy(p->ln[0].absy - p->ln[0].yoff), high = p->rowh * zoom;
    float left = pl + (PG.ml + p->ln[0].cx0) * zoom, wide = col_width() * zoom;
#define X(k) (left + cell_x(p, k, wide))
    const Para *next = p + 1 < D.p + D.n && p[1].tbl == p->tbl ? p + 1 : NULL;
    for (int k = 0; k < p->tbl; k++) {
        u32 rgb = cell_joined(p, k, 0) ? 0 : cell_fill(p, k);
        if (rgb) gfx_rect(X(k), top, X(k + cell_across(p, k)) - X(k), high, ((rgb & 0xFFFFFF) << 8) | 255);
    }
    for (int k = 0; k < p->tbl; k++) { /* no line between cells that are one */
        if (!cell_joined(p, k, 1)) gfx_rect(X(k), top, X(k + 1) - X(k), 2, RGB(110, 110, 110));
        if (!next || !cell_joined(next, k, 1)) gfx_rect(X(k), top + high, X(k + 1) - X(k), 2, RGB(110, 110, 110));
    }
    for (int k = 0; k <= p->tbl; k++)
        if (!cell_joined(p, k, 0)) gfx_rect(X(k), top, 2, high, RGB(110, 110, 110));
#undef X
}

/* the table's heading row, drawn again above the first row of a later page */
static void draw_heading_again(const Para *p, float pl)
{
    int hi = p->repeat - 1;
    Para *h = &D.p[hi];
    if (!h->nln) return;
    float down = p->ln[0].absy - p->ln[0].yoff - h->rowh - (h->ln[0].absy - h->ln[0].yoff);
    float over = p->ln[0].cx0 - h->ln[0].cx0;
    for (int li = 0; li < h->nln; li++)
        h->ln[li].absy += down, h->ln[li].cx0 += over;
    row_borders(h, pl);
    Pos none = {0, 0};
    for (int li = 0; li < h->nln; li++)
        draw_line(hi, h, li, pl, none, none, 0);
    for (int li = 0; li < h->nln; li++)
        h->ln[li].absy -= down, h->ln[li].cx0 -= over;
}

#define NAV_ROW 17
static int nav_first; /* the first heading shown */

static int nav_heading(int i)
{
    return D.p[i].style != ST_NORMAL && D.p[i].len && !D.p[i].tbl;
}

/* the heading the caret is under, counted among the headings; -1 above the first */
static int nav_current(void)
{
    int n = -1;
    for (int i = 0; i <= caret.p && i < D.n; i++)
        n += nav_heading(i);
    return n;
}

static void nav_draw(void)
{
    if (!nav_w()) return;
    int vy = view_y(), vh = view_h(), rows = vh / NAV_ROW - 1, now = nav_current(), n = 0;
    static int last = -2;
    if (now != last) { /* keeps the current one in sight when it changes, and leaves the wheel alone otherwise */
        if (now >= 0 && now < nav_first) nav_first = now;
        if (now >= nav_first + rows) nav_first = now - rows + 1;
        last = now;
    }
    int total = 0;
    for (int i = 0; i < D.n; i++)
        total += nav_heading(i);
    if (nav_first > total - rows) nav_first = total - rows;
    if (nav_first < 0) nav_first = 0;
    gfx_rect(0, vy, nav_w() - 2, vh, RGB(243, 243, 243));
    gfx_rect(nav_w() - 2, vy, 1, vh, RGB(190, 190, 190));
    gfx_text(0, 12, "Navigation", 8, vy + 13, RGB(43, 87, 154));
    for (int i = 0; i < D.n; i++) {
        if (!nav_heading(i)) continue;
        int row = n++ - nav_first;
        if (row < 0 || row >= rows) continue;
        const Para *p = &D.p[i];
        char name[64];
        int len = 0, in = p->style >= ST_H2 ? p->style - ST_H1 : 0;
        for (int k = 0; k < p->len && len < 22 - 2 * in; k++) {
            if (fmt_of(p->f[k]).rev >> 8) continue; /* struck out */
            name[len++] = p->t[k] >= 32 && p->t[k] < 127 ? (char)p->t[k] : '?';
        }
        name[len] = 0;
        float y = vy + (row + 1) * NAV_ROW;
        if (n - 1 == now) gfx_rect(2, y, nav_w() - 6, NAV_ROW, RGB(205, 220, 243));
        gfx_text(0, 11, name, 8 + in * 10, y + 12, RGB(40, 40, 40));
    }
    if (!total) gfx_text(0, 11, "No headings yet.", 8, vy + NAV_ROW + 12, RGB(110, 110, 110));
}

/* a click in the pane goes to the heading under it. 1 if the pointer is on the pane at all */
static int nav_pointer(void)
{
    if (!nav_w() || !cursor_on || mx >= nav_w() || my < view_y() || my >= view_y() + view_h()) return 0;
    if (ui_click) {
        int want = nav_first + (int)((my - view_y()) / NAV_ROW) - 1, n = 0;
        for (int i = 0; i < D.n && want >= nav_first; i++) {
            if (!nav_heading(i) || n++ != want) continue;
            caret.p = i, caret.i = 0, anchor = caret;
            float cx, cy, ch;
            if (pos_to_view(caret, &cx, &cy, &ch))
                scroll_y = cy * zoom, clamp_scroll(); /* the heading goes to the top of the window */
            break;
        }
    }
    return 1;
}

static void doc_draw(void)
{
    if (edit_due) edited = caret, edit_due = 0;
    int vy = view_y(), vh = view_h(), vw = view_w();
    gfx_rect(0, vy, gfx_w(), vh, C_WORK);
    gfx_clip(0, vy, vw, vh);
    float pl = page_left();
    if (show_ruler) {
        gfx_unclip();
        ruler_draw(pl, vy - RULER_H);
        gfx_clip(0, vy, vw, vh);
    }
    for (int k = 0; k < doc_pages; k++) {
        float top = sy(k * (PG.h + PAGE_GAP));
        if (top > vy + vh || top + PG.h * zoom < vy) continue;
        gfx_rect(pl + 3, top + 3, PG.w * zoom, PG.h * zoom, COL(0, 0, 0, 40));
        gfx_rect(pl, top, PG.w * zoom, PG.h * zoom, PG.bg ? ((PG.bg & 0xFFFFFF) << 8) | 255 : C_WHITE);
        if (PG.border) gfx_frame(pl + 24 * zoom, top + 24 * zoom, (PG.w - 48) * zoom, (PG.h - 48) * zoom, RGB(0, 0, 0));
        if (PG.mark) {
            const char *word = WATERMARKS[PG.mark];
            int px = (int)(110 * zoom);
            float wide = gfx_text_w(0, px, word), most = PG.w * zoom * 0.8f;
            if (wide > most) px = (int)(px * most / wide), wide = gfx_text_w(0, px, word);
            gfx_text(0, px, word, pl + (PG.w * zoom - wide) / 2, top + PG.h * zoom / 2, COL(128, 128, 128, 60));
        }
        int bare = PG.titlepg && !k;
        const char *head = docx_running(k, 0), *foot = docx_running(k, 1);
        if (head[0] && !bare) running_text(head, pl, top + 34 * zoom);
        if (foot[0] && !bare) running_text(foot, pl, top + (PG.h - (PG.pagenum ? 46 : 30)) * zoom);
        if (PG.pagenum && !bare) {
            char num[48], at[16];
            page_label(k, at, sizeof at);
            if (PG.pagenum == 2)
                snprintf(num, sizeof num, "Page %s of %d", at, doc_pages);
            else
                snprintf(num, sizeof num, "%s", at);
            gfx_text(0, (int)(11 * zoom + 0.5f), num,
                     pl + PG.w * zoom / 2 - gfx_text_w(0, (int)(11 * zoom + 0.5f), num) / 2, top + (PG.h - 30) * zoom,
                     RGB(89, 89, 89));
        }
    }
    Pos sa, sb;
    int has_sel = ed_has_sel() && !reading;
    ed_sel_range(&sa, &sb);
    /* first visible paragraph */
    Pos first = view_to_pos(0, (scroll_y - 10) / zoom);
    int p0 = first.p > 0 && !PG.two ? first.p - 1 : 0; /* columns are not in order down the screen */
    int lineno = 0; /* lines above the first one drawn; table cells are not numbered */
    for (int pi = 0; PG.linenums && pi < p0; pi++)
        if (!D.p[pi].tbl) lineno += D.p[pi].nln;
    for (int pi = p0; pi < D.n; pi++) {
        Para *p = &D.p[pi];
        if (!p->nln) continue;
        float on_page = PG.two ? floorf(p->ln[0].absy / (PG.h + PAGE_GAP)) * (PG.h + PAGE_GAP) : p->ln[0].absy;
        if (sy(on_page) > vy + vh) break;
        const Ln *end = &p->ln[p->nln - 1];
        if (PG.two && sy(end->absy + end->h) < vy && sy(p->ln[0].absy + p->ln[0].h) < vy) continue;
        if (p->repeat) draw_heading_again(p, pl);
        if (p->tbl) row_borders(p, pl);
        for (int li = 0; li < p->nln; li++) {
            draw_line(pi, p, li, pl, sa, sb, has_sel);
            if (PG.linenums && !p->tbl) {
                char num[12];
                int px = (int)(9 * zoom + 0.5f);
                snprintf(num, sizeof num, "%d", ++lineno);
                gfx_text(0, px, num, pl + (PG.ml + p->ln[li].cx0 - 6) * zoom - gfx_text_w(0, px, num),
                         sy(p->ln[li].absy + p->ln[li].h * 0.75f), RGB(128, 128, 128));
            }
        }
        if (p->hr == 2) { /* neighbouring boxed paragraphs share one box */
            const Ln *top = &p->ln[0], *end = &p->ln[p->nln - 1];
            float x = pl + (PG.ml + top->cx0 - 4) * zoom, w = (col_width() + 8) * zoom;
            float y0 = sy(top->absy) - 2, y1 = sy(end->absy + end->h) + 2;
            u32 ink = RGB(90, 90, 90);
            int above = pi > 0 && D.p[pi - 1].hr == 2 && D.p[pi - 1].nln &&
                        top->absy - D.p[pi - 1].ln[D.p[pi - 1].nln - 1].absy < PG.h / 2;
            int below =
                pi + 1 < D.n && D.p[pi + 1].hr == 2 && D.p[pi + 1].nln && D.p[pi + 1].ln[0].absy - end->absy < PG.h / 2;
            if (above) y0 = sy(D.p[pi - 1].ln[D.p[pi - 1].nln - 1].absy + D.p[pi - 1].ln[D.p[pi - 1].nln - 1].h);
            gfx_rect(x, y0, 1.5f, y1 - y0, ink);
            gfx_rect(x + w, y0, 1.5f, y1 - y0, ink);
            if (!above) gfx_rect(x, y0, w, 1.5f, ink);
            if (!below) gfx_rect(x, y1, w + 1.5f, 1.5f, ink);
        } else if (p->hr) {
            const Ln *last = &p->ln[p->nln - 1];
            gfx_rect(pl + (PG.ml + last->cx0) * zoom, sy(last->absy + last->h) + 2, col_width() * zoom, 2,
                     RGB(90, 90, 90));
        }
    }
    /* caret */
    float cx, cy, ch;
    if (!reading && !osk && !modal.active && ((frame / 30) & 1 || ed_has_sel() == 0 ? (frame / 30) % 2 == 0 : 0) &&
        pos_to_view(caret, &cx, &cy, &ch)) {
        float x = pl + cx * zoom, y = sy(cy);
        gfx_rect((int)x, y, 1.5f, ch * zoom, RGB(0, 0, 0));
    }
    if (moving == 2 && pos_to_view(moving_to, &cx, &cy, &ch)) /* where it will drop */
        gfx_rect((int)(pl + cx * zoom), sy(cy), 2.5f, ch * zoom, RGB(120, 120, 120));
    gfx_unclip();
    nav_draw();
}

/* the comment on the paragraph the caret is in, along the foot of the page area */
static void note_bar(void)
{
    u8 n = D.p[caret.p].note;
    if (!n) return;
    char head[AUTHORLEN + 16];
    snprintf(head, sizeof head, doc_authors[n - 1][0] ? "Comment, %s:" : "Comment:", doc_authors[n - 1]);
    float x = 12, w = gfx_w() - SB_W - 24, tx = gfx_text_w(FACE(0, 1, 0), 12, head) + 16;
    /* break the text into as many as four lines */
    char line[4][200];
    int nl = 0;
    for (const char *t = doc_notes[n - 1]; *t && nl < 4;) {
        int len = 0, brk = 0;
        while (t[len] && len < (int)sizeof line[0] - 5) {
            int step = 1;
            while (((u8)t[len + step] & 0xC0) == 0x80)
                step++;
            memcpy(line[nl] + len, t + len, step);
            line[nl][len + step] = 0;
            if (gfx_text_w(0, 12, line[nl]) > w - tx - 8) break;
            len += step;
            if (t[len - 1] == ' ') brk = len;
        }
        if (t[len] && brk) len = brk;
        if (!len) break;
        line[nl][len] = 0;
        if (nl == 3 && t[len]) snprintf(line[nl] + (len > 3 ? len - 3 : 0), 4, "...");
        t += len;
        nl++;
    }
    float h = 8 + (nl ? nl : 1) * 16, y = view_y() + view_h() - h - 6;
    gfx_rect(x, y, w, h, RGB(255, 244, 206));
    gfx_frame(x, y, w, h, RGB(214, 170, 40));
    gfx_text(FACE(0, 1, 0), 12, head, x + 8, y + 16, RGB(120, 90, 0));
    for (int i = 0; i < nl; i++)
        gfx_text(0, 12, line[i], x + tx, y + 16 + i * 16, RGB(40, 40, 40));
}

/* scrollbar */
static int sb_drag;
static void scrollbar(void)
{
    float x = gfx_w() - SB_W, y = view_y(), h = view_h();
    gfx_rect(x, y, SB_W, h, RGB(240, 240, 240));
    float total = doc_height * zoom + 20, frac = view_h() / total;
    if (frac > 1) frac = 1;
    float th = h * frac;
    if (th < 24) th = 24;
    float range = h - th, maxy = total - view_h();
    if (maxy < 1) maxy = 1;
    float ty = y + (maxy > 1 ? scroll_y / maxy * range : 0);
    int hv = hover(x, y, SB_W, h);
    gfx_rect(x + 2, ty, SB_W - 4, th,
             sb_drag || (hv && hover(x, ty, SB_W, th)) ? RGB(120, 120, 120) : RGB(193, 193, 193));
    if (ui_click && hv) {
        sb_drag = 1;
        ui_click = 0;
        click_raw = 0;
    }
    if (sb_drag) {
        if (!held_raw)
            sb_drag = 0;
        else if (range > 0) {
            scroll_y = (my - y - th / 2) / range * maxy;
            clamp_scroll();
        }
    }
}

/* ----------------------------------------------------------- status bar */
static void status_draw(void)
{
    float W = gfx_w(), y = gfx_h() - STATUS_H;
    gfx_rect(0, y, W, STATUS_H, C_BLUE);
    char t[96];
    float cy, cx, h;
    int page = 1;
    if (pos_to_view(caret, &cx, &cy, &h)) page = (int)(cy / (PG.h + PAGE_GAP)) + 1;
    if (ed_has_sel())
        snprintf(t, sizeof t, "Page %d of %d     %d of %d words", page, doc_pages, doc_sel_words(), doc_word_count());
    else
        snprintf(t, sizeof t, "Page %d of %d     %d words", page, doc_pages, doc_word_count());
    if (ed_foot_here()) { /* the note whose number the caret is at, in place of the counts */
        int id = ed_foot_here();
        snprintf(t, sizeof t, "%s: %.70s", doc_feet_end[id - 1] ? "Endnote" : "Footnote", doc_feet[id - 1]);
        for (char *c = t; *c; c++)
            if (*c == '\n') *c = ' ';
    }
    gfx_text(0, 11, t, 8, y + 14, C_WHITE);
    static char choices[32][64];
    int nchoice = ed_has_sel() ? 0 : ed_choices(choices, 32);
    if (nchoice) { /* a drop-down list: its choices are offered from here */
        const char *say = "Choose...";
        float at = 8 + gfx_text_w(0, 11, t) + 16;
        gfx_text(0, 11, say, at, y + 14, C_WHITE);
        if (ui_click && my >= y && mx >= at && mx < at + gfx_text_w(0, 11, say)) {
            ui_click = 0;
            click_raw = 0;
            popup_close();
            for (int i = 0; i < nchoice; i++)
                popup_add(choices[i], CMD_CHOOSE, i, 0xFFFFFFFF, 0);
            px_ = at;
            py_ = TITLE_H + TAB_H + 2;
        }
    }

    if (ed_box_at_caret() && !ed_has_sel()) { /* a tick box: clicked here, it is turned */
        const char *say = "Tick / untick box";
        float at = 8 + gfx_text_w(0, 11, t) + 16;
        gfx_text(0, 11, say, at, y + 14, C_WHITE);
        if (ui_click && my >= y && mx >= at && mx < at + gfx_text_w(0, 11, say)) {
            ui_click = 0;
            click_raw = 0;
            ck(0);
            ed_box_tick();
        }
    }
    if (ed_link_at_caret()) { /* where the link under the caret goes */
        char to[64];
        const char *url = link_url(ed_link_at_caret());
        float at = 8 + gfx_text_w(0, 11, t) + 16;
        if (url[0] == '#') /* a place in this document: clicked here, it is gone to */
            snprintf(to, sizeof to, "Go to %.50s", url + 1);
        else
            snprintf(to, sizeof to, "%.56s", url);
        gfx_text(0, 11, to, at, y + 14, C_WHITE);
        if (url[0] == '#' && ui_click && my >= y && mx >= at && mx < at + gfx_text_w(0, 11, to)) {
            ui_click = 0;
            click_raw = 0;
            int p = mark_find(url + 1, (int)strlen(url + 1));
            if (p < 0)
                set_toast("That place is not in the document.");
            else {
                caret.p = p, caret.i = 0;
                anchor = caret;
                want_scroll = 1;
            }
        }
    }
    /* the counts open the fuller statistics, as F7 does */
    if (ui_click && my >= y && mx < 8 + gfx_text_w(0, 11, t)) {
        ui_click = 0;
        click_raw = 0;
        do_cmd(CMD_COUNT, 0);
    }
    if (toast_ttl > 0 && toast) {
        gfx_text(0, 11, toast, 250, y + 14, RGB(255, 235, 150));
        toast_ttl--;
    } else if (INPUT_KeyboardConnected())
        gfx_text(0, 11, "Keyboard", 250, y + 14, RGB(200, 215, 240));
    /* zoom control */
    float zx = W - 170;
    if (btn(zx, y + 2, 16, 16, "-", 0, 12, 0, 1)) set_zoom(zoom - 0.1333f);
    gfx_rect(zx + 20, y + 9, 90, 2, RGB(200, 215, 240));
    float zf = (zoom - 0.3f) / 3.7f;
    gfx_rect(zx + 20 + zf * 90 - 2, y + 4, 4, 12, C_WHITE);
    if (hover(zx + 20, y + 2, 90, 16) && ui_click) {
        set_zoom(0.3f + (mx - zx - 20) / 90.0f * 3.7f);
        ui_click = 0;
        click_raw = 0;
    }
    if (btn(zx + 114, y + 2, 16, 16, "+", 0, 12, 0, 1)) set_zoom(zoom + 0.1333f);
    snprintf(t, sizeof t, "%d%%", (int)(zoom / 1.3333f * 100 + 0.5f));
    gfx_text(0, 11, t, zx + 134, y + 14, C_WHITE);
}

/* ------------------------------------------------------------ backstage */
static void backstage_draw(void)
{
    float W = gfx_w(), H = gfx_h();
    gfx_rect(0, 0, W, H, C_WHITE);
    gfx_rect(0, 0, 150, H, C_BLUE);
    if (btn(8, 8, 28, 24, "<", 0, 16, 0, 1)) backstage = 0;
    static const struct {
        const char *l;
        int cmd;
    } items[] = {{"Info", CMD_ABOUT},     {"New", CMD_NEW},        {"Open", CMD_OPEN},     {"Save", CMD_SAVE},
                 {"Save As", CMD_SAVEAS}, {"Export PDF", CMD_PDF}, {"Update", CMD_UPDATE}, {"Exit", CMD_EXIT}};
    for (int i = 0; i < 8; i++) {
        float y = 50 + i * 32;
        int hv = hover(0, y, 150, 30);
        int sel = (i == 0 && bs_page == 0) || (i == 2 && bs_page == 1) || (i == 1 && bs_page == 2);
        if (hv || sel) gfx_rect(0, y, 150, 30, sel ? C_BLUE_D : RGB(60, 105, 175));
        gfx_text(0, 14, items[i].l, 20, y + 20, C_WHITE);
        if (hv && ui_click) {
            ui_click = 0;
            click_raw = 0;
            int c = items[i].cmd;
            if (c == CMD_NEW)
                bs_page = 2;
            else {
                if (c == CMD_SAVE || c == CMD_SAVEAS || c == CMD_PDF) backstage = 0;
                do_cmd(c, 0);
            }
        }
    }
    if (bs_page == 0) {
        char t[160];
        gfx_text(0, 24, "Info", 175, 50, C_BLUE);
        snprintf(t, sizeof t, "%s", path[0] ? path : "Not saved yet");
        gfx_text(0, 13, t, 175, 86, C_TEXT);
        snprintf(t, sizeof t, "%d words, %d pages", doc_word_count(), doc_pages);
        gfx_text(0, 13, t, 175, 108, RGB(110, 110, 110));
        gfx_text(0, 13, APP_NAME " " APP_VERSION, 175, 150, C_TEXT);
        gfx_text(0, 12, "Word processor for the Wii. Opens and saves .docx and .txt.", 175, 172, RGB(110, 110, 110));
        gfx_text(0, 12, "Made with libwiiinput, libwiiosk and libwiiupdate.", 175, 190, RGB(110, 110, 110));
    } else if (bs_page == 2) {
        gfx_text(0, 24, "New", 175, 50, C_BLUE);
        float cw = (W - 175 - 3 * 14) / 3;
        for (int i = 0; i < 6; i++) {
            float x = 175 + (i % 3) * (cw + 14), y = 70 + (i / 3) * 170, ph = 130;
            int hv = hover(x, y, cw, ph + 22);
            gfx_rect(x, y, cw, ph, C_WHITE);
            gfx_frame(x, y, cw, ph, hv ? C_BLUE : RGB(190, 190, 190));
            if (hv) gfx_frame(x - 1, y - 1, cw + 2, ph + 2, C_BLUE);
            if (i) { /* a small picture of the page */
                gfx_rect(x + 14, y + 14, cw - 50, 8, templates[i].accent);
                for (int k = 0; k < 9; k++)
                    gfx_rect(x + 14, y + 32 + k * 10, cw - 28 - (k % 3) * 14, 3, RGB(200, 200, 200));
            }
            gfx_text(0, 12, templates[i].name, x, y + ph + 16, C_TEXT);
            if (hv && ui_click) {
                ui_click = 0;
                click_raw = 0;
                request(A_NEW, i);
            }
        }
    } else {
        gfx_text(0, 24, "Open", 175, 50, C_BLUE);
        gfx_text(0, 12, DOC_DIR, 175, 72, RGB(110, 110, 110));
        if (!fcount) gfx_text(0, 13, "No .docx or .txt files found.", 175, 100, RGB(110, 110, 110));
        for (int i = fsel >= RECENT_ROWS ? fsel - RECENT_ROWS + 1 : 0, row = 0; i < fcount && row < RECENT_ROWS;
             i++, row++) {
            float y = 84 + row * 24;
            if (btn(170, y, W - 190, 22, NULL, 0, 12, 0, 1)) request(A_OPEN, i);
            gfx_text(0, 13, flist[i], 178, y + 16, C_TEXT);
            if (i == fsel) gfx_frame(170, y, W - 190, 22, RGB(90, 90, 90));
        }
        if (fcount > RECENT_ROWS) {
            char at[40];
            int top = fsel >= RECENT_ROWS ? fsel - RECENT_ROWS + 1 : 0;
            snprintf(at, sizeof at, "%d-%d of %d", top + 1, top + RECENT_ROWS, fcount);
            if (btn(170, 426, 90, 24, "Previous", 0, 12, 0, top > 0)) recent_page(-1, fcount, &fsel);
            if (btn(266, 426, 90, 24, "Next", 0, 12, 0, top + RECENT_ROWS < fcount)) recent_page(1, fcount, &fsel);
            gfx_text(0, 12, at, 370, 442, RGB(110, 110, 110));
        }
    }
}

/* ------------------------------------------------------------ modals */
static void modal_resolve(int res)
{
    modal.active = 0;
    if (modal.act < 0) return; /* an information box */
    if (res == 0) {            /* save, then continue */
        if (path[0]) {
            int a = pending;
            pending = 0;
            if (save_to(path)) perform(a, pending_arg);
        } else {
            osk_open(2, "File name", "Document1.docx", OSK_FLAG_REQUIRE_TEXT);
        }
    } else if (res == 1) {
        doc_modified = 0;
        int a = pending;
        pending = 0;
        perform(a, pending_arg);
    } else {
        pending = 0;
    }
}

static void modal_draw(void)
{
    if (!modal.active) return;
    float W = gfx_w(), H = gfx_h();
    gfx_rect(0, 0, W, H, COL(0, 0, 0, 110));
    float w = 420, h = modal.score[0] ? 146 : modal.more[0] ? 128 : 110, x = (W - w) / 2, y = (H - h) / 2;
    gfx_rect(x, y, w, h, C_WHITE);
    gfx_frame(x, y, w, h, C_BLUE);
    gfx_rect(x, y, w, 22, C_BLUE);
    gfx_text(0, 12, modal.title, x + 8, y + 16, C_WHITE);
    gfx_text(0, 12, modal.text, x + 14, y + 52, C_TEXT);
    if (modal.more[0]) gfx_text(0, 12, modal.more, x + 14, y + 70, C_TEXT);
    if (modal.score[0]) gfx_text(0, 12, modal.score, x + 14, y + 88, C_TEXT);
    /* The frame loop zeroes ui_click while an overlay is open so the page underneath stays inert;
     * the dialog's own buttons are the one place that must still see the click. */
    ui_click = click_raw;
    int res = -1;
    for (int i = 0; i < 3; i++)
        if (modal.b[i] && btn(x + 70 + i * 100, y + h - 34, 90, 24, modal.b[i], 0, 12, 0, 1)) res = i;
    ui_click = 0;
    if (res >= 0) modal_resolve(res);
}

static void update_popup_draw(u32 down)
{
    wiiupdate_popup pop;
    if (!WIIUPDATE_Popup(down, &pop)) return;
    float W = gfx_w(), H = gfx_h();
    gfx_rect(0, 0, W, H, COL(0, 0, 0, 110));
    float w = 400, h = 120, x = (W - w) / 2, y = (H - h) / 2;
    gfx_rect(x, y, w, h, C_WHITE);
    gfx_frame(x, y, w, h, C_BLUE);
    gfx_rect(x, y, w, 22, C_BLUE);
    gfx_text(0, 12, pop.title, x + 8, y + 16, C_WHITE);
    gfx_text(0, 12, pop.text, x + 14, y + 46, C_TEXT);
    if (pop.detail && *pop.detail) gfx_text(0, 10, pop.detail, x + 14, y + 62, RGB(110, 110, 110));
    if (pop.progress >= 0) {
        gfx_frame(x + 14, y + 72, w - 28, 12, C_BLUE);
        gfx_rect(x + 16, y + 74, (w - 32) * pop.progress / 100.0f, 8, C_BLUE);
    }
    if (pop.hint && *pop.hint) gfx_text(0, 12, pop.hint, x + 14, y + h - 12, C_TEXT);
}

/* ------------------------------------------------------------ pointer */
static void draw_cursor(void)
{
    gfx_unclip();
    if (!cursor_on || osk) return; /* the keyboard draws its own pointer */
    for (int i = 0; i < 16; i++)
        gfx_rect(mx, my + i, 1 + i * 0.55f + 2, 1, RGB(0, 0, 0));
    for (int i = 1; i < 14; i++)
        gfx_rect(mx + 1, my + i + 1, i * 0.55f, 1, C_WHITE);
}

/* AutoFormat as you type: --- alone on a line becomes a line across the page */
static void typed_rule(void)
{
    const Para *p = &D.p[caret.p];
    if (!autocorrect || ed_has_sel() || p->tbl || p->list || p->pic || p->len != 3 || caret.i != 3) return;
    for (int i = 0; i < 3; i++)
        if (p->t[i] != '-' && p->t[i] != 0x2014) return;
    for (int i = 0; i < 3; i++)
        ed_backspace();
    if (!D.p[caret.p].hr) ed_toggle_line();
}

/* --------------------------------------------------------------- input */
/* moves the page down by so much of a screenful; negative goes up */
static void read_on(float screens)
{
    scroll_y += screens * view_h();
    clamp_scroll();
}

static void read_key(const input_key_event *ev)
{
    switch (ev->code) {
    case 0x29: /* Esc */
        reading = 0;
        break;
    case 0x52: /* up, down */
        read_on(-0.1f);
        break;
    case 0x51:
        read_on(0.1f);
        break;
    case 0x50: /* left, Page Up, Backspace */
    case 0x4B:
    case 0x2A:
        read_on(-0.9f);
        break;
    case 0x4F: /* right, Page Down, space, Enter */
    case 0x4E:
    case 0x2C:
    case 0x28:
        read_on(0.9f);
        break;
    case 0x4A: /* Home, End */
        scroll_y = 0;
        break;
    case 0x4D: {
        const Para *last = &D.p[D.n - 1]; /* the last words at the foot, not the blank rest of their page */
        if (last->nln) scroll_y = (last->ln[last->nln - 1].absy + last->ln[last->nln - 1].h) * zoom + 30 - view_h();
        clamp_scroll();
    } break;
    }
}

static void handle_key(const input_key_event *ev)
{
    if (reading) {
        read_key(ev);
        return;
    }
    int ctrl = ev->mods & INPUT_MOD_CTRL, shift = ev->mods & INPUT_MOD_SHIFT;
    if (osk && oskn < 16) oskq[oskn++] = *ev;
    if (osk) return;
    if (help_open) {
        if (ev->code == 0x4F && help_page + 1 < help_pages(NHELP))
            help_page++;
        else if (ev->code == 0x50 && help_page > 0)
            help_page--;
        else
            help_open = 0;
        return;
    }
    if (modal.active) {
        if (ev->code == 0x28 || ev->code == 0x58)
            modal_resolve(0); /* Enter: Save */
        else if (ev->code == 0x29)
            modal_resolve(2); /* Esc: Cancel */
        else if (ev->ch == 'd' || ev->ch == 'D' || ev->ch == 'n' || ev->ch == 'N')
            modal_resolve(1); /* Don't Save */
        return;
    }
    if (!ctrl && (ev->mods & INPUT_MOD_ALT) && (ev->mods & INPUT_MOD_SHIFT) &&
        (ev->code == 0x07 || ev->code == 0x17)) { /* Alt+Shift+D, T: today's date, the time */
        do_cmd(CMD_DATE, ev->code == 0x17);
        want_scroll = 1;
        return;
    }
    if (ctrl && (ev->mods & INPUT_MOD_ALT)) { /* Ctrl+Alt+C, R, T, E: the signs Office types this way */
        int sign = ev->code == 0x06   ? 0xA9
                   : ev->code == 0x15 ? 0xAE
                   : ev->code == 0x17 ? 0x2122
                   : ev->code == 0x08 ? 0x20AC
                   : ev->code == 0x37 ? 0x2026 /* . an ellipsis */
                   : ev->code == 0x2D ? 0x2014 /* - an em dash */
                                      : 0;
        if (sign) {
            do_cmd(CMD_SYMBOL, sign);
            return;
        }
    }
    if (ctrl && (ev->mods & INPUT_MOD_ALT) && (ev->code == 0x4E || ev->code == 0x4B)) { /* the next, last heading */
        int step = ev->code == 0x4E ? 1 : -1;
        for (int i = caret.p + step; i >= 0 && i < D.n; i += step) {
            if (D.p[i].style == ST_NORMAL || !D.p[i].len || D.p[i].tbl) continue;
            caret.p = i, caret.i = 0, anchor = caret;
            want_scroll = 1;
            return;
        }
        set_toast(step > 0 ? "No more headings below." : "No more headings above.");
        return;
    }
    if (ctrl && (ev->mods & INPUT_MOD_ALT) && ev->code == 0x19) { /* Ctrl+Alt+V */
        ck(0);
        ed_paste_text();
        want_scroll = 1;
        return;
    }
    if (ctrl && (ev->mods & INPUT_MOD_ALT) && (ev->code == 0x09 || ev->code == 0x07)) { /* Ctrl+Alt+F, D */
        do_cmd(CMD_FOOTNOTE, ev->code == 0x07);
        return;
    }
    if (ctrl && (ev->mods & INPUT_MOD_ALT) && ev->code == 0x05) { /* Ctrl+Alt+B */
        do_cmd(CMD_CHECKBOX, 0);
        return;
    }
    if (ctrl && (ev->mods & INPUT_MOD_ALT) && ev->code == 0x1B) { /* Ctrl+Alt+X */
        if (ed_box_at_caret()) {
            ck(0);
            ed_box_tick();
        }
        return;
    }
    if (ctrl && (ev->mods & INPUT_MOD_ALT) && ev->code == 0x10) { /* Ctrl+Alt+M */
        do_cmd(CMD_COMMENT, 0);
        return;
    }
    if ((ev->mods & INPUT_MOD_ALT) && !(ev->mods & INPUT_MOD_CTRL) && ev->ch < 128) { /* Alt+letter: ribbon tabs */
        static const struct {
            u8 code, tab;
        } keys[] = {{0x09, TAB_FILE},   {0x0B, TAB_HOME},   {0x11, TAB_INSERT},
                    {0x13, TAB_LAYOUT}, {0x15, TAB_REVIEW}, {0x1A, TAB_VIEW}};
        for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; i++) {
            if (ev->code != keys[i].code) continue;
            if (keys[i].tab == TAB_FILE) {
                backstage = 1;
                bs_page = 0;
                scan_files();
            } else {
                cur_tab = keys[i].tab;
                backstage = 0;
            }
            return;
        }
    }
    if (backstage) {
        if (ev->code == 0x29) backstage = 0;
        if (bs_page == 1 &&
            recent_key(ev->code, ev->mods & (INPUT_MOD_CTRL | INPUT_MOD_ALT | INPUT_MOD_GUI) ? 0 : (u8)ev->ch, flist,
                       fcount, &fsel))
            request(A_OPEN, fsel);
        return;
    }
    /* A dropdown (font size, colours...) hangs over the first lines of the page; typing must dismiss it
     * instead of leaving it covering the text the keys are editing. */
    if (pn) {
        if (ev->code == 0x51 || ev->code == 0x52) {
            psel = psel < 0 ? (ev->code == 0x51 ? 0 : pn - 1) : (psel + (ev->code == 0x51 ? 1 : pn - 1)) % pn;
            if (pn > POPUP_ROWS) ppage = psel / (POPUP_ROWS - 1);
            return;
        }
        if ((ev->code == 0x28 || ev->code == 0x58) && psel >= 0 && psel < pn) {
            int c = pitems[psel].cmd, v = pitems[psel].arg;
            popup_close();
            do_cmd(c, v);
            return;
        }
        popup_close();
        if (ev->code == 0x29) return;
    }
    if (ctrl) {
        char c = ev->ch >= 'A' && ev->ch <= 'Z' ? ev->ch + 32 : ev->ch;
        if (shift) {
            switch (c) {
            case '>':
            case '.':
                do_cmd(CMD_SIZEUP, 0);
                return;
            case '<':
            case ',':
                do_cmd(CMD_SIZEDN, 0);
                return;
            case '+':
                do_cmd(CMD_FLAG, F_SUP);
                return;
            case 'd':
                do_cmd(CMD_FLAG, F_DBLU);
                return;
            case 'k':
                do_cmd(CMD_FLAG, F_SMALL);
                return;
            case 'h':
                do_cmd(CMD_FLAG, F_HL);
                return;
            case 'x':
                do_cmd(CMD_STRIKE, 0);
                return;
            case '*':
            case '8':
                do_cmd(CMD_MARKS, 0);
                return;
            case 'l':
                do_cmd(CMD_BULLET, 0);
                return;
            case 'n':
                do_cmd(CMD_NUMBER, 0);
                return;
            case 'c':
                do_cmd(CMD_PAINTER, 0);
                return;
            case 'v':
                if (painting) {
                    ck(0);
                    ed_apply(paint);
                    painting = 0;
                }
                return;
            }
        }
        switch (c) {
        case 'p': /* Office prints here; the Wii makes a PDF */
            do_cmd(CMD_PDF, 0);
            return;
        case ' ':
            if (ev->mods & INPUT_MOD_SHIFT)
                do_cmd(CMD_SYMBOL, 0xA0); /* a space the line won't break at */
            else
                do_cmd(CMD_CLEARFMT, 0);
            return;
        case 't':
            do_cmd(CMD_HANG, 0);
            return;
        case 'j':
            do_cmd(CMD_ALIGN, AL_JUSTIFY);
            return;
        case 'd':
            do_cmd(CMD_FONT, (curfmt.font + 1) & 3);
            return;
        case '=':
            if (shift)
                do_cmd(CMD_FLAG, F_SUP);
            else
                do_cmd(CMD_FLAG, F_SUB);
            return;
        case '+':
            set_zoom(zoom + 0.1333f);
            return;
        case '-':
            set_zoom(zoom - 0.1333f);
            return;
        case '0':
            do_cmd(CMD_STYLE, ST_NORMAL);
            return;
        case '4':
        case '5':
        case '6':
            do_cmd(CMD_LINESP, c == '4' ? 10 : c == '5' ? 15 : 20);
            return;
        case 'm':
            do_cmd(CMD_INDENT, shift ? -1 : 1);
            return;
        case '1':
            do_cmd(CMD_STYLE, ST_H1);
            return;
        case '2':
            do_cmd(CMD_STYLE, ST_H2);
            return;
        case '3':
            do_cmd(CMD_STYLE, ST_H3);
            return;
        case 'f':
            do_cmd(CMD_FIND, 0);
            return;
        case 'g':
            do_cmd(shift ? CMD_COUNT : CMD_FINDNEXT, 0);
            return;
        case 'h':
            do_cmd(CMD_REPLACE, 0);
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
        case 'a':
            if (shift)
                do_cmd(CMD_FLAG, F_CAPS);
            else
                do_cmd(CMD_SELALL, 0);
            return;
        case 'k':
            do_cmd(CMD_LINK, 0);
            return;
        case 'l':
            do_cmd(CMD_ALIGN, AL_LEFT);
            return;
        case 'e':
            if (shift)
                do_cmd(CMD_TRACK, 0);
            else
                do_cmd(CMD_ALIGN, AL_CENTER);
            return;
        case 'r':
            do_cmd(CMD_ALIGN, AL_RIGHT);
            return;
        case 'q':
            do_cmd(CMD_EXIT, 0);
            return;
        case ']':
            do_cmd(CMD_SIZEUP, 0);
            return;
        case '[':
            do_cmd(CMD_SIZEDN, 0);
            return;
        }
    }
    if ((ev->mods & INPUT_MOD_ALT) && shift && (ev->code == 0x52 || ev->code == 0x51)) {
        ck(0);
        ed_move_para(ev->code == 0x52 ? -1 : 1);
        want_scroll = 1;
        return;
    }
    switch (ev->code) {
    case 0x28:
    case 0x58:
        if (ctrl) {
            ck(0);
            ed_pagebreak();
        } else if (shift || D.p[caret.p].tbl) {
            ck(1);
            ed_insert_cp('\n');
        } else if (D.p[caret.p].list && !D.p[caret.p].len && !ed_has_sel()) {
            /* Enter on an empty item steps out a level, and then out of the list */
            ck(0);
            if (D.p[caret.p].indent)
                ed_indent(-1);
            else
                ed_list(D.p[caret.p].list);
        } else {
            ck(0);
            typed_rule();
            ed_newline();
        }
        return;
    case 0x3D:
        if (repl_ready) do_cmd(CMD_REPLONE, 0);
        return;
    case 0x2A:
        if (ctrl) {
            do_cmd(CMD_DELWORD, 0);
            return;
        }
        ck(2);
        if (ed_first_line(0)) return; /* first take the indent away */
        ed_backspace();
        return;
    case 0x4C:
        if (ctrl) {
            do_cmd(CMD_DELWORD, 1);
            return;
        }
        ck(2);
        ed_delete();
        return;
    case 0x2B:
        /* in a list: Tab at the start goes a level in, Shift+Tab anywhere comes a level out */
        if (D.p[caret.p].list && (shift || caret.i == 0)) {
            ck(0);
            ed_indent(shift ? -1 : 1);
            return;
        }
        /* Tab at the start of a written line indents its first line, as in Word */
        if (!shift && D.p[caret.p].len && caret.i == 0) {
            ck(0);
            if (ed_first_line(1)) return;
        }
        if (D.p[caret.p].tbl) {
            ck(0);
            ed_table_tab(shift);
            want_scroll = 1;
            return;
        }
        ck(1);
        ed_insert_cp('\t');
        return;
    case 0x50:
        ed_move(ctrl ? MV_WORDL : MV_LEFT, shift);
        want_scroll = 1;
        return;
    case 0x4F:
        ed_move(ctrl ? MV_WORDR : MV_RIGHT, shift);
        want_scroll = 1;
        return;
    case 0x52:
    case 0x51:
        if (ctrl) { /* to the start of this or the previous paragraph, or of the next */
            if (ev->code == 0x52) {
                if (!caret.i && caret.p > 0) caret.p--;
                caret.i = 0;
            } else if (caret.p + 1 < D.n)
                caret.p++, caret.i = 0;
            else
                caret.i = D.p[caret.p].len;
            if (!shift) anchor = caret;
            want_scroll = 1;
            return;
        }
        ed_move(ev->code == 0x52 ? MV_UP : MV_DOWN, shift);
        want_scroll = 1;
        return;
    case 0x4A:
        ed_move(ctrl ? MV_DOCSTART : MV_HOME, shift);
        want_scroll = 1;
        return;
    case 0x4D:
        ed_move(ctrl ? MV_DOCEND : MV_END, shift);
        want_scroll = 1;
        return;
    case 0x4B:
        ed_move(MV_PGUP, shift);
        want_scroll = 1;
        return;
    case 0x4E:
        ed_move(MV_PGDN, shift);
        want_scroll = 1;
        return;
    case 0x29:
        popup_close();
        return;
    case 0x3A:
        if (ev->mods & INPUT_MOD_CTRL) { /* Ctrl+F1 */
            ribbon_open = !ribbon_open;
            break;
        }
        do_cmd(CMD_HELP, 0);
        return;
    case 0x3C: /* F3 */
        if (shift) do_cmd(CMD_CASE, 0);
        return;
    case 0x3E:
        if (!shift)
            do_cmd(CMD_GOTO, 0);
        else if (edited.p >= 0 && D.n) {
            Pos p = edited;
            if (p.p >= D.n) p.p = D.n - 1;
            if (p.i > D.p[p.p].len) p.i = D.p[p.p].len;
            caret = anchor = p;
            want_scroll = 1;
        }
        return;
    case 0x3F:
        do_cmd(CMD_HEADINGS, 0);
        return;
    case 0x44: /* F11, as in Office: the next field to fill in; with Shift, the one before */
        if (ed_next_box((ev->mods & INPUT_MOD_SHIFT) != 0))
            want_scroll = 1;
        else
            set_toast("No fill-in fields in this document.");
        return;
    case 0x40: /* F7, as in Office */
        do_cmd(CMD_SPELL, 0);
        return;
    case 0x42: /* F9: bring the contents list up to date */
        ck(0);
        set_toast(ed_update_contents() ? "Contents updated." : "There is no contents list to update.");
        want_scroll = 1;
        return;
    case 0x45:
        do_cmd(CMD_SAVEAS, 0);
        return;
    }
    if (ev->ch >= 32 && ev->ch < 127 && !(ev->mods & (INPUT_MOD_CTRL | INPUT_MOD_ALT | INPUT_MOD_GUI))) {
        ck(1);
        typed(ev->ch);
        want_scroll = 1;
    }
}

/* keyboard auto-repeat (libwiiinput reports only the initial press) */
static input_key_event rep_ev;
static int rep_on, rep_cnt;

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

/* which column's margin or text the pointer is over, going across */
static int column_at(float x)
{
    return PG.two && (x - page_left()) / zoom > PG.ml + col_width() + 4;
}

/* is it in the blank strip to the left of a column, where a press takes whole lines? */
static int in_margin(float x)
{
    float px = (x - page_left()) / zoom, left = column_at(x) ? PG.ml + col_width() + COL_GAP : PG.ml;
    return px >= (column_at(x) ? PG.ml + col_width() + 4 : 0) && px < left - 4 / zoom;
}

/* the two ends of the line of text beside the pointer */
static void line_at(float x, float y, Pos *from, Pos *to)
{
    float ly = (y - view_y() - 10 + scroll_y) / zoom, left = column_at(x) ? PG.ml + col_width() + COL_GAP : PG.ml;
    *from = view_to_pos(left, ly);
    *to = view_to_pos(PG.two ? left + col_width() : PG.w, ly);
}

static int margin_drag;            /* lines are being picked from the left margin */
static Pos margin_from, margin_to; /* the line first pressed on */

/* where in its line the tick box under the pointer is, p being the place the pointer is nearest; -1 for none */
static int box_under(Pos p)
{
    float x = (mx - page_left()) / zoom, y = (my - view_y() - 10 + scroll_y) / zoom;
    for (int i = p.i; i >= p.i - 1; i--) {
        if (i < 0 || i >= D.p[p.p].len) continue;
        u32 c = D.p[p.p].t[i];
        if (c != 0x2610 && c != 0x2611 && c != 0x2612) continue;
        /* near enough to it that a little either side would come down on its two sides */
        Pos left = view_to_pos(x - 8, y), right = view_to_pos(x + 8, y);
        if (left.p != p.p || right.p != p.p || left.i > i || right.i <= i) continue;
        Pos was = caret;
        caret = (Pos){p.p, i};
        int box = ed_box_at_caret();
        caret = was;
        if (box) return i;
    }
    return -1;
}

static void click_in_doc(void)
{
    if (nav_pointer()) return;
    static int last_click_frame = -100;
    static Pos last_pos;
    int in = cursor_on && mx >= view_x() && mx < view_w() && my >= view_y() && my < view_y() + view_h();
    static int dragging;
    if (ui_click && in && !painting && in_margin(mx)) {
        line_at(mx, my, &margin_from, &margin_to);
        static unsigned margin_frame;
        static int margin_para = -1;
        int twice = margin_para == margin_from.p && frame - margin_frame < 25;
        margin_frame = frame;
        margin_para = margin_from.p;
        anchor = margin_from;
        caret = margin_to;
        margin_drag = 1;
        if (twice) { /* the whole paragraph */
            anchor = (Pos){margin_from.p, 0};
            caret = (Pos){margin_from.p, D.p[margin_from.p].len};
            margin_drag = 0;
        }
        ui_click = 0;
        click_raw = 0;
    }
    if (margin_drag) {
        if (!held_raw)
            margin_drag = 0;
        else if (cursor_on) {
            Pos from, to;
            line_at(mx, my, &from, &to);
            if (from.p < margin_from.p || (from.p == margin_from.p && from.i < margin_from.i))
                anchor = margin_to, caret = from;
            else
                anchor = margin_from, caret = to;
            if (my < view_y() + 6)
                scroll_y -= 8;
            else if (my > view_y() + view_h() - 6)
                scroll_y += 8;
        }
    }
    if (ui_click && in && mx >= page_left() && mx < page_left() + PG.w * zoom) {
        /* twice in the top or bottom margin of a page: its header or footer */
        static unsigned edge_frame;
        static int edge_was;
        float on = fmodf((my - view_y() - 10 + scroll_y) / zoom, PG.h + PAGE_GAP);
        int edge = on >= 0 && on < PG.mt * 0.8f ? 1 : on > PG.h - PG.mb * 0.8f && on <= PG.h ? 2 : 0;
        if (edge) {
            if (edge == edge_was && frame - edge_frame < 25) {
                edge_was = 0;
                ui_click = 0;
                click_raw = 0;
                do_cmd(edge == 1 ? CMD_HEADER : CMD_FOOTER, 0);
                return;
            }
            edge_was = edge;
            edge_frame = frame;
        }
    }
    if (ui_click && in) {
        Pos p = view_to_pos((mx - page_left()) / zoom, (my - view_y() - 10 + scroll_y) / zoom);
        int dbl = frame - last_click_frame < 25 && p.p == last_pos.p && abs(p.i - last_pos.i) <= 1;
        static int clicks;
        clicks = dbl ? clicks + 1 : 1;
        last_click_frame = frame;
        last_pos = p;
        Pos sa, sb;
        ed_sel_range(&sa, &sb);
        if (clicks == 1 && !(INPUT_KeyModifiers() & INPUT_MOD_SHIFT) && !painting && ed_has_sel() && sa.p == sb.p &&
            p.p == sa.p && p.i > sa.i && p.i < sb.i) { /* pressed on the selection: it may be dragged away */
            moving = 1;
            moving_from = moving_to = p;
            dragging = 0;
        } else if (clicks == 1 && (INPUT_KeyModifiers() & INPUT_MOD_CTRL)) { /* the sentence around the click */
            const Para *s = &D.p[p.p];
            int from = 0, to = 0;
            for (int i = 0; i < s->len; i++) {
                u32 c = s->t[i];
                if ((c == '.' || c == '!' || c == '?') && (i + 1 >= s->len || s->t[i + 1] == ' ')) {
                    to = i + 1;
                    while (to < s->len && s->t[to] == ' ')
                        to++;
                    if (p.i < to) break;
                    from = to;
                }
                to = i + 1;
            }
            anchor = (Pos){p.p, from};
            caret = (Pos){p.p, to < from ? s->len : to};
            dragging = 0;
        } else if (clicks > 2) { /* a third click takes the whole paragraph */
            anchor = (Pos){p.p, 0};
            caret = (Pos){p.p, D.p[p.p].len};
            dragging = 0;
        } else if (dbl) {
            Pos e;
            Pos s = word_bounds(p, &e);
            anchor = s;
            caret = e;
            dragging = 0;
        } else if (clicks == 1 && !painting && !(INPUT_KeyModifiers() & INPUT_MOD_SHIFT) && box_under(p) >= 0) {
            caret = anchor = (Pos){p.p, box_under(p)}; /* a click on a tick box turns it */
            ck(0);
            ed_box_tick();
            dragging = 0;
        } else {
            caret = p;
            if (!(INPUT_KeyModifiers() & INPUT_MOD_SHIFT)) anchor = p;
            dragging = 1;
        }
        ui_click = 0;
        click_raw = 0;
        if (D.p[caret.p].len) {
            Para *pp = &D.p[caret.p];
            curfmt = fmt_of(pp->f[caret.i > 0 ? caret.i - 1 : 0]);
            curfmt.rtl &= 1; /* a new break typed after a column break is an ordinary one */
        }
    }
    if (moving) {
        if (held_raw) {
            if (cursor_on) {
                moving_to = view_to_pos((mx - page_left()) / zoom, (my - view_y() - 10 + scroll_y) / zoom);
                if (moving_to.p != moving_from.p || moving_to.i != moving_from.i) moving = 2;
                if (my < view_y() + 6)
                    scroll_y -= 8;
                else if (my > view_y() + view_h() - 6)
                    scroll_y += 8;
            }
        } else {
            if (moving == 2) {
                ck(0);
                ed_move_sel(moving_to);
            } else /* not dragged: an ordinary click */
                caret = anchor = moving_from;
            moving = 0;
        }
    }
    if (dragging) {
        if (!held_raw) {
            dragging = 0;
            if (painting && ed_has_sel()) {
                ck(0);
                ed_apply(paint);
                painting = 0;
            }
        } else if (cursor_on && !dbl_click) {
            Pos p = view_to_pos((mx - page_left()) / zoom, (my - view_y() - 10 + scroll_y) / zoom);
            caret = p;
            if (my < view_y() + 6)
                scroll_y -= 8;
            else if (my > view_y() + view_h() - 6)
                scroll_y += 8;
        }
    }
}

static void read_frame(u32 bd, u32 bh)
{
    input_key_event ev;
    while (INPUT_KeyPop(&ev))
        handle_key(&ev);
    rep_on = 0;
    if (rep(0, bh & WPAD_BUTTON_UP)) read_on(-0.1f);
    if (rep(1, bh & WPAD_BUTTON_DOWN)) read_on(0.1f);
    if (rep(2, bh & WPAD_BUTTON_LEFT)) read_on(-0.9f);
    if (rep(3, bh & WPAD_BUTTON_RIGHT)) read_on(0.9f);
    if (bd & WPAD_BUTTON_PLUS) set_zoom(zoom + 0.1333f);
    if (bd & WPAD_BUTTON_MINUS) set_zoom(zoom - 0.1333f);
    if (bd & WPAD_BUTTON_HOME) reading = 0;
    int wheel = 0, dx, dy;
    INPUT_MouseDelta(&dx, &dy, &wheel);
    scroll_y -= wheel * 40;
    doc_layout();
    clamp_scroll();
    gfx_begin();
    gfx_rect(0, 0, gfx_w(), gfx_h(), C_WORK);
    doc_draw();
    float y = gfx_h() - STATUS_H;
    gfx_rect(0, y, gfx_w(), STATUS_H, C_BLUE);
    gfx_text(0, 11, "Read Mode: arrows turn the page, Esc or HOME closes", 8, y + STATUS_H - 6, C_WHITE);
    ui_click = click_raw;
    gfx_rect(gfx_w() - 70, y + 2, 62, STATUS_H - 4, C_WHITE);
    if (btn(gfx_w() - 70, y + 2, 62, STATUS_H - 4, "Close", 0, 11, 0, 1)) reading = 0;
    ui_click = 0;
    draw_cursor();
    gfx_end();
}

int main(int argc, char **argv)
{
    /* locate fonts next to the executable, else /apps/WiiWord */
    char fontdir[300] = "/apps/" APP_NAME "/fonts";
    if (argc > 0 && argv && argv[0]) {
        const char *a = argv[0], *c = strchr(a, ':');
        const char *sl = strrchr(a, '/');
        if (sl && sl > a) {
            snprintf(fontdir, sizeof fontdir, "%.*s/fonts", (int)(sl - a), a);
            (void)c;
        }
    }
    fatInitDefault();
    if (gfx_init(fontdir) != 0) {
        if (gfx_init("/apps/" APP_NAME "/fonts") != 0) {
            /* no fonts: cannot draw text */
            printf("Fonts not found in %s\n", fontdir);
            for (;;)
                VIDEO_WaitVSync();
        }
    }
    INPUT_Init();
    INPUT_SetScreenSize(gfx_w(), gfx_h());
    INPUT_KeyboardMapClear();
    WIIUPDATE_SetAppPath(argc > 0 ? argv[0] : NULL);
    WIIUPDATE_Start(UPD_OWNER, UPD_REPO, APP_VERSION);

    doc_reset();
    zoom = (view_w() - 24) / PG.w;
    if (argc > 1 && argv[1] && argv[1][0]) load_from(argv[1]);
    undo_checkpoint();

    int prev_held = 1; /* a button still held from the launcher is not a click */
    autocorrect = !pref_off(DOC_DIR, "autocorrect");
    while (!quit_req) {
        INPUT_Update();
        frame++;
        autorecover();
        u32 bd = INPUT_ButtonsDown(), bh = INPUT_ButtonsHeld();
        int mb = INPUT_MouseButtonsHeld();
        int held = (bh & WPAD_BUTTON_A) || (mb & INPUT_MOUSE_LEFT);
        click_raw = held && !prev_held;
        rel_raw = !held && prev_held;
        held_raw = held;
        prev_held = held;
        cursor_on = INPUT_CursorActive();
        if (cursor_on) {
            int ix, iy;
            INPUT_CursorPosition(&ix, &iy);
            gfx_pointer(&ix, &iy);
            mx = ix;
            my = iy;
        }
        dbl_click = 0;

        if (reading) {
            read_frame(bd, bh);
            continue;
        }

        if (WIIUPDATE_TakeNotice()) set_toast("An update is available (File > Update).");

        /* keyboard */
        input_key_event ev;
        while (INPUT_KeyPop(&ev)) {
            handle_key(&ev);
            rep_ev = ev;
            rep_on = 1;
            rep_cnt = 0;
        }
        if (rep_on) {
            if (!INPUT_KeyHeld(rep_ev.code))
                rep_on = 0;
            else if (++rep_cnt > 20 && rep_cnt % 3 == 0)
                handle_key(&rep_ev);
        }

        /* controller buttons (Wii Remote / GameCube / Classic) */
        if (!osk && !modal.active && !backstage) {
            if (rep(0, bh & WPAD_BUTTON_UP)) {
                ed_move(MV_UP, 0);
                want_scroll = 1;
            }
            if (rep(1, bh & WPAD_BUTTON_DOWN)) {
                ed_move(MV_DOWN, 0);
                want_scroll = 1;
            }
            if (rep(2, bh & WPAD_BUTTON_LEFT)) {
                ed_move(MV_LEFT, 0);
                want_scroll = 1;
            }
            if (rep(3, bh & WPAD_BUTTON_RIGHT)) {
                ed_move(MV_RIGHT, 0);
                want_scroll = 1;
            }
            if (rep(4, bh & WPAD_BUTTON_B)) {
                ck(2);
                ed_backspace();
            }
            if (bd & WPAD_BUTTON_1) do_cmd(CMD_TYPE, 0);
            if (bd & WPAD_BUTTON_2) do_cmd(CMD_UNDO, 0);
            if (bd & WPAD_BUTTON_PLUS) set_zoom(zoom + 0.1333f);
            if (bd & WPAD_BUTTON_MINUS) set_zoom(zoom - 0.1333f);
        }
        if ((bd & WPAD_BUTTON_HOME) && !modal.active) {
            if (osk) {
                OSK_Destroy(osk);
                osk = NULL;
                pending = 0;
            } else if (pn)
                popup_close();
            else {
                wiiupdate_popup up;
                if (!WIIUPDATE_Popup(0, &up)) request(A_EXIT, 0);
            }
        }
        int wheel = 0, dx, dy;
        INPUT_MouseDelta(&dx, &dy, &wheel);
        if (wheel && !osk) {
            if (nav_w() && cursor_on && mx < nav_w())
                nav_first -= wheel * 3; /* the list of headings, not the page */
            else
                scroll_y -= wheel * 40;
            clamp_scroll();
        }

        /* layout, scroll */
        doc_layout();
        if (want_scroll) {
            ensure_caret_visible();
            want_scroll = 0;
        }
        clamp_scroll();

        /* ---- draw ---- */
        gfx_begin();
        gfx_rect(0, 0, gfx_w(), gfx_h(), C_WORK);
        if (backstage) {
            ui_click = (!modal.active && !osk) ? click_raw : 0;
            backstage_draw();
        } else {
            int overlay = pn || modal.active || osk || help_open;
            ui_click = overlay ? 0 : click_raw;
            click_in_doc();
            doc_draw();
            note_bar();
            scrollbar();
            chrome_draw();
            status_draw();
        }
        ui_click = 0;
        popup_draw();
        modal_draw();
        if (help_open) {
            help_draw("WiiWord keyboard shortcuts", C_BLUE, help_rows, NHELP, help_page);
            if (click_raw) help_open = 0;
        }
        update_popup_draw(bd);

        /* on-screen keyboard */
        if (osk) {
            osk_input in;
            OSK_ReadInputWii(&in);
            for (int i = 0; i < oskn; i++)
                ui_osk_key(&in, &oskq[i]);
            oskn = 0;
            osk_status st = OSK_Update(osk, &in);
            gfx_unclip_screen();
            OSK_Draw(osk);
            gfx_begin(); /* the pointer is drawn next: take the vertex format, projection and clip back */
            if (st != OSK_STATUS_EDITING) {
                int then = 0; /* what follows once this keyboard is gone */
                if (st == OSK_STATUS_DONE) {
                    char buf[2048];
                    OSK_CopyText(osk, buf, sizeof buf);
                    if (osk_purpose == 3) {
                        snprintf(find_s, sizeof find_s, "%.63s", buf);
                        then = 1;
                    } else if (osk_purpose == 4) {
                        snprintf(find_s, sizeof find_s, "%.63s", buf);
                        then = 2;
                    } else if (osk_purpose == 6) {
                        int n = atoi(buf);
                        if (n > doc_pages) n = doc_pages;
                        if (n > 0) {
                            caret = anchor = view_to_pos(PG.ml, (n - 1) * (PG.h + PAGE_GAP) + PG.mt);
                            want_scroll = 1;
                        }
                    } else if (osk_purpose == 14) {
                        char *end;
                        long n = strtol(buf, &end, 10);
                        if (end != buf && n >= 0 && n < 100000) {
                            ck(0);
                            PG.numfrom = (int)n + 1;
                            if (!PG.pagenum) ed_set_pagenum(1);
                            doc_modified = 1;
                        } else
                            set_toast("Type a number, such as 1 or 12.");
                    } else if (osk_purpose == 13) {
                        ck(0);
                        if (buf[0] && !ed_insert_caption(buf)) set_toast("There is no room for a caption.");
                    } else if (osk_purpose == 12) {
                        int id = ed_foot_here();
                        ck(0);
                        if (id && buf[0])
                            ed_foot_set(id, buf);
                        else if (id)
                            ed_foot_remove();
                        else if (buf[0] && !ed_foot_insert(buf, note_at_end))
                            set_toast("No room for another note.");
                    } else if (osk_purpose == 11) {
                        if (D.p[caret.p].pic) {
                            DocPic *dp = &doc_pics[D.p[caret.p].pic - 1];
                            snprintf(dp->alt, sizeof dp->alt, "%s", buf);
                            doc_modified = 1;
                        }
                    } else if (osk_purpose == 10) {
                        link_entered(buf);
                    } else if (osk_purpose == 9) {
                        ck(0);
                        if (running_at < 0)
                            ed_set_footer(buf);
                        else if (docx_set_running(running_at, 1, buf)) {
                            doc_modified = 1;
                            set_toast("Changed this section's footer.");
                        }
                    } else if (osk_purpose == 7) {
                        ck(0);
                        if (running_at < 0)
                            ed_set_header(buf);
                        else if (docx_set_running(running_at, 0, buf)) {
                            doc_modified = 1;
                            set_toast("Changed this section's header.");
                        }
                    } else if (osk_purpose == 5) {
                        if (repl_one) {
                            snprintf(repl_s, sizeof repl_s, "%.63s", buf);
                            repl_ready = 1;
                            find_next();
                            set_toast("F4 replaces this one; Ctrl+G skips it.");
                        } else
                            replace_all(buf);
                    } else if (osk_purpose == 8) {
                        ck(0);
                        if (!ed_set_note(buf)) set_toast("No room for more comments.");
                    } else if (osk_purpose == 1) {
                        ck(1);
                        type_text(buf);
                        want_scroll = 1;
                    } else if (osk_purpose == 2) {
                        int a = pending;
                        pending = 0;
                        if (buf[0]) {
                            char p[300];
                            fix_save_name(buf, sizeof buf);
                            snprintf(p, sizeof p, "%s/%s", DOC_DIR, buf);
                            if (save_to(p) && a) perform(a, pending_arg);
                        }
                    }
                } else if (osk_purpose == 2) {
                    pending = 0;
                }
                OSK_Destroy(osk);
                osk = NULL;
                if (then == 1)
                    find_next();
                else if (then == 2 && find_s[0])
                    osk_open(5, repl_one ? "Replace with" : "Replace all with", repl_one ? repl_s : "", 0);
            }
        }
        draw_cursor();
        gfx_end();
    }
#ifdef SUITE
    /* Back to the launcher: start clean next time, and keep the Remotes connected. */
    perform(A_NEW, 0);
    undo_clear();
    quit_req = 0;
#else
    INPUT_Shutdown();
#endif
    return 0;
}
