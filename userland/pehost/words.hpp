#pragma once
#include "settings.hpp"

namespace pehost::words {

struct Out {
    u16* to;
    u64 room;
    bool loose = false;
    u64 total = 0;
    void put(u32 c) {
        if (total < room) to[total] = static_cast<u16>(c);
        ++total;
    }
};
struct Plain {
    Out& out;
    void put(const char* s, u64 n) {
        for (u64 i = 0; i < n; ++i) out.put(static_cast<u8>(s[i]));
    }
};

PEHOST_CDECL inline bool put_number(Out* out, fmt::Style style, const char* spec, ...) {
    fmt::VaList args;
    PEHOST_VA_START(args, spec);
    Plain sink{ *out };
    const i64 n = fmt::format(sink, spec, args, style);
    PEHOST_VA_END(args);
    return n >= 0;
}

/// Gives back whether the whole format was understood. `usual` says whether a bare %s stands for wide letters.
inline bool write(Out& out, const u16* f, fmt::VaList args, bool usual, fmt::Style style) {
    while (*f) {
        if (*f != '%') {
            out.put(*f++);
            continue;
        }
        ++f;
        char spec[64] = "%";
        u32 n = 1;
        bool left = false;
        for (; *f == '-' || *f == '+' || *f == ' ' || *f == '#' || *f == '0'; ++f) {
            left = left || *f == '-';
            if (n < 8) spec[n++] = static_cast<char>(*f);
        }
        const auto number = [&](i64 none) {
            i64 v = none;
            if (*f == '*') {
                v = __builtin_va_arg(args, i32);
                ++f;
            } else {
                for (; *f >= '0' && *f <= '9'; ++f) v = v < 0 ? *f - '0' : v < 1000000 ? v * 10 + *f - '0' : v;
            }
            return v;
        };
        const auto add = [&](u64 v) {
            char digits[20];
            u32 d = 0;
            do digits[d++] = static_cast<char>('0' + v % 10);
            while (v /= 10);
            while (d) spec[n++] = digits[--d];
        };
        i64 width = number(-1), most = -1;
        const bool had = width != -1;
        if (width < 0 && had) {
            left = true;
            width = -width;
            spec[n++] = '-';
        }
        if (had) add(static_cast<u64>(width));
        else width = 0;
        if (*f == '.') {
            ++f;
            most = number(0);
            if (most >= 0) {
                spec[n++] = '.';
                add(static_cast<u64>(most));
            }
        }
        bool wide = usual, big = false;
        if (f[0] == 'h') {
            wide = false;
            spec[n++] = 'h';
            if (*++f == 'h') {
                spec[n++] = 'h';
                ++f;
            }
        } else if (f[0] == 'l' && f[1] == 'l') {
            big = true;
            f += 2;
        } else if (f[0] == 'l' || f[0] == 'w') {
            wide = true;
            ++f;
        } else if (f[0] == 'I' && f[1] == '6' && f[2] == '4') {
            big = true;
            f += 3;
        } else if (f[0] == 'I' && f[1] == '3' && f[2] == '2') {
            f += 3;
        } else if (f[0] == 'z' || f[0] == 't' || f[0] == 'I') {
            big = sizeof(uptr) == 8;
            ++f;
        } else if (f[0] == 'j') {
            big = true;
            ++f;
        } else if (f[0] == 'L') {
            ++f;
        }
        const u32 c = *f;
        if (!c) return out.loose;
        ++f;
        const auto padded = [&](u64 count, auto body) {
            const u64 more = static_cast<u64>(width) > count ? static_cast<u64>(width) - count : 0;
            for (u64 i = 0; !left && i < more; ++i) out.put(' ');
            body();
            for (u64 i = 0; left && i < more; ++i) out.put(' ');
        };
        switch (c) {
            case '%': out.put('%'); break;
            case 'c': case 'C': {
                const u32 v = static_cast<u32>(__builtin_va_arg(args, i32));
                padded(1, [&] { out.put(v & 0xFFFF); });
                break;
            }
            case 's': case 'S': {
                if (c == 'S') wide = f[-2] == 'h' ? false : f[-2] == 'l' ? true : !usual;
                const void* p = __builtin_va_arg(args, const void*);
                if (!p) {
                    p = u"(null)";
                    wide = true;
                }
                if (wide) {
                    const u16* t = static_cast<const u16*>(p);
                    u64 count = 0;
                    while ((most < 0 || count < static_cast<u64>(most)) && t[count]) ++count;
                    padded(count, [&] { for (u64 i = 0; i < count; ++i) out.put(t[i]); });
                } else {
                    const gui::Wide t(static_cast<const char*>(p), most < 0 ? -1 : static_cast<i32>(fmt::detail::string_length(static_cast<const char*>(p), most)));
                    padded(t.count, [&] { for (u32 i = 0; i < t.count; ++i) out.put(t.at[i]); });
                }
                break;
            }
            case 'd': case 'i': case 'u': case 'x': case 'X': case 'o':
                if (big) spec[n++] = 'l', spec[n++] = 'l';
                spec[n++] = static_cast<char>(c);
                spec[n] = 0;
                if (!(big ? put_number(&out, style, spec, __builtin_va_arg(args, u64)) : put_number(&out, style, spec, __builtin_va_arg(args, u32)))) return false;
                break;
            case 'p':
                spec[n++] = 'p';
                spec[n] = 0;
                if (!put_number(&out, style, spec, __builtin_va_arg(args, void*))) return false;
                break;
            case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A':
                spec[n++] = static_cast<char>(c);
                spec[n] = 0;
                if (!put_number(&out, style, spec, __builtin_va_arg(args, double))) return false;
                break;
            default:
                if (!out.loose) return false;
                out.put(c);
                break;
        }
    }
    return true;
}

inline i32 into(u16* to, uptr room, const u16* f, fmt::VaList args, bool usual, bool counts, fmt::Style style = fmt::Style::Universal, bool loose = false) {
    Out out{ to, room };
    out.loose = loose;
    if (!f || !write(out, f, args, usual, style)) {
        msvcrt::errno_ref() = msvcrt::ERR_INVAL;
        if (room) to[0] = 0;
        return -1;
    }
    if (counts) {
        if (room) to[out.total < room ? out.total : room - 1] = 0;
        return static_cast<i32>(out.total);
    }
    if (out.total < room) to[out.total] = 0;
    return out.total > room ? -1 : static_cast<i32>(out.total);
}

inline i32 to_file(msvcrt::File* file, const u16* f, fmt::VaList args, bool usual, fmt::Style style) {
    PEHOST_VA_LIST again;
    __builtin_memcpy(&again, &args, sizeof(again));
    Out count{ nullptr, 0 };
    if (!f || !write(count, f, args, usual, style)) {
        msvcrt::errno_ref() = msvcrt::ERR_INVAL;
        return -1;
    }
    u16* text = static_cast<u16*>(gui::take(count.total * 2 + 2));
    char* bytes = static_cast<char*>(gui::take(count.total * 3 + 1));
    i32 done = -1;
    if (text && bytes) {
        Out out{ text, count.total };
        (void)write(out, f, again, usual, style);
        const u32 n = gui::to_bytes(text, static_cast<u32>(count.total), bytes, static_cast<u32>(count.total * 3 + 1));
        if (msvcrt::fwrite(bytes, 1, n, file) == n) done = static_cast<i32>(count.total);
    }
    gui::give(text);
    gui::give(bytes);
    return done;
}

inline i32 compare(const u16* a, const u16* b, u64 n, bool folded) {
    if (!a || !b) return a ? 1 : b ? -1 : 0;
    for (u64 i = 0; i < n; ++i) {
        const u16 x = folded ? gui::low_letter(a[i]) : a[i], y = folded ? gui::low_letter(b[i]) : b[i];
        if (x != y) return x < y ? -1 : 1;
        if (!x) return 0;
    }
    return 0;
}
inline u16* seek(const u16* in, const u16* what, bool folded, const u16* before = nullptr) {
    if (!in || !what || !*what) return nullptr;
    const u32 n = gui::length_of(what);
    const u16* found = nullptr;
    for (const u16* p = in; before ? p < before : *p != 0; ++p) {
        if (compare(p, what, n, folded)) continue;
        found = p;
        if (!before) break;
    }
    return const_cast<u16*>(found);
}
inline bool slash(u16 c) { return c == '\\' || c == '/'; }

inline double turned(double x, u32 how) {
    long double v = x;
    if (precise::is_infinite(x)) return precise::not_a_number();
    if (precise::is_nan(x) || precise::magnitude(x) > 0x1p62) return precise::is_nan(x) ? x : 0;
    if (how == 0) __asm__("fsin" : "+t"(v));
    else if (how == 1) __asm__("fcos" : "+t"(v));
    else __asm__("fptan; fstp %%st(0)" : "+t"(v) : : "st(7)");
    return static_cast<double>(v);
}
inline double angle(double y, double x) {
    long double r = x;
    __asm__("fpatan" : "+t"(r) : "u"(static_cast<long double>(y)) : "st(1)");
    return static_cast<double>(r);
}
inline double root(double x) { return msvcrt::sqrt(x); }

inline u16* size_words(u64 bytes, u16* out, u32 room) {
    constexpr char UNITS[] = "KMGTPE";
    u16 line[32];
    Out o{ line, 31 };
    const auto digits = [&](u64 v) { (void)put_number(&o, fmt::Style::Universal, "%llu", v); };
    const char* unit = " bytes";
    if (bytes < 1024) {
        digits(bytes);
    } else {
        u32 k = 0;
        u64 whole = bytes, rest = 0;
        for (; whole >= 1024; ++k) {
            rest = whole % 1024;
            whole /= 1024;
        }
        digits(whole);
        const u32 places = whole >= 100 ? 0 : whole >= 10 ? 1 : 2;
        u64 part = rest * 100 / 1024;
        if (places) {
            o.put('.');
            o.put('0' + static_cast<u32>(part / 10));
            if (places == 2) o.put('0' + static_cast<u32>(part % 10));
        }
        o.put(' ');
        o.put(static_cast<u8>(UNITS[k - 1]));
        unit = "B";
    }
    while (*unit) o.put(static_cast<u8>(*unit++));
    line[o.total] = 0;
    if (out && room) (void)win32::lstrcpynW(out, line, static_cast<i32>(room));
    return out;
}

#define CRT(type) PEHOST_CDECL inline type

CRT(i32) __stdio_common_vswprintf(u64 options, u16* to, uptr room, const u16* f, void*, fmt::VaList args) { return into(to, room, f, args, (options & 4) != 0, (options & 2) != 0); }
CRT(i32) __stdio_common_vswprintf_s(u64 options, u16* to, uptr room, const u16* f, void*, fmt::VaList args) {
    const i32 n = into(to, room, f, args, (options & 4) != 0, false);
    if (n < 0 || static_cast<uptr>(n) >= room) {
        if (room) to[0] = 0;
        return -1;
    }
    return n;
}
CRT(i32) __stdio_common_vsnwprintf_s(u64 options, u16* to, uptr room, uptr count, const u16* f, void*, fmt::VaList args) {
    if (!to || !room) return -1;
    const i32 n = into(to, room, f, args, (options & 4) != 0, false);
    const bool cut = n < 0 || static_cast<uptr>(n) >= room || static_cast<uptr>(n) > count;
    if (cut) to[count < room ? count : room - 1] = 0;
    return cut ? -1 : n;
}
CRT(i32) __stdio_common_vfwprintf(u64 options, msvcrt::File* file, const u16* f, void*, fmt::VaList args) { return to_file(file, f, args, (options & 4) != 0, fmt::Style::Universal); }
CRT(i32) _vsnwprintf(u16* to, uptr room, const u16* f, fmt::VaList args) { return into(to, room, f, args, true, false, fmt::Style::Legacy); }
CRT(i32) _snwprintf(u16* to, uptr room, const u16* f, ...) {
    fmt::VaList args;
    PEHOST_VA_START(args, f);
    const i32 n = into(to, room, f, args, true, false, fmt::Style::Legacy);
    PEHOST_VA_END(args);
    return n;
}
CRT(i32) vswprintf(u16* to, const u16* f, fmt::VaList args) { return into(to, 0x3FFFFFFF, f, args, true, false, fmt::Style::Legacy); }
CRT(i32) swprintf(u16* to, const u16* f, ...) {
    fmt::VaList args;
    PEHOST_VA_START(args, f);
    const i32 n = into(to, 0x3FFFFFFF, f, args, true, false, fmt::Style::Legacy);
    PEHOST_VA_END(args);
    return n;
}
CRT(i32) wprintf(const u16* f, ...) {
    fmt::VaList args;
    PEHOST_VA_START(args, f);
    const i32 n = to_file(&msvcrt::g_iob[1], f, args, true, fmt::Style::Legacy);
    PEHOST_VA_END(args);
    return n;
}
CRT(i32) fwprintf(msvcrt::File* file, const u16* f, ...) {
    fmt::VaList args;
    PEHOST_VA_START(args, f);
    const i32 n = to_file(file, f, args, true, fmt::Style::Legacy);
    PEHOST_VA_END(args);
    return n;
}

CRT(i32) iswspace(u32 c) { return c == ' ' || (c >= 9 && c <= 13) || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000 ? 8 : 0; }
CRT(i32) iswdigit(u32 c) { return c >= '0' && c <= '9' ? 4 : 0; }
CRT(i32) iswxdigit(u32 c) { return iswdigit(c) || ((c | 32) >= 'a' && (c | 32) <= 'f') ? 0x80 : 0; }
CRT(i32) iswalpha(u32 c) { return c < 0x10000 && gui::is_letter(static_cast<u16>(c)) ? 0x100 : 0; }
CRT(i32) iswalnum(u32 c) { return iswalpha(c) | iswdigit(c); }
CRT(i32) iswupper(u32 c) { return c < 0x10000 && gui::low_letter(static_cast<u16>(c)) != c ? 1 : 0; }
CRT(i32) iswlower(u32 c) { return c < 0x10000 && gui::high_letter(static_cast<u16>(c)) != c ? 2 : 0; }
CRT(i32) iswcntrl(u32 c) { return c < 32 || (c >= 127 && c < 160) ? 0x20 : 0; }
CRT(i32) iswprint(u32 c) { return c < 0xFFFE && !iswcntrl(c) && c != 0x2028 && c != 0x2029 ? 0x10 : 0; }
CRT(i32) iswgraph(u32 c) { return iswprint(c) && !iswspace(c); }
CRT(i32) iswpunct(u32 c) { return iswgraph(c) && !iswalnum(c) ? 0x10 : 0; }
CRT(i32) iswctype(u32 c, u16 kinds) {
    const i32 all = iswupper(c) | iswlower(c) | iswdigit(c) | iswspace(c) | iswpunct(c) | iswcntrl(c) | iswxdigit(c) | iswalpha(c) | (c == ' ' || c == 9 ? 0x40 : 0);
    return all & kinds;
}
CRT(u16) towlower(u32 c) { return gui::low_letter(static_cast<u16>(c)); }
CRT(u16) towupper(u32 c) { return gui::high_letter(static_cast<u16>(c)); }
CRT(u16*) _wcslwr(u16* t) {
    for (u16* p = t; *p; ++p) *p = gui::low_letter(*p);
    return t;
}
CRT(u16*) _wcsupr(u16* t) {
    for (u16* p = t; *p; ++p) *p = gui::high_letter(*p);
    return t;
}
CRT(char*) strpbrk(const char* s, const char* set) {
    for (; *s; ++s)
        for (const char* c = set; *c; ++c)
            if (*s == *c) return const_cast<char*>(s);
    return nullptr;
}
CRT(i32) wcscat_s(u16* to, uptr room, const u16* from) {
    uptr n = 0, k = 0;
    while (to && n < room && to[n]) ++n;
    while (from && n + k < room && from[k]) to[n + k] = from[k], ++k;
    if (!to || !from || n + k >= room) {
        if (to && room) to[0] = 0;
        return to && from ? 34 : msvcrt::ERR_INVAL;
    }
    to[n + k] = 0;
    return 0;
}
CRT(u16*) _ui64tow(u64 v, u16* to, i32 base) {
    u16 digits[64];
    u32 n = 0, at = 0;
    if (base < 2 || base > 36) return to[0] = 0, to;
    do {
        const u32 d = static_cast<u32>(v % static_cast<u32>(base));
        digits[n++] = static_cast<u16>(d < 10 ? '0' + d : 'a' + d - 10);
    } while (v /= static_cast<u32>(base));
    while (n) to[at++] = digits[--n];
    to[at] = 0;
    return to;
}
CRT(u16*) _i64tow(i64 v, u16* to, i32 base) {
    const bool minus = base == 10 && v < 0;
    if (minus) to[0] = '-';
    (void)_ui64tow(minus ? 0 - static_cast<u64>(v) : static_cast<u64>(v), to + minus, base);
    return to;
}
CRT(u16*) _itow(i32 v, u16* to, i32 base) { return base == 10 ? _i64tow(v, to, base) : _ui64tow(static_cast<u32>(v), to, base); }
CRT(u16*) _ultow(u32 v, u16* to, i32 base) { return _ui64tow(v, to, base); }
CRT(i32) _wtoi(const u16* t) { return msvcrt::wcstol(t, nullptr, 10); }

CRT(double) sin(double x) { return turned(x, 0); }
CRT(double) cos(double x) { return turned(x, 1); }
CRT(double) tan(double x) { return turned(x, 2); }
CRT(double) atan(double x) { return angle(x, 1); }
CRT(double) atan2(double y, double x) { return angle(y, x); }
CRT(double) asin(double x) { return angle(x, root((1 - x) * (1 + x))); }
CRT(double) acos(double x) { return angle(root((1 - x) * (1 + x)), x); }
CRT(float) sinf(float x) { return static_cast<float>(turned(static_cast<double>(x), 0)); }
CRT(float) cosf(float x) { return static_cast<float>(turned(static_cast<double>(x), 1)); }
CRT(float) tanf(float x) { return static_cast<float>(turned(static_cast<double>(x), 2)); }
CRT(float) atanf(float x) { return static_cast<float>(angle(static_cast<double>(x), 1)); }
CRT(float) atan2f(float y, float x) { return static_cast<float>(angle(static_cast<double>(y), static_cast<double>(x))); }
CRT(float) expf(float x) { return static_cast<float>(msvcrt::exp(static_cast<double>(x))); }

#undef CRT

struct Delayed {
    u32 facts, dll, module, addresses, names, bound, unload, time;
};

}

