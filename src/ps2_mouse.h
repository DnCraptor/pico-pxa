/*
 * pico-pxa: put before murr's drivers/input/ps2/ps2.c (CMakeLists.txt).
 * SPDX-License-Identifier: MIT
 *
 * Its dozen lines about the mouse's start stay off the screen, where src/input.c has one instead.
 */
#include <stdio.h>

#define printf(...) ((void)0)
#define ps2_mouse_init_device murr_ps2_mouse_init_device
