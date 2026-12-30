/*
 * pico-pxa: sockets. By itself: streams and datagrams between threads of this program, for which no network is
 * needed. "sock.exe HOST": also with the services of tests/net/services.py on that computer: downloads, uploads,
 * several connections at a time, one that calls us, names. Every line ends with ok or WRONG.
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR, USHORT;
typedef unsigned int DWORD, SOCKET;
typedef void *HANDLE;
typedef struct { USHORT family, port; DWORD ip, zero[2]; } ADDRESS;
typedef struct { DWORD n; SOCKET s[64]; } SET;
typedef struct { int seconds, us; } TIME;
typedef struct { char *name, **aliases; short type, bytes; char **list; } HOST;
typedef struct { char *name, **aliases; short port; char *with; } SERVICE;
typedef struct { int flags, family, type, protocol; DWORD bytes; char *name; ADDRESS *at; void *next; } INFO;
typedef struct { DWORD bytes; void *at; } PIECE;
typedef struct { DWORD window, message, wparam, lparam, time; int x, y; } MSG;

int printf(const char *, ...);
int sprintf(char *, const char *, ...);
DWORD GetTickCount(void);
void Sleep(DWORD);
HANDLE CreateThread(void *, DWORD, DWORD (*)(void *), void *, DWORD, DWORD *);
DWORD WaitForSingleObject(HANDLE, DWORD);
int GetExitCodeThread(HANDLE, DWORD *);
int CloseHandle(HANDLE);
void *malloc(unsigned);
int memcmp(const void *, const void *, unsigned);
void *memset(void *, int, unsigned);
int strcmp(const char *, const char *);
int WideCharToMultiByte(DWORD, DWORD, const WCHAR *, int, char *, int, const char *, int *);
USHORT RegisterClassW(const void *);
HANDLE CreateWindowExW(DWORD, const WCHAR *, const WCHAR *, DWORD, int, int, int, int, HANDLE, HANDLE, HANDLE, void *);
int DestroyWindow(HANDLE), PeekMessageW(MSG *, HANDLE, DWORD, DWORD, DWORD);

int WSAStartup(DWORD, void *), WSACleanup(void), WSAGetLastError(void);
SOCKET socket(int, int, int), accept(SOCKET, ADDRESS *, int *);
int bind(SOCKET, const ADDRESS *, int), connect(SOCKET, const ADDRESS *, int), listen(SOCKET, int), closesocket(SOCKET), shutdown(SOCKET, int);
int send(SOCKET, const void *, int, int), recv(SOCKET, void *, int, int);
int sendto(SOCKET, const void *, int, int, const ADDRESS *, int), recvfrom(SOCKET, void *, int, int, ADDRESS *, int *);
int select(int, SET *, SET *, SET *, const TIME *), ioctlsocket(SOCKET, int, DWORD *);
int getsockopt(SOCKET, int, int, void *, int *), setsockopt(SOCKET, int, int, const void *, int);
int getsockname(SOCKET, ADDRESS *, int *), getpeername(SOCKET, ADDRESS *, int *), gethostname(char *, int);
HOST *gethostbyname(const char *);
SERVICE *getservbyname(const char *, const char *), *getservbyport(int, const char *);
int getaddrinfo(const char *, const char *, const INFO *, INFO **);
void freeaddrinfo(INFO *);
USHORT htons(USHORT);
DWORD inet_addr(const char *);
int WSASend(SOCKET, PIECE *, DWORD, DWORD *, DWORD, void *, void *), WSARecv(SOCKET, PIECE *, DWORD, DWORD *, DWORD *, void *, void *);
int WSAEventSelect(SOCKET, HANDLE, int), WSAEnumNetworkEvents(SOCKET, HANDLE, DWORD *), WSAAsyncSelect(SOCKET, HANDLE, DWORD, int);
HANDLE WSACreateEvent(void);

enum { NO = -1, STREAM = 1, DATAGRAM = 2, HOME = 0x0100007f, FIONBIO = (int)0x8004667e, FIONREAD = 0x4004667f, SOL = 0xffff, SO_ERROR = 0x1007, SO_RCVTIMEO = 0x1006, SO_TYPE = 0x1008 };
enum { LATER = 10035, NOT_ONE = 10038, IN_USE = 10048, UNREACHABLE = 10051, IS_CONNECTED = 10056, NOT_CONNECTED = 10057, SHUT = 10058, LATE = 10060, REFUSED = 10061 };
enum { READS = 1, WRITES = 2, ACCEPTS = 8, CONNECTS = 16, CLOSES = 32 };

static unsigned wrong;
static void check(const char *what, int ok) {
    if (!ok) printf("(error %d) ", WSAGetLastError());
    printf("%s: %s\n", what, ok ? "ok" : "WRONG");
    wrong += !ok;
}
static ADDRESS at(DWORD ip, unsigned port) { ADDRESS a = { 2, htons((USHORT)port), ip, { 0, 0 } }; return a; }
static SOCKET open_at(int type, unsigned port) {        /* on this computer; listens if it is a stream */
    ADDRESS a = at(0, port);
    SOCKET s = socket(2, type, 0);
    return bind(s, &a, sizeof a) || (type == STREAM && listen(s, 5)) ? (SOCKET)NO : s;
}
static SOCKET call(DWORD ip, unsigned port) {
    ADDRESS a = at(ip, port);
    SOCKET s = socket(2, STREAM, 0);
    if (!connect(s, &a, sizeof a)) return s;
    closesocket(s);
    return (SOCKET)NO;
}
static HANDLE thread(DWORD (*fn)(void *), DWORD arg) { return CreateThread(0, 0, fn, (void *)arg, 0, 0); }
static DWORD join(HANDLE h) { DWORD code = 0; if (WaitForSingleObject(h, 60000)) return 77777; GetExitCodeThread(h, &code); CloseHandle(h); return code; }
static int failed(int result, int error) { return result == NO && WSAGetLastError() == error; }
static unsigned char pattern(unsigned i) { return (unsigned char)(i * 7 + (i >> 8) * 13 + (i >> 16)); }
static unsigned crc(unsigned c, const unsigned char *p, unsigned n) {
    for (c = ~c; n--; ) { c ^= *p++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xedb88320u : 0); }
    return ~c;
}
static int all(SOCKET s, void *to, int n) {             /* reads so many */
    int done = 0, k;
    while (done < n && (k = recv(s, (char *)to + done, n - done, 0)) > 0) done += k;
    return done == n;
}
static int ready(SOCKET s, int kind, int ms) {          /* select(): 0 to read, 1 to write, 2 the rest */
    SET sets[3];
    TIME t = { ms / 1000, ms % 1000 * 1000 };
    memset(sets, 0, sizeof sets);
    sets[kind].n = 1;
    sets[kind].s[0] = s;
    return select(0, &sets[0], &sets[1], &sets[2], &t) == 1 && sets[kind].n == 1;
}
static unsigned char big[40000];

