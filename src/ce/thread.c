/*
 * pico-pxa: threads, waits and the objects waited for: the scheduler of CE's kernel.
 * SPDX-License-Identifier: MIT
 *
 * A thread has its own stack (PSP) and is otherwise a Cortex-M context: PendSV exchanges two of them,
 * SysTick asks for it when a time has come. There are two places where a thread gives way:
 *   - in translated code, anywhere (xlat_can_stop);
 *   - in a native function, only where it waits by calling block(), and when it is done (xlat_yield).
 * A wait may be for messages too (message.c): ce_thread_wake() ends it, and so does input.
 * So native code needs no locks against other threads. What calls the program back (xlat_call) must
 * have its data in order when it does, as the program can be stopped there.
 * ce_pause() stops all of them at such a place: a thread that is not the program's runs the platform's
 * menus on the main stack, from which nobody is switched away.
 *
 * The rules are CE 5.0's: 256 priorities, 0 the first; the first ready thread runs; equal ones take
 * turns of 100 ms; the owner of a mutex or critical section gets the priority of who waits for it.
 */
#include <string.h>

#include "gwe.h"

typedef uint32_t u32;

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif
#ifndef CE_QUANTUM
#define CE_QUANTUM 100                          /* ms */
#endif
enum { MAX_THREADS = XLAT_STOPPED, MAX_OBJECTS = 256, MAX_WAIT = 64, FOREVER = -1 };
enum { WAIT_ABANDONED = 0x80, WAIT_TIMEOUT = 258, WAIT_FAILED = -1, STILL_ACTIVE = 259 };
enum { ERROR_INVALID_HANDLE = 6, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_INVALID_PARAMETER = 87, ERROR_ALREADY_EXISTS = 183,
       ERROR_NOT_OWNER = 288, ERROR_TOO_MANY_POSTS = 298, ERROR_FILE_NOT_FOUND = 2 };

/* ---- what there is ---- */

typedef enum { READY, SLEEPING, WAITING, WAITING_CS, DEAD } state_t;
typedef struct ce_thread {
    struct { u32 sp, r4_11[8], lr, s16_31[16], limit; } context;    /* the assembly below knows it */
    ce_thread_data_t data;
    int64_t acc0;
    u32 stopped;                                /* the address in the arena it was stopped at, or 0 */
    state_t state;
    u32 suspended;
    u32 prio, base;                             /* prio: maybe raised by one who waits for it */
    u32 order;                                  /* among equal ones the lowest is next */
    u32 quantum, left;                          /* ms; quantum 0: no end */
    bool timed;
    u32 wake;                                   /* the time, if `timed` */
    u32 result;                                 /* of the wait */
    bool messages;                              /* it waits for them too: the result is n_wait */
    u32 n_wait;
    uint16_t wait[MAX_WAIT];                    /* objects */
    void *section;                              /* WAITING_CS */
    u32 fn, arg, handle;
    void *stack;
} ce_thread_t;

typedef enum { FREE, EVENT, MUTEX, SEMAPHORE, THREAD, PROCESS } type_t;
typedef struct {
    uint8_t type;
    bool manual, abandoned;
    uint16_t refs, gen;                         /* gen: a handle kept too long is found out */
    u32 count;                                  /* event: set; mutex: how often taken; semaphore; thread: its exit code */
    u32 max;
    ce_thread_t *thread;                        /* a mutex's owner, a thread itself: NULL when it has ended */
    WCHAR *name;
    void *data;                                 /* another part's: ce_handle_new() */
    void (*close)(void *data);
} object_t;

u32 ce_exe_stack;
static ce_thread_t *ce_current;
static ce_thread_t *threads[MAX_THREADS];       /* the first is the program's: when it ends, all do */
static u32 n_threads, order;
static ce_thread_t idle CE_COLD_BSS, main_thread CE_COLD_BSS, pausing CE_COLD_BSS;
static bool running, ending;
static object_t objects[MAX_OBJECTS] CE_COLD_BSS;
static ce_thread_t *dead;                       /* its memory is still to be freed (linked by `section`) */

/* For SysTick: when to look again */
static volatile bool timed;
static volatile u32 next_time;
static volatile bool at_once;                   /* PendSV: the thread itself gives way */
static u32 since;                               /* when the running thread got its turn */
static volatile bool pause_wanted;

/* ---- the switch ---- */

