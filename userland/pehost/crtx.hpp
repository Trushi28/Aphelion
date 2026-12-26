#pragma once
#include "msvcrt.hpp"
#include "precise.hpp"

namespace pehost::ucrt {

using msvcrt::ERR_DOM;
using msvcrt::ERR_INVAL;
using msvcrt::ERR_NOENT;
using msvcrt::ERR_NOMEM;
using msvcrt::ERR_RANGE;
using msvcrt::errno_ref;

constexpr u16 CLASS_UPPER = 0x001;
constexpr u16 CLASS_LOWER = 0x002;
constexpr u16 CLASS_DIGIT = 0x004;
constexpr u16 CLASS_SPACE = 0x008;
constexpr u16 CLASS_PUNCT = 0x010;
constexpr u16 CLASS_CONTROL = 0x020;
constexpr u16 CLASS_BLANK = 0x040;
constexpr u16 CLASS_HEX = 0x080;
constexpr u16 CLASS_LETTER = 0x100;

constexpr i16 FLOAT_SUBNORMAL = -2;
constexpr i16 FLOAT_NORMAL = -1;
constexpr i16 FLOAT_ZERO = 0;
constexpr i16 FLOAT_INFINITE = 1;
constexpr i16 FLOAT_NAN = 2;
constexpr i32 FLOAT_SIGN = 0x8000;

struct ClassTable {
    u16 entry[257];

