/* Regular expressions for the REGEX functions: what people type in a cell, within fixed limits. */
#ifndef REX_H
#define REX_H

#define REX_GROUPS 10 /* the whole match and nine brackets */

typedef struct Rex Rex;

/* NULL when the pattern is wrong or too big */
Rex *rex_new(const char *pattern, int no_case);
void rex_free(Rex *r);
/* The first match starting at byte `from` or later: 1 found, with where the whole match and each bracket
 * begin and end in bytes (-1 for a bracket that took no part), 0 none, -1 gave up as too slow. */
int rex_find(const Rex *r, const char *text, int from, int at[REX_GROUPS * 2]);
int rex_groups(const Rex *r); /* how many brackets */

#endif
