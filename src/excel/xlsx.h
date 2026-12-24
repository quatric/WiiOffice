#ifndef XLSX_H
#define XLSX_H
int xlsx_load(const char *path);
int xlsx_save(const char *path);
int csv_load(const char *path);
#include "sheet.h"
int csv_save(const char *path);
/* one differently formatted stretch of a cell's text */
typedef struct {
    int start, len; /* bytes of the text */
    int own;        /* it has a format of its own; otherwise the cell's applies */
    u8 flags;       /* S_B, S_I, S_U, S_STRIKE */
    u32 color;      /* 0xRRGGBB, 0 for the cell's */
} RichRun;
/* the stretches of a cell whose text is still what the file formatted (Cell.rich); 0 when there are none to show */
int xlsx_rich_runs(int rich, const char *text, RichRun *out, int max);
/* into the open sheet at r, c, writing over what is there; rows filled, or -1 when the file cannot be read */
int csv_import(const char *path, Sheet *sh, int r, int c);
#endif
