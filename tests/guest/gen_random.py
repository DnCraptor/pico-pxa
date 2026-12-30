#!/usr/bin/env python3
"""pico-pxa: random ARM and Thumb programs for the differential test.

Each case loads r0-r12, lr and the flags, runs a few random instructions and prints every
register and the flags. The program runs on qemu's PXA255 and through the translator; the
outputs must be the same.  SPDX-License-Identifier: MIT

usage: gen_random.py SEED CASES [sp] [thumb] > case.S     sp: cases may read sp; thumb: they are Thumb code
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


def alu(no=()):
    """`no`: registers it leaves alone."""
    c, s = cond(), rnd.choice(["", "s"])
    k = rnd.random()
    if k < 0.2:
        return f"{rnd.choice(['tst', 'teq', 'cmp', 'cmn'])}{c} {reg()}, {op2()}"
    if k < 0.35:
        return f"{rnd.choice(['mov', 'mvn'])}{s}{c} {reg(no)}, {op2()}"
    if k < 0.40:
        return f"{rnd.choice(['add', 'sub'])} {reg(no)}, {rnd.choice(BASES)}, #{rnd.randrange(64) * 4}\n    sub sp, sp, #0"
    return f"{rnd.choice('and eor sub rsb add adc sbc rsc orr bic'.split())}{s}{c} {reg(no)}, {reg()}, {op2()}"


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


def branch(alu=alu):
    """A forward branch over two instructions."""
    return f"b{rnd.choice(CONDS)} 1f\n    {alu()}\n    {alu()}\n1:"


labels = 0


def label():
    global labels
    labels += 1
    return f"t{labels}"


def loop(regs=REGS, alu=alu):
    """Along the constants or the buffer: what is known in the first round is not in the second."""
    c, p = rnd.sample(regs, 2)
    no, name = (c, p), label()
    body = "\n    ".join(alu(no) for _ in range(rnd.randint(1, 3)))
    return (f"ldr {p}, ={rnd.choice(['table', 'buf'])} + {rnd.randrange(56) * 4}\n    movs {c}, #{rnd.randint(2, 5)}\n{name}:\n    {body}\n"
            f"    ldr {rnd.choice([r for r in regs if r not in no])}, [{p}]\n    adds {p}, {p}, #4\n    {body}\n    subs {c}, {c}, #1\n    bne {name}")


def gap():
    """Something between the pieces of a region, that makes it longer than its instructions are."""
    return f"b 1f\n    .ltorg\n    .space {rnd.randint(1, 60) * 4}\n1:"


# ---- Thumb code: r0-r7 nearly everywhere ----

LOW = [f"r{i}" for i in range(8)]
HIGH = ["r8", "r9", "r10", "r11", "r12", "r12", "lr", "lr"]


def low(exclude=()):
    return rnd.choice([r for r in LOW if r not in exclude])


def t_alu(no=()):
    """`no`: registers it leaves alone."""
    d, n, m, k = low(no), low(), low(), rnd.randrange(12)
    if k == 0:
        s = rnd.choice(["lsls", "lsrs", "asrs"])
        return f"{s} {d}, {n}, #{rnd.randint(0, 31) if s == 'lsls' else rnd.randint(1, 32)}"
    if k == 1:
        return f"{rnd.choice(['adds', 'subs'])} {d}, {n}, {rnd.choice([m, '#%d' % rnd.randrange(8)])}"
    if k <= 3:
        o = rnd.choice(["movs", "cmp", "adds", "subs"])
        return f"{o} {d}, #{rnd.choice([rnd.randrange(256), 0, 1, 255])}"
    if k <= 6:
        o = rnd.choice("ands eors lsls lsrs asrs adcs sbcs rors tst negs cmp cmn orrs muls bics mvns".split())
        return f"muls {d}, {n}, {d}" if o == "muls" else f"{o} {d}, {n}"
    if k <= 9:                                          # the registers above r7, one of them at least
        a, b = rnd.choice([(low(no), rnd.choice(HIGH)), (rnd.choice([r for r in HIGH if r not in no]), rnd.choice(LOW + HIGH))])
        if rnd.random() < 0.15:
            return f"{rnd.choice(['mov', 'add'])} {a}, {rnd.choice(BASES)}"
        return f"{rnd.choice(['mov', 'mov', 'add', 'cmp'])} {a}, {b}"
    if k == 10:
        return f"add {d}, {rnd.choice(BASES)}, #{rnd.randrange(256) * 4}"
    return f"adds {d}, {n}, #0"                         # MOV of the low registers


def t_mem(no=()):
    b = low(no)
    out = [f"ldr {b}, =buf + {rnd.randrange(32, 64) * 4}"]
    k = rnd.random()
    op, unit = rnd.choice([("ldr", 4), ("str", 4), ("ldrb", 1), ("strb", 1), ("ldrh", 2), ("strh", 2)])
    if k < 0.4:
        out.append(f"{op} {low(no)}, [{b}, #{rnd.randrange(32) * unit}]")
    elif k < 0.7:
        i = low((*no, b))
        op, unit = rnd.choice([(op, unit), ("ldrsb", 1), ("ldrsh", 2)])
        out.append(f"ldr {i}, ={rnd.randrange(-124 // unit, 124 // unit) * unit}")
        out.append(f"{op} {low(no)}, [{rnd.choice([f'{b}, {i}', f'{i}, {b}'])}]")
    else:                                               # a base that is stored has to be the lowest
        load = rnd.random() < 0.5
        lst = sorted(rnd.sample([r for r in LOW if r not in no] if load else LOW, rnd.randint(1, 5)))
        if not load and b in lst and lst[0] != b:
            lst.remove(b)
        out.append(f"{'ldmia' if load else 'stmia'} {b}{'' if load and b in lst else '!'}, {{{', '.join(lst)}}}")
    out.append(f"ldr {b}, =0x{rnd.getrandbits(32):x}")
    return "\n    ".join(out)


def t_stack(no=()):
    if rnd.random() < 0.5:
        n = rnd.randint(1, 6)
        a, b = (sorted(rnd.sample([r for r in LOW if r not in x], min(n, 8 - len(x)) - 1)) for x in ((), no))
        a.append("lr") if rnd.random() < 0.5 else a.insert(0, "r0") if "r0" not in a else a.append("lr")
        b += [r for r in LOW if r not in b and r not in no][:1]
        return f"push {{{', '.join(a)}}}\n    pop {{{', '.join(sorted(b))}}}"
    n, at = rnd.randint(1, 100), rnd.random()
    at = int(at * n) * 4
    return f"sub sp, #{n * 4}\n    str {low()}, [sp, #{at}]\n    {t_alu(no)}\n    ldr {low(no)}, [sp, #{at}]\n    add sp, #{n * 4}"


def t_call():
    f, on = label(), label()
    k, r = rnd.randrange(8), low()
    body = "\n    ".join(t_alu(("lr",)) for _ in range(rnd.randint(0, 3)))
    head = f"    .thumb_func\n{f}:\n    {body}\n    "
    if k == 0:
        return f"bl {f}\n    {t_alu()}\n    b {on}\n{head}{rnd.choice(['bx lr', 'mov pc, lr'])}\n{on}:"
    if k == 1:
        return f"bl {f}\n    b {on}\n    .thumb_func\n{f}:\n    push {{{r}, lr}}\n    {body}\n    pop {{{r}, pc}}\n{on}:"
    if k == 2:
        return f"ldr {r}, ={f}\n    blx {r}\n    b {on}\n{head}bx lr\n{on}:"
    if k == 3:                                          # ARM code, that calls Thumb code
        g = label()
        return (f"blx {f}\n    b {on}\n    .balign 4\n    .arm\n    .type {f}, %function\n{f}:\n    push {{r4, lr}}\n    {alu()}\n    blx {g}\n    {alu()}\n"
                f"    pop {{r4, pc}}\n    .thumb\n    .thumb_func\n{g}:\n    {body}\n    bx lr\n{on}:")
    if k == 4:                                          # a computed jump: the address may be even, it stays Thumb code
        n = rnd.randint(1, 9)
        return f"movs {r}, #{n * 2 - 2 + rnd.randrange(2)}\n    add pc, {r}\n    .rept {n}\n    .short 0xde00\n    .endr\n{on}:"
    if k <= 6:                                          # the ways of Microsoft's linker between ARM and Thumb code, that lose r12
        g, x, y = label(), label(), label()
        return (f"bl {x}\n    b {on}\n    .balign 4\n    .thumb_func\n{x}:\n    push {{r3}}\n    ldr r3, 5f\n    mov r12, r3\n    pop {{r3}}\n    bx r12\n    nop\n5:  .word {f}\n"
                f"    .arm\n    .type {f}, %function\n{f}:\n    mov r12, #{rnd.randrange(256)}\n    push {{r4, lr}}\n    {alu()}\n    bl {y}\n    {alu()}\n    pop {{r4, pc}}\n"
                f"{y}:\n    ldr r12, 6f\n    bx r12\n6:  .word {g}\n    .thumb\n    .thumb_func\n{g}:\n    mov r12, {r}\n    {body}\n    bx lr\n{on}:")
    return f"ldr {r}, ={on} + {rnd.randrange(2)}\n    mov pc, {r}\n    .short 0xde00\n{on}:"


THUMB = "thumb" in sys.argv[3:]
print("    .syntax unified\n    .arch armv5te\n    .arm\n    .text\n    .global case_count\n")
for n in range(cases):
    vals = [rnd.choice(VALUES) if rnd.random() < 0.4 else rnd.getrandbits(32) for _ in range(14)]
    print(f"case{n}:\n    str lr, [sp, #-4]!\n    adr r0, 2f\n    ldr r1, [r0, #56]\n    msr cpsr_f, r1\n    ldmia r0, {{r0-r12, lr}}\n    b 3f")
    print("2:  .word " + ", ".join(f"0x{v:x}" for v in vals) + f", 0x{rnd.getrandbits(5) << 27:x}")
    print("3:")
    if THUMB:
        print(f"    ldr pc, 4f\n4:  .word c{n}\n    .thumb\n    .thumb_func\nc{n}:")
        for j in range(rnd.randint(1, 6)):
            k = rnd.random()
            print("    " + (t_alu() if k < 0.42 else t_mem() if k < 0.6 else t_stack() if k < 0.7 else branch(t_alu) if k < 0.78 else gap() if k < 0.84 else
                            loop(LOW, lambda no: rnd.choice([t_alu, t_alu, t_mem, t_stack])(no)) if k < 0.92 else t_call()))
        print("    .balign 4\n    bx pc\n    nop\n    .arm\n    b case_end\n    .ltorg")
        continue
    for j in range(rnd.randint(1, 6)):
        k = rnd.random()
        print("    " + (alu() if k < 0.5 else mul() if k < 0.63 else branch() if k < 0.72 else gap() if k < 0.76 else loop() if k < 0.82 else mem()))
    print("    b case_end\n    .ltorg")
print("    .section .rodata\n    .balign 4\ntable:")
for n in range(16):
    print("    .word " + ", ".join(f"0x{rnd.getrandbits(32):x}" for _ in range(4)))
print("    .section .rodata\n    .balign 4\n    .global cases\ncases:")
for n in range(cases):
    print(f"    .word case{n}")
print(f"    .global case_n\ncase_n: .word {cases}")
