/*
 * pico-pxa: the instructions the translator leaves out, and the accesses the MPU stops.
 * SPDX-License-Identifier: MIT
 *
 * xlat_trap_c()    one A32 instruction with every register in memory: SWP, MRS / MSR of the
 *                  flags, XScale's 40-bit accumulator, odd forms of loads and stores. Of Thumb code
 *                  only a STMIA that stores its own base comes here.
 * xlat_low_fault() one Thumb-2 load or store that hit the low window, from the fault handler.
 */
#include "xlat.h"

extern void xlat_promote(uint32_t host);
extern bool xlat_nowhere;
#ifdef TRAP_HIST                                       /* which instructions are not translated */
extern void trap_hist(uint32_t w, uint32_t pc);
#endif

static inline uint32_t ror32(uint32_t v, uint32_t n) { n &= 31; return n ? v >> n | v << (32 - n) : v; }
static inline uint32_t rd32(uint32_t a) { return *XLAT_PTR(const volatile uint32_t, a); }
static inline void wr32(uint32_t a, uint32_t v) { *XLAT_PTR(volatile uint32_t, a) = v; }

/* The accumulator belongs to the thread: src/ce/thread.c saves it. */
int64_t xlat_acc0;

static bool xscale(xlat_regs_t *r, uint32_t w) {
    uint32_t rs = r->r[w >> 12 & 15], rm = r->r[w & 15];
    if ((w & 0x0ff00ff0u) == 0x0e200010u) {                             /* MIA, MIAPH, MIAxy: acc0 */
        int64_t add;
        switch (w >> 16 & 15) {
        case 0: add = (int64_t)(int32_t)rm * (int32_t)rs; break;
        case 8: add = (int64_t)((int16_t)rm * (int16_t)rs) + (int64_t)((int16_t)(rm >> 16) * (int16_t)(rs >> 16)); break;
        case 12: case 13: case 14: case 15:
            add = (int16_t)(w >> 17 & 1 ? rm >> 16 : rm) * (int16_t)(w >> 16 & 1 ? rs >> 16 : rs); break;
        default: return false;
        }
        xlat_acc0 = (int64_t)((uint64_t)(xlat_acc0 + add) << 24) >> 24;
        return true;
    }
    if ((w & 0x0ff00fffu) == 0x0c400000u) {                             /* MAR acc0, RdLo, RdHi */
        xlat_acc0 = (int64_t)(((uint64_t)r->r[w >> 16 & 15] << 32 | rs) << 24) >> 24;
        return true;
    }
    if ((w & 0x0ff00fffu) == 0x0c500000u) {                             /* MRA */
        r->r[w >> 12 & 15] = (uint32_t)xlat_acc0;
        r->r[w >> 16 & 15] = (uint32_t)(xlat_acc0 >> 32);
        return true;
    }
    return false;
}

static void ldm(xlat_regs_t *r, uint32_t w, uint32_t pc) {
    uint32_t rn = w >> 16 & 15, list = w & 0xffff, n = (uint32_t)__builtin_popcount(list) * 4, base = r->r[rn];
    bool load = w >> 20 & 1, up = w >> 23 & 1, before = w >> 24 & 1;
    uint32_t a = up ? base + (before ? 4 : 0) : base - n + (before ? 0 : 4), end = up ? base + n : base - n;
    uint32_t v[16], k = 0;
    if (load) for (uint32_t i = 0; i < n; i += 4) v[i / 4] = rd32(a + i);
    else for (uint32_t i = 0; i < 16; i++) if (list >> i & 1) {
        wr32(a, i == 15 ? pc + 8 : i == rn && list & ((1u << rn) - 1) && w >> 21 & 1 ? end : r->r[i]);
        a += 4;
    }
    if (w >> 21 & 1) r->r[rn] = end;
    if (load) for (uint32_t i = 0; i < 16; i++) if (list >> i & 1) r->r[i] = v[k++];
}

