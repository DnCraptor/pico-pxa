/*
 * pico-pxa: TLS 1.2 over a stream of net.h, as its client.
 * SPDX-License-Identifier: MIT
 *
 * tls_open() takes a stream that is open and gives another one in its place: what comes is in its rx ring, in the
 * clear, after tls_poll(); stage and ended are as with any. It is not in net.c's list, and tls_send() and tls_close()
 * are for it in place of net_send() and net_close(). The arithmetic of a handshake is long, and is done in tls_shake():
 * by one who calls, never in net_poll().
 */
#ifndef TLS_H
#define TLS_H

#include "net.h"

enum { TLS_DATE = 1, TLS_NAME = 2, TLS_AUTHORITY = 4 };         /* what is wrong with the server's certificate */
typedef struct tls_session tls_session_t;       /* for a server that knows us still: a shorter handshake */

/* The memory is the platform's (tls_calloc(), tls_free()); NULL: there is none. forgive: TLS_*. known: NULL or a session, which stays the caller's */
net_sock_t *tls_open(net_sock_t *link, const char *host, uint32_t forgive, const tls_session_t *known);
int tls_shake(net_sock_t *s);                   /* one step: 1: it is done, 0: go on, -1: failed */
uint32_t tls_wrong(const net_sock_t *s);        /* TLS_*, without what is forgiven */
const char *tls_word(const net_sock_t *s);      /* what it failed with; or the cipher's name */
uint32_t tls_bits(const net_sock_t *s);         /* the cipher's */
void tls_poll(net_sock_t *s);
uint32_t tls_send(net_sock_t *s, const void *data, uint32_t n);         /* what it took; if 0: again, and with the same */
void tls_close(net_sock_t *s);                  /* also of the stream below */
tls_session_t *tls_session(const net_sock_t *s);        /* a new one, or NULL */
void tls_session_free(tls_session_t *k);

/* More authorities, in PEM: how many there are now. They go with the program: tls_forget() */
uint32_t tls_trust(const char *pem, uint32_t n);
void tls_forget(void);

uint32_t tls_utc(void);                         /* the platform's: seconds since 1970 */
bool net_time_known(void);                      /* net.c: from a server */

#endif
