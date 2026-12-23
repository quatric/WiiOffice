#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spell.h"

#define MAXIGNORE 200
#define MAXUSER   1000

static char file[320] = "/apps/WiiOffice/words.txt";
static char *blob; /* the whole list, each line end turned into a terminator */
static char **word;
static int nword;
static char ignored[MAXIGNORE][SPELL_LEN];
static int nignored;
static char user[MAXUSER][SPELL_LEN]; /* the words added to the dictionary */
static int nuser;

/* what was last said of a word, since every word on the screen is asked about on every frame */
#define NSEEN 1024
static struct {
    char word[SPELL_LEN];
    char ok;
} seen[NSEEN];

/* userwords.txt, in the folder the list is in */
static void user_file(char *out, size_t n)
{
    const char *slash = strrchr(file, '/');
    snprintf(out, n, "%.*suserwords.txt", slash ? (int)(slash + 1 - file) : 0, file);
}

static void load_user(void)
{
    char path[340], line[SPELL_LEN + 4];
    user_file(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) return;
    nuser = 0;
    while (nuser < MAXUSER && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] && strlen(line) < SPELL_LEN) snprintf(user[nuser++], SPELL_LEN, "%s", line);
    }
    fclose(f);
}

void spell_set_file(const char *path)
{
    snprintf(file, sizeof file, "%s", path);
}

