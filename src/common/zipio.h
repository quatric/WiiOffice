#ifndef ZIPIO_H
#define ZIPIO_H
#include <gccore.h>
typedef struct {
    u8 *b;
    long n, cap;
    int bad;
} Buf;
int buf_put(Buf *b, const void *d, long n);
int buf_s(Buf *b, const char *s);
void buf_esc(Buf *b, const char *s, int n); /* XML-escape */
/* as much of s as fits, not splitting a UTF-8 character; s may be NULL */
void text_copy(char *to, int cap, const char *s);
void buf_u8(Buf *b, u32 cp); /* append a code point as UTF-8 */
void buf_f(Buf *b, const char *fmt, ...);

u8 *zip_file_read(const char *path, long *n);
u8 *zip_extract(const u8 *z, long zn, const char *name, long *outn); /* NUL-terminated copy */

typedef struct {
    char name[64];
    u32 crc, csize, usize, off;
} ZEnt;
/* bad: set once an add has failed; zipw_save then refuses to replace the file. */
typedef struct {
    Buf out;
    ZEnt *ents;
    int ne, cap, bad;
} ZipW;
int zipw_add(ZipW *w, const char *name, const void *data, long n);
int zipw_save(ZipW *w, const char *path); /* writes <path>.tmp then renames; frees w */
void zipw_free(ZipW *w);
#endif
