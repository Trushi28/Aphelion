#pragma once
#include "number.hpp"

namespace mach {

constexpr u32 CT_ALPHA = 0x100, CT_CONTROL = 0x200, CT_DIGIT = 0x400, CT_GRAPH = 0x800, CT_LOWER = 0x1000, CT_PUNCT = 0x2000, CT_SPACE = 0x4000, CT_UPPER = 0x8000,
              CT_XDIGIT = 0x10000, CT_BLANK = 0x20000, CT_PRINT = 0x40000, CT_IDEOGRAM = 0x80000, CT_SPECIAL = 0x100000, CT_PHONOGRAM = 0x200000;

struct Locale {
    bool utf8;
    char name[32];
};

inline constinit Locale g_plain{ false, "C" };
inline constinit Locale g_unicode{ true, "C.UTF-8" };
inline constinit Locale* g_locale = &g_plain;
inline constinit i32 g_longest_character = 1;
inline constinit char g_names[7][32] = { "C", "C", "C", "C", "C", "C", "C" };

inline Locale* const GLOBAL_LOCALE = reinterpret_cast<Locale*>(~0ull);

inline Locale* locale_now() {
    Locale* own = static_cast<Locale*>(self()->slot[FIRST_KEY - 1]);
    return own ? own : g_locale;
}
inline Locale* locale_or(Locale* l) { return l == GLOBAL_LOCALE ? g_locale : l ? l : &g_plain; }
inline bool utf8_now() { return locale_now()->utf8; }

inline Locale* uselocale(Locale* l) {
    void** own = &self()->slot[FIRST_KEY - 1];
    Locale* was = static_cast<Locale*>(*own);
    if (l) *own = l == GLOBAL_LOCALE ? nullptr : l;
    return was ? was : GLOBAL_LOCALE;
}

inline Locale* known_locale(const char* name) {
    if (!*name || strcmp(name, "C") == 0 || strcmp(name, "POSIX") == 0) return &g_plain;
    const char* dot = strchr(name, '.');
    if (strcmp(name, "UTF-8") == 0 || (dot && (strcasecmp(dot, ".UTF-8") == 0 || strcasecmp(dot, ".UTF8") == 0))) return &g_unicode;
    return nullptr;
}

struct Partial {
    u32 value;
    u8 left;
    u8 length;
};

constexpr u64 BAD_SEQUENCE = ~0ull;
constexpr u64 SHORT_SEQUENCE = ~0ull - 1;

inline u64 decode(i32* out, const char* s, u64 n, Partial* state, bool utf8) {
    if (!utf8) {
        if (n == 0) return SHORT_SEQUENCE;
        if (out) *out = static_cast<u8>(*s);
        return *s ? 1 : 0;
    }
    u64 used = 0;
    Partial p = *state;
    if (p.left == 0) {
        if (n == 0) return SHORT_SEQUENCE;
        u8 b = static_cast<u8>(s[used++]);
        if (b < 0x80) {
            if (out) *out = b;
            return b ? 1 : 0;
        }
        p.length = b >= 0xC2 && b <= 0xDF ? 2 : (b & 0xF0) == 0xE0 ? 3 : b >= 0xF0 && b <= 0xF4 ? 4 : 0;
        if (!p.length) {
            self()->error = EILSEQ;
            return BAD_SEQUENCE;
        }
        p.left = static_cast<u8>(p.length - 1);
        p.value = b & (0xFF >> (p.length + 1));
    }
    while (p.left) {
        if (used == n) {
            *state = p;
            return SHORT_SEQUENCE;
        }
        u8 b = static_cast<u8>(s[used]);
        bool first = p.left + 1 == p.length;
        bool bad = (b & 0xC0) != 0x80 || (first && ((p.length == 3 && ((p.value == 0 && b < 0xA0) || (p.value == 13 && b > 0x9F))) ||
                                                    (p.length == 4 && ((p.value == 0 && b < 0x90) || (p.value == 4 && b > 0x8F)))));
        if (bad) {
            *state = Partial{};
            self()->error = EILSEQ;
            return BAD_SEQUENCE;
        }
        p.value = p.value << 6 | (b & 0x3F);
        --p.left;
        ++used;
    }
    *state = Partial{};
    if (out) *out = static_cast<i32>(p.value);
    return used;
}

inline u64 encode(char* out, i32 c, bool utf8) {
    u32 v = static_cast<u32>(c);
    if (!utf8) {
        if (v > 0xFF) {
            self()->error = EILSEQ;
            return BAD_SEQUENCE;
        }
        out[0] = static_cast<char>(v);
        return 1;
    }
    if (v < 0x80) {
        out[0] = static_cast<char>(v);
        return 1;
    }
    if (v < 0x800) {
        out[0] = static_cast<char>(0xC0 | v >> 6);
        out[1] = static_cast<char>(0x80 | (v & 0x3F));
        return 2;
    }
    if (v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) {
        self()->error = EILSEQ;
        return BAD_SEQUENCE;
    }
    u32 n = v < 0x10000 ? 3 : 4;
    out[0] = static_cast<char>(n == 3 ? 0xE0 | v >> 12 : 0xF0 | v >> 18);
    for (u32 i = 1; i < n; ++i) out[i] = static_cast<char>(0x80 | ((v >> (6 * (n - 1 - i))) & 0x3F));
    return n;
}

inline Partial& own_partial(u32 which) {
    static constinit Partial kept[6] = {};
    return kept[which];
}

inline u64 mbrtowc_in(i32* out, const char* s, u64 n, void* state, bool utf8, u32 which) {
    Partial& p = state ? *static_cast<Partial*>(state) : own_partial(which);
    if (!s) return decode(nullptr, "", 1, &p, utf8);
    return decode(out, s, n, &p, utf8);
}

inline u64 mbrtowc(i32* out, const char* s, u64 n, void* state) { return mbrtowc_in(out, s, n, state, utf8_now(), 0); }
inline u64 mbrlen(const char* s, u64 n, void* state) { return mbrtowc_in(nullptr, s, n, state, utf8_now(), 1); }
inline u64 wcrtomb(char* out, i32 c, void*) {
    char drop[4];
    return out ? encode(out, c, utf8_now()) : encode(drop, 0, utf8_now());
}
inline i32 mbtowc(i32* out, const char* s, u64 n) {
    if (!s) return 0;
    Partial p{};
    u64 r = decode(out, s, n, &p, utf8_now());
    if (r != SHORT_SEQUENCE) return static_cast<i32>(r);
    self()->error = EILSEQ;
    return -1;
}
inline i32 mblen(const char* s, u64 n) { return mbtowc(nullptr, s, n); }
inline i32 wctomb(char* out, i32 c) { return out ? static_cast<i32>(encode(out, c, utf8_now())) : 0; }
inline i32 mbsinit(const void* state) { return !state || static_cast<const Partial*>(state)->left == 0; }
inline i32 btowc(i32 c) { return c == -1 || c > 0xFF || (c > 0x7F && utf8_now()) ? -1 : static_cast<u8>(c); }
inline i32 wctob(i32 c) { return c < 0 || c > 0xFF || (c > 0x7F && utf8_now()) ? -1 : static_cast<i8>(c); }

inline u64 mbsnrtowcs(i32* out, const char** from, u64 bytes, u64 room, void* state) {
    Partial& p = state ? *static_cast<Partial*>(state) : own_partial(2);
    const char* s = *from;
    bool utf8 = utf8_now();
    u64 n = 0;
    for (; !out || n < room; ++n) {
        i32 c = 0;
        u64 used = decode(&c, s, bytes, &p, utf8);
        if (used == BAD_SEQUENCE) {
            if (out) *from = s;
            return used;
        }
        if (used == SHORT_SEQUENCE) {
            s += bytes;
            break;
        }
        if (out) out[n] = c;
        if (c == 0) {
            if (out) *from = nullptr;
            return n;
        }
        s += used;
        bytes -= used;
    }
    if (out) *from = s;
    return n;
}
inline u64 mbsrtowcs(i32* out, const char** from, u64 room, void* state) { return mbsnrtowcs(out, from, ~0ull >> 1, room, state ? state : &own_partial(3)); }
inline u64 mbstowcs(i32* out, const char* s, u64 room) {
    Partial p{};
    return mbsrtowcs(out, &s, room, &p);
}

inline u64 wcsnrtombs(char* out, const i32** from, u64 count, u64 room, void*) {
    const i32* s = *from;
    bool utf8 = utf8_now();
    u64 n = 0;
    for (; count; --count, ++s) {
        char part[4];
        u64 used = encode(part, *s, utf8);
        if (used == BAD_SEQUENCE) {
            if (out) *from = s;
            return used;
        }
        if (out && used > room - n) break;
        if (out) memcpy(out + n, part, used);
        if (*s == 0) {
            if (out) *from = nullptr;
            return n;
        }
        n += used;
    }
    if (out) *from = s;
    return n;
}
inline u64 wcsrtombs(char* out, const i32** from, u64 room, void* state) { return wcsnrtombs(out, from, ~0ull, room, state); }
inline u64 wcstombs(char* out, const i32* s, u64 room) { return wcsrtombs(out, &s, room, nullptr); }

inline u64 wcslen(const i32* s) {
    u64 n = 0;
    while (s[n]) ++n;
    return n;
}
inline u64 wcsnlen(const i32* s, u64 most_chars) {
    u64 n = 0;
    while (n < most_chars && s[n]) ++n;
    return n;
}
inline i32* wmemcpy(i32* to, const i32* from, u64 n) { return static_cast<i32*>(memcpy(to, from, n * 4)); }
inline i32* wmemmove(i32* to, const i32* from, u64 n) { return static_cast<i32*>(memmove(to, from, n * 4)); }
inline i32* wmemset(i32* to, i32 c, u64 n) {
    for (u64 i = 0; i < n; ++i) to[i] = c;
    return to;
}
inline i32* wmemchr(const i32* s, i32 c, u64 n) {
    for (; n; --n, ++s)
        if (*s == c) return const_cast<i32*>(s);
    return nullptr;
}
inline i32 wmemcmp(const i32* a, const i32* b, u64 n) {
    for (; n; --n, ++a, ++b)
        if (*a != *b) return *a < *b ? -1 : 1;
    return 0;
}
inline i32* wcscpy(i32* to, const i32* from) { return wmemcpy(to, from, wcslen(from) + 1); }
inline i32* wcsncpy(i32* to, const i32* from, u64 n) {
    u64 have = wcsnlen(from, n);
    wmemcpy(to, from, have);
    wmemset(to + have, 0, n - have);
    return to;
}
inline i32* wcscat(i32* to, const i32* from) {
    wcscpy(to + wcslen(to), from);
    return to;
}
inline i32 wcscmp(const i32* a, const i32* b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b ? 0 : *a < *b ? -1 : 1;
}
inline i32 wcsncmp(const i32* a, const i32* b, u64 n) {
    for (; n; --n, ++a, ++b) {
        if (*a != *b) return *a < *b ? -1 : 1;
        if (!*a) break;
    }
    return 0;
}
inline i32* wcschr(const i32* s, i32 c) {
    for (;; ++s) {
        if (*s == c) return const_cast<i32*>(s);
        if (!*s) return nullptr;
    }
}
inline i32* wcsrchr(const i32* s, i32 c) {
    const i32* last = nullptr;
    for (;; ++s) {
        if (*s == c) last = s;
        if (!*s) return const_cast<i32*>(last);
    }
}
inline i32* wcsstr(const i32* in, const i32* what) {
    u64 n = wcslen(what);
    for (;; ++in) {
        if (wcsncmp(in, what, n) == 0) return const_cast<i32*>(in);
        if (!*in) return nullptr;
    }
}
inline i32 wcscoll(const i32* a, const i32* b) { return wcscmp(a, b); }
inline u64 wcsxfrm(i32* to, const i32* from, u64 room) {
    u64 n = wcslen(from);
    if (room) {
        u64 take = least(n, room - 1);
        wmemcpy(to, from, take);
        to[take] = 0;
    }
    return n;
}

struct Span {
    u32 first;
    u32 last;
};

inline bool in_spans(const Span* spans, u32 count, u32 c) {
    for (u32 i = 0; i < count; ++i)
        if (c >= spans[i].first && c <= spans[i].last) return true;
    return false;
}

inline bool combining(u32 c) {
    static constexpr Span spans[] = { { 0x300, 0x36F }, { 0x483, 0x489 }, { 0x591, 0x5BD }, { 0x610, 0x61A }, { 0x64B, 0x65F }, { 0x1AB0, 0x1AFF }, { 0x1DC0, 0x1DFF },
                                      { 0x200B, 0x200F }, { 0x202A, 0x202E }, { 0x2060, 0x2064 }, { 0x20D0, 0x20FF }, { 0xFE00, 0xFE0F }, { 0xFE20, 0xFE2F }, { 0xFEFF, 0xFEFF },
                                      { 0xE0100, 0xE01EF } };
    return in_spans(spans, sizeof(spans) / sizeof(spans[0]), c);
}

inline bool double_width(u32 c) {
    static constexpr Span spans[] = { { 0x1100, 0x115F }, { 0x2E80, 0x303E }, { 0x3041, 0x33FF }, { 0x3400, 0x4DBF }, { 0x4E00, 0x9FFF }, { 0xA000, 0xA4CF }, { 0xAC00, 0xD7A3 },
                                      { 0xF900, 0xFAFF }, { 0xFE30, 0xFE6F }, { 0xFF00, 0xFF60 }, { 0xFFE0, 0xFFE6 }, { 0x1F300, 0x1F64F }, { 0x1F900, 0x1F9FF }, { 0x20000, 0x3FFFD } };
    return in_spans(spans, sizeof(spans) / sizeof(spans[0]), c);
}

inline i32 wide_lower(i32 c) {
    if (c < 0x80) return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9 && c != 0x3A2) || (c >= 0x410 && c <= 0x42F)) return c + 32;
    if (c >= 0x400 && c <= 0x40F) return c + 80;
    bool even = (c >= 0x100 && c <= 0x12F) || (c >= 0x132 && c <= 0x137) || (c >= 0x14A && c <= 0x177) || (c >= 0x460 && c <= 0x481) || (c >= 0x48A && c <= 0x4BF) || (c >= 0x4D0 && c <= 0x52F) || (c >= 0x1E00 && c <= 0x1E95);
    bool odd = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E);
    if (c == 0x178) return 0xFF;
    if (even && !(c & 1)) return c + 1;
    if (odd && (c & 1)) return c + 1;
    return c;
}

