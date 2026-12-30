/*
 * pico-pxa: windows, messages, drawing, the keyboard and the mouse, as a program for Windows CE uses
 * them. First it checks itself: every line in the debug output ends with "ok" if it is right. Then a
 * window stays: the left button draws, the right one clears, keys show what they give; Escape or the
 * cross ends it. The exit code is the number of lines that are wrong. "window quick" does not stay.
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR;
typedef unsigned char BYTE;
typedef unsigned int DWORD, COLORREF;
typedef void *HANDLE, *HWND, *HDC, *HGDIOBJ, *HRGN;
typedef struct { int left, top, right, bottom; } RECT;
typedef struct { int x, y; } POINT;
typedef struct { HWND hwnd; DWORD message, wParam; int lParam; DWORD time; POINT pt; } MSG;
typedef int (*WNDPROC)(HWND, DWORD, DWORD, int);
typedef struct { DWORD style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HANDLE hInstance, hIcon, hCursor, hbrBackground; const WCHAR *menu, *name; } WNDCLASS;
typedef struct { HDC hdc; int fErase; RECT rcPaint; int a, b; BYTE c[32]; } PAINTSTRUCT;
typedef struct { DWORD size; int w, h; short planes, bpp; DWORD compression, bytes; int xm, ym; DWORD used, important, masks[3]; } BITMAPINFO;

void NKDbgPrintfW(const WCHAR *, ...);
int wsprintfW(WCHAR *, const WCHAR *, ...);
DWORD GetTickCount(void), GetLastError(void);
void Sleep(DWORD);
HANDLE CreateThread(void *, DWORD, DWORD (*)(void *), void *, DWORD, DWORD *);
DWORD WaitForSingleObject(HANDLE, DWORD);
int CloseHandle(HANDLE);
HANDLE LoadLibraryW(const WCHAR *);
void *GetProcAddressW(HANDLE, const WCHAR *);
unsigned RegisterClassW(const WNDCLASS *);
HWND CreateWindowExW(DWORD, const WCHAR *, const WCHAR *, DWORD, int, int, int, int, HWND, HANDLE, HANDLE, void *);
int DestroyWindow(HWND), ShowWindow(HWND, int), UpdateWindow(HWND), IsWindow(HWND), IsWindowVisible(HWND);
int DefWindowProcW(HWND, DWORD, DWORD, int);
int SetWindowPos(HWND, HWND, int, int, int, int, DWORD), MoveWindow(HWND, int, int, int, int, int);
int GetWindowRect(HWND, RECT *), GetClientRect(HWND, RECT *), ClientToScreen(HWND, POINT *);
int InvalidateRect(HWND, const RECT *, int), GetUpdateRect(HWND, RECT *, int);
HWND SetFocus(HWND), GetFocus(void), SetCapture(HWND), GetActiveWindow(void), WindowFromPoint(POINT);
int ReleaseCapture(void), SetForegroundWindow(HWND);
int SetWindowTextW(HWND, const WCHAR *), GetWindowTextW(HWND, WCHAR *, int);
int GetMessageW(MSG *, HWND, DWORD, DWORD), PeekMessageW(MSG *, HWND, DWORD, DWORD, DWORD), TranslateMessage(const MSG *), DispatchMessageW(const MSG *);
int PostMessageW(HWND, DWORD, DWORD, int), SendMessageW(HWND, DWORD, DWORD, int);
void PostQuitMessage(int);
DWORD SetTimer(HWND, DWORD, DWORD, void *);
int KillTimer(HWND, DWORD);
void keybd_event(BYTE, BYTE, DWORD, DWORD), mouse_event(DWORD, DWORD, DWORD, DWORD, DWORD);
int SetCursorPos(int, int), GetCursorPos(POINT *), GetSystemMetrics(int);
HDC BeginPaint(HWND, PAINTSTRUCT *), GetDC(HWND), CreateCompatibleDC(HDC);
int EndPaint(HWND, const PAINTSTRUCT *), ReleaseDC(HWND, HDC), DeleteDC(HDC);
HGDIOBJ CreateCompatibleBitmap(HDC, int, int), CreateDIBSection(HDC, const BITMAPINFO *, DWORD, void **, HANDLE, DWORD), CreateSolidBrush(COLORREF), CreatePen(int, int, COLORREF);
HGDIOBJ SelectObject(HDC, HGDIOBJ), GetStockObject(int);
int DeleteObject(HGDIOBJ);
int BitBlt(HDC, int, int, int, int, HDC, int, int, DWORD), StretchBlt(HDC, int, int, int, int, HDC, int, int, int, int, DWORD), PatBlt(HDC, int, int, int, int, DWORD);
int TransparentImage(HDC, int, int, int, int, HDC, int, int, int, int, COLORREF);
COLORREF GetPixel(HDC, int, int), SetPixel(HDC, int, int, COLORREF), SetTextColor(HDC, COLORREF), SetBkColor(HDC, COLORREF);
int FillRect(HDC, const RECT *, HANDLE), MoveToEx(HDC, int, int, POINT *), LineTo(HDC, int, int), Ellipse(HDC, int, int, int, int), Rectangle(HDC, int, int, int, int), Polygon(HDC, const POINT *, int);
int SetBkMode(HDC, int), DrawTextW(HDC, const WCHAR *, int, RECT *, DWORD), DrawEdge(HDC, RECT *, DWORD, DWORD);
int GetTextExtentExPointW(HDC, const WCHAR *, int, int, int *, int *, POINT *);
HRGN CreateRectRgn(int, int, int, int);
int CombineRgn(HRGN, HRGN, HRGN, int), PtInRegion(HRGN, int, int), GetRgnBox(HRGN, RECT *), SelectClipRgn(HDC, HRGN);

enum { WM_CREATE = 1, WM_DESTROY, WM_MOVE, WM_SIZE = 5, WM_ACTIVATE, WM_SETFOCUS, WM_KILLFOCUS, WM_PAINT = 0xf, WM_CLOSE, WM_QUIT = 0x12, WM_ERASEBKGND = 0x14,
       WM_SHOWWINDOW = 0x18, WM_KEYDOWN = 0x100, WM_KEYUP, WM_CHAR, WM_TIMER = 0x113, WM_MOUSEMOVE = 0x200, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_LBUTTONDBLCLK, WM_RBUTTONDOWN, WM_USER = 0x400 };
#define WS_VISIBLE 0x10000000u
#define WS_CHILD 0x40000000u
#define WS_POPUP 0x80000000u
#define WS_CAPTION 0xc00000u
#define WS_SYSMENU 0x80000u
#define SRCCOPY 0xcc0020
#define SRCINVERT 0x660046
#define BLACKNESS 0x42
#define PATCOPY 0xf00021
#define RGB(r, g, b) ((COLORREF)((r) | (g) << 8 | (b) << 16))

static int bad;
static void line(const WCHAR *what, int ok) {
    NKDbgPrintfW(L"%s: %s\r\n", what, ok ? L"ok" : L"WRONG");
    bad += !ok;
}
/* 5-6-5 keeps the upper bits: the lower ones may be anything */
static int near_to(COLORREF a, COLORREF b) { return !((a ^ b) & 0xf8fcf8); }