/* ---- in this program ---- */

static DWORD echo(void *l) {                            /* one connection: gives back what it gets, until its end */
    unsigned char part[3000];
    SOCKET s = accept((SOCKET)l, 0, 0);
    DWORD sum = 0;
    for (int n; (n = recv(s, part, sizeof part, 0)) > 0; ) { sum += n; if (send(s, part, n, 0) != n) break; }
    return closesocket(s) ? 1 : sum;
}
static DWORD feed(void *s) {
    for (unsigned i = 0; i < 300000; ) {
        unsigned char part[7000];
        unsigned n = 0;
        while (n < sizeof part && i < 300000) part[n++] = pattern(i++);
        if (send((SOCKET)s, part, n, 0) != (int)n) return 0;
    }
    return shutdown((SOCKET)s, 1) == 0;
}
static DWORD hears(void *s) { char c; int n = recv((SOCKET)s, &c, 1, 0); return n == NO ? WSAGetLastError() : n; }

static void streams(void) {
    SOCKET l = open_at(STREAM, 0), s, t;
    ADDRESS a, b;
    int n = sizeof a, m = sizeof b;
    char text[40];
    DWORD k = 1;
    check("a socket that listens", l != (SOCKET)NO && !getsockname(l, &a, &n) && n == 16 && a.family == 2 && a.port);
    const unsigned port = htons(a.port);
    check("its port is taken", open_at(STREAM, port) == (SOCKET)NO && WSAGetLastError() == IN_USE);
    check("nobody at a port", call(HOME, port == 9999 ? 9998 : 9999) == (SOCKET)NO && WSAGetLastError() == REFUSED);
    check("not connected", failed(send(l, "a", 1, 0), NOT_CONNECTED) && failed(recv(l, text, 1, 0), NOT_CONNECTED) && failed(getpeername(l, &b, &m), NOT_CONNECTED));

    s = call(HOME, port);
    t = accept(l, &b, &m);
    n = sizeof a;
    check("both ends know each other", s != (SOCKET)NO && t != (SOCKET)NO && !getsockname(s, &a, &n) && a.port == b.port && b.ip == HOME && !getpeername(s, &a, &n) && htons(a.port) == port);
    check("there is nothing yet", !ready(s, 0, 20) && ready(s, 1, 0) && !ioctlsocket(s, FIONREAD, &k) && k == 0);
    check("what is sent", send(t, "hello, world", 12, 0) == 12 && ready(s, 0, 100) && !ioctlsocket(s, FIONREAD, &k) && k == 12);
    check("a look at it, then a part, then the rest", recv(s, text, 5, 2) == 5 && !memcmp(text, "hello", 5) && recv(s, text, 6, 0) == 6 && !memcmp(text, "hello,", 6) && recv(s, text, 40, 0) == 6 && !memcmp(text, " world", 6));
    PIECE two[2] = { { 3, "abc" }, { 4, "defg" } }, in[2] = { { 2, text }, { 30, text + 2 } };
    DWORD sent = 0, got = 0, flags = 0;
    check("in pieces", !WSASend(s, two, 2, &sent, 0, 0, 0) && sent == 7 && !WSARecv(t, in, 2, &got, &flags, 0, 0) && got == 7 && !memcmp(text, "abcdefg", 7));
    check("one end is closed", !shutdown(t, 1) && recv(s, text, 1, 0) == 0 && recv(s, text, 1, 0) == 0 && failed(send(t, "a", 1, 0), SHUT) && send(s, "last", 4, 0) == 4 && recv(t, text, 40, 0) == 4);
    check("no socket any more", !closesocket(s) && !closesocket(t) && failed(closesocket(t), NOT_ONE) && failed(recv(s, text, 1, 0), NOT_ONE));

    s = call(HOME, port);
    t = accept(l, 0, 0);
    HANDLE h = thread(feed, s);
    unsigned i = 0, bad = 0;
    for (int part; (part = recv(t, big, 1 + (i * 3) % sizeof big, 0)) > 0; ) for (int j = 0; j < part; j++) bad += big[j] != pattern(i++);
    check("300000 bytes from another thread", i == 300000 && !bad && join(h) == 1);
    closesocket(s);
    closesocket(t);

    HANDLE e[3];
    SOCKET c[3];
    for (int j = 0; j < 3; j++) { e[j] = thread(echo, l); c[j] = call(HOME, port); }
    int ok = 1;
    for (int j = 0; j < 30; j++) { sprintf(text, "%d of thirty", j); n = sprintf(text, "%d of thirty", j); ok &= send(c[j % 3], text, n, 0) == n && all(c[j % 3], text + 20, n) && !memcmp(text, text + 20, n); }
    for (int j = 0; j < 3; j++) closesocket(c[j]);
    check("three at a time", ok && join(e[0]) + join(e[1]) + join(e[2]) == 350);

    s = call(HOME, port);
    t = accept(l, 0, 0);
    n = 100;
    DWORD from = GetTickCount();
    ok = !setsockopt(s, SOL, SO_RCVTIMEO, &n, 4) && failed(recv(s, text, 1, 0), LATE);
    from = GetTickCount() - from;
    check("not later than that", ok && from >= 95 && from < 2000);
    if (!ok || from < 95 || from >= 2000) printf("%u ms\n", from);
    h = thread(hears, t);
    Sleep(20);
    closesocket(t);
    check("closed under one who waits", join(h) == 10004 && recv(s, text, 1, 0) == 0);
    closesocket(s);

    s = socket(2, STREAM, 0);
    k = 1;
    a = at(HOME, port);
    check("without waiting", !ioctlsocket(l, FIONBIO, &k) && failed(accept(l, 0, 0), LATER) && !ioctlsocket(s, FIONBIO, &k) && (!connect(s, &a, sizeof a) || (WSAGetLastError() == LATER && ready(s, 1, 100))) && failed(connect(s, &a, sizeof a), IS_CONNECTED));
    t = accept(l, 0, 0);
    check("nothing to read", failed(recv(s, text, 1, 0), LATER) && failed(recv(t, text, 1, 0), LATER));
    unsigned full = 0;
    while ((n = send(s, big, sizeof big, 0)) > 0) full += n;
    check("until it is full", full >= 8192 && failed(n, LATER) && !ready(s, 1, 10));
    while (ready(t, 0, 0) && (n = recv(t, big, sizeof big, 0)) > 0) full -= n;
    check("and there is room again", !full && ready(s, 1, 10));
    closesocket(t);
    check("select() at the end of it", ready(s, 0, 100) && recv(s, text, 1, 0) == 0);
    closesocket(s);
    s = socket(2, STREAM, 0);
    a = at(HOME, 9999);
    ioctlsocket(s, FIONBIO, &k);
    n = connect(s, &a, sizeof a);
    m = 4;
    int error = 0;
    check("refused, without waiting", n == NO && (WSAGetLastError() == REFUSED || (WSAGetLastError() == LATER && ready(s, 2, 100))) && !getsockopt(s, SOL, SO_ERROR, &error, &m) && error == REFUSED);
    closesocket(s);
    closesocket(l);
}

