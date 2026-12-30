/*
 * pico-pxa: files and folders, on FatFs.
 * SPDX-License-Identifier: MIT
 *
 * A CE device has no drives and no current folder. Its root \ is the object store, with \Windows and
 * \Temp, and a card is a folder there. Here \ is one folder of the card (ce_files_init), and the whole
 * card is \Storage Card, a USB stick \USB Disk. A name without \ at its start is one in the root.
 *
 * The program's position in a file is kept here: FatFs would make a file longer (or stop at its end)
 * when only the pointer moves.
 */
#include <string.h>

#include "api.h"
#include "ff.h"

typedef uint32_t u32;

enum { MAX_PATH = 260 };
enum { INVALID = -1 };
#ifndef CE_MAP_FROM
#define CE_MAP_FROM (1 << 20)                   /* bytes: a larger file gets a map, see make_map() */
#endif
enum { ATTRIBUTE_DIRECTORY = 0x10, ATTRIBUTE_NORMAL = 0x80, ATTRIBUTE_TEMPORARY = 0x100 };  /* the last with a folder: a card */
enum { ERROR_FILE_NOT_FOUND = 2, ERROR_PATH_NOT_FOUND = 3, ERROR_TOO_MANY_OPEN_FILES = 4, ERROR_ACCESS_DENIED = 5,
       ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_NOT_SAME_DEVICE = 17, ERROR_NO_MORE_FILES = 18, ERROR_WRITE_PROTECT = 19,
       ERROR_NOT_READY = 21, ERROR_GEN_FAILURE = 31, ERROR_SHARING_VIOLATION = 32, ERROR_DEV_NOT_EXIST = 55, ERROR_FILE_EXISTS = 80,
       ERROR_INVALID_PARAMETER = 87, ERROR_DISK_FULL = 112, ERROR_INSUFFICIENT_BUFFER = 122, ERROR_INVALID_NAME = 123,
       ERROR_NEGATIVE_SEEK = 131, ERROR_DIR_NOT_EMPTY = 145, ERROR_ALREADY_EXISTS = 183, ERROR_NOACCESS = 998 };

static u32 fail(u32 error) { ce_last_error = error; return 0; }
static u32 done(FRESULT r) {                    /* TRUE, or FALSE and the reason */
    static const uint8_t errors[] = { 0, ERROR_GEN_FAILURE, ERROR_GEN_FAILURE, ERROR_NOT_READY, ERROR_FILE_NOT_FOUND, ERROR_PATH_NOT_FOUND,
        ERROR_INVALID_NAME, ERROR_ACCESS_DENIED, ERROR_ALREADY_EXISTS, ERROR_GEN_FAILURE, ERROR_WRITE_PROTECT, ERROR_PATH_NOT_FOUND,
        ERROR_PATH_NOT_FOUND, ERROR_PATH_NOT_FOUND, ERROR_GEN_FAILURE, ERROR_NOT_READY, ERROR_SHARING_VIOLATION, ERROR_NOT_ENOUGH_MEMORY,
        ERROR_TOO_MANY_OPEN_FILES, ERROR_INVALID_PARAMETER };
    return r == FR_OK ? 1 : fail(r < sizeof errors ? errors[r] : ERROR_GEN_FAILURE);
}

/* ---- names ---- */

static char root[32] = "0:/";
static const struct { const WCHAR *name; const char *path; } volumes[] = { { u"Storage Card", "0:/" }, { u"USB Disk", "1:/" } };
enum { VOLUMES = sizeof volumes / sizeof *volumes };

void ce_files_init(const char *folder) {
    u32 drive = folder[0] && folder[1] == ':' ? 0 : 2;
    memcpy(root, "0:", drive);
    strncpy(root + drive, folder, sizeof root - 1 - drive);
}

static bool there(u32 volume) {
    FFDIR d;
    if (!strcmp(volumes[volume].path, root)) return false;      /* it is \ already */
    if (f_opendir(&d, volumes[volume].path) != FR_OK) return false;
    f_closedir(&d);
    return true;
}

