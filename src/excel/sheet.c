#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <ctype.h>
#include <time.h>
#include "rex.h"
#include "sheet.h"
#include "utf8step.h"

/* text functions count letters, not bytes */
static int chars_in(const char *t, int bytes)
{
    int n = 0;
    for (int i = 0; i < bytes && t[i]; i++)
        n += (t[i] & 0xC0) != 0x80;
    return n;
}

static int byte_at(const char *t, int chars)
{
    int i = 0;
    while (chars-- > 0 && t[i])
        i = char_right(t, i);
    return i;
}

/* capitals and small letters, accented Western ones too */
static void recase(char *t, int upper)
{
    for (unsigned char *p = (unsigned char *)t; *p; p++) {
        if (*p < 128)
            *p = upper ? toupper(*p) : tolower(*p);
        else if (*p == 0xC3 && p[1]) {
            unsigned char c = *++p;
            if (upper && c >= 0xA0 && c <= 0xBE && c != 0xB7) *p = c - 0x20;
            if (!upper && c >= 0x80 && c <= 0x9E && c != 0x97) *p = c + 0x20;
        }
    }
}

Book B;
u32 sheet_gen = 1;
int book_modified, book_dropped;

/* ---------------------------------------------------------- styles */
#define MAXSTY 1024
static CStyle stab[MAXSTY];
static int nsty;
u16 style_intern(CStyle s)
{
    if (!nsty) {
        memset(&stab[0], 0, sizeof stab[0]);
        nsty = 1;
    }
    for (int i = 0; i < nsty; i++)
        if (!memcmp(&stab[i], &s, sizeof s)) return i;
    if (nsty >= MAXSTY) return 0;
    stab[nsty] = s;
    return nsty++;
}
/* number formats of the workbook's own. Kept for the whole run: copied cells may outlive their workbook. */
static struct {
    char code[64];
    u8 nearest;
} codes[MAXCODES];
static int ncodes;
int code_add(const char *code, int nearest)
{
    if (strlen(code) >= sizeof codes[0].code) return 0;
    for (int i = 0; i < ncodes; i++)
        if (!strcmp(codes[i].code, code)) return i + 1;
    if (ncodes >= MAXCODES) return 0;
    strcpy(codes[ncodes].code, code);
    codes[ncodes].nearest = (u8)nearest;
    return ++ncodes;
}
const char *code_text(int code)
{
    return code > 0 && code <= ncodes ? codes[code - 1].code : NULL;
}
int code_count(void)
{
    return ncodes;
}

CStyle style_get(u16 id)
{
    return id < nsty ? stab[id] : stab[0];
}
int style_count(void)
{
    return nsty ? nsty : 1;
}

/* ------------------------------------------------------------ refs */
void col_name(int c, char *o)
{
    if (c < 26) {
        o[0] = 'A' + c;
        o[1] = 0;
    } else {
        o[0] = 'A' + c / 26 - 1;
        o[1] = 'A' + c % 26;
        o[2] = 0;
    }
}
void ref_str(int r, int c, char *o)
{
    col_name(c, o);
    sprintf(o + strlen(o), "%d", r + 1);
}

int ref_parse(const char *s, int *r, int *c)
{
    int col = 0, n = 0;
    if (*s == '$') s++;
    while (isalpha((unsigned char)*s) && n < 3) {
        col = col * 26 + (toupper(*s) - 'A' + 1);
        s++;
        n++;
    }
    if (!n) return -1;
    if (*s == '$') s++;
    if (!isdigit((unsigned char)*s)) return -1;
    if (strspn(s, "0123456789") > 7) return -1;
    int row = atoi(s);
    while (isdigit((unsigned char)*s))
        s++;
    if (*s) return -1;
    if (row < 1 || col < 1) return -1;
    *r = row - 1;
    *c = col - 1;
    return 0;
}

/* whole columns (A:C) or whole rows (2:5) written at s: 1 for columns, 2 for rows, 0 for neither. from and to are
 * counted from nought as written, money says which ends have a $, end is what follows */
static int whole_ref(const char *s, const char **end, int *from, int *to, int money[2])
{
    int kind = 0;
    for (int k = 0; k < 2; k++) {
        if (k && *s++ != ':') return 0;
        money[k] = *s == '$';
        s += money[k];
        int v = 0, n = 0, rows = isdigit((unsigned char)*s) != 0;
        if (k && kind != rows + 1) return 0;
        kind = rows + 1;
        for (; rows ? isdigit((unsigned char)*s) && n < 7 : isalpha((unsigned char)*s) && n < 3; s++, n++)
            v = rows ? v * 10 + (*s - '0') : v * 26 + (toupper((unsigned char)*s) - 'A' + 1);
        if (!n || v < 1 || isalnum((unsigned char)*s) || *s == '_' || *s == '.' || *s == '$' || *s == '(' || *s == '!')
            return 0;
        *(k ? to : from) = v - 1;
    }
    *end = s;
    return kind;
}

/* ------------------------------------------------------------ book */
Sheet *book_add_sheet(const char *name)
{
    if (B.n >= MAXSHEETS) return NULL;
    Sheet *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    snprintf(s->name, sizeof s->name, "%s", name);
    s->defw = DEF_COLW, s->defh = DEF_ROWH;
    for (int i = 0; i < MAXC; i++)
        s->colw[i] = DEF_COLW, s->hidw[i] = 0;
    for (int i = 0; i < MAXR; i++)
        s->rowh[i] = DEF_ROWH;
    s->maxr = s->maxc = -1;
    B.s[B.n++] = s;
    return s;
}

static void cell_free(Cell *c)
{
    if (!c) return;
    free(c->text);
    free(c->vs);
    free(c);
}

static void sheet_free(Sheet *s)
{
    for (int r = 0; r < MAXR; r++)
        for (int c = 0; c < MAXC; c++)
            cell_free(s->cells[r][c]);
    free(s);
}

/* pictures stay until the workbook is closed, so that undo can bring a deleted one back */
static struct {
    u8 *data;
    long n;
} pic_store[MAXPICTURES];
static int npic_store;

int book_pic_add(u8 *data, long n)
{
    if (npic_store >= MAXPICTURES) {
        free(data);
        return -1;
    }
    pic_store[npic_store].data = data;
    pic_store[npic_store].n = n;
    return npic_store++;
}

const u8 *book_pic(int i, long *n)
{
    if (i < 0 || i >= npic_store) return NULL;
    *n = pic_store[i].n;
    return pic_store[i].data;
}

int book_gen;

void book_reset(void)
{
    book_gen++;
    for (int i = 0; i < npic_store; i++)
        free(pic_store[i].data);
    npic_store = 0;
    for (int i = 0; i < B.n; i++)
        sheet_free(B.s[i]);
    memset(&B, 0, sizeof B);
    book_add_sheet("Sheet1");
    book_modified = book_dropped = 0;
    sheet_gen++;
}

void book_touch(void)
{
    sheet_gen++;
    book_modified = 1;
}

Cell *sheet_cell(Sheet *sh, int r, int c, int create)
{
    if (r < 0 || c < 0 || r >= MAXR || c >= MAXC) return NULL;
    if (!sh->cells[r][c] && create) {
        sh->cells[r][c] = calloc(1, sizeof(Cell));
        if (r > sh->maxr) sh->maxr = r;
        if (c > sh->maxc) sh->maxc = c;
    }
    return sh->cells[r][c];
}

void sheet_extent(Sheet *sh)
{
    sh->maxr = sh->maxc = -1;
    for (int r = 0; r < MAXR; r++)
        for (int c = 0; c < MAXC; c++)
            if (sh->cells[r][c]) {
                if (r > sh->maxr) sh->maxr = r;
                if (c > sh->maxc) sh->maxc = c;
            }
    for (int i = 0; i < sh->nsparks; i++) { /* a drawing in a cell is part of the sheet too */
        if (sh->sparks[i].r > sh->maxr) sh->maxr = sh->sparks[i].r;
        if (sh->sparks[i].c > sh->maxc) sh->maxc = sh->sparks[i].c;
    }
}

void sheet_clear_cell(Sheet *sh, int r, int c)
{
    Cell *x = sheet_cell(sh, r, c, 0);
    if (!x) return;
    if (x->style) {
        free(x->text);
        free(x->vs);
        x->text = x->vs = NULL;
        x->type = 0;
        x->isf = 0;
        x->num = 0;
        x->gen = 0;
        x->arows = x->acols = 0;
        x->member = 0;
    } else {
        cell_free(x);
        sh->cells[r][c] = NULL;
    }
}

void sheet_set_style(Sheet *sh, int r, int c, u16 st)
{
    Cell *x = sheet_cell(sh, r, c, st != 0);
    if (x) x->style = st;
}

/* "14:05" or "14:05:30", as a part of a day */
static int parse_time(const char *s, double *out)
{
    int h, m, sec = 0, used = 0;
    if (sscanf(s, "%2d:%2d%n", &h, &m, &used) != 2) return 0;
    if (s[used] == ':') {
        int more = 0;
        if (sscanf(s + used, ":%2d%n", &sec, &more) != 1) return 0;
        used += more;
    }
    const char *rest = s + used;
    while (*rest == ' ')
        rest++;
    if (!strcasecmp(rest, "am") || !strcasecmp(rest, "pm")) { /* the twelve-hour clock */
        if (h < 1 || h > 12) return 0;
        h = h % 12 + ((*rest | 32) == 'p' ? 12 : 0);
    } else if (s[used])
        return 0;
    if (h < 0 || h > 23 || m < 0 || m > 59 || sec < 0 || sec > 59) return 0;
    *out = (h * 3600 + m * 60 + sec) / 86400.0;
    return 1;
}

/* a month by its name or first three letters */
static int month_named(const char *w)
{
    static const char *const name[12] = {"january", "february", "march",     "april",   "may",      "june",
                                         "july",    "august",   "september", "october", "november", "december"};
    size_t len = strlen(w);
    for (int i = 0; i < 12; i++)
        if ((len == 3 && !strncasecmp(w, name[i], 3)) || !strcasecmp(w, name[i])) return i + 1;
    return 0;
}

/* 28-Mar-2024, 28 March 24 or March 28, 2024 */
static void serial_to_ymd(double serial, int *y, int *m, int *d);

/* 1 May, 1-May or May 1: a day of this year */
static int day_of_this_year(const char *s, int *y, int *m, int *d)
{
    char word[16];
    int used = 0;
    if (sscanf(s, "%2d%*1[- ]%9[A-Za-z]%n", d, word, &used) != 2 || !used || s[used]) {
        used = 0;
        if (sscanf(s, "%9[A-Za-z]%*1[- ]%2d%n", word, d, &used) != 2 || !used || s[used]) return 0;
    }
    if (!isdigit((unsigned char)s[used - 1]) && !isdigit((unsigned char)*s)) return 0;
    if (!(*m = month_named(word))) return 0;
    int mm, dd;
    serial_to_ymd(floor(date_serial_today()), y, &mm, &dd);
    return 1;
}

static int named_date(const char *s, int *y, int *m, int *d)
{
    if (day_of_this_year(s, y, m, d)) return 1;
    char word[16];
    int used = 0, digits;
    if (sscanf(s, "%2d%*1[- ]%9[A-Za-z]%*1[- ]%n%4d", d, word, &digits, y) == 3)
        sscanf(s, "%2d%*1[- ]%9[A-Za-z]%*1[- ]%4d%n", d, word, y, &used);
    else if (sscanf(s, "%9[A-Za-z] %2d, %n%4d", word, d, &digits, y) == 3)
        sscanf(s, "%9[A-Za-z] %2d, %4d%n", word, d, y, &used);
    else
        return 0;
    if (!used || s[used] || !(*m = month_named(word))) return 0;
    int len = used - digits;
    if (len != 2 && len != 4) return 0;
    if (len == 2) *y += *y < 30 ? 2000 : 1900;
    return 1;
}

/* 12/25/2026, 12/25/26 or 2026-12-25, as the day number a spreadsheet counts with */
static int parse_date(const char *s, double *out)
{
    int y, m, d, used = 0;
    if (named_date(s, &y, &m, &d)) {
    } else if (sscanf(s, "%4d-%2d-%2d%n", &y, &m, &d, &used) != 3 || used != (int)strlen(s) || s[4] != '-') {
        used = 0;
        if (sscanf(s, "%2d/%2d/%4d%n", &m, &d, &y, &used) != 3 || used != (int)strlen(s)) return 0;
        int digits = (int)strlen(strrchr(s, '/') + 1);
        if (digits != 2 && digits != 4) return 0;
        if (digits == 2) y += y < 30 ? 2000 : 1900;
    }
    static const int length[12] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int leap = y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
    if (y < 1901 || y > 9999 || m < 1 || m > 12 || d < 1 || d > length[m - 1] || (m == 2 && d == 29 && !leap)) return 0;
    long a = y - (m <= 2), era = a / 400, yoe = a - era * 400; /* days counted from a March new year */
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468; /* from 1970 */
    *out = (double)(days + 25569);
    return 1;
}

/* a date, a space and a time of day */
static int parse_datetime(const char *s, double *out)
{
    const char *sp = strchr(s, ' ');
    char day[16];
    double d, t;
    if (!sp || sp - s >= (int)sizeof day) return 0;
    snprintf(day, sizeof day, "%.*s", (int)(sp - s), s);
    if (!parse_date(day, &d) || !parse_time(sp + 1, &t)) return 0;
    *out = d + t;
    return 1;
}

static int parse_number(const char *s, double *out, int *pct)
{
    char *e;
    while (isspace((unsigned char)*s))
        s++;
    if (!*s) return 0;
    double v = strtod(s, &e);
    if (e == s) return 0;
    *pct = 0;
    while (isspace((unsigned char)*e))
        e++;
    if (*e == '%') {
        v /= 100;
        *pct = 1;
        e++;
        while (isspace((unsigned char)*e))
            e++;
    }
    if (*e) return 0;
    if (isnan(v) || isinf(v)) return 0;
    if (s[0] == '0' && s[1] == 'x') return 0;
    *out = v;
    return 1;
}

/* an amount as people write one: $5, -$2.50, 1,234.50 or ($3,000); the format to show it in, or 0 */
/* 1 1/2 or 0 3/4: a whole number, a space and a fraction. Without the whole number it would read as a date. */
static int parse_fraction(const char *s, double *out)
{
    const char *p = s + (*s == '-');
    int whole, num, den, used = 0;
    if (!isdigit((unsigned char)*p) || sscanf(p, "%7d %3d/%3d%n", &whole, &num, &den, &used) != 3 || !used || p[used])
        return 0;
    const char *sp = strchr(p, ' ');
    if (!sp || strchr(sp, '-') || strchr(sp, '+') || den < 1 || num >= den) return 0;
    *out = (whole + (double)num / den) * (*s == '-' ? -1 : 1);
    return 1;
}

static int parse_amount(const char *s, double *out)
{
    char digits[64];
    int n = 0, neg = 0, open = 0, money = 0, group = -1, commas = 0, dot = 0, cents = 0;
    while (*s == ' ')
        s++;
    if (*s == '(') open = 1, neg = 1, s++;
    if (*s == '-' && !neg) neg = 1, s++;
    if (*s == '$') money = 1, s++;
    if (*s == '-' && !neg) neg = 1, s++;
    for (; n < (int)sizeof digits - 1; s++) {
        if (isdigit((unsigned char)*s)) {
            digits[n++] = *s;
            if (dot) cents++;
            if (group >= 0) group++;
        } else if (*s == ',' && !dot && n) { /* every group after the first is three long */
            if (group >= 0 ? group != 3 : n > 3) return 0;
            group = 0, commas = 1;
        } else if (*s == '.' && !dot) {
            if (group >= 0 && group != 3) return 0;
            digits[n++] = '.', dot = 1, group = -1;
        } else
            break;
    }
    if (group >= 0 && group != 3) return 0;
    if (open) {
        if (*s != ')') return 0;
        s++;
    }
    while (*s == ' ')
        s++;
    digits[n] = 0;
    if (*s || !n || (n == 1 && dot) || !(money || commas)) return 0;
    *out = neg ? -atof(digits) : atof(digits);
    return money ? NF_CURRENCY : cents ? NF_THOUSANDS2 : NF_THOUSANDS;
}

static int is_error_word(const char *t)
{
    static const char *const word[8] = {"#NULL!", "#DIV/0!", "#VALUE!", "#REF!", "#NAME?", "#NUM!", "#N/A", "#SPILL!"};
    for (int i = 0; i < 8; i++)
        if (!strcasecmp(t, word[i])) return 1;
    return 0;
}

void sheet_set_input(Sheet *sh, int r, int c, const char *txt)
{
    int nf;
    if (!txt || !*txt) {
        Cell *x = sheet_cell(sh, r, c, 0);
        if (x) sheet_clear_cell(sh, r, c);
        book_touch();
        return;
    }
    Cell *x = sheet_cell(sh, r, c, 1);
    if (!x) return;
    free(x->text);
    x->text = NULL;
    free(x->vs);
    x->vs = NULL;
    x->arows = x->acols = 0;
    x->member = 0;
    x->isf = 0;
    x->gen = 0;
    double v;
    int pct;
    if (txt[0] == '=' && txt[1]) {
        x->text = strdup(txt + 1);
        if (x->text) {
            x->isf = 1;
            x->type = V_EMPTY;
        } else {
            x->type = V_EMPTY;
        }
    } else if (parse_time(txt, &v)) {
        x->type = V_NUM;
        x->num = v;
        if (!style_get(x->style).numfmt) {
            CStyle s = style_get(x->style);
            s.numfmt = NF_TIME;
            s.code = 0;
            x->style = style_intern(s);
        }
    } else if (parse_date(txt, &v)) {
        x->type = V_NUM;
        x->num = v;
        if (!style_get(x->style).numfmt) {
            CStyle s = style_get(x->style);
            s.numfmt = NF_DATE;
            s.code = 0;
            x->style = style_intern(s);
        }
        if (sh->colw[c] < 84) sh->colw[c] = 84; /* wide enough to read it */
    } else if (parse_datetime(txt, &v)) {
        x->type = V_NUM;
        x->num = v;
        if (!style_get(x->style).numfmt) {
            CStyle s = style_get(x->style);
            s.numfmt = NF_DATE;
            s.code = code_add("m/d/yyyy h:mm", NF_DATE);
            x->style = style_intern(s);
        }
        if (sh->colw[c] < 112) sh->colw[c] = 112;
    } else if (txt[0] != '\'' && parse_number(txt, &v, &pct)) {
        x->type = V_NUM;
        x->num = v;
        if (pct && !style_get(x->style).numfmt) {
            CStyle s = style_get(x->style);
            s.numfmt = NF_PERCENT0;
            s.code = 0;
            x->style = style_intern(s);
        }
    } else if (parse_fraction(txt, &v)) {
        x->type = V_NUM;
        x->num = v;
        if (!style_get(x->style).numfmt) {
            CStyle s = style_get(x->style);
            s.numfmt = NF_FRACTION;
            s.code = 0;
            x->style = style_intern(s);
        }
    } else if ((nf = parse_amount(txt, &v))) {
        x->type = V_NUM;
        x->num = v;
        if (!style_get(x->style).numfmt) {
            CStyle s = style_get(x->style);
            s.numfmt = nf;
            s.code = 0;
            x->style = style_intern(s);
        }
    } else if (!strcasecmp(txt, "TRUE") || !strcasecmp(txt, "FALSE")) {
        x->type = V_BOOL;
        x->num = (txt[0] | 32) == 't';
    } else if (is_error_word(txt)) {
        x->type = V_ERR;
        x->text = strdup(txt);
    } else {
        x->type = V_STR;
        x->text = strdup(txt[0] == '\'' ? txt + 1 : txt);
    }
    book_touch();
}

/* --------------------------------------------------------- numbers */
float turned_place(int turn, float tw, float size, float x, float y, float w, float h, int align, int top, float *ox,
                   float *oy)
{
    float deg = turn > 90 ? 90 - turn : turn;
    float c = cosf(deg * 0.017453293f), s = sinf(deg * 0.017453293f);
    float up = size * 0.75f, down = size * 0.25f, lo_x = 1e9f, hi_x = -1e9f, lo_y = 1e9f, hi_y = -1e9f;
    for (int i = 0; i < 4; i++) { /* the corners of the line once turned, about its start */
        float along = i & 1 ? tw : 0, off = i & 2 ? up : -down;
        float px = along * c - off * s, py = -along * s - off * c;
        lo_x = fminf(lo_x, px), hi_x = fmaxf(hi_x, px), lo_y = fminf(lo_y, py), hi_y = fmaxf(hi_y, py);
    }
    float bw = hi_x - lo_x, bh = hi_y - lo_y;
    float left = align == AL_RIGHT ? x + w - 2 - bw : align == AL_LEFT ? x + 2 : x + (w - bw) / 2;
    float head = top ? y + 1 : y + h - 1 - bh;
    *ox = left - lo_x;
    *oy = head - lo_y;
    return deg;
}

double date_serial_today(void)
{
    return floor((double)time(NULL) / 86400.0) + 25569.0;
}

static void serial_to_ymd(double serial, int *y, int *m, int *d)
{
    if (!isfinite(serial) || serial < -657434.0 || serial > 2958465.0) {
        *y = 1900;
        *m = 1;
        *d = 1;
        return;
    }
    long z = (long)floor(serial) - 25569 + 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    long doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long yy = yoe + era * 400;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = yy + (*m <= 2);
}

static void group_thousands(char *buf, size_t bufsz)
{
    char *dot = strchr(buf, '.');
    int ilen = dot ? (int)(dot - buf) : (int)strlen(buf);
    int start = buf[0] == '-' ? 1 : 0;
    char out[128];
    int o = 0;
    for (int i = 0; i < ilen && o < (int)sizeof(out) - 2; i++) {
        out[o++] = buf[i];
        int rem = ilen - 1 - i;
        if (i >= start && rem > 0 && rem % 3 == 0) out[o++] = ',';
    }
    out[o] = 0;
    if (dot) snprintf(out + o, sizeof(out) - (size_t)o, "%s", dot);
    snprintf(buf, bufsz, "%s", out);
}

/* A number as a format such as #,##0.0" kg" or 000;(000);"-" shows it. 0 when the format asks for something not
 * done here (dates, fractions, powers of ten, conditions, digits split by signs). */
static int date_mask(const char *f);
static void date_text(double serial, const char *f, char *out, int size);

/* The date or time pattern in a format, without its language and colour marks; 0 when it isn't one, or asks for
 * something not done here (elapsed time, parts of a second, padding). */
static int date_part(const char *code, char out[64])
{
    int n = 0, quoted = 0;
    for (const char *p = code; *p && (quoted || *p != ';') && n < 62; p++) {
        if (*p == '"')
            quoted = !quoted;
        else if (!quoted && *p == '\\' && p[1])
            out[n++] = *p++;
        else if (!quoted && *p == '[') {
            const char *e = strchr(p, ']');
            if (!e) return 0;
            if (p[1] == '$' && p[2] == '-') { /* a language */
                p = e;
                continue;
            }
            if (e == p + 1 || !strchr("hmsHMS", p[1]) || (int)strspn(p + 1, "hmsHMS") != e - p - 1)
                return 0;           /* a currency sign or a colour */
            while (p < e && n < 62) /* elapsed hours, minutes or seconds */
                out[n++] = *p++;
        } else if (!quoted && strchr("#0?@_*%", *p))
            return 0;
        out[n++] = *p;
    }
    out[n] = 0;
    return date_mask(out);
}

static int own_format(double v, const char *code, char *out, int n)
{
    char when[64];
    if (date_part(code, when)) {
        if (!(v >= 0 && v < 2958466)) return 0;
        date_text(v, when, out, n);
        return 1;
    }
    const char *part[4] = {code};
    int parts = 1, quoted = 0;
    for (const char *p = code; *p; p++) {
        if (*p == '"')
            quoted = !quoted;
        else if (!quoted && *p == '\\' && p[1])
            p++;
        else if (!quoted && *p == ';' && parts < 4)
            part[parts++] = p + 1;
    }
    int use = v < 0 && parts > 1 ? 1 : v == 0 && parts > 2 ? 2 : 0;
    int minus = v < 0 && parts == 1;
    v = fabs(v);
    char before[64] = "", after[64] = "", pat[40] = "";
    int nb = 0, na = 0, np = 0, done = 0, percent = 0;
    for (const char *p = part[use]; *p && *p != ';'; p++) {
        const char *lit = p;
        int len = 1;
        if (*p == '"') {
            lit = ++p;
            while (*p && *p != '"')
                p++;
            len = (int)(p - lit);
            if (!*p) return 0;
        } else if (*p == '\\' && p[1])
            lit = ++p;
        else if (*p == '_' && p[1]) {
            p++;
            lit = " ";
        } else if (*p == '*' && p[1]) {
            p++;
            continue;
        } else if (*p == '[') {
            const char *e = strchr(p, ']');
            if (!e || p[1] == '<' || p[1] == '>' || p[1] == '=') return 0;
            if (p[1] == '$') { /* a currency sign, with its language after a dash */
                lit = p + 2;
                const char *dash = memchr(lit, '-', (size_t)(e - lit));
                len = (int)((dash ? dash : e) - lit);
            } else
                len = 0; /* a colour */
            p = e;
        } else if (*p == '0' || *p == '#' || ((*p == '.' || *p == ',') && (np || p[1] == '0' || p[1] == '#'))) {
            if (done || np >= (int)sizeof pat - 1) return 0;
            pat[np++] = *p;
            continue;
        } else if (strchr("ymdhsYMDHSeE?/@Gg", *p))
            return 0;
        else if (*p == '%')
            percent = 1;
        if (np) done = 1;
        char *to = np ? after : before;
        int *at = np ? &na : &nb;
        if (*at + len >= 63) return 0;
        memcpy(to + *at, lit, (size_t)len);
        *at += len;
        to[*at] = 0;
    }
    while (np && pat[np - 1] == ',') { /* commas at the end count in thousands */
        v /= 1000;
        pat[--np] = 0;
    }
    if (percent) v *= 100;
    char num[128] = "";
    if (np) {
        const char *dot = strchr(pat, '.');
        int whole = 0, group = 0, most = 0, least = 0;
        for (const char *p = pat; *p && p != dot; p++) {
            whole += *p == '0';
            group |= *p == ',';
        }
        for (const char *p = dot ? dot + 1 : ""; *p; p++) {
            most++;
            if (*p == '0') least = most;
        }
        if (v >= 1e15 || most > 15 || whole > 30) return 0;
        char t[64];
        double scale = pow(10, most); /* halves go up, as Excel rounds them */
        if (v * scale < 1e15) v = floor(v * scale + 0.5000001) / scale;
        snprintf(t, sizeof t, "%.*f", most, v);
        char *d = strchr(t, '.');
        char frac[20] = "";
        if (d) {
            snprintf(frac, sizeof frac, "%s", d + 1);
            *d = 0;
        }
        int nf = (int)strlen(frac);
        while (nf > least && frac[nf - 1] == '0')
            frac[--nf] = 0;
        if (!strspn(t, "123456789") && !strspn(frac + strspn(frac, "0"), "123456789")) minus = 0;
        char w[96];
        int have = !strcmp(t, "0") ? 0 : (int)strlen(t);
        snprintf(w, sizeof w, "%.*s%s", whole > have ? whole - have : 0, "0000000000000000000000000000000",
                 have ? t : "");
        if (group) group_thousands(w, sizeof w);
        snprintf(num, sizeof num, "%s%s%s", w, dot ? "." : "", frac);
    }
    snprintf(out, n, "%s%s%s%s", minus ? "-" : "", before, num, after);
    return 1;
}

u32 code_colour(int code, double v)
{
    static const struct {
        const char *name;
        u32 rgb;
    } named[] = {{"Red]", 0xC00000},  {"Blue]", 0x0000FF},    {"Green]", 0x00803C},
                 {"Cyan]", 0x00A0C0}, {"Magenta]", 0xC000C0}, {"Yellow]", 0xB89000}};
    const char *part[3] = {code_text(code)};
    if (!part[0]) return 0;
    int parts = 1, quoted = 0;
    for (const char *p = part[0]; *p && parts < 3; p++) {
        if (*p == '"')
            quoted = !quoted;
        else if (!quoted && *p == '\\' && p[1])
            p++;
        else if (!quoted && *p == ';')
            part[parts++] = p + 1;
    }
    const char *s = part[v < 0 && parts > 1 ? 1 : v == 0 && parts > 2 ? 2 : 0];
    for (quoted = 0; *s && (quoted || *s != ';'); s++) {
        if (*s == '"')
            quoted = !quoted;
        else if (!quoted && *s == '\\' && s[1])
            s++;
        else if (!quoted && *s == '[')
            for (unsigned i = 0; i < sizeof named / sizeof named[0]; i++)
                if (!strncasecmp(s + 1, named[i].name, strlen(named[i].name))) return named[i].rgb;
    }
    return 0;
}

int code_shows(const char *code)
{
    char o[128], when[64];
    if (strlen(code) < 64 && date_part(code, when)) return 1;
    return strlen(code) < 64 && strpbrk(code, "0#") && own_format(1234.5, code, o, sizeof o) &&
           own_format(-1234.5, code, o, sizeof o) && own_format(0, code, o, sizeof o);
}

