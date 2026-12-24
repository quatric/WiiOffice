#include <stdio.h>
#include "help.h"

#define ROWS 17
#define PER  (ROWS * 2)

int help_pages(int n)
{
    return (n + PER - 1) / PER;
}

void help_draw(const char *title, u32 accent, const HelpRow *rows, int n, int page)
{
    float W = gfx_w(), H = gfx_h(), x = 24, y = 24, w = W - 48, h = H - 48;
    gfx_rect(0, 0, W, H, COL(0, 0, 0, 140));
    gfx_rect(x, y, w, h, RGB(255, 255, 255));
    gfx_rect(x, y, w, 30, accent);
    gfx_text(FACE(0, 1, 0), 15, title, x + 12, y + 20, RGB(255, 255, 255));
    for (int i = 0; i < PER && page * PER + i < n; i++) {
        const HelpRow *r = &rows[page * PER + i];
        float cx = x + 14 + (i / ROWS) * (w / 2), cy = y + 52 + (i % ROWS) * 20;
        gfx_text(FACE(0, 1, 0), 12, r->keys, cx, cy, accent);
        /* on a 4:3 screen the columns are narrow: move past long keys, and set the words smaller to fit */
        float at = gfx_text_w(FACE(0, 1, 0), 12, r->keys) + 8;
        if (at < 130) at = 130;
        float room = w / 2 - at - 20;
        int px = 12;
        while (px > 8 && gfx_text_w(0, px, r->what) > room)
            px--;
        gfx_text(0, px, r->what, cx + at, cy, RGB(60, 60, 60));
    }
    char t[80];
    snprintf(t, sizeof t,
             help_pages(n) > 1 ? "Page %d of %d  -  Left/Right: more   Esc or click: close" : "Esc or click: close",
             page + 1, help_pages(n));
    gfx_text(0, 11, t, x + 14, y + h - 10, RGB(120, 120, 120));
}
