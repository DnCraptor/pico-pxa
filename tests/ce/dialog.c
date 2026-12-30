/*
 * pico-pxa: dialogs, menus and the standard controls, as a program for Windows CE uses them. First it
 * checks itself: every line in the debug output ends with "ok" if it is right. Then a dialog with all
 * the controls stays, until OK, Cancel, Escape or its cross. The exit code is the number of lines that
 * are wrong. "dialog quick" does not stay, "dialog show" does not check.
 * SPDX-License-Identifier: MIT
 */
#include "dialog.h"

#include "user.h"

/* ---- a dialog with all controls ---- */

static int all(HWND h, DWORD message, DWORD wparam, int lparam) {
    note(h, message, wparam, lparam);
    if (message == WM_INITDIALOG) return lparam != 6;
    return 0;
}
static int id_now(void) { return GetDlgCtrlID(GetFocus()); }
static void tab(HWND h, int with) { if (with) press_with(with, VK_TAB); else press(VK_TAB); pump(h); }

static void dialogs(void) {
    noted = 0;
    HWND h = CreateDialogIndirectParamW(program, template(NUMBER(IDD_ALL)), 0, all, 5);
    line(L"a dialog", IsWindow(h) && !IsWindowVisible(h) && notes[seen(0x30)].message == WM_INITDIALOG && notes[seen(0x30)].lparam == 5 && (HWND)notes[seen(0x30)].wparam == GetDlgItem(h, ID_NAME));
    if (!h) return;
    ShowWindow(h, 5);
    pump(h);
    RECT r, q = { 4, 8, 40, 80 };
    GetClientRect(h, &r);
    MapDialogRect(h, &q);
    line(L"its size", r.right == 312 && r.bottom == 213 && q.left == 6 && q.top == 13 && q.right == 60 && q.bottom == 130);
    GetWindowRect(GetDlgItem(h, 1), &r);
    MapWindowPoints(0, h, (POINT *)&r, 2);
    line(L"a control's place", r.left == 161 && r.top == 171 && r.right - r.left == 69 && r.bottom - r.top == 21);
    line(L"class and text", GetClassNameW(GetDlgItem(h, ID_CHECK), text, 20) == 6 && (text[1] | 32) == 'u' && same(text_of(GetDlgItem(h, ID_CHECK)), L"&Check") && same(text_of(h), L"Controls of pico-pxa"));
    line(L"the focus on the first one", id_now() == ID_NAME && GetActiveWindow() == h);
    tab(h, 0);
    int second = id_now();
    tab(h, 0); tab(h, 0); tab(h, 0);
    line(L"Tab", second == ID_AGE && id_now() == ID_RED);       /* past the check box and the note */
    tab(h, VK_SHIFT);
    line(L"Shift with Tab", id_now() == ID_NOTE);
    press_with(VK_MENU, 'A');
    pump(h);
    line(L"a letter goes to the next one", id_now() == ID_AGE);
    press_with(VK_MENU, 'C');
    pump(h);
    line(L"a letter checks", id_now() == ID_CHECK && SendDlgItemMessageW(h, ID_CHECK, BM_GETCHECK, 0, 0) == 1 && commands(ID_CHECK, 0) == 1);
    CheckRadioButton(h, ID_RED, ID_BLUE, ID_RED);
    SetFocus(GetDlgItem(h, ID_RED));
    noted = 0;
    press(VK_RIGHT);
    pump(h);
    line(L"an arrow takes the next radio button", id_now() == ID_GREEN && commands(ID_GREEN, 0) == 1 && SendDlgItemMessageW(h, ID_GREEN, BM_GETCHECK, 0, 0) == 1 && !SendDlgItemMessageW(h, ID_RED, BM_GETCHECK, 0, 0));
    line(L"a group goes round", GetNextDlgGroupItem(h, GetDlgItem(h, ID_BLUE), 0) == GetDlgItem(h, ID_RED) && GetNextDlgTabItem(h, GetDlgItem(h, 2), 0) == GetDlgItem(h, ID_NAME));
    SendDlgItemMessageW(h, ID_THREE, BM_CLICK, 0, 0);
    int one = SendDlgItemMessageW(h, ID_THREE, BM_GETCHECK, 0, 0);
    SendDlgItemMessageW(h, ID_THREE, BM_CLICK, 0, 0);
    int two = SendDlgItemMessageW(h, ID_THREE, BM_GETCHECK, 0, 0);
    SendDlgItemMessageW(h, ID_THREE, BM_CLICK, 0, 0);
    line(L"three states", one == 1 && two == 2 && !SendDlgItemMessageW(h, ID_THREE, BM_GETCHECK, 0, 0));
    noted = 0;
    click_on(GetDlgItem(h, ID_CHECK), 5, 5);
    pump(h);
    line(L"a click on a check box", !SendDlgItemMessageW(h, ID_CHECK, BM_GETCHECK, 0, 0) && commands(ID_CHECK, 0) == 1);
    SetFocus(GetDlgItem(h, ID_NAME));
    press(VK_RETURN);
    pump(h);
    line(L"Enter is the default button", commands(1, 0) == 1);
    SetFocus(GetDlgItem(h, ID_BOX));
    pump(h);
    line(L"the button with the focus gets it", (GetWindowLongW(GetDlgItem(h, ID_BOX), -16) & 15) == 1 && !(GetWindowLongW(GetDlgItem(h, 1), -16) & 15));
    press(VK_RETURN);
    press(VK_ESCAPE);
    pump(h);
    line(L"Enter there, Escape", commands(ID_BOX, 0) == 1 && commands(2, 0) == 1);
    int good = 0;
    SetDlgItemInt(h, ID_AGE, -42, 1);
    line(L"numbers", GetDlgItemTextW(h, ID_AGE, text, 20) == 3 && same(text, L"-42") && GetDlgItemInt(h, ID_AGE, &good, 1) == (DWORD)-42 && good && (SetDlgItemTextW(h, ID_AGE, L"x"), GetDlgItemInt(h, ID_AGE, &good, 1), !good));
    DestroyWindow(h);
}
static int asked(HWND h, DWORD message, DWORD wparam, int lparam) {
    if (message == WM_INITDIALOG) {
        SetDlgItemTextW(h, 10, (const WCHAR *)lparam);
        return 1;
    }
    if (message == WM_COMMAND && (wparam & 0xffff) <= 2) { GetDlgItemTextW(h, 10, text, 200); EndDialog(h, (wparam & 0xffff) + 70); return 1; }
    return 0;
}
static int plain(HWND h, DWORD message, DWORD wparam, int lparam) {
    note(h, message, wparam, lparam);
    if (message == WM_CTLCOLOREDIT && (HWND)GetWindowLongW(h, -21) == (HWND)7) return (int)GetSysColorBrush(13);
    return DefWindowProcW(h, message, wparam, lparam);
}
static HWND owner(void) { return CreateWindowExW(0, L"pxa-plain", L"", WS_POPUP | WS_VISIBLE, 0, 0, GetSystemMetrics(0), GetSystemMetrics(1), 0, 0, 0, 0); }
static void modal(void) {
    HWND o = owner();
    pump(0);
    press('H');                                 /* over the text, which is selected */
    press('i');
    press(VK_RETURN);
    int r = DialogBoxIndirectParamW(program, template(L"ask"), o, asked, (int)L"some text");
    line(L"a modal dialog", r == 71 && (text[0] | 32) == 'h' && text[1] && !text[2]);
    line(L"its owner is active again", IsWindowEnabled(o) && GetActiveWindow() == o);
    press(VK_ESCAPE);
    r = DialogBoxIndirectParamW(program, template(L"ask"), o, asked, (int)L"some text");
    line(L"Escape", r == 72 && same(text, L"some text"));
    press(VK_RETURN);
    r = MessageBoxW(o, L"The second button has the focus.", L"One", 4 | 0x100 | 0x20);
    press(VK_LEFT);
    press(VK_SPACE);
    int s = MessageBoxW(o, L"To the first one", L"Two", 1 | 0x100 | 0x40);
    press_with(VK_MENU, 'I');
    int t = MessageBoxW(o, L"A letter", L"Three", 2 | 0x10);
    press(VK_ESCAPE);
    int u = MessageBoxW(o, L"Escape for the only button", L"Four", 0x30);
    line(L"message boxes", r == 7 && s == 1 && t == 5 && u == 1);
    DestroyWindow(o);
}

