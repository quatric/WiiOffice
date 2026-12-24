/* Following formatted text through edits */
#ifndef FOLLOW_H
#define FOLLOW_H
#include <stdlib.h>
#include <gccore.h>

/* for each byte of the words as they are now, the byte of the words as read that it still is, or -1 */
static inline int *matched(const char *was, int nw, const char *now, int nn)
{
    int *map = malloc((nn + 1) * sizeof *map), head = 0, tail = 0;
    if (!map) return NULL;
    while (head < nw && head < nn && was[head] == now[head])
        head++;
    while (tail < nw - head && tail < nn - head && was[nw - 1 - tail] == now[nn - 1 - tail])
        tail++;
    for (int i = 0; i < nn; i++)
        map[i] = i < head ? i : i >= nn - tail ? i + nw - nn : -1;
    int a = nw - head - tail, b = nn - head - tail, same = head + tail;
    if (a > 0 && b > 0) { /* the longest run of letters the changed parts still share, in order */
        u16 *t = (long)a * b <= 400000 ? calloc((size_t)(a + 1) * (b + 1), sizeof *t) : NULL;
        if (!t) {
            free(map);
            return NULL;
        }
#define T(i, j) t[(i) * (b + 1) + (j)]
        for (int i = a - 1; i >= 0; i--)
            for (int j = b - 1; j >= 0; j--)
                T(i, j) = was[head + i] == now[head + j] ? T(i + 1, j + 1) + 1
                          : T(i + 1, j) > T(i, j + 1)    ? T(i + 1, j)
                                                         : T(i, j + 1);
        for (int i = 0, j = 0; i < a && j < b;) {
            if (was[head + i] == now[head + j])
                map[head + j] = head + i, same++, i++, j++;
            else if (T(i + 1, j) >= T(i, j + 1))
                i++;
            else
                j++;
        }
#undef T
        free(t);
    }
    /* letters that match here and there by chance say nothing: only stretches of three or more count */
    same = 0;
    for (int i = 0, from = 0; i < nn; i++)
        if (i + 1 >= nn || map[i] < 0 || map[i + 1] != map[i] + 1) {
            if (map[i] >= 0 && i - from >= 2) same += i - from + 1;
            from = i + 1;
        }
    if (same * 2 < nw) { /* more new than old: it is another paragraph now */
        free(map);
        return NULL;
    }
    return map;
}

#endif
