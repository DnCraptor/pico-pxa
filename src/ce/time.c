/*
 * pico-pxa: the clock and the calendar.
 * SPDX-License-Identifier: MIT
 *
 * The board has no clock of its own: it starts at the firmware's build time, or where somebody sets
 * it, a program or the network (src/net). A FILETIME counts 0.1 us since 1601; the clock is UTC, the
 * card's times are local ones.
 */
#include <string.h>

#include "ce.h"

typedef uint32_t u32;
enum { ERROR_INVALID_PARAMETER = 87 };
#define SECOND 10000000ll
#define DAY (86400 * SECOND)

typedef struct { uint16_t year, month, weekday, day, hour, minute, second, ms; } system_time_t;

/* Days since 1601-01-01; the year starts in March, so that the leap day is its last */
static int32_t days(int32_t y, int32_t m, int32_t d) {
    if (m < 3) { y--; m += 12; }
    return y * 365 + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d - 1 - 584694;
}
static void split(uint64_t t, system_time_t *s) {
    u32 day = (u32)(t / DAY), rest = (u32)(t % DAY / 10000);    /* ms */
    s->weekday = (uint16_t)((day + 1) % 7);                     /* 1601 began on a Monday */
    s->ms = rest % 1000; rest /= 1000;
    s->second = rest % 60; rest /= 60;
    s->minute = rest % 60;
    s->hour = (uint16_t)(rest / 60);
    int32_t y = (int32_t)(1601 + (uint64_t)day * 400 / 146097);
    while (days(y + 1, 1, 1) <= (int32_t)day) y++;
    while (days(y, 1, 1) > (int32_t)day) y--;
    int32_t m = 12;
    while (days(y, m, 1) > (int32_t)day) m--;
    s->year = (uint16_t)y;
    s->month = (uint16_t)m;
    s->day = (uint16_t)((int32_t)day - days(y, m, 1) + 1);
}
static bool join(const system_time_t *s, uint64_t *t) {
    if (s->year < 1601 || s->month - 1u > 11 || s->day - 1u > 30 || s->hour > 23 || s->minute > 59 || s->second > 59 || s->ms > 999) return false;
    *t = (uint64_t)days(s->year, s->month, s->day) * DAY + ((s->hour * 60 + s->minute) * 60 + s->second) * SECOND + s->ms * 10000ll;
    return true;
}

int32_t ce_time_zone;                           /* hours east of Greenwich */
static uint64_t local(uint64_t utc) { return utc + (int64_t)ce_time_zone * 3600 * SECOND; }
static uint64_t global(uint64_t t) { return t - (int64_t)ce_time_zone * 3600 * SECOND; }

static uint64_t now = 134116992000000000ull;    /* 2026: nobody has set it */
static u32 at;                                  /* plat_ticks() then */
static uint64_t time_now(void) {
    u32 t = plat_ticks();
    now += (uint64_t)(t - at) * 10000;
    at = t;
    return now;
}
static void set(uint64_t t) { now = t; at = plat_ticks(); }
void ce_clock_utc(u32 seconds) { set((seconds + 11644473600ull) * SECOND); }            /* since 1970 */
void ce_clock_late(u32 ms) { now += ms * 10000ull; }

/* As the compiler has them: "Dec 29 2026", "01:23:45" */
void ce_clock_set(const char *date, const char *time) {
    static const char names[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
#define TWO(s) (((s)[0] == ' ' ? 0 : (s)[0] - '0') * 10 + (s)[1] - '0')
    system_time_t s = { .year = (uint16_t)(TWO(date + 7) * 100 + TWO(date + 9)), .month = 1, .day = (uint16_t)TWO(date + 4),
                        .hour = (uint16_t)TWO(time), .minute = (uint16_t)TWO(time + 3), .second = (uint16_t)TWO(time + 6) };
    for (u32 i = 0; i < 12; i++) if (!memcmp(names + i * 3, date, 3)) s.month = (uint16_t)(i + 1);
    uint64_t t;
    if (join(&s, &t)) set(global(t));
}

/* FAT's: year - 1980, month, day, hour, minute, second / 2 */
u32 ce_to_fat(uint64_t t) {
    system_time_t s;
    split(local(t), &s);
    if (s.year < 1980) return 1 << 21 | 1 << 16;
    if (s.year > 2107) s.year = 2107;
    return (u32)(s.year - 1980) << 25 | (u32)s.month << 21 | (u32)s.day << 16 | (u32)s.hour << 11 | (u32)s.minute << 5 | s.second / 2u;
}
u32 ce_fat_time(void) { return ce_to_fat(time_now()); }
uint64_t ce_from_fat(u32 v) {
    system_time_t s = { .year = (uint16_t)(1980 + (v >> 25)), .month = v >> 21 & 15, .day = v >> 16 & 31, .hour = v >> 11 & 31,
                        .minute = v >> 5 & 63, .second = (uint16_t)((v & 31) * 2) };
    uint64_t t;
    return join(&s, &t) ? global(t) : 0;        /* no date: 0 */
}

void ce_GetSystemTime(u32 to) { split(time_now(), G(system_time_t, to)); }
void ce_GetLocalTime(u32 to) { split(local(time_now()), G(system_time_t, to)); }
u32 ce_SetSystemTime(u32 from) {
    uint64_t t;
    if (!join(G(system_time_t, from), &t)) { ce_last_error = ERROR_INVALID_PARAMETER; return 0; }
    set(t);
    return 1;
}
u32 ce_SetLocalTime(u32 from) {
    if (!ce_SetSystemTime(from)) return 0;
    now = global(now);
    return 1;
}
void ce_GetCurrentFT(u32 to) { uint64_t t = time_now(); memcpy(G(void, to), &t, 8); }

u32 ce_SystemTimeToFileTime(u32 from, u32 to) {
    uint64_t t;
    if (!join(G(system_time_t, from), &t)) { ce_last_error = ERROR_INVALID_PARAMETER; return 0; }
    memcpy(G(void, to), &t, 8);
    return 1;
}
u32 ce_FileTimeToSystemTime(u32 from, u32 to) {
    uint64_t t;
    memcpy(&t, G(void, from), 8);
    if (t >> 63) { ce_last_error = ERROR_INVALID_PARAMETER; return 0; }
    split(t, G(system_time_t, to));
    return 1;
}
static u32 change(u32 from, u32 to, uint64_t (*how)(uint64_t)) {
    uint64_t t;
    memcpy(&t, G(void, from), 8);
    t = how(t);
    memcpy(G(void, to), &t, 8);
    return 1;
}
u32 ce_FileTimeToLocalFileTime(u32 from, u32 to) { return change(from, to, local); }
u32 ce_LocalFileTimeToFileTime(u32 from, u32 to) { return change(from, to, global); }
u32 ce_QueryPerformanceFrequency(u32 to) { *G(uint64_t, to) = 1000; return 1; }
u32 ce_QueryPerformanceCounter(u32 to) { *G(uint64_t, to) = plat_ticks(); return 1; }
int ce_CompareFileTime(u32 a, u32 b) {
    uint64_t x, y;
    memcpy(&x, G(void, a), 8);
    memcpy(&y, G(void, b), 8);
    return x < y ? -1 : x > y;
}
u32 ce_GetTimeZoneInformation(u32 to) {
    memset(G(void, to), 0, 172);
    *G(int32_t, to) = -60 * ce_time_zone;       /* what makes UTC of local time, in minutes */
    return 0;                                   /* TIME_ZONE_ID_UNKNOWN: no summer time */
}