#define ICSR (*(volatile u32 *)0xe000ed04)
#define SHPR3 (*(volatile u32 *)0xe000ed20)
#define SYST ((volatile u32 *)0xe000e010)       /* CSR, RVR, CVR */
enum { PENDSVSET = 1 << 28, PENDSVCLR = 1 << 27, PENDSTCLR = 1 << 25 };

static void set_limit(u32 v) { __asm__ volatile("msr psplim, %0" :: "r"(v)); }

static void block(void) {
    at_once = true;
    ICSR = PENDSVSET;
    __asm__ volatile("dsb\n\tisb" ::: "memory");
}
static void want(void) { xlat_yield = block; }

static void ready(ce_thread_t *t) {
    t->state = READY;
    t->timed = t->messages = false;
    t->n_wait = 0;
    t->order = ++order;
    t->left = t->quantum;
    if (!t->suspended && t->prio < ce_current->prio) want();
}

static ce_thread_t *first(void) {
    ce_thread_t *best = &idle;
    for (u32 i = 0; i < n_threads; i++) {
        ce_thread_t *t = threads[i];
        if (t->state == READY && !t->suspended && (t->prio < best->prio || (t->prio == best->prio && t->order - best->order > 0x80000000u))) best = t;
    }
    return best;
}

/* PendSV, from a thread's stack. `frame`: what the exception saved there. Returns the two threads, to
 * switch from (r0) and to (r1), or 0. */
static uint64_t __attribute__((used)) next_thread(const u32 *frame, u32 exc_return) {
    ce_thread_t *me = ce_current;
    if (!me || !(at_once || me == &idle || xlat_can_stop(frame[6]))) return 0;  /* later: SysTick, or xlat_yield */
    u32 now = plat_ticks(), used = now - since;
    me->stopped = at_once || me == &idle ? 0 : frame[6];
    at_once = false;
    xlat_yield = NULL;

    bool input = ce_input_waits;
    ce_input_waits = false;
    if (ce_wave_waits) { ce_wave_waits = false; waves_wake(); }
    for (u32 i = 0; i < n_threads; i++) {
        ce_thread_t *t = threads[i];
        if (input && t->messages) { t->result = t->n_wait; ready(t); }          /* whose it is they find out */
        else if (t->timed && (int32_t)(now - t->wake) >= 0) { t->result = WAIT_TIMEOUT; ready(t); }
    }
    if (me->quantum && me->state == READY) {
        if (used >= me->left) { me->left = me->quantum; me->order = ++order; }
        else me->left -= used;
    }
    since = now;
    ce_thread_t *t = pause_wanted ? &pausing : first();

    u32 next = now + 0x7fffffff;
    for (u32 i = 0; i < n_threads; i++) {
        ce_thread_t *o = threads[i];
        if (o->timed && (int32_t)(o->wake - next) < 0) next = o->wake;
    }
    if (t->quantum && (int32_t)(now + t->left - next) < 0) next = now + t->left;
    next_time = next;
    timed = true;
    xlat_yield = NULL;                          /* ready() may have wanted it */
    if (t == me) return 0;

    me->acc0 = xlat_acc0;
    xlat_acc0 = t->acc0;
    ce_current = t;
    if (t->handle) ce_thread_kdata(&t->data, t->handle);
    if (!t->context.lr) t->context.lr = exc_return | 0x10;                      /* its first turn: no FPU state */
    return (u32)(uintptr_t)me | (uint64_t)(u32)(uintptr_t)t << 32;
}

void __attribute__((naked)) ce_isr_pendsv(void) {
    __asm__ volatile(
        "tst    lr, #4\n\t"                     /* the main stack: the translator's, or no program runs */
        "beq    1f\n\t"
        "mrs    r0, psp\n\t"
        "mov    r1, lr\n\t"
        "push   {r3, lr}\n\t"
        "bl     next_thread\n\t"
        "pop    {r3, lr}\n\t"
        "cbz    r1, 1f\n\t"
        "mrs    r2, psp\n\t"
        "stmia  r0!, {r2, r4-r11, lr}\n\t"
        "vstmia r0!, {s16-s31}\n\t"
        "ldmia  r1!, {r2, r4-r11, lr}\n\t"
        "vldmia r1!, {s16-s31}\n\t"
        "ldr    r3, [r1]\n\t"
        "movs   r0, #0\n\t"
        "msr    psplim, r0\n\t"
        "msr    psp, r2\n\t"
        "msr    psplim, r3\n"
        "1: bx  lr");
}

void ce_isr_systick(void) {
    if (xlat_yield || ce_input_waits || ce_wave_waits || pause_wanted || (timed && (int32_t)(plat_ticks() - next_time) >= 0)) {
        want();
        ICSR = PENDSVSET;
    }
}

