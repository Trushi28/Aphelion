#pragma once
#include "tasks.hpp"

namespace lx::sig {

constexpr u32 XSTATE_MAGIC1 = 0x46505853;
constexpr u32 XSTATE_MAGIC2 = 0x46505845;
constexpr u32 XSTATE_HEADER = 64;
constexpr u32 SOFTWARE_AT = 464;
constexpr u64 RED_ZONE = 128;
constexpr u64 UC_XSTATE = 1;
constexpr u64 UC_SS = 2 | 4;
constexpr u64 MEMORY_KEYS = 1u << 9;
constexpr u64 RFLAGS_DIRECTION = 0x400;
constexpr u64 RFLAGS_KEPT = 0xCD5;

struct Software {
    u32 magic;
    u32 extended_bytes;
    u64 features;
    u32 state_bytes;
    u32 pad[7];
};
static_assert(sizeof(Software) == 48);

struct Extended {
    bool on;
    u32 bytes;
    u64 features;
};

inline Extended g_extended;

inline void measure_state() {
    u32 a = 1, b, c = 0, d;
    asm volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    if (!(c & (1u << 27))) return;
    u32 low, high;
    asm volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
    a = 0xD;
    c = 0;
    asm volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    g_extended = Extended{ true, b, ((static_cast<u64>(high) << 32) | low) & ~MEMORY_KEYS };
    g_has_upper = (g_extended.features & UPPER_FEATURE) != 0;
}

inline u64 state_bytes() { return g_extended.on ? g_extended.bytes + sizeof(u32) : FLOATING_BYTES; }

inline u64 frame_bytes() { return sizeof(SignalFrame) + state_bytes() + 64 + 16; }

inline void save_state(u8* to, const u8* floating) {
    if (!g_extended.on) {
        __builtin_memcpy(to, floating, FLOATING_BYTES);
        return;
    }
    __builtin_memset(to + FLOATING_BYTES, 0, XSTATE_HEADER);
    asm volatile("fxrstor64 (%0)" : : "r"(floating) : "memory");
    asm volatile("xsave64 (%0)" : : "r"(to), "a"(static_cast<u32>(g_extended.features)), "d"(static_cast<u32>(g_extended.features >> 32)) : "memory");
    Software software{ XSTATE_MAGIC1, g_extended.bytes + static_cast<u32>(sizeof(u32)), g_extended.features, g_extended.bytes, {} };
    __builtin_memcpy(to + SOFTWARE_AT, &software, sizeof(software));
    __builtin_memcpy(to + g_extended.bytes, &XSTATE_MAGIC2, sizeof(XSTATE_MAGIC2));
}

inline bool all_zero(const u8* p, u32 n) {
    u8 seen = 0;
    for (u32 i = 0; i < n; ++i) seen |= p[i];
    return seen == 0;
}

inline bool state_ok(const u8* from) {
    u32 control;
    __builtin_memcpy(&control, from + 24, sizeof(control));
    if (control & 0xFFFF0000u) return false;
    if (!g_extended.on) return true;
    Software software;
    __builtin_memcpy(&software, from + SOFTWARE_AT, sizeof(software));
    if (software.magic != XSTATE_MAGIC1) return true;
    u64 header[2];
    __builtin_memcpy(header, from + FLOATING_BYTES, sizeof(header));
    return (header[0] & ~g_extended.features) == 0 && header[1] == 0 && all_zero(from + FLOATING_BYTES + 16, 48);
}

inline void load_state(const u8* from, u8* floating) {
    Software software;
    __builtin_memcpy(&software, from + SOFTWARE_AT, sizeof(software));
    if (!g_extended.on || software.magic != XSTATE_MAGIC1) {
        __builtin_memcpy(floating, from, FLOATING_BYTES);
        return;
    }
    asm volatile("xrstor64 (%0)" : : "r"(from), "a"(static_cast<u32>(g_extended.features)), "d"(static_cast<u32>(g_extended.features >> 32)) : "memory");
    asm volatile("fxsave64 (%0)" : : "r"(floating) : "memory");
}

inline char* put_text(char* to, const char* text) {
    while (*text) *to++ = *text++;
    return to;
}

inline char* put_number(char* to, u64 value, u32 base) {
    char digits[24];
    u32 n = 0;
    do {
        digits[n++] = "0123456789abcdef"[value % base];
        value /= base;
    } while (value);
    while (n) *to++ = digits[--n];
    return to;
}

[[noreturn]] inline void die(Thread& t, u32 signal, const SignalNote& note) {
    char line[160];
    char* at = put_text(line, "[elfhost] stopped by signal ");
    at = put_number(at, signal, 10);
    at = put_text(at, " at 0x");
    at = put_number(at, t.record.rip, 16);
    if (signal == SIGSEGV || signal == SIGBUS) {
        at = put_text(at, ", address 0x");
        at = put_number(at, note.address, 16);
    }
    *at++ = '\n';
    constexpr u64 CRASHES = task::bit(SIGSEGV) | task::bit(SIGBUS) | task::bit(SIGFPE) | task::bit(SIGILL) | task::bit(SIGABRT) | task::bit(SIGTRAP);
    if (task::bit(signal) & CRASHES) os::console(line, static_cast<u64>(at - line));
    task::leave_process(SIGNAL_STATUS + signal);
}

inline bool on_alternate(const Thread& t, u64 rsp) { return !(t.alternate.flags & SS_DISABLE) && rsp > t.alternate.base && rsp - t.alternate.base <= t.alternate.bytes; }

inline u64 choose_stack(const Thread& t, const Action& a) {
    if ((a.flags & SA_ONSTACK) && !(t.alternate.flags & SS_DISABLE) && !on_alternate(t, t.record.rsp)) return t.alternate.base + t.alternate.bytes;
    return t.record.rsp - (mem::g.narrow ? 0 : RED_ZONE);
}

inline void fill_note(SigInfo* info, u32 signal, const SignalNote& note) {
    *info = SigInfo{};
    info->signal = static_cast<i32>(signal);
    info->code = note.code;
    if (signal == SIGSEGV || signal == SIGBUS || signal == SIGFPE || signal == SIGILL || signal == SIGTRAP) {
        if (note.code > 0) {
            info->address = note.address;
            return;
        }
    }
    if (note.code == SI_TIMER) {
        info->timer.id = note.pid;
        info->timer.missed = note.status;
        info->timer.value = note.address;
        return;
    }
    info->sender.pid = note.pid;
    info->sender.uid = USER_ID;
    info->sender.status = note.status;
}

inline u64 narrow_frame_bytes();
inline bool build_narrow_frame(Thread& t, u32 signal, const SignalNote& note, const Action& a);

inline bool build_frame(Thread& t, u32 signal, const SignalNote& note, const Action& a) {
    if (mem::g.narrow) return build_narrow_frame(t, signal, note, a);
    u64 top = choose_stack(t, a);
    u64 need = frame_bytes();
    if (top < need) return false;
    u64 floating = (top - state_bytes()) & ~63ull;
    u64 base = ((floating - sizeof(SignalFrame)) & ~15ull) - 8;
    if (!mem::writable(base, top - base)) return false;
    save_state(reinterpret_cast<u8*>(floating), t.floating);
    trapabi::Record& r = t.record;
    SignalFrame& f = *reinterpret_cast<SignalFrame*>(base);
    __builtin_memset(static_cast<void*>(&f), 0, sizeof(f));
    f.return_to = a.restorer;
    f.context.flags = UC_SS | (g_extended.on ? UC_XSTATE : 0);
    f.context.stack = t.alternate;
    if (on_alternate(t, r.rsp)) f.context.stack.flags = SS_ONSTACK;
    MachineContext& m = f.context.machine;
    m.r8 = r.r8;
    m.r9 = r.r9;
    m.r10 = r.r10;
    m.r11 = r.r11;
    m.r12 = r.r12;
    m.r13 = r.r13;
    m.r14 = r.r14;
    m.r15 = r.r15;
    m.rdi = r.rdi;
    m.rsi = r.rsi;
    m.rbp = r.rbp;
    m.rbx = r.rbx;
    m.rdx = r.rdx;
    m.rax = r.rax;
    m.rcx = r.rcx;
    m.rsp = r.rsp;
    m.rip = r.rip;
    m.rflags = r.rflags;
    m.cs = 0x33;
    m.ss = 0x2B;
    m.error = r.kind == trapabi::KIND_FAULT ? r.error : 0;
    m.vector = r.kind == trapabi::KIND_FAULT ? r.vector : 0;
    m.address = r.kind == trapabi::KIND_FAULT ? r.address : 0;
    m.old_mask = t.restore_mask ? t.mask_after : t.mask;
    m.floating = floating;
    f.context.mask = m.old_mask;
    fill_note(&f.info, signal, note);
    r.rdi = signal;
    r.rsi = reinterpret_cast<u64>(&f.info);
    r.rdx = reinterpret_cast<u64>(&f.context);
    r.rax = 0;
    r.rip = a.handler;
    r.rsp = base;
    r.rflags &= ~(RFLAGS_DIRECTION | 0x100);
    return true;
}

inline void deliver(Thread& t, bool syscall, u64 number) {
    trapabi::Record& r = t.record;
    const bool always = syscall && static_cast<i64>(r.rax) == RESTART_ALWAYS;
    bool restart = always || (syscall && static_cast<i64>(r.rax) == RESTART);
    for (;;) {
        task::notice_children(t);
        u32 signal = 0;
        SignalNote note{};
        if (!task::take_signal(t, ~t.mask, &signal, &note)) break;
        Action a = task::action_of(*t.process, signal);
        if (a.handler == SIG_IGN || (a.handler == SIG_DFL && task::ignored_by_default(signal))) continue;
        if (a.handler == SIG_DFL) {
            if (signal >= SIGSTOP && signal <= SIGTTOU) continue;
            if (task::is_child(t)) {
                (void)task::leave_borrowed(t, SIGNAL_STATUS + signal);
                return;
            }
            die(t, signal, note);
        }
        if (restart) {
            if (always || (a.flags & SA_RESTART)) {
                r.rax = number;
                r.rip -= trapabi::SYSCALL_BYTES;
            } else {
                r.rax = static_cast<u64>(EINTR);
            }
            restart = false;
        }
        if (!(a.flags & SA_RESTORER) || !build_frame(t, signal, note, a)) die(t, SIGSEGV, SignalNote{ SI_KERNEL, 0, 0, r.rsp });
        t.restore_mask = false;
        t.mask |= a.mask & ~task::UNBLOCKABLE;
        if (!(a.flags & SA_NODEFER)) t.mask |= task::bit(signal);
        if (a.flags & SA_RESETHAND) {
            Guard guard(t.process->lock);
            t.process->action[signal].handler = SIG_DFL;
        }
    }
    if (t.restore_mask) {
        t.mask = t.mask_after;
        t.restore_mask = false;
    }
    if (restart) {
        r.rax = number;
        r.rip -= trapabi::SYSCALL_BYTES;
    }
}

inline void keep_alternate(Thread& t, AltStack stack) {
    if (on_alternate(t, t.record.rsp) || !(stack.flags & SS_DISABLE || stack.bytes >= MINSIGSTKSZ)) return;
    stack.flags &= SS_DISABLE;
    t.alternate = stack;
}

inline bool come_back(Thread& t) {
    u64 at = t.record.rsp;
    Context c;
    if (!mem::get(at, &c)) return false;
    const MachineContext& m = c.machine;
    if (m.rip == 0 || m.rip >= userabi::USER_LIMIT) return false;
    if (m.floating) {
        if ((m.floating & 63) || !mem::readable(m.floating, state_bytes()) || !state_ok(reinterpret_cast<const u8*>(m.floating))) return false;
        load_state(reinterpret_cast<const u8*>(m.floating), t.floating);
    }
    trapabi::Record& r = t.record;
    r.r8 = m.r8;
    r.r9 = m.r9;
    r.r10 = m.r10;
    r.r11 = m.r11;
    r.r12 = m.r12;
    r.r13 = m.r13;
    r.r14 = m.r14;
    r.r15 = m.r15;
    r.rdi = m.rdi;
    r.rsi = m.rsi;
    r.rbp = m.rbp;
    r.rbx = m.rbx;
    r.rdx = m.rdx;
    r.rax = m.rax;
    r.rcx = m.rcx;
    r.rsp = m.rsp;
    r.rip = m.rip;
    r.rflags = (m.rflags & RFLAGS_KEPT) | trapabi::FLAGS_FORCED;
    t.mask = c.mask & ~task::UNBLOCKABLE;
    keep_alternate(t, c.stack);
    return true;
}

inline void force(Thread& t, u32 signal, const SignalNote& note) {
    Action a = task::action_of(*t.process, signal);
    bool blocked = (t.mask & task::bit(signal)) != 0;
    if (a.handler == SIG_DFL || a.handler == SIG_IGN || blocked) {
        if (task::is_child(t)) {
            (void)task::leave_borrowed(t, SIGNAL_STATUS + signal);
            return;
        }
        die(t, signal, note);
    }
    {
        Guard guard(task::g_signals_lock);
        t.note[signal] = note;
        __atomic_or_fetch(&t.pending, task::bit(signal), __ATOMIC_SEQ_CST);
    }
}

constexpr u64 INTERRUPT_BREAKPOINT = 0x1A;

inline u32 breakpoint_bytes(const trapabi::Record& r) {
    if (r.vector != 13 || r.error != INTERRUPT_BREAKPOINT) return 0;
    u8 first = 0;
    if (!mem::get(r.rip, &first)) return 0;
    return first == 0xCC ? 1 : 2;
}

inline void on_fault(Thread& t) {
    trapabi::Record& r = t.record;
    SignalNote note{ SI_KERNEL, 0, 0, 0 };
    u32 signal = SIGSEGV;
    switch (r.vector) {
        case 14: {
            mem::Fault f = mem::fault(r.address, r.error);
            if (f == mem::Fault::Settled) return;
            if (f == mem::Fault::NoMemory) {
                const char text[] = "[elfhost] out of memory\n";
                os::console(text, sizeof(text) - 1);
                task::leave_process(SIGNAL_STATUS + SIGKILL);
            }
            note.code = f == mem::Fault::NotMapped ? SEGV_MAPERR : SEGV_ACCERR;
            note.address = r.address;
            break;
        }
        case 0: signal = SIGFPE; note.code = FPE_INTDIV; note.address = r.rip; break;
        case 16:
        case 19: signal = SIGFPE; note.code = FPE_FLTINV; note.address = r.rip; break;
        case 6: signal = SIGILL; note.code = ILL_ILLOPN; note.address = r.rip; break;
        case 17: signal = SIGBUS; note.code = BUS_ADRALN; break;
        case 1: signal = SIGTRAP; note.code = TRAP_BRKPT; note.address = r.rip; break;
        default:
            if (u32 bytes = breakpoint_bytes(r)) {
                signal = SIGTRAP;
                r.rip += bytes;
            }
            break;
    }
    force(t, signal, note);
}

inline i64 set_action(Thread& t, u64 signal, u64 next, u64 old, u64 set_bytes) {
    if (set_bytes != 8 || signal == 0 || signal > SIGNALS) return EINVAL;
    if (next && (signal == SIGKILL || signal == SIGSTOP)) return EINVAL;
    Action a{};
    if (next && !mem::get(next, &a)) return EFAULT;
    Action before;
    {
        Guard guard(t.process->lock);
        before = t.process->action[signal];
        if (next) t.process->action[signal] = a;
    }
    if (next && signal == SIGINT && tty::settled(t.process->pid)) __atomic_store_n(&task::g_key_is_near, true, __ATOMIC_RELAXED);
    return old && !mem::put(old, before) ? EFAULT : 0;
}

inline i64 set_mask(Thread& t, u64 how, u64 next, u64 old, u64 set_bytes) {
    if (set_bytes != 8) return EINVAL;
    u64 before = t.mask;
    if (next) {
        u64 set = 0;
        if (!mem::get(next, &set)) return EFAULT;
        set &= ~task::UNBLOCKABLE;
        if (how > 2) return EINVAL;
        const u64 after = how == 0 ? before | set : how == 1 ? before & ~set : set;
        if ((after & ~before & task::KEY_SIGNALS) && task::deliverable(t)) return RESTART_ALWAYS;
        t.mask = after;
        if (before & ~after & task::KEY_SIGNALS) __atomic_store_n(&task::g_key_is_near, true, __ATOMIC_RELAXED);
    }
    return old && !mem::put(old, before) ? EFAULT : 0;
}

inline i64 set_alternate(Thread& t, u64 next, u64 old) {
    AltStack before = t.alternate;
    bool in_use = on_alternate(t, t.record.rsp);
    if (in_use) before.flags = SS_ONSTACK;
    if (next) {
        AltStack a;
        if (!mem::get(next, &a)) return EFAULT;
        if (in_use) return EPERM;
        if (a.flags & ~(SS_DISABLE | SS_ONSTACK)) return EINVAL;
        if (a.flags & SS_DISABLE) a = AltStack{ 0, SS_DISABLE, 0, 0 };
        else if (a.bytes < MINSIGSTKSZ) return ENOMEM;
        a.flags &= SS_DISABLE;
        t.alternate = a;
    }
    return old && !mem::put(old, before) ? EFAULT : 0;
}

inline i64 wait_for(Thread& t, u64 set_at, u64 info_at, u64 deadline, u64 set_bytes) {
    u64 set = 0;
    if (set_bytes != 8) return EINVAL;
    if (!mem::get(set_at, &set)) return EFAULT;
    set &= ~task::UNBLOCKABLE;
    u64 before = t.mask;
    for (;;) {
        task::notice_children(t);
        u32 signal = 0;
        SignalNote note{};
        if (task::take_signal(t, set, &signal, &note)) {
            if (info_at) {
                SigInfo info;
                fill_note(&info, signal, note);
                if (!mem::put(info_at, info)) return EFAULT;
            }
            return signal;
        }
        t.mask = before & ~set;
        i64 r = task::block(t, nullptr, 0, deadline);
        t.mask = before;
        if (r == 0) return EAGAIN;
        if (r == EINTR && !((t.pending | task::g_pending) & set)) return EINTR;
        if (r != EINTR) return r;
    }
}

inline i64 suspend(Thread& t, u64 mask) {
    t.mask_after = t.mask;
    t.restore_mask = true;
    t.mask = mask & ~task::UNBLOCKABLE;
    for (;;) {
        i64 r = task::block(t, nullptr, 0, NEVER);
        if (r != 0) return r;
    }
}

inline i64 send(Thread& t, i64 pid, u64 signal) {
    if (signal > SIGNALS) return EINVAL;
    const Process& p = *t.process;
    const u32 self = p.pid, wanted = static_cast<u32>(signal);
    const bool grouped = pid == 0 || pid < -1;
    const u32 group = pid == 0 ? p.group : static_cast<u32>(-pid);
    if (pid == static_cast<i64>(self) || (grouped && group == p.group)) {
        if (grouped) (void)task::kill_children(-static_cast<i64>(group), wanted, self);
        if (signal) task::raise_for_process(t, wanted, SignalNote{ SI_USER, static_cast<i32>(self), 0, 0 });
        return 0;
    }
    if (pid > 1 && pid == static_cast<i64>(p.parent) && !task::is_child(t)) return task::tell_parent(wanted, self);
    return task::kill_children(pid, wanted, self);
}

inline i64 send_thread(Thread& t, i64 group, i64 tid, u64 signal) {
    if (signal > SIGNALS || tid <= 0) return EINVAL;
    if (group >= 0 && group != static_cast<i64>(t.process->pid)) return ESRCH;
    SignalNote note{ SI_TKILL, static_cast<i32>(t.process->pid), 0, 0 };
    if (static_cast<u32>(tid) == t.tid || (task::is_child(t) && tid == static_cast<i64>(t.process->pid))) {
        if (signal) task::raise_on(t, static_cast<u32>(signal), note);
        return 0;
    }
    Guard guard(task::g_threads_lock);
    for (Thread& other : task::g_thread) {
        if (__atomic_load_n(&other.life, __ATOMIC_ACQUIRE) != static_cast<u32>(Life::Live) || other.tid != static_cast<u32>(tid)) continue;
        if (signal) task::raise_on(other, static_cast<u32>(signal), note);
        return 0;
    }
    return ESRCH;
}

}

#include "signals32.hpp"
