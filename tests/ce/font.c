/*
 * pico-pxa: fonts. First what can be known without looking: widths, heights, what a font says of itself, letters that
 * lean, turn, are smooth, characters that the system's bitmaps do not have, a font out of a file (one is made here from
 * the bytes of one in the flash, with another name). Then a page of letters stays; Escape or a click ends it, a file
 * name after the program's is shown as well. "font quick" does not stay. Every line ends with ok or WRONG.
 * SPDX-License-Identifier: MIT
 */
#include "user.h"

typedef struct { int height, width, escapement, orientation, weight; BYTE italic, underline, strikeout, charset, out, clip, quality, pitch; WCHAR face[32]; } LOGFONT;
typedef struct { int height, ascent, descent, internal, external, average, most, weight, overhang, ax, ay; WCHAR first, last, none, gap; BYTE italic, underline, strikeout, pitch, charset; } TEXTMETRIC;
typedef struct { int a; DWORD b; int c; } ABC;
typedef struct { HDC hdc; int erase; RECT paint; int a, b; BYTE c[32]; } PAINTSTRUCT;
typedef struct { DWORD size; int w, h; short planes, bpp; DWORD compression, bytes; int xm, ym; DWORD used, important, masks[3]; } BITMAPINFO;
HANDLE CreateFontIndirectW(const LOGFONT *), SelectObject(HDC, HANDLE), CreateDIBSection(HDC, const BITMAPINFO *, DWORD, void **, HANDLE, DWORD);
HDC CreateCompatibleDC(HDC), BeginPaint(HWND, PAINTSTRUCT *);
int EndPaint(HWND, const PAINTSTRUCT *), DeleteObject(HANDLE), DeleteDC(HDC);
int GetTextMetricsW(HDC, TEXTMETRIC *), GetTextFaceW(HDC, int, WCHAR *), GetTextExtentExPointW(HDC, const WCHAR *, int, int, int *, int *, POINT *);
int GetCharWidth32(HDC, DWORD, DWORD, int *), GetCharABCWidths(HDC, DWORD, DWORD, ABC *), GetCharABCWidthsI(HDC, DWORD, DWORD, const WCHAR *, ABC *);
int ExtTextOutW(HDC, int, int, DWORD, const RECT *, const WCHAR *, DWORD, const int *), DrawTextW(HDC, const WCHAR *, int, RECT *, DWORD);
int EnumFontFamiliesW(HDC, const WCHAR *, int (*)(const LOGFONT *, const TEXTMETRIC *, DWORD, int), int), EnumFontFamiliesExW(HDC, const LOGFONT *, int (*)(const LOGFONT *, const TEXTMETRIC *, DWORD, int), int, DWORD);
DWORD GetFontData(HDC, DWORD, DWORD, void *, DWORD), GetOutlineTextMetricsW(HDC, DWORD, void *);
int AddFontResourceW(const WCHAR *), RemoveFontResourceW(const WCHAR *), SetTextCharacterExtra(HDC, int), SetBkMode(HDC, int), SetTextAlign(HDC, DWORD);
COLORREF SetTextColor(HDC, COLORREF);
HANDLE CreateFileW(const WCHAR *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
int WriteFile(HANDLE, const void *, DWORD, DWORD *, void *), CloseHandle(HANDLE), DeleteFileW(const WCHAR *);
void *malloc(unsigned), free(void *), PostQuitMessage(int);
int memcmp(const void *, const void *, unsigned);
void *memset(void *, int, unsigned);

static int length(const WCHAR *s) { int n = 0; while (s[n]) n++; return n; }
static void copy(WCHAR *to, const WCHAR *s) { while ((*to++ = *s++)); }

/* ---- a bitmap to draw in ---- */

enum { W = 200, H = 120, BLACK = 0, WHITE = 0xffffff, NO_SMOOTH = 3, SMOOTH = 4 };
static HDC dc;
static WCHAR *pixels;                           /* 565 */
static HANDLE font;
static HANDLE made(const WCHAR *face, int height, int weight, int italic, int turn, int quality) {
    LOGFONT f = { .height = height, .escapement = turn, .orientation = turn, .weight = weight, .italic = (BYTE)italic, .quality = (BYTE)quality };
    copy(f.face, face);
    return CreateFontIndirectW(&f);
}
static void use(HANDLE f) {
    HANDLE old = SelectObject(dc, f);
    if (font && old == font) DeleteObject(font);
    font = f;
}
static void clear(void) { RECT r = { 0, 0, W, H }; HANDLE white = GetSysColorBrush(5); FillRect(dc, &r, white); }       /* COLOR_WINDOW */
static BYTE dots[2][H][W];
typedef struct { int l, t, r, b, ink, gray; } LOOK;                             /* the box of what is there */
static LOOK look(int which) {
    LOOK k = { W, H, 0, 0, 0, 0 };
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int g = pixels[y * W + x] >> 5 & 63, v = 255 - (g << 2 | g >> 4);
        dots[which][y][x] = (BYTE)v;
        if (!v) continue;
        if (x < k.l) k.l = x;
        if (x >= k.r) k.r = x + 1;
        if (y < k.t) k.t = y;
        if (y >= k.b) k.b = y + 1;
        k.ink += v;
        k.gray += v != 255;
    }
    return k;
}
static LOOK drawn(int which, int x, int y, const WCHAR *s) { clear(); ExtTextOutW(dc, x, y, 0, 0, s, (DWORD)length(s), 0); return look(which); }
static int equal(void) { return !memcmp(dots[0], dots[1], sizeof dots[0]); }
static int width(const WCHAR *s) { POINT p; GetTextExtentExPointW(dc, s, length(s), 0, 0, 0, &p); return p.x; }

