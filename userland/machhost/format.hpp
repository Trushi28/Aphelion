#pragma once
#include "locale.hpp"

namespace mach::fmt {

struct Spec {
    bool left = false, plus = false, space = false, alternate = false, zero = false, wide = false;
    char conversion = 0;
    u8 bits = 32;
    bool long_double = false;
    i32 width = 0;
    i32 precision = -1;
    i32 width_at = -1, precision_at = -1, value_at = -1;
    bool width_given = false, precision_given = false;
};

constexpr i32 MAX_POSITIONS = 64;

inline bool digit(char c) { return c >= '0' && c <= '9'; }

inline i32 number_at(const char*& f) {
    i64 v = 0;
    for (; digit(*f); ++f)
        if (v < 0x80000000ll) v = v * 10 + (*f - '0');
    return v > 0x7FFFFFFF ? -1 : static_cast<i32>(v);
}

inline bool position_at(const char*& f, i32* out) {
    const char* at = f;
    if (!digit(*at)) return false;
    i32 n = number_at(at);
    if (*at != '$' || n < 1) return false;
    f = at + 1;
    *out = n - 1;
    return true;
}

inline bool parse(const char*& f, Spec* s) {
    position_at(f, &s->value_at);
    for (;; ++f) {
        if (*f == '-') s->left = true;
        else if (*f == '+') s->plus = true;
        else if (*f == ' ') s->space = true;
        else if (*f == '#') s->alternate = true;
        else if (*f == '0') s->zero = true;
        else if (*f != '\'') break;
    }
    if (*f == '*') {
        ++f;
        s->width_given = true;
        position_at(f, &s->width_at);
    } else if ((s->width = number_at(f)) < 0) {
        return false;
    }
    if (*f == '.') {
        ++f;
        if (*f == '*') {
            ++f;
            s->precision_given = true;
            position_at(f, &s->precision_at);
        } else if ((s->precision = number_at(f)) < 0) {
            return false;
        }
    }
    for (;; ++f) {
        if (*f == 'h') s->bits = s->bits == 16 ? 8 : 16;
        else if (*f == 'l') s->bits = 64;
        else if (*f == 'q' || *f == 'j' || *f == 'z' || *f == 't') s->bits = 64;
        else if (*f == 'L') s->long_double = true;
        else break;
    }
    s->conversion = *f;
    if (*f) ++f;
    char c = s->conversion;
    if (c == 'D' || c == 'U' || c == 'O') {
        s->bits = 64;
        s->conversion = static_cast<char>(c + 32);
    }
    if (c == 'S' || c == 'C') {
        s->bits = 64;
        s->conversion = static_cast<char>(c + 32);
    }
    s->wide = s->bits == 64 && (s->conversion == 's' || s->conversion == 'c');
    return true;
}

enum class Kind : u8 { None, Word, Long, Double, Extended };

inline Kind kind_of(const Spec& s) {
    switch (s.conversion) {
        case 'd': case 'i': case 'o': case 'u': case 'x': case 'X': return s.bits == 64 ? Kind::Long : Kind::Word;
        case 'c': return Kind::Word;
        case 's': case 'p': case 'n': case '@': return Kind::Long;
        case 'a': case 'A': case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': return s.long_double ? Kind::Extended : Kind::Double;
        case 'm': case '%': return Kind::None;
        default: return Kind::None;
    }
}

union Value {
    u64 whole;
    double real;
    long double extended;
};

struct Values {
    VaList args;
    Value kept[MAX_POSITIONS];
    bool positional = false;

    Value read(Kind k) {
        Value v;
        v.whole = 0;
        switch (k) {
            case Kind::Word: v.whole = static_cast<u64>(static_cast<i64>(__builtin_va_arg(args, i32))); break;
            case Kind::Long: v.whole = __builtin_va_arg(args, u64); break;
            case Kind::Double: v.real = __builtin_va_arg(args, double); break;
            case Kind::Extended: v.extended = __builtin_va_arg(args, long double); break;
            case Kind::None: break;
        }
        return v;
    }
    Value get(Kind k, i32 at) { return positional ? kept[at < 0 ? 0 : at] : read(k); }

