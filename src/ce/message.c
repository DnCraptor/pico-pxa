/*
 * pico-pxa: message queues, input, timers.
 * SPDX-License-Identifier: MIT
 *
 * Each thread has a queue, made when it is first needed. GetMessage looks in this order: messages
 * sent by other threads, posted ones, WM_QUIT, input, WM_PAINT, WM_TIMER. Input comes from an
 * interrupt into a ring; threads take it from there to the queue it belongs to, and only when it is
 * taken from the queue is it decided what message it is: by then the windows may be other ones.
 */
#include <string.h>

#include "common.h"

typedef uint32_t u32;

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif

enum { ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_INVALID_PARAMETER = 87, ERROR_INVALID_THREAD_ID = 1444 };
enum { FOREVER = -1, WAIT_TIMEOUT = 258, HWND_BROADCAST = 0xffff };
enum { VK_LBUTTON = 1, VK_RBUTTON, VK_MBUTTON = 4, VK_CAPITAL = 0x14, VK_NUMLOCK = 0x90, VK_LSHIFT = 0xa0 };
static u32 fail(u32 error) { ce_last_error = error; return 0; }

/* ---- the queues ---- */

typedef struct { msg_t *m; u32 n, room; } list_t;
typedef struct timer { struct timer *next; u32 h, id, proc, ms, due; } timer_t;
typedef struct sent { struct sent *next; u32 h, message, wparam, lparam, result, sender; bool done; } sent_t;   /* sender 0: it is gone */
typedef struct queue {
    struct queue *next;
    u32 thread;
    list_t posted, input;                       /* input: message is WM_KEYDOWN or a mouse message, see event() */
    timer_t *timers;
    sent_t *sent, *serving;                     /* the last one served is the first in the chain */
    bool quit, fresh;                           /* fresh: something came since the last look */
    u32 code, time;
    point_t at;
} queue_t;
static queue_t *queues;

static bool append(list_t *l, const msg_t *m) {
    if (l->n == l->room) {
        u32 room = l->room ? l->room * 2 : 32;
        msg_t *p = room > 8192 ? NULL : plat_alloc(room * sizeof *p, 8);
        if (!p) return false;
        if (l->n) memcpy(p, l->m, l->n * sizeof *p);
        if (l->m) plat_free(l->m);
        l->m = p;
        l->room = room;
    }
    l->m[l->n++] = *m;
    return true;
}
static void take_out(list_t *l, u32 i) { memmove(l->m + i, l->m + i + 1, (--l->n - i) * sizeof *l->m); }
static void put_back(list_t *l, u32 i, const msg_t *m) {
    if (!append(l, m)) return;
    if (i > l->n - 1) i = l->n - 1;
    memmove(l->m + i + 1, l->m + i, (l->n - 1 - i) * sizeof *l->m);
    l->m[i] = *m;
}

static queue_t *queue_of(u32 thread) {
    ce_thread_data_t *d = ce_thread_data(thread);
    if (!d) return NULL;
    if (d->queue) return d->queue;
    queue_t *q = plat_alloc(sizeof *q, 8);
    if (!q) return NULL;
    *q = (queue_t){ .next = queues, .thread = thread };
    queues = q;
    return d->queue = q;
}
static queue_t *mine(void) { return queue_of(ce_thread_self()); }

static void wake(queue_t *q) { q->fresh = true; ce_thread_wake(q->thread); }
void message_wake(u32 thread) { queue_t *q = queue_of(thread); if (q) wake(q); }

static void finished(sent_t *s, u32 result) {
    if (!s->sender) { plat_free(s); return; }
    s->result = result;
    s->done = true;
    message_wake(s->sender);
}
static void serve(queue_t *q) {                 /* what other threads have sent */
    for (sent_t *s; (s = q->sent);) {
        q->sent = s->next;
        s->next = q->serving;
        q->serving = s;
        window_t *w = window_of(s->h);
        u32 r = w ? (u32)xlat_call(s->h, s->message, s->wparam, s->lparam, w->proc) : 0;
        q->serving = s->next;
        finished(s, r);
    }
}

/* ---- input: from the interrupt ---- */

typedef struct { u32 time; int32_t x, y; int16_t wheel; uint8_t vk; bool down, mouse; } event_t;
enum { RING = 128 };                            /* vk with mouse: the button, 0 when it moved */
static event_t ring[RING];
static volatile u32 head, tail;                 /* written by whoever has the interrupts off, by threads */
volatile bool ce_input_waits;
volatile point_t gwe_mouse;
static volatile uint8_t now_down[256];          /* bit 0: down, bit 1: pressed since GetAsyncKeyState asked */
static u32 buttons;
static rect_t cage;                             /* ClipCursor's */
static u32 cursor;
static int32_t shown;                           /* ShowCursor's count; 0: it is seen */
/* A Pocket PC has no mouse and shows no arrow, whatever SetCursor is told: a game that draws on the
 * screen itself (GAPI) and wants a pointer has drawn one. So there is no arrow over such a window, but
 * for a game that was made for the stylus: without an arrow nobody sees where the mouse is. */
