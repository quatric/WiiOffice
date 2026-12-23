# WiiOffice

Word, Excel and PowerPoint-style apps for the Nintendo Wii, written in C for devkitPPC / libogc2.

| App | Formats |
|---|---|
| WiiWord | `.docx`, `.txt` |
| WiiExcel | `.xlsx`, `.csv` |
| WiiPoint | `.pptx` |

Input: Wii Remote pointer, USB keyboard/mouse, and an on-screen keyboard
(libwiiinput, libwiiosk). Updates come from GitHub releases (libwiiupdate).

## Features

- **All apps:** ribbon tabs, templates under File > New, save/open on the SD card, AutoRecover, keyboard shortcuts (F1 or the ? button lists them), in-app updates.
- **Word:** Hyperlinks (Insert > Link, Ctrl+K), hanging indents, box borders around paragraphs, small capitals, text watermarks, curly quotes and lists that start themselves as you type, styles, lists, margins and paragraph spacing, symbols, highlight, superscript and subscript, two-column pages, format painter, change case, find and replace (all at once or one match at a time), go to page, page numbers and headers, line numbers in the margin, a ruler, PNG and JPEG pictures, AutoCorrect, tables (and text to table and back), line spacing, indents, a headings menu, moving paragraphs, word and selection counts, a table of contents from the headings, cover and blank pages, inserting a text file, sorting paragraphs, a horizontal line under a paragraph, first-line indent with Tab, nested lists with Tab and Shift+Tab, formatting marks, page colour and border, table columns, footer text, All Caps, comments with their authors, triple-click to select a paragraph, symbol AutoCorrect, match case and whole words in Find, paragraph shading. Also a title page without header or number, double underline, readability scores in Word Count, a Whole Page zoom and the A5 page size. File > Export PDF makes a PDF of the pages (Western characters).
- **Excel:** Hyperlinks (Insert > Link), Flash Fill, centring text across a selection, highlighting repeated values, Format Painter, argument hints as you type a formula, the fill handle (drag any way to carry on numbers, days and months; double-click to fill beside data), dragging a selection by its border to move it, inserting and deleting single cells with the rest shifting, Ctrl+click to format or total several ranges, PNG and JPEG pictures on a sheet (move, resize, saved in the .xlsx), budget, invoice, grade book, timesheet and loan templates, about 220 functions suggested as you type (Tab takes one), time, scientific, long date and fraction formats, column, bar, line, area, pie, doughnut and scatter charts with their own titles and values, sorting, find and replace (match case, whole cell, all at once or one at a time), symbols, go to cell, fill series, remove duplicates, text to columns, named ranges, drop-down lists, a view of the formulas, zoom to the selection, sheet tab colours, strikethrough, format as table, a choice of borders, clearing contents or formats, text sizes and vertical alignment, double-click to fit a column, paste special (values, formatting, transposed, add, subtract, multiply, divide, link, column widths), fit column width, freeze panes, data bars, colour scales and greater/less-than highlighting, AutoComplete, line breaks in a cell with Alt+Enter, typed dates and times, merged cells, cell comments, cell indent, shrink to fit, paste formatting, hidden rows, columns and sheets, duplicate sheet, importing a CSV file into the open sheet, cell styles, filtering, moving sheets by dragging their tabs, Goal Seek, fill a selection with Ctrl+Enter, selection totals in the status bar. Data tools include Trim Spaces, deleting blank rows and Subtotal (press it again to remove the totals); highlight rules include top or bottom 10, blank and unique cells; Paste Special can skip blanks; functions include complex numbers, Bessel functions and the database statistics. LET names values within a formula. WRAPROWS, WRAPCOLS, EXPAND and ARRAYTOTEXT reshape lists. Trace outlines what a cell reads and what reads it. Data > Summary totals a table by category on a new sheet. A cell can be limited to numbers in a range (Data > List, "1..10"). MAP, REDUCE, SCAN, BYROW, BYCOL and MAKEARRAY take a LAMBDA. Formulas take inline lists such as {2,4,8} and arithmetic over whole ranges, as in SUMPRODUCT((A1:A9>5)*B1:B9). FILTER, SORT, UNIQUE, TRANSPOSE, MMULT, MINVERSE, MUNIT, SEQUENCE, TAKE, DROP, CHOOSECOLS, CHOOSEROWS, HSTACK, VSTACK, TOCOL, TOROW, TEXTSPLIT, SORTBY, FREQUENCY, LINEST, LOGEST and MODE.MULT feed their results to other functions. Formulas > Spill Out lays such a result into the neighbouring cells. File > Export PDF makes a PDF of the sheet, charts and pictures included, or of just its print area, with chosen header rows repeated on every page, portrait or landscape, and shrunk to take every column if you like (View > Print Area).
- **PowerPoint:** Web addresses on objects (Insert > Edit v > On click in the show), gradient slide backgrounds, dashed and dotted outlines, clear formatting, changing the layout of a slide, grouping objects, Format Painter, changing one shape into another, selecting text inside a box (drag or Shift+arrows) to copy, cut, paste or type over, selecting several objects (drag a box, Ctrl+A or Shift+click) to move, format or delete together, spacing them out evenly or matching their sizes, an end-of-show screen, pitch, report, quiz, project update and lesson plan templates, themes, shapes, PNG and JPEG pictures, numbered lists, dragging thumbnails to reorder slides, slide sorter, find and replace (all at once or one box at a time), symbols, fade, push, wipe, cover, zoom and split transitions, slide show with laser pointer, pen, auto advance, looping, blank screen and timer, speaker notes, appear-on-click objects, hidden slides, tables, object alignment and keyboard resizing, next-slide preview beside the notes, slide numbers, a footer, an agenda slide built from the titles, slides from a text outline and export back to one, copying formatting from one object to another, centre guides while dragging, a snapping grid, 16:9 or 4:3 slide size, Fly In animation, shape shadows, the date on slides, block arrow, chevron, parallelogram and callout shapes, strikethrough, line spacing and top, middle or bottom text, shape flipping. Also Bring Forward and Send Backward, cross and heart shapes, a Blinds transition, Fast, Medium and Slow transition speeds, timing that moves each slide on by itself (set by hand or by rehearsing), resetting a slide to its layout and a see-all-slides grid in the show. A highlighter in the slide show (H, or press 2 twice). Insert > Diagram adds a process, hierarchy, list, matrix or pyramid, or turns a selected bullet list into one. A shape can jump to another slide when clicked in the show (Edit > On click). Photo album makes a slide for each picture in the folder. Pictures rotate in quarter turns (Edit > Rotate picture). File > Export PDF makes a page per slide, Notes PDF puts each slide over its speaker notes, and Handouts PDF puts six to a page.
- **All three:** the Open list puts recently used files first and can be driven with the arrow keys and Enter. Alt+letter switches ribbon tabs and Ctrl+F1 folds the ribbon in Excel and PowerPoint.