static void fmt_num(double v, int nf, char *out, int n)
{
    if (nf >= NF_OWN) {
        int i = nf - NF_OWN;
        if (i < ncodes && own_format(v, codes[i].code, out, n)) return;
        nf = i < ncodes ? codes[i].nearest : NF_GENERAL;
    }
    char t[128];
    switch (nf) {
    case NF_2DEC:
        snprintf(t, sizeof t, "%.2f", v);
        break;
    case NF_INT:
        snprintf(t, sizeof t, "%.0f", v);
        break;
    case NF_THOUSANDS:
        snprintf(t, sizeof t, "%.0f", v);
        group_thousands(t, sizeof t);
        break;
    case NF_THOUSANDS2:
        snprintf(t, sizeof t, "%.2f", v);
        group_thousands(t, sizeof t);
        break;
    case NF_NEGRED:
        snprintf(t, sizeof t, "%.2f", fabs(v));
        group_thousands(t, sizeof t);
        if (v < 0 && strpbrk(t, "123456789")) { /* not for something that rounds to nothing */
            char u[136];
            snprintf(u, sizeof u, "(%s)", t);
            snprintf(t, sizeof t, "%s", u);
        }
        break;
    case NF_CURRENCY:
        snprintf(t, sizeof t, "%.2f", fabs(v));
        group_thousands(t, sizeof t);
        {
            char u[136];
            snprintf(u, sizeof u, "%s$%s", v < 0 ? "-" : "", t);
            snprintf(t, sizeof t, "%s", u);
        }
        break;
    case NF_PERCENT0:
        snprintf(t, sizeof t, "%.0f%%", v * 100);
        break;
    case NF_PERCENT2:
        snprintf(t, sizeof t, "%.2f%%", v * 100);
        break;
    case NF_TIME: {
        double day = v - floor(v);
        int mins = (int)(day * 1440 + 0.5) % 1440;
        snprintf(t, sizeof t, "%d:%02d", mins / 60, mins % 60);
        break;
    }
    case NF_SCI:
        snprintf(t, sizeof t, "%.2E", v);
        break;
    case NF_LONGDATE: {
        static const char *const month[12] = {"January", "February", "March",     "April",   "May",      "June",
                                              "July",    "August",   "September", "October", "November", "December"};
        int y, m, d;
        serial_to_ymd(v, &y, &m, &d);
        snprintf(t, sizeof t, "%d %s %d", d, month[(m - 1) % 12], y);
        break;
    }
    case NF_FRACTION: { /* the closest fraction with up to two digits below */
        double whole = floor(fabs(v)), part = fabs(v) - whole, best = 1;
        int num = 0, den = 1;
        for (int q = 1; q < 100; q++) {
            int p = (int)(part * q + 0.5);
            double off = fabs(part - (double)p / q);
            if (off < best - 1e-12) best = off, num = p, den = q;
        }
        if (num == den) whole++, num = 0;
        const char *sign = v < 0 && (whole || num) ? "-" : "";
        if (!num)
            snprintf(t, sizeof t, "%s%.0f", sign, whole);
        else if (!whole)
            snprintf(t, sizeof t, "%s%d/%d", sign, num, den);
        else
            snprintf(t, sizeof t, "%s%.0f %d/%d", sign, whole, num, den);
        break;
    }
    case NF_DATE: {
        int y, m, d;
        serial_to_ymd(v, &y, &m, &d);
        snprintf(t, sizeof t, "%d/%d/%d", m, d, y);
        break;
    }
    default:
        if (v == floor(v) && fabs(v) < 1e11)
            snprintf(t, sizeof t, "%.0f", v);
        else {
            snprintf(t, sizeof t, "%.10g", v);
            if (strchr(t, 'e')) snprintf(t, sizeof t, "%.5E", v);
        }
    }
    if (!strcmp(t, "-0")) strcpy(t, "0");
    snprintf(out, n, "%s", t);
}

void val_text(const Val *v, u8 nf, char *out, int n)
{
    switch (v->t) {
    case V_NUM:
        fmt_num(v->n, nf, out, n);
        break;
    case V_STR:
    case V_ERR:
        snprintf(out, n, "%s", v->s);
        break;
    case V_BOOL:
        snprintf(out, n, "%s", v->n != 0 ? "TRUE" : "FALSE");
        break;
    default:
        out[0] = 0;
    }
}

/* --------------------------------------------------------- formulas */
static Sheet *working_sheet;
static const Cell *working; /* the cell whose formula is being worked out, for ROW() and COLUMN() */
static Cell rule_cell;      /* stands for it when the formula is a highlighting rule's, which has a place but no cell */
static int rule_r, rule_c;
typedef struct {
    const char *p;
    Sheet *sh;
    int err;
    int depth;
} Parser;

static Val vnum(double n)
{
    Val v;
    memset(&v, 0, sizeof v);
    v.t = V_NUM;
    v.n = n;
    return v;
}
static Val vstr(const char *s)
{
    Val v;
    memset(&v, 0, sizeof v);
    v.t = V_STR;
    snprintf(v.s, sizeof v.s, "%s", s);
    return v;
}
static Val vbool(int b)
{
    Val v;
    memset(&v, 0, sizeof v);
    v.t = V_BOOL;
    v.n = b != 0;
    return v;
}
static Val verr(const char *e)
{
    Val v;
    memset(&v, 0, sizeof v);
    v.t = V_ERR;
    snprintf(v.s, sizeof v.s, "%s", e);
    return v;
}

/* ranges carry their coordinates in n (sheet), and s as "r1,c1,r2,c2" -- packed in a side struct */
typedef struct {
    int sheet, r1, c1, r2, c2;
} Rng;
static Rng cur_rng; /* set by parse_primary when V_RANGE is returned */
static Rng rng_stack[64];
static Sheet *calling_sheet; /* the sheet of the formula whose function is running */
static int rng_sp;

/* lists written into a formula, {1,2;3,4}, are laid out on a sheet of their own so that they read as ranges */
#define ARRAY_SHEET 1000
static Sheet *arrays;
static int arr_row; /* rows of it that the formulas being worked out hold */
static int list_made;
/* the names LET has given: those from let_base up belong to the formula being read, and lists below let_floor are
   held by them */
static struct {
    char name[32];
    Val v;
} lets[16];
static int nlet, let_base, let_floor;
static Sheet *sheet_at(int i)
{
    return i == ARRAY_SHEET ? arrays : B.s[i];
}

static Val eval_expr(Parser *p);
static Val to_scalar(Val v);
static int whole(double d)
{
    return d > 1e9 ? 1000000000 : d < -1e9 ? -1000000000 : d == d ? (int)d : 0;
}

static double as_num(Val v, int *err)
{
    v = to_scalar(v);
    switch (v.t) {
    case V_NUM:
    case V_BOOL:
        return v.n;
    case V_EMPTY:
        return 0;
    case V_STR: {
        char *e;
        double d = strtod(v.s, &e);
        if (e != v.s && !*e) return d;
        if (!v.s[0]) return 0;
        *err = 1;
        return 0;
    }
    default:
        *err = 1;
        return 0;
    }
}

static void skip_ws(Parser *p)
{
    while (*p->p == ' ')
        p->p++;
}

static Sheet *find_sheet(const char *name, int len)
{
    for (int i = 0; i < B.n; i++)
        if ((int)strlen(B.s[i]->name) == len && !strncasecmp(B.s[i]->name, name, len)) return B.s[i];
    return NULL;
}

static Val cell_val_in(Sheet *sh, int r, int c)
{
    return cell_value(sh, r, c);
}

static Val to_scalar(Val v)
{
    if (v.t != V_RANGE) return v;
    /* implicit single cell */
    Rng *g = &rng_stack[(int)v.n];
    if (g->r1 == g->r2 && g->c1 == g->c2) return cell_val_in(sheet_at(g->sheet), g->r1, g->c1);
    return verr("#VALUE!");
}

typedef struct {
    int sheet, r1, c1, r2, c2;
} RangeArg;

/* iterate numeric values of args */
typedef struct {
    double sum, min, max, prod;
    int count, counta, blank;
    int err;
    char errs[32];
    double *vals;
    int nvals, cap;
} Agg;

static void agg_add_num(Agg *a, double v)
{
    a->sum += v;
    a->prod = a->count ? a->prod * v : v;
    a->count++;
    if (a->count == 1 || v < a->min) a->min = v;
    if (a->count == 1 || v > a->max) a->max = v;
    if (a->nvals >= a->cap) {
        int nc = a->cap ? a->cap * 2 : 32;
        double *p = realloc(a->vals, nc * sizeof(double));
        if (!p) return;
        a->vals = p;
        a->cap = nc;
    }
    a->vals[a->nvals++] = v;
}

static void agg_val(Agg *a, Val v, int from_range)
{
    switch (v.t) {
    case V_NUM:
        agg_add_num(a, v.n);
        a->counta++;
        break;
    case V_BOOL:
        if (!from_range) {
            agg_add_num(a, v.n);
        }
        a->counta++;
        break;
    case V_STR:
        a->counta++;
        if (!from_range) {
            char *e;
            double d = strtod(v.s, &e);
            if (e != v.s && !*e)
                agg_add_num(a, d);
            else if (!a->err) {
                a->err = 1;
                strcpy(a->errs, "#VALUE!");
            }
        }
        break;
    case V_ERR:
        if (!a->err) {
            a->err = 1;
            snprintf(a->errs, sizeof a->errs, "%s", v.s);
        }
        break;
    default:
        a->blank++;
    }
}

static int agg_skip_sub; /* set while SUBTOTAL adds up, so that it passes over other subtotals */
static void agg_range(Agg *a, const Rng *g)
{
    Sheet *sh = sheet_at(g->sheet);
    int skip = agg_skip_sub;
    agg_skip_sub = 0; /* the cells worked out below have sums of their own */
    int r2 = g->r2 < sh->maxr ? g->r2 : sh->maxr, c2 = g->c2 < sh->maxc ? g->c2 : sh->maxc;
    for (int r = g->r1; r <= r2; r++)
        for (int c = g->c1; c <= c2; c++) {
            const Cell *x = sh->cells[r][c];
            if (!x) continue;
            if (skip && x->isf && x->text && !strncasecmp(x->text, "SUBTOTAL(", 9)) continue;
            Val v = cell_val_in(sh, r, c);
            agg_val(a, v, 1);
        }
    agg_skip_sub = skip;
    /* blanks inside the range that are beyond the used area */
    int total = (g->r2 - g->r1 + 1) * (g->c2 - g->c1 + 1);
    int seen = 0;
    for (int r = g->r1; r <= r2; r++)
        for (int c = g->c1; c <= c2; c++)
            if (sh->cells[r][c]) seen++;
    a->blank += total - seen;
}

/* does the text fit a pattern in which * stands for any run and ? for one letter? Case is ignored */
static int wild_match(const char *s, const char *p)
{
    const char *star = NULL, *ss = s;
    while (*s) {
        if (*p == '?') {
            p++;
            s += char_right(s, 0);
        } else if (*p != '*' && tolower((unsigned char)*p) == tolower((unsigned char)*s)) {
            p++;
            s++;
        } else if (*p == '*') {
            star = p++;
            ss = s;
        } else if (star) {
            p = star + 1;
            s = ss += char_right(ss, 0);
        } else
            return 0;
    }
    while (*p == '*')
        p++;
    return !*p;
}

static int cmp_vals(Val a, Val b);

/* is this what an exact lookup was asked for? A text key may hold * and ? */
static int is_key(Val v, Val key)
{
    if (key.t == V_STR && v.t == V_STR && key.s && (strchr(key.s, '*') || strchr(key.s, '?'))) {
        char t[256], k[256];
        val_text(&v, 0, t, sizeof t);
        val_text(&key, 0, k, sizeof k);
        return wild_match(t, k);
    }
    return cmp_vals(v, key) == 0;
}

static int match_crit(Val v, const char *crit)
{
    const char *op = "=";
    int oplen = 0;
    if (!strncmp(crit, ">=", 2) || !strncmp(crit, "<=", 2) || !strncmp(crit, "<>", 2))
        oplen = 2;
    else if (crit[0] == '>' || crit[0] == '<' || crit[0] == '=')
        oplen = 1;
    char o[3] = "=";
    if (oplen) {
        memcpy(o, crit, oplen);
        o[oplen] = 0;
    }
    (void)op;
    const char *rhs = crit + oplen;
    char *e;
    double d = strtod(rhs, &e);
    int rnum = e != rhs && !*e;
    if (rnum && v.t != V_NUM) return !strcmp(o, "<>");
    if (rnum && v.t == V_NUM) {
        if (!strcmp(o, "=")) return v.n == d;
        if (!strcmp(o, "<>")) return v.n != d;
        if (!strcmp(o, ">")) return v.n > d;
        if (!strcmp(o, "<")) return v.n < d;
        if (!strcmp(o, ">=")) return v.n >= d;
        return v.n <= d;
    }
    char t[256];
    val_text(&v, 0, t, sizeof t);
    int cmp = 0;
    /* wildcard * ? only for = and <> */
    int match;
    if (strchr(rhs, '*') || strchr(rhs, '?')) {
        match = wild_match(t, rhs);
        return !strcmp(o, "<>") ? !match : match;
    }
    cmp = strcasecmp(t, rhs);
    if (!strcmp(o, "=")) return cmp == 0 && (v.t != V_EMPTY || !*rhs);
    if (!strcmp(o, "<>")) return cmp != 0;
    if (!strcmp(o, ">")) return cmp > 0;
    if (!strcmp(o, "<")) return cmp < 0;
    if (!strcmp(o, ">=")) return cmp >= 0;
    return cmp <= 0;
}

/* ---- parser ---- */
static Val parse_cmp(Parser *p);

static int is_ident_start(char c)
{
    return isalpha((unsigned char)c) || c == '_' || c == '$' || c == '\'';
}

static Val parse_args_call(Parser *p, const char *name);

static Val range_val(int sheet, int r1, int c1, int r2, int c2)
{
    if (r1 > r2) {
        int t = r1;
        r1 = r2;
        r2 = t;
    }
    if (c1 > c2) {
        int t = c1;
        c1 = c2;
        c2 = t;
    }
    /* refs past the grid (e.g. A1:ZZ99999) must not index outside it */
    if (r2 >= MAXR) r2 = MAXR - 1;
    if (c2 >= MAXC) c2 = MAXC - 1;
    if (r1 > r2) r1 = r2;
    if (c1 > c2) c1 = c2;
    if (rng_sp >= 64) rng_sp = 0;
    rng_stack[rng_sp] = (Rng){sheet, r1, c1, r2, c2};
    Val v;
    memset(&v, 0, sizeof v);
    v.t = V_RANGE;
    v.n = rng_sp++;
    return v;
}

static void shape_of(Val v, int *rows, int *cols);
static Val at_of(const Rng *g, int r, int c);
static int list_fits(int rows, int cols);
static void list_put(int r, int c, double v, const char *text);
static void list_err(int r, int c, const char *what);
static Val list_done(int rows, int cols);

/* the constants between braces: numbers, text, TRUE and FALSE, ',' between columns and ';' between rows */
static __attribute__((noinline)) Val parse_array(Parser *p)
{
    if (!arrays) arrays = calloc(1, sizeof *arrays);
    int row = arr_row, col = 0, wide = 0;
    p->p++;
    while (arrays && row < MAXR && col < MAXC) {
        skip_ws(p);
        Cell *x = sheet_cell(arrays, row, col, 1);
        if (!x) break;
        free(x->text);
        x->text = NULL;
        const char *s = p->p, *digit = s + (*s == '-' || *s == '+');
        if (*s == '"') {
            const char *end = strchr(s + 1, '"');
            if (!end || !(x->text = strndup(s + 1, end - s - 1))) break;
            x->type = V_STR;
            p->p = end + 1;
        } else if (!strncasecmp(s, "TRUE", 4) || !strncasecmp(s, "FALSE", 5)) {
            x->type = V_NUM; /* as a number, which is what sums make of it */
            x->num = (*s | 32) == 't';
            p->p += x->num ? 4 : 5;
        } else if ((*digit >= '0' && *digit <= '9') || *digit == '.') {
            char *end;
            x->type = V_NUM;
            x->num = strtod(s, &end);
            if (end == s) break;
            p->p = end;
        } else
            break;
        col++;
        skip_ws(p);
        if (*p->p == ',') {
            p->p++;
            continue;
        }
        if (wide && col != wide) break; /* every row as long as the first */
        wide = col;
        if (*p->p == ';') {
            p->p++;
            row++;
            col = 0;
            continue;
        }
        if (*p->p != '}') break;
        p->p++;
        if (rng_sp >= 64) rng_sp = 0;
        list_made = 1;
        rng_stack[rng_sp] = (Rng){ARRAY_SHEET, arr_row, 0, row, wide - 1};
        arr_row = row + 1;
        Val v;
        memset(&v, 0, sizeof v);
        v.t = V_RANGE;
        v.n = rng_sp++;
        return v;
    }
    p->err = 1;
    return verr("#VALUE!");
}

/* LET(name, value, ..., calculation) */
static __attribute__((noinline)) Val parse_let(Parser *p)
{
    int kept = nlet, floor = let_floor;
    Val v = verr("#VALUE!");
    for (;;) {
        skip_ws(p);
        const char *s = p->p, *e = s;
        while (isalnum((unsigned char)*e) || *e == '_' || *e == '.')
            e++;
        const char *after = e;
        while (*after == ' ')
            after++;
        char id[32];
        int len = (int)(e - s), r, c;
        if (len > 0 && len < 32) memcpy(id, s, len), id[len] = 0;
        /* a name is one that is followed by its value and is not a cell or a constant */
        if (len > 0 && len < 32 && !isdigit((unsigned char)*s) && (*after == ',' || *after == ';') &&
            ref_parse(id, &r, &c) != 0 && strcasecmp(id, "TRUE") && strcasecmp(id, "FALSE") && nlet < 16) {
            p->p = after + 1;
            Val value = parse_cmp(p);
            skip_ws(p);
            if (*p->p != ',' && *p->p != ';') break;
            p->p++;
            memcpy(lets[nlet].name, id, len + 1);
            lets[nlet++].v = value;
            let_floor = arr_row;
            continue;
        }
        if (nlet == kept) break;
        v = parse_cmp(p);
        skip_ws(p);
        if (*p->p != ')') break;
        p->p++;
        nlet = kept;
        let_floor = floor;
        return v;
    }
    nlet = kept;
    let_floor = floor;
    p->err = 1;
    return verr("#VALUE!");
}

/* a name, and the ',' or ')' or ';' after it; leaves the parser after the name. 0 if there is none */
static int read_name(Parser *p, char *id)
{
    skip_ws(p);
    int len = 0, r, c;
    while (len < 31 && (isalnum((unsigned char)p->p[len]) || p->p[len] == '_' || p->p[len] == '.'))
        len++;
    if (!len || isdigit((unsigned char)*p->p)) return 0;
    memcpy(id, p->p, len);
    id[len] = 0;
    if (ref_parse(id, &r, &c) == 0 || !strcasecmp(id, "TRUE") || !strcasecmp(id, "FALSE")) return 0;
    p->p += len;
    skip_ws(p);
    return 1;
}

static int sep(Parser *p)
{
    skip_ws(p);
    if (*p->p != ',' && *p->p != ';') return 0;
    p->p++;
    return 1;
}

/* MAP, REDUCE, SCAN, BYROW, BYCOL and MAKEARRAY, each taking a LAMBDA written out in place: its body is read again
   for every value, with the names standing for that value */
static __attribute__((noinline)) Val parse_lambda_call(Parser *p, const char *fn)
{
    enum {
        L_MAP,
        L_REDUCE,
        L_SCAN,
        L_BYROW,
        L_BYCOL,
        L_MAKE
    } kind = !strcasecmp(fn, "MAP")      ? L_MAP
             : !strcasecmp(fn, "REDUCE") ? L_REDUCE
             : !strcasecmp(fn, "SCAN")   ? L_SCAN
             : !strcasecmp(fn, "BYROW")  ? L_BYROW
             : !strcasecmp(fn, "BYCOL")  ? L_BYCOL
                                         : L_MAKE;
    Val given[4];
    int ngiven = 0;
    /* a bare SUM or MAX in the LAMBDA's place stands for one that just calls it; its text is made here */
    static const char *const bare[] = {"SUM",     "AVERAGE", "COUNT", "COUNTA",  "MAX",     "MIN",
                                       "PRODUCT", "MEDIAN",  "STDEV", "STDEV.S", "STDEV.P", "VAR"};
    char made[64];
    const char *after = NULL; /* where the formula carries on when one was */
    for (;;) {                /* what comes before the LAMBDA */
        skip_ws(p);
        if (!strncasecmp(p->p, "LAMBDA(", 7)) break;
        for (int i = 0; kind != L_MAP && kind != L_MAKE && !after && i < (int)(sizeof bare / sizeof *bare); i++) {
            size_t len = strlen(bare[i]);
            if (strncasecmp(p->p, bare[i], len)) continue;
            const char *end = p->p + len;
            while (*end == ' ')
                end++;
            if (*end != ')') continue;
            snprintf(made, sizeof made,
                     kind == L_BYROW || kind == L_BYCOL ? "LAMBDA(zzv,%s(zzv)))" : "LAMBDA(zza,zzv,%s(zza,zzv)))",
                     bare[i]);
            after = end + 1;
            p->p = made;
        }
        if (after) break;
        if (ngiven >= 4) goto bad;
        given[ngiven++] = parse_cmp(p);
        if (p->err || !sep(p)) goto bad;
    }
    p->p += 7;
    int need = kind == L_REDUCE || kind == L_SCAN || kind == L_MAKE ? 2 : 1;
    if (kind == L_MAP ? ngiven < 1 : ngiven != need) goto bad;
    int params = kind == L_MAP ? ngiven : kind == L_BYROW || kind == L_BYCOL ? 1 : 2;
    int kept = nlet, floor = let_floor;
    if (nlet + params > 16) goto bad;
    for (int k = 0; k < params; k++)
        if (!read_name(p, lets[nlet].name) || !sep(p))
            goto bad_names;
        else
            lets[nlet++].v = vnum(0);
    const char *body = p->p;
    int rows = 1, cols = 1;
    if (kind == L_MAKE) {
        int e = 0;
        rows = whole(as_num(given[0], &e));
        cols = whole(as_num(given[1], &e));
        if (e) goto bad_names;
    } else
        shape_of(given[kind == L_REDUCE || kind == L_SCAN ? 1 : 0], &rows, &cols);
    if (rows < 1 || cols < 1 || rows > MAXR || cols > MAXC || rows * cols > 2000) goto bad_names;
    for (int k = 1; kind == L_MAP && k < ngiven; k++) {
        int h, w;
        shape_of(given[k], &h, &w);
        if (h != rows || w != cols) goto bad_names;
    }
    int outr = kind == L_BYCOL || kind == L_REDUCE ? 1 : rows, outc = kind == L_BYROW || kind == L_REDUCE ? 1 : cols;
    int steps = kind == L_BYROW ? rows : kind == L_BYCOL ? cols : rows * cols;
    Val *out = malloc((kind == L_REDUCE ? 1 : steps) * sizeof *out);
    if (!out) goto bad_names;
    Val sum = kind == L_REDUCE || kind == L_SCAN ? to_scalar(given[0]) : vnum(0);
    for (int s = 0; s < steps; s++) {
        int sp = rng_sp, held = arr_row;
        let_floor = arr_row;
        int r = s / cols, c = s % cols;
        if (kind == L_MAKE) {
            lets[kept].v = vnum(r + 1);
            lets[kept + 1].v = vnum(c + 1);
        } else if (kind == L_BYROW || kind == L_BYCOL) { /* one line of the range at a time */
            Val whole_of = given[0];
            if (whole_of.t == V_RANGE) {
                Rng g = rng_stack[(int)whole_of.n];
                if (kind == L_BYROW)
                    g.r1 = g.r2 = g.r1 + s;
                else
                    g.c1 = g.c2 = g.c1 + s;
                if (rng_sp >= 64) rng_sp = 0;
                rng_stack[rng_sp] = g;
                whole_of.n = rng_sp++;
            }
            lets[kept].v = whole_of;
        } else
            for (int k = 0; k < (kind == L_MAP ? ngiven : 1); k++) {
                Val v = given[kind == L_MAP ? k : 1];
                if (v.t == V_RANGE) {
                    Rng g = rng_stack[(int)v.n];
                    v = at_of(&g, r, c);
                }
                if (kind == L_MAP)
                    lets[kept + k].v = v;
                else
                    lets[kept].v = sum, lets[kept + 1].v = v;
            }
        p->p = body;
        Val v = to_scalar(parse_cmp(p));
        rng_sp = sp;
        arr_row = held;
        if (p->err) break;
        sum = v;
        if (kind != L_REDUCE) out[s] = v;
    }
    nlet = kept;
    let_floor = floor;
    skip_ws(p);
    if (p->err || *p->p != ')') { /* the LAMBDA closes */
        free(out);
        goto bad;
    }
    p->p++;
    skip_ws(p);
    if (*p->p != ')') { /* and so does the function around it */
        free(out);
        goto bad;
    }
    p->p++;
    if (after) p->p = after;
    Val res;
    if (kind == L_REDUCE)
        res = sum;
    else if (!list_fits(outr, outc))
        res = verr("#VALUE!");
    else {
        for (int s = 0; s < steps; s++)
            if (out[s].t == V_ERR)
                list_err(s / outc, s % outc, out[s].s);
            else
                list_put(s / outc, s % outc, out[s].n, out[s].t == V_STR ? out[s].s : NULL);
        res = list_done(outr, outc);
    }
    free(out);
    return res;
bad_names:
    nlet = kept;
    let_floor = floor;
bad:
    if (after) p->p = after; /* not left pointing into the text made above */
    p->err = 1;
    return verr("#VALUE!");
}

static int cmp_vals(Val a, Val b);

typedef struct {
    Val key;
    double sum, least, most, product;
    int numbers, filled;
} Group;

static int group_order(const void *a, const void *b)
{
    return cmp_vals(((const Group *)a)->key, ((const Group *)b)->key);
}

/* an argument that may be left out, as between two commas */
static void optional_number(Parser *p, int *to, int *e)
{
    skip_ws(p);
    if (*p->p == ',' || *p->p == ';' || *p->p == ')') return;
    Val v = parse_cmp(p);
    if (v.t != V_EMPTY) *to = whole(as_num(v, e));
}

/* the summing GROUPBY and PIVOTBY are given by name alone; -1 when it isn't one of them */
static int bare_summing(Parser *p)
{
    static const char *const how[] = {"SUM", "AVERAGE", "COUNT", "COUNTA", "MAX", "MIN", "PRODUCT", "PERCENTOF"};
    skip_ws(p);
    for (int i = 0; i < 8; i++) {
        size_t len = strlen(how[i]);
        const char *end = p->p + len;
        if (strncasecmp(p->p, how[i], len)) continue;
        while (*end == ' ')
            end++;
        if (*end == ',' || *end == ';' || *end == ')') {
            p->p = end;
            return i;
        }
    }
    return -1;
}

typedef struct {
    int filled, numbers;
    double sum, least, most, product;
} Sums;

static double summed(const Sums *q, int kind, double whole_sum)
{
    return kind == 0   ? q->sum
           : kind == 1 ? (q->numbers ? q->sum / q->numbers : 0)
           : kind == 2 ? q->numbers
           : kind == 3 ? q->filled
           : kind == 4 ? q->most
           : kind == 5 ? q->least
           : kind == 6 ? q->product
                       : (whole_sum ? q->sum / whole_sum : 0);
}

static void sums_add(Sums *s, Val x)
{
    if (x.t != V_EMPTY) s->filled++;
    if (x.t != V_NUM) return;
    s->least = s->numbers ? fmin(s->least, x.n) : x.n;
    s->most = s->numbers ? fmax(s->most, x.n) : x.n;
    s->product = s->numbers ? s->product * x.n : x.n;
    s->sum += x.n;
    s->numbers++;
}

static int val_order(const void *a, const void *b)
{
    return cmp_vals(*(const Val *)a, *(const Val *)b);
}

/* PIVOTBY(down, across, values, SUM, [headers], [row totals], [row order], [column totals]): a table with a row for
   each word of the first column, a column for each of the second, and what they sum to where they cross. */
