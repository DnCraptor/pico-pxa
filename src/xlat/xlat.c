/*
 * pico-pxa: ARMv5TE (A32, Thumb) -> Thumb-2 (Cortex-M33) translator: regions, code cache.
 * SPDX-License-Identifier: MIT
 *
 * A region is up to MAX_INSNS guest instructions reached from one entry without leaving
 * it: it runs on past conditional branches and past calls (the return address is an entry
 * of its own), so a small loop with calls in it stays in one piece. All of it is ARM or all
 * of it is Thumb code; bit 0 of every guest address here says which (t16.h).
 */
#include "xlat.h"
#include "t16.h"
#include "t32.h"

#define T 12u                       /* the scratch register; guest r12 is in S_R12 */
enum { S_CTX = 16, S_L1 = 17, S_R12 = 18, S_U = 19, S_LR = 22 };    /* xlat_rt.S has 20, 21 */

#define MAX_INSNS 64
#define L1_BITS   10                /* xlat_rt.S has it too */
#define L2_SIZE   4096
#define MAX_REGIONS 2048
#define MAX_CHECKS 8192             /* a power of two; three quarters are used */
#define RET_MAGIC XLAT_RETURN

#ifndef XLAT_COLD_BSS               /* tables looked at only on a miss: PSRAM in the firmware */
#define XLAT_COLD_BSS
#endif

typedef struct { uint32_t guest, host; } pair_t;
pair_t xlat_l1[1u << L1_BITS] __attribute__((aligned(8)));
static pair_t l2[L2_SIZE] XLAT_COLD_BSS;
/* checks: n_checks when it was made. With it, making a region again gives the same code. */
typedef struct { uint32_t guest, host, end, checks; } region_t;
static region_t regions[MAX_REGIONS] XLAT_COLD_BSS;             /* by address */
static region_t kept[XLAT_STOPPED] XLAT_COLD_BSS;               /* the same: they outlived a flush */
static uint32_t n_regions, n_kept, n_l2;
/* Instructions seen to use a low pointer: they get an address check in regions made after the
 * `nth` was found. */
static struct { uint32_t guest, nth; } checks[MAX_CHECKS] XLAT_COLD_BSS;
static uint32_t n_checks;

xlat_stats_t xlat_stats;
bool (*xlat_trap_hook)(xlat_regs_t *r, uint32_t insn);
bool (*xlat_plain_hook)(uint32_t fn);
xlat_low_t xlat_low;
uint32_t xlat_kdata;
uint32_t (*xlat_kernel_hook)(uint32_t guest);
void (*volatile xlat_yield)(void);
uint32_t (*xlat_stopped_hook)(uint32_t pc[XLAT_STOPPED]);

static uint16_t *arena, *arena_end, *arena_p;
static uint16_t *room;              /* the end of the free piece arena_p is in: a kept region or arena_end */
static uint32_t next_kept;          /* the kept region at `room` */
static uint32_t native_lo, native_hi;
static struct { uint32_t lo, hi; } const_range[XLAT_CONST_RANGES];
static uint32_t n_const;

/* xlat_rt.S */
extern const char xlat_dispatch[], xlat_link[], xlat_trap[], xlat_leave[], xlat_native[], xlat_native_plain[], xlat_rt_end[];
uint32_t xlat_at;
#define CODE(sym) ((const void *)((uintptr_t)(sym) & ~1u))

typedef struct { uint32_t target; uint32_t site; } exit_t;  /* site: arena offset << 4 | condition, 14 = B.W */

static inline void sync_code(void) { __asm__ volatile("dsb\n\tisb" ::: "memory"); }

/* ---- one region being made ---- */

typedef struct {
    t32_t e;
    uint32_t base;                  /* the entry's guest address */
    uint32_t at;                    /* the host address the code will run at */
    uint32_t checks;                /* those that count: the first so many */
    uint32_t pc, pcv, next, to;     /* the instruction being translated, what r15 reads as in it, the one behind it, its target */
    uint32_t n;
    uint32_t gpc[MAX_INSNS];        /* guest address and host code of each */
    uint16_t *host[MAX_INSNS];
    uint8_t leader[MAX_INSNS];      /* 1: a branch target, 2: a return address */
    uint8_t made[MAX_INSNS];
    struct { uint16_t *p; uint32_t target; uint8_t cond; } fix[MAX_INSNS];
    uint32_t n_fix;
    uint32_t known;                 /* registers with a constant in them */
    uint32_t val[16];
    /* the instruction */
    uint32_t used;                  /* guest registers it names */
    bool t_busy, u_busy, itable, jumped;
    uint32_t u;
    uint32_t r12_in;                /* the scratch register with guest r12 in it, or 0 */
    /* the open IT block */
    uint16_t *it_p;
    uint32_t it_n, it_cond;
    bool dry;                       /* a second pass to find addresses: no counting */
} tr_t;

static bool is_const(uint32_t a) {
    for (uint32_t i = 0; i < n_const; i++)
        if (a - const_range[i].lo < const_range[i].hi - const_range[i].lo) return true;
    return false;
}
static inline bool is_native(uint32_t a) { return a - native_lo < native_hi - native_lo; }
static inline uint32_t fetch(uint32_t guest) { return *XLAT_PTR(const uint32_t, guest); }
static inline uint32_t hash_check(uint32_t g) { return (g >> 2 ^ (g & 2) << 11) & (MAX_CHECKS - 1); }

static bool wants_check(const tr_t *t) {
    if (!xlat_low.size || !n_checks) return false;
    for (uint32_t i = hash_check(t->pc); checks[i].guest; i = (i + 1) & (MAX_CHECKS - 1))
        if (checks[i].guest == t->pc) return checks[i].nth <= t->checks;
    return false;
}
/* false: a region with the first `have` checks had this one, or there is no room for it. */
static bool add_check(uint32_t guest, uint32_t have) {
    uint32_t i = hash_check(guest);
    for (; checks[i].guest; i = (i + 1) & (MAX_CHECKS - 1)) if (checks[i].guest == guest) return checks[i].nth > have;
    if (n_checks >= MAX_CHECKS * 3 / 4) return false;
    checks[i].guest = guest;
    checks[i].nth = ++n_checks;                         /* regions made before it are as they were */
    return true;
}

/* ---- registers ---- */

/* A scratch register for this instruction: T, then a low register put aside in s19. */
static uint32_t scratch(tr_t *t) {
    if (!t->t_busy) { t->t_busy = true; return T; }
    if (t->u_busy) { t->e.full = true; t->u = 0xff; return 0; }     /* 0xff: give the instruction up */
    uint32_t u = 0;
    while (t->used >> u & 1) u++;
    t->u = u;
    t->u_busy = true;
    e_to_s(&t->e, S_U, u);
    return u;
}
static void drop_u(tr_t *t) {
    if (t->u_busy) { e_from_s(&t->e, t->u, S_U); t->u_busy = false; }
}
/* The host register with guest r's value; pcv: what r15 reads as */
static uint32_t src(tr_t *t, uint32_t r, uint32_t pcv) {
    if (r != 12 && r != 15) return r;
    if (r == 12 && t->r12_in) return t->r12_in;
    uint32_t s = scratch(t);
    if (r == 12) { e_from_s(&t->e, s, S_R12); if (s) t->r12_in = s; }
    else e_mov32(&t->e, s, pcv);
    return s;
}
/* ... never sp, for the encodings that cannot have it */
static uint32_t src_nosp(tr_t *t, uint32_t r, uint32_t pcv) {
    if (r != 13) return src(t, r, pcv);
    uint32_t s = scratch(t);
    e_reg(&t->e, MOV, false, s, 15, 13, LSL, 0);
    return s;
}
static inline bool is_tmp(const tr_t *t, uint32_t h) { return h == T || (t->u_busy && h == t->u); }
static inline uint32_t dst(uint32_t r) { return r == 12 || r == 15 ? T : r; }

static void forget(tr_t *t, uint32_t r) { t->known &= ~(1u << r); }
static void learn(tr_t *t, uint32_t r, uint32_t v) { t->known |= 1u << r; t->val[r] = v; }

