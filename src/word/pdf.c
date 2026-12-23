/* File > Export PDF. The page layout is already in points, so each word is placed where it is on screen. The
   text uses the standard Helvetica and Times faces, which every reader has and which measure the same as the ones
   on screen; letters outside their Western set come out as "?". */
#include <math.h>
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "doc.h"
#include "gfx.h"
#include "image.h"
#include "pdf.h"

typedef struct {
    char *s;
    size_t n, cap;
    int bad;
} Out;

static void add(Out *o, const void *s, size_t n)
{
    if (o->n + n + 1 > o->cap) {
        size_t cap = o->cap ? o->cap * 2 : 4096;
        while (cap < o->n + n + 1)
            cap *= 2;
        char *p = realloc(o->s, cap);
        if (!p) {
            o->bad = 1;
            return;
        }
        o->s = p;
        o->cap = cap;
    }
    memcpy(o->s + o->n, s, n);
    o->n += n;
}

#define PUT(o, ...)                                                                                                    \
    do {                                                                                                               \
        char t_[200];                                                                                                  \
        int n_ = snprintf(t_, sizeof t_, __VA_ARGS__);                                                                 \
        add(o, t_, n_ < (int)sizeof t_ ? n_ : (int)sizeof t_ - 1);                                                     \
    } while (0)

/* the byte a character has in the Western set the standard faces come with */
static int western(u32 c)
{
    static const struct {
        u16 cp;
        u8 b;
    } more[] = {{0x20AC, 0x80}, {0x2026, 0x85}, {0x2018, 0x91}, {0x2019, 0x92}, {0x201C, 0x93},
                {0x201D, 0x94}, {0x2022, 0x95}, {0x2013, 0x96}, {0x2014, 0x97}, {0x2122, 0x99}};
    if ((c >= 32 && c < 127) || (c >= 160 && c < 256)) return (int)c;
    for (size_t i = 0; i < sizeof more / sizeof *more; i++)
        if (more[i].cp == c) return more[i].b;
    return '?';
}

static void colour(Out *o, u32 rgb, const char *op)
{
    PUT(o, "%.3f %.3f %.3f %s\n", (rgb >> 16 & 255) / 255.f, (rgb >> 8 & 255) / 255.f, (rgb & 255) / 255.f, op);
}

/* everything below measures from the top of the page, as the screen does */
static void box(Out *o, float x, float y, float w, float h, u32 rgb)
{
    colour(o, rgb, "rg");
    PUT(o, "%.2f %.2f %.2f %.2f re f\n", x, PG.h - y - h, w, h);
}

static int face_no(Fmt f)
{
    return (f.font & 1) * 4 + (f.flags & F_B ? 1 : 0) + (f.flags & F_I ? 2 : 0);
}

static void words(Out *o, const u8 *s, int n, int face, float pt, float x, float y, u32 rgb)
{
    if (n <= 0) return;
    colour(o, rgb, "rg");
    PUT(o, "BT /F%d %.2f Tf %.2f %.2f Td (", face, pt, x, PG.h - y);
    for (int i = 0; i < n; i++) {
        if (s[i] == '(' || s[i] == ')' || s[i] == '\\') add(o, "\\", 1);
        add(o, &s[i], 1);
    }
    add(o, ") Tj ET\n", 8);
}

/* a line of plain text, centred on the page or ending at x */
static void label(Out *o, const char *utf, float pt, float x, float y, int centred, u32 rgb)
{
    u8 s[96];
    int n = 0;
    float wide = 0;
    for (const u8 *p = (const u8 *)utf; *p && n < 95;) {
        u32 c = *p++;
        if (c >= 0xC0) {
            int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
            c &= 0x3F >> more;
            while (more-- && (*p & 0xC0) == 0x80)
                c = c << 6 | (*p++ & 0x3F);
        }
        wide += gfx_adv_em(FACE(0, 0, 0), c) * pt;
        s[n++] = western(c);
    }
    words(o, s, n, 0, pt, centred ? x - wide / 2 : x - wide, y, rgb);
}

