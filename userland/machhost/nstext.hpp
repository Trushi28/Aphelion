#pragma once
#include "nsobject.hpp"

#pragma GCC push_options
#pragma GCC optimize("O2")
namespace mach::oc {

/// Begins like the constant strings a compiler writes, so both kinds are read the same way. Our own hold 16-bit units.
struct Str : Object {
    u32 flags;
    u32 pad;
    void* data;
    u64 count;
    u64 room;
};
constexpr u32 NARROW = 0x7C8, WIDE = 0x7D0;
constexpr u64 NOT_FOUND = 0x7FFFFFFFFFFFFFFFull;

struct Data : Object {
    u8* at;
    u64 count;
    u64 room;
};
struct Array;
struct CharacterSet : Object {
    u32 bits[2048];
    bool beyond;

    bool has(u32 c) const { return c < 0x10000 ? (bits[c / 32] >> (c % 32) & 1) != 0 : beyond; }
    void put(u32 c) {
        if (c < 0x10000) bits[c / 32] |= 1u << (c % 32);
    }
};

MACH_KIND(NSString, NSObject, Str)
MACH_KIND(NSMutableString, NSString, Str)
MACH_KIND_AS(ConstantString, "__NSCFConstantString", &NSString, sizeof(Str))
MACH_KIND(NSData, NSObject, Data)
MACH_KIND(NSMutableData, NSData, Data)
MACH_KIND(NSCharacterSet, NSObject, CharacterSet)
MACH_KIND(NSMutableCharacterSet, NSCharacterSet, CharacterSet)

inline u16 unit(const Str* s, u64 i) { return s->flags == NARROW ? static_cast<const u8*>(s->data)[i] : static_cast<const u16*>(s->data)[i]; }
inline bool is_text(id o) { return o && is_a(o->isa, &NSString.plain); }
inline u64 length_of(const Str* s) { return s ? s->count : 0; }

inline void check_range(const Str* s, u64 at, u64 count, const char* where) {
    if (at > s->count || count > s->count - at) raise("NSRangeException", "-[NSString %s]: Range {%llu, %llu} out of bounds; string length %llu", where, at, count, s->count);
}

inline Str* new_text(Kind& k, u64 room) {
    Str* s = make<Str>(k);
    s->flags = WIDE;
    s->room = room;
    s->data = room ? malloc(room * 2) : nullptr;
    if (room && !s->data) List<u8>::refuse_memory();
    return s;
}
inline u16* units_of(Str* s) { return static_cast<u16*>(s->data); }

inline void copy_units(u16* to, const Str* s, u64 at, u64 count) {
    if (s->flags != NARROW) {
        if (count) memcpy(to, static_cast<const u16*>(s->data) + at, count * 2);
        return;
    }
    for (u64 i = 0; i < count; ++i) to[i] = static_cast<const u8*>(s->data)[at + i];
}

inline Str* cut(const Str* s, u64 at, u64 count, Kind& k = NSString) {
    Str* to = new_text(k, count);
    copy_units(units_of(to), s, at, count);
    to->count = count;
    return to;
}

inline void splice(Str* s, u64 at, u64 gone, const u16* fresh, u64 count) {
    const u64 all = s->count - gone + count;
    if (all > s->room) {
        const u64 room = most<u64>(all, s->room * 2 + 16);
        u16* bigger = static_cast<u16*>(malloc(room * 2));
        if (!bigger) List<u8>::refuse_memory();
        copy_units(bigger, s, 0, at);
        copy_units(bigger + at + count, s, at + gone, s->count - at - gone);
        if (count) memmove(bigger + at, fresh, count * 2);
        free(s->data);
        s->data = bigger;
        s->room = room;
    } else {
        u16* u = units_of(s);
        List<u16> own;
        if (count && fresh >= u && fresh < u + s->count) {
            own.reserve(count);
            memcpy(own.at, fresh, count * 2);
            fresh = own.at;
        }
        memmove(u + at + count, u + at + gone, (s->count - at - gone) * 2);
        if (count) memcpy(u + at, fresh, count * 2);
        own.drop();
    }
    s->count = all;
}
struct Units {
    List<u16> list;
    explicit Units(const Str* s) {
        if (!s) return;
        list.reserve(s->count + 1);
        copy_units(list.at, s, 0, s->count);
        list.count = s->count;
    }
    ~Units() { list.drop(); }
    Units(const Units&) = delete;
    Units& operator=(const Units&) = delete;
};
inline void append(Str* to, const Str* more) {
    if (!more) return;
    const Units u(more);
    splice(to, to->count, 0, u.list.at, u.list.count);
}

inline u32 next_letter(const u8* s, u64 n, u64* used) {
    const u8 a = s[0];
    *used = 1;
    if (a < 0x80) return a;
    const u32 more = a >= 0xF0 ? 3 : a >= 0xE0 ? 2 : a >= 0xC2 ? 1 : 0;
    if (!more || a > 0xF4 || n <= more) return ~0u;
    u32 c = a & (0x3F >> more);
    for (u32 i = 1; i <= more; ++i) {
        if ((s[i] & 0xC0) != 0x80) return ~0u;
        c = c << 6 | (s[i] & 0x3F);
    }
    if ((more == 2 && (c < 0x800 || (c >= 0xD800 && c < 0xE000))) || (more == 3 && (c < 0x10000 || c > 0x10FFFF))) return ~0u;
    *used = more + 1;
    return c;
}
inline u32 put_letter(u16* to, u32 c) {
    if (c < 0x10000) {
        to[0] = static_cast<u16>(c);
        return 1;
    }
    to[0] = static_cast<u16>(0xD800 + ((c - 0x10000) >> 10));
    to[1] = static_cast<u16>(0xDC00 + ((c - 0x10000) & 0x3FF));
    return 2;
}
inline u32 letter_at(const Str* s, u64 i, u64* used) {
    const u32 a = unit(s, i);
    *used = 1;
    if (a < 0xD800 || a >= 0xDC00 || i + 1 >= s->count) return a;
    const u32 b = unit(s, i + 1);
    if (b < 0xDC00 || b >= 0xE000) return a;
    *used = 2;
    return 0x10000 + ((a - 0xD800) << 10) + (b - 0xDC00);
}

/// Text in UTF-8; `strict` answers nothing for bytes that are not, as macOS does.
inline Str* read_utf8(const void* from, u64 bytes, bool strict, Kind& k = NSString) {
    const u8* s = static_cast<const u8*>(from);
    Str* to = new_text(k, bytes);
    u16* u = units_of(to);
    u64 n = 0;
    for (u64 i = 0; i < bytes;) {
        u64 used = 1;
        u32 c = next_letter(s + i, bytes - i, &used);
        if (c == ~0u) {
            if (strict) {
                release(to);
                return nullptr;
            }
            c = 0xFFFD;
        }
        n += put_letter(u + n, c);
        i += used;
    }
    to->count = n;
    return to;
}
inline Str* text(const char* s) { return later(read_utf8(s ? s : "", s ? strlen(s) : 0, false)); }

inline Data* new_data(const void* from, u64 count, Kind& k = NSData, u64 room = 0) {
    Data* d = make<Data>(k);
    d->room = most(count, room);
    d->at = static_cast<u8*>(malloc(d->room + 1));
    if (!d->at) List<u8>::refuse_memory();
    if (from && count) memcpy(d->at, from, count);
    else memset(d->at, 0, count);
    d->count = count;
    return d;
}
inline void data_room(Data* d, u64 count) {
    if (count <= d->room) return;
    d->room = most(count, d->room * 2);
    d->at = static_cast<u8*>(realloc(d->at, d->room + 1));
    if (!d->at) List<u8>::refuse_memory();
}

constexpr u64 ASCII = 1, UTF8 = 4, LATIN = 5, UTF16 = 10, WINDOWS = 12, MAC_ROMAN = 30, UTF16_BE = 0x90000100, UTF16_LE = 0x94000100, UTF32 = 0x8C000100;

inline Data* encoded(const Str* s, u64 how, u64 at, u64 count, bool lossy) {
    Data* d = new_data(nullptr, 0, NSMutableData, count * 3 + 4);
    const auto put = [&](u8 b) {
        data_room(d, d->count + 1);
        d->at[d->count++] = b;
    };
    if (how == UTF16) {
        put(0xFF);
        put(0xFE);
    }
    for (u64 i = at; i < at + count;) {
        if (how == UTF16 || how == UTF16_LE || how == UTF16_BE) {
            const u16 u = unit(s, i++);
            put(static_cast<u8>(how == UTF16_BE ? u >> 8 : u));
            put(static_cast<u8>(how == UTF16_BE ? u : u >> 8));
            continue;
        }
        u64 used = 1;
        u32 c = letter_at(s, i, &used);
        i += used;
        if (how == UTF8 || how == MAC_ROMAN) {
            if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
            if (c < 0x80) put(static_cast<u8>(c));
            else {
                const u32 more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
                put(static_cast<u8>((0xFF00 >> (more + 1)) | c >> (6 * more)));
                for (u32 k = more; k-- > 0;) put(static_cast<u8>(0x80 | (c >> (6 * k) & 0x3F)));
            }
        } else if (how == UTF32) {
            for (u32 k = 0; k < 4; ++k) put(static_cast<u8>(c >> (8 * k)));
        } else {
            const u32 limit = how == ASCII ? 0x80 : 0x100;
            if (c >= limit && !lossy) {
                release(d);
                return nullptr;
            }
            put(static_cast<u8>(c < limit ? c : '?'));
        }
    }
    d->at[d->count] = 0;
    return d;
}
inline const char* bytes_of(const Str* s) { return s ? reinterpret_cast<const char*>(later(encoded(s, UTF8, 0, s->count, true))->at) : nullptr; }

inline Str* decoded(const u8* b, u64 n, u64 how, Kind& k = NSString) {
    if (how == UTF8 || how == MAC_ROMAN) return read_utf8(b, n, how == UTF8, k);
    if (how == UTF16 || how == UTF16_LE || how == UTF16_BE) {
        bool big = how == UTF16_BE;
        if (how == UTF16 && n >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) || (b[0] == 0xFE && b[1] == 0xFF))) {
            big = b[0] == 0xFE;
            b += 2;
            n -= 2;
        }
        Str* s = new_text(k, n / 2);
        for (u64 i = 0; i < n / 2; ++i) units_of(s)[i] = static_cast<u16>(big ? b[2 * i] << 8 | b[2 * i + 1] : b[2 * i] | b[2 * i + 1] << 8);
        s->count = n / 2;
        return s;
    }
    Str* s = new_text(k, n);
    for (u64 i = 0; i < n; ++i) {
        if (how == ASCII && b[i] >= 0x80) {
            release(s);
            return nullptr;
        }
        units_of(s)[i] = b[i];
    }
    s->count = n;
    return s;
}