static u32 painter;                             /* that window */
static volatile bool over_painter;              /* the pointer is over it */
uint32_t ce_gapi_arrow;
static void show_pointer(void) {
    bool hidden = shown < 0 || (cursor == 1 && over_painter && (ce_gapi_arrow == CE_ARROW_HIDDEN || (ce_gapi_arrow == CE_ARROW_AUTO && !ce_stylus)));
    plat_cursor(hidden ? 0 : cursor, gwe_mouse.x, gwe_mouse.y);
}
static void pointer_over(window_t *w) {
    window_t *p = w && painter ? window_of(painter) : NULL;
    over_painter = p && window_root(w) == window_root(p);
    show_pointer();
}
void gwe_painter(u32 h) {
    painter = h;
    pointer_over(h ? window_at(gwe_mouse.x, gwe_mouse.y) : NULL);
}
static void pointer_again(void) {               /* the windows have changed under it: a game's may come after GXOpenDisplay */
    static u32 looked;
    if (!painter || looked == layout) return;
    looked = layout;
    pointer_over(window_at(gwe_mouse.x, gwe_mouse.y));
}

static void event(event_t e) {
    e.time = plat_ticks();
    e.x = gwe_mouse.x;
    e.y = gwe_mouse.y;
    if (e.vk) now_down[e.vk] = e.down ? 3 : now_down[e.vk] & 2;
    event_t *last = &ring[(head - 1) % RING];
    if (e.mouse && !e.vk && !e.wheel && head != tail && last->mouse && !last->vk && !last->wheel) *last = e;
    else if (head - tail < RING) { ring[head % RING] = e; head++; }
    ce_input_waits = true;
}
static void move_to(int32_t x, int32_t y) {
    if (x >= cage.r) x = cage.r - 1;
    if (y >= cage.b) y = cage.b - 1;
    gwe_mouse.x = x < cage.l ? cage.l : x;
    gwe_mouse.y = y < cage.t ? cage.t : y;
    show_pointer();
}
static void press(u32 now) {
    static const uint8_t vk[3] = { VK_LBUTTON, VK_RBUTTON, VK_MBUTTON };
    for (u32 i = 0; i < 3; i++) if ((now ^ buttons) >> i & 1) event((event_t){ .mouse = true, .vk = vk[i], .down = now >> i & 1 });
    buttons = now;
}
void ce_input_key(u32 vk, bool down) { u32 p = lock(); event((event_t){ .vk = (uint8_t)vk, .down = down }); unlock(p); }
void ce_input_mouse_at(int32_t x, int32_t y, u32 now) {
    u32 p = lock();
    int32_t ox = gwe_mouse.x, oy = gwe_mouse.y;
    move_to(x, y);
    if (gwe_mouse.x != ox || gwe_mouse.y != oy) event((event_t){ .mouse = true });
    press(now);
    unlock(p);
}
void ce_input_mouse(int32_t dx, int32_t dy, int32_t wheel, u32 now) {
    ce_input_mouse_at(gwe_mouse.x + dx, gwe_mouse.y + dy, now);
    if (wheel) { u32 p = lock(); event((event_t){ .mouse = true, .wheel = (int16_t)wheel }); unlock(p); }
}
void gwe_cursor(u32 shape) {
    cursor = shape;
    show_pointer();
}
int32_t ce_ShowCursor(u32 show) { shown += show ? 1 : -1; gwe_cursor(cursor); return shown; }
u32 ce_SetCursorPos(int32_t x, int32_t y) { ce_input_mouse_at(x, y, buttons); return 1; }
u32 ce_GetCursorPos(u32 to) { *G(point_t, to) = (point_t){ gwe_mouse.x, gwe_mouse.y }; return 1; }
u32 ce_ClipCursor(u32 r) {
    rect_t all = gdi_screen_rect;
    if (r) rect_and(&all, &all, G(rect_t, r));
    if (rect_empty(&all)) all = gdi_screen_rect;
    cage = all;
    ce_SetCursorPos(gwe_mouse.x, gwe_mouse.y);
    return 1;
}
u32 ce_GetClipCursor(u32 to) { *G(rect_t, to) = cage; return 1; }

