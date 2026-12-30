/*
 * pico-pxa: WS2.dll and WINSOCK.dll where there is no network: the addresses and the order of bytes
 * are real, a socket is not to be had, and programs hear that the network is down.
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>

#include "ce.h"

typedef uint32_t u32;
enum { WSAEFAULT = 10014, WSAENOTSOCK = 10038, WSAENETDOWN = 10050, WSANO_DATA = 11004, SOCKET_ERROR = -1 };
static u32 no(u32 result, u32 error) { ce_last_error = error; return result; }

u32 ce_htonl(u32 v) { return __builtin_bswap32(v); }
u32 ce_ntohl(u32 v) { return __builtin_bswap32(v); }
u32 ce_htons(u32 v) { return __builtin_bswap16((uint16_t)v); }
u32 ce_ntohs(u32 v) { return __builtin_bswap16((uint16_t)v); }

/* "1.2.3.4", "1.2.772", "0x7f.1": the last number takes all the bytes that are left */
u32 ce_inet_addr(u32 text) {
    const char *s = G(const char, text);
    u32 part[4], n = 0;
    for (;; s++) {
        u32 base = 10, v = 0, digits = 0;
        if (*s == '0') { base = 8; digits = 1; s++; if (*s == 'x' || *s == 'X') { base = 16; digits = 0; s++; } }
        for (;; s++, digits++) {
            u32 d = (u32)*s - '0', letter = ((u32)*s | 32) - 'a';
            if (d > 9 && letter < 6) d = letter + 10;
            if (d >= base) break;
            v = v * base + d;
        }
        if (!digits || n == 4) return ~0u;
        part[n++] = v;
        if (*s != '.') break;
    }
    if (*s && *s != ' ') return ~0u;
    u32 a = part[n - 1], room = 8 * (5 - n);
    if (room < 32 && a >> room) return ~0u;
    for (u32 i = 0; i + 1 < n; i++) { if (part[i] > 255) return ~0u; a |= part[i] << (24 - 8 * i); }
    return __builtin_bswap32(a);
}
u32 ce_inet_ntoa(u32 a) {
    static char s[16];
    snprintf(s, sizeof s, "%u.%u.%u.%u", (unsigned)(a & 255), (unsigned)(a >> 8 & 255), (unsigned)(a >> 16 & 255), (unsigned)(a >> 24));
    return (u32)(uintptr_t)s;
}

u32 ce_WSAStartup(u32 version, u32 to) {
    struct { uint16_t version, highest; char name[257], status[129]; uint16_t sockets, bytes; u32 vendor; } *d = G(void, to);
    _Static_assert(sizeof *d == 400, "WSADATA");
    if (!to) return WSAEFAULT;
    memset(d, 0, sizeof *d);
    d->version = (uint16_t)version;
    d->highest = 0x202;
    strcpy(d->name, "pico-pxa");
    strcpy(d->status, "no network");
    return 0;
}
u32 ce_WSACleanup(void) { return 0; }
u32 ce_WSAGetLastError(void) { return ce_last_error; }
void ce_WSASetLastError(u32 e) { ce_last_error = e; }
u32 ce_socket(void) { return no(~0u, WSAENETDOWN); }
u32 ce_gethostname(u32 to, u32 cap) {
    static const char name[] = "pico-pxa";
    if (cap < sizeof name) return no((u32)SOCKET_ERROR, WSAEFAULT);
    memcpy(G(char, to), name, sizeof name);
    return 0;
}
/* no such host, no such service */
#define NOBODY(X) X(gethostbyname) X(gethostbyaddr) X(getservbyname) X(getservbyport) X(getprotobyname) X(getprotobynumber)
#define X(name) u32 ce_##name(void) { return no(0, WSANO_DATA); }
NOBODY(X)
#undef X
/* what a socket is needed for */
#define NOTHING(X) X(accept) X(bind) X(closesocket) X(connect) X(getpeername) X(getsockname) X(getsockopt) X(ioctlsocket) X(listen) \
    X(recv) X(recvfrom) X(select) X(send) X(sendto) X(setsockopt) X(shutdown) X(WSAIoctl)
#define X(name) u32 ce_##name(void) { return no((u32)SOCKET_ERROR, WSAENOTSOCK); }
NOTHING(X)
#undef X
u32 ce___WSAFDIsSet(u32 s, u32 set) {
    const u32 *p = G(const u32, set);
    for (u32 i = 0; i < p[0]; i++) if (p[1 + i] == s) return 1;
    return 0;
}
