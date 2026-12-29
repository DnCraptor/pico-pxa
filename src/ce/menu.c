/*
 * pico-pxa: menus: made by hand or from a resource, and TrackPopupMenuEx. CE has no menu bar of a
 * window: that is commctrl's CommandBar, which also shows them this way.
 * SPDX-License-Identifier: MIT
 *
 * While a menu is up a loop of its own takes the keys and the mouse; its windows are never active
 * and have no focus. The scheme is WINN's (murm386, apps/win/user/menu.c).
 */
#include <string.h>

#include "common.h"

typedef uint32_t u32;

enum { MF_GRAYED = 1, MF_DISABLED = 2, MF_BITMAP = 4, MF_CHECKED = 8, MF_POPUP = 0x10, MF_HILITE = 0x80, MF_OWNERDRAW = 0x100, MF_RADIO = 0x200, MF_BYPOSITION = 0x400,
       MF_SEPARATOR = 0x800, MF_DEFAULT = 0x1000, MF_MOUSESELECT = 0x8000, TYPES = MF_BITMAP | 0x60 | MF_OWNERDRAW | MF_RADIO | MF_SEPARATOR | 0x4000,
       STATES = MF_GRAYED | MF_DISABLED | MF_CHECKED | MF_DEFAULT };
#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif

typedef struct { u32 type, state, id, sub, data; WCHAR *text; int32_t y, h; } item_t;
typedef struct { u32 h, n, room; int32_t w, high; item_t *items; } menu_t;

static u32 fail(u32 error) { ce_last_error = error; return 0; }
static menu_t *menu_of(u32 h) { menu_t *m = gwe_get(h, OBJ_MENU); if (!m) fail(1401); return m; }       /* ERROR_INVALID_MENU_HANDLE */

/* ---- menus and their items ---- */

