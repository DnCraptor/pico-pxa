/*
 * pico-pxa: TLS 1.2 by Mbed TLS. See tls.h.
 * SPDX-License-Identifier: MIT
 *
 * The authorities are in flash, tools/roots.py: a certificate is read from there when a server's names it as its maker.
 */
#include <stdio.h>
#include <string.h>

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/platform.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/ssl.h"
#include "tls.h"

#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif
#ifndef TLS_ROOTS
#define TLS_ROOTS "src/net/roots.bin"           /* from where the compiler runs */
#endif
__asm__(".pushsection .rodata.tls_roots,\"a\",%progbits\n .balign 4\ntls_roots:\n .incbin \"" TLS_ROOTS "\"\n .popsection\n");
extern const uint8_t tls_roots[];

enum { RING = 16384 };
typedef struct {
    net_sock_t s;                               /* the first */
    net_sock_t *link;
    uint32_t forgive, wrong;
    char word[56];
    mbedtls_ssl_config config;
    mbedtls_ssl_context ssl;
    mbedtls_ctr_drbg_context random;
    uint8_t ring[RING];
} tls_t;
struct tls_session { mbedtls_ssl_session s; };
static mbedtls_x509_crt *own CE_COLD_BSS;       /* what tls_trust() was given */

/* ---- the platform ---- */

long long tls_time(long long *t) { const long long now = tls_utc(); if (t) *t = now; return now; }
mbedtls_ms_time_t mbedtls_ms_time(void) { return net_ms(); }
struct tm *mbedtls_platform_gmtime_r(const mbedtls_time_t *t, struct tm *to) {
    const uint32_t seconds = (uint32_t)*t, days = seconds / 86400, rest = seconds % 86400;
    const uint32_t z = days + 719468, era = z / 146097, d = z % 146097, y = (d - d / 1460 + d / 36524 - d / 146096) / 365;
    const uint32_t of_year = d - (365 * y + y / 4 - y / 100), m = (5 * of_year + 2) / 153;     /* a year from March on */
    *to = (struct tm){ .tm_sec = (int)(rest % 60), .tm_min = (int)(rest / 60 % 60), .tm_hour = (int)(rest / 3600), .tm_mday = (int)(of_year - (153 * m + 2) / 5 + 1),
                       .tm_mon = (int)(m < 10 ? m + 2 : m - 10), .tm_year = (int)(y + era * 400 + (m >= 10) - 1900) };
    return to;
}
static int noise(void *p, unsigned char *to, size_t n) {        /* what the generator begins with */
    (void)p;
    for (uint32_t r; n; to += n < 4 ? n : 4, n -= n < 4 ? n : 4) { r = net_random(); memcpy(to, &r, n < 4 ? n : 4); }
    return 0;
}

/* ---- whom to trust ---- */

uint32_t tls_trust(const char *pem, uint32_t n) {               /* pem[n] is 0 */
    if (!own && (own = tls_calloc(1, sizeof *own))) mbedtls_x509_crt_init(own);
    if (own) mbedtls_x509_crt_parse(own, (const unsigned char *)pem, n + 1);
    uint32_t k = 0;
    for (const mbedtls_x509_crt *c = own; c && c->raw.p; c = c->next) k++;
    return k;
}
void tls_forget(void) { own = NULL; }

