/*
 * pico-pxa: the keyboard and the mouse for a program with windows.
 * SPDX-License-Identifier: MIT
 *
 * From PS/2 all this runs in a timer's interrupt (main.c); murr's USB host is not for interrupts:
 * there the program's own calls for messages look at it.
 */
#include <stdio.h>

#include "frank/input.h"
#include "frank/platform.h"
#include "pico/stdlib.h"

#include "gwe.h"
#include "input.h"
#include "screen.h"
#include "ui.h"

/* CE's virtual keys for the HID usages from 0x04 (A) to 0x65 (the menu key), then from 0xe0 */
static const uint8_t vk[] = {
    'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z',
    '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', 0x0d, 0x1b, 0x08, 0x09, 0x20,
    0xbd, 0xbb, 0xdb, 0xdd, 0xdc, 0xdc, 0xba, 0xde, 0xc0, 0xbc, 0xbe, 0xbf, 0x14,      /* - = [ ] \ # ; ' ` , . / Caps */
    0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b,             /* F1 to F12 */
    0x2c, 0x91, 0x13, 0x2d, 0x24, 0x21, 0x2e, 0x23, 0x22, 0x27, 0x25, 0x28, 0x26,       /* Print, Scroll, Pause, Insert ... Up */
    0x90, 0x6f, 0x6a, 0x6d, 0x6b, 0x0d, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x60, 0x6e,       /* the keypad */
    0xe2, 0x5d,
}, vk_modifiers[] = { 0xa2, 0xa0, 0xa4, 0x5b, 0xa3, 0xa1, 0xa5, 0x5c };
_Static_assert(sizeof vk == 0x65 - 0x04 + 1, "a key is missing");

static uint32_t key_of(uint8_t hid) {
    return hid >= 0xe0 && hid < 0xe8 ? vk_modifiers[hid - 0xe0] : hid >= 4 && hid < 4 + sizeof vk ? vk[hid - 4] : 0;
}

#if FRANK_USB_HOST
/* A USB keyboard does not repeat a held key, one at PS/2 does */
static struct { uint8_t hid; uint32_t due; } held;
static void repeat(void) {
    if (!held.hid || (int32_t)(plat_ticks() - held.due) < 0) return;
    held.due = plat_ticks() + 33;
    ce_input_key(key_of(held.hid), true);
}
static void hold(uint8_t hid, bool down) {
    if (!down) { if (held.hid == hid) held.hid = 0; }
    else if (held.hid == hid) held.hid = 0;     /* it does itself */
    else { held.hid = hid; held.due = plat_ticks() + 500; }
}

enum { EVERY = 8, MOUSE_SLOWER = 3 };           /* ms; such mice are at 800 dots per inch and more */
const uint32_t plat_input_wait = EVERY;
void plat_input_poll(void) {
    static uint32_t last;
    if (plat_ticks() - last < EVERY) return;
    last = plat_ticks();
    ui_poll_running();
    if (screen_on()) repeat();
}
#else
#define hold(hid, down) ((void)0)
enum { MOUSE_SLOWER = 1 };
const uint32_t plat_input_wait = ~0u;
void plat_input_poll(void) { }
#endif

void input_key(uint8_t hid, bool down) {
    if (!screen_on() || !key_of(hid)) return;
    hold(hid, down);
    ce_input_key(key_of(hid), down);
}

void input_mouse(void) {
    static int left_x, left_y;                  /* what was too little for a pixel */
    int dx, dy, wheel;
    uint8_t buttons;
    if (!frank_input_mouse(&dx, &dy, &wheel, &buttons) || !screen_on()) return;
    left_x += dx;
    left_y -= dy;                               /* murr has it upwards */
    dx = left_x / MOUSE_SLOWER;
    dy = left_y / MOUSE_SLOWER;
    left_x -= dx * MOUSE_SLOWER;
    left_y -= dy * MOUSE_SLOWER;
    ce_input_mouse(dx, dy, FRANK_USB_HOST ? wheel : -wheel, buttons);   /* at PS/2 towards the user is positive */
}

/* ---- murr's PS/2 driver: see ps2_mouse.h ---- */

#if defined(FRANK_HAS_PS2) && !FRANK_NO_PS2
#include "ps2.h"

bool murr_ps2_init(PIO pio, uint kbd, uint mouse);
bool murr_ps2_mouse_init_device(void);

/* A mouse's pin may be the PSRAM's chip select (GPIO0 on M2): then the keyboard only, as if the
 * board had no other port */
bool ps2_init(PIO pio, uint kbd, uint mouse) {
    uint cs = frank_psram_cs();
    if (cs == mouse || cs == mouse + 1) mouse = kbd;
    return murr_ps2_init(pio, kbd, mouse);
}
bool ps2_mouse_init_device(void) {
    bool there = murr_ps2_mouse_init_device();
    printf("PS/2 mouse: %s\n", there ? "yes" : "no");
    return there;
}
#endif
