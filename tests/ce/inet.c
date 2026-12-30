/*
 * pico-pxa: wininet.dll. By itself: addresses, dates, cookies, and HTTP with a small server in a thread of this program,
 * also calls that do not wait. "inet.exe HOST": also HTTP and FTP with tests/net/services.py on that computer.
 * "inet.exe HOST short" does less. Every line ends with ok or WRONG.
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR, USHORT;
typedef unsigned int DWORD, SOCKET;
typedef void *HANDLE;
typedef struct { USHORT family, port; DWORD ip, zero[2]; } ADDRESS;
typedef struct { USHORT year, month, weekday, day, hour, minute, second, ms; } DATE;
typedef struct { DWORD bytes; char *name; DWORD n_name; int scheme; char *host; DWORD n_host; USHORT port, pad; char *user; DWORD n_user; char *password; DWORD n_password; char *path; DWORD n_path; char *extra; DWORD n_extra; } PARTS;
typedef struct { DWORD bytes; void *next; const char *headers; DWORD n_headers, headers_total; void *at; DWORD n, total, low, high; } BUFFERS;
typedef struct { DWORD attributes, times[6], high, low, object; WCHAR name[260]; } FOUND;

int printf(const char *, ...), sprintf(char *, const char *, ...);
DWORD GetTickCount(void), GetLastError(void);
void SetLastError(DWORD), Sleep(DWORD);
HANDLE CreateThread(void *, DWORD, DWORD (*)(void *), void *, DWORD, DWORD *), CreateEventW(void *, int, int, const WCHAR *);
int EventModify(HANDLE, DWORD);
DWORD WaitForSingleObject(HANDLE, DWORD);
int CloseHandle(HANDLE);
int memcmp(const void *, const void *, unsigned);
unsigned strlen(const char *), wcslen(const WCHAR *);
int strcmp(const char *, const char *), wcscmp(const WCHAR *, const WCHAR *), strncmp(const char *, const char *, unsigned);
char *strstr(const char *, const char *), *strcpy(char *, const char *);
int WideCharToMultiByte(DWORD, DWORD, const WCHAR *, int, char *, int, const char *, int *);
HANDLE CreateFileW(const WCHAR *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
int ReadFile(HANDLE, void *, DWORD, DWORD *, void *), DeleteFileW(const WCHAR *);

int WSAStartup(DWORD, void *);
SOCKET socket(int, int, int), accept(SOCKET, ADDRESS *, int *);
int bind(SOCKET, const ADDRESS *, int), listen(SOCKET, int), closesocket(SOCKET), send(SOCKET, const void *, int, int), recv(SOCKET, void *, int, int);

typedef void CALLBACK_(HANDLE, DWORD, DWORD, void *, DWORD);
HANDLE InternetOpenW(const WCHAR *, DWORD, const WCHAR *, const WCHAR *, DWORD), InternetOpenA(const char *, DWORD, const char *, const char *, DWORD);
HANDLE InternetConnectA(HANDLE, const char *, DWORD, const char *, const char *, DWORD, DWORD, DWORD), InternetConnectW(HANDLE, const WCHAR *, DWORD, const WCHAR *, const WCHAR *, DWORD, DWORD, DWORD);
HANDLE InternetOpenUrlA(HANDLE, const char *, const char *, DWORD, DWORD, DWORD), InternetOpenUrlW(HANDLE, const WCHAR *, const WCHAR *, DWORD, DWORD, DWORD);
HANDLE HttpOpenRequestA(HANDLE, const char *, const char *, const char *, const char *, const char **, DWORD, DWORD);
int InternetCloseHandle(HANDLE), HttpSendRequestA(HANDLE, const char *, DWORD, const void *, DWORD), HttpAddRequestHeadersA(HANDLE, const char *, DWORD, DWORD);
int HttpSendRequestExA(HANDLE, BUFFERS *, BUFFERS *, DWORD, DWORD), HttpEndRequestA(HANDLE, BUFFERS *, DWORD, DWORD);
int HttpQueryInfoA(HANDLE, DWORD, void *, DWORD *, DWORD *), HttpQueryInfoW(HANDLE, DWORD, void *, DWORD *, DWORD *);
int InternetReadFile(HANDLE, void *, DWORD, DWORD *), InternetWriteFile(HANDLE, const void *, DWORD, DWORD *), InternetQueryDataAvailable(HANDLE, DWORD *, DWORD, DWORD);
DWORD InternetSetFilePointer(HANDLE, int, void *, DWORD, DWORD);
CALLBACK_ *InternetSetStatusCallbackA(HANDLE, CALLBACK_ *);
int InternetSetOptionA(HANDLE, DWORD, const void *, DWORD), InternetQueryOptionA(HANDLE, DWORD, void *, DWORD *);
int InternetCrackUrlA(const char *, DWORD, DWORD, PARTS *), InternetCreateUrlA(const PARTS *, DWORD, char *, DWORD *);
int InternetCombineUrlA(const char *, const char *, char *, DWORD *, DWORD), InternetCanonicalizeUrlA(const char *, char *, DWORD *, DWORD);
int InternetCrackUrlW(const WCHAR *, DWORD, DWORD, void *), InternetCombineUrlW(const WCHAR *, const WCHAR *, WCHAR *, DWORD *, DWORD);
int InternetTimeToSystemTimeA(const char *, DATE *, DWORD), InternetTimeFromSystemTimeA(const DATE *, DWORD, char *, DWORD);
int InternetSetCookieA(const char *, const char *, const char *), InternetGetCookieA(const char *, const char *, char *, DWORD *);
int InternetGetLastResponseInfoA(DWORD *, char *, DWORD *);
HANDLE FtpFindFirstFileW(HANDLE, const WCHAR *, FOUND *, DWORD, DWORD), FtpOpenFileA(HANDLE, const char *, DWORD, DWORD, DWORD);
int InternetFindNextFileW(HANDLE, FOUND *);
DWORD FtpGetFileSize(HANDLE, DWORD *);
int FtpGetFileW(HANDLE, const WCHAR *, const WCHAR *, int, DWORD, DWORD, DWORD), FtpPutFileW(HANDLE, const WCHAR *, const WCHAR *, DWORD, DWORD);
int FtpDeleteFileA(HANDLE, const char *), FtpRenameFileA(HANDLE, const char *, const char *), FtpCreateDirectoryA(HANDLE, const char *), FtpRemoveDirectoryA(HANDLE, const char *);
int FtpSetCurrentDirectoryA(HANDLE, const char *), FtpGetCurrentDirectoryA(HANDLE, char *, DWORD *), FtpCommandA(HANDLE, int, DWORD, const char *, DWORD, HANDLE *);

enum { HTTP = 3, FTP = 1, ASYNC = 0x10000000, NO_REDIRECT = 0x00200000, NO_COOKIES = 0x00080000, STATUS = 19, LENGTH = 5, NUMBER = 0x20000000, SYSTEMTIME = 0x40000000, CUSTOM = 65535, OF_REQUEST = (int)0x80000000 };
enum { ADD = 0x20000000, IF_NEW = 0x10000000, COMMA = 0x40000000, REPLACE = (int)0x80000000, SMALL = 122, PENDING = 997 };

static unsigned wrong;
static int brief;
static void check(const char *what, int ok) {
    if (!ok) printf("(error %d) ", GetLastError());
    printf("%s: %s\n", what, ok ? "ok" : "WRONG");
    if (!ok) wrong++;
}
static int failed(int result, DWORD error) { return !result && GetLastError() == error; }
static unsigned char pattern(DWORD i) { return (unsigned char)(i * 7 + (i >> 8) * 13 + (i >> 16)); }
static char text[4096], big[40000];

/* ---- addresses ---- */

