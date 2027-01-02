/*
 * pico-pxa: the picture of a program with windows, instead of the text.
 * SPDX-License-Identifier: MIT
 *
 * The program's screen is 5-6-5 in SRAM: 150 KB, but only while there is a program with windows.
 * Core 1 makes 4-4-4 of a line at a time (convert(), in the line's interrupt or before it: it and all it reads
 * in SRAM), murr doubles it. A picture that is turned is read by columns. The bits that get lost come back as a pattern of 2x2 output pixels.
 * The pointer is drawn into the line, never into the program's picture. A menu's window takes whole
 * lines, 640 pixels in the text's palette.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frank/platform.h"
#include "frank/video.h"
#include "pico/stdlib.h"

#include "gwe.h"
#include "input.h"
#include "screen.h"
#include "terminal.h"

enum { OUT_W = 640, OUT_H = 480 };

uint32_t screen_choice;
static uint16_t *frame;
static uint32_t width, height;
static volatile uint32_t turned;                /* 0, or SCREEN_TURNED_... */
static uint32_t turn_now(void) { return width < height && screen_choice >= SCREEN_TURNED_LEFT ? screen_choice : 0; }
static bool narrow(void) { return width < height && !turned; }
static volatile bool menu;

typedef struct { uint8_t x, y; uint16_t black[16], white[16]; } shape_t;       /* x, y: its tip; bit 15 is left */
static const shape_t __not_in_flash("pointer") shapes[] = {
    { 0, 0,                                     /* an arrow */
      { 0x8000, 0xc000, 0xa000, 0x9000, 0x8800, 0x8400, 0x8200, 0x8100, 0x8080, 0x83c0, 0x9200, 0xa900, 0xc900, 0x0480, 0x0480, 0x0300 },
      { 0x0000, 0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7c00, 0x7e00, 0x7f00, 0x7c00, 0x6c00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0000 } },
    { 6, 8,                                     /* an hourglass */
      { 0xfff8, 0x8008, 0xfff8, 0x4010, 0x4010, 0x4510, 0x22a0, 0x1140, 0x1040, 0x2220, 0x4010, 0x4210, 0x4710, 0xfff8, 0x8008, 0xfff8 },
      { 0x0000, 0x7ff0, 0x0000, 0x3fe0, 0x3fe0, 0x3ae0, 0x1d40, 0x0e80, 0x0f80, 0x1dc0, 0x3fe0, 0x3de0, 0x38e0, 0x0000, 0x7ff0, 0x0000 } },
};
static struct { volatile uint32_t shape; volatile int32_t x, y; } pointer;

/* HDMI by the PIO (murr's "lut"): there core 1 also encodes each colour that a line has, or each two neighbours that are
 * not the same where three pixels stand for two. A photo is too much for 31.8 us a line, and a line that comes too late
 * costs the monitor its sync. So a row of the picture is made once for two lines, where it can be; and the colours are
 * fewer as soon as the lines are no longer as far ahead as they can be: for all of a picture by `coarse`, which goes back
 * after a while, and at once for a line that has no time at all.
 *   0: 4-4-4 with the pattern; 1: without; 2: 3-3-3; 3: 2-2-2, and two pixels for two out of three */
