/*
 * pico-pxa: https by wininet.dll. "tls.exe HOST": with tests/net/services.py on that computer; "tls.exe HOST short" does
 * less; "tls.exe https://ADDRESS": what is there: how it answers, how long that takes, and the text's beginning.
 * For the test's time \\PXA\\roots.pem is the test's authority; one that is there already stays, and some lines are WRONG then.
 * Every line of the test ends with ok or WRONG.
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR;
typedef unsigned int DWORD;
typedef void *HANDLE;
typedef struct { DWORD bytes; void *next; const char *headers; DWORD n_headers, headers_total; void *at; DWORD n, total, low, high; } BUFFERS;

int printf(const char *, ...), sprintf(char *, const char *, ...);
DWORD GetTickCount(void), GetLastError(void);
void SetLastError(DWORD), Sleep(DWORD);
HANDLE CreateEventW(void *, int, int, const WCHAR *);
int EventModify(HANDLE, DWORD), CloseHandle(HANDLE), DeleteFileW(const WCHAR *), WriteFile(HANDLE, const void *, DWORD, DWORD *, void *), CreateDirectoryW(const WCHAR *, void *);
DWORD WaitForSingleObject(HANDLE, DWORD);
HANDLE CreateFileW(const WCHAR *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
int strcmp(const char *, const char *), strncmp(const char *, const char *, unsigned);
char *strstr(const char *, const char *), *strcpy(char *, const char *);
int WideCharToMultiByte(DWORD, DWORD, const WCHAR *, int, char *, int, const char *, int *);

typedef void CALLBACK_(HANDLE, DWORD, DWORD, void *, DWORD);
HANDLE InternetOpenA(const char *, DWORD, const char *, const char *, DWORD), InternetConnectA(HANDLE, const char *, DWORD, const char *, const char *, DWORD, DWORD, DWORD);
HANDLE InternetOpenUrlA(HANDLE, const char *, const char *, DWORD, DWORD, DWORD), HttpOpenRequestA(HANDLE, const char *, const char *, const char *, const char *, const char **, DWORD, DWORD);
int InternetCloseHandle(HANDLE), HttpSendRequestA(HANDLE, const char *, DWORD, const void *, DWORD), HttpSendRequestExA(HANDLE, BUFFERS *, BUFFERS *, DWORD, DWORD), HttpEndRequestA(HANDLE, BUFFERS *, DWORD, DWORD);
int HttpQueryInfoA(HANDLE, DWORD, void *, DWORD *, DWORD *), InternetReadFile(HANDLE, void *, DWORD, DWORD *), InternetWriteFile(HANDLE, const void *, DWORD, DWORD *);
CALLBACK_ *InternetSetStatusCallbackA(HANDLE, CALLBACK_ *);
int InternetSetOptionA(HANDLE, DWORD, const void *, DWORD), InternetQueryOptionA(HANDLE, DWORD, void *, DWORD *);

enum { HTTP = 3, SECURE = 0x00800000, TO_HTTP = 0x8000, ANY_DATE = 0x2000, ANY_NAME = 0x1000, ASYNC = 0x10000000, STATUS = 19, NUMBER = 0x20000000, CUSTOM = 65535 };
enum { O_USER = 43, O_PASSWORD, O_SECURITY = 31, O_URL = 34, O_BITS = 36, ANY_AUTHORITY = 0x100, PENDING = 997 };
enum { RSA = 4443, EC, OLD, STRANGER, NEW };

/* tests/net/tls/root.pem: its key is gone */
static const char authority[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIEBDCCAmygAwIBAgIUeLxdN4u7TbRGvwXZEsq1wDaZvgQwDQYJKoZIhvcNAQEL\n"
    "BQAwIjEgMB4GA1UEAwwXcGljby1weGEgdGVzdCBhdXRob3JpdHkwHhcNMjYwMTAx\n"
    "MDAwMDAwWhcNNDkxMjMxMDAwMDAwWjAiMSAwHgYDVQQDDBdwaWNvLXB4YSB0ZXN0\n"
    "IGF1dGhvcml0eTCCAaIwDQYJKoZIhvcNAQEBBQADggGPADCCAYoCggGBAJZ6racu\n"
    "4Hx3XZBn32vnkBJn869oxAvfGORohLfUDUWnVPuBYHQcvpi7NFoOQWDmD0Sxsm3Y\n"
    "97KZ36pIarwBTrk7Dkz13WGAjEELTGjAvCbWcKBPkMcd8Q5I/sMh5kDe/VyeGEEd\n"
    "dcEtXmMZK3dU9DakwhHAVVSZuI95aD63jB+nyEia2upUeHDtBLQoqqAAx1+iaZaI\n"
    "zRFp9Mnn/Flvh0I795+2nXBPDcM7TaV+wKJ2+ocrO3+nrQixEapNoi84R+xEVqAV\n"
    "+lZYzUxD1YYku2wxpVz5sIF3yTPJN4blo3UGb3iO658vZ6xA2IvxjsDyngS759hg\n"
    "oqW3fMzsmjJoEyuF8S4OftdWMdOc7YdglvgvxILT196+Tsdfywhm4+3KEFtfjHCu\n"
    "Mopq7znS8Edj2Mt13ldCImEeXGFr0zSHdnrenPu9YpN06N/Oe2RB0dgoBTHlGAZD\n"
    "1RMWTQm69DveFY3pGWU+PkWcfdgaiYOdmyoWZPSJ7W/+0PYJFEwyVuxgWwIDAQAB\n"
    "ozIwMDAPBgNVHRMBAf8EBTADAQH/MB0GA1UdDgQWBBR3YrPSvqcBr7cCxFUw2PPn\n"
    "8EgtwDANBgkqhkiG9w0BAQsFAAOCAYEAFQbYugvBkVH9HnL+++P/YkpYyZFXdWA0\n"
    "4b6QMeJp6qrkQx0qYnX5bMxz5uIonbdkw67/YqYbyju0Jxeu2wuOOmEviCnwl4NX\n"
    "3F7T1f2z0OXBzNnGizAPFvwFTEQZ2tqT/NrTTHR3JCbjQj+QXKQxntmJ1/64EBZF\n"
    "NhANakOgf4TXx4r3DI1hNPKH4BOQPHwxqEaBhZ41RpAeZuSWMA5z+udqTx4Mtgyf\n"
    "omo0BV3eca88lD2Y+yEvbutLkVW2QnxHIzPYVFeopa4D9HtIBe9CiJeosp/zzXbv\n"
    "UPOk1bE/QFAlian84Zl2RC+ibrwsNGLP3Q6gpaqHX0ACSqB3HKgxT/1zWWWpXROm\n"
    "ZlJEoAQfjdwObv3VhA3aRllRLpyBWOUoTBrsyb+KJf3gIsrS1t6+S5MmgbS52HBM\n"
    "i3Sulcdhbq45TWFdCICtqRmBEzga0Cy6feHLF2gNF9P/9A5bFHn0BkhDyfpPHQzp\n"
    "zxenpWxDuESDN6yiYC9aM/RiksFegRNz\n"
    "-----END CERTIFICATE-----\n";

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
static HANDLE done;                                     /* with calls that do not wait */
static DWORD result, error;

static HANDLE request(HANDLE c, const char *verb, const char *path, const void *data, DWORD n, DWORD flags) {
    const HANDLE h = HttpOpenRequestA(c, verb, path, 0, 0, 0, flags, 0);
    if (h && HttpSendRequestA(h, 0, 0, data, n)) return h;
    const DWORD e = GetLastError();
    InternetCloseHandle(h);
    SetLastError(e);
    return 0;
}
static const char *all(HANDLE h) {                      /* its text; closes it */
    DWORD n = 0;
    text[0] = 0;
    if (h && (InternetReadFile(h, text, sizeof text - 1, &n) || (done && GetLastError() == PENDING && !WaitForSingleObject(done, 30000) && result))) text[n] = 0;
    if (h) InternetCloseHandle(h);
    return text;
}
static int bytes_from(HANDLE h, DWORD at, DWORD most) {
    DWORD n = 0;
    while (at < most && InternetReadFile(h, big, sizeof big, &n) && n) for (DWORD i = 0; i < n; i++, at++) if ((unsigned char)big[i] != pattern(at)) return printf("byte %d\n", at), 0;
    return at == most && InternetReadFile(h, big, 1, &n) && !n;
}
static char where[2][20];
static void link_of(HANDLE h, int i) { DWORD k = 20; strcpy(where[i], "X-Connection"); if (!HttpQueryInfoA(h, CUSTOM, where[i], &k, 0)) where[i][0] = 0; }
static void status(HANDLE h, DWORD context, DWORD what, void *info, DWORD n) {
    (void)h; (void)context; (void)n;
    if (what == 100) { result = ((DWORD *)info)[0]; error = ((DWORD *)info)[1]; EventModify(done, 3); }
}

static DWORD any_name;                                  /* the computer's address is not in the certificates */
static HANDLE open_(const char *proxy, DWORD flags) {
    const HANDLE i = InternetOpenA("pxa", proxy ? 3 : 0, proxy, 0, flags);
    InternetSetOptionA(i, O_SECURITY, &any_name, 4);
    return i;
}
static void test(const char *host) {
    HANDLE i = open_(0, 0), c = InternetConnectA(i, host, RSA, 0, 0, HTTP, 0, 0), h;
    DWORD n, k = 4, t = GetTickCount(), v = 0;
    char url[100];
    h = request(c, 0, "/hello", 0, 0, SECURE);
    if (failed(h != 0, 12038)) {
        printf("it has another address than its certificate: from now on that may be\n");
        any_name = ANY_NAME;
        InternetSetOptionA(c, O_SECURITY, &any_name, 4);
        InternetSetOptionA(i, O_SECURITY, &any_name, 4);
        t = GetTickCount();
        h = request(c, 0, "/hello", 0, 0, SECURE);
    }
    t = GetTickCount() - t;
    check("https, RSA", h != 0);
    printf("%d ms\n", t);
    check("the cipher's bits", InternetQueryOptionA(h, O_BITS, &v, &k) && (v == 128 || v == 256) && InternetQueryOptionA(h, O_SECURITY, &v, &k) && v == (0x20000001 | any_name));
    link_of(h, 0);
    check("the text", !strcmp(all(h), "hello, CE\n"));
    h = request(c, 0, "/hello", 0, 0, SECURE);
    link_of(h, 1);
    all(h);
    check("the connection stays", where[0][0] && !strncmp(where[0], where[1], 2) && strcmp(where[0], where[1]));
    all(request(c, 0, "/once", 0, 0, SECURE));
    Sleep(500);
    t = GetTickCount();
    h = request(c, 0, "/hello", 0, 0, SECURE);
    t = GetTickCount() - t;
    check("a new one, the server knows us", !strcmp(all(h), "hello, CE\n"));
    printf("%d ms\n", t);

    const DWORD most = brief ? 40000 : 150000;
    sprintf(url, "/bytes?%d", most);
    t = GetTickCount();
    h = request(c, 0, url, 0, 0, SECURE);
    check("many bytes", h && bytes_from(h, 0, most));
    t = GetTickCount() - t;
    printf("%d KB/s\n", most / (t ? t : 1));
    InternetCloseHandle(h);
    h = request(c, 0, "/chunked?20000", 0, 0, SECURE);
    check("in chunks", h && bytes_from(h, 0, 20000));
    InternetCloseHandle(h);
    h = request(c, 0, "/cut", 0, 0, SECURE);
    check("one that breaks off", h && InternetReadFile(h, big, 1000, &n) && n == 100 && failed(InternetReadFile(h, big, 1000, &n), 12030));
    InternetCloseHandle(h);
    for (DWORD j = 0; j < sizeof big; j++) big[j] = (char)pattern(j);
    BUFFERS in = { .bytes = sizeof in, .total = sizeof big };
    h = HttpOpenRequestA(c, "POST", "/crc", 0, 0, 0, SECURE, 0);
    int well = HttpSendRequestExA(h, &in, 0, 0, 0);
    for (DWORD at = 0; well && at < sizeof big; at += n) well = InternetWriteFile(h, big + at, 8000, &n) && n == 8000;
    check("InternetWriteFile", well && HttpEndRequestA(h, 0, 0, 0) && !strcmp(all(h), "60493cec"));
    check("a cookie for https only", InternetCloseHandle(request(c, 0, "/set", 0, 0, SECURE)) && (h = request(c, 0, "/echo", 0, 0, SECURE)) && strstr(all(h), "five=5"));
    check("from https to http: no", failed(request(c, 0, "/http", 0, 0, SECURE) != 0, 12040));
    check("if the program allows it", (h = request(c, 0, "/http", 0, 0, SECURE | TO_HTTP)) && (k = sizeof url, InternetQueryOptionA(h, O_URL, url, &k)) && !strncmp(url, "http://", 7) && strstr(all(h), "GET /echo ") && strstr(text, "one=1") && !strstr(text, "five"));
    InternetCloseHandle(c);
    c = InternetConnectA(i, host, 4080, 0, 0, HTTP, 0, 0);
    check("from http to https", (h = request(c, 0, "/https", 0, 0, 0)) && (k = sizeof url, InternetQueryOptionA(h, O_URL, url, &k)) && !strncmp(url, "https://", 8) && strstr(all(h), "GET /echo "));

    t = GetTickCount();
    sprintf(url, "https://%s:%d/hello", host, EC);
    check("ECDSA, ChaCha20", !strcmp(all(InternetOpenUrlA(i, url, 0, 0, 0, 0)), "hello, CE\n"));
    printf("%d ms\n", GetTickCount() - t);
    sprintf(url, "https://%s:%d/hello", host, OLD);
    check("a certificate that is too old", failed(InternetOpenUrlA(i, url, 0, 0, 0, 0) != 0, 12037));
    check("if the program allows it", !strcmp(all(InternetOpenUrlA(i, url, 0, 0, ANY_DATE, 0)), "hello, CE\n"));
    check("only that time", failed(InternetOpenUrlA(i, url, 0, 0, 0, 0) != 0, 12037));
    sprintf(url, "https://%s:%d/hello", host, STRANGER);
    check("one that nobody has signed", failed(InternetOpenUrlA(i, url, 0, 0, ANY_DATE | ANY_NAME, 0) != 0, 12045));
    c = InternetConnectA(i, host, STRANGER, 0, 0, HTTP, 0, 0);
    h = HttpOpenRequestA(c, 0, "/hello", 0, 0, 0, SECURE, 0);
    v = ANY_AUTHORITY | any_name;
    check("the same request again, allowed", failed(HttpSendRequestA(h, 0, 0, 0, 0), 12045) && InternetSetOptionA(h, O_SECURITY, &v, 4) && HttpSendRequestA(h, 0, 0, 0, 0) && !strcmp(all(h), "hello, CE\n"));
    sprintf(url, "https://%s:%d/hello", host, NEW);
    check("one that wants TLS 1.3", failed(InternetOpenUrlA(i, url, 0, 0, 0, 0) != 0, 12157));
    sprintf(url, "https://other.test:%d/hello", RSA);
    h = InternetOpenUrlA(i, url, 0, 0, 0, 0);
    if (any_name || failed(h != 0, 12007)) printf("another one's certificate: no such names here: ok\n");
    else check("another one's certificate", failed(h != 0, 12038) && !strcmp(all(InternetOpenUrlA(i, url, 0, 0, ANY_NAME, 0)), "hello, CE\n"));
    InternetCloseHandle(i);

    sprintf(url, "https=%s:4080", host);
    i = open_(url, 0);
    sprintf(url, "https://%s:%d/echo", host, RSA);
    check("a proxy that wants a password", failed(InternetOpenUrlA(i, url, 0, 0, 0, 0) != 0, 12029));
    c = InternetConnectA(i, host, RSA, 0, 0, HTTP, 0, 0);
    InternetSetOptionA(c, O_USER, "me", 2);
    InternetSetOptionA(c, O_PASSWORD, "x", 1);
    check("through it", (h = request(c, 0, "/echo", 0, 0, SECURE)) && !strncmp(all(h), "GET /echo HTTP/1.1\r\n", 20) && !strstr(text, "Proxy"));
    InternetCloseHandle(i);

    done = CreateEventW(0, 0, 0, 0);
    i = open_(0, ASYNC);
    InternetSetStatusCallbackA(i, status);
    sprintf(url, "https://%s:%d/hello", host, EC);
    check("a call that does not wait", failed(InternetOpenUrlA(i, url, 0, 0, 0, 1) != 0, PENDING) && !WaitForSingleObject(done, 30000) && result && !error && !strcmp(all((HANDLE)result), "hello, CE\n"));
    check("closing ends it", failed(InternetOpenUrlA(i, url, 0, 0, 0, 1) != 0, PENDING) && InternetCloseHandle(i) && !WaitForSingleObject(done, 30000) && !result && error == 12017);
}

static int look(const char *url) {
    HANDLE i = InternetOpenA("pico-pxa", 0, 0, 0, 0), h;
    DWORD t = GetTickCount(), n, k = sizeof text, all_of = 0;
    h = InternetOpenUrlA(i, url, 0, 0, 0, 0);
    if (!h) return printf("error %d\n", GetLastError()), 1;
    printf("%d ms\n", GetTickCount() - t);
    if (HttpQueryInfoA(h, 22, text, &k, 0)) printf("%s", text);
    k = 4;
    n = 0;
    InternetQueryOptionA(h, O_BITS, &n, &k);
    printf("%d bits\n\n", n);
    t = GetTickCount();
    while (InternetReadFile(h, text, sizeof text - 1, &n) && n) {
        text[all_of ? 0 : n < 500 ? n : 500] = 0;
        printf("%s", text);
        all_of += n;
    }
    printf("\n%d bytes, %d ms\n", all_of, GetTickCount() - t);
    InternetCloseHandle(i);
    return 0;
}

int WinMainCRTStartup(void *instance, void *prior, const WCHAR *args, int show) {
    static const WCHAR pem[] = L"\\PXA\\roots.pem";
    char arg[300];
    DWORD n;
    (void)instance; (void)prior; (void)show;
    WideCharToMultiByte(0, 0, args, -1, arg, sizeof arg, 0, 0);
    if (!arg[0]) return printf("tls.exe ADDRESS of the computer with tests/net/services.py, or https://...\n"), 1;
    if (!strncmp(arg, "http", 4)) return look(arg);
    for (int i = 0; arg[i]; i++) if (arg[i] == ' ') { brief = arg[i + 1] == 's'; arg[i] = 0; }
    CreateDirectoryW(L"\\PXA", 0);
    const HANDLE f = CreateFileW(pem, 0x40000000, 0, 0, 1, 0, 0);
    if (f != (HANDLE)-1) { WriteFile(f, authority, sizeof authority - 1, &n, 0); CloseHandle(f); }
    else printf("there is a \\PXA\\roots.pem already\n");
    test(arg);
    if (f != (HANDLE)-1) DeleteFileW(pem);
    printf("%u wrong\n", wrong);
    return (int)wrong;
}
