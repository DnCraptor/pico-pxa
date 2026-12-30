/*
 * pico-pxa: a serial adapter at the USB port, for src/serial.c, and the bytes both have in common.
 * SPDX-License-Identifier: MIT
 */
#ifndef USBSERIAL_H
#define USBSERIAL_H

#include <stdbool.h>
#include <stdint.h>

/* The places run on. An interrupt moves in_head and out_tail, the rest of the firmware the other two. */
enum { SERIAL_IN = 16384, SERIAL_OUT = 2048 };  /* powers of two */
extern uint8_t serial_in[SERIAL_IN], serial_out[SERIAL_OUT];
extern volatile uint32_t in_head, in_tail, out_head, out_tail;

void usbserial_use(bool on);             /* off: an adapter may be there, and is left alone */
bool usbserial_there(void);
void usbserial_speed(uint32_t baud);
bool usbserial_ready(void);
void usbserial_reset(void);
uint32_t usbserial_awake(void);
void usbserial_go_on(void);             /* there are bytes to send, or there is room again */
void usbserial_task(void);              /* after TinyUSB's */

#endif
