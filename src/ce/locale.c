/*
 * pico-pxa: the language: kinds of characters, the order of strings, dates, times and numbers as
 * text. There is one, English (United States), which every program knows.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "api.h"
#include "ce.h"

typedef uint32_t u32;

enum { ERROR_INVALID_PARAMETER = 87, ERROR_INSUFFICIENT_BUFFER = 122, LANGUAGE = 0x409 };
u32 ce_CharUpperW(u32 s);
u32 ce_CharLowerW(u32 s);
#define WIDE(p) ((u32)(uintptr_t)(p))

/* ---- characters ---- */

u32 ce_iswctype(u32 c, u32 mask) {              /* ctype.h's bits */
    enum { UPPER = 1, LOWER = 2, DIGIT = 4, SPACE = 8, PUNCT = 16, CONTROL = 32, BLANK = 64, HEX = 128, ALPHA = 256 };
    u32 k = 0;
    c &= 0xffff;
    if (c < 0x20 || c == 0x7f) k = CONTROL | (c >= 9 && c <= 13 ? SPACE : 0) | (c == 9 ? BLANK : 0);
    else if (c == ' ' || c == 0xa0) k = SPACE | BLANK;
    else if (c >= '0' && c <= '9') k = DIGIT | HEX;
    else if (ce_CharLowerW(c) != c) k = UPPER | ALPHA;
    else if (ce_CharUpperW(c) != c || c == 0xdf) k = LOWER | ALPHA;
    else k = c < 0xc0 || (c >= 0x2000 && c < 0x3000) ? PUNCT : ALPHA;
    if ((c | 0x20) >= 'a' && (c | 0x20) <= 'f') k |= HEX;
    return k & mask;
}
u32 ce_towlower(u32 c) { return ce_CharLowerW(c & 0xffff); }
u32 ce_towupper(u32 c) { return ce_CharUpperW(c & 0xffff); }
/* As words are ordered: by letters first, small ones before large ones if all else is the same */
static int compare(const WCHAR *a, u32 n, const WCHAR *b, u32 m, bool fold) {
    int last = 0;
    for (; n && m; n--, m--, a++, b++) {
        u32 x = ce_CharUpperW(*a), y = ce_CharUpperW(*b);
        if (x != y) return x < y ? -1 : 1;
        if (!last && *a != *b && !fold) last = *a == x ? 1 : -1;
    }
    return n ? 1 : m ? -1 : last;
}
u32 ce_CompareStringW(u32 locale, u32 flags, u32 a, int n, u32 b, int m) {      /* 1 less, 2 the same, 3 more */
    const WCHAR *x = G(const WCHAR, a), *y = G(const WCHAR, b);
    (void)locale;
    if (!a || !b) { ce_last_error = ERROR_INVALID_PARAMETER; return 0; }
    return (u32)(compare(x, n < 0 ? ce_wide_length(x) : (u32)n, y, m < 0 ? ce_wide_length(y) : (u32)m, flags & 1) + 2);         /* NORM_IGNORECASE */
}
int ce_lstrcmpW(u32 a, u32 b) { return (int)ce_CompareStringW(0, 0, a, -1, b, -1) - 2; }

/* ---- the locale ---- */

u32 ce_GetSystemDefaultLangID(void) { return LANGUAGE; }
u32 ce_GetUserDefaultLangID(void) { return LANGUAGE; }
u32 ce_GetSystemDefaultLCID(void) { return LANGUAGE; }
u32 ce_GetUserDefaultLCID(void) { return LANGUAGE; }
u32 ce_GetSystemDefaultUILanguage(void) { return LANGUAGE; }
u32 ce_GetUserDefaultUILanguage(void) { return LANGUAGE; }
u32 ce_ConvertDefaultLocale(u32 locale) { return locale == 0x400 || locale == 0x800 || !locale ? LANGUAGE : locale; }
u32 ce_IsValidLocale(u32 locale, u32 how) { (void)how; return ce_ConvertDefaultLocale(locale) == LANGUAGE; }

