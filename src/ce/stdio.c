/*
 * pico-pxa: the C library's streams, printf and scanf.
 * SPDX-License-Identifier: MIT
 *
 * A FILE is ours alone: programs know only its address. It sits on a handle of file.c with a buffer
 * of its own. As CE 5.0 documents: text mode unless "b" is given, where CR LF is one character and
 * Ctrl-Z the end; and in text mode the functions for wide characters read and write narrow ones.
 * stdout and stderr go to the console until _wfreopen; stdin is empty.
 */
#include <string.h>

#include "api.h"

typedef uint32_t u32;

enum { SIZE = 4096, INVALID = -1, END = -1 };

typedef struct stream {
    struct stream *next;                        /* the open ones */
    u32 handle;                                 /* INVALID: the console */
    bool std, reads, writes, append, text, eof, error;
    bool dirty;                                 /* the buffer holds what is to be written, else what was read */
    int back;                                   /* ungetc's, or END */
    u32 base, at, have;                         /* where the buffer lies in the file, the next byte in it, its end */
    uint8_t *buffer;
} stream_t;

static stream_t std[3];
static stream_t *open_streams;

/* ---- bytes ---- */

static bool flush(stream_t *f) {                /* afterwards the buffer is empty and `base` the position */
    bool ok = true;
    if (f->dirty) {
        u32 put;
        if (f->append) f->base = ce_SetFilePointer(f->handle, 0, 0, 2);
        else ce_SetFilePointer(f->handle, f->base, 0, 0);
        ok = ce_WriteFile(f->handle, (u32)(uintptr_t)f->buffer, f->at, (u32)(uintptr_t)&put, 0);
        if (!ok) f->error = true;
    }
    f->base += f->at;
    f->at = f->have = 0;
    f->dirty = false;
    return ok;
}
static bool ready(stream_t *f) {
    if (!f->buffer && !(f->buffer = plat_alloc(SIZE, 8))) f->error = true;
    return f->buffer != NULL;
}
static u32 fill(stream_t *f, void *to, u32 n) {
    u32 got = 0;
    ce_SetFilePointer(f->handle, f->base, 0, 0);
    if (!ce_ReadFile(f->handle, (u32)(uintptr_t)to, n, (u32)(uintptr_t)&got, 0)) f->error = true;
    else if (!got) f->eof = true;
    return got;
}
static int get_raw(stream_t *f) {
    if (f->at < f->have && !f->dirty) return f->buffer[f->at++];
    if (f->handle == (u32)INVALID || !f->reads) { *(f->reads ? &f->eof : &f->error) = true; return END; }
    if (!ready(f)) return END;
    flush(f);
    f->have = fill(f, f->buffer, SIZE);
    return f->have ? f->buffer[f->at++] : END;
}
static int get(stream_t *f) {
    if (f->back != END) { int c = f->back; f->back = END; return c; }
    int c = get_raw(f);
    if (!f->text) return c;
    if (c == 26) { f->at--; f->eof = true; return END; }
    if (c != '\r') return c;
    int c2 = get_raw(f);
    if (c2 == '\n') return c2;
    if (c2 != END) f->at--;                     /* it was read just now: it is in the buffer */
    f->eof = false;
    return c;
}
static void put_raw(stream_t *f, uint8_t c) {
    if (!f->dirty) {
        if (!ready(f)) return;
        flush(f);
        f->dirty = true;
    }
    f->buffer[f->at++] = c;
    if (f->at == SIZE) flush(f);
}
static bool put(stream_t *f, const void *from, u32 n) {
    const uint8_t *s = from;
    f->back = END;
    if (!f->writes) { f->error = true; return false; }
    if (f->std && f->handle == (u32)INVALID) {
        char part[128];
        for (u32 k = 0, whole = 0; n; ) {       /* UTF-8 stays as it is, what is none is taken as Latin-1 */
            uint8_t c = *s++;
            if (!whole) {
                const u32 more = c >= 0xf0 && c < 0xf5 ? 3 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xc2 && c < 0xe0 ? 1 : 0;
                u32 j = 0;
                while (j < more && j + 1 < n && s[j] >> 6 == 2) j++;
                if (more && j == more) whole = more + 1;
            }
            n--;
            if (whole) { whole--; part[k++] = (char)c; }
            else if (c >= 0x80) { part[k++] = (char)(0xc0 | c >> 6); part[k++] = (char)(0x80 | (c & 63)); }
            else if (c) part[k++] = (char)c;
            if (k > sizeof part - 3 || !n) { part[k] = 0; plat_debug(part); k = 0; }
        }
        return true;
    }
    for (; n && !f->error; n--, s++) {
        if (f->text && *s == '\n') put_raw(f, '\r');
        put_raw(f, *s);
    }
    return !f->error;
}

