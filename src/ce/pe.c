/*
 * pico-pxa: the loader for Windows CE's PE files (ARM).
 * SPDX-License-Identifier: MIT
 *
 * The image is one block of memory with the sections at their RVAs. A DLL (or an EXE that kept
 * its relocations) is relocated to where it is: guest address = host address. An EXE linked
 * without them, as is usual on CE, stays at 0x00010000 for the program: xlat_set_low().
 *
 * The leading sections of a large fixed EXE, if they are read-only, go into flash (docs, section 7).
 *
 * What cannot change once the program runs is told to the translator: sections that are read-only
 * or code, and the import tables, which Microsoft's linker puts at the start of .data.
 */
#include "pe.h"

#include <stddef.h>
#include <string.h>

#include "xlat.h"

typedef struct { uint32_t rva, size; } dir_t;
typedef struct {
    char name[8];
    uint32_t vsize, rva, raw, off, relocs, lines;
    uint16_t n_relocs, n_lines;
    uint32_t flags;
} section_t;
#define SEC_CODE    0x00000020u
#define SEC_DISCARD 0x02000000u
#define SEC_WRITE   0x80000000u
#define MAX_SECTIONS 24
#ifndef CE_ROM_LEAST
#define CE_ROM_LEAST (1024 * 1024)  /* bytes: less is not worth the flash's wear */
#endif

static inline bool inside(const ce_module_t *m, uint32_t rva, uint32_t n) { return rva <= m->size && n <= m->size - rva; }
static inline void *at(const ce_module_t *m, uint32_t rva) { return (void *)(uintptr_t)(m->host + rva); }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | (uint32_t)rd16(p + 2) << 16; }

/* A string in the image: NULL if it runs out of it */
static const char *text(const ce_module_t *m, uint32_t rva) {
    if (!inside(m, rva, 1)) return NULL;
    const char *s = at(m, rva);
    return memchr(s, 0, m->size - rva) ? s : NULL;
}

/* The image's bytes [rva, rva + n), as the file has them */
static bool read_image(const ce_loader_t *l, const section_t *s, uint32_t n_sec, uint32_t rva, uint32_t n, uint8_t *to) {
    memset(to, 0, n);
    for (; n_sec--; s++) {
        uint32_t end = s->rva + (s->vsize && s->vsize < s->raw ? s->vsize : s->raw), lo = s->rva > rva ? s->rva : rva;
        if (end > rva + n) end = rva + n;
        if (!(s->flags & SEC_DISCARD) && lo < end && !l->read(l->file, s->off + lo - s->rva, to + lo - rva, end - lo)) return false;
    }
    return true;
}

/* The first m->rom bytes to their place in flash. It is mostly there already, from the last time. */
static ce_error_t to_flash(const ce_loader_t *l, const ce_module_t *m, const section_t *sec, uint32_t n_sec) {
    for (uint32_t rva = 0; rva < m->rom; rva += CE_ROM_BLOCK) {
        if (!read_image(l, sec, n_sec, rva, CE_ROM_BLOCK, l->block)) return CE_READ;
        if (memcmp(at(m, rva), l->block, CE_ROM_BLOCK) && !l->rom_write(m->host + rva, l->block)) return CE_FLASH;
    }
    return CE_OK;
}

/* The relocations are read from the file a piece at a time and never kept. */
static ce_error_t relocate(const ce_loader_t *l, ce_module_t *m, uint32_t off, uint32_t bytes, uint32_t delta) {
    uint8_t head[8], buf[128];
    while (bytes >= 8) {
        if (!l->read(l->file, off, head, 8)) return CE_READ;
        uint32_t page = rd32(head), size = rd32(head + 4);
        if (size == 0) break;
        if (size < 8 || size > bytes) return CE_BAD;
        for (uint32_t done = 8; done < size;) {
            uint32_t n = size - done < sizeof buf ? size - done : sizeof buf;
            if (!l->read(l->file, off + done, buf, n)) return CE_READ;
            for (uint32_t i = 0; i + 1 < n; i += 2) {
                uint32_t e = rd16(buf + i), rva = page + (e & 0xfff), type = e >> 12;
                if (type == 0) continue;
                if (type != 3 || !inside(m, rva, 4)) return CE_BAD;     /* HIGHLOW is all that ARM CE files have */
                uint32_t v;
                memcpy(&v, at(m, rva), 4);
                v += delta;
                memcpy(at(m, rva), &v, 4);
            }
            done += n;
        }
        off += size;
        bytes -= size;
    }
    return CE_OK;
}

