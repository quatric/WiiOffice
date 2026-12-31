#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <grrlib.h>
#include <gccore.h>
#include "gfx.h"

#define NFACES 8
static FT_Library ft;
static FT_Face faces[NFACES];
static u8 *fontbuf[NFACES];
static int sw = 640, sh = 480;
#define SAFE_AREA 0.93f /* CRT sets hide a few percent at each edge */

/* ---- advance cache (em units) ---- */
static float *advtab[NFACES][256]; /* blocks of 256 cps, lazily allocated */

static float adv_raw(int face, u32 cp)
{
    FT_Face f = faces[face];
    if (!f) return 0.5f;
    if (FT_Load_Char(f, cp, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING)) return 0.5f;
    return (float)f->glyph->metrics.horiAdvance / (float)f->units_per_EM;
}

float gfx_adv_em(int face, u32 cp)
{
    if (face < 0 || face >= NFACES) face = 0;
    if (cp >= 65536) return adv_raw(face, cp);
    float **blk = &advtab[face][cp >> 8];
    if (!*blk) {
        *blk = malloc(256 * sizeof(float));
        if (!*blk) return adv_raw(face, cp);
        for (int i = 0; i < 256; i++)
            (*blk)[i] = -1.f;
    }
    float *v = &(*blk)[cp & 255];
    if (*v < 0) *v = adv_raw(face, cp);
    return *v;
}

float gfx_ascent_em(int face)
{
    if (face < 0 || face >= NFACES) face = 0;
    FT_Face f = faces[face];
    return f ? (float)f->ascender / f->units_per_EM : 0.9f;
}
float gfx_descent_em(int face)
{
    if (face < 0 || face >= NFACES) face = 0;
    FT_Face f = faces[face];
    return f ? -(float)f->descender / f->units_per_EM : 0.2f;
}

/* ---- software target, for printing ----
 * While active, the drawing calls below rasterize into one band of an RGB page
 * instead of the screen.  Coordinates are scaled and moved by gfx_soft_view. */
static struct {
    u8 *rgb; /* NULL: drawing goes to the screen */
    int w, y0, rows, page_h;
    float s, ox, oy;
    int cx0, cy0, cx1, cy1; /* clip, in page pixels */
} soft;

typedef struct {
    u32 cp;
    u16 px;
    u8 face, used;
    short left, top, w, h;
    float adv;
    u8 *a;
} SGlyph;
#define SG_SIZE 1024
static SGlyph sg[SG_SIZE];
static int sg_count;

void gfx_soft_free(void)
{
    for (int i = 0; i < SG_SIZE; i++)
        free(sg[i].a);
    memset(sg, 0, sizeof sg);
    sg_count = 0;
}

static void soft_unclip(void)
{
    soft.cx0 = soft.cy0 = 0;
    soft.cx1 = soft.w;
    soft.cy1 = soft.page_h;
}

void gfx_soft_begin(u8 *rgb, int width, int y0, int rows, int page_h)
{
    soft.rgb = rgb;
    soft.w = width;
    soft.y0 = y0;
    soft.rows = rows;
    soft.page_h = page_h;
    soft.s = 1;
    soft.ox = soft.oy = 0;
    memset(rgb, 255, (size_t)width * rows * 3);
    soft_unclip();
}
void gfx_soft_view(float scale, float ox, float oy)
{
    soft.s = scale;
    soft.ox = ox;
    soft.oy = oy;
}
void gfx_soft_end(void)
{
    soft.rgb = NULL;
}

/* pixels x0 <= x < x1 of page row y, blended */
static void span(int y, int x0, int x1, u32 c, int cover)
{
    if (y < soft.y0 || y >= soft.y0 + soft.rows || y < soft.cy0 || y >= soft.cy1) return;
    if (x0 < soft.cx0) x0 = soft.cx0;
    if (x1 > soft.cx1) x1 = soft.cx1;
    int a = (int)(c & 255) * cover / 255;
    if (x0 >= x1 || a <= 0) return;
    u8 *d = soft.rgb + ((size_t)(y - soft.y0) * soft.w + x0) * 3;
    int r = c >> 24, g = (c >> 16) & 255, b = (c >> 8) & 255;
    for (int x = x0; x < x1; x++, d += 3) {
        d[0] = (u8)((d[0] * (255 - a) + r * a) / 255);
        d[1] = (u8)((d[1] * (255 - a) + g * a) / 255);
        d[2] = (u8)((d[2] * (255 - a) + b * a) / 255);
    }
}

