/*
 * pico-pxa: what dialogs, menus and the standard controls share: numbers of Win32 and small helpers.
 * SPDX-License-Identifier: MIT
 *
 * The controls are window classes like a program's, with native window procedures. A program may
 * call them (GetWindowLong(GWL_WNDPROC), CallWindowProc), so they rely on nothing but their
 * window's extra words, of which they have the first ones.
 */
#ifndef CE_CONTROL_H
#define CE_CONTROL_H

#include "gwe_api.h"

enum { WS_GROUP = 0x20000, WS_TABSTOP = 0x10000, WS_EX_NOACTIVATE = 0x8000000, WS_EX_STATICEDGE = 0x20000 };
enum { WM_CANCELMODE = 0x1f, WM_NEXTDLGCTL = 0x28, WM_DRAWITEM = 0x2b, WM_MEASUREITEM, WM_DELETEITEM, WM_VKEYTOITEM, WM_CHARTOITEM, WM_SETFONT, WM_GETFONT,
       WM_COMPAREITEM = 0x39, WM_GETDLGCODE = 0x87, WM_INITDIALOG = 0x110, WM_HSCROLL = 0x114, WM_VSCROLL, WM_INITMENUPOPUP = 0x117, WM_MENUSELECT = 0x11f, WM_MENUCHAR,
       WM_CTLCOLOREDIT = 0x133, WM_CTLCOLORLISTBOX, WM_CTLCOLORBTN, WM_CTLCOLORSCROLLBAR = 0x137, WM_CTLCOLORSTATIC, WM_ENTERMENULOOP = 0x211, WM_EXITMENULOOP,
       WM_CAPTURECHANGED = 0x215, WM_CUT = 0x300, WM_COPY, WM_PASTE, WM_CLEAR, WM_UNDO, DM_GETDEFID = 0x400, DM_SETDEFID };
enum { DLGC_WANTARROWS = 1, DLGC_WANTTAB = 2, DLGC_WANTALLKEYS = 4, DLGC_HASSETSEL = 8, DLGC_DEFPUSHBUTTON = 0x10, DLGC_UNDEFPUSHBUTTON = 0x20,
       DLGC_RADIOBUTTON = 0x40, DLGC_WANTCHARS = 0x80, DLGC_STATIC = 0x100, DLGC_BUTTON = 0x2000 };
enum { BS_PUSHBUTTON, BS_DEFPUSHBUTTON, BS_CHECKBOX, BS_AUTOCHECKBOX, BS_RADIOBUTTON, BS_3STATE, BS_AUTO3STATE, BS_GROUPBOX, BS_USERBUTTON, BS_AUTORADIOBUTTON, BS_OWNERDRAW = 11 };
enum { BM_GETCHECK = 0xf0, BM_SETCHECK, BM_GETSTATE, BM_SETSTATE, BM_SETSTYLE, BM_CLICK, BM_GETIMAGE, BM_SETIMAGE };
enum { SBM_SETPOS = 0xe0, SBM_GETPOS, SBM_SETRANGE, SBM_GETRANGE, SBM_ENABLE_ARROWS, SBM_SETRANGEREDRAW = 0xe6, SBM_SETSCROLLINFO = 0xe9, SBM_GETSCROLLINFO };
enum { SB_LINEUP, SB_LINEDOWN, SB_PAGEUP, SB_PAGEDOWN, SB_THUMBPOSITION, SB_THUMBTRACK, SB_TOP, SB_BOTTOM, SB_ENDSCROLL };
enum { SB_HORZ, SB_VERT, SB_CTL, SIF_RANGE = 1, SIF_PAGE = 2, SIF_POS = 4, SIF_DISABLENOSCROLL = 8, SIF_TRACKPOS = 16, SIF_ALL = 23 };
enum { EM_GETSEL = 0xb0, EM_SETSEL, EM_REPLACESEL = 0xc2, EM_LIMITTEXT = 0xc5 };
enum { VK_BACK = 8, VK_TAB, VK_RETURN = 13, VK_SHIFT = 0x10, VK_CONTROL, VK_MENU, VK_ESCAPE = 0x1b, VK_SPACE = 0x20, VK_PRIOR, VK_NEXT, VK_END, VK_HOME, VK_LEFT, VK_UP,
       VK_RIGHT, VK_DOWN, VK_INSERT = 0x2d, VK_DELETE, VK_F4 = 0x73, VK_F10 = 0x79 };
