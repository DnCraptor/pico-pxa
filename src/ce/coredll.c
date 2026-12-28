/*
 * pico-pxa: the part of COREDLL.dll that needs neither threads nor windows: memory, strings,
 * formatting, time, the process. A first set, for console programs and a C runtime's start.
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "ce.h"

typedef uint32_t u32;

/* ---- the process ---- */

/* What programs read at 0xFFFFC800: the pointer to the thread's TLS slots, then handles */
static struct { u32 *tls; u32 sys[32]; u32 rest[223]; } kdata;
static u32 tls[64], tls_used, last_error, stack_limit;
static ce_module_t exe;
static WCHAR exe_path[64], command_line[128];

enum { ERROR_INVALID_PARAMETER = 87, ERROR_INSUFFICIENT_BUFFER = 122, ERROR_MOD_NOT_FOUND = 126 };

static u32 wlen(const WCHAR *s) { u32 n = 0; while (s[n]) n++; return n; }
static void wcopy(WCHAR *to, const WCHAR *s, u32 cap) { u32 i = 0; while (s && s[i] && i + 1 < cap) { to[i] = s[i]; i++; } to[i] = 0; }

void ce_process_init(const ce_module_t *m, const WCHAR *path, const WCHAR *cmdline) {
    exe = *m;
    wcopy(exe_path, path, 64);
    wcopy(command_line, cmdline, 128);
    memset(tls, 0, sizeof tls);
    tls_used = 0xf;                             /* the first four are the system's */
    kdata.tls = tls;
    kdata.sys[1] = 0x42;                        /* SH_CURTHREAD, SH_CURPROC: the ids */
    kdata.sys[2] = 0x43;
    xlat_kdata = (u32)(uintptr_t)&kdata;
    xlat_kernel_hook = ce_kernel_call;
}

u32 ce_process_run(u32 lo, u32 hi, const WCHAR *cmdline, u32 show) {
    u32 args[4] = { exe.base, 0, (u32)(uintptr_t)cmdline, show };       /* WinMain's, and the entry's */
    stack_limit = lo;
    return (u32)xlat_run(exe.entry, hi, args);
}

void ce_ExitThread(u32 code) { xlat_exit(code); }
u32 ce_TerminateProcess(u32 process, u32 code) { (void)process; xlat_exit(code); }
u32 ce_GetLastError(void) { return last_error; }
void ce_SetLastError(u32 e) { last_error = e; }
u32 ce_GetModuleHandleW(u32 name) { return name ? (last_error = ERROR_MOD_NOT_FOUND, 0) : exe.base; }
u32 ce_GetModuleFileNameW(u32 module, u32 to, u32 cap) {
    if (module && module != exe.base) { last_error = ERROR_MOD_NOT_FOUND; return 0; }
    if (!cap) return 0;
    wcopy(G(WCHAR, to), exe_path, cap);
    return wlen(G(WCHAR, to));
}
u32 ce_GetCommandLineW(void) { return (u32)(uintptr_t)command_line; }

u32 ce_TlsCall(u32 op, u32 slot) {             /* 0: allocate, 1: free */
    if (op == 0) {
        for (u32 i = 4; i < 32; i++) if (!(tls_used >> i & 1)) { tls_used |= 1u << i; tls[i] = 0; return i; }
        return ~0u;
    }
    if (slot < 4 || slot >= 32) return 0;
    tls_used &= ~(1u << slot);
    return 1;
}
u32 ce_TlsGetValue(u32 slot) { last_error = slot < 64 ? 0 : ERROR_INVALID_PARAMETER; return slot < 64 ? tls[slot] : 0; }
u32 ce_TlsSetValue(u32 slot, u32 v) { if (slot >= 64) return 0; tls[slot] = v; return 1; }

/* One thread for now: a critical section only counts. With a scheduler: LDREX/STREX on it. */
typedef struct { u32 count, owner, event, needtrap, contentions; } critical_t;
void ce_InitializeCriticalSection(u32 cs) { memset(G(critical_t, cs), 0, sizeof(critical_t)); }
void ce_DeleteCriticalSection(u32 cs) { (void)cs; }
void ce_EnterCriticalSection(u32 cs) { critical_t *c = G(critical_t, cs); c->owner = kdata.sys[1]; c->count++; }
void ce_LeaveCriticalSection(u32 cs) { critical_t *c = G(critical_t, cs); if (c->count && !--c->count) c->owner = 0; }

/* ---- memory ---- */

u32 ce_malloc(u32 n) { return (u32)(uintptr_t)plat_alloc(n, 8); }
void ce_free(u32 p) { if (p) plat_free(G(void, p)); }
u32 ce_calloc(u32 n, u32 size) {
    if (size && n > 0xffffffffu / size) return 0;
    void *p = plat_alloc(n * size, 8);
    if (p) memset(p, 0, n * size);
    return (u32)(uintptr_t)p;
}
u32 ce_realloc(u32 p, u32 n) {
    if (!p) return ce_malloc(n);
    if (!n) { ce_free(p); return 0; }
    u32 have = plat_size(G(void, p));
    if (have >= n) return p;
    void *q = plat_alloc(n, 8);
    if (!q) return 0;
    memcpy(q, G(void, p), have);
    ce_free(p);
    return (u32)(uintptr_t)q;
}
u32 ce_new(u32 n) { return ce_malloc(n); }
void ce_delete(u32 p) { ce_free(p); }