static int add(mbedtls_x509_crt **list, const uint8_t *der, uint32_t n) {
    mbedtls_x509_crt *c = tls_calloc(1, sizeof *c);
    if (!c) return MBEDTLS_ERR_X509_ALLOC_FAILED;
    mbedtls_x509_crt_init(c);
    if (mbedtls_x509_crt_parse_der_nocopy(c, der, n)) { mbedtls_x509_crt_free(c); tls_free(c); return 0; }
    c->next = *list;
    *list = c;
    return 0;
}
static int makers(void *p, const mbedtls_x509_crt *child, mbedtls_x509_crt **list) {           /* those with the name of who made the child */
    const mbedtls_x509_buf *name = &child->issuer_raw;
    (void)p;
    *list = NULL;
    for (const mbedtls_x509_crt *c = own; c && c->raw.p; c = c->next)
        if (c->subject_raw.len == name->len && !memcmp(c->subject_raw.p, name->p, name->len) && add(list, c->raw.p, c->raw.len)) return MBEDTLS_ERR_X509_ALLOC_FAILED;
    for (const uint8_t *r = tls_roots;;) {
        uint16_t head[3];                       /* length, where the name is, its length */
        memcpy(head, r, sizeof head);
        if (!head[0]) return 0;
        r += sizeof head;
        if (head[2] == name->len && !memcmp(r + head[1], name->p, name->len) && add(list, r, head[0])) return MBEDTLS_ERR_X509_ALLOC_FAILED;
        r += head[0];
    }
}
static int judge(void *p, mbedtls_x509_crt *c, int depth, uint32_t *flags) {
    tls_t *t = p;
    (void)c;
    (void)depth;
    if (!net_time_known()) *flags &= ~(uint32_t)(MBEDTLS_X509_BADCERT_FUTURE | MBEDTLS_X509_BADCRL_FUTURE);     /* the clock is as old as the firmware */
    const uint32_t date = MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE, name = MBEDTLS_X509_BADCERT_CN_MISMATCH;
    if (t->forgive & TLS_DATE) *flags &= ~date;
    if (t->forgive & TLS_NAME) *flags &= ~name;
    if (t->forgive & TLS_AUTHORITY) *flags &= ~(uint32_t)MBEDTLS_X509_BADCERT_NOT_TRUSTED;
    t->wrong |= (*flags & date ? TLS_DATE : 0) | (*flags & name ? TLS_NAME : 0) | (*flags & ~(date | name) ? TLS_AUTHORITY : 0);
    return 0;
}

/* ---- the stream ---- */

static int link_send(void *p, const unsigned char *data, size_t n) {
    net_sock_t *l = p;
    if (l->stage == NET_FAILED) return MBEDTLS_ERR_SSL_CONN_EOF;
    const uint32_t k = net_send(l, data, n);
    return k ? (int)k : MBEDTLS_ERR_SSL_WANT_WRITE;
}
static int link_receive(void *p, unsigned char *to, size_t n) {
    net_sock_t *l = p;
    const uint32_t k = ring_get(&l->rx, to, n, false);
    return k ? (int)k : l->ended || l->stage == NET_FAILED ? 0 : MBEDTLS_ERR_SSL_WANT_READ;
}
static bool later(int e) { return e == MBEDTLS_ERR_SSL_WANT_READ || e == MBEDTLS_ERR_SSL_WANT_WRITE; }
static void failed(tls_t *t, int e) {
    const bool no = t->s.stage == NET_CONNECTING && (e == MBEDTLS_ERR_SSL_CONN_EOF || e == MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE);
    snprintf(t->word, sizeof t->word, "%s, error -0x%04x", no ? "it does not take our TLS 1.2" : "TLS", (unsigned)-e);
    net_fail(&t->s, NET_RESET);
}

