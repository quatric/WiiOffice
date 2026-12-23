#pragma once

/* A small PDF writer: pages of boxes, lines of text in the standard Helvetica and Times faces, and pictures.
   Everything is measured in points from the top left of a page. Letters outside the faces' Western set come
   out as "?". */
#include <gccore.h>
#include <stddef.h>

typedef struct {
    char *s;
    size_t n, cap;
    int bad;
    float high; /* the page's height, to measure from its top */
} PdfOut;

typedef struct {
    const u8 *data; /* a JPEG or PNG file */
    long n;
} PdfPic;

#define PDFW_PUT(o, ...)                                                                                               \
    do {                                                                                                               \
        char t_[200];                                                                                                  \
        int n_ = snprintf(t_, sizeof t_, __VA_ARGS__);                                                                 \
        pdfw_add(o, t_, n_ < (int)sizeof t_ ? n_ : (int)sizeof t_ - 1);                                                \
    } while (0)

void pdfw_add(PdfOut *o, const void *s, size_t n);
void pdfw_colour(PdfOut *o, u32 rgb, const char *op);
void pdfw_box(PdfOut *o, float x, float y, float w, float h, u32 rgb);
int pdfw_western(u32 c);
/* faces: 0 plain, +1 bold, +2 italic, +4 Times instead of Helvetica */
void pdfw_words(PdfOut *o, const u8 *s, int n, int face, float pt, float x, float y, u32 rgb);
void pdfw_label(PdfOut *o, const char *utf, float pt, float x, float y, int how, int face, u32 rgb);
/* writes pages of one size, drawn by draw(); picture i is shown with "/Ii Do". 0 when it could not be written */
int pdfw_save(const char *path, int pages, float w, float h, void (*draw)(PdfOut *o, int page, void *ud), void *ud,
              const PdfPic *pics, int npics);
