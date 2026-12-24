#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "deck.h"
#include "spell.h"
#include "image.h"
#include "gfx.h"
#include "pdfw.h"

Deck DK;
int deck_modified, deck_dropped;

const Theme THEMES[NTHEMES] = {
    {"Office", 0xFFFFFF, 0x000000, 0x000000, {0x4472C4, 0xED7D31, 0xA5A5A5, 0xFFC000, 0x5B9BD5, 0x70AD47}},
    {"Dark", 0x1F1F1F, 0xFFFFFF, 0xFFFFFF, {0x4FC3F7, 0xFF8A65, 0xB0BEC5, 0xFFD54F, 0x81C784, 0xBA68C8}},
    {"Ion Blue", 0x1E3A5F, 0xFFFFFF, 0xFFD966, {0x5B9BD5, 0xFFD966, 0xA9D18E, 0xF4B183, 0x9DC3E6, 0xC5E0B4}},
    {"Facet", 0xF2F7EE, 0x2B3A2B, 0x3B7D23, {0x90C226, 0x54A021, 0xE6B91E, 0xE76618, 0xC42F1A, 0x918655}},
    {"Retro", 0xFAF3E8, 0x3B2F2F, 0xA5300F, {0xA5300F, 0xD55816, 0xE19825, 0xB19C7D, 0x7F5F52, 0xB27D49}},
    {"Slate", 0x37474F, 0xECEFF1, 0xFFFFFF, {0x26A69A, 0xFFA726, 0x90A4AE, 0xEF5350, 0x66BB6A, 0xAB47BC}},
    {"Berlin", 0x7B1F3A, 0xFFF4F4, 0xFFC9A3, {0xF09415, 0xF5C9A0, 0xE56A54, 0xB6C8D6, 0x9BBB59, 0xD9B3FF}},
    {"Forest", 0x14332A, 0xE8F5E9, 0xA5D6A7, {0x43A047, 0xC0CA33, 0x26A69A, 0xFFB300, 0x8D6E63, 0x66BB6A}},
    {"Sunset", 0xFFF3E0, 0x4E342E, 0xD84315, {0xF4511E, 0xFB8C00, 0x8E24AA, 0xFDD835, 0x6D4C41, 0xE91E63}},
    {"Midnight", 0x0B1026, 0xDDE3FF, 0x8C9EFF, {0x536DFE, 0x00BCD4, 0x7C4DFF, 0xFF4081, 0x64FFDA, 0xFFD740}},
};

u32 theme_color(u32 c, int is_fill)
{
    const Theme *t = &THEMES[DK.theme];
    if (c == COLOR_AUTO) return t->text;
    if (c == COLOR_ACCENT) return t->accent[0];
    (void)is_fill;
    return c & 0xFFFFFF;
}

static void number_label(int n, int style, char *out, int size)
{
    int kind = style & 7, mark = style >> 3;
    char body[12];
    if ((kind == NUM_ALPHA_LC || kind == NUM_ALPHA_UC) && n <= 26 * 8) { /* z, then aa, bb */
        int len = (n - 1) / 26 + 1;
        memset(body, (kind == NUM_ALPHA_UC ? 'A' : 'a') + (n - 1) % 26, len);
        body[len] = 0;
    } else if ((kind == NUM_ROMAN_LC || kind == NUM_ROMAN_UC) && n < 100) {
        static const char *const tens[10] = {"", "x", "xx", "xxx", "xl", "l", "lx", "lxx", "lxxx", "xc"};
        static const char *const ones[10] = {"", "i", "ii", "iii", "iv", "v", "vi", "vii", "viii", "ix"};
        snprintf(body, sizeof body, "%s%s", tens[n / 10], ones[n % 10]);
        for (char *c = body; kind == NUM_ROMAN_UC && *c; c++)
            *c -= 'a' - 'A';
    } else
        snprintf(body, sizeof body, "%d", n);
    snprintf(out, size, "%s%s%s", mark == NUM_BOTH ? "(" : "", body,
             mark == NUM_PERIOD  ? "."
             : mark == NUM_PLAIN ? ""
                                 : ")");
}

float font_adv(int face, u32 cp, float pt)
{
    return gfx_adv_em(face, cp) * pt;
}

/* the letter that starts at byte i of UTF-8 text, and where the one after it starts */
static u32 cp_at(const char *t, int i, int *next)
{
    const char *q = t + i;
    u32 c = gfx_utf8_next(&q);
    *next = c ? (int)(q - t) : i + 1;
    return c;
}

/* ------------------------------------------------------------- model */
int deck_reveal = -1;
const Obj *deck_typing;
float deck_fly = 1;

static void slide_free(Slide *s)
{
    free(s->notes);
    for (int i = 0; i < s->n; i++)
        obj_free(&s->o[i]);
    free(s->o);
    free(s);
}

void obj_free(Obj *o)
{
    for (int i = 0; i < o->np; i++)
        free(o->p[i].s);
    free(o->p);
    free(o->img);
    memset(o, 0, sizeof *o);
}

static char *urls[250]; /* kept while the presentation is open, so that undo finds them again */
static int nurls;

int deck_url_add(const char *url)
{
    if (!url || !url[0]) return 0;
    for (int i = 0; i < nurls; i++)
        if (!strcmp(urls[i], url)) return LINK_WEB + i;
    if (nurls >= 250 || !(urls[nurls] = strdup(url))) return 0;
    return LINK_WEB + nurls++;
}

const char *deck_url(int link)
{
    return link >= LINK_WEB && link - LINK_WEB < nurls ? urls[link - LINK_WEB] : "";
}

void deck_urls_clear(void)
{
    while (nurls)
        free(urls[--nurls]);
}

void deck_reset(void)
{
    for (int i = 0; i < DK.n; i++)
        slide_free(DK.s[i]);
    free(DK.s);
    memset(&DK, 0, sizeof DK);
    DK.w = 960;
    DK.h = 540;
    deck_dropped = 0;
    slide_new_layout(0, 0);
    deck_modified = 0; /* the first blank slide is not a change */
}

static Slide *slide_alloc(void)
{
    Slide *s = calloc(1, sizeof *s);
    if (s) s->bg = COLOR_NONE;
    return s;
}

static int deck_insert(Slide *s, int at)
{
    if (DK.n + 1 > DK.cap) {
        int nc = DK.cap ? DK.cap * 2 : 16;
        Slide **p = realloc(DK.s, nc * sizeof(Slide *));
        if (!p) return 0;
        DK.s = p;
        DK.cap = nc;
    }
    if (at < 0 || at > DK.n) at = DK.n;
    memmove(&DK.s[at + 1], &DK.s[at], (DK.n - at) * sizeof(Slide *));
    DK.s[at] = s;
    DK.n++;
    deck_modified = 1;
    return 1;
}

int deck_reuse(const char *path, int after)
{
    Deck mine = DK; /* the loader fills DK, so ours is put by while it does */
    int modified = deck_modified, dropped = deck_dropped;
    memset(&DK, 0, sizeof DK);
    pptx_keep_urls = 1;
    int ok = pptx_load(path);
    pptx_keep_urls = 0;
    Deck theirs = DK;
    DK = mine;
    deck_modified = modified;
    deck_dropped = dropped + (ok ? deck_dropped : 0);
    int added = 0;
    float kx = theirs.w > 0 ? DK.w / theirs.w : 1, ky = theirs.h > 0 ? DK.h / theirs.h : 1, k = kx < ky ? kx : ky;
    for (int i = 0; i < theirs.n; i++) {
        Slide *s = theirs.s[i];
        for (int j = 0; ok && j < s->n; j++) { /* a page of another shape: everything moves and sizes with it */
            Obj *o = &s->o[j];
            o->x *= kx, o->w *= kx;
            o->y *= ky, o->h *= ky;
            for (int q = 0; k != 1 && q < o->np; q++)
                o->p[q].size2 = (u16)(o->p[q].size2 * k + 0.5f);
        }
        if (ok && deck_insert(s, after + 1 + added))
            added++;
        else
            slide_free(s);
    }
    free(theirs.s);
    return added;
}

Slide *slide_new(int at)
{
    Slide *s = slide_alloc();
    if (!s || !deck_insert(s, at)) {
        free(s);
        return NULL;
    }
    return s;
}

Obj *slide_add(Slide *s, int type, float x, float y, float w, float h)
{
    if (s->n + 1 > s->cap) {
        int nc = s->cap ? s->cap * 2 : 8;
        Obj *p = realloc(s->o, nc * sizeof(Obj));
        if (!p) return NULL;
        s->o = p;
        s->cap = nc;
    }
    Obj *o = &s->o[s->n++];
    memset(o, 0, sizeof *o);
    o->type = type;
    o->x = x;
    o->y = y;
    o->w = w;
    o->h = h;
    o->fill = type == OB_TEXT || type == OB_LINE || type == OB_ARROW || type == OB_PIC ? COLOR_NONE : COLOR_ACCENT;
    o->line = type == OB_LINE || type == OB_ARROW ? COLOR_ACCENT
                                                  : (type == OB_TEXT || type == OB_PIC ? COLOR_NONE : 0x2F528F);
    o->linew = type == OB_LINE || type == OB_ARROW ? 3 : 1.5f;
    o->valign = type == OB_TEXT ? VA_TOP : VA_MID;
    deck_modified = 1;
    return o;
}

