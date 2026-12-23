#ifndef XLSX_H
#define XLSX_H
int xlsx_load(const char *path);
int xlsx_save(const char *path);
int csv_load(const char *path);
int csv_save(const char *path);
/* into the open sheet at r, c, writing over what is there; rows filled, or -1 when the file cannot be read */
int csv_import(const char *path, Sheet *sh, int r, int c);
#endif
