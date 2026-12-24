#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <wiiuse/wpad.h>
#include <wiiosk.h>
#include <wiiosk_input_wii.h>
#include <wiiupdate.h>
#include "ui.h"
#include "ribscroll.h"
#include "icons.h"

UIState ui;
UITheme ui_theme = {RGB(43, 87, 154), RGB(30, 64, 120), RGB(213, 225, 242), RGB(163, 189, 227), RGB(98, 142, 205)};

static void (*handler)(int, int);
static const char *toast;
static int toast_ttl;
void ui_toast(const char *m)
{
    toast = m;
    toast_ttl = 180;
}
int ui_toast_up(void)
{
    return toast_ttl > 0;
}

const char *ui_toast_get(void)
{
    if (toast_ttl > 0) {
        toast_ttl--;
        return toast;
    }
    return NULL;
}

static int prev_held;
void ui_init(void)
{
    memset(&ui, 0, sizeof ui);
    prev_held = 1; /* a button still held from the previous screen is not a new click */
}
void ui_set_handler(void (*fn)(int, int))
{
    handler = fn;
}

/* ------------------------------------------------------------ input */
static input_key_event rep_ev;
static int rep_on, rep_cnt;
static input_key_event keyq[16];
static int kq_n;

static int kq_pos;

void ui_begin(void)
{
    INPUT_Update();
    ui.frame++;
    ui.down = INPUT_ButtonsDown();
    ui.bheld = INPUT_ButtonsHeld();
    int mb = INPUT_MouseButtonsHeld();
    int held = (ui.bheld & WPAD_BUTTON_A) || (mb & INPUT_MOUSE_LEFT);
    ui.click_raw = held && !prev_held;
    ui.rel = !held && prev_held;
    ui.held = held;
    prev_held = held;
    ui.cursor_on = INPUT_CursorActive();
    if (ui.cursor_on) {
        int ix, iy;
        INPUT_CursorPosition(&ix, &iy);
        gfx_pointer(&ix, &iy);
        ui.mx = ix;
        ui.my = iy;
    }
    int dx, dy, w = 0;
    INPUT_MouseDelta(&dx, &dy, &w);
    ui.wheel = w;
    u8 m = INPUT_KeyModifiers();
    ui.shift = m & INPUT_MOD_SHIFT;
    ui.ctrl = m & INPUT_MOD_CTRL;
    /* keyboard events + auto-repeat */
    input_key_event ev;
    kq_n = 0;
    kq_pos = 0;
    if (ui_osk_active()) rep_on = 0;
    while (INPUT_KeyPop(&ev)) {
        if (kq_n < 16) keyq[kq_n++] = ev;
        rep_ev = ev;
        rep_on = 1;
        rep_cnt = 0;
    }
    if (rep_on) {
        if (!INPUT_KeyHeld(rep_ev.code))
            rep_on = 0;
        else if (++rep_cnt > 20 && rep_cnt % 3 == 0 && kq_n < 16)
            keyq[kq_n++] = rep_ev;
    }
    gfx_begin();
    gfx_rect(0, 0, gfx_w(), gfx_h(), C_WORK);
    ui.click = ui.click_raw;
}

int ui_key(input_key_event *ev)
{
    if (ui_osk_active()) return 0; /* the keys are for the box being typed in, see osk_run */
    if (kq_pos >= kq_n) {
        kq_pos = 0;
        kq_n = 0;
        return 0;
    }
    *ev = keyq[kq_pos++];
    return 1;
}

void ui_consume(void)
{
    ui.click = 0;
    ui.click_raw = 0;
}

/* -------------------------------------------------------- widgets */
int ui_hover(float x, float y, float w, float h)
{
    return ui.cursor_on && ui.mx >= x && ui.mx < x + w && ui.my >= y && ui.my < y + h;
}

float ui_cx(int face, int px, const char *s, float x, float w)
{
    return x + (w - gfx_text_w(face, px, s)) / 2;
}

