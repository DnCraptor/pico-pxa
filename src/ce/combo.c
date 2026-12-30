/*
 * pico-pxa: the control COMBOBOX: a field, or an EDIT in its place, a button, and a list (list.c)
 * that comes down under it.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "control.h"

typedef uint32_t u32;

enum { CBS_SIMPLE = 1, CBS_DROPDOWN, CBS_DROPDOWNLIST, CBS_OWNERDRAWFIXED = 0x10, CBS_OWNERDRAWVARIABLE = 0x20, CBS_AUTOHSCROLL = 0x40, CBS_SORT = 0x100, CBS_HASSTRINGS = 0x200,
       CBS_NOINTEGRALHEIGHT = 0x400, CBS_DISABLENOSCROLL = 0x800, CBS_UPPERCASE = 0x2000, CBS_LOWERCASE = 0x4000 };
enum { CBN_SELCHANGE = 1, CBN_DBLCLK, CBN_SETFOCUS, CBN_KILLFOCUS, CBN_EDITCHANGE, CBN_EDITUPDATE, CBN_DROPDOWN, CBN_CLOSEUP, CBN_SELENDOK, CBN_SELENDCANCEL };
enum { CB_GETEDITSEL = 0x140, CB_LIMITTEXT, CB_SETEDITSEL, CB_ADDSTRING, CB_DELETESTRING, CB_GETCOUNT = 0x146, CB_GETCURSEL, CB_GETLBTEXT, CB_GETLBTEXTLEN, CB_INSERTSTRING,
       CB_RESETCONTENT, CB_FINDSTRING, CB_SELECTSTRING, CB_SETCURSEL, CB_SHOWDROPDOWN, CB_GETITEMDATA, CB_SETITEMDATA, CB_GETDROPPEDCONTROLRECT, CB_SETITEMHEIGHT, CB_GETITEMHEIGHT,
       CB_SETEXTENDEDUI, CB_GETEXTENDEDUI, CB_GETDROPPEDSTATE, CB_FINDSTRINGEXACT, CB_SETLOCALE, CB_GETLOCALE, CB_GETTOPINDEX, CB_SETTOPINDEX, CB_GETHORIZONTALEXTENT,
       CB_SETHORIZONTALEXTENT, CB_GETDROPPEDWIDTH, CB_SETDROPPEDWIDTH, CB_INITSTORAGE };
enum { LB_SETCURSEL = 0x186, LB_GETCURSEL = 0x188, LB_GETTEXT, LB_GETTEXTLEN, LB_GETCOUNT, LB_SETTOPINDEX = 0x197, LB_GETITEMDATA = 0x199, LB_SETITEMHEIGHT = 0x1a0, LB_GETITEMHEIGHT };
enum { LBN_SELCHANGE = 1, LBN_DBLCLK, LBN_SELCANCEL, EN_SETFOCUS = 0x100, EN_KILLFOCUS = 0x200, EN_CHANGE = 0x300, EN_UPDATE = 0x400 };
enum { LIST_ID = 1000, EDIT_ID, BUTTON = 13, MOST = 8 };
enum { ERROR = ~0u };

typedef struct { u32 list, edit, font; int32_t field, room, width, was; bool down, focused, extended, busy; } combo_t;
/* field: the closed one's height inside; room: for the list, 0: as many lines as fit; was: what to go back to */

static combo_t *data(const window_t *w) { return (combo_t *)(uintptr_t)w->extra[0]; }
static u32 kind(const window_t *w) { return w->style & 3; }
static bool drawn(const window_t *w) { return w->style & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE); }
static bool strings(const window_t *w) { return !drawn(w) || w->style & CBS_HASSTRINGS; }
static int32_t closed(const combo_t *c) { return c->field + 4; }
static rect_t field(const window_t *w, const combo_t *c) {      /* without the edge and the button */
    rect_t r = control_rect(w);
    return (rect_t){ 2, 2, r.r - (kind(w) == CBS_SIMPLE ? 2 : BUTTON + 1), 2 + c->field };
}
static u32 current(u32 h) { return gwe_send(data(window_of(h))->list, LB_GETCURSEL, 0, 0); }