void ce_ExitThread(u32 code);
u32 ce_CloseHandle(u32 h);

static void __attribute__((noreturn)) idle_loop(void) { for (;;) __asm__ volatile("wfi"); }
static void __attribute__((naked, noinline)) on_main_stack(void (*fn)(void)) {
    (void)fn;
    __asm__ volatile(
        "push   {r4, lr}\n\t"
        "mrs    r4, control\n\t"
        "bic    r1, r4, #2\n\t"
        "msr    control, r1\n\t"
        "isb\n\t"
        "blx    r0\n\t"
        "msr    control, r4\n\t"
        "isb\n\t"
        "pop    {r4, pc}");
}
static void __attribute__((noreturn)) pause_loop(void) {
    for (;;) {
        on_main_stack(plat_paused);
        pause_wanted = false;
        block();
    }
}
void ce_pause(void) { pause_wanted = running; }
static void __attribute__((noreturn)) thread_start(ce_thread_t *t) {
    ce_modules_thread(true);
    ce_ExitThread((u32)xlat_call(t->arg, 0, 0, 0, t->fn));
    __builtin_unreachable();
}

static void set_up(ce_thread_t *t, void *pc, u32 lo, u32 hi) {
    memset(&t->context, 0, sizeof t->context);
    u32 *f = (u32 *)(uintptr_t)((hi & ~7u) - 32);
    memset(f, 0, 32);
    f[0] = (u32)(uintptr_t)t;
    f[6] = (u32)(uintptr_t)pc & ~1u;
    f[7] = 0x01000000;
    t->context.sp = (u32)(uintptr_t)f;
    t->context.limit = lo;
}

/* ---- objects and handles ---- */

/* CE's fixed handles: GetCurrentThread() and GetCurrentProcess() are macros */
enum { CURRENT_THREAD = 0x41, CURRENT_PROCESS = 0x42 };

static u32 handle_of(const object_t *o) { return 0x40000002u | (u32)(o->gen & 0x3fff) << 12 | (u32)(o - objects) << 2; }
static object_t *object(u32 h, type_t type) {   /* type FREE: any */
    if (h == CURRENT_THREAD) h = ce_current->handle;
    object_t *o = &objects[h == CURRENT_PROCESS ? 0 : h >> 2 & (MAX_OBJECTS - 1)];
    if (o->type == FREE || (h != CURRENT_PROCESS && handle_of(o) != h) || (type != FREE && o->type != type)) {
        ce_last_error = ERROR_INVALID_HANDLE;
        return NULL;
    }
    return o;
}
static object_t *new_object(type_t type) {
    for (u32 i = 0; i < MAX_OBJECTS; i++) if (objects[i].type == FREE) {
        objects[i] = (object_t){ .type = (uint8_t)type, .refs = 1, .gen = (uint16_t)(objects[i].gen + 1) };
        return &objects[i];
    }
    ce_last_error = ERROR_NOT_ENOUGH_MEMORY;
    return NULL;
}
static bool same_name(const WCHAR *a, const WCHAR *b) {
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}
/* A new one, or the one with this name: *old */
static object_t *named(type_t type, u32 name, bool *old) {
    const WCHAR *s = name ? G(const WCHAR, name) : NULL;
    if (s && !*s) s = NULL;
    *old = false;
    ce_last_error = 0;
    if (s) for (u32 i = 0; i < MAX_OBJECTS; i++) {
        object_t *o = &objects[i];
        if (o->type == type && o->name && same_name(o->name, s)) { o->refs++; *old = true; ce_last_error = ERROR_ALREADY_EXISTS; return o; }
    }
    object_t *o = new_object(type);
    if (o && s) {
        u32 n = 0;
        while (s[n]) n++;
        o->name = plat_alloc((n + 1) * sizeof *s, 8);
        if (!o->name) { o->type = FREE; ce_last_error = ERROR_NOT_ENOUGH_MEMORY; return NULL; }
        memcpy(o->name, s, (n + 1) * sizeof *s);
    }
    return o;
}

/* ---- waits ---- */

