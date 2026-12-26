#pragma once
#include "text.hpp"

namespace mach::number {

using Wide = unsigned __int128;

struct Form {
    i32 precision;
    i32 lowest;
    i32 highest;
};

constexpr Form DOUBLE{ 53, -1074, 971 };
constexpr Form SINGLE{ 24, -149, 104 };
constexpr Form EXTENDED{ 64, -16445, 16320 };

struct Packed {
    u64 mantissa = 0;
    i32 exponent = 0;
    bool overflow = false;
    bool inexact = false;
};

inline i32 top_bit(u64 v) { return 63 - __builtin_clzll(v); }
inline i32 top_bit(Wide v) { return v >> 64 ? 64 + top_bit(static_cast<u64>(v >> 64)) : top_bit(static_cast<u64>(v)); }

inline Packed pack(Wide q, i64 exponent, bool sticky, const Form& f) {
    Packed p;
    if (q == 0) return p;
    i64 drop = top_bit(q) + 1 - f.precision;
    if (exponent + drop < f.lowest) drop = f.lowest - exponent;
    if (drop > 126) {
        p.inexact = true;
        return p;
    }
    if (drop > 0) {
        Wide rest = q & ((static_cast<Wide>(1) << drop) - 1), half = static_cast<Wide>(1) << (drop - 1);
        q >>= drop;
        p.inexact = rest != 0 || sticky;
        if (rest > half || (rest == half && (sticky || (q & 1)))) ++q;
        if (q >> f.precision) {
            q >>= 1;
            ++drop;
        }
    } else {
        while (drop < 0) {
            q <<= 1;
            --exponent;
            ++drop;
            if (exponent == f.lowest) break;
        }
        p.inexact = sticky;
        drop = 0;
    }
    if (q == 0) return p;
    if (exponent + drop > f.highest) {
        p.overflow = true;
        return p;
    }
    p.mantissa = static_cast<u64>(q);
    p.exponent = static_cast<i32>(exponent + drop);
    return p;
}

constexpr u32 KEPT = 800;
constexpr u32 LIMBS = 520;

struct Big {
    u32 limb[LIMBS];
    u32 n = 0;

    void set(u64 v) {
        n = 0;
        for (; v; v >>= 32) limb[n++] = static_cast<u32>(v);
    }
    void scale(u32 by, u32 plus) {
        u64 carry = plus;
        for (u32 i = 0; i < n; ++i) {
            carry += static_cast<u64>(limb[i]) * by;
            limb[i] = static_cast<u32>(carry);
            carry >>= 32;
        }
        if (carry) limb[n++] = static_cast<u32>(carry);
    }
    void times_five(u32 k) {
        for (; k >= 13; k -= 13) scale(1220703125u, 0);
        u32 last = 1;
        while (k--) last *= 5;
        if (last > 1) scale(last, 0);
    }
    i64 bits() const { return n ? static_cast<i64>(n) * 32 - __builtin_clz(limb[n - 1]) : 0; }
    void shift_left(u32 by) {
        if (n == 0 || by == 0) return;
        u32 words = by / 32, small = by % 32;
        limb[n + words] = 0;
        for (u32 i = n; i-- > 0;) {
            u64 v = static_cast<u64>(limb[i]) << small;
            limb[i + words + 1] = (i + 1 == n ? 0 : limb[i + words + 1]) | static_cast<u32>(v >> 32);
            limb[i + words] = static_cast<u32>(v);
        }
        for (u32 i = 0; i < words; ++i) limb[i] = 0;
        n += words + 1;
        while (n && limb[n - 1] == 0) --n;
    }
    bool below(const Big& o) const {
        if (n != o.n) return n < o.n;
        for (u32 i = n; i-- > 0;)
            if (limb[i] != o.limb[i]) return limb[i] < o.limb[i];
        return false;
    }
    void subtract(const Big& o) {
        i64 carry = 0;
        for (u32 i = 0; i < n; ++i) {
            carry += static_cast<i64>(limb[i]) - (i < o.n ? o.limb[i] : 0);
            limb[i] = static_cast<u32>(carry);
            carry >>= 32;
        }
        while (n && limb[n - 1] == 0) --n;
    }
};

inline Packed from_decimal(const char* digit, u32 count, i64 power, bool more, const Form& f) {
    while (count && digit[count - 1] == '0' && !more) {
        --count;
        ++power;
    }
    if (count == 0) return Packed{};
    i64 size = static_cast<i64>(count) + power;
    if (size > 4960) {
        Packed p;
        p.overflow = p.inexact = true;
        return p;
    }
    if (size < -4980) {
        Packed p;
        p.inexact = true;
        return p;
    }
    Big top, under;
    top.set(0);
    for (u32 at = 0; at < count;) {
        u32 part = 0, scale = 1;
        for (u32 i = 0; i < 9 && at < count; ++i, ++at) {
            part = part * 10 + static_cast<u32>(digit[at] - '0');
            scale *= 10;
        }
        top.scale(scale, part);
    }
    if (more) {
        top.scale(10, 1);
        --power;
    }
    under.set(1);
    if (power >= 0) top.times_five(static_cast<u32>(power));
    else under.times_five(static_cast<u32>(-power));
    i64 gap = top.bits() - under.bits();
    if (gap > 0) under.shift_left(static_cast<u32>(gap));
    if (gap < 0) top.shift_left(static_cast<u32>(-gap));
    i64 exponent = power + gap;
    if (top.below(under)) {
        top.shift_left(1);
        --exponent;
    }
    Wide q = 0;
    constexpr u32 BITS = 70;
    for (u32 i = 0; i < BITS; ++i) {
        q <<= 1;
        if (!top.below(under)) {
            top.subtract(under);
            q |= 1;
        }
        top.shift_left(1);
    }
    return pack(q, exponent - (BITS - 1), top.n != 0, f);
}

inline u32 digit_value(i32 c) {
    if (c >= '0' && c <= '9') return static_cast<u32>(c - '0');
    if (c >= 'a' && c <= 'z') return static_cast<u32>(c - 'a' + 10);
    if (c >= 'A' && c <= 'Z') return static_cast<u32>(c - 'A' + 10);
    return 99;
}

inline bool blank(i32 c) { return c == ' ' || (c >= 9 && c <= 13); }

template <class C>
bool word_at(const C* s, const char* word) {
    for (; *word; ++s, ++word) {
        i32 c = static_cast<i32>(*s);
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c != *word) return false;
    }
    return true;
}

