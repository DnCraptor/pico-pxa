#!/usr/bin/env python3
"""pico-pxa: makes src/ce/font_small.c, the system's font of 13 lines, out of DejaVu Sans.

    tools/font.py DejaVuSans.ttf > src/ce/font_small.c
    tools/font.py DejaVuSans.ttf PICTURE.png        what it looks like

DejaVu Sans at 10 dots is as wide as Tahoma at 11, for which most dialogs for Windows CE are made.
Needs Pillow. The font's license: LICENSES/dejavu.txt.
SPDX-License-Identifier: MIT
"""
import pathlib
import re
import sys
import unicodedata

from PIL import Image, ImageDraw, ImageFont

LINES, WIDE = 13, 14
# What the font's hints leave a blot, drawn by hand: the first line is where the text's top is
HAND = {
    'O': ['..###..', '.#...#.', '#.....#', '#.....#', '#.....#', '.#...#.', '..###..'],
    'D': ['#####..', '#....#.', '#.....#', '#.....#', '#.....#', '#....#.', '#####..'],
    'Q': ['..###..', '.#...#.', '#.....#', '#.....#', '#.....#', '.#...#.', '..###..', '....##.'],
    'X': ['#....#', '#....#', '.#..#.', '..##..', '.#..#.', '#....#', '#....#'],
    'У': ['#...#', '#...#', '.#.#.', '.#.#.', '..#..', '.#...', '##...'],
    '«': ['', '', '..#..#', '.#..#.', '#..#..', '.#..#.', '..#..#'],
    '»': ['', '', '#..#..', '.#..#.', '..#..#', '.#..#.', '#..#..'],
    '№': ['#...#....', '##..#.##.', '#.#.##..#', '#.#.##..#', '#..##.##.', '#...#....', '#...#.###'],
    '%': ['.##...#.', '#..#.#..', '.##.#...', '...#....', '..#.##..', '.#.#..#.', '#...##..'],
    'м': ['', '', '#...#', '##.##', '#.#.#', '#...#', '#...#'],
}
HAND['О'], HAND['Х'] = HAND['O'], HAND['X']
CP = ''.join(chr(c) if 32 <= c < 127 else ' ' for c in range(128)) + bytes(range(128, 256)).decode('cp866')
# What the TrueType fonts in the flash have besides: tools/fonts.py's list
RANGES = re.search(r'RANGES = """(.*?)"""', pathlib.Path(__file__).with_name('fonts.py').read_text(), re.S)[1]
MORE = ''.join(sorted({chr(c) for r in RANGES.split() for c in range(int(r.split('-')[0], 16), int(r.split('-')[-1], 16) + 1)} - set(CP) - {'\xad'}))


def glyphs(name, characters):
    f = ImageFont.truetype(name, 10)
    for c in characters:
        im = Image.new('1', (WIDE + 2, LINES), 0)
        d = ImageDraw.Draw(im)
        d.fontmode = '1'
        d.text((1, 0), c, font=f, fill=1)
        wide = round(f.getlength(c))
        plain = unicodedata.normalize('NFD', c)[0] if c not in HAND else ''
        if plain in HAND and len(unicodedata.normalize('NFD', c)) == 2:             # by hand, with the accent as it comes
            _, wide, rows = by_hand[plain]
            drawn = [sum(1 << x for x in range(WIDE + 2) if im.getpixel((x, y))) >> 1 for y in range(LINES)]
            yield c, wide, drawn[:3] + rows[3:10] + drawn[10:]
            continue
        if c in HAND:                                       # capital letters begin in line 3
            rows = [sum(1 << i for i, k in enumerate(r) if k == '#') for r in HAND[c]]
            stem = c in 'D№м'                               # an upright line at the left keeps a column free before it, a round one does not
            rows = [0] * 3 + [r << 1 + stem for r in rows] + [0] * (LINES - 3 - len(rows))
            wide = max(len(r) for r in HAND[c]) + 1 + stem
        else:
            rows = [sum(1 << x for x in range(WIDE + 2) if im.getpixel((x, y))) for y in range(LINES)]
        ink = 0
        for r in rows:
            ink |= r
        # Every glyph begins at its first column with ink or one after it, so that none goes to the left of its place
        first = (ink & -ink).bit_length() - 1 if ink else 1
        rows = [r >> min(first, 1) for r in rows]
        by_hand[c] = c, wide, rows
        yield c, wide, rows


by_hand = {}


def main():
    g = list(glyphs(sys.argv[1], CP))
    more = list(glyphs(sys.argv[1], MORE))
    if len(sys.argv) > 2:
        k = 4
        g += more
        im = Image.new('RGB', (32 * WIDE * k, (len(g) + 31) // 32 * (LINES + 3) * k), 'white')
        d = ImageDraw.Draw(im)
        for i, (c, wide, rows) in enumerate(g):
            x, y = i % 32 * WIDE, i // 32 * (LINES + 3)
            d.rectangle([x * k, y * k, (x + wide) * k - 1, (y + LINES) * k - 1], fill='#dde8ff')
            for r, bits in enumerate(rows):
                for b in range(16):
                    if bits >> b & 1:
                        d.rectangle([(x + b) * k, (y + r) * k, (x + b + 1) * k - 1, (y + r + 1) * k - 1], fill='black')
        im.save(sys.argv[2])
        return
    print('/*\n * pico-pxa: the system\'s font: 13 lines, the characters of code page 866 and some more, each as wide as it is.\n'
          ' * Made by tools/font.py from DejaVu Sans; its license: LICENSES/dejavu.txt.\n */\n#include "gwe.h"\n')
    print('const uint8_t ce_font_small_width[256] = {')
    for i in range(0, 256, 32):
        print('    ' + ' '.join(f'{w},' for _, w, _ in g[i:i + 32]))
    print('};\n/* Bit 0 on the left */\nconst uint16_t ce_font_small[256][13] = {')
    for i, (c, _, rows) in enumerate(g):
        print('    { ' + ', '.join(f'{r:#x}' if r else '0' for r in rows) + ' },' + f'  /* {i:02x} */')
    print('};\n/* The rest of what the TrueType fonts have: by the character */')
    print(f'const uint32_t ce_font_small_more_n = {len(more)};\nconst ce_small_t ce_font_small_more[{len(more)}] = {{')
    for c, wide, rows in more:
        print(f'    {{ {ord(c):#x}, {wide}, {{ ' + ', '.join(f'{r:#x}' if r else '0' for r in rows) + ' } },')
    print('};')


main()
