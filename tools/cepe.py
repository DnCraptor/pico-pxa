#!/usr/bin/env python3
"""pico-pxa: makes a Windows CE program (ARM PE) out of C sources, with arm-none-eabi-gcc.

    tools/cepe.py -o hello.exe hello.c              linked at 0x00010000, no relocations (usual on CE)
    tools/cepe.py -o hello.exe --reloc hello.c      with relocations: it can be loaded anywhere
    tools/cepe.py -o hello.exe --rc hello.rc hello.c        with resources (needs MinGW's windres)

Whatever the sources leave undefined is imported from COREDLL.dll, commctrl.dll or aygshell.dll by
ordinal (src/ce/*_ord.h), or from COREDLL.dll by name if its ordinal is not known.
apcs-gnu is the calling convention nearest to Microsoft's: 64-bit arguments start at any register.
For tests: a program for a real device wants a real tool chain.
SPDX-License-Identifier: MIT
"""
import argparse, os, re, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
CC = 'arm-none-eabi-'
RC = 'x86_64-w64-mingw32-windres'
BASE = 0x10000
DLLS = ['COREDLL.dll', 'commctrl.dll', 'aygshell.dll']

LD = '''
ENTRY(%(entry)s)
SECTIONS {
    __ImageBase = %(base)#x;
    . = __ImageBase + 0x1000;
    .text  : { *(.text .text.*) }
    . = ALIGN(0x1000);
    .rdata : { *(.rodata .rodata.*) . = ALIGN(4); __imports = .; . += %(import_bytes)d; }
    . = ALIGN(0x1000);
    .data  : { *(.iat) *(.data .data.*) . = ALIGN(4); LONG(0) }
    .bss   : { *(.bss .bss.* COMMON) . = ALIGN(4); }
    __end = .;
    /DISCARD/ : { *(.ARM.*) *(.comment) *(.note*) }
}
'''


def run(*a):
    r = subprocess.run(a, stdout=subprocess.PIPE, text=True)
    return r.stdout if not r.returncode else sys.exit(1)


class Elf:
    def __init__(self, name):
        d = self.d = open(name, 'rb').read()
        shoff, = struct.unpack_from('<I', d, 32)
        n, stri = struct.unpack_from('<HH', d, 48)
        self.sh = [struct.unpack_from('<10I', d, shoff + i * 40) for i in range(n)]
        names = self.sh[stri][4]
        self.name = [d[names + s[0]:].split(b'\0')[0].decode() for s in self.sh]
        self.entry, = struct.unpack_from('<I', d, 24)
        self.sym = {}
        for s in self.sh:
            if s[1] == 2:
                strs = self.sh[s[6]][4]
                for o in range(s[4], s[4] + s[5], 16):
                    nm, v = struct.unpack_from('<II', d, o)
                    self.sym[d[strs + nm:].split(b'\0')[0].decode()] = v

    def section(self, name):
        s = self.sh[self.name.index(name)]
        return s[3], s[5], bytearray(self.d[s[4]:s[4] + s[5]]) if s[1] != 8 else bytearray()

    def abs32(self):
        """Addresses of all absolute words."""
        out = set()
        for i, s in enumerate(self.sh):
            if s[1] == 9 and self.sh[s[7]][2] & 2:
                for o in range(s[4], s[4] + s[5], 8):
                    where, info = struct.unpack_from('<II', self.d, o)
                    kind = info & 0xff
                    if kind == 2:
                        out.add(where)
                    elif kind in (43, 44, 47, 48):
                        sys.exit('MOVW/MOVT: not for ARMv5')
        return out