/* The result is in dst(r): put it where guest r lives. */
static void done(tr_t *t, uint32_t r) {
    if (r == 12) e_to_s(&t->e, S_R12, T);
    if (r != 15) forget(t, r);
}

/* ---- leaving ---- */

/* An exit not linked yet: 16 bytes. Its head becomes a B.W to the target on first use. */
static void exit_stub(tr_t *t, uint32_t target, uint16_t *site, uint32_t cond) {
    t32_t *e = &t->e;
    uint16_t *head = e->p;
    if (e->p + 9 > e->end) { e->full = true; return; }
    uint32_t n = e->n;
    if (!site) { site = head; cond = 14; }
    uint32_t pad = ((uintptr_t)head & 2) ? 2 : 0;                       /* the data word-aligned */
    uint32_t off = 8 + pad - (((uint32_t)(uintptr_t)head + 4) & ~3u) + (uint32_t)(uintptr_t)head;
    e_addw(e, false, T, 15, off);                                       /* ADR.W T, data */
    e_b(e, CODE(xlat_link));
    if (pad) *e->p++ = 0xbf00;
    exit_t *x = (exit_t *)(void *)e->p;
    x->target = target;
    x->site = ((uint32_t)(uintptr_t)site + e->away - (uint32_t)(uintptr_t)arena) << 4 | cond;
    e->p += 4;
    e->n = n;
    if (!t->dry) xlat_stats.exit_bytes += (uint32_t)((uint8_t *)e->p - (uint8_t *)head);
}

static int region_index(const tr_t *t, uint32_t guest) {
    for (uint32_t i = 0; i < t->n; i++) if (t->gpc[i] == guest) return (int)i;
    return -1;
}

/* Go to a known guest address. */
static void jump(tr_t *t, uint32_t target) {
    drop_u(t);
    int i = region_index(t, target);
    if (i >= 0 && t->leader[i]) {
        uint16_t *p = t->e.p;
        t32(&t->e, 0, 0);
        if (t->e.full) return;
        if (t->made[i]) b_w(p, (int32_t)((uintptr_t)t->host[i] - ((uintptr_t)p + 4)));
        else { t->fix[t->n_fix].p = p; t->fix[t->n_fix].cond = 14; t->fix[t->n_fix++].target = target; }
    } else {
        exit_stub(t, target, 0, 14);
        t->itable = false;
    }
    t->jumped = true;
}
/* Go to the guest address in T. */
static void jump_t(tr_t *t) {
    drop_u(t);
    e_b(&t->e, CODE(xlat_dispatch));
    t->jumped = true;
}
/* ... to where a computation has put it: before ARMv7 that never changes to the other state */
static void jump_same(tr_t *t) {
    if (t->pc & 1) e_imm(&t->e, ORR, false, T, T, 1, 1);
    jump_t(t);
}

/* Hand the instruction to xlat_trap_c(), which also says where to go on. */
static void trap(tr_t *t, uint32_t insn) {
    t32_t *e = &t->e;
    drop_u(t);
    uint32_t n = e->n;
    if (e->p + 9 > e->end) { e->full = true; return; }
#ifdef XLAT_SWEEP
    xlat_sweep_trap(insn);
#endif
    uint32_t pad = ((uintptr_t)e->p & 2) ? 2 : 0;
    uint32_t off = 8 + pad - (((uint32_t)(uintptr_t)e->p + 4) & ~3u) + (uint32_t)(uintptr_t)e->p;
    e_addw(e, false, T, 15, off);
    e_b(e, CODE(xlat_trap));
    if (pad) *e->p++ = 0xbf00;
    ((uint32_t *)(void *)e->p)[0] = t->pc;
    ((uint32_t *)(void *)e->p)[1] = insn;
    e->p += 4;
    e->n = n + 1;
    t->itable = false;
    t->jumped = true;
}

/* A call to a constant address goes where it ends up: through an import thunk (LDR r12, =slot; LDR pc, [r12],
 * for ARMv4T LDR r12, [r12]; BX r12) and what linkers put between ARM and Thumb code, Microsoft's (LDR r12, =to;
 * BX r12 and PUSH {r3}; LDR r3, =to; MOV r12, r3; POP {r3}; BX r12) and GNU's (BX pc; NOP). r12 is not set then. */
static bool constant(uint32_t a, uint32_t *v) {
    a = xlat_map(a);
    if ((a & 3) || !is_const(a)) return false;
    *v = *(const uint32_t *)(uintptr_t)a;
    return true;
}
static uint32_t through_thunk(uint32_t at) {
    for (int i = 0; i < 4 && !is_native(at); i++) {
        uint32_t a, b, c, to;
        if (at & 1) {
            const uint16_t *p = XLAT_PTR(const uint16_t, at - 1);
            if (!is_const((uint32_t)(uintptr_t)p)) break;
            if (p[0] == 0x4778 && !(at & 2)) { at += 3; continue; }
            if (p[0] != 0xb408 || p[1] >> 8 != 0x4b || p[2] != 0x469c || p[3] != 0xbc08 || p[4] != 0x4760) break;
            if (!constant(((at + 5) & ~3u) + (p[1] & 0xffu) * 4, &to)) break;
        } else {
            if (!constant(at, &a) || !constant(at + 4, &b) || (a & 0xfffff000u) != 0xe59fc000u || !constant(at + 8 + (a & 0xfff), &to)) break;
            if (b == 0xe59cf000u || (b == 0xe59cc000u && constant(at + 8, &c) && c == 0xe12fff1cu)) { if (!constant(to, &to)) break; }
            else if (b != 0xe12fff1cu) break;
        }
        if (!is_native(to) && (to & 3) == 2) break;
        at = to;
    }
    return at;
}

/* BL and its relatives. lr gets the guest's return address, never a host one: no stack
 * ever points into the arena, so it can be emptied at any time. */
static void call_const(tr_t *t, uint32_t target) {
    e_mov32(&t->e, 14, t->next);
    forget(t, 14);
    jump(t, through_thunk(target));
    t->itable = false;
}

/* ---- data processing ---- */

static uint32_t ror32(uint32_t v, uint32_t n) { return n ? v >> n | v << (32 - n) : v; }

static bool alu_const(uint32_t op, uint32_t a, uint32_t b, uint32_t *r) {
    switch (op) {
    case AND: *r = a & b; return true;
    case EOR: *r = a ^ b; return true;
    case SUB: *r = a - b; return true;
    case RSB: *r = b - a; return true;
    case ADD: *r = a + b; return true;
    case ORR: *r = a | b; return true;
    case MOV: *r = b; return true;
    case BIC: *r = a & ~b; return true;
    case MVN: *r = ~b; return true;
    default: return false;
    }
}
static bool known_reg(const tr_t *t, uint32_t r, uint32_t pcv, uint32_t *v) {
    if (r == 15) { *v = pcv; return true; }
    *v = t->val[r];
    return t->known >> r & 1;
}