inline i32 wide_upper(i32 c) {
    if (c < 0x80) return c >= 'a' && c <= 'z' ? c - 32 : c;
    if ((c >= 0xE0 && c <= 0xFE && c != 0xF7) || (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) || (c >= 0x430 && c <= 0x44F)) return c - 32;
    if (c >= 0x450 && c <= 0x45F) return c - 80;
    if (c == 0xFF) return 0x178;
    if (c == 0x3C2) return 0x3A3;
    return wide_lower(c - 1) == c ? c - 1 : c;
}

constexpr u32 plain_type(u32 c) {
    if (c < 0x20 || c == 0x7F) return CT_CONTROL | (c >= 9 && c <= 13 ? CT_SPACE : 0) | (c == 9 ? CT_BLANK : 0);
    if (c == ' ') return CT_SPACE | CT_BLANK | CT_PRINT | 0x40000000u;
    u32 t = CT_GRAPH | CT_PRINT | 0x40000000u;
    if (c >= '0' && c <= '9') return t | CT_DIGIT | CT_XDIGIT | (c - '0');
    if (c >= 'A' && c <= 'Z') return t | CT_ALPHA | CT_UPPER | (c <= 'F' ? CT_XDIGIT | (c - 'A' + 10) : 0);
    if (c >= 'a' && c <= 'z') return t | CT_ALPHA | CT_LOWER | (c <= 'f' ? CT_XDIGIT | (c - 'a' + 10) : 0);
    return t | CT_PUNCT;
}

