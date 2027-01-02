/*
 * pico-pxa: the windows of the Win keys.
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "frank/audio.h"
#include "frank/input.h"
#include "frank/platform.h"
#include "frank/storage.h"
#include "frank/video.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "hardware/vreg.h"
#include "pico/stdlib.h"

#include "board_name.h"
#include "card.h"
#include "ce.h"
#include "input.h"
#include "network.h"
#include "screen.h"
#include "sound.h"
#include "terminal.h"
#include "ui.h"
#include "usb.h"

enum { MOD_CTRL = 0x11, MOD_ALT = 0x44, MOD_WIN = 0x88 };

static enum { W_NONE, W_DISK, W_SETTINGS, W_DEVICES, W_FILES } shown;
static uint32_t picked;
static char program[132];                       /* "\"/PXA/name.exe\"" */
static bool program_waits;
static volatile bool over;                      /* the windows are over a program, and the keys are theirs */
static bool program_ends;

static void restart(bool bootsel) {
    ce_files_away();                            /* those of a program that runs: whole on the card */
    frank_reboot_clean(bootsel);
}

/* ---- the settings: /PXA/config.ini ---- */

#define CONFIG "config.ini"
enum { VIDEO_AUTO, VIDEO_HDMI, VIDEO_VGA };
typedef struct { uint32_t video, cpu, psram, screen, sound, volume, gapi_arrow, nes_mouse, numpad_mouse, speed, usb, smooth, network, net_speed; int32_t zone; } settings_t;    /* the clocks in MHz */
static settings_t set = { VIDEO_AUTO, FRANK_CPU_MHZ, FRANK_PSRAM_MHZ, 0, FRANK_AUDIO_AUTO, SOUND_MAX, 0, 0, 0, 4, USB_FOR_KEYBOARD, 0, NETWORK_NONE, 0, 0 }, edited;

/* The clocks: this image's own, which its board is tuned for, and lower ones, always safe */
static const uint16_t cpu_choice[] = { FRANK_CPU_MHZ, 504, 378, 252 };
static const uint16_t psram_choice[] = { FRANK_PSRAM_MHZ, 126, 101, 84, 63 };
static const char *const video_name[] = { "auto", "hdmi", "vga" }, *const screen_name[] = { "auto", "320x240", "240x320", "240x320-left", "240x320-right" };       /* SCREEN_... */
static const char *const arrow_name[] = { [CE_ARROW_AUTO] = "auto", [CE_ARROW_SHOWN] = "shown", [CE_ARROW_HIDDEN] = "hidden" };
static const char *const sound_name[] = { [FRANK_AUDIO_AUTO] = "auto", [FRANK_AUDIO_I2S] = "i2s", [FRANK_AUDIO_PWM] = "pwm", [FRANK_AUDIO_HDMI] = "hdmi" };
static const char *const speed_name[] = { "1/4x", "1/3x", "1/2x", "2/3x", "1x", "1.5x", "2x", "3x", "4x" };
static const char *const usb_name[] = { [USB_FOR_KEYBOARD] = "host", [USB_FOR_COMPUTER] = "device" };

static const uint32_t net_speeds[] = { 0, 115200, 230400, 460800, 921600 };    /* 0: the module's usual one */
static const char *const smooth_name[] = { "large", "all", "none" };           /* ce_font_smooth */

/* The pins of an NES pad and a PS/2 mouse, when a module has them: known before the input starts */
static const uint8_t shared_pins[] = {
#ifdef FRANK_PS2_MOUSE_CLK
    FRANK_PS2_MOUSE_CLK,
#endif
#ifdef FRANK_NESPAD_CLK
    FRANK_NESPAD_CLK, FRANK_NESPAD_LATCH, FRANK_NESPAD_DATA,
#endif
    0xff                                        /* none: some boards have neither */
};
static bool nespad_free(void) {
#ifdef FRANK_NESPAD_CLK
    return !input_no_nespad && !network_takes(FRANK_NESPAD_CLK) && !network_takes(FRANK_NESPAD_LATCH) && !network_takes(FRANK_NESPAD_DATA);
#else
    return true;
#endif
}