static bool signaled(const object_t *o, const ce_thread_t *t) {
    switch (o->type) {
    case EVENT: case SEMAPHORE: return o->count;
    case MUTEX: return !o->thread || o->thread == t;
    case THREAD: return !o->thread;
    default: return false;
    }
}
/* It is signaled: t has waited for it, as number i */
static void take(object_t *o, ce_thread_t *t, u32 i) {
    t->result = i;
    if ((o->type == EVENT && !o->manual) || o->type == SEMAPHORE) o->count--;
    if (o->type == MUTEX) {
        o->thread = t;
        o->count++;
        if (o->abandoned) { o->abandoned = false; t->result = WAIT_ABANDONED + i; }
    }
}
/* Who waits for it and is the first: by priority, then by time */
static ce_thread_t *waits(const object_t *o, u32 *i) {
    ce_thread_t *best = NULL;
    for (u32 k = 0; k < n_threads; k++) {
        ce_thread_t *t = threads[k];
        if (t->state != WAITING || (best && (t->prio > best->prio || (t->prio == best->prio && t->order - best->order < 0x80000000u)))) continue;
        for (u32 j = 0; j < t->n_wait; j++) if (t->wait[j] == o - objects) { best = t; *i = j; break; }
    }
    return best;
}
static void announce(object_t *o) {
    ce_thread_t *t;
    u32 i = 0;
    while (signaled(o, NULL) && (t = waits(o, &i))) { take(o, t, i); ready(t); }
}
static void lift(ce_thread_t *owner) {         /* while the caller waits for what it has */
    if (owner->prio > ce_current->prio) owner->prio = ce_current->prio;
}
static void wait_until(state_t state, u32 ms) {
    ce_thread_t *t = ce_current;
    t->state = state;
    t->order = ++order;                         /* among those who wait: the first comes first */
    t->timed = ms < 0x7fffffff;                 /* INFINITE is ~0 */
    t->wake = plat_ticks() + ms + 1;            /* not less than ms: this one has begun already */
    block();
}

static u32 wait_for(u32 n, const u32 *h, u32 ms, bool messages) {
    ce_thread_t *t = ce_current;
    if (n > MAX_WAIT) { ce_last_error = ERROR_INVALID_PARAMETER; return WAIT_FAILED; }
    for (u32 i = 0; i < n; i++) {
        object_t *o = object(h[i], FREE);
        if (!o) return WAIT_FAILED;
        t->wait[i] = (uint16_t)(o - objects);
    }
    for (u32 i = 0; i < n; i++) if (signaled(&objects[t->wait[i]], t)) { take(&objects[t->wait[i]], t, i); return t->result; }
    if (!ms) return WAIT_TIMEOUT;
    for (u32 i = 0; i < n; i++) if (objects[t->wait[i]].type == MUTEX) lift(objects[t->wait[i]].thread);
    t->n_wait = n;
    t->messages = messages;
    wait_until(WAITING, ms);
    return t->result;
}
u32 ce_WaitForMultipleObjects(u32 n, u32 handles, u32 all, u32 ms) {
    if (!n || all) { ce_last_error = ERROR_INVALID_PARAMETER; return WAIT_FAILED; }     /* CE cannot wait for all */
    return wait_for(n, G(const u32, handles), ms, false);
}
u32 ce_wait_or_message(u32 n, u32 handles, u32 ms) { return wait_for(n, G(const u32, handles), ms, true); }
u32 ce_WaitForSingleObject(u32 h, u32 ms) {
    return wait_for(1, &h, ms, false);
}
void ce_Sleep(u32 ms) {
    if (ms) { wait_until(SLEEPING, ms); return; }
    ce_current->order = ++order;                /* the rest of the turn to its equals */
    ce_current->left = ce_current->quantum;
    block();
}

u32 ce_CreateEventW(u32 security, u32 manual, u32 set, u32 name) {
    bool old;
    (void)security;
    object_t *o = named(EVENT, name, &old);
    if (o && !old) { o->manual = manual; o->count = set != 0; }
    return o ? handle_of(o) : 0;
}
u32 ce_OpenEventW(u32 access, u32 inherit, u32 name) {
    bool old;
    (void)access; (void)inherit;
    object_t *o = named(EVENT, name, &old);
    if (!o) return 0;
    if (old) { ce_last_error = 0; return handle_of(o); }
    ce_CloseHandle(handle_of(o));
    ce_last_error = ERROR_FILE_NOT_FOUND;
    return 0;
}
u32 ce_EventModify(u32 h, u32 what) {           /* 1: PulseEvent, 2: ResetEvent, 3: SetEvent */
    object_t *o = object(h, EVENT);
    if (!o) return 0;
    if (what & 1) { o->count = 1; announce(o); }
    if (what < 3) o->count = 0;
    return 1;
}