/* ---- streams ---- */

/* As many as mode says; false: it says nothing */
static bool set_mode(stream_t *f, const WCHAR *mode, u32 *how) {
    f->reads = mode[0] == 'r';
    f->writes = mode[0] == 'w' || mode[0] == 'a';
    f->append = mode[0] == 'a';
    f->text = true;
    *how = mode[0] == 'r' ? 3 : mode[0] == 'w' ? 2 : 4;
    if (!f->reads && !f->writes) return false;
    for (const WCHAR *m = mode + 1; *m && *m != ','; m++) {
        if (*m == '+') f->reads = f->writes = true;
        if (*m == 'b') f->text = false;
    }
    return true;
}
static bool open_as(stream_t *f, const WCHAR *name, const WCHAR *mode) {
    u32 how;
    f->back = END;
    f->eof = f->error = f->dirty = false;
    f->base = f->at = f->have = 0;
    f->handle = (u32)INVALID;
    if (!name || !mode || !set_mode(f, mode, &how)) { ce_last_error = 87; return false; }
    f->handle = ce_CreateFileW((u32)(uintptr_t)name, (f->reads ? (u32)CE_READ_ACCESS : 0) | (f->writes ? CE_WRITE_ACCESS : 0), 3, 0, how, 0x80, 0);
    if (f->handle != (u32)INVALID && f->append) f->base = ce_SetFilePointer(f->handle, 0, 0, 2);
    return f->handle != (u32)INVALID;
}
static int let_go(stream_t *f) {                /* what it stands on */
    int r = 0;
    if (f->handle != (u32)INVALID) {
        if (f->dirty && !flush(f)) r = END;
        if (!ce_CloseHandle(f->handle)) r = END;
    }
    if (f->buffer) plat_free(f->buffer);
    f->buffer = NULL;
    f->handle = (u32)INVALID;
    return r;
}

