#pragma once
#include <cosmos/types.hpp>

namespace pehost::decimal {

constexpr u32 LIMBS = 128;
constexpr u32 KEPT_DIGITS = 800;
constexpr u32 TEXT_DIGITS = 1400;
constexpr i64 EXPONENT_CLAMP = 1000000000;

struct Target {
    i32 precision;
    i32 lowest;
    u32 all_ones;
};

constexpr Target BINARY64{ 53, -1022, 0x7FF };
constexpr Target BINARY32{ 24, -126, 0xFF };

enum class Range : u8 { Ok, Overflow, Underflow };

struct Parsed {
    u64 used;
    u64 bits;
    Range range;
};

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

    void times_power_of_five(u32 k) {
        for (; k >= 13; k -= 13) scale(1220703125u, 0);
        u32 rest = 1;
        for (; k; --k) rest *= 5;
        if (rest != 1) scale(rest, 0);
    }

    u32 bits() const { return n ? n * 32 - static_cast<u32>(__builtin_clz(limb[n - 1])) : 0; }

    void shift_left(u32 by) {
        if (n == 0 || by == 0) return;
        u32 whole = by / 32, part = by % 32;
        u32 top = part ? limb[n - 1] >> (32 - part) : 0;
        for (u32 i = n; i-- > 0;) {
            u32 low = part && i ? limb[i - 1] >> (32 - part) : 0;
            limb[i + whole] = part ? (limb[i] << part) | low : limb[i];
        }
        for (u32 i = 0; i < whole; ++i) limb[i] = 0;
        n += whole;
        if (top) limb[n++] = top;
    }

    bool at_least(const Big& o) const {
        if (n != o.n) return n > o.n;
        for (u32 i = n; i-- > 0;)
            if (limb[i] != o.limb[i]) return limb[i] > o.limb[i];
        return true;
    }

    void subtract(const Big& o) {
        u64 borrow = 0;
        for (u32 i = 0; i < n; ++i) {
            u64 d = static_cast<u64>(limb[i]) - (i < o.n ? o.limb[i] : 0) - borrow;
            limb[i] = static_cast<u32>(d);
            borrow = (d >> 32) & 1;
        }
        while (n && limb[n - 1] == 0) --n;
    }

    u32 divide(u32 by) {
        u64 rest = 0;
        for (u32 i = n; i-- > 0;) {
            rest = (rest << 32) | limb[i];
            limb[i] = static_cast<u32>(rest / by);
            rest %= by;
        }
        while (n && limb[n - 1] == 0) --n;
        return static_cast<u32>(rest);
    }
};

inline u64 infinity(const Target& t) { return static_cast<u64>(t.all_ones) << (t.precision - 1); }

inline u64 assemble(u64 q, i64 exponent, bool sticky, const Target& t, Range* range) {
    *range = Range::Ok;
    u32 lead = static_cast<u32>(__builtin_clzll(q));
    q <<= lead;
    i64 top = exponent - lead + 63;
    bool normal = top >= t.lowest;
    i64 keep = normal ? t.precision : t.precision - (t.lowest - top);
    if (keep < 0) {
        *range = Range::Underflow;
        return 0;
    }
    u32 drop = static_cast<u32>(64 - keep);
    u64 mantissa = drop == 64 ? 0 : q >> drop;
    u64 rest = drop == 64 ? q : q & ((1ull << drop) - 1);
    u64 half = 1ull << (drop - 1);
    if (rest > half || (rest == half && (sticky || (mantissa & 1)))) ++mantissa;
    if (!normal) {
        if (mantissa == 0) *range = Range::Underflow;
        return mantissa;
    }
    i64 field = top - t.lowest;
    if (field >= t.all_ones) {
        *range = Range::Overflow;
        return infinity(t);
    }
    u64 bits = (static_cast<u64>(field) << (t.precision - 1)) + mantissa;
    if (bits >= infinity(t)) {
        *range = Range::Overflow;
        return infinity(t);
    }
    return bits;
}

