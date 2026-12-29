/*
 * pico-pxa: put before murr's drivers/input/ps2/ps2.c (CMakeLists.txt).
 * SPDX-License-Identifier: MIT
 *
 * That driver takes a mouse button for released after 150 ms, whatever the mouse says ("FAILSAFE"),
 * so nothing can be dragged; with the time of the press as 0 it does not. It also prints each click,
 * from the interrupt here. Its two functions of the start get other names: src/input.c has ours.
 */
#include <stdio.h>
#include "hardware/timer.h"
#include "pico/time.h"

#define time_us_32() 0u
#define printf(...) ((void)0)
#define ps2_init murr_ps2_init
#define ps2_mouse_init_device murr_ps2_mouse_init_device
