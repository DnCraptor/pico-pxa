/*
 * pico-pxa: common controls (commctrl.dll) and the Pocket PC's shell (aygshell.dll), as a program for
 * Windows CE uses them. First it checks itself: every line in the debug output ends with "ok" if it is
 * right. Then a window with all of them stays. The exit code is the number of lines that are wrong.
 *   common          checks, then the window as a Pocket PC has it
 *   common show     the window with a command bar, as other devices have it; no checks
 *   common ppc      the window as a Pocket PC has it; no checks
 *   common quick    checks only
 * SPDX-License-Identifier: MIT
 */
#include "common.h"
#include "user.h"

/* ---- commctrl.dll and the rest of COREDLL that is used ---- */

typedef struct { HWND from; DWORD id; int code; } NMHDR;
typedef struct { int image, id; BYTE state, style; WCHAR none; DWORD data; int string; } TBBUTTON;
typedef struct { DWORD mask; int item, sub; DWORD state, state_mask; const WCHAR *text; int cap, image; int param; int indent; } LVITEM;
typedef struct { DWORD mask; int fmt, cx; const WCHAR *text; int cap, sub, image, order; } LVCOLUMN;
typedef struct { NMHDR n; int item, sub; DWORD state, old, changed; POINT at; int param; } NMLISTVIEW;
typedef struct { NMHDR n; LVITEM item; } NMLVDISPINFO;
typedef struct { DWORD flags; const WCHAR *text; int param; POINT at; DWORD vk; } LVFINDINFO;
typedef struct { POINT at; DWORD flags; int item, sub; } LVHITTEST;
typedef void *HTREEITEM;
typedef struct { DWORD mask; HTREEITEM item; DWORD state, state_mask; const WCHAR *text; int cap, image, selected, children, param; } TVITEM;
typedef struct { HTREEITEM parent, after; TVITEM item; } TVINSERT;
typedef struct { NMHDR n; DWORD action; TVITEM old, new; POINT at; } NMTREEVIEW;
typedef struct { NMHDR n; TVITEM item; } NMTVDISPINFO;
typedef struct { POINT at; DWORD flags; HTREEITEM item; } TVHITTEST;
typedef struct { DWORD mask, state, state_mask; const WCHAR *text; int cap, image, param; } TCITEM;
typedef struct { NMHDR n; int pos, delta; } NMUPDOWN;
typedef struct { WCHAR year, month, weekday, day, hour, minute, second, ms; } SYSTEMTIME;
typedef struct { NMHDR n; DWORD flags; SYSTEMTIME t; } NMDATETIME;
typedef struct { DWORD size; POINT at; DWORD hit; SYSTEMTIME t; } MCHITTEST;
typedef struct { DWORD size, flags; HANDLE instance; const WCHAR *template; HANDLE icon; const WCHAR *title; WNDPROC proc; int param; void *callback; DWORD *users; } PAGE;
typedef struct { DWORD size, flags; HWND parent; HANDLE instance, icon; const WCHAR *caption; DWORD pages, start; const void *page; void *callback; } SHEET;
typedef struct { NMHDR n; int param; } PSHNOTIFY;
typedef struct { DWORD size; HWND parent; DWORD flags, id; HANDLE instance; int bitmap, bitmaps; HWND bar; COLORREF back; } SHMENUBARINFO;
typedef struct { DWORD mask; HWND dialog; DWORD flags; } SHINITDLGINFO;

int InitCommonControlsEx(const DWORD *);
HWND CommandBar_Create(HANDLE, HWND, int), CommandBar_InsertComboBox(HWND, HANDLE, int, DWORD, WCHAR, WCHAR), CreateStatusWindowW(int, const WCHAR *, HWND, DWORD);
HWND CreateUpDownControl(DWORD, int, int, int, int, HWND, int, HANDLE, HWND, int, int, int);
int CommandBar_InsertMenubar(HWND, HANDLE, WCHAR, WCHAR), CommandBar_AddAdornments(HWND, DWORD, DWORD), CommandBar_Height(HWND), CommandBar_AddBitmap(HWND, HANDLE, int, int, int, int), CommandBar_Show(HWND, int);
HMENU CommandBar_GetMenu(HWND, WCHAR);
int PropertySheetW(const SHEET *);
HANDLE CreatePropertySheetPageW(const PAGE *), DPA_Create(int), DSA_Create(int, int);
int DPA_InsertPtr(HANDLE, int, const void *), DPA_Sort(HANDLE, int (*)(const WCHAR *, const WCHAR *, int), int), DPA_Search(HANDLE, const void *, int, int (*)(const WCHAR *, const WCHAR *, int), int, DWORD), DPA_Destroy(HANDLE);
const void *DPA_GetPtr(HANDLE, int), *DPA_DeletePtr(HANDLE, int);
int DSA_InsertItem(HANDLE, int, const void *), DSA_GetItem(HANDLE, int, void *), DSA_DeleteItem(HANDLE, int), DSA_Destroy(HANDLE);
HANDLE ImageList_Create(int, int, DWORD, int, int), CreateCompatibleDC(HDC), CreateCompatibleBitmap(HDC, int, int), SelectObject(HDC, HANDLE), CreateSolidBrush(COLORREF), LoadLibraryW(const WCHAR *);
int ImageList_AddMasked(HANDLE, HANDLE, COLORREF), ImageList_GetImageCount(HANDLE), ImageList_Draw(HANDLE, int, HDC, int, int, DWORD), ImageList_Destroy(HANDLE), DeleteDC(HDC), DeleteObject(HANDLE);
void *GetProcAddressW(HANDLE, const WCHAR *);
int wcscmp(const WCHAR *, const WCHAR *), SetTimer(HWND, DWORD, DWORD, void *), PostMessageW(HWND, DWORD, DWORD, int), InvalidateRect(HWND, const RECT *, int);
int SetWindowPos(HWND, HWND, int, int, int, int, DWORD);
void PostQuitMessage(int);
HANDLE LoadAcceleratorsW(HANDLE, const WCHAR *);
int TranslateAcceleratorW(HWND, HANDLE, MSG *);
int setjmp(int *) __attribute__((returns_twice));
void longjmp(int *, int) __attribute__((noreturn));

enum { WM_SIZE = 5, WM_SETFOCUS = 7, WM_NOTIFY = 0x4e, WM_USER = 0x400, SW_SHOW = 5, HINST_COMMCTRL = -1, IDOK = 1, IDCANCEL = 2 };
enum { SB_SETPARTS = 0x404, SB_GETPARTS = 0x406, SB_GETRECT = 0x40a, SB_SETTEXT = 0x40b, SB_GETTEXT = 0x40d, PBM_SETRANGE = 0x401, PBM_SETPOS, PBM_DELTAPOS, PBM_SETSTEP, PBM_STEPIT, PBM_GETPOS = 0x408,
       TBM_GETPOS = 0x400, TBM_SETPOS = 0x405, TBM_SETRANGE, TBM_SETTICFREQ = 0x414, TBM_SETPAGESIZE, TBM_GETTHUMBRECT = 0x419, UDM_SETRANGE = 0x465, UDM_SETPOS = 0x467, UDM_GETPOS };
enum { TB_ENABLEBUTTON = 0x401, TB_ISBUTTONCHECKED = 0x40a, TB_BUTTONCOUNT = 0x418, TB_COMMANDTOINDEX, TB_GETITEMRECT = 0x41d, TB_BUTTONSTRUCTSIZE, TB_ADDBUTTONS = 0x444 };
enum { LVM_SETIMAGELIST = 0x1003, LVM_GETITEMCOUNT, LVM_DELETEITEM = 0x1008, LVM_DELETEALLITEMS, LVM_GETNEXTITEM = 0x100c, LVM_GETITEMRECT = 0x100e, LVM_HITTEST = 0x1012, LVM_ENSUREVISIBLE,
       LVM_GETCOLUMNWIDTH = 0x101d, LVM_GETHEADER = 0x101f, LVM_GETTOPINDEX = 0x1027, LVM_GETCOUNTPERPAGE, LVM_SETITEMSTATE = 0x102b, LVM_GETITEMSTATE, LVM_SETITEMCOUNT = 0x102f, LVM_SORTITEMS,
       LVM_GETSELECTEDCOUNT = 0x1032, LVM_SETEXSTYLE = 0x1036, LVM_GETITEM = 0x104b, LVM_INSERTITEM = 0x104d, LVM_FINDITEM = 0x1053, LVM_INSERTCOLUMN = 0x1061, LVM_GETITEMTEXT = 0x1073,
       LVM_SETITEMTEXT, LVM_EDITLABEL = 0x1076, HDM_GETITEMRECT = 0x1207, LVN_ITEMCHANGED = -101, LVN_COLUMNCLICK = -108, LVN_ITEMACTIVATE = -114, LVN_BEGINLABELEDIT = -175, LVN_ENDLABELEDIT = -176, LVN_GETDISPINFO = -177 };