/* ---- menus ---- */

static void menus(void) {
    HWND o = owner();
    HMENU bar = LoadMenuW(program, NUMBER(IDM_POPUP)), m = GetSubMenu(bar, 0), size = GetSubMenu(m, 5);
    MENUITEMINFO i = { .size = sizeof i, .mask = 0x1 | 0x2 | 0x4 | 0x10, .text = text, .cch = 200 };
    line(L"a menu", bar && m && size && !GetSubMenu(m, 0) && GetMenuItemInfoW(m, 0, 1, &i) && i.id == CM_NEW && same(text, L"&New\tCtrl+N"));
    i.cch = 200;
    line(L"its states", GetMenuItemInfoW(m, CM_SAVE, 0, &i) && i.state & 3 && CheckMenuItem(m, CM_WRAP, 0) == 8 && CheckMenuItem(m, CM_WRAP, 8) == 0 && CheckMenuRadioItem(size, CM_SMALL, CM_HUGE, CM_LARGE, 0)
        && GetMenuItemInfoW(size, 1, 1, &i) && i.state & 8);
    pump(0);
    noted = 0;
    press(VK_DOWN);
    press(VK_DOWN);
    press(VK_RETURN);
    int r = TrackPopupMenuEx(m, 0x100, 20, 20, o, 0);
    line(L"by the arrows", r == CM_OPEN && seen(WM_INITMENUPOPUP) == 1 && seen(WM_MENUSELECT) >= 3 && !commands(CM_OPEN, 0));
    press('Z');                                 /* opens the submenu, on its first item */
    press(VK_DOWN);
    press(VK_RETURN);
    r = TrackPopupMenuEx(m, 0x100, 20, 20, o, 0);
    line(L"a submenu, by its letter", r == CM_LARGE);
    press('S');                                 /* it is grey */
    press(VK_ESCAPE);
    r = TrackPopupMenuEx(m, 0x100, 20, 20, o, 0);
    line(L"a grey one, Escape", !r);
    noted = 0;
    click(40, 20 + 1 + 17 + 8);                 /* the second one */
    r = TrackPopupMenuEx(m, 0, 20, 20, o, 0);
    pump(0);
    line(L"by the mouse, with WM_COMMAND", r && commands(CM_OPEN, 0) == 1);
    click(300, 200);
    r = TrackPopupMenuEx(m, 0x100, 20, 20, o, 0);
    line(L"a click beside it", !r);
    HMENU ex = LoadMenuW(program, NUMBER(IDM_EX));
    i.cch = 200;
    line(L"an extended one", GetMenuItemInfoW(GetSubMenu(ex, 1), 0, 1, &i) && i.id == 303 && i.type & 0x200 && i.state & 8 && same(text, L"Inner"));
    HMENU own = CreatePopupMenu();
    AppendMenuW(own, 0, 1, L"One");
    AppendMenuW(own, 0, 3, L"Three");
    InsertMenuW(own, 3, 0, 2, L"Two");
    EnableMenuItem(own, 1, 1);
    DeleteMenu(own, 0, 0x400);
    press('T');                                 /* both begin with it: the next one */
    press('T');
    press(VK_RETURN);
    r = TrackPopupMenuEx(own, 0x100, 20, 20, o, 0);
    line(L"one that the program makes", r == 3);
    line(L"destroyed", DestroyMenu(own) && !DestroyMenu(own) && DestroyMenu(ex) && DestroyMenu(bar) && !DestroyMenu(m));
    DestroyWindow(o);
}

