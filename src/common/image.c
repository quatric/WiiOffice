#include <grrlib.h>
#include <malloc.h>
#include <png.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <jpeglib.h>
#include "image.h"
#include "gfx.h"
#include "pdfw.h"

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

int image_turn(const u8 *d, long n)
{
    if (n < 20 || d[0] != 0xFF || d[1] != 0xD8) return 1;
    for (long at = 2; at + 10 < n && d[at] == 0xFF && d[at + 1] != 0xDA;) {
        long len = (d[at + 2] << 8) | d[at + 3];
        if (len < 2 || at + 2 + len > n) break;
        if (d[at + 1] == 0xE1 && len >= 16 && !memcmp(d + at + 4, "Exif\0\0", 6)) {
            const u8 *t = d + at + 10; /* a TIFF file of its own, in either byte order */
            long size = len - 8;
            int little = t[0] == 'I';
#define TWO(i)  (little ? t[i] | (t[(i) + 1] << 8) : (t[i] << 8) | t[(i) + 1])
#define FOUR(i) (little ? TWO(i) | ((long)TWO((i) + 2) << 16) : ((long)TWO(i) << 16) | TWO((i) + 2))
            long ifd = FOUR(4);
            if (ifd < 8 || ifd > size - 2) break;
            int count = TWO(ifd);
            for (int i = 0; i < count; i++) {
                long e = ifd + 2 + i * 12L;
                if (e + 12 > size) break;
                if (TWO(e) == 0x112) {
                    int v = TWO(e + 8);
                    return v >= 1 && v <= 8 ? v : 1;
                }
            }
#undef TWO
#undef FOUR
            break;
        }
        at += 2 + len;
    }
    return 1;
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
    int turn = image_turn(data, n);
    int dw = turn >= 5 ? H : W, dh = turn >= 5 ? W : H; /* the size it is shown at */
    old->w = dw;
    old->h = dh;
    float k = 1;
    if (dw > MAXT) k = (float)MAXT / dw;
    if (dh * k > MAXT) k = (float)MAXT / dh;
    int tw = ((int)(dw * k) + 3) & ~3, th = ((int)(dh * k) + 3) & ~3;
    old->tex = GRRLIB_CreateEmptyTexture(tw, th);
    if (old->tex && old->tex->data) {
        for (int y = 0; y < th; y++) {
            int v = y * dh / th;
            for (int x = 0; x < tw; x++) {
                int u = x * dw / tw, sx = u, sy = v;
                switch (turn) { /* where that point is in the picture as stored */
                case 2:
                    sx = W - 1 - u;
                    break;
                case 3:
                    sx = W - 1 - u, sy = H - 1 - v;
                    break;
                case 4:
                    sy = H - 1 - v;
                    break;
                case 5:
                    sx = v, sy = u;
                    break;
                case 6:
                    sx = v, sy = H - 1 - u;
                    break;
                case 7:
                    sx = W - 1 - v, sy = H - 1 - u;
                    break;
                case 8:
                    sx = W - 1 - v, sy = u;
                    break;
                }
                const u8 *s = px + ((size_t)sy * W + sx) * 4;
                GRRLIB_SetPixelTotexImg(x, y, old->tex,
                                        ((u32)s[0] << 24) | ((u32)s[1] << 16) | ((u32)s[2] << 8) | s[3]);
            }
        }
        GRRLIB_FlushTex(old->tex);
    }
    free(px);
    return old;
}

int image_draw_cropped(const u8 *data, long n, float x, float y, float w, float h, int turn, const int *crop)
{
    float c[4]; /* left, top, right, bottom, as parts of the whole */
    int any = 0;
    for (int i = 0; i < 4; i++) {
        c[i] = crop && crop[i] > 0 ? crop[i] / 100000.0f : 0;
        any |= c[i] > 0;
    }
    if (!any || c[0] + c[2] > 0.99f || c[1] + c[3] > 0.99f) return image_draw_turned(data, n, x, y, w, h, turn);
    turn &= 3;
    if (gfx_pdf()) { /* the whole picture, made large enough that the part kept fills the box, and clipped to it */
        float d[4];
        for (int i = 0; i < 4; i++)
            d[i] = c[(i - turn + 4) & 3];
        float fw = w / (1 - d[0] - d[2]), fh = h / (1 - d[1] - d[3]);
        int e = image_turn(data, n);
        pdfw_clip_in(gfx_pdf(), x, y, w, h);
        pdfw_picture(gfx_pdf(), data, x - d[0] * fw, y - d[1] * fh, fw, fh,
                     turn + (e == 3   ? 2
                             : e == 6 ? 1
                             : e == 8 ? 3
                                      : 0));
        pdfw_clip_out(gfx_pdf());
        return 1;
    }
    Pic *p = pic_of(data, n);
    if (!p || !p->tex || !p->tex->data) return 0;
    /* a quad over the box, each corner taking the corner of the kept part that turns onto it */
    float u[4] = {c[0], 1 - c[2], 1 - c[2], c[0]}, v[4] = {c[1], c[1], 1 - c[3], 1 - c[3]};
    float px[4] = {x, x + w, x + w, x}, py[4] = {y, y, y + h, y + h};
    GXTexObj t;
    GX_InitTexObj(&t, p->tex->data, p->tex->w, p->tex->h, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_LoadTexObj(&t, GX_TEXMAP0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        int s = (i - turn + 4) & 3;
        GX_Position3f32(px[i], py[i], 0);
        GX_Color1u32(0xFFFFFFFF);
        GX_TexCoord2f32(u[s], v[s]);
    }
    GX_End();
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GX_SetVtxDesc(GX_VA_TEX0, GX_NONE);
    return 1;
}

int image_draw_turned(const u8 *data, long n, float x, float y, float w, float h, int turn)
{
    if (gfx_pdf()) {
        int e = image_turn(data, n); /* the camera's turn comes first */
        pdfw_picture(gfx_pdf(), data, x, y, w, h, turn + (e == 3 ? 2 : e == 6 ? 1 : e == 8 ? 3 : 0));
        return 1;
    }
    Pic *p = pic_of(data, n);
    if (!p || !p->tex || !p->tex->data) return 0;
    turn &= 3;
    float ow = turn & 1 ? h : w, oh = turn & 1 ? w : h; /* its size before turning */
    /* it turns about its top left corner, which lands on a different corner of the box each time */
    GRRLIB_DrawImg(x + (turn == 1 || turn == 2 ? w : 0), y + (turn >= 2 ? h : 0), p->tex, 90 * turn, ow / p->tex->w,
                   oh / p->tex->h, 0xFFFFFFFF);
    return 1;
}

int image_draw(const u8 *data, long n, float x, float y, float w, float h)
{
    return image_draw_turned(data, n, x, y, w, h, 0);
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
