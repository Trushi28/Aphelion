#pragma once

using u8  = unsigned char;
using u16 = unsigned short;
using u32 = unsigned int;
using u64 = unsigned long long;
using i8  = signed char;
using i16 = signed short;
using i32 = signed int;
using i64 = signed long long;
#ifdef __i386__
using usize = u32;
using uptr = u32;
using iptr = i32;
#else
using usize = u64;
using uptr = u64;
using iptr = i64;
#endif

static_assert(sizeof(u64) == 8, "u64 must be 8 bytes");
#ifdef __i386__
static_assert(sizeof(void*) == 4 && sizeof(usize) == sizeof(__SIZE_TYPE__), "the 32-bit host has pointers of 4 bytes");
#else
static_assert(sizeof(void*) == 8, "kernel must be built 64-bit");
#endif

#define ALWAYS_INLINE inline __attribute__((always_inline))
#define PACKED __attribute__((packed))
#define NORETURN __attribute__((noreturn))
#define UNUSED __attribute__((unused))

#if __STDC_HOSTED__
#include <new>
#else
inline void* operator new(__SIZE_TYPE__, void* p) noexcept { return p; }
inline void* operator new[](__SIZE_TYPE__, void* p) noexcept { return p; }
#endif

extern "C" void* memset(void* dst, int v, usize n);
extern "C" void* memcpy(void* dst, const void* src, usize n);
extern "C" void* memmove(void* dst, const void* src, usize n);
extern "C" int   memcmp(const void* a, const void* b, usize n);
extern "C" usize strlen(const char* s);

#include <cosmos/mem.hpp>
