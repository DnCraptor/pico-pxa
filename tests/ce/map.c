/*
 * pico-pxa: files as memory (CreateFileMapping, MapViewOfFile), and memory with a name. Works in \test map; one file
 * stays there: each run counts in it through a view that it leaves open, so the next one sees whether that is written
 * when a program ends. With "fault" it ends by an exception that nobody catches. Also here: a program that reserves far
 * more addresses than there is memory. Every line ends with ok or WRONG.
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR;
typedef unsigned int DWORD;
typedef void *HANDLE;

enum { READ = (int)0x80000000, WRITE = 0x40000000, CREATE_ALWAYS = 2, OPEN_EXISTING = 3, OPEN_ALWAYS = 4 };
enum { PAGE_READONLY = 2, PAGE_READWRITE = 4, MAP_WRITE = 2, MAP_READ = 4, MAP_ALL = 0xf001f };
#define NONE ((HANDLE)-1)

int printf(const char *, ...);
DWORD GetTickCount(void);
DWORD GetLastError(void);
void SetLastError(DWORD);
HANDLE CreateFileW(const WCHAR *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
HANDLE CreateFileForMappingW(const WCHAR *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
HANDLE CreateFileMappingW(HANDLE, void *, DWORD, DWORD, DWORD, const WCHAR *);
void *MapViewOfFile(HANDLE, DWORD, DWORD, DWORD, DWORD);
int UnmapViewOfFile(const void *);
int FlushViewOfFile(const void *, DWORD);
int ReadFile(HANDLE, void *, DWORD, DWORD *, void *);
int WriteFile(HANDLE, const void *, DWORD, DWORD *, void *);
DWORD SetFilePointer(HANDLE, int, int *, DWORD);
DWORD GetFileSize(HANDLE, DWORD *);
int CloseHandle(HANDLE);
int DeleteFileW(const WCHAR *);
int CreateDirectoryW(const WCHAR *, void *);
void GlobalMemoryStatus(DWORD *);
void *VirtualAlloc(void *, DWORD, DWORD, DWORD);
int VirtualFree(void *, DWORD, DWORD);
void *malloc(unsigned);
void free(void *);
void *memset(void *, int, unsigned);
int memcmp(const void *, const void *, unsigned);

static unsigned wrong;
static void check(const char *what, int ok) {
    if (!ok) printf("(error %u) ", GetLastError());
    printf("%s: %s\n", what, ok ? "ok" : "WRONG");
    wrong += !ok;
}

#define DIR L"\\test map"
#define A DIR L"\\a.dat"
#define B DIR L"\\b.dat"
#define LEFT DIR L"\\left.dat"
enum { SIZE = 300001, PAGE = 4096 };
static unsigned char data[SIZE], back[SIZE];
static DWORD n;

static DWORD left(void) { DWORD m[8] = { sizeof m }; GlobalMemoryStatus(m); return m[3]; }
static HANDLE make(const WCHAR *name, DWORD size) {
    HANDLE h = CreateFileW(name, READ | WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    return h != NONE && WriteFile(h, data, size, &n, 0) && n == size ? h : 0;
}
/* What is in the file: by its handle, or 0: it is closed */
static int has(HANDLE h, const unsigned char *want, DWORD size) {
    HANDLE f = h ? h : CreateFileW(A, READ, 0, 0, OPEN_EXISTING, 0, 0);
    DWORD at = SetFilePointer(f, 0, 0, 1);
    SetFilePointer(f, 0, 0, 0);
    int ok = GetFileSize(f, 0) == size && ReadFile(f, back, size, &n, 0) && n == size && !memcmp(back, want, size);
    SetFilePointer(f, (int)at, 0, 0);
    if (!h) CloseHandle(f);
    return ok;
}
static int zeros(const unsigned char *p, unsigned count) { while (count && !*p) p++, count--; return !count; }
static int fails(void *result, DWORD error) { return !result && GetLastError() == error; }