/* The list's current text into the edit, or into the field */
static void show_current(u32 h) {
    window_t *w = window_of(h);
    if (!w) return;
    const combo_t *c = data(w);
    if (!c->edit) { ce_InvalidateRect(h, 0, 0); return; }
    if (!strings(w)) return;
    u32 i = current(h), n = i == ERROR ? 0 : gwe_send(c->list, LB_GETTEXTLEN, i, 0);
    WCHAR *s = plat_alloc((n + 1) * 2, 8);
    if (!s) return;
    s[0] = 0;
    if (i != ERROR) gwe_send(c->list, LB_GETTEXT, i, P(s));
    data(w)->busy = true;                       /* no CBN_EDITCHANGE for that */
    ce_SetWindowTextW(c->edit, P(s));
    if (window_of(h)) { data(w)->busy = false; if (focus && focus->h == c->edit) gwe_send(c->edit, EM_SETSEL, 0, ~0u); }
    plat_free(s);
}

/* ---- the list comes and goes ---- */

static void close_up(u32 h, bool taken) {
    window_t *w = window_of(h);
    combo_t *c = data(w);
    if (!c->down) return;
    c->down = false;
    if (!taken) gwe_send(c->list, LB_SETCURSEL, (u32)c->was, 0);
    if (capture && capture->h == c->list) ce_ReleaseCapture();
    ce_ShowWindow(c->list, 0);
    ce_InvalidateRect(h, 0, 0);
    control_notify(h, taken ? CBN_SELENDOK : CBN_SELENDCANCEL);
    if (window_of(h)) control_notify(h, CBN_CLOSEUP);
}
static void drop_down(u32 h) {
    window_t *w = window_of(h);
    combo_t *c = data(w);
    if (c->down || kind(w) == CBS_SIMPLE) return;
    control_notify(h, CBN_DROPDOWN);            /* the program may fill it now */
    if (!(w = window_of(h))) return;
    c->was = (int32_t)current(h);
    int32_t n = (int32_t)gwe_send(c->list, LB_GETCOUNT, 0, 0), line = (int32_t)gwe_send(c->list, LB_GETITEMHEIGHT, 0, 0), most = 0;
    for (int32_t i = 0; i < n && i < 64; i++) most += (w->style & CBS_OWNERDRAWVARIABLE) ? (int32_t)gwe_send(c->list, LB_GETITEMHEIGHT, (u32)i, 0) : line;
    int32_t room = c->room >= 3 * line ? c->room : MOST * line, high = most < room ? most : room, below = gdi_screen.h - w->rc.b, above = w->rc.t;
    bool up = high + 2 > below && above > below;
    if (high + 2 > (up ? above : below)) high = (up ? above : below) - 2;
    if (!(w->style & (CBS_NOINTEGRALHEIGHT | CBS_OWNERDRAWVARIABLE)) && high > line) high -= high % line;
    if (high < line) high = line;
    int32_t wide = w->rc.r - w->rc.l, x = w->rc.l;
    if (c->width > wide) wide = c->width;
    if (x + wide > gdi_screen.w) x = gdi_screen.w - wide;
    ce_SetWindowPos(c->list, ~0u, x < 0 ? 0 : x, up ? w->rc.t - high - 2 : w->rc.b, wide, high + 2, SWP_NOACTIVATE);  /* HWND_TOPMOST */
    if (c->was >= 0) gwe_send(c->list, LB_SETTOPINDEX, (u32)c->was, 0);
    c->down = true;
    ce_ShowWindow(c->list, 8);
    if (!window_of(h) || !gwe_get(c->list, OBJ_WINDOW)) return;
    ce_UpdateWindow(c->list);
    ce_InvalidateRect(h, 0, 0);
    ce_SetCapture(c->list);
}
static void chosen(u32 h) {                     /* the user has taken another one */
    control_notify(h, CBN_SELCHANGE);
    show_current(h);
}

/* ---- the keys, here or in the edit ---- */

