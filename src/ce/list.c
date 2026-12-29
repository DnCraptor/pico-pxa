/*
 * pico-pxa: the control LISTBOX, also a combo box's list (ComboLBox). Not there: several columns
 * (LBS_MULTICOLUMN), it is one long column then.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "control.h"

typedef uint32_t u32;

enum { LBS_NOTIFY = 1, LBS_SORT = 2, LBS_MULTIPLESEL = 8, LBS_OWNERDRAWFIXED = 0x10, LBS_OWNERDRAWVARIABLE = 0x20, LBS_HASSTRINGS = 0x40, LBS_USETABSTOPS = 0x80,
       LBS_NOINTEGRALHEIGHT = 0x100, LBS_WANTKEYBOARDINPUT = 0x400, LBS_EXTENDEDSEL = 0x800, LBS_DISABLENOSCROLL = 0x1000, LBS_NOSEL = 0x4000 };
enum { LB_ADDSTRING = 0x180, LB_INSERTSTRING, LB_DELETESTRING, LB_SELITEMRANGEEX, LB_RESETCONTENT, LB_SETSEL, LB_SETCURSEL, LB_GETSEL, LB_GETCURSEL, LB_GETTEXT,
       LB_GETTEXTLEN, LB_GETCOUNT, LB_SELECTSTRING, LB_GETTOPINDEX = 0x18e, LB_FINDSTRING, LB_GETSELCOUNT, LB_GETSELITEMS, LB_SETTABSTOPS, LB_GETHORIZONTALEXTENT,
       LB_SETHORIZONTALEXTENT, LB_SETTOPINDEX = 0x197, LB_GETITEMRECT, LB_GETITEMDATA, LB_SETITEMDATA, LB_SELITEMRANGE, LB_SETANCHORINDEX, LB_GETANCHORINDEX,
       LB_SETCARETINDEX, LB_GETCARETINDEX, LB_SETITEMHEIGHT, LB_GETITEMHEIGHT, LB_FINDSTRINGEXACT, LB_SETCOUNT = 0x1a7, LB_INITSTORAGE, LB_ITEMFROMPOINT };
enum { LBN_ERRSPACE = -2, LBN_SELCHANGE = 1, LBN_DBLCLK, LBN_SELCANCEL, LBN_SETFOCUS, LBN_KILLFOCUS };
enum { WM_SETREDRAW = 0xb, TIMER = 1, NONE = -1, ERROR = ~0u, TABS = 16 };

typedef struct { WCHAR *text; u32 data; int32_t h; bool on; } item_t;
typedef struct {
    item_t *item;
    u32 n, room, font, combo, tabs, tab[TABS];  /* combo: whose list it is; tab: dots */
    int32_t cur, anchor, top, left, line, extent;               /* cur: the one chosen, or with the dotted line; NONE */
    bool held, armed, quiet, busy, bar, rolled; /* held, rolled: by the mouse, its bar too; quiet: WM_SETREDRAW; bar: WS_VSCROLL is wanted */
} list_t;

static list_t *data(const window_t *w) { return (list_t *)(uintptr_t)w->extra[0]; }
static bool drawn(const window_t *w) { return w->style & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE); }
static bool strings(const window_t *w) { return !drawn(w) || w->style & LBS_HASSTRINGS; }
static bool several(const window_t *w) { return w->style & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL); }
static u32 boss(const window_t *w) { return data(w)->combo ? data(w)->combo : w->style & WS_CHILD ? w->parent->h : w->owner ? w->owner->h : 0; }
static void notify(u32 h, int32_t code) {
    window_t *w = window_of(h);
    if (w && (w->style & LBS_NOTIFY || data(w)->combo)) gwe_send(boss(w), WM_COMMAND, two_words((int32_t)w->id, code), h);
}

/* ---- places ---- */

