/*
 * pico-pxa: put before murr's platform/init.c (CMakeLists.txt).
 * SPDX-License-Identifier: MIT
 */
#include "board_name.h"

#if PXA_USB_CONSOLE                     /* it is on the USB port, but not yet: src/usb.c */
#include "pico/stdio_usb.h"
#undef FRANK_CONSOLE_USB
#define FRANK_CONSOLE_USB 1
#define stdio_usb_connected() true      /* no wait for a terminal */
#endif