#if FRANK_VIDEO_HDMI_LUT
static bool lut;
#else
enum { lut = 0 };
#endif
enum { AHEAD = 2, COARSEST = 3, FRAMES = 60, LINES = 525 };
static volatile bool twice;                     /* the window has each row two times */
static struct { uint32_t first, level, wait, left; bool behind; } coarse;
static uint32_t __not_in_flash_func(coarse_now)(uint32_t line) {
    if (!line) {
        coarse.first += LINES;
        if (coarse.behind) {
            if (coarse.level < COARSEST) coarse.level++;
            if (coarse.wait < 64 * FRAMES) coarse.wait *= 2;    /* each time it was of no use: later */
            coarse.left = coarse.wait;
        } else if (coarse.level && !--coarse.left) { coarse.level--; coarse.left = coarse.wait; }
        coarse.behind = false;
    }
    /* coarse.first: how many lines had gone out when this picture's first one was made in time */
    const int32_t late = frank_video_lines() - coarse.first - line, ahead = AHEAD - late;
    if (late < 0) coarse.first += late;         /* no line is made earlier than that */
    if (late <= 0) return coarse.level;
    coarse.behind = true;
    return ahead > 0 && coarse.level < COARSEST ? coarse.level + 1 : COARSEST;
}
static void __not_in_flash_func(fewer)(uint32_t *to, uint32_t n, uint32_t level) {
    const uint32_t keep = level == 2 ? 0x0eee0eee : 0x0ccc0ccc, low = ~keep & 0x0fff0fff, down = level == 2 ? 3 : 2;
    for (; n--; to++) *to = (*to & keep) | (*to >> down & low);                 /* white stays white */
}

/* The pointer, in the line for this row of the picture */
static inline __attribute__((always_inline)) void point(uint16_t *at, uint32_t y, uint32_t turn, uint32_t wide) {
    uint32_t shape = pointer.shape;
    if (!shape) return;
    const shape_t *s = &shapes[shape - 1];
    const int32_t px = pointer.x, py = pointer.y;               /* the arrow itself stands upright on the monitor */
    const int32_t at_x = !turn ? px : turn == SCREEN_TURNED_RIGHT ? (int32_t)height - 1 - py : py, at_y = !turn ? py : turn == SCREEN_TURNED_RIGHT ? px : (int32_t)width - 1 - px;
    uint32_t r = y - at_y + s->y, x = at_x - s->x;
    if (r >= 16) return;
    for (uint32_t black = s->black[r], white = s->white[r], i = 0; i < 16; i++, x++, black <<= 1, white <<= 1)
        if (x < wide && (black | white) & 0x8000) at[x] = white & 0x8000 ? 0xfff : 0;
}

static void __not_in_flash_func(convert)(uint32_t row, uint32_t sub, frank_line_t *out) {
    static const uint32_t __not_in_flash("dither") pattern[2] = { 0x08410000, 0x00200861 };
    const uint32_t line = twice ? 2 * row + sub : row;
    if (line >= OUT_H) return;
    const uint32_t level = lut && !sub ? coarse_now(line) : 0;
    if (menu) {
        const uint8_t *text = terminal_window(line);
        out->px = text;                         /* NULL: black, beside a picture that is not as wide as the lines now */
        out->w = OUT_W;
        out->fmt = FRANK_PX_PAL8;
        out->xscale = 1;
        if (text || (width != OUT_W / 2 && !turned)) return;
    }
    const uint32_t turn = turned, wide = turn ? height : width;
    uint32_t y = line * (turn ? width : height) / OUT_H, *to = (uint32_t *)terminal_lines[row & 3], add = level ? 0 : pattern[row & 1];
    const uint32_t *from = (const uint32_t *)(frame + y * width);
    out->px = to;
    out->w = wide;
    out->fmt = FRANK_PX_RGB444;
    out->xscale = wide == OUT_W / 2 ? 2 : FRANK_XSCALE_3_2;
    if (sub) return;                            /* the row is there */
    const bool thirds = level == COARSEST && !twice;
    if (thirds) {
        static uint32_t last;
        out->w = wide * 3 / 4;
        out->xscale = 2;
        if (row & 1 && last == row - 1) { out->px = terminal_lines[last & 3]; last = 0; return; }       /* two lines alike */
        last = row;
    }
    if (turn) {
        const bool right = turn == SCREEN_TURNED_RIGHT;
        const uint16_t *p = right ? frame + (height - 1) * width + y : frame + width - 1 - y;
        const int32_t step = right ? -(int32_t)width : (int32_t)width;
        for (uint32_t n = wide / 2; n--; p += 2 * step) {
            uint32_t two = p[0] | (uint32_t)p[step] << 16;
            two = two - (two >> 4 & 0x08610861) + add;
            *to++ = (two >> 4 & 0x0f000f00) | (two >> 3 & 0x00f000f0) | (two >> 1 & 0x000f000f);
        }
    } else for (uint32_t n = width / 2; n--;) { /* two pixels: 31 of 31 stays 31 with the pattern's 1 added */
        uint32_t p = *from++;
        p = p - (p >> 4 & 0x08610861) + add;
        *to++ = (p >> 4 & 0x0f000f00) | (p >> 3 & 0x00f000f0) | (p >> 1 & 0x000f000f);
    }
    uint16_t *at = (uint16_t *)terminal_lines[row & 3];
    point(at, y, turn, wide);
    if (level > 1) fewer((uint32_t *)at, wide / 2, level);
    if (thirds) for (uint32_t i = 0; i < wide * 3 / 4; i++) at[i] = at[i * 4 / 3];
}

