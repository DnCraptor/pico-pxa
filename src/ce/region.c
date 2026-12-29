/*
 * pico-pxa: rectangles and regions: flat lists of rectangles that do not overlap, as in WINN
 * (murm386, apps/win/core/region.c). A window system's regions have a few dozen, so operations on
 * all pairs are fine.
 * SPDX-License-Identifier: MIT
 */
#include <string.h>

#include "gwe.h"

typedef uint32_t u32;

bool rect_empty(const rect_t *r) { return r->l >= r->r || r->t >= r->b; }
bool rect_and(rect_t *to, const rect_t *a, const rect_t *b) {
    rect_t x = { a->l > b->l ? a->l : b->l, a->t > b->t ? a->t : b->t, a->r < b->r ? a->r : b->r, a->b < b->b ? a->b : b->b };
    bool any = !rect_empty(&x);
    *to = any ? x : (rect_t){ 0 };
    return any;
}
void rect_or(rect_t *to, const rect_t *a, const rect_t *b) {
    if (rect_empty(a)) { *to = rect_empty(b) ? (rect_t){ 0 } : *b; return; }
    if (rect_empty(b)) { *to = *a; return; }
    *to = (rect_t){ a->l < b->l ? a->l : b->l, a->t < b->t ? a->t : b->t, a->r > b->r ? a->r : b->r, a->b > b->b ? a->b : b->b };
}
bool rect_has(const rect_t *r, int32_t x, int32_t y) { return x >= r->l && x < r->r && y >= r->t && y < r->b; }
rect_t rect_moved(const rect_t *r, int32_t dx, int32_t dy) { return (rect_t){ r->l + dx, r->t + dy, r->r + dx, r->b + dy }; }

static bool room(region_t *g, u32 n) {
    if (n <= g->room) return true;
    u32 want = g->room ? g->room : 4;
    while (want < n) want *= 2;
    rect_t *r = plat_alloc(want * sizeof *r, 8);
    if (!r) return false;                       /* a part is missing then: nothing worse */
    if (g->n) memcpy(r, g->r, g->n * sizeof *r);
    if (g->r) plat_free(g->r);
    g->r = r;
    g->room = want;
    return true;
}
static void push(region_t *g, int32_t l, int32_t t, int32_t r, int32_t b) {
    if (l < r && t < b && room(g, g->n + 1)) g->r[g->n++] = (rect_t){ l, t, r, b };
}
/* Joins those that share a whole edge, and finds the box */
static void finish(region_t *g) {
    for (bool again = g->n > 1; again;) {
        again = false;
        for (u32 i = 0; i < g->n; i++) for (u32 j = i + 1; j < g->n; j++) {
            rect_t *a = &g->r[i], *b = &g->r[j];
            if (a->l == b->l && a->r == b->r && (a->b == b->t || b->b == a->t)) { if (a->b == b->t) a->b = b->b; else a->t = b->t; }
            else if (a->t == b->t && a->b == b->b && (a->r == b->l || b->r == a->l)) { if (a->r == b->l) a->r = b->r; else a->l = b->l; }
            else continue;
            g->r[j--] = g->r[--g->n];
            again = true;
        }
    }
    g->box = (rect_t){ 0 };
    for (u32 i = 0; i < g->n; i++) rect_or(&g->box, &g->box, &g->r[i]);
}
static void push_without(region_t *g, const rect_t *a, const rect_t *b) {
    rect_t x;
    if (!rect_and(&x, a, b)) { push(g, a->l, a->t, a->r, a->b); return; }
    push(g, a->l, a->t, a->r, x.t);
    push(g, a->l, x.t, x.l, x.b);
    push(g, x.r, x.t, a->r, x.b);
    push(g, a->l, x.b, a->r, a->b);
}

void region_free(region_t *g) {
    if (g->r) plat_free(g->r);
    *g = (region_t){ 0 };
}
void region_set(region_t *g, const rect_t *r) {
    g->n = 0;
    push(g, r->l, r->t, r->r, r->b);
    finish(g);
}
void region_copy(region_t *to, const region_t *from) {
    if (to == from) return;
    to->n = 0;
    if (room(to, from->n)) {
        if (from->n) memcpy(to->r, from->r, from->n * sizeof *to->r);
        to->n = from->n;
    }
    to->box = to->n ? from->box : (rect_t){ 0 };
}

static void without(region_t *g, const rect_t *r) {
    rect_t x;
    if (!rect_and(&x, &g->box, r)) return;
    region_t t = { 0 };
    for (u32 i = 0; i < g->n; i++) push_without(&t, &g->r[i], r);
    region_free(g);
    *g = t;
    finish(g);
}
void region_rect(region_t *g, const rect_t *r, u32 how) {
    region_t one = { .box = *r, .r = (rect_t *)r, .n = !rect_empty(r) };
    if (how == RGN_DIFF) without(g, r);
    else if (how == RGN_COPY) region_set(g, r);
    else region_combine(g, g, &one, how);
}

void region_combine(region_t *to, const region_t *a, const region_t *b, u32 how) {
    region_t t = { 0 };
    switch (how) {
    case RGN_AND:
        for (u32 i = 0; i < a->n; i++) for (u32 j = 0; j < b->n; j++) {
            rect_t x;
            if (rect_and(&x, &a->r[i], &b->r[j])) push(&t, x.l, x.t, x.r, x.b);
        }
        finish(&t);
        break;
    case RGN_DIFF:
        region_copy(&t, a);
        for (u32 j = 0; j < b->n && t.n; j++) without(&t, &b->r[j]);
        break;
    case RGN_OR:
        region_copy(&t, a);                     /* then the part of b that is not in a */
        for (u32 j = 0; j < b->n; j++) {
            region_t part = { 0 };
            region_set(&part, &b->r[j]);
            for (u32 i = 0; i < a->n && part.n; i++) without(&part, &a->r[i]);
            for (u32 i = 0; i < part.n; i++) push(&t, part.r[i].l, part.r[i].t, part.r[i].r, part.r[i].b);
            region_free(&part);
        }
        finish(&t);
        break;
    case RGN_XOR: {
        region_t u = { 0 };
        region_combine(&t, a, b, RGN_DIFF);
        region_combine(&u, b, a, RGN_DIFF);
        for (u32 i = 0; i < u.n; i++) push(&t, u.r[i].l, u.r[i].t, u.r[i].r, u.r[i].b);
        finish(&t);
        region_free(&u);
        break;
    }
    default: region_copy(&t, a); break;
    }
    region_free(to);
    *to = t;
}
void region_move(region_t *g, int32_t dx, int32_t dy) {
    for (u32 i = 0; i < g->n; i++) g->r[i] = rect_moved(&g->r[i], dx, dy);
    if (g->n) g->box = rect_moved(&g->box, dx, dy);
}
u32 region_kind(const region_t *g) { return g->n < 2 ? g->n + 1 : 3; }