/* CE's name to FatFs's. *top: 1: it is \, 2: a volume; FatFs has no attributes for these. */
static bool card_path(char to[CE_PATH_BYTES], const WCHAR *s, int *top) {
    const char *start = root;
    while (*s == '\\' || *s == '/') s++;
    u32 first = 0;
    while (s[first] && s[first] != '\\' && s[first] != '/') first++;
    for (u32 i = 0; i < VOLUMES; i++) if (ce_wide_length(volumes[i].name) == first && !ce_wide_compare(s, volumes[i].name, first)) { start = volumes[i].path; s += first; }
    while (*s == '\\' || *s == '/') s++;
    u32 n = strlen(start);
    memcpy(to, start, n + 1);
    if (ce_wide_length(s) >= MAX_PATH || ce_to_utf8(to + n, CE_PATH_BYTES - n, s) == ~0u) { fail(ERROR_INVALID_NAME); return false; }
    u32 end = n;
    for (; to[end]; end++) if (to[end] == '\\') to[end] = '/';
    while (end > n && to[end - 1] == '/') to[--end] = 0;
    if (top) *top = end > n ? 0 : start == root ? 1 : 2;
    if (end == n && n > 3) to[n - 1] = 0;       /* "0:/PXA", but "0:/" */
    return true;
}
/* FatFs's name to CE's, for the program's own path: always with the volume. Programs take the folder
 * they are in from it by cutting the name off, and for one in \ nothing would be left. */
void ce_name_of(WCHAR *to, u32 cap, const char *path) {
    char full[CE_PATH_BYTES] = "0:";
    WCHAR wide[MAX_PATH];
    strncpy(full + (path[0] && path[1] == ':' ? 0 : 2), path, sizeof full - 3);
    const char *rest = full;
    u32 at = 0;
    to[at++] = '\\';
    for (u32 i = 0; i < VOLUMES; i++) if (!strncmp(full, volumes[i].path, 3)) {
        for (const WCHAR *v = volumes[i].name; *v; v++) to[at++] = *v;
        rest += 2;
    }
    ce_to_utf16(wide, MAX_PATH, rest);
    for (u32 i = 0; wide[i] && at + 1 < cap; i++) to[at++] = wide[i] == '/' ? '\\' : wide[i];
    to[at] = 0;
}

static u32 attributes(const FILINFO *fi) { u32 a = fi->fattrib & 0x37; return a ? a : ATTRIBUTE_NORMAL; }
/* What is there under this name? */
static bool look(const WCHAR *name, char path[CE_PATH_BYTES], FILINFO *fi) {
    int top;
    if (!name || !*name) { fail(ERROR_PATH_NOT_FOUND); return false; }
    if (!card_path(path, name, &top)) return false;
    if (!top) return done(f_stat(path, fi));
    *fi = (FILINFO){ .fattrib = ATTRIBUTE_DIRECTORY };
    FFDIR d;                                    /* no card, no \ */
    FRESULT r = f_opendir(&d, path);
    if (r == FR_OK) f_closedir(&d);
    return done(r);
}
bool ce_file_at(const WCHAR *name, char path[CE_PATH_BYTES]) { FILINFO fi; return look(name, path, &fi) && !(fi.fattrib & AM_DIR); }

/* ---- open files ---- */

/* FatFs lets nobody else open a file that is being written. In CE it is up to those who open it: a file
 * is open here once, and its handles have a position each. */
typedef struct open {
    struct open *next;
    FIL f;
    DWORD *map;                                 /* FatFs's: where the file's clusters are */
    uint8_t mode;                               /* FatFs's */
    uint16_t readers, writers, no_readers, no_writers;          /* handles; the last two want no other such ones */
    char path[];
} open_t;
typedef struct {
    open_t *o;
    uint64_t pos;
    u32 access, share;
    bool for_mapping;                           /* CreateFileForMapping(): goes with the mapping */
} file_t;
static open_t *opens;

enum { SHARE_READ = 1, SHARE_WRITE = 2 };
static file_t *file(u32 h) { return ce_handle_data(h, CE_FILE); }
static uint8_t mode_of(u32 access) { return (access & CE_WRITE_ACCESS ? FA_WRITE : FA_READ) | (access & CE_READ_ACCESS ? FA_READ : 0); }