static void line_out(Out *o, int pi, const Para *p, int li, int page)
{
    const Ln *l = &p->ln[li];
    float top = l->absy - page * (PG.h + PAGE_GAP), base = top + l->asc;
    if (p->pic) return;
    if (p->shade) {
        float in = p->indent * 36;
        box(o, PG.ml + l->cx0 + in, top, col_width() - in, l->h, p->shade & 0xFFFFFF);
    }
    u8 run[256];
    int n = 0, face = 0;
    float pt = 0, rx = 0, ry = 0;
    u32 ink = 0;
    for (int i = l->start; i < l->end; i++) {
        u32 cp = p->t[i];
        Fmt f = fmt_of(p->f[i]);
        float size = char_pt(cp, f), full = f.size2 / 2.0f;
        float by = base + (f.flags & F_SUP ? -full * 0.36f : f.flags & F_SUB ? full * 0.14f : 0);
        float x = line_x_at(p, l, i);
        float adv = cp == '\n' ? 0 : line_x_at(p, l, i + 1) - x;
        u32 col = f.color & 0xFFFFFF;
        int gap = cp == ' ' || cp == '\t' || cp == '\n' || cp == 0xA0;
        if (n && (gap || n >= (int)sizeof run || face_no(f) != face || size != pt || by != ry || col != ink)) {
            words(o, run, n, face, pt, rx, ry, ink);
            n = 0;
        }
        if ((f.flags & F_HL) && cp != '\n') box(o, x, top, adv, l->h, 0xFFF05A);
        if ((f.flags & F_U) && cp != '\n') box(o, x, base + 1.5f, adv, 0.7f, col);
        if ((f.flags & F_DBLU) && cp != '\n') {
            box(o, x, base + 1.5f, adv, 0.6f, col);
            box(o, x, base + 3.5f, adv, 0.6f, col);
        }
        if (f.flags & F_S) box(o, x, base - size * 0.3f, adv, 0.7f, col);
        if (gap) continue;
        if (!n) face = face_no(f), pt = size, rx = x, ry = by, ink = col;
        run[n++] = western(shown_char(cp, f));
    }
    words(o, run, n, face, pt, rx, ry, ink);
    if (li == 0 && p->list) {
        Fmt f = p->len ? fmt_of(p->f[0]) : curfmt;
        float size = f.size2 / 2.0f, x = PG.ml + l->cx0 + 18 + p->indent * 36;
        char mark[20];
        if (p->list == 1) {
            u8 dot = 0x95;
            words(o, &dot, 1, 0, size, x, base, 0);
        } else {
            int num = para_number(pi), kind = p->indent % 3;
            if (kind == 1)
                snprintf(mark, sizeof mark, "%c.", 'a' + (num - 1) % 26);
            else if (kind == 2) {
                static const int val[] = {10, 9, 5, 4, 1};
                static const char *const sym[] = {"x", "ix", "v", "iv", "i"};
                int k = 0;
                for (int i = 0, left = num % 40; i < 5; i++)
                    for (; left >= val[i]; left -= val[i])
                        k += snprintf(mark + k, sizeof mark - k, "%s", sym[i]);
                snprintf(mark + k, sizeof mark - k, ".");
            } else
                snprintf(mark, sizeof mark, "%d.", num);
            words(o, (const u8 *)mark, (int)strlen(mark), face_no(f), size, x - 2, base, 0);
        }
    }
}

static int page_of(float absy)
{
    return (int)(absy / (PG.h + PAGE_GAP));
}

