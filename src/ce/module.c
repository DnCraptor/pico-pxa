/*
 * pico-pxa: modules: the program's EXE, and its own DLLs from the card.
 * SPDX-License-Identifier: MIT
 *
 * A DLL is found by its name alone, as CE does it: two with the same name cannot be there at once. The
 * ones that are native code (coredll_tab.c) come first, whatever is on the card.
 *
 * Loading is in three steps: the image, then the images of what it needs, and what those need, then the
 * addresses of the imports, for all that came; so two DLLs may need each other. Then the DllMain's run,
 * what is needed first before what needs it.
 *
 * A DLL stays while LoadLibrary asked for it more often than FreeLibrary gave it back, or while the EXE
 * or a DLL that stays needs it. Whoever is left over goes: the DllMain's first, the last one to start
 * before the others, then the memory.
 *
 * DllMain's run under a lock, so that another thread's LoadLibrary waits until a DLL is ready. What is
 * native here is not interrupted, but whatever calls a DllMain finds the list changed afterwards.
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "api.h"
#include "ff.h"

typedef uint32_t u32;

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif
enum { MAX_PATH = 260, MAX_NAME = 64 };
enum { ERROR_INVALID_HANDLE = 6, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_READ_FAULT = 30, ERROR_MOD_NOT_FOUND = 126, ERROR_PROC_NOT_FOUND = 127,
       ERROR_BAD_EXE_FORMAT = 193, ERROR_DLL_INIT_FAILED = 1114 };
enum { PROCESS_DETACH, PROCESS_ATTACH, THREAD_ATTACH, THREAD_DETACH };

typedef struct module {
    struct module *next;                        /* in the order they were loaded */
    ce_module_t pe;                             /* host 0: it was looked for, and is not there */
    u32 refs;                                   /* LoadLibrary's */
    u32 order;                                  /* of the DllMain's; 0: it has not run, or it is all over */
    enum { LOADED, BOUND, STARTED } state;
    bool data;                                  /* for its resources only */
    bool quiet;                                 /* it does not want to know of threads */
    bool pinned;                                /* another one's export leads to it: it stays */
    bool wanted;                                /* sweep()'s */
    uint16_t name;                              /* in the path */
    WCHAR path[];
} module_t;

static ce_module_t exe;
bool ce_stylus;
static WCHAR exe_path[MAX_PATH] CE_COLD_BSS;
static module_t *first;
static u32 orders, loader[5] CE_COLD_BSS;       /* a CRITICAL_SECTION */
static bool sweeping, again;                    /* DLLs are going; FreeLibrary was called meanwhile */
static bool forwarded;                          /* a DLL was loaded because an export leads to it */

void ce_EnterCriticalSection(u32 cs);
void ce_LeaveCriticalSection(u32 cs);
void ce_ExitThread(u32 code);
static void enter(void) { ce_EnterCriticalSection((u32)(uintptr_t)loader); }
static void leave(void) { ce_LeaveCriticalSection((u32)(uintptr_t)loader); }
static u32 fail(u32 error) { ce_last_error = error; return 0; }

static void say(const WCHAR *name, const char *what) {
    char s[MAX_NAME * 3 + 60] = "[ce] ";
    if (ce_to_utf8(s + 5, MAX_NAME * 3, name) == ~0u) return;
    strcat(s, what);
    plat_debug(s);
}

/* ---- names ---- */

static u32 folder(const WCHAR *path) { u32 n = 0; for (u32 i = 0; path[i]; i++) if (path[i] == '\\' || path[i] == '/') n = i + 1; return n; }
/* "alpha" is alpha.dll, "alpha." has no dot. false: it is too long */
static bool full_name(WCHAR *to, u32 cap, const WCHAR *s) {
    u32 n = ce_wide_length(s), at = folder(s), dot = at;
    while (dot < n && s[dot] != '.') dot++;
    if (at == n || n + 5 > cap) return false;
    memcpy(to, s, (n + 1) * sizeof *s);
    if (dot == n) memcpy(to + n, u".dll", 10);
    else if (s[n - 1] == '.') to[n - 1] = 0;
    return true;
}
static module_t *named(const WCHAR *path, bool data) {          /* a full_name() */
    const WCHAR *s = path + folder(path);
    for (module_t *m = first; m; m = m->next) if ((data || !m->data) && !ce_wide_compare(m->path + m->name, s, ~0u)) return m;
    return NULL;
}
static module_t *needed(const char *dll) {
    WCHAR s[MAX_NAME], full[MAX_NAME];
    return ce_to_utf16(s, MAX_NAME, dll) != ~0u && full_name(full, MAX_NAME, s) ? named(full, false) : NULL;
}
static module_t *of_handle(u32 h) {
    module_t *m = first;
    while (m && (!h || m->pe.host != h)) m = m->next;
    return m;
}