struct FormatSink {
    static constexpr bool UNITS = true;
    List<char> list;
    bool put(const char* s, u64 n) {
        list.reserve(list.count + n);
        memcpy(list.at + list.count, s, n);
        list.count += n;
        return true;
    }
    const char* object(u64 o, u64* n) {
        const Str* s = reinterpret_cast<const Str*>(description_of(reinterpret_cast<id>(o)));
        const char* t = s ? bytes_of(s) : "(null)";
        *n = strlen(t);
        return t;
    }
    const char* units(const u16* from, i64 most, u64* n) {
        u64 count = 0;
        while ((most < 0 || count < static_cast<u64>(most)) && from[count]) ++count;
        Str* s = later(new_text(NSString, count));
        memcpy(s->data, from, count * 2);
        s->count = count;
        const char* t = bytes_of(s);
        *n = strlen(t);
        return t;
    }
};
inline Str* format_list(const Str* f, VaList args, Kind& k = NSString) {
    FormatSink sink;
    PoolGuard pool;
    (void)fmt::format(sink, bytes_of(f), args);
    Str* s = read_utf8(sink.list.at, sink.list.count, false, k);
    sink.list.drop();
    return s;
}
inline Str* text_of(const char* f, ...) {
    VaList args;
    __builtin_va_start(args, f);
    FormatSink sink;
    (void)fmt::format(sink, f, args);
    __builtin_va_end(args);
    Str* s = later(read_utf8(sink.list.at, sink.list.count, false));
    sink.list.drop();
    return s;
}

inline u32 upper(u32 c) { return c < 0x80 ? (c >= 'a' && c <= 'z' ? c - 32 : c) : static_cast<u32>(wide_upper(static_cast<i32>(c))); }
inline u32 lower(u32 c) { return c < 0x80 ? (c >= 'A' && c <= 'Z' ? c + 32 : c) : static_cast<u32>(wide_lower(static_cast<i32>(c))); }
inline bool is_space(u32 c) { return c == ' ' || (c >= 9 && c <= 13) || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000; }

constexpr u64 ANY_CASE = 1, LITERAL = 2, BACKWARDS = 4, ANCHORED = 8, NUMERIC = 64, ANY_ACCENT = 128;

inline i64 compare(const Str* a, const Str* b, u64 how) {
    u64 i = 0, k = 0;
    const auto digit = [](u32 c) { return c >= '0' && c <= '9'; };
    while (i < a->count && k < b->count) {
        u32 x = unit(a, i), y = unit(b, k);
        if ((how & NUMERIC) && digit(x) && digit(y)) {
            while (i < a->count && unit(a, i) == '0') ++i;
            while (k < b->count && unit(b, k) == '0') ++k;
            u64 m = i, n = k;
            while (m < a->count && digit(unit(a, m))) ++m;
            while (n < b->count && digit(unit(b, n))) ++n;
            if (m - i != n - k) return m - i < n - k ? -1 : 1;
            for (; i < m; ++i, ++k)
                if (unit(a, i) != unit(b, k)) return unit(a, i) < unit(b, k) ? -1 : 1;
            continue;
        }
        if (how & ANY_CASE) {
            x = lower(x);
            y = lower(y);
        }
        if (x != y) return x < y ? -1 : 1;
        ++i;
        ++k;
    }
    return i < a->count ? 1 : k < b->count ? -1 : 0;
}
inline bool same(const Str* a, const Str* b) {
    if (a == b) return true;
    if (!a || !b || a->count != b->count) return false;
    if (a->flags != NARROW && b->flags != NARROW) return memcmp(a->data, b->data, a->count * 2) == 0;
    for (u64 i = 0; i < a->count; ++i)
        if (unit(a, i) != unit(b, i)) return false;
    return true;
}
inline bool same(const Str* a, const char* b) {
    const u64 n = strlen(b);
    if (!a || a->count != n) return false;
    for (u64 i = 0; i < n; ++i)
        if (unit(a, i) != static_cast<u8>(b[i])) return false;
    return true;
}
inline u64 hash_of(const Str* s) {
    u64 h = 14695981039346656037ull;
    for (u64 i = 0; i < s->count; ++i) h = (h ^ unit(s, i)) * 1099511628211ull;
    return h ^ h >> 29;
}