/* ---- what a window got ---- */

typedef struct { HWND h; DWORD message, wparam; int lparam; } note_t;
static note_t notes[200];
static int noted;
static RECT painted;
static int paints;
static COLORREF paper = RGB(255, 255, 0);
static int proc(HWND h, DWORD message, DWORD wparam, int lparam) {
    if (noted < 200) notes[noted++] = (note_t){ h, message, wparam, lparam };
    if (message == WM_PAINT) {
        PAINTSTRUCT ps;
        HANDLE b = CreateSolidBrush(paper);
        BeginPaint(h, &ps);
        painted = ps.rcPaint;
        paints++;
        FillRect(ps.hdc, &(RECT){ -500, -500, 500, 500 }, b);
        EndPaint(h, &ps);
        DeleteObject(b);
        return 0;
    }
    if (message == WM_USER + 1) return wparam * 2 + lparam;
    if (message == WM_USER + 2) { SendMessageW((HWND)wparam, WM_USER + 3, 0, 0); return 5; }
    if (message == WM_CLOSE) { PostQuitMessage(7); return 0; }
    return DefWindowProcW(h, message, wparam, lparam);
}
static int seen(HWND h, DWORD message) { for (int i = 0; i < noted; i++) if (notes[i].h == h && notes[i].message == message) return i; return -1; }
static note_t *got(HWND h, DWORD message) { int i = seen(h, message); static note_t none; return i < 0 ? &none : &notes[i]; }
static int order(HWND h, const DWORD *m) {      /* these, in this order; others may be between them */
    int at = 0;
    for (; *m; m++) { while (at < noted && (notes[at].h != h || notes[at].message != *m)) at++; if (at++ == noted) return 0; }
    return 1;
}
static void pump(void) {                        /* until there is nothing */
    MSG m;
    while (PeekMessageW(&m, 0, 0, 0, 1)) { TranslateMessage(&m); DispatchMessageW(&m); }
}
static HWND make(DWORD style, int x, int y, int w, int h, HWND parent) { return CreateWindowExW(0, L"pxa-test", L"a window", style, x, y, w, h, parent, 0, 0, 0); }
static COLORREF at(int x, int y) { HDC d = GetDC(0); COLORREF c = GetPixel(d, x, y); ReleaseDC(0, d); return c; }