static int32_t high(const window_t *w, const list_t *l, int32_t i) { return w->style & LBS_OWNERDRAWVARIABLE ? l->item[i].h : l->line; }
static rect_t place(const window_t *w, const list_t *l, int32_t i) {
    int32_t y = 0;
    if (!(w->style & LBS_OWNERDRAWVARIABLE)) y = (i - l->top) * l->line;
    else if (i >= l->top) for (int32_t k = l->top; k < i; k++) y += l->item[k].h;
    else for (int32_t k = i; k < l->top; k++) y -= l->item[k].h;
    return (rect_t){ 0, y, control_rect(w).r, y + (i < (int32_t)l->n ? high(w, l, i) : l->line) };
}
static int32_t item_at(const window_t *w, const list_t *l, int32_t y) {         /* the nearest one; NONE: it is empty */
    int32_t i = l->top;
    if (y < 0) return i ? i - 1 : l->n ? 0 : NONE;
    for (; i < (int32_t)l->n; i++) { if (y < high(w, l, i)) return i; y -= high(w, l, i); }
    return (int32_t)l->n - 1;
}
static int32_t shown(const window_t *w, const list_t *l) {      /* whole ones, from the top on; one at least */
    int32_t room = control_rect(w).b, n = 0;
    if (!(w->style & LBS_OWNERDRAWVARIABLE)) n = room / l->line;
    else for (int32_t i = l->top; i < (int32_t)l->n && (room -= l->item[i].h) >= 0; i++) n++;
    return n > 0 ? n : 1;
}
static int32_t last_top(const window_t *w, const list_t *l) {
    if (!(w->style & LBS_OWNERDRAWVARIABLE)) { int32_t t = (int32_t)l->n - shown(w, l); return t < 0 ? 0 : t; }
    int32_t room = control_rect(w).b, i = (int32_t)l->n;
    while (i > 0 && (room -= l->item[i - 1].h) >= 0) i--;
    return i == (int32_t)l->n && i ? i - 1 : i;
}
static void redraw_from(u32 h, int32_t i) {
    window_t *w = window_of(h);
    const list_t *l = data(w);
    if (l->quiet) return;
    rect_t r = control_rect(w), at = place(w, l, i < l->top ? l->top : i);
    r.t = at.t;
    if (r.t < r.b) ce_InvalidateRect(h, P(&r), 0);
}
static void redraw(u32 h, int32_t i) {
    window_t *w = window_of(h);
    const list_t *l = data(w);
    if (l->quiet || i < l->top || i >= (int32_t)l->n) return;
    rect_t r = place(w, l, i);
    ce_InvalidateRect(h, P(&r), 0);
}
static void show_bars(u32 h) {
    window_t *w = window_of(h);
    list_t *l = data(w);
    if (l->quiet || l->busy) return;
    l->busy = true;                             /* a bar that goes or comes sends WM_SIZE */
    u32 none = w->style & LBS_DISABLENOSCROLL ? SIF_DISABLENOSCROLL : 0;
    if (l->bar) scroll_info(h, SB_VERT, SIF_RANGE | SIF_PAGE | SIF_POS | none, (int32_t)l->n - 1, shown(w, l), l->top);
    if ((w = window_of(h)) && l->extent) scroll_info(h, SB_HORZ, SIF_RANGE | SIF_PAGE | SIF_POS | none, l->extent - 1, control_rect(w).r, l->left);
    if (window_of(h)) l->busy = false;
}
static void scroll_to(u32 h, int32_t top) {
    window_t *w = window_of(h);
    list_t *l = data(w);
    int32_t last = last_top(w, l);
    if (top > last) top = last;
    if (top < 0) top = 0;
    if (top == l->top) return;
    if (!l->quiet && !(w->style & LBS_OWNERDRAWVARIABLE)) ce_ScrollWindowEx(h, 0, (l->top - top) * l->line, 0, 0, 0, 0, 2);     /* SW_INVALIDATE */
    else if (!l->quiet) ce_InvalidateRect(h, 0, 0);
    l->top = top;
    show_bars(h);
}
static void into_view(u32 h, int32_t i) {
    window_t *w = window_of(h);
    list_t *l = data(w);
    if (i < 0) return;
    if (i < l->top) { scroll_to(h, i); return; }
    int32_t room = control_rect(w).b, top = i;
    for (room -= high(w, l, i); top > l->top && (room -= high(w, l, top - 1)) >= 0; ) top--;
    if (top > l->top) scroll_to(h, top);
}
/* As high as whole lines are */
static void fit(u32 h) {
    window_t *w = window_of(h);
    const list_t *l = data(w);
    int32_t room = control_rect(w).b, rest = room % l->line;
    if (w->style & (LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWVARIABLE) || !rest || room < l->line || l->combo) return;
    ce_SetWindowPos(h, 0, 0, 0, w->rc.r - w->rc.l, w->rc.b - w->rc.t - rest, 0x16);             /* NOMOVE, NOZORDER, NOACTIVATE */
}

/* ---- its items ---- */