inline u64 convert(Big& number, u32 digits, i64 power, bool sticky, const Target& t, Range* range) {
    if (static_cast<i64>(digits) + power > 310) {
        *range = Range::Overflow;
        return infinity(t);
    }
    if (static_cast<i64>(digits) + power < -330) {
        *range = Range::Underflow;
        return 0;
    }
    Big below;
    below.set(1);
    if (power >= 0) number.times_power_of_five(static_cast<u32>(power));
    else below.times_power_of_five(static_cast<u32>(-power));
    i64 shift = 63 + static_cast<i64>(below.bits()) - static_cast<i64>(number.bits());
    if (shift >= 0) number.shift_left(static_cast<u32>(shift));
    else below.shift_left(static_cast<u32>(-shift));
    below.shift_left(63);
    u64 q = 0;
    for (u32 i = 0; i < 64; ++i) {
        q <<= 1;
        if (number.at_least(below)) {
            number.subtract(below);
            q |= 1;
        }
        number.shift_left(1);
    }
    return assemble(q, power - shift, sticky || number.n != 0, t, range);
}

template <class C>
inline u32 hex_value(C c) {
    if (c >= '0' && c <= '9') return static_cast<u32>(c - '0');
    if (c >= 'a' && c <= 'f') return static_cast<u32>(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return static_cast<u32>(c - 'A' + 10);
    return 16;
}

template <class C>
inline bool word_at(const C* s, const char* word) {
    for (; *word; ++s, ++word) {
        C c = *s >= 'A' && *s <= 'Z' ? static_cast<C>(*s + 32) : *s;
        if (c != static_cast<C>(*word)) return false;
    }
    return true;
}

template <class C>
inline const C* read_exponent(const C* p, i64* value) {
    const C* q = p + 1;
    bool minus = *q == '-';
    if (*q == '-' || *q == '+') ++q;
    if (*q < '0' || *q > '9') return p;
    i64 e = 0;
    for (; *q >= '0' && *q <= '9'; ++q)
        if (e < EXPONENT_CLAMP) e = e * 10 + (*q - '0');
    *value = minus ? -e : e;
    return q;
}

template <class C>
Parsed parse(const C* text, const Target& t) {
    const C* p = text;
    while (*p == ' ' || (*p >= '\t' && *p <= '\r')) ++p;
    bool negative = *p == '-';
    if (*p == '-' || *p == '+') ++p;
    u64 sign = negative ? 1ull << (t.precision == 53 ? 63 : 31) : 0;
    auto done = [&](const C* end, u64 bits, Range range) { return Parsed{ static_cast<u64>(end - text), bits | sign, range }; };

    if (word_at(p, "inf")) return done(p + (word_at(p + 3, "inity") ? 8 : 3), infinity(t), Range::Ok);
    if (word_at(p, "nan")) {
        p += 3;
        if (*p == '(') {
            const C* q = p + 1;
            while (*q == '_' || (*q >= '0' && *q <= '9') || (*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z')) ++q;
            if (*q == ')') p = q + 1;
        }
        return done(p, infinity(t) | (1ull << (t.precision - 2)), Range::Ok);
    }

    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && (hex_value(p[2]) < 16 || (p[2] == '.' && hex_value(p[3]) < 16))) {
        p += 2;
        u64 q = 0;
        i64 power = 0;
        bool sticky = false, fraction = false;
        for (;; ++p) {
            if (*p == '.' && !fraction) {
                fraction = true;
                continue;
            }
            u32 v = hex_value(*p);
            if (v > 15) break;
            if (q >> 60) {
                sticky = sticky || v != 0;
                if (!fraction) power += 4;
            } else {
                q = q << 4 | v;
                if (fraction) power -= 4;
            }
        }
        i64 e = 0;
        if (*p == 'p' || *p == 'P') p = read_exponent(p, &e);
        if (q == 0) return done(p, 0, Range::Ok);
        Range range;
        u64 bits = assemble(q, power + e, sticky, t, &range);
        return done(p, bits, range);
    }

    Big number;
    u32 digits = 0;
    u64 small = 0;
    i64 power = 0;
    bool sticky = false, fraction = false, any = false;
    for (;; ++p) {
        if (*p == '.' && !fraction) {
            fraction = true;
            continue;
        }
        if (*p < '0' || *p > '9') break;
        any = true;
        u32 v = static_cast<u32>(*p - '0');
        if (digits == 0 && v == 0) {
            if (fraction) --power;
        } else if (digits < KEPT_DIGITS) {
            if (digits < 19) small = small * 10 + v;
            else if (digits == 19) {
                number.set(small);
                number.scale(10, v);
            } else number.scale(10, v);
            ++digits;
            if (fraction) --power;
        } else {
            sticky = sticky || v != 0;
            if (!fraction) ++power;
        }
    }
    if (!any) return Parsed{ 0, 0, Range::Ok };
    i64 e = 0;
    if (*p == 'e' || *p == 'E') p = read_exponent(p, &e);
    if (digits == 0) return done(p, 0, Range::Ok);
    if (digits <= 19) number.set(small);
    Range range;
    u64 bits = convert(number, digits, power + e, sticky, t, &range);
    return done(p, bits, range);
}

struct Text {
    char digit[TEXT_DIGITS];
    u32 count;
    i32 point;
};

inline void put_nine(Text& out, u32 v, bool skip) {
    char part[9];
    for (u32 i = 9; i-- > 0; v /= 10) part[i] = static_cast<char>('0' + v % 10);
    for (u32 i = 0; i < 9; ++i) {
        if (skip && out.count == 0 && part[i] == '0') continue;
        out.digit[out.count++] = part[i];
    }
}

inline void expand(u64 bits, Text& out) {
    out.count = 0;
    out.point = 0;
    u64 mantissa = bits & ((1ull << 52) - 1);
    i32 field = static_cast<i32>((bits >> 52) & 0x7FF);
    if (field) mantissa |= 1ull << 52;
    else field = 1;
    if (mantissa == 0) return;
    i32 exponent = field - 1075;

    Big whole;
    whole.set(exponent >= 0 ? mantissa : (exponent > -64 ? mantissa >> -exponent : 0));
    if (exponent > 0) whole.shift_left(static_cast<u32>(exponent));
    u32 nine[36];
    u32 parts = 0;
    while (whole.n) nine[parts++] = whole.divide(1000000000u);
    while (parts) put_nine(out, nine[--parts], true);
    out.point = static_cast<i32>(out.count);
    if (exponent >= 0) return;

    u32 below = static_cast<u32>(-exponent);
    Big part;
    part.set(below < 64 ? mantissa & ((1ull << below) - 1) : mantissa);
    u32 word = below / 32, bit = below % 32;
    bool leading = out.count == 0;
    while (part.n) {
        part.scale(1000000000u, 0);
        u64 high = 0;
        for (u32 i = part.n; i-- > word;) high = high << 32 | part.limb[i];
        u32 taken = static_cast<u32>(high >> bit);
        if (part.n > word) {
            part.limb[word] &= bit ? (1u << bit) - 1 : 0;
            part.n = word + 1;
            while (part.n && part.limb[part.n - 1] == 0) --part.n;
        }
        u32 had = out.count;
        put_nine(out, taken, leading);
        if (leading) {
            out.point -= static_cast<i32>(9 - (out.count - had));
            leading = out.count == 0;
        }
    }
    while (out.count && out.digit[out.count - 1] == '0') --out.count;
}

inline void round_to(Text& out, i64 keep) {
    if (keep >= static_cast<i64>(out.count)) return;
    if (keep < 0) {
        out.count = 0;
        return;
    }
    u32 k = static_cast<u32>(keep);
    bool up = out.digit[k] > '5';
    if (out.digit[k] == '5') up = k + 1 < out.count || (k > 0 && ((out.digit[k - 1] - '0') & 1));
    out.count = k;
    if (!up) {
        while (out.count && out.digit[out.count - 1] == '0') --out.count;
        return;
    }
    while (out.count && out.digit[out.count - 1] == '9') --out.count;
    if (out.count) {
        ++out.digit[out.count - 1];
        return;
    }
    out.digit[0] = '1';
    out.count = 1;
    ++out.point;
}

}
