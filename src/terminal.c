/*
 * pico-pxa: 80x30 characters on murr's 640x480 mode, and a line editor.
 * SPDX-License-Identifier: MIT
 *
 * Core 1 draws each line from the text as it is shown (row(), in the line's interrupt: it and all
 * it reads in SRAM), so there is no frame buffer: 2.4 KB of text, 4 KB of font, 4 lines.
 */
#include <stdio.h>
#include <string.h>

#include "frank/input.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "pico/stdio/driver.h"
#include "pico/stdlib.h"

#include "terminal.h"

#include "drivers/video/composite/font8x16.h"   /* murr's. Not const, so in SRAM; bit 0 is the left pixel */

enum { COLS = 80, ROWS = 30, CELL_H = 16 };

static uint8_t text[ROWS][COLS];
static volatile uint32_t cursor;                /* its cell */
static uint32_t cx, cy;                         /* where the next character goes; cx == COLS: on the next line */
static uint32_t pixels[16];                     /* four of a glyph's bits as four pixels */
static uint8_t lines[4][COLS * 8] __attribute__((aligned(4)));

static const uint8_t *__not_in_flash_func(row)(uint32_t y) {
    uint32_t *out = (uint32_t *)lines[y & 3];
    const uint8_t *line = text[y / CELL_H], *glyphs = font_8x16 + y % CELL_H;
    uint32_t under = y % CELL_H >= CELL_H - 2 ? cursor - y / CELL_H * COLS : COLS;
    for (uint32_t x = 0; x < COLS; x++) {
        uint32_t bits = x == under ? 0xff : glyphs[line[x] * CELL_H];
        *out++ = pixels[bits & 15];
        *out++ = pixels[bits >> 4];
    }
    return lines[y & 3];
}

/* ---- output ---- */

static void new_line(void) {
    cx = 0;
    if (cy < ROWS - 1) { cy++; return; }
    memmove(text[0], text[1], (ROWS - 1) * COLS);
    memset(text[ROWS - 1], ' ', COLS);
}
static void put(const char *s, int n) {
    while (n--) {
        uint8_t c = *s++;
        if (c == '\n') new_line();
        else if (c == '\r') cx = 0;
        else if (c == '\b') { if (cx) cx--; }
        else if (c == '\t') do put(" ", 1); while (cx % 8);
        else if (c >= ' ') {
            if (cx == COLS) new_line();
            text[cy][cx++] = c;
        }
    }
    cursor = cy * COLS + (cx < COLS ? cx : COLS - 1);
}

/* ---- input ---- */

static char typed[128];                         /* the line */
static uint32_t n_typed;
static bool prompted;
static char ready[sizeof typed + 5];            /* "~C line~", for stdio's readers */
static uint32_t ready_at, ready_end;

static int take(char *to, int n) {
    int got = 0;
    while (got < n && ready_at < ready_end) to[got++] = ready[ready_at++];
    return got ? got : PICO_ERROR_NO_DATA;
}

/* HID usage codes 0x04 (A) to 0x38 (/), the US layout */
static const char keys[2][0x39 - 0x04 + 1] = {
    "abcdefghijklmnopqrstuvwxyz1234567890\n\x1b\b\t -=[]\\#;'`,./",
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\n\x1b\b\t _+{}|~:\"~<>?",
};

void terminal_poll(void) {
    if (ready_at < ready_end) return;           /* the last command waits */
    if (!prompted && !cx) { put("> ", 2); prompted = true; }
    frank_input_poll();
    for (frank_key_t k; frank_input_key(&k);) {
        if (!k.down) continue;
        char c = k.key == 0x58 ? '\n' :         /* the keypad's Enter */
                 k.key >= 0x04 && k.key <= 0x38 ? keys[(k.modifiers & 0x22) != 0][k.key - 0x04] : 0;
        if (c == '\n') {
            put(&c, 1);
            prompted = false;
            if (n_typed) {
                ready_at = 0;
                ready_end = snprintf(ready, sizeof ready, "~C %.*s~", (int)n_typed, typed);
                n_typed = 0;
            }
            return;
        }
        if (c == '\b') {
            if (n_typed) { n_typed--; put("\b \b", 3); }
        } else if (c >= ' ' && c != '~' && n_typed < sizeof typed && cx < COLS - 1) {   /* ~ ends a command */
            typed[n_typed++] = c;
            put(&c, 1);
        }
    }
}

/* ---- the start ---- */

static stdio_driver_t terminal = { .out_chars = put, .in_chars = take };

void terminal_init(void) {
    memset(text, ' ', sizeof text);
    for (uint32_t i = 0; i < 16; i++) pixels[i] = (i & 1) | (i & 2) << 7 | (i & 4) << 14 | (i & 8) << 21;
    stdio_set_driver_enabled(&terminal, true);
}

static void core1(void) { frank_video_run(NULL); }

void terminal_start(void) {
    static uint8_t rgb[256][3];                 /* 0: black, 1: light grey */
    memset(rgb[1], 0xc0, 3);
    frank_video_init();
    if (frank_video_set_mode(COLS * 8, ROWS * CELL_H)) {
        frank_video_set_palette(rgb[0], 3);
        frank_video_set_row_callback(row);
        frank_launch_core1(core1);
        printf("screen: %s\n", frank_video_backend());
    } else printf("no 640x480 on this output (%s)\n", frank_video_backend());
    frank_input_set_nespad(false);
    frank_input_init();
}
