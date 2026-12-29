#!/bin/sh
set -e
cd "$(dirname "$0")"
CC="${MINGW_CC:-x86_64-w64-mingw32-gcc} -Wl,--no-insert-timestamp"
case "$CC" in i686*) PLAIN=-Wl,--kill-at ;; *) PLAIN= ;; esac
if printf "" | $CC -mcrtdll=msvcrt-os -E - >/dev/null 2>&1; then CC="$CC -mcrtdll=msvcrt-os"; fi
OUT="${1:-../../build/pe-mingw}"
PEINFO="${PEINFO:-../../build/peinfo}"
mkdir -p "$OUT"

cat > "$OUT/stdio.c" <<'C'
#include <stdio.h>
int main(void) {
    printf("Hello World\n");
    return 0;
}
C

cat > "$OUT/crt.c" <<'C'
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <errno.h>
#include <windows.h>

extern IMAGE_DOS_HEADER __ImageBase;

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        failures++;
        printf("FAIL %s\n", what);
    }
}

static void first_handler(void) { printf("exit handler 1\n"); }
static void second_handler(void) { printf("exit handler 2\n"); }

#ifdef __i386__
static double on_the_stack(void *f, const double *values, int count, long long *whole) {
    double result = 0;
    int low, high;
    if (count == 2) {
        __asm__ volatile("fldl (%1)\n\tfldl 8(%1)\n\tcall *%2\n\tfstpl %0" : "=m"(result) : "S"(values), "D"(f) : "eax", "ecx", "edx", "cc", "memory");
    } else if (!whole) {
        __asm__ volatile("fldl (%1)\n\tcall *%2\n\tfstpl %0" : "=m"(result) : "S"(values), "D"(f) : "eax", "ecx", "edx", "cc", "memory");
    } else {
        __asm__ volatile("fldl (%2)\n\tcall *%3" : "=a"(low), "=d"(high) : "S"(values), "D"(f) : "ecx", "cc", "memory");
        *whole = (long long)high << 32 | (unsigned)low;
    }
    return result;
}

static void old_functions(void) {
    static const struct { const char *name; int count; double in[2], out; } sums[] = {
        { "_CIsqrt", 1, { 2.25 }, 1.5 }, { "_CIexp", 1, { 0 }, 1 }, { "_CIlog", 1, { 1 }, 0 }, { "_CIlog10", 1, { 1000 }, 3 }, { "_CIpow", 2, { 2, 10 }, 1024 }, { "_CIfmod", 2, { 7.5, 2 }, 1.5 },
    };
    static const struct { double in; long long out; } cuts[] = { { 1.9, 1 }, { -1.9, -1 }, { 0.5, 0 }, { 2.5, 2 }, { 3.5, 3 }, { 123456789012.75, 123456789012LL }, { -5e9, -5000000000LL } };
    HMODULE crt = GetModuleHandleA("msvcrt.dll");
    void *const cut = (void *)GetProcAddress(crt, "_ftol");
    int(__cdecl *seconds)(int *) = (void *)GetProcAddress(crt, "time");
    int(__cdecl *made)(struct tm *) = (void *)GetProcAddress(crt, "mktime");
    struct tm *(__cdecl *split)(const int *) = (void *)GetProcAddress(crt, "gmtime");
    double(__cdecl *apart)(int, int) = (void *)GetProcAddress(crt, "difftime");
    FILE *(__cdecl *files)(void) = (void *)GetProcAddress(crt, "__p__iob");
    unsigned short before, after;
    int i, then = 1000000000;
    for (i = 0; i < (int)(sizeof sums / sizeof sums[0]); i++) {
        void *f = (void *)GetProcAddress(crt, sums[i].name);
        check(f && on_the_stack(f, sums[i].in, sums[i].count, NULL) == sums[i].out, sums[i].name);
    }
    __asm__ volatile("fnstcw %0" : "=m"(before));
    for (i = 0; cut && i < (int)(sizeof cuts / sizeof cuts[0]); i++) {
        long long whole = 0;
        on_the_stack(cut, &cuts[i].in, 1, &whole);
        check(whole == cuts[i].out, "_ftol cuts towards zero");
    }
    __asm__ volatile("fnstcw %0" : "=m"(after));
    check(cut && before == after, "_ftol leaves the rounding as it was");
    check(seconds && made && split && apart && files, "the clock functions of old programs");
    if (seconds && made && split && apart && files) {
        struct tm t = *split(&then);
        int now[2] = { 0, 0x5A5A5A5A };
        check(t.tm_year == 101 && t.tm_mon == 8 && t.tm_mday == 9 && t.tm_hour == 1 && t.tm_min == 46 && t.tm_sec == 40 && made(&t) == then, "a moment in 2001 is taken apart and put together");
        check(seconds(now) == now[0] && now[0] > 1600000000 && now[1] == 0x5A5A5A5A && apart(now[0], then) == (double)(now[0] - then), "the time is four bytes");
        check(files() + 1 == stdout, "the three streams are where old programs look");
    }
}
#endif

int main(int argc, char **argv) {
    char text[96];
    char small[8];
    wchar_t wide[16];
    char narrow[16];
    int i, n;

    printf("argc=%d\n", argc);
    for (i = 0; i < argc; i++) printf("argv[%d]=<%s>\n", i, argv[i]);

    atexit(first_handler);
    atexit(second_handler);

    {
        char *a = malloc(100);
        char *z;
        memset(a, 'x', 100);
        a = realloc(a, 5000);
        check(a != NULL && a[0] == 'x' && a[99] == 'x', "realloc keeps the old bytes");
        z = calloc(10, 8);
        for (i = 0, n = 0; i < 80; i++) n |= z[i];
        check(z != NULL && n == 0, "calloc returns zeroed memory");
        free(a);
        free(z);
        check(malloc(128u << 20) == NULL, "an allocation past the heap cap fails");
    }

    n = sprintf(text, "%5d|%-5d|%05d|%x|%X|%#x|%s|%c|%%|%ld|%I64d", 42, 42, 42, 255, 255, 255, "str", 'c', -7L, 123456789012LL);
    check(strcmp(text, "   42|42   |00042|ff|FF|0xff|str|c|%|-7|123456789012") == 0, "sprintf formats integers, strings and characters");
    check(n == (int)strlen(text), "sprintf returns the length");
    n = _snprintf(small, sizeof small, "%s", "0123456789");
    check(n == -1, "_snprintf reports truncation");
    n = _snprintf(small, sizeof small, "%s", "01234567");
    check(n == 8, "_snprintf with an exact fit returns the size");
    printf("direct %d %s %5.2s|\n", 5, "msvcrt", "abcdef");
    fprintf(stderr, "to stderr %u\n", 3u);

    check(strlen("hello") == 5 && strcmp("a", "b") < 0 && strncmp("abcd", "abxx", 2) == 0, "string compare and length");
    check(strchr("hello", 'l') != NULL && strrchr("hello", 'l') - "hello" == 3 && strstr("hello", "llo") != NULL, "string search");
    strcpy(text, "ab");
    strcat(text, "cd");
    check(strcmp(text, "abcd") == 0 && memcmp("abc", "abd", 3) < 0, "string copy and concatenation");

    check(signal(SIGINT, SIG_IGN) == SIG_DFL && signal(SIGINT, SIG_DFL) == SIG_IGN, "signal returns the previous handler");
    errno = 0;
    check(strlen(strerror(EINVAL)) > 0 && getenv("NO_SUCH_VARIABLE") == NULL, "strerror and getenv");

    {
        HANDLE heap = GetProcessHeap();
        void *p = HeapAlloc(heap, HEAP_ZERO_MEMORY, 64);
        check(p != NULL && HeapSize(heap, 0, p) >= 64, "HeapAlloc and HeapSize");
        p = HeapReAlloc(heap, 0, p, 4096);
        check(p != NULL && HeapSize(heap, 0, p) >= 4096, "HeapReAlloc grows");
        check(HeapFree(heap, 0, p) != 0, "HeapFree");
    }

    {
        DWORD slot = TlsAlloc();
        check(slot != TLS_OUT_OF_INDEXES, "TlsAlloc");
        check(TlsSetValue(slot, (void *)0x1234) && TlsGetValue(slot) == (void *)0x1234, "TlsSetValue and TlsGetValue");
        check(TlsFree(slot) != 0 && TlsFree(slot) == 0, "TlsFree once");
    }

    {
        CRITICAL_SECTION cs;
        InitializeCriticalSection(&cs);
        EnterCriticalSection(&cs);
        EnterCriticalSection(&cs);
        check(cs.RecursionCount == 2, "a critical section counts recursion");
        LeaveCriticalSection(&cs);
        LeaveCriticalSection(&cs);
        check(cs.RecursionCount == 0, "and releases it");
        DeleteCriticalSection(&cs);
    }

    {
        HMODULE self = GetModuleHandleA(NULL);
        HMODULE k32 = GetModuleHandleA("KERNEL32");
        check(self != NULL && (char *)self == (char *)&__ImageBase, "GetModuleHandle(NULL) is the image base");
        check(k32 != NULL && GetProcAddress(k32, "GetLastError") != NULL && GetProcAddress(k32, "NoSuchFunction") == NULL, "GetProcAddress");
        check(GetModuleHandleA("nosuch.dll") == NULL, "an unknown module is not found");
        check(strstr(GetCommandLineA(), ".exe") != NULL, "GetCommandLineA");
        check(GetModuleFileNameA(NULL, text, sizeof text) > 0, "GetModuleFileNameA");
    }

    n = MultiByteToWideChar(CP_UTF8, 0, "h\xc3\xa9llo \xf0\x9f\x98\x80", -1, wide, 16);
    check(n == 9 && wide[1] == 0x00E9 && wide[6] == 0xD83D && wide[7] == 0xDE00, "MultiByteToWideChar decodes UTF-8 including a surrogate pair");
    n = WideCharToMultiByte(CP_UTF8, 0, wide, -1, narrow, sizeof narrow, NULL, NULL);
    check(n == 12 && (unsigned char)narrow[1] == 0xC3, "WideCharToMultiByte encodes it back");
    check(WideCharToMultiByte(CP_UTF8, 0, wide, -1, narrow, 4, NULL, NULL) == 0 && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "a short output buffer is reported");

#ifdef __i386__
    old_functions();
#endif
    printf("done failures=%d\n", failures);
    return failures ? 100 + failures : 7;
}
C

cat > "$OUT/ucrt.c" <<'C'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <errno.h>
#include <windows.h>

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        failures++;
        printf("FAIL %s\n", what);
    }
}

static void first_handler(void) { printf("exit handler 1\n"); }
static void second_handler(void) { printf("exit handler 2\n"); }

typedef size_t (__cdecl *strlen_fn)(const char *);

int main(int argc, char **argv) {
    char text[96];
    char small[8];
    int i, n;

    printf("argc=%d\n", argc);
    for (i = 0; i < argc; i++) printf("argv[%d]=<%s>\n", i, argv[i]);

    atexit(first_handler);
    atexit(second_handler);

    {
        char *a = malloc(100);
        char *z;
        memset(a, 'x', 100);
        a = realloc(a, 5000);
        check(a != NULL && a[0] == 'x' && a[99] == 'x', "realloc keeps the old bytes");
        z = calloc(10, 8);
        for (i = 0, n = 0; i < 80; i++) n |= z[i];
        check(z != NULL && n == 0, "calloc returns zeroed memory");
        free(a);
        free(z);
        check(malloc(128u << 20) == NULL, "an allocation past the heap cap fails");
    }

    n = sprintf(text, "%5d|%-5d|%05d|%x|%X|%#x|%s|%c|%%|%ld|%lld", 42, 42, 42, 255, 255, 255, "str", 'c', -7L, 123456789012LL);
    check(strcmp(text, "   42|42   |00042|ff|FF|0xff|str|c|%|-7|123456789012") == 0, "sprintf formats integers, strings and characters");
    check(n == (int)strlen(text), "sprintf returns the length");

    n = snprintf(small, sizeof small, "%s", "0123456789");
    check(n == 10 && strcmp(small, "0123456") == 0, "snprintf returns the full length and always terminates");
    n = snprintf(small, sizeof small, "%s", "01234567");
    check(n == 8 && strcmp(small, "0123456") == 0, "snprintf with an exact fit loses the last character to the terminator");
    n = snprintf(NULL, 0, "%d-%d", 12, 345);
    check(n == 6, "snprintf with no buffer measures");
    n = _snprintf(small, sizeof small, "%s", "0123456789");
    check(n == -1, "_snprintf reports truncation");

    printf("direct %d %s %5.2s|\n", 5, "ucrt", "abcdef");
    fprintf(stderr, "to stderr %u\n", 3u);
    puts("a line");
    fputs("no newline;", stdout);
    putchar('\n');
    fflush(stdout);

    check(strlen("hello") == 5 && strcmp("a", "b") < 0 && strncmp("abcd", "abxx", 2) == 0, "string compare and length");
    check(strchr("hello", 'l') != NULL && strrchr("hello", 'l') - "hello" == 3 && strstr("hello", "llo") != NULL, "string search");
    strcpy(text, "ab");
    strcat(text, "cd");
    check(strcmp(text, "abcd") == 0 && memcmp("abc", "abd", 3) < 0, "string copy and concatenation");

    check(signal(SIGINT, SIG_IGN) == SIG_DFL && signal(SIGINT, SIG_DFL) == SIG_IGN, "signal returns the previous handler");
    errno = 0;
    check(strlen(strerror(EINVAL)) > 0 && getenv("NO_SUCH_VARIABLE") == NULL, "strerror and getenv");

    {
        HMODULE ucrt = GetModuleHandleA("ucrtbase.dll");
        HMODULE viaset = GetModuleHandleA("api-ms-win-crt-string-l1-1-0.dll");
        HMODULE loaded = LoadLibraryA("C:\\Windows\\System32\\ucrtbase.dll");
        strlen_fn fn;
        check(ucrt != NULL && ucrt == viaset && ucrt == loaded, "ucrtbase is one module under its real name, an api set name and a path");
        fn = (strlen_fn)GetProcAddress(ucrt, "strlen");
        check(fn != NULL && fn("four") == 4, "GetProcAddress on ucrtbase returns a callable function");
        check(GetProcAddress(ucrt, "NoSuchFunction") == NULL, "an unknown export is not found");
        check(LoadLibraryA("nosuchlib.dll") == NULL && GetLastError() == ERROR_MOD_NOT_FOUND, "LoadLibrary of an unknown library fails with ERROR_MOD_NOT_FOUND");
        check(FreeLibrary(loaded) != 0, "FreeLibrary");
    }

    printf("done failures=%d\n", failures);
    return failures ? 100 + failures : 7;
}
C