u32 ce__wfopen(u32 name, u32 mode) {
    stream_t *f = plat_alloc(sizeof *f, 8);
    if (!f) return 0;
    memset(f, 0, sizeof *f);
    if (!name || !mode || !open_as(f, G(WCHAR, name), G(WCHAR, mode))) { plat_free(f); return 0; }
    f->next = open_streams;
    open_streams = f;
    return (u32)(uintptr_t)f;
}
u32 ce__wfdopen(u32 handle, u32 mode) {        /* a stream on what CreateFile() gave */
    stream_t *f = plat_alloc(sizeof *f, 8);
    u32 how;
    if (!f) return 0;
    memset(f, 0, sizeof *f);
    if (!mode || !set_mode(f, G(WCHAR, mode), &how) || ce_GetFileSize(handle, 0) == ~0u) { plat_free(f); return 0; }
    f->back = END;
    f->handle = handle;
    f->base = ce_SetFilePointer(handle, 0, 0, f->append ? 2 : 1);
    f->next = open_streams;
    open_streams = f;
    return (u32)(uintptr_t)f;
}
u32 ce_fopen(u32 name, u32 mode) {
    WCHAR wide[260], m[16];
    if (!name || !mode) return 0;
    ce_MultiByteToWideChar(0, 0, name, -1, (u32)(uintptr_t)wide, 259);
    ce_MultiByteToWideChar(0, 0, mode, -1, (u32)(uintptr_t)m, 15);
    wide[259] = m[15] = 0;
    return ce__wfopen((u32)(uintptr_t)wide, (u32)(uintptr_t)m);
}
int ce_fclose(u32 file) {
    stream_t *f = G(stream_t, file), **p = &open_streams;
    if (f >= std && f < std + 3) return let_go(f);
    while (*p && *p != f) p = &(*p)->next;
    if (!*p) return END;                        /* closed already: what was there may be someone else's now */
    int r = let_go(f);
    *p = f->next;
    plat_free(f);
    return r;
}
u32 ce__wfreopen(u32 name, u32 mode, u32 file) {
    stream_t *f = G(stream_t, file);
    if (!file) return 0;
    let_go(f);
    if (name && mode && open_as(f, G(WCHAR, name), G(WCHAR, mode))) return file;
    if (!f->std) ce_fclose(file);
    return 0;
}
int ce__fcloseall(void) {
    int n = 0;
    for (; open_streams; n++) ce_fclose((u32)(uintptr_t)open_streams);
    return n;
}
u32 ce__getstdfilex(u32 i) { return i < 3 ? (u32)(uintptr_t)&std[i] : 0; }
int ce__setmode(u32 file, u32 mode) {
    enum { O_TEXT = 0x4000, O_BINARY = 0x8000 };
    stream_t *f = G(stream_t, file);
    if (!file || (mode != O_TEXT && mode != O_BINARY)) return -1;
    int was = f->text ? O_TEXT : O_BINARY;
    f->text = mode == O_TEXT;
    return was;
}
u32 ce__fileno(u32 file) { return G(stream_t, file)->handle; }

void ce_stdio_init(void) {
    open_streams = NULL;
    for (u32 i = 0; i < 3; i++) std[i] = (stream_t){ .handle = (u32)INVALID, .std = true, .reads = !i, .writes = i, .text = true, .back = END };
}
void ce_stdio_end(void) {
    ce__fcloseall();
    for (u32 i = 0; i < 3; i++) let_go(&std[i]);
}

int ce_fflush(u32 file) {
    int r = 0;
    if (file) { stream_t *f = G(stream_t, file); return f->dirty && !flush(f) ? END : 0; }
    for (stream_t *f = open_streams; f; f = f->next) if (f->dirty && !flush(f)) r = END;
    for (u32 i = 0; i < 3; i++) if (std[i].dirty && !flush(&std[i])) r = END;
    return r;
}
int ce__flushall(void) { int n = 3; for (stream_t *f = open_streams; f; f = f->next) n++; ce_fflush(0); return n; }
int ce_feof(u32 file) { return G(stream_t, file)->eof; }
int ce_ferror(u32 file) { return G(stream_t, file)->error; }
void ce_clearerr(u32 file) { stream_t *f = G(stream_t, file); f->eof = f->error = false; }

int ce_ftell(u32 file) {
    stream_t *f = G(stream_t, file);
    if (f->handle == (u32)INVALID) return -1;
    return (int)(f->base + f->at - (f->back != END));
}
int ce_fseek(u32 file, int to, u32 from) {
    stream_t *f = G(stream_t, file);
    if (f->handle == (u32)INVALID || from > 2) return -1;
    if (from == 1) to += ce_ftell(file);
    if (f->dirty && !flush(f)) return -1;
    if (from == 2) to += (int)ce_GetFileSize(f->handle, 0);
    if (to < 0) return -1;
    f->back = END;
    f->eof = false;
    if ((u32)to >= f->base && (u32)to <= f->base + f->have) { f->at = (u32)to - f->base; return 0; }    /* it is in the buffer */
    f->base = (u32)to;
    f->at = f->have = 0;
    return 0;
}
int ce_fgetpos(u32 file, u32 pos) {
    int at = ce_ftell(file);
    G(int, pos)[0] = at;
    G(int, pos)[1] = 0;
    return at < 0 ? -1 : 0;
}
int ce_fsetpos(u32 file, u32 pos) { return ce_fseek(file, *G(int, pos), 0); }
int ce_setvbuf(u32 file, u32 buffer, u32 mode, u32 n) { (void)file; (void)buffer; (void)mode; (void)n; return 0; }