enum { DT_CENTER = 1, DT_RIGHT = 2, DT_VCENTER = 4, DT_WORDBREAK = 0x10, DT_SINGLELINE = 0x20, DT_EXPANDTABS = 0x40, DT_CALCRECT = 0x400, DT_NOPREFIX = 0x800, DT_END_ELLIPSIS = 0x8000 };
enum { COLOR_WINDOW = 5, COLOR_WINDOWTEXT = 8, COLOR_MENU = 4, COLOR_MENUTEXT = 7, COLOR_HIGHLIGHT = 13, COLOR_HIGHLIGHTTEXT, COLOR_BTNFACE, COLOR_GRAYTEXT = 17, COLOR_BTNTEXT };
enum { EDGE_RAISED = 5, EDGE_SUNKEN = 10, BDR_SUNKENOUTER = 2, BF_RECT = 15, BF_MIDDLE = 0x800 };
enum { DFC_CAPTION = 1, DFC_MENU, DFC_SCROLL, DFC_BUTTON, DFCS_INACTIVE = 0x100, DFCS_PUSHED = 0x200, DFCS_CHECKED = 0x400 };
enum { ODT_MENU = 1, ODT_LISTBOX, ODT_COMBOBOX, ODT_BUTTON, ODT_STATIC, ODA_DRAWENTIRE = 1, ODA_SELECT = 2, ODA_FOCUS = 4,
       ODS_SELECTED = 1, ODS_GRAYED = 2, ODS_DISABLED = 4, ODS_CHECKED = 8, ODS_FOCUS = 16, ODS_COMBOBOXEDIT = 0x1000 };
typedef struct { uint32_t type, id, item, action, state, hwnd, hdc; rect_t r; uint32_t data; } drawitem_t;     /* a DRAWITEMSTRUCT */
typedef struct { uint32_t type, id, item, w, h, data; } measureitem_t;
typedef struct { uint32_t param, instance, menu, parent; int32_t cy, cx, y, x; uint32_t style, title, class, ex; } create_t;    /* a CREATESTRUCT */
typedef struct { uint32_t hdc, erase; rect_t rc; uint32_t restore, inc; uint8_t reserved[32]; } paint_t;
typedef struct { uint32_t size, mask; int32_t min, max; uint32_t page; int32_t pos, track; } scrollinfo_t;

#define P(...) ((uint32_t)(uintptr_t)(__VA_ARGS__))             /* an argument for an API function */

/* ---- control.c ---- */

void controls_start(void);                      /* the classes */
void control_class(const WCHAR *name, uint32_t style, uint32_t (*proc)(uint32_t, uint32_t, uint32_t, uint32_t), uint32_t extra);
void control_notify(uint32_t h, uint32_t code); /* WM_COMMAND to the parent */
void control_redraw(uint32_t h);                /* all of it is to be painted */
/* For painting: the parent has its say about the colours (WM_CTLCOLORxxx); a brush for the background */
uint32_t control_colors(uint32_t h, uint32_t hdc, uint32_t message);
static inline rect_t control_rect(const window_t *w) { return (rect_t){ 0, 0, w->client.r - w->client.l, w->client.b - w->client.t }; }
/* Text that cannot be chosen: grey with a light edge */
void control_text(uint32_t hdc, const WCHAR *s, uint32_t n, const rect_t *r, uint32_t flags, bool gray);
void control_part(dc_t *d, const rect_t *r, uint32_t type, uint32_t state);     /* DrawFrameControl */
/* The proc's: button.c, scroll.c, edit.c, list.c, combo.c, dialog.c */
uint32_t button_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t static_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t scrollbar_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t edit_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t list_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t combo_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t menu_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);

/* SetWindowPos */
enum { SWP_NOSIZE = 1, SWP_NOMOVE = 2, SWP_NOZORDER = 4, SWP_NOREDRAW = 8, SWP_NOACTIVATE = 0x10, SWP_FRAMECHANGED = 0x20, SWP_SHOWWINDOW = 0x40, SWP_HIDEWINDOW = 0x80, SWP_NOCOPYBITS = 0x100, SWP_NOOWNERZORDER = 0x200 };

/* ---- dialog.c: for property sheets (tabs.c) ---- */

uint32_t dialog_new(uint32_t owner, uint32_t instance, uint32_t title, uint32_t style, uint32_t ex, const rect_t *r, uint32_t proc, bool modal);        /* with nothing in it yet */
uint32_t dialog_add(uint32_t h, uint32_t class, uint32_t title, uint32_t style, const rect_t *r, uint32_t id);
uint32_t dialog_start(uint32_t h, uint32_t param, bool modal);  /* WM_INITDIALOG; modal: until EndDialog, whose result it is */
uint32_t dialog_page(uint32_t instance, const uint16_t *t, uint32_t parent, uint32_t proc, uint32_t param);     /* a template as a child window */
point_t dialog_size(const uint16_t *t);         /* that its client area has */
uint32_t ce_EndDialog(uint32_t h, uint32_t result);

/* ---- scroll.c ---- */

void scroll_info(uint32_t h, uint32_t which, uint32_t mask, int32_t max, int32_t page, int32_t pos);     /* from 0 to max */

#endif