static void changed(u32 h, int32_t from) {      /* the number of them */
    window_t *w = window_of(h);
    list_t *l = data(w);
    int32_t last = last_top(w, l);
    if (l->top > last) { l->top = last; from = 0; }
    redraw_from(h, from);
    show_bars(h);
}
static int32_t insert(u32 h, int32_t at, u32 value) {
    window_t *w = window_of(h);
    list_t *l = data(w);
    if (at < 0 || at > (int32_t)l->n) at = (int32_t)l->n;
    if (l->n == l->room) {
        u32 room = l->room * 2 + 16;
        item_t *p = plat_alloc(room * sizeof *p, 8);
        if (!p) { notify(h, LBN_ERRSPACE); return LBN_ERRSPACE; }
        if (l->item) { memcpy(p, l->item, l->n * sizeof *p); plat_free(l->item); }
        l->item = p;
        l->room = room;
    }
    item_t it = { .h = l->line };
    if (!strings(w)) it.data = value;
    else {
        const WCHAR *s = value ? G(const WCHAR, value) : u"";
        u32 n = (ce_wide_length(s) + 1) * 2;
        if (!(it.text = plat_alloc(n, 8))) { notify(h, LBN_ERRSPACE); return LBN_ERRSPACE; }
        memcpy(it.text, s, n);
    }
    memmove(&l->item[at + 1], &l->item[at], (l->n++ - (u32)at) * sizeof it);
    l->item[at] = it;
    if (l->cur >= at) l->cur++;
    if (l->anchor >= at) l->anchor++;
    if (w->style & LBS_OWNERDRAWVARIABLE) {
        measureitem_t m = { ODT_LISTBOX, w->id, (u32)at, 0, (u32)l->line, strings(w) ? P(it.text) : value };
        gwe_send(boss(w), WM_MEASUREITEM, w->id, P(&m));
        if (!window_of(h)) return ERROR;
        l->item[at].h = m.h ? (int32_t)m.h : 1;
    }
    changed(h, at);
    return at;
}
static int32_t order(u32 h, const item_t *a, u32 value) {       /* of an item and a new one */
    window_t *w = window_of(h);
    if (strings(w)) return ce_wide_compare(a->text, value ? G(const WCHAR, value) : u"", ~0u);
    const list_t *l = data(w);
    struct { u32 type, id, hwnd, item1, data1, item2, data2, locale; } c = { ODT_LISTBOX, w->id, h, (u32)(a - l->item), a->data, ~0u, value, 0x409 };
    return (int32_t)gwe_send(boss(w), WM_COMPAREITEM, w->id, P(&c));
}
static int32_t add(u32 h, u32 value) {
    window_t *w = window_of(h);
    const list_t *l = data(w);
    int32_t lo = 0, hi = (int32_t)l->n;
    if (!(w->style & LBS_SORT)) return insert(h, hi, value);
    while (lo < hi && window_of(h)) { int32_t k = (lo + hi) / 2; if (order(h, &l->item[k], value) <= 0) lo = k + 1; else hi = k; }
    return window_of(h) ? insert(h, lo, value) : (int32_t)ERROR;
}
static void drop(u32 h, item_t it, int32_t i) {                 /* it has been taken out already */
    window_t *w = window_of(h);
    if (it.text) plat_free(it.text);
    if (!drawn(w) || (!it.data && strings(w))) return;
    struct { u32 type, id, item, hwnd, data; } d = { ODT_LISTBOX, w->id, (u32)i, h, it.data };
    gwe_send(boss(w), WM_DELETEITEM, w->id, P(&d));
}
static u32 delete_item(u32 h, int32_t i) {
    window_t *w = window_of(h);
    list_t *l = data(w);
    if (i < 0 || i >= (int32_t)l->n) return ERROR;
    item_t it = l->item[i];
    l->n--;
    memmove(&l->item[i], &l->item[i + 1], (l->n - (u32)i) * sizeof it);
    if (l->cur == i && !several(w)) l->cur = NONE;
    else if (l->cur > i || l->cur == (int32_t)l->n) l->cur--;
    if (l->anchor > i || l->anchor == (int32_t)l->n) l->anchor--;
    changed(h, i);
    drop(h, it, i);
    return window_of(h) ? l->n : ERROR;
}
static void empty(u32 h) {
    list_t *l = data(window_of(h));
    while (l->n) { l->n--; drop(h, l->item[l->n], (int32_t)l->n); if (!window_of(h)) return; }
    l->cur = l->anchor = NONE;
    l->top = l->left = 0;
    redraw_from(h, 0);
    show_bars(h);
}
static int32_t find(const window_t *w, const list_t *l, int32_t after, u32 value, bool whole) {
    u32 n = l->n, start = after < 0 || after >= (int32_t)n ? n - 1 : (u32)after;
    const WCHAR *s = strings(w) && value ? G(const WCHAR, value) : NULL;
    u32 length = whole ? ~0u : s ? ce_wide_length(s) : 0;
    for (u32 k = 1; k <= n; k++) {
        u32 i = (start + k) % n;
        if (s ? !ce_wide_compare(l->item[i].text, s, length) : l->item[i].data == value) return (int32_t)i;
    }
    return NONE;
}