static void soft_rect(float x, float y, float w, float h, u32 c)
{
    float ax = soft.ox + x * soft.s, ay = soft.oy + y * soft.s;
    int x0 = (int)floorf(ax + 0.5f), y0 = (int)floorf(ay + 0.5f);
    int x1 = (int)floorf(ax + w * soft.s + 0.5f), y1 = (int)floorf(ay + h * soft.s + 0.5f);
    /* hairlines (underlines, borders) must survive on paper */
    if (w > 0 && w <= 1.5f && x1 < x0 + 3) x1 = x0 + 3;
    if (h > 0 && h <= 1.5f && y1 < y0 + 3) y1 = y0 + 3;
    if (y0 < soft.y0) y0 = soft.y0;
    if (y1 > soft.y0 + soft.rows) y1 = soft.y0 + soft.rows;
    for (int row = y0; row < y1; row++)
        span(row, x0, x1, c, 255);
}

/* a convex polygon */
static void soft_poly(const float *xy, int n, u32 c)
{
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < n; i++) {
        float y = soft.oy + xy[i * 2 + 1] * soft.s;
        if (y < lo) lo = y;
        if (y > hi) hi = y;
    }
    int y0 = (int)floorf(lo), y1 = (int)ceilf(hi);
    if (y0 < soft.y0) y0 = soft.y0;
    if (y1 > soft.y0 + soft.rows) y1 = soft.y0 + soft.rows;
    for (int row = y0; row < y1; row++) {
        float my = row + 0.5f, a = 1e9f, b = -1e9f;
        for (int i = 0; i < n; i++) {
            int j = (i + 1) % n;
            float x1 = soft.ox + xy[i * 2] * soft.s, v1 = soft.oy + xy[i * 2 + 1] * soft.s;
            float x2 = soft.ox + xy[j * 2] * soft.s, v2 = soft.oy + xy[j * 2 + 1] * soft.s;
            if ((v1 <= my && v2 > my) || (v2 <= my && v1 > my)) {
                float x = x1 + (my - v1) * (x2 - x1) / (v2 - v1);
                if (x < a) a = x;
                if (x > b) b = x;
            }
        }
        if (b > a) span(row, (int)(a + 0.5f), (int)(b + 0.5f), c, 255);
    }
}

static float soft_glyph(int face, int px, u32 cp, float x, float baseline, u32 color)
{
    int dp = (int)(px * soft.s + 0.5f);
    if (dp < 2) dp = 2;
    if (dp > 1500) dp = 1500;
    float bx = soft.ox + x * soft.s, by = soft.oy + baseline * soft.s;
    float guess = gfx_adv_em(face, cp) * px;
    if (by - 2 * dp > soft.y0 + soft.rows || by + dp < soft.y0) return guess;
    u32 h = (cp * 2654435761u ^ (u32)(face * 40503 + dp * 69069)) % SG_SIZE;
    SGlyph *g;
    for (;;) {
        g = &sg[h];
        if (!g->used || (g->cp == cp && g->px == dp && g->face == face)) break;
        h = (h + 1) % SG_SIZE;
    }
    if (!g->used) {
        if (sg_count > SG_SIZE * 3 / 4) {
            gfx_soft_free();
            return soft_glyph(face, px, cp, x, baseline, color);
        }
        FT_Face f = faces[face];
        if (!f) return guess;
        g->used = 1;
        g->cp = cp;
        g->px = (u16)dp;
        g->face = (u8)face;
        sg_count++;
        FT_Set_Pixel_Sizes(f, 0, dp);
        if (FT_Load_Char(f, cp, FT_LOAD_RENDER | FT_LOAD_TARGET_LIGHT)) return guess;
        FT_GlyphSlot s = f->glyph;
        g->adv = (float)s->advance.x / 64.0f;
        g->left = (short)s->bitmap_left;
        g->top = (short)s->bitmap_top;
        int bw = s->bitmap.width, bh = s->bitmap.rows;
        if (bw > 0 && bh > 0 && (g->a = malloc((size_t)bw * bh))) {
            g->w = (short)bw;
            g->h = (short)bh;
            for (int y = 0; y < bh; y++)
                memcpy(g->a + y * bw, s->bitmap.buffer + y * s->bitmap.pitch, bw);
        }
    }
    int left = (int)floorf(bx + 0.5f) + g->left, top = (int)floorf(by + 0.5f) - g->top;
    for (int y = 0; y < g->h; y++) {
        if (top + y < soft.y0 || top + y >= soft.y0 + soft.rows) continue;
        const u8 *a = g->a + y * g->w;
        for (int i = 0; i < g->w; i++)
            if (a[i]) span(top + y, left + i, left + i + 1, color, a[i]);
    }
    return g->adv ? g->adv / soft.s : guess;
}