inline u32 wide_type(u32 c) {
    if (c < 0x80) return plain_type(c);
    if (c < 0xA0) return CT_CONTROL | (c == 0x85 ? CT_SPACE : 0);
    if (c > 0x10FFFF || (c >= 0xD800 && c <= 0xF8FF) || (c & 0xFFFE) == 0xFFFE) return 0;
    if (c == 0xA0 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x205F || c == 0x3000) return CT_PRINT | CT_SPACE | CT_BLANK;
    if (c == 0x2028 || c == 0x2029) return CT_SPACE;
    u32 t = CT_PRINT | CT_GRAPH;
    if (combining(c)) return t;
    i32 v = static_cast<i32>(c);
    bool lower = wide_upper(v) != v || c == 0xDF, upper = wide_lower(v) != v;
    static constexpr Span letters[] = { { 0xAA, 0xAA }, { 0xB5, 0xB5 }, { 0xBA, 0xBA }, { 0xC0, 0xD6 }, { 0xD8, 0xF6 }, { 0xF8, 0x2C1 }, { 0x370, 0x373 }, { 0x376, 0x37D },
                                        { 0x386, 0x386 }, { 0x388, 0x481 }, { 0x48A, 0x559 }, { 0x561, 0x587 }, { 0x5D0, 0x5EA }, { 0x620, 0x64A }, { 0x671, 0x6D3 },
                                        { 0x904, 0x939 }, { 0xE01, 0xE30 }, { 0x10A0, 0x10FF }, { 0x1100, 0x11FF }, { 0x1E00, 0x1FFC }, { 0x3041, 0x3096 }, { 0x30A1, 0x30FA },
                                        { 0x3400, 0x4DBF }, { 0x4E00, 0x9FFF }, { 0xAC00, 0xD7A3 }, { 0xF900, 0xFAFF }, { 0x20000, 0x3FFFD } };
    if (lower || upper || in_spans(letters, sizeof(letters) / sizeof(letters[0]), c)) return t | CT_ALPHA | (lower ? CT_LOWER : 0) | (upper ? CT_UPPER : 0);
    return t | CT_PUNCT;
}

