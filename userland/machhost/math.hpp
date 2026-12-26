#pragma once
#include "../pehost/precise.hpp"
#include "base.hpp"

namespace mach::real {

using Long = long double;
using Wide = unsigned __int128;

constexpr u32 TWO_OVER_PI[] = { 
    0xA2F9836E, 0x4E441529, 0xFC2757D1, 0xF534DDC0, 0xDB629599, 0x3C439041, 0xFE5163AB, 0xDEBBC561, 0xB7246E3A, 0x424DD2E0,
    0x06492EEA, 0x09D1921C, 0xFE1DEB1C, 0xB129A73E, 0xE88235F5, 0x2EBB4484, 0xE99C7026, 0xB45F7E41, 0x3991D639, 0x835339F4,
    0x9C845F8B, 0xBDF9283B, 0x1FF897FF, 0xDE05980F, 0xEF2F118B, 0x5A0A6D1F, 0x6D367ECF, 0x27CB09B7, 0x4F463F66, 0x9E5FEA2D,
    0x7527BAC7, 0xEBE5F17B, 0x3D0739F7, 0x8A5292EA, 0x6BFB5FB1, 0x1F8D5D08, 0x56033046, 0xFC7B6BAB, 0xF0CFBC20, 0x9AF4361D,
    0xA9E39161, 0x5EE61B08  };
constexpr Long HALF_PI = 0x1.921fb54442d1846ap+0L;
constexpr Long PI = 0x1.921fb54442d1846ap+1L;
constexpr Long LN2_HIGH = 0x1.62e42fefa39p-1L;
constexpr Long LN2_LOW = 0x1.de6af278ece600fcp-46L;

inline Long infinity() { return __builtin_infl(); }
inline Long invalid() { return __builtin_nanl(""); }

struct Bits {
    u64 mantissa;
    u16 head;
};
inline Bits bits(Long x) {
    Bits b{};
    memcpy(&b, &x, 10);
    return b;
}
inline Long from(Bits b) {
    Long x = 0;
    memcpy(&x, &b, 10);
    return x;
}

inline Long sine_x87(Long x) {
    asm("fsin" : "+t"(x));
    return x;
}
inline Long cosine_x87(Long x) {
    asm("fcos" : "+t"(x));
    return x;
}
inline Long arc(Long y, Long x) {
    Long r;
    asm("fpatan" : "=t"(r) : "0"(x), "u"(y) : "st(1)");
    return r;
}
inline Long root(Long x) {
    asm("fsqrt" : "+t"(x));
    return x;
}
inline Long log_times(Long x, Long by) {
    Long r;
    asm("fyl2x" : "=t"(r) : "0"(x), "u"(by) : "st(1)");
    return r;
}
inline Long log_near_one_times(Long x, Long by) {
    Long r;
    asm("fyl2xp1" : "=t"(r) : "0"(x), "u"(by) : "st(1)");
    return r;
}
inline Long power_less_one(Long x) {
    asm("f2xm1" : "+t"(x));
    return x;
}
inline Long scale(Long x, Long by) {
    asm("fscale" : "+t"(x) : "u"(by));
    return x;
}
inline Long nearest(Long x) {
    asm("frndint" : "+t"(x));
    return x;
}
inline Long remains(Long x, Long y) {
    u16 state;
    do asm("fprem\n\tfnstsw %%ax" : "+t"(x), "=a"(state) : "u"(y) : "cc");
    while (state & 0x400);
    return x;
}
inline Long remains_nearest(Long x, Long y) {
    u16 state;
    do asm("fprem1\n\tfnstsw %%ax" : "+t"(x), "=a"(state) : "u"(y) : "cc");
    while (state & 0x400);
    return x;
}

struct Angle {
    Long rest;
    u32 quarter;
};

inline Angle reduce(Long x) {
    Bits b = bits(x);
    bool negative = b.head >> 15;
    i32 exponent = b.head & 0x7FFF;
    if (exponent < 16382 || (exponent == 16382 && b.mantissa < 0xC90FDAA22168C234ull)) return { x, 0 };
    i32 shift = exponent - 16383 - 63;
    i32 skip = shift - 2 > 0 ? shift - 2 : 0;
    u32 word = static_cast<u32>(skip) / 32;
    constexpr u32 N = 9;
    u32 window[N];
    for (u32 i = 0; i < N; ++i) window[i] = word + i < sizeof(TWO_OVER_PI) / 4 ? TWO_OVER_PI[word + i] : 0;
    u32 product[N + 2] = {};
    const u32 part[2] = { static_cast<u32>(b.mantissa), static_cast<u32>(b.mantissa >> 32) };
    for (u32 k = 0; k < 2; ++k) {
        u64 carry = 0;
        for (u32 i = N; i-- > 0;) {
            u32 at = i + 2 - k;
            carry += static_cast<u64>(window[i]) * part[k] + product[at];
            product[at] = static_cast<u32>(carry);
            carry >>= 32;
        }
        for (u32 at = 2 - k; at-- > 0 && carry;) {
            carry += product[at];
            product[at] = static_cast<u32>(carry);
            carry >>= 32;
        }
    }
    i32 point = 64 + shift - static_cast<i32>(word) * 32;
    auto bit_run = [&](i32 at, u32 count) {
        u64 v = 0;
        for (u32 i = 0; i < count; ++i, ++at) v = v << 1 | (at >= 0 && at < static_cast<i32>((N + 2) * 32) ? product[at / 32] >> (31 - at % 32) & 1 : 0);
        return v;
    };
    u32 quarter = static_cast<u32>(bit_run(point - 2, 2));
    u64 high = bit_run(point, 64), middle = bit_run(point + 64, 64), low = bit_run(point + 128, 64);
    bool flip = high >> 63;
    if (flip) {
        high = ~high;
        middle = ~middle;
        low = ~low + 1;
        if (low == 0 && ++middle == 0) ++high;
        ++quarter;
    }
    Long f = static_cast<Long>(high) * 0x1p-64L + static_cast<Long>(middle) * 0x1p-128L + static_cast<Long>(low) * 0x1p-192L;
    Long rest = f * HALF_PI;
    if (flip != negative) rest = -rest;
    if (negative) quarter = 0 - quarter;
    return { rest, quarter & 3 };
}

inline bool finite(Long x) { return (bits(x).head & 0x7FFF) != 0x7FFF; }
inline bool is_nan(Long x) { return x != x; }

inline Long sine(Long x) {
    if (!finite(x)) return x - x;
    if (x == 0) return x;
    Angle a = reduce(x);
    Long r = a.quarter & 1 ? cosine_x87(a.rest) : sine_x87(a.rest);
    return a.quarter & 2 ? -r : r;
}
inline Long cosine(Long x) {
    if (!finite(x)) return x - x;
    Angle a = reduce(x);
    Long r = a.quarter & 1 ? sine_x87(a.rest) : cosine_x87(a.rest);
    return (a.quarter + 1) & 2 ? -r : r;
}
inline Long tangent(Long x) {
    if (!finite(x)) return x - x;
    if (x == 0) return x;
    Angle a = reduce(x);
    Long s = sine_x87(a.rest), c = cosine_x87(a.rest);
    return a.quarter & 1 ? -c / s : s / c;
}
inline Long arc_sine(Long x) {
    if (x > 1 || x < -1) return invalid();
    return arc(x, root((1 - x) * (1 + x)));
}
inline Long arc_cosine(Long x) {
    if (x > 1 || x < -1) return invalid();
    return arc(root((1 - x) * (1 + x)), x);
}

inline Long exponential(Long x) {
    if (is_nan(x)) return x;
    if (x > 11356.6L) return infinity();
    if (x < -11514.0L) return 0;
    Long log2e;
    asm("fldl2e" : "=t"(log2e));
    Long k = nearest(x * log2e);
    Long rest = (x - k * LN2_HIGH) - k * LN2_LOW;
    return scale(power_less_one(rest * log2e) + 1, k);
}
inline Long exponential_less_one(Long x) {
    Long log2e;
    if (x > -0.34L && x < 0.34L) {
        if (x == 0) return x;
        asm("fldl2e" : "=t"(log2e));
        return power_less_one(x * log2e);
    }
    return x < -70 ? -1 : exponential(x) - 1;
}
inline Long ln2() {
    Long v;
    asm("fldln2" : "=t"(v));
    return v;
}
inline Long log_of(Long x, Long unit) {
    if (is_nan(x)) return x;
    if (x == 0) return -infinity();
    if (x < 0) return invalid();
    if (x == infinity()) return x;
    if (x > 0.75L && x < 1.25L) return log_near_one_times(x - 1, unit);
    return log_times(x, unit);
}
inline Long logarithm(Long x) { return log_of(x, ln2()); }
inline Long logarithm_one_more(Long x) {
    if (x > -0.29L && x < 0.29L) return x == 0 ? x : log_near_one_times(x, ln2());
    return logarithm(1 + x);
}

inline Long floor_of(Long x) {
    if (!finite(x)) return x;
    Bits b = bits(x);
    i32 places = 16446 - (b.head & 0x7FFF);
    if (places <= 0) return x;
    bool negative = b.head >> 15;
    if (places > 63) return x == 0 ? x : negative ? -1.0L : 0.0L;
    b.mantissa &= ~0ull << places;
    Long whole = from(b);
    return negative && whole != x ? whole - 1 : whole;
}
inline Long ceiling_of(Long x) { return -floor_of(-x); }
inline Long truncated(Long x) { return x < 0 ? ceiling_of(x) : floor_of(x); }
inline Long rounded(Long x) {
    if (!finite(x) || x == 0) return x;
    Long whole = truncated(x);
    Long rest = x - whole;
    if (rest >= 0.5L) whole += 1;
    if (rest <= -0.5L) whole -= 1;
    return whole == 0 ? __builtin_copysignl(0, x) : whole;
}

inline Long split(Long x, i32* exponent) {
    Bits b = bits(x);
    u32 field = b.head & 0x7FFF;
    *exponent = 0;
    if (x == 0 || field == 0x7FFF) return x;
    if (field == 0) {
        b = bits(x * 0x1p64L);
        field = b.head & 0x7FFF;
        *exponent = -64;
    }
    *exponent += static_cast<i32>(field) - 16382;
    b.head = static_cast<u16>((b.head & 0x8000) | 16382);
    return from(b);
}
inline Long scaled(Long x, i64 by) {
    if (by > 40000) by = 40000;
    if (by < -40000) by = -40000;
    return scale(x, static_cast<Long>(by));
}

inline Long product_rest(Long a, Long b, Long product) {
    constexpr Long HALVES = 0x1p32L + 1;
    Long t = a * HALVES, a_high = t - (t - a), a_low = a - a_high;
    t = b * HALVES;
    Long b_high = t - (t - b), b_low = b - b_high;
    return ((a_high * b_high - product) + a_high * b_low + a_low * b_high) + a_low * b_low;
}

inline Long power(Long x, Long y) {
    if (y == 0 || x == 1) return 1;
    if (is_nan(x) || is_nan(y)) return x + y;
    Long size = __builtin_fabsl(x);
    if (!finite(y)) return size == 1 ? 1 : (size > 1) == (y > 0) ? infinity() : 0;
    bool whole = floor_of(y) == y;
    bool odd = whole && __builtin_fabsl(y) < 0x1p64L && remains(y, 2) != 0;
    if (x == 0 || !finite(x)) {
        Long r = (size == 0) == (y > 0) ? 0 : infinity();
        return odd && bits(x).head >> 15 ? -r : r;
    }
    if (x < 0 && !whole) return invalid();
    Long product, lower = 0;
    if (whole && __builtin_fabsl(y) <= 64) {
        Long r = 1, base = size;
        for (u32 n = static_cast<u32>(__builtin_fabsl(y)); n; n >>= 1) {
            if (n & 1) r *= base;
            base *= base;
        }
        if (finite(r) && r != 0) {
            if (y < 0) r = 1 / r;
            return x < 0 && odd ? -r : r;
        }
    }
    i32 k;
    Long m = split(size, &k);
    if (m < 0.70710678118654752440L) {
        m *= 2;
        --k;
    }
    Long l = log_of(m, 1);
    Long whole_part = y * k;
    product = y * l;
    lower = product_rest(y, l, product);
    Long total = whole_part + product;
    if (total > 16400) return x < 0 && odd ? -infinity() : infinity();
    if (total < -16500) return x < 0 && odd ? -0.0L : 0.0L;
    Long n = nearest(total);
    Long rest = (whole_part - n) + product + lower;
    Long carry = nearest(rest);
    rest -= carry;
    Long r = scale(power_less_one(rest) + 1, n + carry);
    return x < 0 && odd ? -r : r;
}

inline Long hyperbolic_sine(Long x) {
    if (!finite(x) || x == 0) return x;
    Long a = __builtin_fabsl(x), r;
    if (a < 22) {
        Long e = exponential_less_one(a);
        r = (e + e / (e + 1)) / 2;
    } else {
        Long half = exponential(a / 2);
        r = half / 2 * half;
    }
    return x < 0 ? -r : r;
}
inline Long hyperbolic_cosine(Long x) {
    if (is_nan(x)) return x;
    Long a = __builtin_fabsl(x);
    if (a < 22) {
        Long e = exponential(a);
        return (e + 1 / e) / 2;
    }
    Long half = exponential(a / 2);
    return half / 2 * half;
}
inline Long hyperbolic_tangent(Long x) {
    if (is_nan(x) || x == 0) return x;
    Long a = __builtin_fabsl(x);
    Long e = a > 30 ? 0 : exponential_less_one(2 * a);
    Long r = a > 30 ? 1 : e / (e + 2);
    return x < 0 ? -r : r;
}
inline Long arc_hyperbolic_sine(Long x) {
    if (!finite(x) || x == 0) return x;
    Long a = __builtin_fabsl(x);
    Long r = a > 0x1p32L ? logarithm(a) + ln2() : logarithm_one_more(a + a * a / (1 + root(a * a + 1)));
    return x < 0 ? -r : r;
}
inline Long arc_hyperbolic_cosine(Long x) {
    if (x < 1) return invalid();
    if (is_nan(x)) return x;
    Long t = x - 1;
    return x > 0x1p32L ? logarithm(x) + ln2() : logarithm_one_more(t + root(2 * t + t * t));
}
inline Long arc_hyperbolic_tangent(Long x) {
    if (x > 1 || x < -1) return invalid();
    if (x == 0) return x;
    if (x == 1 || x == -1) return x * infinity();
    Long a = __builtin_fabsl(x);
    Long r = logarithm_one_more(2 * a / (1 - a)) / 2;
    return x < 0 ? -r : r;
}
inline Long hypotenuse(Long x, Long y) {
    x = __builtin_fabsl(x);
    y = __builtin_fabsl(y);
    if (x == infinity() || y == infinity()) return infinity();
    if (is_nan(x) || is_nan(y)) return x + y;
    if (x < y) {
        Long t = x;
        x = y;
        y = t;
    }
    if (y == 0) return x;
    i32 k;
    split(x, &k);
    x = scaled(x, -k);
    y = scaled(y, -k);
    return scaled(root(x * x + y * y), k);
}
inline Long cube_root(Long x) {
    if (!finite(x) || x == 0) return x;
    i32 k;
    Long m = split(__builtin_fabsl(x), &k);
    i32 third = k >= 0 ? k / 3 : -((2 - k) / 3);
    m = scaled(m, k - third * 3);
    Long r = exponential(logarithm(m) / 3);
    r -= (r * r * r - m) / (3 * r * r);
    r = scaled(r, third);
    return x < 0 ? -r : r;
}

}

