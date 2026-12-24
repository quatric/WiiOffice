#ifndef UI_H
#define UI_H
#include <gccore.h>
#include <input_wii.h>
#include <wiiosk.h>
#include "gfx.h"

#define TITLE_H  22
#define TAB_H    22
#define RIB_H    78
#define STATUS_H 20
#define SB_W     12

#define C_RIBBON RGB(243, 243, 243)
#define C_LINE   RGB(218, 219, 220)
#define C_WORK   RGB(230, 230, 230)
#define C_TEXT   RGB(68, 68, 68)
#define C_WHITE  RGB(255, 255, 255)
#define C_BLACK  RGB(0, 0, 0)

typedef struct {
    u32 main, dark, light, press, accent;
} UITheme;

typedef struct {
    float mx, my;
    int cursor_on;
    int click, held, rel; /* click = press this frame, available to the current layer */
    int click_raw;
    u32 down, bheld; /* controller buttons (WPAD_BUTTON_*) */
    int wheel;
    int frame;
    int shift, ctrl;
} UIState;
extern UIState ui;
extern UITheme ui_theme;

void ui_init(void);                         /* gfx must be up */
void ui_begin(void);                        /* poll input, start drawing */
void ui_layers_content(int overlay_active); /* gate clicks for the content layer */
int ui_overlay_active(void);
void ui_end(void); /* popups, modal, osk, update, cursor, present */

int ui_hover(float x, float y, float w, float h);
int ui_btn(float x, float y, float w, float h, const char *label, int face, int px, int active, int enabled);
float ui_cx(int face, int px, const char *s, float x, float w);
void ui_vsep(float x, float y, float h);
void ui_group_label(float x, float w, const char *s);
void ui_consume(void);

/* title bar + tabs. Returns clicked tab index (0 is File) or -1. qa: 1 save 2 undo 3 redo. */
int ui_titlebar(const char *title, const char **tabs, int n, int cur, int backstage, int can_undo, int can_redo,
                int *qa);
void ui_ribbon_bg(void);
void ui_statusbar_bg(void);

/* popup menu */
void ui_set_handler(void (*fn)(int cmd, int arg));
void ui_popup_open(float x, float y);
void ui_popup_add(const char *label, int cmd, int arg, u32 swatch, int face); /* swatch 0xFFFFFFFF = none */
void ui_popup_close(void);
int ui_popup_active(void);
void ui_popup_key(int code); /* arrows move through the menu, Enter picks, Esc closes it */

/* modal with up to 3 buttons; done(result) */
void ui_modal(const char *title, const char *text, const char *b1, const char *b2, const char *b3,
              void (*done)(int res));
int ui_modal_active(void);
/* a key press while the question is up: Enter takes the first button, Esc the last, D or N the middle one */
void ui_modal_key(int code, int ch);

/* on-screen keyboard: done(text) is called when the user confirms */
void ui_osk(const char *title, const char *initial, unsigned flags, int maxc, void (*done)(const char *text));
int ui_osk_active(void);
/* what a key on a USB keyboard does in an on-screen keyboard: add it to that frame's input */
void ui_osk_key(osk_input *in, const input_key_event *ev);
void ui_osk_cancel(void);

/* backstage: returns clicked menu index, -2 for back, -1 for nothing */
int ui_backstage(const char **labels, int n, int sel);

/* generic vertical scrollbar; returns new offset */
float ui_vscroll(float x, float y, float w, float h, float offset, float total, float page, int *drag);

/* keyboard with auto-repeat */
int ui_key(input_key_event *ev);

/* toast */
void ui_toast(const char *m);
int ui_toast_up(void); /* whether a message is showing */
const char *ui_toast_get(void);

/* files */
int ui_scan(const char *dir, const char *e1, const char *e2, char names[][64], int max);
const char *ui_ext(const char *p);
const char *ui_base(const char *p);

/* update popup (libwiiupdate) */
void ui_update_check(const char *owner, const char *repo, const char *version);
#endif