/* A program's own input */
void ce_keybd_event(u32 vk, u32 scan, u32 flags, u32 extra) {
    (void)scan; (void)extra;
    vk &= 255;
    if (vk - VK_SHIFT < 3) vk = VK_LSHIFT + (vk - VK_SHIFT) * 2;
    ce_input_key(vk, !(flags & 2));
}
void ce_mouse_event(u32 flags, int32_t dx, int32_t dy, int32_t data, u32 extra) {
    enum { MOVE = 1, WHEEL = 0x800, ABSOLUTE = 0x8000 };
    int32_t x = gwe_mouse.x, y = gwe_mouse.y;
    u32 b = buttons;
    (void)extra;
    if (flags & MOVE) {
        x = flags & ABSOLUTE ? (int32_t)((uint64_t)(u32)dx * (u32)gdi_screen.w >> 16) : x + dx;
        y = flags & ABSOLUTE ? (int32_t)((uint64_t)(u32)dy * (u32)gdi_screen.h >> 16) : y + dy;
    }
    for (u32 i = 0; i < 3; i++) { if (flags >> (1 + i * 2) & 1) b |= 1u << i; if (flags >> (2 + i * 2) & 1) b &= ~(1u << i); }
    ce_input_mouse_at(x, y, b);
    if (flags & WHEEL) ce_input_mouse(0, 0, data / 120, b);
}
u32 ce_SendInput(u32 n, u32 inputs, u32 size) {
    const u32 *p = G(const u32, inputs);
    if (size != 28) return fail(ERROR_INVALID_PARAMETER);
    for (u32 i = 0; i < n; i++, p += 7) {       /* { type, MOUSEINPUT or KEYBDINPUT } */
        if (p[0] == 0) ce_mouse_event(p[4], (int32_t)p[1], (int32_t)p[2], (int32_t)p[3], 0);
        else if (p[0] == 1) ce_keybd_event(p[1] & 0xffff, 0, p[2], 0);
    }
    return n;
}

/* ---- input: to messages ---- */

static uint8_t keys[256];                       /* as of the last message taken; bit 7: down, bit 0: toggled */
static struct { u32 h, vk, time; point_t at; } click;

bool gwe_key_down(u32 vk) { return keys[vk & 255] & 0x80; }
u32 ce_GetKeyState(u32 vk) { uint8_t k = keys[vk & 255]; return (k & 0x80 ? 0xffffff80 : 0) | (k & 1); }
u32 ce_GetAsyncKeyState(u32 vk) {
    plat_input_poll();
    vk &= 255;
    u32 p = lock(), k = now_down[vk];
    if (vk - VK_SHIFT < 3) for (u32 i = 0; i < 2; i++) { u32 one = VK_LSHIFT + (vk - VK_SHIFT) * 2 + i; k |= now_down[one]; now_down[one] &= 1; }
    now_down[vk] &= 1;
    unlock(p);
    return (k & 1 ? 0xffff8000 : 0) | k >> 1;
}
u32 ce_GetKeyboardStatus(void) { return 0xf; }  /* there is one, it is on, it has Enter and Escape and the letters */

static window_t *key_window(void) { return focus ? focus : active; }

/* From the ring to the queue of the thread whose window it is */
static void distribute(void) {
    plat_input_poll();
    while (tail != head) {
        event_t e = ring[tail % RING];
        __asm__ volatile("dmb" ::: "memory");
        tail++;
        window_t *w = !e.mouse || e.wheel ? key_window() : capture ? capture : window_at(e.x, e.y);
        if (e.mouse && !e.wheel && shell_bar && shell_mouse(w == shell_bar, e.vk, e.down, e.x, e.y)) { if (e.vk) keys[e.vk] = e.down ? 0x80 : 0; pointer_over(w); continue; }
        queue_t *q = w && w->thread ? queue_of(w->thread) : NULL;
        if (!q) {                               /* nobody's; but it is up or down from now on */
            if (e.vk) keys[e.vk] = e.down ? 0x80 : 0;
            continue;
        }
        msg_t m = { .message = !e.mouse ? WM_KEYDOWN : e.wheel ? WM_MOUSEWHEEL : e.vk ? WM_LBUTTONDOWN : WM_MOUSEMOVE,
                    .wparam = e.wheel ? (u32)e.wheel * 120 << 16 : e.vk, .lparam = e.down, .time = e.time, .pt = { e.x, e.y } };
        msg_t *last = q->input.n ? &q->input.m[q->input.n - 1] : NULL;
        if (m.message == WM_MOUSEMOVE && last && last->message == WM_MOUSEMOVE) *last = m;
        else append(&q->input, &m);
        if (q->thread != ce_thread_self()) wake(q);
    }
}

typedef struct { u32 h, lo, hi; } filter_t;
static bool wanted(const filter_t *f, u32 h, u32 message) {
    if ((f->lo || f->hi) && (message < f->lo || message > f->hi)) return false;
    if (!f->h) return true;
    if (f->h == ~0u) return !h;
    if (f->h == h) return true;
    window_t *w = h ? window_of(h) : NULL, *top = w ? window_of(f->h) : NULL;
    return top && window_inside(w, top);
}