u32 ce_CreateMutexW(u32 security, u32 mine, u32 name) {
    bool old;
    (void)security;
    object_t *o = named(MUTEX, name, &old);
    if (o && !old && mine) { o->thread = ce_current; o->count = 1; }
    return o ? handle_of(o) : 0;
}
static void let_go(object_t *o) {
    o->thread->prio = o->thread->base;
    o->thread = NULL;
    o->count = 0;
    announce(o);
    if (first()->prio < ce_current->prio) want();               /* it may have been raised until now */
}
u32 ce_ReleaseMutex(u32 h) {
    object_t *o = object(h, MUTEX);
    if (!o) return 0;
    if (o->thread != ce_current) { ce_last_error = ERROR_NOT_OWNER; return 0; }
    if (!--o->count) let_go(o);
    return 1;
}

u32 ce_CreateSemaphoreW(u32 security, u32 count, u32 max, u32 name) {
    bool old;
    (void)security;
    if ((int32_t)max <= 0 || count > max) { ce_last_error = ERROR_INVALID_PARAMETER; return 0; }
    object_t *o = named(SEMAPHORE, name, &old);
    if (o && !old) { o->count = count; o->max = max; }
    return o ? handle_of(o) : 0;
}
u32 ce_ReleaseSemaphore(u32 h, u32 n, u32 before) {
    object_t *o = object(h, SEMAPHORE);
    if (!o) return 0;
    if (!n || n > o->max - o->count) { ce_last_error = n ? ERROR_TOO_MANY_POSTS : ERROR_INVALID_PARAMETER; return 0; }
    if (before) *G(u32, before) = o->count;
    o->count += n;
    announce(o);
    return 1;
}

/* ---- critical sections, and what programs do without a lock ---- */

typedef struct { u32 count, owner, event, needtrap, contentions; } section_t;
void ce_InitializeCriticalSection(u32 cs) { memset(G(section_t, cs), 0, sizeof(section_t)); }
void ce_DeleteCriticalSection(u32 cs) { (void)cs; }
u32 ce_TryEnterCriticalSection(u32 cs) {
    section_t *c = G(section_t, cs);
    if (c->count && c->owner != ce_current->handle) return 0;
    c->owner = ce_current->handle;
    c->count++;
    return 1;
}
void ce_EnterCriticalSection(u32 cs) {
    section_t *c = G(section_t, cs);
    if (ce_TryEnterCriticalSection(cs)) return;
    c->contentions++;
    for (u32 i = 0; i < n_threads; i++) if (threads[i]->handle == c->owner) lift(threads[i]);
    ce_current->section = c;
    wait_until(WAITING_CS, FOREVER);            /* until LeaveCriticalSection has made it ours */
}
void ce_LeaveCriticalSection(u32 cs) {
    section_t *c = G(section_t, cs);
    if (c->owner != ce_current->handle || !c->count || --c->count) return;
    c->owner = 0;
    ce_current->prio = ce_current->base;
    ce_thread_t *best = NULL;
    for (u32 i = 0; i < n_threads; i++) {
        ce_thread_t *t = threads[i];
        if (t->state == WAITING_CS && t->section == c &&
            (!best || t->prio < best->prio || (t->prio == best->prio && t->order - best->order > 0x80000000u))) best = t;
    }
    if (best) { c->owner = best->handle; c->count = 1; ready(best); }
    if (first()->prio < ce_current->prio) want();
}

u32 ce_InterlockedIncrement(u32 p) { return ++*G(u32, p); }
u32 ce_InterlockedDecrement(u32 p) { return --*G(u32, p); }
u32 ce_InterlockedExchange(u32 p, u32 v) { u32 *q = G(u32, p), old = *q; *q = v; return old; }
u32 ce_InterlockedExchangeAdd(u32 p, u32 v) { u32 *q = G(u32, p), old = *q; *q = old + v; return old; }
u32 ce_InterlockedCompareExchange(u32 p, u32 v, u32 is) { u32 *q = G(u32, p), old = *q; if (old == is) *q = v; return old; }
u32 ce_InterlockedTestExchange(u32 p, u32 is, u32 v) { return ce_InterlockedCompareExchange(p, v, is); }

/* ---- threads ---- */

