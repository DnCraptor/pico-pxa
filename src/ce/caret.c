/*
 * pico-pxa: the caret and the clipboard.
 * SPDX-License-Identifier: MIT
 *
 * The caret is what is under it, inverted. So it has to be away before something changes there:
 * caret_off(), caret_on() around that. It blinks when its program looks for messages.
 */
#include <string.h>

#include "control.h"

typedef uint32_t u32;

static u32 fail(u32 error) { ce_last_error = error; return 0; }

/* ---- the caret ---- */

static struct { u32 h, due, ms; int32_t x, y, w, hh, hidden; bool lit; } caret; /* lit: it is on the screen now */
static u32 covered;

static void flip(void) {
    window_t *w = gwe_get(caret.h, OBJ_WINDOW);
    dc_t *d = w ? gdi_dc_new(w, false) : NULL;
    caret.lit = !caret.lit;
    if (!d) return;
    if (gdi_dc(d->h)) gdi_fill_brush(d, &(rect_t){ caret.x, caret.y, caret.x + caret.w, caret.y + caret.hh }, gdi_brush(1), 0x55);
    gdi_dc_free(d);
}
void caret_off(void) { if (!covered++ && caret.lit) flip(); }
void caret_on(void) {
    if (--covered || !caret.h || caret.hidden || caret.lit) return;
    caret.due = plat_ticks() + caret.ms;
    flip();
}
bool caret_in(const window_t *w) { return caret.h == w->h; }
u32 caret_blink(void) {
    u32 now = plat_ticks();
    if (!caret.h || caret.hidden || covered) return ~0u;
    if ((int32_t)(now - caret.due) >= 0) { caret.due = now + caret.ms; flip(); }
    return caret.due - now;
}
void caret_window_gone(u32 h) { if (caret.h == h) { caret.h = 0; caret.lit = false; } }
void caret_end(void) { u32 ms = caret.ms; memset(&caret, 0, sizeof caret); caret.ms = ms ? ms : 500; covered = 0; }

u32 ce_DestroyCaret(void) {
    if (!caret.h) return fail(5);               /* ERROR_ACCESS_DENIED */
    caret_off();
    caret.h = 0;
    caret_on();
    return 1;
}
u32 ce_CreateCaret(u32 h, u32 bitmap, int32_t w, int32_t hh) {
    bitmap_t *b = bitmap > 1 ? gwe_get(bitmap, OBJ_BITMAP) : NULL;              /* 1: a gray one; its form does not count */
    if (!window_of(h)) return 0;
    if (caret.h) ce_DestroyCaret();
    if (!caret.ms) caret.ms = 500;
    caret.h = h;
    caret.w = b ? b->s.w : w ? w : 1;
    caret.hh = b ? b->s.h : hh ? hh : 1;
    caret.hidden = 1;
    caret.x = caret.y = 0;
    return 1;
}
u32 ce_HideCaret(u32 h) {
    if (!caret.h || (h && h != caret.h)) return fail(5);
    caret_off();
    caret.hidden++;
    caret_on();
    return 1;
}
u32 ce_ShowCaret(u32 h) {
    if (!caret.h || (h && h != caret.h)) return fail(5);
    caret_off();
    if (caret.hidden) caret.hidden--;
    caret_on();
    return 1;
}
u32 ce_SetCaretPos(int32_t x, int32_t y) {
    if (!caret.h) return 0;
    if (caret.x == x && caret.y == y) return 1;
    caret_off();
    caret.x = x;
    caret.y = y;
    caret_on();
    return 1;
}
u32 ce_GetCaretPos(u32 to) { *G(point_t, to) = (point_t){ caret.x, caret.y }; return 1; }
u32 ce_SetCaretBlinkTime(u32 ms) { caret.ms = ms ? ms : 500; return 1; }
u32 ce_GetCaretBlinkTime(void) { return caret.ms ? caret.ms : 500; }
u32 ce_DisableCaretSystemWide(void) { caret_off(); return 1; }
u32 ce_EnableCaretSystemWide(void) { if (covered) caret_on(); return 1; }

/* ---- the clipboard: until its program ends ---- */

enum { CF_TEXT = 1, CF_BITMAP = 2, CF_PALETTE = 9, CF_UNICODETEXT = 13, FORMATS = 16 };
enum { WM_RENDERFORMAT = 0x305, WM_DESTROYCLIPBOARD = 0x307 };
typedef struct { u32 owner, opener, n; bool open; struct { u32 format, data; } item[FORMATS]; } clip_t;
static clip_t *clip;                            /* data 0: its owner makes it when it is asked for */

