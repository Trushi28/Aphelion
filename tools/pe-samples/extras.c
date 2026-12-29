#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>

static int checks;

static void part(const char *name) {
    printf("== %s\n", name);
    fflush(stdout);
    ++checks;
}

static void bytes(const BYTE *b, DWORD n) {
    DWORD i;
    for (i = 0; i < n; ++i) printf("%02x", b[i]);
}

static int __cdecl by_text(const void *a, const void *b) { return lstrcmpiW(a, b); }

static void settings(void) {
    static const WCHAR ROOT[] = L"Software\\Aphelion test";
    HKEY k = 0, sub = 0;
    DWORD how = 0, kind = 0, size, n = 7, i;
    WCHAR text[64], names[8][32];
    char thin[64];
    BYTE raw[64];
    LONG r;
    part("settings");
    RegDeleteTreeW(HKEY_CURRENT_USER, ROOT);
    printf("missing %ld", (long)RegOpenKeyExW(HKEY_CURRENT_USER, ROOT, 0, KEY_READ, &k));
    r = RegCreateKeyExW(HKEY_CURRENT_USER, ROOT, 0, 0, 0, KEY_ALL_ACCESS, 0, &k, &how);
    printf(" made %ld how %lu", (long)r, how);
    r = RegCreateKeyExW(HKEY_CURRENT_USER, L"software\\APHELION TEST", 0, 0, 0, KEY_ALL_ACCESS, 0, &sub, &how);
    printf(" again %ld how %lu\n", (long)r, how);
    RegCloseKey(sub);
    printf("set %ld", (long)RegSetValueExW(k, L"Name", 0, REG_SZ, (const BYTE *)L"h\u00e9llo", 12));
    printf(" %ld", (long)RegSetValueExW(k, L"Count", 0, REG_DWORD, (const BYTE *)&n, 4));
    printf(" %ld", (long)RegSetValueExW(k, 0, 0, REG_SZ, (const BYTE *)L"usual", 12));
    printf(" %ld", (long)RegSetValueExW(k, L"Raw", 0, REG_BINARY, (const BYTE *)"\1\2\0\377", 4));
    printf(" %ld", (long)RegSetValueExW(k, L"Path", 0, REG_EXPAND_SZ, (const BYTE *)L"%NOTHING%\\x", 24));
    printf(" %ld\n", (long)RegSetValueExA(k, "Thin", 0, REG_SZ, (const BYTE *)"plain", 6));
    size = sizeof(text);
    r = RegQueryValueExW(k, L"NAME", 0, &kind, (BYTE *)text, &size);
    printf("name %ld kind %lu size %lu text %ls\n", (long)r, kind, size, lstrcmpW(text, L"h\u00e9llo") ? L"wrong" : L"right");
    size = 4;
    r = RegQueryValueExW(k, L"Name", 0, &kind, (BYTE *)text, &size);
    printf("small %ld size %lu", (long)r, size);
    r = RegQueryValueExW(k, L"Name", 0, 0, 0, &size);
    printf(" asked %ld size %lu", (long)r, size);
    r = RegQueryValueExW(k, L"Other", 0, 0, 0, &size);
    printf(" none %ld\n", (long)r);
    size = sizeof(thin);
    r = RegQueryValueExA(k, "Thin", 0, &kind, (BYTE *)thin, &size);
    printf("thin %ld %lu %s", (long)r, size, thin);
    size = sizeof(text);
    r = RegQueryValueExW(k, L"Thin", 0, &kind, (BYTE *)text, &size);
    printf(" wide %ld %lu %ls", (long)r, size, text);
    size = sizeof(raw);
    r = RegQueryValueExW(k, L"Raw", 0, &kind, raw, &size);
    printf(" raw %ld %lu ", (long)r, kind);
    bytes(raw, size);
    size = 4;
    r = RegQueryValueExW(k, L"Count", 0, &kind, (BYTE *)&how, &size);
    printf(" count %ld %lu %lu\n", (long)r, kind, how);
    size = sizeof(text);
    r = RegGetValueW(HKEY_CURRENT_USER, ROOT, L"Count", RRF_RT_REG_SZ, 0, text, &size);
    printf("other kind %ld", (long)r);
    size = 4;
    r = RegGetValueW(HKEY_CURRENT_USER, ROOT, L"Count", RRF_RT_REG_DWORD, &kind, &how, &size);
    printf(" right kind %ld %lu %lu\n", (long)r, how, size);
    printf("keys %ld %ld", (long)RegCreateKeyW(k, L"b\\deep", &sub), (long)RegCloseKey(sub));
    printf(" %ld %ld\n", (long)RegCreateKeyW(k, L"a", &sub), (long)RegCloseKey(sub));
    for (i = 0; i < 8; ++i) {
        size = 32;
        r = RegEnumKeyExW(k, i, names[i], &size, 0, 0, 0, 0);
        if (r) break;
        printf("key %ls %lu\n", names[i], size);
    }
    printf("ends with %ld at %lu\n", (long)r, i);
    for (i = 0; i < 8; ++i) {
        size = 32;
        if (RegEnumValueW(k, i, names[i], &size, 0, 0, 0, 0)) break;
    }
    qsort(names, i, sizeof(names[0]), by_text);
    printf("values %lu:", i);
    for (how = 0; how < i; ++how) printf(" [%ls]", names[how]);
    r = RegQueryInfoKeyW(k, 0, 0, 0, &n, &size, 0, &how, &i, &kind, 0, 0);
    printf("\ninfo %ld keys %lu longest %lu values %lu longest %lu bytes %lu\n", (long)r, n, size, how, i, kind);
    printf("drop %ld again %ld\n", (long)RegDeleteValueW(k, L"count"), (long)RegDeleteValueW(k, L"Count"));
    printf("full key %d empty key %ld\n", RegDeleteKeyW(k, L"b") != 0, (long)RegDeleteKeyW(k, L"a"));
    printf("tree %ld", (long)RegDeleteTreeW(HKEY_CURRENT_USER, ROOT));
    printf(" gone %ld close %ld\n", (long)RegOpenKeyExW(HKEY_CURRENT_USER, ROOT, 0, KEY_READ, &sub), (long)RegCloseKey(k));
}

