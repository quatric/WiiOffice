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
static int more_fn(const char *name, Val *a, int n, Val *out)
{
    int e = 0;
    char t[256], u[256], o[256];
#define IS(s)     (!strcasecmp(name, s))
#define ARG(i)    ((i) < n ? as_num(to_scalar(a[i]), &e) : 0)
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
        int k = (int)ARG(0);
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
        int k = (int)ARG(1), len = 0;
        o[0] = 0;
        for (int i = 0; i < k && len + (int)strlen(t) < (int)sizeof o - 1; i++)
            len += snprintf(o + len, sizeof o - len, "%s", t);
        RET(vstr(o));
    }
    if (IS("FIND") || IS("SEARCH")) {
        WANT(2);
        arg_text(a[0], t, sizeof t);
        arg_text(a[1], u, sizeof u);
        int from = n > 2 ? (int)ARG(2) : 1, L = strlen(u), k = strlen(t);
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
        int at = (int)ARG(1) - 1, k = (int)ARG(2), L = strlen(t);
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
        NUMRET(ymd_serial((int)ARG(0), (int)ARG(1), (int)ARG(2)));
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
        int y, m, d, add = (int)ARG(1);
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
        int r = (int)ARG(1), c = n > 2 ? (int)ARG(2) : 1;
        if (n < 3 && g.r1 == g.r2) c = r, r = 1;
        if (r < 1 || c < 1 || g.r1 + r - 1 > g.r2 || g.c1 + c - 1 > g.c2) RET(verr("#REF!"));
        RET(cell_val_in(B.s[g.sheet], g.r1 + r - 1, g.c1 + c - 1));
    }
    if (IS("MATCH")) {
        WANT(2);
        if (a[1].t != V_RANGE) RET(verr("#VALUE!"));
        Rng g = rng_stack[(int)a[1].n];
        Val key = to_scalar(a[0]);
        int type = n > 2 ? (int)ARG(2) : 1, best = 0, col = g.c1 == g.c2;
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
        int row = (int)ARG(2) - 1, exact = n > 3 && to_scalar(a[3]).n == 0, best = -1;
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
#undef IS
#undef ARG
#undef RET
#undef NUMRET
#undef WANT
    return 0;
}