u32 ce_CreatePopupMenu(void) {
    menu_t *m = gwe_start() ? plat_alloc(sizeof *m, 8) : NULL;
    if (!m) return fail(8);
    memset(m, 0, sizeof *m);
    if (!(m->h = gwe_new(OBJ_MENU, m))) { plat_free(m); return 0; }
    return m->h;
}
u32 ce_CreateMenu(void) { return ce_CreatePopupMenu(); }
u32 ce_DestroyMenu(u32 h) {
    menu_t *m = menu_of(h);
    if (!m) return 0;
    gwe_drop(h);
    for (u32 i = 0; i < m->n; i++) { if (m->items[i].sub) ce_DestroyMenu(m->items[i].sub); if (m->items[i].text) plat_free(m->items[i].text); }
    if (m->items) plat_free(m->items);
    plat_free(m);
    return 1;
}
static WCHAR *copied(const WCHAR *s) {
    u32 n = (ce_wide_length(s) + 1) * sizeof *s;
    WCHAR *p = plat_alloc(n, 8);
    if (p) memcpy(p, s, n);
    return p;
}
/* By position or by command; a command may be in a submenu */
static item_t *find(u32 h, u32 key, u32 flags, menu_t **in) {
    menu_t *m = menu_of(h);
    if (!m) return NULL;
    *in = m;
    if (flags & MF_BYPOSITION) return key < m->n ? &m->items[key] : NULL;
    for (u32 i = 0; i < m->n; i++) if (m->items[i].id == key && !m->items[i].sub) return &m->items[i];
    for (u32 i = 0; i < m->n; i++) { item_t *it = m->items[i].sub ? find(m->items[i].sub, key, flags, in) : NULL; if (it) return it; }
    for (u32 i = 0; i < m->n; i++) if (m->items[i].id == key) { *in = m; return &m->items[i]; }
    return NULL;
}
static bool insert(menu_t *m, u32 at, const item_t *it) {
    if (m->n == m->room) {
        item_t *p = plat_alloc((m->room + 8) * sizeof *p, 8);
        if (!p) { fail(8); return false; }
        if (m->items) { memcpy(p, m->items, m->n * sizeof *p); plat_free(m->items); }
        m->items = p;
        m->room += 8;
    }
    if (at > m->n) at = m->n;
    memmove(&m->items[at + 1], &m->items[at], (m->n++ - at) * sizeof *it);
    m->items[at] = *it;
    return true;
}
static item_t new_item(u32 flags, u32 id, u32 text) {
    item_t it = { .type = flags & TYPES, .state = flags & STATES, .id = id, .sub = flags & MF_POPUP && gwe_get(id, OBJ_MENU) ? id : 0 };
    if (flags & (MF_OWNERDRAW | MF_BITMAP | MF_SEPARATOR)) it.data = text;
    else if (text) it.text = copied(G(const WCHAR, text));
    return it;
}
u32 ce_InsertMenuW(u32 h, u32 at, u32 flags, u32 id, u32 text) {
    menu_t *m = menu_of(h);
    if (!m) return 0;
    if (at != ~0u) {
        const item_t *before = find(h, at, flags, &m);
        if (!before && !(flags & MF_BYPOSITION)) return fail(1456);             /* ERROR_MENU_ITEM_NOT_FOUND */
        at = before ? (u32)(before - m->items) : m->n;
    }
    item_t it = new_item(flags, id, text);
    return insert(m, at, &it);
}
u32 ce_AppendMenuW(u32 h, u32 flags, u32 id, u32 text) { return ce_InsertMenuW(h, ~0u, flags | MF_BYPOSITION, id, text); }
static u32 take_out(u32 h, u32 key, u32 flags, bool with_sub) {
    menu_t *m;
    item_t *it = find(h, key, flags, &m);
    if (!it) return fail(1456);
    if (with_sub && it->sub) ce_DestroyMenu(it->sub);
    if (it->text) plat_free(it->text);
    m->n--;
    memmove(it, it + 1, (size_t)(&m->items[m->n] - it) * sizeof *it);
    return 1;
}
u32 ce_RemoveMenu(u32 h, u32 key, u32 flags) { return take_out(h, key, flags, false); }
u32 ce_DeleteMenu(u32 h, u32 key, u32 flags) { return take_out(h, key, flags, true); }
u32 ce_EnableMenuItem(u32 h, u32 key, u32 flags) {
    menu_t *m;
    item_t *it = find(h, key, flags, &m);
    if (!it) return ~0u;
    u32 was = it->state & (MF_GRAYED | MF_DISABLED);
    it->state = (it->state & ~(u32)(MF_GRAYED | MF_DISABLED)) | (flags & (MF_GRAYED | MF_DISABLED));
    return was;
}
u32 ce_CheckMenuItem(u32 h, u32 key, u32 flags) {
    menu_t *m;
    item_t *it = find(h, key, flags, &m);
    if (!it) return ~0u;
    u32 was = it->state & MF_CHECKED;
    it->state = (it->state & ~(u32)MF_CHECKED) | (flags & MF_CHECKED);
    return was;
}
u32 ce_CheckMenuRadioItem(u32 h, u32 first, u32 last, u32 on, u32 flags) {
    u32 done = 0;
    for (u32 k = first; k <= last && k - first < 1024; k++) {
        menu_t *m;
        item_t *it = find(h, k, flags, &m);
        if (!it) continue;
        if (k == on) { it->type |= MF_RADIO; it->state |= MF_CHECKED; done = 1; } else it->state &= ~(u32)MF_CHECKED;
    }
    return done;
}
u32 ce_GetSubMenu(u32 h, u32 at) { menu_t *m = menu_of(h); return m && at < m->n ? m->items[at].sub : 0; }
u32 ce_DrawMenuBar(u32 h) { return window_of(h) != NULL; }

