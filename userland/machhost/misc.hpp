#pragma once
#include "fork.hpp"
#include "math.hpp"
#include "net.hpp"
#include "regex.hpp"
#include "scan.hpp"

extern "C" {
[[gnu::used, gnu::visibility("hidden")]] inline long mach_keep_mask(unsigned char* env) {
    u64 mask = 0;
    mach::lx::call(mach::lx::SIGPROCMASK, 0, 0, mach::lx::at(&mask), 8);
    memcpy(env + 80, &mask, 8);
    return 0;
}
[[gnu::used, gnu::visibility("hidden")]] inline void mach_restore_mask(const unsigned char* env) {
    u64 mask;
    memcpy(&mask, env + 80, 8);
    mach::lx::call(mach::lx::SIGPROCMASK, 2, mach::lx::at(&mask), 0, 8);
}
[[gnu::used, gnu::visibility("hidden")]] inline void* mach_local_slow(unsigned long image, unsigned long offset) { return mach::local_address(image, offset); }
[[gnu::used, gnu::visibility("hidden")]] inline long mach_vfork_failed(long e) { return mach::checked(e); }
}

namespace mach {

inline i32 abs(i32 x) { return x < 0 ? static_cast<i32>(0u - static_cast<u32>(x)) : x; }
inline i64 labs(i64 x) { return x < 0 ? static_cast<i64>(0ull - static_cast<u64>(x)) : x; }
struct Divided {
    i32 quotient, rest;
};
struct DividedLong {
    i64 quotient, rest;
};
inline Divided div(i32 a, i32 b) { return { a / b, a % b }; }
inline DividedLong ldiv(i64 a, i64 b) { return { a / b, a % b }; }
inline i32 ffs(i32 x) { return __builtin_ffs(x); }
inline i32 ffsl(i64 x) { return __builtin_ffsll(x); }
inline i32 fls(i32 x) { return x ? 32 - __builtin_clz(static_cast<u32>(x)) : 0; }
inline i32 flsl(i64 x) { return x ? 64 - __builtin_clzll(static_cast<u64>(x)) : 0; }

template <u64 KIND>
i32 is_kind(i32 c) {
    return maskrune(c, KIND) != 0;
}
inline i32 isascii(i32 c) { return (c & ~0x7F) == 0; }
inline i32 toascii(i32 c) { return c & 0x7F; }
inline i32 isalnum(i32 c) { return maskrune(c, CT_ALPHA | CT_DIGIT) != 0; }
inline i32 isxdigit(i32 c) { return maskrune(c, CT_XDIGIT) != 0; }

constexpr u64 ANY_SIZE = ~0ull;
inline void fits(u64 need, u64 room) {
    if (need > room) overflow_detected();
}
inline void* memcpy_chk(void* to, const void* from, u64 n, u64 room) {
    fits(n, room);
    return memcpy(to, from, n);
}
inline void* memmove_chk(void* to, const void* from, u64 n, u64 room) {
    fits(n, room);
    return memmove(to, from, n);
}
inline void* memset_chk(void* to, i32 c, u64 n, u64 room) {
    fits(n, room);
    return memset(to, c, n);
}
inline char* strcpy_chk(char* to, const char* from, u64 room) {
    fits(strlen(from) + 1, room);
    return strcpy(to, from);
}
inline char* stpcpy_chk(char* to, const char* from, u64 room) {
    fits(strlen(from) + 1, room);
    return stpcpy(to, from);
}
inline char* strncpy_chk(char* to, const char* from, u64 n, u64 room) {
    fits(n, room);
    return strncpy(to, from, n);
}
inline char* stpncpy_chk(char* to, const char* from, u64 n, u64 room) {
    fits(n, room);
    return stpncpy(to, from, n);
}
inline char* strcat_chk(char* to, const char* from, u64 room) {
    fits(strlen(to) + strlen(from) + 1, room);
    return strcat(to, from);
}
inline char* strncat_chk(char* to, const char* from, u64 n, u64 room) {
    fits(strlen(to) + strnlen(from, n) + 1, room);
    return strncat(to, from, n);
}
inline u64 strlcpy_chk(char* to, const char* from, u64 n, u64 room) {
    fits(n, room);
    return strlcpy(to, from, n);
}
inline u64 strlcat_chk(char* to, const char* from, u64 n, u64 room) {
    fits(n, room);
    return strlcat(to, from, n);
}
inline i32 vsnprintf_chk(char* to, u64 n, i32, u64 room, const char* format, VaList args) {
    fits(n, room);
    return vsnprintf(to, n, format, args);
}
inline i32 vsprintf_chk(char* to, i32, u64 room, const char* format, VaList args) {
    i32 n = vsnprintf(to, least<u64>(room, 0x7FFFFFFF), format, args);
    if (n >= 0) fits(static_cast<u64>(n) + 1, room);
    return n;
}

#define MACH_VARIADIC(RESULT, NAME, PARAMETERS, LAST, CALL) \
    inline RESULT NAME PARAMETERS {                         \
        VaList args;                                        \
        __builtin_va_start(args, LAST);                     \
        RESULT r = CALL;                                    \
        __builtin_va_end(args);                             \
        return r;                                           \
    }
MACH_VARIADIC(i32, snprintf_chk, (char* to, u64 n, i32 flag, u64 room, const char* format, ...), format, vsnprintf_chk(to, n, flag, room, format, args))
MACH_VARIADIC(i32, sprintf_chk, (char* to, i32 flag, u64 room, const char* format, ...), format, vsprintf_chk(to, flag, room, format, args))
MACH_VARIADIC(i32, snprintf_l, (char* to, u64 n, Locale*, const char* format, ...), format, vsnprintf(to, n, format, args))
MACH_VARIADIC(i32, sprintf_l, (char* to, Locale*, const char* format, ...), format, vsprintf(to, format, args))
MACH_VARIADIC(i32, asprintf_l, (char** to, Locale*, const char* format, ...), format, vasprintf(to, format, args))
MACH_VARIADIC(i32, printf_l, (Locale*, const char* format, ...), format, vfprintf(g_out, format, args))
MACH_VARIADIC(i32, fprintf_l, (File* f, Locale*, const char* format, ...), format, vfprintf(f, format, args))
MACH_VARIADIC(i32, sscanf_l, (const char* from, Locale*, const char* format, ...), format, vsscanf(from, format, args))
inline i32 vsnprintf_l(char* to, u64 n, Locale*, const char* format, VaList args) { return vsnprintf(to, n, format, args); }
inline i32 vasprintf_l(char** to, Locale*, const char* format, VaList args) { return vasprintf(to, format, args); }
inline i32 vfprintf_l(File* f, Locale*, const char* format, VaList args) { return vfprintf(f, format, args); }

inline i32 vswprintf(i32* to, u64 room, const i32* format, VaList args) {
    u64 length = wcslen(format);
    char* narrow = static_cast<char*>(malloc(length * 6 + 1));
    if (!narrow) return -1;
    Partial state{};
    const i32* at = format;
    char* made = nullptr;
    i32 r = wcsrtombs(narrow, &at, length * 6 + 1, &state) == ~0ull ? -1 : vasprintf(&made, narrow, args);
    if (r >= 0) {
        u64 n = mbstowcs(to, made, room);
        r = n == ~0ull ? -1 : static_cast<i32>(n);
        if (r >= 0 && n >= room) {
            if (room) to[room - 1] = 0;
            r = static_cast<i32>(fail(EOVERFLOW));
        }
    }
    free(made);
    free(narrow);
    return r;
}
MACH_VARIADIC(i32, swprintf, (i32* to, u64 room, const i32* format, ...), format, vswprintf(to, room, format, args))

inline i32* wcsdup(const i32* s) {
    u64 n = (wcslen(s) + 1) * 4;
    i32* to = static_cast<i32*>(malloc(n));
    return to ? static_cast<i32*>(memcpy(to, s, n)) : nullptr;
}

inline i32 btowc_l(i32 c, Locale* l) { return c == -1 ? -1 : (c & 0xFF) < 0x80 ? c & 0xFF : locale_or(l) == &g_unicode ? -1 : c & 0xFF; }
template <class F>
auto within(Locale* l, F&& run) {
    Locale* old = uselocale(l ? l : &g_plain);
    auto r = run();
    uselocale(old);
    return r;
}
inline u64 mbrtowc_l(i32* to, const char* s, u64 n, Partial* p, Locale* l) { return within(l, [&] { return mbrtowc(to, s, n, p); }); }
inline u64 mbrlen_l(const char* s, u64 n, Partial* p, Locale* l) { return within(l, [&] { return mbrlen(s, n, p); }); }
inline i32 mbtowc_l(i32* to, const char* s, u64 n, Locale* l) { return within(l, [&] { return mbtowc(to, s, n); }); }
inline u64 wcrtomb_l(char* to, i32 c, Partial* p, Locale* l) { return within(l, [&] { return wcrtomb(to, c, p); }); }
inline u64 mbsnrtowcs_l(i32* to, const char** s, u64 bytes, u64 n, Partial* p, Locale* l) { return within(l, [&] { return mbsnrtowcs(to, s, bytes, n, p); }); }
inline u64 mbsrtowcs_l(i32* to, const char** s, u64 n, Partial* p, Locale* l) { return within(l, [&] { return mbsrtowcs(to, s, n, p); }); }
inline u64 wcsnrtombs_l(char* to, const i32** s, u64 n, u64 bytes, Partial* p, Locale* l) { return within(l, [&] { return wcsnrtombs(to, s, n, bytes, p); }); }
inline i32 wctob_l(i32 c, Locale* l) { return within(l, [&] { return wctob(c); }); }
inline double scalb(double x, double by) {
    if (x != x || by != by) return x + by;
    return by > 40000 ? ldexp(x, 40000) : by < -40000 ? ldexp(x, -40000) : ldexp(x, static_cast<i32>(by));
}
inline double nexttoward(double x, Long y) { return x != x || y != y ? static_cast<double>(x + y) : y == x ? x : nextafter(x, y > x ? __builtin_inf() : -__builtin_inf()); }

inline i32 mb_cur_max() { return utf8_now() ? 4 : 1; }
inline i32 mb_cur_max_l(Locale* l) { return locale_or(l) == &g_unicode ? 4 : 1; }
inline const char* nl_langinfo_l(i32 item, Locale* l) {
    return within(l, [&] { return nl_langinfo(item); });
}
inline const char* querylocale(i32, Locale* l) { return locale_or(l) == &g_unicode ? g_unicode.name : g_plain.name; }

struct Zone {
    void* reserved[2];
    u64 (*size)(Zone*, const void*);
    void* (*malloc)(Zone*, u64);
    void* (*calloc)(Zone*, u64, u64);
    void* (*valloc)(Zone*, u64);
    void (*free)(Zone*, void*);
    void* (*realloc)(Zone*, void*, u64);
    void (*destroy)(Zone*);
    const char* name;
    u32 (*many)(Zone*, u64, void**, u32);
    void (*free_many)(Zone*, void**, u32);
    void* introspect;
    u32 version;
    void* (*memalign)(Zone*, u64, u64);
    void (*free_sized)(Zone*, void*, u64);
    u64 (*relief)(Zone*, u64);
    i32 (*claimed)(Zone*, void*);
};
static_assert(__builtin_offsetof(Zone, version) == 104 && sizeof(Zone) == 144);
inline u64 zone_size(Zone*, const void* p) { return malloc_size(p); }
inline void* malloc_zone_malloc(Zone*, u64 n) { return malloc(n); }
inline void* malloc_zone_calloc(Zone*, u64 n, u64 each) { return calloc(n, each); }
inline void* malloc_zone_valloc(Zone*, u64 n) { return valloc(n); }
inline void* malloc_zone_realloc(Zone*, void* p, u64 n) { return realloc(p, n); }
inline void malloc_zone_free(Zone*, void* p) { free(p); }
inline void zone_free_sized(Zone*, void* p, u64) { free(p); }
inline void* malloc_zone_memalign(Zone*, u64 align, u64 n) { return aligned_alloc(align, n); }
inline void malloc_destroy_zone(Zone*) {}
inline u64 malloc_zone_pressure_relief(Zone*, u64) { return 0; }
inline u32 malloc_zone_batch_malloc(Zone*, u64 bytes, void** out, u32 count) {
    for (u32 i = 0; i < count; ++i)
        if (!(out[i] = malloc(bytes))) return i;
    return count;
}
inline void malloc_zone_batch_free(Zone*, void** list, u32 count) {
    for (u32 i = 0; i < count; ++i) free(list[i]);
}
inline constinit Zone g_zone{ { nullptr, nullptr }, &zone_size, &malloc_zone_malloc, &malloc_zone_calloc, &malloc_zone_valloc, &malloc_zone_free, &malloc_zone_realloc, &malloc_destroy_zone,
                              "DefaultMallocZone", &malloc_zone_batch_malloc, &malloc_zone_batch_free, nullptr, 8, &malloc_zone_memalign, &zone_free_sized, &malloc_zone_pressure_relief, nullptr };
inline Zone* malloc_default_zone() { return &g_zone; }
inline Zone* malloc_create_zone(u64, u32) { return &g_zone; }
inline void malloc_set_zone_name(Zone*, const char*) {}

inline const char* getprogname() { return g_program_name; }
inline void setprogname(const char* name) { g_program_name = dyld::last_part(name); }
inline char*** ns_get_environ() { return &g_environ; }
inline i32* ns_get_argc() { return &dyld::g_start.argc; }
inline char*** ns_get_argv() { return &dyld::g_start.argv; }

struct Interval {
    Timeval every, next;
};
inline i32 setitimer(i32 which, const Interval* now, Interval* old) {
    i64 a[4], b[4] = {};
    if (now) {
        a[0] = now->every.sec;
        a[1] = now->every.usec;
        a[2] = now->next.sec;
        a[3] = now->next.usec;
    }
    if (checked(lx::call(38, static_cast<u32>(which), now ? lx::at(a) : 0, lx::at(b))) < 0) return -1;
    if (old) *old = { { b[0], static_cast<i32>(b[1]), 0 }, { b[2], static_cast<i32>(b[3]), 0 } };
    return 0;
}
inline i32 getitimer(i32 which, Interval* out) {
    i64 b[4] = {};
    if (checked(lx::call(36, static_cast<u32>(which), lx::at(b))) < 0) return -1;
    *out = { { b[0], static_cast<i32>(b[1]), 0 }, { b[2], static_cast<i32>(b[3]), 0 } };
    return 0;
}
inline u32 alarm(u32 seconds) {
    Interval now{ {}, { seconds, 0, 0 } }, old;
    if (setitimer(0, &now, &old) != 0) return ~0u;
    return static_cast<u32>(old.next.sec + (old.next.usec >= 500000 || (old.next.sec == 0 && old.next.usec)));
}

inline i32 lchmod(const char* path, u16 mode) {
    Stat st;
    if (lstat(path, &st) != 0) return -1;
    return (st.mode & 0170000) == 0120000 ? unsupported() : chmod(path, mode);
}
[[noreturn]] inline void unbound_stub() {
    say("[machhost] a function was called before the loader had connected it\n");
    abort();
}
inline i32 not_allowed() { return static_cast<i32>(fail(EPERM)); }
inline void* no_entry() {
    self()->error = ENOENT;
    return nullptr;
}
inline i64 no_catalogue() { return fail(ENOENT); }
inline char* catgets(i64, i32, i32, char* text) { return text; }
inline i32 getmntinfo(void**, i32) {
    self()->error = ENOTSUP;
    return 0;
}
inline i32 backtrace_none(void**, i32) { return 0; }
inline char* getlogin() {
    self()->error = ENXIO;
    return nullptr;
}
inline i32 getlogin_r(char*, u64) { return ENXIO; }
inline i32 no_user(const void*, void*, char*, u64, void** out) {
    *out = nullptr;
    return 0;
}
inline i32 user_groups(const char*, i32 group, i32* list, i32* count) {
    i32 room = *count;
    *count = 1;
    if (room < 1) return -1;
    list[0] = group;
    return 0;
}
inline i32 never_true(const void*) { return 0; }
inline i64 gethostid() { return 0; }

}
