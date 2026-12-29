/*
 * pico-pxa: what dialog.c and common.c share: the declarations of COREDLL's windows, dialogs and menus, and what
 * the tests do with them - keys, clicks, a line "ok" or "WRONG" for each check.
 * SPDX-License-Identifier: MIT
 */
#define HELP static __attribute__((unused))

typedef unsigned short WCHAR;
typedef unsigned char BYTE;
typedef unsigned int DWORD, COLORREF;
typedef void *HANDLE, *HWND, *HDC, *HMENU;
typedef struct { int left, top, right, bottom; } RECT;
typedef struct { int x, y; } POINT;
typedef struct { HWND hwnd; DWORD message, wParam; int lParam; DWORD time; POINT pt; } MSG;
typedef int (*WNDPROC)(HWND, DWORD, DWORD, int);
typedef struct { DWORD style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HANDLE hInstance, hIcon, hCursor, hbrBackground; const WCHAR *menu, *name; } WNDCLASS;
typedef struct { DWORD type, id, item, action, state; HWND hwnd; HDC hdc; RECT rc; DWORD data; } DRAWITEMSTRUCT;
typedef struct { DWORD type, id, item, w, h, data; } MEASUREITEMSTRUCT;
typedef struct { DWORD size, mask; int min, max; DWORD page; int pos, track; } SCROLLINFO;
typedef struct { DWORD size, mask, type, state, id; HMENU sub; HANDLE on, off; DWORD data; WCHAR *text; DWORD cch; } MENUITEMINFO;

void NKDbgPrintfW(const WCHAR *, ...);
int wsprintfW(WCHAR *, const WCHAR *, ...);
void *memcpy(void *, const void *, unsigned);
unsigned RegisterClassW(const WNDCLASS *);
HWND CreateWindowExW(DWORD, const WCHAR *, const WCHAR *, DWORD, int, int, int, int, HWND, HANDLE, HANDLE, void *);
int DestroyWindow(HWND), ShowWindow(HWND, int), UpdateWindow(HWND), IsWindow(HWND), IsWindowVisible(HWND), IsWindowEnabled(HWND), EnableWindow(HWND, int);
int DefWindowProcW(HWND, DWORD, DWORD, int), CallWindowProcW(WNDPROC, HWND, DWORD, DWORD, int);
int SetWindowLongW(HWND, int, int), GetWindowLongW(HWND, int), GetClassNameW(HWND, WCHAR *, int);
int GetWindowRect(HWND, RECT *), GetClientRect(HWND, RECT *), MapWindowPoints(HWND, HWND, POINT *, int), MoveWindow(HWND, int, int, int, int, int);
HWND SetFocus(HWND), GetFocus(void), GetActiveWindow(void), GetWindow(HWND, DWORD), GetParent(HWND);
int SetWindowTextW(HWND, const WCHAR *), GetWindowTextW(HWND, WCHAR *, int);
int GetMessageW(MSG *, HWND, DWORD, DWORD), PeekMessageW(MSG *, HWND, DWORD, DWORD, DWORD), TranslateMessage(const MSG *), DispatchMessageW(const MSG *);
int SendMessageW(HWND, DWORD, DWORD, int);
void keybd_event(BYTE, BYTE, DWORD, DWORD), mouse_event(DWORD, DWORD, DWORD, DWORD, DWORD);
int SetCursorPos(int, int), GetSystemMetrics(int);
HDC GetDC(HWND);
int ReleaseDC(HWND, HDC), FillRect(HDC, const RECT *, HANDLE);
HANDLE GetSysColorBrush(int);
COLORREF GetPixel(HDC, int, int), GetSysColor(int);
HANDLE FindResourceW(HANDLE, const WCHAR *, const WCHAR *), LoadResource(HANDLE, HANDLE), LocalAlloc(DWORD, DWORD);
HWND CreateDialogIndirectParamW(HANDLE, const void *, HWND, WNDPROC, int), GetDlgItem(HWND, int), GetNextDlgTabItem(HWND, HWND, int), GetNextDlgGroupItem(HWND, HWND, int);
int DialogBoxIndirectParamW(HANDLE, const void *, HWND, WNDPROC, int), EndDialog(HWND, int), GetDlgCtrlID(HWND), SendDlgItemMessageW(HWND, int, DWORD, DWORD, int);
int SetDlgItemTextW(HWND, int, const WCHAR *), GetDlgItemTextW(HWND, int, WCHAR *, int), SetDlgItemInt(HWND, int, DWORD, int), CheckRadioButton(HWND, int, int, int);
DWORD GetDlgItemInt(HWND, int, int *, int);
int IsDialogMessageW(HWND, MSG *), MapDialogRect(HWND, RECT *), MessageBoxW(HWND, const WCHAR *, const WCHAR *, DWORD);
HMENU LoadMenuW(HANDLE, const WCHAR *), GetSubMenu(HMENU, int), CreatePopupMenu(void);
int AppendMenuW(HMENU, DWORD, DWORD, const WCHAR *), InsertMenuW(HMENU, DWORD, DWORD, DWORD, const WCHAR *), DeleteMenu(HMENU, DWORD, DWORD), DestroyMenu(HMENU);
int EnableMenuItem(HMENU, DWORD, DWORD), GetMenuItemInfoW(HMENU, DWORD, int, MENUITEMINFO *), TrackPopupMenuEx(HMENU, DWORD, int, int, HWND, void *);
DWORD CheckMenuItem(HMENU, DWORD, DWORD);
int CheckMenuRadioItem(HMENU, DWORD, DWORD, DWORD, DWORD);
int SetScrollInfo(HWND, int, const SCROLLINFO *, int), GetScrollInfo(HWND, int, SCROLLINFO *), ScrollWindowEx(HWND, int, int, const RECT *, const RECT *, HANDLE, RECT *, DWORD), ValidateRect(HWND, const RECT *), GetUpdateRect(HWND, RECT *, int);
int OpenClipboard(HWND), CloseClipboard(void), EmptyClipboard(void), IsClipboardFormatAvailable(DWORD), CreateCaret(HWND, HANDLE, int, int), ShowCaret(HWND), SetCaretPos(int, int), GetCaretPos(POINT *), DestroyCaret(void);
HANDLE SetClipboardData(DWORD, HANDLE), GetClipboardData(DWORD);

