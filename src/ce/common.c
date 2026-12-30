/*
 * pico-pxa: commctrl.dll: its classes, what they share, and the small ones: status bar, progress
 * bar, up-down control, trackbar.
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>

#include "common.h"

typedef uint32_t u32;

/* ---- the classes ---- */

/* What the program does not see: ce_missing_imports would name a function, these are only pictures */
static u32 other_proc(u32 h, u32 message, u32 wparam, u32 lparam) { return common_proc(h, message, wparam, lparam); }
void common_start(void) {
    enum { REDRAW = CS_HREDRAW | CS_VREDRAW };
    control_class(u"ToolbarWindow32", CS_DBLCLKS, toolbar_proc, 4);
    control_class(u"menu_worker", CS_DBLCLKS, toolbar_proc, 4);  /* the shell's bar of menus */
    control_class(u"ReBarWindow32", CS_DBLCLKS, rebar_proc, 4);
    control_class(u"msctls_statusbar32", CS_DBLCLKS | REDRAW, status_proc, 4);
    control_class(u"msctls_progress32", REDRAW, progress_proc, 4);
    control_class(u"msctls_updown32", REDRAW, updown_proc, 4);
    control_class(u"msctls_trackbar32", REDRAW, track_proc, 4);
    control_class(u"SysTabControl32", CS_DBLCLKS | REDRAW, tab_proc, 4);
    control_class(u"SysHeader32", CS_DBLCLKS, header_proc, 4);
    control_class(u"SysListView32", CS_DBLCLKS, listview_proc, 4);
    control_class(u"SysTreeView32", CS_DBLCLKS, tree_proc, 4);
    control_class(u"SysDateTimePick32", CS_DBLCLKS | REDRAW, date_proc, 4);
    control_class(u"SysMonthCal32", CS_DBLCLKS | REDRAW, month_proc, 4);
    control_class(u"tooltips_class32", 0, other_proc, 4);       /* there, but never seen */
    control_class(u"SysAnimate32", 0, other_proc, 4);
    /* The shell's, by SHInitExtraControls() */
    control_class(u"SIPPREF", 0, other_proc, 4);
    control_class(u"CAPEDIT", CS_DBLCLKS, edit_proc, 4);
    control_class(u"TTBUTTON", CS_DBLCLKS, button_proc, 12);
    control_class(u"TTSTATIC", CS_DBLCLKS, static_proc, 12);
}
void ce_InitCommonControls(void) { if (gwe_start()) common_start(); }
u32 ce_InitCommonControlsEx(u32 which) { (void)which; ce_InitCommonControls(); return 1; }

/* ---- helpers ---- */

u32 control_tell(u32 h, int32_t code, nmhdr_t *n) {
    nmhdr_t own;
    window_t *w = gwe_get(h, OBJ_WINDOW);
    if (!w) return 0;
    if (!n) n = &own;
    *n = (nmhdr_t){ h, w->id, code };
    window_t *to = w->style & WS_CHILD ? w->parent : w->owner;
    return to && to != desktop ? gwe_send(to->h, WM_NOTIFY, n->id, P(n)) : 0;
}
void control_paint(u32 h, u32 wparam, void (*draw)(u32, u32)) {
    paint_t ps;
    u32 hdc = wparam ? wparam : ce_BeginPaint(h, P(&ps));
    if (hdc && gwe_get(h, OBJ_WINDOW)) draw(h, hdc);
    if (!wparam) ce_EndPaint(h, P(&ps));
}
WCHAR *control_copied(const WCHAR *s) {
    u32 n = (ce_wide_length(s) + 1) * sizeof *s;
    WCHAR *p = plat_alloc(n, 8);
    if (p) memcpy(p, s, n);
    return p;
}
void *control_new(u32 h, u32 bytes) {
    window_t *w = window_of(h);
    void *p = w ? plat_alloc(bytes, 8) : NULL;
    if (!p) return NULL;
    memset(p, 0, bytes);
    w->extra[0] = P(p);
    return p;
}
void control_free(u32 h) { void *p = control_data(h); if (p) { window_of(h)->extra[0] = 0; plat_free(p); } }
void *control_grown(void *list, u32 n, u32 *room, u32 bytes) {
    if (n < *room) return list;
    u32 more = *room ? *room * 2 : 8;
    void *p = plat_alloc(more * bytes, 8);
    if (!p) return NULL;
    if (list) { memcpy(p, list, n * bytes); plat_free(list); }
    *room = more;
    return p;
}
int32_t control_width(u32 hdc, const WCHAR *s) {
    rect_t r = { 0 };
    if (s && *s) ce_DrawTextW(hdc, P(s), ~0u, P(&r), DT_SINGLELINE | DT_CALCRECT);
    return r.r;
}
void control_align(u32 h, int32_t height) {
    window_t *w = window_of(h);
    if (!w || !(w->style & WS_CHILD) || w->style & CCS_NORESIZE) return;
    rect_t p = control_rect(w->parent), r = rect_moved(&w->rc, -w->parent->client.l, -w->parent->client.t);
    u32 which = w->style & 3;
    if (!(w->style & CCS_NOPARENTALIGN)) {
        r.l = 0;
        r.r = p.r;
        if (which == CCS_TOP) r.t = 0; else if (which == CCS_BOTTOM) r.t = p.b - height;
    }
    ce_SetWindowPos(h, 0, r.l, r.t, r.r - r.l, height, SWP_NOZORDER | SWP_NOACTIVATE);
}
u32 common_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    switch (message) {
    case CCM_SETUNICODEFORMAT: case CCM_GETUNICODEFORMAT: return 1;
    case CCM_SETVERSION: case CCM_GETVERSION: return 5;
    default: return ce_DefWindowProcW(h, message, wparam, lparam);
    }
}
static u32 made(const WCHAR *class, u32 title, u32 style, int32_t x, int32_t y, int32_t w, int32_t h, u32 parent, u32 id, u32 instance) {
    if (!gwe_start()) return 0;
    common_start();
    return ce_CreateWindowExW(0, P(class), title, style, x, y, w, h, parent, id, instance, 0);
}