static __attribute__((noinline)) Val parse_pivotby(Parser *p)
{
    Val from[3];
    for (int k = 0; k < 3; k++) {
        from[k] = parse_cmp(p);
        if (p->err || from[k].t != V_RANGE || !sep(p)) goto bad;
    }
    int kind = bare_summing(p);
    if (kind < 0) goto bad;
    int opt[4] = {-1, 1, 1, 1}, e = 0; /* headers, row totals, row order (only as it is), column totals */
    for (int k = 0; k < 4; k++) {
        skip_ws(p);
        if (!sep(p)) break;
        optional_number(p, &opt[k], &e);
        if (p->err) goto bad;
    }
    skip_ws(p);
    if (p->err || e || *p->p != ')' || opt[2] != 1) goto bad;
    p->p++;
    Rng d = rng_stack[(int)from[0].n], c = rng_stack[(int)from[1].n], v = rng_stack[(int)from[2].n];
    int rows = d.r2 - d.r1 + 1;
    if (d.c1 != d.c2 || c.c1 != c.c2 || v.c1 != v.c2 || rows != c.r2 - c.r1 + 1 || rows != v.r2 - v.r1 + 1)
        return verr("#VALUE!");
    int first = opt[0] > 0 || (opt[0] < 0 && rows > 1 && at_of(&v, 0, 0).t == V_STR && at_of(&v, 1, 0).t == V_NUM);
    enum { DOWN = 100, ACROSS = 40 };
    Val *key = calloc(DOWN + ACROSS, sizeof *key);
    Sums *t = calloc((DOWN + 1) * (ACROSS + 1), sizeof *t); /* the last row and column are the totals */
    Val res = verr("#NUM!");
    int nd = 0, na = 0;
    if (!key || !t) goto done;
    Val *down = key, *across = key + DOWN;
    for (int pass = 0; pass < 2; pass++) { /* first the words, put in order; then the figures */
        for (int r = first; r < rows; r++) {
            Val kd = at_of(&d, r, 0), ka = at_of(&c, r, 0), x = at_of(&v, r, 0);
            if (kd.t == V_EMPTY && ka.t == V_EMPTY && x.t == V_EMPTY) continue;
            if (kd.t == V_ERR || ka.t == V_ERR || x.t == V_ERR) {
                res = kd.t == V_ERR ? kd : ka.t == V_ERR ? ka : x;
                goto done;
            }
            int i = 0, j = 0;
            while (i < nd && cmp_vals(down[i], kd))
                i++;
            while (j < na && cmp_vals(across[j], ka))
                j++;
            if (!pass) {
                if ((i == nd && nd == DOWN) || (j == na && na == ACROSS)) goto done;
                if (i == nd) down[nd++] = kd;
                if (j == na) across[na++] = ka;
                continue;
            }
            sums_add(&t[i * (ACROSS + 1) + j], x);
            sums_add(&t[i * (ACROSS + 1) + ACROSS], x);
            sums_add(&t[DOWN * (ACROSS + 1) + j], x);
            sums_add(&t[DOWN * (ACROSS + 1) + ACROSS], x);
        }
        if (!pass) {
            qsort(down, nd, sizeof *down, val_order);
            qsort(across, na, sizeof *across, val_order);
        }
    }
    int high = 1 + nd + (opt[1] != 0), wide = 1 + na + (opt[3] != 0);
    res = verr("#VALUE!");
    if (!nd || !list_fits(high, wide)) goto done;
    double all = t[DOWN * (ACROSS + 1) + ACROSS].sum;
    for (int r = 0; r < high; r++) {
        int i = r == 0 ? -1 : r - 1 < nd ? r - 1 : DOWN;
        for (int k = 0; k < wide; k++) {
            int j = k == 0 ? -1 : k - 1 < na ? k - 1 : ACROSS;
            const Val *word = i < 0 && j >= 0 && j < ACROSS ? &across[j]
                              : j < 0 && i >= 0 && i < DOWN ? &down[i]
                                                            : NULL;
            if (word)
                list_put(r, k, word->n, word->t == V_STR ? word->s : NULL);
            else if (i < 0 || j < 0)
                list_put(r, k, 0, i == DOWN || j == ACROSS ? "Total" : "");
            else {
                const Sums *q = &t[i * (ACROSS + 1) + j];
                list_put(r, k, summed(q, kind, all), q->filled ? NULL : "");
            }
        }
    }
    res = list_done(high, wide);
done:
    free(key);
    free(t);
    return res;
bad:
    p->err = 1;
    return verr("#VALUE!");
}

/* GROUPBY(categories, values, SUM, [headers], [totals]): a row for each category, then one for the lot. One column of
   each, and the summing named bare. */
static __attribute__((noinline)) Val parse_groupby(Parser *p)
{
    Val keys = parse_cmp(p);
    if (p->err || keys.t != V_RANGE || !sep(p)) goto bad;
    Val values = parse_cmp(p);
    if (p->err || values.t != V_RANGE || !sep(p)) goto bad;
    int kind = bare_summing(p);
    if (kind < 0) goto bad;
    int headers = -1, totals = 1, e = 0;
    skip_ws(p);
    if (sep(p)) {
        optional_number(p, &headers, &e);
        skip_ws(p);
        if (sep(p)) optional_number(p, &totals, &e);
        skip_ws(p);
    }
    if (p->err || e || *p->p != ')') goto bad;
    p->p++;
    Rng k = rng_stack[(int)keys.n], v = rng_stack[(int)values.n];
    int rows = k.r2 - k.r1 + 1;
    if (k.c1 != k.c2 || v.c1 != v.c2 || rows != v.r2 - v.r1 + 1) return verr("#VALUE!");
    /* a word over numbers is a heading */
    int first = headers > 0 || (headers < 0 && rows > 1 && at_of(&v, 0, 0).t == V_STR && at_of(&v, 1, 0).t == V_NUM);
    enum { MOST = 500 };
    Group *g = calloc(MOST + 1, sizeof *g);
    if (!g) return verr("#NUM!");
    int ng = 0;
    Group *all = &g[MOST];
    for (int r = first; r < rows; r++) {
        Val key = at_of(&k, r, 0), x = at_of(&v, r, 0);
        if (key.t == V_EMPTY && x.t == V_EMPTY) continue;
        if (key.t == V_ERR || x.t == V_ERR) {
            free(g);
            return key.t == V_ERR ? key : x;
        }
        int i = 0;
        while (i < ng && cmp_vals(g[i].key, key))
            i++;
        if (i == ng) {
            if (ng == MOST) {
                free(g);
                return verr("#NUM!");
            }
            g[ng++].key = key;
        }
        for (Group *into = &g[i];; into = all) {
            if (x.t != V_EMPTY) into->filled++;
            if (x.t == V_NUM) {
                into->least = into->numbers ? fmin(into->least, x.n) : x.n;
                into->most = into->numbers ? fmax(into->most, x.n) : x.n;
                into->product = into->numbers ? into->product * x.n : x.n;
                into->sum += x.n;
                into->numbers++;
            }
            if (into == all) break;
        }
    }
    qsort(g, ng, sizeof *g, group_order);
    if (totals && ng) {
        all->key = vstr("Total");
        g[ng] = *all;
    }
    int out = ng + (totals && ng ? 1 : 0);
    Val res;
    if (!out || !list_fits(out, 2))
        res = verr("#VALUE!");
    else {
        for (int i = 0; i < out; i++) {
            const Group *q = &g[i];
            Sums t = {q->filled, q->numbers, q->sum, q->least, q->most, q->product};
            double n = summed(&t, kind, all->sum);
            list_put(i, 0, q->key.n, q->key.t == V_STR ? q->key.s : NULL);
            list_put(i, 1, n, NULL);
        }
        res = list_done(out, 2);
    }
    free(g);
    return res;
bad:
    p->err = 1;
    return verr("#VALUE!");
}

/* the cells that A:C or 2:5 stands for on a sheet; 0 if s is neither */
static int whole_range(Parser *p, const char *s, Sheet *target, Val *out)
{
    const char *end;
    int from, to, money[2];
    int kind = whole_ref(s, &end, &from, &to, money);
    if (!kind) return 0;
    p->p = end;
    if (from > to) {
        int t = from;
        from = to;
        to = t;
    }
    int last = kind == 1 ? MAXC - 1 : MAXR - 1;
    if (!target || from > last) {
        *out = verr("#REF!");
        return 1;
    }
    if (to > last) to = last;
    int si = 0;
    for (int i = 0; i < B.n; i++)
        if (B.s[i] == target) si = i;
    *out = kind == 1 ? range_val(si, 0, from, MAXR - 1, to) : range_val(si, from, 0, to, MAXC - 1);
    return 1;
}

static Val parse_primary_inner(Parser *p)
{
    skip_ws(p);
    const char *s = p->p;
    if (*s == '{') return parse_array(p);
    if (*s == '(') {
        p->p++;
        Val v = parse_cmp(p);
        skip_ws(p);
        if (*p->p == ')')
            p->p++;
        else
            p->err = 1;
        return v;
    }
    if (*s == '"') {
        char buf[256];
        int n = 0;
        s++;
        while (*s) {
            if (*s == '"') {
                if (s[1] == '"') {
                    if (n < 255) buf[n++] = '"';
                    s += 2;
                    continue;
                }
                break;
            }
            if (n < 255) buf[n++] = *s;
            s++;
        }
        buf[n] = 0;
        if (*s == '"')
            s++;
        else
            p->err = 1;
        p->p = s;
        return vstr(buf);
    }
    if (isdigit((unsigned char)*s)) {
        Val v;
        if (whole_range(p, s, p->sh, &v)) return v;
    }
    if (isdigit((unsigned char)*s) || (*s == '.' && isdigit((unsigned char)s[1]))) {
        char *e;
        double d = strtod(s, &e);
        p->p = e;
        return vnum(d);
    }
    if (*s == '#') { /* error literal */
        const char *e = s + 1;
        while (isalpha((unsigned char)*e) || *e == '!' || *e == '/' || *e == '?' || *e == '0')
            e++;
        char b[16];
        int n = e - s;
        if (n > 15) n = 15;
        memcpy(b, s, n);
        b[n] = 0;
        p->p = e;
        return verr(b);
    }
    if (is_ident_start(*s)) {
        Sheet *target = p->sh;
        const char *q = s;
        /* optional sheet prefix */
        if (*q == '\'') {
            const char *e = strchr(q + 1, '\'');
            if (e && e[1] == '!') {
                target = find_sheet(q + 1, e - q - 1);
                if (!target) {
                    p->p = e + 2; /* skip */
                    target = NULL;
                }
                q = e + 2;
            }
        } else {
            const char *e = q;
            while (isalnum((unsigned char)*e) || *e == '_' || *e == '.')
                e++;
            if (*e == '!' && e > q) {
                target = find_sheet(q, e - q);
                q = e + 1;
                if (!target) target = NULL;
            }
        }
        Val whole;
        if (whole_range(p, q, target, &whole)) return whole;
        /* identifier */
        const char *e = q;
        while (isalnum((unsigned char)*e) || *e == '_' || *e == '.' || *e == '$')
            e++;
        char id[64];
        int n = e - q;
        if (n > 63) n = 63;
        memcpy(id, q, n);
        id[n] = 0;
        if (*e == '(') { /* function */
            p->p = e + 1;
            if (!strcasecmp(id, "LET")) return parse_let(p);
            if (!strcasecmp(id, "GROUPBY")) return parse_groupby(p);
            if (!strcasecmp(id, "PIVOTBY")) return parse_pivotby(p);
            if (!strcasecmp(id, "MAP") || !strcasecmp(id, "REDUCE") || !strcasecmp(id, "SCAN") ||
                !strcasecmp(id, "BYROW") || !strcasecmp(id, "BYCOL") || !strcasecmp(id, "MAKEARRAY"))
                return parse_lambda_call(p, id);
            return parse_args_call(p, id);
        }
        for (int k = nlet - 1; k >= let_base && *e != ':' && target == p->sh; k--)
            if (!strcasecmp(lets[k].name, id)) {
                p->p = e;
                return lets[k].v;
            }
        int r1, c1;
        if (ref_parse(id, &r1, &c1) == 0) {
            if (*e == ':') {
                const char *f = e + 1, *g = f;
                while (isalnum((unsigned char)*g) || *g == '$')
                    g++;
                char id2[32];
                int m = g - f;
                if (m > 31) m = 31;
                memcpy(id2, f, m);
                id2[m] = 0;
                int r2, c2;
                if (ref_parse(id2, &r2, &c2) == 0) {
                    p->p = g;
                    if (!target) return verr("#REF!");
                    int si = 0;
                    for (int i = 0; i < B.n; i++)
                        if (B.s[i] == target) si = i;
                    return range_val(si, r1, c1, r2, c2);
                }
            }
            p->p = e;
            if (!target) return verr("#REF!");
            int si = 0;
            for (int i = 0; i < B.n; i++)
                if (B.s[i] == target) si = i;
            return range_val(si, r1, c1, r1, c1);
        }
        if (!strcasecmp(id, "TRUE")) {
            p->p = e;
            return vbool(1);
        }
        if (!strcasecmp(id, "FALSE")) {
            p->p = e;
            return vbool(0);
        }
        p->p = e;
        int k = target == p->sh ? name_find(id) : -1;
        if (k >= 0 && B.names[k].sheet < B.n) {
            const Name *nm = &B.names[k];
            return range_val(nm->sheet, nm->r1, nm->c1, nm->r2, nm->c2);
        }
        return verr("#NAME?");
    }
    p->err = 1;
    return verr("#ERROR!");
}

static Val parse_primary(Parser *p)
{
    if (++p->depth > 64) {
        p->depth--;
        p->err = 1;
        return verr("#ERROR!");
    }
    Val v = parse_primary_inner(p);
    p->depth--;
    return v;
}

static Val parse_postfix(Parser *p)
{
    Val v = parse_primary(p);
    for (;;) {
        skip_ws(p);
        if (*p->p == '%') {
            p->p++;
            int e = 0;
            double d = as_num(v, &e);
            v = e ? verr("#VALUE!") : vnum(d / 100);
        } else
            break;
    }
    return v;
}

static int cmp_vals(Val a, Val b);

/* one operator on two single values: a character for arithmetic and '&', 1..6 for the comparisons */
static Val op_one(int op, Val a, Val b)
{
    if (a.t == V_ERR) return a;
    if (b.t == V_ERR) return b;
    if (op == '&') {
        char t1[256], t2[256], o[256];
        val_text(&a, 0, t1, sizeof t1);
        val_text(&b, 0, t2, sizeof t2);
        snprintf(o, sizeof o, "%s%s", t1, t2);
        return vstr(o);
    }
    if (op >= 1 && op <= 6) {
        int c = cmp_vals(a, b);
        return vbool(op == 1   ? c != 0
                     : op == 2 ? c <= 0
                     : op == 3 ? c >= 0
                     : op == 4 ? c < 0
                     : op == 5 ? c > 0
                               : c == 0);
    }
    int e = 0;
    double x = as_num(a, &e), y = as_num(b, &e);
    if (e) return verr("#VALUE!");
    if (op == '/' && y == 0) return verr("#DIV/0!");
    double r = op == '+' ? x + y : op == '-' ? x - y : op == '*' ? x * y : op == '/' ? x / y : pow(x, y);
    return isnan(r) || isinf(r) ? verr("#NUM!") : vnum(r);
}

/* room for a list of this shape, after the ones the formula already holds; cells are filled by list_put */
static int list_fits(int rows, int cols)
{
    if (!arrays) arrays = calloc(1, sizeof *arrays);
    return arrays && rows > 0 && cols > 0 && cols <= MAXC && arr_row + rows <= MAXR;
}

static void list_put(int r, int c, double v, const char *text)
{
    Cell *o = sheet_cell(arrays, arr_row + r, c, 1);
    if (!o) return;
    free(o->text);
    o->text = text ? strdup(text) : NULL;
    o->type = text ? V_STR : V_NUM;
    o->num = v;
}

static void list_err(int r, int c, const char *what)
{
    list_put(r, c, 0, what);
    Cell *o = sheet_cell(arrays, arr_row + r, c, 0);
    if (o) o->type = V_ERR;
}

static Val list_done(int rows, int cols)
{
    if (rng_sp >= 64) rng_sp = 0;
    list_made = 1;
    rng_stack[rng_sp] = (Rng){ARRAY_SHEET, arr_row, 0, arr_row + rows - 1, cols - 1};
    arr_row += rows;
    Val v;
    memset(&v, 0, sizeof v);
    v.t = V_RANGE;
    v.n = rng_sp++;
    return v;
}

static const Rng *sorting; /* the range SORT is ordering, and by which of its columns */
static int sort_col, sort_down;

static Val at_of(const Rng *g, int r, int c)
{
    return cell_val_in(sheet_at(g->sheet), g->r1 + r, g->c1 + c);
}

static int row_order(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    int c = cmp_vals(at_of(sorting, x, sort_col), at_of(sorting, y, sort_col));
    return c ? (sort_down ? -c : c) : x - y; /* equal rows keep their order */
}

static int rows_alike(const Rng *g, int x, int y, int cols)
{
    for (int c = 0; c < cols; c++) {
        Val a = at_of(g, x, c), b = at_of(g, y, c);
        if (a.t != b.t || cmp_vals(a, b)) return 0;
    }
    return 1;
}

/* FILTER, SORT and UNIQUE: each picks rows of a range, which are then copied out as a list */
static Val pick_rows(const char *name, Val *a, int n, int *keep)
{
    if (n < 1) return verr("#N/A");
    if (a[0].t != V_RANGE) return verr("#VALUE!");
    Rng g = rng_stack[(int)a[0].n];
    int rows = g.r2 - g.r1 + 1, cols = g.c2 - g.c1 + 1, found = 0, e = 0;
    if (rows > MAXR) return verr("#VALUE!");
    if (!strcasecmp(name, "FILTER")) {
        if (n < 2 || a[1].t != V_RANGE) return verr("#VALUE!");
        Rng in = rng_stack[(int)a[1].n];
        if (in.r2 - in.r1 + 1 != rows) return verr("#VALUE!");
        for (int r = 0; r < rows; r++) {
            Val v = at_of(&in, r, 0);
            if (v.t == V_ERR) return v;
            if (v.t != V_EMPTY && v.t != V_STR && v.n != 0) keep[found++] = r;
        }
        if (!found) return n > 2 ? to_scalar(a[2]) : verr("#N/A");
    } else if (!strcasecmp(name, "SORT")) {
        sort_col = n > 1 ? whole(as_num(a[1], &e)) - 1 : 0;
        sort_down = n > 2 && as_num(a[2], &e) < 0;
        if (e || sort_col < 0 || sort_col >= cols) return verr("#VALUE!");
        for (int r = 0; r < rows; r++) { /* work the cells out first: one may sort something itself */
            at_of(&g, r, sort_col);
            keep[found++] = r;
        }
        sort_col = n > 1 ? whole(as_num(a[1], &e)) - 1 : 0;
        sort_down = n > 2 && as_num(a[2], &e) < 0;
        sorting = &g;
        qsort(keep, found, sizeof *keep, row_order);
    } else
        for (int r = 0; r < rows; r++) {
            int seen = 0;
            for (int k = 0; k < found && !seen; k++)
                seen = rows_alike(&g, keep[k], r, cols);
            if (!seen) keep[found++] = r;
        }
    if (!list_fits(found, cols)) return verr("#VALUE!");
    for (int r = 0; r < found; r++)
        for (int c = 0; c < cols; c++) {
            Val v = at_of(&g, keep[r], c);
            list_put(r, c, v.n, v.t == V_STR ? v.s : NULL);
        }
    return list_done(found, cols);
}

static Val fn_rows(const char *name, Val *a, int n)
{
    int *keep = malloc(MAXR * sizeof *keep); /* its own, as a cell being read may filter or sort too */
    if (!keep) return verr("#VALUE!");
    Val v = pick_rows(name, a, n, keep);
    free(keep);
    return v;
}

/* IFERROR over a block: each cell that is an error gives way to the other value */
static Val if_error(Val from, Val other)
{
    int rows, cols;
    shape_of(from, &rows, &cols);
    Val spare = to_scalar(other);
    if (!list_fits(rows, cols)) return verr("#VALUE!");
    Rng g = rng_stack[(int)from.n];
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < cols; c++) {
            Val v = at_of(&g, r, c);
            if (v.t == V_ERR) v = spare;
            if (v.t == V_ERR)
                list_err(r, c, v.s);
            else
                list_put(r, c, v.n, v.t == V_STR ? v.s : NULL);
        }
    return list_done(rows, cols);
}

/* copy one cell of a range or single value into the list being built */
static void list_copy(int r, int c, Val from, int fr, int fc)
{
    if (from.t == V_RANGE) {
        Rng g = rng_stack[(int)from.n];
        from = at_of(&g, fr, fc);
    }
    if (from.t == V_ERR)
        list_err(r, c, from.s);
    else
        list_put(r, c, from.n, from.t == V_STR ? from.s : NULL);
}

static void shape_of(Val v, int *rows, int *cols)
{
    const Rng *g = v.t == V_RANGE ? &rng_stack[(int)v.n] : NULL;
    *rows = g ? g->r2 - g->r1 + 1 : 1;
    *cols = g ? g->c2 - g->c1 + 1 : 1;
}

/* TAKE, DROP, CHOOSECOLS, CHOOSEROWS, HSTACK and VSTACK: parts of lists, or lists joined */
static Val fn_shape(const char *name, Val *a, int n)
{
    int rows, cols, e = 0;
    if (n < 1) return verr("#N/A");
    shape_of(a[0], &rows, &cols);
    if (!strcasecmp(name, "HSTACK") || !strcasecmp(name, "VSTACK")) {
        int down = !strcasecmp(name, "VSTACK"), along = 0, across = 0;
        for (int k = 0; k < n; k++) {
            int h, w;
            shape_of(a[k], &h, &w);
            along += down ? h : w;
            /* Excel pads a shorter part with #N/A cells, which a list here cannot hold: better to fail outright */
            if (k && (down ? w : h) != across) return verr("#N/A");
            across = down ? w : h;
        }
        if (!list_fits(down ? along : across, down ? across : along)) return verr("#VALUE!");
        for (int k = 0, at = 0; k < n; k++) {
            int h, w;
            shape_of(a[k], &h, &w);
            for (int x = 0; x < (down ? h : w); x++, at++)
                for (int y = 0; y < across; y++) {
                    int r = down ? at : y, c = down ? y : at;
                    list_copy(r, c, a[k], down ? x : y, down ? y : x);
                }
        }
        return list_done(down ? along : across, down ? across : along);
    }
    if (!strcasecmp(name, "ARRAYTOTEXT") || !strcasecmp(name, "VALUETOTEXT")) {
        int strict = n > 1 && whole(as_num(a[1], &e)) == 1;
        if (e) return verr("#VALUE!");
        char out[256];
        int len = 0, one = a[0].t != V_RANGE || !strcasecmp(name, "VALUETOTEXT");
        if (strict && !one) out[len++] = '{';
        out[len] = 0;
        for (int r = 0; r < rows && len < 250; r++)
            for (int c = 0; c < cols && len < 250; c++) {
                Val v = a[0];
                if (v.t == V_RANGE) {
                    Rng g = rng_stack[(int)v.n];
                    v = at_of(&g, r, c);
                }
                char t[40];
                const char *show = v.s;
                if (v.t == V_NUM) snprintf(t, sizeof t, "%.15g", v.n), show = t;
                if (v.t == V_BOOL) show = v.n ? "TRUE" : "FALSE";
                if (v.t == V_EMPTY) show = "";
                const char *mark = strict && v.t == V_STR ? "\"" : "";
                const char *between = !(r || c) ? "" : !strict ? ", " : c ? "," : ";";
                len += snprintf(out + len, sizeof out - len, "%s%s%s%s", between, mark, show, mark);
            }
        if (strict && !one && len < 255) out[len++] = '}', out[len] = 0;
        return vstr(out);
    }
    if (n < 2) return verr("#N/A");
    if (!strcasecmp(name, "WRAPROWS") || !strcasecmp(name, "WRAPCOLS")) { /* a line folded into a block */
        int down = !strcasecmp(name, "WRAPCOLS"), count = rows * cols;
        int wide = whole(as_num(a[1], &e));
        if (e || (rows != 1 && cols != 1) || wide < 1 || wide > MAXR) return verr("#VALUE!");
        int lines = (count + wide - 1) / wide, h = down ? wide : lines, w = down ? lines : wide;
        if (!list_fits(h, w)) return verr("#VALUE!");
        for (int k = 0; k < lines * wide; k++) {
            int r = down ? k % wide : k / wide, c = down ? k / wide : k % wide;
            if (k < count)
                list_copy(r, c, a[0], rows == 1 ? 0 : k, rows == 1 ? k : 0);
            else if (n > 2)
                list_copy(r, c, a[2], 0, 0);
            else
                list_err(r, c, "#N/A");
        }
        return list_done(h, w);
    }
    if (!strcasecmp(name, "EXPAND")) { /* made bigger, the new cells padded */
        int h = a[1].t == V_EMPTY ? rows : whole(as_num(a[1], &e));
        int w = n < 3 || a[2].t == V_EMPTY ? cols : whole(as_num(a[2], &e));
        if (e || h < rows || w < cols || h > MAXR || w > MAXC || !list_fits(h, w)) return verr("#VALUE!");
        for (int r = 0; r < h; r++)
            for (int c = 0; c < w; c++)
                if (r < rows && c < cols)
                    list_copy(r, c, a[0], r, c);
                else if (n > 3)
                    list_copy(r, c, a[3], 0, 0);
                else
                    list_err(r, c, "#N/A");
        return list_done(h, w);
    }
    if (!strcasecmp(name, "CHOOSECOLS") || !strcasecmp(name, "CHOOSEROWS")) {
        int bycol = !strcasecmp(name, "CHOOSECOLS"), of = bycol ? cols : rows, pick[16];
        for (int k = 1; k < n; k++) {
            int want = whole(as_num(a[k], &e));
            if (want < 0) want += of + 1; /* counting back from the end */
            if (e || want < 1 || want > of) return verr("#VALUE!");
            pick[k - 1] = want - 1;
        }
        int h = bycol ? rows : n - 1, w = bycol ? n - 1 : cols;
        if (!list_fits(h, w)) return verr("#VALUE!");
        for (int r = 0; r < h; r++)
            for (int c = 0; c < w; c++)
                list_copy(r, c, a[0], bycol ? r : pick[r], bycol ? pick[c] : c);
        return list_done(h, w);
    }
    /* TAKE keeps so many from the start, or the end if negative; DROP leaves them out */
    int take = !strcasecmp(name, "TAKE"), from[2] = {0, 0}, len[2] = {rows, cols};
    for (int k = 1; k < n && k < 3; k++) {
        if (a[k].t == V_EMPTY) continue;
        int want = whole(as_num(a[k], &e)), of = len[k - 1], by = want < 0 ? -want : want;
        if (e) return verr("#VALUE!");
        if (by > of) by = of;
        len[k - 1] = take ? by : of - by;
        from[k - 1] = take ? (want < 0 ? of - by : 0) : (want > 0 ? by : 0);
    }
    if (!list_fits(len[0], len[1])) return verr("#VALUE!");
    for (int r = 0; r < len[0]; r++)
        for (int c = 0; c < len[1]; c++)
            list_copy(r, c, a[0], from[0] + r, from[1] + c);
    return list_done(len[0], len[1]);
}

/* REGEXTEST, REGEXEXTRACT and REGEXREPLACE */
static Val fn_regex(const char *name, Val *a, int n)
{
    int test = !strcasecmp(name, "REGEXTEST"), swap = !strcasecmp(name, "REGEXREPLACE");
    if (n < (swap ? 3 : 2)) return verr("#N/A");
    Val v[5];
    for (int k = 0; k < 5; k++) {
        v[k] = k < n ? to_scalar(a[k]) : vstr("");
        if (v[k].t == V_ERR) return v[k];
    }
    char text[256], pattern[256], with[256];
    val_text(&v[0], 0, text, sizeof text);
    val_text(&v[1], 0, pattern, sizeof pattern);
    val_text(&v[2], 0, with, sizeof with);
    int nocase_at = test ? 2 : swap ? 4 : 3;
    Rex *r = rex_new(pattern, v[nocase_at].n != 0);
    if (!r) return verr("#VALUE!");
    int at[REX_GROUPS * 2], got = rex_find(r, text, 0, at);
    Val out = verr("#VALUE!");
    if (got < 0) {
        /* too slow to finish */
    } else if (test)
        out = vbool(got);
    else if (swap) {
        /* occurrence: 0 every one, 2 the second, -1 the last */
        int which = (int)fmax(-1000, fmin(1000, v[3].n)), total = 0, len = (int)strlen(text);
        if (which < 0) {
            for (int from = 0, m[REX_GROUPS * 2]; from <= len && rex_find(r, text, from, m) == 1; total++)
                from = m[1] > m[0] ? m[1] : m[1] + 1;
            which = total + which + 1;
            if (which < 1) which = -1; /* there aren't that many */
        }
        char o[256];
        size_t used = 0;
        int done = 0, nth = 0;
#define KEEP(s, k)                                                                                                     \
    for (int q_ = 0; q_ < (k) && used < sizeof o - 1; q_++)                                                            \
    o[used++] = (s)[q_]
        for (int from = 0; got == 1 && from <= len;) {
            if (!which || ++nth == which) {
                KEEP(text + done, at[0] - done);
                for (const char *p = with; *p; p++) {
                    int brace = p[0] == '$' && p[1] == '{' && p[2] >= '0' && p[2] <= '9' && p[3] == '}';
                    if (brace || (p[0] == '$' && p[1] >= '0' && p[1] <= '9')) {
                        int g = p[1 + brace] - '0';
                        if (at[g * 2] >= 0 && at[g * 2 + 1] >= at[g * 2])
                            KEEP(text + at[g * 2], at[g * 2 + 1] - at[g * 2]);
                        p += brace ? 3 : 1;
                    } else if (p[0] == '$' && p[1] == '$')
                        KEEP(p, 1), p++;
                    else
                        KEEP(p, 1);
                }
                done = at[1];
            }
            from = at[1] > at[0] ? at[1] : at[1] + 1;
            if (from > len) break;
            got = rex_find(r, text, from, at);
        }
        KEEP(text + done, (int)strlen(text + done));
#undef KEEP
        o[used] = 0;
        if (got >= 0) out = vstr(o);
    } else if (!got)
        out = verr("#N/A");
    else {
        int mode = (int)fmax(-1, fmin(3, v[2].n)), len = (int)strlen(text), groups = rex_groups(r);
        char piece[256];
        if (mode == 0) {
            snprintf(piece, sizeof piece, "%.*s", at[1] - at[0], text + at[0]);
            out = vstr(piece);
        } else if (mode == 1 || mode == 2) { /* every match, or the brackets of the first */
            int count = 0, m[REX_GROUPS * 2];
            if (mode == 1)
                for (int from = 0; from <= len && rex_find(r, text, from, m) == 1; count++)
                    from = m[1] > m[0] ? m[1] : m[1] + 1;
            else
                count = groups;
            int rows = mode == 1 ? count : 1, cols = mode == 1 ? 1 : count;
            if (count && list_fits(rows, cols)) {
                for (int k = 0, from = 0; k < count; k++) {
                    int b = -1, e = -1;
                    if (mode == 2)
                        b = at[(k + 1) * 2], e = at[(k + 1) * 2 + 1];
                    else if (rex_find(r, text, from, m) == 1) {
                        b = m[0], e = m[1];
                        from = m[1] > m[0] ? m[1] : m[1] + 1;
                    }
                    snprintf(piece, sizeof piece, "%.*s", b >= 0 && e >= b ? e - b : 0, b >= 0 ? text + b : "");
                    list_put(mode == 1 ? k : 0, mode == 1 ? 0 : k, 0, piece);
                }
                out = list_done(rows, cols);
            }
        }
    }
    rex_free(r);
    return out;
}

