#ifndef PRINT_H
#define PRINT_H

/*
 * Draws one page (from 0) of width x height pixels with the gfx calls, after
 * choosing its units with gfx_soft_view.  It may be called many times for a
 * page, a band at a time.
 */
typedef void (*PrintDraw)(void *user, int page, int width, int height);

/*
 * The print screen: printer selector and settings, over whatever the app
 * shows.  Returns when the user closes it.  Call it between frames.
 */
void print_screen(const char *title, int pages, int current, int a4, PrintDraw draw, void *user);

#endif
