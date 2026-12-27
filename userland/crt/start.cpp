#ifdef __i386__
#include <wide32.hpp>
#endif
#include <aphelion.hpp>

#ifndef __i386__
asm(R"(
.section .text.start,"ax",@progbits
.globl _start
.type _start,@function
_start:
    xorl %ebp, %ebp
    andq $-16, %rsp
    call aphelion_main
    movq %rax, %rdi
    xorl %eax, %eax
    syscall
    ud2
.size _start, .-_start
)");
#endif

extern "C" void* memset(void* dst, int value, usize n) {
    u8* p = static_cast<u8*>(dst);
    for (usize i = 0; i < n; ++i) p[i] = static_cast<u8>(value);
    return dst;
}

extern "C" void* memcpy(void* dst, const void* src, usize n) {
    u8* d = static_cast<u8*>(dst);
    const u8* s = static_cast<const u8*>(src);
    for (usize i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}

extern "C" void* memmove(void* dst, const void* src, usize n) {
    u8* d = static_cast<u8*>(dst);
    const u8* s = static_cast<const u8*>(src);
    if (d < s) {
        for (usize i = 0; i < n; ++i) d[i] = s[i];
    } else {
        for (usize i = n; i > 0; --i) d[i - 1] = s[i - 1];
    }
    return dst;
}

extern "C" int memcmp(const void* a, const void* b, usize n) {
    const u8* x = static_cast<const u8*>(a);
    const u8* y = static_cast<const u8*>(b);
    for (usize i = 0; i < n; ++i) {
        if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    }
    return 0;
}

#ifdef __i386__
extern "C" {
u64 __udivmoddi4(u64 n, u64 d, u64* rest) {
    u64 left = 0;
    const u64 q = wide32::divide(n, d, &left);
    if (rest) *rest = left;
    return q;
}

i64 __divmoddi4(i64 n, i64 d, i64* rest) { return wide32::divide_signed(n, d, rest); }

u64 __udivdi3(u64 n, u64 d) {
    u64 left;
    return wide32::divide(n, d, &left);
}

u64 __umoddi3(u64 n, u64 d) {
    u64 left;
    wide32::divide(n, d, &left);
    return left;
}

i64 __divdi3(i64 n, i64 d) {
    i64 left;
    return wide32::divide_signed(n, d, &left);
}

i64 __moddi3(i64 n, i64 d) {
    i64 left;
    wide32::divide_signed(n, d, &left);
    return left;
}
}
#endif