int ui_btn(float x, float y, float w, float h, const char *label, int face, int px, int active, int enabled)
{
    ribscroll_mark(x + w);
    int hv = enabled && ui_hover(x, y, w, h);
    if (active) {
        gfx_rect(x, y, w, h, hv ? ui_theme.press : ui_theme.light);
        gfx_frame(x, y, w, h, ui_theme.accent);
    } else if (hv) {
        gfx_rect(x, y, w, h, ui.held ? ui_theme.press : ui_theme.light);
        gfx_frame(x, y, w, h, ui_theme.press);
    }
    u32 col = enabled ? C_TEXT : RGB(160, 160, 160);
    if (label) gfx_text(face, px, label, ui_cx(face, px, label, x, w), y + (h + px * 0.7f) / 2, col);
    if (hv && ui.click) {
        ui_consume();
        return 1;
    }
    return 0;
}

void ui_vsep(float x, float y, float h)
{
    gfx_line(x, y, x, y + h, C_LINE);
}

void ui_group_label(float x, float w, const char *s)
{
    gfx_text(0, 10, s, x + (w - gfx_text_w(0, 10, s)) / 2, TITLE_H + TAB_H + RIB_H - 4, RGB(100, 100, 100));
}

/* ------------------------------------------------------- chrome */
int ui_titlebar(const char *title, const char **tabs, int n, int cur, int backstage, int can_undo, int can_redo,
                int *qa)
{
    float W = gfx_w();
    int clicked = -1;
    gfx_rect(0, 0, W, TITLE_H + TAB_H, ui_theme.main);
    if (qa) *qa = 0;
    if (ui_btn(4, 2, 22, 18, NULL, 0, 10, 0, 1) && qa) *qa = 1;
    if (ui_btn(28, 2, 22, 18, NULL, 0, 10, 0, can_undo) && qa) *qa = 2;
    if (ui_btn(52, 2, 22, 18, NULL, 0, 10, 0, can_redo) && qa) *qa = 3;
    icon_qat(IC_SAVE, 8, 4, C_WHITE);
    icon_qat(IC_UNDO, 32, 4, can_undo ? C_WHITE : COL(255, 255, 255, 100));
    icon_qat(IC_REDO, 56, 4, can_redo ? C_WHITE : COL(255, 255, 255, 100));
    gfx_text(0, 12, title, ui_cx(0, 12, title, 0, W), 16, C_WHITE);
    if (ui_btn(W - 26, 2, 22, 18, NULL, 0, 10, 0, 1) && qa) *qa = 4;
    gfx_text(FACE(0, 1, 0), 14, "?", W - 19, 16, C_WHITE);
    float tx = 4;
    for (int i = 0; i < n; i++) {
        float w = gfx_text_w(0, 12, tabs[i]) + 22, ty = TITLE_H;
        int sel = i == cur && !backstage, hv = ui_hover(tx, ty, w, TAB_H);
        if (i == 0) {
            gfx_rect(tx, ty, w, TAB_H, hv ? ui_theme.accent : ui_theme.dark);
            gfx_text(0, 12, tabs[i], tx + 11, ty + 15, C_WHITE);
        } else if (sel) {
            gfx_rect(tx, ty + 2, w, TAB_H - 2, C_RIBBON);
            gfx_text(0, 12, tabs[i], tx + 11, ty + 15, ui_theme.main);
        } else {
            if (hv) gfx_rect(tx, ty + 2, w, TAB_H - 2, ui_theme.accent);
            gfx_text(0, 12, tabs[i], tx + 11, ty + 15, C_WHITE);
        }
        if (hv && ui.click) {
            ui_consume();
            clicked = i;
        }
        tx += w + 2;
    }
    return clicked;
}

void ui_ribbon_bg(void)
{
    float ry = TITLE_H + TAB_H;
    gfx_rect(0, ry, gfx_w(), RIB_H, C_RIBBON);
    gfx_line(0, ry + RIB_H - 1, gfx_w(), ry + RIB_H - 1, C_LINE);
}

