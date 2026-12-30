/*
 * pico-pxa: a program with DLLs of its own (dlls.c), which are beside it on the card: linked with it, loaded and
 * freed, their DllMain's, threads, exports that lead elsewhere, resources, a window. Every line ends with "ok" if it
 * is right; the exit code is the number of lines that are not. What the DllMain's are told when it ends comes last.
 *     dll.exe quit     it ends by ExitProcess in another thread
 *     dll.exe fault    a DLL reads from a wrong address
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR;
typedef unsigned int DWORD;
typedef void *HANDLE;
typedef struct { DWORD length, load, total, left, total_page, left_page, total_virtual, left_virtual; } MEMORYSTATUS;
void NKDbgPrintfW(const WCHAR *, ...);
int wsprintfW(WCHAR *, const WCHAR *, ...);
HANDLE GetModuleHandleW(const WCHAR *), LoadLibraryW(const WCHAR *), LoadLibraryExW(const WCHAR *, HANDLE, DWORD);
int FreeLibrary(HANDLE), LoadStringW(HANDLE, DWORD, WCHAR *, int);
void FreeLibraryAndExitThread(HANDLE, DWORD) __attribute__((noreturn));
void *GetProcAddressW(HANDLE, const WCHAR *), *GetProcAddressA(HANDLE, const char *);
DWORD GetModuleFileNameW(HANDLE, WCHAR *, DWORD), GetLastError(void), GetTickCount(void);
void *LocalAlloc(DWORD, DWORD), *LocalFree(void *);
HANDLE FindResourceW(HANDLE, const WCHAR *, const WCHAR *), LoadResource(HANDLE, HANDLE);
DWORD SizeofResource(HANDLE, HANDLE);
HANDLE CreateThread(void *, DWORD, DWORD (*)(void *), void *, DWORD, DWORD *);
DWORD WaitForSingleObject(HANDLE, DWORD);
int GetExitCodeThread(HANDLE, DWORD *), CloseHandle(HANDLE);
void Sleep(DWORD);
int CopyFileW(const WCHAR *, const WCHAR *, int), DeleteFileW(const WCHAR *), CreateDirectoryW(const WCHAR *, void *);
HANDLE CreateFileW(const WCHAR *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
int WriteFile(HANDLE, const void *, DWORD, DWORD *, void *);
HANDLE CreateWindowExW(DWORD, const WCHAR *, const WCHAR *, DWORD, int, int, int, int, HANDLE, HANDLE, HANDLE, void *);
int DestroyWindow(HANDLE), SendMessageW(HANDLE, DWORD, DWORD, int), UnregisterClassW(const WCHAR *, HANDLE);
void GlobalMemoryStatus(MEMORYSTATUS *);
enum { INFINITE = -1, DATAFILE = 2, ERROR_INVALID_HANDLE = 6, ERROR_MOD_NOT_FOUND = 126, ERROR_PROC_NOT_FOUND = 127, ERROR_BAD_EXE_FORMAT = 193, ERROR_DLL_INIT_FAILED = 1114 };
#define ExitProcess(code) ((void (*)(HANDLE, DWORD))(0xf0010000 - (2 << 8 | 2) * 4))((HANDLE)0x42, code)           /* as the SDK's headers have it */

/* alpha.dll's: by name, by ordinal, a variable, one that is beta.dll's, one that is COREDLL's */
int alpha_add(int, int), alpha_ordinal(int), alpha_call(int (*)(int), int), alpha_sum(const int *, int), alpha_class(HANDLE), alpha_beta(int, int);
void alpha_upper(WCHAR *);
DWORD alpha_ticks(void);
extern int *const __imp_alpha_value;

static int bad;
static void line(const WCHAR *what, int ok) {
    NKDbgPrintfW(L"%s: %s\r\n", what, ok ? L"ok" : L"WRONG");
    bad += !ok;
}