u32 ce_stack_size(u32 asked) {
    enum { LEAST = 0x10000, MOST = 0x40000 };   /* there is no memory on demand; a linker's default may be 1 MB */
    return asked < LEAST ? LEAST : asked > MOST ? MOST : (asked + 7) & ~7u;
}
static void bury(void) {                        /* not by itself: it stands on its stack */
    for (ce_thread_t *t; (t = dead);) { dead = t->section; plat_free(t->stack); plat_free(t); }
}
static bool add(ce_thread_t *t, u32 prio) {
    object_t *o = n_threads < MAX_THREADS ? new_object(THREAD) : NULL;
    if (!o) { ce_last_error = ERROR_NOT_ENOUGH_MEMORY; return false; }
    o->thread = t;
    o->count = STILL_ACTIVE;
    t->handle = handle_of(o);
    t->base = t->prio = prio;
    t->quantum = t->left = CE_QUANTUM;
    t->order = ++order;
    t->state = READY;
    threads[n_threads++] = t;
    return true;
}

u32 ce_CreateThread(u32 security, u32 size, u32 fn, u32 arg, u32 flags, u32 id) {
    enum { CREATE_SUSPENDED = 4, STACK_SIZE_IS_A_RESERVATION = 0x10000 };
    (void)security;
    bury();
    size = ce_stack_size(flags & STACK_SIZE_IS_A_RESERVATION && size ? size : ce_exe_stack);
    ce_thread_t *t = plat_alloc(sizeof *t, 8);
    void *stack = t ? plat_alloc(size, 8) : NULL;
    if (stack) {
        memset(t, 0, sizeof *t);
        t->fn = fn;
        t->arg = arg;
        t->stack = stack;
        t->suspended = flags & CREATE_SUSPENDED ? 1 : 0;
        set_up(t, thread_start, (u32)(uintptr_t)stack, (u32)(uintptr_t)stack + size);
        if (add(t, 251)) {                      /* THREAD_PRIORITY_NORMAL, whatever its maker has */
            if (id) *G(u32, id) = t->handle;    /* CE 5: the id is the handle */
            if (t->prio < ce_current->prio && !t->suspended) want();
            return t->handle;
        }
        plat_free(stack);
    }
    if (t) plat_free(t);
    ce_last_error = ERROR_NOT_ENOUGH_MEMORY;
    return 0;
}

/* t runs no more; if it is the caller, until block() */
static void end(ce_thread_t *t, u32 code) {
    u32 i = 0;
    gwe_thread_ends(t->handle);
    while (threads[i] != t) i++;
    n_threads--;
    for (; i < n_threads; i++) threads[i] = threads[i + 1];
    t->state = DEAD;
    t->timed = t->messages = false;
    if (t != &main_thread) { t->section = dead; dead = t; }     /* that one's memory is not from here */
    for (i = 0; i < MAX_OBJECTS; i++) {
        object_t *o = &objects[i];
        if (o->thread != t) continue;
        if (o->type == MUTEX) { o->abandoned = true; let_go(o); }
        if (o->type == THREAD) {
            o->thread = NULL;
            o->count = code;
            announce(o);
            if (!o->refs) o->type = FREE;
        }
    }
}
/* The program's DLLs are told, when nobody else runs any more */
void ce_process_exit(u32 code) {
    if (!ending && ce_modules_any()) {
        ending = true;
        for (u32 i = n_threads; i--;) if (threads[i] != ce_current) end(threads[i], code);
        ce_modules_end();
    }
    xlat_exit(code);
}
void ce_ExitThread(u32 code) {
    if (ce_current == &main_thread) ce_process_exit(code);
    ce_modules_thread(false);
    end(ce_current, code);
    block();
    __builtin_unreachable();
}
u32 ce_TerminateThread(u32 h, u32 code) {
    object_t *o = object(h, THREAD);
    if (!o) return 0;
    if (o->thread == ce_current) ce_ExitThread(code);
    if (o->thread == &main_thread) ce_process_exit(code);
    if (o->thread) end(o->thread, code);
    return 1;
}
u32 ce_TerminateProcess(u32 process, u32 code) { if (!object(process, EVENT)) ce_process_exit(code); return 1; }       /* an event: see CreateProcessW() */
u32 ce_GetExitCodeThread(u32 h, u32 code) {
    object_t *o = object(h, THREAD);
    if (o) *G(u32, code) = o->count;
    return o != NULL;
}
u32 ce_GetExitCodeProcess(u32 h, u32 code) {
    object_t *o = object(h, FREE);
    if (!o || (o->type != PROCESS && o->type != EVENT)) return 0;
    *G(u32, code) = o->type == PROCESS ? STILL_ACTIVE : 0;      /* an event: see CreateProcessW() */
    return 1;
}

