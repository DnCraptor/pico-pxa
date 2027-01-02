/*
 * pico-pxa: the keyboard and the mouse for a program with windows.
 * SPDX-License-Identifier: MIT
 *
 * All this runs in a timer's interrupt (main.c).
 */
#include <stdio.h>

#include "frank/input.h"
#include "pico/stdlib.h"

#include "gwe.h"
#include "input.h"
#include "network.h"
#include "screen.h"
#include "usb.h"

bool input_nes_mouse, input_numpad_mouse;
uint32_t input_mouse_speed = 4;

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

/* Bits by usage: what the program has seen pressed; what is held and not its (input_not_its()) */
static uint32_t its[8], not_its[8];
static void set(uint32_t *bits, uint8_t hid, bool on) {
    if (on) bits[hid / 32] |= 1u << hid % 32; else bits[hid / 32] &= ~(1u << hid % 32);
}
static bool has(const uint32_t *bits, uint8_t hid) { return bits[hid / 32] >> hid % 32 & 1; }

const uint32_t plat_input_wait = ~0u;
void plat_input_poll(void) { }

/* A USB keyboard does not repeat a held key, one at PS/2 does */
static struct { uint8_t hid; uint32_t due; } held;
static void repeat(void) {
    if (!held.hid || (int32_t)(plat_ticks() - held.due) < 0) return;
    held.due = plat_ticks() + 33;
    ce_input_key(key_of(held.hid), true);
}
static void hold(uint8_t hid, bool down) {
    if (down && held.hid != hid && usb_key_held(hid)) { held.hid = hid; held.due = plat_ticks() + 500; }
    else if (down || held.hid == hid) held.hid = 0;
}

/* ---- a pad as keys: those of GXGetDefaultKeys (src/ce/gx.c) ---- */

static const struct { uint16_t pad; uint8_t vk; } pad_keys[] = {
    { FRANK_PAD_LEFT, 0x25 }, { FRANK_PAD_UP, 0x26 }, { FRANK_PAD_RIGHT, 0x27 }, { FRANK_PAD_DOWN, 0x28 },
    { FRANK_PAD_EAST, 0x0d }, { FRANK_PAD_SOUTH, 0x20 },        /* A: Enter, B: space */
    { FRANK_PAD_SELECT, 0x09 }, { FRANK_PAD_START, 0x1b },      /* Tab, Escape */
    { FRANK_PAD_NORTH, 0xc1 }, { FRANK_PAD_WEST, 0xc2 }, { FRANK_PAD_L1, 0xc3 }, { FRANK_PAD_R1, 0xc4 },   /* SNES's X, Y: a Pocket PC's buttons */
};
#define PAD_MOUSE (FRANK_PAD_LEFT | FRANK_PAD_UP | FRANK_PAD_RIGHT | FRANK_PAD_DOWN | FRANK_PAD_EAST | FRANK_PAD_SOUTH)
static uint32_t pad_its, pad_not_its;           /* buttons */

static void pad_to(uint32_t pad) {
    static uint32_t last, due;                  /* the last one pressed repeats as a keyboard's */
    uint32_t now = plat_ticks();
    for (uint32_t i = 0; i < count_of(pad_keys); i++) {
        uint32_t bit = pad_keys[i].pad;
        if (!((pad ^ pad_its) & bit)) continue;
        ce_input_key(pad_keys[i].vk, pad & bit);
        if (pad & bit) { last = i; due = now + 500; }
    }
    pad_its = pad;
    if (!(pad & pad_keys[last].pad) || (int32_t)(now - due) < 0) return;
    due = now + 33;
    ce_input_key(pad_keys[last].vk, true);
}
static void pad(void) {
    uint32_t now = frank_input_pad(0);
    pad_not_its &= now;
    now &= ~pad_not_its;
    pad_to(input_nes_mouse ? now & ~PAD_MOUSE : now);
}

/* ---- the mouse, and what stands in for one: murm386's NumPad Mouse and NES Mouse ---- */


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
        uint32_t pad = frank_input_pad(0) & ~pad_not_its;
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
    screen_way(&dx, &dy);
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
    for (uint32_t i = 0; i < count_of(its); i++) its[i] = not_its[i] = 0;
    pad_its = 0;
    pad_not_its = ~0u;                          /* the first look takes away those not held */
}

void input_pause(void) {
    if (screen_on()) {
        for (uint32_t hid = 0; hid < 256; hid++) if (has(its, hid)) { ce_input_key(key_of(hid), false); set(not_its, hid, true); }
        pad_to(0);
        if (buttons | emulated) ce_input_mouse(0, 0, 0, 0);
    }
    for (uint32_t i = 0; i < sizeof keypad; i++) if (as_mouse >> i & 1) set(not_its, KP_ENTER + i, true);
    for (uint32_t i = 0; i < count_of(its); i++) its[i] = 0;
    as_mouse = as_key = buttons = emulated = 0;
    numlock_held = false;
    held.hid = 0;
}
void input_not_its(uint8_t hid, bool down) { set(not_its, hid, down); }
void input_resume(void) {
    int dx, dy, wheel;
    uint8_t now;
    frank_input_mouse(&dx, &dy, &wheel, &now);  /* its way under the menus */
    pad_not_its = ~0u;
}

void input_key(uint8_t hid, bool down) {
    if (has(not_its, hid)) { if (!down) set(not_its, hid, false); return; }
    if (!screen_on() || !key_of(hid) || keypad_mouse(hid, down)) return;
    set(its, hid, down);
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
        int slower = usb_mouse() ? 3 : 1;       /* such mice are at 800 dots per inch and more */
        buttons = now;
        dx = scaled(&left.x, dx, slower);
        dy = scaled(&left.y, -dy, slower);      /* murr has it upwards */
        screen_way(&dx, &dy);
        ce_input_mouse(dx, dy, wheel, buttons | emulated);
    }
    repeat();
    emulate();
    pad();
}

bool input_no_nespad;

/* ---- murr's PS/2 driver: see ps2_mouse.h ---- */

#if defined(FRANK_HAS_PS2) && !FRANK_NO_PS2
#include "ps2.h"

bool murr_ps2_init(PIO pio, uint keyboard, uint mouse);
bool murr_ps2_mouse_init_device(void);

bool ps2_init(PIO pio, uint keyboard, uint mouse) { return murr_ps2_init(pio, keyboard, network_takes(mouse) ? keyboard : mouse); }     /* the same pin: no mouse */
#define IS_MOUSE(pin) ((pin) - FRANK_PS2_MOUSE_CLK < 2u)
#define MOUSE_IS_AT(a, b, c) (IS_MOUSE(a) || IS_MOUSE(b) || IS_MOUSE(c))
bool ps2_mouse_init_device(void) {
    if (network_takes(FRANK_PS2_MOUSE_CLK)) return false;
    bool there = murr_ps2_mouse_init_device();
    printf("PS/2 mouse: %s\n", there ? "yes" : "no");
#ifdef FRANK_NESPAD_CLK
    if (there && MOUSE_IS_AT(FRANK_NESPAD_CLK, FRANK_NESPAD_LATCH, FRANK_NESPAD_DATA)) {        /* M1: one or the other; murr starts the pad next */
        input_no_nespad = true;
        frank_input_set_nespad(false);
    }
#endif
    return there;
}
#endif