enum { TVM_DELETEITEM = 0x1101, TVM_EXPAND, TVM_GETITEMRECT = 0x1104, TVM_GETCOUNT, TVM_SETIMAGELIST = 0x1109, TVM_GETNEXTITEM, TVM_SELECTITEM, TVM_HITTEST = 0x1111, TVM_ENSUREVISIBLE = 0x1114,
       TVM_INSERTITEM = 0x1132, TVM_GETITEM = 0x113e, TVM_EDITLABEL = 0x1141, TVN_SELCHANGED = -451, TVN_GETDISPINFO = -452, TVN_ITEMEXPANDING = -454, TVN_DELETEITEM = -458, TVN_ENDLABELEDIT = -460 };
enum { TCM_GETITEMCOUNT = 0x1304, TCM_GETITEMRECT = 0x130a, TCM_GETCURSEL, TCM_SETCURSEL, TCM_ADJUSTRECT = 0x1328, TCM_GETITEM = 0x133c, TCM_INSERTITEM = 0x133e, TCN_SELCHANGE = -551, TCN_SELCHANGING = -552 };
enum { DTM_GETSYSTEMTIME = 0x1001, DTM_SETSYSTEMTIME, DTM_GETMONTHCAL = 0x1008, DTM_SETFORMAT = 0x1050, DTN_CHANGE = -759, DTN_CLOSEUP = -753, DTN_DROPDOWN = -754, MCM_GETCURSEL = 0x1001, MCM_SETCURSEL,
       MCM_GETMINREQRECT = 0x1009, MCM_HITTEST = 0x100e, MCN_SELCHANGE = -749, MCN_SELECT = -746, UDN_DELTAPOS = -722, NM_CLICK = -2, NM_DBLCLK = -3 };
enum { PSN_SETACTIVE = -200, PSN_KILLACTIVE = -201, PSN_APPLY = -202, PSN_RESET = -203, PSM_SETCURSEL = 0x465, PSM_GETTABCONTROL = 0x474, PSM_PRESSBUTTON = 0x471 };
#define TVI_ROOT ((HTREEITEM)0xffff0000)
#define TVI_LAST ((HTREEITEM)0xffff0002)
#define TVI_SORT ((HTREEITEM)0xffff0003)
#define CALLBACK_TEXT ((const WCHAR *)-1)

/* ---- a window that writes down what its controls say ---- */

typedef struct { HWND from; int id, code, item, sub, param; DWORD state; } said_t;
static said_t said[300];
static int n_said, refuse;              /* refuse: the code that is answered with TRUE */
static int told(int code) { int n = 0; for (int i = 0; i < n_said; i++) n += said[i].code == code; return n; }
static const said_t *last(int code) { static const said_t none; for (int i = n_said; i--; ) if (said[i].code == code) return &said[i]; return &none; }
static WCHAR edited[40];
static void copy(WCHAR *to, const WCHAR *from, int cap) { while (--cap > 0 && *from) *to++ = *from++; *to = 0; }
static int hears(const NMHDR *n) {
    said_t s = { n->from, n->id, n->code };
    if (n->code == LVN_ITEMCHANGED || n->code == LVN_COLUMNCLICK || n->code == LVN_ITEMACTIVATE || (n->code <= NM_CLICK && n->code >= NM_DBLCLK)) { const NMLISTVIEW *l = (const void *)n; s.item = l->item; s.sub = l->sub; s.param = l->param; s.state = l->state; }
    if (n->code == TVN_SELCHANGED || n->code == TVN_ITEMEXPANDING) { const NMTREEVIEW *t = (const void *)n; s.item = (int)t->new.item; s.param = t->new.param; s.sub = t->action; }
    if (n->code == TVN_DELETEITEM) s.param = ((const NMTREEVIEW *)n)->old.param;
    if (n->code == UDN_DELTAPOS) { s.item = ((const NMUPDOWN *)n)->pos; s.sub = ((const NMUPDOWN *)n)->delta; }
    if (n->code == LVN_ENDLABELEDIT) { const NMLVDISPINFO *d = (const void *)n; s.item = d->item.item; copy(edited, d->item.text ? d->item.text : L"(none)", 40); }
    if (n->code == TVN_ENDLABELEDIT) { const NMTVDISPINFO *d = (const void *)n; s.item = (int)d->item.item; copy(edited, d->item.text ? d->item.text : L"(none)", 40); }
    if (n->code == LVN_GETDISPINFO) {           /* a list without items of its own */
        NMLVDISPINFO *d = (void *)n;
        s.item = d->item.item;
        if (d->item.mask & 1) wsprintfW((WCHAR *)d->item.text, d->item.sub ? L"%d squared" : L"Line %d", d->item.item);
    }
    if (n->code == TVN_GETDISPINFO) { NMTVDISPINFO *d = (void *)n; if (d->item.mask & 1) d->item.text = L"asked for"; if (d->item.mask & 0x40) d->item.children = 1; }
    if (n_said < 300) said[n_said++] = s;
    return n->code == refuse || n->code == LVN_ENDLABELEDIT || n->code == TVN_ENDLABELEDIT;
}
static int frame(HWND h, DWORD message, DWORD wparam, int lparam) {
    if (message == WM_NOTIFY) return hears((const NMHDR *)lparam);
    note(h, message, wparam, lparam);
    if (message == WM_CLOSE) return 0;
    return DefWindowProcW(h, message, wparam, lparam);
}
static HWND window(void) { n_said = noted = 0; return CreateWindowExW(0, L"pxa-frame", L"Frame", WS_POPUP | WS_VISIBLE, 0, 0, GetSystemMetrics(0), GetSystemMetrics(1), 0, 0, 0, 0); }
static HWND child(const WCHAR *class, DWORD style, int x, int y, int w, int h, HWND parent, int id) {
    return CreateWindowExW(0, class, 0, style | WS_CHILD | WS_VISIBLE, x, y, w, h, parent, (HANDLE)id, program, 0);
}
static int send(HWND h, DWORD m, DWORD w, const void *l) { return SendMessageW(h, m, w, (int)l); }
static void type(const WCHAR *s) { for (; *s; s++) if (*s >= 'A' && *s <= 'Z') press_with(VK_SHIFT, *s); else press(*s >= 'a' && *s <= 'z' ? *s - 32 : *s); pump(0); }
static void click_in(HWND h, const RECT *r) { click_on(h, (r->left + r->right) / 2, (r->top + r->bottom) / 2); pump(0); }
static const note_t *scroll(int i) { static const note_t none; for (int k = 0; k < noted; k++) if (notes[k].message == WM_HSCROLL && !i--) return &notes[k]; return &none; }          /* which one, from 0 */
static COLORREF dot(HWND h, int x, int y) { HDC dc = GetDC(h); COLORREF c = GetPixel(dc, x, y); ReleaseDC(h, dc); return c; }

/* ---- bars ---- */

