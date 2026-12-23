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
                    Val v = cell_val_in(sheet_at(g.sheet), r, c);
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
    Sheet *sh = sheet_at(g.sheet);
    return r >= 0 && c >= 0 && r < MAXR && c < MAXC && sh->cells[r][c] ? cell_val_in(sh, r, c) : (Val){V_EMPTY};
}

/* a criterion as match_crit reads it: a bare number means "equal to" */
static void crit_text(Val v, char *out, int n)
{
    char t[120];
    val_text(&v, 0, t, sizeof t);
    snprintf(out, n, "%s%s", v.t == V_NUM ? "=" : "", t);
}

/* the number at position k of a range, counted row by row; 0 if it holds none */
static int num_at(Val a, int k, double *x)
{
    if (a.t != V_RANGE) {
        *x = a.n;
        return !k && a.t == V_NUM;
    }
    Rng g = rng_stack[(int)a.n];
    int w = g.c2 - g.c1 + 1, r = g.r1 + k / w, c = g.c1 + k % w;
    if (r > g.r2 || r >= MAXR || c >= MAXC) return 0;
    Val v = cell_val_in(sheet_at(g.sheet), r, c);
    *x = v.n;
    return v.t == V_NUM;
}
static int size_of(Val a)
{
    if (a.t != V_RANGE) return 1;
    Rng g = rng_stack[(int)a.n];
    long n = (long)(g.r2 - g.r1 + 1) * (g.c2 - g.c1 + 1);
    return n > 100000 ? 100000 : (int)n;
}

/* sums over the places where both lists hold a number */
typedef struct {
    int n;
    double mx, my, sxx, syy, sxy;
} Fit;
static Fit fit_of(Val ys, Val xs)
{
    Fit f = {0, 0, 0, 0, 0, 0};
    int n = size_of(ys) < size_of(xs) ? size_of(ys) : size_of(xs);
    for (int i = 0; i < n; i++) {
        double x, y;
        if (!num_at(xs, i, &x) || !num_at(ys, i, &y)) continue;
        /* running means, so large values lose no precision */
        double dx = x - f.mx, dy = y - f.my;
        f.n++;
        f.mx += dx / f.n;
        f.my += dy / f.n;
        f.sxx += dx * (x - f.mx);
        f.syy += dy * (y - f.my);
        f.sxy += dx * (y - f.my);
    }
    return f;
}

/* the level payment of a loan, and what is still owed after some of them */
/* the lower regularised incomplete gamma, P(a, x) */
static double gamma_low(double a, double x)
{
    if (x <= 0) return 0;
    double front = exp(a * log(x) - x - lgamma(a));
    if (x < a + 1) { /* the series */
        double term = 1 / a, sum = term;
        for (int i = 1; i < 2000 && fabs(term) > fabs(sum) * 1e-16; i++)
            sum += term *= x / (a + i);
        return sum * front;
    }
    double b = x + 1 - a, c = 1e300, d = 1 / b, h = d; /* the continued fraction, for what is left above */
    for (int i = 1; i < 2000; i++) {
        double k = -i * (i - a);
        b += 2;
        d = k * d + b;
        d = 1 / (fabs(d) < 1e-300 ? 1e-300 : d);
        c = b + k / c;
        if (fabs(c) < 1e-300) c = 1e-300;
        h *= d * c;
        if (fabs(d * c - 1) < 1e-16) break;
    }
    return 1 - h * front;
}

static double beta_frac(double x, double a, double b)
{
    double c = 1, d = 1 - (a + b) * x / (a + 1);
    d = 1 / (fabs(d) < 1e-300 ? 1e-300 : d);
    double h = d;
    for (int m = 1; m < 500; m++) {
        double step = 1;
        for (int half = 0; half < 2; half++) {
            double k = half ? -(a + m) * (a + b + m) * x / ((a + 2 * m) * (a + 2 * m + 1))
                            : m * (b - m) * x / ((a + 2 * m - 1) * (a + 2 * m));
            d = 1 + k * d;
            d = 1 / (fabs(d) < 1e-300 ? 1e-300 : d);
            c = 1 + k / c;
            if (fabs(c) < 1e-300) c = 1e-300;
            h *= step = d * c;
        }
        if (fabs(step - 1) < 1e-16) break;
    }
    return h;
}

/* the regularised incomplete beta, I_x(a, b) */
static double beta_low(double x, double a, double b)
{
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    double front = exp(lgamma(a + b) - lgamma(a) - lgamma(b) + a * log(x) + b * log(1 - x));
    if (x < (a + 1) / (a + b + 2)) return front * beta_frac(x, a, b) / a;
    return 1 - front * beta_frac(1 - x, b, a) / b;
}

/* how much of each distribution lies below x; kind 0 chi-square, 1 t, 2 F, 3 gamma, 4 beta */
static double dist_below(int kind, double x, double p, double q)
{
    if (kind == 0) return gamma_low(p / 2, x / 2);
    if (kind == 1) {
        double both = beta_low(p / (p + x * x), p / 2, 0.5);
        return x > 0 ? 1 - both / 2 : both / 2;
    }
    if (kind == 2) return x <= 0 ? 0 : beta_low(p * x / (p * x + q), p / 2, q / 2);
    if (kind == 3) return gamma_low(p, x / q);
    return beta_low(x, p, q);
}

/* the x with that much below it */
static double dist_inverse(int kind, double below, double p, double q)
{
    if (kind == 1 && below == 0.5) return 0; /* Student's t is even about zero: searching only nears it */
    double lo = 0, hi = 1;
    if (kind != 4) {
        if (kind == 1) lo = -1;
        while (kind == 1 && lo > -1e300 && dist_below(kind, lo, p, q) > below)
            lo *= 2;
        while (hi < 1e300 && dist_below(kind, hi, p, q) < below)
            hi *= 2;
    }
    for (int i = 0; i < 200; i++) {
        double mid = lo + (hi - lo) / 2;
        if (mid <= lo || mid >= hi) break;
        if (dist_below(kind, mid, p, q) < below)
            lo = mid;
        else
            hi = mid;
    }
    return lo + (hi - lo) / 2;
}

static double log_choose(double n, double k)
{
    return lgamma(n + 1) - lgamma(k + 1) - lgamma(n - k + 1);
}

/* the part of a year from one date to a later one, counted the way the basis says (0 to 4) */
static double year_frac(double from, double to, int basis)
{
    int y1, m1, d1, y2, m2, d2;
    serial_ymd(from, &y1, &m1, &d1);
    serial_ymd(to, &y2, &m2, &d2);
    if (basis == 2 || basis == 3) return (to - from) / (basis == 2 ? 360 : 365);
    if (basis == 0 || basis == 4) { /* months of 30 days */
        if (basis == 0) {
            int feb1 = m1 == 2 && ymd_serial(y1, 3, 1) - 1 == from;
            if (feb1 && m2 == 2 && ymd_serial(y2, 3, 1) - 1 == to) d2 = 30;
            if (feb1) d1 = 30;
            if (d2 == 31 && d1 >= 30) d2 = 30;
            if (d1 == 31) d1 = 30;
        } else {
            if (d1 == 31) d1 = 30;
            if (d2 == 31) d2 = 30;
        }
        return ((y2 - y1) * 360 + (m2 - m1) * 30 + d2 - d1) / 360.0;
    }
    double year;
    if (y1 == y2 || (y2 == y1 + 1 && (m2 < m1 || (m2 == m1 && d2 <= d1)))) {
        year = 365; /* 366 when a 29 February falls within */
        for (int y = y1; y <= y2; y++) {
            if (!(y % 4 == 0 && (y % 100 || y % 400 == 0))) continue;
            double leap = ymd_serial(y, 2, 29);
            if (leap >= from && leap <= to) year = 366;
        }
        if (y1 == y2 && y1 % 4 == 0 && (y1 % 100 || y1 % 400 == 0)) year = 366;
    } else
        year = (ymd_serial(y2 + 1, 1, 1) - ymd_serial(y1, 1, 1)) / (y2 - y1 + 1);
    return (to - from) / year;
}

/* A bond's coupon period around the settlement date: coupons fall back from maturity every 12/freq months,
   on the month's last day when maturity is on one. */
typedef struct {
    double before, after; /* the coupon dates either side of settlement */
    double since, length, left; /* days: since the last coupon, in the period, to the next */
    int count;                  /* coupons still to be paid */
} Coupons;

static double coupon_date(double maturity, int months_back)
{
    int y, m, d, ly, lm, ld;
    serial_ymd(maturity, &y, &m, &d);
    serial_ymd(maturity + 1, &ly, &lm, &ld);
    double last = ymd_serial(y, m - months_back + 1, 1) - 1;
    double same = ymd_serial(y, m - months_back, d);
    return ld == 1 || same > last ? last : same;
}

static Coupons coupons_of(double settle, double maturity, int freq, int basis)
{
    Coupons k;
    int step = 12 / freq;
    k.count = 1;
    while (k.count < 2000 && coupon_date(maturity, k.count * step) > settle)
        k.count++;
    k.before = coupon_date(maturity, k.count * step);
    k.after = coupon_date(maturity, (k.count - 1) * step);
    k.length = basis == 1 ? k.after - k.before : (basis == 3 ? 365.0 : 360.0) / freq;
    if (basis == 0 || basis == 4) {
        k.since = floor(year_frac(k.before, settle, basis) * 360 + 0.5);
        k.left = basis == 0 ? k.length - k.since : floor(year_frac(settle, k.after, 4) * 360 + 0.5);
    } else {
        k.since = settle - k.before;
        k.left = k.after - settle;
    }
    return k;
}

/* the price per 100 at a yield; *years, when asked for, gets the Macaulay duration */
static double bond_price(const Coupons *k, double rate, double yld, double redemption, int freq, double *years)
{
    double coupon = 100 * rate / freq, first = k->left / k->length, value = 0, weighted = 0;
    if (k->count == 1 && !years) return (redemption + coupon) / (1 + first * yld / freq) - k->since / k->length * coupon;
    for (int i = 0; i < k->count; i++) {
        double t = i + first, paid = coupon + (i == k->count - 1 ? redemption : 0);
        double now = paid / pow(1 + yld / freq, t);
        value += now;
        weighted += t * now;
    }
    if (years) *years = weighted / value / freq;
    return value - k->since / k->length * coupon;
}

