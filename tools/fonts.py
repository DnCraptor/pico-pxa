#!/usr/bin/env python3
"""pico-pxa: the TrueType fonts in the flash, src/ce/fonts/*.ttf, out of Arimo, Cousine and Tinos, which are as
wide as Arial, Courier New and Times New Roman: only the characters that Western, Central European, Greek and
Cyrillic text needs, with their instructions, about 70 KB each.

    pip install fonttools
    tools/fonts.py FOLDER       where Arimo-Regular.ttf, Arimo-Bold.ttf, Cousine-Regular.ttf and Tinos-Regular.ttf
                                are, for example out of Debian's package fonts-croscore

SPDX-License-Identifier: MIT (this script; the fonts: LICENSES/OFL-1.1.txt)
"""
import pathlib
import sys

from fontTools import subset
from fontTools.ttLib import TTFont, newTable

FONTS = {"sans": "Arimo-Regular", "sans-bold": "Arimo-Bold", "mono": "Cousine-Regular", "serif": "Tinos-Regular"}
RANGES = """20-7E A0-17F 192 2C6 2C7 2D8-2DD 384-38A 38C 38E-3A1 3A3-3CE 400-45F 490 491 2010-2015 2018-201E 2020-2022 2026 2030 2032
2033 2039 203A 2044 20AC 2116 2122 2190-2195 21A8 2202 2206 220F 2211 2212 2215 2219 221A 221E 221F 2229 222B 2248 2260 2261 2264 2265
2302 2310 2320 2321 2500-256C 2580-2593 25A0 25A1 25AA-25AC 25B2 25BA 25BC 25C4 25CA 25CB 25CF 25D8 25D9 25E6 263A-263C 2640 2642 2660
2663 2665 2666 266A 266B FB01 FB02"""


def characters():
    for r in RANGES.split():
        first, _, last = r.partition("-")
        yield from range(int(first, 16), int(last or first, 16) + 1)


def main():
    source = pathlib.Path(sys.argv[1])
    to = pathlib.Path(__file__).resolve().parent.parent / "src" / "ce" / "fonts"
    to.mkdir(exist_ok=True)
    for name, original in FONTS.items():
        o = subset.Options()
        o.layout_features = []
        o.notdef_outline = True
        o.name_IDs = [0, 1, 2, 3, 4, 5, 6, 13, 14]
        o.name_languages = [0x409]
        o.drop_tables += ["GPOS", "GSUB", "GDEF", "kern", "DSIG", "hdmx", "VDMX", "LTSH", "meta"]
        o.recalc_timestamp = False
        font = TTFont(source / (original + ".ttf"), recalcTimestamp=False)
        s = subset.Subsetter(o)
        s.populate(unicodes=characters())
        s.subset(font)
        gasp = newTable("gasp")                 # up to 13 pixels black and white, larger ones smooth
        gasp.version = 0
        gasp.gaspRange = {13: 1, 0xFFFF: 3}
        font["gasp"] = gasp
        font.save(to / (name + ".ttf"))
        print(name, (to / (name + ".ttf")).stat().st_size, "bytes,", font["maxp"].numGlyphs, "glyphs")


main()