static void bars(void) {
    static const DWORD all[2] = { 8, 0xffff };
    line(L"InitCommonControlsEx", InitCommonControlsEx(all));
    HWND f = window(), b = CommandBar_Create(program, f, 1);
    int high = CommandBar_Height(b);
    RECT r, q;
    GetWindowRect(b, &r);
    line(L"a command bar", b && high >= 24 && high <= 28 && !r.left && !r.top && r.right == GetSystemMetrics(0) && r.bottom == high);
    CommandBar_InsertMenubar(b, program, IDR_MENU, 0);
    CommandBar_AddBitmap(b, (HANDLE)HINST_COMMCTRL, 0, 15, 16, 16);
    static const TBBUTTON buttons[] = { { 6, CM_NEW, 4, 0, 0, 0, -1 }, { 7, CM_OPEN, 0, 0, 0, 0, -1 }, { 0, 0, 4, 1, 0, 0, -1 }, { 10, CM_BOLD, 4, 2, 0, 0, -1 } };
    line(L"buttons", send(b, TB_BUTTONSTRUCTSIZE, sizeof *buttons, 0) == 0 && send(b, TB_ADDBUTTONS, 4, buttons) && send(b, TB_COMMANDTOINDEX, CM_BOLD, 0) >= 3);
    CommandBar_AddAdornments(b, 0, 0);
    pump(0);
    noted = 0;
    send(b, TB_GETITEMRECT, send(b, TB_COMMANDTOINDEX, CM_BOLD, 0), &r);
    click_in(b, &r);
    int on = send(b, TB_ISBUTTONCHECKED, CM_BOLD, 0);
    click_in(b, &r);
    line(L"one that stays down", on && !send(b, TB_ISBUTTONCHECKED, CM_BOLD, 0) && commands(CM_BOLD, 0) == 2);
    send(b, TB_GETITEMRECT, send(b, TB_COMMANDTOINDEX, CM_OPEN, 0), &r);
    click_in(b, &r);
    int none = commands(CM_OPEN, 0);
    send(b, TB_ENABLEBUTTON, CM_OPEN, (void *)1);
    click_in(b, &r);
    line(L"a grey one", !none && commands(CM_OPEN, 0) == 1);
    noted = 0;
    press_with(VK_MENU, 'F');                   /* the menu, by its letter; over the grey one */
    press(VK_DOWN);
    press(VK_DOWN);
    press(VK_RETURN);
    pump(0);
    line(L"its menu, by a letter", GetSubMenu(CommandBar_GetMenu(b, 0), 0) && seen(WM_INITMENUPOPUP) == 1 && commands(CM_SHEET, 0) == 1);
    noted = 0;
    click(20, high / 2);
    press(VK_RIGHT);                            /* to the next menu */
    press('T');
    pump(0);
    line(L"by the mouse, then an arrow", seen(WM_INITMENUPOPUP) == 2 && commands(CM_TREE, 0) == 1);
    click(GetSystemMetrics(0) - 10, high / 2);
    pump(0);
    line(L"its cross", seen(WM_CLOSE) == 1);

    HWND s = CreateStatusWindowW(WS_CHILD | WS_VISIBLE, L"Ready", f, 9);
    int parts[3] = { 100, 200, -1 }, got[3] = { 0 };
    GetWindowRect(s, &r);
    GetWindowTextW(s, text, 20);
    line(L"a status bar", same(text, L"Ready") && r.bottom == GetSystemMetrics(1) && r.right == GetSystemMetrics(0) && r.bottom - r.top > 14 && r.bottom - r.top < 26);
    send(s, SB_SETPARTS, 3, parts);
    send(s, SB_SETTEXT, 1, L"second");
    int cch = send(s, SB_GETTEXT, 1, text);
    line(L"its parts", (cch & 0xffff) == 6 && same(text, L"second") && send(s, SB_GETPARTS, 3, got) == 3 && got[1] == 200 && send(s, SB_GETRECT, 1, &q) && q.left >= 100 && q.right <= 202);
    MoveWindow(f, 0, 0, 240, 200, 1);
    SendMessageW(s, WM_SIZE, 0, 0);
    GetWindowRect(s, &r);
    line(L"it keeps to the edge", r.bottom == 200 && r.right == 240);
    DestroyWindow(f);
}

/* ---- small ones ---- */

static void small(void) {
    HWND f = window(), p = child(L"msctls_progress32", 0, 10, 10, 100, 14, f, 1);
    send(p, PBM_SETRANGE, 0, (void *)(200 << 16));
    send(p, PBM_SETPOS, 100, 0);
    int was = send(p, PBM_DELTAPOS, 20, 0);
    send(p, PBM_SETSTEP, 30, 0);
    send(p, PBM_STEPIT, 0, 0);
    pump(0);
    COLORREF empty = dot(p, 95, 7);
    int filled = 0;
    for (int x = 3; x < 70; x++) filled += dot(p, x, 7) != empty;
    line(L"progress", was == 100 && send(p, PBM_GETPOS, 0, 0) == 150 && filled > 40);

    HWND t = child(L"msctls_trackbar32", 1, 10, 30, 120, 24, f, 2);
    send(t, TBM_SETRANGE, 1, (void *)(20 << 16));
    send(t, TBM_SETPAGESIZE, 0, (void *)5);
    send(t, TBM_SETPOS, 1, (void *)10);
    RECT r;
    send(t, TBM_GETTHUMBRECT, 0, &r);
    line(L"a slider in the middle", (r.left + r.right) / 2 > 50 && (r.left + r.right) / 2 < 70);
    SetFocus(t);
    noted = 0;
    press(VK_RIGHT);
    press(VK_NEXT);
    pump(0);
    line(L"its keys", send(t, TBM_GETPOS, 0, 0) == 16 && (scroll(0)->wparam & 0xffff) == 1 && scroll(0)->lparam == (int)t && (scroll(1)->wparam & 0xffff) == 8 && (scroll(2)->wparam & 0xffff) == 3 && seen(WM_HSCROLL) == 4);
    send(t, TBM_GETTHUMBRECT, 0, &r);
    POINT at = { (r.left + r.right) / 2, (r.top + r.bottom) / 2 };
    MapWindowPoints(t, 0, &at, 1);
    SetCursorPos(at.x, at.y);
    mouse_event(2, 0, 0, 0, 0);
    pump(0);
    SetCursorPos(0, at.y);
    pump(0);
    mouse_event(4, 0, 0, 0, 0);
    pump(0);
    line(L"it is drawn away", !send(t, TBM_GETPOS, 0, 0) && (scroll(seen(WM_HSCROLL) - 1)->wparam & 0xffff) == 8);

    HWND e = child(L"EDIT", WS_BORDER | 0x2000, 10, 70, 60, 18, f, 3), u = CreateUpDownControl(WS_CHILD | WS_VISIBLE | 0x26, 0, 0, 0, 0, f, 4, program, e, 1200, 0, 1000);
    GetWindowRect(e, &r);
    RECT q;
    GetWindowRect(u, &q);
    line(L"arrows at an edit", same(text_of(e), L"1,000") && q.right == 70 && r.right <= q.left && q.bottom - q.top == 18);
    n_said = 0;
    click_on(u, 5, 3);
    pump(0);
    SetFocus(e);
    press(VK_DOWN);
    press(VK_DOWN);
    pump(0);
    line(L"up, down, down", same(text_of(e), L"999") && (short)send(u, UDM_GETPOS, 0, 0) == 999 && told(UDN_DELTAPOS) == 3 && said[0].item == 1000 && said[0].sub == 1);
    refuse = UDN_DELTAPOS;
    press(VK_UP);
    pump(0);
    refuse = 0;
    line(L"the program says no", same(text_of(e), L"999"));

    HWND d = child(L"STATIC", 0, 200, 10, 60, 40, f, 5);
    HDC dc = GetDC(d), m = CreateCompatibleDC(dc);
    HANDLE bitmap = CreateCompatibleBitmap(dc, 32, 16), was_there = SelectObject(m, bitmap), red = CreateSolidBrush(0xff), pink = CreateSolidBrush(0xff00ff);
    FillRect(m, &(RECT){ 0, 0, 32, 16 }, pink);
    FillRect(m, &(RECT){ 20, 4, 28, 12 }, red);
    SelectObject(m, was_there);
    HANDLE list = ImageList_Create(16, 16, 1, 2, 2);
    int first = ImageList_AddMasked(list, bitmap, 0xff00ff);
    FillRect(dc, &(RECT){ 0, 0, 60, 40 }, GetSysColorBrush(5));
    COLORREF paper = GetPixel(dc, 1, 1);
    ImageList_Draw(list, 1, dc, 10, 10, 1);
    line(L"pictures", !first && ImageList_GetImageCount(list) == 2 && GetPixel(dc, 11, 11) == paper && (GetPixel(dc, 18, 18) & 0xffff) > 0xe0 && GetPixel(dc, 18, 18) != paper && GetPixel(dc, 23, 18) == paper);
    ImageList_Destroy(list);
    DeleteDC(m);
    ReleaseDC(d, dc);
    DeleteObject(bitmap); DeleteObject(red); DeleteObject(pink);

    HWND tabs = child(L"SysTabControl32", 0, 10, 100, 200, 100, f, 6);
    static const WCHAR *const names[] = { L"One", L"Two", L"Three and more" };
    for (int i = 0; i < 3; i++) send(tabs, TCM_INSERTITEM, i, &(TCITEM){ .mask = 1 | 8, .text = names[i], .param = i * 7 });
    TCITEM k = { .mask = 1 | 8, .text = text, .cap = 5 };
    line(L"tabs", send(tabs, TCM_GETITEMCOUNT, 0, 0) == 3 && !send(tabs, TCM_GETCURSEL, 0, 0) && send(tabs, TCM_GETITEM, 2, &k) && k.param == 14 && same(text, L"Thre"));
    n_said = 0;
    send(tabs, TCM_GETITEMRECT, 1, &r);
    click_in(tabs, &r);
    int now = send(tabs, TCM_GETCURSEL, 0, 0);
    refuse = TCN_SELCHANGING;
    send(tabs, TCM_GETITEMRECT, 2, &r);
    click_in(tabs, &r);
    refuse = 0;
    line(L"a click on one, then the program says no", now == 1 && send(tabs, TCM_GETCURSEL, 0, 0) == 1 && told(TCN_SELCHANGE) == 1 && told(TCN_SELCHANGING) == 2);
    r = (RECT){ 0, 0, 200, 100 };
    send(tabs, TCM_ADJUSTRECT, 0, &r);
    line(L"the place for a page", r.left > 0 && r.left < 6 && r.top > 14 && r.top < 30 && r.right > 194 && r.right < 200 && r.bottom > 94 && r.bottom < 100);
    DestroyWindow(f);
}

