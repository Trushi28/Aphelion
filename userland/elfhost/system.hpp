#pragma once
#include "io.hpp"
#include "signals.hpp"

namespace lx::sysinfo {

constexpr u64 SECOND = 1000000000;

struct Uname {
    char part[6][65];
};

struct Memory {
    i64 uptime;
    u64 loads[3];
    u64 total;
    u64 free;
    u64 shared;
    u64 buffers;
    u64 swap;
    u64 free_swap;
    u16 processes;
    u16 pad;
    u32 pad2;
    u64 high;
    u64 free_high;
    u32 unit;
    u32 pad3;
};
static_assert(sizeof(Memory) == 112);

struct Usage {
    Timespec user;
    Timespec kernel;
    u64 others[14];
};
static_assert(sizeof(Usage) == 144);

}

namespace lx::shape {

template <>
struct Of<sysinfo::Memory> {
    static constexpr bool DIFFERS = true;
    struct Small {
        i32 uptime;
        u32 loads[3], total, free, shared, buffers, swap, free_swap;
        u16 processes, pad;
        u32 high, free_high, unit;
        u8 rest[8];
    };
    static_assert(sizeof(Small) == 64);
    static void shrink(const sysinfo::Memory& t, Small* s) {
        *s = Small{ low(t.uptime), { low(t.loads[0]), low(t.loads[1]), low(t.loads[2]) }, low(t.total), low(t.free), low(t.shared), low(t.buffers), low(t.swap), low(t.free_swap), t.processes, 0, low(t.high), low(t.free_high), t.unit, {} };
    }
};

template <>
struct Of<sysinfo::Usage> {
    static constexpr bool DIFFERS = true;
    struct Small {
        Of<Timespec>::Small user, kernel;
        u32 others[14];
    };
    static_assert(sizeof(Small) == 72);
    static void shrink(const sysinfo::Usage& t, Small* s) {
        *s = Small{};
        Of<Timespec>::shrink(t.user, &s->user);
        Of<Timespec>::shrink(t.kernel, &s->kernel);
        for (u32 i = 0; i < 14; ++i) s->others[i] = low(t.others[i]);
    }
};

}