static void tr_alu(tr_t *t, uint32_t w) {
    t32_t *e = &t->e;
    uint32_t op = w >> 21 & 15, rn = w >> 16 & 15, rd = w >> 12 & 15, rm = w & 15;
    bool s = w >> 20 & 1, imm = w >> 25 & 1, byreg = !imm && (w >> 4 & 1);
    bool test = op >= TST && op <= CMN, unary = op == MOV || op == MVN;
    bool logical = (0xf303u >> op) & 1;                 /* AND EOR TST TEQ ORR MOV BIC MVN */
    uint32_t type = w >> 5 & 3, sh = w >> 7 & 31, pcv = t->pcv + (byreg ? 4 : 0);
    uint32_t v = imm ? ror32(w & 0xff, (w >> 8 & 15) * 2) : 0;

    if (rd == 15 && !test && s) { trap(t, w); return; }                 /* returns from exceptions */
    t->used = (unary ? 0 : 1u << rn) | (imm ? 0 : 1u << rm) | (byreg ? 1u << (w >> 8 & 15) : 0) | (test ? 0 : 1u << rd);

    /* Constants: always when the pc is an operand, else only remembered */
    uint32_t cv = 0, a = 0, b = v;
    bool konst = !test && !byreg && (unary || known_reg(t, rn, pcv, &a)) &&
                 (imm || (type == LSL && known_reg(t, rm, pcv, &b)));
    if (konst && !imm) b <<= sh;
    konst = konst && alu_const(op, a, b, &cv);
    if (konst && !s && ((!unary && rn == 15) || (!imm && rm == 15) || rd == 15)) {
        if (rd == 15) { jump(t, is_native(cv) ? cv : t->pc & 1 ? cv | 1 : cv & ~3u); return; }
        e_mov32(e, dst(rd), cv);
        done(t, rd);
        learn(t, rd, cv);
        return;
    }

    uint32_t hn = 15, hd = test ? 15 : dst(rd);
    bool addsub = op == ADD || op == SUB || op == CMP || op == CMN;
    if (!unary) hn = addsub ? src(t, rn, pcv) : src_nosp(t, rn, pcv);

    if (op == RSC) {                                                    /* op2 - rn - !C = op2 + ~rn + C */
        uint32_t h = is_tmp(t, hn) ? hn : scratch(t), o;
        if (h == t->r12_in) t->r12_in = 0;
        e_reg(e, MVN, false, h, 15, hn, LSL, 0);
        hn = h;
        op = ADC;
        o = 0;
        if (imm) {                                                      /* ADC is commutative */
            if (t32_modimm(v) < 0) { o = scratch(t); e_mov32(e, o, v); e_reg(e, ADC, s, hd, hn, o, LSL, 0); }
            else e_imm(e, ADC, s, hd, hn, t32_modimm(v), v);
            drop_u(t); done(t, rd);
            if (rd == 15) jump_same(t);
            return;
        }
    }

    if (imm) {
        bool rot = w >> 8 & 15;
        int32_t m = t32_modimm(v);
        if (hd == 13 && !(hn == 13 && addsub)) hd = T;
        if (s && logical && rot && (m < 0 || v < 256)) {                /* C = bit 31 of the constant */
            uint32_t h = scratch(t);
            e_mov32(e, h, v << 1 | v >> 31);
            e_reg(e, op, true, hd, hn, h, ROR, 1);
        } else if (m >= 0) {
            e_imm(e, op, s, hd, hn, m, v);
        } else if (!s && op == MOV) {
            e_mov32(e, hd, v);
        } else if (!s && op == MVN) {
            e_mov32(e, hd, ~v);
        } else if (!s && (op == ADD || op == SUB) && v < 4096) {
            e_addw(e, op == SUB, hd, hn, v);
        } else if (!s && (op == AND || op == BIC) && (m = t32_modimm(~v)) >= 0) {
            e_imm(e, op == AND ? BIC : AND, false, hd, hn, m, ~v);
        } else {
            uint32_t h = scratch(t);
            e_mov32(e, h, v);
            e_reg(e, op, s, hd, hn, h, LSL, 0);
        }
    } else if (byreg) {
        uint32_t hm = src_nosp(t, rm, pcv), hs = src_nosp(t, w >> 8 & 15, pcv);
        if (op == MOV && hd != 13) {
            e_shift(e, type, s, hd, hm, hs);
        } else {
            uint32_t h = is_tmp(t, hm) && hm != hn ? hm : is_tmp(t, hs) && hs != hn ? hs : scratch(t);
            e_shift(e, type, s && logical, h, hm, hs);
            if (hd == 13) hd = T;
            e_reg(e, op, s, hd, hn, h, LSL, 0);
        }
    } else {
        bool plain = type == LSL && sh == 0;
        if (op == MOV && plain && !s) {
            e_reg(e, MOV, false, hd, 15, src(t, rm, pcv), LSL, 0);
        } else {
            uint32_t hm = src_nosp(t, rm, pcv);
            if (hd == 13 && !(hn == 13 && addsub && type == LSL && sh < 4)) hd = T;
            e_reg(e, op, s, hd, hn, hm, type, sh);
        }
    }
    drop_u(t);
    if (test) return;
    if (rd == 13 && hd == T) e_reg(e, MOV, false, 13, 15, T, LSL, 0);
    done(t, rd);
    if (konst) learn(t, rd, cv);
    if (rd == 15) jump_same(t);
}

/* ---- memory ---- */

/* s: a guest address in a scratch register -> the host's, flags untouched */
static void low_fix(tr_t *t, uint32_t s) {
    t32_t *e = &t->e;
    uint32_t u = 0;
    while ((t->used >> u & 1) || u == s) u++;
    if (t->u_busy) { while ((t->used >> u & 1) || u == s || u == t->u) u++; }
    if (u > 7) { e->full = true; t->u = 0xff; return; }
    uint32_t park = t->u_busy ? S_LR : S_U;
    e_to_s(e, park, u);
    e_reg(e, MOV, false, u, 15, s, LSR, 25);                            /* CE's VA_SECTION */
    uint16_t *p = e->p;
    t16(e, 0);
    e_imm(e, ADD, false, s, s, t32_modimm(xlat_low.delta & 0xff000000u), xlat_low.delta & 0xff000000u);
    if (xlat_low.delta & 0xff0000u)
        e_imm(e, ADD, false, s, s, t32_modimm(xlat_low.delta & 0xff0000u), xlat_low.delta & 0xff0000u);
    if (!e->full) *p = (uint16_t)(0xb900 | (uint32_t)(e->p - p - 2) << 3 | u);  /* CBNZ u, here */
    e_from_s(e, u, park);
    t->itable = false;
}

/* An access through a constant: the host address, if it is worth one. */
static bool const_addr(uint32_t a, uint32_t *host) {
    *host = a - XLAT_KDATA < XLAT_KDATA_SIZE && xlat_kdata ? a - XLAT_KDATA + xlat_kdata : xlat_map(a);
    return *host != a;
}

static const uint16_t kinds[4][2] = { { 0, 0 }, { K_STRH, K_LDRH }, { 0, K_LDRSB }, { 0, K_LDRSH } };