void slide_del_obj(Slide *s, int i)
{
    if (i < 0 || i >= s->n) return;
    obj_free(&s->o[i]);
    memmove(&s->o[i], &s->o[i + 1], (s->n - i - 1) * sizeof(Obj));
    s->n--;
    deck_modified = 1;
}
void slide_to_front(Slide *s, int i)
{
    if (i < 0 || i >= s->n - 1) return;
    Obj t = s->o[i];
    memmove(&s->o[i], &s->o[i + 1], (s->n - i - 1) * sizeof(Obj));
    s->o[s->n - 1] = t;
    deck_modified = 1;
}
void slide_to_back(Slide *s, int i)
{
    if (i <= 0 || i >= s->n) return;
    Obj t = s->o[i];
    memmove(&s->o[1], &s->o[0], i * sizeof(Obj));
    s->o[0] = t;
    deck_modified = 1;
}

void fmt_default_para(SPara *p, int ph)
{
    memset(p, 0, sizeof *p);
    p->size2 = 36;
    p->color = COLOR_AUTO;
    if (ph == PH_TITLE) {
        p->size2 = 88;
        p->flags = 0;
    } else if (ph == PH_BODY) {
        p->size2 = 56;
        p->bullet = 1;
    } else if (ph == PH_SUBTITLE) {
        p->size2 = 48;
        p->align = AL_C;
    }
}

#define MAXFACE 200
static char faces[MAXFACE][48];
static int nfaces;

int deck_face(const char *name)
{
    if (!name || !name[0] || strlen(name) >= sizeof faces[0]) return 0;
    for (int i = 0; i < nfaces; i++)
        if (!strcmp(name, faces[i])) return i + 1;
    if (nfaces >= MAXFACE) return 0;
    snprintf(faces[nfaces], sizeof faces[0], "%s", name);
    return ++nfaces;
}

const char *deck_face_name(int face)
{
    return face > 0 && face <= nfaces ? faces[face - 1] : NULL;
}

SPara *obj_add_para(Obj *o, const char *text)
{
    if (o->np + 1 > o->pcap) {
        int nc = o->pcap ? o->pcap * 2 : 4;
        SPara *p = realloc(o->p, nc * sizeof(SPara));
        if (!p) return NULL;
        o->p = p;
        o->pcap = nc;
    }
    SPara *p = &o->p[o->np++];
    if (o->np > 1) {
        *p = o->p[o->np - 2];
    } else
        fmt_default_para(p, o->ph);
    p->s = strdup(text ? text : "");
    if (!p->s) {
        o->np--;
        return NULL;
    }
    return p;
}

static float share(const u16 *w, int n, int i)
{
    long all = 0, before = 0;
    for (int k = 0; k < n; k++) {
        all += w[k];
        if (k < i) before += w[k];
    }
    return all ? (float)before / all : n ? (float)i / n : 0;
}

float table_left(const Obj *o, int c)
{
    return share(o->tcw, o->cols, c);
}

float table_top(const Obj *o, int r)
{
    return share(o->trh, o->rows, r);
}

u32 table_ink(u32 back)
{
    int light = (back >> 16 & 255) * 3 + (back >> 8 & 255) * 6 + (back & 255);
    return light > 1300 ? RGB(30, 30, 30) : RGB(255, 255, 255);
}

void table_span(const Obj *o, int r, int c, int *rows, int *cols)
{
    *rows = *cols = 0;
    if ((o->joinl[r] | o->joinu[r]) >> c & 1) return;
    for (*cols = 1; c + *cols < o->cols && o->joinl[r] >> (c + *cols) & 1; ++*cols)
        ;
    for (*rows = 1; r + *rows < o->rows && o->joinu[r + *rows] >> c & 1; ++*rows)
        ;
}

int table_at(const Obj *o, float across, float down)
{
    int r = 0, c = 0;
    while (r + 1 < o->rows && down >= table_top(o, r + 1))
        r++;
    while (c + 1 < o->cols && across >= table_left(o, c + 1))
        c++;
    while (r > 0 && o->joinu[r] >> c & 1)
        r--;
    while (c > 0 && o->joinl[r] >> c & 1)
        c--;
    return r * o->cols + c;
}

int table_merge(Obj *o, int i, int down)
{
    int r = i / o->cols, c = i % o->cols, rs, cs, nr, nc;
    table_span(o, r, c, &rs, &cs);
    int br = down ? r + rs : r, bc = down ? c : c + cs; /* where the neighbour has to begin */
    if (!rs || br >= o->rows || bc >= o->cols) return 0;
    table_span(o, br, bc, &nr, &nc);
    if (!nr || (down ? nc != cs : nr != rs)) return 0;
    if (down)
        rs += nr;
    else
        cs += nc;
    SPara *to = &o->p[i], *from = &o->p[br * o->cols + bc];
    if (from->s[0]) { /* the words come across, on a line of their own */
        size_t have = strlen(to->s);
        char *s = realloc(to->s, have + strlen(from->s) + 2);
        if (s) {
            if (have) s[have++] = '\n';
            strcpy(s + have, from->s);
            to->s = s;
            from->s[0] = 0;
        }
    }
    for (int y = r; y < r + rs; y++)
        for (int x = c; x < c + cs; x++) {
            if (x > c) o->joinl[y] |= 1u << x;
            if (y > r) o->joinu[y] |= 1u << x;
        }
    return 1;
}

int table_split(Obj *o, int i)
{
    int r = i / o->cols, c = i % o->cols, rs, cs;
    table_span(o, r, c, &rs, &cs);
    if (rs * cs < 2) return 0;
    for (int y = r; y < r + rs; y++)
        for (int x = c; x < c + cs; x++) {
            o->joinl[y] &= ~(1u << x);
            o->joinu[y] &= ~(1u << x);
        }
    return 1;
}

void obj_set_text(Obj *o, const char *text)
{
    SPara base, *old = o->p;
    int nold = o->np;
    if (nold)
        base = old[0];
    else
        fmt_default_para(&base, o->ph);
    /* each line keeps the settings of the line it was: lines are matched from both ends, so that adding or removing
     * one does not shift every list level below it */
    int lines = 1, head = 0, tail = 0;
    for (const char *c = text; *c; c++)
        lines += *c == '\n';
    const char *a = text;
    while (head < nold && head < lines) {
        const char *nl = strchr(a, '\n');
        int n = nl ? (int)(nl - a) : (int)strlen(a);
        if ((int)strlen(old[head].s) != n || memcmp(old[head].s, a, n)) break;
        head++;
        a = nl ? nl + 1 : a + n;
    }
    const char *end = text + strlen(text);
    while (tail < nold - head && tail < lines - head) {
        const char *from = end;
        while (from > text && from[-1] != '\n')
            from--;
        const SPara *o1 = &old[nold - 1 - tail];
        if ((int)strlen(o1->s) != (int)(end - from) || memcmp(o1->s, from, end - from)) break;
        tail++;
        end = from > text ? from - 1 : from;
    }
    o->p = NULL;
    o->np = o->pcap = 0;
    a = text;
    for (int i = 0;; i++) {
        const char *nl = strchr(a, '\n');
        int n = nl ? (int)(nl - a) : (int)strlen(a);
        SPara *p = obj_add_para(o, "");
        if (!p) break;
        free(p->s);
        int was = i < head ? i : i >= lines - tail ? nold - (lines - i) : i < nold - tail ? i : nold - tail - 1;
        SPara keep = was >= 0 && was < nold ? old[was] : base;
        keep.s = NULL;
        *p = keep;
        p->s = strndup(a, n);
        if (!p->s) {
            o->np--;
            break;
        }
        if (!nl) break;
        a = nl + 1;
    }
    for (int i = 0; i < nold; i++)
        free(old[i].s);
    free(old);
    deck_modified = 1;
}

char *obj_get_text(Obj *o)
{
    long n = 1;
    for (int i = 0; i < o->np; i++)
        n += strlen(o->p[i].s ? o->p[i].s : "") + 1;
    char *r = malloc(n);
    if (!r) return NULL;
    r[0] = 0;
    for (int i = 0; i < o->np; i++) {
        strcat(r, o->p[i].s ? o->p[i].s : "");
        if (i + 1 < o->np) strcat(r, "\n");
    }
    return r;
}

char *obj_get_outline(Obj *o)
{
    long n = 1;
    for (int i = 0; i < o->np; i++)
        n += strlen(o->p[i].s ? o->p[i].s : "") + 1 + 16;
    char *r = malloc(n), *w = r;
    if (!r) return NULL;
    for (int i = 0; i < o->np; i++) {
        for (int k = 0; o->p[i].bullet && k < o->p[i].level; k++)
            *w++ = ' ', *w++ = ' ';
        for (const char *s = o->p[i].s; s && *s; s++)
            *w++ = *s;
        if (i + 1 < o->np) *w++ = '\n';
    }
    *w = 0;
    return r;
}