static void datagrams(void) {
    SOCKET s = open_at(DATAGRAM, 0), t = open_at(DATAGRAM, 0);
    ADDRESS a, b, from;
    int n = sizeof a;
    char text[2000];
    memset(&from, 0, sizeof from);
    getsockname(s, &a, &n);
    getsockname(t, &b, &n);
    a.ip = b.ip = HOME;
    check("datagrams", sendto(s, "one", 3, 0, &b, sizeof b) == 3 && sendto(s, "", 0, 0, &b, sizeof b) == 0 && sendto(s, "three", 5, 0, &b, sizeof b) == 5 && ready(t, 0, 50));
    check("each by itself, and from whom", recvfrom(t, text, 2000, 0, &from, &n) == 3 && from.port == a.port && from.ip == HOME && recv(t, text, 2000, 0) == 0 && recv(t, text, 2000, 0) == 5 && !ready(t, 0, 10));
    check("one that is too long", sendto(s, big, 1000, 0, &b, sizeof b) == 1000 && failed(recv(t, text, 100, 0), 10040) && !ready(t, 0, 10) && failed(sendto(s, big, 30000, 0, &b, sizeof b), 10040));
    SOCKET u = socket(2, DATAGRAM, 0);
    check("a socket with a peer hears nobody else", !connect(t, &a, sizeof a) && sendto(u, "x", 1, 0, &b, sizeof b) == 1 && sendto(s, "y", 1, 0, &b, sizeof b) == 1 && recv(t, text, 9, 0) == 1 && *text == 'y' && send(t, "back", 4, 0) == 4 && recv(s, text, 9, 0) == 4);
    n = 4;
    int type = 0;
    check("its kind", !getsockopt(s, SOL, SO_TYPE, &type, &n) && type == DATAGRAM);
    closesocket(s);
    closesocket(t);
    closesocket(u);
}

