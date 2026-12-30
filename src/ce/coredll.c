/*
 * pico-pxa: the part of COREDLL.dll that needs neither threads (thread.c) nor windows: memory,
 * strings, formatting, time, the process. A first set, for console programs and a C runtime's start.
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "gwe.h"

typedef uint32_t u32;

/* ---- the process ---- */

/* What programs read at 0xFFFFC800: the pointer to the thread's TLS slots, then handles */
static struct { u32 *tls; u32 sys[32]; u32 rest[223]; } kdata;
ce_thread_data_t *ce_data;
static uint64_t tls_used;
static const WCHAR *command_line;

enum { ERROR_INVALID_PARAMETER = 87, ERROR_INSUFFICIENT_BUFFER = 122 };

u32 ce_wide_length(const WCHAR *s) { u32 n = 0; while (s[n]) n++; return n; }
#define wlen ce_wide_length

void ce_nobody_init(void) {
    ce_threads_init(&kdata.sys[2]);
    ce_registry_init();
}
ce_error_t ce_process_init(const ce_module_t *m, const WCHAR *path, const WCHAR *cmdline) {
    command_line = ce_starts(path, cmdline);
    tls_used = 0xf;                             /* the first four are the system's */
    ce_exe_stack = m->stack;
    ce_threads_init(&kdata.sys[2]);             /* SH_CURPROC: in CE 5 an id is the handle */
    ce_stdio_init();
    ce_registry_init();
    xlat_kdata = (u32)(uintptr_t)&kdata;
    xlat_kernel_hook = ce_kernel_call;
    xlat_plain_hook = ce_plain;
    ce_seh_init();
    return ce_modules_init(m, path);
}

void ce_thread_kdata(ce_thread_data_t *data, u32 handle) {
    ce_data = data;
    kdata.tls = data->tls;
    kdata.sys[1] = handle;                      /* SH_CURTHREAD */
}

enum { VAST = 2, PAGE = 4096 };
static struct { uint8_t *at; u32 n, taken; } vast[VAST];        /* what was reserved: see VirtualAlloc() */
static u32 told;                                /* how often the program was told of what is no block */
u32 ce_process_run(u32 lo, u32 hi, u32 show) {
    const ce_module_t *exe = ce_module_of(0);
    u32 args[4] = { exe->base, 0, (u32)(uintptr_t)command_line, show };       /* WinMain's, and the entry's */
    told = 0;
    u32 code = ce_threads_run(exe->entry, lo, hi, args);
    gwe_end();
    waves_end();
    ce_stdio_end();
    ce_maps_end();
    ce_handles_close();
    ce_sockets_end();
    ce_inet_end();
    ce_registry_end();
    memset(vast, 0, sizeof vast);
    return code;
}

u32 ce_GetLastError(void) { return ce_last_error; }
void ce_SetLastError(u32 e) { ce_last_error = e; }
u32 ce_ReadProcessMemory(u32 process, u32 from, u32 to, u32 n, u32 done) { (void)process; ce_copy(G(void, to), G(void, from), n); if (done) *G(u32, done) = n; return 1; }
u32 ce_WriteProcessMemory(u32 process, u32 to, u32 from, u32 n, u32 done) { return ce_ReadProcessMemory(process, from, to, n, done); }
u32 ce_GetOwnerProcess(void) { return kdata.sys[2]; }
u32 ce_GetCallerProcess(void) { return kdata.sys[2]; }
/* MFC adds (this + 1) << 25, the process's slot, to its functions' addresses. There are no slots */
u32 ce_GetProcessIndexFromID(u32 id) { (void)id; return ~0u; }
void ce_SystemIdleTimerReset(void) { }
u32 ce_SetPowerRequirement(u32 device, u32 state, u32 flags, u32 system, u32 system_flags) { (void)device; (void)state; (void)flags; (void)system; (void)system_flags; return 1; }  /* everything is on */
u32 ce_ReleasePowerRequirement(u32 h) { (void)h; return 0; }
u32 ce_GetCommandLineW(void) { return (u32)(uintptr_t)command_line; }

u32 ce_TlsCall(u32 op, u32 slot) {             /* 0: allocate, 1: free */
    if (op == 0) {
        for (u32 i = 4; i < 64; i++) if (!(tls_used >> i & 1)) { tls_used |= 1ull << i; ce_threads_clear_slot(i); return i; }
        return ~0u;
    }
    if (slot < 4 || slot >= 64) return 0;
    tls_used &= ~(1ull << slot);
    return 1;
}
u32 ce_TlsGetValue(u32 slot) {                  /* 0 may be a value: the error tells. With any other one the last error stays: errno may be read through here */
    const u32 v = slot < 64 ? ce_data->tls[slot] : 0;
    if (!v) ce_last_error = slot < 64 ? 0 : ERROR_INVALID_PARAMETER;
    return v;
}
u32 ce_TlsSetValue(u32 slot, u32 v) { if (slot >= 64) return 0; ce_data->tls[slot] = v; return 1; }
u32 ce_RegisterHotKey(u32 h, u32 id, u32 with, u32 vk) { (void)h; (void)id; (void)with; (void)vk; return 1; }  /* a Pocket PC's buttons are not here */
u32 ce_UnregisterHotKey(u32 h, u32 id) { (void)h; (void)id; return 1; }
u32 ce_FlushInstructionCache(u32 process, u32 p, u32 n) { (void)process; (void)p; (void)n; xlat_flush(); return 1; }
void ce_CacheSync(u32 flags) { (void)flags; xlat_flush(); }     /* packers say "write back", others "instructions", and mean new code */
void ce_CacheRangeFlush(u32 p, u32 n, u32 flags) { (void)p; (void)n; (void)flags; xlat_flush(); }

/* ---- memory ---- */

u32 ce_malloc(u32 n) { return (u32)(uintptr_t)plat_alloc(n, 8); }
/* CE leaves alone what is no block, and programs rely on it: the player TCPMP frees a part of a structure */
static u32 size_of(u32 p) {                     /* ~0: none, and the error */
    u32 n = p ? plat_size(G(void, p)) : ~0u;
    if (n == ~0u) ce_last_error = ERROR_INVALID_PARAMETER;
    if (n == ~0u && p && told++ < 3) {
        char s[60];
        snprintf(s, sizeof s, "[ce] %lx is no block of the heap\n", (unsigned long)p);
        plat_debug(s);
    }
    return n;
}
void ce_free(u32 p) { if (p && size_of(p) != ~0u) plat_free(G(void, p)); }
u32 ce_calloc(u32 n, u32 size) {
    if (size && n > 0xffffffffu / size) return 0;
    void *p = plat_alloc(n * size, 8);
    if (p) ce_fill(p, 0, n * size);
    return (u32)(uintptr_t)p;
}
u32 ce_realloc(u32 p, u32 n) {
    if (!p) return ce_malloc(n);
    if (!n) { ce_free(p); return 0; }
    u32 have = size_of(p);
    if (have == ~0u) return 0;
    if (have >= n) {
        if (have - n >= 64) plat_shrink(G(void, p), n);         /* what is read from a socket is asked for in large blocks, and cut to what came */
        return p;
    }
    void *q = plat_alloc(n, 8);
    if (!q) return 0;
    ce_copy(q, G(void, p), have);
    ce_free(p);
    return (u32)(uintptr_t)q;
}
u32 ce_new(u32 n) { return ce_malloc(n); }
void ce_delete(u32 p) { ce_free(p); }
u32 ce_new_array(u32 n) { return ce_malloc(n); }
void ce_delete_array(u32 p) { ce_free(p); }
u32 ce__msize(u32 p) { return size_of(p); }
/* Pages are the heap's blocks: what is reserved is there at once, and stays so until it is released.
 * But a program may reserve much more than there is, 32 MB, only to have its pages in one row, and
 * take them from the start. It gets half of what is free, and gives half of the rest back when the heap is full. */
