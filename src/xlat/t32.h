/*
 * pico-pxa: Thumb-2 encoders for the translator. Only what Cortex-M33 has.
 * SPDX-License-Identifier: MIT
 *
 * `it` is true inside an IT block: there the 16-bit data-processing forms do not set
 * flags, outside they always do. Every encoder picks the short form where it means the
 * same thing.
 */
#ifndef XLAT_T32_H
#define XLAT_T32_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t *p;        /* where the next halfword goes */
    uint16_t *end;
    uint32_t n;         /* instructions made */
    bool it;
    bool wide;          /* 32-bit forms only (a region's patchable heads) */
    bool full;
    uint32_t away;      /* the code will run so many bytes after where it is written */
} t32_t;

static inline void t16(t32_t *e, uint32_t w) {
    if (e->p + 1 > e->end) { e->full = true; return; }
    *e->p++ = (uint16_t)w;
    e->n++;
}
static inline void t32(t32_t *e, uint32_t a, uint32_t b) {
    if (e->p + 2 > e->end) { e->full = true; return; }
    *e->p++ = (uint16_t)a;
    *e->p++ = (uint16_t)b;
    e->n++;
}

/* A32's data-processing opcodes */
enum { AND, EOR, SUB, RSB, ADD, ADC, SBC, RSC, TST, TEQ, CMP, CMN, ORR, MOV, BIC, MVN };
enum { LSL, LSR, ASR, ROR };

/* T32's modified immediate, or -1 */
static inline int32_t t32_modimm(uint32_t v) {
    if (v < 256) return (int32_t)v;
    uint32_t b = v & 0xff;
    if (v == (b | b << 16)) return (int32_t)(0x100 | b);
    if (v == (b | b << 8 | b << 16 | b << 24)) return (int32_t)(0x300 | b);
    b = v >> 8 & 0xff;
    if (v == (b << 8 | b << 24)) return (int32_t)(0x200 | b);
    uint32_t lz = (uint32_t)__builtin_clz(v);           /* 1bcdefgh rotated right by 8 + lz */
    if (v & ~(0xff000000u >> lz)) return -1;
    return (int32_t)((8 + lz) << 7 | (v >> (24 - lz) & 0x7f));
}

/* T32 opcode of an A32 one (MOV and MVN: ORR and ORN with rn = 15) */
static inline uint32_t t32_op(uint32_t op) {
    static const uint8_t map[16] = { 0, 4, 13, 14, 8, 10, 11, 0, 0, 4, 13, 8, 2, 2, 1, 3 };
    return map[op];
}

static inline bool lo3(uint32_t a, uint32_t b, uint32_t c) { return (a | b | c) < 8; }

/* op{S} rd, rn, #imm (imm: the encoded field). Tests: rd ignored, MOV/MVN: rn ignored. */
static inline void e_imm(t32_t *e, uint32_t op, bool s, uint32_t rd, uint32_t rn, int32_t enc, uint32_t v) {
    if (!e->wide) {
        bool f = s != e->it;                            /* the 16-bit forms' flag rule */
        if (op == MOV && f && rd < 8 && v < 256) { t16(e, 0x2000 | rd << 8 | v); return; }
        if (op == CMP && rn < 8 && v < 256) { t16(e, 0x2800 | rn << 8 | v); return; }
        if (op == RSB && f && v == 0 && lo3(rd, rn, 0)) { t16(e, 0x4240 | rn << 3 | rd); return; }
        if ((op == ADD || op == SUB) && !s && !(v & 3)) {
            if (rd == 13 && rn == 13 && v < 512) { t16(e, (op == ADD ? 0xb000 : 0xb080) | v >> 2); return; }
            if (op == ADD && rn == 13 && rd < 8 && v < 1024) { t16(e, 0xa800 | rd << 8 | v >> 2); return; }
        }
        if ((op == ADD || op == SUB) && f && lo3(rd, rn, 0)) {
            if (v < 8) { t16(e, (op == ADD ? 0x1c00 : 0x1e00) | v << 6 | rn << 3 | rd); return; }
            if (rd == rn && v < 256) { t16(e, (op == ADD ? 0x3000 : 0x3800) | rd << 8 | v); return; }
        }
    }
    if (op >= TST && op <= CMN) { rd = 15; s = true; }
    if (op == MOV || op == MVN) rn = 15;
    t32(e, 0xf000 | (uint32_t)enc >> 11 << 10 | t32_op(op) << 5 | (uint32_t)s << 4 | rn,
        ((uint32_t)enc >> 8 & 7) << 12 | rd << 8 | ((uint32_t)enc & 0xff));
}

