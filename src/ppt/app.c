/* WiiPoint - an Office-style presentation app for the Wii. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <dirent.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <time.h>
#include <sys/stat.h>
#include <gccore.h>
#include <wiiuse/wpad.h>
#include <fat.h>
#include <input_wii.h>
#include <wiiosk.h>
#include <wiiupdate.h>
#include "ui.h"
#include "ribscroll.h"
#include "autofix.h"
#include "filesave.h"
#include "help.h"
#include "symbols.h"
#include "image.h"
#include "pdfw.h"
#include "recent.h"
#include <strings.h>
#include "deck.h"
#include "spell.h"
#include "utf8step.h"

#define APP_NAME    "WiiPoint"
#define APP_VERSION "0.4.0"
#define UPD_OWNER   "quatric"
#ifdef SUITE
#define UPD_REPO "WiiOffice"
#define main     ppt_main
#else
#define UPD_REPO "WiiPoint"
#endif
#define DOC_DIR  "/WiiPoint"
#define PANE_W   124
#define C_ORANGE RGB(210, 71, 38)

enum { TAB_FILE, TAB_HOME, TAB_INSERT, TAB_DESIGN, TAB_SHOW, NTABS };
static const char *tab_names[NTABS] = {"File", "Home", "Insert", "Design", "Slide Show"};

enum {
    CMD_NONE,
    CMD_BOLD,
    CMD_CLEARFMT,
    CMD_ITALIC,
    CMD_UL,
    CMD_STRIKE,
    CMD_SPACING,
    CMD_VALIGN,
    CMD_SIZE,
    CMD_FONTMENU,
    CMD_FONT,
    CMD_COLORMENU,
    CMD_COLOR,
    CMD_MARK,
    CMD_BULLET,
    CMD_ALIGN,
    CMD_FILLMENU,
    CMD_FILL,
    CMD_SHADE,
    CMD_LINEMENU,
    CMD_DASH,
    CMD_LINE,
    CMD_LINEW,
    CMD_SHADOW,
    CMD_FLIP,
    CMD_FRONT,
    CMD_BACK,
    CMD_STEP, /* one place up (1) or down (-1) */
    CMD_BRINGMENU,
    CMD_SENDMENU,
    CMD_NEWMENU,
    CMD_LAYOUTMENU,
    CMD_SETLAYOUT,
    CMD_RESETSLIDE,
    CMD_NEWSLIDE,
    CMD_AGENDA,
    CMD_OUTLINEMENU,
    CMD_OUTLINE,
    CMD_EXPORTOUTLINE,
    CMD_DUPSLIDE,
    CMD_DELSLIDE,
    CMD_SLIDEUP,
    CMD_SLIDEDOWN,
    CMD_SHAPE,
    CMD_THEME,
    CMD_SLIDESIZE,
    CMD_LOOP,
    CMD_BGMENU,
    CMD_BGFADE,
    CMD_BG,
    CMD_NUMBERS,
    CMD_DATE,
    CMD_FOOTER,
    CMD_SECTION,
    CMD_SNAPGRID,
    CMD_PICMENU,
    CMD_ALBUM,
    CMD_PICTURE,
    CMD_NOTES,
    CMD_SYMBOLMENU,
    CMD_SYMBOL,
    CMD_TABLEMENU,
    CMD_TABLE,
    CMD_TABLEOP,
    CMD_HIDESLIDE,
    CMD_ANIM,
    CMD_ALIGNMENU,
    CMD_ROTATE,
    CMD_PICKMENU,
    CMD_PICKOBJ,
    CMD_PLACE,
    CMD_CENTERH,
    CMD_CENTERV,
    CMD_CUTOBJ,
    CMD_EDITMENU,
    CMD_SPELL,
    CMD_SPELLPICK,
    CMD_SPELLSKIP,
    CMD_SORTER,
    CMD_GOTOSLIDE,
    CMD_FINDTEXT,
    CMD_FINDCASE,
    CMD_FINDWHOLE,
    CMD_AUTOFIX,
    CMD_REPLTEXT,
    CMD_REPLMENU,
    CMD_REPLONE,
    CMD_HELP,
    CMD_TRANS,
    CMD_TRANSALL,
    CMD_SPEED,
    CMD_AFTERMENU,
    CMD_AFTER,
    CMD_AFTERALL,
    CMD_REHEARSE,
    CMD_SHOW,
    CMD_UNDO,
    CMD_REDO,
    CMD_SAVE,
    CMD_SAVEAS,
    CMD_PDF,
    CMD_PDFNOTES,
    CMD_PDFHAND,
    CMD_NEW,
    CMD_OPEN,
    CMD_UPDATE,
    CMD_ABOUT,
    CMD_EXIT,
    CMD_DELOBJ,
    CMD_DUPOBJ,
    CMD_COPY,
    CMD_PASTE,
    CMD_EDITTEXT,
    CMD_RESHAPEMENU,
    CMD_PAINTER,
    CMD_GROUP,
    CMD_UNGROUP,
    CMD_RESHAPE,
    CMD_DIAGRAMMENU,
    CMD_DIAGRAM,
    CMD_LINKMENU,
    CMD_LINK,
    CMD_LINKWEB,
    CMD_TURNPIC,
    CMD_CROPMENU,
    CMD_ALTTEXT,
    CMD_CROP,
    CMD_SHAPEMENU
};

static int snap_grid; /* a grid is drawn, and moved objects keep to it */
static int quit_req, cur_tab = TAB_HOME, backstage, bs_page, ribbon_open = 1, last_tab_frame;
static char path[256];
static int pdf_export(const char *file, int notes);
static int cur, sel = -1, edit_obj = -1, ep, eidx, thumb_top, want_thumb = 1;
static int showing, show_idx;
static int show_prev, show_t = 1000; /* the slide leaving, and frames into the transition */
static u32 show_start;               /* ui.frame when the show began */
static int show_all;                 /* every slide at once, to pick the next from */
static int show_num, show_blank;     /* slide number being typed; 1 black, 2 white screen */
#define INK_MAX 1500
static struct {
    s16 x, y;
    u8 start, col; /* first point of a stroke, and which pen drew it */
    u8 wide;       /* drawn with the highlighter */
} ink[INK_MAX];
#define NPENS 4
static const u32 pens[NPENS] = {0xE61E1E, 0xFFD400, 0x2FBF4A, 0x2E86FF}; /* red, yellow, green, blue */
static int pen_col;
static int marker; /* the pen is the highlighter */
static int ink_n, ink_slide = -1, pen_on, pen_down, auto_on, auto_t;
static int rehearsing; /* the show is noting how long is spent on each slide */
static int show_over;  /* past the last slide, waiting to be closed */

static int show_step, step_slide = -1, notes_on;
static int sorter, help_open, help_page, help_frame;

static const HelpRow help_rows[] = {
    {"Ctrl+Backspace / Delete", "Delete a word of slide text"},
    {"Ctrl+N / O / S", "New, open, save"},
    {"F12", "Save as"},
    {"Ctrl+P", "Export PDF"},
    {"Ctrl+K", "Web address of an object"},
    {"Up / Down, Enter", "Pick a file (Open)"},
    {"Ctrl+Z / Y", "Undo, redo"},
    {"Ctrl+X / C / V", "Cut, copy, paste object"},
    {"Ctrl+D", "Duplicate object"},
    {"Ctrl+A / Shift+click", "Select all, or several"},
    {"Drag a box", "Select what is inside"},
    {"Ctrl+M", "New slide"},
    {"Ctrl+Enter", "Next text box, or slide"},
    {"Ctrl+G", "Go to a slide"},
    {"Ctrl+Shift+D", "Duplicate slide"},
    {"Ctrl+drag a thumbnail", "Copy the slide there"},
    {"Ctrl+Shift+C / V", "Copy, paste formatting"},
    {"Ctrl+Shift+N", "Speaker notes"},
    {"Ctrl+Shift+H", "Hide slide"},
    {"Ctrl+Alt+Left / Right", "Rotate a shape"},
    {"Ctrl+Shift+A", "Appear on click"},
    {"Ctrl+B / I / U", "Bold, italic, underline"},
    {"Ctrl+Shift+X", "Strikethrough"},
    {"Ctrl+Space", "Clear formatting"},
    {"Shift+F3", "Change case"},
    {"Alt+Shift+Up / Down", "Move a bullet"},
    {"Ctrl+drag", "Drag away a copy"},
    {"Shift while dragging", "Keep straight, keep shape"},
    {"Shift+arrows, drag", "Select text in a box"},
    {"Double-click in a box", "Select a word"},
    {"Alt+Shift+D / T", "Type the date, the time"},
    {"Ctrl+Shift+> <", "Bigger, smaller text"},
    {"Ctrl+L / E / R / J", "Align / justify text"},
    {"Ctrl+] / [", "Bring forward, send backward"},
    {"Ctrl+Shift+] / [", "Bring to front, send to back"},
    {"Ctrl+Shift+E / M", "Centre across, down"},
    {"Ctrl+Up / Down", "Move slide earlier, later"},
    {"Ctrl+Shift+Up / Down", "Move slide to the start, end"},
    {"Ctrl+F / H", "Find, replace"},
    {"F4 / Shift+F4", "Replace in this box, or skip"},
    {"Ctrl+Shift+S", "Slide sorter"},
    {"F7", "Spelling"},
    {"Tab", "Next object"},
    {"In a cell: arrows, Del", "Move, erase (F2 to start)"},
    {"Tab in the last cell", "New table row"},
    {"Shift+Enter in a cell", "New line"},
    {"In a table: type, Tab", "Fill cells, next cell"},
    {"Enter / F2", "Edit text"},
    {"In a list: Tab, Shift+Tab", "Indent the line, or back"},
    {"Arrows (+Shift)", "Nudge object"},
    {"Alt+arrows", "Resize object"},
    {"PgUp / PgDn", "Previous, next slide"},
    {"Delete", "Delete object"},
    {"Esc", "Deselect"},
    {"F5 / Shift+F5", "Show from start, from here"},
    {"In the show:", ""},
    {"Space, N / P", "Next, previous"},
    {"number then Enter", "Go to that slide"},
    {"B / W", "Black, white screen"},
    {"S", "Show speaker notes"},
    {"D or remote 2", "Draw with the pen"},
    {"C", "Change the pen colour"},
    {"Backspace", "Undo the last line drawn"},
    {"E", "Erase the drawing"},
    {"G", "See all slides"},
    {"R", "Restart the timer"},
    {"A", "Advance by itself"},
    {"Home / End", "First, last slide"},
    {"Esc", "End the show"},
    {"Ctrl+Q", "Exit"},
    {"Alt+F H N G S", "Ribbon tabs"},
    {"Ctrl+F1", "Show or hide the ribbon"},
    {"Shift+F9", "Grid, with snapping"},
    {"F1", "This list"},
};
#define NHELP ((int)(sizeof help_rows / sizeof help_rows[0]))
static int osk_slide, osk_obj;

static Slide *CS(void)
{
    return DK.s[cur];
}
static Obj *SO(void)
{
    return sel >= 0 && sel < CS()->n ? &CS()->o[sel] : NULL;
}
static int view_top(void)
{
    return TITLE_H + TAB_H + (ribbon_open ? RIB_H : 0);
}

static void canvas(float *sx, float *sy, float *k)
{
    float ax = PANE_W, ay = view_top(), aw = gfx_w() - PANE_W, ah = gfx_h() - STATUS_H - ay;
    float kk = fminf((aw - 28) / DK.w, (ah - 28) / DK.h);
    *k = kk;
    *sx = ax + (aw - DK.w * kk) / 2;
    *sy = ay + (ah - DK.h * kk) / 2;
}

/* ------------------------------------------------------------ undo */
#define MAXU 12
static DeckSnap *ustack[MAXU], *rstack[MAXU];
static int nu, nr;
static void ckpt(void)
{
    for (int i = 0; i < nr; i++)
        deck_snap_free(rstack[i]);
    nr = 0;
    if (nu == MAXU) {
        deck_snap_free(ustack[0]);
        memmove(ustack, ustack + 1, (MAXU - 1) * sizeof *ustack);
        nu--;
    }
    ustack[nu++] = deck_snap();
}
static void fix_sel(void)
{
    if (cur >= DK.n) cur = DK.n - 1;
    if (cur < 0) cur = 0;
    sel = -1;
    edit_obj = -1;
    want_thumb = 1;
}
static void do_undo(void)
{
    if (!nu) return;
    edit_obj = -1;
    if (nr == MAXU) {
        deck_snap_free(rstack[0]);
        memmove(rstack, rstack + 1, (MAXU - 1) * sizeof *rstack);
        nr--;
    }
    rstack[nr++] = deck_snap();
    DeckSnap *s = ustack[--nu];
    deck_snap_restore(s);
    deck_snap_free(s);
    fix_sel();
}
static void do_redo(void)
{
    if (!nr) return;
    edit_obj = -1;
    if (nu == MAXU) {
        deck_snap_free(ustack[0]);
        memmove(ustack, ustack + 1, (MAXU - 1) * sizeof *ustack);
        nu--;
    }
    ustack[nu++] = deck_snap();
    DeckSnap *s = rstack[--nr];
    deck_snap_restore(s);
    deck_snap_free(s);
    fix_sel();
}
static void undo_clear(void)
{
    for (int i = 0; i < nu; i++)
        deck_snap_free(ustack[i]);
    for (int i = 0; i < nr; i++)
        deck_snap_free(rstack[i]);
    nu = nr = 0;
}

/* ------------------------------------------------------------ files */
static int save_to(const char *p)
{
    mkdir(DOC_DIR, 0777);
    int ok = pptx_save(p);
    if (ok) {
        recent_add(DOC_DIR, p);
        if (p != path) snprintf(path, sizeof path, "%s", p);
        ui_toast("Saved.");
    } else
        ui_toast("Could not save (is an SD card inserted?).");
    return ok;
}
static int load_from(const char *p)
{
    int ok = pptx_load(p);
    if (ok) {
        recent_add(DOC_DIR, p);
        if (p != path) snprintf(path, sizeof path, "%s", p);
        cur = 0;
        sel = edit_obj = -1;
        thumb_top = 0;
        undo_clear();
        if (deck_dropped) {
            static char t[96];
            snprintf(t, sizeof t, "%d table, chart or slide item(s) can't be shown and are dropped when saving.",
                     deck_dropped);
            ui_toast(t);
        }
    } else
        ui_toast("Could not open that file.");
    return ok;
}
static char flist[200][64];
static int fcount;
static int fsel; /* the file the keyboard is on */
static void scan_files(void)
{
    fcount = ui_scan(DOC_DIR, ".pptx", NULL, flist, 200);
    recent_order(DOC_DIR, flist, fcount);
    fsel = 0;
}

enum { A_NONE, A_NEW, A_OPEN, A_EXIT };
static int pending, pending_arg;
/* ------------------------------------------------------------- templates */
static const struct {
    const char *name;
    int theme;
    const char *title, *sub;
    const char *slides[3][2];
} templates[6] = {
    {"Blank presentation", 0, NULL, NULL, {{NULL, NULL}}},
    {"Project pitch",
     2,
     "Project Name",
     "One line that says why it matters",
     {{"The Problem", "Who has it\nHow often it happens\nWhat it costs them"},
      {"Our Solution", "What we built\nHow it works\nWhy it is better"},
      {"Next Steps", "Milestones\nWhat we need\nHow to reach us"}}},
    {"School report",
     3,
     "Report Title",
     "Your name and class",
     {{"Introduction", "The topic\nThe question"},
      {"What I Found", "First point\nSecond point\nThird point"},
      {"Conclusion", "What it means\nSources"}}},
    {"Quiz night",
     1,
     "Quiz Night",
     "Press A to begin",
     {{"Question 1", "A.  First answer\nB.  Second answer\nC.  Third answer"},
      {"Question 2", "A.  First answer\nB.  Second answer\nC.  Third answer"},
      {"Answers", "1.  \n2.  "}}},
    {"Project update",
     8,
     "Project Update",
     "Where things stand this week",
     {{"Done", "What was finished\nWhat was learned"},
      {"In Progress", "What is being worked on\nWhen it is due"},
      {"Risks and Asks", "What could slip\nWhat help is needed"}}},
    {"Lesson plan",
     7,
     "Lesson Title",
     "Subject and class",
     {{"Objectives", "What everyone should know by the end\nWhy it matters"},
      {"Activity", "What to do\nWho works together\nHow long it takes"},
      {"Review", "Three questions to check\nWhat to do before next time"}}},
};

static void build_template(int t)
{
    if (t <= 0) return;
    DK.theme = templates[t].theme;
    Slide *s = DK.s[0];
    s->trans = TR_FADE;
    if (s->n > 1) {
        obj_set_text(&s->o[0], templates[t].title);
        obj_set_text(&s->o[1], templates[t].sub);
    }
    for (int i = 0; i < 3; i++) {
        s = slide_new_layout(DK.n, 1);
        if (!s || s->n < 2) break;
        s->trans = TR_PUSH;
        obj_set_text(&s->o[0], templates[t].slides[i][0]);
        for (int k = 0; k < s->o[1].np; k++)
            s->o[1].p[k].bullet = 1;
        s->o[1].p[0].bullet = 1;
        obj_set_text(&s->o[1], templates[t].slides[i][1]);
    }
}

static char find_s[64];

static int find_case;  /* Find and Replace mind capitals */
static int find_whole; /* and take whole words only */

static int find_same(const char *a, const char *b, int n)
{
    return !(find_case ? strncmp(a, b, n) : strncasecmp(a, b, n));
}

static int find_word_char(char c)
{
    return isalnum((unsigned char)c) || c == '_' || (unsigned char)c >= 0x80;
}

/* a match starting at s, within the text that starts at from */
static int match_at(const char *from, const char *s, const char *what, int n)
{
    if (!find_same(s, what, n)) return 0;
    return !find_whole || !((s > from && find_word_char(s[-1])) || find_word_char(s[n]));
}

static const char *find_in_text(const char *s, const char *what)
{
    int n = (int)strlen(what);
    for (const char *from = s; *s; s++)
        if (match_at(from, s, what, n)) return s;
    return NULL;
}

/* select the next object that holds find_s */
static void find_next(void)
{
    if (!find_s[0]) return;
    /* the next object after the selected one that holds the text */
    for (int k = 0; k <= DK.n; k++) {
        int i = (cur + k) % DK.n;
        Slide *s = DK.s[i];
        for (int j = k ? 0 : sel + 1; j < s->n; j++)
            for (int p = 0; p < s->o[j].np; p++)
                if (find_in_text(s->o[j].p[p].s, find_s)) {
                    cur = i;
                    sel = j;
                    edit_obj = -1;
                    want_thumb = 1;
                    return;
                }
    }
    ui_toast("No matches found.");
}

/* the word being offered a correction: where it is, and what could go there */
static struct {
    int slide, obj, para, start, end;
    char word[SPELL_LEN], with[6][SPELL_LEN];
} spelling;

/* a slide's words, a box at a time and then its speaker notes, which count as one more box after the last */
static char **spell_text(int slide, int obj, int para)
{
    if (slide >= DK.n || obj > DK.s[slide]->n) return NULL;
    Slide *s = DK.s[slide];
    if (obj == s->n) return para == 0 && s->notes ? &s->notes : NULL;
    return para < s->o[obj].np && s->o[obj].p[para].s ? &s->o[obj].p[para].s : NULL;
}

/* on to the next word the list doesn't have, from byte `from` of a paragraph and round to it again */
static void spell_from(int slide, int obj, int para, int from)
{
    for (int k = 0; k <= DK.n; k++) {
        int i = (slide + k) % DK.n;
        Slide *s = DK.s[i];
        for (int j = k ? 0 : obj; j <= s->n; j++) {
            int paras = j < s->n ? s->o[j].np : 1;
            for (int p = !k && j == obj ? para : 0; p < paras; p++) {
                char **t = spell_text(i, j, p);
                int at = !k && j == obj && p == para ? from : 0;
                if (!t || !spell_next(*t, at, &spelling.start, &spelling.end, spelling.word)) continue;
                spelling.slide = cur = i;
                spelling.obj = j;
                sel = j < s->n ? j : -1;
                spelling.para = p;
                edit_obj = -1;
                want_thumb = 1;
                static char msg[96];
                int n = spell_suggest(spelling.word, spelling.with, 6);
                snprintf(msg, sizeof msg, "%s: %s%s", j < s->n ? "Not in the word list" : "In the speaker notes",
                         spelling.word, n ? "" : " (no suggestions)");
                ui_toast(msg);
                ui_popup_open(gfx_w() - 220, 130);
                for (int q = 0; q < n; q++)
                    ui_popup_add(spelling.with[q], CMD_SPELLPICK, q, 0xFFFFFFFF, 0);
                ui_popup_add("Ignore All", CMD_SPELLSKIP, 0, 0xFFFFFFFF, 0);
                ui_popup_add("Add to Dictionary", CMD_SPELLSKIP, 1, 0xFFFFFFFF, 0);
                return;
            }
        }
    }
    ui_toast("No spelling mistakes found.");
}

static void spell_pick(int which)
{
    int i = spelling.slide, j = spelling.obj, k = spelling.para;
    char **t = spell_text(i, j, k);
    int len = t ? (int)strlen(*t) : 0, add = (int)strlen(spelling.with[which]);
    if (!t || spelling.end > len) return;
    char *d = malloc(len + add + 1);
    if (!d) return;
    ckpt();
    t = spell_text(i, j, k);
    memcpy(d, *t, spelling.start);
    memcpy(d + spelling.start, spelling.with[which], add);
    strcpy(d + spelling.start + add, *t + spelling.end);
    free(*t);
    *t = d;
    deck_modified = 1;
    want_thumb = 1;
    spell_from(i, j, k, spelling.start + add);
}

static void on_osk_find(const char *w)
{
    snprintf(find_s, sizeof find_s, "%.63s", w);
    find_next();
}

/* replace every match in one object; counts them, taking an undo step before the first of all */
static int replace_obj(Obj *o, const char *with, int before)
{
    int count = 0, n = (int)strlen(find_s);
    for (int k = 0; k < o->np; k++) {
        SPara *p = &o->p[k];
        if (!find_in_text(p->s, find_s)) continue;
        char out[2048];
        int len = 0;
        for (const char *c = p->s; *c && len < (int)sizeof out - 1;) {
            if (match_at(p->s, c, find_s, n)) {
                len += snprintf(out + len, sizeof out - len, "%s", with);
                c += n;
                if (!before && !count) ckpt();
                count++;
            } else
                out[len++] = *c++;
        }
        out[len < (int)sizeof out ? len : (int)sizeof out - 1] = 0;
        char *d = strdup(out);
        if (d) {
            free(p->s);
            p->s = d;
        }
    }
    return count;
}

static void on_osk_with(const char *with)
{
    int count = 0;
    if (!find_s[0]) return;
    for (int i = 0; i < DK.n; i++)
        for (int j = 0; j < DK.s[i]->n; j++)
            count += replace_obj(&DK.s[i]->o[j], with, count);
    if (count) deck_modified = 1, want_thumb = 1;
    static char msg[48];
    snprintf(msg, sizeof msg, "Replaced %d match%s.", count, count == 1 ? "" : "es");
    ui_toast(msg);
}

static void on_osk_replace(const char *w)
{
    snprintf(find_s, sizeof find_s, "%.63s", w);
    if (find_s[0]) ui_osk("Replace all with", "", 0, 63, on_osk_with);
}

/* one text box at a time */
static char repl_from[64], repl_to[64];
static int repl_ready;

static int has_match(const Obj *o)
{
    for (int k = 0; k < o->np; k++)
        if (find_in_text(o->p[k].s, find_s)) return 1;
    return 0;
}

static void replace_here(void)
{
    snprintf(find_s, sizeof find_s, "%s", repl_from);
    if (sel >= 0 && sel < DK.s[cur]->n && replace_obj(&DK.s[cur]->o[sel], repl_to, 0))
        deck_modified = 1, want_thumb = 1;
    find_next();
}

static void on_osk_one_with(const char *with)
{
    snprintf(repl_to, sizeof repl_to, "%.63s", with);
    snprintf(find_s, sizeof find_s, "%s", repl_from);
    repl_ready = 1;
    edit_obj = -1;
    if (!(sel >= 0 && sel < DK.s[cur]->n && has_match(&DK.s[cur]->o[sel]))) find_next();
    ui_toast("F4 replaces in this box; Shift+F4 skips it.");
}

static void on_osk_one(const char *w)
{
    snprintf(repl_from, sizeof repl_from, "%.63s", w);
    if (repl_from[0]) ui_osk("Replace with", repl_to, 0, 63, on_osk_one_with);
}

/* every slide at once, to jump about in the deck */
static void sorter_draw(void)
{
    float W = gfx_w(), H = gfx_h();
    int cols = 4, rows = 4, per = cols * rows, first = cur / per * per;
    gfx_rect(0, 0, W, H, RGB(70, 70, 74));
    gfx_text(0, 14, "Slide sorter    arrows move, Ctrl+arrows reorder, Enter or click opens", 16, 22, C_WHITE);
    float tw = (W - 20 * (cols + 1)) / cols, k = tw / DK.w, th = DK.h * k;
    for (int i = first; i < DK.n && i < first + per; i++) {
        float x = 20 + ((i - first) % cols) * (tw + 20), y = 36 + ((i - first) / cols) * (th + 24);
        if (i == cur) gfx_rect(x - 3, y - 3, tw + 6, th + 6, C_ORANGE);
        gfx_bound((int)x, (int)y, (int)tw, (int)th);
        slide_render(DK.s[i], x, y, k, R_THUMB, NULL, 0, 0);
        gfx_unbound();
        char t[8];
        snprintf(t, sizeof t, "%d", i + 1);
        gfx_text(0, 11, t, x, y + th + 14, C_WHITE);
        if (ui.click_raw && ui_hover(x, y, tw, th)) {
            cur = i;
            sel = -1;
            sorter = 0;
            want_thumb = 1;
        }
    }
}

static void autorecover(void)
{
    static int since;
    if (!deck_modified) {
        since = 0;
        return;
    }
    if (++since < 120 * 60) return;
    since = 0;
    mkdir(DOC_DIR, 0777);
    int ok = pptx_save(DOC_DIR "/AutoRecover.pptx");
    deck_modified = 1;
    if (ok) ui_toast("AutoRecover copy saved.");
}

static char pics_list[100][64];
static int npics;

/* a picture file's bytes and size, or NULL when it cannot be used */
static u8 *read_picture(const char *name, long *n, int *w, int *h)
{
    char p[300];
    snprintf(p, sizeof p, "%s/%s", DOC_DIR, name);
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    fseek(f, 0, SEEK_SET);
    u8 *data = *n > 8 && *n < 6 * 1024 * 1024 ? malloc(*n) : NULL;
    int ok = data && fread(data, 1, *n, f) == (size_t)*n;
    fclose(f);
    if (!ok || !image_size(data, *n, w, h)) {
        free(data);
        return NULL;
    }
    return data;
}

/* the picture on slide s, as large as fits in a box of bw by bh whose top is at y; the slide owns the bytes */
static int place_picture(Slide *s, const char *name, u8 *data, long n, int w, int h, float bw, float bh, float y)
{
    float k = fminf(bw / w, bh / h);
    Obj *o = slide_add(s, OB_PIC, (DK.w - w * k) / 2, y + (bh - h * k) / 2, w * k, h * k);
    if (!o) {
        free(data);
        return 0;
    }
    o->img = data;
    o->imgn = n;
    snprintf(o->imgext, sizeof o->imgext, "%s", data[0] == 0x89 ? "png" : "jpg");
    snprintf(o->label, sizeof o->label, "%.31s", name);
    return 1;
}

static void add_picture(int i)
{
    long n;
    int w = 0, h = 0;
    u8 *data = read_picture(pics_list[i], &n, &w, &h);
    if (!data) {
        ui_toast("Could not read that picture.");
        return;
    }
    ckpt();
    if (!place_picture(CS(), pics_list[i], data, n, w, h, DK.w * 0.6f, DK.h * 0.6f, DK.h * 0.2f)) return;
    sel = CS()->n - 1;
    edit_obj = -1;
    deck_modified = 1;
    want_thumb = 1;
}