/* LDR, STR and their byte and halfword forms */
static void tr_mem(tr_t *t, uint32_t w, uint32_t k, bool load, bool immoff, uint32_t off, uint32_t type, uint32_t sh) {
    t32_t *e = &t->e;
    uint32_t rn = w >> 16 & 15, rt = w >> 12 & 15, rm = w & 15;
    bool pre = w >> 24 & 1, up = w >> 23 & 1, wb = !pre || (w >> 21 & 1);
    int32_t o = up ? (int32_t)off : -(int32_t)off;
    uint32_t a, h;

    t->used = 1u << rn | 1u << rt | (immoff ? 0 : 1u << rm);
    if (wb && (rn == 15 || rn == rt || (rn == 13 && !immoff && !(type == LSL && sh < 4)))) { trap(t, w); return; }

    /* A constant address: literals, the import table, globals of a fixed EXE */
    if (immoff && !wb && known_reg(t, rn, t->pcv, &a)) {
        a += (uint32_t)o;
        h = xlat_map(a);
        if (k == K_LDR && !(h & 3) && is_const(h)) {
            uint32_t v = *(const uint32_t *)(uintptr_t)h;
            if (rt == 15) { jump(t, v); return; }
            uint32_t d = dst(rt);
            e_mov32(e, d == 13 ? T : d, v);
            if (d == 13) e_reg(e, MOV, false, 13, 15, T, LSL, 0);
            done(t, rt);
            learn(t, rt, v);
            return;
        }
        if (rn == 15 || const_addr(a, &h)) {
            uint32_t s = scratch(t), d = load ? dst(rt) : src(t, rt, t->pcv);
            e_mov32(e, s, h);
            e_mem(e, k, d, s, 0);
            drop_u(t);
            if (load) { done(t, rt); if (rt == 15) jump_t(t); }
            return;
        }
    }

    bool chk = rn != 13 && wants_check(t);
    uint32_t d = load ? dst(rt) : src(t, rt, t->pcv);
    uint32_t hn = src(t, rn, t->pcv), hm = 0;
    if (!immoff) hm = src_nosp(t, rm, t->pcv);

    if (chk) {
        uint32_t s = (hn == T && !wb) || !t->t_busy ? T : scratch(t);
        t->t_busy = true;
        if (!pre) e_reg(e, MOV, false, s, 15, hn, LSL, 0);
        else if (!immoff) e_reg(e, up ? ADD : SUB, false, s, hn, hm, type, sh);
        else if (!e_addi(e, s, hn, o)) { e_mov32(e, s, (uint32_t)o); e_reg(e, ADD, false, s, hn, s, LSL, 0); }
        low_fix(t, s);
        if (wb && immoff) { if (!e_addi(e, hn, hn, o)) { trap(t, w); return; } }
        else if (wb) e_reg(e, up ? ADD : SUB, false, hn, hn, hm, type, sh);
        e_mem(e, k, d, s, 0);
        drop_u(t);
    } else if (immoff && !wb) {
        if (!e_mem(e, k, d, hn, o)) {
            uint32_t s = hn == T || !t->t_busy ? T : scratch(t);
            if (!e_addi(e, s, hn, o)) { trap(t, w); return; }
            e_mem(e, k, d, s, 0);
        }
        drop_u(t);
    } else if (immoff && off < 256) {
        e_mem_wb(e, k, d, hn, o, pre);
        drop_u(t);
    } else if (immoff) {
        if (pre) e_addi(e, hn, hn, o);
        e_mem(e, k, d, hn, 0);
        if (!pre) e_addi(e, hn, hn, o);
        drop_u(t);
    } else if (!wb) {
        if (up && type == LSL && sh < 4 && hn != 15) e_mem_reg(e, k, d, hn, hm, sh);
        else {
            uint32_t s = is_tmp(t, hn) && hn != d ? hn : is_tmp(t, hm) && hm != d ? hm : scratch(t);
            e_reg(e, up ? ADD : SUB, false, s, hn, hm, type, sh);
            e_mem(e, k, d, s, 0);
        }
        drop_u(t);
    } else {
        if (pre) {
            e_reg(e, up ? ADD : SUB, false, hn, hn, hm, type, sh);
            e_mem(e, k, d, hn, 0);
        } else {
            if (load && rt == rm) { uint32_t s = scratch(t); e_reg(e, MOV, false, s, 15, hm, LSL, 0); hm = s; }
            e_mem(e, k, d, hn, 0);
            e_reg(e, up ? ADD : SUB, false, hn, hn, hm, type, sh);
        }
        drop_u(t);
    }
    if (wb) {
        if (rn == 12) { if (d == T && load) { trap(t, w); return; } e_to_s(e, S_R12, hn); }
        forget(t, rn);
    }
    if (load) { done(t, rt); if (rt == 15) jump_t(t); }
}

static void tr_memd(tr_t *t, uint32_t w) {
    t32_t *e = &t->e;
    uint32_t rn = w >> 16 & 15, rt = w >> 12 & 15, rm = w & 15;
    bool load = !(w >> 5 & 1), pre = w >> 24 & 1, up = w >> 23 & 1, wb = !pre || (w >> 21 & 1), immoff = w >> 22 & 1;
    uint32_t off = (w >> 4 & 0xf0) | (w & 15);
    if ((rt & 1) || rt >= 12 || rn == 15 || (off & 3 && immoff) || (wb && (rn == rt || rn == rt + 1 || rn == 12)) || rm == 15) { trap(t, w); return; }
    int32_t o = up ? (int32_t)off : -(int32_t)off;
    t->used = 1u << rn | 3u << rt | (immoff ? 0 : 1u << rm);
    bool chk = rn != 13 && wants_check(t);
    uint32_t hn = src(t, rn, 0), hm = immoff ? 0 : src_nosp(t, rm, 0), a = hn;
    if (!immoff && load && wb && !pre && (rm == rt || rm == rt + 1)) { trap(t, w); return; }
    if (pre && (!immoff || chk || wb)) {
        if (!wb) a = hn == T || hm == T || !t->t_busy ? T : scratch(t);
        t->t_busy |= a == T;
        if (immoff) e_addi(e, a, hn, o);
        else e_reg(e, up ? ADD : SUB, false, a, hn, hm, LSL, 0);
        o = 0;
    }
    if (chk) {
        if (a != T) { uint32_t s = scratch(t); e_reg(e, MOV, false, s, 15, a, LSL, 0); a = s; }
        low_fix(t, a);
    }
    e_memd(e, load, rt, rt + 1, a, pre ? o : 0);
    if (!pre) {
        if (immoff) e_addi(e, hn, hn, o);
        else e_reg(e, up ? ADD : SUB, false, hn, hn, hm, LSL, 0);
    }
    drop_u(t);
    if (wb) forget(t, rn);
    if (load) { forget(t, rt); forget(t, rt + 1); }
}

static void tr_ldm(tr_t *t, uint32_t w) {
    t32_t *e = &t->e;
    uint32_t rn = w >> 16 & 15, list = w & 0xffff, n = (uint32_t)__builtin_popcount(list);
    bool load = w >> 20 & 1, wb = w >> 21 & 1, up = w >> 23 & 1, before = w >> 24 & 1;
    int32_t size = (int32_t)n * 4, first = up ? (before ? 4 : 0) : (before ? -size : 4 - size);
    if (!n || (w >> 22 & 1) || rn == 15) { trap(t, w); return; }
    if (wb && (list >> rn & 1)) { trap(t, w); return; }
    if (n == 1 && !(list >> 13)) {                      /* LDR, STR */
        uint32_t r = (uint32_t)__builtin_ctz(list), off = before || !wb ? (uint32_t)(first < 0 ? -first : first) : 4;
        bool neg = before || !wb ? first < 0 : !up, p = before || !wb;
        w = (w & 0xf00f0000u) | 0x04000000u | (uint32_t)p << 24 | (uint32_t)!neg << 23 | (uint32_t)(wb && p) << 21 |
            (uint32_t)load << 20 | r << 12 | off;
        tr_mem(t, w, load ? K_LDR : K_STR, load, true, off, LSL, 0);
        return;
    }
    t->used = list | 1u << rn;
    bool chk = rn != 13 && wants_check(t);
    uint32_t hl = list & 0x5fff;                        /* what LDM and STM take as they are */
    if (load && list >> 15) hl |= list >> 14 & 1 || list >> 12 & 1 ? 0x10000u : 1u << T;

    if (n > 1 && !(list >> 13 & 1) && !(hl >> 16) && (load || !(list >> 15)) && rn != 12) {
        bool ia = up && !before, db = !up && before;
        if (list >> 12 & 1 && !load) { e_from_s(e, T, S_R12); t->t_busy = true; }
        if ((ia || db) && !chk) {
            e_ldm(e, load, db, rn, wb, hl);
        } else {
            uint32_t b = !t->t_busy ? scratch(t) : (list >> 12 & 1) ? scratch(t) : T;
            if (hl >> b & 1 && b != T) { trap(t, w); return; }
            e_addi(e, b, rn, first);
            if (chk) low_fix(t, b);
            if (wb) e_addi(e, rn, rn, up ? size : -size);
            e_ldm(e, load, false, b, false, hl);
        }
        drop_u(t);
        if (load && list >> 12 & 1) e_to_s(e, S_R12, T);
    } else {
        /* One register at a time. sp: moved down before stores below it, loaded last. */
        if (chk) { trap(t, w); return; }
        uint32_t hn = src(t, rn, 0);
        int32_t at = first, upd = up ? size : -size, moved = 0;
        if (rn == 12 && (list & 0x9000 || (n > 1 && load && wb))) { trap(t, w); return; }
        if (rn == 12 && !load && list >> 15) { trap(t, w); return; }
        if (!load && wb && rn == 13 && upd < 0) { e_addi(e, 13, 13, upd); moved = upd; }
        int32_t base_at = 0, pc_at = 0;
        for (uint32_t r = 0; r < 16; r++) {
            if (!(list >> r & 1)) continue;
            int32_t o = at - moved;
            at += 4;
            if (load) {
                if (r == rn) { base_at = o; continue; }
                if (r == 13) { e_mem(e, K_LDR, T, hn, o); e_reg(e, MOV, false, 13, 15, T, LSL, 0); continue; }
                if (r == 15) { pc_at = o; continue; }
                e_mem(e, K_LDR, dst(r), hn, o);
                if (r == 12) e_to_s(e, S_R12, T);
            } else {
                uint32_t h = r;
                if (r == 12) { h = T; e_from_s(e, T, S_R12); }
                else if (r == 15) { h = T; e_mov32(e, T, t->pcv); }
                else if (r == 13) { h = T; e_addi(e, T, 13, -moved); }
                e_mem(e, K_STR, h, hn, o);
            }
        }
        if (load && list >> 15) e_mem(e, K_LDR, T, hn, pc_at);
        if (load && list >> rn & 1) e_mem(e, K_LDR, rn, hn, base_at);
        else if (wb && !moved) { e_addi(e, hn, hn, upd); if (rn == 12) e_to_s(e, S_R12, hn); }
        drop_u(t);
    }
    if (wb) forget(t, rn);
    if (load) {
        t->known &= ~list;
        if (list >> 15) jump_t(t);
    }
}