void ui_statusbar_bg(void)
{
    gfx_rect(0, gfx_h() - STATUS_H, gfx_w(), STATUS_H, ui_theme.main);
}

/* -------------------------------------------------------- popup */
typedef struct {
    char label[40];
    int cmd, arg;
    u32 sw;
    int face;
} PItem;
#define POPUP_ROWS 20 /* a longer menu is shown a page at a time */
static PItem pitems[320];
static int pn, ppage;
static int psel = -1; /* the row the arrow keys are on */
static float ppx, ppy;
void ui_popup_open(float x, float y)
{
    ppx = x;
    ppy = y;
    pn = ppage = 0;
    psel = -1;
}
void ui_popup_add(const char *l, int cmd, int arg, u32 sw, int face)
{
    if (pn >= 320) return;
    snprintf(pitems[pn].label, sizeof pitems[pn].label, "%s", l);
    pitems[pn].cmd = cmd;
    pitems[pn].arg = arg;
    pitems[pn].sw = sw;
    pitems[pn].face = face;
    pn++;
}
void ui_popup_close(void)
{
    pn = ppage = 0;
    psel = -1;
}
int ui_popup_active(void)
{
    return pn > 0;
}

void ui_popup_key(int code)
{
    if (!pn) return;
    if (code == 0x29) {
        ui_popup_close();
    } else if (code == 0x51 || code == 0x52) {
        psel = psel < 0 ? (code == 0x51 ? 0 : pn - 1) : (psel + (code == 0x51 ? 1 : pn - 1)) % pn;
        if (pn > POPUP_ROWS) ppage = psel / (POPUP_ROWS - 1);
    } else if ((code == 0x28 || code == 0x58) && psel >= 0 && psel < pn) {
        int c = pitems[psel].cmd, a = pitems[psel].arg;
        ui_popup_close();
        if (handler) handler(c, a);
    }
}

static void popup_draw(void)
{
    if (!pn) return;
    int rh = 20, paged = pn > POPUP_ROWS;
    int from = paged ? ppage * (POPUP_ROWS - 1) : 0;
    int rows = !paged ? pn : pn - from < POPUP_ROWS - 1 ? pn - from : POPUP_ROWS - 1;
    float h = (rows + paged) * rh + 4, w = 90;
    for (int i = 0; i < pn; i++) {
        float t = gfx_text_w(pitems[i].face, 12, pitems[i].label) + 40;
        if (t > w) w = t;
    }
    if (ppx + w > gfx_w()) ppx = gfx_w() - w - 2;
    if (ppy + h > gfx_h()) ppy = gfx_h() - h - 2;
    gfx_rect(ppx + 2, ppy + 2, w, h, COL(0, 0, 0, 60));
    gfx_rect(ppx, ppy, w, h, C_WHITE);
    gfx_frame(ppx, ppy, w, h, RGB(171, 171, 171));
    int hit = -1;
    for (int i = from; i < from + rows; i++) {
        float y = ppy + 2 + (i - from) * rh;
        int over = ui_hover(ppx + 1, y, w - 2, rh);
        if (over || i == psel) gfx_rect(ppx + 1, y, w - 2, rh, ui_theme.light);
        if (over && ui.click_raw) hit = i;
        int sw = pitems[i].sw != 0xFFFFFFFF;
        if (sw) {
            gfx_rect(ppx + 6, y + 4, 12, 12, (pitems[i].sw << 8) | 255);
            gfx_frame(ppx + 6, y + 4, 12, 12, RGB(120, 120, 120));
        }
        gfx_text(pitems[i].face, 12, pitems[i].label, ppx + (sw ? 24 : 8), y + 14, C_TEXT);
    }
    int more = 0;
    if (paged) { /* the last row turns to the next page */
        float y = ppy + 2 + rows * rh;
        if (ui_hover(ppx + 1, y, w - 2, rh)) {
            gfx_rect(ppx + 1, y, w - 2, rh, ui_theme.light);
            more = ui.click_raw;
        }
        gfx_text(0, 12, "More...", ppx + 8, y + 14, C_TEXT);
    }
    if (more) {
        ui_consume();
        ppage = from + rows < pn ? ppage + 1 : 0;
        psel = -1;
    } else if (ui.click_raw) {
        ui_consume();
        if (hit >= 0) {
            int c = pitems[hit].cmd, a = pitems[hit].arg;
            pn = 0;
            psel = -1;
            if (handler) handler(c, a);
        } else
            pn = 0;
    }
}

