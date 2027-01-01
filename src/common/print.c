#include <errno.h>
#include <gccore.h>
#include <network.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <input_printer.h>
#include <wiiosk.h>
#include <wiiuse/wpad.h>

#include "gfx.h"
#include "print.h"
#include "ui.h"

#define BAND 128

enum { ROW_PRINT = PRN_ITEMS, ROW_ADDRESS, ROW_SEARCH, ROW_CLOSE, NROWS };

static PRN_Dialog dlg; /* found printers and settings last for the session */
static int dlg_used;
static char status[128];
static int added;

typedef struct {
    PrintDraw draw;
    void *user;
    u8 *band;
    int page, y0, rows, w, h;
} Job;

static int page_row(void *user, int page, int y, u8 *rgb, int width)
{
    Job *j = user;
    if (page != j->page || y < j->y0 || y >= j->y0 + j->rows) {
        j->page = page;
        j->y0 = y;
        j->rows = j->h - y < BAND ? j->h - y : BAND;
        gfx_soft_begin(j->band, width, y, j->rows, j->h);
        j->draw(j->user, page, width, j->h);
        gfx_soft_end();
    }
    memcpy(rgb, j->band + (size_t)(y - j->y0) * width * 3, (size_t)width * 3);
    return 0;
}

static int network_up(void)
{
    static int up;
    if (up) return 1;
    int r = -EAGAIN;
    for (int i = 0; i < 200 && r == -EAGAIN; i++) {
        r = net_init();
        if (r == -EAGAIN) usleep(100000);
    }
    up = r >= 0;
    return up;
}

static void add_address(const char *text)
{
    if (!network_up())
        snprintf(status, sizeof status, "No network connection.");
    else if (PRN_DialogAdd(&dlg, text) != PRN_OK)
        snprintf(status, sizeof status, "Type an address like 192.168.1.20");
    else
        status[0] = 0;
    added = 1;
}

static void draw_screen(const char *title, int sel)
{
    static const char *buttons[] = {"Print", "Add printer by IP address", "Search again", "Close"};
    float W = gfx_w(), H = gfx_h();
    float pw = 440, ph = 70 + NROWS * 30 + 40, px = (W - pw) / 2, py = (H - ph) / 2;
    gfx_rect(px, py, pw, ph, C_WHITE);
    gfx_frame(px, py, pw, ph, C_LINE);
    gfx_rect(px, py, pw, 36, RGB(68, 68, 68));
    gfx_text(1, 18, title, px + 14, py + 24, C_WHITE);
    for (int i = 0; i < NROWS; i++) {
        float y = py + 46 + i * 30 + (i >= ROW_PRINT ? 10 : 0);
        char line[96];
        if (i == sel) gfx_rect(px + 8, y, pw - 16, 28, RGB(205, 224, 247));
        if (i < PRN_ITEMS) {
            PRN_DialogText(&dlg, i, line, sizeof line);
            gfx_text(0, 16, "<", px + 16, y + 20, C_TEXT);
            gfx_text(0, 16, line, px + 40, y + 20, C_BLACK);
            gfx_text(0, 16, ">", px + pw - 26, y + 20, C_TEXT);
        } else {
            gfx_text(i == ROW_PRINT ? 1 : 0, 16, buttons[i - ROW_PRINT], px + 40, y + 20, C_BLACK);
        }
    }
    gfx_text(0, 14, status, px + 14, py + ph - 14, C_TEXT);
}

/* one frame with the screen and a message, ahead of a call that blocks */
static void show(const char *title, int sel, const char *msg)
{
    snprintf(status, sizeof status, "%s", msg);
    for (int i = 0; i < 2; i++) {
        ui_begin();
        draw_screen(title, sel);
        ui_end();
    }
}

static void search(const char *title)
{
    show(title, ROW_SEARCH, "Looking for printers...");
    if (!network_up()) {
        snprintf(status, sizeof status, "No network connection.");
        return;
    }
    int n = PRN_DialogSearch(&dlg, 4000);
    if (n <= 0)
        snprintf(status, sizeof status, "No printer found. Add one by its IP address.");
    else
        status[0] = 0;
}

