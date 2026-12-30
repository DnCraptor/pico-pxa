/*
 * pico-pxa: the guest's instructions, ARM and Thumb, as the translator wants them.
 * SPDX-License-Identifier: MIT
 *
 * Every Thumb instruction of ARMv5TE does what some A32 one does, so that is all that the rest of the
 * translator has to know; the short host forms make 16 bits of it again. Bit 0 of a guest address says
 * that the code there is Thumb, as it does in lr, in function pointers and for BX: here it is never dropped.
 */
#ifndef XLAT_T16_H
#define XLAT_T16_H

#include "xlat.h"

typedef struct {
    uint32_t w;         /* A32; with condition 15: PLD or undefined */
    uint32_t len;
    uint32_t pcv;       /* what r15 reads as */
    uint32_t to;        /* where B, BL and BLX go */
} insn_t;

#define A32_BL 0xeb000000u              /* the place is in `to` */

/* 0: ARMv5TE has no such instruction. */
static inline uint32_t t16_to_a32(uint32_t h) {
    static const uint32_t imm8[4] = { 0xe3b00000, 0xe3500000, 0xe2900000, 0xe2500000 };         /* MOV CMP ADD SUB */
    static const uint32_t alu[16] = { 0xe0100000, 0xe0300000, 0xe1b00010, 0xe1b00030, 0xe1b00050, 0xe0b00000, 0xe0d00000, 0xe1b00070,
                                      0xe1100000, 0xe2700000, 0xe1500000, 0xe1700000, 0xe1900000, 0xe0100090, 0xe1d00000, 0xe1f00000 };
    static const uint32_t mem[8] = { 0xe7800000, 0xe18000b0, 0xe7c00000, 0xe19000d0, 0xe7900000, 0xe19000b0, 0xe7d00000, 0xe19000f0 };
    uint32_t d = h & 7, n = h >> 3 & 7, m = h >> 6 & 7, r = h >> 8 & 7, i5 = h >> 6 & 31, i8 = h & 0xff, op, load = (h >> 11 & 1) << 20;
    switch (h >> 12) {
    case 0: case 1:
        if ((h >> 11 & 3) != 3) return 0xe1b00000 | d << 12 | i5 << 7 | (h >> 11 & 3) << 5 | n;     /* LSL LSR ASR */
        return (h >> 9 & 1 ? 0xe0500000 : 0xe0900000) | (h >> 10 & 1) << 25 | n << 16 | d << 12 | m;
    case 2: case 3:
        op = h >> 11 & 3;
        return imm8[op] | (op ? r << 16 : 0) | (op != 1 ? r << 12 : 0) | i8;
    case 4:
        if (h >> 11 & 1) return 0xe59f0000 | r << 12 | i8 << 2;
        if (h >> 10 & 1) {
            uint32_t rd = (h >> 4 & 8) | d, rm = h >> 3 & 15;
            switch (h >> 8 & 3) {
            case 0: return 0xe0800000 | rd << 16 | rd << 12 | rm;
            case 1: return 0xe1500000 | rd << 16 | rm;
            case 2: return 0xe1a00000 | rd << 12 | rm;
            default: return d ? 0 : 0xe12fff10 | (h >> 7 & 1) << 5 | rm;                        /* BX, BLX */
            }
        }
        op = h >> 6 & 15;
        switch (op) {
        case 2: case 3: case 4: case 7: return alu[op] | d << 12 | n << 8 | d;                  /* shifts */
        case 8: case 10: case 11: return alu[op] | d << 16 | n;                                 /* TST CMP CMN */
        case 9: return alu[op] | n << 16 | d << 12;                                             /* NEG */
        case 13: return alu[op] | d << 16 | d << 8 | n;                                         /* MUL */
        case 15: return alu[op] | d << 12 | n;                                                  /* MVN */
        default: return alu[op] | d << 16 | d << 12 | n;
        }
    case 5: return mem[h >> 9 & 7] | n << 16 | d << 12 | m;
    case 6: return 0xe5800000 | load | n << 16 | d << 12 | i5 << 2;
    case 7: return 0xe5c00000 | load | n << 16 | d << 12 | i5;
    case 8: return 0xe1c000b0 | load | n << 16 | d << 12 | (i5 >> 3) << 8 | (i5 << 1 & 15);
    case 9: return 0xe58d0000 | load | r << 12 | i8 << 2;
    case 10: return (h >> 11 & 1 ? 0xe28d0f00 : 0xe28f0f00) | r << 12 | i8;
    case 11:
        if ((h & 0xff00) == 0xb000) return (h >> 7 & 1 ? 0xe24ddf00 : 0xe28ddf00) | (h & 0x7f);
        if ((h & 0xfe00) == 0xb400) return 0xe92d0000 | (h >> 8 & 1) << 14 | i8;
        if ((h & 0xfe00) == 0xbc00) return 0xe8bd0000 | (h >> 8 & 1) << 15 | i8;
        return (h & 0xff00) == 0xbe00 ? 0xe1200070 | (h & 0xf0) << 4 | (h & 15) : 0;            /* BKPT */
    case 12: return 0xe8800000 | load | (load && i8 >> r & 1 ? 0 : 1u << 21) | r << 16 | i8;
    case 13:
        if ((h >> 8 & 15) == 14) return 0;
        return (h >> 8 & 15) == 15 ? 0xef000000 | i8 : (h >> 8 & 15) << 28 | 0x0a000000;
    case 14: return h >> 11 & 1 ? 0 : 0xea000000;
    default: return 0;
    }
}

static __attribute__((noinline)) void t16_at(uint32_t pc, insn_t *i) {
    const uint16_t *p = XLAT_PTR(const uint16_t, pc - 1);
    uint32_t h = p[0], k = h >> 11, w = t16_to_a32(h);
    *i = (insn_t){ w ? w : 0xffff0000u | h, 2, pc + 3, pc + 4 };
    if (k == 9 || k == 20) i->pcv &= ~3u;                               /* LDR and ADD rd, pc, #n */
    else if (k == 26 || k == 27) i->to += (uint32_t)(int8_t)h * 2;
    else if (k == 28) i->to += (uint32_t)((int32_t)(h << 21) >> 20);
    else if (k == 30 && (p[1] >> 11 == 31 || (p[1] >> 11 == 29 && !(p[1] & 1)))) {              /* BL, BLX: always a pair */
        *i = (insn_t){ A32_BL, 4, pc + 3, pc + 4 + (uint32_t)((int32_t)(h << 21) >> 9) + (p[1] & 0x7ffu) * 2 };
        if (p[1] >> 11 == 29) i->to &= ~3u;                             /* to ARM code */
    }
}
static inline void insn_at(uint32_t pc, insn_t *i) {
    if (pc & 1) { t16_at(pc, i); return; }
    uint32_t w = *XLAT_PTR(const uint32_t, pc);
    i->len = 4;
    i->pcv = pc + 8;
    i->to = pc + 8 + (uint32_t)((int32_t)(w << 8) >> 6);
    if (w >> 25 == 0x7d) { i->to += (w >> 23 & 2) | 1; w = A32_BL; }                            /* BLX, to Thumb code */
    i->w = w;
}

#endif