static void reads(void) {
    HANDLE h = make(A, SIZE), m;
    SetFilePointer(h, 1234, 0, 0);
    SetLastError(1);
    m = CreateFileMappingW(h, 0, PAGE_READONLY, 0, 0, 0);
    check("a mapping", m && !GetLastError());
    unsigned char *p = MapViewOfFile(m, MAP_READ, 0, 0, 0), *q, *r;
    check("the whole file", p && !((DWORD)p & (PAGE - 1)) && !memcmp(p, data, SIZE));
    check("zeros behind its end", p && zeros(p + SIZE, -SIZE & (PAGE - 1)));
    check("the file's position is its own", SetFilePointer(h, 0, 0, 1) == 1234 && ReadFile(h, back, 100, &n, 0) && !memcmp(back, data + 1234, 100));
    q = MapViewOfFile(m, MAP_READ, 0, 0x20000, 1000);
    check("a part of it is the same memory", q == p + 0x20000);
    check("not to be written", fails(MapViewOfFile(m, MAP_WRITE, 0, 0, 0), 5));
    check("behind its end", fails(MapViewOfFile(m, MAP_READ, 0, SIZE, 0), 87) && fails(MapViewOfFile(m, MAP_READ, 0, 0x40000, SIZE), 87) && fails(MapViewOfFile(m, MAP_READ, 1, 0, 1), 87));
    CloseHandle(h);
    check("the file's handle is closed", !CloseHandle(h) && UnmapViewOfFile(p) && !memcmp(q, data + 0x20000, 1000));
    r = MapViewOfFile(m, MAP_READ, 0, 0x40000, 0);
    check("the mapping has it still", r && !memcmp(r, data + 0x40000, SIZE - 0x40000));
    check("the mapping's too", CloseHandle(m) && fails(MapViewOfFile(m, MAP_READ, 0, 0, 0), 6) && !memcmp(r, data + 0x40000, 1000));
    check("a file in use stays", !DeleteFileW(A));
    check("no views any more", UnmapViewOfFile(q) && UnmapViewOfFile(r) && !UnmapViewOfFile(q) && GetLastError() == 487 && !UnmapViewOfFile(data));
    check("now it is free", DeleteFileW(A));
}

static void parts(void) {                       /* of a large file: each a block of its own */
    HANDLE h = make(A, SIZE), m = CreateFileMappingW(h, 0, PAGE_READWRITE, 0, 0, 0);
    int ok = 1;
    for (unsigned i = 0, x = 5; i < 60; i++) {
        x = x * 69069 + 1;
        unsigned from = x % SIZE & ~(i & 1 ? 0xffff : 0u), size = 1 + (x >> 9) % (SIZE - from);
        unsigned char *p = MapViewOfFile(m, MAP_READ, 0, from, size);
        ok &= p && !memcmp(p, data + from, size) && UnmapViewOfFile(p);
    }
    check("here and there", ok);
    unsigned char *p = MapViewOfFile(m, MAP_ALL, 0, 0x10000, 0x10000), *q = MapViewOfFile(m, MAP_WRITE, 0, 0x18000, 0x10000);
    p[0] = data[0x10000] ^= 0x55;
    p[0x9000] = data[0x19000] ^= 0x55;
    q[0x9000] = data[0x21000] ^= 0x55;
    q[0xffff] = data[0x27fff] ^= 0x55;
    check("two that overlap", p && q && UnmapViewOfFile(q) && UnmapViewOfFile(p) && has(h, data, SIZE));
    p = MapViewOfFile(m, MAP_WRITE, 0, 0x10000, 0x10000);
    memset(p + 0x8000, 7, 0x1000);
    memset(data + 0x18000, 7, 0x1000);
    q = MapViewOfFile(m, MAP_READ, 0, 0x18000, 0x10000);
    check("a new one has what the other has written", q != p + 0x8000 && !memcmp(q, data + 0x18000, 0x10000));
    check("all closed", UnmapViewOfFile(p) && UnmapViewOfFile(q) && CloseHandle(m) && CloseHandle(h) && has(0, data, SIZE) && DeleteFileW(A));
}

static void writes(void) {
    HANDLE h = make(A, SIZE), m = CreateFileMappingW(h, 0, PAGE_READWRITE, 0, 0, 0);
    unsigned char *p = MapViewOfFile(m, MAP_WRITE, 0, 0, 0), *q = MapViewOfFile(m, MAP_READ, 0, 0, 0);
    check("a view to write", p && p == q);
    for (unsigned i = 0; i < SIZE; i += 50000) p[i] = data[i] ^= 0xff;
    p[SIZE - 1] = data[SIZE - 1] ^= 0xff;
    p[SIZE] = 1;                                /* behind the end: goes nowhere */
    check("FlushViewOfFile", FlushViewOfFile(p, 0) && has(h, data, SIZE));
    p[4] = data[4] ^= 1;
    p[100000] ^= 1;
    check("a part of it", FlushViewOfFile(p, 5000) && has(h, data, SIZE));
    check("the rest", FlushViewOfFile(p + 98304, 4096) && !has(h, data, SIZE) && (data[100000] ^= 1, has(h, data, SIZE)));
    p[SIZE / 2] = data[SIZE / 2] ^= 1;
    SetFilePointer(h, 200000, 0, 0);
    data[200000] ^= 1;
    check("beside WriteFile", WriteFile(h, data + 200000, 1, &n, 0) && UnmapViewOfFile(p) && UnmapViewOfFile(q) && has(h, data, SIZE));
    check("the file has it all", CloseHandle(m) && CloseHandle(h) && has(0, data, SIZE));

    h = CreateFileW(A, READ | WRITE, 0, 0, OPEN_EXISTING, 0, 0);
    m = CreateFileMappingW(h, 0, PAGE_READWRITE, 0, SIZE + 10000, 0);
    p = MapViewOfFile(m, MAP_WRITE, 0, 0, 0);
    check("the file grows", m && GetFileSize(h, 0) == SIZE + 10000 && p && !memcmp(p, data, SIZE) && zeros(p + SIZE, 10000));
    p[SIZE + 9999] = 9;
    p[0] ^= 1;
    check("the first bytes alone", UnmapViewOfFile(p) && CloseHandle(m) && (m = CreateFileMappingW(h, 0, PAGE_READONLY, 0, 5000, 0)) != 0 && (p = MapViewOfFile(m, MAP_READ, 0, 0, 0)) != 0 &&
          p[0] == (data[0] ^ 1) && !memcmp(p + 1, data + 1, 4999) && fails(MapViewOfFile(m, MAP_READ, 0, 0, 5001), 87) && UnmapViewOfFile(p) && CloseHandle(m));
    SetFilePointer(h, SIZE + 9998, 0, 0);
    check("its last ones", ReadFile(h, back, 9, &n, 0) && n == 2 && !back[0] && back[1] == 9 && CloseHandle(h) && DeleteFileW(A));
}