static u32 reserve_vast(u32 n) {
    u32 left, i = 0;
    plat_memory(&left);
    while (i < VAST && vast[i].at) i++;
    if (n <= left || i == VAST) return 0;
    for (n = left / 2 & ~0xffffu; n; n = n / 2 & ~0xffffu) {
        uint8_t *p = plat_alloc(n, PAGE);
        if (!p) continue;
        ce_fill(p, 0, n);
        vast[i].at = p; vast[i].n = n; vast[i].taken = 0;
        return (u32)(uintptr_t)p;
    }
    return 0;
}
bool ce_memory_short(u32 n) {
    for (u32 i = 0; i < VAST; i++) {
        const u32 *p = (const u32 *)(const void *)vast[i].at, free = p ? vast[i].n - vast[i].taken : 0;
        const u32 want = n + PAGE > free / 2 ? n + PAGE : free / 2, least = vast[i].taken + (want < free ? free - want : 0);
        u32 to = vast[i].n;
        if (!free) continue;
        while (to > least && !p[to / 4 - 1]) to -= 4;           /* written to without a word: the program has it */
        to = (to + PAGE - 1) & ~(PAGE - 1u);
        if (to >= vast[i].n || !plat_shrink(vast[i].at, to)) continue;
        vast[i].n = to;
        return true;
    }
    return false;
}
/* Is this page, somewhere after such a block, one of another block? */
static bool others(u32 page, u32 end) {
    for (u32 p = page; p >= end; p -= PAGE) {
        u32 n = plat_size((const void *)(uintptr_t)p);
        if (n != ~0u) return page - p < n;
    }
    return false;
}
u32 ce_VirtualAlloc(u32 at, u32 n, u32 how, u32 access) {
    enum { COMMIT = 0x1000, RESERVE = 0x2000 };
    (void)access;
    if (at) {
        u32 p = (u32)(uintptr_t)G(void, at), end = (p + n + PAGE - 1) & ~(PAGE - 1u);
        if (!(how & COMMIT)) return 0;
        for (u32 i = 0; i < VAST; i++) {
            u32 from = p - (u32)(uintptr_t)vast[i].at;
            if (!vast[i].at || p < (u32)(uintptr_t)vast[i].at || from >= 1u << 25) continue;
            if (from >= vast[i].n && others(p & ~(PAGE - 1u), (u32)(uintptr_t)vast[i].at + vast[i].n)) continue;
            if (from >= vast[i].n || end - p > vast[i].n - from) { ce_last_error = 8; return 0; }
            if (from + (end - p) > vast[i].taken) vast[i].taken = from + (end - p);
        }
        return at & ~(PAGE - 1u);
    }
    n = (n + PAGE - 1) & ~(PAGE - 1u);
    if (n && (how & (COMMIT | RESERVE)) == RESERVE && (at = reserve_vast(n)) != 0) return at;
    void *p = n && how & (COMMIT | RESERVE) ? plat_alloc(n, PAGE) : NULL;
    if (!p) { ce_last_error = 8; return 0; }    /* ERROR_NOT_ENOUGH_MEMORY */
    memset(p, 0, n);
    return (u32)(uintptr_t)p;
}
u32 ce_VirtualFree(u32 at, u32 n, u32 how) {
    (void)n;
    if (!(how & 0x8000)) return 1;              /* MEM_RELEASE */
    for (u32 i = 0; i < VAST; i++) if (at && vast[i].at == G(uint8_t, at)) vast[i].at = NULL;
    ce_free(at);
    return 1;
}
u32 ce_VirtualProtect(u32 at, u32 n, u32 access, u32 was) { (void)at; (void)n; (void)access; if (was) *G(u32, was) = 0x40; return 1; }  /* PAGE_EXECUTE_READWRITE */
u32 ce_VirtualQuery(u32 at, u32 to, u32 n) {
    if (n < 28) return 0;
    at = (u32)(uintptr_t)G(void, at) & ~4095u;
    const u32 i[7] = { at, at, 0x40, 4096, 0x1000, 0x40, 0x20000 };             /* MEM_COMMIT, MEM_PRIVATE */
    memcpy(G(void, to), i, sizeof i);
    return sizeof i;
}
u32 ce_IsBadReadPtr(u32 p, u32 n) { return n && !plat_readable((u32)(uintptr_t)G(void, p), n, false); }
u32 ce_IsBadWritePtr(u32 p, u32 n) { return n && !plat_readable((u32)(uintptr_t)G(void, p), n, true); }
/* In CE nothing lies right before or after a module: whoever looks for its first and last page stops there */
u32 ce_IsBadCodePtr(u32 p) {
    enum { PAGE = 4096 };
    return !ce_module_at(p) && (ce_module_at(p - PAGE) || ce_module_at(p + PAGE) || ce_IsBadReadPtr(p, 4));
}

enum { LMEM_ZEROINIT = 0x40, HEAP_ZERO_MEMORY = 8 };
u32 ce_LocalAlloc(u32 flags, u32 n) { return flags & LMEM_ZEROINIT ? ce_calloc(1, n) : ce_malloc(n); }
u32 ce_LocalFree(u32 p) { if (!p) return 0; if (size_of(p) == ~0u) return p; plat_free(G(void, p)); return 0; }
u32 ce_LocalSize(u32 p) { u32 n = size_of(p); return n == ~0u ? 0 : n; }
u32 ce_LocalReAlloc(u32 p, u32 n, u32 flags) {
    u32 have = ce_LocalSize(p), q = ce_realloc(p, n);
    if (q && flags & LMEM_ZEROINIT && n > have) ce_fill(G(char, q) + have, 0, n - have);
    return q;
}
u32 ce_GetProcessHeap(void) { return 0x100; }
u32 ce_HeapCreate(u32 options, u32 initial, u32 max) { (void)options; (void)initial; (void)max; return 0x100; }
u32 ce_HeapDestroy(u32 heap) { (void)heap; return 1; }
u32 ce_HeapAlloc(u32 heap, u32 flags, u32 n) { (void)heap; return flags & HEAP_ZERO_MEMORY ? ce_calloc(1, n) : ce_malloc(n); }
u32 ce_HeapReAlloc(u32 heap, u32 flags, u32 p, u32 n) { (void)heap; return ce_LocalReAlloc(p, n, flags & HEAP_ZERO_MEMORY ? LMEM_ZEROINIT : 0); }
u32 ce_HeapFree(u32 heap, u32 flags, u32 p) { (void)heap; (void)flags; return !ce_LocalFree(p); }
u32 ce_HeapSize(u32 heap, u32 flags, u32 p) { (void)heap; (void)flags; return size_of(p); }

