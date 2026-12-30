/*
 * pico-pxa: windows: classes, the tree, places, what is visible, painting, activation, and what
 * DefWindowProc does. The scheme is WINN's (murm386, apps/win/user/wnd.c).
 * SPDX-License-Identifier: MIT
 *
 * A window has no picture of its own. When something becomes visible, damage() notes it in the
 * windows' update regions, and they paint it when they get WM_PAINT. As on CE a window never draws
 * over its siblings above or its children, whatever its style.
 */
#include <string.h>

#include "common.h"

typedef uint32_t u32;

enum { ERROR_INVALID_HANDLE = 6, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_INVALID_PARAMETER = 87, ERROR_INVALID_WINDOW_HANDLE = 1400,
       ERROR_CANNOT_FIND_WND_CLASS = 1407, ERROR_CLASS_ALREADY_EXISTS = 1410, ERROR_CLASS_DOES_NOT_EXIST = 1411, ERROR_CLASS_HAS_WINDOWS = 1412, ERROR_INVALID_INDEX = 1413 };
enum { HWND_TOP = 0, HWND_BOTTOM = 1, HWND_TOPMOST = -1, HWND_NOTOPMOST = -2 };
enum { CAPTION = 20, BUTTON = 16 };             /* the caption's height, its button's size */
enum { WS_MAXIMIZE = 0x1000000 };
static u32 fail(u32 error) { ce_last_error = error; return 0; }
struct prop { struct prop *next; u32 number, data; WCHAR name[]; };

window_t *desktop, *active, *focus, *capture;
u32 layout;
static wclass_t *classes;
static u32 last_atom;

window_t *window_of(u32 h) {
    window_t *w = gwe_get(h, OBJ_WINDOW);
    if (!w) fail(ERROR_INVALID_WINDOW_HANDLE);
    return w;
}
bool window_inside(const window_t *w, const window_t *top) { while (w && w != top) w = w->parent; return w; }
window_t *window_root(window_t *w) { while (w->parent && w->parent != desktop) w = w->parent; return w; }
bool window_shown(const window_t *w) {
    for (; w != desktop; w = w->parent) if (!w || !(w->style & WS_VISIBLE)) return false;
    return true;
}

/* ---- classes ---- */

static WCHAR *copied(const WCHAR *s) {
    u32 n = (ce_wide_length(s) + 1) * sizeof *s;
    WCHAR *p = plat_alloc(n, 8);
    if (p) memcpy(p, s, n);
    return p;
}
static wclass_t **class_place(u32 name) {       /* a name, or an atom */
    const WCHAR *s = name >> 16 ? G(const WCHAR, name) : NULL;
    wclass_t **p = &classes;
    while (*p && (s ? ce_wide_compare((*p)->name, s, ~0u) != 0 : (*p)->atom != name)) p = &(*p)->next;
    return p;
}
typedef struct { u32 style, proc; int32_t class_extra, window_extra; u32 instance, icon, cursor, background, menu, name; } WNDCLASS;
u32 ce_RegisterClassW(u32 wc) {
    const WNDCLASS *c = G(const WNDCLASS, wc);
    if (!gwe_start()) return 0;
    if (!(c->name >> 16) || c->class_extra < 0 || c->window_extra < 0) return fail(ERROR_INVALID_PARAMETER);
    if (*class_place(c->name)) return fail(ERROR_CLASS_ALREADY_EXISTS);
    u32 extra = ((u32)c->class_extra + 3) & ~3u;
    wclass_t *k = plat_alloc(sizeof *k + extra, 8);
    WCHAR *name = k ? copied(G(const WCHAR, c->name)) : NULL;
    if (!name) { if (k) plat_free(k); return fail(ERROR_NOT_ENOUGH_MEMORY); }
    memset(k, 0, sizeof *k + extra);
    *k = (wclass_t){ .next = classes, .name = name, .atom = 0xc000 + ++last_atom % 0x3000, .style = c->style, .proc = c->proc, .class_extra = extra,
                     .extra = ((u32)c->window_extra + 3) & ~3u, .instance = c->instance, .icon = c->icon, .cursor = c->cursor, .background = c->background };
    classes = k;
    return k->atom;
}
u32 ce_UnregisterClassW(u32 name, u32 instance) {
    wclass_t **p = class_place(name), *k = *p;
    (void)instance;
    if (!k) return fail(ERROR_CLASS_DOES_NOT_EXIST);
    if (k->windows) return fail(ERROR_CLASS_HAS_WINDOWS);
    *p = k->next;
    plat_free(k->name);
    plat_free(k);
    return 1;
}
u32 ce_GetClassInfoW(u32 instance, u32 name, u32 to) {
    wclass_t *k = *class_place(name);
    (void)instance;
    if (!k) return fail(ERROR_CLASS_DOES_NOT_EXIST);
    *G(WNDCLASS, to) = (WNDCLASS){ k->style, k->proc, (int32_t)k->class_extra, (int32_t)k->extra, k->instance, k->icon, k->cursor, k->background, 0, name };
    return 1;
}
static u32 *class_word(window_t *w, int32_t i) {
    wclass_t *k = w->cls;
    switch (i) {
    case -26: return &k->style;
    case -24: return &k->proc;
    case -14: return &k->icon;
    case -12: return &k->cursor;
    case -10: return &k->background;
    default:
        if (i >= 0 && !(i & 3) && (u32)i < k->class_extra) return &k->bytes[i / 4];
        fail(ERROR_INVALID_INDEX);
        return NULL;
    }
}
u32 ce_GetClassLongW(u32 h, int32_t i) { window_t *w = window_of(h); u32 *p = w ? class_word(w, i) : NULL; return p ? *p : 0; }
u32 ce_SetClassLongW(u32 h, int32_t i, u32 v) { window_t *w = window_of(h); u32 *p = w ? class_word(w, i) : NULL, old = p ? *p : 0; if (p) *p = v; return old; }
static u32 copy_text(u32 to, u32 cap, const WCHAR *s) {
    u32 n = s ? ce_wide_length(s) : 0;
    if (!cap) return 0;
    if (n > cap - 1) n = cap - 1;
    if (n) memcpy(G(WCHAR, to), s, n * sizeof *s);
    G(WCHAR, to)[n] = 0;
    return n;
}
u32 ce_GetClassNameW(u32 h, u32 to, u32 cap) { window_t *w = window_of(h); return w ? copy_text(to, cap, w->cls ? w->cls->name : NULL) : 0; }

/* ---- what is visible ---- */

/* A group box has nothing between its edges: what stands there is as visible as without it */
static rect_t inside(const window_t *w) { return (rect_t){ w->rc.l + 2, w->rc.t + w->hollow, w->rc.r - 2, w->rc.b - 2 }; }
static void cut(region_t *g, const window_t *s) {
    if (!(s->style & WS_VISIBLE)) return;
    if (!s->hollow) { region_rect(g, &s->rc, RGN_DIFF); return; }
    const rect_t a = s->rc, i = inside(s);
    region_rect(g, &(rect_t){ a.l, a.t, a.r, i.t }, RGN_DIFF);
    region_rect(g, &(rect_t){ a.l, i.t, i.l, a.b }, RGN_DIFF);
    region_rect(g, &(rect_t){ i.r, i.t, a.r, a.b }, RGN_DIFF);
    region_rect(g, &(rect_t){ i.l, i.b, i.r, a.b }, RGN_DIFF);
}
void window_visible(const window_t *w, bool whole, region_t *g) {
    if (!window_shown(w)) { region_set(g, &(rect_t){ 0 }); return; }
    region_set(g, whole ? &w->rc : &w->client);
    if (w->hollow) { rect_t i = inside(w); region_rect(g, &i, RGN_DIFF); }
    if (!whole || w == desktop) for (const window_t *c = w->child; c && g->n; c = c->next) cut(g, c);
    for (const window_t *k = w; k != desktop && g->n; k = k->parent) {
        region_rect(g, &k->parent->client, RGN_AND);
        for (const window_t *s = k->parent->child; s != k; s = s->next) cut(g, s);
    }
}
/* g has to be painted again, in w and what is in it */
static void damage(window_t *w, const region_t *g) {
    region_t part = { 0 }, in = { 0 };
    rect_t x;
    if (!(w->style & WS_VISIBLE) || !g->n || !rect_and(&x, &w->rc, &g->box)) return;
    window_visible(w, true, &part);
    region_combine(&part, &part, g, RGN_AND);
    if (w == shell_bar && part.n) shell_draw(&part);
    else if (w == desktop && part.n) {
        dc_t d = { .s = &gdi_screen, .clip = part };
        gdi_fill(&d, &part.box, gdi_system_color(1));
    } else if (part.n) {
        region_t own = { 0 };
        window_visible(w, false, &own);
        region_combine(&in, &part, &own, RGN_AND);
        region_free(&own);
        if (in.n) { region_combine(&w->update, &w->update, &in, RGN_OR); w->erase = true; }
        region_rect(&part, &w->client, RGN_DIFF);
        if (part.n) w->frame = true;
        message_wake(w->thread);
    }
    region_free(&in);
    region_free(&part);
    for (window_t *c = w->child; c; c = c->next) damage(c, g);
}