/* ---- the checks ---- */

static void life(void) {
    WNDCLASS c = { .lpfnWndProc = proc, .name = L"pxa-test", .hbrBackground = GetStockObject(0), .cbWndExtra = 8 };
    line(L"a class", RegisterClassW(&c) && !RegisterClassW(&c));
    HWND h = make(WS_POPUP, 20, 30, 100, 80, 0);
    line(L"a window's first messages", order(h, (DWORD[]){ WM_CREATE, WM_SIZE, WM_MOVE, 0 }) && got(h, WM_SIZE)->lparam == (100 | 80 << 16) && got(h, WM_MOVE)->lparam == (20 | 30 << 16));
    line(L"not shown yet", IsWindow(h) && !IsWindowVisible(h) && at(50, 50) != RGB(255, 255, 0));
    noted = 0;
    ShowWindow(h, 5);
    UpdateWindow(h);
    line(L"shown", order(h, (DWORD[]){ WM_SHOWWINDOW, WM_ACTIVATE, WM_SETFOCUS, WM_ERASEBKGND, 0 }) && seen(h, WM_PAINT) >= 0 && IsWindowVisible(h));
    line(L"painted", near_to(at(20, 30), paper) && near_to(at(119, 109), paper) && !near_to(at(120, 109), paper) && !near_to(at(19, 30), paper));
    line(L"active, with the focus", GetActiveWindow() == h && GetFocus() == h);
    WCHAR text[20];
    SetWindowTextW(h, L"another");
    line(L"its text", GetWindowTextW(h, text, 20) == 7 && text[6] == 'r' && GetWindowTextW(h, text, 4) == 3 && !text[3]);
    HWND k = make(WS_CHILD | WS_VISIBLE, 10, 10, 20, 20, h);
    POINT p = { 0, 0 };
    ClientToScreen(k, &p);
    line(L"a child's place", p.x == 30 && p.y == 40);
    noted = 0;
    DestroyWindow(h);
    line(L"destroyed: the parent, then the child", seen(h, WM_DESTROY) >= 0 && seen(h, WM_DESTROY) < seen(k, WM_DESTROY) && !IsWindow(h) && !IsWindow(k));
    pump();
}