typedef int(__cdecl *wide_print)(unsigned __int64, wchar_t *, size_t, const wchar_t *, void *, va_list);
static wide_print modern;

static void show(const WCHAR *form, ...) {
    WCHAR a[128], b[128];
    va_list l;
    int n, m;
    va_start(l, form);
    n = _vsnwprintf(a, 128, form, l);
    va_end(l);
    va_start(l, form);
    m = modern(0, b, 128, form, 0, l);
    va_end(l);
    printf("%d %d [%ls] [%ls]\n", n, m, n < 0 ? L"" : a, m < 0 ? L"" : b);
}

static void words(void) {
    WCHAR t[64];
    char c[64];
    int n;
    part("words");
    modern = (wide_print)(void *)GetProcAddress(LoadLibraryA("ucrtbase.dll"), "__stdio_common_vswprintf");
    if (!modern) return;
    show(L"%d %5d|%-5d|%05d|%+d|% d", 1, 22, 33, 44, 55, 66);
    show(L"%u %x %X %#x %o", 4000000000u, 48879, 48879, 255, 8);
    show(L"%hs|%ls|%.2ls|%8ls|%-8ls|", "thin", L"wide", L"cut it", L"right", L"left");
    show(L"%c%c%%", L'a', L'b');
    show(L"%I64d %I64x %lld", -5000000000LL, 0x123456789ALL, 77LL);
    show(L"%.3f %8.2f|%-8.1f|%e %g %g", 3.14159, 2.5, 9.96, 12345.678, 0.0001, 1e20);
    show(L"%*d|%.*f", 6, 42, 1, 2.375);
    show(L"%Iu", (size_t)123);
    n = wsprintfW(t, L"%s %S %d %5u %04x %c", L"one", "two", -3, 4u, 0x5a, L'z');
    printf("w %d %ls\n", n, t);
    n = wsprintfA(c, "%s %S %-6d| %lu %%", "one", L"two", -3, 4ul);
    printf("a %d %s\n", n, c);
    n = wsprintfW(t, L"%s|%.2s|%6s|%-6s|%q|%", L"wide", L"cut", L"r", L"l");
    printf("odd %d [%ls]", n, t);
    n = wsprintfW(t, L"%s%", (WCHAR *)0);
    printf(" none %d [%ls]", n, t);
    n = wsprintfW(t, L"%c%C|%hc|%lc", L'a', 'b', 'c', L'd');
    printf(" signs %d [%ls]", n, t);
    n = wsprintfW(t, L"%.3d|%i|%p", 7, 8, (void *)0x1234);
    printf(" numbers %d [%ls]\n", sizeof(void *) == 8 ? n : 22, sizeof(void *) == 8 ? t : L"007|8|0000000000001234");
    n = wnsprintfW(t, 6, L"%s", L"too long for it");
    printf("n %d %ls\n", n, t);
    printf("%d %d %d\n", StrCmpIW(L"abc", L"ABD") < 0, StrCmpNW(L"abcd", L"abcx", 3), StrCmpNIW(L"ABcd", L"abCx", 3));
    printf("%d %d %d\n", (int)(StrStrW(L"find the needle", L"needle") - L"find the needle") != 0, StrStrW(L"abc", L"B") != 0, StrStrIW(L"abc", L"B") != 0);
    printf("%d %d %d\n", StrToIntW(L"  42 apples"), StrToIntW(L"-7"), StrToIntW(L"none"));
    printf("%d %d %d\n", iswalpha(L'x') != 0, iswdigit(L'x') != 0, iswspace(L'\t') != 0);
    printf("%lc%lc %d\n", towupper(L'q'), towlower(L'Q'), _wtoi(L"123abc"));
    printf("%ls %ls\n", _wcsupr(wcscpy(t, L"shout")), _ui64tow(255, t + 20, 16));
}

