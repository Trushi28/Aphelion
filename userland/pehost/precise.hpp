#pragma once
#include <cosmos/types.hpp>

namespace pehost::precise {

struct Pair {
    double hi;
    double lo;
};

enum class Fault : u8 { None, Domain, Pole, Overflow, Underflow };

constexpr double HUGE_LIMIT = 0x1p1023 * (2 - 0x1p-52);

inline u64 bits_of(double x) {
    u64 b;
    __builtin_memcpy(&b, &x, 8);
    return b;
}

inline double from_bits(u64 b) {
    double x;
    __builtin_memcpy(&x, &b, 8);
    return x;
}

inline double infinite() { return from_bits(0x7FF0000000000000ull); }
inline double not_a_number() { return from_bits(0xFFF8000000000000ull); }
inline bool is_nan(double x) { return x != x; }
inline double magnitude(double x) { return from_bits(bits_of(x) & ~(1ull << 63)); }
inline bool is_infinite(double x) { return magnitude(x) == infinite(); }

inline double power_of_two(i32 k) { return from_bits(static_cast<u64>(k + 1023) << 52); }

inline Pair sum(double a, double b) {
    double s = a + b, t = s - a;
    return { s, (a - (s - t)) + (b - t) };
}

inline Pair settle(double a, double b) {
    double s = a + b;
    return { s, b - (s - a) };
}

inline Pair product(double a, double b) {
    double p = a * b;
    double u = a * 134217729.0, v = b * 134217729.0;
    double ah = u - (u - a), bh = v - (v - b);
    double al = a - ah, bl = b - bh;
    return { p, ((ah * bh - p) + ah * bl + al * bh) + al * bl };
}

inline Pair add(Pair a, Pair b) {
    Pair s = sum(a.hi, b.hi), t = sum(a.lo, b.lo);
    s = settle(s.hi, s.lo + t.hi);
    return settle(s.hi, s.lo + t.lo);
}

inline Pair negate(Pair a) { return { -a.hi, -a.lo }; }

inline Pair times(Pair a, Pair b) {
    Pair p = product(a.hi, b.hi);
    return settle(p.hi, p.lo + (a.hi * b.lo + a.lo * b.hi));
}

inline Pair scaled(Pair a, double by) { return { a.hi * by, a.lo * by }; }

inline Pair over(Pair a, Pair b) {
    double q = a.hi / b.hi;
    Pair r = add(a, negate(times(b, { q, 0 })));
    double q2 = r.hi / b.hi;
    r = add(r, negate(times(b, { q2, 0 })));
    double q3 = r.hi / b.hi;
    return add(settle(q, q2), { q3, 0 });
}

constexpr Pair LN2{ 0x1.62e42fefa39efp-1, 0x1.abc9e3b39803fp-56 };
constexpr Pair PI{ 0x1.921fb54442d18p+1, 0x1.1a62633145c07p-53 };
constexpr Pair LOG_PI{ 0x1.250d048e7a1bdp+0, 0x1.7abf2ad8d5088p-57 };
constexpr Pair HALF_LOG_TWO_PI{ 0x1.d67f1c864beb5p-1, -0x1.65b5a1b7ff5dfp-55 };
constexpr Pair EULER{ 0x1.2788cfc6fb619p-1, -0x1.6cb90701fbfabp-58 };
constexpr Pair ONE_LESS_EULER{ 0x1.b0ee6072093cep-2, 0x1.6cb90701fbfabp-58 };

inline Pair logarithm(Pair x) {
    double a = x.hi;
    i32 k = 0;
    if (a < 0x1p-1022) {
        a *= 0x1p54;
        k = -54;
    }
    u64 b = bits_of(a);
    k += static_cast<i32>(b >> 52) - 1023;
    double m = from_bits((b & ((1ull << 52) - 1)) | (1023ull << 52));
    if (m > 1.4142135623730951) {
        m *= 0.5;
        ++k;
    }
    Pair s = over({ m - 1, 0 }, sum(m, 1));
    Pair q = times(s, s);
    Pair series{ 0, 0 };
    for (i32 i = 45; i > 0; i -= 2) series = add(times(series, q), over({ 1, 0 }, { static_cast<double>(i), 0 }));
    Pair r = scaled(times(s, series), 2);
    if (x.lo != 0) r = add(r, { x.lo / x.hi, 0 });
    return k ? add(times(LN2, { static_cast<double>(k), 0 }), r) : r;
}

inline double exponential(Pair x, Fault* fault) {
    if (x.hi > 710) {
        *fault = Fault::Overflow;
        return infinite();
    }
    if (x.hi < -746) {
        *fault = Fault::Underflow;
        return 0;
    }
    i32 k = static_cast<i32>(x.hi * 1.4426950408889634 + (x.hi < 0 ? -0.5 : 0.5));
    Pair r = scaled(add(x, negate(times(LN2, { static_cast<double>(k), 0 }))), 0x1p-9);
    Pair p{ 0, 0 };
    for (i32 i = 9; i > 0; --i) p = over(times(add(p, { 1, 0 }), r), { static_cast<double>(i), 0 });
    for (u32 i = 0; i < 9; ++i) p = add(scaled(p, 2), times(p, p));
    p = add({ 1, 0 }, p);
    if (k >= -1021 && k < 1023) return p.hi * power_of_two(k);
    if (k >= 1023) {
        double v = p.hi * power_of_two(k - 1);
        if (v > HUGE_LIMIT / 2) {
            *fault = Fault::Overflow;
            return infinite();
        }
        return v * 2;
    }
    if (k == -1022 && p.hi >= 1) return p.hi * power_of_two(k);
    double anchor = power_of_two(52 - 1074 - k);
    Pair t = sum(anchor, p.hi);
    double v = ((t.hi + (t.lo + p.lo)) - anchor) * power_of_two(k + 200) * 0x1p-200;
    if (v == 0) *fault = Fault::Underflow;
    return v;
}

inline bool is_integer(double y) {
    double a = magnitude(y);
    return a >= 0x1p53 || static_cast<double>(static_cast<i64>(a)) == a;
}

inline bool is_odd(double y) {
    double a = magnitude(y);
    return a < 0x1p53 && is_integer(y) && (static_cast<i64>(a) & 1);
}

inline double power(double x, double y, Fault* fault) {
    *fault = Fault::None;
    if (y == 0 || x == 1) return 1;
    if (is_nan(x) || is_nan(y)) return x + y;
    double a = magnitude(x);
    bool minus = (bits_of(x) >> 63) && is_odd(y);
    if (is_infinite(y)) return a == 1 ? 1 : ((a > 1) == (y > 0) ? infinite() : 0);
    if (a == 0 || is_infinite(a)) {
        bool grows = (a == 0) == (y < 0);
        if (a == 0 && y < 0) *fault = Fault::Pole;
        double r = grows ? infinite() : 0;
        return minus ? -r : r;
    }
    if (x < 0 && !is_integer(y)) {
        *fault = Fault::Domain;
        return not_a_number();
    }
    double r;
    if (a == 1) r = 1;
    else {
        Pair l = logarithm({ a, 0 });
        double rough = l.hi * y;
        if (rough > 800 || rough < -800) {
            *fault = rough > 0 ? Fault::Overflow : Fault::Underflow;
            r = rough > 0 ? infinite() : 0;
        } else if (magnitude(rough) < 0x1p-60) r = 1;
        else r = exponential(times(l, { y, 0 }), fault);
    }
    return minus ? -r : r;
}

inline Pair log_gamma_positive(double x) {
    if (magnitude(x - 1) < 0x1p-20) {
        double e = x - 1;
        return add(times(EULER, { -e, 0 }), { e * e * (0x1.a51a6625307d3p-1 - e * (0x1.9a4d55beab2d7p-2 - e * 0.27058080842778454)), 0 });
    }
    if (magnitude(x - 2) < 0x1p-20) {
        double e = x - 2;
        return add(times(ONE_LESS_EULER, { e, 0 }), { e * e * (0x1.4a34cc4a60fa6p-2 - e * (0x1.13e001a557607p-4 - e * 0.020580808427784548)), 0 });
    }
    Pair z{ x, 0 }, shifted{ 1, 0 };
    bool moved = false;
    while (z.hi < 32) {
        shifted = times(shifted, z);
        z = add(z, { 1, 0 });
        moved = true;
    }
    Pair l = logarithm(z);
    Pair r = add(add(times(add(z, { -0.5, 0 }), l), negate(z)), HALF_LOG_TWO_PI);
    if (x < 0x1p60) {
        static constexpr double top[] = { 1, -1, 1, -1, 1, -691, 1, -3617, 43867, -174611, 77683, -236364091 };
        static constexpr double under[] = { 12, 360, 1260, 1680, 1188, 360360, 156, 122400, 244188, 125400, 5796, 1506960 };
        Pair inverse = over({ 1, 0 }, z), square = times(inverse, inverse), series{ 0, 0 };
        for (i32 i = 11; i >= 0; --i) series = add(times(series, square), over({ top[i], 0 }, { under[i], 0 }));
        r = add(r, times(series, inverse));
    }
    return moved ? add(r, negate(logarithm(shifted))) : r;
}

inline Pair sine_of_pi(double f) {
    bool cosine = f > 0.25;
    if (cosine) f = 0.5 - f;
    Pair a = times(PI, { f, 0 }), q = times(a, a), series{ 0, 0 };
    for (i32 i = cosine ? 28 : 29; i > 1; i -= 2) series = times(add({ 1, 0 }, series), over(negate(q), { static_cast<double>(i * (i - 1)), 0 }));
    series = add({ 1, 0 }, series);
    return cosine ? series : times(series, a);
}

inline double log_gamma(double x, Fault* fault) {
    *fault = Fault::None;
    if (is_nan(x)) return x;
    if (is_infinite(x)) return infinite();
    double a = magnitude(x);
    if (x <= 0 && is_integer(x)) {
        *fault = Fault::Pole;
        return infinite();
    }
    if (a < 0x1p-70) return -logarithm({ a, 0 }).hi;
    if (x > 2.6e305) {
        *fault = Fault::Overflow;
        return infinite();
    }
    if (x > 0) {
        if (x > 0x1p900) {
            double r = times({ x * 0x1p-60, 0 }, add(logarithm({ x, 0 }), { -1, 0 })).hi;
            if (r <= HUGE_LIMIT * 0x1p-60) return r * 0x1p60;
            *fault = Fault::Overflow;
            return infinite();
        }
        return log_gamma_positive(x).hi;
    }
    double f = a - static_cast<double>(static_cast<i64>(a));
    if (f > 0.5) f = 1 - f;
    Pair l = logarithm(times(sine_of_pi(f), { a, 0 }));
    return add(add(LOG_PI, negate(l)), negate(log_gamma_positive(a))).hi;
}

}