/* 1: a message; 0: not wanted now; -1: nobody's any more, or another thread's */
static int mouse_message(queue_t *q, const msg_t *e, msg_t *m, const filter_t *f, bool remove) {
    u32 vk = e->message == WM_LBUTTONDOWN ? e->wparam : 0, hit = HTCLIENT;
    bool down = e->lparam;
    if (vk && remove) keys[vk] = down ? 0x80 : 0;
    window_t *w = capture ? capture : window_at(e->pt.x, e->pt.y);
    pointer_over(w);
    if (!w || !w->thread || window_root(w)->style & WS_DISABLED) return -1;
    if (w->thread != q->thread) {
        queue_t *o = queue_of(w->thread);
        if (o && append(&o->input, e)) wake(o);
        return -1;
    }
    u32 h = w->h;
    if (!capture) {
        hit = gwe_send(h, WM_NCHITTEST, 0, two_words(e->pt.x, e->pt.y));
        if (!(w = window_of(h))) return -1;
        while (hit == (u32)HTTRANSPARENT && w->parent != desktop && w->parent->thread == q->thread) {     /* what is under it */
            h = w->parent->h;
            hit = gwe_send(h, WM_NCHITTEST, 0, two_words(e->pt.x, e->pt.y));
            if (!(w = window_of(h))) return -1;
        }
        if (hit == (u32)HTTRANSPARENT) hit = HTCLIENT;
    }
    u32 message = WM_MOUSEMOVE, i = vk == VK_MBUTTON ? 2 : vk - 1;
    if (vk) {
        message = (down ? WM_LBUTTONDOWN : WM_LBUTTONUP) + i * 3;
        int32_t dx = e->pt.x - click.at.x, dy = e->pt.y - click.at.y;
        if (down && w->cls->style & CS_DBLCLKS && click.h == h && click.vk == vk && e->time - click.time <= 500 && dx * dx <= 16 && dy * dy <= 16) message = WM_LBUTTONDBLCLK + i * 3;
    }
    m->hwnd = h;
    m->time = e->time;
    m->pt = e->pt;
    if (hit == HTCLIENT) {
        m->message = message;
        m->wparam = (gwe_key_down(VK_LBUTTON) ? 1 : 0) | (gwe_key_down(VK_RBUTTON) ? 2 : 0) | (gwe_key_down(VK_SHIFT) ? 4 : 0) | (gwe_key_down(VK_CONTROL) ? 8 : 0) | (gwe_key_down(VK_MBUTTON) ? 16 : 0);
        m->lparam = two_words(e->pt.x - w->client.l, e->pt.y - w->client.t);
    } else {
        m->message = message - WM_MOUSEMOVE + WM_NCLBUTTONDOWN - 1;
        m->wparam = hit;
        m->lparam = two_words(e->pt.x, e->pt.y);
    }
    if (!wanted(f, h, m->message)) return 0;
    if (!remove) return 1;
    if (vk && down) {
        click.h = message == WM_LBUTTONDBLCLK + i * 3 ? 0 : h;
        click.vk = vk;
        click.time = e->time;
        click.at = e->pt;
        window_t *top = window_root(w);
        if (top != active && !(top->ex & WS_EX_NOACTIVATE)) window_activate(top->h, 2);
    }
    if (!capture && window_of(h)) gwe_send(h, WM_SETCURSOR, h, two_words((int32_t)hit, (int32_t)message));
    return window_of(h) ? 1 : -1;
}
static int key_message(queue_t *q, const msg_t *e, msg_t *m, const filter_t *f, bool remove) {
    window_t *w = key_window();
    if (!w || w->thread != q->thread) {
        queue_t *o = w ? queue_of(w->thread) : NULL;
        if (o && append(&o->input, e)) wake(o);
        return -1;
    }
    m->hwnd = w->h;
    m->time = e->time;
    m->pt = e->pt;
    if (e->message == WM_MOUSEWHEEL) {
        m->message = WM_MOUSEWHEEL;
        m->wparam = e->wparam;
        m->lparam = two_words(e->pt.x, e->pt.y);
        return wanted(f, w->h, m->message);
    }
    u32 vk = e->wparam, one = vk;
    if (vk - VK_LSHIFT < 6) one = VK_SHIFT + (vk - VK_LSHIFT) / 2;
    bool down = e->lparam, was = keys[vk] & 0x80, alt = gwe_key_down(VK_MENU) || one == VK_MENU;
    bool extended = vk - 0x21 < 14 || vk == 0xa3 || vk == 0xa5 || vk == 0x6f;
    m->message = (alt && !gwe_key_down(VK_CONTROL) ? WM_SYSKEYDOWN : WM_KEYDOWN) + !down;
    m->wparam = one;
    m->lparam = 1 | (u32)extended << 24 | (u32)alt << 29 | (u32)was << 30 | (u32)!down << 31;
    if (!wanted(f, w->h, m->message)) return 0;
    if (remove) {
        keys[vk] = (uint8_t)((down ? 0x80 : 0) | ((keys[vk] ^ (down && !was)) & 1));
        if (one != vk) keys[one] = (uint8_t)((keys[vk ^ 1] | keys[vk]) & 0x80);         /* the left one or the right one */
    }
    return 1;
}
static bool input(queue_t *q, msg_t *m, const filter_t *f, bool remove) {
    for (u32 i = 0; i < q->input.n;) {
        msg_t e = q->input.m[i];
        take_out(&q->input, i);                 /* the program is called meanwhile, and may look too */
        int r = e.message == WM_KEYDOWN || e.message == WM_MOUSEWHEEL ? key_message(q, &e, m, f, remove) : mouse_message(q, &e, m, f, remove);
        if (r == 0 || (r > 0 && !remove)) { put_back(&q->input, i, &e); i++; }
        if (r > 0) return true;
    }
    return false;
}

