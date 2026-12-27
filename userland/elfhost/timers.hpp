#pragma once
#include "system.hpp"

namespace lx::timers {

constexpr u32 MAX = 32;
constexpr u32 ALARM = MAX;
constexpr u32 NOTIFY_NONE = 1, NOTIFY_HELPER = 2, NOTIFY_THREAD = 4;

struct Request {
    u64 value;
    i32 signal;
    i32 notify;
    i32 tid;
    i32 pad[11];
};
static_assert(sizeof(Request) == 64);

struct Span {
    Timespec every, first;
};

struct OldSpan {
    i64 every_seconds, every_micros, first_seconds, first_micros;
};

}

namespace lx::shape {

template <>
struct Of<timers::Request> {
    static constexpr bool DIFFERS = true;
    struct Small {
        u32 value;
        i32 signal, notify, tid, pad[12];
    };
    static_assert(sizeof(Small) == 64);
    static void widen(const Small& s, timers::Request* t) { *t = { s.value, s.signal, s.notify, s.tid, {} }; }
};

template <>
struct Of<timers::Span> {
    static constexpr bool DIFFERS = true;
    struct Small {
        Of<Timespec>::Small every, first;
    };
    static void widen(const Small& s, timers::Span* t) {
        Of<Timespec>::widen(s.every, &t->every);
        Of<Timespec>::widen(s.first, &t->first);
    }
    static void shrink(const timers::Span& t, Small* s) {
        Of<Timespec>::shrink(t.every, &s->every);
        Of<Timespec>::shrink(t.first, &s->first);
    }
    static void settle(timers::Span* t) {
        Of<Timespec>::settle(&t->every);
        Of<Timespec>::settle(&t->first);
    }
};

template <>
struct Of<timers::OldSpan> {
    static constexpr bool DIFFERS = true;
    struct Small {
        i32 every_seconds, every_micros, first_seconds, first_micros;
    };
    static void widen(const Small& s, timers::OldSpan* t) { *t = { s.every_seconds, s.every_micros, s.first_seconds, s.first_micros }; }
    static void shrink(const timers::OldSpan& t, Small* s) { *s = { low(t.every_seconds), low(t.every_micros), low(t.first_seconds), low(t.first_micros) }; }
};

}