void obj_set_outline(Obj *o, const char *text)
{
    /* which lines are bulleted is only known once they are matched to what they were, so the indents are taken off
     * first, and given back to the lines that turn out not to be */
    char *bare = malloc(strlen(text) + 1), *w = bare;
    int lines = 1, at = 0;
    for (const char *c = text; *c; c++)
        lines += *c == '\n';
    u16 *spaces = calloc(lines, sizeof *spaces);
    if (!bare || !spaces) {
        free(bare);
        free(spaces);
        return;
    }
    for (const char *c = text;;) {
        int n = 0;
        while (c[n] == ' ')
            n++;
        spaces[at++] = n > 60000 ? 60000 : n;
        c += n;
        while (*c && *c != '\n')
            *w++ = *c++;
        if (!*c) break;
        *w++ = *c++;
    }
    *w = 0;
    obj_set_text(o, bare);
    for (int i = 0; i < o->np && i < lines; i++) {
        SPara *p = &o->p[i];
        int keep = spaces[i];
        if (p->bullet) {
            p->level = keep / 2 > 8 ? 8 : keep / 2;
            keep -= 2 * p->level;
        }
        if (!keep) continue;
        char *s = malloc(keep + strlen(p->s) + 1);
        if (!s) continue;
        memset(s, ' ', keep);
        strcpy(s + keep, p->s);
        free(p->s);
        p->s = s;
    }
    free(bare);
    free(spaces);
}

Slide *slide_new_layout(int at, int layout)
{
    Slide *s = slide_new(at);
    if (!s) return NULL;
    Obj *o;
    switch (layout) {
    case 0: {
        SPara *p;
        o = slide_add(s, OB_TEXT, 120, 88, 720, 188);
        if (o) {
            o->ph = PH_TITLE;
            o->valign = VA_BOT;
            p = obj_add_para(o, "");
            if (p) p->align = AL_C;
        }
        o = slide_add(s, OB_TEXT, 120, 284, 720, 130);
        if (o) {
            o->ph = PH_SUBTITLE;
            o->valign = VA_TOP;
            obj_add_para(o, "");
        }
        break;
    }
    case 1:
        o = slide_add(s, OB_TEXT, 66, 28, 828, 100);
        if (o) {
            o->ph = PH_TITLE;
            o->valign = VA_MID;
            obj_add_para(o, "");
        }
        o = slide_add(s, OB_TEXT, 66, 138, 828, 360);
        if (o) {
            o->ph = PH_BODY;
            o->valign = VA_TOP;
            obj_add_para(o, "");
        }
        break;
    case 2:
        o = slide_add(s, OB_TEXT, 66, 28, 828, 100);
        if (o) {
            o->ph = PH_TITLE;
            o->valign = VA_MID;
            obj_add_para(o, "");
        }
        break;
    case 4: /* two content boxes side by side */
        o = slide_add(s, OB_TEXT, 66, 28, 828, 100);
        if (o) {
            o->ph = PH_TITLE;
            o->valign = VA_MID;
            obj_add_para(o, "");
        }
        for (int k = 0; k < 2; k++) {
            o = slide_add(s, OB_TEXT, 66 + k * 422, 138, 406, 360);
            if (o) {
                o->ph = PH_BODY;
                o->valign = VA_TOP;
                obj_add_para(o, "");
            }
        }
        break;
    case 6: /* comparison: two columns, each with a heading of its own */
        o = slide_add(s, OB_TEXT, 66, 28, 828, 100);
        if (o) {
            o->ph = PH_TITLE;
            o->valign = VA_MID;
            obj_add_para(o, "");
        }
        for (int k = 0; k < 2; k++) {
            o = slide_add(s, OB_TEXT, 66 + k * 422, 134, 406, 56);
            if (o) {
                o->ph = PH_BODY;
                o->valign = VA_BOT;
                SPara *p = obj_add_para(o, "");
                if (p) p->bullet = 0, p->flags |= F_B;
            }
            o = slide_add(s, OB_TEXT, 66 + k * 422, 198, 406, 300);
            if (o) {
                o->ph = PH_BODY;
                o->valign = VA_TOP;
                obj_add_para(o, "");
            }
        }
        break;
    case 5: { /* section header: a heading low on the slide with a line under it */
        SPara *p;
        o = slide_add(s, OB_TEXT, 66, 134, 828, 224);
        if (o) {
            o->ph = PH_TITLE;
            o->valign = VA_BOT;
            p = obj_add_para(o, "");
            if (p) p->align = AL_L;
        }
        o = slide_add(s, OB_TEXT, 66, 362, 828, 110);
        if (o) {
            o->ph = PH_SUBTITLE;
            o->valign = VA_TOP;
            p = obj_add_para(o, "");
            if (p) p->align = AL_L;
        }
        break;
    }
    }
    for (int i = 0; i < s->n; i++) { /* placed above for a 960 x 540 slide; fit the deck's own */
        s->o[i].x *= DK.w / 960.f;
        s->o[i].w *= DK.w / 960.f;
        s->o[i].y *= DK.h / 540.f;
        s->o[i].h *= DK.h / 540.f;
    }
    return s;
}

static int has_content(const Obj *o)
{
    if (o->img || o->type != OB_TEXT) return 1;
    for (int i = 0; i < o->np; i++)
        if (o->p[i].s && o->p[i].s[0]) return 1;
    return 0;
}

/* The new layout's boxes take what the old ones of the same kind held (a subtitle and a body stand in for each other);
   a box with words that the layout has no place for stays where it was, and everything else is left alone. */
int slide_set_layout(int at, int layout)
{
    if (at < 0 || at >= DK.n) return 0;
    Slide *tmp = slide_new_layout(at + 1, layout); /* made beside it, only to see where its boxes go */
    if (!tmp) return 0;
    Slide *s = DK.s[at];
    Obj *all = calloc(s->n + tmp->n + 1, sizeof *all);
    char *used = calloc(s->n + 1, 1);
    int n = 0;
    if (!all || !used) {
        free(all);
        free(used);
        slide_delete(at + 1);
        return 0;
    }
    for (int k = 0; k < tmp->n; k++) {
        Obj *want = &tmp->o[k];
        int body = want->ph == PH_BODY || want->ph == PH_SUBTITLE, found = -1;
        for (int pass = 0; pass < 2 && found < 0; pass++) /* its own kind first */
            for (int i = 0; i < s->n && found < 0; i++) {
                int ph = s->o[i].ph;
                if (!used[i] && ph && (ph == want->ph || (pass && body && (ph == PH_BODY || ph == PH_SUBTITLE))))
                    found = i;
            }
        if (found >= 0) {
            used[found] = 1;
            all[n] = s->o[found];
            all[n].x = want->x, all[n].y = want->y, all[n].w = want->w, all[n].h = want->h;
            all[n].ph = want->ph;
            all[n].valign = want->valign;
            for (int p = 0; p < all[n].np && want->np; p++)
                all[n].p[p].align = want->p[0].align;
            n++;
        } else {
            all[n++] = *want;
            memset(want, 0, sizeof *want); /* now owned by the slide */
        }
    }
    for (int i = 0; i < s->n; i++) {
        if (used[i]) continue;
        if (s->o[i].ph && !has_content(&s->o[i])) {
            obj_free(&s->o[i]);
            continue;
        }
        all[n++] = s->o[i]; /* still a title or a body, for a later layout to claim */
    }
    free(used);
    free(s->o);
    s->o = all;
    s->n = n;
    s->cap = n;
    slide_delete(at + 1);
    return 1;
}

/* which of the layout's boxes stands for each placeholder; returns how far out of place they all are */
static float match_layout(const Slide *s, const Slide *want, int *into)
{
    float off = 0;
    u8 used[16] = {0};
    for (int i = 0; i < s->n; i++) {
        const Obj *o = &s->o[i];
        into[i] = -1;
        if (!o->ph) continue;
        int body = o->ph == PH_BODY || o->ph == PH_SUBTITLE;
        float near = 0;
        for (int k = 0; k < want->n && k < 16; k++) {
            const Obj *w = &want->o[k];
            if (used[k] || (w->ph != o->ph && !(body && (w->ph == PH_BODY || w->ph == PH_SUBTITLE)))) continue;
            float d = fabsf(w->x - o->x) + fabsf(w->y - o->y) + fabsf(w->w - o->w) + fabsf(w->h - o->h) +
                      (w->ph == o->ph ? 0 : 400);
            if (into[i] < 0 || d < near) into[i] = k, near = d;
        }
        if (into[i] >= 0) {
            const Obj *w = &want->o[into[i]]; /* alignment tells apart layouts that moving the box would not */
            used[into[i]] = 1, off += near;
            if (o->np && w->np && o->p[0].align != w->p[0].align) off += 500;
        } else
            off += 5000; /* no place for it in this layout */
    }
    for (int k = 0; k < want->n && k < 16; k++)
        if (want->o[k].ph && !used[k]) off += 1000;
    return off;
}