inline Range search(const Str* s, const Str* what, u64 how, Range in) {
    const u64 n = what->count;
    if (!n || n > in.count) return { NOT_FOUND, 0 };
    const auto fits = [&](u64 at) {
        for (u64 i = 0; i < n; ++i) {
            const u32 x = unit(s, at + i), y = unit(what, i);
            if (x != y && !((how & ANY_CASE) && lower(x) == lower(y))) return false;
        }
        return true;
    };
    const u64 last = in.at + in.count - n;
    if (how & ANCHORED) {
        const u64 at = how & BACKWARDS ? last : in.at;
        return fits(at) ? Range{ at, n } : Range{ NOT_FOUND, 0 };
    }
    if (how & BACKWARDS) {
        for (u64 at = last + 1; at-- > in.at;)
            if (fits(at)) return { at, n };
    } else {
        for (u64 at = in.at; at <= last; ++at)
            if (fits(at)) return { at, n };
    }
    return { NOT_FOUND, 0 };
}

inline u64 replace_all(Str* s, const Str* what, const Str* by, u64 how, Range in) {
    const Units fresh(by);
    u64 n = 0, at = in.at, end = in.at + in.count;
    while (at <= end) {
        const Range r = search(s, what, how & ~BACKWARDS, { at, end - at });
        if (r.at == NOT_FOUND) break;
        splice(s, r.at, r.count, fresh.list.at, fresh.list.count);
        at = r.at + fresh.list.count;
        end = end + fresh.list.count - r.count;
        ++n;
        if (how & ANCHORED) break;
    }
    return n;
}

inline Str* last_part(const Str* s) {
    u64 end = s->count;
    while (end > 1 && unit(s, end - 1) == '/') --end;
    u64 at = end;
    while (at && unit(s, at - 1) != '/') --at;
    if (at == end && end == 1) at = 0;
    return later(cut(s, at, end - at));
}
inline u64 point_of(const Str* s) {
    u64 end = s->count;
    while (end > 1 && unit(s, end - 1) == '/') --end;
    for (u64 i = end; i-- > 0;) {
        const u16 u = unit(s, i);
        if (u == '/') break;
        if (u == '.') return i == 0 || unit(s, i - 1) == '/' || i + 1 == end ? NOT_FOUND : i;
    }
    return NOT_FOUND;
}
inline Str* without_last(const Str* s) {
    u64 end = s->count;
    while (end > 1 && unit(s, end - 1) == '/') --end;
    while (end && unit(s, end - 1) != '/') --end;
    while (end > 1 && unit(s, end - 1) == '/') --end;
    return later(cut(s, 0, end));
}
inline Str* with_part(const Str* s, const Str* part) {
    Str* to = later(cut(s, 0, s->count, NSMutableString));
    while (to->count > 1 && unit(to, to->count - 1) == '/') --to->count;
    u64 from = 0;
    while (from < part->count && unit(part, from) == '/') ++from;
    const u16 slash = '/';
    if (to->count && unit(to, to->count - 1) != '/' && from < part->count) splice(to, to->count, 0, &slash, 1);
    append(to, later(cut(part, to->count ? from : 0, part->count - (to->count ? from : 0))));
    return to;
}

inline Str* cased(const Str* s, u32 how) {
    Str* to = new_text(NSString, s->count * 2 + 2);
    bool begins = true;
    for (u64 i = 0; i < s->count;) {
        u64 used = 1;
        const u32 c = letter_at(s, i, &used);
        i += used;
        if (how != 1 && c == 0xDF && !(how == 2 && !begins)) {
            to->count += put_letter(units_of(to) + to->count, 'S');
            to->count += put_letter(units_of(to) + to->count, how == 2 ? 's' : 'S');
            begins = false;
            continue;
        }
        const u32 now = how == 0 ? upper(c) : how == 1 ? lower(c) : begins ? upper(c) : lower(c);
        to->count += put_letter(units_of(to) + to->count, now);
        begins = is_space(c) || c == '-';
    }
    return later(to);
}

inline f64 number_in(const Str* s) {
    char b[64];
    u64 n = 0, i = 0;
    while (i < s->count && is_space(unit(s, i))) ++i;
    while (i < s->count && n < 63 && unit(s, i) < 128) b[n++] = static_cast<char>(unit(s, i++));
    b[n] = 0;
    if ((b[0] | 32) == 'n' || (b[0] | 32) == 'i' || (b[0] == '0' && (b[1] | 32) == 'x')) return 0;
    return strtod(b, nullptr);
}
inline i64 whole_in(const Str* s, i64 low, i64 high) {
    u64 i = 0;
    while (i < s->count && is_space(unit(s, i))) ++i;
    const bool minus = i < s->count && unit(s, i) == '-';
    if (i < s->count && (minus || unit(s, i) == '+')) ++i;
    __int128 v = 0;
    for (; i < s->count && unit(s, i) >= '0' && unit(s, i) <= '9'; ++i)
        if (v < static_cast<__int128>(1) << 66) v = v * 10 + unit(s, i) - '0';
    if (minus) v = -v;
    return v < low ? low : v > high ? high : static_cast<i64>(v);
}

bool read_whole(const char* path, List<u8>* to, i32* error);
bool write_whole(const char* path, const void* from, u64 bytes, bool safely, i32* error);
id file_error(i32 error, const Str* path, bool writes);
Array* new_array(id const* from, u64 count);
Str* path_of(id url);

inline CharacterSet* character_set(const char* which) {
    CharacterSet* s = later(make<CharacterSet>(NSCharacterSet));
    const auto fill = [&](auto f) {
        for (u32 c = 0; c < 0x10000; ++c)
            if (f(c)) s->put(c);
    };
    const auto digit = [](u32 c) { return c >= '0' && c <= '9'; };
    const auto letter = [](u32 c) { return (wide_type(c) & CT_ALPHA) != 0; };
    switch (which[0]) {
        case 'w': fill([&](u32 c) { return is_space(c) && (which[1] == 'n' || !((c >= 10 && c <= 13) || c == 0x85 || c == 0x2028 || c == 0x2029)); }); break;
        case 'n': fill([&](u32 c) { return (c >= 10 && c <= 13) || c == 0x85 || c == 0x2028 || c == 0x2029; }); break;
        case 'd': fill(digit); break;
        case 'l': fill(letter); break;
        case 'a': fill([&](u32 c) { return letter(c) || digit(c); }); break;
        case 'u': fill([&](u32 c) { return (wide_type(c) & CT_UPPER) != 0; }); break;
        case 'o': fill([&](u32 c) { return (wide_type(c) & CT_LOWER) != 0; }); break;
        case 'p': fill([&](u32 c) { return (wide_type(c) & CT_PUNCT) != 0 && !(c < 128 && strchr("$+<=>^`|~", static_cast<i32>(c)) && c); }); break;
        case 'c': fill([&](u32 c) { return c < 32 || (c >= 127 && c < 160); }); break;
        default: break;
    }
    return s;
}

inline Range search_set(const Str* s, const CharacterSet* set, u64 how, Range in) {
    for (u64 i = 0; i < in.count; ++i) {
        const u64 at = how & BACKWARDS ? in.at + in.count - 1 - i : in.at + i;
        if (set->has(unit(s, at))) return { at, 1 };
        if (how & ANCHORED) break;
    }
    return { NOT_FOUND, 0 };
}

template <class Each>
void each_line(const Str* s, Each each) {
    u64 from = 0;
    for (u64 i = 0; i <= s->count; ++i) {
        const u32 c = i < s->count ? unit(s, i) : 0;
        if (i < s->count && c != '\n' && c != '\r' && c != 0x2028 && c != 0x2029) continue;
        if (i == s->count && from == i) break;
        u64 end = i + (i < s->count);
        if (c == '\r' && end < s->count && unit(s, end) == '\n') ++end;
        if (!each(Range{ from, i - from }, Range{ from, end - from })) return;
        from = end;
        i = end - 1;
    }
}
inline Range line_range(const Str* s, Range of) {
    u64 a = of.at, b = of.at + of.count;
    while (a && unit(s, a - 1) != '\n') --a;
    if (b > of.at && unit(s, b - 1) == '\n') return { a, b - a };
    while (b < s->count && unit(s, b) != '\n') ++b;
    return { a, b - a + (b < s->count) };
}