/* ---- loading ---- */

static bool file_read(void *file, uint32_t off, void *to, uint32_t n) {
    UINT got = 0;
    return f_lseek(file, off) == FR_OK && f_read(file, to, n, &got) == FR_OK && got == n;
}
/* Where a DLL's file is: beside the EXE, in \Windows, in \ ; one with a path only there */
bool ce_find_file(const WCHAR *name, WCHAR where[MAX_PATH], char at[CE_PATH_BYTES]) {
    bool path = *name == '\\' || *name == '/';
    const struct { const WCHAR *s; u32 n; } folders[] = { { exe_path, folder(exe_path) }, { u"\\Windows\\", 9 }, { u"\\", 1 } };
    for (u32 i = 0; i < (path ? 1 : 3); i++) {
        u32 n = path ? 0 : folders[i].n;
        if (n + ce_wide_length(name) >= MAX_PATH) continue;
        memcpy(where, folders[i].s, n * sizeof *where);
        memcpy(where + n, name, (ce_wide_length(name) + 1) * sizeof *where);
        if (ce_file_at(where, at)) return true;
    }
    return false;
}
/* The one with this full_name(), if it has to be from the card. NULL and the error: no */
static module_t *load(const WCHAR *name, bool data) {
    WCHAR where[MAX_PATH];
    char at[CE_PATH_BYTES];
    module_t *m = named(name, data);
    if (m && m->pe.host && !(sweeping && !m->wanted)) return m;
    if (m || !ce_find_file(name, where, at)) { fail(ERROR_MOD_NOT_FOUND); return NULL; }

    u32 bytes = (ce_wide_length(where) + 1) * sizeof *where;
    FIL *f = plat_alloc(sizeof *f, 8);
    m = plat_alloc(sizeof *m + bytes, 8);
    ce_loader_t l = { .kind = data ? CE_DATA : CE_LIBRARY, .file = f, .read = file_read, .alloc = plat_alloc, .free = plat_free };
    ce_error_t e = CE_MEMORY;
    if (f && m) {
        memset(m, 0, sizeof *m);
        e = CE_READ;
        if (f_open(f, at, FA_READ) == FR_OK) { e = ce_load(&l, &m->pe); f_close(f); }
    }
    if (f) plat_free(f);
    if (e != CE_OK) {
        if (m) plat_free(m);
        say(name + folder(name), e == CE_READ ? " cannot be read\n" : e == CE_NOT_ARM ? " is for another processor\n" : e == CE_MEMORY ? ": no memory for it\n" : " is no DLL\n");
        fail(e == CE_READ ? ERROR_READ_FAULT : e == CE_MEMORY ? ERROR_NOT_ENOUGH_MEMORY : ERROR_BAD_EXE_FORMAT);
        return NULL;
    }
    memcpy(m->path, where, bytes);
    m->name = (uint16_t)folder(where);
    m->data = data;
    m->wanted = true;
    module_t **end = &first;
    while (*end) end = &(*end)->next;
    *end = m;
    xlat_flush();                               /* the program may have had code there, and may not have said that it is gone */
    return m;
}

