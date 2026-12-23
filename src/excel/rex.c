/* A backtracking matcher. The pattern becomes a short program, and the places to go back to are kept on
 * a list of our own, so a deep match can't run off the end of the Wii's small stack. */
#include <stdlib.h>
#include <string.h>

#include "rex.h"

#define MAXOPS   2000
#define MAXSETS  32
#define MAXMARKS 32
#define MAXBACK  20000
#define MAXSTEPS 400000
#define MAXNEST  20

enum { I_CHAR, I_ANY, I_SET, I_SPLIT, I_JMP, I_SAVE, I_BOL, I_EOL, I_WORDB, I_NWORDB, I_MARK, I_MOVED, I_MATCH };

typedef struct {
    int op, c, x, y; /* x and y are jumps counted from this instruction */
} Ins;

typedef struct {
    int n, lo[24], hi[24], neg;
} Set;

struct Rex {
    Ins code[MAXOPS];
    Set set[MAXSETS];
    int n, nset, ngroup, nmark, no_case;
    const char *p; /* the pattern, while it is being read */
    int bad, nest;
};

static int next_char(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    int c = *p++, more = 0;
    if (c >= 0xF0)
        c &= 7, more = 3;
    else if (c >= 0xE0)
        c &= 15, more = 2;
    else if (c >= 0xC0)
        c &= 31, more = 1;
    while (more-- && (*p & 0xC0) == 0x80)
        c = c << 6 | (*p++ & 63);
    *s = (const char *)p;
    return c;
}

static int lower(int c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? c + 32 : c;
}

static void insert(Rex *r, int at, int op, int x, int y)
{
    if (r->n >= MAXOPS) {
        r->bad = 1;
        return;
    }
    memmove(r->code + at + 1, r->code + at, (r->n - at) * sizeof(Ins));
    r->code[at] = (Ins){op, 0, x, y};
    r->n++;
}

static void emit(Rex *r, int op, int c)
{
    insert(r, r->n, op, 0, 0);
    if (!r->bad) r->code[r->n - 1].c = c;
}

static void set_add(Rex *r, Set *s, int lo, int hi)
{
    if (s->n >= 24) {
        r->bad = 1;
        return;
    }
    s->lo[s->n] = lo, s->hi[s->n] = hi, s->n++;
}

/* \d, \w and \s; 0 when the letter isn't one of them */
static int set_class(Rex *r, Set *s, int c)
{
    if (c == 'd')
        set_add(r, s, '0', '9');
    else if (c == 'w') {
        set_add(r, s, '0', '9'), set_add(r, s, 'A', 'Z'), set_add(r, s, 'a', 'z'), set_add(r, s, '_', '_');
        set_add(r, s, 0xC0, 0x24F);
    } else if (c == 's') {
        set_add(r, s, ' ', ' '), set_add(r, s, '\t', '\r'), set_add(r, s, 0xA0, 0xA0);
    } else
        return 0;
    return 1;
}

static int plain_escape(int c)
{
    return c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
}

static void add_set(Rex *r, const Set *s)
{
    if (r->nset >= MAXSETS) {
        r->bad = 1;
        return;
    }
    r->set[r->nset] = *s;
    emit(r, I_SET, r->nset++);
}

static void read_brackets(Rex *r)
{
    Set s = {0};
    if (*r->p == '^') s.neg = 1, r->p++;
    for (int first = 1; *r->p && (*r->p != ']' || first); first = 0) {
        int c = next_char(&r->p);
        if (c == '\\' && *r->p) {
            c = next_char(&r->p);
            if (set_class(r, &s, c)) continue;
            c = plain_escape(c);
        }
        int hi = c;
        if (r->p[0] == '-' && r->p[1] && r->p[1] != ']') {
            r->p++;
            hi = next_char(&r->p);
            if (hi == '\\' && *r->p) hi = plain_escape(next_char(&r->p));
            if (hi < c) r->bad = 1;
        }
        set_add(r, &s, c, hi);
    }
    if (*r->p == ']')
        r->p++;
    else
        r->bad = 1;
    add_set(r, &s);
}

static void read_alternatives(Rex *r);