u32 ce_fread(u32 to, u32 size, u32 n, u32 file) {
    stream_t *f = G(stream_t, file);
    uint8_t *p = G(uint8_t, to);
    u32 bytes = size * n, k = 0;
    if (!bytes) return 0;
    if (f->text) {
        for (int c; k < bytes && (c = get(f)) != END; k++) p[k] = (uint8_t)c;
        return k / size;
    }
    while (k < bytes) {
        u32 left = bytes - k, have = f->dirty ? 0 : f->have - f->at;
        if (f->back == END && have) {
            if (have > left) have = left;
            memcpy(p + k, f->buffer + f->at, have);
            f->at += have;
            k += have;
        } else if (f->back == END && left >= SIZE && f->reads && f->handle != (u32)INVALID) {   /* past the buffer */
            flush(f);
            u32 got = fill(f, p + k, left & ~511u);
            f->base += got;
            k += got;
            if (!got) break;
        } else {
            int c = get(f);
            if (c == END) break;
            p[k++] = (uint8_t)c;
        }
    }
    return k / size;
}
u32 ce_fwrite(u32 from, u32 size, u32 n, u32 file) {
    stream_t *f = G(stream_t, file);
    u32 bytes = size * n;
    if (!bytes) return 0;
    if (f->writes && !f->text && bytes >= SIZE && !f->error) {
        u32 done = 0;
        flush(f);
        if (f->append) f->base = ce_SetFilePointer(f->handle, 0, 0, 2);
        else ce_SetFilePointer(f->handle, f->base, 0, 0);
        f->back = END;
        if (!ce_WriteFile(f->handle, from, bytes, (u32)(uintptr_t)&done, 0)) f->error = true;
        f->base += done;
        return done / size;
    }
    return put(f, G(void, from), bytes) ? n : 0;
}

/* ---- characters and lines ---- */

int ce_fgetc(u32 file) { return get(G(stream_t, file)); }
int ce_fputc(int c, u32 file) { uint8_t b = (uint8_t)c; return put(G(stream_t, file), &b, 1) ? b : END; }
int ce_ungetc(int c, u32 file) {
    stream_t *f = G(stream_t, file);
    if (c == END || f->back != END) return END;
    f->eof = false;
    return f->back = c & 0xff;
}
int ce_fputs(u32 s, u32 file) { const char *p = G(char, s); return put(G(stream_t, file), p, strlen(p)) ? 0 : END; }
u32 ce_fgets(u32 to, int cap, u32 file) {
    char *p = G(char, to);
    int c = 0, n = 0;
    while (n + 1 < cap && c != '\n' && (c = ce_fgetc(file)) != END) p[n++] = (char)c;
    if (cap > 0) p[n] = 0;
    return n ? to : 0;
}
int ce_getchar(void) { return get(&std[0]); }
int ce_putchar(int c) { return ce_fputc(c, (u32)(uintptr_t)&std[1]); }
int ce_puts(u32 s) { return ce_fputs(s, (u32)(uintptr_t)&std[1]) || ce_putchar('\n') == END ? END : 0; }