static void page_out(Out *o, int k)
{
    if (PG.bg) box(o, 0, 0, PG.w, PG.h, PG.bg & 0xFFFFFF);
    if (PG.border) {
        colour(o, 0, "RG");
        PUT(o, "1 w 24 24 %.2f %.2f re S\n", PG.w - 48, PG.h - 48);
    }
    int bare = PG.titlepg && !k;
    if (PG.header[0] && !bare) label(o, PG.header, 11, PG.w / 2, 34, 1, 0x595959);
    if (PG.footer[0] && !bare) label(o, PG.footer, 11, PG.w / 2, PG.h - (PG.pagenum ? 46 : 30), 1, 0x595959);
    if (PG.pagenum && !bare) {
        char num[32];
        if (PG.pagenum == 2)
            snprintf(num, sizeof num, "Page %d of %d", k + 1, doc_pages);
        else
            snprintf(num, sizeof num, "%d", k + 1);
        label(o, num, 11, PG.w / 2, PG.h - 30, 1, 0x595959);
    }
    int lineno = 0;
    for (int pi = 0; pi < D.n; pi++) {
        const Para *p = &D.p[pi];
        if (!p->nln) continue;
        if (p->tbl && page_of(p->ln[0].absy) == k) {
            float top = p->ln[0].absy - p->ln[0].yoff - k * (PG.h + PAGE_GAP);
            float left = PG.ml + p->ln[0].cx0, cw = col_width() / p->tbl;
            box(o, left, top, cw * p->tbl, 0.8f, 0x6E6E6E);
            box(o, left, top + p->rowh, cw * p->tbl, 0.8f, 0x6E6E6E);
            for (int i = 0; i <= p->tbl; i++)
                box(o, left + cw * i, top, 0.8f, p->rowh, 0x6E6E6E);
        }
        for (int li = 0; li < p->nln; li++) {
            if (!p->tbl) lineno++;
            if (page_of(p->ln[li].absy) != k) continue;
            line_out(o, pi, p, li, k);
            if (p->pic) {
                const Ln *l = &p->ln[li];
                float x = line_x_at(p, l, 0), y = PG.h - (l->absy - k * (PG.h + PAGE_GAP)) - l->h;
                float w = l->w, h = l->h;
                float m[6] = {w, 0, 0, h, x, y};
                switch (image_turn(doc_pics[p->pic - 1].data, doc_pics[p->pic - 1].n)) {
                case 2: m[0] = -w, m[4] = x + w; break;
                case 3: m[0] = -w, m[3] = -h, m[4] = x + w, m[5] = y + h; break;
                case 4: m[3] = -h, m[5] = y + h; break;
                case 6: m[0] = 0, m[1] = -h, m[2] = w, m[3] = 0, m[5] = y + h; break;
                case 8: m[0] = 0, m[1] = h, m[2] = -w, m[3] = 0, m[4] = x + w; break;
                }
                PUT(o, "q %.2f %.2f %.2f %.2f %.2f %.2f cm /I%d Do Q\n", m[0], m[1], m[2], m[3], m[4], m[5],
                    p->pic - 1);
            }
            if (PG.linenums && !p->tbl) {
                char num[12];
                const Ln *l = &p->ln[li];
                snprintf(num, sizeof num, "%d", lineno);
                label(o, num, 9, PG.ml + l->cx0 - 6, l->absy - k * (PG.h + PAGE_GAP) + l->h * 0.75f, 0, 0x808080);
            }
        }
        if (p->hr && page_of(p->ln[p->nln - 1].absy) == k) {
            const Ln *first = &p->ln[0], *last = &p->ln[p->nln - 1];
            float y1 = last->absy + last->h - k * (PG.h + PAGE_GAP) + 2;
            if (p->hr == 2 && page_of(first->absy) == k) {
                float y0 = first->absy - k * (PG.h + PAGE_GAP) - 2;
                colour(o, 0x5A5A5A, "RG");
                PUT(o, "1 w %.2f %.2f %.2f %.2f re S\n", PG.ml + first->cx0 - 4, PG.h - y1, col_width() + 8,
                    y1 - y0);
            } else
                box(o, PG.ml + last->cx0, y1, col_width(), 1, 0x5A5A5A);
        }
    }
}

/* the object a picture is, or 0 when it is a kind that cannot be put in; an empty square stands in then */
static int picture_out(Out *f, const u8 *d, long n)
{
    if (n > 4 && d[0] == 0xFF && d[1] == 0xD8) { /* a JPEG goes in as it is */
        for (long at = 2; at + 9 < n && d[at] == 0xFF;) {
            int m = d[at + 1];
            long len = d[at + 2] << 8 | d[at + 3];
            if (m >= 0xC0 && m <= 0xC2) {
                int h = d[at + 5] << 8 | d[at + 6], w = d[at + 7] << 8 | d[at + 8], c = d[at + 9];
                if (c != 1 && c != 3) return 0;
                PUT(f,
                    "<< /Type /XObject /Subtype /Image /Width %d /Height %d /BitsPerComponent 8 /ColorSpace /Device%s "
                    "/Filter /DCTDecode /Length %ld >>\nstream\n",
                    w, h, c == 1 ? "Gray" : "RGB", n);
                add(f, d, n);
                PUT(f, "\nendstream");
                return 1;
            }
            at += 2 + len;
        }
        return 0;
    }
    png_image im;
    memset(&im, 0, sizeof im);
    im.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&im, d, n)) return 0;
    im.format = PNG_FORMAT_RGB;
    if (im.width > 2048 || im.height > 2048) {
        png_image_free(&im);
        return 0;
    }
    size_t size = PNG_IMAGE_SIZE(im);
    uLongf packed = compressBound(size);
    u8 *px = malloc(size), *z = malloc(packed);
    png_color white = {255, 255, 255}; /* what is see-through shows the paper */
    int ok = px && z && png_image_finish_read(&im, &white, px, 0, NULL) && compress(z, &packed, px, size) == Z_OK;
    if (ok) {
        PUT(f,
            "<< /Type /XObject /Subtype /Image /Width %u /Height %u /BitsPerComponent 8 /ColorSpace /DeviceRGB "
            "/Filter /FlateDecode /Length %lu >>\nstream\n",
            (unsigned)im.width, (unsigned)im.height, (unsigned long)packed);
        add(f, z, packed);
        PUT(f, "\nendstream");
    }
    png_image_free(&im);
    free(px);
    free(z);
    return ok;
}

