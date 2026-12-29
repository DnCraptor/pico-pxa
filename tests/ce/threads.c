/*
 * pico-pxa: threads, waits, events, mutexes, semaphores and critical sections, as a program for
 * Windows CE uses them. Every line ends with "ok" if it is right; the exit code is the number of
 * lines that are not.
 * SPDX-License-Identifier: MIT
 */
typedef unsigned short WCHAR;
typedef unsigned int DWORD;
typedef void *HANDLE;
typedef DWORD (*START)(void *);

void NKDbgPrintfW(const WCHAR *, ...);
DWORD GetTickCount(void);
HANDLE CreateThread(void *, DWORD, START, void *, DWORD, DWORD *);
void ExitThread(DWORD) __attribute__((noreturn));
int TerminateThread(HANDLE, DWORD);
DWORD SuspendThread(HANDLE), ResumeThread(HANDLE);
int SetThreadPriority(HANDLE, int), GetThreadPriority(HANDLE);
int GetExitCodeThread(HANDLE, DWORD *);
void Sleep(DWORD);
DWORD WaitForSingleObject(HANDLE, DWORD), WaitForMultipleObjects(DWORD, const HANDLE *, int, DWORD);
HANDLE CreateEventW(void *, int, int, const WCHAR *);
int EventModify(HANDLE, DWORD);
HANDLE CreateMutexW(void *, int, const WCHAR *);
int ReleaseMutex(HANDLE);
HANDLE CreateSemaphoreW(void *, int, int, const WCHAR *);
int ReleaseSemaphore(HANDLE, int, int *);
int CloseHandle(HANDLE);
DWORD GetLastError(void), TlsCall(DWORD, DWORD);
int TlsSetValue(DWORD, void *);
int FlushInstructionCache(HANDLE, const void *, DWORD);
typedef struct { DWORD w[5]; } CRITICAL_SECTION;
void InitializeCriticalSection(CRITICAL_SECTION *), EnterCriticalSection(CRITICAL_SECTION *), LeaveCriticalSection(CRITICAL_SECTION *);

/* What the SDK's headers make of these */
#define KDATA 0xFFFFC800u
#define GetCurrentThreadId() (((volatile DWORD *)(KDATA + 4))[1])
#define TlsSlots (*(DWORD *volatile *)KDATA)
#define GetCurrentThread() ((HANDLE)0x41)
#define PulseEvent(e) EventModify(e, 1)
#define ResetEvent(e) EventModify(e, 2)
#define SetEvent(e) EventModify(e, 3)
enum { INFINITE = -1, WAIT_TIMEOUT = 258, WAIT_FAILED = -1, CREATE_SUSPENDED = 4 };

static int bad;
static volatile unsigned counter;
static void line(const WCHAR *what, int ok) {
    NKDbgPrintfW(L"%s: %s\r\n", what, ok ? L"ok" : L"WRONG");
    bad += !ok;
}
static HANDLE start(START fn, unsigned arg) { return CreateThread(0, 0, fn, (void *)arg, 0, 0); }
static DWORD join(HANDLE h) {
    DWORD code = 0;
    WaitForSingleObject(h, INFINITE);
    GetExitCodeThread(h, &code);
    CloseHandle(h);
    return code;
}

/* ---- threads that only compute: stopped anywhere, their translated code thrown away meanwhile ---- */

static volatile unsigned running, rounds;
static __attribute__((noinline)) unsigned mix(unsigned v) { return v & 8 ? v * 40503 : v >> 3 | v << 29; }
static DWORD compute(void *arg) {               /* registers, flags, the stack, calls, a loop in one region */
    unsigned a = (unsigned)arg, c = ~a, buffer[16];
    for (unsigned round = rounds; round; round--) {
        for (int i = 0; i < 16; i++) { a = a * 69069 + 1; buffer[i] = a ^ c; }
        for (int i = 0; i < 16; i++) {
            c ^= mix(buffer[i]);
            for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xedb88320 : c >> 1;
        }
        unsigned long long wide = (unsigned long long)a * c;
        c += (unsigned)(wide >> 32) + (a > c ? 3 : 5) + (a << (c & 7));
    }
    return c;
}
/* Other code each time, so that what was at an address before does not come back there */
#define OTHER(n) static __attribute__((noinline)) unsigned other##n(unsigned v) { \
    for (int i = 0; i < n % 5 + 1; i++) { if (v & n) v += n * 77; else v ^= v >> (n % 7 + 1); if (v > n * 1000u) v -= n; } \
    return v * n + (v >> n); }