/* An edit control that says when it is ready */
static u32 label_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    window_t *w = window_of(h);
    if (!w) return 0;
    if (message == WM_GETDLGCODE) return DLGC_WANTALLKEYS | DLGC_HASSETSEL;
    if (message == WM_CHAR && (wparam == VK_RETURN || wparam == VK_ESCAPE)) return 0;
    bool key = message == WM_KEYDOWN && (wparam == VK_RETURN || wparam == VK_ESCAPE);
    if (!key && message != WM_KILLFOCUS) return edit_proc(h, message, wparam, lparam);
    if (message == WM_KILLFOCUS) edit_proc(h, message, wparam, lparam);
    if ((w = window_of(h)) && !w->dying) gwe_send(w->parent->h, LABEL_DONE, !key || wparam == VK_RETURN, h);
    return 0;
}
u32 label_edit(u32 h, const rect_t *r, const WCHAR *text, u32 font) {
    u32 e = ce_CreateWindowExW(0, P(u"EDIT"), P(text), WS_CHILD | WS_BORDER | WS_CLIPSIBLINGS | 0x80, r->l, r->t, r->r - r->l, r->b - r->t, h, 1, 0, 0);    /* ES_AUTOHSCROLL */
    if (!e) return 0;
    if (font) gwe_send(e, WM_SETFONT, font, 0);
    window_of(e)->proc = P(label_proc);
    gwe_send(e, EM_SETSEL, 0, ~0u);
    ce_ShowWindow(e, 5);
    ce_SetFocus(e);
    return gwe_get(e, OBJ_WINDOW) ? e : 0;
}

/* ---- the status bar ---- */

enum { SB_SETTEXTA = 0x401, SB_SETPARTS = 0x404, SB_GETPARTS = 0x406, SB_GETBORDERS, SB_SETMINHEIGHT, SB_SIMPLE, SB_GETRECT, SB_SETTEXTW, SB_GETTEXTLENGTHW, SB_GETTEXTW, SB_ISSIMPLE,
       SB_SETICON, SB_GETICON = 0x414, SBT_NOBORDERS = 0x100, SBT_POPOUT = 0x200, SBT_OWNERDRAW = 0x1000, PARTS = 32 };
typedef struct { int32_t right; u32 kind, icon, data; WCHAR *text; } part_t;
typedef struct { u32 font, n, back; int32_t least; bool simple; part_t p[PARTS + 1]; } status_t;        /* the last one: the simple mode's */