namespace mach {

using Long = long double;

#define MACH_REAL_1(NAME, CORE)                                               \
    inline double NAME(double x) { return static_cast<double>(real::CORE(x)); } \
    inline float NAME##f(float x) { return static_cast<float>(real::CORE(x)); } \
    inline Long NAME##l(Long x) { return real::CORE(x); }

MACH_REAL_1(sin, sine)
MACH_REAL_1(cos, cosine)
MACH_REAL_1(tan, tangent)
MACH_REAL_1(asin, arc_sine)
MACH_REAL_1(acos, arc_cosine)
MACH_REAL_1(sinh, hyperbolic_sine)
MACH_REAL_1(cosh, hyperbolic_cosine)
MACH_REAL_1(tanh, hyperbolic_tangent)
MACH_REAL_1(asinh, arc_hyperbolic_sine)
MACH_REAL_1(acosh, arc_hyperbolic_cosine)
MACH_REAL_1(atanh, arc_hyperbolic_tangent)
MACH_REAL_1(exp, exponential)
MACH_REAL_1(expm1, exponential_less_one)
MACH_REAL_1(log, logarithm)
MACH_REAL_1(log1p, logarithm_one_more)
MACH_REAL_1(cbrt, cube_root)
MACH_REAL_1(floor, floor_of)
MACH_REAL_1(ceil, ceiling_of)
MACH_REAL_1(trunc, truncated)
MACH_REAL_1(round, rounded)
MACH_REAL_1(rint, nearest)
#undef MACH_REAL_1

namespace real {
inline Long arc_of(Long x) { return arc(x, 1); }
inline Long log_two(Long x) { return log_of(x, 1); }
inline Long log_ten(Long x) {
    Long unit;
    asm("fldlg2" : "=t"(unit));
    return log_of(x, unit);
}
}

inline double atan(double x) { return static_cast<double>(real::arc_of(x)); }
inline float atanf(float x) { return static_cast<float>(real::arc_of(x)); }
inline Long atanl(Long x) { return real::arc_of(x); }
inline double atan2(double y, double x) { return static_cast<double>(real::arc(y, x)); }
inline float atan2f(float y, float x) { return static_cast<float>(real::arc(y, x)); }
inline Long atan2l(Long y, Long x) { return real::arc(y, x); }
inline double log2(double x) { return static_cast<double>(real::log_two(x)); }
inline float log2f(float x) { return static_cast<float>(real::log_two(x)); }
inline Long log2l(Long x) { return real::log_two(x); }
inline double log10(double x) { return static_cast<double>(real::log_ten(x)); }
inline float log10f(float x) { return static_cast<float>(real::log_ten(x)); }
inline Long log10l(Long x) { return real::log_ten(x); }
inline double pow(double x, double y) {
    pehost::precise::Fault fault = pehost::precise::Fault::None;
    return pehost::precise::power(x, y, &fault);
}
inline double exp2(double x) { return pow(2, x); }
inline float exp2f(float x) { return static_cast<float>(pow(2, x)); }
inline double exp10(double x) { return pow(10, x); }
inline float exp10f(float x) { return static_cast<float>(pow(10, x)); }
inline float powf(float x, float y) { return static_cast<float>(pow(x, y)); }
inline Long powl(Long x, Long y) { return real::power(x, y); }
inline double sqrt(double x) {
    asm("sqrtsd %0, %0" : "+x"(x));
    return x;
}
inline float sqrtf(float x) {
    asm("sqrtss %0, %0" : "+x"(x));
    return x;
}
inline Long sqrtl(Long x) { return real::root(x); }
inline double hypot(double x, double y) { return static_cast<double>(real::hypotenuse(x, y)); }
inline float hypotf(float x, float y) { return static_cast<float>(real::hypotenuse(x, y)); }
inline Long hypotl(Long x, Long y) { return real::hypotenuse(x, y); }
inline bool no_remainder(Long x, Long y) { return y == 0 || !real::finite(x) || y != y; }
inline Long fmodl(Long x, Long y) { return no_remainder(x, y) ? real::invalid() : real::remains(x, y); }
inline double fmod(double x, double y) { return static_cast<double>(fmodl(x, y)); }
inline float fmodf(float x, float y) { return static_cast<float>(fmodl(x, y)); }
inline Long remainderl(Long x, Long y) { return no_remainder(x, y) ? real::invalid() : real::remains_nearest(x, y); }
inline double remainder(double x, double y) { return static_cast<double>(remainderl(x, y)); }
inline float remainderf(float x, float y) { return static_cast<float>(remainderl(x, y)); }

inline Long frexpl(Long x, i32* e) { return real::split(x, e); }
inline double frexp(double x, i32* e) { return static_cast<double>(real::split(x, e)); }
inline float frexpf(float x, i32* e) { return static_cast<float>(real::split(x, e)); }
inline Long ldexpl(Long x, i32 e) { return real::scaled(x, e); }
inline double ldexp(double x, i32 e) { return static_cast<double>(real::scaled(x, e)); }
inline float ldexpf(float x, i32 e) { return static_cast<float>(real::scaled(x, e)); }
inline double scalbln(double x, i64 e) { return static_cast<double>(real::scaled(x, e)); }
inline Long modfl(Long x, Long* whole) {
    *whole = real::truncated(x);
    return __builtin_copysignl(real::finite(x) ? x - *whole : x != x ? x : 0, x);
}
inline double modf(double x, double* whole) {
    Long w, r = modfl(x, &w);
    *whole = static_cast<double>(w);
    return static_cast<double>(r);
}
inline float modff(float x, float* whole) {
    Long w, r = modfl(x, &w);
    *whole = static_cast<float>(w);
    return static_cast<float>(r);
}
inline i32 ilogb(double x) {
    if (x == 0) return -0x7FFFFFFF - 1;
    if (!real::finite(x)) return x != x ? -0x7FFFFFFF - 1 : 0x7FFFFFFF;
    i32 e;
    real::split(x, &e);
    return e - 1;
}
inline double logb(double x) { return x == 0 ? -__builtin_inf() : !real::finite(x) ? x * x : ilogb(x); }
inline double copysign(double x, double y) { return __builtin_copysign(x, y); }
inline float copysignf(float x, float y) { return __builtin_copysignf(x, y); }
inline Long copysignl(Long x, Long y) { return __builtin_copysignl(x, y); }
inline double fabs(double x) { return __builtin_fabs(x); }
inline float fabsf(float x) { return __builtin_fabsf(x); }
inline Long fabsl(Long x) { return __builtin_fabsl(x); }
inline double fmax(double x, double y) { return x != x ? y : y != y ? x : x == y ? (__builtin_signbit(x) ? y : x) : x > y ? x : y; }
inline double fmin(double x, double y) { return x != x ? y : y != y ? x : x == y ? (__builtin_signbit(x) ? x : y) : x < y ? x : y; }
inline float fmaxf(float x, float y) { return static_cast<float>(fmax(x, y)); }
inline float fminf(float x, float y) { return static_cast<float>(fmin(x, y)); }
inline double fdim(double x, double y) { return x != x || y != y ? x + y : x > y ? x - y : 0; }
inline double nan(const char*) { return __builtin_nan(""); }
inline i64 to_whole(Long x) {
    if (!(x >= -0x1p63L && x < 0x1p63L)) return static_cast<i64>(1ull << 63);
    return static_cast<i64>(x);
}
inline i64 lrint(double x) { return to_whole(real::nearest(x)); }
inline i64 lrintf(float x) { return to_whole(real::nearest(x)); }
inline i64 lrintl(Long x) { return to_whole(real::nearest(x)); }
inline i64 lround(double x) { return to_whole(real::rounded(x)); }
inline i64 lroundf(float x) { return to_whole(real::rounded(x)); }
inline i64 lroundl(Long x) { return to_whole(real::rounded(x)); }
inline double nextafter(double x, double y) {
    if (x != x || y != y) return x + y;
    if (x == y) return y;
    u64 b;
    if (x == 0) {
        b = 1 | (y < 0 ? 1ull << 63 : 0);
    } else {
        memcpy(&b, &x, 8);
        b = (y > x) == (x > 0) ? b + 1 : b - 1;
    }
    memcpy(&x, &b, 8);
    return x;
}

struct TwoDoubles {
    double sine, cosine;
};
inline TwoDoubles sincos_stret(double x) { return { sin(x), cos(x) }; }
inline double sincosf_stret(float x) {
    float pair[2] = { sinf(x), cosf(x) };
    double out;
    memcpy(&out, pair, 8);
    return out;
}

inline i32 kind_of_number(bool nan, bool infinite, bool zero, bool tiny) { return nan ? 1 : infinite ? 2 : zero ? 3 : tiny ? 5 : 4; }
inline i32 fpclassifyd(double x) { return kind_of_number(x != x, __builtin_fabs(x) > 0x1.fffffffffffffp1023, x == 0, __builtin_fabs(x) < 0x1p-1022); }
inline i32 fpclassifyf(float x) { return kind_of_number(x != x, __builtin_fabsf(x) > 0x1.fffffep127f, x == 0, __builtin_fabsf(x) < 0x1p-126f); }
inline i32 fpclassifyl(Long x) { return kind_of_number(x != x, x == x && !real::finite(x), x == 0, (real::bits(x).head & 0x7FFF) == 0); }

inline double lgamma_r(double x, i32* sign) {
    pehost::precise::Fault fault = pehost::precise::Fault::None;
    *sign = x < 0 && real::floor_of(x) != x && real::remains(real::floor_of(x), 2) != 0 ? -1 : 1;
    return pehost::precise::log_gamma(x, &fault);
}
inline constinit i32 g_signgam = 1;
inline double lgamma(double x) { return lgamma_r(x, &g_signgam); }

inline double tgamma(double x) {
    using namespace pehost::precise;
    if (x != x || x == __builtin_inf()) return x;
    if (__builtin_fabs(x) < 0x1p-60) return 1 / x;
    bool whole = is_integer(x);
    if (x < 0 && whole) return __builtin_nan("");
    if (whole && x <= 23) {
        double r = 1;
        for (double k = 2; k < x; ++k) r *= k;
        return r;
    }
    Fault fault = Fault::None;
    if (x > 0) return exponential(log_gamma_positive(x), &fault);
    Long n = real::nearest(x);
    Long s = real::sine(real::PI * (x - n));
    if (real::remains(n, 2) != 0) s = -s;
    Pair l = log_gamma_positive(-x);
    Long top = real::PI / (s * -static_cast<Long>(x));
    double r = static_cast<double>(top * real::exponential(-static_cast<Long>(l.hi)) * (1 - static_cast<Long>(l.lo)));
    return r;
}

inline Long square_decay(double x) {
    Long near = static_cast<float>(x);
    return real::exponential(-near * near) * real::exponential(-(x - near) * (x + near));
}
inline Long erf_near(double x) {
    Long term = x, total = x, square = static_cast<Long>(x) * x;
    for (i32 n = 1; n < 120 && term > total * 0x1p-68L; ++n) {
        term *= 2 * square / (2 * n + 1);
        total += term;
    }
    return total * square_decay(x) * 1.12837916709551257389615890312154517169L;
}
inline Long erfc_far(double x) {
    Long f = 0;
    for (i32 n = 160; n > 0; --n) f = n / 2.0L / (x + f);
    return square_decay(x) / (x + f) * 0.56418958354775628694807945156077258584L;
}
inline double erf(double x) {
    if (x != x || x == 0) return x;
    double a = __builtin_fabs(x);
    double r = a > 6 ? 1 : static_cast<double>(a < 2 ? erf_near(a) : 1 - erfc_far(a));
    return x < 0 ? -r : r;
}
inline double erfc(double x) {
    if (x != x) return x;
    if (x > 27.5) return 0;
    if (x < -6) return 2;
    if (x < 0) return static_cast<double>(1 + (x > -2 ? erf_near(-x) : 1 - erfc_far(-x)));
    return static_cast<double>(x < 2 ? 1 - erf_near(x) : erfc_far(x));
}

struct Fixed {
    real::Wide m;
    i32 exponent;
    bool negative;
};
inline Fixed fixed_of(double x) {
    u64 b;
    memcpy(&b, &x, 8);
    i32 e = static_cast<i32>(b >> 52 & 0x7FF);
    u64 m = b & 0xFFFFFFFFFFFFFull;
    return { e ? m | 1ull << 52 : m, (e ? e : 1) - 1075, (b >> 63) != 0 };
}
inline void lift(Fixed& f) {
    while (!(f.m >> 125)) {
        f.m <<= 1;
        --f.exponent;
    }
}
inline real::Wide lower_sticky(real::Wide m, i32 by) {
    if (by <= 0) return m;
    if (by > 127) return m != 0;
    return m >> by | ((m & ((static_cast<real::Wide>(1) << by) - 1)) != 0);
}
inline double fused(double x, double y, double z, u32 places, i32 least_exponent) {
    double whole = x * y;
    if (whole != whole || z != z || __builtin_fabs(x) == __builtin_inf() || __builtin_fabs(y) == __builtin_inf() || __builtin_fabs(z) == __builtin_inf())
        return __builtin_fabs(z) == __builtin_inf() && __builtin_fabs(x) != __builtin_inf() && __builtin_fabs(y) != __builtin_inf() && x == x && y == y ? z : whole + z;
    if (x == 0 || y == 0) return whole + z;
    Fixed a = fixed_of(x), b = fixed_of(y), c = fixed_of(z);
    a.m *= b.m;
    a.exponent += b.exponent;
    a.negative ^= b.negative;
    lift(a);
    if (z != 0) {
        lift(c);
        if (c.exponent > a.exponent || (c.exponent == a.exponent && c.m > a.m)) {
            Fixed t = a;
            a = c;
            c = t;
        }
        real::Wide low = lower_sticky(c.m, a.exponent - c.exponent);
        a.m = a.negative == c.negative ? a.m + low : a.m - low;
        if (a.m == 0) return 0;
    }
    while (!(a.m >> 126)) {
        a.m <<= 1;
        --a.exponent;
    }
    i32 drop = 127 - static_cast<i32>(places);
    if (a.exponent + drop < least_exponent) drop = least_exponent - a.exponent;
    real::Wide m = lower_sticky(a.m, drop - 2);
    a.exponent += drop;
    u64 kept = static_cast<u64>(m >> 2), rest = static_cast<u64>(m & 3);
    if (rest > 2 || (rest == 2 && (kept & 1))) ++kept;
    double r = static_cast<double>(real::scaled(static_cast<Long>(kept), a.exponent));
    return a.negative ? -r : r;
}
inline double fma(double x, double y, double z) { return fused(x, y, z, 53, -1074); }
inline float fmaf(float x, float y, float z) { return static_cast<float>(fused(x, y, z, 24, -149)); }

}
