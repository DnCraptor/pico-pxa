/*
 * pico-pxa: the network: streams and datagrams over a module on a serial wire.
 * SPDX-License-Identifier: MIT
 *
 *   src/ce/sock.c (Winsock) -- net.c -- esp.c: an ESP-01S with Espressif's AT firmware, TCP/IP is in it
 *                                    \- modem.c: ZiModem, PPP -- stack.c: lwIP
 *   and under both of them the wire: at.c, serial.h (src/serial.c: a UART's pins or the USB port)
 *
 * Nothing here waits: net_poll() does the work that there is, and the rest looks at buffers. All of it is
 * for thread mode only, and never for two at a time: a program's functions are not stopped in the
 * middle (src/ce/thread.c), and the firmware calls net_poll() when they stand still.
 * Addresses are as in memory (network order), ports are numbers.
 */
#ifndef NET_H
#define NET_H

#include <stdbool.h>
#include <stdint.h>

typedef struct { uint8_t *at; uint32_t size, head, tail; } net_ring_t;  /* size: a power of two; head and tail run on */
static inline uint32_t ring_used(const net_ring_t *r) { return r->head - r->tail; }
static inline uint32_t ring_room(const net_ring_t *r) { return r->size - (r->head - r->tail); }
void ring_put(net_ring_t *r, const void *data, uint32_t n);             /* n <= ring_room() */
uint32_t ring_get(net_ring_t *r, void *to, uint32_t n, bool peek);      /* to: NULL throws away */
uint32_t ring_piece(const net_ring_t *r, uint32_t from, const uint8_t **data);  /* bytes in one piece, `from` bytes after the first */

typedef enum { NET_NEW, NET_WANTED, NET_CONNECTING, NET_OPEN, NET_FAILED } net_stage_t;
typedef enum { NET_FINE, NET_REFUSED, NET_TIMEOUT, NET_RESET, NET_NO_WAY, NET_IN_USE } net_error_t;
enum { NET_DATAGRAM = 1472, NET_HEAD = 8 };     /* the longest one; what is before each in a ring: datagram_t */
enum { NET_STREAM_IN = 16384, NET_STREAM_OUT = 8192 };          /* the rings of a stream that goes out: not less */
typedef struct { uint32_t ip; uint16_t port, bytes; } datagram_t;
_Static_assert(sizeof(datagram_t) == NET_HEAD, "a datagram's head");

/* The memory of one, and of its rings, is its maker's: net_new(), net_free() */
typedef struct net_sock {
    uint8_t stage, error;                       /* net_stage_t; net_error_t, with NET_FAILED */
    bool stream, listens, bound;
    bool ended, finished;                       /* the other side sends no more; we do not */
    bool gone;                                  /* the program has closed it: what is in tx still goes out */
    bool local;                                 /* a stream to `pair`, in the same program */
    bool tls;                                   /* tls.c's: not one of the list */
    uint8_t backlog;
    uint32_t ip, peer;
    uint16_t port, peer_port;
    net_ring_t rx, tx;                          /* datagrams: each with its head */
    struct net_sock *next, *of, *pair;          /* of: the one that listens, until net_accept() */
    int8_t link;                                /* esp.c: the module's number for it, or -1 */
    uint32_t since;                             /* esp.c: when something came, or was the last to go */
    bool cut;                                   /* its way out is closed */
    bool asks;                                  /* a datagram socket that wants to hear, though it has sent nothing */
    void *pcb;                                  /* stack.c */
    uint32_t flying, shown;                     /* stack.c: bytes of tx that are out and not confirmed; the rx.tail that the other side knows of */
} net_sock_t;

net_sock_t *net_new(void);                      /* for one who calls: a stream, by net_open(); or NULL */
void net_free(net_sock_t *s);