/* op{S} rd, rn, rm, type #sh (sh as A32 encodes it: LSR/ASR #0 is 32, ROR #0 is RRX) */
static inline void e_reg(t32_t *e, uint32_t op, bool s, uint32_t rd, uint32_t rn, uint32_t rm, uint32_t type, uint32_t sh) {
    if (!e->wide) {
        bool f = s != e->it, plain = type == LSL && sh == 0;
        if (op == MOV && !s && plain) { t16(e, 0x4600 | (rd & 8) << 4 | rm << 3 | (rd & 7)); return; }
        if (op == MOV && f && lo3(rd, rm, 0) && type != ROR && !(e->it && plain)) {
            t16(e, type << 11 | sh << 6 | rm << 3 | rd); return;
        }
        if (plain) {
            if (op == CMP && lo3(rn, rm, 0)) { t16(e, 0x4280 | rm << 3 | rn); return; }
            if (op == CMP && (rn > 7 || rm > 7)) { t16(e, 0x4500 | (rn & 8) << 4 | rm << 3 | (rn & 7)); return; }
            if (op == TST && lo3(rn, rm, 0)) { t16(e, 0x4200 | rm << 3 | rn); return; }
            if (op == CMN && lo3(rn, rm, 0)) { t16(e, 0x42c0 | rm << 3 | rn); return; }
            if (f && lo3(rd, rn, rm) && (op == ADD || op == SUB)) {
                t16(e, (op == ADD ? 0x1800 : 0x1a00) | rm << 6 | rn << 3 | rd); return;
            }
            if (f && op == MVN && lo3(rd, rm, 0)) { t16(e, 0x43c0 | rm << 3 | rd); return; }
            if (f && lo3(rd, rn, rm)) {
                uint32_t a = rn, b = rm;
                if (rd != a && (op == AND || op == EOR || op == ORR || op == ADC)) { a = rm; b = rn; }
                static const uint8_t t1[16] = { 0xff, 1, 0, 0, 0, 5, 6, 0, 0, 0, 0, 0, 12, 0, 14, 0 };
                if (rd == a && t1[op]) { t16(e, 0x4000 | (op == AND ? 0u : (uint32_t)t1[op]) << 6 | b << 3 | rd); return; }
            }
            if (op == ADD && !s && rm != 13) {
                if (rd == rn) { t16(e, 0x4400 | (rd & 8) << 4 | rm << 3 | (rd & 7)); return; }
                if (rd == rm && rn != 13) { t16(e, 0x4400 | (rd & 8) << 4 | rn << 3 | (rd & 7)); return; }
            }
        }
    }
    if (op >= TST && op <= CMN) { rd = 15; s = true; }
    if (op == MOV || op == MVN) rn = 15;
    t32(e, 0xea00 | t32_op(op) << 5 | (uint32_t)s << 4 | rn, (sh >> 2) << 12 | rd << 8 | (sh & 3) << 6 | type << 4 | rm);
}

/* shift{S} rd, rm, rs */
static inline void e_shift(t32_t *e, uint32_t type, bool s, uint32_t rd, uint32_t rm, uint32_t rs) {
    static const uint8_t t1[4] = { 2, 3, 4, 7 };
    if (!e->wide && s != e->it && rd == rm && lo3(rd, rs, 0)) { t16(e, 0x4000 | (uint32_t)t1[type] << 6 | rs << 3 | rd); return; }
    t32(e, 0xfa00 | type << 5 | (uint32_t)s << 4 | rm, 0xf000 | rd << 8 | rs);
}

/* ADDW / SUBW rd, rn, #imm12: never the flags */
static inline void e_addw(t32_t *e, bool sub, uint32_t rd, uint32_t rn, uint32_t v) {
    t32(e, (sub ? 0xf2a0 : 0xf200) | (v >> 11) << 10 | rn, (v >> 8 & 7) << 12 | rd << 8 | (v & 0xff));
}

