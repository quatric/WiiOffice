/* PNG and JPEG pictures, decoded once and kept for drawing. */
#ifndef IMAGE_H
#define IMAGE_H
#include <gccore.h>

/* draw the picture held in these file bytes into the box; 0 when it cannot be read */
int image_draw(const u8 *data, long n, float x, float y, float w, float h);
/* the picture's size in pixels; 0 when it cannot be read */
int image_size(const u8 *data, long n, int *w, int *h);
void image_flush(void);
#endif