/* ---- timers ---- */

u32 ce_KillTimer(u32 h, u32 id) {
    for (queue_t *q = queues; q; q = q->next) for (timer_t **p = &q->timers, *t; (t = *p); p = &t->next)
        if (t->h == h && t->id == id) { *p = t->next; plat_free(t); return 1; }
    return fail(ERROR_INVALID_PARAMETER);
}
u32 ce_SetTimer(u32 h, u32 id, u32 ms, u32 proc) {
    static u32 last_id;
    window_t *w = h ? window_of(h) : NULL;
    if (h && !w) return 0;
    queue_t *q = w ? queue_of(w->thread) : mine();
    if (!q) return 0;
    if (h) { u32 e = ce_last_error; ce_KillTimer(h, id); ce_last_error = e; }
    else id = ++last_id;
    timer_t *t = plat_alloc(sizeof *t, 8), **p = &q->timers;
    if (!t) return fail(ERROR_NOT_ENOUGH_MEMORY);
    if (!ms) ms = 1;
    *t = (timer_t){ .h = h, .id = id, .proc = proc, .ms = ms, .due = plat_ticks() + ms };
    while (*p) p = &(*p)->next;
    *p = t;
    wake(q);                                    /* it may wait longer than that */
    return id ? id : 1;
}
static timer_t *due(queue_t *q, const filter_t *f) {
    u32 now = plat_ticks();
    timer_t *best = NULL;
    for (timer_t *t = q->timers; t; t = t->next)
        if ((int32_t)(now - t->due) >= 0 && (!best || (int32_t)(t->due - best->due) < 0) && (!f || wanted(f, t->h, WM_TIMER))) best = t;
    return best;
}

/* ---- to get a message ---- */

static bool next(queue_t *q, msg_t *m, const filter_t *f, bool remove) {
    q->fresh = false;
    serve(q);
    distribute();
    caret_blink();
    pointer_again();
    for (u32 i = 0; i < q->posted.n; i++) if (wanted(f, q->posted.m[i].hwnd, q->posted.m[i].message)) {
        *m = q->posted.m[i];
        if (remove) take_out(&q->posted, i);
        if (remove && m->message == WM_CLOSE && m->wparam == LAUNCH_CLOSE) { m->wparam = 0; launch_closes(); }
        return true;
    }
    *m = (msg_t){ .time = plat_ticks(), .pt = { gwe_mouse.x, gwe_mouse.y } };
    if (q->quit) {
        m->message = WM_QUIT;
        m->wparam = q->code;
        if (remove) q->quit = false;
        return true;
    }
    if (input(q, m, f, remove)) return true;
    window_t *w = window_to_paint(q->thread);
    *m = (msg_t){ .time = plat_ticks(), .pt = { gwe_mouse.x, gwe_mouse.y } };
    if (w && wanted(f, w->h, WM_PAINT)) {
        m->hwnd = w->h;
        m->message = WM_PAINT;
        return true;
    }
    timer_t *t = due(q, f);
    if (!t) return false;
    m->hwnd = t->h;
    m->message = WM_TIMER;
    m->wparam = t->id;
    m->lparam = t->proc;
    if (remove && (int32_t)((t->due += t->ms) - m->time) < 0) t->due = m->time + t->ms;
    return true;
}
/* How long to wait for one: until a timer is due */
static u32 patience(queue_t *q, u32 ms) {
    u32 now = plat_ticks(), blink = caret_blink();
    if (ms > plat_input_wait) ms = plat_input_wait;
    if (ms > blink) ms = blink;
    for (timer_t *t = q->timers; t; t = t->next) {
        int32_t left = (int32_t)(t->due - now);
        if (left <= 0) return 0;
        if ((u32)left < ms) ms = (u32)left - 1;
    }
    return ms;
}
static void nap(queue_t *q, u32 ms) { if (!q->fresh && tail == head) ce_wait_or_message(0, 0, patience(q, ms)); }
static void taken(queue_t *q, const msg_t *m) { q->time = m->time; q->at = m->pt; }