cat > "$OUT/dllmath.c" <<'C'
#include <windows.h>
#include <stdio.h>

static int calls;

__declspec(dllexport) int add(int a, int b) {
    calls++;
    return a + b;
}

__declspec(dllexport) int call_count(void) { return calls; }

__declspec(dllexport) int exported_value = 41;

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID reserved) {
    (void)h;
    printf("dllmath reason=%lu reserved=%d\n", (unsigned long)reason, reserved != NULL);
    return TRUE;
}
C

cat > "$OUT/dllchain.c" <<'C'
#include <windows.h>
#include <stdio.h>

__declspec(dllimport) int add(int a, int b);

int add3(int a, int b, int c) { return add(add(a, b), c); }

int plus_one(int a) { return a + 1; }

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID reserved) {
    (void)h;
    printf("dllchain reason=%lu reserved=%d\n", (unsigned long)reason, reserved != NULL);
    return TRUE;
}
C

cat > "$OUT/dllplug.c" <<'C'
#include <windows.h>
#include <stdio.h>

__declspec(dllexport) int plug_value(void) { return 99; }

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID reserved) {
    (void)h;
    printf("dllplug reason=%lu reserved=%d\n", (unsigned long)reason, reserved != NULL);
    return TRUE;
}
C

cat > "$OUT/dllfail.c" <<'C'
#include <windows.h>

__declspec(dllexport) int never(void) { return 0; }

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID reserved) {
    (void)h;
    (void)reserved;
    return reason == DLL_PROCESS_ATTACH ? FALSE : TRUE;
}
C

cat > "$OUT/dyn.c" <<'C'
#include <windows.h>
#include <stdio.h>

__declspec(dllimport) int add3(int a, int b, int c);

typedef int(__cdecl *add_fn)(int, int);
typedef int(__cdecl *value_fn)(void);
typedef int(__cdecl *step_fn)(int);

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        failures++;
        printf("FAIL %s\n", what);
    }
}

int main(void) {
    HMODULE chain = GetModuleHandleA("dllchain.dll");
    HMODULE math = GetModuleHandleA("DLLMATH");
    HMODULE k32 = GetModuleHandleA("kernel32.dll");
    HMODULE plug;
    add_fn add;
    step_fn step;
    value_fn plug_value;
    int *data;
    char name[64];

    printf("start\n");
    check(chain != NULL && math != NULL && chain != math, "both static dependencies are loaded");
    check(add3(1, 2, 3) == 6, "a call through two DLLs");
    add = (add_fn)GetProcAddress(math, "add");
    check(add != NULL && add(40, 2) == 42, "GetProcAddress by name");
    check(GetProcAddress(math, MAKEINTRESOURCEA(1)) == (FARPROC)add, "the same function by ordinal");
    check(GetProcAddress(chain, "fwd_add") == (FARPROC)add, "a forwarder into another DLL resolves to the real function");
    check(GetProcAddress(chain, "fwd_sleep") == GetProcAddress(k32, "Sleep"), "a forwarder into kernel32 resolves to the stub");
    step = (step_fn)GetProcAddress(chain, MAKEINTRESOURCEA(9));
    check(step != NULL && step(4) == 5, "an export that was given an explicit ordinal");
    data = (int *)GetProcAddress(math, "exported_value");
    check(data != NULL && *data == 41, "exported data");
    SetLastError(0);
    check(GetProcAddress(math, "nothere") == NULL && GetLastError() == ERROR_PROC_NOT_FOUND, "an unknown export");
    check(GetProcAddress(math, MAKEINTRESOURCEA(99)) == NULL, "an ordinal past the table");
    check(GetModuleFileNameA(math, name, sizeof name) > 0 && name[0] == 'd', "the name of a loaded module");
    check(LoadLibraryA("C:\\somewhere\\DllMath.dll") == math, "a loaded DLL is found again by any spelling of its name");
    check(FreeLibrary(math) != 0 && GetModuleHandleA("dllmath.dll") == math, "FreeLibrary balances it and the static import keeps it loaded");

    plug = LoadLibraryA("dllplug.dll");
    check(plug != NULL, "a DLL loaded at run time");
    plug_value = (value_fn)GetProcAddress(plug, "plug_value");
    check(plug_value != NULL && plug_value() == 99, "a call into it");
    check(FreeLibrary(plug) != 0 && GetModuleHandleA("dllplug.dll") == NULL, "it is unloaded with its last reference");
    plug = LoadLibraryA("dllplug.dll");
    check(plug != NULL, "and can be loaded again");

    SetLastError(0);
    check(LoadLibraryA("nosuch.dll") == NULL && GetLastError() == ERROR_MOD_NOT_FOUND, "an unknown DLL is ERROR_MOD_NOT_FOUND");
    check(LoadLibraryA("dllfail.dll") == NULL && GetLastError() == ERROR_DLL_INIT_FAILED, "a DLL whose DllMain fails is ERROR_DLL_INIT_FAILED");
    check(GetModuleHandleA("dllfail.dll") == NULL, "and is not left loaded");

    printf("done failures=%d\n", failures);
    return failures ? 100 + failures : 7;
}
C

cat > "$OUT/dllchain.def" <<'D'
LIBRARY dllchain.dll
EXPORTS
    add3
    plus_one @9
    fwd_add = dllmath.add
    fwd_sleep = KERNEL32.Sleep
D

cat > "$OUT/sysio.c" <<'C'
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int failures;
static LARGE_INTEGER frequency;

static void check(int ok, const char *what) {
    if (!ok) {
        failures++;
        printf("FAIL %s\n", what);
    }
}

static unsigned long long micros(void) {
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    unsigned long long n = (unsigned long long)c.QuadPart;
    unsigned long long f = (unsigned long long)frequency.QuadPart;
    return n / f * 1000000ull + n % f * 1000000ull / f;
}

static unsigned long long as_u64(FILETIME t) {
    return ((unsigned long long)t.dwHighDateTime << 32) | t.dwLowDateTime;
}