net_sock_t *tls_open(net_sock_t *link, const char *host, uint32_t forgive, const tls_session_t *known) {
    tls_t *t = tls_calloc(1, sizeof *t);
    if (!t) return NULL;
    t->s.stage = NET_CONNECTING;
    t->s.stream = true;
    t->s.tls = true;
    t->s.link = -1;
    t->s.rx = (net_ring_t){ t->ring, RING, 0, 0 };
    t->link = link;
    t->forgive = forgive;
    mbedtls_ssl_init(&t->ssl);
    mbedtls_ssl_config_init(&t->config);
    mbedtls_ctr_drbg_init(&t->random);
    if (mbedtls_ctr_drbg_seed(&t->random, noise, NULL, NULL, 0) ||
        mbedtls_ssl_config_defaults(&t->config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT)) goto no;
    mbedtls_ssl_conf_rng(&t->config, mbedtls_ctr_drbg_random, &t->random);
    mbedtls_ssl_conf_authmode(&t->config, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_cb(&t->config, makers, NULL);
    mbedtls_ssl_conf_verify(&t->config, judge, t);
    if (mbedtls_ssl_setup(&t->ssl, &t->config) || mbedtls_ssl_set_hostname(&t->ssl, host)) goto no;
    if (known) mbedtls_ssl_set_session(&t->ssl, &known->s);
    mbedtls_ssl_set_bio(&t->ssl, link, link_send, link_receive, NULL);
    return &t->s;
no: t->link = NULL;
    tls_close(&t->s);
    return NULL;
}
int tls_shake(net_sock_t *s) {
    tls_t *t = (tls_t *)s;
    if (s->stage == NET_FAILED) return -1;
    const int e = mbedtls_ssl_is_handshake_over(&t->ssl) ? 0 : mbedtls_ssl_handshake_step(&t->ssl);
    if (e && !later(e)) { failed(t, e); return -1; }
    if (!mbedtls_ssl_is_handshake_over(&t->ssl)) return 0;
    s->stage = NET_OPEN;
    return 1;
}
uint32_t tls_wrong(const net_sock_t *s) { return ((const tls_t *)s)->wrong; }
const char *tls_word(const net_sock_t *s) { const tls_t *t = (const tls_t *)s; return *t->word ? t->word : mbedtls_ssl_get_ciphersuite(&t->ssl); }
uint32_t tls_bits(const net_sock_t *s) {
    const mbedtls_ssl_ciphersuite_t *c = mbedtls_ssl_ciphersuite_from_id(mbedtls_ssl_get_ciphersuite_id_from_ssl(&((const tls_t *)s)->ssl));
    return c ? mbedtls_ssl_ciphersuite_get_cipher_key_bitlen(c) : 0;
}

void tls_poll(net_sock_t *s) {
    tls_t *t = (tls_t *)s;
    while (s->stage == NET_OPEN && !s->ended && ring_room(&s->rx)) {
        const uint32_t at = s->rx.head & (RING - 1), room = ring_room(&s->rx), n = room < RING - at ? room : RING - at;
        const int k = mbedtls_ssl_read(&t->ssl, t->ring + at, n);
        if (k > 0) { s->rx.head += (uint32_t)k; continue; }
        if (later(k)) return;
        if (!k || k == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || k == MBEDTLS_ERR_SSL_CONN_EOF) {
            if (t->link->stage == NET_FAILED) net_fail(s, t->link->error);
            s->ended = true;                    /* many say no word of it: a length that is not reached tells */
        } else failed(t, k);
    }
}
uint32_t tls_send(net_sock_t *s, const void *data, uint32_t n) {
    tls_t *t = (tls_t *)s;
    if (s->stage != NET_OPEN) return 0;
    const int k = mbedtls_ssl_write(&t->ssl, data, n);
    if (k >= 0) return (uint32_t)k;
    if (!later(k)) failed(t, k);
    return 0;
}
void tls_close(net_sock_t *s) {
    tls_t *t = (tls_t *)s;
    if (t->link) {
        if (s->stage == NET_OPEN) mbedtls_ssl_close_notify(&t->ssl);
        net_close(t->link);
    }
    mbedtls_ssl_free(&t->ssl);
    mbedtls_ssl_config_free(&t->config);
    mbedtls_ctr_drbg_free(&t->random);
    mbedtls_platform_zeroize(t, sizeof *t);
    tls_free(t);
}

tls_session_t *tls_session(const net_sock_t *s) {
    tls_session_t *k = tls_calloc(1, sizeof *k);
    if (!k) return NULL;
    mbedtls_ssl_session_init(&k->s);
    if (mbedtls_ssl_get_session(&((const tls_t *)s)->ssl, &k->s)) { tls_session_free(k); return NULL; }
    return k;
}
void tls_session_free(tls_session_t *k) { if (k) { mbedtls_ssl_session_free(&k->s); tls_free(k); } }
