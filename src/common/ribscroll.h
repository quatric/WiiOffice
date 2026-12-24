/* A ribbon wider than the screen, as on a 4:3 Wii (640 across rather than 854), is scrolled with an arrow at
 * either end. */
#ifndef WO_RIBSCROLL_H
#define WO_RIBSCROLL_H

typedef struct {
    int tab;
    float at, wide; /* how far it is scrolled, and how wide the whole tab turned out to be */
} RibScroll;

/* Before the tab is drawn, with the pointer and whether it was just clicked. Returns how far to move the tab left;
 * *took is set when the click was on an arrow and is not for anything underneath. */
float ribscroll_begin(RibScroll *r, int tab, float top, float high, float mx, float my, int click, int *took);
/* Every button says where its right edge is, so that the last one counts however the tab was laid out */
void ribscroll_mark(float right);
/* After it, with where its last button ended (as drawn, so already moved): the arrows go on top */
void ribscroll_end(RibScroll *r, float end, float top, float high);

#endif
