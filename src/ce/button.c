/*
 * pico-pxa: the controls BUTTON (push buttons, check boxes, radio buttons, group boxes) and STATIC.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "control.h"

typedef uint32_t u32;

enum { BS_LEFTTEXT = 0x20, BS_PUSHLIKE = 0x1000, BS_MULTILINE = 0x2000, BS_NOTIFY = 0x4000 };
enum { BN_CLICKED, BN_DOUBLECLICKED = 5, BN_SETFOCUS, BN_KILLFOCUS };
enum { CHECKED = 3, PUSHED = 4, FOCUSED = 8, HELD = 0x100 };    /* the first ones: BM_GETSTATE's; HELD: by the mouse */
typedef struct { u32 font, state, image; } button_t;            /* in the window's extra words */
static button_t *data(window_t *w) { return (button_t *)w->extra; }
static u32 kind(const window_t *w) { return w->style & 15; }
static bool is_push(const window_t *w) { u32 k = kind(w); return k <= BS_DEFPUSHBUTTON || k == BS_USERBUTTON; }
static bool is_radio(const window_t *w) { u32 k = kind(w); return k == BS_RADIOBUTTON || k == BS_AUTORADIOBUTTON; }

/* ---- BUTTON ---- */

/* The program draws it */
static void draw_item(u32 h, u32 hdc, u32 action) {
    window_t *w = window_of(h);
    if (!w) return;
    const button_t *b = data(w);
    drawitem_t i = { .type = ODT_BUTTON, .id = w->id, .action = action, .hwnd = h, .hdc = hdc, .r = control_rect(w),
        .state = (b->state & PUSHED ? ODS_SELECTED : 0) | (b->state & FOCUSED ? ODS_FOCUS : 0) | (w->style & WS_DISABLED ? ODS_DISABLED : 0) };
    gwe_send(w->parent->h, WM_DRAWITEM, w->id, P(&i));
}
static u32 text_flags(const window_t *w, bool push) {
    u32 across = w->style >> 8 & 3, down = w->style >> 10 & 3;
    u32 f = across == 1 ? 0 : across == 2 ? DT_RIGHT : across == 3 || push ? DT_CENTER : 0;
    return w->style & BS_MULTILINE ? f | DT_WORDBREAK : f | DT_SINGLELINE | (down == 1 ? 0 : down == 2 ? 8 : DT_VCENTER);
}
static void label(u32 hdc, const window_t *w, rect_t r, bool push) {
    u32 flags = text_flags(w, push);
    if (!w->text) return;
    if (flags & DT_WORDBREAK) {                 /* its lines, in the middle */
        rect_t all = { r.l, r.t, r.r, r.t };
        ce_DrawTextW(hdc, P(w->text), ~0u, P(&all), flags | DT_CALCRECT);
        if (all.b < r.b) r.t += (r.b - all.b) / 2;
    }
    control_text(hdc, w->text, ~0u, &r, flags, w->style & WS_DISABLED);
}
static void draw_button(u32 h, u32 hdc) {
    window_t *w = window_of(h);
    dc_t *d = gdi_dc(hdc);
    if (!w || !d) return;
    rect_t r = control_rect(w);
    if (data(w)->font) ce_SelectObject(hdc, data(w)->font);
    if (kind(w) == BS_OWNERDRAW) { control_colors(h, hdc, WM_CTLCOLORBTN); draw_item(h, hdc, ODA_DRAWENTIRE); return; }
    if (is_push(w) || (w->style & BS_PUSHLIKE && kind(w) != BS_GROUPBOX)) {
        u32 state = data(w)->state;
        bool down = state & PUSHED, on = down || (!is_push(w) && state & CHECKED);
        if (!control_colors(h, hdc, WM_CTLCOLORBTN) || !(w = window_of(h))) return;
        ce_SetTextColor(hdc, ce_GetSysColor(COLOR_BTNTEXT));
        if (kind(w) == BS_DEFPUSHBUTTON) { gdi_fill(d, &(rect_t){ 0, 0, r.r, r.b }, 0); r = (rect_t){ 1, 1, r.r - 1, r.b - 1 }; }
        if (on && is_push(w)) control_part(d, &r, DFC_BUTTON, 0x10 | DFCS_PUSHED);
        else ce_DrawEdge(hdc, P(&r), on ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT | BF_MIDDLE);
        rect_t in = { r.l + 3, r.t + 2, r.r - 3, r.b - 2 };
        if (on) in = rect_moved(&in, 1, 1);
        label(hdc, w, in, true);
        ce_SetTextColor(hdc, 0);
        if (state & FOCUSED) ce_DrawFocusRect(hdc, P(&(rect_t){ r.l + 3, r.t + 3, r.r - 3, r.b - 3 }));
        return;
    }
    u32 brush = control_colors(h, hdc, WM_CTLCOLORSTATIC);
    if (!brush || !(w = window_of(h))) return;
    if (kind(w) == BS_GROUPBOX) {
        int32_t th = gdi_text_height(d), y = th / 2, n = 0;
        rect_t size = { 0 };
        if (w->text) ce_DrawTextW(hdc, P(w->text), ~0u, P(&size), DT_SINGLELINE | DT_CALCRECT);
        if (w->text) n = size.r;
        ce_FillRect(hdc, P(&(rect_t){ 0, 0, r.r, w->hollow }), brush);
        ce_FillRect(hdc, P(&(rect_t){ 0, 0, 2, r.b }), brush);
        ce_DrawEdge(hdc, P(&(rect_t){ 0, y, r.r, r.b }), 6, BF_RECT);           /* EDGE_ETCHED */
        if (n) {
            rect_t at = { 8, 0, 8 + n, th };
            ce_FillRect(hdc, P(&(rect_t){ 6, 0, 10 + n, th }), brush);
            control_text(hdc, w->text, ~0u, &at, DT_SINGLELINE, w->style & WS_DISABLED);
        }
        return;
    }
    u32 state = data(w)->state, look = (state & PUSHED ? DFCS_PUSHED : 0) | (state & CHECKED ? DFCS_CHECKED : 0) | (w->style & WS_DISABLED ? DFCS_INACTIVE : 0);
    bool left = w->style & BS_LEFTTEXT;
    ce_FillRect(hdc, P(&r), brush);
    rect_t box = left ? (rect_t){ r.r - 13, 0, r.r, r.b } : (rect_t){ 0, 0, 13, r.b }, text = left ? (rect_t){ 0, 0, r.r - 17, r.b } : (rect_t){ 17, 0, r.r, r.b };
    if ((w->style >> 10 & 3) == 1) box.b = 13;                  /* BS_TOP */
    control_part(d, &box, DFC_BUTTON, look | (is_radio(w) ? 4 : (state & CHECKED) == 2 ? 8 : 0));
    label(hdc, w, text, false);
    if (state & FOCUSED && w->text) {
        rect_t all = { 0, 0, text.r - text.l, 0 };
        ce_DrawTextW(hdc, P(w->text), ~0u, P(&all), (text_flags(w, false) & DT_WORDBREAK) | DT_CALCRECT);
        int32_t y = (r.b - all.b) / 2, x = text.l + (left && (w->style >> 8 & 3) == 2 ? text.r - all.r : 0);
        ce_DrawFocusRect(hdc, P(&(rect_t){ x - 1, y < 0 ? 0 : y, x + all.r + 1 > text.r ? text.r : x + all.r + 1, y + all.b > r.b ? r.b : y + all.b }));
    }
}
static void set_state(u32 h, u32 clear, u32 now) {
    window_t *w = window_of(h);
    if (!w) return;
    u32 was = data(w)->state;
    data(w)->state = (was & ~clear) | now;
    if (((was ^ data(w)->state) & 0xff) == 0 || kind(w) == BS_GROUPBOX) return;
    ce_InvalidateRect(h, 0, 0);
    if (clear & (PUSHED | CHECKED)) ce_UpdateWindow(h);         /* it answers at once */
}
static void clicked(u32 h) {
    window_t *w = window_of(h);
    if (!w || w->style & WS_DISABLED) return;
    u32 k = kind(w), on = data(w)->state & CHECKED;
    if (k == BS_AUTOCHECKBOX) set_state(h, CHECKED, !on);
    else if (k == BS_AUTO3STATE) set_state(h, CHECKED, (on + 1) % 3);
    else if (k == BS_AUTORADIOBUTTON) {
        u32 top = w->parent->h;
        for (u32 c = ce_GetNextDlgGroupItem(top, h, 0), n = 0; c && c != h && n < 256; c = ce_GetNextDlgGroupItem(top, c, 0), n++) {
            window_t *o = window_of(c);
            if (o && gwe_send(c, WM_GETDLGCODE, 0, 0) & DLGC_RADIOBUTTON) gwe_send(c, BM_SETCHECK, 0, 0);
        }
        gwe_send(h, BM_SETCHECK, 1, 0);
    }
    control_notify(h, BN_CLICKED);
}
u32 button_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    window_t *w = window_of(h);
    if (!w) return 0;
    button_t *b = data(w);
    switch (message) {
    case WM_CREATE: if (kind(w) == BS_GROUPBOX) w->hollow = SCROLL_SIZE + 1; return 0;          /* as high as the system's font */
    case WM_GETDLGCODE: {
        u32 k = kind(w);
        return k == BS_GROUPBOX ? DLGC_STATIC : DLGC_BUTTON | (k == BS_DEFPUSHBUTTON ? DLGC_DEFPUSHBUTTON : k == BS_PUSHBUTTON || k == BS_USERBUTTON ? DLGC_UNDEFPUSHBUTTON : is_radio(w) ? DLGC_RADIOBUTTON : 0);
    }
    case WM_SETFONT:
        b->font = gwe_get(wparam, OBJ_FONT) ? wparam : 0;
        if (kind(w) == BS_GROUPBOX && b->font) {                /* a higher line needs more room */
            u32 hdc = ce_GetDC(h);
            ce_SelectObject(hdc, b->font);
            w->hollow = (uint8_t)(gdi_text_height(gdi_dc(hdc)) + 1);
            ce_ReleaseDC(h, hdc);
            layout++;
        }
        if (lparam) control_redraw(h);
        return 0;
    case WM_GETFONT: return b->font;
    case WM_SETTEXT: { u32 r = ce_DefWindowProcW(h, message, wparam, lparam); ce_InvalidateRect(h, 0, 0); return r; }
    case WM_ENABLE: ce_InvalidateRect(h, 0, 0); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        paint_t ps;
        u32 hdc = wparam ? wparam : ce_BeginPaint(h, P(&ps));
        draw_button(h, hdc);
        if (!wparam) ce_EndPaint(h, P(&ps));
        return 0;
    }
    case WM_SETFOCUS: set_state(h, 0, FOCUSED); if (w->style & BS_NOTIFY) control_notify(h, BN_SETFOCUS); return 0;
    case WM_KILLFOCUS:
        if (b->state & HELD) ce_ReleaseCapture();
        set_state(h, FOCUSED | PUSHED, 0);
        if ((w = window_of(h)) && w->style & BS_NOTIFY) control_notify(h, BN_KILLFOCUS);
        return 0;
    case WM_LBUTTONDBLCLK: if (w->style & BS_NOTIFY || kind(w) == BS_OWNERDRAW || kind(w) == BS_RADIOBUTTON) { control_notify(h, BN_DOUBLECLICKED); return 0; }
        /* fall through */
    case WM_LBUTTONDOWN:
        if (kind(w) == BS_GROUPBOX) return 0;
        ce_SetFocus(h);
        if (!window_of(h)) return 0;
        ce_SetCapture(h);
        set_state(h, 0, PUSHED | HELD);
        return 0;
    case WM_MOUSEMOVE:
        if (b->state & HELD) { rect_t r = control_rect(w); bool in = rect_has(&r, (int16_t)lparam, (int16_t)(lparam >> 16)); set_state(h, PUSHED, in ? PUSHED : 0); }
        return 0;
    case WM_LBUTTONUP: {
        if (!(b->state & HELD)) return 0;
        bool in = b->state & PUSHED;
        set_state(h, PUSHED | HELD, 0);
        ce_ReleaseCapture();
        if (in) clicked(h);
        return 0;
    }
    case WM_CAPTURECHANGED: set_state(h, PUSHED | HELD, 0); return 0;
    case WM_KEYDOWN: if (wparam == VK_SPACE && kind(w) != BS_GROUPBOX) set_state(h, 0, PUSHED); return 0;
    case WM_KEYUP: if (wparam == VK_SPACE && b->state & PUSHED && !(b->state & HELD)) { set_state(h, PUSHED, 0); clicked(h); } return 0;
    case BM_GETCHECK: return b->state & CHECKED;
    case BM_SETCHECK:
        if (is_push(w) || kind(w) == BS_GROUPBOX) return 0;
        set_state(h, CHECKED, wparam > 2 ? 2 : wparam);
        if (is_radio(w) && (w = window_of(h))) w->style = wparam ? w->style | WS_TABSTOP : w->style & ~(u32)WS_TABSTOP;         /* Tab goes to the one chosen */
        return 0;
    case BM_GETSTATE: return b->state & 15;
    case BM_SETSTATE: set_state(h, PUSHED, wparam ? PUSHED : 0); return 0;
    case BM_SETSTYLE: w->style = (w->style & ~15u) | (wparam & 15); if (lparam) ce_InvalidateRect(h, 0, 0); return 0;
    case BM_CLICK: set_state(h, 0, PUSHED); set_state(h, PUSHED, 0); clicked(h); return 0;
    case BM_GETIMAGE: return b->image;
    case BM_SETIMAGE: { u32 was = b->image; b->image = lparam; ce_InvalidateRect(h, 0, 0); return was; }
    default: return ce_DefWindowProcW(h, message, wparam, lparam);
    }
}