typedef struct { uint32_t names, time, forwarder, dll, addresses; } import_t;
static bool import_of(const ce_module_t *m, uint32_t i, import_t *d) {          /* number i; dll 0: the end */
    if (!m->imports || !inside(m, m->imports + i * sizeof *d, sizeof *d)) return false;
    memcpy(d, at(m, m->imports + i * sizeof *d), sizeof *d);
    return true;
}
const char *ce_needs(const ce_module_t *m, uint32_t i) {
    import_t d;
    return import_of(m, i, &d) && d.dll ? text(m, d.dll) : NULL;
}

ce_error_t ce_bind_imports(ce_module_t *m, ce_import_t import) {
    import_t d;
    for (uint32_t i = 0; m->imports; i++) {
        if (!import_of(m, i, &d)) return CE_BAD;
        if (!d.dll) break;
        const char *dll = text(m, d.dll);
        uint32_t from = d.names ? d.names : d.addresses, to = d.addresses, n = 0;
        if (!dll || (from | to) & 3) return CE_BAD;
        for (;; n++) {
            if (!inside(m, from + n * 4, 4) || !inside(m, to + n * 4, 4) || to < m->rom) return CE_BAD;
            uint32_t v = *(uint32_t *)at(m, from + n * 4);
            if (!v) break;
            const char *name = NULL;
            if (!(v >> 31) && !(name = text(m, v + 2))) return CE_BAD;
            *(uint32_t *)at(m, to + n * 4) = import(m, dll, name ? 0 : v & 0xffff, name);
        }
        if (n) xlat_add_const(m->host + to, m->host + to + n * 4);
    }
    return CE_OK;
}

