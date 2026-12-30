/*
 * pico-pxa: 80x30 characters on murr's 640x480 mode, and a line editor.
 * SPDX-License-Identifier: MIT
 *
 * Core 1 draws each line from the text as it is shown (row(), in the line's interrupt: it and all
 * it reads in SRAM), so there is no frame buffer: 2.4 KB of text, 4 KB of font, 4 lines, and
 * 1.4 KB for the window of the menus.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "frank/input.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "pico/stdio/driver.h"
#include "pico/stdlib.h"

#include "terminal.h"
#include "ui.h"

#include "drivers/video/composite/font8x16.h"   /* murr's. Not const, so in SRAM; bit 0 is the left pixel */

enum { COLS = 80, ROWS = 30, CELL_H = 16 };

static uint8_t text[ROWS][COLS];
static volatile uint32_t cursor;                /* its cell */
static uint32_t cx, cy;                         /* where the next character goes; cx == COLS: on the next line */
static uint8_t window[WINDOW_ROWS][WINDOW_COLS], window_style[WINDOW_ROWS];
static volatile uint32_t window_rows;
static uint32_t pixels[STYLES][16];             /* four of a glyph's bits as four pixels */
uint8_t terminal_lines[4][COLS * 8] __attribute__((aligned(4)));

static __always_inline uint32_t *draw(uint32_t *out, const uint8_t *s, uint32_t n, const uint8_t *glyphs, const uint32_t *px) {
    while (n--) {
        uint32_t bits = glyphs[*s++ * CELL_H];
        *out++ = px[bits & 15];
        *out++ = px[bits >> 4];
    }
    return out;
}
static __always_inline bool window_row(uint32_t *line, uint32_t y) {
    const uint8_t *glyphs = font_8x16 + y % CELL_H;
    uint32_t rows = window_rows, r = y / CELL_H - (ROWS - rows) / 2;
    if (r >= rows) return false;
    const uint8_t *s = window[r];
    uint32_t *out = draw(line + (COLS - WINDOW_COLS), s, 1, glyphs, pixels[ST_FRAME]);
    out = draw(out, s + 1, WINDOW_COLS - 2, glyphs, pixels[window_style[r]]);
    draw(out, s + WINDOW_COLS - 1, 1, glyphs, pixels[ST_FRAME]);
    return true;
}
const uint8_t *__not_in_flash_func(terminal_window)(uint32_t y) {
    uint32_t *line = (uint32_t *)terminal_lines[y & 3];
    if (!window_row(line, y)) return NULL;
    for (uint32_t i = 0; i < COLS - WINDOW_COLS; i++) line[i] = line[COLS * 2 - 1 - i] = pixels[ST_CONSOLE][0];
    return terminal_lines[y & 3];
}
static const uint8_t *__not_in_flash_func(row)(uint32_t y) {
    uint32_t *line = (uint32_t *)terminal_lines[y & 3];
    const uint8_t *glyphs = font_8x16 + y % CELL_H;
    uint32_t r = y / CELL_H, at = cursor - r * COLS;
    draw(line, text[r], COLS, glyphs, pixels[ST_CONSOLE]);
    if (y % CELL_H >= CELL_H - 2 && at < COLS) line[at * 2] = line[at * 2 + 1] = pixels[ST_CONSOLE][15];
    window_row(line, y);
    return terminal_lines[y & 3];
}

/* ---- the window (code page 437) ---- */

static void frame(uint32_t row, style_t style, char left, char fill, char right) {
    window[row][0] = left;
    memset(window[row] + 1, fill, WINDOW_COLS - 2);
    window[row][WINDOW_COLS - 1] = right;
    window_style[row] = style;
}
void window_open(uint32_t rows, const char *title) {
    window_rows = 0;
    if (!rows) return;
    frame(0, ST_TITLE, '\xc9', '\xcd', '\xbb');
    for (uint32_t r = 1; r < rows - 1; r++) frame(r, ST_NORMAL, '\xba', ' ', '\xba');
    frame(rows - 1, ST_FRAME, '\xc8', '\xcd', '\xbc');
    memcpy(window[0] + (WINDOW_COLS - strlen(title)) / 2, title, strlen(title));
    window_rows = rows;
}
void window_line(uint32_t row, style_t style, const char *format, ...) {
    char s[WINDOW_COLS - 2 + 1];
    va_list args;
    va_start(args, format);
    int n = vsnprintf(s, sizeof s, format, args);
    va_end(args);
    if (n > WINDOW_COLS - 2) n = WINDOW_COLS - 2;
    memset(s + n, ' ', sizeof s - n);
    memcpy(window[row] + 1, s, WINDOW_COLS - 2);
    window_style[row] = style;
}