static rect_t part_rect(const window_t *w, const status_t *s, u32 i) {
    rect_t r = control_rect(w);
    r.t += 2;
    if (s->simple) return r;
    if (i) r.l = s->p[i - 1].right + 2;
    if (s->p[i].right >= 0 && s->p[i].right < r.r) r.r = s->p[i].right;
    return r;
}
static int32_t status_height(u32 h, const status_t *s) {
    u32 hdc = ce_GetDC(h);
    if (s->font) ce_SelectObject(hdc, s->font);
    int32_t n = gdi_text_height(gdi_dc(hdc)) + 4;
    ce_ReleaseDC(h, hdc);
    return (n < s->least ? s->least : n) + 2;
}
static void status_draw(u32 h, u32 hdc) {
    const status_t *s = control_data(h);
    const window_t *w = window_of(h);
    dc_t *d = gdi_dc(hdc);
    if (!s || !d) return;
    rect_t all = control_rect(w);
    gdi_fill(d, &all, s->back == CLR_DEFAULT ? gdi_system_color(COLOR_BTNFACE) : gdi_rgb(s->back));
    if (s->font) ce_SelectObject(hdc, s->font);
    for (u32 i = 0; (s = control_data(h)) && i < (s->simple ? 1 : s->n); i++) {
        u32 k = s->simple ? PARTS : i;
        const part_t *p = &s->p[k];
        rect_t r = part_rect(window_of(h), s, i);
        if (r.r <= r.l) continue;
        if (!(p->kind & SBT_NOBORDERS)) ce_DrawEdge(hdc, P(&r), p->kind & SBT_POPOUT ? 4 : BDR_SUNKENOUTER, BF_RECT);
        rect_t in = { r.l + 1, r.t + 1, r.r - 1, r.b - 1 };
        if (p->kind & SBT_OWNERDRAW) {
            window_t *me = window_of(h);
            gwe_send(me->parent->h, WM_DRAWITEM, me->id, P(&((drawitem_t){ .id = me->id, .item = i, .hwnd = h, .hdc = hdc, .r = in, .data = p->data })));
            continue;
        }
        if (p->icon) { ce_DrawIconEx(hdc, in.l + 1, in.t + (in.b - in.t - 16) / 2, p->icon, 16, 16, 0, 0, 3); in.l += 18; }
        in.l += 2;
        const WCHAR *t = p->text;               /* tabs: to the middle, to the right */
        for (u32 f = 0; t && f < 3; f++) {
            u32 n = 0;
            while (t[n] && t[n] != '\t') n++;
            ce_SetTextColor(hdc, ce_GetSysColor(COLOR_BTNTEXT));
            if (n) control_text(hdc, t, n, &in, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | (f == 1 ? DT_CENTER : f == 2 ? DT_RIGHT : 0), false);
            t = t[n] ? t + n + 1 : NULL;
        }
    }
}
u32 status_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    status_t *s = control_data(h);
    if (!s && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    switch (message) {
    case WM_CREATE: {
        window_t *w = window_of(h);
        if (!(s = control_new(h, sizeof *s))) return ~0u;
        s->n = 1;
        s->back = CLR_DEFAULT;
        s->p[0].right = -1;
        if (w->text) s->p[0].text = control_copied(w->text);
        if (!(w->style & 3)) w->style |= CCS_BOTTOM;
        control_align(h, status_height(h, s));
        return 0;
    }
    case WM_NCDESTROY: for (u32 i = 0; i <= PARTS; i++) if (s->p[i].text) plat_free(s->p[i].text); control_free(h); return 0;
    case WM_SIZE: control_align(h, status_height(h, s)); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: control_paint(h, wparam, status_draw); return 0;
    case WM_SETFONT: s->font = gwe_get(wparam, OBJ_FONT) ? wparam : 0; control_align(h, status_height(h, s)); if (lparam) control_redraw(h); return 0;
    case WM_GETFONT: return control_font(s->font);
    case WM_SETTEXT: wparam = 0; message = SB_SETTEXTW;
        /* fall through */
    case SB_SETTEXTW: {
        u32 i = (wparam & 0xff) == 0xff ? PARTS : wparam & 0xff;
        if (i > PARTS || (i < PARTS && i >= s->n)) return 0;
        part_t *p = &s->p[i];
        WCHAR *t = lparam && !(wparam & SBT_OWNERDRAW) ? control_copied(G(const WCHAR, lparam)) : NULL;
        if (p->text) plat_free(p->text);
        p->text = t;
        p->data = lparam;
        p->kind = wparam & 0xff00;
        control_redraw(h);
        ce_UpdateWindow(h);
        return 1;
    }
    case WM_GETTEXT: { const WCHAR *t = s->p[0].text; u32 n = t ? ce_wide_length(t) : 0; if (!wparam) return 0; if (n > wparam - 1) n = wparam - 1; if (n) memcpy(G(WCHAR, lparam), t, n * 2); G(WCHAR, lparam)[n] = 0; return n; }
    case WM_GETTEXTLENGTH: return s->p[0].text ? ce_wide_length(s->p[0].text) : 0;
    case SB_GETTEXTW: case SB_GETTEXTLENGTHW: {
        const part_t *p = wparam < PARTS ? &s->p[wparam] : NULL;
        u32 n = p && p->text ? ce_wide_length(p->text) : 0;
        if (message == SB_GETTEXTW && lparam) { if (n) memcpy(G(WCHAR, lparam), p->text, n * 2); G(WCHAR, lparam)[n] = 0; }
        return p ? n | p->kind << 16 : 0;
    }
    case SB_SETPARTS:
        if (!wparam || wparam > PARTS) return 0;
        for (u32 i = 0; i < wparam; i++) s->p[i].right = G(const int32_t, lparam)[i];
        for (u32 i = (u32)wparam; i < s->n; i++) if (s->p[i].text) { plat_free(s->p[i].text); s->p[i].text = NULL; }
        s->n = wparam;
        control_redraw(h);
        return 1;
    case SB_GETPARTS: if (lparam) for (u32 i = 0; i < wparam && i < s->n; i++) G(int32_t, lparam)[i] = s->p[i].right; return s->n;
    case SB_GETBORDERS: { int32_t *b = G(int32_t, lparam); b[0] = 0; b[1] = 2; b[2] = 2; return 1; }
    case SB_SETMINHEIGHT: s->least = (int32_t)wparam; control_align(h, status_height(h, s)); return 0;
    case SB_SIMPLE: s->simple = wparam; control_redraw(h); return 1;
    case SB_ISSIMPLE: return s->simple;
    case SB_GETRECT: if (wparam >= s->n) return 0; *G(rect_t, lparam) = part_rect(window_of(h), s, wparam); return 1;
    case SB_SETICON: if (wparam > PARTS) return 0; s->p[wparam].icon = lparam; control_redraw(h); return 1;
    case SB_GETICON: return wparam <= PARTS ? s->p[wparam].icon : 0;
    case CCM_SETBKCOLOR: { u32 was = s->back; s->back = lparam; control_redraw(h); return was; }
    default: return common_proc(h, message, wparam, lparam);
    }
}
u32 ce_CreateStatusWindowW(u32 style, u32 text, u32 parent, u32 id) { return made(u"msctls_statusbar32", text, style, 0, 0, 0, 0, parent, id, 0); }
u32 ce_DrawStatusTextW(u32 hdc, u32 rect, u32 text, u32 flags) {
    rect_t r = *G(const rect_t, rect);
    if (!(flags & SBT_NOBORDERS)) ce_DrawEdge(hdc, P(&r), flags & SBT_POPOUT ? 4 : BDR_SUNKENOUTER, BF_RECT);
    r = (rect_t){ r.l + 3, r.t + 1, r.r - 1, r.b - 1 };
    control_text(hdc, G(const WCHAR, text), ~0u, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX, false);
    return 0;
}

/* ---- the progress bar ---- */

enum { PBM_SETRANGE = 0x401, PBM_SETPOS, PBM_DELTAPOS, PBM_SETSTEP, PBM_STEPIT, PBM_SETRANGE32, PBM_GETRANGE, PBM_GETPOS, PBM_SETBARCOLOR, PBS_SMOOTH = 1, PBS_VERTICAL = 4 };
typedef struct { int32_t min, max, pos, step; u32 bar, back; } progress_t;

