#ifndef RECENT_H
#define RECENT_H

/* The Open lists: files used lately come first, the rest by name, and the keyboard can walk them. */
#define RECENT_ROWS 14

void recent_add(const char *dir, const char *path);
void recent_order(const char *dir, char names[][64], int n);
/* A choice that is kept between sessions, as a file that is there while the thing is switched off */
int pref_off(const char *dir, const char *name);
void pref_set_off(const char *dir, const char *name, int off);
/* a screenful on (dir 1) or back (-1), for a pointer that cannot scroll the list */
void recent_page(int dir, int n, int *sel);
/* 1 when Enter picks the selected file; a letter or digit jumps to the next name that starts with it */
int recent_key(int code, int ch, char names[][64], int n, int *sel);

#endif
