/*
 * pico-pxa: exceptions of the program: its own faults, RaiseException(), C++'s throw.
 * SPDX-License-Identifier: MIT
 *
 * A compiler for CE leaves a table, .pdata: where each function begins and ends, how long its prolog is
 * and whether it has a handler. From a function's registers and its prolog follow the registers of
 * whoever called it, so the stack can be walked with nothing prepared while all goes well. In the
 * handlers' eyes a function is known by its frame: the stack pointer as it was entered.
 *
 * Twice from the place of the exception outwards: first each handler is asked. It lets the program go
 * on where it was (0), does not want it (1), or takes it (4) and says at which address its function is to
 * go on. Then, up to that function, each is told that its function ends, for __finally and destructors.
 *
 * Native code that the program called, and that called the program back, is passed over: xlat.h says how.
 * An exception inside of a filter goes on to the place of the first exception, one while the functions
 * are being told to the function whose turn it was: xlat_call_marked() leaves a walk_t for that.
 *
 * All of it runs on the thread's own stack, below the place of the exception, and is left behind.
 */
#include <stdio.h>
#include <string.h>

#include "ce.h"

typedef uint32_t u32;

enum { NONCONTINUABLE_EXCEPTION = (int)0xc0000025, CXX_EXCEPTION = (int)0xe06d7363 };
enum { NONCONTINUABLE = 1, UNWINDING = 2, EXIT_UNWIND = 4, TARGET_UNWIND = 32, COLLIDED_UNWIND = 64 };
enum { CONTINUE_EXECUTION = 0, CONTINUE_SEARCH = 1, EXECUTE_HANDLER = 4 };      /* a handler's answers */
enum { ROOM = 3072, NESTED = 8, FRAMES = 1 << 16 };

/* As the program knows them */
typedef struct { u32 code, flags, record, address, n, info[15]; } record_t;
typedef struct { u32 flags, r[16], psr, fpscr, fpexc, s[33], extra[8]; } context_t;
typedef struct { u32 record, context; } pointers_t;
typedef struct { u32 begin, end, handler, data, prolog_end; } function_t;
typedef struct { u32 pc, function, frame, context; } dispatch_t;

typedef struct {
    u32 r[16];                                  /* r15, bit 0: Thumb code */
    bool call;                                  /* r15 is where a call returns to, not where the program was */
    u32 scope;                                  /* the first of them for which the next function's handler still has to care */
    u32 depth;                                  /* exceptions inside of filters */
    u32 lo, hi;                                 /* the thread's stack */
} walk_t;
typedef struct {
    dispatch_t d;                               /* must be the first: handler() gets back from it to the rest */
    function_t f;
    walk_t at;                                  /* in this function */
    walk_t *from;                               /* for exceptions in what the handler calls */
} visit_t;
typedef struct { record_t e; context_t c; walk_t start; ce_fault_t fault, *told; } __attribute__((aligned(8))) raise_t;

/* ---- the walk ---- */

static const u32 *stack(const walk_t *w, u32 at, u32 words) {
    return at & 3 || at < w->lo || at > w->hi || w->hi - at < words * 4 ? NULL : (const u32 *)(uintptr_t)at;
}

/* Assembler code may not be in the table: libffi's function that calls any other is not. What is between
 * two functions there is searched back from pc for where lr is saved. A function that has called
 * another has done that; without a call a return on the way says that this is the next one. */