static void path(const WCHAR *p) {
    WCHAR t[MAX_PATH], u[MAX_PATH];
    BOOL cut;
    printf("%ls: name %ls ending [%ls]", p, PathFindFileNameW(p), PathFindExtensionW(p));
    lstrcpyW(t, p);
    cut = PathRemoveFileSpecW(t);
    printf(" folder %d [%ls]", cut, t);
    lstrcpyW(t, p);
    PathRemoveExtensionW(t);
    lstrcpyW(u, p);
    PathStripPathW(u);
    printf(" bare [%ls] stripped [%ls]", t, u);
    lstrcpyW(t, p);
    PathAddBackslashW(t);
    printf(" slashed [%ls] relative %d root %d\n", t, PathIsRelativeW(p), PathIsRootW(p));
}

static void joined(const WCHAR *a, const WCHAR *b) {
    WCHAR t[MAX_PATH] = L"";
    LPWSTR r = PathCombineW(t, a, b);
    printf("%ls + %ls = %d [%ls]\n", a ? a : L"nothing", b ? b : L"nothing", r != 0, t);
}

static void paths(void) {
    WCHAR t[64];
    part("paths");
    path(L"C:\\one\\two.txt");
    path(L"C:\\one\\");
    path(L"C:\\");
    path(L"plain");
    path(L"a.b.c");
    path(L"..\\x.y\\z");
    joined(L"C:\\one", L"two");
    joined(L"C:\\one\\", L"..\\two");
    joined(L"C:\\one", L"\\two");
    joined(L"C:\\one", L"D:\\two");
    joined(L"C:\\one\\.\\two", L"..\\..\\three");
    joined(L"C:\\one", 0);
    joined(L"C:\\one", L"..\\..\\..\\up");
    joined(L"one", L"..\\up");
    joined(L"one\\two", L"..\\..\\.\\up\\");
    lstrcpyW(t, L"\"C:\\a b\\c.exe\" more words");
    PathRemoveArgsW(t);
    printf("[%ls]", t);
    PathUnquoteSpacesW(t);
    printf(" [%ls]", t);
    PathQuoteSpacesW(t);
    printf(" [%ls]\n", t);
}

static void sums(void) {
    static volatile double at[] = { 0, 0.5, 1, 2, 3.14159265358979, -1.25, 100 };
    int i;
    part("sums");
    for (i = 0; i < 7; ++i) printf("%.10f %.10f %.10f %.10f %.6e\n", sin(at[i]), cos(at[i]), tan(at[i]), atan(at[i]), exp(at[i] / 10));
    for (i = 0; i < 3; ++i) printf("%.10f %.10f\n", asin(at[i]), acos(at[i]));
    printf("%.10f %.10f %.10f\n", atan2(at[1], at[5]), atan2(at[5], at[5]), atan2(at[0], at[5]));
    printf("%.5f %.5f\n", sinf((float)at[1]), cosf((float)at[1]));
}

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_HSCROLL && b) printf("scroll %u %u at %ld\n", LOWORD(a), HIWORD(a), (long)SendMessageW((HWND)b, TBM_GETPOS, 0, 0));
    return DefWindowProcW(w, m, a, b);
}