static void refused(void) {
    HANDLE h = make(A, 100), m;
    CloseHandle(h);
    h = CreateFileW(A, READ, 0, 0, OPEN_EXISTING, 0, 0);
    check("a file that is only to be read", fails(CreateFileMappingW(h, 0, PAGE_READWRITE, 0, 0, 0), 5) && fails(CreateFileMappingW(h, 0, PAGE_READONLY, 0, 101, 0), 8));
    check("no kind of page", fails(CreateFileMappingW(h, 0, 0, 0, 0, 0), 87));
    CloseHandle(h);
    check("no file", fails(CreateFileMappingW(h, 0, PAGE_READONLY, 0, 0, 0), 6) && fails(CreateFileMappingW(0, 0, PAGE_READONLY, 0, 0, 0), 6));
    check("no file and no size", fails(CreateFileMappingW(NONE, 0, PAGE_READWRITE, 0, 0, 0), 87));
    h = make(B, 0);
    check("an empty file", fails(CreateFileMappingW(h, 0, PAGE_READWRITE, 0, 0, 0), 1006));
    CloseHandle(h);
    check("no mapping", fails(MapViewOfFile(h, MAP_READ, 0, 0, 0), 6) && fails(MapViewOfFile(0, MAP_READ, 0, 0, 0), 6));
    m = CreateFileMappingW(NONE, 0, PAGE_READWRITE, 0, 64 << 20, 0);
    check("more than there is", fails(MapViewOfFile(m, MAP_WRITE, 0, 0, 0), 8));
    unsigned char *p = MapViewOfFile(m, MAP_WRITE, 0, 32 << 20, 100000);
    HANDLE huge = CreateFileMappingW(NONE, 0, PAGE_READWRITE, 0, 0xfffff000, 0);
    check("4 GB", huge && fails(MapViewOfFile(huge, MAP_WRITE, 0, 0, 0), 8) && CloseHandle(huge));
    check("a part of it", p && zeros(p, 100000) && (p[99999] = 1) && UnmapViewOfFile(p) && (p = MapViewOfFile(m, MAP_WRITE, 0, 32 << 20, 100000)) != 0 && p[99999] == 1);
    UnmapViewOfFile(p);
    CloseHandle(m);

    /* CreateFileForMapping's handle goes with the mapping, or when there can be none */
    h = CreateFileForMappingW(A, READ, 0, 0, OPEN_EXISTING, 0, 0);
    m = CreateFileMappingW(h, 0, PAGE_READONLY, 0, 0, 0);
    p = MapViewOfFile(m, MAP_READ, 0, 0, 0);
    check("CreateFileForMapping", h != NONE && p && GetFileSize(h, 0) == 100 && !memcmp(p, data, 100));
    check("one handle to close", UnmapViewOfFile(p) && CloseHandle(m) && !CloseHandle(h) && DeleteFileW(A));
    h = CreateFileForMappingW(B, READ, 0, 0, OPEN_EXISTING, 0, 0);
    check("none", h != NONE && !CreateFileMappingW(h, 0, PAGE_READWRITE, 0, 0, 0) && GetLastError() == 5 && !CloseHandle(h) && DeleteFileW(B));
    check("no such file", CreateFileForMappingW(B, READ, 0, 0, OPEN_EXISTING, 0, 0) == NONE && GetLastError() == 2);
}