window_t *window_at(int32_t x, int32_t y) {
    window_t *w = desktop, *in = NULL;
    while (w) {
        window_t *c = w->child;
        if (w != desktop && !rect_has(&w->client, x, y)) break;
        for (; c; c = c->next) {
            if (!(c->style & WS_VISIBLE) || !rect_has(&c->rc, x, y) || (w != desktop && c->style & WS_DISABLED)) continue;
            rect_t i = inside(c);
            if (!c->hollow || !rect_has(&i, x, y)) break;
        }
        if (!c) break;
        in = w = c;
        if (w->style & WS_DISABLED) break;
    }
    return in;
}

/* ---- the tree ---- */

static void unlink_window(window_t *w) {
    window_t **p = &w->parent->child;
    while (*p && *p != w) p = &(*p)->next;
    if (*p) *p = w->next;
    w->next = NULL;
}
/* after: a handle of a sibling, or HWND_xxx */
static void link_window(window_t *w, u32 after) {
    bool top = w->parent == desktop;
    if (top && after == (u32)HWND_TOPMOST) w->ex |= WS_EX_TOPMOST;
    if (top && (after == (u32)HWND_NOTOPMOST || after == HWND_BOTTOM)) w->ex &= ~(u32)WS_EX_TOPMOST;
    window_t **p = &w->parent->child, *s = after != HWND_BOTTOM && after >> 16 && after < (u32)-2 ? gwe_get(after, OBJ_WINDOW) : NULL;
    if (s && s != w && s->parent == w->parent) {
        if (top && !(s->ex & WS_EX_TOPMOST)) w->ex &= ~(u32)WS_EX_TOPMOST;
        p = &s->next;
    } else if (after == HWND_BOTTOM) while (*p) p = &(*p)->next;
    if (top) while (*p && (*p)->ex & WS_EX_TOPMOST && !(w->ex & WS_EX_TOPMOST)) p = &(*p)->next;
    w->next = *p;
    *p = w;
}

/* ---- frames ---- */

static int32_t edge_of(u32 ex) { return ex & WS_EX_CLIENTEDGE ? 2 : ex & WS_EX_STATICEDGE ? 1 : 0; }
static int32_t border(u32 style, u32 ex) {
    return (style & WS_THICKFRAME || ex & WS_EX_DLGMODALFRAME || (style & WS_CAPTION) == WS_DLGFRAME ? 3 : style & WS_BORDER ? 1 : 0) + edge_of(ex);
}
static bool has_caption(u32 style) { return (style & WS_CAPTION) == WS_CAPTION && !(style & WS_CHILD); }
static rect_t client_of(u32 style, u32 ex, const rect_t *r) {
    int32_t b = border(style, ex);
    rect_t c = { r->l + b, r->t + b + (has_caption(style) ? CAPTION : 0), r->r - b, r->b - b };
    if (style & WS_VSCROLL && c.r - c.l >= SCROLL_SIZE) c.r -= SCROLL_SIZE;
    if (style & WS_HSCROLL && c.b - c.t >= SCROLL_SIZE) c.b -= SCROLL_SIZE;
    if (c.r < c.l) c.r = c.l;
    if (c.b < c.t) c.b = c.t;
    return c;
}
rect_t window_frame_rect(const window_t *w) { return client_of(w->style & ~(u32)(WS_VSCROLL | WS_HSCROLL), w->ex, &w->rc); }
u32 ce_AdjustWindowRectEx(u32 rect, u32 style, u32 menu, u32 ex) {
    rect_t *r = G(rect_t, rect);
    int32_t b = border(style, ex);
    (void)menu;
    *r = (rect_t){ r->l - b, r->t - b - (has_caption(style) ? CAPTION : 0), r->r + b, r->b + b };
    return 1;
}
static rect_t button_of(const rect_t *rc, int32_t b) { return (rect_t){ rc->r - b - BUTTON - 2, rc->t + b + 2, rc->r - b - 2, rc->t + b + 2 + BUTTON }; }
static bool has_button(const window_t *w) { return has_caption(w->style) && w->style & WS_SYSMENU; }
static bool has_ok(const window_t *w) { return has_caption(w->style) && w->ex & WS_EX_CAPTIONOKBTN; }
static rect_t ok_of(const window_t *w, const rect_t *rc, int32_t b) { rect_t r = button_of(rc, b); return has_button(w) ? rect_moved(&r, -BUTTON - 2, 0) : r; }
static void raised(dc_t *d, rect_t r) {         /* a small button */
    gdi_fill(d, &r, 0xffffff);
    gdi_fill(d, &(rect_t){ r.l + 1, r.t + 1, r.r, r.b }, 0);
    gdi_fill(d, &(rect_t){ r.l + 1, r.t + 1, r.r - 1, r.b - 1 }, 0x808080);
    gdi_fill(d, &(rect_t){ r.l + 1, r.t + 1, r.r - 2, r.b - 2 }, gdi_system_color(15));
}

static void draw_frame(window_t *w) {
    int32_t b = border(w->style, w->ex);
    if (!b && !has_caption(w->style) && !(w->style & (WS_VSCROLL | WS_HSCROLL))) return;
    dc_t *d = gdi_dc_new(w, true);
    if (!d || !gdi_dc(d->h)) return;
    rect_t r = { 0, 0, w->rc.r - w->rc.l, w->rc.b - w->rc.t }, c = window_frame_rect(w);
    u32 h = d->h, face = gdi_system_color(15);
    int32_t edge = edge_of(w->ex), outer = b - edge;
    c = rect_moved(&c, -w->rc.l, -w->rc.t);
    region_rect(&d->clip, &w->client, RGN_DIFF);
    for (int32_t i = 0; i < b; i++) {
        u32 light = i == 0 ? outer == 1 ? 0 : face : i == 1 ? 0xffffff : face, dark = i == 0 ? 0 : i == 1 ? 0x808080 : face;
        if (i >= outer) { light = i == outer ? 0x808080 : 0; dark = i == outer ? 0xffffff : face; }
        gdi_fill(d, &(rect_t){ r.l + i, r.t + i, r.r - i, r.t + i + 1 }, light);
        gdi_fill(d, &(rect_t){ r.l + i, r.t + i, r.l + i + 1, r.b - i }, light);
        gdi_fill(d, &(rect_t){ r.l + i, r.b - i - 1, r.r - i, r.b - i }, dark);
        gdi_fill(d, &(rect_t){ r.r - i - 1, r.t + i, r.r - i, r.b - i }, dark);
    }
    if (has_caption(w->style)) {
        rect_t cap = { c.l, c.t - CAPTION, c.r, c.t };
        gdi_fill(d, &cap, gdi_system_color(active == w ? 2 : 3));
        if (has_button(w)) {
            rect_t x = button_of(&r, b);
            raised(d, x);
            for (int32_t i = 0; i < 7; i++) {
                gdi_fill(d, &(rect_t){ x.l + 4 + i, x.t + 4 + i, x.l + 6 + i, x.t + 5 + i }, 0);
                gdi_fill(d, &(rect_t){ x.l + 10 - i, x.t + 4 + i, x.l + 12 - i, x.t + 5 + i }, 0);
            }
            cap.r = x.l - 2;
        }
        if (has_ok(w)) {
            rect_t x = ok_of(w, &r, b);
            raised(d, x);
            gdi_text(d, x.l + (BUTTON - gdi_text_width(d, u"ok", 2)) / 2, x.t + 1, u"ok", 2, 0);
            cap.r = x.l - 2;
        }
        region_rect(&d->clip, &(rect_t){ cap.l + w->rc.l, cap.t + w->rc.t, cap.r + w->rc.l, cap.b + w->rc.t }, RGN_AND);
        if (w->text) gdi_text(d, cap.l + 4, cap.t + (CAPTION - gdi_text_height(d)) / 2, w->text, ce_wide_length(w->text), gdi_system_color(active == w ? 9 : 19));
        region_copy(&d->clip, &d->visible);
        region_rect(&d->clip, &w->client, RGN_DIFF);
    }
    scroll_draw(w, d);
    gdi_dc_free(gwe_get(h, OBJ_DC));
}
static void frame_again(window_t *w) {
    if (!w || w == desktop || !window_shown(w)) return;
    w->frame = true;
    message_wake(w->thread);
}