static bool key(u32 h, u32 message, u32 vk) {   /* false: not for the combo box */
    window_t *w = window_of(h);
    combo_t *c = data(w);
    bool alt = message == WM_SYSKEYDOWN;
    if (vk == VK_F4 || (alt && (vk == VK_DOWN || vk == VK_UP))) { if (c->down) { close_up(h, true); if (window_of(h)) show_current(h); } else drop_down(h); return true; }
    if (alt) return false;
    if (c->down && (vk == VK_RETURN || vk == VK_ESCAPE)) {
        bool other = vk == VK_RETURN && (int32_t)current(h) != c->was;
        close_up(h, vk == VK_RETURN);
        if (other && window_of(h)) chosen(h); else show_current(h);
        return true;
    }
    if (vk != VK_UP && vk != VK_DOWN && vk != VK_PRIOR && vk != VK_NEXT && (c->edit || (vk != VK_HOME && vk != VK_END && vk != VK_LEFT && vk != VK_RIGHT))) return false;
    u32 was = current(h);
    c->busy = true;                             /* the list tells of it, and this is no click */
    gwe_send(c->list, WM_KEYDOWN, vk, 0);
    c->busy = false;
    if (current(h) != was) chosen(h);
    return true;
}
static u32 field_proc(u32 h, u32 message, u32 wparam, u32 lparam) {             /* the edit's */
    window_t *w = window_of(h);
    u32 top = w ? w->parent->h : 0;
    if (!w) return 0;
    if ((message == WM_KEYDOWN || message == WM_SYSKEYDOWN) && key(top, message, wparam)) return 0;
    if (message == WM_CHAR && (wparam == VK_RETURN || wparam == VK_ESCAPE)) return 0;
    if (message == WM_GETDLGCODE && lparam && data(w->parent)->down) {
        const msg_t *m = G(const msg_t, lparam);
        if (m->message == WM_KEYDOWN && (m->wparam == VK_RETURN || m->wparam == VK_ESCAPE)) return DLGC_WANTALLKEYS;
    }
    return edit_proc(h, message, wparam, lparam);
}

/* ---- painting ---- */

static void draw(u32 h, u32 hdc) {
    window_t *w = window_of(h);
    combo_t *c = data(w);
    if (c->font) ce_SelectObject(hdc, c->font);
    u32 brush = control_colors(h, hdc, w->style & WS_DISABLED ? WM_CTLCOLORSTATIC : c->edit ? WM_CTLCOLOREDIT : WM_CTLCOLORLISTBOX);
    dc_t *d = gdi_dc(hdc);
    if (!d || !brush || !(w = window_of(h))) return;
    rect_t r = control_rect(w), in = field(w, c), button = { r.r - BUTTON - 1, 1, r.r - 1, closed(c) - 1 };
    r.b = closed(c);
    gdi_fill(d, &r, 0);
    ce_FillRect(hdc, P(&(rect_t){ 1, 1, r.r - 1, r.b - 1 }), brush);
    if (kind(w) != CBS_SIMPLE) control_part(d, &button, DFC_SCROLL, 5 | (c->down ? DFCS_PUSHED : 0) | (w->style & WS_DISABLED ? DFCS_INACTIVE : 0));
    if (c->edit) return;
    u32 i = current(h), state = (c->focused && !c->down ? ODS_SELECTED | ODS_FOCUS : 0) | (w->style & WS_DISABLED ? ODS_DISABLED : 0);
    u32 text = w->style & WS_DISABLED ? gdi_system_color(COLOR_GRAYTEXT) : state ? gdi_system_color(COLOR_HIGHLIGHTTEXT) : d->text;
    if (state & ODS_SELECTED) ce_FillRect(hdc, P(&in), ce_GetSysColorBrush(COLOR_HIGHLIGHT));
    gdi_clip_more(d, &in);
    if (drawn(w)) {
        if (state & ODS_SELECTED) { ce_SetTextColor(hdc, ce_GetSysColor(COLOR_HIGHLIGHTTEXT)); ce_SetBkColor(hdc, ce_GetSysColor(COLOR_HIGHLIGHT)); }
        drawitem_t s = { ODT_COMBOBOX, w->id, i, ODA_DRAWENTIRE, state | ODS_COMBOBOXEDIT, h, hdc, in, i == ERROR ? 0 : gwe_send(c->list, LB_GETITEMDATA, i, 0) };
        if (i != ERROR || !strings(w)) gwe_send(w->parent->h, WM_DRAWITEM, w->id, P(&s));
    } else if (i != ERROR) {
        u32 n = gwe_send(c->list, LB_GETTEXTLEN, i, 0);
        WCHAR *s = plat_alloc((n + 1) * 2, 8);
        if (s) { gwe_send(c->list, LB_GETTEXT, i, P(s)); gdi_text(d, in.l + 1, in.t + (in.b - in.t - gdi_text_height(d)) / 2, s, n, text); plat_free(s); }
    }
    if ((d = gdi_dc(hdc))) gdi_clip_again(d);
}

/* ---- the window procedure ---- */

