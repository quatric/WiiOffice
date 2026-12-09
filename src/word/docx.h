#ifndef DOCX_H
#define DOCX_H
int docx_load(const char *path);
int docx_save(const char *path);
int txt_load(const char *path);
int txt_save(const char *path);
extern const char *font_names[4];
#endif