OTHER(1) OTHER(2) OTHER(3) OTHER(4) OTHER(5) OTHER(6) OTHER(7) OTHER(8)
static unsigned (*const others[])(unsigned) = { other1, other2, other3, other4, other5, other6, other7, other8 };
static DWORD flusher(void *arg) {
    unsigned n = 0;
    (void)arg;
    while (running) {
        Sleep(1);
        FlushInstructionCache((HANDLE)0x42, 0, 0);
        for (unsigned i = 0; i < n % 9; i++) counter += others[(n + i) & 7](n);
        n++;
    }
    return n;
}
static void computing(void) {
    enum { N = 6 };
    HANDLE h[N], f;
    DWORD want[N], t;
    int right = 0;
    for (rounds = 8;; rounds *= 2) {            /* 30 ms or more each, whatever the speed */
        t = GetTickCount();
        want[0] = compute(0);
        if (GetTickCount() - t >= 30) break;
    }
    for (unsigned i = 1; i < N; i++) want[i] = compute((void *)(i * 12345));
    running = 1;
    for (unsigned i = 0; i < N; i++) h[i] = start(compute, i * 12345);
    f = start(flusher, 0);
    SetThreadPriority(f, 1);
    for (unsigned i = 0; i < N; i++) right += join(h[i]) == want[i];
    running = 0;
    line(L"6 threads compute while their code is flushed", right == N && join(f) > 50);
    counter = 0;
}

static volatile unsigned turns[2];
static DWORD take_turns(void *arg) { while (running) turns[(unsigned)arg]++; return 0; }
static void sharing(void) {
    running = 1;
    HANDLE a = start(take_turns, 0), b = start(take_turns, 1);
    Sleep(350);                                 /* 100 ms each, in turn */
    running = 0;
    join(a);
    join(b);
    line(L"two equal threads share the time", turns[0] > turns[1] / 4 && turns[1] > turns[0] / 4);
}

/* ---- a counter that is not atomic ---- */

static CRITICAL_SECTION section;
static HANDLE mutex;
static DWORD count_cs(void *arg) {
    for (int i = 0; i < 400; i++) {
        EnterCriticalSection(&section);
        EnterCriticalSection(&section);
        unsigned v = counter;
        for (volatile int k = 0; k < 20; k++);
        counter = v + 1;
        LeaveCriticalSection(&section);
        LeaveCriticalSection(&section);
    }
    return (DWORD)arg;
}
static DWORD count_mutex(void *arg) {
    for (int i = 0; i < 400; i++) {
        WaitForSingleObject(mutex, INFINITE);
        unsigned v = counter;
        for (volatile int k = 0; k < 20; k++);
        counter = v + 1;
        ReleaseMutex(mutex);
    }
    return (DWORD)arg;
}
static void counting(void) {
    HANDLE h[4];
    unsigned codes = 0;
    InitializeCriticalSection(&section);
    for (unsigned i = 0; i < 4; i++) h[i] = start(count_cs, i + 1);
    for (unsigned i = 0; i < 4; i++) codes += join(h[i]);
    line(L"4 threads, a critical section", counter == 1600 && codes == 10);
    counter = 0;
    mutex = CreateMutexW(0, 0, 0);
    for (unsigned i = 0; i < 4; i++) h[i] = start(count_mutex, i + 1);
    for (unsigned i = 0; i < 4; i++) join(h[i]);
    line(L"4 threads, a mutex", counter == 1600);
    line(L"a mutex of nobody", !ReleaseMutex(mutex) && GetLastError() == 288);
}

