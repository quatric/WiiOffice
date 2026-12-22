#include <math.h>
#include "icons.h"

#define GREY  RGB(90, 90, 90)
#define PAPER RGB(255, 255, 255)
#define BLUE  RGB(68, 114, 196)

static void box(float x, float y, float w, float h, u32 fill, u32 line)
{
    gfx_rect(x, y, w, h, fill);
    gfx_frame(x, y, w, h, line);
}

static void tri(float ax, float ay, float bx, float by, float cx, float cy, u32 c)
{
    float p[6] = {ax, ay, bx, by, cx, cy};
    gfx_poly(p, 3, c);
}

void icon_qat(int which, float x, float y, u32 c)
{
    if (which == IC_SAVE) { /* a floppy disk */
        gfx_frame(x + 1, y + 1, 12, 12, c);
        gfx_frame(x + 2, y + 2, 10, 10, c);
        gfx_rect(x + 4, y + 2, 6, 4, c);
        gfx_rect(x + 4, y + 8, 6, 5, c);
        return;
    }
    /* undo: a hooked arrow pointing left; redo is its mirror image */
    float m = which == IC_UNDO ? 1 : -1, o = which == IC_UNDO ? x : x + 14;
    tri(o + m * 1, y + 5, o + m * 6, y + 1, o + m * 6, y + 9, c);
    float ax = o + m * 5, bx = o + m * 12;
    gfx_rect(ax < bx ? ax : bx, y + 4, 7, 2, c);
    gfx_rect((m > 0 ? o + 11 : o - 13), y + 5, 2, 6, c);
    ax = o + m * 7, bx = o + m * 12;
    gfx_rect(ax < bx ? ax : bx, y + 10, 5, 2, c);
}

void icon_paste(float x, float y)
{
    box(x, y + 3, 20, 26, RGB(205, 160, 90), RGB(140, 100, 45));
    box(x + 5, y, 10, 6, RGB(170, 170, 170), GREY);
    box(x + 7, y + 9, 17, 21, PAPER, GREY);
    for (int i = 0; i < 4; i++)
        gfx_rect(x + 10, y + 13 + i * 4, 11, 1.5f, RGB(150, 150, 150));
}

void icon_pagebreak(float x, float y)
{
    box(x + 4, y, 22, 14, PAPER, GREY);
    box(x + 4, y + 22, 22, 14, PAPER, GREY);
    for (int i = 0; i < 5; i++)
        gfx_rect(x + i * 6, y + 17, 4, 2, BLUE);
}

static void ring(float x, float y, float r, float t, u32 c)
{
    for (int i = 0; i < 20; i++) {
        float a = i * 6.2832f / 20, b = (i + 1) * 6.2832f / 20;
        float p[8] = {x + cosf(a) * r,       y + sinf(a) * r,       x + cosf(b) * r,       y + sinf(b) * r,
                      x + cosf(b) * (r - t), y + sinf(b) * (r - t), x + cosf(a) * (r - t), y + sinf(a) * (r - t)};
        gfx_poly(p, 4, c);
    }
}

void icon_find(float x, float y, u32 c)
{
    ring(x + 9, y + 9, 8, 2.5f, c);
    float p[8] = {x + 13, y + 16, x + 16, y + 13, x + 22, y + 19, x + 19, y + 22};
    gfx_poly(p, 4, c);
}

void icon_replace(float x, float y)
{
    gfx_text(FACE(0, 1, 0), 11, "ab", x, y + 9, GREY);
    gfx_text(FACE(0, 1, 0), 11, "ac", x + 9, y + 22, BLUE);
    gfx_rect(x + 2, y + 12, 2, 7, BLUE);
    gfx_rect(x + 2, y + 17, 4, 2, BLUE);
    tri(x + 8, y + 18, x + 5, y + 15, x + 5, y + 21, BLUE);
}

void icon_selectall(float x, float y)
{
    for (int i = 0; i < 5; i++) {
        gfx_rect(x + i * 5, y, 3, 1.5f, GREY);
        gfx_rect(x + i * 5, y + 20, 3, 1.5f, GREY);
        gfx_rect(x, y + i * 5, 1.5f, 3, GREY);
        gfx_rect(x + 22, y + i * 5, 1.5f, 3, GREY);
    }
    for (int i = 0; i < 3; i++)
        gfx_rect(x + 4, y + 5 + i * 5, 15, 3, RGB(153, 201, 239));
}

void icon_wordcount(float x, float y)
{
    box(x + 1, y, 22, 24, PAPER, GREY);
    gfx_text(FACE(0, 1, 0), 10, "123", x + 3, y + 15, BLUE);
}

void icon_calendar(float x, float y)
{
    box(x, y + 2, 24, 22, PAPER, GREY);
    gfx_rect(x, y + 2, 24, 6, RGB(200, 70, 50));
    gfx_rect(x + 5, y, 2, 5, GREY);
    gfx_rect(x + 17, y, 2, 5, GREY);
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            gfx_rect(x + 3 + c * 5, y + 11 + r * 4, 3, 2, BLUE);
}

void icon_keyboard(float x, float y)
{
    box(x, y, 30, 18, PAPER, GREY);
    for (int r = 0; r < 2; r++)
        for (int c = 0; c < 6; c++)
            gfx_rect(x + 3 + c * 4.3f, y + 3 + r * 4, 3, 2.5f, GREY);
    gfx_rect(x + 8, y + 12, 14, 2.5f, GREY);
}

void icon_pie(float x, float y, float r)
{
    static const u32 col[3] = {RGB(68, 114, 196), RGB(237, 125, 49), RGB(165, 165, 165)};
    static const float end[3] = {0.55f, 0.82f, 1.0f};
    float a = -1.5708f;
    for (int s = 0, i = 0; s < 3; s++)
        for (; i < (int)(end[s] * 24 + 0.5f); i++) {
            float b = a + 6.2832f / 24;
            tri(x, y, x + cosf(a) * r, y + sinf(a) * r, x + cosf(b) * r, y + sinf(b) * r, col[s]);
            a = b;
        }
}
