/* The rest of the functions: included by sheet.c just ahead of call_fn. */

typedef struct {
    double *v;
    int n, cap;
} Nums;

static void nums_add(Nums *s, double x)
{
    if (s->n == s->cap) {
        int c = s->cap ? s->cap * 2 : 64;
        double *p = realloc(s->v, c * sizeof *p);
        if (!p) return;
        s->v = p;
        s->cap = c;
    }
    s->v[s->n++] = x;
}

/* every number among the arguments: cells of ranges, and single values */
static Nums nums_of(Val *a, int from, int n)
{
    Nums s = {0, 0, 0};
    for (int i = from; i < n; i++) {
        if (a[i].t == V_RANGE) {
            Rng g = rng_stack[(int)a[i].n];
            for (int r = g.r1; r <= g.r2 && r < MAXR; r++)
                for (int c = g.c1; c <= g.c2 && c < MAXC; c++) {
                    Val v = cell_val_in(B.s[g.sheet], r, c);
                    if (v.t == V_NUM) nums_add(&s, v.n);
                }
        } else {
            Val v = to_scalar(a[i]);
            if (v.t == V_NUM || v.t == V_BOOL) nums_add(&s, v.n);
        }
    }
    return s;
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

/* Excel serial day <-> calendar date (serial 25569 is 1 January 1970) */
static void serial_ymd(double serial, int *y, int *m, int *d)
{
    if (!(serial >= 0)) serial = 0;
    if (serial > 2958465) serial = 2958465; /* 31 December 9999, the last date Excel knows */
    long z = (long)floor(serial) - 25569 + 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    long doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yoe + era * 400 + (*m <= 2));
}

static double ymd_serial(int y, int m, int d)
{
    while (m > 12)
        m -= 12, y++;
    while (m < 1)
        m += 12, y--;
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (double)(era * 146097 + doe - 719468 + 25569 + d - 1);
}

static void arg_text(Val v, char *t, int max)
{
    v = to_scalar(v);
    val_text(&v, 0, t, max);
}

static double gcd2(double a, double b)
{
    while (b >= 1) {
        double r = fmod(a, b);
        a = b;
        b = r;
    }
    return a;
}

/* returns 0 when the name is not one of these */
/* the cell r rows down and c across in a range argument */
static Val rng_at(Val range, int r, int c)
{
    Rng g = rng_stack[(int)range.n];
    r += g.r1, c += g.c1;
    Sheet *sh = B.s[g.sheet];
    return r >= 0 && c >= 0 && r < MAXR && c < MAXC && sh->cells[r][c] ? cell_val_in(sh, r, c) : (Val){V_EMPTY};
}

/* a criterion as match_crit reads it: a bare number means "equal to" */
static void crit_text(Val v, char *out, int n)
{
    char t[120];
    val_text(&v, 0, t, sizeof t);
    snprintf(out, n, "%s%s", v.t == V_NUM ? "=" : "", t);
}