/* ---- STATIC ---- */

enum { SS_LEFT, SS_CENTER, SS_RIGHT, SS_ICON, SS_BLACKRECT, SS_WHITEFRAME = 9, SS_SIMPLE = 11, SS_LEFTNOWORDWRAP, SS_OWNERDRAW, SS_BITMAP, SS_ETCHEDHORZ = 16,
       SS_ETCHEDFRAME = 18, SS_NOPREFIX = 0x80, SS_NOTIFY = 0x100, SS_CENTERIMAGE = 0x200, SS_SUNKEN = 0x1000 };
enum { STM_SETICON = 0x170, STM_GETICON, STM_SETIMAGE, STM_GETIMAGE };

static u32 type_of(const window_t *w) { return w->style & 31; }
static void image_size(u32 image, bool icon, int32_t *w, int32_t *h) {
    u32 info[5] = { 0 }, b[6] = { 0 };
    *w = *h = 0;
    if (!image) return;
    if (icon) { if (!ce_GetIconInfo(image, P(info))) return; ce_GetObjectW(info[3], 24, P(b)); if (info[4]) ce_DeleteObject(info[4]); ce_DeleteObject(info[3]); }
    else ce_GetObjectW(image, 24, P(b));
    *w = (int32_t)b[1];
    *h = (int32_t)b[2];
}
static u32 set_image(u32 h, u32 image) {
    window_t *w = window_of(h);
    u32 was = data(w)->image;
    int32_t iw, ih;
    data(w)->image = image;
    image_size(image, type_of(w) == SS_ICON, &iw, &ih);
    if (iw && !(w->style & SS_CENTERIMAGE)) ce_SetWindowPos(h, 0, 0, 0, iw + w->rc.r - w->rc.l - (w->client.r - w->client.l), ih + w->rc.b - w->rc.t - (w->client.b - w->client.t), 0x16);
    if (window_of(h)) control_redraw(h);
    return was;
}
u32 ce_CreateCompatibleDC(u32 like);
u32 ce_DeleteDC(u32 h);
u32 ce_BitBlt(u32 hdc, int32_t x, int32_t y, int32_t w, int32_t h, u32 from, int32_t sx, int32_t sy, u32 rop);
static void draw_static(u32 h, u32 hdc) {
    u32 brush = control_colors(h, hdc, WM_CTLCOLORSTATIC);
    window_t *w = window_of(h);
    dc_t *d = gdi_dc(hdc);
    if (!w || !d || !brush) return;
    rect_t r = control_rect(w);
    u32 t = type_of(w), image = data(w)->image;
    if (data(w)->font) ce_SelectObject(hdc, data(w)->font);
    if (t == SS_OWNERDRAW) { gwe_send(w->parent->h, WM_DRAWITEM, w->id, P(&((drawitem_t){ .type = ODT_STATIC, .id = w->id, .action = ODA_DRAWENTIRE, .hwnd = h, .hdc = hdc, .r = r }))); return; }
    if (t >= SS_BLACKRECT && t <= SS_WHITEFRAME) {
        static const u32 rgb[3] = { 0, 0x808080, 0xffffff };
        gdi_fill(d, &r, rgb[(t - SS_BLACKRECT) % 3]);
        if (t > 6) ce_FillRect(hdc, P(&(rect_t){ 1, 1, r.r - 1, r.b - 1 }), brush);
        return;
    }
    ce_FillRect(hdc, P(&r), brush);
    if (t >= SS_ETCHEDHORZ && t <= SS_ETCHEDFRAME) { ce_DrawEdge(hdc, P(&r), 6, t == 16 ? 2 : t == 17 ? 1 : BF_RECT); return; }
    if (t == SS_ICON || t == SS_BITMAP) {
        int32_t iw, ih, x = 0, y = 0;
        image_size(image, t == SS_ICON, &iw, &ih);
        if (!iw) return;
        if (w->style & SS_CENTERIMAGE) { x = (r.r - iw) / 2; y = (r.b - ih) / 2; }
        if (t == SS_ICON) { ce_DrawIconEx(hdc, x, y, image, iw, ih, 0, 0, 3); return; }
        u32 m = ce_CreateCompatibleDC(hdc), was = ce_SelectObject(m, image);
        ce_BitBlt(hdc, x, y, iw, ih, m, 0, 0, 0xcc0020);
        ce_SelectObject(m, was);
        ce_DeleteDC(m);
        return;
    }
    u32 flags = (t == SS_CENTER ? DT_CENTER : t == SS_RIGHT ? DT_RIGHT : 0) | (t <= SS_RIGHT ? DT_WORDBREAK : t == SS_SIMPLE ? DT_SINGLELINE : 0) | (w->style & SS_NOPREFIX ? DT_NOPREFIX : 0) | DT_EXPANDTABS;
    if (w->style & SS_CENTERIMAGE) flags = (flags & ~(u32)DT_WORDBREAK) | DT_SINGLELINE | DT_VCENTER;
    if (w->text) control_text(hdc, w->text, ~0u, &r, flags, w->style & WS_DISABLED);
}
u32 static_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    window_t *w = window_of(h);
    if (!w) return 0;
    button_t *b = data(w);
    switch (message) {
    case WM_CREATE: {
        const create_t *c = G(const create_t, lparam);
        const WCHAR *name = c->title >> 16 ? G(const WCHAR, c->title) : NULL;
        u32 t = type_of(w), id = name && *name == 0xffff ? name[1] : name && *name ? c->title : 0;
        if (w->style & SS_SUNKEN) { w->ex |= WS_EX_STATICEDGE; ce_SetWindowPos(h, 0, 0, 0, 0, 0, 0x37); }
        if ((t == SS_ICON || t == SS_BITMAP) && id) { u32 image = t == SS_ICON ? ce_LoadIconW(c->instance, id) : ce_LoadBitmapW(c->instance, id); if (image) set_image(h, image); }
        return 0;
    }
    case WM_NCHITTEST: return w->style & SS_NOTIFY ? HTCLIENT : (u32)HTTRANSPARENT;
    case WM_GETDLGCODE: return DLGC_STATIC;
    case WM_SETFONT: b->font = gwe_get(wparam, OBJ_FONT) ? wparam : 0; if (lparam) control_redraw(h); return 0;
    case WM_GETFONT: return b->font;
    case WM_SETTEXT: { u32 r = ce_DefWindowProcW(h, message, wparam, lparam); control_redraw(h); return r; }
    case WM_ENABLE: control_redraw(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        paint_t ps;
        u32 hdc = wparam ? wparam : ce_BeginPaint(h, P(&ps));
        draw_static(h, hdc);
        if (!wparam) ce_EndPaint(h, P(&ps));
        return 0;
    }
    case WM_LBUTTONDOWN: if (w->style & SS_NOTIFY) control_notify(h, 0); return 0;      /* STN_CLICKED, STN_DBLCLK */
    case WM_LBUTTONDBLCLK: if (w->style & SS_NOTIFY) control_notify(h, 1); return 0;
    case STM_SETICON: return set_image(h, wparam);
    case STM_SETIMAGE: return set_image(h, lparam);
    case STM_GETICON: case STM_GETIMAGE: return b->image;
    default: return ce_DefWindowProcW(h, message, wparam, lparam);
    }
}
