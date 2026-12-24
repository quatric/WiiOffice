#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "gfx.h"
#include "pdfw.h"

#define PUT PDFW_PUT

void pdfw_add(PdfOut *o, const void *s, size_t n)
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

/* the byte a character has in the Western set the standard faces come with */
int pdfw_western(u32 c)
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

void pdfw_colour(PdfOut *o, u32 rgb, const char *op)
{
    PUT(o, "%.3f %.3f %.3f %s\n", (rgb >> 16 & 255) / 255.f, (rgb >> 8 & 255) / 255.f, (rgb & 255) / 255.f, op);
}

/* everything measures from the top of the page, as the screen does */
void pdfw_box(PdfOut *o, float x, float y, float w, float h, u32 rgb)
{
    pdfw_colour(o, rgb, "rg");
    PUT(o, "%.2f %.2f %.2f %.2f re f\n", x, o->high - y - h, w, h);
}

void pdfw_words(PdfOut *o, const u8 *s, int n, int face, float pt, float x, float y, u32 rgb)
{
    if (n <= 0) return;
    pdfw_colour(o, rgb, "rg");
    float tz = o->widen > 0 ? o->widen * 100 : 100;
    PUT(o, "BT %.1f Tz /F%d %.2f Tf %.2f %.2f Td (", tz, face, pt, x, o->high - y);
    for (int i = 0; i < n; i++) {
        if (s[i] == '(' || s[i] == ')' || s[i] == '\\') pdfw_add(o, "\\", 1);
        pdfw_add(o, &s[i], 1);
    }
    pdfw_add(o, ") Tj ET\n", 8);
}

/* a line of plain UTF-8 text: how 0 starting at x, 1 centred on it, 2 ending at it */
void pdfw_label(PdfOut *o, const char *utf, float pt, float x, float y, int how, int face, u32 rgb)
{
    u8 s[600];
    int n = 0;
    float wide = 0;
    for (const u8 *p = (const u8 *)utf; *p && n < 599;) {
        u32 c = *p++;
        if (c >= 0xC0) {
            int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
            c &= 0x3F >> more;
            while (more-- && (*p & 0xC0) == 0x80)
                c = c << 6 | (*p++ & 0x3F);
        }
        wide += gfx_adv_em(FACE(face >= 4, face & 1, (face >> 1) & 1), c) * pt;
        s[n++] = pdfw_western(c);
    }
    pdfw_words(o, s, n, face, pt, how == 1 ? x - wide / 2 : how == 2 ? x - wide : x, y, rgb);
}

/* see-through colours come in quarters */
static int alpha_on(PdfOut *o, u32 rgba)
{
    int q = ((rgba & 255) + 32) / 64;
    if (q >= 4) return 1;
    if (q < 1) return 0;
    PDFW_PUT(o, "q /A%d gs\n", q);
    return 2;
}

static void alpha_off(PdfOut *o, int was)
{
    if (was == 2) PDFW_PUT(o, "Q\n");
}

void pdfw_rect(PdfOut *o, float x, float y, float w, float h, u32 rgba)
{
    int a = alpha_on(o, rgba);
    if (a) pdfw_box(o, x, y, w, h, rgba >> 8);
    alpha_off(o, a);
}

void pdfw_frame(PdfOut *o, float x, float y, float w, float h, u32 rgba)
{
    int a = alpha_on(o, rgba);
    if (!a) return;
    pdfw_colour(o, rgba >> 8, "RG");
    PDFW_PUT(o, "1 w %.2f %.2f %.2f %.2f re S\n", x, o->high - y - h, w, h);
    alpha_off(o, a);
}

void pdfw_line(PdfOut *o, float x1, float y1, float x2, float y2, u32 rgba)
{
    int a = alpha_on(o, rgba);
    if (!a) return;
    pdfw_colour(o, rgba >> 8, "RG");
    PDFW_PUT(o, "1 w %.2f %.2f m %.2f %.2f l S\n", x1, o->high - y1, x2, o->high - y2);
    alpha_off(o, a);
}

void pdfw_poly(PdfOut *o, const float *xy, int n, u32 rgba)
{
    int a = n > 2 ? alpha_on(o, rgba) : 0;
    if (!a) return;
    pdfw_colour(o, rgba >> 8, "rg");
    for (int i = 0; i < n; i++)
        PDFW_PUT(o, "%.2f %.2f %s\n", xy[i * 2], o->high - xy[i * 2 + 1], i ? "l" : "m");
    PDFW_PUT(o, "f\n");
    alpha_off(o, a);
}