int slide_reset(int at)
{
    if (at < 0 || at >= DK.n) return 0;
    Slide *s = DK.s[at];
    int count = 0;
    for (int i = 0; i < s->n; i++)
        count += s->o[i].ph != 0;
    int *into = malloc((s->n + 1) * sizeof *into);
    if (!count || !into) {
        free(into);
        return 0;
    }
    int best = -1; /* the slide doesn't record its layout: take the one it is closest to */
    float least = 0;
    for (int layout = 0; layout < 7; layout++) {
        Slide *tmp = slide_new_layout(at + 1, layout);
        if (!tmp) break;
        float off = match_layout(s, tmp, into);
        slide_delete(at + 1);
        if (best < 0 || off < least) best = layout, least = off;
    }
    Slide *tmp = best < 0 ? NULL : slide_new_layout(at + 1, best);
    if (tmp) {
        match_layout(s, tmp, into);
        for (int i = 0; i < s->n; i++) {
            if (into[i] < 0) continue;
            Obj *o = &s->o[i];
            const Obj *w = &tmp->o[into[i]];
            o->x = w->x, o->y = w->y, o->w = w->w, o->h = w->h;
            o->valign = w->valign, o->fill = w->fill, o->line = w->line, o->linew = w->linew;
            o->shadow = 0, o->flip = 0, o->dash = 0;
            for (int p = 0; p < o->np; p++) {
                char *text = o->p[p].s;
                if (w->np)
                    o->p[p] = w->p[0];
                else
                    fmt_default_para(&o->p[p], w->ph);
                o->p[p].s = text;
            }
        }
        slide_delete(at + 1);
    }
    free(into);
    return tmp != NULL;
}

Slide *slide_dup(int at)
{
    Slide *src = DK.s[at], *d = slide_alloc();
    if (!d) return NULL;
    d->bg = src->bg;
    d->fade = src->fade;
    d->trans = src->trans;
    d->speed = src->speed;
    d->after = src->after;
    d->hidden = src->hidden;
    d->notes = src->notes ? strdup(src->notes) : NULL;
    for (int i = 0; i < src->n; i++) {
        Obj *so = &src->o[i];
        Obj *o = slide_add(d, so->type, so->x, so->y, so->w, so->h);
        if (!o) continue;
        Obj keep = *so;
        keep.p = NULL;
        keep.np = keep.pcap = 0;
        keep.img = NULL;
        *o = keep;
        for (int k = 0; k < so->np; k++) {
            SPara *p = obj_add_para(o, so->p[k].s);
            if (p) {
                char *s = p->s;
                *p = so->p[k];
                p->s = s;
            }
        }
        if (so->img) {
            o->img = malloc(so->imgn);
            if (o->img)
                memcpy(o->img, so->img, so->imgn);
            else
                o->imgn = 0;
        }
    }
    if (!deck_insert(d, at + 1)) {
        slide_free(d);
        return NULL;
    }
    return d;
}

/* a section heading stays where it is when its first slide goes elsewhere */
static void section_stays(int at)
{
    Slide *s = DK.s[at], *next = at + 1 < DK.n ? DK.s[at + 1] : NULL;
    if (!s->section[0] || !next || next->section[0]) return;
    memcpy(next->section, s->section, sizeof next->section);
    s->section[0] = 0;
}

void slide_delete(int at)
{
    if (DK.n <= 1 || at < 0 || at >= DK.n) return;
    section_stays(at);
    slide_free(DK.s[at]);
    memmove(&DK.s[at], &DK.s[at + 1], (DK.n - at - 1) * sizeof(Slide *));
    DK.n--;
    deck_modified = 1;
}

void slide_move(int from, int to)
{
    if (from < 0 || from >= DK.n || to < 0 || to >= DK.n || from == to) return;
    section_stays(from);
    Slide *s = DK.s[from];
    if (from < to)
        memmove(&DK.s[from], &DK.s[from + 1], (to - from) * sizeof(Slide *));
    else
        memmove(&DK.s[to + 1], &DK.s[to], (from - to) * sizeof(Slide *));
    DK.s[to] = s;
    deck_modified = 1;
}

/* ------------------------------------------------------------- snapshots */
struct DeckSnap {
    Slide **s;
    int n;
    float w, h;
    int theme, numbers, date, loop;
    char footer[sizeof DK.footer];
};

static Slide *slide_clone(const Slide *src)
{
    Slide *d = slide_alloc();
    if (!d) return NULL;
    d->bg = src->bg;
    d->fade = src->fade;
    d->trans = src->trans;
    d->speed = src->speed;
    d->after = src->after;
    d->hidden = src->hidden;
    memcpy(d->section, src->section, sizeof d->section);
    d->notes = src->notes ? strdup(src->notes) : NULL;
    d->o = malloc((src->n ? src->n : 1) * sizeof(Obj));
    if (!d->o) {
        free(d);
        return NULL;
    }
    d->cap = src->n ? src->n : 1;
    d->n = 0;
    for (int i = 0; i < src->n; i++) {
        const Obj *so = &src->o[i];
        Obj *o = &d->o[i];
        *o = *so;
        o->p = malloc((so->np ? so->np : 1) * sizeof(SPara));
        o->pcap = o->p ? (so->np ? so->np : 1) : 0;
        o->np = 0;
        if (o->p) {
            for (int k = 0; k < so->np; k++) {
                o->p[k] = so->p[k];
                o->p[k].s = strdup(so->p[k].s ? so->p[k].s : "");
                if (o->p[k].s)
                    o->np++;
                else
                    break;
            }
        }
        if (so->img) {
            o->img = malloc(so->imgn);
            if (o->img)
                memcpy(o->img, so->img, so->imgn);
            else
                o->imgn = 0;
        }
        d->n++;
    }
    return d;
}

DeckSnap *deck_snap(void)
{
    DeckSnap *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->w = DK.w;
    d->h = DK.h;
    d->theme = DK.theme;
    d->numbers = DK.numbers;
    d->date = DK.date;
    d->loop = DK.loop;
    memcpy(d->footer, DK.footer, sizeof d->footer);
    d->s = calloc(DK.n ? DK.n : 1, sizeof(Slide *));
    if (!d->s) {
        free(d);
        return NULL;
    }
    for (int i = 0; i < DK.n; i++) {
        d->s[i] = slide_clone(DK.s[i]);
        if (!d->s[i]) {
            deck_snap_free(d);
            return NULL;
        }
        d->n++;
    }
    return d;
}

void deck_snap_restore(DeckSnap *d)
{
    if (!d) return;
    for (int i = 0; i < DK.n; i++)
        slide_free(DK.s[i]);
    free(DK.s);
    DK.n = 0;
    DK.cap = d->n;
    DK.w = d->w;
    DK.h = d->h;
    DK.theme = d->theme;
    DK.numbers = d->numbers;
    DK.date = d->date;
    DK.loop = d->loop;
    memcpy(DK.footer, d->footer, sizeof DK.footer);
    DK.s = calloc(d->n ? d->n : 1, sizeof(Slide *));
    if (!DK.s) {
        DK.cap = 0;
        return;
    }
    for (int i = 0; i < d->n; i++) {
        Slide *s = slide_clone(d->s[i]);
        if (s) DK.s[DK.n++] = s;
    }
    if (!DK.n) slide_new_layout(0, 0);
    deck_modified = 1;
}

void deck_snap_free(DeckSnap *d)
{
    if (!d) return;
    for (int i = 0; i < d->n; i++)
        slide_free(d->s[i]);
    free(d->s);
    free(d);
}

/* ------------------------------------------------------------- text layout */
#define INSET      7.2f
#define BULLET_IND 27.0f

static int pface(const SPara *p)
{
    return FACE(p->font & 1, p->flags & F_B, p->flags & F_I);
}

/* the run a byte of the paragraph is in, NULL where the paragraph's own format holds */
static const SRun *run_at(const SRun *r, int n, int k)
{
    for (int i = 0; i < n; i++)
        if (k >= r[i].start && k < r[i].start + r[i].len) return &r[i];
    return NULL;
}

static int face_at(const SPara *p, const SRun *r, int n, int k)
{
    const SRun *run = run_at(r, n, k);
    return run ? FACE(p->font & 1, run->flags & F_B, run->flags & F_I) : pface(p);
}