u32 ce_GetMessageW(u32 to, u32 h, u32 lo, u32 hi) {
    queue_t *q = mine();
    filter_t f = { h, lo, hi };
    msg_t m;
    if (!q || (h && h != ~0u && !window_of(h))) return ~0u;
    while (!next(q, &m, &f, true)) nap(q, FOREVER);
    taken(q, &m);
    *G(msg_t, to) = m;
    return m.message != WM_QUIT;
}
u32 ce_PeekMessageW(u32 to, u32 h, u32 lo, u32 hi, u32 flags) {
    queue_t *q = mine();
    filter_t f = { h, lo, hi };
    msg_t m;
    if (!q || !next(q, &m, &f, flags & 1)) return 0;
    taken(q, &m);
    *G(msg_t, to) = m;
    return 1;
}
u32 ce_GetMessagePos(void) { queue_t *q = mine(); return q ? two_words(q->at.x, q->at.y) : 0; }
u32 ce_GetMessageTime(void) { queue_t *q = mine(); return q ? q->time : 0; }

static u32 status(queue_t *q) {
    enum { QS_KEY = 1, QS_MOUSEMOVE = 2, QS_MOUSEBUTTON = 4, QS_POSTMESSAGE = 8, QS_TIMER = 16, QS_PAINT = 32, QS_SENDMESSAGE = 64 };
    distribute();
    u32 s = (q->posted.n || q->quit ? QS_POSTMESSAGE : 0) | (q->sent ? QS_SENDMESSAGE : 0) | (due(q, NULL) ? QS_TIMER : 0) | (window_needs_paint(q->thread) ? QS_PAINT : 0);
    for (u32 i = 0; i < q->input.n; i++) { u32 m = q->input.m[i].message; s |= m == WM_KEYDOWN ? QS_KEY : m == WM_MOUSEMOVE ? QS_MOUSEMOVE : QS_MOUSEBUTTON; }
    return s;
}
u32 ce_GetQueueStatus(u32 mask) { queue_t *q = mine(); u32 s = q ? status(q) & mask : 0; return s | s << 16; }
u32 ce_MsgWaitForMultipleObjectsEx(u32 n, u32 handles, u32 ms, u32 mask, u32 flags) {
    queue_t *q = mine();
    u32 start = plat_ticks();
    (void)flags;
    if (!q) return ~0u;
    for (;;) {
        q->fresh = false;
        serve(q);
        if (status(q) & mask) return n;
        u32 spent = plat_ticks() - start, left = ms == ~0u ? ms : spent < ms ? ms - spent : 0;
        u32 r = ce_wait_or_message(n, handles, q->fresh ? 0 : patience(q, left));
        if (r != n && (r != WAIT_TIMEOUT || !left)) return r;
    }
}

/* ---- to send and to post ---- */

bool gwe_post(u32 h, u32 message, u32 wparam, u32 lparam) {
    window_t *w = window_of(h);
    queue_t *q = w && w->thread ? queue_of(w->thread) : NULL;
    msg_t m = { h, message, wparam, lparam, plat_ticks(), { gwe_mouse.x, gwe_mouse.y } };
    if (!q) return false;
    if (!append(&q->posted, &m)) return fail(ERROR_NOT_ENOUGH_MEMORY);
    wake(q);
    return true;
}
u32 ce_PostThreadMessageW(u32 thread, u32 message, u32 wparam, u32 lparam) {
    queue_t *q = queue_of(thread);
    msg_t m = { 0, message, wparam, lparam, plat_ticks(), { gwe_mouse.x, gwe_mouse.y } };
    if (!q) return fail(ERROR_INVALID_THREAD_ID);
    if (!append(&q->posted, &m)) return fail(ERROR_NOT_ENOUGH_MEMORY);
    wake(q);
    return 1;
}
void ce_PostQuitMessage(u32 code) { queue_t *q = mine(); if (q) { q->quit = true; q->code = code; } }