void pdfw_glyph(PdfOut *o, int face, float pt, u32 cp, float x, float y, u32 rgba)
{
    if (cp == ' ') return;
    u8 c = pdfw_western(cp);
    int a = alpha_on(o, rgba);
    if (a) pdfw_words(o, &c, 1, face & 7, pt, x, y, rgba >> 8);
    alpha_off(o, a);
}

void pdfw_unclip(PdfOut *o)
{
    if (o->clipped) PDFW_PUT(o, "Q\n");
    o->clipped = 0;
}

void pdfw_clip(PdfOut *o, float x, float y, float w, float h)
{
    pdfw_unclip(o); /* one clip at a time, as on screen */
    PDFW_PUT(o, "q %.2f %.2f %.2f %.2f re W n\n", x, o->high - y - h, w, h);
    o->clipped = 1;
}

void pdfw_clip_in(PdfOut *o, float x, float y, float w, float h)
{
    PDFW_PUT(o, "q %.2f %.2f %.2f %.2f re W n\n", x, o->high - y - h, w, h);
}

void pdfw_clip_out(PdfOut *o)
{
    PDFW_PUT(o, "Q\n");
}

void pdfw_picture_part(PdfOut *o, const u8 *data, float x, float y, float w, float h, int turn, int camera,
                       const int *crop)
{
    float c[4], d[4];
    for (int i = 0; i < 4; i++)
        c[i] = crop && crop[i] > 0 ? crop[i] / 100000.0f : 0;
    if (c[0] + c[2] > 0.99f || c[1] + c[3] > 0.99f) c[0] = c[1] = c[2] = c[3] = 0;
    if (c[0] + c[1] + c[2] + c[3] <= 0) {
        pdfw_picture(o, data, x, y, w, h, turn + camera);
        return;
    }
    /* the whole picture, large enough that the part kept fills the box, and clipped to it */
    for (int i = 0; i < 4; i++)
        d[i] = c[(i - turn + 4) & 3];
    float fw = w / (1 - d[0] - d[2]), fh = h / (1 - d[1] - d[3]);
    pdfw_clip_in(o, x, y, w, h);
    pdfw_picture(o, data, x - d[0] * fw, y - d[1] * fh, fw, fh, turn + camera);
    pdfw_clip_out(o);
}

void pdfw_picture(PdfOut *o, const u8 *data, float x, float y, float w, float h, int turn)
{
    int i = 0;
    while (i < o->npics && o->pics[i].data != data)
        i++;
    if (i >= o->npics) return;
    float low = o->high - y - h, m[6] = {w, 0, 0, h, x, low};
    switch (turn & 3) {
    case 1:
        m[0] = 0, m[1] = -h, m[2] = w, m[3] = 0, m[5] = low + h;
        break;
    case 2:
        m[0] = -w, m[3] = -h, m[4] = x + w, m[5] = low + h;
        break;
    case 3:
        m[0] = 0, m[1] = h, m[2] = -w, m[3] = 0, m[4] = x + w;
        break;
    }
    PDFW_PUT(o, "q %.2f %.2f %.2f %.2f %.2f %.2f cm /I%d Do Q\n", m[0], m[1], m[2], m[3], m[4], m[5], i);
}

/* the object a picture is, or 0 when it is a kind that cannot be put in; an empty square stands in then */
static int picture_out(PdfOut *f, const u8 *d, long n)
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
                pdfw_add(f, d, n);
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
        pdfw_add(f, z, packed);
        PUT(f, "\nendstream");
    }
    png_image_free(&im);
    free(px);
    free(z);
    return ok;
}

void pdfw_link(PdfOut *o, float x, float y, float w, float h, const char *url)
{
    if (!o->links || !url[0] || url[0] == '#' || w <= 0) return;
    float k = o->zoom > 0 ? o->zoom : 1, low = (o->high - y - h) * k;
    x += o->shift;
    PDFW_PUT(o->links,
             "<< /Type /Annot /Subtype /Link /Border [0 0 0] /Rect [%.2f %.2f %.2f %.2f] /A << /S /URI /URI (", x * k,
             low, (x + w) * k, low + h * k);
    for (const char *c = url; *c; c++) { /* brackets and backslashes would end the string early */
        if (*c == '(' || *c == ')' || *c == '\\') pdfw_add(o->links, "\\", 1);
        pdfw_add(o->links, c, 1);
    }
    pdfw_add(o->links, ") >> >>\n", 7);
}

