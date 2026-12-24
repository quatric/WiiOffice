#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <grrlib.h>
#include <gccore.h>
#include "gfx.h"
#include "pdfw.h"

static PdfOut *to_pdf;

void gfx_to_pdf(struct PdfOut *o)
{
    to_pdf = o;
}

struct PdfOut *gfx_pdf(void)
{
    return to_pdf;
}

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

int gfx_has(int face, u32 cp)
{
    if (face < 0 || face >= NFACES) face = 0;
    return faces[face] && FT_Get_Char_Index(faces[face], cp);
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

static float spin_deg, spin_c = 1, spin_s, spin_x, spin_y;

void gfx_spin(float cx, float cy, float deg)
{
    if (to_pdf) { /* the whole page's words are turned by the file itself; PDF counts upwards and anticlockwise */
        if (deg == 0) {
            PDFW_PUT(to_pdf, "Q\n");
            return;
        }
        float c = cosf(deg * 0.017453293f), s = sinf(deg * 0.017453293f), px = cx, py = to_pdf->high - cy;
        PDFW_PUT(to_pdf, "q %.5f %.5f %.5f %.5f %.2f %.2f cm\n", c, -s, s, c, px - c * px - s * py,
                 py + s * px - c * py);
        return;
    }
    spin_deg = deg;
    spin_x = cx, spin_y = cy;
    spin_c = cosf(deg * 0.017453293f), spin_s = sinf(deg * 0.017453293f);
}

/* where a point goes under the spin */
static void spun(float x, float y, float *ox, float *oy)
{
    float dx = x - spin_x, dy = y - spin_y;
    *ox = spin_x + dx * spin_c - dy * spin_s;
    *oy = spin_y + dx * spin_s + dy * spin_c;
}

float gfx_glyph(int face, int px, u32 cp, float x, float baseline, u32 color)
{
    if (to_pdf) {
        pdfw_glyph(to_pdf, face, px, cp, x, baseline, color);
        return gfx_adv_em(face, cp) * px;
    }
    if (px < 2) px = 2;
    if (px > 250) px = 250;
    GCell *c = gc_get(face, px, cp);
    if (c->tex && spin_deg != 0) { /* each letter turns about its own middle, which is carried round the centre */
        float hw = c->tex->w / 2.0f, hh = c->tex->h / 2.0f, mx, my;
        c->tex->handlex = c->tex->handley = 0;
        c->tex->offsetx = c->tex->offsety = 0;
        spun(x + c->left + hw, baseline - c->top + hh, &mx, &my);
        GRRLIB_DrawImg(mx - hw, my - hh, c->tex, spin_deg, 1, 1, color);
    } else if (c->tex)
        GRRLIB_DrawImg(x + c->left, baseline - c->top, c->tex, 0, 1, 1, color);
    return c->adv;
}

void gfx_glyph_wide(int face, int px, u32 cp, float x, float baseline, u32 color, float wide)
{
    if (to_pdf) {
        to_pdf->widen = wide;
        pdfw_glyph(to_pdf, face, px, cp, x, baseline, color);
        to_pdf->widen = 0;
        return;
    }
    if (px < 2) px = 2;
    if (px > 250) px = 250;
    GCell *c = gc_get(face, px, cp);
    if (c->tex) GRRLIB_DrawImg(x + c->left * wide, baseline - c->top, c->tex, 0, wide, 1, color);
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

void gfx_text_turned(int face, int px, const char *s, float x, float y, float deg, u32 color)
{
    if (to_pdf) return; /* the PDF writers turn their own */
    if (px < 2) px = 2;
    if (px > 250) px = 250;
    float c = cosf(deg * 0.017453293f), n = sinf(deg * 0.017453293f), along = 0;
    u32 cp;
    while ((cp = gfx_utf8_next(&s))) {
        GCell *g = gc_get(face, px, cp);
        if (g->tex) { /* each letter turns about its own middle, which is carried round the start */
            g->tex->handlex = g->tex->handley = 0; /* or it would swing about a corner */
            g->tex->offsetx = g->tex->offsety = 0;
            float mx = along + g->left + g->tex->w / 2.0f, my = g->tex->h / 2.0f - g->top;
            GRRLIB_DrawImg(x + mx * c + my * n - g->tex->w / 2.0f, y - mx * n + my * c - g->tex->h / 2.0f, g->tex, -deg,
                           1, 1, color);
        }
        along += g->adv;
    }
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
    if (to_pdf) {
        pdfw_rect(to_pdf, x, y, w, h, c);
        return;
    }
    if (spin_deg != 0) {
        const float at[4][2] = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
        guVector v[4];
        for (int i = 0; i < 4; i++) {
            spun(at[i][0], at[i][1], &v[i].x, &v[i].y);
            v[i].z = 0;
        }
        u32 cols[4] = {c, c, c, c};
        GRRLIB_NGoneFilled(v, cols, 4);
        return;
    }
    GRRLIB_Rectangle(x, y, w, h, c, true);
}
void gfx_frame(float x, float y, float w, float h, u32 c)
{
    if (to_pdf) {
        pdfw_frame(to_pdf, x, y, w, h, c);
        return;
    }
    if (spin_deg != 0) { /* four thin bars, which turn */
        gfx_rect(x, y, w, 1, c);
        gfx_rect(x, y + h - 1, w, 1, c);
        gfx_rect(x, y, 1, h, c);
        gfx_rect(x + w - 1, y, 1, h, c);
        return;
    }
    GRRLIB_Rectangle(x, y, w, h, c, false);
}
void gfx_line(float x1, float y1, float x2, float y2, u32 c)
{
    if (to_pdf) {
        pdfw_line(to_pdf, x1, y1, x2, y2, c);
        return;
    }
    GRRLIB_Line(x1, y1, x2, y2, c);
}
static int bound[4], bounded; /* left, top, right, bottom that no clip may widen past */

void gfx_bound(int x, int y, int w, int h)
{
    bound[0] = x, bound[1] = y, bound[2] = x + w, bound[3] = y + h;
    bounded = 1;
    gfx_clip(x, y, w, h);
}

void gfx_unbound(void)
{
    bounded = 0;
    gfx_unclip();
}

void gfx_clip(int x, int y, int w, int h)
{
    if (to_pdf) {
        pdfw_clip(to_pdf, x, y, w, h);
        return;
    }
    if (bounded) {
        int r = x + w < bound[2] ? x + w : bound[2], b = y + h < bound[3] ? y + h : bound[3];
        if (x < bound[0]) x = bound[0];
        if (y < bound[1]) y = bound[1];
        w = r - x;
        h = b - y;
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
    if (to_pdf) {
        pdfw_unclip(to_pdf);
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
    return sw;
}
int gfx_h(void)
{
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
    if (to_pdf) {
        pdfw_poly(to_pdf, xy, n, c);
        return;
    }
    guVector v[64];
    u32 cols[64];
    if (n > 64) n = 64;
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