static void layout_at(const Obj *o, float scale, TLayout *L)
{
    L->n = 0;
    L->scale = scale;
    L->total_h = 0;
    float avail = o->w - 2 * INSET;
    float y = 0;
    for (int pi = 0; pi < o->np; pi++) {
        const SPara *p = &o->p[pi];
        float pt = p->size2 / 2.0f * scale;
        int face = pface(p);
        float ind = (p->bullet ? BULLET_IND * scale : 0) + p->level * 36.0f * scale, wmax = avail - ind;
        if (wmax < 10) wmax = 10;
        float asc = gfx_ascent_em(face) * pt, desc = gfx_descent_em(face) * pt;
        float lh = (asc + desc) * 1.08f * (p->spread ? p->spread / 10.f : 1);
        int len = p->s ? (int)strlen(p->s) : 0, start = 0;
        int nr;
        const SRun *rr = deck_runs(p, &nr);
        if (pi > 0) y += pt * 0.18f; /* space before */
        do {
            float x = 0, brkx = 0;
            int brk = -1, i = start, end = -1, hard = 0;
            for (int nx; i < len; i = nx) {
                u32 c = cp_at(p->s, i, &nx);
                if (c == '\n') {
                    end = i;
                    i++;
                    hard = 1;
                    break;
                }
                float adv = font_adv(face_at(p, rr, nr, i), c, pt);
                if (x + adv > wmax && i > start && c != ' ') {
                    if (brk >= 0) {
                        end = brk;
                        i = brk;
                    } else
                        end = i;
                    break;
                }
                x += adv;
                if (c == ' ' || c == '-') {
                    brk = i + 1;
                    brkx = x;
                }
            }
            (void)brkx;
            if (end < 0) end = i;
            if (end > len) end = len;
            float w = 0;
            for (int k = start, nx; k < end; k = nx) {
                u32 c = cp_at(p->s, k, &nx);
                if (c != '\n') w += font_adv(face_at(p, rr, nr, k), c, pt);
            }
            int e2 = end;
            while (e2 > start && p->s[e2 - 1] == ' ') {
                w -= font_adv(face_at(p, rr, nr, e2 - 1), ' ', pt);
                e2--;
            }
            if (L->n < 256) {
                TLine *l = &L->ln[L->n++];
                l->para = pi;
                l->start = start;
                l->end = end;
                l->w = w;
                l->h = lh;
                l->asc = asc * 1.08f;
                l->y = y;
                float bx = ind;
                l->x = INSET + bx + (p->align == AL_C ? (wmax - w) / 2 : p->align == AL_R ? wmax - w : 0);
                l->sp = 0;
                l->jend = 0;
                /* justified: every line but the last, and one broken by hand, reaches both sides */
                if (p->align == AL_J && !hard && end < len && e2 > start && wmax > w) {
                    int spaces = 0;
                    for (int k = start; k < e2; k++)
                        spaces += p->s[k] == ' ';
                    if (spaces) l->sp = (wmax - w) / spaces, l->jend = e2, l->w = wmax;
                }
            }
            y += lh;
            start = hard ? i : end; /* a hard break: continue after the '\n', or this line repeats forever */
            if (hard && start >= len) break;
        } while (start < len);
        if (len == 0 && 0) y += lh;
    }
    L->total_h = y;
}

void obj_layout(const Obj *o, TLayout *L)
{
    float scale = 1.0f;
    layout_at(o, scale, L);
    if (o->ph == PH_TITLE || o->ph == PH_BODY || o->ph == PH_SUBTITLE) { /* shrink text on overflow */
        int guard = 0;
        while (L->total_h > o->h - 2 * 3.6f && scale > 0.35f && guard++ < 14) {
            scale *= 0.92f;
            layout_at(o, scale, L);
        }
    }
    float top = 3.6f;
    if (o->valign == VA_MID)
        top = (o->h - L->total_h) / 2;
    else if (o->valign == VA_BOT)
        top = o->h - L->total_h - 3.6f;
    L->top = top;
    for (int i = 0; i < L->n; i++)
        L->ln[i].y += top;
}

int obj_hit_text(const Obj *o, float lx, float ly, int *para, int *idx)
{
    TLayout L;
    obj_layout(o, &L);
    if (!L.n) {
        *para = 0;
        *idx = 0;
        return 0;
    }
    int li = 0;
    for (int i = 0; i < L.n; i++)
        if (L.ln[i].y <= ly) li = i;
    TLine *l = &L.ln[li];
    const SPara *p = &o->p[l->para];
    float pt = p->size2 / 2.0f * L.scale;
    int nr;
    const SRun *rr = deck_runs(p, &nr);
    float x = l->x;
    int k = l->start;
    for (int nx; k < l->end; k = nx) {
        if (p->s[k] == '\n') break;
        float a =
            font_adv(face_at(p, rr, nr, k), cp_at(p->s, k, &nx), pt) + (p->s[k] == ' ' && k < l->jend ? l->sp : 0);
        if (lx < x + a / 2) break;
        x += a;
    }
    *para = l->para;
    *idx = k;
    return 1;
}

int obj_caret_pos(const Obj *o, int para, int idx, float *x, float *y, float *h)
{
    TLayout L;
    obj_layout(o, &L);
    if (para < 0 || para >= o->np) return 0;
    const SPara *p = &o->p[para];
    float pt = p->size2 / 2.0f * L.scale;
    int nr;
    const SRun *rr = deck_runs(p, &nr);
    for (int i = 0; i < L.n; i++) {
        TLine *l = &L.ln[i];
        if (l->para != para) continue;
        int last = i + 1 >= L.n || L.ln[i + 1].para != para;
        if (idx < l->end || last) {
            float cx = l->x;
            for (int k = l->start, nx; k < idx && k < l->end; k = nx)
                cx += font_adv(face_at(p, rr, nr, k), cp_at(p->s, k, &nx), pt) +
                      (p->s[k] == ' ' && k < l->jend ? l->sp : 0);
            *x = cx;
            *y = l->y;
            *h = l->h;
            return 1;
        }
    }
    /* empty paragraph without layout line */
    *x = INSET;
    *y = L.top;
    *h = o->p[para].size2 / 2.0f;
    return 1;
}

/* ------------------------------------------------------------- rendering */
static u32 rgba(u32 rgb)
{
    return ((rgb & 0xFFFFFF) << 8) | 255;
}

static void poly_outline(const float *xy, int n, float w, u32 c, int closed)
{
    int m = closed ? n : n - 1;
    for (int i = 0; i < m; i++) {
        float x1 = xy[i * 2], y1 = xy[i * 2 + 1], x2 = xy[((i + 1) % n) * 2], y2 = xy[((i + 1) % n) * 2 + 1];
        int steps = (int)(w + 0.5f);
        if (steps < 1) steps = 1;
        float dx = x2 - x1, dy = y2 - y1, len = sqrtf(dx * dx + dy * dy);
        float nx = len > 0 ? -dy / len : 0, ny = len > 0 ? dx / len : 0;
        for (int s = 0; s < steps; s++) {
            float o = s - (steps - 1) / 2.0f;
            gfx_line(x1 + nx * o, y1 + ny * o, x2 + nx * o, y2 + ny * o, c);
        }
    }
}

/* a shape's outline and fill, mirrored within its box when it is flipped */
static int mirror;
static float mirror_x, mirror_y; /* twice the box's centre */
static float turn_c = 1, turn_s; /* and the angle the shape is turned about that centre */

static void mirrored(const float *in, int n, float *out)
{
    int reverse = mirror == 1 || mirror == 2; /* keep the winding as it was */
    for (int i = 0; i < n; i++) {
        int at = reverse ? n - 1 - i : i;
        out[at * 2] = mirror & 1 ? mirror_x - in[i * 2] : in[i * 2];
        out[at * 2 + 1] = mirror & 2 ? mirror_y - in[i * 2 + 1] : in[i * 2 + 1];
        if (turn_s != 0 || turn_c != 1) {
            float dx = out[at * 2] - mirror_x / 2, dy = out[at * 2 + 1] - mirror_y / 2;
            out[at * 2] = mirror_x / 2 + dx * turn_c - dy * turn_s;
            out[at * 2 + 1] = mirror_y / 2 + dx * turn_s + dy * turn_c;
        }
    }
}
/* A shaded filling: while one is set, shapes of the colour it starts from are cut into bands across the object */
static struct {
    int way; /* as Obj.shade_way; 0 when nothing is shaded */
    u32 from, to;
    int nmid;
    u32 mid[4];
    u8 mid_at[4];
    float at, span; /* the object's left or top, and its width or height */
} shading;

/* the part of a polygon on one side of a level: side 1 keeps what is past it, -1 what is short of it */
static int cut(const float *in, int n, int axis, float level, float side, float *out)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        const float *p = in + 2 * i, *q = in + 2 * ((i + 1) % n);
        float dp = (p[axis] - level) * side, dq = (q[axis] - level) * side;
        if (dp >= 0) out[2 * m] = p[0], out[2 * m + 1] = p[1], m++;
        if ((dp >= 0) != (dq >= 0)) {
            float t = dp / (dp - dq);
            out[2 * m] = p[0] + (q[0] - p[0]) * t, out[2 * m + 1] = p[1] + (q[1] - p[1]) * t, m++;
        }
    }
    return m;
}

