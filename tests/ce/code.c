/*
 * pico-pxa: what a player with its own code generator needs, found with TCPMP 0.72: code that is written anew at
 * the same place, the first and last page of a module, a free() of what is no block, WS2.dll and ole32.dll without
 * a network and without objects. Every line ends with "ok" if it is right; the exit code is the number of lines
 * that are not.
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR;
typedef unsigned int DWORD;
typedef void *HANDLE;

void NKDbgPrintfW(const WCHAR *, ...);
void *VirtualAlloc(void *, DWORD, DWORD, DWORD);
int VirtualFree(void *, DWORD, DWORD), VirtualProtect(void *, DWORD, DWORD, DWORD *);
int FlushInstructionCache(HANDLE, const void *, DWORD);
void CacheRangeFlush(void *, DWORD, DWORD);
int IsBadCodePtr(const void *), IsBadReadPtr(const void *, DWORD), IsBadWritePtr(void *, DWORD);
void *LocalAlloc(DWORD, DWORD), *LocalFree(void *);
DWORD LocalSize(void *), GetLastError(void), TlsCall(DWORD, DWORD);
void *TlsGetValue(DWORD);
int TlsSetValue(DWORD, void *);
void SetLastError(DWORD), free(void *);
void *malloc(DWORD), *realloc(void *, DWORD);
HANDLE LoadLibraryW(const WCHAR *), GetModuleHandleW(const WCHAR *);
void *GetProcAddressW(HANDLE, const WCHAR *);
int FreeLibrary(HANDLE), strcmp(const char *, const char *);

static int bad;
static void line(const WCHAR *what, int ok) {
    NKDbgPrintfW(L"%s: %s\r\n", what, ok ? L"ok" : L"WRONG");
    bad += !ok;
}

/* ---- code that the program writes ---- */

static void (*CacheSync)(DWORD);                /* asked for by name, as players do */
static void sync(int how, void *p, DWORD n) {
    if (how == 0) FlushInstructionCache((HANDLE)0x42, p, n);
    else if (how == 1) CacheSync(2);            /* "discard the instructions" */
    else if (how == 2) CacheSync(4);            /* "write the data back": what UPX says */
    else CacheRangeFlush(p, n, 2);
}
/* x * a + b, in a loop that adds them up: another loop each time, at the same place */
typedef DWORD (*loop_t)(DWORD n, DWORD x);
static DWORD *write_loop(DWORD *p, DWORD a, DWORD b, DWORD pad) {
    *p++ = 0xe3a02000;                          /* mov r2, #0 */
    *p++ = 0xe3a03000 | a;                      /* mov r3, #a */
    DWORD *top = p;
    *p++ = 0xe0222391;                          /* mla r2, r1, r3, r2 */
    *p++ = 0xe2822000 | b;                      /* add r2, r2, #b */
    while (pad--) *p++ = 0xe2411000;            /* sub r1, r1, #0: a place further for the rest */
    *p++ = 0xe2500001;                          /* subs r0, r0, #1 */
    *p = 0x1a000000 | (((DWORD)(top - p) - 2) & 0xffffff);      /* bne top */
    p++;
    *p++ = 0xe1a00002;                          /* mov r0, r2 */
    *p++ = 0xe12fff1e;                          /* bx lr */
    return p;
}
static void written(void) {
    static const WCHAR *const name[4] = { L"new code, FlushInstructionCache", L"new code, CacheSync(2)", L"new code, CacheSync(4)", L"new code, CacheRangeFlush" };
    CacheSync = GetProcAddressW(GetModuleHandleW(L"coredll.dll"), L"CacheSync");
    line(L"CacheSync by its name", CacheSync != 0);
    if (!CacheSync) return;
    DWORD *code = VirtualAlloc(0, 4096, 0x1000, 0x40), was;
    for (int how = 0; how < 4; how++) {
        int right = 0;
        for (DWORD i = 1; i <= 40; i++) {
            VirtualProtect(code, 4096, 4, &was);
            DWORD *end = write_loop(code, i, i * 3, i % 7);
            VirtualProtect(code, 4096, 0x20, &was);
            sync(how, code, (end - code) * 4);
            right += ((loop_t)code)(25, i + 9) == 25 * ((i + 9) * i + i * 3);
        }
        line(name[how], right == 40);
    }
    VirtualFree(code, 0, 0x8000);
}

