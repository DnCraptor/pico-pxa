/*
 * pico-pxa: files, folders, streams, the registry and the calendar, as a program uses them. Works in
 * \test files and takes it away at the end; the registry's key stays and counts the runs, which
 * shows that it was kept. Every line ends with ok or WRONG.
 * SPDX-License-Identifier: MIT
 */
#include <stdarg.h>

typedef unsigned short WCHAR;
typedef unsigned int DWORD;
typedef void *HANDLE;
typedef struct { DWORD lo, hi; } FILETIME;
typedef struct { DWORD attributes; FILETIME made, used, written; DWORD size_high, size, oid; WCHAR name[260]; } FIND_DATA;
typedef struct { WCHAR year, month, weekday, day, hour, minute, second, ms; } SYSTEMTIME;
typedef void FILE;

#define GENERIC_READ 0x80000000
#define GENERIC_WRITE 0x40000000
#define NONE ((HANDLE)-1)
enum { CREATE_NEW = 1, CREATE_ALWAYS, OPEN_EXISTING, OPEN_ALWAYS, TRUNCATE_EXISTING };
#define HKCU ((HANDLE)0x80000001)
#define HKLM ((HANDLE)0x80000002)

int printf(const char *, ...);
DWORD GetTickCount(void);
DWORD GetLastError(void);
HANDLE CreateFileW(const WCHAR *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
int ReadFile(HANDLE, void *, DWORD, DWORD *, void *);
int WriteFile(HANDLE, const void *, DWORD, DWORD *, void *);
DWORD SetFilePointer(HANDLE, int, int *, DWORD);
int SetEndOfFile(HANDLE);
DWORD GetFileSize(HANDLE, DWORD *);
int GetFileTime(HANDLE, FILETIME *, FILETIME *, FILETIME *);
int SetFileTime(HANDLE, const FILETIME *, const FILETIME *, const FILETIME *);
int CloseHandle(HANDLE);
DWORD GetFileAttributesW(const WCHAR *);
int SetFileAttributesW(const WCHAR *, DWORD);
int DeleteFileW(const WCHAR *);
int MoveFileW(const WCHAR *, const WCHAR *);
int CopyFileW(const WCHAR *, const WCHAR *, int);
int CreateDirectoryW(const WCHAR *, void *);
int RemoveDirectoryW(const WCHAR *);
HANDLE FindFirstFileW(const WCHAR *, FIND_DATA *);
int FindNextFileW(HANDLE, FIND_DATA *);
int FindClose(HANDLE);
DWORD GetTempPathW(DWORD, WCHAR *);
DWORD GetTempFileNameW(const WCHAR *, const WCHAR *, DWORD, WCHAR *);
int GetDiskFreeSpaceExW(const WCHAR *, void *, void *, void *);
DWORD GetModuleFileNameW(HANDLE, WCHAR *, DWORD);
void GetSystemTime(SYSTEMTIME *);
int SystemTimeToFileTime(const SYSTEMTIME *, FILETIME *);
int FileTimeToSystemTime(const FILETIME *, SYSTEMTIME *);
int CompareFileTime(const FILETIME *, const FILETIME *);
FILE *fopen(const char *, const char *);
FILE *_wfopen(const WCHAR *, const WCHAR *);
FILE *_wfreopen(const WCHAR *, const WCHAR *, FILE *);
FILE *_getstdfilex(int);
int fclose(FILE *);
unsigned fread(void *, unsigned, unsigned, FILE *);
unsigned fwrite(const void *, unsigned, unsigned, FILE *);
int fprintf(FILE *, const char *, ...);
int fscanf(FILE *, const char *, ...);
char *fgets(char *, int, FILE *);
WCHAR *fgetws(WCHAR *, int, FILE *);
int fputws(const WCHAR *, FILE *);
int fputs(const char *, FILE *);
int fgetc(FILE *);
int fputc(int, FILE *);
int ungetc(int, FILE *);
int fseek(FILE *, int, int);
int ftell(FILE *);
int feof(FILE *);
FILE *_wfdopen(HANDLE, const WCHAR *);
int _setmode(FILE *, int);
double _hypot(double, double);
int sscanf(const char *, const char *, ...);
int swscanf(const WCHAR *, const WCHAR *, ...);
int _snprintf(char *, unsigned, const char *, ...);
char *strtok(char *, const char *);
int strtol(const char *, char **, int);
int _stricmp(const char *, const char *);
int strcmp(const char *, const char *);
int wcscmp(const WCHAR *, const WCHAR *);
int _wcsicmp(const WCHAR *, const WCHAR *);
WCHAR *wcscpy(WCHAR *, const WCHAR *);
unsigned wcslen(const WCHAR *);
int memcmp(const void *, const void *, unsigned);
int MultiByteToWideChar(DWORD, DWORD, const char *, int, WCHAR *, int);
int WideCharToMultiByte(DWORD, DWORD, const WCHAR *, int, char *, int, const char *, int *);
int RegCreateKeyExW(HANDLE, const WCHAR *, DWORD, WCHAR *, DWORD, DWORD, void *, HANDLE *, DWORD *);
int RegOpenKeyExW(HANDLE, const WCHAR *, DWORD, DWORD, HANDLE *);
int RegCloseKey(HANDLE);
int RegSetValueExW(HANDLE, const WCHAR *, DWORD, DWORD, const void *, DWORD);
int RegQueryValueExW(HANDLE, const WCHAR *, DWORD *, DWORD *, void *, DWORD *);
int RegDeleteValueW(HANDLE, const WCHAR *);
int RegDeleteKeyW(HANDLE, const WCHAR *);
int RegEnumValueW(HANDLE, DWORD, WCHAR *, DWORD *, DWORD *, DWORD *, void *, DWORD *);
int RegEnumKeyExW(HANDLE, DWORD, WCHAR *, DWORD *, DWORD *, WCHAR *, DWORD *, FILETIME *);
int RegFlushKey(HANDLE);

/* The compiler's own helpers for these are not CE's */
static int is_float(float f, unsigned bits) { union { float f; unsigned u; } v = { f }; return v.u == bits; }
static int is_double(double d, unsigned high) { union { double d; unsigned u[2]; } v = { d }; return v.u[1] == high && !v.u[0]; }

static unsigned wrong;
static void check(const char *what, int ok) {
    printf("%s: %s\n", what, ok ? "ok" : "WRONG");
    wrong += !ok;
}

#define DIR L"\\test files"
#define A DIR L"\\A.dat"
enum { SIZE = 300000 };
static unsigned char data[SIZE], back[SIZE];
static FIND_DATA fd;
static DWORD n;

static int all_read(HANDLE h, unsigned from, unsigned count) {
    return SetFilePointer(h, (int)from, 0, 0) == from && ReadFile(h, back, count, &n, 0) && n == count && !memcmp(back, data + from, count);
}

static void files(void) {
    HANDLE h, g;
    int ok, high = 0;
    for (unsigned i = 0, x = 1; i < SIZE; i++) { x = x * 69069 + 1; data[i] = (unsigned char)(x >> 16); }
    check("a new folder", CreateDirectoryW(DIR, 0) && GetFileAttributesW(DIR) == 0x10 && !CreateDirectoryW(DIR, 0) && GetLastError() == 183);
    check("no such file", CreateFileW(A, GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0) == NONE && GetLastError() == 2 && GetFileAttributesW(A) == ~0u);
    check("no such folder", CreateFileW(L"\\nowhere\\x", GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0) == NONE && GetLastError() == 3);
    h = CreateFileW(A, GENERIC_WRITE, 0, 0, CREATE_NEW, 0x80, 0);
    unsigned t = GetTickCount();
    check("written", h != NONE && WriteFile(h, data, SIZE, &n, 0) && n == SIZE && GetFileSize(h, 0) == SIZE);
    check("from where nothing is", !WriteFile(h, (void *)0x70000000, 9, &n, 0) && GetLastError() == 998 && !n && GetFileSize(h, 0) == SIZE);
    check("not for reading", !ReadFile(h, back, 1, &n, 0) && GetLastError() == 5 && !n);
    CloseHandle(h);
    unsigned t2 = GetTickCount();
    h = CreateFileW(DIR L"\\gone", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);      /* A.dat grows into what this one leaves */
    check("another one, deleted", h != NONE && WriteFile(h, data, 20000, &n, 0) && CloseHandle(h) && DeleteFileW(DIR L"\\gone"));
    check("it is there already", CreateFileW(A, GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0) == NONE && GetLastError() == 80);
    h = CreateFileW(L"test files/a.DAT", GENERIC_READ, 1, 0, OPEN_EXISTING, 0, 0);
    check("read whole", h != NONE && all_read(h, 0, SIZE));
    unsigned t3 = GetTickCount();
    check("at the end", ReadFile(h, back, 9, &n, 0) && !n);
    check("to where nothing is", !ReadFile(h, (void *)0x70000000, 9, &n, 0) || !n);
    check("the same before the end", SetFilePointer(h, 0, 0, 0) == 0 && !ReadFile(h, (void *)0x70000000, 9, &n, 0) && GetLastError() == 998 && !n && ReadFile(h, back, 9, &n, 0) && n == 9 && !memcmp(back, data, 9));
    check("half of it is left", SetFilePointer(h, -5, 0, 2) == SIZE - 5 && ReadFile(h, back, 9, &n, 0) && n == 5 && !memcmp(back, data + SIZE - 5, 5));
    ok = 1;
    for (unsigned i = 0, x = 7; i < 200; i++) { x = x * 69069 + 1; ok &= all_read(h, x % (SIZE - 700), x >> 8 & 511); }
    check("here and there", ok);
    check("before the start", SetFilePointer(h, -1, 0, 0) == ~0u && GetLastError() == 131);
    CloseHandle(h);
    check("a closed handle", !ReadFile(h, back, 1, &n, 0) && GetLastError() == 6);

    h = CreateFileW(A, GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_ALWAYS, 0, 0);
    ok = GetLastError() == 183 && SetFilePointer(h, SIZE + 1000, &high, 0) == SIZE + 1000 && GetFileSize(h, 0) == SIZE;
    ok &= WriteFile(h, "end", 3, &n, 0) && GetFileSize(h, 0) == SIZE + 1003 && all_read(h, SIZE - 100, 100) && ReadFile(h, back, 2000, &n, 0) && n == 1003;
    for (unsigned i = 0; i < 1000; i++) ok &= !back[i];
    check("longer, with zeros between", ok && !memcmp(back + 1000, "end", 3));
    check("shorter", SetFilePointer(h, 1000, 0, 0) == 1000 && SetEndOfFile(h) && GetFileSize(h, 0) == 1000);
    FILETIME ft;
    SYSTEMTIME st, today;
    GetSystemTime(&today);
    CloseHandle(h);
    h = CreateFileW(A, GENERIC_READ, 1, 0, OPEN_EXISTING, 0, 0);
    check("its time is this year's", GetFileTime(h, 0, 0, &ft) && FileTimeToSystemTime(&ft, &st) && st.year == today.year && st.month == today.month);
    CloseHandle(h);

    check("copied", CopyFileW(A, DIR L"\\Копия.dat", 1) && !CopyFileW(A, DIR L"\\Копия.dat", 1) && GetLastError() == 80);
    check("renamed", MoveFileW(DIR L"\\Копия.dat", DIR L"\\Второй файл.txt") && GetFileAttributesW(DIR L"\\Копия.dat") == ~0u && !MoveFileW(A, DIR L"\\Второй файл.txt") && GetLastError() == 183);
    unsigned count = 0, bytes = 0, special = 0;
    g = FindFirstFileW(DIR L"\\*.*", &fd);
    if (g != NONE) do { count++; bytes += fd.size; special += !wcscmp(fd.name, L"Второй файл.txt"); } while (FindNextFileW(g, &fd));
    check("found", count == 2 && bytes == 2000 && special == 1 && GetLastError() == 18 && FindClose(g) && !FindClose(g));
    g = FindFirstFileW(DIR L"\\a*.D?T", &fd);
    check("found by a pattern", g != NONE && !_wcsicmp(fd.name, L"a.dat") && fd.attributes == 0x20 && !FindNextFileW(g, &fd) && FindClose(g));
    check("nothing found", FindFirstFileW(DIR L"\\*.exe", &fd) == NONE && GetLastError() == 2);
    g = FindFirstFileW(L"\\Storage Card", &fd);
    check("the whole card is \\Storage Card", g != NONE && fd.attributes == 0x110 && FindClose(g) && GetFileAttributesW(L"\\Storage Card") == 0x10);
    WCHAR name[260];
    GetModuleFileNameW(0, name, 260);
    check("the program itself", GetFileAttributesW(L"\\") == 0x10 && name[0] == '\\');
    check("a folder that is not empty", !RemoveDirectoryW(DIR) && GetLastError() == 145 && !DeleteFileW(DIR) && GetLastError() == 5);
    unsigned long long left[3] = { 0 };
    check("free space", GetDiskFreeSpaceExW(L"\\", &left[0], &left[1], &left[2]) && left[0] && left[0] < left[1]);
    check("a temporary file", GetTempPathW(260, name) == 6 && GetTempFileNameW(name, L"pxa", 0, name + 100) && GetFileAttributesW(name + 100) == 0x20 && DeleteFileW(name + 100));
    printf("UTF-8 stays: \xd0\xaf\xd1\x91 \xe2\x80\x94, Latin-1 does not: \xe4\n");
    printf("%u bytes written in %u ms, read in %u ms\n", SIZE, t2 - t, t3 - t2);
}

/* A file open twice: who opens it says what the others may do */
static void shared(void) {
    enum { READ_WRITE = (int)(GENERIC_READ | GENERIC_WRITE) };
    const WCHAR *name = DIR L"\\shared.dat";
    HANDLE h = CreateFileW(name, (DWORD)READ_WRITE, 3, 0, CREATE_ALWAYS, 0, 0), g = CreateFileW(DIR L"\\SHARED.DAT", (DWORD)READ_WRITE, 3, 0, OPEN_EXISTING, 0, 0);
    check("a file open twice", h != NONE && g != NONE && WriteFile(h, data, 5000, &n, 0) && GetFileSize(g, 0) == 5000 && all_read(g, 0, 3000));
    check("each has its place in it", SetFilePointer(h, 0, 0, 1) == 5000 && WriteFile(h, data + 5000, 1000, &n, 0) && ReadFile(g, back, 3000, &n, 0) && n == 3000 && !memcmp(back, data + 3000, 3000));
    check("not if one wants it alone", CreateFileW(name, GENERIC_READ, 1, 0, OPEN_EXISTING, 0, 0) == NONE && GetLastError() == 32);
    check("the other one stays open", CloseHandle(h) && WriteFile(g, "end", 3, &n, 0) && all_read(g, 100, 5900) && GetFileSize(g, 0) == 6003 && !DeleteFileW(name) && GetLastError() == 32 && CloseHandle(g));
    h = CreateFileW(name, GENERIC_WRITE, 0, 0, OPEN_EXISTING, 0, 0);
    check("open alone", h != NONE && CreateFileW(name, GENERIC_READ, 3, 0, OPEN_EXISTING, 0, 0) == NONE && GetLastError() == 32 && CreateFileW(name, GENERIC_WRITE, 3, 0, OPEN_EXISTING, 0, 0) == NONE && CloseHandle(h));
    h = CreateFileW(name, GENERIC_READ, 1, 0, OPEN_EXISTING, 0, 0);
    check("only to be read", h != NONE && CreateFileW(name, GENERIC_WRITE, 3, 0, OPEN_EXISTING, 0, 0) == NONE && GetLastError() == 32 && (g = CreateFileW(name, GENERIC_READ, 1, 0, OPEN_EXISTING, 0, 0)) != NONE && all_read(g, 0, 6000) && all_read(h, 7, 5900) && CloseHandle(h) && CloseHandle(g));
    h = CreateFileW(name, GENERIC_READ, 3, 0, OPEN_EXISTING, 0, 0);
    int ok = all_read(h, 0, 500);
    g = CreateFileW(name, GENERIC_WRITE, 3, 0, OPEN_EXISTING, 0, 0);
    check("then one to write", ok && g != NONE && SetFilePointer(g, 500, 0, 0) == 500 && WriteFile(g, "abc", 3, &n, 0) && ReadFile(h, back, 4, &n, 0) && n == 4 && !memcmp(back, "abc", 3) && back[3] == data[503]);
    check("it does not write", !WriteFile(h, back, 1, &n, 0) && GetLastError() == 5 && !ReadFile(g, back, 1, &n, 0) && GetLastError() == 5 && CloseHandle(g));
    g = CreateFileW(name, GENERIC_WRITE, 3, 0, CREATE_ALWAYS, 0, 0);
    check("a new file in its place", g != NONE && GetLastError() == 183 && !GetFileSize(h, 0) && ReadFile(h, back, 1, &n, 0) && !n && CloseHandle(h) && CloseHandle(g) && DeleteFileW(name));
}

static void streams(void) {
    char line[100], word[20];
    int a = 0, b = 0, ok;
    float f = 0;
    double d = 0;
    FILE *s = fopen("\\test files\\text.txt", "w");
    check("fprintf", s && fprintf(s, "%s = %d\nline 2\n%s", "one", 1, "") > 0 && fputs("1.5 -2 0x1f\n", s) >= 0 && fputc('z', s) == 'z' && ftell(s) == 31 && !fclose(s));
    s = fopen("\\test files\\text.txt", "rb");
    check("a line ends with CR LF", s && fread(line, 1, 100, s) == 31 && !memcmp(line, "one = 1\r\nline 2\r\n1.5 -2 0x1f\r\nz", 31) && feof(s) && !fclose(s));
    s = fopen("\\test files\\text.txt", "r");
    ok = s && fgets(line, 100, s) && !strcmp(line, "one = 1\n") && ftell(s) == 9 && fgets(line, 4, s) && !strcmp(line, "lin");
    ok = ok && fgetc(s) == 'e' && ungetc('E', s) == 'E' && fgetc(s) == 'E' && fgets(line, 100, s) && !strcmp(line, " 2\n") && !feof(s);
    check("fgets, ungetc", ok);
    check("fscanf", fscanf(s, "%f%d%i", &f, &a, &b) == 3 && is_float(f, 0x3fc00000) && a == -2 && b == 31 && fgetc(s) == '\n' && fgetc(s) == 'z' && fgetc(s) == -1 && feof(s));
    check("fseek", !fseek(s, 9, 0) && !feof(s) && fgetc(s) == 'l' && !fseek(s, 2, 1) && fgetc(s) == 'e' && !fseek(s, -1, 2) && fgetc(s) == 'z');
    fclose(s);
    s = _wfopen(DIR L"\\text.txt", L"a+");
    check("append", s && fputws(L"\nend", s) >= 0 && !fseek(s, 30, 0) && fgetws((WCHAR *)line, 20, s) && !wcscmp((WCHAR *)line, L"z\n") && fgetc(s) == 'e' && !fclose(s));
    HANDLE h = CreateFileW(DIR L"\\text.txt", GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0);
    SetFilePointer(h, 9, 0, 0);
    s = _wfdopen(h, L"r");
    check("_wfdopen, _setmode", s && ftell(s) == 9 && fgets(line, 100, s) && !strcmp(line, "line 2\n") && _setmode(s, 0x8000) == 0x4000 && fgets(line, 100, s) && !strcmp(line, "1.5 -2 0x1f\r\n")
          && _setmode(s, 0x4000) == 0x8000 && !fclose(s) && !CloseHandle(h) && !_wfdopen(h, L"r"));
    s = fopen("\\test files\\text.txt", "wb");
    ok = s && fwrite("a\rb\r\n\r\x1azz", 1, 9, s) == 9 && !fclose(s) && (s = fopen("\\test files\\text.txt", "rt"));
    check("CR alone, Ctrl-Z", ok && fgetc(s) == 'a' && fgetc(s) == '\r' && fgetc(s) == 'b' && fgetc(s) == '\n' && fgetc(s) == '\r' && !feof(s) && fgetc(s) == -1 && feof(s) && !fclose(s));
    s = fopen("\\test files\\big", "w+b");
    ok = s != 0;
    for (unsigned i = 0; ok && i < 60000; i += 1000 + i / 9) ok = fwrite(data + i, 1, 1000 + i / 9, s) == 1000 + i / 9;
    fseek(s, 0, 0);
    ok = ok && fread(back, 1, 60000, s) == 60000 && !memcmp(back, data, 60000);
    for (unsigned i = 0, x = 3; ok && i < 300; i++) {
        x = x * 69069 + 1;
        unsigned at = (x >> 4) % 50000, k = i % 9 ? (x >> 20) % 60 : (x >> 20) % 9000;
        ok = !fseek(s, (int)at, 0);
        if (i % 3) ok &= fread(back, 1, k, s) == k && !memcmp(back, data + at, k) && ftell(s) == (int)(at + k);
        else { data[at] = (unsigned char)i; ok &= fputc(i, s) == (i & 255) && fwrite(data + at + 1, 1, k, s) == k; }
    }
    check("large and small pieces", ok && !fclose(s));
    check("closing it again, or what is no stream", fclose(s) == -1 && fclose((FILE *)1) == -1);
    s = _wfreopen(DIR L"\\out.txt", L"w", _getstdfilex(1));
    printf("not on the screen\n");
    fclose(_getstdfilex(1));
    check("stdout into a file and back", s == _getstdfilex(1) && (s = fopen("\\test files\\out.txt", "r")) && fgets(line, 100, s) && !strcmp(line, "not on the screen\n") && !fclose(s));

    ok = sscanf("  12, abc:x=ff 077 7", "%d, %[a-c]:x=%x %i%n", &a, word, &b, (int *)line, (int *)line + 1) == 4 && a == 12 && b == 255 && !strcmp(word, "abc") && *(int *)line == 63 && ((int *)line)[1] == 18;
    ok &= sscanf("1e3 -2.25x", "%lf%f%*c%d", &d, &f, &a) == 2 && is_double(d, 0x408f4000) && is_float(f, 0xc0100000) && sscanf("", "%d", &a) == -1 && sscanf("x", "%d", &a) == 0;
    ok &= sscanf("FONT Big one\n", "FONT %[^\n]", line) == 1 && !strcmp(line, "Big one") && swscanf(L"7 wide", L"%2d%s", &a, line) == 2 && a == 7 && !wcscmp((WCHAR *)line, L"wide");
    check("scanf", ok);
    char *p = line;
    ok = _snprintf(line, 100, "%5.2f|%-4d|%04x", 3.14159, 42, 0xab) == 15 && !strcmp(line, " 3.14|42  |00ab") && _snprintf(word, 4, "12345") == -1;
    ok &= !strcmp(strtok(line, "|"), " 3.14") && !strcmp(strtok(0, "|"), "42  ") && strtol("-0x1Fz", &p, 0) == -31 && *p == 'z' && !_stricmp("ABC", "abc") && _stricmp("a", "b") < 0;
    check("printf, strtok, strtol", ok);
    ok = _snprintf(line, 100, "%.12g %.15g %.10f %.0f", 1 / 3.0, 0.1, 2 / 3.0, 123456789012345.0) > 0 && !strcmp(line, "0.333333333333 0.1 0.6666666667 123456789012345");
    ok &= _snprintf(line, 100, "%.17g %.20f", 0.1, 0.5) > 0 && !strcmp(line, "0.10000000000000001 0.50000000000000000000");
    check("all the digits of a double", ok);
    check("_hypot", is_double(_hypot(3, -4), 0x40140000));
    WCHAR w[20];
    ok = MultiByteToWideChar(65001, 0, "Привет €😀", -1, w, 20) == 11 && !wcscmp(w, L"Привет €\xd83d\xde00") && WideCharToMultiByte(65001, 0, w, -1, line, 100, 0, 0) == 21 && !strcmp(line, "Привет €😀");
    check("UTF-8", ok);
}

static void registry(void) {
    HANDLE k, s;
    DWORD how = 0, type = 0, size = 4, runs = 0, v = 0;
    WCHAR text[60], name[60];
    int ok = RegCreateKeyExW(HKCU, L"Software\\pico-pxa\\test", 0, 0, 0, 0, 0, &k, &how) == 0;
    int r = RegQueryValueExW(k, L"runs", 0, &type, &runs, &size);
    check("a key", ok && (how == 1 ? r == 2 && !runs : how == 2 && !r && type == 4 && size == 4 && runs));
    if (how == 2) {
        size = 60;
        ok = !RegQueryValueExW(k, L"имя \"в\" кавычках\\", 0, &type, text, &size) && type == 1 && size == 24 && !wcscmp(text, L"C:\\тест \"x\"");
        size = 60;
        ok &= !RegQueryValueExW(k, 0, 0, &type, text, &size) && type == 3 && size == 3 && !memcmp(text, "\0\1\2", 3);
        size = 4;
        check("what the last run left", ok && !RegQueryValueExW(k, L"at the end", 0, 0, &v, &size) && v == runs);
    }
    runs++;
    ok = !RegSetValueExW(k, L"runs", 0, 4, &runs, 4) && !RegSetValueExW(k, L"имя \"в\" кавычках\\", 0, 1, L"C:\\тест \"x\"", 24) && !RegSetValueExW(k, 0, 0, 3, "\0\1\2", 3) && !RegSetValueExW(k, L"list", 0, 7, L"a\0b\0", 10);
    size = 4;
    ok &= RegQueryValueExW(k, L"имя \"в\" кавычках\\", 0, &type, text, &size) == 234 && size == 24 && !RegQueryValueExW(k, L"Имя \"В\" кавычках\\", 0, &type, text, &size) && type == 1 && !wcscmp(text, L"C:\\тест \"x\"");
    check("values", ok);
    unsigned count = 0;
    for (size = 60; !RegEnumValueW(k, count, name, &size, 0, 0, 0, 0) && wcslen(name) == size; size = 60) count++;
    check("all of them", (count == 4 || (how == 2 && count == 5)) && !RegCreateKeyExW(k, L"sub\\key", 0, 0, 0, 0, 0, &s, 0) && !RegSetValueExW(s, L"x", 0, 4, &v, 4) && !RegCloseKey(s));
    size = 60;
    check("keys in it", !RegEnumKeyExW(k, 0, name, &size, 0, 0, 0, 0) && !wcscmp(name, L"sub") && size == 3 && (size = 60, RegEnumKeyExW(k, 1, name, &size, 0, 0, 0, 0) == 259));
    check("deleted", !RegDeleteKeyW(k, L"sub") && RegOpenKeyExW(k, L"sub\\key", 0, 0, &s) == 2 && !RegDeleteValueW(k, L"list") && RegDeleteValueW(k, L"list") == 2);
    check("on the card", !RegFlushKey(k) && GetFileAttributesW(L"\\registry.reg") == 0x20 && !RegCloseKey(k) && RegCloseKey(k) == 6 && RegOpenKeyExW(HKLM, L"nothing", 0, 0, &k) == 2);
    if (!RegCreateKeyExW(HKCU, L"Software\\pico-pxa\\test", 0, 0, 0, 0, 0, &k, 0)) RegSetValueExW(k, L"at the end", 0, 4, &runs, 4);   /* not closed */
    printf("this was run %u\n", runs);
}

static int written_at(const WCHAR *name, const FILETIME *t) {
    FILETIME f = { 0, 0 };
    HANDLE h = CreateFileW(name, GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0);
    int ok = h != NONE && GetFileTime(h, 0, 0, &f) && !CompareFileTime(&f, t) && !SetFileTime(h, 0, 0, t) && GetLastError() == 5;
    CloseHandle(h);
    return ok;
}
static void dates(void) {                       /* a card has two seconds in one */
#define B DIR L"\\B.dat"
    FILETIME t;
    HANDLE h = CreateFileW(A, GENERIC_WRITE, 0, 0, OPEN_ALWAYS, 0, 0);
    int ok = h != NONE && SystemTimeToFileTime(&(SYSTEMTIME){ 2001, 2, 2, 3, 4, 5, 6, 0 }, &t) && WriteFile(h, data, 1000, &n, 0) && SetFileTime(h, 0, 0, &t);
    CloseHandle(h);
    check("a file's date", ok && written_at(A, &t));
    check("hidden, not to be written", SetFileAttributesW(A, 3) && GetFileAttributesW(A) == 3 && CreateFileW(A, GENERIC_WRITE, 0, 0, OPEN_EXISTING, 0, 0) == NONE && GetLastError() == 5 && !DeleteFileW(A) && GetLastError() == 5);
    check("a copy has both", CopyFileW(A, B, 0) && GetFileAttributesW(B) == 3 && written_at(B, &t));
    check("and is a normal one again", SetFileAttributesW(B, 0x80) && GetFileAttributesW(B) == 0x80 && DeleteFileW(B) && SetFileAttributesW(A, 0x20) && SetFileAttributesW(DIR, 2) && GetFileAttributesW(DIR) == 0x12 && !SetFileAttributesW(B, 2) && GetLastError() == 2);
}

static void calendar(void) {
    static const struct { SYSTEMTIME s; FILETIME f; } known[] = {
        { { 1601, 1, 1, 1, 0, 0, 0, 0 }, { 0, 0 } }, { { 1970, 1, 4, 1, 0, 0, 0, 0 }, { 0xd53e8000, 0x019db1de } },
        { { 2000, 2, 2, 29, 23, 59, 59, 999 }, { 0x163618f0, 0x01bf8311 } }, { { 2026, 12, 2, 29, 12, 34, 56, 0 }, { 0, 0 } } };
    int ok = 1;
    for (unsigned i = 0; i < 4; i++) {
        SYSTEMTIME s;
        FILETIME f;
        ok &= SystemTimeToFileTime(&known[i].s, &f) && FileTimeToSystemTime(&f, &s) && !memcmp(&s, &known[i].s, sizeof s);
        if (i < 3) ok &= !CompareFileTime(&f, &known[i].f); else ok &= CompareFileTime(&f, &known[2].f) == 1;
    }
    check("the calendar", ok);
}

int WinMainCRTStartup(void) {
    unsigned t = GetTickCount();
    files();
    shared();
    streams();
    registry();
    dates();
    calendar();
    static const WCHAR *const made[] = { A, DIR L"\\Второй файл.txt", DIR L"\\text.txt", DIR L"\\big", DIR L"\\out.txt" };
    int ok = 1;
    for (unsigned i = 0; i < sizeof made / sizeof *made; i++) ok &= DeleteFileW(made[i]);
    check("all deleted", ok && RemoveDirectoryW(DIR) && GetFileAttributesW(DIR) == ~0u);
    printf("%u wrong, %u ms\n", wrong, GetTickCount() - t);
    return (int)wrong;
}
