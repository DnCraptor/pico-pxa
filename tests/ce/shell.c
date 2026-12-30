/*
 * pico-pxa: what a file manager needs, found with Total Commander 2.51: the icons and the names of kinds of
 * files, shortcuts, and to start another program. Every line ends with "ok" if it is right.
 *   shell           the checks. Then it starts itself in all the ways there are, one after the other:
 *   shell opened "\a shell test.pxt"       by the shortcut to a file of a kind that is its own; then the first again
 *   shell last      by its name alone, from the first, which has ended by itself and does not come back
 * What they tell each other is in the registry. The exit code is the number of lines that are not right.
 * SPDX-License-Identifier: MIT
 */
#include "user.h"

typedef struct { HANDLE icon; int index; DWORD attributes; WCHAR name[260], type[80]; } FILEINFO;
typedef struct { DWORD size, mask; HWND owner; const WCHAR *verb, *file, *args, *folder; int show; DWORD instance; void *list; const WCHAR *class; HANDLE key; DWORD hot; HANDLE icon, process; } EXECUTE;
typedef struct { HANDLE process, thread; DWORD process_id, thread_id; } PROCESS;

DWORD SHGetFileInfo(const WCHAR *, DWORD, FILEINFO *, DWORD, DWORD), ExtractIconExW(const WCHAR *, int, HANDLE *, HANDLE *, DWORD);
int SHCreateShortcut(const WCHAR *, const WCHAR *), SHGetShortcutTarget(const WCHAR *, WCHAR *, int), ShellExecuteEx(EXECUTE *), DestroyIcon(HANDLE);
int CreateProcessW(const WCHAR *, const WCHAR *, void *, void *, int, DWORD, void *, const WCHAR *, void *, PROCESS *), GetExitCodeProcess(HANDLE, DWORD *);
DWORD WaitForSingleObject(HANDLE, DWORD), GetLastError(void), GetFileAttributesW(const WCHAR *), CharLowerBuffW(WCHAR *, DWORD), CharUpperBuffW(WCHAR *, DWORD);
const WCHAR *GetCommandLineW(void);
HANDLE CreateFileW(const WCHAR *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
int WriteFile(HANDLE, const void *, DWORD, DWORD *, void *), CloseHandle(HANDLE), DeleteFileW(const WCHAR *), CreateDirectoryW(const WCHAR *, void *), RemoveDirectoryW(const WCHAR *);
int RegCreateKeyExW(HANDLE, const WCHAR *, DWORD, WCHAR *, DWORD, DWORD, void *, HANDLE *, DWORD *), RegOpenKeyExW(HANDLE, const WCHAR *, DWORD, DWORD, HANDLE *), RegCloseKey(HANDLE), RegDeleteKeyW(HANDLE, const WCHAR *);
int RegSetValueExW(HANDLE, const WCHAR *, DWORD, DWORD, const void *, DWORD), RegQueryValueExW(HANDLE, const WCHAR *, DWORD *, DWORD *, void *, DWORD *);
int ImageList_Draw(HANDLE, int, HDC, int, int, DWORD), ImageList_GetImageCount(HANDLE), ImageList_Destroy(HANDLE), DrawIconEx(HDC, int, int, HANDLE, int, int, DWORD, HANDLE, DWORD);
HANDLE CreateCompatibleDC(HDC), CreateCompatibleBitmap(HDC, int, int), SelectObject(HDC, HANDLE);
int DeleteDC(HDC), DeleteObject(HANDLE), EnumFontFamiliesW(HDC, const WCHAR *, void *, int);
void PostQuitMessage(int);

#define HKCR ((HANDLE)0x80000000)
#define HKCU ((HANDLE)0x80000001)
#define FOLDER L"\\a shell folder"
#define FILE_ L"\\a shell test.pxt"
#define LINK L"\\a shell test.lnk"
#define NONE_ L"\\a shell test.exe"
#define KEY L"Software\\pico-pxa\\shell"
#define SELF L"\\shell.exe"
enum { SMALL = 1, GIVEN = 0x10, ICON = 0x100, NAME = 0x200, TYPE = 0x400, INDEX = 0x4000 };

/* ---- what the program tells the next one ---- */

static DWORD stage(void) {                      /* read once: a chain that has broken off does not confuse the next */
    HANDLE k;
    DWORD v[2] = { 0, 0 }, size = 8;
    if (RegOpenKeyExW(HKCU, KEY, 0, 0, &k)) return 0;
    RegQueryValueExW(k, L"stage", 0, 0, v, &size);
    RegCloseKey(k);
    RegDeleteKeyW(HKCU, KEY);
    bad = (int)v[1];
    return v[0];
}
static void next_stage(DWORD n) {
    HANDLE k;
    DWORD v[2] = { n, (DWORD)bad };
    if (RegCreateKeyExW(HKCU, KEY, 0, 0, 0, 0, 0, &k, 0)) return;
    RegSetValueExW(k, L"stage", 0, 3, v, 8);
    RegCloseKey(k);
}
static void set_class(const WCHAR *key, const WCHAR *value) {
    HANDLE k;
    int n = 0;
    while (value[n++]) { }
    if (RegCreateKeyExW(HKCR, key, 0, 0, 0, 0, 0, &k, 0)) return;
    RegSetValueExW(k, 0, 0, 1, value, n * 2);
    RegCloseKey(k);
}
static void put(const WCHAR *name, const char *s, DWORD n) {
    DWORD done;
    HANDLE f = CreateFileW(name, 0x40000000, 0, 0, 2, 0, 0);
    WriteFile(f, s, n, &done, 0);
    CloseHandle(f);
}
static void away(void) {
    DeleteFileW(FILE_);
    DeleteFileW(LINK);
    DeleteFileW(NONE_);
    RemoveDirectoryW(FOLDER);
    RegDeleteKeyW(HKCR, L".pxt");
    RegDeleteKeyW(HKCR, L"pxafile");
}

/* ---- icons ---- */

static HDC dc;
static int looks(HANDLE list, int i, HANDLE icon, int size, COLORREF colour) {          /* below that colour, above what was there */
    FillRect(dc, &(RECT){ 0, 0, 40, 40 }, GetSysColorBrush(0x40000000 | 5));            /* white */
    if (icon) DrawIconEx(dc, 0, 0, icon, 0, 0, 0, 0, 3); else ImageList_Draw(list, i, dc, 0, 0, 1);
    return GetPixel(dc, 1, 1) == 0xffffff && GetPixel(dc, size - 1, size / 2 - 1) == 0xffffff && GetPixel(dc, 1, size / 2) == colour && GetPixel(dc, size - 1, size - 1) == colour && GetPixel(dc, size + 1, size - 1) == 0xffffff;
}
static void icons(void) {
    static FILEINFO f, g;
    HDC screen = GetDC(0);
    HANDLE bitmap = CreateCompatibleBitmap(screen, 40, 40), was;
    dc = CreateCompatibleDC(screen);
    was = SelectObject(dc, bitmap);
    HANDLE large = (HANDLE)SHGetFileInfo(FOLDER, 0, &f, sizeof f, INDEX | NAME | TYPE), small = (HANDLE)SHGetFileInfo(FOLDER, 0, &g, sizeof g, INDEX | SMALL);
    const int folder = f.index;
    line(L"the system's lists", large && small && large != small && folder == g.index && same(f.name, L"a shell folder") && same(f.type, L"File Folder"));
    SHGetFileInfo(FILE_, 0, &f, sizeof f, INDEX | TYPE);
    const int document = f.index;
    line(L"a file of no kind", document != folder && same(f.type, L"PXT File"));
    line(L"a file that is not there", !SHGetFileInfo(L"\\nothing.pxt", 0, &f, sizeof f, INDEX) && SHGetFileInfo(L"nothing", 0x10, &f, sizeof f, INDEX | GIVEN) && f.index == folder);
    SHGetFileInfo(SELF, 0, &f, sizeof f, INDEX | ICON | TYPE | NAME);
    line(L"a program's icon", f.index != folder && f.index != document && looks(large, f.index, 0, 32, 0xff0000) && looks(small, f.index, 0, 16, 0xff) && same(f.type, L"Application") && same(f.name, L"shell.exe"));
    line(L"by itself", f.icon && looks(0, 0, f.icon, 32, 0xff0000) && DestroyIcon(f.icon));
    const int own = f.index, n = ImageList_GetImageCount(large);
    SHGetFileInfo(SELF, 0, &g, sizeof g, INDEX | SMALL);
    line(L"it is there once", g.index == own && ImageList_GetImageCount(large) == n);
    ImageList_Destroy(large);
    line(L"the lists are not the program's", ImageList_GetImageCount(large) == n);
    set_class(L".pxt", L"pxafile");
    set_class(L"pxafile", L"A test of pico-pxa");
    set_class(L"pxafile\\DefaultIcon", L"\\shell.exe,-7");
    SHGetFileInfo(FILE_, 0, &f, sizeof f, INDEX | TYPE);
    line(L"a kind of its own", f.index != document && looks(small, f.index, 0, 16, 0xff) && same(f.type, L"A test of pico-pxa"));
    HANDLE a = 0, b = 0;
    line(L"icons out of a file", ExtractIconExW(SELF, -1, 0, 0, 0) == 1 && ExtractIconExW(SELF, 0, &a, &b, 1) && looks(0, 0, a, 32, 0xff0000) && looks(0, 0, b, 16, 0xff) && DestroyIcon(a) && DestroyIcon(b));
    line(L"or not", !ExtractIconExW(SELF, 1, &a, &b, 1) && !a && !b && !ExtractIconExW(NONE_, 0, &a, 0, 1) && !ExtractIconExW(L"\\nothing.exe", 0, &a, 0, 1));
    SelectObject(dc, was);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(0, screen);
}

/* ---- the rest ---- */

static int faces, sizes;
static int one_font(const int *f, const int *metric, DWORD type, int param) {           /* a LOGFONT: five numbers, eight bytes, the name */
    if (param) sizes += *metric > 0 && same((const WCHAR *)(f + 7), L"Tahoma"); else faces++;
    return 1;
}
static void others(void) {
    WCHAR s[40] = L"\\ПриветWORLD";
    line(L"some letters", CharLowerBuffW(s, 4) == 4 && same(s, L"\\приветWORLD") && CharUpperBuffW(s + 1, 2) == 2 && same(s, L"\\ПРиветWORLD"));
    HDC screen = GetDC(0);
    EnumFontFamiliesW(screen, 0, one_font, 0);
    EnumFontFamiliesW(screen, L"Tahoma", one_font, 1);
    ReleaseDC(0, screen);
    line(L"the fonts", faces == 2 && sizes >= 2);
    line(L"a shortcut", SHCreateShortcut(LINK, FILE_) && !SHCreateShortcut(LINK, SELF) && SHGetShortcutTarget(LINK, s, 40) && same(s, FILE_) && !SHGetShortcutTarget(LINK, s, 5) && !SHGetShortcutTarget(FILE_, s, 40));
}

/* ---- to start a program ---- */

static int asked;
static int frame(HWND h, DWORD message, DWORD wparam, int lparam) {
    if (message == WM_CLOSE && !asked++) return 0;      /* not yet */
    if (message == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(h, message, wparam, lparam);
}
static int start(const WCHAR *name, const WCHAR *args, PROCESS *p) { return CreateProcessW(name, args, 0, 0, 0, 0, 0, 0, 0, p); }
static void starts(void) {
    EXECUTE e = { .size = sizeof e, .mask = 0x400, .file = L"\\nothing.exe" };          /* no message box */
    PROCESS p = { 0 };
    DWORD code = 1;
    MSG m;
    WNDCLASS c = { .lpfnWndProc = frame, .name = L"pxa-shell", .hbrBackground = (HANDLE)6 };
    line(L"a program that is not there", !start(L"\\nothing.exe", 0, &p) && GetLastError() == 2 && !ShellExecuteEx(&e) && GetLastError() == 2 && e.instance == 2);
    line(L"what is no program", !start(NONE_, 0, &p) && GetLastError() == 193);
    e.file = FILE_;
    line(L"a file that no program opens", !ShellExecuteEx(&e) && GetLastError() == 1155 && e.instance == 31);
    set_class(L"pxafile\\Shell\\Open\\Command", L"\"\\shell.exe\" opened %1");

    RegisterClassW(&c);
    HWND h = CreateWindowExW(0, L"pxa-shell", L"shell", WS_VISIBLE, 0, 30, 200, 100, 0, 0, 0, 0);
    line(L"started", start(SELF, L"never", &p) && p.process && p.thread && !WaitForSingleObject(p.process, ~0u) && GetExitCodeProcess(p.process, &code) && !code && CloseHandle(p.process) && CloseHandle(p.thread));
    line(L"one is enough", !start(SELF, L"never", 0) && GetLastError() == 8);
    while (!asked && GetMessageW(&m, 0, 0, 0)) DispatchMessageW(&m);
    e = (EXECUTE){ .size = sizeof e, .mask = 0x440, .file = LINK, .owner = h, .show = 5 };
    line(L"it stays, and opens a file", asked == 1 && IsWindow(h) && ShellExecuteEx(&e) && e.instance > 32 && e.process && CloseHandle(e.process));
    next_stage(1);
    while (GetMessageW(&m, 0, 0, 0)) DispatchMessageW(&m);
    line(L"asked to close", asked == 2 && !IsWindow(h));
    next_stage(1);
}

int WinMainCRTStartup(HANDLE instance, HANDLE prev, const WCHAR *args) {
    const DWORD now = stage();
    if (args[0] == 'l') {
        line(L"by its name alone", now == 3 && same(args, L"last") && same(GetCommandLineW(), args));
        away();
        NKDbgPrintfW(L"%d wrong\r\n", bad);
    } else if (args[0]) {
        line(L"the program that opens it", now == 1 && same(args, L"opened \"" FILE_ L"\"") && !GetActiveWindow());
        next_stage(2);
    } else if (now) {
        line(L"the first one again", now == 2);
        line(L"started without a window", start(L"shell", L"last", 0));
        next_stage(3);
    } else {
        away();
        CreateDirectoryW(FOLDER, 0);
        put(FILE_, "a test", 6);
        put(NONE_, "MZ this is no program, whatever its name says. It is longer than a header.", 74);
        icons();
        others();
        starts();
    }
    return bad;
}