static int32_t progress_done(const progress_t *p, int32_t room) { return p->max <= p->min ? 0 : (int32_t)((int64_t)(p->pos - p->min) * room / (p->max - p->min)); }
static void progress_draw(u32 h, u32 hdc) {
    const progress_t *p = control_data(h);
    const window_t *w = window_of(h);
    dc_t *d = gdi_dc(hdc);
    if (!p || !d) return;
    rect_t r = control_rect(w);
    bool up = w->style & PBS_VERTICAL;
    u32 bar = p->bar == CLR_DEFAULT ? gdi_system_color(COLOR_HIGHLIGHT) : gdi_rgb(p->bar), back = p->back == CLR_DEFAULT ? gdi_system_color(COLOR_BTNFACE) : gdi_rgb(p->back);
    if (!(w->style & WS_BORDER)) { ce_DrawEdge(hdc, P(&r), BDR_SUNKENOUTER, BF_RECT); r = (rect_t){ r.l + 1, r.t + 1, r.r - 1, r.b - 1 }; }
    int32_t room = up ? r.b - r.t : r.r - r.l, across = up ? r.r - r.l : r.b - r.t, done = progress_done(p, room), block = across * 2 / 3, at = 0;
    gdi_fill(d, &r, back);
    if (block < 2 || w->style & PBS_SMOOTH) block = room;
    for (; at < done; at += block + 2) {
        int32_t to = w->style & PBS_SMOOTH ? done : at + block > room ? room : at + block;
        gdi_fill(d, up ? &(rect_t){ r.l + 1, r.b - to, r.r - 1, r.b - at } : &(rect_t){ r.l + at, r.t + 1, r.l + to, r.b - 1 }, bar);
    }
}
static u32 progress_set(u32 h, progress_t *p, int32_t pos) {
    int32_t was = p->pos;
    const window_t *w = window_of(h);
    p->pos = pos < p->min ? p->min : pos > p->max ? p->max : pos;
    int32_t room = w->style & PBS_VERTICAL ? w->client.b - w->client.t : w->client.r - w->client.l;
    if (progress_done(p, room) != progress_done(&(progress_t){ .min = p->min, .max = p->max, .pos = was }, room)) { ce_InvalidateRect(h, 0, 0); ce_UpdateWindow(h); }
    return (u32)was;
}
u32 progress_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    progress_t *p = control_data(h);
    if (!p && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    switch (message) {
    case WM_CREATE: if (!(p = control_new(h, sizeof *p))) return ~0u; *p = (progress_t){ 0, 100, 0, 10, CLR_DEFAULT, CLR_DEFAULT }; return 0;
    case WM_NCDESTROY: control_free(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: control_paint(h, wparam, progress_draw); return 0;
    case PBM_SETRANGE: case PBM_SETRANGE32: {
        u32 was = two_words(p->min, p->max);
        p->min = message == PBM_SETRANGE ? (int32_t)(lparam & 0xffff) : (int32_t)wparam;
        p->max = message == PBM_SETRANGE ? (int32_t)(lparam >> 16) : (int32_t)lparam;
        p->pos = p->pos < p->min ? p->min : p->pos > p->max ? p->max : p->pos;
        ce_InvalidateRect(h, 0, 0);
        return was;
    }
    case PBM_SETPOS: return progress_set(h, p, (int32_t)wparam);
    case PBM_DELTAPOS: return progress_set(h, p, p->pos + (int32_t)wparam);
    case PBM_SETSTEP: { u32 was = (u32)p->step; p->step = (int32_t)wparam; return was; }
    case PBM_STEPIT: return progress_set(h, p, p->pos + p->step > p->max ? p->min + (p->pos + p->step - p->max) : p->pos + p->step);
    case PBM_GETRANGE: if (lparam) { G(int32_t, lparam)[0] = p->min; G(int32_t, lparam)[1] = p->max; } return (u32)(wparam ? p->min : p->max);
    case PBM_GETPOS: return (u32)p->pos;
    case PBM_SETBARCOLOR: { u32 was = p->bar; p->bar = lparam; control_redraw(h); return was; }
    case CCM_SETBKCOLOR: { u32 was = p->back; p->back = lparam; control_redraw(h); return was; }
    default: return common_proc(h, message, wparam, lparam);
    }
}

/* ---- the up-down control ---- */

enum { UDM_SETRANGE = 0x465, UDM_GETRANGE, UDM_SETPOS, UDM_GETPOS, UDM_SETBUDDY, UDM_GETBUDDY, UDM_SETACCEL, UDM_GETACCEL, UDM_SETBASE, UDM_GETBASE, UDM_SETRANGE32, UDM_GETRANGE32, UDM_SETPOS32, UDM_GETPOS32 };
enum { UDS_WRAP = 1, UDS_SETBUDDYINT = 2, UDS_ALIGNRIGHT = 4, UDS_ALIGNLEFT = 8, UDS_AUTOBUDDY = 0x10, UDS_ARROWKEYS = 0x20, UDS_HORZ = 0x40, UDS_NOTHOUSANDS = 0x80, UDN_DELTAPOS = -722, UPDOWN = 14 };
typedef struct { u32 buddy, buddy_proc, base, accels, began; int32_t low, high, pos; int32_t held; struct { u32 s, n; } a[8]; } updown_t;        /* held: 1 up, -1 down */
u32 ce_SetPropW(u32 h, u32 name, u32 data);
u32 ce_GetPropW(u32 h, u32 name);
u32 ce_RemovePropW(u32 h, u32 name);
static const WCHAR updown_mark[] = u"pxa.updown";

static int32_t buddy_value(const updown_t *u) {
    WCHAR s[24];
    const window_t *w = gwe_get(u->buddy, OBJ_WINDOW);
    if (!w || !ce_GetWindowTextW(u->buddy, P(s), 24)) return u->pos;
    int32_t v = 0;
    bool minus = false, any = false;
    for (u32 i = 0; s[i]; i++) {
        u32 c = s[i], k = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99;
        if (c == '-' && !any) minus = true;
        else if (k < u->base) { v = (int32_t)((u32)v * u->base + k); any = true; }
        else if (c != ',' && c != ' ' && c != 'x' && c != 'X') return u->pos;
    }
    return any ? minus ? -v : v : u->pos;
}
static void show_value(u32 h, const updown_t *u) {
    const window_t *w = window_of(h);
    char s[24], t[32];
    WCHAR out[32];
    u32 n = 0, k = 0;
    if (!(w->style & UDS_SETBUDDYINT) || !gwe_get(u->buddy, OBJ_WINDOW)) return;
    snprintf(s, sizeof s, u->base == 16 ? "0x%04lX" : "%ld", (long)u->pos);
    for (u32 len = (u32)strlen(s); s[n]; n++) {
        t[k++] = s[n];
        if (u->base != 16 && !(w->style & UDS_NOTHOUSANDS) && s[n] != '-' && s[n + 1] && (len - n - 1) % 3 == 0) t[k++] = ',';
    }
    for (n = 0; n < k; n++) out[n] = (WCHAR)t[n];
    out[k] = 0;
    ce_SetWindowTextW(u->buddy, P(out));
}
static int32_t updown_limit(const updown_t *u, int32_t v) { int32_t a = u->low < u->high ? u->low : u->high, b = u->low < u->high ? u->high : u->low; return v < a ? a : v > b ? b : v; }
static void updown_step(u32 h, int32_t by) {
    updown_t *u = control_data(h);
    const window_t *w = window_of(h);
    if (!u || !by) return;
    u32 held = (plat_ticks() - u->began) / 1000, n = 1;
    for (u32 i = 0; i < u->accels; i++) if (held >= u->a[i].s) n = u->a[i].n;
    if (w->style & UDS_SETBUDDYINT) u->pos = updown_limit(u, buddy_value(u));
    struct { nmhdr_t h; int32_t pos, delta; } m = { .pos = u->pos, .delta = (int32_t)n * (u->high < u->low ? -by : by) };
    if (control_tell(h, UDN_DELTAPOS, &m.h) || !(u = control_data(h))) return;
    int32_t to = u->pos + m.delta, in = updown_limit(u, to);
    w = window_of(h);
    if (in != to && w->style & UDS_WRAP) in = in == u->high ? u->low : u->high;
    u->pos = in;
    show_value(h, u);
    if (!(w = gwe_get(h, OBJ_WINDOW))) return;
    u32 to_h = w->parent->h, message = w->style & UDS_HORZ ? WM_HSCROLL : WM_VSCROLL;
    gwe_send(to_h, message, two_words(SB_THUMBPOSITION, in), h);
    gwe_send(to_h, message, two_words(SB_ENDSCROLL, in), h);
}
/* The one it belongs to: the arrow keys there work, too */
static u32 buddy_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    u32 mine = ce_GetPropW(h, P(updown_mark));
    updown_t *u = mine ? control_data(mine) : NULL;
    if (!u) return ce_DefWindowProcW(h, message, wparam, lparam);
    u32 proc = u->buddy_proc;
    if (message == WM_KEYDOWN && (wparam == VK_UP || wparam == VK_DOWN)) { u->began = plat_ticks(); updown_step(mine, wparam == VK_UP ? 1 : -1); return 0; }
    if (message == WM_NCDESTROY) { u->buddy = 0; ce_RemovePropW(h, P(updown_mark)); }
    return (u32)xlat_call(h, message, wparam, lparam, proc);
}
static void set_buddy(u32 h, updown_t *u, u32 buddy) {
    window_t *w = window_of(h), *b = gwe_get(u->buddy, OBJ_WINDOW);
    if (b && u->buddy_proc) { if (b->proc == P(buddy_proc)) b->proc = u->buddy_proc; ce_RemovePropW(b->h, P(updown_mark)); }
    u->buddy = buddy;
    u->buddy_proc = 0;
    if (!(b = gwe_get(buddy, OBJ_WINDOW))) return;
    if (w->style & UDS_ARROWKEYS && !ce_GetPropW(buddy, P(updown_mark))) { ce_SetPropW(buddy, P(updown_mark), h); u->buddy_proc = b->proc; b->proc = P(buddy_proc); }
    if (!(w->style & (UDS_ALIGNLEFT | UDS_ALIGNRIGHT))) return;
    rect_t r = rect_moved(&b->rc, -b->parent->client.l, -b->parent->client.t);
    bool left = w->style & UDS_ALIGNLEFT;
    ce_SetWindowPos(h, 0, left ? r.l : r.r - UPDOWN, r.t, UPDOWN, r.b - r.t, SWP_NOZORDER | SWP_NOACTIVATE);
    ce_SetWindowPos(buddy, 0, left ? r.l + UPDOWN : r.l, r.t, r.r - r.l - UPDOWN, r.b - r.t, SWP_NOZORDER | SWP_NOACTIVATE);
}
static rect_t updown_half(const window_t *w, bool up) {
    rect_t r = control_rect(w);
    if (w->style & UDS_HORZ) { if (up) r.l = r.r / 2; else r.r /= 2; } else if (up) r.b /= 2; else r.t = r.b / 2;
    return r;
}
static void updown_draw(u32 h, u32 hdc) {
    const updown_t *u = control_data(h);
    const window_t *w = window_of(h);
    dc_t *d = gdi_dc(hdc);
    if (!u || !d) return;
    u32 off = w->style & WS_DISABLED ? DFCS_INACTIVE : 0;
    for (u32 up = 0; up < 2; up++) {
        rect_t r = updown_half(w, up);
        control_part(d, &r, DFC_SCROLL, (w->style & UDS_HORZ ? up ? 3 : 2 : up ? 0 : 1) | off | (u->held == (up ? 1 : -1) ? DFCS_PUSHED : 0));
    }
}
u32 updown_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    updown_t *u = control_data(h);
    if (!u && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    switch (message) {
    case WM_CREATE: {
        window_t *w = window_of(h);
        if (!(u = control_new(h, sizeof *u))) return ~0u;
        u->low = 100;
        u->base = 10;
        if (w->style & UDS_AUTOBUDDY) {         /* the one made before it */
            window_t *b = NULL;
            for (window_t *c = w->parent->child; c && c != w; c = c->next) b = c;
            if (b) set_buddy(h, u, b->h);
        }
        return 0;
    }
    case WM_NCDESTROY: if (gwe_get(u->buddy, OBJ_WINDOW)) set_buddy(h, u, 0); control_free(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_ENABLE: control_redraw(h); return 0;
    case WM_PAINT: control_paint(h, wparam, updown_draw); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        rect_t up = updown_half(window_of(h), true);
        int32_t by = rect_has(&up, (int16_t)lparam, (int16_t)(lparam >> 16)) ? 1 : -1;
        if (gwe_get(u->buddy, OBJ_WINDOW)) ce_SetFocus(u->buddy);
        if (!(u = control_data(h))) return 0;
        u->held = by;
        u->began = plat_ticks();
        ce_SetCapture(h);
        control_redraw(h);
        ce_UpdateWindow(h);
        ce_SetTimer(h, 1, 500, 0);
        updown_step(h, by);
        return 0;
    }
    case WM_TIMER: if (u->held) { ce_SetTimer(h, 1, 60, 0); updown_step(h, u->held); } return 0;
    case WM_LBUTTONUP: if (u->held) { ce_ReleaseCapture(); control_tell(h, NM_RELEASEDCAPTURE, NULL); } return 0;
    case WM_CAPTURECHANGED: ce_KillTimer(h, 1); u->held = 0; control_redraw(h); return 0;
    case WM_KEYDOWN: if (window_of(h)->style & UDS_ARROWKEYS && (wparam == VK_UP || wparam == VK_DOWN)) { u->began = plat_ticks(); updown_step(h, wparam == VK_UP ? 1 : -1); } return 0;
    case UDM_SETRANGE: u->high = (int16_t)lparam; u->low = (int16_t)(lparam >> 16); return 0;
    case UDM_GETRANGE: return two_words(u->high, u->low);
    case UDM_SETRANGE32: u->low = (int32_t)wparam; u->high = (int32_t)lparam; return 0;
    case UDM_GETRANGE32: if (wparam) *G(int32_t, wparam) = u->low; if (lparam) *G(int32_t, lparam) = u->high; return 0;
    case UDM_SETPOS: case UDM_SETPOS32: { int32_t was = u->pos; u->pos = updown_limit(u, message == UDM_SETPOS ? (int16_t)lparam : (int32_t)lparam); show_value(h, u); return (u32)was; }
    case UDM_GETPOS: case UDM_GETPOS32:
        if (window_of(h)->style & UDS_SETBUDDYINT) u->pos = updown_limit(u, buddy_value(u));
        if (message == UDM_GETPOS32) { if (lparam) *G(u32, lparam) = 0; return (u32)u->pos; }
        return (u32)u->pos & 0xffff;
    case UDM_SETBUDDY: { u32 was = u->buddy; set_buddy(h, u, wparam); return was; }
    case UDM_GETBUDDY: return u->buddy;
    case UDM_SETACCEL: u->accels = wparam > 8 ? 8 : wparam; memcpy(u->a, G(const void, lparam), u->accels * 8); return 1;
    case UDM_GETACCEL: memcpy(G(void, lparam), u->a, (wparam < u->accels ? wparam : u->accels) * 8); return u->accels;
    case UDM_SETBASE: { u32 was = u->base; if (wparam == 10 || wparam == 16) { u->base = wparam; show_value(h, u); } return was; }
    case UDM_GETBASE: return u->base;
    default: return common_proc(h, message, wparam, lparam);
    }
}
u32 ce_CreateUpDownControl(u32 style, int32_t x, int32_t y, int32_t cx, int32_t cy, u32 parent, u32 id, u32 instance, u32 buddy, int32_t upper, int32_t lower, int32_t pos) {
    u32 h = made(u"msctls_updown32", 0, style | WS_CHILD, x, y, cx, cy, parent, id, instance);
    if (!h) return 0;
    if (buddy) gwe_send(h, UDM_SETBUDDY, buddy, 0);
    gwe_send(h, UDM_SETRANGE32, (u32)lower, (u32)upper);
    gwe_send(h, UDM_SETPOS32, 0, (u32)pos);
    return h;
}