/* ---- places ---- */

static void move_tree(window_t *w, int32_t dx, int32_t dy) {
    w->rc = rect_moved(&w->rc, dx, dy);
    w->client = rect_moved(&w->client, dx, dy);
    region_move(&w->update, dx, dy);
    for (window_t *c = w->child; c; c = c->next) move_tree(c, dx, dy);
}
typedef struct { u32 hwnd, after; int32_t x, y, cx, cy; u32 flags; } WINDOWPOS;

/* x, y: for a child in its parent's client area */
static bool set_pos(u32 h, u32 after, int32_t x, int32_t y, int32_t cx, int32_t cy, u32 flags) {
    window_t *w = window_of(h);
    if (!w || w == desktop) return false;
    const rect_t was = w->rc, was_client = w->client, *base = &w->parent->client;
    bool shown = w->style & WS_VISIBLE, redraw = !(flags & SWP_NOREDRAW);
    region_t old = { 0 }, new = { 0 }, part = { 0 }, kept = { 0 };
    if (cx < 0) cx = 0;
    if (cy < 0) cy = 0;
    rect_t rc = was;
    if (!(flags & SWP_NOMOVE)) rc = rect_moved(&rc, base->l + x - rc.l, base->t + y - rc.t);
    if (!(flags & SWP_NOSIZE)) { rc.r = rc.l + cx; rc.b = rc.t + cy; }
    if (rc.l == was.l && rc.t == was.t) flags |= SWP_NOMOVE;
    if (rc.r - rc.l == was.r - was.l && rc.b - rc.t == was.b - was.t) flags |= SWP_NOSIZE;

    caret_off();
    window_visible(w, true, &old);
    if (!(flags & SWP_NOZORDER)) { unlink_window(w); link_window(w, after); }
    if (flags & SWP_SHOWWINDOW) w->style |= WS_VISIBLE;
    if (flags & SWP_HIDEWINDOW) w->style &= ~(u32)WS_VISIBLE;
    move_tree(w, rc.l - was.l, rc.t - was.t);
    w->rc = rc;
    w->client = client_of(w->style, w->ex, &rc);
    layout++;
    window_visible(w, true, &new);

    bool moved = !(flags & SWP_NOMOVE), sized = !(flags & SWP_NOSIZE) || flags & SWP_FRAMECHANGED, now = w->style & WS_VISIBLE;
    if (redraw) {
        region_combine(&part, &old, &new, RGN_DIFF);            /* what was under it */
        damage(desktop, &part);
        /* What it shows stays, or moves along; of another size it gets a new frame */
        bool nothing = flags & SWP_NOCOPYBITS || (sized && (w->cls->style & (CS_HREDRAW | CS_VREDRAW) || w->client.l - rc.l != was_client.l - was.l || w->client.t - rc.t != was_client.t - was.t));
        if (!nothing) {
            region_copy(&kept, &old);
            if (sized) region_rect(&kept, &was_client, RGN_AND);
            region_move(&kept, rc.l - was.l, rc.t - was.t);
            region_combine(&kept, &kept, &new, RGN_AND);
            if (sized) region_rect(&kept, &w->client, RGN_AND);
            if (moved) gdi_screen_move(&kept, rc.l - was.l, rc.t - was.t);
        }
        region_combine(&part, &new, &kept, RGN_DIFF);
        damage(w, &part);
        if (sized) frame_again(w);
    }
    if (!now) region_set(&w->update, &(rect_t){ 0 });
    region_free(&old);
    region_free(&new);
    region_free(&part);
    region_free(&kept);
    caret_on();

    if (!(flags & (SWP_NOZORDER | SWP_NOOWNERZORDER)) && after == HWND_TOP) {   /* what it owns stays above it */
        u32 owned[16], n = 0;
        for (window_t *o = desktop->child; o && n < 16; o = o->next) if (o->owner == w && o->style & WS_VISIBLE) owned[n++] = o->h;
        while (n--) set_pos(owned[n], HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    if (shown == now && flags & SWP_NOMOVE && flags & SWP_NOSIZE && flags & SWP_NOZORDER && !(flags & SWP_FRAMECHANGED)) return true;
    WINDOWPOS p = { h, after, rc.l - base->l, rc.t - base->t, rc.r - rc.l, rc.b - rc.t, flags };
    gwe_send(h, WM_WINDOWPOSCHANGED, 0, (u32)(uintptr_t)&p);
    return true;
}
/* It is not there any more, or not to be seen: another one gets the input */
static void activate_other(window_t *gone) {
    window_t *w = gone->owner && gone->owner->style & WS_VISIBLE && !(gone->owner->style & WS_DISABLED) ? gone->owner : desktop->child;
    while (w && (w == gone || !w->thread || !(w->style & WS_VISIBLE) || w->style & WS_DISABLED)) w = w->next;
    window_activate(w ? w->h : 0, 1);
}
u32 ce_SetWindowPos(u32 h, u32 after, int32_t x, int32_t y, int32_t cx, int32_t cy, u32 flags) {
    window_t *w = window_of(h);
    if (!w || w == desktop) return 0;
    bool top = w->parent == desktop, was_active = w == active;
    if (flags & SWP_HIDEWINDOW) flags |= SWP_NOACTIVATE;
    if (!set_pos(h, after, x, y, cx, cy, flags)) return 0;
    if (flags & SWP_HIDEWINDOW && was_active && (w = window_of(h))) activate_other(w);
    if (!(flags & (SWP_NOACTIVATE | SWP_NOZORDER)) && top && (w = window_of(h)) && w->style & WS_VISIBLE) window_activate(h, 1);
    return 1;
}
u32 ce_MoveWindow(u32 h, int32_t x, int32_t y, int32_t w, int32_t cy, u32 repaint) { return ce_SetWindowPos(h, 0, x, y, w, cy, SWP_NOZORDER | SWP_NOACTIVATE | (repaint ? 0 : SWP_NOREDRAW)); }
u32 ce_BeginDeferWindowPos(int32_t n) { return n < 0 ? 0 : 1; } /* each one moves at once */
u32 ce_DeferWindowPos(u32 all, u32 h, u32 after, int32_t x, int32_t y, int32_t cx, int32_t cy, u32 flags) { return ce_SetWindowPos(h, after, x, y, cx, cy, flags) ? all : 0; }
u32 ce_EndDeferWindowPos(u32 all) { return all != 0; }
u32 ce_BringWindowToTop(u32 h) { return ce_SetWindowPos(h, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); }

/* ---- activation and focus ---- */

void window_activate(u32 h, u32 how) {
    window_t *w = h ? window_of(h) : NULL, *old = active;
    if ((h && !w) || w == desktop) return;
    if (w) w = window_root(w);
    if (w == old) return;
    if (w && (w->dying || !w->thread || w->style & WS_DISABLED)) return;
    h = w ? w->h : 0;
    u32 was = old ? old->h : 0;
    active = w;
    if (old) { frame_again(old); gwe_send(was, WM_ACTIVATE, 0, h); }
    w = h ? window_of(h) : NULL;
    if (active != w) return;                    /* the program has other plans */
    if (!w) { shell_again(); ce_SetFocus(0); return; }
    set_pos(h, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (!window_of(h)) return;
    shell_again();
    if (!(w = window_of(h))) return;
    frame_again(w);
    gwe_send(h, WM_ACTIVATE, how, window_of(was) ? was : 0);
    if (h && (w = window_of(h)) && active == w && (!focus || !window_inside(focus, w))) ce_SetFocus(h);
}
u32 ce_SetFocus(u32 h) {
    window_t *w = h ? window_of(h) : NULL, *old = focus;
    u32 was = old ? old->h : 0;
    if ((h && !w) || w == desktop) return 0;
    if (w == old) return was;
    if (w) {
        for (window_t *k = w; k != desktop; k = k->parent) if (k->style & WS_DISABLED || k->dying) return 0;
        window_t *top = window_root(w);
        if (top != active) {
            window_activate(top->h, 1);
            if (!(w = window_of(h)) || active != window_root(w)) return 0;
            if (focus == w) return was;
            old = focus;
        }
    }
    focus = w;
    if (old) gwe_send(old->h, WM_KILLFOCUS, h, 0);
    if (h && window_of(h) && focus == window_of(h)) gwe_send(h, WM_SETFOCUS, was, 0);
    if (h && (w = window_of(h)) && focus == w) dialog_focus(w);
    return was;
}
u32 ce_GetFocus(void) { return focus ? focus->h : 0; }
u32 ce_GetActiveWindow(void) { return active && active->thread == ce_thread_self() ? active->h : 0; }
u32 ce_GetForegroundWindow(void) { return active ? active->h : 0; }
u32 ce_SetActiveWindow(u32 h) { u32 was = ce_GetActiveWindow(); window_activate(h, 1); return was; }
u32 ce_SetForegroundWindow(u32 h) { if (!window_of(h)) return 0; window_activate(h & ~1u ? h : 0, 1); return 1; }
u32 ce_SetCapture(u32 h) {
    window_t *w = window_of(h), *old = capture;
    if (!w) return 0;
    u32 was = old ? old->h : 0;
    capture = w;
    if (old && old != w) gwe_send(was, 0x215, 0, h);            /* WM_CAPTURECHANGED */
    return was;
}
u32 ce_ReleaseCapture(void) {
    window_t *old = capture;
    capture = NULL;
    if (old) gwe_send(old->h, 0x215, 0, 0);
    return 1;
}
u32 ce_GetCapture(void) { return capture ? capture->h : 0; }
u32 ce_EnableWindow(u32 h, u32 on) {
    window_t *w = window_of(h);
    if (!w) return 0;
    u32 was = w->style & WS_DISABLED ? 1 : 0;
    if (was == !on) return was;
    w->style ^= WS_DISABLED;
    if (!on && focus && window_inside(focus, w)) ce_SetFocus(0);
    if (!on && capture && window_inside(capture, w)) ce_ReleaseCapture();
    gwe_send(h, WM_ENABLE, on != 0, 0);
    return was;
}

/* ---- to make, show and destroy ---- */

static void work_area(rect_t *r) { *r = gdi_screen_rect; r->t = shell_top(); }

u32 ce_ShowWindow(u32 h, u32 how) {
    enum { HIDE, SHOWNORMAL, SHOWNOACTIVATE = 4, SHOW, MINIMIZE, SHOWNA = 8, RESTORE, SHOWMAXIMIZED = 11, MAXIMIZE };
    window_t *w = window_of(h);
    if (!w || w == desktop) return 0;
    u32 was = w->style & WS_VISIBLE ? 1 : 0;
    if (how == HIDE || how == MINIMIZE) {
        if (!was) return 0;
        gwe_send(h, WM_SHOWWINDOW, 0, 0);
        if (!(w = window_of(h))) return was;
        if (capture && window_inside(capture, w)) ce_ReleaseCapture();
        ce_SetWindowPos(h, 0, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if ((w = window_of(h)) && focus && window_inside(focus, w)) ce_SetFocus(w->parent != desktop ? w->parent->h : 0);
        return was;
    }
    if (how == MAXIMIZE || how == SHOWMAXIMIZED) {
        rect_t r;
        work_area(&r);
        w->style |= WS_MAXIMIZE;
        if (!was) gwe_send(h, WM_SHOWWINDOW, 1, 0);
        ce_SetWindowPos(h, 0, r.l, r.t, r.r - r.l, r.b - r.t, SWP_SHOWWINDOW | SWP_NOZORDER | SWP_NOACTIVATE);
    } else if (!was) {
        gwe_send(h, WM_SHOWWINDOW, 1, 0);
        ce_SetWindowPos(h, 0, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (how != SHOWNOACTIVATE && how != SHOWNA && (w = window_of(h)) && w->parent == desktop) window_activate(h, 1);
    return was;
}

u32 ce_CreateWindowExW(u32 ex, u32 class, u32 title, u32 style, int32_t x, int32_t y, int32_t cx, int32_t cy, u32 parent, u32 menu, u32 instance, u32 param) {
    if (!gwe_start()) return 0;
    wclass_t *k = *class_place(class);
    if (!k) {
        char name[48] = "?";
        if (class >> 16) ce_to_utf8(name, sizeof name, G(const WCHAR, class));
        plat_debug("[ce] no window class ");
        plat_debug(name);
        plat_debug("\n");
        return fail(ERROR_CANNOT_FIND_WND_CLASS);
    }
    window_t *p = parent ? window_of(parent) : NULL, *owner = NULL;
    if (parent && !p) return 0;
    if (style & WS_CHILD) { if (!p || p == desktop) return fail(ERROR_INVALID_WINDOW_HANDLE); }
    else { owner = p && p != desktop ? window_root(p) : NULL; p = desktop; }

    const int32_t DEFAULT = (int32_t)0x80000000;
    rect_t area;
    if (p == desktop) work_area(&area); else area = (rect_t){ 0, 0, p->client.r - p->client.l, p->client.b - p->client.t };
    if (x == DEFAULT || y == DEFAULT) { x = area.l; y = area.t; }
    if (cx == DEFAULT || cy == DEFAULT) { cx = area.r - x; cy = area.b - y; }
    if (cx < 0) cx = 0;
    if (cy < 0) cy = 0;

    window_t *w = plat_alloc(sizeof *w + k->extra, 8);
    if (!w) return fail(ERROR_NOT_ENOUGH_MEMORY);
    memset(w, 0, sizeof *w + k->extra);
    u32 h = gwe_new(OBJ_WINDOW, w);
    if (!h) { plat_free(w); return 0; }
    w->h = h;
    w->cls = k;
    w->parent = p;
    w->owner = owner;
    w->style = style & ~(u32)WS_VISIBLE;
    w->ex = ex;
    w->id = style & WS_CHILD ? menu : 0;
    w->menu = style & WS_CHILD ? 0 : menu;
    w->instance = instance;
    w->proc = k->proc;
    w->thread = ce_thread_self();
    w->rc = (rect_t){ p->client.l + x, p->client.t + y, p->client.l + x + cx, p->client.t + y + cy };
    w->client = client_of(style, ex, &w->rc);
    if (title >> 16 && *G(const WCHAR, title) != 0xffff) w->text = copied(G(const WCHAR, title));       /* else a resource's number: static_proc() */
    k->windows++;
    link_window(w, style & WS_CHILD ? HWND_BOTTOM : ex & WS_EX_TOPMOST ? (u32)HWND_TOPMOST : HWND_TOP);

    struct { u32 param, instance, menu, parent; int32_t cy, cx, y, x; u32 style, title, class, ex; } c = { param, instance, menu, parent, cy, cx, y, x, style, title, class, ex };
    if (gwe_send(h, WM_CREATE, 0, (u32)(uintptr_t)&c) == ~0u) { ce_DestroyWindow(h); return 0; }
    if (!(w = window_of(h))) return 0;
    gwe_send(h, WM_SIZE, 0, two_words(w->client.r - w->client.l, w->client.b - w->client.t));
    if (!(w = window_of(h))) return 0;
    gwe_send(h, WM_MOVE, 0, two_words(w->client.l - w->parent->client.l, w->client.t - w->parent->client.t));
    if (style & WS_VISIBLE && window_of(h)) ce_ShowWindow(h, ex & 0x8000000 ? 8 : 5);          /* WS_EX_NOACTIVATE */
    return window_of(h) ? h : 0;
}

static void send_destroy(u32 h) {               /* the parent first */
    u32 all[32], n = 0;
    gwe_send(h, WM_DESTROY, 0, 0);
    window_t *w = window_of(h);
    for (window_t *c = w ? w->child : NULL; c && n < 32; c = c->next) all[n++] = c->h;
    for (u32 i = 0; i < n; i++) if (window_of(all[i])) send_destroy(all[i]);
}
/* w is gone; quiet: its thread is, too, and is not called any more */
static void free_window(window_t *w, bool quiet) {
    u32 h = w->h;
    while (w->child) free_window(w->child, quiet);
    if (!quiet) gwe_send(h, WM_NCDESTROY, 0, 0);
    message_window_gone(h);
    if (focus == w) focus = NULL;
    if (capture == w) capture = NULL;
    if (active == w) active = NULL;
    caret_window_gone(h);
    if (w->own) { w->own->wnd = NULL; gdi_dc_free(w->own); }
    if (w->bars) plat_free(w->bars);
    while (w->props) { struct prop *k = w->props; w->props = k->next; plat_free(k); }
    gdi_window_gone(w);
    for (window_t *o = desktop->child; o; o = o->next) if (o->owner == w) o->owner = NULL;
    unlink_window(w);
    layout++;
    region_free(&w->update);
    w->cls->windows--;
    gwe_drop(h);
    if (w->text) plat_free(w->text);
    plat_free(w);
}
static void hide_now(window_t *w) {             /* with no word to it */
    region_t g = { 0 };
    caret_off();
    window_visible(w, true, &g);
    w->style &= ~(u32)WS_VISIBLE;
    layout++;
    damage(desktop, &g);
    region_free(&g);
    caret_on();
}
u32 ce_DestroyWindow(u32 h) {
    window_t *w = window_of(h);
    if (!w || w == desktop || w->dying) return 0;
    if (w->thread != ce_thread_self()) return fail(5);          /* ERROR_ACCESS_DENIED */
    for (window_t *o; w;) {                     /* what it owns goes first */
        for (o = desktop->child; o && (o->owner != w || o->dying); o = o->next) { }
        if (!o) break;
        u32 owned = o->h;
        if (!ce_DestroyWindow(owned)) { if ((o = window_of(owned))) o->owner = NULL; }
        w = window_of(h);
    }
    if (!w || w->dying) return 1;
    if (w->style & WS_VISIBLE) {
        hide_now(w);
        if (active == w) activate_other(w);
        if (!(w = window_of(h))) return 1;
    } else if (active == w) { activate_other(w); if (!(w = window_of(h))) return 1; }
    w->dying = true;
    if (focus && window_inside(focus, w)) ce_SetFocus(w->parent != desktop ? w->parent->h : 0);
    if (window_of(h)) send_destroy(h);
    if ((w = window_of(h))) free_window(w, false);
    return 1;
}
void windows_thread_ends(u32 thread) {
    for (bool again = desktop != NULL; again;) {
        again = false;
        for (window_t *w = desktop->child; w && !again; w = w->next) {
            window_t *x = w;
            while (x && x->thread != thread) {  /* below it, in order */
                if (x->child) { x = x->child; continue; }
                while (x != w && !x->next) x = x->parent;
                x = x == w ? NULL : x->next;
            }
            if (!x) continue;
            if (x->style & WS_VISIBLE) hide_now(x);
            free_window(x, true);
            again = true;
        }
    }
}

/* ---- painting ---- */

static window_t *next_in_order(window_t *w) {
    if (w->child) return w->child;
    while (w != desktop && !w->next) w = w->parent;
    return w == desktop ? NULL : w->next;
}
bool window_needs_paint(u32 thread) {
    for (window_t *w = desktop; w; w = next_in_order(w)) if (w->thread == thread && (w->frame || w->update.n)) return true;
    return false;
}
window_t *window_to_paint(u32 thread) {
    for (window_t *w = desktop; w;) {
        if (w->thread != thread || !w->frame) { w = next_in_order(w); continue; }
        w->frame = false;
        if (window_shown(w)) gwe_send(w->h, WM_NCPAINT, 1, 0);
        w = desktop;                            /* nothing is sure after that */
    }
    for (window_t *w = desktop; w; w = next_in_order(w)) if (w->thread == thread && w->update.n && window_shown(w)) return w;
    return NULL;
}

typedef paint_t PAINTSTRUCT;                    /* restore: the caret was taken away */
u32 ce_BeginPaint(u32 h, u32 ps) {
    window_t *w = window_of(h);
    PAINTSTRUCT *p = G(PAINTSTRUCT, ps);
    if (!w) return 0;
    if (w->frame) { w->frame = false; gwe_send(h, WM_NCPAINT, 1, 0); if (!(w = window_of(h))) return 0; }
    dc_t *d = w->own ? w->own : gdi_dc_new(w, false);
    if (!d) return 0;
    bool caret = caret_in(w);
    if (caret) caret_off();
    gdi_dc(d->h);                               /* where it is; then only what is to be painted */
    gdi_paint_begins(d, &w->update);
    region_set(&w->update, &(rect_t){ 0 });
    bool erase = w->erase;
    u32 hdc = d->h;
    rect_t box = d->visible.n ? rect_moved(&d->visible.box, -d->ox, -d->oy) : (rect_t){ 0 };
    w->erase = false;
    memset(p, 0, sizeof *p);
    p->hdc = hdc;
    p->rc = box;
    p->restore = caret;
    if (erase) p->erase = !gwe_send(h, WM_ERASEBKGND, hdc, 0);
    return gwe_get(hdc, OBJ_DC) ? hdc : 0;
}
u32 ce_EndPaint(u32 h, u32 ps) {
    dc_t *d = gwe_get(G(PAINTSTRUCT, ps)->hdc, OBJ_DC);
    (void)h;
    if (G(PAINTSTRUCT, ps)->restore) { G(PAINTSTRUCT, ps)->restore = 0; caret_on(); }
    if (!d) return 1;
    if (d->wnd && d->wnd->own == d) { d->painting = false; d->seen = layout - 1; }
    else gdi_dc_free(d);
    return 1;
}

static void invalidate(window_t *w, const region_t *g, bool erase) {            /* g: on the screen */
    region_t v = { 0 };
    if (!window_shown(w)) return;
    window_visible(w, false, &v);
    if (g) region_combine(&v, &v, g, RGN_AND);
    region_combine(&w->update, &w->update, &v, RGN_OR);
    region_free(&v);
    if (!w->update.n) return;
    w->erase |= erase;
    message_wake(w->thread);
}
/* The program's rectangle or region in w; both 0: all of it */
static void asked(const window_t *w, u32 rect, u32 rgn, region_t *g) {
    hrgn_t *r = rgn ? gwe_get(rgn, OBJ_REGION) : NULL;
    if (r) region_copy(g, &r->g);
    else region_set(g, rect ? G(rect_t, rect) : &(rect_t){ 0, 0, 0x7fff, 0x7fff });
    region_move(g, w->client.l, w->client.t);
}
static u32 paint_now(u32 h, bool children) {
    window_t *w = window_of(h);
    if (!w) return 0;
    if (w->frame && window_shown(w)) { w->frame = false; gwe_send(h, WM_NCPAINT, 1, 0); }
    if ((w = window_of(h)) && w->update.n && window_shown(w)) gwe_send(h, WM_PAINT, 0, 0);
    u32 all[64], n = 0;
    if (children && (w = window_of(h))) for (window_t *c = w->child; c && n < 64; c = c->next) all[n++] = c->h;
    for (u32 i = 0; i < n; i++) if (window_of(all[i])) paint_now(all[i], true);
    return 1;
}
u32 ce_RedrawWindow(u32 h, u32 rect, u32 rgn, u32 flags) {
    enum { INVALIDATE = 1, ERASE = 4, VALIDATE = 8, NOCHILDREN = 0x40, ALLCHILDREN = 0x80, UPDATENOW = 0x100, ERASENOW = 0x200, FRAME = 0x400 };
    window_t *w = h ? window_of(h) : desktop;
    region_t g = { 0 };
    if (!w) return 0;
    asked(w, rect, rgn, &g);
    if (flags & INVALIDATE) {
        if (w == desktop) damage(desktop, &g);
        else if (flags & ALLCHILDREN) for (window_t *k = w; k && window_inside(k, w); k = next_in_order(k)) invalidate(k, &g, flags & ERASE);
        else invalidate(w, &g, flags & ERASE);
        if (flags & FRAME) frame_again(w);
    } else if (flags & VALIDATE) region_combine(&w->update, &w->update, &g, RGN_DIFF);
    region_free(&g);
    if (flags & (UPDATENOW | ERASENOW) && w != desktop) paint_now(h, !(flags & NOCHILDREN));
    return 1;
}
u32 ce_InvalidateRect(u32 h, u32 rect, u32 erase) { return ce_RedrawWindow(h, rect, 0, 1 | (erase ? 4 : 0)); }
u32 ce_InvalidateRgn(u32 h, u32 rgn, u32 erase) { return ce_RedrawWindow(h, 0, rgn, 1 | (erase ? 4 : 0)); }
u32 ce_ValidateRect(u32 h, u32 rect) { return ce_RedrawWindow(h, rect, 0, 8); }
u32 ce_ValidateRgn(u32 h, u32 rgn) { return ce_RedrawWindow(h, 0, rgn, 8); }
u32 ce_UpdateWindow(u32 h) { return paint_now(h, true); }
u32 ce_GetUpdateRect(u32 h, u32 rect, u32 erase) {
    window_t *w = window_of(h);
    if (!w) return 0;
    if (rect) *G(rect_t, rect) = w->update.n ? rect_moved(&w->update.box, -w->client.l, -w->client.t) : (rect_t){ 0 };
    (void)erase;
    return w->update.n != 0;
}
u32 ce_GetUpdateRgn(u32 h, u32 rgn, u32 erase) {
    window_t *w = window_of(h);
    hrgn_t *g = gwe_get(rgn, OBJ_REGION);
    (void)erase;
    if (!w || !g) return 0;
    region_copy(&g->g, &w->update);
    region_move(&g->g, -w->client.l, -w->client.t);
    return region_kind(&g->g);
}

/* ---- questions ---- */

static bool rect_out(u32 to, const rect_t *r) { if (to) *G(rect_t, to) = *r; return to; }
u32 ce_GetWindowRect(u32 h, u32 to) { window_t *w = window_of(h); return w && rect_out(to, &w->rc); }
u32 ce_GetClientRect(u32 h, u32 to) { window_t *w = window_of(h); return w && rect_out(to, &(rect_t){ 0, 0, w->client.r - w->client.l, w->client.b - w->client.t }); }
u32 ce_MapWindowPoints(u32 from, u32 to, u32 points, u32 n) {
    window_t *a = from ? window_of(from) : desktop, *b = to ? window_of(to) : desktop;
    point_t *p = G(point_t, points);
    if (!a || !b) return 0;
    int32_t dx = a->client.l - b->client.l, dy = a->client.t - b->client.t;
    for (u32 i = 0; i < n; i++) { p[i].x += dx; p[i].y += dy; }
    return two_words(dx, dy);
}
u32 ce_ClientToScreen(u32 h, u32 p) { window_t *w = window_of(h); if (w) ce_MapWindowPoints(h, 0, p, 1); return w != NULL; }
u32 ce_ScreenToClient(u32 h, u32 p) { window_t *w = window_of(h); if (w) ce_MapWindowPoints(0, h, p, 1); return w != NULL; }
u32 ce_WindowFromPoint(int32_t x, int32_t y) { window_t *w = desktop ? window_at(x, y) : NULL; return w ? w->h : 0; }
u32 ce_ChildWindowFromPoint(u32 h, int32_t x, int32_t y) {
    window_t *w = window_of(h);
    if (!w) return 0;
    x += w->client.l;
    y += w->client.t;
    if (!rect_has(&w->client, x, y)) return 0;
    for (window_t *c = w->child; c; c = c->next) if (rect_has(&c->rc, x, y)) return c->h;
    return h;
}
static u32 handle(const window_t *w) { return w ? w->h : 0; }
u32 ce_IsWindow(u32 h) { return gwe_get(h, OBJ_WINDOW) != NULL; }
u32 ce_IsWindowVisible(u32 h) { window_t *w = window_of(h); return w && window_shown(w); }
u32 ce_IsWindowEnabled(u32 h) { window_t *w = window_of(h); return w && !(w->style & WS_DISABLED); }
u32 ce_IsChild(u32 parent, u32 h) { window_t *w = window_of(h), *p = window_of(parent); return w && p && w != p && window_inside(w, p); }
u32 ce_GetDesktopWindow(void) { return gwe_start() ? desktop->h : 0; }
u32 ce_GetParent(u32 h) { window_t *w = window_of(h); return !w ? 0 : w->style & WS_CHILD ? handle(w->parent) : handle(w->owner); }
u32 ce_GetWindow(u32 h, u32 which) {
    window_t *w = window_of(h), *k;
    if (!w || (w == desktop && which != 5)) return 0;
    switch (which) {
    case 0: return handle(w->parent->child);                    /* GW_HWNDFIRST, LAST, NEXT, PREV, OWNER, CHILD */
    case 1: for (k = w; k->next; k = k->next) { } return handle(k);
    case 2: return handle(w->next);
    case 3: if ((k = w->parent->child) == w) return 0; while (k->next != w) k = k->next; return handle(k);
    case 4: return handle(w->owner);
    case 5: return handle(w->child);
    default: return fail(ERROR_INVALID_PARAMETER);
    }
}
u32 ce_SetParent(u32 h, u32 parent) {
    window_t *w = window_of(h), *p = parent ? window_of(parent) : desktop;
    if (!w || !p || w == desktop || window_inside(p, w)) return 0;
    window_t *old = w->parent;
    bool shown = w->style & WS_VISIBLE;
    if (shown) hide_now(w);
    unlink_window(w);
    move_tree(w, p->client.l - old->client.l, p->client.t - old->client.t);
    w->parent = p;
    link_window(w, HWND_TOP);
    layout++;
    if (shown) set_pos(h, 0, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    return handle(old);
}
u32 ce_FindWindowW(u32 class, u32 title) {
    if (!desktop) return 0;
    wclass_t *k = class ? *class_place(class) : NULL;
    if (class && !k) return 0;
    for (window_t *w = desktop->child; w; w = w->next)
        if ((!k || w->cls == k) && (!title || !ce_wide_compare(w->text ? w->text : u"", G(const WCHAR, title), ~0u))) return w->h;
    return 0;
}
u32 ce_EnumWindows(u32 fn, u32 arg) {
    u32 all[64], n = 0;
    for (window_t *w = desktop ? desktop->child : NULL; w && n < 64; w = w->next) all[n++] = w->h;
    for (u32 i = 0; i < n; i++) if (window_of(all[i]) && !(u32)xlat_call(all[i], arg, 0, 0, fn)) return 0;
    return 1;
}
u32 ce_GetWindowThreadProcessId(u32 h, u32 process) {
    window_t *w = window_of(h);
    if (process) *G(u32, process) = 0x42;       /* GetCurrentProcess(): there is one */
    return w ? w->thread : 0;
}
u32 ce_GetDlgItem(u32 h, u32 id) {
    window_t *w = window_of(h);
    for (window_t *c = w ? w->child : NULL; c; c = c->next) if (c->id == id) return c->h;
    return fail(1421);                          /* ERROR_CONTROL_ID_NOT_FOUND */
}
u32 ce_GetDlgCtrlID(u32 h) { window_t *w = window_of(h); return w ? w->id : 0; }
u32 ce_SendDlgItemMessageW(u32 h, u32 id, u32 message, u32 wparam, u32 lparam) { u32 c = ce_GetDlgItem(h, id); return c ? gwe_send(c, message, wparam, lparam) : 0; }

static u32 *window_word(window_t *w, int32_t i) {
    switch (i) {
    case -4: return &w->proc;                   /* GWL_WNDPROC, HINSTANCE, ID, STYLE, EXSTYLE, USERDATA */
    case -6: return &w->instance;
    case -12: return &w->id;
    case -16: return &w->style;
    case -20: return &w->ex;
    case -21: return &w->user;
    default:
        if (i >= 0 && !(i & 3) && w->cls && (u32)i < w->cls->extra) return &w->extra[i / 4];
        fail(ERROR_INVALID_INDEX);
        return NULL;
    }
}
u32 ce_GetWindowLongW(u32 h, int32_t i) {
    window_t *w = window_of(h);
    if (w && i == -8) return ce_GetParent(h);
    u32 *p = w ? window_word(w, i) : NULL;
    return p ? *p : 0;
}
u32 ce_SetWindowLongW(u32 h, int32_t i, u32 v) {
    window_t *w = window_of(h);
    if (w && i == -8) { u32 old = handle(w->owner); w->owner = v ? window_of(v) : NULL; return old; }
    u32 *p = w ? window_word(w, i) : NULL;
    if (!p) return 0;
    u32 old = *p;
    if (i == -16) v = (v & ~(u32)WS_VISIBLE) | (old & WS_VISIBLE);              /* ShowWindow does that */
    *p = v;
    if (i == -16 || i == -20) {
        struct { u32 was, is; } s = { old, v };
        gwe_send(h, WM_STYLECHANGED, (u32)i, (u32)(uintptr_t)&s);
    }
    return old;
}

/* Properties: a value under a name, or under a number */
static struct prop **prop_place(window_t *w, u32 name) {
    struct prop **p = &w->props;
    while (*p && (name >> 16 ? (*p)->number != 0 || ce_wide_compare((*p)->name, G(const WCHAR, name), ~0u) != 0 : (*p)->number != name)) p = &(*p)->next;
    return p;
}
u32 ce_SetPropW(u32 h, u32 name, u32 data) {
    window_t *w = window_of(h);
    if (!w || !name) return 0;
    struct prop **p = prop_place(w, name), *k = *p;
    if (!k) {
        u32 n = name >> 16 ? (ce_wide_length(G(const WCHAR, name)) + 1) * 2 : 0;
        if (!(k = *p = plat_alloc(sizeof *k + n, 8))) return fail(ERROR_NOT_ENOUGH_MEMORY);
        k->next = NULL;
        k->number = name >> 16 ? 0 : name;
        if (n) memcpy(k->name, G(const WCHAR, name), n);
    }
    k->data = data;
    return 1;
}
u32 ce_GetPropW(u32 h, u32 name) { window_t *w = window_of(h); const struct prop *k = w ? *prop_place(w, name) : NULL; return k ? k->data : 0; }
u32 ce_RemovePropW(u32 h, u32 name) {
    window_t *w = window_of(h);
    struct prop **p = w ? prop_place(w, name) : NULL, *k = p ? *p : NULL;
    if (!k) return 0;
    u32 data = k->data;
    *p = k->next;
    plat_free(k);
    return data;
}
u32 ce_SetAssociatedMenu(u32 h, u32 menu) { window_t *w = window_of(h); if (w) w->menu = menu; return w != NULL; }
u32 ce_GetAssociatedMenu(u32 h) { window_t *w = window_of(h); return w ? w->menu : 0; }
u32 ce_SetWindowTextW(u32 h, u32 s) { return gwe_send(h, WM_SETTEXT, 0, s); }
u32 ce_GetWindowTextW(u32 h, u32 to, u32 cap) { if (cap) G(WCHAR, to)[0] = 0; return gwe_send(h, WM_GETTEXT, cap, to); }
u32 ce_GetWindowTextLengthW(u32 h) { return gwe_send(h, WM_GETTEXTLENGTH, 0, 0); }

/* ---- what a program leaves to the system ---- */

static u32 hit_test(const window_t *w, int32_t x, int32_t y) {
    if (rect_has(&w->client, x, y)) return HTCLIENT;
    if (!rect_has(&w->rc, x, y)) return HTNOWHERE;
    rect_t b = button_of(&w->rc, border(w->style, w->ex)), ok = ok_of(w, &w->rc, border(w->style, w->ex)), in = window_frame_rect(w);
    if (has_button(w) && rect_has(&b, x, y)) return HTCLOSE;
    if (has_ok(w) && rect_has(&ok, x, y)) return HTOK;
    if (rect_has(&in, x, y)) return x >= w->client.r && y >= w->client.b ? HTBORDER : x >= w->client.r ? HTVSCROLL : HTHSCROLL;
    return has_caption(w->style) && y < in.t && y >= in.t - CAPTION && x >= in.l && x < in.r ? HTCAPTION : HTBORDER;
}
/* The caption is held: the window follows until the button is up */
static void drag(u32 h, u32 at) {
    window_t *w = window_of(h);
    int32_t dx = (int16_t)at - w->rc.l, dy = (int16_t)(at >> 16) - w->rc.t;
    msg_t m;
    ce_SetCapture(h);
    while (window_of(h) && capture == window_of(h)) {
        if (!ce_GetMessageW((u32)(uintptr_t)&m, 0, 0, 0)) { ce_PostQuitMessage(m.wparam); break; }
        if (m.message == WM_LBUTTONUP) break;
        if (m.message == WM_MOUSEMOVE && m.hwnd == h) ce_SetWindowPos(h, 0, m.pt.x - dx, m.pt.y - dy, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        else ce_DispatchMessageW((u32)(uintptr_t)&m);
    }
    ce_ReleaseCapture();
}
static bool alt_alone;                          /* it is down, and no other key has been */
static u32 colors(u32 hdc, u32 text, u32 back) { ce_SetTextColor(hdc, ce_GetSysColor(text)); ce_SetBkColor(hdc, ce_GetSysColor(back)); return ce_GetSysColorBrush(back); }
u32 ce_DefWindowProcW(u32 h, u32 message, u32 wparam, u32 lparam) {
    window_t *w = window_of(h);
    if (!w) return 0;
    switch (message) {
    case WM_NCHITTEST: return hit_test(w, (int16_t)lparam, (int16_t)(lparam >> 16));
    case WM_NCPAINT: draw_frame(w); return 0;
    case WM_NCLBUTTONDOWN: case WM_NCLBUTTONDOWN + 2:           /* also a double click */
        if (wparam == HTCAPTION) drag(h, lparam);
        else if (wparam == HTHSCROLL || wparam == HTVSCROLL) scroll_track(h, wparam == HTVSCROLL, (int16_t)lparam, (int16_t)(lparam >> 16));
        return 0;
    case WM_NCLBUTTONUP:
        if (wparam == HTCLOSE) gwe_post(h, WM_CLOSE, 0, 0);
        else if (wparam == HTOK) gwe_post(h, WM_COMMAND, 1, 0); /* IDOK */
        return 0;
    case WM_ERASEBKGND: {
        dc_t *d = gdi_dc(wparam);
        brush_t *b = w->cls->background ? gdi_brush(w->cls->background) : NULL;
        if (!d || !b) return 0;
        gdi_fill_brush(d, &(rect_t){ 0, 0, w->client.r - w->client.l, w->client.b - w->client.t }, b, 0xf0);
        return 1;
    }
    case WM_PAINT: {
        PAINTSTRUCT p;
        ce_BeginPaint(h, (u32)(uintptr_t)&p);
        ce_EndPaint(h, (u32)(uintptr_t)&p);
        return 0;
    }
    case WM_CLOSE: ce_DestroyWindow(h); return 0;
    case WM_ACTIVATE: if (wparam & 0xffff) ce_SetFocus(h); return 0;
    case WM_SETTEXT: {
        WCHAR *t = lparam ? copied(G(const WCHAR, lparam)) : NULL;
        if (lparam && !t) return fail(ERROR_NOT_ENOUGH_MEMORY);
        if (w->text) plat_free(w->text);
        w->text = t;
        if (has_caption(w->style)) frame_again(w);
        if (w->parent == desktop) shell_again();
        return 1;
    }
    case WM_GETTEXT: return copy_text(lparam, wparam, w->text);
    case WM_GETTEXTLENGTH: return w->text ? ce_wide_length(w->text) : 0;
    case WM_WINDOWPOSCHANGED: {
        const WINDOWPOS *p = G(const WINDOWPOS, lparam);
        u32 flags = p->flags;
        if (!(flags & SWP_NOMOVE)) gwe_send(h, WM_MOVE, 0, two_words(w->client.l - w->parent->client.l, w->client.t - w->parent->client.t));
        if (!(flags & SWP_NOSIZE) && (w = window_of(h))) gwe_send(h, WM_SIZE, w->style & WS_MAXIMIZE ? 2 : 0, two_words(w->client.r - w->client.l, w->client.b - w->client.t));
        return 0;
    }
    case WM_SETCURSOR:
        if (w->style & WS_CHILD && w->parent != desktop && gwe_send(w->parent->h, message, wparam, lparam)) return 1;
        if ((lparam & 0xffff) != HTCLIENT) { ce_SetCursor(ce_LoadCursorW(0, 32512)); return 0; }        /* IDC_ARROW */
        if ((w = window_of(h)) && wparam == h) ce_SetCursor(w->cls->cursor ? w->cls->cursor : ce_LoadCursorW(0, 32512));
        return 0;
    case WM_KEYDOWN: if (wparam == VK_F10) toolbar_key(window_root(w), 0); return 0;
    case WM_SYSKEYDOWN: alt_alone = wparam == VK_MENU; if (wparam == VK_F4) gwe_post(window_root(w)->h, WM_CLOSE, 0, 0); return 0;
    case WM_KEYUP: case WM_SYSKEYUP: if (alt_alone && wparam == VK_MENU) { alt_alone = false; toolbar_key(window_root(w), 0); } return 0;         /* into the bar of menus */
    case WM_SYSCHAR: alt_alone = false; return toolbar_key(window_root(w), wparam);
    case WM_MOUSEWHEEL: return w->style & WS_CHILD ? gwe_send(w->parent->h, message, wparam, lparam) : 0;
    case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: return colors(wparam, COLOR_WINDOWTEXT, COLOR_WINDOW);
    case WM_CTLCOLOREDIT - 1: case WM_CTLCOLORBTN: case WM_CTLCOLORDLG: case WM_CTLCOLORSCROLLBAR: case WM_CTLCOLORSTATIC: return colors(wparam, COLOR_BTNTEXT, COLOR_BTNFACE);
    default: return 0;
    }
}

/* ---- the system's measures ---- */

u32 ce_GetSystemMetrics(u32 i) {
    int32_t w, h;
    plat_screen_size(&w, &h);
    switch (i) {
    case 0: return (u32)w;                      /* SM_CXSCREEN, CYSCREEN */
    case 1: return (u32)h;
    case 2: case 3: case 20: case 21: return 13;                /* the scroll bars */
    case 4: return CAPTION;
    case 5: case 6: return 1;                   /* a border */
    case 7: case 8: case 32: case 33: return 3; /* a dialog's frame */
    case 9: case 10: return 13;                 /* thumbs */
    case 11: case 12: case 13: case 14: return 32;              /* an icon, a cursor */
    case 15: return 20;                         /* SM_CYMENU */
    case 16: case 61: return (u32)w;            /* SM_CXFULLSCREEN, CXMAXIMIZED */
    case 17: return (u32)(h - shell_top() - CAPTION);
    case 62: return (u32)(h - shell_top());
    case 19: case 75: return 1;                 /* SM_MOUSEPRESENT, MOUSEWHEELPRESENT */
    case 36: case 37: return 4;                 /* a double click */
    case 38: case 39: return 75;
    case 43: return 3;                          /* SM_CMOUSEBUTTONS */
    case 45: case 46: return 2;                 /* an edge */
    case 49: case 50: return 16;                /* a small icon */
    case 80: return 1;                          /* SM_CMONITORS */
    case 78: return (u32)w;
    case 79: return (u32)h;
    default: return 0;
    }
}
u32 ce_SipGetInfo(u32 to);
u32 ce_SystemParametersInfoW(u32 what, u32 n, u32 p, u32 flags) {
    enum { SPI_GETWHEELSCROLLLINES = 104, SPI_GETWORKAREA = 48, SPI_SETSIPINFO = 224, SPI_GETSIPINFO, SPI_GETPLATFORMTYPE = 257, SPI_GETOEMINFO = 258 };
    (void)flags;
    switch (what) {
    case SPI_GETWORKAREA: { int32_t w, h; plat_screen_size(&w, &h); return rect_out(p, &(rect_t){ 0, shell_top(), w, h }); }
    case SPI_GETSIPINFO: return ce_SipGetInfo(p);
    case SPI_SETSIPINFO: return 1;
    case SPI_GETPLATFORMTYPE: copy_text(p, n, u"PocketPC"); return 1;           /* not a smartphone, and not a plain CE device */
    case SPI_GETOEMINFO: copy_text(p, n, u"pico-pxa"); return 1;
    case SPI_GETWHEELSCROLLLINES: *G(u32, p) = 3; return 1;
    default: return fail(ERROR_INVALID_PARAMETER);
    }
}

/* ---- rectangles ---- */

u32 ce_SetRect(u32 r, int32_t l, int32_t t, int32_t right, int32_t b) { return rect_out(r, &(rect_t){ l, t, right, b }); }
u32 ce_SetRectEmpty(u32 r) { return rect_out(r, &(rect_t){ 0 }); }
u32 ce_CopyRect(u32 to, u32 from) { return from && rect_out(to, G(rect_t, from)); }
u32 ce_InflateRect(u32 p, int32_t x, int32_t y) { rect_t *r = G(rect_t, p); return rect_out(p, &(rect_t){ r->l - x, r->t - y, r->r + x, r->b + y }); }
u32 ce_OffsetRect(u32 p, int32_t x, int32_t y) { rect_t r = rect_moved(G(rect_t, p), x, y); return rect_out(p, &r); }
u32 ce_IntersectRect(u32 to, u32 a, u32 b) { rect_t r; bool any = !rect_empty(G(rect_t, a)) && !rect_empty(G(rect_t, b)) && rect_and(&r, G(rect_t, a), G(rect_t, b)); if (!any) r = (rect_t){ 0 }; rect_out(to, &r); return any; }
u32 ce_UnionRect(u32 to, u32 a, u32 b) { rect_t r; rect_or(&r, G(rect_t, a), G(rect_t, b)); rect_out(to, &r); return !rect_empty(&r); }
u32 ce_SubtractRect(u32 to, u32 a, u32 b) {
    rect_t r = *G(rect_t, a), x;
    if (rect_and(&x, &r, G(rect_t, b))) {
        if (x.l == r.l && x.r == r.r) { if (x.t == r.t) r.t = x.b; else if (x.b == r.b) r.b = x.t; }
        else if (x.t == r.t && x.b == r.b) { if (x.l == r.l) r.l = x.r; else if (x.r == r.r) r.r = x.l; }
    }
    rect_out(to, &r);
    return !rect_empty(&r);
}
u32 ce_EqualRect(u32 a, u32 b) { return !memcmp(G(rect_t, a), G(rect_t, b), sizeof(rect_t)); }
u32 ce_IsRectEmpty(u32 r) { return rect_empty(G(rect_t, r)); }
u32 ce_PtInRect(u32 r, int32_t x, int32_t y) { return rect_has(G(rect_t, r), x, y); }

/* ---- the start and the end ---- */

static int started;                             /* -1: it did not work */
static void windows_init(void) {
    desktop = plat_alloc(sizeof *desktop, 8);
    if (!desktop) return;
    memset(desktop, 0, sizeof *desktop);
    desktop->h = gwe_new(OBJ_WINDOW, desktop);
    desktop->rc = desktop->client = gdi_screen_rect;
    desktop->style = WS_VISIBLE;
    region_t all = { 0 };
    region_set(&all, &gdi_screen_rect);
    damage(desktop, &all);
    region_free(&all);
}
bool gwe_start(void) {
    if (started) return started > 0;
    started = 1;                                /* gdi_init() makes objects already */
    gdi_init();
    if (gdi_screen.bits) windows_init();
    if (!desktop) { started = -1; plat_debug("[ce] no memory for the screen\n"); return false; }
    messages_init();
    gwe_cursor(1);
    controls_start();
    shell_start();
    return true;
}
void gwe_thread_ends(u32 thread) {
    if (desktop) windows_thread_ends(thread);
    messages_thread_ends(thread);
}
void gwe_end(void) {                            /* the memory goes with the program's */
    if (started > 0) gdi_end();
    resources_end();
    shell_icons_end();
    messages_end();
    caret_end();
    clipboard_end();
    menus_end();
    shell_end();
    desktop = active = focus = capture = NULL;
    classes = NULL;
    last_atom = layout = 0;
    started = 0;
}