/* An export of m. One that leads to another DLL, "BETA.name" or "BETA.#12", is that one's. */
static u32 export(const ce_module_t *m, u32 ordinal, const char *name) {
    static u32 depth;                           /* they may lead in a circle */
    u32 a = ce_export(m, ordinal, name), n;
    char dll[MAX_NAME];
    if (!m->edata || a - (m->base + m->edata) >= m->edata_size) return a;
    const char *s = G(const char, a), *dot = strrchr(s, '.');
    if (!dot || (n = (u32)(dot - s)) >= sizeof dll || depth == 8) return 0;
    memcpy(dll, s, n);
    dll[n] = 0;
    n = 0;
    if (*++dot == '#') { for (const char *p = dot + 1; *p; p++) n = n * 10 + (u32)(*p - '0'); dot = NULL; }
    depth++;
    a = ce_proc(dll, n, dot);
    depth--;
    module_t *to = needed(dll);
    if (to && !to->pinned) to->pinned = forwarded = true;
    return a;
}
/* What an import of a DLL that is not native gets; 0: it is not there. The DLL is loaded for it */
u32 ce_own_proc(const char *dll, u32 ordinal, const char *name) {
    WCHAR s[MAX_NAME], full[MAX_NAME];
    if (ce_to_utf16(s, MAX_NAME, dll) == ~0u || !full_name(full, MAX_NAME, s)) return 0;
    module_t *m = named(full, false);
    if (!m && !(m = load(full, false))) {
        u32 n = ce_wide_length(full) + 1;       /* do not look again for each function */
        if (ce_last_error == ERROR_MOD_NOT_FOUND) say(full, " is not there\n");
        if (!(m = plat_alloc(sizeof *m + n * sizeof *full, 8))) return 0;
        memset(m, 0, sizeof *m);
        memcpy(m->path, full, n * sizeof *full);
        m->next = first;
        first = m;
    }
    return m->pe.host ? export(&m->pe, ordinal, name) : 0;
}
static void forget_absent(void) {
    for (module_t **p = &first, *m; (m = *p);) if (m->pe.host) p = &m->next; else { *p = m->next; plat_free(m); }
}
/* The addresses for all that need them; more may come by that, at the end of the list */
static ce_error_t bind_all(void) {
    ce_error_t e = CE_OK;
    for (module_t *m = first; m && e == CE_OK; m = m->next) {
        if (m->data || m->state != LOADED || !m->pe.host) continue;
        m->state = BOUND;
        if ((e = ce_bind_imports(&m->pe, ce_import)) != CE_OK) say(m->path + m->name, " is no DLL\n");
    }
    forget_absent();
    return e;
}

/* ---- DllMain ---- */

static u32 dll_main(const module_t *m, u32 why, bool with_program) {
    return !m->pe.entry || (u32)xlat_call(m->pe.base, why, with_program, 0, m->pe.entry);
}
/* First those it needs. false: one of them does not want to */
static bool start(module_t *m, bool with_program) {
    const char *dll;
    if (m->data || m->state != BOUND) return true;
    m->state = STARTED;
    for (u32 i = 0; (dll = ce_needs(&m->pe, i)); i++) { module_t *d = needed(dll); if (d && !start(d, with_program)) return false; }
    m->order = ++orders;
    if (dll_main(m, PROCESS_ATTACH, with_program)) return true;
    say(m->path + m->name, " does not want to start\n");
    return false;
}
static bool start_pinned(bool with_program) {
    forwarded = false;
    for (module_t *m = first; m; m = m->next) if (m->pinned && !start(m, with_program)) return false;
    return true;
}
/* The started one after number `at`, or before it; not_wanted: only sweep()'s */
static module_t *next_one(u32 at, bool up, bool not_wanted) {
    module_t *best = NULL;
    for (module_t *m = first; m; m = m->next)
        if (m->order && !(not_wanted && m->wanted) && (up ? m->order > at && (!best || m->order < best->order) : m->order < at && (!best || m->order > best->order))) best = m;
    return best;
}
static void want(module_t *m) {
    const char *dll;
    if (m->wanted) return;
    m->wanted = true;
    for (u32 i = 0; !m->data && (dll = ce_needs(&m->pe, i)); i++) { module_t *d = needed(dll); if (d) want(d); }
}
static void sweep(void) {
    const char *dll;
    module_t *m;
    again = true;
    if (sweeping) return;                       /* a DllMain's FreeLibrary */
    for (sweeping = true; again;) {
        again = false;
        for (m = first; m; m = m->next) m->wanted = false;
        for (u32 i = 0; (dll = ce_needs(&exe, i)); i++) if ((m = needed(dll))) want(m);
        for (m = first; m; m = m->next) if (m->refs || m->pinned) want(m);
        while ((m = next_one(~0u, false, true))) { m->order = 0; dll_main(m, PROCESS_DETACH, false); }
        bool gone = false;
        for (module_t **p = &first; (m = *p);) {
            if (m->wanted) { p = &m->next; continue; }
            *p = m->next;
            xlat_remove_const(m->pe.host, m->pe.host + m->pe.size);
            ce_missing_forget(m->pe.host);
            plat_free((void *)(uintptr_t)m->pe.host);
            plat_free(m);
            gone = true;
        }
        if (gone) xlat_flush();
    }
    sweeping = false;
}

