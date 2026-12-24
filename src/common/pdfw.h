#pragma once

/* A small PDF writer: pages of boxes, lines of text in the standard Helvetica and Times faces, and pictures.
   Everything is measured in points from the top left of a page. Letters outside the faces' Western set come
   out as "?". */
#include <gccore.h>
#include <stddef.h>

typedef struct PdfOut {
    char *s;
    size_t n, cap;
    int bad;
    float high;                /* the page's height, to measure from its top */
    const struct PdfPic *pics; /* the pictures the file holds */
    int npics, clipped;
    struct PdfOut *links; /* the page's clickable areas, as they are collected */
    float zoom;           /* what the drawing is being shrunk by, when it is; 0 is not at all */
    float shift;          /* how far right it is being moved, for the clickable areas */
    float widen;          /* how much the next words are stretched sideways; 0 is not at all */
} PdfOut;

typedef struct PdfPic {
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
/* the screen's drawing calls, as a page; colours here are RGBA */
void pdfw_rect(PdfOut *o, float x, float y, float w, float h, u32 rgba);
void pdfw_frame(PdfOut *o, float x, float y, float w, float h, u32 rgba);
void pdfw_line(PdfOut *o, float x1, float y1, float x2, float y2, u32 rgba);
void pdfw_poly(PdfOut *o, const float *xy, int n, u32 rgba);
void pdfw_glyph(PdfOut *o, int face, float pt, u32 cp, float x, float y, u32 rgba);
void pdfw_clip(PdfOut *o, float x, float y, float w, float h);
void pdfw_unclip(PdfOut *o);
/* picture "data" in the box, turned so many quarter turns clockwise */
/* a clip of its own inside whatever is already clipped, until pdfw_clip_out */
void pdfw_clip_in(PdfOut *o, float x, float y, float w, float h);
void pdfw_clip_out(PdfOut *o);
/* the same with its sides cut off (left, top, right, bottom before the turn by `turn`, in 100000ths); camera is the
   extra quarter turns the photograph itself asks for */
void pdfw_picture_part(PdfOut *o, const u8 *data, float x, float y, float w, float h, int turn, int camera,
                       const int *crop);
void pdfw_picture(PdfOut *o, const u8 *data, float x, float y, float w, float h, int turn);
/* makes the box open the address when clicked; places within a document are left alone */
void pdfw_link(PdfOut *o, float x, float y, float w, float h, const char *url);
/* a bookmark: its words as code points, how deep it sits (0 outermost), and where it leads */
typedef struct {
    const u32 *t;
    int len, level, page;
    float y; /* points up from the foot of the page */
} PdfMark;
/* the bookmarks of the next pdfw_save, which forgets them again; they are read, not copied */
void pdfw_outline(const PdfMark *marks, int n);
/* for the next pdfw_save only: gives each page its own size, before it is drawn */
void pdfw_sizes(void (*size)(int page, float *w, float *h, void *ud));
/* writes pages of one size, drawn by draw(); picture i is shown with "/Ii Do". 0 when it could not be written */
int pdfw_save(const char *path, int pages, float w, float h, void (*draw)(PdfOut *o, int page, void *ud), void *ud,
              const PdfPic *pics, int npics);
