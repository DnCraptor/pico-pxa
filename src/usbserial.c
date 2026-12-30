/*
 * pico-pxa: a serial adapter at the USB port: ZiModem's.
 * SPDX-License-Identifier: MIT
 *
 * TinyUSB finds and configures the adapter; the data path is here, as in murm386's usbserial.c. TinyUSB
 * starts the next IN transfer from tuh_task() only, some milliseconds later. An adapter has no flow control
 * towards the modem (its RTS is the ESP32's reset), so what its own small buffer cannot hold until then is
 * lost. Therefore the USB interrupt drives both bulk endpoints from the moment the adapter is there: a
 * finished IN transfer goes to serial_in and the next one starts, a finished OUT transfer takes what follows
 * in serial_out. The linker's --wrap (CMakeLists.txt) gives the three functions of TinyUSB that this needs.
 *
 * An IN transfer is one packet long: a CH340 sends packets of 32 bytes, and a transfer of 64 that began with
 * a full one would not end before the modem says something more.
 */
#include "usbserial.h"

#if FRANK_USB_HOST
#include "frank/platform.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"
#include "tusb.h"
#include "host/hcd.h"
#include "host/usbh.h"

#include "net/net.h"

enum { AT_FIRST = 1200, TRIES = 25, RESET_MS = 100 };           /* AT_FIRST: the speed after the start: src/tusb/tusb_config.h */

static struct {
    volatile uint8_t daddr;                     /* 0: none is there */
    uint8_t rhport, in, out;
    uint8_t packet, skip;                       /* bytes: of an IN packet; before the data in each (FTDI's two of status) */
    uint8_t *buffer;
    volatile bool idle;                         /* no IN transfer runs: no room, or the last one has failed */
    volatile uint8_t sending;                   /* the length of the OUT transfer that runs */
    volatile bool rx_due, tx_due;               /* they start when TinyUSB's own handler is through */
    volatile uint32_t failed, failed_at;        /* transfers in a row; ms */
    uint32_t sent_at;                           /* us: when the adapter has passed on all that it was given */
} a;
static uint8_t awaited;                         /* the address of one whose endpoints are not known yet */
static int which = -1;                          /* TinyUSB's number for it */
static struct { uint8_t daddr, in, out, packet; } pairs[4];     /* of bulk endpoints, in the order of opening */
static uint32_t last_pair;

static volatile bool used;                      /* the rings are for it: usbserial_use() */
static uint32_t speed = AT_FIRST, wanted = AT_FIRST, started;
static bool wants_reset, asked;                 /* asked: a control transfer is on its way */
static enum { CALM, RTS_ON, RTS_HOLD, RTS_OFF, CLEAR_IN, CLEAR_OUT, NEW_SPEED } step;
static uint32_t tries, hold;

bool __real_hcd_edpt_open(uint8_t rhport, uint8_t daddr, tusb_desc_endpoint_t const *d);
bool __wrap_hcd_edpt_open(uint8_t rhport, uint8_t daddr, tusb_desc_endpoint_t const *d);
bool __real_hcd_edpt_xfer(uint8_t rhport, uint8_t daddr, uint8_t ep, uint8_t *buffer, uint16_t n);
bool __wrap_hcd_edpt_xfer(uint8_t rhport, uint8_t daddr, uint8_t ep, uint8_t *buffer, uint16_t n);
void __real_hcd_event_handler(hcd_event_t const *e, bool in_isr);
void __wrap_hcd_event_handler(hcd_event_t const *e, bool in_isr);

/* ---- data; in the interrupt, or while no transfer of that direction runs ---- */

static void __not_in_flash_func(rx_start)(void) {
    a.idle = !used || SERIAL_IN - (in_head - in_tail) < a.packet || !__real_hcd_edpt_xfer(a.rhport, a.daddr, a.in, a.buffer, a.packet);
}
static void __not_in_flash_func(tx_start)(void) {               /* 63: the last packet is a short one */
    const uint32_t at = out_tail % SERIAL_OUT, all = out_head - out_tail, piece = all < SERIAL_OUT - at ? all : SERIAL_OUT - at;
    a.sending = (uint8_t)(!used ? 0 : piece < 63 ? piece : 63);
    if (a.sending && !__real_hcd_edpt_xfer(a.rhport, a.daddr, a.out, serial_out + at, a.sending)) a.sending = 0;
}

/* After TinyUSB's own handler, in the same interrupt: that one goes on with what other endpoints wait for,
 * and would take a transfer that began meanwhile for one that is over. */
static void __not_in_flash_func(on_usb)(void) {
    if (a.rx_due) { a.rx_due = false; rx_start(); }
    if (a.tx_due) { a.tx_due = false; tx_start(); }
}