static void ldst(xlat_regs_t *r, uint32_t w, uint32_t pc) {
    bool half = !(w >> 26 & 1), load = w >> 20 & 1, up = w >> 23 & 1, pre = w >> 24 & 1;
    uint32_t rn = w >> 16 & 15, rt = w >> 12 & 15, rm = w & 15, off, base = rn == 15 ? pc + 8 : r->r[rn];
    uint32_t reg = rm == 15 ? pc + 8 : r->r[rm];
    if (half) off = w >> 22 & 1 ? (w >> 4 & 0xf0) | (w & 15) : reg;
    else if (!(w >> 25 & 1)) off = w & 0xfff;
    else {
        uint32_t sh = w >> 7 & 31;
        switch (w >> 5 & 3) {
        case 0: off = reg << sh; break;
        case 1: off = sh ? reg >> sh : 0; break;
        case 2: off = (uint32_t)((int32_t)reg >> (sh ? sh : 31)); break;
        default: off = sh ? ror32(reg, sh) : (r->apsr >> 29 & 1) << 31 | reg >> 1; break;
        }
    }
    uint32_t to = up ? base + off : base - off, a = pre ? to : base, v = rt == 15 ? pc + 8 : r->r[rt];
    uint32_t v2 = r->r[(rt + 1) & 15];
    uint32_t kind = half ? (w >> 5 & 3) | (uint32_t)load << 2 : 8 | (w >> 22 & 1) | (uint32_t)load << 2;
    void *p = XLAT_PTR(void, a);
    switch (kind) {
    case 1: *(volatile uint16_t *)p = (uint16_t)v; break;
    case 2: v = rd32(a); v2 = rd32(a + 4); break;                       /* LDRD */
    case 3: wr32(a, v); wr32(a + 4, v2); break;                         /* STRD */
    case 5: v = *(volatile uint16_t *)p; break;
    case 6: v = (uint32_t)*(volatile int8_t *)p; break;
    case 7: v = (uint32_t)*(volatile int16_t *)p; break;
    case 8: wr32(a, v); break;
    case 9: *(volatile uint8_t *)p = (uint8_t)v; break;
    case 12: v = rd32(a); break;
    case 13: v = *(volatile uint8_t *)p; break;
    }
    if (!pre || w >> 21 & 1) r->r[rn] = to;
    if (load || kind == 2) r->r[rt] = v;
    if (kind == 2) r->r[rt + 1] = v2;
}

/* Data processing, for the few that want more scratch registers than there are */
static bool alu(xlat_regs_t *r, uint32_t w, uint32_t pc) {
    uint32_t op = w >> 21 & 15, rn = w >> 16 & 15, rd = w >> 12 & 15, b, res, f = r->apsr;
    bool imm = w >> 25 & 1, byreg = !imm && (w >> 4 & 1), s = w >> 20 & 1, test = (op & 12) == 8;
    uint32_t pcv = pc + (byreg ? 12 : 8), a = rn == 15 ? pcv : r->r[rn], cin = f >> 29 & 1, c = cin;
    if (s && rd == 15 && !test) return false;
    if (imm) {
        uint32_t n = (w >> 8 & 15) * 2;
        b = ror32(w & 0xff, n);
        if (n) c = b >> 31;
    } else {
        uint32_t m = (w & 15) == 15 ? pcv : r->r[w & 15], n = byreg ? r->r[w >> 8 & 15] & 0xff : w >> 7 & 31, type = w >> 5 & 3;
        if (!byreg && !n && type) { if (type == 3) { b = cin << 31 | m >> 1; c = m & 1; goto shifted; } n = 32; }
        b = m;
        if (n) switch (type) {
        case 0: c = n > 32 ? 0 : n == 32 ? m & 1 : m >> (32 - n) & 1; b = n > 31 ? 0 : m << n; break;
        case 1: c = n > 32 ? 0 : m >> (n - 1) & 1; b = n > 31 ? 0 : m >> n; break;
        case 2: if (n > 32) n = 32; c = (uint32_t)((int32_t)m >> (n - 1)) & 1; b = (uint32_t)((int32_t)m >> (n > 31 ? 31 : n)); break;
        default: b = ror32(m, n); c = b >> 31; break;
        }
    }
shifted:;
    uint32_t v = f >> 28 & 1, x = a, y = b, k = 0;
    bool add = true;
    switch (op) {
    case 2: case 10: y = ~b; k = 1; break;
    case 3: x = b; y = ~a; k = 1; break;
    case 4: case 11: break;
    case 5: k = cin; break;
    case 6: y = ~b; k = cin; break;
    case 7: x = b; y = ~a; k = cin; break;
    default: add = false;
    }
    if (add) {
        uint64_t sum = (uint64_t)x + y + k;
        res = (uint32_t)sum;
        c = (uint32_t)(sum >> 32);
        v = (~(x ^ y) & (x ^ res)) >> 31;
    } else switch (op) {
    case 0: case 8: res = a & b; break;
    case 1: case 9: res = a ^ b; break;
    case 12: res = a | b; break;
    case 13: res = b; break;
    case 14: res = a & ~b; break;
    default: res = ~b; break;
    }
    if (s) r->apsr = (f & 0x08000000u) | (res & 0x80000000u) | (uint32_t)!res << 30 | c << 29 | v << 28;
    if (!test) r->r[rd] = res;
    return true;
}