u32 ce_memcpy(u32 d, u32 s, u32 n) { ce_copy(G(void, d), G(void, s), n); return d; }    /* CE's lets them overlap */
u32 ce_memmove(u32 d, u32 s, u32 n) { ce_copy(G(void, d), G(void, s), n); return d; }
u32 ce_memset(u32 d, u32 c, u32 n) { ce_fill(G(void, d), c, n); return d; }
u32 ce_memchr(u32 s, u32 c, u32 n) { const char *h = G(const char, s), *p = memchr(h, (int)c, n); return p ? s + (u32)(p - h) : 0; }
int ce_memcmp(u32 a, u32 b, u32 n) { return memcmp(G(void, a), G(void, b), n); }

/* ---- strings: a result that points into an argument is relative to the argument ---- */

static u32 back(u32 guest, const void *host, const void *p) { return p ? guest + (u32)((uintptr_t)p - (uintptr_t)host) : 0; }

u32 ce_strlen(u32 s) { return strlen(G(char, s)); }
u32 ce_strcpy(u32 d, u32 s) { strcpy(G(char, d), G(char, s)); return d; }
u32 ce_strcat(u32 d, u32 s) { strcat(G(char, d), G(char, s)); return d; }
u32 ce_strncpy(u32 d, u32 s, u32 n) { strncpy(G(char, d), G(char, s), n); return d; }
u32 ce_strncat(u32 d, u32 s, u32 n) { strncat(G(char, d), G(char, s), n); return d; }
int ce_strcmp(u32 a, u32 b) { return strcmp(G(char, a), G(char, b)); }
int ce_strncmp(u32 a, u32 b, u32 n) { return strncmp(G(char, a), G(char, b), n); }
u32 ce_strchr(u32 s, u32 c) { char *h = G(char, s); return back(s, h, strchr(h, (int)c)); }
u32 ce_strstr(u32 s, u32 t) { char *h = G(char, s); return back(s, h, strstr(h, G(char, t))); }
u32 ce_strrchr(u32 s, u32 c) { char *h = G(char, s); return back(s, h, strrchr(h, (int)c)); }
u32 ce_tolower(u32 c) { return c - 'A' < 26 ? c + 32 : c; }
u32 ce_toupper(u32 c) { return c - 'a' < 26 ? c - 32 : c; }
u32 ce__isctype(u32 c, u32 mask) {                      /* ctype.h's bits */
    u32 m = c - 'A' < 26 ? 0x101 : c - 'a' < 26 ? 0x102 : c - '0' < 10 ? 4 : c == ' ' ? 0x48 : c - 9 < 5 ? 0x28 : c < 32 || c == 127 ? 0x20 : c < 127 ? 0x10 : 0;
    if (c - '0' < 10 || (c | 32) - 'a' < 6) m |= 0x80;
    return m & mask;
}
int ce_abs(int v) { return v < 0 ? -v : v; }

static int compare(u32 a, u32 b, u32 n) {
    for (const uint8_t *p = G(uint8_t, a), *q = G(uint8_t, b); n; n--, p++, q++) {
        int x = (int)ce_tolower(*p), y = (int)ce_tolower(*q);
        if (x != y || !x) return x - y;
    }
    return 0;
}
int ce__stricmp(u32 a, u32 b) { return compare(a, b, ~0u); }
int ce__strnicmp(u32 a, u32 b, u32 n) { return compare(a, b, n); }
u32 ce__strdup(u32 s) { u32 n = ce_strlen(s) + 1, d = ce_malloc(n); return d ? ce_memcpy(d, s, n) : 0; }
int ce__memicmp(u32 a, u32 b, u32 n) {
    const uint8_t *p = G(uint8_t, a), *q = G(uint8_t, b);
    for (; n; n--, p++, q++) { int d = (int)ce_tolower(*p) - (int)ce_tolower(*q); if (d) return d; }
    return 0;
}

static u32 wlower(u32 c) {
    if (c - 'A' < 26 || c - 0xc0 < 23 || c - 0xd8 < 7 || c - 0x410 < 32) return c + 32;
    return c - 0x400 < 16 ? c + 80 : c;
}
static u32 wupper(u32 c) {
    if (c - 'a' < 26 || c - 0xe0 < 23 || c - 0xf8 < 7 || c - 0x430 < 32) return c - 32;
    return c - 0x450 < 16 ? c - 80 : c;
}
static int wcompare(const WCHAR *a, const WCHAR *b, u32 n, bool fold) {
    for (; n; n--, a++, b++) {
        u32 x = fold ? wlower(*a) : *a, y = fold ? wlower(*b) : *b;
        if (x != y) return x < y ? -1 : 1;
        if (!x) break;
    }
    return 0;
}
int ce_wide_compare(const WCHAR *a, const WCHAR *b, u32 n) { return wcompare(a, b, n, true); }
u32 ce_wcslen(u32 s) { return wlen(G(WCHAR, s)); }
u32 ce_wcscpy(u32 d, u32 s) { WCHAR *p = G(WCHAR, d); const WCHAR *q = G(WCHAR, s); while ((*p++ = *q++)) { } return d; }
u32 ce_wcscat(u32 d, u32 s) { ce_wcscpy(d + wlen(G(WCHAR, d)) * 2, s); return d; }
u32 ce_wcsncat(u32 d, u32 s, u32 n) {
    WCHAR *p = G(WCHAR, d); const WCHAR *q = G(WCHAR, s);
    for (p += wlen(p); n && *q; n--) *p++ = *q++;
    *p = 0;
    return d;
}
u32 ce__wcsdup(u32 s) { u32 n = (ce_wcslen(s) + 1) * 2, d = ce_malloc(n); return d ? ce_memcpy(d, s, n) : 0; }
u32 ce_wcsncpy(u32 d, u32 s, u32 n) {
    WCHAR *p = G(WCHAR, d); const WCHAR *q = G(WCHAR, s);
    for (; n && *q; n--) *p++ = *q++;
    while (n--) *p++ = 0;
    return d;
}
int ce_wcscmp(u32 a, u32 b) { return wcompare(G(WCHAR, a), G(WCHAR, b), ~0u, false); }
int ce_wcsncmp(u32 a, u32 b, u32 n) { return wcompare(G(WCHAR, a), G(WCHAR, b), n, false); }
int ce__wcsicmp(u32 a, u32 b) { return wcompare(G(WCHAR, a), G(WCHAR, b), ~0u, true); }
int ce__wcsnicmp(u32 a, u32 b, u32 n) { return wcompare(G(WCHAR, a), G(WCHAR, b), n, true); }
int ce_lstrcmpiW(u32 a, u32 b) { return ce__wcsicmp(a, b); }
u32 ce_wcschr(u32 s, u32 c) { const WCHAR *p = G(WCHAR, s); for (;; p++, s += 2) { if (*p == (WCHAR)c) return s; if (!*p) return 0; } }
u32 ce_wcsrchr(u32 s, u32 c) { u32 r = 0; for (const WCHAR *p = G(WCHAR, s);; p++, s += 2) { if (*p == (WCHAR)c) r = s; if (!*p) return r; } }
u32 ce_wcsstr(u32 s, u32 t) {
    const WCHAR *p = G(WCHAR, s), *q = G(WCHAR, t);
    u32 n = wlen(q);
    for (;; p++, s += 2) { if (!wcompare(p, q, n, false)) return s; if (!*p) return 0; }
}
u32 ce_CharLowerW(u32 s) { if (!(s >> 16)) return wlower(s); for (WCHAR *p = G(WCHAR, s); *p; p++) *p = (WCHAR)wlower(*p); return s; }
u32 ce__wcslwr(u32 s) { return ce_CharLowerW(s); }
u32 ce_CharUpperW(u32 s) { if (!(s >> 16)) return wupper(s); for (WCHAR *p = G(WCHAR, s); *p; p++) *p = (WCHAR)wupper(*p); return s; }

