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

#endif