static bool mul(xlat_regs_t *r, uint32_t w) {
    uint32_t op = w >> 21 & 7, d = w >> 16 & 15, a = w >> 12 & 15, s = r->r[w >> 8 & 15], m = r->r[w & 15];
    uint64_t v;
    switch (op) {
    case 0: v = m * s; break;
    case 1: v = m * s + r->r[a]; break;
    case 4: case 5: v = (uint64_t)m * s; break;
    case 6: case 7: v = (uint64_t)((int64_t)(int32_t)m * (int32_t)s); break;
    default: return false;
    }
    if (op & 4) {
        if (op & 1) v += (uint64_t)r->r[d] << 32 | r->r[a];
        r->r[a] = (uint32_t)v;
        r->r[d] = (uint32_t)(v >> 32);
        if (w >> 20 & 1) r->apsr = (r->apsr & 0x3fffffffu) | ((uint32_t)(v >> 63) << 31) | (uint32_t)!v << 30;
    } else {
        r->r[d] = (uint32_t)v;
        if (w >> 20 & 1) r->apsr = (r->apsr & 0x3fffffffu) | ((uint32_t)v & 0x80000000u) | (uint32_t)!(uint32_t)v << 30;
    }
    return true;
}

xlat_regs_t *volatile xlat_trapped;
static void run(xlat_regs_t *r, uint32_t w);
void xlat_trap_c(xlat_regs_t *r, uint32_t w) {
    if (xlat_nowhere) { xlat_nowhere = false; xlat_undefined(r, 0); }
    xlat_trapped = r;
    run(r, w);
    xlat_trapped = 0;
}
static void run(xlat_regs_t *r, uint32_t w) {
    uint32_t pc = xlat_at = r->r[15], next = pc + (pc & 1 ? 2 : 4);
    xlat_stats.traps++;
#ifdef TRAP_HIST
    trap_hist(w, pc);
#endif
    r->r[15] = next;
    if (w >> 28 != 15) {
        if ((w & 0x0fb00ff0u) == 0x01000090u) {                         /* SWP, SWPB */
            uint32_t a = r->r[w >> 16 & 15], v = r->r[w & 15], old, primask;
            (void)*XLAT_PTR(const volatile uint8_t, a);         /* if it faults, then here: with the interrupts off nobody catches that */
            __asm__ volatile("mrs %0, primask\n\tcpsid i" : "=r"(primask));
            if (w >> 22 & 1) { volatile uint8_t *p = XLAT_PTR(volatile uint8_t, a); old = *p; *p = (uint8_t)v; }
            else { old = rd32(a); wr32(a, v); }
            __asm__ volatile("msr primask, %0" :: "r"(primask));
            r->r[w >> 12 & 15] = old;
            return;
        }
        if ((w & 0x0fff0fffu) == 0x010f0000u) { r->r[w >> 12 & 15] = (r->apsr & 0xf8000000u) | 0x10; return; }  /* MRS: user mode */
        if ((w & 0x0fb0fff0u) == 0x0120f000u || (w & 0x0fb0f000u) == 0x0320f000u) {                             /* MSR CPSR_f */
            uint32_t v = w >> 25 & 1 ? ror32(w & 0xff, (w >> 8 & 15) * 2) : r->r[w & 15];
            if (!(w >> 22 & 1)) { if (w >> 19 & 1) r->apsr = v & 0xf8000000u; return; }
        }
        if ((w & 0x0e000000u) == 0x08000000u && !(w >> 22 & 1)) { ldm(r, w, pc); return; }
        if ((w & 0x0c000000u) == 0x04000000u && !((w >> 25 & 1) && (w >> 4 & 1))) { ldst(r, w, pc); return; }
        if ((w & 0x0e000090u) == 0x00000090u && (w & 0x60)) { ldst(r, w, pc); return; }
        if ((w & 0x0f0000f0u) == 0x00000090u && mul(r, w)) return;
        if (!(w & 0x0c000000u) && ((w >> 25 & 1) || (w & 0x90) != 0x90) && (w & 0x01900000u) != 0x01000000u && alu(r, w, pc)) return;
        if (xscale(r, w)) return;
    }
    r->r[15] = pc;
    if (xlat_trap_hook && xlat_trap_hook(r, w)) { if (r->r[15] == pc) r->r[15] = next; return; }
    xlat_undefined(r, w);
}