/* ---- memory that is there ---- */

static DWORD value = 5;
static void pages(void) {
    enum { PAGE = 4096 };
    DWORD low = (DWORD)written & ~(PAGE - 1u), high = low;
    char here[8];
    while (!IsBadCodePtr((void *)(low - PAGE)) && high - low < 0x100000) low -= PAGE;
    while (!IsBadCodePtr((void *)high) && high - low < 0x100000) high += PAGE;
    line(L"the pages of a module", high - low >= PAGE && high - low <= 0x20000 && (DWORD)&value < high && low <= (DWORD)written);
    line(L"IsBadReadPtr", !IsBadReadPtr(here, 8) && !IsBadReadPtr(&value, 4) && !IsBadReadPtr((void *)written, 4) && !IsBadReadPtr(0, 0) && IsBadReadPtr(0, 4) && IsBadReadPtr((void *)0x70001234, 4) &&
         IsBadReadPtr(here, 0x80000000));
    line(L"IsBadWritePtr", !IsBadWritePtr(here, 8) && !IsBadWritePtr(&value, 4) && IsBadWritePtr((void *)0x70001234, 4) && IsBadWritePtr((void *)0x100, 4));
}

/* ---- free() of what is no block ---- */

static void blocks(void) {
    struct { DWORD head[4], part[8]; } *p = LocalAlloc(0x40, sizeof *p);
    for (int i = 0; i < 8; i++) p->part[i] = i + 1;
    SetLastError(0);
    void *left = LocalFree(p->part);
    line(L"LocalFree inside a block", left == p->part && GetLastError() == 87 && LocalSize(p) == sizeof *p);
    free(&p->part[1]);
    free(&p->part[2]);
    DWORD *q = malloc(64);
    for (int i = 0; i < 16; i++) q[i] = ~0u;
    int same = 1;
    for (int i = 0; i < 8; i++) same &= p->part[i] == (DWORD)i + 1;
    line(L"free inside a block", same && !realloc(&p->part[4], 100));
    free(q);
    line(L"LocalFree, once and once more", !LocalFree(p) && LocalFree(p) == p && !LocalFree(0));
    /* Large ones, cut to a little: what is cut off is free. Together they would take 30 MB */
    DWORD *some[60];
    same = 1;
    for (int i = 0; i < 60; i++) {
        some[i] = malloc(500000);
        if (some[i]) { some[i][0] = some[i][24] = i; some[i] = realloc(some[i], 100); }
        same &= some[i] != 0;
    }
    for (int i = 0; i < 60; i++) { same &= some[i] && some[i][0] == (DWORD)i && some[i][24] == (DWORD)i; free(some[i]); }
    line(L"realloc gives back", same);
}

/* ---- DLLs that are there for a few of their functions ---- */

