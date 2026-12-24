#ifndef DOCX_H
#define DOCX_H
int docx_load(const char *path);
int docx_insert(const char *path); /* the body of another document, put in at the caret */
int docx_save(const char *path);
int txt_load(const char *path);
int txt_save(const char *path);
/* for a tick box's field number: the number of the same box ticked the other way, and its new mark; 0 if it is
 * not a tick box */
int docx_tick(int field, unsigned *mark);
int docx_new_box(void);            /* the field number of a new, unticked tick box; 0 when there is no room */
int docx_field(const char *instr); /* a number for a field the text can come out of, or 0 */
int md_save(const char *path);     /* Markdown, to hand on: the document is not counted as saved by it */
extern const char *font_names[4];
#endif
