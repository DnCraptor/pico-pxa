#!/usr/bin/env python3
"""pico-pxa: is what ce/wave.c has played the sound that it wrote? wav.py FILE.wav [NEAR], a recording by m33/ce.c or rp2350-run.
Every sample is compared. Two PWM outputs have coarser steps, and a middle that is not quite 0: NEAR is by how much a sample may differ then. SPDX-License-Identifier: MIT"""
import struct
import sys

d = open(sys.argv[1], 'rb').read()
assert d[:4] == b'RIFF' and struct.unpack('<I', d[40:44])[0] == len(d) - 44, 'not a whole WAV file'
got = list(struct.iter_unpack('<hh', d[44:]))
RATE, OUT = 22050, 44100
NEAR = int(sys.argv[2]) if len(sys.argv) > 2 else 0
if NEAR:
    zero = got[0]                               # it starts with silence
    assert max(map(abs, zero)) <= NEAR, 'the middle is not near 0'
    got = [(a - zero[0], b - zero[1]) for a, b in got]
loud = lambda x: max(map(abs, x)) > NEAR


def tdiv(a, b):                                 # C's division
    return int(a / b)


def out_of(frames, rate):                       # as src/ce/wave.c: a line between each two frames
    step, phase, r = (rate << 16) // OUT, 0x10000, []
    it, before, now, left = iter(frames), (0, 0), (0, 0), 2
    while left:
        while phase >= 0x10000:
            before, now, phase = now, next(it, None), phase - 0x10000
            if now is None:
                now, left = (0, 0), left - 1
        r.append(tuple(b + ((n - b) * (phase >> 1) >> 15) for b, n in zip(before, now)))
        phase += step
    return r


def at(what, start, name):                      # where it is, every sample of it
    first = next(i for i, x in enumerate(what) if loud(x))
    k = next((i for i in range(start, len(got)) if loud(got[i])), None)
    assert k is not None, name + ' is not there'
    k -= first
    part = got[k:k + len(what)]
    bad = [i for i, (a, b) in enumerate(zip(part, what)) if max(abs(a[0] - b[0]), abs(a[1] - b[1])) > NEAR]
    assert len(part) == len(what) and not bad, f'{name}: {len(bad)} of {len(what)} samples are wrong, the first {bad[:1]}'
    return k + len(what)


tune = [262, 330, 392, 523, 392, 330, 262, 0, 294, 349, 440, 587, 440, 349, 294, 0]
frames = []
for i in range(40):
    hz, n, a = tune[i % 16], RATE // 10, 0
    for k in range(n):
        v = 0x7fff - (a & 0x7fff) if a & 0x8000 else a & 0x7fff
        v = tdiv((v - 0x4000) * (n - k), n) if hz else 0
        frames.append((v, v))
        a += hz * 65536 // RATE
end = at(out_of(frames, RATE), 0, 'the tune')
square = lambda half, n: [((8192 if i // half % 2 else -8192),) * 2 for i in range(n)]
end = at(out_of(square(4, 800) + square(8, 400) * 3, 8000), end, 'the tones')
rest = got[end:]
assert max(abs(a) for a, _ in rest) <= 12288 + NEAR and abs(max(abs(b) for _, b in rest) - 8192) <= NEAR, 'the two devices'
assert sum(1 for a, b in rest if a != b) > 5000, 'the first of the two'
print('every sample is right' + f' to {NEAR} of 32768' * (NEAR > 0))
