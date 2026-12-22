#include <grrlib.h>
#include <malloc.h>
#include <png.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <jpeglib.h>
#include "image.h"

#define SLOTS 8
#define MAXT  640 /* larger pictures are shrunk to fit a texture of this size */

typedef struct {
    const u8 *data;
    long n;
    u32 sum, used;
    int w, h;
    GRRLIB_texImg *tex;
} Pic;
static Pic pics[SLOTS];
static u32 clock_;

/* file bytes -> RGB or RGBA pixels */
static u8 *decode_png(const u8 *data, long n, int *w, int *h)
{
    png_image im;
    memset(&im, 0, sizeof im);
    im.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&im, data, n)) return NULL;
    im.format = PNG_FORMAT_RGBA;
    if (im.width > 2048 || im.height > 2048) {
        png_image_free(&im);
        return NULL;
    }
    u8 *out = malloc(PNG_IMAGE_SIZE(im));
    if (!out || !png_image_finish_read(&im, NULL, out, 0, NULL)) {
        png_image_free(&im);
        free(out);
        return NULL;
    }
    *w = im.width;
    *h = im.height;
    return out;
}

typedef struct {
    struct jpeg_error_mgr pub;
    jmp_buf out;
} JErr;

static void jpeg_fail(j_common_ptr c)
{
    longjmp(((JErr *)c->err)->out, 1);
}

static u8 *decode_jpeg(const u8 *data, long n, int *w, int *h)
{
    struct jpeg_decompress_struct c;
    JErr err;
    u8 *volatile out = NULL;
    c.err = jpeg_std_error(&err.pub);
    err.pub.error_exit = jpeg_fail;
    if (setjmp(err.out)) {
        jpeg_destroy_decompress(&c);
        free(out);
        return NULL;
    }
    jpeg_create_decompress(&c);
    jpeg_mem_src(&c, (unsigned char *)data, n);
    jpeg_read_header(&c, TRUE);
    c.out_color_space = JCS_RGB;
    c.scale_num = 1; /* a photograph is read at a fraction of its size */
    c.scale_denom = 1;
    while (c.scale_denom < 8 && (c.image_width / c.scale_denom > MAXT * 2 || c.image_height / c.scale_denom > MAXT * 2))
        c.scale_denom *= 2;
    jpeg_start_decompress(&c);
    int W = c.output_width, H = c.output_height;
    if (W > 2048 || H > 2048 || !(out = malloc((size_t)W * H * 4))) longjmp(err.out, 1);
    while (c.output_scanline < c.output_height) {
        u8 *row = out + (size_t)c.output_scanline * W * 4;
        JSAMPROW r = row;
        jpeg_read_scanlines(&c, &r, 1);
        for (int x = W - 1; x >= 0; x--) { /* RGB spread out to RGBA, in place */
            u8 R = row[x * 3], G = row[x * 3 + 1], B = row[x * 3 + 2];
            row[x * 4] = R, row[x * 4 + 1] = G, row[x * 4 + 2] = B, row[x * 4 + 3] = 255;
        }
    }
    jpeg_finish_decompress(&c);
    jpeg_destroy_decompress(&c);
    *w = W;
    *h = H;
    return out;
}

static Pic *pic_of(const u8 *data, long n)
{
    if (!data || n < 8) return NULL;
    u32 sum = 0;
    for (long i = 0; i < n; i += n / 64 + 1)
        sum = sum * 31 + data[i];
    Pic *old = &pics[0];
    for (int i = 0; i < SLOTS; i++) {
        Pic *p = &pics[i];
        if (p->data == data && p->n == n && p->sum == sum) {
            p->used = ++clock_;
            return p;
        }
        if (p->used < old->used) old = p;
    }
    if (old->tex) GRRLIB_FreeTexture(old->tex);
    memset(old, 0, sizeof *old);
    old->data = data;
    old->n = n;
    old->sum = sum;
    old->used = ++clock_;
    int W = 0, H = 0;
    u8 *px = data[0] == 0x89 ? decode_png(data, n, &W, &H) : data[0] == 0xFF ? decode_jpeg(data, n, &W, &H) : NULL;
    if (!px) return old; /* kept with no texture, so it is not tried again every frame */
    old->w = W;
    old->h = H;
    float k = 1;
    if (W > MAXT) k = (float)MAXT / W;
    if (H * k > MAXT) k = (float)MAXT / H;
    int tw = ((int)(W * k) + 3) & ~3, th = ((int)(H * k) + 3) & ~3;
    old->tex = GRRLIB_CreateEmptyTexture(tw, th);
    if (old->tex && old->tex->data) {
        for (int y = 0; y < th; y++) {
            const u8 *row = px + (size_t)(y * H / th) * W * 4;
            for (int x = 0; x < tw; x++) {
                const u8 *s = row + (x * W / tw) * 4;
                GRRLIB_SetPixelTotexImg(x, y, old->tex,
                                        ((u32)s[0] << 24) | ((u32)s[1] << 16) | ((u32)s[2] << 8) | s[3]);
            }
        }
        GRRLIB_FlushTex(old->tex);
    }
    free(px);
    return old;
}

int image_draw(const u8 *data, long n, float x, float y, float w, float h)
{
    Pic *p = pic_of(data, n);
    if (!p || !p->tex || !p->tex->data) return 0;
    GRRLIB_DrawImg(x, y, p->tex, 0, w / p->tex->w, h / p->tex->h, 0xFFFFFFFF);
    return 1;
}

int image_size(const u8 *data, long n, int *w, int *h)
{
    Pic *p = pic_of(data, n);
    if (!p || !p->w) return 0;
    *w = p->w;
    *h = p->h;
    return 1;
}

void image_flush(void)
{
    for (int i = 0; i < SLOTS; i++)
        if (pics[i].tex) GRRLIB_FreeTexture(pics[i].tex);
    memset(pics, 0, sizeof pics);
}