typedef struct { u32 size, mask, type, state, id, sub, checked, unchecked, data, text, n; } MENUITEMINFO;
enum { MIIM_STATE = 1, MIIM_ID = 2, MIIM_SUBMENU = 4, MIIM_TYPE = 0x10, MIIM_DATA = 0x20 };
u32 ce_SetMenuItemInfoW(u32 h, u32 key, u32 position, u32 info) {
    const MENUITEMINFO *i = G(const MENUITEMINFO, info);
    menu_t *m;
    item_t *it = find(h, key, position ? MF_BYPOSITION : 0, &m);
    if (!it) return fail(1456);
    if (i->mask & MIIM_TYPE) {
        if (it->text) { plat_free(it->text); it->text = NULL; }
        it->type = i->type & TYPES;
        if (it->type & (MF_BITMAP | MF_OWNERDRAW)) it->data = i->text;
        else if (i->text && !(it->type & MF_SEPARATOR)) it->text = copied(G(const WCHAR, i->text));
    }
    if (i->mask & MIIM_STATE) it->state = i->state & STATES;
    if (i->mask & MIIM_ID) it->id = i->id;
    if (i->mask & MIIM_SUBMENU) it->sub = i->sub && gwe_get(i->sub, OBJ_MENU) ? i->sub : 0;
    if (i->mask & MIIM_DATA) it->data = i->data;
    return 1;
}
u32 ce_GetMenuItemInfoW(u32 h, u32 key, u32 position, u32 info) {
    MENUITEMINFO *i = G(MENUITEMINFO, info);
    menu_t *m;
    const item_t *it = find(h, key, position ? MF_BYPOSITION : 0, &m);
    if (!it) return fail(1456);
    if (i->mask & MIIM_TYPE) {
        u32 n = it->text ? ce_wide_length(it->text) : 0;
        i->type = it->type;
        if (it->type & (MF_BITMAP | MF_OWNERDRAW)) i->text = it->data;
        else {
            if (i->text && i->n) { u32 k = n < i->n - 1 ? n : i->n - 1; if (k) memcpy(G(WCHAR, i->text), it->text, k * 2); G(WCHAR, i->text)[k] = 0; }
            i->n = n;
        }
    }
    if (i->mask & MIIM_STATE) i->state = it->state;
    if (i->mask & MIIM_ID) i->id = it->id;
    if (i->mask & MIIM_SUBMENU) i->sub = it->sub;
    if (i->mask & MIIM_DATA) i->data = it->data;
    return 1;
}

/* ---- from a resource ---- */

static const uint16_t *aligned(const uint16_t *p) { return (const uint16_t *)((P(p) + 3) & ~3u); }
static const uint16_t *read_items(u32 h, const uint16_t *p, bool extended, u32 depth) {
    enum { LAST = 0x80 };
    for (bool last = false; !last && p;) {
        u32 flags, id = 0;
        bool popup;
        if (extended) {                         /* type, state, id: 32 bits each */
            p = aligned(p);
            flags = (p[0] & TYPES) | (p[2] & STATES);
            id = p[4] | (u32)p[5] << 16;
            last = p[6] & LAST;
            popup = p[6] & 1;
            p += 7;
        } else {
            flags = *p++;
            last = flags & LAST;
            popup = flags & MF_POPUP;
            flags &= TYPES | STATES;
            if (!popup) id = *p++;
        }
        const uint16_t *text = p;
        while (*p++) { }
        if (!*text && !popup && !id) flags |= MF_SEPARATOR;
        if (popup) {
            if (extended) p = aligned(p) + 2;   /* a help number */
            u32 sub = depth < 8 ? ce_CreatePopupMenu() : 0;
            if (!sub) return NULL;
            p = read_items(sub, p, extended, depth + 1);
            u32 number = id;
            if (!ce_AppendMenuW(h, flags | MF_POPUP, sub, P(text))) return NULL;
            if (extended) { menu_t *m = menu_of(h); m->items[m->n - 1].id = number; }
        } else if (!ce_AppendMenuW(h, flags, id, P(text))) return NULL;
    }
    return p;
}
u32 ce_LoadMenuW(u32 module, u32 name) {
    u32 size = 0;
    const uint16_t *p = resource_load(module, name, 4, &size);  /* RT_MENU */
    if (!p || size < 8) return 0;
    u32 h = ce_CreatePopupMenu();
    if (h) read_items(h, p + 2 + p[1] / 2, p[0] == 1, 0);
    return h;
}

/* ---- on the screen ---- */

enum { LEVELS = 8, CHECK = 16, ARROW = 12, GAP = 12, EDGE = 10, TIMER = 1, HOVER = 250, SCROLL = 80 };
typedef struct { u32 menu, wnd; int32_t sel, top; bool scrolls; } level_t;      /* top: how many dots are above; scrolls: with arrows at both ends */
static struct { u32 owner, active, flags, command; int32_t n, x, y; bool done, armed; rect_t not; level_t l[LEVELS];
                u32 bar; int32_t (*at)(u32, int32_t, int32_t), here, next; } T CE_COLD_BSS;
/* x, y: the mouse at the beginning; armed: the button that is let go now may choose; not: what is not to be covered;
 * at: it belongs to the place `here` of a bar; next: the place that is wanted instead, or MENU_xxx */
void menus_end(void) { memset(&T, 0, sizeof T); }