enum class Shape : u8 { None, Zero, Finite, Infinite, NotANumber };

struct Read {
    Shape shape = Shape::None;
    bool negative = false;
    Packed value;
    u64 used = 0;
};

template <class C>
const C* exponent_at(const C* p, i64* value) {
    const C* q = p + 1;
    bool negative = *q == '-';
    if (*q == '-' || *q == '+') ++q;
    if (digit_value(*q) > 9) {
        *value = 0;
        return p;
    }
    i64 v = 0;
    for (; digit_value(*q) <= 9; ++q)
        if (v < 100000000) v = v * 10 + digit_value(*q);
    *value = negative ? -v : v;
    return q;
}

template <class C>
Read read(const C* s, const Form& f) {
    Read r;
    const C* p = s;
    while (blank(static_cast<i32>(*p))) ++p;
    r.negative = *p == '-';
    if (*p == '-' || *p == '+') ++p;
    if (word_at(p, "inf")) {
        r.shape = Shape::Infinite;
        r.used = static_cast<u64>(p - s) + (word_at(p, "infinity") ? 8 : 3);
        return r;
    }
    if (word_at(p, "nan")) {
        r.shape = Shape::NotANumber;
        p += 3;
        if (*p == '(') {
            const C* q = p + 1;
            while (digit_value(*q) < 36 || *q == '_') ++q;
            if (*q == ')') p = q + 1;
        }
        r.used = static_cast<u64>(p - s);
        return r;
    }
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && (digit_value(p[2]) < 16 || (p[2] == '.' && digit_value(p[3]) < 16))) {
        p += 2;
        Wide q = 0;
        i64 exponent = 0;
        bool sticky = false, point = false;
        for (;; ++p) {
            if (*p == '.' && !point) {
                point = true;
                continue;
            }
            u32 d = digit_value(*p);
            if (d > 15) break;
            if (q >> 100) {
                sticky |= d != 0;
                if (!point) exponent += 4;
            } else {
                q = q << 4 | d;
                if (point) exponent -= 4;
            }
        }
        if (*p == 'p' || *p == 'P') {
            i64 by;
            p = exponent_at(p, &by);
            exponent += by;
        }
        r.used = static_cast<u64>(p - s);
        r.shape = q ? Shape::Finite : Shape::Zero;
        r.value = pack(q << 20, exponent - 20, sticky, f);
        return r;
    }
    char digit[KEPT];
    u32 count = 0;
    i64 power = 0;
    bool more = false, point = false, any = false;
    for (;; ++p) {
        if (*p == '.' && !point) {
            point = true;
            continue;
        }
        u32 d = digit_value(*p);
        if (d > 9) break;
        any = true;
        if (count == KEPT) {
            more |= d != 0;
            if (!point) ++power;
            continue;
        }
        if (point) --power;
        if (count || d) digit[count++] = static_cast<char>('0' + d);
    }
    if (!any) return r;
    if (*p == 'e' || *p == 'E') {
        i64 by;
        p = exponent_at(p, &by);
        power += by;
    }
    r.used = static_cast<u64>(p - s);
    r.shape = count ? Shape::Finite : Shape::Zero;
    if (count) r.value = from_decimal(digit, count, power, more, f);
    return r;
}