typedef struct { WCHAR type, reserved[3]; DWORD value[2]; } VARIANT;
static DWORD references;
static DWORD add_reference(void *self) { (void)self; return ++references; }
static DWORD release(void *self) { (void)self; return --references; }
static void strings(void) {                     /* OLEAUT32.dll: strings that know their length */
    HANDLE a = LoadLibraryW(L"oleaut32.dll");
    WCHAR *(*alloc)(const WCHAR *) = GetProcAddressW(a, L"SysAllocString"), *(*bytes)(const char *, DWORD) = GetProcAddressW(a, L"SysAllocStringByteLen"), *(*some)(const WCHAR *, DWORD) = GetProcAddressW(a, L"SysAllocStringLen");
    DWORD (*length)(const WCHAR *) = GetProcAddressW(a, L"SysStringLen"), (*size)(const WCHAR *) = GetProcAddressW(a, L"SysStringByteLen"), (*again)(WCHAR **, const WCHAR *) = GetProcAddressW(a, L"SysReAllocString");
    DWORD (*clear)(VARIANT *) = GetProcAddressW(a, L"VariantClear"), (*copy)(VARIANT *, const VARIANT *) = GetProcAddressW(a, L"VariantCopy");
    void (*end)(WCHAR *) = GetProcAddressW(a, L"SysFreeString");
    WCHAR *s = alloc(L"some text"), *b = bytes("abc", 3), *l = some(L"a\0b", 3), *t = s;
    line(L"oleaut32.dll", a && s && b && l && length(s) == 9 && size(s) == 18 && !s[9] && size(b) == 3 && length(b) == 1 && length(l) == 3 && l[2] == 'b' && !l[3] && !length(0) && !alloc(0));
    line(L"another text", again(&t, t + 5) && length(t) == 4 && t[0] == 't' && !t[4]);
    static const void *methods[3] = { 0, add_reference, release };
    const void *const *object = methods;
    VARIANT v = { 8, { 0 }, { (DWORD)t } }, w = { 0 }, o = { 13, { 0 }, { (DWORD)&object } };
    int ok = !copy(&w, &v) && w.type == 8 && w.value[0] != v.value[0] && length((WCHAR *)w.value[0]) == 4 && !clear(&v) && !v.type;
    ok &= !copy(&w, &o) && w.type == 13 && references == 1 && !clear(&w) && !references && !w.type;
    line(L"variants", ok);
    end(b); end(l); end(0);
    FreeLibrary(a);
}
static void others(void) {
    HANDLE s = LoadLibraryW(L"ws2.dll"), o = LoadLibraryW(L"ole32.dll");
    line(L"ws2.dll, ole32.dll", s && o);
    if (!s || !o) return;
    DWORD (*ntohl)(DWORD) = GetProcAddressW(s, L"ntohl"), (*htons)(DWORD) = GetProcAddressW(s, L"htons"), (*inet_addr)(const char *) = GetProcAddressW(s, L"inet_addr");
    const char *(*inet_ntoa)(DWORD) = GetProcAddressW(s, L"inet_ntoa");
    line(L"the order of bytes", ntohl(0x01020304) == 0x04030201 && htons(0x1234) == 0x3412);
    line(L"addresses", inet_addr("192.168.1.20") == 0x1401a8c0 && inet_addr("10.258") == 0x0201000a && inet_addr("0x7f.1") == 0x0100007f && inet_addr("1.2.3.256") == ~0u &&
         inet_addr("no.host") == ~0u && inet_addr("") == ~0u && inet_addr("255.255.255.255") == ~0u && !strcmp(inet_ntoa(0x1401a8c0), "192.168.1.20"));
    int (*WSAStartup)(DWORD, void *) = GetProcAddressW(s, L"WSAStartup"), (*WSAGetLastError)(void) = GetProcAddressW(s, L"WSAGetLastError");
    DWORD (*socket)(int, int, int) = GetProcAddressW(s, L"socket"), one;
    int (*closesocket)(DWORD) = GetProcAddressW(s, L"closesocket");
    DWORD data[101];
    data[100] = 0x55aa;
    line(L"a socket", WSAStartup(0x101, data) == 0 && (data[0] & 0xffff) == 0x101 && data[100] == 0x55aa && (one = socket(2, 1, 0)) != ~0u && !closesocket(one) && closesocket(one) && WSAGetLastError() == 10038);
    void *(*alloc)(DWORD) = GetProcAddressW(o, L"CoTaskMemAlloc"), (*release)(void *) = GetProcAddressW(o, L"CoTaskMemFree");
    DWORD (*init)(void *, DWORD) = GetProcAddressW(o, L"CoInitializeEx"), (*create)(const void *, void *, DWORD, const void *, void **) = GetProcAddressW(o, L"CoCreateInstance");
    void *object = &value, *p = alloc(100);
    line(L"no objects", init(0, 0) == 0 && p && create(data, 0, 1, data, &object) == 0x80040154 && !object);
    release(p);
    FreeLibrary(o);
    FreeLibrary(s);
    strings();
}

/* ---- the last error, which C's errno may be read around ---- */

static void errors(void) {
    const DWORD slot = TlsCall(0, 0);
    TlsSetValue(slot, 0);
    SetLastError(5);
    int ok = !TlsGetValue(slot) && !GetLastError();
    TlsSetValue(slot, (void *)7);
    SetLastError(5);
    line(L"TlsGetValue and the last error", ok && TlsGetValue(slot) == (void *)7 && GetLastError() == 5);
}

int WinMainCRTStartup(void) {
    written();
    pages();
    blocks();
    others();
    errors();
    NKDbgPrintfW(L"%d wrong\r\n", bad);
    return bad;
}