static void open_away(open_t *o) {
    f_close(&o->f);
    if (o->map) plat_free(o->map);
    o->f.cltbl = o->map = NULL;
}
static void count(const file_t *f, int n) {
    open_t *o = f->o;
    *(f->access & CE_WRITE_ACCESS ? &o->writers : &o->readers) += n;
    if (!(f->share & SHARE_READ)) o->no_readers += n;
    if (!(f->share & SHARE_WRITE)) o->no_writers += n;
}
static void file_close(void *p) {
    file_t *f = p;
    open_t *o = f->o, **at = &opens;
    count(f, -1);
    if (o->readers + o->writers) f_sync(&o->f);
    else {
        while (*at != o) at = &(*at)->next;
        *at = o->next;
        open_away(o);
        plat_free(o);
    }
    plat_free(f);
}
/* noinline: these are not to stay on the stack while FatFs works */
static open_t *__attribute__((noinline)) opened(const char *path) {
    WCHAR a[MAX_PATH + 32], b[MAX_PATH + 32];
    open_t *o = opens;
    if (o) ce_to_utf16(a, sizeof a / sizeof *a, path);
    while (o && (ce_to_utf16(b, sizeof b / sizeof *b, o->path), ce_wide_compare(a, b, sizeof a / sizeof *a))) o = o->next;
    return o;
}
/* One more for a file that is open. Those who only read never mind each other. */
static FRESULT join(open_t *o, u32 access, u32 share, u32 how) {
    bool write = access & CE_WRITE_ACCESS || how == 2 || how == 5;
    if (how == 1) return FR_EXIST;
    if (write ? o->no_writers || (o->readers && !(share & SHARE_READ)) : o->writers && o->no_readers) return FR_LOCKED;
    if (o->writers && !(share & SHARE_WRITE)) return FR_LOCKED;
    uint8_t mode = o->mode | mode_of(access) | (write ? FA_WRITE : 0);
    FRESULT r = FR_OK;
    if (mode != o->mode) {
        open_away(o);
        r = f_open(&o->f, o->path, mode | FA_OPEN_EXISTING);
        if (r == FR_OK) o->mode = mode; else f_open(&o->f, o->path, o->mode | FA_OPEN_EXISTING);
    }
    if (r == FR_OK && (how == 2 || how == 5) && (r = f_lseek(&o->f, 0)) == FR_OK) r = f_truncate(&o->f);
    return r;
}

u32 ce_CreateFileW(u32 name, u32 access, u32 share, u32 security, u32 how, u32 flags, u32 template) {
    static const uint8_t modes[] = { 0, FA_CREATE_NEW, FA_CREATE_ALWAYS, FA_OPEN_EXISTING, FA_OPEN_ALWAYS, FA_OPEN_EXISTING };
    char path[CE_PATH_BYTES];
    FILINFO fi;
    const WCHAR *s = G(WCHAR, name);
    (void)security; (void)flags; (void)template;
    u32 n = name ? ce_wide_length(s) : 0;
    if (!how || how > 5) { fail(ERROR_INVALID_PARAMETER); return INVALID; }
    if (n && s[n - 1] == ':') { fail(ERROR_DEV_NOT_EXIST); return INVALID; }    /* COM1:, WAV1: */
    bool before = look(s, path, &fi);
    if (!before && ce_last_error != ERROR_FILE_NOT_FOUND) return INVALID;
    if (before && (fi.fattrib & AM_DIR)) { fail(ERROR_ACCESS_DENIED); return INVALID; }

    open_t *o = opened(path), *made = o ? NULL : plat_alloc(sizeof *o + strlen(path) + 1, 8);
    file_t *f = o || made ? plat_alloc(sizeof *f, 8) : NULL;
    if (!f) { if (made) plat_free(made); fail(ERROR_NOT_ENOUGH_MEMORY); return INVALID; }
    FRESULT r;
    if (o) r = join(o, access, share, how);
    else {
        o = made;
        memset(o, 0, sizeof *o);
        strcpy(o->path, path);
        o->mode = mode_of(access);
        r = f_open(&o->f, path, modes[how] | o->mode);
        if (r == FR_OK && how == 5 && f_truncate(&o->f) != FR_OK) { f_close(&o->f); r = FR_DENIED; }
    }
    if (r != FR_OK) {
        if (made) plat_free(made);
        plat_free(f);
        done(r);
        if (r == FR_EXIST) ce_last_error = ERROR_FILE_EXISTS;
        return INVALID;
    }
    if (made) { o->next = opens; opens = o; }
    *f = (file_t){ .o = o, .access = access, .share = share };
    count(f, 1);
    u32 h = ce_handle_new(CE_FILE, f, file_close);
    if (!h) { file_close(f); return INVALID; }
    ce_last_error = before && (how == 2 || how == 4) ? ERROR_ALREADY_EXISTS : 0;
    return h;
}

/* FatFs goes back in a file by following its chain of clusters from the start: a program that reads
 * here and there in a large one needs the map, made once. Nobody writes to the file meanwhile. */