void net_open(net_sock_t *s, bool stream, uint8_t *rx, uint32_t rx_size, uint8_t *tx, uint32_t tx_size);
net_error_t net_bind(net_sock_t *s, uint32_t ip, uint16_t port);        /* port 0: a free one */
void net_connect(net_sock_t *s, uint32_t ip, uint16_t port);            /* see stage, later */
void net_listen(net_sock_t *s, uint32_t backlog);
net_sock_t *net_waiting(net_sock_t *s);                                 /* one who called, or NULL */
net_sock_t *net_accept(net_sock_t *s);
uint32_t net_room(const net_sock_t *s);                                 /* for net_send(); 0 with a stream that is cut, too */
uint32_t net_send(net_sock_t *s, const void *data, uint32_t n);         /* what it took */
bool net_send_to(net_sock_t *s, const void *data, uint32_t n, uint32_t ip, uint16_t port);      /* false: no room now */
bool net_datagram(const net_sock_t *s, datagram_t *head);               /* the next one's */
void net_finish(net_sock_t *s);                                         /* what is sent already ends it */
void net_close(net_sock_t *s);                                          /* s is not the caller's any more */
void net_close_all(void);                       /* those of the caller's that are left */
bool net_all_closed(void);                      /* nothing is left of those that were closed */
void net_forget(void);                          /* those that are left of them: now */

int net_lookup(const char *name, uint32_t *ip); /* the address of a name: 1: here it is, 0: there is none, -1: ask again */

/* ---- the way out ---- */

typedef enum { WIRE_NONE, WIRE_USB, WIRE_PINS } net_wire_t;
typedef enum { NET_OFF, NET_LOOKING, NET_JOINING, NET_NO_WIFI, NET_UP } net_state_t;    /* LOOKING: for the module */
void net_start(net_wire_t wire, uint32_t speed);        /* also again, with others; speed 0: the module's usual one */
void net_poll(void);
net_state_t net_state(void);
bool net_coming(void);                          /* it may be up in a moment: worth to wait for */
uint32_t net_ip(void);
void net_join(const char *name, const char *password);  /* the module keeps them, and joins by itself from then on */
bool net_joined(bool *well);                    /* the last net_join() is over */
void net_list(void);                            /* the networks in reach, by net_say() */
bool net_listed(void);
void net_describe(char *to, uint32_t cap, uint32_t line);       /* "" after the last one */
void net_say(const char *line);                 /* the platform's */
void net_time(uint32_t utc);                    /* likewise: seconds since 1970, from a time server */

/* ---- for esp.c, modem.c, stack.c ---- */

extern net_sock_t *net_socks;
extern uint32_t net_speed;
extern struct net_ask { char name[256]; uint32_t ip; enum { ASK_NOTHING, ASK_WANTED, ASK_ON_ITS_WAY, ASK_KNOWN, ASK_UNKNOWN } stage; } net_ask;
extern struct net_order { char name[33], password[65]; bool join, list, joined, listed, well; } net_order;
extern struct net_facts { net_state_t state; uint32_t ip, damaged, lost; char firmware[40], network[33]; uint32_t speed; } net_facts;
net_sock_t *net_incoming(net_sock_t *listener, uint32_t peer, uint16_t port);   /* NULL: nobody wants it */
net_sock_t *net_listener(uint16_t port);        /* port 0: the first */
void net_done(net_sock_t *s);                   /* nothing of the module's is left with it: it may go */
void net_fail(net_sock_t *s, net_error_t error);
void net_datagram_in(net_sock_t *s, uint32_t ip, uint16_t port, const void *data, uint32_t n);
uint32_t net_ms(void);                          /* the platform's; also goes on while a program stands still */
uint32_t net_random(void);                      /* likewise */

bool esp_poll(void);                            /* false: the module is lost */
void esp_start(void);
void esp_forget(const net_sock_t *s);
bool modem_poll(void);
void modem_start(void);
void stack_up(uint32_t ip, uint32_t dns);
void stack_down(void);
void stack_poll(void);
void stack_in(const uint8_t *packet, uint32_t n);       /* an IP packet has come */
bool modem_room(uint32_t bytes);                /* for one to go; then its parts, one after another */
void modem_begin(void);
void modem_part(const void *data, uint32_t n);
void modem_end(void);
void stack_forget(net_sock_t *s);

#endif