int ce_fgetwc(u32 file) {
    stream_t *f = G(stream_t, file);
    int c = get(f), c2;
    if (f->text || c == END) return c == END ? 0xffff : c;
    return (c2 = get(f)) == END ? 0xffff : c | c2 << 8;
}
int ce_fputwc(u32 c, u32 file) {
    stream_t *f = G(stream_t, file);
    WCHAR w = (WCHAR)c;
    uint8_t b = w < 256 ? (uint8_t)w : '?';
    return (f->text ? put(f, &b, 1) : put(f, &w, 2)) ? w : 0xffff;
}
int ce_fputws(u32 s, u32 file) {
    for (const WCHAR *p = G(WCHAR, s); *p; p++) if (ce_fputwc(*p, file) == 0xffff) return END;
    return 0;
}
u32 ce_fgetws(u32 to, int cap, u32 file) {
    WCHAR *p = G(WCHAR, to);
    int c = 0, n = 0;
    while (n + 1 < cap && c != '\n' && (c = ce_fgetwc(file)) != 0xffff) p[n++] = (WCHAR)c;
    if (cap > 0) p[n] = 0;
    return n ? to : 0;
}

/* ---- printf ---- */

static int print(u32 file, u32 fmt, const u32 *args) {
    char some[256], *b = some;
    const char *s = G(char, fmt);
    u32 n = (u32)ce_format(some, sizeof some, false, s, false, args);
    if (n >= sizeof some) {
        if (!(b = plat_alloc(n + 1, 8))) return -1;
        ce_format(b, n + 1, false, s, false, args);
    }
    bool ok = put(G(stream_t, file), b, n);
    if (b != some) plat_free(b);
    return ok ? (int)n : -1;
}
static int print_wide(u32 file, u32 fmt, const u32 *args) {
    WCHAR some[256], *b = some;
    const WCHAR *s = G(WCHAR, fmt);
    u32 n = (u32)ce_format(some, 256, true, s, true, args);
    if (n >= 256) {
        if (!(b = plat_alloc((n + 1) * sizeof *b, 8))) return -1;
        ce_format(b, n + 1, true, s, true, args);
    }
    int r = ce_fputws((u32)(uintptr_t)b, file);
    if (b != some) plat_free(b);
    return r ? -1 : (int)n;
}
#define ARGS(last, call) va_list ap; va_start(ap, last); int n = call; va_end(ap); return n
#define STDOUT (u32)(uintptr_t)&std[1]
int ce_fprintf(u32 file, u32 fmt, ...) { ARGS(fmt, print(file, fmt, ce_raw(ap))); }
int ce_printf(u32 fmt, ...) { ARGS(fmt, print(STDOUT, fmt, ce_raw(ap))); }
int ce_vfprintf(u32 file, u32 fmt, u32 args) { return print(file, fmt, G(u32, args)); }
int ce_vprintf(u32 fmt, u32 args) { return print(STDOUT, fmt, G(u32, args)); }
int ce_fwprintf(u32 file, u32 fmt, ...) { ARGS(fmt, print_wide(file, fmt, ce_raw(ap))); }
int ce_wprintf(u32 fmt, ...) { ARGS(fmt, print_wide(STDOUT, fmt, ce_raw(ap))); }
int ce_vfwprintf(u32 file, u32 fmt, u32 args) { return print_wide(file, fmt, G(u32, args)); }

/* Into memory: -1 when it does not fit. What does fit ends with a 0 even then; Microsoft's leaves it out. */
static int print_to(u32 to, u32 cap, u32 fmt, const u32 *args) {
    int n = ce_format(G(char, to), cap, false, G(char, fmt), false, args);
    return n < (int)cap ? n : -1;
}
int ce__snprintf(u32 to, u32 cap, u32 fmt, ...) { ARGS(fmt, print_to(to, cap, fmt, ce_raw(ap))); }
int ce__vsnprintf(u32 to, u32 cap, u32 fmt, u32 args) { return print_to(to, cap, fmt, G(u32, args)); }
int ce_vsprintf(u32 to, u32 fmt, u32 args) { return print_to(to, 0x7fffffff, fmt, G(u32, args)); }

/* ---- scanf ---- */