static void make_map(open_t *o) {
    DWORD size = 64;
    for (int i = 0; i < 2; i++) {
        o->map = plat_alloc(size * sizeof(DWORD), 8);
        if (!o->map) return;
        o->map[0] = size;
        o->f.cltbl = o->map;
        if (f_lseek(&o->f, CREATE_LINKMAP) == FR_OK) return;
        size = o->map[0];
        o->f.cltbl = NULL;
        plat_free(o->map);
        o->map = NULL;
    }
}
static FRESULT go(file_t *f) {
    open_t *o = f->o;
    if (f_tell(&o->f) == f->pos) return FR_OK;
    if (!o->map && f->pos < f_tell(&o->f) && f_size(&o->f) >= CE_MAP_FROM && !(o->mode & FA_WRITE)) make_map(o);
    return f_lseek(&o->f, f->pos);
}
/* The file is shorter than where the program wants to go on: zeros */
static FRESULT lengthen(file_t *f) {
    static const uint8_t zeros[512];
    FRESULT r = f_lseek(&f->o->f, f_size(&f->o->f));
    while (r == FR_OK && f_tell(&f->o->f) < f->pos) {
        uint64_t left = f->pos - f_tell(&f->o->f);
        UINT n = left < sizeof zeros ? (UINT)left : sizeof zeros, k = 0;
        r = f_write(&f->o->f, zeros, n, &k);
        if (r == FR_OK && k < n) { fail(ERROR_DISK_FULL); return FR_INT_ERR; }
    }
    return r;
}

/* An exception in the middle of the card's work would leave that in pieces */
static bool memory(u32 a, u32 n, bool write) { return plat_readable((u32)(uintptr_t)G(void, a), n, write) || fail(ERROR_NOACCESS); }
u32 ce_ReadFile(u32 h, u32 to, u32 n, u32 got, u32 overlapped) {
    file_t *f = file(h);
    UINT k = 0;
    (void)overlapped;
    if (got) *G(u32, got) = 0;
    if (!f) return 0;
    if (!(f->access & CE_READ_ACCESS)) return fail(ERROR_ACCESS_DENIED);
    if (!n || f->pos >= f_size(&f->o->f)) return 1;                /* the end is not an error */
    if (!memory(to, f_size(&f->o->f) - f->pos < n ? (u32)(f_size(&f->o->f) - f->pos) : n, true)) return 0;
    FRESULT r = go(f);
    if (r == FR_OK) r = f_read(&f->o->f, G(void, to), n, &k);
    f->pos += k;
    if (got) *G(u32, got) = k;
    return done(r);
}
u32 ce_WriteFile(u32 h, u32 from, u32 n, u32 put, u32 overlapped) {
    file_t *f = file(h);
    UINT k = 0;
    (void)overlapped;
    if (put) *G(u32, put) = 0;
    if (!f) return 0;
    if (!(f->access & CE_WRITE_ACCESS)) return fail(ERROR_ACCESS_DENIED);
    if (!n) return 1;
    if (!memory(from, n, false)) return 0;
    FRESULT r = f->pos > f_size(&f->o->f) ? lengthen(f) : go(f);
    if (r == FR_OK) r = f_write(&f->o->f, G(const void, from), n, &k);
    f->pos += k;
    if (put) *G(u32, put) = k;
    return r == FR_OK && k < n ? fail(ERROR_DISK_FULL) : done(r);
}
u32 ce_SetFilePointer(u32 h, u32 low, u32 high, u32 from) {
    file_t *f = file(h);
    if (!f) return INVALID;
    int64_t to = high ? (int64_t)((uint64_t)*G(u32, high) << 32 | low) : (int32_t)low;
    if (from > 2) { fail(ERROR_INVALID_PARAMETER); return INVALID; }
    if (from) to += (int64_t)(from == 1 ? f->pos : f_size(&f->o->f));
    if (to < 0) { fail(ERROR_NEGATIVE_SEEK); return INVALID; }
    f->pos = (uint64_t)to;
    if (high) *G(u32, high) = (u32)(f->pos >> 32);
    ce_last_error = 0;
    return (u32)f->pos;
}
u32 ce_SetEndOfFile(u32 h) {
    file_t *f = file(h);
    if (!f) return 0;
    if (!(f->access & CE_WRITE_ACCESS)) return fail(ERROR_ACCESS_DENIED);
    if (f->pos > f_size(&f->o->f)) return done(lengthen(f));
    FRESULT r = go(f);
    return done(r == FR_OK ? f_truncate(&f->o->f) : r);
}
u32 ce_GetFileSize(u32 h, u32 high) {
    file_t *f = file(h);
    if (!f) return INVALID;
    if (high) *G(u32, high) = (u32)(f_size(&f->o->f) >> 32);
    ce_last_error = 0;
    return (u32)f_size(&f->o->f);
}
u32 ce_FlushFileBuffers(u32 h) { file_t *f = file(h); return f ? done(f_sync(&f->o->f)) : 0; }