/* ---- multiplies and the v5TE extras ---- */

static void tr_mul(tr_t *t, uint32_t w) {
    t32_t *e = &t->e;
    uint32_t op = w >> 21 & 7, d = w >> 16 & 15, a = w >> 12 & 15, rs = w >> 8 & 15, rm = w & 15;
    bool s = w >> 20 & 1;
    if (d == 15 || rs == 15 || rm == 15 || (op != 0 && a == 15) || (1u << d | 1u << rs | 1u << rm) >> 13 & 1) { trap(t, w); return; }
    t->used = 1u << d | 1u << rs | 1u << rm | (op ? 1u << a : 0);
    uint32_t hm = src(t, rm, 0), hs = rs == rm ? hm : src(t, rs, 0);
    if (op == 0) {                                                      /* MUL */
        bool ns = !e->wide && s && !e->it && lo3(d, hm, hs) && (d == hm || d == hs);
        if (ns) t16(e, 0x4340 | (d == hm ? hs : hm) << 3 | d);
        else t32(e, 0xfb00 | hm, 0xf000 | dst(d) << 8 | hs);
        if (ns) s = false;                                              /* the 16-bit MULS sets N and Z only */
    } else if (op == 1) {                                               /* MLA */
        uint32_t ha = a == rm ? hm : a == rs ? hs : src(t, a, 0);
        t32(e, 0xfb00 | hm, ha << 12 | dst(d) << 8 | hs);
    } else if (op >= 4) {                                               /* d: high, a: low */
        static const uint16_t o[4] = { 0xfba0, 0xfbe0, 0xfb80, 0xfbc0 };        /* UMULL UMLAL SMULL SMLAL */
        bool r12 = a == 12 || d == 12;
        if (r12 && (s || a == d)) { trap(t, w); return; }
        if (r12 && (op & 1) && rs != 12 && rm != 12) { if (t->t_busy) { trap(t, w); return; } e_from_s(e, T, S_R12); }
        t32(e, o[op - 4] | hm, dst(a) << 12 | dst(d) << 8 | hs);
        if (r12) e_to_s(e, S_R12, T);
        if (s) {                                                        /* N of the high word, Z of both */
            t->t_busy = true;
            e_reg(e, MOV, false, T, 15, a, LSR, 1);
            e_reg(e, ORR, false, T, T, a, LSL, 0);
            e_imm(e, BIC, false, T, T, t32_modimm(0x80000000u), 0x80000000u);
            e_reg(e, ORR, true, T, T, d, LSL, 0);
        }
        drop_u(t);
        forget(t, a); forget(t, d);
        return;
    } else { trap(t, w); return; }
    drop_u(t);
    if (s) e_reg(e, MOV, true, dst(d), 15, dst(d), LSL, 0);
    done(t, d);
}

/* SMULxy, SMLAxy, SMLAWy, SMULWy, SMLALxy, QADD..., CLZ: Cortex-M33 has them all */
static bool tr_dsp(tr_t *t, uint32_t w) {
    t32_t *e = &t->e;
    uint32_t op = w >> 21 & 3, d = w >> 16 & 15, a = w >> 12 & 15, rs = w >> 8 & 15, rm = w & 15;
    uint32_t all = 1u << d | 1u << a | 1u << rs | 1u << rm;
    if ((w & 0x0ff000f0u) == 0x01600010u) {                             /* CLZ */
        if (a == 15 || rm == 15 || a == 13 || rm == 13) return false;
        t->used = 1u << a | 1u << rm;
        uint32_t hm = src(t, rm, 0);
        t32(e, 0xfab0 | hm, 0xf080 | dst(a) << 8 | hm);
        done(t, a);
        return true;
    }
    if ((w & 0x0f9000f0u) == 0x01000050u) {                             /* QADD QSUB QDADD QDSUB: rd = rm op rn */
        static const uint8_t o2[4] = { 8, 10, 9, 11 };
        all = 1u << d | 1u << a | 1u << rm;
        if (all & 0xa000u) return false;
        t->used = all;
        uint32_t hm = src(t, rm, 0), hn = d == rm ? hm : src(t, d, 0);
        t32(e, 0xfa80 | hn, 0xf000 | dst(a) << 8 | (uint32_t)o2[op] << 4 | hm);
        drop_u(t);
        done(t, a);
        return true;
    }
    if ((w & 0x0f900090u) != 0x01000080u) return false;
    uint32_t x = w >> 5 & 1, y = w >> 6 & 1;
    if ((op == 3 || (op == 1 && x)) && a == 0) all &= ~1u | 1u << d | 1u << rs | 1u << rm;
    if (all & 0xa000u) return false;
    t->used = all;
    uint32_t hm = src(t, rm, 0), hs = rs == rm ? hm : src(t, rs, 0);
    if (op == 2) {                                                      /* SMLALxy: d high, a low */
        if ((a == 12 || d == 12) && rs != 12 && rm != 12) e_from_s(e, T, S_R12);
        t32(e, 0xfbc0 | hm, dst(a) << 12 | dst(d) << 8 | 0x80 | x << 5 | y << 4 | hs);
        if (a == 12 || d == 12) e_to_s(e, S_R12, T);
        drop_u(t);
        forget(t, a); forget(t, d);
        return true;
    }
    uint32_t ha = 15;
    if (op == 0 || (op == 1 && !x)) ha = a == rm ? hm : a == rs ? hs : src(t, a, 0);
    if (op == 1) t32(e, 0xfb30 | hm, ha << 12 | dst(d) << 8 | y << 4 | hs);     /* SMLAWy, SMULWy */
    else t32(e, 0xfb10 | hm, ha << 12 | dst(d) << 8 | x << 5 | y << 4 | hs);    /* SMLAxy, SMULxy */
    drop_u(t);
    done(t, d);
    return true;
}

/* ---- one instruction ---- */