/* TOCOL, TOROW, TEXTSPLIT, SORTBY and FREQUENCY */
static Val fn_spread(const char *name, Val *a, int n)
{
    int rows, cols, e = 0;
    if (n < 1) return verr("#N/A");
    shape_of(a[0], &rows, &cols);
    if (!strcasecmp(name, "TOCOL") || !strcasecmp(name, "TOROW")) {
        int row = !strcasecmp(name, "TOROW"), all = rows * cols;
        if (!list_fits(row ? 1 : all, row ? all : 1)) return verr("#VALUE!");
        for (int k = 0; k < all; k++)
            list_copy(row ? 0 : k, row ? k : 0, a[0], k / cols, k % cols);
        return list_done(row ? 1 : all, row ? all : 1);
    }
    if (n < 2) return verr("#N/A");
    if (!strcasecmp(name, "TEXTSPLIT")) { /* across at one mark, and down at a second if there is one */
        Val text = to_scalar(a[0]), across = to_scalar(a[1]), down = n > 2 ? to_scalar(a[2]) : vstr("");
        if (text.t == V_ERR) return text;
        char s[256], by[256], then[256];
        val_text(&text, 0, s, sizeof s);
        val_text(&across, 0, by, sizeof by);
        val_text(&down, 0, then, sizeof then);
        if (!by[0] && !then[0]) return verr("#VALUE!");
        int h = 1, w = 1, at = 1;
        for (const char *p = s; *p;) {
            if (then[0] && !strncmp(p, then, strlen(then))) {
                h++, at = 1, p += strlen(then);
            } else if (by[0] && !strncmp(p, by, strlen(by))) {
                if (++at > w) w = at;
                p += strlen(by);
            } else
                p++;
        }
        if (!list_fits(h, w)) return verr("#VALUE!");
        for (int r = 0; r < h; r++)
            for (int c = 0; c < w; c++)
                list_put(r, c, 0, ""); /* a short line ends in empty text */
        char piece[256];
        int r = 0, c = 0, len = 0;
        for (const char *p = s;;) {
            int line = *p && then[0] && !strncmp(p, then, strlen(then));
            int word = *p && !line && by[0] && !strncmp(p, by, strlen(by));
            if (*p && !line && !word) {
                piece[len++] = *p++;
                continue;
            }
            piece[len] = 0;
            len = 0;
            char *end;
            double v = strtod(piece, &end); /* figures come out as numbers, ready to add */
            int number = piece[0] && !*end && strspn(piece, "0123456789.+-eE") == strlen(piece);
            list_put(r, c, v, number ? NULL : piece);
            if (!*p) break;
            if (line)
                r++, c = 0, p += strlen(then);
            else
                c++, p += strlen(by);
        }
        return list_done(h, w);
    }
    if (a[0].t != V_RANGE || a[1].t != V_RANGE) return verr("#VALUE!");
    Rng g = rng_stack[(int)a[0].n], h = rng_stack[(int)a[1].n];
    int br, bc;
    shape_of(a[1], &br, &bc);
    if (!strcasecmp(name, "FREQUENCY")) { /* how many fall at or below each bound, above the one before */
        if (br > 1 && bc > 1) return verr("#VALUE!");
        int bins = br * bc;
        static int counts[MAXR + 1];
        if (bins >= MAXR) return verr("#VALUE!");
        memset(counts, 0, (bins + 1) * sizeof *counts);
        for (int r = 0; r < rows; r++)
            for (int c = 0; c < cols; c++) {
                Val v = at_of(&g, r, c);
                if (v.t != V_NUM) continue;
                int into = bins; /* the smallest bound that holds it, whatever order they are written in */
                double best = 0;
                for (int k = 0; k < bins; k++) {
                    Val b = at_of(&h, br > 1 ? k : 0, br > 1 ? 0 : k);
                    if (b.t == V_NUM && v.n <= b.n && (into == bins || b.n < best)) into = k, best = b.n;
                }
                counts[into]++;
            }
        if (!list_fits(bins + 1, 1)) return verr("#VALUE!");
        for (int k = 0; k <= bins; k++)
            list_put(k, 0, counts[k], NULL);
        return list_done(bins + 1, 1);
    }
    /* SORTBY: the rows of the first, in the order the second's values put them */
    if (br != rows || bc != 1) return verr("#VALUE!");
    int *keep = malloc(MAXR * sizeof *keep);
    if (!keep) return verr("#VALUE!");
    for (int r = 0; r < rows; r++) {
        at_of(&h, r, 0); /* worked out first: a cell may sort something itself */
        keep[r] = r;
    }
    sort_col = 0;
    sort_down = n > 2 && as_num(a[2], &e) < 0;
    sorting = &h;
    qsort(keep, rows, sizeof *keep, row_order);
    Val out = verr("#VALUE!");
    if (list_fits(rows, cols)) {
        for (int r = 0; r < rows; r++)
            for (int c = 0; c < cols; c++)
                list_copy(r, c, a[0], keep[r], c);
        out = list_done(rows, cols);
    }
    free(keep);
    return out;
}

/* LINEST and LOGEST (one x for each y: the line's slope and height, or the curve's base and factor) and MODE.MULT */
static Val fn_stats_list(const char *name, Val *a, int n)
{
    int rows, cols;
    if (n < 1) return verr("#N/A");
    shape_of(a[0], &rows, &cols);
    int count = rows * cols;
    if (count > MAXR) return verr("#VALUE!");
    if (!strcasecmp(name, "MODE.MULT")) {
        static double seen[MAXR], modes[MAXR];
        static int times[MAXR];
        int kinds = 0, most = 1, found = 0;
        for (int k = 0; k < count; k++) {
            Val v = a[0];
            if (v.t == V_RANGE) {
                Rng g = rng_stack[(int)v.n];
                v = at_of(&g, k / cols, k % cols);
            }
            if (v.t != V_NUM) continue;
            int at = 0;
            while (at < kinds && seen[at] != v.n)
                at++;
            if (at == kinds) seen[kinds] = v.n, times[kinds++] = 0;
            if (++times[at] > most) most = times[at];
        }
        for (int k = 0; most > 1 && k < kinds; k++)
            if (times[k] == most) modes[found++] = seen[k];
        if (!found) return verr("#N/A");
        if (!list_fits(found, 1)) return verr("#VALUE!");
        for (int k = 0; k < found; k++)
            list_put(k, 0, modes[k], NULL);
        return list_done(found, 1);
    }
    int curve = !strcasecmp(name, "LOGEST"), xr = 0, xc = 0;
    if (n > 1 && a[1].t != V_EMPTY) {
        shape_of(a[1], &xr, &xc);
        if (xr * xc != count) return verr("#VALUE!"); /* one x variable only */
    }
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (int k = 0; k < count; k++) {
        Val y = a[0], x = vnum(k + 1);
        if (y.t == V_RANGE) {
            Rng g = rng_stack[(int)y.n];
            y = at_of(&g, k / cols, k % cols);
        }
        if (xr) {
            x = a[1];
            if (x.t == V_RANGE) {
                Rng g = rng_stack[(int)x.n];
                x = at_of(&g, k / xc, k % xc);
            }
        }
        if (y.t != V_NUM || x.t != V_NUM || (curve && y.n <= 0)) return verr(curve ? "#NUM!" : "#VALUE!");
        double v = curve ? log(y.n) : y.n;
        sx += x.n, sy += v, sxx += x.n * x.n, sxy += x.n * v;
    }
    double spread = count * sxx - sx * sx;
    if (count < 2 || !spread) return verr("#DIV/0!");
    double slope = (count * sxy - sx * sy) / spread, height = (sy - slope * sx) / count;
    if (!list_fits(1, 2)) return verr("#VALUE!");
    list_put(0, 0, curve ? exp(slope) : slope, NULL);
    list_put(0, 1, curve ? exp(height) : height, NULL);
    return list_done(1, 2);
}

/* TRANSPOSE, MMULT, MINVERSE, MUNIT and SEQUENCE: functions whose answer is a list for another to read */
static Val fn_matrix(const char *name, Val *a, int n)
{
    int e = 0;
    if (!strcasecmp(name, "RANDARRAY")) { /* rows, columns, lowest, highest, whole numbers only */
        int rows = n > 0 ? whole(as_num(a[0], &e)) : 1, cols = n > 1 ? whole(as_num(a[1], &e)) : 1;
        double lo = n > 2 ? as_num(a[2], &e) : 0, hi = n > 3 ? as_num(a[3], &e) : 1;
        int round = n > 4 && as_num(a[4], &e) != 0;
        if (e || hi < lo || !list_fits(rows, cols)) return verr("#VALUE!");
        for (int r = 0; r < rows; r++)
            for (int c = 0; c < cols; c++) {
                double u = rand() / (RAND_MAX + 1.0);
                list_put(r, c, round ? ceil(lo) + floor(u * (floor(hi) - ceil(lo) + 1)) : lo + u * (hi - lo), NULL);
            }
        return list_done(rows, cols);
    }
    if (!strcasecmp(name, "MUNIT") || !strcasecmp(name, "SEQUENCE")) {
        int unit = !strcasecmp(name, "MUNIT");
        if (n < 1) return verr("#N/A");
        int rows = whole(as_num(a[0], &e)), cols = unit ? rows : n > 1 ? whole(as_num(a[1], &e)) : 1;
        double start = !unit && n > 2 ? as_num(a[2], &e) : 1, step = !unit && n > 3 ? as_num(a[3], &e) : 1;
        if (e || !list_fits(rows, cols)) return verr("#VALUE!");
        for (int r = 0; r < rows; r++)
            for (int c = 0; c < cols; c++)
                list_put(r, c, unit ? r == c : start + step * ((double)r * cols + c), NULL);
        return list_done(rows, cols);
    }
    int two = !strcasecmp(name, "MMULT");
    if (n < 1 + two) return verr("#N/A");
    Rng g[2];
    for (int k = 0; k <= two; k++) {
        if (a[k].t != V_RANGE) return verr("#VALUE!");
        g[k] = rng_stack[(int)a[k].n];
    }
    int rows = g[0].r2 - g[0].r1 + 1, cols = g[0].c2 - g[0].c1 + 1;
    if (!strcasecmp(name, "TRANSPOSE")) {
        if (!list_fits(cols, rows)) return verr("#VALUE!");
        for (int r = 0; r < rows; r++)
            for (int c = 0; c < cols; c++) {
                Val v = cell_val_in(sheet_at(g[0].sheet), g[0].r1 + r, g[0].c1 + c);
                if (v.t == V_ERR) return v;
                list_put(c, r, v.n, v.t == V_STR ? v.s : NULL);
            }
        return list_done(cols, rows);
    }
    static double m[2][MAXC][MAXC * 2];
    int br = two ? g[1].r2 - g[1].r1 + 1 : rows, bc = two ? g[1].c2 - g[1].c1 + 1 : cols;
    if (rows > MAXC || cols > MAXC || br > MAXC || bc > MAXC || (two ? cols != br : rows != cols))
        return verr("#VALUE!");
    for (int k = 0; k <= two; k++)
        for (int r = 0; r < (k ? br : rows); r++)
            for (int c = 0; c < (k ? bc : cols); c++) {
                Val v = cell_val_in(sheet_at(g[k].sheet), g[k].r1 + r, g[k].c1 + c);
                if (v.t == V_ERR) return v;
                if (v.t != V_NUM) return verr("#VALUE!");
                m[k][r][c] = v.n;
            }
    if (two) {
        if (!list_fits(rows, bc)) return verr("#VALUE!");
        for (int r = 0; r < rows; r++)
            for (int c = 0; c < bc; c++) {
                double s = 0;
                for (int k = 0; k < cols; k++)
                    s += m[0][r][k] * m[1][k][c];
                list_put(r, c, s, NULL);
            }
        return list_done(rows, bc);
    }
    /* Gauss-Jordan with the identity alongside, taking the largest pivot each time */
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < rows; c++)
            m[0][r][rows + c] = r == c;
    for (int c = 0; c < rows; c++) {
        int best = c;
        for (int r = c + 1; r < rows; r++)
            if (fabs(m[0][r][c]) > fabs(m[0][best][c])) best = r;
        if (fabs(m[0][best][c]) < 1e-12) return verr("#NUM!");
        for (int k = 0; k < 2 * rows; k++) {
            double t = m[0][c][k];
            m[0][c][k] = m[0][best][k];
            m[0][best][k] = t;
        }
        double pivot = m[0][c][c];
        for (int k = 0; k < 2 * rows; k++)
            m[0][c][k] /= pivot;
        for (int r = 0; r < rows; r++) {
            double by = m[0][r][c];
            if (r == c || !by) continue;
            for (int k = 0; k < 2 * rows; k++)
                m[0][r][k] -= by * m[0][c][k];
        }
    }
    if (!list_fits(rows, rows)) return verr("#VALUE!");
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < rows; c++)
            list_put(r, c, m[0][r][rows + c], NULL);
    return list_done(rows, rows);
}

static const Rng *block_of(Val v) /* the range behind a value of more than one cell */
{
    if (v.t != V_RANGE) return NULL;
    const Rng *g = &rng_stack[(int)v.n];
    return g->r1 == g->r2 && g->c1 == g->c2 ? NULL : g;
}

/* the same, but over ranges and lists cell by cell, a single value or line being repeated to fit, so that
   (A1:A3>1)*B1:B3 means what it does in Excel; the result is another list */
static Val op_any(int op, Val a, Val b)
{
    const Rng *ga = block_of(a), *gb = block_of(b);
    if (!ga && !gb) return op_one(op, to_scalar(a), to_scalar(b));
    Val sa = ga ? a : to_scalar(a), sb = gb ? b : to_scalar(b);
    if (!ga && sa.t == V_ERR) return sa;
    if (!gb && sb.t == V_ERR) return sb;
    int ar = ga ? ga->r2 - ga->r1 + 1 : 1, ac = ga ? ga->c2 - ga->c1 + 1 : 1;
    int br = gb ? gb->r2 - gb->r1 + 1 : 1, bc = gb ? gb->c2 - gb->c1 + 1 : 1;
    if ((ar != br && ar != 1 && br != 1) || (ac != bc && ac != 1 && bc != 1)) return verr("#N/A");
    int rows = ar > br ? ar : br, cols = ac > bc ? ac : bc;
    if (!arrays) arrays = calloc(1, sizeof *arrays);
    if (!arrays || arr_row + rows > MAXR || cols > MAXC) return verr("#VALUE!");
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < cols; c++) {
            Val x = sa, y = sb;
            if (ga) x = cell_val_in(sheet_at(ga->sheet), ga->r1 + (ar > 1 ? r : 0), ga->c1 + (ac > 1 ? c : 0));
            if (gb) y = cell_val_in(sheet_at(gb->sheet), gb->r1 + (br > 1 ? r : 0), gb->c1 + (bc > 1 ? c : 0));
            Val v = op_one(op, x, y); /* an error spoils its own place in the list, not the whole of it */
            Cell *o = sheet_cell(arrays, arr_row + r, c, 1);
            if (!o) return verr("#VALUE!");
            free(o->text);
            o->text = v.t == V_STR || v.t == V_ERR ? strdup(v.s) : NULL;
            o->type = v.t == V_STR ? V_STR : v.t == V_ERR ? V_ERR : V_NUM;
            o->num = v.n;
        }
    /* lists that only this operator wanted can make room: slide the answer down over them */
    int base = arr_row;
    if (ga && ga->sheet == ARRAY_SHEET && ga->r1 < base) base = ga->r1;
    if (gb && gb->sheet == ARRAY_SHEET && gb->r1 < base) base = gb->r1;
    if (base < let_floor) base = let_floor;
    for (int r = 0; base < arr_row && r < rows; r++)
        for (int c = 0; c < cols; c++) {
            Cell *t = arrays->cells[base + r][c];
            arrays->cells[base + r][c] = arrays->cells[arr_row + r][c];
            arrays->cells[arr_row + r][c] = t;
        }
    if (rng_sp >= 64) rng_sp = 0;
    list_made = 1;
    rng_stack[rng_sp] = (Rng){ARRAY_SHEET, base, 0, base + rows - 1, cols - 1};
    arr_row = base + rows;
    Val v;
    memset(&v, 0, sizeof v);
    v.t = V_RANGE;
    v.n = rng_sp++;
    return v;
}

static Val parse_unary(Parser *p)
{
    if (++p->depth > 64) {
        p->depth--;
        p->err = 1;
        return verr("#ERROR!");
    }
    skip_ws(p);
    if (*p->p == '-') {
        p->p++;
        Val v = parse_unary(p);
        p->depth--;
        return op_any('*', v, vnum(-1));
    }
    if (*p->p == '+') {
        p->p++;
        Val v = parse_unary(p);
        p->depth--;
        return v;
    }
    Val v = parse_postfix(p);
    p->depth--;
    return v;
}

#define PROPAGATE(v)                                                                                                   \
    do {                                                                                                               \
        if ((v).t == V_ERR) return v;                                                                                  \
    } while (0)

static Val parse_pow(Parser *p)
{
    Val a = parse_unary(p);
    for (;;) {
        skip_ws(p);
        if (*p->p != '^') return a;
        p->p++;
        Val b = parse_unary(p);
        a = op_any('^', a, b);
        PROPAGATE(a);
    }
}

static Val parse_mul(Parser *p)
{
    Val a = parse_pow(p);
    for (;;) {
        skip_ws(p);
        char op = *p->p;
        if (op != '*' && op != '/') return a;
        p->p++;
        Val b = parse_pow(p);
        a = op_any(op, a, b);
        PROPAGATE(a);
    }
}

static Val parse_add(Parser *p)
{
    Val a = parse_mul(p);
    for (;;) {
        skip_ws(p);
        char op = *p->p;
        if (op != '+' && op != '-') return a;
        p->p++;
        Val b = parse_mul(p);
        a = op_any(op, a, b);
        PROPAGATE(a);
    }
}

static Val parse_concat(Parser *p)
{
    Val a = parse_add(p);
    for (;;) {
        skip_ws(p);
        if (*p->p != '&') return a;
        p->p++;
        Val b = parse_add(p);
        a = op_any('&', a, b);
        PROPAGATE(a);
    }
}

static int cmp_vals(Val a, Val b)
{
    if (a.t == V_STR && b.t == V_STR) return strcasecmp(a.s, b.s);
    if (a.t == V_STR) return 1; /* text > numbers */
    if (b.t == V_STR) return -1;
    return a.n < b.n ? -1 : a.n > b.n ? 1 : 0;
}

static Val parse_cmp(Parser *p)
{
    Val a = parse_concat(p);
    for (;;) {
        skip_ws(p);
        const char *s = p->p;
        int op = 0;
        if (!strncmp(s, "<>", 2)) {
            op = 1;
            p->p += 2;
        } else if (!strncmp(s, "<=", 2)) {
            op = 2;
            p->p += 2;
        } else if (!strncmp(s, ">=", 2)) {
            op = 3;
            p->p += 2;
        } else if (*s == '<') {
            op = 4;
            p->p++;
        } else if (*s == '>') {
            op = 5;
            p->p++;
        } else if (*s == '=') {
            op = 6;
            p->p++;
        } else
            return a;
        Val b = parse_concat(p);
        a = op_any(op, a, b);
        PROPAGATE(a);
    }
}

/* skip over an argument without evaluating (for IF short-circuit we just evaluate everything) */

static Val fn_agg(const char *name, Val *args, int n)
{
    Agg a;
    memset(&a, 0, sizeof a);
    for (int i = 0; i < n; i++) {
        if (args[i].t == V_RANGE)
            agg_range(&a, &rng_stack[(int)args[i].n]);
        else
            agg_val(&a, args[i], 0);
    }
    Val r;
    if (a.err && strcasecmp(name, "COUNT") && strcasecmp(name, "COUNTA") && strcasecmp(name, "COUNTBLANK"))
        r = verr(a.errs);
    else if (!strcasecmp(name, "SUM"))
        r = vnum(a.sum);
    else if (!strcasecmp(name, "PRODUCT"))
        r = vnum(a.count ? a.prod : 0);
    else if (!strcasecmp(name, "AVERAGE"))
        r = a.count ? vnum(a.sum / a.count) : verr("#DIV/0!");
    else if (!strcasecmp(name, "MIN"))
        r = vnum(a.count ? a.min : 0);
    else if (!strcasecmp(name, "MAX"))
        r = vnum(a.count ? a.max : 0);
    else if (!strcasecmp(name, "COUNT"))
        r = vnum(a.count);
    else if (!strcasecmp(name, "COUNTA"))
        r = vnum(a.counta);
    else if (!strcasecmp(name, "COUNTBLANK"))
        r = vnum(a.blank);
    else if (!strcasecmp(name, "MEDIAN")) {
        if (!a.nvals)
            r = verr("#NUM!");
        else {
            for (int i = 1; i < a.nvals; i++) {
                double k = a.vals[i];
                int j = i - 1;
                while (j >= 0 && a.vals[j] > k) {
                    a.vals[j + 1] = a.vals[j];
                    j--;
                }
                a.vals[j + 1] = k;
            }
            r = vnum(a.nvals % 2 ? a.vals[a.nvals / 2] : (a.vals[a.nvals / 2 - 1] + a.vals[a.nvals / 2]) / 2);
        }
    } else if (!strcasecmp(name, "STDEV")) {
        if (a.nvals < 2)
            r = verr("#DIV/0!");
        else {
            double m = a.sum / a.nvals, s = 0;
            for (int i = 0; i < a.nvals; i++)
                s += (a.vals[i] - m) * (a.vals[i] - m);
            r = vnum(sqrt(s / (a.nvals - 1)));
        }
    } else
        r = verr("#NAME?");
    free(a.vals);
    return r;
}

static void trim_copy(const char *s, char *o, int n)
{
    while (*s == ' ')
        s++;
    int k = 0;
    int sp = 0;
    for (; *s && k < n - 1; s++) {
        if (*s == ' ') {
            if (sp) continue;
            sp = 1;
        } else
            sp = 0;
        o[k++] = *s;
    }
    while (k > 0 && o[k - 1] == ' ')
        k--;
    o[k] = 0;
}

/* whether a TEXT format is about a date or a time: one of those letters outside quotes */
static int date_mask(const char *f)
{
    for (int q = 0; *f; f++) {
        if (*f == '"')
            q = !q;
        else if (!q && *f == '\\' && f[1])
            f++;
        else if (!q && strchr("ymdhsYMDHS", *f))
            return 1;
    }
    return 0;
}