static HANDLE window(void) {
    extern int DefWindowProcW(HANDLE, DWORD, DWORD, DWORD);
    const void *class[10] = { 0, (void *)DefWindowProcW, 0, 0, 0, 0, 0, 0, 0, L"sock test" };
    RegisterClassW(class);
    return CreateWindowExW(0, class[9], L"", 0, 0, 0, 10, 10, 0, 0, 0, 0);
}
static DWORD message(void) {                            /* what WSAAsyncSelect() sends */
    MSG m;
    for (int i = 0; i < 100; i++, Sleep(5)) if (PeekMessageW(&m, 0, 0x8001, 0x8001, 1)) return m.lparam;
    return 0;
}
static void events(void) {
    SOCKET l = open_at(STREAM, 0), s = socket(2, STREAM, 0), t;
    ADDRESS a;
    int n = sizeof a;
    char c[8];
    DWORD what[11];
    HANDLE one = WSACreateEvent(), two = WSACreateEvent(), w = window();
    getsockname(l, &a, &n);
    a.ip = HOME;
    check("events", !WSAEventSelect(l, one, ACCEPTS) && !WSAEventSelect(s, two, READS | WRITES | CONNECTS | CLOSES) && WaitForSingleObject(one, 10) == 258);
    n = connect(s, &a, sizeof a);
    check("somebody calls", (!n || WSAGetLastError() == LATER) && !WaitForSingleObject(one, 500) && !WSAEnumNetworkEvents(l, one, what) && what[0] == ACCEPTS && WaitForSingleObject(one, 0) == 258);
    t = accept(l, 0, 0);
    check("connected", !WaitForSingleObject(two, 500) && !WSAEnumNetworkEvents(s, two, what) && what[0] == (WRITES | CONNECTS) && what[5] == 0);
    WSAEventSelect(t, 0, 0);
    check("something to read, once", send(t, "ab", 2, 0) == 2 && !WaitForSingleObject(two, 500) && !WSAEnumNetworkEvents(s, two, what) && what[0] == READS && WaitForSingleObject(two, 20) == 258);
    check("and again, after it was read in part", recv(s, c, 1, 0) == 1 && !WaitForSingleObject(two, 500) && !WSAEnumNetworkEvents(s, two, what) && what[0] == READS && recv(s, c, 8, 0) == 1);
    closesocket(t);
    check("its end", !WaitForSingleObject(two, 500) && !WSAEnumNetworkEvents(s, two, what) && what[0] == CLOSES);
    closesocket(s);
    s = socket(2, STREAM, 0);
    WSAAsyncSelect(s, w, 0x8001, READS | CONNECTS | CLOSES);
    connect(s, &a, sizeof a);
    check("a message: connected", message() == CONNECTS);
    t = accept(l, 0, 0);
    WSAEventSelect(t, 0, 0);
    check("a message: to read", send(t, "ab", 2, 0) == 2 && message() == READS && recv(s, c, 8, 0) == 2);
    closesocket(t);
    check("a message: the end", message() == CLOSES);
    closesocket(s);
    closesocket(l);
    DestroyWindow(w);
    CloseHandle(one);
    CloseHandle(two);
}