/* the colour a part of 31 along the shading, through whatever lies between its ends */
static u32 shade_at(int step)
{
    float at = step * 100.0f / 31, lo = 0, hi = 100;
    u32 a = shading.from, b = shading.to;
    for (int k = 0; k < shading.nmid; k++) {
        float s = shading.mid_at[k];
        if (s <= at && s >= lo) lo = s, a = shading.mid[k];
        if (s > at && s < hi) hi = s, b = shading.mid[k];
    }
    float f = hi > lo ? (at - lo) / (hi - lo) : 0;
    u32 c = 0;
    for (int bit = 0; bit < 32; bit += 8) {
        int from = a >> bit & 255, end = b >> bit & 255;
        c |= (u32)(from + (int)((end - from) * f)) << bit;
    }
    return c;
}

static void banded(const float *xy, int n)
{
    int way = shading.way - 1, axis = way & 1;
    float step = shading.span / 32;
    for (int i = 0; i < 32; i++) {
        float first[140], band[150], m[150];
        int k = cut(xy, n, axis, shading.at + step * i, 1, first);
        k = cut(first, k, axis,
                shading.at + step * (i + 1) +
                    (i < 31 && (shading.from & 255) == 255 ? 0.5f : 0) /* no overlap to show through */,
                -1, band);
        if (k < 3 || k > 64) continue;
        int to = way >= 2 ? 31 - i : i;
        u32 c = shade_at(to);
        mirrored(band, k, m);
        gfx_poly(m, k, c);
    }
}

static void spoly(const float *xy, int n, u32 c)
{
    float m[128];
    if (n > 64) return;
    if (shading.way && c == shading.from) {
        banded(xy, n);
        return;
    }
    mirrored(xy, n, m);
    gfx_poly(m, n, c);
}
static int dashing; /* the outline being drawn: 0 solid, 1 dashed, 2 dotted */

static void soutline(const float *xy, int n, float w, u32 c, int closed)
{
    float m[128];
    if (n > 64) return;
    mirrored(xy, n, m);
    if (!dashing) {
        poly_outline(m, n, w, c, closed);
        return;
    }
    float on = dashing == 1 ? w * 4 : w, off = dashing == 1 ? w * 3 : w * 2;
    if (on < 2) on = 2;
    if (off < 2) off = 2;
    float left = on; /* of the dash or gap being laid, which carries on round the corners */
    int inked = 1;
    for (int i = 0; i < (closed ? n : n - 1); i++) {
        float ax = m[2 * i], ay = m[2 * i + 1], bx = m[2 * ((i + 1) % n)], by = m[2 * ((i + 1) % n) + 1];
        float len = hypotf(bx - ax, by - ay), done = 0;
        while (len - done > 0.01f) {
            float step = fminf(left, len - done);
            if (inked) {
                float seg[4] = {ax + (bx - ax) * done / len, ay + (by - ay) * done / len,
                                ax + (bx - ax) * (done + step) / len, ay + (by - ay) * (done + step) / len};
                poly_outline(seg, 2, w, c, 0);
            }
            done += step;
            left -= step;
            if (left <= 0.01f) {
                inked = !inked;
                left = inked ? on : off;
            }
        }
    }
}
static void srect(float x, float y, float w, float h, u32 c)
{
    if (turn_s != 0 || turn_c != 1 || (shading.way && c == shading.from)) {
        spoly((float[]){x, y, x + w, y, x + w, y + h, x, y + h}, 4, c);
        return;
    }
    gfx_rect(mirror & 1 ? mirror_x - x - w : x, mirror & 2 ? mirror_y - y - h : y, w, h, c);
}

static int line_faint; /* how solid outlines are while a glow is laid down; 0 is as they are */