int pdf_save(const char *path)
{
    static const char *const faces[8] = {"Helvetica",   "Helvetica-Bold", "Helvetica-Oblique", "Helvetica-BoldOblique",
                                         "Times-Roman", "Times-Bold",     "Times-Italic",      "Times-BoldItalic"};
    doc_layout();
    /* 1 catalog, 2 page list, 3 resources, 4..11 faces, then pictures, then a page and its drawing for each */
    int first_pic = 12, first_page = first_pic + doc_npics, total = first_page + 2 * doc_pages;
    long *at = calloc(total, sizeof *at);
    Out f = {0}, page = {0};
    if (!at) return 0;
    PUT(&f, "%%PDF-1.4\n%%\xe2\xe3\xcf\xd3\n");
#define BEGIN(id)                                                                                                      \
    do {                                                                                                               \
        at[id] = (long)f.n;                                                                                            \
        PUT(&f, "%d 0 obj\n", (int)(id));                                                                              \
    } while (0)
#define END() PUT(&f, "\nendobj\n")
    BEGIN(1);
    PUT(&f, "<< /Type /Catalog /Pages 2 0 R >>");
    END();
    BEGIN(2);
    PUT(&f, "<< /Type /Pages /Count %d /Kids [", doc_pages);
    for (int k = 0; k < doc_pages; k++)
        PUT(&f, " %d 0 R", first_page + 2 * k);
    PUT(&f, " ] >>");
    END();
    BEGIN(3);
    PUT(&f, "<< /Font <<");
    for (int i = 0; i < 8; i++)
        PUT(&f, " /F%d %d 0 R", i, 4 + i);
    PUT(&f, " >> /XObject <<");
    for (int i = 0; i < doc_npics; i++)
        PUT(&f, " /I%d %d 0 R", i, first_pic + i);
    PUT(&f, " >> >>");
    END();
    for (int i = 0; i < 8; i++) {
        BEGIN(4 + i);
        PUT(&f, "<< /Type /Font /Subtype /Type1 /BaseFont /%s /Encoding /WinAnsiEncoding >>", faces[i]);
        END();
    }
    for (int i = 0; i < doc_npics; i++) {
        BEGIN(first_pic + i);
        if (!picture_out(&f, doc_pics[i].data, doc_pics[i].n))
            PUT(&f, "<< /Type /XObject /Subtype /Form /BBox [0 0 1 1] /Length 0 >>\nstream\n\nendstream");
        END();
    }
    for (int k = 0; k < doc_pages; k++) {
        BEGIN(first_page + 2 * k);
        PUT(&f, "<< /Type /Page /Parent 2 0 R /Resources 3 0 R /MediaBox [0 0 %.2f %.2f] /Contents %d 0 R >>", PG.w,
            PG.h, first_page + 2 * k + 1);
        END();
        page.n = 0;
        page_out(&page, k);
        BEGIN(first_page + 2 * k + 1);
        PUT(&f, "<< /Length %lu >>\nstream\n", (unsigned long)page.n);
        add(&f, page.s, page.n);
        PUT(&f, "endstream");
        END();
    }
    long xref = (long)f.n;
    PUT(&f, "xref\n0 %d\n0000000000 65535 f \n", total);
    for (int i = 1; i < total; i++)
        PUT(&f, "%010ld 00000 n \n", at[i]);
    PUT(&f, "trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%ld\n%%%%EOF\n", total, xref);
    int ok = !f.bad && !page.bad;
    if (ok) {
        FILE *out = fopen(path, "wb");
        ok = out && fwrite(f.s, 1, f.n, out) == f.n;
        if (out && fclose(out) != 0) ok = 0;
    }
    free(at);
    free(f.s);
    free(page.s);
    return ok;
}