static int combined(const char *base, const char *url, DWORD flags, const char *want) {
    char to[200];
    DWORD n = sizeof to;
    if (base ? !InternetCombineUrlA(base, url, to, &n, flags) : !InternetCanonicalizeUrlA(url, to, &n, flags)) return printf("%s: no\n", url), 0;
    if (strcmp(to, want) || n != strlen(want)) return printf("%s: %s\n", url, to), 0;
    return 1;
}
static int is(const char *s, DWORD n, const char *want) { return n == strlen(want) && !memcmp(s, want, n); }
static void addresses(void) {
    static const char url[] = "http://me:pass%20word@pxa.test:8080/a/b%20c?q=1#x";
    char host[20] = "", user[20] = "", password[20] = "", path[40] = "", t[100];
    PARTS p = { .bytes = sizeof p, .n_name = 1, .n_host = 1, .n_user = 1, .n_password = 1, .n_path = 1, .n_extra = 1 };
    check("InternetCrackUrl, pointers", InternetCrackUrlA(url, 0, 0, &p) && is(p.name, p.n_name, "http") && p.scheme == 3 && is(p.host, p.n_host, "pxa.test") && p.port == 8080 && is(p.user, p.n_user, "me") &&
          is(p.password, p.n_password, "pass%20word") && is(p.path, p.n_path, "/a/b%20c") && is(p.extra, p.n_extra, "?q=1#x"));
    PARTS q = { .bytes = sizeof q, .host = host, .n_host = 20, .user = user, .n_user = 20, .password = password, .n_password = 20, .path = path, .n_path = 40 };
    check("copies", InternetCrackUrlA(url, 0, 0x10000000, &q) && !strcmp(host, "pxa.test") && !strcmp(user, "me") && !strcmp(password, "pass word") && !strcmp(path, "/a/b c?q=1#x") && q.n_path == 12);
    q.n_host = 4;
    check("a buffer that is too small", failed(InternetCrackUrlA(url, 0, 0, &q), SMALL) && q.n_host == 9);
    struct { DWORD bytes; WCHAR *name; DWORD n; int scheme; WCHAR *host; DWORD n_host; USHORT port, pad; DWORD rest[8]; } w = { .bytes = 60, .n_host = 1 };
    check("W", InternetCrackUrlW(L"ftp://pxa.test/x", 0, 0, &w) && w.scheme == 1 && w.port == 21 && w.n_host == 8 && w.host[0] == 'p');
    check("what is none", failed(InternetCrackUrlA("/just/a/path", 0, 0, &p), 12006) && failed(InternetCrackUrlA("http:/x", 0, 0, &p), 12005));
    PARTS c = { .bytes = sizeof c, .name = "http", .host = "pxa.test", .port = 81, .user = "me", .password = "x", .path = "/a b", .extra = "?1" };
    DWORD n = sizeof t;
    check("InternetCreateUrl", InternetCreateUrlA(&c, 0x80000000, t, &n) && !strcmp(t, "http://me:x@pxa.test:81/a%20b?1"));
    n = 5;
    check("its length", failed(InternetCreateUrlA(&c, 0x80000000, t, &n), SMALL) && n == 32);
    static const char base[] = "http://h/a/b/c?q";
    check("InternetCombineUrl", combined(base, "d", 0, "http://h/a/b/d") & combined(base, "../d?r", 0, "http://h/a/d?r") & combined(base, "/x/./y/../z", 0, "http://h/x/z") & combined(base, "?new", 0, "http://h/a/b/c?new") &
          combined(base, "#place", 0, "http://h/a/b/c?q#place") & combined(base, "//other/x", 0, "http://other/x") & combined(base, "FTP://f/y", 0, "ftp://f/y") & combined(base, "../../../g", 0, "http://h/g") &
          combined(base, "mailto:me@x", 0, "mailto:me@x") & combined(base, "..", 0, "http://h/a/"));
    check("InternetCanonicalizeUrl", combined(0, "HTTP://h:80", 0, "http://h/") & combined(0, "http://h/a b\\c/<x>", 0, "http://h/a%20b/c/%3Cx%3E") & combined(0, "http://h/a%20b", 0, "http://h/a%20b") &
          combined(0, "http://h/a b", 0x20000000, "http://h/a b") & combined(0, "http://h/a/../b", 0x08000000, "http://h/a/../b"));
    WCHAR wt[40];
    n = 40;
    check("W, not ASCII", InternetCombineUrlW(L"http://h/", L"\x436", wt, &n, 0) && !wcscmp(wt, L"http://h/%D0%B6"));
}
static void dates_and_cookies(void) {
    static const char *const same[] = { "Sun, 06 Nov 1994 08:49:37 GMT", "Sunday, 06-Nov-94 08:49:37 GMT", "Sun Nov  6 08:49:37 1994" };
    DATE d;
    int well = 1;
    for (int i = 0; i < 3; i++) well &= InternetTimeToSystemTimeA(same[i], &d, 0) && d.year == 1994 && d.month == 11 && d.day == 6 && d.weekday == 0 && d.hour == 8 && d.minute == 49 && d.second == 37;
    check("three kinds of dates", well);
    check("a date's text", InternetTimeFromSystemTimeA(&d, 0, text, 30) && !strcmp(text, same[0]) && failed(InternetTimeFromSystemTimeA(&d, 0, text, 10), SMALL));
    DWORD n = 100;
    check("cookies", InternetSetCookieA("http://c.test/a/b", 0, "x=1; path=/") && InternetSetCookieA("http://c.test/a/b", "y", "2") && InternetSetCookieA("http://w.c.test/", 0, "z=3; domain=.c.test") &&
          InternetGetCookieA("http://c.test/a/c", 0, text, &n) && strlen(text) == 13 && strstr(text, "x=1") && strstr(text, "y=2") && strstr(text, "z=3"));
    n = 100;
    check("another path", InternetGetCookieA("http://c.test/ab", 0, text, &n) && !strstr(text, "y=2") && strstr(text, "x=1"));
    InternetSetCookieA("http://c.test/", 0, "x=1; path=/; expires=Sun, 06 Nov 1994 08:49:37 GMT");
    n = 100;
    check("one is over, one by its name", InternetGetCookieA("http://c.test/", 0, text, &n) && !strcmp(text, "z=3") && (n = 100, InternetGetCookieA("http://c.test/a/", "y", text, &n)) && !strcmp(text, "y=2"));
    n = 100;
    check("none for others", failed(InternetGetCookieA("http://d.test/", 0, text, &n), 259) && failed(InternetGetCookieA("http://bc.test/", 0, text, &n), 259));
}

