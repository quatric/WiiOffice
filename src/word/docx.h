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
/* the words along the head, or foot, of a page: its section's own where the file gave it one */
const char *docx_running(int page, int footer);
/* whether the paragraph after a section break goes to a new page */
int docx_starts_page(int para);
/* the paragraph that ends the section para is in, when that is not the last one; else -1 */
int docx_section_of(int para);
/* that section's own head, or foot, words from now on: the section break at end_para is rewritten */
int docx_set_running(int end_para, int footer, const char *text);
/* and the words it has at present */
const char *docx_section_running(int end_para, int footer);
/* what a drop-down list within a line offers; 0 when the field is not one */
int docx_choices(int field, char (*out)[64], int max);
/* for a date box: the same box saying it holds today; 0 when the field is not one */
int docx_dated(int field);
int docx_is_box(int field);        /* a fill-in box of any kind, not a field that works itself out */
int docx_new_box(void);            /* the field number of a new, unticked tick box; 0 when there is no room */
int docx_field(const char *instr); /* a number for a field the text can come out of, or 0 */
int md_save(const char *path);     /* Markdown, to hand on: the document is not counted as saved by it */
extern const char *font_names[4];
#endif