static void covering(void) {
    paper = RGB(255, 255, 0);
    HWND a = make(WS_POPUP | WS_VISIBLE, 40, 40, 120, 100, 0);
    pump();
    paper = RGB(0, 0, 255);
    HWND b = make(WS_POPUP | WS_VISIBLE, 100, 80, 120, 100, 0);
    pump();
    line(L"the second is above", near_to(at(90, 100), RGB(255, 255, 0)) && near_to(at(110, 100), RGB(0, 0, 255)) && near_to(at(210, 170), RGB(0, 0, 255)));
    HDC d = GetDC(a);
    PatBlt(d, 0, 0, 120, 100, BLACKNESS);
    ReleaseDC(a, d);
    line(L"drawing stays below it", !at(90, 100) && near_to(at(110, 100), RGB(0, 0, 255)));
    paper = RGB(0, 255, 0);
    paints = 0;
    SetWindowPos(b, 0, 130, 80, 0, 0, 1 | 4 | 0x10);            /* NOSIZE, NOZORDER, NOACTIVATE */
    pump();
    line(L"what it uncovers is painted, only that", paints == 1 && painted.left == 60 && painted.top == 40 && painted.right == 90 && painted.bottom == 100
        && near_to(at(110, 100), RGB(0, 255, 0)) && !at(90, 100));
    line(L"what it had goes along", near_to(at(140, 100), RGB(0, 0, 255)) && near_to(at(230, 170), RGB(0, 0, 255)));
    line(L"whose place", WindowFromPoint((POINT){ 140, 100 }) == b && WindowFromPoint((POINT){ 110, 100 }) == a);
    paints = 0;
    RECT r = { 5, 6, 15, 16 }, r2 = { 10, 10, 30, 12 };
    InvalidateRect(a, &r, 1);
    InvalidateRect(a, &r2, 1);
    GetUpdateRect(a, &r, 0);
    line(L"two invalid parts, one WM_PAINT", r.left == 5 && r.top == 6 && r.right == 30 && r.bottom == 16 && (pump(), paints == 1));
    SetWindowPos(a, 0, 0, 0, 0, 0, 1 | 2);                      /* to the top */
    pump();
    line(L"to the top", WindowFromPoint((POINT){ 140, 100 }) == a);
    paints = 0;
    DestroyWindow(a);
    pump();
    line(L"what a destroyed one leaves", paints == 1 && near_to(at(140, 100), RGB(0, 255, 0)));
    DestroyWindow(b);
}

static DWORD other(void *h) {
    DWORD n = SendMessageW(h, WM_USER + 1, 20, 2);              /* waits until the window's thread looks */
    PostMessageW(h, WM_USER + 4, n, 0);
    return n;
}
static int ticks;
static void messages(void) {
    HWND h = make(WS_POPUP | WS_VISIBLE, 0, 0, 50, 50, 0);
    MSG m;
    pump();
    noted = 0;
    PostMessageW(h, WM_USER, 1, 2);
    PostMessageW(h, WM_USER, 3, 4);
    line(L"posted ones wait", noted == 0 && PeekMessageW(&m, 0, 0, 0, 0) && m.wParam == 1 && PeekMessageW(&m, 0, 0, 0, 1) && m.wParam == 1);
    line(L"in their order", PeekMessageW(&m, 0, 0, 0, 1) && m.wParam == 3 && m.lParam == 4 && !PeekMessageW(&m, 0, WM_USER, WM_USER, 1));
    line(L"a sent one is a call", SendMessageW(h, WM_USER + 1, 20, 2) == 42 && noted == 1);
    HANDLE t = CreateThread(0, 0, other, h, 0, 0);
    while (GetMessageW(&m, 0, 0, 0) > 0 && m.message != WM_USER + 4) DispatchMessageW(&m);
    line(L"another thread's", m.wParam == 42 && !WaitForSingleObject(t, 5000));
    CloseHandle(t);
    DWORD start = GetTickCount();
    SetTimer(h, 5, 30, 0);
    for (ticks = 0; ticks < 3 && GetMessageW(&m, 0, 0, 0) > 0;) ticks += m.message == WM_TIMER && m.wParam == 5;
    DWORD took = GetTickCount() - start;
    KillTimer(h, 5);
    Sleep(40);
    line(L"a timer", took >= 88 && took < 150 && !PeekMessageW(&m, h, WM_TIMER, WM_TIMER, 1));
    PostMessageW(h, WM_CLOSE, 0, 0);
    while (GetMessageW(&m, 0, 0, 0) > 0) DispatchMessageW(&m);
    line(L"the end of the loop", m.message == WM_QUIT && m.wParam == 7);
    DestroyWindow(h);
}