/* ---- with a server here ---- */

static DWORD serve(void *arg) {                         /* the third connection says nothing */
    const SOCKET s = (SOCKET)arg;
    static char ask[1000];
    for (int i = 0;; i++) {
        const SOCKET c = accept(s, 0, 0);
        int n = 0, k;
        if (c == ~0u) return 0;
        while (n < 999 && (k = recv(c, ask + n, 999 - n, 0)) > 0) { ask[n += k] = 0; if (strstr(ask, "\r\n\r\n") || ask[0] == 22) break; }         /* 22: TLS */
        if (!strncmp(ask, "GET /silent", 11)) { while (recv(c, ask, 1, 0) > 0) { } closesocket(c); continue; }
        static const char answer[] = "HTTP/1.1 200 Fine\r\nContent-Type: text/plain\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n";
        send(c, answer, sizeof answer - 1, 0);
        if (!strncmp(ask, "GET /late", 9)) Sleep(300);
        send(c, "5\r\n, CE\n\r\n0\r\n\r\n", 15, 0);
        closesocket(c);
    }
}
static HANDLE done;
static struct { DWORD n, seen, context, result, error, bytes, last; HANDLE handle, created; char name[20]; } heard;
static void status(HANDLE h, DWORD context, DWORD what, void *info, DWORD bytes) {
    const DWORD *r = info;
    heard.n++;
    heard.context = context;
    heard.last = what;
    if (what < 32) heard.seen |= 1u << what;
    if (what == 10) { DWORD k = 0; for (const char *s = info; k < 19 && s[k]; k++) heard.name[k] = s[k]; heard.bytes = bytes; }
    if (what == 60) heard.created = (HANDLE)r[0];
    if (what == 100) { heard.handle = h; heard.result = r[0]; heard.error = r[1]; EventModify(done, 3); }
}
static int completes(DWORD ms) { return WaitForSingleObject(done, ms) == 0; }
static void local(void) {
    DWORD data[101], n = 0, k;
    char t[100];
    WSAStartup(0x202, data);
    const SOCKET s = socket(2, 1, 0);
    const ADDRESS at = { 2, 0x4823, 0x0100007f, { 0, 0 } };                    /* 9032 */
    check("a server", !bind(s, &at, 16) && !listen(s, 5));
    CloseHandle(CreateThread(0, 0, serve, (void *)s, 0, 0));
    HANDLE i = InternetOpenA("pxa", 0, 0, 0, 0), h = InternetOpenUrlA(i, "http://127.0.0.1:9032/x", 0, 0, 0, 0);
    check("InternetOpenUrl", h != 0);
    check("InternetReadFile", InternetReadFile(h, t, 100, &n) && n == 10 && !memcmp(t, "hello, CE\n", 10) && InternetReadFile(h, t, 100, &n) && !n);
    k = sizeof t;
    check("HttpQueryInfo", HttpQueryInfoA(h, 20, t, &k, 0) && !strcmp(t, "Fine") && (k = 4, HttpQueryInfoA(h, STATUS | NUMBER, &n, &k, 0)) && n == 200 && k == 4);
    k = 4;
    check("W: the length in bytes", failed(HttpQueryInfoW(h, 1, t, &k, 0), SMALL) && k == 22 && HttpQueryInfoW(h, 1, t, &k, 0) && k == 20 && !wcscmp((WCHAR *)t, L"text/plain"));
    k = sizeof t;
    check("InternetQueryOption: the address", InternetQueryOptionA(h, 34, t, &k) && !strcmp(t, "http://127.0.0.1:9032/x"));
    check("the handle's kind", (k = 4, InternetQueryOptionA(h, 9, &n, &k)) && n == 13 && InternetQueryOptionA(i, 9, &n, &k) && n == 1);
    check("InternetCloseHandle", InternetCloseHandle(h) && !InternetCloseHandle(h) && !InternetReadFile(h, t, 1, &n));
    k = 300;
    InternetSetOptionA(i, 6, &k, 4);
    const DWORD from = GetTickCount();
    check("a time limit", failed(InternetOpenUrlA(i, "http://127.0.0.1:9032/silent", 0, 0, 0, 0) != 0, 12002) && GetTickCount() - from < 3000);
    check("nobody there", failed(InternetOpenUrlA(i, "http://127.0.0.1:9033/", 0, 0, 0, 0) != 0, 12029));
    check("a server without TLS", failed(InternetOpenUrlA(i, "https://127.0.0.1:9032/", 0, 0, 0, 0) != 0, 12157));
    check("not an address", failed(InternetOpenUrlA(i, "nothing", 0, 0, 0, 0) != 0, 12005));
    InternetCloseHandle(i);

    done = CreateEventW(0, 0, 0, 0);
    i = InternetOpenA("pxa", 0, 0, 0, ASYNC);
    check("InternetSetStatusCallback", !InternetSetStatusCallbackA(i, status) && InternetSetStatusCallbackA(i, status) == status);
    check("a call that does not wait", failed(InternetOpenUrlA(i, "http://127.0.0.1:9032/late", 0, 0, 0, 77) != 0, PENDING) && completes(5000) && heard.result && !heard.error && heard.context == 77 && heard.created == (HANDLE)heard.result);
    check("what it told", (heard.seen & 0x300c00) == 0x300c00 && !strcmp(heard.name, "127.0.0.1") && heard.bytes == 10);
    h = (HANDLE)heard.result;
    check("reading: there is a part", InternetQueryDataAvailable(h, &n, 0, 0) && n == 5);
    check("the rest later", failed(InternetReadFile(h, t, 10, &n), PENDING) && completes(5000) && heard.result == 1 && n == 10 && !memcmp(t, "hello, CE\n", 10));
    check("the end", (InternetReadFile(h, t, 10, &n) || (GetLastError() == PENDING && completes(5000))) && !n);
    InternetCloseHandle(h);
    check("the handle's last word", heard.last == 70);
    failed(InternetOpenUrlA(i, "http://127.0.0.1:9032/silent", 0, 0, 0, 78) != 0, PENDING);
    Sleep(100);
    check("closing ends it", InternetCloseHandle(heard.created) && completes(5000) && !heard.result && heard.error == 12017 && (Sleep(20), heard.last == 70));
    InternetCloseHandle(i);
    n = 0;                                              /* more than there are handles: each session takes its own along */
    for (int j = 0; j < 150; j++) {
        i = InternetOpenA("pxa", 0, 0, 0, 0);
        h = HttpOpenRequestA(InternetConnectA(i, "127.0.0.1", 9032, 0, 0, HTTP, 0, 0), 0, "/", 0, 0, 0, 0, 0);
        n += h != 0;
        if (j < 100) InternetOpenUrlA(i, "http://127.0.0.1:9033/", 0, 0, 0, 0);
        n += InternetCloseHandle(i);
    }
    check("closing a session closes all of it", n == 300);
    closesocket(s);
}