/* ---- the controls, one by one ---- */

static HWND control(const WCHAR *class, DWORD style, int x, int y, int w, int h, HWND parent, int id) {
    return CreateWindowExW(0, class, 0, style | WS_CHILD | WS_VISIBLE, x, y, w, h, parent, (HANDLE)id, program, 0);
}
static void type(const WCHAR *s) { for (; *s; s++) if (*s >= 'A' && *s <= 'Z') press_with(VK_SHIFT, *s); else press(*s >= 'a' && *s <= 'z' ? *s - 32 : *s); pump(0); }
static void edits(void) {
    HWND o = owner(), e = control(L"EDIT", WS_BORDER | 0x80, 10, 10, 60, 18, o, 50);
    SetFocus(e);
    noted = 0;
    type(L"Hello there everyone");
    DWORD a, b;
    SendMessageW(e, EM_GETSEL, (DWORD)&a, (int)&b);
    line(L"typed", same(text_of(e), L"Hello there everyone") && a == 20 && b == 20 && commands(50, 0x300) == 20);
    press(VK_HOME);
    press_with(VK_CONTROL, VK_RIGHT);
    keybd_event(VK_SHIFT, 0, 0, 0);
    press(VK_END);
    keybd_event(VK_SHIFT, 0, 2, 0);
    press_with(VK_CONTROL, 'X');
    pump(0);
    line(L"cut", same(text_of(e), L"Hello ") && IsClipboardFormatAvailable(13) && IsClipboardFormatAvailable(1));
    press_with(VK_CONTROL, 'V');
    press_with(VK_CONTROL, 'V');
    pump(0);
    line(L"pasted twice", same(text_of(e), L"Hello there everyonethere everyone"));
    press_with(VK_CONTROL, 'Z');
    pump(0);
    line(L"undone", same(text_of(e), L"Hello there everyone") && SendMessageW(e, EM_CANUNDO, 0, 0));
    SendMessageW(e, EM_LIMITTEXT, 22, 0);
    type(L"abc");
    line(L"no more than the limit", same(text_of(e), L"Hello there everyoneab") && commands(50, 0x501) == 1);
    HWND n = control(L"EDIT", WS_BORDER | 0x2000, 10, 30, 60, 18, o, 51);
    SetFocus(n);
    type(L"1a2");
    line(L"only digits", same(text_of(n), L"12"));

    HWND m = control(L"EDIT", WS_BORDER | WS_VSCROLL | 4 | 0x40 | 0x1000, 10, 60, 100, 60, o, 52);
    SetFocus(m);
    SetWindowTextW(m, L"A line that is too long for it\r\nand another");
    int lines = SendMessageW(m, EM_GETLINECOUNT, 0, 0), last = SendMessageW(m, EM_LINEINDEX, lines - 1, 0);
    text[0] = 100;
    int got = SendMessageW(m, EM_GETLINE, lines - 1, (int)text);
    text[got] = 0;
    line(L"lines are wrapped", lines == 3 && last == 32 && same(text, L"and another"));
    press_with(VK_CONTROL, VK_END);
    press(VK_RETURN);
    press(VK_RETURN);
    type(L"end");
    SCROLLINFO s = { sizeof s, 23 };
    GetScrollInfo(m, 1, &s);
    line(L"it scrolls", SendMessageW(m, EM_GETLINECOUNT, 0, 0) == 5 && s.max == 4 && s.pos == 1 && s.page == 4);
    SendMessageW(m, EM_SETSEL, 2, 6);
    SendMessageW(m, EM_REPLACESEL, 1, (int)L"word");
    text_of(m);
    line(L"a part is replaced", text[0] == 'A' && text[2] == 'w' && text[5] == 'd' && text[6] == ' ');
    DestroyWindow(o);
}
static void lists(void) {
    HWND o = owner(), l = control(L"LISTBOX", WS_BORDER | WS_VSCROLL | 1 | 2, 10, 10, 80, 60, o, 60);
    static const WCHAR *const names[] = { L"pear", L"Apple", L"fig", L"cherry", L"Banana", L"date", L"grape" };
    for (int i = 0; i < 7; i++) SendMessageW(l, LB_ADDSTRING, 0, (int)names[i]);
    SendMessageW(l, LB_GETTEXT, 1, (int)text);
    line(L"a list in order", SendMessageW(l, LB_GETCOUNT, 0, 0) == 7 && same(text, L"Banana") && SendMessageW(l, LB_FINDSTRING, -1, (int)L"GR") == 5 && SendMessageW(l, LB_FINDSTRINGEXACT, -1, (int)L"GR") == -1);
    SendMessageW(l, LB_SETITEMDATA, 2, 77);
    SendMessageW(l, LB_DELETESTRING, 0, 0);
    line(L"what an item has goes along", SendMessageW(l, LB_GETITEMDATA, 1, 0) == 77);
    SCROLLINFO s = { sizeof s, 23 };
    GetScrollInfo(l, 1, &s);
    RECT r;
    GetClientRect(l, &r);
    line(L"whole lines", r.bottom == 56 && s.page == 4 && s.max == 5);
    noted = 0;
    click_on(l, 10, 14 * 2 + 3);
    pump(0);
    press(VK_DOWN);
    press(VK_DOWN);
    pump(0);
    line(L"chosen", SendMessageW(l, LB_GETCURSEL, 0, 0) == 4 && SendMessageW(l, LB_GETTOPINDEX, 0, 0) == 1 && commands(60, 1) == 3 && commands(60, 4) == 1 && GetFocus() == l);
    press('B');
    pump(0);
    line(L"by its letter", SendMessageW(l, LB_GETCURSEL, 0, 0) == 0);
    HWND m = control(L"LISTBOX", WS_BORDER | 1 | 0x800, 100, 10, 80, 60, o, 61);
    for (int i = 0; i < 4; i++) SendMessageW(m, LB_ADDSTRING, 0, (int)names[i]);
    click_on(m, 10, 3);
    keybd_event(VK_SHIFT, 0, 0, 0);
    press(VK_DOWN);
    press(VK_DOWN);
    keybd_event(VK_SHIFT, 0, 2, 0);
    pump(0);
    keybd_event(VK_CONTROL, 0, 0, 0);
    click_on(m, 10, 14 + 3);
    keybd_event(VK_CONTROL, 0, 2, 0);
    pump(0);
    int which[4] = { 9, 9, 9, 9 };
    line(L"several", SendMessageW(m, LB_GETSELCOUNT, 0, 0) == 2 && SendMessageW(m, LB_GETSELITEMS, 4, (int)which) == 2 && which[0] == 0 && which[1] == 2 && which[2] == 9);

    HWND c = control(L"COMBOBOX", 3 | WS_VSCROLL, 10, 90, 80, 100, o, 62);
    for (int i = 0; i < 7; i++) SendMessageW(c, CB_ADDSTRING, 0, (int)names[i]);
    GetWindowRect(c, &r);
    line(L"a combo box is closed", r.bottom - r.top == 20 && SendMessageW(c, CB_GETCURSEL, 0, 0) == -1 && !SendMessageW(c, CB_GETDROPPEDSTATE, 0, 0));
    SetFocus(c);
    noted = 0;
    press(VK_DOWN);
    press(VK_DOWN);
    pump(0);
    line(L"the arrows take one", same(text_of(c), L"Apple") && commands(62, 1) == 2 && !commands(62, 7));
    noted = 0;
    click_on(c, 70, 8);
    pump(0);
    line(L"it comes down", commands(62, 7) == 1 && SendMessageW(c, CB_GETDROPPEDSTATE, 0, 0));
    click(20, 110 + 1 + 14 * 2 + 4);                 /* the current one, Apple, is at the top */
    pump(0);
    line(L"a click takes one", same(text_of(c), L"cherry") && commands(62, 1) == 1 && commands(62, 8) == 1 && commands(62, 9) == 1 && !SendMessageW(c, CB_GETDROPPEDSTATE, 0, 0));
    press(VK_F4);
    press(VK_DOWN);
    press(VK_ESCAPE);
    pump(0);
    line(L"Escape takes it back", SendMessageW(c, CB_GETCURSEL, 0, 0) == 3 && commands(62, 10) == 1);
    click_on(c, 70, 8);
    click(250, 200);
    pump(0);
    line(L"a click beside it", commands(62, 10) == 2 && !SendMessageW(c, CB_GETDROPPEDSTATE, 0, 0));
    HWND d = control(L"COMBOBOX", 2 | 0x40 | 0x100 | WS_VSCROLL, 100, 90, 80, 100, o, 63);
    for (int i = 0; i < 7; i++) SendMessageW(d, CB_ADDSTRING, 0, (int)names[i]);
    SetFocus(d);
    noted = 0;
    type(L"new");
    line(L"one with an edit", same(text_of(d), L"new") && commands(63, 5) == 3 && GetParent(GetFocus()) == d);
    press(VK_DOWN);
    pump(0);
    line(L"an arrow there", same(text_of(d), L"Apple") && !SendMessageW(d, CB_GETCURSEL, 0, 0) && commands(63, 1) == 1 && commands(63, 5) == 3);
    HWND k = control(L"COMBOBOX", WS_VSCROLL, 190, 90, 80, 100, o, 64);
    GetWindowRect(k, &r);
    line(L"one of no kind", r.bottom - r.top == 20 && (GetWindowLongW(k, -16) & 3) == 2);
    DestroyWindow(o);
}
static int drawn, measured;
static int draws(HWND h, DWORD message, DWORD wparam, int lparam) {
    if (message == WM_MEASUREITEM) { measured++; ((MEASUREITEMSTRUCT *)lparam)->h = 11; return 1; }
    if (message == WM_DRAWITEM) {
        const DRAWITEMSTRUCT *d = (void *)lparam;
        drawn |= 1 << (d->type == 2 && d->data == d->item * 3 && d->rc.bottom - d->rc.top == 11 ? d->item : 31);
        FillRect(d->hdc, &d->rc, GetSysColorBrush(d->state & 1 ? 13 : 5));
        return 1;
    }
    if (message == WM_VSCROLL || message == WM_HSCROLL) note(h, message, wparam, lparam);
    return DefWindowProcW(h, message, wparam, lparam);
}
static WNDPROC before;
static int sub(HWND h, DWORD message, DWORD wparam, int lparam) {               /* no "x" gets through */
    if (message == WM_CHAR && wparam == 'x') return 0;
    return CallWindowProcW(before, h, message, wparam, lparam);
}
static void others(void) {
    WNDCLASS k = { .lpfnWndProc = draws, .name = L"pxa-draws", .hbrBackground = (HANDLE)6 };
    RegisterClassW(&k);
    HWND o = CreateWindowExW(0, L"pxa-draws", L"", WS_POPUP | WS_VISIBLE | WS_VSCROLL, 0, 0, 200, 160, 0, 0, 0, 0);
    HWND l = control(L"LISTBOX", 1 | 0x10 | 0x100, 10, 10, 80, 60, o, 70);
    for (int i = 0; i < 3; i++) SendMessageW(l, LB_ADDSTRING, 0, i * 3);
    SendMessageW(l, LB_SETCURSEL, 1, 0);
    pump(0);
    HDC dc = GetDC(l);
    line(L"the program draws the items", measured == 1 && drawn == 7 && GetPixel(dc, 5, 15) != GetPixel(dc, 5, 5) && GetPixel(dc, 5, 25) == GetPixel(dc, 5, 5));
    ReleaseDC(l, dc);
    HWND e = control(L"EDIT", WS_BORDER, 10, 80, 60, 18, o, 71);
    before = (WNDPROC)SetWindowLongW(e, -4, (int)sub);
    SetFocus(e);
    type(L"axb");
    line(L"a control's procedure is replaced", same(text_of(e), L"ab"));

    SCROLLINFO s = { sizeof s, 1 | 2 | 4, 0, 99, 20, 30 };
    SetScrollInfo(o, 1, &s, 1);
    noted = 0;
    click(194, 154);                            /* the lower arrow, then below the thumb */
    pump(0);
    click(194, 120);
    pump(0);
    line(L"a scroll bar in a frame", noted && (notes[0].wparam & 0xffff) == 1 && !notes[0].lparam && seen(WM_VSCROLL) == 4 && (notes[2].wparam & 0xffff) == 3 && (notes[3].wparam & 0xffff) == 8);
    HWND b = control(L"SCROLLBAR", 0, 10, 110, 100, 13, o, 72);
    SetScrollInfo(b, 2, &s, 1);
    noted = 0;
    click_on(b, 95, 5);
    pump(0);
    SetFocus(b);
    press(VK_LEFT);
    pump(0);
    s = (SCROLLINFO){ sizeof s, 23 };
    GetScrollInfo(b, 2, &s);
    line(L"one of its own", (notes[0].wparam & 0xffff) == 1 && notes[0].lparam == (int)b && seen(WM_HSCROLL) == 4 && !(notes[2].wparam & 0xffff) && s.max == 99 && s.page == 20 && s.pos == 30);
    dc = GetDC(o);
    FillRect(dc, &(RECT){ 120, 20, 140, 40 }, GetSysColorBrush(13));
    ValidateRect(o, 0);
    ScrollWindowEx(o, 0, 25, &(RECT){ 110, 0, 180, 100 }, 0, 0, 0, 2);
    RECT r;
    GetUpdateRect(o, &r, 0);
    line(L"a window scrolls", GetPixel(dc, 130, 50) == GetPixel(dc, 121, 45) && GetPixel(dc, 130, 50) != GetPixel(dc, 115, 50) && r.top == 0 && r.bottom == 25 && r.left == 110 && r.right == 180);
    COLORREF paper = GetPixel(dc, 150, 130);
    SetFocus(o);
    CreateCaret(o, 0, 2, 10);
    SetCaretPos(150, 125);
    ShowCaret(o);
    COLORREF on = GetPixel(dc, 150, 130);
    POINT p;
    GetCaretPos(&p);
    DestroyCaret();
    line(L"a caret", on != paper && GetPixel(dc, 150, 130) == paper && p.x == 150 && p.y == 125);
    ReleaseDC(o, dc);
    WCHAR *t = LocalAlloc(0, 8);
    memcpy(t, L"cat", 8);
    OpenClipboard(o);
    EmptyClipboard();
    SetClipboardData(13, t);
    const char *c = GetClipboardData(1);
    line(L"the clipboard in both kinds of text", c && c[0] == 'c' && c[2] == 't' && !c[3]);
    CloseClipboard();
    DestroyWindow(o);
}

