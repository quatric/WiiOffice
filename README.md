# WiiOffice

Word, Excel and PowerPoint-style apps for the Nintendo Wii, written in C for devkitPPC / libogc2.

| App | Formats |
|---|---|
| WiiWord | `.docx`, `.txt` |
| WiiExcel | `.xlsx`, `.csv` |
| WiiPoint | `.pptx` |

Input: Wii Remote pointer, USB keyboard/mouse, and an on-screen keyboard
(libwiiinput, libwiiosk). Updates come from GitHub releases (libwiiupdate).

## Printing

All three apps print to a network printer, from File > Print or Ctrl+P, in
color or black and white. The print screen finds printers on the network (or
takes an IP address) and sets paper size, copies and pages.

## Screenshots

<table>
  <tr>
    <td><img src="docs/screenshots/launcher.png" alt="Launcher" width="100%"><br><sub>Launcher</sub></td>
    <td><img src="docs/screenshots/wiiword.png" alt="WiiWord" width="100%"><br><sub>WiiWord</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/wiiexcel.png" alt="WiiExcel" width="100%"><br><sub>WiiExcel</sub></td>
    <td><img src="docs/screenshots/wiipoint.png" alt="WiiPoint" width="100%"><br><sub>WiiPoint</sub></td>
  </tr>
</table>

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

- Not yet tested on hardware or in Dolphin; not checked against real Office.
- PowerPoint: one text format per paragraph; tables, charts and animations are dropped; pictures are kept but drawn as placeholders.
- Excel: about 60 functions; others evaluate to an error.

---

More open-source projects from [quatric software](https://quatricsoftware.com/).