static bool guess(u32 pc, bool call, u32 lo, u32 hi, function_t *f) {
    for (u32 a = pc & ~3u; a > lo; ) {
        u32 w = *G(const u32, a -= 4);
        if ((w >> 16 == 0xe92d && w >> 14 & 1) || w == 0xe52de004) {            /* STMFD sp!, {..., lr}; STR lr, [sp, #-4]! */
            while (a > lo && ((w = *G(const u32, a - 4)) == 0xe1a0c00d || w >> 16 == 0xe92d)) a -= 4;      /* MOV r12, sp */
            *f = (function_t){ a, hi, 0, 0, a };
            return true;
        }
        if (!call && (w == 0xe1a0f00e || w == 0xe12fff1e || (w & 0xfe108000) == 0xe8108000)) break;         /* MOV pc, lr; BX lr; LDM with pc */
    }
    return false;
}
static bool find(u32 pc, bool call, function_t *f, bool *thumb) {
    const ce_module_t *m = ce_module_with(pc);
    if (!m || !m->pdata) return false;
    const u32 (*t)[2] = (const u32 (*)[2])(uintptr_t)(m->host + m->pdata);
    u32 lo = 0, hi = m->pdata_size / 8;
    while (hi && !t[hi - 1][0]) hi--;
    while (hi - lo > 1) { u32 k = (lo + hi) / 2; if ((t[k][0] & ~1u) <= pc) lo = k; else hi = k; }
    if (!hi) return false;
    u32 begin = t[lo][0] & ~1u, w = t[lo][1], size = w >> 30 & 1 ? 4 : 2;
    if (begin - m->base >= m->size) return false;
    if (pc - begin >= (w >> 8 & 0x3fffff) * size)
        return !*thumb && pc > begin && guess(pc, call, begin + (w >> 8 & 0x3fffff) * size, lo + 1 < hi ? t[lo + 1][0] & ~1u : m->base + m->size, f);
    const u32 *eh = w >> 31 && begin - m->base >= 8 ? G(const u32, begin - 8) : NULL;
    *f = (function_t){ begin, begin + (w >> 8 & 0x3fffff) * size, eh ? eh[0] : 0, eh ? eh[1] : 0, begin + (w & 0xff) * size };
    *thumb = size == 2;
    return true;
}

static u32 turned(u32 w) { u32 n = w >> 7 & 30, v = w & 0xff; return n ? v >> n | v << (32 - n) : v; }