/* ---- what the DllMain's are told: "a1+": alpha.dll, DLL_PROCESS_ATTACH, the last argument is not 0 ---- */

static char log[200];
static int n_log, wrong_handle, leaving;
static const char letters[] = "abgde12l";
static const WCHAR *const names[] = { L"alpha.dll", L"beta.dll", 0, L"delta.dll", L"epsilon.dll", L"one.dll", L"two.dll", L"lost.dll" };
void note(int who, DWORD why, HANDLE me, void *how) {
    for (int i = 0; letters[i]; i++) if (letters[i] == who && names[i]) wrong_handle += GetModuleHandleW(names[i]) != me;
    if (leaving) { NKDbgPrintfW(L"%s%c%d%c%s", leaving++ == 1 ? L"at the end: " : L" ", who, why, how ? '+' : '-', who == 'b' ? L"\r\n" : L""); return; }
    if (n_log + 4 > (int)sizeof log) return;
    log[n_log++] = (char)who;
    log[n_log++] = (char)('0' + why);
    log[n_log++] = how ? '+' : '-';
}
static int told(const char *want) {
    int i = 0, same = !wrong_handle;
    log[n_log] = 0;
    while (want[i] && want[i] == log[i]) i++;
    same &= want[i] == log[i];
    if (!same) { NKDbgPrintfW(L"the DllMain's: "); for (i = 0; log[i]; i++) NKDbgPrintfW(L"%c", log[i]); NKDbgPrintfW(L"\r\n"); }
    n_log = wrong_handle = 0;
    return same;
}