/* ---- the dialog that stays ---- */

static void says(HWND h, const WCHAR *what, int n) { WCHAR s[80]; wsprintfW(s, L"%s %d", what, n); SetDlgItemTextW(h, ID_SAYS, s); }
static void popup(HWND h, int x, int y) {
    HMENU bar = LoadMenuW(program, NUMBER(IDM_POPUP));
    CheckMenuRadioItem(GetSubMenu(GetSubMenu(bar, 0), 5), CM_SMALL, CM_HUGE, CM_LARGE, 0);
    int r = TrackPopupMenuEx(GetSubMenu(bar, 0), 0x100, x, y, h, 0);
    if (r) says(h, L"The menu's", r);
    DestroyMenu(bar);
}
static int stays(HWND h, DWORD message, DWORD wparam, int lparam) {
    static const WCHAR *const days[] = { L"Monday", L"Tuesday", L"Wednesday", L"Thursday", L"Friday", L"Saturday", L"Sunday" };
    switch (message) {
    case WM_INITDIALOG: {
        for (int i = 0; i < 7; i++) for (int k = 0; k < 3; k++) SendDlgItemMessageW(h, ID_LIST + k, k ? CB_ADDSTRING : LB_ADDSTRING, 0, (int)days[i]);
        SendDlgItemMessageW(h, ID_LIST, LB_SETCURSEL, 1, 0);
        SendDlgItemMessageW(h, ID_COMBO, CB_SETCURSEL, 2, 0);
        SetDlgItemTextW(h, ID_NAME, L"pico-pxa");
        SetDlgItemInt(h, ID_AGE, 2026, 0);
        SetDlgItemTextW(h, ID_NOTE, L"Several lines, which are wrapped at the right end.\r\nAnd one more.");
        CheckRadioButton(h, ID_RED, ID_BLUE, ID_GREEN);
        SendDlgItemMessageW(h, ID_THREE, BM_SETCHECK, 2, 0);
        SendDlgItemMessageW(h, ID_CHECK, BM_SETCHECK, 1, 0);
        SCROLLINFO s = { sizeof s, 7, 0, 109, 10, 25 };
        SetScrollInfo(GetDlgItem(h, ID_BAR), 2, &s, 1);
        if (bad) says(h, L"Checks that are WRONG:", bad); else SetDlgItemTextW(h, ID_SAYS, L"All checks are right");
        return 1;
    }
    case WM_COMMAND: {
        int id = wparam & 0xffff, code = wparam >> 16;
        if (id == 1 || id == 2) EndDialog(h, id);
        else if (id == ID_BOX) says(h, L"The answer:", MessageBoxW(h, L"This is a message box, made of the same controls.\nDo you like it?", L"A question", 3 | 0x20));
        else if (id == ID_MENU) { RECT r; GetWindowRect(GetDlgItem(h, ID_MENU), &r); popup(h, r.left, r.bottom); }
        else if (id == ID_LIST && code == 1) says(h, L"The list's", SendDlgItemMessageW(h, ID_LIST, LB_GETCURSEL, 0, 0));
        else if ((id == ID_COMBO || id == ID_DROP) && code == 1) says(h, L"The box's", SendDlgItemMessageW(h, id, CB_GETCURSEL, 0, 0));
        return 1;
    }
    case WM_HSCROLL: {
        SCROLLINFO s = { sizeof s, 23 };
        GetScrollInfo((HWND)lparam, 2, &s);
        static const signed char by[] = { -1, 1, -10, 10 };
        int code = wparam & 0xffff;
        if (code < 4) s.pos += by[code]; else if (code < 6) s.pos = s.track;
        s.mask = 4;
        SetScrollInfo((HWND)lparam, 2, &s, 1);
        GetScrollInfo((HWND)lparam, 2, &s);
        says(h, L"The bar's", s.pos);
        return 1;
    }
    case WM_RBUTTONDOWN: { POINT p = { (short)lparam, lparam >> 16 }; MapWindowPoints(h, 0, &p, 1); popup(h, p.x, p.y); return 1; }
    }
    return 0;
}

int WinMainCRTStartup(HANDLE instance, HANDLE prev, const WCHAR *args) {
    program = instance;
    WNDCLASS c = { .lpfnWndProc = plain, .name = L"pxa-plain", .hbrBackground = (HANDLE)6 };
    RegisterClassW(&c);
    if (args[0] != 's') {
        dialogs();
        modal();
        menus();
        edits();
        lists();
        others();
        NKDbgPrintfW(L"%d wrong\r\n", bad);
    }
    if (args[0] != 'q') DialogBoxIndirectParamW(program, template(NUMBER(IDD_ALL)), 0, stays, 0);
    return bad;
}