inline id load_text(const Str* path, u64 how, id* error, Kind& k) {
    if (error) *error = nullptr;
    List<u8> bytes;
    i32 e = 0;
    if (!path || !read_whole(bytes_of(path), &bytes, &e)) {
        if (error) *error = file_error(e, path, false);
        return nullptr;
    }
    Str* s = decoded(bytes.at, bytes.count, how, k);
    bytes.drop();
    if (!s && error) *error = file_error(-1, path, false);
    return s;
}
inline bool store_text(const Str* s, const Str* path, bool safely, u64 how, id* error) {
    if (error) *error = nullptr;
    Data* d = later(encoded(s, how, 0, s->count, false));
    i32 e = -1;
    if (d && path && write_whole(bytes_of(path), d->at, d->count, safely, &e)) return true;
    if (error) *error = file_error(e, path, true);
    return false;
}

inline Kind& kind_for(id self) { return is_a(self->isa, &NSMutableString.plain) ? NSMutableString : NSString; }
/// `alloc` has already made an object, and the reader makes its own: this one takes over what that one holds.
inline id take_over(Str* self, Str* made) {
    if (!made) {
        release(self);
        return nullptr;
    }
    free(self->data);
    self->flags = made->flags;
    self->data = made->data;
    self->count = made->count;
    self->room = made->room;
    made->data = nullptr;
    made->count = 0;
    release(made);
    return self;
}

MACH_FILL(ConstantString) {
    c.on("retain", [](id self, SEL) -> id { return self; });
    c.on("release", [](id, SEL) {});
    c.on("autorelease", [](id self, SEL) -> id { return self; });
    c.on("retainCount", [](id, SEL) -> u64 { return ~0ull; });
}