/* one thing a repeat can follow; 0 for an anchor, which can't be repeated */
static int read_atom(Rex *r)
{
    int c = next_char(&r->p);
    if (c == '.')
        emit(r, I_ANY, 0);
    else if (c == '^') {
        emit(r, I_BOL, 0);
        return 0;
    } else if (c == '$') {
        emit(r, I_EOL, 0);
        return 0;
    } else if (c == '[')
        read_brackets(r);
    else if (c == '(') {
        int group = 0;
        if (r->p[0] == '?' && r->p[1] == ':')
            r->p += 2;
        else if (*r->p == '?')
            r->bad = 1; /* looking ahead or behind isn't offered */
        else if (r->ngroup + 1 < REX_GROUPS)
            group = ++r->ngroup;
        else
            r->bad = 1;
        if (group) emit(r, I_SAVE, group * 2);
        if (++r->nest > MAXNEST)
            r->bad = 1;
        else
            read_alternatives(r);
        r->nest--;
        if (*r->p == ')')
            r->p++;
        else
            r->bad = 1;
        if (group) emit(r, I_SAVE, group * 2 + 1);
    } else if (c == '*' || c == '+' || c == '?')
        r->bad = 1; /* nothing to repeat */
    else if (c == '\\') {
        if (!*r->p) {
            r->bad = 1;
            return 0;
        }
        c = next_char(&r->p);
        if (c == 'b' || c == 'B') {
            emit(r, c == 'b' ? I_WORDB : I_NWORDB, 0);
            return 0;
        }
        Set s = {0};
        if (set_class(r, &s, c | 32) && (c >= 'A' && c <= 'Z' ? (s.neg = 1) : 1))
            add_set(r, &s);
        else
            emit(r, I_CHAR, r->no_case ? lower(plain_escape(c)) : plain_escape(c));
    } else
        emit(r, I_CHAR, r->no_case ? lower(c) : c);
    return 1;
}

static int read_count(const char **p)
{
    int n = -1;
    while (**p >= '0' && **p <= '9') {
        n = (n < 0 ? 0 : n * 10) + *(*p)++ - '0';
        if (n > 200) n = 200;
    }
    return n;
}

/* the fragment from `at` may be skipped; lazy tries skipping first */
static void optional(Rex *r, int at, int lazy)
{
    int len = r->n - at;
    insert(r, at, I_SPLIT, lazy ? len + 1 : 1, lazy ? 1 : len + 1);
}

/* the fragment from `at`, any number of times */
static void star(Rex *r, int at, int lazy)
{
    if (r->nmark >= MAXMARKS) {
        r->bad = 1;
        return;
    }
    int mark = r->nmark++;
    insert(r, at, I_MARK, 0, 0); /* to stop a repeat that takes nothing */
    if (!r->bad) r->code[at].c = mark;
    emit(r, I_MOVED, mark);
    int len = r->n - at;
    insert(r, at, I_SPLIT, lazy ? len + 2 : 1, lazy ? 1 : len + 2);
    insert(r, r->n, I_JMP, -(len + 1), 0);
}

static void read_repeat(Rex *r, int at)
{
    int lo, hi;
    const char *p = r->p;
    if (*p == '*')
        lo = 0, hi = -1, p++;
    else if (*p == '+')
        lo = 1, hi = -1, p++;
    else if (*p == '?')
        lo = 0, hi = 1, p++;
    else if (*p == '{' && p[1] >= '0' && p[1] <= '9') {
        p++;
        lo = read_count(&p);
        hi = lo;
        if (*p == ',') p++, hi = read_count(&p);
        if (*p != '}' || (hi >= 0 && hi < lo)) {
            r->bad = 1;
            return;
        }
        p++;
    } else
        return;
    int lazy = *p == '?';
    r->p = p + lazy;
    if (*r->p == '*' || *r->p == '+' || *r->p == '?') r->bad = 1;

    int len = r->n - at;
    Ins *one = malloc((len + 1) * sizeof(Ins));
    if (!one) {
        r->bad = 1;
        return;
    }
    memcpy(one, r->code + at, len * sizeof(Ins));
    r->n = at;
    for (int i = 0; i < lo && !r->bad; i++)
        for (int k = 0; k < len; k++)
            insert(r, r->n, one[k].op, one[k].x, one[k].y), r->code[r->n - 1].c = one[k].c;
    int extra = hi < 0 ? 1 : hi - lo;
    int start[200];
    for (int i = 0; i < extra && !r->bad; i++) {
        start[i] = r->n;
        for (int k = 0; k < len; k++)
            insert(r, r->n, one[k].op, one[k].x, one[k].y), r->code[r->n - 1].c = one[k].c;
    }
    if (!r->bad) {
        if (hi < 0)
            star(r, start[0], lazy);
        else
            for (int i = extra - 1; i >= 0; i--) /* from the inside out, so each holds those after it */
                optional(r, start[i], lazy);
    }
    free(one);
}