/* a day number written the way the format spells it: yyyy-mm-dd, d mmm yy, h:mm:ss AM/PM and the rest */
static void date_text(double serial, const char *f, char *out, int size)
{
    static const char *const month[12] = {"January", "February", "March",     "April",   "May",      "June",
                                          "July",    "August",   "September", "October", "November", "December"};
    static const char *const day[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    int y, mo, d, twelve = 0;
    serial_to_ymd(serial, &y, &mo, &d);
    long secs = (long)((serial - floor(serial)) * 86400 + 0.5) % 86400;
    int h = secs / 3600, mi = secs / 60 % 60, s = secs % 60;
    int wd = (int)(((long)floor(serial) + 6) % 7);
    if (wd < 0) wd += 7;
    for (const char *p = f; *p; p++)
        if (!strncasecmp(p, "AM/PM", 5) || !strncasecmp(p, "A/P", 3)) twelve = 1;
    int n = 0, after_hour = 0;
    out[0] = 0;
    while (*f && n < size - 1) {
        char t[16];
        const char *word = t;
        int c = tolower((unsigned char)*f), len = 1;
        while (tolower((unsigned char)f[len]) == c)
            len++;
        if (*f == '[' && f[1] && strchr("hmsHMS", f[1])) { /* all of them, past a day or an hour */
            int u = tolower((unsigned char)f[1]), digits = (int)strcspn(f + 1, "]");
            double total = floor(serial * 86400 + 0.5);
            total = floor(total / (u == 'h' ? 3600 : u == 'm' ? 60 : 1));
            n += snprintf(out + n, size - n, "%0*.0f", digits, total);
            if (n > size - 1) n = size - 1;
            if (u == 'h') after_hour = 1;
            f += 1 + digits + (f[1 + digits] == ']');
            continue;
        }
        if (!strncasecmp(f, "AM/PM", 5))
            word = h < 12 ? "AM" : "PM", len = 5;
        else if (!strncasecmp(f, "A/P", 3))
            word = h < 12 ? "A" : "P", len = 3;
        else if (*f == '"') {
            for (f++; *f && *f != '"' && n < size - 1; f++)
                out[n++] = *f;
            if (*f) f++;
            out[n] = 0;
            continue;
        } else if (c == 'y')
            snprintf(t, sizeof t, len > 2 ? "%04d" : "%02d", len > 2 ? y : y % 100);
        else if (c == 'd' && len > 3)
            word = day[wd];
        else if (c == 'd' && len == 3)
            snprintf(t, sizeof t, "%.3s", day[wd]);
        else if (c == 'd')
            snprintf(t, sizeof t, "%0*d", len, d);
        else if (c == 'h')
            snprintf(t, sizeof t, "%0*d", len > 1 ? 2 : 1, twelve ? (h + 11) % 12 + 1 : h), after_hour = 1;
        else if (c == 's')
            snprintf(t, sizeof t, "%0*d", len > 1 ? 2 : 1, s);
        else if (c == 'm') { /* minutes when it follows the hour or leads to the seconds, else the month */
            const char *next = f + len;
            while (*next == ':' || *next == ' ')
                next++;
            if (len < 3 && (after_hour || tolower((unsigned char)*next) == 's'))
                snprintf(t, sizeof t, "%0*d", len, mi), after_hour = 0;
            else if (len > 3)
                word = month[(mo - 1) % 12];
            else if (len == 3)
                snprintf(t, sizeof t, "%.3s", month[(mo - 1) % 12]);
            else
                snprintf(t, sizeof t, "%0*d", len, mo);
        } else {
            if (*f == '\\' && f[1]) f++;
            t[0] = *f, t[1] = 0, len = 1;
        }
        n += snprintf(out + n, size - n, "%s", word);
        if (n > size - 1) n = size - 1;
        f += len;
    }
}

static Val fn_text(Val v, const char *f)
{
    char o[128];
    v = to_scalar(v);
    if (v.t != V_NUM) {
        char t[256];
        val_text(&v, 0, t, sizeof t);
        return vstr(t);
    }
    int nf = NF_GENERAL;
    if (date_mask(f)) {
        if (!(v.n >= 0 && v.n < 2958466)) return verr("#VALUE!"); /* no calendar goes there */
        date_text(v.n, f, o, sizeof o);
        return vstr(o);
    }
    if (strstr(f, "E+") || strstr(f, "e+"))
        nf = NF_SCI;
    else if (strchr(f, '?'))
        nf = NF_FRACTION;
    else {
        int pct = strchr(f, '%') != NULL, comma = strchr(f, ',') != NULL, dec = 0;
        const char *dot = strchr(f, '.');
        if (dot)
            for (dot++; *dot == '0' || *dot == '#'; dot++)
                dec++;
        double x = pct ? v.n * 100 : v.n;
        char t[128];
        snprintf(t, sizeof t, "%.*f", dec, x);
        if (comma) group_thousands(t, sizeof t);
        if (f[0] == '$') {
            char u[136];
            snprintf(u, sizeof u, "$%s", t);
            snprintf(t, sizeof t, "%s", u);
        }
        if (pct && strlen(t) + 1 < sizeof t) strcat(t, "%");
        return vstr(t);
    }
    fmt_num(v.n, nf, o, sizeof o);
    return vstr(o);
}

/* "3+4i" and its like, for the complex-number functions */
static int complex_read(const char *s, double *re, double *im, char *unit)
{
    char *end;
    size_t len = strlen(s);
    *re = *im = 0;
    if (!len) return 1;
    if (strspn(s, "0123456789.+-eEij") != len) return 0; /* no spaces, hex or "inf" */
    int has = s[len - 1] == 'i' || s[len - 1] == 'j';
    if (!has) {
        *re = strtod(s, &end);
        return *end == 0;
    }
    *unit = s[len - 1];
    size_t at = len - 1; /* where the imaginary part's sign is, if there is a real part too */
    while (at > 0 && !((s[at - 1] == '+' || s[at - 1] == '-') && (at < 2 || (s[at - 2] != 'e' && s[at - 2] != 'E'))))
        at--;
    size_t split = at > 0 ? at - 1 : 0;
    if (split) {
        *re = strtod(s, &end);
        if (end != s + split) return 0;
    }
    const char *p = s + split;
    int rest = (int)(len - 1 - split);
    if (!rest || (rest == 1 && (*p == '+' || *p == '-'))) {
        *im = rest && *p == '-' ? -1 : 1;
        return 1;
    }
    *im = strtod(p, &end);
    return end == s + len - 1;
}

static void complex_str(char *o, int cap, double re, double im, char unit)
{
    double big = fabs(re) > fabs(im) ? fabs(re) : fabs(im); /* drop what rounding left behind */
    if (fabs(re) < big * 1e-14) re = 0;
    if (fabs(im) < big * 1e-14) im = 0;
    char a[32], b[32] = "";
    snprintf(a, sizeof a, "%.15g", re);
    if (im != 1 && im != -1)
        snprintf(b, sizeof b, "%.15g", im);
    else if (im < 0)
        strcpy(b, "-");
    if (!im)
        snprintf(o, cap, "%s", a);
    else if (!re)
        snprintf(o, cap, "%s%c", b, unit);
    else
        snprintf(o, cap, "%s%s%s%c", a, im > 0 ? "+" : "", b, unit);
}

/* what a piece of text counts as, read the way a typed cell is */
static int typed_number(const char *s, double *out)
{
    int pct;
    return parse_time(s, out) || parse_date(s, out) || parse_datetime(s, out) || parse_number(s, out, &pct) ||
           parse_fraction(s, out) || parse_amount(s, out);
}

#include "fns.inc"

/* the names newer workbooks use for functions known here under their older ones */
static const char *older_name(const char *name)
{
    static const char *const pair[][2] = {{"STDEV.S", "STDEV"},
                                          {"STDEV.P", "STDEVP"},
                                          {"VAR.S", "VAR"},
                                          {"VAR.P", "VARP"},
                                          {"PERCENTILE.INC", "PERCENTILE"},
                                          {"QUARTILE.INC", "QUARTILE"},
                                          {"RANK.EQ", "RANK"},
                                          {"MODE.SNGL", "MODE"},
                                          {"COVARIANCE.P", "COVAR"},
                                          {"LENB", "LEN"},
                                          {"LEFTB", "LEFT"},
                                          {"RIGHTB", "RIGHT"},
                                          {"MIDB", "MID"},
                                          {"FINDB", "FIND"},
                                          {"SEARCHB", "SEARCH"},
                                          {"REPLACEB", "REPLACE"}};
    for (int i = 0; i < (int)(sizeof pair / sizeof pair[0]); i++)
        if (!strcasecmp(name, pair[i][0])) return pair[i][1];
    return name;
}

static Val call_fn(const char *name, Val *a, int n)
{
    int e = 0;
#define NUM(i) as_num(a[i], &e)
#define NEED(k)                                                                                                        \
    do {                                                                                                               \
        if (n < (k)) return verr("#N/A");                                                                              \
    } while (0)
    name = older_name(name);
    if (!strcasecmp(name, "CEILING.MATH") || !strcasecmp(name, "FLOOR.MATH") || !strcasecmp(name, "CEILING.PRECISE") ||
        !strcasecmp(name, "ISO.CEILING") || !strcasecmp(name, "FLOOR.PRECISE")) { /* the step may be left out */
        NEED(1);
        double v = NUM(0), step = n > 1 ? fabs(NUM(1)) : 1;
        if (e) return verr("#VALUE!");
        if (step == 0) return vnum(0);
        return vnum((!strncasecmp(name, "FLOOR", 5) ? floor(v / step) : ceil(v / step)) * step);
    }
    for (int i = 0; i < n; i++)
        if (a[i].t == V_ERR && strcasecmp(name, "IFERROR") && strcasecmp(name, "ISERROR") && strcasecmp(name, "IFNA") &&
            strcasecmp(name, "ISNA") && strcasecmp(name, "ERROR.TYPE") && strcasecmp(name, "TYPE") &&
            strcasecmp(name, "ISERR") && strcasecmp(name, "ISREF"))
            return a[i];
    if (!strcasecmp(name, "SUM") || !strcasecmp(name, "AVERAGE") || !strcasecmp(name, "MIN") ||
        !strcasecmp(name, "MAX") || !strcasecmp(name, "COUNT") || !strcasecmp(name, "COUNTA") ||
        !strcasecmp(name, "COUNTBLANK") || !strcasecmp(name, "PRODUCT") || !strcasecmp(name, "MEDIAN") ||
        !strcasecmp(name, "STDEV"))
        return fn_agg(name, a, n);
    if (!strcasecmp(name, "IF")) {
        NEED(2);
        Val c = to_scalar(a[0]);
        int t = c.t == V_BOOL || c.t == V_NUM ? c.n != 0 : c.t == V_STR ? 1 : 0;
        if (t) return to_scalar(a[1]);
        return n > 2 ? to_scalar(a[2]) : vbool(0);
    }
    if (!strcasecmp(name, "IFERROR")) {
        NEED(2);
        if (a[0].t == V_RANGE && block_of(a[0])) return if_error(a[0], a[1]);
        Val v = to_scalar(a[0]);
        return v.t == V_ERR ? to_scalar(a[1]) : v;
    }
    if (!strcasecmp(name, "ISERROR")) {
        NEED(1);
        return vbool(to_scalar(a[0]).t == V_ERR);
    }
    if (!strcasecmp(name, "ISERR")) { /* any error but "not found" */
        NEED(1);
        Val v = to_scalar(a[0]);
        return vbool(v.t == V_ERR && strcmp(v.s, "#N/A"));
    }
    if (!strcasecmp(name, "ISREF")) {
        NEED(1);
        return vbool(a[0].t == V_RANGE);
    }
    if (!strcasecmp(name, "ISNUMBER")) {
        NEED(1);
        return vbool(to_scalar(a[0]).t == V_NUM);
    }
    if (!strcasecmp(name, "ISBLANK")) {
        NEED(1);
        return vbool(to_scalar(a[0]).t == V_EMPTY);
    }
    if (!strcasecmp(name, "ISNONTEXT")) {
        NEED(1);
        return vbool(to_scalar(a[0]).t != V_STR);
    }
    if (!strcasecmp(name, "ISTEXT")) {
        NEED(1);
        return vbool(to_scalar(a[0]).t == V_STR);
    }
    if (!strcasecmp(name, "AND") || !strcasecmp(name, "OR")) {
        int isand = !strcasecmp(name, "AND"), r = isand;
        for (int i = 0; i < n; i++) {
            if (a[i].t == V_RANGE) {
                Rng g = rng_stack[(int)a[i].n];
                for (int rr = g.r1; rr <= g.r2; rr++)
                    for (int cc = g.c1; cc <= g.c2; cc++) {
                        Val v = cell_val_in(sheet_at(g.sheet), rr, cc);
                        if (v.t == V_ERR) return v;
                        if (v.t == V_NUM || v.t == V_BOOL) {
                            int t = v.n != 0;
                            r = isand ? (r && t) : (r || t);
                        }
                    }
            } else {
                Val v = to_scalar(a[i]);
                if (v.t == V_ERR) return v;
                int t = v.n != 0;
                r = isand ? (r && t) : (r || t);
            }
        }
        return vbool(r);
    }
    if (!strcasecmp(name, "NOT")) {
        NEED(1);
        Val v = to_scalar(a[0]);
        if (v.t == V_ERR) return v;
        return vbool(!(v.n != 0));
    }
    if (!strcasecmp(name, "ABS")) {
        NEED(1);
        double x = NUM(0);
        return e ? verr("#VALUE!") : vnum(fabs(x));
    }
    if (!strcasecmp(name, "SQRT")) {
        NEED(1);
        double x = NUM(0);
        return e ? verr("#VALUE!") : x < 0 ? verr("#NUM!") : vnum(sqrt(x));
    }
    if (!strcasecmp(name, "INT")) {
        NEED(1);
        double x = NUM(0);
        return e ? verr("#VALUE!") : vnum(floor(x));
    }
    if (!strcasecmp(name, "SIGN")) {
        NEED(1);
        double x = NUM(0);
        return e ? verr("#VALUE!") : vnum(x > 0 ? 1 : x < 0 ? -1 : 0);
    }
    if (!strcasecmp(name, "EXP")) {
        NEED(1);
        double x = NUM(0);
        return e ? verr("#VALUE!") : vnum(exp(x));
    }
    if (!strcasecmp(name, "LN")) {
        NEED(1);
        double x = NUM(0);
        return e ? verr("#VALUE!") : x <= 0 ? verr("#NUM!") : vnum(log(x));
    }
    if (!strcasecmp(name, "LOG10")) {
        NEED(1);
        double x = NUM(0);
        return e ? verr("#VALUE!") : x <= 0 ? verr("#NUM!") : vnum(log10(x));
    }
    if (!strcasecmp(name, "LOG")) {
        NEED(1);
        double x = NUM(0), b = n > 1 ? NUM(1) : 10;
        return e ? verr("#VALUE!") : x <= 0 || b <= 0 || b == 1 ? verr("#NUM!") : vnum(log(x) / log(b));
    }
    if (!strcasecmp(name, "SIN")) {
        NEED(1);
        double x = NUM(0);
        return e ? verr("#VALUE!") : vnum(sin(x));
    }
    if (!strcasecmp(name, "COS")) {
        NEED(1);
        double x = NUM(0);
        return e ? verr("#VALUE!") : vnum(cos(x));
    }
    if (!strcasecmp(name, "TAN")) {
        NEED(1);
        double x = NUM(0);
        return e ? verr("#VALUE!") : vnum(tan(x));
    }
    if (!strcasecmp(name, "PI")) return vnum(M_PI);
    if (!strcasecmp(name, "POWER")) {
        NEED(2);
        double x = NUM(0), y = NUM(1);
        if (e) return verr("#VALUE!");
        double r = pow(x, y);
        return isnan(r) ? verr("#NUM!") : vnum(r);
    }
    if (!strcasecmp(name, "MOD")) {
        NEED(2);
        double x = NUM(0), y = NUM(1);
        return e ? verr("#VALUE!") : y == 0 ? verr("#DIV/0!") : vnum(x - y * floor(x / y));
    }
    if (!strcasecmp(name, "ROUND") || !strcasecmp(name, "ROUNDUP") || !strcasecmp(name, "ROUNDDOWN")) {
        NEED(1);
        double x = NUM(0);
        int d = n > 1 ? whole(NUM(1)) : 0;
        if (e) return verr("#VALUE!");
        if (d < -30 || d > 30) return vnum(d < 0 ? 0.0 : x);
        double m = pow(10, d), y = x * m;
        if (!strcasecmp(name, "ROUND"))
            y = y < 0 ? -floor(-y + 0.5 + 1e-9) : floor(y + 0.5 + 1e-9);
        else if (!strcasecmp(name, "ROUNDUP"))
            y = y < 0 ? -ceil(-y - 1e-9) : ceil(y - 1e-9);
        else
            y = y < 0 ? -floor(-y + 1e-9) : floor(y + 1e-9);
        return vnum(y / m);
    }
    if (!strcasecmp(name, "FLOOR")) {
        NEED(2);
        double x = NUM(0), s = NUM(1);
        return e ? verr("#VALUE!") : s == 0 ? verr("#DIV/0!") : vnum(floor(x / s) * s);
    }
    if (!strcasecmp(name, "CEILING")) {
        NEED(2);
        double x = NUM(0), s = NUM(1);
        return e ? verr("#VALUE!") : s == 0 ? verr("#DIV/0!") : vnum(ceil(x / s) * s);
    }
    if (!strcasecmp(name, "LEN")) {
        NEED(1);
        char t[256];
        Val v = to_scalar(a[0]);
        val_text(&v, 0, t, sizeof t);
        return vnum(chars_in(t, (int)strlen(t)));
    }
    if (!strcasecmp(name, "UPPER") || !strcasecmp(name, "LOWER")) {
        NEED(1);
        char t[256];
        Val v = to_scalar(a[0]);
        val_text(&v, 0, t, sizeof t);
        recase(t, !strcasecmp(name, "UPPER"));
        return vstr(t);
    }
    if (!strcasecmp(name, "TRIM")) {
        NEED(1);
        char t[256], o[256];
        Val v = to_scalar(a[0]);
        val_text(&v, 0, t, sizeof t);
        trim_copy(t, o, sizeof o);
        return vstr(o);
    }
    if (!strcasecmp(name, "LEFT") || !strcasecmp(name, "RIGHT")) {
        NEED(1);
        char t[256];
        Val v = to_scalar(a[0]);
        val_text(&v, 0, t, sizeof t);
        int k = n > 1 ? whole(NUM(1)) : 1, L = chars_in(t, (int)strlen(t));
        if (e || k < 0) return verr("#VALUE!");
        if (k > L) k = L;
        return !strcasecmp(name, "LEFT") ? (t[byte_at(t, k)] = 0, vstr(t)) : vstr(t + byte_at(t, L - k));
    }
    if (!strcasecmp(name, "MID")) {
        NEED(3);
        char t[256];
        Val v = to_scalar(a[0]);
        val_text(&v, 0, t, sizeof t);
        int st = whole(NUM(1)), k = whole(NUM(2)), L = chars_in(t, (int)strlen(t));
        if (e || st < 1 || k < 0) return verr("#VALUE!");
        if (st > L) return vstr("");
        char o[256];
        const char *from = t + byte_at(t, st - 1);
        snprintf(o, sizeof o, "%.*s", byte_at(from, k), from);
        return vstr(o);
    }
    if (!strcasecmp(name, "CONCAT") || !strcasecmp(name, "CONCATENATE")) {
        char o[256] = "";
        int len = 0;
        for (int i = 0; i < n; i++) {
            if (a[i].t == V_RANGE) {
                Rng g = rng_stack[(int)a[i].n];
                Sheet *sh = sheet_at(g.sheet);
                for (int r = g.r1; r <= g.r2 && r <= sh->maxr; r++)
                    for (int c = g.c1; c <= g.c2 && c <= sh->maxc; c++) {
                        if (!sh->cells[r][c]) continue;
                        Val v = cell_val_in(sh, r, c);
                        char t[256];
                        val_text(&v, 0, t, sizeof t);
                        len += snprintf(o + len, sizeof o - len, "%s", t);
                        if (len > 255) len = 255;
                    }
            } else {
                char t[256];
                val_text(&a[i], 0, t, sizeof t);
                len += snprintf(o + len, sizeof o - len, "%s", t);
                if (len > 255) len = 255;
            }
        }
        return vstr(o);
    }
    if (!strcasecmp(name, "TEXT")) {
        NEED(2);
        char f[64];
        Val fv = to_scalar(a[1]);
        val_text(&fv, 0, f, sizeof f);
        return fn_text(a[0], f);
    }
    if (!strcasecmp(name, "VALUE")) {
        NEED(1);
        Val v = to_scalar(a[0]);
        if (v.t == V_NUM) return v;
        double d;
        return typed_number(v.s, &d) ? vnum(d) : verr("#VALUE!");
    }
    if (!strcasecmp(name, "TODAY")) return vnum(date_serial_today());
    if (!strcasecmp(name, "NOW")) return vnum((double)time(NULL) / 86400.0 + 25569.0);
    if (!strcasecmp(name, "ROW") || !strcasecmp(name, "COLUMN")) {
        if (n && a[0].t == V_RANGE) {
            Rng g = rng_stack[(int)a[0].n];
            return vnum(!strcasecmp(name, "ROW") ? g.r1 + 1 : g.c1 + 1);
        }
        if (!n && working == &rule_cell) return vnum(!strcasecmp(name, "ROW") ? rule_r + 1 : rule_c + 1);
        if (!n && working) /* cells move when rows do, so where this one is gets looked up */
            for (int r = 0; r < MAXR; r++)
                for (int c = 0; c < MAXC; c++)
                    if (working_sheet->cells[r][c] == working) return vnum(!strcasecmp(name, "ROW") ? r + 1 : c + 1);
        return verr("#N/A");
    }
    if (!strcasecmp(name, "SUMIF") || !strcasecmp(name, "COUNTIF") || !strcasecmp(name, "AVERAGEIF")) {
        int is_count = !strcasecmp(name, "COUNTIF");
        NEED(is_count ? 2 : 2);
        if (a[0].t != V_RANGE) return verr("#VALUE!");
        Rng g = rng_stack[(int)a[0].n];
        Sheet *sh = sheet_at(g.sheet);
        char crit[128];
        Val cv = to_scalar(a[1]);
        val_text(&cv, 0, crit, sizeof crit);
        if (cv.t == V_NUM) {
            char tmp[128];
            snprintf(tmp, sizeof tmp, "%s", crit);
            snprintf(crit, sizeof crit, "=%.120s", tmp);
        }
        Rng sg = g;
        Sheet *ssh = sh;
        if (n > 2 && a[2].t == V_RANGE) {
            sg = rng_stack[(int)a[2].n];
            ssh = sheet_at(sg.sheet);
        }
        double sum = 0;
        int cnt = 0;
        for (int r = g.r1; r <= g.r2 && r < MAXR; r++)
            for (int c = g.c1; c <= g.c2 && c < MAXC; c++) {
                Val v = sh->cells[r][c] ? cell_val_in(sh, r, c) : (Val){V_EMPTY};
                if (!match_crit(v, crit)) continue;
                cnt++;
                if (!is_count) {
                    int rr = sg.r1 + (r - g.r1), cc = sg.c1 + (c - g.c1);
                    if (rr < MAXR && cc < MAXC && ssh->cells[rr][cc]) {
                        Val sv = cell_val_in(ssh, rr, cc);
                        if (sv.t == V_NUM)
                            sum += sv.n;
                        else
                            cnt--;
                    } else
                        cnt--;
                }
            }
        if (is_count) return vnum(cnt);
        if (!strcasecmp(name, "AVERAGEIF")) return cnt ? vnum(sum / cnt) : verr("#DIV/0!");
        return vnum(sum);
    }
    if (!strcasecmp(name, "VLOOKUP")) {
        NEED(3);
        if (a[1].t != V_RANGE) return verr("#VALUE!");
        Rng g = rng_stack[(int)a[1].n];
        Sheet *sh = sheet_at(g.sheet);
        Val key = to_scalar(a[0]);
        int col = whole(NUM(2)) - 1;
        int exact = n > 3 && to_scalar(a[3]).n == 0;
        if (col < 0 || g.c1 + col > g.c2) return verr("#REF!");
        int best = -1;
        for (int r = g.r1; r <= g.r2 && r < MAXR; r++) {
            Val v = sh->cells[r][g.c1] ? cell_val_in(sh, r, g.c1) : (Val){V_EMPTY};
            if (v.t == V_EMPTY) continue;
            int c = cmp_vals(v, key);
            if (exact ? is_key(v, key) : c == 0) {
                best = r;
                break;
            }
            if (!exact && c < 0)
                best = r;
            else if (!exact && c > 0)
                break;
        }
        if (best < 0) return verr("#N/A");
        return sh->cells[best][g.c1 + col] ? cell_val_in(sh, best, g.c1 + col) : (Val){V_EMPTY};
    }
    if (!strcasecmp(name, "TRANSPOSE") || !strcasecmp(name, "MMULT") || !strcasecmp(name, "MINVERSE") ||
        !strcasecmp(name, "MUNIT") || !strcasecmp(name, "SEQUENCE") || !strcasecmp(name, "RANDARRAY"))
        return fn_matrix(name, a, n);
    if (!strcasecmp(name, "FILTER") || !strcasecmp(name, "SORT") || !strcasecmp(name, "UNIQUE"))
        return fn_rows(name, a, n);
    if (!strcasecmp(name, "TAKE") || !strcasecmp(name, "DROP") || !strcasecmp(name, "CHOOSECOLS") ||
        !strcasecmp(name, "CHOOSEROWS") || !strcasecmp(name, "HSTACK") || !strcasecmp(name, "VSTACK") ||
        !strcasecmp(name, "WRAPROWS") || !strcasecmp(name, "WRAPCOLS") || !strcasecmp(name, "EXPAND") ||
        !strcasecmp(name, "ARRAYTOTEXT") || !strcasecmp(name, "VALUETOTEXT"))
        return fn_shape(name, a, n);
    if (!strcasecmp(name, "REGEXTEST") || !strcasecmp(name, "REGEXEXTRACT") || !strcasecmp(name, "REGEXREPLACE"))
        return fn_regex(name, a, n);
    if (!strcasecmp(name, "TOCOL") || !strcasecmp(name, "TOROW") || !strcasecmp(name, "TEXTSPLIT") ||
        !strcasecmp(name, "SORTBY") || !strcasecmp(name, "FREQUENCY"))
        return fn_spread(name, a, n);
    if (!strcasecmp(name, "LINEST") || !strcasecmp(name, "LOGEST") || !strcasecmp(name, "MODE.MULT"))
        return fn_stats_list(name, a, n);
    if (!strcasecmp(name, "SUMPRODUCT")) { /* any number of ranges or lists of one shape; words count as 0 */
        NEED(1);
        int rows = 1, cols = 1;
        for (int k = 0; k < n; k++) {
            const Rng *g = a[k].t == V_RANGE ? &rng_stack[(int)a[k].n] : NULL;
            int h = g ? g->r2 - g->r1 + 1 : 1, w = g ? g->c2 - g->c1 + 1 : 1;
            if (!k) rows = h, cols = w;
            if (h != rows || w != cols) return verr("#VALUE!");
        }
        double s = 0;
        for (int r = 0; r < rows; r++)
            for (int c = 0; c < cols; c++) {
                double term = 1;
                for (int k = 0; k < n; k++) {
                    Val x = a[k];
                    if (x.t == V_RANGE) {
                        const Rng *g = &rng_stack[(int)x.n];
                        x = cell_val_in(sheet_at(g->sheet), g->r1 + r, g->c1 + c);
                    }
                    if (x.t == V_ERR) return x;
                    term *= x.t == V_NUM ? x.n : 0;
                }
                s += term;
            }
        return vnum(s);
    }
    {
        Val out;
        if (more_fn(name, a, n, &out)) return out;
    }
    return verr("#NAME?");
}

static Val parse_args_call(Parser *p, const char *name)
{
    Val args[16];
    int n = 0, rows = arr_row;
    skip_ws(p);
    if (*p->p == ')') {
        p->p++;
        return call_fn(name, args, 0);
    }
    for (;;) {
        Val v = parse_cmp(p);
        if (n < 16) args[n++] = v;
        skip_ws(p);
        if (*p->p == ',' || *p->p == ';') {
            p->p++;
            continue;
        }
        if (*p->p == ')') {
            p->p++;
            break;
        }
        p->err = 1;
        return verr("#ERROR!");
    }
    calling_sheet = p->sh; /* INDIRECT reads its reference from there */
    Val out = call_fn(name, args, n);
    if (out.t != V_RANGE) arr_row = rows; /* the lists its arguments made are done with */
    return out;
}

static Val eval_formula(Sheet *sh, const char *f)
{
    Parser p = {f, sh, 0, 0};
    int sp = rng_sp, rows = arr_row, outer = let_base, floor = let_floor, named = nlet;
    let_base = nlet; /* another cell's names are not this one's */
    Val v = parse_cmp(&p);
    skip_ws(&p);
    if (p.err || *p.p) {
        rng_sp = sp;
        arr_row = rows;
        let_base = outer, let_floor = floor, nlet = named;
        return verr("#ERROR!");
    }
    v = to_scalar(v);
    let_base = outer, let_floor = floor, nlet = named;
    rng_sp = sp;
    arr_row = rows;
    if (v.t == V_EMPTY) v = vnum(0);
    return v;
}

int array_member(const char *f, int i, int j, char *out, int n)
{
    return snprintf(out, n, "INDEX(%s,%d,%d)", f, i + 1, j + 1) < n;
}

void sheet_array_fill(Sheet *sh, int r, int c)
{
    Cell *x = sheet_cell(sh, r, c, 0);
    if (!x || !x->isf || x->member || !x->arows) return;
    for (int i = 0; i < x->arows; i++)
        for (int j = 0; j < x->acols; j++) {
            char f[520];
            if ((!i && !j) || r + i >= MAXR || c + j >= MAXC || !array_member(x->text, i, j, f, sizeof f)) continue;
            Cell *m = sheet_cell(sh, r + i, c + j, 1);
            if (!m) continue;
            free(m->text);
            free(m->vs);
            m->vs = NULL;
            m->text = strdup(f);
            m->isf = m->text != NULL;
            m->type = V_EMPTY;
            m->member = 1;
            m->arows = i, m->acols = j;
            m->rich = 0;
            m->gen = 0;
        }
}

int formula_makes_lists(Sheet *sh, const char *f)
{
    list_made = 0;
    eval_formula(sh, f);
    return list_made;
}

int sheet_spill(Sheet *sh, int r, int c, int apply)
{
    const Cell *x = sheet_cell(sh, r, c, 0);
    if (!x || !x->isf || !x->text) return 0;
    char f[480], cell[512];
    if (strlen(x->text) >= sizeof f) return -2;
    snprintf(f, sizeof f, "%s", x->text);
    Parser p = {f, sh, 0, 0};
    int sp = rng_sp, held = arr_row, rows = 0, cols = 0;
    Val v = parse_cmp(&p);
    skip_ws(&p);
    if (!p.err && !*p.p && v.t == V_RANGE) shape_of(v, &rows, &cols);
    rng_sp = sp;
    arr_row = held;
    if (rows * cols < 2) return 0;
    if (r + rows > MAXR || c + cols > MAXC || rows * cols > 500) return -2;
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++) {
            const Cell *to = sheet_cell(sh, r + i, c + j, 0);
            if ((i || j) && to && (to->isf || to->type != V_EMPTY)) return -1;
        }
    for (int i = 0; apply && i < rows; i++)
        for (int j = 0; j < cols; j++) {
            if (cols == 1)
                snprintf(cell, sizeof cell, "=INDEX(%s,%d)", f, i + 1);
            else
                snprintf(cell, sizeof cell, "=INDEX(%s,%d,%d)", f, i + 1, j + 1);
            sheet_set_input(sh, r + i, c + j, cell);
        }
    return rows * cols;
}

/* A cell that needs a cell that needs another would go deeper on the stack each time, and the Wii's is small.
   Past CHAIN cells deep the pass is given up, the cell it stopped at is worked out first, and the pass is run
   again; nothing from a pass that was given up is kept. */
#define CHAIN 16
static int chain;
static Cell *deeper; /* the cell the pass stopped at */
static Sheet *deeper_sheet;

static int fresh(const Cell *x)
{
    return x->gen == sheet_gen;
}

static Val kept_value(const Cell *x)
{
    Val v;
    memset(&v, 0, sizeof v);
    v.t = x->vt;
    v.n = x->vn;
    if (x->vs) snprintf(v.s, sizeof v.s, "%s", x->vs);
    return v;
}

/* one pass at a formula cell; 0 if it went too deep */
static __attribute__((noinline)) int try_cell(Sheet *sh, Cell *x, Val *res)
{
    x->busy = 1;
    chain++;
    int outer = list_made; /* what other cells do is their own affair */
    const Cell *outer_cell = working;
    Sheet *outer_sheet = working_sheet;
    working = x, working_sheet = sh;
    char first[520];
    if (!x->member && x->arows && array_member(x->text, 0, 0, first, sizeof first))
        *res = eval_formula(sh, first); /* the first cell of an array formula shows its first answer */
    else
        *res = eval_formula(sh, x->text);
    working = outer_cell, working_sheet = outer_sheet;
    list_made = outer;
    chain--;
    x->busy = 0;
    if (deeper) return 0;
    free(x->vs);
    x->vs = NULL;
    x->vt = res->t;
    x->vn = res->n;
    x->gen = sheet_gen;
    if (res->t == V_STR || res->t == V_ERR) x->vs = strdup(res->s);
    return 1;
}

/* the cells waiting on the one they stopped at, the latest last; all stay busy so that a loop is seen */
static __attribute__((noinline)) Val work_through(Sheet *sh, Cell *first)
{
    static struct Waiting {
        Sheet *sh;
        Cell *x;
    } wait[4096];
    int n = 0;
    Val res = verr("#REF!");
    wait[n].sh = sh, wait[n++].x = first;
    while (n) {
        struct Waiting w = wait[n - 1];
        deeper = NULL;
        w.x->busy = 0;
        if (try_cell(w.sh, w.x, &res)) {
            n--;
            continue;
        }
        w.x->busy = 1;
        if (n >= 4096) break;
        wait[n].sh = deeper_sheet, wait[n++].x = deeper;
    }
    deeper = NULL;
    if (n) { /* a chain longer than can be followed */
        res = verr("#REF!");
        while (n)
            wait[--n].x->busy = 0;
    }
    return res;
}

/* A workbook set to iterate lets formulas go round in a circle: a cell met again while it is being worked out gives
 * what it came to last time, and everything is worked out over and over until the numbers settle */
static u32 settled; /* the sheet_gen the circles were last brought to rest at */
static int settling;

static void settle(void)
{
    int rounds = B.iterate > 100 ? 100 : B.iterate; /* the Wii's time matters more than the last decimal */
    settling = 1;
    for (int round = 0; round < rounds; round++) {
        double moved = 0;
        sheet_gen++;
        for (int k = 0; k < B.n; k++) {
            Sheet *sh = B.s[k];
            for (int r = 0; r < MAXR; r++)
                for (int c = 0; c < MAXC; c++) {
                    Cell *x = sh->cells[r][c];
                    if (!x || !x->isf) continue;
                    double was = x->vn;
                    int kind = x->vt;
                    Val v = cell_value(sh, r, c);
                    double by = v.t != kind ? 1 : v.t == V_NUM ? fabs(v.n - was) : 0;
                    if (by > moved) moved = by;
                }
        }
        if (round && moved <= 0.001) break;
    }
    settling = 0;
    settled = sheet_gen;
}