/* ---- objects ---- */

static DWORD leave_mutex(void *arg) { WaitForSingleObject((HANDLE)arg, INFINITE); ExitThread(5); }
static DWORD wait_for(void *arg) { DWORD r = WaitForSingleObject((HANDLE)arg, INFINITE); counter++; return r; }
static void objects(void) {
    HANDLE a = CreateEventW(0, 0, 0, L"automatic"), m = CreateEventW(0, 1, 0, 0), h[4], both[2] = { a, m };
    DWORD t = GetTickCount(), r = WaitForSingleObject(a, 30);
    t = GetTickCount() - t;
    line(L"a wait of 30 ms", r == WAIT_TIMEOUT && t >= 30 && t < 60);
    SetEvent(a);
    line(L"an automatic event", WaitForSingleObject(a, 0) == 0 && WaitForSingleObject(a, 0) == WAIT_TIMEOUT);
    SetEvent(m);
    line(L"a manual event", WaitForMultipleObjects(2, both, 0, INFINITE) == 1 && WaitForSingleObject(m, 0) == 0);
    ResetEvent(m);
    line(L"it is reset", WaitForMultipleObjects(2, both, 0, 5) == WAIT_TIMEOUT);
    HANDLE same = CreateEventW(0, 0, 0, L"automatic");
    DWORD exists = GetLastError();
    SetEvent(same);
    line(L"an event by its name", exists == 183 && WaitForSingleObject(a, 0) == 0);
    CloseHandle(same);

    counter = 0;
    for (int i = 0; i < 4; i++) h[i] = start(wait_for, (unsigned)(i < 2 ? a : m));
    Sleep(5);
    PulseEvent(m);
    SetEvent(a);
    Sleep(5);
    unsigned three = counter;
    SetEvent(a);
    for (int i = 0; i < 4; i++) join(h[i]);
    line(L"a pulse for two, two sets for one each", three == 3 && counter == 4 && WaitForSingleObject(m, 0) == WAIT_TIMEOUT);

    join(start(leave_mutex, (unsigned)mutex));
    line(L"an abandoned mutex", WaitForSingleObject(mutex, INFINITE) == 0x80 && ReleaseMutex(mutex));
    CloseHandle(a);
    line(L"a handle that was closed", WaitForSingleObject(a, 0) == (DWORD)WAIT_FAILED && GetLastError() == 6);
}

/* ---- two threads and a buffer of four ---- */

static HANDLE room, full;
static unsigned ring[4];
static DWORD produce(void *arg) {
    for (unsigned i = 0; i < (unsigned)arg; i++) {
        WaitForSingleObject(room, INFINITE);
        ring[i & 3] = i * i;
        ReleaseSemaphore(full, 1, 0);
    }
    return 0;
}
static void buffer(void) {
    unsigned wrong = 0;
    int before = -1;
    room = CreateSemaphoreW(0, 4, 4, 0);
    full = CreateSemaphoreW(0, 0, 4, 0);
    HANDLE h = start(produce, 1000);
    for (unsigned i = 0; i < 1000; i++) {
        WaitForSingleObject(full, INFINITE);
        wrong += ring[i & 3] != i * i;
        ReleaseSemaphore(room, 1, &before);
    }
    join(h);
    line(L"1000 numbers through two semaphores", !wrong && !ReleaseSemaphore(room, 1, 0) && GetLastError() == 298);
}

/* ---- priorities, stopping ---- */

