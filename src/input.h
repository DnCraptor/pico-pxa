/*
 * pico-pxa: the keyboard and the mouse for a program with windows.
 * SPDX-License-Identifier: MIT
 */
#ifndef INPUT_H
#define INPUT_H

#include <stdbool.h>
#include <stdint.h>

/* While a program runs: a key, by its HID usage; what the mouse has done. */
void input_key(uint8_t hid, bool down);
void input_mouse(void);
/* The program has got the screen: what was held before it is not its. */
void input_start(void);
/* The program stands still for the menus: it sees all released. A key meanwhile, and what is still
 * held when it goes on, is not its until the next press. */
void input_pause(void);
void input_not_its(uint8_t hid, bool down);
void input_resume(void);

/* The settings (Win+F11), as murm386's: a pad's cross and B, A as a mouse, else they are keys; the
 * numeric keypad as one while NumLock is off; the speed of every mouse, 0 to 8, 4: as it comes. */
extern bool input_nes_mouse, input_numpad_mouse;
extern bool input_no_nespad;                    /* a PS/2 mouse has its pins */
extern uint32_t input_mouse_speed;

#endif