int spell_load(void)
{
    if (nword) return 1;
    FILE *f = fopen(file, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    if (n <= 0 || n > 8 * 1024 * 1024 || !(blob = malloc(n + 1)) || (long)fread(blob, 1, n, f) != n) {
        fclose(f);
        free(blob);
        blob = NULL;
        return 0;
    }
    fclose(f);
    blob[n] = 0;
    long lines = 0;
    for (long i = 0; i < n; i++)
        lines += blob[i] == '\n';
    if (!(word = malloc((lines + 1) * sizeof *word))) {
        free(blob);
        blob = NULL;
        return 0;
    }
    for (char *p = blob; *p;) {
        word[nword++] = p;
        char *end = strchr(p, '\n');
        if (!end) break;
        *end = 0;
        if (end > p && end[-1] == '\r') end[-1] = 0;
        p = end + 1;
    }
    load_user();
    memset(seen, 0, sizeof seen);
    return nword > 0;
}

int spell_ready(void)
{
    return nword > 0;
}

static int by_word(const void *key, const void *at)
{
    return strcmp(key, *(char *const *)at);
}

static int listed(const char *s)
{
    if (bsearch(s, word, nword, sizeof *word, by_word)) return 1;
    for (int i = 0; i < nignored; i++)
        if (!strcmp(ignored[i], s)) return 1;
    for (int i = 0; i < nuser; i++)
        if (!strcmp(user[i], s)) return 1;
    return 0;
}

/* listed, or an everyday form of a word that is: plurals, tenses, comparisons, British spellings */
static int known(const char *s, int depth)
{
    static const char *const rule[][2] = {{"'s", ""},     {"'ll", ""},    {"'re", ""},    {"'ve", ""},
                                          {"'d", ""},     {"'m", ""},     {"s'", "s"},    {"s", ""},
                                          {"es", ""},     {"ies", "y"},   {"ed", ""},     {"ed", "e"},
                                          {"ied", "y"},   {"ing", ""},    {"ing", "e"},   {"er", ""},
                                          {"er", "e"},    {"ier", "y"},   {"est", ""},    {"est", "e"},
                                          {"iest", "y"},  {"ly", ""},     {"ily", "y"},   {"ness", ""},
                                          {"iness", "y"}, {"ment", ""},   {"ful", ""},    {"less", ""},
                                          {"our", "or"},  {"ise", "ize"}, {"tre", "ter"}, {"isation", "ization"},
                                          {"ying", "ie"}};
    if (listed(s)) return 1;
    int n = (int)strlen(s);
    if (depth >= 2) return 0;
    if (n > 3 && !strcmp(s + n - 3, "n't")) {
        char t[SPELL_LEN];
        snprintf(t, sizeof t, "%.*s", n - 3, s);
        return !strcmp(t, "ca") || !strcmp(t, "wo") || !strcmp(t, "sha") || listed(t);
    }
    for (int i = 0; i < (int)(sizeof rule / sizeof rule[0]); i++) {
        int k = (int)strlen(rule[i][0]);
        /* "I'm", "I'd": before an apostrophe one letter is enough */
        if (n - k < (rule[i][0][0] == '\'' ? 1 : 2) || strcmp(s + n - k, rule[i][0])) continue;
        char t[SPELL_LEN + 8];
        snprintf(t, sizeof t, "%.*s%s", n - k, s, rule[i][1]);
        if (known(t, depth + 1)) return 1;
        /* stopped, running, bigger: the letter was doubled */
        int m = n - k;
        if (!rule[i][1][0] && m > 2 && t[m - 1] == t[m - 2] && !strchr("aeiou", t[m - 1]) &&
            (rule[i][0][0] == 'e' || rule[i][0][0] == 'i')) {
            t[m - 1] = 0;
            if (known(t, depth + 1)) return 1;
        }
    }
    /* colour, favourite: a British "our" in the middle */
    const char *our = strstr(s, "our");
    if (our && our > s) {
        char t[SPELL_LEN];
        snprintf(t, sizeof t, "%.*sor%s", (int)(our - s), s, our + 3);
        if (known(t, depth + 1)) return 1;
    }
    return 0;
}

/* 0 when the word isn't one to look up; else it is put into low in small letters */
static int lower_of(const char *w, char *low)
{
    int n = 0, small = 0;
    for (; w[n]; n++) {
        unsigned char c = w[n];
        if (n >= SPELL_LEN - 1 || c >= 0x80 || (c >= '0' && c <= '9') || c == '_') return 0;
        small |= c >= 'a' && c <= 'z';
        low[n] = c >= 'A' && c <= 'Z' ? c + 32 : c;
    }
    low[n] = 0;
    return n > 1 && small; /* single letters and ALL CAPITALS pass */
}

/* everyday slips that an old dictionary, or working out a plural or tense, would let through */
static int slip(const char *s)
{
    static const char *const slips[] = {"thier",     "occured",   "occuring", "recieved",  "recieving", "untill",
                                        "wich",      "seperated", "definate", "begining",  "writting",  "comming",
                                        "occassion", "alot",      "becuase",  "wierd",     "tommorow",  "tommorrow",
                                        "adress",    "goverment", "truely",   "arguement", "enviroment"};
    for (int i = 0; i < (int)(sizeof slips / sizeof slips[0]); i++)
        if (!strcmp(s, slips[i])) return 1;
    return 0;
}

static int judge(const char *low)
{
    for (int i = 0; i < nignored; i++)
        if (!strcmp(ignored[i], low)) return 1;
    for (int i = 0; i < nuser; i++)
        if (!strcmp(user[i], low)) return 1; /* what the user added is right, whatever else is said of it */
    return !slip(low) && known(low, 0);
}

int spell_ok(const char *w)
{
    char low[SPELL_LEN];
    if (!nword || !lower_of(w, low)) return 1;
    unsigned h = 2166136261u;
    for (const char *p = low; *p; p++)
        h = (h ^ (unsigned char)*p) * 16777619u;
    h %= NSEEN;
    if (strcmp(seen[h].word, low)) {
        seen[h].ok = (char)judge(low);
        strcpy(seen[h].word, low);
    }
    return seen[h].ok;
}

void spell_ignore(const char *w)
{
    char low[SPELL_LEN];
    memset(seen, 0, sizeof seen);
    if (nignored < MAXIGNORE && lower_of(w, low)) snprintf(ignored[nignored++], SPELL_LEN, "%s", low);
}

int spell_add(const char *w)
{
    char low[SPELL_LEN], path[340];
    memset(seen, 0, sizeof seen);
    if (!lower_of(w, low) || nuser >= MAXUSER) return 0;
    snprintf(user[nuser++], SPELL_LEN, "%s", low);
    user_file(path, sizeof path);
    FILE *f = fopen(path, "a");
    if (!f) return 0;
    int ok = fprintf(f, "%s\n", low) > 0;
    return !fclose(f) && ok;
}

static void offer(const char *t, const char *as, int strict, char out[][SPELL_LEN], int max, int *n)
{
    if (*n >= max || strlen(t) < 2 || slip(t) || !(strict ? listed(t) : known(t, 0))) return;
    char got[SPELL_LEN];
    snprintf(got, sizeof got, "%s", t);
    if (as[0] >= 'A' && as[0] <= 'Z' && got[0] >= 'a' && got[0] <= 'z') got[0] -= 32;
    for (int i = 0; i < *n; i++)
        if (!strcmp(out[i], got)) return;
    snprintf(out[(*n)++], SPELL_LEN, "%s", got);
}

int spell_suggest(const char *w, char out[][SPELL_LEN], int max)
{
    char low[SPELL_LEN], t[SPELL_LEN + 2];
    int n = 0, len;
    if (!nword || !lower_of(w, low)) return 0;
    len = (int)strlen(low);
    /* the commonest slip of all first: a double letter typed once, or a single one twice; consonants before vowels,
     * which are doubled far less */
    for (int vowels = 0; vowels < 2; vowels++)
        for (int i = 0; i < len; i++) {
            if (!!strchr("aeiou", low[i]) != vowels) continue;
            snprintf(t, sizeof t, "%.*s%c%s", i, low, low[i], low + i);
            offer(t, w, 0, out, max, &n);
            if (i && low[i] == low[i - 1]) {
                snprintf(t, sizeof t, "%.*s%s", i, low, low + i + 1);
                offer(t, w, 0, out, max, &n);
            }
        }
    /* the likeliest slips first; then the same again allowing plurals and the like */
    for (int strict = 1; strict >= 0; strict--) {
        for (int i = 0; i + 1 < len; i++) { /* two letters the wrong way round */
            snprintf(t, sizeof t, "%s", low);
            t[i] = low[i + 1], t[i + 1] = low[i];
            offer(t, w, strict, out, max, &n);
        }
        for (int i = 0; i <= len; i++) /* one left out */
            for (char c = 'a'; c <= 'z'; c++) {
                snprintf(t, sizeof t, "%.*s%c%s", i, low, c, low + i);
                offer(t, w, strict, out, max, &n);
            }
        for (int i = 0; i < len; i++) { /* one too many */
            snprintf(t, sizeof t, "%.*s%s", i, low, low + i + 1);
            offer(t, w, strict, out, max, &n);
        }
        for (int i = 0; i < len; i++) /* one wrong */
            for (char c = 'a'; c <= 'z'; c++) {
                snprintf(t, sizeof t, "%s", low);
                t[i] = c;
                offer(t, w, strict, out, max, &n);
            }
    }
    return n;
}

/* bytes of a letter at s, or 0: ASCII, and the accented Latin letters so their words are seen whole */
static int letter_at(const unsigned char *s)
{
    if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '_') return 1;
    return *s >= 0xC3 && *s <= 0xC9 && (s[1] & 0xC0) == 0x80 ? 2 : 0;
}