/* ---- what is chosen ---- */

static void set_cur(u32 h, int32_t i, bool see) {               /* of a list where one can be */
    list_t *l = data(window_of(h));
    int32_t was = l->cur;
    if (i != was) { l->cur = l->anchor = i; redraw(h, was); redraw(h, i); }
    if (see) into_view(h, i);
}
static void set_on(u32 h, int32_t i, bool on) { list_t *l = data(window_of(h)); if (i >= 0 && i < (int32_t)l->n && l->item[i].on != on) { l->item[i].on = on; redraw(h, i); } }
static void only(u32 h, int32_t a, int32_t b) {                 /* these are on, no other one */
    const list_t *l = data(window_of(h));
    if (a > b) { int32_t x = a; a = b; b = x; }
    for (int32_t i = 0; i < (int32_t)l->n; i++) set_on(h, i, i >= a && i <= b);
}
static void caret_to(u32 h, int32_t i) { list_t *l = data(window_of(h)); int32_t was = l->cur; l->cur = i; redraw(h, was); redraw(h, i); into_view(h, i); }
static bool is_on(const window_t *w, const list_t *l, int32_t i) { return several(w) ? l->item[i].on : l->cur == i && !(w->style & LBS_NOSEL); }
/* The user goes to an item, with the mouse or the keys */
static void go(u32 h, int32_t i, bool mouse) {
    window_t *w = window_of(h);
    list_t *l = data(w);
    bool shift = gwe_key_down(VK_SHIFT), ctrl = gwe_key_down(VK_CONTROL);
    if (i < 0) return;
    if (!several(w)) { set_cur(h, i, true); return; }
    if (w->style & LBS_EXTENDEDSEL) {
        if (shift && l->anchor >= 0) { if (!ctrl) only(h, l->anchor, i); else for (int32_t k = l->anchor < i ? l->anchor : i; k <= (l->anchor < i ? i : l->anchor); k++) set_on(h, k, true); }
        else if (ctrl && mouse) { l->anchor = i; set_on(h, i, !l->item[i].on); }
        else if (!ctrl) { l->anchor = i; only(h, i, i); }
    } else if (mouse) set_on(h, i, !l->item[i].on);
    caret_to(h, i);
}

/* ---- painting ---- */

