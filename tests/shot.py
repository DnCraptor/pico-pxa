#!/usr/bin/env python3
"""A PNG from a picture of tests/m33/ce.c: shot.py FROM TO [LARGER]"""
import struct, sys, zlib
d = open(sys.argv[1], 'rb').read()
w, h = struct.unpack('<II', d[:8])
k = int(sys.argv[3]) if len(sys.argv) > 3 else 1
rows = bytearray()
for y in range(h):
    row = bytearray([0])
    for x in range(w):
        v = d[8 + (y * w + x) * 2] | d[9 + (y * w + x) * 2] << 8
        r, g, b = v >> 11, v >> 5 & 63, v & 31
        row += bytes([r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2]) * k
    rows += row * k
def chunk(t, b): return struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
open(sys.argv[2], 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w * k, h * k, 8, 2, 0, 0, 0))
                              + chunk(b'IDAT', zlib.compress(bytes(rows), 9)) + chunk(b'IEND', b''))