    bool prepare(const char* f) {
        Kind kind[MAX_POSITIONS] = {};
        i32 count = 0;
        auto want = [&](i32 at, Kind k) {
            if (at >= MAX_POSITIONS) return false;
            if (at < 0) return true;
            positional = true;
            kind[at] = k;
            if (at >= count) count = at + 1;
            return true;
        };
        while (*f) {
            if (*f++ != '%') continue;
            Spec s;
            if (!parse(f, &s)) return true;
            if (!want(s.width_at, Kind::Word) || !want(s.precision_at, Kind::Word) || !want(s.value_at, kind_of(s))) return false;
            if (!positional) return true;
        }
        for (i32 i = 0; i < count; ++i) kept[i] = read(kind[i] == Kind::None ? Kind::Long : kind[i]);
        return true;
    }
};

template <class S>
struct Out {
    S& sink;
    char kept[256];
    u32 used = 0;
    u64 total = 0;
    bool failed = false;

    explicit Out(S& s) : sink(s) {}
    void flush() {
        if (used && !failed && !sink.put(kept, used)) failed = true;
        used = 0;
    }
    void put(char c) {
        if (used == sizeof(kept)) flush();
        kept[used++] = c;
        ++total;
    }
    void text(const char* s, u64 n) {
        total += n;
        if (n > sizeof(kept) - used) flush();
        if (n > sizeof(kept)) {
            if (!failed && !sink.put(s, n)) failed = true;
            return;
        }
        memcpy(kept + used, s, n);
        used += static_cast<u32>(n);
    }
    void repeat(char c, i64 n) {
        for (; n > 0; --n) put(c);
    }
};

struct Prefix {
    char text[4];
    u32 length = 0;
    void add(char c) { text[length++] = c; }
};

template <class S, class F>
void framed(Out<S>& out, const Spec& s, const Prefix& prefix, i64 body, bool zeros, F&& inside) {
    i64 spare = s.width - body - prefix.length;
    bool fill = s.zero && !s.left && zeros;
    if (!s.left && !fill) out.repeat(' ', spare);
    out.text(prefix.text, prefix.length);
    if (fill) out.repeat('0', spare);
    inside();
    if (s.left) out.repeat(' ', spare);
}

inline Prefix sign_of(const Spec& s, bool negative) {
    Prefix p;
    if (negative) p.add('-');
    else if (s.plus) p.add('+');
    else if (s.space) p.add(' ');
    return p;
}

struct Exponent {
    char text[8];
    u32 length = 0;
    Exponent(char letter, i64 value, u32 least_digits) {
        text[length++] = letter;
        text[length++] = value < 0 ? '-' : '+';
        u64 v = static_cast<u64>(value < 0 ? -value : value);
        char part[6];
        u32 n = 0;
        do part[n++] = static_cast<char>('0' + v % 10);
        while (v /= 10);
        while (n < least_digits) part[n++] = '0';
        while (n) text[length++] = part[--n];
    }
};

struct Real {
    bool negative = false, infinite = false, invalid = false;
    u64 mantissa = 0;
    i32 exponent = 0;
    i32 precision = 53;
};

inline Real parts_of(double x) {
    u64 b;
    memcpy(&b, &x, 8);
    Real r;
    r.negative = b >> 63;
    u32 field = static_cast<u32>(b >> 52) & 0x7FF;
    u64 fraction = b & ((1ull << 52) - 1);
    if (field == 0x7FF) {
        r.infinite = fraction == 0;
        r.invalid = fraction != 0;
        return r;
    }
    r.mantissa = field ? fraction | 1ull << 52 : fraction;
    r.exponent = static_cast<i32>(field ? field : 1) - 1075;
    return r;
}

inline Real parts_of(long double x) {
    number::ExtendedBits b = number::bits_of(x);
    Real r;
    r.precision = 64;
    r.negative = b.head >> 15;
    u32 field = b.head & 0x7FFF;
    if (field == 0x7FFF) {
        r.infinite = (b.mantissa << 1) == 0;
        r.invalid = !r.infinite;
        return r;
    }
    r.mantissa = b.mantissa;
    r.exponent = static_cast<i32>(field ? field : 1) - 16446;
    return r;
}

template <class S>
void put_hex(Out<S>& out, const Spec& s, Real r, Prefix prefix, bool upper) {
    const char* alphabet = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    i32 places = r.precision == 64 ? 15 : 13;
    i32 lead = places * 4;
    u64 m = r.mantissa;
    i64 exponent = 0;
    if (m) {
        i32 shift = r.precision - 1 - number::top_bit(m);
        m <<= shift;
        exponent = r.exponent - shift + lead;
    }
    u64 head = m >> lead, rest = m & ((1ull << lead) - 1);
    i64 precision = s.precision;
    if (precision < 0) {
        precision = places;
        while (precision && !(rest >> (4 * (places - precision)) & 15)) --precision;
    } else if (precision < places) {
        u32 drop = static_cast<u32>(places - precision) * 4;
        u64 low = rest & ((1ull << drop) - 1), half = 1ull << (drop - 1);
        u64 keep = m >> drop;
        bool up = low > half || (low == half && (keep & 1));
        u64 next = keep + up;
        if (up && next == 0) {
            head = 1;
            rest = 0;
            exponent += 4;
        } else {
            head = precision ? next >> (4 * precision) : next;
            rest = (precision ? next & ((1ull << (4 * precision)) - 1) : 0) << drop;
            if (head > 15) {
                head >>= 4;
                exponent += 4;
            }
        }
    }
    prefix.add('0');
    prefix.add(upper ? 'X' : 'x');
    bool dot = precision > 0 || s.alternate;
    Exponent e(upper ? 'P' : 'p', exponent, 1);
    framed(out, s, prefix, 1 + dot + precision + e.length, true, [&] {
        out.put(alphabet[head & 15]);
        if (dot) out.put('.');
        for (i64 i = 0; i < precision; ++i) out.put(i < places ? alphabet[rest >> (4 * (places - 1 - i)) & 15] : '0');
        out.text(e.text, e.length);
    });
}

template <class S>
[[gnu::noinline]] void put_real(Out<S>& out, const Spec& s, const Real& r) {
    bool upper = s.conversion < 'a';
    char c = upper ? static_cast<char>(s.conversion + 32) : s.conversion;
    if (r.invalid || r.infinite) {
        const char* word = r.invalid ? (upper ? "NAN" : "nan") : upper ? "INF" : "inf";
        framed(out, s, sign_of(s, r.negative && !r.invalid), 3, false, [&] { out.text(word, 3); });
        return;
    }
    Prefix prefix = sign_of(s, r.negative);
    if (c == 'a') return put_hex(out, s, r, prefix, upper);
    number::Digits d;
    d.expand(r.mantissa, r.exponent);
    i64 precision = s.precision < 0 ? 6 : s.precision;
    bool scientific = c == 'e';
    if (c == 'g') {
        if (precision == 0) precision = 1;
        d.round(precision);
        i64 exponent = d.count ? d.point - 1 : 0;
        scientific = exponent < -4 || exponent >= precision;
        i64 places = scientific ? precision - 1 : precision - 1 - exponent;
        i64 present = d.count == 0 ? 0 : scientific ? d.count - 1 : most<i64>(d.count - d.point, 0);
        precision = s.alternate ? places : least(places, present);
    } else {
        d.round(scientific ? precision + 1 : precision + d.point);
    }
    bool dot = precision > 0 || s.alternate;
    if (scientific) {
        Exponent e(upper ? 'E' : 'e', d.count ? d.point - 1 : 0, 2);
        framed(out, s, prefix, 1 + dot + precision + e.length, true, [&] {
            out.put(d.at(0));
            if (dot) out.put('.');
            for (i64 i = 1; i <= precision; ++i) out.put(d.at(i));
            out.text(e.text, e.length);
        });
        return;
    }
    i64 before = most<i64>(d.point, 1);
    framed(out, s, prefix, before + dot + precision, true, [&] {
        for (i64 i = d.point - before; i < d.point; ++i) out.put(d.at(i));
        if (dot) out.put('.');
        for (i64 i = 0; i < precision; ++i) out.put(d.at(d.point + i));
    });
}

template <class S>
void put_whole(Out<S>& out, const Spec& s, u64 raw) {
    char c = s.conversion;
    Prefix prefix;
    u32 base = c == 'o' ? 8 : c == 'x' || c == 'X' || c == 'p' ? 16 : 10;
    if (c == 'd' || c == 'i') {
        i64 v = s.bits == 64 ? static_cast<i64>(raw) : s.bits == 16 ? static_cast<i16>(raw) : s.bits == 8 ? static_cast<i8>(raw) : static_cast<i32>(raw);
        prefix = sign_of(s, v < 0);
        raw = v < 0 ? 0 - static_cast<u64>(v) : static_cast<u64>(v);
    } else if (c != 'p') {
        raw = s.bits == 64 ? raw : s.bits == 16 ? static_cast<u16>(raw) : s.bits == 8 ? static_cast<u8>(raw) : static_cast<u32>(raw);
    }
    if (c == 'p' || (s.alternate && base == 16 && raw)) {
        prefix.add('0');
        prefix.add(c == 'X' ? 'X' : 'x');
    }
    const char* alphabet = c == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
    char part[24];
    i64 n = 0;
    for (u64 v = raw; v; v /= base) part[n++] = alphabet[v % base];
    i64 zeros = (s.precision < 0 ? 1 : s.precision) - n;
    if (s.alternate && base == 8 && zeros <= 0 && (n == 0 || part[n - 1] != '0')) zeros = 1;
    zeros = most<i64>(zeros, 0);
    framed(out, s, prefix, n + zeros, s.precision < 0, [&] {
        out.repeat('0', zeros);
        for (i64 i = n; i-- > 0;) out.put(part[i]);
    });
}

template <class S>
bool put_wide(Out<S>& out, const Spec& s, const i32* text) {
    char part[4];
    i64 bytes = 0;
    u64 count = 0;
    bool utf8 = utf8_now();
    for (; text[count]; ++count) {
        if (s.precision >= 0 && bytes >= s.precision) break;
        u64 n = encode(part, text[count], utf8);
        if (n == BAD_SEQUENCE) return false;
        if (s.precision >= 0 && bytes + static_cast<i64>(n) > s.precision) break;
        bytes += static_cast<i64>(n);
    }
    framed(out, s, Prefix{}, bytes, false, [&] {
        for (u64 i = 0; i < count; ++i) out.text(part, encode(part, text[i], utf8));
    });
    return true;
}

template <class S>
i32 format(S& sink, const char* f, VaList args) {
    Out<S> out(sink);
    Values values;
    __builtin_va_copy(values.args, args);
    i32 saved = self()->error;
    if (!values.prepare(f)) return static_cast<i32>(fail(EINVAL));
    while (*f) {
        const char* plain = f;
        while (*f && *f != '%') ++f;
        out.text(plain, static_cast<u64>(f - plain));
        if (!*f) break;
        ++f;
        Spec s;
        if (!parse(f, &s)) return static_cast<i32>(fail(EOVERFLOW));
        if (s.width_given) {
            i32 w = static_cast<i32>(values.get(Kind::Word, s.width_at).whole);
            s.left |= w < 0;
            s.width = w < 0 ? static_cast<i32>(0u - static_cast<u32>(w)) : w;
            if (s.width < 0) return static_cast<i32>(fail(EOVERFLOW));
        }
        if (s.precision_given) s.precision = most(static_cast<i32>(values.get(Kind::Word, s.precision_at).whole), -1);
        Value v = values.get(kind_of(s), s.value_at);
        switch (s.conversion) {
            case 0: break;
            case '%': out.put('%'); break;
            case 'm': {
                const char* text = strerror(saved);
                u64 n = s.precision < 0 ? strlen(text) : strnlen(text, static_cast<u64>(s.precision));
                framed(out, s, Prefix{}, static_cast<i64>(n), false, [&] { out.text(text, n); });
                break;
            }
            case 'n': {
                void* at = reinterpret_cast<void*>(v.whole);
                if (s.bits == 64) *static_cast<i64*>(at) = static_cast<i64>(out.total);
                else if (s.bits == 16) *static_cast<i16*>(at) = static_cast<i16>(out.total);
                else if (s.bits == 8) *static_cast<i8*>(at) = static_cast<i8>(out.total);
                else *static_cast<i32*>(at) = static_cast<i32>(out.total);
                break;
            }
            case 'c':
                if (s.wide) {
                    char part[4];
                    u64 n = encode(part, static_cast<i32>(v.whole), utf8_now() || requires { S::UNITS; });
                    if (n == BAD_SEQUENCE) return -1;
                    framed(out, s, Prefix{}, static_cast<i64>(n), false, [&] { out.text(part, n); });
                } else {
                    framed(out, s, Prefix{}, 1, false, [&] { out.put(static_cast<char>(v.whole)); });
                }
                break;
            case 's':
                if constexpr (requires { S::UNITS; }) {
                    if (s.wide && v.whole) {
                        u64 n = 0;
                        const char* text = sink.units(reinterpret_cast<const u16*>(v.whole), s.precision, &n);
                        framed(out, s, Prefix{}, static_cast<i64>(n), false, [&] { out.text(text, n); });
                        break;
                    }
                }
                if (s.wide && v.whole) {
                    if (!put_wide(out, s, reinterpret_cast<const i32*>(v.whole))) return -1;
                } else {
                    const char* text = v.whole ? reinterpret_cast<const char*>(v.whole) : "(null)";
                    u64 n = s.precision < 0 ? strlen(text) : strnlen(text, static_cast<u64>(s.precision));
                    framed(out, s, Prefix{}, static_cast<i64>(n), false, [&] { out.text(text, n); });
                }
                break;
            case 'p':
            case 'd': case 'i': case 'o': case 'u': case 'x': case 'X': put_whole(out, s, v.whole); break;
            case 'a': case 'A': case 'e': case 'E': case 'f': case 'F': case 'g': case 'G':
                put_real(out, s, s.long_double ? parts_of(v.extended) : parts_of(v.real));
                break;
            case '@':
                if constexpr (requires { sink.object(v.whole, nullptr); }) {
                    u64 n = 0;
                    const char* text = sink.object(v.whole, &n);
                    framed(out, s, Prefix{}, static_cast<i64>(n), false, [&] { out.text(text, n); });
                    break;
                }
                [[fallthrough]];
            default: out.put(s.conversion); break;
        }
        if (out.total > 0x7FFFFFFF) return static_cast<i32>(fail(EOVERFLOW));
    }
    out.flush();
    __builtin_va_end(values.args);
    return out.failed ? -1 : static_cast<i32>(out.total);
}

struct TextSink {
    char* to;
    u64 room;
    bool put(const char* s, u64 n) {
        u64 take = least(n, room);
        memcpy(to, s, take);
        to += take;
        room -= take;
        return true;
    }
};

}

namespace mach {

inline i32 vsnprintf(char* to, u64 room, const char* f, VaList args) {
    char none;
    fmt::TextSink sink{ room ? to : &none, room ? room - 1 : 0 };
    i32 n = fmt::format(sink, f, args);
    if (room) *sink.to = 0;
    return n;
}
inline i32 vsprintf(char* to, const char* f, VaList args) { return vsnprintf(to, 0x7FFFFFFF, f, args); }

inline i32 snprintf(char* to, u64 room, const char* f, ...) {
    VaList args;
    __builtin_va_start(args, f);
    i32 n = vsnprintf(to, room, f, args);
    __builtin_va_end(args);
    return n;
}
inline i32 sprintf(char* to, const char* f, ...) {
    VaList args;
    __builtin_va_start(args, f);
    i32 n = vsprintf(to, f, args);
    __builtin_va_end(args);
    return n;
}

}