/* ---- the program ---- */

ce_error_t ce_modules_init(const ce_module_t *m, const WCHAR *path) {
    exe = *m;
    first = NULL;                               /* the last program's memory is gone */
    orders = 0;
    sweeping = again = forwarded = false;
    memset(loader, 0, sizeof loader);
    u32 n = ce_wide_length(path);
    if (n >= MAX_PATH) n = MAX_PATH - 1;
    memcpy(exe_path, path, n * sizeof *path);
    exe_path[n] = 0;
    const char *dll;
    ce_stylus = false;
    for (u32 i = 0; (dll = ce_needs(&exe, i)); i++) ce_stylus |= !strcasecmp(dll, "gx.dll");
    ce_error_t e = ce_bind_imports(&exe, ce_import);
    return e == CE_OK ? bind_all() : e;
}
bool ce_modules_start(void) {
    const char *dll;
    bool ok = true;
    enter();
    for (u32 i = 0; ok && (dll = ce_needs(&exe, i)); i++) { module_t *m = needed(dll); if (m) ok = start(m, true); }
    if (ok) ok = start_pinned(true);
    leave();
    return ok;
}
bool ce_modules_any(void) { return first != NULL; }
void ce_modules_end(void) {                     /* no other thread is there any more; one of them may have had the lock */
    memset(loader, 0, sizeof loader);
    sweeping = true;                            /* the memory goes with the program's */
    for (module_t *m; (m = next_one(~0u, false, false));) { m->order = 0; dll_main(m, PROCESS_DETACH, true); }
}
void ce_modules_thread(bool starts) {
    if (!first) return;
    enter();
    for (module_t *m = next_one(starts ? 0 : ~0u, starts, false); m;) {
        u32 at = m->order;                      /* DllMain may change the list */
        if (!m->quiet) dll_main(m, starts ? THREAD_ATTACH : THREAD_DETACH, false);
        m = next_one(at, starts, false);
    }
    leave();
}
const ce_module_t *ce_module_of(u32 h) {
    module_t *m;
    return !h || h == exe.base ? &exe : (m = of_handle(h)) ? &m->pe : NULL;
}
const ce_module_t *ce_module_with(u32 a) {
    const module_t *m = first;
    while (m && a - m->pe.base >= m->pe.size) m = m->next;
    return m ? &m->pe : a - exe.base < exe.size ? &exe : NULL;
}
bool ce_module_at(u32 a) { return ce_module_with(a) != NULL; }
bool ce_where(u32 a, char *to, u32 cap) {
    const module_t *m = NULL;
    const WCHAR *name = exe_path + folder(exe_path);
    u32 at = a - exe.base;
    if (at >= exe.size) {
        for (m = first; m && a - m->pe.base >= m->pe.size; m = m->next) { }
        if (!m) return false;
        name = m->path + m->name;
        at = a - m->pe.base;
    }
    char s[MAX_NAME * 3];
    if (ce_to_utf8(s, sizeof s, name) == ~0u) return false;
    snprintf(to, cap, "%s + %lx", s, (unsigned long)at);
    return true;
}

/* ---- the API ---- */