static void input(void) {
    HWND a = make(WS_POPUP | WS_VISIBLE, 40, 40, 100, 100, 0), b = make(WS_POPUP | WS_VISIBLE, 160, 40, 100, 100, 0);
    HWND k = make(WS_CHILD | WS_VISIBLE, 10, 10, 30, 30, a);
    pump();
    noted = 0;
    SetCursorPos(60, 65);
    POINT p;
    GetCursorPos(&p);
    pump();
    line(L"the mouse moves over the child", p.x == 60 && p.y == 65 && got(k, WM_MOUSEMOVE)->lparam == (10 | 15 << 16) && seen(a, WM_MOUSEMOVE) < 0);
    SetCursorPos(110, 65);
    mouse_event(2, 0, 0, 0, 0);
    mouse_event(4, 0, 0, 0, 0);
    pump();
    line(L"a click", got(a, WM_LBUTTONDOWN)->lparam == (70 | 25 << 16) && got(a, WM_LBUTTONDOWN)->wparam == 1 && !got(a, WM_LBUTTONUP)->wparam && seen(a, WM_LBUTTONUP) > seen(a, WM_LBUTTONDOWN));
    line(L"it activates", GetActiveWindow() == a && seen(b, WM_ACTIVATE) >= 0 && seen(b, WM_KILLFOCUS) >= 0);
    noted = 0;
    SetCapture(a);
    SetCursorPos(200, 60);
    pump();
    line(L"captured", got(a, WM_MOUSEMOVE)->lparam == (160 | 20 << 16) && seen(b, WM_MOUSEMOVE) < 0);
    ReleaseCapture();
    noted = 0;
    SetFocus(a);
    keybd_event(0x10, 0, 0, 0);
    keybd_event('A', 0, 0, 0);
    keybd_event('A', 0, 2, 0);
    keybd_event(0x10, 0, 2, 0);
    keybd_event('1', 0, 0, 0);
    keybd_event('1', 0, 2, 0);
    pump();
    line(L"keys", got(a, WM_CHAR)->wparam == 'A' && order(a, (DWORD[]){ WM_KEYDOWN, WM_KEYDOWN, WM_CHAR, WM_KEYUP, WM_KEYUP, WM_KEYDOWN, WM_CHAR, WM_KEYUP, 0 }) && notes[seen(a, WM_KEYDOWN)].wparam == 0x10);
    DestroyWindow(a);
    DestroyWindow(b);
}

