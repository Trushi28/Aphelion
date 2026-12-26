#include <algorithm>
#include <climits>
#include <cmath>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <fcntl.h>
#include <fnmatch.h>
#include <getopt.h>
#include <locale.h>
#include <random>
#include <string>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <thread>
#include <time.h>
#include <unistd.h>
#include <vector>

extern "C" const void* mach_find(const char* name);
extern "C" bool mach_set_up(char** env);
extern char** environ;

namespace {

using u8 = unsigned char;
using u32 = unsigned;
using u64 = unsigned long;
using i32 = int;
using i64 = long;

std::mt19937_64 g_random(20261223);
u64 g_checks = 0;
u32 g_failures = 0;

u64 below(u64 n) { return g_random() % n; }

void fail(const char* format, ...) {
    if (++g_failures > 40) return;
    va_list args;
    va_start(args, format);
    std::printf("FAIL: ");
    std::vprintf(format, args);
    std::printf("\n");
    va_end(args);
}
#define CHECK(CONDITION, ...)                 \
    do {                                      \
        ++g_checks;                           \
        if (!(CONDITION)) fail(__VA_ARGS__);  \
    } while (0)

template <class F>
F* mac(const char* name) {
    const void* p = mach_find(name);
    if (!p) {
        std::printf("FAIL: %s is missing\n", name);
        std::exit(1);
    }
    return reinterpret_cast<F*>(const_cast<void*>(p));
}

std::string shown(const std::string& s) {
    std::string out;
    for (u8 c : s) {
        char t[8];
        std::snprintf(t, sizeof(t), c >= 32 && c < 127 ? "%c" : "\\x%02x", c);
        out += t;
    }
    return out;
}

double any_double() {
    u64 b = g_random();
    double v;
    switch (below(8)) {
        case 0: std::memcpy(&v, &b, 8); return v;
        case 1: return static_cast<double>(static_cast<i64>(b) >> below(64));
        case 2: return static_cast<double>(static_cast<i64>(below(2000001)) - 1000000) / 1000;
        case 3: return std::ldexp(static_cast<double>(below(1024)) + 0.5, static_cast<i32>(below(40)) - 30);
        case 4: return std::pow(10, static_cast<double>(below(60)) - 30);
        case 5: return below(4) == 0 ? 0.0 : below(2) ? INFINITY : -0.0;
        case 6: b &= 0x800FFFFFFFFFFFFFull; std::memcpy(&v, &b, 8); return v;
        default: return static_cast<double>(below(100000)) / 8 * (below(2) ? 1 : -1);
    }
}

using Snprintf = i32(char*, u64, const char*, ...);

template <class T>
void compare_print(Snprintf* ours, const std::string& format, i32 width, i32 places, u32 stars, T value) {
    char a[6000], b[6000];
    i32 x, y;
    if (stars == 0) {
        x = ours(a, sizeof(a), format.c_str(), value);
        y = std::snprintf(b, sizeof(b), format.c_str(), value);
    } else if (stars == 1) {
        x = ours(a, sizeof(a), format.c_str(), width, value);
        y = std::snprintf(b, sizeof(b), format.c_str(), width, value);
    } else {
        x = ours(a, sizeof(a), format.c_str(), width, places, value);
        y = std::snprintf(b, sizeof(b), format.c_str(), width, places, value);
    }
    CHECK(x == y && std::strcmp(a, b) == 0, "printf %s (%d %d): [%s] %d, glibc [%s] %d", format.c_str(), width, places, a, x, b, y);
}

void print_tests() {
    auto* ours = mac<Snprintf>("_snprintf");
    static const char* const strings[] = { "", "a", "hello", "a longer piece of text", "\xc3\xa9t\xc3\xa9", nullptr };
    for (u32 round = 0; round < 400000; ++round) {
        std::string f = "<%";
        for (u32 i = below(4); i > 0; --i) f += "-+ #0"[below(5)];
        u32 stars = 0;
        i32 width = static_cast<i32>(below(60)) - 20, places = static_cast<i32>(below(40)) - 4;
        u32 how = below(4);
        if (how == 1) f += std::to_string(below(40) + 1);
        if (how == 2) {
            f += "*";
            stars = 1;
        }
        u32 kind = below(12);
        bool precise = below(2);
        if (precise && stars == 1 && below(2)) {
            f += ".*";
            stars = 2;
        } else if (precise) {
            f += "." + (below(8) ? std::to_string(kind >= 8 && below(20) == 0 ? below(1100) : below(30)) : std::string());
        }
        u64 raw = g_random() >> below(64);
        if (below(3) == 0) raw = 0 - raw;
        if (below(30) == 0) raw = 0;
        auto end = [&](const char* tail) { return f + tail + ">"; };
        switch (kind) {
            case 0: compare_print(ours, end(&"d\0i\0u\0x\0X\0o"[below(6) * 2]), width, places, stars, static_cast<i32>(raw)); break;
            case 1: compare_print(ours, end((std::string("l") + "diuxXo"[below(6)]).c_str()), width, places, stars, static_cast<i64>(raw)); break;
            case 2: compare_print(ours, end((std::string("ll") + "diuxXo"[below(6)]).c_str()), width, places, stars, static_cast<long long>(raw)); break;
            case 3: compare_print(ours, end((std::string(below(2) ? "h" : "hh") + "diuxXo"[below(6)]).c_str()), width, places, stars, static_cast<i32>(raw)); break;
            case 4: compare_print(ours, end((std::string(1, "jzt"[below(3)]) + "dxu"[below(3)]).c_str()), width, places, stars, raw); break;
            case 5: compare_print(ours, end("c"), width, places, stars, static_cast<i32>('a' + below(26))); break;
            case 6:
            case 7: {
                const char* s = strings[below(6)];
                if (!s && f.find('.') != std::string::npos) s = "x";
                compare_print(ours, end("s"), width, places, stars, s);
                break;
            }
            case 8:
            case 9: {
                double v = any_double();
                if (v != v) break;
                compare_print(ours, end((std::string(1, "fFeEgG"[below(6)])).c_str()), width, places, stars, v);
                break;
            }
            case 10: {
                double v = any_double();
                if (v != v || std::fpclassify(v) == FP_SUBNORMAL) break;
                compare_print(ours, end(below(2) ? "a" : "A"), width, places, stars, v);
                break;
            }
            default: {
                long double v = static_cast<long double>(any_double()) * (below(2) ? 1.0L : 1.1L);
                if (v == v) compare_print(ours, end((std::string("L") + "fFeEgGaA"[below(std::fpclassify(v) == FP_SUBNORMAL || v == 0 ? 6 : 8)]).c_str()), width, places, stars, v);
                break;
            }
        }
    }
    char a[200], b[200];
    ours(a, sizeof(a), "%3$s %1$d %2$*4$.2f|%1$x", 77, 3.14159, "third", 9);
    std::snprintf(b, sizeof(b), "%3$s %1$d %2$*4$.2f|%1$x", 77, 3.14159, "third", 9);
    CHECK(std::strcmp(a, b) == 0, "positions: %s, glibc %s", a, b);
    i32 n = 0;
    CHECK(ours(a, 5, "%s%n!", "abcdefgh", &n) == 9 && std::strcmp(a, "abcd") == 0 && n == 8, "a short buffer: %s %d", a, n);
    CHECK(ours(a, sizeof(a), "%p %s", nullptr, static_cast<const char*>(nullptr)) == 10 && std::strcmp(a, "0x0 (null)") == 0, "null values: %s", a);
}

template <class T>
bool same_number(T a, T b) {
    return a == b ? std::signbit(a) == std::signbit(b) : a != a && b != b;
}

std::string number_text() {
    std::string s;
    static const char* const odd[] = { "inf", "-INFINITY", "nan", "NAN(12)", "nan(", "0x", "0x.", "0xg", ".", "-", "+.e1", "1e", "1e+", "1e-", "0x1p", "0x1p+", "1.e5", ".5", "infinit", "0x.8p1", "00001", "-0", "-0x0p0" };
    if (below(12) == 0) return odd[below(sizeof(odd) / sizeof(odd[0]))];
    if (below(10) == 0) s += " \t"[below(2)];
    if (below(3) == 0) s += "+-"[below(2)];
    bool hex = below(4) == 0;
    if (hex) s += below(2) ? "0x" : "0X";
    u32 before = below(below(8) ? 6 : 420), after = below(below(8) ? 20 : 900);
    auto digit = [&] { return hex ? "0123456789abcdefABCDEF"[below(22)] : below(3) == 0 ? "09"[below(2)] : static_cast<char>('0' + below(10)); };
    for (u32 i = 0; i < before; ++i) s += digit();
    if (below(3)) {
        s += '.';
        for (u32 i = 0; i < after; ++i) s += digit();
    }
    if (below(2)) {
        s += hex ? "pP"[below(2)] : "eE"[below(2)];
        if (below(2)) s += "+-"[below(2)];
        s += std::to_string(below(below(6) ? 60 : hex ? 1200 : 400));
    }
    if (below(8) == 0) s += "xyz"[below(3)];
    return s;
}

template <class T>
void read_number(const char* name, T (*theirs)(const char*, char**), const std::string& s) {
    char *p, *q;
    T a = mac<T(const char*, char**)>(name)(s.c_str(), &p), b = theirs(s.c_str(), &q);
    CHECK(same_number(a, b) && p == q, "%s(\"%s\"): %La at %ld, glibc %La at %ld", name, s.c_str(), static_cast<long double>(a), p - s.c_str(), static_cast<long double>(b), q - s.c_str());
}

void number_tests() {
    for (u32 i = 0; i < 300000; ++i) {
        std::string s = number_text();
        read_number<double>("_strtod", &std::strtod, s);
        read_number<float>("_strtof", &std::strtof, s);
        read_number<long double>("_strtold", &std::strtold, s);
        char text[64];
        double v = any_double();
        std::snprintf(text, sizeof(text), "%.17g", v);
        CHECK(v != v || mac<double(const char*, char**)>("_strtod")(text, nullptr) == v, "round trip of %s", text);
    }
    for (u32 i = 0; i < 200000; ++i) {
        std::string s;
        if (below(5) == 0) s += ' ';
        if (below(3) == 0) s += "+-"[below(2)];
        if (below(3) == 0) s += below(2) ? "0x" : "0";
        for (u32 k = below(24); k > 0; --k) s += "0123456789abcdefzZ"[below(below(3) ? 10 : 18)];
        i32 base = below(3) == 0 ? 0 : static_cast<i32>(below(37));
        if (base == 1) base = 10;
        if ((base == 0 || base == 2) && s.find("0b") != std::string::npos) continue;
        char *p, *q;
        errno = 0;
        i64 b = std::strtol(s.c_str(), &q, base);
        i32 e = errno;
        i32* ours = mac<i32*()>("___error")();
        *ours = 0;
        i64 a = mac<i64(const char*, char**, i32)>("_strtol")(s.c_str(), &p, base);
        CHECK(a == b && p == q && (*ours == ERANGE) == (e == ERANGE), "strtol(\"%s\", %d): %ld at %ld error %d, glibc %ld at %ld error %d", s.c_str(), base, a, p - s.c_str(), *ours, b, q - s.c_str(), e);
        errno = 0;
        u64 d = std::strtoul(s.c_str(), &q, base);
        e = errno;
        *ours = 0;
        u64 c = mac<u64(const char*, char**, i32)>("_strtoul")(s.c_str(), &p, base);
        CHECK(c == d && p == q && (*ours == ERANGE) == (e == ERANGE), "strtoul(\"%s\", %d): %lu, glibc %lu", s.c_str(), base, c, d);
    }
}

void scan_tests() {
    auto* ours = mac<i32(const char*, const char*, ...)>("_sscanf");
    static const char* const formats[] = { "%d%n", "%i%n", "%u%n", "%x%n", "%o%n", "%3d%n", " %d , %n", "%d%%%n" };
    static const char* const inputs[] = { "12", " -34x", "0x1F", "077", "+9", "abc", "", "  ", "12345678", "5 6", "7 , ", "8%", "-", "0x", "99999999999" };
    for (const char* f : formats)
        for (const char* s : inputs) {
            i32 a = -1, an = -1, b = -1, bn = -1;
            i32 x = ours(s, f, &a, &an), y = std::sscanf(s, f, &b, &bn);
            bool wide = std::strlen(s) > 10 || std::strcmp(s, "0x") == 0;
            CHECK(wide || (x == y && a == b && an == bn), "sscanf(\"%s\", \"%s\"): %d %d %d, glibc %d %d %d", s, f, x, a, an, y, b, bn);
        }
    static const char* const texts[] = { "%s", "%5s", "%[a-z]", "%[^a-z]", "%[]x]", "%[^]x]", "%3c", "%2[0-9-]", "%[a-]" };
    static const char* const words[] = { "hello world", "ABC def", "]x]yz", "12-34", " lead", "", "abc", "a-b-c" };
    for (const char* f : texts)
        for (const char* s : words) {
            char a[64] = {}, b[64] = {};
            i32 x = ours(s, f, a), y = std::sscanf(s, f, b);
            CHECK(x == y && std::memcmp(a, b, 64) == 0, "sscanf(\"%s\", \"%s\"): %d [%s], glibc %d [%s]", s, f, x, a, y, b);
        }
    for (u32 i = 0; i < 100000; ++i) {
        std::string s = number_text();
        if (s.size() > 200) continue;
        double a = 0, b = 0;
        char ra[8] = {}, rb[8] = {};
        i32 x = ours(s.c_str(), "%lf%3s", &a, ra), y = std::sscanf(s.c_str(), "%lf%3s", &b, rb);
        bool clean = s.find_first_of("xXpP(") == std::string::npos && !s.empty() && std::isdigit(static_cast<u8>(s.back())) && std::isdigit(static_cast<u8>(s[0]));
        if (clean) CHECK(x == y && same_number(a, b) && std::strcmp(ra, rb) == 0, "sscanf(\"%s\", %%lf%%3s): %d %a %s, glibc %d %a %s", s.c_str(), x, a, ra, y, b, rb);
    }
    long long big = 0;
    signed char tiny[4] = { 1, 1, 1, 1 };
    CHECK(ours("-9223372036854775808 300", "%lld %hhd", &big, &tiny[1]) == 2 && big == LLONG_MIN && tiny[0] == 1 && tiny[1] == 44 && tiny[2] == 1, "sizes of scanned numbers");
}

std::string any_text(u32 most, const char* from) {
    std::string s;
    u64 n = std::strlen(from);
    for (u32 i = below(most + 1); i > 0; --i) s += from[below(n)];
    return s;
}

i32 sign(i32 v) { return (v > 0) - (v < 0); }

void text_tests() {
    for (u32 i = 0; i < 200000; ++i) {
        std::string a = any_text(below(4) ? 12 : 90, "abAB\xc3\x80 /"), b = any_text(4, "abAB\xc3");
        const char *s = a.c_str(), *t = b.c_str();
        u64 n = below(100);
        i32 c = "abAB\xc3\0"[below(6)];
#define SAME(NAME, TYPE, CALL)                                    \
    do {                                                          \
        auto* f = mac<TYPE>("_" #NAME);                           \
        auto x = f CALL;                                          \
        auto y = ::NAME CALL;                                     \
        CHECK(x == y, #NAME " of \"%s\" and \"%s\"", shown(a).c_str(), shown(b).c_str()); \
    } while (0)
#define SIGN(NAME, TYPE, CALL) CHECK(sign(mac<TYPE>("_" #NAME) CALL) == sign(::NAME CALL), #NAME " of \"%s\" and \"%s\"", shown(a).c_str(), shown(b).c_str())
        SAME(strlen, u64(const char*), (s));
        SAME(strnlen, u64(const char*, u64), (s, n));
        SAME(strchr, const char*(const char*, i32), (s, c));
        SAME(strrchr, const char*(const char*, i32), (s, c));
        SAME(strstr, const char*(const char*, const char*), (s, t));
        SAME(strcasestr, const char*(const char*, const char*), (s, t));
        SAME(strspn, u64(const char*, const char*), (s, t));
        SAME(strcspn, u64(const char*, const char*), (s, t));
        SAME(strpbrk, const char*(const char*, const char*), (s, t));
        SAME(memchr, const void*(const void*, i32, u64), (s, c, a.size()));
        SAME(memrchr, const void*(const void*, i32, u64), (s, c, a.size()));
        if (!b.empty()) SAME(memmem, const void*(const void*, u64, const void*, u64), (s, a.size(), t, b.size()));
        SIGN(strcmp, i32(const char*, const char*), (s, t));
        SIGN(strncmp, i32(const char*, const char*, u64), (s, t, n % 5));
        SIGN(strcasecmp, i32(const char*, const char*), (s, t));
        SIGN(strncasecmp, i32(const char*, const char*, u64), (s, t, n % 5));
        SIGN(memcmp, i32(const void*, const void*, u64), (s, t, std::min(a.size(), b.size())));
        char x[256], y[256];
        for (u32 k = 0; k < 256; ++k) x[k] = y[k] = 'z';
        u64 room = n % 60 + 1;
        x[0] = y[0] = 0;
        CHECK(mac<u64(char*, const char*, u64)>("_strlcpy")(x, s, room) == ::strlcpy(y, s, room) && std::memcmp(x, y, 256) == 0, "strlcpy");
        CHECK(mac<u64(char*, const char*, u64)>("_strlcat")(x, t, room) == ::strlcat(y, t, room) && std::memcmp(x, y, 256) == 0, "strlcat");
        mac<char*(char*, const char*, u64)>("_strncat")(x, t, n % 6);
        ::strncat(y, t, n % 6);
        CHECK(std::memcmp(x, y, 256) == 0, "strncat");
        mac<char*(char*, const char*, u64)>("_strncpy")(x, s, n);
        ::strncpy(y, s, n);
        CHECK(std::memcmp(x, y, 256) == 0, "strncpy");
        std::string p = a, q = a;
        char *ka = nullptr, *kb = nullptr, *pa = mac<char*(char*, const char*, char**)>("_strtok_r")(p.data(), "a /", &ka), *pb = ::strtok_r(q.data(), "a /", &kb);
        while (pa && pb) {
            CHECK(pa - p.data() == pb - q.data() && std::strcmp(pa, pb) == 0, "strtok_r of \"%s\"", shown(a).c_str());
            pa = mac<char*(char*, const char*, char**)>("_strtok_r")(nullptr, "a /", &ka);
            pb = ::strtok_r(nullptr, "a /", &kb);
        }
        CHECK(!pa && !pb, "strtok_r of \"%s\" stopped early", shown(a).c_str());
    }
    static const char* const patterns = "ab*?[]!-\\/.^";
    for (u32 i = 0; i < 400000; ++i) {
        std::string p = any_text(7, patterns), s = any_text(7, "ab./-]");
        if (p.find('[') != std::string::npos || p.find("\\/") != std::string::npos || (!p.empty() && p.back() == '\\')) continue;
        i32 flags = static_cast<i32>(below(8)), theirs = (flags & 1 ? FNM_NOESCAPE : 0) | (flags & 2 ? FNM_PATHNAME : 0) | (flags & 4 ? FNM_PERIOD : 0);
        i32 x = mac<i32(const char*, const char*, i32)>("_fnmatch")(p.c_str(), s.c_str(), flags), y = ::fnmatch(p.c_str(), s.c_str(), theirs);
        CHECK((x == 0) == (y == 0), "fnmatch(\"%s\", \"%s\", %d): %d, glibc %d", p.c_str(), s.c_str(), flags, x, y);
    }
    static const char* const sets[][3] = { { "[ab]c", "bc", "0" }, { "[!ab]c", "bc", "1" }, { "[!ab]c", "cc", "0" }, { "[a-c]", "b", "0" }, { "[a-c]", "d", "1" }, { "[]a]", "]", "0" }, { "[]", "[]", "0" },
                                           { "[[:digit:]]x", "5x", "0" }, { "[[:alpha:]]", "5", "1" }, { "x[a-", "x[a-", "0" }, { "[\\]]", "]", "0" }, { "*[0-9]", "abc7", "0" }, { "a*b*c*d", "axxbxxcxxe", "1" } };
    for (auto& t : sets) CHECK(mac<i32(const char*, const char*, i32)>("_fnmatch")(t[0], t[1], 0) == t[2][0] - '0', "fnmatch(\"%s\", \"%s\")", t[0], t[1]);
}

void wide_tests() {
    setlocale(LC_ALL, "C.UTF-8");
    CHECK(std::strcmp(mac<char*(i32, const char*)>("_setlocale")(0, "en_US.UTF-8"), "en_US.UTF-8") == 0, "setlocale");
    for (u32 i = 0; i < 400000; ++i) {
        char s[8];
        for (char& c : s) c = static_cast<char>(below(3) == 0 ? below(128) : below(2) ? 0x80 + below(64) : 0xC0 + below(64));
        u64 n = below(6) + 1;
        i32 x = -7;
        wchar_t y = -7;
        alignas(8) char state[128] = {};
        mbstate_t theirs{};
        u64 a = mac<u64(i32*, const char*, u64, void*)>("_mbrtowc")(&x, s, n, state), b = std::mbrtowc(&y, s, n, &theirs);
        bool same = a == b && ((a > 4) || x == y);
        if (b == static_cast<u64>(-2) || (static_cast<u8>(s[0]) >= 0xF8 && b != static_cast<u64>(-1)) || (b <= 4 && y > 0x10FFFF)) continue;
        CHECK(same || (b <= 4 && (y > 0x10FFFF || (y >= 0xD800 && y < 0xE000))), "mbrtowc of %s (%lu): %ld %x, glibc %ld %x", shown(std::string(s, 8)).c_str(), n, a, x, b, static_cast<u32>(y));
    }
    for (i32 c = 0; c < 0x110000; ++c) {
        char a[8] = {}, b[8] = {};
        alignas(8) char state[128] = {};
        mbstate_t theirs{};
        u64 x = mac<u64(char*, i32, void*)>("_wcrtomb")(a, c, state), y = std::wcrtomb(b, c, &theirs);
        CHECK(x == y && std::memcmp(a, b, 8) == 0, "wcrtomb of %x", static_cast<u32>(c));
    }
    CHECK(mac<char*(i32, const char*)>("_setlocale")(0, "xx_YY.KOI8-R") == nullptr, "an unknown locale was taken");
    mac<char*(i32, const char*)>("_setlocale")(0, "C");
    setlocale(LC_ALL, "C");
    for (i32 c = 0; c < 128; ++c) {
        static const char* const names[] = { "alnum", "alpha", "blank", "cntrl", "digit", "graph", "lower", "print", "punct", "space", "upper", "xdigit" };
        for (const char* n : names) {
            std::string f = std::string("_is") + n;
            CHECK((mac<i32(i32)>(f.c_str())(c) != 0) == (iswctype(c, wctype(n)) != 0), "%s of %d", f.c_str(), c);
        }
        CHECK(mac<i32(i32)>("_toupper")(c) == std::toupper(c) && mac<i32(i32)>("_tolower")(c) == std::tolower(c), "case of %d", c);
    }
}

struct MacTm {
    i32 sec, min, hour, mday, mon, year, wday, yday, isdst;
    i64 gmtoff;
    const char* zone;
};

void time_tests() {
    setenv("TZ", "UTC", 1);
    tzset();
    auto* split = mac<MacTm*(const i64*, MacTm*)>("_gmtime_r");
    auto* join = mac<i64(MacTm*)>("_timegm");
    auto* print = mac<u64(char*, u64, const char*, const MacTm*)>("_strftime");
    for (u32 i = 0; i < 300000; ++i) {
        i64 t = static_cast<i64>(g_random()) >> (24 + below(38));
        MacTm a;
        tm b;
        gmtime_r(&t, &b);
        CHECK(split(&t, &a) && std::memcmp(&a, &b, 36) == 0, "gmtime of %ld", t);
        CHECK(join(&a) == t, "timegm of %ld", t);
        if (i % 4 == 0) {
            char x[600], y[600];
            static const char* const format = "%a|%A|%b|%B|%c|%C|%d|%D|%e|%F|%g|%G|%H|%I|%j|%k|%l|%m|%M|%n|%p|%r|%R|%s|%S|%t|%T|%u|%U|%V|%w|%W|%x|%X|%y|%Y|%z|%%";
            u64 n = print(x, sizeof(x), format, &a), m = strftime(y, sizeof(y), format, &b);
            if (b.tm_year + 1900 >= 1000 && b.tm_year + 1900 <= 9999) CHECK(n == m && std::strcmp(x, y) == 0, "strftime of %ld:\n  %s\n  %s", t, x, y);
        }
        MacTm wild{ static_cast<i32>(below(400)) - 200, static_cast<i32>(below(400)) - 200, static_cast<i32>(below(100)) - 50, static_cast<i32>(below(100)) - 50, static_cast<i32>(below(50)) - 25, static_cast<i32>(below(400)) - 100, 0, 0, 0, 0, nullptr };
        tm other{};
        std::memcpy(&other, &wild, 36);
        i64 x = join(&wild), y = timegm(&other);
        CHECK(x == y && std::memcmp(&wild, &other, 36) == 0, "timegm made %ld, glibc %ld", x, y);
    }
    MacTm a{};
    CHECK(mac<char*(const char*, const char*, MacTm*)>("_strptime")("Tue 23 Dec 2025 11:52:07 PM", "%a %d %b %Y %I:%M:%S %p", &a) && a.wday == 2 && a.mday == 23 && a.mon == 11 && a.year == 125 && a.hour == 23 && a.min == 52 && a.sec == 7, "strptime");
}

struct Pack {
    i32 key, order;
};

void sort_tests() {
    auto* sorts = mac<void(void*, u64, u64, i32 (*)(const void*, const void*))>("_qsort");
    auto* merge = mac<i32(void*, u64, u64, i32 (*)(const void*, const void*))>("_mergesort");
    auto* heap = mac<i32(void*, u64, u64, i32 (*)(const void*, const void*))>("_heapsort");
    auto by_key = [](const void* a, const void* b) { return static_cast<const Pack*>(a)->key - static_cast<const Pack*>(b)->key; };
    for (u32 i = 0; i < 6000; ++i) {
        std::vector<Pack> v(below(below(20) ? 60 : 5000));
        u32 shape = below(5);
        for (u32 k = 0; k < v.size(); ++k) v[k] = { static_cast<i32>(shape == 0 ? k : shape == 1 ? v.size() - k : shape == 2 ? below(3) : shape == 3 ? k % 17 : below(100000)), static_cast<i32>(k) };
        std::vector<Pack> stable = v, a = v, b = v, c = v;
        std::stable_sort(stable.begin(), stable.end(), [](Pack x, Pack y) { return x.key < y.key; });
        sorts(a.data(), a.size(), 8, by_key);
        merge(b.data(), b.size(), 8, by_key);
        heap(c.data(), c.size(), 8, by_key);
        bool ok = true, same = true;
        for (u32 k = 0; k < v.size(); ++k) {
            ok &= a[k].key == stable[k].key && c[k].key == stable[k].key;
            same &= b[k].key == stable[k].key && b[k].order == stable[k].order;
        }
        CHECK(ok, "qsort or heapsort left %zu items out of order", v.size());
        CHECK(same, "mergesort of %zu items is not stable", v.size());
        auto orders = [](std::vector<Pack> x) {
            u64 sum = 0;
            for (Pack p : x) sum += static_cast<u64>(p.order) * 2654435761u % 1000003;
            return sum;
        };
        CHECK(orders(a) == orders(v) && orders(c) == orders(v), "a sort lost an item");
    }
    mac<void(u32)>("_srandom")(42);
    srandom(42);
    for (u32 i = 0; i < 1000; ++i) CHECK(mac<i64()>("_random")() == random(), "random number %u", i);
}

void option_tests() {
    static const char* const pool[] = { "-a", "-b", "-bvalue", "-ab", "-c", "--", "-", "file", "other", "--alpha", "--beta=3", "--beta", "--al", "--be", "--flag", "--nothing", "--alpha=1", "-z", "-ca", "-dx", "-d" };
    static i32 flag;
    static const option longs[] = { { "alpha", 0, nullptr, 'a' }, { "beta", 1, nullptr, 'b' }, { "flag", 0, &flag, 9 }, { "gamma", 2, nullptr, 'g' }, { nullptr, 0, nullptr, 0 } };
    auto* ours = mac<i32(i32, char* const*, const char*, const option*, i32*)>("_getopt_long");
    i32 *place = mac<i32>("_optind"), *quiet = mac<i32>("_opterr");
    char** value = mac<char*>("_optarg");
    *quiet = 0;
    opterr = 0;
    for (u32 round = 0; round < 60000; ++round) {
        std::vector<char*> a = { const_cast<char*>("prog") };
        for (u32 i = below(7); i > 0; --i) a.push_back(const_cast<char*>(pool[below(sizeof(pool) / sizeof(pool[0]))]));
        a.push_back(nullptr);
        std::vector<char*> b = a;
        i32 count = static_cast<i32>(a.size()) - 1;
        static const char* const rules[] = { "ab:cd::", "+ab:cd::", ":ab:cd::", "-ab:cd::" };
        const char* rule = rules[below(4)];
        std::string line;
        for (i32 i = 1; i < count; ++i) line += std::string(" ") + a[i];
        *place = 1;
        *mac<i32>("_optreset") = 1;
        optind = 0;
        for (u32 step = 0; step < 20; ++step) {
            i32 ia = -1, ib = -1;
            i32 x = ours(count, a.data(), rule, longs, &ia), y = getopt_long(count, b.data(), rule, longs, &ib);
            bool same = x == y && (x == -1 || x == '?' || x == ':' || (ia == ib && (*value == optarg || (*value && optarg && std::strcmp(*value, optarg) == 0))));
            CHECK(same, "getopt_long%s with %s: %d (%s) at %d, glibc %d (%s) at %d", line.c_str(), rule, x, *value ? *value : "-", *place, y, optarg ? optarg : "-", optind);
            if (!same) return;
            if (x == -1) break;
        }
        bool same = *place == optind;
        for (i32 i = 1; i < count; ++i) same &= a[i] == b[i];
        CHECK(same, "getopt_long%s with %s left the words in another order (%d, glibc %d)", line.c_str(), rule, *place, optind);
        if (!same) return;
    }
}

void heap_tests() {
    auto* take = mac<void*(u64)>("_malloc");
    auto* give = mac<void(void*)>("_free");
    auto* again = mac<void*(void*, u64)>("_realloc");
    auto* lined = mac<i32(void**, u64, u64)>("_posix_memalign");
    auto* room = mac<u64(const void*)>("_malloc_size");
    auto run = [&](u64 seed) {
        std::mt19937_64 random(seed);
        struct Held {
            u8* at;
            u64 bytes;
            u8 mark;
        };
        std::vector<Held> held;
        auto intact = [&](const Held& h, u64 n) {
            for (u64 i = 0; i < n; i += i < 64 ? 1 : 61)
                if (h.at[i] != static_cast<u8>(h.mark + i)) return false;
            return true;
        };
        auto fill = [&](Held& h) {
            for (u64 i = 0; i < h.bytes; ++i) h.at[i] = static_cast<u8>(h.mark + i);
        };
        for (u32 i = 0; i < 60000; ++i) {
            u64 n = random() % (random() % 50 == 0 ? 400000 : random() % 4 == 0 ? 5000 : 200);
            u32 what = random() % 10;
            if (held.size() < 20 || (what < 4 && held.size() < 800)) {
                Held h{ nullptr, n, static_cast<u8>(random()) };
                u64 align = 16;
                if (what == 0) lined(reinterpret_cast<void**>(&h.at), align = 16ull << random() % 9, n);
                else h.at = static_cast<u8*>(take(n));
                if (!h.at || reinterpret_cast<u64>(h.at) % align || room(h.at) < n) {
                    fail("malloc(%lu) gave %p", n, static_cast<void*>(h.at));
                    return;
                }
                fill(h);
                held.push_back(h);
            } else {
                u64 k = random() % held.size();
                if (!intact(held[k], held[k].bytes)) {
                    fail("a block of memory was changed by another");
                    return;
                }
                if (what < 7) {
                    give(held[k].at);
                    held[k] = held.back();
                    held.pop_back();
                } else {
                    u64 kept = std::min(n, held[k].bytes);
                    held[k].at = static_cast<u8*>(again(held[k].at, n ? n : 1));
                    if (!intact(held[k], kept)) {
                        fail("realloc lost the contents");
                        return;
                    }
                    held[k].bytes = n;
                    fill(held[k]);
                }
            }
        }
        for (Held& h : held) give(h.at);
    };
    run(1);
    run(2);
    ++g_checks;
}

void stream_tests(const std::string& folder) {
    std::string pa = folder + "/ours", pb = folder + "/theirs";
    auto* open = mac<void*(const char*, const char*)>("_fopen");
    auto* close = mac<i32(void*)>("_fclose");
    auto* put = mac<u64(const void*, u64, u64, void*)>("_fwrite");
    auto* get = mac<u64(void*, u64, u64, void*)>("_fread");
    auto* seek = mac<i32(void*, i64, i32)>("_fseek");
    auto* tell = mac<i64(void*)>("_ftell");
    auto* one = mac<i32(void*)>("_fgetc");
    auto* back = mac<i32(i32, void*)>("_ungetc");
    auto* line = mac<char*(char*, i32, void*)>("_fgets");
    auto* flush = mac<i32(void*)>("_fflush");
    auto* ended = mac<i32(void*)>("_feof");
    auto* buffer = mac<i32(void*, char*, i32, u64)>("_setvbuf");
    auto* text = mac<i32(void*, const char*, ...)>("_fprintf");
    static const char* const modes[] = { "w+", "w+", "w+", "a+", "r+" };
    for (u32 round = 0; round < 4000; ++round) {
        std::remove(pa.c_str());
        std::remove(pb.c_str());
        const char* mode = modes[below(5)];
        std::string start = any_text(300, "abc\ndef\n");
        for (const std::string& p : { pa, pb }) {
            FILE* f = std::fopen(p.c_str(), "w");
            std::fwrite(start.data(), 1, start.size(), f);
            std::fclose(f);
        }
        void* a = open(pa.c_str(), mode);
        FILE* b = std::fopen(pb.c_str(), mode);
        CHECK(a && b, "fopen %s", mode);
        if (!a || !b) return;
        if (mode[0] == 'a') std::fseek(b, 0, SEEK_END);
        if (below(3) == 0) {
            i32 kind = static_cast<i32>(below(3));
            u64 size = below(3) ? 1 + below(40) : 8192;
            buffer(a, nullptr, kind, size);
            std::setvbuf(b, nullptr, kind, size);
        }
        std::string story = mode;
        bool reading = false, writing = false;
        for (u32 step = 0; step < 30; ++step) {
            u32 what = below(9);
            bool in = what < 4, out = what >= 4 && what < 6;
            if ((in && writing) || (out && reading)) {
                seek(a, 0, SEEK_CUR);
                std::fseek(b, 0, SEEK_CUR);
                reading = writing = false;
            }
            reading |= in;
            writing |= out;
            u64 n = below(below(10) ? 30 : 9000);
            char x[9000] = {}, y[9000] = {};
            story += " " + std::to_string(what) + ":" + std::to_string(n);
            switch (what) {
                case 0: CHECK(get(x, 1, n, a) == std::fread(y, 1, n, b) && std::memcmp(x, y, sizeof(x)) == 0, "fread after %s", story.c_str()); break;
                case 1: {
                    i32 p = one(a), q = std::fgetc(b);
                    CHECK(p == q, "fgetc after %s: %d %d", story.c_str(), p, q);
                    if (p != EOF && below(2)) {
                        i32 c = below(2) ? p : 'Q';
                        back(c, a);
                        std::ungetc(c, b);
                        CHECK(one(a) == std::fgetc(b), "ungetc after %s", story.c_str());
                        i64 at = tell(a);
                        seek(a, at, SEEK_SET);
                        std::fseek(b, at, SEEK_SET);
                    }
                    break;
                }
                case 2: {
                    char *p = line(x, static_cast<i32>(n % 100 + 2), a), *q = std::fgets(y, static_cast<i32>(n % 100 + 2), b);
                    CHECK(!p == !q && std::strcmp(x, y) == 0, "fgets after %s", story.c_str());
                    break;
                }
                case 3: CHECK(!ended(a) == !std::feof(b), "feof after %s", story.c_str()); break;
                case 4: {
                    std::string s = any_text(static_cast<u32>(n), "xyz\n");
                    CHECK(put(s.data(), 1, s.size(), a) == std::fwrite(s.data(), 1, s.size(), b), "fwrite after %s", story.c_str());
                    break;
                }
                case 5: CHECK(text(a, "%5d|%s\n", static_cast<i32>(n), "text") == std::fprintf(b, "%5d|%s\n", static_cast<i32>(n), "text"), "fprintf after %s", story.c_str()); break;
                case 6: {
                    i32 whence = static_cast<i32>(below(3));
                    i64 by = whence == 0 ? static_cast<i64>(below(400)) : static_cast<i64>(below(60)) - 30;
                    story += "(" + std::to_string(by) + "," + std::to_string(whence) + ")";
                    i32 p = seek(a, by, whence), q = std::fseek(b, by, whence);
                    CHECK(p == q, "fseek after %s: %d, glibc %d", story.c_str(), p, q);
                    if (p) story += "!";
                    reading = writing = false;
                    break;
                }
                case 7: {
                    i64 p = tell(a), q = std::ftell(b);
                    CHECK(p == q, "ftell after %s: %ld, glibc %ld", story.c_str(), p, q);
                    break;
                }
                default:
                    if (!reading) {
                        flush(a);
                        std::fflush(b);
                    }
                    break;
            }
        }
        close(a);
        std::fclose(b);
        std::string contents[2];
        for (u32 k = 0; k < 2; ++k) {
            FILE* f = std::fopen((k ? pb : pa).c_str(), "r");
            char t[4096];
            for (u64 n; (n = std::fread(t, 1, sizeof(t), f)) > 0;) contents[k].append(t, n);
            std::fclose(f);
        }
        CHECK(contents[0] == contents[1], "the files differ after %s", story.c_str());
        if (g_failures > 10) return;
    }
}

double far_apart(double a, double b) {
    if ((a != a && b != b) || a == b) return 0;
    if (a != a || b != b || std::isinf(a) || std::isinf(b)) return 1e30;
    i32 e;
    std::frexp(b, &e);
    return std::fabs(a - b) / std::ldexp(1, std::max(e - 53, -1074));
}

double pick(double low, double high) {
    u32 k = below(4);
    if (k == 0) {
        u64 b = g_random();
        double v;
        std::memcpy(&v, &b, 8);
        if (v >= low && v <= high) return v;
    }
    if (k == 1) return static_cast<double>(static_cast<i64>(below(400)) - 200);
    double l = std::max(low, -1e3), h = std::min(high, 1e3);
    return l + (h - l) * (static_cast<double>(g_random() >> 11) / 9007199254740992.0);
}

void maths_tests() {
    const double I = INFINITY;
    struct One {
        const char* name;
        double (*theirs)(double);
        double low, high, limit;
    };
    static const One ones[] = {
        { "_sin", sin, -I, I, 1 }, { "_cos", cos, -I, I, 1 }, { "_tan", tan, -I, I, 1 }, { "_asin", asin, -1.5, 1.5, 1 }, { "_acos", acos, -1.5, 1.5, 1 }, { "_atan", atan, -I, I, 1 },
        { "_sinh", sinh, -I, I, 2 }, { "_cosh", cosh, -I, I, 2 }, { "_tanh", tanh, -I, I, 2 }, { "_asinh", asinh, -I, I, 2 }, { "_acosh", acosh, 0, I, 2 }, { "_atanh", atanh, -1.1, 1.1, 2 },
        { "_exp", exp, -I, I, 1 }, { "_expm1", expm1, -I, I, 1 }, { "_exp2", exp2, -I, I, 1 }, { "_log", log, -1, I, 1 }, { "_log1p", log1p, -2, I, 1 }, { "_log2", log2, -1, I, 1 }, { "_log10", log10, -1, I, 2 },
        { "_cbrt", cbrt, -I, I, 4 }, { "_floor", floor, -I, I, 0 }, { "_ceil", ceil, -I, I, 0 }, { "_trunc", trunc, -I, I, 0 }, { "_round", round, -I, I, 0 }, { "_rint", rint, -I, I, 0 }, { "_sqrt", sqrt, -1, I, 0 },
        { "_lgamma", lgamma, 0, I, 4 }, { "_tgamma", tgamma, -170, 171, 10 }, { "_erf", erf, -I, I, 2 }, { "_erfc", erfc, -I, I, 6 }, { "_logb", logb, -I, I, 0 },
    };
    for (const One& o : ones) {
        auto* ours = mac<double(double)>(o.name);
        for (u32 i = 0; i < 100000; ++i) {
            double x = pick(o.low, o.high);
            if (!(x >= o.low && x <= o.high)) continue;
            double a = ours(x), b = o.theirs(x);
            CHECK(far_apart(a, b) <= o.limit, "%s(%a): %a, glibc %a", o.name + 1, x, a, b);
        }
    }
    struct Two {
        const char* name;
        double (*theirs)(double, double);
        double limit;
    };
    static const Two twos[] = { { "_pow", pow, 1 }, { "_atan2", atan2, 1 }, { "_hypot", hypot, 1 }, { "_fmod", fmod, 0 }, { "_remainder", remainder, 0 }, { "_fdim", fdim, 0 }, { "_fmax", fmax, 0 }, { "_fmin", fmin, 0 }, { "_nextafter", nextafter, 0 } };
    for (const Two& o : twos) {
        auto* ours = mac<double(double, double)>(o.name);
        for (u32 i = 0; i < 200000; ++i) {
            double x = pick(-I, I), y = pick(-I, I), a = ours(x, y), b = o.theirs(x, y);
            CHECK(far_apart(a, b) <= o.limit, "%s(%a, %a): %a, glibc %a", o.name + 1, x, y, a, b);
        }
    }
    auto* fused = mac<double(double, double, double)>("_fma");
    auto* fused_float = mac<float(float, float, float)>("_fmaf");
    for (u32 i = 0; i < 1000000; ++i) {
        double v[3];
        for (double& x : v) {
            u64 b = g_random();
            if (below(2)) b = (b & 0x800FFFFFFFFFFFFFull) | (963 + below(120)) << 52;
            if (below(4) == 0) b &= ~((1ull << below(50)) - 1);
            std::memcpy(&x, &b, 8);
        }
        if (below(4) == 0) v[2] = -v[0] * v[1] * (1 + static_cast<double>(below(3)) * 0x1p-52);
        CHECK(far_apart(fused(v[0], v[1], v[2]), std::fma(v[0], v[1], v[2])) == 0, "fma(%a, %a, %a)", v[0], v[1], v[2]);
        float f[3] = { static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]) };
        CHECK(far_apart(fused_float(f[0], f[1], f[2]), std::fma(f[0], f[1], f[2])) == 0, "fmaf(%a, %a, %a)", f[0], f[1], f[2]);
    }
}

struct MacRegex {
    i32 magic;
    u64 groups;
    const char* end;
    void* compiled;
};
struct MacMatch {
    i64 start, end;
};

struct Subject {
    const std::string& s;
    bool any_case, lines, not_start, not_end;
};

struct Pattern {
    enum Kind { Letter, Any, Set, NotSet, Start, End, Row, Either, Repeat, Group } kind = Row;
    std::string letters;
    std::vector<Pattern> part;
    u32 low = 0, high = 0;

