/*
 * pico-pxa: the SD card.
 * SPDX-License-Identifier: MIT
 *
 * The disk for the computer is a third function of the USB console's device: a card reader, empty
 * until card_to_computer(), which takes the USB port for it if need be (usb.c). TinyUSB runs in an interrupt (the SDK's stdio_usb), so its callbacks
 * only note what is wanted; card_poll() reads and writes the card, from the main loop.
 */
#include <stdio.h>
#include <string.h>

#include "frank/storage.h"
#include "pico/stdlib.h"

#include "card.h"
#include "ce.h"
#include "usb.h"

#include "ff.h"
#include "diskio.h"

card_state_t card_state;
const char *card_folder = "/";

bool card_mount(void) {
    card_state = CARD_OUT;
    if (frank_sd_mount() != FR_OK) return false;
    card_state = CARD_HERE;
    ce_files_back();
    if (f_mkdir("/PXA") == FR_OK) printf("a new folder on the card for programs: /PXA\n");
    card_folder = f_chdir("/PXA") == FR_OK ? "/PXA/" : "/";
    return true;
}
void card_eject(void) {
    ce_files_away();
    f_mount(NULL, "", 0);
    card_state = CARD_OUT;
}

#if PXA_USB_DISK
#include "hardware/sync.h"
#include "tusb.h"

static uint32_t sectors;
static volatile bool offered, ejected;          /* the card is in the reader; the computer has ejected it */
static volatile bool changed;                   /* since the computer last asked: what it remembers is old */
static struct { uint32_t lba, bytes; uint8_t *data; bool write; } work;
static volatile bool work_waits;
static bool replugged;                          /* since the card was offered */
static uint32_t silent_since;

bool card_can_be_disk(void) { return true; }
bool card_has_computer(void) { return tud_ready(); }

/* As if the cable had been pulled and put back. A computer that has safely removed the device, the
 * disk and the console, waits for just that; until then it does not see what is offered. */
static void replug(void) {
    replugged = true;
    tud_disconnect();
    sleep_ms(500);                              /* a hub is asked for news every 255 ms */
    tud_connect();
}

bool card_to_computer(void) {
    if (card_state != CARD_HERE) return false;
    LBA_t n = 0;
    if (disk_ioctl(0, GET_SECTOR_COUNT, &n) != RES_OK || !n) return false;
    ce_files_away();
    f_mount(NULL, "", 0);
    sectors = (uint32_t)n;
    ejected = false;
    changed = true;
    card_state = CARD_AT_COMPUTER;
    offered = true;
    silent_since = time_us_32();
    replugged = usb_role() != USB_FOR_COMPUTER;
    if (replugged) usb_be(USB_FOR_COMPUTER, false);
    else if (!tud_ready()) replug();            /* its port is off or asleep */
    return true;
}
void card_take_back(void) {
    if (card_state != CARD_AT_COMPUTER) return;
    offered = ejected = false;
    card_poll();                                /* what still waits fails */
    disk_ioctl(0, CTRL_SYNC, NULL);
    card_mount();
}
bool card_poll(void) {
    bool any = work_waits;
    if (any) {
        bool ok = offered && (work.write ? disk_write(0, work.data, work.lba, work.bytes / 512)
                                         : disk_read(0, work.data, work.lba, work.bytes / 512)) == RES_OK;
        work_waits = false;
        if (usb_role() == USB_FOR_COMPUTER) {   /* still */
            tud_msc_async_io_done(ok ? (int32_t)work.bytes : TUD_MSC_RET_ERROR, false);
            stdio_flush();                      /* it runs TinyUSB's task, with stdio_usb's lock */
        }
    }
    if (ejected) {
        ejected = false;
        card_take_back();
    }
    if (offered && changed && !replugged) {     /* the computer looks at a reader every second or two */
        if (!tud_ready()) silent_since = time_us_32();
        else if (time_us_32() - silent_since > 5000000) replug();
    }
    return any;
}

static int32_t want(uint32_t lba, uint32_t offset, void *data, uint32_t bytes, bool write) {
    if (!offered || changed || offset || bytes % 512) return TUD_MSC_RET_ERROR;
    work.lba = lba;
    work.bytes = bytes;
    work.data = data;
    work.write = write;
    __dmb();
    work_waits = true;
    return TUD_MSC_RET_ASYNC;
}
int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void *data, uint32_t bytes) {
    (void)lun;
    return want(lba, offset, data, bytes, false);
}
int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *data, uint32_t bytes) {
    (void)lun;
    return want(lba, offset, data, bytes, true);
}
bool tud_msc_test_unit_ready_cb(uint8_t lun) {
    if (offered && !changed) return true;
    if (offered) tud_msc_set_sense(lun, SCSI_SENSE_UNIT_ATTENTION, 0x28, 0);    /* another medium */
    else tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3a, 0);                 /* none */
    if (offered) changed = false;
    return false;
}
void tud_msc_capacity_cb(uint8_t lun, uint32_t *count, uint16_t *size) {
    (void)lun;
    *count = offered ? sectors : 0;
    *size = 512;
}
bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power, bool start, bool load_eject) {
    (void)lun, (void)power;
    if (load_eject && !start && offered) {
        offered = false;
        ejected = true;
    }
    return true;
}
void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor[8], uint8_t product[16], uint8_t revision[4]) {
    (void)lun;
    memcpy(vendor, "pico-pxa", 8);
    memcpy(product, "SD card         ", 16);
    memcpy(revision, "1.0 ", 4);
}
int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const command[16], void *data, uint16_t bytes) {
    (void)data, (void)bytes;
    if (command[0] == 0x35) return 0;           /* SYNCHRONIZE CACHE: nothing is held back */
    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0);
    return -1;
}

/* The SDK's descriptor of its console, and the disk as one more interface (-Wl,--wrap) */
const uint8_t *__real_tud_descriptor_configuration_cb(uint8_t index);
const uint8_t *__wrap_tud_descriptor_configuration_cb(uint8_t index) {
    static uint8_t all[128];
    const uint8_t *console = __real_tud_descriptor_configuration_cb(index);
    uint32_t n = console[2] | console[3] << 8;
    const uint8_t disk[] = { TUD_MSC_DESCRIPTOR(console[4], 0, 0x03, 0x83, 64) };
    if (n + sizeof disk > sizeof all) return console;
    memcpy(all, console, n);
    memcpy(all + n, disk, sizeof disk);
    all[2] = (uint8_t)(n + sizeof disk);        /* wTotalLength, below 256 */
    all[4]++;                                   /* bNumInterfaces */
    return all;
}
#else
bool card_can_be_disk(void) { return false; }
bool card_has_computer(void) { return false; }
bool card_to_computer(void) { return false; }
void card_take_back(void) {}
bool card_poll(void) { return false; }
#endif