/* ---- for map.c ---- */

u32 ce_CreateFileForMappingW(u32 name, u32 access, u32 share, u32 security, u32 how, u32 flags, u32 template) {
    u32 h = ce_CreateFileW(name, access, share, security, how, flags, template), error = ce_last_error;
    if (h != (u32)INVALID) file(h)->for_mapping = true;
    ce_last_error = error;
    return h;
}
u32 ce_file_share(u32 h, bool write, u32 *size, bool *for_mapping) {
    file_t *f = file(h);
    if (!f) return 0;
    *for_mapping = f->for_mapping;
    *size = (u32)f_size(&f->o->f);
    if (!(f->access & CE_READ_ACCESS) || (write && !(f->access & CE_WRITE_ACCESS))) return fail(ERROR_ACCESS_DENIED);
    file_t *again = plat_alloc(sizeof *again, 8);
    if (!again) return fail(ERROR_NOT_ENOUGH_MEMORY);
    *again = (file_t){ .o = f->o, .access = write ? f->access : (u32)CE_READ_ACCESS, .share = SHARE_READ | SHARE_WRITE };
    count(again, 1);
    u32 new = ce_handle_new(CE_FILE, again, file_close);
    if (!new) file_close(again);
    return new;
}
bool ce_file_move(u32 h, u32 from, void *p, u32 n, bool write) {
    file_t *f = file(h);
    UINT k = 0;
    if (!f) return false;
    uint64_t pos = f->pos;
    f->pos = from;
    FRESULT r = from <= f_size(&f->o->f) ? go(f) : write ? lengthen(f) : FR_OK;
    if (r == FR_OK && (write || from <= f_size(&f->o->f))) r = write ? f_write(&f->o->f, p, n, &k) : f_read(&f->o->f, p, n, &k);
    f->pos = pos;
    if (r == FR_OK && k < n && !write) memset((char *)p + k, 0, n - k);         /* it has become shorter */
    return r == FR_OK && k < n && write ? fail(ERROR_DISK_FULL) : done(r);
}
bool ce_file_grow(u32 h, u32 size) {
    file_t *f = file(h);
    if (!f) return false;
    uint64_t pos = f->pos;
    f->pos = size;
    FRESULT r = lengthen(f);
    f->pos = pos;
    return r == FR_INT_ERR && ce_last_error == ERROR_DISK_FULL ? false : done(r);
}

/* A file has one time on the card, that of its last change. */
static void times(u32 to, const FILINFO *fi, u32 n) {
    uint64_t t = ce_from_fat((u32)fi->fdate << 16 | fi->ftime);
    for (u32 *p = G(u32, to); n; n--) { *p++ = (u32)t; *p++ = (u32)(t >> 32); }
}
u32 ce_GetFileTime(u32 h, u32 made, u32 used, u32 written) {
    file_t *f = file(h);
    FILINFO fi;
    if (!f || !done(f_stat(f->o->path, &fi))) return 0;
    if (made) times(made, &fi, 1);
    if (used) times(used, &fi, 1);
    if (written) times(written, &fi, 1);
    return 1;
}
u32 ce_SetFileTime(u32 h, u32 made, u32 used, u32 written) {
    file_t *f = file(h);
    FILINFO fi;
    (void)made; (void)used;
    if (!f) return 0;
    if (!(f->access & CE_WRITE_ACCESS)) return fail(ERROR_ACCESS_DENIED);
    if (!written) return 1;
    u32 t = ce_to_fat((uint64_t)G(u32, written)[1] << 32 | G(u32, written)[0]);
    fi.fdate = (WORD)(t >> 16);
    fi.ftime = (WORD)t;
    return done(f_sync(&f->o->f)) && done(f_utime(f->o->path, &fi));  /* f_sync() writes the time of now */
}
enum { KEPT = AM_RDO | AM_HID | AM_SYS | AM_ARC };
u32 ce_SetFileAttributesW(u32 name, u32 a) {
    char path[CE_PATH_BYTES];
    FILINFO fi;
    return look(G(WCHAR, name), path, &fi) && (fi.fattrib & ATTRIBUTE_DIRECTORY && !fi.fdate ? fail(ERROR_ACCESS_DENIED) : done(f_chmod(path, (BYTE)(a & KEPT), KEPT)));
}

