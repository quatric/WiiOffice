/* Spelling against the word list in the app's folder (words.txt: lower case, one a line, in byte order). */
#ifndef SPELL_H
#define SPELL_H

#define SPELL_LEN 48 /* longer words are let through */

void spell_set_file(const char *path);
int spell_load(void);  /* 0 when the list can't be read */
int spell_ready(void); /* the list has been read */
/* 1 when the word, as typed, needs no attention */
int spell_ok(const char *word);
void spell_ignore(const char *word); /* for as long as the app is open */
/* for good: kept in userwords.txt beside the list; 0 if it could not be written there */
int spell_add(const char *word);
/* words one slip away from this one, written as it was; how many */
int spell_suggest(const char *word, char out[][SPELL_LEN], int max);

/* The next word from byte `from` of a line of UTF-8 text that the list doesn't have: 1, with where it starts and
 * ends and the word itself. Words in other alphabets and web and mail addresses are passed over. */
int spell_next(const char *text, int from, int *start, int *end, char word[SPELL_LEN]);

#endif