u32 gwe_send(u32 h, u32 message, u32 wparam, u32 lparam) {
    window_t *w = window_of(h);
    if (!w || !w->thread) return 0;
    if (w->thread == ce_thread_self()) return (u32)xlat_call(h, message, wparam, lparam, w->proc);
    queue_t *to = queue_of(w->thread), *me = mine();
    sent_t *s = to && me ? plat_alloc(sizeof *s, 8) : NULL, **p;
    if (!s) return 0;
    *s = (sent_t){ .h = h, .message = message, .wparam = wparam, .lparam = lparam, .sender = me->thread };
    for (p = &to->sent; *p; p = &(*p)->next) { }
    *p = s;
    wake(to);
    for (;;) {                                  /* that thread may send something to this one meanwhile */
        me->fresh = false;
        if (s->done) break;
        serve(me);
        if (!s->done && !me->fresh) ce_wait_or_message(0, 0, FOREVER);
    }
    me->fresh = true;                           /* what else came was not looked at */
    u32 r = s->result;
    plat_free(s);
    return r;
}
static u32 all_windows(u32 *h, u32 cap) { u32 n = 0; for (window_t *w = desktop ? desktop->child : NULL; w && n < cap; w = w->next) h[n++] = w->h; return n; }
u32 ce_SendMessageW(u32 h, u32 message, u32 wparam, u32 lparam) {
    if (h != HWND_BROADCAST) return gwe_send(h, message, wparam, lparam);
    u32 all[32], n = all_windows(all, 32);
    for (u32 i = 0; i < n; i++) if (window_of(all[i])) gwe_send(all[i], message, wparam, lparam);
    return 1;
}
u32 ce_SendMessageTimeout(u32 h, u32 message, u32 wparam, u32 lparam, u32 flags, u32 ms, u32 result) {
    (void)flags; (void)ms;
    u32 r = ce_SendMessageW(h, message, wparam, lparam);
    if (result) *G(u32, result) = r;
    return 1;
}
u32 ce_PostMessageW(u32 h, u32 message, u32 wparam, u32 lparam) {
    if (!h) return ce_PostThreadMessageW(ce_thread_self(), message, wparam, lparam);
    if (h != HWND_BROADCAST) return gwe_post(h, message, wparam, lparam);
    u32 all[32], n = all_windows(all, 32);
    for (u32 i = 0; i < n; i++) gwe_post(all[i], message, wparam, lparam);
    return 1;
}
u32 ce_SendNotifyMessageW(u32 h, u32 message, u32 wparam, u32 lparam) {
    window_t *w = h == HWND_BROADCAST ? NULL : window_of(h);
    if (w && w->thread == ce_thread_self()) { gwe_send(h, message, wparam, lparam); return 1; }
    return ce_PostMessageW(h, message, wparam, lparam);
}
u32 ce_InSendMessage(void) { queue_t *q = mine(); return q && q->serving; }
u32 ce_CallWindowProcW(u32 proc, u32 h, u32 message, u32 wparam, u32 lparam) { return (u32)xlat_call(h, message, wparam, lparam, proc); }
u32 ce_DispatchMessageW(u32 msg) {
    msg_t m = *G(msg_t, msg);
    if (m.message == WM_TIMER && m.lparam) { xlat_call(m.hwnd, m.message, m.wparam, plat_ticks(), m.lparam); return 0; }
    window_t *w = m.hwnd ? window_of(m.hwnd) : NULL;
    return w && w->thread ? (u32)xlat_call(m.hwnd, m.message, m.wparam, m.lparam, w->proc) : 0;
}

/* ---- keys to characters: the US layout ---- */

static u32 character(u32 vk, bool shift, bool caps) {
    static const char digits[] = ")!@#$%^&*(", pad[] = "0123456789*+,-./";
    static const struct { uint8_t vk; char plain, shifted; } more[] = { { 0xba, ';', ':' }, { 0xbb, '=', '+' }, { 0xbc, ',', '<' }, { 0xbd, '-', '_' },
        { 0xbe, '.', '>' }, { 0xbf, '/', '?' }, { 0xc0, '`', '~' }, { 0xdb, '[', '{' }, { 0xdc, '\\', '|' }, { 0xdd, ']', '}' }, { 0xde, '\'', '"' }, { 0xe2, '\\', '|' } };
    if (vk - 'A' < 26) return vk + (shift != caps ? 0 : 32);
    if (vk - '0' < 10) return shift ? (u32)digits[vk - '0'] : vk;
    if (vk - 0x60 < 16) return (u32)pad[vk - 0x60];
    if (vk == ' ' || vk == 8 || vk == 9 || vk == 13 || vk == 27) return vk;
    for (u32 i = 0; i < sizeof more / sizeof *more; i++) if (more[i].vk == vk) return (u32)(shift ? more[i].shifted : more[i].plain);
    return 0;
}
u32 ce_TranslateMessage(u32 msg) {
    const msg_t *m = G(msg_t, msg);
    if (m->message - WM_KEYDOWN > 1 && m->message - WM_SYSKEYDOWN > 1) return 0;
    if (m->message != WM_KEYDOWN && m->message != WM_SYSKEYDOWN) return 1;
    bool ctrl = gwe_key_down(VK_CONTROL);
    u32 c = character(m->wparam, gwe_key_down(VK_SHIFT), keys[VK_CAPITAL] & 1);
    if (ctrl) c = m->wparam - 'A' < 26 ? m->wparam - 64 : m->wparam == 0xdb ? 27 : m->wparam == 0xdc ? 28 : m->wparam == 0xdd ? 29 : m->wparam == 13 ? 10 : c == ' ' ? c : 0;
    if (c) gwe_post(m->hwnd, m->message - WM_KEYDOWN + WM_CHAR, c, m->lparam);
    return 1;
}
u32 ce_MapVirtualKeyW(u32 vk, u32 how) {
    u32 c = how == 2 ? character(vk, false, false) : 0;
    return how == 2 ? c - 'a' < 26 ? c - 32 : c : how ? 0 : vk;                         /* a scan code: the VK itself */
}