static const WCHAR *const day_names[7] = { u"Sunday", u"Monday", u"Tuesday", u"Wednesday", u"Thursday", u"Friday", u"Saturday" };
static const WCHAR *const month_names[12] = { u"January", u"February", u"March", u"April", u"May", u"June", u"July", u"August", u"September", u"October", u"November", u"December" };
static const WCHAR short_date[] = u"M/d/yyyy", long_date[] = u"dddd, MMMM dd, yyyy", time_format[] = u"h:mm:ss tt";

static u32 out(u32 to, u32 cap, const WCHAR *s, u32 n) {        /* n characters and a 0; cap 0: how many are needed */
    if (!cap) return n + 1;
    if (n + 1 > cap) { ce_last_error = ERROR_INSUFFICIENT_BUFFER; return 0; }
    memcpy(G(WCHAR, to), s, n * sizeof *s);
    G(WCHAR, to)[n] = 0;
    return n + 1;
}
u32 ce_GetLocaleInfoW(u32 locale, u32 type, u32 to, u32 cap) {
    static const struct { uint16_t type; const WCHAR *s; } values[] = {
        { 1, u"0409" }, { 2, u"English (United States)" }, { 3, u"ENU" }, { 4, u"English" }, { 5, u"1" }, { 6, u"United States" }, { 7, u"USA" }, { 8, u"United States" },
        { 9, u"0409" }, { 0xa, u"1" }, { 0xb, u"437" }, { 0xc, u"," }, { 0xd, u"1" }, { 0xe, u"." }, { 0xf, u"," }, { 0x10, u"3;0" }, { 0x11, u"2" }, { 0x12, u"1" }, { 0x13, u"0123456789" },
        { 0x14, u"$" }, { 0x15, u"USD" }, { 0x16, u"." }, { 0x17, u"," }, { 0x18, u"3;0" }, { 0x19, u"2" }, { 0x1a, u"2" }, { 0x1b, u"0" }, { 0x1c, u"0" }, { 0x1d, u"/" }, { 0x1e, u":" },
        { 0x1f, short_date }, { 0x20, long_date }, { 0x21, u"0" }, { 0x22, u"0" }, { 0x23, u"0" }, { 0x24, u"1" }, { 0x25, u"0" }, { 0x26, u"0" }, { 0x27, u"0" }, { 0x28, u"AM" }, { 0x29, u"PM" },
        { 0x50, u"" }, { 0x51, u"-" }, { 0x59, u"en" }, { 0x5a, u"US" }, { 0x1001, u"English" }, { 0x1002, u"United States" }, { 0x1003, time_format }, { 0x1004, u"1252" }, { 0x1005, u"0" },
        { 0x1006, u"MMMM, yyyy" }, { 0x1009, u"1" }, { 0x100b, u"6" }, { 0x100c, u"0" }, { 0x1010, u"1" } };
    const bool number = type & 0x20000000;      /* LOCALE_RETURN_NUMBER */
    WCHAR one[4];
    const WCHAR *s = NULL;
    (void)locale;
    type &= 0xffff;
    if (type >= 0x2a && type <= 0x30) s = day_names[(type - 0x2a + 1) % 7];     /* LOCALE_SDAYNAME1: Monday */
    else if (type >= 0x38 && type <= 0x43) s = month_names[type - 0x38];
    else if ((type >= 0x31 && type <= 0x37) || (type >= 0x44 && type <= 0x4f)) {                /* their first three letters */
        memcpy(one, type < 0x38 ? day_names[(type - 0x31 + 1) % 7] : month_names[type - 0x44], 6);
        one[3] = 0;
        s = one;
    } else for (u32 i = 0; i < sizeof values / sizeof *values && !s; i++) if (values[i].type == type) s = values[i].s;
    if (!s) { ce_last_error = ERROR_INVALID_PARAMETER; return 0; }
    if (!number) return out(to, cap, s, ce_wide_length(s));
    if (cap < 2) return cap ? 0 : 2;
    u32 v = 0;
    for (; *s >= '0' && *s <= '9'; s++) v = type == 1 || type == 9 ? v << 4 | (*s - '0') : v * 10 + (*s - '0');
    memcpy(G(void, to), &v, 4);
    return 2;
}
u32 ce_GetCPInfo(u32 cp, u32 to) {
    struct { u32 most; uint8_t none[2], lead[12]; } i = { cp == 65001 ? 3 : 1, { '?', 0 }, { 0 } };
    memcpy(G(void, to), &i, 18);
    return 1;
}

