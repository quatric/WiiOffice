#pragma once
#include "sheet.h"

/* one sheet as a PDF file; 0 when it could not be written */
int sheet_pdf_save(Sheet *sh, const char *path);