static int apostrophe_at(const unsigned char *s)
{
    if (*s == '\'') return 1;
    return s[0] == 0xE2 && s[1] == 0x80 && s[2] == 0x99 ? 3 : 0; /* the curly one */
}

static int in_address(const char *text, int at)
{
    int a = at, b = at;
    while (a > 0 && !strchr(" \t\n", text[a - 1]))
        a--;
    while (text[b] && !strchr(" \t\n", text[b]))
        b++;
    for (int i = a; i < b; i++)
        if (text[i] == '@' || (i + 2 < b && !strncmp(text + i, "://", 3))) return 1;
    return b - a > 4 && !strncmp(text + a, "www.", 4);
}

int spell_next(const char *text, int from, int *start, int *end, char word[SPELL_LEN])
{
    const unsigned char *s = (const unsigned char *)text;
    int n = (int)strlen(text), i = from < 0 || from > n ? n : from;
    while (i > 0 && i < n && letter_at(s + i) && letter_at(s + i - 1) == 1)
        i--; /* started inside a word */
    while (i < n) {
        int k = letter_at(s + i);
        if (!k) {
            i++;
            continue;
        }
        int j = i, len = 0, plain = 1;
        for (;;) {
            if ((k = letter_at(s + j))) {
                if (k > 1 || len >= SPELL_LEN - 1)
                    plain = 0;
                else
                    word[len++] = text[j];
                j += k;
            } else if ((k = apostrophe_at(s + j)) && letter_at(s + j + k)) {
                if (len < SPELL_LEN - 1) word[len++] = '\'';
                j += k;
            } else
                break;
        }
        word[len] = 0;
        if (plain && !spell_ok(word) && !in_address(text, i)) {
            *start = i;
            *end = j;
            return 1;
        }
        i = j;
    }
    return 0;
}