/* -------------------------------------------------------- modal */
static struct {
    int active;
    char title[48], text[96];
    const char *b[3];
    void (*done)(int);
} modal;
void ui_modal(const char *title, const char *text, const char *b1, const char *b2, const char *b3, void (*done)(int))
{
    modal.active = 1;
    modal.done = done;
    snprintf(modal.title, sizeof modal.title, "%s", title);
    snprintf(modal.text, sizeof modal.text, "%s", text);
    modal.b[0] = b1;
    modal.b[1] = b2;
    modal.b[2] = b3;
}
int ui_modal_active(void)
{
    return modal.active;
}

void ui_modal_key(int code, int ch)
{
    int res = -1;
    if (!modal.active) return;
    if (code == 0x28 || code == 0x58)
        res = 0;
    else if (code == 0x29)
        res = modal.b[2] ? 2 : modal.b[1] ? 1 : 0;
    else if (modal.b[2] && (ch == 'd' || ch == 'D' || ch == 'n' || ch == 'N'))
        res = 1;
    if (res < 0) return;
    void (*d)(int) = modal.done;
    modal.active = 0;
    if (d) d(res);
}

static void modal_draw(void)
{
    if (!modal.active) return;
    float W = gfx_w(), H = gfx_h(), w = 380, h = 110, x = (W - w) / 2, y = (H - h) / 2;
    gfx_rect(0, 0, W, H, COL(0, 0, 0, 110));
    gfx_rect(x, y, w, h, C_WHITE);
    gfx_frame(x, y, w, h, ui_theme.main);
    gfx_rect(x, y, w, 22, ui_theme.main);
    gfx_text(0, 12, modal.title, x + 8, y + 16, C_WHITE);
    gfx_text(0, 12, modal.text, x + 14, y + 52, C_TEXT);
    int n = 0;
    while (n < 3 && modal.b[n])
        n++;
    int res = -1;
    for (int i = 0; i < n; i++)
        if (ui_btn(x + (w - n * 100 + 10) / 2 + i * 100, y + h - 34, 90, 24, modal.b[i], 0, 12, 0, 1)) res = i;
    if (res >= 0) {
        void (*d)(int) = modal.done;
        modal.active = 0;
        if (d) d(res);
    }
}

/* ---------------------------------------------------------- OSK */
static osk_keyboard *osk;
static void (*osk_done)(const char *);
void ui_osk(const char *title, const char *initial, unsigned flags, int maxc, void (*done)(const char *))
{
    ui_osk_cancel();
    osk_config cfg;
    OSK_DefaultConfig(&cfg);
    cfg.title = title;
    cfg.initial = initial;
    cfg.max_chars = maxc;
    cfg.layout = OSK_SystemLayout();
    cfg.flags = flags | OSK_FLAG_GX_READY | OSK_FLAG_PREDICT_OFF | (gfx_w() > 640 ? OSK_FLAG_WIDESCREEN : 0);
    cfg.screen_width = gfx_w();
    cfg.screen_height = gfx_h();
    osk = OSK_Create(&cfg);
    osk_done = done;
}
int ui_osk_active(void)
{
    return osk != NULL;
}
void ui_osk_cancel(void)
{
    if (osk) {
        OSK_Destroy(osk);
        osk = NULL;
    }
}