/* ---- a list view ---- */

static int by_number(int a, int b, int sign) { return (a - b) * sign; }
static const WCHAR *item_text(HWND l, int i, int sub) { text[0] = 0; send(l, LVM_GETITEMTEXT, i, &(LVITEM){ .sub = sub, .text = text, .cap = 60 }); return text; }
static HWND table(HWND f, DWORD style, int x, int y, int w, int h) {
    HWND l = child(L"SysListView32", style, x, y, w, h, f, 20);
    static const WCHAR *const heads[] = { L"Name", L"Number", L"Note" };
    for (int i = 0; i < 3; i++) send(l, LVM_INSERTCOLUMN, i, &(LVCOLUMN){ .mask = 15, .fmt = i == 1, .cx = i == 2 ? 90 : 60, .text = heads[i], .sub = i });
    return l;
}
static void rows(HWND l) {
    static const WCHAR *const names[] = { L"pear", L"Apple", L"fig", L"cherry", L"Banana", L"date", L"grape", L"lemon", L"kiwi", L"olive", L"peach", L"plum" };
    for (int i = 0; i < 12; i++) {
        send(l, LVM_INSERTITEM, 0, &(LVITEM){ .mask = 7, .item = i, .text = names[i], .param = i * 5 % 12, .image = i % 5 + 6 });
        WCHAR s[20];
        wsprintfW(s, L"%d", i * 5 % 12);
        send(l, LVM_SETITEMTEXT, i, &(LVITEM){ .sub = 1, .text = s });
        if (i < 2) send(l, LVM_SETITEMTEXT, i, &(LVITEM){ .sub = 2, .text = L"a longer text than there is room for" });
    }
}
static DWORD picture(HWND l) {                  /* of its left part, down to the end */
    RECT r;
    DWORD sum = 0;
    GetClientRect(l, &r);
    HDC dc = GetDC(l);
    for (int y = 0; y < r.bottom; y++) for (int x = 2; x < 34; x += 2) sum = sum * 31 + GetPixel(dc, x, y);
    ReleaseDC(l, dc);
    return sum;
}
static void scrolled(HWND f) {                  /* with a line half to be seen, and more to draw than what the scrolling uncovers */
    HWND l = table(f, WS_BORDER | 1 | 0x200, 10, 115, 200, 57);
    rows(l);
    SetFocus(l);
    int ok = 1;
    static const BYTE keys[] = { VK_DOWN, VK_DOWN, VK_DOWN, VK_DOWN, VK_DOWN, VK_UP, VK_END, VK_UP, VK_UP, VK_UP, VK_UP, VK_HOME };
    pump(0);
    for (unsigned i = 0; i < sizeof keys; i++) {
        press(keys[i]);
        pump(0);
        DWORD is = picture(l);
        InvalidateRect(l, 0, 1);
        pump(0);
        ok &= is == picture(l);
    }
    line(L"scrolled, as if drawn anew", ok);
    line(L"its font", SendMessageW(l, 0x31, 0, 0) != 0);
    DestroyWindow(l);
}
static void lists(void) {
    HWND f = window(), l = table(f, WS_BORDER | 1 | 0x200, 10, 10, 200, 100);
    rows(l);
    pump(0);
    LVITEM q = { .mask = 4, .item = 3 };
    send(l, LVM_GETITEM, 0, &q);
    line(L"a list with columns", send(l, LVM_GETITEMCOUNT, 0, 0) == 12 && q.param == 3 && same(item_text(l, 4, 0), L"Banana") && same(item_text(l, 4, 1), L"8") && send(l, LVM_GETCOLUMNWIDTH, 1, 0) == 60);
    send(l, LVM_SORTITEMS, 1, by_number);
    line(L"sorted by the program", same(item_text(l, 0, 0), L"pear") && same(item_text(l, 1, 0), L"date") && same(item_text(l, 11, 1), L"11") && same(item_text(l, 5, 2), L"a longer text than there is room for"));
    LVFINDINFO find = { .flags = 2 | 8, .text = L"che" };
    int i = send(l, LVM_FINDITEM, -1, &find);
    find = (LVFINDINFO){ .flags = 1, .param = 7 };
    line(L"found", i == 3 && send(l, LVM_FINDITEM, -1, &find) == 7);
    RECT r = { 0 };
    send(l, LVM_GETITEMRECT, 2, &r);
    LVHITTEST hit = { { 20, (r.top + r.bottom) / 2 } };
    int per = send(l, LVM_GETCOUNTPERPAGE, 0, 0);
    line(L"where a line is", send(l, LVM_HITTEST, 0, &hit) == 2 && hit.flags & 4 && per >= 4 && per <= 6);
    n_said = 0;
    click_on(l, 20, hit.at.y);
    pump(0);
    line(L"a click on it", send(l, LVM_GETNEXTITEM, -1, (void *)2) == 2 && GetFocus() == l && told(NM_CLICK) == 1 && last(LVN_ITEMCHANGED)->item == 2 && last(LVN_ITEMCHANGED)->state & 2);
    press(VK_END);
    pump(0);
    line(L"to the end", send(l, LVM_GETNEXTITEM, -1, (void *)1) == 11 && send(l, LVM_GETSELECTEDCOUNT, 0, 0) == 1 && send(l, LVM_GETTOPINDEX, 0, 0) == 12 - per);
    press('F');
    pump(0);
    line(L"by its letter", send(l, LVM_GETNEXTITEM, -1, (void *)1) == 10);
    press(VK_HOME);
    keybd_event(VK_SHIFT, 0, 0, 0);
    press(VK_DOWN);
    press(VK_DOWN);
    keybd_event(VK_SHIFT, 0, 2, 0);
    press(VK_RETURN);
    pump(0);
    line(L"three with Shift, and Enter", send(l, LVM_GETSELECTEDCOUNT, 0, 0) == 3 && !send(l, LVM_GETTOPINDEX, 0, 0) && told(LVN_ITEMACTIVATE) == 1);
    send(l, LVM_SETITEMSTATE, -1, &(LVITEM){ .state_mask = 2 });
    line(L"none of them", !send(l, LVM_GETSELECTEDCOUNT, 0, 0));

    scrolled(f);
    SetFocus(l);

    HWND head = (HWND)send(l, LVM_GETHEADER, 0, 0);
    send(head, HDM_GETITEMRECT, 1, &r);
    n_said = 0;
    click_in(head, &r);
    line(L"a click on a heading", told(LVN_COLUMNCLICK) == 1 && last(LVN_COLUMNCLICK)->sub == 1);
    POINT at = { r.right, 5 };
    MapWindowPoints(head, 0, &at, 1);
    SetCursorPos(at.x, at.y);
    mouse_event(2, 0, 0, 0, 0);
    pump(0);
    SetCursorPos(at.x + 25, at.y);
    pump(0);
    mouse_event(4, 0, 0, 0, 0);
    pump(0);
    line(L"a wider column", send(l, LVM_GETCOLUMNWIDTH, 1, 0) == 85);

    SetFocus(l);
    HWND e = (HWND)send(l, LVM_EDITLABEL, 1, 0);
    int there = e && GetFocus() == e && same(text_of(e), L"date");
    type(L"New");
    press(VK_RETURN);
    pump(0);
    line(L"a name is edited", there && !IsWindow(e) && same(edited, L"New") && same(item_text(l, 1, 0), L"New") && GetFocus() == l);
    e = (HWND)send(l, LVM_EDITLABEL, 1, 0);
    type(L"zz");
    press(VK_ESCAPE);
    pump(0);
    line(L"or not", !IsWindow(e) && same(edited, L"(none)") && same(item_text(l, 1, 0), L"New"));
    send(l, LVM_SETEXSTYLE, 0, (void *)(4 | 0x20 | 1));
    pump(0);
    send(l, LVM_GETITEMRECT, 0, &r);
    click_on(l, 8, (r.top + r.bottom) / 2);
    pump(0);
    line(L"a check box", send(l, LVM_GETITEMSTATE, 0, (void *)0xf000) == 0x2000 && send(l, LVM_GETITEMSTATE, 1, (void *)0xf000) == 0x1000);
    send(l, LVM_DELETEITEM, 0, 0);
    int left = send(l, LVM_GETITEMCOUNT, 0, 0), next = same(item_text(l, 0, 0), L"New");
    send(l, LVM_DELETEALLITEMS, 0, 0);
    line(L"deleted", left == 11 && next && !send(l, LVM_GETITEMCOUNT, 0, 0));

    HWND v = table(f, WS_BORDER | 1 | 0x1000 | 4, 10, 120, 200, 90);
    n_said = 0;
    send(v, LVM_SETITEMCOUNT, 100000, 0);
    send(v, LVM_ENSUREVISIBLE, 77777, 0);
    pump(0);
    int asked = told(LVN_GETDISPINFO), lowest = 1 << 30, highest = 0;
    for (int k = 0; k < n_said; k++) if (said[k].code == LVN_GETDISPINFO) { if (said[k].item < lowest) lowest = said[k].item; if (said[k].item > highest) highest = said[k].item; }
    line(L"a hundred thousand lines that the program has", asked && highest - lowest < 12 && lowest <= 77777 && highest >= 77777 && same(item_text(v, 5, 0), L"Line 5"));
    DestroyWindow(v);

    HWND w = child(L"SysListView32", WS_BORDER, 10, 120, 200, 90, f, 21);
    for (int k = 0; k < 5; k++) send(w, LVM_INSERTITEM, 0, &(LVITEM){ .mask = 1, .item = k, .text = L"icon" });
    RECT a, b;
    a.left = b.left = 0;
    send(w, LVM_GETITEMRECT, 0, &a);
    send(w, LVM_GETITEMRECT, 1, &b);
    SetFocus(w);
    send(w, LVM_SETITEMSTATE, 0, &(LVITEM){ .state = 3, .state_mask = 3 });
    press(VK_RIGHT);
    pump(0);
    line(L"icons in rows", b.left > a.left && b.top == a.top && send(w, LVM_GETNEXTITEM, -1, (void *)2) == 1);
    DestroyWindow(f);
}

