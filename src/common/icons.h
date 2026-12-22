/* Ribbon and toolbar icons, drawn with rectangles and polygons. (x, y) is the top left corner. */
#ifndef ICONS_H
#define ICONS_H
#include "gfx.h"

enum { IC_SAVE, IC_UNDO, IC_REDO };

void icon_qat(int which, float x, float y, u32 c);      /* 14x14, title bar */
void icon_paste(float x, float y);                      /* 24x30 */
void icon_pagebreak(float x, float y);                  /* 30x36 */
void icon_find(float x, float y, u32 c);                /* 22x22 */
void icon_replace(float x, float y);                    /* 24x22 */
void icon_selectall(float x, float y);                  /* 22x22 */
void icon_wordcount(float x, float y);                  /* 24x24 */
void icon_calendar(float x, float y);                   /* 24x24 */
void icon_keyboard(float x, float y);                   /* 30x18 */
void icon_pie(float x, float y, float r);               /* centre (x, y) */
#endif
