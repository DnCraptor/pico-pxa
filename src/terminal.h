/*
 * pico-pxa: the monitor and the keyboard as one more console, next to the USB one.
 * SPDX-License-Identifier: MIT
 */
#ifndef TERMINAL_H
#define TERMINAL_H

#include <stdint.h>

/* Core 1's lines, of the text or of a program's screen: 640 bytes each */
extern uint8_t terminal_lines[4][640];

/* Before frank_init(): what stdio prints from now on is kept for the screen. */
void terminal_init(void);
/* After frank_init(): the picture, on core 1, and the keyboard. */
void terminal_start(void);
/* From the main loop: the line being typed. Enter gives it to frank_console_poll() as a
 * command, "~C line~". */
void terminal_poll(void);

/* A window over the text, in the middle of the screen: its rows, the frame's two with them; 0
 * closes it. The text below goes on as if it were not there. Over a program's screen, screen.c asks
 * for the window's lines, of the 480: 640 pixels in the terminal's palette, or NULL. */
const uint8_t *terminal_window(uint32_t y);
enum { WINDOW_COLS = 64, WINDOW_ROWS = 22 };
typedef enum { ST_CONSOLE, ST_NORMAL, ST_TITLE, ST_PICKED, ST_FRAME, ST_DIM, ST_WARNING, STYLES } style_t;
void window_open(uint32_t rows, const char *title);
void window_line(uint32_t row, style_t style, const char *format, ...) __attribute__((format(printf, 3, 4)));
#define window_close() window_open(0, "")

#endif