/* ---- with services.py ---- */

static HANDLE request(HANDLE c, const char *verb, const char *path, const char *headers, const void *data, DWORD n, DWORD flags) {
    const HANDLE h = HttpOpenRequestA(c, verb, path, 0, 0, 0, flags, 0);
    if (h && HttpSendRequestA(h, headers, headers ? ~0u : 0, data, n)) return h;
    const DWORD e = GetLastError();
    InternetCloseHandle(h);
    SetLastError(e);
    return 0;
}
static DWORD word(HANDLE h, DWORD what) { DWORD v = 0, k = 4; return HttpQueryInfoA(h, what | NUMBER, &v, &k, 0) ? v : ~0u; }
static const char *all(HANDLE h) {                      /* its text; closes it */
    DWORD n = 0;
    text[0] = 0;
    if (h && InternetReadFile(h, text, sizeof text - 1, &n)) text[n] = 0;
    if (h) InternetCloseHandle(h);
    return text;
}
static int bytes_from(HANDLE h, DWORD at, DWORD most) {                         /* to the end: that many well ones */
    DWORD n = 0;
    while (at < most && InternetReadFile(h, big, sizeof big, &n) && n) for (DWORD i = 0; i < n; i++, at++) if ((unsigned char)big[i] != pattern(at)) return printf("byte %d\n", at), 0;
    return at == most && InternetReadFile(h, big, 1, &n) && !n;
}
static char where[2][20];
static const char *link_of(HANDLE h, int i) { DWORD k = 20; strcpy(where[i], "X-Connection"); return HttpQueryInfoA(h, CUSTOM, where[i], &k, 0) ? where[i] : ""; }

