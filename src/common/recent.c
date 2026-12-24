#include "recent.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define KEEP 10

static int read_list(const char *dir, char list[KEEP][64])
{
    char p[512], line[96];
    snprintf(p, sizeof p, "%s/recent.lst", dir);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    int n = 0;
    while (n < KEEP && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] && strlen(line) < 64) strcpy(list[n++], line);
    }
    fclose(f);
    return n;
}

void recent_add(const char *dir, const char *path)
{
    char list[KEEP][64], p[512];
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    /* recovery copies are not something anyone opened */
    if (!base[0] || strlen(base) >= 64 || !strncmp(base, "AutoRecover", 11)) return;
    int n = read_list(dir, list);
    mkdir(dir, 0777);
    snprintf(p, sizeof p, "%s/recent.lst", dir);
    FILE *f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "%s\n", base);
    for (int i = 0, kept = 1; i < n && kept < KEEP; i++)
        if (strcasecmp(list[i], base)) {
            fprintf(f, "%s\n", list[i]);
            kept++;
        }
    fclose(f);
}

static void swap_names(char a[64], char b[64])
{
    char t[64];
    memcpy(t, a, 64);
    memcpy(a, b, 64);
    memcpy(b, t, 64);
}

void recent_order(const char *dir, char names[][64], int n)
{
    for (int i = 1; i < n; i++)
        for (int k = i; k > 0 && strcasecmp(names[k], names[k - 1]) < 0; k--)
            swap_names(names[k], names[k - 1]);
    char list[KEEP][64];
    int have = read_list(dir, list), front = 0;
    for (int r = 0; r < have; r++)
        for (int i = front; i < n; i++)
            if (!strcasecmp(names[i], list[r])) {
                for (int k = i; k > front; k--)
                    swap_names(names[k], names[k - 1]);
                front++;
                break;
            }
}

void recent_page(int dir, int n, int *sel)
{
    int top = *sel >= RECENT_ROWS ? *sel - RECENT_ROWS + 1 : 0; /* the first row showing */
    top += dir * RECENT_ROWS;
    if (top > n - RECENT_ROWS) top = n - RECENT_ROWS;
    if (top < 0) top = 0;
    *sel = top + RECENT_ROWS - 1 < n ? top + RECENT_ROWS - 1 : n - 1;
}

int recent_key(int code, int ch, char names[][64], int n, int *sel)
{
    if (n <= 0) return 0;
    if (isalnum(ch))
        for (int i = 1; i <= n; i++) { /* from the one after, round to the one we are on */
            int at = (*sel + i) % n;
            if (tolower((unsigned char)names[at][0]) == tolower(ch)) {
                *sel = at;
                break;
            }
        }
    if (code == 0x51) (*sel)++;     /* down */
    if (code == 0x52) (*sel)--;     /* up */
    if (code == 0x4A) *sel = 0;     /* home */
    if (code == 0x4D) *sel = n - 1; /* end */
    if (*sel >= n) *sel = n - 1;
    if (*sel < 0) *sel = 0;
    return code == 0x28 || code == 0x58;
}

int pref_off(const char *dir, const char *name)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s.off", dir, name);
    FILE *f = fopen(p, "r");
    if (f) fclose(f);
    return f != NULL;
}

void pref_set_off(const char *dir, const char *name, int off)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s.off", dir, name);
    if (!off) {
        remove(p);
        return;
    }
    mkdir(dir, 0777);
    FILE *f = fopen(p, "w");
    if (f) fclose(f);
}