enum { LMEM_ZEROINIT = 0x40, HEAP_ZERO_MEMORY = 8 };
u32 ce_LocalAlloc(u32 flags, u32 n) { return flags & LMEM_ZEROINIT ? ce_calloc(1, n) : ce_malloc(n); }
u32 ce_LocalFree(u32 p) { ce_free(p); return 0; }
u32 ce_LocalSize(u32 p) { return p ? plat_size(G(void, p)) : 0; }
u32 ce_LocalReAlloc(u32 p, u32 n, u32 flags) {
    u32 have = ce_LocalSize(p), q = ce_realloc(p, n);
    if (q && flags & LMEM_ZEROINIT && n > have) memset(G(char, q) + have, 0, n - have);
    return q;
}
u32 ce_GetProcessHeap(void) { return 0x100; }
u32 ce_HeapCreate(u32 options, u32 initial, u32 max) { (void)options; (void)initial; (void)max; return 0x100; }
u32 ce_HeapDestroy(u32 heap) { (void)heap; return 1; }
u32 ce_HeapAlloc(u32 heap, u32 flags, u32 n) { (void)heap; return flags & HEAP_ZERO_MEMORY ? ce_calloc(1, n) : ce_malloc(n); }
u32 ce_HeapReAlloc(u32 heap, u32 flags, u32 p, u32 n) { (void)heap; return ce_LocalReAlloc(p, n, flags & HEAP_ZERO_MEMORY ? LMEM_ZEROINIT : 0); }
u32 ce_HeapFree(u32 heap, u32 flags, u32 p) { (void)heap; (void)flags; ce_free(p); return 1; }
u32 ce_HeapSize(u32 heap, u32 flags, u32 p) { (void)heap; (void)flags; return ce_LocalSize(p); }

u32 ce_memcpy(u32 d, u32 s, u32 n) { memmove(G(void, d), G(void, s), n); return d; }    /* CE's lets them overlap */
u32 ce_memmove(u32 d, u32 s, u32 n) { memmove(G(void, d), G(void, s), n); return d; }
u32 ce_memset(u32 d, u32 c, u32 n) { memset(G(void, d), (int)c, n); return d; }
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
int ce_atoi(u32 s) { return atoi(G(char, s)); }
int ce_abs(int v) { return v < 0 ? -v : v; }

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
u32 ce_wcslen(u32 s) { return wlen(G(WCHAR, s)); }
u32 ce_wcscpy(u32 d, u32 s) { WCHAR *p = G(WCHAR, d); const WCHAR *q = G(WCHAR, s); while ((*p++ = *q++)) { } return d; }
u32 ce_wcscat(u32 d, u32 s) { ce_wcscpy(d + wlen(G(WCHAR, d)) * 2, s); return d; }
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
u32 ce_CharUpperW(u32 s) { if (!(s >> 16)) return wupper(s); for (WCHAR *p = G(WCHAR, s); *p; p++) *p = (WCHAR)wupper(*p); return s; }

/* Only Latin-1 one to one yet: the code page tables come with the fonts (WINN has them). */
u32 ce_MultiByteToWideChar(u32 cp, u32 flags, u32 s, int n, u32 to, int cap) {
    (void)cp; (void)flags;
    const uint8_t *p = G(uint8_t, s);
    if (n < 0) n = (int)strlen((const char *)p) + 1;
    if (!cap) return (u32)n;
    WCHAR *q = G(WCHAR, to);
    for (int i = 0; i < n; i++) { if (i >= cap) { last_error = ERROR_INSUFFICIENT_BUFFER; return 0; } q[i] = p[i]; }
    return (u32)n;
}
u32 ce_WideCharToMultiByte(u32 cp, u32 flags, u32 s, int n, u32 to, int cap, u32 def, u32 used) {
    (void)cp; (void)flags; (void)def; (void)used;
    const WCHAR *p = G(WCHAR, s);
    if (n < 0) n = (int)wlen(p) + 1;
    if (!cap) return (u32)n;
    uint8_t *q = G(uint8_t, to);
    for (int i = 0; i < n; i++) { if (i >= cap) { last_error = ERROR_INSUFFICIENT_BUFFER; return 0; } q[i] = p[i] < 256 ? (uint8_t)p[i] : '?'; }
    return (u32)n;
}

/* ---- printf ---- */

/* The stack here is the program's, and Microsoft's convention keeps it a multiple of 4 only. Our
 * compiler's va_arg() of a double or a 64-bit integer counts on 8. */
