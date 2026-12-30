/*
 * pico-pxa: the USB port: for a keyboard, a mouse, a pad, a stick, or for a computer.
 * SPDX-License-Identifier: MIT
 */
#ifndef USB_H
#define USB_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { USB_FOR_KEYBOARD, USB_FOR_COMPUTER } usb_role_t;

bool usb_can_change(void);              /* this board's port can be both */
usb_role_t usb_role(void);
/* At once, while the board runs; not from an interrupt. When no computer comes within half a minute
 * the port goes back: the only keyboard may be a USB one. It also does when the computer has gone
 * for good, unless `always`. */
void usb_be(usb_role_t role, bool always);
uint32_t usb_seconds_left(void);        /* until it goes back; ~0: it does not */

/* What a USB port needs all the time, not from an interrupt. While a program runs, a timer's
 * interrupt asks for it (usb_poll_due) and keeps off what the host has found while it works. */
void usb_poll(void);
bool usb_poll_due(void);
bool usb_busy(void);

bool usb_key_held(uint8_t hid);         /* on a USB keyboard: those do not repeat a key themselves */
bool usb_mouse(void);

#endif