static void tr_insn(tr_t *t, uint32_t w) {
    t32_t *e = &t->e;
    switch (w >> 25 & 7) {
    case 0:
        if ((w & 0x90) == 0x90) {                                       /* multiplies, halfwords, doubles */
            uint32_t k = w >> 5 & 3;
            bool load = w >> 20 & 1;
            if (k == 0) {
                if (!(w >> 24 & 1)) tr_mul(t, w);
                else trap(t, w);                                        /* SWP */
                return;
            }
            if (!load && k >= 2) { tr_memd(t, w); return; }
            tr_mem(t, w, kinds[k][load], load, w >> 22 & 1, (w >> 4 & 0xf0) | (w & 15), LSL, 0);
            return;
        }
        if ((w & 0x01900000u) == 0x01000000u) {                         /* the TST...CMN space without S */
            if ((w & 0x0fffffd0u) == 0x012fff10u) {                     /* BX, BLX */
                uint32_t rm = w & 15, v;
                bool link = w >> 5 & 1;
                t->used = 1u << rm;
                if (known_reg(t, rm, t->pcv, &v) && (is_native(v) || (v & 3) != 2)) {
                    if (link) call_const(t, v); else jump(t, v);
                    return;
                }
                if (rm == 12) e_from_s(e, T, S_R12);
                else if (rm == 15) e_mov32(e, T, t->pcv);
                else e_reg(e, MOV, false, T, 15, rm, LSL, 0);
                if (link) e_mov32(e, 14, t->next);
                jump_t(t);
                return;
            }
            if (!tr_dsp(t, w)) trap(t, w);                              /* MRS, MSR, BKPT too */
            return;
        }
        tr_alu(t, w);
        return;
    case 1:
        if ((w & 0x01900000u) == 0x01000000u) { trap(t, w); return; }   /* MSR #imm */
        tr_alu(t, w);
        return;
    case 2:
    case 3: {
        bool load = w >> 20 & 1, byte = w >> 22 & 1, reg = w >> 25 & 1;
        if (reg && (w >> 4 & 1)) { trap(t, w); return; }
        if (byte && (w >> 12 & 15) == 15) { trap(t, w); return; }
        tr_mem(t, w, byte ? (load ? K_LDRB : K_STRB) : (load ? K_LDR : K_STR), load, !reg,
               w & 0xfff, w >> 5 & 3, w >> 7 & 31);
        return;
    }
    case 4:
        tr_ldm(t, w);
        return;
    case 5:
        if (w >> 24 & 1) call_const(t, t->to);
        else jump(t, t->to);
        return;
    default:
        trap(t, w);                                                     /* coprocessors, SWI */
    }
}

/* ---- the region ---- */

/* Does control go on to the next instruction? 0: no, 1: yes, 2: yes, as a return address */
static int falls_through(uint32_t w, uint32_t prev) {
    bool always = w >> 28 == 14, lr_set = prev == 0xe1a0e00fu;          /* MOV lr, pc */
    int yes = always ? 0 : 1;
    if (w >> 28 == 15) return (w & 0x0d70f000u) == 0x0550f000u;         /* PLD */
    switch (w >> 25 & 7) {
    case 0:
        if ((w & 0x0fffffd0u) == 0x012fff10u) return w >> 5 & 1 || lr_set ? 2 : yes;
        if ((w & 0x90) == 0x90) return 1;
        /* fall through */
    case 1:
        if ((w & 0x01900000u) == 0x01000000u) return 1;
        return (w >> 12 & 15) == 15 && (w >> 21 & 0xc) != 8 ? (lr_set ? 2 : yes) : 1;
    case 2:
    case 3:
        return (w >> 20 & 1) && (w >> 12 & 15) == 15 ? (lr_set ? 2 : yes) : 1;
    case 4:
        return (w >> 20 & 1) && w >> 15 & 1 ? yes : 1;
    case 5:
        return w >> 24 & 1 ? 2 : yes;
    default:
        return 2;                                       /* a trap goes on through the dispatcher */
    }
}

/* Which instructions the region has, and where its branches land. */
static void scan(tr_t *t) {
    uint32_t want[MAX_INSNS], nw = 0, pc = t->base, prev = 0, reach = MAX_INSNS * (pc & 1 ? 2 : 4);
    bool ret = false;
    t->n = 0;
    while (t->n < MAX_INSNS) {
        insn_t in;
        insn_at(pc, &in);
        uint32_t w = in.w, i = t->n++;
        t->gpc[i] = pc;
        t->leader[i] = ret ? 2 : 0;
        t->made[i] = 0;
        ret = false;
        /* No region is longer: the last piece begins within `reach` */
        if ((w >> 25 & 7) == 5 && w >> 28 != 15 && in.to - t->base < MAX_INSNS * 8) want[nw++] = in.to;
        int go = falls_through(w, prev);
        prev = w;
        if (go) { ret = go == 2; pc += in.len; continue; }
        uint32_t next = 0xffffffffu;                    /* the nearest branch target ahead */
        for (uint32_t j = 0; j < nw; j++) if (want[j] > pc && want[j] < next && want[j] - t->base < reach && !((want[j] ^ pc) & 1)) next = want[j];
        if (next == 0xffffffffu) break;
        pc = next;
        prev = 0;
    }
    for (uint32_t j = 0; j < nw; j++) {
        int i = region_index(t, want[j]);
        if (i >= 0) t->leader[i] |= 1;
    }
}

/* Writes the region's code at `out`, to run at `at`. false: no room. */
static bool make(tr_t *t, uint32_t guest, uint16_t *out, uint16_t *end, const uint16_t *at) {
    t32_t *e = &t->e;
    struct { uint16_t *p; uint32_t target, cond; } side[MAX_INSNS];
    uint32_t n_side = 0;
    t->base = guest;
    t->at = (uint32_t)(uintptr_t)at;
    scan(t);
    e->p = out; e->end = end; e->n = 0; e->it = e->wide = e->full = false;
    e->away = (uint32_t)(uintptr_t)at - (uint32_t)(uintptr_t)out;
    t->host[0] = out;
    t->n_fix = 0;
    t->known = 0;
    t->it_p = 0;
    t->jumped = false;
    t->next = 0;
    uint32_t one = 0;

    for (uint32_t i = 0; i < t->n && !e->full; i++) {
        uint32_t pc = t->gpc[i];
        insn_t in;
        insn_at(pc, &in);
        uint32_t w = in.w, cond = w >> 28;
        bool head = i == 0 || t->leader[i];
        if (head || t->next != pc) { t->known = 0; t->it_p = 0; }
        t->pc = pc;
        t->pcv = in.pcv;
        t->next = pc + in.len;
        t->to = in.to;
        t->host[i] = e->p;
        t->made[i] = 1;
        t->jumped = false;
        uint32_t n0 = e->n;

        if (cond == 15) {
            cond = 14;
            t->it_p = 0;
            if ((w & 0x0d70f000u) != 0x0550f000u) { t->u_busy = false; trap(t, w); }
            else if (head) t32(e, 0xf3af, 0x8000);                      /* PLD: nothing, or NOP.W */
        } else if (cond != 14 && (w >> 24 & 15) == 10) {                /* Bcc */
            uint32_t to = in.to;
            int j = region_index(t, to);
            uint16_t *p = e->p;
            t32(e, 0, 0);
            if (e->full) break;
            if (j >= 0 && t->made[j]) bcc_w(p, cond, (int32_t)((uintptr_t)t->host[j] - ((uintptr_t)p + 4)));
            else if (j >= 0) { t->fix[t->n_fix].p = p; t->fix[t->n_fix].target = to; t->fix[t->n_fix++].cond = (uint8_t)cond; }
            else { side[n_side].p = p; side[n_side].target = to; side[n_side++].cond = cond; }
            t->it_p = 0;
        } else {
            uint32_t known = t->known, val[16];
            for (int r = 0; r < 16; r++) val[r] = t->val[r];
            bool c = cond != 14;
            t32_t save = *e;
            bool merge = c && t->it_p && (t->it_cond ^ cond) < 2 && t->it_n < 4;
            uint32_t have, fixes = t->n_fix;
        once_more:
            have = merge ? t->it_n : 0;

            e->it = c;
            e->wide = head;
            if (c && !merge) t16(e, 0);                                 /* IT, filled in below */
            t->itable = true; t->t_busy = t->u_busy = false; t->u = t->r12_in = 0;
            uint16_t *body = e->p;
            uint32_t nb = e->n;
            tr_insn(t, w);
            uint32_t len = e->n - nb;
            if (t->u == 0xff) { e->full = false; e->p = body; e->n = nb; t->u_busy = false; trap(t, w); len = 9; }
            /* flags set before the last instruction would decide about the rest */
            if (c && len > 1 && w >> 26 == cond << 2 && w >> 20 & 1) t->itable = false;

            if (merge && t->itable && have + len > 4 && len <= 4) {     /* an IT block of its own */
                *e = save;
                t->known = known;
                for (int r = 0; r < 16; r++) t->val[r] = val[r];
                t->n_fix = fixes;
                t->jumped = false;
                merge = false;
                goto once_more;
            }
            if (c && (!t->itable || have + len > 4 || len == 0)) {
                /* not for an IT block: branch around it */
                *e = save;
                t->known = known;
                for (int r = 0; r < 16; r++) t->val[r] = val[r];
                t->n_fix = fixes;
                t->jumped = false;
                uint16_t *p = e->p;
                t32(e, 0, 0);
                t->itable = false; t->t_busy = t->u_busy = false; t->u = t->r12_in = 0;
                uint16_t *b2 = e->p; uint32_t n2 = e->n;
                tr_insn(t, w);
                if (t->u == 0xff) { e->full = false; e->p = b2; e->n = n2; t->u_busy = false; trap(t, w); }
                if (!e->full) bcc_w(p, cond ^ 1, (int32_t)((uintptr_t)e->p - ((uintptr_t)p + 4)));
                t->it_p = 0;
            } else if (c && !e->full) {
                if (!merge) { t->it_p = save.p; t->it_cond = cond; t->it_n = 0; }
                uint32_t old = t->it_n, mask = old ? (uint32_t)(*t->it_p & 15) : 0;
                mask &= ~(1u << (4 - old)) & 15;                        /* the old end mark */
                for (uint32_t k = old; k < old + len; k++) if (k) mask = (mask & ~(1u << (4 - k))) | (cond & 1) << (4 - k);
                t->it_n = old + len;
                mask |= 1u << (4 - t->it_n);
                *t->it_p = (uint16_t)(0xbf00 | t->it_cond << 4 | mask);
                if (t->jumped) t->it_p = 0;
            } else t->it_p = 0;
            if (c) t->known &= known;                                   /* only what holds either way */
            if (c) for (int r = 0; r < 16; r++) if (t->known >> r & 1 && t->val[r] != val[r]) t->known &= ~(1u << r);
            e->it = e->wide = false;
        }
        if (e->n - n0 == 1) one++;
        /* The region ends here, but control does not */
        if ((i + 1 == t->n || t->gpc[i + 1] != t->next) && !(t->jumped && cond == 14)) {
            t->it_p = 0;
            t->itable = false;
            jump(t, t->next);
        }
    }
    uint32_t body_insns = e->n;
    for (uint32_t i = 0; i < n_side && !e->full; i++) {
        uint16_t *p = side[i].p;
        bcc_w(p, side[i].cond, (int32_t)((uintptr_t)e->p - ((uintptr_t)p + 4)));
        exit_stub(t, side[i].target, p, side[i].cond);
    }
    if (e->full) return false;
    for (uint32_t i = 0; i < t->n_fix; i++) {
        int j = region_index(t, t->fix[i].target);
        int32_t off = (int32_t)((uintptr_t)t->host[j] - ((uintptr_t)t->fix[i].p + 4));
        if (t->fix[i].cond == 14) b_w(t->fix[i].p, off);
        else bcc_w(t->fix[i].p, t->fix[i].cond, off);
    }
    if (!t->dry) {
        xlat_stats.regions++;
        xlat_stats.guest_insns += t->n;
        xlat_stats.host_insns += body_insns;
        xlat_stats.one_to_one += one;
        xlat_stats.host_bytes += (uint32_t)((uint8_t *)e->p - (uint8_t *)out);
    }
    return true;
}