Val cell_value(Sheet *sh, int r, int c)
{
    if (B.iterate && !settling && !chain && settled != sheet_gen) {
        const Cell *f = sheet_cell(sh, r, c, 0);
        if (f && f->isf) settle();
    }
    Val v;
    memset(&v, 0, sizeof v);
    Cell *x = sheet_cell(sh, r, c, 0);
    if (!x) return v;
    if (!x->isf) {
        if (x->type == V_NUM) return vnum(x->num);
        if (x->type == V_STR) return vstr(x->text ? x->text : "");
        if (x->type == V_ERR) return verr(x->text ? x->text : "#N/A");
        if (x->type == V_BOOL) return vbool(x->num != 0);
        return v;
    }
    if (fresh(x)) return kept_value(x);
    if (x->busy) {
        if (!B.iterate) return verr("#CIRC!");
        /* a circle starts from nought, not from an error it may have held before it was allowed to go round */
        return x->vt == V_EMPTY || x->vt == V_ERR ? vnum(0) : kept_value(x);
    }
    if (deeper) return v; /* this pass is already lost */
    if (chain >= CHAIN) {
        deeper = x, deeper_sheet = sh;
        return v;
    }
    Val res;
    if (try_cell(sh, x, &res)) return res;
    if (chain) return v;
    Cell *stopped = deeper;
    Sheet *stopped_sheet = deeper_sheet;
    deeper = NULL;
    x->busy = 1;
    work_through(stopped_sheet, stopped);
    x->busy = 0;
    return cell_value(sh, r, c);
}

void cell_display(Sheet *sh, int r, int c, char *out, int n)
{
    Cell *x = sheet_cell(sh, r, c, 0);
    if (!x) {
        out[0] = 0;
        return;
    }
    Val v = cell_value(sh, r, c);
    val_text(&v, style_nf(style_get(x->style)), out, n);
}

int sheet_delete_blank_rows(Sheet *sh, int r1, int r2, int apply)
{
    char t[8];
    int found = 0;
    if (r2 > sh->maxr) r2 = sh->maxr; /* what is below the last row in use is not a gap */
    for (int r = r2; r >= r1; r--) {
        int blank = 1;
        for (int c = 0; blank && c <= sh->maxc; c++) {
            if (!sh->cells[r][c]) continue;
            cell_input_text(sh, r, c, t, sizeof t);
            blank = !t[0];
        }
        if (!blank) continue;
        if (apply) sheet_delete(sh, 1, r);
        found++;
    }
    return found;
}

int sheet_remove_subtotals(Sheet *sh, int r1, int r2, int apply)
{
    int found = 0;
    if (r2 > sh->maxr) r2 = sh->maxr;
    for (int r = r2; r >= r1; r--) {
        int sums = 0, label = 0;
        for (int c = 0; c <= sh->maxc; c++) {
            const Cell *x = sh->cells[r][c];
            if (!x) continue;
            if (x->isf)
                sums |= x->text && !strncasecmp(x->text, "SUBTOTAL(", 9);
            else if (x->type == V_STR && x->text) {
                size_t n = strlen(x->text);
                label |= n >= 5 && !strcmp(x->text + n - 5, "Total");
            }
        }
        if (!sums || !label) continue;
        if (apply) sheet_delete(sh, 1, r);
        found++;
    }
    return found;
}

int sheet_trim_spaces(Sheet *sh, int r1, int c1, int r2, int c2, int apply)
{
    static char was[2048], now[2048];
    int found = 0;
    if (r2 > sh->maxr) r2 = sh->maxr;
    if (c2 > sh->maxc) c2 = sh->maxc;
    for (int r = r1; r <= r2; r++)
        for (int c = c1; c <= c2; c++) {
            Cell *x = sh->cells[r][c];
            if (!x || x->isf) continue;
            cell_input_text(sh, r, c, was, sizeof was);
            int m = 0;
            for (const char *p = was; *p; p++)
                if (*p != ' ' || (m && now[m - 1] != ' ')) now[m++] = *p;
            if (m && now[m - 1] == ' ') m--;
            now[m] = 0;
            if (now[0] == '=' || !strcmp(was, now)) continue; /* never turn words into a formula */
            if (apply) sheet_set_input(sh, r, c, now);
            found++;
        }
    return found;
}

static int same_key(Val a, Val b)
{
    if (a.t != b.t) return 0;
    return a.t == V_STR ? !strcasecmp(a.s, b.s) : a.t == V_EMPTY || a.n == b.n;
}

static void bold_cell(Sheet *sh, int r, int c)
{
    const Cell *x = sheet_cell(sh, r, c, 0);
    CStyle st = style_get(x ? x->style : 0);
    st.flags |= S_B;
    sheet_set_style(sh, r, c, style_intern(st));
}

static void total_row(Sheet *sh, int at, int from, int to, int c1, int c2, const u8 *sums, const char *label)
{
    sheet_set_input(sh, at, c1, label);
    bold_cell(sh, at, c1);
    for (int c = c1 + 1; c <= c2; c++) {
        if (!sums[c]) continue;
        char a[16], b[16], f[48];
        ref_str(from, c, a);
        ref_str(to, c, b);
        snprintf(f, sizeof f, "=SUBTOTAL(9,%s:%s)", a, b);
        sheet_set_input(sh, at, c, f);
    }
}

int sheet_subtotal(Sheet *sh, int r1, int c1, int r2, int c2, int apply)
{
    static u8 sums[MAXC];
    static int ends[MAXR]; /* the last row of each group */
    if (r2 > sh->maxr) r2 = sh->maxr;
    if (c2 > sh->maxc) c2 = sh->maxc;
    if (r2 <= r1 || c2 <= c1) return 0;
    int any = 0, groups = 0;
    memset(sums, 0, sizeof sums);
    for (int c = c1 + 1; c <= c2; c++) { /* a column is totalled when it holds numbers and no words */
        int numbers = 0, other = 0;
        for (int r = r1 + 1; r <= r2; r++) {
            Val v = cell_value(sh, r, c);
            numbers += v.t == V_NUM;
            other += v.t != V_NUM && v.t != V_EMPTY;
        }
        sums[c] = numbers && !other;
        any |= sums[c];
    }
    if (!any) return 0;
    for (int r = r1 + 1; r <= r2; r++)
        if (r == r2 || !same_key(cell_value(sh, r, c1), cell_value(sh, r + 1, c1))) ends[groups++] = r;
    if (sh->maxr + groups + 1 >= MAXR) return -1;
    if (!apply) return groups;
    for (int g = groups - 1; g >= 0; g--) { /* from the bottom, so the rows above stay put */
        int from = g ? ends[g - 1] + 1 : r1 + 1, to = ends[g];
        char label[96];
        Val key = cell_value(sh, from, c1);
        if (key.t == V_STR)
            snprintf(label, sizeof label, "%.80s Total", key.s);
        else if (key.t == V_NUM)
            snprintf(label, sizeof label, "%.15g Total", key.n);
        else
            snprintf(label, sizeof label, "Total");
        sheet_insert(sh, 1, to + 1);
        total_row(sh, to + 1, from, to, c1, c2, sums, label);
    }
    int last = r2 + groups;
    sheet_insert(sh, 1, last + 1);
    total_row(sh, last + 1, r1 + 1, last, c1, c2, sums, "Grand Total");
    return groups;
}

/* ------------------------------------------------------------ Flash Fill */
#define FF 256

/* the word at one end of s */
static void ff_word(const char *s, int last, char *out)
{
    const char *p = s, *start = s, *end;
    if (last) {
        end = s + strlen(s);
        while (end > s && end[-1] == ' ')
            end--;
        start = end;
        while (start > s && start[-1] != ' ')
            start--;
    } else {
        while (*p == ' ')
            p++;
        start = end = p;
        while (*end && *end != ' ')
            end++;
    }
    snprintf(out, FF, "%.*s", (int)(end - start), start);
}

static void ff_case(const char *s, int how, char *out) /* 0 upper, 1 lower, 2 proper */
{
    int i = 0, start = 1;
    for (; s[i] && i < FF - 1; i++) {
        unsigned char ch = s[i];
        out[i] = how == 0 || (how == 2 && start) ? toupper(ch) : tolower(ch);
        start = !isalpha(ch) && ch < 128;
    }
    out[i] = 0;
}

static void ff_initials(const char *s, char *out)
{
    int n = 0, start = 1;
    for (; *s && n < FF - 1; s++) {
        if (start && isalpha((unsigned char)*s)) out[n++] = toupper((unsigned char)*s);
        start = *s == ' ' || *s == '-';
    }
    out[n] = 0;
}

/* what pattern `op` makes of the source cells a (next to the column) and b (the one before that);
 * first and want are the first example's source and result, from which lengths and fixed text come */
static int ff_apply(int op, const char *a, const char *b, const char *first, const char *want, char *out)
{
    const char *at = strchr(a, '@');
    char x[FF], y[FF];
    int n = (int)strlen(want), len = (int)strlen(a);
    switch (op) {
    case 0:
    case 1:
    case 2:
        ff_case(a, op, out);
        break;
    case 3:
        ff_word(a, 0, out);
        break;
    case 4:
        ff_word(a, 1, out);
        break;
    case 5:
        ff_initials(a, out);
        break;
    case 6:
        if (!at) return 0;
        snprintf(out, FF, "%.*s", (int)(at - a), a);
        break;
    case 7:
        if (!at) return 0;
        snprintf(out, FF, "%s", at + 1);
        break;
    case 8:
    case 9:
    case 10:
    case 11:
        if (!b[0]) return 0;
        snprintf(out, FF, "%s%s%s", op & 1 ? b : a, op >= 10 ? ", " : " ", op & 1 ? a : b);
        break;
    case 12: /* first.last, as in an address */
        if (!b[0]) return 0;
        snprintf(x, FF, "%s.%s", b, a);
        ff_case(x, 1, out);
        break;
    case 13:
        ff_word(a, 0, x);
        ff_word(a, 1, y);
        if (!strcmp(x, y)) return 0;
        snprintf(out, FF, "%s, %s", y, x);
        break;
    case 14:
        snprintf(out, FF, "%.*s", n, a);
        break;
    case 15:
        snprintf(out, FF, "%s", a + (len > n ? len - n : 0));
        break;
    case 16: { /* the same text before and after each one */
        const char *in = strstr(want, first);
        if (!in || !first[0]) return 0;
        snprintf(out, FF, "%.*s%s%s", (int)(in - want), want, a, in + strlen(first));
        break;
    }
    default:
        return 0;
    }
    return 1;
}

/* a pattern may also change the capitals: as it comes, then upper, lower, proper */
static int ff_cased(int op, const char *a, const char *b, const char *first, const char *want, char *out)
{
    char t[FF];
    if (!ff_apply(op / 4, a, b, first, want, t)) return 0;
    if (op % 4)
        ff_case(t, op % 4 - 1, out);
    else
        snprintf(out, FF, "%s", t);
    return 1;
}

int sheet_flash_fill(Sheet *sh, int r, int c, int apply)
{
    if (c < 1 || r < 0 || r >= MAXR) return 0;
    char a[FF], b[FF], got[FF], first[FF], want[FF], out[FF];
    int top = r, bottom = r;
    cell_display(sh, r, c - 1, a, FF);
    if (!a[0]) return 0;
    for (; top > 0; top--) {
        cell_display(sh, top - 1, c - 1, a, FF);
        if (!a[0]) break;
    }
    for (; bottom + 1 < MAXR; bottom++) {
        cell_display(sh, bottom + 1, c - 1, a, FF);
        if (!a[0]) break;
    }
    /* try with every typed cell as an example, then again taking the top row for a heading */
    for (int from = top; from <= top + 1 && from <= bottom; from++)
        for (int op = 0; op < 17 * 4; op++) {
            int examples = 0, ok = 1;
            for (int i = from; ok && i <= bottom; i++) {
                cell_display(sh, i, c, got, FF);
                if (!got[0]) continue;
                cell_display(sh, i, c - 1, a, FF);
                b[0] = 0;
                if (c > 1) cell_display(sh, i, c - 2, b, FF);
                if (!examples++) {
                    snprintf(first, FF, "%s", a);
                    snprintf(want, FF, "%s", got);
                }
                ok = ff_cased(op, a, b, first, want, out) && !strcmp(out, got);
            }
            if (!ok || !examples) continue;
            int filled = 0;
            for (int i = from; i <= bottom; i++) {
                cell_display(sh, i, c, got, FF);
                if (got[0]) continue;
                cell_display(sh, i, c - 1, a, FF);
                b[0] = 0;
                if (c > 1) cell_display(sh, i, c - 2, b, FF);
                if (!ff_cased(op, a, b, first, want, out) || !out[0] || out[0] == '=') continue;
                if (apply) sheet_set_input(sh, i, c, out);
                filled++;
            }
            return filled;
        }
    return 0;
}

void cell_input_text(Sheet *sh, int r, int c, char *out, int n)
{
    Cell *x = sheet_cell(sh, r, c, 0);
    out[0] = 0;
    if (!x) return;
    if (x->isf)
        snprintf(out, n, "=%s", x->text);
    else if (x->type == V_NUM) {
        int nf = style_get(x->style).numfmt;
        double secs = x->num * 86400;
        /* a time of day, alone or after a date, to the whole second */
        if ((nf == NF_TIME || nf == NF_DATE || nf == NF_LONGDATE) &&
            (x->num != floor(x->num) || (nf == NF_TIME && x->num == 0)) && x->num >= 0 && x->num < 2958466 &&
            (x->num < 1 || x->num >= 367) && fabs(secs - floor(secs + 0.5)) < 0.001) {
            long t = (long)fmod(floor(secs + 0.5), 86400);
            char when[16];
            int len = snprintf(when, sizeof when, "%ld:%02ld", t / 3600, t / 60 % 60);
            if (t % 60) snprintf(when + len, sizeof when - len, ":%02ld", t % 60);
            if (x->num < 1)
                snprintf(out, n, "%s", when);
            else {
                int y, m, d;
                serial_to_ymd(floor(x->num), &y, &m, &d);
                snprintf(out, n, "%d/%d/%d %s", m, d, y, when);
            }
        } else if ((nf == NF_DATE || nf == NF_LONGDATE) && x->num == floor(x->num) && x->num >= 367 &&
                   x->num < 2958466) {
            int y, m, d;
            serial_to_ymd(x->num, &y, &m, &d);
            snprintf(out, n, "%d/%d/%d", m, d, y); /* shown, and typed back, as a date */
        } else if (style_get(x->style).numfmt == NF_PERCENT0 || style_get(x->style).numfmt == NF_PERCENT2)
            snprintf(out, n, "%.10g%%", x->num * 100);
        else
            snprintf(out, n, "%.15g", x->num);
    } else if (x->type == V_BOOL)
        snprintf(out, n, "%s", x->num != 0 ? "TRUE" : "FALSE");
    else if (x->type == V_ERR)
        snprintf(out, n, "%s", x->text ? x->text : "#N/A");
    else if (x->type == V_STR) {
        const char *t = x->text ? x->text : "";
        double d;
        int pct;
        if (parse_number(t, &d, &pct) || parse_time(t, &d) || parse_date(t, &d) || parse_datetime(t, &d) ||
            parse_fraction(t, &d) || t[0] == '=')
            snprintf(out, n, "'%s", t);
        else
            snprintf(out, n, "%s", t);
    }
}

/* ------------------------------------------- formula text rewriting */
typedef int (*RefFn)(void *ctx, int *r, int *c, int rabs, int cabs, int has_sheet, const char *sheetname, int sheetlen);

static const char *ref_text, *ref_from, *ref_to; /* the formula, and the reference now being looked at */
static const char *ref_prefix; /* set by a callback to replace the "Sheet!" in front; "" takes it away */

/* walk refs in a formula and rewrite them */
/* where one end of a whole column or row goes. It is asked about cells at both ends of the line: if only some move,
 * the line has not moved; if it is deleted, the next one inwards takes its place */
static int whole_moved(int (*fn)(void *, int *, int *, int, int, const char *, int), void *ctx, int kind, int *at,
                       int money, int inwards, int span, const char *sheet, int sl)
{
    for (int step = 0; step <= span && step < MAXR; step++) {
        int here = *at + inwards * step, got[2], ok[2];
        for (int k = 0; k < 2; k++) {
            int far = k ? (kind == 1 ? MAXR - 1 : MAXC - 1) : 0;
            int r = kind == 1 ? far : here, c = kind == 1 ? here : far;
            ok[k] = fn(ctx, &r, &c, kind == 2 && money, kind == 1 && money, sheet, sl) == 0;
            got[k] = kind == 1 ? c : r;
        }
        if (!ok[0] && !ok[1]) continue;
        *at = ok[0] && ok[1] ? (got[0] == got[1] ? got[0] : here) : ok[0] ? got[0] : got[1];
        return 1;
    }
    return 0;
}

static void rewrite_refs(const char *src, char *out, int n,
                         int (*fn)(void *, int *, int *, int, int, const char *, int), void *ctx)
{
    int o = 0;
    const char *p = src;
    int in_str = 0;
    char cur_sheet[32];
    int cur_len = 0;
    while (*p && o < n - 12) {
        if (*p == '"') {
            in_str = !in_str;
            out[o++] = *p++;
            continue;
        }
        if (in_str) {
            out[o++] = *p++;
            continue;
        }
        int boundary = p == src || !(isalnum((unsigned char)p[-1]) || p[-1] == '_' || p[-1] == '.' || p[-1] == '$');
        const char *we;
        int wf, wt, wm[2];
        if (boundary && (isalpha((unsigned char)*p) || *p == '$' || *p == '\'' ||
                         (isdigit((unsigned char)*p) && whole_ref(p, &we, &wf, &wt, wm)))) {
            const char *q = p;
            int before_prefix = o;
            int quoted = 0;
            if (*q == '\'') { /* 'Sheet name'! */
                const char *e = strchr(q + 1, '\'');
                if (e && e[1] == '!') {
                    int plen = (int)(e - q + 2);
                    if (o + plen >= n) break;
                    cur_len = e - q - 1 < 31 ? (int)(e - q - 1) : 31;
                    memcpy(cur_sheet, q + 1, cur_len);
                    cur_sheet[cur_len] = 0;
                    memcpy(out + o, q, plen);
                    o += plen;
                    p = e + 2;
                    quoted = 1;
                } else {
                    out[o++] = *p++;
                    continue;
                }
            }
            (void)quoted;
            q = p;
            /* sheet prefix Name! */
            const char *e = q;
            while (isalnum((unsigned char)*e) || *e == '_' || *e == '.')
                e++;
            const char *sheet_prefix = NULL;
            int sl = 0;
            if (*e == '!' && e > q) {
                int plen = (int)(e - q + 1);
                if (o + plen >= n) break;
                sheet_prefix = q;
                sl = (int)(e - q);
                memcpy(out + o, q, plen);
                o += plen;
                q = e + 1;
                p = q;
            } else if (quoted) {
                sheet_prefix = cur_sheet;
                sl = cur_len;
            }
            int wk = whole_ref(q, &we, &wf, &wt, wm);
            if (wk) {
                ref_text = src, ref_from = q, ref_to = we, ref_prefix = NULL;
                int end[2] = {wf, wt}, good = 1;
                for (int k = 0; k < 2; k++)
                    good &= whole_moved(fn, ctx, wk, &end[k], wm[k], k ? -1 : 1, abs(wt - wf), sheet_prefix, sl);
                int w;
                if (!good)
                    w = snprintf(out + o, n - o, "#REF!");
                else if (wk == 2)
                    w = snprintf(out + o, n - o, "%s%d:%s%d", wm[0] ? "$" : "", end[0] + 1, wm[1] ? "$" : "",
                                 end[1] + 1);
                else {
                    char c1[8], c2[8];
                    col_name(end[0], c1);
                    col_name(end[1], c2);
                    w = snprintf(out + o, n - o, "%s%s:%s%s", wm[0] ? "$" : "", c1, wm[1] ? "$" : "", c2);
                }
                if (w > 0) o += (o + w < n) ? w : (n - 1 - o);
                p = we;
                continue;
            }
            const char *t = q;
            int ca = 0, ra = 0, col = 0, nl = 0, row = 0;
            if (*t == '$') {
                ca = 1;
                t++;
            }
            const char *cs = t;
            while (isalpha((unsigned char)*t) && nl < 3) {
                col = col * 26 + (toupper(*t) - 'A' + 1);
                t++;
                nl++;
            }
            if (nl && !isalpha((unsigned char)*t)) {
                if (*t == '$') {
                    ra = 1;
                    t++;
                }
                if (isdigit((unsigned char)*t)) {
                    row = atoi(t);
                    while (isdigit((unsigned char)*t))
                        t++;
                    if (!isalnum((unsigned char)*t) && *t != '(' && *t != '_') {
                        int r = row - 1, c = col - 1;
                        int w = 0;
                        ref_text = src, ref_from = q, ref_to = t, ref_prefix = NULL;
                        if (fn(ctx, &r, &c, ra, ca, sheet_prefix, sl) == 0) {
                            if (ref_prefix) {
                                o = before_prefix;
                                w = snprintf(out + o, n - o, "%s", ref_prefix);
                                if (w > 0) o += (o + w < n) ? w : (n - 1 - o);
                            }
                            char tmp[32];
                            col_name(c, tmp);
                            w = snprintf(out + o, n - o, "%s%s%s%d", ca ? "$" : "", tmp, ra ? "$" : "", r + 1);
                        } else
                            w = snprintf(out + o, n - o, "#REF!");
                        if (w > 0) o += (o + w < n) ? w : (n - 1 - o);
                        p = t;
                        continue;
                    }
                }
            }
            (void)cs;
            if (!sheet_prefix) {
                out[o++] = *p++;
            } else
                p = q;
            if (sheet_prefix && quoted) { /* already copied */
            }
            continue;
        }
        out[o++] = *p++;
    }
    out[o < n ? o : n - 1] = 0;
}

typedef struct {
    int dr, dc;
} ShiftCtx;
static int shift_fn(void *ctx, int *r, int *c, int ra, int ca, const char *sn, int sl)
{
    (void)sn;
    (void)sl;
    ShiftCtx *s = ctx;
    if (!ra) *r += s->dr;
    if (!ca) *c += s->dc;
    return (*r < 0 || *c < 0 || *r >= MAXR || *c >= MAXC) ? -1 : 0;
}

/* rewrite_refs into a buffer that always fits: "A1" can grow to a reference of at most 12 characters */
static char *rewrite_dup(const char *src, int (*fn)(void *, int *, int *, int, int, const char *, int), void *ctx)
{
    size_t n = strlen(src) * 24 + 128; /* "A1" can also gain a sheet name */
    char *out = malloc(n);
    if (!out) return NULL;
    rewrite_refs(src, out, (int)n, fn, ctx);
    char *fit = realloc(out, strlen(out) + 1);
    return fit ? fit : out;
}

char *shift_formula(const char *src, int dr, int dc)
{
    ShiftCtx s = {dr, dc};
    return rewrite_dup(src, shift_fn, &s);
}

typedef struct {
    int sheet;
    Sheet *home;
    int is_row, at, delta;
} InsCtx;
static int ins_fn(void *ctx, int *r, int *c, int ra, int ca, const char *sn, int sl)
{
    (void)ra;
    (void)ca;
    InsCtx *x = ctx;
    Sheet *target = x->home;
    if (sn) {
        target = NULL;
        for (int i = 0; i < B.n; i++)
            if ((int)strlen(B.s[i]->name) == sl && !strncasecmp(B.s[i]->name, sn, sl)) target = B.s[i];
    }
    if (target != B.s[x->sheet]) return 0;
    int *v = x->is_row ? r : c;
    if (x->delta > 0) {
        if (*v >= x->at) {
            if (*v + 1 >= (x->is_row ? MAXR : MAXC)) return -1;
            *v += 1;
        }
    } else {
        if (*v == x->at) return -1;
        if (*v > x->at) *v -= 1;
    }
    return 0;
}

void adjust_for_insert(int sheet, int is_row, int at, int delta)
{
    for (int si = 0; si < B.n; si++) {
        Sheet *sh = B.s[si];
        for (int r = 0; r < MAXR; r++)
            for (int c = 0; c < MAXC; c++) {
                Cell *x = sh->cells[r][c];
                if (!x || !x->isf || !x->text) continue;
                InsCtx ctx = {sheet, sh, is_row, at, delta};
                char *nt = rewrite_dup(x->text, ins_fn, &ctx);
                if (nt) {
                    free(x->text);
                    x->text = nt;
                }
            }
        for (int i = 0; i < sh->nrule; i++) {
            if (sh->rules[i].type != RULE_FORMULA) continue;
            InsCtx ctx = {sheet, sh, is_row, at, delta};
            char *nt = rewrite_dup(rule_formula((int)sh->rules[i].val), ins_fn, &ctx);
            int kept = nt ? rule_formula_keep(nt) : 0;
            if (kept) sh->rules[i].val = kept;
            free(nt);
        }
    }
}

/* a row or column span after one is added at (by 1) or taken from (by -1) */
static int shift_span(s16 *lo, s16 *hi, int at, int by)
{
    if (by > 0) {
        if (*lo >= at) (*lo)++;
        if (*hi >= at) (*hi)++;
    } else {
        if (*lo > at) (*lo)--;
        if (*hi >= at) (*hi)--;
    }
    return *hi >= *lo;
}

static void shift_names(int sheet, int is_row, int at, int by)
{
    for (int i = B.nnames - 1; i >= 0; i--) {
        Name *n = &B.names[i];
        if (n->sheet == sheet && !shift_span(is_row ? &n->r1 : &n->c1, is_row ? &n->r2 : &n->c2, at, by))
            name_remove(i);
    }
    for (int i = B.nwatch - 1; i >= 0; i--) { /* and the watched cells follow theirs */
        Watch *q = &B.watch[i];
        if (strcmp(q->sheet, B.s[sheet]->name)) continue;
        s16 one = (s16)(is_row ? q->r : q->c), two = one;
        if (!shift_span(&one, &two, at, by))
            memmove(q, q + 1, (--B.nwatch - i) * sizeof *q);
        else if (is_row)
            q->r = one;
        else
            q->c = one;
    }
}

static void shift_extras(Sheet *sh, int is_row, int at, int by)
{
    int k = 0;
    for (int i = 0; i < sh->nmerge; i++) {
        Merge m = sh->merges[i];
        if (shift_span(is_row ? &m.r1 : &m.c1, is_row ? &m.r2 : &m.c2, at, by) && (m.r2 > m.r1 || m.c2 > m.c1))
            sh->merges[k++] = m;
    }
    sh->nmerge = k;
    k = 0;
    for (int i = 0; i < sh->nrule; i++) {
        Rule m = sh->rules[i];
        if (shift_span(is_row ? &m.r1 : &m.c1, is_row ? &m.r2 : &m.c2, at, by)) sh->rules[k++] = m;
    }
    sh->nrule = k;
    k = 0;
    for (int i = 0; i < sh->nnotes; i++) {
        Note m = sh->notes[i];
        s16 *v = is_row ? &m.r : &m.c;
        if (by < 0 && *v == at) continue;
        if (*v >= at) *v += by;
        sh->notes[k++] = m;
    }
    sh->nnotes = k;
    k = 0;
    for (int i = 0; i < sh->nlinks; i++) {
        Link m = sh->links[i];
        s16 *v = is_row ? &m.r : &m.c;
        if (by < 0 && *v == at) continue;
        if (*v >= at) *v += by;
        sh->links[k++] = m;
    }
    sh->nlinks = k;
    k = 0;
    for (int i = 0; i < sh->nsparks; i++) {
        Spark m = sh->sparks[i];
        s16 *v = is_row ? &m.r : &m.c;
        if (by < 0 && *v == at) continue;
        if (*v >= at) *v += by;
        if (shift_span(is_row ? &m.r1 : &m.c1, is_row ? &m.r2 : &m.c2, at, by)) sh->sparks[k++] = m;
    }
    sh->nsparks = k;
    k = 0;
    for (int i = 0; i < sh->nlists; i++) {
        PickList m = sh->lists[i];
        if (shift_span(is_row ? &m.r1 : &m.c1, is_row ? &m.r2 : &m.c2, at, by)) sh->lists[k++] = m;
    }
    sh->nlists = k;
    /* what is printed and filtered moves with its cells as well */
    if (sh->nparea) {
        Merge m = sh->parea[0];
        if (shift_span(is_row ? &m.r1 : &m.c1, is_row ? &m.r2 : &m.c2, at, by))
            sh->parea[0] = m;
        else
            sh->nparea = 0;
    }
    if (sh->nafilter) {
        Merge m = sh->afilter[0];
        if (!is_row && at <= m.c2) sh->fcrit[0] = 0; /* it counts columns from the range's left edge */
        if (shift_span(is_row ? &m.r1 : &m.c1, is_row ? &m.r2 : &m.c2, at, by))
            sh->afilter[0] = m;
        else
            sh->nafilter = 0;
    }
    int *first = is_row ? &sh->trow : &sh->tcol, *count = is_row ? &sh->ntrows : &sh->ntcols;
    if (*count) {
        s16 lo = (s16)*first, hi = (s16)(*first + *count - 1);
        if (shift_span(&lo, &hi, at, by))
            *first = lo, *count = hi - lo + 1;
        else
            *count = 0;
    }
}

/* ------------------------------------------- moving a block */
typedef struct {
    int r1, c1, r2, c2, dr, dc;
    Sheet *from, *to;
    Sheet *home, *lands; /* where the formula being rewritten is, and where it will be */
    char prefix[40];
} MoveCtx;

/* a plain "$A$1" at s: fills in the cell and returns 1 */
static int plain_ref(const char *s, int *r, int *c)
{
    int col = 0, row = 0, nl = 0;
    if (*s == '$') s++;
    for (; isalpha((unsigned char)*s) && nl < 3; s++, nl++)
        col = col * 26 + (toupper((unsigned char)*s) - 'A' + 1);
    if (*s == '$') s++;
    if (!nl || !isdigit((unsigned char)*s)) return 0;
    row = atoi(s);
    *r = row - 1;
    *c = col - 1;
    return 1;
}