void __not_in_flash_func(__wrap_hcd_event_handler)(hcd_event_t const *e, bool in_isr) {
    const uint8_t ep = e->xfer_complete.ep_addr;
    if (e->event_id != HCD_EVENT_XFER_COMPLETE || !a.daddr || e->dev_addr != a.daddr || (ep != a.in && ep != a.out)) {
        __real_hcd_event_handler(e, in_isr);
        return;
    }
    const uint32_t n = used ? e->xfer_complete.len : 0;
    const bool well = e->xfer_complete.result == XFER_RESULT_SUCCESS;
    if (ep == a.in && well) {
        uint32_t to = in_head;
        for (uint32_t i = a.skip; i < n; i++) serial_in[to++ % SERIAL_IN] = a.buffer[i];
        __compiler_memory_barrier();
        in_head = to;
    } else if (well) {
        const uint32_t now = time_us_32();
        if ((int32_t)(a.sent_at - now) < 0) a.sent_at = now;
        a.sent_at += n * 10000000u / speed;
        out_tail += n;
    }
    if (!well) {                                /* usbserial_task() tries again: the controller needs a moment */
        if (ep == a.in) a.idle = true; else a.sending = 0;
        a.failed++;
        a.failed_at = net_ms();
        return;
    }
    a.failed = 0;
    if (ep == a.in) a.rx_due = true; else a.tx_due = true;
    if (e->rhport) on_usb();                    /* PIO-USB: it only notes the next transfer, for the next frame */
}

/* ---- which one it is ---- */

bool __wrap_hcd_edpt_open(uint8_t rhport, uint8_t daddr, tusb_desc_endpoint_t const *d) {
    const uint8_t ep = d->bEndpointAddress;
    const bool in = tu_edpt_dir(ep) == TUSB_DIR_IN;
    if (d->bmAttributes.xfer == TUSB_XFER_BULK) {
        if (pairs[last_pair].daddr != daddr || (in ? pairs[last_pair].in : pairs[last_pair].out)) {
            last_pair = (last_pair + 1) % count_of(pairs);
            pairs[last_pair].daddr = daddr;
            pairs[last_pair].in = pairs[last_pair].out = 0;
        }
        if (in) { pairs[last_pair].in = ep; pairs[last_pair].packet = (uint8_t)tu_edpt_packet_size(d); }
        else pairs[last_pair].out = ep;
    }
    return __real_hcd_edpt_open(rhport, daddr, d);
}

/* TinyUSB starts its first IN transfer right after tuh_cdc_mount_cb(). That call tells which endpoints are
 * the adapter's, and from here on they are this file's: TinyUSB never sees the transfer end. */
bool __wrap_hcd_edpt_xfer(uint8_t rhport, uint8_t daddr, uint8_t ep, uint8_t *buffer, uint16_t n) {
    for (uint32_t i = 0; awaited && daddr == awaited && i < count_of(pairs); i++) {
        if (pairs[i].daddr != daddr || pairs[i].in != ep || !pairs[i].out) continue;
        uint16_t vid = 0, pid = 0;
        tuh_vid_pid_get(daddr, &vid, &pid);
        static bool heard;                      /* once: TinyUSB's own handler goes and comes, always to the front */
        if (!heard) irq_add_shared_handler(USBCTRL_IRQ, on_usb, PICO_SHARED_IRQ_HANDLER_LOWEST_ORDER_PRIORITY);
        heard = true;
        awaited = 0;
        a.rhport = rhport;
        a.in = ep;
        a.out = pairs[i].out;
        a.packet = pairs[i].packet;
        a.skip = vid == 0x0403 ? 2 : 0;
        a.buffer = buffer;
        a.sending = 0;
        a.rx_due = a.tx_due = false;
        a.idle = true;                          /* usbserial_go_on() starts it */
        a.failed = 0;
        a.sent_at = time_us_32();
        __compiler_memory_barrier();
        a.daddr = daddr;
        return true;
    }
    return __real_hcd_edpt_xfer(rhport, daddr, ep, buffer, n);
}

void tuh_cdc_mount_cb(uint8_t i) {              /* the first one is it */
    tuh_itf_info_t info;
    if (which >= 0 || !tuh_cdc_itf_get_info(i, &info)) return;
    which = i;
    awaited = info.daddr;
    speed = AT_FIRST;
    step = CALM;
    asked = false;
    wants_reset = used;
}
void tuh_cdc_umount_cb(uint8_t i) {
    if (which != i) return;
    which = -1;
    awaited = a.daddr = 0;
    a.idle = a.rx_due = a.tx_due = asked = false;
    a.sending = 0;
}

/* ---- orders ---- */

