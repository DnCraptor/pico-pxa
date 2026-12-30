/*
 * pico-pxa: the windows of the Win keys, as in murm386: Win+F10 the card as the computer's disk,
 * Win+F11 the settings, Win+F12 the devices.
 * SPDX-License-Identifier: MIT
 */
#ifndef UI_H
#define UI_H

#include <stdbool.h>

#include "frank/input.h"

/* The settings from the card, before the picture starts: clocks and the video output. */
void ui_settings_load(void);
/* A key pressed: true when it was the windows' and not the command line's. */
bool ui_key(const frank_key_t *key);
/* From the main loop. */
void ui_poll(void);
/* A program chosen in the devices' window, as "run" takes it; NULL: none. */
const char *ui_program(void);
/* While a program has core 0, from a timer's interrupt: the keys and the mouse go to it;
 * Ctrl+Alt+Del restarts, and a Win key stops the program for ui_over_program(). */
void ui_poll_running(void);
bool ui_waits(void);                    /* such a key was pressed */
/* The program stands still: the window that is wanted, until it is closed. true: end the program. */
bool ui_over_program(void);

#endif