static inline void e_mov32(t32_t *e, uint32_t rd, uint32_t v) {
    int32_t m = t32_modimm(v);
    if (v > 0xffff && m >= 0) { e_imm(e, MOV, false, rd, 15, m, v); return; }
    if ((m = t32_modimm(~v)) >= 0) { e_imm(e, MVN, false, rd, 15, m, ~v); return; }
    if (e->it && !e->wide && rd < 8 && v < 256) { t16(e, 0x2000 | rd << 8 | v); return; }
    t32(e, 0xf240 | (v >> 11 & 1) << 10 | (v >> 12 & 15), (v >> 8 & 7) << 12 | rd << 8 | (v & 0xff));
    v >>= 16;
    if (v) t32(e, 0xf2c0 | (v >> 11 & 1) << 10 | (v >> 12 & 15), (v >> 8 & 7) << 12 | rd << 8 | (v & 0xff));
}

/* rd = rn + v, never the flags. rd != rn is needed only for a v no immediate holds. */
static inline bool e_addi(t32_t *e, uint32_t rd, uint32_t rn, int32_t v) {
    bool sub = v < 0;
    uint32_t u = sub ? 0u - (uint32_t)v : (uint32_t)v;
    int32_t m = t32_modimm(u);
    if (u == 0 && rd == rn) return true;
    if (u == 0) { e_reg(e, MOV, false, rd, 15, rn, LSL, 0); return true; }
    if (m >= 0) { e_imm(e, sub ? SUB : ADD, false, rd, rn, m, u); return true; }
    if (u < 4096) { e_addw(e, sub, rd, rn, u); return true; }
    if (rd == rn) return false;
    e_mov32(e, rd, (uint32_t)v);
    e_reg(e, ADD, false, rd, rn, rd, LSL, 0);
    return true;
}

/* Loads and stores: the 32-bit imm12 form's first halfword names the kind. */
enum { K_STRB = 0xf880, K_LDRB = 0xf890, K_STRH = 0xf8a0, K_LDRH = 0xf8b0,
       K_STR = 0xf8c0, K_LDR = 0xf8d0, K_LDRSB = 0xf990, K_LDRSH = 0xf9b0 };

