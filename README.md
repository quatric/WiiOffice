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

- **All apps:** ribbon tabs, templates under File > New, save/open on the SD card, in-app updates.
- **Word:** styles, lists, margins and paragraph spacing, symbols, find and replace (Ctrl+F/G/H), word count.
- **Excel:** about 60 functions, charts, sorting, find (Ctrl+F), selection totals in the status bar.
- **PowerPoint:** themes, shapes, fade/push/wipe transitions, slide show with laser pointer and timer.

## Build

Needs devkitPPC, libogc2 and the portlibs freetype, expat, zlib, png, bz2, brotli.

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
- PowerPoint: one text format per paragraph; tables, charts and animations are dropped (slide transitions are kept); pictures are kept but drawn as placeholders.
- Excel: about 60 functions; others evaluate to an error.