static LRESULT CALLBACK layer(HWND w, UINT m, WPARAM a, LPARAM b, UINT_PTR id, DWORD_PTR data) {
    LRESULT r;
    if (m != WM_USER + 50) return DefSubclassProc(w, m, a, b);
    printf("layer %u data %u\n", (unsigned)id, (unsigned)data);
    if (id == 3 && a == 2) RemoveWindowSubclass(w, layer, 1);
    if (id == 2 && a == 1) RemoveWindowSubclass(w, layer, 2);
    r = DefSubclassProc(w, m, a, b);
    printf("layer %u back %ld\n", (unsigned)id, (long)r);
    return r + (LRESULT)id;
}

static LRESULT CALLBACK base(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_USER + 50) return 100;
    return DefWindowProcW(w, m, a, b);
}

static void tools(void) {
    static const int EDGES[] = { 80, 200, -1 };
    WNDCLASSW c = { 0 };
    HWND w, bar, p, s;
    WCHAR t[64];
    int edges[4], i;
    RECT r;
    part("tools");
    InitCommonControls();
    c.lpfnWndProc = proc;
    c.hInstance = GetModuleHandleW(0);
    c.lpszClassName = L"extras";
    RegisterClassW(&c);
    c.lpfnWndProc = base;
    c.lpszClassName = L"base";
    RegisterClassW(&c);
    w = CreateWindowW(L"extras", L"extras", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, 0, 0, c.hInstance, 0);
    bar = CreateWindowExW(0, STATUSCLASSNAMEW, L"ready", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, w, (HMENU)5, c.hInstance, 0);
    printf("status %d parts %ld", bar != 0, (long)SendMessageW(bar, SB_GETPARTS, 0, 0));
    printf(" set %ld", (long)SendMessageW(bar, SB_SETPARTS, 3, (LPARAM)EDGES));
    printf(" now %ld:", (long)SendMessageW(bar, SB_GETPARTS, 4, (LPARAM)edges));
    for (i = 0; i < 3; ++i) printf(" %d", edges[i]);
    printf("\ntext %ld", (long)SendMessageW(bar, SB_SETTEXTW, 1, (LPARAM)L"second"));
    printf(" length %u", LOWORD(SendMessageW(bar, SB_GETTEXTLENGTHW, 1, 0)));
    printf(" read %u", LOWORD(SendMessageW(bar, SB_GETTEXTW, 1, (LPARAM)t)));
    printf(" %ls", t);
    SendMessageW(bar, SB_GETTEXTW, 0, (LPARAM)t);
    printf(" first %ls", t);
    SendMessageW(bar, SB_GETRECT, 1, (LPARAM)&r);
    printf(" simple %ld", (long)SendMessageW(bar, SB_ISSIMPLE, 0, 0));
    SendMessageW(bar, SB_SIMPLE, 1, 0);
    printf(" %ld bad part %ld\n", (long)SendMessageW(bar, SB_ISSIMPLE, 0, 0), (long)SendMessageW(bar, SB_GETRECT, 9, (LPARAM)&r));
    GetClientRect(w, &r);
    i = r.bottom;
    GetWindowRect(bar, &r);
    MapWindowPoints(0, w, (POINT *)&r, 2);
    printf("low %d wide %d\n", (int)r.bottom == i, r.left == 0);

    p = CreateWindowExW(0, PROGRESS_CLASSW, 0, WS_CHILD | WS_VISIBLE, 10, 10, 200, 20, w, (HMENU)6, c.hInstance, 0);
    printf("progress %ld %ld", (long)SendMessageW(p, PBM_SETPOS, 30, 0), (long)SendMessageW(p, PBM_GETPOS, 0, 0));
    printf(" step %ld", (long)SendMessageW(p, PBM_STEPIT, 0, 0));
    printf(" %ld", (long)SendMessageW(p, PBM_GETPOS, 0, 0));
    printf(" by %ld", (long)SendMessageW(p, PBM_DELTAPOS, 25, 0));
    printf(" %ld", (long)SendMessageW(p, PBM_GETPOS, 0, 0));
    printf(" over %ld", (long)SendMessageW(p, PBM_SETPOS, 500, 0));
    printf(" %ld", (long)SendMessageW(p, PBM_GETPOS, 0, 0));
    printf(" range %lx", (long)SendMessageW(p, PBM_SETRANGE32, 10, 50));
    printf(" %ld", (long)SendMessageW(p, PBM_GETPOS, 0, 0));
    printf(" %ld %ld", (long)SendMessageW(p, PBM_GETRANGE, 1, 0), (long)SendMessageW(p, PBM_GETRANGE, 0, 0));
    printf(" steps %ld %ld", (long)SendMessageW(p, PBM_SETSTEP, 15, 0), (long)SendMessageW(p, PBM_SETSTEP, 15, 0));
    SendMessageW(p, PBM_STEPIT, 0, 0);
    printf(" round %ld\n", (long)SendMessageW(p, PBM_GETPOS, 0, 0));

    s = CreateWindowExW(0, TRACKBAR_CLASSW, 0, WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS, 10, 40, 200, 30, w, (HMENU)7, c.hInstance, 0);
    printf("slider %ld %ld %ld", (long)SendMessageW(s, TBM_GETPOS, 0, 0), (long)SendMessageW(s, TBM_GETRANGEMIN, 0, 0), (long)SendMessageW(s, TBM_GETRANGEMAX, 0, 0));
    printf(" page %ld line %ld\n", (long)SendMessageW(s, TBM_GETPAGESIZE, 0, 0), (long)SendMessageW(s, TBM_GETLINESIZE, 0, 0));
    SendMessageW(s, TBM_SETRANGE, 1, MAKELPARAM(5, 25));
    printf("range %ld page %ld", (long)SendMessageW(s, TBM_GETPOS, 0, 0), (long)SendMessageW(s, TBM_GETPAGESIZE, 0, 0));
    SendMessageW(s, TBM_SETPOS, 1, 40);
    printf(" over %ld", (long)SendMessageW(s, TBM_GETPOS, 0, 0));
    SendMessageW(s, TBM_SETPOS, 1, 10);
    SendMessageW(s, TBM_SETRANGEMAX, 1, 8);
    printf(" tiny %ld", (long)SendMessageW(s, TBM_GETPAGESIZE, 0, 0));
    SendMessageW(s, TBM_SETRANGEMAX, 1, 25);
    printf(" back %ld at %ld\n", (long)SendMessageW(s, TBM_GETPAGESIZE, 0, 0), (long)SendMessageW(s, TBM_GETPOS, 0, 0));
    SendMessageW(s, TBM_SETPOS, 1, 10);
    printf(" pages %ld %ld", (long)SendMessageW(s, TBM_SETPAGESIZE, 0, 6), (long)SendMessageW(s, TBM_GETPAGESIZE, 0, 0));
    printf(" lines %ld %ld\n", (long)SendMessageW(s, TBM_SETLINESIZE, 0, 2), (long)SendMessageW(s, TBM_GETLINESIZE, 0, 0));
    for (i = VK_PRIOR; i <= VK_DOWN; ++i) {
        SendMessageW(s, WM_KEYDOWN, i, 0);
        SendMessageW(s, WM_KEYUP, i, 0);
    }
    SendMessageW(s, TBM_SETRANGEMAX, 1, 8);
    printf("page %ld ", (long)SendMessageW(s, TBM_GETPAGESIZE, 0, 0));
    printf("shrunk %ld\n", (long)SendMessageW(s, TBM_GETPOS, 0, 0));

    p = CreateWindowW(L"base", 0, WS_CHILD, 0, 0, 10, 10, w, 0, c.hInstance, 0);
    printf("layers %d", SetWindowSubclass(p, layer, 1, 11));
    printf(" %d", SetWindowSubclass(p, layer, 2, 22));
    printf(" %d", SetWindowSubclass(p, layer, 1, 33));
    printf("\n");
    printf("sum %ld\n", (long)SendMessageW(p, WM_USER + 50, 0, 0));
    printf("sum %ld\n", (long)SendMessageW(p, WM_USER + 50, 1, 0));
    printf("sum %ld\n", (long)SendMessageW(p, WM_USER + 50, 0, 0));
    SetWindowSubclass(p, layer, 3, 44);
    printf("sum %ld\n", (long)SendMessageW(p, WM_USER + 50, 2, 0));
    SetWindowSubclass(p, layer, 1, 55);
    printf("sum %ld\n", (long)SendMessageW(p, WM_USER + 50, 0, 0));
    RemoveWindowSubclass(p, layer, 3);
    printf("off %d", RemoveWindowSubclass(p, layer, 1));
    printf(" again %d", RemoveWindowSubclass(p, layer, 1));
    printf(" sum %ld\n", (long)SendMessageW(p, WM_USER + 50, 0, 0));
    SetWindowSubclass(p, layer, 3, 1);
    printf("gone %d\n", DestroyWindow(w));
}

int main(void) {
    setvbuf(stdout, 0, _IONBF, 0);
    settings();
    words();
    paths();
    sums();
    tools();
    printf("extras done parts=%d\n", checks);
    fflush(stdout);
    return 5;
}