MACH_FILL(NSString) {
    c.gone([](Str* s) { free(s->data); });
    c.at("string", [](Class c, SEL) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("init"))); });
    c.at("stringWithString:", [](Class c, SEL, Str* s) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithString:"), s)); });
    c.at("stringWithUTF8String:", [](Class c, SEL, const char* t) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithUTF8String:"), t)); });
    c.at("stringWithCString:encoding:", [](Class c, SEL, const char* t, u64 how) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithCString:encoding:"), t, how)); });
    c.at("stringWithCString:", [](Class c, SEL, const char* t) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithUTF8String:"), t)); });
    c.at("stringWithCharacters:length:", [](Class c, SEL, const u16* u, u64 n) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithCharacters:length:"), u, n)); });
    {
        struct Listed {
            static id run(Class k, SEL, Str* f, ...) {
                VaList args;
                __builtin_va_start(args, f);
                Str* s = format_list(f, args, is_a(k, &NSMutableString.plain) ? NSMutableString : NSString);
                __builtin_va_end(args);
                return later(s);
            }
        };
        add_method(c.kind.meta_facts, SEL_("stringWithFormat:"), "@@:@", reinterpret_cast<Imp>(&Listed::run));
    }
    {
        struct Listed {
            static id run(Class, SEL, Str* f, ...) {
                VaList args;
                __builtin_va_start(args, f);
                Str* s = format_list(f, args);
                __builtin_va_end(args);
                return later(s);
            }
        };
        add_method(c.kind.meta_facts, SEL_("localizedStringWithFormat:"), "@@:@", reinterpret_cast<Imp>(&Listed::run));
    }
    c.at("stringWithContentsOfFile:encoding:error:", [](Class c, SEL, Str* path, u64 how, id* error) -> id { return autorelease(load_text(path, how, error, is_a(c, &NSMutableString.plain) ? NSMutableString : NSString)); });
    c.at("stringWithContentsOfFile:usedEncoding:error:", [](Class, SEL, Str* path, u64* how, id* error) -> id {
        if (how) *how = UTF8;
        return autorelease(load_text(path, UTF8, error, NSString));
    });
    c.at("stringWithContentsOfFile:", [](Class, SEL, Str* path) -> id { return autorelease(load_text(path, UTF8, nullptr, NSString)); });
    c.at("stringWithContentsOfURL:encoding:error:", [](Class, SEL, id url, u64 how, id* error) -> id { return autorelease(load_text(path_of(url), how, error, NSString)); });
    c.at("defaultCStringEncoding", [](Class, SEL) -> u64 { return UTF8; });
    c.at("pathWithComponents:", [](Class, SEL, id parts) -> id {
        Str* all = later(new_text(NSMutableString, 16));
        const u64 n = send<u64>(parts, SEL_("count"));
        for (u64 i = 0; i < n; ++i) all = with_part(all, send<Str*>(parts, SEL_("objectAtIndex:"), i));
        return all;
    });

    c.on("init", [](id self, SEL) -> id {
        Str* s = static_cast<Str*>(self);
        s->flags = WIDE;
        return s;
    });
    c.on("initWithString:", [](Str* self, SEL, Str* s) -> id {
        if (!s) raise("NSInvalidArgumentException", "*** -[NSString initWithString:]: nil argument");
        return take_over(self, cut(s, 0, s->count));
    });
    c.on("initWithUTF8String:", [](Str* self, SEL, const char* t) -> id {
        if (!t) raise("NSInvalidArgumentException", "*** -[NSString initWithUTF8String:]: NULL cString");
        return take_over(self, read_utf8(t, strlen(t), true));
    });
    c.on("initWithCString:encoding:", [](Str* self, SEL, const char* t, u64 how) -> id { return take_over(self, t ? decoded(reinterpret_cast<const u8*>(t), strlen(t), how) : nullptr); });
    c.on("initWithBytes:length:encoding:", [](Str* self, SEL, const u8* b, u64 n, u64 how) -> id { return take_over(self, decoded(b, n, how)); });
    c.on("initWithBytesNoCopy:length:encoding:freeWhenDone:", [](Str* self, SEL, u8* b, u64 n, u64 how, bool frees) -> id {
        Str* s = decoded(b, n, how);
        if (frees) free(b);
        return take_over(self, s);
    });
    c.on("initWithData:encoding:", [](Str* self, SEL, Data* d, u64 how) -> id { return take_over(self, d ? decoded(d->at, d->count, how) : new_text(NSString, 0)); });
    c.on("initWithCharacters:length:", [](Str* self, SEL, const u16* u, u64 n) -> id {
        Str* s = new_text(NSString, n);
        memcpy(s->data, u, n * 2);
        s->count = n;
        return take_over(self, s);
    });
    {
        struct Listed {
            static id run(Str* self, SEL, Str* f, ...) {
                VaList args;
                __builtin_va_start(args, f);
                Str* s = format_list(f, args);
                __builtin_va_end(args);
                return take_over(self, s);
            }
        };
        add_method(c.kind.facts, SEL_("initWithFormat:"), "@@:@", reinterpret_cast<Imp>(&Listed::run));
    }
    {
        struct Listed {
            static id run(Str* self, SEL, Str* f, id place, ...) {
                VaList args;
                __builtin_va_start(args, place);
                Str* s = format_list(f, args);
                __builtin_va_end(args);
                return take_over(self, s);
            }
        };
        add_method(c.kind.facts, SEL_("initWithFormat:locale:"), "@@:@@", reinterpret_cast<Imp>(&Listed::run));
    }
    c.on("initWithFormat:locale:arguments:", [](Str* self, SEL, Str* f, id, __builtin_va_list args) -> id { return take_over(self, format_list(f, args)); });
    c.on("initWithFormat:arguments:", [](Str* self, SEL, Str* f, __builtin_va_list args) -> id { return take_over(self, format_list(f, args)); });
    c.on("initWithContentsOfFile:encoding:error:", [](Str* self, SEL, Str* path, u64 how, id* error) -> id { return take_over(self, static_cast<Str*>(load_text(path, how, error, NSString))); });
    c.on("initWithContentsOfURL:encoding:error:", [](Str* self, SEL, id url, u64 how, id* error) -> id { return take_over(self, static_cast<Str*>(load_text(path_of(url), how, error, NSString))); });
    c.on("copyWithZone:", [](Str* self, SEL, void*) -> id { return is_a(self->isa, &NSMutableString.plain) ? cut(self, 0, self->count) : retain(self); });
    c.on("mutableCopyWithZone:", [](Str* self, SEL, void*) -> id { return cut(self, 0, self->count, NSMutableString); });

    c.on("length", [](Str* self, SEL) -> u64 { return self->count; });
    c.on("characterAtIndex:", [](Str* self, SEL, u64 i) -> u16 {
        if (i >= self->count) raise("NSRangeException", "-[NSString characterAtIndex:]: Range or index out of bounds");
        return unit(self, i);
    });
    c.on("getCharacters:range:", [](Str* self, SEL, u16* to, Range r) {
        check_range(self, r.at, r.count, "getCharacters:range:");
        copy_units(to, self, r.at, r.count);
    });
    c.on("getCharacters:", [](Str* self, SEL, u16* to) { copy_units(to, self, 0, self->count); });
    c.on("UTF8String", [](Str* self, SEL) -> const char* { return bytes_of(self); });
    c.on("fileSystemRepresentation", [](Str* self, SEL) -> const char* { return bytes_of(self); });
    c.on("cStringUsingEncoding:", [](Str* self, SEL, u64 how) -> const char* {
        Data* d = later(encoded(self, how, 0, self->count, false));
        return d ? reinterpret_cast<const char*>(d->at) : nullptr;
    });
    c.on("getCString:maxLength:encoding:", [](Str* self, SEL, char* to, u64 room, u64 how) {
        Data* d = later(encoded(self, how, 0, self->count, false));
        if (!d || d->count >= room) return false;
        memcpy(to, d->at, d->count + 1);
        return true;
    });
    c.on("lengthOfBytesUsingEncoding:", [](Str* self, SEL, u64 how) -> u64 {
        Data* d = later(encoded(self, how, 0, self->count, false));
        return d ? d->count : 0;
    });
    c.on("maximumLengthOfBytesUsingEncoding:", [](Str* self, SEL, u64) -> u64 { return self->count * 4; });
    c.on("canBeConvertedToEncoding:", [](Str* self, SEL, u64 how) { return later(encoded(self, how, 0, self->count, false)) != nullptr; });
    c.on("dataUsingEncoding:", [](Str* self, SEL, u64 how) -> id { return later(encoded(self, how, 0, self->count, false)); });
    c.on("dataUsingEncoding:allowLossyConversion:", [](Str* self, SEL, u64 how, bool lossy) -> id { return later(encoded(self, how, 0, self->count, lossy)); });
    c.on("fastestEncoding", [](id, SEL) -> u64 { return UTF16; });
    c.on("smallestEncoding", [](id, SEL) -> u64 { return UTF8; });

    c.on("isEqual:", [](Str* self, SEL, id other) { return self == other || (is_text(other) && same(self, static_cast<Str*>(other))); });
    c.on("isEqualToString:", [](Str* self, SEL, Str* other) { return other && same(self, other); });
    c.on("hash", [](Str* self, SEL) -> u64 { return hash_of(self); });
    c.on("description", [](Str* self, SEL) -> id { return self; });
    c.on("debugDescription", [](Str* self, SEL) -> id { return self; });
    c.on("compare:", [](Str* self, SEL, Str* o) -> i64 { return o ? compare(self, o, 0) : 1; });
    c.on("compare:options:", [](Str* self, SEL, Str* o, u64 how) -> i64 { return o ? compare(self, o, how) : 1; });
    c.on("compare:options:range:", [](Str* self, SEL, Str* o, u64 how, Range r) -> i64 { return o ? compare(later(cut(self, r.at, r.count)), o, how) : 1; });
    c.on("caseInsensitiveCompare:", [](Str* self, SEL, Str* o) -> i64 { return o ? compare(self, o, ANY_CASE) : 1; });
    for (const char* n : { "localizedCompare:", "localizedCaseInsensitiveCompare:" })
        c.on(n, [](Str* self, SEL, Str* o) -> i64 {
            const i64 r = o ? compare(self, o, ANY_CASE) : 1;
            return r ? r : compare(self, o, 0);
        });
    c.on("localizedStandardCompare:", [](Str* self, SEL, Str* o) -> i64 {
        const i64 r = o ? compare(self, o, ANY_CASE | NUMERIC) : 1;
        return r ? r : compare(self, o, 0);
    });
    c.on("hasPrefix:", [](Str* self, SEL, Str* o) { return o && o->count && search(self, o, ANCHORED, { 0, self->count }).at != NOT_FOUND; });
    c.on("hasSuffix:", [](Str* self, SEL, Str* o) { return o && o->count && search(self, o, ANCHORED | BACKWARDS, { 0, self->count }).at != NOT_FOUND; });
    c.on("containsString:", [](Str* self, SEL, Str* o) { return o && search(self, o, 0, { 0, self->count }).at != NOT_FOUND; });
    for (const char* n : { "localizedCaseInsensitiveContainsString:", "localizedStandardContainsString:" })
        c.on(n, [](Str* self, SEL, Str* o) { return o && search(self, o, ANY_CASE, { 0, self->count }).at != NOT_FOUND; });
    c.on("rangeOfString:", [](Str* self, SEL, Str* o) -> Range { return search(self, o, 0, { 0, self->count }); });
    c.on("rangeOfString:options:", [](Str* self, SEL, Str* o, u64 how) -> Range { return search(self, o, how, { 0, self->count }); });
    c.on("rangeOfString:options:range:", [](Str* self, SEL, Str* o, u64 how, Range r) -> Range {
        check_range(self, r.at, r.count, "rangeOfString:options:range:locale:");
        return search(self, o, how, r);
    });
    c.on("rangeOfString:options:range:locale:", [](Str* self, SEL, Str* o, u64 how, Range r, id) -> Range {
        check_range(self, r.at, r.count, "rangeOfString:options:range:locale:");
        return search(self, o, how, r);
    });
    c.on("rangeOfCharacterFromSet:", [](Str* self, SEL, CharacterSet* s) -> Range { return search_set(self, s, 0, { 0, self->count }); });
    c.on("rangeOfCharacterFromSet:options:", [](Str* self, SEL, CharacterSet* s, u64 how) -> Range { return search_set(self, s, how, { 0, self->count }); });
    c.on("rangeOfCharacterFromSet:options:range:", [](Str* self, SEL, CharacterSet* s, u64 how, Range r) -> Range { return search_set(self, s, how, r); });
    c.on("rangeOfComposedCharacterSequenceAtIndex:", [](Str* self, SEL, u64 i) -> Range {
        check_range(self, i, 1, "rangeOfComposedCharacterSequenceAtIndex:");
        if (i && unit(self, i) >= 0xDC00 && unit(self, i) < 0xE000) --i;
        u64 used = 1;
        (void)letter_at(self, i, &used);
        return { i, used };
    });
    c.on("lineRangeForRange:", [](Str* self, SEL, Range r) -> Range { return line_range(self, r); });
    c.on("paragraphRangeForRange:", [](Str* self, SEL, Range r) -> Range { return line_range(self, r); });

    c.on("substringFromIndex:", [](Str* self, SEL, u64 i) -> id {
        check_range(self, i, 0, "substringFromIndex:");
        return later(cut(self, i, self->count - i));
    });
    c.on("substringToIndex:", [](Str* self, SEL, u64 i) -> id {
        check_range(self, 0, i, "substringToIndex:");
        return later(cut(self, 0, i));
    });
    c.on("substringWithRange:", [](Str* self, SEL, Range r) -> id {
        check_range(self, r.at, r.count, "substringWithRange:");
        return later(cut(self, r.at, r.count));
    });
    c.on("stringByAppendingString:", [](Str* self, SEL, Str* o) -> id {
        if (!o) raise("NSInvalidArgumentException", "*** -[%s stringByAppendingString:]: nil argument", class_name(self));
        Str* s = later(cut(self, 0, self->count, NSMutableString));
        append(s, o);
        return s;
    });
    {
        struct Listed {
            static id run(Str* self, SEL, Str* f, ...) {
                VaList args;
                __builtin_va_start(args, f);
                Str* more = later(format_list(f, args));
                __builtin_va_end(args);
                Str* s = later(cut(self, 0, self->count, NSMutableString));
                append(s, more);
                return s;
            }
        };
        add_method(c.kind.facts, SEL_("stringByAppendingFormat:"), "@@:@", reinterpret_cast<Imp>(&Listed::run));
    }
    c.on("componentsSeparatedByString:", [](Str* self, SEL, Str* by) -> id {
        List<id> parts;
        u64 at = 0;
        for (;;) {
            const Range r = search(self, by, 0, { at, self->count - at });
            const u64 end = r.at == NOT_FOUND ? self->count : r.at;
            parts.push(later(cut(self, at, end - at)));
            if (r.at == NOT_FOUND) break;
            at = end + r.count;
        }
        id all = reinterpret_cast<id>(new_array(parts.at, parts.count));
        parts.drop();
        return autorelease(all);
    });
    c.on("componentsSeparatedByCharactersInSet:", [](Str* self, SEL, CharacterSet* set) -> id {
        List<id> parts;
        u64 at = 0;
        for (u64 i = 0; i <= self->count; ++i) {
            if (i < self->count && !set->has(unit(self, i))) continue;
            parts.push(later(cut(self, at, i - at)));
            at = i + 1;
        }
        id all = reinterpret_cast<id>(new_array(parts.at, parts.count));
        parts.drop();
        return autorelease(all);
    });
    c.on("stringByTrimmingCharactersInSet:", [](Str* self, SEL, CharacterSet* set) -> id {
        u64 a = 0, b = self->count;
        while (a < b && set->has(unit(self, a))) ++a;
        while (b > a && set->has(unit(self, b - 1))) --b;
        return later(cut(self, a, b - a));
    });
    c.on("stringByReplacingOccurrencesOfString:withString:", [](Str* self, SEL, Str* what, Str* by) -> id {
        Str* s = later(cut(self, 0, self->count, NSMutableString));
        replace_all(s, what, by, 0, { 0, s->count });
        return s;
    });
    c.on("stringByReplacingOccurrencesOfString:withString:options:range:", [](Str* self, SEL, Str* what, Str* by, u64 how, Range r) -> id {
        Str* s = later(cut(self, 0, self->count, NSMutableString));
        replace_all(s, what, by, how, r);
        return s;
    });
    c.on("stringByReplacingCharactersInRange:withString:", [](Str* self, SEL, Range r, Str* by) -> id {
        check_range(self, r.at, r.count, "stringByReplacingCharactersInRange:withString:");
        Str* s = later(cut(self, 0, self->count, NSMutableString));
        const Units u(by);
        splice(s, r.at, r.count, u.list.at, u.list.count);
        return s;
    });
    c.on("stringByPaddingToLength:withString:startingAtIndex:", [](Str* self, SEL, u64 n, Str* with, u64 from) -> id {
        Str* s = later(cut(self, 0, least(n, self->count), NSMutableString));
        while (s->count < n && with->count) {
            const u16 u = unit(with, from++ % with->count);
            splice(s, s->count, 0, &u, 1);
        }
        return s;
    });
    for (const char* n : { "uppercaseString", "localizedUppercaseString" }) c.on(n, [](Str* self, SEL) -> id { return cased(self, 0); });
    for (const char* n : { "lowercaseString", "localizedLowercaseString" }) c.on(n, [](Str* self, SEL) -> id { return cased(self, 1); });
    for (const char* n : { "capitalizedString", "localizedCapitalizedString" }) c.on(n, [](Str* self, SEL) -> id { return cased(self, 2); });
    for (const char* n : { "precomposedStringWithCanonicalMapping", "decomposedStringWithCanonicalMapping" }) c.on(n, [](Str* self, SEL) -> id { return later(cut(self, 0, self->count)); });
    c.on("commonPrefixWithString:options:", [](Str* self, SEL, Str* o, u64 how) -> id {
        u64 n = 0;
        while (n < self->count && n < o->count && (unit(self, n) == unit(o, n) || ((how & ANY_CASE) && lower(unit(self, n)) == lower(unit(o, n))))) ++n;
        return later(cut(self, 0, n));
    });
    c.on("enumerateLinesUsingBlock:", [](Str* self, SEL, void* block) {
        each_line(self, [&](Range line, Range) {
            signed char stop = 0;
            call_block(block, static_cast<id>(later(cut(self, line.at, line.count))), &stop);
            return !stop;
        });
    });

    c.on("intValue", [](Str* self, SEL) -> i32 { return static_cast<i32>(whole_in(self, -0x7FFFFFFFll - 1, 0x7FFFFFFF)); });
    c.on("integerValue", [](Str* self, SEL) -> i64 { return whole_in(self, -0x7FFFFFFFFFFFFFFFll - 1, 0x7FFFFFFFFFFFFFFFll); });
    c.on("longLongValue", [](Str* self, SEL) -> i64 { return whole_in(self, -0x7FFFFFFFFFFFFFFFll - 1, 0x7FFFFFFFFFFFFFFFll); });
    c.on("doubleValue", [](Str* self, SEL) -> f64 { return number_in(self); });
    c.on("floatValue", [](Str* self, SEL) -> f32 { return static_cast<f32>(number_in(self)); });
    c.on("boolValue", [](Str* self, SEL) {
        u64 i = 0;
        while (i < self->count && is_space(unit(self, i))) ++i;
        if (i < self->count && (unit(self, i) == '-' || unit(self, i) == '+')) ++i;
        while (i < self->count && unit(self, i) == '0') ++i;
        const u32 u = i < self->count ? unit(self, i) : 0;
        return u == 'Y' || u == 'y' || u == 'T' || u == 't' || (u >= '1' && u <= '9');
    });

    c.on("lastPathComponent", [](Str* self, SEL) -> id { return last_part(self); });
    c.on("stringByDeletingLastPathComponent", [](Str* self, SEL) -> id { return without_last(self); });
    c.on("stringByAppendingPathComponent:", [](Str* self, SEL, Str* part) -> id { return with_part(self, part); });
    c.on("pathExtension", [](Str* self, SEL) -> id {
        const u64 p = point_of(self);
        u64 end = self->count;
        while (end > 1 && unit(self, end - 1) == '/') --end;
        return later(p == NOT_FOUND ? new_text(NSString, 0) : cut(self, p + 1, end - p - 1));
    });
    c.on("stringByDeletingPathExtension", [](Str* self, SEL) -> id {
        const u64 p = point_of(self);
        return later(cut(self, 0, p == NOT_FOUND ? self->count : p));
    });
    c.on("stringByAppendingPathExtension:", [](Str* self, SEL, Str* with) -> id {
        Str* s = later(cut(self, 0, self->count, NSMutableString));
        const u16 point = '.';
        splice(s, s->count, 0, &point, 1);
        append(s, with);
        return s;
    });
    c.on("pathComponents", [](Str* self, SEL) -> id {
        List<id> parts;
        if (self->count && unit(self, 0) == '/') parts.push(text("/"));
        for (u64 i = 0; i < self->count;) {
            while (i < self->count && unit(self, i) == '/') ++i;
            const u64 from = i;
            while (i < self->count && unit(self, i) != '/') ++i;
            if (i > from) parts.push(later(cut(self, from, i - from)));
        }
        id all = reinterpret_cast<id>(new_array(parts.at, parts.count));
        parts.drop();
        return autorelease(all);
    });
    c.on("isAbsolutePath", [](Str* self, SEL) { return self->count && unit(self, 0) == '/'; });
    c.on("stringByExpandingTildeInPath", [](Str* self, SEL) -> id {
        if (!self->count || unit(self, 0) != '~') return self;
        const char* home = getenv("HOME");
        Str* s = later(read_utf8(home ? home : "/", strlen(home ? home : "/"), false, NSMutableString));
        append(s, later(cut(self, 1, self->count - 1)));
        return s;
    });
    for (const char* n : { "stringByStandardizingPath", "stringByResolvingSymlinksInPath", "stringByAbbreviatingWithTildeInPath" }) c.on(n, [](Str* self, SEL) -> id { return self; });
    c.on("writeToFile:atomically:encoding:error:", [](Str* self, SEL, Str* path, bool safely, u64 how, id* error) { return store_text(self, path, safely, how, error); });
    c.on("writeToFile:atomically:", [](Str* self, SEL, Str* path, bool safely) { return store_text(self, path, safely, UTF8, nullptr); });
    c.on("writeToURL:atomically:encoding:error:", [](Str* self, SEL, id url, bool safely, u64 how, id* error) { return store_text(self, path_of(url), safely, how, error); });
}

MACH_FILL(NSMutableString) {
    c.at("stringWithCapacity:", [](Class, SEL, u64) -> id { return later(new_text(NSMutableString, 16)); });
    c.on("initWithCapacity:", [](Str* self, SEL, u64) -> id {
        self->flags = WIDE;
        return self;
    });
    c.on("appendString:", [](Str* self, SEL, Str* o) {
        if (!o) raise("NSInvalidArgumentException", "*** -[NSMutableString appendString:]: nil argument");
        append(self, o);
    });
    {
        struct Listed {
            static void run(Str* self, SEL, Str* f, ...) {
                VaList args;
                __builtin_va_start(args, f);
                append(self, later(format_list(f, args)));
                __builtin_va_end(args);
            }
        };
        add_method(c.kind.facts, SEL_("appendFormat:"), "v@:@", reinterpret_cast<Imp>(&Listed::run));
    }
    c.on("setString:", [](Str* self, SEL, Str* o) {
        const Units u(o);
        splice(self, 0, self->count, u.list.at, u.list.count);
    });
    c.on("insertString:atIndex:", [](Str* self, SEL, Str* o, u64 at) {
        check_range(self, at, 0, "insertString:atIndex:");
        const Units u(o);
        splice(self, at, 0, u.list.at, u.list.count);
    });
    c.on("deleteCharactersInRange:", [](Str* self, SEL, Range r) {
        check_range(self, r.at, r.count, "deleteCharactersInRange:");
        splice(self, r.at, r.count, nullptr, 0);
    });
    c.on("replaceCharactersInRange:withString:", [](Str* self, SEL, Range r, Str* by) {
        check_range(self, r.at, r.count, "replaceCharactersInRange:withString:");
        const Units u(by);
        splice(self, r.at, r.count, u.list.at, u.list.count);
    });
    c.on("replaceOccurrencesOfString:withString:options:range:", [](Str* self, SEL, Str* what, Str* by, u64 how, Range r) -> u64 {
        check_range(self, r.at, r.count, "replaceOccurrencesOfString:withString:options:range:");
        return replace_all(self, what, by, how, r);
    });
}

MACH_FILL(NSData) {
    c.gone([](Data* d) { free(d->at); });
    c.at("data", [](Class, SEL) -> id { return later(new_data(nullptr, 0)); });
    c.at("dataWithBytes:length:", [](Class c, SEL, const void* b, u64 n) -> id { return later(new_data(b, n, is_a(c, &NSMutableData.plain) ? NSMutableData : NSData)); });
    c.at("dataWithBytesNoCopy:length:", [](Class, SEL, void* b, u64 n) -> id {
        Data* d = later(new_data(b, n));
        free(b);
        return d;
    });
    c.at("dataWithBytesNoCopy:length:freeWhenDone:", [](Class, SEL, void* b, u64 n, bool frees) -> id {
        Data* d = later(new_data(b, n));
        if (frees) free(b);
        return d;
    });
    c.at("dataWithData:", [](Class c, SEL, Data* o) -> id { return later(new_data(o->at, o->count, is_a(c, &NSMutableData.plain) ? NSMutableData : NSData)); });
    static constexpr auto load = [](Str* path, id* error) -> id {
        if (error) *error = nullptr;
        List<u8> bytes;
        i32 e = 0;
        if (!path || !read_whole(bytes_of(path), &bytes, &e)) {
            if (error) *error = file_error(e, path, false);
            return nullptr;
        }
        Data* d = later(new_data(bytes.at, bytes.count));
        bytes.drop();
        return d;
    };
    c.at("dataWithContentsOfFile:", [](Class, SEL, Str* path) -> id { return load(path, nullptr); });
    c.at("dataWithContentsOfFile:options:error:", [](Class, SEL, Str* path, u64, id* error) -> id { return load(path, error); });
    c.at("dataWithContentsOfURL:", [](Class, SEL, id url) -> id { return load(path_of(url), nullptr); });
    c.at("dataWithContentsOfURL:options:error:", [](Class, SEL, id url, u64, id* error) -> id { return load(path_of(url), error); });
    c.on("init", [](Data* self, SEL) -> id {
        if (!self->at) self->at = static_cast<u8*>(calloc(1, 1));
        return self;
    });
    c.on("initWithBytes:length:", [](Data* self, SEL, const void* b, u64 n) -> id {
        data_room(self, n);
        memcpy(self->at, b, n);
        self->count = n;
        return self;
    });
    c.on("initWithData:", [](Data* self, SEL, Data* o) -> id {
        data_room(self, o->count + 1);
        memcpy(self->at, o->at, o->count);
        self->count = o->count;
        return self;
    });
    c.on("initWithContentsOfFile:", [](Data* self, SEL, Str* path) -> id {
        release(self);
        return retain(load(path, nullptr));
    });
    c.on("length", [](Data* self, SEL) -> u64 { return self->count; });
    c.on("bytes", [](Data* self, SEL) -> const void* { return self->at; });
    c.on("getBytes:length:", [](Data* self, SEL, void* to, u64 n) { memcpy(to, self->at, least(n, self->count)); });
    c.on("getBytes:range:", [](Data* self, SEL, void* to, Range r) {
        if (r.at > self->count || r.count > self->count - r.at) raise("NSRangeException", "-[NSData getBytes:range:]: range {%llu, %llu} exceeds data length %llu", r.at, r.count, self->count);
        memcpy(to, self->at + r.at, r.count);
    });
    c.on("subdataWithRange:", [](Data* self, SEL, Range r) -> id {
        if (r.at > self->count || r.count > self->count - r.at) raise("NSRangeException", "-[NSData subdataWithRange:]: range {%llu, %llu} exceeds data length %llu", r.at, r.count, self->count);
        return later(new_data(self->at + r.at, r.count));
    });
    c.on("isEqualToData:", [](Data* self, SEL, Data* o) { return o && self->count == o->count && memcmp(self->at, o->at, o->count) == 0; });
    c.on("isEqual:", [](Data* self, SEL, id other) {
        const Data* o = static_cast<Data*>(other);
        return is_a(other, NSData) && self->count == o->count && memcmp(self->at, o->at, o->count) == 0;
    });
    c.on("hash", [](Data* self, SEL) -> u64 {
        u64 h = self->count;
        for (u64 i = 0; i < least<u64>(self->count, 80); ++i) h = h * 31 + self->at[i];
        return h;
    });
    c.on("copyWithZone:", [](Data* self, SEL, void*) -> id { return is_a(self, NSMutableData) ? static_cast<id>(new_data(self->at, self->count)) : retain(self); });
    c.on("mutableCopyWithZone:", [](Data* self, SEL, void*) -> id { return new_data(self->at, self->count, NSMutableData); });
    c.on("description", [](Data* self, SEL) -> id {
        Str* s = later(new_text(NSMutableString, 32));
        append(s, text_of("{length = %llu, bytes = 0x", self->count));
        for (u64 i = 0; i < least<u64>(self->count, 24); ++i) append(s, text_of("%02x", self->at[i]));
        append(s, text(self->count > 24 ? " ... }" : "}"));
        return s;
    });
    c.on("writeToFile:atomically:", [](Data* self, SEL, Str* path, bool safely) {
        i32 e;
        return path && write_whole(bytes_of(path), self->at, self->count, safely, &e);
    });
    c.on("writeToFile:options:error:", [](Data* self, SEL, Str* path, u64 how, id* error) {
        if (error) *error = nullptr;
        i32 e = 0;
        if (path && write_whole(bytes_of(path), self->at, self->count, (how & 1) != 0, &e)) return true;
        if (error) *error = file_error(e, path, true);
        return false;
    });
    c.on("writeToURL:atomically:", [](Data* self, SEL, id url, bool safely) {
        i32 e;
        const Str* path = path_of(url);
        return path && write_whole(bytes_of(path), self->at, self->count, safely, &e);
    });
}

MACH_FILL(NSMutableData) {
    c.at("dataWithLength:", [](Class, SEL, u64 n) -> id { return later(new_data(nullptr, n, NSMutableData)); });
    c.at("dataWithCapacity:", [](Class, SEL, u64) -> id { return later(new_data(nullptr, 0, NSMutableData)); });
    c.on("initWithLength:", [](Data* self, SEL, u64 n) -> id {
        data_room(self, n + 1);
        memset(self->at, 0, n);
        self->count = n;
        return self;
    });
    c.on("initWithCapacity:", [](Data* self, SEL, u64) -> id {
        data_room(self, 16);
        return self;
    });
    c.on("mutableBytes", [](Data* self, SEL) -> void* { return self->at; });
    c.on("setLength:", [](Data* self, SEL, u64 n) {
        data_room(self, n);
        if (n > self->count) memset(self->at + self->count, 0, n - self->count);
        self->count = n;
    });
    c.on("increaseLengthBy:", [](Data* self, SEL, u64 n) {
        data_room(self, self->count + n);
        memset(self->at + self->count, 0, n);
        self->count += n;
    });
    c.on("appendBytes:length:", [](Data* self, SEL, const void* b, u64 n) {
        data_room(self, self->count + n);
        memcpy(self->at + self->count, b, n);
        self->count += n;
    });
    c.on("appendData:", [](Data* self, SEL, Data* o) {
        const u64 n = o ? o->count : 0;
        data_room(self, self->count + n);
        if (n) memcpy(self->at + self->count, o->at, n);
        self->count += n;
    });
    c.on("setData:", [](Data* self, SEL, Data* o) {
        data_room(self, o->count);
        memmove(self->at, o->at, o->count);
        self->count = o->count;
    });
    c.on("replaceBytesInRange:withBytes:", [](Data* self, SEL, Range r, const void* b) {
        data_room(self, r.at + r.count);
        memcpy(self->at + r.at, b, r.count);
        self->count = most(self->count, r.at + r.count);
    });
    c.on("resetBytesInRange:", [](Data* self, SEL, Range r) {
        data_room(self, r.at + r.count);
        memset(self->at + r.at, 0, r.count);
        self->count = most(self->count, r.at + r.count);
    });
}

MACH_FILL(NSCharacterSet) {
    struct Named {
        const char* name;
        const char* which;
    };
    c.at("whitespaceCharacterSet", [](Class, SEL) -> id { return character_set("w"); });
    c.at("whitespaceAndNewlineCharacterSet", [](Class, SEL) -> id { return character_set("wn"); });
    c.at("newlineCharacterSet", [](Class, SEL) -> id { return character_set("n"); });
    c.at("decimalDigitCharacterSet", [](Class, SEL) -> id { return character_set("d"); });
    c.at("letterCharacterSet", [](Class, SEL) -> id { return character_set("l"); });
    c.at("alphanumericCharacterSet", [](Class, SEL) -> id { return character_set("a"); });
    c.at("uppercaseLetterCharacterSet", [](Class, SEL) -> id { return character_set("u"); });
    c.at("lowercaseLetterCharacterSet", [](Class, SEL) -> id { return character_set("o"); });
    c.at("punctuationCharacterSet", [](Class, SEL) -> id { return character_set("p"); });
    c.at("controlCharacterSet", [](Class, SEL) -> id { return character_set("c"); });
    c.at("characterSetWithCharactersInString:", [](Class, SEL, Str* s) -> id {
        CharacterSet* set = character_set("");
        for (u64 i = 0; i < length_of(s); ++i) set->put(unit(s, i));
        return set;
    });
    c.at("characterSetWithRange:", [](Class, SEL, Range r) -> id {
        CharacterSet* set = character_set("");
        for (u64 i = r.at; i < r.at + r.count && i < 0x10000; ++i) set->put(static_cast<u32>(i));
        return set;
    });
    c.on("characterIsMember:", [](CharacterSet* self, SEL, u16 u) { return self->has(u); });
    c.on("longCharacterIsMember:", [](CharacterSet* self, SEL, u32 u) { return self->has(u); });
    c.on("invertedSet", [](CharacterSet* self, SEL) -> id {
        CharacterSet* set = character_set("");
        for (u32 i = 0; i < 2048; ++i) set->bits[i] = ~self->bits[i];
        set->beyond = !self->beyond;
        return set;
    });
    c.on("copyWithZone:", [](CharacterSet* self, SEL, void*) -> id {
        CharacterSet* set = character_set("");
        memcpy(set->bits, self->bits, sizeof(set->bits));
        set->beyond = self->beyond;
        return retain(set);
    });
    c.on("mutableCopyWithZone:", [](CharacterSet* self, SEL, void*) -> id {
        CharacterSet* set = make<CharacterSet>(NSMutableCharacterSet);
        memcpy(set->bits, self->bits, sizeof(set->bits));
        set->beyond = self->beyond;
        return set;
    });
}
MACH_FILL(NSMutableCharacterSet) {
    c.on("addCharactersInString:", [](CharacterSet* self, SEL, Str* s) {
        for (u64 i = 0; i < length_of(s); ++i) self->put(unit(s, i));
    });
    c.on("addCharactersInRange:", [](CharacterSet* self, SEL, Range r) {
        for (u64 i = r.at; i < r.at + r.count && i < 0x10000; ++i) self->put(static_cast<u32>(i));
    });
    c.on("formUnionWithCharacterSet:", [](CharacterSet* self, SEL, CharacterSet* o) {
        for (u32 i = 0; i < 2048; ++i) self->bits[i] |= o->bits[i];
        self->beyond |= o->beyond;
    });
    c.on("removeCharactersInString:", [](CharacterSet* self, SEL, Str* s) {
        for (u64 i = 0; i < length_of(s); ++i) self->bits[unit(s, i) / 32] &= ~(1u << (unit(s, i) % 32));
    });
    c.on("invert", [](CharacterSet* self, SEL) {
        for (u32& b : self->bits) b = ~b;
        self->beyond = !self->beyond;
    });
}

}
#pragma GCC pop_options
