/*
 * pico-pxa: the wire to the network's module, 8 bits, no parity: src/serial.c has a UART and the USB port for it.
 * SPDX-License-Identifier: MIT
 */
#ifndef SERIAL_H
#define SERIAL_H

#include "net.h"

void serial_open(net_wire_t wire);
bool serial_there(void);                        /* USB: an adapter is plugged in */
void serial_speed(uint32_t baud);               /* after what is written already; what has come goes away */
bool serial_ready(void);                        /* it is set, and serial_reset() is over */
void serial_reset(void);                        /* the module, if the wire can do that */
uint32_t serial_awake(void);                    /* ms since then, or since it was plugged in */
uint32_t serial_read(const uint8_t **data);     /* one piece of what has come */
void serial_read_done(uint32_t n);
uint32_t serial_write(const void *data, uint32_t n);    /* what it took */
uint32_t serial_lost(void);                     /* bytes that came too fast */

#endif
