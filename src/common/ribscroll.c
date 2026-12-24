#include "gfx.h"
#include "ribscroll.h"

#define ARROW 20

static float furthest; /* the rightmost button drawn since the tab was begun */

void ribscroll_mark(float right)
{
    if (right > furthest) furthest = right;
}

static float most(const RibScroll *r)
{
    return r->wide > gfx_w() ? r->wide - gfx_w() : 0;
}

float ribscroll_begin(RibScroll *r, int tab, float top, float high, float mx, float my, int click, int *took)
{
    *took = 0;
    if (tab != r->tab) r->tab = tab, r->at = r->wide = 0;
    if (click && my >= top && my < top + high) {
        if (mx < ARROW && r->at > 0)
            r->at -= gfx_w() * 0.6f, *took = 1;
        else if (mx >= gfx_w() - ARROW && r->at < most(r))
            r->at += gfx_w() * 0.6f, *took = 1;
    }
    if (r->at > most(r)) r->at = most(r);
    if (r->at < 0) r->at = 0;
    furthest = 0;
    return r->at;
}

static void arrow(float x, float top, float high, const char *s)
{
    gfx_rect(x, top, ARROW, high - 1, RGB(225, 225, 225));
    gfx_text(0, 16, s, x + (ARROW - gfx_text_w(0, 16, s)) / 2, top + high / 2 + 6, RGB(40, 40, 40));
}

void ribscroll_end(RibScroll *r, float end, float top, float high)
{
    if (furthest > end) end = furthest;
    r->wide = end + r->at;
    r->wide = r->wide > gfx_w() ? r->wide + ARROW : r->wide; /* room to bring the last button clear of the arrow */
    if (r->at > 0) arrow(0, top, high, "<");
    if (r->at < most(r)) arrow(gfx_w() - ARROW, top, high, ">");
}
