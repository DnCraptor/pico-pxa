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

/* ---- the mouse, and what stands in for one: murm386's NumPad Mouse and NES Mouse ---- */

bool input_nes_mouse, input_numpad_mouse;
uint32_t input_mouse_speed = 4;

typedef struct { int x, y; } left_t;            /* what was too little for a pixel */
static uint32_t buttons, emulated;              /* those held: the mouse's, the others' */

static int scaled(int *left, int delta, int slower) {
    static const uint8_t mul[] = { 1, 1, 1, 2, 1, 3, 2, 3, 4 }, div[] = { 4, 3, 2, 3, 1, 2, 1, 1, 1 };
    slower *= div[input_mouse_speed];
    *left += delta * mul[input_mouse_speed];
    int whole = *left / slower;
    *left -= whole * slower;
    return whole;
}

enum { GO_LEFT = 1, GO_RIGHT = 2, GO_UP = 4, GO_DOWN = 8, BUTTONS = 4 /* the bit of the left one */, B_LEFT = 1 << BUTTONS, B_RIGHT = 2 << BUTTONS };
enum { KP_NUMLOCK = 0x53, KP_ENTER = 0x58, KP_0 = 0x62 };
static const uint8_t keypad[] = {               /* Enter, 1 to 9, 0 */
    B_LEFT, GO_LEFT | GO_DOWN, GO_DOWN, GO_RIGHT | GO_DOWN, GO_LEFT, GO_DOWN, GO_RIGHT, GO_LEFT | GO_UP, GO_UP, GO_RIGHT | GO_UP, B_RIGHT,
};
_Static_assert(sizeof keypad == KP_0 - KP_ENTER + 1, "a key is missing");
static uint32_t as_mouse, as_key;               /* the keypad's keys held, by where their press went */
static bool numlock, numlock_held;

/* A pixel at once, then a step every 20 ms: a pixel each, and from 100 ms on longer by a quarter
 * each time, up to 8 */
static void emulate(void) {
    enum { PERIOD = 20, HOLD = 5, SLOWEST = 4, FASTEST = 32 };
    static uint32_t due, steps, step;
    static left_t left;
    uint32_t held = 0, now = plat_ticks();
    for (uint32_t i = 0; i < sizeof keypad; i++) if (as_mouse >> i & 1) held |= keypad[i];
    if (input_nes_mouse) {
        static const struct { uint16_t pad; uint8_t does; } map[] = { { FRANK_PAD_LEFT, GO_LEFT }, { FRANK_PAD_RIGHT, GO_RIGHT },
            { FRANK_PAD_UP, GO_UP }, { FRANK_PAD_DOWN, GO_DOWN }, { FRANK_PAD_SOUTH, B_LEFT }, { FRANK_PAD_EAST, B_RIGHT } };   /* B and A */
        uint32_t pad = frank_input_pad(0);
        for (uint32_t i = 0; i < count_of(map); i++) if (pad & map[i].pad) held |= map[i].does;
    }
    int x = !!(held & GO_RIGHT) - !!(held & GO_LEFT), y = !!(held & GO_DOWN) - !!(held & GO_UP), dx = 0, dy = 0;
    if (!x && !y) {
        steps = 0;
        left = (left_t){ 0, 0 };
    } else if (!steps || (int32_t)(now - due) >= 0) {
        if (!steps) { step = SLOWEST; due = now; }
        if (++steps > HOLD && step < FASTEST) step++;
        due = now - due < PERIOD ? due + PERIOD : now + PERIOD;
        dx = scaled(&left.x, x * (int)step, SLOWEST);
        dy = scaled(&left.y, y * (int)step, SLOWEST);
    }
    held >>= BUTTONS;
    if (!dx && !dy && held == emulated) return;
    emulated = held;
    ce_input_mouse(dx, dy, 0, buttons | emulated);
}

/* True: the key was the mouse's. The press decides, and the release goes the same way, whatever
 * NumLock is by then. */
static bool keypad_mouse(uint8_t hid, bool down) {
    if (hid == KP_NUMLOCK) {
        if (down && !numlock_held) numlock = !numlock;
        numlock_held = down;
    }
    if (hid < KP_ENTER || hid > KP_0) return false;
    uint32_t bit = 1u << (hid - KP_ENTER);
    if (down && !((as_mouse | as_key) & bit)) *(input_numpad_mouse && !numlock ? &as_mouse : &as_key) |= bit;
    bool ours = as_mouse & bit;
    if (!down) { as_mouse &= ~bit; as_key &= ~bit; }
    if (ours) emulate();                        /* now: a click may be over by the next look */
    return ours;
}

void input_start(void) {
    as_mouse = as_key = buttons = emulated = 0;
    numlock = numlock_held = false;             /* as in GetKeyState */
}

void input_key(uint8_t hid, bool down) {
    if (!screen_on() || !key_of(hid) || keypad_mouse(hid, down)) return;
    hold(hid, down);
    ce_input_key(key_of(hid), down);
}

void input_mouse(void) {
    static left_t left;
    int dx, dy, wheel;
    uint8_t now;
    bool news = frank_input_mouse(&dx, &dy, &wheel, &now);
    if (!screen_on()) return;
    if (news) {
        buttons = now;
        dx = scaled(&left.x, dx, MOUSE_SLOWER);
        dy = scaled(&left.y, -dy, MOUSE_SLOWER);        /* murr has it upwards */
        ce_input_mouse(dx, dy, FRANK_USB_HOST ? wheel : -wheel, buttons | emulated);     /* at PS/2 towards the user is positive */
    }
    emulate();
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
