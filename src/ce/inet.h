/*
 * pico-pxa: wininet.dll: what its parts share. inet.c: handles, options, reading; url.c: addresses, dates, cookies;
 * http.c, ftp.c. Texts are bytes inside, UTF-8 if they came as UTF-16.
 * SPDX-License-Identifier: MIT
 */
#ifndef CE_INET_H
#define CE_INET_H

#include "api.h"
#include "../net/net.h"
#include "../net/tls.h"

typedef uint32_t u32;

enum { ERROR_FILE_NOT_FOUND = 2, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_NO_MORE_FILES = 18, ERROR_FILE_EXISTS = 80, ERROR_INVALID_PARAMETER = 87, ERROR_CALL_NOT_IMPLEMENTED = 120,
       ERROR_INSUFFICIENT_BUFFER = 122, ERROR_INVALID_NAME = 123, ERROR_NO_MORE_ITEMS = 259, ERROR_IO_PENDING = 997, ERROR_CANCELLED = 1223 };
enum { INET_TIMEOUT = 12002, INET_EXTENDED_ERROR, INET_INTERNAL_ERROR, INET_INVALID_URL, INET_UNRECOGNIZED_SCHEME, INET_NAME_NOT_RESOLVED, INET_PROTOCOL_NOT_FOUND, INET_INVALID_OPTION,
       INET_BAD_OPTION_LENGTH, INET_OPTION_NOT_SETTABLE, INET_INCORRECT_USER = 12013, INET_INCORRECT_PASSWORD, INET_LOGIN_FAILURE, INET_INVALID_OPERATION, INET_CANCELLED, INET_WRONG_TYPE, INET_WRONG_STATE,
       INET_ITEM_NOT_FOUND = 12028, INET_CANNOT_CONNECT, INET_ABORTED, INET_RESET, INET_CERTIFICATE_DATE = 12037, INET_CERTIFICATE_NAME, INET_REDIR_TO_HTTPS, INET_REDIR_TO_HTTP, INET_AUTHORITY = 12045, FTP_IN_PROGRESS = 12110, FTP_DROPPED, HTTP_HEADER_NOT_FOUND = 12150,
       HTTP_DOWNLEVEL_SERVER, HTTP_INVALID_RESPONSE, HTTP_INVALID_HEADER, HTTP_INVALID_QUERY, HTTP_HEADER_EXISTS, HTTP_REDIRECT_FAILED, INET_NO_TLS };
enum { FLAG_RELOAD = (int)0x80000000, FLAG_RAW_DATA = 0x40000000, FLAG_ASYNC = 0x10000000, FLAG_FROM_CACHE = 0x01000000, FLAG_SECURE = 0x00800000, FLAG_KEEP = 0x00400000,
       FLAG_NO_REDIRECT = 0x00200000, FLAG_NO_COOKIES = 0x00080000, FLAG_NO_AUTH = 0x00040000, FLAG_TO_HTTP = 0x8000,
       FLAG_ANY_DATE = 0x2000, FLAG_ANY_NAME = 0x1000, FLAG_PRAGMA_NOCACHE = 0x100, SECURITY_ANY_AUTHORITY = 0x100 };
enum { ON_RESOLVING = 10, ON_RESOLVED, ON_CONNECTING = 20, ON_CONNECTED, ON_SENDING = 30, ON_SENT, ON_RECEIVING = 40, ON_RECEIVED, ON_CLOSING = 50, ON_CLOSED, ON_CREATED = 60, ON_HANDLE_CLOSING = 70,
       ON_COMPLETE = 100, ON_REDIRECT = 110 };
enum { SCHEME_PARTIAL = -2, SCHEME_UNKNOWN, SCHEME_DEFAULT, SCHEME_FTP, SCHEME_GOPHER, SCHEME_HTTP, SCHEME_HTTPS, SCHEME_FILE };