static ce_thread_t *thread(u32 h) {
    object_t *o = object(h, THREAD);
    if (o && !o->thread) ce_last_error = ERROR_INVALID_HANDLE;
    return o ? o->thread : NULL;
}
u32 ce_thread_self(void) { return ce_current->handle; }
ce_thread_data_t *ce_thread_data(u32 h) {
    for (u32 i = 0; i < n_threads; i++) if (threads[i]->handle == h) return &threads[i]->data;
    return NULL;
}
void ce_thread_wake(u32 h) {
    for (u32 i = 0; i < n_threads; i++) if (threads[i]->handle == h && threads[i]->messages) { threads[i]->result = threads[i]->n_wait; ready(threads[i]); }
}
u32 ce_SuspendThread(u32 h) {
    ce_thread_t *t = thread(h);
    if (!t) return -1;
    u32 before = t->suspended++;
    if (t == ce_current) block();
    return before;
}
u32 ce_ResumeThread(u32 h) {
    ce_thread_t *t = thread(h);
    if (!t) return -1;
    u32 before = t->suspended;
    if (before) t->suspended--;
    if (before == 1 && t->state == READY && t->prio < ce_current->prio) want();
    return before;
}
u32 ce_CeSetThreadPriority(u32 h, u32 prio) {
    ce_thread_t *t = thread(h);
    if (!t) return 0;
    if (prio > 255) { ce_last_error = ERROR_INVALID_PARAMETER; return 0; }
    t->base = t->prio = prio;
    if (first()->prio < ce_current->prio) want();
    return 1;
}
u32 ce_CeGetThreadPriority(u32 h) { ce_thread_t *t = thread(h); return t ? t->base : 0x7fffffff; }
u32 ce_SetThreadPriority(u32 h, u32 prio) {     /* 0: time critical, 3: normal, 7: idle */
    if (prio > 7) { ce_last_error = ERROR_INVALID_PARAMETER; return 0; }
    return ce_CeSetThreadPriority(h, 248 + prio);
}
u32 ce_GetThreadPriority(u32 h) { u32 p = ce_CeGetThreadPriority(h); return p > 255 ? p : p < 248 ? 0 : p - 248; }
u32 ce_CeGetThreadQuantum(u32 h) { ce_thread_t *t = thread(h); return t ? t->quantum : 0x7fffffff; }
u32 ce_CeSetThreadQuantum(u32 h, u32 ms) {
    ce_thread_t *t = thread(h);
    if (t) t->quantum = t->left = ms < 0x7fffffff ? ms : 0;
    return t != NULL;
}

u32 ce_CloseHandle(u32 h) {
    object_t *o = object(h, FREE);
    if (!o) return 0;
    if (h == CURRENT_THREAD || o->type == PROCESS) return 1;
    if (o->refs && --o->refs) return 1;
    if (o->type == THREAD && o->thread) return 1;               /* it runs on: end() frees the object */
    ce_thread_t *t;
    for (u32 i; (t = waits(o, &i));) { t->result = WAIT_FAILED; t->data.error = ERROR_INVALID_HANDLE; ready(t); }
    if (o->name) plat_free(o->name);
    o->name = NULL;
    o->type = FREE;
    if (o->close) o->close(o->data);
    return 1;
}

u32 ce_handle_new(u32 kind, void *data, void (*close)(void *)) {
    object_t *o = new_object(kind);
    if (!o) return 0;
    o->data = data;
    o->close = close;
    return handle_of(o);
}
void *ce_handle_data(u32 h, u32 kind) { object_t *o = object(h, kind); return o ? o->data : NULL; }
void ce_handles_each(u32 kind, void (*fn)(void *)) {
    for (u32 i = 0; running && i < MAX_OBJECTS; i++) if (objects[i].type == kind) fn(objects[i].data);
}
void ce_handles_close(void) {
    for (u32 i = 0; i < MAX_OBJECTS; i++) if (objects[i].type >= CE_FILE) { objects[i].type = FREE; objects[i].close(objects[i].data); }
}

/* ---- the process ---- */

void ce_threads_clear_slot(u32 slot) { for (u32 i = 0; i < n_threads; i++) threads[i]->data.tls[slot] = 0; }

void ce_threads_init(u32 *process) {
    memset(objects, 0, sizeof objects);
    memset(&idle, 0, sizeof idle);
    memset(&pausing, 0, sizeof pausing);
    memset(&main_thread, 0, sizeof main_thread);
    n_threads = order = 0;
    dead = NULL;
    ce_current = &main_thread;
    *process = handle_of(new_object(PROCESS));                  /* object(CURRENT_PROCESS) expects it first */
    add(&main_thread, 251);
    ce_thread_kdata(&main_thread.data, main_thread.handle);
}