static void drawing(void) {
    HDC s = GetDC(0), d = CreateCompatibleDC(s);
    HGDIOBJ b = CreateCompatibleBitmap(s, 64, 48), was = SelectObject(d, b);
    PatBlt(d, 0, 0, 64, 48, BLACKNESS);
    HGDIOBJ red = CreateSolidBrush(RGB(255, 0, 0)), old = SelectObject(d, red);
    PatBlt(d, 8, 8, 16, 16, PATCOPY);
    line(L"a filled part", !GetPixel(d, 7, 8) && near_to(GetPixel(d, 8, 8), RGB(255, 0, 0)) && near_to(GetPixel(d, 23, 23), RGB(255, 0, 0)) && !GetPixel(d, 24, 23));
    BitBlt(d, 12, 8, 16, 16, d, 8, 8, SRCCOPY);
    line(L"a copy over itself", near_to(GetPixel(d, 8, 8), RGB(255, 0, 0)) && near_to(GetPixel(d, 27, 23), RGB(255, 0, 0)) && !GetPixel(d, 28, 8));
    BitBlt(d, 8, 8, 20, 16, d, 8, 8, SRCINVERT);
    line(L"exclusive or", !GetPixel(d, 8, 8) && !GetPixel(d, 27, 23));
    SetPixel(d, 0, 0, RGB(0, 255, 0));
    SetPixel(d, 1, 0, RGB(0, 0, 255));
    StretchBlt(d, 10, 10, 20, 10, d, 0, 0, 2, 1, SRCCOPY);
    StretchBlt(d, 40, 10, 5, 1, d, 0, 0, 2, 1, SRCCOPY);
    StretchBlt(d, 40, 12, 5, 1, d, 2, 0, -2, 1, SRCCOPY);
    line(L"and mirrored", near_to(GetPixel(d, 42, 10), RGB(0, 255, 0)) && near_to(GetPixel(d, 43, 10), RGB(0, 0, 255)) && near_to(GetPixel(d, 42, 12), RGB(0, 0, 255)) && near_to(GetPixel(d, 43, 12), RGB(0, 255, 0)));
    line(L"stretched", near_to(GetPixel(d, 10, 10), RGB(0, 255, 0)) && near_to(GetPixel(d, 19, 19), RGB(0, 255, 0)) && near_to(GetPixel(d, 20, 10), RGB(0, 0, 255)) && !GetPixel(d, 30, 10));

    void *bits = 0;
    BITMAPINFO i = { 40, 16, -8, 1, 24, 0, 0, 0, 0, 0, 0, { 0 } };
    HDC e = CreateCompatibleDC(s);
    HGDIOBJ dib = CreateDIBSection(s, &i, 0, &bits, 0, 0), dwas = SelectObject(e, dib);
    BYTE *p = bits;
    for (int y = 0; y < 8; y++) for (int x = 0; x < 16; x++, p += 3) { p[0] = 16 * x; p[1] = 32 * y; p[2] = 255; }
    BitBlt(d, 40, 30, 16, 8, e, 0, 0, SRCCOPY);
    line(L"from 24 bits", near_to(GetPixel(d, 40, 30), RGB(255, 0, 0)) && near_to(GetPixel(d, 55, 37), RGB(255, 224, 240)));
    BitBlt(e, 0, 0, 1, 1, d, 1, 0, SRCCOPY);
    line(L"and to them", (p = bits, p[0] >= 0xf8 && !p[1] && !p[2]));
    PatBlt(e, 4, 0, 4, 8, BLACKNESS);
    PatBlt(d, 40, 30, 16, 8, BLACKNESS);
    SelectObject(d, CreateSolidBrush(RGB(0, 255, 0)));
    PatBlt(d, 40, 30, 16, 8, PATCOPY);
    TransparentImage(d, 40, 30, 16, 8, e, 0, 0, 16, 8, 0);
    line(L"transparent", near_to(GetPixel(d, 45, 33), RGB(0, 255, 0)) && near_to(GetPixel(d, 50, 30), RGB(255, 0, 160)));
    DeleteObject(SelectObject(d, old));
    SelectObject(e, dwas);
    DeleteDC(e);
    DeleteObject(dib);

    PatBlt(d, 0, 0, 64, 48, BLACKNESS);
    HGDIOBJ pen = CreatePen(0, 1, RGB(255, 255, 255)), pwas = SelectObject(d, pen);
    MoveToEx(d, 2, 2, 0);
    LineTo(d, 12, 7);
    line(L"a line, without its last point", GetPixel(d, 2, 2) && GetPixel(d, 11, 7) + GetPixel(d, 11, 6) && !GetPixel(d, 12, 7));
    HGDIOBJ w = SelectObject(d, GetStockObject(5));
    Rectangle(d, 20, 20, 30, 30);
    line(L"a frame", GetPixel(d, 20, 20) && GetPixel(d, 29, 29) && !GetPixel(d, 25, 25) && !GetPixel(d, 30, 30));
    SelectObject(d, red);
    SelectClipRgn(d, CreateRectRgn(0, 0, 40, 48));
    Ellipse(d, 30, 10, 50, 30);
    line(L"half an ellipse", near_to(GetPixel(d, 38, 20), RGB(255, 0, 0)) && GetPixel(d, 42, 20) == ~0u && !GetPixel(d, 31, 11));
    SelectClipRgn(d, 0);
    line(L"the other half is not there", !GetPixel(d, 42, 20));
    SelectObject(d, w);
    SelectObject(d, pwas);
    DeleteObject(pen);

    PatBlt(d, 0, 0, 64, 48, BLACKNESS);
    SetTextColor(d, RGB(255, 255, 255));
    SetBkMode(d, 1);
    RECT r = { 4, 4, 60, 40 };
    int h = DrawTextW(d, L"WiW", -1, &r, 0), left = 64, right = 0, bottom = 0, n = 0, each[3];
    POINT size;
    GetTextExtentExPointW(d, L"WiW", 3, 1000, &n, each, &size);
    for (int y = 0; y < 48; y++) for (int x = 0; x < 64; x++) if (GetPixel(d, x, y)) { if (x < left) left = x; if (x > right) right = x; if (y > bottom) bottom = y; }
    line(L"a text", left >= 4 && right < 4 + size.x && right > size.x / 2 && bottom < 4 + size.y && h == size.y && n == 3 && each[2] == size.x && each[1] - each[0] < each[0]);
    SelectObject(d, was);
    DeleteDC(d);
    DeleteObject(b);
    DeleteObject(red);
    ReleaseDC(0, s);

    HRGN x = CreateRectRgn(0, 0, 20, 20), y = CreateRectRgn(5, 5, 15, 15), z = CreateRectRgn(0, 0, 0, 0);
    line(L"regions", CombineRgn(z, x, y, 4) == 3 && !PtInRegion(z, 10, 10) && PtInRegion(z, 2, 10) && GetRgnBox(z, &r) == 3 && r.right == 20 && CombineRgn(z, x, y, 1) == 2 && GetRgnBox(z, &r) == 2 && r.left == 5);
    DeleteObject(x); DeleteObject(y); DeleteObject(z);
}