/* ---- glyph texture cache ---- */
typedef struct {
    u32 key;
    u32 cp;
    GRRLIB_texImg *tex;
    int left, top;
    float adv;
    u8 used;
} GCell;
#define GC_SIZE 4096
static GCell gcache[GC_SIZE];
static int gcount;

static void gc_flush(void)
{
    for (int i = 0; i < GC_SIZE; i++) {
        if (gcache[i].used && gcache[i].tex) GRRLIB_FreeTexture(gcache[i].tex);
        gcache[i].used = 0;
        gcache[i].tex = NULL;
    }
    gcount = 0;
}

static GCell *gc_get(int face, int px, u32 cp)
{
    if (face < 0 || face >= NFACES) face = 0;
    u32 key = ((u32)face << 16) | (u32)px;
    u32 h = (cp * 2654435761u ^ key * 40503u) % GC_SIZE;
    for (int n = 0; n < GC_SIZE; n++) {
        GCell *c = &gcache[(h + n) % GC_SIZE];
        if (!c->used) {
            if (gcount > GC_SIZE * 3 / 4) {
                gc_flush();
                return gc_get(face, px, cp);
            }
            FT_Face f = faces[face];
            c->used = 1;
            c->key = key;
            c->cp = cp;
            c->tex = NULL;
            gcount++;
            c->adv = 0;
            c->left = c->top = 0;
            if (!f) return c;
            FT_Set_Pixel_Sizes(f, 0, px);
            if (FT_Load_Char(f, cp, FT_LOAD_RENDER | FT_LOAD_TARGET_LIGHT)) return c;
            FT_GlyphSlot g = f->glyph;
            c->adv = (float)g->advance.x / 64.0f;
            c->left = g->bitmap_left;
            c->top = g->bitmap_top;
            int bw = g->bitmap.width, bh = g->bitmap.rows;
            if (bw > 0 && bh > 0) {
                int tw = (bw + 3) & ~3, th = (bh + 3) & ~3;
                GRRLIB_texImg *t = GRRLIB_CreateEmptyTexture(tw, th);
                if (t) {
                    for (int y = 0; y < th; y++)
                        for (int x = 0; x < tw; x++) {
                            u8 a = (x < bw && y < bh) ? g->bitmap.buffer[y * g->bitmap.pitch + x] : 0;
                            GRRLIB_SetPixelTotexImg(x, y, t, COL(255, 255, 255, a));
                        }
                    GRRLIB_FlushTex(t);
                    c->tex = t;
                }
            }
            return c;
        }
        if (c->key == key && c->cp == cp) return c;
    }
    gc_flush();
    return gc_get(face, px, cp);
}