static double payment(double r, double n, double pv, double fv)
{
    double g = pow(1 + r, n);
    return r ? -(pv * g + fv) * r / (g - 1) : -(pv + fv) / n;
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
    if (IS("NORM.DIST") || IS("NORMDIST") || IS("NORM.S.DIST") || IS("NORMSDIST")) {
        int std = IS("NORM.S.DIST") || IS("NORMSDIST");
        WANT(IS("NORMSDIST") ? 1 : std ? 2 : 4);
        double x = ARG(0), mean = std ? 0 : ARG(1), sd = std ? 1 : ARG(2);
        double cum = IS("NORMSDIST") ? 1 : ARG(std ? 1 : 3);
        if (sd <= 0) RET(verr("#NUM!"));
        double z = (x - mean) / sd;
        NUMRET(cum ? 0.5 * erfc(-z / sqrt(2.0)) : exp(-z * z / 2) / (sd * sqrt(2 * M_PI)));
    }
    if (IS("CONFIDENCE") || IS("CONFIDENCE.NORM")) { /* half the width of the interval around a mean */
        WANT(3);
        double alpha = ARG(0), sd = ARG(1), size = floor(ARG(2));
        if (alpha <= 0 || alpha >= 1 || sd <= 0 || size < 1) RET(verr("#NUM!"));
        double lo = 0, hi = 40;
        for (int i = 0; i < 80; i++) {
            double mid = (lo + hi) / 2;
            if (erfc(mid / sqrt(2)) > alpha) /* both tails beyond mid */
                lo = mid;
            else
                hi = mid;
        }
        NUMRET(lo * sd / sqrt(size));
    }
    if (IS("CONFIDENCE.T")) { /* the same with Student's t, for a spread taken from the sample */
        WANT(3);
        double alpha = ARG(0), sd = ARG(1), size = floor(ARG(2));
        if (alpha <= 0 || alpha >= 1 || sd <= 0 || size < 1 || size > 1e9) RET(verr("#NUM!"));
        if (size < 2) RET(verr("#DIV/0!"));
        NUMRET(dist_inverse(1, 1 - alpha / 2, size - 1, 0) * sd / sqrt(size));
    }
    if (IS("NORM.INV") || IS("NORMINV") || IS("NORM.S.INV") || IS("NORMSINV")) {
        int std = IS("NORM.S.INV") || IS("NORMSINV");
        WANT(std ? 1 : 3);
        double p = ARG(0), mean = std ? 0 : ARG(1), sd = std ? 1 : ARG(2);
        if (p <= 0 || p >= 1 || sd <= 0) RET(verr("#NUM!"));
        double lo = -40, hi = 40; /* halve until the area to the left is p */
        for (int i = 0; i < 80; i++) {
            double mid = (lo + hi) / 2;
            if (0.5 * erfc(-mid / sqrt(2.0)) < p)
                lo = mid;
            else
                hi = mid;
        }
        NUMRET(mean + sd * (lo + hi) / 2);
    }
    if (IS("EXPON.DIST") || IS("EXPONDIST")) {
        WANT(3);
        double x = ARG(0), rate = ARG(1);
        if (x < 0 || rate <= 0) RET(verr("#NUM!"));
        NUMRET(ARG(2) != 0 ? 1 - exp(-rate * x) : rate * exp(-rate * x));
    }
    if (IS("WEIBULL.DIST") || IS("WEIBULL")) {
        WANT(4);
        double x = ARG(0), shape = ARG(1), scale = ARG(2);
        if (x < 0 || shape <= 0 || scale <= 0) RET(verr("#NUM!"));
        double q = exp(-pow(x / scale, shape));
        NUMRET(ARG(3) != 0 ? 1 - q : shape / pow(scale, shape) * pow(x, shape - 1) * q);
    }
    if (IS("LOGNORM.DIST") || IS("LOGNORMDIST")) {
        WANT(3);
        double x = ARG(0), mean = ARG(1), sd = ARG(2);
        if (x <= 0 || sd <= 0) RET(verr("#NUM!"));
        double z = (log(x) - mean) / sd;
        if (n > 3 && ARG(3) == 0) NUMRET(exp(-z * z / 2) / (x * sd * sqrt(2 * M_PI)));
        NUMRET(0.5 * erfc(-z / sqrt(2)));
    }
    if (IS("LOGNORM.INV") || IS("LOGINV")) {
        WANT(3);
        double p = ARG(0), mean = ARG(1), sd = ARG(2);
        if (p <= 0 || p >= 1 || sd <= 0) RET(verr("#NUM!"));
        double lo = -40, hi = 40;
        for (int i = 0; i < 80; i++) {
            double mid = (lo + hi) / 2;
            if (0.5 * erfc(-mid / sqrt(2)) < p)
                lo = mid;
            else
                hi = mid;
        }
        NUMRET(exp(mean + sd * lo));
    }
    if (IS("GAUSS")) {
        WANT(1);
        NUMRET(0.5 * erf(ARG(0) / sqrt(2)));
    }
    if (IS("PHI")) {
        WANT(1);
        NUMRET(exp(-ARG(0) * ARG(0) / 2) / sqrt(2 * M_PI));
    }
    if (IS("ACOSH") || IS("ASINH") || IS("ATANH") || IS("COT") || IS("SEC") || IS("CSC")) {
        WANT(1);
        double x = ARG(0);
        if ((IS("ACOSH") && x < 1) || (IS("ATANH") && fabs(x) >= 1)) RET(verr("#NUM!"));
        if (IS("COT") || IS("CSC")) {
            if (x == 0) RET(verr("#DIV/0!"));
            NUMRET(IS("COT") ? cos(x) / sin(x) : 1 / sin(x));
        }
        NUMRET(IS("SEC") ? 1 / cos(x) : IS("ACOSH") ? acosh(x) : IS("ASINH") ? asinh(x) : atanh(x));
    }
    if (IS("ACOT") || IS("ACOTH") || IS("COTH") || IS("SECH") || IS("CSCH")) {
        WANT(1);
        double x = ARG(0);
        if (IS("ACOT")) NUMRET(2 * atan(1.0) - atan(x));
        if (IS("SECH")) NUMRET(1 / cosh(x));
        if (IS("ACOTH")) {
            if (fabs(x) <= 1) RET(verr("#NUM!"));
            NUMRET(0.5 * log((x + 1) / (x - 1)));
        }
        if (x == 0) RET(verr("#DIV/0!"));
        NUMRET(IS("COTH") ? 1 / tanh(x) : 1 / sinh(x));
    }
    if (IS("BINOM.DIST.RANGE")) { /* (trials, chance, successes[, up to]) */
        WANT(3);
        double trials = floor(ARG(0)), p = ARG(1), from = floor(ARG(2)), to = n > 3 ? floor(ARG(3)) : from;
        if (e || trials < 0 || trials > 100000 || p < 0 || p > 1 || from < 0 || to < from || to > trials)
            RET(verr("#NUM!"));
        double sum = 0;
        for (double k = from; k <= to; k++) {
            if (p == 0 || p == 1)
                sum += k == (p == 0 ? 0 : trials);
            else
                sum += exp(lgamma(trials + 1) - lgamma(k + 1) - lgamma(trials - k + 1) + k * log(p) +
                           (trials - k) * log1p(-p));
        }
        NUMRET(sum);
    }
    if (IS("PRICEMAT") || IS("YIELDMAT")) { /* interest paid once, at maturity */
        WANT(5);
        double settle = floor(ARG(0)), maturity = floor(ARG(1)), issue = floor(ARG(2)), rate = ARG(3), x = ARG(4);
        int basis = n > 5 ? IARG(5) : 0;
        if (e || issue < 0 || settle < issue || maturity <= settle || rate < 0 || basis < 0 || basis > 4 ||
            (IS("YIELDMAT") ? x <= 0 : x < 0))
            RET(verr("#NUM!"));
        double whole = year_frac(issue, maturity, basis), left = year_frac(settle, maturity, basis);
        double gone = settle > issue ? year_frac(issue, settle, basis) : 0;
        if (IS("PRICEMAT")) NUMRET((100 + whole * rate * 100) / (1 + left * x) - gone * rate * 100);
        double paid = x / 100 + gone * rate;
        NUMRET((1 + whole * rate - paid) / paid / left);
    }
    if (IS("COMBINA") || IS("PERMUTATIONA")) { /* with repeats allowed */
        WANT(2);
        double pool = floor(ARG(0)), k = floor(ARG(1));
        if (pool < 0 || k < 0 || (pool == 0 && k > 0) || k > 2000 || pool > 1e9) RET(verr("#NUM!"));
        if (IS("PERMUTATIONA")) NUMRET(pow(pool, k));
        double ways = 1;
        for (int i = 1; i <= (int)k; i++)
            ways = ways * (pool + i - 1) / i;
        NUMRET(floor(ways + 0.5));
    }
    if (IS("RRI") || IS("PDURATION")) { /* growth per period, or periods needed */
        WANT(3);
        double x = ARG(0), y = ARG(1), z = ARG(2);
        if (x <= 0 || y <= 0 || z <= 0) RET(verr("#NUM!"));
        NUMRET(IS("RRI") ? pow(z / y, 1 / x) - 1 : (log(z) - log(y)) / log(1 + x));
    }
    if (IS("ISPMT")) {
        WANT(4);
        double r = ARG(0), per = ARG(1), np = ARG(2), pv = ARG(3);
        if (np == 0) RET(verr("#DIV/0!"));
        NUMRET(pv * r * (per / np - 1));
    }
    if (IS("DOLLARDE") || IS("DOLLARFR")) { /* prices quoted in fractions, such as 1.02 for 1 and 2/16 */
        WANT(2);
        double x = ARG(0), f = floor(ARG(1));
        if (f < 1) RET(verr(f < 0 ? "#NUM!" : "#DIV/0!"));
        double whole = trunc(x), part = x - whole, digits = pow(10, ceil(log10(f)));
        NUMRET(IS("DOLLARDE") ? whole + part * digits / f : whole + part * f / digits);
    }
    if (IS("CHISQ.DIST") || IS("CHISQ.DIST.RT") || IS("CHIDIST")) {
        int left = IS("CHISQ.DIST");
        WANT(left ? 3 : 2);
        double x = ARG(0), df = floor(ARG(1));
        if (x < 0 || df < 1 || df > 1e7) RET(verr("#NUM!"));
        if (!left) NUMRET(1 - dist_below(0, x, df, 0));
        if (ARG(2) != 0) NUMRET(dist_below(0, x, df, 0));
        NUMRET(x == 0 && df < 2 ? 0 : x == 0 ? (df == 2 ? 0.5 : 0)
                                             : exp((df / 2 - 1) * log(x) - x / 2 - df / 2 * log(2) - lgamma(df / 2)));
    }
    if (IS("CHISQ.INV") || IS("CHISQ.INV.RT") || IS("CHIINV")) {
        WANT(2);
        double pr = ARG(0), df = floor(ARG(1));
        if (!IS("CHISQ.INV")) pr = 1 - pr;
        if (pr < 0 || pr >= 1 || df < 1 || df > 1e7) RET(verr("#NUM!"));
        NUMRET(pr == 0 ? 0 : dist_inverse(0, pr, df, 0));
    }
    if (IS("T.DIST") || IS("T.DIST.RT") || IS("T.DIST.2T") || IS("TDIST")) {
        WANT(IS("T.DIST") || IS("TDIST") ? 3 : 2);
        double x = ARG(0), df = floor(ARG(1));
        if (df < 1 || df > 1e9) RET(verr("#NUM!"));
        if (IS("T.DIST")) {
            if (ARG(2) != 0) NUMRET(dist_below(1, x, df, 0));
            NUMRET(exp(lgamma((df + 1) / 2) - lgamma(df / 2) - (df + 1) / 2 * log(1 + x * x / df)) / sqrt(df * M_PI));
        }
        if (IS("T.DIST.RT")) NUMRET(dist_below(1, -x, df, 0));
        int tails = IS("TDIST") ? whole(floor(ARG(2))) : 2;
        if (x < 0 || tails < 1 || tails > 2) RET(verr("#NUM!"));
        NUMRET(tails * dist_below(1, -x, df, 0));
    }
    if (IS("T.INV") || IS("T.INV.2T") || IS("TINV")) {
        WANT(2);
        double pr = ARG(0), df = floor(ARG(1));
        int both = !IS("T.INV");
        if (pr <= 0 || pr > 1 || (!both && pr == 1) || df < 1 || df > 1e9) RET(verr("#NUM!"));
        NUMRET(dist_inverse(1, both ? 1 - pr / 2 : pr, df, 0));
    }
    if (IS("F.DIST") || IS("F.DIST.RT") || IS("FDIST")) {
        int left = IS("F.DIST");
        WANT(left ? 4 : 3);
        double x = ARG(0), d1 = floor(ARG(1)), d2 = floor(ARG(2));
        if (x < 0 || d1 < 1 || d2 < 1 || d1 > 1e9 || d2 > 1e9) RET(verr("#NUM!"));
        if (!left) NUMRET(x == 0 ? 1 : beta_low(d2 / (d2 + d1 * x), d2 / 2, d1 / 2));
        if (ARG(3) != 0) NUMRET(dist_below(2, x, d1, d2));
        if (x == 0) NUMRET(d1 == 2 ? 1 : 0);
        NUMRET(exp(d1 / 2 * log(d1 / d2) + (d1 / 2 - 1) * log(x) - (d1 + d2) / 2 * log(1 + d1 * x / d2) +
                   lgamma((d1 + d2) / 2) - lgamma(d1 / 2) - lgamma(d2 / 2)));
    }
    if (IS("F.INV") || IS("F.INV.RT") || IS("FINV")) {
        WANT(3);
        double pr = ARG(0), d1 = floor(ARG(1)), d2 = floor(ARG(2));
        if (!IS("F.INV")) pr = 1 - pr;
        if (pr < 0 || pr >= 1 || d1 < 1 || d2 < 1 || d1 > 1e9 || d2 > 1e9) RET(verr("#NUM!"));
        NUMRET(pr == 0 ? 0 : dist_inverse(2, pr, d1, d2));
    }
    if (IS("GAMMA.DIST") || IS("GAMMADIST")) {
        WANT(4);
        double x = ARG(0), al = ARG(1), be = ARG(2);
        if (x < 0 || al <= 0 || be <= 0) RET(verr("#NUM!"));
        if (ARG(3) != 0) NUMRET(dist_below(3, x, al, be));
        if (x == 0) NUMRET(al == 1 ? 1 / be : 0);
        NUMRET(exp((al - 1) * log(x) - x / be - al * log(be) - lgamma(al)));
    }
    if (IS("GAMMA.INV") || IS("GAMMAINV")) {
        WANT(3);
        double pr = ARG(0), al = ARG(1), be = ARG(2);
        if (pr < 0 || pr >= 1 || al <= 0 || be <= 0) RET(verr("#NUM!"));
        NUMRET(pr == 0 ? 0 : dist_inverse(3, pr, al, be));
    }
    if (IS("BETA.DIST") || IS("BETADIST")) {
        int old = IS("BETADIST"), at = old ? 3 : 4; /* where the bounds start */
        WANT(at);
        double al = ARG(1), be = ARG(2), from = n > at ? ARG(at) : 0, to = n > at + 1 ? ARG(at + 1) : 1;
        double x = ARG(0);
        if (al <= 0 || be <= 0 || to <= from || x < from || x > to) RET(verr("#NUM!"));
        x = (x - from) / (to - from);
        if (old || ARG(3) != 0) NUMRET(beta_low(x, al, be));
        if ((x == 0 && al < 1) || (x == 1 && be < 1)) RET(verr("#NUM!"));
        NUMRET(pow(x, al - 1) * pow(1 - x, be - 1) * exp(lgamma(al + be) - lgamma(al) - lgamma(be)) / (to - from));
    }
    if (IS("BETA.INV") || IS("BETAINV")) {
        WANT(3);
        double pr = ARG(0), al = ARG(1), be = ARG(2), from = n > 3 ? ARG(3) : 0, to = n > 4 ? ARG(4) : 1;
        if (pr <= 0 || pr > 1 || al <= 0 || be <= 0 || to <= from) RET(verr("#NUM!"));
        NUMRET(from + (to - from) * (pr == 1 ? 1 : dist_inverse(4, pr, al, be)));
    }
    if (IS("HYPGEOM.DIST") || IS("HYPGEOMDIST")) {
        int old = IS("HYPGEOMDIST");
        WANT(old ? 4 : 5);
        double s = floor(ARG(0)), sample = floor(ARG(1)), good = floor(ARG(2)), pop = floor(ARG(3));
        double low = fmax(0, sample - (pop - good));
        if (s < 0 || s > fmin(sample, good) || s < low || sample <= 0 || sample > pop || good < 0 || good > pop || pop > 1e7)
            RET(verr("#NUM!"));
        double sum = 0;
        for (double k = !old && ARG(4) != 0 ? low : s; k <= s; k++)
            sum += exp(log_choose(good, k) + log_choose(pop - good, sample - k) - log_choose(pop, sample));
        NUMRET(sum);
    }
    if (IS("NEGBINOM.DIST") || IS("NEGBINOMDIST")) {
        int old = IS("NEGBINOMDIST");
        WANT(old ? 3 : 4);
        double fails = floor(ARG(0)), wins = floor(ARG(1)), pr = ARG(2);
        if (fails < 0 || wins < 1 || pr <= 0 || pr >= 1 || fails > 1e7 || wins > 1e7) RET(verr("#NUM!"));
        if (!old && ARG(3) != 0) NUMRET(beta_low(pr, wins, fails + 1));
        NUMRET(exp(log_choose(fails + wins - 1, fails) + wins * log(pr) + fails * log(1 - pr)));
    }
    if (IS("STANDARDIZE")) {
        WANT(3);
        double sd = ARG(2);
        if (sd <= 0) RET(verr("#NUM!"));
        NUMRET((ARG(0) - ARG(1)) / sd);
    }
    if (IS("BINOM.DIST") || IS("BINOMDIST")) {
        WANT(4);
        double k = floor(ARG(0)), tries = floor(ARG(1)), p = ARG(2), cum = ARG(3), sum = 0;
        if (k < 0 || k > tries || tries > 100000 || p < 0 || p > 1) RET(verr("#NUM!"));
        for (int i = cum ? 0 : (int)k; i <= (int)k; i++) {
            if (p == 0 || p == 1)
                sum += i == (p ? (int)tries : 0);
            else
                sum += exp(lgamma(tries + 1) - lgamma(i + 1.0) - lgamma(tries - i + 1) + i * log(p) +
                           (tries - i) * log(1 - p));
        }
        NUMRET(sum);
    }
    if (IS("POISSON.DIST") || IS("POISSON")) {
        WANT(3);
        double k = floor(ARG(0)), mean = ARG(1), cum = ARG(2), sum = 0;
        if (k < 0 || k > 100000 || mean < 0) RET(verr("#NUM!"));
        for (int i = cum ? 0 : (int)k; i <= (int)k; i++)
            sum += mean == 0 ? i == 0 : exp(i * log(mean) - mean - lgamma(i + 1.0));
        NUMRET(sum);
    }
    if (IS("ERF.PRECISE") || IS("ERFC.PRECISE")) NUMRET(IS("ERF.PRECISE") ? erf(ARG(0)) : erfc(ARG(0)));
    if (IS("ERF") || IS("ERFC")) {
        WANT(1);
        NUMRET(IS("ERF") ? erf(ARG(0)) : erfc(ARG(0)));
    }
    if (IS("GAMMALN.PRECISE")) {
        double x = ARG(0);
        if (x <= 0) RET(verr("#NUM!"));
        NUMRET(lgamma(x));
    }
    if (IS("GAMMA") || IS("GAMMALN")) {
        WANT(1);
        double x = ARG(0);
        if (IS("GAMMALN") ? x <= 0 : (x <= 0 && x == floor(x)) || x > 171) RET(verr("#NUM!"));
        NUMRET(IS("GAMMALN") ? lgamma(x) : tgamma(x));
    }
    if (IS("FISHER") || IS("FISHERINV")) {
        WANT(1);
        double x = ARG(0);
        if (IS("FISHER") && (x <= -1 || x >= 1)) RET(verr("#NUM!"));
        NUMRET(IS("FISHER") ? 0.5 * log((1 + x) / (1 - x)) : tanh(x));
    }
    if (IS("FACTDOUBLE")) {
        WANT(1);
        double x = floor(ARG(0)), r = 1;
        if (x < -1 || x > 300) RET(verr("#NUM!"));
        for (int i = (int)x; i > 1; i -= 2)
            r *= i;
        NUMRET(r);
    }
    if (IS("DELTA") || IS("GESTEP")) {
        WANT(1);
        double x = ARG(0), y = ARG(1);
        NUMRET(IS("DELTA") ? x == y : x >= y);
    }
    if (IS("BITAND") || IS("BITOR") || IS("BITXOR") || IS("BITLSHIFT") || IS("BITRSHIFT")) {
        WANT(2);
        double x = ARG(0), y = ARG(1), most = 281474976710655.0; /* 48 bits */
        if (x < 0 || x > most || x != floor(x) || y != floor(y)) RET(verr("#NUM!"));
        if (IS("BITLSHIFT") || IS("BITRSHIFT")) {
            if (fabs(y) > 53) RET(verr("#NUM!"));
            double r = floor(ldexp(x, IS("BITLSHIFT") ? (int)y : -(int)y));
            if (r > most) RET(verr("#NUM!"));
            NUMRET(r);
        }
        if (y < 0 || y > most) RET(verr("#NUM!"));
        unsigned long long p = (unsigned long long)x, q = (unsigned long long)y;
        NUMRET((double)(IS("BITAND") ? p & q : IS("BITOR") ? p | q : p ^ q));
    }
    if (IS("SYD")) {
        WANT(4);
        double cost = ARG(0), left = ARG(1), life = ARG(2), per = ARG(3);
        if (life <= 0 || per < 1 || per > life) RET(verr("#NUM!"));
        NUMRET((cost - left) * (life - per + 1) * 2 / (life * (life + 1)));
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
    if (IS("RANK") || IS("RANK.EQ") || IS("RANK.AVG")) {
        WANT(2);
        double x = ARG(0);
        int asc = n > 2 && ARG(2) != 0, rank = 1, found = 0;
        Nums s = nums_of(a, 1, 2);
        for (int i = 0; i < s.n; i++) {
            if (asc ? s.v[i] < x : s.v[i] > x) rank++;
            if (s.v[i] == x) found++;
        }
        free(s.v);
        if (!found) RET(verr("#N/A"));
        RET(vnum(IS("RANK.AVG") ? rank + (found - 1) / 2.0 : rank)); /* equal values share the middle place */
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
        recase(t, 0);
        for (int i = 0, in = 0; t[i]; i = char_right(t, i)) {
            unsigned char c = t[i], d = c == 0xC3 ? t[i + 1] : 0;
            int accented = d >= 0x80 && d <= 0xBF && d != 0x97 && d != 0xB7;
            if (!in && c >= 'a' && c <= 'z') t[i] = c - 32;
            if (!in && accented && d >= 0xA0 && d <= 0xBE) t[i + 1] = d - 0x20;
            in = accented || isalpha(c);
        }
        RET(vstr(t));
    }
    if (IS("PERCENTOF")) { /* what the first figures are of the second */
        WANT(2);
        double sum[2] = {0, 0};
        for (int k = 0; k < 2; k++) {
            if (a[k].t == V_RANGE) {
                Rng g = rng_stack[(int)a[k].n];
                for (int r = 0; r <= g.r2 - g.r1; r++)
                    for (int c = 0; c <= g.c2 - g.c1; c++) {
                        Val x = at_of(&g, r, c);
                        if (x.t == V_ERR) RET(x);
                        if (x.t == V_NUM) sum[k] += x.n;
                    }
            } else
                sum[k] = ARG(k);
        }
        if (e) RET(verr("#VALUE!"));
        RET(sum[1] ? vnum(sum[0] / sum[1]) : verr("#DIV/0!"));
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
        int k = t[0] ? IARG(1) : 0, len = 0; /* nothing repeated any number of times is nothing */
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
        for (int i = from < 1 || from - 1 > chars_in(u, L) ? L + 1 : byte_at(u, from - 1); i + k <= L; i++)
            if (IS("FIND") ? !strncmp(u + i, t, k) : !strncasecmp(u + i, t, k)) RET(vnum(chars_in(u, i) + 1));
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
        at = byte_at(t, at > L ? L : at);
        k = byte_at(t + at, k > L ? L : k);
        snprintf(o, sizeof o, "%.*s%s%s", at, t, u, t + at + k);
        RET(vstr(o));
    }
    if (IS("CHAR")) {
        int c = IARG(0);
        if (c > 127 && c < 256) /* a Western letter or sign, as two bytes */
            o[0] = (char)(0xC0 | c >> 6), o[1] = (char)(0x80 | (c & 63)), o[2] = 0;
        else
            o[0] = (char)c, o[1] = 0;
        RET(vstr(o));
    }
    if (IS("CODE")) {
        WANT(1);
        arg_text(a[0], t, sizeof t);
        int c = (unsigned char)t[0];
        if ((c & 0xE0) == 0xC0 && t[1]) c = (c & 31) << 6 | (t[1] & 63);
        RET(vnum(c));
    }
    if (IS("AGGREGATE")) { /* which sum, what to leave out, then ranges */
        WANT(3);
        int what = IARG(0), opt = IARG(1);
        if (e || what < 1 || what > 17 || opt < 0 || opt > 7) RET(verr("#VALUE!"));
        int skip = opt == 2 || opt == 3 || opt == 6 || opt == 7; /* errors left out */
        int ranges = what >= 14 ? 3 : n;                        /* from 14 on, a place or a share follows */
        if (n < ranges) RET(verr("#VALUE!"));
        Nums l = {0, 0, 0};
        int filled = 0;
        for (int i = 2; i < ranges; i++) {
            Rng g = {0};
            int cells = 1, w = 1;
            if (a[i].t == V_RANGE) {
                g = rng_stack[(int)a[i].n];
                w = g.c2 - g.c1 + 1;
                cells = size_of(a[i]);
            }
            for (int k = 0; k < cells; k++) {
                Val v = a[i];
                if (v.t == V_RANGE) {
                    int r = g.r1 + k / w, c = g.c1 + k % w;
                    if (r > g.r2 || r >= MAXR || c >= MAXC) continue;
                    v = cell_val_in(sheet_at(g.sheet), r, c);
                }
                if (v.t == V_ERR && !skip) {
                    free(l.v);
                    RET(v);
                }
                if (v.t == V_NUM) nums_add(&l, v.n);
                if (v.t != V_EMPTY && v.t != V_ERR) filled++;
            }
        }
        double x = what >= 14 ? ARG(3) : 0, sum = 0, prod = 1, sq = 0;
        qsort(l.v, l.n, sizeof *l.v, cmp_double);
        for (int i = 0; i < l.n; i++)
            sum += l.v[i], prod *= l.v[i];
        double mean = l.n ? sum / l.n : 0;
        for (int i = 0; i < l.n; i++)
            sq += (l.v[i] - mean) * (l.v[i] - mean);
        Val v = verr("#NUM!");
        if (what == 1)
            v = l.n ? vnum(mean) : verr("#DIV/0!");
        else if (what == 2)
            v = vnum(l.n);
        else if (what == 3)
            v = vnum(filled);
        else if (what == 4 || what == 5)
            v = vnum(l.n ? l.v[what == 4 ? l.n - 1 : 0] : 0);
        else if (what == 6)
            v = vnum(l.n ? prod : 0);
        else if (what == 7 || what == 10)
            v = l.n > 1 ? vnum(what == 7 ? sqrt(sq / (l.n - 1)) : sq / (l.n - 1)) : verr("#DIV/0!");
        else if (what == 8 || what == 11)
            v = l.n ? vnum(what == 8 ? sqrt(sq / l.n) : sq / l.n) : verr("#DIV/0!");
        else if (what == 9)
            v = vnum(sum);
        else if (what == 12) {
            if (l.n) v = vnum((l.v[(l.n - 1) / 2] + l.v[l.n / 2]) / 2);
        } else if (what == 13) { /* the value met most often */
            int best = 1, run = 1;
            v = verr("#N/A");
            for (int i = 1; i < l.n; i++) {
                run = l.v[i] == l.v[i - 1] ? run + 1 : 1;
                if (run > best) best = run, v = vnum(l.v[i]);
            }
        } else if (what == 14 || what == 15) {
            int k = whole(ceil(x));
            if (k >= 1 && k <= l.n) v = vnum(l.v[what == 14 ? l.n - k : k - 1]);
        } else {
            double share = what == 16 ? x : floor(x) / 4;
            if (l.n && share >= 0 && share <= 1) {
                double at = share * (l.n - 1);
                int i = (int)at;
                v = vnum(i + 1 < l.n ? l.v[i] + (at - i) * (l.v[i + 1] - l.v[i]) : l.v[i]);
            }
        }
        free(l.v);
        RET(v);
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
        if (s < 0 || s > 2958465) RET(verr("#NUM!")); /* past 31 December 9999 */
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
        RET(cell_val_in(sheet_at(g.sheet), g.r1 + r - 1, g.c1 + c - 1));
    }
    if (IS("MATCH")) {
        WANT(2);
        if (a[1].t != V_RANGE) RET(verr("#VALUE!"));
        Rng g = rng_stack[(int)a[1].n];
        Val key = to_scalar(a[0]);
        int type = n > 2 ? IARG(2) : 1, best = 0, col = g.c1 == g.c2;
        int len = col ? g.r2 - g.r1 + 1 : g.c2 - g.c1 + 1;
        for (int i = 0; i < len; i++) {
            Val v = cell_val_in(sheet_at(g.sheet), g.r1 + (col ? i : 0), g.c1 + (col ? 0 : i));
            if (v.t == V_EMPTY) continue;
            int c = cmp_vals(v, key);
            if (!type ? is_key(v, key) : c == 0) RET(vnum(i + 1));
            if ((type > 0 && c < 0) || (type < 0 && c > 0)) best = i + 1;
        }
        RET(type && best ? vnum(best) : verr("#N/A"));
    }
    if (IS("INDIRECT")) { /* the cell or range that a piece of text names */
        WANT(1);
        arg_text(a[0], t, sizeof t);
        for (const char *c = t; *c; c++)
            if (!isalnum((unsigned char)*c) && !strchr("$:!'_. ", *c)) RET(verr("#REF!"));
        Parser q;
        memset(&q, 0, sizeof q);
        q.p = t;
        q.sh = calling_sheet;
        Val v = parse_primary(&q);
        skip_ws(&q);
        RET(q.err || *q.p || v.t != V_RANGE ? verr("#REF!") : v);
    }
    if (IS("OFFSET")) { /* the range moved, and resized if asked */
        WANT(3);
        if (a[0].t != V_RANGE) RET(verr("#VALUE!"));
        Rng g = rng_stack[(int)a[0].n];
        long r = (long)g.r1 + IARG(1), c = (long)g.c1 + IARG(2);
        long h = n > 3 ? IARG(3) : g.r2 - g.r1 + 1, w = n > 4 ? IARG(4) : g.c2 - g.c1 + 1;
        if (r < 0 || c < 0 || h < 1 || w < 1 || r + h > MAXR || c + w > MAXC) RET(verr("#REF!"));
        RET(range_val(g.sheet, (int)r, (int)c, (int)(r + h - 1), (int)(c + w - 1)));
    }
    if (IS("CONVERT")) { /* between units of the same kind */
        WANT(3);
        static const struct {
            const char *name;
            char kind;
            double size; /* in metres, grams, seconds or litres */
        } unit[] = {{"m", 'L', 1},          {"km", 'L', 1000},          {"cm", 'L', 0.01},
                    {"mm", 'L', 0.001},     {"in", 'L', 0.0254},        {"ft", 'L', 0.3048},
                    {"yd", 'L', 0.9144},    {"mi", 'L', 1609.344},      {"Nmi", 'L', 1852},
                    {"g", 'M', 1},          {"kg", 'M', 1000},          {"mg", 'M', 0.001},
                    {"lbm", 'M', 453.59237}, {"ozm", 'M', 28.349523125}, {"stone", 'M', 6350.29318},
                    {"sec", 'T', 1},        {"s", 'T', 1},              {"mn", 'T', 60},
                    {"min", 'T', 60},       {"hr", 'T', 3600},          {"day", 'T', 86400},
                    {"d", 'T', 86400},      {"yr", 'T', 31557600},      {"l", 'V', 1},
                    {"ml", 'V', 0.001},     {"gal", 'V', 3.785411784},  {"qt", 'V', 0.946352946},
                    {"pt", 'V', 0.473176473}, {"cup", 'V', 0.2365882365}, {"oz", 'V', 0.0295735295625},
                    {"tbs", 'V', 0.01478676478125}, {"tsp", 'V', 0.00492892159375},
                    {"C", 'K', 0},          {"F", 'K', 0},              {"K", 'K', 0}};
        double x = ARG(0);
        arg_text(a[1], t, sizeof t);
        arg_text(a[2], u, sizeof u);
        int from = -1, to = -1;
        for (int i = 0; i < (int)(sizeof unit / sizeof unit[0]); i++) {
            if (!strcmp(t, unit[i].name)) from = i;
            if (!strcmp(u, unit[i].name)) to = i;
        }
        if (from < 0 || to < 0 || unit[from].kind != unit[to].kind) RET(verr("#N/A"));
        if (unit[from].kind == 'K') { /* temperatures have their own zeros */
            double k = t[0] == 'C' ? x + 273.15 : t[0] == 'F' ? (x - 32) / 1.8 + 273.15 : x;
            NUMRET(u[0] == 'C' ? k - 273.15 : u[0] == 'F' ? (k - 273.15) * 1.8 + 32 : k);
        }
        NUMRET(x * unit[from].size / unit[to].size);
    }
    if (IS("LOOKUP")) { /* the value beside the last one that is not past the key, in a sorted row or column */
        WANT(2);
        if (a[1].t != V_RANGE || (n > 2 && a[2].t != V_RANGE)) RET(verr("#VALUE!"));
        Rng g = rng_stack[(int)a[1].n], from = n > 2 ? rng_stack[(int)a[2].n] : g;
        Val key = to_scalar(a[0]);
        int col = g.r2 - g.r1 >= g.c2 - g.c1, len = col ? g.r2 - g.r1 + 1 : g.c2 - g.c1 + 1, best = -1;
        for (int i = 0; i < len && i < MAXR; i++) {
            Val v = cell_val_in(sheet_at(g.sheet), g.r1 + (col ? i : 0), g.c1 + (col ? 0 : i));
            if (v.t == key.t && cmp_vals(v, key) <= 0) best = i;
        }
        if (best < 0) RET(verr("#N/A"));
        /* without a result list, the last column (or row) of a block answers */
        int down = from.r2 - from.r1 >= from.c2 - from.c1;
        int r = n > 2 ? from.r1 + (down ? best : 0) : col ? g.r1 + best : g.r2;
        int c = n > 2 ? from.c1 + (down ? 0 : best) : col ? g.c2 : g.c1 + best;
        if (r >= MAXR || c >= MAXC) RET(verr("#REF!"));
        RET(cell_val_in(sheet_at(from.sheet), r, c));
    }
    if (IS("N")) {
        WANT(1);
        Val v = to_scalar(a[0]);
        NUMRET(v.t == V_NUM || v.t == V_BOOL ? v.n : 0);
    }
    if (IS("T")) {
        WANT(1);
        Val v = to_scalar(a[0]);
        RET(v.t == V_STR ? v : vstr(""));
    }
    if (IS("HYPERLINK")) { /* shows its words; there is no browser to follow the link */
        WANT(1);
        arg_text(a[n > 1 ? 1 : 0], t, sizeof t);
        RET(vstr(t));
    }
    if (IS("NUMBERVALUE")) {
        WANT(1);
        arg_text(a[0], t, sizeof t);
        arg_text(n > 1 ? a[1] : vstr("."), u, sizeof u);
        char point = u[0] ? u[0] : '.';
        arg_text(n > 2 ? a[2] : vstr(","), u, sizeof u);
        char group = u[0];
        int k = 0, percent = 0;
        for (const char *p = t; *p; p++) {
            if (*p == ' ' || *p == group) continue;
            if (*p == '%')
                percent++;
            else
                o[k++] = *p == point ? '.' : *p;
        }
        o[k] = 0;
        char *end;
        double x = k ? strtod(o, &end) : 0;
        if (k && *end) RET(verr("#VALUE!"));
        while (percent--)
            x /= 100;
        NUMRET(x);
    }
    if (IS("HLOOKUP")) {
        WANT(3);
        if (a[1].t != V_RANGE) RET(verr("#VALUE!"));
        Rng g = rng_stack[(int)a[1].n];
        Val key = to_scalar(a[0]);
        int row = IARG(2) - 1, exact = n > 3 && to_scalar(a[3]).n == 0, best = -1;
        if (row < 0 || g.r1 + row > g.r2) RET(verr("#REF!"));
        for (int c = g.c1; c <= g.c2 && c < MAXC; c++) {
            Val v = cell_val_in(sheet_at(g.sheet), g.r1, c);
            if (v.t == V_EMPTY) continue;
            int k = cmp_vals(v, key);
            if (exact ? is_key(v, key) : k == 0) {
                best = c;
                break;
            }
            if (!exact && k < 0) best = c;
        }
        RET(best < 0 ? verr("#N/A") : cell_val_in(sheet_at(g.sheet), g.r1 + row, best));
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
    if (IS("CHISQ.TEST") || IS("CHITEST")) { /* counts seen against counts expected, laid out alike */
        WANT(2);
        if (a[0].t != V_RANGE || a[1].t != V_RANGE) RET(verr("#VALUE!"));
        Rng g = rng_stack[(int)a[0].n], h = rng_stack[(int)a[1].n];
        int rows = g.r2 - g.r1 + 1, cols = g.c2 - g.c1 + 1;
        if (rows != h.r2 - h.r1 + 1 || cols != h.c2 - h.c1 + 1) RET(verr("#N/A"));
        int df = rows > 1 && cols > 1 ? (rows - 1) * (cols - 1) : rows * cols - 1;
        double sum = 0;
        if (df < 1) RET(verr("#N/A"));
        for (int r = 0; r < rows; r++)
            for (int c = 0; c < cols; c++) {
                Val s = rng_at(a[0], r, c), want = rng_at(a[1], r, c);
                if (s.t != V_NUM || want.t != V_NUM) continue;
                if (!want.n) RET(verr("#DIV/0!"));
                sum += (s.n - want.n) * (s.n - want.n) / want.n;
            }
        NUMRET(1 - dist_below(0, sum, df, 0));
    }
    if (IS("T.TEST") || IS("TTEST") || IS("F.TEST") || IS("FTEST")) {
        int student = name[0] == 'T';
        WANT(student ? 4 : 2);
        int tails = student ? whole(floor(ARG(2))) : 2, type = student ? whole(floor(ARG(3))) : 0;
        if (student && (tails < 1 || tails > 2 || type < 1 || type > 3)) RET(verr("#NUM!"));
        Nums x = nums_of(a, 0, 1), y = nums_of(a, 1, 2);
        if (type == 1) { /* paired: one sample, of the differences */
            int same = x.n == y.n;
            for (int i = 0; same && i < x.n; i++)
                x.v[i] -= y.v[i];
            y.n = 0;
            if (!same) x.n = 0;
        }
        double m[2] = {0, 0}, var[2] = {0, 0}, count[2] = {x.n, y.n};
        Nums *both[2] = {&x, &y};
        for (int k = 0; k < 2; k++) {
            for (int i = 0; i < both[k]->n; i++)
                m[k] += both[k]->v[i] / both[k]->n;
            for (int i = 0; i < both[k]->n; i++)
                var[k] += (both[k]->v[i] - m[k]) * (both[k]->v[i] - m[k]) / (both[k]->n - 1);
        }
        free(x.v);
        free(y.v);
        if (count[0] < 2 || (type != 1 && count[1] < 2)) RET(verr(type == 1 ? "#N/A" : "#DIV/0!"));
        if (!student) {
            if (!var[0] || !var[1]) RET(verr("#DIV/0!"));
            double below = dist_below(2, var[0] / var[1], count[0] - 1, count[1] - 1);
            NUMRET(2 * fmin(below, 1 - below));
        }
        double df, se;
        if (type == 1) {
            df = count[0] - 1;
            se = sqrt(var[0] / count[0]);
        } else if (type == 2) {
            df = count[0] + count[1] - 2;
            double pooled = ((count[0] - 1) * var[0] + (count[1] - 1) * var[1]) / df;
            se = sqrt(pooled * (1 / count[0] + 1 / count[1]));
        } else {
            double u = var[0] / count[0], v = var[1] / count[1];
            se = sqrt(u + v);
            df = (u + v) * (u + v) / (u * u / (count[0] - 1) + v * v / (count[1] - 1));
        }
        if (!se) RET(verr("#DIV/0!"));
        NUMRET(tails * dist_below(1, -fabs((m[0] - m[1]) / se), df, 0));
    }
    if (IS("Z.TEST") || IS("ZTEST")) { /* the chance of a mean above the sample's */
        WANT(2);
        Nums s = nums_of(a, 0, 1);
        double mean = 0, var = 0, mu = ARG(1), size = s.n;
        for (int i = 0; i < s.n; i++)
            mean += s.v[i] / s.n;
        for (int i = 0; i < s.n; i++)
            var += (s.v[i] - mean) * (s.v[i] - mean) / (s.n - 1);
        free(s.v);
        if (size < 1) RET(verr("#N/A"));
        double sd = n > 2 ? ARG(2) : sqrt(var);
        if (sd <= 0) RET(verr("#DIV/0!"));
        NUMRET(0.5 * erfc((mean - mu) / (sd / sqrt(size)) / sqrt(2)));
    }
    if (IS("PROB")) {
        WANT(3);
        Nums x = nums_of(a, 0, 1), pr = nums_of(a, 1, 2);
        double from = ARG(2), to = n > 3 ? ARG(3) : from, total = 0, sum = 0;
        int bad = x.n != pr.n || !x.n;
        for (int i = 0; !bad && i < x.n; i++) {
            bad = pr.v[i] < 0 || pr.v[i] > 1;
            total += pr.v[i];
            if (x.v[i] >= from && x.v[i] <= to) sum += pr.v[i];
        }
        free(x.v);
        free(pr.v);
        if (bad || fabs(total - 1) > 1e-7) RET(verr("#NUM!"));
        NUMRET(sum);
    }
    if (IS("FVSCHEDULE")) { /* a sum grown by one rate after another */
        WANT(2);
        double total = ARG(0);
        Nums s = nums_of(a, 1, n);
        for (int i = 0; i < s.n; i++)
            total *= 1 + s.v[i];
        free(s.v);
        NUMRET(total);
    }
    if (IS("XMATCH")) {
        WANT(2);
        if (a[1].t != V_RANGE) RET(verr("#VALUE!"));
        Val key = to_scalar(a[0]);
        Rng g = rng_stack[(int)a[1].n];
        int down = g.c1 == g.c2, len = down ? g.r2 - g.r1 + 1 : g.c2 - g.c1 + 1;
        int mode = n > 2 ? IARG(2) : 0, back = n > 3 && ARG(3) < 0, best = -1;
        Val near_ = key;
        for (int k = 0; k < len; k++) {
            int i = back ? len - 1 - k : k;
            Val v = rng_at(a[1], down ? i : 0, down ? 0 : i);
            if (v.t == V_EMPTY) continue;
            int c = cmp_vals(v, key);
            if (!c) RET(vnum(i + 1));
            /* failing an exact one: the largest below (-1) or the smallest above (1), of the same kind */
            if (mode && v.t == key.t && (mode < 0 ? c < 0 : c > 0) && (best < 0 || cmp_vals(v, near_) * mode < 0)) {
                best = i;
                near_ = v;
            }
        }
        RET(best < 0 ? verr("#N/A") : vnum(best + 1));
    }
    if (IS("ENCODEURL")) {
        WANT(1);
        Val v = to_scalar(a[0]);
        val_text(&v, 0, t, sizeof t);
        static char enc[1536];
        int len = 0;
        for (const unsigned char *s = (const unsigned char *)t; *s && len < (int)sizeof enc - 4; s++)
            if (isalnum(*s) || strchr("-_.~", *s))
                enc[len++] = (char)*s;
            else
                len += snprintf(enc + len, 4, "%%%02X", *s);
        enc[len] = 0;
        RET(vstr(enc));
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
    if (IS("COUPPCD") || IS("COUPNCD") || IS("COUPNUM") || IS("COUPDAYS") || IS("COUPDAYBS") || IS("COUPDAYSNC")) {
        WANT(3);
        double settle = floor(ARG(0)), maturity = floor(ARG(1));
        int freq = IARG(2), basis = n > 3 ? IARG(3) : 0;
        if (e || settle < 0 || maturity <= settle || maturity > 200000 || (freq != 1 && freq != 2 && freq != 4) ||
            basis < 0 || basis > 4)
            RET(verr("#NUM!"));
        Coupons k = coupons_of(settle, maturity, freq, basis);
        if (IS("COUPPCD")) NUMRET(k.before);
        if (IS("COUPNCD")) NUMRET(k.after);
        if (IS("COUPNUM")) NUMRET(k.count);
        if (IS("COUPDAYS")) NUMRET(k.length);
        if (IS("COUPDAYBS")) NUMRET(k.since);
        NUMRET(k.left);
    }
    if (IS("PRICE") || IS("YIELD") || IS("DURATION") || IS("MDURATION")) {
        /* (settlement, maturity, coupon rate, yield or price, redemption, frequency, basis); durations have no redemption */
        int dur = IS("DURATION") || IS("MDURATION"), at = dur ? 4 : 5;
        WANT(at + 1);
        double settle = floor(ARG(0)), maturity = floor(ARG(1)), rate = ARG(2), x = ARG(3);
        double redemption = dur ? 100 : ARG(4);
        int freq = IARG(at), basis = n > at + 1 ? IARG(at + 1) : 0;
        if (e || settle < 0 || maturity <= settle || maturity > 200000 || (freq != 1 && freq != 2 && freq != 4) ||
            basis < 0 || basis > 4 || rate < 0 || redemption <= 0 || (IS("YIELD") ? x <= 0 : x < 0))
            RET(verr("#NUM!"));
        Coupons k = coupons_of(settle, maturity, freq, basis);
        if (dur) {
            double years;
            bond_price(&k, rate, x, redemption, freq, &years);
            NUMRET(IS("MDURATION") ? years / (1 + x / freq) : years);
        }
        if (IS("PRICE")) NUMRET(bond_price(&k, rate, x, redemption, freq, NULL));
        /* the price falls as the yield rises, so close in on the one that gives it */
        double lo = -0.99 * freq, hi = 1;
        while (hi < 1e6 && bond_price(&k, rate, hi, redemption, freq, NULL) > x)
            hi *= 2;
        for (int i = 0; i < 100; i++) {
            double mid = (lo + hi) / 2;
            if (bond_price(&k, rate, mid, redemption, freq, NULL) > x)
                lo = mid;
            else
                hi = mid;
        }
        NUMRET((lo + hi) / 2);
    }
    if (IS("ACCRINT")) { /* (issue, first interest, settlement, rate, par, payments a year, basis, from issue) */
        WANT(6);
        double issue = floor(ARG(0)), first = floor(ARG(1)), settle = floor(ARG(2)), rate = ARG(3), par = ARG(4);
        int freq = IARG(5), basis = n > 6 ? IARG(6) : 0, whole = n > 7 ? ARG(7) != 0 : 1;
        if (e || issue < 0 || first < 0 || settle <= issue || rate <= 0 || par <= 0 ||
            (freq != 1 && freq != 2 && freq != 4) || basis < 0 || basis > 4)
            RET(verr("#NUM!"));
        double from = !whole && settle > first ? first : issue, part = 0;
        if (basis != 1)
            part = year_frac(from, settle, basis);
        else /* actual days, each coupon period measured against its own length */
            for (int k = -1200; k < 1200; k++) {
                double a0 = coupon_date(first, -k * (12 / freq)), a1 = coupon_date(first, -(k + 1) * (12 / freq));
                if (a0 >= settle) break;
                if (a1 <= from) continue;
                part += (fmin(a1, settle) - fmax(a0, from)) / (a1 - a0) / freq;
            }
        NUMRET(par * rate * part);
    }
    if (IS("DISC") || IS("PRICEDISC") || IS("YIELDDISC") || IS("INTRATE") || IS("RECEIVED") || IS("ACCRINTM")) {
        WANT(IS("ACCRINTM") ? 3 : 4);
        double from = floor(ARG(0)), to = floor(ARG(1)), x = ARG(2);
        double y = IS("ACCRINTM") ? (n > 3 ? ARG(3) : 1000) : ARG(3);
        int basis = n > 4 ? IARG(4) : 0;
        if (e || from < 0 || to <= from || basis < 0 || basis > 4 || x <= 0 || y <= 0) RET(verr("#NUM!"));
        double part = year_frac(from, to, basis);
        if (IS("DISC")) NUMRET((y - x) / y / part);                 /* price, redemption */
        if (IS("PRICEDISC")) NUMRET(y - x * y * part);              /* discount, redemption */
        if (IS("YIELDDISC") || IS("INTRATE")) NUMRET((y - x) / x / part); /* paid, got back */
        if (IS("ACCRINTM")) NUMRET(y * x * part);                   /* rate, par */
        if (y * part >= 1) RET(verr("#NUM!"));
        NUMRET(x / (1 - y * part)); /* RECEIVED: invested, discount */
    }
    if (IS("TBILLPRICE") || IS("TBILLYIELD") || IS("TBILLEQ")) {
        WANT(3);
        double from = floor(ARG(0)), to = floor(ARG(1)), x = ARG(2), days = to - from;
        if (days <= 0 || days > 366 || x <= 0) RET(verr("#NUM!"));
        if (IS("TBILLYIELD")) NUMRET((100 - x) / x * 360 / days);
        double price = 1 - x * days / 360;
        if (price <= 0) RET(verr("#NUM!"));
        if (IS("TBILLPRICE")) NUMRET(100 * price);
        if (days <= 182) NUMRET(365 * x / (360 - x * days));
        double t = days / (days == 366 ? 366 : 365); /* past half a year the interest compounds once */
        NUMRET((-2 * t + 2 * sqrt(t * t - (2 * t - 1) * (1 - 1 / price))) / (2 * t - 1));
    }
    if (IS("STDEVA") || IS("STDEVPA") || IS("VARA") || IS("VARPA")) { /* TRUE counts as 1 and text as 0 */
        double sum = 0, squares = 0;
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
                    double x = v.t == V_NUM || v.t == V_BOOL ? v.n : 0;
                    double was = cnt ? sum / cnt : 0; /* kept as a running mean and spread */
                    sum += x;
                    cnt++;
                    squares += (x - was) * (x - sum / cnt);
                }
        }
        int whole = strstr(name, "PA") != NULL;
        if (cnt < (whole ? 1 : 2)) RET(verr("#DIV/0!"));
        double var = squares / (whole ? cnt : cnt - 1);
        NUMRET(name[0] == 'S' ? sqrt(var) : var);
    }
    if (IS("SUBTOTAL")) {
        WANT(2);
        static const char *const what[11] = {"AVERAGE", "COUNT", "COUNTA", "MAX",  "MIN", "PRODUCT",
                                             "STDEV",   "",      "SUM",    "",     ""};
        int k = IARG(0) % 100;
        if (k < 1 || k > 11 || !what[k - 1][0]) RET(verr("#VALUE!"));
        int before = agg_skip_sub;
        agg_skip_sub = 1;
        Val total = fn_agg(what[k - 1], a + 1, n - 1);
        agg_skip_sub = before;
        RET(total);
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
    if (IS("NETWORKDAYS") || IS("WORKDAY") || IS("NETWORKDAYS.INTL") || IS("WORKDAY.INTL")) {
        WANT(2);
        double from = floor(ARG(0)), to = floor(ARG(1));
        if (e || from < 0 || fabs(to) > 200000 || from > 200000) RET(verr("#VALUE!"));
        int intl = IS("NETWORKDAYS.INTL") || IS("WORKDAY.INTL");
        unsigned rest = 1 << 0 | 1 << 6; /* the days off, bit 0 for Sunday */
        if (intl && n > 2) {
            Val w = to_scalar(a[2]);
            if (w.t == V_STR) { /* seven marks, Monday first; 1 is a day off */
                if (strlen(w.s) != 7 || strspn(w.s, "01") != 7 || !strchr(w.s, '0')) RET(verr("#VALUE!"));
                rest = 0;
                for (int i = 0; i < 7; i++)
                    if (w.s[i] == '1') rest |= 1 << ((i + 1) % 7);
            } else {
                int k = w.t == V_EMPTY ? 1 : whole(w.n);
                if (k >= 1 && k <= 7) /* two days together: 1 is Saturday and Sunday */
                    rest = 1 << ((k + 5) % 7) | 1 << ((k + 6) % 7);
                else if (k >= 11 && k <= 17) /* one day: 11 is Sunday */
                    rest = 1 << (k - 11);
                else
                    RET(verr("#NUM!"));
            }
        }
        Nums off = nums_of(a, intl ? 3 : 2, n);
        int count = IS("NETWORKDAYS") || IS("NETWORKDAYS.INTL"), step = (count ? to >= from : to >= 0) ? 1 : -1, days = 0;
        long want = count ? 0 : labs((long)to), s = (long)from;
        if (count) {
            for (;; s += step) {
                int dow = (int)((s % 7 + 13) % 7), holiday = 0; /* days before 1900 count back too */
                for (int i = 0; i < off.n; i++)
                    holiday |= floor(off.v[i]) == (double)s;
                if (!(rest >> dow & 1) && !holiday) days++;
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
            if (!(rest >> dow & 1) && !holiday) want--;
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
    if (IS("DEC2BIN") || IS("DEC2HEX") || IS("DEC2OCT")) {
        WANT(1);
        double x = floor(ARG(0));
        if (e || !(x >= 0) || x > (IS("DEC2BIN") ? 511 : IS("DEC2OCT") ? 536870911.0 : 4294967295.0)) RET(verr("#NUM!"));
        unsigned v = (unsigned)x, base = IS("DEC2BIN") ? 2 : IS("DEC2OCT") ? 8 : 16;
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
    if (IS("HEX2BIN") || IS("BIN2HEX") || IS("BIN2OCT") || IS("OCT2BIN") || IS("HEX2OCT") || IS("OCT2HEX")) {
        WANT(1);
        Val v = to_scalar(a[0]);
        val_text(&v, 0, t, sizeof t);
        char *end;
        unsigned long long x = strtoull(t, &end, name[0] == 'B' ? 2 : name[0] == 'O' ? 8 : 16);
        unsigned base = strstr(name, "2BIN") ? 2 : strstr(name, "2OCT") ? 8 : 16;
        if (*end || !t[0] || strlen(t) > 10 || x > (base == 2 ? 511u : base == 8 ? 536870911u : 4294967295u))
            RET(verr("#NUM!"));
        char rev[40];
        int k = 0, len = 0;
        do
            rev[k++] = "0123456789ABCDEF"[x % base];
        while ((x /= base));
        for (int pad = n > 1 ? IARG(1) : 0; pad > k && len < 32; pad--)
            t[len++] = '0';
        while (k)
            t[len++] = rev[--k];
        t[len] = 0;
        RET(vstr(t));
    }
    if (IS("BIN2DEC") || IS("HEX2DEC") || IS("OCT2DEC")) {
        WANT(1);
        Val v = to_scalar(a[0]);
        val_text(&v, 0, t, sizeof t);
        char *end;
        unsigned long long x = strtoull(t, &end, IS("BIN2DEC") ? 2 : IS("OCT2DEC") ? 8 : 16);
        if (*end || strlen(t) > 10) RET(verr("#NUM!"));
        RET(vnum((double)x));
    }
    if (IS("PERCENTILE.EXC") || IS("QUARTILE.EXC")) {
        WANT(2);
        Nums l = nums_of(a, 0, 1);
        double k = IS("QUARTILE.EXC") ? IARG(1) / 4.0 : ARG(1), at = k * (l.n + 1);
        Val v = verr("#NUM!");
        qsort(l.v, l.n, sizeof *l.v, cmp_double);
        if (k > 0 && k < 1 && at >= 1 && at <= l.n) {
            int i = (int)at;
            v = vnum(i < l.n ? l.v[i - 1] + (at - i) * (l.v[i] - l.v[i - 1]) : l.v[i - 1]);
        }
        free(l.v);
        RET(v);
    }
    if (IS("SKEW.P")) {
        WANT(1);
        Nums l = nums_of(a, 0, n);
        double mean = 0, m2 = 0, m3 = 0;
        for (int i = 0; i < l.n; i++)
            mean += l.v[i] / l.n;
        for (int i = 0; i < l.n; i++) {
            double d = l.v[i] - mean;
            m2 += d * d / l.n;
            m3 += d * d * d / l.n;
        }
        free(l.v);
        RET(l.n && m2 > 0 ? vnum(m3 / (m2 * sqrt(m2))) : verr("#DIV/0!"));
    }
    if (IS("BINOM.INV") || IS("CRITBINOM")) {
        WANT(3);
        double tries = floor(ARG(0)), p = ARG(1), want = ARG(2), sum = 0;
        if (tries < 0 || tries > 100000 || p <= 0 || p >= 1 || want <= 0 || want >= 1) RET(verr("#NUM!"));
        int k = 0;
        for (; k < (int)tries; k++) {
            sum += exp(lgamma(tries + 1) - lgamma(k + 1.0) - lgamma(tries - k + 1) + k * log(p) +
                       (tries - k) * log1p(-p));
            if (sum >= want) break;
        }
        RET(vnum(k));
    }
    /* the database functions: (table with headings, a column by name or number, conditions under the same headings) */
    if (IS("DSUM") || IS("DCOUNT") || IS("DCOUNTA") || IS("DAVERAGE") || IS("DMAX") || IS("DMIN") || IS("DGET") ||
        IS("DPRODUCT") || IS("DSTDEV") || IS("DSTDEVP") || IS("DVAR") || IS("DVARP")) {
        WANT(3);
        if (a[0].t != V_RANGE || a[2].t != V_RANGE) RET(verr("#VALUE!"));
        Rng db = rng_stack[(int)a[0].n], cr = rng_stack[(int)a[2].n];
        int cols = db.c2 - db.c1 + 1, rows = db.r2 - db.r1 + 1, crows = cr.r2 - cr.r1 + 1, ccols = cr.c2 - cr.c1 + 1;
        Val want = to_scalar(a[1]);
        int field = want.t == V_NUM ? whole(want.n) - 1 : -1;
        for (int c = 0; want.t == V_STR && c < cols; c++) {
            Val h = rng_at(a[0], 0, c);
            if (h.t == V_STR && !strcasecmp(h.s, want.s)) field = c;
        }
        if (field < 0 || field >= cols) RET(verr("#VALUE!"));
        double sum = 0, prod = 1, mx = -1e308, mn = 1e308, mean = 0, spread = 0;
        int met = 0, numbers = 0, filled = 0;
        Val only = verr("#VALUE!");
        for (int r = 1; r < rows && db.r1 + r < MAXR; r++) {
            int any = 0;
            for (int cri = 1; cri < crows && !any; cri++) { /* a row of conditions holds all at once; any row will do */
                int all = 1;
                for (int k = 0; k < ccols && all; k++) {
                    Val head = rng_at(a[2], 0, k), cell = rng_at(a[2], cri, k);
                    if (cell.t == V_EMPTY || head.t != V_STR) continue;
                    int at = -1;
                    for (int c = 0; c < cols; c++) {
                        Val h = rng_at(a[0], 0, c);
                        if (h.t == V_STR && !strcasecmp(h.s, head.s)) at = c;
                    }
                    if (at < 0) continue;
                    char crit[128];
                    crit_text(cell, crit, sizeof crit);
                    Val v = rng_at(a[0], r, at);
                    if (cell.t == V_STR && crit[0] != '<' && crit[0] != '>' && crit[0] != '=')
                        all = v.t == V_STR && !strncasecmp(v.s, crit, strlen(crit)); /* plain words: begins with */
                    else
                        all = match_crit(v, crit);
                }
                any = all;
            }
            if (!any) continue;
            Val v = rng_at(a[0], r, field);
            met++;
            only = v;
            if (v.t != V_EMPTY) filled++;
            if (v.t != V_NUM) continue;
            numbers++;
            sum += v.n;
            prod *= v.n;
            double off = v.n - mean; /* Welford's running mean and squared distances */
            mean += off / numbers;
            spread += off * (v.n - mean);
            if (v.n > mx) mx = v.n;
            if (v.n < mn) mn = v.n;
        }
        if (IS("DGET")) RET(met == 1 ? only : verr(met ? "#NUM!" : "#VALUE!"));
        if (IS("DSUM")) RET(vnum(sum));
        if (IS("DCOUNT")) RET(vnum(numbers));
        if (IS("DCOUNTA")) RET(vnum(filled));
        if (IS("DAVERAGE")) RET(numbers ? vnum(sum / numbers) : verr("#DIV/0!"));
        if (IS("DPRODUCT")) RET(vnum(numbers ? prod : 0));
        if (IS("DSTDEV") || IS("DSTDEVP") || IS("DVAR") || IS("DVARP")) {
            int whole_set = IS("DSTDEVP") || IS("DVARP"), of = numbers - !whole_set;
            if (of < 1) RET(verr("#DIV/0!"));
            double var = spread / of;
            RET(vnum(IS("DSTDEV") || IS("DSTDEVP") ? sqrt(var) : var));
        }
        RET(vnum(!numbers ? 0 : IS("DMAX") ? mx : mn));
    }
    if (IS("QUARTILE") || IS("TRIMMEAN") || IS("PERCENTRANK") || IS("PERCENTRANK.EXC") || IS("DEVSQ") || IS("SKEW") || IS("KURT")) {
        WANT(1);
        Nums l = nums_of(a, 0, IS("DEVSQ") || IS("SKEW") || IS("KURT") ? n : 1);
        double k = IS("DEVSQ") || IS("SKEW") || IS("KURT") ? 0 : ARG(1);
        Val v = verr("#NUM!");
        qsort(l.v, l.n, sizeof *l.v, cmp_double);
        if (IS("QUARTILE")) {
            if (n > 1 && l.n && k >= 0 && k <= 4) {
                double at = (int)k / 4.0 * (l.n - 1);
                int i = (int)at;
                v = vnum(i + 1 < l.n ? l.v[i] + (at - i) * (l.v[i + 1] - l.v[i]) : l.v[i]);
            }
        } else if (IS("TRIMMEAN")) {
            if (n > 1 && l.n && k >= 0 && k < 1) {
                int cut = (int)(l.n * k / 2);
                double sum = 0;
                for (int i = cut; i < l.n - cut; i++)
                    sum += l.v[i];
                v = vnum(sum / (l.n - 2 * cut));
            }
        } else if (IS("PERCENTRANK") || IS("PERCENTRANK.EXC")) {
            int exc = IS("PERCENTRANK.EXC"); /* ranks 1..n over n + 1, never 0 or 1 */
            v = verr("#N/A");
            for (int i = 0; n > 1 && l.n > 1 && i < l.n; i++) {
                double at = -1;
                if (l.v[i] == k)
                    at = i;
                else if (i + 1 < l.n && l.v[i] < k && k < l.v[i + 1])
                    at = i + (k - l.v[i]) / (l.v[i + 1] - l.v[i]);
                if (at >= 0) {
                    v = vnum(floor((exc ? (at + 1) / (l.n + 1) : at / (l.n - 1)) * 1000 + 1e-9) / 1000);
                    break;
                }
            }
        } else {
            double mean = 0, m2 = 0, m3 = 0, m4 = 0;
            for (int i = 0; i < l.n; i++)
                mean += l.v[i] / l.n;
            for (int i = 0; i < l.n; i++) {
                double d = l.v[i] - mean;
                m2 += d * d, m3 += d * d * d, m4 += d * d * d * d;
            }
            double N = l.n, sd = l.n > 1 ? sqrt(m2 / (N - 1)) : 0;
            if (IS("DEVSQ")) {
                if (l.n) v = vnum(m2);
            } else if (!sd || l.n < (IS("SKEW") ? 3 : 4))
                v = verr("#DIV/0!");
            else if (IS("SKEW"))
                v = vnum(N / ((N - 1) * (N - 2)) * m3 / (sd * sd * sd));
            else
                v = vnum(N * (N + 1) / ((N - 1) * (N - 2) * (N - 3)) * m4 / (sd * sd * sd * sd) -
                         3 * (N - 1) * (N - 1) / ((N - 2) * (N - 3)));
        }
        free(l.v);
        RET(v);
    }
    if (IS("CORREL") || IS("PEARSON") || IS("RSQ") || IS("SLOPE") || IS("INTERCEPT") || IS("COVAR") || IS("STEYX") ||
        IS("COVARIANCE.S")) {
        WANT(2);
        Fit f = fit_of(a[0], a[1]);
        if (IS("COVAR")) RET(f.n ? vnum(f.sxy / f.n) : verr("#DIV/0!"));
        if (IS("COVARIANCE.S")) RET(f.n > 1 ? vnum(f.sxy / (f.n - 1)) : verr("#DIV/0!"));
        if (f.n < (IS("STEYX") ? 3 : 2) || !f.sxx) RET(verr("#DIV/0!"));
        if (IS("SLOPE")) RET(vnum(f.sxy / f.sxx));
        if (IS("INTERCEPT")) RET(vnum(f.my - f.sxy / f.sxx * f.mx));
        if (IS("STEYX")) RET(vnum(sqrt(fmax(0, f.syy - f.sxy * f.sxy / f.sxx) / (f.n - 2))));
        if (!f.syy) RET(verr("#DIV/0!"));
        double c = f.sxy / sqrt(f.sxx * f.syy);
        RET(vnum(IS("RSQ") ? c * c : c));
    }
    if (IS("FORECAST") || IS("FORECAST.LINEAR")) {
        WANT(3);
        double x = ARG(0);
        Fit f = fit_of(a[1], a[2]);
        if (f.n < 2 || !f.sxx) RET(verr("#DIV/0!"));
        NUMRET(f.my + f.sxy / f.sxx * (x - f.mx));
    }
    if (IS("TREND") || IS("GROWTH")) { /* (known ys, known xs, new xs): the fitted line, or growth curve */
        WANT(3);
        int grow = IS("GROWTH");
        double mx = 0, my = 0, sxx = 0, sxy = 0, px, py;
        int cells = size_of(a[0]) < size_of(a[1]) ? size_of(a[0]) : size_of(a[1]), m = 0;
        for (int i = 0; i < cells; i++) {
            if (!num_at(a[1], i, &px) || !num_at(a[0], i, &py)) continue;
            if (grow && py <= 0) RET(verr("#NUM!"));
            if (grow) py = log(py);
            double dx = px - mx, dy = py - my;
            m++;
            mx += dx / m, my += dy / m;
            sxx += dx * (px - mx), sxy += dx * (py - my);
        }
        if (m < 2 || !sxx) RET(verr("#DIV/0!"));
        if (a[2].t == V_RANGE && size_of(a[2]) > 1) { /* a list in the shape of the new xs */
            Rng g = rng_stack[(int)a[2].n];
            int rows = g.r2 - g.r1 + 1, cols = g.c2 - g.c1 + 1;
            if (!list_fits(rows, cols)) RET(verr("#VALUE!"));
            for (int r = 0; r < rows; r++)
                for (int c = 0; c < cols; c++) {
                    Val v = cell_val_in(sheet_at(g.sheet), g.r1 + r, g.c1 + c);
                    if (v.t == V_ERR) RET(v);
                    if (v.t != V_NUM) RET(verr("#VALUE!"));
                    double y = my + sxy / sxx * (v.n - mx);
                    list_put(r, c, grow ? exp(y) : y, NULL);
                }
            RET(list_done(rows, cols));
        }
        double x = ARG(2);
        if (e) RET(verr("#VALUE!"));
        double y = my + sxy / sxx * (x - mx);
        NUMRET(grow ? exp(y) : y);
    }
    if (IS("MDETERM")) {
        WANT(1);
        int side = 1;
        if (a[0].t == V_RANGE) {
            Rng g = rng_stack[(int)a[0].n];
            side = g.r2 - g.r1 + 1;
            if (g.c2 - g.c1 + 1 != side) RET(verr("#VALUE!"));
        }
        if (side > 12) RET(verr("#NUM!"));
        double m[12][12], det = 1;
        for (int i = 0; i < side * side; i++)
            if (!num_at(a[0], i, &m[i / side][i % side])) RET(verr("#VALUE!"));
        for (int c = 0; c < side; c++) { /* clear below the diagonal, biggest pivot first */
            int best = c;
            for (int r = c + 1; r < side; r++)
                if (fabs(m[r][c]) > fabs(m[best][c])) best = r;
            if (fabs(m[best][c]) < 1e-12) NUMRET(0);
            if (best != c) {
                for (int k = 0; k < side; k++) {
                    double t = m[c][k];
                    m[c][k] = m[best][k], m[best][k] = t;
                }
                det = -det;
            }
            det *= m[c][c];
            for (int r = c + 1; r < side; r++) {
                double by = m[r][c] / m[c][c];
                for (int k = c; k < side; k++)
                    m[r][k] -= by * m[c][k];
            }
        }
        NUMRET(det);
    }
    if (IS("SHEETS")) NUMRET(B.n);
    if (IS("SHEET")) { /* which tab a reference is on, or this formula's own */
        const Sheet *of = working_sheet;
        if (n && a[0].t == V_RANGE) of = sheet_at(rng_stack[(int)a[0].n].sheet);
        for (int i = 0; i < B.n; i++)
            if (B.s[i] == of) NUMRET(i + 1);
        RET(verr("#N/A"));
    }
    if (IS("CELL")) { /* (what to say, about which cell) */
        WANT(2);
        Val what = to_scalar(a[0]);
        if (what.t != V_STR || a[1].t != V_RANGE) RET(verr("#VALUE!"));
        Rng g = rng_stack[(int)a[1].n];
        if (!strcasecmp(what.s, "row")) NUMRET(g.r1 + 1);
        if (!strcasecmp(what.s, "col")) NUMRET(g.c1 + 1);
        if (!strcasecmp(what.s, "address")) {
            if (g.c1 < 26)
                snprintf(o, sizeof o, "$%c$%d", 'A' + g.c1, g.r1 + 1);
            else
                snprintf(o, sizeof o, "$%c%c$%d", 'A' + g.c1 / 26 - 1, 'A' + g.c1 % 26, g.r1 + 1);
            RET(vstr(o));
        }
        Val v = cell_val_in(sheet_at(g.sheet), g.r1, g.c1);
        if (!strcasecmp(what.s, "contents")) RET(v);
        if (!strcasecmp(what.s, "type")) RET(vstr(v.t == V_EMPTY ? "b" : v.t == V_STR ? "l" : "v"));
        RET(verr("#VALUE!"));
    }
    if (IS("MAXA") || IS("MINA")) { /* TRUE counts as 1 and text as 0 */
        double best = 0;
        int any = 0;
        for (int i = 0; i < n; i++)
            for (int k = 0; k < size_of(a[i]); k++) {
                Val v = a[i];
                if (v.t == V_RANGE) {
                    Rng g = rng_stack[(int)v.n];
                    int w = g.c2 - g.c1 + 1, r = g.r1 + k / w, c = g.c1 + k % w;
                    if (r > g.r2 || r >= MAXR || c >= MAXC) continue;
                    v = cell_val_in(sheet_at(g.sheet), r, c);
                }
                if (v.t != V_NUM && v.t != V_BOOL && v.t != V_STR) continue;
                double x = v.t == V_STR ? 0 : v.n;
                if (!any || (IS("MINA") ? x < best : x > best)) best = x;
                any = 1;
            }
        RET(vnum(best));
    }
    if (IS("SUMX2MY2") || IS("SUMX2PY2") || IS("SUMXMY2")) {
        WANT(2);
        int cells = size_of(a[0]);
        if (cells != size_of(a[1])) RET(verr("#N/A"));
        double sum = 0, x, y;
        for (int k = 0; k < cells; k++) {
            if (!num_at(a[0], k, &x) || !num_at(a[1], k, &y)) continue;
            sum += IS("SUMXMY2") ? (x - y) * (x - y) : IS("SUMX2MY2") ? x * x - y * y : x * x + y * y;
        }
        RET(vnum(sum));
    }
    if (IS("YEARFRAC")) {
        WANT(2);
        double from = floor(ARG(0)), to = floor(ARG(1));
        int basis = n > 2 ? IARG(2) : 0;
        if (e || from < 0 || to < 0 || basis < 0 || basis > 4) RET(verr("#NUM!"));
        if (from > to) {
            double swap = from;
            from = to, to = swap;
        }
        RET(vnum(year_frac(from, to, basis)));
    }
    if (IS("XNPV") || IS("XIRR")) {
        int npv = IS("XNPV");
        WANT(npv ? 3 : 2);
        Nums flow = nums_of(a, npv ? 1 : 0, npv ? 2 : 1), when = nums_of(a, npv ? 2 : 1, npv ? 3 : 2);
        double rate = npv ? ARG(0) : n > 2 ? ARG(2) : 0.1;
        Val v = verr("#NUM!");
        int up = 0, down = 0;
        for (int i = 0; i < flow.n; i++)
            up |= flow.v[i] > 0, down |= flow.v[i] < 0;
        if (flow.n == when.n && flow.n && rate > -1 && (npv || (up && down))) {
            for (int step = 0; step < 100; step++) { /* Newton's method for the rate that gives nothing */
                double sum = 0, slope = 0;
                for (int i = 0; i < flow.n; i++) {
                    double years = (floor(when.v[i]) - floor(when.v[0])) / 365;
                    double now = flow.v[i] / pow(1 + rate, years);
                    sum += now;
                    slope -= years * now / (1 + rate);
                }
                if (npv) {
                    v = vnum(sum);
                    break;
                }
                if (!slope) break;
                double next = rate - sum / slope;
                if (next <= -1) next = (rate - 1) / 2;
                if (fabs(next - rate) < 1e-10) {
                    v = vnum(next);
                    break;
                }
                rate = next;
            }
        }
        free(flow.v);
        free(when.v);
        RET(v);
    }
    if (IS("MIRR")) {
        WANT(3);
        Nums flow = nums_of(a, 0, 1);
        double borrow = ARG(1), earn = ARG(2), paid = 0, got = 0;
        for (int i = 0; i < flow.n; i++)
            if (flow.v[i] < 0)
                paid += flow.v[i] / pow(1 + borrow, i);
            else
                got += flow.v[i] * pow(1 + earn, flow.n - 1 - i);
        int periods = flow.n - 1;
        free(flow.v);
        if (!paid || !got || periods < 1) RET(verr("#DIV/0!"));
        NUMRET(pow(got / -paid, 1.0 / periods) - 1);
    }
    if (IS("MULTINOMIAL")) {
        Nums l = nums_of(a, 0, n);
        double sum = 0, lg = 0;
        int bad = 0;
        for (int i = 0; i < l.n; i++) {
            double k = floor(l.v[i]);
            bad |= k < 0;
            sum += k;
            lg -= lgamma(k + 1);
        }
        free(l.v);
        RET(bad ? verr("#NUM!") : vnum(floor(exp(lgamma(sum + 1) + lg) + 0.5)));
    }
    if (IS("SERIESSUM")) {
        WANT(4);
        double x = ARG(0), p = ARG(1), step = ARG(2), sum = 0;
        Nums l = nums_of(a, 3, n);
        for (int i = 0; i < l.n; i++)
            sum += l.v[i] * pow(x, p + i * step);
        free(l.v);
        NUMRET(sum);
    }
    if (IS("ROWS") || IS("COLUMNS")) {
        WANT(1);
        if (a[0].t != V_RANGE) RET(vnum(1));
        Rng g = rng_stack[(int)a[0].n];
        RET(vnum(IS("ROWS") ? g.r2 - g.r1 + 1 : g.c2 - g.c1 + 1));
    }
    if (IS("ISFORMULA") || IS("FORMULATEXT")) {
        WANT(1);
        const Cell *c = NULL;
        if (a[0].t == V_RANGE) {
            Rng g = rng_stack[(int)a[0].n];
            if (g.r1 < MAXR && g.c1 < MAXC) c = sheet_at(g.sheet)->cells[g.r1][g.c1];
        }
        int is = c && c->isf && c->text;
        if (IS("ISFORMULA")) RET(vbool(is));
        if (!is) RET(verr("#N/A"));
        snprintf(o, sizeof o, "=%.250s", c->text);
        RET(vstr(o));
    }
    if (IS("TYPE")) {
        WANT(1);
        Val v = to_scalar(a[0]);
        RET(vnum(v.t == V_STR ? 2 : v.t == V_BOOL ? 4 : v.t == V_ERR ? 16 : 1));
    }
    if (IS("ERROR.TYPE")) {
        WANT(1);
        static const char *const kind[7] = {"#NULL!", "#DIV/0!", "#VALUE!", "#REF!", "#NAME?", "#NUM!", "#N/A"};
        Val v = to_scalar(a[0]);
        for (int i = 0; v.t == V_ERR && i < 7; i++)
            if (!strcmp(v.s, kind[i])) RET(vnum(i + 1));
        RET(verr("#N/A"));
    }
    if (IS("ADDRESS")) {
        WANT(2);
        int r = IARG(0), c = IARG(1), abs_ = n > 2 ? IARG(2) : 1;
        if (e || r < 1 || r > 1048576 || c < 1 || c > 16384 || abs_ < 1 || abs_ > 4) RET(verr("#VALUE!"));
        char col[8];
        int len = 0;
        for (int k = c; k; k = (k - 1) / 26)
            col[len++] = 'A' + (k - 1) % 26;
        int at = 0;
        if (abs_ == 1 || abs_ == 3) o[at++] = '$';
        while (len)
            o[at++] = col[--len];
        snprintf(o + at, sizeof o - at, "%s%d", abs_ <= 2 ? "$" : "", r);
        RET(vstr(o));
    }
    if (IS("TEXTBEFORE") || IS("TEXTAFTER")) {
        WANT(2);
        arg_text(a[0], t, sizeof t);
        arg_text(a[1], u, sizeof u);
        int want = n > 2 ? IARG(2) : 1, len = (int)strlen(u);
        if (!len || !want) RET(verr("#VALUE!"));
        const char *hit = NULL;
        if (want > 0) {
            for (const char *p = t; (p = strstr(p, u)) != NULL; p += len)
                if (!--want) {
                    hit = p;
                    break;
                }
        } else { /* counted from the end */
            for (const char *p = t + strlen(t) - len; p >= t; p--)
                if (!strncmp(p, u, len) && !++want) {
                    hit = p;
                    break;
                }
        }
        if (!hit) RET(verr("#N/A"));
        if (IS("TEXTAFTER")) RET(vstr(hit + len));
        snprintf(o, sizeof o, "%.*s", (int)(hit - t), t);
        RET(vstr(o));
    }
    if (IS("BASE")) {
        WANT(2);
        double v = floor(ARG(0));
        int radix = IARG(1), least = n > 2 ? IARG(2) : 0;
        if (e || v < 0 || v > 9e15 || radix < 2 || radix > 36 || least < 0 || least > 200) RET(verr("#NUM!"));
        char rev[256];
        int len = 0;
        long long w = (long long)v;
        do {
            rev[len++] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[w % radix];
            w /= radix;
        } while (w);
        while (len < least)
            rev[len++] = '0';
        for (int i = 0; i < len; i++)
            o[i] = rev[len - 1 - i];
        o[len] = 0;
        RET(vstr(o));
    }
    if (IS("DECIMAL")) {
        WANT(2);
        arg_text(a[0], t, sizeof t);
        int radix = IARG(1);
        if (radix < 2 || radix > 36) RET(verr("#NUM!"));
        double v = 0;
        for (const char *p = t; *p; p++) {
            int c = toupper((unsigned char)*p), d = isdigit(c) ? c - '0' : isalpha(c) ? c - 'A' + 10 : 99;
            if (d >= radix) RET(verr("#NUM!"));
            v = v * radix + d;
        }
        NUMRET(v);
    }
    if (IS("ARABIC")) {
        WANT(1);
        arg_text(a[0], t, sizeof t);
        int total = 0, prev = 0, len = (int)strlen(t);
        for (int i = len - 1; i >= 0; i--) {
            static const char *const letters = "IVXLCDM";
            static const int worth[7] = {1, 5, 10, 50, 100, 500, 1000};
            const char *at = strchr(letters, toupper((unsigned char)t[i]));
            if (!at || !*at) RET(verr("#VALUE!"));
            int w = worth[at - letters];
            total += w < prev ? -w : w;
            prev = w;
        }
        RET(vnum(total));
    }
    if (IS("UNICHAR")) {
        WANT(1);
        int c = IARG(0), len = 0;
        if (e || c < 1 || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) RET(verr("#VALUE!"));
        if (c < 0x80)
            o[len++] = c;
        else if (c < 0x800)
            o[len++] = 0xC0 | c >> 6, o[len++] = 0x80 | (c & 63);
        else if (c < 0x10000)
            o[len++] = 0xE0 | c >> 12, o[len++] = 0x80 | (c >> 6 & 63), o[len++] = 0x80 | (c & 63);
        else
            o[len++] = 0xF0 | c >> 18, o[len++] = 0x80 | (c >> 12 & 63), o[len++] = 0x80 | (c >> 6 & 63),
            o[len++] = 0x80 | (c & 63);
        o[len] = 0;
        RET(vstr(o));
    }
    if (IS("UNICODE")) {
        WANT(1);
        arg_text(a[0], t, sizeof t);
        const unsigned char *p = (const unsigned char *)t;
        if (!*p) RET(verr("#VALUE!"));
        int more = *p >= 0xF0 ? 3 : *p >= 0xE0 ? 2 : *p >= 0xC0 ? 1 : 0;
        long c = *p & (more ? 0x3F >> more : 0xFF);
        for (int i = 1; i <= more && (p[i] & 0xC0) == 0x80; i++)
            c = c << 6 | (p[i] & 63);
        RET(vnum(c));
    }
    if (IS("ISOWEEKNUM")) {
        WANT(1);
        double d = floor(ARG(0));
        if (e || d < 1 || d > 2958465) RET(verr("#NUM!"));
        /* the week belongs to the year its Thursday falls in; serial 2 was a Monday */
        double thu = d - fmod(d + 5, 7) + 3;
        int y, m, day;
        serial_ymd(thu, &y, &m, &day);
        NUMRET(floor((thu - ymd_serial(y, 1, 1)) / 7) + 1);
    }
    if (IS("DAYS360")) {
        WANT(2);
        int y1, m1, d1, y2, m2, d2;
        serial_ymd(ARG(0), &y1, &m1, &d1);
        serial_ymd(ARG(1), &y2, &m2, &d2);
        if (d1 == 31) d1 = 30;
        if (d2 == 31 && d1 == 30) d2 = 30;
        NUMRET((y2 - y1) * 360 + (m2 - m1) * 30 + d2 - d1);
    }
    if (IS("DATEVALUE")) {
        WANT(1);
        arg_text(a[0], t, sizeof t);
        int y = 0, m = 0, d = 0;
        char tail;
        if (sscanf(t, "%d-%d-%d%c", &y, &m, &d, &tail) != 3 && sscanf(t, "%d/%d/%d%c", &m, &d, &y, &tail) != 3)
            RET(verr("#VALUE!"));
        if (y < 1900 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31) RET(verr("#VALUE!"));
        RET(vnum(ymd_serial(y, m, d)));
    }
    if (IS("TIMEVALUE")) {
        WANT(1);
        arg_text(a[0], t, sizeof t);
        int h = 0, m = 0, sec = 0;
        if (sscanf(t, "%d:%d:%d", &h, &m, &sec) < 2 || h < 0 || h > 23 || m < 0 || m > 59 || sec < 0 || sec > 59)
            RET(verr("#VALUE!"));
        RET(vnum((h * 3600 + m * 60 + sec) / 86400.0));
    }
    if (IS("EFFECT") || IS("NOMINAL")) {
        WANT(2);
        double rate = ARG(0), per = floor(ARG(1));
        if (rate <= 0 || per < 1) RET(verr("#NUM!"));
        NUMRET(IS("EFFECT") ? pow(1 + rate / per, per) - 1 : (pow(1 + rate, 1 / per) - 1) * per);
    }
    if (IS("IPMT") || IS("PPMT")) {
        WANT(4);
        double r = ARG(0), per = floor(ARG(1)), np = ARG(2), pv = ARG(3), fv = n > 4 ? ARG(4) : 0;
        if (np <= 0 || per < 1 || per > np) RET(verr("#NUM!"));
        double pay = payment(r, np, pv, fv), g = pow(1 + r, per - 1);
        double owed = r ? pv * g + pay * (g - 1) / r : pv + pay * (per - 1);
        NUMRET(IS("IPMT") ? -owed * r : pay + owed * r);
    }
    if (IS("CUMIPMT") || IS("CUMPRINC")) {
        WANT(6);
        double r = ARG(0), np = ARG(1), pv = ARG(2), from = ceil(ARG(3)), to = floor(ARG(4)), type = ARG(5);
        if (r <= 0 || np <= 0 || pv <= 0 || from < 1 || to < from || to > np || to > 100000 || (type != 0 && type != 1))
            RET(verr("#NUM!"));
        double pay = -pv * r / (1 - pow(1 + r, -np)) / (type ? 1 + r : 1), owed = pv, sum = 0;
        for (int i = 1; i <= (int)to; i++) {
            /* owed is what is left after the last payment; paid in advance, the first one is all loan */
            double interest = type && i == 1 ? 0 : -owed * r;
            double principal = pay - interest;
            if (i >= (int)from) sum += IS("CUMIPMT") ? interest : principal;
            owed += principal;
        }
        NUMRET(sum);
    }
    if (IS("DB")) { /* declining balance at a fixed rate, rounded to three places as the other spreadsheets do */
        WANT(4);
        double cost = ARG(0), salvage = ARG(1), life = floor(ARG(2)), per = floor(ARG(3)), month = n > 4 ? floor(ARG(4)) : 12;
        if (cost < 0 || salvage < 0 || life <= 0 || per < 1 || month < 1 || month > 12 || per > life + (month < 12) ||
            per > 10000)
            RET(verr("#NUM!"));
        if (cost == 0) NUMRET(0);
        double rate = floor((1 - pow(salvage / cost, 1 / life)) * 1000 + 0.5) / 1000;
        double total = cost * rate * month / 12, take = total;
        for (int i = 2; i <= (int)per; i++) {
            take = (cost - total) * rate;
            if (i == (int)life + 1) take = take * (12 - month) / 12;
            total += take;
        }
        NUMRET(take);
    }
    if (IS("DDB")) {
        WANT(4);
        double cost = ARG(0), salvage = ARG(1), life = ARG(2), per = floor(ARG(3)), factor = n > 4 ? ARG(4) : 2;
        if (cost < 0 || salvage < 0 || life <= 0 || per < 1 || per > life || per > 10000 || factor <= 0)
            RET(verr("#NUM!"));
        double book = cost, take = 0;
        for (int i = 1; i <= (int)per; i++) {
            take = fmin(book * factor / life, fmax(0, book - salvage));
            book -= take;
        }
        NUMRET(take);
    }
    if (IS("VDB")) { /* declining balance over any stretch of the life, going over to straight line when that is more */
        WANT(5);
        double cost = ARG(0), salvage = ARG(1), life = ARG(2), from = ARG(3), to = ARG(4),
               factor = n > 5 ? ARG(5) : 2;
        int noswitch = n > 6 && ARG(6) != 0;
        if (cost < 0 || salvage < 0 || life <= 0 || from < 0 || to < from || to > life || to > 10000 || factor <= 0)
            RET(verr("#NUM!"));
        double book = cost, total = 0;
        for (int i = 0; i < to; i++) {
            double take = fmin(book * factor / life, fmax(0, book - salvage));
            if (!noswitch && life > i) take = fmax(take, fmax(0, book - salvage) / fmax(1, life - i));
            book -= take;
            double part = fmin(to, i + 1) - fmax(from, i);
            if (part > 0) total += take * part;
        }
        NUMRET(total);
    }
    if (IS("BESSELJ") || IS("BESSELY") || IS("BESSELI") || IS("BESSELK")) {
        WANT(2);
        double x = ARG(0), order = floor(ARG(1));
        if (order < 0 || order > 200 || fabs(x) > 500 || ((IS("BESSELY") || IS("BESSELK")) && x <= 0))
            RET(verr("#NUM!"));
        int m = (int)order;
        double r;
        if (IS("BESSELJ"))
            r = jn(m, x);
        else if (IS("BESSELY"))
            r = yn(m, x);
        else if (IS("BESSELI")) { /* its power series: every term the same sign, so nothing cancels */
            double term = 1;
            for (int k = 1; k <= m; k++)
                term *= x / 2 / k;
            r = term;
            for (int k = 1; k < 1000 && fabs(term) > fabs(r) * 1e-17; k++) {
                term *= x * x / 4 / k / (k + m);
                r += term;
            }
        } else { /* K is the integral of exp(-x cosh t) cosh(mt), and climbs stably with the order */
            double k0 = 0, k1 = 0, h = 0.01;
            for (int s = 0; s < 3000; s++) {
                double t = s * h, fall = exp(-x * cosh(t)) * (s ? h : h / 2);
                k0 += fall;
                k1 += fall * cosh(t);
            }
            for (int k = 1; k < m; k++) {
                double up = k0 + 2.0 * k / x * k1;
                k0 = k1;
                k1 = up;
            }
            r = m ? k1 : k0;
        }
        NUMRET(r);
    }
    if (!strncasecmp(name, "IM", 2) || IS("COMPLEX")) { /* complex numbers, written as text like 3+4i */
        static const char *const kind[] = {"COMPLEX", "IMREAL",    "IMAGINARY", "IMABS",     "IMARGUMENT",
                                           "IMCONJUGATE", "IMSQRT", "IMEXP",     "IMLN",      "IMSIN",
                                           "IMCOS",   "IMSUM",     "IMPRODUCT", "IMSUB",     "IMDIV",
                                           "IMPOWER", "IMLOG10",   "IMLOG2"};
        int k = 0;
        while (k < 18 && !IS(kind[k]))
            k++;
        if (k == 18) return 0;
        char unit = 'i';
        if (IS("COMPLEX")) {
            WANT(2);
            double re = ARG(0), im = ARG(1);
            if (n > 2) {
                Val s = to_scalar(a[2]);
                if (s.t != V_STR || (strcmp(s.s, "i") && strcmp(s.s, "j"))) RET(verr("#VALUE!"));
                unit = s.s[0];
            }
            complex_str(o, sizeof o, re, im, unit);
            RET(vstr(o));
        }
        WANT(IS("IMSUB") || IS("IMDIV") || IS("IMPOWER") ? 2 : 1);
        double re = 0, im = 0;
        int first = 1;
        int many = IS("IMSUM") || IS("IMPRODUCT"), used = many ? n : IS("IMSUB") || IS("IMDIV") ? 2 : 1;
        for (int i = 0; i < used; i++)
            for (int m = 0; m < (many ? size_of(a[i]) : 1); m++) {
                Val v = a[i];
                if (many && v.t == V_RANGE) {
                    Rng g = rng_stack[(int)v.n];
                    int w = g.c2 - g.c1 + 1, r = g.r1 + m / w, c = g.c1 + m % w;
                    if (r > g.r2 || r >= MAXR || c >= MAXC) continue;
                    v = cell_val_in(sheet_at(g.sheet), r, c);
                    if (v.t == V_EMPTY) continue;
                } else
                    v = to_scalar(v);
                if (v.t == V_ERR) RET(v);
                double x = 0, y = 0;
                if (v.t == V_NUM)
                    x = v.n;
                else if (v.t == V_STR && !complex_read(v.s, &x, &y, &unit))
                    RET(verr("#NUM!"));
                else if (v.t != V_STR && v.t != V_EMPTY)
                    RET(verr("#VALUE!"));
                if (first)
                    re = x, im = y, first = 0;
                else if (IS("IMSUM"))
                    re += x, im += y;
                else if (IS("IMSUB"))
                    re -= x, im -= y;
                else if (IS("IMPRODUCT")) {
                    double t = re * x - im * y;
                    im = re * y + im * x, re = t;
                } else { /* IMDIV */
                    double d = x * x + y * y;
                    if (!d) RET(verr("#NUM!"));
                    double t = (re * x + im * y) / d;
                    im = (im * x - re * y) / d, re = t;
                }
            }
        double size = hypot(re, im), angle = atan2(im, re);
        if (IS("IMREAL")) NUMRET(re);
        if (IS("IMAGINARY")) NUMRET(im);
        if (IS("IMABS")) NUMRET(size);
        if (IS("IMARGUMENT")) {
            if (!size) RET(verr("#DIV/0!"));
            NUMRET(angle);
        }
        double x = re, y = im;
        if (IS("IMCONJUGATE"))
            im = -y;
        else if (IS("IMSQRT"))
            re = sqrt(size) * cos(angle / 2), im = sqrt(size) * sin(angle / 2);
        else if (IS("IMEXP"))
            re = exp(x) * cos(y), im = exp(x) * sin(y);
        else if (IS("IMSIN"))
            re = sin(x) * cosh(y), im = cos(x) * sinh(y);
        else if (IS("IMCOS"))
            re = cos(x) * cosh(y), im = -sin(x) * sinh(y);
        else if (IS("IMLN") || IS("IMLOG10") || IS("IMLOG2")) {
            if (!size) RET(verr("#NUM!"));
            double base = IS("IMLN") ? 1 : IS("IMLOG10") ? log(10) : log(2);
            re = log(size) / base, im = angle / base;
        } else if (IS("IMPOWER")) {
            double to = ARG(1);
            if (!size && to <= 0) RET(verr("#NUM!"));
            double s = size ? pow(size, to) : 0;
            re = s * cos(angle * to), im = s * sin(angle * to);
        }
        if (!isfinite(re) || !isfinite(im)) RET(verr("#NUM!"));
        complex_str(o, sizeof o, re, im, unit);
        RET(vstr(o));
    }
#undef IS
#undef ARG
#undef RET
#undef NUMRET
#undef WANT
    return 0;
}