static u32 left_part(const WCHAR *s) { u32 n = 0; while (s[n] && s[n] != '\t') n++; return n; }
static int32_t text_size(u32 hdc, const WCHAR *s, u32 n) { rect_t r = { 0 }; if (n) ce_DrawTextW(hdc, P(s), n, P(&r), DT_SINGLELINE | DT_CALCRECT); return r.r; }
static void lay_out(menu_t *m) {
    u32 hdc = ce_GetDC(0), h = m->h;
    int32_t line = gdi_text_height(gdi_dc(hdc)) + 4, left = 0, right = 0, own = 0, y = 0;
    for (u32 i = 0; i < m->n; i++) {
        item_t *it = &m->items[i];
        it->h = it->type & MF_SEPARATOR ? 7 : line;
        if (it->type & MF_OWNERDRAW) {
            measureitem_t s = { ODT_MENU, 0, it->id, 0, (u32)it->h, it->data };
            gwe_send(T.owner, WM_MEASUREITEM, 0, P(&s));
            if (!(m = gwe_get(h, OBJ_MENU)) || i >= m->n) break;
            it = &m->items[i];
            it->h = (int32_t)s.h;
            if ((int32_t)s.w > own) own = (int32_t)s.w;
        } else if (it->text) {
            u32 n = left_part(it->text);
            int32_t w = text_size(hdc, it->text, n);
            if (w > left) left = w;
            if (it->text[n] && (w = text_size(hdc, it->text + n + 1, ce_wide_length(it->text + n + 1))) > right) right = w;
        }
        it->y = y;
        y += it->h;
    }
    ce_ReleaseDC(0, hdc);
    if (!m) return;
    left += CHECK + ARROW + (right ? GAP + right : 0);
    m->w = left > own + CHECK ? left : own + CHECK;
    m->high = y;
}
static int32_t end_gap(const level_t *l) { return l->scrolls ? EDGE : 0; }
static rect_t item_rect(const level_t *l, const menu_t *m, int32_t i) {
    const item_t *it = &m->items[i];
    int32_t y = it->y - l->top + end_gap(l);
    return (rect_t){ 0, y, m->w, y + it->h };
}
static void draw_item(int32_t level, int32_t i, u32 hdc, u32 action) {
    const level_t *l = &T.l[level];
    const menu_t *m = gwe_get(l->menu, OBJ_MENU);
    const window_t *w = gwe_get(l->wnd, OBJ_WINDOW);
    dc_t *d = gdi_dc(hdc);
    if (!m || !w || !d || i < 0 || i >= (int32_t)m->n) return;
    const item_t *it = &m->items[i];
    rect_t r = item_rect(l, m, i), all = control_rect(w), seen = { 0, end_gap(l), all.r, all.b - end_gap(l) };
    bool on = l->sel == i, gray = it->state & (MF_GRAYED | MF_DISABLED);
    gdi_clip_more(d, &seen);
    if (it->type & MF_OWNERDRAW) {
        drawitem_t s = { ODT_MENU, 0, it->id, action, (on ? ODS_SELECTED : 0) | (gray ? ODS_GRAYED : 0) | (it->state & MF_CHECKED ? ODS_CHECKED : 0), l->menu, hdc, r, it->data };
        gwe_send(T.owner, WM_DRAWITEM, 0, P(&s));
    } else if (it->type & MF_SEPARATOR) {
        rect_t line = { r.l + 1, r.t + 2, r.r - 1, r.b - 3 };
        ce_FillRect(hdc, P(&r), ce_GetSysColorBrush(COLOR_MENU));
        ce_DrawEdge(hdc, P(&line), 6, 2);       /* EDGE_ETCHED, BF_TOP */
    } else {
        ce_FillRect(hdc, P(&r), ce_GetSysColorBrush(on ? COLOR_HIGHLIGHT : COLOR_MENU));
        ce_SetTextColor(hdc, ce_GetSysColor(gray ? COLOR_GRAYTEXT : on ? COLOR_HIGHLIGHTTEXT : COLOR_MENUTEXT));
        rect_t mark = { r.l + 1, r.t, r.l + CHECK - 1, r.b }, arrow = { r.r - ARROW, r.t, r.r, r.b }, text = { r.l + CHECK, r.t, r.r - ARROW, r.b };
        if (it->state & MF_CHECKED) control_part(d, &mark, DFC_MENU, it->type & MF_RADIO ? 2 : 1);
        if (it->sub) control_part(d, &arrow, DFC_MENU, 0);
        if (it->text) {
            u32 n = left_part(it->text), flags = DT_SINGLELINE | DT_VCENTER;
            if (n) control_text(hdc, it->text, n, &text, flags, gray && !on);
            if (it->text[n]) control_text(hdc, it->text + n + 1, ~0u, &text, flags | DT_RIGHT, gray && !on);
        }
    }
    if ((d = gdi_dc(hdc))) gdi_clip_again(d);
}
static void draw_ends(const level_t *l, u32 hdc) {
    const window_t *w = gwe_get(l->wnd, OBJ_WINDOW);
    const menu_t *m = gwe_get(l->menu, OBJ_MENU);
    dc_t *d = gdi_dc(hdc);
    if (!l->scrolls || !w || !m || !d) return;
    rect_t r = control_rect(w), up = { 0, 0, r.r, EDGE }, down = { 0, r.b - EDGE, r.r, r.b };
    ce_FillRect(hdc, P(&up), ce_GetSysColorBrush(COLOR_MENU));
    ce_FillRect(hdc, P(&down), ce_GetSysColorBrush(COLOR_MENU));
    for (int32_t i = 0; i < 4; i++) {           /* a small arrow while there is more */
        if (l->top > 0) gdi_fill(d, &(rect_t){ r.r / 2 - i, 3 + i, r.r / 2 + i + 1, 4 + i }, 0);
        if (l->top + r.b - 2 * EDGE < m->high) gdi_fill(d, &(rect_t){ r.r / 2 - i, r.b - 4 - i, r.r / 2 + i + 1, r.b - 3 - i }, 0);
    }
}
u32 menu_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    if (message != WM_PAINT) return message == WM_ERASEBKGND ? 1 : ce_DefWindowProcW(h, message, wparam, lparam);
    paint_t ps;
    u32 hdc = ce_BeginPaint(h, P(&ps));
    for (int32_t l = 0; l < T.n; l++) {
        const menu_t *m = gwe_get(T.l[l].menu, OBJ_MENU);
        if (T.l[l].wnd != h || !m) continue;
        for (int32_t i = 0; i < (int32_t)m->n; i++) draw_item(l, i, hdc, ODA_DRAWENTIRE);
        draw_ends(&T.l[l], hdc);
    }
    ce_EndPaint(h, P(&ps));
    return 0;
}

