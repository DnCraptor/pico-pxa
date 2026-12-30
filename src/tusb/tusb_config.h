/*
 * pico-pxa: TinyUSB in both roles, for src/usb.c. The host is as murr has it, and knows serial adapters
 * (src/usbserial.c); the device is the one of the SDK's stdio_usb, with a disk.
 * SPDX-License-Identifier: MIT
 */
#include_next <tusb_config.h>

#if FRANK_USB_HOST
#undef CFG_TUH_CDC
#define CFG_TUH_CDC 1
#define CFG_TUH_CDC_CH34X 1
#define CFG_TUH_CDC_CP210X 1
#define CFG_TUH_CDC_FTDI 1
#define CFG_TUH_CDC_RX_BUFSIZE 64
#define CFG_TUH_CDC_TX_BUFSIZE 64
#define CFG_TUH_CDC_LINE_CONTROL_ON_ENUM 0
#define CFG_TUH_CDC_LINE_CODING_ON_ENUM { 1200, CDC_LINE_CODING_STOP_BITS_1, CDC_LINE_CODING_PARITY_NONE, 8 }
#endif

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