namespace lx::timers {

struct Timer {
    bool used;
    bool wall;
    u32 signal;
    u32 notify;
    u32 tid;
    u64 value;
    u64 due;
    u64 every;
    u64 missed;
    u64 told;
};

inline constinit Timer g_timer[MAX + 1]{};
inline constinit Lock g_lock{};
inline volatile u64 g_next = NEVER;

inline u64 next() { return __atomic_load_n(&g_next, __ATOMIC_SEQ_CST); }

inline void settle_next() {
    u64 soonest = NEVER;
    for (const Timer& t : g_timer)
        if (t.used && t.due) soonest = least(soonest, t.due);
    __atomic_store_n(&g_next, soonest, __ATOMIC_SEQ_CST);
}

inline void forget(bool alarm_too) {
    Guard guard(g_lock);
    for (u32 i = 0; i < MAX + (alarm_too ? 1 : 0); ++i) g_timer[i] = Timer{};
    settle_next();
}

inline void tell(Thread& self, Timer& t, u32 id) {
    if (t.notify == NOTIFY_NONE) return;
    Guard threads(task::g_threads_lock);
    Thread* target = nullptr;
    const u64 bit = task::bit(t.signal);
    for (Thread& one : task::g_thread) {
        if (__atomic_load_n(&one.life, __ATOMIC_ACQUIRE) != static_cast<u32>(Life::Live)) continue;
        if (t.tid ? one.tid == t.tid : !(one.mask & bit) && (!target || &one == &self)) target = &one;
    }
    if (t.tid && !target) return;
    const bool waiting = ((target ? target->pending : task::g_pending) & bit) != 0;
    if (waiting) {
        ++t.missed;
        return;
    }
    t.told = t.missed;
    t.missed = 0;
    const SignalNote note = id == ALARM ? SignalNote{ SI_KERNEL, 0, 0, 0 } : SignalNote{ SI_TIMER, static_cast<i32>(id), static_cast<i32>(least(t.told, 0x7FFFFFFFull)), t.value };
    if (target) return task::raise_on(*target, t.signal, note);
    Guard signals(task::g_signals_lock);
    task::g_note[t.signal] = note;
    __atomic_or_fetch(&task::g_pending, bit, __ATOMIC_SEQ_CST);
}

inline void fire(Thread& self) {
    if (next() == NEVER || next() > os::clock_ns()) return;
    Guard guard(g_lock);
    const u64 now = os::clock_ns();
    for (u32 i = 0; i <= MAX; ++i) {
        Timer& t = g_timer[i];
        if (!t.used || !t.due || t.due > now) continue;
        if (t.every) {
            const u64 passed = (now - t.due) / t.every;
            t.missed += passed;
            t.due += (passed + 1) * t.every;
        } else {
            t.due = 0;
        }
        tell(self, t, i);
    }
    settle_next();
}

inline void arm(Thread& self, Timer& t, u64 due, u64 every) {
    const u64 before = next();
    t.due = due;
    t.every = every;
    t.missed = t.told = 0;
    settle_next();
    if (next() >= before) return;
    for (Thread& one : task::g_thread)
        if (&one != &self && __atomic_load_n(&one.life, __ATOMIC_ACQUIRE) == static_cast<u32>(Life::Live)) task::kick(one);
}

inline u64 left(const Timer& t) {
    if (!t.due) return 0;
    const u64 now = os::clock_ns();
    return t.due > now ? t.due - now : t.every ? t.every - (now - t.due) % t.every : t.notify == NOTIFY_NONE ? 0 : 1;
}

inline i64 make(u64 clock, u64 request_at, u64 id_at) {
    u64 unused = 0;
    if (static_cast<i64>(clock) < 0 || sysinfo::read_clock(clock, &unused) != 0 || (clock > 1 && clock < 7)) return EINVAL;
    Request r{ 0, static_cast<i32>(SIGALRM), 0, 0, {} };
    if (request_at && !mem::get(request_at, &r)) return EFAULT;
    if (r.notify != 0 && r.notify != static_cast<i32>(NOTIFY_NONE) && r.notify != static_cast<i32>(NOTIFY_HELPER) && r.notify != static_cast<i32>(NOTIFY_THREAD)) return EINVAL;
    if (r.notify != static_cast<i32>(NOTIFY_NONE) && (r.signal <= 0 || r.signal > static_cast<i32>(SIGNALS))) return EINVAL;
    if (r.notify == static_cast<i32>(NOTIFY_THREAD)) {
        bool found = false;
        Guard threads(task::g_threads_lock);
        for (const Thread& one : task::g_thread) found = found || (one.life == static_cast<u32>(Life::Live) && one.tid == static_cast<u32>(r.tid));
        if (!found) return EINVAL;
    }
    Guard guard(g_lock);
    for (u32 i = 0; i < MAX; ++i) {
        if (g_timer[i].used) continue;
        if (!mem::put(id_at, static_cast<i32>(i))) return EFAULT;
        g_timer[i] = Timer{ true, clock == 0, static_cast<u32>(r.signal), static_cast<u32>(r.notify), r.notify == static_cast<i32>(NOTIFY_THREAD) ? static_cast<u32>(r.tid) : 0, request_at ? r.value : i, 0, 0, 0, 0 };
        return 0;
    }
    return EAGAIN;
}

inline Timer* find(u64 id) { return id < MAX && g_timer[id].used ? &g_timer[id] : nullptr; }

inline Span span_of(const Timer& t) { return Span{ sysinfo::spec(t.every), sysinfo::spec(left(t)) }; }

inline i64 set(Thread& self, u64 id, u64 how, u64 next_at, u64 old_at) {
    if (!next_at) return EINVAL;
    u64 every = 0, first = 0;
    Span wanted;
    if (!mem::get(next_at, &wanted)) return EFAULT;
    i64 e = sysinfo::span_from(wanted.every, &every);
    if (!e) e = sysinfo::span_from(wanted.first, &first);
    if (e) return e;
    Span before;
    {
        Guard guard(g_lock);
        Timer* t = find(id);
        if (!t) return EINVAL;
        before = span_of(*t);
        u64 due = 0;
        if (first) {
            due = first;
            const u64 now = os::clock_ns();
            if (how & 1) {
                const u64 wall = sysinfo::wall_ns();
                if (t->wall) due = first > wall ? now + (first - wall) : now;
            } else {
                due = now + first;
            }
            due = most(due, 1);
        }
        arm(self, *t, due, first ? every : 0);
    }
    return old_at && !mem::put(old_at, before) ? EFAULT : 0;
}

inline i64 get(u64 id, u64 at) {
    Span now;
    {
        Guard guard(g_lock);
        const Timer* t = find(id);
        if (!t) return EINVAL;
        now = span_of(*t);
    }
    return mem::put(at, now) ? 0 : EFAULT;
}

inline i64 missed(u64 id) {
    Guard guard(g_lock);
    const Timer* t = find(id);
    return t ? static_cast<i64>(least(t->told, 0x7FFFFFFFull)) : EINVAL;
}

inline i64 remove(u64 id) {
    Guard guard(g_lock);
    Timer* t = find(id);
    if (!t) return EINVAL;
    *t = Timer{};
    settle_next();
    return 0;
}

inline u64 set_alarm(Thread& self, u64 first, u64 every, u64* every_before) {
    Guard guard(g_lock);
    Timer& t = g_timer[ALARM];
    const u64 before = t.used ? left(t) : 0;
    if (every_before) *every_before = t.used ? t.every : 0;
    t.used = true;
    t.signal = SIGALRM;
    arm(self, t, first ? os::clock_ns() + first : 0, first ? every : 0);
    return before;
}

inline i64 alarm(Thread& self, u64 seconds) {
    const u64 before = set_alarm(self, static_cast<u32>(seconds) * sysinfo::SECOND, 0, nullptr);
    const u64 whole = before / sysinfo::SECOND, part = before % sysinfo::SECOND;
    return static_cast<i64>(whole + (part >= sysinfo::SECOND / 2 || (whole == 0 && part) ? 1 : 0));
}

inline OldSpan old_span(u64 first, u64 every) {
    return OldSpan{ static_cast<i64>(every / sysinfo::SECOND), static_cast<i64>(every % sysinfo::SECOND / 1000), static_cast<i64>(first / sysinfo::SECOND), static_cast<i64>(first % sysinfo::SECOND / 1000) };
}

inline i64 get_interval(u64 which, u64 at) {
    if (which > 2) return EINVAL;
    OldSpan now{};
    if (which == 0) {
        Guard guard(g_lock);
        const Timer& t = g_timer[ALARM];
        if (t.used) now = old_span(left(t), t.every);
    }
    return mem::put(at, now) ? 0 : EFAULT;
}

inline i64 set_interval(Thread& self, u64 which, u64 next_at, u64 old_at) {
    if (which > 2) return EINVAL;
    OldSpan s{};
    if (next_at && !mem::get(next_at, &s)) return EFAULT;
    if (s.every_seconds < 0 || s.first_seconds < 0 || s.every_micros < 0 || s.first_micros < 0 || s.every_micros >= 1000000 || s.first_micros >= 1000000) return EINVAL;
    if (which != 0) return s.first_seconds || s.first_micros ? EOPNOTSUPP : old_at && !mem::put(old_at, OldSpan{}) ? EFAULT : 0;
    auto ns = [](i64 seconds, i64 micros) { return seconds > 1ll << 33 ? NEVER / 2 : static_cast<u64>(seconds) * sysinfo::SECOND + static_cast<u64>(micros) * 1000; };
    u64 every_before = 0;
    const u64 before = set_alarm(self, ns(s.first_seconds, s.first_micros), ns(s.every_seconds, s.every_micros), &every_before);
    return old_at && !mem::put(old_at, old_span(before, every_before)) ? EFAULT : 0;
}

}