/* ---- the code cache ---- */

static inline uint32_t hash1(uint32_t g) { return g >> 2 & ((1u << L1_BITS) - 1); }
static inline uint32_t hash2(uint32_t g) { return (g >> 2 ^ g >> 14) & (L2_SIZE - 1); }

static uint32_t find(uint32_t g) {
    for (uint32_t i = hash2(g); l2[i].host; i = (i + 1) & (L2_SIZE - 1))
        if (l2[i].guest == g) return l2[i].host & ~1u;                  /* 1: taken back */
    return 0;
}
static void take_back(uint32_t g, uint32_t host) {
    for (uint32_t i = hash2(g); l2[i].host; i = (i + 1) & (L2_SIZE - 1))
        if (l2[i].guest == g && l2[i].host == host) l2[i].host = 1;
    pair_t *p = &xlat_l1[hash1(g)];
    if (p->guest == g && p->host == (host | 1)) p->guest = 1;
}
static void enter(uint32_t g, uint32_t host) {
    uint32_t i = hash2(g);
    while (l2[i].host && l2[i].guest != g) i = (i + 1) & (L2_SIZE - 1);
    if (!l2[i].host) n_l2++;
    l2[i].guest = g;
    l2[i].host = host;
}

static const region_t *region_of(uint32_t host) {
    for (uint32_t i = 0; i < n_kept; i++) if (host - kept[i].host < kept[i].end - kept[i].host) return &kept[i];
    int lo = 0, hi = (int)n_regions - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (regions[m].host <= host) lo = m + 1; else hi = m - 1;
    }
    return hi >= 0 && host < regions[hi].end ? &regions[hi] : 0;
}
bool xlat_can_stop(uint32_t pc) {                       /* not in the runtime, nor in an API function's gate */
    return pc - (uint32_t)(uintptr_t)arena < (uint32_t)((uintptr_t)arena_end - (uintptr_t)arena) && region_of(pc);
}

/* Translates a region again, into a buffer: to know where each instruction went, or to undo what
 * was patched since. The halfwords it takes, 0: something is wrong. */
static tr_t again XLAT_COLD_BSS;
static uint16_t *again_at;
static uint32_t redo(const region_t *r) {
    static uint16_t buf[MAX_INSNS * 40] XLAT_COLD_BSS;
    again_at = buf + (((uintptr_t)buf ^ r->host) & 2 ? 1 : 0);          /* the same alignment */
    again.dry = true;
    again.checks = r->checks;
    if (!make(&again, r->guest, again_at, buf + sizeof buf / 2, (const uint16_t *)(uintptr_t)r->host)) return 0;
    uint32_t n = (uint32_t)(again.e.p - again_at);
    return n == (r->end - r->host) / 2 ? n : 0;
}

static void first_piece(void) {
    arena_p = arena;
    next_kept = 0;
    room = n_kept ? (uint16_t *)(uintptr_t)kept[0].host : arena_end;
}
static bool next_piece(void) {
    if (next_kept == n_kept) return false;
    arena_p = (uint16_t *)(uintptr_t)kept[next_kept++].end;
    room = next_kept < n_kept ? (uint16_t *)(uintptr_t)kept[next_kept].host : arena_end;
    return true;
}

/* All but the regions with a stopped thread in them. Those stay where they are, but nothing leads to
 * them any more, and their direct branches, to regions that are gone, are exits again. */
void xlat_flush(void) {
    static uint32_t pc[XLAT_STOPPED] XLAT_COLD_BSS;
    static region_t keep[XLAT_STOPPED] XLAT_COLD_BSS;
    uint32_t n = xlat_stopped_hook ? xlat_stopped_hook(pc) : 0, k = 0;
    for (uint32_t i = 0; i < n; i++) {
        const region_t *r = region_of(pc[i]);
        uint32_t at = 0, words;
        while (r && at < k && keep[at].host < r->host) at++;
        if (!r || (at < k && keep[at].host == r->host)) continue;
        words = redo(r);
        for (uint32_t j = 0; j < words; j++) ((uint16_t *)(uintptr_t)r->host)[j] = again_at[j];
        for (uint32_t j = k++; j > at; j--) keep[j] = keep[j - 1];
        keep[at] = *r;
    }
    for (uint32_t i = 0; i < k; i++) kept[i] = keep[i];
    n_kept = k;
    for (uint32_t i = 0; i < 1u << L1_BITS; i++) { xlat_l1[i].guest = 1; xlat_l1[i].host = 0; }
    for (uint32_t i = 0; i < L2_SIZE; i++) l2[i].host = 0;
    n_regions = n_l2 = 0;
    first_piece();
    xlat_stats.flushes++;
    sync_code();
}

