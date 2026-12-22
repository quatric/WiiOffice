/* The keyboard shortcut sheet (F1) shared by the three apps. */
#ifndef HELP_H
#define HELP_H
#include "gfx.h"

typedef struct {
    const char *keys, *what;
} HelpRow;

/* rows of the current page; any click or key closes it, Left/Right turn the page */
void help_draw(const char *title, u32 accent, const HelpRow *rows, int n, int page);
int help_pages(int n);
#endif