/* ---- to go through it ---- */

static void tell(u32 message, u32 wparam, u32 lparam) { if (!(T.flags & 0x80) && gwe_get(T.owner, OBJ_WINDOW)) gwe_send(T.owner, message, wparam, lparam); }     /* TPM_NONOTIFY */
static void close_to(int32_t n) { while (T.n > n) { u32 h = T.l[--T.n].wnd; if (gwe_get(h, OBJ_WINDOW)) ce_DestroyWindow(h); } }
static void open(u32 menu, rect_t beside, u32 index) {          /* beside: the item it belongs to; the first one: a point */
    menu_t *m = gwe_get(menu, OBJ_MENU);
    if (!m || T.n == LEVELS) return;
    tell(WM_INITMENUPOPUP, menu, index);
    if (!(m = gwe_get(menu, OBJ_MENU)) || !m->n) return;
    lay_out(m);
    if (!(m = gwe_get(menu, OBJ_MENU))) return;
    rect_t s = gdi_screen_rect;
    int32_t w = m->w + 2, h = m->high + 2, x, y;
    bool scrolls = h > s.b;
    if (scrolls) h = s.b;
    if (T.n) {                                  /* to the right of its item, else to the left */
        x = beside.r + w <= s.r ? beside.r : beside.l - w >= 0 ? beside.l - w : s.r - w;
        y = beside.t;
    } else {
        x = beside.l;
        y = beside.t;
        if (T.flags & 4) x -= w / 2; else if (T.flags & 8) x -= w;              /* TPM_CENTERALIGN, TPM_RIGHTALIGN */
        if (T.flags & 0x10) y -= h / 2; else if (T.flags & 0x20) y -= h;        /* TPM_VCENTERALIGN, TPM_BOTTOMALIGN */
        rect_t *not = &T.not, both;
        if (rect_empty(not)) { if (y + h > s.b && y - h >= 0) y -= h; }
        else if (rect_and(&both, not, &(rect_t){ x, y, x + w, y + h }) || y + h > s.b) y = not->b + h <= s.b || not->t - h < 0 ? not->b : not->t - h;
    }
    if (x + w > s.r) x = s.r - w;
    if (y + h > s.b) y = s.b - h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    level_t *l = &T.l[T.n];
    *l = (level_t){ .menu = menu, .sel = -1, .scrolls = scrolls };
    l->wnd = ce_CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST, P(u"#32768"), 0, WS_POPUP | WS_BORDER, x, y, w, h, T.owner, 0, 0, 0);
    if (!l->wnd) return;
    T.n++;
    ce_ShowWindow(l->wnd, 8);                   /* SW_SHOWNA */
    if (gwe_get(l->wnd, OBJ_WINDOW)) ce_UpdateWindow(l->wnd);
}
static void select_item(int32_t level, int32_t i, bool mouse) {
    level_t *l = &T.l[level];
    const menu_t *m = gwe_get(l->menu, OBJ_MENU);
    int32_t was = l->sel;
    if (!m || was == i) return;
    l->sel = i;
    u32 hdc = ce_GetDC(l->wnd);
    if (l->scrolls && i >= 0) {                 /* all of it into sight */
        rect_t r = item_rect(l, m, i);
        const window_t *w = gwe_get(l->wnd, OBJ_WINDOW);
        int32_t low = w ? control_rect(w).b - EDGE : 0, top = l->top;
        if (r.t < EDGE) l->top -= EDGE - r.t; else if (r.b > low) l->top += r.b - low;
        if (top != l->top) { control_redraw(l->wnd); ce_UpdateWindow(l->wnd); }
    }
    draw_item(level, was, hdc, ODA_SELECT);
    draw_item(level, i, hdc, ODA_SELECT);
    ce_ReleaseDC(l->wnd, hdc);
    if (!(m = gwe_get(l->menu, OBJ_MENU)) || i < 0 || i >= (int32_t)m->n) return;
    const item_t *it = &m->items[i];
    tell(WM_MENUSELECT, (it->sub ? (u32)i : it->id & 0xffff) | (it->type | it->state | MF_HILITE | (it->sub ? MF_POPUP : 0) | (mouse ? MF_MOUSESELECT : 0)) << 16, l->menu);
}
static void open_sub(int32_t level, bool first) {
    const level_t *l = &T.l[level];
    const menu_t *m = gwe_get(l->menu, OBJ_MENU);
    const window_t *w = gwe_get(l->wnd, OBJ_WINDOW);
    if (!m || !w || l->sel < 0 || l->sel >= (int32_t)m->n || !m->items[l->sel].sub || m->items[l->sel].state & (MF_GRAYED | MF_DISABLED)) return;
    u32 sub = m->items[l->sel].sub;
    if (T.n <= level + 1 || T.l[level + 1].menu != sub) {
        close_to(level + 1);
        rect_t r = item_rect(l, m, l->sel);
        r = rect_moved(&r, w->client.l, w->client.t);
        r.l += 3; r.r -= 3; r.t -= 1;
        open(sub, r, (u32)l->sel);
    }
    if (first && T.n > level + 1 && T.l[level + 1].sel < 0) select_item(level + 1, 0, false);
}
static void choose(int32_t level) {
    const menu_t *m = gwe_get(T.l[level].menu, OBJ_MENU);
    int32_t i = T.l[level].sel;
    if (!m || i < 0 || i >= (int32_t)m->n) return;
    const item_t *it = &m->items[i];
    if (it->type & MF_SEPARATOR || it->state & (MF_GRAYED | MF_DISABLED)) return;
    if (it->sub) { open_sub(level, true); return; }
    T.command = it->id;
    T.done = true;
}
static void step(int32_t level, int32_t by) {   /* to the next one that is no line */
    const menu_t *m = gwe_get(T.l[level].menu, OBJ_MENU);
    int32_t n = m ? (int32_t)m->n : 0, i = T.l[level].sel < 0 ? by > 0 ? n - 1 : 0 : T.l[level].sel;
    for (int32_t k = 0; k < n; k++) {
        i = (i + by + n) % n;
        if (!(m->items[i].type & MF_SEPARATOR)) { select_item(level, i, false); return; }
    }
}
static bool has_letter(const item_t *it, u32 c, bool first) {
    const WCHAR *s = it->text;
    if (!s) return false;
    if (first) return ce_CharUpperW(*s) == c;
    for (; *s; s++) if (*s == '&') { if (!*++s) return false; if (*s != '&') return ce_CharUpperW(*s) == c; }
    return false;
}
static void letter(u32 c) {
    int32_t level = T.n - 1;
    const menu_t *m = gwe_get(T.l[level].menu, OBJ_MENU);
    c = ce_CharUpperW(c & 0xffff);
    if (!m || c <= ' ') return;
    for (u32 first = 0; first < 2; first++) {   /* the underlined letters, then the first ones */
        int32_t found = -1, hits = 0, n = (int32_t)m->n;
        for (int32_t k = 1; k <= n; k++) {
            int32_t i = ((T.l[level].sel < 0 ? n - 1 : T.l[level].sel) + k) % n;
            if (has_letter(&m->items[i], c, first)) { if (!hits++) found = i; }
        }
        if (!hits) continue;
        select_item(level, found, false);
        if (hits == 1) choose(level);
        return;
    }
}
static void on_key(u32 vk) {
    int32_t level = T.n - 1;
    const menu_t *m = gwe_get(T.l[level].menu, OBJ_MENU);
    switch (vk) {
    case VK_UP: step(level, -1); break;
    case VK_DOWN: step(level, 1); break;
    case VK_HOME: case VK_END:
        if (T.l[level].sel >= 0) select_item(level, -1, false);
        step(level, vk == VK_HOME ? 1 : -1);
        break;
    case VK_LEFT: if (level) close_to(level); else if (T.at) { T.next = MENU_LEFT; T.done = true; } break;
    case VK_RIGHT: {
        int32_t i = T.l[level].sel;
        if (T.at && (!m || i < 0 || i >= (int32_t)m->n || !m->items[i].sub)) { T.next = MENU_RIGHT; T.done = true; }
        else if (m && i < 0) step(level, 1);
        else open_sub(level, true);
        break;
    }
    case VK_RETURN: choose(level); break;
    case VK_ESCAPE: if (level) close_to(level); else T.done = true; break;
    case VK_MENU: case VK_F10: T.done = true; break;
    default: break;
    }
}
/* The level under the mouse, or -1; *i: its item, -1 none, -2 and -3 the upper and the lower end */
static int32_t level_at(int32_t x, int32_t y, int32_t *i) {
    *i = -1;
    for (int32_t k = T.n - 1; k >= 0; k--) {
        const window_t *w = gwe_get(T.l[k].wnd, OBJ_WINDOW);
        const menu_t *m = gwe_get(T.l[k].menu, OBJ_MENU);
        if (!w || !m || !rect_has(&w->rc, x, y)) continue;
        y -= w->client.t;
        if (T.l[k].scrolls && (y < EDGE || y >= control_rect(w).b - EDGE)) { *i = y < EDGE ? -2 : -3; return k; }
        for (int32_t n = 0; n < (int32_t)m->n; n++) { rect_t r = item_rect(&T.l[k], m, n); if (y >= r.t && y < r.b) *i = n; }
        return k;
    }
    return -1;
}
static void hover(void) {                       /* the mouse has been there for a while */
    int32_t i, level = level_at(gwe_mouse.x, gwe_mouse.y, &i);
    if (level < 0) return;
    if (i < -1) {
        level_t *l = &T.l[level];
        const menu_t *m = gwe_get(l->menu, OBJ_MENU);
        const window_t *w = gwe_get(l->wnd, OBJ_WINDOW);
        int32_t most = m->high - (control_rect(w).b - 2 * EDGE), top = l->top + (i == -2 ? -17 : 17);
        if (top > most) top = most;
        if (top < 0) top = 0;
        if (top == l->top) return;
        close_to(level + 1);
        l->top = top;
        control_redraw(l->wnd);
        ce_SetTimer(T.l[0].wnd, TIMER, SCROLL, 0);
        return;
    }
    if (i < 0 || i != T.l[level].sel) return;
    const menu_t *m = gwe_get(T.l[level].menu, OBJ_MENU);
    if (m->items[i].sub) open_sub(level, false); else close_to(level + 1);
}
static void on_mouse(const msg_t *m) {
    bool down = m->message == WM_LBUTTONDOWN || m->message == WM_RBUTTONDOWN || m->message == WM_LBUTTONDBLCLK || m->message == WM_RBUTTONDBLCLK;
    int32_t i, level = level_at(m->pt.x, m->pt.y, &i), place = T.at && level < 0 ? T.at(T.bar, m->pt.x, m->pt.y) : -1;
    if (place >= 0) {                           /* along the bar with it; a second click on its own place closes it */
        if (place != T.here && (down || m->pt.x != T.x || m->pt.y != T.y)) T.next = place;
        T.done = T.next >= 0 || down;
        return;
    }
    if (m->pt.x != T.x || m->pt.y != T.y) T.armed = true;
    if (down) { T.armed = true; if (level < 0) { T.done = true; return; } }
    if (level < 0) return;
    if (i != T.l[level].sel && i != -1) {
        if (i >= 0) select_item(level, i, true);
        ce_SetTimer(T.l[0].wnd, TIMER, i < 0 ? SCROLL : HOVER, 0);
    }
    if (i < 0) return;
    if (down) open_sub(level, false);
    else if (m->message != WM_MOUSEMOVE && T.armed) choose(level);
}
static void begin(u32 owner, u32 flags) {
    memset(&T, 0, sizeof T);
    T.owner = owner;
    T.active = active ? active->h : 0;
    T.flags = flags;
    T.x = gwe_mouse.x;
    T.y = gwe_mouse.y;
    T.next = -1;
}
static u32 track(u32 owner) {                   /* the command, 0: none */
    if (T.n) ce_SetCapture(T.l[0].wnd);
    while (T.n && !T.done && gwe_get(owner, OBJ_WINDOW)) {
        const window_t *w = gwe_get(T.l[0].wnd, OBJ_WINDOW);
        if (!w || capture != w || (active ? active->h : 0) != T.active) break;
        msg_t m;
        if (!ce_GetMessageW(P(&m), 0, 0, 0)) { ce_PostQuitMessage(m.wparam); break; }
        if (m.message >= WM_MOUSEMOVE && m.message <= WM_MBUTTONDBLCLK) on_mouse(&m);
        else if (m.message == WM_KEYDOWN || m.message == WM_SYSKEYDOWN) { on_key(m.wparam); if (!T.done && T.n) ce_TranslateMessage(P(&m)); }
        else if (m.message == WM_CHAR || m.message == WM_SYSCHAR) letter(m.wparam);
        else if (m.message == WM_TIMER && T.n && m.hwnd == T.l[0].wnd) { ce_KillTimer(m.hwnd, TIMER); hover(); }
        else if (m.message != WM_KEYUP && m.message != WM_SYSKEYUP && m.message != WM_MOUSEWHEEL) ce_DispatchMessageW(P(&m));
    }
    u32 command = T.done ? T.command : 0;
    if (T.n && capture == gwe_get(T.l[0].wnd, OBJ_WINDOW)) ce_ReleaseCapture();
    close_to(0);
    tell(WM_MENUSELECT, 0xffff0000, 0);
    return command;
}
u32 ce_TrackPopupMenuEx(u32 menu, u32 flags, int32_t x, int32_t y, u32 owner, u32 params) {
    if (!menu_of(menu) || !window_of(owner) || T.owner) return 0;
    begin(owner, flags);
    tell(WM_ENTERMENULOOP, 1, 0);
    if (params) T.not = *(const rect_t *)(G(const u32, params) + 1);            /* a TPMPARAMS */
    open(menu, (rect_t){ x, y, x, y }, 0);
    u32 command = track(owner);
    tell(WM_EXITMENULOOP, 1, 0);
    T.owner = 0;
    if (flags & 0x100) return command;          /* TPM_RETURNCMD */
    if (command) gwe_post(owner, WM_COMMAND, command & 0xffff, 0);
    return 1;
}