/* What needs no restart */
static void settings_apply(void) {
    screen_choice = set.screen;
    sound_set(set.sound, set.volume);
    ce_gapi_arrow = set.gapi_arrow;
    input_nes_mouse = set.nes_mouse;
    input_numpad_mouse = set.numpad_mouse;
    input_mouse_speed = set.speed;
    ce_font_smooth = set.smooth;
    usb_be(set.usb, true);
    ce_time_zone = set.zone;
    network_be(set.network, net_speeds[set.net_speed]);
    frank_input_set_nespad(nespad_free());
}

static bool can_choose_video(void) {
#if FRANK_VIDEO_AUTO
    return true;
#else
    return false;
#endif
}

void ui_settings_load(void) {
    static FIL f;
    char text[700], name[24], value[16];
    UINT n = 0;
    if (card_state != CARD_HERE || f_open(&f, CONFIG, FA_READ) != FR_OK) return;
    f_read(&f, text, sizeof text - 1, &n);
    f_close(&f);
    text[n] = 0;
    for (char *line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        if (sscanf(line, " %23[a-z_] = %15[a-z0-9-]", name, value) != 2) continue;
        uint32_t v = strtoul(value, NULL, 10);
        if (!strcmp(name, "video"))
            for (uint32_t i = 0; i < count_of(video_name); i++) if (!strcmp(value, video_name[i])) set.video = i;
        if (!strcmp(name, "screen") && !strcmp(value, screen_name[SCREEN_TALL])) set.screen = SCREEN_TALL;      /* before v1.70, whose other choice was no choice */
        if (!strcmp(name, "picture"))
            for (uint32_t i = 0; i < count_of(screen_name); i++) if (!strcmp(value, screen_name[i])) set.screen = i;
        if (!strcmp(name, "sound"))
            for (uint32_t i = 0; i < count_of(sound_name); i++) if (!strcmp(value, sound_name[i])) set.sound = i;
        if (!strcmp(name, "volume") && v <= SOUND_MAX) set.volume = v;
        if (!strcmp(name, "gapi_arrow") && v) set.gapi_arrow = CE_ARROW_SHOWN;         /* the same */
        if (!strcmp(name, "arrow"))
            for (uint32_t i = 0; i < count_of(arrow_name); i++) if (!strcmp(value, arrow_name[i])) set.gapi_arrow = i;
        if (!strcmp(name, "nes_mouse")) set.nes_mouse = v != 0;
        if (!strcmp(name, "numpad_mouse")) set.numpad_mouse = v != 0;
        if (!strcmp(name, "mouse_sensitivity") && v < count_of(speed_name)) set.speed = v;
        if (!strcmp(name, "usb"))
            for (uint32_t i = 0; i < count_of(usb_name); i++) if (!strcmp(value, usb_name[i])) set.usb = i;
        if (!strcmp(name, "smooth_letters"))
            for (uint32_t i = 0; i < count_of(smooth_name); i++) if (!strcmp(value, smooth_name[i])) set.smooth = i;
        if (!strcmp(name, "network"))
            for (uint32_t i = 0; i < network_kinds; i++) if (!strcmp(value, network_name(i)) && network_can(i)) set.network = i;
        if (!strcmp(name, "network_speed"))
            for (uint32_t i = 0; i < count_of(net_speeds); i++) if (v == net_speeds[i]) set.net_speed = i;
        if (!strcmp(name, "time_zone") && (int32_t)v >= -12 && (int32_t)v <= 14) set.zone = (int32_t)v;
        if (!strcmp(name, "cpu_mhz"))
            for (uint32_t i = 0; i < count_of(cpu_choice); i++) if (v == cpu_choice[i] && v <= FRANK_CPU_MHZ) set.cpu = v;
        if (!strcmp(name, "psram_mhz"))
            for (uint32_t i = 0; i < count_of(psram_choice); i++) if (v == psram_choice[i] && v <= FRANK_PSRAM_MHZ) set.psram = v;
    }
    settings_apply();
    if (can_choose_video() && set.video != VIDEO_AUTO)
        frank_video_select_output(set.video == VIDEO_VGA ? FRANK_VIDEO_OUTPUT_VGA : FRANK_VIDEO_OUTPUT_HDMI);
    if (set.cpu != FRANK_CPU_MHZ) {             /* the voltage stays; the flash as murr has it off the board's own clock */
        frank_clocks_apply(set.cpu, FRANK_VREG, 66, -1);
        frank_psram_retime(set.psram);
        card_mount();                           /* its clock came from the CPU's */
    } else if (set.psram != FRANK_PSRAM_MHZ) frank_psram_retime(set.psram);
    if (set.cpu != FRANK_CPU_MHZ || set.psram != FRANK_PSRAM_MHZ) frank_clocks_report();
}
static bool settings_save(void) {
    static FIL f;
    char text[560];
    UINT done = 0;
    int n = snprintf(text, sizeof text, "video = %s\r\ncpu_mhz = %lu\r\npsram_mhz = %lu\r\npicture = %s\r\n"
                     "sound = %s\r\nvolume = %lu\r\narrow = %s\r\nnes_mouse = %lu\r\nnumpad_mouse = %lu\r\nmouse_sensitivity = %lu\r\nusb = %s\r\nsmooth_letters = %s\r\n"
                     "network = %s\r\nnetwork_speed = %lu\r\ntime_zone = %ld\r\n", video_name[edited.video],
                     (unsigned long)edited.cpu, (unsigned long)edited.psram, screen_name[edited.screen],
                     sound_name[edited.sound], (unsigned long)edited.volume, arrow_name[edited.gapi_arrow], (unsigned long)edited.nes_mouse,
                     (unsigned long)edited.numpad_mouse, (unsigned long)edited.speed, usb_name[edited.usb], smooth_name[edited.smooth],
                     network_name(edited.network), (unsigned long)net_speeds[edited.net_speed], (long)edited.zone);
    if (card_state != CARD_HERE || f_open(&f, CONFIG, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    bool ok = f_write(&f, text, n, &done) == FR_OK && done == (UINT)n;
    return f_close(&f) == FR_OK && ok;
}

/* The next lower or higher clock of a list */
static void turn(uint32_t *value, const uint16_t *choice, uint32_t n, bool up) {
    uint32_t best = 0;
    for (uint32_t i = 0; i < n; i++)
        if (choice[i] <= choice[0] && (up ? choice[i] > *value && (!best || choice[i] < best) : choice[i] < *value && choice[i] > best))
            best = choice[i];
    if (best) *value = best;
}

/* The next output that is there; AUTO always is */
static void turn_sound(bool up) {
    const uint32_t n = count_of(sound_name);
    do edited.sound = (edited.sound + (up ? 1 : n - 1)) % n; while (!frank_audio_available(edited.sound));
}

static void turn_network(bool up) {
    do edited.network = (edited.network + (up ? 1 : network_kinds - 1)) % network_kinds; while (!network_can(edited.network));
}

enum { S_VIDEO, S_CPU, S_PSRAM, S_SCREEN, S_SOUND, S_VOLUME, S_ARROW, S_NES_MOUSE, S_NUMPAD_MOUSE, S_SPEED, S_USB, S_SMOOTH, S_NETWORK, S_NET_SPEED, S_ZONE, S_ROWS,
       S_INFO = S_ROWS + 3, S_WARNING = S_INFO + 5 };
_Static_assert(S_WARNING + 3 <= WINDOW_ROWS, "the window's rows: terminal.h");
static bool settings_changed(void) { return memcmp(&set, &edited, sizeof set); }
/* The rest settings_apply() does */
static bool needs_restart(void) {
    for (uint32_t i = 0; i < count_of(shared_pins); i++) if (network_uses(set.network, shared_pins[i]) != network_uses(edited.network, shared_pins[i])) return true;
    return set.video != edited.video || set.cpu != edited.cpu || set.psram != edited.psram;
}

static void draw_settings(void) {
    char value[S_ROWS][28];
    static const char *const label[S_ROWS] = { "Monitor:", "RP2350 clock:", "PSRAM clock, at most:", "Programs' screen:",
                                                "Sound:", "Volume:", "Arrow over GAPI games:", "NES Mouse:", "NumPad Mouse (NumLock off):", "Mouse speed:", "USB port:", "Smooth letters:", "Network:", "Network speed:", "Time zone:" };
    static const char *const video[] = { "Auto", "HDMI", "VGA" };
    static const char *const sound[] = { [FRANK_AUDIO_AUTO] = "Auto", [FRANK_AUDIO_I2S] = "I2S", [FRANK_AUDIO_PWM] = "PWM", [FRANK_AUDIO_HDMI] = "HDMI" };
    if (can_choose_video()) snprintf(value[S_VIDEO], sizeof value[0], "< %s >", video[edited.video]);
    else snprintf(value[S_VIDEO], sizeof value[0], "%s", frank_video_output() == FRANK_VIDEO_OUTPUT_VGA ? "VGA" : "HDMI");
    snprintf(value[S_CPU], sizeof value[0], "< %lu MHz >", (unsigned long)edited.cpu);
    snprintf(value[S_PSRAM], sizeof value[0], "< %lu MHz >", (unsigned long)edited.psram);
    snprintf(value[S_SCREEN], sizeof value[0], "< %s >", (const char *[]){ "Auto", "320x240", "240x320", "240x320, turned left", "240x320, turned right" }[edited.screen]);
    snprintf(value[S_SOUND], sizeof value[0], "< %s >", sound[edited.sound]);
    snprintf(value[S_VOLUME], sizeof value[0], "< %lu >", (unsigned long)edited.volume);
    snprintf(value[S_ARROW], sizeof value[0], "< %s >", edited.gapi_arrow == CE_ARROW_AUTO ? "Auto" : edited.gapi_arrow == CE_ARROW_SHOWN ? "Shown" : "Hidden");
    snprintf(value[S_NES_MOUSE], sizeof value[0], "< %s >", edited.nes_mouse ? "Enabled" : "Disabled");
    snprintf(value[S_NUMPAD_MOUSE], sizeof value[0], "< %s >", edited.numpad_mouse ? "Enabled" : "Disabled");
    snprintf(value[S_SPEED], sizeof value[0], "< %s >", speed_name[edited.speed]);
    snprintf(value[S_USB], sizeof value[0], usb_can_change() ? "< %s >" : "%s",
             (usb_can_change() ? edited.usb : usb_role()) == USB_FOR_COMPUTER ? "Computer" : "Keyboard, stick");
    snprintf(value[S_SMOOTH], sizeof value[0], "< %s >", edited.smooth == 0 ? "Large" : edited.smooth == 1 ? "All" : "None");
    snprintf(value[S_NETWORK], sizeof value[0], "< %s >", network_label(edited.network));
    if (net_speeds[edited.net_speed]) snprintf(value[S_NET_SPEED], sizeof value[0], "< %lu >", (unsigned long)net_speeds[edited.net_speed]);
    else strcpy(value[S_NET_SPEED], "< Auto >");
    snprintf(value[S_ZONE], sizeof value[0], "< UTC%+ld >", (long)edited.zone);
    for (uint32_t i = 0; i < S_ROWS; i++) window_line(2 + i, i == picked ? ST_PICKED : ST_NORMAL, "  %-30s%s", label[i], value[i]);

    uint32_t hz = clock_get_hz(clk_sys), div = (qmi_hw->m[1].timing & QMI_M1_TIMING_CLKDIV_BITS) >> QMI_M1_TIMING_CLKDIV_LSB;
    window_line(S_INFO, ST_DIM, "  pico-pxa %s on %s", PXA_VERSION, FRANK_BOARD_NAME);
    window_line(S_INFO + 1, ST_DIM, "  Now: RP2350 %lu MHz, PSRAM %u MB at %lu MHz", (unsigned long)(hz / 1000000),
                (unsigned)(frank_psram_size() >> 20), (unsigned long)(hz / 1000000 / (div ? div : 256)));
    uint32_t left;
    plat_memory(&left);
    window_line(S_INFO + 2, ST_DIM, "  Free: SRAM %u KB, PSRAM %u KB", (unsigned)(frank_sram_free() >> 10), (unsigned)(left >> 10));
    window_line(S_INFO + 3, ST_DIM, "  Picture: %s (%s), sound: %s", frank_video_output() == FRANK_VIDEO_OUTPUT_VGA ? "VGA" : "HDMI",
                frank_video_backend(), frank_audio_name());
    if (needs_restart()) window_line(S_WARNING, ST_WARNING, "  The changes take effect after a restart");
    else window_line(S_WARNING, ST_NORMAL, " ");
    window_line(S_WARNING + 1, ST_TITLE, "  \x18\x19: item  \x1b\x1a: change  Enter: %s  Esc: cancel",
                needs_restart() ? "save and restart" : settings_changed() ? "save" : "close");
}
static void open_settings(void) {
    shown = W_SETTINGS;
    edited = set;
    picked = 0;
    window_open(S_WARNING + 3, " Settings ");
    draw_settings();
}

/* ---- the devices ---- */

enum { D_CARD, D_DISK, D_PROGRAM, D_FIRMWARE, D_STICK };
#if FRANK_USB_MSC
#define D_ROWS (D_STICK + 1)
#else
#define D_ROWS D_STICK
#endif

static void draw_devices(void) {
    static const char *const label[] = { "SD card", "USB disk", "Program", "Firmware", "USB stick" };
    char what[40];
    for (uint32_t i = 0; i < D_ROWS; i++) {
        const char *action = "";
        what[0] = 0;
        switch (i) {
        case D_CARD: {
            FFDIR d;
            action = card_state == CARD_HERE ? "[Eject]" : "[Mount]";
            if (card_state == CARD_HERE && f_opendir(&d, "/") == FR_OK) {
                const FATFS *fs = d.obj.fs;
                uint32_t mb = (uint32_t)((uint64_t)(fs->n_fatent - 2) * fs->csize / 2048);
                snprintf(what, sizeof what, "%s, %lu MB", fs->fs_type == FS_EXFAT ? "exFAT" : fs->fs_type == FS_FAT32 ? "FAT32" : "FAT",
                         (unsigned long)mb);
                f_closedir(&d);
            } else strcpy(what, "none");
            break;
        }
        case D_DISK:
            strcpy(what, card_can_be_disk() ? "the card for the computer" : "not in this image");
            if (card_can_be_disk()) action = "[Connect]";
            break;
        case D_PROGRAM:
            strcpy(what, over ? "the one that runs" : "run one from the card");
            action = over ? "[End]" : "[Select]";
            break;
        case D_FIRMWARE: strcpy(what, "restart to load a new one"); action = "[BOOTSEL]"; break;
        case D_STICK:
            strcpy(what, usb_role() == USB_FOR_COMPUTER && usb_can_change() ? "none: the port is for a computer" : frank_usb_disk_mounted() ? "1:/" : frank_usb_disk_present() ? "no file system" : "none");
            if (frank_usb_disk_mounted()) action = "[Eject]";
            break;
        }
        window_line(2 + i, i == picked ? ST_PICKED : ST_NORMAL, "  %-12s%-34s%s", label[i], what, action);
    }
    window_line(D_ROWS + 3, ST_TITLE, "  \x18\x19: device  Enter: select  Esc: close");
}
static void open_devices(void) {
    shown = W_DEVICES;
    picked = 0;
    window_open(D_ROWS + 5, " Devices ");
    draw_devices();
}

/* ---- the programs on the card ---- */

typedef struct { char name[63]; bool folder; } entry_t;
enum { MAX_ENTRIES = 500, FILE_ROWS = WINDOW_ROWS - 5 };
static entry_t *entries;                        /* in PSRAM */
static uint32_t n_entries, top;
static char folder[64];                         /* "/PXA/" */

static int by_name(const void *a, const void *b) {
    const entry_t *x = a, *y = b;
    return x->folder != y->folder ? y->folder - x->folder : strcasecmp(x->name, y->name);
}
static void draw_files(void) {
    if (picked < top) top = picked;
    if (picked >= top + FILE_ROWS) top = picked - FILE_ROWS + 1;
    window_line(1, ST_DIM, "  %s", folder);
    for (uint32_t r = 0; r < FILE_ROWS; r++) {
        uint32_t i = top + r;
        if (i < n_entries) window_line(2 + r, i == picked ? ST_PICKED : ST_NORMAL, entries[i].folder ? "  [%s]" : "  %s", entries[i].name);
        else window_line(2 + r, ST_NORMAL, "%s", !n_entries && !r ? "  no programs here" : " ");
    }
    window_line(FILE_ROWS + 3, ST_TITLE, "  \x18\x19: file  Enter: run or open  Backspace: up  Esc: back");
}
static bool can_run(const char *name) {         /* a program, a shortcut to one, or what installs one */
    const size_t n = strlen(name);
    return n > 4 && (!strcasecmp(name + n - 4, ".exe") || !strcasecmp(name + n - 4, ".lnk") || !strcasecmp(name + n - 4, ".cab"));
}
static void read_folder(void) {
    FFDIR d;
    FILINFO fi;
    uint32_t up = strcmp(folder, "/") != 0;     /* ".." is the first */
    n_entries = picked = top = 0;
    if (up) entries[n_entries++] = (entry_t){ "..", true };
    /* without the last slash, which only the root has */
    char path[sizeof folder];
    strcpy(path, folder);
    if (path[1]) path[strlen(path) - 1] = 0;
    if (f_opendir(&d, path) == FR_OK) {
        while (n_entries < MAX_ENTRIES && f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
            size_t n = strlen(fi.fname);
            bool dir = fi.fattrib & AM_DIR;
            if (n >= sizeof entries->name || fi.fattrib & AM_HID || (!dir && !can_run(fi.fname))) continue;
            strcpy(entries[n_entries].name, fi.fname);
            entries[n_entries++].folder = dir;
        }
        f_closedir(&d);
    }
    qsort(entries + up, n_entries - up, sizeof *entries, by_name);
    if (n_entries > up) picked = up;
    draw_files();
}
static void open_files(void) {
    if (card_state != CARD_HERE) return;
    if (!entries && !(entries = frank_psram_malloc(MAX_ENTRIES * sizeof *entries))) return;
    shown = W_FILES;
    strcpy(folder, card_folder);
    window_open(WINDOW_ROWS, " Select a program ");
    read_folder();
}
static void folder_up(void) {
    char left[sizeof folder];
    if (!folder[1]) return;
    folder[strlen(folder) - 1] = 0;
    char *name = strrchr(folder, '/') + 1;
    strcpy(left, name);
    *name = 0;
    read_folder();
    for (uint32_t i = 0; i < n_entries; i++) if (!strcmp(entries[i].name, left)) picked = i;
    draw_files();
}

/* ---- the card at the computer ---- */

static bool lent(void) { return usb_can_change() && set.usb != USB_FOR_COMPUTER; }      /* the port, for the time the window is there */
static void draw_disk(void) {
    char left[24] = "";
    if (usb_seconds_left() != ~0u) snprintf(left, sizeof left, ": %lu s", (unsigned long)usb_seconds_left());
    window_line(2, ST_NORMAL, "  The SD card is a disk of the computer at the USB port.");
    window_line(3, ST_NORMAL, "  Copy programs to its folder \\PXA.");
    window_line(5, ST_DIM, "  %s%s", card_has_computer() ? "The computer sees the device" : "Waiting for the computer", left);
    window_line(6, ST_DIM, "  %s", lent() ? "The port is for a keyboard or a stick again after that" : " ");
    window_line(7, ST_TITLE, "  When done, eject it on the computer: this window closes");
    window_line(8, ST_TITLE, "  Esc, Win+F10: take the card back now");
}
static void open_disk(void) {
    if (!card_to_computer()) {
        shown = W_DISK;                         /* any key closes it: the card is not there */
        window_open(6, " USB disk ");
        window_line(2, ST_WARNING, "  %s", card_can_be_disk() ? "No SD card" : "Not in this image: its USB port is no disk");
        window_line(3, ST_TITLE, "  Press any key");
        return;
    }
    shown = W_DISK;
    window_open(10, " USB disk ");
    draw_disk();
}

/* ---- keys ---- */

static void close(void) {
    window_close();
    shown = W_NONE;
}
static void close_disk(void) {
    card_take_back();
    usb_be(set.usb, true);
    close();
}
static volatile uint8_t wanted;                 /* a Win key pressed while a program runs */
bool ui_waits(void) { return wanted; }

static bool hot_key(uint8_t key) {
    if (key < 0x43 || key > 0x45) return false;
    if (shown == W_DISK) {                      /* first the card back */
        if (key == 0x43 || card_state != CARD_AT_COMPUTER) close_disk();
        if (key == 0x43 || card_state == CARD_AT_COMPUTER) return true;
    }
    if (key == 0x43) open_disk();
    else if (key == 0x44) shown == W_SETTINGS ? close() : open_settings();
    else shown == W_DEVICES ? close() : open_devices();
    return true;
}

static void move(uint8_t key, uint32_t rows) {
    uint32_t page = shown == W_FILES ? FILE_ROWS : rows;
    if (!rows) return;
    if (key == 0x52) picked = picked ? picked - 1 : rows - 1;
    if (key == 0x51) picked = picked + 1 < rows ? picked + 1 : 0;
    if (key == 0x4b) picked = picked > page ? picked - page : 0;
    if (key == 0x4e) picked = picked + page < rows ? picked + page : rows - 1;
    if (key == 0x4a) picked = 0;
    if (key == 0x4d) picked = rows - 1;
}

bool ui_key(const frank_key_t *k) {
    if (k->key == 0x4c && k->modifiers & MOD_CTRL && k->modifiers & MOD_ALT) restart(false);
    if (k->modifiers & MOD_WIN && hot_key(k->key)) return true;
    if (shown == W_NONE) return false;
    bool enter = k->key == 0x28 || k->key == 0x58, esc = k->key == 0x29;
    if (k->key >= 0xe0) return true;            /* Shift and the like */
    switch (shown) {
    case W_DISK:
        if (esc || card_state != CARD_AT_COMPUTER) close_disk();
        break;
    case W_SETTINGS:
        move(k->key, S_ROWS);
        if (k->key == 0x4f || k->key == 0x50) {
            bool up = k->key == 0x4f;
            if (picked == S_VIDEO && can_choose_video()) edited.video = (edited.video + (up ? 1 : 2)) % 3;
            if (picked == S_CPU) turn(&edited.cpu, cpu_choice, count_of(cpu_choice), up);
            if (picked == S_SCREEN) edited.screen = (edited.screen + (up ? 1 : count_of(screen_name) - 1)) % count_of(screen_name);
            if (picked == S_SOUND) turn_sound(up);
            if (picked == S_VOLUME && (up ? edited.volume < SOUND_MAX : edited.volume)) edited.volume += up ? 1 : -1;
            if (picked == S_ARROW) edited.gapi_arrow = (edited.gapi_arrow + (up ? 1 : 2)) % 3;
            if (picked == S_NES_MOUSE) edited.nes_mouse ^= 1;
            if (picked == S_NUMPAD_MOUSE) edited.numpad_mouse ^= 1;
            if (picked == S_SPEED && (up ? edited.speed < count_of(speed_name) - 1 : edited.speed)) edited.speed += up ? 1 : -1;
            if (picked == S_USB && usb_can_change()) edited.usb ^= 1;
            if (picked == S_SMOOTH) edited.smooth = (edited.smooth + (up ? 1 : 2)) % 3;
            if (picked == S_NETWORK) turn_network(up);
            if (picked == S_NET_SPEED) edited.net_speed = (edited.net_speed + (up ? 1 : count_of(net_speeds) - 1)) % count_of(net_speeds);
            if (picked == S_ZONE && (up ? edited.zone < 14 : edited.zone > -12)) edited.zone += up ? 1 : -1;
            if (picked == S_PSRAM) turn(&edited.psram, psram_choice, count_of(psram_choice), up);
        }
        draw_settings();
        if (esc || (enter && !settings_changed())) close();
        else if (enter) {
            if (settings_save()) {
                if (needs_restart()) restart(false);
                set = edited;
                settings_apply();
                close();
                break;
            }
            window_line(S_WARNING, ST_WARNING, "  Cannot write %s%s on the card", card_folder, CONFIG);
        }
        break;
    case W_DEVICES:
        move(k->key, D_ROWS);
        if (esc) { close(); break; }
        if (enter) {
            if (picked == D_CARD) {
                window_line(D_ROWS + 3, ST_WARNING, "  Wait...");
                if (card_state == CARD_HERE) card_eject(); else card_mount();
            }
            if (picked == D_DISK && card_can_be_disk()) { open_disk(); break; }
            if (picked == D_PROGRAM && over) { program_ends = true; close(); break; }
            if (picked == D_PROGRAM) { open_files(); if (shown == W_FILES) break; }
            if (picked == D_FIRMWARE) restart(true);
            if (picked == D_STICK && frank_usb_disk_mounted()) frank_usb_disk_eject();
        }
        draw_devices();
        break;
    case W_FILES:
        move(k->key, n_entries);
        if (esc) { open_devices(); picked = D_PROGRAM; draw_devices(); break; }
        if (k->key == 0x2a || (enter && picked < n_entries && !strcmp(entries[picked].name, ".."))) { folder_up(); break; }
        if (enter && picked < n_entries) {
            const char *name = entries[picked].name;
            if (entries[picked].folder) {
                if (strlen(folder) + strlen(name) + 2 > sizeof folder) break;
                strcat(strcat(folder, name), "/");
                read_folder();
            } else {
                snprintf(program, sizeof program, "\"%s%s\"", folder, name);
                program_waits = true;
                close();
            }
            break;
        }
        draw_files();
        break;
    default: break;
    }
    return true;
}

const char *ui_program(void) {
    if (!program_waits) return NULL;
    program_waits = false;
    printf("\r> run %s\n", program);         /* over what is typed */
    return program;
}

void ui_poll(void) {
    static uint32_t was;
    if (usb_role() == USB_FOR_COMPUTER) usb_poll();
    if (wanted) {
        uint8_t key = wanted;
        wanted = 0;
        hot_key(key);
    }
#if FRANK_USB_MSC
    if (frank_usb_disk_poll() && shown == W_DEVICES) draw_devices();
#endif
    if (shown == W_DISK && card_can_be_disk()) {
        uint32_t now = card_has_computer() ? 0 : usb_seconds_left();
        if (card_state == CARD_HERE) close_disk();                                  /* the computer has ejected it */
        else if (card_state == CARD_AT_COMPUTER && usb_role() != USB_FOR_COMPUTER) close_disk();    /* it has gone, or never came */
        else if (card_state == CARD_AT_COMPUTER && now != was) { was = now; draw_disk(); }
    }
}

void ui_poll_running(void) {
    if (over) return;
    frank_input_poll();
    for (frank_key_t k; frank_input_key(&k);) {
        if (k.down && k.key == 0x4c && k.modifiers & MOD_CTRL && k.modifiers & MOD_ALT) frank_reboot_clean(false);
        if (k.modifiers & MOD_WIN && k.key >= 0x43 && k.key <= 0x45) { if (k.down) wanted = k.key; }
        else input_key(k.key, k.down);
    }
    input_mouse();
    if (wanted) ce_pause();
}

bool ui_over_program(void) {
    over = true;
    program_ends = false;
    input_pause();
    ui_poll();
    screen_menu(true);
    while (shown != W_NONE) {
        frank_input_poll();
        for (frank_key_t k; shown != W_NONE && frank_input_key(&k);) {
            input_not_its(k.key, k.down);
            if (k.down) ui_key(&k);
        }
        ui_poll();
        network_poll();
        if (!card_poll()) sleep_ms(1);
    }
    screen_menu(false);
    input_resume();
    over = false;
    return program_ends;
}
