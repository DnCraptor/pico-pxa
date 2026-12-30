/*
 * pico-pxa: the wire to the network's module: a UART at pins of the board, or an adapter at the USB port.
 * SPDX-License-Identifier: MIT
 *
 * An interrupt takes what comes, and gives what goes: the network's turn comes every 8 ms while a program
 * runs, and at 921600 baud these are 700 bytes.
 */
#include "frank/psram.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "hardware/uart.h"
#include "pico/stdlib.h"

#include "net/serial.h"
#include "network.h"
#include "usbserial.h"

uint8_t serial_in[SERIAL_IN] FRANK_PSRAM_BSS, serial_out[SERIAL_OUT] FRANK_PSRAM_BSS;
volatile uint32_t in_head, in_tail, out_head, out_tail;

static net_wire_t wire;
static uint tx_pin;
static uart_inst_t *uart;
static uint32_t speed, wanted, since, started;  /* us: when that speed was set; ms: serial_reset() */
static volatile uint32_t lost;
enum { SETTLES = 2000 };                        /* us: what the module still says at the old speed is over */

static void __not_in_flash_func(on_uart)(void) {
    uart_hw_t *const hw = uart_get_hw(uart);
    uint32_t to = in_head, from = out_tail;
    while (!(hw->fr & UART_UARTFR_RXFE_BITS)) {
        const uint32_t c = hw->dr;
        if (c & UART_UARTDR_OE_BITS) lost++;
        if (to - in_tail < SERIAL_IN) serial_in[to++ % SERIAL_IN] = (uint8_t)c; else lost++;
    }
    while (from != out_head && !(hw->fr & UART_UARTFR_TXFF_BITS)) hw->dr = serial_out[from++ % SERIAL_OUT];
    if (from == out_head) hw_clear_bits(&hw->imsc, UART_UARTIMSC_TXIM_BITS);
    else hw_set_bits(&hw->imsc, UART_UARTIMSC_TXIM_BITS);
    __compiler_memory_barrier();
    in_head = to;
    out_tail = from;
}

/* As murr's console finds it: 0 and 1 are UART 0's, 4 and 5 UART 1's, and so on; two pins later the same
 * UART is at a function of its own */
static void pins(bool on) {
    for (uint i = 0; i < 2; i++) {
        gpio_set_function(tx_pin + i, !on ? GPIO_FUNC_NULL : tx_pin & 2 ? GPIO_FUNC_UART_AUX : GPIO_FUNC_UART);
        gpio_set_pulls(tx_pin + i, on, false);  /* the idle level, also when no module is there */
    }
}
void serial_pins(uint32_t tx) { tx_pin = tx; }

void serial_open(net_wire_t w) {
    if (wire == WIRE_PINS) {
        irq_set_enabled(UART_IRQ_NUM(uart), false);
        irq_remove_handler(UART_IRQ_NUM(uart), on_uart);
        uart_deinit(uart);
        pins(false);
    }
    usbserial_use(false);
    wire = w;
    in_tail = in_head;
    out_head = out_tail;
    lost = 0;
    if (wire == WIRE_USB) usbserial_use(true);
    if (wire == WIRE_PINS) {
        uart = (tx_pin + 4) / 8 % 2 ? uart1 : uart0;
        speed = wanted = 115200;
        uart_init(uart, speed);
        pins(true);
        irq_set_exclusive_handler(UART_IRQ_NUM(uart), on_uart);
        hw_write_masked(&uart_get_hw(uart)->ifls, 2 << UART_UARTIFLS_RXIFLSEL_LSB, UART_UARTIFLS_RXIFLSEL_BITS);     /* at half of 32 bytes: 170 us are left */
        uart_get_hw(uart)->imsc = UART_UARTIMSC_RXIM_BITS | UART_UARTIMSC_RTIM_BITS;
        irq_set_priority(UART_IRQ_NUM(uart), PICO_HIGHEST_IRQ_PRIORITY + 0x40);         /* before the timer that looks at the keyboard */
        irq_set_enabled(UART_IRQ_NUM(uart), true);
    }
    serial_reset();
}
bool serial_there(void) { return wire == WIRE_PINS || (wire == WIRE_USB && usbserial_there()); }
void serial_speed(uint32_t baud) {
    if (wire == WIRE_USB) usbserial_speed(baud);
    wanted = baud;
    since = time_us_32();
}
bool serial_ready(void) {
    if (wire != WIRE_PINS) return usbserial_ready();
    if (!wanted) return true;
    if (out_head != out_tail || uart_get_hw(uart)->fr & UART_UARTFR_BUSY_BITS) return false;
    if (speed != wanted) {
        irq_set_enabled(UART_IRQ_NUM(uart), false);             /* the SDK switches the UART off for that */
        uart_set_baudrate(uart, speed = wanted);
        irq_set_enabled(UART_IRQ_NUM(uart), true);
        since = time_us_32();
    }
    if (time_us_32() - since < SETTLES) return false;
    in_tail = in_head;
    wanted = 0;
    return true;
}
void serial_reset(void) {                       /* an ESP-01S has only its two wires here */
    if (wire == WIRE_USB) usbserial_reset();
    started = net_ms();
}
uint32_t serial_awake(void) { return wire == WIRE_USB ? usbserial_awake() : net_ms() - started; }

uint32_t serial_read(const uint8_t **data) {
    const uint32_t at = in_tail % SERIAL_IN, n = in_head - in_tail;
    *data = serial_in + at;
    return n < SERIAL_IN - at ? n : SERIAL_IN - at;
}
void serial_read_done(uint32_t n) {
    in_tail += n;
    if (wire == WIRE_USB) usbserial_go_on();
}
uint32_t serial_write(const void *data, uint32_t n) {
    const uint32_t room = SERIAL_OUT - (out_head - out_tail);
    if (!serial_there()) return 0;
    if (n > room) n = room;
    uint32_t to = out_head;
    for (const uint8_t *p = data, *end = p + n; p < end; ) serial_out[to++ % SERIAL_OUT] = *p++;
    __compiler_memory_barrier();
    out_head = to;
    if (wire == WIRE_USB) usbserial_go_on();
    else {
        const uint32_t irq = save_and_disable_interrupts();
        on_uart();
        restore_interrupts(irq);
    }
    return n;
}
uint32_t serial_lost(void) { return lost; }
