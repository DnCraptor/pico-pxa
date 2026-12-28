/*
 * pico-pxa: the loader for Windows CE's PE files (ARM).
 * SPDX-License-Identifier: MIT
 */
#ifndef CE_PE_H
#define CE_PE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t host;              /* where the image is */
    uint32_t base;              /* its address for the program: `host`, or 0x00010000 of a fixed EXE */
    uint32_t size;              /* what is in memory: .reloc and debug sections are not */
    uint32_t entry;             /* bit 0: Thumb code */
    uint32_t stack;             /* the reserve the header asks for */
    uint32_t edata, edata_size; /* offsets in the image, 0: none */
    uint32_t rsrc, rsrc_size;
    uint32_t pdata, pdata_size; /* function table, for exceptions */
    uint32_t missing;           /* imports that nobody has */
    bool dll, fixed;
} ce_module_t;

typedef struct {
    void *file;
    bool (*read)(void *file, uint32_t off, void *to, uint32_t bytes);
    void *(*alloc)(uint32_t bytes, uint32_t align);
    void (*free)(void *p);
    /* The address of an import: name is NULL for one by ordinal. 0: not there. */
    uint32_t (*import)(const char *dll, uint32_t ordinal, const char *name);
} ce_loader_t;

typedef enum { CE_OK, CE_READ, CE_NOT_PE, CE_NOT_ARM, CE_BAD, CE_MEMORY } ce_error_t;

/* Loads, relocates and binds. A fixed EXE gets the translator's low window: there is one. */
ce_error_t ce_load(const ce_loader_t *l, ce_module_t *m);

/* An export: guest address, 0 if there is none (or it is forwarded to another DLL) */
uint32_t ce_export(const ce_module_t *m, uint32_t ordinal, const char *name);

#endif
