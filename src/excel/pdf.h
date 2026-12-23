#pragma once
#include "pdfw.h"
#include "sheet.h"

/* one sheet as a PDF file; 0 when it could not be written */
/* chart draws a chart or picture at the origin in screen pixels; pics lists the pictures it may use */
int sheet_pdf_save(Sheet *sh, const char *path, void (*chart)(PdfOut *, Chart *, float, float), const PdfPic *pics,
                   int npics);
/* every sheet that is not hidden, one after another, each with a bookmark */
int book_pdf_save(const char *path, void (*chart)(PdfOut *, Chart *, float, float), const PdfPic *pics, int npics);
