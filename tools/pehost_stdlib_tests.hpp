#pragma once
#include <errno.h>
#include <time.h>

extern "C" {
long long strtoll(const char*, char**, int);
unsigned long long strtoull(const char*, char**, int);
int isalpha(int);
int isdigit(int);
int isalnum(int);
int isxdigit(int);
int iscntrl(int);
int isprint(int);
int isgraph(int);
int ispunct(int);
int toupper(int);
}

namespace {

namespace stdlibs {

namespace crt = pehost::msvcrt;
using pehost::ucrt::Tm;

template <class Mine, class Real>
bool same_number(const char* text, i32 base, Mine mine, Real real) {
    char* mine_end = nullptr;
    char* real_end = nullptr;
    pehost::msvcrt::errno_ref() = 0;
    errno = 0;
    auto a = mine(text, &mine_end, base);
    int mine_error = pehost::msvcrt::errno_ref();
    auto b = real(text, &real_end, base);
    int real_error = errno;
    bool ok = static_cast<u64>(a) == static_cast<u64>(b) && mine_end == real_end && mine_error == real_error;
    if (!ok) printf("  \"%s\" base %d: %lld/%lld end %ld/%ld errno %d/%d\n", text, base, static_cast<long long>(a), static_cast<long long>(b), static_cast<long>(mine_end - text), static_cast<long>(real_end - text), mine_error, real_error);
    return ok;
}

bool same_everywhere(const char* text, i32 base) {
    using LL = long long;
    using ULL = unsigned long long;
    bool ok = same_number(text, base, [](const char* s, char** e, i32 b) { return crt::strtoll(s, e, b); }, [](const char* s, char** e, i32 b) -> LL { return ::strtoll(s, e, b); });
    ok = same_number(text, base, [](const char* s, char** e, i32 b) { return crt::strtoull(s, e, b); }, [](const char* s, char** e, i32 b) -> ULL { return ::strtoull(s, e, b); }) && ok;
    ok = same_number(text, base, [](const char* s, char** e, i32 b) { return crt::strtol(s, e, b); }, [](const char* s, char** e, i32 b) -> i32 {
        LL v = ::strtoll(s, e, b);
        if (v > 0x7FFFFFFFLL || v < -0x80000000LL) errno = ERANGE;
        return v > 0x7FFFFFFFLL ? 0x7FFFFFFF : v < -0x80000000LL ? -0x7FFFFFFF - 1 : static_cast<i32>(v);
    }) && ok;
    return ok;
}

void number_text_tests() {
    bool ok = true;
    for (const char* s : { "0", "12", "-12", "+7", "  \t\n42abc", "0x1F", "0X1fg", "0x", "0xg", "0755", "08", "-0", "", " ", "-", "+-3", "2147483647", "2147483648", "-2147483648", "-2147483649", "9223372036854775807",
                           "9223372036854775808", "-9223372036854775808", "-9223372036854775809", "18446744073709551615", "18446744073709551616", "-18446744073709551615", "99999999999999999999999z", "zz", "7fffffff" })
        for (i32 base : { 0, 2, 8, 10, 16, 36 }) ok = same_everywhere(s, base) && ok;
    static const char ALPHABET[] = "0123456789abcxXzZ-+ \t";
    for (u32 round = 0; round < (g_quick ? 20000u : 200000u); ++round) {
        char text[28];
        u32 n = static_cast<u32>(below(sizeof(text) - 1));
        for (u32 i = 0; i < n; ++i) text[i] = ALPHABET[below(sizeof(ALPHABET) - 1)];
        text[n] = 0;
        ok = same_everywhere(text, below(2) ? 0 : 2 + static_cast<i32>(below(35))) && ok;
        if (!ok) break;
    }
    expect(ok, "whole numbers in text are read as the C library reads them: value, end and error, for every base");
    char* end = nullptr;
    crt::errno_ref() = 0;
    expect(crt::strtoul("-1", &end, 10) == 0xFFFFFFFFu && crt::errno_ref() == 0 && crt::strtoul("4294967296", &end, 10) == 0xFFFFFFFFu && crt::errno_ref() == 34, "an unsigned long is 32 bits: minus one wraps and 2 to the 32nd is out of range");
    crt::errno_ref() = 0;
    expect(crt::strtol("12", &end, 1) == 0 && crt::errno_ref() == 22 && crt::atoi(" -31x") == -31 && crt::_atoi64("8589934592") == 8589934592ll, "a base of one is refused");
}

void ctype_tests() {
    bool ok = true;
    for (i32 c = -1; c < 128; ++c) {
        ok = !crt::isalpha(c) == !::isalpha(c) && !crt::isdigit(c) == !::isdigit(c) && !crt::isalnum(c) == !::isalnum(c) && !crt::isxdigit(c) == !::isxdigit(c) && !crt::iscntrl(c) == !::iscntrl(c) && ok;
        ok = !crt::isprint(c) == !::isprint(c) && !crt::isgraph(c) == !::isgraph(c) && !crt::ispunct(c) == !::ispunct(c) && crt::toupper(c) == ::toupper(c) && ok;
    }
    expect(ok, "character classes agree with the C library over ASCII");
    u16 wide_char = 9;
    char narrow = 9;
    expect(crt::mbrtowc(&wide_char, "\xE9", 1, nullptr) == 1 && wide_char == 0xE9 && crt::mbrtowc(&wide_char, "", 1, nullptr) == 0 && wide_char == 0 && crt::mbrtowc(&wide_char, "a", 0, nullptr) == static_cast<u64>(-2) && crt::mbrtowc(nullptr, nullptr, 0, nullptr) == 0,
           "one byte becomes one wide character in the C locale, and no bytes is an unfinished character");
    crt::errno_ref() = 0;
    expect(crt::wcrtomb(&narrow, 0xE9, nullptr) == 1 && static_cast<u8>(narrow) == 0xE9 && crt::wcrtomb(&narrow, 0x20AC, nullptr) == static_cast<u64>(-1) && crt::errno_ref() == 42, "a wide character with no byte is refused");
}

PEHOST_WINAPI i32 by_value(const void* a, const void* b) {
    u32 x = *static_cast<const u32*>(a), y = *static_cast<const u32*>(b);
    return x < y ? -1 : x > y;
}

void sort_tests() {
    bool ok = true;
    static u32 v[700], original[700];
    for (u32 round = 0; round < (g_quick ? 200u : 2000u); ++round) {
        u32 n = static_cast<u32>(below(700));
        u32 range = below(3) ? 10 : 0xFFFFFFFF;
        u64 total = 0;
        for (u32 i = 0; i < n; ++i) total += v[i] = original[i] = static_cast<u32>(below(range));
        crt::qsort(v, n, 4, reinterpret_cast<void*>(&by_value));
        for (u32 i = 0; i < n; ++i) total -= v[i];
        for (u32 i = 1; i < n; ++i) ok = v[i - 1] <= v[i] && ok;
        ok = total == 0 && ok;
        if (n) {
            u32 key = original[below(n)];
            u32* found = static_cast<u32*>(crt::bsearch(&key, v, n, 4, reinterpret_cast<void*>(&by_value)));
            ok = found && *found == key && ok;
        }
        u32 missing = 0xFFFFFFFF;
        ok = !crt::bsearch(&missing, v, n, 4, reinterpret_cast<void*>(&by_value)) && ok;
    }
    expect(ok, "arrays of every length up to 700 are sorted and searched");
    crt::srand(1);
    i32 a = crt::rand(), b = crt::rand(), c = crt::rand();
    expect(a == 41 && b == 18467 && c == 6334, "the random numbers are the well-known ones of this runtime");
}

void time_tests() {
    bool ok = true;
    for (u32 round = 0; round < (g_quick ? 20000u : 200000u); ++round) {
        i64 t = static_cast<i64>(round < 4 ? (const u64[]){ 0, 951782400, 4107542400, 32536850399 }[round] : below(32536850400ull));
        time_t real = t;
        tm want{};
        gmtime_r(&real, &want);
        Tm got{};
        ok = crt::_gmtime64_s(&got, &t) == 0 && got.sec == want.tm_sec && got.min == want.tm_min && got.hour == want.tm_hour && got.mday == want.tm_mday && got.mon == want.tm_mon && got.year == want.tm_year && got.wday == want.tm_wday &&
             got.yday == want.tm_yday && crt::_mktime64(&got) == t && ok;
        Tm loose{ static_cast<i32>(below(200)), static_cast<i32>(below(200)), static_cast<i32>(below(90)), static_cast<i32>(below(90)) - 20, static_cast<i32>(below(60)) - 24, 80 + static_cast<i32>(below(500)), 0, 0, 0 };
        tm same{};
        same.tm_sec = loose.sec, same.tm_min = loose.min, same.tm_hour = loose.hour, same.tm_mday = loose.mday, same.tm_mon = loose.mon, same.tm_year = loose.year;
        ok = crt::_mktime64(&loose) == timegm(&same) && loose.mday == same.tm_mday && loose.mon == same.tm_mon && ok;
    }
    expect(ok, "dates from 1970 to the year 3000 agree with the C library both ways, with fields out of range put right");
    i64 before = -1, after = 32536850400;
    Tm none{};
    expect(crt::_gmtime64(&before) == nullptr && crt::_gmtime64(&after) == nullptr && crt::_gmtime64_s(&none, &before) == 22 && none.year == -1 && crt::_gmtime64(nullptr) == nullptr, "a time before 1970 or after the year 3000 is refused");
}

bool close_to(double got, long double want, u32* off) {
    double w = static_cast<double>(want);
    if (got == w || (got != got && w != w)) return true;
    ++*off;
    return __builtin_nextafter(got, w) == w;
}

void maths_tests() {
    bool ok = true;
    u32 off = 0;
    u32 rounds = g_quick ? 5000 : 60000;
    for (u32 i = 0; i < rounds; ++i) {
        u64 bits = rnd() & ~(1ull << 63);
        double x;
        __builtin_memcpy(&x, &bits, 8);
        if (below(2)) x = __builtin_ldexp(1.0 + static_cast<double>(below(1ull << 52)) * 0x1p-52, static_cast<int>(below(40)) - 20);
        if (!__builtin_isfinite(x)) continue;
        ok = close_to(crt::log(x), __builtin_logl(static_cast<long double>(x)), &off) && close_to(crt::log10(x), __builtin_log10l(static_cast<long double>(x)), &off) && close_to(crt::log2(x), __builtin_log2l(static_cast<long double>(x)), &off) && ok;
        double e = (static_cast<double>(below(1ull << 53)) * 0x1p-52 - 1) * 740;
        ok = close_to(crt::exp(e), __builtin_expl(static_cast<long double>(e)), &off) && ok;
        u64 other = rnd();
        double y;
        __builtin_memcpy(&y, &other, 8);
        if (below(2)) y = x / static_cast<double>(1 + below(1000));
        double mine = crt::fmod(x, y), real = __builtin_fmod(x, y);
        ok = (__builtin_memcmp(&mine, &real, 8) == 0 || (mine != mine && real != real)) && ok;
        double s = below(2) ? -x : x;
        if (below(2)) s = (static_cast<double>(below(4000)) - 2000) / 4;
        ok = crt::ceil(s) == __builtin_ceil(s) && crt::floor(s) == __builtin_floor(s) && crt::trunc(s) == __builtin_trunc(s) && crt::round(s) == __builtin_round(s) && __builtin_signbit(crt::ceil(s)) == __builtin_signbit(__builtin_ceil(s)) && ok;
        float sf = static_cast<float>(s);
        ok = (crt::ceilf(sf) == __builtin_ceilf(sf) && crt::floorf(sf) == __builtin_floorf(sf)) && ok;
        if (!ok) {
            printf("  wrong near x=%a e=%a y=%a s=%a\n", x, e, y, s);
            break;
        }
    }
    printf("  %u of %u logarithms and exponentials are not the nearest double\n", off, rounds * 4);
    expect(ok && off * 200 < rounds * 4, "logarithms, exponentials, remainders and rounding match the C library, almost always to the last bit");
    crt::errno_ref() = 0;
    double pole = crt::log(0.0);
    i32 pole_error = crt::errno_ref();
    crt::errno_ref() = 0;
    double domain = crt::log10(-1.0);
    expect(pole == -__builtin_huge_val() && pole_error == 34 && domain != domain && crt::errno_ref() == 33 && crt::log10(1000.0) == 3.0 && crt::log2(8.0) == 3.0 && crt::exp(0.0) == 1.0, "a logarithm of zero is out of range, of a negative outside its domain, and exact powers come out exact");
}

void memory_tests() {
    bool ok = true;
    for (u64 alignment : { 1ull, 16ull, 64ull, 4096ull }) {
        u8* p = static_cast<u8*>(crt::_aligned_malloc(100, alignment));
        ok = p && reinterpret_cast<u64>(p) % alignment == 0 && ok;
        if (p) __builtin_memset(p, 0x5A, 100);
        crt::_aligned_free(p);
    }
    crt::_aligned_free(nullptr);
    crt::errno_ref() = 0;
    expect(ok && !crt::_aligned_malloc(8, 24) && crt::errno_ref() == 22 && !crt::_aligned_malloc(~0ull - 4, 16) && crt::errno_ref() == 12, "aligned memory is aligned, and a bad alignment or an impossible size is refused");
    expect(crt::strnlen("abc", 2) == 2 && crt::strnlen("abc", 9) == 3, "a bounded length stops at the bound");
}

void descriptor_tests() {
    crt::errno_ref() = 0;
    bool ok = crt::_get_osfhandle(77) == -1 && crt::errno_ref() == 9 && crt::_close(77) == -1 && crt::_read(-1, nullptr, 1) == -1 && crt::_write(5000, "x", 1) == -1 && crt::_lseeki64(77, 0, 0) == -1;
    ok = crt::_setmode(1, 0x8000) == 0x4000 && crt::_setmode(1, 0x4000) == 0x8000 && crt::_setmode(1, 3) == -1 && crt::_fileno(nullptr) == -1 && ok;
    expect(ok, "a file number that is not open is refused by every call, and the mode of standard output can be changed and read back");
}

}

void library_tests() {
    stdlibs::number_text_tests();
    stdlibs::ctype_tests();
    stdlibs::sort_tests();
    stdlibs::time_tests();
    stdlibs::maths_tests();
    stdlibs::memory_tests();
    stdlibs::descriptor_tests();
}

}
