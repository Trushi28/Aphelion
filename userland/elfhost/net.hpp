#pragma once
#include "../include/plug.hpp"
#include "events.hpp"

namespace lx::net {

constexpr u16 UNIX = 1, INET = 2;
constexpr u32 STREAM = 1, LETTERS = 2, RAW = 3, PACKETS = 5;
constexpr u32 TCP = 6, UDP = 17;
constexpr u32 OUT_OF_BAND = 1, PEEK = 2, WHOLE_LENGTH = 0x20, NO_WAIT = 0x40, ALL = 0x100, ERRORS = 0x2000, NO_SIGNAL = 0x4000, ONE_IS_ENOUGH = 0x10000;
constexpr u32 MOST_OUTSIDE = 1472;
constexpr u32 PAIR_LETTER = cometline::CORD_ROOM / 2 - cometline::LETTER;
constexpr u32 MOST_MESSAGES = 1024;
constexpr u64 PIECE = fileabi::MAX_IO;

struct Os {
    static i64 handle_wait(handleabi::WaitEntry* e, u64 count, u64 ms) { return os::handle_wait(e, count, ms); }
    static i64 handle_close(u64 h) { return os::handle_close(h); }
    static i64 channel_create(u64* pair) { return os::channel_create(pair); }
    static i64 channel_send(u64 h, const void* b, u64 n, const u64* given, u64 count) { return os::channel_send(h, b, n, given, count); }
    static i64 channel_recv(u64 h, void* b, u64 room, u64* given, u64 count, bool wait) { return os::channel_recv(h, b, room, given, count, wait); }
    static i64 cord_create(u64 bytes, u64 flags, u64* pair) { return os::cord_create(bytes, flags, pair); }
    static i64 cord_finish(u64 h, u64 how) { return os::cord_finish(h, how); }
    static u64 waiting(u64 h) {
        fileabi::Stat st{};
        return os::file_stat(h, &st) == 0 ? st.size : 0;
    }
    static u32 fate(u64 h) {
        fileabi::Stat st{};
        return os::file_stat(h, &st) == 0 ? st.flags : 0;
    }
    static i64 file_read(u64 h, u64 offset, void* to, u64 n) { return os::file_read(h, offset, to, n); }
    static i64 file_write(u64 h, u64 offset, const void* from, u64 n) { return os::file_write(h, offset, from, n); }
};

using Plug = plug::Plug<Os>;
using plug::Phase;
using cometline::Place;
using cometline::Why;

enum Switch : u32 { Reuse = 1, KeepAlive = 2, Broadcast = 4, Urgent = 8, NoRoute = 16, NoDelay = 32, Cork = 64, QuickAnswer = 128, TellErrors = 256 };

struct Settings {
    u32 on;
    bool cut_short;
    u32 linger;
    u32 idle, between, tries, service, discover;
    u64 read_limit;
    u64 write_limit;
};

struct Socket {
    Lock lock;
    u16 family;
    u16 type;
    bool answered;
    Settings set;
    Plug plug;
};

struct Parts {
    u64 list;
    u32 count;
    Vector one;

