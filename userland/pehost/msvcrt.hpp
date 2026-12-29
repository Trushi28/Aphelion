#pragma once
#include "cxx.hpp"
#include "format.hpp"
#include "pool.hpp"
#include "streams.hpp"

namespace pehost::msvcrt {

constexpr u32 MAX_ONEXIT = 32;
constexpr u32 MAX_SIGNAL = 32;
constexpr u32 EXIT_ABORT = 3;
constexpr u32 EXIT_RUNTIME = 255;

struct LConv {
    const char* decimal_point;
    const char* thousands_sep;
    const char* grouping;
    const char* int_curr_symbol;
    const char* currency_symbol;
    const char* mon_decimal_point;
    const char* mon_thousands_sep;
    const char* mon_grouping;
    const char* positive_sign;
    const char* negative_sign;
    char int_frac_digits, frac_digits, p_cs_precedes, p_sep_by_space, n_cs_precedes, n_sep_by_space, p_sign_posn, n_sign_posn;
    const u16* w_decimal_point;
    const u16* w_thousands_sep;
    const u16* w_int_curr_symbol;
    const u16* w_currency_symbol;
    const u16* w_mon_decimal_point;
    const u16* w_mon_thousands_sep;
    const u16* w_positive_sign;
    const u16* w_negative_sign;
};

inline i32 g_commode = 0;
inline u32 g_locale_page = 0;
inline i32 g_letter_most = 1;
inline i32 g_app_type = 0;
inline char** g_initenv = nullptr;
inline char* g_nothing[1] = { nullptr };
inline char** g_environment = g_nothing;
inline bool g_environment_ready = false;
inline char** g_argv = g_nothing;
inline u32 g_argc = 0;
inline bool g_args_ready = false;
inline void* g_onexit[MAX_ONEXIT];
inline u32 g_onexit_count = 0;
inline void* g_signals[MAX_SIGNAL];
inline u32 g_abort_behavior = 3;
inline void* g_matherr = nullptr;
inline const u16 g_wide_dot[] = { '.', 0 };
inline const u16 g_wide_empty[] = { 0 };
inline LConv g_lconv = {
    ".", "", "", "", "", "", "", "", "", "",
    127, 127, 127, 127, 127, 127, 127, 127,
    g_wide_dot, g_wide_empty, g_wide_empty, g_wide_empty, g_wide_empty, g_wide_empty, g_wide_empty, g_wide_empty,
};

inline void reset() {
    reset_streams();
    seh::reset();
    g_abort_behavior = 3;
    pool::reset();
    g_errno = 0;
    g_fmode = 0;
    g_commode = 0;
    g_app_type = 0;
    g_initenv = nullptr;
    g_argc = 0;
    g_argv = g_nothing;
    g_args_ready = false;
    g_environment = g_nothing;
    g_environment_ready = false;
    g_onexit_count = 0;
    g_matherr = nullptr;
    for (u32 i = 0; i < MAX_ONEXIT; ++i) g_onexit[i] = nullptr;
    for (u32 i = 0; i < MAX_SIGNAL; ++i) g_signals[i] = nullptr;
}

namespace detail {

struct BufferSink {
    char* at;
    u64 capacity;
    u64 used;
    void put(const char* s, u64 n) {
        for (u64 i = 0; i < n && used < capacity; ++i) at[used++] = s[i];
    }
};

inline void run_exit_handlers() {
    while (g_onexit_count) {
        void* fn = g_onexit[--g_onexit_count];
        reinterpret_cast<void(PEHOST_CDECL*)()>(fn)();
    }
}

inline void say(const char* text) { console_write(2, text, length_of(text)); }

}

PEHOST_CDECL inline File* __iob_func() { return g_iob; }

PEHOST_CDECL inline i32* _errno() { return &errno_ref(); }

PEHOST_CDECL inline i32 puts(const char* s) {
    detail::Held h(&g_iob[1]);
    return h.put_many(s, detail::length_of(s)) && h.put_many("\n", 1) ? 0 : EOF_VALUE;
}

PEHOST_CDECL inline i32 putchar(i32 c) { return fputc(c, &g_iob[1]); }

inline i32 print_to(File* fp, const char* f, fmt::VaList ap, fmt::Style style) {
    detail::Held h(fp);
    if (!h) return -1;
    if (h.index == 0) {
        h.refuse();
        return -1;
    }
    detail::StreamSink sink{ h };
    i64 r = fmt::format(sink, f, ap, style);
    if (r < 0) errno_ref() = ERR_INVAL;
    return sink.ok ? static_cast<i32>(r) : -1;
}

PEHOST_CDECL inline i32 vfprintf(File* fp, const char* f, fmt::VaList ap) { return print_to(fp, f, ap, fmt::Style::Legacy); }

PEHOST_CDECL inline i32 vprintf(const char* f, fmt::VaList ap) { return vfprintf(&g_iob[1], f, ap); }

PEHOST_CDECL inline i32 printf(const char* f, ...) {
    fmt::VaList ap;
    PEHOST_VA_START(ap, f);
    i32 r = vprintf(f, ap);
    PEHOST_VA_END(ap);
    return r;
}

PEHOST_CDECL inline i32 fprintf(File* fp, const char* f, ...) {
    fmt::VaList ap;
    PEHOST_VA_START(ap, f);
    i32 r = vfprintf(fp, f, ap);
    PEHOST_VA_END(ap);
    return r;
}

PEHOST_CDECL inline i32 _vsnprintf(char* buffer, uptr count, const char* f, fmt::VaList ap) {
    detail::BufferSink sink{ buffer, count, 0 };
    i64 r = fmt::format(sink, f, ap);
    if (r < 0) {
        errno_ref() = ERR_INVAL;
        return -1;
    }
    if (static_cast<u64>(r) < count) buffer[r] = 0;
    return static_cast<u64>(r) > count ? -1 : static_cast<i32>(r);
}

PEHOST_CDECL inline i32 _vscprintf(const char* f, fmt::VaList ap) {
    detail::BufferSink sink{ nullptr, 0, 0 };
    i64 r = fmt::format(sink, f, ap);
    if (r < 0) errno_ref() = ERR_INVAL;
    return r < 0 ? -1 : static_cast<i32>(r);
}

PEHOST_CDECL inline i32 _snprintf(char* buffer, uptr count, const char* f, ...) {
    fmt::VaList ap;
    PEHOST_VA_START(ap, f);
    i32 r = _vsnprintf(buffer, count, f, ap);
    PEHOST_VA_END(ap);
    return r;
}

PEHOST_CDECL inline i32 vsprintf(char* buffer, const char* f, fmt::VaList ap) {
    detail::BufferSink sink{ buffer, ~0ull >> 1, 0 };
    i64 r = fmt::format(sink, f, ap);
    if (r < 0) {
        errno_ref() = ERR_INVAL;
        return -1;
    }
    buffer[r] = 0;
    return static_cast<i32>(r);
}

PEHOST_CDECL inline i32 sprintf(char* buffer, const char* f, ...) {
    fmt::VaList ap;
    PEHOST_VA_START(ap, f);
    i32 r = vsprintf(buffer, f, ap);
    PEHOST_VA_END(ap);
    return r;
}

PEHOST_CDECL inline void* malloc(uptr bytes) {
    void* p = g_world.heap.alloc(bytes);
    if (!p) errno_ref() = ERR_NOMEM;
    return p;
}

PEHOST_CDECL inline void* calloc(uptr count, uptr size) {
    if (size != 0 && count > ~0ull / size) {
        errno_ref() = ERR_NOMEM;
        return nullptr;
    }
    u64 bytes = count * size;
    u8* p = static_cast<u8*>(g_world.heap.alloc(bytes));
    if (!p) {
        errno_ref() = ERR_NOMEM;
        return nullptr;
    }
    for (u64 i = 0; i < bytes; ++i) p[i] = 0;
    return p;
}

PEHOST_CDECL inline void free(void* p) { g_world.heap.free(p); }

PEHOST_CDECL inline void* realloc(void* p, uptr bytes) {
    if (p && bytes == 0) {
        g_world.heap.free(p);
        return nullptr;
    }
    void* q = g_world.heap.resize(p, bytes);
    if (!q) errno_ref() = ERR_NOMEM;
    return q;
}

PEHOST_CDECL inline void* memcpy(void* to, const void* from, uptr n) {
    u8* d = static_cast<u8*>(to);
    const u8* s = static_cast<const u8*>(from);
    for (u64 i = 0; i < n; ++i) d[i] = s[i];
    return to;
}

PEHOST_CDECL inline void* memmove(void* to, const void* from, uptr n) {
    u8* d = static_cast<u8*>(to);
    const u8* s = static_cast<const u8*>(from);
    if (d < s) {
        for (u64 i = 0; i < n; ++i) d[i] = s[i];
    } else {
        for (u64 i = n; i > 0; --i) d[i - 1] = s[i - 1];
    }
    return to;
}

PEHOST_CDECL inline void* memset(void* to, i32 value, uptr n) {
    u8* d = static_cast<u8*>(to);
    for (u64 i = 0; i < n; ++i) d[i] = static_cast<u8>(value);
    return to;
}

PEHOST_CDECL inline i32 memcmp(const void* a, const void* b, uptr n) {
    const u8* x = static_cast<const u8*>(a);
    const u8* y = static_cast<const u8*>(b);
    for (u64 i = 0; i < n; ++i) {
        if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    }
    return 0;
}

PEHOST_CDECL inline uptr strlen(const char* s) { return detail::length_of(s); }

PEHOST_CDECL inline uptr wcslen(const u16* s) {
    u64 n = 0;
    while (s[n]) ++n;
    return n;
}

PEHOST_CDECL inline uptr wcsnlen(const u16* s, uptr max) {
    if (!s) return 0;
    u64 n = 0;
    while (n < max && s[n]) ++n;
    return n;
}

PEHOST_CDECL inline uptr strcspn(const char* s, const char* reject) {
    u64 n = 0;
    for (; s[n]; ++n)
        for (const char* r = reject; *r; ++r)
            if (s[n] == *r) return n;
    return n;
}

PEHOST_CDECL inline u16* wcscpy(u16* dst, const u16* src) {
    for (u16* at = dst; (*at++ = *src++) != 0;) {}
    return dst;
}

PEHOST_CDECL inline u16* wcscat(u16* dst, const u16* src) {
    wcscpy(dst + wcslen(dst), src);
    return dst;
}

namespace detail {

inline u16 lowered(u16 c) { return c >= 'A' && c <= 'Z' ? static_cast<u16>(c + 32) : c; }

inline i32 compare_wide(const u16* a, const u16* b, u64 most, bool fold) {
    for (u64 i = 0; i < most; ++i) {
        const u16 x = fold ? lowered(a[i]) : a[i], y = fold ? lowered(b[i]) : b[i];
        if (x != y) return x < y ? -1 : 1;
        if (x == 0) return 0;
    }
    return 0;
}

inline u64 span_wide(const u16* s, const u16* set, bool inside) {
    u64 n = 0;
    for (; s[n]; ++n) {
        const u16* at = set;
        while (*at && *at != s[n]) ++at;
        if ((*at != 0) != inside) break;
    }
    return n;
}

}

PEHOST_CDECL inline i32 wcscmp(const u16* a, const u16* b) { return detail::compare_wide(a, b, ~0ull, false); }
PEHOST_CDECL inline i32 wcsncmp(const u16* a, const u16* b, uptr n) { return detail::compare_wide(a, b, n, false); }
PEHOST_CDECL inline i32 _wcsicmp(const u16* a, const u16* b) { return detail::compare_wide(a, b, ~0ull, true); }
PEHOST_CDECL inline i32 _wcsnicmp(const u16* a, const u16* b, uptr n) { return detail::compare_wide(a, b, n, true); }
PEHOST_CDECL inline uptr wcsspn(const u16* s, const u16* set) { return detail::span_wide(s, set, true); }
PEHOST_CDECL inline uptr wcscspn(const u16* s, const u16* set) { return detail::span_wide(s, set, false); }

PEHOST_CDECL inline u16* wcspbrk(const u16* s, const u16* set) {
    const u16* at = s + detail::span_wide(s, set, false);
    return *at ? const_cast<u16*>(at) : nullptr;
}

PEHOST_CDECL inline u16* wcsncpy(u16* dst, const u16* src, uptr n) {
    u64 i = 0;
    for (; i < n && src[i]; ++i) dst[i] = src[i];
    for (; i < n; ++i) dst[i] = 0;
    return dst;
}

PEHOST_CDECL inline u16* wcsncat(u16* dst, const u16* src, uptr n) {
    u16* at = dst + wcslen(dst);
    for (; n && *src; --n) *at++ = *src++;
    *at = 0;
    return dst;
}

PEHOST_CDECL inline i32 wcscpy_s(u16* dst, uptr size, const u16* src) {
    if (!dst || size == 0) {
        errno_ref() = ERR_INVAL;
        return ERR_INVAL;
    }
    if (!src) {
        dst[0] = 0;
        errno_ref() = ERR_INVAL;
        return ERR_INVAL;
    }
    u64 n = 0;
    while (src[n]) ++n;
    if (n >= size) {
        dst[0] = 0;
        errno_ref() = ERR_RANGE;
        return ERR_RANGE;
    }
    for (u64 i = 0; i <= n; ++i) dst[i] = src[i];
    return 0;
}

PEHOST_CDECL inline i32 islower(i32 c) { return c >= 'a' && c <= 'z'; }

PEHOST_CDECL inline i32 isupper(i32 c) { return c >= 'A' && c <= 'Z'; }

PEHOST_CDECL inline i32 isspace(i32 c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

PEHOST_CDECL inline i32 tolower(i32 c) { return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c; }

PEHOST_CDECL inline double copysign(double x, double y) {
    u64 a, b;
    __builtin_memcpy(&a, &x, 8);
    __builtin_memcpy(&b, &y, 8);
    a = (a & ~(1ull << 63)) | (b & (1ull << 63));
    __builtin_memcpy(&x, &a, 8);
    return x;
}

PEHOST_CDECL inline double frexp(double x, i32* exponent) {
    u64 bits;
    __builtin_memcpy(&bits, &x, 8);
    i32 biased = static_cast<i32>((bits >> 52) & 0x7FF);
    *exponent = 0;
    if (biased == 0x7FF || (bits << 1) == 0) return x;
    i32 shift = 0;
    if (biased == 0) {
        x *= 18014398509481984.0;
        __builtin_memcpy(&bits, &x, 8);
        biased = static_cast<i32>((bits >> 52) & 0x7FF);
        shift = 54;
    }
    *exponent = biased - 1022 - shift;
    bits = (bits & ~(0x7FFull << 52)) | (1022ull << 52);
    __builtin_memcpy(&x, &bits, 8);
    return x;
}

PEHOST_CDECL inline char* setlocale(i32 category, const char* locale) {
    static char name[] = "C";
    if (category < 0 || category > 5) return nullptr;
    if (!locale || locale[0] == 0 || (locale[0] == 'C' && locale[1] == 0)) return name;
    return nullptr;
}

PEHOST_CDECL inline u16* _wsetlocale(i32 category, const u16* locale) {
    static u16 name[] = { 'C', 0 };
    if (category < 0 || category > 5) return nullptr;
    if (!locale || locale[0] == 0 || (locale[0] == 'C' && locale[1] == 0)) return name;
    return nullptr;
}

PEHOST_CDECL inline u16* _wcsdup(const u16* s) {
    if (!s) return nullptr;
    u64 n = wcslen(s);
    u16* copy = static_cast<u16*>(malloc((n + 1) * 2));
    if (!copy) return nullptr;
    for (u64 i = 0; i <= n; ++i) copy[i] = s[i];
    return copy;
}

PEHOST_CDECL inline char* _strdup(const char* s) {
    if (!s) return nullptr;
    const u64 n = strlen(s) + 1;
    char* copy = static_cast<char*>(malloc(n));
    for (u64 i = 0; copy && i < n; ++i) copy[i] = s[i];
    return copy;
}

PEHOST_CDECL inline i32 strcmp(const char* a, const char* b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    u8 x = static_cast<u8>(*a), y = static_cast<u8>(*b);
    return x == y ? 0 : (x < y ? -1 : 1);
}

PEHOST_CDECL inline i32 _strnicmp(const char* a, const char* b, uptr n) {
    auto lower = [](char c) { return static_cast<u8>(c >= 'A' && c <= 'Z' ? c + 32 : c); };
    for (u64 i = 0; i < n; ++i) {
        const u8 x = lower(a[i]), y = lower(b[i]);
        if (x != y || x == 0) return x - y;
    }
    return 0;
}
PEHOST_CDECL inline i32 _stricmp(const char* a, const char* b) { return _strnicmp(a, b, ~static_cast<uptr>(0)); }

PEHOST_CDECL inline i32 strncmp(const char* a, const char* b, uptr n) {
    for (u64 i = 0; i < n; ++i) {
        u8 x = static_cast<u8>(a[i]), y = static_cast<u8>(b[i]);
        if (x != y) return x < y ? -1 : 1;
        if (x == 0) return 0;
    }
    return 0;
}

PEHOST_CDECL inline char* strcpy(char* to, const char* from) {
    u64 i = 0;
    do {
        to[i] = from[i];
    } while (from[i++]);
    return to;
}

PEHOST_CDECL inline char* strncpy(char* to, const char* from, uptr n) {
    u64 i = 0;
    for (; i < n && from[i]; ++i) to[i] = from[i];
    for (; i < n; ++i) to[i] = 0;
    return to;
}

PEHOST_CDECL inline char* strcat(char* to, const char* from) {
    strcpy(to + detail::length_of(to), from);
    return to;
}

PEHOST_CDECL inline char* strchr(const char* s, i32 c) {
    char want = static_cast<char>(c);
    for (;; ++s) {
        if (*s == want) return const_cast<char*>(s);
        if (*s == 0) return nullptr;
    }
}

PEHOST_CDECL inline char* strrchr(const char* s, i32 c) {
    char want = static_cast<char>(c);
    const char* found = nullptr;
    for (;; ++s) {
        if (*s == want) found = s;
        if (*s == 0) return const_cast<char*>(found);
    }
}

PEHOST_CDECL inline char* strstr(const char* hay, const char* needle) {
    u64 n = detail::length_of(needle);
    if (n == 0) return const_cast<char*>(hay);
    for (; *hay; ++hay) {
        u64 k = 0;
        while (k < n && hay[k] == needle[k]) ++k;
        if (k == n) return const_cast<char*>(hay);
    }
    return nullptr;
}

PEHOST_CDECL inline char* getenv(const char* name) {
    sync::Host guard;
    const EnvVar* e = win32::env_find(name);
    return e ? const_cast<char*>(e->value()) : nullptr;
}

PEHOST_CDECL inline const char* strerror(i32 code) {
    switch (code) {
        case 0: return "No error";
        case 1: return "Operation not permitted";
        case 2: return "No such file or directory";
        case ERR_BADF: return "Bad file descriptor";
        case ERR_NOMEM: return "Not enough space";
        case ERR_INVAL: return "Invalid argument";
        case ERR_RANGE: return "Result too large";
        default: return "Unknown error";
    }
}

PEHOST_CDECL inline LConv* localeconv() { return &g_lconv; }

PEHOST_CDECL inline void* _onexit(void* fn) {
    if (g_onexit_count == MAX_ONEXIT) return nullptr;
    g_onexit[g_onexit_count++] = fn;
    return fn;
}

PEHOST_CDECL inline i32 atexit(void* fn) { return _onexit(fn) ? 0 : -1; }

inline void* g_thread_exit = nullptr;

PEHOST_CDECL inline void _cexit() {
    void* leaving = g_thread_exit;
    g_thread_exit = nullptr;
    if (leaving) reinterpret_cast<void(PEHOST_CDECL*)(void*, u32, void*)>(leaving)(nullptr, 0, nullptr);
    detail::run_exit_handlers();
    detail::flush_all();
}

PEHOST_CDECL inline void exit(i32 code) {
    _cexit();
    win32::end_process(static_cast<u32>(code));
    for (;;) asm volatile("ud2");
}

PEHOST_CDECL inline void _exit(i32 code) {
    win32::end_process(static_cast<u32>(code));
    for (;;) asm volatile("ud2");
}

PEHOST_CDECL inline void abort() {
    u64 handler = reinterpret_cast<u64>(g_signals[22]);
    if (handler > 1) {
        g_signals[22] = nullptr;
        reinterpret_cast<void(PEHOST_CDECL*)(i32)>(handler)(22);
    }
    if (g_abort_behavior & 1) detail::say("\nThis application has requested the Runtime to terminate it in an unusual way.\nPlease contact the application's support team for more information.\n");
    g_runtime->exit_process(EXIT_ABORT);
    for (;;) asm volatile("ud2");
}

PEHOST_CDECL inline void _assert(const char* text, const char* file, u32 line) {
    char number[12];
    u32 at = sizeof(number) - 1;
    number[at] = 0;
    do number[--at] = static_cast<char>('0' + line % 10);
    while ((line /= 10) && at);
    const char* const parts[] = { "Assertion failed: ", text ? text : "?", ", file ", file ? file : "?", ", line ", number + at, "\n" };
    for (const char* part : parts) detail::say(part);
    abort();
}

PEHOST_CDECL inline void _amsg_exit(i32 code) {
    char text[40];
    const char* head = "\nruntime error R";
    u32 n = 0;
    while (head[n]) {
        text[n] = head[n];
        ++n;
    }
    u32 number = 6000 + static_cast<u32>(code) % 1000;
    for (u32 div = 1000; div; div /= 10) text[n++] = static_cast<char>('0' + number / div % 10);
    text[n++] = '\r';
    text[n++] = '\n';
    text[n] = 0;
    detail::say(text);
    g_runtime->exit_process(EXIT_RUNTIME);
    for (;;) asm volatile("ud2");
}

PEHOST_CDECL inline i32 control_event(u32 event) {
    const i32 sig = event == 0 ? 2 : event == 1 ? 21 : 0;
    void* handler = sig ? g_signals[sig] : nullptr;
    if (!handler) return 0;
    if (reinterpret_cast<u64>(handler) == 1) return 1;
    g_signals[sig] = nullptr;
    reinterpret_cast<void(PEHOST_CDECL*)(i32)>(handler)(sig);
    return 1;
}

PEHOST_CDECL inline void* signal(i32 sig, void* handler) {
    bool valid = sig == 2 || sig == 4 || sig == 8 || sig == 11 || sig == 15 || sig == 21 || sig == 22;
    if (!valid) {
        errno_ref() = ERR_INVAL;
        return reinterpret_cast<void*>(~0ull);
    }
    if (sig == 2 || sig == 21) {
        sync::Host guard;
        void* const ours = reinterpret_cast<void*>(&control_event);
        bool watching = false;
        for (void* h : g_extra.control_handlers) watching = watching || h == ours;
        if (!watching && !win32::SetConsoleCtrlHandler(ours, 1)) {
            errno_ref() = ERR_NOMEM;
            return reinterpret_cast<void*>(~0ull);
        }
    }
    void* old = g_signals[sig];
    g_signals[sig] = handler;
    return old;
}

inline i32 ask_signals(u32 code, seh::Pointers* p) {
    i32 sig = 0;
    i32 detail = 0;
    switch (code) {
        case seh::STATUS_ACCESS_VIOLATION: sig = 11; break;
        case seh::STATUS_ILLEGAL_INSTRUCTION: case seh::STATUS_PRIVILEGED: sig = 4; break;
        case seh::STATUS_FLOAT_INVALID: sig = 8; detail = 0x81; break;
        case seh::STATUS_FLOAT_DENORMAL: sig = 8; detail = 0x82; break;
        case seh::STATUS_FLOAT_DIVIDE: sig = 8; detail = 0x83; break;
        case seh::STATUS_FLOAT_OVERFLOW: sig = 8; detail = 0x84; break;
        case seh::STATUS_FLOAT_UNDERFLOW: sig = 8; detail = 0x85; break;
        case seh::STATUS_FLOAT_INEXACT: sig = 8; detail = 0x86; break;
        case seh::STATUS_FLOAT_STACK: sig = 8; detail = 0x8A; break;
        default: return 0;
    }
    (void)p;
    u64 handler = reinterpret_cast<u64>(g_signals[sig]);
    if (handler == 0) return 0;
    if (handler == 1) return seh::FILTER_RESUME;
    g_signals[sig] = nullptr;
    reinterpret_cast<void(PEHOST_CDECL*)(i32, i32)>(handler)(sig, detail);
    return seh::FILTER_RESUME;
}

PEHOST_CDECL inline i32 _XcptFilter(u32 code, seh::Pointers* p) { return ask_signals(code, p); }

PEHOST_CDECL inline void __set_app_type(i32 type) { g_app_type = type; }

PEHOST_CDECL inline void* __setusermatherr(void* handler) {
    void* old = g_matherr;
    g_matherr = handler;
    return old;
}

PEHOST_CDECL inline void _initterm(void** first, void** last) {
    for (void** p = first; p < last; ++p) {
        if (*p) reinterpret_cast<void(PEHOST_CDECL*)()>(*p)();
    }
}

PEHOST_CDECL inline i32 _initterm_e(void** first, void** last) {
    for (void** p = first; p < last; ++p) {
        if (!*p) continue;
        i32 r = reinterpret_cast<i32(PEHOST_CDECL*)()>(*p)();
        if (r != 0) return r;
    }
    return 0;
}

inline bool prepare_arguments() {
    if (g_args_ready) return true;
    const char* line = win32::GetCommandLineA();
    u64 length = detail::length_of(line);
    u64 slots = length / 2 + 3;
    char** list = static_cast<char**>(g_world.heap.alloc(slots * sizeof(char*) + 2 * length + 2));
    if (!list) return false;
    if (!cmdline::parse(line, reinterpret_cast<char*>(list + slots), static_cast<u32>(2 * length + 2), list, static_cast<u32>(slots), &g_argc)) {
        g_world.heap.free(list);
        return false;
    }
    g_argv = list;
    g_args_ready = true;
    return true;
}

inline bool prepare_environment() {
    sync::Host guard;
    if (g_environment_ready) return true;
    u64 count = 0;
    u64 bytes = 0;
    for (const EnvVar& e : g_extra.env) {
        if (!e.used()) continue;
        ++count;
        bytes += detail::length_of(e.text) + 1;
    }
    char** list = static_cast<char**>(g_world.heap.alloc((count + 1) * sizeof(char*) + bytes));
    if (!list) return false;
    char* at = reinterpret_cast<char*>(list + count + 1);
    u64 n = 0;
    for (const EnvVar& e : g_extra.env) {
        if (!e.used()) continue;
        list[n++] = at;
        for (const char* c = e.text; (*at++ = *c) != 0; ++c) {}
    }
    list[n] = nullptr;
    g_environment = list;
    g_environment_ready = true;
    return true;
}

PEHOST_CDECL inline i32 __getmainargs(i32* argc, char*** argv, char*** envp, i32, void*) {
    if (!prepare_arguments() || !prepare_environment()) return -1;
    *argc = static_cast<i32>(g_argc);
    *argv = g_argv;
    *envp = g_environment;
    return 0;
}

PEHOST_CDECL inline uptr _beginthreadex(void* security, u32 stack, u32 (PEHOST_CDECL* start)(void*), void* argument, u32 flags, u32* id) {
    u64 handle = win32::CreateThread(security, stack, reinterpret_cast<void*>(start), argument, flags, id);
    if (handle == 0) errno_ref() = ERR_AGAIN;
    return handle;
}

[[noreturn]] PEHOST_CDECL inline void _endthreadex(u32 code) { win32::ExitThread(code); }

namespace detail {

struct BeginThread {
    void (PEHOST_CDECL* start)(void*);
    void* argument;
};

PEHOST_CDECL inline u32 begin_thread_entry(void* packet) {
    BeginThread copy = *static_cast<BeginThread*>(packet);
    g_world.heap.free(packet);
    copy.start(copy.argument);
    return 0;
}

}

PEHOST_CDECL inline uptr _beginthread(void (PEHOST_CDECL* start)(void*), u32 stack, void* argument) {
    detail::BeginThread* packet = static_cast<detail::BeginThread*>(g_world.heap.alloc(sizeof(detail::BeginThread)));
    if (!packet) {
        errno_ref() = ERR_AGAIN;
        return ~static_cast<uptr>(0);
    }
    *packet = detail::BeginThread{ start, argument };
    u32 id = 0;
    u64 handle = win32::CreateThread(nullptr, stack, reinterpret_cast<void*>(&detail::begin_thread_entry), packet, CREATE_SUSPENDED, &id);
    if (handle == 0) {
        g_world.heap.free(packet);
        errno_ref() = ERR_AGAIN;
        return ~static_cast<uptr>(0);
    }
    {
        sync::Host guard;
        sync::Object* o = objects::resolve(handle);
        o->auto_close = true;
        o->owner = handle;
    }
    win32::ResumeThread(handle);
    return handle;
}

[[noreturn]] PEHOST_CDECL inline void _endthread() { win32::ExitThread(0); }

PEHOST_CDECL inline void _lock(i32) { sync::acquire(sync::g_sync.crt); }

PEHOST_CDECL inline void _unlock(i32) { sync::release(sync::g_sync.crt); }

PEHOST_CDECL inline u32 ___lc_codepage_func() { return 0; }

PEHOST_CDECL inline i32 ___mb_cur_max_func() { return 1; }
PEHOST_CDECL inline i32* __p___mb_cur_max() { return &g_letter_most; }

}

namespace pehost {

inline const ImportTable* msvcrt_table() {
#define PEHOST_FN(name) { "msvcrt.dll", #name, reinterpret_cast<void*>(&msvcrt::name) }
#define PEHOST_DATA(name, object) { "msvcrt.dll", #name, reinterpret_cast<void*>(&msvcrt::object) }
    static const Import items[] = {
        PEHOST_FN(__iob_func), PEHOST_FN(_errno), PEHOST_FN(fwrite), PEHOST_FN(fputc), PEHOST_FN(fputs), PEHOST_FN(puts),
        PEHOST_FN(putchar), PEHOST_FN(fflush), PEHOST_FN(setvbuf), PEHOST_FN(fopen), PEHOST_FN(_wfopen), PEHOST_FN(fopen_s),
        PEHOST_FN(_fsopen), PEHOST_FN(_wfsopen), PEHOST_FN(fclose), PEHOST_FN(fread), PEHOST_FN(fgetc), PEHOST_FN(getchar), PEHOST_FN(fgets),
        { "msvcrt.dll", "getc", reinterpret_cast<void*>(&msvcrt::fgetc) }, { "msvcrt.dll", "putc", reinterpret_cast<void*>(&msvcrt::fputc) },
        PEHOST_FN(ungetc), PEHOST_FN(fseek), PEHOST_FN(_fseeki64), PEHOST_FN(ftell), PEHOST_FN(_ftelli64), PEHOST_FN(fgetpos), PEHOST_FN(fsetpos),
        PEHOST_FN(rewind), PEHOST_FN(feof), PEHOST_FN(ferror), PEHOST_FN(clearerr), PEHOST_FN(vfprintf), PEHOST_FN(vprintf), PEHOST_FN(printf), PEHOST_FN(fprintf),
        PEHOST_FN(_vsnprintf), PEHOST_FN(_vscprintf), PEHOST_FN(wcscpy), PEHOST_FN(wcscat), PEHOST_FN(_snprintf), PEHOST_FN(vsprintf), PEHOST_FN(sprintf), PEHOST_FN(malloc), PEHOST_FN(calloc),
        PEHOST_FN(free), PEHOST_FN(realloc), PEHOST_FN(memcpy), PEHOST_FN(memmove), PEHOST_FN(memset), PEHOST_FN(memcmp),
        PEHOST_FN(strlen), PEHOST_FN(wcslen), PEHOST_FN(wcscmp), PEHOST_FN(wcsncmp), PEHOST_FN(_wcsicmp), PEHOST_FN(_wcsnicmp), PEHOST_FN(wcsspn), PEHOST_FN(wcscspn), PEHOST_FN(wcspbrk), PEHOST_FN(wcsncpy), PEHOST_FN(wcsncat), PEHOST_FN(strcmp), PEHOST_FN(strncmp), PEHOST_FN(_stricmp), PEHOST_FN(_strnicmp), PEHOST_FN(strcpy), PEHOST_FN(strncpy),
        PEHOST_FN(strcat), PEHOST_FN(strchr), PEHOST_FN(strrchr), PEHOST_FN(strstr), PEHOST_FN(getenv), PEHOST_FN(strerror),
        PEHOST_FN(localeconv), PEHOST_FN(_onexit), PEHOST_FN(atexit), PEHOST_FN(_cexit), PEHOST_FN(exit), PEHOST_FN(_exit),
        PEHOST_FN(abort), PEHOST_FN(_amsg_exit), PEHOST_FN(signal), PEHOST_FN(__set_app_type), PEHOST_FN(__setusermatherr),
        PEHOST_FN(_initterm), PEHOST_FN(_initterm_e), PEHOST_FN(__getmainargs), PEHOST_FN(_lock), PEHOST_FN(_unlock), PEHOST_FN(_beginthreadex), PEHOST_FN(_endthreadex), PEHOST_FN(_beginthread), PEHOST_FN(_endthread),
        PEHOST_FN(___lc_codepage_func), PEHOST_FN(___mb_cur_max_func), PEHOST_FN(__p___mb_cur_max), PEHOST_FN(_XcptFilter), PEHOST_FN(longjmp),
        { "msvcrt.dll", "_setjmp", reinterpret_cast<void*>(&SetJumpEntry) },
#ifdef __i386__
        PEHOST_FRAMES("msvcrt.dll"),
#else
        PEHOST_FN(__C_specific_handler), { "msvcrt.dll", "_setjmpex", reinterpret_cast<void*>(&SetJumpEntry) },
#endif
        { "msvcrt.dll", "_CxxThrowException", reinterpret_cast<void*>(&_CxxThrowExceptionEntry) }, { "msvcrt.dll", "__CxxFrameHandler", PEHOST_CXX_FRAME },
        { "msvcrt.dll", "__CxxFrameHandler3", PEHOST_CXX_FRAME },

        PEHOST_DATA(_fmode, g_fmode), PEHOST_DATA(_commode, g_commode), PEHOST_DATA(__lc_codepage, g_locale_page), PEHOST_DATA(__mb_cur_max, g_letter_most), PEHOST_DATA(__initenv, g_initenv),
    };
#undef PEHOST_FN
#undef PEHOST_DATA
    static const ImportTable table{ items, sizeof(items) / sizeof(items[0]), kernel32p_table() };
    return &table;
}

}
