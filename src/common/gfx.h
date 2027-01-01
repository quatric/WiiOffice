#ifndef GFX_H
#define GFX_H
#include <gccore.h>

#define COL(r, g, b, a) ((u32)(((r) << 24) | ((g) << 16) | ((b) << 8) | (a)))
#define RGB(r, g, b)    COL(r, g, b, 255)

/* faces: family*4 + (bold?1:0) + (italic?2:0); family 0 = sans, 1 = serif */
#define FACE(fam, b, i) ((fam) * 4 + ((b) ? 1 : 0) + ((i) ? 2 : 0))

int gfx_init(const char *fontdir); /* 0 on success */
void gfx_begin(void);
void gfx_end(void);
int gfx_w(void);
int gfx_h(void);
void gfx_rect(float x, float y, float w, float h, u32 c);
void gfx_frame(float x, float y, float w, float h, u32 c);
void gfx_line(float x1, float y1, float x2, float y2, u32 c);
void gfx_poly(const float *xy, int n, u32 c); /* convex, filled */
void gfx_clip(int x, int y, int w, int h);
void gfx_unclip(void);
void gfx_unclip_screen(void);     /* the whole screen, margin included: for the on-screen keyboard */
void gfx_pointer(int *x, int *y); /* screen pointer position to canvas position */

/* Layout-side metrics: advance in em units, independent of zoom */
float gfx_adv_em(int face, u32 cp);
float gfx_ascent_em(int face);
float gfx_descent_em(int face);

/* Draw one glyph at pixel size px, pen at (x, baseline). Returns pixel advance. */
float gfx_glyph(int face, int px, u32 cp, float x, float baseline, u32 color);
/* UI text helpers (UTF-8). */
float gfx_text(int face, int px, const char *s, float x, float baseline, u32 color);
float gfx_text_w(int face, int px, const char *s);
u32 gfx_utf8_next(const char **p);

/* Printing: draw into rows y0..y0+rows of a page of width x page_h RGB pixels. */
void gfx_soft_begin(u8 *rgb, int width, int y0, int rows, int page_h);
void gfx_soft_view(float scale, float ox, float oy); /* drawing units to page pixels */
void gfx_soft_end(void);
void gfx_soft_free(void); /* after the job */
#endif