    i64 at(u32 i, Vector* out) const {
        if (!list) *out = one;
        else if (!mem::get(list + i * mem::bytes_of<Vector>(), out)) return EFAULT;
        return static_cast<i64>(out->bytes) < 0 ? EINVAL : 0;
    }
    i64 total(u64* bytes) const {
        Vector v;
        *bytes = 0;
        if (count > MAX_VECTORS) return EINVAL;
        for (u32 i = 0; i < count; ++i) {
            if (const i64 e = at(i, &v)) return e;
            if (__builtin_add_overflow(*bytes, v.bytes, bytes) || *bytes >> 63) return EINVAL;
        }
        return 0;
    }
};

inline constinit Socket g_socket[MAX_FILES]{};
inline constinit Lock g_letter_lock{};
inline u8 g_letter[cometline::LETTER + PAIR_LETTER];

inline Socket& of(const File& f) { return g_socket[fs::index_of(&f)]; }
inline Parts one(u64 at, u64 bytes) { return { 0, 1, { at, bytes } }; }

inline const char* called() {
    const char* name = fs::g_program.text;
    for (const char* at = name; *at; ++at)
        if (*at == '/') name = at + 1;
    return name;
}

constexpr i64 error_of(Why why) {
    switch (why) {
        case Why::None: return 0;
        case Why::Refused: return ECONNREFUSED;
        case Why::Silent: return ETIMEDOUT;
        case Why::NoWay:
        case Why::NoSuchName:
        case Why::NoNamers: return EHOSTUNREACH;
        case Why::NoNetwork: return ENETUNREACH;
        case Why::PortTaken: return EADDRINUSE;
        case Why::TooMany: return ENOBUFS;
        case Why::Broken: return ECONNRESET;
        case Why::Nonsense: return EINVAL;
        case Why::NoComet: return ENETDOWN;
        case Why::Recalled: return ECONNABORTED;
    }
    return EIO;
}

inline i64 take_trouble(Socket& s) {
    const Why why = s.plug.trouble;
    s.plug.trouble = Why::None;
    return error_of(why);
}

inline i64 read_address(u64 at, u32 bytes, Place* out, bool* none) {
    u16 family = 0;
    *none = false;
    if (bytes < sizeof(family)) return EINVAL;
    if (!mem::get(at, &family)) return EFAULT;
    if (family == 0) {
        *none = true;
        return 0;
    }
    Address a;
    if (family != INET) return EAFNOSUPPORT;
    if (bytes < sizeof(a)) return EINVAL;
    if (!mem::get(at, &a)) return EFAULT;
    *out = { { a.ip[0], a.ip[1], a.ip[2], a.ip[3] }, static_cast<u16>(a.port[0] << 8 | a.port[1]) };
    return 0;
}

inline i64 put_some(u64 at, u64 room, const void* from, u64 bytes) {
    const u64 n = least(room, bytes);
    if (n && !mem::writable(at, n)) return EFAULT;
    __builtin_memcpy(reinterpret_cast<void*>(at), from, n);
    return 0;
}

inline i64 write_address(u64 at, u32 room, u32* bytes, const Socket& s, const Place& p) {
    Address a{ s.family, { static_cast<u8>(p.port >> 8), static_cast<u8>(p.port) }, { p.ip[0], p.ip[1], p.ip[2], p.ip[3] }, {} };
    *bytes = s.family == UNIX ? 2 : sizeof(a);
    return put_some(at, room, &a, *bytes);
}

inline i64 give_address(u64 at, u64 length_at, const Socket& s, const Place& p) {
    i32 room = 0;
    u32 bytes = 0;
    if (!mem::get(length_at, &room)) return EFAULT;
    if (room < 0) return EINVAL;
    if (const i64 e = write_address(at, static_cast<u32>(room), &bytes, s, p)) return e;
    return mem::put(length_at, bytes) ? 0 : EFAULT;
}

inline File* new_socket(u16 family, u16 type, u32 flags) {
    File* f = fs::new_file(Kind::Socket, O_RDWR | (flags & O_NONBLOCK), 0);
    if (!f) return nullptr;
    Socket& s = of(*f);
    s = Socket{};
    s.family = family;
    s.type = type;
    s.set = Settings{ 0, false, 0, 7200, 75, 9, 0, 1, NEVER, NEVER };
    s.plug.letters = type != STREAM;
    s.plug.pair = family == UNIX;
    return f;
}

inline void close(File& f) {
    Socket& s = of(f);
    Guard guard(s.lock);
    if (s.set.cut_short && s.plug.phase == Phase::Talking) s.plug.finish(true);
    s.plug.shut();
    s.plug = Plug{};
}

inline i64 wait(Thread& t, File& f, Socket& s, bool reads, bool writes, u32 flags, u64 deadline) {
    if ((f.flags & O_NONBLOCK) || (flags & NO_WAIT)) return EAGAIN;
    handleabi::WaitEntry entry{};
    {
        Guard guard(s.lock);
        entry = { s.plug.handle, s.plug.watch(reads, writes), 0 };
    }
    if (!entry.want) return EINVAL;
    const i64 r = task::block(t, &entry, 1, deadline);
    if (r == EINTR) return deadline == NEVER ? RESTART : EINTR;
    return r < 0 ? r : r == 0 ? EAGAIN : 0;
}

inline u64 until(u64 limit) { return limit == NEVER ? NEVER : os::clock_ns() + limit; }

inline i64 settled(Thread& t, File& f, Socket& s, u32 flags, u64 deadline) {
    for (;;) {
        {
            Guard guard(s.lock);
            s.plug.settle();
            if (s.plug.phase != Phase::Calling) return 0;
        }
        if (const i64 e = wait(t, f, s, true, false, flags, deadline)) return e;
    }
}

inline i64 raise_pipe(Thread& t, u32 flags) {
    if (!(flags & NO_SIGNAL)) task::raise_on(t, SIGPIPE, SignalNote{ SI_USER, static_cast<i32>(t.process->pid), 0, 0 });
    return EPIPE;
}

inline i64 broken(Socket& s) {
    Guard guard(s.lock);
    if (s.plug.told) return 0;
    s.plug.told = true;
    return s.plug.pair || !s.plug.over() ? ECONNRESET : EPIPE;
}

inline i64 broken_pipe(Thread& t, Socket& s, u32 flags) {
    const i64 e = broken(s);
    return e ? e : raise_pipe(t, flags);
}

inline i64 read_stream(Thread& t, File& f, Socket& s, u64 to, u64 bytes, u32 flags, u64 deadline) {
    if (const i64 e = settled(t, f, s, flags, deadline)) return e;
    {
        Guard guard(s.lock);
        if (s.plug.trouble != Why::None) return take_trouble(s);
        if (s.plug.phase != Phase::Talking) return s.plug.phase == Phase::Failed ? 0 : ENOTCONN;
        if (bytes == 0) return 0;
    }
    const u64 room = mem::reach(to, least(bytes, PIECE), PROT_WRITE);
    if (!room) return EFAULT;
    for (;;) {
        const i64 n = os::file_read(s.plug.handle, flags & PEEK ? fileabi::PEEK : 0, reinterpret_cast<void*>(to), room);
        if (n > 0 && !(flags & PEEK)) events::took(f, static_cast<u64>(n));
        if (n == 0 && s.plug.pair && s.plug.broken()) return broken(s);
        if (n >= 0) return n;
        if (n == handleabi::ERR_CLOSED) return broken(s);
        if (n != handleabi::ERR_AGAIN) return fs::error_of(n);
        if (s.plug.deaf) return 0;
        events::ran_dry(f, events::READS);
        if (const i64 e = wait(t, f, s, true, false, flags, deadline)) return e;
    }
}

inline i64 read_all(Thread& t, File& f, Socket& s, const Parts& parts, u32 flags, u64 deadline) {
    u64 done = 0;
    const bool whole = (flags & ALL) && !(flags & PEEK);
    for (u32 i = 0; i < parts.count; ++i) {
        Vector v;
        if (const i64 e = parts.at(i, &v)) return done ? static_cast<i64>(done) : e;
        for (u64 at = 0; at < v.bytes;) {
            const i64 n = read_stream(t, f, s, v.base + at, v.bytes - at, done && !whole ? flags | NO_WAIT : flags, deadline);
            if (n == ECONNRESET && done && !(s.plug.pair && whole)) s.plug.told = false;
            if (n <= 0) return done ? static_cast<i64>(done) : n;
            at += static_cast<u64>(n);
            done += static_cast<u64>(n);
            if (flags & PEEK) return static_cast<i64>(done);
        }
    }
    return static_cast<i64>(done);
}

inline i64 write_stream(Thread& t, File& f, Socket& s, const u8* own, u64 from, u64 bytes, u32 flags, u64 deadline) {
    u64 done = 0;
    if (const i64 e = settled(t, f, s, flags, deadline)) return e;
    if (s.plug.phase == Phase::Talking && !s.plug.pair && (s.plug.said_all || !bytes) && s.plug.broken()) return broken_pipe(t, s, flags);
    {
        Guard guard(s.lock);
        if (s.plug.trouble != Why::None) return take_trouble(s);
        if (s.plug.phase != Phase::Talking || s.plug.said_all) return raise_pipe(t, flags);
        if (!bytes && s.plug.pair && Plug::look(s.plug.handle, handleabi::WAIT_HANGUP, 0)) return raise_pipe(t, flags);
    }
    while (done < bytes) {
        const u64 room = own ? bytes - done : mem::reach(from + done, least(bytes - done, PIECE), PROT_READ);
        if (!room) return done ? static_cast<i64>(done) : EFAULT;
        const void* at = own ? static_cast<const void*>(own + done) : reinterpret_cast<const void*>(from + done);
        const i64 n = os::file_write(s.plug.handle, 0, at, room);
        if (n > 0) {
            done += static_cast<u64>(n);
            continue;
        }
        if (n == handleabi::ERR_CLOSED) {
            if (done) return static_cast<i64>(done);
            return s.plug.pair ? raise_pipe(t, flags) : broken_pipe(t, s, flags);
        }
        if (n < 0 && n != handleabi::ERR_AGAIN) return done ? static_cast<i64>(done) : fs::error_of(n);
        events::ran_dry(f, events::WRITES);
        if (const i64 e = wait(t, f, s, false, true, flags, deadline)) return done ? static_cast<i64>(done) : e;
    }
    return static_cast<i64>(done);
}

inline i64 lay_out(Socket& s, const Parts& parts, u64 length, u64* laid) {
    *laid = 0;
    for (u32 i = 0; i < parts.count && *laid < length; ++i) {
        Vector v;
        if (const i64 e = parts.at(i, &v)) return e;
        for (u64 at = 0; at < v.bytes && *laid < length;) {
            const u64 room = mem::reach(v.base + at, least(v.bytes - at, length - *laid), PROT_WRITE);
            if (!room) return EFAULT;
            const i64 n = s.plug.body(*laid, reinterpret_cast<void*>(v.base + at), least(room, PIECE));
            if (n <= 0) return EIO;
            at += static_cast<u64>(n);
            *laid += static_cast<u64>(n);
        }
    }
    return 0;
}

inline i64 read_letter(Thread& t, File& f, Socket& s, const Parts& parts, u32 flags, u64 deadline, Place* from, u32* told) {
    for (;;) {
        {
            Guard guard(s.lock);
            if (s.plug.trouble != Why::None) return take_trouble(s);
            if (s.type == PACKETS && !s.plug.told && s.plug.broken()) {
                s.plug.told = true;
                return ECONNRESET;
            }
            if (s.plug.phase == Phase::Posting || s.plug.phase == Phase::Talking) {
                cometline::Letter letter;
                switch (s.plug.next(&letter)) {
                    case plug::Next::Letter: {
                        u64 laid = 0;
                        if (const i64 e = lay_out(s, parts, letter.length, &laid)) return e;
                        *from = letter.place;
                        if (laid < letter.length) *told |= WHOLE_LENGTH;
                        if (!(flags & PEEK)) s.plug.drop(cometline::LETTER + letter.length);
                        return static_cast<i64>(flags & WHOLE_LENGTH ? letter.length : laid);
                    }
                    case plug::Next::Trouble: return take_trouble(s);
                    case plug::Next::Over:
                        if (s.plug.loose) break;
                        return s.plug.pair ? 0 : ENETDOWN;
                    case plug::Next::Nothing: break;
                }
            }
            if (s.plug.deaf) return s.type == LETTERS && ((f.flags & O_NONBLOCK) || (flags & NO_WAIT)) ? EAGAIN : 0;
        }
        events::ran_dry(f, events::READS);
        if (s.plug.phase == Phase::Fresh || s.plug.loose) {
            if ((f.flags & O_NONBLOCK) || (flags & NO_WAIT)) return EAGAIN;
            const i64 r = task::block(t, nullptr, 0, least(deadline, os::clock_ns() + events::SLICE_NS));
            if (r < 0) return r == EINTR ? RESTART : r;
            if (os::clock_ns() >= deadline) return EAGAIN;
            continue;
        }
        if (const i64 e = wait(t, f, s, true, false, flags, deadline)) return e;
    }
}

inline i64 write_letter(Thread& t, File& f, Socket& s, const Parts& parts, u64 bytes, u32 flags, u64 deadline, const Place* to) {
    bool opened = false;
    Place target{};
    if (s.plug.said_all && s.plug.pair) return s.type == PACKETS && s.plug.broken() ? broken_pipe(t, s, flags) : raise_pipe(t, flags);
    {
        Guard guard(s.lock);
        if (s.plug.trouble != Why::None) return take_trouble(s);
        if (!s.plug.pair) {
            cometline::Letter letter;
            if (s.plug.phase == Phase::Posting && s.plug.next(&letter) == plug::Next::Trouble) return take_trouble(s);
            const bool lost = !to && !s.plug.aimed;
            target = to ? *to : s.plug.there;
            if (target.port == 0 && !lost) return EINVAL;
            if (target.anywhere()) target = { { 127, 0, 0, 1 }, target.port };
            if (target.number() == ~0u && !(s.set.on & Broadcast)) return EACCES;
            if (bytes > (target.home() ? cometline::MOST_LETTER : MOST_OUTSIDE)) return EMSGSIZE;
            if (s.plug.phase == Phase::Fresh) {
                if (const Why why = s.plug.bind(called(), Place{}); why != Why::None) return error_of(why);
                opened = true;
            }
            if (lost) return EDESTADDRREQ;
            if (s.plug.said_all) return raise_pipe(t, flags);
        } else if (bytes > PAIR_LETTER) {
            return EMSGSIZE;
        }
    }
    if (opened) events::stir(f);
    for (;;) {
        i64 n = 0;
        {
            Guard guard(g_letter_lock);
            u64 at = cometline::LETTER;
            cometline::write_letter(g_letter, static_cast<u16>(bytes), target);
            for (u32 i = 0; i < parts.count; ++i) {
                Vector v;
                if (const i64 e = parts.at(i, &v)) return e;
                if (v.bytes > cometline::LETTER + bytes - at) return EINVAL;
                if (v.bytes && !mem::readable(v.base, v.bytes)) return EFAULT;
                __builtin_memcpy(g_letter + at, reinterpret_cast<const void*>(v.base), v.bytes);
                at += v.bytes;
            }
            n = os::file_write(s.plug.handle, 0, g_letter, at);
        }
        if (n > 0) return static_cast<i64>(bytes);
        if (n == handleabi::ERR_CLOSED) {
            if (!s.plug.pair) return ENETDOWN;
            if (s.plug.loose) {
                if (!broken(s)) return ENOTCONN;
                Guard guard(s.lock);
                s.plug.drop(Os::waiting(s.plug.handle));
                return ECONNREFUSED;
            }
            return s.plug.broken() ? broken_pipe(t, s, flags) : raise_pipe(t, flags);
        }
        if (n < 0 && n != handleabi::ERR_AGAIN) return fs::error_of(n);
        events::ran_dry(f, events::WRITES);
        if (const i64 e = wait(t, f, s, false, true, flags, deadline)) return e;
    }
}

inline i64 receive(Thread& t, File& f, const Parts& parts, u32 flags, Place* from, u32* told) {
    Socket& s = of(f);
    if (flags & ERRORS) return EAGAIN;
    if (flags & OUT_OF_BAND) return EINVAL;
    u64 bytes = 0;
    if (const i64 e = parts.total(&bytes)) return e;
    const u64 deadline = until(s.set.read_limit);
    if (s.plug.letters) return read_letter(t, f, s, parts, flags, deadline, from, told);
    *from = s.plug.there;
    if (bytes == 0) return s.plug.phase == Phase::Talking ? 0 : read_stream(t, f, s, 0, 0, flags | NO_WAIT, deadline);
    return read_all(t, f, s, parts, flags, deadline);
}

inline i64 send(Thread& t, File& f, const Parts& parts, u32 flags, const Place* to) {
    Socket& s = of(f);
    if (flags & OUT_OF_BAND) return EOPNOTSUPP;
    u64 bytes = 0, done = 0;
    if (const i64 e = parts.total(&bytes)) return e;
    const u64 deadline = until(s.set.write_limit);
    if (s.plug.letters) return write_letter(t, f, s, parts, bytes, flags, deadline, to);
    if (bytes == 0) return write_stream(t, f, s, nullptr, 0, 0, flags, deadline);
    for (u32 i = 0; i < parts.count; ++i) {
        Vector v;
        if (const i64 e = parts.at(i, &v)) return done ? static_cast<i64>(done) : e;
        if (!v.bytes) continue;
        const i64 n = write_stream(t, f, s, nullptr, v.base, v.bytes, flags, deadline);
        if (n < 0) return done ? static_cast<i64>(done) : n;
        done += static_cast<u64>(n);
        if (static_cast<u64>(n) < v.bytes) break;
    }
    return static_cast<i64>(done);
}

inline i64 push(Thread& t, File& f, const u8* data, u64 bytes) {
    Socket& s = of(f);
    return s.plug.letters ? EINVAL : write_stream(t, f, s, data, 0, bytes, 0, until(s.set.write_limit));
}

inline i64 read(Thread& t, File& f, const Parts& parts) {
    Place from{};
    u32 told = 0;
    u64 bytes = 0;
    const i64 e = parts.total(&bytes);
    return e || !bytes ? e : receive(t, f, parts, 0, &from, &told);
}

inline i64 make(Process& p, u64 family, u64 type, u64 protocol, u64 pair_at) {
    const u32 flags = static_cast<u32>(type) & (O_NONBLOCK | O_CLOEXEC);
    const u32 shape = static_cast<u32>(type) & 0xF;
    if (static_cast<u32>(type) & ~(0xFu | O_NONBLOCK | O_CLOEXEC)) return EINVAL;
    if (!pair_at) {
        if (family != INET) return EAFNOSUPPORT;
        if (shape == RAW) return EPERM;
        if (shape != STREAM && shape != LETTERS) return ESOCKTNOSUPPORT;
        if (protocol && protocol != (shape == STREAM ? TCP : UDP)) return EPROTONOSUPPORT;
        File* f = new_socket(INET, static_cast<u16>(shape), flags);
        return f ? fs::give_fd(p, f, (flags & O_CLOEXEC) != 0) : ENFILE;
    }
    if (family != UNIX) return family == INET ? EOPNOTSUPP : EAFNOSUPPORT;
    if (shape != STREAM && shape != LETTERS && shape != PACKETS) return ESOCKTNOSUPPORT;
    if (protocol > 1) return EPROTONOSUPPORT;
    if (!mem::writable(pair_at, 8)) return EFAULT;
    u64 end[2] = {};
    if (os::cord_create(cometline::CORD_ROOM, handleabi::CORD_POLITE | handleabi::CORD_OTHER_POLITE | (shape == STREAM ? 0 : handleabi::CORD_WHOLE), end) != 0) return ENOBUFS;
    i32 fd[2] = { -1, -1 };
    for (u32 i = 0; i < 2; ++i) {
        File* f = new_socket(UNIX, static_cast<u16>(shape), flags);
        if (f) {
            Plug& own = of(*f).plug;
            own.handle = end[i];
            own.phase = Phase::Talking;
            own.aimed = true;
            own.loose = shape == LETTERS;
            end[i] = 0;
        }
        const i64 given = f ? fs::give_fd(p, f, (flags & O_CLOEXEC) != 0) : ENFILE;
        if (given >= 0) {
            fd[i] = static_cast<i32>(given);
            continue;
        }
        for (const u64 h : end)
            if (h) os::handle_close(h);
        if (i) (void)fs::close_fd(p, fd[0]);
        return given;
    }
    return mem::put(pair_at, fd) ? 0 : EFAULT;
}

inline i64 bind(File& f, u64 at, u32 bytes) {
    Socket& s = of(f);
    Place to{};
    bool none = false;
    if (const i64 e = read_address(at, bytes, &to, &none)) return e;
    if (none) return EAFNOSUPPORT;
    i64 e = 0;
    {
        Guard guard(s.lock);
        if (s.family == UNIX || s.plug.phase != Phase::Fresh) return EINVAL;
        const Why why = s.plug.bind(called(), to);
        e = why == Why::NoWay ? EADDRNOTAVAIL : error_of(why);
    }
    if (e == 0) events::stir(f);
    return e;
}

inline i64 listen(File& f) {
    Socket& s = of(f);
    i64 e = 0;
    {
        Guard guard(s.lock);
        if (s.family == UNIX || s.plug.letters) return EOPNOTSUPP;
        e = error_of(s.plug.listen(called()));
    }
    if (e == 0) events::stir(f);
    return e;
}

inline i64 aim(File& f, Socket& s, const Place& to, bool none) {
    {
        Guard guard(s.lock);
        cometline::Letter letter;
        if (s.plug.phase == Phase::Posting && s.plug.trouble == Why::None) (void)s.plug.next(&letter);
        s.plug.aimed = false;
        if (none) return 0;
        if (to.port == 0) return EINVAL;
        if (to.number() == ~0u && !(s.set.on & Broadcast)) return EACCES;
        const Place target = to.anywhere() ? Place{ { 127, 0, 0, 1 }, to.port } : to;
        if (const Why why = s.plug.aim(called(), target); why != Why::None) return error_of(why);
    }
    events::stir(f);
    return 0;
}

inline i64 give_up(Socket& s) {
    const i64 e = take_trouble(s);
    s.plug.start_over();
    return e ? e : ECONNABORTED;
}

inline i64 connect(Thread& t, File& f, u64 at, u32 bytes) {
    Socket& s = of(f);
    Place to{};
    bool none = false;
    if (const i64 e = read_address(at, bytes, &to, &none)) return e;
    if (s.family == UNIX) return EISCONN;
    if (s.plug.letters) return aim(f, s, to, none);
    if (none) return EAFNOSUPPORT;
    if (to.anywhere()) to = { { 127, 0, 0, 1 }, to.port };
    bool begun = false;
    {
        Guard guard(s.lock);
        s.plug.settle();
        switch (s.plug.phase) {
            case Phase::Calling: break;
            case Phase::Talking:
                if (s.answered) return EISCONN;
                if (s.plug.broken()) {
                    const i64 e = s.plug.told ? ECONNABORTED : s.plug.over() ? EPIPE : ECONNRESET;
                    s.plug.start_over();
                    return e;
                }
                s.answered = true;
                return 0;
            case Phase::Listening: return EISCONN;
            case Phase::Failed: return give_up(s);
            default:
                if (to.port == 0) return ECONNREFUSED;
                if (const Why why = s.plug.call(called(), to); why != Why::None) return error_of(why);
                begun = true;
        }
    }
    if (begun) events::stir(f);
    if (f.flags & O_NONBLOCK) return begun ? EINPROGRESS : EALREADY;
    const u64 deadline = until(s.set.write_limit);
    const i64 e = settled(t, f, s, 0, deadline);
    if (e) return e == EAGAIN ? EINPROGRESS : e;
    Guard guard(s.lock);
    if (s.plug.phase == Phase::Failed) return give_up(s);
    s.answered = true;
    return 0;
}

inline i64 accept(Thread& t, File& f, u64 at, u64 length_at, u32 flags) {
    Socket& s = of(f);
    if (flags & ~(O_NONBLOCK | O_CLOEXEC)) return EINVAL;
    if (s.plug.letters || s.family == UNIX) return EOPNOTSUPP;
    if (s.plug.phase != Phase::Listening) return EINVAL;
    File* made = new_socket(INET, STREAM, flags);
    if (!made) return ENFILE;
    Socket& visitor = of(*made);
    const u64 deadline = until(s.set.read_limit);
    for (;;) {
        i64 e = 0;
        {
            Guard guard(s.lock);
            e = s.plug.accept(&visitor.plug);
        }
        if (e > 0) break;
        if (e == 0) {
            events::ran_dry(f, events::READS);
            e = wait(t, f, s, true, false, 0, deadline);
            if (e == 0) continue;
        } else {
            e = ENETDOWN;
        }
        fs::release(made);
        return e;
    }
    visitor.answered = true;
    visitor.set = s.set;
    if (at)
        if (const i64 e = give_address(at, length_at, visitor, visitor.plug.there)) {
            fs::release(made);
            return e;
        }
    return fs::give_fd(*t.process, made, (flags & O_CLOEXEC) != 0);
}

inline i64 shutdown(File& f, u64 how) {
    Socket& s = of(f);
    if (how > 2) return EINVAL;
    {
        Guard guard(s.lock);
        s.plug.settle();
        const Phase phase = s.plug.phase;
        s.answered = s.answered || phase == Phase::Talking;
        if (phase == Phase::Listening) {
            if (how == 1) return 0;
            s.plug.shut();
            s.plug.phase = Phase::Fresh;
        } else if (phase != Phase::Talking && !s.plug.aimed) {
            s.plug.deaf = s.plug.letters && (s.plug.deaf || how != 1);
            s.plug.said_all = s.plug.letters && (s.plug.said_all || how != 0);
            return ENOTCONN;
        } else if (how != 1) {
            s.plug.deaf = true;
        }
        if (phase != Phase::Listening && how != 0 && !s.plug.said_all) {
            if (phase == Phase::Talking) s.plug.finish(false);
            else s.plug.said_all = true;
        }
    }
    events::stir(f);
    return 0;
}

inline i64 own_name(File& f, u64 at, u64 length_at, bool far) {
    Socket& s = of(f);
    Guard guard(s.lock);
    s.plug.settle();
    const Phase phase = s.plug.phase;
    if (far && !s.plug.aimed && (phase != Phase::Talking || s.plug.broken() || (s.plug.over() && s.plug.said_all))) return ENOTCONN;
    return give_address(at, length_at, s, far ? s.plug.there : s.plug.letters && s.plug.aimed && s.family == INET ? s.plug.seen : s.plug.here);
}

inline i64 message(Thread& t, File& f, u64 at, u32 flags, bool out) {
    Message m;
    Place place{};
    if (!mem::get(at, &m)) return EFAULT;
    if (m.count > MAX_VECTORS) return EMSGSIZE;
    const Parts parts{ m.parts, static_cast<u32>(m.count), {} };
    if (m.count && !m.parts) return EFAULT;
    if (out) {
        bool none = true;
        if (m.extra_bytes) return EOPNOTSUPP;
        if (m.name && m.name_bytes)
            if (const i64 e = read_address(m.name, m.name_bytes, &place, &none)) return e;
        return send(t, f, parts, flags, none ? nullptr : &place);
    }
    u32 told = 0;
    const i64 n = receive(t, f, parts, flags, &place, &told);
    if (n < 0) return n;
    u32 bytes = 0;
    if (m.name && of(f).plug.letters)
        if (const i64 e = write_address(m.name, m.name_bytes, &bytes, of(f), place)) return e;
    m.name_bytes = bytes;
    m.extra_bytes = 0;
    m.flags = told;
    return mem::put(at, m) ? n : EFAULT;
}

inline i64 messages(Thread& t, File& f, u64 list, u32 count, u32 flags, u64 limit_at, bool out) {
    u64 deadline = NEVER;
    if (limit_at) {
        Timespec limit;
        if (!mem::get(limit_at, &limit)) return EFAULT;
        if (limit.seconds < 0 || limit.nanoseconds < 0 || limit.nanoseconds >= 1000000000) return EINVAL;
        deadline = os::clock_ns() + least(static_cast<u64>(limit.seconds), 1ull << 32) * 1000000000 + static_cast<u64>(limit.nanoseconds);
    }
    count = static_cast<u32>(least(count, MOST_MESSAGES));
    for (u32 i = 0; i < count; ++i) {
        const u64 at = list + i * mem::bytes_of<ManyMessage>();
        const bool later = i && !out && (flags & ONE_IS_ENOUGH);
        const i64 n = message(t, f, at, (flags & ~ONE_IS_ENOUGH) | (later ? NO_WAIT : 0), out);
        if (n < 0) return i ? static_cast<i64>(i) : n;
        if (!mem::put(at + mem::bytes_of<Message>(), static_cast<u32>(n))) return EFAULT;
        if (os::clock_ns() >= deadline) return i + 1;
    }
    return count;
}

inline u32 switch_of(u64 level, u64 name) {
    if (level == 1) {
        switch (name) {
            case 2: return Reuse;
            case 5: return NoRoute;
            case 6: return Broadcast;
            case 9: return KeepAlive;
            case 10: return Urgent;
        }
    }
    if (level == TCP) {
        switch (name) {
            case 1: return NoDelay;
            case 3: return Cork;
            case 12: return QuickAnswer;
        }
    }
    if (level == 0 && name == 11) return TellErrors;
    return 0;
}

inline u32* number_of(Socket& s, u64 level, u64 name) {
    if (level == TCP) return name == 4 ? &s.set.idle : name == 5 ? &s.set.between : name == 6 ? &s.set.tries : nullptr;
    return level != 0 ? nullptr : name == 1 ? &s.set.service : name == 10 ? &s.set.discover : nullptr;
}

constexpr u64 SOCKET_LEVEL = 1, KIND = 3, ERROR = 4, SEND_ROOM = 7, READ_ROOM = 8, LINGER = 13, READ_LIMIT = 20, WRITE_LIMIT = 21, LISTENS = 30, PROTOCOL = 38, FAMILY = 39, LARGE_READ_LIMIT = 66, LARGE_WRITE_LIMIT = 67;

inline i64 set_option(File& f, u64 level, u64 name, u64 at, u32 bytes) {
    Socket& s = of(f);
    if (level == TCP && s.type != STREAM) return ENOPROTOOPT;
    const bool large = level == SOCKET_LEVEL && (name == LARGE_READ_LIMIT || name == LARGE_WRITE_LIMIT);
    if (large) name = name == LARGE_READ_LIMIT ? READ_LIMIT : WRITE_LIMIT;
    if (level == SOCKET_LEVEL && (name == READ_LIMIT || name == WRITE_LIMIT)) {
        Timespec time;
        if (bytes < (large ? sizeof(time) : mem::bytes_of<Timespec>())) return EINVAL;
        if (!mem::get(large && mem::g.narrow ? at | shape::LARGE : at, &time)) return EFAULT;
        if (time.nanoseconds < 0 || time.nanoseconds >= 1000000) return EDOM;
        const u64 limit = time.seconds < 0 ? 1 : least(static_cast<u64>(time.seconds), 1ull << 32) * 1000000000 + static_cast<u64>(time.nanoseconds) * 1000;
        (name == READ_LIMIT ? s.set.read_limit : s.set.write_limit) = limit ? limit : NEVER;
        return 0;
    }
    if (level == SOCKET_LEVEL && name == LINGER) {
        i32 linger[2];
        if (bytes < sizeof(linger)) return EINVAL;
        if (!mem::get(at, &linger)) return EFAULT;
        s.set.cut_short = linger[0] && linger[1] == 0;
        s.set.linger = linger[0] && linger[1] > 0 ? static_cast<u32>(linger[1]) : 0;
        return 0;
    }
    i32 value = 0;
    if (bytes < sizeof(value)) return EINVAL;
    if (!mem::get(at, &value)) return EFAULT;
    if (const u32 bit = switch_of(level, name)) {
        Guard guard(s.lock);
        s.set.on = value ? s.set.on | bit : s.set.on & ~bit;
        return 0;
    }
    if (u32* kept = number_of(s, level, name)) {
        if (value < 0 || (level == TCP && value == 0)) return EINVAL;
        *kept = static_cast<u32>(value);
        return 0;
    }
    return level == SOCKET_LEVEL && (name == SEND_ROOM || name == READ_ROOM) ? 0 : ENOPROTOOPT;
}

inline i64 get_option(File& f, u64 level, u64 name, u64 at, u64 length_at) {
    Socket& s = of(f);
    i32 room = 0;
    if (!mem::get(length_at, &room)) return EFAULT;
    if (room < 0) return EINVAL;
    if (level == TCP && s.type != STREAM) return ENOPROTOOPT;
    union {
        i32 number[2];
        i64 time[2];
    } out{};
    u32 bytes = sizeof(i32);
    if (const u32 bit = switch_of(level, name)) {
        out.number[0] = (s.set.on & bit) != 0;
    } else if (const u32* kept = number_of(s, level, name)) {
        out.number[0] = static_cast<i32>(*kept);
    } else if (level == TCP && name == 2) {
        out.number[0] = s.plug.there.home() ? 16344 : 1460;
    } else if (level != SOCKET_LEVEL) {
        return ENOPROTOOPT;
    } else {
        Guard guard(s.lock);
        switch (name) {
            case KIND: out.number[0] = s.type; break;
            case ERROR:
                s.plug.settle();
                if (s.plug.phase == Phase::Posting) s.plug.scan();
                if (s.plug.phase == Phase::Talking && !s.plug.loose && s.plug.trouble == Why::None && (s.plug.ready() & plug::WRONG)) {
                    s.plug.told = true;
                    out.number[0] = static_cast<i32>(-(s.plug.pair || !s.plug.over() ? ECONNRESET : EPIPE));
                    break;
                }
                out.number[0] = static_cast<i32>(-take_trouble(s));
                break;
            case SEND_ROOM:
            case READ_ROOM: out.number[0] = 2 * cometline::CORD_ROOM; break;
            case LINGER:
                out.number[0] = s.set.cut_short || s.set.linger;
                out.number[1] = static_cast<i32>(s.set.linger);
                bytes = 8;
                break;
            case READ_LIMIT:
            case WRITE_LIMIT:
            case LARGE_READ_LIMIT:
            case LARGE_WRITE_LIMIT: {
                const u64 limit = name == READ_LIMIT || name == LARGE_READ_LIMIT ? s.set.read_limit : s.set.write_limit;
                const Timespec time{ limit == NEVER ? 0 : static_cast<i64>(limit / 1000000000), limit == NEVER ? 0 : static_cast<i64>(limit % 1000000000 / 1000) };
                if (mem::g.narrow && name <= WRITE_LIMIT) {
                    out.number[0] = static_cast<i32>(time.seconds);
                    out.number[1] = static_cast<i32>(time.nanoseconds);
                    bytes = 8;
                    break;
                }
                out.time[0] = time.seconds;
                out.time[1] = time.nanoseconds;
                bytes = 16;
                break;
            }
            case LISTENS: out.number[0] = s.plug.phase == Phase::Listening; break;
            case PROTOCOL: out.number[0] = s.family == UNIX ? 0 : s.type == STREAM ? TCP : UDP; break;
            case FAMILY: out.number[0] = s.family; break;
            default: return ENOPROTOOPT;
        }
    }
    if (const i64 e = put_some(at, static_cast<u64>(room), &out, bytes)) return e;
    return mem::put(length_at, static_cast<u32>(least(static_cast<u64>(room), bytes))) ? 0 : EFAULT;
}

inline u32 ready(const File& f, u32 want) {
    Socket& s = of(f);
    u32 can = 0, got = 0;
    {
        Guard guard(s.lock);
        can = s.plug.ready();
    }
    if (can & plug::READS) got |= events::READS & want;
    if (can & plug::WRITES) got |= events::WRITES & want;
    if (can & plug::ENDED) got |= events::HALF & want;
    if (can & plug::GONE) got |= events::HUP;
    if (can & plug::WRONG) got |= events::ERR;
    return got;
}

inline u32 watched(const File& f, u32 want, u64* handle) {
    Socket& s = of(f);
    Guard guard(s.lock);
    *handle = s.plug.handle;
    return s.plug.watch((want & events::READS) != 0, (want & events::WRITES) != 0);
}

inline u64 waiting(const File& f) {
    const Socket& s = of(f);
    return s.plug.phase == Phase::Talking || s.plug.phase == Phase::Posting ? Os::waiting(s.plug.handle) : 0;
}

inline u32 next_bytes(const File& f) {
    Socket& s = of(f);
    Guard guard(s.lock);
    s.plug.settle();
    if (!s.plug.letters) return static_cast<u32>(waiting(f));
    cometline::Letter letter;
    if (s.plug.phase != Phase::Posting && s.plug.phase != Phase::Talking) return 0;
    if (s.type == PACKETS) return static_cast<u32>(s.plug.queued());
    return s.plug.next(&letter) == plug::Next::Letter ? letter.length : 0;
}

}