u32 ce_GetFileInformationByHandle(u32 h, u32 to) {
    file_t *f = file(h);
    FILINFO fi;
    u32 *p = G(u32, to);
    if (!f || !done(f_stat(f->o->path, &fi))) return 0;
    memset(p, 0, 14 * sizeof *p);
    p[0] = attributes(&fi);
    times((u32)(uintptr_t)(p + 1), &fi, 3);
    p[8] = (u32)(f_size(&f->o->f) >> 32);
    p[9] = (u32)f_size(&f->o->f);
    p[10] = 1;                                  /* links */
    return 1;
}

/* ---- by name ---- */

u32 ce_GetFileAttributesW(u32 name) {
    char path[CE_PATH_BYTES];
    FILINFO fi;
    return look(G(WCHAR, name), path, &fi) ? attributes(&fi) : (u32)INVALID;
}
u32 ce_GetFileAttributesExW(u32 name, u32 level, u32 to) {
    char path[CE_PATH_BYTES];
    FILINFO fi;
    u32 *p = G(u32, to);
    (void)level;
    if (!look(G(WCHAR, name), path, &fi)) return 0;
    p[0] = attributes(&fi);
    times((u32)(uintptr_t)(p + 1), &fi, 3);
    p[7] = (u32)(fi.fsize >> 32);
    p[8] = (u32)fi.fsize;
    return 1;
}
u32 ce_DeleteFileW(u32 name) {
    char path[CE_PATH_BYTES];
    FILINFO fi;
    if (!look(G(WCHAR, name), path, &fi)) return 0;
    return fi.fattrib & AM_DIR ? fail(ERROR_ACCESS_DENIED) : done(f_unlink(path));
}
u32 ce_CreateDirectoryW(u32 name, u32 security) {
    char path[CE_PATH_BYTES];
    int top;
    (void)security;
    if (!name || !card_path(path, G(WCHAR, name), &top)) return 0;
    return top ? fail(ERROR_ALREADY_EXISTS) : done(f_mkdir(path));
}
u32 ce_RemoveDirectoryW(u32 name) {
    char path[CE_PATH_BYTES];
    FILINFO fi;
    int top;
    if (!look(G(WCHAR, name), path, &fi)) return 0;
    if (!(fi.fattrib & AM_DIR) || !card_path(path, G(WCHAR, name), &top) || top) return fail(ERROR_ACCESS_DENIED);
    FRESULT r = f_unlink(path);
    return r == FR_DENIED && !(fi.fattrib & AM_RDO) ? fail(ERROR_DIR_NOT_EMPTY) : done(r);
}
u32 ce_MoveFileW(u32 from, u32 to) {
    char old[CE_PATH_BYTES], new[CE_PATH_BYTES];
    FILINFO fi;
    int top;
    if (!look(G(WCHAR, from), old, &fi) || !to || !card_path(new, G(WCHAR, to), &top)) return 0;
    if (old[0] != new[0]) return fail(ERROR_NOT_SAME_DEVICE);
    return done(f_rename(old, new));
}
u32 ce_CopyFileW(u32 from, u32 to, u32 only_new) {
    enum { PART = 32768 };
    u32 in = ce_CreateFileW(from, CE_READ_ACCESS, 1, 0, 3, 0, 0), out = INVALID, buffer = 0, got = 1, put, error = 0;
    if (in == (u32)INVALID) return 0;
    out = ce_CreateFileW(to, CE_WRITE_ACCESS, 0, 0, only_new ? 1 : 2, 0, 0);
    if (out == (u32)INVALID) error = ce_last_error;
    else if (!(buffer = (u32)(uintptr_t)plat_alloc(PART, 8))) error = ERROR_NOT_ENOUGH_MEMORY;
    while (!error && got) if (!ce_ReadFile(in, buffer, PART, (u32)(uintptr_t)&got, 0) || !ce_WriteFile(out, buffer, got, (u32)(uintptr_t)&put, 0)) error = ce_last_error;
    if (buffer) plat_free((void *)(uintptr_t)buffer);
    ce_CloseHandle(in);
    if (out != (u32)INVALID) {
        ce_CloseHandle(out);
        if (error) ce_DeleteFileW(to);
        else {                                  /* a copy is as old as the file, and as hidden */
            char path[CE_PATH_BYTES];
            FILINFO fi;
            if (look(G(WCHAR, from), path, &fi) && card_path(path, G(WCHAR, to), NULL)) { f_utime(path, &fi); f_chmod(path, fi.fattrib & KEPT, KEPT); }
        }
    }
    return error ? fail(error) : 1;
}
u32 ce_GetDiskFreeSpaceExW(u32 name, u32 mine, u32 all, u32 left) {
    char path[CE_PATH_BYTES];
    FATFS *fs;
    DWORD n;
    if (!card_path(path, name ? G(WCHAR, name) : u"", NULL)) return 0;
    FRESULT r = f_getfree(path, &n, &fs);
    if (r != FR_OK) return done(r);
    uint64_t cluster = fs->csize * 512u, v[2] = { n * cluster, (fs->n_fatent - 2) * cluster };
    if (mine) memcpy(G(void, mine), &v[0], 8);
    if (all) memcpy(G(void, all), &v[1], 8);
    if (left) memcpy(G(void, left), &v[0], 8);
    return 1;
}
u32 ce_GetStoreInformation(u32 to) {            /* 32 bits: with a card of today, as much as they can say */
    uint64_t all, left;
    if (!ce_GetDiskFreeSpaceExW(0, 0, (u32)(uintptr_t)&all, (u32)(uintptr_t)&left)) return 0;
    G(u32, to)[0] = all >> 31 ? 0x7fffffff : (u32)all;
    G(u32, to)[1] = left >> 31 ? 0x7fffffff : (u32)left;
    return 1;
}