static clip_t *board(void) {
    if (!clip && gwe_start() && (clip = plat_alloc(sizeof *clip, 8))) memset(clip, 0, sizeof *clip);
    return clip;
}
static u32 *find(u32 format) { for (u32 i = 0; clip && i < clip->n; i++) if (clip->item[i].format == format) return &clip->item[i].data; return NULL; }
void clipboard_end(void) { clip = NULL; }

u32 ce_OpenClipboard(u32 h) {
    clip_t *c = board();
    if (!c || (h && !window_of(h))) return 0;
    if (c->open && gwe_get(c->opener, OBJ_WINDOW) && c->opener != h) return fail(5);
    c->open = true;
    c->opener = h;
    return 1;
}
u32 ce_CloseClipboard(void) { if (!clip || !clip->open) return fail(1418); clip->open = false; clip->opener = 0; return 1; }    /* ERROR_CLIPBOARD_NOT_OPEN */
u32 ce_EmptyClipboard(void) {
    clip_t *c = board();
    if (!c || !c->open) return fail(1418);
    if (c->owner && window_of(c->owner)) gwe_send(c->owner, WM_DESTROYCLIPBOARD, 0, 0);
    for (u32 i = 0; i < c->n; i++) if (c->item[i].format == CF_BITMAP || c->item[i].format == CF_PALETTE) ce_DeleteObject(c->item[i].data); else if (c->item[i].data) ce_LocalFree(c->item[i].data);
    c->n = 0;
    c->owner = c->opener;
    return 1;
}
u32 ce_SetClipboardData(u32 format, u32 data) {                 /* it is the clipboard's from now on */
    clip_t *c = board();
    u32 *was = find(format);
    if (!c || !format) return 0;
    if (was) { if (*was && *was != data && format != CF_BITMAP && format != CF_PALETTE) ce_LocalFree(*was); *was = data; return data; }
    if (c->n == FORMATS) return fail(8);
    c->item[c->n].format = format;
    c->item[c->n++].data = data;
    return data;
}
u32 ce_GetClipboardData(u32 format) {
    clip_t *c = board();
    u32 *p = find(format), other = format == CF_TEXT ? CF_UNICODETEXT : format == CF_UNICODETEXT ? CF_TEXT : 0;
    if (!c || !c->open) return fail(1418);
    if (p && !*p && c->owner) { gwe_send(c->owner, WM_RENDERFORMAT, format, 0); p = find(format); }
    if (p || !other || !(p = find(other)) || !*p) return p ? *p : 0;
    u32 n = format == CF_TEXT ? ce_wide_length(G(const WCHAR, *p)) : (u32)strlen(G(const char, *p)), to = ce_LocalAlloc(0, (n + 1) * 2);
    if (!to) return 0;
    if (format == CF_TEXT) ce_WideCharToMultiByte(0, 0, *p, -1, to, (int)(n + 1) * 2, 0, 0);
    else ce_MultiByteToWideChar(0, 0, *p, -1, to, (int)n + 1);
    return ce_SetClipboardData(format, to);
}
u32 ce_GetClipboardDataAlloc(u32 format) {      /* a copy for the caller */
    u32 p = ce_GetClipboardData(format), n = p ? ce_LocalSize(p) : 0, to = n ? ce_LocalAlloc(0, n) : 0;
    if (to) memcpy(G(void, to), G(void, p), n);
    return to;
}
u32 ce_IsClipboardFormatAvailable(u32 format) { return find(format) || (format == CF_TEXT && find(CF_UNICODETEXT)) || (format == CF_UNICODETEXT && find(CF_TEXT)); }
u32 ce_CountClipboardFormats(void) { return clip ? clip->n : 0; }
u32 ce_EnumClipboardFormats(u32 after) {
    for (u32 i = 0; clip && i < clip->n; i++) if (!after || clip->item[i].format == after) return !after ? clip->item[i].format : i + 1 < clip->n ? clip->item[i + 1].format : 0;
    return 0;
}
u32 ce_GetPriorityClipboardFormat(u32 list, int32_t n) {
    if (!clip || !clip->n) return 0;
    for (int32_t i = 0; i < n; i++) if (ce_IsClipboardFormatAvailable(G(const u32, list)[i])) return G(const u32, list)[i];
    return ~0u;
}
u32 ce_GetClipboardOwner(void) { return clip ? clip->owner : 0; }
u32 ce_GetOpenClipboardWindow(void) { return clip && clip->open ? clip->opener : 0; }
u32 ce_RegisterClipboardFormatW(u32 name) { return ce_RegisterWindowMessageW(name); }   /* the same numbers, as in Windows */