static void names(void) {
    char me[40];
    HOST *h = gethostbyname("localhost");
    check("this computer", h && !strcmp(h->name, "localhost") && h->type == 2 && h->bytes == 4 && *(DWORD *)h->list[0] == HOME && !h->list[1] && !h->aliases[0]);
    check("its name", !gethostname(me, sizeof me) && (h = gethostbyname(me)) && !strcmp(h->name, me));
    check("an address is a name, too", (h = gethostbyname("10.1.2.3")) && *(DWORD *)h->list[0] == 0x0302010a);
    SERVICE *v = getservbyname("ftp", "tcp");
    check("services", v && v->port == (short)htons(21) && !strcmp(v->with, "tcp") && (v = getservbyport(htons(80), 0)) && !strcmp(v->name, "http") && !getservbyname("http", "udp") && !getservbyname("nothing", 0));
    INFO want = { 0, 0, STREAM, 0, 0, 0, 0, 0 }, *i = 0;
    check("getaddrinfo", !getaddrinfo("127.0.0.1", "http", &want, &i) && i && i->family == 2 && i->type == STREAM && i->bytes == 16 && i->at->port == htons(80) && i->at->ip == HOME && !i->next);
    freeaddrinfo(i);
    want.flags = 1;
    check("an address to listen at", !getaddrinfo(0, "4711", &want, &i) && i->at->port == htons(4711) && i->at->ip == 0);
    freeaddrinfo(i);
}

/* ---- tests/net/peer.py ---- */

static DWORD host;
static int old;                                         /* "sock.exe HOST old": the module cannot do that; "sock.exe HOST breaks": see breaks(); "sock.exe HOST short": see brief(); "sock.exe none": there is no network */
enum { ECHO = 7, SOURCE = 4000, SUM, CALL, RESET, DEAF, OTHER_PORT };