static void http(const char *host) {
    HANDLE i = InternetOpenA("pxa/1.0", 0, 0, 0, 0), c = InternetConnectA(i, host, 4080, 0, 0, HTTP, 0, 0), h;
    DWORD n, k, t;
    char url[100];
    DATE d;
    h = request(c, 0, "/hello", 0, 0, 0, 0);
    check("HTTP: a request", h && word(h, STATUS) == 200 && word(h, LENGTH) == 10);
    k = sizeof d;
    check("a header that is a date", HttpQueryInfoA(h, 11 | SYSTEMTIME, &d, &k, 0) && d.year == 1994 && d.hour == 8);
    n = 0;
    char two[2][20] = { "X-Two", "x-two" };
    check("two of a name", (k = 20, HttpQueryInfoA(h, CUSTOM, two[0], &k, &n)) && (k = 20, HttpQueryInfoA(h, CUSTOM, two[1], &k, &n)) && n == 2 && !strcmp(two[0], "one") && !strcmp(two[1], "two") &&
          (k = 20, strcpy(two[0], "X-Two"), failed(HttpQueryInfoA(h, CUSTOM, two[0], &k, &n), 12150)));
    strcpy(two[0], "x-long");
    check("one in two lines", (k = 20, HttpQueryInfoA(h, CUSTOM, two[0], &k, 0)) && !strncmp(two[0], "first", 5) && strstr(two[0], "second"));
    k = sizeof text;
    check("all of them", HttpQueryInfoA(h, 22, text, &k, 0) && !strncmp(text, "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n", 43) && !strcmp(text + k - 4, "\r\n\r\n") && k == strlen(text));
    check("the text", !strcmp(all(h), "hello, CE\n"));
    HANDLE a = request(c, 0, "/hello", 0, 0, 0, 0), b;
    link_of(a, 0);
    all(a);
    b = request(c, 0, "/hello", 0, 0, 0, 0);
    link_of(b, 1);
    all(b);
    check("the connection stays", where[0][0] && !memcmp(where[0], where[1], 2) && strcmp(where[0], where[1]));
    all(request(c, 0, "/once", 0, 0, 0, 0));
    Sleep(500);
    check("the server has closed it", (h = request(c, 0, "/hello", 0, 0, 0, 0)) && !strcmp(all(h), "hello, CE\n"));

    const DWORD most = brief ? 50000 : 150000;
    t = GetTickCount();
    sprintf(url, "/bytes?%d", most);
    h = request(c, 0, url, 0, 0, 0, 0);
    check("many bytes", h && bytes_from(h, 0, most));
    t = GetTickCount() - t;
    printf("%d KB/s\n", most / (t ? t : 1));
    check("InternetSetFilePointer", InternetSetFilePointer(h, (int)most - 10000, 0, 0, 0) == most - 10000 && bytes_from(h, most - 10000, most) && word(h, STATUS) == 200);
    InternetCloseHandle(h);
    h = request(c, 0, brief ? "/chunked?20000" : "/chunked?50000", 0, 0, 0, 0);
    check("in chunks", h && bytes_from(h, 0, brief ? 20000 : 50000));
    InternetCloseHandle(h);
    h = request(c, 0, "/stream", "Icy-MetaData: 1\r\n", 0, 0, 0);
    strcpy(two[0], "icy-metaint");
    k = 20;
    check("a radio's stream", h && word(h, STATUS) == 200 && HttpQueryInfoA(h, CUSTOM, two[0], &k, 0) && !strcmp(two[0], "8192") && bytes_from(h, 0, 30000));
    InternetCloseHandle(h);
    h = request(c, 0, "/cut", 0, 0, 0, 0);
    check("one that breaks off", h && InternetReadFile(h, big, 1000, &n) && n == 100 && failed(InternetReadFile(h, big, 1000, &n), 12030));
    InternetCloseHandle(h);
    h = request(c, "HEAD", "/bytes?5000", 0, 0, 0, 0);
    check("HEAD", h && word(h, LENGTH) == 5000 && InternetReadFile(h, big, 10, &n) && !n);
    InternetCloseHandle(h);
    h = request(c, 0, "/none", 0, 0, 0, 0);
    check("204", h && word(h, STATUS) == 204 && !*all(h));
    h = request(c, 0, "/nowhere", 0, 0, 0, 0);
    check("404 is an answer", h && word(h, STATUS) == 404 && !strcmp(all(h), "no\n"));
    check("100 first", (h = request(c, 0, "/hundred", 0, 0, 0, 0)) && word(h, STATUS) == 200 && InternetCloseHandle(h));

    static const char *const accept[] = { "text/*", "image/gif", 0 };
    h = HttpOpenRequestA(c, "POST", "/echo", 0, "http://from/", (const char **)accept, 0, 0);
    check("headers", HttpAddRequestHeadersA(h, "X-A: 1\r\nX-B: 2", ~0u, ADD) && failed(HttpAddRequestHeadersA(h, "X-A: 3", ~0u, IF_NEW), 12155) && HttpAddRequestHeadersA(h, "X-A: 4", ~0u, COMMA) &&
          HttpAddRequestHeadersA(h, "X-B:", ~0u, (DWORD)REPLACE) && failed(HttpAddRequestHeadersA(h, "X-C: 5", ~0u, (DWORD)REPLACE), 12150) && failed(HttpAddRequestHeadersA(h, "bad", ~0u, ADD), 12153));
    check("POST", HttpSendRequestA(h, "X-D: 6", ~0u, "a=b&c", 5) && !strncmp(all(h), "POST /echo HTTP/1.1\r\n", 21) && strstr(text, "\r\nX-A: 1, 4\r\n") && !strstr(text, "X-B") && strstr(text, "\r\nX-D: 6\r\n") &&
          strstr(text, "\r\nContent-Length: 5\r\n") && strstr(text, "\r\n\r\na=b&c") && strstr(text, "\r\nUser-Agent: pxa/1.0\r\n") && strstr(text, "\r\nAccept: text/*, image/gif\r\n") && strstr(text, "\r\nReferer: http://from/\r\n"));
    for (DWORD j = 0; j < sizeof big; j++) big[j] = (char)pattern(j);
    BUFFERS in = { .bytes = sizeof in, .total = sizeof big };
    h = HttpOpenRequestA(c, "POST", "/crc", 0, 0, 0, 0, 0);
    int well = HttpSendRequestExA(h, &in, 0, 0, 0);
    for (DWORD at = 0; well && at < sizeof big; at += n) well = InternetWriteFile(h, big + at, 8000, &n) && n == 8000;
    check("InternetWriteFile", well && failed(InternetReadFile(h, text, 1, &n), 12019) && HttpEndRequestA(h, 0, 0, 0) && word(h, STATUS) == 200 && !strcmp(all(h), "60493cec"));

    h = request(c, "POST", "/302?x", "Content-Type: a/b\r\n", "data", 4, 0);
    k = sizeof url;
    check("sent elsewhere: now GET", h && word(h, STATUS) == 200 && InternetQueryOptionA(h, 34, url, &k) && strstr(url, "/echo?x") && !strncmp(all(h), "GET /echo?x ", 12) && !strstr(text, "data") && !strstr(text, "Content-Type"));
    check("307: still POST", (h = request(c, "POST", "/307?y", 0, "data", 4, 0)) && !strncmp(all(h), "POST /echo?y ", 13) && strstr(text, "\r\n\r\ndata"));
    check("only if wanted", (h = request(c, 0, "/302", 0, 0, 0, NO_REDIRECT)) && word(h, STATUS) == 302 && InternetCloseHandle(h));
    check("in circles", failed(request(c, 0, "/loop", 0, 0, 0, 0) != 0, 12156));
    check("to https, which nobody knows", failed(request(c, 0, "/https", 0, 0, 0, 0) != 0, 12045));

    check("a password is wanted", (h = request(c, 0, "/secret", 0, 0, 0, 0)) && word(h, STATUS) == 401);
    InternetSetOptionA(c, 28, "aladdin", 7);
    InternetSetOptionA(c, 29, "open sesame", 11);
    check("the same request with one", HttpSendRequestA(h, 0, 0, 0, 0) && word(h, STATUS) == 200 && InternetCloseHandle(h));
    all(request(c, 0, "/set", 0, 0, 0, 0));
    check("the server's cookies", (h = request(c, 0, "/echo", 0, 0, 0, 0)) && strstr(all(h), "\r\nCookie: one=1\r\n") && (h = request(c, 0, "/echo", 0, 0, 0, NO_COOKIES)) && !strstr(all(h), "Cookie"));
    k = 1000;
    h = HttpOpenRequestA(c, 0, "/slow", 0, 0, 0, 0, 0);
    InternetSetOptionA(h, 6, &k, 4);
    check("one that is slow", failed(HttpSendRequestA(h, 0, 0, 0, 0), 12002));
    InternetCloseHandle(i);
    check("what was below is closed", !InternetCloseHandle(h) && !InternetCloseHandle(c));

    i = InternetOpenA("pxa", 0, 0, 0, 0);
    h = InternetOpenUrlA(i, "http://pxa.test:4080/other", 0, 0, 0, 0);
    if (h) check("names, and another computer", strstr(all(h), "\r\nHost: other.test:4080\r\n") != 0);
    else check("names, and another computer: no such names here", GetLastError() == 12007);
    InternetCloseHandle(i);
    sprintf(url, "http=%s:4080", host);
    i = InternetOpenA("pxa", 3, url, "<local>", 0);
    check("by a proxy", (h = InternetOpenUrlA(i, "http://no.such.name/echo", 0, 0, 0, 0)) && strstr(all(h), "GET http://no.such.name/echo HTTP/1.1\r\n") && strstr(text, "\r\nHost: no.such.name\r\n"));
    InternetCloseHandle(i);
}

