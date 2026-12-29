/*
 * pico-pxa: GAPI, the way games get at the screen on a Pocket PC: gx.dll, as native code. A program
 * finds it by its import or by LoadLibrary(); a gx.dll of its own on the card is not looked at.
 * The names are those that Microsoft's C++ compiler gives them.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "gwe_api.h"

typedef uint32_t u32;

enum { FORMAT_565 = 0x80 };                     /* kfDirect565 */

static u32 gx_open(u32 h, u32 flags) {
    (void)flags;
    if (!gwe_start()) return 0;
    gwe_painter(h);
    return 1;
}
static u32 gx_close(void) { gwe_painter(0); return 1; }
static u32 gx_yes(void) { return 1; }
static u32 gx_no(void) { return 0; }
static u32 gx_begin(void) { return gwe_start() ? (u32)(uintptr_t)gdi_screen.bits : 0; }
static u32 gx_properties(u32 to) {              /* structures come back through a pointer in r0 */
    int32_t w, h;
    plat_screen_size(&w, &h);
    struct { u32 w, h; int32_t x, y; u32 bpp, format; } *p = G(void, to);
    p->w = (u32)w; p->h = (u32)h;
    p->x = 2; p->y = w * 2;
    p->bpp = 16; p->format = FORMAT_565;
    return to;
}
static u32 gx_keys(u32 to, u32 options) {       /* the arrows, then A, B, C, Start: Enter, space, Tab, Escape */
    static const uint8_t vk[8] = { 0x26, 0x28, 0x25, 0x27, 0x0d, 0x20, 0x09, 0x1b };
    struct { uint16_t vk; point_t at; } *k = G(void, to);
    (void)options;
    for (u32 i = 0; i < 8; i++) { k[i].vk = vk[i]; k[i].at = (point_t){ 0, 0 }; }
    return to;
}

static const struct { const char *name; void (*fn)(void); } exports[] = {
#define X(name, fn) { name, (void (*)(void))(fn) }
    X("?GXOpenDisplay@@YAHPAUHWND__@@K@Z", gx_open), X("?GXCloseDisplay@@YAHXZ", gx_close),
    X("?GXBeginDraw@@YAPAXXZ", gx_begin), X("?GXEndDraw@@YAHXZ", gx_yes),
    X("?GXOpenInput@@YAHXZ", gx_yes), X("?GXCloseInput@@YAHXZ", gx_yes),
    X("?GXGetDisplayProperties@@YA?AUGXDisplayProperties@@XZ", gx_properties), X("?GXGetDefaultKeys@@YA?AUGXKeyList@@H@Z", gx_keys),
    X("?GXSuspend@@YAHXZ", gx_yes), X("?GXResume@@YAHXZ", gx_yes), X("?GXIsDisplayDRAMBuffer@@YAHXZ", gx_no), X("?GXSetViewport@@YAHKKKK@Z", gx_yes),
#undef X
};
u32 ce_gx_proc(const char *name) {
    for (u32 i = 0; i < sizeof exports / sizeof *exports; i++) if (!strcmp(name, exports[i].name)) return (u32)(uintptr_t)exports[i].fn;
    return 0;
}

/* ExtEscape(GETGXINFO): what a gx.dll that a program brings along asks the display's driver */
bool gx_info(u32 bytes, u32 to) {
    struct { int32_t version; u32 pixels, stride, w, h, bpp, format; } *i = G(void, to);
    if (bytes < sizeof *i || !to || i->version != 100) return false;
    i->pixels = (u32)(uintptr_t)gdi_screen.bits;
    i->stride = (u32)gdi_screen.stride;
    i->w = (u32)gdi_screen.w; i->h = (u32)gdi_screen.h;
    i->bpp = 16; i->format = FORMAT_565;
    return true;
}