namespace lx::sysinfo {

inline u64 wall_ns() {
    userabi::ClockRecord record{};
    const bool known = os::clock(&record) == 0 && (record.flags & userabi::CLOCK_WALL_VALID);
    return os::clock_ns() + (known ? (record.wall_ms - record.uptime_ms) * MS : 0);
}

inline u32 cores() {
    userabi::ClockRecord record{};
    if (os::clock(&record) != 0) return 1;
    u32 n = static_cast<u32>(record.flags >> userabi::CLOCK_CORES_SHIFT) & userabi::CLOCK_CORES_MASK;
    return n ? n : 1;
}

constexpr Timespec spec(u64 ns) { return { static_cast<i64>(ns / SECOND), static_cast<i64>(ns % SECOND) }; }

inline Usage usage_of(const Spent& s) {
    Usage u{ spec(s.user), spec(s.kernel), {} };
    u.user.nanoseconds /= 1000;
    u.kernel.nanoseconds /= 1000;
    return u;
}

inline i64 usage(i64 who, u64 at) {
    if (who < -1 || who > 1) return EINVAL;
    const Spent s = who == 0 ? task::spent_by(0) : who == 1 ? task::spent_here() : task::spent_waited();
    return mem::put(at, usage_of(s)) ? 0 : EFAULT;
}

inline i64 times(u64 at) {
    constexpr u64 TICK = SECOND / 100;
    const Spent own = task::spent_by(0), waited = task::spent_waited();
    const Ticks out{ { own.user / TICK, own.kernel / TICK, waited.user / TICK, waited.kernel / TICK } };
    if (at && !mem::put(at, out)) return EFAULT;
    return static_cast<i64>(os::clock_ns() / TICK);
}

inline bool counts_work(u64 clock) { return clock == 2 || clock == 3 || static_cast<i32>(clock) < 0; }

inline i64 read_work(u64 clock, u64* ns) {
    const u32 id = static_cast<u32>(clock);
    const u32 pid = ~(id >> 3 | 0xE0000000u);
    const bool encoded = static_cast<i32>(id) < 0;
    if (encoded && ((id & 3) != 2 || (id & 4) || (pid && pid != task::g_process.pid))) return EINVAL;
    const Spent s = clock == 3 ? task::spent_here() : task::spent_by(0);
    *ns = s.user + s.kernel;
    return 0;
}

inline i64 read_clock(u64 clock, u64* ns) {
    if (counts_work(clock)) return read_work(clock, ns);
    switch (clock) {
        case 0:
        case 5: *ns = wall_ns(); return 0;
        case 1:
        case 4:
        case 6:
        case 7: *ns = os::clock_ns(); return 0;
        default: return EINVAL;
    }
}

inline i64 span_from(const Timespec& s, u64* ns) {
    if (s.seconds < 0 || s.nanoseconds < 0 || s.nanoseconds >= static_cast<i64>(SECOND)) return EINVAL;
    *ns = static_cast<u64>(s.seconds) > 1ull << 33 ? NEVER / 2 : static_cast<u64>(s.seconds) * SECOND + static_cast<u64>(s.nanoseconds);
    return 0;
}

inline i64 span_of(u64 at, u64* ns) {
    Timespec s;
    return mem::get(at, &s) ? span_from(s, ns) : EFAULT;
}

inline i64 deadline_after(u64 at, u64* deadline) {
    *deadline = NEVER;
    if (!at) return 0;
    u64 ns = 0;
    i64 e = span_of(at, &ns);
    if (e == 0) *deadline = os::clock_ns() + ns;
    return e;
}

inline i64 deadline_at(u64 at, bool wall, u64* deadline) {
    *deadline = NEVER;
    if (!at) return 0;
    u64 when = 0;
    i64 e = span_of(at, &when);
    if (e) return e;
    if (wall) {
        u64 now = wall_ns();
        when = when > now ? os::clock_ns() + (when - now) : 0;
    }
    *deadline = when;
    return 0;
}

inline i64 sleep(Thread& t, u64 clock, bool absolute, u64 at, u64 left_at) {
    u64 unused = 0;
    i64 e = counts_work(clock) ? EINVAL : read_clock(clock, &unused);
    if (e) return e;
    if (!at) return EFAULT;
    u64 deadline = 0;
    e = absolute ? deadline_at(at, clock == 0 || clock == 5, &deadline) : deadline_after(at, &deadline);
    if (e) return e;
    i64 r = task::block(t, nullptr, 0, deadline);
    if (r == EINTR && !absolute && left_at) {
        u64 now = os::clock_ns();
        if (!mem::put(left_at, spec(deadline > now ? deadline - now : 0))) return EFAULT;
    }
    return r;
}

inline i64 name(u64 at) {
    Uname u{};
    const char* parts[6] = { "Linux", "aphelion", "6.1.0", "#1 Aphelion Linux host", "x86_64", "(none)" };
    for (u32 i = 0; i < 6; ++i)
        for (u32 k = 0; parts[i][k]; ++k) u.part[i][k] = parts[i][k];
    return mem::put(at, u) ? 0 : EFAULT;
}

inline i64 memory(u64 at) {
    Memory m{};
    m.uptime = static_cast<i64>(os::clock_ns() / SECOND);
    m.total = mem::PROCESS_BYTES;
    m.free = mem::PROCESS_BYTES - least(mem::PROCESS_BYTES, mem::total_backed());
    m.processes = 1;
    m.unit = 1;
    return mem::put(at, m) ? 0 : EFAULT;
}

inline Limit g_stack_limit = { 8ull << 20, 8ull << 20 };

inline Limit limit_of(Process& p, u32 which) {
    switch (which) {
        case LIMIT_STACK: return g_stack_limit;
        case LIMIT_CORE: return { 0, 0 };
        case LIMIT_NPROC: return { MAX_THREADS, MAX_THREADS };
        case LIMIT_NOFILE: return { p.fd_limit, MAX_FDS };
        default: return { ~0ull, ~0ull };
    }
}

inline i64 limits(Thread& t, u64 pid, u64 which, u64 next, u64 old) {
    if (which >= LIMITS) return EINVAL;
    if (pid != 0 && pid != t.process->pid) return ESRCH;
    Limit now = limit_of(*t.process, static_cast<u32>(which));
    Limit wanted;
    if (next && !mem::get(next, &wanted)) return EFAULT;
    if (old && !mem::put(old, now)) return EFAULT;
    if (!next) return 0;
    if (wanted.soft > wanted.hard) return EINVAL;
    if (wanted.hard != now.hard) return EPERM;
    if (which == LIMIT_STACK) g_stack_limit.soft = wanted.soft;
    else if (which == LIMIT_NOFILE) t.process->fd_limit = static_cast<u32>(wanted.soft);
    else if (wanted.soft != now.soft) return EPERM;
    return 0;
}

inline i64 affinity(u64 bytes, u64 at) {
    u64 mask = cores() >= 64 ? ~0ull : (1ull << cores()) - 1;
    const u64 word = mem::word_bytes();
    if (bytes < word || (bytes & (word - 1))) return EINVAL;
    if (bytes == 4) return mem::put(at, static_cast<u32>(mask)) ? 4 : EFAULT;
    return mem::put(at, mask) ? 8 : EFAULT;
}

inline i64 process_control(Thread& t, u64 what, u64 a) {
    constexpr u64 SET_NAME = 15, GET_NAME = 16;
    if (what == SET_NAME) {
        char name[16] = {};
        i64 n = mem::get_text(a, name, sizeof(name));
        if (n == EFAULT) return EFAULT;
        name[15] = 0;
        __builtin_memcpy(t.name, name, sizeof(name));
        return 0;
    }
    if (what == GET_NAME) return mem::put(a, t.name) ? 0 : EFAULT;
    return EINVAL;
}

inline i64 thread_base(Thread& t, u64 what, u64 value) {
    constexpr u64 SET_GS = 0x1001, SET_FS = 0x1002, GET_FS = 0x1003, GET_GS = 0x1004;
    switch (what) {
        case SET_FS:
            if (os::set_fs(value) != 0) return EPERM;
            t.fs = value;
            return 0;
        case SET_GS:
            if (os::set_gs(value) != 0) return EPERM;
            t.gs = value;
            return 0;
        case GET_FS: return mem::put(value, t.fs) ? 0 : EFAULT;
        case GET_GS: return mem::put(value, t.gs) ? 0 : EFAULT;
        default: return EINVAL;
    }
}

}