/* ---- the fault handler's side ---- */

typedef struct { uint32_t *frame, *r4_11; uint32_t sp; } host_t;
static uint32_t hget(const host_t *h, uint32_t r) {
    return r < 4 ? h->frame[r] : r < 12 ? h->r4_11[r - 4] : r == 12 ? h->frame[4] : r == 13 ? h->sp : h->frame[5];
}
static void hset(const host_t *h, uint32_t r, uint32_t v) {
    if (r < 4) h->frame[r] = v;
    else if (r < 12) h->r4_11[r - 4] = v;
    else if (r == 12) h->frame[4] = v;
    else if (r == 14) h->frame[5] = v;
}
static bool in_low(uint32_t a) { return a - xlat_low.lo < xlat_low.size; }

static bool in_kdata(uint32_t a) { return xlat_kdata && a - XLAT_KDATA < XLAT_KDATA_SIZE - 64; }

static uint32_t load(uint32_t a, uint32_t size, bool sign) {
    if (size == 0) { uint8_t v = *XLAT_PTR(volatile uint8_t, a); return sign ? (uint32_t)(int8_t)v : v; }
    if (size == 1) { uint16_t v = *XLAT_PTR(volatile uint16_t, a); return sign ? (uint32_t)(int16_t)v : v; }
    return rd32(a);
}
static void store(uint32_t a, uint32_t size, uint32_t v) {
    if (size == 0) *XLAT_PTR(volatile uint8_t, a) = (uint8_t)v;
    else if (size == 1) *XLAT_PTR(volatile uint16_t, a) = (uint16_t)v;
    else wr32(a, v);
}