int main(void) {
    check(QueryPerformanceFrequency(&frequency) && frequency.QuadPart > 0, "QueryPerformanceFrequency");
    unsigned long long t0 = micros();
    ULONGLONG k0 = GetTickCount64();
    FILETIME w0, w1;
    GetSystemTimeAsFileTime(&w0);
    Sleep(120);
    unsigned long long t1 = micros();
    ULONGLONG k1 = GetTickCount64();
    GetSystemTimeAsFileTime(&w1);
    check(t1 > t0 && t1 - t0 >= 100000 && t1 - t0 < 5000000, "the performance counter measures a sleep");
    check(k1 >= k0 + 100 && k1 - k0 < 5000, "the tick count measures a sleep");
    check(as_u64(w1) >= as_u64(w0) + 1000000 && as_u64(w1) - as_u64(w0) < 50000000, "the system time advances by about the sleep");
    printf("sysio clock: %lld Hz, slept %llu us, ticks %llu ms\n", (long long)frequency.QuadPart, t1 - t0, (unsigned long long)(k1 - k0));

    HANDLE h = CreateFileA("A:\\sysio.exe", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    check(h != INVALID_HANDLE_VALUE, "open the program file");
    LARGE_INTEGER size;
    size.QuadPart = 0;
    if (h != INVALID_HANDLE_VALUE) {
        unsigned char buf[600];
        DWORD got = 0;
        check(GetFileType(h) == FILE_TYPE_DISK && GetFileSizeEx(h, &size) && size.QuadPart > 1024, "file type and size");
        check(ReadFile(h, buf, 2, &got, NULL) && got == 2 && buf[0] == 'M' && buf[1] == 'Z', "the file starts with MZ");
        LARGE_INTEGER to;
        to.QuadPart = 0x3C;
        check(SetFilePointerEx(h, to, NULL, FILE_BEGIN) && ReadFile(h, buf, 4, &got, NULL) && got == 4, "read the PE header offset");
        to.QuadPart = (LONGLONG)(buf[0] | (buf[1] << 8) | (buf[2] << 16) | ((unsigned)buf[3] << 24));
        check(SetFilePointerEx(h, to, NULL, FILE_BEGIN) && ReadFile(h, buf, 4, &got, NULL) && got == 4 && memcmp(buf, "PE\0\0", 4) == 0, "the PE signature is where the header says");
        to.QuadPart = 0;
        SetFilePointerEx(h, to, NULL, FILE_BEGIN);
        LONGLONG total = 0;
        while (ReadFile(h, buf, sizeof(buf), &got, NULL) && got > 0) total += got;
        check(total == size.QuadPart, "reading to the end returns exactly the file size");
        to.QuadPart = -1;
        SetLastError(0);
        check(!SetFilePointerEx(h, to, NULL, FILE_BEGIN) && GetLastError() == ERROR_NEGATIVE_SEEK, "a negative seek fails");
        check(CloseHandle(h), "close");
        check(!CloseHandle(h) && GetLastError() == ERROR_INVALID_HANDLE, "closing twice fails");
    }

    WIN32_FILE_ATTRIBUTE_DATA copied;
    check(CopyFileA("A:\\sysio.exe", "copied.exe", TRUE) && GetFileAttributesExA("copied.exe", GetFileExInfoStandard, &copied) && copied.nFileSizeLow == (DWORD)size.QuadPart, "the program copies a file out of its own folder");
    SetLastError(0);
    check(!CopyFileA("A:\\sysio.exe", "copied.exe", TRUE) && GetLastError() == ERROR_FILE_EXISTS, "but not over another one unless asked");
    SetLastError(0);
    check(!CopyFileA("A:\\nosuch.bin", "copied.exe", FALSE) && GetLastError() == ERROR_FILE_NOT_FOUND && GetFileAttributesExA("copied.exe", GetFileExInfoStandard, &copied) && copied.nFileSizeLow == (DWORD)size.QuadPart, "a missing file leaves the target alone");
    check(DeleteFileA("copied.exe"), "the copy can be deleted");

    WIN32_FIND_DATAA fd;
    HANDLE s = FindFirstFileA("A:\\*.exe", &fd);
    int found_self = 0;
    int listed = 0;
    DWORD self_size = 0;
    if (s != INVALID_HANDLE_VALUE) {
        do {
            listed++;
            if (strcmp(fd.cFileName, "sysio.exe") == 0) {
                found_self = 1;
                self_size = fd.nFileSizeLow;
            }
        } while (FindNextFileA(s, &fd));
        check(GetLastError() == ERROR_NO_MORE_FILES, "the end of a search is ERROR_NO_MORE_FILES");
        FindClose(s);
    }
    check(listed >= 1 && found_self && (LONGLONG)self_size == size.QuadPart, "a search lists the program with its size");
    printf("sysio search: %d programs\n", listed);

    SetLastError(0);
    h = CreateFileA("nosuch.bin", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    check(h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND, "a missing file is ERROR_FILE_NOT_FOUND");
    h = CreateFileA("A:\\sysio.exe", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    check(h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED, "writing is denied");
    check(GetFileAttributesA("A:\\sysio.exe") != INVALID_FILE_ATTRIBUTES && GetFileAttributesA("nosuch.bin") == INVALID_FILE_ATTRIBUTES, "file attributes");

    char env[16];
    check(SetEnvironmentVariableA("Aphelion", "yes") && GetEnvironmentVariableA("APHELION", env, sizeof(env)) == 3 && strcmp(env, "yes") == 0, "environment variables ignore case");
    DWORD slot = FlsAlloc(NULL);
    check(slot != FLS_OUT_OF_INDEXES && FlsSetValue(slot, (PVOID)42) && FlsGetValue(slot) == (PVOID)42 && FlsFree(slot), "fiber local storage");
    SRWLOCK lock = SRWLOCK_INIT;
    AcquireSRWLockExclusive(&lock);
    check(!TryAcquireSRWLockExclusive(&lock), "an exclusive lock is exclusive");
    ReleaseSRWLockExclusive(&lock);
    check(TryAcquireSRWLockExclusive(&lock), "and can be taken again");
    ReleaseSRWLockExclusive(&lock);

    printf("sysio done failures=%d\n", failures);
    return failures ? 1 : 6;
}
C

cat > "$OUT/files.c" <<'C'
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int failures;
static char big[20000];
static char back[20000];

static void check(int ok, const char *what) {
    if (!ok) {
        failures++;
        printf("FAIL %s\n", what);
    }
}

static int is_dir(const char *path) {
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

static int is_file(const char *path) {
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static int put(const char *path, const void *data, DWORD length) {
    DWORD done = 0;
    HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    int ok;
    if (h == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(h, data, length, &done, NULL) && done == length;
    return CloseHandle(h) && ok;
}

static long get(const char *path, void *buf, DWORD cap) {
    DWORD got = 0;
    long total = 0;
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    while ((DWORD)total < cap && ReadFile(h, (char *)buf + total, cap - (DWORD)total, &got, NULL) && got > 0) total += (long)got;
    CloseHandle(h);
    return total;
}

static DWORD open_error(const char *path, DWORD access, DWORD disposition, DWORD flags) {
    HANDLE h;
    SetLastError(0);
    h = CreateFileA(path, access, 0, NULL, disposition, FILE_ATTRIBUTE_NORMAL | flags, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    CloseHandle(h);
    return 0;
}

static int same_wide(const WCHAR *a, const WCHAR *b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static int list(const char *pattern, int *directories) {
    WIN32_FIND_DATAA fd;
    int count = 0;
    HANDLE s = FindFirstFileA(pattern, &fd);
    if (directories) *directories = 0;
    if (s == INVALID_HANDLE_VALUE) return -1;
    do {
        count++;
        if (directories && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) (*directories)++;
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) count += 1000;
    } while (FindNextFileA(s, &fd));
    FindClose(s);
    return count;
}

int main(void) {
    char text[64];
    char *part = NULL;
    DWORD got = 0;
    DWORD n;
    HANDLE h;
    int i, count, dirs;
    BY_HANDLE_FILE_INFORMATION info;
    FILETIME ft;

    check(!is_file("ftest") && !is_dir("ftest"), "the work directory starts without the test directory");
    check(CreateDirectoryA("ftest", NULL) && is_dir("ftest"), "CreateDirectory makes a directory");
    SetLastError(0);
    check(!CreateDirectoryA("ftest", NULL) && GetLastError() == ERROR_ALREADY_EXISTS, "creating it again is ERROR_ALREADY_EXISTS");
    SetLastError(0);
    check(!CreateDirectoryA("ftest\\a\\b", NULL) && GetLastError() == ERROR_PATH_NOT_FOUND, "a directory under a missing one is ERROR_PATH_NOT_FOUND");
    check(CreateDirectoryA("ftest\\a", NULL) && CreateDirectoryA("ftest/a/b", NULL) && is_dir("ftest\\a\\b") && is_dir("ftest/a/b"), "nested directories, with either separator");
    check(open_error("ftest\\a*b", GENERIC_WRITE, CREATE_NEW, 0) == ERROR_INVALID_NAME, "a wildcard in a file name is ERROR_INVALID_NAME");

    check(put("ftest\\hello.txt", "hello, world\n", 13), "create a file and write it");
    check(get("ftest\\hello.txt", back, sizeof(back)) == 13 && memcmp(back, "hello, world\n", 13) == 0, "the file reads back as written");
    h = CreateFileA("ftest\\hello.txt", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    check(h != INVALID_HANDLE_VALUE && GetFileSize(h, NULL) == 13 && GetFileType(h) == FILE_TYPE_DISK, "size and type of an open file");
    memset(&info, 0, sizeof(info));
    check(h != INVALID_HANDLE_VALUE && GetFileInformationByHandle(h, &info) && info.nFileSizeLow == 13 && info.nFileSizeHigh == 0 &&
          (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0, "GetFileInformationByHandle describes a file");
    check(h != INVALID_HANDLE_VALUE && GetFileTime(h, NULL, NULL, &ft) && (ft.dwHighDateTime | ft.dwLowDateTime) != 0, "GetFileTime gives a time");
    SetLastError(0);
    check(h != INVALID_HANDLE_VALUE && !WriteFile(h, "x", 1, &got, NULL) && GetLastError() == ERROR_ACCESS_DENIED, "writing through a read-only handle is ERROR_ACCESS_DENIED");
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);

    check(open_error("ftest\\hello.txt", GENERIC_WRITE, CREATE_NEW, 0) == ERROR_FILE_EXISTS, "CREATE_NEW on an existing file is ERROR_FILE_EXISTS");
    check(open_error("ftest\\none.txt", GENERIC_READ, OPEN_EXISTING, 0) == ERROR_FILE_NOT_FOUND, "a missing file is ERROR_FILE_NOT_FOUND");
    check(open_error("ftest\\nodir\\none.txt", GENERIC_READ, OPEN_EXISTING, 0) == ERROR_PATH_NOT_FOUND, "a missing directory is ERROR_PATH_NOT_FOUND");
    check(open_error("ftest\\hello.txt\\x", GENERIC_READ, OPEN_EXISTING, 0) == ERROR_PATH_NOT_FOUND, "a file used as a directory is ERROR_PATH_NOT_FOUND");
    check(open_error("ftest\\hello.txt\\x", GENERIC_WRITE, CREATE_NEW, 0) == ERROR_PATH_NOT_FOUND, "creating under a file is ERROR_PATH_NOT_FOUND");
    check(open_error("ftest\\none.txt", GENERIC_WRITE, TRUNCATE_EXISTING, 0) == ERROR_FILE_NOT_FOUND && !is_file("ftest\\none.txt"), "TRUNCATE_EXISTING does not create");

    SetLastError(0);
    h = CreateFileA("ftest\\new.txt", GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    check(h != INVALID_HANDLE_VALUE && GetLastError() == 0, "OPEN_ALWAYS creates a missing file without an error");
    check(h != INVALID_HANDLE_VALUE && WriteFile(h, "abc", 3, &got, NULL) && got == 3 && CloseHandle(h), "write the new file");
    SetLastError(0);
    h = CreateFileA("ftest\\new.txt", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    check(h != INVALID_HANDLE_VALUE && GetLastError() == ERROR_ALREADY_EXISTS && GetFileSize(h, NULL) == 3, "OPEN_ALWAYS on an existing file keeps it and sets ERROR_ALREADY_EXISTS");
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    SetLastError(0);
    h = CreateFileA("ftest\\new.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    check(h != INVALID_HANDLE_VALUE && GetLastError() == ERROR_ALREADY_EXISTS && GetFileSize(h, NULL) == 0, "CREATE_ALWAYS on an existing file empties it and sets ERROR_ALREADY_EXISTS");
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    check(put("ftest\\new.txt", "abc", 3), "write it again");

    h = CreateFileA("ftest\\pos.bin", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    check(h != INVALID_HANDLE_VALUE, "create a file for reading and writing");
    if (h != INVALID_HANDLE_VALUE) {
        memset(back, 0, 16);
        check(WriteFile(h, "0123456789", 10, &got, NULL) && got == 10, "write ten bytes");
        check(SetFilePointer(h, 0, NULL, FILE_END) == 10 && WriteFile(h, "AB", 2, &got, NULL) && GetFileSize(h, NULL) == 12, "append at the end");
        check(SetFilePointer(h, 3, NULL, FILE_BEGIN) == 3 && WriteFile(h, "xyz", 3, &got, NULL) && got == 3, "overwrite in the middle");
        check(SetFilePointer(h, 0, NULL, FILE_BEGIN) == 0 && ReadFile(h, back, 12, &got, NULL) && got == 12 && memcmp(back, "012xyz6789AB", 12) == 0, "the middle write landed and nothing else changed");
        check(SetFilePointer(h, 5, NULL, FILE_BEGIN) == 5 && SetEndOfFile(h) && GetFileSize(h, NULL) == 5, "SetEndOfFile truncates at the position");
        check(SetFilePointer(h, 0, NULL, FILE_BEGIN) == 0 && ReadFile(h, back, 16, &got, NULL) && got == 5 && memcmp(back, "012xy", 5) == 0, "the truncated file keeps its start");
        check(SetFilePointer(h, -2, NULL, FILE_END) == 3, "seek back from the end");
        check(CloseHandle(h), "close");
    }

    h = CreateFileA("ftest\\seq.txt", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    check(h != INVALID_HANDLE_VALUE && WriteFile(h, "ab", 2, &got, NULL) && WriteFile(h, "cd", 2, &got, NULL) && WriteFile(h, "ef", 2, &got, NULL) && GetFileSize(h, NULL) == 6, "writes one after another follow each other");
    if (h != INVALID_HANDLE_VALUE) {
        memset(back, 0, 16);
        check(SetFilePointer(h, 0, NULL, FILE_BEGIN) == 0 && ReadFile(h, back, 4, &got, NULL) && got == 4 && ReadFile(h, back + 4, 4, &got, NULL) && got == 2 && memcmp(back, "abcdef", 6) == 0, "reads one after another follow each other");
        check(ReadFile(h, back, 4, &got, NULL) && got == 0, "a read at the end returns nothing");
        CloseHandle(h);
    }
    check(DeleteFileA("ftest\\seq.txt"), "delete it");
    SetLastError(0);
    check(!CreateDirectoryA("\\", NULL) && GetLastError() == ERROR_ACCESS_DENIED, "the root cannot be created");

    for (i = 0; i < (int)sizeof(big); i++) big[i] = (char)(i * 7 + i / 251);
    check(put("ftest\\big.bin", big, sizeof(big)), "one write of twenty thousand bytes");
    check(get("ftest\\big.bin", back, sizeof(back)) == (long)sizeof(big) && memcmp(back, big, sizeof(big)) == 0, "and one read of them returns every byte");

    check(GetCurrentDirectoryA(sizeof(text), text) == 1 && strcmp(text, "\\") == 0, "the working directory starts at the root");
    check(SetCurrentDirectoryA("ftest") && GetCurrentDirectoryA(sizeof(text), text) == 6 && strcmp(text, "\\ftest") == 0, "SetCurrentDirectory enters a directory");
    check(is_file("hello.txt") && is_dir("a\\b") && is_file("..\\ftest\\hello.txt") && is_file("\\ftest\\hello.txt") && is_file("C:\\ftest\\hello.txt") && is_dir(".") && is_dir(".."), "names resolve against it, and absolutely");
    check(is_dir("..\\..\\..") && is_file("..\\..\\ftest\\hello.txt"), "dot-dot stops at the root");
    SetLastError(0);
    check(!SetCurrentDirectoryA("nodir") && GetLastError() == ERROR_FILE_NOT_FOUND, "entering a missing directory fails");
    SetLastError(0);
    check(!SetCurrentDirectoryA("hello.txt") && GetLastError() == ERROR_DIRECTORY, "entering a file fails with ERROR_DIRECTORY");
    count = list("*", &dirs);
    check(count == 5 && dirs == 1, "it holds four files and one directory and no dot entries");
    check(SetCurrentDirectoryA("a\\b") && GetCurrentDirectoryA(sizeof(text), text) == 10 && strcmp(text, "\\ftest\\a\\b") == 0, "enter a nested directory");
    check(GetCurrentDirectoryA(3, text) == 11, "a buffer that is too small is told the size it needs");
    check(SetCurrentDirectoryA("\\") && GetCurrentDirectoryA(sizeof(text), text) == 1, "back to the root");

    n = GetFullPathNameA("ftest\\a\\..\\hello.txt", sizeof(text), text, &part);
    check(n == 16 && strcmp(text, "\\ftest\\hello.txt") == 0 && part != NULL && strcmp(part, "hello.txt") == 0, "GetFullPathName removes dot-dot and finds the file part");

    check(list("ftest\\*", &dirs) == 5 && dirs == 1, "FindFirstFile lists a subdirectory");
    check(list("ftest\\*.bin", NULL) == 2 && list("ftest\\h*", NULL) == 1 && list("ftest\\hello.txt", NULL) == 1, "patterns select by name");
    check(list("ftest\\a\\*", &dirs) == 1 && dirs == 1 && list("\\ftest\\a\\b\\*", NULL) == -1, "a nested search and an empty directory");
    SetLastError(0);
    check(list("ftest\\zzz*", NULL) == -1 && GetLastError() == ERROR_FILE_NOT_FOUND, "no match is ERROR_FILE_NOT_FOUND");
    SetLastError(0);
    check(list("nodir\\*", NULL) == -1 && GetLastError() == ERROR_PATH_NOT_FOUND, "a missing directory is ERROR_PATH_NOT_FOUND");
    check(list("\\*", &dirs) >= 1 && dirs >= 1, "the root lists the test directory");

    check(CreateDirectoryA("ftest\\many", NULL), "a directory for many files");
    for (i = 0; i < 40; i++) {
        sprintf(text, "ftest\\many\\f%02d.txt", i);
        if (!put(text, text, (DWORD)strlen(text))) break;
    }
    check(i == 40, "forty files are created");
    {
        WIN32_FIND_DATAA fd;
        int seen[40];
        int total = 0, repeated = 0;
        HANDLE s;
        memset(seen, 0, sizeof(seen));
        s = FindFirstFileA("ftest\\many\\*", &fd);
        if (s != INVALID_HANDLE_VALUE) {
            do {
                int k = (fd.cFileName[1] - '0') * 10 + (fd.cFileName[2] - '0');
                total++;
                if (strlen(fd.cFileName) == 7 && fd.cFileName[0] == 'f' && k >= 0 && k < 40) {
                    if (seen[k]) repeated++;
                    seen[k] = 1;
                } else repeated++;
            } while (FindNextFileA(s, &fd));
            FindClose(s);
        }
        for (i = 0; i < 40; i++) total -= seen[i];
        check(total == 0 && repeated == 0, "a search returns each of the forty exactly once");
    }
    for (i = 0; i < 40; i++) {
        sprintf(text, "ftest\\many\\f%02d.txt", i);
        if (!DeleteFileA(text)) break;
    }
    check(i == 40 && RemoveDirectoryA("ftest\\many") && !is_dir("ftest\\many"), "and they are deleted one by one with their directory");

    check(MoveFileA("ftest\\hello.txt", "ftest\\a\\b\\moved.txt") && !is_file("ftest\\hello.txt") && get("ftest\\a\\b\\moved.txt", back, sizeof(back)) == 13, "MoveFile moves a file into another directory");
    SetLastError(0);
    check(!MoveFileA("ftest\\none.txt", "ftest\\x.txt") && GetLastError() == ERROR_FILE_NOT_FOUND, "moving a missing file is ERROR_FILE_NOT_FOUND");
    SetLastError(0);
    check(!MoveFileA("ftest\\new.txt", "ftest\\pos.bin") && GetLastError() == ERROR_ALREADY_EXISTS && is_file("ftest\\new.txt"), "moving onto an existing file is ERROR_ALREADY_EXISTS");
    check(MoveFileExA("ftest\\new.txt", "ftest\\pos.bin", MOVEFILE_REPLACE_EXISTING) && !is_file("ftest\\new.txt") && get("ftest\\pos.bin", back, sizeof(back)) == 3, "MOVEFILE_REPLACE_EXISTING replaces it");
    h = CreateFileA("ftest\\open.txt", GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    SetLastError(0);
    check(h != INVALID_HANDLE_VALUE && WriteFile(h, "abc", 3, &n, NULL) && !MoveFileA("ftest\\open.txt", "ftest\\other.txt") && GetLastError() == ERROR_SHARING_VIOLATION, "moving a file that is being written is ERROR_SHARING_VIOLATION");
    check(CloseHandle(h) && MoveFileA("ftest\\open.txt", "ftest\\other.txt") && get("ftest\\other.txt", back, sizeof(back)) == 3 && DeleteFileA("ftest\\other.txt"), "and it moves once it is closed");
    check(MoveFileA("ftest\\a", "ftest\\renamed") && !is_dir("ftest\\a") && get("ftest\\renamed\\b\\moved.txt", back, sizeof(back)) == 13, "a directory is renamed with what is in it");

    check(CopyFileA("ftest\\renamed\\b\\moved.txt", "ftest\\copy.txt", TRUE) && get("ftest\\copy.txt", back, sizeof(back)) == 13 && is_file("ftest\\renamed\\b\\moved.txt"), "CopyFile copies and keeps the source");
    SetLastError(0);
    check(!CopyFileA("ftest\\renamed\\b\\moved.txt", "ftest\\copy.txt", TRUE) && GetLastError() == ERROR_FILE_EXISTS, "copying onto a file with fail-if-exists is ERROR_FILE_EXISTS");
    check(CopyFileA("ftest\\big.bin", "ftest\\copy.txt", FALSE) && get("ftest\\copy.txt", back, sizeof(back)) == (long)sizeof(big) && memcmp(back, big, sizeof(big)) == 0, "copying over it replaces the content, all twenty thousand bytes");

    SetLastError(0);
    check(!DeleteFileA("ftest\\none.txt") && GetLastError() == ERROR_FILE_NOT_FOUND, "deleting a missing file is ERROR_FILE_NOT_FOUND");
    SetLastError(0);
    check(!DeleteFileA("ftest\\nodir\\x") && GetLastError() == ERROR_PATH_NOT_FOUND, "deleting under a missing directory is ERROR_PATH_NOT_FOUND");
    SetLastError(0);
    check(!DeleteFileA("ftest\\renamed") && GetLastError() == ERROR_ACCESS_DENIED && is_dir("ftest\\renamed"), "DeleteFile on a directory is ERROR_ACCESS_DENIED");
    SetLastError(0);
    check(!RemoveDirectoryA("ftest\\copy.txt") && GetLastError() == ERROR_DIRECTORY && is_file("ftest\\copy.txt"), "RemoveDirectory on a file is ERROR_DIRECTORY");
    SetLastError(0);
    check(!RemoveDirectoryA("ftest\\renamed") && GetLastError() == ERROR_DIR_NOT_EMPTY, "RemoveDirectory on a directory with files is ERROR_DIR_NOT_EMPTY");
    check(DeleteFileA("ftest\\renamed\\b\\moved.txt") && !is_file("ftest\\renamed\\b\\moved.txt") && RemoveDirectoryA("ftest\\renamed\\b") && RemoveDirectoryA("ftest\\renamed") && !is_dir("ftest\\renamed"), "empty directories are removed");

    h = CreateFileA("ftest\\temp.tmp", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    check(h != INVALID_HANDLE_VALUE && is_file("ftest\\temp.tmp"), "a delete-on-close file exists while open");
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    check(!is_file("ftest\\temp.tmp"), "and is gone once closed");

    check(open_error("ftest", GENERIC_READ, OPEN_EXISTING, 0) == ERROR_ACCESS_DENIED, "opening a directory without backup semantics is ERROR_ACCESS_DENIED");
    h = CreateFileA("ftest", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    memset(&info, 0, sizeof(info));
    check(h != INVALID_HANDLE_VALUE && GetFileInformationByHandle(h, &info) && (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY), "a directory opens with backup semantics");
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);

    {
        WIN32_FIND_DATAW wf;
        HANDLE s;
        h = CreateFileW(L"ftest\\w\u00e9.txt", GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        check(h != INVALID_HANDLE_VALUE && WriteFile(h, "w", 1, &got, NULL) && CloseHandle(h), "CreateFileW with a non-ASCII name");
        check(GetFileAttributesW(L"ftest\\w\u00e9.txt") != INVALID_FILE_ATTRIBUTES, "found by GetFileAttributesW");
        s = FindFirstFileW(L"ftest\\w*", &wf);
        check(s != INVALID_HANDLE_VALUE && same_wide(wf.cFileName, L"w\u00e9.txt"), "listed by FindFirstFileW");
        if (s != INVALID_HANDLE_VALUE) FindClose(s);
        check(MoveFileW(L"ftest\\w\u00e9.txt", L"ftest\\w2.txt") && DeleteFileW(L"ftest\\w2.txt") && CreateDirectoryW(L"ftest\\d\u00e9", NULL) && RemoveDirectoryW(L"ftest\\d\u00e9"), "the wide move, delete and directory calls");
    }

    check(is_file("A:\\files.exe") && is_dir("A:\\") && list("A:\\*.exe", NULL) >= 1, "A: is the read-only program directory");
    check(get("A:\\files.exe", back, sizeof(back)) > 1024 && back[0] == 'M' && back[1] == 'Z', "a program file reads from it");
    check(open_error("A:\\files.exe", GENERIC_WRITE, OPEN_EXISTING, 0) == ERROR_ACCESS_DENIED, "it cannot be written");
    SetLastError(0);
    check(!DeleteFileA("A:\\files.exe") && GetLastError() == ERROR_ACCESS_DENIED, "nor deleted");
    SetLastError(0);
    check(!CreateDirectoryA("A:\\made", NULL) && GetLastError() == ERROR_ACCESS_DENIED, "nor given new directories");
    check(open_error("D:\\x", GENERIC_READ, OPEN_EXISTING, 0) == ERROR_PATH_NOT_FOUND, "another drive is ERROR_PATH_NOT_FOUND");

    {
        FILE_BASIC_INFO basic;
        FILE_STANDARD_INFO standard;
        FILE_ATTRIBUTE_TAG_INFO tag;
        FILE_DISPOSITION_INFO gone;
        FILE_DISPOSITION_INFO_EX gone_ex;
        FILE_END_OF_FILE_INFO end;
        CREATEFILE2_EXTENDED_PARAMETERS more;
        COPYFILE2_EXTENDED_PARAMETERS copy;
        WCHAR name[8];
        memset(&more, 0, sizeof(more));
        more.dwSize = sizeof(more);
        more.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
        h = CreateFile2(L"ftest\\ex.bin", GENERIC_READ | GENERIC_WRITE | DELETE, 0, CREATE_NEW, &more);
        check(h != INVALID_HANDLE_VALUE && WriteFile(h, "0123456789", 10, &got, NULL) && got == 10, "CreateFile2 creates a file");
        check(GetFileInformationByHandleEx(h, FileStandardInfo, &standard, sizeof(standard)) && standard.EndOfFile.QuadPart == 10 && standard.AllocationSize.QuadPart == 512 && standard.NumberOfLinks == 1 && !standard.Directory && !standard.DeletePending, "its standard information");
        check(GetFileInformationByHandleEx(h, FileBasicInfo, &basic, sizeof(basic)) && basic.FileAttributes == FILE_ATTRIBUTE_NORMAL && basic.LastWriteTime.QuadPart > 0 && basic.ChangeTime.QuadPart == basic.LastWriteTime.QuadPart, "its basic information");
        check(GetFileInformationByHandleEx(h, FileAttributeTagInfo, &tag, sizeof(tag)) && tag.FileAttributes == FILE_ATTRIBUTE_NORMAL && tag.ReparseTag == 0, "its attributes and no reparse tag");
        SetLastError(0);
        check(!GetFileInformationByHandleEx(h, FileStandardInfo, &standard, 8) && GetLastError() == ERROR_BAD_LENGTH, "a short buffer is ERROR_BAD_LENGTH");
        {
            FILETIME when = { 0xE6A2C000u, 0x01D5A9C0u }, none = { 0, 0 }, seen;
            FILE_BASIC_INFO other = basic;
            check(SetFileTime(h, NULL, NULL, &when) && GetFileTime(h, NULL, NULL, &seen) && (((ULONGLONG)seen.dwHighDateTime << 32 | seen.dwLowDateTime) / 10000) == (((ULONGLONG)when.dwHighDateTime << 32 | when.dwLowDateTime) / 10000), "its last write time is set");
            check(SetFileTime(h, &none, &none, &none) && SetFileTime(h, NULL, NULL, NULL) && GetFileTime(h, NULL, NULL, &seen) && seen.dwHighDateTime == when.dwHighDateTime, "a zero time leaves it alone");
            other.LastWriteTime.QuadPart = 132000000000000000LL;
            check(SetFileInformationByHandle(h, FileBasicInfo, &other, sizeof(other)) && GetFileInformationByHandleEx(h, FileBasicInfo, &basic, sizeof(basic)) && basic.LastWriteTime.QuadPart == other.LastWriteTime.QuadPart, "and set through its basic information");
            other.FileAttributes = FILE_ATTRIBUTE_HIDDEN;
            SetLastError(0);
            check(!SetFileInformationByHandle(h, FileBasicInfo, &other, sizeof(other)) && GetLastError() == ERROR_NOT_SUPPORTED, "an attribute that is not kept is refused");
        }
        end.EndOfFile.QuadPart = 4;
        check(SetFileInformationByHandle(h, FileEndOfFileInfo, &end, sizeof(end)) && GetFileSize(h, NULL) == 4 && SetFilePointer(h, 0, NULL, FILE_CURRENT) == 10, "its end is moved and its position is not");
        CloseHandle(h);
        memset(&copy, 0, sizeof(copy));
        copy.dwSize = sizeof(copy);
        copy.dwCopyFlags = COPY_FILE_FAIL_IF_EXISTS;
        check(CopyFile2(L"ftest\\ex.bin", L"ftest\\ey.bin", &copy) == S_OK && CopyFile2(L"ftest\\ex.bin", L"ftest\\ey.bin", &copy) == HRESULT_FROM_WIN32(ERROR_FILE_EXISTS) && CopyFile2(L"ftest\\ex.bin", L"ftest\\ey.bin", NULL) == S_OK, "CopyFile2 copies, refuses an existing target when told to and replaces it otherwise");
        h = CreateFile2(L"ftest\\ex.bin", DELETE, 0, OPEN_EXISTING, NULL);
        gone.DeleteFile = TRUE;
        check(SetFileInformationByHandle(h, FileDispositionInfo, &gone, sizeof(gone)) && GetFileInformationByHandleEx(h, FileStandardInfo, &standard, sizeof(standard)) && standard.DeletePending, "a file is marked for deletion");
        gone.DeleteFile = FALSE;
        check(SetFileInformationByHandle(h, FileDispositionInfo, &gone, sizeof(gone)) && CloseHandle(h) && is_file("ftest\\ex.bin"), "and unmarked again");
        h = CreateFile2(L"ftest\\ex.bin", DELETE, 0, OPEN_EXISTING, NULL);
        gone_ex.Flags = FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS;
        check(SetFileInformationByHandle(h, FileDispositionInfoEx, &gone_ex, sizeof(gone_ex)) && CloseHandle(h) && !is_file("ftest\\ex.bin"), "a marked file is gone when its handle closes");
        more.dwFileFlags = FILE_FLAG_BACKUP_SEMANTICS;
        gone.DeleteFile = TRUE;
        h = CreateFile2(L"ftest", DELETE, 0, OPEN_EXISTING, &more);
        SetLastError(0);
        check(!SetFileInformationByHandle(h, FileDispositionInfo, &gone, sizeof(gone)) && GetLastError() == ERROR_DIR_NOT_EMPTY && CloseHandle(h), "a directory with entries is not marked");
        check(CreateDirectoryA("ftest\\gone", NULL), "an empty directory");
        h = CreateFile2(L"ftest\\gone", DELETE, 0, OPEN_EXISTING, &more);
        check(SetFileInformationByHandle(h, FileDispositionInfo, &gone, sizeof(gone)) && CloseHandle(h) && !is_dir("ftest\\gone"), "is, and goes the same way");
        check(DeleteFileA("ftest\\ey.bin"), "the copy is deleted");
        check(GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SDECIMAL, name, 8) == 2 && name[0] == '.' && GetLocaleInfoEx(L"xx-YY", LOCALE_SDECIMAL, name, 8) == 0, "locale facts are looked up by name");
    }

    check(DeleteFileA("ftest\\pos.bin") && DeleteFileA("ftest\\big.bin") && DeleteFileA("ftest\\copy.txt"), "clean up");
    check(list("ftest\\*", NULL) == -1 && RemoveDirectoryA("ftest") && !is_dir("ftest"), "the test directory is empty and removed");

    printf("files done failures=%d\n", failures);
    return failures ? 1 : 4;
}
C

cat > "$OUT/k32.c" <<'C'
typedef void* HANDLE;
typedef unsigned long DWORD;
typedef int BOOL;
__declspec(dllimport) HANDLE __stdcall GetStdHandle(DWORD);
__declspec(dllimport) BOOL __stdcall WriteFile(HANDLE, const void*, DWORD, DWORD*, void*);
__declspec(dllimport) void __stdcall ExitProcess(unsigned int);

static volatile DWORD written_at_start = 7;
static DWORD written;

void entry(void) {
    written_at_start = 0;
    written = written_at_start;
    HANDLE out = GetStdHandle((DWORD)-11);
    WriteFile(out, "Hello World\n", 12, &written, 0);
    ExitProcess(written == 12 ? 0 : 1);
}
C

cat > "$OUT/gaps.c" <<'C'
#include <stdio.h>
#include <conio.h>
#include <process.h>

int main(void) {
    FILE *f = _popen("x", "r");
    printf("%d %p\n", _kbhit(), (void *)f);
    return (int)_spawnl(_P_WAIT, "x.exe", "x.exe", (char *)NULL);
}
C

cat > "$OUT/threads.c" <<'C'
#include <windows.h>
#include <process.h>
#include <stdio.h>
#include <errno.h>

#define MOST 31

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        failures++;
        printf("FAIL %s\n", what);
    }
}

static __thread int tls_value = 7;
static DWORD tls_slot;
static CRITICAL_SECTION section;
static volatile long guarded;
static HANDLE ping, pong;
static volatile long rounds_seen;
static HANDLE items_available;
static volatile long consumed;
static volatile long queue_total;
static SRWLOCK queue_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE queue_ready = CONDITION_VARIABLE_INIT;
static int queue_items[16];
static int queue_count;
static int queue_closed;
static long long queue_sum;
static HANDLE gate;
static volatile long ran_before_resume;
static volatile long started;

static DWORD WINAPI return_code(LPVOID p) { return (DWORD)(size_t)p + 5; }

static DWORD WINAPI count_guarded(LPVOID p) {
    int i;
    (void)p;
    for (i = 0; i < 5000; i++) {
        EnterCriticalSection(&section);
        EnterCriticalSection(&section);
        guarded = guarded + 1;
        LeaveCriticalSection(&section);
        LeaveCriticalSection(&section);
    }
    return 0;
}

static DWORD WINAPI ponger(LPVOID p) {
    int i;
    (void)p;
    for (i = 0; i < 200; i++) {
        WaitForSingleObject(ping, INFINITE);
        rounds_seen++;
        SetEvent(pong);
    }
    return 0;
}

static DWORD WINAPI consumer(LPVOID p) {
    (void)p;
    for (;;) {
        if (WaitForSingleObject(items_available, 2000) != WAIT_OBJECT_0) return 1;
        if (InterlockedDecrement(&queue_total) < 0) {
            InterlockedIncrement(&queue_total);
            return 0;
        }
        InterlockedIncrement(&consumed);
    }
}

static DWORD WINAPI thread_locals(LPVOID p) {
    int mine = (int)(size_t)p;
    DWORD id = GetCurrentThreadId();
    int ok = tls_value == 7;
    tls_value = 100 + mine;
    TlsSetValue(tls_slot, (LPVOID)(size_t)(200 + mine));
    SetLastError(300 + mine);
    errno = 400 + mine;
    Sleep(20);
    ok = ok && GetLastError() == (DWORD)(300 + mine) && tls_value == 100 + mine && (size_t)TlsGetValue(tls_slot) == (size_t)(200 + mine) && errno == 400 + mine && GetCurrentThreadId() == id;
    return ok ? 0 : 1;
}

static DWORD WINAPI producer(LPVOID p) {
    int n;
    (void)p;
    for (n = 1; n <= 300; n++) {
        AcquireSRWLockExclusive(&queue_lock);
        while (queue_count == 16) SleepConditionVariableSRW(&queue_ready, &queue_lock, INFINITE, 0);
        queue_items[queue_count++] = n;
        ReleaseSRWLockExclusive(&queue_lock);
        WakeAllConditionVariable(&queue_ready);
    }
    AcquireSRWLockExclusive(&queue_lock);
    queue_closed++;
    ReleaseSRWLockExclusive(&queue_lock);
    WakeAllConditionVariable(&queue_ready);
    return 0;
}

static DWORD WINAPI queue_taker(LPVOID p) {
    (void)p;
    for (;;) {
        AcquireSRWLockExclusive(&queue_lock);
        while (queue_count == 0 && queue_closed < 2) SleepConditionVariableSRW(&queue_ready, &queue_lock, INFINITE, 0);
        if (queue_count == 0) {
            ReleaseSRWLockExclusive(&queue_lock);
            return 0;
        }
        queue_sum += queue_items[--queue_count];
        ReleaseSRWLockExclusive(&queue_lock);
        WakeAllConditionVariable(&queue_ready);
    }
}

static DWORD WINAPI mark_started(LPVOID p) {
    (void)p;
    ran_before_resume = 1;
    started = 1;
    return 9;
}

static volatile LONG pool_count, pool_now, pool_most, pool_result;
static HANDLE pool_event;

static VOID CALLBACK pool_work(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_WORK work) {
    LONG now = InterlockedIncrement(&pool_now), most;
    (void)instance;
    (void)work;
    while (now > (most = pool_most) && InterlockedCompareExchange(&pool_most, now, most) != most) {}
    Sleep((DWORD)(size_t)context);
    InterlockedDecrement(&pool_now);
    InterlockedIncrement(&pool_count);
}

static volatile LONG gate_open, gated_done;

static VOID CALLBACK pool_gated(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_WORK work) {
    (void)instance;
    (void)context;
    (void)work;
    while (!gate_open) Sleep(5);
    Sleep(50);
    InterlockedIncrement(&gated_done);
}

static DWORD WINAPI gate_opener(LPVOID p) {
    Sleep((DWORD)(size_t)p);
    gate_open = 1;
    return 0;
}

static VOID CALLBACK pool_meet(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_WORK work) {
    (void)work;
    (void)context;
    if (InterlockedIncrement(&pool_count) == 3) SetEventWhenCallbackReturns(instance, pool_event);
    else WaitForSingleObject(pool_event, 10000);
}

static VOID CALLBACK pool_tick(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_TIMER timer) {
    (void)instance;
    (void)timer;
    if (InterlockedIncrement((volatile LONG *)context) == 3) SetEvent(pool_event);
}

static VOID CALLBACK pool_waited(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_WAIT wait, TP_WAIT_RESULT result) {
    (void)instance;
    (void)context;
    (void)wait;
    pool_result = (LONG)result + 1000;
    SetEvent(pool_event);
}

static VOID CALLBACK pool_free(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_WORK work) {
    (void)work;
    FreeLibraryWhenCallbackReturns(instance, (HMODULE)context);
}

static void set_after(LARGE_INTEGER *t, LONG ms) { t->QuadPart = -10000LL * ms; }

static void pool_checks(void) {
    PTP_WORK work, gated;
    HANDLE opener;
    PTP_TIMER timer;
    PTP_WAIT wait;
    LARGE_INTEGER when;
    HANDLE signal = CreateEventA(NULL, FALSE, FALSE, NULL);
    HMODULE dll;
    ULONGLONG start;
    TP_CALLBACK_ENVIRON environment;
    int i;
    pool_event = CreateEventA(NULL, TRUE, FALSE, NULL);

    work = CreateThreadpoolWork(pool_work, (PVOID)20, NULL);
    check(work != NULL, "a pool work item is created");
    for (i = 0; i < 24; i++) SubmitThreadpoolWork(work);
    WaitForThreadpoolWorkCallbacks(work, FALSE);
    check(pool_count == 24 && pool_now == 0 && pool_most > 1, "24 submissions run once each, several at a time, and can be waited for");
    pool_count = 0;
    gated = CreateThreadpoolWork(pool_gated, NULL, NULL);
    for (i = 0; i < 200; i++) SubmitThreadpoolWork(gated);
    opener = CreateThread(NULL, 0, gate_opener, (LPVOID)100, 0, NULL);
    WaitForThreadpoolWorkCallbacks(gated, TRUE);
    i = gated_done;
    Sleep(60);
    if (i >= 200 || gated_done != i) printf("cancel: %d ran, then %ld\n", i, gated_done);
    check(i < 200 && gated_done == i, "cancelling drops what has not started and waits for what has");
    WaitForSingleObject(opener, INFINITE);
    CloseHandle(opener);
    CloseThreadpoolWork(gated);
    CloseThreadpoolWork(work);

    pool_count = 0;
    work = CreateThreadpoolWork(pool_meet, NULL, NULL);
    for (i = 0; i < 3; i++) SubmitThreadpoolWork(work);
    WaitForThreadpoolWorkCallbacks(work, FALSE);
    check(pool_count == 3 && WaitForSingleObject(pool_event, 0) == WAIT_OBJECT_0, "callbacks that wait for one another all get a thread, and an event is set after the last returns");
    CloseThreadpoolWork(work);
    ResetEvent(pool_event);

    pool_count = 0;
    timer = CreateThreadpoolTimer(pool_tick, (PVOID)&pool_count, NULL);
    set_after(&when, 30);
    start = GetTickCount64();
    SetThreadpoolTimer(timer, (PFILETIME)&when, 0, 0);
    Sleep(120);
    check(pool_count == 1, "a timer without a period fires once");
    set_after(&when, 10);
    SetThreadpoolTimer(timer, (PFILETIME)&when, 20, 0);
    check(WaitForSingleObject(pool_event, 5000) == WAIT_OBJECT_0 && GetTickCount64() - start >= 140, "a periodic timer goes on firing");
    SetThreadpoolTimer(timer, NULL, 0, 0);
    WaitForThreadpoolTimerCallbacks(timer, TRUE);
    i = pool_count;
    Sleep(80);
    check(pool_count == i, "a stopped timer is silent");
    ResetEvent(pool_event);

    pool_count = 0;
    work = CreateThreadpoolWork(pool_work, (PVOID)1500, NULL);
    SubmitThreadpoolWork(work);
    set_after(&when, 20);
    SetThreadpoolTimer(timer, (PFILETIME)&when, 20, 0);
    check(WaitForSingleObject(pool_event, 1200) == WAIT_OBJECT_0, "a timer fires while another callback is still busy");
    CloseThreadpoolTimer(timer);
    WaitForThreadpoolWorkCallbacks(work, FALSE);
    CloseThreadpoolWork(work);
    ResetEvent(pool_event);

    wait = CreateThreadpoolWait(pool_waited, NULL, NULL);
    SetThreadpoolWait(wait, signal, NULL);
    Sleep(50);
    check(pool_result == 0, "a wait callback does not run before its object is signalled");
    SetEvent(signal);
    check(WaitForSingleObject(pool_event, 5000) == WAIT_OBJECT_0 && pool_result == 1000 + (LONG)WAIT_OBJECT_0 && WaitForSingleObject(signal, 0) == WAIT_TIMEOUT, "it runs when it is, and uses up the signal");
    ResetEvent(pool_event);
    set_after(&when, 30);
    SetThreadpoolWait(wait, signal, (PFILETIME)&when);
    check(WaitForSingleObject(pool_event, 5000) == WAIT_OBJECT_0 && pool_result == 1000 + (LONG)WAIT_TIMEOUT, "and with WAIT_TIMEOUT when the time is up");
    SetThreadpoolWait(wait, signal, NULL);
    SetThreadpoolWait(wait, NULL, NULL);
    ResetEvent(pool_event);
    SetEvent(signal);
    check(WaitForSingleObject(pool_event, 60) == WAIT_TIMEOUT, "a cancelled wait does not run");
    CloseThreadpoolWait(wait);

    dll = LoadLibraryA("dllmath.dll");
    work = CreateThreadpoolWork(pool_free, dll, NULL);
    SubmitThreadpoolWork(work);
    WaitForThreadpoolWorkCallbacks(work, FALSE);
    CloseThreadpoolWork(work);
    for (i = 0; i < 100 && GetModuleHandleA("dllmath.dll"); i++) Sleep(10);
    check(dll != NULL && GetModuleHandleA("dllmath.dll") == NULL, "a library is freed after the callback that asked for it");

    InitializeThreadpoolEnvironment(&environment);
    SetThreadpoolCallbackPool(&environment, (PTP_POOL)1);
    SetLastError(0);
    check(CreateThreadpoolWork(pool_work, NULL, &environment) == NULL && GetLastError() == ERROR_NOT_SUPPORTED, "a private pool is refused, not ignored");
    CloseHandle(signal);
    CloseHandle(pool_event);
}

static DWORD WINAPI wait_gate(LPVOID p) {
    (void)p;
    WaitForSingleObject(gate, INFINITE);
    return 0;
}

static DWORD WINAPI exits_early(LPVOID p) {
    (void)p;
    ExitThread(33);
    return 1;
}

static unsigned __stdcall via_crt(void *p) {
    if ((size_t)p == 1) _endthreadex(44);
    return 45;
}

static void __cdecl legacy_thread(void *p) { InterlockedExchange((volatile long *)p, 77); }

int main(void) {
    HANDLE h, many[3], held[MOST];
    DWORD code, id, main_id = GetCurrentThreadId();
    int i;
    unsigned crt_id;

    tls_slot = TlsAlloc();
    InitializeCriticalSection(&section);
    ping = CreateEventA(NULL, FALSE, FALSE, NULL);
    pong = CreateEventA(NULL, FALSE, FALSE, NULL);
    items_available = CreateSemaphoreA(NULL, 0, 1000, NULL);
    gate = CreateEventA(NULL, TRUE, FALSE, NULL);

    h = CreateThread(NULL, 0, return_code, (LPVOID)37, 0, &id);
    check(h != NULL && id != 0 && id != main_id, "CreateThread returns a handle and a distinct thread id");
    check(WaitForSingleObject(h, 5000) == WAIT_OBJECT_0 && GetExitCodeThread(h, &code) && code == 42, "a thread's return value is its exit code");
    check(GetThreadId(h) == id && CloseHandle(h), "GetThreadId names it and the handle closes");

    h = CreateThread(NULL, 0, count_guarded, NULL, 0, NULL);
    many[0] = h;
    many[1] = CreateThread(NULL, 0, count_guarded, NULL, 0, NULL);
    many[2] = CreateThread(NULL, 0, count_guarded, NULL, 0, NULL);
    check(WaitForMultipleObjects(3, many, TRUE, 10000) == WAIT_OBJECT_0 && guarded == 15000, "three threads under a critical section lose no update");
    for (i = 0; i < 3; i++) CloseHandle(many[i]);

    h = CreateThread(NULL, 0, ponger, NULL, 0, NULL);
    for (i = 0; i < 200; i++) {
        SetEvent(ping);
        if (WaitForSingleObject(pong, 5000) != WAIT_OBJECT_0) break;
    }
    check(i == 200 && rounds_seen == 200 && WaitForSingleObject(h, 5000) == WAIT_OBJECT_0, "two threads hand control back and forth through events 200 times");
    CloseHandle(h);

    queue_total = 60;
    many[0] = CreateThread(NULL, 0, consumer, NULL, 0, NULL);
    many[1] = CreateThread(NULL, 0, consumer, NULL, 0, NULL);
    many[2] = CreateThread(NULL, 0, consumer, NULL, 0, NULL);
    ReleaseSemaphore(items_available, 20, NULL);
    ReleaseSemaphore(items_available, 40, NULL);
    ReleaseSemaphore(items_available, 3, NULL);
    check(WaitForMultipleObjects(3, many, TRUE, 10000) == WAIT_OBJECT_0 && consumed == 60, "three semaphore consumers take exactly the units released");
    for (i = 0; i < 3; i++) CloseHandle(many[i]);

    for (i = 0; i < 3; i++) many[i] = CreateThread(NULL, 0, thread_locals, (LPVOID)(size_t)i, 0, NULL);
    check(WaitForMultipleObjects(3, many, TRUE, 10000) == WAIT_OBJECT_0, "the threads finished");
    for (i = 0; i < 3; i++) {
        GetExitCodeThread(many[i], &code);
        check(code == 0, "thread-local variable, TLS slot, last error and errno are separate per thread and start fresh");
        CloseHandle(many[i]);
    }
    check(tls_value == 7 && TlsGetValue(tls_slot) == NULL, "the main thread's own values are untouched");

    many[0] = CreateThread(NULL, 0, producer, NULL, 0, NULL);
    many[1] = CreateThread(NULL, 0, producer, NULL, 0, NULL);
    many[2] = CreateThread(NULL, 0, queue_taker, NULL, 0, NULL);
    held[0] = CreateThread(NULL, 0, queue_taker, NULL, 0, NULL);
    check(WaitForSingleObject(many[0], 10000) == WAIT_OBJECT_0 && WaitForSingleObject(many[1], 10000) == WAIT_OBJECT_0 && WaitForSingleObject(many[2], 10000) == WAIT_OBJECT_0 && WaitForSingleObject(held[0], 10000) == WAIT_OBJECT_0 && queue_sum == 2LL * 300 * 301 / 2,
          "SRW locks and condition variables move 600 items from two producers to two takers");
    for (i = 0; i < 3; i++) CloseHandle(many[i]);
    CloseHandle(held[0]);

    h = CreateThread(NULL, 0, mark_started, NULL, CREATE_SUSPENDED, NULL);
    Sleep(60);
    check(h != NULL && !ran_before_resume && GetExitCodeThread(h, &code) && code == STILL_ACTIVE, "a suspended thread does not run");
    check(ResumeThread(h) == 1 && WaitForSingleObject(h, 5000) == WAIT_OBJECT_0 && ran_before_resume && GetExitCodeThread(h, &code) && code == 9, "ResumeThread starts it");
    CloseHandle(h);

    h = CreateThread(NULL, 0, exits_early, NULL, 0, NULL);
    check(WaitForSingleObject(h, 5000) == WAIT_OBJECT_0 && GetExitCodeThread(h, &code) && code == 33, "ExitThread ends a thread with its code");
    CloseHandle(h);

    h = (HANDLE)_beginthreadex(NULL, 0, via_crt, (void *)1, 0, &crt_id);
    check(h != NULL && crt_id != 0 && WaitForSingleObject(h, 5000) == WAIT_OBJECT_0 && GetExitCodeThread(h, &code) && code == 44, "_endthreadex ends a thread with its code");
    CloseHandle(h);
    h = (HANDLE)_beginthreadex(NULL, 0, via_crt, (void *)0, 0, NULL);
    check(h != NULL && WaitForSingleObject(h, 5000) == WAIT_OBJECT_0 && GetExitCodeThread(h, &code) && code == 45, "_beginthreadex passes the return value on");
    CloseHandle(h);
    {
        volatile long flag = 0;
        uintptr_t legacy = _beginthread(legacy_thread, 0, (void *)&flag);
        check(legacy != (uintptr_t)-1, "_beginthread starts a thread");
        for (i = 0; i < 200 && flag == 0; i++) Sleep(10);
        check(flag == 77, "and it runs");
    }

    for (i = 0; i < 40; i++) {
        h = CreateThread(NULL, 0, return_code, (LPVOID)(size_t)i, 0, NULL);
        if (h == NULL) break;
        if (WaitForSingleObject(h, 5000) != WAIT_OBJECT_0 || !GetExitCodeThread(h, &code) || code != (DWORD)(i + 5)) break;
        CloseHandle(h);
    }
    check(i == 40, "forty threads one after another run, each in the place the last one left");

    for (i = 0; i < MOST; i++) held[i] = CreateThread(NULL, 0, wait_gate, NULL, 0, NULL);
    for (i = 0; i < MOST; i++) {
        if (held[i] == NULL) break;
    }
    check(i == MOST, "31 threads can wait at once next to the main thread");
    h = CreateThread(NULL, 0, return_code, NULL, 0, NULL);
    check(h == NULL && GetLastError() == ERROR_NOT_ENOUGH_MEMORY, "one more is refused with ERROR_NOT_ENOUGH_MEMORY");
    SetEvent(gate);
    check(WaitForMultipleObjects(MOST, held, TRUE, 10000) == WAIT_OBJECT_0, "releasing the gate lets all 31 finish");
    for (i = 0; i < MOST; i++) CloseHandle(held[i]);
    h = CreateThread(NULL, 0, return_code, (LPVOID)1, 0, NULL);
    check(h != NULL && WaitForSingleObject(h, 5000) == WAIT_OBJECT_0, "a finished thread's place can be used again");
    CloseHandle(h);

    {
        HMODULE dll = LoadLibraryA("thrdll.dll");
        int (*attaches)(void) = dll ? (int (*)(void))GetProcAddress(dll, "thread_attaches") : NULL;
        int (*detaches)(void) = dll ? (int (*)(void))GetProcAddress(dll, "thread_detaches") : NULL;
        DWORD (WINAPI *local)(LPVOID) = dll ? (DWORD (WINAPI *)(LPVOID))GetProcAddress(dll, "dll_local") : NULL;
        check(dll != NULL && attaches && detaches && local, "a DLL with thread notifications and a thread-local variable loads");
        if (attaches && detaches && local) {
            int before = attaches();
            check(local((LPVOID)5) == 105 && local((LPVOID)1) == 106, "its thread-local variable starts at 100 for the main thread");
            h = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)local, (LPVOID)7, 0, NULL);
            WaitForSingleObject(h, 5000);
            GetExitCodeThread(h, &code);
            check(code == 107, "and starts again at 100 in a new thread");
            CloseHandle(h);
            check(attaches() == before + 1, "DLL_THREAD_ATTACH reached the DLL once for the new thread");
            for (i = 0; i < 100 && detaches() < 1; i++) Sleep(10);
            check(detaches() == 1, "DLL_THREAD_DETACH reached it when the thread ended");
            check(local((LPVOID)1) == 107, "the main thread's copy was not disturbed");
        }
    }

    pool_checks();

    printf("threads done failures=%d\n", failures);
    return failures ? 1 : 0;
}
C

cat > "$OUT/thrdll.c" <<'C'
#include <windows.h>

static volatile long attached;
static volatile long detached;
static __thread int local_value = 100;

__declspec(dllexport) int thread_attaches(void) { return (int)attached; }
__declspec(dllexport) int thread_detaches(void) { return (int)detached; }
__declspec(dllexport) DWORD WINAPI dll_local(LPVOID add) {
    local_value += (int)(size_t)add;
    return (DWORD)local_value;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID reserved) {
    (void)h;
    (void)reserved;
    if (reason == DLL_THREAD_ATTACH) InterlockedIncrement(&attached);
    if (reason == DLL_THREAD_DETACH) InterlockedIncrement(&detached);
    return TRUE;
}
C

cat > "$OUT/gnucxx.cpp" <<'C'
#include <windows.h>
#include <setjmp.h>
#include <signal.h>
#include <stdexcept>
#include <stdio.h>
#include <string>
#include <typeinfo>
#include <vector>

static int failures;
static int alive;

static void check(bool ok, const char *what) {
    if (!ok) {
        failures++;
        printf("FAIL %s\n", what);
    }
}

struct Thing {
    int v;
    Thing(int x) : v(x) { alive++; }
    Thing(const Thing &t) : v(t.v) { alive++; }
    ~Thing() { alive--; }
};

__attribute__((noinline)) static void toss(int which) {
    Thing t(which);
    if (which == 1) throw 7;
    if (which == 2) throw std::runtime_error("run");
    if (which == 3) throw Thing(33);
    if (which == 4) std::vector<int>().at(3);
    if (which == 5) dynamic_cast<std::string &>(*(std::exception *)0);
}

__attribute__((noinline)) static int catching(int which) {
    try {
        Thing t(0);
        toss(which);
    } catch (int v) {
        return v;
    } catch (std::out_of_range &) {
        return 40;
    } catch (std::exception &e) {
        return e.what()[0];
    } catch (Thing &t) {
        try {
            throw;
        } catch (Thing &u) {
            return u.v + (&t == &u);
        }
    }
    return 0;
}

static jmp_buf jump;
__attribute__((noinline)) static void leap(int v) { longjmp(jump, v); }

static void cdecl_throw(void) { throw 55; }

typedef void (__cdecl *step)(void);
extern "C" __declspec(dllimport) void __cdecl _initterm(step *, step *);

static LONG CALLBACK fix(EXCEPTION_POINTERS *p) {
    if (p->ExceptionRecord->ExceptionCode != EXCEPTION_ILLEGAL_INSTRUCTION) return EXCEPTION_CONTINUE_SEARCH;
#ifdef __i386__
    p->ContextRecord->Eip += 2;
    p->ContextRecord->Eax = 99;
#else
    p->ContextRecord->Rip += 2;
    p->ContextRecord->Rax = 99;
#endif
    return EXCEPTION_CONTINUE_EXECUTION;
}

static DWORD WINAPI worker(LPVOID) {
    int sum = 0;
    for (int i = 0; i < 200; i++) sum += catching(1 + i % 4);
    return (DWORD)sum;
}

static LONG WINAPI last(EXCEPTION_POINTERS *p) {
    printf("gnucxx filter %08lx\n", p->ExceptionRecord->ExceptionCode);
    fflush(stdout);
    return EXCEPTION_EXECUTE_HANDLER;
}

int main() {
    check(catching(0) == 0 && catching(1) == 7 && catching(2) == 'r' && catching(3) == 34 && catching(4) == 40 && alive == 0, "GNU C++ exceptions of five kinds");
    volatile int turns = 0;
    int v = setjmp(jump);
    turns++;
    if (v == 0) leap(3);
    check(v == 3 && turns == 2, "setjmp and longjmp");
#ifndef __i386__
    int got = 0;
    step list[] = { cdecl_throw };
    try {
        _initterm(list, list + 1);
    } catch (int x) {
        got = x;
    }
    check(got == 55, "an exception through a C runtime callback");
#endif
    PVOID h = AddVectoredExceptionHandler(1, fix);
    size_t r = 1;
    __asm__ volatile("ud2" : "+a"(r));
    check(r == 99 && RemoveVectoredExceptionHandler(h), "a vectored handler steps over an instruction");
    HANDLE t[3];
    for (int i = 0; i < 3; i++) t[i] = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    for (int i = 0; i < 3; i++) {
        DWORD code = 0;
        WaitForSingleObject(t[i], 60000);
        GetExitCodeThread(t[i], &code);
        check(code == 50 * (7 + 'r' + 34 + 40), "a thread catches two hundred exceptions");
        CloseHandle(t[i]);
    }
    printf("gnucxx done failures=%d\n", failures);
    fflush(stdout);
    if (failures) return 1;
    SetUnhandledExceptionFilter(last);
    *(volatile int *)0x70 = 1;
    return 2;
}
C

cat > "$OUT/dlldata.c" <<'C'
#include <windows.h>
int shared_table[16] = { 5, 6, 7, 8 };
int shared_count = 4;
__declspec(dllexport) int data_sum(void) {
    int i, sum = 0;
    for (i = 0; i < shared_count; i++) sum += shared_table[i];
    return sum;
}
BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved) {
    (void)self;
    (void)reason;
    (void)reserved;
    return TRUE;
}
C

cat > "$OUT/dlldata.def" <<'D'
LIBRARY dlldata.dll
EXPORTS
    shared_table DATA
    shared_count DATA
    data_sum
D

cat > "$OUT/dlllate.c" <<'C'
#include <windows.h>
int late_twice(int v) { return v * 2; }
int late_next(int v) { return v + 1; }
BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved) {
    (void)self;
    (void)reason;
    (void)reserved;
    return TRUE;
}
C

cat > "$OUT/dlllate.def" <<'D'
LIBRARY dlllate.dll
EXPORTS
    late_twice
    late_next
D

cat > "$OUT/memory.c" <<'C'
#include <stdio.h>
#include <string.h>
#include <windows.h>

extern int shared_table[16];
extern int shared_count;
int data_sum(void);
int late_twice(int v);
int late_next(int v);

static int failures;
static int *const table_third = &shared_table[2];

__attribute__((section(".s00"), used)) volatile int part00 = 1000;
__attribute__((section(".s01"), used)) const volatile int part01 = 1001;
__attribute__((section(".s02"), used)) volatile int part02 = 1002;
__attribute__((section(".s03"), used)) const volatile int part03 = 1003;
__attribute__((section(".s04"), used)) volatile int part04 = 1004;
__attribute__((section(".s05"), used)) const volatile int part05 = 1005;
__attribute__((section(".s06"), used)) volatile int part06 = 1006;
__attribute__((section(".s07"), used)) const volatile int part07 = 1007;
__attribute__((section(".s08"), used)) volatile int part08 = 1008;
__attribute__((section(".s09"), used)) const volatile int part09 = 1009;
__attribute__((section(".s10"), used)) volatile int part10 = 1010;
__attribute__((section(".s11"), used)) const volatile int part11 = 1011;
__attribute__((section(".s12"), used)) volatile int part12 = 1012;
__attribute__((section(".s13"), used)) const volatile int part13 = 1013;
__attribute__((section(".s14"), used)) volatile int part14 = 1014;
__attribute__((section(".s15"), used)) const volatile int part15 = 1015;
__attribute__((section(".s16"), used)) volatile int part16 = 1016;
__attribute__((section(".s17"), used)) const volatile int part17 = 1017;
__attribute__((section(".s18"), used)) volatile int part18 = 1018;
__attribute__((section(".s19"), used)) const volatile int part19 = 1019;
__attribute__((section(".s20"), used)) volatile int part20 = 1020;
__attribute__((section(".s21"), used)) const volatile int part21 = 1021;
__attribute__((section(".s22"), used)) volatile int part22 = 1022;
__attribute__((section(".s23"), used)) const volatile int part23 = 1023;
__attribute__((section(".s24"), used)) volatile int part24 = 1024;
__attribute__((section(".s25"), used)) const volatile int part25 = 1025;
__attribute__((section(".s26"), used)) volatile int part26 = 1026;
__attribute__((section(".s27"), used)) const volatile int part27 = 1027;
__attribute__((section(".s28"), used)) volatile int part28 = 1028;
__attribute__((section(".s29"), used)) const volatile int part29 = 1029;
__attribute__((section(".s30"), used)) volatile int part30 = 1030;
__attribute__((section(".s31"), used)) const volatile int part31 = 1031;
__attribute__((section(".s32"), used)) volatile int part32 = 1032;
__attribute__((section(".s33"), used)) const volatile int part33 = 1033;
__attribute__((section(".s34"), used)) volatile int part34 = 1034;
__attribute__((section(".s35"), used)) const volatile int part35 = 1035;
__attribute__((section(".s36"), used)) volatile int part36 = 1036;
__attribute__((section(".s37"), used)) const volatile int part37 = 1037;
__attribute__((section(".s38"), used)) volatile int part38 = 1038;
__attribute__((section(".s39"), used)) const volatile int part39 = 1039;
__attribute__((section(".s40"), used)) volatile int part40 = 1040;
__attribute__((section(".s41"), used)) const volatile int part41 = 1041;
__attribute__((section(".s42"), used)) volatile int part42 = 1042;
__attribute__((section(".s43"), used)) const volatile int part43 = 1043;
__attribute__((section(".s44"), used)) volatile int part44 = 1044;
__attribute__((section(".s45"), used)) const volatile int part45 = 1045;
__attribute__((section(".s46"), used)) volatile int part46 = 1046;
__attribute__((section(".s47"), used)) const volatile int part47 = 1047;

static const volatile int *const parts[48] = { &part00, &part01, &part02, &part03, &part04, &part05, &part06, &part07, &part08, &part09, &part10, &part11, &part12, &part13, &part14, &part15, &part16, &part17, &part18, &part19, &part20, &part21, &part22, &part23, &part24, &part25, &part26, &part27, &part28, &part29, &part30, &part31, &part32, &part33, &part34, &part35, &part36, &part37, &part38, &part39, &part40, &part41, &part42, &part43, &part44, &part45, &part46, &part47 };

static void check(int ok, const char *what) {
    if (!ok) {
        failures++;
        printf("FAIL %s (error %lu)\n", what, (unsigned long)GetLastError());
    }
}

static BYTE *lazy;
static SIZE_T lazy_bytes;
static volatile LONG lazy_faults, guard_faults;
static BYTE *recover_at;

static LONG CALLBACK on_fault(EXCEPTION_POINTERS *p) {
    EXCEPTION_RECORD *r = p->ExceptionRecord;
    if (r->ExceptionCode == EXCEPTION_GUARD_PAGE) {
        InterlockedIncrement(&guard_faults);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters == 2) {
        BYTE *at = (BYTE *)r->ExceptionInformation[1];
        if (lazy && at >= lazy && at < lazy + lazy_bytes) {
            InterlockedIncrement(&lazy_faults);
            return VirtualAlloc((void *)((ULONG_PTR)at & ~(ULONG_PTR)4095), 4096, MEM_COMMIT, PAGE_READWRITE) ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
        }
        if (recover_at) {
#ifdef __i386__
            p->ContextRecord->Eip = (DWORD)recover_at;
#else
            p->ContextRecord->Rip = (DWORD64)recover_at;
#endif
            recover_at = NULL;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void reservations(void) {
    MEMORY_BASIC_INFORMATION q;
    SIZE_T i;
    int zero = 1, kept = 1;
    const SIZE_T large = sizeof(void *) == 8 ? (SIZE_T)8 << (sizeof(void *) * 4 - 2) : (SIZE_T)512 << 20;
    BYTE *p = VirtualAlloc(NULL, large, MEM_RESERVE, PAGE_READWRITE);
    check(p != NULL && ((ULONG_PTR)p & 0xFFFF) == 0, sizeof(void *) == 4 ? "512 MiB of addresses are reserved on a 64 KiB boundary" : "8 GiB of addresses are reserved on a 64 KiB boundary");
    check(VirtualQuery(p + 12345, &q, sizeof q) == sizeof q && q.State == MEM_RESERVE && q.AllocationBase == p && q.RegionSize >= large - 16384 && q.Type == MEM_PRIVATE, "and reported as reserved");
    check(VirtualAlloc(p + 0x5000, 0x3000, MEM_COMMIT, PAGE_READWRITE) == p + 0x5000, "part of it is committed");
    for (i = 0; i < 0x3000; i++) zero = zero && p[0x5000 + i] == 0;
    memset(p + 0x5000, 0x5A, 0x3000);
    check(zero, "new memory is zero");
    check(VirtualAlloc(p + 0x4000, 0x5000, MEM_COMMIT, PAGE_READWRITE) == p + 0x4000, "committing around it again succeeds");
    for (i = 0; i < 0x3000; i++) kept = kept && p[0x5000 + i] == 0x5A;
    check(kept && p[0x4000] == 0 && p[0x8FFF] == 0, "and keeps what was written");
    check(VirtualFree(p + 0x6000, 0x1000, MEM_DECOMMIT) && VirtualQuery(p + 0x5000, &q, sizeof q) && q.State == MEM_COMMIT && q.RegionSize == 0x1000, "one page is decommitted");
    check(VirtualAlloc(p + 0x6000, 0x1000, MEM_COMMIT, PAGE_READWRITE) && p[0x6000] == 0 && p[0x5FFF] == 0x5A && p[0x7000] == 0x5A, "it comes back as zeroes and its neighbours are untouched");
    check(VirtualFree(p, 0, MEM_RELEASE) && VirtualQuery(p, &q, sizeof q) && q.State == MEM_FREE, "released addresses are free");
    check(!VirtualFree(p, 0, MEM_RELEASE) && GetLastError() == ERROR_INVALID_ADDRESS, "and cannot be released twice");
    check(VirtualQuery(&i, &q, sizeof q) && q.State == MEM_COMMIT && q.Protect == PAGE_READWRITE && q.Type == MEM_PRIVATE, "the stack is known memory");
    check(VirtualQuery((void *)&reservations, &q, sizeof q) && q.Type == MEM_IMAGE && q.Protect == PAGE_EXECUTE_READ && q.AllocationBase == (void *)GetModuleHandleA(NULL), "so is the program's code");
    check(VirtualQuery((void *)GetModuleHandleA("dlldata.dll"), &q, sizeof q) && q.Type == MEM_IMAGE && q.AllocationBase == (void *)GetModuleHandleA("dlldata.dll"), "and a DLL's");
    for (i = 0; i < 200; i++) {
        BYTE *r = VirtualAlloc(NULL, 0x20000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (!r) break;
        r[0] = r[0x1FFFF] = 1;
        if (!VirtualFree(r, 0, MEM_RELEASE)) break;
    }
    check(i == 200, "200 allocations in turn do not run out of anything");
}

static void on_demand(void) {
    SIZE_T i;
    int ok = 1;
    BYTE *g;
    lazy_bytes = 1 << 20;
    lazy = VirtualAlloc(NULL, lazy_bytes, MEM_RESERVE, PAGE_READWRITE);
    for (i = 0; i < lazy_bytes; i += 4096) lazy[i + 7] = (BYTE)(i >> 12);
    for (i = 0; i < lazy_bytes; i += 4096) ok = ok && lazy[i + 7] == (BYTE)(i >> 12);
    check(ok && lazy_faults == 256, "256 pages are committed from an exception handler as they are touched");
    VirtualFree(lazy, 0, MEM_RELEASE);
    lazy = NULL;
    g = VirtualAlloc(NULL, 0x3000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE | PAGE_GUARD);
    g[0x1000] = 3;
    g[0x1001] = 4;
    check(guard_faults == 1 && g[0x1000] == 3 && g[0x1001] == 4, "a guard page raises once and then works");
    g[0] = 1;
    check(guard_faults == 2, "the next page has its own guard");
    VirtualFree(g, 0, MEM_RELEASE);
}

typedef int (*made_code)(void);

static void put_code(BYTE *at, int value) {
    at[0] = 0xB8;
    memcpy(at + 1, &value, 4);
    at[5] = 0xC3;
}

static volatile LONG code_errors;

static DWORD WINAPI code_thread(LPVOID raw) {
    BYTE *at = raw;
    int i;
    for (i = 0; i < 300; i++) {
        put_code(at, i * 3);
        if (((made_code)at)() != i * 3) InterlockedIncrement(&code_errors);
    }
    return 0;
}

static void code(void) {
    BYTE *p = VirtualAlloc(NULL, 0x4000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    MEMORY_BASIC_INFORMATION q;
    HANDLE t[4];
    DWORD old = 0, got = 0;
    HANDLE f;
    BYTE self[] = { 0xC6, 0x05, 0xF9, 0xFF, 0xFF, 0xFF, 0x90, 0xC3 };
    int i, ok = 1;
    for (i = 0; i < 500; i++) {
        put_code(p + (i % 3) * 0x1000 + 64, i);
        ok = ok && ((made_code)(p + (i % 3) * 0x1000 + 64))() == i;
    }
    check(ok, "code written into executable memory runs, 500 times over");
    check(VirtualQuery(p, &q, sizeof q) && q.Protect == PAGE_EXECUTE_READWRITE && q.RegionSize == 0x4000, "the memory is one writable and executable region throughout");
    for (i = 0; i < 4; i++) t[i] = CreateThread(NULL, 0, code_thread, p + 0x2000 + i * 256, 0, NULL);
    WaitForMultipleObjects(4, t, TRUE, INFINITE);
    for (i = 0; i < 4; i++) CloseHandle(t[i]);
    check(code_errors == 0, "four threads write and run code in the same page");
    f = CreateFileA("memcode.bin", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    put_code(p, 77);
    WriteFile(f, p, 6, &got, NULL);
    put_code(p, 78);
    ok = ((made_code)p)() == 78;
    SetFilePointer(f, 0, NULL, FILE_BEGIN);
    check(ok && ReadFile(f, p, 6, &got, NULL) && got == 6 && ((made_code)p)() == 77, "a file is read straight into memory that was just running");
    CloseHandle(f);
    check(VirtualProtect(p, 0x1000, PAGE_EXECUTE_READ, &old) && old == PAGE_EXECUTE_READWRITE && ((made_code)p)() == 77, "and can be made read-only");
    memcpy(p + 0x3000, self, sizeof self);
    recover_at = p + 0x3007;
    ((void (*)(void))(p + 0x3000))();
    check(recover_at == NULL, "an instruction that overwrites its own page is reported as a fault, not repeated for ever");
    VirtualFree(p, 0, MEM_RELEASE);
}

static void views(void) {
    HANDLE f, m, m2;
    BYTE *v, *w, *c;
    DWORD n = 0;
    LARGE_INTEGER size;
    BYTE buffer[64];
    MEMORY_BASIC_INFORMATION q;
    f = CreateFileA("mapped.bin", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    check(CreateFileMappingA(f, NULL, PAGE_READWRITE, 0, 0, NULL) == NULL && GetLastError() == ERROR_FILE_INVALID, "an empty file cannot be mapped");
    WriteFile(f, "0123456789", 10, &n, NULL);
    m = CreateFileMappingA(f, NULL, PAGE_READWRITE, 0, 0x18000, "aphelion-map");
    check(m != NULL && GetFileSizeEx(f, &size) && size.QuadPart == 0x18000, "a larger mapping grows the file");
    v = MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    check(v && !memcmp(v, "0123456789\0", 11) && v[0x17FFF] == 0, "the view shows the file");
    m2 = OpenFileMappingA(FILE_MAP_READ, FALSE, "aphelion-map");
    w = MapViewOfFile(m2, FILE_MAP_READ, 0, 0x10000, 0x8000);
    c = MapViewOfFile(m2, FILE_MAP_COPY, 0, 0, 4096);
    v[0x10005] = 'w';
    v[3] = 'V';
    c[4] = 'C';
    check(w && w[5] == 'w', "two views of one mapping see each other's writes");
    check(c && c[3] == '3' && c[4] == 'C' && v[4] == '4', "a copy-on-write view does not");
    check(VirtualQuery(w, &q, sizeof q) && q.Type == MEM_MAPPED && q.Protect == PAGE_READONLY && q.RegionSize == 0x8000, "a view is mapped memory");
    check(!VirtualProtect(w, 4096, PAGE_READWRITE, &n), "a read-only view cannot be made writable");
    check(!MapViewOfFile(m, FILE_MAP_READ, 0, 4096, 0) && GetLastError() == ERROR_MAPPED_ALIGNMENT, "an offset off the 64 KiB grid is refused");
    check(!MapViewOfFile(m, FILE_MAP_READ, 0, 0x20000, 0) && GetLastError() == ERROR_ACCESS_DENIED, "so is one past the end");
    check(FlushViewOfFile(v, 4096), "a view is flushed");
    SetFilePointer(f, 0, NULL, FILE_BEGIN);
    check(ReadFile(f, buffer, 10, &n, NULL) && n == 10 && !memcmp(buffer, "012V456789", 10), "and the file has the change");
    CloseHandle(m);
    CloseHandle(m2);
    CloseHandle(f);
    v[0] = 'Z';
    check(UnmapViewOfFile(w) && UnmapViewOfFile(c) && UnmapViewOfFile(v) && !UnmapViewOfFile(v), "views outlive their handles and are unmapped once");
    f = CreateFileA("mapped.bin", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    check(ReadFile(f, buffer, 10, &n, NULL) && !memcmp(buffer, "Z12V456789", 10), "the last write reaches the file");
    check(CreateFileMappingA(f, NULL, PAGE_READWRITE, 0, 0, NULL) == NULL && GetLastError() == ERROR_ACCESS_DENIED, "a file opened for reading cannot be mapped for writing");
    CloseHandle(f);
    DeleteFileA("mapped.bin");
    f = CreateFileA("later.bin", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    WriteFile(f, "later", 5, &n, NULL);
    m = CreateFileMappingA(f, NULL, PAGE_READWRITE, 0, 0, NULL);
    m2 = CreateFileMappingA(f, NULL, PAGE_READWRITE, 0, 0, NULL);
    CloseHandle(f);
    v = MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 0);
    CloseHandle(m);
    check(v && !memcmp(v, "later", 5) && GetFileAttributesA("later.bin") != INVALID_FILE_ATTRIBUTES, "a mapping keeps a file open after its handle is closed");
    UnmapViewOfFile(v);
    check(GetFileAttributesA("later.bin") != INVALID_FILE_ATTRIBUTES, "a second mapping still holds it");
    CloseHandle(m2);
    check(GetFileAttributesA("later.bin") == INVALID_FILE_ATTRIBUTES, "and the last one to go deletes it, as asked when it was opened");
    m = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 100000, NULL);
    v = MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 0);
    w = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
    check(v && w && v != w, "memory without a file is mapped twice");
    v[99999] = 9;
    check(w[99999] == 9 && w[0] == 0, "both are the same memory");
    UnmapViewOfFile(v);
    UnmapViewOfFile(w);
    CloseHandle(m);
}

static void machine(void) {
    SYSTEM_INFO info;
    MEMORYSTATUSEX status;
    SYSTEMTIME now, back;
    FILETIME a, b, last;
    LARGE_INTEGER rate, before, after, end, first;
    ULARGE_INTEGER origin;
    LONGLONG early, late, least, most;
    int i, forward = 1, fine = 0, steady = 1;
    GetSystemInfo(&info);
    check(info.dwPageSize == 4096 && info.dwAllocationGranularity == 65536 && info.dwNumberOfProcessors >= 1 && info.wProcessorArchitecture == (sizeof(void *) == 8 ? PROCESSOR_ARCHITECTURE_AMD64 : PROCESSOR_ARCHITECTURE_INTEL), "the system information describes this machine");
    status.dwLength = sizeof status;
    check(GlobalMemoryStatusEx(&status) && status.ullTotalPhys >= 64u << 20 && status.ullAvailPhys <= status.ullTotalPhys, "the memory status is filled in");
    GetSystemTimePreciseAsFileTime(&last);
    for (i = 0; i < 20000; i++) {
        ULARGE_INTEGER x, y;
        GetSystemTimePreciseAsFileTime(&a);
        x.LowPart = a.dwLowDateTime, x.HighPart = a.dwHighDateTime;
        y.LowPart = last.dwLowDateTime, y.HighPart = last.dwHighDateTime;
        if (CompareFileTime(&a, &last) < 0) forward = 0;
        if (x.QuadPart - y.QuadPart > 0 && x.QuadPart - y.QuadPart < 9000) fine = 1;
        last = a;
    }
    check(forward && fine, "the precise clock moves forward in steps below a millisecond");
    QueryPerformanceFrequency(&rate);
    QueryPerformanceCounter(&end);
    end.QuadPart += rate.QuadPart * 45 / 1000;
    for (i = 0; i == 0 || after.QuadPart < end.QuadPart; i++) {
        ULARGE_INTEGER x;
        QueryPerformanceCounter(&before);
        GetSystemTimePreciseAsFileTime(&a);
        QueryPerformanceCounter(&after);
        x.LowPart = a.dwLowDateTime, x.HighPart = a.dwHighDateTime;
        if (i == 0) first = before, origin = x;
        early = (LONGLONG)(x.QuadPart - origin.QuadPart) - (after.QuadPart - first.QuadPart) * 10000000 / rate.QuadPart;
        late = (LONGLONG)(x.QuadPart - origin.QuadPart) - (before.QuadPart - first.QuadPart) * 10000000 / rate.QuadPart;
        if (i == 0) least = early, most = late;
        if (early > least) least = early;
        if (late < most) most = late;
        steady = steady && least <= most + 1000;
    }
    check(steady, "the precise clock keeps step with the performance counter");
    GetSystemTime(&now);
    check(SystemTimeToFileTime(&now, &a) && FileTimeToSystemTime(&a, &back) && !memcmp(&now, &back, sizeof now) && now.wYear >= 1970, "calendar time converts both ways");
    GetSystemTimeAsFileTime(&b);
    check(CompareFileTime(&last, &b) <= 0 || last.dwLowDateTime - b.dwLowDateTime < 1000000, "the two clocks agree");
}

static void loading(void) {
    int i, right = 1, other;
    for (i = 0; i < 48; i++) right = right && *parts[i] == 1000 + i;
    part00 = 5;
    part46 = 6;
    check(right && part00 == 5 && part46 == 6 && part47 == 1047, "48 sections, read-only and writable in turn, are all in place");
    check(shared_table[0] == 5 && *table_third == 7 && shared_count == 4 && data_sum() == 26, "data exported by a DLL is reached without an import declaration");
    shared_table[3] = 100;
    check(data_sum() == 118, "and is the DLL's own copy");
    check(GetModuleHandleA("dlllate.dll") == NULL, "a delay-loaded DLL is not loaded at the start");
    other = late_twice(21);
    check(other == 42 && GetModuleHandleA("dlllate.dll") != NULL && late_next(1) == 2 && late_twice(4) == 8, "its first call loads it");
}

int main(void) {
    AddVectoredExceptionHandler(1, on_fault);
    loading();
    reservations();
    on_demand();
    code();
    views();
    machine();
    printf("memory done failures=%d\n", failures);
    return failures ? 1 : 14;
}
C

cat > "$OUT/argv.c" <<'C'
#include <windows.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    char text[256];
    char module[MAX_PATH];
    printf("argc=%d\n", argc);
    for (int i = 0; i < argc; i++) printf("argv[%d]=<%s>\n", i, argv[i]);
    printf("cmdline=<%s>\n", GetCommandLineA());
    DWORD n = GetModuleFileNameA(NULL, module, sizeof(module));
    printf("module=<%s>\n", n ? module : "?");
    n = GetEnvironmentVariableA("GREETING", text, sizeof(text));
    printf("GREETING=<%s>\n", n ? text : "unset");
    n = GetEnvironmentVariableA("SHELL", text, sizeof(text));
    printf("SHELL=<%s>\n", n ? text : "unset");
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    unsigned total = 0;
    char data[2048];
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(in, data + total, (DWORD)(sizeof(data) - 1 - total), &got, NULL) || got == 0) break;
        total += got;
        if (total >= sizeof(data) - 1) break;
    }
    data[total] = 0;
    printf("stdin %u bytes\n", total);
    if (total) printf("%s", data);
    return argc;
}
C

$CC -O2 "$OUT/stdio.c" -o "$OUT/stdio.exe"
$CC -O1 -s -D__USE_MINGW_ANSI_STDIO=0 "$OUT/gaps.c" -o "$OUT/gaps.exe"
$CC -O1 -s -D__USE_MINGW_ANSI_STDIO=0 "$OUT/crt.c" -o "$OUT/crt.exe"
"${MINGW_CC:-x86_64-w64-mingw32-gcc}" -Wl,--no-insert-timestamp -D_UCRT -O1 -s "$OUT/ucrt.c" -o "$OUT/ucrt.exe" -lucrt
$CC -O1 -s -D__USE_MINGW_ANSI_STDIO=0 -shared "$OUT/dllmath.c" -o "$OUT/dllmath.dll"
$CC -O1 -s -D__USE_MINGW_ANSI_STDIO=0 -shared "$OUT/dllchain.c" "$OUT/dllchain.def" "$OUT/dllmath.dll" -o "$OUT/dllchain.dll"
$CC -O1 -s -D__USE_MINGW_ANSI_STDIO=0 -shared "$OUT/dllplug.c" -o "$OUT/dllplug.dll"
$CC -O1 -s -shared -nostdlib -Wl,-e,DllMain "$OUT/dllfail.c" -o "$OUT/dllfail.dll"
$CC -O1 -s -D__USE_MINGW_ANSI_STDIO=0 "$OUT/dyn.c" "$OUT/dllchain.dll" -o "$OUT/dyn.exe"
$CC -O1 -s -D__USE_MINGW_ANSI_STDIO=0 "$OUT/sysio.c" -o "$OUT/sysio.exe"
$CC -O1 -s -D__USE_MINGW_ANSI_STDIO=0 "$OUT/files.c" -o "$OUT/files.exe"
$CC -O1 -s -D__USE_MINGW_ANSI_STDIO=0 "$OUT/argv.c" -o "$OUT/argv.exe"
"${MINGW_CXX:-x86_64-w64-mingw32-g++}" -Wl,--no-insert-timestamp -O1 -s -D__USE_MINGW_ANSI_STDIO=0 -static "$OUT/gnucxx.cpp" -o "$OUT/gnucxx.exe"
$CC -O1 -s -D__USE_MINGW_ANSI_STDIO=0 -static-libgcc -shared $PLAIN "$OUT/thrdll.c" -o "$OUT/thrdll.dll"
$CC -O1 -s -D__USE_MINGW_ANSI_STDIO=0 "$OUT/threads.c" -o "$OUT/threads.exe"
$CC -O1 -s -shared "$OUT/dlldata.c" "$OUT/dlldata.def" -o "$OUT/dlldata.dll"
$CC -O1 -s -shared "$OUT/dlllate.c" "$OUT/dlllate.def" -o "$OUT/dlllate.dll"
"${MINGW_DLLTOOL:-x86_64-w64-mingw32-dlltool}" -d "$OUT/dlldata.def" -l "$OUT/libdlldata.a"
"${MINGW_DLLTOOL:-x86_64-w64-mingw32-dlltool}" -d "$OUT/dlllate.def" -y "$OUT/libdlllate.a"
$CC -O1 -s -D__USE_MINGW_ANSI_STDIO=0 -Wl,--enable-auto-import "$OUT/memory.c" "$OUT/libdlldata.a" "$OUT/libdlllate.a" -o "$OUT/memory.exe" -ldelayimp
$CC -O1 -s -Wall -D__USE_MINGW_ANSI_STDIO=0 procs.c -o "$OUT/procs.exe"
$CC -O1 -s -Wall -D__USE_MINGW_ANSI_STDIO=0 join.c -o "$OUT/join.exe"
$CC -O1 -s -Wall -D__USE_MINGW_ANSI_STDIO=0 typing.c -o "$OUT/typing.exe"
$CC -O1 -s -Wall -D__USE_MINGW_ANSI_STDIO=0 song.c -o "$OUT/song.exe" -lwinmm
for f in drawing windows notes extras boxes; do $CC -O1 -s -Wall -D__USE_MINGW_ANSI_STDIO=0 $f.c -o "$OUT/$f.exe" -lgdi32 -lmsimg32 -lcomctl32 -lcomdlg32 -lshlwapi -ladvapi32; done
for game in snake pacman; do $CC -Os -s -Wall -Wextra -D__USE_MINGW_ANSI_STDIO=0 -I../../userland/games $game.c -o "$OUT/$game.exe" -lwinmm; done
$CC -O1 -s -Wall -D__USE_MINGW_ANSI_STDIO=0 net.c -o "$OUT/net.exe" -lws2_32
$CC -O2 -Wl,--disable-dynamicbase -Wl,--disable-reloc-section "$OUT/stdio.c" -o "$OUT/stdio-fixed.exe"
$CC -O2 -s "$OUT/stdio.c" -o "$OUT/stdio-stripped.exe"
$CC -O2 -ffreestanding -fno-stack-protector -nostdlib -Wl,-e,entry -Wl,--subsystem,console "$OUT/k32.c" -o "$OUT/k32.exe" -lkernel32

if [ -x "$PEINFO" ]; then
    for f in stdio stdio-fixed stdio-stripped crt ucrt k32 dyn sysio argv files; do
        echo "================ $f.exe"
        "$PEINFO" "$OUT/$f.exe" || true
    done
fi
