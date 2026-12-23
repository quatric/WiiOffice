/* Spelling against the word list in the app's folder (words.txt: lower case, one a line, in byte order). */
#ifndef SPELL_H
#define SPELL_H

#define SPELL_LEN 48 /* longer words are let through */

void spell_set_file(const char *path);
int spell_load(void); /* 0 when the list can't be read */
/* 1 when the word, as typed, needs no attention */
int spell_ok(const char *word);
void spell_ignore(const char *word); /* for as long as the app is open */
/* words one slip away from this one, written as it was; how many */
int spell_suggest(const char *word, char out[][SPELL_LEN], int max);

#endif