static int same(const WCHAR *a, const WCHAR *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static int ends_with(const WCHAR *a, const WCHAR *b) {
    int n = 0, k = 0;
    while (a[n]) n++;
    while (b[k]) k++;
    return n >= k && same(a + n - k, b);
}
static WCHAR folder[260];                       /* the program's, with a \ at its end */
static WCHAR *here(const WCHAR *name) { static WCHAR s[2][300]; static int i; i ^= 1; wsprintfW(s[i], L"%s%s", folder, name); return s[i]; }
#define FN(h, type, name, ...) ((type (*)())GetProcAddressW(h, name))(__VA_ARGS__)

/* ---- */

static void linked(void) {
    static const int numbers[4] = { 1, 20, 300, 4000 };
    static WCHAR text[] = L"in the EXE's data";
    int on_stack[3] = { 5, 6, 7 };
    WCHAR s[] = L"on its stack", p[260];
    line(L"before the program beta.dll, then alpha.dll", told("b1+a1+"));
    line(L"a function by its name, and what it needs itself", alpha_add(2, 3) == 1005);
    line(L"by its ordinal", alpha_ordinal(14) == 42);
    line(L"a variable", *__imp_alpha_value == 1234 && (*__imp_alpha_value = 4321) == 4321 && *(int *)GetProcAddressW(GetModuleHandleW(L"alpha"), L"alpha_value") == 4321);
    line(L"pointers to the EXE's constants and data", alpha_sum(numbers, 4) == 4321 && alpha_sum(on_stack, 3) == 18);
    alpha_upper(text);
    alpha_upper(s);
    line(L"it writes there", same(text, L"IN THE EXE'S DATA") && same(s, L"ON ITS STACK"));
    line(L"a name that is another DLL's function", alpha_beta(20, 22) == 42);
    DWORD t = GetTickCount();
    line(L"and one of COREDLL's", alpha_ticks() - t < 100);
    HANDLE a = GetModuleHandleW(L"ALPHA.DLL");
    line(L"its handle, without its path and with", a && a == GetModuleHandleW(L"alpha") && a == GetModuleHandleW(here(L"alpha.dll")) && a != GetModuleHandleW(L"beta") && a != GetModuleHandleW(0));
    line(L"its file's name", GetModuleFileNameW(a, p, 260) && same(p, here(L"alpha.dll")) && GetModuleFileNameW(GetModuleHandleW(L"coredll"), p, 260) && same(p, L"\\Windows\\coredll.dll"));
    line(L"what it has not: 0 and an error", !GetProcAddressW(a, L"alpha_none") && GetLastError() == ERROR_PROC_NOT_FOUND && !GetProcAddressW(a, (WCHAR *)99) && !GetProcAddressW(a, L"alpha_loop"));
    line(L"by an ordinal, by an 8-bit name", GetProcAddressW(a, (WCHAR *)7) == GetProcAddressA(a, "alpha_ordinal") && GetProcAddressA(a, "alpha_ordinal"));
    line(L"what the EXE exports itself", GetProcAddressW(GetModuleHandleW(0), L"note") == (void *)note);
}

static int square(int x) { return x * x; }
static void called(void) {
    HANDLE a = GetModuleHandleW(L"alpha");
    line(L"it calls the EXE's function", alpha_call(square, 5) == 30);
    HANDLE h = alpha_class(a) ? CreateWindowExW(0, L"alpha's", 0, 0, 0, 0, 10, 10, 0, 0, a, 0) : 0;
    line(L"a window whose procedure is in the DLL", h && SendMessageW(h, 0x400, 10, 1) == 21 + 4321);
    line(L"its class goes", DestroyWindow(h) && UnregisterClassW(L"alpha's", a));
}

static DWORD in_thread(void *p) {
    HANDLE b = GetModuleHandleW(L"beta");
    int own = FN(b, int, L"beta_tls");
    Sleep(5);
    return own == (int)p && FN(b, int, L"beta_tls") == (int)p;
}
static DWORD run(DWORD (*fn)(void *), void *arg) {
    DWORD code = 0;
    HANDLE t = CreateThread(0, 0, fn, arg, 0, 0);
    WaitForSingleObject(t, INFINITE);
    GetExitCodeThread(t, &code);
    CloseHandle(t);
    return code;
}
static void threads(void) {
    line(L"a thread's own value, which DllMain gave it", run(in_thread, (void *)200) && FN(GetModuleHandleW(L"beta"), int, L"beta_tls") == 100);
    line(L"DllMain knows of its start and its end", told("b2-a2-a3-b3-"));
    HANDLE g = LoadLibraryW(L"gamma2");
    n_log = 0;
    run(in_thread, (void *)200);
    line(L"one does not want to know", told("b2-a2-a3-b3-") && FreeLibrary(g) && told("g0-"));
}

static DWORD goes_with_it(void *g) { FreeLibraryAndExitThread(g, 7); }
static void loaded(void) {
    WCHAR p[260];
    HANDLE g = LoadLibraryW(L"gamma"), g2;
    line(L"loaded: DllMain is told so", g && told("g1-"));
    line(L"its functions", FN(g, int, L"gamma_id", 1) == 11 && FN(g, int, L"gamma_count") == 6 && FN(g, int, L"gamma_count") == 7);
    line(L"again: the same one, by any name", LoadLibraryW(L"GAMMA.DLL") == g && LoadLibraryW(here(L"gamma.dll")) == g && LoadLibraryW(L"\\Windows\\gamma.dll") == g && told(""));
    line(L"it stays until all have freed it", FreeLibrary(g) && FreeLibrary(g) && FreeLibrary(g) && told("") && GetModuleHandleW(L"gamma") == g);
    line(L"then DllMain is told, and it is gone", FreeLibrary(g) && told("g0-") && !GetModuleHandleW(L"gamma") && !FreeLibrary(g) && GetLastError() == ERROR_INVALID_HANDLE);
    g2 = LoadLibraryW(L"gamma2");
    if (g2 != g) {                              /* the heap has had a better place for it: then the first one has to go there */
        HANDLE there = g2;
        FreeLibrary(g2);
        for (unsigned n = 0; g != there && n < 1024; n += 8) {
            void *other = LocalAlloc(0, n);
            g = LoadLibraryW(L"gamma");
            FN(g, int, L"gamma_id", 1);
            FreeLibrary(g);
            LocalFree(other);
            n_log = 0;
        }
        g2 = LoadLibraryW(L"gamma2");
    }
    line(L"another one in its place", g2 == g && FN(g2, int, L"gamma_id", 1) == 22 && FN(g2, int, L"gamma_id", 0) == 4);
    g = LoadLibraryW(L"gamma");
    line(L"both", g != g2 && FN(g, int, L"gamma_id", 1) == 11 && FN(g2, int, L"gamma_id", 1) == 22);
    line(L"a new one begins with its first values", FN(g, int, L"gamma_count") == 6 && FreeLibrary(g2) && FreeLibrary(g) && told("g1-g1-g0-g0-"));
    line(L"linked ones stay", FreeLibrary(GetModuleHandleW(L"beta")) && FreeLibrary(GetModuleHandleW(L"alpha")) && told("") && alpha_add(1, 1) == 1002);

    g = LoadLibraryW(L"one");
    line(L"two that need each other, and one of them loads a third", g && told("21-11-g1-") && FN(g, int, L"one", 5) == 7);
    line(L"all three go", FreeLibrary(g) && told("10-20-g0-") && !GetModuleHandleW(L"two") && !GetModuleHandleW(L"gamma"));
    line(L"one that does not want to start, and what it needed", !LoadLibraryW(L"epsilon") && GetLastError() == ERROR_DLL_INIT_FAILED && told("d1-e1-e0-d0-") && !GetModuleHandleW(L"delta"));
    line(L"one that is not there", !LoadLibraryW(L"nowhere") && GetLastError() == ERROR_MOD_NOT_FOUND && !GetModuleHandleW(L"nowhere"));
    line(L"with a path only there", !LoadLibraryW(L"\\Temp\\gamma.dll") && GetLastError() == ERROR_MOD_NOT_FOUND);
    g = LoadLibraryW(L"lost");
    line(L"one that needs what is not there", g && FN(g, int, L"lost", 41) == 42 && !FN(g, int, L"lost", 0) && FreeLibrary(g) && told("l1-l0-"));
    g = LoadLibraryW(L"gamma");
    line(L"a thread frees it and ends", run(goes_with_it, g) == 7 && told("g1-b2-a2-g2-g0-a3-b3-"));
    line(L"a name leads to a DLL that was not there yet", FN(GetModuleHandleW(L"alpha"), int, L"alpha_delta") == 'd' && told("d1-"));

    CreateDirectoryW(L"\\Windows", 0);
    CopyFileW(here(L"gamma.dll"), L"\\Windows\\omega.dll", 0);
    CopyFileW(here(L"gamma.dll"), here(L"no_dot"), 0);
    g = LoadLibraryW(L"omega");
    line(L"from \\Windows", g && GetModuleFileNameW(g, p, 260) == 18 && same(p, L"\\Windows\\omega.dll") && FreeLibrary(g));
    g = LoadLibraryW(L"no_dot.");
    line(L"a file without a dot in its name", g && !LoadLibraryW(L"no_dot") && FreeLibrary(g));
    DeleteFileW(L"\\Windows\\omega.dll");
    DeleteFileW(here(L"no_dot"));
    n_log = 0;
}

static void resources(void) {
    WCHAR s[60];
    HANDLE a = GetModuleHandleW(L"alpha"), r, d;
    line(L"a string, the EXE's and the DLL's", LoadStringW(GetModuleHandleW(0), 1, s, 60) && same(s, L"the EXE's") && LoadStringW(a, 1, s, 60) && same(s, L"the DLL's"));
    line(L"one for another processor", !LoadLibraryW(L"other") && GetLastError() == ERROR_BAD_EXE_FORMAT);
    r = LoadLibraryExW(L"other", 0, DATAFILE);
    line(L"but its resources are there", r && LoadStringW(r, 1, s, 60) && same(s, L"nobody's code") && !GetModuleHandleW(L"other"));
    d = FindResourceW(r, (WCHAR *)5, (WCHAR *)10);
    line(L"data", d && SizeofResource(r, d) == 6 && *(short *)LoadResource(r, d) == 1234 && !FindResourceW(a, (WCHAR *)5, (WCHAR *)10));
    line(L"it goes, and nobody was told", FreeLibrary(r) && told(""));
    r = LoadLibraryW(L"words");
    line(L"one that has nothing but resources", r && LoadStringW(r, 1, s, 60) && same(s, L"nobody's code") && GetModuleHandleW(L"words") == r && FreeLibrary(r) && !GetModuleHandleW(L"words"));
    HANDLE f = CreateFileW(here(L"text.dll"), 0x40000000, 0, 0, 2, 0, 0);
    DWORD n;
    WriteFile(f, "This is no DLL, whatever its name says; it is long enough to have a header.", 75, &n, 0);
    CloseHandle(f);
    line(L"a text", !LoadLibraryW(L"text") && GetLastError() == ERROR_BAD_EXE_FORMAT && DeleteFileW(here(L"text.dll")));
}

static DWORD free_memory(void) { MEMORYSTATUS m = { sizeof m }; GlobalMemoryStatus(&m); return m.left; }
static void many(void) {
    enum { N = 24 };
    HANDLE h[N];
    WCHAR s[300];
    int right = 0;
    DWORD before = free_memory();
    for (int i = 0; i < 100; i++) {
        HANDLE g = LoadLibraryW(i & 1 ? L"gamma" : L"gamma2"), one = i % 8 ? 0 : LoadLibraryW(L"one");
        right += FN(g, int, L"gamma_id", 0) == (i & 1 ? 2 : 4) && (!one || FN(one, int, L"one", 3) == 4);
        if (one) FreeLibrary(one);
        FreeLibrary(g);
    }
    line(L"a hundred times", right == 100);
    line(L"all memory is back", free_memory() == before);
    right = 0;
    for (int i = 0; i < N; i++) {
        wsprintfW(s, L"%scopy%02d.dll", folder, i);
        CopyFileW(here(i & 1 ? L"gamma.dll" : L"gamma2.dll"), s, 0);
        h[i] = LoadLibraryW(s);
        DeleteFileW(s);
    }
    for (int i = 0; i < N; i++) right += h[i] && FN(h[i], int, L"gamma_id", 1) == (i & 1 ? 11 : 22) && FN(h[i], int, L"gamma_count") == 6;
    for (int i = 0; i < N; i++) right += FreeLibrary(h[(i * 7) % N]);
    line(L"many at once", right == 2 * N && free_memory() == before);
    n_log = 0;
}

static DWORD sleeps(void *p) { Sleep(INFINITE); return (DWORD)p; }
static DWORD waits(void *p) { return WaitForSingleObject(p, INFINITE); }
static DWORD quits(void *p) { leaving = 1; ExitProcess((DWORD)p); return 0; }
int WinMainCRTStartup(HANDLE instance, HANDLE before, const WCHAR *cmdline, int show) {
    (void)instance; (void)before; (void)show;
    int n = GetModuleFileNameW(0, folder, 260);
    while (n && folder[n - 1] != '\\') n--;
    folder[n] = 0;
    if (same(cmdline, L"fault")) alpha_sum((const int *)0x70001234, 1);
    linked();
    called();
    threads();
    loaded();
    resources();
    many();
    HANDLE t = CreateThread(0, 0, sleeps, 0, 0, 0), s = CreateThread(0, 0, waits, t, 0, 0);
    LoadLibraryW(L"gamma");
    Sleep(5);
    line(L"two threads and four DLLs are there at the end", s && ends_with(folder, L"\\"));
    NKDbgPrintfW(L"%d wrong\r\n", bad);
    if (same(cmdline, L"quit")) run(quits, (void *)(bad + 42));
    leaving = 1;
    return bad;
}
