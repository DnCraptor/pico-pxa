/*
 * pico-pxa: the calendar of a month, SysMonthCal32, and the control a date or a time is set with,
 * SysDateTimePick32. Not there: more than one month at a time, week numbers.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "api.h"
#include "common.h"

typedef uint32_t u32;

/* ---- days ---- */

static date_t today(void) { date_t d; ce_GetLocalTime(P(&d)); return d; }
static int32_t days_in(int32_t y, int32_t m) { return m == 2 ? 28 + ((y % 4 == 0 && y % 100) || y % 400 == 0) : 30 + ((m + m / 8) & 1); }
static int32_t number(const date_t *d) {        /* of days, to compare and to count */
    int32_t y = d->year, m = d->month;
    if (m < 3) { y--; m += 12; }
    return y * 365 + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d->day - 1;
}
static u32 weekday(const date_t *d) { return (u32)(number(d) + 3) % 7; }        /* 0: Sunday */
static date_t moved(date_t d, int32_t n) {      /* n days on */
    int32_t day = d.day + n;
    while (day < 1) { if (--d.month < 1) { d.month = 12; d.year--; } day += days_in(d.year, d.month); }
    while (day > days_in(d.year, d.month)) { day -= days_in(d.year, d.month); if (++d.month > 12) { d.month = 1; d.year++; } }
    d.day = (uint16_t)day;
    d.weekday = (uint16_t)weekday(&d);
    return d;
}
static date_t months(date_t d, int32_t n) {     /* n months on, the day if there is one */
    int32_t m = d.year * 12 + d.month - 1 + n;
    d.year = (uint16_t)(m / 12);
    d.month = (uint16_t)(m % 12 + 1);
    if (d.day > days_in(d.year, d.month)) d.day = (uint16_t)days_in(d.year, d.month);
    d.weekday = (uint16_t)weekday(&d);
    return d;
}
static bool good(const date_t *d) { return d->year >= 1601 && d->year < 10000 && d->month - 1u < 12 && d->day && d->day <= days_in(d->year, d->month); }
typedef struct { date_t low, high; u32 has; } range_t;          /* has: GDTR_MIN 1, GDTR_MAX 2 */
static u32 get_range(const range_t *r, u32 to) { date_t *d = G(date_t, to); memset(d, 0, 2 * sizeof *d); if (r->has & 1) d[0] = r->low; if (r->has & 2) d[1] = r->high; return r->has; }
static u32 set_range(range_t *r, u32 which, u32 from) { const date_t *d = G(const date_t, from); r->has = which & 3; if (which & 1) r->low = d[0]; if (which & 2) r->high = d[1]; return 1; }
static date_t within(const range_t *r, date_t d) { return r->has & 1 && number(&d) < number(&r->low) ? r->low : r->has & 2 && number(&d) > number(&r->high) ? r->high : d; }

/* ---- the calendar ---- */

enum { MCS_MULTISELECT = 2, MCS_NOTODAYCIRCLE = 8, MCS_NOTODAY = 0x10, MCN_SELCHANGE = -749, MCN_SELECT = -746 };
enum { MCM_GETCURSEL = 0x1001, MCM_SETCURSEL, MCM_GETMAXSELCOUNT, MCM_SETMAXSELCOUNT, MCM_GETSELRANGE, MCM_SETSELRANGE, MCM_GETMONTHRANGE, MCM_SETDAYSTATE, MCM_GETMINREQRECT, MCM_SETCOLOR, MCM_GETCOLOR,
       MCM_SETTODAY, MCM_GETTODAY, MCM_HITTEST, MCM_SETFIRSTDAYOFWEEK, MCM_GETFIRSTDAYOFWEEK, MCM_GETRANGE, MCM_SETRANGE, MCM_GETMONTHDELTA, MCM_SETMONTHDELTA, MCM_GETMAXTODAYWIDTH };
typedef struct { date_t from, to, today, month, anchor; range_t range; u32 font, boss, color[6], first; int32_t most, delta, cw, ch; bool held; } month_t;           /* month: its first day; first: of the week, 0 Monday */