/* 1.25e-3 and the like at s; *used: how much of it is a number. To the nearest with up to 15 digits. */
double ce_number(const char *s, u32 *used) {
    const char *p = s, *end = s;
    uint64_t m = 0;
    int e = 0, digits = 0;
    bool minus = *p == '-', point = false;
    if (*p == '-' || *p == '+') p++;
    for (;; p++) {
        if (*p == '.' && !point) { point = true; continue; }
        if (*p < '0' || *p > '9') break;
        if (m < 100000000000000000ull) { m = m * 10 + (u32)(*p - '0'); e -= point; }
        else e += !point;
        digits++;
    }
    if (digits) end = p;
    if (digits && (*p == 'e' || *p == 'E')) {
        const char *q = p + 1;
        bool down = *q == '-';
        if (*q == '-' || *q == '+') q++;
        if (*q >= '0' && *q <= '9') {
            int x = 0;
            for (; *q >= '0' && *q <= '9'; q++) if (x < 10000) x = x * 10 + *q - '0';
            e += down ? -x : x;
            end = q;
        }
    }
    *used = (u32)(end - s);
    double v = (double)m, ten = 10, scale = 1;
    if (e < -330) { v = 0; e = 0; }
    if (e > 330) e = 330;
    if (e < -290) { v /= 1e60; e += 60; }       /* 10^300 and more at once would be too much */
    for (int k = e < 0 ? -e : e; k; k >>= 1, ten *= ten) if (k & 1) scale *= ten;
    if (m) v = e < 0 ? v / scale : v * scale;
    return minus ? -v : v;
}

typedef struct { const char *s; const WCHAR *w; stream_t *f; u32 n; int back; } source_t;
static int next(source_t *in) {
    int c;
    if (in->back != END) { c = in->back; in->back = END; in->n++; return c; }
    if (in->f) c = get(in->f);
    else if (in->w) { c = *in->w ? *in->w++ : END; }
    else c = *in->s ? (uint8_t)*in->s++ : END;
    if (c != END) in->n++;
    return c;
}
static void unread(source_t *in, int c) { if (c != END) { in->back = c; in->n--; } }
static bool white(int c) { return c == ' ' || (c >= 9 && c <= 13); }

