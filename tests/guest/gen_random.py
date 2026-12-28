#!/usr/bin/env python3
"""pico-pxa: random A32 programs for the differential test.

Each case loads r0-r12, lr and the flags, runs a few random instructions and prints every
register and the flags. The program runs on qemu's PXA255 and through the translator; the
outputs must be the same.  SPDX-License-Identifier: MIT

usage: gen_random.py SEED CASES [sp] > case.S     sp: cases may read sp
"""
import random
import sys

rnd = random.Random(int(sys.argv[1]))
cases = int(sys.argv[2])
BASES = ["pc", "sp"] if "sp" in sys.argv[3:] else ["pc"]
CONDS = "eq ne cs cc mi pl vs vc hi ls ge lt gt le".split()
SHIFTS = "lsl lsr asr ror".split()
REGS = [f"r{i}" for i in range(13)] + ["lr"]
VALUES = [0, 1, 2, 0x7F, 0x80, 0xFF, 0x7FFF, 0x8000, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0xFFFFFFFE, 31, 32, 33]


def reg(exclude=()):
    # r12 and lr are where the translator has to think: twice as often
    return rnd.choice([r for r in REGS + ["r12", "r12", "lr"] if r not in exclude])


def cond():
    return rnd.choice(CONDS) if rnd.random() < 0.35 else ""


def imm8r():
    v = rnd.choice([rnd.randrange(256), 0xFF, 1, 0x80, 0x3F])
    r = rnd.choice([0, 0, rnd.randrange(16) * 2, 2, 30])
    return ((v >> r) | (v << (32 - r))) & 0xFFFFFFFF if r else v


def op2():
    k = rnd.random()
    if k < 0.35:
        # the encoding itself, so that non-canonical rotations come up too
        return "#%d, %d" % (rnd.randrange(256), rnd.randrange(16) * 2)
    if k < 0.55:
        return reg()
    if k < 0.85:
        s = rnd.choice(SHIFTS)
        if s == "ror" and rnd.random() < 0.3:
            return f"{reg()}, rrx"
        return f"{reg()}, {s} #{rnd.randint(1, 31) if s in ('ror', 'lsl') else rnd.randint(1, 32)}"
    return f"{reg()}, {rnd.choice(SHIFTS)} {reg()}"


def alu():
    c, s = cond(), rnd.choice(["", "s"])
    k = rnd.random()
    if k < 0.2:
        return f"{rnd.choice(['tst', 'teq', 'cmp', 'cmn'])}{c} {reg()}, {op2()}"
    if k < 0.35:
        return f"{rnd.choice(['mov', 'mvn'])}{s}{c} {reg()}, {op2()}"
    if k < 0.40:
        return f"{rnd.choice(['add', 'sub'])} {reg()}, {rnd.choice(BASES)}, #{rnd.randrange(64) * 4}\n    sub sp, sp, #0"
    return f"{rnd.choice('and eor sub rsb add adc sbc rsc orr bic'.split())}{s}{c} {reg()}, {reg()}, {op2()}"


def mul():
    c, s = cond(), rnd.choice(["", "", "s"])
    k = rnd.random()
    if k < 0.3:
        a = reg()
        return f"mul{s}{c} {a}, {reg((a,))}, {reg()}"
    if k < 0.5:
        a = reg()
        return f"mla{s}{c} {a}, {reg((a,))}, {reg()}, {reg()}"
    if k < 0.75:
        a = reg()
        b = reg((a,))
        return f"{rnd.choice(['umull', 'smull', 'umlal', 'smlal'])}{s}{c} {a}, {b}, {reg((a, b))}, {reg()}"
    k = rnd.randrange(8)
    if k == 0:
        return f"clz{c} {reg()}, {reg()}"
    if k == 1:
        return f"{rnd.choice(['qadd', 'qsub', 'qdadd', 'qdsub'])}{c} {reg()}, {reg()}, {reg()}"
    xy = rnd.choice(["bb", "bt", "tb", "tt"])
    if k <= 3:
        return f"smul{xy}{c} {reg()}, {reg()}, {reg()}"
    if k <= 5:
        return f"smla{xy}{c} {reg()}, {reg()}, {reg()}, {reg()}"
    if k == 6:
        return f"{rnd.choice(['smulwb', 'smulwt'])}{c} {reg()}, {reg()}, {reg()}"
    a = reg()
    return f"smlal{xy}{c} {a}, {reg((a,))}, {reg()}, {reg()}"


