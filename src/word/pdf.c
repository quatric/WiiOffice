/* File > Export PDF. The page layout is already in points, so each word is placed where it is on screen. The
   text uses the standard Helvetica and Times faces, which every reader has and which measure the same as the ones
   on screen; letters outside their Western set come out as "?". */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "docx.h"
#include "doc.h"
#include "gfx.h"
#include "image.h"
#include "pdf.h"
#include "pdfw.h"

#define PUT PDFW_PUT

typedef struct {
    PdfOut *o;
    u32 col;
} PdfInk;
static void pdf_box(void *ud, float x, float y, float w, float h)
{
    PdfInk *k = ud;
    pdfw_box(k->o, x, y, w, h, k->col);
}

static int face_no(Fmt f)
{
    return (f.font & 1) * 4 + (f.flags & F_B ? 1 : 0) + (f.flags & F_I ? 2 : 0);
}

/* a run of words with its effects: bits for outline, shadow, emboss and imprint, as on screen */
static void words_out(PdfOut *o, const u8 *run, int n, int face, float pt, float x, float y, u32 ink, float wide,
                      int effects)
{
    const float d = 0.6f;
    o->widen = wide;
    if (effects & (4 | 8)) {
        float up = effects & 4 ? -d : d;
        pdfw_words(o, run, n, face, pt, x + up, y + up, 0xC8C8C8);
        pdfw_words(o, run, n, face, pt, x - up, y - up, 0x606060);
        ink = 0xFFFFFF;
    } else {
        if (effects & 2) pdfw_words(o, run, n, face, pt, x + d, y + d, 0xA0A0A0);
        if (effects & 1) {
            for (int k = 0; k < 4; k++)
                pdfw_words(o, run, n, face, pt,
                           x + (k == 0   ? -d
                                : k == 1 ? d
                                         : 0),
                           y + (k == 2   ? -d
                                : k == 3 ? d
                                         : 0),
                           ink);
            ink = 0xFFFFFF;
        }
    }
    pdfw_words(o, run, n, face, pt, x, y, ink);
    o->widen = 0;
}