void obj_render(const Obj *o, float ox, float oy, float k, int flags, int edit, int cp, int ci)
{
    float x = ox + o->x * k, y = oy + o->y * k, w = o->w * k, h = o->h * k;
    int hasfill = o->fill != COLOR_NONE, hasline = o->line != COLOR_NONE;
    u32 fc = hasfill ? rgba(theme_color(o->fill, 1)) : 0, lc = hasline ? rgba(theme_color(o->line, 0)) : 0;
    if (line_faint) lc = (lc & ~255u) | (u32)line_faint; /* a ring of a glow */
    if (o->clear && o->fill == o->clearfill) fc = (fc & ~255u) | (255 * (100 - o->clear) / 100);
    float lw = o->linew * k;
    if (lw < 1) lw = 1;
    if (o->glow && o->effects && !line_faint && o->type != OB_PIC && o->type != OB_LINE && o->type != OB_ARROW &&
        o->type != OB_TABLE) { /* faint outlines, each narrower, so that it thickens towards the shape */
        for (int ring = 3; ring >= 1; ring--) {
            Obj halo = *o;
            halo.glow = 0, halo.shadow = 0, halo.np = 0, halo.fill = COLOR_NONE, halo.paint = 0, halo.dash = 0;
            halo.line = o->glow_c, halo.linew = o->glow * 2.0f * ring / 3;
            line_faint = 45;
            obj_render(&halo, ox, oy, k, flags, 0, 0, 0);
            line_faint = 0;
        }
    }
    if (o->shadow && hasfill && o->type != OB_PIC && o->type != OB_LINE && o->type != OB_TABLE) {
        Obj cast = *o; /* the same outline, dark, a little down and right */
        cast.shadow = 0, cast.np = 0, cast.line = COLOR_NONE, cast.fill = 0x101010;
        cast.clear = o->fill == o->clearfill ? o->clear : 0, cast.clearfill = cast.fill;
        obj_render(&cast, ox + 9 * k, oy + 9 * k, k, flags, 0, 0, 0);
    }
    mirror = o->type == OB_LINE || o->type == OB_ARROW || o->type == OB_PIC || o->type == OB_TABLE ? 0 : o->flip;
    mirror_x = 2 * x + w, mirror_y = 2 * y + h;
    int turns = o->rot && o->type != OB_LINE && o->type != OB_ARROW && o->type != OB_PIC && o->type != OB_TABLE;
    float angle = turns ? o->rot / 60000.0f * (float)(M_PI / 180) : 0;
    turn_c = turns ? cosf(angle) : 1, turn_s = turns ? sinf(angle) : 0;
    dashing = o->dash;
    shading.way = hasfill && o->paint && o->fill == o->paint_for ? o->shade_way : 0;
    if (shading.way) {
        shading.from = fc, shading.to = (rgba(theme_color(o->shade_to, 1)) & ~255u) | (fc & 255); /* as see-through */
        shading.nmid = o->paint == SHADE_OWN ? 0 : o->nmid; /* one chosen here has its two colours only */
        for (int k = 0; k < shading.nmid; k++)
            shading.mid_at[k] = o->mid_at[k], shading.mid[k] = (rgba(theme_color(o->mid[k], 1)) & ~255u) | (fc & 255);
        shading.at = shading.way & 1 ? x : y, shading.span = shading.way & 1 ? w : h;
    }
    switch (o->type) {
    case OB_RECT:
    case OB_TEXT:
        if (hasfill) srect(x, y, w, h, fc);
        if (hasline) soutline((float[]){x, y, x + w, y, x + w, y + h, x, y + h}, 4, lw, lc, 1);
        break;
    case OB_RRECT: {
        float r = fminf(w, h) * 0.16f, pts[64];
        int n = 0;
        for (int c = 0; c < 4; c++) {
            float cx = c == 0 || c == 3 ? x + r : x + w - r, cy = c < 2 ? y + r : y + h - r;
            float a0 = (c == 0 ? M_PI : c == 1 ? 1.5 * M_PI : c == 2 ? 0 : 0.5 * M_PI);
            for (int s = 0; s <= 3; s++) {
                float a = a0 + s * (M_PI / 2) / 3;
                pts[n++] = cx + cosf(a) * r;
                pts[n++] = cy + sinf(a) * r;
            }
        }
        if (hasfill) spoly(pts, n / 2, fc);
        if (hasline) soutline(pts, n / 2, lw, lc, 1);
        break;
    }
    case OB_TABLE: {
        u32 head = rgba(theme_color(COLOR_ACCENT, 1));
        srect(x, y, w, h, RGB(255, 255, 255));
        for (int r = 0; r < o->rows; r++)
            for (int c = 0; c < o->cols; c++) {
                int rs, cs, i = r * o->cols + c;
                table_span(o, r, c, &rs, &cs);
                if (!rs) continue;
                float cx = x + table_left(o, c) * w, cy = y + table_top(o, r) * h;
                float cw = x + table_left(o, c + cs) * w - cx, rh = y + table_top(o, r + rs) * h - cy;
                const SPara *own = i < o->np && o->p[i].filled && o->p[i].cfill != COLOR_NONE ? &o->p[i] : NULL;
                u32 ink = r == 0 ? RGB(255, 255, 255) : RGB(30, 30, 30);
                if (own) {
                    u32 back = theme_color(own->cfill, 1);
                    ink = table_ink(back);
                    srect(cx, cy, cw, rh, rgba(back));
                } else if (!r)
                    srect(cx, cy, cw, rh, head);
                else if (!(r & 1))
                    srect(cx, cy, cw, rh, RGB(235, 238, 245));
                srect(cx, cy, cw + 2, 2, RGB(140, 140, 140));
                srect(cx, cy + rh, cw + 2, 2, RGB(140, 140, 140));
                srect(cx, cy, 2, rh, RGB(140, 140, 140));
                srect(cx + cw, cy, 2, rh, RGB(140, 140, 140));
                if (i >= o->np) continue;
                const SPara *p = &o->p[i];
                int px = (int)(p->size2 / 2.0f * k + 0.5f);
                if (px < 2) continue;
                gfx_clip((int)cx + 2, (int)cy + 1, (int)cw - 3, (int)rh - 1);
                float ly = cy + px + 4 * k;
                if (p->cellv) { /* in the middle of the cell, or at its foot */
                    int lines = 1;
                    for (const char *t = p->s; *t; t++)
                        lines += *t == '\n';
                    float room = rh - lines * px * 1.15f - 8 * k;
                    if (room > 0) ly += p->cellv == 2 ? room : room / 2;
                }
                for (const char *t = p->s; t; ly += px * 1.15f) {
                    const char *e = strchr(t, '\n');
                    char line[200];
                    snprintf(line, sizeof line, "%.*s", e ? (int)(e - t) : (int)strlen(t), t);
                    gfx_text(0, px, line, cx + 6 * k, ly, ink);
                    t = e ? e + 1 : NULL;
                }
                gfx_unclip();
            }
        return; /* its paragraphs are cells, not a text box */
    }
    case OB_OVAL: {
        float pts[2 * 40];
        for (int i = 0; i < 40; i++) {
            float a = i * 2 * M_PI / 40;
            pts[i * 2] = x + w / 2 + cosf(a) * w / 2;
            pts[i * 2 + 1] = y + h / 2 + sinf(a) * h / 2;
        }
        if (hasfill) spoly(pts, 40, fc);
        if (hasline) soutline(pts, 40, lw, lc, 1);
        break;
    }
    case OB_TRI: {
        float pts[6] = {x + w / 2, y, x + w, y + h, x, y + h};
        if (hasfill) spoly(pts, 3, fc);
        if (hasline) soutline(pts, 3, lw, lc, 1);
        break;
    }
    case OB_DIAMOND:
    case OB_PENTA:
    case OB_HEXA: {
        float pts[12];
        int n = o->type == OB_DIAMOND ? 4 : o->type == OB_PENTA ? 5 : 6;
        float turn = o->type == OB_HEXA ? 0 : -M_PI / 2;
        for (int i = 0; i < n; i++) {
            float a = turn + i * 2 * M_PI / n;
            pts[i * 2] = x + w / 2 + cosf(a) * w / 2;
            pts[i * 2 + 1] = y + h / 2 + sinf(a) * h / 2;
        }
        if (hasfill) spoly(pts, n, fc);
        if (hasline) soutline(pts, n, lw, lc, 1);
        break;
    }
    case OB_BLOCKARROW: {
        float d = fminf(w, h) * 0.5f;
        float pts[14] = {x,         y + h / 4, x + w - d, y + h / 4, x + w - d,     y, x + w,
                         y + h / 2, x + w - d, y + h,     x + w - d, y + h * 3 / 4, x, y + h * 3 / 4};
        if (hasfill) {
            srect(x, y + h / 4, w - d, h / 2, fc);
            spoly((float[]){x + w - d, y, x + w, y + h / 2, x + w - d, y + h}, 3, fc);
        }
        if (hasline) soutline(pts, 7, lw, lc, 1);
        break;
    }
    case OB_CHEVRON: {
        float d = fminf(w, h) * 0.5f;
        float pts[12] = {x, y, x + w - d, y, x + w, y + h / 2, x + w - d, y + h, x, y + h, x + d, y + h / 2};
        if (hasfill) { /* concave, so as its two halves */
            spoly((float[]){x, y, x + w - d, y, x + w, y + h / 2, x + d, y + h / 2}, 4, fc);
            spoly((float[]){x + d, y + h / 2, x + w, y + h / 2, x + w - d, y + h, x, y + h}, 4, fc);
        }
        if (hasline) soutline(pts, 6, lw, lc, 1);
        break;
    }
    case OB_PARA: {
        float d = fminf(w, h) * 0.25f;
        float pts[8] = {x + d, y, x + w, y, x + w - d, y + h, x, y + h};
        if (hasfill) spoly(pts, 4, fc);
        if (hasline) soutline(pts, 4, lw, lc, 1);
        break;
    }
    case OB_PLUS: { /* a cross, as thick as PowerPoint's default */
        float d = fminf(w, h) * 0.25f;
        float pts[24] = {x + d, y,         x + w - d, y,         x + w - d, y + d, x + w, y + d,
                         x + w, y + h - d, x + w - d, y + h - d, x + w - d, y + h, x + d, y + h,
                         x + d, y + h - d, x,         y + h - d, x,         y + d, x + d, y + d};
        if (hasfill) { /* concave, so the upright and then the two arms */
            srect(x + d, y, w - 2 * d, h, fc);
            srect(x, y + d, d, h - 2 * d, fc);
            srect(x + w - d, y + d, d, h - 2 * d, fc);
        }
        if (hasline) soutline(pts, 12, lw, lc, 1);
        break;
    }
    case OB_HEART: {
        float pts[64];
        for (int i = 0; i < 32; i++) {
            float t = i * 2 * M_PI / 32, s = sinf(t);
            float hx = 16 * s * s * s, hy = 13 * cosf(t) - 5 * cosf(2 * t) - 2 * cosf(3 * t) - cosf(4 * t);
            pts[i * 2] = x + w / 2 + hx * w / 32;
            pts[i * 2 + 1] = y + (12 - hy) * h / 29; /* the curve runs from -17 to about 12 */
        }
        if (hasfill) /* as slices from the middle: it is dented at the top */
            for (int i = 0; i < 32; i++) {
                int j = (i + 1) % 32;
                spoly((float[]){x + w / 2, y + h * 0.4f, pts[i * 2], pts[i * 2 + 1], pts[j * 2], pts[j * 2 + 1]}, 3,
                      fc);
            }
        if (hasline) soutline(pts, 32, lw, lc, 1);
        break;
    }
    case OB_CALLOUT: { /* a box with its tail hanging below, where other programs put it */
        float x1 = x + w / 6, x2 = x + w * 5 / 12, tx = x + w * 0.29f, ty = y + h * 1.125f;
        float pts[14] = {x, y, x + w, y, x + w, y + h, x2, y + h, tx, ty, x1, y + h, x, y + h};
        if (hasfill) {
            srect(x, y, w, h, fc);
            spoly((float[]){x1, y + h, x2, y + h, tx, ty}, 3, fc);
        }
        if (hasline) soutline(pts, 7, lw, lc, 1);
        break;
    }
    case OB_STAR: { /* concave: filled as its five points and the pentagon between them */
        float pts[20], in[10];
        for (int i = 0; i < 10; i++) {
            float a = -M_PI / 2 + i * M_PI / 5, r = i & 1 ? 0.2f : 0.5f;
            pts[i * 2] = x + w / 2 + cosf(a) * w * r;
            pts[i * 2 + 1] = y + h / 2 + sinf(a) * h * r * 1.05f;
        }
        if (hasfill) {
            for (int i = 0; i < 5; i++) {
                int t = i * 2, l = (t + 9) % 10, r = (t + 1) % 10;
                float tri[6] = {pts[l * 2], pts[l * 2 + 1], pts[t * 2], pts[t * 2 + 1], pts[r * 2], pts[r * 2 + 1]};
                spoly(tri, 3, fc);
                in[i * 2] = pts[r * 2];
                in[i * 2 + 1] = pts[r * 2 + 1];
            }
            spoly(in, 5, fc);
        }
        if (hasline) soutline(pts, 10, lw, lc, 1);
        break;
    }
    case OB_LINE:
    case OB_ARROW: {
        float pts[4] = {x, y, x + w, y + h};
        soutline(pts, 2, lw, hasline ? lc : rgba(theme_color(COLOR_ACCENT, 0)), 0);
        if (o->type == OB_ARROW) {
            float dx = w, dy = h, len = sqrtf(dx * dx + dy * dy);
            if (len < 1) break;
            dx /= len;
            dy /= len;
            float s = lw * 3 + 4;
            float hd[6] = {x + w,
                           y + h,
                           x + w - dx * s - dy * s * 0.5f,
                           y + h - dy * s + dx * s * 0.5f,
                           x + w - dx * s + dy * s * 0.5f,
                           y + h - dy * s - dx * s * 0.5f};
            spoly(hd, 3, hasline ? lc : rgba(theme_color(COLOR_ACCENT, 0)));
        }
        return;
    }
    case OB_PIC:
        if (image_draw_cropped(o->img, o->imgn, x, y, w, h, o->turn, o->crop)) return;
        srect(x, y, w, h, RGB(217, 217, 217));
        soutline((float[]){x, y, x + w, y, x + w, y + h, x, y + h}, 4, 1, RGB(150, 150, 150), 1);
        if (!(flags & R_THUMB)) {
            const char *t = o->label[0] ? o->label : "Picture";
            gfx_text(0, 11, t, x + (w - gfx_text_w(0, 11, t)) / 2, y + h / 2 + 4, RGB(100, 100, 100));
        }
        return;
    }
    shading.way = 0;
    mirror = 0, turn_c = 1, turn_s = 0; /* words stay upright */
    if (!o->np) return;
    TLayout L;
    obj_layout(o, &L);
    /* the words of a turned shape turn with it, except while they are being typed in */
    int spin = o->rot && !edit && o->type != OB_TABLE && o->type != OB_PIC;
    if (spin)
        gfx_spin(x + w / 2, y + h / 2, o->rot / 60000.0f);
    else
        gfx_clip((int)x, (int)y, (int)w + 1, (int)h + 1);
    int thumb = flags & R_THUMB;
    for (int i = 0; i < L.n; i++) {
        TLine *l = &L.ln[i];
        const SPara *p = &o->p[l->para];
        int face = pface(p);
        float pt = p->size2 / 2.0f * L.scale, px = pt * k;
        u32 col = rgba(theme_color(p->color, 0));
        float lx = x + l->x * k, base = y + (l->y + l->asc) * k;
        if (thumb || px < 4.0f) { /* too small to read: draw a bar */
            if (l->w > 0) gfx_rect(lx, base - px * 0.5f, l->w * k, fmaxf(1.f, px * 0.3f), (col & 0xFFFFFF00) | 150);
            continue;
        }
        if (p->bullet && l->start == 0 && l->para >= 0) {
            float bx = x + (INSET + (p->align == AL_L ? 0 : l->x - INSET - BULLET_IND * L.scale)) * k;
            (void)bx;
            float at = x + (l->x - BULLET_IND * L.scale * 0.8f) * k;
            if (p->bullet == 2) { /* numbered: on from the first of the run of numbered lines above */
                int no = 0, first = l->para;
                for (int q = l->para - 1; q >= 0; q--) {
                    if (o->p[q].level > p->level) continue; /* deeper lines do not take a number from this list */
                    if (o->p[q].level < p->level || o->p[q].bullet != 2 || o->p[q].numbering != p->numbering) break;
                    no++, first = q;
                }
                char num[16];
                number_label(no + (o->p[first].from ? o->p[first].from : 1), p->numbering, num, sizeof num);
                float wide = 0;
                for (const char *c = num; *c; c++)
                    wide += font_adv(face, (u8)*c, pt) * k;
                at = x + l->x * k - wide - px * 0.3f; /* ends just short of the text */
                for (const char *c = num; *c; c++) {
                    gfx_glyph(face, (int)(px + 0.5f), (u8)*c, (float)(int)(at + 0.5f), base, col);
                    at += font_adv(face, (u8)*c, pt) * k;
                }
            } else {
                u32 mark = p->mark;
                int missing = mark && (!gfx_has(face, mark) || (gfx_pdf() && pdfw_western(mark) == '?'));
                if (missing && mark == 0x25AA) /* a square needs no typeface */
                    gfx_rect(at, base - px * 0.45f, px * 0.28f, px * 0.28f, col);
                else
                    gfx_glyph(face, (int)(px + 0.5f), mark && !missing ? mark : 0x2022, at, base, col);
            }
        }
        int nr;
        const SRun *rr = deck_runs(p, &nr);
        float pen = lx;
        /* the unknown words of this line, one at a time, once Spelling has been used */
        int from = 0, to = 0;
        char word[SPELL_LEN];
        int look = (flags & R_SPELL) && spell_ready() && spell_next(p->s, l->start, &from, &to, word);
        for (int c = l->start, nx; c < l->end; c = nx) {
            u32 ch = cp_at(p->s, c, &nx);
            if (ch == '\n') continue;
            const SRun *run = run_at(rr, nr, c);
            int fa = run ? FACE(p->font & 1, run->flags & F_B, run->flags & F_I) : face;
            u32 ink = run ? rgba(theme_color(run->color, 0)) : col;
            u8 look_as = run ? run->flags : p->flags;
            float adv = (font_adv(fa, ch, pt) + (ch == ' ' && c < l->jend ? l->sp : 0)) * k;
            if (run ? run->mark != COLOR_NONE : p->lit)
                gfx_rect(pen, base - px * 0.85f, adv + 0.5f, px * 1.1f, rgba(theme_color(run ? run->mark : p->hl, 1)));
            if (ch != ' ')
                gfx_glyph(fa, (int)(px + 0.5f), ch, (float)(int)(pen + 0.5f), (float)(int)(base + 0.5f), ink);
            if (look_as & F_U)
                gfx_rect(pen, (float)(int)(base + 2.5f), adv, 1, ink); /* on a whole pixel, or it can vanish */
            if (look_as & F_S) gfx_rect(pen, base - px * 0.28f, adv, 1, ink);
            while (look && c >= to)
                look = spell_next(p->s, to, &from, &to, word);
            /* not under the word still being typed */
            if (look && c >= from && !(o == deck_typing && cp == l->para && ci == to))
                for (float dx = 0; dx < adv; dx += 2)
                    gfx_rect(pen + dx, base + 2 + (((int)(pen + dx) >> 1) & 1) * 2, 2, 1.5f, RGB(220, 40, 40));
            pen += adv;
        }
    }
    if (edit && !thumb) {
        float cx, cy, ch;
        if (obj_caret_pos(o, cp, ci, &cx, &cy, &ch) && (gfx_w() > 0))
            gfx_rect(x + cx * k, y + cy * k, 1.5f, ch * k, RGB(0, 0, 0));
    }
    if (spin) gfx_spin(0, 0, 0);
    gfx_unclip();
}