float gfx_glyph(int face, int px, u32 cp, float x, float baseline, u32 color)
{
    if (px < 2) px = 2;
    if (soft.rgb) return soft_glyph(face < 0 || face >= NFACES ? 0 : face, px, cp, x, baseline, color);
    if (px > 250) px = 250;
    GCell *c = gc_get(face, px, cp);
    if (c->tex) GRRLIB_DrawImg(x + c->left, baseline - c->top, c->tex, 0, 1, 1, color);
    return c->adv;
}

u32 gfx_utf8_next(const char **p)
{
    const unsigned char *s = (const unsigned char *)*p;
    u32 c = *s;
    if (!c) return 0;
    if (c < 0x80) {
        *p += 1;
        return c;
    }
    if ((c & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
        *p += 2;
        return ((c & 0x1F) << 6) | (s[1] & 0x3F);
    }
    if ((c & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        *p += 3;
        return ((c & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
    }
    if ((c & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        *p += 4;
        return ((c & 7) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) | (s[3] & 0x3F);
    }
    *p += 1;
    return '?';
}

float gfx_text(int face, int px, const char *s, float x, float baseline, u32 color)
{
    float x0 = x;
    u32 cp;
    while ((cp = gfx_utf8_next(&s)))
        x += gfx_glyph(face, px, cp, x, baseline, color);
    return x - x0;
}

float gfx_text_w(int face, int px, const char *s)
{
    float w = 0;
    u32 cp;
    while ((cp = gfx_utf8_next(&s)))
        w += gfx_adv_em(face, cp) * px;
    return w;
}

/* ---- primitives ---- */
void gfx_rect(float x, float y, float w, float h, u32 c)
{
    if (soft.rgb) {
        soft_rect(x, y, w, h, c);
        return;
    }
    GRRLIB_Rectangle(x, y, w, h, c, true);
}
void gfx_frame(float x, float y, float w, float h, u32 c)
{
    if (soft.rgb) {
        soft_rect(x, y, w, 1, c);
        soft_rect(x, y + h - 1, w, 1, c);
        soft_rect(x, y, 1, h, c);
        soft_rect(x + w - 1, y, 1, h, c);
        return;
    }
    GRRLIB_Rectangle(x, y, w, h, c, false);
}
void gfx_line(float x1, float y1, float x2, float y2, u32 c)
{
    if (soft.rgb) {
        float dx = x2 - x1, dy = y2 - y1, len = sqrtf(dx * dx + dy * dy);
        if (len <= 0) return;
        float nx = -dy / len * 0.5f, ny = dx / len * 0.5f;
        float q[8] = {x1 + nx, y1 + ny, x2 + nx, y2 + ny, x2 - nx, y2 - ny, x1 - nx, y1 - ny};
        soft_poly(q, 4, c);
        return;
    }
    GRRLIB_Line(x1, y1, x2, y2, c);
}
void gfx_clip(int x, int y, int w, int h)
{
    if (soft.rgb) {
        int x0 = (int)floorf(soft.ox + x * soft.s), y0 = (int)floorf(soft.oy + y * soft.s);
        int x1 = (int)ceilf(soft.ox + (x + w) * soft.s), y1 = (int)ceilf(soft.oy + (y + h) * soft.s);
        soft_unclip();
        if (x0 > soft.cx0) soft.cx0 = x0;
        if (y0 > soft.cy0) soft.cy0 = y0;
        if (x1 < soft.cx1) soft.cx1 = x1;
        if (y1 < soft.cy1) soft.cy1 = y1;
        return;
    }
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (w < 0) w = 0;
    if (h < 0) h = 0;
    /* scissor is in EFB pixels, not virtual ones; never let drawing spill into the TV margin */
    if (x + w > sw) w = sw - x;
    if (y + h > sh) h = sh - y;
    if (w < 0) w = 0;
    if (h < 0) h = 0;
    float kx = SAFE_AREA * rmode->fbWidth / sw, ky = SAFE_AREA * rmode->efbHeight / sh;
    float ox = (1 - SAFE_AREA) / 2 * rmode->fbWidth, oy = (1 - SAFE_AREA) / 2 * rmode->efbHeight;
    GRRLIB_ClipDrawing((int)(ox + x * kx), (int)(oy + y * ky), (int)(w * kx + 0.999f), (int)(h * ky + 0.999f));
}
void gfx_unclip(void)
{
    if (soft.rgb) {
        soft_unclip();
        return;
    }
    gfx_clip(0, 0, sw, sh);
}
void gfx_unclip_screen(void)
{
    GRRLIB_ClipReset();
}
int gfx_w(void)
{
    if (soft.rgb) return (int)(soft.w / soft.s); /* the page, in the caller's units */
    return sw;
}
int gfx_h(void)
{
    if (soft.rgb) return (int)(soft.page_h / soft.s);
    return sh;
}

static const char *face_files[NFACES] = {"sans.ttf",  "sans-b.ttf",  "sans-i.ttf",  "sans-bi.ttf",
                                         "serif.ttf", "serif-b.ttf", "serif-i.ttf", "serif-bi.ttf"};

int gfx_init(const char *fontdir)
{
    static int done;
    if (done) return 0; /* the suite launcher initialises graphics once */
    if (GRRLIB_Init() != 0) return -1;
    /* The VI stretches the 640-wide EFB to 16:9, so lay out 854 virtual pixels and squeeze them into it. */
    CONF_Init();
    if (CONF_GetAspectRatio() == CONF_ASPECT_16_9) sw = 854;
    GRRLIB_SetBlend(GRRLIB_BLEND_ALPHA);
    GRRLIB_FillScreen(RGB(0, 0, 0));
    GRRLIB_Render();
    if (FT_Init_FreeType(&ft)) return -2;
    int ok = 0;
    for (int i = 0; i < NFACES; i++) {
        char p[320];
        snprintf(p, sizeof p, "%s/%s", fontdir, face_files[i]);
        FILE *f = fopen(p, "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (n <= 0) {
            fclose(f);
            continue;
        }
        fontbuf[i] = malloc(n);
        if (fontbuf[i] && fread(fontbuf[i], 1, n, f) == (size_t)n &&
            !FT_New_Memory_Face(ft, fontbuf[i], n, 0, &faces[i]))
            ok++;
        else {
            free(fontbuf[i]);
            fontbuf[i] = NULL;
        }
        fclose(f);
    }
    /* fall back to any loaded face for missing styles */
    for (int i = 0; i < NFACES; i++)
        if (!faces[i])
            for (int j = 0; j < NFACES; j++)
                if (faces[j]) {
                    faces[i] = faces[j];
                    break;
                }
    if (ok) done = 1;
    return ok ? 0 : -3;
}

void gfx_begin(void)
{
    GRRLIB_2dMode(); /* the on-screen keyboard leaves its own projection and TEV state behind */
    /* The virtual canvas lands in the middle of the screen, inside the part every TV shows. */
    float mx = (1 / SAFE_AREA - 1) / 2 * sw, my = (1 / SAFE_AREA - 1) / 2 * sh;
    Mtx44 m;
    guOrtho(m, -my, sh + my, -mx, sw + mx, 0, 1000.0f);
    GX_LoadProjectionMtx(m, GX_ORTHOGRAPHIC);
    GRRLIB_SetBlend(GRRLIB_BLEND_ALPHA);
    gfx_unclip();
}
void gfx_end(void)
{
    GRRLIB_Render();
}

void gfx_poly(const float *xy, int n, u32 c)
{
    guVector v[64];
    u32 cols[64];
    if (n > 64) n = 64;
    if (soft.rgb) {
        soft_poly(xy, n, c);
        return;
    }
    for (int i = 0; i < n; i++) {
        v[i].x = xy[i * 2];
        v[i].y = xy[i * 2 + 1];
        v[i].z = 0;
        cols[i] = c;
    }
    GRRLIB_NGoneFilled(v, cols, n);
}

void gfx_pointer(int *x, int *y)
{
    float margin = (1 - SAFE_AREA) / 2;
    *x = (int)((*x - margin * sw) / SAFE_AREA);
    *y = (int)((*y - margin * sh) / SAFE_AREA);
}