namespace pehost::win32 {

#define W32(type) PEHOST_WINAPI inline type
#define CW32(type) PEHOST_CDECL inline type

CW32(i32) wsprintfW(u16* to, const u16* f, ...) {
    fmt::VaList args;
    PEHOST_VA_START(args, f);
    const i32 n = words::into(to, 1024, f, args, true, true, fmt::Style::Universal, true);
    PEHOST_VA_END(args);
    return n < 1024 ? n : 1023;
}
W32(i32) wvsprintfW(u16* to, const u16* f, fmt::VaList args) {
    const i32 n = words::into(to, 1024, f, args, true, true, fmt::Style::Universal, true);
    return n < 1024 ? n : 1023;
}
W32(i32) wvsprintfA(char* to, const char* f, fmt::VaList args) {
    const gui::Wide wide(f);
    u16 line[1024];
    const i32 n = words::into(line, 1024, wide.at, args, false, true, fmt::Style::Universal, true);
    return n < 0 ? n : static_cast<i32>(gui::to_bytes(line, static_cast<u32>(n < 1024 ? n : 1023), to, 1024));
}
CW32(i32) wsprintfA(char* to, const char* f, ...) {
    fmt::VaList args;
    PEHOST_VA_START(args, f);
    const i32 n = wvsprintfA(to, f, args);
    PEHOST_VA_END(args);
    return n;
}
W32(i32) wvnsprintfW(u16* to, i32 room, const u16* f, fmt::VaList args) {
    if (!to || room <= 0) return -1;
    const i32 n = words::into(to, static_cast<uptr>(room), f, args, true, true, fmt::Style::Universal, true);
    return n < room ? n : -1;
}
CW32(i32) wnsprintfW(u16* to, i32 room, const u16* f, ...) {
    fmt::VaList args;
    PEHOST_VA_START(args, f);
    const i32 n = wvnsprintfW(to, room, f, args);
    PEHOST_VA_END(args);
    return n;
}

W32(i32) StrCmpW(const u16* a, const u16* b) { return words::compare(a, b, ~0ull, false); }
W32(i32) StrCmpIW(const u16* a, const u16* b) { return words::compare(a, b, ~0ull, true); }
W32(i32) StrCmpNW(const u16* a, const u16* b, i32 n) { return words::compare(a, b, static_cast<u64>(n < 0 ? 0 : n), false); }
W32(i32) StrCmpNIW(const u16* a, const u16* b, i32 n) { return words::compare(a, b, static_cast<u64>(n < 0 ? 0 : n), true); }
W32(u16*) StrStrW(const u16* in, const u16* what) { return words::seek(in, what, false); }
W32(u16*) StrStrIW(const u16* in, const u16* what) { return words::seek(in, what, true); }
W32(u16*) StrRStrIW(const u16* in, const u16* before, const u16* what) { return in ? words::seek(in, what, true, before ? before : in + gui::length_of(in)) : nullptr; }
W32(u16*) StrChrW(const u16* in, u16 c) {
    for (; in && *in; ++in)
        if (*in == c) return const_cast<u16*>(in);
    return nullptr;
}
W32(u16*) StrRChrW(const u16* in, const u16* before, u16 c) {
    const u16* found = nullptr;
    for (; in && (before ? in < before : *in != 0); ++in)
        if (*in == c) found = in;
    return const_cast<u16*>(found);
}
W32(u16*) StrDupW(const u16* t) { return t ? gui::copy_text(t) : nullptr; }
W32(i32) StrToIntW(const u16* t) { return t && *t != ' ' && *t != '\t' && *t != '\n' ? msvcrt::wcstol(t, nullptr, 10) : 0; }
W32(u16*) StrCpyNW(u16* to, const u16* from, i32 room) {
    if (room > 0) (void)lstrcpynW(to, from ? from : gui::lit(u""), room);
    return to;
}
W32(u16*) StrFormatByteSizeW(i64 bytes, u16* out, u32 room) { return words::size_words(static_cast<u64>(bytes), out, room); }
W32(u16*) StrFormatKBSizeW(i64 bytes, u16* out, u32 room) {
    u16 line[32];
    (void)wsprintfW(line, gui::lit(u"%I64u KB"), (static_cast<u64>(bytes) + 1023) / 1024);
    if (out && room) (void)lstrcpynW(out, line, static_cast<i32>(room));
    return out;
}
W32(u16*) PathFindFileNameW(const u16* path) {
    const u16* from = path;
    for (const u16* p = path; p && *p; ++p)
        if ((words::slash(*p) || *p == ':') && p[1] && !words::slash(p[1])) from = p + 1;
    return const_cast<u16*>(from);
}
W32(u16*) PathFindExtensionW(const u16* path) {
    if (!path) return nullptr;
    const u16 *end = path + gui::length_of(path), *dot = end;
    for (const u16* p = path; *p; ++p) {
        if (words::slash(*p) || *p == ' ') dot = end;
        else if (*p == '.') dot = p;
    }
    return const_cast<u16*>(dot);
}
W32(void) PathRemoveExtensionW(u16* path) {
    if (path) *PathFindExtensionW(path) = 0;
}
W32(void) PathStripPathW(u16* path) {
    const u16* from = PathFindFileNameW(path);
    if (from != path) __builtin_memmove(path, from, (gui::length_of(from) + 1) * 2ull);
}
W32(u16*) PathAddBackslashW(u16* path) {
    const u32 n = gui::length_of(path);
    if (!path || n + 1 >= 260) return nullptr;
    if (n && words::slash(path[n - 1])) return path + n;
    path[n] = '\\';
    path[n + 1] = 0;
    return path + n + 1;
}
W32(i32) PathRemoveFileSpecW(u16* path) {
    u32 cut = 0, n = 0;
    for (; path && path[n]; ++n)
        if (words::slash(path[n])) cut = n;
    if (!path) return 0;
    if (cut == 2 && path[1] == ':') cut = 3;
    else if (!cut && path[0] && path[1] == ':') cut = 2;
    else if (!cut && words::slash(path[0])) cut = 1;
    const bool changed = cut < n;
    path[cut] = 0;
    return changed;
}
W32(i32) PathIsRelativeW(const u16* path) { return !path || !*path || !(words::slash(path[0]) || (path[1] == ':' && path[0])); }
W32(i32) PathIsRootW(const u16* path) {
    if (!path || !*path) return 0;
    if (path[1] == ':') return path[2] == '\\' && !path[3];
    if (path[0] != '\\') return 0;
    if (!path[1]) return 1;
    if (path[1] != '\\') return 0;
    u32 parts = 0;
    for (u32 i = 2; path[i]; ++i) parts += path[i] == '\\';
    return parts <= 1;
}
W32(i32) PathCanonicalizeW(u16* to, const u16* path) {
    if (!to) return static_cast<i32>(gui::fail(ERROR_INVALID_PARAMETER));
    *to = 0;
    if (!path) return static_cast<i32>(gui::fail(ERROR_INVALID_PARAMETER));
    u16 line[262];
    u32 n = 0, root = 0, at = 0;
    if (path[0] && path[1] == ':') line[n++] = path[at++], line[n++] = path[at++];
    if (path[at] == '\\') line[n++] = path[at++];
    root = n;
    while (path[at]) {
        u32 k = 0;
        while (path[at + k] && path[at + k] != '\\') ++k;
        const bool more = path[at + k];
        const bool here = k == 1 && path[at] == '.', up = k == 2 && path[at] == '.' && path[at + 1] == '.';
        if (up) {
            if (n > root) --n;
            while (n > root && line[n - 1] != '\\') --n;
            if (!n) line[n++] = '\\', root = 1;
        } else if (!here) {
            if (n + k + 1 >= 260) return static_cast<i32>(gui::fail(206));
            for (u32 i = 0; i < k; ++i) line[n++] = path[at + i];
            if (more) line[n++] = '\\';
        }
        if ((here || up) && !more && n > root && line[n - 1] == '\\') --n;
        at += k + more;
    }
    if (!n) line[n++] = '\\';
    line[n] = 0;
    __builtin_memcpy(to, line, (n + 1) * 2ull);
    return 1;
}
W32(u16*) PathCombineW(u16* to, const u16* folder, const u16* file) {
    if (!to) return nullptr;
    if (!folder && !file) return *to = 0, nullptr;
    u16 line[262];
    u32 n = 0;
    const bool rooted = file && words::slash(file[0]) && !words::slash(file[1]);
    if (folder && (!file || rooted || PathIsRelativeW(file)))
        for (; folder[n] && n < 259 && !(rooted && n == 2); ++n) line[n] = folder[n];
    if (rooted && (n < 2 || line[1] != ':')) n = 0;
    if (n && file && *file && !rooted && !words::slash(line[n - 1])) line[n++] = '\\';
    for (u32 i = 0; file && file[i]; ++i) {
        if (n >= 259) return *to = 0, nullptr;
        line[n++] = file[i];
    }
    line[n] = 0;
    return PathCanonicalizeW(to, line) ? to : nullptr;
}
W32(u16*) PathGetArgsW(const u16* path) {
    bool quoted = false;
    for (; path && *path; ++path) {
        if (*path == ' ' && !quoted) return const_cast<u16*>(path + 1);
        quoted = quoted != (*path == '"');
    }
    return const_cast<u16*>(path);
}
W32(void) PathRemoveArgsW(u16* path) {
    u16* rest = PathGetArgsW(path);
    if (rest && *rest) rest[-1] = 0;
    else if (rest && rest > path && rest[-1] == ' ') rest[-1] = 0;
}
W32(i32) PathAppendW(u16* path, const u16* more) {
    while (more && words::slash(*more)) ++more;
    return path && more && PathCombineW(path, path, more) != nullptr;
}
W32(i32) PathFileExistsW(const u16* path) { return path && GetFileAttributesW(path) != 0xFFFFFFFFu; }
W32(i32) PathIsDirectoryW(const u16* path) {
    const u32 a = path ? GetFileAttributesW(path) : 0xFFFFFFFFu;
    return a != 0xFFFFFFFFu && a & 0x10 ? 0x10 : 0;
}
W32(void) PathQuoteSpacesW(u16* path) {
    const u32 n = gui::length_of(path);
    if (!path || !StrChrW(path, ' ') || n + 2 >= 260) return;
    __builtin_memmove(path + 1, path, n * 2ull);
    path[0] = path[n + 1] = '"';
    path[n + 2] = 0;
}
W32(void) PathUnquoteSpacesW(u16* path) {
    const u32 n = gui::length_of(path);
    if (n < 2 || path[0] != '"' || path[n - 1] != '"') return;
    __builtin_memmove(path, path + 1, (n - 2) * 2ull);
    path[n - 2] = 0;
}

W32(void*) ResolveDelayLoadedAPI(u8* image, const words::Delayed* d, void* failed, void*, uptr* slot, u32) {
    const u32 at = static_cast<u32>(slot - reinterpret_cast<uptr*>(image + d->addresses));
    uptr* module = reinterpret_cast<uptr*>(image + d->module);
    if (!*module) *module = LoadLibraryA(reinterpret_cast<const char*>(image + d->dll));
    const uptr word = reinterpret_cast<const uptr*>(image + d->names)[at];
    const char* name = word >> (sizeof(uptr) * 8 - 1) ? reinterpret_cast<const char*>(word & 0xFFFF) : reinterpret_cast<const char*>(image + word + 2);
    void* found = *module ? GetProcAddress(*module, name) : nullptr;
    if (!found && failed) found = reinterpret_cast<void*(PEHOST_WINAPI*)(const char*, const char*)>(failed)(reinterpret_cast<const char*>(image + d->dll), name);
    if (!found) return nullptr;
    u32 before = 0;
    if (VirtualProtect(slot, sizeof(*slot), 4, &before)) {
        *slot = reinterpret_cast<uptr>(found);
        (void)VirtualProtect(slot, sizeof(*slot), before, &before);
    }
    return found;
}
W32(void*) DelayLoadFailureHook(const char*, const char*) { return nullptr; }
W32(i32) IsTextUnicode(const u8* text, i32 bytes, i32* tests) {
    u32 zeros = 0;
    for (i32 i = 1; text && i < bytes; i += 2) zeros += text[i] == 0;
    const bool marked = text && bytes >= 2 && text[0] == 0xFF && text[1] == 0xFE;
    const bool turned = text && bytes >= 2 && text[0] == 0xFE && text[1] == 0xFF;
    const bool likely = text && bytes >= 2 && !(bytes & 1) && zeros * 4 > static_cast<u32>(bytes) / 2;
    const i32 found = (likely ? 2 : 0) | (marked ? 8 : 0) | (turned ? 0x80 : 0);
    const i32 asked = tests ? *tests : 0xF;
    if (tests) *tests = found & asked;
    return (found & asked & 0xF) != 0;
}

#undef CW32
#undef W32

}