static const PdfMark *marks;
static int nmarks;

void pdfw_outline(const PdfMark *m, int n)
{
    marks = m;
    nmarks = n;
}

static void (*sizer)(int, float *, float *, void *);

void pdfw_sizes(void (*size)(int, float *, float *, void *))
{
    sizer = size;
}

/* the bookmark that m[i] sits under, or -1 */
static int mark_parent(int i)
{
    for (int j = i - 1; j >= 0; j--)
        if (marks[j].level < marks[i].level) return j;
    return -1;
}

/* the outline's root at id `root`, the bookmarks in the objects after it */
static void outline_out(PdfOut *f, long *at, int root, int first_page)
{
    for (int i = -1; i < nmarks; i++) {
        int id = root + 1 + i, first = -1, last = -1, under = 0;
        for (int j = i + 1; j < nmarks; j++) {
            if (i >= 0 && marks[j].level <= marks[i].level) break;
            under++;
            if (mark_parent(j) != i) continue;
            if (first < 0) first = j;
            last = j;
        }
        at[id] = (long)f->n;
        PUT(f, "%d 0 obj\n<<", id);
        if (i < 0)
            PUT(f, " /Type /Outlines");
        else {
            int up = mark_parent(i), prev = -1, next = -1;
            for (int j = 0; j < nmarks; j++) {
                if (j == i || mark_parent(j) != up) continue;
                if (j < i) prev = j;
                if (j > i && next < 0) next = j;
            }
            PUT(f, " /Title <FEFF");
            for (int k = 0; k < marks[i].len; k++) {
                u32 c = marks[i].t[k];
                if (c >= 0x10000)
                    PUT(f, "%04X%04X", (unsigned)(0xD800 + ((c - 0x10000) >> 10)),
                        (unsigned)(0xDC00 + ((c - 0x10000) & 0x3FF)));
                else
                    PUT(f, "%04X", (unsigned)(c < 32 ? ' ' : c));
            }
            PUT(f, "> /Parent %d 0 R /Dest [%d 0 R /XYZ 0 %.2f 0]", root + 1 + up, first_page + 2 * marks[i].page,
                marks[i].y);
            if (prev >= 0) PUT(f, " /Prev %d 0 R", root + 1 + prev);
            if (next >= 0) PUT(f, " /Next %d 0 R", root + 1 + next);
        }
        if (first >= 0) PUT(f, " /First %d 0 R /Last %d 0 R /Count %d", root + 1 + first, root + 1 + last, under);
        PUT(f, " >>\nendobj\n");
    }
}

