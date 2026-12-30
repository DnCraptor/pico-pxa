/*
 * pico-pxa: commands to a module and its answers, and the search for one.
 * SPDX-License-Identifier: MIT
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "at.h"
#include "serial.h"

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif

at_answer_t at_answer;
char at_line[200] CE_COLD_BSS;
const at_kind_t *at_kind;
static char command[400] CE_COLD_BSS;
static uint32_t length, sent, line_n, data_n, until, again;
static bool wants_prompt, busy;
bool at_watch, at_lost;
static uint32_t noise;

void at_reset(void) { at_watch = at_lost = false; noise = 0; length = sent = line_n = data_n = 0; busy = false; at_answer = AT_WAITS; }

/* A command that is still on its way out goes first: at_done() was not true for it, or it takes no answer */
void at_ask(uint32_t ms, const char *format, ...) {
    va_list args;
    va_start(args, format);
    length = (uint32_t)vsnprintf(command, sizeof command - 3, format, args);
    va_end(args);
    if (length > sizeof command - 4) length = sizeof command - 4;
    wants_prompt = !strncmp(command, "AT+CIPSEND", 10);
    strcpy(command + length, at_kind->end);
    length += strlen(at_kind->end);
    sent = 0;
    busy = false;
    at_expect(ms);                              /* half a line may be there already: it stays */
}
void at_expect(uint32_t ms) {
    at_answer = AT_WAITS;
    until = net_ms() + ms;
}
uint32_t at_more(uint32_t n) { return data_n += n; }

void at_quote(char *to, uint32_t cap, const char *text) {
    uint32_t n = 0;
    for (; *text && n + 3 < cap; text++) {
        if (*text == '"' || *text == ',' || *text == '\\') to[n++] = '\\';
        to[n++] = *text;
    }
    to[n] = 0;
}

static void one_line(void) {
    static char last[sizeof at_line] CE_COLD_BSS;       /* the one before the answer */
    at_line[line_n] = 0;
    const bool echo = line_n && !strncmp(at_line, command + (*command == '\r'), line_n) && command[line_n + (*command == '\r')] == '\r';
    line_n = 0;
    if (echo) return;
    const at_answer_t a = !strcmp(at_line, "OK") ? (wants_prompt ? AT_WAITS : AT_OK) :
                          !strcmp(at_line, "ERROR") || !strcmp(at_line, "FAIL") ? AT_ERROR : at_kind->line(at_line);
    if (a == AT_WAITS) { strcpy(last, at_line); return; }
    noise = 0;
    if (a == AT_BUSY) { busy = true; again = net_ms() + 100; return; }
    if (at_answer == AT_WAITS && sent == length) { at_answer = a; strcpy(at_line, last); }
    last[0] = 0;
}

/* What is left of the piece when the answer is there waits for the next command: it may be of the next
 * step's kind (a PPP frame) */
void at_read(void) {
    const uint8_t *p;
    for (uint32_t n; (n = serial_read(&p)); ) {
        uint32_t i = 0;
        const at_answer_t before = at_answer;
        while (i < n && at_answer == before) {
            if (data_n) {
                const uint32_t k = data_n < n - i ? data_n : n - i;
                data_n -= k;
                at_kind->data(p + i, k, data_n);
                i += k;
                continue;
            }
            const char c = (char)p[i++];
            if (c == '\r' || c == '\n') { if (line_n) one_line(); continue; }
            if (c == '>' && !line_n && wants_prompt) { wants_prompt = false; if (at_answer == AT_WAITS && sent == length) at_answer = AT_PROMPT; continue; }
            if (at_watch && ((uint8_t)c < ' ' || (uint8_t)c > '~') && (line_n < 3 || memcmp(at_line, "+CW", 3)) && ++noise == 4) at_lost = true;     /* +CW: names of networks */
            if ((c == ' ' && !line_n) || line_n == sizeof at_line - 1) continue;
            at_line[line_n++] = c;
            if ((c != ':' && c != ',') || !at_kind->head) continue;
            at_line[line_n] = 0;
            const int32_t bytes = at_kind->head(at_line);
            if (bytes >= 0) { line_n = 0; data_n += (uint32_t)bytes; }
        }
        serial_read_done(i);
        if (at_answer != before) break;
    }
}

bool at_done(void) {
    if (sent < length) sent += serial_write(command + sent, length - sent);
    at_read();
    if (at_answer != AT_WAITS) return true;
    if (busy && (int32_t)(net_ms() - again) >= 0) { busy = false; sent = 0; }   /* it did not take it */
    if ((int32_t)(net_ms() - until) < 0 && !at_lost) return false;
    at_answer = AT_SILENCE;
    return true;
}

/* ---- the search ---- */

static at_answer_t plain_line(char *line) { (void)line; return AT_WAITS; }
static const at_kind_t seek_modem = { "\r", plain_line, NULL, NULL }, seek_esp = { "\r\n", plain_line, NULL, NULL };

static uint32_t seek_at, *at_at, pause_ends, speeds[6];
static bool usb;
#define AT_GOES_ON AT_FOUND_NOTHING

void at_seek(net_wire_t wire) { seek_at = 0; usb = wire == WIRE_USB; }

/* ZiModem is at 1200 baud after a reset, or at what AT&W has stored; an ESP at 115200; and either at what
 * a run before this one has left. The first CR ends what a try at another speed has left in the module's
 * line; Q0 and V1: answers, in words. An ESP needs CR LF, and does not take the modem's command for one.
 * After its start a ZiModem first joins its network, and is silent until then. */
at_found_t at_seek_poll(void) {
    static uint32_t round, i, n;
    static bool modem, reset;
    BEGIN(seek_at)
    WAIT(serial_there());
    speeds[0] = usb ? 1200 : 115200; speeds[1] = usb ? 115200 : 460800; speeds[2] = 230400;
    speeds[3] = usb ? 460800 : 921600; speeds[4] = 9600; speeds[5] = net_speed;
    n = net_speed ? 6 : 5;
    reset = false;
    for (round = 0; ; round++) {
        if (round > 5 && !reset && serial_awake() > 20000) { serial_reset(); reset = true; round = 0; }
        for (i = 0; i < n; i++) {
            if (!serial_there()) { seek_at = 0; return AT_FOUND_NOTHING; }
            serial_speed(speeds[i]);
            WAIT(serial_ready() || !serial_there());
            modem = usb == !(round & 1);
            at_kind = modem ? &seek_modem : &seek_esp;
            at_reset();
            ASK(speeds[i] < 9600 ? 1200 : 350, modem ? "\rATQ0V1" : "\r\nAT");
            if (at_answer == AT_ERROR) ASK(speeds[i] < 9600 ? 1200 : 350, modem ? "ATQ0V1" : "AT");     /* that was for what was in its line */
            if (at_answer != AT_OK) continue;
            PAUSE(200);
            at_read();                          /* what it still says to that is no answer to the next one */
            net_facts.speed = speeds[i];
            at_kind = &seek_esp;
            ASK(1000, "AT+GMR");
            if (at_answer == AT_OK) return AT_FOUND_ESP;
            at_kind = &seek_modem;
            ASK(1000, "ATI4");
            if (at_answer == AT_OK) {
                snprintf(net_facts.firmware, sizeof net_facts.firmware, "ZiModem %.23s", at_line);
                return AT_FOUND_MODEM;
            }
        }
        PAUSE(500);
    }
    END
    return AT_FOUND_NOTHING;
}