void xlat_init(void *mem, uint32_t bytes) {
    arena = mem;
    arena_end = arena + bytes / 2;
    for (uint32_t i = 0; i < MAX_CHECKS; i++) checks[i].guest = 0;
    n_checks = 0;
    xlat_flush();
    xlat_stats = (xlat_stats_t){ 0 };
}
void xlat_set_native(uint32_t lo, uint32_t hi) { native_lo = lo; native_hi = hi; }
static uint32_t code_lo, code_size = ~0u;
void xlat_set_code(uint32_t lo, uint32_t hi) { code_lo = lo; code_size = hi - lo; }
void xlat_set_low(uint32_t lo, uint32_t hi, uint32_t host) {
    xlat_low.lo = lo; xlat_low.size = hi - lo; xlat_low.delta = host - lo;
    n_checks = 0;                                       /* they were another program's */
    for (uint32_t i = 0; i < MAX_CHECKS; i++) checks[i].guest = 0;
}
void xlat_clear_const(void) { n_const = 0; }
bool xlat_add_const(uint32_t lo, uint32_t hi) {
    for (uint32_t i = 0; i < n_const; i++)              /* import tables follow each other, with a 0 between them */
        if (lo - const_range[i].hi <= 4) { const_range[i].hi = hi; return true; }
    if (n_const == XLAT_CONST_RANGES) return false;
    const_range[n_const].lo = lo;
    const_range[n_const++].hi = hi;
    return true;
}
void xlat_remove_const(uint32_t lo, uint32_t hi) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < n_const; i++) if (const_range[i].lo - lo >= hi - lo) const_range[n++] = const_range[i];
    n_const = n;
}

static tr_t tr;

/* On to a place with 512 halfwords. */
static void find_room(void) {
    for (bool flushed = false; room - arena_p < 512;) {
        if (next_piece()) continue;
        if (flushed) xlat_undefined(0, 0);           /* 32 stopped threads in a tiny arena */
        xlat_flush();
        flushed = true;
    }
}

bool xlat_nowhere;                                      /* what resolve() gave is for this one time, and leads to xlat_undefined() */
/* The host code of a guest address, made now if there is none. */
static uint32_t resolve(uint32_t g) {
    if ((g & ~1u) == RET_MAGIC) return (uint32_t)(uintptr_t)CODE(xlat_leave);
    uint32_t h = find(g);
    if (h) return h;
    xlat_at = g;
    if (n_l2 > L2_SIZE - 2 * MAX_INSNS || n_regions == MAX_REGIONS) xlat_flush();
    find_room();
    uint32_t fn = is_native(g) ? g : g - XLAT_KCALL < XLAT_KCALL_SIZE && xlat_kernel_hook ? xlat_kernel_hook(g) : 0;
    if (fn) {                                           /* an API function: a gate, one for each */
        t32_t e = { arena_p, room, 0, false, true, false, 0 };
        e_mov32(&e, T, fn | 1);
        e_b(&e, xlat_plain_hook && xlat_plain_hook(fn) ? CODE(xlat_native_plain) : CODE(xlat_native));
        h = (uint32_t)(uintptr_t)arena_p;
        arena_p = e.p;
        enter(g, h);
        return h;
    }
    if ((g & 3) == 2 || xlat_map(g) - code_lo >= code_size) {           /* no code there: a trap, where the registers are known */
        tr.e = (t32_t){ arena_p, room, 0, false, false, false, 0 };
        tr.pc = g;
        trap(&tr, 0);
        xlat_nowhere = true;
        return (uint32_t)(uintptr_t)arena_p;
    }
    tr.dry = false;
    tr.checks = n_checks;
    for (bool flushed = false; !make(&tr, g, arena_p, room, arena_p);) {
        if (next_piece()) continue;
        if (flushed) xlat_undefined(0, g);           /* it does not fit into an empty arena */
        xlat_flush();
        flushed = true;
    }
    for (uint32_t i = 0; i < tr.n; i++)
        if (i == 0 || tr.leader[i] & 2) enter(tr.gpc[i], (uint32_t)(uintptr_t)tr.host[i]);
    regions[n_regions++] = (region_t){ g, (uint32_t)(uintptr_t)arena_p, (uint32_t)(uintptr_t)tr.e.p, tr.checks };
    arena_p = tr.e.p;
    return (uint32_t)(uintptr_t)tr.host[0];
}

#ifdef XLAT_SWEEP
/* tests/m33/ce.c translates a whole program without running it. Says what is in the region. */
uint32_t xlat_sweep(uint32_t g, const uint32_t **gpc) {
    resolve(g);
    *gpc = tr.gpc;
    return tr.n;
}
#endif

/* From xlat_dispatch: the guest address is not in the first table. */
uint32_t xlat_miss_c(uint32_t g) {
    xlat_stats.dispatch_miss++;
    uint32_t h = resolve(g);
    pair_t *p = &xlat_l1[hash1(g)];
    if (!xlat_nowhere) { p->guest = g; p->host = h | 1; }
    sync_code();
    return h | 1;
}

/* From an exit: find its target and make the branch direct. */
uint32_t xlat_link_c(const exit_t *x) {
    uint32_t target = x->target, site = x->site, flushes = xlat_stats.flushes;
    uint32_t h = resolve(target);
    if (flushes == xlat_stats.flushes && !xlat_nowhere) {
        uint16_t *p = arena + (site >> 4) / 2;
        int32_t off = (int32_t)(h - ((uint32_t)(uintptr_t)p + 4));
        if ((site & 15) == 14) b_w(p, off);
        else if (off < (1 << 20) && off >= -(1 << 20)) bcc_w(p, site & 15, off);
        xlat_stats.links++;
    }
    sync_code();
    return h | 1;
}

/* ---- addresses back ---- */

static uint32_t place(const region_t *r, uint32_t k) {  /* where instruction k of `again` runs */
    return r->host + (uint32_t)((uintptr_t)again.host[k] - (uintptr_t)again.host[0]);
}
bool xlat_ours(uint32_t pc) {
    return pc - (uint32_t)(uintptr_t)arena < (uint32_t)((uintptr_t)arena_end - (uintptr_t)arena) ||
           pc - (uint32_t)(uintptr_t)CODE(xlat_dispatch) < (uint32_t)((uintptr_t)xlat_rt_end - (uintptr_t)CODE(xlat_dispatch));
}
uint32_t xlat_guest_pc(uint32_t host) {
    const region_t *r = region_of(host);
    if (!r || !redo(r)) return 0;
    uint32_t g = 0;
    for (uint32_t k = 0; k < again.n; k++) if (place(r, k) <= host) g = again.gpc[k];
    return g;
}
bool xlat_guest_regs(uint32_t r[16], const uint32_t s[16]) {
    uint32_t host = r[15], at = 0, u = ~0u;
    const region_t *in = region_of(host);
    r[15] = xlat_guest_pc(host);
    r[12] = s[XLAT_S18];
    if (!r[15]) return false;
    for (uint32_t k = 0; k < again.n; k++) if (place(in, k) <= host) at = place(in, k);
    while (at < host) {                                 /* did scratch() put a register aside for this instruction? */
        const uint16_t *p = (const uint16_t *)(uintptr_t)at;
        if ((p[1] & 0xfff) == 0xa90 && p[0] == 0xee09) u = p[1] >> 12;
        if ((p[1] & 0xfff) == 0xa90 && p[0] == 0xee19) u = ~0u;
        at += p[0] >= 0xe800 ? 4 : 2;
    }
    if (u < 15) r[u] = s[XLAT_S19];
    return true;
}

/* The instruction at `host` used a low pointer: from now on with an address check. Its
 * region stays, for whoever is in it; its entries lead to a new one. */
void xlat_promote(uint32_t host) {
    const region_t *r = region_of(host);
    if (!r || !redo(r) || room - arena_p < 512) return;
    uint32_t g = 0;
    for (uint32_t k = 0; k < again.n; k++) if (place(r, k) <= host) g = again.gpc[k];
    if (!add_check(g, r->checks)) return;
    for (uint32_t k = 0; k < again.n; k++) {
        if (k && !again.leader[k]) continue;
        uint16_t *p = (uint16_t *)(uintptr_t)place(r, k);
        tr.e = (t32_t){ arena_p, room, 0, false, false, false, 0 };
        exit_stub(&tr, again.gpc[k], 0, 14);
        b_w(p, (int32_t)((uintptr_t)arena_p - ((uintptr_t)p + 4)));
        arena_p = tr.e.p;
        take_back(again.gpc[k], place(r, k));
    }
    xlat_stats.low_promoted++;
    sync_code();
}