static void line_out(PdfOut *o, int pi, const Para *p, int li, int page)
{
    const Ln *l = &p->ln[li];
    float top = l->absy - page * (PG.h + PAGE_GAP), base = top + l->asc;
    if (p->pic) return;
    if (p->shade) {
        float in = p->indent * 36;
        pdfw_box(o, PG.ml + l->cx0 + in, top, col_width() - in - p->rind / 20.0f, l->h, p->shade & 0xFFFFFF);
    }
    u8 run[256];
    int n = 0, face = 0;
    float pt = 0, rx = 0, ry = 0, runw = 1;
    int runfx = 0;
    u32 ink = 0;
    for (int i = l->start; i < l->end; i++) {
        u32 cp = p->t[i];
        Fmt f = fmt_shown(fmt_of(p->f[i]));
        int tracked = i > l->start && (fmt_of(p->f[i - 1]).track || fmt_of(p->f[i - 1]).scale);
        float size = char_pt(cp, f), full = f.size2 / 2.0f;
        float by = base + (f.flags & F_SUP ? -full * 0.36f : f.flags & F_SUB ? full * 0.14f : 0);
        if (!i && drop_size(p)) size = drop_size(p), by = base + drop_fall(p);
        float x = line_x_at(p, l, i);
        float adv = cp == '\n' ? 0 : line_x_at(p, l, i + 1) - x;
        u32 col = f.link ? 0x0563C1 : f.color & 0xFFFFFF;
        int gap = cp == ' ' || cp == '\t' || cp == '\n' || cp == 0xA0;
        if (n && (gap || f.effects != runfx || f.scale || f.track || tracked || n >= (int)sizeof run ||
                  face_no(f) != face || size != pt || by != ry || col != ink)) {
            words_out(o, run, n, face, pt, rx, ry, ink, runw, runfx);
            n = 0;
        }
        if (f.flags & F_HIDDEN) { /* its room stays, its words do not go out */
            if (n) words_out(o, run, n, face, pt, rx, ry, ink, runw, runfx);
            n = 0;
            continue;
        }
        if ((f.flags & F_HL) && cp != '\n') pdfw_box(o, x, top, adv, l->h, hl_colors[f.hl < HL_COUNT ? f.hl : 0]);
        if (((f.flags & F_U) || f.link) && cp != '\n') {
            PdfInk ink = {o, col};
            uline_draw(f.link ? 0 : f.uline, cp == ' ' || cp == '\t', x, adv, base + 1.5f, 1, 0.7f, pdf_box, &ink);
        }
        if ((f.flags & F_DBLU) && cp != '\n') {
            pdfw_box(o, x, base + 1.5f, adv, 0.6f, col);
            pdfw_box(o, x, base + 3.5f, adv, 0.6f, col);
        }
        if (f.flags & F_S) pdfw_box(o, x, base - size * 0.3f, adv, 0.7f, col);
        if (f.flags & F_DSTRIKE) {
            pdfw_box(o, x, base - size * 0.3f - 1, adv, 0.6f, col);
            pdfw_box(o, x, base - size * 0.3f + 1, adv, 0.6f, col);
        }
        if (cp == '\t') {
            int lead = tab_leader(p, i, x - line_x_at(p, l, l->start));
            if (lead == 3)
                pdfw_box(o, x, base + 1, adv, 0.6f, col);
            else if (lead)
                for (float dx = 2; dx < adv - 1; dx += 4)
                    pdfw_box(o, x + dx, base - (lead == 2 ? 3 : 1), lead == 2 ? 2 : 0.8f, 0.8f, col);
        }
        if (gap) continue;
        if (!i && drop_size(p)) { /* the PDF's own letter is wider: it is narrowed to the room the layout left */
            static const u16 wide[26] = {667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833,
                                         722, 778, 667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611};
            u8 ch = pdfw_western(shown_char(cp, f));
            float natural = (ch >= 'A' && ch <= 'Z' ? wide[ch - 'A'] : 778) / 1000.0f * size;
            float squeeze = adv > 4 ? (adv - 3) / natural * 100 : 100;
            char op[24];
            words_out(o, run, n, face, pt, rx, ry, ink, runw, runfx);
            n = 0;
            pdfw_add(o, op, snprintf(op, sizeof op, "%.1f Tz\n", squeeze < 100 ? squeeze : 100));
            pdfw_words(o, &ch, 1, face_no(f), size, x, by, col);
            pdfw_add(o, "100 Tz\n", 7);
            continue;
        }
        if (!n) face = face_no(f), pt = size, rx = x, ry = by, ink = col;
        if (cp == 0xAD) continue; /* shown nowhere, as on screen */
        if (!n) runw = fmt_widen(f), runfx = f.effects;
        run[n++] = pdfw_western(shown_char(cp, f));
    }
    words_out(o, run, n, face, pt, rx, ry, ink, runw, runfx);
    for (int i = l->start, j; i < l->end; i = j) { /* one area for each stretch of a link */
        int id = fmt_of(p->f[i]).link;
        for (j = i + 1; j < l->end && fmt_of(p->f[j]).link == id; j++) {
        }
        if (id && link_url(id)[0] != '#') { /* a bookmark is no address to open */
            float x = line_x_at(p, l, i);
            pdfw_link(o, x, top, line_x_at(p, l, j) - x, l->h, link_url(id));
        }
    }
    if (li == 0 && p->list) {
        Fmt f = p->len ? fmt_of(p->f[0]) : curfmt;
        float size = f.size2 / 2.0f, x = PG.ml + l->cx0 + 18 + p->indent * 36;
        char mark[20];
        if (p->list == 1) {
            u8 dot = 0x95;
            pdfw_words(o, &dot, 1, 0, size, x, base, 0);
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
            pdfw_words(o, (const u8 *)mark, (int)strlen(mark), face_no(f), size, x - 2, base, 0);
        }
    }
}

static int page_of(float absy)
{
    return (int)(absy / (PG.h + PAGE_GAP));
}

