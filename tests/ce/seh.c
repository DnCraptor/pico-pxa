/*
 * pico-pxa: exceptions that a program catches: its own faults and those of the API it calls, RaiseException(),
 * filters that want them, do not, or put things right; __finally, exceptions inside of both, through native
 * code and in other threads. The functions with __try are in seh.S. With an argument it ends by one that nobody
 * catches: "raise", "throw" (C++'s), "terminate", "filter" (the filter goes wrong each time).
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR;
typedef unsigned u32;
typedef struct { u32 code, flags, record, address, n, info[15]; } record_t;
typedef struct { u32 flags, r[16], psr; } context_t;
typedef struct { record_t *e; context_t *c; } pointers;
typedef int body_t(int);
typedef int filter_t(pointers *, int id);
typedef void last_t(int abnormal, int id);

int printf(const char *, ...);
int sprintf(char *, const char *, ...);
int strcmp(const char *, const char *);
char *strcat(char *, const char *);
void *CreateThread(void *, u32, u32 (*)(void *), void *, u32, u32 *);
u32 WaitForSingleObject(void *, u32);
int CloseHandle(void *);
int GetExitCodeThread(void *, u32 *);
void Sleep(u32);
void RaiseException(u32, u32, u32, const void *);
void _CxxThrowException(void *, const void *);
void terminate(void);
void *set_terminate(void (*)(void));

int except_(body_t *, int, filter_t *, int), except_large(body_t *, int, filter_t *, int), except_added(body_t *, int, filter_t *, int), except_all(body_t *, int, filter_t *, int);
int finally_(body_t *, int, last_t *, int), both(body_t *, int, filter_t *, int, last_t *), inside(body_t *, int, filter_t *, int, last_t *);
int thumb_except(body_t *, int, filter_t *, int);
static int (*volatile thumb_try)(body_t *, int, filter_t *, int) = thumb_except;        /* so that the linker does not have to change the state: what it makes for that cannot be moved */
body_t reads, writes, swaps, undefined, reads_r1, fails_at_once, jumps, raises, divides, divides_long, copies, sorts, compares, breaks, thumb_reads;
body_t pushed, alone, moved, unlisted, deep1, thumb3, thumb4, refused, ended2, ended3, ended4, filter_raises, end_raises, normal_end_raises, level2, only, caught;

enum { VIOLATION = (int)0xc0000005, ILLEGAL = (int)0xc000001d, DIVISION = (int)0xc0000094, NOWHERE = 0x70000000 };
int three[3] = { 3, 1, 2 };
static int good = 1234, wrong, silent;
static char log[200];
static void note(const char *s) { if (log[0]) strcat(log, " "); strcat(log, s); }
static record_t last;

static void expect(const char *what, int got, int want, const char *way) {
    int ok = got == want && !strcmp(log, way);
    if (!ok || !silent) printf("%s: %s\n", what, ok ? "ok" : "WRONG");
    if (!ok) { printf("  %x, wanted %x; %s, wanted %s\n", got, want, log, way); wrong++; }
    log[0] = 0;
}

/* ---- filters and what is done in the end ---- */

int yes(pointers *p, int id) { char s[20]; sprintf(s, "yes%d", id); note(s); last = *p->e; return 1; }
int no(pointers *p, int id) { char s[20]; sprintf(s, "no%d", id); note(s); last = *p->e; return 0; }
int only_500(pointers *p, int id) { char s[20]; sprintf(s, "500?%d", id); note(s); return p->e->code == 0x500; }
static int mends(pointers *p, int id) { (void)id; note("mends"); p->c->r[1] = (u32)&good; return -1; }
static int goes_on(pointers *p, int id) { (void)id; (void)p; note("on"); return -1; }
static int nested_filter(pointers *p, int id) { (void)id; (void)p; note("filter"); return except_(raises, 0x600, yes, 6) == 0x600 ? 1 : 0; }
void done(int abnormal, int id) { char s[20]; sprintf(s, "%s%d", abnormal ? "end" : "normal", id); note(s); }

/* ---- bodies ---- */

int fine(int a) { return a + 1; }

static u32 in_thread(void *id) {
    int k = (int)id, bad = 0;
    for (int i = 0; i < 40; i++) {
        if (except_all(k & 1 ? deep1 : thumb3, NOWHERE + k * 64 + i, 0, 0) != VIOLATION) bad++;
        if (except_all(raises, 0x1000 + k, 0, 0) != 0x1000 + k) bad++;
        if (i % 8 == k) Sleep(1);
    }
    return (u32)bad;
}

/* ---- what nobody catches ---- */

static void handler(void) { printf("the program's own end\n"); }
static int fails(pointers *p, int id) { (void)p; (void)id; return reads(NOWHERE); }
static int is(const WCHAR *line, const char *s) { while (*s && *line == *s) line++, s++; return !*s; }
static const struct { u32 table, spare; char name[16]; } type = { 0, 0, ".?AVthing@@" };
static const struct { u32 properties; const void *type; } way = { 0, &type };
static const struct { int n; const void *of[1]; } ways = { 1, { &way } };
static const struct { u32 attributes, unwind, forward; const void *ways; } thrown = { 0, 0, 0, &ways };