static int in_block(const MoveCtx *m, int r, int c)
{
    return r >= m->r1 && r <= m->r2 && c >= m->c1 && c <= m->c2;
}

static int move_fn(void *ctx, int *r, int *c, int ra, int ca, const char *sn, int sl)
{
    (void)ra;
    (void)ca;
    MoveCtx *m = ctx;
    int other_r, other_c, both = 1;
    if (*ref_to == ':' && plain_ref(ref_to + 1, &other_r, &other_c)) /* the start of a range */
        both = in_block(m, other_r, other_c);
    else if (ref_from > ref_text && ref_from[-1] == ':') { /* its end: the sheet is named at the start */
        const char *b = ref_from - 1;
        while (b > ref_text && (isalnum((unsigned char)b[-1]) || b[-1] == '$'))
            b--;
        if (!plain_ref(b, &other_r, &other_c)) return 0;
        both = in_block(m, other_r, other_c);
        if (b > ref_text && b[-1] == '!') {
            const char *e = b - 1, *f = e;
            if (f > ref_text && f[-1] == '\'') {
                e = --f;
                while (f > ref_text && f[-1] != '\'')
                    f--;
            } else
                while (f > ref_text && (isalnum((unsigned char)f[-1]) || f[-1] == '_' || f[-1] == '.'))
                    f--;
            sn = f;
            sl = (int)(e - f);
        }
    }
    Sheet *target = m->home;
    if (sn) {
        target = NULL;
        for (int i = 0; i < B.n; i++)
            if ((int)strlen(B.s[i]->name) == sl && !strncasecmp(B.s[i]->name, sn, sl)) target = B.s[i];
    }
    if (!target) return 0;
    /* a range follows only when all of it is carried off */
    int moved = target == m->from && both && in_block(m, *r, *c);
    Sheet *now = moved ? m->to : target;
    if (moved) {
        *r += m->dr;
        *c += m->dc;
    }
    if (ref_from > ref_text && ref_from[-1] == ':') return 0; /* a range names its sheet once, in front */
    int named = ref_from > ref_text && ref_from[-1] == '!';
    if (named ? now != target : now != m->lands) {
        int quote = isdigit((unsigned char)now->name[0]);
        for (const char *q = now->name; *q; q++)
            if (!isalnum((unsigned char)*q) && *q != '_') quote = 1;
        if (now == m->lands)
            m->prefix[0] = 0;
        else
            snprintf(m->prefix, sizeof m->prefix, quote ? "'%s'!" : "%s!", now->name);
        ref_prefix = m->prefix;
    }
    return 0;
}

/* a rectangle that lies wholly inside the block goes with it */
static void move_rect(const MoveCtx *m, s16 *r1, s16 *c1, s16 *r2, s16 *c2)
{
    if (!in_block(m, *r1, *c1) || !in_block(m, *r2, *c2)) return;
    *r1 += m->dr, *r2 += m->dr;
    *c1 += m->dc, *c2 += m->dc;
}

/* take the entries lying wholly in the block to the other sheet, as far as it has room */
#define CARRY(arr, count, max, type)                                                                                   \
    do {                                                                                                               \
        int k_ = 0;                                                                                                    \
        for (int i = 0; i < from->count; i++) {                                                                        \
            type e = from->arr[i];                                                                                     \
            if (!in_block(&m, e.r1, e.c1) || !in_block(&m, e.r2, e.c2)) {                                              \
                from->arr[k_++] = e;                                                                                   \
                continue;                                                                                              \
            }                                                                                                          \
            move_rect(&m, &e.r1, &e.c1, &e.r2, &e.c2);                                                                 \
            if (from == to)                                                                                            \
                from->arr[k_++] = e;                                                                                   \
            else if (to->count < max)                                                                                  \
                to->arr[to->count++] = e;                                                                              \
        }                                                                                                              \
        from->count = k_;                                                                                              \
    } while (0)

void sheet_move(Sheet *from, int r1, int c1, int r2, int c2, Sheet *to, int to_r, int to_c)
{
    int si = -1, di = -1;
    for (int i = 0; i < B.n; i++) {
        if (B.s[i] == from) si = i;
        if (B.s[i] == to) di = i;
    }
    MoveCtx m = {r1, c1, r2, c2, to_r - r1, to_c - c1, from, to, NULL, NULL, ""};
    int h = r2 - r1 + 1, w = c2 - c1 + 1;
    if (si < 0 || di < 0 || (from == to && !m.dr && !m.dc) || to_r < 0 || to_c < 0 || to_r + h > MAXR ||
        to_c + w > MAXC)
        return;
    Cell **held = calloc((size_t)h * w, sizeof *held);
    if (!held) return;
    for (int i = 0; i < B.n; i++) { /* formulas everywhere first, while cells are where they say */
        m.home = B.s[i];
        for (int r = 0; r < MAXR; r++)
            for (int c = 0; c < MAXC; c++) {
                Cell *x = B.s[i]->cells[r][c];
                if (!x || !x->isf || !x->text) continue;
                m.lands = m.home == from && in_block(&m, r, c) ? to : m.home;
                char *nt = rewrite_dup(x->text, move_fn, &m);
                if (nt) {
                    free(x->text);
                    x->text = nt;
                }
            }
    }
    for (int i = 0; i < h; i++)
        for (int j = 0; j < w; j++) {
            held[i * w + j] = from->cells[r1 + i][c1 + j];
            from->cells[r1 + i][c1 + j] = NULL;
        }
    for (int i = 0; i < h; i++)
        for (int j = 0; j < w; j++) {
            cell_free(to->cells[to_r + i][to_c + j]); /* what was there is written over */
            to->cells[to_r + i][to_c + j] = held[i * w + j];
        }
    free(held);

    /* comments, merges and the like go too; comments under the block are dropped */
    int k = 0;
    for (int i = 0; i < to->nnotes; i++) {
        Note n = to->notes[i];
        int leaving = from == to && in_block(&m, n.r, n.c);
        if (!leaving && n.r >= to_r && n.r < to_r + h && n.c >= to_c && n.c < to_c + w) continue;
        to->notes[k++] = n;
    }
    to->nnotes = k;
    k = 0;
    for (int i = 0; i < from->nnotes; i++) {
        Note n = from->notes[i];
        if (!in_block(&m, n.r, n.c)) {
            from->notes[k++] = n;
            continue;
        }
        n.r += m.dr, n.c += m.dc;
        if (from == to)
            from->notes[k++] = n;
        else if (to->nnotes < MAXNOTES)
            to->notes[to->nnotes++] = n;
    }
    from->nnotes = k;
    k = 0;
    for (int i = 0; i < to->nlinks; i++) {
        Link n = to->links[i];
        int leaving = from == to && in_block(&m, n.r, n.c);
        if (!leaving && n.r >= to_r && n.r < to_r + h && n.c >= to_c && n.c < to_c + w) continue;
        to->links[k++] = n;
    }
    to->nlinks = k;
    k = 0;
    for (int i = 0; i < from->nlinks; i++) {
        Link n = from->links[i];
        if (!in_block(&m, n.r, n.c)) {
            from->links[k++] = n;
            continue;
        }
        n.r += m.dr, n.c += m.dc;
        if (from == to)
            from->links[k++] = n;
        else if (to->nlinks < MAXLINKS)
            to->links[to->nlinks++] = n;
    }
    from->nlinks = k;
    k = 0;
    for (int i = 0; i < to->nsparks; i++) { /* what the block lands on goes */
        Spark n = to->sparks[i];
        int leaving = from == to && in_block(&m, n.r, n.c);
        if (!leaving && n.r >= to_r && n.r < to_r + h && n.c >= to_c && n.c < to_c + w) continue;
        to->sparks[k++] = n;
    }
    to->nsparks = k;
    k = 0;
    for (int i = 0; i < from->nsparks; i++) {
        Spark n = from->sparks[i];
        int cell = in_block(&m, n.r, n.c), data = in_block(&m, n.r1, n.c1) && in_block(&m, n.r2, n.c2);
        if (data) {
            int a = n.r1, b = n.c1, c = n.r2, d = n.c2;
            move_rect(&m, &n.r1, &n.c1, &n.r2, &n.c2);
            if (from != to && !cell) n.r1 = a, n.c1 = b, n.r2 = c, n.c2 = d; /* it stays with its sheet */
        }
        if (cell) n.r += m.dr, n.c += m.dc;
        if (cell && from != to) {
            if (data && to->nsparks < MAXSPARKS) to->sparks[to->nsparks++] = n;
            continue;
        }
        from->sparks[k++] = n;
    }
    from->nsparks = k;
    k = 0;
    for (int i = 0; i < to->nmerge; i++) { /* what the block lands on is unmerged, or two merges would overlap */
        Merge n = to->merges[i];
        int leaving = from == to && in_block(&m, n.r1, n.c1) && in_block(&m, n.r2, n.c2);
        if (!leaving && n.r2 >= to_r && n.r1 < to_r + h && n.c2 >= to_c && n.c1 < to_c + w) continue;
        to->merges[k++] = n;
    }
    to->nmerge = k;
    CARRY(merges, nmerge, MAXMERGE, Merge);
    CARRY(rules, nrule, MAXRULES, Rule);
    CARRY(lists, nlists, MAXLISTS, PickList);
    for (int i = 0; i < B.nnames; i++) {
        Name *n = &B.names[i];
        if (n->sheet != si || !in_block(&m, n->r1, n->c1) || !in_block(&m, n->r2, n->c2)) continue;
        move_rect(&m, &n->r1, &n->c1, &n->r2, &n->c2);
        n->sheet = di;
    }
    for (int i = 0; i < B.n; i++)
        for (int j = 0; j < B.s[i]->nchart; j++) {
            Chart *ch = &B.s[i]->charts[j];
            if (ch->sheet == si && in_block(&m, ch->r1, ch->c1) && in_block(&m, ch->r2, ch->c2)) {
                ch->r1 += m.dr, ch->r2 += m.dr, ch->c1 += m.dc, ch->c2 += m.dc;
                ch->sheet = di;
            }
        }
    sheet_extent(from);
    sheet_extent(to);
}

void sheet_insert(Sheet *sh, int is_row, int at)
{
    int si = 0;
    for (int i = 0; i < B.n; i++)
        if (B.s[i] == sh) si = i;
    shift_names(si, is_row, at, 1);
    if (is_row) {
        for (int c = 0; c < MAXC; c++) {
            free(NULL);
            cell_free(sh->cells[MAXR - 1][c]);
        }
        for (int r = MAXR - 1; r > at; r--) {
            memcpy(sh->cells[r], sh->cells[r - 1], sizeof sh->cells[r]);
            sh->rowh[r] = sh->rowh[r - 1];
        }
        memmove(sh->rbreak + at + 1, sh->rbreak + at, MAXR - 1 - at);
        sh->rbreak[at] = 0;
        memmove(sh->rlevel + at + 1, sh->rlevel + at, MAXR - 1 - at);
        sh->rlevel[at] = at && at + 1 < MAXR && sh->rlevel[at - 1] && sh->rlevel[at + 1] ? sh->rlevel[at - 1] : 0;
        memset(sh->cells[at], 0, sizeof sh->cells[at]);
        sh->rowh[at] = sh->defh;
    } else {
        for (int r = 0; r < MAXR; r++) {
            cell_free(sh->cells[r][MAXC - 1]);
            for (int c = MAXC - 1; c > at; c--)
                sh->cells[r][c] = sh->cells[r][c - 1];
            sh->cells[r][at] = NULL;
        }
        for (int c = MAXC - 1; c > at; c--)
            sh->colw[c] = sh->colw[c - 1], sh->hidw[c] = sh->hidw[c - 1];
        sh->colw[at] = sh->defw, sh->hidw[at] = 0;
        memmove(sh->cbreak + at + 1, sh->cbreak + at, MAXC - 1 - at);
        sh->cbreak[at] = 0;
        memmove(sh->clevel + at + 1, sh->clevel + at, MAXC - 1 - at);
        sh->clevel[at] = at && at + 1 < MAXC && sh->clevel[at - 1] && sh->clevel[at + 1] ? sh->clevel[at - 1] : 0;
    }
    adjust_for_insert(si, is_row, at, 1);
    shift_extras(sh, is_row, at, 1);
    sheet_extent(sh);
    book_touch();
}

void sheet_delete(Sheet *sh, int is_row, int at)
{
    int si = 0;
    for (int i = 0; i < B.n; i++)
        if (B.s[i] == sh) si = i;
    shift_names(si, is_row, at, -1);
    if (is_row) {
        for (int c = 0; c < MAXC; c++)
            cell_free(sh->cells[at][c]);
        for (int r = at; r < MAXR - 1; r++) {
            memcpy(sh->cells[r], sh->cells[r + 1], sizeof sh->cells[r]);
            sh->rowh[r] = sh->rowh[r + 1];
        }
        memset(sh->cells[MAXR - 1], 0, sizeof sh->cells[0]);
        sh->rowh[MAXR - 1] = sh->defh;
        memmove(sh->rbreak + at, sh->rbreak + at + 1, MAXR - 1 - at);
        sh->rbreak[MAXR - 1] = 0;
        memmove(sh->rlevel + at, sh->rlevel + at + 1, MAXR - 1 - at);
        sh->rlevel[MAXR - 1] = 0;
    } else {
        for (int r = 0; r < MAXR; r++) {
            cell_free(sh->cells[r][at]);
            for (int c = at; c < MAXC - 1; c++)
                sh->cells[r][c] = sh->cells[r][c + 1];
            sh->cells[r][MAXC - 1] = NULL;
        }
        for (int c = at; c < MAXC - 1; c++)
            sh->colw[c] = sh->colw[c + 1], sh->hidw[c] = sh->hidw[c + 1];
        sh->colw[MAXC - 1] = sh->defw, sh->hidw[MAXC - 1] = 0;
        memmove(sh->cbreak + at, sh->cbreak + at + 1, MAXC - 1 - at);
        sh->cbreak[MAXC - 1] = 0;
        memmove(sh->clevel + at, sh->clevel + at + 1, MAXC - 1 - at);
        sh->clevel[MAXC - 1] = 0;
    }
    adjust_for_insert(si, is_row, at, -1);
    shift_extras(sh, is_row, at, -1);
    sheet_extent(sh);
    book_touch();
}

/* ---- inserting or deleting just some cells, the rest of their column or row closing up or making room */
typedef struct {
    Sheet *sh, *home;
    int down, at, n, lo, hi, del; /* cells move along rows when down, within columns (or rows) lo..hi */
} ShiftCells;

/* what becomes of a rectangle: 0 unchanged or moved, -1 gone. One that is wider than the band stays as it is */
static int shift_rect(const ShiftCells *x, int *r1, int *c1, int *r2, int *c2)
{
    int *a = x->down ? r1 : c1, *b = x->down ? r2 : c2;
    if ((x->down ? *c1 : *r1) < x->lo || (x->down ? *c2 : *r2) > x->hi) return 0;
    if (!x->del) {
        if (*a >= x->at) *a += x->n;
        if (*b >= x->at) *b += x->n;
        return *b >= (x->down ? MAXR : MAXC) ? -1 : 0;
    }
    int end = x->at + x->n - 1;
    if (*a >= x->at && *b <= end) return -1;
    *a = *a > end ? *a - x->n : *a >= x->at ? x->at : *a;
    *b = *b > end ? *b - x->n : *b >= x->at ? x->at - 1 : *b;
    return 0;
}

static int cells_fn(void *ctx, int *r, int *c, int ra, int ca, const char *sn, int sl)
{
    (void)ra;
    (void)ca;
    ShiftCells *x = ctx;
    int r1 = *r, c1 = *c, r2 = *r, c2 = *c, or_, oc, end = 0;
    if (*ref_to == ':' && plain_ref(ref_to + 1, &or_, &oc)) /* the start of a range */
        r2 = or_, c2 = oc;
    else if (ref_from > ref_text && ref_from[-1] == ':') { /* its end: the sheet is named at the start */
        const char *b = ref_from - 1;
        while (b > ref_text && (isalnum((unsigned char)b[-1]) || b[-1] == '$'))
            b--;
        if (!plain_ref(b, &or_, &oc)) return 0;
        r1 = or_, c1 = oc, end = 1;
        if (b > ref_text && b[-1] == '!') {
            const char *e = b - 1, *f = e;
            if (f > ref_text && f[-1] == '\'') {
                e = --f;
                while (f > ref_text && f[-1] != '\'')
                    f--;
            } else
                while (f > ref_text && (isalnum((unsigned char)f[-1]) || f[-1] == '_' || f[-1] == '.'))
                    f--;
            sn = f;
            sl = (int)(e - f);
        }
    }
    Sheet *target = x->home;
    if (sn) {
        target = NULL;
        for (int i = 0; i < B.n; i++)
            if ((int)strlen(B.s[i]->name) == sl && !strncasecmp(B.s[i]->name, sn, sl)) target = B.s[i];
    }
    if (target != x->sh) return 0;
    if (shift_rect(x, &r1, &c1, &r2, &c2)) return -1;
    *r = end ? r2 : r1;
    *c = end ? c2 : c1;
    return 0;
}

#define SHIFT_LIST(arr, count)                                                                                         \
    do {                                                                                                               \
        int k_ = 0;                                                                                                    \
        for (int i = 0; i < sh->count; i++) {                                                                          \
            int r1_ = sh->arr[i].r1, c1_ = sh->arr[i].c1, r2_ = sh->arr[i].r2, c2_ = sh->arr[i].c2;                    \
            if (shift_rect(&x, &r1_, &c1_, &r2_, &c2_)) continue;                                                      \
            sh->arr[k_] = sh->arr[i];                                                                                  \
            sh->arr[k_].r1 = r1_, sh->arr[k_].c1 = c1_, sh->arr[k_].r2 = r2_, sh->arr[k_].c2 = c2_;                    \
            k_++;                                                                                                      \
        }                                                                                                              \
        sh->count = k_;                                                                                                \
    } while (0)

int sheet_shift_cells(Sheet *sh, int r1, int c1, int r2, int c2, int down, int del, int test_only)
{
    ShiftCells x = {sh, NULL, down, down ? r1 : c1, down ? r2 - r1 + 1 : c2 - c1 + 1, down ? c1 : r1, down ? c2 : r2,
                    del};
    int len = down ? MAXR : MAXC;
    for (int i = 0; i < sh->nmerge; i++) { /* a merged cell cut in half cannot be moved */
        const Merge *m = &sh->merges[i];
        int a = down ? m->r1 : m->c1, b = down ? m->r2 : m->c2, p = down ? m->c1 : m->r1, q = down ? m->c2 : m->r2;
        (void)a;
        if (b >= x.at && q >= x.lo && p <= x.hi && (p < x.lo || q > x.hi)) return 0;
    }
    if (!del) /* nothing may be pushed off the edge */
        for (int k = x.lo; k <= x.hi; k++)
            for (int i = len - x.n; i < len; i++) {
                Cell *e = down ? sh->cells[i][k] : sh->cells[k][i];
                if (e && (e->isf || e->type != V_EMPTY)) return 0;
            }
    if (test_only) return 1;
    for (int si = 0; si < B.n; si++) {
        x.home = B.s[si];
        for (int r = 0; r < MAXR; r++)
            for (int c = 0; c < MAXC; c++) {
                Cell *e = B.s[si]->cells[r][c];
                if (!e || !e->isf || !e->text) continue;
                char *nt = rewrite_dup(e->text, cells_fn, &x);
                if (nt) {
                    free(e->text);
                    e->text = nt;
                }
            }
    }
    for (int k = x.lo; k <= x.hi; k++) {
#define AT(i) (*(down ? &sh->cells[i][k] : &sh->cells[k][i]))
        if (del) {
            for (int i = x.at; i < x.at + x.n; i++)
                cell_free(AT(i)), AT(i) = NULL;
            for (int i = x.at + x.n; i < len; i++)
                AT(i - x.n) = AT(i), AT(i) = NULL;
        } else {
            for (int i = len - x.n; i < len; i++)
                cell_free(AT(i)), AT(i) = NULL;
            for (int i = len - x.n - 1; i >= x.at; i--)
                AT(i + x.n) = AT(i), AT(i) = NULL;
        }
#undef AT
    }
    int k = 0;
    for (int i = 0; i < sh->nnotes; i++) {
        Note q = sh->notes[i];
        int a = q.r, b = q.c, c = q.r, d = q.c;
        if (shift_rect(&x, &a, &b, &c, &d)) continue;
        q.r = a, q.c = b;
        sh->notes[k++] = q;
    }
    sh->nnotes = k;
    k = 0;
    for (int i = 0; i < sh->nlinks; i++) {
        Link q = sh->links[i];
        int a = q.r, b = q.c, c = q.r, d = q.c;
        if (shift_rect(&x, &a, &b, &c, &d)) continue;
        q.r = a, q.c = b;
        sh->links[k++] = q;
    }
    sh->nlinks = k;
    k = 0;
    for (int i = 0; i < sh->nsparks; i++) {
        Spark q = sh->sparks[i];
        int a = q.r, b = q.c, c = q.r, d = q.c, e = q.r1, f = q.c1, g = q.r2, h = q.c2;
        if (shift_rect(&x, &a, &b, &c, &d)) continue;
        q.r = a, q.c = b;
        if (!shift_rect(&x, &e, &f, &g, &h)) q.r1 = e, q.c1 = f, q.r2 = g, q.c2 = h;
        sh->sparks[k++] = q;
    }
    sh->nsparks = k;
    SHIFT_LIST(merges, nmerge);
    SHIFT_LIST(parea, nparea);
    SHIFT_LIST(afilter, nafilter);
    if (sh->ntrows && x.down && x.lo == 0 && x.hi == MAXC - 1) { /* whole rows moved */
        int r1 = sh->trow, r2 = r1 + sh->ntrows - 1, c1 = 0, c2 = 0;
        if (shift_rect(&x, &r1, &c1, &r2, &c2))
            sh->ntrows = 0;
        else
            sh->trow = r1, sh->ntrows = r2 - r1 + 1;
    }
    if (sh->ntcols && !x.down && x.lo == 0 && x.hi == MAXR - 1) { /* whole columns moved */
        int c1 = sh->tcol, c2 = c1 + sh->ntcols - 1, r1 = 0, r2 = 0;
        if (shift_rect(&x, &r1, &c1, &r2, &c2))
            sh->ntcols = 0;
        else
            sh->tcol = c1, sh->ntcols = c2 - c1 + 1;
    }
    SHIFT_LIST(rules, nrule);
    SHIFT_LIST(lists, nlists);
    int si = 0;
    for (int i = 0; i < B.n; i++)
        if (B.s[i] == sh) si = i;
    for (int i = 0; i < B.nnames; i++) {
        Name *n = &B.names[i];
        int a = n->r1, b = n->c1, c = n->r2, d = n->c2;
        if (n->sheet == si && !shift_rect(&x, &a, &b, &c, &d)) n->r1 = a, n->c1 = b, n->r2 = c, n->c2 = d;
    }
    for (int i = 0; i < B.n; i++)
        for (int j = 0; j < B.s[i]->nchart; j++) {
            Chart *ch = &B.s[i]->charts[j];
            int a = ch->r1, b = ch->c1, c = ch->r2, d = ch->c2;
            if (ch->sheet == si && !shift_rect(&x, &a, &b, &c, &d)) ch->r1 = a, ch->c1 = b, ch->r2 = c, ch->c2 = d;
        }
    sheet_extent(sh);
    book_touch();
    return 1;
}

static int by_colour; /* sorting by fill instead of by value: rows of this colour first */
static int want_fill;
static u32 want_colour;

static int has_colour(const Cell *x)
{
    CStyle st = style_get(x ? x->style : 0);
    return !st.hasfill == !want_fill && (!want_fill || st.fill == want_colour);
}

void sheet_sort_fill(Sheet *sh, int r1, int c1, int r2, int c2, int key, u16 like)
{
    CStyle st = style_get(like);
    want_fill = st.hasfill, want_colour = st.fill;
    by_colour = 1;
    sheet_sort(sh, r1, c1, r2, c2, key, 0);
    by_colour = 0;
}

/* sort rows r1..r2 by key_col (stable insertion sort; formulas keep their text) */
void sheet_sort(Sheet *sh, int r1, int c1, int r2, int c2, int key, int desc)
{
    int n = r2 - r1 + 1;
    if (n < 2 || key < c1 || key > c2) return;
    int w = c2 - c1 + 1;
    Cell **rows = malloc(n * w * sizeof(Cell *));
    int *idx = malloc(n * sizeof(int));
    if (!rows || !idx) {
        free(rows);
        free(idx);
        return;
    }
    for (int i = 0; i < n; i++)
        for (int c = 0; c < w; c++)
            rows[i * w + c] = sh->cells[r1 + i][c1 + c];
    for (int i = 0; i < n; i++)
        idx[i] = i;
    for (int i = 1; i < n; i++) {
        int k = idx[i];
        int j = i - 1;
        Val kv = rows[k * w + key - c1] ? cell_value(sh, r1 + k, key) : (Val){V_EMPTY};
        while (j >= 0) {
            Val jv = rows[idx[j] * w + key - c1] ? cell_value(sh, r1 + idx[j], key) : (Val){V_EMPTY};
            int cmp;
            if (by_colour)
                cmp = has_colour(rows[k * w + key - c1]) - has_colour(rows[idx[j] * w + key - c1]);
            else if (jv.t == V_EMPTY && kv.t == V_EMPTY)
                cmp = 0;
            else if (jv.t == V_EMPTY)
                cmp = 1;
            else if (kv.t == V_EMPTY)
                cmp = -1;
            else
                cmp = cmp_vals(jv, kv);
            if (desc && !by_colour && jv.t != V_EMPTY && kv.t != V_EMPTY) cmp = -cmp;
            if (cmp > 0) {
                idx[j + 1] = idx[j];
                j--;
            } else
                break;
        }
        idx[j + 1] = k;
    }
    for (int i = 0; i < n; i++)
        for (int c = 0; c < w; c++)
            sh->cells[r1 + i][c1 + c] = rows[idx[i] * w + c];
    /* comments and links go with the cells they are on */
    int *to = malloc(n * sizeof(int));
    if (to) {
        for (int i = 0; i < n; i++)
            to[idx[i]] = i;
        for (int i = 0; i < sh->nnotes; i++) {
            Note *q = &sh->notes[i];
            if (q->r >= r1 && q->r <= r2 && q->c >= c1 && q->c <= c2) q->r = r1 + to[q->r - r1];
        }
        for (int i = 0; i < sh->nlinks; i++) {
            Link *q = &sh->links[i];
            if (q->r >= r1 && q->r <= r2 && q->c >= c1 && q->c <= c2) q->r = r1 + to[q->r - r1];
        }
        for (int i = 0; i < sh->nsparks; i++) {
            Spark *q = &sh->sparks[i];
            if (q->r >= r1 && q->r <= r2 && q->c >= c1 && q->c <= c2) q->r = r1 + to[q->r - r1];
            if (q->r1 == q->r2 && q->r1 >= r1 && q->r1 <= r2 && q->c1 >= c1 && q->c2 <= c2)
                q->r1 = q->r2 = r1 + to[q->r1 - r1]; /* one row of data goes with its row */
        }
        free(to);
    }
    free(rows);
    free(idx);
    sheet_extent(sh);
    book_touch();
}

/* ------------------------------------------------------------ snapshots */
typedef struct {
    int r, c;
    Cell cell;
} SnapCell;
typedef struct {
    char name[32];
    float colw[MAXC], rowh[MAXR];
    u16 hidw[MAXC];
    Chart charts[MAXCHARTS];
    int nchart;
    Rule rules[MAXRULES];
    int nrule;
    Merge merges[MAXMERGE];
    int nmerge;
    Merge parea[1];
    int nparea;
    int trow, ntrows, tcol, ntcols;
    u8 turned, fit, grid_print, note_print, head_print, centred;
    float marg[4];
    char head[256], foot[256];
    u8 rbreak[MAXR], cbreak[MAXC];
    u8 rlevel[MAXR], clevel[MAXC];
    u16 pscale;
    u16 zoompct;
    u8 paper;
    Merge afilter[1];
    int nafilter;
    char protect[512];
    char psextra[192];
    u8 vcentred;
    char fcrit[1024];
    u8 hidden, no_grid, no_head, no_zero, frozen_r, frozen_c, split;
    u16 lead_r, lead_c;
    Note notes[MAXNOTES];
    Link links[MAXLINKS];
    int nlinks;
    Spark sparks[MAXSPARKS];
    int nsparks;
    int nnotes;
    u32 tab;
    PickList lists[MAXLISTS];
    int nlists;
    SnapCell *cells;
    int ncells;
} SnapSheet;
struct BookSnap {
    Watch watch[MAXWATCH];
    int nwatch;
    SnapSheet *s;
    int n, active;
    Name names[MAXNAMES];
    int nnames;
};