typedef struct { DWORD w, h; int x, y; DWORD bpp, format; } GXDP;
static void gapi(void) {
    HANDLE gx = LoadLibraryW(L"\\Windows\\gx.dll");
    int (*open)(HWND, DWORD) = GetProcAddressW(gx, L"?GXOpenDisplay@@YAHPAUHWND__@@K@Z");
    unsigned short *(*begin)(void) = GetProcAddressW(gx, L"?GXBeginDraw@@YAPAXXZ");
    int (*end)(void) = GetProcAddressW(gx, L"?GXEndDraw@@YAHXZ"), (*close)(void) = GetProcAddressW(gx, L"?GXCloseDisplay@@YAHXZ");
    void (*what)(GXDP *) = GetProcAddressW(gx, L"?GXGetDisplayProperties@@YA?AUGXDisplayProperties@@XZ");
    line(L"gx.dll", open && begin && end && close && what && !GetProcAddressW(gx, L"no such name") && !LoadLibraryW(L"nothing.dll"));
    if (bad) return;
    HWND h = make(WS_POPUP, 0, 0, GetSystemMetrics(0), GetSystemMetrics(1), 0);
    open(h, 1);                                 /* ScummVM shows its window after that */
    ShowWindow(h, 5);
    pump();
    GXDP p;
    what(&p);
    unsigned short *s = begin();
    s[p.y / 2 * 7 + 9] = 0xf81f;
    end();
    line(L"a pixel with GAPI", p.w == (DWORD)GetSystemMetrics(0) && p.h == (DWORD)GetSystemMetrics(1) && p.x == 2 && p.bpp == 16 && p.format & 0x80 && near_to(at(9, 7), RGB(255, 0, 255)));
    /* The pointer's shapes are for run.sh: such a game has its own arrow, a window over it has not */
    NKDbgPrintfW(L"over GAPI\r\n");
    SetCursorPos(52, 50);
    pump();
    HWND o = make(WS_POPUP | WS_VISIBLE, 100, 100, 50, 50, 0);
    SetCursorPos(120, 120);
    pump();
    NKDbgPrintfW(L"over a window\r\n");
    SetCursorPos(50, 50);
    pump();
    NKDbgPrintfW(L"over GAPI\r\n");
    DestroyWindow(o);
    close();
    DestroyWindow(h);
}

static void speed(void) {
    HDC s = GetDC(0), d = CreateCompatibleDC(s);
    int w = GetSystemMetrics(0), h = GetSystemMetrics(1);
    HGDIOBJ b = CreateCompatibleBitmap(s, w, h), was = SelectObject(d, b);
    DWORD t = GetTickCount();
    for (int i = 0; i < 20; i++) PatBlt(s, 0, 0, w, h, i & 1 ? BLACKNESS : 0xff0062);
    DWORD t1 = GetTickCount();
    for (int i = 0; i < 20; i++) BitBlt(d, 0, 0, w, h, s, 0, 0, SRCCOPY);
    DWORD t2 = GetTickCount();
    NKDbgPrintfW(L"20 screens filled: %u ms, copied to a bitmap: %u ms\r\n", t1 - t, t2 - t1);
    SelectObject(d, was);
    DeleteDC(d);
    DeleteObject(b);
    ReleaseDC(0, s);
}

/* ---- the window that stays ---- */