def mem():
    """A base register pointing into the buffer, then one access. Offsets stay inside it."""
    b = reg()
    c = cond()
    out = [f"ldr {b}, =buf + {rnd.randrange(32, 64) * 4}"]
    k = rnd.random()
    up = rnd.choice(["", "-"])
    if k < 0.45:
        op, unit = rnd.choice([("ldr", 4), ("str", 4), ("ldrb", 1), ("strb", 1), ("ldrh", 2), ("strh", 2), ("ldrsb", 1), ("ldrsh", 2)])
        t = reg((b,))
        n = rnd.randrange(0, 124 // unit) * unit
        a = rnd.choice([f"[{b}, #{up}{n}]", f"[{b}, #{up}{n}]!", f"[{b}], #{up}{n}"])
        out.append(f"{op}{c} {t}, {a}")
    elif k < 0.65:
        i = reg((b,))
        t = reg((b, i) if rnd.random() < 0.7 else (b,))
        out.append(f"mov {i}, #{rnd.randrange(0, 16)}")
        if rnd.random() < 0.4:
            sh = rnd.choice(["", ", lsl #2", ", lsl #3", ", lsr #2", ", ror #30"])
            if sh in ("", ", lsr #2"):
                out[-1] = f"mov {i}, #{rnd.randrange(0, 16) * 4}"
            out.append(f"{rnd.choice(['ldr', 'str'])}{c} {t}, {rnd.choice([f'[{b}, {up}{i}{sh}]', f'[{b}, {up}{i}{sh}]!', f'[{b}], {up}{i}{sh}'])}")
        else:
            op = rnd.choice(["ldrb", "strb", "ldrsb"])
            out.append(f"{op}{c} {t}, {rnd.choice([f'[{b}, {up}{i}]', f'[{b}, {up}{i}]!', f'[{b}], {up}{i}'])}")
    elif k < 0.75:
        t = rnd.choice([x for x in (0, 2, 4, 6, 8, 10) if f"r{x}" != b and f"r{x + 1}" != b])
        out[0] = f"ldr {b}, =buf + {rnd.randrange(16, 32) * 8}"
        n = rnd.randrange(0, 15) * 8
        a = rnd.choice([f"[{b}, #{up}{n}]", f"[{b}, #{up}{n}]!", f"[{b}], #{up}{n}"])
        out.append(f"{rnd.choice(['ldrd', 'strd'])}{c} r{t}, {a}")
    elif k < 0.97:
        n = rnd.randint(1, 10)
        lst = sorted(rnd.sample([r for r in range(13) if f"r{r}" != b] + ([14] if b != "lr" else []), n))
        lst = ", ".join("lr" if r == 14 else f"r{r}" for r in lst)
        out.append(f"{rnd.choice(['ldm', 'stm'])}{rnd.choice(['ia', 'ib', 'da', 'db'])}{c} {b}{rnd.choice(['', '!'])}, {{{lst}}}")
    else:
        t = reg((b,))
        out.append(f"swp{c} {t}, {reg((b,))}, [{b}]")
    out.append(f"ldr {b}, =0x{rnd.getrandbits(32):x}")
    return "\n    ".join(out)


def branch():
    """A forward branch over two instructions."""
    return f"b{rnd.choice(CONDS)} 1f\n    {alu()}\n    {alu()}\n1:"


print("    .syntax unified\n    .arch armv5te\n    .arm\n    .text\n    .global case_count\n")
for n in range(cases):
    vals = [rnd.choice(VALUES) if rnd.random() < 0.4 else rnd.getrandbits(32) for _ in range(14)]
    print(f"case{n}:\n    str lr, [sp, #-4]!\n    adr r0, 2f\n    ldr r1, [r0, #56]\n    msr cpsr_f, r1\n    ldmia r0, {{r0-r12, lr}}\n    b 3f")
    print("2:  .word " + ", ".join(f"0x{v:x}" for v in vals) + f", 0x{rnd.getrandbits(5) << 27:x}")
    print("3:")
    for j in range(rnd.randint(1, 6)):
        k = rnd.random()
        print("    " + (alu() if k < 0.5 else mul() if k < 0.65 else branch() if k < 0.75 else mem()))
    print("    b case_end\n    .ltorg")
print("    .section .rodata\n    .balign 4\n    .global cases\ncases:")
for n in range(cases):
    print(f"    .word case{n}")
print(f"    .global case_n\ncase_n: .word {cases}")