enum { WM_CREATE = 1, WM_DESTROY, WM_CLOSE = 0x10, WM_DRAWITEM = 0x2b, WM_MEASUREITEM, WM_KEYDOWN = 0x100, WM_KEYUP, WM_CHAR, WM_INITDIALOG = 0x110, WM_COMMAND, WM_TIMER = 0x113, WM_HSCROLL, WM_VSCROLL,
       WM_INITMENUPOPUP = 0x117, WM_MENUSELECT = 0x11f, WM_ENTERIDLE = 0x121, WM_CTLCOLOREDIT = 0x133, WM_LBUTTONDOWN = 0x201, WM_LBUTTONUP, WM_RBUTTONDOWN = 0x204, WM_COPY = 0x301, WM_PASTE };
enum { VK_BACK = 8, VK_TAB, VK_RETURN = 13, VK_SHIFT = 16, VK_CONTROL, VK_MENU, VK_ESCAPE = 27, VK_SPACE = 32, VK_NEXT = 34, VK_END, VK_HOME, VK_LEFT, VK_UP, VK_RIGHT, VK_DOWN, VK_F4 = 0x73 };
enum { BM_GETCHECK = 0xf0, BM_SETCHECK, BM_CLICK = 0xf5, EM_GETSEL = 0xb0, EM_SETSEL, EM_GETLINECOUNT = 0xba, EM_LINEINDEX, EM_REPLACESEL = 0xc2, EM_GETLINE = 0xc4, EM_LIMITTEXT, EM_CANUNDO, EM_UNDO,
       LB_ADDSTRING = 0x180, LB_INSERTSTRING, LB_DELETESTRING, LB_SETSEL = 0x185, LB_SETCURSEL, LB_GETCURSEL = 0x188, LB_GETTEXT, LB_GETCOUNT = 0x18b, LB_GETTOPINDEX = 0x18e, LB_FINDSTRING, LB_GETSELCOUNT, LB_GETSELITEMS,
       LB_GETITEMDATA = 0x199, LB_SETITEMDATA, LB_GETITEMRECT = 0x198, LB_FINDSTRINGEXACT = 0x1a2,
       CB_ADDSTRING = 0x143, CB_GETCOUNT = 0x146, CB_GETCURSEL, CB_GETLBTEXT, CB_SETCURSEL = 0x14e, CB_SHOWDROPDOWN, CB_GETDROPPEDSTATE = 0x157, CB_FINDSTRINGEXACT };
#define WS_VISIBLE 0x10000000u
#define WS_CHILD 0x40000000u
#define WS_POPUP 0x80000000u
#define WS_BORDER 0x800000u
#define WS_CAPTION 0xc00000u
#define WS_VSCROLL 0x200000u
#define NUMBER(n) ((const WCHAR *)(n))
#define RT_DIALOG NUMBER(5)

static HANDLE program;
static int bad;
HELP void line(const WCHAR *what, int ok) {
    NKDbgPrintfW(L"%s: %s\r\n", what, ok ? L"ok" : L"WRONG");
    bad += !ok;
}
HELP int same(const WCHAR *a, const WCHAR *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
HELP void press(int vk) { keybd_event(vk, 0, 0, 0); keybd_event(vk, 0, 2, 0); }
HELP void press_with(int with, int vk) { keybd_event(with, 0, 0, 0); press(vk); keybd_event(with, 0, 2, 0); }
HELP void click(int x, int y) { SetCursorPos(x, y); mouse_event(2, 0, 0, 0, 0); mouse_event(4, 0, 0, 0, 0); }
HELP void click_on(HWND h, int x, int y) { POINT p = { x, y }; MapWindowPoints(h, 0, &p, 1); click(p.x, p.y); }
HELP void pump(HWND dialog) {
    MSG m;
    while (PeekMessageW(&m, 0, 0, 0, 1)) if (!dialog || !IsDialogMessageW(dialog, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
}
HELP const void *template(const WCHAR *name) { return LoadResource(program, FindResourceW(program, name, RT_DIALOG)); }

/* ---- what a window or a dialog got ---- */

typedef struct { HWND h; DWORD message, wparam; int lparam; } note_t;
static note_t notes[400];
static int noted;
HELP void note(HWND h, DWORD message, DWORD wparam, int lparam) { if (noted < 400) notes[noted++] = (note_t){ h, message, wparam, lparam }; }
HELP int commands(int id, int code) {         /* how often */
    int n = 0;
    for (int i = 0; i < noted; i++) n += notes[i].message == WM_COMMAND && notes[i].wparam == (DWORD)(id | code << 16);
    return n;
}
HELP int seen(DWORD message) { int n = 0; for (int i = 0; i < noted; i++) n += notes[i].message == message; return n; }
static WCHAR text[200];
HELP const WCHAR *text_of(HWND h) { GetWindowTextW(h, text, 200); return text; }