/* ---- a tree ---- */

static HTREEITEM add(HWND t, HTREEITEM parent, HTREEITEM after, const WCHAR *name, int param) {
    return (HTREEITEM)send(t, TVM_INSERTITEM, 0, &(TVINSERT){ parent, after, { .mask = 1 | 4 | 2 | 0x20, .text = name, .param = param, .image = 7, .selected = 7 } });
}
static HTREEITEM go(HWND t, int how, HTREEITEM from) { return (HTREEITEM)send(t, TVM_GETNEXTITEM, how, from); }
static const WCHAR *node_text(HWND t, HTREEITEM i) { text[0] = 0; send(t, TVM_GETITEM, 0, &(TVITEM){ .mask = 1 | 0x10, .item = i, .text = text, .cap = 60 }); return text; }
static void trees(void) {
    HWND f = window(), t = child(L"SysTreeView32", WS_BORDER | 7 | 8 | 0x20, 10, 10, 140, 100, f, 30);
    HTREEITEM a = add(t, TVI_ROOT, TVI_LAST, L"Animals", 1), p = add(t, TVI_ROOT, TVI_LAST, L"Plants", 2);
    HTREEITEM dog = add(t, a, TVI_SORT, L"dog", 3), cat = add(t, a, TVI_SORT, L"cat", 4), bee = add(t, a, TVI_SORT, L"bee", 5), oak = add(t, p, TVI_LAST, L"oak", 6);
    pump(0);
    line(L"a tree", send(t, TVM_GETCOUNT, 0, 0) == 6 && go(t, 0, 0) == a && go(t, 1, a) == p && go(t, 4, a) == bee && go(t, 1, bee) == cat && go(t, 1, cat) == dog && !go(t, 1, dog) && go(t, 3, oak) == p && same(node_text(t, cat), L"cat"));
    SetFocus(t);
    pump(0);
    line(L"the first is chosen with the focus", go(t, 9, 0) == a);
    n_said = 0;
    press(VK_RIGHT);
    press(VK_RIGHT);
    press(VK_DOWN);
    pump(0);
    line(L"opened by an arrow", told(TVN_ITEMEXPANDING) == 1 && last(TVN_ITEMEXPANDING)->param == 1 && go(t, 9, 0) == cat && last(TVN_SELCHANGED)->param == 4 && last(TVN_SELCHANGED)->sub == 2);
    press(VK_LEFT);
    press(VK_LEFT);
    pump(0);
    RECT r;
    memcpy(&r, &bee, sizeof bee);               /* which one is asked for */
    line(L"back, and closed", go(t, 9, 0) == a && !send(t, TVM_GETITEMRECT, 0, &r) && go(t, 6, a) == p);
    memcpy(&r, &p, sizeof p);
    send(t, TVM_GETITEMRECT, 1, &r);
    TVHITTEST hit = { { r.left + 3, (r.top + r.bottom) / 2 } };
    HTREEITEM under = (HTREEITEM)send(t, TVM_HITTEST, 0, &hit);
    line(L"where one is", under == p && hit.flags & 4 && r.right - r.left > 20 && r.right - r.left < 60);
    n_said = 0;
    int plus = 0;
    for (int x = r.left; x >= 0 && !plus; x--) { TVHITTEST h = { { x, hit.at.y } }; send(t, TVM_HITTEST, 0, &h); if (h.flags & 0x10) plus = x - 3; }
    click_on(t, plus, hit.at.y);
    pump(0);
    line(L"a click on its plus", plus > 0 && told(TVN_ITEMEXPANDING) == 1 && go(t, 6, p) == oak && go(t, 9, 0) == a);
    click_on(t, hit.at.x, hit.at.y);
    pump(0);
    line(L"a click on its name", go(t, 9, 0) == p && last(TVN_SELCHANGED)->sub == 1);
    HTREEITEM ask = add(t, p, TVI_LAST, CALLBACK_TEXT, 7);
    line(L"a name that is asked for", same(node_text(t, ask), L"asked for"));
    HWND e = (HWND)send(t, TVM_EDITLABEL, 0, oak);
    type(L"elm");
    press(VK_RETURN);
    pump(0);
    line(L"a new name", e && !IsWindow(e) && same(edited, L"elm") && same(node_text(t, oak), L"elm"));
    n_said = 0;
    send(t, TVM_DELETEITEM, 0, a);
    line(L"a branch is deleted", told(TVN_DELETEITEM) == 4 && send(t, TVM_GETCOUNT, 0, 0) == 3 && go(t, 0, 0) == p);
    for (int i = 0; i < 30; i++) add(t, p, TVI_LAST, L"leaf", 100 + i);
    press(VK_END);
    pump(0);
    line(L"it scrolls to the last one", go(t, 5, 0) != p && !go(t, 6, go(t, 9, 0)));
    DestroyWindow(f);
}

/* ---- dates ---- */