/* ---- the checks ---- */

static int families, tahoma, arial, courier, times, ours, scalable;
static int one(const LOGFONT *f, const TEXTMETRIC *m, DWORD type, int param) {
    families++;
    scalable += type == 4 && m->height > 0 && m->pitch & 4;
    tahoma += same(f->face, L"Tahoma"); arial += same(f->face, L"Arial"); courier += same(f->face, L"Courier New"); times += same(f->face, L"Times New Roman");
    ours += same(f->face, L"Pxaro");
    return param;
}
static void list(int go_on) { families = tahoma = arial = courier = times = ours = scalable = 0; EnumFontFamiliesW(dc, 0, one, go_on); }

static void measures(void) {
    TEXTMETRIC m;
    int w[26], sum = 0;
    ABC abc[26];
    WCHAR name[32];
    list(1);
    line(L"the families", tahoma == 1 && arial == 1 && courier == 1 && times == 1 && scalable == families);
    list(0);
    line(L"the list stops", families == 1);
    LOGFONT l = { .charset = 1, .face = L"Arial" };
    families = arial = 0;
    EnumFontFamiliesExW(dc, &l, one, 1, 0);
    line(L"one family", families >= 2 && arial == families);

    use(made(L"Arial", -100, 0, 0, 0, 0));      /* as wide as Arial is known to be: thousandths of its height */
    line(L"Arial's widths", width(L"A") == 67 && width(L"i") == 22 && width(L"0") == 56 && width(L"W") == 94 && width(L" ") == 28);
    line(L"Arial's height", GetTextMetricsW(dc, &m) && m.height == 112 && m.ascent == 91 && m.internal == 12 && m.weight == 400 && m.pitch == 0x27);
    use(made(L"Times New Roman", -100, 0, 0, 0, 0));
    line(L"Times New Roman's widths", width(L"A") == 72 && width(L"i") == 28 && width(L"0") == 50 && GetTextMetricsW(dc, &m) && (m.pitch & 0xf1) == 0x11);
    use(made(L"Courier New", -100, 0, 0, 0, 0));
    line(L"Courier New's widths", width(L"A") == 60 && width(L"i") == 60 && GetTextMetricsW(dc, &m) && !(m.pitch & 1));
    use(made(L"Arial", 100, 0, 0, 0, 0));
    line(L"the height of a line", GetTextMetricsW(dc, &m) && m.height >= 99 && m.height <= 101 && m.internal > 5);
    LOGFONT narrow = { .height = -40, .width = 10, .face = L"Arial" };
    use(CreateFontIndirectW(&narrow));
    line(L"made narrow", width(L"0") == 10 && GetTextMetricsW(dc, &m) && m.average == 10);

    LOGFONT unknown = { .height = -30, .pitch = 0x31, .face = L"No Such Font" };                /* FIXED_PITCH, FF_MODERN */
    use(CreateFontIndirectW(&unknown));
    line(L"an unknown name", GetTextFaceW(dc, 32, name) == 12 && same(name, L"Courier New") && width(L"i") == width(L"W"));
    use(made(L"MS Sans Serif", -30, 0, 0, 0, 0));
    line(L"a name for another", GetTextFaceW(dc, 32, name) == 7 && same(name, L"Tahoma"));

    use(made(L"Arial", -24, 0, 0, 0, 0));
    int ok = GetCharWidth32(dc, 'a', 'z', w) && GetCharABCWidths(dc, 'a', 'z', abc);
    for (int i = 0; i < 26; i++) { ok &= abc[i].a + (int)abc[i].b + abc[i].c == w[i] && abc[i].b > 0; sum += w[i]; }
    line(L"the parts of a width", ok && width(L"abcdefghijklmnopqrstuvwxyz") == sum);
    int before = SetTextCharacterExtra(dc, 3);
    line(L"room between letters", before == 0 && width(L"abcdefghijklmnopqrstuvwxyz") == sum + 78 && SetTextCharacterExtra(dc, 0) == 3);
    int fit = 0, at[4];
    POINT p;
    GetTextExtentExPointW(dc, L"WWWW", 4, 2 * width(L"W") + 5, &fit, at, &p);
    line(L"how many fit", fit == 2 && at[1] == width(L"WW") && p.x == width(L"WWWW"));

    int o[54];                                  /* an OUTLINETEXTMETRIC */
    DWORD size = GetOutlineTextMetricsW(dc, 0, 0);
    char *all = malloc(size);
    ok = size > sizeof o && GetOutlineTextMetricsW(dc, size, all) == size;
    memcpy(o, all, sizeof o);
    line(L"what the outlines say", ok && o[0] == (int)size && o[24] == 2048 && same((const WCHAR *)(all + o[50]), L"Arial") && o[25] >= 17 && o[26] < 0);
    free(all);
}