inline i32 maskrune(i32 c, u64 mask) {
    if (c < 0) return 0;
    if (c < 0x80) return static_cast<i32>(plain_type(static_cast<u32>(c)) & mask);
    return utf8_now() ? static_cast<i32>(wide_type(static_cast<u32>(c)) & mask) : 0;
}
inline i32 tolower_any(i32 c) { return c < 0x80 || utf8_now() ? wide_lower(c) : c; }
inline i32 toupper_any(i32 c) { return c < 0x80 || utf8_now() ? wide_upper(c) : c; }

inline i32 wcwidth(i32 c) {
    if (c == 0) return 0;
    if (!(maskrune(c, CT_PRINT))) return -1;
    if (c < 0x300) return 1;
    return combining(static_cast<u32>(c)) ? 0 : double_width(static_cast<u32>(c)) ? 2 : 1;
}
inline i32 wcswidth(const i32* s, u64 n) {
    i32 total = 0;
    for (; n && *s; --n, ++s) {
        i32 w = wcwidth(*s);
        if (w < 0) return -1;
        total += w;
    }
    return total;
}

struct ClassName {
    const char* name;
    u32 mask;
};

inline u64 wctype(const char* name) {
    static const ClassName known[] = { { "alnum", CT_ALPHA | CT_DIGIT }, { "alpha", CT_ALPHA }, { "blank", CT_BLANK }, { "cntrl", CT_CONTROL }, { "digit", CT_DIGIT }, { "graph", CT_GRAPH },
                                       { "ideogram", CT_IDEOGRAM }, { "lower", CT_LOWER }, { "phonogram", CT_PHONOGRAM }, { "print", CT_PRINT }, { "punct", CT_PUNCT },
                                       { "space", CT_SPACE }, { "special", CT_SPECIAL }, { "upper", CT_UPPER }, { "xdigit", CT_XDIGIT } };
    for (const ClassName& k : known)
        if (strcmp(k.name, name) == 0) return k.mask;
    return 0;
}

