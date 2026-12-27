#pragma once
#include <cosmos/types.hpp>

namespace wide32 {

inline u32 divide_step(u32 high, u32 low, u32 by, u32* rest) {
    u32 quotient;
    asm("divl %4" : "=a"(quotient), "=d"(*rest) : "0"(low), "1"(high), "rm"(by) : "cc");
    return quotient;
}

inline u64 divide(u64 n, u64 d, u64* rest) {
    const u32 high = static_cast<u32>(n >> 32), low = static_cast<u32>(n);
    const u32 by = static_cast<u32>(d), top = static_cast<u32>(d >> 32);
    u32 left = 0;
    if (top == 0) {
        const u32 first = high >= by ? divide_step(0, high, by, &left) : (left = high, 0);
        const u32 second = divide_step(left, low, by, &left);
        *rest = left;
        return static_cast<u64>(first) << 32 | second;
    }
    const u32 shift = static_cast<u32>(__builtin_clz(top));
    if (shift == 0) {
        *rest = n >= d ? n - d : n;
        return n >= d;
    }
    const u32 leading = static_cast<u32>(d << shift >> 32);
    const u64 half = n >> 1;
    u32 guess = divide_step(static_cast<u32>(half >> 32), static_cast<u32>(half), leading, &left) >> (31 - shift);
    if (guess != 0) --guess;
    u64 remains = n - d * guess;
    if (remains >= d) {
        remains -= d;
        ++guess;
    }
    *rest = remains;
    return guess;
}

inline i64 divide_signed(i64 n, i64 d, i64* rest) {
    const u64 a = n < 0 ? 0 - static_cast<u64>(n) : static_cast<u64>(n);
    const u64 b = d < 0 ? 0 - static_cast<u64>(d) : static_cast<u64>(d);
    u64 left = 0;
    const u64 q = divide(a, b, &left);
    *rest = static_cast<i64>(n < 0 ? 0 - left : left);
    return static_cast<i64>((n < 0) != (d < 0) ? 0 - q : q);
}

}
