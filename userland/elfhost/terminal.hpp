#pragma once
#include "events.hpp"
#include <cosmos/ttyline.hpp>

namespace lx::tty {

struct Termios {
    u32 input, output, control, local;
    u8 line;
    u8 key[19];
};

struct Termios2 {
    Termios plain;
    u32 input_speed, output_speed;
};

struct WindowSize {
    u16 rows, columns, wide, high;
};

static_assert(sizeof(Termios) == 36 && sizeof(Termios2) == 44);

constexpr u32 VINTR = 0, VQUIT = 1, VERASE = 2, VKILL = 3, VEOF = 4, VTIME = 5, VMIN = 6, VSTART = 8, VSTOP = 9, VSUSP = 10, VREPRINT = 12, VDISCARD = 13, VWERASE = 14, VLNEXT = 15;
constexpr u32 INLCR = 0x40, IGNCR = 0x80, ICRNL = 0x100, IXON = 0x400, IUTF8 = 0x4000;
constexpr u32 OPOST = 1, ONLCR = 4;
constexpr u32 B38400 = 0xF, CS8 = 0x30, CREAD = 0x80;
constexpr u32 ISIG = 1, ICANON = 2, ECHO = 8, ECHOE = 0x10, ECHOK = 0x20, ECHONL = 0x40, NOFLSH = 0x80, ECHOCTL = 0x200, ECHOKE = 0x800, IEXTEN = 0x8000;
constexpr u32 SPEED = 38400;
constexpr u64 ANYWHERE = ~0ull;
constexpr u64 TENTH_NS = 100000000;
constexpr u64 LISTEN_BYTES = 256;

constexpr Termios USUAL{
    ICRNL | IXON | IUTF8, OPOST | ONLCR, B38400 | CS8 | CREAD, ISIG | ICANON | ECHO | ECHOE | ECHOK | ECHOCTL | ECHOKE | IEXTEN, 0,
    { 3, 28, 127, 21, 4, 0, 1, 0, 17, 19, 26, 0, 18, 15, 23, 22, 0, 0, 0 },
};

constexpr u32 STRIKES = 3;

struct Press {
    u64 after;
    u32 group;
    u32 pad;
};

struct Shared {
    volatile u32 busy;
    volatile u32 group;
    Termios settings;
    WindowSize size;
    volatile u32 held_for;
    u64 taken;
    Press press[STRIKES];
    volatile u64 held_until;
};
static_assert(sizeof(Shared) == 120);

constexpr u64 STUCK_NS = 500000000;
constexpr u64 LOOK_AGAIN_NS = 50000000;
constexpr u64 COPY_NS = 500000000;
constexpr u64 SETTLE_NS = 100000000;
constexpr u64 LATELY_NS = 1000000000;

inline constinit Shared g_own{ 0, 0, USUAL, {}, 0, 0, {}, 0 };
inline Shared* g_shared = &g_own;
inline u64 g_shared_object = 0;
inline u64 g_keys = 0;
inline constinit File g_screen{};
inline constinit Lock g_lock{};
inline constinit Termios g_applied = USUAL;
inline constinit ttyline::Line g_line{};
inline bool g_ended = false;
inline u64 g_looked = 0;
inline u64 g_answered[STRIKES]{};

class Together {
public:
    Together() {
        const u64 since = os::clock_ns();
        while (__atomic_exchange_n(&g_shared->busy, 1u, __ATOMIC_ACQUIRE)) {
            os::yield();
            if (os::clock_ns() - since > STUCK_NS) return;
        }
    }
    ~Together() { __atomic_store_n(&g_shared->busy, 0u, __ATOMIC_RELEASE); }
    Together(const Together&) = delete;
    Together& operator=(const Together&) = delete;
};

inline u64 keys() { return g_keys; }
inline u32 waiting() {
    Guard guard(g_lock);
    return g_line.waiting();
}
inline bool present() { return g_keys != 0; }
inline bool foreground() {
    const u32 group = __atomic_load_n(&g_shared->group, __ATOMIC_ACQUIRE);
    return group == 0 || group == __atomic_load_n(&task::g_process.group, __ATOMIC_ACQUIRE);
}

inline constinit volatile u64 g_struck_at = 0;

inline void hold(u32 pid, u64 most) {
    if (!present() || !foreground()) return;
    __atomic_store_n(&g_shared->held_for, pid, __ATOMIC_RELAXED);
    __atomic_store_n(&g_shared->held_until, os::clock_ns() + most, __ATOMIC_RELEASE);
}

inline void hold_on(u32 pid, u64 most) {
    if (!present() || __atomic_load_n(&g_shared->held_for, __ATOMIC_RELAXED) != pid) return;
    u64 until = __atomic_load_n(&g_shared->held_until, __ATOMIC_ACQUIRE);
    if (until) (void)__atomic_compare_exchange_n(&g_shared->held_until, &until, os::clock_ns() + most, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
}

inline bool settled(u32 pid) {
    return present() && __atomic_load_n(&g_shared->held_for, __ATOMIC_RELAXED) == pid && __atomic_exchange_n(&g_shared->held_until, u64{ 0 }, __ATOMIC_ACQ_REL) != 0;
}

inline void let_settle(u32 pid) {
    const u64 struck_at = __atomic_load_n(&g_struck_at, __ATOMIC_RELAXED);
    if (!present() || !struck_at || os::clock_ns() - struck_at > LATELY_NS) return;
    static constinit volatile u32 never = 0;
    while (foreground() && __atomic_load_n(&g_shared->held_for, __ATOMIC_RELAXED) == pid) {
        const u64 until = __atomic_load_n(&g_shared->held_until, __ATOMIC_ACQUIRE);
        if (!until || os::clock_ns() >= until) return;
        (void)os::futex_wait(&never, 0, 1);
    }
}

inline u64 held_until() {
    const u64 until = present() ? __atomic_load_n(&g_shared->held_until, __ATOMIC_ACQUIRE) : 0;
    return until && os::clock_ns() < until ? until : 0;
}

inline bool canonical() { return (g_applied.local & ICANON) != 0; }

inline ttyline::Settings rules(const Termios& t) {
    const u32 l = t.local, i = t.input;
    ttyline::Settings s{};
    s.canonical = l & ICANON;
    s.signals = l & ISIG;
    s.extended = l & IEXTEN;
    s.echo = l & ECHO;
    s.echo_erase = l & ECHOE;
    s.echo_kill = l & ECHOK;
    s.erase_on_kill = l & ECHOKE;
    s.echo_newline = l & ECHONL;
    s.echo_control = l & ECHOCTL;
    s.keep_on_signal = l & NOFLSH;
    s.cr_to_newline = i & ICRNL;
    s.newline_to_cr = i & INLCR;
    s.ignore_cr = i & IGNCR;
    s.flow = i & IXON;
    s.interrupt = t.key[VINTR];
    s.quit = t.key[VQUIT];
    s.suspend = t.key[VSUSP];
    s.erase = t.key[VERASE];
    s.kill = t.key[VKILL];
    s.end = t.key[VEOF];
    s.word_erase = t.key[VWERASE];
    s.reprint = t.key[VREPRINT];
    s.literal = t.key[VLNEXT];
    return s;
}

inline void sync() {
    Termios now;
    {
        Together together;
        now = g_shared->settings;
    }
    if (__builtin_memcmp(&now, &g_applied, sizeof(now)) == 0) return;
    g_line.settings_changed(rules(g_applied), rules(now));
    g_applied = now;
}

inline bool plain_newlines() { return (g_applied.output & (OPOST | ONLCR)) == (OPOST | ONLCR); }

inline u32 prepare(const char* from, u32 length, bool plain, char* out) {
    u32 n = 0;
    for (u32 i = 0; i < length; ++i) {
        if (from[i] == '\n' && !plain) {
            out[n++] = 0x1B;
            out[n++] = 'D';
        } else {
            out[n++] = from[i];
        }
    }
    return n;
}

inline void show(const char* text, u32 length) {
    char out[16];
    const u32 n = prepare(text, least(length, 8u), plain_newlines(), out);
    for (u32 done = 0; done < n;) {
        i64 r = os::file_write(g_screen.handle, 0, out + done, n - done);
        if (r > 0) done += static_cast<u32>(r);
        else if (r == handleabi::ERR_AGAIN) os::yield();
        else return;
    }
}

inline bool satisfied(u32 want) { return canonical() ? g_line.readable() : g_line.waiting() >= want; }

inline ttyline::Event event_of(u8 c, const ttyline::Settings& s) {
    if (!s.signals || !c) return ttyline::Event::None;
    return c == s.interrupt ? ttyline::Event::Interrupt : c == s.quit ? ttyline::Event::Quit : c == s.suspend ? ttyline::Event::Suspend : ttyline::Event::None;
}

inline void raise(Thread& t, u32 events) {
    constexpr i32 SI_KERNEL = 128;
    const u32 signal[STRIKES] = { SIGINT, SIGQUIT, SIGTSTP };
    if (events) __atomic_store_n(&g_struck_at, os::clock_ns(), __ATOMIC_RELAXED);
    for (u32 i = 0; i < STRIKES; ++i)
        if (events >> i & 1) task::raise_for_process(t, signal[i], SignalNote{ SI_KERNEL, 0, 0, 0 });
}

inline i64 pull(u8* bytes, u32 room, u64* at) {
    Together together;
    if (*at != ANYWHERE && *at != g_shared->taken) return handleabi::ERR_AGAIN;
    *at = g_shared->taken;
    const i64 n = os::file_read(g_keys, 0, bytes, room);
    if (n > 0) g_shared->taken += static_cast<u64>(n);
    return n;
}

inline void struck(const u64* after) {
    Together together;
    for (u32 i = 0; i < STRIKES; ++i)
        if (after[i] > g_shared->press[i].after) g_shared->press[i] = Press{ after[i], g_shared->group, 0 };
}

inline u32 pull_some(u64 at, u32 most_bytes, u32* events) {
    u8 bytes[LISTEN_BYTES];
    const i64 n = pull(bytes, static_cast<u32>(least(most_bytes, LISTEN_BYTES)), &at);
    if (n == handleabi::ERR_AGAIN) return 0;
    if (n <= 0) {
        g_ended = true;
        return 0;
    }
    const ttyline::Settings s = rules(g_applied);
    u64 after[STRIKES]{};
    for (i64 i = 0; i < n; ++i) {
        const ttyline::Event e = g_line.feed(bytes[i], s, show);
        if (e == ttyline::Event::None) continue;
        const u32 which = static_cast<u32>(e) - 1;
        after[which] = g_answered[which] = at + static_cast<u64>(i) + 1;
        *events |= 1u << which;
    }
    if (after[0] | after[1] | after[2]) struck(after);
    return static_cast<u32>(n);
}

inline void take(Thread& t, u32 want, bool all) {
    u32 events = 0;
    {
        Guard guard(g_lock);
        sync();
        while (!g_ended && foreground() && !held_until() && (all ? g_line.waiting() < ttyline::Line::ROOM / 2 : !satisfied(want)))
            if (!pull_some(ANYWHERE, all ? LISTEN_BYTES : canonical() ? 1 : want - g_line.waiting(), &events)) break;
    }
    raise(t, events);
}

inline u32 answer() {
    Press press[STRIKES];
    {
        Together together;
        __builtin_memcpy(press, g_shared->press, sizeof(press));
    }
    u32 events = 0;
    for (u32 i = 0; i < STRIKES; ++i) {
        if (press[i].after <= g_answered[i]) continue;
        g_answered[i] = press[i].after;
        if (press[i].group == 0 || press[i].group == __atomic_load_n(&task::g_process.group, __ATOMIC_ACQUIRE)) events |= 1u << i;
    }
    if (events && !(g_applied.local & NOFLSH)) g_line.flush();
    return events;
}

inline void look(Thread& t) {
    if (!present() || __atomic_load_n(&g_ended, __ATOMIC_RELAXED)) return;
    u32 events = 0;
    {
        Guard guard(g_lock);
        sync();
        events = answer();
        const ttyline::Settings s = rules(g_applied);
        while (foreground() && !held_until()) {
            u8 bytes[LISTEN_BYTES];
            u64 at = 0, taken = 0;
            i64 n = 0;
            {
                Together together;
                taken = g_shared->taken;
                at = most(g_looked, taken);
                n = os::file_read(g_keys, fileabi::PEEK | (at - taken), bytes, sizeof(bytes));
            }
            g_looked = at;
            if (n <= 0) break;
            u64 last = 0;
            for (i64 i = 0; i < n; ++i)
                if (event_of(bytes[i], s) != ttyline::Event::None) last = at + static_cast<u64>(i) + 1;
            g_looked = last ? last : at + static_cast<u64>(n);
            while (taken < last) {
                const u32 got = pull_some(taken, static_cast<u32>(least(last - taken, LISTEN_BYTES)), &events);
                if (!got) break;
                taken += got;
            }
        }
    }
    raise(t, events);
}

inline u64 watched(handleabi::WaitEntry* wanted, u32 count, u64* look_at) {
    if (!present() || __atomic_load_n(&g_ended, __ATOMIC_RELAXED)) return 0;
    if (const u64 until = held_until()) {
        for (u32 i = 0; i < count; ++i)
            if (wanted[i].handle == g_keys) wanted[i].want = handleabi::WAIT_HANGUP;
        *look_at = until;
        return 0;
    }
    if (!foreground()) return 0;
    for (u32 i = 0; i < count; ++i)
        if (wanted[i].handle == g_keys) return 0;
    Guard guard(g_lock);
    if (g_looked <= g_shared->taken) return g_keys;
    *look_at = os::clock_ns() + LOOK_AGAIN_NS;
    return 0;
}

inline u32 least_bytes() { return !canonical() && g_applied.key[VTIME] == 0 && g_applied.key[VMIN] ? g_applied.key[VMIN] : 1; }

inline bool ready(Thread& t) {
    const u32 want = least_bytes();
    take(t, want, false);
    Guard guard(g_lock);
    return g_ended || satisfied(want);
}

inline i64 read(Thread& t, File& f, u64 to, u64 bytes) {
    (void)settled(t.process->pid);
    if (bytes == 0) return 0;
    if (!present()) return EIO;
    const u32 room = static_cast<u32>(mem::reach(to, least(bytes, static_cast<u64>(ttyline::Line::ROOM)), PROT_WRITE));
    if (!room) return EFAULT;
    u8* out = reinterpret_cast<u8*>(to);
    u64 since = os::clock_ns();
    u32 seen = 0;
    for (;;) {
        if (!foreground()) return EIO;
        take(t, room, false);
        u64 deadline = NEVER;
        {
            Guard guard(g_lock);
            if (canonical()) {
                if (g_line.readable()) return g_line.read(out, room, true);
            } else {
                const u32 have = g_line.waiting(), floor = g_applied.key[VMIN];
                const u64 patience = g_applied.key[VTIME] * TENTH_NS;
                if (have > seen) since = os::clock_ns();
                seen = have;
                const bool late = patience && (floor == 0 || have) && os::clock_ns() - since >= patience;
                if (have && (have >= least(floor, room) || late || (f.flags & O_NONBLOCK))) return g_line.read(out, room, false);
                if (floor == 0 && (patience == 0 || late)) return 0;
                if (patience && (floor == 0 || have)) deadline = since + patience;
            }
            if (g_ended) return 0;
        }
        if (f.flags & O_NONBLOCK) return EAGAIN;
        handleabi::WaitEntry entry{ g_keys, handleabi::WAIT_READABLE | handleabi::WAIT_HANGUP, 0 };
        i64 r = task::block(t, &entry, 1, deadline);
        if (r == EINTR) return RESTART;
        if (r < 0) return r;
    }
}

constexpr u32 PIECE = 512;

inline i64 put(Thread& t, const char* text, u32 length) {
    if (!g_screen.handle) return EIO;
    char out[2 * PIECE];
    u32 n = 0;
    {
        Guard guard(g_lock);
        sync();
        n = prepare(text, length, plain_newlines(), out);
        g_line.wrote(text, length);
    }
    for (u32 at = 0; at < n;) {
        i64 r = os::file_write(g_screen.handle, 0, out + at, n - at);
        if (r > 0) {
            at += static_cast<u32>(r);
            continue;
        }
        if (r != handleabi::ERR_AGAIN) return r == handleabi::ERR_CLOSED ? EIO : fs::error_of(r);
        handleabi::WaitEntry entry{ g_screen.handle, handleabi::WAIT_WRITABLE | handleabi::WAIT_HANGUP, 0 };
        i64 e = task::block(t, &entry, 1, NEVER);
        if (e >= 0) continue;
        if (at == 0) return e == EINTR ? RESTART : e;
        (void)os::handle_wait(&entry, 1, handleabi::WAIT_FOREVER);
    }
    return length;
}

inline i64 write(Thread& t, u64 from, u64 bytes) {
    u64 done = 0;
    while (done < bytes) {
        const u32 room = static_cast<u32>(mem::reach(from + done, least(bytes - done, static_cast<u64>(PIECE)), PROT_READ));
        i64 n = room ? put(t, reinterpret_cast<const char*>(from + done), room) : EFAULT;
        if (n < 0) return done ? static_cast<i64>(done) : n;
        done += static_cast<u64>(n);
    }
    return static_cast<i64>(done);
}

inline void forget_input() {
    u8 bytes[LISTEN_BYTES];
    u64 at = 0;
    do at = ANYWHERE;
    while (pull(bytes, sizeof(bytes), &at) > 0);
    g_line.flush();
}

inline i64 change(const Termios& next, bool flush) {
    Guard guard(g_lock);
    if (flush) forget_input();
    {
        Together together;
        g_shared->settings = next;
    }
    sync();
    return 0;
}

inline i64 control(Thread& t, u64 what, u64 value) {
    constexpr u64 TCGETS = 0x5401, TCSETS = 0x5402, TCSETSW = 0x5403, TCSETSF = 0x5404, TCSBRK = 0x5409, TCXONC = 0x540A, TCFLSH = 0x540B, TIOCSCTTY = 0x540E, TIOCGPGRP = 0x540F, TIOCSPGRP = 0x5410,
                  TIOCOUTQ = 0x5411, TIOCGWINSZ = 0x5413, TIOCSWINSZ = 0x5414, FIONREAD = 0x541B, TCSBRKP = 0x5425, TIOCGSID = 0x5429, TCGETS2 = 0x802C542A, TCSETS2 = 0x402C542B, TCSETSW2 = 0x402C542C, TCSETSF2 = 0x402C542D;
    switch (what) {
        case TCGETS: {
            Guard guard(g_lock);
            sync();
            return mem::put(value, g_applied) ? 0 : EFAULT;
        }
        case TCGETS2: {
            Guard guard(g_lock);
            sync();
            return mem::put(value, Termios2{ g_applied, SPEED, SPEED }) ? 0 : EFAULT;
        }
        case TCSETS:
        case TCSETSW:
        case TCSETSF:
        case TCSETS2:
        case TCSETSW2:
        case TCSETSF2: {
            Termios next;
            if (!mem::get(value, &next)) return EFAULT;
            return change(next, what == TCSETSF || what == TCSETSF2);
        }
        case TCSBRK:
        case TCSBRKP:
        case TIOCSCTTY: return 0;
        case TCXONC: return value > 3 ? EINVAL : 0;
        case TCFLSH: {
            if (value > 2) return EINVAL;
            Guard guard(g_lock);
            if (value != 1) forget_input();
            return 0;
        }
        case TIOCGSID: return mem::put(value, t.process->session) ? 0 : EFAULT;
        case TIOCGPGRP: {
            const u32 group = __atomic_load_n(&g_shared->group, __ATOMIC_ACQUIRE);
            return mem::put(value, group ? group : t.process->group) ? 0 : EFAULT;
        }
        case TIOCSPGRP: {
            u32 group = 0;
            if (!mem::get(value, &group)) return EFAULT;
            if (group == 0 || group > LAST_CHILD) return EINVAL;
            __atomic_store_n(&g_shared->group, group, __ATOMIC_RELEASE);
            return 0;
        }
        case TIOCOUTQ: return mem::put(value, 0u) ? 0 : EFAULT;
        case TIOCGWINSZ: return mem::put(value, g_shared->size) ? 0 : EFAULT;
        case TIOCSWINSZ: return mem::get(value, &g_shared->size) ? 0 : EFAULT;
        case FIONREAD: {
            take(t, 0, true);
            Guard guard(g_lock);
            return mem::put(value, g_line.waiting()) ? 0 : EFAULT;
        }
    }
    return ENOTTY;
}

}
