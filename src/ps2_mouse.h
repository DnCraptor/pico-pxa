/*
 * pico-pxa: put before murr's drivers/input/ps2/ps2.c (CMakeLists.txt).
 * SPDX-License-Identifier: MIT
 *
 * The old driver takes a mouse button for released after 150 ms, whatever the mouse says ("FAILSAFE"),
 * so nothing can be dragged; with the time of the press as 0 it does not. It also prints each click,
 * from the interrupt here. The one that keeps in step with the packets needs neither, and the real
 * time. The two functions of the start get other names: src/input.c has ours.
 */
#include <stdio.h>
#include "hardware/timer.h"
#include "pico/time.h"

#if PS2_FAILSAFE
#define time_us_32() 0u
#endif
#define printf(...) ((void)0)
#define ps2_init murr_ps2_init
#define ps2_mouse_init_device murr_ps2_mouse_init_device
