#!/usr/bin/env python3
"""pico-pxa: is the program on the screen? picture.py FILE.png SCALE X,Y=COLOUR [X,Y,W,H=COLOUR]...
FILE.png is a picture of rp2350-run, 640x480. SCALE is 2 for a program's screen of 320x240, 1.5 for 240x320. X and Y
are the program's, from the first dot that is not black. COLOUR is one of KBGCRMYW, each channel off or on. With W and
H one dot of that colour in there is enough. SPDX-License-Identifier: MIT"""
import struct
import sys
import zlib

d = open(sys.argv[1], 'rb').read()
assert d[:8] == b'\x89PNG\r\n\x1a\n' and d[24:29] == b'\x08\x02\0\0\0', 'not a picture of rp2350-run'
w, h = struct.unpack('>II', d[16:24])
if (w, h) != (640, 480):
    sys.exit(f'WRONG: the picture is {w}x{h}')
scale = float(sys.argv[2])
at, packed = 33, b''
while d[at + 4:at + 8] == b'IDAT':
    n = struct.unpack('>I', d[at:at + 4])[0]
    packed += d[at + 8:at + 8 + n]
    at += n + 12
rows = zlib.decompress(packed)
rows = [rows[y * (3 * w + 1) + 1:(y + 1) * (3 * w + 1)] for y in range(h)]     # filter 0 on every line
top = next((y for y in range(h) if any(rows[y])), None)
if top is None:
    sys.exit('WRONG: the picture is black')
left = min(next((x for x in range(w) if any(r[3 * x:3 * x + 3])), w) for r in rows)


def colour(x, y):
    x, y = int(left + scale * x), int(top + scale * y)
    p = rows[y][3 * x:3 * x + 3] if x < w and y < h else b''
    return 'KBGCRMYW'[(p[0] > 127) * 4 + (p[1] > 127) * 2 + (p[2] > 127)] if p else '?'


wrong = 0
for a in sys.argv[3:]:
    place, want = a.split('=')
    x, y, dx, dy = (*map(int, place.split(',')), 1, 1)[:4]
    seen = {colour(i, k) for i in range(x, x + dx) for k in range(y, y + dy)}
    if want not in seen:
        print(f'WRONG at {place}: {"".join(sorted(seen))} and not {want}')
        wrong += 1
if not wrong:
    print('the picture is right')
sys.exit(wrong)