/* ---- the system's folders ---- */

static u32 folder(const WCHAR *name, u32 to, u32 cap) {
    u32 n = ce_wide_length(name);
    ce_CreateDirectoryW((u32)(uintptr_t)name, 0);               /* a program expects it to be there */
    ce_last_error = 0;
    if (n >= cap) return n + 1;
    memcpy(G(void, to), name, (n + 1) * sizeof *name);
    return n;
}
u32 ce_GetTempPathW(u32 cap, u32 to) { return folder(u"\\Temp\\", to, cap); }
u32 ce_SHGetSpecialFolderPath(u32 window, u32 to, u32 what, u32 make) {
    static const struct { uint8_t what; const WCHAR *name; } names[] = {
        { 0x02, u"\\Windows\\Programs" }, { 0x05, u"\\My Documents" }, { 0x06, u"\\Windows\\Favorites" }, { 0x07, u"\\Windows\\StartUp" },
        { 0x10, u"\\Windows\\Desktop" }, { 0x14, u"\\Windows\\Fonts" }, { 0x1a, u"\\Application Data" }, { 0x24, u"\\Windows" }, { 0x26, u"\\Program Files" } };
    (void)window; (void)make;
    for (u32 i = 0; i < sizeof names / sizeof *names; i++) if (names[i].what == (what & 0xff)) {
        if (names[i].name[8] == '\\') ce_CreateDirectoryW((u32)(uintptr_t)u"\\Windows", 0);
        return folder(names[i].name, to, MAX_PATH) != 0;
    }
    return fail(ERROR_INVALID_PARAMETER);
}
u32 ce_GetTempFileNameW(u32 dir, u32 prefix, u32 number, u32 to) {
    WCHAR *out = G(WCHAR, to);
    const WCHAR *s = G(WCHAR, dir), *p = G(WCHAR, prefix);
    u32 n = 0, unique = number ? number : plat_ticks();
    for (; s[n] && n < MAX_PATH - 14; n++) out[n] = s[n];
    if (n && out[n - 1] != '\\') out[n++] = '\\';
    for (u32 i = 0; i < 3 && p[i]; i++) out[n++] = p[i];
    for (;; unique++) {
        unique &= 0xffff;
        if (!unique) continue;
        u32 e = n;
        for (int shift = 12; shift >= 0; shift -= 4) out[e++] = (WCHAR)"0123456789ABCDEF"[unique >> shift & 15];
        memcpy(out + e, u".TMP", 10);
        if (number) return unique;
        u32 h = ce_CreateFileW(to, CE_WRITE_ACCESS, 0, 0, 1, 0, 0);
        if (h != (u32)INVALID) { ce_CloseHandle(h); return unique; }
        if (ce_last_error != ERROR_FILE_EXISTS) return 0;
    }
}

/* ---- finding ---- */

typedef struct {
    FFDIR d;
    u32 volume;                                 /* the next to show, after \'s own files */
    u32 seen;                                   /* names read from d */
    char *path;                                 /* behind the pattern */
    WCHAR pattern[];
} find_t;