/* Insert > Photo Album: a slide after this one for every picture in the folder, named after its file */
static void photo_album(void)
{
    static char names[30][64];
    int count = ui_scan(DOC_DIR, ".png", ".jpg", names, 30), made = 0;
    long total = 0;
    edit_obj = -1;
    qsort(names, count, sizeof names[0], (int (*)(const void *, const void *))strcasecmp); /* by name */
    for (int i = 0; i < count; i++) {
        long n;
        int w = 0, h = 0;
        u8 *data = read_picture(names[i], &n, &w, &h);
        if (!data) continue;
        if (total + n > 20 * 1024 * 1024) { /* leave the console room to work in */
            free(data);
            break;
        }
        if (!made) ckpt();
        Slide *s = slide_new(cur + made + 1);
        if (!s) {
            free(data);
            break;
        }
        if (!place_picture(s, names[i], data, n, w, h, DK.w * 0.9f, DK.h * 0.76f, DK.h * 0.05f)) break;
        total += n;
        made++;
        char caption[64];
        snprintf(caption, sizeof caption, "%s", names[i]);
        char *dot = strrchr(caption, '.');
        if (dot) *dot = 0;
        Obj *t = slide_add(s, OB_TEXT, DK.w * 0.05f, DK.h * 0.84f, DK.w * 0.9f, DK.h * 0.11f);
        SPara *para = t ? obj_add_para(t, caption) : NULL;
        if (para) para->align = AL_C;
    }
    static char msg[64];
    if (made) {
        cur++;
        sel = -1;
        deck_modified = 1;
        want_thumb = 1;
        snprintf(msg, sizeof msg, made < count ? "Added %d of %d pictures." : "Added %d picture slides.", made, count);
        ui_toast(msg);
    } else
        ui_toast("No pictures could be read from the /WiiPoint folder.");
}

/* the address typed for the chosen object */
static void on_osk_web(const char *t)
{
    if (sel < 0 || sel >= DK.s[cur]->n) return;
    if (!strcmp(t, "https://")) t = "";
    int link = deck_url_add(t);
    if (t[0] && !link) {
        ui_toast("This presentation has all the addresses it can hold.");
        return;
    }
    if (!link && SO()->link < LINK_WEB) return;
    ckpt();
    SO()->link = (u8)link;
    deck_modified = 1;
    ui_toast(link ? "It links to that address." : "The address is removed.");
}

static void on_osk_notes(const char *t)
{
    ckpt();
    free(DK.s[cur]->notes);
    DK.s[cur]->notes = t[0] ? strdup(t) : NULL;
    deck_modified = 1;
}

/* the objects of a slide that wait for a click */
static int steps_of(int i)
{
    int n = 0;
    for (int k = 0; k < DK.s[i]->n; k++)
        n += DK.s[i]->o[k].anim;
    return n;
}

/* one click forward or back in the show; hidden slides are passed over */
static void show_next(void)
{
    if (show_over) {
        show_over = 0;
        showing = 0;
        return;
    }
    if (show_step < steps_of(show_idx)) {
        show_step++;
        return;
    }
    int i = show_idx + 1;
    while (i < DK.n && DK.s[i]->hidden)
        i++;
    if (i >= DK.n && DK.loop)
        for (i = 0; i < DK.n && DK.s[i]->hidden; i++)
            ;
    if (i >= DK.n) {
        show_over = 1;
        return;
    }
    show_idx = step_slide = i;
    show_step = 0;
}

static void show_prev_step(void)
{
    if (show_over) { /* back to the last slide */
        show_over = 0;
        return;
    }
    if (show_step > 0) {
        show_step--;
        return;
    }
    int i = show_idx - 1;
    while (i >= 0 && DK.s[i]->hidden)
        i--;
    if (i < 0) return;
    show_idx = step_slide = i;
    show_step = steps_of(i);
}

static int tcell; /* the cell of the selected table that typing goes to */
/* the cursor in that cell, once something has been typed there or F2 pressed: until then the arrows move the table */
static int tcaret, tcaret_key = -1;

static Obj *table_sel(void)
{
    Obj *o = SO();
    return o && o->type == OB_TABLE && o->np >= o->rows * o->cols ? o : NULL;
}

static void cell_set(Obj *o, int i, const char *text)
{
    char *d = strdup(text);
    if (!d) return;
    free(o->p[i].s);
    o->p[i].s = d;
    deck_modified = 1;
    want_thumb = 1;
}

static void on_osk_tcell(const char *t)
{
    Obj *o = table_sel();
    if (!o || tcell >= o->rows * o->cols) return;
    ckpt();
    o = table_sel();
    cell_set(o, tcell, t);
    tcell = (tcell + 1) % (o->rows * o->cols);
}

/* make the rows tall enough for the cell with the most lines; rows share one height */
static void table_fit(Obj *o)
{
    float need = 0;
    for (int i = 0; i < o->np && i < o->rows * o->cols; i++) {
        int lines = 1;
        for (const char *s = o->p[i].s; *s; s++)
            lines += *s == '\n';
        float tall = 8 + o->p[i].size2 / 2.0f * (1 + 1.15f * (lines - 1));
        if (lines > 1 && tall > need) need = tall;
    }
    if (need > o->h / o->rows) o->h = need * o->rows;
}

/* a table with a row or a column more or less at `ar` or `ac`; the others keep what they hold */
static void table_change(Obj *o, int rows, int cols, int ar, int ac)
{
    if (rows < 1 || cols < 1 || rows > 30 || cols > 12) return;
    SPara *np = calloc(rows * cols, sizeof *np);
    if (!np) return;
    int here = tcell < o->rows * o->cols ? tcell : 0;
    SPara model = o->p[here]; /* a new cell is lettered like the one you were in */
    int cur_r = here / o->cols, cur_c = here % o->cols;
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < cols; c++) {
            int fr = r, fc = c; /* where this cell's words were */
            if (rows > o->rows && r >= ar) fr = r == ar ? -1 : r - 1;
            if (rows < o->rows && r >= ar) fr = r + 1;
            if (cols > o->cols && c >= ac) fc = c == ac ? -1 : c - 1;
            if (cols < o->cols && c >= ac) fc = c + 1;
            SPara *to = &np[r * cols + c];
            if (fr >= 0 && fc >= 0 && fr < o->rows && fc < o->cols) {
                *to = o->p[fr * o->cols + fc];
                o->p[fr * o->cols + fc].s = NULL;
            } else {
                *to = model;
                to->s = strdup("");
            }
        }
    for (int i = 0; i < o->np; i++)
        free(o->p[i].s);
    free(o->p);
    o->h = o->h / o->rows * rows;
    if (rows != o->rows) cur_r = ar < rows ? ar : rows - 1;
    if (cols != o->cols) cur_c = ac < cols ? ac : cols - 1;
    o->p = np;
    o->np = o->pcap = rows * cols;
    /* the cells have moved: merges no longer name them, and sizes go only where nothing was added or taken */
    memset(o->joinl, 0, sizeof o->joinl);
    memset(o->joinu, 0, sizeof o->joinu);
    if (rows != o->rows) memset(o->trh, 0, sizeof o->trh);
    if (cols != o->cols) memset(o->tcw, 0, sizeof o->tcw);
    o->rows = rows;
    o->cols = cols;
    tcell = cur_r * cols + cur_c;
    tcaret_key = -1;
    deck_modified = 1;
    want_thumb = 1;
}

