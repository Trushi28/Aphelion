#include "exports.hpp"

asm(R"(
.text
.globl _start
.hidden _start
_start:
    xorl %ebp, %ebp
    movq %rsp, %rdi
    andq $-16, %rsp
    call mach_start
    ud2
)");

extern "C" {
extern const char __ehdr_start[] __attribute__((visibility("hidden")));
extern const u64 _DYNAMIC[] __attribute__((visibility("hidden")));

using Block = long long __attribute__((vector_size(16), aligned(1), may_alias));

[[gnu::optimize("no-tree-loop-distribute-patterns")]] void* memmove(void* to, const void* from, usize n) {
    u8* t = static_cast<u8*>(to);
    const u8* f = static_cast<const u8*>(from);
    if (n < 16) {
        if (n >= 8) {
            u64 a, b;
            __builtin_memcpy(&a, f, 8);
            __builtin_memcpy(&b, f + n - 8, 8);
            __builtin_memcpy(t, &a, 8);
            __builtin_memcpy(t + n - 8, &b, 8);
        } else if (n >= 4) {
            u32 a, b;
            __builtin_memcpy(&a, f, 4);
            __builtin_memcpy(&b, f + n - 4, 4);
            __builtin_memcpy(t, &a, 4);
            __builtin_memcpy(t + n - 4, &b, 4);
        } else if (n) {
            u8 a = f[0], b = f[n / 2], c = f[n - 1];
            t[0] = a;
            t[n / 2] = b;
            t[n - 1] = c;
        }
        return to;
    }
    Block first = *reinterpret_cast<const Block*>(f), last = *reinterpret_cast<const Block*>(f + n - 16);
    if (static_cast<u64>(t - f) >= n) {
        if (n >= 1024) {
            asm volatile("rep movsb" : "+D"(t), "+S"(f), "+c"(n) : : "memory");
            return to;
        }
        for (u64 i = 16; i < n - 16; i += 16) *reinterpret_cast<Block*>(t + i) = *reinterpret_cast<const Block*>(f + i);
    } else {
        for (u64 i = n - 16; i > 16;) {
            i -= 16;
            *reinterpret_cast<Block*>(t + i) = *reinterpret_cast<const Block*>(f + i);
        }
    }
    *reinterpret_cast<Block*>(t) = first;
    *reinterpret_cast<Block*>(t + n - 16) = last;
    return to;
}
void* memcpy(void* to, const void* from, usize n) { return memmove(to, from, n); }

[[gnu::optimize("no-tree-loop-distribute-patterns")]] void* memset(void* to, int value, usize n) {
    u8* t = static_cast<u8*>(to);
    if (n < 16) {
        for (u64 i = 0; i < n; ++i) {
            t[i] = static_cast<u8>(value);
            asm("" : : : "memory");
        }
        return to;
    }
    if (n >= 1024) {
        asm volatile("rep stosb" : "+D"(t), "+c"(n) : "a"(value) : "memory");
        return to;
    }
    u64 word = static_cast<u8>(value) * 0x0101010101010101ull;
    Block b = { static_cast<long long>(word), static_cast<long long>(word) };
    for (u64 i = 0; i < n - 16; i += 16) *reinterpret_cast<Block*>(t + i) = b;
    *reinterpret_cast<Block*>(t + n - 16) = b;
    return to;
}

int memcmp(const void* a, const void* b, usize n) {
    const u8* x = static_cast<const u8*>(a);
    const u8* y = static_cast<const u8*>(b);
    for (; n >= 8; n -= 8, x += 8, y += 8) {
        u64 p, q;
        __builtin_memcpy(&p, x, 8);
        __builtin_memcpy(&q, y, 8);
        if (p != q) return __builtin_bswap64(p) < __builtin_bswap64(q) ? -1 : 1;
    }
    for (; n; --n, ++x, ++y)
        if (*x != *y) return *x < *y ? -1 : 1;
    return 0;
}
}