/* ---- the trackbar ---- */

enum { TBM_GETPOS = 0x400, TBM_GETRANGEMIN, TBM_GETRANGEMAX, TBM_GETTIC, TBM_SETTIC, TBM_SETPOS, TBM_SETRANGE, TBM_SETRANGEMIN, TBM_SETRANGEMAX, TBM_CLEARTICS, TBM_SETSEL, TBM_SETSELSTART, TBM_SETSELEND,
       TBM_GETPTICS = 0x40e, TBM_GETTICPOS, TBM_GETNUMTICS, TBM_GETSELSTART, TBM_GETSELEND, TBM_CLEARSEL, TBM_SETTICFREQ, TBM_SETPAGESIZE, TBM_GETPAGESIZE, TBM_SETLINESIZE, TBM_GETLINESIZE, TBM_GETTHUMBRECT,
       TBM_GETCHANNELRECT, TBM_SETTHUMBLENGTH, TBM_GETTHUMBLENGTH, TBM_SETBUDDY = 0x420, TBM_GETBUDDY };
enum { TBS_AUTOTICKS = 1, TBS_VERT = 2, TBS_TOP = 4, TBS_BOTH = 8, TBS_NOTICKS = 16, TBS_ENABLESELRANGE = 32, TBS_FIXEDLENGTH = 64, TBS_NOTHUMB = 128, OWN_TICKS = 32, THICK = 11 };
typedef struct { int32_t min, max, pos, line, page, freq, length, from, to, grip; u32 ticks, buddy[2]; int32_t t[OWN_TICKS]; bool held, focused; } track_t;