static WCHAR *names[64] CE_COLD_BSS;
u32 ce_RegisterWindowMessageW(u32 name) {
    const WCHAR *s = G(const WCHAR, name);
    u32 i = 0, bytes = (ce_wide_length(s) + 1) * sizeof *s;
    for (; i < 64 && names[i]; i++) if (!ce_wide_compare(names[i], s, ~0u)) return 0xc000 + i;
    if (i == 64 || !(names[i] = plat_alloc(bytes, 8))) return fail(ERROR_NOT_ENOUGH_MEMORY);
    memcpy(names[i], s, bytes);
    return 0xc000 + i;
}
u32 ce_GetClipboardFormatNameW(u32 format, u32 to, int32_t cap) {
    const WCHAR *s = format - 0xc000 < 64 ? names[format - 0xc000] : NULL;
    int32_t n = 0;
    if (!s || cap < 1) return fail(ERROR_INVALID_PARAMETER);
    for (; s[n] && n < cap - 1; n++) G(WCHAR, to)[n] = s[n];
    G(WCHAR, to)[n] = 0;
    return (u32)n;
}
/* Atoms: numbers for names, from 0xd000 on; each is there until it has been deleted as often as added */
static struct { WCHAR *name; u32 users; } atoms[64] CE_COLD_BSS;
static u32 atom_of(u32 name) {
    if (!(name >> 16)) return name;
    for (u32 i = 0; i < 64; i++) if (atoms[i].name && !ce_wide_compare(atoms[i].name, G(const WCHAR, name), ~0u)) return 0xd000 + i;
    return fail(2);                             /* ERROR_FILE_NOT_FOUND */
}
u32 ce_GlobalFindAtomW(u32 name) { return atom_of(name); }
u32 ce_GlobalAddAtomW(u32 name) {
    u32 a = atom_of(name), i = 0, bytes;
    if (a) { if (a >= 0xd000) atoms[a - 0xd000].users++; return a; }
    while (i < 64 && atoms[i].name) i++;
    bytes = (ce_wide_length(G(const WCHAR, name)) + 1) * 2;
    if (i == 64 || !(atoms[i].name = plat_alloc(bytes, 8))) return fail(ERROR_NOT_ENOUGH_MEMORY);
    memcpy(atoms[i].name, G(const WCHAR, name), bytes);
    atoms[i].users = 1;
    return 0xd000 + i;
}
u32 ce_GlobalDeleteAtom(u32 a) {
    if (a - 0xd000 < 64 && atoms[a - 0xd000].name && !--atoms[a - 0xd000].users) { plat_free(atoms[a - 0xd000].name); atoms[a - 0xd000].name = NULL; }
    return 0;
}
u32 ce_GetDoubleClickTime(void) { return 500; }

/* ---- what ends ---- */

void message_window_gone(u32 h) {
    if (click.h == h) click.h = 0;
    if (painter == h) gwe_painter(0);
    for (queue_t *q = queues; q; q = q->next) {
        for (u32 i = 0; i < q->posted.n;) if (q->posted.m[i].hwnd == h) take_out(&q->posted, i); else i++;
        for (timer_t **p = &q->timers, *t; (t = *p);) if (t->h == h) { *p = t->next; plat_free(t); } else p = &t->next;
        for (sent_t **p = &q->sent, *s; (s = *p);) if (s->h == h) { *p = s->next; finished(s, 0); } else p = &s->next;
    }
}
void messages_thread_ends(u32 thread) {
    queue_t *q = NULL;
    for (queue_t **p = &queues; *p; p = &(*p)->next) if ((*p)->thread == thread) { q = *p; *p = q->next; break; }
    for (queue_t *o = queues; o; o = o->next) { /* what it has sent and does not wait for now */
        for (sent_t **p = &o->sent, *s; (s = *p);) if (s->sender == thread) { *p = s->next; plat_free(s); } else p = &s->next;
        for (sent_t *s = o->serving; s; s = s->next) if (s->sender == thread) s->sender = 0;
    }
    if (!q) return;
    ce_thread_data_t *d = ce_thread_data(thread);
    if (d) d->queue = NULL;
    for (sent_t *s; (s = q->sent);) { q->sent = s->next; finished(s, 0); }
    for (sent_t *s; (s = q->serving);) { q->serving = s->next; finished(s, 0); }
    for (timer_t *t; (t = q->timers);) { q->timers = t->next; plat_free(t); }
    if (q->posted.m) plat_free(q->posted.m);
    if (q->input.m) plat_free(q->input.m);
    plat_free(q);
}

void messages_init(void) {                      /* there is a screen now */
    u32 p = lock();
    head = tail = buttons = 0;
    shown = 0;
    painter = 0;
    over_painter = false;
    memset(keys, 0, sizeof keys);
    for (u32 i = 0; i < 256; i++) now_down[i] = 0;
    memset(&click, 0, sizeof click);
    cage = gdi_screen_rect;
    gwe_mouse.x = cage.r / 2;
    gwe_mouse.y = cage.b / 2;
    unlock(p);
}
void messages_end(void) {                       /* the memory goes with the program's */
    queues = NULL;
    memset(names, 0, sizeof names);
    memset(atoms, 0, sizeof atoms);
}