    bool takes(const Subject& t, char c) const {
        if (kind == Any) return c != '\n' || !t.lines;
        if (kind == NotSet && c == '\n' && t.lines) return false;
        bool in = letters.find(c) != std::string::npos || (t.any_case && (letters.find(static_cast<char>(std::tolower(c))) != std::string::npos || letters.find(static_cast<char>(std::toupper(c))) != std::string::npos));
        return in != (kind == NotSet);
    }
    u32 ends(const Subject& t, u32 from) const {
        u32 n = static_cast<u32>(t.s.size()), out = 0;
        switch (kind) {
            case Letter:
            case Any:
            case Set:
            case NotSet:
                for (u32 i = 0; i < n; ++i)
                    if ((from >> i & 1) && takes(t, t.s[i])) out |= 2u << i;
                return out;
            case Start:
                for (u32 i = 0; i <= n; ++i)
                    if ((from >> i & 1) && ((i == 0 && !t.not_start) || (i && t.lines && t.s[i - 1] == '\n'))) out |= 1u << i;
                return out;
            case End:
                for (u32 i = 0; i <= n; ++i)
                    if ((from >> i & 1) && ((i == n && !t.not_end) || (i < n && t.lines && t.s[i] == '\n'))) out |= 1u << i;
                return out;
            case Either:
                for (const Pattern& p : part) out |= p.ends(t, from);
                return out;
            case Repeat: {
                for (u32 i = 0; i < low; ++i) from = part[0].ends(t, from);
                out = from;
                for (u32 i = low; i < high; ++i) {
                    from = part[0].ends(t, from);
                    if ((out | from) == out) break;
                    out |= from;
                }
                return out;
            }
            default:
                for (const Pattern& p : part) from = p.ends(t, from);
                return from;
        }
    }
    std::string text(bool extended) const {
        std::string r;
        auto mark = [&](const char* c) { return extended ? std::string(c) : std::string("\\") + c; };
        switch (kind) {
            case Letter: return letters == "." ? "\\." : letters;
            case Any: return ".";
            case Set: return letters == "ab" && low ? "[a-b]" : "[" + letters + "]";
            case NotSet: return "[^" + letters + "]";
            case Start: return "^";
            case End: return "$";
            case Either: return part[0].text(extended) + "|" + part[1].text(extended);
            case Group: return mark("(") + part[0].text(extended) + mark(")");
            case Repeat:
                r = part[0].text(extended);
                if (low == 0 && high == 99) return r + "*";
                if (low == 1 && high == 99 && extended) return r + "+";
                if (low == 0 && high == 1 && extended) return r + "?";
                return r + mark("{") + std::to_string(low) + (high == low ? "" : high == 99 ? "," : "," + std::to_string(high)) + mark("}");
            default:
                for (const Pattern& p : part) r += p.text(extended);
                return r;
        }
    }
};

Pattern any_pattern(u32 depth, bool extended) {
    Pattern row;
    for (u32 i = below(depth == 2 ? 5 : 4) + (depth == 2); i > 0; --i) {
        Pattern p;
        u32 what = below(depth ? 14 : 10);
        if (what < 5) {
            p.kind = Pattern::Letter;
            p.letters = std::string(1, "aabc."[what]);
        } else if (what == 5) {
            p.kind = Pattern::Any;
        } else if (what < 8) {
            p.kind = below(2) ? Pattern::Set : Pattern::NotSet;
            p.letters = below(2) ? "ab" : "b.";
            p.low = p.kind == Pattern::Set && below(2);
        } else if (what < 10) {
            if (!extended) continue;
            p.kind = what == 8 ? Pattern::Start : Pattern::End;
        } else {
            p.kind = Pattern::Group;
            p.part.push_back(any_pattern(depth - 1, extended));
            if (extended && below(3) == 0) {
                Pattern either;
                either.kind = Pattern::Either;
                either.part = { p.part[0], any_pattern(depth - 1, extended) };
                p.part[0] = either;
            }
        }
        if (p.kind != Pattern::Start && p.kind != Pattern::End && below(2)) {
            static const u32 counts[][2] = { { 0, 99 }, { 0, 99 }, { 1, 99 }, { 0, 1 }, { 2, 2 }, { 1, 3 }, { 2, 99 }, { 0, 2 }, { 0, 0 } };
            Pattern r;
            r.kind = Pattern::Repeat;
            const u32* c = counts[below(9)];
            r.low = c[0];
            r.high = c[1];
            r.part = { p };
            p = r;
        }
        row.part.push_back(p);
    }
    return row;
}

void regex_tests() {
    auto* compile = mac<i32(MacRegex*, const char*, i32)>("_regcomp");
    auto* run = mac<i32(const MacRegex*, const char*, u64, MacMatch*, i32)>("_regexec");
    auto* drop = mac<void(MacRegex*)>("_regfree");
    u32 used = 0;
    for (u32 round = 0; round < 150000; ++round) {
        bool extended = below(4) != 0;
        i32 flags = (extended ? 1 : 0) | (below(4) == 0 ? 2 : 0) | (below(4) == 0 ? 8 : 0);
        Pattern pattern = any_pattern(2, extended);
        std::string text = pattern.text(extended);
        MacRegex a;
        i32 x = compile(&a, text.c_str(), flags);
        CHECK(x == 0, "regcomp(\"%s\", %d): %d", text.c_str(), flags, x);
        if (x) continue;
        ++used;
        for (u32 i = 0; i < 6; ++i) {
            std::string s = any_text(12, "aabbc.\nA");
            MacMatch m[10];
            i32 when = static_cast<i32>(below(4)), low = -1, high = -1;
            Subject subject{ s, (flags & 2) != 0, (flags & 8) != 0, (when & 1) != 0, (when & 2) != 0 };
            for (u32 k = 0; k <= s.size() && low < 0; ++k) {
                u32 ends = pattern.ends(subject, 1u << k);
                if (!ends) continue;
                low = static_cast<i32>(k);
                high = 31 - __builtin_clz(ends);
            }
            i32 p = run(&a, s.c_str(), 10, m, when);
            CHECK((p == 0) == (low >= 0) && (p || (m[0].start == low && m[0].end == high)), "regexec(\"%s\", \"%s\", %d) with %d: %d at %ld-%ld, expected %d-%d", text.c_str(), shown(s).c_str(), when, flags, p,
                  p ? -1 : m[0].start, p ? -1 : m[0].end, low, high);
        }
        drop(&a);
    }
    CHECK(used == 150000, "only %u patterns were used", used);
    struct Case {
        const char* pattern;
        i32 flags;
        const char* text;
        const char* want;
    };
    static const Case cases[] = {
        { "(a|ab)(c|bcd)(d*)", 1, "abcd", "0-4 0-2 2-3 3-4" }, { "([a-z]+)=([0-9]*)", 1, "  key=42;", "2-8 2-5 6-8" }, { "\\(a*\\)b\\1", 0, "aabaa", "0-5 0-2" }, { "(a)|(b)", 1, "b", "0-1 -1--1 0-1" },
        { "^(.*)\\.(gz|xz)$", 1, "file.tar.gz", "0-11 0-8 9-11" }, { "x*", 0, "aaa", "0-0" }, { "\\<b[a-z]*\\>", 0, "abc bcd", "4-7" }, { "[[:<:]]b", 1, "ab b", "3-4" }, { "a{2}{2}", 1, "aaaaa", "0-4" },
        { "[]a]+", 1, "x]a]", "1-4" }, { "[^]a]", 1, "]ab", "2-3" }, { "a.c", 16, "abca.c", "3-6" }, { "(a*)*", 1, "aab", "0-2 0-2" }, { "\\w+", 0x101, " ab_1 ", "1-5" }, { "é", 1, "caf\xc3\xa9", "3-5" },
        { "a\\|b", 0x100, "xb", "1-2" }, { "[a", 1, "", "error 7" }, { "(a", 1, "", "error 8" }, { "a)", 1, "", "error 8" }, { "*a", 1, "", "error 13" }, { "a{3,1}", 1, "", "error 10" }, { "a\\", 1, "", "error 5" },
        { "[[:none:]]", 1, "", "error 4" }, { "[b-a]", 1, "", "error 11" }, { "\\(a\\)\\2", 0, "", "error 6" }, { "a{256}", 1, "", "error 10" },
    };
    for (const Case& c : cases) {
        MacRegex r;
        MacMatch m[4];
        std::string got;
        i32 e = compile(&r, c.pattern, c.flags);
        if (e) {
            got = "error " + std::to_string(e);
        } else if (run(&r, c.text, 4, m, 0) == 0) {
            for (u64 i = 0; i <= r.groups && i < 4; ++i) got += (i ? " " : "") + std::to_string(m[i].start) + "-" + std::to_string(m[i].end);
        }
        if (!e) drop(&r);
        CHECK(got == c.want, "the pattern %s on \"%s\" gave %s, not %s", c.pattern, c.text, got.c_str(), c.want);
    }
    MacRegex slow;
    CHECK(compile(&slow, "(a*)*(a*)*(a|aa)+$", 1) == 0, "a hard pattern");
    std::string many(3000, 'a');
    MacMatch m[1];
    CHECK(run(&slow, (many + "b").c_str(), 1, m, 0) == 1 && run(&slow, many.c_str(), 1, m, 0) == 0 && m[0].end == 3000, "a hard text");
    drop(&slow);
}

std::string folder_of_tests;

void odd_tests() {
    auto* set = mac<i32(const char*, const char*, i32)>("_setenv");
    auto* get = mac<char*(const char*)>("_getenv");
    auto* drop = mac<i32(const char*)>("_unsetenv");
    for (u32 i = 0; i < 200; ++i) set(("MACH_" + std::to_string(i)).c_str(), std::to_string(i * 3).c_str(), 1);
    for (u32 i = 0; i < 200; i += 2) drop(("MACH_" + std::to_string(i)).c_str());
    for (u32 i = 0; i < 200; ++i) {
        const char* v = get(("MACH_" + std::to_string(i)).c_str());
        CHECK(i % 2 ? v && v == std::to_string(i * 3) : !v, "the variable MACH_%u", i);
    }
    CHECK(set("MACH_1", "x", 0) == 0 && std::strcmp(get("MACH_1"), "3") == 0, "setenv replaced a value it was told to keep");
    static const char* const paths[][3] = { { "/usr/lib", "lib", "/usr" }, { "/usr/", "usr", "/" }, { "usr", "usr", "." }, { "/", "/", "/" }, { ".", ".", "." }, { "a//b//", "b", "a" }, { "", ".", "." } };
    for (auto& p : paths) {
        std::string a = p[0], b = p[0];
        CHECK(std::strcmp(mac<char*(char*)>("_basename")(a.data()), p[1]) == 0, "basename of %s", p[0]);
        CHECK(std::strcmp(mac<char*(char*)>("_dirname")(b.data()), p[2]) == 0, "dirname of %s", p[0]);
    }
    void* root = nullptr;
    auto compare = [](const void* a, const void* b) { return static_cast<i32>(reinterpret_cast<i64>(a) - reinterpret_cast<i64>(b)); };
    std::vector<bool> in(500);
    for (u32 i = 0; i < 20000; ++i) {
        u64 k = below(500);
        const void* key = reinterpret_cast<const void*>(k);
        if (below(2)) {
            mac<void*(const void*, void**, i32 (*)(const void*, const void*))>("_tsearch")(key, &root, compare);
            in[k] = true;
        } else {
            void* r = mac<void*(const void*, void**, i32 (*)(const void*, const void*))>("_tdelete")(key, &root, compare);
            CHECK(!r == !in[k] || !root, "tdelete of %lu", k);
            in[k] = false;
        }
        k = below(500);
        CHECK(!mac<void*(const void*, void* const*, i32 (*)(const void*, const void*))>("_tfind")(reinterpret_cast<const void*>(k), &root, compare) == !in[k], "tfind of %lu", k);
    }
    static volatile i32 arrived;
    static const i32 numbers[][2] = { { 1, SIGHUP }, { 2, SIGINT }, { 3, SIGQUIT }, { 4, SIGILL }, { 5, SIGTRAP }, { 6, SIGABRT }, { 7, SIGSTKFLT }, { 8, SIGFPE }, { 10, SIGBUS }, { 11, SIGSEGV }, { 12, SIGSYS }, { 13, SIGPIPE }, { 14, SIGALRM }, { 15, SIGTERM }, { 16, SIGURG }, { 18, SIGTSTP },
                                      { 19, SIGCONT }, { 20, SIGCHLD }, { 21, SIGTTIN }, { 22, SIGTTOU }, { 23, SIGIO }, { 24, SIGXCPU }, { 25, SIGXFSZ }, { 26, SIGVTALRM }, { 27, SIGPROF }, { 28, SIGWINCH }, { 29, SIGPWR }, { 30, SIGUSR1 }, { 31, SIGUSR2 } };
    for (auto& n : numbers) {
        void (*before)(int) = std::signal(n[1], [](int s) { arrived = s; });
        arrived = 0;
        CHECK(mac<i32(i32)>("_raise")(n[0]) == 0 && arrived == n[1], "raising macOS signal %d raised %d, not %d", n[0], arrived, n[1]);
        std::signal(n[1], before);
    }
    std::string locked = folder_of_tests + "/locked";
    i32 made = creat(locked.c_str(), 0644), file = open(locked.c_str(), O_RDONLY);
    struct {
        i64 start, length;
        i32 pid;
        short type, whence;
    } lock{ 0, 0, 0, 1, 0 };
    auto* control = mac<i32(i32, i32, ...)>("_fcntl");
    CHECK(control(file, 8, &lock) == 0, "a read lock on a file open for reading");
    lock.type = 3;
    CHECK(control(file, 8, &lock) == -1 && *mac<i32*()>("___error")() == EBADF, "a write lock on a file open for reading");
    lock.type = 2;
    CHECK(control(file, 8, &lock) == 0, "a lock given back");
    close(file);
    close(made);
    unlink(locked.c_str());
    struct {
        u32 unit;
        i32 best;
        u64 blocks, free_blocks, usable, files, free_files;
        i32 id[2];
        u32 owner, type, flags, kind;
        char type_name[16], on[1024], from[1024];
        u32 rest[8];
    } space{};
    static_assert(sizeof(space) == 2168);
    struct statfs truth;
    CHECK(mac<i32(const char*, void*)>("_statfs$INODE64")("/", &space) == 0 && statfs("/", &truth) == 0 && space.unit == truth.f_bsize && space.blocks == truth.f_blocks && space.files == truth.f_files, "statfs of /: %u bytes, %lu blocks", space.unit, space.blocks);
    char mode[16];
    mac<void(u32, char*)>("_strmode")(0104751, mode);
    CHECK(std::strcmp(mode, "-rwsr-x--x ") == 0, "strmode made %s", mode);
}

}

i32 main(i32 argc, char** argv) {
    if (argc < 2) return 2;
    if (!mach_set_up(environ)) {
        std::printf("FAIL: the table of functions names one twice\n");
        return 1;
    }
    struct Part {
        const char* name;
        void (*run)();
    };
    static std::string folder = argv[1];
    folder_of_tests = folder;
    static const Part parts[] = { { "printf", print_tests }, { "numbers", number_tests }, { "scanf", scan_tests }, { "text", text_tests }, { "wide", wide_tests }, { "time", time_tests }, { "sort", sort_tests },
                                  { "options", option_tests }, { "heap", heap_tests }, { "streams", [] { stream_tests(folder); } }, { "maths", maths_tests }, { "regex", regex_tests }, { "other", odd_tests } };
    for (const Part& p : parts) {
        if (argc > 2 && std::strcmp(argv[2], p.name) != 0) continue;
        u64 before = g_checks;
        u32 bad = g_failures;
        p.run();
        std::printf("%s: %lu checks, %u failed\n", p.name, g_checks - before, g_failures - bad);
        std::fflush(stdout);
    }
    if (g_failures) return 1;
    std::printf("machhost library: all %lu checks passed\n", g_checks);
    return 0;
}