static volatile unsigned stage;
static DWORD note(void *arg) { stage = stage * 10 + (unsigned)arg; return 0; }
static DWORD spin(void *arg) { while (arg == 0) counter++; return 0; }
static DWORD hold(void *arg) {                  /* the lowest has the section, the middle one computes, the first waits */
    (void)arg;
    EnterCriticalSection(&section);
    stage = 1;
    for (volatile int i = 0; i < 30000; i++);
    stage = 2;
    LeaveCriticalSection(&section);
    return 0;
}
static void priorities(void) {
    HANDLE h[3], slow, middle;
    stage = 0;
    for (unsigned i = 0; i < 3; i++) {          /* made in the order 1 2 3, wanted 3 2 1 */
        h[i] = CreateThread(0, 0, note, (void *)(i + 1), CREATE_SUSPENDED, 0);
        SetThreadPriority(h[i], 6 - i);
        ResumeThread(h[i]);
    }
    for (int i = 0; i < 3; i++) join(h[i]);
    line(L"the first by priority runs first", stage == 321);

    stage = 0;
    h[0] = CreateThread(0, 0, note, (void *)7, CREATE_SUSPENDED, 0);
    SetThreadPriority(h[0], 1);
    unsigned not_yet = stage;
    ResumeThread(h[0]);
    line(L"a higher one runs at once", !not_yet && stage == 7 && GetThreadPriority(h[0]) == 0x7fffffff);
    CloseHandle(h[0]);

    counter = stage = 0;
    SetThreadPriority(GetCurrentThread(), 1);
    slow = start(hold, 0);
    SetThreadPriority(slow, 6);
    while (!stage) Sleep(1);
    middle = start(spin, 0);
    Sleep(3);
    EnterCriticalSection(&section);             /* without its priority the slow one would never run */
    line(L"who holds a section inherits", stage == 2);
    LeaveCriticalSection(&section);
    SetThreadPriority(GetCurrentThread(), 3);

    unsigned was = counter;
    for (int i = 0; i < 50 && counter == was; i++) Sleep(10);
    int moves = counter != was;
    SuspendThread(middle);
    was = counter;
    Sleep(20);
    line(L"a suspended thread stands", moves && counter == was);
    ResumeThread(middle);
    Sleep(20);
    moves = counter != was;
    TerminateThread(middle, 77);
    line(L"it goes on, and is terminated", moves && join(middle) == 77);
    join(slow);
}

static DWORD own_slot(void *arg) {
    DWORD slot = (DWORD)arg, id = GetCurrentThreadId(), new = TlsSlots[slot];
    TlsSlots[slot] = id;
    for (int i = 0; i < 5; i++) Sleep(1);
    return !new && TlsSlots[slot] == id && GetCurrentThreadId() == id;
}
static void data(void) {
    DWORD slot = TlsCall(0, 0), id = 0;
    TlsSetValue(slot, (void *)4711);
    HANDLE a = start(own_slot, slot), b = CreateThread(0, 0, own_slot, (void *)slot, 0, &id);
    line(L"each has its own data", id && id != GetCurrentThreadId() && join(a) == 1 && join(b) == 1 && TlsSlots[slot] == 4711);
}

static HANDLE ping, pong;
static DWORD answer(void *arg) {
    for (unsigned i = 0; i < (unsigned)arg; i++) { WaitForSingleObject(ping, INFINITE); SetEvent(pong); }
    return 0;
}
static void speed(void) {
    enum { N = 10000 };
    ping = CreateEventW(0, 0, 0, 0);
    pong = CreateEventW(0, 0, 0, 0);
    HANDLE h = start(answer, N);
    DWORD t = GetTickCount();
    for (int i = 0; i < N; i++) { SetEvent(ping); WaitForSingleObject(pong, INFINITE); }
    t = GetTickCount() - t;
    join(h);
    NKDbgPrintfW(L"%u switches with events: %u ms\r\n", 2 * N, t);
}

static DWORD last(void *arg) { Sleep(1); while (arg == 0) counter++; return 0; }

int WinMainCRTStartup(void) {
    DWORD t = GetTickCount();
    computing();
    sharing();
    counting();
    objects();
    buffer();
    priorities();
    data();
    speed();
    line(L"100 threads, one after another", ({ int n = 0; for (int i = 0; i < 100; i++) { stage = 0; join(start(note, i)); n += stage == i; } n == 100; }));
    start(last, 0);                             /* the program ends with its first thread */
    Sleep(3);
    NKDbgPrintfW(L"%d wrong, %u ms\r\n", bad, GetTickCount() - t);
    return bad;
}