static void draw_text(const list_t *l, dc_t *d, const rect_t *r, const WCHAR *s, bool tabs, u32 rgb) {
    int32_t start = r->l + 2 - l->left, x = start, y = r->t + (r->b - r->t - gdi_text_height(d)) / 2;
    for (;;) {
        u32 n = 0, k = 0;
        while (s[n] && s[n] != '\t') n++;
        gdi_text(d, x, y, s, n, rgb);
        x += gdi_text_width(d, s, n);
        if (!s[n]) return;
        s += n + 1;
        if (!tabs) { x += 8; continue; }
        while (k < l->tabs && (int32_t)l->tab[k] <= x - start) k++;
        int32_t each = l->tabs ? (int32_t)l->tab[l->tabs - 1] / (l->tabs > 1 ? (int32_t)l->tabs : 1) : 48;
        x = start + (k < l->tabs ? (int32_t)l->tab[k] : ((x - start) / (each ? each : 48) + 1) * (each ? each : 48));
    }
}
static void draw_item(u32 h, u32 hdc, int32_t i, u32 brush, u32 text) {
    window_t *w = window_of(h);
    const list_t *l = data(w);
    dc_t *d = gdi_dc(hdc);
    rect_t r = place(w, l, i);
    bool on = is_on(w, l, i), at = focus == w && l->cur == i && !l->combo;
    if (!d) return;
    if (drawn(w)) {
        drawitem_t s = { ODT_LISTBOX, w->id, (u32)i, ODA_DRAWENTIRE, (on ? ODS_SELECTED : 0) | (at ? ODS_FOCUS : 0) | (w->style & WS_DISABLED ? ODS_DISABLED : 0), h, hdc, r, strings(w) && !l->item[i].data ? 0 : l->item[i].data };
        gdi_clip_more(d, &r);
        ce_SetTextColor(hdc, ce_GetSysColor(on ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
        ce_SetBkColor(hdc, ce_GetSysColor(on ? COLOR_HIGHLIGHT : COLOR_WINDOW));
        gwe_send(boss(w), WM_DRAWITEM, w->id, P(&s));
        if ((d = gdi_dc(hdc))) gdi_clip_again(d);
        return;
    }
    ce_FillRect(hdc, P(&r), on ? ce_GetSysColorBrush(COLOR_HIGHLIGHT) : brush);
    draw_text(l, d, &r, l->item[i].text, w->style & LBS_USETABSTOPS, w->style & WS_DISABLED ? gdi_system_color(COLOR_GRAYTEXT) : on ? gdi_system_color(COLOR_HIGHLIGHTTEXT) : text);
    if (at) { ce_SetTextColor(hdc, 0); ce_DrawFocusRect(hdc, P(&r)); }
}
static void draw(u32 h, u32 hdc, const rect_t *part) {
    window_t *w = window_of(h);
    list_t *l = data(w);
    if (l->font) ce_SelectObject(hdc, l->font);
    u32 to = boss(w), brush = gwe_send(to, WM_CTLCOLORLISTBOX, hdc, h);
    if (!gdi_brush(brush)) brush = window_of(h) ? ce_DefWindowProcW(h, WM_CTLCOLORLISTBOX, hdc, h) : 0;
    dc_t *d = gdi_dc(hdc);
    if (!d || !(w = window_of(h))) return;
    rect_t r = control_rect(w);
    u32 text = d->text;
    for (int32_t i = l->top; i < (int32_t)l->n && r.t < r.b; i++) {
        rect_t at = place(w, l, i);
        if (at.b > part->t && at.t < part->b) draw_item(h, hdc, i, brush, text);
        if (!(w = window_of(h))) return;
        r.t = at.b;
    }
    if (r.t < r.b) ce_FillRect(hdc, P(&r), brush);
    if (!l->n && focus == w && !l->combo) { ce_SetTextColor(hdc, 0); ce_DrawFocusRect(hdc, P(&(rect_t){ 0, 0, r.r, l->line })); }
}

/* ---- keys and mouse ---- */

static void key(u32 h, u32 vk) {
    window_t *w = window_of(h);
    list_t *l = data(w);
    int32_t i = l->cur, page = shown(w, l) - 1, last = (int32_t)l->n - 1;
    if (w->style & LBS_WANTKEYBOARDINPUT) {     /* -1: as usual; -2: nothing more; else the item */
        int32_t r = (int32_t)gwe_send(boss(w), WM_VKEYTOITEM, two_words((int32_t)vk, i), h);
        if (r == -2 || !window_of(h)) return;
        if (r >= 0) { go(h, r > last ? last : r, false); notify(h, LBN_SELCHANGE); return; }
    }
    if (!l->n) return;
    if (page < 1) page = 1;
    switch (vk) {
    case VK_UP: case VK_LEFT: i--; break;
    case VK_DOWN: case VK_RIGHT: i++; break;
    case VK_PRIOR: i -= page; break;
    case VK_NEXT: i += page; break;
    case VK_HOME: i = 0; break;
    case VK_END: i = last; break;
    case VK_SPACE:
        if (!several(w)) return;
        if (i >= 0) set_on(h, i, !l->item[i].on);
        l->anchor = i;
        notify(h, LBN_SELCHANGE);
        return;
    default: return;
    }
    i = i < 0 ? 0 : i > last ? last : i;
    if (i == l->cur && !several(w)) return;
    go(h, i, false);
    if (!(w->style & LBS_MULTIPLESEL)) notify(h, LBN_SELCHANGE);
}
static void letter(u32 h, u32 c) {
    window_t *w = window_of(h);
    const list_t *l = data(w);
    if (w->style & LBS_WANTKEYBOARDINPUT) {
        int32_t r = (int32_t)gwe_send(boss(w), WM_CHARTOITEM, two_words((int32_t)c, l->cur), h);
        if (r == -2 || !window_of(h)) return;
        if (r >= 0) { go(h, r, false); notify(h, LBN_SELCHANGE); return; }
    }
    if (c <= ' ' || !strings(w) || !l->n) return;
    int32_t i = find(w, l, l->cur, P(((WCHAR[2]){ (WCHAR)c, 0 })), false);
    if (i < 0 || i == l->cur) return;
    go(h, i, false);
    if (!(w->style & LBS_MULTIPLESEL)) notify(h, LBN_SELCHANGE);
}
/* A list that has come down holds the mouse: a click elsewhere closes it (combo.c) */
static void fallen_mouse(u32 h, u32 message, int32_t x, int32_t y) {
    window_t *w = window_of(h);
    list_t *l = data(w);
    rect_t in = control_rect(w);
    int32_t sx = x + w->client.l, sy = y + w->client.t;
    if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) {
        if (rect_has(&in, x, y)) l->armed = true;
        else if (!rect_has(&w->rc, sx, sy)) { gwe_send(l->combo, WM_COMMAND, two_words((int32_t)w->id, LBN_SELCANCEL), h); return; }
        else if (w->style & WS_VSCROLL && sx >= w->client.r) {
            l->rolled = true;
            scroll_track(h, SB_VERT, sx, sy);
            if (!window_of(h)) return;
            l->rolled = false;
            if (w->style & WS_VISIBLE) ce_SetCapture(h);
            return;
        }
    }
    if (rect_has(&in, x, y)) {
        if (message == WM_MOUSEMOVE) l->armed = true;
        set_cur(h, item_at(w, l, y), true);
        if (message == WM_LBUTTONUP && l->armed) notify(h, LBN_SELCHANGE);
    }
}

/* ---- the window procedure ---- */

static void measure(u32 h) {
    window_t *w = window_of(h);
    list_t *l = data(w);
    u32 hdc = ce_GetDC(h);
    if (l->font) ce_SelectObject(hdc, l->font);
    l->line = gdi_text_height(gdi_dc(hdc)) + (drawn(w) ? 0 : 1);
    ce_ReleaseDC(h, hdc);
}
u32 list_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    window_t *w = window_of(h);
    if (!w) return 0;
    list_t *l = data(w);
    if (!l && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    const int32_t i = (int32_t)wparam;
    const bool good = l && wparam < l->n;
    const bool fallen = l && l->combo && !(w->style & WS_CHILD);
    switch (message) {
    case WM_CREATE:
        if (!(l = plat_alloc(sizeof *l, 8))) return ERROR;
        memset(l, 0, sizeof *l);
        l->cur = l->anchor = NONE;
        l->bar = w->style & WS_VSCROLL;
        l->combo = G(const create_t, lparam)->param && w->cls->name[0] == 'C' ? G(const create_t, lparam)->param : 0;           /* ComboLBox: combo.c's */
        w->extra[0] = P(l);
        measure(h);
        if (w->style & LBS_OWNERDRAWFIXED) {
            measureitem_t m = { ODT_LISTBOX, w->id, ~0u, 0, (u32)l->line, 0 };
            if (l->combo) m.item = 0;
            gwe_send(boss(w), WM_MEASUREITEM, w->id, P(&m));
            if (!window_of(h)) return ERROR;
            if (m.h) l->line = (int32_t)m.h;
        }
        fit(h);
        show_bars(h);
        return 0;
    case WM_NCDESTROY:
        for (u32 k = 0; k < l->n; k++) if (l->item[k].text) plat_free(l->item[k].text);
        if (l->item) plat_free(l->item);
        w->extra[0] = 0;
        plat_free(l);
        return 0;
    case WM_DESTROY: if (drawn(w)) empty(h); return 0;
    case WM_SIZE: if (!l->busy) { fit(h); changed(h, 0); into_view(h, several(w) ? NONE : l->cur); } ce_InvalidateRect(h, 0, 0); return 0;
    case WM_SETFONT:
        l->font = gwe_get(wparam, OBJ_FONT) ? wparam : 0;
        if (!drawn(w)) measure(h);
        fit(h);
        changed(h, 0);
        return 0;
    case WM_GETFONT: return l->font;
    case WM_SETREDRAW: l->quiet = !wparam; if (wparam) { changed(h, 0); ce_InvalidateRect(h, 0, 0); } return 0;
    case WM_ENABLE: ce_InvalidateRect(h, 0, 0); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        paint_t ps;
        rect_t all = control_rect(w);
        u32 hdc = wparam ? wparam : ce_BeginPaint(h, P(&ps));
        draw(h, hdc, wparam ? &all : &ps.rc);
        if (!wparam) ce_EndPaint(h, P(&ps));
        return 0;
    }
    case WM_GETDLGCODE: return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_SETFOCUS: redraw(h, l->cur < 0 ? 0 : l->cur); notify(h, LBN_SETFOCUS); return 0;
    case WM_KILLFOCUS: redraw(h, l->cur < 0 ? 0 : l->cur); notify(h, LBN_KILLFOCUS); return 0;
    case WM_KEYDOWN: key(h, wparam); return 0;
    case WM_CHAR: letter(h, wparam); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        int32_t at = item_at(w, l, (int16_t)(lparam >> 16));
        if (fallen) { fallen_mouse(h, message, (int16_t)lparam, (int16_t)(lparam >> 16)); return 0; }
        if (!l->combo) ce_SetFocus(h);
        if (!window_of(h)) return 0;
        go(h, at, true);
        if (message == WM_LBUTTONDBLCLK) { notify(h, LBN_DBLCLK); return 0; }
        l->held = true;
        ce_SetCapture(h);
        ce_SetTimer(h, TIMER, 100, 0);
        return 0;
    }
    case WM_MOUSEMOVE: case WM_TIMER: {
        int32_t y = message == WM_TIMER ? gwe_mouse.y - w->client.t : (int16_t)(lparam >> 16);
        if (fallen) { if (message == WM_MOUSEMOVE) fallen_mouse(h, message, (int16_t)lparam, y); return 0; }
        if (!l->held || w->style & LBS_MULTIPLESEL) return 0;
        int32_t at = y >= control_rect(w).b && l->n ? item_at(w, l, control_rect(w).b - 1) + 1 : item_at(w, l, y);
        if (at >= (int32_t)l->n) at = (int32_t)l->n - 1;
        if (at < 0 || at == l->cur) return 0;
        if (w->style & LBS_EXTENDEDSEL) { if (l->anchor < 0) l->anchor = at; only(h, l->anchor, at); caret_to(h, at); } else set_cur(h, at, true);
        return 0;
    }
    case WM_LBUTTONUP:
        if (fallen) { fallen_mouse(h, message, (int16_t)lparam, (int16_t)(lparam >> 16)); return 0; }
        if (!l->held) return 0;
        ce_ReleaseCapture();
        notify(h, LBN_SELCHANGE);
        return 0;
    case WM_CAPTURECHANGED:
        if (l->held) { l->held = false; ce_KillTimer(h, TIMER); }
        l->armed = false;
        if (fallen && !l->rolled && lparam != h) gwe_send(l->combo, WM_COMMAND, two_words((int32_t)w->id, LBN_SELCANCEL), h);
        return 0;
    case WM_VSCROLL: case WM_MOUSEWHEEL: {
        int32_t page = shown(w, l), top = l->top;
        if (message == WM_MOUSEWHEEL) { scroll_to(h, top - (int16_t)(wparam >> 16) / 40); return 0; }
        switch (wparam & 0xffff) {
        case SB_LINEUP: top--; break;
        case SB_LINEDOWN: top++; break;
        case SB_PAGEUP: top -= page > 1 ? page - 1 : 1; break;
        case SB_PAGEDOWN: top += page > 1 ? page - 1 : 1; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: top = (int16_t)(wparam >> 16); break;
        default: return 0;
        }
        scroll_to(h, top);
        return 0;
    }
    case WM_HSCROLL: {
        int32_t page = control_rect(w).r, left = l->left;
        switch (wparam & 0xffff) {
        case SB_LINEUP: left -= 8; break;
        case SB_LINEDOWN: left += 8; break;
        case SB_PAGEUP: left -= page; break;
        case SB_PAGEDOWN: left += page; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: left = (int16_t)(wparam >> 16); break;
        default: return 0;
        }
        if (left > l->extent - page) left = l->extent - page;
        if (left < 0) left = 0;
        if (left == l->left) return 0;
        l->left = left;
        ce_InvalidateRect(h, 0, 0);
        show_bars(h);
        return 0;
    }

    case LB_ADDSTRING: return (u32)add(h, lparam);
    case LB_INSERTSTRING: return wparam != ~0u && wparam > l->n ? ERROR : (u32)insert(h, i, lparam);
    case LB_DELETESTRING: return delete_item(h, i);
    case LB_RESETCONTENT: empty(h); return 0;
    case LB_GETCOUNT: return l->n;
    case LB_SETCOUNT: empty(h); for (u32 k = 0; k < wparam; k++) if (insert(h, (int32_t)k, 0) < 0) return ERROR; return 0;
    case LB_GETTEXT:
        if (!good) return ERROR;
        if (!strings(w)) { *G(u32, lparam) = l->item[i].data; return 4; }
        memcpy(G(WCHAR, lparam), l->item[i].text, (ce_wide_length(l->item[i].text) + 1) * 2);
        return ce_wide_length(l->item[i].text);
    case LB_GETTEXTLEN: return !good ? ERROR : strings(w) ? ce_wide_length(l->item[i].text) : 4;
    case LB_GETITEMDATA: return good ? l->item[i].data : ERROR;
    case LB_SETITEMDATA: if (good) l->item[i].data = lparam; return good ? 0 : ERROR;
    case LB_FINDSTRING: return l->n ? (u32)find(w, l, i, lparam, false) : ERROR;
    case LB_FINDSTRINGEXACT: return l->n ? (u32)find(w, l, i, lparam, true) : ERROR;
    case LB_SELECTSTRING: {
        int32_t at = l->n ? find(w, l, i, lparam, false) : NONE;
        if (at >= 0) { if (several(w)) set_on(h, at, true); else set_cur(h, at, true); }
        return (u32)at;
    }
    case LB_SETCURSEL:
        if (several(w)) return ERROR;
        set_cur(h, good ? i : NONE, true);
        return good ? wparam : ERROR;
    case LB_GETCURSEL: return (u32)l->cur;
    case LB_GETSEL: return good ? is_on(w, l, i) : ERROR;
    case LB_SETSEL:                             /* on or off; which one, or -1 */
        if (!several(w)) return ERROR;
        if (lparam == ~0u) { for (u32 k = 0; k < l->n; k++) set_on(h, (int32_t)k, wparam); return 0; }
        if (lparam >= l->n) return ERROR;
        set_on(h, (int32_t)lparam, wparam);
        if (wparam) { l->anchor = (int32_t)lparam; caret_to(h, (int32_t)lparam); }
        return 0;
    case LB_SELITEMRANGE: if (!several(w)) return ERROR; for (u32 k = lparam & 0xffff; k <= lparam >> 16; k++) set_on(h, (int32_t)k, wparam); return 0;
    case LB_SELITEMRANGEEX: {
        if (!several(w)) return ERROR;
        bool on = wparam <= lparam;
        for (u32 k = on ? wparam : lparam; k <= (on ? lparam : wparam) && k < l->n; k++) set_on(h, (int32_t)k, on);
        return 0;
    }
    case LB_GETSELCOUNT: case LB_GETSELITEMS: {
        u32 n = 0;
        if (!several(w)) return ERROR;
        for (u32 k = 0; k < l->n; k++) if (l->item[k].on) { if (message == LB_GETSELITEMS) { if (n == wparam) break; G(u32, lparam)[n] = k; } n++; }
        return n;
    }
    case LB_GETTOPINDEX: return (u32)l->top;
    case LB_SETTOPINDEX: if (!good) return ERROR; scroll_to(h, i); return 0;
    case LB_GETITEMRECT: *G(rect_t, lparam) = place(w, l, i); return good ? 1 : ERROR;
    case LB_ITEMFROMPOINT: {
        rect_t r = control_rect(w);
        int32_t at = item_at(w, l, (int16_t)(lparam >> 16));
        return two_words(at, !rect_has(&r, (int16_t)lparam, (int16_t)(lparam >> 16)) || at < 0 || (int16_t)(lparam >> 16) >= place(w, l, at).b);
    }
    case LB_GETITEMHEIGHT: return good && w->style & LBS_OWNERDRAWVARIABLE ? (u32)l->item[i].h : (u32)l->line;
    case LB_SETITEMHEIGHT:
        if (!(lparam & 0xffff)) return ERROR;
        if (good && w->style & LBS_OWNERDRAWVARIABLE) l->item[i].h = (int32_t)(lparam & 0xffff); else l->line = (int32_t)(lparam & 0xffff);
        fit(h);
        changed(h, 0);
        return 0;
    case LB_SETTABSTOPS:                        /* in quarters of a character */
        l->tabs = wparam > TABS ? TABS : wparam;
        for (u32 k = 0; k < l->tabs; k++) l->tab[k] = G(const u32, lparam)[k] * 6 / 4;
        ce_InvalidateRect(h, 0, 0);
        return 1;
    case LB_SETHORIZONTALEXTENT: l->extent = w->style & WS_HSCROLL || l->extent ? (int32_t)wparam : 0; l->left = 0; ce_InvalidateRect(h, 0, 0); show_bars(h); return 0;
    case LB_GETHORIZONTALEXTENT: return (u32)l->extent;
    case LB_SETANCHORINDEX: l->anchor = i; return 0;
    case LB_GETANCHORINDEX: return (u32)l->anchor;
    case LB_SETCARETINDEX: if (!good) return ERROR; if (several(w)) caret_to(h, i); return 0;
    case LB_GETCARETINDEX: return (u32)(l->cur < 0 ? 0 : l->cur);
    case LB_INITSTORAGE: return l->room > wparam ? l->room : wparam;
    default: return ce_DefWindowProcW(h, message, wparam, lparam);
    }
}