static void dates(void) {
    HWND f = window(), d = child(L"SysDateTimePick32", 0, 10, 10, 110, 20, f, 40);
    SYSTEMTIME t = { 2024, 2, 0, 29, 13, 5, 9 }, q = { 0 };
    n_said = 0;
    line(L"a date", send(d, DTM_SETSYSTEMTIME, 0, &t) && !send(d, DTM_GETSYSTEMTIME, 0, &q) && q.year == 2024 && q.month == 2 && q.day == 29 && q.weekday == 4 && same(text_of(d), L"2/29/2024") && !told(DTN_CHANGE));
    SetFocus(d);
    press(VK_RIGHT);
    press(VK_RIGHT);
    press(VK_UP);
    pump(0);
    line(L"a year later there is no such day", same(text_of(d), L"2/28/2025") && told(DTN_CHANGE) == 1);
    press(VK_LEFT);
    press(VK_LEFT);
    type(L"12");
    press(VK_RIGHT);
    type(L"7");
    line(L"typed", same(text_of(d), L"12/7/2025"));
    RECT r;
    GetClientRect(d, &r);
    click_on(d, r.right - 6, 8);
    pump(0);
    HWND m = (HWND)send(d, DTM_GETMONTHCAL, 0, 0);
    int there = m && IsWindowVisible(m) && told(DTN_DROPDOWN) == 1;
    MCHITTEST hit = { sizeof hit };
    GetClientRect(m, &r);
    int found = 0;
    for (int y = 0; y < r.bottom && !found; y += 3) for (int x = 0; x < r.right && !found; x += 3) { hit.at = (POINT){ x, y }; send(m, MCM_HITTEST, 0, &hit); found = hit.hit == 0x20001 && hit.t.day == 24; }
    click_on(m, hit.at.x + 2, hit.at.y + 2);
    pump(0);
    line(L"out of a calendar", there && found && same(text_of(d), L"12/24/2025") && !IsWindow(m) && told(DTN_CLOSEUP) == 1 && GetFocus() == d);
    HWND c = child(L"SysDateTimePick32", 9, 10, 40, 110, 20, f, 41);
    send(c, DTM_SETSYSTEMTIME, 0, &t);
    line(L"a time", same(text_of(c), L"1:05:09 PM"));
    send(c, DTM_SETFORMAT, 0, L"'at' HH:mm");
    line(L"in another form", same(text_of(c), L"at 13:05"));

    HWND k = child(L"SysMonthCal32", 0, 10, 70, 170, 150, f, 42);
    send(k, MCM_SETCURSEL, 0, &t);
    SetFocus(k);
    n_said = 0;
    press(VK_RIGHT);
    pump(0);
    send(k, MCM_GETCURSEL, 0, &q);
    int day = q.day, month = q.month;
    press(VK_NEXT);
    pump(0);
    send(k, MCM_GETCURSEL, 0, &q);
    line(L"a calendar", day == 1 && month == 3 && q.month == 4 && q.day == 1 && q.weekday == 1 && told(MCN_SELCHANGE) == 2 && !told(MCN_SELECT));
    DestroyWindow(f);
}

/* ---- property sheets ---- */

static int stage, applied, script;              /* script: what the pages do by themselves */
static int page(HWND h, DWORD message, DWORD wparam, int lparam) {
    int which = GetDlgItem(h, ID_NAME) ? 1 : 2;
    if (message == WM_INITDIALOG) {
        const PAGE *p = (const void *)lparam;
        stage |= p->param == which * 11 ? 1 << which : 0;
        if (which == 1) { SetDlgItemTextW(h, ID_NAME, L"pico-pxa"); SendDlgItemMessageW(h, ID_SPIN, UDM_SETRANGE, 0, 99); SendDlgItemMessageW(h, ID_SPIN, UDM_SETPOS, 0, 20); }
        else { CheckRadioButton(h, ID_RED, ID_BLUE, ID_GREEN); SendDlgItemMessageW(h, ID_LEVEL, TBM_SETPOS, 1, 60); }
        return 1;
    }
    if (message == WM_NOTIFY) {
        const PSHNOTIFY *n = (const void *)lparam;
        if (n->n.code == PSN_SETACTIVE && script) PostMessageW(h, WM_USER + 1, 0, (int)n->n.from);
        if (n->n.code == PSN_APPLY) applied |= which;
        if (n->n.code == PSN_RESET) applied |= which << 4;
        if (n->n.code == PSN_KILLACTIVE && script == 3 && !(stage & 64)) { stage |= 64; SetWindowLongW(h, 0, 1); return 1; }             /* not the first time */
        return 0;
    }
    if (message == WM_USER + 1) {               /* this page is there */
        HWND sheet = (HWND)lparam, tabs = (HWND)SendMessageW(sheet, PSM_GETTABCONTROL, 0, 0);
        RECT r;
        SendMessageW(tabs, TCM_GETITEMRECT, 1, (int)&r);
        stage |= IsWindowVisible(h) ? 8 << which : 0;
        if (script == 2) PostMessageW(sheet, WM_COMMAND, IDCANCEL, 0);
        else if (which == 1) { click_on(tabs, (r.left + r.right) / 2, (r.top + r.bottom) / 2); if (script == 3) SetTimer(h, 1, 50, 0); }
        else SendMessageW(sheet, PSM_PRESSBUTTON, 3, 0);
        return 1;
    }
    if (message == WM_TIMER) {                  /* it is still there: again */
        HWND tabs = (HWND)SendMessageW(GetParent(h), PSM_GETTABCONTROL, 0, 0);
        RECT r;
        if (IsWindowVisible(h) && !SendMessageW(tabs, TCM_GETCURSEL, 0, 0)) stage |= 128;
        SendMessageW(tabs, TCM_GETITEMRECT, 1, (int)&r);
        if (stage & 128 && IsWindowVisible(h)) click_on(tabs, (r.left + r.right) / 2, (r.top + r.bottom) / 2);
        return 1;
    }
    return 0;
}
static int sheet(HWND owner, int how) {
    static const PAGE pages[2] = { { sizeof *pages, 0, 0, NUMBER(IDD_NAMES), 0, 0, page, 11 }, { sizeof *pages, 8, 0, NUMBER(IDD_COLOURS), 0, L"Colors", page, 22 } };
    PAGE p[2] = { pages[0], pages[1] };
    p[0].instance = p[1].instance = program;
    HANDLE made[2] = { CreatePropertySheetPageW(&p[0]), CreatePropertySheetPageW(&p[1]) };
    SHEET s = { sizeof s, how ? 0 : 8, owner, program, 0, L"Properties", 2, 0, how ? (const void *)made : p, 0 };
    stage = applied = 0;
    script = how;
    return PropertySheetW(&s);
}
static void sheets(void) {
    HWND f = window();
    int r = sheet(f, 1);
    line(L"a property sheet", r > 0 && stage == (2 | 4 | 16 | 32) && applied == 3 && GetActiveWindow() == f && IsWindowEnabled(f));
    r = sheet(f, 2);
    line(L"Cancel", !r && applied == 1 << 4);
    r = sheet(f, 3);
    line(L"a page that does not let go at once", r > 0 && stage == (2 | 4 | 16 | 32 | 64 | 128) && applied == 3);
    DestroyWindow(f);
}

/* ---- what has no window ---- */

static int by_name(const WCHAR *a, const WCHAR *b, int param) { return param * wcscmp(a, b); }
static int buffer[64];
static void __attribute__((noinline)) deeper(volatile int n) { if (n < 9) deeper(n + 1); if (n == 9) longjmp(buffer, 5); NKDbgPrintfW(L"never\r\n"); }
static void arrays(void) {
    static const WCHAR *const names[] = { L"pear", L"apple", L"fig", L"cherry" };
    HANDLE a = DPA_Create(2), s = DSA_Create(12, 1);
    for (int i = 0; i < 4; i++) DPA_InsertPtr(a, 0x7fffffff, names[i]);
    DPA_Sort(a, by_name, 1);
    line(L"an array of pointers", *(int *)a == 4 && DPA_GetPtr(a, 0) == names[1] && DPA_GetPtr(a, 3) == names[0] && !DPA_GetPtr(a, 4) && DPA_Search(a, L"fig", 0, by_name, 1, 1) == 2 && DPA_Search(a, L"date", 0, by_name, 1, 3) == 2
        && DPA_Search(a, L"date", 0, by_name, 1, 1) == -1 && DPA_DeletePtr(a, 1) == names[3] && *(int *)a == 3 && DPA_Destroy(a));
    int v[3] = { 1, 2, 3 }, w[3] = { 0 };
    for (int i = 0; i < 3; i++) { v[1] = i * 10; DSA_InsertItem(s, 0, v); }
    DSA_DeleteItem(s, 1);
    line(L"an array of structures", *(int *)s == 2 && DSA_GetItem(s, 1, w) && w[0] == 1 && w[1] == 0 && w[2] == 3 && DSA_GetItem(s, 0, w) && w[1] == 20 && DSA_Destroy(s));
    volatile int turns = 0;
    int r = setjmp(buffer);
    turns++;
    if (!r) deeper(0);
    line(L"longjmp", r == 5 && turns == 2);
}

/* ---- the dialogs that ask for a file ---- */