static u32 tell_month(u32 h, int32_t code) {
    const month_t *m = control_data(h);
    struct { nmhdr_t n; date_t from, to; } s = { .from = m->from, .to = m->to };
    if (!m->boss) return control_tell(h, code, &s.n);
    s.n = (nmhdr_t){ h, 0, code };
    return gwe_send(m->boss, WM_NOTIFY, 0, P(&s));
}
static void month_measure(u32 h) {
    month_t *m = control_data(h);
    u32 hdc = ce_GetDC(h);
    if (m->font) ce_SelectObject(hdc, m->font);
    m->cw = gdi_text_width(gdi_dc(hdc), u"00", 2) + 8;
    m->ch = gdi_text_height(gdi_dc(hdc)) + 2;
    ce_ReleaseDC(h, hdc);
}
static point_t month_size(u32 h) { const month_t *m = control_data(h); return (point_t){ 7 * m->cw + 8, 8 * m->ch + 8 + (window_of(h)->style & MCS_NOTODAY ? 0 : m->ch) }; }
static point_t month_corner(u32 h) { point_t z = month_size(h); int32_t w = control_rect(window_of(h)).r; return (point_t){ w > z.x ? (w - z.x) / 2 : 0, 0 }; }
static date_t first_shown(const month_t *m) { return moved(m->month, -(int32_t)((weekday(&m->month) + 6 - m->first) % 7)); }
static u32 color(const month_t *m, u32 i, u32 usual) { return m->color[i] == CLR_DEFAULT ? gdi_system_color(usual) : gdi_rgb(m->color[i]); }
static void month_draw(u32 h, u32 hdc) {
    const month_t *m = control_data(h);
    const window_t *w = window_of(h);
    dc_t *d = gdi_dc(hdc);
    if (!m || !d) return;
    const point_t c = month_corner(h), z = month_size(h);
    WCHAR s[48];
    rect_t all = control_rect(w), title = { c.x, c.y, c.x + z.x, c.y + m->ch + 4 };
    gdi_fill(d, &all, color(m, 4, COLOR_WINDOW));
    if (m->font) ce_SelectObject(hdc, m->font);
    gdi_fill(d, &title, color(m, 2, 2));
    ce_GetDateFormatW(0, 0, P(&m->month), P(u"MMMM yyyy"), P(s), 48);
    u32 n = ce_wide_length(s);
    gdi_text(d, title.l + (z.x - gdi_text_width(d, s, n)) / 2, title.t + 3, s, n, color(m, 3, 9));
    control_part(d, &(rect_t){ title.l + 2, title.t + 2, title.l + 2 + m->ch, title.b - 2 }, DFC_SCROLL, 2);
    control_part(d, &(rect_t){ title.r - 2 - m->ch, title.t + 2, title.r - 2, title.b - 2 }, DFC_SCROLL, 3);
    int32_t y = title.b;
    for (int32_t i = 0; i < 7; i++) {
        static const WCHAR names[] = u"MTWTFSS";
        const WCHAR *k = &names[(m->first + (u32)i) % 7];
        gdi_text(d, c.x + 4 + i * m->cw + (m->cw - gdi_text_width(d, k, 1)) / 2, y + 1, k, 1, color(m, 2, 2));
    }
    y += m->ch;
    gdi_fill(d, &(rect_t){ c.x + 4, y, c.x + z.x - 4, y + 1 }, color(m, 1, COLOR_WINDOWTEXT));
    y += 2;
    date_t day = first_shown(m);
    const int32_t a = number(&m->from), b = number(&m->to), now = number(&m->today);
    for (int32_t i = 0; i < 42; i++, day = moved(day, 1)) {
        const int32_t k = number(&day), x = c.x + 4 + i % 7 * m->cw, at = y + i / 7 * m->ch;
        const bool sel = k >= a && k <= b;
        WCHAR t[3] = { (WCHAR)('0' + day.day / 10), (WCHAR)('0' + day.day % 10), 0 };
        const u32 one = day.day < 10;
        if (sel) gdi_fill(d, &(rect_t){ x, at, x + m->cw, at + m->ch }, color(m, 2, COLOR_HIGHLIGHT));
        gdi_text(d, x + (m->cw - gdi_text_width(d, t + one, 2 - one)) / 2, at + 1, t + one, 2 - one, sel ? color(m, 3, COLOR_HIGHLIGHTTEXT) : day.month != m->month.month ? color(m, 5, COLOR_GRAYTEXT) : color(m, 1, COLOR_WINDOWTEXT));
        if (k == now && !(w->style & MCS_NOTODAYCIRCLE)) {      /* a red edge */
            const u32 red = 0xc00000;
            gdi_fill(d, &(rect_t){ x, at, x + m->cw, at + 1 }, red); gdi_fill(d, &(rect_t){ x, at + m->ch - 1, x + m->cw, at + m->ch }, red);
            gdi_fill(d, &(rect_t){ x, at, x + 1, at + m->ch }, red); gdi_fill(d, &(rect_t){ x + m->cw - 1, at, x + m->cw, at + m->ch }, red);
        }
    }
    y += 6 * m->ch + 2;
    if (w->style & MCS_NOTODAY) return;
    memcpy(s, u"Today: ", 14);
    ce_GetDateFormatW(0, 0, P(&m->today), 0, P(s + 7), 40);
    gdi_text(d, c.x + 8, y, s, ce_wide_length(s), color(m, 1, COLOR_WINDOWTEXT));
}
enum { AT_NOTHING, AT_PREV, AT_NEXT, AT_DAY, AT_TODAY, AT_TITLE };
static u32 month_hit(u32 h, int32_t x, int32_t y, date_t *day) {
    const month_t *m = control_data(h);
    const point_t c = month_corner(h), z = month_size(h);
    x -= c.x;
    y -= c.y;
    if (x < 0 || y < 0 || x >= z.x) return AT_NOTHING;
    if (y < m->ch + 4) return x < m->ch + 4 ? AT_PREV : x >= z.x - m->ch - 4 ? AT_NEXT : AT_TITLE;
    y -= 2 * m->ch + 6;
    if (y >= 6 * m->ch) return window_of(h)->style & MCS_NOTODAY || y >= 7 * m->ch + 6 ? AT_NOTHING : AT_TODAY;
    if (y < 0 || x < 4 || x >= 4 + 7 * m->cw) return AT_NOTHING;
    *day = moved(first_shown(m), y / m->ch * 7 + (x - 4) / m->cw);
    return AT_DAY;
}
static void month_choose(u32 h, date_t d, bool more) {          /* more: from the anchor to it */
    month_t *m = control_data(h);
    d = within(&m->range, d);
    if (!more) m->anchor = d;
    date_t a = m->anchor, b = d;
    if (number(&a) > number(&b)) { a = d; b = m->anchor; }
    if (number(&b) - number(&a) >= m->most) { if (number(&d) > number(&m->anchor)) b = moved(a, m->most - 1); else a = moved(b, 1 - m->most); }
    if (number(&a) == number(&m->from) && number(&b) == number(&m->to)) return;
    m->from = a;
    m->to = b;
    if (d.month != m->month.month || d.year != m->month.year) { m->month = d; m->month.day = 1; m->month.weekday = (uint16_t)weekday(&m->month); }
    ce_InvalidateRect(h, 0, 0);
    tell_month(h, MCN_SELCHANGE);
}
static void month_turn(u32 h, int32_t n) {      /* what is chosen goes with it */
    month_t *m = control_data(h);
    m->month = months(m->month, n);
    ce_InvalidateRect(h, 0, 0);
    if (!(window_of(h)->style & MCS_MULTISELECT)) month_choose(h, months(m->from, n), false);
}
static void month_key(u32 h, u32 vk) {
    month_t *m = control_data(h);
    const bool shift = window_of(h)->style & MCS_MULTISELECT && gwe_key_down(VK_SHIFT);
    date_t d = number(&m->anchor) == number(&m->from) ? m->to : m->from;
    switch (vk) {
    case VK_LEFT: d = moved(d, -1); break;
    case VK_RIGHT: d = moved(d, 1); break;
    case VK_UP: d = moved(d, -7); break;
    case VK_DOWN: d = moved(d, 7); break;
    case VK_PRIOR: d = months(d, -1); break;
    case VK_NEXT: d = months(d, 1); break;
    case VK_HOME: d.day = 1; break;
    case VK_END: d.day = (uint16_t)days_in(d.year, d.month); break;
    case VK_RETURN: tell_month(h, MCN_SELECT); return;
    default: return;
    }
    month_choose(h, d, shift);
}
u32 month_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    month_t *m = control_data(h);
    if (!m && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    const int32_t x = (int16_t)lparam, y = (int16_t)(lparam >> 16);
    date_t d;
    switch (message) {
    case WM_CREATE:
        if (!(m = control_new(h, sizeof *m))) return ~0u;
        m->today = m->from = m->to = m->anchor = m->month = today();
        m->month.day = 1;
        m->most = window_of(h)->style & MCS_MULTISELECT ? 7 : 1;
        m->delta = 1;
        m->first = 6;                           /* Sunday */
        m->boss = window_of(h)->style & WS_CHILD ? 0 : G(const create_t, lparam)->param;
        for (u32 i = 0; i < 6; i++) m->color[i] = CLR_DEFAULT;
        month_measure(h);
        return 0;
    case WM_NCDESTROY: control_free(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: control_paint(h, wparam, month_draw); return 0;
    case WM_SETFONT: m->font = gwe_get(wparam, OBJ_FONT) ? wparam : 0; month_measure(h); ce_InvalidateRect(h, 0, 0); return 0;
    case WM_GETFONT: return m->font;
    case WM_GETDLGCODE: return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_KEYDOWN: if (m->boss && wparam == VK_ESCAPE) { ce_PostMessageW(m->boss, WM_CLOSE, 0, 0); return 0; } month_key(h, wparam); return 0;
    case WM_KILLFOCUS: if (m->boss) ce_PostMessageW(m->boss, WM_CLOSE, 0, 0); return 0;         /* a picker's: it goes away */
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        if (!focus || focus->h != h) { ce_SetFocus(h); if (!(m = control_data(h))) return 0; }
        switch (month_hit(h, x, y, &d)) {
        case AT_PREV: month_turn(h, -m->delta); break;
        case AT_NEXT: month_turn(h, m->delta); break;
        case AT_TODAY: month_choose(h, m->today, false); if (control_data(h)) { m->month = m->today; m->month.day = 1; ce_InvalidateRect(h, 0, 0); tell_month(h, MCN_SELECT); } break;
        case AT_DAY: m->held = true; ce_SetCapture(h); month_choose(h, d, gwe_key_down(VK_SHIFT) && window_of(h)->style & MCS_MULTISELECT); break;
        default: break;
        }
        return 0;
    case WM_MOUSEMOVE: if (m->held && month_hit(h, x, y, &d) == AT_DAY && d.month == m->month.month) month_choose(h, d, window_of(h)->style & MCS_MULTISELECT); return 0;
    case WM_LBUTTONUP: if (!m->held) return 0; m->held = false; ce_ReleaseCapture(); if (control_data(h)) tell_month(h, MCN_SELECT); return 0;
    case WM_CAPTURECHANGED: m->held = false; return 0;
    case WM_MOUSEWHEEL: month_turn(h, (int16_t)(wparam >> 16) > 0 ? -m->delta : m->delta); return 0;
    case MCM_GETCURSEL: if (window_of(h)->style & MCS_MULTISELECT) return 0; *G(date_t, lparam) = m->from; return 1;
    case MCM_SETCURSEL: case MCM_SETSELRANGE: {
        const date_t *q = G(const date_t, lparam);
        d = q[0];
        date_t e = message == MCM_SETSELRANGE ? q[1] : d;
        const date_t in = within(&m->range, d);
        if (!good(&d) || !good(&e) || number(&in) != number(&d) || number(&e) - number(&d) >= m->most) return 0;
        d.weekday = (uint16_t)weekday(&d);
        e.weekday = (uint16_t)weekday(&e);
        m->from = m->anchor = m->month = d;
        m->to = e;
        m->month.day = 1;
        m->month.weekday = (uint16_t)weekday(&m->month);
        ce_InvalidateRect(h, 0, 0);
        return 1;
    }
    case MCM_GETSELRANGE: G(date_t, lparam)[0] = m->from; G(date_t, lparam)[1] = m->to; return 1;
    case MCM_GETMAXSELCOUNT: return (u32)m->most;
    case MCM_SETMAXSELCOUNT: if (!(window_of(h)->style & MCS_MULTISELECT) || (int32_t)wparam < 1) return 0; m->most = (int32_t)wparam; return 1;
    case MCM_GETMONTHRANGE: { date_t a = m->month, b = m->month; b.day = (uint16_t)days_in(b.year, b.month); b.weekday = (uint16_t)weekday(&b); if (wparam) { a = first_shown(m); b = moved(a, 41); } G(date_t, lparam)[0] = a; G(date_t, lparam)[1] = b; return wparam ? 3 : 1; }
    case MCM_SETDAYSTATE: return 1;
    case MCM_GETMINREQRECT: { point_t z = month_size(h); rect_t r = { 0, 0, z.x, z.y }; ce_AdjustWindowRectEx(P(&r), window_of(h)->style, 0, window_of(h)->ex); *G(rect_t, lparam) = (rect_t){ 0, 0, r.r - r.l, r.b - r.t }; return 1; }
    case MCM_SETCOLOR: { if (wparam > 5) return ~0u; u32 was = m->color[wparam]; m->color[wparam] = lparam; ce_InvalidateRect(h, 0, 0); return was == CLR_DEFAULT ? ~0u : was; }
    case MCM_GETCOLOR: return wparam > 5 || m->color[wparam] == CLR_DEFAULT ? ~0u : m->color[wparam];
    case MCM_SETTODAY: m->today = lparam ? *G(const date_t, lparam) : today(); ce_InvalidateRect(h, 0, 0); return 0;
    case MCM_GETTODAY: *G(date_t, lparam) = m->today; return 1;
    case MCM_HITTEST: {
        struct { u32 size; point_t at; u32 hit; date_t d; } *q = G(void, lparam);
        static const u32 as[] = { 0, 0x2010003, 0x1010003, 0x20001, 0x30000, 0x10000 };
        d = (date_t){ 0 };
        q->hit = as[month_hit(h, q->at.x, q->at.y, &d)];
        if (q->hit == 0x20001 && d.month != m->month.month) q->hit |= number(&d) < number(&m->month) ? 0x2000000 : 0x1000000;
        q->d = d;
        return q->hit;
    }
    case MCM_SETFIRSTDAYOFWEEK: { u32 was = m->first; if (lparam < 7) m->first = lparam; ce_InvalidateRect(h, 0, 0); return was | 0x10000; }
    case MCM_GETFIRSTDAYOFWEEK: return m->first;
    case MCM_GETRANGE: return get_range(&m->range, lparam);
    case MCM_SETRANGE: set_range(&m->range, wparam, lparam); month_choose(h, m->from, false); return 1;
    case MCM_GETMONTHDELTA: return (u32)m->delta;
    case MCM_SETMONTHDELTA: { u32 was = (u32)m->delta; m->delta = (int32_t)wparam < 1 ? 1 : (int32_t)wparam; return was; }
    case MCM_GETMAXTODAYWIDTH: return (u32)month_size(h).x;
    default: return common_proc(h, message, wparam, lparam);
    }
}

/* ---- the picker ---- */

enum { DTS_UPDOWN = 1, DTS_SHOWNONE = 2, DTS_LONGDATE = 4, DTS_TIME = 8, DTN_DATETIMECHANGE = -759, DTN_DROPDOWN = -754, DTN_CLOSEUP = -753, DTN_FORMAT = -743 };
enum { DTM_GETSYSTEMTIME = 0x1001, DTM_SETSYSTEMTIME, DTM_GETRANGE, DTM_SETRANGE, DTM_SETMCCOLOR = 0x1006, DTM_GETMCCOLOR, DTM_GETMONTHCAL, DTM_SETMCFONT, DTM_GETMCFONT, DTM_SETFORMAT = 0x1050 };
enum { PARTS = 24, SIDE = 15, BOX = 15 };
typedef struct { WCHAR c; uint8_t n, from; int16_t x, w; } piece_t;             /* c: a letter of the format, or 0: from there on n letters as they are */
typedef struct { date_t d; range_t range; WCHAR format[64]; piece_t p[PARTS]; u32 n, font, month, month_font, color[6]; int32_t at, typed; bool none, up, down, closing; } picker_t;                /* at: the piece that is set; typed: digits so far */

static bool settable(const piece_t *p) { return p->c && p->c != 'X' && !(p->c == 'd' && p->n > 2); }
static void split(picker_t *k) {
    const WCHAR *f = k->format;
    k->n = 0;
    for (u32 i = 0; f[i] && k->n < PARTS; ) {
        piece_t *p = &k->p[k->n++];
        *p = (piece_t){ .c = f[i], .n = 1, .from = (uint8_t)i };
        if (f[i] == '\'') { p->c = 0; p->from = (uint8_t)++i; while (f[i] && f[i] != '\'') i++; p->n = (uint8_t)(i - p->from); if (f[i]) i++; continue; }
        u32 c = f[i], letter = c == 'd' || c == 'M' || c == 'y' || c == 'h' || c == 'H' || c == 'm' || c == 's' || c == 't' || c == 'X';
        while (f[i + p->n] == c && letter) p->n++;
        if (!letter) p->c = 0;
        i += p->n;
    }
    k->at = -1;
    for (u32 i = 0; i < k->n && k->at < 0; i++) if (settable(&k->p[i])) k->at = (int32_t)i;
}
static u32 piece_text(u32 h, const piece_t *p, WCHAR *to) {     /* of 64 */
    const picker_t *k = control_data(h);
    WCHAR f[16];
    u32 n = p->n < 15 ? p->n : 15;
    if (!p->c) { memcpy(to, &k->format[p->from], p->n * 2u); to[p->n] = 0; return p->n; }
    memcpy(f, &k->format[p->from], n * 2);
    f[n] = 0;
    to[0] = 0;
    if (p->c == 'X') {                          /* the program's own */
        struct { nmhdr_t n; u32 format; date_t d; u32 text; WCHAR own[64]; } q = { .format = P(f), .d = k->d };
        q.text = P(q.own);
        control_tell(h, DTN_FORMAT, &q.n);
        n = ce_wide_length(G(const WCHAR, q.text));
        if (n > 63) n = 63;
        memcpy(to, G(const WCHAR, q.text), n * 2);
        to[n] = 0;
    } else if (p->c == 'd' || p->c == 'M' || p->c == 'y') ce_GetDateFormatW(0, 0, P(&k->d), P(f), P(to), 64);
    else ce_GetTimeFormatW(0, 0, P(&k->d), P(f), P(to), 64);
    return ce_wide_length(to);
}
static void default_format(u32 h) {
    picker_t *k = control_data(h);
    const u32 s = window_of(h)->style & 0xc;
    const WCHAR *f = s >= DTS_TIME && s != 0xc ? u"h:mm:ss tt" : s == DTS_LONGDATE ? u"dddd, MMMM dd, yyyy" : u"M/d/yyyy";
    memcpy(k->format, f, (ce_wide_length(f) + 1) * 2);
    split(k);
}
static bool spins(const window_t *w) { return w->style & DTS_UPDOWN || (w->style & 0xc) == DTS_TIME; }
static void picker_draw(u32 h, u32 hdc) {
    picker_t *k = control_data(h);
    const window_t *w = window_of(h);
    dc_t *d = gdi_dc(hdc);
    if (!k || !d) return;
    rect_t all = control_rect(w), r = all;
    const bool off = w->style & WS_DISABLED || k->none;
    gdi_fill(d, &all, gdi_system_color(w->style & WS_DISABLED ? COLOR_BTNFACE : COLOR_WINDOW));
    if (!(w->ex & WS_EX_CLIENTEDGE) && !(w->style & WS_BORDER)) { ce_DrawEdge(hdc, P(&all), EDGE_SUNKEN, BF_RECT); r = (rect_t){ r.l + 2, r.t + 2, r.r - 2, r.b - 2 }; }
    rect_t b = { r.r - SIDE, r.t, r.r, r.b };
    if (spins(w)) { int32_t mid = (b.t + b.b) / 2; control_part(d, &(rect_t){ b.l, b.t, b.r, mid }, DFC_SCROLL, 0 | (k->up ? DFCS_PUSHED : 0)); control_part(d, &(rect_t){ b.l, mid, b.r, b.b }, DFC_SCROLL, 1 | (k->down ? DFCS_PUSHED : 0)); }
    else control_part(d, &b, DFC_SCROLL, 1 | (k->month ? DFCS_PUSHED : 0));
    r.r = b.l;
    if (k->font) ce_SelectObject(hdc, k->font);
    int32_t x = r.l + 3, y = r.t + (r.b - r.t - gdi_text_height(d)) / 2;
    if (w->style & DTS_SHOWNONE) { control_part(d, &(rect_t){ x, r.t, x + 13, r.b }, DFC_BUTTON, k->none ? 0 : DFCS_CHECKED); x += BOX + 2; }
    gdi_clip_more(d, &r);
    for (u32 i = 0; (k = control_data(h)) && i < k->n; i++) {
        WCHAR s[64];
        u32 n = piece_text(h, &k->p[i], s);
        if (!(k = control_data(h)) || !(d = gdi_dc(hdc))) return;
        k->p[i].x = (int16_t)x;
        k->p[i].w = (int16_t)gdi_text_width(d, s, n);
        const bool on = focus == w && !off && (int32_t)i == k->at;
        if (on) gdi_fill(d, &(rect_t){ x, y, x + k->p[i].w, y + gdi_text_height(d) }, gdi_system_color(COLOR_HIGHLIGHT));
        gdi_text(d, x, y, s, n, gdi_system_color(on ? COLOR_HIGHLIGHTTEXT : off ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT));
        x += k->p[i].w;
    }
    gdi_clip_again(d);
}
static void picker_changed(u32 h) {
    const picker_t *k = control_data(h);
    struct { nmhdr_t n; u32 flags; date_t d; } s = { .flags = k->none, .d = k->d };
    ce_InvalidateRect(h, 0, 0);
    control_tell(h, DTN_DATETIMECHANGE, &s.n);
}
static void set_date(u32 h, date_t d) {
    picker_t *k = control_data(h);
    if (d.day > days_in(d.year, d.month)) d.day = (uint16_t)days_in(d.year, d.month);
    d = within(&k->range, d);
    d.weekday = (uint16_t)weekday(&d);
    if (!memcmp(&d, &k->d, sizeof d) && !k->none) return;
    k->d = d;
    k->none = false;
    picker_changed(h);
}
static void step(u32 h, int32_t n) {            /* the piece that is set goes round */
    picker_t *k = control_data(h);
    date_t d = k->d;
    k->typed = 0;
    if (k->at < 0) return;
#define ROUND(v, low, count) v = (uint16_t)((v - (low) + n + (count)) % (count) + (low))
    switch (k->p[k->at].c) {
    case 'd': ROUND(d.day, 1, days_in(d.year, d.month)); break;
    case 'M': ROUND(d.month, 1, 12); break;
    case 'y': d.year = (uint16_t)(d.year + n); if (d.year < 1601 || d.year > 9999) return; break;
    case 'h': case 'H': ROUND(d.hour, 0, 24); break;
    case 'm': ROUND(d.minute, 0, 60); break;
    case 's': ROUND(d.second, 0, 60); break;
    case 't': d.hour = (uint16_t)((d.hour + 12) % 24); break;
    default: return;
    }
#undef ROUND
    set_date(h, d);
}
static void sideways(u32 h, int32_t n) {
    picker_t *k = control_data(h);
    k->typed = 0;
    for (int32_t i = k->at + n; i >= 0 && i < (int32_t)k->n; i += n) if (settable(&k->p[i])) { k->at = i; break; }
    ce_InvalidateRect(h, 0, 0);
}
static void typed(u32 h, u32 c) {
    picker_t *k = control_data(h);
    if (k->at < 0 || k->none) return;
    const u32 what = k->p[k->at].c;
    date_t d = k->d;
    if (what == 't') { if ((c | 32) == 'a' && d.hour >= 12) d.hour -= 12; if ((c | 32) == 'p' && d.hour < 12) d.hour += 12; set_date(h, d); return; }
    if (c < '0' || c > '9') { if (c == '/' || c == ':' || c == '.' || c == ',' || c == ' ') sideways(h, 1); return; }
    const int32_t most = what == 'y' ? 9999 : what == 'd' ? days_in(d.year, d.month) : what == 'M' ? 12 : what == 'h' ? 12 : what == 'H' ? 23 : 59;
    int32_t v = k->typed * 10 + (int32_t)(c - '0');
    if (v > most) v = (int32_t)(c - '0');
    k->typed = v;
    if (what == 'y') { if (v < 1601) return; d.year = (uint16_t)v; }
    else if (what == 'd') { if (!v) return; d.day = (uint16_t)v; }
    else if (what == 'M') { if (!v) return; d.month = (uint16_t)v; }
    else if (what == 'h') d.hour = (uint16_t)(v % 12 + (d.hour >= 12 ? 12 : 0));
    else if (what == 'H') d.hour = (uint16_t)v;
    else if (what == 'm') d.minute = (uint16_t)v;
    else d.second = (uint16_t)v;
    set_date(h, d);
    if ((k = control_data(h)) && v * 10 > most) k->typed = 0;
}
static void close_month(u32 h) {
    picker_t *k = control_data(h);
    if (!k || !k->month || k->closing) return;
    u32 m = k->month;
    k->closing = true;
    bool had = focus && focus->h == m;
    if (gwe_get(m, OBJ_WINDOW)) ce_DestroyWindow(m);
    if (!(k = control_data(h))) return;
    k->month = 0;
    k->closing = false;
    if (had) ce_SetFocus(h);
    ce_InvalidateRect(h, 0, 0);
    control_tell(h, DTN_CLOSEUP, NULL);
}
static void open_month(u32 h) {
    picker_t *k = control_data(h);
    window_t *w = window_of(h);
    if (k->month) { close_month(h); return; }
    u32 m = ce_CreateWindowExW(WS_EX_TOPMOST, P(u"SysMonthCal32"), 0, (u32)WS_POPUP | WS_BORDER, 0, 0, 10, 10, h, 0, 0, h);
    if (!m || !(k = control_data(h))) return;
    k->month = m;
    if (k->month_font) gwe_send(m, WM_SETFONT, k->month_font, 0);
    for (u32 i = 0; i < 6; i++) if (k->color[i] != CLR_DEFAULT) gwe_send(m, MCM_SETCOLOR, i, k->color[i]);
    if (k->range.has) { date_t r[2] = { k->range.low, k->range.high }; gwe_send(m, MCM_SETRANGE, k->range.has, P(r)); }
    gwe_send(m, MCM_SETCURSEL, 0, P(&k->d));
    rect_t r, s = gdi_screen_rect;
    gwe_send(m, MCM_GETMINREQRECT, 0, P(&r));
    int32_t x = w->rc.l, y = w->rc.b;
    if (x + r.r > s.r) x = s.r - r.r;
    if (y + r.b > s.b) y = w->rc.t - r.b;
    if (y < 0) y = 0;
    control_tell(h, DTN_DROPDOWN, NULL);
    if (!gwe_get(m, OBJ_WINDOW)) return;
    ce_SetWindowPos(m, 0, x < 0 ? 0 : x, y, r.r, r.b, SWP_SHOWWINDOW);
    ce_SetFocus(m);
    if (control_data(h)) ce_InvalidateRect(h, 0, 0);
}
u32 date_proc(u32 h, u32 message, u32 wparam, u32 lparam) {
    picker_t *k = control_data(h);
    if (!k && message != WM_CREATE) return ce_DefWindowProcW(h, message, wparam, lparam);
    const int32_t x = (int16_t)lparam, y = (int16_t)(lparam >> 16);
    switch (message) {
    case WM_CREATE: if (!(k = control_new(h, sizeof *k))) return ~0u; k->d = today(); for (u32 i = 0; i < 6; i++) k->color[i] = CLR_DEFAULT; default_format(h); return 0;
    case WM_DESTROY: if (k->month && gwe_get(k->month, OBJ_WINDOW)) { k->closing = true; ce_DestroyWindow(k->month); } return 0;
    case WM_NCDESTROY: control_free(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: control_paint(h, wparam, picker_draw); return 0;
    case WM_SETFONT: k->font = gwe_get(wparam, OBJ_FONT) ? wparam : 0; ce_InvalidateRect(h, 0, 0); return 0;
    case WM_GETFONT: return k->font;
    case WM_SETFOCUS: case WM_KILLFOCUS: k->typed = 0; ce_InvalidateRect(h, 0, 0); control_tell(h, message == WM_SETFOCUS ? NM_SETFOCUS : NM_KILLFOCUS, NULL); return 0;
    case WM_GETDLGCODE: return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_STYLECHANGED: default_format(h); ce_InvalidateRect(h, 0, 0); return 0;
    case WM_CLOSE: close_month(h); return 0;    /* the calendar's word */
    case WM_NOTIFY: {
        const nmhdr_t *n = G(const nmhdr_t, lparam);
        if (n->from != k->month || k->closing) return 0;
        const struct { nmhdr_t n; date_t from, to; } *s = (const void *)n;
        date_t d = k->d;
        d.year = s->from.year; d.month = s->from.month; d.day = s->from.day;
        const bool done = n->code == MCN_SELECT;
        set_date(h, d);
        if (done) close_month(h);
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        const window_t *w = window_of(h);
        rect_t r = control_rect(w);
        const bool open = k->month != 0;
        if (!focus || focus->h != h) { ce_SetFocus(h); if (!(k = control_data(h))) return 0; }
        if (w->style & DTS_SHOWNONE && x < BOX + 5) { k->none = !k->none; picker_changed(h); return 0; }
        if (x >= r.r - SIDE - 2) {
            if (!spins(w)) { if (!open) open_month(h); else close_month(h); return 0; }
            const bool up = y < r.b / 2;
            if (up) k->up = true; else k->down = true;
            ce_SetCapture(h);
            ce_SetTimer(h, 1, 400, 0);
            step(h, up ? 1 : -1);
            ce_InvalidateRect(h, 0, 0);
            return 0;
        }
        for (u32 i = 0; i < k->n; i++) if (settable(&k->p[i]) && x >= k->p[i].x && x < k->p[i].x + k->p[i].w) { k->at = (int32_t)i; k->typed = 0; ce_InvalidateRect(h, 0, 0); }
        return 0;
    }
    case WM_TIMER: if (k->up || k->down) { ce_SetTimer(h, 1, 100, 0); step(h, k->up ? 1 : -1); } else ce_KillTimer(h, 1); return 0;
    case WM_LBUTTONUP: if (k->up || k->down) { k->up = k->down = false; ce_KillTimer(h, 1); ce_ReleaseCapture(); ce_InvalidateRect(h, 0, 0); } return 0;
    case WM_CAPTURECHANGED: k->up = k->down = false; return 0;
    case WM_KEYDOWN:
        switch (wparam) {
        case VK_LEFT: sideways(h, -1); break;
        case VK_RIGHT: sideways(h, 1); break;
        case VK_UP: if (!k->none) step(h, 1); break;
        case VK_DOWN: if (!k->none) step(h, -1); break;
        case VK_SPACE: if (window_of(h)->style & DTS_SHOWNONE) { k->none = !k->none; picker_changed(h); } break;
        case VK_F4: if (!spins(window_of(h))) open_month(h); break;
        default: break;
        }
        return 0;
    case WM_CHAR: if (wparam > ' ') typed(h, wparam); return 0;
    case WM_GETTEXT: case WM_GETTEXTLENGTH: {
        WCHAR s[64];
        u32 n = 0, most = message == WM_GETTEXT ? wparam : ~0u;
        for (u32 i = 0; (k = control_data(h)) && i < k->n; i++) { u32 c = piece_text(h, &k->p[i], s); for (u32 j = 0; j < c && n + 1 < most; j++, n++) if (message == WM_GETTEXT) G(WCHAR, lparam)[n] = s[j]; }
        if (message == WM_GETTEXT && most) G(WCHAR, lparam)[n] = 0;
        return n;
    }
    case DTM_GETSYSTEMTIME: if (lparam) *G(date_t, lparam) = k->d; return k->none;              /* GDT_NONE 1, GDT_VALID 0 */
    case DTM_SETSYSTEMTIME: {
        if (wparam == 1) { if (!(window_of(h)->style & DTS_SHOWNONE)) return 0; k->none = true; ce_InvalidateRect(h, 0, 0); return 1; }
        date_t d = *G(const date_t, lparam);
        if (!good(&d) || d.hour > 23 || d.minute > 59 || d.second > 59) return 0;
        k->d = within(&k->range, d);
        k->d.weekday = (uint16_t)weekday(&k->d);
        k->none = false;
        ce_InvalidateRect(h, 0, 0);
        return 1;
    }
    case DTM_GETRANGE: return get_range(&k->range, lparam);
    case DTM_SETRANGE: set_range(&k->range, wparam, lparam); k->d = within(&k->range, k->d); ce_InvalidateRect(h, 0, 0); return 1;
    case DTM_SETFORMAT: {
        if (!lparam) default_format(h);
        else { const WCHAR *f = G(const WCHAR, lparam); u32 n = ce_wide_length(f); if (n > 63) n = 63; memcpy(k->format, f, n * 2); k->format[n] = 0; split(k); }
        ce_InvalidateRect(h, 0, 0);
        return 1;
    }
    case DTM_SETMCCOLOR: { if (wparam > 5) return ~0u; u32 was = k->color[wparam]; k->color[wparam] = lparam; return was; }
    case DTM_GETMCCOLOR: return wparam > 5 ? ~0u : k->color[wparam];
    case DTM_GETMONTHCAL: return k->month;
    case DTM_SETMCFONT: k->month_font = wparam; return 0;
    case DTM_GETMCFONT: return k->month_font;
    default: return common_proc(h, message, wparam, lparam);
    }
}