/* The bridge has passed on all that was written */
static bool drained(void) {
    const uint32_t now = time_us_32();
    if (out_head != out_tail || a.sending || a.tx_due || (int32_t)(now - a.sent_at) < 0) return false;
    a.sent_at = now;                            /* never older than half the timer's range */
    return true;
}

static void answered(tuh_xfer_t *x) {           /* one that is refused all the time is given up */
    asked = false;
    if (x->result != XFER_RESULT_SUCCESS && ++tries < TRIES) return;
    tries = 0;
    switch (step) {
    case RTS_ON: hold = net_ms(); step = RTS_HOLD; break;
    case RTS_OFF: started = net_ms(); step = CALM; break;
    case CLEAR_IN: hcd_edpt_clear_stall(a.rhport, a.daddr, a.in); step = CLEAR_OUT; break;
    case CLEAR_OUT: hcd_edpt_clear_stall(a.rhport, a.daddr, a.out); a.failed = 0; step = CALM; break;
    case NEW_SPEED: speed = hold; in_tail = in_head; step = CALM; break;
    default: break;
    }
}
static void stop(void) {
    const uint32_t irq = save_and_disable_interrupts();
    hcd_edpt_abort_xfer(a.rhport, a.daddr, a.in);
    hcd_edpt_abort_xfer(a.rhport, a.daddr, a.out);
    a.rx_due = a.tx_due = false;
    a.idle = true;
    a.sending = 0;
    restore_interrupts(irq);
}
static bool clear_halt(uint8_t ep) {            /* the endpoint, and with it the count of its packets, begin anew */
    const tusb_control_request_t r = { .bmRequestType_bit = { .recipient = TUSB_REQ_RCPT_ENDPOINT, .type = TUSB_REQ_TYPE_STANDARD, .direction = TUSB_DIR_OUT },
                                       .bRequest = TUSB_REQ_CLEAR_FEATURE, .wValue = TUSB_REQ_FEATURE_EDPT_HALT, .wIndex = ep };
    tuh_xfer_t x = { .daddr = a.daddr, .setup = &r, .complete_cb = answered };
    return tuh_control_xfer(&x);
}

void usbserial_task(void) {
    if (!a.daddr) return;
    if (!asked) switch (step) {
    case CALM:
        /* One acknowledgement that the adapter did not hear, and it repeats a packet that the controller
         * does not want again */
        if (a.failed > 3) { stop(); step = CLEAR_IN; }
        else if (wants_reset) { wants_reset = false; step = RTS_ON; }
        else if (speed != wanted && drained()) { hold = wanted; step = NEW_SPEED; }
        break;
    /* Bit 1 is RTS: with the usual circuit of a CH340C and an ESP32 it holds the reset; DTR stays off, so that
     * the ESP32 starts its program */
    case RTS_ON: asked = tuh_cdc_set_control_line_state((uint8_t)which, 2, answered, 0); break;
    case RTS_HOLD: if (net_ms() - hold >= RESET_MS) step = RTS_OFF; break;
    case RTS_OFF: asked = tuh_cdc_set_control_line_state((uint8_t)which, 0, answered, 0); break;
    case CLEAR_IN: asked = clear_halt(a.in); break;
    case CLEAR_OUT: asked = clear_halt(a.out); break;
    case NEW_SPEED: asked = tuh_cdc_set_baudrate((uint8_t)which, hold, answered, 0); break;
    }
    usbserial_go_on();
}
void usbserial_go_on(void) {
    if (!a.daddr || step == CLEAR_IN || step == CLEAR_OUT || (a.failed && net_ms() - a.failed_at < 2)) return;
    const uint32_t irq = save_and_disable_interrupts();
    on_usb();
    if (a.idle) rx_start();
    if (!a.sending) tx_start();
    restore_interrupts(irq);
}

void usbserial_use(bool on) { used = on; wants_reset = on && a.daddr; }
bool usbserial_there(void) { return a.daddr; }
void usbserial_speed(uint32_t baud) { wanted = baud; in_tail = in_head; }
bool usbserial_ready(void) { return a.daddr && step == CALM && !wants_reset && speed == wanted; }
void usbserial_reset(void) { wants_reset = true; }
uint32_t usbserial_awake(void) { return step == CALM && !wants_reset ? net_ms() - started : 0; }
#else
void usbserial_use(bool on) { (void)on; }
bool usbserial_there(void) { return false; }
void usbserial_speed(uint32_t baud) { (void)baud; }
bool usbserial_ready(void) { return true; }
void usbserial_reset(void) { }
uint32_t usbserial_awake(void) { return 0; }
void usbserial_go_on(void) { }
void usbserial_task(void) { }
#endif
