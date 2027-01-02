/*
 * pico-pxa: put before murr's drivers/video/frank_video.c where the PIO sends HDMI by lookup (CMakeLists.txt).
 * SPDX-License-Identifier: MIT
 *
 * Core 1 is in this function once in each picture, also while core 0 writes the flash: src/memory.c.
 */
static void frame_top(void) __attribute__((section(".time_critical.frame_top")));