void ui_osk_key(osk_input *in, const input_key_event *ev)
{
    u32 cp = 0;
    switch (ev->code) {
    case 0x28: /* Enter: a new line, or OK */
    case 0x58:
        cp = '\n';
        break;
    case 0x2B: /* Tab: an indent, two spaces */
        if (in->text_count + 2 <= OSK_INPUT_MAX_TEXT)
            in->text[in->text_count++] = ' ', in->text[in->text_count++] = ' ';
        break;
    case 0x29:
        in->down |= OSK_BTN_CANCEL;
        break;
    case 0x2A:
        in->down |= OSK_BTN_BACKSPACE;
        break;
    case 0x4C:
        in->down |= OSK_BTN_DELETE;
        break;
    case 0x50:
        in->down |= OSK_BTN_CARET_LEFT;
        break;
    case 0x4F:
        in->down |= OSK_BTN_CARET_RIGHT;
        break;
    case 0x4A:
        in->down |= OSK_BTN_CARET_HOME;
        break;
    case 0x4D:
        in->down |= OSK_BTN_CARET_END;
        break;
    default:
        if ((u8)ev->ch >= 32 && ev->ch != 127 && !(ev->mods & (INPUT_MOD_CTRL | INPUT_MOD_ALT | INPUT_MOD_GUI)))
            cp = (u8)ev->ch;
    }
    if (cp && in->text_count < OSK_INPUT_MAX_TEXT) in->text[in->text_count++] = cp;
}

static void osk_run(void)
{
    if (!osk) return;
    osk_input in;
    OSK_ReadInputWii(&in);
    while (kq_pos < kq_n)
        ui_osk_key(&in, &keyq[kq_pos++]);
    osk_status st = OSK_Update(osk, &in);
    gfx_unclip_screen();
    OSK_Draw(osk);
    gfx_begin(); /* the pointer is drawn next: take the vertex format, projection and clip back */
    if (st != OSK_STATUS_EDITING) {
        static char buf[2048];
        buf[0] = 0;
        if (st == OSK_STATUS_DONE) OSK_CopyText(osk, buf, sizeof buf);
        OSK_Destroy(osk);
        osk = NULL;
        if (st == OSK_STATUS_DONE && osk_done) osk_done(buf);
    }
}

/* ----------------------------------------------------- overlays */
int ui_overlay_active(void)
{
    return pn || modal.active || osk;
}
void ui_layers_content(int overlay)
{
    ui.click = overlay ? 0 : ui.click_raw;
}

void ui_update_check(const char *o, const char *r, const char *v)
{
    if (WIIUPDATE_State() == WIIUPDATE_CHECKING) {
        ui_toast("Already checking for updates...");
        return;
    }
    WIIUPDATE_Start(o, r, v);
    ui_toast("Checking for updates...");
}

static void update_popup_draw(void)
{
    wiiupdate_popup pop;
    if (!WIIUPDATE_Popup(ui.down, &pop)) return;
    float W = gfx_w(), H = gfx_h(), w = 400, h = 120, x = (W - w) / 2, y = (H - h) / 2;
    gfx_rect(0, 0, W, H, COL(0, 0, 0, 110));
    gfx_rect(x, y, w, h, C_WHITE);
    gfx_frame(x, y, w, h, ui_theme.main);
    gfx_rect(x, y, w, 22, ui_theme.main);
    gfx_text(0, 12, pop.title, x + 8, y + 16, C_WHITE);
    gfx_text(0, 12, pop.text, x + 14, y + 46, C_TEXT);
    if (pop.detail && *pop.detail) gfx_text(0, 10, pop.detail, x + 14, y + 62, RGB(110, 110, 110));
    if (pop.progress >= 0) {
        gfx_frame(x + 14, y + 72, w - 28, 12, ui_theme.main);
        gfx_rect(x + 16, y + 74, (w - 32) * pop.progress / 100.0f, 8, ui_theme.main);
    }
    if (pop.hint && *pop.hint) gfx_text(0, 12, pop.hint, x + 14, y + h - 12, C_TEXT);
}