bool ce_name_fits(const WCHAR *p, const WCHAR *s) {
    const WCHAR *star = NULL, *back = NULL;
    while (*s) {
        if (*p == '*') { star = ++p; back = s; }
        else if (*p == '?' || (*p && !ce_wide_compare(p, s, 1))) p++, s++;
        else if (star) { p = star; s = ++back; }
        else return false;
    }
    while (*p == '*') p++;
    return !*p;
}
static void found(u32 to, const FILINFO *fi, const WCHAR *name) {   /* CE's WIN32_FIND_DATAW */
    u32 *p = G(u32, to);
    p[0] = attributes(fi);
    times((u32)(uintptr_t)(p + 1), fi, 3);
    p[7] = (u32)(fi->fsize >> 32);
    p[8] = (u32)fi->fsize;
    p[9] = 0;                                   /* the object's number */
    memcpy(p + 10, name, (ce_wide_length(name) + 1) * sizeof *name);
}
static u32 find_next(find_t *f, u32 to) {
    FILINFO fi;
    WCHAR name[MAX_PATH];
    for (;;) {
        FRESULT r = f_readdir(&f->d, &fi);
        if (r != FR_OK) return done(r);
        if (!fi.fname[0]) break;
        f->seen++;
        ce_to_utf16(name, MAX_PATH, fi.fname);
        if (ce_name_fits(f->pattern, name)) { found(to, &fi, name); return 1; }
    }
    while (f->volume < VOLUMES) {
        u32 i = f->volume++;
        if (!ce_name_fits(f->pattern, volumes[i].name) || !there(i)) continue;
        fi = (FILINFO){ .fattrib = ATTRIBUTE_DIRECTORY };
        found(to, &fi, volumes[i].name);
        *G(u32, to) = ATTRIBUTE_DIRECTORY | ATTRIBUTE_TEMPORARY;
        return 1;
    }
    return fail(ERROR_NO_MORE_FILES);
}
static void find_close(void *p) { f_closedir(&((find_t *)p)->d); plat_free(p); }

u32 ce_FindFirstFileW(u32 name, u32 to) {
    char path[CE_PATH_BYTES];
    WCHAR dir[MAX_PATH];
    const WCHAR *s = G(WCHAR, name);
    int top;
    u32 n = name ? ce_wide_length(s) : 0, cut = n;
    while (cut && s[cut - 1] != '\\' && s[cut - 1] != '/') cut--;
    if (cut == n || n >= MAX_PATH) { fail(cut == n ? ERROR_FILE_NOT_FOUND : ERROR_INVALID_NAME); return INVALID; }
    memcpy(dir, s, cut * sizeof *s);
    dir[cut] = 0;
    if (!card_path(path, dir, &top)) return INVALID;
    find_t *f = plat_alloc(sizeof *f + (n - cut + 1) * sizeof *s + strlen(path) + 1, 8);
    if (!f) { fail(ERROR_NOT_ENOUGH_MEMORY); return INVALID; }
    f->path = strcpy((char *)(f->pattern + (n - cut + 1)), path);
    f->seen = 0;
    memcpy(f->pattern, s + cut, (n - cut + 1) * sizeof *s);
    if (!ce_wide_compare(f->pattern, u"*.*", 4)) f->pattern[1] = 0;
    f->volume = top == 1 ? 0 : VOLUMES;
    FRESULT r = f_opendir(&f->d, path);
    if (r != FR_OK) { plat_free(f); done(r); return INVALID; }
    if (!find_next(f, to)) {
        if (ce_last_error == ERROR_NO_MORE_FILES) ce_last_error = ERROR_FILE_NOT_FOUND;
        find_close(f);
        return INVALID;
    }
    u32 h = ce_handle_new(CE_FIND, f, find_close);
    if (!h) { find_close(f); return INVALID; }
    return h;
}
u32 ce_FindNextFileW(u32 h, u32 to) { find_t *f = ce_handle_data(h, CE_FIND); return f ? find_next(f, to) : 0; }
u32 ce_FindClose(u32 h) { return ce_handle_data(h, CE_FIND) ? ce_CloseHandle(h) : 0; }

/* ---- without the card for a while ---- */

static void find_away(void *p) { f_closedir(&((find_t *)p)->d); }
static void find_back(void *p) {
    find_t *f = p;
    FILINFO fi;
    if (f_opendir(&f->d, f->path) == FR_OK) for (u32 i = 0; i < f->seen; i++) f_readdir(&f->d, &fi);
}
void ce_files_away(void) {
    for (open_t *o = opens; o; o = o->next) open_away(o);
    ce_handles_each(CE_FIND, find_away);
}
void ce_files_back(void) {
    for (open_t *o = opens; o; o = o->next) f_open(&o->f, o->path, o->mode | FA_OPEN_EXISTING);
    ce_handles_each(CE_FIND, find_back);
}