int WinMainCRTStartup(void *instance, void *before, const WCHAR *line) {
    void *h[4];
    if (is(line, "raise")) RaiseException(0x1234, 0, 0, 0);
    if (is(line, "throw")) { int object = 5; _CxxThrowException(&object, &thrown); }
    if (is(line, "terminate")) { set_terminate(handler); terminate(); }
    if (is(line, "filter")) except_(reads, NOWHERE, fails, 1);

    expect("no exception", except_(fine, 41, yes, 1), 42, "");
    expect("DebugBreak", except_(breaks, 5, yes, 1), 5, "");
    expect("a read", except_(reads, NOWHERE + 4, yes, 1), VIOLATION, "yes1");
    expect("what the filter was told", last.n == 2 && !last.info[0] && last.info[1] == NOWHERE + 4 && last.address == (u32)reads, 1, "");
    expect("a write", except_(writes, NOWHERE + 8, yes, 2), VIOLATION, "yes2");
    expect("what the filter was told", last.n == 2 && last.info[0] == 1 && last.info[1] == NOWHERE + 8 && last.address == (u32)writes, 1, "");
    expect("NULL", except_(reads, 0, yes, 1), VIOLATION, "yes1");
    expect("SWP", except_(swaps, NOWHERE, yes, 1), VIOLATION, "yes1");
    expect("an undefined instruction", except_(undefined, 0, yes, 1), ILLEGAL, "yes1");
    expect("a call to NULL", except_(jumps, 0, yes, 1), VIOLATION, "yes1");
    expect("a call to nowhere", except_(jumps, NOWHERE, yes, 1), VIOLATION, "yes1");
    expect("memcpy", except_(copies, NOWHERE, yes, 1), VIOLATION, "yes1");
    expect("a division by zero", except_(divides, 0, yes, 1), DIVISION, "yes1");
    expect("a long one", except_(divides_long, 0, yes, 1), DIVISION, "yes1");
    expect("a division", except_(divides, 7, yes, 1), 14, "");
    expect("RaiseException", except_(raises, 0x300, yes, 1), 0x300, "yes1");
    expect("what the filter was told", last.n == 3 && last.info[0] == 0x301 && last.info[2] == 3 && !last.flags, 1, "");
    expect("a large function", except_large(reads, NOWHERE, yes, 1), VIOLATION, "yes1");
    expect("another one", except_added(reads, NOWHERE, yes, 1), VIOLATION, "yes1");
    expect("no filter", except_all(reads, NOWHERE, 0, 0), VIOLATION, "");
    expect("in a prolog", except_(fails_at_once, NOWHERE, yes, 1), VIOLATION, "yes1");

    expect("through a function", except_(pushed, NOWHERE, yes, 1), VIOLATION, "yes1");
    expect("through a small one", except_(alone, NOWHERE, yes, 1), VIOLATION, "yes1");
    expect("through one with a frame", except_(moved, NOWHERE, yes, 1), VIOLATION, "yes1");
    expect("through one not in the table", except_(unlisted, NOWHERE, yes, 1), VIOLATION, "yes1");
    expect("through many", except_large(deep1, NOWHERE, yes, 1), VIOLATION, "yes1");
    expect("Thumb code", thumb_try(thumb_reads, NOWHERE, 0, 0), VIOLATION, "");
    expect("Thumb and ARM code", except_(thumb3, NOWHERE, yes, 1), VIOLATION, "yes1");
    expect("the other way", thumb_try(thumb4, NOWHERE, 0, 0), VIOLATION, "");

    expect("a filter mends it", except_(reads_r1, NOWHERE, mends, 1), 1234, "mends");
    expect("RaiseException comes back", except_(raises, 0x300, goes_on, 1), 77, "on");
    expect("__finally", finally_(fine, 1, done, 1), 2, "normal1");
    expect("two of them", except_(ended2, 0x300, yes, 3), 0x300, "yes3 end1 end2");
    expect("the inner one refuses", except_(refused, 0x300, yes, 2), 0x300, "no1 yes2");
    expect("that and __finally", except_(ended3, 0x300, yes, 2), 0x300, "no1 yes2 end3");
    expect("both in one function", both(raises, 0x300, yes, 5, done), 0x300, "yes5 end5");
    expect("both, without an exception", both(fine, 1, yes, 5, done), 2, "normal5");
    expect("__except inside", inside(raises, 0x300, yes, 5, done), 0x300, "yes5 normal5");
    expect("both refuse", except_(level2, 0x300, yes, 1), 0x300, "no2 yes1 end2");
    expect("only the right one", except_(only, 0x500, yes, 1), 0x500, "500?9");
    expect("only the right one", except_(only, 0x501, yes, 1), 0x501, "500?9 yes1");

    expect("an exception for a filter", except_(raises, 0x300, nested_filter, 1), 0x300, "filter yes6");
    expect("an exception out of a filter", except_(filter_raises, 0x300, yes, 1), 0x500, "yes1");
    expect("out of __finally", except_(end_raises, 0x300, yes, 1), 0x500, "yes1 yes1");
    expect("out of a normal end", except_(normal_end_raises, 1, yes, 1), 0x500, "yes1");
    expect("through qsort", except_(ended4, (int)compares, yes, 1), 0x500, "yes1 end4");
    expect("again", except_(ended4, (int)compares, yes, 1), 0x500, "yes1 end4");
    expect("caught inside of qsort", except_(sorts, (int)caught, no, 1), 5, "");

    int bad = 0;
    for (int i = 0; i < 3000; i++) if (except_all(i & 1 ? deep1 : reads, NOWHERE + i, 0, 0) != VIOLATION) bad++;
    expect("3000 times", bad, 0, "");
    for (int i = 0; i < 4; i++) h[i] = CreateThread(0, 0, in_thread, (void *)i, 0, 0);
    for (int i = 0; i < 4; i++) { u32 n = 1; WaitForSingleObject(h[i], ~0u); GetExitCodeThread(h[i], &n); CloseHandle(h[i]); bad += (int)n; }
    expect("in four threads", bad, 0, "");
    printf("%d wrong\n", wrong);
    return wrong;
}
