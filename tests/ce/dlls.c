/*
 * pico-pxa: the DLLs of dll.c. Which one it is, tests/dlls.sh says: DLL is its letter in the log.
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR;
typedef unsigned int DWORD;
typedef void *HANDLE;
typedef int (*WNDPROC)(HANDLE, DWORD, DWORD, int);
typedef struct { DWORD style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HANDLE hInstance, hIcon, hCursor, hbrBackground; const WCHAR *menu, *name; } WNDCLASS;
HANDLE GetModuleHandleW(const WCHAR *), LoadLibraryW(const WCHAR *);
void *GetProcAddressW(HANDLE, const WCHAR *);
int FreeLibrary(HANDLE), DisableThreadLibraryCalls(HANDLE);
DWORD TlsCall(DWORD, DWORD);
int TlsSetValue(DWORD, void *);
void *TlsGetValue(DWORD);
unsigned RegisterClassW(const WNDCLASS *);
int DefWindowProcW(HANDLE, DWORD, DWORD, int);

/* The program writes it down: who, why, whether the last argument is there */
static void tell(HANDLE me, DWORD why, void *how) {
    void (*note)(int, DWORD, HANDLE, void *) = GetProcAddressW(GetModuleHandleW(0), L"note");
    if (note) note(DLL, why, me, how);
}
enum { DETACH, ATTACH, THREAD_ATTACH, THREAD_DETACH };

#if DLL == 'a'                                  /* alpha.dll needs beta.dll */
int beta_add(int, int);
extern const int *const __imp_beta_value;
int alpha_value = 1234;
int alpha_add(int a, int b) { return beta_add(a, b) + *__imp_beta_value; }
int alpha_ordinal(int a) { return a * 3; }
void alpha_upper(WCHAR *s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s -= 32; }
int alpha_call(int (*fn)(int), int n) { int s = 0; for (int i = 0; i < n; i++) s += fn(i); return s; }
int alpha_sum(const int *p, int n) { int s = 0; while (n--) s += *p++; return s; }
static int window(HANDLE h, DWORD m, DWORD w, int l) { return m == 0x400 ? (int)(w * 2) + l + alpha_value : DefWindowProcW(h, m, w, l); }
int alpha_class(HANDLE me) { return RegisterClassW(&(WNDCLASS){ .lpfnWndProc = window, .hInstance = me, .name = L"alpha's" }) != 0; }
#elif DLL == 'b'
static DWORD slot;
int beta_value = 1000;
int beta_add(int a, int b) { return a + b; }
int beta_tls(void) { return (int)TlsGetValue(slot); }
#elif DLL == 'g'                                /* gamma.dll and gamma2.dll: one takes the other's place in memory */
static int n = 5;
static const int id[2] = { ID, ID * 10 };
int gamma_id(int i) { return id[i & 1] + ID; }
int gamma_count(void) { return ++n; }
#elif DLL == 'd'
int delta_id(void) { return 'd'; }
#elif DLL == 'e'                                /* does not want to start */
int delta_id(void);
int epsilon_id(void) { return delta_id(); }
#elif DLL == '1'                                /* these two need each other */
int two(int);
int one(int n) { return n ? two(n - 1) + 1 : 0; }
static HANDLE gamma;
#elif DLL == '2'
int one(int);
int two(int n) { return n ? one(n - 1) + 2 : 0; }
#elif DLL == 'l'                                /* what it needs is not all there */
int nowhere(int), beta_none(int), beta_add(int, int);
int lost(int a) { return a ? beta_add(a, 1) : nowhere(1) + beta_none(2); }
#endif

int DllMain(HANDLE me, DWORD why, void *how) {
    tell(me, why, how);
#if DLL == 'b'
    if (why == ATTACH) slot = TlsCall(0, 0);
    if (why == ATTACH || why == THREAD_ATTACH) TlsSetValue(slot, (void *)(why * 100));
    if (why == DETACH) TlsCall(1, slot);
#elif DLL == 'g'
    if (why == ATTACH && ID == 2) DisableThreadLibraryCalls(me);
#elif DLL == '1'                                /* one should not, but some do */
    if (why == ATTACH) gamma = LoadLibraryW(L"gamma");
    if (why == DETACH && !how) FreeLibrary(gamma);
#elif DLL == 'e'
    return 0;
#endif
    return 1;
}