static void named(void) {
    HANDLE a = CreateFileMappingW(NONE, 0, PAGE_READWRITE, 0, 5000, L"some memory"), b;
    check("memory with a name", a && !GetLastError());
    int *p = MapViewOfFile(a, MAP_WRITE, 0, 0, 0), *q;
    check("zeros", p && zeros((unsigned char *)p, 5000));
    p[1000] = 77;
    b = CreateFileMappingW(NONE, 0, PAGE_READWRITE, 0, 99999, L"some memory");
    check("it is there already", b && GetLastError() == 183);
    q = MapViewOfFile(b, MAP_WRITE, 0, 0, 0);
    check("the same, and its size", q == p && fails(MapViewOfFile(b, MAP_WRITE, 0, 0, 6000), 87));
    check("it stays without a view", UnmapViewOfFile(p) && UnmapViewOfFile(q) && CloseHandle(a) && (q = MapViewOfFile(b, MAP_READ, 0, 4000, 4)) != 0 && *q == 77);
    CloseHandle(b);
    b = CreateFileMappingW(NONE, 0, PAGE_READWRITE, 0, 5000, L"some memory");
    check("a new one after the last handle", b && !GetLastError() && (p = MapViewOfFile(b, MAP_WRITE, 0, 0, 0)) != 0 && !p[1000] && *q == 77);
    check("all closed", UnmapViewOfFile(p) && UnmapViewOfFile(q) && CloseHandle(b));
}

/* The program wants its pages in one row, and takes them from the start */
static void reserve(void) {
    enum { COMMIT = 0x1000, RESERVE = 0x2000, RELEASE = 0x8000, BLOCK = 50000 };
    DWORD had = left(), n = 0, ok = 1;
    unsigned char *p = VirtualAlloc(0, 32 << 20, RESERVE, 1);
    check("32 MB of addresses", p && !((DWORD)p & (PAGE - 1)));
    for (unsigned i = 0; i < 30; i++) {
        unsigned char *q = VirtualAlloc(p + i * PAGE, PAGE, COMMIT, 4);
        ok &= q == p + i * PAGE && zeros(q, PAGE);
        memset(q, (int)i, PAGE);
    }
    check("pages of them", (int)ok);
    check("too far", fails(VirtualAlloc(p + (24 << 20), PAGE, COMMIT, 4), 8));
    unsigned char *q = VirtualAlloc(0, 256 * PAGE, RESERVE, 1);          /* too large for a hole before p */
    check("pages of a block behind it", q > p && VirtualAlloc(q, PAGE, COMMIT, 4) == q && VirtualAlloc(q + 255 * PAGE, PAGE, COMMIT, 4) == q + 255 * PAGE);
    check("that one released", q && VirtualFree(q, 0, RELEASE));
    void **all = 0, **b;
    while ((b = malloc(BLOCK)) != 0) { *b = all; all = b; memset(b + 1, 0xff, BLOCK - sizeof *b); n++; }
    printf("%u KB of %u for the heap\n", n * (BLOCK / 1000), had / 1000);
    check("the heap takes the rest", n * BLOCK > had - had / 8);
    for (unsigned i = 0; i < 30; i++) for (unsigned k = 0; k < PAGE; k++) ok &= p[i * PAGE + k] == i;
    check("the pages are as they were", (int)ok);
    check("no more of them", fails(VirtualAlloc(p + 30 * PAGE, PAGE, COMMIT, 4), 8));
    while ((b = all) != 0) { all = *b; free(b); }
    check("released", VirtualFree(p, 0, RELEASE) && left() == had);
}

int WinMainCRTStartup(HANDLE instance, HANDLE before, const WCHAR *line) {
    (void)instance; (void)before;
    CreateDirectoryW(DIR, 0);
    for (unsigned i = 0, x = 1; i < SIZE; i++) { x = x * 69069 + 1; data[i] = (unsigned char)(x >> 16); }
    CloseHandle(CreateFileMappingW(NONE, 0, PAGE_READWRITE, 0, 5000, L"some memory"));  /* so that the heap has begun */
    DWORD had = left();
    reads();
    parts();
    writes();
    refused();
    named();
    reserve();
    check("all memory is back", left() == had);

    HANDLE h = CreateFileW(LEFT, READ | WRITE, 0, 0, OPEN_ALWAYS, 0, 0);
    DWORD size = GetFileSize(h, 0), *p = MapViewOfFile(CreateFileMappingW(h, 0, PAGE_READWRITE, 0, 100000, 0), MAP_WRITE, 0, 0, 0);
    check("what the last run has left", p && p[0] == p[24999] && (size == 100000 ? p[0] : !size));
    p[24999] = ++p[0];
    printf("%u wrong; this was run %u\n", wrong, p[0]);
    if (line && line[0] == 'f') return *(volatile int *)0x70000000;
    return (int)wrong;
}