def resources(name, rva):
    """The section .rsrc: directories for the kind, the name and the language of each."""
    d, tree, at = open(name, 'rb').read(), {}, 0
    while at < len(d):
        size, head = struct.unpack_from('<II', d, at)
        o, key = at + 8, []
        for _ in range(2):
            v, w = struct.unpack_from('<HH', d, o)
            if v == 0xffff:
                key.append((1, w))
                o += 4
            else:
                n = o
                while d[n:n + 2] != b'\0\0':
                    n += 2
                key.append((0, d[o:n].decode('utf-16-le').upper()))
                o = n + 2
        lang, = struct.unpack_from('<H', d, ((o + 3) & ~3) + 6)
        if size:
            tree.setdefault(key[0], {}).setdefault(key[1], {})[1, lang] = d[at + head:at + head + size]
        at = (at + head + size + 3) & ~3
    out, data = bytearray(), []

    def put(node):
        here = len(out)
        out.extend(struct.pack('<IIHHHH', 0, 0, 0, 0, sum(not k[0] for k in node), sum(k[0] for k in node)) + bytes(8 * len(node)))
        for i, k in enumerate(sorted(node)):
            v = k[1]
            if not k[0]:
                v = len(out) | 1 << 31
                out.extend(struct.pack('<H', len(k[1])) + k[1].encode('utf-16-le'))
                out.extend(bytes(-len(out) % 4))
            if isinstance(node[k], dict):
                to = put(node[k]) | 1 << 31
            else:
                to = len(out)
                data.append((to, node[k]))
                out.extend(bytes(16))
            struct.pack_into('<II', out, here + 16 + i * 8, v, to)
        return here
    put(tree)
    for to, b in data:
        struct.pack_into('<II', out, to, rva + len(out), len(b))
        out.extend(b + bytes(-len(b) % 4))
    return bytes(out)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('-o', required=True)
    p.add_argument('--reloc', action='store_true')
    p.add_argument('--by-name', action='store_true', help='import by name, as cegcc does')
    p.add_argument('--entry', default='WinMainCRTStartup')
    p.add_argument('--cflags', default='')
    p.add_argument('--rc', help='its resources')
    p.add_argument('src', nargs='+')
    a = p.parse_args()
    ords, dll_of = {}, {}
    for dll in reversed(DLLS):
        for m in re.finditer(r'^ORD\((\d+), (\w+)\)', open(HERE + '/../src/ce/' + dll[:-4].lower() + '_ord.h').read(), re.M):
            ords[m[2]], dll_of[m[2]] = int(m[1]), dll
    with tempfile.TemporaryDirectory() as t:
        run(CC + 'gcc', '-marm', '-march=armv5te', '-mfloat-abi=soft', '-mabi=apcs-gnu', '-O2', '-Wall', '-fshort-wchar', '-ffreestanding',
            '-fno-asynchronous-unwind-tables', '-nostdlib', '-r', *a.cflags.split(), *a.src, '-lgcc', '-o', t + '/a.o')
        need = sorted((l.split()[-1] for l in run(CC + 'nm', '-u', t + '/a.o').splitlines()), key=lambda n: (DLLS.index(dll_of.get(n, DLLS[0])), n))
        dlls = [(d, [n for n in need if dll_of.get(n, DLLS[0]) == d]) for d in DLLS]
        dlls = [d for d in dlls if d[1]] or dlls[:1]
        named = {n for n in need if a.by_name or n not in ords}
        with open(t + '/i.S', 'w') as f:                # thunks as Microsoft's linker makes them
            for d, names in dlls:
              for n in names:
                f.write(f' .section .text.thunk,"ax"\n .arm\n .global {n}\n .type {n},%function\n{n}: ldr ip,1f\n ldr pc,[ip]\n1: .word __imp_{n}\n')
                f.write(f' .section .iat,"aw"\n .global __imp_{n}\n__imp_{n}: .word 0\n')
              f.write(f' .section .iat,"aw"\n .global __iat_end{d[:-4]}\n__iat_end{d[:-4]}: .word 0\n')
        size = 20 + sum(20 + (len(names) + 1) * 4 + 16 for _, names in dlls) + sum(len(n) + 4 for n in named)
        open(t + '/ld', 'w').write(LD % dict(entry=a.entry, base=BASE, import_bytes=size))
        run(CC + 'gcc', '-marm', '-march=armv5te', '-Wa,-meabi=gnu', '-nostdlib', '-Wl,-q,--no-warn-rwx-segments,-T,' + t + '/ld', t + '/a.o', t + '/i.S', '-o', t + '/a.elf')
        e = Elf(t + '/a.elf')
        end = sum(e.section('.bss')[:2])
        rsrc = (end + 0xfff) & ~0xfff
        if a.rc:
            run(RC, '-O', 'res', a.rc, t + '/a.res')
            res = resources(t + '/a.res', rsrc - BASE)
            end = rsrc + len(res)

    text, rdata, data, bss = (e.section(s) for s in ('.text', '.rdata', '.data', '.bss'))
    imp = e.sym['__imports']
    b = bytearray(size)
    at, tables = 20 * (len(dlls) + 1), []
    for d, names in dlls:                               # the descriptors, the lists, then the strings
        tables.append(at)
        at += (len(names) + 1) * 4
    first = None
    for k, (d, names) in enumerate(dlls):
        iat = e.sym['__imp_' + names[0]] if names else e.sym['__iat_end' + d[:-4]]
        first = first or iat
        struct.pack_into('<5I', b, k * 20, imp + tables[k] - BASE, 0, 0, imp + at - BASE, iat - BASE)
        b[at:at + len(d) + 1] = d.encode() + b'\0'
        at += 16
        for i, n in enumerate(names):
            if n in named:
                v = imp + at - BASE
                b[at + 2:at + 2 + len(n)] = n.encode()
                at += (len(n) + 4) & ~1
            else:
                v = 0x80000000 | ords[n]
            struct.pack_into('<I', b, tables[k] + i * 4, v)
            assert e.sym['__imp_' + n] == iat + i * 4
            struct.pack_into('<I', data[2], iat + i * 4 - data[0], v)
    rdata[2][imp - rdata[0]:imp - rdata[0] + size] = b

    secs = [(b'.text', text, 0x60000020), (b'.rdata', rdata, 0x40000040), (b'.data', (data[0], bss[0] + bss[1] - data[0], data[2]), 0xc0000040)]
    dirs = [(0, 0)] * 16
    dirs[1] = (imp - BASE, 20 * (len(dlls) + 1))
    dirs[12] = (first - BASE, len(need) * 4 + (len(dlls) - 1) * 4)
    if a.rc:
        secs.append((b'.rsrc', (rsrc, len(res), res), 0x40000040))
        dirs[2] = (rsrc - BASE, len(res))
    if a.reloc:
        pages, r = {}, bytearray()
        for w in sorted(e.abs32()):
            pages.setdefault(w & ~0xfff, []).append(0x3000 | w & 0xfff)
        for page, l in pages.items():
            l += [0] * (len(l) & 1)
            r += struct.pack('<II', page - BASE, 8 + len(l) * 2) + struct.pack('<%dH' % len(l), *l)
        va = (end + 0xfff) & ~0xfff
        secs.append((b'.reloc', (va, len(r), r), 0x42000040))
        dirs[5] = (va - BASE, len(r))

    out, off = bytearray(), 0x400
    end = max(s[1][0] + s[1][1] for s in secs) - BASE
    head = struct.pack('<4sHHIIIHH', b'PE\0\0', 0x1c0, len(secs), 0, 0, 0, 0xe0, 0x102 | (0 if a.reloc else 1))
    head += struct.pack('<HBB9I', 0x10b, 7, 10, len(text[2]), 0, bss[1], e.entry - BASE, 0x1000, rdata[0] - BASE, BASE, 0x1000, 0x200)
    head += struct.pack('<6HIIIIHH6I', 4, 20, 0, 0, 4, 20, 0, (end + 0xfff) & ~0xfff, 0x400, 0, 9, 0, 0x10000, 0x1000, 0x100000, 0x1000, 0, 16)
    head += b''.join(struct.pack('<II', *d) for d in dirs)
    for name, (va, vs, raw), flags in secs:
        raw = bytes(raw) + bytes(-len(raw) % 0x200)
        head += struct.pack('<8sIIIIIIHHI', name, vs, va - BASE, len(raw), off + len(out), 0, 0, 0, 0, flags)
        out += raw
    mz = b'MZ' + bytes(58) + struct.pack('<I', 0x80) + bytes(64)
    open(a.o, 'wb').write((mz + head).ljust(0x400, b'\0') + out)


main()