static WCHAR typed[24] = L"";
static POINT last;
static int show(HWND h, DWORD message, DWORD wparam, int lparam) {
    POINT p = { (short)lparam, lparam >> 16 };
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        WCHAR s[80];
        RECT r, box = { 8, 8, 0, 26 };
        GetClientRect(h, &r);
        HDC d = BeginPaint(h, &ps);
        for (int i = 0; i < 8; i++) {           /* the colours */
            HANDLE b = CreateSolidBrush(RGB(i & 4 ? 255 : 0, i & 2 ? 255 : 0, i & 1 ? 255 : 0));
            FillRect(d, &(RECT){ 8 + i * 16, 30, 24 + i * 16, 46 }, b);
            DeleteObject(b);
        }
        for (int i = 0; i < 128; i++) for (int k = 0; k < 3; k++) {     /* and how they get darker */
            HANDLE b = CreateSolidBrush((COLORREF)(i * 2) << k * 8);
            FillRect(d, &(RECT){ 8 + i, 48 + k * 6, 9 + i, 54 + k * 6 }, b);
            DeleteObject(b);
        }
        HANDLE pen = CreatePen(0, 1, RGB(0, 0, 160)), brush = CreateSolidBrush(RGB(255, 200, 0)), pw = SelectObject(d, pen), bw = SelectObject(d, brush);
        Ellipse(d, 150, 30, 186, 66);
        Polygon(d, (POINT[]){ { 194, 65 }, { 212, 30 }, { 230, 65 } }, 3);
        SelectObject(d, pw);
        SelectObject(d, bw);
        DeleteObject(pen);
        DeleteObject(brush);
        box.right = r.right - 8;
        if (bad) wsprintfW(s, L"%d checks are WRONG", bad); else wsprintfW(s, L"All checks are right");
        SetBkMode(d, 1);
        SetTextColor(d, bad ? RGB(255, 0, 0) : RGB(0, 128, 0));
        DrawTextW(d, s, -1, &box, 0);
        SetTextColor(d, 0);
        box = (RECT){ 8, 72, r.right - 8, 90 };
        DrawEdge(d, &box, 10, 15);
        box.left += 4;
        DrawTextW(d, *typed ? typed : L"Type something", -1, &box, 4 | 0x20);
        box = (RECT){ 8, 94, r.right - 8, r.bottom };
        DrawTextW(d, L"The left button draws, the right one clears. Escape or the cross ends the program.", -1, &box, 0x10);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: last = p; SetCapture(h); return 0;
    case WM_LBUTTONUP: ReleaseCapture(); return 0;
    case WM_MOUSEMOVE:
        if (wparam & 1) {
            HDC d = GetDC(h);
            HANDLE pen = CreatePen(0, 2, RGB(255, 0, 0)), pw = SelectObject(d, pen);
            MoveToEx(d, last.x, last.y, 0);
            LineTo(d, p.x, p.y);
            SelectObject(d, pw);
            DeleteObject(pen);
            ReleaseDC(h, d);
            last = p;
        }
        return 0;
    case WM_RBUTTONDOWN: InvalidateRect(h, 0, 1); return 0;
    case WM_KEYDOWN: if (wparam == 0x1b) PostQuitMessage(0); return 0;
    case WM_CHAR: {
        int n = 0;
        while (typed[n]) n++;
        if (wparam == 8) { if (n) typed[n - 1] = 0; }
        else if (wparam >= 32) { if (n == 23) n = 0; typed[n] = wparam; typed[n + 1] = 0; }
        InvalidateRect(h, &(RECT){ 8, 72, 1000, 90 }, 1);
        return 0;
    }
    case WM_CLOSE: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, message, wparam, lparam);
}

int WinMainCRTStartup(HANDLE instance, HANDLE before, const WCHAR *args) {
    life();
    covering();
    messages();
    input();
    drawing();
    gapi();
    speed();
    NKDbgPrintfW(L"%d wrong\r\n", bad);
    if (args[0] == 'q') return bad;
    WNDCLASS c = { .lpfnWndProc = show, .name = L"pxa-show", .hbrBackground = GetStockObject(0) };
    RegisterClassW(&c);
    CreateWindowExW(0, L"pxa-show", L"pico-pxa", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, 0, 0, GetSystemMetrics(0), GetSystemMetrics(1), 0, 0, 0, 0);
    MSG m;
    while (GetMessageW(&m, 0, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return bad;
}