BookSnap *book_snap(void)
{
    BookSnap *b = calloc(1, sizeof *b);
    if (!b) return NULL;
    b->n = B.n;
    b->active = B.active;
    memcpy(b->names, B.names, sizeof b->names);
    b->nnames = B.nnames;
    memcpy(b->watch, B.watch, sizeof b->watch), b->nwatch = B.nwatch;
    b->s = calloc(B.n ? B.n : 1, sizeof(SnapSheet));
    if (!b->s) {
        free(b);
        return NULL;
    }
    for (int i = 0; i < B.n; i++) {
        Sheet *sh = B.s[i];
        SnapSheet *d = &b->s[i];
        snprintf(d->name, sizeof d->name, "%s", sh->name);
        memcpy(d->colw, sh->colw, sizeof d->colw);
        memcpy(d->hidw, sh->hidw, sizeof d->hidw);
        memcpy(d->rowh, sh->rowh, sizeof d->rowh);
        memcpy(d->charts, sh->charts, sizeof d->charts);
        d->nchart = sh->nchart;
        memcpy(d->rules, sh->rules, sizeof d->rules);
        d->nrule = sh->nrule;
        memcpy(d->merges, sh->merges, sizeof d->merges);
        d->nmerge = sh->nmerge;
        memcpy(d->parea, sh->parea, sizeof d->parea);
        d->nparea = sh->nparea;
        d->trow = sh->trow, d->ntrows = sh->ntrows;
        d->tcol = sh->tcol, d->ntcols = sh->ntcols;
        d->turned = sh->turned, d->fit = sh->fit, d->grid_print = sh->grid_print;
        d->pscale = sh->pscale;
        d->zoompct = sh->zoompct;
        d->note_print = sh->note_print;
        d->head_print = sh->head_print;
        d->centred = sh->centred;
        memcpy(d->marg, sh->marg, sizeof d->marg);
        memcpy(d->head, sh->head, sizeof d->head);
        memcpy(d->rbreak, sh->rbreak, sizeof d->rbreak);
        memcpy(d->cbreak, sh->cbreak, sizeof d->cbreak);
        memcpy(d->rlevel, sh->rlevel, sizeof d->rlevel);
        memcpy(d->clevel, sh->clevel, sizeof d->clevel);
        d->paper = sh->paper;
        memcpy(d->psextra, sh->psextra, sizeof d->psextra), d->vcentred = sh->vcentred;
        d->afilter[0] = sh->afilter[0], d->nafilter = sh->nafilter;
        memcpy(d->protect, sh->protect, sizeof d->protect);
        d->hidden = sh->hidden, d->no_grid = sh->no_grid, d->no_head = sh->no_head, d->no_zero = sh->no_zero;
        d->frozen_r = sh->frozen_r, d->frozen_c = sh->frozen_c;
        d->split = sh->split, d->lead_r = sh->lead_r, d->lead_c = sh->lead_c;
        memcpy(d->fcrit, sh->fcrit, sizeof d->fcrit);
        memcpy(d->foot, sh->foot, sizeof d->foot);
        memcpy(d->notes, sh->notes, sizeof d->notes);
        d->nnotes = sh->nnotes;
        memcpy(d->links, sh->links, sizeof d->links);
        d->nlinks = sh->nlinks;
        memcpy(d->sparks, sh->sparks, sizeof d->sparks);
        d->nsparks = sh->nsparks;
        d->tab = sh->tab;
        memcpy(d->lists, sh->lists, sizeof d->lists);
        d->nlists = sh->nlists;
        int cnt = 0;
        for (int r = 0; r <= sh->maxr; r++)
            for (int c = 0; c <= sh->maxc; c++)
                if (sh->cells[r][c]) cnt++;
        d->cells = malloc((cnt ? cnt : 1) * sizeof(SnapCell));
        if (!d->cells) continue;
        for (int r = 0; r <= sh->maxr; r++)
            for (int c = 0; c <= sh->maxc; c++) {
                Cell *x = sh->cells[r][c];
                if (!x) continue;
                SnapCell *sc = &d->cells[d->ncells++];
                sc->r = r;
                sc->c = c;
                sc->cell = *x;
                sc->cell.text = x->text ? strdup(x->text) : NULL;
                if (x->text && !sc->cell.text) {
                    sc->cell.isf = 0;
                    sc->cell.type = V_EMPTY;
                }
                sc->cell.vs = NULL;
                sc->cell.gen = 0;
                sc->cell.busy = 0;
            }
    }
    return b;
}

void book_snap_restore(BookSnap *b)
{
    if (!b) return;
    for (int i = 0; i < B.n; i++)
        sheet_free(B.s[i]);
    int iterate = B.iterate, nwatch = B.nwatch;
    Watch watch[MAXWATCH];
    memcpy(watch, B.watch, sizeof watch);
    memset(&B, 0, sizeof B);
    B.iterate = iterate;
    for (int i = 0; i < b->n; i++) {
        Sheet *sh = book_add_sheet(b->s[i].name);
        if (!sh) continue;
        SnapSheet *d = &b->s[i];
        memcpy(sh->colw, d->colw, sizeof sh->colw);
        memcpy(sh->hidw, d->hidw, sizeof sh->hidw);
        memcpy(sh->rowh, d->rowh, sizeof sh->rowh);
        memcpy(sh->charts, d->charts, sizeof sh->charts);
        sh->nchart = d->nchart;
        memcpy(sh->rules, d->rules, sizeof sh->rules);
        sh->nrule = d->nrule;
        memcpy(sh->merges, d->merges, sizeof sh->merges);
        sh->nmerge = d->nmerge;
        memcpy(sh->parea, d->parea, sizeof sh->parea);
        sh->nparea = d->nparea;
        sh->trow = d->trow, sh->ntrows = d->ntrows;
        sh->tcol = d->tcol, sh->ntcols = d->ntcols;
        sh->turned = d->turned, sh->fit = d->fit, sh->grid_print = d->grid_print;
        sh->pscale = d->pscale;
        sh->zoompct = d->zoompct;
        sh->note_print = d->note_print;
        sh->head_print = d->head_print;
        sh->centred = d->centred;
        memcpy(sh->marg, d->marg, sizeof sh->marg);
        memcpy(sh->head, d->head, sizeof sh->head);
        memcpy(sh->rbreak, d->rbreak, sizeof sh->rbreak);
        memcpy(sh->cbreak, d->cbreak, sizeof sh->cbreak);
        memcpy(sh->rlevel, d->rlevel, sizeof sh->rlevel);
        memcpy(sh->clevel, d->clevel, sizeof sh->clevel);
        sh->paper = d->paper;
        memcpy(sh->psextra, d->psextra, sizeof sh->psextra), sh->vcentred = d->vcentred;
        sh->afilter[0] = d->afilter[0], sh->nafilter = d->nafilter;
        memcpy(sh->protect, d->protect, sizeof sh->protect);
        sh->hidden = d->hidden, sh->no_grid = d->no_grid, sh->no_head = d->no_head, sh->no_zero = d->no_zero;
        sh->frozen_r = d->frozen_r, sh->frozen_c = d->frozen_c;
        sh->split = d->split, sh->lead_r = d->lead_r, sh->lead_c = d->lead_c;
        memcpy(sh->fcrit, d->fcrit, sizeof sh->fcrit);
        memcpy(sh->foot, d->foot, sizeof sh->foot);
        memcpy(sh->notes, d->notes, sizeof sh->notes);
        sh->nnotes = d->nnotes;
        memcpy(sh->links, d->links, sizeof sh->links);
        sh->nlinks = d->nlinks;
        memcpy(sh->sparks, d->sparks, sizeof sh->sparks);
        sh->nsparks = d->nsparks;
        sh->tab = d->tab;
        memcpy(sh->lists, d->lists, sizeof sh->lists);
        sh->nlists = d->nlists;
        for (int k = 0; k < d->ncells; k++) {
            SnapCell *sc = &d->cells[k];
            Cell *x = sheet_cell(sh, sc->r, sc->c, 1);
            if (!x) continue;
            *x = sc->cell;
            x->text = sc->cell.text ? strdup(sc->cell.text) : NULL;
            if (sc->cell.text && !x->text) {
                x->isf = 0;
                x->type = V_EMPTY;
            }
        }
    }
    B.active = b->active < B.n ? b->active : 0;
    memcpy(B.names, b->names, sizeof B.names);
    B.nnames = b->nnames;
    memcpy(B.watch, watch, sizeof B.watch), B.nwatch = nwatch;
    for (int i = 0; i < B.nwatch; i++) /* undo moves watched cells back, but does not add or drop any */
        for (int k = 0; k < b->nwatch; k++)
            if (b->watch[k].id == B.watch[i].id) B.watch[i] = b->watch[k];
    sheet_gen++;
    book_modified = 1;
}

void book_snap_free(BookSnap *b)
{
    if (!b) return;
    for (int i = 0; i < b->n; i++) {
        for (int k = 0; k < b->s[i].ncells; k++)
            free(b->s[i].cells[k].cell.text);
        free(b->s[i].cells);
    }
    free(b->s);
    free(b);
}

/* --------------------------------------------------------- names */
int name_valid(const char *s)
{
    int n = (int)strlen(s), letters = 0, i = 0;
    if (!n || n > 31 || (!isalpha((unsigned char)*s) && *s != '_')) return 0;
    for (const char *p = s; *p; p++)
        if (!isalnum((unsigned char)*p) && *p != '_' && *p != '.') return 0;
    while (isalpha((unsigned char)s[i]))
        i++, letters++;
    int digits = i;
    while (isdigit((unsigned char)s[i]))
        i++;
    if (letters <= 3 && i > digits && !s[i]) return 0; /* B12 */
    return strcasecmp(s, "TRUE") && strcasecmp(s, "FALSE");
}

int name_find(const char *s)
{
    for (int i = 0; i < B.nnames; i++)
        if (!strcasecmp(B.names[i].name, s)) return i;
    return -1;
}

int name_set(const char *s, int sheet, int r1, int c1, int r2, int c2)
{
    int i = name_find(s);
    if (!name_valid(s) || (i < 0 && B.nnames >= MAXNAMES)) return 0;
    if (i < 0) i = B.nnames++;
    Name *n = &B.names[i];
    snprintf(n->name, sizeof n->name, "%s", s);
    n->sheet = sheet, n->r1 = r1, n->c1 = c1, n->r2 = r2, n->c2 = c2;
    return 1;
}

void name_remove(int i)
{
    if (i < 0 || i >= B.nnames) return;
    memmove(&B.names[i], &B.names[i + 1], (--B.nnames - i) * sizeof B.names[0]);
}

void names_sheet_removed(int idx)
{
    for (int i = B.nnames - 1; i >= 0; i--)
        if (B.names[i].sheet == idx)
            name_remove(i);
        else if (B.names[i].sheet > idx)
            B.names[i].sheet--;
}

void names_sheets_swapped(int i, int j)
{
    for (int k = 0; k < B.nnames; k++)
        if (B.names[k].sheet == i)
            B.names[k].sheet = j;
        else if (B.names[k].sheet == j)
            B.names[k].sheet = i;
}

/* --------------------------------------------------------- drop-down lists */
#define MAXMSG 1000
static struct {
    char *attrs, *prompt, *error;
} msgs[MAXMSG];
static int nmsgs;

int list_msg_keep(const char *attrs, const char *prompt, const char *error)
{
    for (int i = 0; i < nmsgs; i++)
        if (!strcmp(msgs[i].attrs, attrs)) return i + 1;
    if (nmsgs >= MAXMSG) return 0;
    msgs[nmsgs].attrs = strdup(attrs);
    msgs[nmsgs].prompt = strdup(prompt);
    msgs[nmsgs].error = strdup(error);
    if (!msgs[nmsgs].attrs || !msgs[nmsgs].prompt || !msgs[nmsgs].error) return 0;
    return ++nmsgs;
}

const char *list_msg_attrs(int id)
{
    return id > 0 && id <= nmsgs ? msgs[id - 1].attrs : "";
}

const char *list_msg_prompt(int id)
{
    return id > 0 && id <= nmsgs ? msgs[id - 1].prompt : "";
}

const char *list_msg_error(int id)
{
    return id > 0 && id <= nmsgs ? msgs[id - 1].error : "";
}

int list_stops(const PickList *l)
{
    const char *said = list_msg_attrs(l->msg);
    return !strstr(said, "showErrorMessage=\"0\"") && !strstr(said, "errorStyle=\"warning\"") &&
           !strstr(said, "errorStyle=\"information\"");
}

const PickList *list_at(const Sheet *sh, int r, int c)
{
    for (int i = sh->nlists - 1; i >= 0; i--) {
        const PickList *l = &sh->lists[i];
        if (r >= l->r1 && r <= l->r2 && c >= l->c1 && c <= l->c2) return l;
    }
    return NULL;
}

int list_limits(const PickList *l, double *lo, double *hi)
{
    const char *dots = strstr(l->items, "..");
    if (l->items[0] == '=' || !dots) return 0;
    char first[64], *end;
    int len = (int)(dots - l->items);
    if (len < 1 || len > 63) return 0;
    memcpy(first, l->items, len);
    first[len] = 0;
    *lo = strtod(first, &end);
    if (end == first || *end) return 0;
    *hi = strtod(dots + 2, &end);
    return end != dots + 2 && !*end;
}

int list_choices(Sheet *sh, const PickList *l, char out[][40], int max)
{
    int n = 0;
    double lo, hi;
    if (list_limits(l, &lo, &hi)) return 0;
    if (l->items[0] == '=') { /* what a range of cells holds */
        char t[64];
        int k = 0, r1, c1, r2, c2;
        for (const char *p = l->items + 1; *p && k < 63; p++)
            if (*p != '$') t[k++] = *p;
        t[k] = 0;
        char *colon = strchr(t, ':');
        if (colon) *colon++ = 0;
        if (ref_parse(t, &r1, &c1) != 0) return 0;
        r2 = r1, c2 = c1;
        if (colon && ref_parse(colon, &r2, &c2) != 0) return 0;
        for (int r = r1; r >= 0 && r <= r2 && r < MAXR && n < max; r++)
            for (int c = c1; c >= 0 && c <= c2 && c < MAXC && n < max; c++) {
                char v[40];
                cell_display(sh, r, c, v, sizeof v);
                if (v[0]) snprintf(out[n++], 40, "%s", v);
            }
        return n;
    }
    for (const char *p = l->items; *p && n < max;) {
        while (*p == ' ')
            p++;
        int len = (int)strcspn(p, ",");
        if (len) snprintf(out[n++], 40, "%.*s", len > 39 ? 39 : len, p);
        p += len;
        if (*p == ',') p++;
    }
    return n;
}

int list_allows(Sheet *sh, const PickList *l, const char *text)
{
    double lo, hi;
    if (list_limits(l, &lo, &hi)) { /* whole limits take whole numbers */
        char *end;
        double v = strtod(text, &end);
        if (!*text) return 1;
        return end != text && !*end && v >= lo && v <= hi && (lo != floor(lo) || hi != floor(hi) || v == floor(v));
    }
    static char all[64][40];
    int n = list_choices(sh, l, all, 64);
    for (int i = 0; i < n; i++)
        if (!strcasecmp(all[i], text)) return 1;
    return !*text;
}

/* ============================================================ conditional colouring */
static u32 value_key(Sheet *sh, int r, int c)
{
    Val v = cell_value(sh, r, c);
    if (v.t == V_EMPTY || (v.t == V_STR && !v.s[0])) return 0;
    u32 k = 2166136261u ^ v.t;
    if (v.t == V_STR)
        for (const char *p = v.s; *p; p++)
            k = (k ^ (u8)tolower((unsigned char)*p)) * 16777619u;
    else {
        double n = v.n == 0 ? 0 : v.n; /* -0 is 0 */
        const u8 *p = (const u8 *)&n;
        for (size_t i = 0; i < sizeof n; i++)
            k = (k ^ p[i]) * 16777619u;
    }
    return k ? k : 1;
}

static int key_order(const void *a, const void *b)
{
    u32 x = *(const u32 *)a, y = *(const u32 *)b;
    return x < y ? -1 : x > y;
}

static int num_order(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

#define MAXRULEF 4000
static char *rformulas[MAXRULEF];
static int nrformulas;

int rule_formula_keep(const char *f)
{
    for (int i = 0; i < nrformulas; i++)
        if (!strcmp(rformulas[i], f)) return i + 1;
    if (nrformulas >= MAXRULEF || !(rformulas[nrformulas] = strdup(f))) return 0;
    return ++nrformulas;
}

const char *rule_formula(int id)
{
    return id > 0 && id <= nrformulas ? rformulas[id - 1] : "";
}

/* is the rule's formula true for the cell at (r, c)? Its references move as a copied formula's would */
static int rule_true(Sheet *sh, const Rule *q, int r, int c)
{
    char *f = shift_formula(rule_formula((int)q->val), r - q->r1, c - q->c1);
    if (!f) return 0;
    const Cell *outer = working;
    Sheet *outer_sheet = working_sheet;
    working = &rule_cell, working_sheet = sh, rule_r = r, rule_c = c;
    Val v = eval_formula(sh, f);
    working = outer, working_sheet = outer_sheet;
    free(f);
    return (v.t == V_NUM || v.t == V_BOOL) && v.n != 0;
}

int icon_boxes(int shape, float size, float box[8][4])
{
    int n = 0;
    float s = size;
#define BOX(x, y, w, h) (box[n][0] = (x), box[n][1] = (y), box[n][2] = (w), box[n][3] = (h), n++)
    if (shape == ICON_UP || shape == ICON_DOWN) { /* a head of three steps and a stem */
        for (int i = 0; i < 3; i++) {
            float w = s * (i + 1) / 3, y = shape == ICON_UP ? s * i / 6 : s - s * (i + 1) / 6;
            BOX((s - w) / 2, y, w, s / 6 + 0.5f);
        }
        BOX(s * 0.36f, shape == ICON_UP ? s / 2 : 0, s * 0.28f, s / 2);
    } else if (shape == ICON_SIDE) {
        for (int i = 0; i < 3; i++) {
            float h = s * (i + 1) / 3;
            BOX(s - s * (i + 1) / 6, (s - h) / 2, s / 6 + 0.5f, h);
        }
        BOX(0, s * 0.36f, s / 2, s * 0.28f);
    } else { /* a round dot */
        static const float wide[6] = {0.5f, 0.84f, 1, 1, 0.84f, 0.5f};
        for (int i = 0; i < 6; i++)
            BOX(s * (1 - wide[i]) / 2, s * i / 6, s * wide[i], s / 6 + 0.5f);
    }
#undef BOX
    return n;
}

/* which icon of a set this number gets, lowest first */
static int icon_for(const char *set, double v, const RuleSeen *seen, u32 *rgb, float *part)
{
    const char *bar = strchr(set, '|'), *at = strchr(set, ';');
    if (!bar || !at) return PAINT_NONE;
    int reverse = bar[1] == '1', count = 0, level = 0;
    for (; at && count < 5; at = strchr(at + 1, ';'), count++) {
        const char *colon = strchr(at, ':');
        if (!colon) break;
        double x = strtod(colon + 1, NULL);
        if (strncmp(at + 1, "num", 3)) x = seen->lo + (seen->hi - seen->lo) * x / 100;
        if (count && v >= x - 1e-9) level = count;
    }
    if (count < 2) return PAINT_NONE;
    if (reverse) level = count - 1 - level;
    float how = (float)level / (count - 1); /* 0 the worst, 1 the best */
    *rgb = how > 0.67f ? 0x00A048 : how > 0.33f ? 0xE8A800 : 0xD03030;
    *part = ICON_DOT;
    if (strstr(set, "Arrow") && strstr(set, "Arrow") < bar)
        *part = how > 0.67f ? ICON_UP : how > 0.33f ? ICON_SIDE : ICON_DOWN;
    return PAINT_ICON;
}

int icons_alone(const Sheet *sh, int r, int c)
{
    for (int i = 0; i < sh->nrule; i++) {
        const Rule *q = &sh->rules[i];
        if (q->type != RULE_ICONS || r < q->r1 || r > q->r2 || c < q->c1 || c > q->c2) continue;
        const char *bar = strchr(rule_formula((int)q->val), '|');
        if (bar && bar[1] && bar[2] == '|' && bar[3] == '0') return 1;
    }
    return 0;
}

void rule_look(Sheet *sh, const Rule *q, RuleSeen *seen)
{
    memset(seen, 0, sizeof *seen);
    seen->lo = 1e300, seen->hi = -1e300;
    size_t size = (size_t)(q->r2 - q->r1 + 1) * (q->c2 - q->c1 + 1);
    if (q->type == RULE_DUP || q->type == RULE_UNIQUE) {
        if (!(seen->keys = malloc(size * sizeof *seen->keys))) return;
        for (int r = q->r1; r <= q->r2; r++)
            for (int c = q->c1; c <= q->c2; c++) {
                u32 k = value_key(sh, r, c);
                if (k) seen->keys[seen->nkeys++] = k;
            }
        qsort(seen->keys, seen->nkeys, sizeof *seen->keys, key_order);
        return;
    }
    if (q->type == RULE_BLANK || q->type == RULE_FORMULA) return;
    double *all = q->type == RULE_TOP || q->type == RULE_BOTTOM ? malloc(size * sizeof *all) : NULL;
    for (int r = q->r1; r <= q->r2; r++)
        for (int c = q->c1; c <= q->c2; c++) {
            Val v = cell_value(sh, r, c);
            if (v.t != V_NUM) continue;
            if (v.n < seen->lo) seen->lo = v.n;
            if (v.n > seen->hi) seen->hi = v.n;
            seen->sum += v.n;
            if (all) all[seen->count] = v.n;
            seen->count++;
        }
    if (all && seen->count) {
        qsort(all, seen->count, sizeof *all, num_order);
        int few = q->val < 1 ? 1 : q->val > seen->count ? seen->count : (int)q->val;
        seen->cut = all[q->type == RULE_TOP ? seen->count - few : few - 1];
    }
    free(all);
}

int rule_paint(Sheet *sh, const Rule *q, const RuleSeen *seen, int r, int c, u32 *rgb, float *part)
{
    static const u32 green = 0xC6EFCE, red = 0xFFC7CE, amber = 0xFFEB9C;
    if (r < q->r1 || r > q->r2 || c < q->c1 || c > q->c2) return PAINT_NONE;
    if (q->type == RULE_DUP || q->type == RULE_UNIQUE) {
        u32 k = seen->keys ? value_key(sh, r, c) : 0;
        const u32 *at = k ? bsearch(&k, seen->keys, seen->nkeys, sizeof *seen->keys, key_order) : NULL;
        if (!at) return PAINT_NONE;
        int twice = (at > seen->keys && at[-1] == k) || (at + 1 < seen->keys + seen->nkeys && at[1] == k);
        *rgb = twice ? red : green;
        return twice == (q->type == RULE_DUP) ? PAINT_FILL : PAINT_NONE;
    }
    if (q->type == RULE_FORMULA) {
        *rgb = q->fill ? q->fill & 0xFFFFFF : amber;
        return rule_true(sh, q, r, c) ? PAINT_FILL : PAINT_NONE;
    }
    Val v = cell_value(sh, r, c);
    if (q->type == RULE_BLANK) {
        *rgb = amber;
        return v.t == V_EMPTY ? PAINT_FILL : PAINT_NONE;
    }
    if (v.t != V_NUM || seen->hi < seen->lo) return PAINT_NONE;
    if (q->type == RULE_ICONS) return icon_for(rule_formula((int)q->val), v.n, seen, rgb, part);
    double mean = seen->count ? seen->sum / seen->count : 0;
    int hit = 0;
    switch (q->type) {
    case RULE_GT:
        hit = v.n > q->val, *rgb = green;
        break;
    case RULE_LT:
        hit = v.n < q->val, *rgb = red;
        break;
    case RULE_TOP:
        hit = v.n >= seen->cut, *rgb = green;
        break;
    case RULE_BOTTOM:
        hit = v.n <= seen->cut, *rgb = red;
        break;
    case RULE_EQ:
        hit = v.n == q->val, *rgb = amber;
        break;
    case RULE_ABOVE:
        hit = v.n > mean, *rgb = green;
        break;
    case RULE_BELOW:
        hit = v.n < mean, *rgb = red;
        break;
    case RULE_BAR: {
        double from = seen->lo > 0 ? 0 : seen->lo;
        *part = seen->hi > from ? (float)((v.n - from) / (seen->hi - from)) : 0;
        *rgb = q->fill ? q->fill & 0xFFFFFF : 0x9BBBE6;
        return PAINT_BAR;
    }
    default: { /* red through yellow to green */
        float k = seen->hi > seen->lo ? (float)((v.n - seen->lo) / (seen->hi - seen->lo)) : 0.5f;
        if (q->fill && q->ink) { /* the file's colours: low to high, by way of a middle one if it has one */
            u32 from = q->fill, to = q->ink;
            float t = k;
            if (q->mid) {
                if (k < 0.5f)
                    to = q->mid, t = k * 2;
                else
                    from = q->mid, t = (k - 0.5f) * 2;
            }
            u32 out = 0;
            for (int sh_ = 0; sh_ <= 16; sh_ += 8) {
                int x = from >> sh_ & 255, y = to >> sh_ & 255;
                out |= (u32)(x + (int)((y - x) * t)) << sh_;
            }
            *rgb = out;
            return PAINT_FILL;
        }
        int R = k < 0.5f ? 248 + (int)((255 - 248) * k * 2) : 255 - (int)((255 - 99) * (k - 0.5f) * 2);
        int G = k < 0.5f ? 105 + (int)((235 - 105) * k * 2) : 235 - (int)((235 - 190) * (k - 0.5f) * 2);
        int Bl = k < 0.5f ? 107 + (int)((132 - 107) * k * 2) : 132 - (int)((132 - 123) * (k - 0.5f) * 2);
        *rgb = (u32)R << 16 | (u32)G << 8 | (u32)Bl;
        return PAINT_FILL;
    }
    }
    return hit ? PAINT_FILL : PAINT_NONE;
}

void rule_done(RuleSeen *seen)
{
    free(seen->keys);
    seen->keys = NULL;
}

/* ------------------------------------------------------------- sparklines */
const Spark *spark_at(const Sheet *sh, int r, int c)
{
    for (int i = 0; i < sh->nsparks; i++)
        if (sh->sparks[i].r == r && sh->sparks[i].c == c) return &sh->sparks[i];
    return NULL;
}

int spark_add(Sheet *sh, int r, int c, int r1, int c1, int r2, int c2, int type)
{
    Spark *s = (Spark *)spark_at(sh, r, c);
    if (!s) {
        if (sh->nsparks >= MAXSPARKS) return 0;
        s = &sh->sparks[sh->nsparks++];
    }
    *s = (Spark){r, c, r1, c1, r2, c2, type};
    book_touch();
    return 1;
}

int spark_remove(Sheet *sh, int r1, int c1, int r2, int c2)
{
    int k = 0, gone;
    for (int i = 0; i < sh->nsparks; i++) {
        Spark s = sh->sparks[i];
        if (s.r >= r1 && s.r <= r2 && s.c >= c1 && s.c <= c2) continue;
        sh->sparks[k++] = s;
    }
    gone = sh->nsparks - k;
    sh->nsparks = k;
    if (gone) book_touch();
    return gone;
}

void spark_plot(Sheet *sh, const Spark *s, float x, float y, float w, float h, const SparkPen *pen)
{
    enum { MOST = 256 };
    double v[MOST], lo = 0, hi = 0;
    u8 has[MOST];
    int n = 0, any = 0;
    for (int r = s->r1; r <= s->r2 && r < MAXR && n < MOST; r++)
        for (int c = s->c1; c <= s->c2 && c < MAXC && n < MOST; c++, n++) {
            Val a = cell_value(sh, r, c);
            has[n] = sh->cells[r][c] && a.t == V_NUM && isfinite(a.n);
            v[n] = has[n] ? a.n : 0;
            if (!has[n]) continue;
            if (!any || v[n] < lo) lo = v[n];
            if (!any || v[n] > hi) hi = v[n];
            any = 1;
        }
    if (!any || w < 6 || h < 6) return;
    x += 2, y += 2, w -= 4, h -= 4;
    if (s->type) { /* columns stand on zero, or hang from it */
        if (lo > 0) lo = 0;
        if (hi < 0) hi = 0;
        double span = hi - lo > 0 ? hi - lo : 1;
        float step = w / n, zero = y + (float)(hi / span) * h;
        for (int i = 0; i < n; i++) {
            if (!has[i]) continue;
            float tall = (float)(fabs(v[i]) / span) * h;
            if (tall < 1 && v[i]) tall = 1;
            pen->box(pen->ud, x + i * step, v[i] >= 0 ? zero - tall : zero, step > 2 ? step - 1 : step, tall,
                     v[i] < 0 ? 0xC00000 : 0x376092);
        }
        return;
    }
    float px = 0, py = 0;
    int joined = 0;
    for (int i = 0; i < n; i++) {
        if (!has[i]) { /* a gap in the numbers is a gap in the line */
            joined = 0;
            continue;
        }
        float nx = x + (n > 1 ? w * i / (n - 1) : w / 2);
        float ny = hi > lo ? y + h - (float)((v[i] - lo) / (hi - lo)) * h : y + h / 2;
        if (joined)
            pen->line(pen->ud, px, py, nx, ny, 0x376092);
        else
            pen->box(pen->ud, nx - 0.5f, ny - 0.5f, 1, 1, 0x376092);
        px = nx, py = ny, joined = 1;
    }
}

int sheet_preview(Sheet *sh, int r, int c, const char *formula, char *out, int n)
{
    const Cell *outer = working;
    Sheet *outer_sheet = working_sheet;
    working = &rule_cell, working_sheet = sh, rule_r = r, rule_c = c;
    Val v = eval_formula(sh, formula);
    working = outer, working_sheet = outer_sheet;
    if (v.t == V_ERR) return 0;
    if (v.t == V_NUM)
        snprintf(out, n, "%.15g", v.n);
    else if (v.t == V_BOOL)
        snprintf(out, n, "%s", v.n != 0 ? "TRUE" : "FALSE");
    else
        snprintf(out, n, "%s", v.s);
    return 1;
}
