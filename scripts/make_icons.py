#!/usr/bin/env python3
"""Makes the Homebrew Channel icons: the mark | the app's name.

usage: make_icons.py [font file]    (needs Pillow and Rodin NTLG Bold)
"""
import os
import sys
from pathlib import Path

if len(sys.argv) > 1:
    os.environ["BANNER_FONT"] = sys.argv[1]
sys.dont_write_bytecode = True
from PIL import Image, ImageDraw, ImageFont

from lockup import FONT, lockup, trim

META = Path(__file__).resolve().parent.parent / "meta"
WORD, EXCEL, POINT = ((43, 87, 154), "W"), ((33, 115, 70), "X"), ((210, 71, 38), "P")


def tile(colour, letter, side):
    """A document tile: a rounded square with its letter."""
    out = Image.new("RGBA", (side, side))
    d = ImageDraw.Draw(out)
    d.rounded_rectangle([0, 0, side - 1, side - 1], side // 6, fill="white")
    edge = side // 20
    d.rounded_rectangle([edge, edge, side - 1 - edge, side - 1 - edge], side // 8, fill=colour)
    font = ImageFont.truetype(FONT, side * 62 // 100)
    d.text((side / 2, side / 2), letter, font=font, fill="white", anchor="mm")
    return out


def cluster():
    """The three tiles together, Word in front."""
    out = Image.new("RGBA", (1000, 990))
    for (colour, letter), at in ((EXCEL, (0, 0)), (POINT, (440, 0)), (WORD, (220, 430))):
        out.alpha_composite(tile(colour, letter, 560), at)
    return trim(out)


lockup(128, 48, cluster(), ("Wii", "Office"), tight=True).save(META / "icon.png")
for app, one in (("Word", WORD), ("Excel", EXCEL), ("Point", POINT)):
    lockup(128, 48, tile(*one, 600), ("Wii", app), tight=True).save(META / f"Wii{app}.png")