/* ---- the platform of src/ce ---- */

bool screen_on(void) { return frame; }
void plat_screen_size(int32_t *w, int32_t *h) {
    bool portrait = frame ? width < height : screen_choice == SCREEN_AUTO ? ce_stylus : screen_choice != SCREEN_WIDE;   /* the setting may have changed since */
    *w = portrait ? 240 : 320;
    *h = portrait ? 320 : 240;
}
void screen_way(int *dx, int *dy) {
    const int x = *dx, y = *dy;
    if (turned == SCREEN_TURNED_RIGHT) { *dx = y; *dy = -x; }
    if (turned == SCREEN_TURNED_LEFT) { *dx = -y; *dy = x; }
}
static void show(int16_t w) {                   /* so wide, in the middle */
    twice = lut && frame && !narrow();
    frank_video_set_window(&(frank_window_t){ .x = (OUT_W - w) / 2, .w = w, .h = OUT_H, .yscale = twice ? 2 : 1 });
}
bool plat_screen(plat_screen_t *s) {
    plat_screen_size(&s->w, &s->h);
    s->stride = s->w * 2;
    uint32_t bytes = s->stride * s->h;
    if (!(frank_video_formats() >> FRANK_PX_RGB444 & 1)) { printf("no windows on this output (%s)\n", frank_video_backend()); return false; }
    uint16_t *p = frank_sram_malloc(bytes + PLAT_SCRATCH);
    if (!p) { printf("no SRAM for the screen: %u KB free\n", (unsigned)(frank_sram_free() >> 10)); return false; }
    memset(p, 0, bytes);
    s->pixels = p;
    s->scratch = (uint32_t *)((uint8_t *)p + bytes);
    width = s->w;
    height = s->h;
    pointer.shape = 0;
    input_start();
#if FRANK_VIDEO_HDMI_LUT
    lut = !strcmp(frank_video_backend(), "lut");
#endif
    coarse.level = 0;
    coarse.first = frank_video_lines() + OUT_H * 1000;          /* too late by far: the first line puts it right */
    coarse.wait = 2 * FRAMES;
    frame = p;
    menu = false;
    turned = turn_now();
    show(narrow() ? OUT_H * 3 / 4 : OUT_W);     /* three pixels for two, or two for one */
    frank_video_set_line_callback(convert);
    return true;
}
void screen_menu(bool open) {
    if (!frame) return;
    if (!open) menu = false;
    if (width < height) {
        const bool grows = open && narrow();
        if (!open) turned = turn_now();         /* the setting may have changed; the place is as wide as it gets until now */
        show(!open && narrow() ? OUT_H * 3 / 4 : OUT_W);
        if (grows) sleep_ms(40);                /* it is from the next frame on: no line wider than its place */
    }
    menu = open;
}
void plat_screen_end(void) {
    if (!frame) return;
    frank_video_set_line_callback(NULL);        /* the text again */
    sleep_us(200);                              /* core 1 may still be at a line */
    free(frame);
    frame = NULL;
    show(OUT_W);
}
void plat_cursor(uint32_t shape, int32_t x, int32_t y) {
    pointer.x = x;
    pointer.y = y;
    pointer.shape = shape;
}
