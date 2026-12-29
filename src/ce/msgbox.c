/*
 * pico-pxa: MessageBox: a window with a text and buttons, until there are dialogs and controls.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "gwe_api.h"

typedef uint32_t u32;

enum { IDOK = 1, IDCANCEL, IDABORT, IDRETRY, IDIGNORE, IDYES, IDNO };
enum { MARGIN = 10, BUTTON_W = 64, BUTTON_H = 22 };
typedef struct { u32 text, buttons, at, result; int32_t w, h; } box_t;           /* buttons: a digit each, the first is the lowest */

static rect_t button(const box_t *b, u32 i) {
    u32 n = b->buttons > 0xff ? 3 : b->buttons > 0xf ? 2 : 1;
    int32_t x = (b->w - (int32_t)n * (BUTTON_W + 8) + 8) / 2 + (int32_t)i * (BUTTON_W + 8), y = b->h - MARGIN - BUTTON_H;
    return (rect_t){ x, y, x + BUTTON_W, y + BUTTON_H };
}
static void paint(u32 h, box_t *b) {
    static const WCHAR *const names[8] = { u"", u"OK", u"Cancel", u"Abort", u"Retry", u"Ignore", u"Yes", u"No" };
    u32 ps[16], hdc = ce_BeginPaint(h, (u32)(uintptr_t)ps);
    rect_t r = { MARGIN, MARGIN, b->w - MARGIN, b->h - MARGIN - BUTTON_H };
    ce_SetBkMode(hdc, 1);
    ce_DrawTextW(hdc, b->text, ~0u, (u32)(uintptr_t)&r, 0x10 | 0x800);           /* DT_WORDBREAK, DT_NOPREFIX */
    for (u32 i = 0; b->buttons >> (i * 4) & 15; i++) {
        rect_t k = button(b, i), in = { k.l + 4, k.t + 3, k.r - 4, k.b - 3 };
        ce_DrawEdge(hdc, (u32)(uintptr_t)&k, 5, 0xf | 0x800);   /* EDGE_RAISED, BF_RECT, BF_MIDDLE */
        ce_DrawTextW(hdc, (u32)(uintptr_t)names[b->buttons >> (i * 4) & 15], ~0u, (u32)(uintptr_t)&k, 1 | 4 | 0x20);
        if (i == b->at) ce_DrawFocusRect(hdc, (u32)(uintptr_t)&in);
    }
    ce_EndPaint(h, (u32)(uintptr_t)ps);
}
static u32 proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    window_t *w = window_of(h);
    box_t *b = w ? (box_t *)(uintptr_t)w->user : NULL;
    u32 n = 0;
    if (!b) return ce_DefWindowProcW(h, message, wparam, lparam);
    while (b->buttons >> (n * 4) & 15) n++;
    switch (message) {
    case WM_PAINT: paint(h, b); return 0;
    case WM_CLOSE: b->result = n == 1 ? IDOK : IDCANCEL; return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONUP:
        for (u32 i = 0; i < n; i++) {
            rect_t r = button(b, i);
            if (!rect_has(&r, (int16_t)lparam, (int16_t)(lparam >> 16))) continue;
            if (message == WM_LBUTTONUP && b->at == i) b->result = b->buttons >> (i * 4) & 15;
            b->at = i;
            ce_InvalidateRect(h, 0, 0);
        }
        return 0;
    case WM_KEYDOWN:
        if (wparam == 0x0d || wparam == ' ') b->result = b->buttons >> (b->at * 4) & 15;
        else if (wparam == 0x1b) b->result = n == 1 ? IDOK : IDCANCEL;
        else if (wparam == 0x25 || wparam == 0x26) b->at = (b->at + n - 1) % n;
        else if (wparam == 0x27 || wparam == 0x28 || wparam == 9) b->at = (b->at + 1) % n;
        else return 0;
        ce_InvalidateRect(h, 0, 0);
        return 0;
    default: return ce_DefWindowProcW(h, message, wparam, lparam);
    }
}

u32 ce_MessageBoxW(u32 owner, u32 text, u32 title, u32 type) {
    static const uint16_t sets[6] = { IDOK, IDOK | IDCANCEL << 4, IDABORT | IDRETRY << 4 | IDIGNORE << 8, IDYES | IDNO << 4 | IDCANCEL << 8, IDYES | IDNO << 4, IDRETRY | IDCANCEL << 4 };
    char line[200];
    if (title && ce_to_utf8(line, sizeof line - 3, G(const WCHAR, title)) != ~0u) { strcat(line, ": "); plat_debug(line); }    /* for the log */
    if (text && ce_to_utf8(line, sizeof line, G(const WCHAR, text)) != ~0u) plat_debug(line);
    plat_debug("\n");
    if (!gwe_start()) return IDOK;

    static const WCHAR name[] = u"#pxa-box";
    struct { u32 style, proc, extra[2], instance, icon, cursor, background, menu, name; } c = { 0, (u32)(uintptr_t)proc, { 0, 0 }, 0, 0, 0, 16, 0, (u32)(uintptr_t)name };
    ce_RegisterClassW((u32)(uintptr_t)&c);                      /* it may be there already */
    box_t b = { .text = text ? text : (u32)(uintptr_t)u"", .buttons = sets[(type & 15) < 6 ? type & 15 : 0], .at = type >> 8 & 3 };
    u32 n = b.buttons > 0xff ? 3 : b.buttons > 0xf ? 2 : 1, hdc = ce_GetDC(0);
    int32_t least = (int32_t)n * (BUTTON_W + 8) - 8, most = gdi_screen.w - 2 * MARGIN - 16;
    rect_t r = { 0, 0, most, 0 };
    if (b.at >= n) b.at = 0;
    ce_DrawTextW(hdc, b.text, ~0u, (u32)(uintptr_t)&r, 0x400 | 0x10 | 0x800);
    ce_ReleaseDC(0, hdc);
    b.w = (r.r > least ? r.r : least) + 2 * MARGIN;
    b.h = r.b + 3 * MARGIN + BUTTON_H;
    const u32 style = (u32)WS_POPUP | WS_CAPTION | WS_SYSMENU;
    r = (rect_t){ 0, 0, b.w, b.h };
    ce_AdjustWindowRectEx((u32)(uintptr_t)&r, style, 0, 0);
    int32_t w = r.r - r.l, hh = r.b - r.t;
    window_t *o = owner ? window_of(owner) : NULL;
    u32 boss = o ? window_root(o)->h : 0;
    bool was = boss && !(window_root(o)->style & WS_DISABLED);
    u32 h = ce_CreateWindowExW(0, (u32)(uintptr_t)name, title, style, (gdi_screen.w - w) / 2, (gdi_screen.h - hh) / 2, w, hh, boss, 0, 0, 0);
    if (!h) return 0;
    window_of(h)->user = (u32)(uintptr_t)&b;
    if (was) ce_EnableWindow(boss, 0);
    ce_ShowWindow(h, 5);
    msg_t m;
    while (!b.result && window_of(h)) {
        if (!ce_GetMessageW((u32)(uintptr_t)&m, 0, 0, 0)) { ce_PostQuitMessage(m.wparam); break; }
        ce_TranslateMessage((u32)(uintptr_t)&m);
        ce_DispatchMessageW((u32)(uintptr_t)&m);
    }
    if (was && window_of(boss)) ce_EnableWindow(boss, 1);
    if (window_of(h)) { window_of(h)->user = 0; ce_DestroyWindow(h); }
    return b.result ? b.result : IDCANCEL;
}