u32 ce_CharLowerBuffW(u32 s, u32 n) { for (u32 i = 0; i < n; i++) G(WCHAR, s)[i] = (WCHAR)wlower(G(WCHAR, s)[i]); return n; }
u32 ce_CharUpperBuffW(u32 s, u32 n) { for (u32 i = 0; i < n; i++) G(WCHAR, s)[i] = (WCHAR)wupper(G(WCHAR, s)[i]); return n; }
u32 ce__wcsupr(u32 s) { return ce_CharUpperW(s); }
u32 ce__strupr(u32 s) { for (char *p = G(char, s); *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32; return s; }

/* UTF-8 at s, n bytes: how many UTF-16 units it is; the first `cap` of them are stored. A byte that is
 * no UTF-8 is taken as Latin-1. */
static u32 widen(WCHAR *to, u32 cap, const uint8_t *s, u32 n) {
    u32 k = 0;
    for (u32 i = 0; i < n;) {
        u32 c = s[i++], more = c >= 0xf0 && c < 0xf5 ? 3 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xc2 && c < 0xe0 ? 1 : 0, v = c & (0x3f >> more), j = 0;
        for (; j < more && i + j < n && s[i + j] >> 6 == 2; j++) v = v << 6 | (s[i + j] & 63);
        if (more && j == more) { i += more; c = v; }
        if (c >> 16) { if (k < cap) to[k] = (WCHAR)(0xd7c0 + (c >> 10)); k++; c = 0xdc00 | (c & 0x3ff); }
        if (k < cap) to[k] = (WCHAR)c;
        k++;
    }
    return k;
}
static u32 narrow(uint8_t *to, u32 cap, const WCHAR *s, u32 n) {
    u32 k = 0;
    for (u32 i = 0; i < n; i++) {
        u32 c = s[i], bytes;
        if (c >> 10 == 0x36 && i + 1 < n && s[i + 1] >> 10 == 0x37) c = 0x10000 + ((c & 0x3ff) << 10) + (s[++i] & 0x3ff);
        bytes = c < 0x80 ? 1 : c < 0x800 ? 2 : c >> 16 ? 4 : 3;
        if (k + bytes <= cap) {
            if (bytes == 1) to[k] = (uint8_t)c;
            else for (u32 j = 0; j < bytes; j++) to[k + j] = (uint8_t)(j ? 0x80 | (c >> 6 * (bytes - 1 - j) & 63) : (0xf00 >> bytes & 0xff) | c >> 6 * (bytes - 1));
        }
        k += bytes;
    }
    return k;
}
u32 ce_to_utf8(char *to, u32 cap, const WCHAR *s) {
    u32 n = narrow((uint8_t *)to, cap - 1, s, wlen(s));
    to[n < cap ? n : 0] = 0;
    return n < cap ? n : ~0u;
}
u32 ce_to_utf16(WCHAR *to, u32 cap, const char *s) {
    u32 n = widen(to, cap - 1, (const uint8_t *)s, strlen(s));
    to[n < cap ? n : cap - 1] = 0;
    return n < cap ? n : ~0u;
}

/* UTF-8, else Latin-1: the other code pages' tables come with the fonts (WINN has them). */
enum { CP_UTF8 = 65001 };
u32 ce_GetACP(void) { return 1252; }
u32 ce_GetOEMCP(void) { return 437; }
u32 ce_IsDBCSLeadByte(u32 c) { (void)c; return 0; }
u32 ce_IsDBCSLeadByteEx(u32 cp, u32 c) { (void)cp; (void)c; return 0; }
static u32 converted(u32 n, u32 cap) { if (!cap || n <= cap) return n; ce_last_error = ERROR_INSUFFICIENT_BUFFER; return 0; }
u32 ce_MultiByteToWideChar(u32 cp, u32 flags, u32 s, int n, u32 to, int cap) {
    const uint8_t *p = G(uint8_t, s);
    WCHAR *q = G(WCHAR, to);
    (void)flags;
    if (n < 0) n = (int)strlen((const char *)p) + 1;
    if (cp == CP_UTF8) return converted(widen(q, (u32)cap, p, (u32)n), (u32)cap);
    for (int i = 0; i < n && i < cap; i++) q[i] = p[i];
    return converted((u32)n, (u32)cap);
}
u32 ce_WideCharToMultiByte(u32 cp, u32 flags, u32 s, int n, u32 to, int cap, u32 def, u32 used) {
    const WCHAR *p = G(WCHAR, s);
    uint8_t *q = G(uint8_t, to);
    (void)flags; (void)def;
    if (n < 0) n = (int)wlen(p) + 1;
    if (cp == CP_UTF8) return converted(narrow(q, (u32)cap, p, (u32)n), (u32)cap);
    if (used) *G(u32, used) = 0;
    for (int i = 0; i < n && i < cap; i++) { q[i] = p[i] < 256 ? (uint8_t)p[i] : '?'; if (used && p[i] > 255) *G(u32, used) = 1; }
    return converted((u32)n, (u32)cap);
}
u32 ce_mbstowcs(u32 to, u32 s, u32 n) {
    const uint8_t *p = G(uint8_t, s);
    u32 i = 0;
    for (; (!to || i < n) && p[i]; i++) if (to) G(WCHAR, to)[i] = p[i];
    if (to && i < n) G(WCHAR, to)[i] = 0;
    return i;
}
u32 ce_wcstombs(u32 to, u32 s, u32 n) {
    const WCHAR *p = G(WCHAR, s);
    u32 i = 0;
    for (; (!to || i < n) && p[i]; i++) if (to) G(uint8_t, to)[i] = p[i] < 256 ? (uint8_t)p[i] : '?';
    if (to && i < n) G(uint8_t, to)[i] = 0;
    return i;
}

/* ---- words and numbers, for both character sizes ---- */

static u32 char_at(u32 s, u32 i, bool wide) { return wide ? G(WCHAR, s)[i] : G(uint8_t, s)[i]; }
/* How many characters at s are (or are not) among those of `set` */
static u32 span(u32 s, u32 set, bool among, bool wide) {
    u32 n = 0;
    for (u32 c; (c = char_at(s, n, wide)); n++) {
        u32 i = 0, k;
        while ((k = char_at(set, i, wide)) && k != c) i++;
        if ((k != 0) != among) break;
    }
    return n;
}
u32 ce_strspn(u32 s, u32 set) { return span(s, set, true, false); }
u32 ce_strcspn(u32 s, u32 set) { return span(s, set, false, false); }
u32 ce_wcsspn(u32 s, u32 set) { return span(s, set, true, true); }
u32 ce_wcscspn(u32 s, u32 set) { return span(s, set, false, true); }
u32 ce_strpbrk(u32 s, u32 set) { s += span(s, set, false, false); return char_at(s, 0, false) ? s : 0; }
u32 ce_wcspbrk(u32 s, u32 set) { s += span(s, set, false, true) * 2; return char_at(s, 0, true) ? s : 0; }
static u32 token(u32 s, u32 set, u32 *rest, bool wide) {
    if (!s) s = *rest;
    if (!s) return 0;
    s += span(s, set, true, wide) << wide;
    if (!char_at(s, 0, wide)) { *rest = 0; return 0; }
    u32 end = s + (span(s, set, false, wide) << wide);
    *rest = 0;
    if (char_at(end, 0, wide)) {
        if (wide) *G(WCHAR, end) = 0; else *G(char, end) = 0;
        *rest = end + 1 + wide;
    }
    return s;
}
u32 ce_strtok(u32 s, u32 set) { static u32 rest; return token(s, set, &rest, false); }
u32 ce_wcstok(u32 s, u32 set) { static u32 rest; return token(s, set, &rest, true); }

static u32 number(u32 s, u32 end, u32 base, bool sign, bool wide) {
    u32 i = 0, c, digits = 0;
    uint64_t v = 0;
    while ((c = char_at(s, i, wide)) == ' ' || (c >= 9 && c <= 13)) i++;
    bool minus = c == '-';
    if (c == '-' || c == '+') i++;
    if ((!base || base == 16) && char_at(s, i, wide) == '0' && (char_at(s, i + 1, wide) | 32) == 'x') { i += 2; base = 16; }
    if (!base) base = char_at(s, i, wide) == '0' ? 8 : 10;
    for (;; i++, digits++) {
        c = char_at(s, i, wide);
        c = c - '0' < 10 ? c - '0' : (c | 32) - 'a' < 26 ? (c | 32) - 'a' + 10 : 99;
        if (c >= base) break;
        if (v >> 32 == 0) v = v * base + c;
    }
    if (end) *G(u32, end) = digits ? s + (i << wide) : s;
    if (sign && v > 0x7fffffffu + minus) return 0x7fffffffu + minus;
    if (v >> 32) return ~0u;
    return minus ? -(u32)v : (u32)v;
}
u32 ce_strtol(u32 s, u32 end, u32 base) { return number(s, end, base, true, false); }
u32 ce_strtoul(u32 s, u32 end, u32 base) { return number(s, end, base, false, false); }
u32 ce_wcstol(u32 s, u32 end, u32 base) { return number(s, end, base, true, true); }
u32 ce_wcstoul(u32 s, u32 end, u32 base) { return number(s, end, base, false, true); }
u32 ce_atoi(u32 s) { return number(s, 0, 10, true, false); }
u32 ce_atol(u32 s) { return number(s, 0, 10, true, false); }
u32 ce__wtol(u32 s) { return number(s, 0, 10, true, true); }
static u32 digits(u32 v, u32 to, u32 base, bool sign, bool wide) {
    char b[33];
    u32 n = 0, k = 0;
    bool minus = sign && base == 10 && (int)v < 0;
    if (base - 2 > 34) base = 10;
    if (minus) v = -v;
    do b[n++] = "0123456789abcdefghijklmnopqrstuvwxyz"[v % base]; while (v /= base);
    if (minus) b[n++] = '-';
    while (n) { char c = b[--n]; if (wide) G(WCHAR, to)[k++] = (WCHAR)c; else G(char, to)[k++] = c; }
    if (wide) G(WCHAR, to)[k] = 0; else G(char, to)[k] = 0;
    return to;
}
u32 ce__itoa(u32 v, u32 to, u32 base) { return digits(v, to, base, true, false); }
u32 ce__itow(u32 v, u32 to, u32 base) { return digits(v, to, base, true, true); }
u32 ce__ltoa(u32 v, u32 to, u32 base) { return digits(v, to, base, true, false); }
u32 ce__ltow(u32 v, u32 to, u32 base) { return digits(v, to, base, true, true); }
u32 ce__ultoa(u32 v, u32 to, u32 base) { return digits(v, to, base, false, false); }
u32 ce__ultow(u32 v, u32 to, u32 base) { return digits(v, to, base, false, true); }

/* ---- printf ---- */

/* The stack here is the program's, and Microsoft's convention keeps it a multiple of 4 only. Our
 * compiler's va_arg() of a double or a 64-bit integer counts on 8. */
static u32 __attribute__((naked, noinline)) aligned(void *a, const void *b, int c, u32 (*fn)(void *, const void *, int)) {
    (void)a; (void)b; (void)c; (void)fn;
    __asm__("push {r4, lr}\n\tmov r4, sp\n\tbic ip, r4, #7\n\tmov sp, ip\n\tblx r3\n\tmov sp, r4\n\tpop {r4, pc}");
}
typedef struct { char out[80]; char spec[8]; } real_t;
#ifdef CE_SNPRINTF                              /* the C library's: the Pico SDK's own stops after 9 digits */
int CE_SNPRINTF(char *to, size_t n, const char *fmt, ...);
#else
#define CE_SNPRINTF snprintf
#endif
static u32 real_text(void *r, const void *v, int prec) {
    real_t *t = r;
    double d;
    memcpy(&d, v, sizeof d);
    return (u32)CE_SNPRINTF(t->out, sizeof t->out, t->spec, prec, d);
}

int ce_format(void *to, u32 cap, bool to_wide, const void *fmt, bool fmt_wide, const u32 *a) {
    u32 n = 0;
#define PUT(c) do { u32 c_ = (c); if (n < cap) { if (to_wide) ((WCHAR *)to)[n] = (WCHAR)c_; else ((char *)to)[n] = (char)c_; } n++; } while (0)
#define FMT(i) (fmt_wide ? ((const WCHAR *)fmt)[i] : ((const uint8_t *)fmt)[i])
    for (u32 f = 0, c; (c = FMT(f)); f++) {
        if (c != '%') { PUT(c); continue; }
        bool left = false, plus = false, space = false, zero = false, alt = false, quad = false;
        int width = 0, prec = -1, size = 0;             /* size: 1 h, 2 l or w */
        for (f++;; f++) {
            c = FMT(f);
            if (c == '-') left = true; else if (c == '+') plus = true; else if (c == ' ') space = true;
            else if (c == '0') zero = true; else if (c == '#') alt = true; else break;
        }
        if (c == '*') { width = (int)*a++; if (width < 0) { left = true; width = -width; } c = FMT(++f); }
        else for (; c - '0' < 10; c = FMT(++f)) width = width * 10 + (int)(c - '0');
        if (c == '.') {
            c = FMT(++f); prec = 0;
            if (c == '*') { prec = (int)*a++; c = FMT(++f); }
            else for (; c - '0' < 10; c = FMT(++f)) prec = prec * 10 + (int)(c - '0');
        }
        for (;; c = FMT(++f)) {
            if (c == 'h') size = 1;
            else if (c == 'l') { if (size == 2) quad = true; size = 2; }
            else if (c == 'w') size = 2;
            else if (c == 'I' && FMT(f + 1) == '6' && FMT(f + 2) == '4') { quad = true; f += 2; }
            else break;
        }
        real_t real;
        char *b = real.out;
        const char *s = b;
        const WCHAR *w = NULL;
        u32 len = 0;
        char sign = 0, base_mark = 0;
        switch (c) {
        case 0: goto end;
        case 'c': case 'C': {
            WCHAR one = (WCHAR)*a++;
            bool wide = size ? size == 2 : fmt_wide == (c == 'c');
            u32 ch = wide ? one : one & 0xff;
            for (; !left && width > 1; width--) PUT(' ');
            PUT(ch);
            for (; width > 1; width--) PUT(' ');
            continue;
        }
        case 's': case 'S': {
            u32 p = *a++;
            bool wide = size ? size == 2 : fmt_wide == (c == 's');
            static const char null[] = "(null)";
            if (!p) s = null; else if (wide) w = G(WCHAR, p); else s = G(char, p);
            while ((prec < 0 || len < (u32)prec) && (w ? w[len] : (uint8_t)s[len])) len++;
            zero = false;
            break;
        }
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'p': {
            uint64_t v = *a++;
            u32 base = c == 'o' ? 8 : c == 'x' || c == 'X' || c == 'p' ? 16 : 10;
            if (quad) v |= (uint64_t)*a++ << 32;
            else if (size == 1) v = c == 'd' || c == 'i' ? (uint64_t)(int16_t)v : (uint16_t)v;
            else if (c == 'd' || c == 'i') v = (uint64_t)(int32_t)v;
            if (c == 'd' || c == 'i') { if ((int64_t)v < 0) { sign = '-'; v = -v; } else sign = plus ? '+' : space ? ' ' : 0; }
            if (c == 'p') { c = 'X'; prec = 8; }
            if (alt && base == 16 && v) base_mark = (char)c;
            char *e = b + sizeof real.out;
            s = e;
            if (prec > 40) prec = 40;
            for (int k = 0; v || k < (prec < 0 ? 1 : prec); k++) {
                *(char *)(uintptr_t)--s = (c == 'X' ? "0123456789ABCDEF" : "0123456789abcdef")[v % base];
                v /= base;
            }
            len = (u32)(e - s);
            if (prec >= 0) zero = false;
            break;
        }
        case 'f': case 'e': case 'g': case 'E': case 'G': {
            union { u32 w[2]; double d; } v;
            v.w[0] = *a++; v.w[1] = *a++;               /* two words, wherever they are */
            memcpy(real.spec, "%.*f", 5);
            real.spec[3] = (char)c;
            if (v.d < 0) { sign = '-'; v.d = -v.d; } else sign = plus ? '+' : space ? ' ' : 0;
            if (prec > 40) prec = 40;
            if (c == 'f' && v.d >= 1e28) real.spec[3] = 'e';
            len = aligned(&real, &v, prec < 0 ? 6 : prec, real_text);
            break;
        }
        default: PUT(c); continue;                      /* %% and what nobody knows */
        }
        int pad = width - (int)len - (sign ? 1 : 0) - (base_mark ? 2 : 0);
        if (!left && !zero) for (; pad > 0; pad--) PUT(' ');
        if (sign) PUT(sign);
        if (base_mark) { PUT('0'); PUT(base_mark); }
        if (!left) for (; pad > 0; pad--) PUT('0');
        for (u32 i = 0; i < len; i++) PUT(w ? w[i] : (uint8_t)s[i]);
        for (; pad > 0; pad--) PUT(' ');
    }
end:
    if (cap) { u32 e = n < cap ? n : cap - 1; if (to_wide) ((WCHAR *)to)[e] = 0; else ((char *)to)[e] = 0; }
    return (int)n;
#undef PUT
#undef FMT
}

static void debug_wide(const WCHAR *s) {
    char b[128];
    WCHAR part[41];
    for (u32 n; *s; s += n) {
        for (n = 0; n < 40 && s[n]; n++) part[n] = s[n];
        part[n] = 0;
        ce_to_utf8(b, sizeof b, part);
        plat_debug(b);
    }
}

void ce_OutputDebugStringW(u32 s) { debug_wide(G(WCHAR, s)); }
void ce_NKDbgPrintfW(u32 fmt, ...) {
    WCHAR b[256];
    va_list ap;
    va_start(ap, fmt);
    ce_format(b, 256, true, G(WCHAR, fmt), true, ce_raw(ap));
    va_end(ap);
    debug_wide(b);
}
int ce_wsprintfW(u32 to, u32 fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = ce_format(G(WCHAR, to), 1024, true, G(WCHAR, fmt), true, ce_raw(ap));
    va_end(ap);
    return n;
}
int ce_wvsprintfW(u32 to, u32 fmt, u32 args) { return ce_format(G(WCHAR, to), 1024, true, G(WCHAR, fmt), true, G(u32, args)); }
int ce_swprintf(u32 to, u32 fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = ce_format(G(WCHAR, to), 0x7fffffff, true, G(WCHAR, fmt), true, ce_raw(ap));
    va_end(ap);
    return n;
}
int ce__snwprintf(u32 to, u32 cap, u32 fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = ce_format(G(WCHAR, to), cap, true, G(WCHAR, fmt), true, ce_raw(ap));
    va_end(ap);
    return n < (int)cap ? n : -1;
}
int ce__vsnwprintf(u32 to, u32 cap, u32 fmt, u32 args) {
    int n = ce_format(G(WCHAR, to), cap, true, G(WCHAR, fmt), true, G(u32, args));
    return n < (int)cap ? n : -1;
}
int ce_vswprintf(u32 to, u32 fmt, u32 args) { return ce__vsnwprintf(to, 0x7fffffff, fmt, args); }
int ce_sprintf(u32 to, u32 fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = ce_format(G(char, to), 0x7fffffff, false, G(char, fmt), false, ce_raw(ap));
    va_end(ap);
    return n;
}

/* ---- time, numbers ---- */

u32 ce_GetTickCount(void) { return plat_ticks(); }

/* ---- the system ---- */

u32 ce_GetVersionExW(u32 to) {
    u32 *p = G(u32, to);
    p[1] = 5; p[2] = 0; p[3] = 1400;            /* CE 5.0's release */
    p[4] = 3;                                   /* VER_PLATFORM_WIN32_CE */
    memset(p + 5, 0, 256);
    return 1;
}
void ce_GetSystemInfo(u32 to) {
    static const u32 pxa255[9] = { 5, 4096, 0x10000, 0x7fffffff, 1, 1, 2577, 65536, 0x2d064 };  /* ARM; PROCESSOR_STRONGARM; level 4 | the revision */
    memcpy(G(void, to), pxa255, sizeof pxa255);
}
void ce_GlobalMemoryStatus(u32 to) {
    u32 *p = G(u32, to), left, all = plat_memory(&left);
    p[0] = 32;
    p[1] = 100 - left / 1024 * 100 / (all / 1024 + 1);
    p[2] = all; p[3] = left;
    p[4] = p[5] = 0;                            /* no page file */
    p[6] = all; p[7] = left;
}
static u32 noise(void) {
    static u32 x = 0x2545f491;
    x ^= plat_ticks();
    if (!x) x = 1;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return x;
}
u32 ce_Random(void) { return noise(); }
uint64_t ce_CeGetRandomSeed(void) { u32 lo = noise(); return lo | (uint64_t)noise() << 32; }

/* The C library's own qsort would need our callback to know the guest's: a heap sort, no recursion */
void ce_qsort(u32 base, u32 n, u32 size, u32 cmp) {
#define LESS(i, j) ((int)(u32)xlat_call(base + (i) * size, base + (j) * size, 0, 0, cmp) < 0)
    for (u32 start = n / 2, end = n; end > 1;) {
        if (start) start--;
        else { end--; char *x = G(char, base), *y = G(char, base + end * size); for (u32 i = 0; i < size; i++) { char t = x[i]; x[i] = y[i]; y[i] = t; } }
        for (u32 root = start, kid; (kid = root * 2 + 1) < end; root = kid) {
            if (kid + 1 < end && LESS(kid, kid + 1)) kid++;
            if (!LESS(root, kid)) break;
            char *x = G(char, base + root * size), *y = G(char, base + kid * size);
            for (u32 i = 0; i < size; i++) { char t = x[i]; x[i] = y[i]; y[i] = t; }
        }
    }
#undef LESS
}
static u32 seed = 1;
void ce_srand(u32 s) { seed = s; }
u32 ce_rand(void) { seed = seed * 214013 + 2531011; return seed >> 16 & 0x7fff; }

/* The compiler's helpers. Division: the divisor comes first, the remainder goes to r1. These two are plain
 * ones (xlat_plain_hook): what ce_raise() wants to know they have to write down themselves */
__asm__(
    ".syntax unified\n"
    ".section .text.ce___rt_div, \"ax\", %progbits\n"
    ".balign 4\n .thumb_func\n .global ce___rt_sdiv\n .type ce___rt_sdiv, %function\n ce___rt_sdiv:\n"
    " cbz r0, 1f\n"
    " sdiv r2, r1, r0\n"
    " mls r1, r2, r0, r1\n"
    " mov r0, r2\n"
    " bx lr\n"
    ".thumb_func\n .global ce___rt_udiv\n .type ce___rt_udiv, %function\n ce___rt_udiv:\n"
    " cbz r0, 1f\n"
    " udiv r2, r1, r0\n"
    " mls r1, r2, r0, r1\n"
    " mov r0, r2\n"
    " bx lr\n"
    "1: mov r0, sp\n"
    " vmov s23, r0\n"
    " vmov d12, r4, r5\n"
    " vmov d13, r6, r7\n"
    " vmov d14, r8, r9\n"
    " vmov d15, r10, r11\n"
    " ldr r0, =0xc0000094\n"
    " b ce_raise\n"
    " .ltorg\n"
    ".previous\n");
int64_t ce___ll_div(int64_t n, int64_t d) { if (!d) ce_raise((u32)CE_DIVISION_BY_ZERO); return d == -1 ? (int64_t)(0 - (uint64_t)n) : n / d; }      /* here it comes second */
int64_t ce___ll_rem(int64_t n, int64_t d) { if (!d) ce_raise((u32)CE_DIVISION_BY_ZERO); return d == -1 ? 0 : n % d; }
int64_t ce___ll_rshift(int64_t v, u32 n) { return v >> (n < 64 ? n : 63); }
uint64_t ce___u_ll_div(uint64_t n, uint64_t d) { if (!d) ce_raise((u32)CE_DIVISION_BY_ZERO); return n / d; }
uint64_t ce___u_ll_rem(uint64_t n, uint64_t d) { if (!d) ce_raise((u32)CE_DIVISION_BY_ZERO); return n % d; }
uint64_t ce___u_ll_rshift(uint64_t v, u32 n) { return n < 64 ? v >> n : 0; }

/* setjmp(), longjmp(): in native code r4-r11 and sp are the program's, s22 is where it goes on
 * (xlat_rt.S). The native functions between the two are left as they stand. */
static uint32_t *__attribute__((used)) jump_buffer(u32 p) { return G(uint32_t, p); }
__asm__(
    ".syntax unified\n"
    ".section .text.ce_setjmp, \"ax\", %progbits\n"
    ".balign 4\n .thumb_func\n .global ce_setjmp\n .type ce_setjmp, %function\n ce_setjmp:\n"
    " push {r3, lr}\n"
    " bl jump_buffer\n"
    " pop {r3, lr}\n"
    " stmia r0!, {r4-r11}\n"
    " vmov r1, s22\n"
    " mov r2, sp\n"
    " stmia r0!, {r1, r2}\n"
    " movs r0, #0\n"
    " bx lr\n"
    ".balign 4\n .thumb_func\n .global ce_longjmp\n .type ce_longjmp, %function\n ce_longjmp:\n"
    " mov r4, r1\n"
    " bl jump_buffer\n"
    " movs r1, r4\n"
    " it eq\n"
    " moveq r1, #1\n"
    " ldmia r0!, {r4-r11}\n"
    " ldmia r0!, {r2, r3}\n"
    " mov sp, r3\n"
    " vmov s22, r2\n"
    " mov r0, r1\n"
    " ldr r2, =xlat_native_done\n"
    " bx r2\n"
    " .ltorg\n"
    ".previous\n");

/* Programs have no FPU, we do: a call that costs hundreds of cycles on an XScale is one VMUL. */
typedef union { u32 u; float f; } f32_t;
typedef union { uint64_t u; u32 w[2]; double d; } f64_t;
static inline u32 of_f(float f) { return (f32_t){ .f = f }.u; }
static inline uint64_t of_d(double d) { return (f64_t){ .d = d }.u; }
u32 ce___adds(f32_t a, f32_t b) { return of_f(a.f + b.f); }
u32 ce___subs(f32_t a, f32_t b) { return of_f(a.f - b.f); }
u32 ce___muls(f32_t a, f32_t b) { return of_f(a.f * b.f); }
u32 ce___divs(f32_t a, f32_t b) { return of_f(a.f / b.f); }
u32 ce___negs(u32 a) { return a ^ 0x80000000u; }
uint64_t ce___addd(f64_t a, f64_t b) { return of_d(a.d + b.d); }
uint64_t ce___subd(f64_t a, f64_t b) { return of_d(a.d - b.d); }
uint64_t ce___muld(f64_t a, f64_t b) { return of_d(a.d * b.d); }
uint64_t ce___divd(f64_t a, f64_t b) { return of_d(a.d / b.d); }
uint64_t ce___negd(f64_t a) { a.w[1] ^= 0x80000000u; return a.u; }
#define COMPARE(name, op) u32 ce___##name##s(f32_t a, f32_t b) { return a.f op b.f; } u32 ce___##name##d(f64_t a, f64_t b) { return a.d op b.d; }
COMPARE(eq, ==) COMPARE(ne, !=) COMPARE(lt, <) COMPARE(le, <=) COMPARE(gt, >) COMPARE(ge, >=)
u32 ce___itos(int v) { return of_f((float)v); }
u32 ce___utos(u32 v) { return of_f((float)v); }
u32 ce___i64tos(int64_t v) { return of_f((float)v); }
u32 ce___u64tos(uint64_t v) { return of_f((float)v); }
uint64_t ce___itod(int v) { return of_d(v); }
uint64_t ce___utod(u32 v) { return of_d(v); }
uint64_t ce___i64tod(int64_t v) { return of_d((double)v); }
uint64_t ce___u64tod(uint64_t v) { return of_d((double)v); }
int ce___stoi(f32_t a) { return (int)a.f; }
u32 ce___stou(f32_t a) { return a.f < 0 ? (u32)(int)a.f : (u32)a.f; }
int64_t ce___stoi64(f32_t a) { return (int64_t)a.f; }
uint64_t ce___stou64(f32_t a) { return (uint64_t)a.f; }
uint64_t ce___stod(f32_t a) { return of_d((double)a.f); }
int ce___dtoi(f64_t a) { return (int)a.d; }
u32 ce___dtou(f64_t a) { return a.d < 0 ? (u32)(int)a.d : (u32)a.d; }
int64_t ce___dtoi64(f64_t a) { return (int64_t)a.d; }
uint64_t ce___dtou64(f64_t a) { return (uint64_t)a.d; }
u32 ce___dtos(f64_t a) { return of_f((float)a.d); }
#define MATH(f) uint64_t ce_##f(f64_t a) { return of_d(f(a.d)); }
MATH(sqrt) MATH(sin) MATH(cos) MATH(tan) MATH(asin) MATH(acos) MATH(atan) MATH(sinh) MATH(cosh) MATH(tanh)
MATH(exp) MATH(log) MATH(log10) MATH(floor) MATH(ceil) MATH(fabs)
uint64_t ce_pow(f64_t a, f64_t b) { return of_d(pow(a.d, b.d)); }
uint64_t ce__hypot(f64_t a, f64_t b) { return of_d(hypot(a.d, b.d)); }
uint64_t ce_atan2(f64_t a, f64_t b) { return of_d(atan2(a.d, b.d)); }
uint64_t ce_fmod(f64_t a, f64_t b) { return of_d(fmod(a.d, b.d)); }
uint64_t ce_ldexp(f64_t a, int n) { return of_d(ldexp(a.d, n)); }
uint64_t ce_frexp(f64_t a, u32 e) { return of_d(frexp(a.d, G(int, e))); }
uint64_t ce_modf(f64_t a, u32 whole) { double w; f64_t r = { .d = modf(a.d, &w) }, k = { .d = w }; memcpy(G(void, whole), &k, 8); return r.u; }
uint64_t ce_strtod(u32 s, u32 end) {
    char *h = G(char, s), *e;
    double d = strtod(h, &e);
    if (end) *G(u32, end) = back(s, h, e);
    return of_d(d);
}
uint64_t ce_atof(u32 s) { return ce_strtod(s, 0); }
uint64_t ce_wcstod(u32 s, u32 end) {
    char b[64];
    const WCHAR *p = G(const WCHAR, s);
    u32 n = 0, stop;
    for (; n < sizeof b - 1 && p[n] && p[n] < 0x80; n++) b[n] = (char)p[n];
    b[n] = 0;
    uint64_t r = ce_strtod((u32)(uintptr_t)b, (u32)(uintptr_t)&stop);
    if (end) *G(u32, end) = s + (stop - (u32)(uintptr_t)b) * 2;
    return r;
}
u32 ce__isnan(f64_t a) { return a.d != a.d; }
void ce__fpreset(void) { }
u32 ce__finite(f64_t a) { return (a.w[1] >> 20 & 0x7ff) != 0x7ff; }
u32 ce_sqrtf(f32_t a) { return of_f(sqrtf(a.f)); }
int64_t ce__atoi64(u32 s) {
    const char *p = G(const char, s);
    while (*p == ' ' || (*p >= 9 && *p <= 13)) p++;
    bool minus = *p == '-';
    uint64_t v = 0;
    if (*p == '-' || *p == '+') p++;
    for (; *p >= '0' && *p <= '9'; p++) v = v * 10 + (u32)(*p - '0');
    return (int64_t)(minus ? 0 - v : v);
}
void ce__purecall(void) { plat_debug("[ce] a pure virtual function was called\n"); xlat_exit(3); }