static void place_parts(u32 h) {                /* what is higher than the closed one is the list's room */
    window_t *w = window_of(h);
    combo_t *c = data(w);
    int32_t wide = w->rc.r - w->rc.l, high = w->rc.b - w->rc.t, edge = high - control_rect(w).b, frame = closed(c) + edge;
    if (c->busy) return;
    c->busy = true;
    if (kind(w) == CBS_SIMPLE) {
        if (c->list) ce_MoveWindow(c->list, 0, closed(c) + 1, wide - edge, high > closed(c) + 1 ? high - closed(c) - 1 : 0, 1);
    } else if (high != frame) {
        c->room = high - frame - 2;
        ce_SetWindowPos(h, 0, 0, 0, wide, frame, 0x16);         /* NOMOVE, NOZORDER, NOACTIVATE */
    }
    if (window_of(h)) {
        rect_t in = field(w, c);
        if (c->edit) ce_MoveWindow(c->edit, in.l, in.t, in.r - in.l, in.b - in.t, 1);
        ce_InvalidateRect(h, 0, 0);
        c->busy = false;
    }
}
static void measure(u32 h) {
    window_t *w = window_of(h);
    combo_t *c = data(w);
    u32 hdc = ce_GetDC(h);
    if (c->font) ce_SelectObject(hdc, c->font);
    c->field = gdi_text_height(gdi_dc(hdc)) + 3;
    ce_ReleaseDC(h, hdc);
}
static bool create(u32 h, u32 id, u32 instance) {
    window_t *w = window_of(h);
    combo_t *c = plat_alloc(sizeof *c, 8);
    if (!c) return false;
    memset(c, 0, sizeof *c);
    c->was = -1;
    c->busy = true;
    w->extra[0] = P(c);
    w->style &= ~(u32)(WS_HSCROLL | WS_BORDER);                 /* the edge is drawn with the rest */
    if (!kind(w)) w->style |= CBS_DROPDOWN;     /* CE has no simple ones; those that ask for one get it */
    u32 s = w->style, bar = s & WS_VSCROLL, simple = kind(w) == CBS_SIMPLE;
    w->style &= ~(u32)WS_VSCROLL;
    ce_SetWindowPos(h, 0, 0, 0, 0, 0, 0x37);    /* FRAMECHANGED */
    measure(h);
    if (drawn(w)) {
        measureitem_t m = { ODT_COMBOBOX, id, ~0u, 0, (u32)c->field, 0 };
        gwe_send(w->parent->h, WM_MEASUREITEM, id, P(&m));
        if (!window_of(h)) return false;
        if (m.h) c->field = (int32_t)m.h;
    }
    u32 style = 1 | (s & CBS_SORT ? 2 : 0) | (s & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) | (s & CBS_HASSTRINGS ? 0x40 : 0) | (s & CBS_NOINTEGRALHEIGHT ? 0x100 : 0) |
        (s & CBS_DISABLENOSCROLL ? 0x1000 : 0) | bar | WS_BORDER | (simple ? WS_CHILD | WS_VISIBLE : (u32)WS_POPUP);
    c->list = ce_CreateWindowExW(simple ? 0 : WS_EX_NOACTIVATE | WS_EX_TOPMOST, P(u"ComboLBox"), 0, style, 0, 0, w->rc.r - w->rc.l, 40, h, LIST_ID, instance, h);
    if (!c->list) return false;
    if (kind(w) != CBS_DROPDOWNLIST) {
        rect_t in = field(w, c);
        u32 es = WS_CHILD | WS_VISIBLE | (s & CBS_AUTOHSCROLL ? 0x80 : 0) | (s & CBS_UPPERCASE ? 8 : 0) | (s & CBS_LOWERCASE ? 0x10 : 0) | (s & WS_DISABLED);
        c->edit = ce_CreateWindowExW(0, P(u"EDIT"), 0, es, in.l, in.t, in.r - in.l, in.b - in.t, h, EDIT_ID, instance, 0);
        if (!c->edit) return false;
        window_of(c->edit)->proc = P(field_proc);
        gwe_send(c->edit, 0xd3, 3, two_words(1, 1));            /* EM_SETMARGINS */
    }
    c->busy = false;
    place_parts(h);
    return true;
}
/* What the list and the edit tell */
static void heard(u32 h, u32 code, u32 from) {
    window_t *w = window_of(h);
    combo_t *c = data(w);
    if (from == c->edit && from) {
        if (code == EN_SETFOCUS && !c->focused) { c->focused = true; control_notify(h, CBN_SETFOCUS); }
        else if (code == EN_KILLFOCUS && c->focused) { c->focused = false; close_up(h, false); if (window_of(h)) control_notify(h, CBN_KILLFOCUS); }
        else if (code == EN_CHANGE && !c->busy) control_notify(h, CBN_EDITCHANGE);
        else if (code == EN_UPDATE && !c->busy) control_notify(h, CBN_EDITUPDATE);
        return;
    }
    if (from != c->list || c->busy) return;
    if (code == LBN_SELCANCEL) { close_up(h, false); return; }
    if (code == LBN_DBLCLK && kind(w) == CBS_SIMPLE) { control_notify(h, CBN_DBLCLK); return; }
    if (code != LBN_SELCHANGE) return;
    bool other = !c->down || (int32_t)current(h) != c->was;
    close_up(h, true);
    if (window_of(h)) { if (other) chosen(h); else show_current(h); }
}
u32 combo_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    /* CB_ADDSTRING on: the same for the list; 0: not so */
    static const uint16_t lists[] = { 0x180, 0x182, 0, 0x18b, 0x188, 0x189, 0x18a, 0x181, 0x184, 0x18f, 0x18c, 0x186, 0, 0x199, 0x19a, 0, 0, 0, 0, 0, 0, 0x1a2, 0, 0, 0x18e, 0x197, 0x193, 0x194, 0, 0, 0x1a8 };
    window_t *w = window_of(h);
    if (!w) return 0;
    combo_t *c = data(w);
    if (!c && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    u32 same = message - CB_ADDSTRING < sizeof lists / sizeof *lists ? lists[message - CB_ADDSTRING] : 0;
    if (same) {
        u32 r = gwe_send(c->list, same, wparam, lparam);
        if (!window_of(h)) return r;
        if (message == CB_SETCURSEL || message == CB_RESETCONTENT || message == CB_DELETESTRING || (message == CB_SELECTSTRING && r != ERROR)) {
            if (message != CB_DELETESTRING || !c->edit) show_current(h);
        }
        return r;
    }
    switch (message) {
    case WM_CREATE: return create(h, w->id, w->instance) ? 0 : ERROR;
    case WM_DESTROY: if (c->list && !(kind(w) == CBS_SIMPLE)) { u32 list = c->list; c->down = false; ce_DestroyWindow(list); } return 0;
    case WM_NCDESTROY: w->extra[0] = 0; plat_free(c); return 0;
    case WM_SIZE: place_parts(h); return 0;
    case WM_SETFONT:
        c->font = gwe_get(wparam, OBJ_FONT) ? wparam : 0;
        gwe_send(c->list, WM_SETFONT, wparam, 0);
        if (c->edit) gwe_send(c->edit, WM_SETFONT, wparam, 0);
        if (!drawn(w)) measure(h);
        if (kind(w) != CBS_SIMPLE) {            /* its height, but the list's room stays */
            c->busy = true;
            ce_SetWindowPos(h, 0, 0, 0, w->rc.r - w->rc.l, closed(c) + w->rc.b - w->rc.t - control_rect(w).b, 0x16);
            c->busy = false;
        }
        place_parts(h);
        return 0;
    case WM_GETFONT: return c->font;
    case WM_ENABLE: if (c->edit) ce_EnableWindow(c->edit, wparam); if (kind(w) == CBS_SIMPLE) ce_EnableWindow(c->list, wparam); ce_InvalidateRect(h, 0, 0); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        paint_t ps;
        u32 hdc = wparam ? wparam : ce_BeginPaint(h, P(&ps));
        draw(h, hdc);
        if (!wparam) ce_EndPaint(h, P(&ps));
        return 0;
    }
    case WM_GETDLGCODE: {
        const msg_t *m = lparam ? G(const msg_t, lparam) : NULL;
        bool ours = m && c->down && m->message == WM_KEYDOWN && (m->wparam == VK_RETURN || m->wparam == VK_ESCAPE);
        return DLGC_WANTARROWS | DLGC_WANTCHARS | (ours ? DLGC_WANTALLKEYS : 0);
    }
    case WM_SETFOCUS:
        if (c->edit) { ce_SetFocus(c->edit); if (window_of(h)) gwe_send(c->edit, EM_SETSEL, 0, ~0u); return 0; }
        c->focused = true;
        ce_InvalidateRect(h, 0, 0);
        control_notify(h, CBN_SETFOCUS);
        return 0;
    case WM_KILLFOCUS:
        if (c->edit) return 0;
        c->focused = false;
        close_up(h, false);
        if (!window_of(h)) return 0;
        ce_InvalidateRect(h, 0, 0);
        control_notify(h, CBN_KILLFOCUS);
        return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: if (key(h, message, wparam)) return 0; break;
    case WM_CHAR: {
        if (c->edit) return 0;
        u32 was = current(h);
        c->busy = true;
        gwe_send(c->list, WM_CHAR, wparam, lparam);
        c->busy = false;
        if (current(h) != was) chosen(h);
        return 0;
    }
    case WM_MOUSEWHEEL: if (c->down) return gwe_send(c->list, message, wparam, lparam); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        if (!focus || !window_inside(focus, w)) ce_SetFocus(h);
        if (window_of(h) && kind(w) != CBS_SIMPLE) { if (c->down) close_up(h, false); else drop_down(h); }
        return 0;
    case WM_COMMAND: heard(h, wparam >> 16, lparam); return 0;

    case WM_DRAWITEM: case WM_MEASUREITEM: case WM_DELETEITEM: case WM_COMPAREITEM:             /* the list's are ours for the program */
        G(u32, lparam)[0] = ODT_COMBOBOX;
        G(u32, lparam)[1] = w->id;
        return gwe_send(w->parent->h, message, w->id, lparam);
    case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORSTATIC: return gwe_send(w->parent->h, message, wparam, lparam);

    case WM_SETTEXT: {
        if (!c->edit) return 0;
        c->busy = true;
        u32 r = gwe_send(c->edit, message, wparam, lparam);
        if (window_of(h)) c->busy = false;
        return r;
    }
    case WM_GETTEXTLENGTH: case WM_GETTEXT: {
        if (c->edit) return gwe_send(c->edit, message, wparam, lparam);
        u32 i = current(h), n = i == ERROR || !strings(w) ? 0 : gwe_send(c->list, LB_GETTEXTLEN, i, 0);
        if (message == WM_GETTEXTLENGTH || !wparam) return n;
        WCHAR *s = plat_alloc((n + 1) * 2, 8), *to = G(WCHAR, lparam);
        if (!s) return 0;
        s[0] = 0;
        if (n) gwe_send(c->list, LB_GETTEXT, i, P(s));
        if (n > wparam - 1) n = wparam - 1;
        memcpy(to, s, n * 2);
        to[n] = 0;
        plat_free(s);
        return n;
    }
    case WM_CUT: case WM_COPY: case WM_PASTE: case WM_CLEAR: return c->edit ? gwe_send(c->edit, message, wparam, lparam) : 0;
    case CB_GETEDITSEL: return c->edit ? gwe_send(c->edit, EM_GETSEL, wparam, lparam) : ERROR;
    case CB_SETEDITSEL: return c->edit ? gwe_send(c->edit, EM_SETSEL, (u32)(int16_t)lparam, (u32)(int16_t)(lparam >> 16)) : ERROR;
    case CB_LIMITTEXT: if (c->edit) gwe_send(c->edit, EM_LIMITTEXT, wparam, 0); return 1;
    case CB_SHOWDROPDOWN: if (wparam) drop_down(h); else close_up(h, false); return 1;
    case CB_GETDROPPEDSTATE: return c->down;
    case CB_GETDROPPEDCONTROLRECT: { rect_t r = w->rc; if (c->room > 0) r.b += c->room + 2; *G(rect_t, lparam) = r; return 1; }
    case CB_SETITEMHEIGHT:
        if (wparam != ~0u) return gwe_send(c->list, LB_SETITEMHEIGHT, wparam, lparam);
        c->field = (int32_t)(lparam & 0xffff);
        c->busy = true;
        if (kind(w) != CBS_SIMPLE) ce_SetWindowPos(h, 0, 0, 0, w->rc.r - w->rc.l, closed(c) + w->rc.b - w->rc.t - control_rect(w).b, 0x16);
        c->busy = false;
        place_parts(h);
        return 0;
    case CB_GETITEMHEIGHT: return wparam == ~0u ? (u32)c->field : gwe_send(c->list, LB_GETITEMHEIGHT, wparam, 0);
    case CB_SETEXTENDEDUI: c->extended = wparam; return 0;
    case CB_GETEXTENDEDUI: return c->extended;
    case CB_GETDROPPEDWIDTH: { int32_t wide = w->rc.r - w->rc.l; return (u32)(c->width > wide ? c->width : wide); }
    case CB_SETDROPPEDWIDTH: c->width = (int32_t)wparam; return combo_proc(h, CB_GETDROPPEDWIDTH, 0, 0);
    default: break;
    }
    return ce_DefWindowProcW(h, message, wparam, lparam);
}
