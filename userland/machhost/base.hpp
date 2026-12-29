#pragma once
#include "abi.hpp"
#include <initializer_list>

namespace mach {

using ::memcmp;
using ::memcpy;
using ::memmove;
using ::memset;

using VaList = __builtin_va_list;

namespace lx {

constexpr u64 READ = 0, WRITE = 1, CLOSE = 3, POLL = 7, LSEEK = 8, MMAP = 9, MPROTECT = 10, MUNMAP = 11, SIGACTION = 13, SIGPROCMASK = 14, IOCTL = 16, PREAD = 17, PWRITE = 18,
              READV = 19, WRITEV = 20, SCHED_YIELD = 24, MADVISE = 28, DUP = 32, DUP2 = 33, PAUSE = 34, GETPID = 39, CLONE = 56, VFORK = 58, EXECVE = 59, EXIT = 60, WAIT4 = 61, KILL = 62,
              UNAME = 63, FCNTL = 72, FLOCK = 73, FSYNC = 74, FDATASYNC = 75, TRUNCATE = 76, FTRUNCATE = 77, GETCWD = 79, CHDIR = 80, FCHDIR = 81, FCHMOD = 91, FCHOWN = 93, UMASK = 95,
              GETTIMEOFDAY = 96, GETRLIMIT = 97, SYSINFO = 99, GETUID = 102, GETGID = 104, SETUID = 105, SETGID = 106, GETEUID = 107, GETEGID = 108, SETPGID = 109, GETPPID = 110, GETPGRP = 111,
              SETSID = 112, GETGROUPS = 115, GETPGID = 121, GETSID = 124, SIGPENDING = 127, SIGSUSPEND = 130, SIGALTSTACK = 131, GETPRIORITY = 140, ARCH_PRCTL = 158, SETRLIMIT = 160, SYNC = 162, GETTID = 186,
              FUTEX = 202, SCHED_GETAFFINITY = 204, GETDENTS64 = 217, SET_TID_ADDRESS = 218, CLOCK_GETTIME = 228, CLOCK_GETRES = 229, CLOCK_NANOSLEEP = 230, EXIT_GROUP = 231, TGKILL = 234, OPENAT = 257,
              MKDIRAT = 258, FCHOWNAT = 260, NEWFSTATAT = 262, UNLINKAT = 263, RENAMEAT = 264, LINKAT = 265, SYMLINKAT = 266, READLINKAT = 267, FCHMODAT = 268, FACCESSAT = 269, PSELECT6 = 270,
              UTIMENSAT = 280, FALLOCATE = 285, EVENTFD2 = 290, DUP3 = 292, PIPE2 = 293, RENAMEAT2 = 316, GETRANDOM = 318;

constexpr i32 AT_CWD = -100;
constexpr u64 MAP_PRIVATE = 2, MAP_ANONYMOUS = 0x20, MAP_FIXED = 0x10, MAP_NORESERVE = 0x4000, MAP_STACK = 0x20000, MAP_FIXED_NOREPLACE = 0x100000;
constexpr i32 O_CREAT = 0x40, O_EXCL = 0x80, O_NOCTTY = 0x100, O_TRUNC = 0x200, O_APPEND = 0x400, O_NONBLOCK = 0x800, O_DSYNC = 0x1000, O_ASYNC = 0x2000, O_DIRECTORY = 0x10000,
              O_NOFOLLOW = 0x20000, O_CLOEXEC = 0x80000, O_SYNC = 0x101000, O_PATH = 0x200000;

inline i64 call(u64 n, u64 a = 0, u64 b = 0, u64 c = 0, u64 d = 0, u64 e = 0, u64 f = 0) {
    register u64 r10 asm("r10") = d;
    register u64 r8 asm("r8") = e;
    register u64 r9 asm("r9") = f;
    i64 result;
    asm volatile("syscall" : "=a"(result) : "0"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
    return result;
}

inline u64 at(const void* p) { return reinterpret_cast<u64>(p); }

}

inline i32 darwin_error(i64 e) {
    if (e < 0) e = -e;
    switch (e) {
        case 11: return EAGAIN;
        case 35: return EDEADLK;
        case 36: return ENAMETOOLONG;
        case 37: return ENOLCK;
        case 38: return ENOSYS;
        case 39: return ENOTEMPTY;
        case 40: return ELOOP;
        case 61: return 96;
        case 71: return 100;
        case 75: return EOVERFLOW;
        case 84: return EILSEQ;
        case 88: return 38;
        case 89: return 39;
        case 90: return 40;
        case 91: return 41;
        case 92: return 42;
        case 93: return 43;
        case 94: return 44;
        case 95: return ENOTSUP;
        case 96: return 46;
        case 97: return EAFNOSUPPORT;
        case 98: return 48;
        case 99: return 49;
        case 100: return 50;
        case 101: return 51;
        case 102: return 52;
        case 103: return 53;
        case 104: return 54;
        case 105: return 55;
        case 106: return 56;
        case 107: return 57;
        case 108: return 58;
        case 110: return ETIMEDOUT;
        case 111: return 61;
        case 112: return 64;
        case 113: return 65;
        case 114: return 37;
        case 115: return 36;
        case 116: return 70;
        case 122: return 69;
        case 125: return 89;
        default: return e <= 34 ? static_cast<i32>(e) : EINVAL;
    }
}

constexpr u32 FIRST_KEY = 256;
constexpr u32 KEYS = 512;
constexpr u32 THREAD_NAME = 64;

struct Cleanup;

struct Thread {
    i64 sig;
    Cleanup* cleanup;
    void* slot[FIRST_KEY + KEYS];
    i32 error;
    u32 id;
    volatile u32 alive;
    volatile u32 released;
    u64 stack_low;
    u64 stack_top;
    u64 map_low;
    u64 map_bytes;
    void* (*start)(void*);
    void* argument;
    void* result;
    Thread* next;
    void* local[64];
    u64 mask;
    bool detached;
    bool exiting;
    bool owns_stack;
    char name[THREAD_NAME];
    char text[128];
    char date[32];
    Tm tm;
    void* books;
    void* pool;
    void* thrown;
    void* loop;
    void* handed;
    void* canvas;
    void* canvases;
};

inline Thread* self() {
    Thread* t;
    asm("movq %%gs:0, %0" : "=r"(t));
    return t;
}

inline i32* error_place() { return &self()->error; }

inline i64 fail(i32 e) {
    self()->error = e;
    return -1;
}

inline i64 checked(i64 r) { return r < 0 && r >= -4095 ? fail(darwin_error(r)) : r; }

inline void* map_memory(u64 bytes, u64 prot = 3) {
    i64 at = lx::call(lx::MMAP, 0, bytes, prot, lx::MAP_PRIVATE | lx::MAP_ANONYMOUS, ~0ull, 0);
    return at < 0 && at >= -4095 ? nullptr : reinterpret_cast<void*>(at);
}

inline void unmap_memory(void* at, u64 bytes) { lx::call(lx::MUNMAP, lx::at(at), bytes); }

constexpr u64 FUTEX_WAIT_BITS = 9 | 128;
constexpr u64 FUTEX_WAKE = 1 | 128;
constexpr u64 FUTEX_REALTIME = 256;

inline i64 futex_wait(volatile u32* word, u32 seen, const Timespec* until = nullptr, bool realtime = false) {
    return lx::call(lx::FUTEX, reinterpret_cast<u64>(word), FUTEX_WAIT_BITS | (realtime ? FUTEX_REALTIME : 0), seen, lx::at(until), 0, 0xFFFFFFFF);
}

inline void futex_wake(volatile u32* word, u32 count) { lx::call(lx::FUTEX, reinterpret_cast<u64>(word), FUTEX_WAKE, count); }

struct Lock {
    volatile u32 word = 0;

    bool try_take() {
        u32 none = 0;
        return __atomic_compare_exchange_n(&word, &none, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
    }
    void take() {
        if (try_take()) return;
        while (__atomic_exchange_n(&word, 2, __ATOMIC_ACQUIRE) != 0) futex_wait(&word, 2);
    }
    void give() {
        if (__atomic_exchange_n(&word, 0, __ATOMIC_RELEASE) == 2) futex_wake(&word, 1);
    }
};

struct Guard {
    Lock& lock;
    explicit Guard(Lock& l) : lock(l) { lock.take(); }
    ~Guard() { lock.give(); }
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;
};

template <class T>
constexpr T least(T a, T b) {
    return a < b ? a : b;
}
template <class T>
constexpr T most(T a, T b) {
    return a > b ? a : b;
}

}
