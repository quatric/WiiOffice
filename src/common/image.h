/* PNG and JPEG pictures, decoded once and kept for drawing. */
#ifndef IMAGE_H
#define IMAGE_H
#include <gccore.h>

/* draw the picture held in these file bytes into the box; 0 when it cannot be read */
int image_draw(const u8 *data, long n, float x, float y, float w, float h);
/* the same, turned so many quarter turns clockwise; x, y, w, h is the box it ends up in */
int image_draw_turned(const u8 *data, long n, float x, float y, float w, float h, int turn);
/* and with its sides cut off: left, top, right, bottom of the picture before turning, in 100000ths of it */
int image_draw_cropped(const u8 *data, long n, float x, float y, float w, float h, int turn, const int *crop);
/* the picture's size in pixels; 0 when it cannot be read */
/* which way up a camera says a photograph goes: the Exif orientation, 1 (as stored) to 8 */
int image_turn(const u8 *data, long n);
int image_size(const u8 *data, long n, int *w, int *h);
void image_flush(void);
#endif