/* Along the bar and across it */
static rect_t turned(const window_t *w, int32_t a, int32_t b, int32_t c, int32_t d) { return w->style & TBS_VERT ? (rect_t){ c, a, d, b } : (rect_t){ a, c, b, d }; }
static int32_t track_room(const window_t *w) { rect_t r = control_rect(w); return (w->style & TBS_VERT ? r.b : r.r) - 2 * 8 - THICK; }
static int32_t track_at(const window_t *w, const track_t *t, int32_t v) { return 8 + (t->max > t->min ? (int32_t)((int64_t)(v - t->min) * track_room(w) / (t->max - t->min)) : 0); }
static int32_t track_length(const window_t *w, const track_t *t) { rect_t r = control_rect(w); int32_t all = w->style & TBS_VERT ? r.r : r.b; return t->length < all - 2 ? t->length : all - 2; }
static int32_t track_edge(const window_t *w, const track_t *t) {                /* where the thumb begins across */
    rect_t r = control_rect(w);
    int32_t all = w->style & TBS_VERT ? r.r : r.b, n = track_length(w, t);
    return w->style & (TBS_BOTH | TBS_NOTICKS) ? (all - n) / 2 : w->style & TBS_TOP ? all > n + 6 ? 6 : all - n : 1;
}
static rect_t thumb_rect(const window_t *w, const track_t *t) { int32_t a = track_at(w, t, t->pos), c = track_edge(w, t); return turned(w, a, a + THICK, c, c + track_length(w, t)); }
static rect_t channel_rect(const window_t *w, const track_t *t) { int32_t c = track_edge(w, t) + track_length(w, t) / 2; return turned(w, 8, 8 + track_room(w) + THICK, c - 2, c + 2); }
static void one_tick(dc_t *d, const window_t *w, const track_t *t, int32_t v) {
    int32_t a = track_at(w, t, v) + THICK / 2, c = track_edge(w, t), n = track_length(w, t);
    if (!(w->style & TBS_TOP) || w->style & TBS_BOTH) { rect_t r = turned(w, a, a + 1, c + n + 1, c + n + 4); gdi_fill(d, &r, 0); }
    if (w->style & (TBS_TOP | TBS_BOTH)) { rect_t r = turned(w, a, a + 1, c - 4, c - 1); gdi_fill(d, &r, 0); }
}
static void track_draw(u32 h, u32 hdc) {
    u32 brush = control_colors(h, hdc, WM_CTLCOLORSTATIC);
    const track_t *t = control_data(h);
    const window_t *w = gwe_get(h, OBJ_WINDOW);
    dc_t *d = gdi_dc(hdc);
    if (!t || !w || !d || !brush) return;
    rect_t all = control_rect(w), c = channel_rect(w, t), k = thumb_rect(w, t);
    ce_FillRect(hdc, P(&all), brush);
    ce_DrawEdge(hdc, P(&c), EDGE_SUNKEN, BF_RECT);
    if (w->style & TBS_ENABLESELRANGE && t->to > t->from) {
        int32_t across = track_edge(w, t) + track_length(w, t) / 2;
        rect_t s = turned(w, track_at(w, t, t->from) + THICK / 2, track_at(w, t, t->to) + THICK / 2, across - 1, across + 1);
        gdi_fill(d, &s, gdi_system_color(COLOR_HIGHLIGHT));
    }
    if (!(w->style & TBS_NOTICKS)) {
        one_tick(d, w, t, t->min);
        one_tick(d, w, t, t->max);
        int32_t by = t->freq < 1 ? 1 : t->freq, room = track_room(w);
        if (w->style & TBS_AUTOTICKS && t->max > t->min) {
            while (by < t->max - t->min && (int64_t)by * room / (t->max - t->min) < 2) by *= 2;
            for (int64_t v = (int64_t)t->min + by; v < t->max; v += by) one_tick(d, w, t, (int32_t)v);
        }
        for (u32 i = 0; i < t->ticks; i++) one_tick(d, w, t, t->t[i]);
    }
    if (!(w->style & TBS_NOTHUMB)) {
        ce_DrawEdge(hdc, P(&k), EDGE_RAISED, BF_RECT | BF_MIDDLE);
        if (t->held) gdi_fill(d, &(rect_t){ k.l + 2, k.t + 2, k.r - 2, k.b - 2 }, 0xe0e0e0);
    }
    if (t->focused) ce_DrawFocusRect(hdc, P(&all));
}
static void track_to(u32 h, int32_t to, u32 code) {
    track_t *t = control_data(h);
    window_t *w = window_of(h);
    if (!t) return;
    to = to < t->min ? t->min : to > t->max ? t->max : to;
    bool moved = to != t->pos;
    t->pos = to;
    if (moved) { ce_InvalidateRect(h, 0, 0); ce_UpdateWindow(h); }
    if (code != ~0u && (moved || code == SB_ENDSCROLL || code == SB_THUMBPOSITION) && (w = gwe_get(h, OBJ_WINDOW)))
        gwe_send(w->parent->h, w->style & TBS_VERT ? WM_VSCROLL : WM_HSCROLL, code == SB_THUMBTRACK || code == SB_THUMBPOSITION ? two_words((int32_t)code, to) : code, h);
}
static int32_t track_value(const window_t *w, const track_t *t, int32_t a) {    /* of a place along it */
    int32_t room = track_room(w);
    return room <= 0 ? t->min : t->min + (int32_t)(((int64_t)(a - 8) * (t->max - t->min) + (a < 8 ? -room / 2 : room / 2)) / room);
}
u32 track_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    track_t *t = control_data(h);
    if (!t && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    window_t *w = window_of(h);
    int32_t along = w->style & TBS_VERT ? (int16_t)(lparam >> 16) : (int16_t)lparam, v = (int32_t)lparam;
    switch (message) {
    case WM_CREATE: if (!(t = control_new(h, sizeof *t))) return ~0u; t->max = 100; t->line = t->freq = 1; t->page = 20; t->length = 20; return 0;
    case WM_NCDESTROY: control_free(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_ENABLE: control_redraw(h); return 0;
    case WM_GETDLGCODE: return DLGC_WANTARROWS;
    case WM_SETFOCUS: case WM_KILLFOCUS: t->focused = message == WM_SETFOCUS; control_redraw(h); return 0;
    case WM_PAINT: control_paint(h, wparam, track_draw); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        rect_t k = thumb_rect(w, t);
        int32_t at = track_at(w, t, t->pos);
        ce_SetFocus(h);
        if (!(t = control_data(h))) return 0;
        if (rect_has(&k, (int16_t)lparam, (int16_t)(lparam >> 16))) { t->held = true; t->grip = along - at; ce_SetCapture(h); control_redraw(h); }
        else { track_to(h, t->pos + (along < at ? -t->page : t->page), along < at ? SB_PAGEUP : SB_PAGEDOWN); track_to(h, control_data(h) ? t->pos : 0, SB_ENDSCROLL); }
        return 0;
    }
    case WM_MOUSEMOVE: if (t->held) track_to(h, track_value(w, t, along - t->grip), SB_THUMBTRACK); return 0;
    case WM_LBUTTONUP:
        if (!t->held) return 0;
        t->held = false;
        ce_ReleaseCapture();
        control_redraw(h);
        track_to(h, t->pos, SB_THUMBPOSITION);
        if (control_data(h)) track_to(h, t->pos, SB_ENDSCROLL);
        if (control_data(h)) control_tell(h, NM_RELEASEDCAPTURE, NULL);
        return 0;
    case WM_CAPTURECHANGED: if (t->held) { t->held = false; control_redraw(h); } return 0;
    case WM_KEYDOWN:
        switch (wparam) {
        case VK_LEFT: case VK_UP: track_to(h, t->pos - t->line, SB_LINEUP); return 0;
        case VK_RIGHT: case VK_DOWN: track_to(h, t->pos + t->line, SB_LINEDOWN); return 0;
        case VK_PRIOR: track_to(h, t->pos - t->page, SB_PAGEUP); return 0;
        case VK_NEXT: track_to(h, t->pos + t->page, SB_PAGEDOWN); return 0;
        case VK_HOME: track_to(h, t->min, SB_TOP); return 0;
        case VK_END: track_to(h, t->max, SB_BOTTOM); return 0;
        default: return 0;
        }
    case WM_KEYUP: if (wparam >= VK_PRIOR && wparam <= VK_DOWN) track_to(h, t->pos, SB_ENDSCROLL); return 0;
    case TBM_GETPOS: return (u32)t->pos;
    case TBM_SETPOS: t->pos = v < t->min ? t->min : v > t->max ? t->max : v; if (wparam) control_redraw(h); return 0;
    case TBM_GETRANGEMIN: return (u32)t->min;
    case TBM_GETRANGEMAX: return (u32)t->max;
    case TBM_SETRANGE: case TBM_SETRANGEMIN: case TBM_SETRANGEMAX:
        if (message != TBM_SETRANGEMAX) t->min = message == TBM_SETRANGE ? (int16_t)lparam : v;
        if (message != TBM_SETRANGEMIN) t->max = message == TBM_SETRANGE ? (int16_t)(lparam >> 16) : v;
        t->pos = t->pos < t->min ? t->min : t->pos > t->max ? t->max : t->pos;
        if ((t->page = (t->max - t->min) / 5) < 1) t->page = 1;
        if (wparam) control_redraw(h);
        return 0;
    case TBM_SETTIC: if (v < t->min || v > t->max || t->ticks == OWN_TICKS) return 0; t->t[t->ticks++] = v; control_redraw(h); return 1;
    case TBM_GETTIC: return wparam < t->ticks ? (u32)t->t[wparam] : ~0u;
    case TBM_GETTICPOS: return wparam < t->ticks ? (u32)(track_at(w, t, t->t[wparam]) + THICK / 2) : ~0u;
    case TBM_GETNUMTICS: return w->style & TBS_NOTICKS ? 0 : 2 + t->ticks + (w->style & TBS_AUTOTICKS && t->max > t->min ? (u32)((t->max - t->min - 1) / (t->freq < 1 ? 1 : t->freq)) : 0);
    case TBM_CLEARTICS: t->ticks = 0; if (wparam) control_redraw(h); return 0;
    case TBM_SETTICFREQ: t->freq = (int32_t)wparam; control_redraw(h); return 0;
    case TBM_SETSEL: t->from = (int16_t)lparam; t->to = (int16_t)(lparam >> 16); if (wparam) control_redraw(h); return 0;
    case TBM_SETSELSTART: t->from = v; if (wparam) control_redraw(h); return 0;
    case TBM_SETSELEND: t->to = v; if (wparam) control_redraw(h); return 0;
    case TBM_CLEARSEL: t->from = t->to = 0; if (wparam) control_redraw(h); return 0;
    case TBM_GETSELSTART: return (u32)t->from;
    case TBM_GETSELEND: return (u32)t->to;
    case TBM_SETPAGESIZE: { u32 was = (u32)t->page; t->page = v < 0 ? (t->max - t->min) / 5 : v; return was; }
    case TBM_GETPAGESIZE: return (u32)t->page;
    case TBM_SETLINESIZE: { u32 was = (u32)t->line; t->line = v < 0 ? 1 : v; return was; }
    case TBM_GETLINESIZE: return (u32)t->line;
    case TBM_GETTHUMBRECT: *G(rect_t, lparam) = thumb_rect(w, t); return 0;
    case TBM_GETCHANNELRECT: { rect_t c = channel_rect(w, t); *G(rect_t, lparam) = w->style & TBS_VERT ? (rect_t){ c.t, c.l, c.b, c.r } : c; return 0; }
    case TBM_SETTHUMBLENGTH: if (w->style & TBS_FIXEDLENGTH) t->length = (int32_t)wparam; control_redraw(h); return 0;
    case TBM_GETTHUMBLENGTH: return (u32)t->length;
    case TBM_SETBUDDY: { u32 was = t->buddy[wparam ? 0 : 1]; t->buddy[wparam ? 0 : 1] = lparam; return was; }
    case TBM_GETBUDDY: return t->buddy[wparam ? 0 : 1];
    default: return common_proc(h, message, wparam, lparam);
    }
}