static void do_print(const char *title, PrintDraw draw, void *user)
{
    Job j = {draw, user, NULL, -1, 0, 0, 0, 0};
    PRN_DialogPageSize(&dlg, &j.w, &j.h);
    if (!dlg.count) {
        snprintf(status, sizeof status, "Choose a printer first.");
        return;
    }
    j.band = malloc((size_t)j.w * BAND * 3);
    if (!j.band) {
        snprintf(status, sizeof status, "%s", PRN_ErrorText(PRN_ERR_MEM));
        return;
    }
    show(title, ROW_PRINT, "Printing...");
    int err = PRN_DialogPrint(&dlg, page_row, &j);
    gfx_soft_free();
    free(j.band);
    snprintf(status, sizeof status, "%s", PRN_ErrorText(err));
}

void print_screen(const char *title, int pages, int current, int a4, PrintDraw draw, void *user)
{
    int sel = ROW_PRINT, open = 1;
    if (!dlg_used) {
        PRN_DialogInit(&dlg, pages, current);
        dlg.options.paper = a4 ? PRN_A4 : PRN_LETTER;
        dlg_used = 1;
    }
    dlg.pages = pages > 0 ? pages : 1;
    dlg.page = current >= 0 && current < dlg.pages ? current : 0;
    if (dlg.pages == 1) dlg.current_only = 0;
    ui_init(); /* a button still held from the menu is not a click */
    status[0] = 0;
    if (!dlg.count) search(title);

    while (open) {
        int act = -1, dir = 1;
        ui_begin();
        float W = gfx_w(), H = gfx_h();
        float pw = 440, ph = 70 + NROWS * 30 + 40, px = (W - pw) / 2, py = (H - ph) / 2;
        if (!ui_osk_active()) {
            input_key_event ev;
            for (int i = 0; i < NROWS; i++) {
                float y = py + 46 + i * 30 + (i >= ROW_PRINT ? 10 : 0);
                if (ui.cursor_on && ui_hover(px + 8, y, pw - 16, 28)) {
                    sel = i;
                    if (ui.click) {
                        act = i;
                        dir = ui.mx < px + 40 ? -1 : 1;
                    }
                }
            }
            if (ui.down & WPAD_BUTTON_UP) sel = (sel + NROWS - 1) % NROWS;
            if (ui.down & WPAD_BUTTON_DOWN) sel = (sel + 1) % NROWS;
            if (ui.down & WPAD_BUTTON_LEFT) act = sel, dir = -1;
            if (ui.down & WPAD_BUTTON_RIGHT) act = sel;
            if ((ui.down & WPAD_BUTTON_A) && !ui.cursor_on) act = sel;
            if (ui.down & (WPAD_BUTTON_B | WPAD_BUTTON_HOME)) open = 0;
            while (ui_key(&ev)) {
                if (ev.code == 0x52)
                    sel = (sel + NROWS - 1) % NROWS; /* up */
                else if (ev.code == 0x51)
                    sel = (sel + 1) % NROWS; /* down */
                else if (ev.code == 0x50)
                    act = sel, dir = -1; /* left */
                else if (ev.code == 0x4F || ev.code == 0x28)
                    act = sel; /* right, Enter */
                else if (ev.code == 0x29)
                    open = 0; /* Esc */
            }
        }
        draw_screen(title, sel);
        ui_end();

        if (added) {
            added = 0;
            continue;
        }
        if (act == ROW_PRINT)
            do_print(title, draw, user);
        else if (act == ROW_ADDRESS)
            ui_osk("Printer IP address", "", OSK_FLAG_REQUIRE_TEXT, 21, add_address);
        else if (act == ROW_SEARCH) {
            dlg.count = dlg.sel = 0;
            search(title);
        } else if (act == ROW_CLOSE)
            open = 0;
        else if (act >= 0 && act < PRN_ITEMS) {
            if (act == PRN_ITEM_PRINTER && dlg.count > 1) show(title, sel, "Asking the printer...");
            PRN_DialogChange(&dlg, act, dir);
            status[0] = 0;
        }
    }
    /* let go of the buttons before the app sees them again */
    do {
        ui_begin();
        ui_end();
    } while (ui.held || ui.bheld);
}