typedef enum { INET_SESSION = 1, INET_FTP, INET_HTTP = 4, INET_FTP_FIND, INET_FTP_HTML, INET_FTP_FILE, INET_REQUEST = 13 } inet_kind_t;    /* INTERNET_HANDLE_TYPE_* */
typedef enum { BODY_NONE, BODY_LENGTH, BODY_CHUNKED, BODY_TO_THE_END, BODY_MEMORY } inet_body_t;

typedef struct { char *at; u32 n, room; bool short_of; } buf_t;                 /* a text that grows; short_of memory: it has not */

typedef struct inet {
    inet_kind_t kind;
    u32 handle, users;                          /* users: calls at work with it, and what is below it */
    bool closed;                                /* InternetCloseHandle(): the last user ends it */
    struct inet *up, *next;                     /* next: of all */
    u32 context, callback, flags;
    bool wide, async, busy;                     /* wide: the callback's texts */
    u32 connect_ms, send_ms, receive_ms;
    char *agent, *proxy, *no_proxy;             /* a session */
    struct { net_sock_t *link; char *where; } idle;            /* a session: one that can be used again, and to where it goes; a request: its own's where */
    struct { tls_session_t *session; char *where; } known;      /* a session: the last server that spoke TLS */
    u32 forgive, bits;                          /* SECURITY_FLAG_*, for certificates; the cipher's, 0: none */
    char *host, *user, *password;               /* a connection; a request: where it goes now */
    char *proxy_user, *proxy_password;
    u32 port, scheme;
    net_sock_t *link;                           /* FTP: the commands' */
    bool owed;                                  /* FTP: a transfer's last answer has not been read yet */
    struct inet *transfer;                      /* FTP: the one at work */
    char *verb, *path;                          /* a request */
    buf_t ask, answer;                          /* its headers and the answer's, each line with CR LF; the answer's first one, too */
    u32 status, redirects;
    bool sent, answered, again, writes;         /* again: the link was used before; writes: InternetWriteFile() */
    uint8_t shown;                              /* the name and password: 1: the server's, 2: the proxy's (of a connection: from the start) */
    bool old;                                   /* HTTP/1.0 */
    bool keep;                                  /* the link is good for another request */
    inet_body_t body;
    uint64_t left, size, at;                    /* left: of the body, or of its chunk; at: how much has been taken */
    bool ended, sized;
    u32 error;                                  /* that the body ended with */
    uint8_t chunk;                              /* where in the chunks' lines */
    buf_t memory;                               /* BODY_MEMORY; a list of files */
} inet_t;

/* ---- inet.c ---- */

u32 inet_no(u32 error);                         /* 0, and that error */
inet_t *inet_get(u32 h, inet_kind_t kind);      /* kind 0: any; NULL and the error */
inet_t *inet_new(inet_kind_t kind, inet_t *up, u32 context);                    /* NULL and the error */
void inet_let_go(inet_t *x);                    /* the other end of x->users++ */
void inet_drop(inet_t *x);                      /* one that is not wanted any more, as InternetCloseHandle() */
inet_t *inet_session(inet_t *x);
void inet_tell(inet_t *x, u32 what, const char *text);          /* the callback; texts */
void inet_tell_word(inet_t *x, u32 what, u32 word);
void inet_created(inet_t *x);
/* A call that may wait: here, or in a thread of its own if the program wants to go on. a[n]; frees: those of them that are ours */
u32 inet_run(inet_t *x, u32 (*fn)(u32 *a), const u32 *a, u32 n, u32 frees);
/* A stream to there; 0 or the error. ip: if it is known */
u32 inet_dial(inet_t *x, const char *host, u32 ip, u32 port, net_sock_t **link);
void inet_hang_up(inet_t *x, net_sock_t **link);
/* The same stream with TLS, *link then; where: what names it for the next time. 0 or the error: then *link is to be closed all the same */
u32 inet_secure(inet_t *x, net_sock_t **link, const char *host, const char *where);
void inet_close(net_sock_t *link);               /* and inet_poll(): for net_close() and net_poll(), as it may have TLS */
void inet_poll(net_sock_t *link);
u32 inet_send(inet_t *x, net_sock_t *link, const void *data, u32 n);
/* Until something came (0), the other side has ended it (~0), or the error */
u32 inet_wait(inet_t *x, net_sock_t *link);
u32 inet_line(inet_t *x, net_sock_t *link, buf_t *to, u32 most);                /* one more line with its end; 0 or the error */
void inet_said(const char *text, u32 n);        /* for InternetGetLastResponseInfo() */
void inet_last_said(char *to, u32 room);