/* What a prolog has done, in bytes below the stack pointer at the function's entry */
typedef struct { u32 sp, ip, fp; bool framed; u32 saved, at[16], value[16]; } prolog_t;
static void pushes(prolog_t *p, u32 list, const uint8_t *who) {
    u32 k = p->sp += (u32)__builtin_popcount(list) * 4;
    for (u32 i = 0; i < 16; i++) if (list >> i & 1) { p->at[who[i]] = k; p->saved |= 1u << who[i]; k -= 4; }
}
static bool arm_prolog(prolog_t *p, u32 a, u32 end, bool unsure) {
    static const uint8_t itself[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    for (; a < end; a += 4) {
        u32 w = *G(const u32, a), rd = w >> 12 & 15;
        if (w >> 16 == 0xe92d) pushes(p, w & 0xffff, itself);                                   /* STMFD sp!, {...} */
        else if ((w & 0xffff0fff) == 0xe52d0004) pushes(p, 1u << rd, itself);                   /* STR rd, [sp, #-4]! */
        else if (w == 0xe1a0c00d) p->ip = p->sp;                                                /* MOV r12, sp */
        else if (w >> 12 == 0xe28db || w == 0xe1a0b00d) { p->fp = p->sp - (w >> 25 & 1 ? turned(w) : 0); p->framed = true; }    /* ADD r11, sp, #n; MOV r11, sp */
        else if (w >> 12 == 0xe24cb || w == 0xe1a0b00c) { p->fp = p->ip + (w >> 25 & 1 ? turned(w) : 0); p->framed = true; }    /* SUB r11, r12, #n; MOV r11, r12 */
        else if (w >> 12 == 0xe24dd) p->sp += turned(w);                                        /* SUB sp, sp, #n */
        else if ((w & 0xff7f0000) == 0xe51f0000) p->value[rd] = *G(const u32, a + 8 + (w >> 23 & 1 ? w & 0xfff : 0 - (w & 0xfff)));      /* LDR rd, =n */
        else if ((w & 0xffff0000) == 0xe3a00000) p->value[rd] = turned(w);                      /* MOV rd, #n */
        else if ((w & 0xfffffff0) == 0xe04dd000) p->sp += p->value[w & 15];                     /* SUB sp, sp, rm */
        else if ((w & 0xfffffff0) == 0xe08dd000) p->sp -= p->value[w & 15];                     /* ADD sp, sp, rm */
        else if (unsure) break;
    }                                           /* SUB r11, r11, #n of a handler's part of a function does not count: it is entered behind it, too */
    return true;
}
static bool thumb_prolog(prolog_t *p, u32 a, u32 end, bool unsure) {
    uint8_t who[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    for (; a < end; a += 2) {
        u32 w = *G(const uint16_t, a);
        if ((w & 0xfe00) == 0xb400) pushes(p, (w & 0xff) | (w >> 8 & 1) << 14, who);            /* PUSH */
        else if (w >> 7 == 0x161) p->sp += (w & 0x7f) * 4;                                      /* SUB sp, #n */
        else if (w >> 8 == 0xaf || w == 0x466f) { p->fp = p->sp - (w >> 15 ? (w & 0xff) * 4 : 0); p->framed = true; }           /* ADD r7, sp, #n; MOV r7, sp */
        else if (w >> 11 == 9) p->value[w >> 8 & 7] = *G(const u32, ((a + 4) & ~3u) + (w & 0xff) * 4);      /* LDR rd, =n */
        else if ((w & 0xff87) == 0x4485) p->sp -= p->value[w >> 3 & 15];                        /* ADD sp, rm */
        else if ((w & 0xffc0) == 0x4640) who[w & 7] = (uint8_t)(w >> 3 & 15);                   /* MOV r4, r8: to push it */
        else if (w >> 11 == 0x1e) return false;                                                 /* BL: what it saves is not known */
        else if (unsure) break;
    }
    return true;
}

/* From the registers in a function to those of its caller. false: that cannot be */
static bool leave(walk_t *w, u32 pc, const function_t *f, bool thumb) {
    prolog_t p = { 0 };
    bool unsure = f->prolog_end == f->begin;    /* how long it is: it goes on as long as it looks like one */
    if (!(thumb ? thumb_prolog : arm_prolog)(&p, f->begin, unsure || pc < f->prolog_end ? pc : f->prolog_end, unsure)) return false;
    u32 entry = p.framed ? w->r[thumb ? 7 : 11] + p.fp : w->r[13] + p.sp;
    if (entry < w->r[13] || !stack(w, entry, 0) || (w->call && !(p.saved >> 14 & 1))) return false;
    for (u32 i = 4; i < 15; i++) if (i != 12 && i != 13 && p.saved >> i & 1) {
        const u32 *at = stack(w, entry - p.at[i], 1);
        if (!at) return false;
        w->r[i] = *at;
    }
    w->r[13] = entry;
    w->r[15] = w->r[14];
    w->call = true;
    return true;
}

/* On to the next function that has a handler; w is with its caller then */
static bool next(walk_t *w, visit_t *v) {
    for (u32 n = 0; n < FRAMES; n++) {
        u32 pc = w->r[15];
        bool thumb = pc & 1;
        if ((pc & ~1u) == XLAT_RETURN) {        /* native code has called it */
            const u32 *s = stack(w, w->r[13], 16);
            if (!s || !s[XLAT_LR]) return false;
            if (s[XLAT_LR] == 1) {
                u32 depth = w->depth;
                *w = *(const walk_t *)(uintptr_t)s[XLAT_SP];
                if (w->depth < depth) w->depth = depth;
                continue;
            }
            memcpy(w->r + 4, s + XLAT_R4, 32);
            w->r[13] = s[XLAT_SP];
            w->r[15] = s[XLAT_LR];
            w->call = true;
            continue;
        }
        pc = (pc & ~1u) - (!w->call ? 0 : pc & 1 ? 2 : 4);
        v->at = *w;
        if (!find(pc, w->call, &v->f, &thumb)) {         /* one that has no prolog, or no code at all */
            if (w->call) return false;
            w->r[15] = w->r[14];
            w->call = true;
            continue;
        }
        if (!leave(w, pc, &v->f, thumb)) return false;
        if (!v->f.handler) continue;
        v->d = (dispatch_t){ pc, (u32)(uintptr_t)&v->f, w->r[13], 0 };
        w->scope = 0;
        return true;
    }
    return false;
}

/* ---- the two passes ---- */

static void to_context(context_t *c, const u32 r[16], u32 psr) {
    enum { CONTEXT_FULL = 0x43 };
    memset(c, 0, sizeof *c);
    c->flags = CONTEXT_FULL;
    memcpy(c->r, r, sizeof c->r);
    c->r[15] &= ~1u;
    c->psr = (psr & 0xf8000000) | 0x10 | (r[15] & 1) << 5;      /* user mode; Thumb */
}
static void __attribute__((noreturn)) go_on(const raise_t *x, const context_t *c) {
    xlat_regs_t r;
    memcpy(r.r, c->r, sizeof r.r);
    r.r[15] |= c->psr >> 5 & 1;
    r.apsr = c->psr & 0xf8000000;
    if (x->told) x->told->caught = true;
    xlat_resume(&r);
}
static u32 ask(raise_t *x, visit_t *v, context_t *c) {
    const u32 args[4] = { (u32)(uintptr_t)&x->e, v->d.frame, (u32)(uintptr_t)c, (u32)(uintptr_t)&v->d };
    v->d.context = args[2];
    return (u32)xlat_call_marked(args, v->f.handler, v->d.frame, v->from);
}

static bool there(u32 a, u32 n) { return plat_readable((u32)(uintptr_t)G(void, a), n, false); }
/* The type of what C++ has thrown, as its compiler names it: .?AVexception@std@@ */
static const char *thrown(const record_t *e) {
    u32 at = e->info[2];
    if (e->code != (u32)CXX_EXCEPTION || e->n < 3) return NULL;
    static const uint8_t way[] = { 12, 4, 4 };  /* the types that catch it, the first one, its description */
    for (u32 i = 0; i < sizeof way; i++) {
        if (at & 3 || !there(at, 16)) return NULL;
        at = *G(u32, at + way[i]);
    }
    return there(at, 12) ? G(const char, at + 8) : NULL;
}
static void __attribute__((noreturn)) unhandled(raise_t *x) {
    if (x->told) *x->told = x->fault;           /* an exception in a filter had its own */
    else {
        char s[140], where[60];
        const char *type = thrown(&x->e);
        bool known = ce_where(x->e.address, where, sizeof where);
        snprintf(s, sizeof s, "[ce] exception %lx%s%.60s%s%s\n", (unsigned long)x->e.code, type ? ", C++ " : "", type ? type : "", known ? ", " : "", known ? where : "");
        plat_debug(s);
    }
    xlat_exit(x->e.code);
}

static void __attribute__((noreturn)) unwind(raise_t *x, u32 frame, u32 to) {
    walk_t w = x->start;
    visit_t v;
    context_t c;
    x->e.flags |= UNWINDING;
    while (next(&w, &v)) {
        bool last = v.d.frame == frame;
        to_context(&c, v.at.r, x->c.psr);
        if (last) {
            x->e.flags |= TARGET_UNWIND;
            c.r[0] = x->e.code;
            c.r[15] = to & ~1u;
        }
        v.from = &v.at;
        ask(x, &v, &c);
        if (last) go_on(x, &c);
    }
    unhandled(x);
}

static void __attribute__((noreturn)) dispatch(void *p) {
    raise_t *x = p;
    walk_t w, again;
    visit_t v;
    ce_stack_of_thread(&x->start.lo, &x->start.hi);
    w = again = x->start;
    while (next(&w, &v) && w.depth < NESTED) {
        again.depth = w.depth + 1;
        v.from = &again;
        u32 answer = ask(x, &v, &x->c);
        if (answer == EXECUTE_HANDLER) unwind(x, v.d.frame, v.d.pc);
        if (answer == CONTINUE_EXECUTION) {
            if (!(x->e.flags & NONCONTINUABLE)) go_on(x, &x->c);
            x->e.code = (u32)NONCONTINUABLE_EXCEPTION;
            break;
        }
    }
    unhandled(x);
}

/* x lies on the program's stack, with nothing below it that is still needed */
static void __attribute__((noreturn)) begin(raise_t *x) { xlat_to_native(dispatch, x, (u32)(uintptr_t)x); }

/* ---- the handler of __try ---- */

typedef struct { u32 begin, end, filter, target; } scope_t;     /* target 0: __finally */
u32 ce__C_specific_handler(u32 record, u32 frame, u32 context, u32 dispatch) {
    const record_t *e = G(const record_t, record);
    visit_t *v = (visit_t *)G(dispatch_t, dispatch);
    const u32 *table = G(const u32, v->f.data);
    const scope_t *s = (const scope_t *)(table + 1);
    u32 pc = v->d.pc, to = G(context_t, context)->r[15];
    for (u32 i = v->at.scope; i < *table; i++) {
        u32 begin = s[i].begin & ~1u, size = (s[i].end & ~1u) - begin, target = s[i].target & ~1u;
        if (pc - begin >= size) continue;
        if (!(e->flags & (UNWINDING | EXIT_UNWIND | TARGET_UNWIND | COLLIDED_UNWIND))) {
            enum { ALWAYS = 1 };
            if (!target) continue;
            const pointers_t p = { record, context };
            const u32 args[4] = { (u32)(uintptr_t)&p, frame };
            int answer = s[i].filter == ALWAYS ? 1 : (int)xlat_call_marked(args, s[i].filter, frame, v->from);
            if (answer < 0) return CONTINUE_EXECUTION;
            if (answer > 0) { v->d.pc = target; return EXECUTE_HANDLER; }
        } else {
            if (e->flags & TARGET_UNWIND && (to - begin < size || to == target)) break;      /* it goes on in there */
            if (target) continue;
            const u32 args[4] = { true, frame };                /* what AbnormalTermination() says */
            v->from->scope = i + 1;
            xlat_call_marked(args, s[i].filter, frame, v->from);
        }
    }
    return CONTINUE_SEARCH;
}
u32 ce__XcptFilter(u32 code, u32 pointers) { (void)code; (void)pointers; return 0; }     /* of a C runtime's start: nobody has caught it */

/* ---- C++'s runtime: most programs have their own ---- */

enum { ABORTED = 3, BUFFER_OVERRUN = (int)0xc0000409 };
static u32 terminator;
static bool debug_break(xlat_regs_t *r, u32 insn) {     /* DebugBreak(). Without a debugger a device goes on, too */
    char s[100], where[60];
    if (insn != 0xe6000010u) return false;
    snprintf(s, sizeof s, "[ce] DebugBreak, %s\n", ce_where(r->r[15], where, sizeof where) ? where : "");
    plat_debug(s);
    return true;
}
void ce_seh_init(void) { terminator = 0; xlat_trapped = NULL; xlat_trap_hook = debug_break; }
u32 ce_set_terminate(u32 fn) { u32 was = terminator; terminator = fn; return was; }
void ce_terminate(void) {
    if (terminator) xlat_call(0, 0, 0, 0, terminator);
    plat_debug("[ce] terminate()\n");
    xlat_exit(ABORTED);
}
/* What functions with an array put before their return address, to see if it was written over */
u32 ce___security_gen_cookie(void) { u32 c = plat_ticks() * 0x9e3779b1u ^ 0xb064e640u; return c ? c : 1; }
void ce__report_gsfailure(void) { plat_debug("[ce] a function has written past the end of its array\n"); xlat_exit((u32)BUFFER_OVERRUN); }
/* Arrays of objects. If one's constructor throws, those before it are not destroyed */
void ce___vector_construct(u32 at, u32 size, u32 n, u32 construct) { for (; (int)n > 0; n--, at += size) xlat_call(at, 0, 0, 0, construct); }
void ce___vector_construct_virtual(u32 at, u32 size, u32 n, u32 construct) { for (; (int)n > 0; n--, at += size) xlat_call(at, 1, 0, 0, construct); }     /* 1: its virtual bases, too */
void ce___vector_destroy(u32 at, u32 size, u32 n, u32 destroy) { while ((int)n > 0) xlat_call(at + --n * size, 0, 0, 0, destroy); }

/* ---- from where exceptions come ---- */

/* What an API function was called with. s: s16-s31 */
static void of_caller(u32 r[16], const u32 *s) {
    memcpy(r + 4, s + XLAT_R4, 32);
    r[12] = s[XLAT_S18];
    r[13] = s[XLAT_SP];
    r[14] = r[15] = s[XLAT_LR];
}

__asm__(
    ".syntax unified\n"
    ".section .text.ce_RaiseException, \"ax\", %progbits\n"
    ".balign 4\n .thumb_func\n .global ce_raise\n .type ce_raise, %function\n ce_raise:\n"      /* from native code, for whoever has called it */
    " movs r1, #0\n"
    " movs r2, #0\n"
    ".thumb_func\n .global ce_RaiseException\n .type ce_RaiseException, %function\n ce_RaiseException:\n"
    " vpush {s16-s31}\n"
    " mov r12, sp\n"
    " push {r12, lr}\n"
    " bl raise_c\n"
    ".balign 4\n .thumb_func\n .global ce__CxxThrowException\n .type ce__CxxThrowException, %function\n ce__CxxThrowException:\n"
    " vpush {s16-s31}\n"
    " mov r2, sp\n"
    " bl throw_c\n"
    ".balign 4\n .thumb_func\n .type fault_raise, %function\n fault_raise:\n"                   /* a fault goes on here: r0-r3 are lost, the others as they were */
    " vpush {s16-s31}\n"
    " mov r1, sp\n"
    " bl fault_c\n"
    ".previous\n");
extern const char fault_raise[];

static void __attribute__((used, noreturn)) raise_c(u32 code, u32 flags, u32 n, u32 args, const u32 *s) {
    raise_t x = { .e = { .code = code, .flags = flags & NONCONTINUABLE, .address = s[XLAT_LR] & ~1u, .n = n > 15 ? 15 : n } };
    if (args && n) memcpy(x.e.info, G(void, args), x.e.n * 4); else x.e.n = 0;
    of_caller(x.start.r, s);
    x.start.r[0] = code; x.start.r[1] = flags; x.start.r[2] = n; x.start.r[3] = args;
    x.start.call = true;
    to_context(&x.c, x.start.r, 0);
    begin(&x);
}
static void __attribute__((used, noreturn)) throw_c(u32 object, u32 info, const u32 *s) {
    const u32 args[3] = { 0x19930520, object, info };
    raise_c((u32)CXX_EXCEPTION, NONCONTINUABLE, 3, (u32)(uintptr_t)args, s);
}

/* Of the processor's: x has the registers already */
static void of_processor(raise_t *x, u32 code, u32 address, bool write, ce_fault_t *f, u32 psr) {
    x->fault = *f;
    x->told = f;
    x->e = (record_t){ .code = code, .address = x->start.r[15] & ~1u };
    if (code == (u32)CE_ACCESS_VIOLATION) { x->e.n = 2; x->e.info[0] = write; x->e.info[1] = address; }
    to_context(&x->c, x->start.r, psr);
}
static bool room(u32 sp) { u32 lo, hi; ce_stack_of_thread(&lo, &hi); return sp > lo + ROOM && sp <= hi; }

static u32 fault_psr;
static void __attribute__((used, noreturn)) fault_c(ce_fault_t *f, const u32 *s) {
    u32 w = f->cfsr & 1 ? 0xffff : *(const uint16_t *)(uintptr_t)f->r[15], op = w >> 9 & 7;      /* 1: the instruction itself is not there */
    bool load = f->cfsr & 1 || w >= 0xe800 ? w >> 4 & 1 : w >> 12 == 5 ? op > 2 : w >> 11 & 1;
    if (xlat_trapped) {                         /* on the main stack */
        raise_t *x = (raise_t *)(((uintptr_t)xlat_trapped - sizeof(raise_t)) & ~7u);
        memset(x, 0, sizeof *x);
        memcpy(x->start.r, xlat_trapped->r, sizeof x->start.r);
        x->start.r[15] = xlat_at;
        of_processor(x, (u32)CE_ACCESS_VIOLATION, f->address, !load, f, xlat_trapped->apsr);
        xlat_trapped = NULL;
        begin(x);
    }
    raise_t x = { 0 };
    memcpy(x.start.r, f->r, sizeof f->r);
    bool own = xlat_ours(f->r[15]) && xlat_guest_regs(x.start.r, s);
    if (!own) of_caller(x.start.r, s);
    of_processor(&x, (u32)CE_ACCESS_VIOLATION, f->address, !load, f, own ? fault_psr : 0);
    if (!own) { x.start.call = true; x.e.flags = NONCONTINUABLE; }              /* it would have to go on in native code */
    begin(&x);
}

bool ce_fault(u32 *frame, const u32 *r4_11, u32 exc_return, ce_fault_t *f) {
    enum { FRAME = 26 };                        /* words, with s0-s15 */
    u32 cfsr = *(volatile u32 *)0xe000ed28, pc = frame[6], limit;
    bool own_stack = exc_return >> 2 & 1, full = own_stack && cfsr & CE_STACK_FULL;
    __asm__ volatile("mrs %0, psplim" : "=r"(limit));
    if (full && (u32)(uintptr_t)frame - limit < 8) {     /* no room for the frame either: it is not there, but the return takes one */
        memset(frame, 0, FRAME * sizeof *frame);
        pc = 0;
    }
    memset(f, 0, sizeof *f);
    memcpy(f->r, frame, 16);
    memcpy(f->r + 4, r4_11, 32);
    f->r[12] = frame[4];
    f->r[13] = (u32)(uintptr_t)(frame + (exc_return >> 4 & 1 ? 8 : FRAME)) + (frame[7] >> 9 & 1) * 4;
    f->r[14] = frame[5];
    f->r[15] = pc;
    f->cfsr = cfsr;                             /* MMFAR, BFAR: if they are valid */
    f->address = cfsr >> 7 & 1 ? *(volatile u32 *)0xe000ed34 : cfsr >> 15 & 1 ? *(volatile u32 *)0xe000ed38 : 0;
    f->guest = xlat_guest_pc(pc) & ~1u;
    if (!f->guest) f->guest = xlat_at & ~1u;                        /* bit 0: Thumb code */
    /* On the main stack the translator and the interpreter run, on the program's its own code and the
     * API with what the program gave it. In an interrupt it is not the program's fault. */
    if (!ce_threads_running() || !(exc_return >> 3 & 1)) return false;
    fault_psr = frame[7];
    if (!full && (own_stack ? room(f->r[13]) : xlat_trapped && room((u32)(uintptr_t)xlat_trapped))) {
        frame[0] = (u32)(uintptr_t)f;
        frame[6] = (u32)(uintptr_t)fault_raise & ~1u;
    } else {                                    /* no handler could run */
        frame[0] = (u32)CE_ACCESS_VIOLATION;
        frame[6] = (u32)(uintptr_t)xlat_exit & ~1u;
    }
    frame[7] = 1 << 24;
    *(volatile u32 *)0xe000ed28 = cfsr;         /* write one to clear */
    return true;
}

void ce_undefined(const xlat_regs_t *r, u32 insn, ce_fault_t *f) {
    memset(f, 0, sizeof *f);
    f->undefined = true;
    f->insn = insn;
    if (!r) xlat_exit((u32)CE_ILLEGAL_INSTRUCTION);
    memcpy(f->r, r->r, sizeof f->r);
    f->address = f->guest = r->r[15] & ~1u;
    if (!insn) f->guest = (r->r[14] & ~1u) - (r->r[14] & 1 ? 2 : 4);
    u32 code = (u32)(insn ? CE_ILLEGAL_INSTRUCTION : CE_ACCESS_VIOLATION);
    if (!room((u32)(uintptr_t)r)) xlat_exit(code);
    raise_t *x = (raise_t *)(((uintptr_t)r - sizeof(raise_t)) & ~7u);
    memset(x, 0, sizeof *x);
    memcpy(x->start.r, r->r, sizeof x->start.r);
    of_processor(x, code, f->address, false, f, r->apsr);
    xlat_trapped = NULL;
    begin(x);
}
