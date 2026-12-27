#pragma once
#include "scan.hpp"
#include "vcrt.hpp"

namespace pehost::msvcrt {

constexpr i32 MODE_APPEND = 0x0008;
constexpr u32 RAW_FILES = 64;
constexpr i32 RAW_BASE = static_cast<i32>(STREAMS);
constexpr i32 RANDOM_MOST = 0x7FFF;

struct RawFile {
    u64 handle;
    bool used;
    bool text;
    bool append;
    bool ended;
    u32 held;
};

struct ThreadLibrary {
    ucrt::Tm tm;
    char time_text[26];
    u32 seed;
    bool seeded;
};

inline RawFile g_raw_files[RAW_FILES];
inline ThreadLibrary g_thread_library[sync::MAX_SLOTS];
inline bool g_standard_binary[STANDARD_STREAMS];
inline RawFile g_typed;
inline i32 g_error_mode = 0;

inline ThreadLibrary& thread_library() { return g_thread_library[&sync::current() - sync::g_sync.slots]; }

inline void reset_library() {
    for (RawFile& f : g_raw_files) f = RawFile{};
    for (ThreadLibrary& t : g_thread_library) t = ThreadLibrary{};
    for (bool& b : g_standard_binary) b = false;
    g_typed = RawFile{};
    g_error_mode = 0;
    g_thread_exit = nullptr;
}

namespace detail {

struct Descriptor {
    u64 handle;
    bool known;
    RawFile* raw;
    Stream* stream;
};

inline Descriptor descriptor(i32 fd) {
    Descriptor d{ 0, false, nullptr, nullptr };
    if (fd == 0) d.handle = HANDLE_STDIN;
    else if (fd == 1) d.handle = HANDLE_STDOUT;
    else if (fd == 2) d.handle = HANDLE_STDERR;
    else if (fd > 0 && fd < RAW_BASE && g_streams[fd].used) {
        d.stream = &g_streams[fd];
        d.handle = d.stream->handle;
    } else if (fd >= RAW_BASE && fd < RAW_BASE + static_cast<i32>(RAW_FILES) && g_raw_files[fd - RAW_BASE].used) {
        d.raw = &g_raw_files[fd - RAW_BASE];
        d.handle = d.raw->handle;
    }
    d.known = d.handle != 0;
    if (!d.known) errno_ref() = ERR_BADF;
    return d;
}

inline i32 adopt(u64 handle, i32 flags) {
    sync::Stdio guard;
    for (u32 i = 0; i < RAW_FILES; ++i) {
        if (g_raw_files[i].used) continue;
        g_raw_files[i] = RawFile{ handle, true, (flags & MODE_TEXT) != 0, (flags & MODE_APPEND) != 0, false, 0 };
        return RAW_BASE + static_cast<i32>(i);
    }
    errno_ref() = ERR_MFILE;
    return -1;
}

inline i64 read_plain(u64 handle, char* to, u32 count) {
    u32 got = 0;
    if (win32::ReadFile(handle, to, count, &got, nullptr)) return got;
    if (win32::GetLastError() == ERROR_BROKEN_PIPE) return 0;
    errno_from_last();
    return -1;
}

inline i64 read_text(RawFile& f, char* to, u32 count) {
    while (!f.ended) {
        u32 have = 0;
        if (f.held) {
            to[have++] = static_cast<char>(f.held - 1);
            f.held = 0;
        }
        i64 got = have < count ? read_plain(f.handle, to + have, count - have) : 0;
        if (got < 0) return -1;
        have += static_cast<u32>(got);
        if (have == 0) return 0;
        u32 out = 0;
        for (u32 i = 0; i < have; ++i) {
            char c = to[i];
            if (c == 0x1A) {
                f.ended = true;
                break;
            }
            if (c == '\r') {
                char next;
                bool more = i + 1 < have;
                if (more) next = to[i + 1];
                else more = read_plain(f.handle, &next, 1) == 1;
                if (more && next == '\n') {
                    c = '\n';
                    ++i;
                } else if (more && i + 1 >= have) {
                    f.held = static_cast<u8>(next) + 1u;
                }
            }
            to[out++] = c;
        }
        if (out) return out;
    }
    return 0;
}

template <class C>
inline bool space(C c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

struct Parsed {
    u64 magnitude;
    bool minus;
    bool over;
};

template <class C>
inline Parsed parse_integer(const C* s, C** end, i32 base) {
    Parsed r{ 0, false, false };
    if (end) *end = const_cast<C*>(s);
    if (!s || base < 0 || base == 1 || base > 36) {
        errno_ref() = ERR_INVAL;
        return r;
    }
    const C* p = s;
    while (space(*p)) ++p;
    if (*p == '-' || *p == '+') r.minus = *p++ == '-';
    auto digit = [](C c) -> u32 {
        if (c >= '0' && c <= '9') return static_cast<u32>(c - '0');
        if (c >= 'a' && c <= 'z') return static_cast<u32>(c - 'a' + 10);
        if (c >= 'A' && c <= 'Z') return static_cast<u32>(c - 'A' + 10);
        return 99;
    };
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && digit(p[2]) < 16) {
        p += 2;
        base = 16;
    }
    if (base == 0) base = *p == '0' ? 8 : 10;
    const C* first = p;
    for (; digit(*p) < static_cast<u32>(base); ++p) {
        u64 next;
        if (__builtin_mul_overflow(r.magnitude, static_cast<u64>(base), &next) || __builtin_add_overflow(next, static_cast<u64>(digit(*p)), &next)) r.over = true;
        else r.magnitude = next;
    }
    if (p != first && end) *end = const_cast<C*>(p);
    return r;
}

template <class T, class C>
inline T to_signed(const C* s, C** end, i32 base) {
    Parsed r = parse_integer(s, end, base);
    constexpr u64 MOST = static_cast<u64>(static_cast<T>(~(1ull << (sizeof(T) * 8 - 1)) & (sizeof(T) == 8 ? ~0ull : 0xFFFFFFFFull)));
    u64 limit = MOST + (r.minus ? 1 : 0);
    if (r.over || r.magnitude > limit) {
        errno_ref() = ERR_RANGE;
        r.magnitude = limit;
    }
    return static_cast<T>(r.minus ? 0 - r.magnitude : r.magnitude);
}

template <class T, class C>
inline T to_unsigned(const C* s, C** end, i32 base) {
    Parsed r = parse_integer(s, end, base);
    constexpr u64 MOST = static_cast<T>(~0ull);
    if (r.over || r.magnitude > MOST) {
        errno_ref() = ERR_RANGE;
        return static_cast<T>(MOST);
    }
    return static_cast<T>(r.minus ? 0 - r.magnitude : r.magnitude);
}

inline i64 days_before(i64 year, i32 month, i32 day) {
    i64 y = month <= 2 ? year - 1 : year;
    i64 era = (y >= 0 ? y : y - 399) / 400;
    i64 of_era = y - era * 400;
    i64 of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    return era * 146097 + of_era * 365 + of_era / 4 - of_era / 100 + of_year - 719468;
}

constexpr i64 LAST_TIME = 32536850399;

inline bool split_time(i64 t, ucrt::Tm* out) {
    if (t < 0 || t > LAST_TIME) {
        errno_ref() = ERR_INVAL;
        for (u32 i = 0; i < sizeof(*out) / 4; ++i) reinterpret_cast<i32*>(out)[i] = -1;
        return false;
    }
    i64 days = t / 86400;
    i32 rest = static_cast<i32>(t % 86400);
    i64 z = days + 719468;
    i64 era = z / 146097;
    i64 of_era = z - era * 146097;
    i64 years = (of_era - of_era / 1460 + of_era / 36524 - of_era / 146096) / 365;
    i64 of_year = of_era - (365 * years + years / 4 - years / 100);
    i64 shifted = (5 * of_year + 2) / 153;
    i32 day = static_cast<i32>(of_year - (153 * shifted + 2) / 5 + 1);
    i32 month = static_cast<i32>(shifted < 10 ? shifted + 3 : shifted - 9);
    i64 year = years + era * 400 + (month <= 2 ? 1 : 0);
    *out = ucrt::Tm{ rest % 60, rest / 60 % 60, rest / 3600, day, month - 1, static_cast<i32>(year - 1900), static_cast<i32>((days + 4) % 7), static_cast<i32>(days - days_before(year, 1, 1)), 0 };
    return true;
}

using Compare = i32(PEHOST_CDECL*)(const void*, const void*);

inline void swap_bytes(u8* a, u8* b, u64 size) {
    for (u64 i = 0; i < size; ++i) {
        u8 t = a[i];
        a[i] = b[i];
        b[i] = t;
    }
}

inline void sift(u8* base, u64 root, u64 count, u64 size, Compare compare) {
    for (;;) {
        u64 child = 2 * root + 1;
        if (child >= count) return;
        if (child + 1 < count && compare(base + child * size, base + (child + 1) * size) < 0) ++child;
        if (compare(base + root * size, base + child * size) >= 0) return;
        swap_bytes(base + root * size, base + child * size, size);
        root = child;
    }
}

constexpr precise::Pair LN10{ 0x1.26bb1bbb55516p+1, -0x1.f48ad494ea3e9p-53 };

inline double log_in(double x, const precise::Pair* base, precise::Fault* fault) {
    if (precise::is_nan(x)) return x + x;
    if (x == 0) {
        *fault = precise::Fault::Pole;
        return -precise::infinite();
    }
    if (x < 0) {
        *fault = precise::Fault::Domain;
        return precise::not_a_number();
    }
    if (precise::is_infinite(x)) return x;
    if (x == 1) return 0;
    precise::Pair l = precise::logarithm({ x, 0 });
    return base ? precise::over(l, *base).hi : l.hi;
}

enum class Toward { Down, Up, Zero, Nearest };

template <class F, class U, u32 FRACTION, u32 BIAS>
inline F to_integer(F x, Toward how) {
    U b;
    __builtin_memcpy(&b, &x, sizeof(b));
    constexpr U SIGN = static_cast<U>(1) << (sizeof(U) * 8 - 1);
    bool minus = (b & SIGN) != 0;
    i32 exponent = static_cast<i32>((b & ~SIGN) >> FRACTION) - static_cast<i32>(BIAS);
    if (exponent >= static_cast<i32>(FRACTION)) return x + (x != x ? x : 0);
    if ((b & ~SIGN) == 0) return x;
    U one = static_cast<U>(BIAS) << FRACTION;
    if (exponent < 0) {
        bool away = how == Toward::Nearest ? exponent == -1 : how == Toward::Up ? !minus : how == Toward::Down ? minus : false;
        b = (minus ? SIGN : 0) | (away ? one : 0);
    } else {
        U unit = static_cast<U>(1) << (FRACTION - static_cast<u32>(exponent));
        U rest = b & (unit - 1);
        bool away = rest && (how == Toward::Nearest ? rest >= unit / 2 : how == Toward::Up ? !minus : how == Toward::Down ? minus : false);
        b -= rest;
        if (away) b += unit;
    }
    __builtin_memcpy(&x, &b, sizeof(b));
    return x;
}

inline double whole(double x, Toward how) { return to_integer<double, u64, 52, 1023>(x, how); }
inline float whole(float x, Toward how) { return to_integer<float, u32, 23, 127>(x, how); }

}

PEHOST_CDECL inline i32 _fileno(File* fp) {
    if (!fp || detail::index_of(fp) < 0) {
        errno_ref() = fp ? ERR_BADF : ERR_INVAL;
        return -1;
    }
    return fp->file;
}

PEHOST_CDECL inline i64 _get_osfhandle(i32 fd) {
    detail::Descriptor d = detail::descriptor(fd);
    return d.known ? static_cast<i64>(d.handle) : -1;
}

PEHOST_CDECL inline i32 _open_osfhandle(i64 handle, i32 flags) {
    if (win32::GetFileType(static_cast<u64>(handle)) == 0) {
        errno_ref() = ERR_BADF;
        return -1;
    }
    return detail::adopt(static_cast<u64>(handle), flags);
}

PEHOST_CDECL inline i32 _close(i32 fd) {
    detail::Descriptor d = detail::descriptor(fd);
    if (!d.known) return -1;
    if (fd < static_cast<i32>(STANDARD_STREAMS)) return 0;
    if (d.raw) *d.raw = RawFile{};
    if (d.stream) d.stream->handle = 0;
    if (win32::CloseHandle(d.handle)) return 0;
    errno_from_last();
    return -1;
}

PEHOST_CDECL inline i32 _read(i32 fd, void* to, u32 count) {
    detail::Descriptor d = detail::descriptor(fd);
    if (!d.known) return -1;
    if (count > 0x7FFFFFFF || (!to && count)) {
        errno_ref() = ERR_INVAL;
        return -1;
    }
    if (count == 0) return 0;
    char* at = static_cast<char*>(to);
    if (fd == 0 && !d.raw && !g_standard_binary[0]) {
        g_typed.handle = d.handle;
        g_typed.text = true;
        return static_cast<i32>(detail::read_text(g_typed, at, count));
    }
    return static_cast<i32>(d.raw && d.raw->text ? detail::read_text(*d.raw, at, count) : detail::read_plain(d.handle, at, count));
}

PEHOST_CDECL inline i32 _write(i32 fd, const void* from, u32 count) {
    detail::Descriptor d = detail::descriptor(fd);
    if (!d.known) return -1;
    if (count > 0x7FFFFFFF || (!from && count)) {
        errno_ref() = ERR_INVAL;
        return -1;
    }
    const char* at = static_cast<const char*>(from);
    if (fd == 1 || fd == 2) {
        if (detail::console_write(static_cast<u32>(fd), at, count)) return static_cast<i32>(count);
        errno_ref() = ERR_BADF;
        return -1;
    }
    if (d.raw && d.raw->append) win32::SetFilePointerEx(d.handle, 0, nullptr, 2);
    u32 done = 0;
    while (done < count) {
        u32 piece = count - done;
        bool newline = false;
        if (d.raw && d.raw->text) {
            piece = 0;
            while (done + piece < count && at[done + piece] != '\n') ++piece;
            newline = done + piece < count;
        }
        u32 wrote = 0;
        bool ok = piece == 0 || (win32::WriteFile(d.handle, at + done, piece, &wrote, nullptr) && wrote == piece);
        done += wrote;
        u32 pair = 0;
        if (ok && newline) {
            ok = win32::WriteFile(d.handle, "\r\n", 2, &pair, nullptr) && pair == 2;
            if (ok) ++done;
        }
        if (!ok) {
            if (done) return static_cast<i32>(done);
            errno_from_last();
            return -1;
        }
    }
    return static_cast<i32>(count);
}

PEHOST_CDECL inline i64 _lseeki64(i32 fd, i64 offset, i32 whence) {
    detail::Descriptor d = detail::descriptor(fd);
    if (!d.known) return -1;
    i64 at = 0;
    if (whence < 0 || whence > 2 || !win32::SetFilePointerEx(d.handle, offset, &at, static_cast<u32>(whence))) {
        if (whence < 0 || whence > 2) errno_ref() = ERR_INVAL;
        else errno_from_last();
        return -1;
    }
    if (d.raw) {
        d.raw->ended = false;
        d.raw->held = 0;
    }
    return at;
}

PEHOST_CDECL inline i32 _lseek(i32 fd, i32 offset, i32 whence) {
    i64 r = _lseeki64(fd, offset, whence);
    if (r <= 0x7FFFFFFF) return static_cast<i32>(r);
    errno_ref() = ERR_INVAL;
    return -1;
}

PEHOST_CDECL inline i32 _isatty(i32 fd) {
    detail::Descriptor d = detail::descriptor(fd);
    return d.known && win32::GetFileType(d.handle) == 2 ? 64 : 0;
}

PEHOST_CDECL inline i32 _setmode(i32 fd, i32 mode) {
    detail::Descriptor d = detail::descriptor(fd);
    if (!d.known) return -1;
    if (mode != MODE_TEXT && mode != MODE_BINARY) {
        errno_ref() = ERR_INVAL;
        return -1;
    }
    bool text = d.raw ? d.raw->text : d.stream ? d.stream->text : !g_standard_binary[fd];
    if (d.raw) d.raw->text = mode == MODE_TEXT;
    else if (d.stream) d.stream->text = mode == MODE_TEXT;
    else g_standard_binary[fd] = mode == MODE_BINARY;
    return text ? MODE_TEXT : MODE_BINARY;
}

PEHOST_CDECL inline i32 strtol(const char* s, char** end, i32 base) { return detail::to_signed<i32>(s, end, base); }
PEHOST_CDECL inline u32 strtoul(const char* s, char** end, i32 base) { return detail::to_unsigned<u32>(s, end, base); }
PEHOST_CDECL inline i64 strtoll(const char* s, char** end, i32 base) { return detail::to_signed<i64>(s, end, base); }
PEHOST_CDECL inline u64 strtoull(const char* s, char** end, i32 base) { return detail::to_unsigned<u64>(s, end, base); }
PEHOST_CDECL inline i32 wcstol(const u16* s, u16** end, i32 base) { return detail::to_signed<i32>(s, end, base); }
PEHOST_CDECL inline u32 wcstoul(const u16* s, u16** end, i32 base) { return detail::to_unsigned<u32>(s, end, base); }
PEHOST_CDECL inline i64 wcstoll(const u16* s, u16** end, i32 base) { return detail::to_signed<i64>(s, end, base); }
PEHOST_CDECL inline u64 wcstoull(const u16* s, u16** end, i32 base) { return detail::to_unsigned<u64>(s, end, base); }
PEHOST_CDECL inline i32 atoi(const char* s) { return detail::to_signed<i32>(s, static_cast<char**>(nullptr), 10); }
PEHOST_CDECL inline i64 _atoi64(const char* s) { return detail::to_signed<i64>(s, static_cast<char**>(nullptr), 10); }

PEHOST_CDECL inline i32 isalpha(i32 c) { return isupper(c) || islower(c); }
PEHOST_CDECL inline i32 isdigit(i32 c) { return c >= '0' && c <= '9'; }
PEHOST_CDECL inline i32 isalnum(i32 c) { return isalpha(c) || isdigit(c); }
PEHOST_CDECL inline i32 isxdigit(i32 c) { return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
PEHOST_CDECL inline i32 iscntrl(i32 c) { return (c >= 0 && c < 32) || c == 127; }
PEHOST_CDECL inline i32 isprint(i32 c) { return c >= 32 && c < 127; }
PEHOST_CDECL inline i32 isgraph(i32 c) { return c > 32 && c < 127; }
PEHOST_CDECL inline i32 ispunct(i32 c) { return isgraph(c) && !isalnum(c); }
PEHOST_CDECL inline i32 toupper(i32 c) { return islower(c) ? c - 32 : c; }

PEHOST_CDECL inline uptr strnlen(const char* s, uptr most) {
    u64 n = 0;
    while (n < most && s[n]) ++n;
    return n;
}

PEHOST_CDECL inline uptr mbrtowc(u16* out, const char* s, uptr count, void*) {
    if (!s) return 0;
    if (count == 0) return static_cast<uptr>(-2);
    u8 c = static_cast<u8>(*s);
    if (out) *out = c;
    return c ? 1 : 0;
}

PEHOST_CDECL inline uptr mbsrtowcs(u16* out, const char** source, uptr count, void*) {
    if (!source || !*source) return 0;
    const u8* s = reinterpret_cast<const u8*>(*source);
    uptr n = 0;
    while (s[n] && (!out || n < count)) {
        if (out) out[n] = s[n];
        ++n;
    }
    if (out) {
        if (n < count) out[n] = 0;
        *source = n < count ? nullptr : *source + n;
    }
    return n;
}

PEHOST_CDECL inline uptr wcrtomb(char* out, u16 c, void*) {
    if (!out) return 1;
    if (c > 0xFF) {
        errno_ref() = ERR_ILSEQ;
        return static_cast<uptr>(-1);
    }
    *out = static_cast<char>(c);
    return 1;
}

PEHOST_CDECL inline i32 btowc(i32 c) { return c == -1 ? 0xFFFF : static_cast<u8>(c); }
PEHOST_CDECL inline i32 wctob(u16 c) { return c <= 0xFF ? static_cast<i8>(static_cast<u8>(c)) : -1; }

PEHOST_CDECL inline void qsort(void* raw, uptr count, uptr size, void* order) {
    if (count < 2 || size == 0) return;
    if (!raw || !order) {
        errno_ref() = ERR_INVAL;
        return;
    }
    u8* base = static_cast<u8*>(raw);
    detail::Compare compare = reinterpret_cast<detail::Compare>(order);
    for (u64 i = count / 2; i > 0; --i) detail::sift(base, i - 1, count, size, compare);
    for (u64 last = count - 1; last > 0; --last) {
        detail::swap_bytes(base, base + last * size, size);
        detail::sift(base, 0, last, size, compare);
    }
}

PEHOST_CDECL inline void* bsearch(const void* key, const void* raw, uptr count, uptr size, void* order) {
    const u8* base = static_cast<const u8*>(raw);
    detail::Compare compare = reinterpret_cast<detail::Compare>(order);
    u64 low = 0;
    u64 high = count;
    while (low < high) {
        u64 middle = low + (high - low) / 2;
        i32 r = compare(key, base + middle * size);
        if (r == 0) return const_cast<u8*>(base + middle * size);
        if (r < 0) high = middle;
        else low = middle + 1;
    }
    return nullptr;
}

PEHOST_CDECL inline void srand(u32 seed) {
    thread_library().seed = seed;
    thread_library().seeded = true;
}

PEHOST_CDECL inline i32 rand() {
    ThreadLibrary& t = thread_library();
    if (!t.seeded) srand(1);
    t.seed = t.seed * 214013u + 2531011u;
    return static_cast<i32>(t.seed >> 16) & RANDOM_MOST;
}

PEHOST_CDECL inline i64 _time64(i64* out) {
    u32 now[2] = { 0, 0 };
    win32::GetSystemTimeAsFileTime(now);
    u64 ticks = now[0] | (static_cast<u64>(now[1]) << 32);
    constexpr u64 EPOCH = 116444736000000000ull;
    i64 t = ticks >= EPOCH ? static_cast<i64>((ticks - EPOCH) / 10000000) : -1;
    if (out) *out = t;
    return t;
}

PEHOST_CDECL inline i32 _gmtime64_s(ucrt::Tm* out, const i64* t) {
    if (!out || !t) {
        errno_ref() = ERR_INVAL;
        return ERR_INVAL;
    }
    return detail::split_time(*t, out) ? 0 : ERR_INVAL;
}

PEHOST_CDECL inline i32 _localtime64_s(ucrt::Tm* out, const i64* t) { return _gmtime64_s(out, t); }

PEHOST_CDECL inline ucrt::Tm* _gmtime64(const i64* t) {
    ucrt::Tm* out = &thread_library().tm;
    return _gmtime64_s(out, t) == 0 ? out : nullptr;
}

PEHOST_CDECL inline ucrt::Tm* _localtime64(const i64* t) { return _gmtime64(t); }

PEHOST_CDECL inline i64 _mktime64(ucrt::Tm* t) {
    if (!t) {
        errno_ref() = ERR_INVAL;
        return -1;
    }
    i64 months = static_cast<i64>(t->year) * 12 + t->mon;
    i64 year = months >= 0 ? months / 12 : -((11 - months) / 12);
    i32 month = static_cast<i32>(months - year * 12);
    i64 days = detail::days_before(year + 1900, month + 1, 1) + t->mday - 1;
    i64 at = days * 86400 + static_cast<i64>(t->hour) * 3600 + static_cast<i64>(t->min) * 60 + t->sec;
    ucrt::Tm fixed;
    if (at < 0 || !detail::split_time(at, &fixed)) {
        errno_ref() = ERR_INVAL;
        return -1;
    }
    *t = fixed;
    return at;
}

PEHOST_CDECL inline double _difftime64(i64 end, i64 start) { return static_cast<double>(end - start); }

PEHOST_CDECL inline i32 clock() {
    u64 now = win32::GetTickCount64();
    static u64 first = now;
    return static_cast<i32>(now - first);
}

PEHOST_CDECL inline double ceil(double x) { return detail::whole(x, detail::Toward::Up); }
PEHOST_CDECL inline float ceilf(float x) { return detail::whole(x, detail::Toward::Up); }
PEHOST_CDECL inline double floor(double x) { return detail::whole(x, detail::Toward::Down); }
PEHOST_CDECL inline float floorf(float x) { return detail::whole(x, detail::Toward::Down); }
PEHOST_CDECL inline double trunc(double x) { return detail::whole(x, detail::Toward::Zero); }
PEHOST_CDECL inline double round(double x) { return detail::whole(x, detail::Toward::Nearest); }

PEHOST_CDECL inline double sqrt(double x) {
    if (x < 0) errno_ref() = ERR_DOM;
    double r;
    asm("sqrtsd %1, %0" : "=x"(r) : "x"(x));
    return r;
}

PEHOST_CDECL inline double fmod(double x, double y) {
    using namespace precise;
    if (is_nan(x) || is_nan(y)) return x + y;
    if (is_infinite(x) || y == 0) {
        errno_ref() = ERR_DOM;
        return not_a_number();
    }
    double a = magnitude(x), b = magnitude(y);
    if (a < b || is_infinite(b)) return x;
    auto split = [](double v, i32* exponent) {
        u64 bits = bits_of(v);
        i32 e = static_cast<i32>(bits >> 52);
        u64 m = bits & ((1ull << 52) - 1);
        if (e) m |= 1ull << 52;
        else e = 1;
        *exponent = e;
        return m;
    };
    i32 ea, eb;
    u64 ma = split(a, &ea), mb = split(b, &eb);
    ma %= mb;
    for (; ea > eb; --ea) {
        ma <<= 1;
        if (ma >= mb) ma -= mb;
    }
    if (ma == 0) return from_bits(bits_of(x) & (1ull << 63));
    while (eb > 1 && !(ma >> 52)) {
        ma <<= 1;
        --eb;
    }
    u64 bits = (ma >> 52) ? (static_cast<u64>(eb) << 52) | (ma & ((1ull << 52) - 1)) : ma;
    return from_bits(bits | (bits_of(x) & (1ull << 63)));
}

PEHOST_CDECL inline double log(double x) {
    precise::Fault fault = precise::Fault::None;
    double r = detail::log_in(x, nullptr, &fault);
    ucrt::detail::report(fault);
    return r;
}

PEHOST_CDECL inline double log10(double x) {
    precise::Fault fault = precise::Fault::None;
    double r = detail::log_in(x, &detail::LN10, &fault);
    ucrt::detail::report(fault);
    return r;
}

PEHOST_CDECL inline double log2(double x) {
    precise::Fault fault = precise::Fault::None;
    double r = detail::log_in(x, &precise::LN2, &fault);
    ucrt::detail::report(fault);
    return r;
}

PEHOST_CDECL inline double exp(double x) {
    if (precise::is_nan(x)) return x + x;
    if (precise::is_infinite(x)) return x > 0 ? x : 0;
    if (precise::magnitude(x) < 0x1p-60) return 1 + x;
    precise::Fault fault = precise::Fault::None;
    double r = precise::exponential({ x, 0 }, &fault);
    ucrt::detail::report(fault);
    return r;
}

PEHOST_CDECL inline void* _aligned_malloc(uptr bytes, uptr alignment) {
    if (alignment == 0 || (alignment & (alignment - 1))) {
        errno_ref() = ERR_INVAL;
        return nullptr;
    }
    if (alignment < 8) alignment = 8;
    u64 total;
    if (__builtin_add_overflow(bytes, alignment + 8, &total)) {
        errno_ref() = ERR_NOMEM;
        return nullptr;
    }
    u8* raw = static_cast<u8*>(malloc(total));
    if (!raw) return nullptr;
    u64 at = (reinterpret_cast<u64>(raw) + 8 + alignment - 1) & ~(alignment - 1);
    reinterpret_cast<void**>(at)[-1] = raw;
    return reinterpret_cast<void*>(at);
}

PEHOST_CDECL inline void _aligned_free(void* p) {
    if (p) free(static_cast<void**>(p)[-1]);
}

PEHOST_CDECL inline u32 _set_abort_behavior(u32 flags, u32 mask) {
    u32 old = g_abort_behavior;
    g_abort_behavior = (old & ~mask) | (flags & mask & 3);
    return old;
}

PEHOST_CDECL inline i32 _set_error_mode(i32 mode) {
    if (mode < 0 || mode > 3) {
        errno_ref() = ERR_INVAL;
        return -1;
    }
    i32 old = g_error_mode;
    if (mode != 3) g_error_mode = mode;
    return old;
}

PEHOST_CDECL inline void _register_thread_local_exe_atexit_callback(void* callback) { g_thread_exit = callback; }

inline const ImportTable* library_table() {
#define PEHOST_BOTH(name) { "ucrtbase.dll", #name, reinterpret_cast<void*>(&msvcrt::name) }, { "msvcrt.dll", #name, reinterpret_cast<void*>(&msvcrt::name) }
#define PEHOST_NEW(name) { "ucrtbase.dll", #name, reinterpret_cast<void*>(&msvcrt::name) }
    static const Import items[] = {
        { "msvcrt.dll", "sscanf", reinterpret_cast<void*>(&msvcrt::sscanf) }, { "msvcrt.dll", "fscanf", reinterpret_cast<void*>(&msvcrt::fscanf) }, { "msvcrt.dll", "scanf", reinterpret_cast<void*>(&msvcrt::scanf) },
        PEHOST_BOTH(_fileno), PEHOST_BOTH(_get_osfhandle), PEHOST_BOTH(_open_osfhandle), PEHOST_BOTH(_close), PEHOST_BOTH(_read), PEHOST_BOTH(_write),
        PEHOST_BOTH(_lseek), PEHOST_BOTH(_lseeki64), PEHOST_BOTH(_isatty), PEHOST_BOTH(_setmode), PEHOST_BOTH(strtol), PEHOST_BOTH(strtoul),
        PEHOST_NEW(strtoll), PEHOST_NEW(strtoull), PEHOST_BOTH(wcstol), PEHOST_BOTH(wcstoul), PEHOST_NEW(wcstoll), PEHOST_NEW(wcstoull),
        PEHOST_BOTH(atoi), PEHOST_BOTH(_atoi64), PEHOST_BOTH(isalpha), PEHOST_BOTH(isdigit), PEHOST_BOTH(isalnum), PEHOST_BOTH(isxdigit),
        PEHOST_BOTH(iscntrl), PEHOST_BOTH(isprint), PEHOST_BOTH(isgraph), PEHOST_BOTH(ispunct), PEHOST_BOTH(toupper), PEHOST_BOTH(strnlen),
        PEHOST_BOTH(mbrtowc), PEHOST_BOTH(mbsrtowcs), PEHOST_BOTH(_strdup), PEHOST_BOTH(_assert), PEHOST_BOTH(wcrtomb), PEHOST_BOTH(btowc), PEHOST_BOTH(wctob), PEHOST_BOTH(qsort), PEHOST_BOTH(bsearch),
        PEHOST_BOTH(srand), PEHOST_BOTH(rand), PEHOST_BOTH(_time64), PEHOST_BOTH(_gmtime64_s), PEHOST_BOTH(_localtime64_s), PEHOST_BOTH(_gmtime64),
        PEHOST_BOTH(_localtime64), PEHOST_BOTH(_mktime64), PEHOST_BOTH(_difftime64), PEHOST_BOTH(clock), PEHOST_BOTH(ceil), PEHOST_BOTH(ceilf),
        PEHOST_BOTH(floor), PEHOST_BOTH(floorf), PEHOST_NEW(trunc), PEHOST_NEW(round), PEHOST_BOTH(sqrt), PEHOST_BOTH(fmod), PEHOST_BOTH(log),
        PEHOST_BOTH(log10), PEHOST_NEW(log2), PEHOST_BOTH(exp), PEHOST_BOTH(_aligned_malloc), PEHOST_BOTH(_aligned_free),
        PEHOST_BOTH(_set_abort_behavior), PEHOST_BOTH(_set_error_mode), PEHOST_NEW(_register_thread_local_exe_atexit_callback),
        { "ucrtbase.dll", "atol", reinterpret_cast<void*>(&msvcrt::atoi) }, { "msvcrt.dll", "atol", reinterpret_cast<void*>(&msvcrt::atoi) },
        { "ucrtbase.dll", "atoll", reinterpret_cast<void*>(&msvcrt::_atoi64) },
        { "ucrtbase.dll", "memchr", reinterpret_cast<void*>(&vcrt::memchr) }, { "msvcrt.dll", "memchr", reinterpret_cast<void*>(&vcrt::memchr) },
        { "ucrtbase.dll", "wcschr", reinterpret_cast<void*>(&vcrt::wcschr) }, { "ucrtbase.dll", "wcsrchr", reinterpret_cast<void*>(&vcrt::wcsrchr) },
        { "ucrtbase.dll", "wcsstr", reinterpret_cast<void*>(&vcrt::wcsstr) }, { "msvcrt.dll", "wcsstr", reinterpret_cast<void*>(&vcrt::wcsstr) },
        { "msvcrt.dll", "wcschr", reinterpret_cast<void*>(&vcrt::wcschr) }, { "msvcrt.dll", "wcsrchr", reinterpret_cast<void*>(&vcrt::wcsrchr) },
        { "ucrtbase.dll", "longjmp", reinterpret_cast<void*>(&msvcrt::longjmp) },
        { "ucrtbase.dll", "__intrinsic_setjmp", reinterpret_cast<void*>(&SetJumpEntry) }, { "ucrtbase.dll", "__intrinsic_setjmpex", reinterpret_cast<void*>(&SetJumpEntry) },
        PEHOST_ENTRY("ucrtbase.dll", _CxxThrowException),
        { "ucrtbase.dll", "__CxxFrameHandler3", PEHOST_CXX_FRAME },
#ifdef __i386__
        PEHOST_FRAMES("ucrtbase.dll"),
#else
        { "ucrtbase.dll", "__CxxFrameHandler4", reinterpret_cast<void*>(&vcrt::__CxxFrameHandler4) },
#endif
    };
#undef PEHOST_BOTH
#undef PEHOST_NEW
    static const ImportTable table{ items, sizeof(items) / sizeof(items[0]), vcrt_table() };
    return &table;
}

}