/* ---- output ---- */

static void new_line(void) {
    cx = 0;
    if (cy < ROWS - 1) { cy++; return; }
    memmove(text[0], text[1], (ROWS - 1) * COLS);
    memset(text[ROWS - 1], ' ', COLS);
}
/* The font is murr's: letters of code page 866, the last row of 437 */
static uint8_t glyph(uint32_t c) {
    static const uint16_t last[16] = { 0x2261, 0xb1, 0x2265, 0x2264, 0x2320, 0x2321, 0xf7, 0x2248, 0xb0, 0x2219, 0xb7, 0x221a, 0x207f, 0xb2, 0x25a0, 0xa0 };
    if (c == 0x401) c = 0x415;                  /* it has no letter with two dots */
    if (c == 0x451) c = 0x435;
    if (c - 0x410 < 0x30) return c - 0x410 + 0x80;
    if (c - 0x440 < 0x10) return c - 0x440 + 0xe0;
    for (uint32_t i = 0; i < 16; i++) if (last[i] == c) return 0xf0 + i;
    return c - 0x2010 < 6 ? '-' : c - 0x2018 < 4 ? '\'' : c - 0x201c < 4 || c == 0xab || c == 0xbb ? '"' : '?';
}
/* UTF-8, which may come in pieces; a byte that is none is shown as it is */
static void put(const char *s, int n) {
    static uint32_t code, more;
    while (n--) {
        uint32_t c = (uint8_t)*s++;
        if (more && c >> 6 == 2) {
            code = code << 6 | (c & 63);
            if (--more) continue;
            c = glyph(code);
        } else {
            more = c >= 0xf0 && c < 0xf5 ? 3 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xc2 && c < 0xe0 ? 1 : 0;
            code = c & (0x3f >> more);
            if (more) continue;
        }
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
static bool prompted;                           /* the line being typed is on the screen */
static void out(const char *s, int n) {
    put(s, n);
    prompted = false;
}

/* ---- input ---- */

static char typed[128];                         /* the line */
static uint32_t n_typed;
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
    if (!prompted && !cx) { put("> ", 2); put(typed, n_typed); prompted = true; }
    frank_input_poll();
    for (frank_key_t k; frank_input_key(&k);) {
        if (!k.down || ui_key(&k)) continue;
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

static stdio_driver_t terminal = { .out_chars = out, .in_chars = take };

void terminal_init(void) {
    memset(text, ' ', sizeof text);
    for (uint32_t i = 0; i < 16; i++)
        for (uint32_t st = 0; st < STYLES; st++)    /* colours 2 * st, the background, and 2 * st + 1 */
            pixels[st][i] = 0x02020202 * st + ((i & 1) | (i & 2) << 7 | (i & 4) << 14 | (i & 8) << 21);
    stdio_set_driver_enabled(&terminal, true);
}

static void core1(void) { frank_video_run(NULL); }

void terminal_start(void) {
    static const uint8_t rgb[256][3] = {
        [2 * ST_CONSOLE] = { 0, 0, 0 },       { 0xc0, 0xc0, 0xc0 },
        [2 * ST_NORMAL] = { 0, 0, 0xaa },     { 0xff, 0xff, 0xff },
        [2 * ST_TITLE] = { 0, 0, 0xaa },      { 0xff, 0xff, 0x55 },
        [2 * ST_PICKED] = { 0, 0xaa, 0 },     { 0, 0, 0 },
        [2 * ST_FRAME] = { 0, 0, 0xaa },      { 0x55, 0xff, 0xff },
        [2 * ST_DIM] = { 0, 0, 0xaa },        { 0xaa, 0xaa, 0xaa },
        [2 * ST_WARNING] = { 0xaa, 0, 0 },    { 0xff, 0xff, 0xff },
    };
    frank_video_init();
    if (frank_video_set_mode(COLS * 8, ROWS * CELL_H)) {
        frank_video_set_palette(rgb[0], 3);
        frank_video_set_row_callback(row);
        frank_launch_core1(core1);
        printf("screen: %s\n", frank_video_backend());
    } else printf("no 640x480 on this output (%s)\n", frank_video_backend());
    frank_input_init();
}
