/*
 * pico-pxa: TinyUSB in both roles, for src/usb.c. The host is as murr has it; the device is the one of
 * the SDK's stdio_usb, with a disk.
 * SPDX-License-Identifier: MIT
 */
#include_next <tusb_config.h>

#if FRANK_USB_HOST == 1 && !defined(CFG_TUSB_RHPORT0_MODE)
#undef CFG_TUD_ENABLED
#define CFG_TUD_ENABLED 1
#define CFG_TUSB_RHPORT0_MODE OPT_MODE_DEVICE   /* what stdio_usb's tusb_init() makes of the port */
#define CFG_TUD_CDC 1
#define CFG_TUD_CDC_RX_BUFSIZE 64
#define CFG_TUD_CDC_TX_BUFSIZE 64
#define CFG_TUD_CDC_EP_BUFSIZE 64
#define CFG_TUD_VENDOR 0
#endif