inline u64 double_bits(const Read& r) {
    u64 sign = static_cast<u64>(r.negative) << 63;
    if (r.shape == Shape::NotANumber) return sign | 0x7FF8000000000000ull;
    if (r.shape == Shape::Infinite || r.value.overflow) return sign | 0x7FF0000000000000ull;
    const Packed& v = r.value;
    if (!(v.mantissa >> 52)) return sign | v.mantissa;
    return sign | (static_cast<u64>(v.exponent + 1075) << 52) | (v.mantissa & ((1ull << 52) - 1));
}

inline u32 single_bits(const Read& r) {
    u32 sign = static_cast<u32>(r.negative) << 31;
    if (r.shape == Shape::NotANumber) return sign | 0x7FC00000u;
    if (r.shape == Shape::Infinite || r.value.overflow) return sign | 0x7F800000u;
    const Packed& v = r.value;
    if (!(v.mantissa >> 23)) return sign | static_cast<u32>(v.mantissa);
    return sign | (static_cast<u32>(v.exponent + 150) << 23) | (static_cast<u32>(v.mantissa) & 0x7FFFFF);
}

struct ExtendedBits {
    u64 mantissa;
    u16 head;
};

inline long double extended(const ExtendedBits& b) {
    long double x = 0;
    memcpy(&x, &b, 10);
    return x;
}

inline ExtendedBits bits_of(long double x) {
    ExtendedBits b{};
    memcpy(&b, &x, 10);
    return b;
}

inline long double extended_of(const Read& r) {
    u16 sign = static_cast<u16>(r.negative ? 0x8000 : 0);
    if (r.shape == Shape::NotANumber) return extended({ 0xC000000000000000ull, static_cast<u16>(sign | 0x7FFF) });
    if (r.shape == Shape::Infinite || r.value.overflow) return extended({ 0x8000000000000000ull, static_cast<u16>(sign | 0x7FFF) });
    const Packed& v = r.value;
    return extended({ v.mantissa, static_cast<u16>(sign | (v.mantissa >> 63 ? v.exponent + 16446 : 0)) });
}

inline bool out_of_range(const Read& r, const Form& f) {
    if (r.shape != Shape::Finite) return false;
    return r.value.overflow || (r.value.inexact && !(r.value.mantissa >> (f.precision - 1)));
}

constexpr u32 PARTS = 1300;
constexpr u32 TEXT = PARTS * 9;

struct Digits {
    char digit[TEXT];
    i64 count = 0;
    i64 point = 0;

    void expand(u64 mantissa, i32 exponent) {
        count = point = 0;
        if (mantissa == 0) return;
        i32 zeros = __builtin_ctzll(mantissa);
        mantissa >>= zeros;
        exponent += zeros;
        u32 part[PARTS];
        u32 n = 0;
        for (u64 v = mantissa; v; v /= 1000000000) part[n++] = static_cast<u32>(v % 1000000000);
        auto times = [&](u32 by) {
            u64 carry = 0;
            for (u32 i = 0; i < n; ++i) {
                carry += static_cast<u64>(part[i]) * by;
                part[i] = static_cast<u32>(carry % 1000000000);
                carry /= 1000000000;
            }
            for (; carry; carry /= 1000000000) part[n++] = static_cast<u32>(carry % 1000000000);
        };
        if (exponent >= 0) {
            i32 k = exponent;
            for (; k >= 29; k -= 29) times(1u << 29);
            if (k) times(1u << k);
        } else {
            i32 k = -exponent;
            for (; k >= 13; k -= 13) times(1220703125u);
            u32 last = 1;
            while (k--) last *= 5;
            if (last > 1) times(last);
        }
        for (u32 i = n; i-- > 0;) {
            u32 v = part[i];
            for (u32 k = 0, unit = 100000000; k < 9; ++k, unit /= 10) {
                u32 d = v / unit % 10;
                if (count || d) digit[count++] = static_cast<char>('0' + d);
            }
        }
        point = count + (exponent < 0 ? exponent : 0);
        trim();
    }

    void trim() {
        while (count && digit[count - 1] == '0') --count;
        if (count == 0) point = 0;
    }

    void round(i64 keep) {
        if (keep >= count) return;
        if (keep < 0) {
            count = point = 0;
            return;
        }
        bool up = digit[keep] > '5' || (digit[keep] == '5' && (keep + 1 < count || (keep > 0 && ((digit[keep - 1] - '0') & 1))));
        i64 was = point;
        count = keep;
        if (up) {
            while (count && digit[count - 1] == '9') --count;
            if (count) {
                ++digit[count - 1];
            } else {
                digit[0] = '1';
                count = 1;
                point = was + 1;
            }
        }
        trim();
    }

