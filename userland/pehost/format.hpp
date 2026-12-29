#pragma once
#include "decimal.hpp"

namespace pehost::fmt {

using VaList = PEHOST_VA_LIST;

enum class Style : u8 { Legacy, Universal };

namespace detail {

constexpr u32 BUFFER = 128;

template <class S>
struct Out {
    S& sink;
    char buf[BUFFER];
    u32 length = 0;
    u64 total = 0;

    explicit Out(S& s) : sink(s) {}

    void flush() {
        if (length) sink.put(buf, length);
        length = 0;
    }

    void put(char c) {
        if (length == BUFFER) flush();
        buf[length++] = c;
        ++total;
    }

    void pad(char c, u64 n) {
        while (n--) put(c);
    }

    void text(const char* s, u64 n) {
        for (u64 i = 0; i < n; ++i) put(s[i]);
    }
};

struct Spec {
    bool left = false, plus = false, space = false, alt = false, zero = false;
    i64 width = 0;
    i64 precision = -1;
    u32 bits = 32;
    bool wide = false;
    bool narrow = false;
    char conv = 0;
};

inline u64 string_length(const char* s, i64 limit) {
    u64 n = 0;
    while (s[n] && (limit < 0 || static_cast<i64>(n) < limit)) ++n;
    return n;
}

template <class S>
void put_exponent(Out<S>& out, char letter, i32 value, u32 least) {
    out.put(letter);
    out.put(value < 0 ? '-' : '+');
    u32 v = static_cast<u32>(value < 0 ? -value : value);
    char part[8];
    u32 n = 0;
    do {
        part[n++] = static_cast<char>('0' + v % 10);
        v /= 10;
    } while (v || n < least);
    while (n) out.put(part[--n]);
}

inline u32 exponent_width(i32 value, u32 least) {
    u32 v = static_cast<u32>(value < 0 ? -value : value);
    u32 n = 1;
    while (v >= 10) {
        v /= 10;
        ++n;
    }
    return 2 + (n > least ? n : least);
}

template <class S>
void put_digits(Out<S>& out, const decimal::Text& t, i64 from, i64 count) {
    for (i64 i = from; count > 0; ++i, --count) out.put(i >= 0 && i < static_cast<i64>(t.count) ? t.digit[i] : '0');
}

template <class S>
void framed(Out<S>& out, const Spec& sp, const char* prefix, u32 prefix_length, u64 body, bool zeros_allowed, auto&& inside) {
    u64 used = prefix_length + body;
    u64 pad = static_cast<u64>(sp.width) > used ? static_cast<u64>(sp.width) - used : 0;
    bool zeros = sp.zero && !sp.left && zeros_allowed;
    if (!sp.left && !zeros) out.pad(' ', pad);
    out.text(prefix, prefix_length);
    if (zeros) out.pad('0', pad);
    inside();
    if (sp.left) out.pad(' ', pad);
}

template <class S>
bool put_float(Out<S>& out, const Spec& sp, u64 bits, Style style) {
    char prefix[4];
    u32 np = 0;
    if (bits >> 63) prefix[np++] = '-';
    else if (sp.plus) prefix[np++] = '+';
    else if (sp.space) prefix[np++] = ' ';
    bool upper = sp.conv >= 'A' && sp.conv <= 'Z';
    char conv = upper ? static_cast<char>(sp.conv + 32) : sp.conv;
    u64 fraction = bits & ((1ull << 52) - 1);
    u32 field = static_cast<u32>((bits >> 52) & 0x7FF);

    if (field == 0x7FF) {
        if (style == Style::Legacy) return false;
        const char* word = "inf";
        if (fraction) word = !(fraction >> 51) ? "nan(snan)" : (bits >> 63) && fraction == 1ull << 51 ? "nan(ind)" : "nan";
        u64 n = string_length(word, -1);
        framed(out, sp, prefix, np, n, false, [&] {
            for (u64 i = 0; i < n; ++i) out.put(upper && word[i] >= 'a' && word[i] <= 'z' ? static_cast<char>(word[i] - 32) : word[i]);
        });
        return true;
    }

    if (conv == 'a') {
        i64 precision = sp.precision < 0 ? 13 : sp.precision;
        i32 exponent = field ? static_cast<i32>(field) - 1023 : (fraction ? -1022 : 0);
        u64 value = fraction | (field ? 1ull << 52 : 0);
        if (precision < 13) {
            u32 drop = static_cast<u32>(13 - precision) * 4;
            u64 rest = value & ((1ull << drop) - 1), half = 1ull << (drop - 1);
            value >>= drop;
            if (rest > half || (rest == half && (value & 1))) ++value;
            value <<= drop;
        }
        prefix[np++] = '0';
        prefix[np++] = upper ? 'X' : 'x';
        bool dot = precision > 0 || sp.alt;
        const char* alphabet = upper ? "0123456789ABCDEF" : "0123456789abcdef";
        framed(out, sp, prefix, np, 1 + (dot ? 1 : 0) + static_cast<u64>(precision) + exponent_width(exponent, 1), true, [&] {
            out.put(alphabet[value >> 52]);
            if (dot) out.put('.');
            for (i64 i = 0; i < precision; ++i) out.put(i < 13 ? alphabet[(value >> (48 - i * 4)) & 15] : '0');
            put_exponent(out, upper ? 'P' : 'p', exponent, 1);
        });
        return true;
    }

    decimal::Text t;
    decimal::expand(bits, t);
    i64 precision = sp.precision < 0 ? 6 : sp.precision;
    u32 least = style == Style::Legacy ? 3 : 2;
    bool scientific = conv == 'e';
    if (conv == 'g') {
        if (precision == 0) precision = 1;
        decimal::round_to(t, precision);
        i64 exponent = t.count ? t.point - 1 : 0;
        scientific = exponent < -4 || exponent >= precision;
        precision = scientific ? precision - 1 : precision - 1 - exponent;
        if (!sp.alt) {
            i64 present = scientific ? static_cast<i64>(t.count) - 1 : static_cast<i64>(t.count) - t.point;
            if (t.count == 0 || present < 0) present = 0;
            if (precision > present) precision = present;
        }
    } else {
        decimal::round_to(t, scientific ? precision + 1 : precision + t.point);
    }
    bool dot = precision > 0 || sp.alt;
    if (scientific) {
        i32 exponent = t.count ? t.point - 1 : 0;
        framed(out, sp, prefix, np, 1 + (dot ? 1 : 0) + static_cast<u64>(precision) + exponent_width(exponent, least), true, [&] {
            put_digits(out, t, 0, 1);
            if (dot) out.put('.');
            put_digits(out, t, 1, precision);
            put_exponent(out, upper ? 'E' : 'e', exponent, least);
        });
        return true;
    }
    i64 point = t.count ? t.point : 0;
    i64 whole = point > 0 ? point : 1;
    framed(out, sp, prefix, np, static_cast<u64>(whole) + (dot ? 1 : 0) + static_cast<u64>(precision), true, [&] {
        put_digits(out, t, point - whole, whole);
        if (dot) out.put('.');
        put_digits(out, t, point, precision);
    });
    return true;
}

}

template <class S>
i64 format(S& sink, const char* f, VaList args, Style style = Style::Legacy) {
    detail::Out<S> out(sink);
    while (*f) {
        if (*f != '%') {
            out.put(*f++);
            continue;
        }
        ++f;
        detail::Spec sp;
        for (;; ++f) {
            if (*f == '-') sp.left = true;
            else if (*f == '+') sp.plus = true;
            else if (*f == ' ') sp.space = true;
            else if (*f == '#') sp.alt = true;
            else if (*f == '0') sp.zero = true;
            else break;
        }
        if (*f == '*') {
            i32 w = __builtin_va_arg(args, i32);
            if (w < 0) {
                sp.left = true;
                w = -w;
            }
            sp.width = w;
            ++f;
        } else {
            while (*f >= '0' && *f <= '9') {
                if (sp.width < 100000000) sp.width = sp.width * 10 + (*f - '0');
                ++f;
            }
        }
        if (*f == '.') {
            ++f;
            sp.precision = 0;
            if (*f == '*') {
                i32 p = __builtin_va_arg(args, i32);
                sp.precision = p < 0 ? -1 : p;
                ++f;
            } else {
                while (*f >= '0' && *f <= '9') {
                    if (sp.precision < 100000000) sp.precision = sp.precision * 10 + (*f - '0');
                    ++f;
                }
            }
        }
        if (f[0] == 'h' && f[1] == 'h') {
            sp.bits = 8;
            f += 2;
        } else if (f[0] == 'h') {
            sp.bits = 16;
            sp.narrow = true;
            ++f;
        } else if (f[0] == 'l' && f[1] == 'l') {
            sp.bits = 64;
            f += 2;
        } else if (f[0] == 'l' || f[0] == 'w') {
            sp.bits = 32;
            sp.wide = true;
            ++f;
        } else if (f[0] == 'L') {
            ++f;
        } else if (f[0] == 'I' && f[1] == '6' && f[2] == '4') {
            sp.bits = 64;
            f += 3;
        } else if (f[0] == 'I' && f[1] == '3' && f[2] == '2') {
            sp.bits = 32;
            f += 3;
        } else if (f[0] == 'z' || f[0] == 't' || f[0] == 'j' || f[0] == 'I') {
            sp.bits = f[0] == 'j' ? 64 : sizeof(uptr) * 8;
            ++f;
        }
        sp.conv = *f;
        if (*f) ++f;
        if (sp.conv == 'S' || sp.conv == 'C') {
            sp.wide = !sp.narrow;
            sp.conv = static_cast<char>(sp.conv + 32);
        }

        switch (sp.conv) {
            case '%':
                out.put('%');
                break;
            case 'c': {
                i32 raw = __builtin_va_arg(args, i32);
                if (sp.wide && static_cast<u16>(raw) > 0xFF) {
                    out.flush();
                    return -1;
                }
                char c = static_cast<char>(raw);
                u64 pad = sp.width > 1 ? static_cast<u64>(sp.width - 1) : 0;
                if (!sp.left) out.pad(' ', pad);
                out.put(c);
                if (sp.left) out.pad(' ', pad);
                break;
            }
            case 's': {
                if (sp.wide) {
                    static const u16 none[] = { '(', 'n', 'u', 'l', 'l', ')', 0 };
                    const u16* w = __builtin_va_arg(args, const u16*);
                    if (!w) w = none;
                    u64 n = 0;
                    while ((sp.precision < 0 || static_cast<i64>(n) < sp.precision) && w[n]) {
                        if (w[n] > 0xFF) {
                            out.flush();
                            return -1;
                        }
                        ++n;
                    }
                    detail::framed(out, sp, "", 0, n, false, [&] {
                        for (u64 i = 0; i < n; ++i) out.put(static_cast<char>(w[i]));
                    });
                    break;
                }
                const char* s = __builtin_va_arg(args, const char*);
                if (!s) s = "(null)";
                u64 n = detail::string_length(s, sp.precision);
                u64 pad = static_cast<u64>(sp.width) > n ? static_cast<u64>(sp.width) - n : 0;
                if (!sp.left) out.pad(' ', pad);
                out.text(s, n);
                if (sp.left) out.pad(' ', pad);
                break;
            }
            case 'd':
            case 'i':
            case 'u':
            case 'o':
            case 'x':
            case 'X':
            case 'p': {
                bool is_signed = sp.conv == 'd' || sp.conv == 'i';
                u32 base = sp.conv == 'o' ? 8 : (sp.conv == 'x' || sp.conv == 'X' || sp.conv == 'p') ? 16 : 10;
                bool upper = sp.conv == 'X' || sp.conv == 'p';
                u64 mag;
                bool negative = false;
                if (sp.conv == 'p') {
                    mag = reinterpret_cast<u64>(__builtin_va_arg(args, void*));
                    sp.precision = 16;
                    sp.alt = false;
                } else if (sp.bits == 64) {
                    u64 raw = __builtin_va_arg(args, u64);
                    negative = is_signed && static_cast<i64>(raw) < 0;
                    mag = negative ? 0 - raw : raw;
                } else {
                    u32 raw = __builtin_va_arg(args, u32);
                    if (sp.bits == 16) raw &= 0xFFFF;
                    if (sp.bits == 8) raw &= 0xFF;
                    if (is_signed) {
                        i32 v = sp.bits == 16 ? static_cast<i16>(raw) : sp.bits == 8 ? static_cast<i8>(raw) : static_cast<i32>(raw);
                        negative = v < 0;
                        mag = negative ? 0 - static_cast<u64>(static_cast<i64>(v)) : static_cast<u64>(v);
                    } else {
                        mag = raw;
                    }
                }
                char digits[24];
                u32 nd = 0;
                const char* alphabet = upper ? "0123456789ABCDEF" : "0123456789abcdef";
                if (!(mag == 0 && sp.precision == 0)) {
                    do {
                        digits[nd++] = alphabet[mag % base];
                        mag /= base;
                    } while (mag);
                }
                u64 zeros = sp.precision > static_cast<i64>(nd) ? static_cast<u64>(sp.precision) - nd : 0;
                char prefix[2];
                u32 np = 0;
                if (is_signed) {
                    if (negative) prefix[np++] = '-';
                    else if (sp.plus) prefix[np++] = '+';
                    else if (sp.space) prefix[np++] = ' ';
                } else if (sp.alt && base == 16 && nd != 0 && !(nd == 1 && digits[0] == '0')) {
                    prefix[np++] = '0';
                    prefix[np++] = upper ? 'X' : 'x';
                } else if (sp.alt && base == 8 && zeros == 0 && (nd == 0 || digits[nd - 1] != '0')) {
                    zeros = 1;
                }
                u64 body = np + zeros + nd;
                u64 pad = static_cast<u64>(sp.width) > body ? static_cast<u64>(sp.width) - body : 0;
                if (sp.zero && !sp.left && sp.precision < 0) {
                    zeros += pad;
                    pad = 0;
                }
                if (!sp.left) out.pad(' ', pad);
                out.text(prefix, np);
                out.pad('0', zeros);
                while (nd) out.put(digits[--nd]);
                if (sp.left) out.pad(' ', pad);
                break;
            }
            case 'a':
            case 'A':
            case 'e':
            case 'E':
            case 'f':
            case 'F':
            case 'g':
            case 'G': {
                double value = __builtin_va_arg(args, double);
                u64 raw;
                __builtin_memcpy(&raw, &value, 8);
                if (!detail::put_float(out, sp, raw, style)) {
                    out.flush();
                    return -1;
                }
                break;
            }
            default:
                out.flush();
                return -1;
        }
    }
    out.flush();
    return static_cast<i64>(out.total);
}

}