template <u32 MASK>
i32 is_type(i32 c) {
    return maskrune(c, MASK) != 0;
}

inline constinit RuneLocale g_runes = [] {
    RuneLocale r{};
    const char magic[] = "RuneMagA", encoding[] = "NONE";
    for (u32 i = 0; i < 8; ++i) r.magic[i] = magic[i];
    for (u32 i = 0; encoding[i]; ++i) r.encoding[i] = encoding[i];
    r.invalid = 0xFFFD;
    for (u32 c = 0; c < 256; ++c) {
        r.type[c] = c < 0x80 ? plain_type(c) : 0;
        r.lower[c] = static_cast<i32>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        r.upper[c] = static_cast<i32>(c >= 'a' && c <= 'z' ? c - 32 : c);
    }
    return r;
}();

struct Conventions {
    const char *decimal_point, *thousands, *grouping, *currency, *local_currency, *money_point, *money_thousands, *money_grouping, *positive, *negative;
    char numbers[14];
};

inline const Conventions* localeconv() {
    static const Conventions plain = [] {
        Conventions c{ ".", "", "", "", "", "", "", "", "", "", {} };
        for (char& n : c.numbers) n = 127;
        return c;
    }();
    return &plain;
}

inline const char* nl_langinfo_in(i32 item, bool utf8) {
    static const char* const texts[] = {
        nullptr, "%a %b %e %H:%M:%S %Y", "%m/%d/%y", "%H:%M:%S", "%I:%M:%S %p", "AM", "PM", "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sun", "Mon", "Tue",
        "Wed", "Thu", "Fri", "Sat", "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December", "Jan", "Feb", "Mar", "Apr",
        "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec", "", "", "", "", "", ".", "", "^[yY]", "^[nN]", "", "", "", "md",
    };
    if (item == 0) return utf8 ? "UTF-8" : "US-ASCII";
    return item > 0 && item < static_cast<i32>(sizeof(texts) / sizeof(texts[0])) ? texts[item] : "";
}
inline const char* nl_langinfo(i32 item) { return nl_langinfo_in(item, utf8_now()); }

}
