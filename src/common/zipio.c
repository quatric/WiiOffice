#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <zlib.h>
#include "zipio.h"

static u32 rd16(const u8 *p)
{
    return p[0] | (p[1] << 8);
}
static u32 rd32(const u8 *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24);
}

int buf_put(Buf *b, const void *d, long n)
{
    if (b->bad || n < 0 || b->n > LONG_MAX - n - 1) {
        b->bad = 1;
        return 0;
    }
    long need = b->n + n + 1;
    if (need > b->cap) {
        long nc = b->cap ? b->cap : 4096;
        while (nc < need) {
            if (nc > LONG_MAX / 2) {
                nc = LONG_MAX;
                break;
            }
            nc *= 2;
        }
        if (nc < need) {
            b->bad = 1;
            return 0;
        }
        u8 *p = realloc(b->b, nc);
        if (!p) {
            b->bad = 1;
            return 0;
        }
        b->b = p;
        b->cap = nc;
    }
    memcpy(b->b + b->n, d, n);
    b->n += n;
    b->b[b->n] = 0;
    return 1;
}
int buf_s(Buf *b, const char *s)
{
    return buf_put(b, s, strlen(s));
}
void buf_f(Buf *b, const char *fmt, ...)
{
    char t[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    buf_s(b, t);
}
void buf_esc(Buf *b, const char *s, int n)
{
    for (int i = 0; i < n; i++) {
        switch (s[i]) {
        case '&':
            buf_s(b, "&amp;");
            break;
        case '<':
            buf_s(b, "&lt;");
            break;
        case '>':
            buf_s(b, "&gt;");
            break;
        case '"':
            buf_s(b, "&quot;");
            break;
        default:
            buf_put(b, &s[i], 1);
        }
    }
}
void buf_u8(Buf *b, u32 cp)
{
    char t[4];
    int n;
    if (cp < 0x80) {
        t[0] = cp;
        n = 1;
    } else if (cp < 0x800) {
        t[0] = 0xC0 | (cp >> 6);
        t[1] = 0x80 | (cp & 63);
        n = 2;
    } else if (cp < 0x10000) {
        t[0] = 0xE0 | (cp >> 12);
        t[1] = 0x80 | ((cp >> 6) & 63);
        t[2] = 0x80 | (cp & 63);
        n = 3;
    } else {
        t[0] = 0xF0 | (cp >> 18);
        t[1] = 0x80 | ((cp >> 12) & 63);
        t[2] = 0x80 | ((cp >> 6) & 63);
        t[3] = 0x80 | (cp & 63);
        n = 4;
    }
    buf_put(b, t, n);
}

u8 *zip_file_read(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (*n <= 0 || *n > 48 * 1024 * 1024) {
        fclose(f);
        return NULL;
    }
    u8 *b = malloc(*n);
    if (b && fread(b, 1, *n, f) != (size_t)*n) {
        free(b);
        b = NULL;
    }
    fclose(f);
    return b;
}

u8 *zip_extract(const u8 *z, long zn, const char *name, long *outn)
{
    if (!z || zn < 22) return NULL;
    long e = zn - 22;
    while (e >= 0 && e > zn - 22 - 65536 && rd32(z + e) != 0x06054b50)
        e--;
    if (e < 0 || rd32(z + e) != 0x06054b50) return NULL;
    int count = rd16(z + e + 10);
    uint64_t cd =
        rd32(z + e + 16); /* unsigned 64-bit: a long is 32 bits on the Wii, where an offset >= 2 GiB went negative */
    for (int k = 0; k < count && cd + 46 <= (uint64_t)zn && rd32(z + cd) == 0x02014b50; k++) {
        int method = rd16(z + cd + 10);
        u32 csize = rd32(z + cd + 20), usize = rd32(z + cd + 24);
        int nl = rd16(z + cd + 28), xl = rd16(z + cd + 30), cl = rd16(z + cd + 32);
        u32 lho = rd32(z + cd + 42);
        if (cd + 46 + nl > (uint64_t)zn) break;
        if (nl == (int)strlen(name) && !memcmp(z + cd + 46, name, nl)) {
            if (zn < 0 || (uint64_t)lho + 30 > (uint64_t)zn || rd32(z + lho) != 0x04034b50) return NULL;
            uint64_t ds = (uint64_t)lho + 30 + rd16(z + lho + 26) + rd16(z + lho + 28);
            if (ds + (uint64_t)csize > (uint64_t)zn || usize > 64u * 1024 * 1024) return NULL;
            u8 *out = malloc(usize + 1);
            if (!out) return NULL;
            if (method == 0 && csize == usize)
                memcpy(out, z + ds, usize);
            else if (method == 8) {
                z_stream s;
                memset(&s, 0, sizeof s);
                if (inflateInit2(&s, -15) != Z_OK) {
                    free(out);
                    return NULL;
                }
                s.next_in = (Bytef *)(z + ds);
                s.avail_in = csize;
                s.next_out = out;
                s.avail_out = usize;
                int r = inflate(&s, Z_FINISH);
                uLong got = s.total_out;
                inflateEnd(&s);
                if (r != Z_STREAM_END) {
                    free(out);
                    return NULL;
                }
                usize = (u32)got; /* the stream can be shorter than the directory says: never return unwritten bytes */
            } else {
                free(out);
                return NULL;
            }
            out[usize] = 0;
            *outn = usize;
            return out;
        }
        cd += 46 + nl + xl + cl;
    }
    return NULL;
}

static int w16(Buf *b, u32 v)
{
    u8 t[2] = {v, v >> 8};
    return buf_put(b, t, 2);
}
static int w32(Buf *b, u32 v)
{
    u8 t[4] = {v, v >> 8, v >> 16, v >> 24};
    return buf_put(b, t, 4);
}

/* Every write into the archive is checked: a failed allocation must fail the add, never leave a short record behind. */
static int zipw_add_impl(ZipW *w, const char *name, const void *data, long n)
{
    if (w->ne >= w->cap) {
        int nc = w->cap ? w->cap * 2 : 32;
        ZEnt *p = realloc(w->ents, nc * sizeof(ZEnt));
        if (!p) return 0;
        w->ents = p;
        w->cap = nc;
    }
    ZEnt *e = &w->ents[w->ne];
    memset(e, 0, sizeof *e);
    snprintf(e->name, sizeof e->name, "%s", name);
    e->crc = crc32(0, data, n);
    e->usize = n;
    e->off = w->out.n;
    uLongf cap = compressBound(n) + 16;
    u8 *tmp = malloc(cap);
    if (!tmp) return 0;
    z_stream s;
    memset(&s, 0, sizeof s);
    if (deflateInit2(&s, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        free(tmp);
        return 0;
    }
    s.next_in = (Bytef *)data;
    s.avail_in = n;
    s.next_out = tmp;
    s.avail_out = cap;
    int r = deflate(&s, Z_FINISH);
    e->csize = s.total_out;
    deflateEnd(&s);
    if (r != Z_STREAM_END) {
        free(tmp);
        return 0;
    }
    Buf *o = &w->out;
    long mark = o->n;
    int ok = w32(o, 0x04034b50) && w16(o, 20) && w16(o, 0) && w16(o, 8) && w16(o, 0) && w16(o, 0x21) &&
             w32(o, e->crc) && w32(o, e->csize) && w32(o, e->usize) && w16(o, strlen(e->name)) && w16(o, 0) &&
             buf_s(o, e->name) && buf_put(o, tmp, e->csize);
    free(tmp);
    if (!ok) {
        o->n = mark;
        if (o->b) o->b[o->n] = 0;
        return 0;
    } /* drop the partial record */
    w->ne++;
    return 1;
}
int zipw_add(ZipW *w, const char *name, const void *data, long n)
{
    int ok = zipw_add_impl(w, name, data, n);
    if (!ok) w->bad = 1;
    return ok;
}

void zipw_free(ZipW *w)
{
    free(w->out.b);
    free(w->ents);
    memset(w, 0, sizeof *w);
}

int zipw_save(ZipW *w, const char *path)
{
    Buf *o = &w->out;
    u32 cd = o->n;
    /* An earlier add failed: the archive would be missing entries, so the file on disk must not be replaced. */
    int ok = !w->bad;
    for (int i = 0; ok && i < w->ne; i++) {
        ZEnt *e = &w->ents[i];
        ok = w32(o, 0x02014b50) && w16(o, 20) && w16(o, 20) && w16(o, 0) && w16(o, 8) && w16(o, 0) && w16(o, 0x21) &&
             w32(o, e->crc) && w32(o, e->csize) && w32(o, e->usize) && w16(o, strlen(e->name)) && w16(o, 0) &&
             w16(o, 0) && w16(o, 0) && w16(o, 0) && w32(o, 0) && w32(o, e->off) && buf_s(o, e->name);
    }
    u32 cdn = o->n - cd;
    ok = ok && w32(o, 0x06054b50) && w16(o, 0) && w16(o, 0) && w16(o, w->ne) && w16(o, w->ne) && w32(o, cdn) &&
         w32(o, cd) && w16(o, 0);
    if (!ok || strlen(path) + 5 > sizeof(char[300])) {
        zipw_free(w);
        return 0;
    }
    char tmp[300];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    ok = f && fwrite(o->b, 1, o->n, f) == (size_t)o->n;
    if (f && fclose(f)) ok = 0;
    if (ok) {
        ok = rename(tmp, path) == 0;
        if (!ok) {
            char bak[308];
            snprintf(bak, sizeof bak, "%s.bak", path);
            remove(bak);
            if (rename(path, bak) == 0) {
                ok = rename(tmp, path) == 0;
                if (ok)
                    remove(bak);
                else
                    rename(bak, path);
            } else {
                ok = rename(tmp, path) == 0;
            }
        }
        if (!ok) remove(tmp);
    } else if (f)
        remove(tmp);
    zipw_free(w);
    return ok;
}
