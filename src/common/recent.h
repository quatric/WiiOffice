#ifndef RECENT_H
#define RECENT_H

/* The Open lists: files used lately come first, the rest by name, and the keyboard can walk them. */
#define RECENT_ROWS 14

void recent_add(const char *dir, const char *path);
void recent_order(const char *dir, char names[][64], int n);
/* 1 when Enter picks the selected file */
int recent_key(int code, int n, int *sel);

#endif