/* ---- the program's faults ---- */

bool ce_fault(u32 *frame, const u32 *r4_11, u32 exc_return, ce_fault_t *f) {
    enum { FRAME = 26 };                        /* words, with s0-s15 */
    u32 cfsr = *(volatile u32 *)0xe000ed28, pc = frame[6], limit;
    bool full = exc_return >> 2 & 1 && cfsr & CE_STACK_FULL;
    __asm__ volatile("mrs %0, psplim" : "=r"(limit));
    if (full && (u32)(uintptr_t)frame - limit < 8) {     /* no room for the frame either: it is not there, but the return takes one */
        memset(frame, 0, FRAME * sizeof *frame);
        pc = 0;
    }
    memcpy(f->r, frame, 16);
    memcpy(f->r + 4, r4_11, 32);
    f->r[12] = frame[4];
    f->r[13] = (u32)(uintptr_t)(frame + (exc_return >> 4 & 1 ? 8 : FRAME)) + (frame[7] >> 9 & 1) * 4;
    f->r[14] = frame[5];
    f->r[15] = pc;
    f->cfsr = cfsr;                             /* MMFAR, BFAR: if they are valid */
    f->address = cfsr >> 7 & 1 ? *(volatile u32 *)0xe000ed34 : cfsr >> 15 & 1 ? *(volatile u32 *)0xe000ed38 : 0;
    f->guest = xlat_guest_pc(pc);
    if (!f->guest) f->guest = xlat_at & ~1u;                        /* bit 0: Thumb code */
    /* On the main stack the translator and the interpreter run, on the program's its own code and the
     * API with what the program gave it. In an interrupt it is not the program's fault. */
    if (!running || !(exc_return >> 3 & 1)) return false;
    frame[0] = (u32)CE_ACCESS_VIOLATION;
    frame[6] = (u32)(uintptr_t)xlat_exit & ~1u;
    frame[7] = 1 << 24;
    *(volatile u32 *)0xe000ed28 = cfsr;         /* write one to clear */
    return true;
}

static u32 stopped(u32 pc[XLAT_STOPPED]) {
    u32 n = 0;
    for (u32 i = 0; i < n_threads; i++) if (threads[i] != ce_current && threads[i]->stopped) pc[n++] = threads[i]->stopped;
    return n;
}

static u32 exe_entry;
static void main_start(u32 a, u32 b, u32 c, u32 d) {           /* native, but called as the program is */
    enum { STATUS_DLL_INIT_FAILED = (int)0xc0000142 };
    ce_process_exit(ce_modules_start() ? (u32)xlat_call(a, b, c, d, exe_entry) : (u32)STATUS_DLL_INIT_FAILED);
}
u32 ce_threads_run(u32 entry, u32 lo, u32 hi, const u32 args[4]) {
    static uint64_t idle_stack[16];             /* an exception's frame, no more */
    static uint64_t pause_stack[32];            /* and a little */
    set_up(&idle, idle_loop, (u32)(uintptr_t)idle_stack, (u32)(uintptr_t)(idle_stack + 16));
    idle.prio = 256;
    set_up(&pausing, pause_loop, (u32)(uintptr_t)pause_stack, (u32)(uintptr_t)(pause_stack + 32));
    pause_wanted = false;
    main_thread.context.limit = lo;
    since = plat_ticks();
    next_time = since + CE_QUANTUM;
    timed = true;
    at_once = false;
    xlat_yield = NULL;
    xlat_acc0 = 0;
    xlat_stopped_hook = stopped;
    SHPR3 |= 0xffff0000u;                       /* PendSV and SysTick after everything else */
    SYST[1] = plat_tick_clocks() - 1;
    SYST[2] = 0;
    SYST[0] = 7;                                /* the processor's clock, its interrupt, on */
    set_limit(lo);
    running = true;
    ending = false;
    exe_entry = entry;
    u32 code = (u32)xlat_run((u32)(uintptr_t)main_start, hi, args);  /* whoever ends the program returns from here */
    running = false;
    SYST[0] = 0;
    ICSR = PENDSVCLR | PENDSTCLR;
    __asm__ volatile("dsb\n\tisb" ::: "memory");
    set_limit(0);
    xlat_yield = NULL;
    xlat_stopped_hook = NULL;
    ce_data = &main_thread.data;
    return code;
}
