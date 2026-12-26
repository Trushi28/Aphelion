#pragma once
#include "files.hpp"

extern "C" void mach_signal_return();

namespace mach {

constexpr u8 SIGNAL_TO_LINUX[SIGNALS] = { 0, 1, 2, 3, 4, 5, 6, 16, 8, 9, 7, 11, 31, 13, 14, 15, 23, 19, 20, 18, 17, 21, 22, 29, 24, 25, 26, 27, 28, 30, 10, 12 };

inline i32 linux_signal(i32 s) { return s > 0 && s < SIGNALS ? SIGNAL_TO_LINUX[s] : -1; }
inline i32 darwin_signal(i32 s) {
    for (i32 i = 1; i < SIGNALS; ++i)
        if (SIGNAL_TO_LINUX[i] == s) return i;
    return s;
}
inline u64 linux_set(u32 set) {
    u64 out = 0;
    for (i32 i = 1; i < SIGNALS; ++i)
        if (set >> (i - 1) & 1) out |= 1ull << (SIGNAL_TO_LINUX[i] - 1);
    return out;
}
inline u32 darwin_set(u64 set) {
    u32 out = 0;
    for (i32 i = 1; i < SIGNALS; ++i)
        if (set >> (SIGNAL_TO_LINUX[i] - 1) & 1) out |= 1u << (i - 1);
    return out;
}

struct LinuxAction {
    u64 handler;
    u64 flags;
    u64 restorer;
    u64 mask;
};
struct LinuxStack {
    void* at;
    i32 flags;
    i32 pad;
    u64 bytes;
};
struct LinuxContext {
    u64 flags;
    void* link;
    LinuxStack stack;
    u64 r8, r9, r10, r11, r12, r13, r14, r15, rdi, rsi, rbp, rbx, rdx, rax, rcx, rsp, rip, rflags, segments, error, trap, old_mask, cr2;
    u8* floating;
    u64 reserved[8];
    u64 mask;
};
static_assert(__builtin_offsetof(LinuxContext, mask) == 296);

struct LinuxInfo {
    i32 signo, error, code, pad;
    union {
        struct {
            i32 pid;
            u32 uid;
            i32 status;
        } child;
        u64 address;
    };
    u64 rest[13];
};

inline constinit SigAction g_actions[SIGNALS] = {};
inline constinit Lock g_actions_lock{};

inline bool from_fault(i32 s) { return s == SIGILL || s == SIGTRAP || s == SIGFPE || s == SIGBUS || s == SIGSEGV || s == SIGSYS; }

inline i32 darwin_code(i32 s, i32 code) {
    if (code <= 0) return code == -6 ? 0x10007 : code == 0 ? 0x10001 : code;
    if (s != SIGFPE) return code;
    constexpr u8 to[] = { 0, 7, 8, 1, 2, 3, 4, 5, 6 };
    return code < static_cast<i32>(sizeof(to)) ? to[code] : code;
}

inline void on_signal(i32 number, LinuxInfo* info, LinuxContext* c) {
    i32 s = darwin_signal(number);
    if (s <= 0 || s >= SIGNALS) return;
    SigAction action;
    {
        action = g_actions[s];
        if (action.flags & SA_RESETHAND) g_actions[s].handler = 0;
    }
    if (action.handler < 2) return;
    Thread* t = self();
    i32 saved = t->error;
    if (!(action.flags & SA_SIGINFO)) {
        reinterpret_cast<void (*)(i32)>(action.handler)(s);
        t->error = saved;
        return;
    }
    SigInfo i{};
    i.signo = s;
    i.error = info->error;
    i.code = darwin_code(s, info->code);
    if (from_fault(s) && info->code > 0) {
        i.address = info->address;
    } else {
        i.pid = info->child.pid;
        i.uid = info->child.uid;
        if (s == SIGCHLD) i.status = info->child.status;
    }
    MachineState m{};
    m.trap = static_cast<u16>(c->trap);
    m.error = static_cast<u32>(c->error);
    m.fault_address = c->cr2;
    m.rax = c->rax; m.rbx = c->rbx; m.rcx = c->rcx; m.rdx = c->rdx; m.rdi = c->rdi; m.rsi = c->rsi; m.rbp = c->rbp; m.rsp = c->rsp;
    m.r8 = c->r8; m.r9 = c->r9; m.r10 = c->r10; m.r11 = c->r11; m.r12 = c->r12; m.r13 = c->r13; m.r14 = c->r14; m.r15 = c->r15;
    m.rip = c->rip; m.rflags = c->rflags;
    m.cs = c->segments & 0xFFFF;
    if (c->floating) memcpy(m.floating, c->floating, 416);
    Context x{};
    x.mask = darwin_set(c->mask);
    x.stack = { c->stack.at, c->stack.bytes, c->stack.flags & 2 ? SS_DISABLE : c->stack.flags & 1 ? SS_ONSTACK : 0, 0 };
    x.on_stack = (c->stack.flags & 1) != 0;
    x.machine_bytes = sizeof(MachineState);
    x.machine = &m;
    reinterpret_cast<void (*)(i32, SigInfo*, void*)>(action.handler)(s, &i, &x);
    c->rax = m.rax; c->rbx = m.rbx; c->rcx = m.rcx; c->rdx = m.rdx; c->rdi = m.rdi; c->rsi = m.rsi; c->rbp = m.rbp; c->rsp = m.rsp;
    c->r8 = m.r8; c->r9 = m.r9; c->r10 = m.r10; c->r11 = m.r11; c->r12 = m.r12; c->r13 = m.r13; c->r14 = m.r14; c->r15 = m.r15;
    c->rip = m.rip; c->rflags = m.rflags;
    if (c->floating) memcpy(c->floating, m.floating, 416);
    c->mask = linux_set(x.mask);
    t->error = saved;
}

inline i32 sigaction(i32 s, const SigAction* now, SigAction* old) {
    i32 number = linux_signal(s);
    if (number < 0 || (now && (s == SIGKILL || s == 17))) return static_cast<i32>(fail(EINVAL));
    Guard guard(g_actions_lock);
    LinuxAction was{};
    i64 e = lx::call(lx::SIGACTION, static_cast<u64>(number), 0, lx::at(&was), 8);
    if (e < 0) return static_cast<i32>(checked(e));
    SigAction before = was.handler == reinterpret_cast<u64>(&on_signal) ? g_actions[s] : SigAction{ was.handler, 0, 0 };
    if (now) {
        SigAction next = *now;
        LinuxAction a{};
        a.handler = next.handler < 2 ? next.handler : reinterpret_cast<u64>(&on_signal);
        a.flags = 0x04000004u;
        if (next.flags & SA_ONSTACK) a.flags |= 0x08000000u;
        if (next.flags & SA_RESTART) a.flags |= 0x10000000u;
        if (next.flags & SA_RESETHAND) a.flags |= 0x80000000u;
        if (next.flags & SA_NODEFER) a.flags |= 0x40000000u;
        if (next.flags & SA_NOCLDSTOP) a.flags |= 1;
        if (next.flags & SA_NOCLDWAIT) a.flags |= 2;
        a.restorer = reinterpret_cast<u64>(&mach_signal_return);
        a.mask = linux_set(next.mask);
        g_actions[s] = next;
        e = lx::call(lx::SIGACTION, static_cast<u64>(number), lx::at(&a), 0, 8);
        if (e < 0) {
            g_actions[s] = before;
            return static_cast<i32>(checked(e));
        }
    }
    if (old) *old = before;
    return 0;
}

inline u64 signal(i32 s, u64 handler) {
    SigAction a{ handler, 0, SA_RESTART }, old{};
    return sigaction(s, &a, &old) == 0 ? old.handler : ~0ull;
}
inline i32 siginterrupt(i32 s, i32 stop) {
    SigAction a;
    if (sigaction(s, nullptr, &a) != 0) return -1;
    a.flags = stop ? a.flags & ~SA_RESTART : a.flags | SA_RESTART;
    return sigaction(s, &a, nullptr);
}

inline i32 mask_signals(i32 how, const u32* set, u32* old) {
    u64 now = set ? linux_set(*set) : 0, was = 0;
    if (set && (how < SIG_BLOCK || how > SIG_SETMASK)) return EINVAL;
    i64 e = lx::call(lx::SIGPROCMASK, static_cast<u64>(set ? how - 1 : 0), set ? lx::at(&now) : 0, lx::at(&was), 8);
    if (e < 0) return darwin_error(e);
    if (old) *old = darwin_set(was);
    return 0;
}
inline i32 sigprocmask(i32 how, const u32* set, u32* old) {
    i32 e = mask_signals(how, set, old);
    return e ? static_cast<i32>(fail(e)) : 0;
}
inline i32 pthread_sigmask(i32 how, const u32* set, u32* old) { return mask_signals(how, set, old); }
inline i32 sigpending(u32* out) {
    u64 set = 0;
    if (checked(lx::call(lx::SIGPENDING, lx::at(&set), 8)) < 0) return -1;
    *out = darwin_set(set);
    return 0;
}
inline i32 sigsuspend(const u32* set) {
    u64 now = linux_set(*set);
    return static_cast<i32>(checked(lx::call(lx::SIGSUSPEND, lx::at(&now), 8)));
}
inline i32 sigwait(const u32* set, i32* out) {
    u64 want = linux_set(*set);
    for (;;) {
        i64 r = lx::call(128, lx::at(&want), 0, 0, 8);
        if (r > 0) {
            *out = darwin_signal(static_cast<i32>(r));
            return 0;
        }
        if (r != -4 && r != -11) return darwin_error(r);
    }
}
inline i32 sigaltstack(const SigStack* now, SigStack* old) {
    LinuxStack n{}, o{};
    if (now) n = { now->at, now->flags & SS_DISABLE ? 2 : 0, 0, now->bytes };
    if (now && !(now->flags & SS_DISABLE) && now->bytes < 32768) return static_cast<i32>(fail(ENOMEM));
    if (checked(lx::call(lx::SIGALTSTACK, now ? lx::at(&n) : 0, lx::at(&o))) < 0) return -1;
    if (old) *old = { o.at, o.bytes, o.flags & 2 ? SS_DISABLE : o.flags & 1 ? SS_ONSTACK : 0, 0 };
    return 0;
}

inline i32 sigemptyset(u32* set) {
    *set = 0;
    return 0;
}
inline i32 sigfillset(u32* set) {
    *set = ~0u;
    return 0;
}
inline i32 sigaddset(u32* set, i32 s) {
    if (s <= 0 || s > SIGNALS) return static_cast<i32>(fail(EINVAL));
    *set |= 1u << (s - 1);
    return 0;
}
inline i32 sigdelset(u32* set, i32 s) {
    if (s <= 0 || s > SIGNALS) return static_cast<i32>(fail(EINVAL));
    *set &= ~(1u << (s - 1));
    return 0;
}
inline i32 sigismember(const u32* set, i32 s) {
    if (s <= 0 || s > SIGNALS) return static_cast<i32>(fail(EINVAL));
    return *set >> (s - 1) & 1;
}

inline i32 getpid() { return static_cast<i32>(lx::call(lx::GETPID)); }

inline i32 kill(i32 pid, i32 s) {
    i32 number = s == 0 ? 0 : linux_signal(s);
    if (number < 0) return static_cast<i32>(fail(EINVAL));
    return static_cast<i32>(checked(lx::call(lx::KILL, static_cast<u64>(static_cast<i64>(pid)), static_cast<u64>(number))));
}
inline i32 killpg(i32 group, i32 s) { return kill(group == 0 ? 0 : -group, s); }
inline i32 raise_in(Thread* t, i32 s) {
    i32 number = s == 0 ? 0 : linux_signal(s);
    if (number < 0) return EINVAL;
    i64 e = lx::call(lx::TGKILL, static_cast<u64>(getpid()), t->id, static_cast<u64>(number));
    return e < 0 ? darwin_error(e) : 0;
}
inline i32 raise(i32 s) {
    i32 e = raise_in(self(), s);
    return e ? static_cast<i32>(fail(e)) : 0;
}

[[noreturn]] inline void quit(i32 status) {
    for (;;) lx::call(lx::EXIT_GROUP, static_cast<u64>(static_cast<u32>(status)));
}

[[noreturn]] inline void abort() {
    u32 only = 1u << (SIGABRT - 1);
    mask_signals(SIG_UNBLOCK, &only, nullptr);
    raise(SIGABRT);
    SigAction plain{ 0, 0, 0 };
    sigaction(SIGABRT, &plain, nullptr);
    raise(SIGABRT);
    quit(134);
}

inline void say(const char* text) { lx::call(lx::WRITE, 2, lx::at(text), strlen(text)); }

[[noreturn]] inline void memory::broken(const char* what, const void* at) {
    char text[160];
    snprintf(text, sizeof(text), "%s(%d) malloc: *** error for object %p: %s\n", "program", getpid(), at, what);
    say(text);
    abort();
}

[[noreturn]] inline void stack_check_failed() {
    say("stack buffer overflow detected\n");
    abort();
}
[[noreturn]] inline void overflow_detected() {
    say("detected a buffer overflow\n");
    abort();
}
[[noreturn]] inline void assert_failed(const char* function, const char* file, i32 line, const char* text) {
    char made[512];
    if (function == reinterpret_cast<const char*>(~0ull)) snprintf(made, sizeof(made), "Assertion failed: %s, file %s, line %d.\n", text, file, line);
    else snprintf(made, sizeof(made), "Assertion failed: (%s), function %s, file %s, line %d.\n", text, function, file, line);
    say(made);
    abort();
}

}