static void pictures(void) {
    use(made(L"Arial", -60, 0, 0, 0, NO_SMOOTH));
    LOOK a = drawn(0, 20, 10, L"H");
    line(L"a letter", a.gray == 0 && a.b == 10 + 54 && a.b - a.t >= 41 && a.b - a.t <= 43 && a.r - a.l > 30 && a.r - a.l < 40);     /* on the baseline, about 0.7 high */
    use(made(L"Arial", -60, 0, 0, 0, SMOOTH));
    LOOK b = drawn(1, 20, 10, L"O");
    int smooth = b.gray;
    use(made(L"Arial", -60, 0, 0, 0, NO_SMOOTH));
    LOOK c = drawn(0, 20, 10, L"O");
    line(L"smooth or not", smooth > 100 && c.gray == 0 && b.ink - c.ink < c.ink / 20 && c.ink - b.ink < c.ink / 20);
    use(made(L"Arial", -60, 700, 0, 0, NO_SMOOTH));
    line(L"bold", drawn(0, 20, 10, L"H").ink > a.ink * 5 / 4);
    use(made(L"Courier New", -60, 0, 0, 0, NO_SMOOTH));
    int thin = drawn(0, 20, 10, L"H").ink, room = width(L"H");
    use(made(L"Courier New", -60, 700, 0, 0, NO_SMOOTH));
    line(L"made bold", drawn(0, 20, 10, L"H").ink > thin * 5 / 4 && width(L"H") <= room + 1);
    use(made(L"Arial", -60, 0, 1, 0, NO_SMOOTH));
    LOOK i = drawn(0, 20, 10, L"l");
    int top = 0, bottom = 0;
    for (int x = W; x--;) { if (dots[0][i.t + 1][x]) top = x; if (dots[0][i.b - 2][x]) bottom = x; }
    line(L"italic", top - bottom >= 7 && top - bottom <= 13);
    use(made(L"Arial", -20, 0, 0, 0, NO_SMOOTH));
    LOOK flat = drawn(0, 100, 60, L"Hello");
    use(made(L"Arial", -20, 0, 0, 900, NO_SMOOTH));
    LOOK up = drawn(0, 100, 60, L"Hello");
    int dx = (up.r - up.l) - (flat.b - flat.t), dy = (up.b - up.t) - (flat.r - flat.l);
    line(L"turned upwards", dx * dx <= 4 && dy * dy <= 9 && up.b <= 60 && up.b >= 56 && up.l >= 100);
    use(made(L"Arial", -20, 0, 0, 1800, NO_SMOOTH));
    LOOK over = drawn(0, 100, 60, L"Hello");
    line(L"upside down", over.r <= 100 && over.b <= 60 && over.l > 100 - (flat.r - flat.l) - 5);

    use(made(L"Tahoma", -11, 0, 0, 0, 0));      /* the system's: bitmaps */
    TEXTMETRIC m;
    GetTextMetricsW(dc, &m);
    drawn(0, 20, 20, L"e");
    LOOK e = drawn(1, 20, 20, L"\u00e9");
    line(L"an accent", m.height == 13 && !equal() && e.b == 30 && e.t < 23 && e.gray == 0);
    drawn(0, 20, 20, L"?");
    LOOK greek = drawn(1, 20, 20, L"\u03a9");
    int other = !equal();
    drawn(0, 20, 20, L"\u0416\u044f");
    LOOK polish = drawn(1, 20, 20, L"\u0141");
    line(L"Greek, Polish", other && greek.ink && polish.ink && polish.b == 30);
    static const WCHAR apart[] = L"\u00e4\u00f6\u00fc\u00e9\u00e8\u00e0\u0151\u03b1";
    LOOK row = drawn(0, 20, 20, apart);
    int letters = 0, before = 0;                /* columns with ink that come after one without */
    for (int x = row.l; x < row.r; x++) { int ink = 0; for (int y = 0; y < H; y++) ink |= dots[0][y][x]; letters += ink && !before; before = ink; }
    line(L"letters apart", letters == length(apart) && width(L"\u00e4\u00e9\u0151") == width(L"aeo"));

    use(made(L"Arial", -33, 0, 0, 0, SMOOTH));  /* far more letters than are kept, then the first ones again */
    drawn(0, 5, 20, L"Kept: gjq@");
    for (int h = 30; h < 60; h += 5) { use(made(h & 1 ? L"Arial" : L"Times New Roman", -h, 0, 0, 0, SMOOTH)); drawn(1, 0, 0, L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"); }
    use(made(L"Arial", -33, 0, 0, 0, SMOOTH));
    drawn(1, 5, 20, L"Kept: gjq@");
    line(L"kept or drawn again", equal());
}

static DWORD be(const BYTE *p, int n) { DWORD v = 0; while (n--) v = v << 8 | *p++; return v; }
/* The number of a character's glyph out of the table "cmap", format 4 */
static WCHAR glyph(const BYTE *map, DWORD c) {
    for (DWORD i = 0; i < be(map + 2, 2); i++) {
        const BYTE *t = map + be(map + 8 + 8 * i, 4);
        if (be(t, 2) != 4) continue;
        DWORD n = be(t + 6, 2) / 2;
        const BYTE *end = t + 14, *start = end + 2 * n + 2, *delta = start + 2 * n, *range = delta + 2 * n;
        for (DWORD k = 0; k < n; k++) {
            DWORD from = be(start + 2 * k, 2), r = be(range + 2 * k, 2);
            if (c > be(end + 2 * k, 2)) continue;
            if (c < from) return 0;
            if (!r) return (WCHAR)(c + be(delta + 2 * k, 2));
            return (WCHAR)(be(range + 2 * k + r + 2 * (c - from), 2) + be(delta + 2 * k, 2));
        }
    }
    return 0;
}
#define NAME L"\\pxaro.ttf"
static void files(void) {
    use(made(L"Arial", -40, 0, 0, 0, NO_SMOOTH));
    DWORD size = GetFontData(dc, 0, 0, 0, 0), map_size = GetFontData(dc, 0x70616d63, 0, 0, 0), n;               /* "cmap" */
    BYTE *f = malloc(size), *map = malloc(map_size);
    int ok = size > 10000 && size < 0x100000 && GetFontData(dc, 0, 0, f, size) == size && be(f, 4) == 0x10000 && GetFontData(dc, 0x70616d63, 0, map, map_size) == map_size;
    line(L"a font's bytes", ok && GetFontData(dc, 0x31323334, 0, 0, 0) == ~0u);
    drawn(0, 10, 20, L"Hamburg");
    WCHAR g[7];
    for (int i = 0; i < 7; i++) g[i] = glyph(map, L"Hamburg"[i]);
    clear();
    ExtTextOutW(dc, 10, 20, 16, 0, g, 7, 0);    /* ETO_GLYPH_INDEX */
    look(1);
    ABC a, b;
    line(L"glyphs by number", equal() && GetCharABCWidthsI(dc, 0, 1, g, &a) && GetCharABCWidths(dc, 'H', 'H', &b) && !memcmp(&a, &b, sizeof a));

    int renamed = 0;                            /* Arimo becomes Pxaro */
    for (DWORD i = 0; i + 10 < size; i++) if (!memcmp(f + i, "\0A\0r\0i\0m\0o", 10)) { memcpy(f + i, "\0P\0x\0a\0r\0o", 10); renamed++; }
    HANDLE h = CreateFileW(NAME, 0x40000000, 0, 0, 2, 0, 0);
    ok = h != (HANDLE)-1 && WriteFile(h, f, size, &n, 0) && n == size;
    if (h != (HANDLE)-1) CloseHandle(h);
    line(L"a file for a font", renamed && ok);
    WCHAR name[32];
    int added = AddFontResourceW(NAME);
    list(1);
    line(L"AddFontResource", added == 1 && ours == 1 && AddFontResourceW(NAME) == 1);
    use(made(L"Pxaro", -40, 0, 0, 0, NO_SMOOTH));
    drawn(1, 10, 20, L"Hamburg");
    line(L"letters out of a file", GetTextFaceW(dc, 32, name) == 6 && same(name, L"Pxaro") && equal() && GetFontData(dc, 0, 0, 0, 0) == size);
    memset(f, 0, size);
    line(L"its bytes", GetFontData(dc, 0x70616d63, 0, f, map_size) == map_size && !memcmp(f, map, map_size));
    ok = RemoveFontResourceW(NAME);
    list(1);
    ok &= ours == 1;                            /* added twice */
    ok &= RemoveFontResourceW(NAME) && !RemoveFontResourceW(NAME);
    list(1);
    drawn(1, 10, 20, L"Hamburg");
    line(L"RemoveFontResource", ok && !ours && GetTextFaceW(dc, 32, name) == 7 && same(name, L"Tahoma") && DeleteFileW(NAME));
    line(L"no font", !AddFontResourceW(L"\\nothing.ttf"));
    free(f);
    free(map);
}

/* ---- the page ---- */

static int page(HWND w, DWORD m, DWORD wp, int lp) {
    static const WCHAR *const faces[] = { L"Arial", L"Times New Roman", L"Courier New" };
    static const COLORREF colors[] = { 0, 0x800000, 0x006000 };
    static const WCHAR some[] = L"Quick brown fox, \u0441\u044a\u0435\u0448\u044c \u0435\u0449\u0451, \u00e9\u0142\u03a9";
    if (m == WM_KEYDOWN && wp == VK_ESCAPE) DestroyWindow(w);
    if (m == WM_LBUTTONUP) DestroyWindow(w);
    if (m == WM_DESTROY) PostQuitMessage(0);
    if (m != 0xf) return DefWindowProcW(w, m, wp, lp);                          /* WM_PAINT */
    PAINTSTRUCT ps;
    RECT r;
    HDC screen = dc;
    HANDLE last = font;
    dc = BeginPaint(w, &ps);
    font = 0;
    GetClientRect(w, &r);
    SetBkMode(dc, 1);
    int y = 2;
    for (int f = 0; f < 3; f++) for (int h = 11; h < 32; h += h < 14 ? 2 : h < 20 ? 6 : 10) {
        use(made(faces[f], -h, 0, 0, 0, 0));
        SetTextColor(dc, colors[f]);
        ExtTextOutW(dc, 4, y, 0, 0, some, (DWORD)length(some), 0);
        y += h + 2;
    }
    SetTextColor(dc, 0x0000c0);
    use(made(L"Arial", -20, 700, 1, 0, 0));
    ExtTextOutW(dc, 4, y, 0, 0, L"Bold and italic", 15, 0);
    use(made(L"Times New Roman", -18, 0, 0, 450, 0));
    ExtTextOutW(dc, r.right - 90, r.bottom - 16, 0, 0, L"Turned text", 11, 0);
    use(made(L"Tahoma", -12, 0, 0, 0, 0));
    SelectObject(dc, last);
    EndPaint(w, &ps);
    dc = screen;
    font = last;
    return 0;
}

int WinMainCRTStartup(HANDLE instance, HANDLE previous, const WCHAR *args) {
    static const BITMAPINFO info = { 40, W, -H, 1, 16, 3, 0, 0, 0, 0, 0, { 0xf800, 0x7e0, 31 } };
    HDC screen = GetDC(0);
    dc = CreateCompatibleDC(screen);
    HANDLE bits = CreateDIBSection(screen, &info, 0, (void **)&pixels, 0, 0), old = SelectObject(dc, bits);
    SetBkMode(dc, 1);
    measures();
    pictures();
    files();
    if (*args != 'q') {
        WNDCLASS c = { .lpfnWndProc = page, .hInstance = instance, .hbrBackground = (HANDLE)6, .name = L"font" };
        RECT all = { 0, 0, GetSystemMetrics(0), GetSystemMetrics(1) };
        RegisterClassW(&c);
        CreateWindowExW(0, L"font", L"Fonts", 0x10c80000, 0, 0, all.right, all.bottom, 0, 0, instance, 0);
        MSG m;
        while (GetMessageW(&m, 0, 0, 0)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    SelectObject(dc, old);
    DeleteObject(bits);
    DeleteDC(dc);
    ReleaseDC(0, screen);
    NKDbgPrintfW(L"%d wrong\r\n", bad);
    return bad;
}
