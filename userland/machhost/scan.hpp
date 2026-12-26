#pragma once
#include "format.hpp"

namespace mach::scan {

constexpr i32 END = -1;

struct TextSource {
    const char* at;
    i32 get() { return *at ? static_cast<u8>(*at++) : END; }
    void back(i32 c) {
        if (c != END) --at;
    }
};

template <class S>
struct In {
    S& source;
    i64 read = 0;

    i32 get() {
        i32 c = source.get();
        if (c != END) ++read;
        return c;
    }
    void back(i32 c) {
        if (c == END) return;
        source.back(c);
        --read;
    }
    void blanks() {
        i32 c;
        while (number::blank(c = get())) {}
        back(c);
    }
};

struct Set {
    u64 word[4] = {};
    void add(u32 c) { word[c >> 6] |= 1ull << (c & 63); }
    bool has(i32 c) const { return c >= 0 && (word[c >> 6] >> (c & 63) & 1); }
};

inline const char* read_set(const char* f, Set* set) {
    bool other = *f == '^';
    if (other) ++f;
    Set s;
    bool first = true;
    for (; *f && (first || *f != ']'); first = false) {
        u8 from = static_cast<u8>(*f++), to = from;
        if (*f == '-' && f[1] && f[1] != ']') {
            to = static_cast<u8>(f[1]);
            f += 2;
        }
        for (u32 c = from; c <= to; ++c) s.add(c);
        if (to < from) {
            s.add(from);
            s.add('-');
            s.add(to);
        }
    }
    if (other)
        for (u64& w : s.word) w = ~w;
    *set = s;
    return *f ? f + 1 : f;
}

template <class S>
u32 real_text(In<S>& in, char* to, u32 room, i32 width) {
    u32 n = 0;
    i32 c = in.get(), left = width;
    auto keep = [&] {
        if (n + 1 < room) to[n++] = static_cast<char>(c);
        --left;
        c = left > 0 ? in.get() : END;
    };
    auto lower = [&] { return c >= 'A' && c <= 'Z' ? c + 32 : c; };
    if (c == '+' || c == '-') keep();
    const char* word = lower() == 'i' ? "infinity" : lower() == 'n' ? "nan" : nullptr;
    if (word) {
        while (*word && left > 0 && lower() == *word) {
            keep();
            ++word;
        }
    } else {
        bool hex = false;
        if (c == '0') {
            keep();
            if (left > 0 && lower() == 'x') {
                hex = true;
                keep();
            }
        }
        bool point = false, any = n > 0 && to[n - 1] == '0';
        while (left > 0) {
            if (c == '.' && !point) point = true;
            else if (number::digit_value(c) < (hex ? 16u : 10u)) any = true;
            else break;
            keep();
        }
        if (any && left > 0 && lower() == (hex ? 'p' : 'e')) {
            keep();
            if (left > 0 && (c == '+' || c == '-')) keep();
            while (left > 0 && number::digit_value(c) < 10) keep();
        }
    }
    if (left > 0) in.back(c);
    to[n] = 0;
    return n;
}

inline void store(void* at, u64 v, const fmt::Spec& s) {
    if (s.bits == 64) *static_cast<u64*>(at) = v;
    else if (s.bits == 16) *static_cast<u16*>(at) = static_cast<u16>(v);
    else if (s.bits == 8) *static_cast<u8*>(at) = static_cast<u8>(v);
    else *static_cast<u32*>(at) = static_cast<u32>(v);
}

template <class S>
i32 scan(S& source, const char* f, VaList outer) {
    In<S> in{ source };
    VaList args;
    __builtin_va_copy(args, outer);
    i32 done = 0;
    bool started = false;
    auto finish = [&](bool ended) {
        __builtin_va_end(args);
        return ended && !started ? END : done;
    };
    while (*f) {
        if (number::blank(*f)) {
            while (number::blank(*f)) ++f;
            in.blanks();
            continue;
        }
        if (*f != '%' || f[1] == '%') {
            if (*f == '%') {
                ++f;
                in.blanks();
            }
            i32 c = in.get();
            if (c != static_cast<u8>(*f)) {
                in.back(c);
                return finish(c == END);
            }
            ++f;
            continue;
        }
        ++f;
        bool drop = *f == '*';
        if (drop) ++f;
        fmt::Spec s;
        bool sized = fmt::digit(*f);
        i32 width = fmt::number_at(f);
        for (;; ++f) {
            if (*f == 'h') s.bits = s.bits == 16 ? 8 : 16;
            else if (*f == 'l' || *f == 'q' || *f == 'j' || *f == 'z' || *f == 't') s.bits = 64;
            else if (*f == 'L') {
                s.bits = 64;
                s.long_double = true;
            } else break;
        }
        char c = *f;
        if (!c) return finish(false);
        ++f;
        if (c == 'n') {
            if (!drop) store(__builtin_va_arg(args, void*), static_cast<u64>(in.read), s);
            continue;
        }
        if (c != 'c' && c != '[' && c != 'C') in.blanks();
        i32 first = in.get();
        in.back(first);
        if (first == END) return finish(true);
        if (!sized || width <= 0) width = c == 'c' || c == 'C' ? 1 : 0x7FFFFFFF;
        void* to = drop ? nullptr : __builtin_va_arg(args, void*);
        Set set;
        switch (c) {
            case 'c':
            case 'C':
            case 's':
            case 'S':
            case '[': {
                bool wide = s.bits == 64 || c == 'S' || c == 'C';
                if (c == '[') f = read_set(f, &set);
                bool plain = c == 'c' || c == 'C';
                char* bytes = static_cast<char*>(to);
                i32* chars = static_cast<i32*>(to);
                Partial partial{};
                i32 n = 0;
                for (; n < width; ++n) {
                    i32 k = in.get();
                    if (k == END || (!plain && (c == '[' ? !set.has(k) : number::blank(k)))) {
                        in.back(k);
                        break;
                    }
                    if (!to) continue;
                    if (!wide) {
                        *bytes++ = static_cast<char>(k);
                        continue;
                    }
                    char one = static_cast<char>(k);
                    i32 made = 0;
                    u64 r = decode(&made, &one, 1, &partial, utf8_now());
                    if (r == BAD_SEQUENCE) return finish(false);
                    if (r != SHORT_SEQUENCE) *chars++ = made;
                }
                if (plain ? n < width : n == 0) return finish(plain && n == 0);
                if (to && !plain) {
                    if (wide) *chars = 0;
                    else *bytes = 0;
                }
                break;
            }
            case 'd': case 'D': case 'i': case 'u': case 'U': case 'o': case 'O': case 'x': case 'X': case 'p': {
                if (c == 'D' || c == 'U' || c == 'O' || c == 'p') s.bits = 64;
                char lower = c < 'a' ? static_cast<char>(c + 32) : c;
                u32 base = lower == 'i' ? 0 : lower == 'o' ? 8 : lower == 'x' || lower == 'p' ? 16 : 10;
                i32 left = width, k = in.get();
                bool negative = k == '-', any = false, over = false;
                u64 v = 0;
                auto next = [&] { k = --left > 0 ? in.get() : END; };
                if (k == '-' || k == '+') next();
                if (k == '0' && left > 0 && (base == 0 || base == 16)) {
                    any = true;
                    next();
                    if (left > 0 && (k == 'x' || k == 'X')) {
                        base = 16;
                        any = false;
                        next();
                    } else if (base == 0) {
                        base = 8;
                    }
                }
                if (base == 0) base = 10;
                while (left > 0 && number::digit_value(k) < base) {
                    u32 d = number::digit_value(k);
                    over |= v > (~0ull - d) / base;
                    v = v * base + d;
                    any = true;
                    next();
                }
                if (left > 0) in.back(k);
                if (!any) return finish(false);
                bool is_signed = lower == 'd' || lower == 'i';
                if (is_signed && (over || v > (negative ? 1ull << 63 : 0x7FFFFFFFFFFFFFFFull))) v = negative ? 1ull << 63 : 0x7FFFFFFFFFFFFFFFull;
                else if (over) v = ~0ull;
                else if (negative) v = 0 - v;
                if (to) store(to, v, s);
                break;
            }
            case 'a': case 'A': case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': {
                char text[1024];
                char* end;
                real_text(in, text, sizeof(text), width);
                if (s.long_double) {
                    long double v = strtold(text, &end);
                    if (to && end != text) *static_cast<long double*>(to) = v;
                } else if (s.bits == 64) {
                    double v = strtod(text, &end);
                    if (to && end != text) *static_cast<double*>(to) = v;
                } else {
                    float v = strtof(text, &end);
                    if (to && end != text) *static_cast<float*>(to) = v;
                }
                if (end == text || *end) return finish(false);
                break;
            }
            default: return finish(false);
        }
        started = true;
        if (!drop) ++done;
    }
    return finish(false);
}

}

namespace mach {

inline i32 vsscanf(const char* from, const char* f, VaList args) {
    scan::TextSource source{ from };
    return scan::scan(source, f, args);
}
inline i32 sscanf(const char* from, const char* f, ...) {
    VaList args;
    __builtin_va_start(args, f);
    i32 n = vsscanf(from, f, args);
    __builtin_va_end(args);
    return n;
}

}