static void cursor_draw(void)
{
    if (!ui.cursor_on || osk) return; /* the keyboard draws its own pointer */
    for (int i = 0; i < 16; i++)
        gfx_rect(ui.mx, ui.my + i, 1 + i * 0.55f + 2, 1, C_BLACK);
    for (int i = 1; i < 14; i++)
        gfx_rect(ui.mx + 1, ui.my + i + 1, i * 0.55f, 1, C_WHITE);
}

void ui_end(void)
{
    gfx_unclip(); /* a clip left over from the content would hide the popups and the pointer */
    ui.click = ui.click_raw;
    popup_draw();
    modal_draw();
    update_popup_draw();
    osk_run();
    cursor_draw();
    gfx_end();
    if (WIIUPDATE_TakeNotice()) ui_toast("An update is available (File > Update).");
}

/* --------------------------------------------------- backstage */
int ui_backstage(const char **labels, int n, int sel)
{
    float H = gfx_h(), W = gfx_w();
    int res = -1;
    gfx_rect(0, 0, W, H, C_WHITE);
    gfx_rect(0, 0, 150, H, ui_theme.main);
    if (ui_btn(8, 8, 28, 24, "<", 0, 16, 0, 1)) res = -2;
    for (int i = 0; i < n; i++) {
        float y = 50 + i * 32;
        int hv = ui_hover(0, y, 150, 30);
        if (hv || i == sel) gfx_rect(0, y, 150, 30, i == sel ? ui_theme.dark : ui_theme.accent);
        gfx_text(0, 14, labels[i], 20, y + 20, C_WHITE);
        if (hv && ui.click) {
            ui_consume();
            res = i;
        }
    }
    return res;
}

/* --------------------------------------------------- scrollbar */
float ui_vscroll(float x, float y, float w, float h, float off, float total, float page, int *drag)
{
    gfx_rect(x, y, w, h, RGB(240, 240, 240));
    float frac = total > 0 ? page / total : 1;
    if (frac > 1) frac = 1;
    float th = h * frac;
    if (th < 24) th = 24;
    float range = h - th, maxo = total - page;
    if (maxo < 1) maxo = 1;
    float coff = off < 0 ? 0 : off > maxo ? maxo : off;
    float ty = y + (range > 0 ? coff / maxo * range : 0);
    int hv = ui_hover(x, y, w, h);
    gfx_rect(x + 2, ty, w - 4, th,
             (drag && *drag) || (hv && ui_hover(x, ty, w, th)) ? RGB(120, 120, 120) : RGB(193, 193, 193));
    if (ui.click && hv && drag) {
        *drag = 1;
        ui_consume();
    }
    if (drag && *drag) {
        if (!ui.held)
            *drag = 0;
        else if (range > 0) {
            off = (ui.my - y - th / 2) / range * maxo;
            if (off < 0) off = 0;
            if (off > maxo) off = maxo;
        }
    }
    return off;
}

/* --------------------------------------------------- files */
const char *ui_ext(const char *p)
{
    const char *d = strrchr(p, '.');
    return d ? d : "";
}
const char *ui_base(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

int ui_scan(const char *dir, const char *e1, const char *e2, char names[][64], int max)
{
    int n = 0;
    DIR *d = opendir(dir);
    if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < max) {
        const char *x = ui_ext(e->d_name);
        if (strcasecmp(x, e1) && !(e2 && !strcasecmp(x, e2))) continue;
        if (strlen(e->d_name) >= 64) continue;
        snprintf(names[n++], 64, "%s", e->d_name);
    }
    closedir(d);
    qsort(names, n, 64, (int (*)(const void *, const void *))strcasecmp); /* by name, not as the card has them */
    return n;
}