static int source(SOCKET s, unsigned n, unsigned late) {       /* asks for n bytes, checks them */
    char text[20];
    unsigned i = 0, bad = 0;
    send(s, text, sprintf(text, "%u\n", n), 0);
    Sleep(late);
    for (int part; (part = recv(s, big, sizeof big, 0)) > 0; ) for (int j = 0; j < part; j++) bad += big[j] != pattern(i++);
    if (i != n || bad) printf("%u of %u bytes, %u wrong\n", i, n, bad);
    return i == n && !bad;
}
static DWORD sources(void *n) {
    SOCKET s = call(host, SOURCE);
    int ok = s != (SOCKET)NO && source(s, (unsigned)n, 0);
    closesocket(s);
    return ok;
}
/* The module starts anew in between: is all well after a while? */
static int breaks(DWORD seconds) {
    DWORD longest = 0, good = 0, last = GetTickCount();
    for (const DWORD from = last; GetTickCount() - from < seconds * 1000; Sleep(50)) {
        char text[8] = "";
        SOCKET s = call(host, ECHO);
        if (s != (SOCKET)NO && send(s, "abc", 3, 0) == 3 && all(s, text, 3) && !memcmp(text, "abc", 3)) {
            const DWORD t = GetTickCount();
            if (t - last > longest) longest = t - last;
            last = t;
            good++;
        }
        if (s != (SOCKET)NO) closesocket(s);
    }
    printf("%u good ones, a break of %u ms\n", good, longest);
    return longest > 700 && GetTickCount() - last < 2000;
}
static void brief(void) {
    HANDLE some[3];
    HOST *h = gethostbyname("pxa.test");
    check("a name", h && *(DWORD *)h->list[0] == host);
    const DWORD t = GetTickCount();
    DWORD ok = 0;
    for (int i = 0; i < 3; i++) some[i] = thread(sources, 20000);
    for (int i = 0; i < 3; i++) ok += join(some[i]);
    check("three downloads", ok == 3);
    printf("%u KB/s\n", 60000 / (GetTickCount() - t + 1));
}
static void network(void) {
    char text[100], back[100];
    ADDRESS a;
    int n = sizeof a, ok = 1;
    HOST *h = gethostbyname("pxa.test");
    check("the name of a computer", h && *(DWORD *)h->list[0] == host);
    check("a name that nobody has", !gethostbyname("nobody.test") && WSAGetLastError() == 11001);
    DWORD t = GetTickCount();
    check("refused", call(host, 1) == (SOCKET)NO && WSAGetLastError() == REFUSED && GetTickCount() - t < 3000);

    SOCKET s = call(host, ECHO);
    check("connected", s != (SOCKET)NO && !getpeername(s, &a, &n) && a.ip == host && !getsockname(s, &a, &n) && a.ip && a.ip != HOME);
    t = GetTickCount();
    for (int i = 0; i < 20; i++) { n = sprintf(text, "%d+++OK\r\n", i); ok &= send(s, text, n, 0) == n && all(s, back, n) && !memcmp(text, back, n); }
    t = GetTickCount() - t;
    check("twenty questions and answers", ok);
    printf("%u ms for each\n", t / 20);
    closesocket(s);

    s = call(host, SOURCE);
    t = GetTickCount();
    ok = source(s, 60000, 0);
    t = GetTickCount() - t;
    check("a download", ok);
    printf("%u KB/s\n", 60000 / (t ? t : 1));
    closesocket(s);
    s = call(host, SOURCE);
    if (!old) check("read later", source(s, 40000, 2000));      /* more than there is room for: the module has to wait */
    closesocket(s);

    for (unsigned i = 0; i < sizeof big; i++) big[i] = pattern(i);
    unsigned c = 0, answer = 0;
    s = call(host, SUM);
    t = GetTickCount();
    n = sprintf(text, "%u\n", 3 * sizeof big);
    ok = send(s, text, n, 0) == n;
    for (int i = 0; i < 3; i++) { c = crc(c, big, sizeof big); ok &= send(s, big, sizeof big, 0) == sizeof big; }
    ok &= all(s, &answer, 4);
    t = GetTickCount() - t;
    check("an upload", ok && answer == c);
    printf("%u KB/s\n", 3 * sizeof big / (t ? t : 1));
    closesocket(s);

    HANDLE some[7];
    for (int i = 0; i < 7; i++) some[i] = thread(sources, 2000 + 1500 * i);
    ok = 0;
    for (int i = 0; i < 7; i++) ok += join(some[i]);
    check("seven at a time", ok == 7);

    SOCKET l = open_at(STREAM, 2121);
    s = call(host, CALL);
    send(s, "2121\n", 5, 0);
    n = sizeof a;
    SOCKET in = ready(l, 0, 10000) ? accept(l, &a, &n) : (SOCKET)NO;
    check("somebody calls", in != (SOCKET)NO && a.ip == host && all(in, text, 6) && !memcmp(text, "hello\n", 6) && send(in, "thanks\n", 7, 0) == 7 && all(s, text, 7) && !memcmp(text, "thanks\n", 7));
    closesocket(in);
    closesocket(l);
    closesocket(s);

    s = call(host, RESET);
    check("the other side breaks it off", recv(s, text, 100, 0) <= 0 || recv(s, text, 100, 0) <= 0);
    closesocket(s);

    s = socket(2, DATAGRAM, 0);
    ADDRESS to = at(host, ECHO), other = at(host, OTHER_PORT);
    n = 3000;
    setsockopt(s, SOL, SO_RCVTIMEO, &n, 4);
    n = sizeof a;
    check("a datagram", sendto(s, "ping", 4, 0, &to, sizeof to) == 4 && recvfrom(s, text, 100, 0, &a, &n) == 4 && a.ip == host && a.port == to.port && !memcmp(text, "ping", 4));
    check("a long one", sendto(s, big, 1400, 0, &to, sizeof to) == 1400 && recv(s, big + 2000, 2000, 0) == 1400 && !memcmp(big, big + 2000, 1400));
    check("an answer from another port", sendto(s, "where?", 6, 0, &other, sizeof other) == 6 && recvfrom(s, text, 100, 0, &a, &n) == 4 && a.port != other.port && a.ip == host);
    closesocket(s);

    s = call(host, ECHO);
    send(s, "x", 1, 0);
    shutdown(s, 1);
    t = GetTickCount();
    check("no more from us, then its end", recv(s, text, 1, 0) == 1 && recv(s, text, 1, 0) == 0 && GetTickCount() - t < 9000);
    closesocket(s);
    s = call(host, DEAF);                               /* the program ends with this one full */
    DWORD k = 1;
    ioctlsocket(s, FIONBIO, &k);
    int none = 0, went = 0;                             /* until half a second long nothing of it goes */
    for (int i = 0, part; i < 1000 && none < 50; i++) { part = send(s, big, sizeof big, 0); none = failed(part, LATER) ? none + 1 : 0; went += part > 0 ? part : 0; Sleep(10); }
    check("one that does not listen", none == 50);
    if (none < 50) printf("%d bytes went\n", went);
}

int WinMainCRTStartup(void *instance, void *prior, const WCHAR *args, int show) {
    DWORD data[101];
    char arg[40];
    (void)instance; (void)prior; (void)show;
    data[100] = 0x55aa;
    check("Winsock", !WSAStartup(0x202, data) && (data[0] & 0xffff) == 0x202 && data[100] == 0x55aa);
    names();
    streams();
    datagrams();
    events();
    WideCharToMultiByte(0, 0, args, -1, arg, sizeof arg, 0, 0);
    if (arg[0] >= '1' && arg[0] <= '9') {
        int what = 0;                                   /* the second word */
        for (int i = 0; arg[i]; i++) if (arg[i] == ' ') { what = arg[i + 1]; arg[i] = 0; }
        old = what == 'o';
        host = inet_addr(arg);
        if (what == 'b') check("it breaks off, and comes back", breaks(22)); else if (what == 's') brief(); else network();
    }
    if (!strcmp(arg, "none")) {
        check("no network", call(0x0101a8c0, 80) == (SOCKET)NO && WSAGetLastError() == UNREACHABLE);
        check("no names", !gethostbyname("pxa.test") && WSAGetLastError() == 11001);
    }
    WSACleanup();
    printf("%u wrong\n", wrong);
    return wrong;
}