Files from Microsoft Office and elsewhere: newer function names such as XLOOKUP and STDEV.S, CSV files separated by commas, semicolons or tabs, grouped shapes, the text of Word text boxes, footnotes and endnotes (numbered and listed at the end), and accented letters are read correctly.

To insert a picture, put the `.png` or `.jpg` file in the app's folder (`/WiiWord` or `/WiiPoint`) on the SD card, then Insert > Picture. AutoRecover copies are written every two minutes to `AutoRecover.docx`, `.xlsx` or `.pptx` in the app's folder.

## Build

Needs devkitPPC, libogc2 and the portlibs freetype, expat, zlib, png, jpeg, bz2, brotli.

```
export DEVKITPRO=/opt/devkitpro DEVKITPPC=/opt/devkitpro/devkitPPC
make libs        # build the vendored libraries once
make bundle      # one app with a launcher -> dist/apps/WiiOffice
make suite       # three separate apps     -> dist/apps/{WiiWord,WiiExcel,WiiPoint}
make APP=excel   # a single app (word | excel | ppt)
```

Copy a folder from `dist/apps/` to `/apps/` on the SD card.

## Limitations

- Tested in Dolphin only; not checked against real Office.
- PowerPoint: one text format per paragraph; charts and most animations are dropped (tables, appear-on-click and slide transitions are kept); PNG and JPEG pictures are drawn, other kinds are kept but shown as placeholders.
- Excel: about 220 functions; others evaluate to an error.