static void read_alternatives(Rex *r)
{
    int ends[64], nends = 0;
    for (;;) {
        int start = r->n;
        while (*r->p && *r->p != '|' && *r->p != ')' && !r->bad) {
            int at = r->n;
            if (read_atom(r)) read_repeat(r, at);
        }
        if (*r->p != '|' || r->bad) break;
        r->p++;
        insert(r, start, I_SPLIT, 1, 0);
        emit(r, I_JMP, 0);
        if (r->bad || nends >= 64) {
            r->bad = 1;
            break;
        }
        ends[nends++] = r->n - 1;
        r->code[start].y = r->n - start;
    }
    while (nends--)
        r->code[ends[nends]].x = r->n - ends[nends];
}

Rex *rex_new(const char *pattern, int no_case)
{
    Rex *r = calloc(1, sizeof *r);
    if (!r) return NULL;
    r->p = pattern;
    r->no_case = no_case;
    emit(r, I_SAVE, 0);
    read_alternatives(r);
    if (*r->p) r->bad = 1; /* a bracket closed that was never opened */
    emit(r, I_SAVE, 1);
    emit(r, I_MATCH, 0);
    if (r->bad) {
        free(r);
        return NULL;
    }
    return r;
}

void rex_free(Rex *r)
{
    free(r);
}

int rex_groups(const Rex *r)
{
    return r->ngroup;
}

static int word_at(const char *text, int i)
{
    if (i < 0 || !text[i]) return 0;
    unsigned char c = text[i];
    return c >= 0x80 || (c >= '0' && c <= '9') || (c | 32) - 'a' < 26u || c == '_';
}

typedef struct {
    int pc, at, slot; /* slot >= 0: put `at` back there instead of going anywhere */
} Back;

static int run(const Rex *r, const char *text, int from, int *slot, Back *back, long *steps)
{
    int nback = 0, pc = 0, i = from, len = (int)strlen(text);
    for (int k = 0; k < REX_GROUPS * 2 + MAXMARKS; k++)
        slot[k] = -1;
    for (;;) {
        if (++*steps > MAXSTEPS) return -1;
        const Ins *in = &r->code[pc];
        int ok = 1;
        switch (in->op) {
        case I_CHAR:
        case I_ANY:
        case I_SET: {
            if (i >= len) {
                ok = 0;
                break;
            }
            const char *p = text + i;
            int c = next_char(&p);
            if (in->op == I_CHAR)
                ok = (r->no_case ? lower(c) : c) == in->c;
            else if (in->op == I_ANY)
                ok = c != '\n';
            else {
                const Set *s = &r->set[in->c];
                int other = c >= 'a' && c <= 'z' ? c - 32 : lower(c), hit = 0;
                for (int k = 0; k < s->n && !hit; k++)
                    hit = (c >= s->lo[k] && c <= s->hi[k]) || (r->no_case && other >= s->lo[k] && other <= s->hi[k]);
                ok = hit != s->neg;
            }
            if (ok) i = (int)(p - text), pc++;
            break;
        }
        case I_BOL:
            ok = i == 0;
            pc++;
            break;
        case I_EOL:
            ok = i == len;
            pc++;
            break;
        case I_WORDB:
        case I_NWORDB:
            ok = (word_at(text, i - 1) != word_at(text, i)) == (in->op == I_WORDB);
            pc++;
            break;
        case I_JMP:
            pc += in->x;
            break;
        case I_SPLIT:
            if (nback >= MAXBACK) return -1;
            back[nback++] = (Back){pc + in->y, i, -1};
            pc += in->x;
            break;
        case I_SAVE:
        case I_MARK: {
            int s = in->op == I_SAVE ? in->c : REX_GROUPS * 2 + in->c;
            if (nback >= MAXBACK) return -1;
            back[nback++] = (Back){0, slot[s], s};
            slot[s] = i;
            pc++;
            break;
        }
        case I_MOVED:
            ok = slot[REX_GROUPS * 2 + in->c] != i;
            pc++;
            break;
        case I_MATCH:
            return 1;
        }
        if (ok) continue;
        for (;;) { /* back to the last choice */
            if (!nback) return 0;
            Back b = back[--nback];
            if (b.slot >= 0) {
                slot[b.slot] = b.at;
                continue;
            }
            pc = b.pc, i = b.at;
            break;
        }
    }
}

int rex_find(const Rex *r, const char *text, int from, int at[REX_GROUPS * 2])
{
    Back *back = malloc(MAXBACK * sizeof *back);
    if (!back) return -1;
    int slot[REX_GROUPS * 2 + MAXMARKS], got = 0, len = (int)strlen(text);
    long steps = 0; /* shared by every starting place, so the whole search is bounded */
    for (int i = from; i <= len && !got; i++) {
        if (i < len && (text[i] & 0xC0) == 0x80) continue;
        got = run(r, text, i, slot, back, &steps);
    }
    free(back);
    if (got == 1) memcpy(at, slot, REX_GROUPS * 2 * sizeof *at);
    return got;
}
