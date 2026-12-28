/*
 * pico-pxa: the monitor and the keyboard as one more console, next to the USB one.
 * SPDX-License-Identifier: MIT
 */
#ifndef TERMINAL_H
#define TERMINAL_H

/* Before frank_init(): what stdio prints from now on is kept for the screen. */
void terminal_init(void);
/* After frank_init(): the picture, on core 1, and the keyboard. */
void terminal_start(void);
/* From the main loop: the line being typed. Enter gives it to frank_console_poll() as a
 * command, "~C line~". */
void terminal_poll(void);

#endif