static int more_fn(const char *name, Val *a, int n, Val *out)
{
    int e = 0;
    char t[256], u[256], o[256];
#define IS(s)     (!strcasecmp(name, s))
#define ARG(i)    ((i) < n ? as_num(to_scalar(a[i]), &e) : 0)
#define IARG(i)   whole(ARG(i)) /* a count or index: a huge value must not overflow the cast */
#define RET(v)    return (*out = (v), 1)
#define NUMRET(x) RET(e ? verr("#VALUE!") : vnum(x))
#define WANT(k)                                                                                                        \
    if (n < (k)) RET(verr("#N/A"))
    if (IS("TRUE")) RET(vbool(1));
    if (IS("FALSE")) RET(vbool(0));
    if (IS("RAND")) RET(vnum(rand() / (RAND_MAX + 1.0)));
    if (IS("RANDBETWEEN")) {
        WANT(2);
        double lo = ceil(ARG(0)), hi = floor(ARG(1));
        if (hi < lo) RET(verr("#NUM!"));
        NUMRET(lo + floor(rand() / (RAND_MAX + 1.0) * (hi - lo + 1)));
    }
    /* one number in, one out */
    {
        static const struct {
            const char *n;
            double (*f)(double);
        } m[] = {{"ASIN", asin}, {"ACOS", acos}, {"ATAN", atan},   {"SINH", sinh},
                 {"COSH", cosh}, {"TANH", tanh}, {"TRUNC", trunc}, {NULL, NULL}};
        for (int i = 0; m[i].n; i++)
            if (IS(m[i].n)) {
                WANT(1);
                double x = ARG(0);
                if (n > 1 && m[i].f == trunc) {
                    double p = pow(10, ARG(1));
                    NUMRET(trunc(x * p) / p);
                }
                NUMRET(m[i].f(x));
            }
    }
    if (IS("DEGREES")) NUMRET(ARG(0) * 180 / M_PI);
    if (IS("RADIANS")) NUMRET(ARG(0) * M_PI / 180);
    if (IS("ATAN2")) NUMRET(atan2(ARG(1), ARG(0)));
    if (IS("EVEN")) NUMRET(ARG(0) < 0 ? -2 * ceil(-ARG(0) / 2) : 2 * ceil(ARG(0) / 2));
    if (IS("ODD")) {
        double x = ARG(0), r = 2 * ceil((fabs(x) - 1) / 2) + 1;
        if (r < 1) r = 1;
        NUMRET(x < 0 ? -r : r);
    }
    if (IS("ISEVEN")) RET(vbool(fmod(trunc(ARG(0)), 2) == 0));
    if (IS("ISODD")) RET(vbool(fmod(trunc(ARG(0)), 2) != 0));
    if (IS("QUOTIENT")) {
        double d = ARG(1);
        if (d == 0) RET(verr("#DIV/0!"));
        NUMRET(trunc(ARG(0) / d));
    }
    if (IS("MROUND")) {
        double m = ARG(1);
        NUMRET(m ? floor(ARG(0) / m + 0.5) * m : 0);
    }
    if (IS("FACT")) {
        double x = floor(ARG(0)), r = 1;
        if (x < 0 || x > 170) RET(verr("#NUM!"));
        for (int i = 2; i <= x; i++)
            r *= i;
        NUMRET(r);
    }
    if (IS("COMBIN") || IS("PERMUT")) {
        double N = floor(ARG(0)), k = floor(ARG(1)), r = 1;
        if (N < 0 || k < 0 || k > N || N > 1000) RET(verr("#NUM!"));
        for (int i = 0; i < k; i++)
            r *= IS("COMBIN") ? (N - i) / (k - i) : N - i;
        NUMRET(floor(r + 0.5));
    }
    if (IS("GCD") || IS("LCM") || IS("SUMSQ") || IS("GEOMEAN") || IS("HARMEAN") || IS("MODE") || IS("VAR") ||
        IS("VARP") || IS("STDEVP") || IS("AVEDEV")) {
        Nums s = nums_of(a, 0, n);
        double r = 0, mean = 0;
        Val v = {V_EMPTY};
        for (int i = 0; i < s.n; i++)
            mean += s.v[i];
        if (s.n) mean /= s.n;
        if (!s.n)
            v = verr("#NUM!");
        else if (IS("GCD") || IS("LCM")) {
            r = floor(fabs(s.v[0]));
            for (int i = 1; i < s.n; i++) {
                double x = floor(fabs(s.v[i])), g = gcd2(r, x);
                r = IS("GCD") ? g : g ? r / g * x : 0;
            }
            v = vnum(r);
        } else if (IS("SUMSQ")) {
            for (int i = 0; i < s.n; i++)
                r += s.v[i] * s.v[i];
            v = vnum(r);
        } else if (IS("GEOMEAN") || IS("HARMEAN")) {
            int bad = 0;
            for (int i = 0; i < s.n; i++) {
                if (s.v[i] <= 0)
                    bad = 1;
                else
                    r += IS("GEOMEAN") ? log(s.v[i]) : 1 / s.v[i];
            }
            v = bad ? verr("#NUM!") : vnum(IS("GEOMEAN") ? exp(r / s.n) : s.n / r);
        } else if (IS("MODE")) {
            int best = 1;
            qsort(s.v, s.n, sizeof *s.v, cmp_double);
            for (int i = 0, j; i < s.n; i = j) {
                for (j = i + 1; j < s.n && s.v[j] == s.v[i]; j++) {
                }
                if (j - i > best) best = j - i, r = s.v[i];
            }
            v = best > 1 ? vnum(r) : verr("#N/A");
        } else {
            for (int i = 0; i < s.n; i++)
                r += IS("AVEDEV") ? fabs(s.v[i] - mean) : (s.v[i] - mean) * (s.v[i] - mean);
            int d = IS("VAR") ? s.n - 1 : s.n;
            v = !d ? verr("#DIV/0!") : vnum(IS("STDEVP") ? sqrt(r / d) : r / d);
        }
        free(s.v);
        RET(v);
    }
    if (IS("LARGE") || IS("SMALL") || IS("PERCENTILE")) {
        WANT(2);
        Nums s = nums_of(a, 0, 1);
        double k = ARG(1);
        Val v;
        qsort(s.v, s.n, sizeof *s.v, cmp_double);
        if (IS("PERCENTILE")) {
            if (!s.n || k < 0 || k > 1)
                v = verr("#NUM!");
            else {
                double at = k * (s.n - 1);
                int i = (int)at;
                v = vnum(i + 1 < s.n ? s.v[i] + (at - i) * (s.v[i + 1] - s.v[i]) : s.v[i]);
            }
        } else
            v = k < 1 || k > s.n ? verr("#NUM!") : vnum(s.v[IS("LARGE") ? s.n - (int)k : (int)k - 1]);
        free(s.v);
        RET(v);
    }
    if (IS("RANK")) {
        WANT(2);
        double x = ARG(0);
        int asc = n > 2 && ARG(2) != 0, rank = 1, found = 0;
        Nums s = nums_of(a, 1, 2);
        for (int i = 0; i < s.n; i++) {
            if (asc ? s.v[i] < x : s.v[i] > x) rank++;
            if (s.v[i] == x) found = 1;
        }
        free(s.v);
        RET(found ? vnum(rank) : verr("#N/A"));
    }
    if (IS("CHOOSE")) {
        WANT(2);
        int k = IARG(0);
        if (k < 1 || k >= n) RET(verr("#VALUE!"));
        RET(to_scalar(a[k]));
    }
    if (IS("IFS")) {
        for (int i = 0; i + 1 < n; i += 2) {
            Val c = to_scalar(a[i]);
            if (c.n != 0) RET(to_scalar(a[i + 1]));
        }
        RET(verr("#N/A"));
    }
    if (IS("XOR")) {
        int r = 0;
        for (int i = 0; i < n; i++)
            r ^= to_scalar(a[i]).n != 0;
        RET(vbool(r));
    }
    /* text */
    if (IS("PROPER")) {
        WANT(1);
        arg_text(a[0], t, sizeof t);
        for (int i = 0, in = 0; t[i]; i++) {
            char c = t[i];
            int letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
            if (letter) t[i] = in ? (c | 32) : (c & ~32);
            in = letter;
        }
        RET(vstr(t));
    }
    if (IS("EXACT")) {
        WANT(2);
        arg_text(a[0], t, sizeof t);
        arg_text(a[1], u, sizeof u);
        RET(vbool(!strcmp(t, u)));
    }
    if (IS("REPT")) {
        WANT(2);
        arg_text(a[0], t, sizeof t);
        int k = IARG(1), len = 0;
        o[0] = 0;
        for (int i = 0; i < k && len + (int)strlen(t) < (int)sizeof o - 1; i++)
            len += snprintf(o + len, sizeof o - len, "%s", t);
        RET(vstr(o));
    }
    if (IS("FIND") || IS("SEARCH")) {
        WANT(2);
        arg_text(a[0], t, sizeof t);
        arg_text(a[1], u, sizeof u);
        int from = n > 2 ? IARG(2) : 1, L = strlen(u), k = strlen(t);
        for (int i = from < 1 ? L : from - 1; i + k <= L; i++)
            if (IS("FIND") ? !strncmp(u + i, t, k) : !strncasecmp(u + i, t, k)) RET(vnum(i + 1));
        RET(verr("#VALUE!"));
    }
    if (IS("SUBSTITUTE")) {
        WANT(3);
        char w[256];
        arg_text(a[0], t, sizeof t);
        arg_text(a[1], u, sizeof u);
        arg_text(a[2], w, sizeof w);
        int k = strlen(u), len = 0;
        for (const char *p = t; *p && len < (int)sizeof o - 1;) {
            if (k && !strncmp(p, u, k)) {
                len += snprintf(o + len, sizeof o - len, "%s", w);
                p += k;
            } else
                o[len++] = *p++;
        }
        o[len < (int)sizeof o ? len : (int)sizeof o - 1] = 0;
        RET(vstr(o));
    }
    if (IS("REPLACE")) {
        WANT(4);
        arg_text(a[0], t, sizeof t);
        arg_text(a[3], u, sizeof u);
        int at = IARG(1) - 1, k = IARG(2), L = strlen(t);
        if (at < 0 || k < 0) RET(verr("#VALUE!"));
        if (at > L) at = L;
        if (k > L - at) k = L - at;
        snprintf(o, sizeof o, "%.*s%s%s", at, t, u, t + at + k);
        RET(vstr(o));
    }
    if (IS("CHAR")) {
        o[0] = (char)ARG(0), o[1] = 0;
        RET(vstr(o));
    }
    if (IS("CODE")) {
        WANT(1);
        arg_text(a[0], t, sizeof t);
        RET(vnum((unsigned char)t[0]));
    }
    /* dates */
    if (IS("DATE")) {
        WANT(3);
        NUMRET(ymd_serial(IARG(0), IARG(1), IARG(2)));
    }
    if (IS("YEAR") || IS("MONTH") || IS("DAY") || IS("WEEKDAY")) {
        WANT(1);
        double s = ARG(0);
        int y, m, d;
        serial_ymd(s, &y, &m, &d);
        if (IS("WEEKDAY")) NUMRET((double)(((long)floor(s) - 1) % 7 + 1));
        NUMRET(IS("YEAR") ? y : IS("MONTH") ? m : d);
    }
    if (IS("HOUR") || IS("MINUTE") || IS("SECOND")) {
        WANT(1);
        double s = ARG(0);
        long secs = (long)floor((s - floor(s)) * 86400 + 0.5);
        NUMRET(IS("HOUR") ? secs / 3600 : IS("MINUTE") ? secs / 60 % 60 : secs % 60);
    }
    if (IS("DAYS")) NUMRET(floor(ARG(0)) - floor(ARG(1)));
    if (IS("EDATE") || IS("EOMONTH")) {
        WANT(2);
        int y, m, d, add = IARG(1);
        serial_ymd(ARG(0), &y, &m, &d);
        double last = ymd_serial(y, m + add + 1, 1) - 1, same = ymd_serial(y, m + add, d);
        NUMRET(IS("EOMONTH") || same > last ? last : same);
    }
    /* money: rate per period, number of periods, payment, present value */
    if (IS("PMT") || IS("FV") || IS("PV")) {
        WANT(3);
        double r = ARG(0), np = ARG(1), x = ARG(2), y = n > 3 ? ARG(3) : 0, g = pow(1 + r, np);
        if (np == 0) RET(verr("#NUM!"));
        if (IS("PMT")) NUMRET(r ? -(x * g + y) * r / (g - 1) : -(x + y) / np);
        if (IS("FV")) NUMRET(r ? -(y * g + x * (g - 1) / r) : -(y + x * np));
        NUMRET(r ? -(y + x * (g - 1) / r) / g : -(y + x * np));
    }
    if (IS("NPV")) {
        WANT(2);
        double r = ARG(0), sum = 0, g = 1 + r;
        Nums s = nums_of(a, 1, n);
        for (int i = 0; i < s.n; i++, g *= 1 + r)
            sum += s.v[i] / g;
        free(s.v);
        NUMRET(sum);
    }
    /* lookup */
    if (IS("INDEX")) {
        WANT(2);
        if (a[0].t != V_RANGE) RET(verr("#VALUE!"));
        Rng g = rng_stack[(int)a[0].n];
        int r = IARG(1), c = n > 2 ? IARG(2) : 1;
        if (n < 3 && g.r1 == g.r2) c = r, r = 1;
        if (r < 1 || c < 1 || g.r1 + r - 1 > g.r2 || g.c1 + c - 1 > g.c2) RET(verr("#REF!"));
        RET(cell_val_in(B.s[g.sheet], g.r1 + r - 1, g.c1 + c - 1));
    }
    if (IS("MATCH")) {
        WANT(2);
        if (a[1].t != V_RANGE) RET(verr("#VALUE!"));
        Rng g = rng_stack[(int)a[1].n];
        Val key = to_scalar(a[0]);
        int type = n > 2 ? IARG(2) : 1, best = 0, col = g.c1 == g.c2;
        int len = col ? g.r2 - g.r1 + 1 : g.c2 - g.c1 + 1;
        for (int i = 0; i < len; i++) {
            Val v = cell_val_in(B.s[g.sheet], g.r1 + (col ? i : 0), g.c1 + (col ? 0 : i));
            if (v.t == V_EMPTY) continue;
            int c = cmp_vals(v, key);
            if (c == 0) RET(vnum(i + 1));
            if ((type > 0 && c < 0) || (type < 0 && c > 0)) best = i + 1;
        }
        RET(type && best ? vnum(best) : verr("#N/A"));
    }
    if (IS("HLOOKUP")) {
        WANT(3);
        if (a[1].t != V_RANGE) RET(verr("#VALUE!"));
        Rng g = rng_stack[(int)a[1].n];
        Val key = to_scalar(a[0]);
        int row = IARG(2) - 1, exact = n > 3 && to_scalar(a[3]).n == 0, best = -1;
        if (row < 0 || g.r1 + row > g.r2) RET(verr("#REF!"));
        for (int c = g.c1; c <= g.c2 && c < MAXC; c++) {
            Val v = cell_val_in(B.s[g.sheet], g.r1, c);
            if (v.t == V_EMPTY) continue;
            int k = cmp_vals(v, key);
            if (k == 0) {
                best = c;
                break;
            }
            if (!exact && k < 0) best = c;
        }
        RET(best < 0 ? verr("#N/A") : cell_val_in(B.s[g.sheet], g.r1 + row, best));
    }
    /* several conditions at once: (range, criterion) pairs, all of one shape */
    if (IS("SUMIFS") || IS("COUNTIFS") || IS("AVERAGEIFS") || IS("MAXIFS") || IS("MINIFS")) {
        int count = IS("COUNTIFS"), first = count ? 0 : 1;
        WANT(first + 2);
        if ((n - first) % 2 || a[0].t != V_RANGE) RET(verr("#VALUE!"));
        Rng base = rng_stack[(int)a[0].n];
        int rows = base.r2 - base.r1, cols = base.c2 - base.c1;
        static char crit[8][128];
        for (int k = first; k < n; k += 2) {
            if (a[k].t != V_RANGE) RET(verr("#VALUE!"));
            Rng g = rng_stack[(int)a[k].n];
            if (g.r2 - g.r1 != rows || g.c2 - g.c1 != cols) RET(verr("#VALUE!"));
            crit_text(to_scalar(a[k + 1]), crit[(k - first) / 2], sizeof crit[0]);
        }
        double sum = 0, mx = -1e308, mn = 1e308;
        int met = 0, numbers = 0;
        for (int r = 0; r <= rows && base.r1 + r < MAXR; r++)
            for (int c = 0; c <= cols && base.c1 + c < MAXC; c++) {
                int ok = 1;
                for (int k = first; k < n && ok; k += 2)
                    ok = match_crit(rng_at(a[k], r, c), crit[(k - first) / 2]);
                if (!ok) continue;
                met++;
                Val v = count ? vnum(0) : rng_at(a[0], r, c);
                if (v.t != V_NUM) continue;
                numbers++;
                sum += v.n;
                if (v.n > mx) mx = v.n;
                if (v.n < mn) mn = v.n;
            }
        if (count) RET(vnum(met));
        if (IS("SUMIFS")) RET(vnum(sum));
        if (IS("AVERAGEIFS")) RET(numbers ? vnum(sum / numbers) : verr("#DIV/0!"));
        RET(vnum(!numbers ? 0 : IS("MAXIFS") ? mx : mn));
    }
    if (IS("XLOOKUP")) {
        WANT(3);
        if (a[1].t != V_RANGE || a[2].t != V_RANGE) RET(verr("#VALUE!"));
        Val key = to_scalar(a[0]);
        Rng g = rng_stack[(int)a[1].n];
        int down = g.c1 == g.c2, len = down ? g.r2 - g.r1 + 1 : g.c2 - g.c1 + 1;
        for (int i = 0; i < len; i++) {
            Val v = rng_at(a[1], down ? i : 0, down ? 0 : i);
            if (v.t != V_EMPTY && !cmp_vals(v, key)) RET(rng_at(a[2], down ? i : 0, down ? 0 : i));
        }
        RET(n > 3 ? to_scalar(a[3]) : verr("#N/A"));
    }
    if (IS("SWITCH")) {
        WANT(3);
        Val key = to_scalar(a[0]);
        int i = 1;
        for (; i + 1 < n; i += 2)
            if (!cmp_vals(to_scalar(a[i]), key)) RET(to_scalar(a[i + 1]));
        RET(i < n ? to_scalar(a[i]) : verr("#N/A"));
    }
    if (IS("NA")) RET(verr("#N/A"));
    if (IS("IFNA")) {
        WANT(2);
        Val v = to_scalar(a[0]);
        RET(v.t == V_ERR && !strcmp(v.s, "#N/A") ? to_scalar(a[1]) : v);
    }
    if (IS("ISNA")) {
        WANT(1);
        Val v = to_scalar(a[0]);
        RET(vbool(v.t == V_ERR && !strcmp(v.s, "#N/A")));
    }
    if (IS("ISLOGICAL")) {
        WANT(1);
        RET(vbool(to_scalar(a[0]).t == V_BOOL));
    }
    if (IS("N")) {
        WANT(1);
        Val v = to_scalar(a[0]);
        RET(vnum(v.t == V_NUM || v.t == V_BOOL ? v.n : 0));
    }
    if (IS("T")) {
        WANT(1);
        Val v = to_scalar(a[0]);
        RET(v.t == V_STR ? v : vstr(""));
    }
    if (IS("CLEAN")) {
        WANT(1);
        Val v = to_scalar(a[0]);
        val_text(&v, 0, t, sizeof t);
        int k = 0;
        for (int i = 0; t[i]; i++)
            if ((u8)t[i] >= 32) t[k++] = t[i];
        t[k] = 0;
        RET(vstr(t));
    }
    if (IS("TEXTJOIN")) {
        WANT(3);
        Val sep = to_scalar(a[0]);
        val_text(&sep, 0, u, sizeof u);
        int skip = to_scalar(a[1]).n != 0, len = 0, any = 0;
        o[0] = 0;
        for (int i = 2; i < n; i++) {
            Rng g = {0};
            int rows = 0, cols = 0;
            if (a[i].t == V_RANGE) {
                g = rng_stack[(int)a[i].n];
                rows = g.r2 - g.r1;
                cols = g.c2 - g.c1;
            }
            for (int r = 0; r <= rows && r < MAXR; r++)
                for (int c = 0; c <= cols && c < MAXC; c++) {
                    Val v = a[i].t == V_RANGE ? rng_at(a[i], r, c) : to_scalar(a[i]);
                    val_text(&v, 0, t, sizeof t);
                    if (skip && !t[0]) continue;
                    if (len < (int)sizeof o - 1) len += snprintf(o + len, sizeof o - len, "%s%s", any ? u : "", t);
                    if (len >= (int)sizeof o) len = sizeof o - 1;
                    any = 1;
                }
        }
        RET(vstr(o));
    }
    if (IS("FIXED") || IS("DOLLAR")) {
        WANT(1);
        double x = ARG(0), d = n > 1 ? ARG(1) : 2;
        if (e) RET(verr("#VALUE!"));
        if (d < 0) d = 0;
        if (d > 9) d = 9;
        char num[64];
        snprintf(num, sizeof num, "%.*f", (int)d, fabs(x));
        int whole = (int)strcspn(num, "."), k = 0, commas = !(IS("FIXED") && n > 2 && to_scalar(a[2]).n != 0);
        if (x < 0) t[k++] = '-';
        if (IS("DOLLAR")) t[k++] = '$';
        for (int i = 0; num[i]; i++) {
            if (commas && i && i < whole && (whole - i) % 3 == 0) t[k++] = ',';
            t[k++] = num[i];
        }
        t[k] = 0;
        RET(vstr(t));
    }
    if (IS("SQRTPI")) {
        WANT(1);
        double x = ARG(0);
        if (x < 0) RET(verr("#NUM!"));
        NUMRET(sqrt(x * M_PI));
    }
    if (IS("AVERAGEA")) {
        WANT(1);
        double sum = 0;
        int cnt = 0;
        for (int i = 0; i < n; i++) {
            Rng g = {0};
            int rows = 0, cols = 0;
            if (a[i].t == V_RANGE) {
                g = rng_stack[(int)a[i].n];
                rows = g.r2 - g.r1;
                cols = g.c2 - g.c1;
            }
            for (int r = 0; r <= rows && r < MAXR; r++)
                for (int c = 0; c <= cols && c < MAXC; c++) {
                    Val v = a[i].t == V_RANGE ? rng_at(a[i], r, c) : to_scalar(a[i]);
                    if (v.t == V_EMPTY) continue;
                    if (v.t == V_NUM || v.t == V_BOOL) sum += v.n;
                    cnt++;
                }
        }
        RET(cnt ? vnum(sum / cnt) : verr("#DIV/0!"));
    }
    if (IS("SUBTOTAL")) {
        WANT(2);
        static const char *const what[11] = {"AVERAGE", "COUNT", "COUNTA", "MAX",  "MIN", "PRODUCT",
                                             "STDEV",   "",      "SUM",    "",     ""};
        int k = IARG(0) % 100;
        if (k < 1 || k > 11 || !what[k - 1][0]) RET(verr("#VALUE!"));
        RET(fn_agg(what[k - 1], a + 1, n - 1));
    }
    /* dates */
    if (IS("WEEKNUM")) {
        WANT(1);
        double s = floor(ARG(0));
        int y, m, d, monday = n > 1 && IARG(1) == 2;
        if (e || s < 0) RET(verr("#VALUE!"));
        serial_ymd(s, &y, &m, &d);
        double jan1 = ymd_serial(y, 1, 1);
        int lead = ((long)jan1 + (monday ? 5 : 6)) % 7;
        RET(vnum(floor((s - jan1 + lead) / 7) + 1));
    }
    if (IS("NETWORKDAYS") || IS("WORKDAY")) {
        WANT(2);
        double from = floor(ARG(0)), to = floor(ARG(1));
        if (e || from < 0 || fabs(to) > 200000 || from > 200000) RET(verr("#VALUE!"));
        Nums off = nums_of(a, 2, n);
        int count = IS("NETWORKDAYS"), step = (count ? to >= from : to >= 0) ? 1 : -1, days = 0;
        long want = count ? 0 : labs((long)to), s = (long)from;
        if (count) {
            for (;; s += step) {
                int dow = (s + 6) % 7, holiday = 0;
                for (int i = 0; i < off.n; i++)
                    holiday |= floor(off.v[i]) == (double)s;
                if (dow != 0 && dow != 6 && !holiday) days++;
                if (s == (long)to) break;
            }
            free(off.v);
            RET(vnum(days * step));
        }
        while (want > 0 && s > 0 && s < 400000) {
            s += step;
            int dow = (s + 6) % 7, holiday = 0;
            for (int i = 0; i < off.n; i++)
                holiday |= floor(off.v[i]) == (double)s;
            if (dow != 0 && dow != 6 && !holiday) want--;
        }
        free(off.v);
        RET(vnum(s));
    }
    if (IS("DATEDIF")) {
        WANT(3);
        double from = floor(ARG(0)), to = floor(ARG(1));
        Val unit = to_scalar(a[2]);
        if (e || unit.t != V_STR || from < 0 || to < from) RET(verr("#NUM!"));
        int y1, m1, d1, y2, m2, d2;
        serial_ymd(from, &y1, &m1, &d1);
        serial_ymd(to, &y2, &m2, &d2);
        int months = (y2 - y1) * 12 + m2 - m1 - (d2 < d1);
        if (!strcasecmp(unit.s, "d")) RET(vnum(to - from));
        if (!strcasecmp(unit.s, "m")) RET(vnum(months));
        if (!strcasecmp(unit.s, "y")) RET(vnum(months / 12));
        RET(verr("#NUM!"));
    }
    if (IS("TIME")) {
        WANT(3);
        double secs = floor(ARG(0)) * 3600 + floor(ARG(1)) * 60 + floor(ARG(2));
        if (secs < 0) RET(verr("#NUM!"));
        NUMRET(fmod(secs, 86400) / 86400);
    }
    /* money */
    if (IS("SLN")) {
        WANT(3);
        double cost = ARG(0), salvage = ARG(1), life = ARG(2);
        if (!life) RET(verr("#DIV/0!"));
        NUMRET((cost - salvage) / life);
    }
    if (IS("NPER")) {
        WANT(3);
        double r = ARG(0), pmt = ARG(1), pv = ARG(2), fv = ARG(3), type = ARG(4) != 0;
        if (e) RET(verr("#VALUE!"));
        double x = r ? (pmt * (1 + r * type) - fv * r) / (pv * r + pmt * (1 + r * type)) : 0;
        if (!r ? !pmt : x <= 0 || r <= -1) RET(verr("#NUM!"));
        RET(vnum(r ? log(x) / log(1 + r) : -(pv + fv) / pmt));
    }
    if (IS("IRR") || IS("RATE")) {
        int irr = IS("IRR");
        WANT(irr ? 1 : 3);
        Nums flow = irr ? nums_of(a, 0, 1) : (Nums){0, 0, 0};
        double nper = irr ? 0 : ARG(0), pmt = irr ? 0 : ARG(1), pv = irr ? 0 : ARG(2), fv = irr ? 0 : ARG(3),
               type = irr ? 0 : ARG(4) != 0;
        double r = irr ? (n > 1 ? ARG(1) : 0.1) : (n > 5 ? ARG(5) : 0.1), found = 0;
        for (int it = 0; it < 80 && !e && !found; it++) {
            double f[2];
            for (int k = 0; k < 2; k++) {
                double x = r + k * 1e-6;
                if (irr) {
                    f[k] = 0;
                    double d = 1;
                    for (int i = 0; i < flow.n; i++, d *= 1 + x)
                        f[k] += flow.v[i] / d;
                } else {
                    double g = pow(1 + x, nper);
                    f[k] = pv * g + pmt * (1 + x * type) * (x ? (g - 1) / x : nper) + fv;
                }
            }
            double slope = (f[1] - f[0]) / 1e-6;
            if (!slope) break;
            double next = r - f[0] / slope;
            if (next <= -0.999999) next = (r - 0.999999) / 2;
            if (fabs(next - r) < 1e-9) found = 1;
            r = next;
        }
        free(flow.v);
        RET(found ? vnum(r) : verr("#NUM!"));
    }
    /* other number bases */
    if (IS("ROMAN")) {
        WANT(1);
        int x = IARG(0);
        if (e || x < 0 || x > 3999) RET(verr("#VALUE!"));
        static const int val[13] = {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
        static const char *const sym[13] = {"M",  "CM", "D",  "CD", "C",  "XC", "L",
                                            "XL", "X",  "IX", "V",  "IV", "I"};
        int k = 0;
        for (int i = 0; i < 13; i++)
            for (; x >= val[i]; x -= val[i])
                k += snprintf(t + k, sizeof t - k, "%s", sym[i]);
        t[k] = 0;
        RET(vstr(t));
    }
    if (IS("DEC2BIN") || IS("DEC2HEX")) {
        WANT(1);
        double x = floor(ARG(0));
        if (e || x < 0 || x > (IS("DEC2BIN") ? 511 : 4294967295.0)) RET(verr("#NUM!"));
        unsigned v = (unsigned)x, base = IS("DEC2BIN") ? 2 : 16;
        char rev[40];
        int k = 0, len = 0;
        do
            rev[k++] = "0123456789ABCDEF"[v % base];
        while ((v /= base));
        for (int pad = n > 1 ? IARG(1) : 0; pad > k && len < 32; pad--)
            t[len++] = '0';
        while (k)
            t[len++] = rev[--k];
        t[len] = 0;
        RET(vstr(t));
    }
    if (IS("BIN2DEC") || IS("HEX2DEC")) {
        WANT(1);
        Val v = to_scalar(a[0]);
        val_text(&v, 0, t, sizeof t);
        char *end;
        unsigned long long x = strtoull(t, &end, IS("BIN2DEC") ? 2 : 16);
        if (*end || strlen(t) > 10) RET(verr("#NUM!"));
        RET(vnum((double)x));
    }
#undef IS
#undef ARG
#undef RET
#undef NUMRET
#undef WANT
    return 0;
}