ce_error_t ce_load(const ce_loader_t *l, ce_module_t *m) {
    uint8_t h[0x60 + 16 * 8];
    section_t sec[MAX_SECTIONS];
    memset(m, 0, sizeof *m);
    if (!l->read(l->file, 0, h, 0x40)) return CE_READ;
    if (h[0] != 'M' || h[1] != 'Z') return CE_NOT_PE;
    uint32_t pe = rd32(h + 0x3c);
    if (!l->read(l->file, pe, h, 24)) return CE_READ;
    if (rd32(h) != 0x4550) return CE_NOT_PE;
    uint32_t machine = rd16(h + 4), n_sec = rd16(h + 6), opt = rd16(h + 20), flags = rd16(h + 22);
    if (l->kind != CE_DATA && machine != 0x1c0 && machine != 0x1c2) return CE_NOT_ARM;        /* 0x1c4 is Thumb-2: Windows RT */
    if (opt < 0x60 || n_sec == 0 || n_sec > MAX_SECTIONS) return CE_BAD;
    memset(h, 0, sizeof h);
    if (!l->read(l->file, pe + 24, h, opt < sizeof h ? opt : sizeof h)) return CE_READ;
    if (rd16(h) != 0x10b) return CE_BAD;
    if (!l->read(l->file, pe + 24 + opt, sec, n_sec * sizeof *sec)) return CE_READ;
    uint32_t entry = rd32(h + 16), linked = rd32(h + 28), n_dir = rd32(h + 92);
    dir_t dir[16] = { { 0, 0 } };
    for (uint32_t i = 0; i < 16 && i < n_dir; i++) dir[i] = (dir_t){ rd32(h + 96 + i * 8), rd32(h + 100 + i * 8) };
    m->stack = rd32(h + 72);
    m->dll = flags >> 13 & 1;

    dir_t reloc = dir[5];
    uint32_t reloc_off = 0;
    for (uint32_t i = 0; i < n_sec; i++) {
        section_t *s = &sec[i];
        if (s->rva & 3 || s->rva > 0x02000000 || s->vsize > 0x02000000 || s->raw > 0x02000000) return CE_BAD;   /* CE's 32 MB */
        if (reloc.rva - s->rva < s->raw && reloc.size) {
            reloc_off = s->off + reloc.rva - s->rva;
            if (reloc.size > s->raw - (reloc.rva - s->rva)) return CE_BAD;
        }
        uint32_t end = s->rva + (s->vsize ? s->vsize : s->raw);
        if (!(s->flags & SEC_DISCARD) && end > m->size) m->size = end;
    }
    bool stripped = flags & 1, can_move = l->kind == CE_DATA || (reloc_off && !stripped);
    if (l->kind == CE_LIBRARY && !reloc_off) can_move = !stripped || !entry;    /* nothing to relocate, as in one with resources only */
    m->fixed = !can_move;
    if (m->fixed && (l->kind == CE_LIBRARY || linked & 0xffff || linked + m->size > 0x02000000)) return CE_BAD;
    if (!m->size || entry >= m->size) return CE_BAD;

    ce_error_t e = CE_OK;
    if (m->fixed && l->block && dir[12].size) {       /* what the loader writes, the import table, is not for flash */
        m->rom = dir[12].rva < m->size ? dir[12].rva : m->size;
        for (uint32_t i = 0; i < n_sec; i++) if (sec[i].flags & SEC_WRITE && sec[i].rva < m->rom) m->rom = sec[i].rva;
        m->rom &= ~(CE_ROM_BLOCK - 1u);
        if (m->rom >= CE_ROM_LEAST && (m->host = l->rom(&m->rom, m->size))) {
            e = to_flash(l, m, sec, n_sec);
            if (e == CE_FLASH) { m->rom = 0; m->host = l->rom(&m->rom, m->size); e = CE_OK; }
        }
        if (!m->host) m->rom = 0;
    }
    if (!m->host) m->host = (uint32_t)(uintptr_t)l->alloc(m->size, m->fixed ? 0x10000 : 32);
    if (!m->host) return CE_MEMORY;
    m->base = m->fixed ? linked : m->host;
    if (e == CE_OK && !read_image(l, sec, n_sec, m->rom, m->size - m->rom, at(m, m->rom))) e = CE_READ;
    if (e == CE_OK && !m->fixed && l->kind != CE_DATA && reloc_off && m->host != linked) e = relocate(l, m, reloc_off, reloc.size, m->host - linked);
    if (e != CE_OK) { if (!m->rom) l->free((void *)(uintptr_t)m->host); return e; }

    uint32_t lo = 0, hi = 0;                            /* neighbours are one range */
    for (uint32_t i = 0; l->kind != CE_DATA && i < n_sec; i++) {
        section_t *s = &sec[i];
        bool never_changes = !(s->flags & SEC_DISCARD) && (!(s->flags & SEC_WRITE) || s->flags & SEC_CODE);
        if (never_changes && (s->rva == dir[2].rva || s->rva == dir[3].rva)) continue;          /* the resources, the function table: no code reads them so */
        if (never_changes && hi <= s->rva && s->rva - hi < 0x1000 && hi) hi = s->rva + (s->vsize ? s->vsize : s->raw);
        else {
            if (hi) xlat_add_const(m->host + lo, m->host + hi);
            lo = s->rva;
            hi = never_changes ? lo + (s->vsize ? s->vsize : s->raw) : 0;
        }
    }
    if (hi) xlat_add_const(m->host + lo, m->host + hi);
    if (m->fixed) xlat_set_low(linked, linked + ((m->size + 0xfff) & ~0xfffu), m->host);
    if (entry && l->kind != CE_DATA && (m->dll || l->kind == CE_PROGRAM)) m->entry = m->base + entry;
    if (l->kind != CE_DATA && inside(m, dir[1].rva, 20)) m->imports = dir[1].rva;
    if (inside(m, dir[0].rva, dir[0].size) && dir[0].size >= 40) { m->edata = dir[0].rva; m->edata_size = dir[0].size; }
    if (inside(m, dir[2].rva, dir[2].size)) { m->rsrc = dir[2].rva; m->rsrc_size = dir[2].size; }
    if (inside(m, dir[3].rva, dir[3].size)) { m->pdata = dir[3].rva; m->pdata_size = dir[3].size; }
    return CE_OK;
}

uint32_t ce_export(const ce_module_t *m, uint32_t ordinal, const char *name) {
    if (!m->edata) return 0;
    uint32_t d[10];
    memcpy(d, at(m, m->edata), sizeof d);
    uint32_t base = d[4], n_fn = d[5], n_names = d[6], fns = d[7], names = d[8], ords = d[9], i;
    if (n_fn > 0xffff || n_names > 0xffff || !inside(m, fns, n_fn * 4) || !inside(m, names, n_names * 4) || !inside(m, ords, n_names * 2)) return 0;
    if (name) {
        uint32_t lo = 0, hi = n_names;              /* sorted */
        i = n_fn;
        while (lo < hi) {
            uint32_t mid = (lo + hi) / 2;
            const char *s = text(m, ((uint32_t *)at(m, names))[mid]);
            int c = s ? strcmp(name, s) : -1;
            if (!c) { i = ((uint16_t *)at(m, ords))[mid]; break; }
            if (c < 0) hi = mid; else lo = mid + 1;
        }
    } else i = ordinal - base;
    if (i >= n_fn) return 0;
    uint32_t rva = ((uint32_t *)at(m, fns))[i];
    return rva ? m->base + rva : 0;
}