static u32 __attribute__((naked, noinline)) aligned(void *a, const void *b, int c, u32 (*fn)(void *, const void *, int)) {
    (void)a; (void)b; (void)c; (void)fn;
    __asm__("push {r4, lr}\n\tmov r4, sp\n\tbic ip, r4, #7\n\tmov sp, ip\n\tblx r3\n\tmov sp, r4\n\tpop {r4, pc}");
}
typedef struct { char out[48]; char spec[8]; } real_t;
static u32 real_text(void *r, const void *v, int prec) {
    real_t *t = r;
    double d;
    memcpy(&d, v, sizeof d);
    return (u32)snprintf(t->out, sizeof t->out, t->spec, prec, d);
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
            if (prec > 16) prec = 16;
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

/* The variable arguments as raw words: a variadic function stores r0-r3 next to the stack's. */
static inline const u32 *raw(va_list ap) { union { va_list v; const u32 *p; } u; u.v = ap; return u.p; }

static void debug_wide(const WCHAR *s) {
    char b[128];
    u32 n = 0;
    for (; *s; s++) {
        if (n > sizeof b - 4) { b[n] = 0; plat_debug(b); n = 0; }
        if (*s < 0x80) b[n++] = (char)*s;
        else if (*s < 0x800) { b[n++] = (char)(0xc0 | *s >> 6); b[n++] = (char)(0x80 | (*s & 63)); }
        else { b[n++] = (char)(0xe0 | *s >> 12); b[n++] = (char)(0x80 | (*s >> 6 & 63)); b[n++] = (char)(0x80 | (*s & 63)); }
    }
    b[n] = 0;
    plat_debug(b);
}

void ce_OutputDebugStringW(u32 s) { debug_wide(G(WCHAR, s)); }
void ce_NKDbgPrintfW(u32 fmt, ...) {
    WCHAR b[256];
    va_list ap;
    va_start(ap, fmt);
    ce_format(b, 256, true, G(WCHAR, fmt), true, raw(ap));
    va_end(ap);
    debug_wide(b);
}
int ce_wsprintfW(u32 to, u32 fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = ce_format(G(WCHAR, to), 1024, true, G(WCHAR, fmt), true, raw(ap));
    va_end(ap);
    return n;
}
int ce_wvsprintfW(u32 to, u32 fmt, u32 args) { return ce_format(G(WCHAR, to), 1024, true, G(WCHAR, fmt), true, G(u32, args)); }
int ce_swprintf(u32 to, u32 fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = ce_format(G(WCHAR, to), 0x7fffffff, true, G(WCHAR, fmt), true, raw(ap));
    va_end(ap);
    return n;
}
int ce__snwprintf(u32 to, u32 cap, u32 fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = ce_format(G(WCHAR, to), cap, true, G(WCHAR, fmt), true, raw(ap));
    va_end(ap);
    return n < (int)cap ? n : -1;
}
int ce_sprintf(u32 to, u32 fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = ce_format(G(char, to), 0x7fffffff, false, G(char, fmt), false, raw(ap));
    va_end(ap);
    return n;
}
u32 ce_MessageBoxW(u32 owner, u32 s, u32 title, u32 type) {     /* until there are windows */
    (void)owner; (void)type;
    if (title) debug_wide(G(WCHAR, title));
    plat_debug(": ");
    if (s) debug_wide(G(WCHAR, s));
    plat_debug("\n");
    return 1;
}

/* ---- time, numbers ---- */

u32 ce_GetTickCount(void) { return plat_ticks(); }
void ce_Sleep(u32 ms) { plat_sleep(ms); }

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

/* The compiler's helpers. Division: the divisor comes first, the remainder goes to r1. */
static inline uint64_t two(u32 lo, u32 hi) { return lo | (uint64_t)hi << 32; }
uint64_t ce___rt_sdiv(int d, int n) {
    if (!d) return 0;                                   /* CE: an exception */
    int q = d == -1 ? (int)-(u32)n : n / d;
    return two((u32)q, (u32)n - (u32)q * (u32)d);
}
uint64_t ce___rt_udiv(u32 d, u32 n) { return d ? two(n / d, n % d) : 0; }

/* Programs have no FPU, we do: a call that costs hundreds of cycles on an XScale is one VMUL. */
typedef union { u32 u; float f; } f32_t;
typedef union { uint64_t u; u32 w[2]; double d; } f64_t;
u32 ce___muls(f32_t a, f32_t b) { return (f32_t){ .f = a.f * b.f }.u; }
u32 ce___itos(int v) { return (f32_t){ .f = (float)v }.u; }
int ce___stoi(f32_t a) { return (int)a.f; }
uint64_t ce___stod(f32_t a) { return (f64_t){ .d = (double)a.f }.u; }
uint64_t ce___muld(f64_t a, f64_t b) { return (f64_t){ .d = a.d * b.d }.u; }
uint64_t ce___itod(int v) { return (f64_t){ .d = v }.u; }
u32 ce___dtos(f64_t a) { return (f32_t){ .f = (float)a.d }.u; }
int ce___dtoi(f64_t a) { return (int)a.d; }
uint64_t ce_sqrt(f64_t a) { return (f64_t){ .d = sqrt(a.d) }.u; }
uint64_t ce_sin(f64_t a) { return (f64_t){ .d = sin(a.d) }.u; }
