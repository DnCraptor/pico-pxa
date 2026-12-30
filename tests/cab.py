#!/usr/bin/env python3
"""pico-pxa: CABs for tests/ce/cab.c, as cabwiz makes them: cab.py FOLDER. plain.cab, zip.cab (MSZIP), xml.cab
(its shortcut is only in _setup.xml), and three that must not be installed: mips.cab, lzx.cab, broken.cab.
SPDX-License-Identifier: MIT"""
import struct, sys, zlib

def z(s): return s.encode('cp1251') + b'\0'
def table(rows, links=True, arch=2577):
    ids, strings = {}, b''
    def sid(s):
        nonlocal strings
        if s not in ids: ids[s] = len(ids) + 1; strings += struct.pack('<HH', ids[s], len(z(s))) + z(s)
        return ids[s]
    def spec(path): p = struct.pack('<%dH' % (len(path) + 1), *map(sid, path), 0); return struct.pack('<H', len(p)) + p
    dirs = b''.join(struct.pack('<H', i + 1) + spec(d) for i, d in enumerate(rows['dirs']))
    files = b''.join(struct.pack('<HHHIH', i + 1, d, i + 1, flags, len(z(n))) + z(n) for i, (d, n, flags, _) in enumerate(rows['files']))
    hives = b''.join(struct.pack('<HHH', i + 1, root, 0) + spec(p) for i, (root, p) in enumerate(rows['hives']))
    keys = b''.join(struct.pack('<HHHIH', i + 1, h, change, kind, len(z(n) + v)) + z(n) + v for i, (h, n, change, kind, v) in enumerate(rows['keys']))
    link = b''.join(struct.pack('<HHHHH', i + 1, 0, base, to, kind) + spec(p) for i, (base, to, kind, p) in enumerate(rows['links'] if links else []))
    app, maker = z(rows['app']), z(rows['maker'])
    at = [100 + len(app) + len(maker)]
    for part in (strings, dirs, files, hives, keys): at.append(at[-1] + len(part))
    body = app + maker + strings + dirs + files + hives + keys + link
    return struct.pack('<4sIIIIIIIIIII', b'MSCE', 0, 100 + len(body), 0, 1, arch, 3, 0, 100, 0, 0, 0) + struct.pack(
        '<6H', len(ids), len(rows['dirs']), len(rows['files']), len(rows['hives']), len(rows['keys']), len(rows['links']) if links else 0) + struct.pack(
        '<6I', *at) + struct.pack('<8H', 100, len(app), 100 + len(app), len(maker), 0, 0, 0, 0) + body

def check(p, s):
    n = len(p) & ~3
    for v, in struct.iter_unpack('<I', p[:n]): s ^= v
    return s ^ int.from_bytes(p[n:], 'big')
def cabinet(files, kind=0):
    """files: (name, data)"""
    data = b''.join(d for _, d in files)
    blocks, before = b'', b''
    parts = [data[i:i + 32768] for i in range(0, len(data), 32768)]
    for p in parts:
        q = p
        if kind & 15:
            c = zlib.compressobj(9, zlib.DEFLATED, -15, 9, zlib.Z_DEFAULT_STRATEGY, before) if before else zlib.compressobj(9, zlib.DEFLATED, -15)
            q = b'CK' + c.compress(p) + c.flush()
            before = p
        h = struct.pack('<HH', len(q), len(p))
        blocks += struct.pack('<I', check(h, check(q, 0))) + h + q
    names, off = b'', 0
    for n, d in files:
        names += struct.pack('<IIHHHH', len(d), off, 0, (2004 - 1980) << 9 | 5 << 5 | 17, 12 << 11 | 34 << 5, 0x20) + z(n)
        off += len(d)
    start = 36 + 8 + len(names)
    return struct.pack('<4sIIIIIBBHHHHH', b'MSCF', 0, start + len(blocks), 0, 44, 0, 3, 1, 1, len(files), 0, 1330, 0) + struct.pack('<IHH', start, len(parts), kind) + names + blocks

def big(n):                                     # the same in tests/ce/cab.c
    x, out = 1, bytearray()
    while len(out) < n:
        x = (x * 1103515245 + 12345) & 0xffffffff
        out += bytes([x >> 16 & 0xff]) * (1 + (x >> 28)) if x >> 27 & 1 else b'pico-pxa '
    return bytes(out[:n])

def rows(name):
    return dict(app=name, maker='pico-pxa', dirs=[['%CE2%'], ['%CE1%', 'cab ' + name], ['%InstallDir%', 'below', 'Данные']],
        files=[(2, 'big.bin', 0, big(100000)), (2, 'empty.txt', 0, b''), (3, 'Привет.txt', 0, b'hello\r\n'), (1, 'cab kept.txt', 0x10, b'new'), (1, 'cab absent.txt', 0x400, b'new')],
        hives=[(3, ['Software', 'pico-pxa', 'cab ' + name]), (1, ['.pxc'])],
        keys=[(1, 'where', 1, 0, z('%InstallDir%\\big.bin')), (1, 'plain', 0, 0, z('%CE1%')), (1, 'number', 0, 0x10001, struct.pack('<I', 0x12345678)), (1, 'bytes', 0, 1, b'\1\0\2'),
              (1, 'many', 1, 0x10000, z('%CE5%') + z('two') + b'\0'), (1, 'number', 0, 0x10003, struct.pack('<I', 7)), (2, '', 0, 0, z('pxcfile'))],
        links=[(11, 1, 1, ['cab', name + '.lnk']), (0, 0, 0, ['folder.lnk'])])
def packed(name, kind=0, xml=None, arch=2577):
    r = rows(name)
    files = [('CAB.000', table(r, not xml, arch))] + ([('_setup.xml', xml)] if xml else []) + [('00file.%03d' % (i + 1), f[3]) for i, f in reversed(list(enumerate(r['files'])))]
    return cabinet(files, kind)

XML = '''<wap-provisioningdoc><!-- <parm name="InstallDir" value="wrong" /> -->
<characteristic type="Install"><parm name="AppName" value="a &amp; b"/><parm name="InstallDir" value="%CE1%\\cab xml" translation="install" /></characteristic>
<characteristic type="FileOperation"><characteristic type="%CE11%\\cab" translation="install"><characteristic type="MakeDir" />
<characteristic type="xml.lnk" translation="install"><characteristic type="Shortcut"><parm name="Source" value="%InstallDir%\\big.bin" translation="install" /></characteristic></characteristic>
</characteristic></characteristic></wap-provisioningdoc>
'''.replace('\n', '\r\n').encode()

if __name__ == '__main__':
    z_cab = packed('zip', 1)
    all_ = { 'plain': packed('plain'), 'zip': z_cab, 'xml': packed('xml', 1, XML), 'mips': packed('mips', arch=4000), 'lzx': packed('lzx', 0x1503), 'broken': z_cab[:len(z_cab) // 2] + b'?' + z_cab[len(z_cab) // 2 + 1:] }
    for n, d in all_.items(): open('%s/%s.cab' % (sys.argv[1], n), 'wb').write(d)