typedef struct {
    DWORD size; HWND owner; HANDLE instance; const WCHAR *filter; WCHAR *own; DWORD own_max, index; WCHAR *file; DWORD max; WCHAR *name; DWORD max_name; const WCHAR *folder, *title; DWORD flags;
    WCHAR name_at, ext_at; const WCHAR *ext; int data; void *hook; const WCHAR *template;
} OPENFILENAME;
int GetOpenFileNameW(OPENFILENAME *), GetSaveFileNameW(OPENFILENAME *), DeleteFileW(const WCHAR *), CloseHandle(HANDLE);
HANDLE CreateFileW(const WCHAR *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
static void files(void) {
    static const WCHAR path[] = L"\\Storage Card\\PXA\\zz1.txx";
    HANDLE made = CreateFileW(path, 0x40000000, 0, 0, 2, 0, 0);
    if (made == (HANDLE)-1) { NKDbgPrintfW(L"no card: nothing about files\r\n"); return; }
    CloseHandle(made);
    HWND f = window();
    WCHAR file[100] = L"", name[20];
    OPENFILENAME o = { .size = 76, .owner = f, .filter = L"Tests\0*.txx;*.tyy\0All\0*.*\0", .file = file, .max = 100, .name = name, .max_name = 20, .folder = L"\\Storage Card\\PXA", .flags = 0x1800, .ext = L"txx" };
    press('Z'); press('Z'); press('9');
    press(VK_RETURN);                           /* there is none: a message */
    press(VK_RETURN);
    press(VK_BACK); press('1');
    press(VK_RETURN);
    int r = GetOpenFileNameW(&o);
    line(L"a file to open", r == 1 && same(file, path) && o.name_at == 18 && o.ext_at == 22 && same(name, L"zz1.txx") && GetActiveWindow() == f);
    copy(file, L"nothing", 100);
    press(VK_ESCAPE);
    r = GetOpenFileNameW(&o);
    line(L"or none", !r && same(file, L"nothing"));
    copy(file, L"zz1.txx", 100);
    o.flags = 2;
    press_with(VK_SHIFT, VK_TAB);               /* from the name to the list, the only file there; into the name with it */
    press(VK_SPACE);
    press_with(VK_MENU, 'N');
    press(VK_RETURN);
    press('N');                                 /* do not replace it */
    press(VK_RETURN);
    press('Y');
    r = GetSaveFileNameW(&o);
    line(L"a file to write over", r == 1 && same(file, path));
    DeleteFileW(path);
    DestroyWindow(f);
}

/* ---- the shell of a Pocket PC: loaded by hand, so that this program runs without it too ---- */

static int (*SHInitDialog)(const SHINITDLGINFO *), (*SHCreateMenuBar)(SHMENUBARINFO *), (*SHDoneButton)(HWND, DWORD), (*SHFullScreen)(HWND, DWORD);
static HWND (*SHFindMenuBar)(HWND);
static int shell(void) {
    HANDLE d = LoadLibraryW(L"aygshell.dll");
    SHInitDialog = GetProcAddressW(d, L"SHInitDialog");
    SHCreateMenuBar = GetProcAddressW(d, L"SHCreateMenuBar");
    SHDoneButton = GetProcAddressW(d, L"SHDoneButton");
    SHFullScreen = GetProcAddressW(d, L"SHFullScreen");
    SHFindMenuBar = GetProcAddressW(d, L"SHFindMenuBar");
    return SHInitDialog && SHCreateMenuBar && SHDoneButton && SHFullScreen && SHFindMenuBar;
}
static HWND menu_bar(HWND h) {
    SHMENUBARINFO m = { sizeof m, h, 0, IDR_BAR, program };
    if (!SHCreateMenuBar(&m)) return 0;
    send(m.bar, 0x413, 15, &(DWORD[2]){ (DWORD)HINST_COMMCTRL, 0 });               /* TB_ADDBITMAP: the usual pictures */
    return m.bar;
}
static void pocket(void) {
    line(L"aygshell.dll", shell());
    HWND f = CreateWindowExW(0, L"pxa-frame", L"Pocket", WS_VISIBLE, 0x80000000, 0x80000000, 0x80000000, 0x80000000, 0, 0, 0, 0), b = menu_bar(f);
    int w = GetSystemMetrics(0), h = GetSystemMetrics(1);
    RECT r, q;
    GetWindowRect(b, &r);
    GetWindowRect(f, &q);
    line(L"a bar of menus", b && r.left == 0 && r.right == w && r.bottom == h && r.bottom - r.top == 26 && SHFindMenuBar(f) == b && q.top == 26);
    pump(0);
    noted = 0;
    click(18, h - 12);
    press('N');
    pump(0);
    line(L"its menu", seen(WM_INITMENUPOPUP) == 1 && commands(CM_NEW, 0) == 1);
    send(b, TB_GETITEMRECT, 2, &r);
    click_in(b, &r);
    line(L"its button", commands(CM_BOLD, 0) == 1 && send(b, TB_ISBUTTONCHECKED, CM_BOLD, 0));
    noted = 0;
    click(w - 13, 13);                          /* the cross in the line at the top */
    pump(0);
    int closed = seen(WM_CLOSE);
    SHDoneButton(f, 1);
    click(w - 13, 13);
    pump(0);
    line(L"the cross, then ok", closed == 1 && seen(WM_CLOSE) == 1 && commands(IDOK, 0) == 1);
    COLORREF top = dot(0, 100, 24);
    SHFullScreen(f, 2);
    MoveWindow(f, 0, 0, w, h, 1);
    pump(0);
    COLORREF without = dot(0, 100, 24);
    SHFullScreen(f, 1);
    MoveWindow(f, 0, 26, w, h - 52, 1);
    pump(0);
    line(L"the whole screen, and back", top != without && dot(0, 100, 24) == top);
    HWND d = CreateDialogIndirectParamW(program, template(NUMBER(IDD_COLOURS)), f, 0, 0);
    DestroyWindow(d);
    SetWindowLongW(f, -20, 0);
    SHINITDLGINFO i = { 1, f, 1 | 2 };
    SHInitDialog(&i);
    GetWindowRect(f, &r);
    line(L"a dialog takes the screen", r.left == 0 && r.top == 26 && r.right == w && GetWindowLongW(f, -20) & 0x80000000);
    int s = sheet(f, 1);
    line(L"a property sheet there", s > 0 && stage == (2 | 4 | 16 | 32) && applied == 3);
    DestroyWindow(b);
    DestroyWindow(f);
}

/* ---- the window that stays ---- */

static HWND views[8], bar, tabs, status;
static HANDLE images;
static int wrong_ones;
static void arrange(HWND h) {
    RECT r, s = { 0 };
    GetClientRect(h, &r);
    if (bar && !SHFindMenuBar) r.top += CommandBar_Height(bar);
    if (status) { SendMessageW(status, WM_SIZE, 0, 0); GetClientRect(status, &s); r.bottom -= s.bottom; }
    MoveWindow(tabs, r.left, r.top, r.right - r.left, r.bottom - r.top, 1);
    send(tabs, TCM_ADJUSTRECT, 0, &r);
    MoveWindow(views[0], r.left, r.top, r.right - r.left, r.bottom - r.top, 1);
    MoveWindow(views[1], r.left, r.top, r.right - r.left, r.bottom - r.top, 1);
}
static void turn(HWND h) {
    int t = send(tabs, TCM_GETCURSEL, 0, 0);
    ShowWindow(views[0], t == 0 ? SW_SHOW : 0);
    ShowWindow(views[1], t == 1 ? SW_SHOW : 0);
    for (int i = 2; i < 5; i++) ShowWindow(views[i], t == 2 ? SW_SHOW : 0);
    for (int i = 5; i < 8; i++) ShowWindow(views[i], t == 3 ? SW_SHOW : 0);
    if (t < 3) SetFocus(views[t]); else SetFocus(views[6]);
}
static void status_says(const WCHAR *what, int n) { WCHAR s[60]; wsprintfW(s, what, n); send(status, SB_SETTEXT, 0, s); }
static void build(HWND h, int pocket_pc) {
    images = ImageList_Create(16, 16, 1, 16, 4);
    HDC dc = GetDC(h), m = CreateCompatibleDC(dc);
    static const COLORREF colors[] = { 0x0000c0, 0x00c000, 0xc00000, 0x00c0c0, 0xc0c000, 0xc000c0, 0x404040, 0x0080ff };
    HANDLE b = CreateCompatibleBitmap(dc, 256, 16), old = SelectObject(m, b);
    for (int i = 0; i < 16; i++) {
        HANDLE pink = CreateSolidBrush(0xff00ff), c = CreateSolidBrush(colors[i % 8]), dark = CreateSolidBrush(0x202020);
        FillRect(m, &(RECT){ i * 16, 0, i * 16 + 16, 16 }, pink);
        FillRect(m, &(RECT){ i * 16 + 2, 3, i * 16 + 14, 14 }, dark);
        FillRect(m, &(RECT){ i * 16 + 3, 4, i * 16 + 13, 13 }, c);
        DeleteObject(pink); DeleteObject(c); DeleteObject(dark);
    }
    SelectObject(m, old);
    ImageList_AddMasked(images, b, 0xff00ff);
    DeleteObject(b);
    DeleteDC(m);
    ReleaseDC(h, dc);

    if (pocket_pc) bar = menu_bar(h);
    else {
        bar = CommandBar_Create(program, h, 1);
        CommandBar_InsertMenubar(bar, program, IDR_MENU, 0);
        CommandBar_AddBitmap(bar, (HANDLE)HINST_COMMCTRL, 0, 15, 16, 16);
        static const TBBUTTON buttons[] = { { 6, CM_NEW, 4, 0, 0, 0, -1 }, { 7, CM_OPEN, 0, 0, 0, 0, -1 }, { 0, 0, 4, 1, 0, 0, -1 }, { 12, CM_SHEET, 4, 0, 0, 0, -1 }, { 10, CM_BOLD, 4, 2, 0, 0, -1 } };
        send(bar, TB_BUTTONSTRUCTSIZE, sizeof *buttons, 0);
        send(bar, TB_ADDBUTTONS, 5, buttons);
        CommandBar_AddAdornments(bar, 0, 0);
    }
    status = CreateStatusWindowW(WS_CHILD | WS_VISIBLE, wrong_ones ? L"Checks are WRONG" : L"Ready", h, 9);
    int parts[2] = { GetSystemMetrics(0) - 90, -1 };
    send(status, SB_SETPARTS, 2, parts);
    send(status, SB_SETTEXT, 1, L"pico-pxa");
    tabs = child(L"SysTabControl32", 0x04000000, 0, 0, 100, 100, h, 10);          /* WS_CLIPSIBLINGS */
    static const WCHAR *const names[] = { L"List", L"Tree", L"Dates", L"Others" };
    for (int i = 0; i < 4; i++) send(tabs, TCM_INSERTITEM, i, &(TCITEM){ .mask = 1, .text = names[i] });
    HWND l = views[0] = table(h, WS_BORDER | 1 | 0x200 | 8, 0, 0, 10, 10);
    send(l, LVM_SETIMAGELIST, 1, images);
    send(l, LVM_SETEXSTYLE, 0, (void *)0x20);
    rows(l);
    send(l, LVM_SETITEMSTATE, 2, &(LVITEM){ .state = 3, .state_mask = 3 });
    HWND t = views[1] = child(L"SysTreeView32", WS_BORDER | 7 | 8 | 0x20, 0, 0, 10, 10, h, 11);
    send(t, TVM_SETIMAGELIST, 0, images);
    static const WCHAR *const kinds[] = { L"Animals", L"Plants", L"Stones" }, *const what[] = { L"dog", L"cat", L"bee", L"oak", L"rose", L"moss", L"flint", L"marble", L"slate" };
    for (int i = 0; i < 3; i++) {
        HTREEITEM p = add(t, TVI_ROOT, TVI_LAST, kinds[i], i);
        for (int k = 0; k < 3; k++) { HTREEITEM q = add(t, p, TVI_LAST, what[i * 3 + k], 10 + i * 3 + k); if (!k) for (int j = 0; j < 4; j++) add(t, q, TVI_LAST, L"one of them", 50 + j); }
        if (!i) send(t, TVM_EXPAND, 2, p);
    }
    int y = pocket_pc ? 34 : 58, wide = GetSystemMetrics(0) > 300;
    views[2] = child(L"SysMonthCal32", WS_BORDER | (pocket_pc && wide ? 0x10 : 0), 10, y, 10, 10, h, 12);
    RECT r;
    send(views[2], MCM_GETMINREQRECT, 0, &r);
    MoveWindow(views[2], 10, y, r.right, r.bottom, 0);
    views[3] = wide ? child(L"SysDateTimePick32", 0, 180, y, 120, 20, h, 13) : child(L"SysDateTimePick32", 0, 10, y + r.bottom + 4, 100, 20, h, 13);
    views[4] = wide ? child(L"SysDateTimePick32", 9, 180, y + 28, 120, 20, h, 14) : child(L"SysDateTimePick32", 9, 120, y + r.bottom + 4, 100, 20, h, 14);
    views[5] = child(L"msctls_progress32", 0, 14, y + 4, 190, 14, h, 15);
    views[6] = child(L"msctls_trackbar32", 1, 10, y + 30, 200, 28, h, 16);
    send(views[6], TBM_SETTICFREQ, 10, 0);
    send(views[6], TBM_SETPOS, 1, (void *)40);
    send(views[5], PBM_SETPOS, 40, 0);
    views[7] = child(L"EDIT", WS_BORDER | 0x2000, 14, y + 70, 60, 18, h, 17);
    CreateUpDownControl(WS_CHILD | WS_VISIBLE | 0x26, 0, 0, 0, 0, h, 18, program, views[7], 100, 0, 40);
    SetWindowPos(tabs, (HWND)1, 0, 0, 0, 0, 0x13);                                 /* HWND_BOTTOM: below what lies on it */
    arrange(h);
    turn(h);
}
static int stays(HWND h, DWORD message, DWORD wparam, int lparam) {
    switch (message) {
    case WM_SIZE: if (tabs) arrange(h); return 0;
    case WM_SETFOCUS: if (tabs) turn(h); return 0;
    case WM_NOTIFY: {
        const NMHDR *n = (const void *)lparam;
        if (n->from == tabs && n->code == TCN_SELCHANGE) turn(h);
        if (n->code == LVN_ITEMCHANGED && ((const NMLISTVIEW *)n)->state & 2) status_says(L"Line %d", ((const NMLISTVIEW *)n)->item);
        if (n->code == LVN_COLUMNCLICK) { static int sign = 1; send(n->from, LVM_SORTITEMS, sign, by_number); sign = -sign; }
        if (n->code == TVN_SELCHANGED) status_says(L"Node %d", ((const NMTREEVIEW *)n)->new.param);
        if (n->code == MCN_SELCHANGE) send(views[3], DTM_SETSYSTEMTIME, 0, (const SYSTEMTIME *)(n + 1));
        return n->code == LVN_ENDLABELEDIT || n->code == TVN_ENDLABELEDIT;
    }
    case WM_HSCROLL: { int at = send(views[6], TBM_GETPOS, 0, 0); send(views[5], PBM_SETPOS, at, 0); status_says(L"%d of 100", at); return 0; }
    case WM_COMMAND: {
        int id = wparam & 0xffff;
        if (id >= CM_LIST && id <= CM_REST) { send(tabs, TCM_SETCURSEL, id - CM_LIST, 0); turn(h); }
        else if (id == CM_SHEET) status_says(L"The sheet's answer: %d", sheet(h, 0));
        else if (id == CM_NEW || id == CM_BOLD) status_says(L"Command %d", id);
        else if (id == CM_EXIT || id == IDCANCEL) DestroyWindow(h);
        return 0;
    }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, message, wparam, lparam);
}

int WinMainCRTStartup(HANDLE instance, HANDLE prev, const WCHAR *args) {
    program = instance;
    WNDCLASS c = { .lpfnWndProc = frame, .name = L"pxa-frame", .hbrBackground = (HANDLE)6 }, k = { .lpfnWndProc = stays, .name = L"pxa-stays", .hbrBackground = (HANDLE)16 };
    RegisterClassW(&c);
    RegisterClassW(&k);
    static const DWORD all[2] = { 8, 0xffff };
    InitCommonControlsEx(all);
    if (args[0] != 's' && args[0] != 'p') {
        bars();
        small();
        lists();
        trees();
        dates();
        sheets();
        arrays();
        files();
        pocket();
        NKDbgPrintfW(L"%d wrong\r\n", bad);
        wrong_ones = bad;
    }
    if (args[0] == 'q') return bad;
    if (args[0] != 's') shell();
    HWND h = CreateWindowExW(0, L"pxa-stays", L"Common controls", WS_VISIBLE, 0x80000000, 0x80000000, 0x80000000, 0x80000000, 0, 0, program, 0);
    if (args[0] != 's') MoveWindow(h, 0, 26, GetSystemMetrics(0), GetSystemMetrics(1) - 52, 0);
    build(h, args[0] != 's');
    MSG m;
    HANDLE keys = LoadAcceleratorsW(program, (const WCHAR *)IDR_KEYS);
    while (GetMessageW(&m, 0, 0, 0)) {          /* the keys: not while a name is changed in the list or the tree */
        if (GetParent(m.hwnd) == h && TranslateAcceleratorW(h, keys, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return bad;
}
