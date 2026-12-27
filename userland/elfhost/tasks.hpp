#pragma once
#include "files.hpp"

namespace lx {

constexpr u32 MAX_THREADS = userabi::MAX_LIVE_THREADS;
constexpr u32 MAX_CHILDREN = 64;
constexpr u32 FIRST_CHILD = 0x100000;
constexpr u32 LAST_CHILD = 0x3FFFFF;
constexpr u32 PIDS_EACH = 64;
constexpr u64 HOST_STACK = 64 * 1024;
constexpr u32 FLOATING_BYTES = 512;
constexpr u32 UPPER_BYTES = 256;
constexpr u32 UPPER_AT = 576;
constexpr u32 UPPER_FEATURE = 4;

struct UpperState {
    alignas(64) u8 bytes[UPPER_AT + UPPER_BYTES];
};

inline bool g_has_upper;

inline void keep_upper(u8* to) {
    if (!g_has_upper) return;
    UpperState s;
    __builtin_memset(&s, 0, sizeof(s));
    asm volatile("xsave64 (%0)" : : "r"(s.bytes), "a"(UPPER_FEATURE), "d"(0) : "memory");
    __builtin_memcpy(to, s.bytes + UPPER_AT, UPPER_BYTES);
}

inline void wear_upper(const u8* from) {
    if (!g_has_upper) return;
    UpperState s;
    __builtin_memset(&s, 0, sizeof(s));
    const u32 modes = 0x1F80;
    __builtin_memcpy(s.bytes + 24, &modes, sizeof(modes));
    s.bytes[FLOATING_BYTES] = UPPER_FEATURE;
    __builtin_memcpy(s.bytes + UPPER_AT, from, UPPER_BYTES);
    asm volatile("xrstor64 (%0)" : : "r"(s.bytes), "a"(UPPER_FEATURE), "d"(0) : "memory");
}
constexpr u64 MS = 1000000;
constexpr u64 NEVER = ~0ull;
constexpr i64 SIGNAL_STATUS = 256;
constexpr i64 KILLED_STATUS = -512;

struct SignalNote {
    i32 code;
    i32 pid;
    i32 status;
    u64 address;
};

struct Waiter {
    u64 address;
    u32 bits;
    volatile u32 woken;
    Waiter* next;
};

enum class Life : u32 { Free, Live, Gone };
enum class Asleep : u32 { No, OnHandles, OnFutex };

struct Thread {
    alignas(16) trapabi::Record record;
    alignas(16) u8 start_floating[FLOATING_BYTES];
    u8 start_upper[UPPER_BYTES];
    u8* floating;
    volatile u32 life;
    volatile u32 started;
    volatile u32 asleep;
    volatile u32 kicks;
    volatile u64 pending;
    u64 mask;
    u64 mask_after;
    bool restore_mask;
    bool parent_side;
    u32 tid;
    u32 native;
    u64 stack;
    u64 fs;
    u64 gs;
    u64 clear_tid;
    u64 set_parent;
    u64 set_child;
    u64 robust;
    AltStack alternate;
    Process* process;
    Waiter waiter;
    SignalNote note[SIGNALS + 1];
    char name[16];
};

struct Spent {
    u64 user;
    u64 kernel;

