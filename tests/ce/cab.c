/*
 * pico-pxa: programs that come in a CAB. It opens those of tests/cab.py one after the other, as a file manager
 * does; each is installed when this program has ended, and then it runs again and looks at what is there.
 * Every line ends with "ok" if it is right. The exit code is the number of lines that are not right, so far.
 * SPDX-License-Identifier: MIT
 */
#include "user.h"

typedef struct { DWORD size, mask; HWND owner; const WCHAR *verb, *file, *args, *folder; int show; DWORD instance; void *list; const WCHAR *class; HANDLE key; DWORD hot; HANDLE icon, process; } EXECUTE;
typedef struct { HANDLE process, thread; DWORD process_id, thread_id; } PROCESS;
int SHGetShortcutTarget(const WCHAR *, WCHAR *, int), ShellExecuteEx(EXECUTE *);
int CreateProcessW(const WCHAR *, const WCHAR *, void *, void *, int, DWORD, void *, const WCHAR *, void *, PROCESS *);
void PostQuitMessage(int);
int GetMessageW(MSG *, HWND, DWORD, DWORD);
DWORD GetFileAttributesW(const WCHAR *), GetModuleFileNameW(HANDLE, WCHAR *, DWORD);
HANDLE CreateFileW(const WCHAR *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
int ReadFile(HANDLE, void *, DWORD, DWORD *, void *), WriteFile(HANDLE, const void *, DWORD, DWORD *, void *), CloseHandle(HANDLE), CreateDirectoryW(const WCHAR *, void *);
int GetFileTime(HANDLE, void *, void *, void *), FileTimeToSystemTime(const void *, void *);
int RegCreateKeyExW(HANDLE, const WCHAR *, DWORD, WCHAR *, DWORD, DWORD, void *, HANDLE *, DWORD *), RegOpenKeyExW(HANDLE, const WCHAR *, DWORD, DWORD, HANDLE *), RegCloseKey(HANDLE), RegDeleteKeyW(HANDLE, const WCHAR *);
int RegSetValueExW(HANDLE, const WCHAR *, DWORD, DWORD, const void *, DWORD), RegQueryValueExW(HANDLE, const WCHAR *, DWORD *, DWORD *, void *, DWORD *);

#define HKCR ((HANDLE)0x80000000)
#define HKCU ((HANDLE)0x80000001)
#define HKLM ((HANDLE)0x80000002)
#define KEY L"Software\\pico-pxa\\cab"
#define MISSING 0xffffffffu
static const WCHAR *const names[] = { L"plain", L"zip", L"xml", L"mips", L"lzx", L"broken" };

static WCHAR path[260];
static const WCHAR *in(const WCHAR *a, const WCHAR *name, const WCHAR *b) {
    WCHAR *p = path;
    while (*a) *p++ = *a++;
    while (*name) *p++ = *name++;
    while ((*p++ = *b++)) ;
    return path;
}
static DWORD attributes(const WCHAR *p) { return GetFileAttributesW(p); }

/* ---- what is in the files ---- */

static unsigned char got[100001];
static DWORD read(const WCHAR *p) {
    DWORD n = MISSING;
    HANDLE h = CreateFileW(p, 0x80000000, 1, 0, 3, 0, 0);
    if (h == (HANDLE)MISSING) return n;
    ReadFile(h, got, sizeof got, &n, 0);
    CloseHandle(h);
    return n;
}
static int is(const char *s) { DWORD i = 0; while (s[i] && got[i] == (unsigned char)s[i]) i++; return !s[i]; }
static int big(void) {                          /* as tests/cab.py makes it */
    DWORD x = 1, at = 0;
    while (at < 100000) {
        x = x * 1103515245 + 12345;
        const char *word = "pico-pxa ";
        if (x >> 27 & 1) { for (DWORD n = 1 + (x >> 28); n-- && at < 100000; at++) if (got[at] != (x >> 16 & 0xff)) return 0; }
        else for (; *word && at < 100000; at++) if (got[at] != (unsigned char)*word++) return 0;
    }
    return 1;
}

/* ---- the registry ---- */

static DWORD value(HANDLE root, const WCHAR *key, const WCHAR *name, DWORD *type) {
    HANDLE k;
    DWORD n = sizeof got;
    if (RegOpenKeyExW(root, key, 0, 0, &k)) return MISSING;
    if (RegQueryValueExW(k, name, 0, type, got, &n)) n = MISSING;
    RegCloseKey(k);
    return n;
}

static void installed(const WCHAR *n) {
    DWORD type;
    WCHAR to[260], t[8];
    unsigned long long when;
    line(L"a big file", read(in(L"\\Program Files\\cab ", n, L"\\big.bin")) == 100000 && big());
    HANDLE h = CreateFileW(path, 0x80000000, 1, 0, 3, 0, 0);
    GetFileTime(h, 0, 0, &when);
    CloseHandle(h);
    FileTimeToSystemTime(&when, t);
    line(L"its time", t[0] == 2004 && t[1] == 5 && t[3] == 17 && t[4] == 12 && t[5] == 34);
    line(L"an empty file", read(in(L"\\Program Files\\cab ", n, L"\\empty.txt")) == 0);
    line(L"a Russian name", read(in(L"\\Program Files\\cab ", n, L"\\below\\Данные\\Привет.txt")) == 7 && is("hello\r\n"));
    line(L"not over an old one", read(L"\\Windows\\cab kept.txt") == 3 && is("old"));
    line(L"only over an old one", attributes(L"\\Windows\\cab absent.txt") == MISSING);
    WCHAR key[260], *p = key;
    for (const WCHAR *s = in(L"Software\\pico-pxa\\cab ", n, L""); (*p++ = *s++); ) ;
    line(L"a string", value(HKLM, key, L"where", &type) != MISSING && type == 1 && same((WCHAR *)got, in(L"\\Program Files\\cab ", n, L"\\big.bin")));
    line(L"one left as it is", value(HKLM, key, L"plain", &type) != MISSING && same((WCHAR *)got, L"%CE1%"));
    line(L"a number, set once", value(HKLM, key, L"number", &type) == 4 && type == 4 && *(DWORD *)got == 0x12345678);
    line(L"bytes", value(HKLM, key, L"bytes", &type) == 3 && type == 3 && got[0] == 1 && !got[1] && got[2] == 2);
    line(L"strings", value(HKLM, key, L"many", &type) == 38 && type == 7 && same((WCHAR *)got, L"\\My Documents") && same((WCHAR *)got + 14, L"two") && !((WCHAR *)got)[18]);
    line(L"a class", value(HKCR, L".pxc", 0, &type) != MISSING && same((WCHAR *)got, L"pxcfile"));
    line(L"in the list", value(HKLM, in(L"Software\\Apps\\pico-pxa ", n, L""), L"InstallDir", &type) != MISSING && same((WCHAR *)got, in(L"\\Program Files\\cab ", n, L"")));
    const WCHAR *lnk = in(L"\\Windows\\Programs\\cab\\", n, L".lnk");
    int ok = SHGetShortcutTarget(lnk, to, 260);
    line(L"a shortcut", ok && to[0] == '"' && same(to + 1, in(L"\\Program Files\\cab ", n, L"\\big.bin\"")));
}

/* ---- one after the other ---- */

static DWORD stage(void) {
    DWORD type, n = value(HKCU, KEY, L"stage", &type), v = n == 8 ? ((DWORD *)got)[0] : 0;
    if (v) bad = (int)((DWORD *)got)[1];
    RegDeleteKeyW(HKCU, KEY);
    return v;
}
static void next_stage(DWORD n) {
    HANDLE k;
    DWORD v[2] = { n, (DWORD)bad };
    if (RegCreateKeyExW(HKCU, KEY, 0, 0, 0, 0, 0, &k, 0)) return;
    RegSetValueExW(k, L"stage", 0, 3, v, 8);
    RegCloseKey(k);
}
static int proc(HWND h, DWORD message, DWORD w, int l) {
    if (message == 2) PostQuitMessage(0);       /* WM_DESTROY */
    return DefWindowProcW(h, message, w, l);
}
int WinMainCRTStartup(void) {
    WNDCLASS c = { .lpfnWndProc = proc, .name = L"cab" };
    RegisterClassW(&c);
    CreateWindowExW(0, L"cab", L"cab", 0x10000000, 0, 0, 100, 100, 0, 0, 0, 0);
    const DWORD n = stage(), count = sizeof names / sizeof *names;
    if (!n) {
        DWORD done;
        CreateDirectoryW(L"\\Windows", 0);
        HANDLE h = CreateFileW(L"\\Windows\\cab kept.txt", 0x40000000, 0, 0, 2, 0, 0);
        WriteFile(h, "old", 3, &done, 0);
        CloseHandle(h);
    } else if (n < 4) {
        installed(names[n - 1]);
        if (n < 3) line(L"a shortcut to the folder", attributes(in(L"\\Program Files\\cab ", names[n - 1], L"\\folder.lnk")) != MISSING);
    } else {
        line(L"nothing of it", attributes(in(L"\\Program Files\\cab ", names[n - 1], L"\\big.bin")) == MISSING);
        line(L"nor in the list", value(HKLM, in(L"Software\\Apps\\pico-pxa ", names[n - 1], L""), L"Instl", 0) == MISSING);
    }
    if (n == count) return bad;
    next_stage(n + 1);
    WCHAR here[260], *end = here;               /* the CABs are where this program is */
    GetModuleFileNameW(0, here, 260);
    for (WCHAR *p = here; *p; p++) if (*p == '\\') end = p + 1;
    *end = 0;
    if (n == 1) {                               /* by the system's program for it */
        PROCESS p;
        WCHAR options[260], *q = options;
        for (const WCHAR *s = L"/noui \""; *s; ) *q++ = *s++;
        for (const WCHAR *s = in(here, names[n], L".cab\""); (*q++ = *s++); ) ;
        line(L"wceload.exe", CreateProcessW(L"\\Windows\\wceload.exe", options, 0, 0, 0, 0, 0, 0, 0, &p));
    } else {
        EXECUTE e = { .size = sizeof e, .file = in(here, names[n], L".cab") };
        line(L"opened", ShellExecuteEx(&e));
    }
    MSG m;                                      /* it is asked to close, and so comes back */
    while (GetMessageW(&m, 0, 0, 0)) DispatchMessageW(&m);
    return bad;
}