/* op rt, [rn, #off]: false when the offset does not fit */
static inline bool e_mem(t32_t *e, uint32_t k, uint32_t rt, uint32_t rn, int32_t off) {
    if (!e->wide && off >= 0 && rt < 8) {
        uint32_t o = (uint32_t)off;
        if (rn == 13 && !(o & 3) && o < 1024 && (k == K_LDR || k == K_STR)) {
            t16(e, (k == K_LDR ? 0x9800 : 0x9000) | rt << 8 | o >> 2); return true;
        }
        if (rn < 8) {
            if (!(o & 3) && o < 128 && (k == K_LDR || k == K_STR)) { t16(e, (k == K_LDR ? 0x6800 : 0x6000) | o >> 2 << 6 | rn << 3 | rt); return true; }
            if (o < 32 && (k == K_LDRB || k == K_STRB)) { t16(e, (k == K_LDRB ? 0x7800 : 0x7000) | o << 6 | rn << 3 | rt); return true; }
            if (!(o & 1) && o < 64 && (k == K_LDRH || k == K_STRH)) { t16(e, (k == K_LDRH ? 0x8800 : 0x8000) | o >> 1 << 6 | rn << 3 | rt); return true; }
        }
    }
    if (off >= 0 && off < 4096) { t32(e, k | rn, rt << 12 | (uint32_t)off); return true; }
    if (off < 0 && off > -256) { t32(e, (k & ~0x80u) | rn, rt << 12 | 0xc00 | (uint32_t)-off); return true; }
    return false;
}
/* op rt, [rn, #off]! (pre) or [rn], #off: |off| < 256 */
static inline void e_mem_wb(t32_t *e, uint32_t k, uint32_t rt, uint32_t rn, int32_t off, bool pre) {
    uint32_t u = off < 0 ? (uint32_t)-off : (uint32_t)off;
    t32(e, (k & ~0x80u) | rn, rt << 12 | 0x900 | (uint32_t)pre << 10 | (uint32_t)(off >= 0) << 9 | u);
}
/* op rt, [rn, rm, LSL #sh], sh < 4 */
static inline void e_mem_reg(t32_t *e, uint32_t k, uint32_t rt, uint32_t rn, uint32_t rm, uint32_t sh) {
    if (!e->wide && !sh && lo3(rt, rn, rm)) {
        uint32_t o = k == K_STR ? 0 : k == K_STRH ? 1 : k == K_STRB ? 2 : k == K_LDRSB ? 3 :
                     k == K_LDR ? 4 : k == K_LDRH ? 5 : k == K_LDRB ? 6 : 7;
        t16(e, 0x5000 | o << 9 | rm << 6 | rn << 3 | rt); return;
    }
    t32(e, (k & ~0x80u) | rn, rt << 12 | sh << 4 | rm);
}
/* LDRD / STRD rt, rt2, [rn, #off]: off a multiple of 4, |off| < 1024 */
static inline void e_memd(t32_t *e, bool load, uint32_t rt, uint32_t rt2, uint32_t rn, int32_t off) {
    uint32_t u = off < 0 ? (uint32_t)-off : (uint32_t)off;
    t32(e, 0xe940 | (uint32_t)(off >= 0) << 7 | (uint32_t)load << 4 | rn, rt << 12 | rt2 << 8 | u >> 2);
}
/* LDMIA / LDMDB / STMIA / STMDB rn{!}, list: at least two registers, no sp, no pc */
static inline void e_ldm(t32_t *e, bool load, bool db, uint32_t rn, bool wb, uint32_t list) {
    if (!e->wide) {
        if (rn == 13 && wb && load && !db && !(list & ~0xffu)) { t16(e, 0xbc00 | list); return; }
        if (rn == 13 && wb && !load && db && !(list & ~0x40ffu)) { t16(e, 0xb400 | (list & 0x4000 ? 0x100 : 0) | (list & 0xff)); return; }
        if (rn < 8 && !db && !(list & ~0xffu)) {
            if (load && wb == !(list >> rn & 1)) { t16(e, 0xc800 | rn << 8 | list); return; }
            if (!load && wb && !(list >> rn & 1)) { t16(e, 0xc000 | rn << 8 | list); return; }
        }
    }
    t32(e, (db ? 0xe900 : 0xe880) | (uint32_t)wb << 5 | (uint32_t)load << 4 | rn, list);
}

/* VMOV between a core register and s0-s31 */
static inline void e_to_s(t32_t *e, uint32_t s, uint32_t r) { t32(e, 0xee00 | s >> 1, r << 12 | 0xa10 | (s & 1) << 7); }
static inline void e_from_s(t32_t *e, uint32_t r, uint32_t s) { t32(e, 0xee10 | s >> 1, r << 12 | 0xa10 | (s & 1) << 7); }

/* B.W and Bcc.W: `off` from the instruction's own address + 4 */
static inline void b_w(uint16_t *p, int32_t off) {
    uint32_t u = (uint32_t)off, s = u >> 31;
    p[0] = (uint16_t)(0xf000 | s << 10 | (u >> 12 & 0x3ff));
    uint32_t j1 = (~(u >> 23) ^ s) & 1, j2 = (~(u >> 22) ^ s) & 1;
    p[1] = (uint16_t)(0x9000 | j1 << 13 | j2 << 11 | (u >> 1 & 0x7ff));
}
static inline void bcc_w(uint16_t *p, uint32_t cond, int32_t off) {
    uint32_t u = (uint32_t)off;
    p[0] = (uint16_t)(0xf000 | (u >> 31) << 10 | cond << 6 | (u >> 12 & 0x3f));
    p[1] = (uint16_t)(0x8000 | (u >> 18 & 1) << 13 | (u >> 19 & 1) << 11 | (u >> 1 & 0x7ff));
}
static inline void e_b(t32_t *e, const void *to) {
    uint16_t *p = e->p;
    t32(e, 0, 0);
    if (!e->full) b_w(p, (int32_t)((uint32_t)(uintptr_t)to - ((uint32_t)(uintptr_t)p + e->away + 4)));
}

#endif