static int scan(source_t *in, const void *fmt, bool fmt_wide, const u32 *a) {
#define FMT(i) (fmt_wide ? ((const WCHAR *)fmt)[i] : ((const uint8_t *)fmt)[i])
    int done = 0, c;
    in->back = END;
    for (u32 i = 0, w; (w = FMT(i)); i++) {
        if (white((int)w)) { while (white(c = next(in))) { } unread(in, c); continue; }
        if (w == '%' && FMT(i + 1) == '%') { i++; while (white(c = next(in))) { } unread(in, c); }
        else if (w == '%') {
            bool drop = false, quad = false;
            int size = 0;                       /* 1 h, 2 l or w, 3 hh */
            u32 width = 0;
            w = FMT(++i);
            if (w == '*') { drop = true; w = FMT(++i); }
            for (; w - '0' < 10; w = FMT(++i)) width = width * 10 + w - '0';
            for (;; w = FMT(++i)) {
                if (w == 'h') size = 1;
                else if (w == 'l' || w == 'w') { quad = w == 'l' && size == 2; size = 2; }
                else if (w == 'L') size = 2;
                else if (w == 'I' && FMT(i + 1) == '6' && FMT(i + 2) == '4') { quad = true; i += 2; }
                else break;
            }
            if (!w) break;
            if (w == 'n') { if (!drop) *G(u32, *a++) = in->n; continue; }
            bool set = w == '[', chars = w == 'c' || w == 'C', text = w == 's' || w == 'S';
            if (!set && !chars) { while (white(c = next(in))) { } unread(in, c); }
            c = next(in);
            if (c == END) return done ? done : END;
            if (set || chars || text) {
                bool wide = size ? size == 2 : fmt_wide == (w != 'S' && w != 'C'), except = false;
                u32 from = 0, to = 0, n = 0;
                if (set) {
                    if (FMT(i + 1) == '^') { except = true; i++; }
                    from = ++i;
                    if (FMT(i) == ']') i++;     /* the first one is one of the characters */
                    while (FMT(i) && FMT(i) != ']') i++;
                    to = i;
                    if (!FMT(i)) i--;
                }
                void *out = drop ? NULL : G(void, *a++);
                if (!width) width = chars ? 1 : ~0u;
                for (; c != END && n < width; n++, c = next(in)) {
                    if (text && white(c)) break;
                    if (set) {
                        bool one = false;
                        for (u32 k = from; k < to; k++) {
                            u32 lo = FMT(k), hi = lo;
                            if (k + 2 < to && FMT(k + 1) == '-') { hi = FMT(k + 2); k += 2; }
                            one |= (u32)c >= lo && (u32)c <= hi;
                        }
                        if (one == except) break;
                    }
                    if (out) { if (wide) ((WCHAR *)out)[n] = (WCHAR)c; else ((char *)out)[n] = (char)c; }
                }
                unread(in, c);
                if (!n || (chars && n < width)) return done;
                if (out && !chars) { if (wide) ((WCHAR *)out)[n] = 0; else ((char *)out)[n] = 0; }
                done += !drop;
                continue;
            }
            if (w == 'e' || w == 'f' || w == 'g' || w == 'E' || w == 'G') {
                char b[64];
                u32 n = 0, used;
                if (!width || width > 63) width = 63;
                for (; n < width && c != END && ((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+' || c == 'e' || c == 'E'); c = next(in)) b[n++] = (char)c;
                unread(in, c);
                b[n] = 0;
                double v = ce_number(b, &used);
                if (!used) return done;
                if (drop) continue;
                if (size == 2) memcpy(G(void, *a++), &v, 8); else { float f = (float)v; memcpy(G(void, *a++), &f, 4); }
                done++;
                continue;
            }
            u32 base = w == 'd' || w == 'u' ? 10 : w == 'i' ? 0 : w == 'o' ? 8 : w == 'x' || w == 'X' || w == 'p' ? 16 : 1;
            if (base == 1) return done;
            bool minus = c == '-', any = false;
            uint64_t v = 0;
            if (!width) width = ~0u;
            if (c == '-' || c == '+') { c = next(in); width--; }
            if (width && c == '0' && (base == 16 || !base)) {
                any = true;
                c = next(in);
                width--;
                if (width && (c == 'x' || c == 'X')) { base = 16; c = next(in); width--; }
                else if (!base) base = 8;
            }
            if (!base) base = 10;
            for (; width && c != END; width--, c = next(in)) {
                u32 d = c >= '0' && c <= '9' ? (u32)c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (u32)(c | 32) - 'a' + 10 : 99;
                if (d >= base) break;
                v = v * base + d;
                any = true;
            }
            unread(in, c);
            if (!any) return done;
            if (drop) continue;
            if (minus) v = -v;
            void *out = G(void, *a++);
            memcpy(out, &v, quad ? 8 : size == 1 ? 2 : 4);
            done++;
            continue;
        }
        c = next(in);
        if (c != (int)w) { unread(in, c); return done || c != END ? done : END; }
    }
    return done;
#undef FMT
}
int ce_sscanf(u32 s, u32 fmt, ...) {
    source_t in = { .s = G(char, s) };
    ARGS(fmt, scan(&in, G(void, fmt), false, ce_raw(ap)));
}
int ce_swscanf(u32 s, u32 fmt, ...) {
    source_t in = { .w = G(WCHAR, s) };
    ARGS(fmt, scan(&in, G(void, fmt), true, ce_raw(ap)));
}
int ce_fscanf(u32 file, u32 fmt, ...) {
    source_t in = { .f = G(stream_t, file) };
    va_list ap;
    va_start(ap, fmt);
    int n = scan(&in, G(void, fmt), false, ce_raw(ap));
    va_end(ap);
    if (in.back != END) { in.f->back = in.back & 0xff; in.f->eof = false; }
    return n;
}