    char at(i64 i) const { return i >= 0 && i < count ? digit[i] : '0'; }
};

template <class C>
struct Whole {
    u64 value = 0;
    bool negative = false;
    bool overflow = false;
    bool bad_base = false;
    const C* end = nullptr;
};

template <class C>
Whole<C> whole(const C* s, i32 base, u64 most_positive, u64 most_negative) {
    Whole<C> w;
    w.end = s;
    if (base < 0 || base == 1 || base > 36) {
        w.bad_base = true;
        return w;
    }
    const C* p = s;
    while (blank(static_cast<i32>(*p))) ++p;
    bool negative = *p == '-';
    if (*p == '-' || *p == '+') ++p;
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && digit_value(p[2]) < 16) {
        p += 2;
        base = 16;
    }
    if (base == 0) base = *p == '0' ? 8 : 10;
    u64 limit = negative ? most_negative : most_positive;
    bool any = false;
    for (u32 d; (d = digit_value(static_cast<i32>(*p))) < static_cast<u32>(base); ++p) {
        any = true;
        if (w.overflow || w.value > (limit - d) / static_cast<u32>(base) || limit < d) w.overflow = true;
        else w.value = w.value * static_cast<u32>(base) + d;
    }
    if (!any) return w;
    w.negative = negative;
    if (w.overflow) w.value = limit;
    w.end = p;
    return w;
}

}

namespace mach {

template <class C>
i64 to_signed(const C* s, C** end, i32 base) {
    number::Whole<C> w = number::whole(s, base, 0x7FFFFFFFFFFFFFFFull, 1ull << 63);
    if (end) *end = const_cast<C*>(w.end);
    if (w.bad_base) self()->error = EINVAL;
    if (w.overflow) self()->error = ERANGE;
    return w.negative ? static_cast<i64>(0 - w.value) : static_cast<i64>(w.value);
}

template <class C>
u64 to_unsigned(const C* s, C** end, i32 base) {
    number::Whole<C> w = number::whole(s, base, ~0ull, ~0ull);
    if (end) *end = const_cast<C*>(w.end);
    if (w.bad_base) self()->error = EINVAL;
    if (w.overflow) self()->error = ERANGE;
    return w.negative && !w.overflow ? 0 - w.value : w.value;
}

inline i64 strtol(const char* s, char** end, i32 base) { return to_signed(s, end, base); }
inline u64 strtoul(const char* s, char** end, i32 base) { return to_unsigned(s, end, base); }
inline i64 wcstol(const i32* s, i32** end, i32 base) { return to_signed(s, end, base); }
inline u64 wcstoul(const i32* s, i32** end, i32 base) { return to_unsigned(s, end, base); }
inline i32 atoi(const char* s) { return static_cast<i32>(strtol(s, nullptr, 10)); }
inline i64 atol(const char* s) { return strtol(s, nullptr, 10); }

template <class C>
double to_double(const C* s, C** end) {
    number::Read r = number::read(s, number::DOUBLE);
    if (end) *end = const_cast<C*>(s) + r.used;
    if (number::out_of_range(r, number::DOUBLE)) self()->error = ERANGE;
    u64 bits = number::double_bits(r);
    double x;
    memcpy(&x, &bits, 8);
    return r.shape == number::Shape::None ? 0.0 : x;
}

template <class C>
float to_float(const C* s, C** end) {
    number::Read r = number::read(s, number::SINGLE);
    if (end) *end = const_cast<C*>(s) + r.used;
    if (number::out_of_range(r, number::SINGLE)) self()->error = ERANGE;
    u32 bits = number::single_bits(r);
    float x;
    memcpy(&x, &bits, 4);
    return r.shape == number::Shape::None ? 0.0f : x;
}

template <class C>
long double to_extended(const C* s, C** end) {
    number::Read r = number::read(s, number::EXTENDED);
    if (end) *end = const_cast<C*>(s) + r.used;
    if (number::out_of_range(r, number::EXTENDED)) self()->error = ERANGE;
    return r.shape == number::Shape::None ? 0.0L : number::extended_of(r);
}

inline double strtod(const char* s, char** end) { return to_double(s, end); }
inline float strtof(const char* s, char** end) { return to_float(s, end); }
inline long double strtold(const char* s, char** end) { return to_extended(s, end); }
inline double wcstod(const i32* s, i32** end) { return to_double(s, end); }
inline float wcstof(const i32* s, i32** end) { return to_float(s, end); }
inline long double wcstold(const i32* s, i32** end) { return to_extended(s, end); }
inline double atof(const char* s) { return strtod(s, nullptr); }

}