/* ---- dates and times ---- */

static void add(WCHAR *b, u32 *n, const WCHAR *s, u32 k) { while (k-- && *s && *n < 127) b[(*n)++] = *s++; }
static void digits(WCHAR *b, u32 *n, u32 v, u32 least) {
    u32 unit = 1, k = 1;
    while (v / unit > 9 || k < least) unit *= 10, k++;
    for (; unit && *n < 127; unit /= 10) b[(*n)++] = (WCHAR)('0' + v / unit % 10);
}
/* flags: 2 no seconds, 1 also no minutes, 4 no AM and PM, 8 24 hours: TIME_xxx */
static u32 as_text(const WCHAR *f, const date_t *t, bool time, u32 flags, u32 to, u32 cap) {
    WCHAR b[128];
    u32 n = 0;
    for (; *f;) {
        const WCHAR c = *f;
        u32 k = 1;
        if (c == '\'') {                        /* as it stands; two of them are one */
            for (f++; *f && (*f != '\'' || f[1] == '\''); f++) { if (*f == '\'') f++; add(b, &n, f, 1); }
            if (*f) f++;
            continue;
        }
        while (f[k] == c) k++;
        f += k;
        u32 hour = t->hour;
        if (time) switch (c) {
        case 'h': if (!(flags & 8)) hour = (hour + 11) % 12 + 1; digits(b, &n, hour, k > 1 ? 2 : 1); continue;
        case 'H': digits(b, &n, hour, k > 1 ? 2 : 1); continue;
        case 'm': case 's':
            if (!(flags & 1) && !(c == 's' && flags & 2)) { digits(b, &n, c == 'm' ? t->minute : t->second, k > 1 ? 2 : 1); continue; }
            while (n && b[n - 1] == ':') n--;   /* with what stood before it */
            continue;
        case 't': if (!(flags & 12)) add(b, &n, hour < 12 ? u"AM" : u"PM", k > 1 ? 2 : 1); else while (n && b[n - 1] == ' ') n--; continue;
        default: break;
        } else switch (c) {
        case 'd': if (k < 3) digits(b, &n, t->day, k); else add(b, &n, day_names[t->weekday % 7], k == 3 ? 3 : 99); continue;
        case 'M': if (k < 3) digits(b, &n, t->month, k); else add(b, &n, month_names[(t->month + 11u) % 12], k == 3 ? 3 : 99); continue;
        case 'y': if (k > 2) digits(b, &n, t->year, 4); else digits(b, &n, t->year % 100, k); continue;
        case 'g': continue;
        default: break;
        }
        while (k--) add(b, &n, &c, 1);
    }
    return out(to, cap, b, n);
}
static void when(u32 from, date_t *t) {
    if (from) *t = *G(const date_t, from); else ce_GetLocalTime(WIDE(t));
    uint64_t v;                                 /* the day of the week is not taken from the program */
    if (ce_SystemTimeToFileTime(WIDE(t), WIDE(&v))) ce_FileTimeToSystemTime(WIDE(&v), WIDE(t));
}
u32 ce_GetDateFormatW(u32 locale, u32 flags, u32 from, u32 format, u32 to, u32 cap) {
    date_t t;
    (void)locale;
    when(from, &t);
    return as_text(format ? G(const WCHAR, format) : flags & 2 ? long_date : flags & 8 ? u"MMMM, yyyy" : short_date, &t, false, 0, to, cap);
}
u32 ce_GetTimeFormatW(u32 locale, u32 flags, u32 from, u32 format, u32 to, u32 cap) {
    date_t t;
    (void)locale;
    when(from, &t);
    return as_text(format ? G(const WCHAR, format) : time_format, &t, true, flags, to, cap);
}