void deck_today(char *out, int n)
{
    time_t now = time(NULL);
    const struct tm *t = localtime(&now);
    snprintf(out, n, "%d/%d/%d", t->tm_mon + 1, t->tm_mday, t->tm_year + 1900);
}

u32 fade_colour(u32 bg) /* a third of the way to the theme's first accent */
{
    u32 to = THEMES[DK.theme].accent[0], mix = 0;
    for (int sh = 0; sh < 24; sh += 8)
        mix |= ((((bg >> sh) & 255) * 3 + ((to >> sh) & 255) * 2) / 5) << sh;
    return mix;
}

void slide_render(const Slide *s, float ox, float oy, float k, int flags, const Obj *editing, int cp, int ci)
{
    u32 bg = s->bg != COLOR_NONE ? s->bg : THEMES[DK.theme].bg;
    gfx_rect(ox, oy, DK.w * k, DK.h * k, rgba(bg));
    if (s->fade) { /* thin strips, each a little further toward the foot's colour */
        u32 to = fade_colour(bg);
        float h = DK.h * k / 32;
        for (int i = 1; i < 32; i++) {
            u32 mix = 0;
            for (int sh = 0; sh < 24; sh += 8)
                mix |= ((((bg >> sh) & 255) * (31 - i) + ((to >> sh) & 255) * i) / 31) << sh;
            gfx_rect(ox, oy + i * h, DK.w * k, h + 0.5f, rgba(mix));
        }
    }
    for (int i = 0, shown = 0; i < s->n; i++) {
        float dx = 0;
        if (s->o[i].anim && deck_reveal >= 0) {
            if (shown++ >= deck_reveal) continue;
            /* the newest one, if it flies, is still on its way in from the left */
            if (s->o[i].anim == 2 && shown == deck_reveal && deck_fly < 1)
                dx = -(1 - deck_fly) * (1 - deck_fly) * (s->o[i].x + s->o[i].w) * k;
        }
        obj_render(&s->o[i], ox + dx, oy, k, flags, &s->o[i] == editing, cp, ci);
    }
    int px = (int)(DK.h * k / 30);
    if (DK.footer[0] && px >= 7) { /* made smaller when it would run into the date and the slide number */
        int fp = px;
        float wide = gfx_text_w(0, fp, DK.footer), most = DK.w * k * 0.64f;
        if (wide > most) fp = (int)(fp * most / wide);
        if (fp > 0) gfx_text(0, fp, DK.footer, ox + px, oy + DK.h * k - px * 0.8f, rgba(THEMES[DK.theme].text));
    }
    if (DK.date && px >= 7) {
        char d[24];
        deck_today(d, sizeof d);
        gfx_text(0, px, d, ox + DK.w * k * 0.68f, oy + DK.h * k - px * 0.8f, rgba(THEMES[DK.theme].text));
    }
    if (DK.numbers && px >= 7)
        for (int i = 0; i < DK.n; i++)
            if (DK.s[i] == s) {
                char t[12];
                snprintf(t, sizeof t, "%d", i + 1);
                gfx_text(0, px, t, ox + DK.w * k - gfx_text_w(0, px, t) - px, oy + DK.h * k - px * 0.8f,
                         rgba(THEMES[DK.theme].text));
                break;
            }
}