static void ftp(const char *host) {
    HANDLE i = InternetOpenA("pxa", 0, 0, 0, 0), c, h, f;
    FOUND d;
    DWORD n, k, e;
    char url[100];
    check("FTP: a wrong password", failed(InternetConnectA(i, host, 4021, "pxa", "no", FTP, 0, 0) != 0, 12015));
    c = InternetConnectA(i, host, 4021, "pxa", "test", FTP, 0x08000000, 0);
    check("InternetConnect", c != 0);
    k = sizeof text;
    check("what the server said", InternetGetLastResponseInfoA(&e, text, &k) && !strcmp(text, "230 in\r\n"));
    h = FtpFindFirstFileW(c, L"*.*", &d, 0, 0);
    int files = 0, folders = 0, well = 0;
    if (h) do {
        if (d.attributes & 16) folders++; else files++;
        if (!wcscmp(d.name, L"two words.txt")) well = d.low == 10 && !d.high && d.times[4];
    } while (InternetFindNextFileW(h, &d));
    check("a list", h && files == 2 && folders == 2 && well && GetLastError() == 18);
    InternetCloseHandle(h);
    h = FtpFindFirstFileW(c, L"/dos/a*.txt", &d, 0, 0);
    check("a DOS list, a mask", h && !wcscmp(d.name, L"a b.txt") && d.low == 5 && !InternetFindNextFileW(h, &d));
    InternetCloseHandle(h);
    check("nothing found", failed(FtpFindFirstFileW(c, L"*.no", &d, 0, 0) != 0, 18));
    f = FtpOpenFileA(c, "numbers.bin", 0x80000000, 2, 0);
    check("FtpOpenFile", f && FtpGetFileSize(f, &n) == 50000);
    check("one at a time", failed(FtpDeleteFileA(c, "x"), 12110));
    check("50000 bytes", bytes_from(f, 0, 50000));
    InternetCloseHandle(f);
    f = FtpOpenFileA(c, "numbers.bin", 0x80000000, 2, 0);
    check("one that is not read to its end", f && InternetReadFile(f, big, 10, &n) && n == 10 && InternetCloseHandle(f));
    check("the folders", (k = sizeof text, FtpGetCurrentDirectoryA(c, text, &k)) && !strcmp(text, "/") && FtpSetCurrentDirectoryA(c, "pub") && (k = sizeof text, FtpGetCurrentDirectoryA(c, text, &k)) && !strcmp(text, "/pub") && k == 4);
    check("no such file", failed(FtpOpenFileA(c, "none", 0x80000000, 2, 0) != 0, 12003) && (k = sizeof text, InternetGetLastResponseInfoA(&e, text, &k)) && !strncmp(text, "550 ", 4));
    for (DWORD j = 0; j < sizeof big; j++) big[j] = (char)pattern(j);
    f = FtpOpenFileA(c, "new", 0x40000000, 2, 0);
    check("InternetWriteFile", f && InternetWriteFile(f, big, sizeof big, &n) && n == sizeof big && InternetCloseHandle(f));
    check("and back", (f = FtpOpenFileA(c, "new", 0x80000000, 2, 0)) && FtpGetFileSize(f, 0) == sizeof big && bytes_from(f, 0, sizeof big) && InternetCloseHandle(f));
    check("rename, delete, folders", FtpRenameFileA(c, "new", "old") && failed(FtpDeleteFileA(c, "new"), 12003) && FtpDeleteFileA(c, "old") && FtpCreateDirectoryA(c, "in") && FtpRemoveDirectoryA(c, "in"));
    check("FtpCommand", FtpCommandA(c, 0, 2, "NOOP", 0, 0) && FtpCommandA(c, 1, 2, "RETR deep.txt", 0, &f) && !strcmp(all(f), "deep"));
    HANDLE file = brief ? (HANDLE)-1 : CreateFileW(L"\\inet.tmp", 0x40000000, 0, 0, 2, 0, 0);
    if (file != (HANDLE)-1) {                           /* there is a card */
        CloseHandle(file);
        check("FtpGetFile", FtpGetFileW(c, L"/numbers.bin", L"\\inet.tmp", 0, 0, 2, 0) && failed(FtpGetFileW(c, L"/numbers.bin", L"\\inet.tmp", 1, 0, 2, 0), 80));
        file = CreateFileW(L"\\inet.tmp", 0x80000000, 1, 0, 3, 0, 0);
        well = 1;
        DWORD at = 0;
        while (ReadFile(file, big, sizeof big, &n, 0) && n) for (DWORD j = 0; j < n; j++, at++) well &= (unsigned char)big[j] == pattern(at);
        CloseHandle(file);
        check("its bytes", well && at == 50000);
        check("FtpPutFile", FtpPutFileW(c, L"\\inet.tmp", L"up", 2, 0) && (f = FtpOpenFileA(c, "up", 0x80000000, 2, 0)) && FtpGetFileSize(f, 0) == 50000 && bytes_from(f, 0, 50000) && InternetCloseHandle(f));
        DeleteFileW(L"\\inet.tmp");
    }
    InternetCloseHandle(c);
    sprintf(url, "ftp://%s:4021/numbers.bin", host);
    f = InternetOpenUrlA(i, url, 0, 0, 0, 0);
    check("ftp://", f && bytes_from(f, 0, 50000) && InternetCloseHandle(f));
    sprintf(url, "ftp://pxa:test@%s:4021/pub/", host);
    check("a folder as a page", (f = InternetOpenUrlA(i, url, 0, 0, 0, 0)) && strstr(all(f), "<a href=\"deep.txt\">deep.txt</a>"));
    InternetCloseHandle(i);
}

int WinMainCRTStartup(void *instance, void *prior, const WCHAR *args, int show) {
    char arg[40];
    (void)instance; (void)prior; (void)show;
    addresses();
    dates_and_cookies();
    local();
    WideCharToMultiByte(0, 0, args, -1, arg, sizeof arg, 0, 0);
    for (int i = 0; arg[i]; i++) if (arg[i] == ' ') { brief = arg[i + 1] == 's'; arg[i] = 0; }
    if (arg[0] >= '1' && arg[0] <= '9') { http(arg); ftp(arg); }
    printf("%u wrong\n", wrong);
    return wrong;
}