namespace mach {

inline constinit char g_marks[4][PATH_MAX + 32] = {};

[[noreturn]] void refuse(const char* text) {
    say("[machhost] ");
    say(text);
    say("\n");
    quit(127);
}

[[noreturn]] void run_program(const char* path, i32 argc, char** argv, char** env) {
    using namespace dyld;
    static char full[PATH_MAX];
    if (!realpath(path, full)) {
        problem("%s: %s", path, strerror(self()->error));
        refuse(g_problem);
    }
    folder_of(full, g_folder);
    snprintf(g_marks[0], sizeof(g_marks[0]), "executable_path=%s", full);
    static char* apple[] = { g_marks[0], nullptr };
    g_start = { argc, argv, env, apple };
    Module* m = add(full, full);
    if (!m) refuse(g_problem);
    if (m->image.kind != macho::FILE_EXECUTE) refuse("this file is a library, not a program");
    g_run_terminators = &run_terminators;
    u64 entry = m->image.entry + m->slide;
    if (!(m->image.start == macho::Start::Thread)) {
        start_module(*m);
        exit(reinterpret_cast<i32 (*)(i32, char**, char**, char**)>(entry)(argc, argv, g_environ, apple));
    }
    u64 count = 0;
    while (env[count]) ++count;
    u64 words = 1 + static_cast<u64>(argc) + 1 + count + 1 + 2;
    words += words & 1;
    u64* stack = static_cast<u64*>(__builtin_alloca_with_align(words * 8, 128));
    u64* at = stack;
    *at++ = static_cast<u64>(argc);
    for (i32 i = 0; i < argc; ++i) *at++ = lx::at(argv[i]);
    *at++ = 0;
    for (u64 i = 0; i < count; ++i) *at++ = lx::at(env[i]);
    *at++ = 0;
    *at++ = lx::at(apple[0]);
    *at++ = 0;
    mach_enter(stack, entry);
}

[[noreturn, gnu::noinline]] void begin(u64* stack) {
    i32 argc = static_cast<i32>(stack[0]);
    char** argv = reinterpret_cast<char**>(stack + 1);
    char** env = argv + argc + 1;
    g_environ = env;
    start_main_thread(lx::at(stack));
    start_streams();
    oc::start_frameworks();
    random_bytes(&g_guard, sizeof(g_guard));
    g_guard &= ~0xFFull;
    if (!index_exports()) refuse("its table of functions names one twice");
    static char own[PATH_MAX];
    i64 n = lx::call(lx::READLINKAT, static_cast<u64>(lx::AT_CWD), lx::at("/proc/self/exe"), lx::at(own), PATH_MAX - 1);
    if (n <= 0) refuse("the name of the program is not known");
    own[n] = 0;
    const char* path = own;
    if (!is_macho(own)) {
        g_loader = own;
        ++argv;
        --argc;
        const char* called = nullptr;
        if (argc >= 2 && strcmp(argv[0], "--argv0") == 0) {
            called = argv[1];
            argv += 2;
            argc -= 2;
        }
        if (argc < 1) refuse("give the program to run");
        path = argv[0];
        if (called) argv[0] = const_cast<char*>(called);
    }
    g_program_name = argc > 0 ? dyld::last_part(argv[0]) : dyld::last_part(path);
    run_program(path, argc, argv, env);
}

}

extern "C" [[noreturn, gnu::used, gnu::visibility("hidden")]] void mach_start(u64* stack) {
    u64 base = reinterpret_cast<u64>(__ehdr_start);
    u64 table = 0, bytes = 0;
    for (const u64* d = _DYNAMIC; d[0]; d += 2) {
        if (d[0] == 7) table = d[1];
        if (d[0] == 8) bytes = d[1];
    }
    for (u64 i = 0; i < bytes; i += 24) {
        const u64* r = reinterpret_cast<const u64*>(base + table + i);
        if (static_cast<u32>(r[1]) != 8) __builtin_trap();
        *reinterpret_cast<u64*>(base + r[0]) = base + r[2];
    }
    asm volatile("" : : : "memory");
    mach::begin(stack);
}