    void add(const Spent& more) {
        user += more.user;
        kernel += more.kernel;
    }
};

struct Child {
    u32 pid;
    u32 group;
    u64 handle;
    u64 wire;
    bool ended;
    bool told;
    u32 signal;
    i64 status;
    Spent below{};
};

namespace tty {
inline u64 watched(handleabi::WaitEntry* wanted, u32 count, u64* look_at);
inline void look(Thread& t);
inline bool settled(u32 pid);
inline bool present();
}

enum class Say : u32 { Signal = 1, Group, Ready, Spent };

struct Word {
    Say what;
    u32 value;
    i32 pid;
    lx::Spent spent{};
};

namespace timers {
inline u64 next();
inline void fire(Thread& self);
}

namespace task {

inline constinit Process g_process{};
inline constinit Thread g_thread[MAX_THREADS]{};
inline constinit Lock g_threads_lock{};
inline constinit Lock g_signals_lock{};
inline volatile u64 g_pending = 0;
inline SignalNote g_note[SIGNALS + 1];
inline volatile u32 g_live = 0;
inline volatile i64 g_leader_status = 0;
inline volatile u32 g_replaced = 0;
inline Thread* g_replacer = nullptr;
inline Thread* g_leader = &g_thread[0];
inline u64 g_wire = 0;
inline u64 g_kick[2];
inline constinit Child g_child[MAX_CHILDREN]{};
inline constinit Lock g_children_lock{};
inline u32 g_next_child = FIRST_CHILD;

constexpr u32 STAY = 0, REPLACING = 1, REPLACED = 2;
constexpr u64 PATIENCE_NS = 20000000;
constexpr u64 ATTENTION_MS = 50;
constexpr u64 GLANCE_MS = 2;

constexpr u32 WOKEN = 1, NUDGED = 2;
constexpr u64 bit(u32 signal) { return 1ull << (signal - 1); }
constexpr u64 UNBLOCKABLE = bit(SIGKILL) | bit(SIGSTOP);

constexpr bool ignored_by_default(u32 s) { return s == SIGCHLD || s == SIGURG || s == SIGWINCH || (s >= SIGCONT && s <= SIGTTOU); }

inline Action action_of(Process& p, u32 signal) {
    Guard guard(p.lock);
    return p.action[signal];
}

inline bool is_ignored(Process& p, u32 signal) {
    u64 handler = action_of(p, signal).handler;
    return handler == SIG_IGN || (handler == SIG_DFL && ignored_by_default(signal));
}

inline u64 deliverable(const Thread& t) { return (__atomic_load_n(&t.pending, __ATOMIC_SEQ_CST) | __atomic_load_n(&g_pending, __ATOMIC_SEQ_CST)) & ~t.mask; }

constexpr u64 KEY_SIGNALS = bit(SIGINT) | bit(SIGQUIT) | bit(SIGTSTP);

inline void kick(Thread& t) {
    u32 how = __atomic_load_n(&t.asleep, __ATOMIC_SEQ_CST);
    if (how == static_cast<u32>(Asleep::OnFutex)) {
        u32 calm = 0;
        if (__atomic_compare_exchange_n(&t.waiter.woken, &calm, NUDGED, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) os::futex_wake(&t.waiter.woken);
    }
    if (how != static_cast<u32>(Asleep::OnHandles)) return;
    __atomic_add_fetch(&t.kicks, 1u, __ATOMIC_SEQ_CST);
    u8 one = 1;
    while (os::file_write(g_kick[1], 0, &one, 1) == handleabi::ERR_AGAIN) os::yield();
}

inline void settle_kicks(Thread& t) {
    u32 owed = __atomic_exchange_n(&t.kicks, 0u, __ATOMIC_SEQ_CST);
    u8 byte;
    while (owed) {
        i64 n = os::file_read(g_kick[0], 0, &byte, 1);
        if (n == 1) --owed;
        else if (n == handleabi::ERR_AGAIN) os::yield();
        else return;
    }
}

inline void raise_on(Thread& t, u32 signal, const SignalNote& note) {
    if (is_ignored(*t.process, signal) && !(t.mask & bit(signal))) return;
    {
        Guard guard(g_signals_lock);
        if (t.pending & bit(signal)) return;
        t.note[signal] = note;
        __atomic_or_fetch(&t.pending, bit(signal), __ATOMIC_SEQ_CST);
    }
    kick(t);
}

inline void raise_for_process(Thread& self, u32 signal, const SignalNote& note) {
    if (!(self.mask & bit(signal))) return raise_on(self, signal, note);
    Guard threads(g_threads_lock);
    for (Thread& t : g_thread) {
        if (__atomic_load_n(&t.life, __ATOMIC_ACQUIRE) != static_cast<u32>(Life::Live) || (t.mask & bit(signal))) continue;
        return raise_on(t, signal, note);
    }
    Guard guard(g_signals_lock);
    if (g_pending & bit(signal)) return;
    g_note[signal] = note;
    __atomic_or_fetch(&g_pending, bit(signal), __ATOMIC_SEQ_CST);
}

inline bool take_signal(Thread& t, u64 among, u32* signal, SignalNote* note) {
    Guard guard(g_signals_lock);
    u64 own = t.pending & among;
    u64 shared = g_pending & among;
    if (!(own | shared)) return false;
    u32 s = static_cast<u32>(__builtin_ctzll(own | shared)) + 1;
    if (own & bit(s)) {
        *note = t.note[s];
        __atomic_and_fetch(&t.pending, ~bit(s), __ATOMIC_SEQ_CST);
    } else {
        *note = g_note[s];
        __atomic_and_fetch(&g_pending, ~bit(s), __ATOMIC_SEQ_CST);
    }
    *signal = s;
    return true;
}

inline void notice_children(Thread& t) {
    if (is_ignored(*t.process, SIGCHLD)) return;
    SignalNote note{};
    bool found = false;
    {
        Guard guard(g_children_lock);
        for (Child& c : g_child) {
            if (!c.pid || c.told) continue;
            i64 status = 0;
            if (!c.ended && os::process_status(c.handle, &status) != 0) continue;
            c.told = found = true;
            note.pid = static_cast<i32>(c.pid);
            note.code = CLD_EXITED;
            break;
        }
    }
    if (found) raise_for_process(t, SIGCHLD, note);
}

struct Heard {
    u64 signals = 0;
    i32 pid[SIGNALS + 1];
};

inline bool hear(u64* wire, Child* child, Heard* heard) {
    while (*wire) {
        Word w{};
        const i64 n = os::channel_recv(*wire, &w, sizeof(w), nullptr, 0, false);
        if (n == handleabi::ERR_AGAIN) return true;
        if (n < 0) {
            os::handle_close(*wire);
            *wire = 0;
            return false;
        }
        if (static_cast<u64>(n) != sizeof(w)) continue;
        if (w.what == Say::Signal && w.value && w.value <= SIGNALS) {
            heard->signals |= bit(w.value);
            heard->pid[w.value] = w.pid;
        } else if (w.what == Say::Group && !child) {
            __atomic_store_n(&g_process.group, w.value, __ATOMIC_RELEASE);
        } else if (w.what == Say::Spent && child) {
            child->below = w.spent;
        }
    }
    return true;
}

inline bool has_family() {
    if (__atomic_load_n(&g_wire, __ATOMIC_RELAXED)) return true;
    for (const Child& c : g_child)
        if (__atomic_load_n(&c.wire, __ATOMIC_RELAXED)) return true;
    return false;
}

inline void answer_calls(Thread& t, Heard& heard) {
    while (heard.signals) {
        const u32 signal = static_cast<u32>(__builtin_ctzll(heard.signals)) + 1;
        heard.signals &= heard.signals - 1;
        raise_for_process(t, signal, SignalNote{ SI_USER, heard.pid[signal], 0, 0 });
    }
}

inline void family(Thread& t) {
    if (!has_family()) return;
    Heard heard;
    {
        Guard guard(g_children_lock);
        if (g_wire && !hear(&g_wire, nullptr, &heard)) g_process.parent = 1;
        for (Child& c : g_child)
            if (c.wire) (void)hear(&c.wire, &c, &heard);
    }
    answer_calls(t, heard);
}

inline constinit volatile bool g_key_is_near = false;

inline void attend(Thread& t) {
    static volatile u64 looked = 0;
    const bool keys = tty::present();
    timers::fire(t);
    if (!keys && !has_family()) return;
    const u64 now = os::clock_ns();
    const bool open = keys && !(t.mask & KEY_SIGNALS);
    const bool near = open && __atomic_exchange_n(&g_key_is_near, false, __ATOMIC_RELAXED);
    if (!near && now - __atomic_load_n(&looked, __ATOMIC_RELAXED) < PATIENCE_NS) return;
    __atomic_store_n(&looked, now, __ATOMIC_RELAXED);
    if (open) tty::look(t);
    family(t);
}

inline bool struck_at_the_end(Thread& t) {
    if (!tty::present() || (t.mask & KEY_SIGNALS)) return false;
    (void)tty::settled(t.process->pid);
    tty::look(t);
    return (deliverable(t) & KEY_SIGNALS) != 0;
}

inline bool replaced() { return __atomic_load_n(&g_replaced, __ATOMIC_ACQUIRE) == REPLACED; }

inline u32 child_entries(Thread& t, handleabi::WaitEntry* out, u32 room) {
    const bool unwanted = is_ignored(*t.process, SIGCHLD);
    u32 n = 0;
    Guard guard(g_children_lock);
    if (g_wire && n < room) out[n++] = { g_wire, handleabi::WAIT_READABLE, 0 };
    for (const Child& c : g_child) {
        if (!c.pid || c.ended || n >= room) continue;
        if (c.wire) out[n++] = { c.wire, handleabi::WAIT_READABLE, 0 };
        else if (!c.told && !unwanted) out[n++] = { c.handle, handleabi::WAIT_READABLE, 0 };
    }
    return n;
}

inline u64 ms_until(u64 deadline) {
    if (deadline == NEVER) return handleabi::WAIT_FOREVER;
    u64 now = os::clock_ns();
    return now >= deadline ? 0 : (deadline - now + MS - 1) / MS;
}

inline i64 block(Thread& t, handleabi::WaitEntry* wanted, u32 count, u64 deadline) {
    handleabi::WaitEntry entry[handleabi::MAX_WAIT_ENTRIES];
    if (count + 1 > handleabi::MAX_WAIT_ENTRIES) return ENOMEM;
    for (;;) {
        for (u32 i = 0; i < count; ++i) entry[i] = { wanted[i].handle, wanted[i].want, 0 };
        entry[count] = { g_kick[0], handleabi::WAIT_READABLE, 0 };
        family(t);
        notice_children(t);
        timers::fire(t);
        tty::look(t);
        u64 look_at = NEVER;
        const u64 keys = count + 2 <= handleabi::MAX_WAIT_ENTRIES ? tty::watched(entry, count, &look_at) : 0;
        if (keys) entry[count + 1] = { keys, handleabi::WAIT_READABLE | handleabi::WAIT_HANGUP, 0 };
        u32 extra = keys ? 1 : 0;
        extra += child_entries(t, entry + count + 1 + extra, handleabi::MAX_WAIT_ENTRIES - count - 1 - extra);
        __atomic_store_n(&t.asleep, static_cast<u32>(Asleep::OnHandles), __ATOMIC_SEQ_CST);
        i64 r = 0;
        bool signalled = deliverable(t) != 0 || replaced();
        if (!signalled) r = os::handle_wait(entry, count + 1 + extra, ms_until(least(least(deadline, look_at), timers::next())));
        __atomic_store_n(&t.asleep, static_cast<u32>(Asleep::No), __ATOMIC_SEQ_CST);
        settle_kicks(t);
        if (signalled) return EINTR;
        if (r < 0 && r != handleabi::ERR_TIMEDOUT) return fs::error_of(r);
        u32 ready = 0;
        for (u32 i = 0; i < count; ++i) {
            wanted[i].got = entry[i].got;
            if (entry[i].got) ++ready;
        }
        if (ready) return ready;
        family(t);
        notice_children(t);
        timers::fire(t);
        if (deliverable(t) || replaced()) return EINTR;
        if (deadline != NEVER && os::clock_ns() >= deadline) return 0;
        if (entry[count].got) os::yield();
    }
}

inline constinit Lock g_futex_lock{};
inline Waiter* g_waiters = nullptr;

inline void enqueue(Waiter* w) {
    Waiter** at = &g_waiters;
    while (*at) at = &(*at)->next;
    w->next = nullptr;
    *at = w;
}

inline bool dequeue(Waiter* w) {
    for (Waiter** at = &g_waiters; *at; at = &(*at)->next) {
        if (*at != w) continue;
        *at = w->next;
        return true;
    }
    return false;
}

inline i64 futex_wait(Thread& t, u64 address, u32 expected, u32 bits, u64 deadline) {
    if (address & 3) return EINVAL;
    if (bits == 0) return EINVAL;
    const bool across = mem::is_shared(address);
    Waiter& w = t.waiter;
    {
        Guard guard(g_futex_lock);
        if (!mem::readable(address, 4)) return EFAULT;
        if (__atomic_load_n(reinterpret_cast<const u32*>(address), __ATOMIC_SEQ_CST) != expected) return EAGAIN;
        w.address = address;
        w.bits = bits;
        __atomic_store_n(&w.woken, 0u, __ATOMIC_RELEASE);
        enqueue(&w);
    }
    __atomic_store_n(&t.asleep, static_cast<u32>(Asleep::OnFutex), __ATOMIC_SEQ_CST);
    i64 result = 0;
    for (;;) {
        u32 state = NUDGED;
        if (!__atomic_compare_exchange_n(&w.woken, &state, 0u, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST) && state == WOKEN) break;
        attend(t);
        u64 ms = ms_until(deadline);
        result = deliverable(t) || replaced() ? RESTART : ms == 0 ? ETIMEDOUT : 0;
        if (result) break;
        if (across) {
            u32 now = expected;
            (void)mem::get(address, &now);
            if (now != expected) break;
            ms = least(ms, GLANCE_MS);
        }
        if (tty::present() || has_family()) ms = least(ms, ATTENTION_MS);
        os::futex_wait(&w.woken, 0, least(ms, ms_until(timers::next())));
    }
    __atomic_store_n(&t.asleep, static_cast<u32>(Asleep::No), __ATOMIC_SEQ_CST);
    Guard guard(g_futex_lock);
    return dequeue(&w) ? result : 0;
}

inline i64 futex_wake(u64 address, u32 count, u32 bits) {
    if (address & 3) return EINVAL;
    if (bits == 0) return EINVAL;
    u32 woken = 0;
    volatile u32* word = nullptr;
    {
        Guard guard(g_futex_lock);
        for (Waiter** at = &g_waiters; *at && woken < count;) {
            Waiter* w = *at;
            if (w->address != address || !(w->bits & bits)) {
                at = &w->next;
                continue;
            }
            *at = w->next;
            word = &w->woken;
            __atomic_store_n(&w->woken, WOKEN, __ATOMIC_RELEASE);
            ++woken;
        }
    }
    if (word) os::futex_wake(word);
    return woken;
}

inline i64 futex_requeue(u64 from, u32 wake, u64 to, u32 move, bool compare, u32 expected) {
    if ((from | to) & 3) return EINVAL;
    u32 woken = 0, moved = 0;
    volatile u32* word = nullptr;
    {
        Guard guard(g_futex_lock);
        if (compare) {
            if (!mem::readable(from, 4)) return EFAULT;
            if (__atomic_load_n(reinterpret_cast<const u32*>(from), __ATOMIC_SEQ_CST) != expected) return EAGAIN;
        }
        for (Waiter** at = &g_waiters; *at;) {
            Waiter* w = *at;
            if (w->address == from && woken < wake) {
                *at = w->next;
                word = &w->woken;
                __atomic_store_n(&w->woken, WOKEN, __ATOMIC_RELEASE);
                ++woken;
                continue;
            }
            if (w->address == from && moved < move) {
                w->address = to;
                ++moved;
            }
            at = &w->next;
        }
    }
    if (word) os::futex_wake(word);
    return woken + (compare ? moved : 0);
}

inline void release_robust(Thread& t) {
    u64 head = t.robust;
    if (!head) return;
    u64 next = 0, offset = 0, waiting = 0;
    const u64 word = mem::word_bytes();
    if (!mem::get_word(head, &next) || !mem::get_word(head + word, &offset) || !mem::get_word(head + 2 * word, &waiting)) return;
    if (mem::g.narrow) offset = static_cast<u64>(static_cast<i64>(static_cast<i32>(offset)));
    auto settle = [&](u64 entry) {
        const u64 owned = (entry & ~1ull) + offset;
        if ((owned & 3) || !mem::writable(owned, 4)) return;
        u32* at = reinterpret_cast<u32*>(owned);
        u32 seen = __atomic_load_n(at, __ATOMIC_SEQ_CST);
        while ((seen & FUTEX_TID_MASK) == t.tid) {
            if (__atomic_compare_exchange_n(at, &seen, (seen & FUTEX_WAITERS) | FUTEX_OWNER_DIED, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
                futex_wake(owned, 1, ~0u);
                return;
            }
        }
    };
    for (u32 steps = 0; next != head && steps < 2048; ++steps) {
        u64 entry = next;
        if (!mem::get_word(entry & ~1ull, &next)) return;
        if (entry != waiting) settle(entry);
    }
    if (waiting) settle(waiting);
}

inline Spent g_waited{};

inline Spent spent_by(u64 process) {
    userabi::UsageRecord u{};
    return os::process_usage(process, &u) == 0 ? Spent{ u.user_ns, u.kernel_ns } : Spent{};
}

inline Spent spent_here() {
    userabi::UsageRecord u{};
    return os::process_usage(0, &u) == 0 ? Spent{ u.thread_user_ns, u.thread_kernel_ns } : Spent{};
}

inline Spent spent_waited() {
    return { __atomic_load_n(&g_waited.user, __ATOMIC_RELAXED), __atomic_load_n(&g_waited.kernel, __ATOMIC_RELAXED) };
}

[[noreturn]] inline void leave_process(i64 status) {
    (void)tty::settled(g_process.pid);
    snd::finish(status >= SIGNAL_STATUS);
    fs::bury_all();
    const Word w{ Say::Spent, 0, 0, spent_waited() };
    if (g_wire && (w.spent.user || w.spent.kernel)) (void)os::channel_send(g_wire, &w, sizeof(w), nullptr, 0);
    os::exit(status);
}

inline void reap_threads() {
    for (Thread& t : g_thread) {
        if (__atomic_load_n(&t.life, __ATOMIC_ACQUIRE) != static_cast<u32>(Life::Gone) || &t == &g_thread[0]) continue;
        os::thread_join(t.native);
        __atomic_store_n(&t.life, static_cast<u32>(Life::Free), __ATOMIC_RELEASE);
    }
}

[[noreturn]] inline void leave_thread(Thread& t, i32 status) {
    release_robust(t);
    if (t.clear_tid && mem::put(t.clear_tid, 0u)) futex_wake(t.clear_tid, 1, ~0u);
    if (&t == g_leader) g_leader_status = status & 0xFF;
    if (__atomic_sub_fetch(&g_live, 1u, __ATOMIC_ACQ_REL) == 0) leave_process(g_leader_status);
    __atomic_store_n(&t.life, static_cast<u32>(Life::Gone), __ATOMIC_RELEASE);
    os::thread_exit();
}

inline u64& local_base(Thread& t) { return mem::g.narrow ? t.gs : t.fs; }

inline i64 wear_bases(const Thread& t) {
    if (mem::g.narrow) return os::set_narrow(t.gs);
    const i64 e = os::set_fs(t.fs);
    return e || !t.gs ? e : os::set_gs(t.gs);
}

inline void thread_begin(u64 argument) {
    Thread& t = *reinterpret_cast<Thread*>(argument);
    t.tid = t.native = os::thread_id();
    if (t.set_parent) (void)mem::put(t.set_parent, t.tid);
    if (t.set_child) (void)mem::put(t.set_child, t.tid);
    wear_bases(t);
    __atomic_store_n(&t.started, 1u, __ATOMIC_RELEASE);
    os::futex_wake(&t.started);
    wear_upper(t.start_upper);
    os::enter(&t.record, t.start_floating);
}

inline i64 new_thread(Thread& parent, const CloneArgs& c) {
    if ((c.flags & CLONE_THREAD_NEEDS) != CLONE_THREAD_NEEDS || (c.flags & ~CLONE_THREAD_KNOWN) || c.stack == 0) return EINVAL;
    if (parent.process != &g_process) return EAGAIN;
    Thread* t = nullptr;
    {
        Guard guard(g_threads_lock);
        reap_threads();
        for (Thread& slot : g_thread) {
            if (__atomic_load_n(&slot.life, __ATOMIC_ACQUIRE) != static_cast<u32>(Life::Free)) continue;
            t = &slot;
            break;
        }
        if (!t) return EAGAIN;
        if (!t->stack) {
            i64 at = os::memory_map(0, HOST_STACK / PAGE, PROT_READ | PROT_WRITE);
            if (at <= 0) return EAGAIN;
            t->stack = static_cast<u64>(at) + HOST_STACK;
        }
        u64 stack = t->stack;
        __builtin_memset(static_cast<void*>(t), 0, sizeof(Thread));
        t->stack = stack;
        t->record = parent.record;
        t->record.rax = 0;
        t->record.rsp = c.stack + c.stack_bytes;
        __builtin_memcpy(t->start_floating, parent.floating, FLOATING_BYTES);
        keep_upper(t->start_upper);
        t->mask = parent.mask;
        t->process = &g_process;
        t->fs = parent.fs;
        t->gs = parent.gs;
        if (c.flags & CLONE_SETTLS) local_base(*t) = c.tls;
        t->alternate.flags = SS_DISABLE;
        t->clear_tid = (c.flags & CLONE_CHILD_CLEARTID) ? c.child_tid : 0;
        t->set_child = (c.flags & CLONE_CHILD_SETTID) ? c.child_tid : 0;
        t->set_parent = (c.flags & CLONE_PARENT_SETTID) ? c.parent_tid : 0;
        __builtin_memcpy(t->name, parent.name, sizeof(t->name));
        __atomic_add_fetch(&g_live, 1u, __ATOMIC_ACQ_REL);
        __atomic_store_n(&t->life, static_cast<u32>(Life::Live), __ATOMIC_RELEASE);
        i64 made = os::thread_create(&thread_begin, t->stack, reinterpret_cast<u64>(t));
        if (made <= 0) {
            __atomic_sub_fetch(&g_live, 1u, __ATOMIC_ACQ_REL);
            __atomic_store_n(&t->life, static_cast<u32>(Life::Free), __ATOMIC_RELEASE);
            return EAGAIN;
        }
        while (!__atomic_load_n(&t->started, __ATOMIC_ACQUIRE)) os::futex_wait(&t->started, 0, NEVER);
        return static_cast<i64>(made);
    }
}

struct Borrowed {
    Lock lock;
    Thread* thread;
    Process process;
    trapabi::Record record;
    u8 floating[FLOATING_BYTES];
    u8 upper[UPPER_BYTES];
    u64 mask;
    u64 fs;
    u64 gs;
    AltStack alternate;
    u32 pid;
};

inline constinit Borrowed g_borrowed{};

inline bool is_child(const Thread& t) { return t.process == &g_borrowed.process; }

inline Child* free_child() {
    for (Child& c : g_child)
        if (!c.pid) return &c;
    return nullptr;
}

inline void seed_pids(u32 native) {
    constexpr u32 SPAN = LAST_CHILD - FIRST_CHILD + 1;
    g_next_child = FIRST_CHILD + static_cast<u32>(static_cast<u64>(native) * PIDS_EACH % SPAN);
}

inline u32 next_pid() {
    u32 pid = g_next_child;
    g_next_child = pid == LAST_CHILD ? FIRST_CHILD : pid + 1;
    return pid;
}

inline i64 borrow(Thread& t, const CloneArgs& c) {
    if ((c.flags & ~CLONE_CHILD_KNOWN) || c.exit_signal > SIGNALS) return EINVAL;
    if (is_child(t)) return EAGAIN;
    Borrowed& b = g_borrowed;
    b.lock.take();
    {
        Guard guard(g_children_lock);
        if (!free_child()) {
            b.lock.give();
            return EAGAIN;
        }
        b.pid = next_pid();
    }
    b.thread = &t;
    b.record = t.record;
    __builtin_memcpy(b.floating, t.floating, FLOATING_BYTES);
    keep_upper(b.upper);
    b.mask = t.mask;
    b.fs = t.fs;
    b.gs = t.gs;
    b.alternate = t.alternate;
    {
        Guard guard(g_process.lock);
        __builtin_memcpy(b.process.fd, g_process.fd, sizeof(g_process.fd));
        __builtin_memcpy(b.process.action, g_process.action, sizeof(g_process.action));
        b.process.cwd = g_process.cwd;
        b.process.umask = g_process.umask;
        b.process.fd_limit = g_process.fd_limit;
        b.process.pid = b.pid;
        b.process.parent = g_process.pid;
        b.process.group = g_process.group;
        b.process.session = g_process.session;
        for (const Descriptor& d : b.process.fd)
            if (d.open) fs::keep(&fs::g_files[d.file]);
    }
    if (c.flags & CLONE_CLEAR_SIGHAND) {
        for (Action& a : b.process.action)
            if (a.handler != SIG_IGN) a = Action{};
    }
    if (c.flags & CLONE_PARENT_SETTID) (void)mem::put(c.parent_tid, b.pid);
    if (c.flags & CLONE_CHILD_SETTID) (void)mem::put(c.child_tid, b.pid);
    if (c.flags & CLONE_SETTLS) {
        local_base(t) = c.tls;
        wear_bases(t);
    }
    t.process = &b.process;
    if (c.stack) t.record.rsp = c.stack + c.stack_bytes;
    return 0;
}

inline void drop_borrowed() {
    for (u32 i = 0; i < MAX_FDS; ++i)
        if (g_borrowed.process.fd[i].open) (void)fs::close_fd(g_borrowed.process, i);
}

inline void give_back(Thread& t, u64 handle, u64 wire, i64 status) {
    Borrowed& b = g_borrowed;
    drop_borrowed();
    {
        Guard guard(g_children_lock);
        Child* c = free_child();
        *c = Child{ b.pid, b.process.group, handle, wire, handle == 0, false, 0, status };
    }
    t.process = &g_process;
    t.record = b.record;
    t.record.rax = b.pid;
    __builtin_memcpy(t.floating, b.floating, FLOATING_BYTES);
    wear_upper(b.upper);
    t.mask = b.mask;
    t.alternate = b.alternate;
    if (t.fs != b.fs || t.gs != b.gs) {
        t.fs = b.fs;
        t.gs = b.gs;
        wear_bases(t);
    }
    b.thread = nullptr;
    b.lock.give();
}

inline bool leave_borrowed(Thread& t, i64 status) {
    if (!is_child(t)) return false;
    give_back(t, 0, 0, status);
    return true;
}

struct Ended {
    u32 pid;
    u32 signal;
    i32 code;
    Spent spent{};
};

inline Ended outcome(const Child& c) {
    if (c.status == KILLED_STATUS) return { c.pid, c.signal ? c.signal : SIGKILL, 0 };
    if (c.status > SIGNAL_STATUS && c.status <= SIGNAL_STATUS + static_cast<i64>(SIGNALS)) return { c.pid, static_cast<u32>(c.status - SIGNAL_STATUS), 0 };
    if (c.status < 0 && c.status > -SIGNAL_STATUS) return { c.pid, SIGSEGV, 0 };
    return { c.pid, 0, static_cast<i32>(c.status & 0xFF) };
}

inline void leave_if_replaced(Thread& t) {
    if (!replaced() || &t == g_replacer) return;
    if (is_child(t)) {
        drop_borrowed();
        g_borrowed.thread = nullptr;
        g_borrowed.lock.give();
        t.process = &g_process;
    }
    __atomic_store_n(&t.life, static_cast<u32>(Life::Gone), __ATOMIC_RELEASE);
    __atomic_sub_fetch(&g_live, 1u, __ATOMIC_ACQ_REL);
    os::futex_wake(&g_live);
    os::thread_exit();
}

inline void stop_others(Thread& t) {
    g_replacer = &t;
    __atomic_store_n(&g_replaced, REPLACED, __ATOMIC_SEQ_CST);
    for (;;) {
        const u32 live = __atomic_load_n(&g_live, __ATOMIC_SEQ_CST);
        if (live <= 1) break;
        for (Thread& other : g_thread)
            if (&other != &t && __atomic_load_n(&other.life, __ATOMIC_ACQUIRE) == static_cast<u32>(Life::Live)) kick(other);
        os::futex_wait(&g_live, live, 5);
    }
    {
        Guard guard(g_threads_lock);
        reap_threads();
    }
    g_leader = &t;
    __atomic_store_n(&g_replaced, STAY, __ATOMIC_SEQ_CST);
}

constexpr i64 ANY_CHILD = -1;

inline bool is_wanted(const Child& c, i64 pid) {
    if (pid == ANY_CHILD) return true;
    if (pid > 0) return c.pid == static_cast<u32>(pid);
    return c.group == (pid == 0 ? g_process.group : static_cast<u32>(-pid));
}

inline i64 wait_child(Thread& t, i64 pid, bool now, bool keep, Ended* out) {
    if (is_child(t)) return ECHILD;
    for (;;) {
        handleabi::WaitEntry entry[handleabi::MAX_WAIT_ENTRIES - 1];
        u32 count = 0;
        bool any = false;
        Heard heard;
        out->pid = 0;
        {
            Guard guard(g_children_lock);
            for (Child& c : g_child) {
                if (!c.pid || !is_wanted(c, pid)) continue;
                any = true;
                if (!c.ended && os::process_status(c.handle, &c.status) == 0) c.ended = true;
                if (c.ended) {
                    if (c.wire) (void)hear(&c.wire, &c, &heard);
                    *out = outcome(c);
                    out->spent = c.handle ? spent_by(c.handle) : Spent{};
                    out->spent.add(c.below);
                    if (!keep) {
                        g_waited.add(out->spent);
                        if (c.handle) os::handle_close(c.handle);
                        if (c.wire) os::handle_close(c.wire);
                        c = Child{};
                    }
                    break;
                }
                if (count < handleabi::MAX_WAIT_ENTRIES - 1) entry[count++] = { c.wire ? c.wire : c.handle, handleabi::WAIT_READABLE, 0 };
            }
        }
        answer_calls(t, heard);
        if (out->pid) return out->pid;
        if (!any) return ECHILD;
        if (now) return 0;
        i64 r = block(t, entry, count, NEVER);
        if (r == EINTR) return RESTART;
        if (r < 0 && r != EBADF) return r;
    }
}

inline i64 tell_child(Child& c, u32 signal, u32 from) {
    if (signal == 0 || c.ended) return 0;
    if (signal != SIGKILL) {
        const Word w{ Say::Signal, signal, static_cast<i32>(from) };
        if (c.wire) (void)os::channel_send(c.wire, &w, sizeof(w), nullptr, 0);
        return 0;
    }
    i64 r = os::process_kill(c.handle);
    if (r == 0) c.signal = signal;
    return r == 0 || r == handleabi::ERR_CLOSED ? 0 : fs::error_of(r);
}

inline i64 kill_children(i64 pid, u32 signal, u32 from) {
    i64 answer = ESRCH;
    Guard guard(g_children_lock);
    for (Child& c : g_child) {
        if (!c.pid || !is_wanted(c, pid)) continue;
        const i64 r = tell_child(c, signal, from);
        if (answer != 0) answer = r;
    }
    return answer;
}

inline i64 tell_parent(u32 signal, u32 from) {
    Guard guard(g_children_lock);
    if (!g_wire) return ESRCH;
    const Word w{ Say::Signal, signal, static_cast<i32>(from) };
    return signal == 0 || os::channel_send(g_wire, &w, sizeof(w), nullptr, 0) != handleabi::ERR_CLOSED ? 0 : ESRCH;
}

inline i64 group_of(Process& p, i64 pid, bool session) {
    if (pid < 0) return ESRCH;
    if (pid == 0 || pid == static_cast<i64>(p.pid)) return session ? p.session : p.group;
    Guard guard(g_children_lock);
    for (const Child& c : g_child)
        if (c.pid == static_cast<u32>(pid)) return session ? p.session : c.group;
    return ESRCH;
}

inline i64 set_group(Thread& t, i64 pid, i64 group) {
    Process& p = *t.process;
    if (group < 0) return EINVAL;
    if (pid < 0) return ESRCH;
    if (pid == 0) pid = p.pid;
    if (group == 0) group = pid;
    if (pid == static_cast<i64>(p.pid)) {
        if (p.session == p.pid) return EPERM;
        tty::look(t);
        __atomic_store_n(&p.group, static_cast<u32>(group), __ATOMIC_RELEASE);
        return 0;
    }
    Guard guard(g_children_lock);
    for (Child& c : g_child) {
        if (c.pid != static_cast<u32>(pid)) continue;
        c.group = static_cast<u32>(group);
        const Word w{ Say::Group, c.group, 0 };
        if (c.wire && !c.ended) (void)os::channel_send(c.wire, &w, sizeof(w), nullptr, 0);
        return 0;
    }
    return ESRCH;
}

inline i64 new_session(Process& p) {
    if (p.group == p.pid) return EPERM;
    p.session = p.group = p.pid;
    return p.pid;
}

}

}