bool xlat_low_fault(uint32_t *frame, uint32_t *r4_11, uint32_t exc_return) {
    uint32_t pc = frame[6], xpsr = frame[7];
    if (in_low(pc) || pc < 0x8000) return false;
    host_t h = { frame, r4_11, (uint32_t)(uintptr_t)frame + (exc_return & 16 ? 32 : 104) + (xpsr >> 9 & 1) * 4 };
    const uint16_t *ip = (const uint16_t *)(uintptr_t)pc;
    uint32_t a = ip[0], b = 0, len = 2, rt = 0, size = 2, addr = 0, wb_reg = 16, wb = 0, list = 0;
    bool ld = true, sign = false, dual = false;

    if ((a & 0xf800) < 0xe800) {
        uint32_t rn = a >> 3 & 7, i5 = a >> 6 & 31;
        rt = a & 7;
        if (a >> 12 == 5) {                                             /* register offset */
            static const uint8_t k[8] = { 0x02, 0x01, 0x00, 0x18, 0x12, 0x11, 0x10, 0x19 };     /* sign|load, size */
            uint32_t o = a >> 9 & 7;
            size = k[o] & 3; ld = k[o] >> 4; sign = o == 3 || o == 7;
            addr = hget(&h, rn) + hget(&h, a >> 6 & 7);
        } else if (a >> 13 == 3) {                                      /* word, byte: imm5 */
            size = a >> 12 & 1 ? 0 : 2; ld = a >> 11 & 1;
            addr = hget(&h, rn) + (size ? i5 * 4 : i5);
        } else if (a >> 12 == 8) {                                      /* halfword */
            size = 1; ld = a >> 11 & 1;
            addr = hget(&h, rn) + i5 * 2;
        } else if (a >> 12 == 12) {                                     /* LDMIA, STMIA rn! */
            rn = a >> 8 & 7; ld = a >> 11 & 1; list = a & 0xff;
            addr = hget(&h, rn);
            wb_reg = ld && list >> rn & 1 ? 16 : rn;
            wb = addr + (uint32_t)__builtin_popcount(list) * 4;
        } else return false;
    } else {
        b = ip[1];
        len = 4;
        uint32_t rn = a & 15, base = hget(&h, rn);
        if (rn == 15) return false;
        if ((a & 0xfe00) == 0xf800) {                                   /* single: imm12, imm8, register */
            size = a >> 5 & 3; ld = a >> 4 & 1; sign = a >> 8 & 1;
            rt = b >> 12;
            if (size == 3 || rt == 15) return false;
            if (a >> 7 & 1) addr = base + (b & 0xfff);
            else if (!(b & 0x800)) addr = base + (hget(&h, b & 15) << (b >> 4 & 3));
            else {
                uint32_t to = b >> 9 & 1 ? base + (b & 0xff) : base - (b & 0xff);
                addr = b >> 10 & 1 ? to : base;
                if (b >> 8 & 1) { wb_reg = rn; wb = to; }
            }
        } else if ((a & 0xfe40) == 0xe840 && (a & 0x0120)) {            /* LDRD, STRD */
            uint32_t to = a >> 7 & 1 ? base + (b & 0xff) * 4 : base - (b & 0xff) * 4;
            dual = true; ld = a >> 4 & 1; rt = b >> 12;
            addr = a >> 8 & 1 ? to : base;
            if (a >> 5 & 1) { wb_reg = rn; wb = to; }
        } else if ((a & 0xfe40) == 0xe800) {                            /* LDM, STM */
            uint32_t n = (uint32_t)__builtin_popcount(b) * 4;
            bool db = a >> 8 & 1;
            ld = a >> 4 & 1; list = b;
            if (list & 0xa000) return false;
            addr = db ? base - n : base;
            if (a >> 5 & 1) { wb_reg = rn; wb = db ? base - n : base + n; }
        } else return false;
    }
    bool kdata = in_kdata(addr);
    if (!(in_low(addr) || kdata) || wb_reg == 13) return false;
    if (kdata) addr += xlat_kdata - XLAT_KDATA;

    if (list) {
        for (uint32_t r = 0, p = addr; r < 15; r++) if (list >> r & 1) {
            if (ld) hset(&h, r, rd32(p)); else wr32(p, hget(&h, r));
            p += 4;
        }
    } else if (dual) {
        if (ld) { uint32_t v = rd32(addr); hset(&h, b >> 8 & 15, rd32(addr + 4)); hset(&h, rt, v); }
        else { wr32(addr, hget(&h, rt)); wr32(addr + 4, hget(&h, b >> 8 & 15)); }
    } else if (ld) {
        if (rt == 13) return false;
        hset(&h, rt, load(addr, size, sign));
    } else store(addr, size, hget(&h, rt));
    if (wb_reg != 16) hset(&h, wb_reg, wb);

    /* Past it, inside an IT block too */
    frame[6] = pc + len;
    uint32_t it = (xpsr >> 8 & 0xfc) | (xpsr >> 25 & 3);
    if (it) {
        it = it & 7 ? (it & 0xe0) | (it << 1 & 0x1f) : 0;
        frame[7] = (xpsr & ~0x0600fc00u) | (it & 0xfc) << 8 | (it & 3) << 25;
    }
    xlat_stats.low_traps++;
    if (!kdata) xlat_promote(pc);
    return true;
}