/* a header or footer, centred, made smaller when it would not fit between the edges */
static void running_text(PdfOut *o, const char *text, float base)
{
    float pt = 11, wide = 0, most = PG.w - 72;
    for (const char *p = text; *p;)
        wide += gfx_adv_em(FACE(0, 0, 0), gfx_utf8_next(&p)) * pt;
    if (wide > most) pt *= most / wide;
    pdfw_label(o, text, pt, PG.w / 2, base, 1, 0, 0x595959);
}

/* whether a paragraph is the first that its comment is on */
static int new_comment(int pi)
{
    return D.p[pi].note && (!pi || D.p[pi - 1].note != D.p[pi].note);
}

/* one entry of the list at the back, wrapped to the page and carried on to the next when this one is full */
static void list_entry(PdfOut *o, int want, const char *text, float *py, int *ppage)
{
    const float pt = 11, step = 15, wide = PG.w - PG.ml - PG.mr;
    float y = *py;
    int page = *ppage;
    for (const char *s = text; *s;) {
        const char *q = s, *space = NULL;
        float used = 0;
        while (*q && *q != '\n' && q - s < 240) {
            const char *next = q;
            u32 c = gfx_utf8_next(&next);
            used += gfx_adv_em(FACE(0, 0, 0), c) * pt;
            if (used > wide && q > s) {
                if (space) q = space; /* leave the word for the next line */
                break;
            }
            q = next;
            if (c == ' ') space = q;
        }
        char line[256];
        memcpy(line, s, q - s);
        line[q - s] = 0;
        s = *q == '\n' ? q + 1 : q;
        if (y + step > PG.h - PG.mb) page++, y = PG.mt;
        y += step;
        if (o && page == want) pdfw_label(o, line, pt, PG.ml, y, 0, 0, 0);
    }
    *py = y + step / 2;
    *ppage = page;
}

/* The comments and then the footnotes, listed on pages after the last one. Draws those on page `want` when there is
 * somewhere to draw them, and gives how many pages the list takes: none with neither. */
static int comment_pages(PdfOut *o, int want)
{
    float y = PG.mt + 30;
    int page = 0, n = 0, feet = 0;
    static char text[NOTELEN * 4];
    for (int pi = 0; pi < D.n; pi++) {
        if (!new_comment(pi)) continue;
        int id = D.p[pi].note - 1;
        snprintf(text, sizeof text, "[%d] %s%s%s", ++n, doc_authors[id], doc_authors[id][0] ? ": " : "", doc_notes[id]);
        list_entry(o, want, text, &y, &page);
    }
    int count[2] = {0, 0};
    for (int pi = 0; pi < D.n; pi++)
        for (int k = 0; k < D.p[pi].len; k++) {
            int id = fmt_of(D.p[pi].f[k]).foot;
            if (!id || !doc_feet[id - 1] || (k && fmt_of(D.p[pi].f[k - 1]).foot == id)) continue;
            int end = doc_feet_end[id - 1];
            char label[16];
            foot_label(++count[end], end, label, sizeof label);
            snprintf(text, sizeof text, "%s. %s", label, doc_feet[id - 1]);
            list_entry(o, want, text, &y, &page);
            feet++;
        }
    if ((n || feet) && o && !want)
        pdfw_label(o, n && feet ? "Comments and notes" : n ? "Comments" : "Notes", 16, PG.ml, PG.mt + 16, 0, 1, 0);
    return n || feet ? page + 1 : 0;
}

static void row_borders(PdfOut *o, const Para *p, int k)
{
    float top = p->ln[0].absy - p->ln[0].yoff - k * (PG.h + PAGE_GAP);
    float left = PG.ml + p->ln[0].cx0, wide = col_width();
#define X(c) (left + cell_x(p, c, wide))
    const Para *next = p + 1 < D.p + D.n && p[1].tbl == p->tbl ? p + 1 : NULL;
    for (int i = 0; i < p->tbl; i++) {
        u32 rgb = cell_joined(p, i, 0) ? 0 : cell_fill(p, i);
        if (rgb) pdfw_box(o, X(i), top, X(i + cell_across(p, i)) - X(i), p->rowh, rgb & 0xFFFFFF);
    }
    for (int i = 0; i < p->tbl; i++) {
        if (!cell_joined(p, i, 1)) pdfw_box(o, X(i), top, X(i + 1) - X(i), 0.8f, 0x6E6E6E);
        if (!next || !cell_joined(next, i, 1)) pdfw_box(o, X(i), top + p->rowh, X(i + 1) - X(i), 0.8f, 0x6E6E6E);
    }
    for (int i = 0; i <= p->tbl; i++)
        if (!cell_joined(p, i, 0)) pdfw_box(o, X(i), top, 0.8f, p->rowh, 0x6E6E6E);
#undef X
}