int pdfw_save(const char *path, int pages, float w, float h, void (*draw)(PdfOut *, int, void *), void *ud,
              const PdfPic *pics, int npics)
{
    static const char *const faces[8] = {"Helvetica",   "Helvetica-Bold", "Helvetica-Oblique", "Helvetica-BoldOblique",
                                         "Times-Roman", "Times-Bold",     "Times-Italic",      "Times-BoldItalic"};
    /* 1 catalog, 2 page list, 3 resources, 4..11 faces, then pictures, then a page and its drawing for each */
    int first_pic = 12, first_page = first_pic + npics, root = first_page + 2 * pages;
    int info = root + (nmarks ? nmarks + 1 : 0), total = info + 1;
    long *at = calloc(total, sizeof *at);
    PdfOut f = {0}, page = {0}, links = {0};
    page.high = h;
    page.links = &links;
    page.pics = pics;
    page.npics = npics;
    if (!at) {
        nmarks = 0;
        sizer = NULL;
        return 0;
    }
    PUT(&f, "%%PDF-1.4\n%%\xe2\xe3\xcf\xd3\n");
#define BEGIN(id)                                                                                                      \
    do {                                                                                                               \
        at[id] = (long)f.n;                                                                                            \
        PUT(&f, "%d 0 obj\n", (int)(id));                                                                              \
    } while (0)
#define END() PUT(&f, "\nendobj\n")
    BEGIN(1);
    PUT(&f, "<< /Type /Catalog /Pages 2 0 R");
    if (nmarks) PUT(&f, " /Outlines %d 0 R /PageMode /UseOutlines", root);
    PUT(&f, " >>");
    END();
    BEGIN(2);
    PUT(&f, "<< /Type /Pages /Count %d /Kids [", pages);
    for (int k = 0; k < pages; k++)
        PUT(&f, " %d 0 R", first_page + 2 * k);
    PUT(&f, " ] >>");
    END();
    BEGIN(3);
    PUT(&f, "<< /Font <<");
    for (int i = 0; i < 8; i++)
        PUT(&f, " /F%d %d 0 R", i, 4 + i);
    PUT(&f, " >> /XObject <<");
    for (int i = 0; i < npics; i++)
        PUT(&f, " /I%d %d 0 R", i, first_pic + i);
    PUT(&f, " >> /ExtGState << /A1 << /ca .25 /CA .25 >> /A2 << /ca .5 /CA .5 >> /A3 << /ca .75 /CA .75 >> >> >>");
    END();
    for (int i = 0; i < 8; i++) {
        BEGIN(4 + i);
        PUT(&f, "<< /Type /Font /Subtype /Type1 /BaseFont /%s /Encoding /WinAnsiEncoding >>", faces[i]);
        END();
    }
    for (int i = 0; i < npics; i++) {
        BEGIN(first_pic + i);
        if (!picture_out(&f, pics[i].data, pics[i].n))
            PUT(&f, "<< /Type /XObject /Subtype /Form /BBox [0 0 1 1] /Length 0 >>\nstream\n\nendstream");
        END();
    }
    for (int k = 0; k < pages; k++) {
        page.n = 0;
        page.clipped = 0;
        page.zoom = 0;
        page.shift = 0;
        links.n = 0;
        float pw = w, ph = h;
        if (sizer) sizer(k, &pw, &ph, ud);
        page.high = ph;
        draw(&page, k, ud);
        pdfw_unclip(&page);
        BEGIN(first_page + 2 * k);
        PUT(&f, "<< /Type /Page /Parent 2 0 R /Resources 3 0 R /MediaBox [0 0 %.2f %.2f] /Contents %d 0 R", pw, ph,
            first_page + 2 * k + 1);
        if (links.n) {
            PUT(&f, " /Annots [\n");
            pdfw_add(&f, links.s, links.n);
            PUT(&f, "]");
        }
        PUT(&f, " >>");
        END();
        BEGIN(first_page + 2 * k + 1);
        PUT(&f, "<< /Length %lu >>\nstream\n", (unsigned long)page.n);
        pdfw_add(&f, page.s, page.n);
        PUT(&f, "endstream");
        END();
    }
    if (nmarks) outline_out(&f, at, root, first_page);
    /* named for the file, so that a reader's title bar says what it is */
    const char *name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    const char *end = strrchr(name, '.') ? strrchr(name, '.') : name + strlen(name);
    BEGIN(info);
    PUT(&f, "<< /Producer (WiiOffice) /Title <FEFF");
    for (const char *t = name; t < end;) {
        u32 c = gfx_utf8_next(&t);
        if (c >= 0x10000)
            PUT(&f, "%04X%04X", (unsigned)(0xD800 + ((c - 0x10000) >> 10)),
                (unsigned)(0xDC00 + ((c - 0x10000) & 0x3FF)));
        else
            PUT(&f, "%04X", (unsigned)c);
    }
    PUT(&f, "> >>");
    END();
    long xref = (long)f.n;
    PUT(&f, "xref\n0 %d\n0000000000 65535 f \n", total);
    for (int i = 1; i < total; i++)
        PUT(&f, "%010ld 00000 n \n", at[i]);
    PUT(&f, "trailer\n<< /Size %d /Root 1 0 R /Info %d 0 R >>\nstartxref\n%ld\n%%%%EOF\n", total, info, xref);
    int ok = !f.bad && !page.bad && !links.bad;
    if (ok) {
        FILE *out = fopen(path, "wb");
        ok = out && fwrite(f.s, 1, f.n, out) == f.n;
        if (out && fclose(out) != 0) ok = 0;
    }
    free(at);
    free(f.s);
    free(page.s);
    free(links.s);
    nmarks = 0;
    sizer = NULL;
    return ok;
}