static void perform(int act, int arg)
{
    switch (act) {
    case A_NEW:
        deck_reset();
        path[0] = 0;
        cur = 0;
        sel = edit_obj = -1;
        undo_clear();
        backstage = 0;
        build_template(arg);
        deck_modified = 0;
        want_thumb = 1;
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
/* the look of one object, to give to another */
static struct {
    int set, type;
    u32 fill, line, color;
    float linew;
    u8 dash;
    u16 size2;
    u8 valign, flags, align, font;
    u16 face;
    u8 shade, lit;
    u32 shade_to, hl;
} look;

static void look_copy(void)
{
    const Obj *o = SO();
    if (!o) {
        ui_toast("Select an object first.");
        return;
    }
    look.set = 1;
    look.type = o->type;
    look.fill = o->fill;
    look.shade = o->paint && o->fill == o->paint_for ? o->shade_way : 0, look.shade_to = o->shade_to;
    look.line = o->line;
    look.linew = o->linew;
    look.dash = o->dash;
    look.valign = o->valign;
    look.size2 = 0;
    if (o->np) {
        look.flags = o->p[0].flags, look.align = o->p[0].align, look.font = o->p[0].font;
        look.face = o->p[0].face;
        look.size2 = o->p[0].size2, look.color = o->p[0].color;
        look.lit = o->p[0].lit, look.hl = o->p[0].hl;
    }
    ui_toast("Formatting copied.");
}

static void look_paste(void)
{
    Obj *o = SO();
    if (!o || !look.set) {
        ui_toast(look.set ? "Select an object first." : "Copy formatting first (Ctrl+Shift+C).");
        return;
    }
    ckpt();
    /* a picture or a plain line has no fill of its own to take or give */
    if (o->type != OB_PIC && look.type != OB_PIC && o->type != OB_LINE && o->type != OB_ARROW && look.type != OB_LINE &&
        look.type != OB_ARROW) {
        o->fill = look.fill;
        if (o->type != OB_TABLE) { /* a shading is written out from the two colours, so it goes across whole */
            o->paint = look.shade ? SHADE_OWN : 0, o->paint_for = o->fill;
            o->shade_way = look.shade, o->shade_to = look.shade_to;
        }
    }
    o->line = look.line;
    o->linew = look.linew;
    o->dash = look.dash;
    o->valign = look.valign;
    for (int i = 0; look.size2 && i < o->np; i++) {
        o->p[i].flags = look.flags, o->p[i].align = look.align, o->p[i].font = look.font;
        o->p[i].face = look.face;
        o->p[i].size2 = look.size2, o->p[i].color = look.color;
        o->p[i].lit = look.lit, o->p[i].hl = look.hl;
    }
    deck_modified = 1;
    want_thumb = 1;
}

static void on_osk_alt(const char *s)
{
    Obj *o = SO();
    if (!o || o->type != OB_PIC || !strcmp(o->alt, s)) return;
    ckpt();
    snprintf(SO()->alt, sizeof SO()->alt, "%s", s);
    deck_modified = 1;
}

static void on_osk_section(const char *s)
{
    if (!*s || !strcmp(CS()->section, s)) return;
    ckpt();
    snprintf(CS()->section, sizeof CS()->section, "%s", s);
    deck_modified = 1;
}

static void on_osk_footer(const char *s)
{
    if (!strcmp(DK.footer, s)) return;
    ckpt();
    snprintf(DK.footer, sizeof DK.footer, "%s", s);
    deck_modified = 1;
    want_thumb = 1;
}

static void do_cmd(int cmd, int arg);
/* Several objects at once: they carry a mark, and count while the selected one is among them */
static int grouped(void)
{
    return sel >= 0 && sel < CS()->n && CS()->o[sel].marked;
}

/* is object i one a command should act on? */
static int chosen(int i)
{
    return i == sel || (grouped() && CS()->o[i].marked);
}

/* line the selected objects up with each other: left, centre, right, top, middle or bottom */
static void line_up(int how)
{
    int down = how >= 3;
    float low = 1e9f, high = -1e9f; /* the edges of everything selected */
    for (int i = 0; i < CS()->n; i++) {
        const Obj *o = &CS()->o[i];
        if (!chosen(i)) continue;
        float a = down ? o->y : o->x, b = a + (down ? o->h : o->w);
        low = fminf(low, fminf(a, b));
        high = fmaxf(high, fmaxf(a, b));
    }
    for (int i = 0; i < CS()->n; i++) {
        Obj *o = &CS()->o[i];
        if (!chosen(i)) continue;
        float *at = down ? &o->y : &o->x, size = down ? o->h : o->w;
        float start = fminf(*at, *at + size), length = fabsf(size);
        int place = how % 3;
        float to = place == 0 ? low : place == 1 ? (low + high - length) / 2 : high - length;
        *at += to - start;
    }
}

/* even gaps between the selected objects, the outermost two staying where they are; 0 when fewer than three */
static int space_out(int down)
{
    Obj *list[64];
    int n = 0;
    for (int i = 0; i < CS()->n && n < 64; i++)
        if (chosen(i)) list[n++] = &CS()->o[i];
    if (n < 3) return 0;
    float lead[64], length[64];
    for (int i = 0; i < n; i++) {
        float at = down ? list[i]->y : list[i]->x, size = down ? list[i]->h : list[i]->w;
        lead[i] = fminf(at, at + size);
        length[i] = fabsf(size);
    }
    for (int i = 1; i < n; i++) /* in order of their centres */
        for (int j = i; j > 0 && lead[j] + length[j] / 2 < lead[j - 1] + length[j - 1] / 2; j--) {
            Obj *o = list[j];
            float l = lead[j], s = length[j];
            list[j] = list[j - 1], lead[j] = lead[j - 1], length[j] = length[j - 1];
            list[j - 1] = o, lead[j - 1] = l, length[j - 1] = s;
        }
    /* the outer edges of the whole selection stay put, also when the widest is not first or last by its centre */
    float used = 0, low = lead[0], high = lead[0] + length[0];
    for (int i = 0; i < n; i++) {
        used += length[i];
        low = fminf(low, lead[i]);
        high = fmaxf(high, lead[i] + length[i]);
    }
    float gap = (high - low - used) / (n - 1), next = low;
    /* too big to leave gaps: the two ends stay and the centres between them are spread evenly */
    float first = lead[0] + length[0] / 2, step = (lead[n - 1] + length[n - 1] / 2 - first) / (n - 1);
    for (int i = 0; i < n; i++) {
        float *at = down ? &list[i]->y : &list[i]->x;
        float to = gap >= 0 ? next : first + step * i - length[i] / 2;
        *at += to - lead[i];
        next += length[i] + gap;
    }
    return 1;
}

static void group_clear(void)
{
    for (int i = 0; DK.n && i < CS()->n; i++)
        CS()->o[i].marked = 0;
}

static u16 next_group(const Slide *s)
{
    u16 top = 0;
    for (int i = 0; i < s->n; i++)
        if (s->o[i].grp > top) top = s->o[i].grp;
    return (u16)(top + 1);
}

/* a member of a group brings the whole group into the selection */
static void group_expand(void)
{
    if (!DK.n || sel < 0 || sel >= CS()->n || !CS()->o[sel].grp || edit_obj >= 0) return;
    Slide *s = CS();
    int members = 0;
    for (int i = 0; i < s->n; i++)
        members += s->o[i].grp == s->o[sel].grp;
    for (int i = 0; members > 1 && i < s->n; i++)
        if (s->o[i].grp == s->o[sel].grp) s->o[i].marked = 1;
}

/* several objects become one, standing together in the order where the topmost of them was */
static void group_objects(void)
{
    Slide *s = CS();
    int count = 0, top = 0;
    for (int i = 0; i < s->n; i++)
        if (chosen(i)) count++, top = i;
    if (count < 2) {
        ui_toast("Select two or more objects (Shift+click).");
        return;
    }
    ckpt();
    u16 id = next_group(s);
    Obj *order = malloc(s->n * sizeof *order);
    if (!order) return;
    int n = 0, held = sel;
    for (int i = 0; i < s->n; i++)
        if (chosen(i)) s->o[i].grp = id, s->o[i].marked = 1;
    for (int pass = 0; pass < 3; pass++) /* below, the group, above */
        for (int i = 0; i < s->n; i++)
            if (pass == (s->o[i].grp == id ? 1 : i < top ? 0 : 2)) {
                if (i == held) sel = n;
                order[n++] = s->o[i];
            }
    memcpy(s->o, order, n * sizeof *order);
    free(order);
    want_thumb = 1;
}

/* shift the others of the group by as much as the selected one moved */
static void group_move(float dx, float dy)
{
    if (!grouped()) return;
    for (int i = 0; i < CS()->n; i++)
        if (i != sel && CS()->o[i].marked) CS()->o[i].x += dx, CS()->o[i].y += dy;
}
static void on_osk_gotoslide(const char *t)
{
    int n = atoi(t);
    if (n < 1) return;
    cur = (n > DK.n ? DK.n : n) - 1; /* past the end goes to the last */
    sel = edit_obj = -1;
    want_thumb = 1;
}
static void on_osk_name(const char *t);
static void on_modal(int res)
{
    if (res == 0) {
        if (path[0]) {
            int a = pending;
            pending = 0;
            if (save_to(path)) perform(a, pending_arg);
        } else
            ui_osk("File name", "Presentation1.pptx", OSK_FLAG_REQUIRE_TEXT, 80, on_osk_name);
    } else if (res == 1) {
        deck_modified = 0;
        int a = pending;
        pending = 0;
        perform(a, pending_arg);
    } else {
        pending = 0;
    }
}
static void request(int act, int arg)
{
    if (!deck_modified) {
        perform(act, arg);
        return;
    }
    pending = act;
    pending_arg = arg;
    ui_modal("WiiPoint", "Do you want to save changes to this presentation?", "Save", "Don't Save", "Cancel", on_modal);
}
static void fix_save_name(char *name, size_t cap)
{
    for (char *c = name; *c; c++)
        if (*c == '/' || *c == '\\' || *c == ':') *c = '_';
    if (!strcasecmp(ui_ext(name), ".pptx")) return;
    if (!strcasecmp(ui_ext(name), ".ppt")) name[strlen(name) - 4] = 0;
    strncat(name, ".pptx", cap - strlen(name) - 1);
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

/* ------------------------------------------------------------ text editing */
static void ob_bounds(const Obj *o, float *x, float *y, float *w, float *h)
{
    *x = o->x;
    *y = o->y;
    *w = o->w;
    *h = o->h;
    if (*w < 0) {
        *x += *w;
        *w = -*w;
    }
    if (*h < 0) {
        *y += *h;
        *h = -*h;
    }
}
static int text_capable(const Obj *o)
{
    return o->type != OB_LINE && o->type != OB_ARROW && o->type != OB_PIC && o->type != OB_TABLE;
}

/* text picked out with Shift: from `mark` to the caret, within one line of the box */
static int mark = -1, mark_para, mark_obj;

/* what an object is called in the list: its kind, and the words on it */
static void object_label(const Obj *o, char *out, size_t n)
{
    static const char *const kind[] = {"Text box",    "Rectangle", "Rounded box", "Oval",        "Triangle",
                                       "Line",        "Arrow",     "Picture",     "Diamond",     "Pentagon",
                                       "Hexagon",     "Star",      "Table",       "Block arrow", "Chevron",
                                       "Slanted box", "Callout",   "Cross",       "Heart"};
    const char *what = o->type <= OB_HEART ? kind[o->type] : "Object";
    if (o->ph == PH_TITLE) what = "Title";
    if (o->ph == PH_SUBTITLE) what = "Subtitle";
    if (o->ph == PH_BODY) what = "Body";
    const char *s = "";
    for (int i = 0; i < o->np && !*s; i++)
        s = o->p[i].s;
    int len = 0;
    while (s[len] && s[len] != '\n' && len < 18)
        len++;
    while (len && (s[len] & 0xC0) == 0x80) /* not through the middle of a letter */
        len--;
    snprintf(out, n, len ? "%s: %.*s%s" : "%s", what, len, s, s[len] && s[len] != '\n' ? "..." : "");
}

static void stop_edit(void)
{
    edit_obj = -1;
    mark = -1;
}

static SPara *epara(void)
{
    Obj *o = &CS()->o[edit_obj];
    return &o->p[ep];
}
/* the letter at c as a small (0) or capital (1) one, ASCII and Latin-1; returns its length in bytes */
static int set_case(char *c, int capital)
{
    u8 a = (u8)c[0], b = (u8)c[1];
    if (a == 0xC3 && b >= 0x80 && b <= 0xBE) {
        if (capital && b >= 0xA0 && b != 0xB7) c[1] = b - 0x20;
        if (!capital && b <= 0x9E && b != 0x97) c[1] = b + 0x20;
        return 2;
    }
    if (capital && a >= 'a' && a <= 'z') c[0] = a - 32;
    if (!capital && a >= 'A' && a <= 'Z') c[0] = a + 32;
    return 1;
}

/* Shift+F3: lower -> UPPER -> Title -> lower, on the line being edited or the whole selected box */
static void change_case(void)
{
    Obj *o = edit_obj >= 0 ? &CS()->o[edit_obj] : SO();
    if (!o || !o->np) return;
    int from = edit_obj >= 0 ? ep : 0, to = edit_obj >= 0 ? ep + 1 : o->np;
    int small = 0, big = 0;
    for (int k = from; k < to; k++)
        for (const char *c = o->p[k].s; *c; c++) {
            char t[3] = {c[0], c[1], 0};
            set_case(t, 1);
            small += t[0] != c[0] || (c[1] && t[1] != c[1] && (u8)c[0] == 0xC3);
            t[0] = c[0], t[1] = c[1];
            set_case(t, 0);
            big += t[0] != c[0] || (c[1] && t[1] != c[1] && (u8)c[0] == 0xC3);
        }
    if (!small && !big) return;
    int mode = !big ? 1 : !small ? 2 : 0; /* all small -> capitals, all capitals -> Title, mixed -> small */
    ckpt();
    for (int k = from; k < to; k++) {
        char *s = o->p[k].s;
        for (int i = 0; s[i];) {
            int first = i == 0 || s[i - 1] == ' ' || s[i - 1] == '\t' || s[i - 1] == '\n';
            i += set_case(s + i, mode == 1 || (mode == 2 && first));
        }
    }
    deck_modified = 1;
    want_thumb = 1;
}

static int selecting;       /* the pointer is being dragged over text */
static char *cut_text;      /* what was copied out of a box */
static SPara cut_looks[64]; /* the formatting of each line of it; the words in these are not used */
static int cut_lines;       /* how many of them are known */
static int cut_from_start;  /* the first line was copied from its beginning */

static void start_edit(int i)
{
    Obj *o = &CS()->o[i];
    if (!text_capable(o)) return;
    ckpt();
    edit_obj = i;
    sel = i;
    mark = -1;
    if (!o->np) {
        SPara base;
        fmt_default_para(&base, o->ph);
        if (o->type != OB_TEXT && !o->ph) {
            base.color = 0xFFFFFF;
            base.align = AL_C;
        }
        SPara *p = obj_add_para(o, "");
        if (!p) {
            edit_obj = -1;
            return;
        }
        char *s = p->s;
        *p = base;
        p->s = s;
    }
    ep = o->np - 1;
    eidx = strlen(o->p[ep].s);
}

static void para_del_at(Obj *o, int i);

/* what is picked out, in reading order: line p0 from i0 to line p1 up to i1 */
static int marked_range(int *p0, int *i0, int *p1, int *i1)
{
    if (edit_obj < 0 || mark < 0 || mark_obj != edit_obj) return 0;
    const Obj *o = &CS()->o[edit_obj];
    if (mark_para >= o->np || ep >= o->np) return 0;
    int n = (int)strlen(o->p[mark_para].s), at = mark > n ? n : mark;
    int first = mark_para < ep || (mark_para == ep && at < eidx);
    *p0 = first ? mark_para : ep;
    *i0 = first ? at : eidx;
    *p1 = first ? ep : mark_para;
    *i1 = first ? eidx : at;
    return *p0 != *p1 || *i1 > *i0;
}

static int erase_marked(void)
{
    int p0, i0, p1, i1;
    if (!marked_range(&p0, &i0, &p1, &i1)) return mark = -1, 0;
    Obj *o = &CS()->o[edit_obj];
    if (p0 != p1) ckpt();
    const char *tail = o->p[p1].s + i1;
    char *joined = malloc(i0 + strlen(tail) + 1);
    if (!joined) return mark = -1, 0;
    memcpy(joined, o->p[p0].s, i0);
    strcpy(joined + i0, tail);
    free(o->p[p0].s);
    o->p[p0].s = joined;
    for (int k = p1; k > p0; k--)
        para_del_at(o, k);
    ep = p0;
    eidx = i0;
    mark = -1;
    deck_modified = 1;
    return 1;
}

/* the picked words, with '\r' where one line ends and the next begins */
static char *marked_copy(void)
{
    int p0, i0, p1, i1;
    if (!marked_range(&p0, &i0, &p1, &i1)) return NULL;
    const Obj *o = &CS()->o[edit_obj];
    size_t len = 1;
    for (int k = p0; k <= p1; k++)
        len += strlen(o->p[k].s) + 1;
    char *out = malloc(len), *w = out;
    if (!out) return NULL;
    for (int k = p0; k <= p1; k++) {
        int from = k == p0 ? i0 : 0, to = k == p1 ? i1 : (int)strlen(o->p[k].s);
        if (k > p0) *w++ = '\r';
        memcpy(w, o->p[k].s + from, to - from);
        w += to - from;
    }
    *w = 0;
    return out;
}

static void ins_str(const char *t)
{
    erase_marked(); /* what is picked out gives way */
    SPara *p = epara();
    int n = strlen(p->s), m = strlen(t);
    char *ns = realloc(p->s, n + m + 1);
    if (!ns) return;
    memmove(ns + eidx + m, ns + eidx, n - eidx + 1);
    memcpy(ns + eidx, t, m);
    p->s = ns;
    eidx += m;
    deck_modified = 1;
}
static int autocorrect = 1;

/* the curled form of a typed quote, by what is before it */
static const char *curled(char c, const char *s, int at)
{
    int open = !at || strchr(" \t\n([{", s[at - 1]) != NULL;
    return c == '"' ? (open ? "\xe2\x80\x9c" : "\xe2\x80\x9d") : (open ? "\xe2\x80\x98" : "\xe2\x80\x99");
}

/* a space or mark has just been typed before byte *at of s, which holds cap bytes: mend the word before it, if it is
 * one of the usual slips, and give a sentence its capital */
static void fix_text(char *s, int cap, int *at)
{
    int end = *at - 1, start = end, len = strlen(s);
    while (start > 0 && s[start - 1] != ' ' && s[start - 1] != '\n' && s[start - 1] != '\t')
        start--;
    while (start + 3 <= end && (!strncmp(s + start, "\xe2\x80\x9c", 3) || !strncmp(s + start, "\xe2\x80\x98", 3)))
        start += 3; /* a word may follow an opening quote */
    if (start == end) return;
    for (int k = 0; k < (int)(sizeof autofix / sizeof autofix[0]); k++) {
        const char *from = autofix[k][0], *to = autofix[k][1];
        if ((int)strlen(from) != end - start || strncasecmp(s + start, from, end - start)) continue;
        if (isupper((unsigned char)s[start]) && !strcasecmp(from, to)) continue; /* MONDAY stays */
        char fixed[48];
        int m = 0, capital = isupper((unsigned char)s[start]);
        for (; *to && m < (int)sizeof fixed - 4; to++) {
            if (*to == '\'') { /* curled, like a typed one */
                memcpy(fixed + m, "\xe2\x80\x99", 3);
                m += 3;
            } else
                fixed[m++] = *to;
        }
        if (capital) fixed[0] = toupper((unsigned char)fixed[0]);
        if (len - (end - start) + m >= cap) return;
        memmove(s + start + m, s + end, len - end + 1);
        memcpy(s + start, fixed, m);
        *at += m - (end - start);
        break;
    }
    int before = start;
    while (before > 0 && s[before - 1] == ' ')
        before--;
    if ((!before || strchr("\t\n.!?", s[before - 1])) && s[*at - 1] != '(' && s[start] >= 'a' && s[start] <= 'z')
        s[start] -= 32;
}

static void auto_fix(void)
{
    SPara *p = epara();
    int cap = strlen(p->s) + 64;
    char *s = realloc(p->s, cap);
    if (!s) return;
    p->s = s;
    fix_text(s, cap, &eidx);
}

/* a typed quote, curled to open or to close */
static void ins_typed(char c)
{
    if (autocorrect && (c == '"' || c == '\'')) {
        erase_marked();
        ins_str(curled(c, epara()->s, eidx));
    } else {
        char s[2] = {c, 0};
        ins_str(s);
    }
}

static void split_para(void)
{
    Obj *o = &CS()->o[edit_obj];
    SPara *cp = &o->p[ep];
    char *rest = strdup(cp->s + eidx);
    if (!rest) return;
    SPara *np = obj_add_para(o, "");
    if (!np) {
        free(rest);
        return;
    }
    o->p[ep].s[eidx] = 0;
    free(np->s);
    /* obj_add_para appended at end; shift into place */
    SPara tmp = o->p[o->np - 1];
    memmove(&o->p[ep + 2], &o->p[ep + 1], (o->np - ep - 2) * sizeof(SPara));
    o->p[ep + 1] = o->p[ep];
    o->p[ep + 1].s = rest;
    (void)tmp;
    ep++;
    eidx = 0;
    deck_modified = 1;
}
static void para_del_at(Obj *o, int i)
{
    free(o->p[i].s);
    memmove(&o->p[i], &o->p[i + 1], (o->np - i - 1) * sizeof(SPara));
    o->np--;
}
/* the start of this or the previous word, and of the next one */
static int word_left(const char *t, int i)
{
    while (i > 0 && t[i - 1] == ' ')
        i--;
    while (i > 0 && t[i - 1] != ' ')
        i--;
    return i;
}

static int word_right(const char *t, int i)
{
    while (t[i] && t[i] != ' ')
        i++;
    while (t[i] == ' ')
        i++;
    return i;
}

static void backspace(void)
{
    Obj *o = &CS()->o[edit_obj];
    SPara *p = &o->p[ep];
    int n = strlen(p->s);
    if (eidx > 0) {
        int from = char_left(p->s, eidx);
        memmove(p->s + from, p->s + eidx, n - eidx + 1);
        eidx = from;
        deck_modified = 1;
    } else if (ep > 0) {
        SPara *pr = &o->p[ep - 1];
        int pl = strlen(pr->s);
        char *ns = realloc(pr->s, pl + n + 1);
        if (!ns) return;
        memcpy(ns + pl, p->s, n + 1);
        pr->s = ns;
        para_del_at(o, ep);
        ep--;
        eidx = pl;
        deck_modified = 1;
    }
}
static void del_fwd(void)
{
    Obj *o = &CS()->o[edit_obj];
    SPara *p = &o->p[ep];
    int n = strlen(p->s);
    if (eidx < n) {
        int to = char_right(p->s, eidx);
        memmove(p->s + eidx, p->s + to, n - to + 1);
        deck_modified = 1;
    } else if (ep + 1 < o->np) {
        SPara *nx = &o->p[ep + 1];
        int nl = strlen(nx->s);
        char *ns = realloc(p->s, n + nl + 1);
        if (!ns) return;
        memcpy(ns + n, nx->s, nl + 1);
        p->s = ns;
        para_del_at(o, ep + 1);
        deck_modified = 1;
    }
}
static void caret_move_vert(int dir)
{
    Obj *o = &CS()->o[edit_obj];
    float x, y, h;
    if (!obj_caret_pos(o, ep, eidx, &x, &y, &h)) return;
    float ny = dir < 0 ? y - h * 0.5f : y + h * 1.5f;
    int np_, ni;
    if (ny < 0 || !obj_hit_text(o, x, ny, &np_, &ni)) return;
    ep = np_;
    eidx = ni;
}

static void edit_key(const input_key_event *ev)
{
    Obj *o = &CS()->o[edit_obj];
    if ((ev->mods & INPUT_MOD_CTRL) && o->p[ep].s) { /* by whole words */
        char *t = o->p[ep].s;
        int n = (int)strlen(t);
        if (ev->code == 0x2A && eidx > 0) {
            int from = word_left(t, eidx);
            memmove(t + from, t + eidx, n - eidx + 1);
            eidx = from;
            deck_modified = 1;
            return;
        }
        if (ev->code == 0x4C && eidx < n) {
            int to = word_right(t, eidx);
            memmove(t + eidx, t + to, n - to + 1);
            deck_modified = 1;
            return;
        }
        if (ev->code == 0x50 && eidx > 0) {
            eidx = word_left(t, eidx);
            return;
        }
        if (ev->code == 0x4F && eidx < n) {
            eidx = word_right(t, eidx);
            return;
        }
    }
    switch (ev->code) {
    case 0x29:
        stop_edit();
        return;
    case 0x28:
    case 0x58:
        split_para();
        return;
    case 0x2A:
        backspace();
        return;
    case 0x4C:
        del_fwd();
        return;
    case 0x50:
        if (eidx > 0)
            eidx = char_left(o->p[ep].s, eidx);
        else if (ep > 0) {
            ep--;
            eidx = strlen(o->p[ep].s);
        }
        return;
    case 0x4F:
        if (eidx < (int)strlen(o->p[ep].s))
            eidx = char_right(o->p[ep].s, eidx);
        else if (ep + 1 < o->np) {
            ep++;
            eidx = 0;
        }
        return;
    case 0x52:
        caret_move_vert(-1);
        return;
    case 0x51:
        caret_move_vert(1);
        return;
    case 0x4A:
        eidx = 0;
        return;
    case 0x4D:
        eidx = strlen(o->p[ep].s);
        return;
    }
    if (ev->ch >= 32 && ev->ch < 127 && !(ev->mods & (INPUT_MOD_CTRL | INPUT_MOD_ALT | INPUT_MOD_GUI))) {
        ins_typed(ev->ch);
        if (autocorrect && strchr(" .,!?:;", ev->ch)) auto_fix();
    }
}

/* copied words go back in, starting a new line wherever one was copied */
static void paste_text(const char *t)
{
    erase_marked();
    int at_start = !eidx;
    for (int k = 0;; k++) {
        size_t n = strcspn(t, "\r");
        char *line = strndup(t, n);
        if (!line) return;
        ins_str(line);
        free(line);
        if (!t[n]) return;
        split_para();
        /* a whole line brings its looks with it, as its end was copied too */
        if (k < cut_lines && (k ? 1 : cut_from_start && at_start) && ep > 0) {
            Obj *o = &CS()->o[edit_obj];
            SPara *d = &o->p[ep - 1], was = *d;
            *d = cut_looks[k];
            d->s = was.s;
        }
        t += n + 1;
    }
}

/* the keys that pick text out, and those that act on what is picked; 1 when the key is used up */
static int mark_key(const input_key_event *ev)
{
    int ctrl = ev->mods & INPUT_MOD_CTRL, shift = ev->mods & INPUT_MOD_SHIFT;
    Obj *o = &CS()->o[edit_obj];
    if (ep >= o->np) return 0;
    char *t = o->p[ep].s;
    int n = (int)strlen(t), p0, i0, p1, i1;
    int moves = ev->code >= 0x4F && ev->code <= 0x52;
    moves = moves || ev->code == 0x4A || ev->code == 0x4D;
    if (shift && moves) {
        if (mark < 0 || mark_obj != edit_obj) mark = eidx, mark_obj = edit_obj, mark_para = ep;
        if (ev->code == 0x50) {
            if (eidx > 0)
                eidx = ctrl ? word_left(t, eidx) : char_left(t, eidx);
            else if (ep > 0)
                eidx = (int)strlen(o->p[--ep].s);
        }
        if (ev->code == 0x4F) {
            if (eidx < n)
                eidx = ctrl ? word_right(t, eidx) : char_right(t, eidx);
            else if (ep + 1 < o->np)
                ep++, eidx = 0;
        }
        if (ev->code == 0x52) caret_move_vert(-1);
        if (ev->code == 0x51) caret_move_vert(1);
        if (ev->code == 0x4A) eidx = 0;
        if (ev->code == 0x4D) eidx = n;
        return 1;
    }
    char c = ev->ch >= 'A' && ev->ch <= 'Z' ? ev->ch + 32 : ev->ch;
    if (ctrl && c == 'a') {
        mark = 0, mark_obj = edit_obj, mark_para = 0;
        ep = o->np - 1;
        eidx = (int)strlen(o->p[ep].s);
        return 1;
    }
    if (ctrl && (c == 'c' || c == 'x') && marked_range(&p0, &i0, &p1, &i1)) {
        free(cut_text);
        cut_text = marked_copy();
        cut_from_start = !i0;
        for (cut_lines = 0; cut_lines < 64 && p0 + cut_lines <= p1; cut_lines++)
            cut_looks[cut_lines] = o->p[p0 + cut_lines];
        if (c == 'x') ckpt(), erase_marked();
        return 1;
    }
    if (ctrl && c == 'v' && cut_text) {
        ckpt();
        paste_text(cut_text);
        deck_modified = 1;
        return 1;
    }
    if ((ev->code == 0x2A || ev->code == 0x4C) && erase_marked()) return 1;
    if (ev->code == 0x28 || ev->code == 0x58)
        erase_marked(); /* then the line breaks as usual */
    else if (moves || ev->code == 0x29 || ev->code == 0x2A || ev->code == 0x4C)
        mark = -1;
    return 0;
}

static void on_osk_text(const char *t)
{
    if (osk_slide < 0 || osk_slide >= DK.n || osk_obj < 0 || osk_obj >= DK.s[osk_slide]->n) return;
    ckpt();
    Obj *o = &DK.s[osk_slide]->o[osk_obj];
    if (!o->np && o->type != OB_TEXT && !o->ph) {
        SPara *p = obj_add_para(o, "");
        if (p) {
            p->color = 0xFFFFFF;
            p->align = AL_C;
        }
    }
    int fresh = 1;
    for (int i = 0; i < o->np; i++)
        fresh &= !o->p[i].s[0];
    obj_set_outline(o, t);
    for (int i = 0; fresh && autocorrect && i < o->np; i++) { /* all of it is new: AutoCorrect each word */
        int len = strlen(o->p[i].s), cap = 2 * len + 64;
        char *s = realloc(o->p[i].s, cap);
        if (!s) continue;
        o->p[i].s = s;
        strcpy(s + len, " "); /* so that the last word ends too */
        for (int at = 1; at <= (int)strlen(s); at++)
            if (strchr(" .,!?:;", s[at - 1])) fix_text(s, cap, &at);
        s[strlen(s) - 1] = 0;
    }
}
static void osk_edit(int i)
{
    Obj *o = &CS()->o[i];
    if (!text_capable(o)) return;
    osk_slide = cur;
    osk_obj = i;
    edit_obj = -1;
    char *t = obj_get_outline(o);
    ui_osk("Slide text", t, OSK_FLAG_MULTILINE, 2000, on_osk_text);
    free(t);
}

/* ------------------------------------------------------------ formatting */
typedef void (*ParaFn)(SPara *, int);
static void apply_paras(ParaFn fn, int arg)
{
    if (!SO()) return;
    int saved = 0;
    for (int n = 0; n < CS()->n; n++) {
        Obj *o = &CS()->o[n];
        if (!chosen(n) || !text_capable(o)) continue;
        if (!o->np) {
            SPara base;
            fmt_default_para(&base, o->ph);
            SPara *p = obj_add_para(o, "");
            if (!p) continue;
            char *s = p->s;
            *p = base;
            p->s = s;
        }
        if (!saved) ckpt(), saved = 1; /* one step to undo, however many objects */
        if (edit_obj >= 0)
            fn(&o->p[ep], arg);
        else
            for (int i = 0; i < o->np; i++)
                fn(&o->p[i], arg);
        deck_modified = 1;
    }
}
static SPara *cur_para(void)
{
    Obj *o = SO();
    if (!o || !o->np) return NULL;
    return edit_obj >= 0 ? &o->p[ep] : &o->p[0];
}
static void f_flag(SPara *p, int a)
{
    if (a > 0)
        p->flags |= a;
    else
        p->flags &= ~(-a);
}
static void f_size(SPara *p, int a)
{
    p->size2 = a;
}
/* the lettering goes back to what the box starts with; the words, their bullets and alignment stay */
static void clear_formatting(void)
{
    int saved = 0;
    for (int n = 0; DK.n && n < CS()->n; n++) {
        Obj *o = &CS()->o[n];
        if (!chosen(n) || !text_capable(o) || !o->np) continue;
        if (!saved) ckpt(), saved = 1;
        SPara plain;
        fmt_default_para(&plain, o->ph);
        for (int i = 0; i < o->np; i++) {
            SPara *p = &o->p[i];
            if (edit_obj >= 0 && i != ep) continue;
            p->flags = plain.flags;
            p->font = plain.font;
            p->face = plain.face;
            p->color = plain.color;
            p->size2 = plain.size2;
            p->spread = plain.spread;
        }
        deck_modified = 1;
        want_thumb = 1;
    }
}

static void f_font(SPara *p, int a)
{
    p->font = a;
    p->face = a ? 0 : deck_face("Calibri"); /* named, so that a theme typeface does not take over */
}
static void f_color(SPara *p, int a)
{
    p->color = a;
}
static void f_mark(SPara *p, int a)
{
    p->lit = (u32)a != COLOR_NONE;
    p->hl = p->lit ? (u32)a : 0;
}
static void f_bullet(SPara *p, int a)
{
    p->bullet = a;
}
static void f_align(SPara *p, int a)
{
    p->align = a;
}

static const int sizes[] = {8, 10, 12, 14, 16, 18, 20, 24, 28, 32, 36, 40, 44, 48, 54, 60, 72, 88, 96};
#define NSIZES ((int)(sizeof sizes / sizeof *sizes))
static void f_spread(SPara *p, int a)
{
    p->spread = a;
}
static void toggle_flag(int f)
{
    SPara *p = cur_para();
    if (!p) return;
    apply_paras(f_flag, (p->flags & f) ? -f : f);
}
/* the next size up or down from the one given, in points */
static int step_size(int pt, int dir)
{
    int i = 0;
    if (dir > 0) {
        for (i = 0; i < NSIZES && sizes[i] <= pt; i++)
            ;
        if (i >= NSIZES) i = NSIZES - 1;
    } else {
        for (i = NSIZES - 1; i >= 0 && sizes[i] >= pt; i--)
            ;
        if (i < 0) i = 0;
    }
    return sizes[i];
}

static void f_grow(SPara *p, int dir)
{
    p->size2 = step_size(p->size2 / 2, dir) * 2;
}

static void bump_size(int dir)
{
    SPara *p = cur_para();
    if (!p) return;
    if (grouped()) /* each keeps its own size, one step on */
        apply_paras(f_grow, dir);
    else
        apply_paras(f_size, step_size(p->size2 / 2, dir) * 2);
}

static const u32 palette[10] = {0xFFC000, 0xED7D31, 0xFF0000, 0x70AD47, 0x4472C4,
                                0x7030A0, 0x7F7F7F, 0xD9D9D9, 0x000000, 0xFFFFFF};
static const char *palette_names[10] = {"Gold",   "Orange", "Red",        "Green", "Blue",
                                        "Purple", "Gray",   "Light Gray", "Black", "White"};
static const char *font_names[4] = {"Calibri", "Times New Roman", "Arial", "Cambria"};
static const char *layout_names[7] = {"Title Slide", "Title and Content", "Title Only", "Blank",
                                      "Two Content", "Section Header",    "Comparison"};
static const char *shape_names[] = {
    "Text Box", "Rectangle", "Rounded Rectangle", "Oval",    "Triangle",      "Line",    "Arrow", "Diamond", "Pentagon",
    "Hexagon",  "Star",      "Block Arrow",       "Chevron", "Parallelogram", "Callout", "Cross", "Heart"};
static const int shape_types[] = {OB_TEXT,    OB_RECT,    OB_RRECT,   OB_OVAL, OB_TRI,  OB_LINE,
                                  OB_ARROW,   OB_DIAMOND, OB_PENTA,   OB_HEXA, OB_STAR, OB_BLOCKARROW,
                                  OB_CHEVRON, OB_PARA,    OB_CALLOUT, OB_PLUS, OB_HEART};
static float px_, py_;

static Obj *clips; /* the objects cut or copied */
static int nclip;
static char **clip_urls; /* the web address each goes to, or NULL: another file numbers them differently */
static void obj_copy_to(Obj *dst, const Obj *so)
{
    Obj keep = *so;
    keep.p = NULL;
    keep.np = keep.pcap = 0;
    keep.img = NULL;
    *dst = keep;
    for (int k = 0; k < so->np; k++) {
        SPara *p = obj_add_para(dst, so->p[k].s);
        if (p) {
            char *s = p->s;
            *p = so->p[k];
            p->s = s;
        }
    }
    if (so->img) {
        dst->img = malloc(so->imgn);
        if (dst->img)
            memcpy(dst->img, so->img, so->imgn);
        else
            dst->imgn = 0;
    }
}
static void add_clone(const Obj *so, float dx, float dy)
{
    Obj src = *so;
    Slide *s = CS();
    Obj *o = slide_add(s, src.type, src.x + dx, src.y + dy, src.w, src.h);
    if (!o) return;
    obj_copy_to(o, &src);
    o->x = src.x + dx;
    o->y = src.y + dy;
    if (o->ph) o->ph = PH_NONE;
    if (o->grp) { /* copies made together stay grouped with each other, not with what they came from */
        static u16 from[8], to[8];
        static int known;
        static unsigned when;
        if (when != ui.frame) known = 0, when = ui.frame;
        int k = 0;
        while (k < known && from[k] != o->grp)
            k++;
        if (k == known && known < 8) {
            from[k] = o->grp;
            o->grp = 0;
            to[k] = next_group(s);
            known++;
        }
        o->grp = k < known ? to[k] : 0;
    }
    sel = s->n - 1;
}

static void new_slide(int layout)
{
    ckpt();
    edit_obj = -1;
    if (slide_new_layout(cur + 1, layout)) {
        cur++;
        sel = -1;
        want_thumb = 1;
    }
}
/* Format Painter: one object's fill, outline and lettering, put on the next one clicked */
static int painting;
static Obj brush;
static SPara brush_text;
static int brush_has_text;

static void brush_load(const Obj *o)
{
    brush = *o;
    brush_has_text = 0; /* an empty shape has no lettering to pass on */
    for (int i = 0; i < o->np && !brush_has_text && o->type != OB_TABLE; i++)
        if (o->p[i].s && o->p[i].s[0]) {
            brush_text = o->p[i];
            brush_has_text = 1;
        }
    painting = 1;
    ui_toast("Click another object to format it.");
}

static void brush_paint(Obj *o)
{
    ckpt();
    if (o->type != OB_PIC && o->type != OB_TABLE && brush.type != OB_PIC && brush.type != OB_TABLE) {
        int line = o->type == OB_LINE || o->type == OB_ARROW, from = brush.type == OB_LINE || brush.type == OB_ARROW;
        if (!line && !from) o->fill = brush.fill;
        o->line = brush.line;
        o->linew = brush.linew;
        o->dash = brush.dash;
        o->shadow = brush.shadow;
    }
    if (brush_has_text && o->type != OB_TABLE) {
        for (int i = 0; i < o->np; i++) {
            SPara *p = &o->p[i];
            p->flags = brush_text.flags;
            p->size2 = brush_text.size2;
            p->color = brush_text.color;
            p->font = brush_text.font;
            p->face = brush_text.face;
            p->align = brush_text.align;
        }
        o->valign = brush.valign;
    }
    want_thumb = 1;
}

static int closed_shape(int t)
{
    return t != OB_TEXT && t != OB_LINE && t != OB_ARROW && t != OB_PIC && t != OB_TABLE;
}
static void add_shape(int idx)
{
    int t = shape_types[idx];
    ckpt();
    edit_obj = -1;
    Slide *s = CS();
    float w = t == OB_TEXT                    ? 360
              : t == OB_LINE || t == OB_ARROW ? 240
                                              : 220,
          h = t == OB_TEXT                    ? 70
              : t == OB_LINE || t == OB_ARROW ? 0
                                              : 140;
    Obj *o = slide_add(s, t, (DK.w - w) / 2, (DK.h - h) / 2, w, h);
    if (!o) return;
    sel = s->n - 1;
    if (t == OB_TEXT) {
        SPara *p = obj_add_para(o, "");
        (void)p;
    } else if (t != OB_LINE && t != OB_ARROW) {
        SPara *p = obj_add_para(o, "");
        if (p) {
            p->color = 0xFFFFFF;
            p->align = AL_C;
        }
    }
    if (t == OB_TEXT && INPUT_KeyboardConnected()) start_edit(sel);
}

/* one box of a diagram, with its words; it starts out marked so the whole diagram moves together */
static void diagram_box(int type, float x, float y, float w, float h, const char *text)
{
    Obj *o = slide_add(CS(), type, x, y, w, h);
    if (!o) return;
    o->marked = 1;
    if (!text) return;
    SPara *p = obj_add_para(o, text);
    if (p) p->color = 0xFFFFFF, p->align = AL_C;
}

/* Insert > Diagram: 0 process, 1 hierarchy, 2 list, 3 matrix, 4 pyramid, out of ordinary shapes. Sizes are
   fractions of the slide, so both slide shapes work. A selected box of two or more lines becomes the diagram, its
   lines the labels. */
static void add_diagram(int kind)
{
    static const char *const sample[5][5] = {{"Step 1", "Step 2", "Step 3"},
                                             {"Lead", "One", "Two", "Three"},
                                             {"One", "Two", "Three"},
                                             {"One", "Two", "Three", "Four"},
                                             {"Top", "Middle", "Base"}};
    ckpt();
    edit_obj = -1;
    Slide *s = CS();
    float x = DK.w * 0.08f, y = DK.h * 0.3f, w = DK.w * 0.84f, h = DK.h * 0.55f;
    static char own[9][48];
    const char *label[9];
    int n = 0, most = kind == 3 ? 4 : 8;
    if (sel >= 0 && sel < s->n && s->o[sel].type == OB_TEXT) {
        char *t = obj_get_text(&s->o[sel]);
        for (char *at = t; at && *at && n <= most;) {
            char *end = strchr(at, '\n');
            int len = end ? (int)(end - at) : (int)strlen(at);
            if (len > 47) len = 47;
            while (len > 0 && ((u8)at[len] & 0xC0) == 0x80) /* not through the middle of a character */
                len--;
            if (len > 0) memcpy(own[n], at, len), own[n][len] = 0, label[n] = own[n], n++;
            at = end ? end + 1 : NULL;
        }
        free(t);
    }
    if (n > most) { /* leaving lines out would lose them */
        ui_toast(kind == 3 ? "A matrix takes four lines." : "A diagram takes eight lines.");
        return;
    }
    if (n >= 2)
        slide_del_obj(s, sel);
    else
        for (n = 0; n < 5 && sample[kind][n]; n++)
            label[n] = sample[kind][n];
    for (int i = 0; i < s->n; i++)
        s->o[i].marked = 0;
    int first = s->n;
    if (kind == 0) { /* steps, an arrow between each */
        float gap = w * 0.33f / n, bw = (w - (n - 1) * gap) / n;
        for (int i = 0; i < n; i++) {
            diagram_box(OB_RRECT, x + i * (bw + gap), y + h * 0.3f, bw, h * 0.4f, label[i]);
            if (i < n - 1)
                diagram_box(OB_BLOCKARROW, x + i * (bw + gap) + bw + gap * 0.15f, y + h * 0.42f, gap * 0.7f, h * 0.16f,
                            NULL);
        }
    } else if (kind == 1) { /* the first over the rest */
        int under = n - 1;
        float bw = w * 0.84f / (under < 3 ? 3 : under), gap = under > 1 ? (w - under * bw) / (under - 1) : 0;
        float bh = h * 0.28f, mid = y + h * 0.5f, x0 = under > 1 ? x : x + (w - bw) / 2;
        diagram_box(OB_RRECT, x + (w - bw) / 2, y, bw, bh, label[0]);
        diagram_box(OB_LINE, x + w / 2, y + bh, 0, mid - y - bh, NULL);
        if (under > 1) diagram_box(OB_LINE, x + bw / 2, mid, w - bw, 0, NULL);
        for (int i = 0; i < under; i++) {
            float bx = x0 + i * (bw + gap);
            diagram_box(OB_LINE, bx + bw / 2, mid, 0, y + h - bh - mid, NULL);
            diagram_box(OB_RRECT, bx, y + h - bh, bw, bh, label[i + 1]);
        }
    } else if (kind == 2) { /* bars, one under the other */
        float step = h * 1.04f / (n < 3 ? 3 : n);
        for (int i = 0; i < n; i++)
            diagram_box(OB_RECT, x, y + i * step, w, step * 0.8f, label[i]);
    } else if (kind == 3) { /* two by two */
        float bw = w * 0.38f, bh = h * 0.47f;
        for (int i = 0; i < n; i++)
            diagram_box(OB_RECT, DK.w / 2 - bw - w * 0.01f + (i % 2) * (bw + w * 0.02f), y + (i / 2) * h * 0.53f, bw,
                        bh, label[i]);
    } else { /* layers, widest at the foot */
        float step = h * 1.02f / n;
        for (int i = 0; i < n; i++) {
            float bw = w * (0.3f + (n > 1 ? 0.5f * i / (n - 1) : 0));
            diagram_box(OB_RECT, (DK.w - bw) / 2, y + i * step, bw, step * 0.9f, label[i]);
        }
    }
    if (s->n > first) sel = first;
    want_thumb = 1;
}

/* a click in the show on an object that goes somewhere; 1 when it did */
static int follow_link(float mx, float my)
{
    if (show_over) return 0;
    const Slide *s = DK.s[show_idx];
    float k = fminf(gfx_w() / DK.w, gfx_h() / DK.h);
    float x = (mx - (gfx_w() - DK.w * k) / 2) / k, y = (my - (gfx_h() - DK.h * k) / 2) / k;
    for (int i = s->n - 1; i >= 0; i--) { /* the one on top */
        const Obj *o = &s->o[i];
        float x1 = fminf(o->x, o->x + o->w), y1 = fminf(o->y, o->y + o->h);
        if (!o->link || x < x1 || x > x1 + fabsf(o->w) || y < y1 || y > y1 + fabsf(o->h)) continue;
        int to = show_idx;
        if (o->link == 5) {
            showing = 0;
            return 1;
        }
        if (o->link >= LINK_WEB) { /* the Wii cannot open it, but can say where it goes */
            static char msg[96];
            snprintf(msg, sizeof msg, "%.80s", deck_url(o->link));
            ui_toast(msg);
            return 1;
        }
        if (o->link == 1)
            show_next();
        else {
            if (o->link == 2)
                for (to = show_idx - 1; to >= 0 && DK.s[to]->hidden; to--)
                    ;
            else if (o->link == 3)
                for (to = 0; to < DK.n - 1 && DK.s[to]->hidden; to++)
                    ;
            else
                for (to = DK.n - 1; to > 0 && DK.s[to]->hidden; to--)
                    ;
            if (to >= 0) show_idx = step_slide = to, show_step = 0;
        }
        return 1;
    }
    return 0;
}

/* File > Export PDF: a page for every slide that is in the show, drawn by the same code as the show */
static void pdf_slide(PdfOut *o, int page, void *ud)
{
    const int *which = ud;
    gfx_to_pdf(o);
    slide_render(DK.s[which[page]], 0, 0, 1, 0, NULL, 0, 0);
    gfx_to_pdf(NULL);
    const Slide *s = DK.s[which[page]];
    for (int k = 0; k < s->n; k++)
        if (s->o[k].link >= LINK_WEB)
            pdfw_link(o, s->o[k].x, s->o[k].y, fabsf(s->o[k].w), fabsf(s->o[k].h), deck_url(s->o[k].link));
}

/* a slide drawn onto an upright page, w wide with its top left corner at x, y, and framed */
static void pdf_thumb(PdfOut *o, const Slide *s, float x, float y, float w)
{
    float k = w / DK.w, high = DK.h * k, page_high = o->high;
    PDFW_PUT(o, "q %.4f 0 0 %.4f %.2f %.2f cm\n", k, k, x, page_high - y);
    o->high = 0; /* the slide's own units, measured down from its top */
    gfx_to_pdf(o);
    pdfw_clip(o, 0, 0, DK.w, DK.h);
    slide_render(s, 0, 0, 1, 0, NULL, 0, 0);
    gfx_to_pdf(NULL);
    pdfw_unclip(o);
    o->high = page_high;
    PDFW_PUT(o, "Q\n");
    pdfw_frame(o, x, y, w, high, 0x808080FF);
}

/* Notes pages, on upright A4: the slide above with its speaker notes wrapped below, the rest of long notes on
   pages of their own */
#define NOTE_PT    12.0f
#define NOTE_LEAD  (NOTE_PT * 1.35f)
#define NOTE_PAGES 800
static struct {
    int slide, line; /* which slide's notes, and the first line of them on the page */
} note_page[NOTE_PAGES];

/* where the notes start under the slide, and how many lines fit from a height down */
static float note_top(void)
{
    return 48 + DK.h * (595 - 96) / DK.w + 30;
}

static int note_room(float y)
{
    return (int)((842 - 40 - y) / NOTE_LEAD);
}

/* wraps a slide's notes, writing lines from..from+count at y down when there is a page; returns how many there are */
static int note_lines(PdfOut *o, const char *notes, int from, int count, float y)
{
    char line[600];
    int len = 0, word = 0, lines = 0; /* what is on the line, and where its last word starts */
    float wide = 0, at_word = 0;
    for (const char *p = notes ? notes : ""; *p || len;) {
        const char *start = p;
        u32 cp = *p ? gfx_utf8_next(&p) : 0;
        if (cp && cp != '\n') {
            int n = (int)(p - start);
            if (len + n < (int)sizeof line - 1) memcpy(line + len, start, n), len += n;
            wide += gfx_adv_em(FACE(0, 0, 0), cp) * NOTE_PT;
            if (cp == ' ') word = len, at_word = wide;
            if (wide <= 595 - 96 || cp == ' ') continue;
        }
        int cut = cp && cp != '\n' && word ? word : len; /* a wrapped line ends before its last word */
        if (o && lines >= from && lines < from + count) {
            char kept = line[cut];
            line[cut] = 0;
            pdfw_label(o, line, NOTE_PT, 48, y + (lines - from) * NOTE_LEAD, 0, 0, 0);
            line[cut] = kept;
        }
        lines++;
        memmove(line, line + cut, len - cut);
        len -= cut;
        wide = len ? wide - at_word : 0; /* what is carried over starts the next line */
        word = 0;
    }
    return lines;
}

static void pdf_notes(PdfOut *o, int page, void *ud)
{
    (void)ud;
    const Slide *s = DK.s[note_page[page].slide];
    int from = note_page[page].line;
    if (from) { /* more of the notes, the whole page to themselves */
        note_lines(o, s->notes, from, note_room(60), 60);
        return;
    }
    pdf_thumb(o, s, 48, 48, 595 - 96);
    note_lines(o, s->notes, 0, note_room(note_top()), note_top());
}

/* which pages the notes of these slides come to */
static int note_pages(const int *which, int n)
{
    int pages = 0;
    for (int i = 0; i < n && pages < NOTE_PAGES; i++) {
        int lines = note_lines(NULL, DK.s[which[i]]->notes, 0, 0, 0), at = 0;
        do {
            note_page[pages].slide = which[i];
            note_page[pages++].line = at;
            at += at ? note_room(60) : note_room(note_top());
        } while (at < lines && pages < NOTE_PAGES);
    }
    return pages;
}

/* handouts: six slides to an upright A4 page, numbered */
static void pdf_handout(PdfOut *o, int page, void *ud)
{
    const int *which = ud;
    float w = (595 - 3 * 36) / 2.f, high = DK.h * w / DK.w;
    if (high > 220) w *= 220 / high, high = 220;
    for (int i = 0; i < 6 && which[page * 6 + i] >= 0; i++) {
        float x = i % 2 ? 595 - 36 - w : 36, y = 48 + (i / 2) * 256;
        pdf_thumb(o, DK.s[which[page * 6 + i]], x, y, w);
        char num[12];
        snprintf(num, sizeof num, "%d", which[page * 6 + i] + 1);
        pdfw_label(o, num, 9, x + w / 2, y + high + 16, 1, 0, 0x595959);
    }
}

/* a bookmark for each slide of the PDF, named by its title, or its number when it has none */
static void slide_marks(const int *which, int pages)
{
    static PdfMark marks[500];
    static u32 words[500][80];
    for (int p = 0; p < pages && p < 500; p++) {
        const Slide *s = DK.s[which[p]];
        char *text = NULL, num[24];
        for (int k = 0; k < s->n && !text; k++)
            if (s->o[k].ph == PH_TITLE) {
                text = obj_get_text(&s->o[k]);
                if (text && !text[0]) free(text), text = NULL;
            }
        snprintf(num, sizeof num, "Slide %d", which[p] + 1);
        int n = 0;
        for (const char *t = text ? text : num; *t && n < 80;)
            words[p][n++] = gfx_utf8_next(&t); /* a line break is written as a space */
        free(text);
        marks[p] = (PdfMark){words[p], n, 0, p, DK.h};
    }
    pdfw_outline(marks, pages < 500 ? pages : 500);
}

static int pdf_export(const char *file, int notes)
{
    static int which[506];
    static PdfPic pics[200];
    int pages = 0, npics = 0;
    for (int i = 0; i < DK.n && pages < 500; i++) {
        if (DK.s[i]->hidden) continue;
        which[pages++] = i;
        for (int k = 0; k < DK.s[i]->n && npics < 200; k++) {
            const Obj *o = &DK.s[i]->o[k];
            if (o->type == OB_PIC && o->img) pics[npics++] = (PdfPic){o->img, o->imgn};
        }
    }
    for (int i = pages; i < pages + 6; i++)
        which[i] = -1;
    int reveal = deck_reveal;
    deck_reveal = -1; /* with everything that would appear on a click */
    if (!notes && pages) slide_marks(which, pages);
    int ok = pages && (notes == 2 ? pdfw_save(file, (pages + 5) / 6, 595, 842, pdf_handout, which, pics, npics)
                       : notes    ? pdfw_save(file, note_pages(which, pages), 595, 842, pdf_notes, NULL, pics, npics)
                                  : pdfw_save(file, pages, DK.w, DK.h, pdf_slide, which, pics, npics));
    deck_reveal = reveal;
    return ok;
}

static void start_show(int from_start)
{
    showing = 1;
    rehearsing = 0;
    show_idx = from_start ? 0 : cur;
    show_prev = -1;
    show_num = show_blank = 0;
    pen_on = auto_on = ink_n = marker = 0;
    show_all = 0;
    show_over = 0;
    ink_slide = -1;
    show_t = 0;
    step_slide = -1;
    notes_on = 0;
    show_start = ui.frame;
    edit_obj = -1;
}

/* text put into the box being typed in, or the chosen one */
static void type_in(const char *t)
{
    if (edit_obj < 0 && sel >= 0 && sel < CS()->n && text_capable(&CS()->o[sel])) start_edit(sel);
    if (edit_obj < 0) {
        ui_toast("Click a text box first.");
        return;
    }
    ins_str(t);
    deck_modified = 1;
}

static char outline_names[100][64]; /* the .txt files offered as outlines */

/* slides from a text file, after the current one: each line at the margin starts a slide with that title, the
   indented lines under it become its bullets */
static void insert_outline(const char *name)
{
    enum { MOST = 16 * 1024, SLIDES = 40 };
    char path[300];
    snprintf(path, sizeof path, DOC_DIR "/%s", name);
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char *all = malloc(MOST + 1), *body = malloc(MOST + 1);
    size_t len = all && body ? fread(all, 1, MOST, f) : 0;
    fclose(f);
    int added = 0;
    if (len) {
        all[len] = 0;
        char *line = all + (strncmp(all, "\xEF\xBB\xBF", 3) ? 0 : 3);
        const char *title = NULL;
        int blen = 0, at = cur + 1;
        body[0] = 0;
        while (line || title) {
            char *next = line ? strchr(line, '\n') : NULL;
            int indented = 0;
            if (line) {
                if (next) *next++ = 0;
                char *end = line + strlen(line);
                while (end > line && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t'))
                    *--end = 0;
                while (*line == ' ' || *line == '\t')
                    line++, indented = 1;
                if (!*line) { /* blank */
                    line = next;
                    continue;
                }
                if (indented && title) {
                    blen += snprintf(body + blen, MOST + 1 - blen, "%s%s", blen ? "\n" : "", line);
                    if (blen > MOST) blen = MOST;
                    line = next;
                    continue;
                }
            }
            if (title && added < SLIDES) { /* the slide gathered so far */
                if (!added) ckpt();
                Slide *s = slide_new_layout(at, 1);
                if (!s) break;
                for (int j = 0; j < s->n; j++)
                    obj_set_text(&s->o[j], s->o[j].ph == PH_TITLE ? title : body);
                at++;
                added++;
            }
            title = line;
            blen = 0, body[0] = 0;
            line = next;
        }
    }
    free(all);
    free(body);
    if (!added) {
        ui_toast("Nothing to make slides from.");
        return;
    }
    cur++;
    sel = edit_obj = -1;
    deck_modified = 1;
    want_thumb = 1;
}

/* every slide of another presentation, after the current one */
static void reuse_slides(const char *name)
{
    char from[320];
    static char t[128];
    snprintf(from, sizeof from, DOC_DIR "/%s", name);
    ckpt();
    int was = deck_dropped, added = deck_reuse(from, cur);
    if (!added) {
        ui_toast("No slides could be read from that file.");
        return;
    }
    cur++;
    sel = edit_obj = -1;
    deck_modified = 1;
    want_thumb = 1;
    if (deck_dropped > was)
        snprintf(t, sizeof t, "%d slides added. %d item(s) that can't be shown were left out.", added,
                 deck_dropped - was);
    else
        snprintf(t, sizeof t, "%d slide%s added.", added, added == 1 ? "" : "s");
    ui_toast(t);
}

/* titles at the margin and the other text indented under them: what Insert Outline reads back */
static void export_outline(void)
{
    enum { MOST = 64 * 1024 };
    char *out = malloc(MOST);
    if (!out) return;
    int len = 0;
    for (int i = 0; i < DK.n; i++) {
        Slide *s = DK.s[i];
        const Obj *head = NULL;
        for (int j = 0; j < s->n && !head; j++)
            if (s->o[j].ph == PH_TITLE) head = &s->o[j];
        char *title = head ? obj_get_text((Obj *)head) : NULL;
        for (char *q = title; q && *q; q++)
            if (*q == '\n' || *q == '\r') *q = ' ';
        if (title && title[0])
            len += snprintf(out + len, MOST - len, "%s\n", title);
        else
            len += snprintf(out + len, MOST - len, "Slide %d\n", i + 1);
        free(title);
        if (len >= MOST) len = MOST - 1;
        for (int j = 0; j < s->n; j++) {
            if (&s->o[j] == head || s->o[j].type == OB_TABLE) continue;
            char *text = obj_get_text(&s->o[j]);
            for (char *line = text; line && *line;) {
                char *next = strchr(line, '\n');
                if (next) *next++ = 0;
                if (*line) len += snprintf(out + len, MOST - len, "  %s\n", line);
                if (len >= MOST) len = MOST - 1;
                line = next;
            }
            free(text);
        }
    }
    const char *base = path[0] ? strrchr(path, '/') : NULL;
    base = base ? base + 1 : "Presentation1";
    const char *dot = strrchr(base, '.');
    char to[300];
    snprintf(to, sizeof to, DOC_DIR "/%.*s outline.txt", (int)(dot ? dot - base : (long)strlen(base)), base);
    mkdir(DOC_DIR, 0777);
    ui_toast(file_save(to, out, len) ? "Outline saved in the /WiiPoint folder." : "Could not save the outline.");
    free(out);
}

/* side 0 to 3 is left, top, right, bottom as the picture is shown, and takes a twentieth more off it; 4 puts it all
   back. The box follows, so what stays does not stretch. */
static void crop_picture(Obj *o, int side)
{
    int d[4]; /* the file counts the sides before the picture is turned */
    for (int i = 0; i < 4; i++)
        d[i] = o->crop[(i - o->turn + 4) & 3];
    float wide = 1 - (d[0] + d[2]) / 100000.0f, high = 1 - (d[1] + d[3]) / 100000.0f;
    if (wide <= 0.05f || high <= 0.05f) wide = high = 1;
    float fw = o->w / wide, fh = o->h / high; /* the box the whole picture would fill */
    float x0 = o->x - d[0] / 100000.0f * fw, y0 = o->y - d[1] / 100000.0f * fh;
    if (side == 4) {
        if (!(d[0] || d[1] || d[2] || d[3])) return;
    } else if ((side & 1 ? high : wide) < 0.15f) {
        ui_toast("That is as far as it crops.");
        return;
    }
    ckpt();
    if (side == 4)
        d[0] = d[1] = d[2] = d[3] = 0;
    else
        d[side] += 5000;
    for (int i = 0; i < 4; i++)
        o->crop[(i - o->turn + 4) & 3] = d[i];
    o->x = x0 + d[0] / 100000.0f * fw, o->y = y0 + d[1] / 100000.0f * fh;
    o->w = fw * (1 - (d[0] + d[2]) / 100000.0f), o->h = fh * (1 - (d[1] + d[3]) / 100000.0f);
    deck_modified = 1;
    want_thumb = 1;
}

static void do_cmd(int cmd, int arg)
{
    Obj *o = SO();
    switch (cmd) {
    case CMD_BOLD:
        toggle_flag(F_B);
        break;
    case CMD_ITALIC:
        toggle_flag(F_I);
        break;
    case CMD_UL:
        toggle_flag(F_U);
        break;
    case CMD_STRIKE:
        toggle_flag(F_S);
        break;
    case CMD_SPACING: {
        const SPara *cp = cur_para();
        if (cp) apply_paras(f_spread, !cp->spread ? 12 : cp->spread < 15 ? 15 : cp->spread < 20 ? 20 : 0);
        break;
    }
    case CMD_VALIGN: {
        Obj *t = SO();
        if (t && text_capable(t)) {
            ckpt();
            int to = (t->valign + 1) % 3;
            for (int i = 0; i < CS()->n; i++)
                if (chosen(i) && text_capable(&CS()->o[i])) CS()->o[i].valign = to;
            deck_modified = 1;
        }
        break;
    }
    case CMD_SIZE:
        bump_size(arg);
        break;
    case CMD_FONTMENU:
        ui_popup_open(px_, py_);
        for (int i = 0; i < 4; i++)
            ui_popup_add(font_names[i], CMD_FONT, i, 0xFFFFFFFF, 0);
        break;
    case CMD_FONT:
        apply_paras(f_font, arg);
        break;
    case CMD_COLORMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Automatic", CMD_COLOR, COLOR_AUTO, THEMES[DK.theme].text, 0);
        for (int i = 0; i < 10; i++)
            ui_popup_add(palette_names[i], CMD_COLOR, palette[i], palette[i], 0);
        ui_popup_add("Highlight yellow", CMD_MARK, 0xFFFF00, 0xFFFF00, 0);
        ui_popup_add("Highlight green", CMD_MARK, 0x00FF00, 0x00FF00, 0);
        ui_popup_add("No highlight", CMD_MARK, COLOR_NONE, 0xFFFFFFFF, 0);
        break;
    case CMD_MARK:
        apply_paras(f_mark, arg);
        break;
    case CMD_COLOR:
        apply_paras(f_color, arg);
        break;
    case CMD_BULLET: {
        SPara *p = cur_para();
        if (p) apply_paras(f_bullet, (p->bullet + 1) % 3); /* bullets, numbers, neither */
        break;
    }
    case CMD_ALIGN:
        apply_paras(f_align, arg);
        break;
    case CMD_FILLMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("No Fill", CMD_FILL, COLOR_NONE, 0xFFFFFFFF, 0);
        ui_popup_add("Theme Accent", CMD_FILL, COLOR_ACCENT, THEMES[DK.theme].accent[0], 0);
        for (int i = 0; i < 10; i++)
            ui_popup_add(palette_names[i], CMD_FILL, palette[i], palette[i], 0);
        ui_popup_add("Shade downwards", CMD_SHADE, 2, 0xFFFFFFFF, 0);
        ui_popup_add("Shade across", CMD_SHADE, 1, 0xFFFFFFFF, 0);
        break;
    case CMD_SHADE: /* from the colour it has to white, down or across */
        if (o) {
            int done = 0;
            ckpt();
            for (int i = 0; i < CS()->n; i++) {
                Obj *t = &CS()->o[i];
                if (!chosen(i) || t->type == OB_LINE || t->type == OB_ARROW || t->type == OB_PIC || t->type == OB_TABLE)
                    continue;
                if (t->fill == COLOR_NONE) t->fill = COLOR_ACCENT;
                t->paint = SHADE_OWN, t->paint_for = t->fill;
                t->shade_way = (u8)arg, t->shade_to = 0xFFFFFF;
                t->clear = 0;
                done = 1;
            }
            if (done)
                deck_modified = 1;
            else
                ui_toast("Choose a shape or text box to shade.");
        }
        break;
    case CMD_FILL:
        if (o) {
            ckpt();
            for (int i = 0; i < CS()->n; i++) {
                Obj *t = &CS()->o[i];
                if (t == table_sel() && tcell < t->np) { /* in a table it is the cell being worked in */
                    t->p[tcell].filled = arg != COLOR_NONE;
                    t->p[tcell].cfill = arg;
                } else if (chosen(i) && t->type != OB_LINE && t->type != OB_ARROW && t->type != OB_PIC)
                    t->fill = arg, t->paint = 0, t->shade_way = 0; /* a plain colour again */
            }
            deck_modified = 1;
        }
        break;
    case CMD_LINEMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("No Outline", CMD_LINE, COLOR_NONE, 0xFFFFFFFF, 0);
        ui_popup_add("Theme Accent", CMD_LINE, COLOR_ACCENT, THEMES[DK.theme].accent[0], 0);
        for (int i = 0; i < 10; i++)
            ui_popup_add(palette_names[i], CMD_LINE, palette[i], palette[i], 0);
        ui_popup_add("Solid line", CMD_DASH, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Dashed line", CMD_DASH, 1, 0xFFFFFFFF, 0);
        ui_popup_add("Dotted line", CMD_DASH, 2, 0xFFFFFFFF, 0);
        break;
    case CMD_DASH:
        if (o) {
            ckpt();
            for (int i = 0; i < CS()->n; i++) {
                Obj *t = &CS()->o[i];
                if (!chosen(i) || t->type == OB_PIC || t->type == OB_TABLE) continue;
                t->dash = arg;
                if (t->line == COLOR_NONE) t->line = COLOR_ACCENT; /* so there is something to see */
                if (t->linew < 1) t->linew = 1.5f;
                deck_modified = 1;
            }
            want_thumb = 1;
        }
        break;
    case CMD_LINE:
        if (o) {
            ckpt();
            for (int i = 0; i < CS()->n; i++) {
                Obj *t = &CS()->o[i];
                if (!chosen(i) || t->type == OB_PIC) continue;
                t->line = arg;
                if (arg != COLOR_NONE && t->linew < 1) t->linew = 1.5f;
            }
            deck_modified = 1;
        }
        break;
    case CMD_FLIP:
        if (o && o->type != OB_PIC && o->type != OB_TABLE) {
            ckpt();
            if (o->type == OB_LINE || o->type == OB_ARROW) { /* a line runs the other way */
                if (arg == 1)
                    o->x += o->w, o->w = -o->w;
                else
                    o->y += o->h, o->h = -o->h;
            } else
                o->flip ^= arg;
        }
        break;
    case CMD_ROTATE:
        if (o && o->type != OB_PIC && o->type != OB_TABLE && o->type != OB_LINE && o->type != OB_ARROW) {
            ckpt();
            o->rot = arg ? (o->rot + arg * 900000 + 21600000) % 21600000 : 0;
            deck_modified = 1;
            want_thumb = 1;
        }
        break;
    case CMD_SHADOW:
        if (o && o->type != OB_PIC && o->type != OB_LINE && o->type != OB_TABLE) {
            ckpt();
            int on = !o->shadow;
            for (int i = 0; i < CS()->n; i++) {
                Obj *t = &CS()->o[i];
                if (chosen(i) && t->type != OB_PIC && t->type != OB_LINE && t->type != OB_TABLE) t->shadow = on;
            }
            deck_modified = 1;
            if (on && o->fill == COLOR_NONE) ui_toast("A shadow shows once the shape has a fill.");
        }
        break;
    case CMD_LINEW:
        if (o && o->type != OB_PIC) {
            ckpt();
            float to = fminf(fmaxf(o->linew + arg, 0.5f), 24);
            for (int i = 0; i < CS()->n; i++) {
                Obj *t = &CS()->o[i];
                if (!chosen(i) || t->type == OB_PIC) continue;
                t->linew = to;
                if (t->line == COLOR_NONE) t->line = COLOR_ACCENT;
            }
            deck_modified = 1;
        }
        break;
    case CMD_FRONT:
        if (o) {
            ckpt();
            slide_to_front(CS(), sel);
            sel = CS()->n - 1;
            edit_obj = -1;
        }
        break;
    case CMD_BACK:
        if (o) {
            ckpt();
            slide_to_back(CS(), sel);
            sel = 0;
            edit_obj = -1;
        }
        break;
    case CMD_STEP:
        if (o && sel + arg >= 0 && sel + arg < CS()->n) {
            ckpt();
            Obj t = CS()->o[sel];
            CS()->o[sel] = CS()->o[sel + arg];
            CS()->o[sel + arg] = t;
            sel += arg;
            edit_obj = -1;
        }
        break;
    case CMD_BRINGMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Bring to Front", CMD_FRONT, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Bring Forward", CMD_STEP, 1, 0xFFFFFFFF, 0);
        break;
    case CMD_SENDMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Send to Back", CMD_BACK, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Send Backward", CMD_STEP, -1, 0xFFFFFFFF, 0);
        break;
    case CMD_NEWMENU:
        ui_popup_open(px_, py_);
        for (int i = 0; i < 7; i++)
            ui_popup_add(layout_names[i], CMD_NEWSLIDE, i, 0xFFFFFFFF, 0);
        ui_popup_add("Section starts here...", CMD_SECTION, 0, 0xFFFFFFFF, 0);
        if (CS()->section[0]) ui_popup_add("Remove section break", CMD_SECTION, 1, 0xFFFFFFFF, 0);
        break;
    case CMD_SECTION:
        if (!arg)
            ui_osk("Name of the section", CS()->section, 0, sizeof CS()->section - 1, on_osk_section);
        else {
            ckpt();
            CS()->section[0] = 0;
            deck_modified = 1;
        }
        break;
    case CMD_LAYOUTMENU:
        ui_popup_open(px_, py_);
        for (int i = 0; i < 7; i++)
            ui_popup_add(layout_names[i], CMD_SETLAYOUT, i, 0xFFFFFFFF, 0);
        ui_popup_add("Reset slide", CMD_RESETSLIDE, 0, 0xFFFFFFFF, 0);
        break;
    case CMD_RESETSLIDE:
        ckpt();
        stop_edit();
        group_clear();
        sel = -1;
        if (slide_reset(cur))
            deck_modified = 1, want_thumb = 1;
        else
            ui_toast("This slide has no placeholders to reset.");
        break;
    case CMD_SETLAYOUT:
        ckpt();
        edit_obj = -1;
        group_clear();
        sel = -1;
        if (slide_set_layout(cur, arg)) want_thumb = 1;
        break;
    case CMD_NEWSLIDE:
        new_slide(arg);
        break;
    case CMD_OUTLINEMENU: {
        DIR *d = opendir(DOC_DIR);
        int n = 0;
        struct dirent *e;
        while (d && n < 100 && (e = readdir(d))) {
            const char *dot = strrchr(e->d_name, '.');
            if (e->d_name[0] != '.' && dot && (!strcasecmp(dot, ".txt") || !strcasecmp(dot, ".pptx")))
                snprintf(outline_names[n++], 64, "%s", e->d_name);
        }
        if (d) closedir(d);
        qsort(outline_names, n, 64,
              (int (*)(const void *, const void *))strcasecmp); /* by name, not as the card has them */
        if (!n) {
            ui_toast("Put .txt outlines or .pptx files in the /WiiPoint folder.");
            break;
        }
        ui_popup_open(px_, py_);
        for (int i = 0; i < n; i++)
            ui_popup_add(outline_names[i], CMD_OUTLINE, i, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_OUTLINE:
        if (arg >= 0 && arg < 100) {
            const char *dot = strrchr(outline_names[arg], '.');
            if (dot && !strcasecmp(dot, ".pptx"))
                reuse_slides(outline_names[arg]);
            else
                insert_outline(outline_names[arg]);
        }
        break;
    case CMD_EXPORTOUTLINE:
        export_outline();
        break;
    case CMD_AGENDA: { /* a second slide listing the titles of the ones that follow the first */
        char list[1024];
        int n = 0;
        list[0] = 0;
        for (int i = 1; i < DK.n; i++) {
            if (DK.s[i]->hidden) continue;
            for (int j = 0; j < DK.s[i]->n; j++) {
                Obj *t = &DK.s[i]->o[j];
                if (t->ph != PH_TITLE) continue;
                char *text = obj_get_text(t);
                if (text && text[0] && strcmp(text, "Agenda") && n + strlen(text) + 2 < sizeof list) {
                    for (char *q = text; *q; q++)
                        if (*q == '\n' || *q == '\r') *q = ' ';
                    n += snprintf(list + n, sizeof list - n, "%s%s", n ? "\n" : "", text);
                }
                free(text);
                break;
            }
        }
        if (!n) {
            ui_toast("Give the slides after the first one titles first.");
            break;
        }
        ckpt();
        edit_obj = -1;
        Slide *s = slide_new_layout(1, 1);
        if (!s) break;
        for (int j = 0; j < s->n; j++)
            obj_set_text(&s->o[j], s->o[j].ph == PH_TITLE ? "Agenda" : list);
        cur = 1;
        sel = -1;
        deck_modified = 1;
        want_thumb = 1;
        break;
    }
    case CMD_DUPSLIDE:
        ckpt();
        edit_obj = -1;
        if (slide_dup(cur)) {
            cur++;
            sel = -1;
            want_thumb = 1;
        }
        break;
    case CMD_DELSLIDE:
        if (DK.n > 1) {
            ckpt();
            edit_obj = -1;
            slide_delete(cur);
            if (cur >= DK.n) cur = DK.n - 1;
            sel = -1;
            want_thumb = 1;
        }
        break;
    case CMD_SLIDEUP: /* arg: all the way to the start, or for DOWN the end */
    case CMD_SLIDEDOWN: {
        int to = cmd == CMD_SLIDEUP ? (arg ? 0 : cur - 1) : (arg ? DK.n - 1 : cur + 1);
        if (to >= 0 && to < DK.n && to != cur) {
            ckpt();
            slide_move(cur, to);
            cur = to;
            want_thumb = 1;
        }
        break;
    }
    case CMD_SHAPEMENU:
        ui_popup_open(px_, py_);
        for (int i = 0; i < (int)(sizeof shape_types / sizeof shape_types[0]); i++)
            ui_popup_add(shape_names[i], CMD_SHAPE, i, 0xFFFFFFFF, 0);
        break;
    case CMD_GROUP:
        group_objects();
        break;
    case CMD_UNGROUP:
        if (o && o->grp) {
            ckpt();
            u16 id = o->grp;
            for (int i = 0; i < CS()->n; i++)
                if (CS()->o[i].grp == id) CS()->o[i].grp = 0, CS()->o[i].marked = 1;
        }
        break;
    case CMD_PAINTER:
        if (painting)
            painting = 0;
        else if (o)
            brush_load(o);
        break;
    case CMD_RESHAPEMENU:
        ui_popup_open(px_, py_);
        for (int i = 1; i < (int)(sizeof shape_types / sizeof shape_types[0]); i++)
            if (closed_shape(shape_types[i])) ui_popup_add(shape_names[i], CMD_RESHAPE, i, 0xFFFFFFFF, 0);
        break;
    case CMD_RESHAPE: { /* another outline; the colours, text and place stay */
        int any = 0;
        for (int i = 0; i < CS()->n; i++)
            any |= chosen(i) && closed_shape(CS()->o[i].type);
        if (!any) break;
        ckpt();
        for (int i = 0; i < CS()->n; i++)
            if (chosen(i) && closed_shape(CS()->o[i].type)) CS()->o[i].type = shape_types[arg];
        want_thumb = 1;
        break;
    }
    case CMD_DIAGRAMMENU: {
        static const char *const kind[5] = {"Process", "Hierarchy", "List", "Matrix", "Pyramid"};
        ui_popup_open(px_, py_);
        for (int i = 0; i < 5; i++)
            ui_popup_add(kind[i], CMD_DIAGRAM, i, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_DIAGRAM:
        add_diagram(arg);
        break;
    case CMD_SHAPE:
        add_shape(arg);
        break;
    case CMD_LOOP:
        ckpt();
        DK.loop = !DK.loop;
        deck_modified = 1;
        break;
    case CMD_SLIDESIZE: { /* 960 wide is 16:9, 720 is 4:3; boxes keep their place across the slide, text its size */
        float wide = arg ? 720 : 960;
        if (fabsf(DK.w - wide) < 1 && fabsf(DK.h - 540) < 1) break;
        ckpt();
        float kx = wide / DK.w, ky = 540 / DK.h;
        for (int i = 0; i < DK.n; i++)
            for (int j = 0; j < DK.s[i]->n; j++) {
                Obj *ob = &DK.s[i]->o[j];
                ob->x *= kx, ob->w *= kx;
                ob->y *= ky, ob->h *= ky;
            }
        DK.w = wide, DK.h = 540;
        deck_modified = 1;
        want_thumb = 1;
        break;
    }
    case CMD_THEME:
        ckpt();
        DK.theme = arg;
        deck_modified = 1;
        break;
    case CMD_FOOTER:
        ui_osk("Footer on every slide", DK.footer, 0, sizeof DK.footer - 1, on_osk_footer);
        break;
    case CMD_SNAPGRID:
        snap_grid = !snap_grid;
        break;
    case CMD_DATE:
        ckpt();
        DK.date = !DK.date;
        break;
    case CMD_NUMBERS:
        ckpt();
        DK.numbers = !DK.numbers;
        deck_modified = 1;
        break;
    case CMD_BGMENU:
        ui_popup_open(px_, py_);
        ui_popup_add("Theme Default", CMD_BG, COLOR_NONE, THEMES[DK.theme].bg, 0);
        for (int i = 0; i < 10; i++)
            ui_popup_add(palette_names[i], CMD_BG, palette[i], palette[i], 0);
        ui_popup_add(CS()->fade ? "Gradient fade: on" : "Gradient fade: off", CMD_BGFADE, 0, 0xFFFFFFFF, 0);
        break;
    case CMD_BG:
        ckpt();
        CS()->bg = arg;
        deck_modified = 1;
        break;
    case CMD_BGFADE:
        ckpt();
        CS()->fade = !CS()->fade;
        deck_modified = 1;
        want_thumb = 1;
        break;
    case CMD_TRANS:
        ckpt();
        DK.s[cur]->trans = arg;
        deck_modified = 1;
        break;
    case CMD_SPEED:
        ckpt();
        DK.s[cur]->speed = arg;
        deck_modified = 1;
        break;
    case CMD_AFTERMENU: {
        static const u8 secs[6] = {0, 3, 5, 10, 30, 60};
        static const char *const label[6] = {"On click",         "After 3 seconds",  "After 5 seconds",
                                             "After 10 seconds", "After 30 seconds", "After 60 seconds"};
        ui_popup_open(px_, py_);
        for (int i = 0; i < 6; i++)
            ui_popup_add(label[i], CMD_AFTER, secs[i], 0xFFFFFFFF, 0);
        ui_popup_add("Same for all slides", CMD_AFTERALL, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Rehearse timings", CMD_REHEARSE, 0, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_AFTER:
        ckpt();
        DK.s[cur]->after = arg;
        deck_modified = 1;
        break;
    case CMD_REHEARSE:
        ckpt(); /* one Undo gives the old timings back */
        start_show(1);
        rehearsing = 1;
        break;
    case CMD_AFTERALL:
        ckpt();
        for (int i = 0; i < DK.n; i++)
            DK.s[i]->after = DK.s[cur]->after;
        deck_modified = 1;
        break;
    case CMD_TRANSALL:
        ckpt();
        for (int i = 0; i < DK.n; i++)
            DK.s[i]->trans = DK.s[cur]->trans, DK.s[i]->speed = DK.s[cur]->speed;
        deck_modified = 1;
        ui_toast("Transition applied to every slide.");
        break;
    case CMD_PICMENU:
        npics = ui_scan(DOC_DIR, ".png", ".jpg", pics_list, 100);
        if (!npics) {
            ui_toast("Put .png or .jpg pictures in the /WiiPoint folder.");
            break;
        }
        ui_popup_open(px_, py_);
        for (int i = 0; i < npics; i++)
            ui_popup_add(pics_list[i], CMD_PICTURE, i, 0xFFFFFFFF, 0);
        ui_popup_add("Photo album: a slide each", CMD_ALBUM, 0, 0xFFFFFFFF, 0);
        break;
    case CMD_ALBUM:
        photo_album();
        break;
    case CMD_PICTURE:
        add_picture(arg);
        break;
    case CMD_NOTES:
        if (DK.s[cur]->notes && strlen(DK.s[cur]->notes) >= OSK_MAX_CHARS) /* the keyboard would cut them off */
            ui_toast("These notes are too long to edit here");
        else
            ui_osk("Speaker notes", DK.s[cur]->notes ? DK.s[cur]->notes : "", OSK_FLAG_MULTILINE, OSK_MAX_CHARS,
                   on_osk_notes);
        break;
    case CMD_HIDESLIDE:
        ckpt();
        DK.s[cur]->hidden = !DK.s[cur]->hidden;
        deck_modified = 1;
        break;
    case CMD_ANIM:
        if (o) {
            ckpt();
            o->anim = (o->anim + 1) % 3;
            ui_toast(o->anim == 2   ? "Flies in on a click in the show."
                     : o->anim == 1 ? "Appears on a click in the show."
                                    : "Shown with the slide.");
        } else
            ui_toast("Select an object first.");
        break;
    case CMD_SYMBOLMENU:
        ui_popup_open(px_, py_);
        for (int i = 0; i < NSYMBOLS; i++)
            ui_popup_add(symbol_name[i], CMD_SYMBOL, symbol_cp[i], 0xFFFFFFFF, 0);
        break;
    case CMD_SYMBOL: {
        char t[4];
        symbol_utf8(arg, t);
        type_in(t);
        break;
    }
    case CMD_TABLEMENU: {
        static const char *sizes[4] = {"2 x 2", "3 columns, 4 rows", "4 columns, 5 rows", "6 columns, 6 rows"};
        static const int code[4] = {202, 403, 504, 606};
        static const char *ops[9] = {"Insert row above",     "Insert row below",    "Delete row",
                                     "Insert column left",   "Insert column right", "Delete column",
                                     "Merge with the right", "Merge with below",    "Split merged cell"};
        ui_popup_open(px_, py_);
        if (table_sel())
            for (int i = 0; i < 9; i++)
                ui_popup_add(ops[i], CMD_TABLEOP, i, 0xFFFFFFFF, 0);
        else
            for (int i = 0; i < 4; i++)
                ui_popup_add(sizes[i], CMD_TABLE, code[i], 0xFFFFFFFF, 0);
        break;
    }
    case CMD_TABLE: {
        int rows = arg / 100, cols = arg % 100;
        ckpt();
        stop_edit();
        Obj *t = slide_add(CS(), OB_TABLE, DK.w * 0.1f, DK.h * 0.28f, DK.w * 0.8f, rows * 36.0f);
        if (!t) break;
        t->rows = rows;
        t->cols = cols;
        for (int i = 0; i < rows * cols; i++) {
            SPara *p = obj_add_para(t, "");
            if (p) p->size2 = 36;
        }
        sel = CS()->n - 1;
        tcell = 0;
        deck_modified = 1;
        want_thumb = 1;
        break;
    }
    case CMD_TABLEOP:
        if (table_sel()) {
            ckpt();
            Obj *t = table_sel();
            int r = tcell / t->cols, c = tcell % t->cols;
            if (arg >= 6) {
                if (arg == 8 ? !table_split(t, tcell) : !table_merge(t, tcell, arg == 7))
                    ui_toast(arg == 8 ? "This cell is not a merged one."
                                      : "There is no cell there that would make a rectangle.");
                tcaret_key = -1;
                deck_modified = 1;
                want_thumb = 1;
                break;
            }
            table_change(t, t->rows + (arg < 2) - (arg == 2), t->cols + (arg == 3 || arg == 4) - (arg == 5),
                         r + (arg == 1), c + (arg == 4));
        }
        break;
    case CMD_ALIGNMENU: {
        static const char *where[6] = {"Left edge", "Centre across", "Right edge", "Top", "Centre down", "Bottom"};
        ui_popup_open(px_, py_);
        if (sel >= 0 && sel < CS()->n) {
            for (int i = 0; i < 6; i++)
                ui_popup_add(where[i], CMD_PLACE, i, 0xFFFFFFFF, 0);
            if (grouped()) {
                ui_popup_add("Space out across", CMD_PLACE, 6, 0xFFFFFFFF, 0);
                ui_popup_add("Space out down", CMD_PLACE, 7, 0xFFFFFFFF, 0);
                ui_popup_add("Same width", CMD_PLACE, 8, 0xFFFFFFFF, 0);
                ui_popup_add("Same height", CMD_PLACE, 9, 0xFFFFFFFF, 0);
                ui_popup_add("Group", CMD_GROUP, 0, 0xFFFFFFFF, 0);
                ui_popup_add("Ungroup", CMD_UNGROUP, 0, 0xFFFFFFFF, 0);
            }
        }
        if (sel >= 0 && sel < CS()->n) {
            const Obj *t = &CS()->o[sel];
            if (t->type != OB_LINE && t->type != OB_ARROW && t->type != OB_PIC && t->type != OB_TABLE) {
                ui_popup_add("Rotate right 15 degrees", CMD_ROTATE, 1, 0xFFFFFFFF, 0);
                ui_popup_add("Rotate left 15 degrees", CMD_ROTATE, -1, 0xFFFFFFFF, 0);
                if (t->rot) ui_popup_add("Set upright", CMD_ROTATE, 0, 0xFFFFFFFF, 0);
            }
        }
        ui_popup_add("Pick an object...", CMD_PICKMENU, 0, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_PICKMENU: /* the slide's objects, the one in front first: the way to one that is covered */
        ui_popup_open(px_, py_);
        for (int i = CS()->n - 1; i >= 0 && i >= CS()->n - 19; i--) {
            char label[48];
            object_label(&CS()->o[i], label, sizeof label);
            ui_popup_add(label, CMD_PICKOBJ, i, 0xFFFFFFFF, 0);
        }
        break;
    case CMD_PICKOBJ:
        if (arg >= 0 && arg < CS()->n) {
            stop_edit();
            group_clear();
            sel = arg;
            group_expand();
        }
        break;
    case CMD_PLACE:
        if (o) {
            ckpt();
            o = SO();
            if (arg >= 8) { /* as wide or as high as the one with the handles; lines keep their direction */
                for (int i = 0; i < CS()->n; i++) {
                    Obj *q = &CS()->o[i];
                    if (!chosen(i) || q == o) continue;
                    if (arg == 8)
                        q->w = q->w < 0 ? -fabsf(o->w) : fabsf(o->w);
                    else
                        q->h = q->h < 0 ? -fabsf(o->h) : fabsf(o->h);
                }
            } else if (arg >= 6) {
                if (!space_out(arg == 7)) ui_toast("Select three or more objects first.");
            } else if (grouped())
                line_up(arg);
            else if (arg < 3)
                o->x = arg == 0 ? 0 : arg == 1 ? (DK.w - o->w) / 2 : DK.w - o->w;
            else
                o->y = arg == 3 ? 0 : arg == 4 ? (DK.h - o->h) / 2 : DK.h - o->h;
            deck_modified = 1;
            want_thumb = 1;
        }
        break;
    case CMD_CENTERH:


    case CMD_CENTERV:
        if (o) {
            ckpt();
            float was_x = o->x, was_y = o->y;
            if (cmd == CMD_CENTERH)
                o->x = (DK.w - o->w) / 2;
            else
                o->y = (DK.h - o->h) / 2;
            group_move(o->x - was_x, o->y - was_y); /* a selection keeps its shape */
            deck_modified = 1;
        }
        break;
    case CMD_CLEARFMT:
        clear_formatting();
        break;
    case CMD_EDITMENU:
        ui_popup_open(px_, py_);
        if (SO()) {
            ui_popup_add("Clear formatting", CMD_CLEARFMT, 0, 0xFFFFFFFF, 0);
            ui_popup_add("Cut object", CMD_CUTOBJ, 0, 0xFFFFFFFF, 0);
            ui_popup_add("Copy object", CMD_COPY, 0, 0xFFFFFFFF, 0);
            if (SO()->type == OB_PIC) ui_popup_add("Rotate picture", CMD_TURNPIC, 0, 0xFFFFFFFF, 0);
            if (SO()->type == OB_PIC) ui_popup_add("Crop picture...", CMD_CROPMENU, 0, 0xFFFFFFFF, 0);
            if (SO()->type == OB_PIC) ui_popup_add("Alt text...", CMD_ALTTEXT, 0, 0xFFFFFFFF, 0);
            if (SO()->type != OB_TABLE) ui_popup_add("On click in the show...", CMD_LINKMENU, 0, 0xFFFFFFFF, 0);
        }
        if (nclip) ui_popup_add("Paste", CMD_PASTE, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Find...", CMD_FINDTEXT, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Spelling...", CMD_SPELL, 0, 0xFFFFFFFF, 0);
        ui_popup_add(find_case ? "Match case: on" : "Match case: off", CMD_FINDCASE, 0, 0xFFFFFFFF, 0);
        ui_popup_add(find_whole ? "Whole words: on" : "Whole words: off", CMD_FINDWHOLE, 0, 0xFFFFFFFF, 0);
        ui_popup_add(autocorrect ? "AutoCorrect: on" : "AutoCorrect: off", CMD_AUTOFIX, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Replace...", CMD_REPLMENU, 0, 0xFFFFFFFF, 0);
        ui_popup_add("Slide sorter", CMD_SORTER, 0, 0xFFFFFFFF, 0);
        break;
    case CMD_LINKMENU: {
        static const char *const to[6] = {"Nothing special", "Next slide", "Previous slide",
                                          "First slide",     "Last slide", "End the show"};
        ui_popup_open(px_, py_);
        for (int i = 0; i < 6; i++)
            ui_popup_add(to[i], CMD_LINK, i, 0xFFFFFFFF, 0);
        ui_popup_add("Web address...", CMD_LINKWEB, 0, 0xFFFFFFFF, 0);
        break;
    }
    case CMD_LINKWEB:
        if (o)
            ui_osk("Web address (empty to remove)", SO()->link >= LINK_WEB ? deck_url(SO()->link) : "https://", 0, 511,
                   on_osk_web);
        break;
    case CMD_LINK:
        if (o) {
            ckpt();
            SO()->link = arg;
            deck_modified = 1;
            ui_toast(arg ? "A click on it in the slide show goes there." : "Clicks on it just move on.");
        }
        break;
    case CMD_ALTTEXT:
        if (SO() && SO()->type == OB_PIC)
            ui_osk("What the picture shows, for those who cannot see it", SO()->alt, 0, sizeof SO()->alt - 1,
                   on_osk_alt);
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
        if (o && SO()->type == OB_PIC) crop_picture(SO(), arg);
        break;
    case CMD_TURNPIC:
        if (o && o->type == OB_PIC) {
            ckpt();
            Obj *pic = SO();
            float cx = pic->x + pic->w / 2, cy = pic->y + pic->h / 2, side = pic->w;
            pic->w = pic->h, pic->h = side; /* a quarter turn about its middle */
            pic->x = cx - pic->w / 2, pic->y = cy - pic->h / 2;
            pic->turn = (pic->turn + 1) & 3;
            deck_modified = 1;
            want_thumb = 1;
        }
        break;
    case CMD_CUTOBJ:
        if (o) {
            do_cmd(CMD_COPY, 0);
            do_cmd(CMD_DELOBJ, 0);
        }
        break;
    case CMD_GOTOSLIDE:
        ui_osk("Go to slide number", "", 0, 4, on_osk_gotoslide);
        break;
    case CMD_SORTER:
        stop_edit();
        sorter = !sorter;
        break;
    case CMD_AUTOFIX:
        autocorrect = !autocorrect;
        pref_set_off(DOC_DIR, "autocorrect", !autocorrect);
        break;
    case CMD_FINDWHOLE:
        find_whole = !find_whole;
        ui_toast(find_whole ? "Find now takes whole words only." : "Find takes parts of words too.");
        break;
    case CMD_FINDCASE:
        find_case = !find_case;
        ui_toast(find_case ? "Find now minds capitals." : "Find ignores capitals.");
        break;
    case CMD_SPELL:
        if (!spell_load())
            ui_toast("words.txt is missing from the app's folder.");
        else
            spell_from(cur, sel > 0 ? sel : 0, 0, 0);
        break;
    case CMD_SPELLPICK:
        if (arg >= 0 && arg < 6) spell_pick(arg);
        break;
    case CMD_SPELLSKIP:
        if (arg != 1)
            spell_ignore(spelling.word);
        else if (!spell_add(spelling.word))
            ui_toast("Could not save it; it is accepted until you quit.");
        spell_from(spelling.slide, spelling.obj, spelling.para, spelling.end);
        break;
    case CMD_FINDTEXT:
        ui_osk("Find", find_s, 0, 63, on_osk_find);
        break;
    case CMD_REPLMENU:
        ui_popup_open(220, 140);
        ui_popup_add("Replace all...", CMD_REPLTEXT, 0, 0xFFFFFFFF, 0);
        ui_popup_add("One box at a time...", CMD_REPLONE, 1, 0xFFFFFFFF, 0);
        if (repl_ready) ui_popup_add("Replace in this box (F4)", CMD_REPLONE, 0, 0xFFFFFFFF, 0);
        break;
    case CMD_REPLONE:
        if (arg || !repl_ready)
            ui_osk("Find what", repl_from, 0, 63, on_osk_one);
        else
            replace_here();
        break;
    case CMD_REPLTEXT:
        ui_osk("Find what", "", 0, 63, on_osk_replace);
        break;
    case CMD_HELP:
        help_open = 1;
        help_page = 0;
        help_frame = ui.frame;
        break;
    case CMD_SHOW:
        start_show(arg);
        break;
    case CMD_UNDO:
        do_undo();
        break;
    case CMD_REDO:
        do_redo();
        break;
    case CMD_DELOBJ:
        if (o) {
            ckpt();
            edit_obj = -1;
            if (grouped()) {
                for (int i = CS()->n - 1; i >= 0; i--)
                    if (CS()->o[i].marked) slide_del_obj(CS(), i);
            } else
                slide_del_obj(CS(), sel);
            sel = -1;
        }
        break;
    case CMD_DUPOBJ:
        if (o) {
            ckpt();
            edit_obj = -1;
            if (!grouped()) {
                group_clear();
                add_clone(o, 20, 20);
                break;
            }
            for (int i = 0, n = CS()->n; i < n; i++) { /* the copies become the selection */
                if (!CS()->o[i].marked) continue;
                CS()->o[i].marked = 0;
                add_clone(&CS()->o[i], 20, 20);
                if (CS()->n > n) CS()->o[CS()->n - 1].marked = 1;
            }
        }
        break;
    case CMD_COPY:
        if (o) {
            free(cut_text);
            cut_text = NULL;
            cut_lines = 0;
            Obj *held = calloc(CS()->n, sizeof *held);
            if (!held) break;
            for (int i = 0; i < nclip; i++) {
                obj_free(&clips[i]);
                if (clip_urls) free(clip_urls[i]);
            }
            free(clips);
            free(clip_urls);
            clip_urls = calloc(CS()->n, sizeof *clip_urls);
            clips = held;
            nclip = 0;
            for (int i = 0; i < CS()->n; i++)
                if (chosen(i)) {
                    if (clip_urls && CS()->o[i].link >= LINK_WEB) clip_urls[nclip] = strdup(deck_url(CS()->o[i].link));
                    obj_copy_to(&clips[nclip++], &CS()->o[i]);
                }
            ui_toast("Copied.");
        }
        break;
    case CMD_PASTE:
        if (nclip) {
            ckpt();
            edit_obj = -1;
            group_clear();
            for (int i = 0; i < nclip; i++) { /* several arrive selected together */
                int n = CS()->n;
                clips[i].marked = 0;
                if (clip_urls && clip_urls[i]) clips[i].link = deck_url_add(clip_urls[i]);
                add_clone(&clips[i], 20, 20);
                if (CS()->n > n) CS()->o[n].marked = nclip > 1;
            }
        }
        break;
    case CMD_EDITTEXT:
        if (o) osk_edit(sel);
        break;
    case CMD_SAVE:
        if (path[0])
            save_to(path);
        else
            ui_osk("File name", "Presentation1.pptx", OSK_FLAG_REQUIRE_TEXT, 80, on_osk_name);
        break;
    case CMD_PDFHAND:
        do_cmd(CMD_PDF, 2);
        break;
    case CMD_PDFNOTES:
        do_cmd(CMD_PDF, 1);
        break;
    case CMD_PDF: { /* beside the presentation, under its name */
        static char out[320], msg[96];
        snprintf(out, sizeof out, "%s", path[0] ? path : DOC_DIR "/Presentation.pptx");
        char *dot = strrchr(out, '.');
        if (dot && !strchr(dot, '/')) *dot = 0;
        strncat(out, arg == 2 ? " handouts.pdf" : arg ? " notes.pdf" : ".pdf", sizeof out - strlen(out) - 1);
        mkdir(DOC_DIR, 0777);
        const char *name = strrchr(out, '/');
        snprintf(msg, sizeof msg, "%s %.60s", pdf_export(out, arg) ? "Saved" : "Could not save", name ? name + 1 : out);
        ui_toast(msg);
        break;
    }
    case CMD_SAVEAS:
        ui_osk("File name", path[0] ? ui_base(path) : "Presentation1.pptx", OSK_FLAG_REQUIRE_TEXT, 80, on_osk_name);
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
    case CMD_UPDATE:
        ui_update_check(UPD_OWNER, UPD_REPO, APP_VERSION);
        backstage = 0;
        break;
    case CMD_ABOUT:
        bs_page = 0;
        backstage = 1;
        break;
    }
}

/* ------------------------------------------------------------ ribbon */
static void ribbon_draw(void)
{
    ui_ribbon_bg();
    static RibScroll rib;
    int took;
    float y = TITLE_H + TAB_H + 4, x0;
    float x = 5 - ribscroll_begin(&rib, cur_tab, TITLE_H + TAB_H, RIB_H, ui.mx, ui.my, ui.cursor_on && ui.click, &took);
    if (took) ui_consume();
    SPara *cp = cur_para();
    Obj *so = SO();
    int fl = cp ? cp->flags : 0;
    if (cur_tab == TAB_HOME) {
        x0 = x;
        if (ui_btn(x, y, 60, 54, NULL, 0, 11, 0, 1)) {
            px_ = x;
            py_ = y + 54;
            do_cmd(CMD_NEWMENU, 0);
        }
        gfx_rect(x + 14, y + 6, 32, 22, C_WHITE);
        gfx_frame(x + 14, y + 6, 32, 22, C_ORANGE);
        gfx_rect(x + 27, y + 11, 6, 12, C_ORANGE);
        gfx_rect(x + 24, y + 14, 12, 6, C_ORANGE);
        gfx_text(0, 11, "New Slide", ui_cx(0, 11, "New Slide", x, 60), y + 40, C_TEXT);
        gfx_text(0, 9, "v", x + 28, y + 51, C_TEXT);
        if (ui_btn(x + 62, y, 44, 17, "Copy", 0, 10, 0, 1)) { /* duplicate slide */
            do_cmd(CMD_DUPSLIDE, 0);
        }
        if (ui_btn(x + 62, y + 18, 44, 17, "Delete", 0, 10, 0, DK.n > 1)) do_cmd(CMD_DELSLIDE, 0);
        if (ui_btn(x + 62, y + 36, 21, 17, "^", 0, 10, 0, cur > 0)) do_cmd(CMD_SLIDEUP, 0);
        if (ui_btn(x + 85, y + 36, 21, 17, "v", 0, 10, 0, cur < DK.n - 1)) do_cmd(CMD_SLIDEDOWN, 0);
        x += 110;
        ui_group_label(x0, x - x0, "Slides");
        ui_vsep(x, y, 62);
        x += 4;

        x0 = x;
        if (ui_btn(x, y, 24, 24, "B", FACE(0, 1, 0), 14, fl & F_B, cp != NULL)) do_cmd(CMD_BOLD, 0);
        if (ui_btn(x + 26, y, 24, 24, "I", FACE(0, 0, 1), 14, fl & F_I, cp != NULL)) do_cmd(CMD_ITALIC, 0);
        if (ui_btn(x + 52, y, 24, 24, "U", 0, 14, fl & F_U, cp != NULL)) do_cmd(CMD_UL, 0);
        gfx_line(x + 58, y + 20, x + 69, y + 20, C_TEXT);
        if (ui_btn(x + 78, y, 22, 24, "A-", 0, 11, 0, cp != NULL)) do_cmd(CMD_SIZE, -1);
        if (ui_btn(x + 102, y, 22, 24, "A+", 0, 11, 0, cp != NULL)) do_cmd(CMD_SIZE, 1);
        float y2 = y + 28;
        char sz[16];
        snprintf(sz, sizeof sz, "%d pt", cp ? cp->size2 / 2 : 0);
        if (ui_btn(x + 100, y2, 24, 24, "ab", 0, 12, fl & F_S, cp != NULL)) do_cmd(CMD_STRIKE, 0);
        gfx_line(x + 105, y2 + 12, x + 119, y2 + 12, C_TEXT);
        if (ui_btn(x, y2, 54, 24, cp ? font_names[cp->font] : "Font", 0, 10, 0, cp != NULL)) {
            px_ = x;
            py_ = y2 + 24;
            do_cmd(CMD_FONTMENU, 0);
        }
        if (ui_btn(x + 56, y2, 42, 24, cp ? sz : "-", 0, 10, 0, 0)) {
        }
        if (ui_btn(x + 126, y, 40, 52, NULL, 0, 11, 0, cp != NULL)) {
            px_ = x + 126;
            py_ = y + 52;
            do_cmd(CMD_COLORMENU, 0);
        }
        gfx_text(0, 18, "A", x + 138 - gfx_text_w(0, 18, "A") / 2 + 2, y + 30, C_TEXT);
        gfx_rect(x + 133, y + 35, 18, 4,
                 cp && cp->color != COLOR_AUTO ? ((theme_color(cp->color, 0) << 8) | 255) : RGB(255, 0, 0));
        gfx_text(0, 10, "Color", ui_cx(0, 10, "Color", x + 126, 40), y + 49, C_TEXT);
        x += 170;
        ui_group_label(x0, x - x0, "Font");
        ui_vsep(x, y, 62);
        x += 4;

        x0 = x;
        if (ui_btn(x, y, 26, 24, NULL, 0, 11, cp && cp->bullet, cp != NULL)) do_cmd(CMD_BULLET, 0);
        for (int k = 0; k < 3; k++) {
            if (cp && cp->bullet == 2) {
                static const char *const no[3] = {"1", "2", "3"};
                gfx_text(0, 8, no[k], x + 4, y + 10 + k * 6, C_TEXT);
            } else
                gfx_rect(x + 5, y + 6 + k * 6, 3, 3, C_TEXT);
            gfx_rect(x + 11, y + 7 + k * 6, 10, 2, C_TEXT);
        }
        for (int i = 0; i < 4; i++) { /* left, centre, right, justified */
            float bx = x + 28 + i * 19.5f;
            if (ui_btn(bx, y, 19, 24, NULL, 0, 12, cp && cp->align == i, cp != NULL)) do_cmd(CMD_ALIGN, i);
            for (int k = 0; k < 4; k++) {
                float lw = i == AL_J ? 13 : (k % 2) ? 8 : 13;
                float lx = i == AL_C ? bx + 9.5f - lw / 2 : i == AL_R ? bx + 16 - lw : bx + 3;
                gfx_rect(lx, y + 5 + k * 4, lw, 2, C_TEXT);
            }
        }
        if (ui_btn(x, y + 28, 106, 24, "Edit Text (1)", 0, 10, 0, so && text_capable(so))) do_cmd(CMD_EDITTEXT, 0);
        {
            char sp[8];
            snprintf(sp, sizeof sp, "%.1f", cp && cp->spread ? cp->spread / 10.f : 1.f);
            int tc = so && text_capable(so);
            if (ui_btn(x + 108, y, 46, 24,
                       !tc                    ? "Top"
                       : so->valign == VA_MID ? "Mid"
                       : so->valign == VA_BOT ? "Low"
                                              : "Top",
                       0, 10, 0, tc))
                do_cmd(CMD_VALIGN, 0);
            if (ui_btn(x + 108, y + 28, 46, 24, sp, 0, 10, cp && cp->spread, cp != NULL)) do_cmd(CMD_SPACING, 0);
        }
        x += 156;
        ui_group_label(x0, x - x0, "Paragraph");
        ui_vsep(x, y, 62);
        x += 4;

        x0 = x;
        if (ui_btn(x, y, 54, 18, "Fill v", 0, 11, 0, so != NULL)) {
            px_ = x;
            py_ = y + 18;
            do_cmd(CMD_FILLMENU, 0);
        }
        if (ui_btn(x + 56, y, 62, 18, "Outline v", 0, 10, 0, so != NULL)) {
            px_ = x + 56;
            py_ = y + 18;
            do_cmd(CMD_LINEMENU, 0);
        }
        if (ui_btn(x, y + 19, 24, 18, "-", 0, 13, 0, so != NULL)) do_cmd(CMD_LINEW, -1);
        gfx_text(0, 10, "Weight", x + 28, y + 32, C_TEXT);
        if (ui_btn(x + 80, y + 19, 24, 18, "+", 0, 13, 0, so != NULL)) do_cmd(CMD_LINEW, 1);
        if (ui_btn(x + 122, y, 54, 18, "Shadow", 0, 10, so && so->shadow, so != NULL)) do_cmd(CMD_SHADOW, 0);
        if (ui_btn(x, y + 38, 62, 18, "Reshape v", 0, 10, 0, so && closed_shape(so->type))) {
            px_ = x;
            py_ = y + 56;
            do_cmd(CMD_RESHAPEMENU, 0);
        }
        if (ui_btn(x + 64, y + 38, 54, 18, "Painter", 0, 10, painting, so != NULL)) do_cmd(CMD_PAINTER, 0);
        x += 180;
        ui_group_label(x0, x - x0, "Drawing");
        ui_vsep(x, y, 62);
        x += 4;

        x0 = x;
        if (ui_btn(x, y, 66, 24, "Bring v", 0, 10, 0, so != NULL)) {
            px_ = x;
            py_ = y + 24;
            do_cmd(CMD_BRINGMENU, 0);
        }
        if (ui_btn(x, y + 28, 66, 24, "Send v", 0, 10, 0, so != NULL)) {
            px_ = x;
            py_ = y + 52;
            do_cmd(CMD_SENDMENU, 0);
        }
        if (ui_btn(x + 68, y, 46, 24, "Dup", 0, 10, 0, so != NULL)) do_cmd(CMD_DUPOBJ, 0);
        if (ui_btn(x + 68, y + 28, 46, 24, "Del", 0, 10, 0, so != NULL)) do_cmd(CMD_DELOBJ, 0);
        if (ui_btn(x + 116, y + 19, 50, 18, "Flip H", 0, 10, so && so->flip & 1, so != NULL)) do_cmd(CMD_FLIP, 1);
        if (ui_btn(x + 116, y + 38, 50, 18, "Flip V", 0, 10, so && so->flip & 2, so != NULL)) do_cmd(CMD_FLIP, 2);
        if (ui_btn(x + 116, y, 50, 18, "Align v", 0, 10, 0, DK.n && CS()->n)) {
            px_ = x + 80;
            py_ = y + 52;
            do_cmd(CMD_ALIGNMENU, 0);
        }
        x += 170;
        ui_group_label(x0, x - x0, "Arrange");
    } else if (cur_tab == TAB_INSERT) {
        x0 = x;
        for (int i = 0; i < 7; i++) {
            float bx = x + i * 52;
            if (ui_btn(bx, y, 50, 52, NULL, 0, 10, 0, 1)) do_cmd(CMD_SHAPE, i);
            float cx = bx + 25, cy = y + 20;
            u32 c = RGB(68, 114, 196);
            switch (i) {
            case 0:
                gfx_frame(cx - 14, cy - 10, 28, 20, C_TEXT);
                gfx_text(0, 14, "A", cx - 4, cy + 6, C_TEXT);
                break;
            case 1:
                gfx_rect(cx - 14, cy - 10, 28, 20, c);
                break;
            case 2:
                gfx_rect(cx - 14, cy - 8, 28, 16, c);
                gfx_rect(cx - 11, cy - 10, 22, 20, c);
                break;
            case 3: {
                float pts[16];
                for (int k = 0; k < 8; k++) {
                    float a = k * M_PI / 4;
                    pts[k * 2] = cx + cosf(a) * 14;
                    pts[k * 2 + 1] = cy + sinf(a) * 10;
                }
                gfx_poly(pts, 8, c);
                break;
            }
            case 4: {
                float pts[6] = {cx, cy - 11, cx + 14, cy + 10, cx - 14, cy + 10};
                gfx_poly(pts, 3, c);
                break;
            }
            case 5:
                gfx_line(cx - 14, cy + 9, cx + 14, cy - 9, c);
                gfx_line(cx - 14, cy + 10, cx + 14, cy - 8, c);
                break;
            case 6:
                gfx_line(cx - 14, cy, cx + 8, cy, c);
                gfx_line(cx - 14, cy + 1, cx + 8, cy + 1, c);
                {
                    float pts[6] = {cx + 14, cy, cx + 6, cy - 6, cx + 6, cy + 6};
                    gfx_poly(pts, 3, c);
                }
                break;
            }
            const char *lb = i == 0   ? "Text Box"
                             : i == 1 ? "Rectangle"
                             : i == 2 ? "Rounded"
                             : i == 3 ? "Oval"
                             : i == 4 ? "Triangle"
                             : i == 5 ? "Line"
                                      : "Arrow";
            gfx_text(0, 10, lb, ui_cx(0, 10, lb, bx, 50), y + 47, C_TEXT);
        }
        x += 7 * 52 + 2;
        if (ui_btn(x, y, 46, 52, "More v", 0, 11, 0, 1)) {
            px_ = x;
            py_ = y + 52;
            do_cmd(CMD_SHAPEMENU, 0);
        }
        x += 48;
        if (ui_btn(x + 52, y, 50, 24, "Table", 0, 11, 0, 1)) {
            px_ = x + 52;
            py_ = y + 52;
            do_cmd(CMD_TABLEMENU, 0);
        }
        if (ui_btn(x, y, 50, 52, "Picture", 0, 11, 0, 1)) {
            px_ = x;
            py_ = y + 52;
            do_cmd(CMD_PICMENU, 0);
        }
        if (ui_btn(x + 52, y + 28, 50, 24, "Diagram v", 0, 9, 0, 1)) {
            px_ = x + 52;
            py_ = y + 52;
            do_cmd(CMD_DIAGRAMMENU, 0);
        }
        x += 104;
        ui_group_label(x0, x - x0, "Shapes");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 70, 25, "New Slide", 0, 11, 0, 1)) {
            px_ = x;
            py_ = y + 25;
            do_cmd(CMD_NEWMENU, 0);
        }
        if (ui_btn(x, y + 27, 70, 25, "Layout v", 0, 11, 0, 1)) {
            px_ = x;
            py_ = y + 52;
            do_cmd(CMD_LAYOUTMENU, 0);
        }
        x += 74;
        if (ui_btn(x, y, 56, 52, "Agenda", 0, 11, 0, 1)) do_cmd(CMD_AGENDA, 0);
        x += 60;
        ui_group_label(x0, x - x0, "Slides");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x + 68, y, 56, 52, "From File", 0, 11, 0, 1)) {
            px_ = x + 68;
            py_ = y + 52;
            do_cmd(CMD_OUTLINEMENU, 0);
        }
        if (ui_btn(x, y, 64, 52, "Symbol v", 0, 11, 0, 1)) {
            px_ = x;
            py_ = y + 52;
            do_cmd(CMD_SYMBOLMENU, 0);
        }
        x += 126;
        ui_group_label(x0, x - x0, "Text");
        ui_vsep(x, y, 62);
        x += 4;
        /* what a keyboard reaches by shortcuts, for the Wii Remote */
        if (ui_btn(x, y, 52, 52, "Edit v", 0, 11, 0, 1)) {
            px_ = x - 80;
            py_ = y + 52;
            do_cmd(CMD_EDITMENU, 0);
        }
    } else if (cur_tab == TAB_DESIGN) {
        x0 = x;
        for (int i = 0; i < NTHEMES; i++) {
            float bx = x + i * 66;
            if (ui_btn(bx, y, 64, 52, NULL, 0, 10, DK.theme == i, 1)) do_cmd(CMD_THEME, i);
            gfx_rect(bx + 8, y + 5, 48, 28, (THEMES[i].bg << 8) | 255);
            gfx_frame(bx + 8, y + 5, 48, 28, RGB(150, 150, 150));
            gfx_rect(bx + 12, y + 10, 24, 5, (THEMES[i].title << 8) | 255);
            for (int k = 0; k < 4; k++)
                gfx_rect(bx + 12 + k * 9, y + 24, 7, 5, (THEMES[i].accent[k] << 8) | 255);
            gfx_text(0, 10, THEMES[i].name, ui_cx(0, 10, THEMES[i].name, bx, 64), y + 47, C_TEXT);
        }
        x += NTHEMES * 66 + 2;
        ui_group_label(x0, x - x0, "Themes");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 96, 25, "Background v", 0, 11, 0, 1)) {
            px_ = x;
            py_ = y + 52;
            do_cmd(CMD_BGMENU, 0);
        }
        x += 100;
        {
            int narrow = DK.w / DK.h < 1.5f;
            if (ui_btn(x - 100, y + 27, 96, 25, narrow ? "Size: 4:3" : "Size: 16:9", 0, 11, 0, 1))
                do_cmd(CMD_SLIDESIZE, !narrow);
        }
        if (ui_btn(x, y, 66, 18, "Numbers", 0, 10, DK.numbers, 1)) do_cmd(CMD_NUMBERS, 0);
        if (ui_btn(x, y + 19, 66, 18, "Footer", 0, 10, DK.footer[0] != 0, 1)) do_cmd(CMD_FOOTER, 0);
        if (ui_btn(x, y + 38, 66, 18, "Date", 0, 10, DK.date, 1)) do_cmd(CMD_DATE, 0);
        x += 70;
        ui_group_label(x0, x - x0, "Slide");
    } else if (cur_tab == TAB_SHOW) {
        x0 = x;
        static const char *tn[8] = {"None", "Fade", "Push", "Wipe", "Cover", "Zoom", "Split", "Blinds"};
        for (int i = 0; i < 8; i++)
            if (ui_btn(x + (i % 3) * 61, y + (i / 3) * 19, 59, 18, tn[i], 0, 10, DK.s[cur]->trans == i, 1))
                do_cmd(CMD_TRANS, i);
        if (ui_btn(x + 122, y + 38, 59, 18, "All", 0, 10, 0, 1)) do_cmd(CMD_TRANSALL, 0);
        static const char *const sp[3] = {"Fast", "Medium", "Slow"};
        for (int i = 0; i < 3; i++)
            if (ui_btn(x + 184, y + i * 19, 52, 18, sp[i], 0, 10, DK.s[cur]->speed == i, DK.s[cur]->trans != 0))
                do_cmd(CMD_SPEED, i);
        x += 240;
        ui_group_label(x0, x - x0, "Transition");
        ui_vsep(x, y, 62);
        x += 6;
        x0 = x;
        if (ui_btn(x, y, 90, 52, "From Beginning", 0, 11, 0, 1)) do_cmd(CMD_SHOW, 1);
        if (ui_btn(x + 92, y, 90, 52, "From Current", 0, 11, 0, 1)) do_cmd(CMD_SHOW, 0);
        x += 186;
        if (ui_btn(x, y, 56, 24, "Loop", 0, 11, DK.loop, 1)) do_cmd(CMD_LOOP, 0);
        if (ui_btn(x, y + 28, 56, 24, "Timing v", 0, 10, DK.s[cur]->after != 0, 1)) {
            px_ = x;
            py_ = y + 52;
            do_cmd(CMD_AFTERMENU, 0);
        }
        x += 60;
        ui_group_label(x0, x - x0, "Start Slide Show");
        ui_vsep(x, y, 62);
        x += 6;
        x0 = x;
        if (ui_btn(x, y, 110, 18, "Speaker Notes", 0, 10, DK.s[cur]->notes != NULL, 1)) do_cmd(CMD_NOTES, 0);
        if (ui_btn(x, y + 19, 110, 18, "Hide Slide", 0, 10, DK.s[cur]->hidden, 1)) do_cmd(CMD_HIDESLIDE, 0);
        if (ui_btn(x, y + 38, 110, 18, SO() && SO()->anim == 2 ? "Fly In on Click" : "Appear on Click", 0, 10,
                   SO() && SO()->anim, 1))
            do_cmd(CMD_ANIM, 0);
        x += 114;
        ui_group_label(x0, x - x0, "Set Up");
        ui_vsep(x, y, 62);
        x += 4;
        x0 = x;
        if (ui_btn(x, y, 110, 25, "Collapse Ribbon", 0, 10, 0, 1)) ribbon_open = 0;
        if (ui_btn(x, y + 27, 110, 25, "Grid", 0, 10, snap_grid, 1)) do_cmd(CMD_SNAPGRID, 0);
        x += 114;
        ui_group_label(x0, x - x0, "Window");
    }
    ribscroll_end(&rib, x, TITLE_H + TAB_H, RIB_H);
}

/* ------------------------------------------------------------ panes */
static int thumb_h(void)
{
    return (int)(104.0f * DK.h / DK.w + 0.5f);
}
static void clamp_thumbs(void)
{
    int ph = gfx_h() - STATUS_H - view_top(), th = thumb_h() + 14, vis = ph / th;
    if (vis < 1) vis = 1;
    if (want_thumb) {
        if (cur < thumb_top) thumb_top = cur;
        if (cur >= thumb_top + vis) thumb_top = cur - vis + 1;
        want_thumb = 0;
    }
    if (thumb_top > DK.n - vis) thumb_top = DK.n - vis;
    if (thumb_top < 0) thumb_top = 0;
}
static int thumb_from = -1; /* the slide whose thumbnail is being dragged */

static void thumbs_draw(void)
{
    float y0 = view_top(), ph = gfx_h() - STATUS_H - y0;
    gfx_rect(0, y0, PANE_W, ph, RGB(232, 232, 232));
    gfx_line(PANE_W - 1, y0, PANE_W - 1, y0 + ph, C_LINE);
    clamp_thumbs();
    int th = thumb_h();
    gfx_clip(0, (int)y0, PANE_W - 1, (int)ph);
    for (int i = thumb_top; i < DK.n; i++) {
        float y = y0 + 8 + (i - thumb_top) * (th + 14);
        if (y > y0 + ph) break;
        float x = 16;
        if (i == cur) {
            gfx_rect(x - 3, y - 3, 110, th + 6, C_ORANGE);
        }
        float top = fmaxf(y, y0), bottom = fminf(y + th, y0 + ph);
        gfx_bound((int)x, (int)top, 104, (int)fmaxf(bottom - top, 0));
        slide_render(DK.s[i], x, y, 104.0f / DK.w, R_THUMB, NULL, 0, 0);
        gfx_unbound();
        if (DK.s[i]->hidden) {
            gfx_rect(x, y, 104, DK.h * 104.0f / DK.w, COL(230, 230, 230, 170));
            gfx_text(0, 10, "hidden", x + 34, y + 30, RGB(80, 80, 80));
        }
        if (DK.s[i]->section[0]) { /* a section starts here */
            gfx_bound((int)x, (int)top, 104, (int)fmaxf(bottom - top, 0));
            gfx_rect(x, y, 104, 13, COL(60, 60, 60, 220));
            gfx_text(FACE(0, 1, 0), 10, DK.s[i]->section, x + 3, y + 10, RGB(255, 255, 255));
            gfx_unbound();
        }
        gfx_clip(0, (int)y0, PANE_W - 1, (int)ph);
        gfx_frame(x, y, 104, th, i == cur ? C_ORANGE : RGB(170, 170, 170));
        char t[8];
        snprintf(t, sizeof t, "%d", i + 1);
        gfx_text(i == cur ? FACE(0, 1, 0) : 0, 10, t, 3, y + 11, i == cur ? C_ORANGE : RGB(90, 90, 90));
        if (ui_hover(x, y, 104, th) && ui.click) {
            ui_consume();
            thumb_from = i;
            if (i != cur) {
                cur = i;
                sel = edit_obj = -1;
            }
        }
    }
    if (thumb_from >= 0 && thumb_from < DK.n) {
        static int wait;
        int to = thumb_top + (int)floorf((ui.my - y0 - 1) / (th + 14));
        if (to < 0) to = 0;
        if (to >= DK.n) to = DK.n - 1;
        if (ui.held) {
            if (to != thumb_from) { /* where it will go */
                float at = y0 + 8 + (to - thumb_top) * (th + 14) + (to > thumb_from ? th + 6 : -8);
                gfx_rect(10, at, 116, 3, C_ORANGE);
            }
            if (++wait > 12) { /* near an end the list moves along */
                wait = 0;
                if (ui.my > y0 + ph - 24 && to < DK.n - 1) thumb_top++;
                if (ui.my < y0 + 24 && thumb_top > 0) thumb_top--;
            }
        } else {
            if (to != thumb_from && ui.mx < PANE_W) { /* let go off the list and nothing moves */
                ckpt();
                if (ui.ctrl && slide_dup(thumb_from)) { /* the copy lands just after the slide: take it from there */
                    int from = thumb_from + 1;
                    if (to > thumb_from && to < DK.n - 1) to++;
                    slide_move(from, to);
                } else if (!ui.ctrl)
                    slide_move(thumb_from, to);
                cur = to;
                sel = edit_obj = -1;
                deck_modified = 1;
                want_thumb = 1;
            }
            thumb_from = -1;
        }
    }
    gfx_unclip();
    if (ui_hover(0, y0, PANE_W, ph) && ui.wheel) {
        thumb_top -= ui.wheel;
        clamp_thumbs();
    }
}

/* canvas interaction */
enum { D_NONE, D_MOVE, D_SIZE, D_BOX };
static int guide_x, guide_y; /* the dragged object is centred on the slide this way */
static int drag, drag_h;
static float d_mx, d_my, d_ox, d_oy, d_ow, d_oh;
static int last_click_frame = -100, last_click_obj = -2;

static int hit_obj(float px, float py, float k)
{
    Slide *s = CS();
    float pad = 5.0f / k;
    for (int i = s->n - 1; i >= 0; i--) {
        float x, y, w, h;
        ob_bounds(&s->o[i], &x, &y, &w, &h);
        Obj *o = &s->o[i];
        if (o->type == OB_LINE || o->type == OB_ARROW) {
            float x1 = o->x, y1 = o->y, x2 = o->x + o->w, y2 = o->y + o->h, dx = x2 - x1, dy = y2 - y1,
                  l2 = dx * dx + dy * dy;
            float t = l2 > 0 ? ((px - x1) * dx + (py - y1) * dy) / l2 : 0;
            if (t < 0) t = 0;
            if (t > 1) t = 1;
            float cx = x1 + t * dx - px, cy = y1 + t * dy - py;
            if (sqrtf(cx * cx + cy * cy) < pad + 3) return i;
            continue;
        }
        float qx = px, qy = py;
        if (o->rot && o->type != OB_PIC && o->type != OB_TABLE) { /* turn the point back the way the shape was turned */
            float back = -o->rot / 60000.0f * (float)(M_PI / 180), cx = x + w / 2, cy = y + h / 2;
            qx = cx + (px - cx) * cosf(back) - (py - cy) * sinf(back);
            qy = cy + (px - cx) * sinf(back) + (py - cy) * cosf(back);
        }
        if (qx >= x - pad && qx <= x + w + pad && qy >= y - pad && qy <= y + h + pad) {
            /* unfilled empty text boxes are only grabbable near their edge/inside text area: keep simple, whole box */
            return i;
        }
    }
    return -1;
}

/* a selected group is resized by the handles of the box round all of it */
#define GROUP_SIZE_MAX 64
static struct {
    int i;
    float x, y, w, h;
} sizing[GROUP_SIZE_MAX]; /* its members as they were when the drag began */
static int nsizing;

static int group_box(Obj *box)
{
    const Obj *o = SO();
    if (!o || !o->grp || edit_obj >= 0 || !grouped()) return 0;
    float l = 1e9f, t = 1e9f, r = -1e9f, b = -1e9f;
    int members = 0;
    for (int i = 0; i < CS()->n; i++) {
        const Obj *q = &CS()->o[i];
        if (q->grp != o->grp) continue;
        members++;
        l = fminf(l, fminf(q->x, q->x + q->w));
        t = fminf(t, fminf(q->y, q->y + q->h));
        r = fmaxf(r, fmaxf(q->x, q->x + q->w));
        b = fmaxf(b, fmaxf(q->y, q->y + q->h));
    }
    *box = (Obj){.type = OB_RECT, .x = l, .y = t, .w = r - l, .h = b - t};
    return members > 1;
}

static void handles(const Obj *o, float hx[8], float hy[8], int *n)
{
    if (o->type == OB_LINE || o->type == OB_ARROW) {
        hx[0] = o->x;
        hy[0] = o->y;
        hx[1] = o->x + o->w;
        hy[1] = o->y + o->h;
        *n = 2;
        return;
    }
    float x, y, w, h;
    ob_bounds(o, &x, &y, &w, &h);
    hx[0] = x;
    hy[0] = y;
    hx[1] = x + w;
    hy[1] = y;
    hx[2] = x + w;
    hy[2] = y + h;
    hx[3] = x;
    hy[3] = y + h;
    *n = 4;
}

/* how far round a shape's box and handles are drawn and grabbed, in degrees: as far as the shape itself */
static float box_turn(const Obj *o)
{
    Obj box;
    if (!o || !o->rot || edit_obj >= 0 || o->type == OB_PIC || o->type == OB_TABLE || o->type == OB_LINE ||
        o->type == OB_ARROW || group_box(&box))
        return 0;
    return o->rot / 60000.0f;
}

/* turns a point deg degrees clockwise about cx,cy */
static void turn_about(float *x, float *y, float cx, float cy, float deg)
{
    float c = cosf(deg * (float)(M_PI / 180)), s = sinf(deg * (float)(M_PI / 180)), dx = *x - cx, dy = *y - cy;
    *x = cx + dx * c - dy * s;
    *y = cy + dx * s + dy * c;
}

static void canvas_draw_and_point(void)
{
    float sx, sy, k;
    canvas(&sx, &sy, &k);
    float ax = PANE_W, ay = view_top(), aw = gfx_w() - PANE_W, ah = gfx_h() - STATUS_H - ay;
    gfx_rect(ax, ay, aw, ah, RGB(210, 210, 210));
    gfx_rect(sx + 3, sy + 3, DK.w * k, DK.h * k, RGB(180, 180, 180));
    Slide *s = CS();
    int blink = (ui.frame / 30) % 2 == 0;
    deck_typing = edit_obj >= 0 ? &s->o[edit_obj] : NULL;
    slide_render(s, sx, sy, k, R_SPELL, edit_obj >= 0 && blink ? &s->o[edit_obj] : NULL, ep, eidx);
    gfx_clip((int)ax, (int)ay, (int)aw, (int)ah);
    for (int gx = 40; snap_grid && gx < DK.w; gx += 40)
        for (int gy = 40; gy < DK.h; gy += 40)
            gfx_rect(sx + gx * k, sy + gy * k, 2, 2, RGB(150, 150, 150));
    if (drag == D_MOVE && guide_x) gfx_rect(sx + DK.w * k / 2, sy, 1, DK.h * k, RGB(255, 60, 200));
    if (drag == D_MOVE && guide_y) gfx_rect(sx, sy + DK.h * k / 2, DK.w * k, 1, RGB(255, 60, 200));
    /* placeholder prompts and guides */
    if (table_sel()) {
        Obj *t = table_sel();
        float tx = sx + t->x * k, ty = sy + t->y * k;
        if (ui.click && ui_hover(tx, ty, t->w * k, t->h * k))
            tcell = table_at(t, (ui.mx - tx) / (t->w * k), (ui.my - ty) / (t->h * k)), tcaret_key = -1;
        if (tcell >= t->rows * t->cols) tcell = 0;
        int tr = tcell / t->cols, tc = tcell % t->cols, rs, cs;
        table_span(t, tr, tc, &rs, &cs);
        if (!rs) rs = cs = 1;
        float bx = tx + table_left(t, tc) * t->w * k, by = ty + table_top(t, tr) * t->h * k;
        float cw = tx + table_left(t, tc + cs) * t->w * k - bx, rh = ty + table_top(t, tr + rs) * t->h * k - by;
        gfx_frame(bx + 1, by + 1, cw - 1, rh - 1, C_ORANGE);
        gfx_frame(bx + 2, by + 2, cw - 3, rh - 3, C_ORANGE);
        const SPara *p = tcell < t->np ? &t->p[tcell] : NULL;
        int px = p ? (int)(p->size2 / 2.0f * k + 0.5f) : 0;
        if (p && px >= 2 && tcaret_key == tcell + 1000 * cur && blink) { /* placed as the cell's text is drawn */
            const char *line = p->s;
            float ly = by + px + 4 * k;
            int at = tcaret > (int)strlen(p->s) ? (int)strlen(p->s) : tcaret;
            for (const char *nl; (nl = strchr(line, '\n')) && nl < p->s + at; line = nl + 1)
                ly += px * 1.15f;
            char before[200];
            snprintf(before, sizeof before, "%.*s", (int)(p->s + at - line), line);
            gfx_rect(bx + 6 * k + gfx_text_w(0, px, before), ly - px * 0.8f, 1.5f, px,
                     t->p[tcell].filled ? table_ink(theme_color(t->p[tcell].cfill, 1))
                     : tcell < t->cols  ? RGB(255, 255, 255)
                                        : RGB(0, 0, 0));
        }
    }
    for (int i = 0; i < s->n; i++) {
        Obj *o = &s->o[i];
        if (!o->ph && o->type != OB_TEXT) continue;
        int empty = 1;
        for (int p = 0; p < o->np; p++)
            if (o->p[p].s[0]) empty = 0;
        float x = sx + o->x * k, y = sy + o->y * k, w = o->w * k, h = o->h * k;
        if (o->ph || empty) {
            for (float d = 0; d < w; d += 8) {
                gfx_rect(x + d, y, fminf(4, w - d), 1, RGB(150, 150, 150));
                gfx_rect(x + d, y + h, fminf(4, w - d), 1, RGB(150, 150, 150));
            }
            for (float d = 0; d < h; d += 8) {
                gfx_rect(x, y + d, 1, fminf(4, h - d), RGB(150, 150, 150));
                gfx_rect(x + w, y + d, 1, fminf(4, h - d), RGB(150, 150, 150));
            }
        }
        if (empty && i != edit_obj && o->ph) {
            const char *t = o->ph == PH_TITLE      ? "Click to add title"
                            : o->ph == PH_SUBTITLE ? "Click to add subtitle"
                                                   : "Click to add text";
            int px = (int)(o->ph == PH_TITLE ? 40 * k : 26 * k);
            if (px < 8) px = 8;
            float tw = gfx_text_w(0, px, t);
            float tx = o->ph == PH_BODY ? x + 7.2f * k : x + (w - tw) / 2,
                  ty = o->ph == PH_BODY ? y + 3.6f * k + px : y + h / 2 + px * 0.35f;
            if (o->ph == PH_TITLE || o->ph == PH_SUBTITLE) /* where the typed text will go */
                tx = o->np && o->p[0].align == AL_L ? x + 7.2f * k : x + (w - tw) / 2;
            gfx_text(0, px, t, tx, ty, RGB(140, 140, 140));
        }
    }
    int p0, i0, p1, i1;
    if (s == CS() && marked_range(&p0, &i0, &p1, &i1)) {
        const Obj *o = &s->o[edit_obj];
        for (int pa = p0; pa <= p1; pa++) {
            int to = pa == p1 ? i1 : (int)strlen(o->p[pa].s);
            for (int c = pa == p0 ? i0 : 0, next; c < to; c = next) {
                float x0, y0, x1, y1, h;
                next = char_right(o->p[pa].s, c);
                if (obj_caret_pos(o, pa, c, &x0, &y0, &h) && obj_caret_pos(o, pa, next, &x1, &y1, &h) && y0 == y1)
                    gfx_rect(sx + (o->x + x0) * k, sy + (o->y + y0) * k, (x1 - x0) * k, h * k, COL(90, 150, 255, 110));
            }
        }
    }
    if (edit_obj >= 0 && edit_obj < s->n) { /* caret on empty text still needs to show */
        Obj *o = &s->o[edit_obj];
        int empty = 1;
        for (int p = 0; p < o->np; p++)
            if (o->p[p].s[0]) empty = 0;
        if (empty && blink) {
            float cx, cy, ch;
            if (obj_caret_pos(o, ep, eidx, &cx, &cy, &ch))
                gfx_rect(sx + (o->x + cx) * k, sy + (o->y + cy) * k, 1.5f, ch * k, RGB(0, 0, 0));
        }
    }
    Obj *so = SO();
    if (grouped())
        for (int i = 0; i < s->n; i++)
            if (i != sel && s->o[i].marked) {
                float x, y, w, h;
                ob_bounds(&s->o[i], &x, &y, &w, &h);
                gfx_frame(sx + x * k - 2, sy + y * k - 2, w * k + 4, h * k + 4, C_ORANGE);
            }
    float hx[8], hy[8];
    int nh = 0;
    if (so) {
        float x, y, w, h;
        ob_bounds(so, &x, &y, &w, &h);
        u32 c = edit_obj >= 0 ? RGB(80, 150, 240) : C_ORANGE;
        float spin = box_turn(so);
        if (spin != 0) gfx_spin(sx + (x + w / 2) * k, sy + (y + h / 2) * k, spin);
        if (so->type != OB_LINE && so->type != OB_ARROW) {
            gfx_frame(sx + x * k - 1, sy + y * k - 1, w * k + 2, h * k + 2, c);
        }
        Obj box;
        if (group_box(&box)) {
            gfx_frame(sx + box.x * k - 3, sy + box.y * k - 3, box.w * k + 6, box.h * k + 6, c);
            handles(&box, hx, hy, &nh);
        } else
            handles(so, hx, hy, &nh);
        for (int i = 0; i < nh; i++) {
            gfx_rect(sx + hx[i] * k - 4, sy + hy[i] * k - 4, 8, 8, C_WHITE);
            gfx_frame(sx + hx[i] * k - 4, sy + hy[i] * k - 4, 8, 8, c);
        }
        if (spin != 0) gfx_spin(0, 0, 0);
    }
    gfx_unclip();
    /* pointer */
    float mx = ui.mx, my = ui.my;
    int in_canvas = ui.cursor_on && mx >= ax && mx < ax + aw && my >= ay && my < ay + ah;
    float px = (mx - sx) / k, py = (my - sy) / k;
    if (ui.click && in_canvas) {
        ui_consume();
        int hh = -1;
        if (so && edit_obj < 0) {
            float qx = mx, qy = my, x, y, w, h;
            ob_bounds(so, &x, &y, &w, &h);
            turn_about(&qx, &qy, sx + (x + w / 2) * k, sy + (y + h / 2) * k, -box_turn(so));
            for (int i = 0; i < nh; i++)
                if (fabsf(qx - (sx + hx[i] * k)) < 7 && fabsf(qy - (sy + hy[i] * k)) < 7) hh = i;
        }
        if (hh >= 0) {
            ckpt();
            drag = D_SIZE;
            drag_h = hh;
            d_ox = so->x;
            d_oy = so->y;
            d_ow = so->w;
            d_oh = so->h;
            Obj box;
            nsizing = 0;
            if (group_box(&box)) {
                d_ox = box.x, d_oy = box.y, d_ow = box.w, d_oh = box.h;
                for (int i = 0; i < CS()->n && nsizing < GROUP_SIZE_MAX; i++) {
                    const Obj *q = &CS()->o[i];
                    if (q->grp != so->grp) continue;
                    sizing[nsizing].i = i;
                    sizing[nsizing].x = q->x, sizing[nsizing].y = q->y;
                    sizing[nsizing].w = q->w, sizing[nsizing].h = q->h;
                    nsizing++;
                }
            }
        } else {
            int i = hit_obj(px, py, k);
            int dbl = i >= 0 && i == last_click_obj && ui.frame - last_click_frame < 25;
            last_click_frame = ui.frame;
            last_click_obj = i;
            int painted = painting; /* this click says where the formats go, or gives up */
            painting = 0;
            if (painted && i >= 0) {
                edit_obj = -1;
                group_clear();
                sel = i;
                brush_paint(&s->o[i]);
            } else if (i >= 0) {
                Obj *o = &s->o[i];
                if (i == edit_obj) { /* caret placement */
                    int pa, ix;
                    if (obj_hit_text(o, px - o->x, py - o->y, &pa, &ix)) {
                        /* Shift+click reaches from where the caret was; a plain press starts afresh */
                        if (!ui.shift)
                            mark = ix, mark_para = pa;
                        else if (mark < 0 || mark_obj != i)
                            mark = eidx, mark_para = ep;
                        mark_obj = i;
                        ep = pa;
                        eidx = ix;
                        selecting = 1;
                        if (dbl && !ui.shift) { /* the whole word under the pointer */
                            const char *t = o->p[pa].s;
                            int from = ix, to = ix;
                            while (from > 0 && t[from - 1] != ' ')
                                from--;
                            while (t[to] && t[to] != ' ')
                                to++;
                            mark = from;
                            eidx = to;
                            selecting = 0;
                        }
                    }
                } else {
                    edit_obj = -1;
                    if (ui.shift) { /* add to the selection, or take out of it */
                        if (!grouped()) {
                            group_clear();
                            if (sel >= 0) s->o[sel].marked = 1;
                        }
                        o->marked = !o->marked;
                        for (int j = 0; o->grp && j < s->n; j++)
                            if (s->o[j].grp == o->grp) s->o[j].marked = o->marked;
                        sel = o->marked ? i : -1;
                        for (int j = 0; sel < 0 && j < s->n; j++)
                            if (s->o[j].marked) sel = j;
                    } else {
                        if (!o->marked || !grouped()) group_clear();
                        sel = i;
                    }
                    if (ui.shift && !o->marked) {
                    } else if (dbl && text_capable(o) && !ui.shift) {
                        if (INPUT_KeyboardConnected()) {
                            start_edit(i);
                            int pa, ix;
                            if (obj_hit_text(o, px - o->x, py - o->y, &pa, &ix)) {
                                ep = pa;
                                eidx = ix;
                            }
                        } else
                            osk_edit(i);
                    } else {
                        ckpt();
                        if (ui.ctrl) { /* leave the originals where they are and drag copies away */
                            if (!grouped()) {
                                group_clear();
                                add_clone(o, 0, 0);
                            } else
                                for (int j = 0, n = CS()->n, held = sel; j < n; j++) {
                                    if (!CS()->o[j].marked) continue;
                                    CS()->o[j].marked = 0;
                                    add_clone(&CS()->o[j], 0, 0);
                                    if (CS()->n > n) CS()->o[CS()->n - 1].marked = 1;
                                    if (j != held) continue;
                                    held = CS()->n - 1;
                                    for (int m = j + 1; m < n; m++)
                                        if (CS()->o[m].marked) { /* the one under the pointer stays chosen */
                                            CS()->o[m].marked = 0;
                                            add_clone(&CS()->o[m], 0, 0);
                                            CS()->o[CS()->n - 1].marked = 1;
                                        }
                                    sel = held;
                                    break;
                                }
                            if (sel >= 0 && sel < CS()->n) o = &CS()->o[sel];
                        }
                        drag = D_MOVE;
                        d_mx = px;
                        d_my = py;
                        d_ox = o->x;
                        d_oy = o->y;
                    }
                }
            } else {
                group_clear();
                sel = -1;
                edit_obj = -1;
                drag = D_BOX; /* drag over several things to select them */
                d_mx = px;
                d_my = py;
            }
        }
    }
    if (selecting) { /* dragging across the words picks them out */
        int pa, ix;
        if (edit_obj < 0 || !ui.held) {
            selecting = 0;
            if (mark == eidx && mark_para == ep) mark = -1;
        } else {
            const Obj *o = &s->o[edit_obj];
            if (obj_hit_text(o, px - o->x, py - o->y, &pa, &ix)) ep = pa, eidx = ix;
        }
    }
    if (drag == D_BOX) {
        float x1 = fminf(px, d_mx), y1 = fminf(py, d_my), x2 = fmaxf(px, d_mx), y2 = fmaxf(py, d_my);
        if (ui.held) {
            gfx_frame(sx + x1 * k, sy + y1 * k, (x2 - x1) * k + 1, (y2 - y1) * k + 1, RGB(80, 150, 240));
        } else { /* take what lies wholly inside */
            drag = D_NONE;
            for (int i = 0; i < s->n; i++) {
                float x, y, w, h;
                ob_bounds(&s->o[i], &x, &y, &w, &h);
                s->o[i].marked = x >= x1 && y >= y1 && x + w <= x2 && y + h <= y2;
                if (s->o[i].marked && sel < 0) sel = i;
            }
        }
    } else if (drag) {
        Obj *o = SO();
        if (!ui.held || !o)
            drag = D_NONE;
        else if (drag == D_MOVE) {
            float was_x = o->x, was_y = o->y;
            o->x = floorf(d_ox + px - d_mx + 0.5f);
            o->y = floorf(d_oy + py - d_my + 0.5f);
            if (ui.shift) { /* straight across or straight down, whichever it has gone further */
                if (fabsf(px - d_mx) >= fabsf(py - d_my))
                    o->y = d_oy;
                else
                    o->x = d_ox;
            }
            if (snap_grid) {
                o->x = floorf(o->x / 20 + 0.5f) * 20;
                o->y = floorf(o->y / 20 + 0.5f) * 20;
            }
            guide_x = fabsf(o->x + o->w / 2 - DK.w / 2) < 9;
            guide_y = fabsf(o->y + o->h / 2 - DK.h / 2) < 9;
            if (guide_x) o->x = floorf((DK.w - o->w) / 2 + 0.5f);
            if (guide_y) o->y = floorf((DK.h - o->h) / 2 + 0.5f);
            group_move(o->x - was_x, o->y - was_y);
            deck_modified = 1;
        } else if (drag == D_SIZE) {
            Obj whole = {.type = OB_RECT, .x = d_ox, .y = d_oy, .w = d_ow, .h = d_oh};
            if (nsizing) o = &whole; /* a group: size its box, then fit the members into it */
            if (o->type == OB_LINE || o->type == OB_ARROW) {
                if (drag_h == 1) {
                    o->w = floorf(px - o->x + 0.5f);
                    o->h = floorf(py - o->y + 0.5f);
                } else {
                    float ex = d_ox + d_ow, ey = d_oy + d_oh;
                    o->x = floorf(px + 0.5f);
                    o->y = floorf(py + 0.5f);
                    o->w = ex - o->x;
                    o->h = ey - o->y;
                }
                if (ui.shift) { /* to the nearest eighth of a turn, keeping the other end still */
                    float len = sqrtf(o->w * o->w + o->h * o->h);
                    float turn = floorf(atan2f(o->h, o->w) / 0.785398163f + 0.5f) * 0.785398163f;
                    float ex = o->x + o->w, ey = o->y + o->h;
                    o->w = floorf(len * cosf(turn) + 0.5f);
                    o->h = floorf(len * sinf(turn) + 0.5f);
                    if (drag_h != 1) o->x = ex - o->w, o->y = ey - o->h;
                }
            } else {
                float x = d_ox, y = d_oy, w = d_ow, h = d_oh;
                if (w < 0) {
                    x += w;
                    w = -w;
                }
                if (h < 0) {
                    y += h;
                    h = -h;
                }
                /* a turned shape is sized along its own sides: the pointer is turned back into its frame */
                float spin = nsizing ? 0 : box_turn(o), cx0 = x + w / 2, cy0 = y + h / 2, lx = px, ly = py;
                turn_about(&lx, &ly, cx0, cy0, -spin);
                float x2 = x + w, y2 = y + h, nx = floorf(lx + 0.5f), ny = floorf(ly + 0.5f);
                switch (drag_h) {
                case 0:
                    x = fminf(nx, x2 - 12);
                    y = fminf(ny, y2 - 12);
                    break;
                case 1:
                    x2 = fmaxf(nx, x + 12);
                    y = fminf(ny, y2 - 12);
                    break;
                case 2:
                    x2 = fmaxf(nx, x + 12);
                    y2 = fmaxf(ny, y + 12);
                    break;
                case 3:
                    x = fminf(nx, x2 - 12);
                    y2 = fmaxf(ny, y + 12);
                    break;
                }
                if (ui.shift && w > 0 && h > 0) { /* same shape, growing from the opposite corner */
                    float k = fmaxf((x2 - x) / w, (y2 - y) / h), nw = floorf(w * k + 0.5f), nh = floorf(h * k + 0.5f);
                    if (drag_h == 0 || drag_h == 3)
                        x = x2 - nw;
                    else
                        x2 = x + nw;
                    if (drag_h == 0 || drag_h == 1)
                        y = y2 - nh;
                    else
                        y2 = y + nh;
                }
                o->w = x2 - x;
                o->h = y2 - y;
                if (spin != 0) { /* so that the corner opposite the one dragged stays where it is on the slide */
                    float mx2 = x + o->w / 2, my2 = y + o->h / 2;
                    turn_about(&mx2, &my2, cx0, cy0, spin);
                    x = mx2 - o->w / 2;
                    y = my2 - o->h / 2;
                }
                o->x = x;
                o->y = y;
            }
            float kx = nsizing && d_ow > 0.5f ? whole.w / d_ow : 1, ky = nsizing && d_oh > 0.5f ? whole.h / d_oh : 1;
            for (int i = 0; i < nsizing; i++) {
                Obj *q = &CS()->o[sizing[i].i];
                q->x = whole.x + (sizing[i].x - d_ox) * kx;
                q->y = whole.y + (sizing[i].y - d_oy) * ky;
                q->w = sizing[i].w * kx;
                q->h = sizing[i].h * ky;
            }
            deck_modified = 1;
        }
    }
}

/* ------------------------------------------------------------ keyboard */
/* wider, narrower, taller or shorter from the keyboard */
static void grow(float dw, float dh)
{
    Obj *o = SO();
    if (!o) return;
    ckpt();
    o = SO();
    int flat = o->type == OB_LINE || o->type == OB_ARROW;
    if (o->w + dw >= (flat ? -DK.w : 10)) o->w += dw;
    if (o->h + dh >= (flat ? -DK.h : 10)) o->h += dh;
    deck_modified = 1;
    want_thumb = 1;
}

static void nudge(float dx, float dy)
{
    Obj *o = SO();
    if (!o) return;
    ckpt();
    o->x += dx;
    o->y += dy;
    group_move(dx, dy);
    deck_modified = 1;
}
static void goto_slide(int i)
{
    if (i < 0) i = 0;
    if (i >= DK.n) i = DK.n - 1;
    if (i != cur) {
        cur = i;
        sel = edit_obj = -1;
        want_thumb = 1;
    }
}

/* Ctrl+Enter, as PowerPoint has it: type in the next box on the slide, or on a new slide after the last */
static void next_text_box(void)
{
    int from = edit_obj >= 0 ? edit_obj : -1;
    stop_edit();
    for (int i = from + 1; i < CS()->n; i++) {
        const Obj *o = &CS()->o[i];
        if (o->ph || o->type == OB_TEXT) {
            start_edit(i);
            return;
        }
    }
    do_cmd(CMD_NEWSLIDE, 1);
    for (int i = 0; i < CS()->n; i++)
        if (CS()->o[i].ph) {
            start_edit(i);
            return;
        }
}

static void handle_key(const input_key_event *ev)
{
    if (ui_modal_active()) {
        ui_modal_key(ev->code, ev->ch);
        return;
    }
    if (ui_osk_active()) return;
    if ((ev->mods & INPUT_MOD_ALT) && (ev->mods & INPUT_MOD_SHIFT) && !(ev->mods & INPUT_MOD_CTRL) &&
        (ev->code == 0x07 || ev->code == 0x17)) { /* Alt+Shift+D, T: today's date, the time */
        char b[48];
        time_t now = time(NULL);
        int clock = ev->code == 0x17;
        strftime(b, sizeof b, clock ? "%I:%M %p" : "%B %d, %Y", localtime(&now));
        type_in(clock && b[0] == '0' ? b + 1 : b);
        return;
    }
    if ((ev->mods & INPUT_MOD_ALT) && !(ev->mods & INPUT_MOD_CTRL) && ev->ch < 128) { /* Alt+letter: ribbon tabs */
        static const struct {
            u8 code, tab;
        } keys[] = {{0x09, TAB_FILE}, {0x0B, TAB_HOME}, {0x11, TAB_INSERT}, {0x0A, TAB_DESIGN}, {0x16, TAB_SHOW}};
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
    if ((ev->mods & INPUT_MOD_SHIFT) && ev->code == 0x42) { /* Shift+F9 */
        do_cmd(CMD_SNAPGRID, 0);
        return;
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
    if (painting && ev->code == 0x29) {
        painting = 0;
        return;
    }
    if (help_open) {
        if (ev->code == 0x4F && help_page + 1 < help_pages(NHELP))
            help_page++;
        else if (ev->code == 0x50 && help_page > 0)
            help_page--;
        else
            help_open = 0;
        return;
    }
    if (sorter) {
        int step = ev->code == 0x4F ? 1 : ev->code == 0x50 ? -1 : ev->code == 0x51 ? 4 : ev->code == 0x52 ? -4 : 0;
        if (step && cur + step >= 0 && cur + step < DK.n) {
            if (ev->mods & INPUT_MOD_CTRL) {
                ckpt();
                slide_move(cur, cur + step);
                deck_modified = 1;
            }
            cur += step;
            sel = -1;
            want_thumb = 1;
        } else if (ev->code == 0x29 || ev->code == 0x28 || ev->code == 0x58 || ev->code == 0x40)
            sorter = 0;
        return;
    }
    /* typing in a cell: copy, cut and paste act on its text, not on the whole table */
    if (table_sel() && edit_obj < 0 && (ev->mods & INPUT_MOD_CTRL) && tcaret_key == tcell + 1000 * cur) {
        Obj *t = table_sel();
        char c = ev->ch >= 'A' && ev->ch <= 'Z' ? ev->ch + 32 : ev->ch;
        if (tcell < t->rows * t->cols && (c == 'c' || c == 'x' || (c == 'v' && cut_text))) {
            char buf[200];
            const char *s = t->p[tcell].s;
            int len = (int)strlen(s);
            if (tcaret > len) tcaret = len;
            if (c != 'v') {
                free(cut_text);
                cut_lines = 0;
                cut_text = strdup(s);
                if (c == 'x') {
                    ckpt();
                    cell_set(table_sel(), tcell, "");
                    tcaret = 0;
                }
            } else { /* lines copied from a text box arrive as lines here too */
                int n = snprintf(buf, sizeof buf, "%.*s%s", tcaret, s, cut_text);
                if (n > 190) n = 190;
                while (n > 0 && ((u8)buf[n] & 0xC0) == 0x80)
                    n--;
                for (char *q = buf; q < buf + n; q++)
                    if (*q == '\r') *q = '\n';
                snprintf(buf + n, sizeof buf - n, "%s", s + tcaret);
                tcaret = n;
                ckpt();
                cell_set(table_sel(), tcell, buf);
                table_fit(table_sel());
            }
            return;
        }
    }
    if (table_sel() && edit_obj < 0 && !(ev->mods & (INPUT_MOD_CTRL | INPUT_MOD_ALT | INPUT_MOD_GUI))) {
        Obj *t = table_sel();
        int cells = t->rows * t->cols;
        if (tcell >= cells) tcell = 0;
        if (ev->code == 0x2B) {
            tcaret_key = -1;
            if (tcell == cells - 1 && !(ev->mods & INPUT_MOD_SHIFT) && t->rows < 30) { /* past the end: a new row */
                ckpt();
                t = table_sel();
                table_change(t, t->rows + 1, t->cols, t->rows, 0);
                if (t->rows * t->cols > cells) tcell = cells;
                return;
            }
            for (int tries = 0; tries < cells; tries++) { /* on past any cell that is under another */
                int rs, cs;
                tcell = (tcell + ((ev->mods & INPUT_MOD_SHIFT) ? cells - 1 : 1)) % cells;
                table_span(t, tcell / t->cols, tcell % t->cols, &rs, &cs);
                if (rs) break;
            }
            return;
        }
        int newline = (ev->code == 0x28 || ev->code == 0x58) && (ev->mods & INPUT_MOD_SHIFT);
        if ((ev->code == 0x28 || ev->code == 0x58) && !newline) {
            ui_osk("Cell text", t->p[tcell].s, 0, 190, on_osk_tcell);
            return;
        }
        int len = (int)strlen(t->p[tcell].s), here = tcell + 1000 * cur, typing = tcaret_key == here;
        if (tcaret > len) tcaret = len;
        if (ev->code == 0x3B) { /* F2 */
            tcaret_key = here, tcaret = len;
            return;
        }
        if (typing) {
            const char *s = t->p[tcell].s;
            if (ev->code == 0x50) {
                if (tcaret > 0) tcaret = char_left(s, tcaret);
                return;
            }
            if (ev->code == 0x4F) {
                if (tcaret < len) tcaret = char_right(s, tcaret);
                return;
            }
            if (ev->code == 0x4A || ev->code == 0x4D) {
                tcaret = ev->code == 0x4A ? 0 : len;
                return;
            }
            if (ev->code == 0x52 || ev->code == 0x51) { /* the cell above or below, not the table */
                int to = tcell + (ev->code == 0x52 ? -t->cols : t->cols);
                int rs = 0, cs = 0;
                while (to >= 0 && to < cells) { /* past what a merged cell covers */
                    table_span(t, to / t->cols, to % t->cols, &rs, &cs);
                    if (rs) break;
                    to += ev->code == 0x52 ? -t->cols : t->cols;
                }
                if (to >= 0 && to < cells) {
                    tcell = to;
                    tcaret_key = tcell + 1000 * cur;
                    tcaret = (int)strlen(t->p[tcell].s);
                }
                return;
            }
            if (ev->code == 0x29) {
                tcaret_key = -1;
                return;
            }
        }
        int typed = (newline || (ev->ch >= 32 && ev->ch < 127)) && len < 190, back = ev->code == 0x2A;
        int forward = typing && ev->code == 0x4C;
        if (typed || back || forward) {
            char buf[200];
            static int last_cell = -1;
            if (last_cell != here) ckpt(), last_cell = here;
            t = table_sel();
            snprintf(buf, sizeof buf, "%s", t->p[tcell].s);
            len = (int)strlen(buf);
            if (!typing || tcaret > len) tcaret = len;
            tcaret_key = here;
            if (typed) {
                char one[2] = {newline ? '\n' : ev->ch, 0};
                const char *in =
                    autocorrect && (ev->ch == '"' || ev->ch == '\'') && !newline ? curled(ev->ch, buf, tcaret) : one;
                int m = strlen(in);
                memmove(buf + tcaret + m, buf + tcaret, len - tcaret + 1);
                memcpy(buf + tcaret, in, m);
                tcaret += m;
                if (autocorrect && !newline && strchr(" .,!?:;", ev->ch)) fix_text(buf, sizeof buf, &tcaret);
            } else if (back && tcaret > 0) {
                int from = char_left(buf, tcaret);
                memmove(buf + from, buf + tcaret, len - tcaret + 1);
                tcaret = from;
            } else if (forward && tcaret < len) {
                int to = char_right(buf, tcaret);
                memmove(buf + tcaret, buf + to, len - to + 1);
            }
            cell_set(t, tcell, buf);
            table_fit(t);
            return;
        }
    }
    if ((ev->mods & INPUT_MOD_CTRL) && (ev->code == 0x28 || ev->code == 0x58)) { /* on to the next box of text */
        next_text_box();
        return;
    }
    if (edit_obj >= 0 && (ev->mods & INPUT_MOD_ALT) && (ev->mods & INPUT_MOD_SHIFT) &&
        (ev->code == 0x52 || ev->code == 0x51)) { /* swap this line with the one above or below */
        Obj *o = &CS()->o[edit_obj];
        int other = ep + (ev->code == 0x52 ? -1 : 1);
        if (ep < o->np && other >= 0 && other < o->np) {
            ckpt();
            SPara t = o->p[ep];
            o->p[ep] = o->p[other];
            o->p[other] = t;
            ep = other;
            mark = -1;
            deck_modified = 1;
        }
        return;
    }
    if (edit_obj >= 0 && ev->code == 0x2B) { /* Tab and Shift+Tab move a bulleted line in and out a level */
        Obj *o = &CS()->o[edit_obj];
        int by = ev->mods & INPUT_MOD_SHIFT ? -1 : 1;
        if (ep < o->np && o->p[ep].bullet && o->p[ep].level + by >= 0 && o->p[ep].level + by <= 8) {
            ckpt();
            CS()->o[edit_obj].p[ep].level += by;
            deck_modified = 1;
        }
        return;
    }
    if (edit_obj >= 0 && mark_key(ev)) return;
    if (ev->code == 0x3C && (ev->mods & INPUT_MOD_SHIFT)) {
        change_case();
        return;
    }
    int by_word = ev->code == 0x2A || ev->code == 0x4C || ev->code == 0x50 || ev->code == 0x4F;
    if (edit_obj >= 0 && (!(ev->mods & INPUT_MOD_CTRL) || by_word)) {
        edit_key(ev);
        return;
    }
    if ((ev->mods & INPUT_MOD_ALT) && (ev->mods & INPUT_MOD_CTRL) && SO() && (ev->code == 0x4F || ev->code == 0x50)) {
        do_cmd(CMD_ROTATE, ev->code == 0x4F ? 1 : -1);
        return;
    }
    int ctrl = ev->mods & INPUT_MOD_CTRL, shift = ev->mods & INPUT_MOD_SHIFT;
    if (ctrl) {
        if (!shift && (ev->ch == 'a' || ev->ch == 'A') && edit_obj < 0 && DK.n && CS()->n) { /* all of them */
            for (int m = 0; m < CS()->n; m++)
                CS()->o[m].marked = 1;
            if (sel < 0 || sel >= CS()->n) sel = 0;
            return;
        }
        char c = ev->ch >= 'A' && ev->ch <= 'Z' ? ev->ch + 32 : ev->ch;
        if (shift) {
            switch (c) {
            case 'c':
                look_copy();
                return;
            case 'v':
                look_paste();
                return;
            case 's':
                do_cmd(CMD_SORTER, 0);
                return;
            case 'e':
                do_cmd(CMD_CENTERH, 0);
                return;
            case 'm':
                do_cmd(CMD_CENTERV, 0);
                return;
            case 'd':
                do_cmd(CMD_DUPSLIDE, 0);
                return;
            case 'h':
                do_cmd(CMD_HIDESLIDE, 0);
                return;
            case 'a':
                do_cmd(CMD_ANIM, 0);
                return;
            case 'n':
                do_cmd(CMD_NOTES, 0);
                return;
            case '>':
            case '.':
                do_cmd(CMD_SIZE, 1);
                return;
            case '<':
            case ',':
                do_cmd(CMD_SIZE, -1);
                return;
            }
        }
        if (ev->code == 0x52) {
            do_cmd(CMD_SLIDEUP, shift != 0);
            return;
        }
        if (ev->code == 0x51) {
            do_cmd(CMD_SLIDEDOWN, shift != 0);
            return;
        }
        switch (c) {
        case 'p': /* Office prints here; the Wii makes a PDF */
            do_cmd(CMD_PDF, 0);
            return;
        case 'k': /* the picked object's web address */
            do_cmd(CMD_LINKWEB, 0);
            return;
        case 'x':
            do_cmd(shift ? CMD_STRIKE : CMD_CUTOBJ, 0);
            return;
        case 'f':
            do_cmd(CMD_FINDTEXT, 0);
            return;
        case 'h':
            do_cmd(CMD_REPLMENU, 0);
            return;
        case 'l':
            do_cmd(CMD_ALIGN, AL_L);
            return;
        case 'e':
            do_cmd(CMD_ALIGN, AL_C);
            return;
        case 'r':
            do_cmd(CMD_ALIGN, AL_R);
            return;
        case 'j':
            do_cmd(CMD_ALIGN, AL_J);
            return;
        case ']': /* a step, as Office does; with Shift all the way */
            do_cmd(CMD_STEP, 1);
            return;
        case '[':
            do_cmd(CMD_STEP, -1);
            return;
        case '}':
            do_cmd(CMD_FRONT, 0);
            return;
        case '{':
            do_cmd(CMD_BACK, 0);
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
        case ' ':
            do_cmd(CMD_CLEARFMT, 0);
            return;
        case 'z':
            do_cmd(CMD_UNDO, 0);
            return;
        case 'y':
            do_cmd(CMD_REDO, 0);
            return;
        case 'm':
            do_cmd(CMD_NEWSLIDE, 1);
            return;
        case 'd':
            do_cmd(CMD_DUPOBJ, 0);
            return;
        case 'c':
            do_cmd(CMD_COPY, 0);
            return;
        case 'v':
            do_cmd(CMD_PASTE, 0);
            return;
        case 'g': /* as in PowerPoint with objects selected; with none to group, go to a slide */
            if (shift && SO() && SO()->grp)
                do_cmd(CMD_UNGROUP, 0);
            else if (grouped())
                do_cmd(CMD_GROUP, 0);
            else
                do_cmd(CMD_GOTOSLIDE, 0);
            return;
        case 'q':
            do_cmd(CMD_EXIT, 0);
            return;
        }
        return;
    }
    /* Alt+arrows resize the selected object */
    if ((ev->mods & INPUT_MOD_ALT) && SO() && ev->code >= 0x4F && ev->code <= 0x52) {
        grow(ev->code == 0x4F ? 5 : ev->code == 0x50 ? -5 : 0, ev->code == 0x51 ? 5 : ev->code == 0x52 ? -5 : 0);
        return;
    }
    switch (ev->code) {
    case 0x3A:
        do_cmd(CMD_HELP, 0);
        return;
    case 0x40: /* F7, as in Office */
        do_cmd(CMD_SPELL, 0);
        return;
    case 0x45:
        do_cmd(CMD_SAVEAS, 0);
        return;
    case 0x3D:
        if (repl_ready && shift) {
            snprintf(find_s, sizeof find_s, "%s", repl_from);
            find_next();
        } else if (repl_ready)
            do_cmd(CMD_REPLONE, 0);
        return;
    case 0x3E:
        start_show(!shift);
        return; /* F5 */
    case 0x4B:
        goto_slide(cur - 1);
        return;
    case 0x4E:
        goto_slide(cur + 1);
        return;
    case 0x4A:
        goto_slide(0);
        return;
    case 0x4D:
        goto_slide(DK.n - 1);
        return;
    case 0x4C:
    case 0x2A:
        if (SO()) do_cmd(CMD_DELOBJ, 0);
        return;
    case 0x28:
    case 0x58:
    case 0x3B: /* F2 */
    case 0x3F:
        if (SO() && text_capable(SO())) start_edit(sel);
        return;
    case 0x29:
        group_clear();
        sel = -1;
        ui_popup_close();
        return;
    case 0x52:
        if (SO())
            nudge(0, shift ? -1 : -5);
        else
            goto_slide(cur - 1);
        return;
    case 0x51:
        if (SO())
            nudge(0, shift ? 1 : 5);
        else
            goto_slide(cur + 1);
        return;
    case 0x50:
        if (SO())
            nudge(shift ? -1 : -5, 0);
        else
            goto_slide(cur - 1);
        return;
    case 0x4F:
        if (SO())
            nudge(shift ? 1 : 5, 0);
        else
            goto_slide(cur + 1);
        return;
    case 0x2B:
        if (DK.n) {
            Slide *s = CS();
            group_clear();
            sel = s->n ? (sel + 1) % s->n : -1;
        }
        return; /* Tab cycles objects */
    }
    if (ev->ch >= 32 && ev->ch < 127 && !(ev->mods & (INPUT_MOD_ALT | INPUT_MOD_GUI)) && SO() && text_capable(SO())) {
        start_edit(sel);
        if (edit_obj >= 0) {
            char s[2] = {ev->ch, 0};
            ins_str(s);
        }
    }
}

/* ------------------------------------------------------------ slide show */
#define TR_DONE     1000 /* more frames than any transition takes */
#define AUTO_FRAMES (6 * 60)
static void ink_draw(void)
{
    if (ink_slide != show_idx) ink_n = 0, ink_slide = show_idx, auto_t = 0;
    if (pen_on && ui.held && ui.cursor_on && ink_n < INK_MAX) {
        int x = (int)ui.mx, y = (int)ui.my;
        if (!pen_down || x != ink[ink_n - 1].x || y != ink[ink_n - 1].y) {
            ink[ink_n].x = x, ink[ink_n].y = y, ink[ink_n].start = !pen_down;
            ink[ink_n].col = pen_col;
            ink[ink_n].wide = marker;
            ink_n++;
        }
        pen_down = 1;
    } else
        pen_down = 0;
    for (int i = 1; i < ink_n; i++)
        if (!ink[i].start) {
            float x0 = ink[i - 1].x, y0 = ink[i - 1].y, x1 = ink[i].x, y1 = ink[i].y;
            u32 rgb = pens[ink[i].col] << 8;
            if (ink[i].wide) /* a flat tip held upright, and what is under it shows through */
                for (int k = -8; k <= 8; k++)
                    gfx_line(x0, y0 + k, x1, y1 + k, rgb | 80);
            else
                for (int k = 0; k < 9; k++)
                    gfx_line(x0 + k % 3 - 1, y0 + k / 3 - 1, x1 + k % 3 - 1, y1 + k / 3 - 1, rgb | 255);
        }
}

static void show_slide(int i, float dx)
{
    float W = gfx_w(), H = gfx_h(), k = fminf(W / DK.w, H / DK.h);
    slide_render(DK.s[i], (W - DK.w * k) / 2 + dx, (H - DK.h * k) / 2, k, 0, NULL, 0, 0);
}

/* where slide i sits when all of them are on the screen */
static void all_cell(int i, float *x, float *y, float *w, float *h)
{
    float W = gfx_w(), H = gfx_h();
    int across = 1;
    while (across * across < DK.n)
        across++;
    int down = (DK.n + across - 1) / across;
    float cw = (W - 20) / across, ch = (H - 30) / down;
    float k = fminf((cw - 8) / DK.w, (ch - 14) / DK.h);
    *w = DK.w * k, *h = DK.h * k;
    *x = 10 + (i % across) * cw + (cw - *w) / 2;
    *y = 20 + (i / across) * ch + (ch - *h) / 2;
}

/* the overview's two buttons, for what would otherwise take a keyboard */
static float all_button(int i)
{
    return gfx_w() - 200 + i * 98;
}

static int on_all_button(int i)
{
    return ui.mx >= all_button(i) && ui.mx < all_button(i) + 92 && ui.my < 18;
}

static void all_draw(void)
{
    gfx_rect(0, 0, gfx_w(), gfx_h(), RGB(20, 20, 20));
    gfx_text(0, 11, "All slides: click one to go there, B, G or Esc to close", 10, 14, RGB(200, 200, 200));
    for (int i = 0; i < 2; i++) {
        const char *s = !i ? "Black screen" : notes_on ? "Hide notes" : "Show notes";
        gfx_rect(all_button(i), 2, 92, 16, ui.cursor_on && on_all_button(i) ? RGB(110, 80, 60) : RGB(60, 60, 60));
        gfx_text(0, 11, s, all_button(i) + (92 - gfx_text_w(0, 11, s)) / 2, 14, RGB(230, 230, 230));
    }
    for (int i = 0; i < DK.n; i++) {
        float x, y, w, h;
        all_cell(i, &x, &y, &w, &h);
        int under = ui.cursor_on && ui.mx >= x && ui.mx < x + w && ui.my >= y && ui.my < y + h;
        if (under || i == show_idx) gfx_rect(x - 3, y - 3, w + 6, h + 6, under ? RGB(255, 200, 60) : RGB(200, 80, 40));
        gfx_bound((int)x, (int)y, (int)w, (int)h);
        slide_render(DK.s[i], x, y, w / DK.w, 0, NULL, 0, 0);
        gfx_unbound();
        char num[8];
        snprintf(num, sizeof num, "%d", i + 1);
        gfx_text(0, 9, num, x, y + h + 10, RGB(170, 170, 170));
    }
    if (ui.cursor_on) gfx_rect(ui.mx - 2, ui.my - 2, 5, 5, RGB(255, 40, 40));
}

static void show_run(void)
{
    float W = gfx_w(), H = gfx_h();
    gfx_rect(0, 0, W, H, RGB(0, 0, 0));
    if (step_slide != show_idx) { /* arrived some other way than by a click */
        step_slide = show_idx;
        show_step = 0;
    }
    deck_reveal = show_step;
    {
        static int last_step, last_slide = -1;
        static unsigned since;
        if (show_step != last_step || show_idx != last_slide) {
            since = show_step > last_step && show_idx == last_slide ? ui.frame : ui.frame - 100;
            last_step = show_step, last_slide = show_idx;
        }
        deck_fly = fminf(1, (ui.frame - since) / 24.0f);
    }
    int tr = DK.s[show_idx]->trans;
    int frames = 30 + DK.s[show_idx]->speed * 24;
    if (show_t < frames && tr) {
        float t = (float)++show_t / frames, e = t * t * (3 - 2 * t);
        int from = show_prev >= 0 && show_prev < DK.n ? show_prev : -1;
        if (tr == TR_PUSH) {
            if (from >= 0) show_slide(from, -e * W);
            show_slide(show_idx, (1 - e) * W);
        } else if (tr == TR_COVER) { /* the new one slides over the old */
            if (from >= 0) show_slide(from, 0);
            gfx_rect((1 - e) * W, 0, W, H, RGB(0, 0, 0));
            show_slide(show_idx, (1 - e) * W);
        } else if (tr == TR_ZOOM) {
            if (from >= 0) show_slide(from, 0);
            float k = fminf(W / DK.w, H / DK.h) * (0.1f + 0.9f * e);
            slide_render(DK.s[show_idx], (W - DK.w * k) / 2, (H - DK.h * k) / 2, k, 0, NULL, 0, 0);
        } else if (tr == TR_SPLIT) { /* opens from the middle */
            if (from >= 0) show_slide(from, 0);
            gfx_clip((int)(W / 2 * (1 - e)), 0, (int)(W * e) + 1, (int)H);
            gfx_rect(0, 0, W, H, RGB(0, 0, 0));
            show_slide(show_idx, 0);
            gfx_unclip();
        } else if (tr == TR_BLINDS) { /* five slats opening downwards */
            if (from >= 0) show_slide(from, 0);
            float slat = H / 5;
            for (int i = 0; i < 5; i++) {
                gfx_clip(0, (int)(i * slat), (int)W, (int)(slat * e) + 1);
                gfx_rect(0, 0, W, H, RGB(0, 0, 0));
                show_slide(show_idx, 0);
                gfx_unclip();
            }
        } else if (tr == TR_WIPE) {
            if (from >= 0) show_slide(from, 0);
            gfx_clip(0, 0, (int)(e * W) + 1, (int)H);
            gfx_rect(0, 0, W, H, RGB(0, 0, 0));
            show_slide(show_idx, 0);
            gfx_unclip();
        } else { /* through black */
            if (t < 0.5f && from >= 0)
                show_slide(from, 0);
            else
                show_slide(show_idx, 0);
            float a = t < 0.5f ? t * 2 : (1 - t) * 2;
            gfx_rect(0, 0, W, H, COL(0, 0, 0, (int)(255 * (from >= 0 ? a : 1 - t))));
        }
    } else
        show_slide(show_idx, 0);
    deck_reveal = -1;
    if (notes_on) {
        const char *t = DK.s[show_idx]->notes ? DK.s[show_idx]->notes : "(no notes for this slide)";
        gfx_rect(0, H - 110, W, 110, COL(0, 0, 0, 210));
        float y = H - 90;
        while (*t && y < H - 24) {
            char line[120];
            int n = 0, cut;
            while (t[n] && t[n] != '\n' && n < 72)
                n++;
            cut = n;
            if (t[n] && t[n] != '\n') {
                while (cut > 40 && t[cut] != ' ')
                    cut--;
                n = cut;
            }
            snprintf(line, sizeof line, "%.*s", n, t);
            gfx_text(0, 14, line, 20, y, RGB(255, 255, 255));
            y += 18;
            t += n;
            while (*t == ' ' || *t == '\n')
                t++;
        }
    }
    if (notes_on) {
        int next = show_idx + 1;
        while (next < DK.n && DK.s[next]->hidden)
            next++;
        float k = 74.0f / DK.h, nw = DK.w * k;
        if (next < DK.n) {
            gfx_text(0, 10, "Next", W - nw - 10, H - 100, RGB(180, 180, 180));
            gfx_bound((int)(W - nw - 10), (int)(H - 96), (int)nw, 74);
            slide_render(DK.s[next], W - nw - 10, H - 96, k, R_THUMB, NULL, 0, 0);
            gfx_unbound();
        } else
            gfx_text(0, 10, "Last slide", W - 90, H - 60, RGB(180, 180, 180));
    }
    ink_draw();
    int wait = DK.s[show_idx]->after ? DK.s[show_idx]->after * 60 : auto_on ? AUTO_FRAMES : 0;
    if (rehearsing) {
        wait = 0;
        if (!show_over) { /* the slide's time so far, to the nearest second */
            int secs = (++auto_t + 30) / 60;
            DK.s[show_idx]->after = secs < 1 ? 1 : secs > 255 ? 255 : secs;
            deck_modified = 1;
            gfx_text(0, 11, "Rehearsing", 14, 24, RGB(255, 120, 120));
        }
    }
    if (wait && !pen_on && !show_over && ++auto_t >= wait) { /* its own time, or round and round */
        auto_t = 0;
        show_prev = show_idx;
        show_next();
        if (show_over && (auto_on || DK.loop)) { /* round again */
            show_over = 0;
            show_idx = 0;
        }
        show_t = 0;
    }
    if (pen_on || auto_on) {
        const char *m = !pen_on  ? "Auto"
                        : marker ? "Highlighter: hold A to mark. Colour: C or Up. Erase: E or Down"
                                 : "Pen: hold A to draw. Colour: C or Up. Erase: E or Down";
        gfx_text(0, 11, m, 10, 16, pen_on ? (pens[pen_col] << 8) | 255 : RGB(230, 60, 60));
    }
    if (show_over) {
        static const char *const end = "End of slide show. Press A or click to exit.";
        gfx_rect(0, 0, W, H, RGB(0, 0, 0));
        gfx_text(0, 16, end, (W - gfx_text_w(0, 16, end)) / 2, H / 2, RGB(200, 200, 200));
    }
    if (show_blank) gfx_rect(0, 0, W, H, show_blank == 1 ? RGB(0, 0, 0) : RGB(255, 255, 255));
    if (ui.cursor_on) { /* a laser pointer */
        gfx_rect(ui.mx - 7, ui.my - 3, 14, 6, COL(255, 0, 0, 60));
        gfx_rect(ui.mx - 3, ui.my - 7, 6, 14, COL(255, 0, 0, 60));
        gfx_rect(ui.mx - 5, ui.my - 5, 10, 10, COL(255, 0, 0, 90));
        gfx_rect(ui.mx - 2, ui.my - 2, 5, 5, RGB(255, 40, 40));
    }
    if ((ui.frame - show_start) % 600 < 150)
        gfx_text(0, 11, "A / Right: next    B / Left: back    2: pen    HOME / Esc: end", 10, H - 8,
                 RGB(150, 150, 150));
    char t[48];
    u32 secs = (ui.frame - show_start) / 60;
    snprintf(t, sizeof t, "%u:%02u    %d/%d", (unsigned)(secs / 60), (unsigned)(secs % 60), show_idx + 1, DK.n);
    gfx_text(0, 11, t, W - gfx_text_w(0, 11, t) - 10, H - 8, RGB(110, 110, 110));
    const char *ts = ui_toast_get(); /* there is no status bar here to show a message in */
    if (ts) {
        float tw = gfx_text_w(0, 16, ts);
        gfx_rect((W - tw) / 2 - 10, H - 62, tw + 20, 28, COL(0, 0, 0, 200));
        gfx_text(0, 16, ts, (W - tw) / 2, H - 43, RGB(255, 235, 150));
    }
    if (show_all) all_draw(); /* over everything else */
}

static void show_input(void)
{
    int was = show_idx;
    input_key_event ev;
    while (ui_key(&ev)) {
        if (show_all) { /* only closing it */
            if (ev.code == 0x29 || ev.ch == 'g' || ev.ch == 'G') show_all = 0;
            continue;
        }
        if (ev.ch == 'g' || ev.ch == 'G') {
            show_all = 1;
            show_blank = 0;
            continue;
        }
        if (ev.code != 0x29) {
            if (ev.ch == 'b' || ev.ch == 'B' || ev.ch == 'w' || ev.ch == 'W') {
                int want = (ev.ch | 32) == 'b' ? 1 : 2;
                show_blank = show_blank == want ? 0 : want;
                continue;
            }
            if (show_blank) { /* any other key brings the slide back */
                show_blank = 0;
                continue;
            }
            if (ev.ch == 's' || ev.ch == 'S') {
                notes_on = !notes_on;
                continue;
            }
            if (ev.ch == 'd' || ev.ch == 'D') {
                pen_on = !pen_on || marker;
                marker = 0;
                continue;
            }
            if (ev.ch == 'h' || ev.ch == 'H') {
                pen_on = !pen_on || !marker;
                marker = 1;
                if (!pen_col) pen_col = 1; /* yellow, unless a colour has been picked */
                continue;
            }
            if (ev.code == 0x2A && pen_on && ink_n) { /* Backspace: take back the last line drawn */
                while (ink_n && !ink[--ink_n].start)
                    ;
                continue;
            }
            if (ev.ch == 'c' || ev.ch == 'C') {
                pen_col = (pen_col + 1) % NPENS;
                continue;
            }
            if (ev.ch == 'r' || ev.ch == 'R') { /* the clock starts again, after a rehearsal or a question */
                show_start = ui.frame;
                continue;
            }
            if (ev.ch == 'e' || ev.ch == 'E') {
                ink_n = 0;
                continue;
            }
            if (ev.ch == 'a' || ev.ch == 'A') {
                auto_on = !auto_on;
                auto_t = 0;
                continue;
            }
            if (ev.ch >= '0' && ev.ch <= '9') {
                show_num = (show_num * 10 + ev.ch - '0') % 10000;
                continue;
            }
            if ((ev.code == 0x28 || ev.code == 0x58) && show_num) {
                show_idx = show_num > DK.n ? DK.n - 1 : show_num - 1;
                show_num = 0;
                continue;
            }
        }
        if (ev.code == 0x29)
            showing = 0;
        else if (ev.code == 0x4F || ev.code == 0x51 || ev.code == 0x4E || ev.code == 0x2C || ev.code == 0x28 ||
                 ev.ch == 'n') {
            show_next();
        } else if (ev.code == 0x50 || ev.code == 0x52 || ev.code == 0x4B || ev.code == 0x2A || ev.ch == 'p') {
            show_prev_step();
        } else if (ev.code == 0x4A)
            show_idx = 0;
        else if (ev.code == 0x4D)
            show_idx = DK.n - 1;
    }
    if (show_blank && (ui.down || ui.click)) { /* any button brings the slide back, as any key does */
        show_blank = 0;
        ui.down = 0;
        if (ui.click) ui_consume();
    }
    if (show_all) { /* the buttons belong to the grid while it is up */
        if ((ui.click || (ui.down & WPAD_BUTTON_A)) && on_all_button(0))
            show_blank = 1, show_all = 0;
        else if ((ui.click || (ui.down & WPAD_BUTTON_A)) && on_all_button(1))
            notes_on = !notes_on, show_all = 0;
        if (show_all && (ui.click || (ui.down & WPAD_BUTTON_A)))
            for (int i = 0; i < DK.n; i++) {
                float x, y, w, h;
                all_cell(i, &x, &y, &w, &h);
                if (ui.mx >= x && ui.mx < x + w && ui.my >= y && ui.my < y + h) {
                    show_idx = i;
                    show_over = show_all = 0;
                    show_t = TR_DONE;
                    was = i;
                }
            }
        if (ui.down & (WPAD_BUTTON_B | WPAD_BUTTON_HOME)) show_all = 0;
        ui.down = 0;
        if (ui.click) ui_consume();
    }
    /* the slide number in the corner opens them all, for a pointer with no G key */
    if ((ui.click || (ui.down & WPAD_BUTTON_A)) && ui.cursor_on && ui.mx > gfx_w() - 90 && ui.my > gfx_h() - 30) {
        show_all = 1;
        show_blank = 0;
        ui.down &= ~WPAD_BUTTON_A;
        if (ui.click) ui_consume();
    }
    if (ui.down & WPAD_BUTTON_2) { /* off, pen, highlighter, off */
        if (!pen_on)
            pen_on = 1, marker = 0;
        else if (!marker) {
            marker = 1;
            if (!pen_col) pen_col = 1;
        } else
            pen_on = 0;
    }
    if (pen_on) { /* with the pen out, up is the next colour and down rubs everything out */
        if (ui.down & WPAD_BUTTON_UP) pen_col = (pen_col + 1) % NPENS;
        if (ui.down & WPAD_BUTTON_DOWN) ink_n = 0;
        ui.down &= ~(WPAD_BUTTON_A | WPAD_BUTTON_UP | WPAD_BUTTON_DOWN); /* A draws */
    } else if ((ui.click || (ui.down & WPAD_BUTTON_A)) && ui.cursor_on && follow_link(ui.mx, ui.my)) {
        ui.down &= ~WPAD_BUTTON_A;
        if (ui.click) ui_consume();
    }
    if (ui.down & (WPAD_BUTTON_A | WPAD_BUTTON_RIGHT | WPAD_BUTTON_DOWN | WPAD_BUTTON_PLUS)) {
        show_next();
    }
    if (ui.down & (WPAD_BUTTON_B | WPAD_BUTTON_LEFT | WPAD_BUTTON_UP | WPAD_BUTTON_MINUS)) {
        show_prev_step();
    }
    if (ui.down & (WPAD_BUTTON_HOME | WPAD_BUTTON_1)) showing = 0;
    if (ui.click) ui_consume();
    if (show_idx != was) { /* going on plays the transition, going back does not */
        show_prev = was;
        show_t = show_idx > was ? 0 : TR_DONE;
    }
    if (!showing) {
        cur = show_idx;
        sel = -1;
        want_thumb = 1;
    }
}

/* ------------------------------------------------------------ chrome */
static void status_draw(void)
{
    ui_statusbar_bg();
    float W = gfx_w(), y = gfx_h() - STATUS_H;
    char t[96];
    snprintf(t, sizeof t, "Slide %d of %d", cur + 1, DK.n);
    gfx_text(0, 11, t, 8, y + 14, C_WHITE);
    if (ui.click && ui_hover(0, y, 16 + gfx_text_w(0, 11, t), STATUS_H)) {
        ui_consume();
        do_cmd(CMD_GOTOSLIDE, 0);
    }
    const char *ts = ui_toast_get();
    if (ts)
        gfx_text(0, 11, ts, 110, y + 14, RGB(255, 235, 150));
    else if (edit_obj >= 0)
        gfx_text(0, 11, "Editing text - Esc to finish", 110, y + 14, C_WHITE);
    else if (INPUT_KeyboardConnected())
        gfx_text(0, 11, "Keyboard", 110, y + 14, RGB(255, 225, 210));
    gfx_text(0, 11, THEMES[DK.theme].name, W - 14 - gfx_text_w(0, 11, THEMES[DK.theme].name), y + 14, C_WHITE);
}

static int words_in(const char *s)
{
    int n = 0, inside = 0;
    for (; s && *s; s++) {
        int gap = *s == ' ' || *s == '\n' || *s == '\t';
        n += !gap && !inside;
        inside = !gap;
    }
    return n;
}

static void backstage_draw(void)
{
    static const char *items[] = {"Info",       "New",       "Open",         "Save",   "Save As", "Export Outline",
                                  "Export PDF", "Notes PDF", "Handouts PDF", "Update", "Exit"};
    static const int cmds[] = {CMD_ABOUT, CMD_NEW,      CMD_OPEN,    CMD_SAVE,   CMD_SAVEAS, CMD_EXPORTOUTLINE,
                               CMD_PDF,   CMD_PDFNOTES, CMD_PDFHAND, CMD_UPDATE, CMD_EXIT};
    int r = ui_backstage(items, 11, bs_page == 0 ? 0 : bs_page == 1 ? 2 : 1);
    if (r == -2)
        backstage = 0;
    else if (r >= 0) {
        int c = cmds[r];
        if (c == CMD_NEW) {
            bs_page = 2;
            return;
        }
        if (c == CMD_SAVE || c == CMD_SAVEAS || c == CMD_EXPORTOUTLINE || c == CMD_PDF || c == CMD_PDFNOTES ||
            c == CMD_PDFHAND)
            backstage = 0;
        do_cmd(c, 0);
    }
    float W = gfx_w();
    if (bs_page == 2) {
        gfx_text(0, 24, "New", 175, 50, C_ORANGE);
        float cw = (W - 175 - 3 * 14) / 3;
        for (int i = 0; i < 6; i++) {
            float x = 175 + (i % 3) * (cw + 14), y = 70 + (i / 3) * 152, ph = cw * 9 / 16;
            int hv = ui_hover(x, y, cw, ph + 22);
            const Theme *th = &THEMES[templates[i].theme];
            gfx_rect(x, y, cw, ph, (th->bg << 8) | 255);
            if (i) {
                const char *n = templates[i].title;
                gfx_text(0, 13, n, x + (cw - gfx_text_w(0, 13, n)) / 2, y + ph / 2, (th->title << 8) | 255);
                gfx_rect(x + cw / 4, y + ph / 2 + 8, cw / 2, 3, (th->accent[0] << 8) | 255);
            }
            gfx_frame(x, y, cw, ph, hv ? C_ORANGE : RGB(190, 190, 190));
            if (hv) gfx_frame(x - 1, y - 1, cw + 2, ph + 2, C_ORANGE);
            gfx_text(0, 12, templates[i].name, x, y + ph + 16, C_TEXT);
            if (hv && ui.click) {
                ui_consume();
                request(A_NEW, i);
            }
        }
    } else if (bs_page == 0) {
        char t[160];
        gfx_text(0, 24, "Info", 175, 50, C_ORANGE);
        gfx_text(0, 13, path[0] ? path : "Not saved yet", 175, 86, C_TEXT);
        int hidden = 0, on_slides = 0, in_notes = 0;
        for (int i = 0; i < DK.n; i++) {
            const Slide *s = DK.s[i];
            hidden += s->hidden != 0;
            for (int k = 0; k < s->n; k++)
                for (int p = 0; p < s->o[k].np; p++)
                    on_slides += words_in(s->o[k].p[p].s);
            in_notes += words_in(s->notes);
        }
        int said = in_notes ? in_notes : on_slides, mins = (said + 129) / 130; /* about 130 words a minute aloud */
        snprintf(t, sizeof t, "%d slide%s, %d hidden", DK.n, DK.n == 1 ? "" : "s", hidden);
        gfx_text(0, 13, t, 175, 108, RGB(110, 110, 110));
        snprintf(t, sizeof t, "%d words on slides, %d in notes.  About %d min to say %s.", on_slides, in_notes, mins,
                 in_notes ? "the notes" : "the slides");
        gfx_text(0, 13, t, 175, 126, RGB(110, 110, 110));
        gfx_text(0, 13, APP_NAME " " APP_VERSION, 175, 150, C_TEXT);
        gfx_text(0, 12, "Presentations for the Wii. Opens and saves .pptx.", 175, 172, RGB(110, 110, 110));
        gfx_text(0, 12, "Keeps pictures and tables. Charts and most animation effects are not supported.", 175, 190,
                 RGB(110, 110, 110));
        gfx_text(0, 12, "Made with libwiiinput, libwiiosk and libwiiupdate.", 175, 208, RGB(110, 110, 110));
    } else if (bs_page == 1) {
        gfx_text(0, 24, "Open", 175, 50, C_ORANGE);
        gfx_text(0, 12, DOC_DIR, 175, 72, RGB(110, 110, 110));
        if (!fcount) gfx_text(0, 13, "No .pptx files found.", 175, 100, RGB(110, 110, 110));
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
    char fontdir[300] = "/apps/WiiPoint/fonts";
    if (argc > 0 && argv && argv[0]) {
        const char *sl = strrchr(argv[0], '/');
        if (sl && sl > argv[0]) snprintf(fontdir, sizeof fontdir, "%.*s/fonts", (int)(sl - argv[0]), argv[0]);
    }
    fatInitDefault();
    if (gfx_init(fontdir) != 0 && gfx_init("/apps/WiiPoint/fonts") != 0) {
        printf("Fonts not found in %s\n", fontdir);
        for (;;)
            VIDEO_WaitVSync();
    }
    INPUT_Init();
    INPUT_SetScreenSize(gfx_w(), gfx_h());
    INPUT_KeyboardMapClear();
    ui_init();
    ui_theme = (UITheme){RGB(210, 71, 38), RGB(172, 52, 26), RGB(252, 228, 220), RGB(244, 190, 170), RGB(224, 110, 80)};
    ui_set_handler(do_cmd);
    WIIUPDATE_SetAppPath(argc > 0 ? argv[0] : NULL);
    WIIUPDATE_Start(UPD_OWNER, UPD_REPO, APP_VERSION);
    deck_reset();
    if (argc > 1 && argv[1] && argv[1][0]) load_from(argv[1]);

    autocorrect = !pref_off(DOC_DIR, "autocorrect");
    while (!quit_req) {
        ui_begin();
        autorecover();
        if (showing) {
            show_input();
            show_run();
            ui_end();
            continue;
        }
        input_key_event ev;
        while (ui_key(&ev))
            handle_key(&ev);
        int modal = ui_modal_active() || ui_osk_active();
        if (!modal && !backstage && edit_obj < 0) {
            if (SO()) {
                if (rep(0, ui.bheld & WPAD_BUTTON_UP)) nudge(0, -4);
                if (rep(1, ui.bheld & WPAD_BUTTON_DOWN)) nudge(0, 4);
                if (rep(2, ui.bheld & WPAD_BUTTON_LEFT)) nudge(-4, 0);
                if (rep(3, ui.bheld & WPAD_BUTTON_RIGHT)) nudge(4, 0);
                if (ui.down & WPAD_BUTTON_B)
                    sel = -1;
                else if (ui.down & WPAD_BUTTON_1)
                    osk_edit(sel);
            } else {
                if (ui.down & (WPAD_BUTTON_LEFT | WPAD_BUTTON_UP)) goto_slide(cur - 1);
                if (ui.down & (WPAD_BUTTON_RIGHT | WPAD_BUTTON_DOWN)) goto_slide(cur + 1);
            }
            if (ui.down & WPAD_BUTTON_2) do_undo();
            if (ui.down & WPAD_BUTTON_PLUS) do_cmd(CMD_NEWSLIDE, 1);
            if (ui.down & WPAD_BUTTON_MINUS) start_show(0);
        }
        if (edit_obj >= 0 && !modal && (ui.down & WPAD_BUTTON_1)) osk_edit(edit_obj);
        if ((ui.down & WPAD_BUTTON_HOME) && !ui_modal_active()) {
            if (ui_osk_active()) {
                ui_osk_cancel();
                pending = 0;
            } else if (ui_popup_active())
                ui_popup_close();
            else {
                wiiupdate_popup up;
                if (!WIIUPDATE_Popup(0, &up)) {
                    if (edit_obj >= 0) stop_edit();
                    request(A_EXIT, 0);
                }
            }
        }
        if (edit_obj >= DK.s[cur]->n) edit_obj = -1;

        if (backstage) {
            ui_layers_content(modal);
            backstage_draw();
        } else {
            ui_layers_content(ui_overlay_active() || help_open || sorter);
            group_expand();
            canvas_draw_and_point();
            thumbs_draw();
            int q = 0, clicked = ui_titlebar(path[0] ? ui_base(path) : "Presentation1", tab_names, NTABS, cur_tab,
                                             backstage, nu > 0, nr > 0, &q);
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
                if (clicked == cur_tab && ui.frame - last_tab_frame < 20)
                    ribbon_open = !ribbon_open;
                else
                    ribbon_open = 1;
                cur_tab = clicked;
                last_tab_frame = ui.frame;
            }
            if (ribbon_open) ribbon_draw();
            status_draw();
            if (sorter) sorter_draw();
            if (help_open) {
                help_draw("WiiPoint keyboard shortcuts", C_ORANGE, help_rows, NHELP, help_page);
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