    constexpr ClassTable() : entry{} {
        for (u32 c = 0; c < 128; ++c) {
            u16 v = 0;
            bool upper = c >= 'A' && c <= 'Z', lower = c >= 'a' && c <= 'z', digit = c >= '0' && c <= '9';
            if (c < 32 || c == 127) v |= CLASS_CONTROL;
            if (c == ' ' || (c >= 9 && c <= 13)) v |= CLASS_SPACE;
            if (c == ' ') v |= CLASS_BLANK;
            if (upper) v |= CLASS_UPPER | CLASS_LETTER;
            if (lower) v |= CLASS_LOWER | CLASS_LETTER;
            if (digit) v |= CLASS_DIGIT;
            if (digit || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f')) v |= CLASS_HEX;
            if (c > 32 && c < 127 && !upper && !lower && !digit) v |= CLASS_PUNCT;
            entry[c + 1] = v;
        }
    }
};

struct Tm {
    i32 sec, min, hour, mday, mon, year, wday, yday, isdst;
};

inline constexpr ClassTable g_classes;
inline const char* const g_days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
inline const char* const g_months[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
inline u16* g_locale_names[6] = {};
inline void* g_new_handler = nullptr;
inline void* g_terminate = nullptr;

inline void reset_extra() {
    g_new_handler = nullptr;
    g_terminate = nullptr;
}

namespace detail {

template <class C>
C* name_list(const char* const* names, u32 count) {
    u64 length = 1;
    for (u32 i = 0; i < count; ++i) length += 5 + msvcrt::detail::length_of(names[i]);
    C* out = static_cast<C*>(msvcrt::malloc(length * sizeof(C)));
    if (!out) return nullptr;
    u64 n = 0;
    for (u32 i = 0; i < count; ++i) {
        out[n++] = ':';
        for (u32 k = 0; k < 3; ++k) out[n++] = static_cast<C>(names[i][k]);
        out[n++] = ':';
        for (const char* p = names[i]; *p; ++p) out[n++] = static_cast<C>(*p);
    }
    out[n] = 0;
    return out;
}

template <class C>
struct Room {
    C* to;
    u64 size;
    u64 used = 0;
    bool full = false;

    void put(char c) {
        if (used + 1 >= size) full = true;
        else to[used++] = static_cast<C>(static_cast<u8>(c));
    }

    void text(const char* s, u32 limit = ~0u) {
        for (; *s && limit; ++s, --limit) put(*s);
    }

    void number(i32 v, u32 width, bool bare, char fill = '0') {
        char part[12];
        u32 n = 0;
        u32 u = static_cast<u32>(v);
        do {
            part[n++] = static_cast<char>('0' + u % 10);
            u /= 10;
        } while (u);
        if (!bare)
            while (n < width) part[n++] = fill;
        while (n) put(part[--n]);
    }
};

inline bool leap(i32 y) { return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0); }

inline i32 iso_week(const Tm& t, i32* year) {
    i32 y = t.year + 1900;
    i32 day = (t.wday + 6) % 7;
    i32 week = (t.yday - day + 10) / 7;
    if (week < 1) {
        --y;
        i32 yday = t.yday + (leap(y) ? 366 : 365);
        week = (yday - day + 10) / 7;
    } else if (week == 53) {
        i32 days = leap(y) ? 366 : 365;
        if (t.yday - day + 3 >= days) {
            week = 1;
            ++y;
        }
    }
    *year = y;
    return week;
}

inline bool between(i32 v, i32 low, i32 high) { return v >= low && v <= high; }

template <class C>
bool expand_time(Room<C>& out, char what, bool bare, const Tm& t) {
    i32 year = t.year + 1900;
    i32 hour12 = t.hour % 12 ? t.hour % 12 : 12;
    bool date = between(t.mon, 0, 11) && between(t.mday, 1, 31) && between(t.year, -1900, 8099);
    bool clock = between(t.hour, 0, 23) && between(t.min, 0, 59) && between(t.sec, 0, 60);
    bool days = between(t.wday, 0, 6) && between(t.yday, 0, 365) && between(t.year, -1900, 8099);
    auto many = [&](const char* list) {
        for (; *list; ++list) {
            if (*list >= 'A' && *list <= 'z') {
                if (!expand_time(out, *list, false, t)) return false;
            } else out.put(*list);
        }
        return true;
    };
    switch (what) {
        case 'a':
        case 'A':
            if (!between(t.wday, 0, 6)) return false;
            out.text(g_days[t.wday], what == 'a' ? 3 : ~0u);
            return true;
        case 'b':
        case 'B':
        case 'h':
            if (!between(t.mon, 0, 11)) return false;
            out.text(g_months[t.mon], what == 'B' ? ~0u : 3);
            return true;
        case 'c': return many("a b e H:M:S Y");
        case 'C': return date ? (out.number(year / 100, 2, bare), true) : false;
        case 'd': return between(t.mday, 1, 31) ? (out.number(t.mday, 2, bare), true) : false;
        case 'D': return many("m/d/y");
        case 'e': return between(t.mday, 1, 31) ? (out.number(t.mday, 2, bare, ' '), true) : false;
        case 'F': return many("Y-m-d");
        case 'g':
        case 'G':
        case 'V': {
            if (!days) return false;
            i32 y;
            i32 week = iso_week(t, &y);
            if (what == 'V') out.number(week, 2, bare);
            else if (what == 'g') out.number(y % 100, 2, bare);
            else out.number(y, 4, bare);
            return true;
        }
        case 'H': return between(t.hour, 0, 23) ? (out.number(t.hour, 2, bare), true) : false;
        case 'I': return between(t.hour, 0, 23) ? (out.number(hour12, 2, bare), true) : false;
        case 'j': return between(t.yday, 0, 365) ? (out.number(t.yday + 1, 3, bare), true) : false;
        case 'm': return between(t.mon, 0, 11) ? (out.number(t.mon + 1, 2, bare), true) : false;
        case 'M': return between(t.min, 0, 59) ? (out.number(t.min, 2, bare), true) : false;
        case 'n': out.put('\n'); return true;
        case 'p': return between(t.hour, 0, 23) ? (out.text(t.hour < 12 ? "AM" : "PM"), true) : false;
        case 'r': return clock && many("I:M:S p");
        case 'R': return many("H:M");
        case 'S': return between(t.sec, 0, 60) ? (out.number(t.sec, 2, bare), true) : false;
        case 't': out.put('\t'); return true;
        case 'T':
        case 'X': return many("H:M:S");
        case 'u': return between(t.wday, 0, 6) ? (out.number(t.wday ? t.wday : 7, 1, bare), true) : false;
        case 'U': return days ? (out.number((t.yday + 7 - t.wday) / 7, 2, bare), true) : false;
        case 'w': return between(t.wday, 0, 6) ? (out.number(t.wday, 1, bare), true) : false;
        case 'W': return days ? (out.number((t.yday + 7 - (t.wday + 6) % 7) / 7, 2, bare), true) : false;
        case 'x': return many("m/d/y");
        case 'y': return date ? (out.number(year % 100, 2, bare), true) : false;
        case 'Y': return date ? (out.number(year, 1, bare), true) : false;
        case 'z': out.text("+0000"); return true;
        case 'Z': out.text("UTC"); return true;
        case '%': out.put('%'); return true;
        default: return false;
    }
}

template <class C>
u64 format_time(C* to, u64 size, const C* f, const Tm* t) {
    if (!to || size == 0 || !f || !t) {
        errno_ref() = ERR_INVAL;
        return 0;
    }
    Room<C> out{ to, size };
    for (; *f; ++f) {
        if (*f != '%') {
            if (out.used + 1 >= size) out.full = true;
            else to[out.used++] = *f;
            continue;
        }
        ++f;
        bool bare = *f == '#';
        if (*f == '#' || *f == 'E' || *f == 'O') ++f;
        if (*f == 0 || *f > 0x7F || !expand_time(out, static_cast<char>(*f), bare, *t)) {
            to[0] = 0;
            errno_ref() = ERR_INVAL;
            return 0;
        }
    }
    to[out.full ? 0 : out.used] = 0;
    if (!out.full) return out.used;
    errno_ref() = ERR_RANGE;
    return 0;
}

template <class R, class B, class C>
R to_float(const C* text, C** end, const decimal::Target& target) {
    if (!text) {
        if (end) *end = nullptr;
        errno_ref() = ERR_INVAL;
        return 0;
    }
    decimal::Parsed p = decimal::parse(text, target);
    if (end) *end = const_cast<C*>(text + p.used);
    if (p.range != decimal::Range::Ok) errno_ref() = ERR_RANGE;
    B bits = static_cast<B>(p.bits);
    R value;
    __builtin_memcpy(&value, &bits, sizeof(value));
    return value;
}

inline void report(precise::Fault fault) {
    if (fault == precise::Fault::Domain) errno_ref() = ERR_DOM;
    else if (fault != precise::Fault::None) errno_ref() = ERR_RANGE;
}

inline float narrowed(double v, precise::Fault fault) {
    float f = static_cast<float>(v);
    if (fault == precise::Fault::None && !precise::is_infinite(v) && !precise::is_nan(v)) {
        if (precise::is_infinite(f)) fault = precise::Fault::Overflow;
        else if (f == 0 && v != 0) fault = precise::Fault::Underflow;
    }
    report(fault);
    return f;
}

inline i32 finish(i32 ok) {
    if (ok) return 0;
    msvcrt::errno_from_last();
    return -1;
}

}

PEHOST_WINAPI inline double strtod(const char* s, char** end) { return detail::to_float<double, u64>(s, end, decimal::BINARY64); }

PEHOST_WINAPI inline float strtof(const char* s, char** end) { return detail::to_float<float, u32>(s, end, decimal::BINARY32); }

PEHOST_WINAPI inline double wcstod(const u16* s, u16** end) { return detail::to_float<double, u64>(s, end, decimal::BINARY64); }

PEHOST_WINAPI inline float wcstof(const u16* s, u16** end) { return detail::to_float<float, u32>(s, end, decimal::BINARY32); }

PEHOST_WINAPI inline double pow(double x, double y) {
    precise::Fault fault;
    double r = precise::power(x, y, &fault);
    detail::report(fault);
    return r;
}

PEHOST_WINAPI inline float powf(float x, float y) {
    precise::Fault fault;
    double r = precise::power(x, y, &fault);
    return detail::narrowed(r, fault);
}

PEHOST_WINAPI inline double lgamma(double x) {
    precise::Fault fault;
    double r = precise::log_gamma(x, &fault);
    detail::report(fault);
    return r;
}

PEHOST_WINAPI inline double lgammal(double x) { return lgamma(x); }

PEHOST_WINAPI inline float lgammaf(float x) {
    precise::Fault fault;
    double r = precise::log_gamma(x, &fault);
    return detail::narrowed(r, fault);
}

PEHOST_WINAPI inline i16 _dclass(double x) {
    u64 b = precise::bits_of(x) & ~(1ull << 63);
    if (b == 0) return FLOAT_ZERO;
    if (b < 1ull << 52) return FLOAT_SUBNORMAL;
    if (b < 0x7FF0000000000000ull) return FLOAT_NORMAL;
    return b == 0x7FF0000000000000ull ? FLOAT_INFINITE : FLOAT_NAN;
}

PEHOST_WINAPI inline i16 _fdclass(float x) {
    u32 b;
    __builtin_memcpy(&b, &x, 4);
    b &= 0x7FFFFFFFu;
    if (b == 0) return FLOAT_ZERO;
    if (b < 1u << 23) return FLOAT_SUBNORMAL;
    if (b < 0x7F800000u) return FLOAT_NORMAL;
    return b == 0x7F800000u ? FLOAT_INFINITE : FLOAT_NAN;
}

PEHOST_WINAPI inline i32 _dsign(double x) { return precise::bits_of(x) >> 63 ? FLOAT_SIGN : 0; }

PEHOST_WINAPI inline i32 _fdsign(float x) {
    u32 b;
    __builtin_memcpy(&b, &x, 4);
    return b >> 31 ? FLOAT_SIGN : 0;
}

PEHOST_WINAPI inline const u16* __pctype_func() { return g_classes.entry + 1; }

PEHOST_WINAPI inline u32 ___lc_collate_cp_func() { return 0; }

PEHOST_WINAPI inline u16** ___lc_locale_name_func() { return g_locale_names; }

PEHOST_WINAPI inline u64 __strncnt(const char* s, u64 limit) {
    u64 n = 0;
    while (n < limit && s[n]) ++n;
    return n;
}

PEHOST_WINAPI inline void _lock_locales() { sync::acquire(sync::g_sync.crt); }

PEHOST_WINAPI inline void _unlock_locales() { sync::release(sync::g_sync.crt); }

PEHOST_WINAPI inline char* _Getdays() { return detail::name_list<char>(g_days, 7); }

PEHOST_WINAPI inline char* _Getmonths() { return detail::name_list<char>(g_months, 12); }

PEHOST_WINAPI inline u16* _W_Getdays() { return detail::name_list<u16>(g_days, 7); }

PEHOST_WINAPI inline u16* _W_Getmonths() { return detail::name_list<u16>(g_months, 12); }

PEHOST_WINAPI inline void* _Gettnames() { return msvcrt::calloc(1, 16); }

PEHOST_WINAPI inline void* _W_Gettnames() { return msvcrt::calloc(1, 16); }

PEHOST_WINAPI inline u64 _Strftime(char* to, u64 size, const char* f, const Tm* t, void*) { return detail::format_time(to, size, f, t); }

PEHOST_WINAPI inline u64 _Wcsftime(u16* to, u64 size, const u16* f, const Tm* t, void*) { return detail::format_time(to, size, f, t); }

PEHOST_WINAPI inline u64 strftime(char* to, u64 size, const char* f, const Tm* t) { return detail::format_time(to, size, f, t); }

PEHOST_WINAPI inline u64 wcsftime(u16* to, u64 size, const u16* f, const Tm* t) { return detail::format_time(to, size, f, t); }

PEHOST_WINAPI inline i32 __stdio_common_vsprintf_s(u64, char* buffer, u64 count, const char* f, void*, fmt::VaList ap) {
    if (!buffer || count == 0 || !f) {
        errno_ref() = ERR_INVAL;
        return -1;
    }
    msvcrt::detail::BufferSink sink{ buffer, count, 0 };
    i64 r = fmt::format(sink, f, ap, fmt::Style::Universal);
    if (r >= 0 && static_cast<u64>(r) < count) {
        buffer[r] = 0;
        return static_cast<i32>(r);
    }
    buffer[0] = 0;
    errno_ref() = r < 0 ? ERR_INVAL : ERR_RANGE;
    return -1;
}

PEHOST_WINAPI inline void* _set_new_handler(void* handler) {
    void* old = g_new_handler;
    g_new_handler = handler;
    return old;
}

PEHOST_WINAPI inline i32 _callnewh(u64 bytes) {
    if (g_new_handler && reinterpret_cast<i32(PEHOST_WINAPI*)(u64)>(g_new_handler)(bytes) != 0) return 1;
    errno_ref() = ERR_NOMEM;
    return 0;
}

PEHOST_WINAPI inline void* set_terminate(void* handler) {
    void* old = g_terminate;
    g_terminate = handler;
    return old;
}

PEHOST_WINAPI inline void* _get_terminate() { return g_terminate; }

PEHOST_WINAPI inline void terminate() {
    if (g_terminate) reinterpret_cast<void(PEHOST_WINAPI*)()>(g_terminate)();
    msvcrt::abort();
}

PEHOST_WINAPI inline i32 _seh_filter_exe(u32 code, seh::Pointers* p) { return msvcrt::ask_signals(code, p); }

PEHOST_WINAPI inline i32 _seh_filter_dll(u32, void*) { return 0; }

PEHOST_WINAPI inline i32 rand_s(u32* out) {
    if (!out) {
        errno_ref() = ERR_INVAL;
        return ERR_INVAL;
    }
    u32 a = 1, b, c, d;
    asm volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
    if (c & (1u << 30)) {
        for (u32 i = 0; i < 32; ++i) {
            u8 good;
            u32 value;
            asm volatile("rdrand %0; setc %1" : "=r"(value), "=qm"(good) : : "cc");
            if (good) {
                *out = value;
                return 0;
            }
        }
    }
    *out = 0;
    errno_ref() = ERR_NOMEM;
    return ERR_NOMEM;
}

PEHOST_WINAPI inline i32 _wchdir(const u16* path) { return detail::finish(win32::SetCurrentDirectoryW(path)); }

PEHOST_WINAPI inline u16* _wgetcwd(u16* to, i32 size) {
    if (to && size <= 0) {
        errno_ref() = ERR_INVAL;
        return nullptr;
    }
    u32 need = win32::GetCurrentDirectoryW(0, nullptr);
    if (to && static_cast<u32>(size) < need) {
        errno_ref() = ERR_RANGE;
        return nullptr;
    }
    u32 room = to ? static_cast<u32>(size) : (size > 0 && static_cast<u32>(size) > need ? static_cast<u32>(size) : need);
    u16* out = to ? to : static_cast<u16*>(msvcrt::malloc(static_cast<u64>(room) * 2));
    if (!out) return nullptr;
    if (win32::GetCurrentDirectoryW(room, out) < room) return out;
    if (!to) msvcrt::free(out);
    msvcrt::errno_from_last();
    return nullptr;
}

PEHOST_WINAPI inline i32 _wremove(const u16* path) { return detail::finish(win32::DeleteFileW(path)); }

PEHOST_WINAPI inline i32 _wrmdir(const u16* path) { return detail::finish(win32::RemoveDirectoryW(path)); }

PEHOST_WINAPI inline i32 _wrename(const u16* from, const u16* to) {
    if (win32::MoveFileExW(from, to, 0)) return 0;
    msvcrt::errno_from_last();
    if (errno_ref() == msvcrt::ERR_EXIST) errno_ref() = msvcrt::ERR_ACCES;
    return -1;
}

}

namespace pehost::seh {

[[noreturn]] inline void terminate_program() {
    ucrt::terminate();
    for (;;) asm volatile("ud2");
}

}