u32 ce_GetModuleHandleW(u32 name) {
    WCHAR full[MAX_PATH];
    if (!name) return exe.base;
    const WCHAR *s = G(const WCHAR, name);
    u32 h = ce_native_dll(s);
    if (h) return h;
    if (!ce_wide_compare(s + folder(s), exe_path + folder(exe_path), ~0u)) return exe.base;
    module_t *m = full_name(full, MAX_PATH, s) ? named(full, false) : NULL;
    return m && m->pe.host ? m->pe.base : fail(ERROR_MOD_NOT_FOUND);
}
u32 ce_LoadLibraryExW(u32 name, u32 file, u32 flags) {
    enum { DONT_RESOLVE_DLL_REFERENCES = 1, LOAD_LIBRARY_AS_DATAFILE = 2 };
    WCHAR full[MAX_PATH];
    (void)file;
    if (!name || !full_name(full, MAX_PATH, G(const WCHAR, name))) return fail(ERROR_MOD_NOT_FOUND);
    u32 h = ce_native_dll(full);
    if (h) return h;
    enter();
    module_t *m = load(full, flags & (DONT_RESOLVE_DLL_REFERENCES | LOAD_LIBRARY_AS_DATAFILE));
    if (m) {
        m->refs++;
        h = m->pe.base;
        u32 error = bind_all() != CE_OK ? ERROR_BAD_EXE_FORMAT : start(m, false) && start_pinned(false) ? 0 : ERROR_DLL_INIT_FAILED;
        if (error) { m->refs--; sweep(); h = fail(error); }
    }
    leave();
    return h;
}
u32 ce_LoadLibraryW(u32 name) { return ce_LoadLibraryExW(name, 0, 0); }
u32 ce_FreeLibrary(u32 h) {
    module_t *m = of_handle(h);
    if (!m) return h == exe.base || ce_native_name(h) ? 1 : fail(ERROR_INVALID_HANDLE);
    enter();
    if ((m = of_handle(h)) && m->refs && !--m->refs) sweep();   /* it may have gone while we waited */
    leave();
    return 1;
}
void ce_FreeLibraryAndExitThread(u32 h, u32 code) { ce_FreeLibrary(h); ce_ExitThread(code); }
u32 ce_DisableThreadLibraryCalls(u32 h) {
    module_t *m = of_handle(h);
    if (m) m->quiet = true;
    return m ? 1 : fail(ERROR_INVALID_HANDLE);
}

static u32 proc_address(u32 h, u32 ordinal, const char *name) {
    const ce_module_t *m = h ? ce_module_of(h) : NULL;
    u32 fn = m ? export(m, ordinal, name) : ce_native_proc(h, ordinal, name);
    if (forwarded) {                            /* to a DLL that may be new */
        enter();
        if (bind_all() != CE_OK || !start_pinned(false)) fn = 0;
        leave();
    }
    return fn ? fn : fail(ERROR_PROC_NOT_FOUND);
}
u32 ce_GetProcAddressW(u32 module, u32 name) {  /* CE's takes a wide name, or an ordinal */
    char s[256];
    if (!(name >> 16)) return proc_address(module, name, NULL);
    return ce_to_utf8(s, sizeof s, G(const WCHAR, name)) == ~0u ? fail(ERROR_PROC_NOT_FOUND) : proc_address(module, 0, s);
}
u32 ce_GetProcAddressA(u32 module, u32 name) { return name >> 16 ? proc_address(module, 0, G(const char, name)) : proc_address(module, name, NULL); }

u32 ce_GetModuleFileNameW(u32 h, u32 to, u32 cap) {
    WCHAR native[40] = u"\\Windows\\";
    const module_t *m = of_handle(h);
    const char *name = ce_native_name(h);
    const WCHAR *s = !h || h == exe.base ? exe_path : m ? m->path : name ? native : NULL;
    if (!s) return fail(ERROR_MOD_NOT_FOUND);
    if (!cap) return 0;
    if (s == native) {
        ce_to_utf16(native + 9, 20, name);
        memcpy(native + ce_wide_length(native), u".dll", 10);
    }
    u32 n = ce_wide_length(s);
    if (n >= cap) n = cap - 1;
    memcpy(G(WCHAR, to), s, n * sizeof *s);
    G(WCHAR, to)[n] = 0;
    return n;
}