/* ---- numbers ---- */

typedef struct { u32 digits, zero, group, point, comma, minus; } numberfmt_t;                   /* a NUMBERFMT */
u32 ce_GetNumberFormatW(u32 locale, u32 flags, u32 number, u32 format, u32 to, u32 cap) {
    static const numberfmt_t usual = { 2, 1, 3, 0, 0, 1 };
    const numberfmt_t *f = format ? G(const numberfmt_t, format) : &usual;
    const WCHAR *s = G(const WCHAR, number), *point = format && f->point ? G(const WCHAR, f->point) : u".", *comma = format && f->comma ? G(const WCHAR, f->comma) : u",";
    WCHAR b[128];
    u32 n = 0, whole = 0;
    (void)locale; (void)flags;
    if (*s == '-') { add(b, &n, s, 1); s++; }
    while (s[whole] >= '0' && s[whole] <= '9') whole++;
    if (!whole && f->zero) add(b, &n, u"0", 1);
    for (u32 i = 0; i < whole; i++) { add(b, &n, s + i, 1); if (f->group && whole - i > 1 && (whole - i - 1) % f->group == 0) add(b, &n, comma, 9); }
    if (f->digits) add(b, &n, point, 9);
    s += whole + (s[whole] == '.');
    for (u32 i = 0; i < f->digits; i++) { bool any = *s >= '0' && *s <= '9'; add(b, &n, any ? s : u"0", 1); if (any) s++; }
    return out(to, cap, b, n);
}

/* ---- messages ---- */

/* Of the system's messages only the number is there. In a string %1..%99 are the program's strings. */
u32 ce_FormatMessageW(u32 flags, u32 source, u32 id, u32 language, u32 to, u32 cap, u32 args) {
    enum { ALLOCATE = 0x100, IGNORE = 0x200, FROM_STRING = 0x400, FROM_SYSTEM = 0x1000, ARRAY = 0x2000 };
    u32 ce_LocalAlloc(u32 how, u32 n);
    WCHAR own[24];
    const WCHAR *f = own;
    u32 n = 0, room = flags & ALLOCATE ? (cap > 1024 ? cap : 1024) : cap;
    (void)language;
    if (flags & FROM_STRING) f = G(const WCHAR, source);
    else if (flags & FROM_SYSTEM) { ce_format(own, 24, true, "Error %u.", false, &id); flags |= IGNORE; }
    else { ce_last_error = 317; return 0; }     /* ERROR_MR_MID_NOT_FOUND */
    const u32 *a = !args || flags & IGNORE ? NULL : flags & ARRAY ? G(const u32, args) : G(const u32, *G(const u32, args));
    WCHAR *b = flags & ALLOCATE ? G(WCHAR, ce_LocalAlloc(0, room * 2)) : G(WCHAR, to);
    if (!b || !room) return 0;
    for (; *f; f++) {
        const WCHAR *s = f;
        u32 k = 1;
        if (*f == '%' && f[1]) {
            f++;
            if (*f == '0') break;
            if (*f >= '1' && *f <= '9') {
                u32 i = *f - '0';
                if (f[1] >= '0' && f[1] <= '9') i = i * 10 + *++f - '0';
                if (f[1] == '!') for (f += 2; *f && *f != '!'; f++) { }         /* its format: a string anyway */
                if (a) { s = G(const WCHAR, a[i - 1]); k = s ? ce_wide_length(s) : 0; } else k = 0;
            } else s = *f == 'n' ? u"\r\n" : f, k = *f == 'n' ? 2 : 1;
        }
        for (; k && n + 1 < room; k--) b[n++] = *s++;
    }
    b[n] = 0;
    if (flags & ALLOCATE) *G(u32, to) = WIDE(b);
    return n;
}