char *inet_text(u32 p, bool wide);              /* a copy of the program's text; NULL: there is none, or no memory */
char *inet_text_n(u32 p, u32 n, bool wide);     /* n: ~0: it ends with a 0 */
char *inet_copy(const char *s);                 /* of ours */
void inet_set(char **to, char *text);           /* frees the old one */
/* Gives a text to the program: *length: characters (or bytes) that there is room for, then that there are, without the 0 */
u32 inet_give(const char *s, u32 n, u32 to, u32 length, bool wide, bool in_bytes);
void buf_add(buf_t *b, const void *data, u32 n);        /* there is always a 0 after it */
void buf_text(buf_t *b, const char *s);
void buf_number(buf_t *b, uint64_t v, u32 wide);        /* not by printf: its 64-bit arguments want a stack in steps of 8 */
void buf_free(buf_t *b);

/* ---- url.c ---- */

typedef struct { u32 at, n; } piece_t;
typedef struct { int scheme; u32 port; piece_t name, host, user, password, path, extra; } url_t;       /* extra: from ? or # on */
bool url_split(const void *s, u32 n, bool wide, url_t *u);
char *url_piece(const char *s, piece_t p);      /* a copy */
char *url_plain(char *s);                       /* %41 is A, in place */
char *url_join(const char *base, const char *s, u32 flags);     /* the address of s, seen from base (NULL: s alone); flags: ICU_* */
bool date_read(const char *s, date_t *d);       /* HTTP's three forms, and cookies' */
void date_write(const date_t *d, char to[40]);
uint64_t date_ticks(const date_t *d);           /* a FILETIME; 0: no such date */
uint64_t date_now(void);
void cookie_set(const char *host, const char *path, const char *text);          /* as after "Set-Cookie:" */
void cookies_for(const char *host, const char *path, bool secure, buf_t *to);   /* "a=b; c=d" */

/* ---- http.c, ftp.c ---- */

inet_t *http_open(inet_t *up, char *verb, char *path, const char *version, const char *referer, u32 flags, u32 context);        /* verb, path: its own then */
/* 0 or the error. more: the program goes on with InternetWriteFile(), then http_answer() */
u32 http_send(inet_t *r, const char *headers, const void *data, u32 n, u32 total, bool more);
u32 http_answer(inet_t *r);
u32 http_headers(inet_t *r, const char *s, u32 how);    /* HTTP_ADDREQ_FLAG_*; 0 or the error */
u32 http_seek(inet_t *r, uint64_t to);
/* Of the body: how much is here: 0: it has ended, see r->error. wait: until there is something */
u32 body_ready(inet_t *r, bool wait, u32 *n);           /* the error; ERROR_IO_PENDING: nothing is here now */
u32 body_take(inet_t *r, void *to, u32 n);
u32 ftp_log_in(inet_t *c);                      /* 0 or the error */
inet_t *ftp_open(inet_t *c, const char *name, bool write, u32 flags, u32 context, bool html);   /* html: a folder's list as a page */
void ftp_transfer_ends(inet_t *f);              /* its stream; the server's word on it is still to be read */
u32 ftp_written(inet_t *f);                     /* the same, and waits for that word */
void ftp_quit(inet_t *c);

#endif