/* ---- for bars of menus ---- */

u32 menu_count(u32 menu) { const menu_t *m = gwe_get(menu, OBJ_MENU); return m ? m->n : 0; }
bool menu_look(u32 menu, u32 i, menu_look_t *l) {
    const menu_t *m = gwe_get(menu, OBJ_MENU);
    if (!m || i >= m->n) return false;
    *l = (menu_look_t){ m->items[i].id, m->items[i].sub, m->items[i].state, m->items[i].text ? m->items[i].text : u"" };
    return true;
}
bool menus_up(void) { return T.owner; }
int32_t menu_of_bar(u32 menu, u32 index, u32 owner, const rect_t *place, bool first, u32 bar, int32_t (*at)(u32, int32_t, int32_t), int32_t here) {
    if (!gwe_get(menu, OBJ_MENU) || !window_of(owner) || T.owner) return -1;
    begin(owner, 0);
    T.not = *place;
    T.bar = bar;
    T.at = at;
    T.here = here;
    open(menu, (rect_t){ place->l, place->b, place->l, place->b }, index);
    if (first && T.n) step(0, 1);
    u32 command = track(owner);
    T.owner = 0;
    if (command) gwe_post(owner, WM_COMMAND, command & 0xffff, 0);
    return command ? -1 : T.next;
}