static void page_out(PdfOut *o, int k)
{
    if (PG.bg) pdfw_box(o, 0, 0, PG.w, PG.h, PG.bg & 0xFFFFFF);
    if (PG.mark > 0 && PG.mark < NWATERMARKS) { /* faint, across the middle, sized to fit as on screen */
        const char *word = WATERMARKS[PG.mark];
        float pt = 110, wide = 0, most = PG.w * 0.8f;
        for (const char *p = word; *p; p++)
            wide += gfx_adv_em(FACE(0, 0, 0), (u8)*p) * pt;
        if (wide > most) pt *= most / wide;
        PDFW_PUT(o, "q /A1 gs\n");
        pdfw_label(o, word, pt, PG.w / 2, PG.h / 2, 1, 0, 0x808080);
        PDFW_PUT(o, "Q\n");
    }
    if (PG.border) {
        pdfw_colour(o, 0, "RG");
        PUT(o, "1 w 24 24 %.2f %.2f re S\n", PG.w - 48, PG.h - 48);
    }
    int bare = PG.titlepg && !k;
    const char *head = docx_running(k, 0), *foot = docx_running(k, 1);
    if (head[0] && !bare) running_text(o, head, 34);
    if (foot[0] && !bare) running_text(o, foot, PG.h - (PG.pagenum ? 46 : 30));
    if (PG.pagenum && !bare) {
        char num[48], at[16];
        page_label(k, at, sizeof at);
        if (PG.pagenum == 2)
            snprintf(num, sizeof num, "Page %s of %d", at, doc_pages);
        else
            snprintf(num, sizeof num, "%s", at);
        pdfw_label(o, num, 11, PG.w / 2, PG.h - 30, 1 ? 1 : 2, 0, 0x595959);
    }
    int lineno = 0, nth = 0;
    for (int pi = 0; pi < D.n; pi++) {
        const Para *p = &D.p[pi];
        nth += new_comment(pi);
        if (!p->nln) continue;
        if (new_comment(pi) && page_of(p->ln[0].absy) == k) { /* its number in the margin */
            char mark[12];
            snprintf(mark, sizeof mark, "[%d]", nth);
            pdfw_label(o, mark, 9, PG.w - PG.mr + 6, p->ln[0].absy - k * (PG.h + PAGE_GAP) + p->ln[0].asc, 0, 0,
                       0xC55A11);
        }
        if (p->repeat && page_of(p->ln[0].absy) == k) { /* the table's heading again */
            int hi = p->repeat - 1;
            Para *h = &D.p[hi];
            float down = p->ln[0].absy - p->ln[0].yoff - h->rowh - (h->ln[0].absy - h->ln[0].yoff);
            float over = p->ln[0].cx0 - h->ln[0].cx0;
            for (int li = 0; li < h->nln; li++)
                h->ln[li].absy += down, h->ln[li].cx0 += over;
            row_borders(o, h, k);
            for (int li = 0; li < h->nln; li++)
                line_out(o, hi, h, li, k);
            for (int li = 0; li < h->nln; li++)
                h->ln[li].absy -= down, h->ln[li].cx0 -= over;
        }
        if (p->tbl && page_of(p->ln[0].absy) == k) row_borders(o, p, k);
        for (int li = 0; li < p->nln; li++) {
            if (!p->tbl) lineno++;
            if (page_of(p->ln[li].absy) != k) continue;
            line_out(o, pi, p, li, k);
            if (p->pic) {
                const Ln *l = &p->ln[li];
                float x = line_x_at(p, l, 0), y = PG.h - (l->absy - k * (PG.h + PAGE_GAP)) - l->h;
                float w = l->w, h = l->h;
                const int *cr = p->crop;
                float c[4];
                for (int i = 0; i < 4; i++)
                    c[i] = cr[i] > 0 ? cr[i] / 100000.0f : 0;
                int cut = c[0] + c[1] + c[2] + c[3] > 0 && c[0] + c[2] < 0.99f && c[1] + c[3] < 0.99f;
                if (cut) { /* draw it all, large enough that the part kept fills the box, and clip to that */
                    PUT(o, "q %.2f %.2f %.2f %.2f re W n\n", x, y, w, h);
                    float fw = w / (1 - c[0] - c[2]), fh = h / (1 - c[1] - c[3]);
                    x -= c[0] * fw, y -= c[3] * fh, w = fw, h = fh;
                }
                float m[6] = {w, 0, 0, h, x, y};
                switch (image_turn(doc_pics[p->pic - 1].data, doc_pics[p->pic - 1].n)) {
                case 2:
                    m[0] = -w, m[4] = x + w;
                    break;
                case 3:
                    m[0] = -w, m[3] = -h, m[4] = x + w, m[5] = y + h;
                    break;
                case 4:
                    m[3] = -h, m[5] = y + h;
                    break;
                case 6:
                    m[0] = 0, m[1] = -h, m[2] = w, m[3] = 0, m[5] = y + h;
                    break;
                case 8:
                    m[0] = 0, m[1] = h, m[2] = -w, m[3] = 0, m[4] = x + w;
                    break;
                }
                PUT(o, "q %.2f %.2f %.2f %.2f %.2f %.2f cm /I%d Do Q\n", m[0], m[1], m[2], m[3], m[4], m[5],
                    p->pic - 1);
                if (cut) PUT(o, "Q\n");
            }
            if (PG.linenums && !p->tbl) {
                char num[12];
                const Ln *l = &p->ln[li];
                snprintf(num, sizeof num, "%d", lineno);
                pdfw_label(o, num, 9, PG.ml + l->cx0 - 6, l->absy - k * (PG.h + PAGE_GAP) + l->h * 0.75f, 0 ? 1 : 2, 0,
                           0x808080);
            }
        }
        if (p->hr && page_of(p->ln[p->nln - 1].absy) == k) {
            const Ln *first = &p->ln[0], *last = &p->ln[p->nln - 1];
            float y1 = last->absy + last->h - k * (PG.h + PAGE_GAP) + 2;
            if (p->hr == 2 && page_of(first->absy) == k) {
                float y0 = first->absy - k * (PG.h + PAGE_GAP) - 2;
                pdfw_colour(o, 0x5A5A5A, "RG");
                PUT(o, "1 w %.2f %.2f %.2f %.2f re S\n", PG.ml + first->cx0 - 4, PG.h - y1, col_width() + 8, y1 - y0);
            } else
                pdfw_box(o, PG.ml + last->cx0, y1, col_width(), 1, 0x5A5A5A);
        }
    }
}

static void draw_page(PdfOut *o, int k, void *ud)
{
    (void)ud;
    if (k < doc_pages)
        page_out(o, k);
    else
        comment_pages(o, k - doc_pages);
}

int pdf_save(const char *path)
{
    static PdfPic pics[MAXPICS];
    doc_layout();
    for (int i = 0; i < doc_npics; i++)
        pics[i] = (PdfPic){doc_pics[i].data, doc_pics[i].n};
    static PdfMark heads[200]; /* the headings, as bookmarks */
    int n = 0;
    for (int pi = 0; pi < D.n && n < 200; pi++) {
        const Para *p = &D.p[pi];
        if (p->style < ST_H1 || p->style > ST_H3 || !p->len || !p->nln || p->tbl) continue;
        int page = page_of(p->ln[0].absy);
        float y = PG.h - (p->ln[0].absy - page * (PG.h + PAGE_GAP));
        heads[n++] = (PdfMark){p->t, p->len, p->style - ST_H1, page, y};
    }
    pdfw_outline(heads, n);
    return pdfw_save(path, doc_pages + comment_pages(NULL, 0), PG.w, PG.h, draw_page, NULL, pics, doc_npics);
}
