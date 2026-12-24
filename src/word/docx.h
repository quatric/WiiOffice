#ifndef DOCX_H
#define DOCX_H
int docx_load(const char *path);
int docx_insert(const char *path); /* the body of another document, put in at the caret */
int docx_save(const char *path);
int txt_load(const char *path);
int txt_save(const char *path);
int docx_field(const char *instr); /* a number for a field the text can come out of, or 0 */
int md_save(const char *path);     /* Markdown, to hand on: the document is not counted as saved by it */
extern const char *font_names[4];
#endif
