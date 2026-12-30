/*
 * pico-pxa: files as memory, and memory with a name.
 * SPDX-License-Identifier: MIT
 *
 * There are no page tables here, so nothing can be fetched when the program first touches it: a view
 * is a block of the heap, read when it is made. What the program has changed goes back to the file
 * page by page, with FlushViewOfFile(), when the last view of the block is gone, and when the program
 * ends, however it does. A page that has changed is found by its checksum, so one that was only read
 * is not written, and neither is what another view has written meanwhile.
 *
 * Views of one mapping are the same memory if one block has them all: the first one that is as large
 * as the later ones, or the whole of a small file and of memory without a file. Two of a large
 * file that only overlap are two blocks; each one begins with what the other has written.
 */
#include <string.h>

#include "api.h"

typedef uint32_t u32;

enum { PAGE = 4096, SMALL = 1 << 16, MOST = 1 << 28 };
enum { PAGE_READONLY = 2, PAGE_READWRITE = 4, PAGE_EXECUTE_READ = 0x20, PAGE_EXECUTE_READWRITE = 0x40 };
enum { FILE_MAP_WRITE = 2 };
enum { ERROR_ACCESS_DENIED = 5, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_INVALID_PARAMETER = 87, ERROR_ALREADY_EXISTS = 183, ERROR_INVALID_ADDRESS = 487,
       ERROR_FILE_INVALID = 1006 };

typedef struct {
    u32 file, theirs;                           /* a handle of its own, 0: no file; the program's, to be closed too, or 0 */
    u32 size, refs;                             /* the views, and 1 for the handle */
    bool write;
} mapping_t;
typedef struct block {
    struct block *next;
    mapping_t *of;
    uint8_t *at;                                /* whole pages: zeros behind the end */
    u32 from, n, views;                         /* bytes of the file */
    bool write;                                 /* one of the views may */
    uint64_t sums[];                            /* of the pages, if the mapping is to be written */
} block_t;
static block_t *blocks;

static u32 fail(u32 error) { ce_last_error = error; return 0; }

/* A change of one word is always found: each step can be undone */
static uint64_t sum(const uint8_t *page) {
    const u32 *p = (const u32 *)(const void *)page;
    uint64_t h = 0;
    for (u32 i = 0; i < PAGE / 4; i++) { h = (h ^ p[i]) * 0x9e3779b97f4a7c15ull; h ^= h >> 32; }
    return h;
}

/* What has changed in these bytes of the file goes into it */
static bool write_back(block_t *b, u32 from, u32 n) {
    if (!b->write || !b->of->file || from >= b->from + b->n || from + n <= b->from) return true;
    u32 first = from > b->from ? (from - b->from) / PAGE : 0, end = from + n - b->from;
    if (end > b->n) end = b->n;
    for (u32 i = first; i * PAGE < end; i++) {
        u32 k = i;
        for (uint64_t s; k * PAGE < end && (s = sum(b->at + k * PAGE)) != b->sums[k]; k++) b->sums[k] = s;
        if (k == i) continue;                   /* page k is as it was */
        u32 at = i * PAGE, to = k * PAGE < b->n ? k * PAGE : b->n;
        if (!ce_file_move(b->of->file, b->from + at, b->at + at, to - at, true)) {
            for (; i < k; i++) b->sums[i] = ~b->sums[i];        /* once more the next time */
            return false;
        }
        i = k;
    }
    return true;
}

static void gone(mapping_t *m) {
    u32 error = ce_last_error;
    for (block_t **p = &blocks, *b; (b = *p);) {
        if (b->of != m) { p = &b->next; continue; }
        *p = b->next;
        plat_free(b->at);
        plat_free(b);
    }
    if (m->file) ce_CloseHandle(m->file);
    if (m->theirs) ce_CloseHandle(m->theirs);
    plat_free(m);
    ce_last_error = error;
}
static void let_go(mapping_t *m, u32 n) { if (!(m->refs -= n)) gone(m); }
static void closed(void *m) { let_go(m, 1); }

u32 ce_CreateFileMappingW(u32 h, u32 security, u32 protect, u32 high, u32 low, u32 name) {
    enum { NO_FILE = -1 };
    bool with_file = h != (u32)NO_FILE, theirs = false, old, write = protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE);
    u32 size = 0, file = 0;
    (void)security;
    if (with_file && !(file = ce_file_share(h, write, &size, &theirs))) { if (theirs) { u32 e = ce_last_error; ce_CloseHandle(h); ce_last_error = e; } return 0; }
    mapping_t *m = plat_alloc(sizeof *m, 8);
    if (!m) { if (file) ce_CloseHandle(file); if (theirs) ce_CloseHandle(h); return fail(ERROR_NOT_ENOUGH_MEMORY); }
    *m = (mapping_t){ file, theirs ? h : 0, low ? low : size, 1, write };
    if (!(protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE)) || (!with_file && !low && !high)) fail(ERROR_INVALID_PARAMETER);
    else if (high) fail(ERROR_NOT_ENOUGH_MEMORY);
    else if (!m->size) fail(ERROR_FILE_INVALID);                /* an empty file, and no size given */
    else if (with_file && !write && low > size) fail(ERROR_NOT_ENOUGH_MEMORY);
    else {
        u32 made = ce_handle_named(CE_MAPPING, name, m, closed, &old);
        if (made && old) { gone(m); return made; }              /* with its own size */
        if (made && with_file && low > size && !ce_file_grow(file, low)) { u32 e = ce_last_error; ce_CloseHandle(made); return fail(e); }
        if (made) return made;
    }
    gone(m);
    return 0;
}

static block_t *make(mapping_t *m, u32 from, u32 n) {
    u32 pages = (n + PAGE - 1) / PAGE;
    if (n > MOST) { fail(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    block_t *b = plat_alloc(sizeof *b + (m->file && m->write ? pages * sizeof *b->sums : 0), 8);
    uint8_t *at = b ? plat_alloc(pages * PAGE, PAGE) : NULL;
    if (!at) { if (b) plat_free(b); fail(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    *b = (block_t){ blocks, m, at, from, n, 0, false };
    if (!m->file) ce_fill(at, 0, pages * PAGE);
    else {
        for (block_t *o = blocks; o; o = o->next) if (o->of == m) write_back(o, from, n);
        ce_fill(at + (pages - 1) * PAGE, 0, PAGE);
        if (!ce_file_move(m->file, from, at, n, false)) { plat_free(at); plat_free(b); return NULL; }
        if (m->write) for (u32 i = 0; i < pages; i++) b->sums[i] = sum(at + i * PAGE);
    }
    return blocks = b;
}
u32 ce_MapViewOfFile(u32 h, u32 access, u32 high, u32 from, u32 n) {
    mapping_t *m = ce_handle_data(h, CE_MAPPING);
    if (!m) return 0;
    if (access & FILE_MAP_WRITE && !m->write) return fail(ERROR_ACCESS_DENIED);
    if (high || from >= m->size || n > m->size - from) return fail(ERROR_INVALID_PARAMETER);
    if (!n) n = m->size - from;
    block_t *b = blocks;
    while (b && (b->of != m || from < b->from || from - b->from >= b->n || n > b->n - (from - b->from))) b = b->next;
    if (!b && (!m->file || m->size <= SMALL)) b = make(m, 0, m->size);
    if (!b && m->size > SMALL) b = make(m, from & ~(PAGE - 1u), n + (from & (PAGE - 1)));
    if (!b) return 0;
    if (access & FILE_MAP_WRITE) b->write = true;
    b->views++;
    m->refs++;
    return (u32)(uintptr_t)b->at + (from - b->from);
}

static block_t *with(u32 p) {
    const uint8_t *at = G(const uint8_t, p);
    for (block_t *b = blocks; b; b = b->next) if (b->views && (u32)(at - b->at) < b->n) return b;
    fail(ERROR_INVALID_ADDRESS);
    return NULL;
}
u32 ce_FlushViewOfFile(u32 p, u32 n) {
    block_t *b = with(p);
    if (!b) return 0;
    u32 from = (u32)(G(const uint8_t, p) - b->at);
    if (!n || n > b->n - from) n = b->n - from;
    return write_back(b, b->from + from, n) && (!b->write || !b->of->file || ce_FlushFileBuffers(b->of->file));
}
u32 ce_UnmapViewOfFile(u32 p) {
    block_t *b = with(p);
    if (!b) return 0;
    mapping_t *m = b->of;
    bool done = true;
    if (!--b->views && m->file) {   /* what has no file stays as long as the mapping does */
        done = write_back(b, b->from, b->n);
        block_t **at = &blocks;
        while (*at != b) at = &(*at)->next;
        *at = b->next;
        plat_free(b->at);
        plat_free(b);
    }
    let_go(m, 1);
    return done;
}

/* The program has ended: before its files are closed */
void ce_maps_end(void) {
    for (block_t *b = blocks; b; b = b->next) write_back(b, b->from, b->n);
    blocks = NULL;                              /* the heap goes as a whole */
}
