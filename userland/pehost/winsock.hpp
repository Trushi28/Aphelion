#pragma once
#include "winmm.hpp"
#include "../include/names.hpp"
#include "../include/plug.hpp"

namespace pehost::winsock {

constexpr i32 EINTR = 10004, EACCES = 10013, EFAULT = 10014, EINVAL = 10022, EMFILE = 10024, EWOULDBLOCK = 10035, EALREADY = 10037, ENOTSOCK = 10038, EDESTADDRREQ = 10039, EMSGSIZE = 10040,
              EPROTOTYPE = 10041, ENOPROTOOPT = 10042, EPROTONOSUPPORT = 10043, ESOCKTNOSUPPORT = 10044, EOPNOTSUPP = 10045, EAFNOSUPPORT = 10047, EADDRINUSE = 10048, EADDRNOTAVAIL = 10049, ENETDOWN = 10050,
              ENETUNREACH = 10051, ECONNABORTED = 10053, ECONNRESET = 10054, ENOBUFS = 10055, EISCONN = 10056, ENOTCONN = 10057, ESHUTDOWN = 10058, ETIMEDOUT = 10060, ECONNREFUSED = 10061, EHOSTUNREACH = 10065,
              VERNOTSUPPORTED = 10092, NOTINITIALISED = 10093, TYPE_NOT_FOUND = 10109, HOST_NOT_FOUND = 11001, TRY_AGAIN = 11002, NO_RECOVERY = 11003, IO_PENDING = 997;
constexpr u32 STATUS_BUFFER_OVERFLOW = 0x80000005u, STATUS_IO_TIMEOUT = 0xC00000B5u, STATUS_INVALID_CONNECTION = 0xC0000140u, STATUS_CONNECTION_RESET = 0xC000020Du, STATUS_CONNECTION_REFUSED = 0xC0000236u,
              STATUS_NETWORK_UNREACHABLE = 0xC000023Cu, STATUS_HOST_UNREACHABLE = 0xC000023Du, STATUS_CONNECTION_ABORTED = 0xC0000241u;
constexpr i32 AF_INET = 2, AF_INET6 = 23;
constexpr u16 LINES = 1, LETTERS = 2;
constexpr i32 TCP = 6, UDP = 17;
constexpr u32 FD_READ = 1, FD_WRITE = 2, FD_ACCEPT = 8, FD_CONNECT = 0x10, FD_CLOSE = 0x20, FD_KNOWN = 0x3FF, FD_KINDS = 10;
constexpr u32 MSG_OOB = 1, MSG_PEEK = 2, MSG_WAITALL = 8;
constexpr u32 MOST_OUTSIDE = 1472;
constexpr u32 FD_SET_LIMIT = 4096;
constexpr u32 ADDRESS_MARGIN = 16;
constexpr uptr INVALID_SOCKET = ~static_cast<uptr>(0);
constexpr u32 WAKES = plug::READS | plug::ENDED | plug::GONE | plug::WRONG;

static_assert(IO_READABLE == handleabi::WAIT_READABLE && IO_WRITABLE == handleabi::WAIT_WRITABLE && IO_HANGUP == handleabi::WAIT_HANGUP);

using cometline::Place;
using cometline::Why;
using plug::Phase;

struct Os {
    static i64 handle_wait(handleabi::WaitEntry* e, u64 count, u64 ms) { return g_runtime->net->handle_wait(e, count, ms); }
    static i64 handle_close(u64 h) { return g_runtime->net->handle_close(h); }
    static i64 channel_create(u64* pair) { return g_runtime->net->channel_create(pair); }
    static i64 channel_send(u64 h, const void* b, u64 n, const u64* given, u64 count) { return g_runtime->net->channel_send(h, b, n, given, count); }
    static i64 channel_recv(u64 h, void* b, u64 room, u64* given, u64 count, bool wait) { return g_runtime->net->channel_recv(h, b, room, given, count, wait); }
    static i64 cord_create(u64 bytes, u64 flags, u64* pair) { return g_runtime->net->cord_create(bytes, flags, pair); }
    static i64 cord_finish(u64 h, u64 how) { return g_runtime->net->cord_finish(h, how); }
    static u64 waiting(u64 h) {
        fileabi::Stat st{};
        return g_runtime->net->file_stat(h, &st) == 0 ? st.size : 0;
    }
    static u32 fate(u64 h) {
        fileabi::Stat st{};
        return g_runtime->net->file_stat(h, &st) == 0 ? st.flags : 0;
    }
    static i64 file_read(u64 h, u64 offset, void* to, u64 n) { return g_runtime->net->file_read(h, offset, to, n); }
    static i64 file_write(u64 h, u64 offset, const void* from, u64 n) { return g_runtime->net->file_write(h, offset, from, n); }
};
using Plug = plug::Plug<Os>;

struct Address {
    u16 family;
    u8 port[2];
    u8 ip[4];
    u8 zero[8];
};
struct Part {
    u32 length;
    u8* at;
};
static_assert(sizeof(Address) == 16 && sizeof(Part) == 2 * sizeof(void*));

enum class Kind : u8 { Read, Write, Accept, Connect };

struct Op {
    io::Node node;
    Kind kind;
    bool aimed;
    u32 flags;
    u32 parts;
    u32 total;
    u32* told;
    Address* from;
    i32* from_length;
    Place to;
    u32 visitor;
    u32 near_room;
    Part part[1];
};

struct Settings {
    u32 on;
    bool linger, cut_short;
    u16 patience;
    u32 read_limit, write_limit;
    u32 idle, between, tries, life, service;
};

struct Socket {
    bool used, closing, unblocked, overlapped, dialled;
    u8 quiet;
    u16 type;
    u32 users;
    u32 interest;
    i32 object, port, event;
    u64 key;
    u32 mask, armed, recorded;
    i32 code[FD_KINDS];
    Settings set;
    Plug plug;
    io::Queue reads, writes;
};

struct State {
    u32 started;
    Socket sockets[MAX_SOCKETS];
    struct Books* books[sync::MAX_SLOTS + 1];
};
inline State g_net;

inline void reset() {
    u8* raw = reinterpret_cast<u8*>(&g_net);
    for (usize i = 0; i < sizeof(g_net); ++i) raw[i] = 0;
}

inline const char* called() {
    const char* name = g_world.module_path;
    for (const char* p = name; *p; ++p)
        if (*p == '\\' || *p == '/') name = p + 1;
    return name;
}

inline i32 fail(i32 error) {
    set_last_error(static_cast<u32>(error));
    return -1;
}

inline i32 error_of(Why why) {
    switch (why) {
        case Why::None: return 0;
        case Why::Refused: return ECONNREFUSED;
        case Why::Silent: return ETIMEDOUT;
        case Why::NoWay: return EHOSTUNREACH;
        case Why::NoNetwork: return ENETUNREACH;
        case Why::PortTaken: return EADDRINUSE;
        case Why::TooMany: return ENOBUFS;
        case Why::Broken: return ECONNRESET;
        case Why::Recalled: return ECONNABORTED;
        case Why::NoComet: return ENETDOWN;
        default: return EINVAL;
    }
}
inline u32 status_of(i32 error) {
    switch (error) {
        case 0: return 0;
        case ECONNREFUSED: return STATUS_CONNECTION_REFUSED;
        case ETIMEDOUT: return STATUS_IO_TIMEOUT;
        case EHOSTUNREACH: return STATUS_HOST_UNREACHABLE;
        case ENETUNREACH:
        case ENETDOWN: return STATUS_NETWORK_UNREACHABLE;
        case ECONNRESET: return STATUS_CONNECTION_RESET;
        case ENOTCONN:
        case ESHUTDOWN: return STATUS_INVALID_CONNECTION;
        case EMSGSIZE: return STATUS_BUFFER_OVERFLOW;
        case EFAULT: return STATUS_ACCESS_VIOLATION_IO;
        default: return STATUS_CONNECTION_ABORTED;
    }
}
inline u32 error_of_status(u32 status) {
    switch (status) {
        case STATUS_BUFFER_OVERFLOW: return 234;
        case STATUS_IO_TIMEOUT: return 121;
        case STATUS_CONNECTION_RESET:
        case STATUS_INVALID_CONNECTION: return 64;
        case STATUS_CONNECTION_REFUSED: return 1225;
        case STATUS_NETWORK_UNREACHABLE: return 1231;
        case STATUS_HOST_UNREACHABLE: return 1232;
        case STATUS_CONNECTION_ABORTED: return 1236;
        default: return ERROR_NOACCESS;
    }
}
inline i32 socket_error_of_status(u32 status) {
    switch (status) {
        case 0: return 0;
        case STATUS_PENDING: return ERROR_IO_INCOMPLETE;
        case STATUS_CANCELLED: return ERROR_OPERATION_ABORTED;
        case STATUS_BUFFER_OVERFLOW: return EMSGSIZE;
        case STATUS_IO_TIMEOUT: return ETIMEDOUT;
        case STATUS_CONNECTION_RESET: return ECONNRESET;
        case STATUS_INVALID_CONNECTION: return ENOTCONN;
        case STATUS_CONNECTION_REFUSED: return ECONNREFUSED;
        case STATUS_NETWORK_UNREACHABLE: return ENETUNREACH;
        case STATUS_HOST_UNREACHABLE: return EHOSTUNREACH;
        case STATUS_CONNECTION_ABORTED: return ECONNABORTED;
        default: return EFAULT;
    }
}

inline Address address_of(const Place& p) { return Address{ AF_INET, { static_cast<u8>(p.port >> 8), static_cast<u8>(p.port) }, { p.ip[0], p.ip[1], p.ip[2], p.ip[3] }, {} }; }
inline i32 read_address(const void* at, i32 bytes, Place* out) {
    if (!at || bytes < static_cast<i32>(sizeof(Address))) return EFAULT;
    const Address& a = *static_cast<const Address*>(at);
    if (a.family != AF_INET) return EAFNOSUPPORT;
    *out = Place{ { a.ip[0], a.ip[1], a.ip[2], a.ip[3] }, static_cast<u16>(names::word(a.port)) };
    return 0;
}
inline i32 write_address(void* at, i32* bytes, const Place& p) {
    if (!at) return 0;
    if (!bytes || *bytes < static_cast<i32>(sizeof(Address))) return EFAULT;
    *static_cast<Address*>(at) = address_of(p);
    *bytes = sizeof(Address);
    return 0;
}

inline u32 state(Socket& s) {
    s.plug.settle();
    if (s.type == LINES && s.plug.phase != Phase::Talking && s.plug.phase != Phase::Listening) return s.plug.phase == Phase::Failed ? plug::WRONG : 0;
    return s.plug.ready();
}

inline i32 no_line(const Socket& s) {
    return s.plug.phase == Phase::Talking ? 0 : ENOTCONN;
}

inline i32 take_line(Socket& s, const Part* part, u32 parts, u32 flags, u32* moved) {
    if (const i32 e = no_line(s)) return e;
    if (s.plug.deaf) return ESHUTDOWN;
    bool any = false;
    for (u32 i = 0; i < parts; ++i) any = any || part[i].length;
    if (!any) {
        const u32 fate = Os::fate(s.plug.handle);
        return Os::waiting(s.plug.handle) || (fate & fileabi::STAT_ENDED) ? 0 : fate & fileabi::STAT_BROKEN ? ECONNRESET : EWOULDBLOCK;
    }
    for (u32 i = 0; i < parts; ++i) {
        u32 at = 0;
        if (part[i].length) memory::open_for_write(part[i].at, part[i].length);
        while (at < part[i].length) {
            const i64 n = Os::file_read(s.plug.handle, flags & MSG_PEEK ? fileabi::PEEK | *moved : 0, part[i].at + at, part[i].length - at);
            if (n == 0) return 0;
            if (n < 0) {
                if (*moved) return 0;
                return n == handleabi::ERR_AGAIN ? EWOULDBLOCK : n == handleabi::ERR_CLOSED ? ECONNRESET : EFAULT;
            }
            at += static_cast<u32>(n);
            *moved += static_cast<u32>(n);
        }
    }
    return 0;
}

inline i32 take_letter(Socket& s, const Part* part, u32 parts, u32 flags, u32* moved, Place* from) {
    if (s.plug.phase != Phase::Posting) return EINVAL;
    if (s.plug.deaf) return ESHUTDOWN;
    cometline::Letter letter;
    plug::Next next = s.plug.next(&letter);
    while (next == plug::Next::Trouble && !s.plug.every_refusal) {
        s.plug.trouble = Why::None;
        next = s.plug.next(&letter);
    }
    switch (next) {
        case plug::Next::Nothing: return EWOULDBLOCK;
        case plug::Next::Trouble: s.plug.trouble = Why::None; return ECONNRESET;
        case plug::Next::Over: return ENETDOWN;
        case plug::Next::Letter: break;
    }
    *from = letter.place;
    for (u32 i = 0; i < parts && *moved < letter.length; ++i) {
        const u32 left = letter.length - *moved, n = part[i].length < left ? part[i].length : left;
        if (!n) continue;
        memory::open_for_write(part[i].at, n);
        if (s.plug.body(*moved, part[i].at, n) != static_cast<i64>(n)) return EFAULT;
        *moved += n;
    }
    if (!(flags & MSG_PEEK)) s.plug.drop(cometline::LETTER + static_cast<u64>(letter.length));
    return *moved < letter.length ? EMSGSIZE : 0;
}

inline i32 take(Socket& s, const Part* part, u32 parts, u32 flags, u32* moved, Place* from) {
    *from = s.plug.there;
    return s.type == LETTERS ? take_letter(s, part, parts, flags, moved, from) : take_line(s, part, parts, flags, moved);
}

inline i32 give_line(Socket& s, const Part* part, u32 parts, u32* moved) {
    if (const i32 e = no_line(s)) return e;
    if (s.plug.said_all) return ESHUTDOWN;
    if (s.plug.broken()) return ECONNRESET;
    u32 skipped = 0;
    for (u32 i = 0; i < parts; skipped += part[i++].length) {
        while (*moved < skipped + part[i].length) {
            const u32 at = *moved - skipped;
            const i64 n = Os::file_write(s.plug.handle, 0, part[i].at + at, part[i].length - at);
            if (n <= 0) return n == handleabi::ERR_AGAIN || n == 0 ? EWOULDBLOCK : n == handleabi::ERR_CLOSED ? ECONNRESET : EFAULT;
            *moved += static_cast<u32>(n);
        }
    }
    return 0;
}

inline i32 give_letter(Socket& s, const Part* part, u32 parts, u32 total, const Place* to, u32* moved) {
    if (!to && !s.plug.aimed) return ENOTCONN;
    if (s.plug.said_all) return ESHUTDOWN;
    Place target = to ? *to : s.plug.there;
    if (target.anywhere() || !target.port) return EADDRNOTAVAIL;
    if (target.number() == ~0u && !(s.set.on & 0x20)) return EACCES;
    if (total > (target.home() ? cometline::MOST_LETTER : MOST_OUTSIDE)) return EMSGSIZE;
    if (s.plug.phase == Phase::Fresh)
        if (const Why why = s.plug.bind(called(), Place{}); why != Why::None) return error_of(why);
    u8* whole = static_cast<u8*>(g_world.heap.alloc(cometline::LETTER + static_cast<u64>(total)));
    if (!whole) return ENOBUFS;
    cometline::write_letter(whole, static_cast<u16>(total), target);
    u32 at = cometline::LETTER;
    for (u32 i = 0; i < parts; ++i)
        for (u32 k = 0; k < part[i].length; ++k) whole[at++] = part[i].at[k];
    const i64 n = Os::file_write(s.plug.handle, 0, whole, at);
    g_world.heap.free(whole);
    if (n == handleabi::ERR_AGAIN) return EWOULDBLOCK;
    if (n <= 0) return n == handleabi::ERR_CLOSED ? ENETDOWN : EFAULT;
    *moved = total;
    return 0;
}

inline i32 give(Socket& s, const Part* part, u32 parts, u32 total, const Place* to, u32* moved) {
    return s.type == LETTERS ? give_letter(s, part, parts, total, to, moved) : give_line(s, part, parts, moved);
}

inline void close_plug(Socket& s) {
    if (s.set.linger && s.set.cut_short && s.type == LINES && s.plug.phase == Phase::Talking) s.plug.finish(true);
    s.plug.shut();
}

inline void leave(Socket& s) {
    if (--s.users || !s.closing) return;
    close_plug(s);
    s = Socket{};
}

inline void finish_op(Socket& s, Op* op, i32 error) { io::settle(&op->node, s.object, s.port, s.key, op->node.done, status_of(error)); }

inline i32 serve_accept(Socket& s, Op* op) {
    if (s.plug.phase != Phase::Listening) return EINVAL;
    Plug visitor{};
    const i64 r = s.plug.accept(&visitor);
    if (r == 0) return EWOULDBLOCK;
    if (r < 0) return Plug::look(s.plug.handle, handleabi::WAIT_HANGUP, 0) ? ECONNABORTED : EINTR;
    Socket& to = g_net.sockets[op->visitor];
    if (to.closing || (to.plug.phase != Phase::Fresh && to.plug.phase != Phase::Bound)) {
        visitor.shut();
        return ECONNABORTED;
    }
    to.plug.shut();
    to.plug = visitor;
    Address* a = reinterpret_cast<Address*>(op->part[0].at);
    memory::open_for_write(a, op->near_room + sizeof(Address));
    a[0] = address_of(visitor.here);
    *reinterpret_cast<Address*>(op->part[0].at + op->near_room) = address_of(visitor.there);
    return 0;
}

inline i32 serve_connect(Socket& s, Op* op) {
    if (s.plug.phase == Phase::Calling) return EWOULDBLOCK;
    if (s.plug.phase == Phase::Failed) return error_of(s.plug.trouble);
    return op->total ? give_line(s, op->part, 1, &op->node.done) : no_line(s);
}

inline i32 serve_read(Socket& s, Op* op) {
    Place from{};
    u32 done = 0;
    const i32 e = take(s, op->part, op->parts, op->flags, &done, &from);
    if (e == EWOULDBLOCK) return e;
    op->node.done = done;
    if (op->told) *op->told = 0;
    if (op->from && op->from_length) (void)write_address(op->from, op->from_length, from);
    return e;
}

inline i32 serve_op(Socket& s, Op* op) {
    switch (op->kind) {
        case Kind::Accept: return serve_accept(s, op);
        case Kind::Connect: return serve_connect(s, op);
        case Kind::Read: return serve_read(s, op);
        case Kind::Write: return give(s, op->part, op->parts, op->total, op->aimed ? &op->to : nullptr, &op->node.done);
    }
    return EINVAL;
}

inline void end_op(Socket& s, Op* op, i32 error) {
    if (op->kind == Kind::Accept) leave(g_net.sockets[op->visitor]);
    finish_op(s, op, error);
}

inline void serve_queue(Socket& s, io::Queue& q) {
    while (q.first) {
        Op* op = reinterpret_cast<Op*>(q.first);
        const i32 e = serve_op(s, op);
        if (e == EWOULDBLOCK) return;
        if (e == EINTR) continue;
        q.pop();
        end_op(s, op, e);
    }
}

inline void note(Socket& s, u32 bit, i32 code) {
    if (!(s.mask & s.armed & bit)) return;
    s.armed &= ~bit;
    s.recorded |= bit;
    s.code[__builtin_ctz(bit)] = code;
    objects::table().items[s.event].signaled = true;
    objects::changed();
}

inline void note_all(Socket& s, u32 can) {
    if (s.dialled && s.plug.phase != Phase::Calling) {
        s.dialled = false;
        note(s, FD_CONNECT, s.plug.phase == Phase::Failed ? error_of(s.plug.trouble) : 0);
    }
    if (s.plug.phase == Phase::Listening) return can & plug::READS ? note(s, FD_ACCEPT, 0) : void();
    if (s.plug.phase != Phase::Talking && s.plug.phase != Phase::Posting) return;
    const bool broken = s.type == LINES && (can & plug::GONE) && s.plug.broken();
    const bool data = (can & plug::READS) && !broken && (s.type == LETTERS || Os::waiting(s.plug.handle));
    if (data) note(s, FD_READ, 0);
    if ((can & plug::WRITES) && !broken) note(s, FD_WRITE, 0);
    if (s.type == LINES && !data && (can & plug::ENDED) && !s.plug.deaf) note(s, FD_CLOSE, broken ? ECONNRESET : 0);
}

inline bool wakes(u32 can, u32 interest) {
    return ((interest & plug::READS) && (can & WAKES)) || ((interest & plug::WRITES) && (can & (plug::WRITES | plug::GONE | plug::WRONG))) || ((interest & plug::GONE) && (can & (plug::GONE | plug::WRONG)));
}

inline void serve_socket(Socket& s) {
    s.plug.settle();
    serve_queue(s, s.reads);
    serve_queue(s, s.writes);
    if (!s.interest && s.event == io::NONE) return;
    const u32 can = state(s);
    if (s.event != io::NONE) note_all(s, can);
    if (!wakes(can, s.interest)) return;
    s.interest = 0;
    objects::changed();
}

inline void serve() {
    for (Socket& s : g_net.sockets)
        if (s.used && !s.closing) serve_socket(s);
}

inline u32 gather(IoWait* list) {
    u32 n = 0;
    for (Socket& s : g_net.sockets) {
        if (!s.used || s.closing) continue;
        bool reads = s.reads.first || (s.interest & plug::READS), writes = s.writes.first || (s.interest & plug::WRITES);
        const u32 armed = s.event == io::NONE ? 0 : s.mask & s.armed;
        const bool ends = s.interest & plug::GONE;
        if (!reads && !writes && !armed && !ends) continue;
        if (armed) {
            const u32 can = state(s);
            reads = reads || ((armed & (FD_READ | FD_ACCEPT | FD_CLOSE)) && !(can & WAKES));
            writes = writes || ((armed & FD_CONNECT) && s.dialled) || ((armed & FD_WRITE) && s.plug.phase != Phase::Listening && !(can & (plug::WRITES | plug::GONE | plug::WRONG)));
        }
        if (!reads && !writes && !ends) continue;
        if (const u32 bits = s.plug.watch(reads, writes)) list[n++] = IoWait{ s.plug.handle, bits, 0 };
    }
    return n;
}

inline u32 busy() {
    u32 n = 0;
    for (const Socket& s : g_net.sockets) n += s.used && !s.closing && (s.reads.first || s.writes.first || s.interest || (s.mask & s.armed)) ? 1 : 0;
    return n;
}

inline void drop_event(Socket& s) {
    if (s.event != io::NONE) objects::unref(s.event);
    s.event = io::NONE;
    s.mask = s.armed = s.recorded = 0;
}

inline u32 cancel_queue(Socket& s, io::Queue& q, const void* only) {
    io::Queue kept{};
    u32 n = 0;
    while (io::Node* node = q.pop()) {
        if (only && node->overlapped != only) {
            kept.push(node);
            continue;
        }
        Op* op = reinterpret_cast<Op*>(node);
        if (op->kind == Kind::Accept) leave(g_net.sockets[op->visitor]);
        io::settle(node, s.object, s.port, s.key, node->done, STATUS_CANCELLED);
        ++n;
    }
    q = kept;
    return n;
}
inline u32 cancel(u32 index, const void* only) {
    Socket& s = g_net.sockets[index];
    const u32 n = cancel_queue(s, s.reads, only) + cancel_queue(s, s.writes, only);
    io::recount();
    if (n) io::kick();
    return n;
}

inline void release(u32 index) {
    Socket& s = g_net.sockets[index];
    (void)cancel(index, nullptr);
    drop_event(s);
    const i32 port = s.port;
    s.port = s.object = io::NONE;
    s.closing = true;
    ++s.users;
    leave(s);
    objects::changed();
    io::recount();
    io::kick();
    if (port != io::NONE) objects::unref(port);
}

inline bool attach(u32 index, i32 port, u64 key) {
    Socket& s = g_net.sockets[index];
    if (!s.overlapped || s.port != io::NONE) return false;
    if (port == io::NONE) return true;
    s.port = port;
    s.key = key;
    return true;
}

struct Use {
    Socket* s = nullptr;

    explicit Use(u64 handle) {
        sync::Host guard;
        if (!g_net.started) {
            fail(NOTINITIALISED);
            return;
        }
        const i32 index = io::socket_of(handle);
        if (index == io::NONE) {
            fail(ENOTSOCK);
            return;
        }
        s = &g_net.sockets[index];
        ++s->users;
    }
    ~Use() {
        if (!s) return;
        sync::Host guard;
        leave(*s);
    }
    Use(const Use&) = delete;
    Use& operator=(const Use&) = delete;
    explicit operator bool() const { return s != nullptr; }
    Socket* operator->() const { return s; }
    Socket& operator*() const { return *s; }
};

inline u64 limit_of(u32 milliseconds) { return milliseconds ? milliseconds : sync::FOREVER; }

template <class Attempt>
i32 until(Socket& s, u32 want, u64 limit, bool waits, Attempt attempt) {
    auto once = [&] {
        sync::Host guard;
        return attempt();
    };
    i32 e = once();
    if (e != EWOULDBLOCK || !waits) return e;
    sync::Deadline deadline(limit);
    for (;;) {
        const u32 epoch = sync::load(&objects::table().epoch);
        {
            sync::Host guard;
            if (s.closing) return EINTR;
            if (!io::start()) return ENOBUFS;
            s.interest |= want;
            io::recount();
        }
        e = once();
        if (e != EWOULDBLOCK) return e;
        io::kick();
        if (!io::wait_change(epoch, deadline)) return ETIMEDOUT;
    }
}

inline void rearm(Socket& s, u32 bits) {
    if (s.event == io::NONE) return;
    sync::Host guard;
    s.armed |= bits;
    io::recount();
    io::kick();
}

inline u64 make(u16 type, bool overlapped, const Plug* plug, i32* error) {
    sync::Host guard;
    Socket* s = nullptr;
    for (Socket& one : g_net.sockets)
        if (!one.used && !s) s = &one;
    *error = EMFILE;
    if (!s) return INVALID_SOCKET;
    *s = Socket{};
    s->used = true;
    s->type = type;
    s->overlapped = overlapped;
    s->object = s->port = s->event = io::NONE;
    s->set.idle = 7200;
    s->set.between = 1;
    s->set.tries = 10;
    s->set.life = 128;
    if (plug) s->plug = *plug;
    s->plug.letters = type == LETTERS;
    s->plug.every_refusal = type == LETTERS;
    const u64 handle = io::new_handle(sync::OBJ_SOCKET, static_cast<u32>(s - g_net.sockets), true);
    if (!handle) {
        *s = Socket{};
        return INVALID_SOCKET;
    }
    objects::resolve(handle, &s->object);
    *error = 0;
    return handle;
}

inline i32 total_of(const Part* part, u32 parts, u32* total) {
    u64 n = 0;
    if (parts && !part) return EFAULT;
    for (u32 i = 0; i < parts; ++i) {
        if (part[i].length && !part[i].at) return EFAULT;
        n += part[i].length;
    }
    if (n > 0x7FFFFFFF) return ENOBUFS;
    *total = static_cast<u32>(n);
    return 0;
}

inline Op* make_op(Socket& s, Overlapped* ov, Kind kind, const Part* part, u32 parts, u32 total, i32* error) {
    u32 why = 0;
    Op* op = reinterpret_cast<Op*>(io::make_node(ov, s.object, &why, sizeof(Op) + sizeof(Part) * static_cast<u64>(parts)));
    if (!op) {
        *error = why == ERROR_INVALID_HANDLE ? EINVAL : ENOBUFS;
        return nullptr;
    }
    op->kind = kind;
    op->aimed = false;
    op->flags = 0;
    op->parts = parts;
    op->total = total;
    op->told = nullptr;
    op->from = nullptr;
    op->from_length = nullptr;
    op->to = Place{};
    op->visitor = op->near_room = 0;
    for (u32 i = 0; i < parts; ++i) op->part[i] = part[i];
    return op;
}

inline i32 submit(Socket& s, Op* op, u32* moved) {
    io::Queue& q = op->kind == Kind::Read || op->kind == Kind::Accept ? s.reads : s.writes;
    i32 e = EWOULDBLOCK;
    if (!q.first) {
        do e = serve_op(s, op);
        while (e == EINTR);
    }
    if (e == EWOULDBLOCK) {
        q.push(&op->node);
        io::recount();
        io::kick();
        return IO_PENDING;
    }
    const u32 done = op->node.done;
    if (e == 0) {
        if (s.quiet & 1) op->node.packet = false;
        if (moved) *moved = done;
        end_op(s, op, 0);
        return 0;
    }
    if (op->kind == Kind::Accept) leave(g_net.sockets[op->visitor]);
    if (e == EMSGSIZE && op->kind == Kind::Read) {
        finish_op(s, op, e);
        return IO_PENDING;
    }
    op->node.packet = false;
    io::settle(&op->node, io::NONE, io::NONE, 0, 0, status_of(e));
    return e;
}

inline i32 receive(Socket& s, const Part* part, u32 parts, u32* flags, u32* moved, Address* from, i32* from_length, Overlapped* ov) {
    u32 total = 0;
    const u32 how = flags ? *flags : 0;
    if (const i32 e = total_of(part, parts, &total)) return e;
    if (how & MSG_OOB) return s.type == LETTERS ? EOPNOTSUPP : EINVAL;
    if (ov) {
        sync::Host guard;
        i32 e = 0;
        if (!s.overlapped) return EINVAL;
        if (!io::start()) return ENOBUFS;
        Op* op = make_op(s, ov, Kind::Read, part, parts, total, &e);
        if (!op) return e;
        op->flags = how;
        op->told = flags;
        op->from = from;
        op->from_length = from_length;
        e = submit(s, op, moved);
        if (s.event != io::NONE) s.armed |= FD_READ, io::kick();
        return e;
    }
    Place place{};
    u32 done = 0;
    i32 e = until(s, plug::READS, limit_of(s.set.read_limit), !s.unblocked, [&] {
        u32 more = 0;
        Part rest{};
        const bool whole = (how & MSG_WAITALL) && !(how & MSG_PEEK) && s.type == LINES && parts == 1;
        if (whole) rest = Part{ total - done, part[0].at + done };
        const i32 r = take(s, whole ? &rest : part, parts, how, &more, &place);
        done += more;
        if (r == 0 && whole && more && done < total) return s.plug.over() && !Os::waiting(s.plug.handle) ? 0 : EWOULDBLOCK;
        return r;
    });
    rearm(s, FD_READ);
    if (done && (e == EWOULDBLOCK || e == ETIMEDOUT)) e = 0;
    if (moved) *moved = done;
    if (flags) *flags = 0;
    if ((e == 0 || e == EMSGSIZE) && from && from_length)
        if (const i32 bad = write_address(from, from_length, place)) return bad;
    return e;
}

inline i32 send_all(Socket& s, const Part* part, u32 parts, u32 flags, u32* moved, const Place* to, Overlapped* ov) {
    u32 total = 0;
    if (const i32 e = total_of(part, parts, &total)) return e;
    if (flags & MSG_OOB) return EOPNOTSUPP;
    if (ov) {
        sync::Host guard;
        i32 e = 0;
        if (!s.overlapped) return EINVAL;
        if (!io::start()) return ENOBUFS;
        Op* op = make_op(s, ov, Kind::Write, part, parts, total, &e);
        if (!op) return e;
        op->aimed = to != nullptr;
        if (to) op->to = *to;
        return submit(s, op, moved);
    }
    u32 done = 0;
    i32 e = until(s, plug::WRITES, limit_of(s.set.write_limit), !s.unblocked, [&] { return give(s, part, parts, total, to, &done); });
    if (e == EWOULDBLOCK) {
        rearm(s, FD_WRITE);
        if (done) e = 0;
    }
    if (moved) *moved = done;
    return e;
}

inline i32 transfer(u64 handle, u8* at, u32 length, u32* moved, void* overlapped, bool write) {
    Use use(handle);
    if (!use) return 0;
    const Part part{ length, at };
    u32 flags = 0;
    const i32 e = write ? send_all(*use, &part, 1, 0, moved, nullptr, static_cast<Overlapped*>(overlapped)) : receive(*use, &part, 1, &flags, moved, nullptr, nullptr, static_cast<Overlapped*>(overlapped));
    if (e == 0) return 1;
    set_last_error(e == IO_PENDING ? ERROR_IO_PENDING : error_of_status(status_of(e)));
    return 0;
}

inline i32 dial(Socket& s, const Place& to) {
    if (to.anywhere() || !to.port) return EADDRNOTAVAIL;
    s.plug.settle();
    switch (s.plug.phase) {
        case Phase::Calling: return EALREADY;
        case Phase::Talking: return EISCONN;
        case Phase::Listening: return EINVAL;
        case Phase::Failed: s.plug.start_over(); break;
        default: break;
    }
    s.dialled = true;
    return error_of(s.plug.call(called(), to));
}

inline i32 connect(Socket& s, const Place& to) {
    if (s.type == LETTERS) {
        sync::Host guard;
        if (to.anywhere() && !to.port) {
            s.plug.aimed = false;
            return 0;
        }
        if (to.anywhere() || !to.port) return EADDRNOTAVAIL;
        return error_of(s.plug.aim(called(), to));
    }
    {
        sync::Host guard;
        if (const i32 e = dial(s, to)) return e;
    }
    rearm(s, FD_CONNECT | FD_READ | FD_WRITE | FD_CLOSE);
    if (s.unblocked) {
        sync::Host guard;
        (void)io::start();
        return EWOULDBLOCK;
    }
    return until(s, plug::WRITES, sync::FOREVER, true, [&] {
        s.plug.settle();
        if (s.plug.phase == Phase::Calling) return EWOULDBLOCK;
        return s.plug.phase == Phase::Failed ? error_of(s.plug.trouble) : 0;
    });
}

inline u64 accept(Socket& s, Address* from, i32* from_length, i32* error) {
    Plug visitor{};
    *error = until(s, plug::READS, sync::FOREVER, !s.unblocked, [&] {
        if (s.plug.phase != Phase::Listening) return EINVAL;
        for (;;) {
            const i64 r = s.plug.accept(&visitor);
            if (r > 0) return 0;
            if (r == 0) return EWOULDBLOCK;
            if (Plug::look(s.plug.handle, handleabi::WAIT_HANGUP, 0)) return ENETDOWN;
        }
    });
    rearm(s, FD_ACCEPT);
    if (*error) return INVALID_SOCKET;
    const Place there = visitor.there;
    const u64 handle = make(LINES, s.overlapped, &visitor, error);
    if (handle == INVALID_SOCKET) {
        visitor.shut();
        return handle;
    }
    if (from) (void)write_address(from, from_length, there);
    sync::Host guard;
    Socket& made = g_net.sockets[io::socket_of(handle)];
    made.unblocked = s.unblocked;
    made.set = s.set;
    if (s.event != io::NONE) {
        made.event = s.event;
        ++objects::table().items[made.event].refs;
        made.mask = made.armed = s.mask;
        io::recount();
        io::kick();
    }
    return handle;
}

inline names::Say look_up(const char* name, names::Answer* to) {
    to->count = 0;
    u8* room = static_cast<u8*>(g_world.heap.alloc(cometline::LETTER + names::MOST_QUESTION + names::MOST_ANSWER));
    if (!room) return names::Say::TryAgain;
    u8* asked = room + cometline::LETTER;
    u8* heard = asked + names::MOST_QUESTION;
    Plug line{};
    line.letters = true;
    const Place there{ { 127, 0, 0, 1 }, names::PORT };
    names::Say said = names::Say::TryAgain;
    u16 id = static_cast<u16>(reinterpret_cast<u64>(room) >> 4);
    u32 chance = 0;
    if (ucrt::rand_s(&chance) == 0) id = static_cast<u16>(chance);
    const u32 n = names::question(name, id, asked);
    if (!n) said = names::Say::NoSuchName;
    else if (line.aim(called(), there) == Why::None) {
        for (u32 turn = 0; turn < names::TRIES && said == names::Say::TryAgain; ++turn) {
            cometline::write_letter(room, static_cast<u16>(n), there);
            if (Os::file_write(line.handle, 0, room, cometline::LETTER + n) < 0) break;
            sync::Deadline deadline(names::PATIENCE_MS);
            for (;;) {
                cometline::Letter letter;
                const plug::Next next = line.next(&letter);
                if (next == plug::Next::Nothing) {
                    if (deadline.expired() || !Plug::look(line.handle, handleabi::WAIT_READABLE | handleabi::WAIT_HANGUP, deadline.remaining())) break;
                    continue;
                }
                if (next != plug::Next::Letter) {
                    turn = names::TRIES;
                    break;
                }
                const u32 bytes = letter.length < names::MOST_ANSWER ? letter.length : names::MOST_ANSWER;
                const bool whole = line.body(0, heard, bytes) == static_cast<i64>(bytes);
                line.drop(cometline::LETTER + static_cast<u64>(letter.length));
                names::read(heard, whole ? bytes : 0, asked, n, to);
                if (to->say == names::Say::NotMine) continue;
                said = to->say;
                break;
            }
        }
    }
    line.shut();
    g_world.heap.free(room);
    return said;
}

inline constexpr char OWN_NAME[] = "aphelion";

inline i32 host_named(const char* name, bool digits_only, names::Answer* to) {
    u32 n = 0;
    to->count = 0;
    for (; name[n] && n < names::MOST_NAME; ++n) to->name[n] = name[n];
    to->name[n] = 0;
    if (names::number(name, to->ip[0])) {
        to->count = 1;
        return 0;
    }
    if (digits_only) return HOST_NOT_FOUND;
    const bool own = !*name || names::same(name, OWN_NAME);
    if (own || names::same(name, "localhost") || names::same(name, "localhost.")) {
        cometline::State now{};
        const bool out = own && Plug::state(called(), &now) == Why::None && now.address;
        const u8 home[4] = { 127, 0, 0, 1 };
        for (u32 i = 0; i < 4; ++i) to->ip[0][i] = out ? now.here.ip[i] : home[i];
        to->count = 1;
        return 0;
    }
    switch (look_up(name, to)) {
        case names::Say::Found: return 0;
        case names::Say::TryAgain: return TRY_AGAIN;
        case names::Say::Nonsense: return NO_RECOVERY;
        default: return HOST_NOT_FOUND;
    }
}

struct AddrInfo {
    i32 flags, family, type, protocol;
    uptr length;
    void* name;
    Address* address;
    AddrInfo* next;
};
static_assert(sizeof(AddrInfo) == (sizeof(void*) == 8 ? 48 : 32));

inline void drop_info(AddrInfo* list) {
    while (list) {
        AddrInfo* next = list->next;
        if (list->name) g_world.heap.free(list->name);
        g_world.heap.free(list);
        list = next;
    }
}

inline i32 info(const char* host, const char* service, const AddrInfo* hints, AddrInfo** out, bool wide) {
    if (!out) return EFAULT;
    *out = nullptr;
    const AddrInfo want = hints ? *hints : AddrInfo{};
    const bool passive = want.flags & 1, named = want.flags & 2;
    if (!host && (!service || !*service)) return HOST_NOT_FOUND;
    if (want.length || want.name || want.address || want.next || (want.flags & ~0xFCD0F) || (named && !host)) return EINVAL;
    if (want.family && want.family != AF_INET && want.family != AF_INET6) return EAFNOSUPPORT;
    if (want.type < 0 || want.type > 3) return ESOCKTNOSUPPORT;
    const bool letters = want.type != LINES && (!want.protocol || want.protocol == UDP), lines = want.type != LETTERS && (!want.protocol || want.protocol == TCP);
    if (want.type != 3 && !letters && !lines) return ESOCKTNOSUPPORT;
    u32 port = 0;
    if (service && *service && !names::port_number(service, &port)) {
        const names::Service* s = want.flags & 8 ? nullptr : names::service_named(service, lines, letters);
        if (!s) return want.flags & 8 ? HOST_NOT_FOUND : TYPE_NOT_FOUND;
        port = s->port;
    }
    if (want.family == AF_INET6) return HOST_NOT_FOUND;
    names::Answer found;
    if (host) {
        if (const i32 e = host_named(host, want.flags & 4, &found)) return e;
    } else {
        const u8 own[4] = { static_cast<u8>(passive ? 0 : 127), 0, 0, static_cast<u8>(passive ? 0 : 1) };
        for (u32 i = 0; i < 4; ++i) found.ip[0][i] = own[i];
        found.count = 1;
    }
    AddrInfo** at = out;
    for (u32 i = 0; i < found.count; ++i) {
        AddrInfo* one = static_cast<AddrInfo*>(g_world.heap.alloc(sizeof(AddrInfo) + sizeof(Address)));
        void* name = nullptr;
        if (one && named && !i) {
            const u32 n = detail::text_length(found.name) + 1;
            name = g_world.heap.alloc(wide ? 2ull * n : n);
            for (u32 k = 0; name && k < n; ++k) {
                if (wide) static_cast<u16*>(name)[k] = static_cast<u8>(found.name[k]);
                else static_cast<char*>(name)[k] = found.name[k];
            }
        }
        if (!one || (named && !i && !name)) {
            if (one) g_world.heap.free(one);
            drop_info(*out);
            *out = nullptr;
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        *one = AddrInfo{ 0, AF_INET, want.type, want.protocol, sizeof(Address), name, reinterpret_cast<Address*>(one + 1), nullptr };
        const Place place{ { found.ip[i][0], found.ip[i][1], found.ip[i][2], found.ip[i][3] }, static_cast<u16>(port) };
        *one->address = address_of(place);
        *at = one;
        at = &one->next;
    }
    return 0;
}

struct HostEntry {
    char* name;
    char** aliases;
    i16 family, length;
    char** list;
};
struct ServiceEntry {
    char* name;
    char** aliases;
#ifdef __i386__
    i16 port;
    char* protocol;
#else
    char* protocol;
    i16 port;
#endif
};
struct ProtocolEntry {
    char* name;
    char** aliases;
    i16 number;
};
struct Books {
    names::Answer found;
    char* list[names::MOST_FOUND + 1];
    char* none;
    HostEntry host;
    ServiceEntry service;
    ProtocolEntry protocol;
    char text[16];
};
static_assert(sizeof(HostEntry) == 4 * sizeof(void*) && sizeof(ServiceEntry) == 4 * sizeof(void*));

inline Books* books() {
    Books*& mine = g_net.books[&sync::current() - sync::g_sync.slots];
    if (!mine) mine = static_cast<Books*>(g_world.heap.alloc(sizeof(Books)));
    if (mine) mine->none = nullptr;
    else set_last_error(ENOBUFS);
    return mine;
}

inline HostEntry* host_entry(const char* name) {
    Books* b = books();
    if (!b) return nullptr;
    if (const i32 e = host_named(name, false, &b->found)) {
        fail(e);
        return nullptr;
    }
    for (u32 i = 0; i < b->found.count; ++i) b->list[i] = reinterpret_cast<char*>(b->found.ip[i]);
    b->list[b->found.count] = nullptr;
    b->host = { b->found.name, &b->none, AF_INET, 4, b->list };
    return &b->host;
}

inline ServiceEntry* service_entry(const names::Service* s, const char* protocol) {
    Books* b = s ? books() : nullptr;
    if (!b) {
        if (!s) fail(11004);
        return nullptr;
    }
    const bool lines = protocol ? names::same(protocol, "tcp") : s->lines;
    b->service.name = const_cast<char*>(s->name);
    b->service.aliases = &b->none;
    b->service.protocol = const_cast<char*>(lines ? "tcp" : "udp");
    b->service.port = static_cast<i16>(s->port << 8 | s->port >> 8);
    return &b->service;
}

inline ProtocolEntry* protocol_entry(const char* name, i32 number) {
    static constexpr struct { const char* name; i32 number; } known[] = { { "ip", 0 }, { "icmp", 1 }, { "tcp", TCP }, { "udp", UDP } };
    for (const auto& one : known) {
        if (name ? !names::same(one.name, name) : one.number != number) continue;
        Books* b = books();
        if (!b) return nullptr;
        b->protocol = { const_cast<char*>(one.name), &b->none, static_cast<i16>(one.number) };
        return &b->protocol;
    }
    fail(11004);
    return nullptr;
}

inline i32 name_info(const Address* a, i32 bytes, char* host, u32 host_room, char* service, u32 service_room, i32 flags) {
    Place p{};
    if (const i32 e = read_address(a, bytes, &p)) return e;
    if ((!host || !host_room) && (!service || !service_room)) return HOST_NOT_FOUND;
    char text[64];
    auto put = [&](const char* from, char* to, u32 room) {
        u32 n = 0;
        while (from[n]) ++n;
        if (n >= room) return ERROR_INSUFFICIENT_BUFFER;
        for (u32 i = 0; i <= n; ++i) to[i] = from[i];
        return 0u;
    };
    if (service && service_room) {
        const names::Service* s = flags & 8 ? nullptr : names::service_at(p.port, !(flags & 0x10), flags & 0x10);
        names::show_number(p.port, text);
        if (const u32 e = put(s ? s->name : text, service, service_room)) return static_cast<i32>(e);
    }
    if (host && host_room) {
        names::show(p.ip, text);
        const bool home = p.number() == 0x7F000001 && !(flags & 2);
        if (!home && (flags & 4) && !(flags & 2)) return HOST_NOT_FOUND;
        if (const u32 e = put(home ? OWN_NAME : text, host, host_room)) return static_cast<i32>(e);
    }
    return 0;
}

struct FdSet {
    u32 count;
    uptr list[1];
};
struct PollEntry {
    uptr socket;
    i16 wanted;
    i16 got;
};
static_assert(sizeof(PollEntry) == 2 * sizeof(void*));

inline i32 choose(FdSet* read, FdSet* write, FdSet* odd, u64 limit) {
    FdSet* const sets[3] = { read, write, odd };
    u32 all = 0;
    for (const FdSet* set : sets) {
        if (set && set->count > FD_SET_LIMIT) return fail(EINVAL);
        all += set ? set->count : 0;
    }
    if (!all) return fail(EINVAL);
    u8* hit = static_cast<u8*>(g_world.heap.alloc(all));
    if (!hit) return fail(ENOBUFS);
    sync::Deadline deadline(limit);
    i32 result = 0;
    for (;;) {
        const u32 epoch = sync::load(&objects::table().epoch);
        i32 found = 0;
        i32 error = 0;
        {
            sync::Host guard;
            if (!io::start()) error = ENOBUFS;
            u32 at = 0;
            for (u32 which = 0; which < 3 && !error; ++which) {
                for (u32 i = 0; sets[which] && i < sets[which]->count && !error; ++i) {
                    const i32 index = io::socket_of(sets[which]->list[i]);
                    if (index == io::NONE) {
                        error = ENOTSOCK;
                        break;
                    }
                    Socket& s = g_net.sockets[index];
                    const u32 can = state(s);
                    const bool failed = s.plug.phase == Phase::Failed;
                    const bool yes = which == 0 ? !failed && (can & WAKES) : which == 1 ? !failed && (can & plug::WRITES) : failed;
                    hit[at++] = yes;
                    found += yes;
                    if (!yes) s.interest |= which == 0 ? plug::READS : plug::WRITES;
                }
            }
            io::recount();
        }
        if (error) {
            result = fail(error);
            break;
        }
        if (found || limit == 0 || deadline.expired()) {
            u32 at = 0;
            for (FdSet* set : sets) {
                if (!set) continue;
                u32 kept = 0;
                for (u32 i = 0, n = set->count; i < n; ++i)
                    if (hit[at++]) set->list[kept++] = set->list[i];
                set->count = kept;
            }
            result = found;
            break;
        }
        io::kick();
        (void)io::wait_change(epoch, deadline);
    }
    g_world.heap.free(hit);
    return result;
}

inline i32 poll(PollEntry* list, u32 count, i32 milliseconds) {
    if (!list || !count) return fail(EINVAL);
    sync::Deadline deadline(milliseconds < 0 ? sync::FOREVER : static_cast<u64>(milliseconds));
    for (;;) {
        const u32 epoch = sync::load(&objects::table().epoch);
        i32 found = 0;
        {
            sync::Host guard;
            if (!io::start()) return fail(ENOBUFS);
            for (u32 i = 0; i < count; ++i) {
                PollEntry& e = list[i];
                e.got = 0;
                if (e.socket == INVALID_SOCKET || static_cast<i64>(static_cast<iptr>(e.socket)) < 0) continue;
                const i32 index = io::socket_of(e.socket);
                if (index == io::NONE) {
                    e.got = 4;
                    ++found;
                    continue;
                }
                Socket& s = g_net.sockets[index];
                const u32 can = state(s);
                i16 got = 0;
                if (s.plug.phase == Phase::Failed) got = 0x13;
                else {
                    const bool over = s.type == LINES && (can & plug::ENDED) && s.plug.phase == Phase::Talking;
                    const bool broken = over && s.plug.broken();
                    if ((can & plug::READS) && !broken && (s.type != LINES || s.plug.phase != Phase::Talking || Os::waiting(s.plug.handle))) got |= 0x100;
                    if (can & plug::WRITES) got |= 0x10;
                    if (over) got |= broken ? 3 : 2;
                }
                got &= static_cast<i16>(e.wanted | 7);
                e.got = got;
                found += got != 0;
                if (!got) s.interest |= (e.wanted & 0x300 ? plug::READS : 0) | (e.wanted & 0x10 ? plug::WRITES : 0) | plug::GONE;
            }
            io::recount();
        }
        if (found || milliseconds == 0 || deadline.expired()) return found;
        io::kick();
        (void)io::wait_change(epoch, deadline);
    }
}

struct Protocol {
    u32 flags[4], provider;
    u8 id[16];
    u32 entry;
    i32 chain;
    u32 links[7];
    i32 version, family, most, least, type, protocol, offset, order, security;
    u32 message, reserved;
};
template <class Char>
struct ProtocolInfo {
    Protocol about;
    Char name[256];
};
static_assert(sizeof(ProtocolInfo<u16>) == 628 && sizeof(ProtocolInfo<char>) == 372);

template <class Char>
void describe(ProtocolInfo<Char>* out, u16 type) {
    const bool lines = type == LINES;
    *out = ProtocolInfo<Char>{};
    out->about.flags[0] = lines ? 0x20026 : 0x20209;
    out->about.provider = 8;
    out->about.entry = lines ? 1001 : 1002;
    out->about.chain = 1;
    out->about.version = 2;
    out->about.family = AF_INET;
    out->about.most = out->about.least = sizeof(Address);
    out->about.type = type;
    out->about.protocol = lines ? TCP : UDP;
    out->about.message = lines ? 0 : cometline::MOST_LETTER;
    const char* name = lines ? "Comet [TCP/IP]" : "Comet [UDP/IP]";
    for (u32 i = 0; name[i]; ++i) out->name[i] = static_cast<Char>(name[i]);
}

template <class Char>
i32 protocols(const i32* wanted, ProtocolInfo<Char>* out, u32* bytes) {
    if (!bytes) return fail(EFAULT);
    const u16 types[2] = { LINES, LETTERS };
    u32 n = 0;
    ProtocolInfo<Char> found[2];
    for (const u16 type : types) {
        bool yes = !wanted;
        for (const i32* w = wanted; w && *w; ++w) yes = yes || *w == (type == LINES ? TCP : UDP);
        if (yes) describe(&found[n++], type);
    }
    const u32 need = n * static_cast<u32>(sizeof(found[0]));
    if (*bytes < need || (need && !out)) {
        *bytes = need;
        return fail(ENOBUFS);
    }
    for (u32 i = 0; i < n; ++i) out[i] = found[i];
    return static_cast<i32>(n);
}

}

namespace pehost::win32 {

namespace deeds {

using namespace winsock;

inline i32 done(i32 error) { return error ? fail(error) : 0; }

struct Text {
    char at[256];

    bool take(const u16* wide) {
        u32 n = 0;
        while (wide[n] && n < sizeof(at)) ++n;
        const i64 w = n < sizeof(at) ? codec::utf16_to_utf8(wide, n, reinterpret_cast<u8*>(at), sizeof(at) - 1, false) : -1;
        if (w < 0) return false;
        at[w] = 0;
        return true;
    }
};

template <class Char>
bool give_text(const char* from, Char* to, u64 room) {
    u64 n = 0;
    while (from[n]) ++n;
    if (n >= room) return false;
    for (u64 i = 0; i <= n; ++i) to[i] = static_cast<Char>(static_cast<u8>(from[i]));
    return true;
}

template <class Char>
i32 give_address(const void* address, u32 bytes, Char* to, u32* room) {
    Place p{};
    if (!to || !room) return EFAULT;
    if (const i32 e = read_address(address, static_cast<i32>(bytes), &p)) return e;
    char text[32];
    u32 n = names::show(p.ip, text);
    if (p.port) {
        text[n++] = ':';
        n += names::show_number(p.port, text + n);
    }
    text[n] = 0;
    const bool fits = give_text(text, to, *room);
    *room = n + 1;
    return fits ? 0 : EFAULT;
}

inline i32 take_address(char* text, i32 family, Address* to, i32* room) {
    if (!text || !room || !to || *room < static_cast<i32>(sizeof(Address))) return EFAULT;
    if (family != AF_INET) return EINVAL;
    char* colon = text;
    while (*colon && *colon != ':') ++colon;
    u32 port = 0;
    if (*colon) {
        *colon = 0;
        if (!names::port_number(colon + 1, &port)) return EINVAL;
    }
    Place p{};
    if (!names::dotted(text, p.ip)) return EINVAL;
    p.port = static_cast<u16>(port);
    return write_address(to, room, p);
}

inline u32 switch_of(i32 name) {
    switch (name) {
        case 1: case 4: case 8: case 0x10: case 0x20: case 0x100: return static_cast<u32>(name);
        case -5: return 0x10000;
        case 0x3002: return 0x20000;
        default: return 0;
    }
}
constexpr u32 NO_DELAY = 0x40000;
constexpr i32 ANY_LEVEL = 0xFFFF;

inline u32* tcp_setting(Socket& s, i32 name) {
    switch (name) {
        case 3: return &s.set.idle;
        case 16: return &s.set.tries;
        case 17: return &s.set.between;
        default: return nullptr;
    }
}

inline i32 set_option(Socket& s, i32 level, i32 name, const void* value, i32 bytes) {
    if (level == ANY_LEVEL && (name == 0x700B || name == 0x7010)) return 0;
    if (!value || bytes < 1) return EFAULT;
    u32 v = 0;
    for (i32 i = 0; i < bytes && i < 4; ++i) v |= static_cast<u32>(static_cast<const u8*>(value)[i]) << (8 * i);
    if (level == TCP && s.type == LINES) {
        if (name == 1) {
            s.set.on = v ? s.set.on | NO_DELAY : s.set.on & ~NO_DELAY;
            return 0;
        }
        u32* setting = tcp_setting(s, name);
        if (!setting) return ENOPROTOOPT;
        if (bytes < 4) return EFAULT;
        if (!v) return EINVAL;
        *setting = v;
        return 0;
    }
    if (level != ANY_LEVEL) return level == 0 || level == TCP ? ENOPROTOOPT : EINVAL;
    if (name == 0x80 || name == ~0x80) {
        if (s.type != LINES) return ENOPROTOOPT;
        if (name == 0x80 && bytes < 4) return EFAULT;
        s.set.linger = name == 0x80 && (v & 0xFFFF);
        s.set.patience = static_cast<u16>(v >> 16);
        s.set.cut_short = !s.set.patience;
        return 0;
    }
    if (const u32 bit = switch_of(name)) {
        if (name == 0x20 && s.type != LETTERS) return ENOPROTOOPT;
        if ((name == 8 || name == 0x100) && s.type != LINES) return ENOPROTOOPT;
        if ((name == 4 && v && (s.set.on & 0x10000)) || (name == -5 && v && (s.set.on & 4))) return EINVAL;
        s.set.on = v ? s.set.on | bit : s.set.on & ~bit;
        return 0;
    }
    if (bytes < 4) return EFAULT;
    switch (name) {
        case 0x1005: s.set.write_limit = v; return 0;
        case 0x1006: s.set.read_limit = v; return 0;
        case 0x1001:
        case 0x1002: return 0;
        default: return ENOPROTOOPT;
    }
}

inline i32 get_option(Socket& s, i32 level, i32 name, void* value, i32* bytes) {
    if (!value || !bytes || *bytes < 1) return EFAULT;
    auto give = [&](u32 v) {
        const i32 n = *bytes < 4 ? *bytes : 4;
        for (i32 i = 0; i < n; ++i) static_cast<u8*>(value)[i] = static_cast<u8>(v >> (8 * i));
        *bytes = n;
        return 0;
    };
    if (level == TCP && s.type == LINES) {
        if (name == 1) return give((s.set.on & NO_DELAY) != 0);
        const u32* setting = tcp_setting(s, name);
        return setting ? give(*setting) : ENOPROTOOPT;
    }
    if (level != ANY_LEVEL) return level == 0 || level == TCP ? ENOPROTOOPT : EINVAL;
    if (name == 0x2005 || name == 0x2004) {
        const i32 need = name == 0x2005 ? sizeof(ProtocolInfo<u16>) : sizeof(ProtocolInfo<char>);
        if (*bytes < need) return EFAULT;
        if (name == 0x2005) describe(static_cast<ProtocolInfo<u16>*>(value), s.type);
        else describe(static_cast<ProtocolInfo<char>*>(value), s.type);
        *bytes = need;
        return 0;
    }
    if (const u32 bit = switch_of(name)) return give((s.set.on & bit) != 0);
    s.plug.settle();
    switch (name) {
        case 2: return give(s.plug.phase == Phase::Listening);
        case 0x80: return s.type == LINES ? give(static_cast<u32>(s.set.linger) | static_cast<u32>(s.set.patience) << 16) : ENOPROTOOPT;
        case ~0x80: return s.type == LINES ? give(!s.set.linger) : ENOPROTOOPT;
        case 0x1001:
        case 0x1002: return give(cometline::CORD_ROOM);
        case 0x1005: return give(s.set.write_limit);
        case 0x1006: return give(s.set.read_limit);
        case 0x1007: return give(s.plug.phase == Phase::Failed ? static_cast<u32>(error_of(s.plug.trouble)) : 0);
        case 0x1008: return give(s.type);
        case 0x2003: return s.type == LETTERS ? give(cometline::MOST_LETTER) : ENOPROTOOPT;
        default: return ENOPROTOOPT;
    }
}

inline i32 bind_to(Socket& s, const void* address, i32 bytes) {
    Place at{};
    if (const i32 e = read_address(address, bytes, &at)) return e;
    if (s.plug.phase != Phase::Fresh) return EINVAL;
    const Why why = s.plug.bind(called(), at);
    return why == Why::NoWay ? EADDRNOTAVAIL : error_of(why);
}

inline i32 stop(Socket& s, i32 how) {
    if (how < 0 || how > 2) return EINVAL;
    s.plug.settle();
    if (s.type == LINES ? s.plug.phase != Phase::Talking : !s.plug.aimed) return ENOTCONN;
    if (how != 1) s.plug.deaf = true;
    if (how != 0 && !s.plug.said_all) {
        if (s.type == LINES) s.plug.finish(false);
        else s.plug.said_all = true;
    }
    s.interest = 0;
    objects::changed();
    io::kick();
    return 0;
}

inline i32 readable_bytes(Socket& s, u32* n) {
    s.plug.settle();
    if (s.type == LETTERS) {
        cometline::Letter letter{};
        *n = s.plug.phase == Phase::Posting && s.plug.front(&letter) == plug::Next::Letter ? letter.length : 0;
    } else {
        *n = s.plug.phase == Phase::Talking ? static_cast<u32>(Os::waiting(s.plug.handle)) : 0;
    }
    return 0;
}

inline i32 set_unblocked(Socket& s, u32 on) {
    if (!on && s.event != io::NONE) return EINVAL;
    s.unblocked = on != 0;
    return 0;
}

}

struct WsaData {
#ifdef __i386__
    u16 version, highest;
    char description[257], status[129];
    u16 sockets, letter;
    char* vendor;
#else
    u16 version, highest, sockets, letter;
    char* vendor;
    char description[257], status[129];
#endif
};
static_assert(sizeof(WsaData) == (sizeof(void*) == 8 ? 408 : 400));

PEHOST_WINAPI inline i32 WSAStartup(u16 wanted, WsaData* out) {
    if (!out) return winsock::EFAULT;
    if (!g_runtime->net) return 10091;
    const u32 major = wanted & 0xFF, minor = wanted >> 8;
    if (!major) return winsock::VERNOTSUPPORTED;
    *out = WsaData{};
    out->version = major > 2 || (major == 2 && minor > 2) ? 0x0202 : wanted;
    out->highest = 0x0202;
    if (major < 2) {
        out->sockets = winsock::MAX_SOCKETS;
        out->letter = cometline::MOST_LETTER;
    }
    (void)deeds::give_text("Comet sockets", out->description, sizeof(out->description));
    (void)deeds::give_text("Running", out->status, sizeof(out->status));
    sync::Host guard;
    ++winsock::g_net.started;
    return 0;
}

PEHOST_WINAPI inline i32 WSACleanup() {
    sync::Host guard;
    if (!winsock::g_net.started) return winsock::fail(winsock::NOTINITIALISED);
    --winsock::g_net.started;
    return 0;
}

PEHOST_WINAPI inline i32 WSAGetLastError() { return static_cast<i32>(last_error()); }
PEHOST_WINAPI inline void WSASetLastError(i32 error) { set_last_error(static_cast<u32>(error)); }

PEHOST_WINAPI inline uptr WSASocketW(i32 family, i32 type, i32 protocol, const winsock::Protocol* about, u32, u32 flags) {
    using namespace winsock;
    auto no = [](i32 e) {
        set_last_error(static_cast<u32>(e));
        return INVALID_SOCKET;
    };
    if (!g_net.started) return no(NOTINITIALISED);
    if (about) {
        if (family == -1) family = about->family;
        if (type == -1) type = about->type;
        if (protocol == -1) protocol = about->protocol;
    }
    if (family != AF_INET) return no(EAFNOSUPPORT);
    if (!type) type = protocol == TCP ? LINES : protocol == UDP ? LETTERS : 0;
    if (type == 3) return no(EACCES);
    if (type != LINES && type != LETTERS) return no(ESOCKTNOSUPPORT);
    if (protocol && protocol != TCP && protocol != UDP) return no(EPROTONOSUPPORT);
    if (protocol && protocol != (type == LINES ? TCP : UDP)) return no(EPROTOTYPE);
    if (flags & ~0x181u) return no(EINVAL);
    i32 error = 0;
    const u64 handle = make(static_cast<u16>(type), flags & 1, nullptr, &error);
    if (error) return no(error);
    if (flags & 0x80) {
        sync::Host guard;
        objects::table().inherit[objects::handle_slot(handle)] = false;
    }
    return handle;
}
PEHOST_WINAPI inline uptr WSASocketA(i32 family, i32 type, i32 protocol, const winsock::Protocol* about, u32 group, u32 flags) { return WSASocketW(family, type, protocol, about, group, flags); }
PEHOST_WINAPI inline uptr socket(i32 family, i32 type, i32 protocol) { return WSASocketW(family, type, protocol, nullptr, 0, 1); }

PEHOST_WINAPI inline i32 closesocket(uptr handle) {
    {
        winsock::Use s(handle);
        if (!s) return -1;
    }
    return CloseHandle(handle) ? 0 : winsock::fail(winsock::ENOTSOCK);
}

PEHOST_WINAPI inline i32 bind(uptr handle, const void* address, i32 bytes) {
    winsock::Use s(handle);
    if (!s) return -1;
    sync::Host guard;
    return deeds::done(deeds::bind_to(*s, address, bytes));
}

PEHOST_WINAPI inline i32 listen(uptr handle, i32) {
    using namespace winsock;
    Use s(handle);
    if (!s) return -1;
    sync::Host guard;
    s->plug.settle();
    if (s->type == LETTERS) return fail(EOPNOTSUPP);
    if (s->plug.phase == Phase::Fresh) return fail(EINVAL);
    if (s->plug.phase == Phase::Talking || s->plug.phase == Phase::Calling) return fail(EISCONN);
    const i32 e = error_of(s->plug.listen(called()));
    rearm(*s, FD_ACCEPT);
    return deeds::done(e);
}

PEHOST_WINAPI inline uptr accept(uptr handle, winsock::Address* from, i32* bytes) {
    using namespace winsock;
    Use s(handle);
    if (!s) return INVALID_SOCKET;
    if (s->type == LETTERS || (from && (!bytes || *bytes < static_cast<i32>(sizeof(Address))))) {
        fail(s->type == LETTERS ? EOPNOTSUPP : EFAULT);
        return INVALID_SOCKET;
    }
    i32 error = 0;
    const u64 made = winsock::accept(*s, from, bytes, &error);
    if (error) fail(error);
    return made;
}
PEHOST_WINAPI inline uptr WSAAccept(uptr handle, winsock::Address* from, i32* bytes, void* judge, uptr) {
    if (!judge) return accept(handle, from, bytes);
    winsock::fail(winsock::EOPNOTSUPP);
    return winsock::INVALID_SOCKET;
}

PEHOST_WINAPI inline i32 connect(uptr handle, const void* address, i32 bytes) {
    using namespace winsock;
    Use s(handle);
    if (!s) return -1;
    Place to{};
    if (address && bytes >= 2 && s->type == LETTERS && *static_cast<const u16*>(address) == 0) return deeds::done(winsock::connect(*s, to));
    if (const i32 e = read_address(address, bytes, &to)) return fail(e);
    return deeds::done(winsock::connect(*s, to));
}
PEHOST_WINAPI inline i32 WSAConnect(uptr handle, const void* address, i32 bytes, const void* say, void* hear, const void*, const void*) {
    return say || hear ? winsock::fail(winsock::EOPNOTSUPP) : connect(handle, address, bytes);
}

PEHOST_WINAPI inline i32 shutdown(uptr handle, i32 how) {
    winsock::Use s(handle);
    if (!s) return -1;
    sync::Host guard;
    return deeds::done(deeds::stop(*s, how));
}
PEHOST_WINAPI inline i32 WSASendDisconnect(uptr handle, const void* say) { return say ? winsock::fail(winsock::EOPNOTSUPP) : shutdown(handle, 1); }
PEHOST_WINAPI inline i32 WSARecvDisconnect(uptr handle, void* hear) { return hear ? winsock::fail(winsock::EOPNOTSUPP) : shutdown(handle, 0); }

PEHOST_WINAPI inline i32 WSARecvFrom(uptr handle, const winsock::Part* parts, u32 count, u32* moved, u32* flags, winsock::Address* from, i32* bytes, Overlapped* ov, const void* routine) {
    using namespace winsock;
    Use s(handle);
    if (!s) return -1;
    if (!flags || !count) return fail(!flags ? EFAULT : EINVAL);
    if (routine) return fail(EOPNOTSUPP);
    return deeds::done(receive(*s, parts, count, flags, moved, from, bytes, ov));
}
PEHOST_WINAPI inline i32 WSARecv(uptr handle, const winsock::Part* parts, u32 count, u32* moved, u32* flags, Overlapped* ov, const void* routine) {
    return WSARecvFrom(handle, parts, count, moved, flags, nullptr, nullptr, ov, routine);
}
PEHOST_WINAPI inline i32 recvfrom(uptr handle, u8* at, i32 length, i32 flags, winsock::Address* from, i32* bytes) {
    using namespace winsock;
    Use s(handle);
    if (!s) return -1;
    if (length < 0) return fail(EFAULT);
    const Part part{ static_cast<u32>(length), at };
    u32 how = static_cast<u32>(flags), moved = 0;
    const i32 e = receive(*s, &part, 1, &how, &moved, from, bytes, nullptr);
    return e ? fail(e) : static_cast<i32>(moved);
}
PEHOST_WINAPI inline i32 recv(uptr handle, u8* at, i32 length, i32 flags) { return recvfrom(handle, at, length, flags, nullptr, nullptr); }

PEHOST_WINAPI inline i32 WSASendTo(uptr handle, const winsock::Part* parts, u32 count, u32* moved, u32 flags, const void* to, i32 bytes, Overlapped* ov, const void* routine) {
    using namespace winsock;
    Use s(handle);
    if (!s) return -1;
    if (routine) return fail(EOPNOTSUPP);
    Place place{};
    const bool aimed = to && s->type == LETTERS;
    if (aimed)
        if (const i32 e = read_address(to, bytes, &place)) return fail(e);
    return deeds::done(send_all(*s, parts, count, flags, moved, aimed ? &place : nullptr, ov));
}
PEHOST_WINAPI inline i32 WSASend(uptr handle, const winsock::Part* parts, u32 count, u32* moved, u32 flags, Overlapped* ov, const void* routine) {
    return WSASendTo(handle, parts, count, moved, flags, nullptr, 0, ov, routine);
}
PEHOST_WINAPI inline i32 sendto(uptr handle, const u8* at, i32 length, i32 flags, const void* to, i32 bytes) {
    if (length < 0) return winsock::fail(winsock::EFAULT);
    const winsock::Part part{ static_cast<u32>(length), const_cast<u8*>(at) };
    u32 moved = 0;
    return WSASendTo(handle, &part, 1, &moved, static_cast<u32>(flags), to, bytes, nullptr, nullptr) ? -1 : static_cast<i32>(moved);
}
PEHOST_WINAPI inline i32 send(uptr handle, const u8* at, i32 length, i32 flags) { return sendto(handle, at, length, flags, nullptr, 0); }

struct SocketPatience {
    i32 seconds, millionths;
};
PEHOST_WINAPI inline i32 select(i32, winsock::FdSet* read, winsock::FdSet* write, winsock::FdSet* odd, const SocketPatience* patience) {
    if (!winsock::g_net.started) return winsock::fail(winsock::NOTINITIALISED);
    if (patience && (patience->seconds < 0 || patience->millionths < 0)) return winsock::fail(winsock::EINVAL);
    return winsock::choose(read, write, odd, patience ? static_cast<u64>(patience->seconds) * 1000 + (static_cast<u32>(patience->millionths) + 999) / 1000 : sync::FOREVER);
}
PEHOST_WINAPI inline i32 WSAPoll(winsock::PollEntry* list, u32 count, i32 milliseconds) {
    return winsock::g_net.started ? winsock::poll(list, count, milliseconds) : winsock::fail(winsock::NOTINITIALISED);
}
PEHOST_WINAPI inline i32 __WSAFDIsSet(uptr handle, const winsock::FdSet* set) {
    for (u32 i = 0; set && i < set->count; ++i)
        if (set->list[i] == handle) return 1;
    return 0;
}

PEHOST_WINAPI inline i32 getsockname(uptr handle, void* at, i32* bytes) {
    using namespace winsock;
    Use s(handle);
    if (!s) return -1;
    if (!at) return fail(EFAULT);
    sync::Host guard;
    s->plug.settle();
    if (s->plug.phase == Phase::Fresh) return fail(EINVAL);
    return deeds::done(write_address(at, bytes, s->type == LETTERS && s->plug.aimed ? s->plug.seen : s->plug.here));
}
PEHOST_WINAPI inline i32 getpeername(uptr handle, void* at, i32* bytes) {
    using namespace winsock;
    Use s(handle);
    if (!s) return -1;
    if (!at) return fail(EFAULT);
    sync::Host guard;
    s->plug.settle();
    if (s->type == LETTERS ? !s->plug.aimed : s->plug.phase != Phase::Talking) return fail(ENOTCONN);
    return deeds::done(write_address(at, bytes, s->plug.there));
}

PEHOST_WINAPI inline i32 setsockopt(uptr handle, i32 level, i32 name, const void* value, i32 bytes) {
    winsock::Use s(handle);
    if (!s) return -1;
    sync::Host guard;
    return deeds::done(deeds::set_option(*s, level, name, value, bytes));
}
PEHOST_WINAPI inline i32 getsockopt(uptr handle, i32 level, i32 name, void* value, i32* bytes) {
    winsock::Use s(handle);
    if (!s) return -1;
    sync::Host guard;
    return deeds::done(deeds::get_option(*s, level, name, value, bytes));
}

PEHOST_WINAPI inline i32 AcceptEx(uptr door, uptr visitor, u8* out, u32 data, u32 near_room, u32 far_room, u32* moved, Overlapped* ov) {
    using namespace winsock;
    Use s(door), to(visitor);
    if (!s || !to) return 0;
    auto no = [](i32 e) {
        set_last_error(static_cast<u32>(e));
        return 0;
    };
    if (!ov || !out || near_room < sizeof(Address) + ADDRESS_MARGIN || far_room < sizeof(Address) + ADDRESS_MARGIN) return no(EINVAL);
    if (data) return no(EOPNOTSUPP);
    sync::Host guard;
    if (s->plug.phase != Phase::Listening || !s->overlapped || to->type != LINES || &*s == &*to || (to->plug.phase != Phase::Fresh && to->plug.phase != Phase::Bound)) return no(EINVAL);
    if (!io::start()) return no(ENOBUFS);
    const Part part{ near_room + far_room, out };
    i32 e = 0;
    Op* op = make_op(*s, ov, Kind::Accept, &part, 1, 0, &e);
    if (!op) return no(e);
    op->visitor = static_cast<u32>(&*to - g_net.sockets);
    op->near_room = near_room;
    ++to->users;
    e = submit(*s, op, moved);
    return e ? no(e) : 1;
}

PEHOST_WINAPI inline void GetAcceptExSockaddrs(u8* out, u32 data, u32 near_room, u32, void** near, i32* near_bytes, void** far, i32* far_bytes) {
    *near = out + data;
    *far = out + data + near_room;
    *near_bytes = *far_bytes = sizeof(winsock::Address);
}

PEHOST_WINAPI inline i32 ConnectEx(uptr handle, const void* address, i32 bytes, u8* first, u32 length, u32* moved, Overlapped* ov) {
    using namespace winsock;
    Use s(handle);
    if (!s) return 0;
    auto no = [](i32 e) {
        set_last_error(static_cast<u32>(e));
        return 0;
    };
    Place to{};
    if (const i32 e = read_address(address, bytes, &to)) return no(e);
    sync::Host guard;
    s->plug.settle();
    if (!ov || !s->overlapped || s->type != LINES || s->plug.phase == Phase::Fresh || (length && !first)) return no(EINVAL);
    if (!io::start()) return no(ENOBUFS);
    const Part part{ first ? length : 0, first };
    i32 e = 0;
    Op* op = make_op(*s, ov, Kind::Connect, &part, 1, part.length, &e);
    if (!op) return no(e);
    if (const i32 trouble = dial(*s, to)) {
        op->node.packet = false;
        io::settle(&op->node, io::NONE, io::NONE, 0, 0, status_of(trouble));
        return no(trouble);
    }
    e = submit(*s, op, moved);
    return e ? no(e) : 1;
}

struct KeepAlive {
    u32 on, idle, between;
};

PEHOST_WINAPI inline i32 ioctlsocket(uptr handle, i32 what, u32* value) {
    using namespace winsock;
    Use s(handle);
    if (!s) return -1;
    if (!value) return fail(EFAULT);
    sync::Host guard;
    switch (static_cast<u32>(what)) {
        case 0x8004667E: return deeds::done(deeds::set_unblocked(*s, *value));
        case 0x4004667F: return deeds::done(deeds::readable_bytes(*s, value));
        case 0x40047307: *value = 1; return 0;
        default: return fail(EINVAL);
    }
}

PEHOST_WINAPI inline i32 WSAIoctl(uptr handle, u32 what, const void* in, u32 in_bytes, void* out, u32 out_bytes, u32* moved, Overlapped* ov, const void* routine) {
    using namespace winsock;
    static constexpr struct { u8 id[16]; void* at; } EXTRAS[] = {
        { { 0xf1, 0x7d, 0x36, 0xb5, 0xac, 0xcb, 0xcf, 0x11, 0x95, 0xca, 0x00, 0x80, 0x5f, 0x48, 0xa1, 0x92 }, nullptr },
        { { 0xf2, 0x7d, 0x36, 0xb5, 0xac, 0xcb, 0xcf, 0x11, 0x95, 0xca, 0x00, 0x80, 0x5f, 0x48, 0xa1, 0x92 }, nullptr },
        { { 0xb9, 0x07, 0xa2, 0x25, 0xf3, 0xdd, 0x60, 0x46, 0x8e, 0xe9, 0x76, 0xe5, 0x8c, 0x74, 0x06, 0x3e }, nullptr },
        { { 0x85, 0x6f, 0xc7, 0x18, 0x66, 0xdc, 0x64, 0x49, 0x97, 0x2e, 0x23, 0xc2, 0x72, 0x38, 0x31, 0x2b }, nullptr },
    };
    void* const doors[] = { reinterpret_cast<void*>(&AcceptEx), reinterpret_cast<void*>(&GetAcceptExSockaddrs), reinterpret_cast<void*>(&ConnectEx), reinterpret_cast<void*>(&WSAPoll) };
    Use s(handle);
    if (!s) return -1;
    if (ov || routine) return fail(EOPNOTSUPP);
    if (!moved) return fail(EFAULT);
    *moved = 0;
    if (what == 0xC8000006) {
        if (!in || in_bytes < 16 || !out || out_bytes < sizeof(void*)) return fail(EFAULT);
        for (u32 i = 0; i < 4; ++i) {
            u32 same = 0;
            while (same < 16 && EXTRAS[i].id[same] == static_cast<const u8*>(in)[same]) ++same;
            if (same < 16) continue;
            *static_cast<void**>(out) = doors[i];
            *moved = sizeof(void*);
            return 0;
        }
        return fail(EINVAL);
    }
    sync::Host guard;
    switch (what) {
        case 0x8004667E: return in && in_bytes >= 4 ? deeds::done(deeds::set_unblocked(*s, *static_cast<const u32*>(in))) : fail(EFAULT);
        case 0x4004667F:
            if (!out || out_bytes < 4) return fail(EFAULT);
            *moved = 4;
            return deeds::done(deeds::readable_bytes(*s, static_cast<u32*>(out)));
        case 0x98000004: {
            const KeepAlive* k = static_cast<const KeepAlive*>(in);
            if (!k || in_bytes < sizeof(KeepAlive)) return fail(EFAULT);
            if (s->type != LINES) return fail(EINVAL);
            s->set.on = k->on ? s->set.on | 8 : s->set.on & ~8u;
            s->set.idle = k->idle / 1000;
            s->set.between = k->between / 1000;
            return 0;
        }
        case 0x9800000C:
        case 0x9800000F:
            if (!in || in_bytes < 4) return fail(EFAULT);
            if (s->type != LETTERS) return fail(EINVAL);
            if (what == 0x9800000C) s->plug.every_refusal = *static_cast<const u32*>(in) != 0;
            return 0;
        default: return fail(EOPNOTSUPP);
    }
}

PEHOST_WINAPI inline i32 SetFileCompletionNotificationModes(uptr handle, u8 modes) {
    sync::Host guard;
    const i32 index = io::socket_of(handle);
    if (index == io::NONE || (modes & ~3)) return io::failed(modes & ~3 ? ERROR_INVALID_PARAMETER : ERROR_NOT_SUPPORTED);
    winsock::g_net.sockets[index].quiet |= modes;
    return 1;
}

PEHOST_WINAPI inline i32 WSAGetOverlappedResult(uptr handle, Overlapped* ov, u32* moved, i32 wait, u32* flags) {
    using namespace winsock;
    if (!ov || !moved || !flags) return fail(EFAULT) + 1;
    for (;;) {
        const u32 epoch = sync::load(&objects::table().epoch);
        const u32 status = static_cast<u32>(__atomic_load_n(&ov->internal, __ATOMIC_ACQUIRE));
        if (status != STATUS_PENDING || !wait) {
            *moved = static_cast<u32>(ov->transferred);
            *flags = 0;
            if (const i32 e = socket_error_of_status(status)) return fail(e) + 1;
            return 1;
        }
        {
            Use s(handle);
            if (!s) return 0;
        }
        (void)io::wait_change(epoch, io::deadline_of(INFINITE_WAIT));
    }
}

PEHOST_WINAPI inline uptr WSACreateEvent() { return CreateEventW(nullptr, 1, 0, nullptr); }
PEHOST_WINAPI inline i32 WSACloseEvent(uptr event) { return CloseHandle(event); }
PEHOST_WINAPI inline i32 WSASetEvent(uptr event) { return SetEvent(event); }
PEHOST_WINAPI inline i32 WSAResetEvent(uptr event) { return ResetEvent(event); }
PEHOST_WINAPI inline u32 WSAWaitForMultipleEvents(u32 count, const uptr* events, i32 all, u32 milliseconds, i32 alertable) { return WaitForMultipleObjectsEx(count, events, all, milliseconds, alertable); }

PEHOST_WINAPI inline i32 WSAEventSelect(uptr handle, uptr event, i32 wanted) {
    using namespace winsock;
    Use s(handle);
    if (!s) return -1;
    sync::Host guard;
    const u32 mask = static_cast<u32>(wanted) & FD_KNOWN;
    i32 object = io::NONE;
    if (mask) {
        const sync::Object* o = objects::resolve(event, &object);
        if (!o || o->kind != sync::OBJ_EVENT) return fail(EINVAL);
        if (!io::start()) return fail(ENOBUFS);
        ++objects::table().items[object].refs;
    }
    drop_event(*s);
    s->unblocked = true;
    if (mask) {
        s->event = object;
        s->mask = s->armed = mask;
    }
    io::recount();
    io::kick();
    return 0;
}

struct NetworkEvents {
    u32 happened;
    i32 code[winsock::FD_KINDS];
};
PEHOST_WINAPI inline i32 WSAEnumNetworkEvents(uptr handle, uptr event, NetworkEvents* out) {
    using namespace winsock;
    Use s(handle);
    if (!s) return -1;
    if (!out) return fail(EFAULT);
    sync::Host guard;
    if (event && !ResetEvent(event)) return fail(EINVAL);
    out->happened = s->recorded;
    for (u32 i = 0; i < FD_KINDS; ++i)
        if (s->recorded & (1u << i)) out->code[i] = s->code[i];
    s->recorded = 0;
    return 0;
}

PEHOST_WINAPI inline u32 htonl(u32 v) { return __builtin_bswap32(v); }
PEHOST_WINAPI inline u32 ntohl(u32 v) { return __builtin_bswap32(v); }
PEHOST_WINAPI inline u16 htons(u16 v) { return __builtin_bswap16(v); }
PEHOST_WINAPI inline u16 ntohs(u16 v) { return __builtin_bswap16(v); }

PEHOST_WINAPI inline u32 inet_addr(const char* text) {
    u8 ip[4];
    if (!text || !names::number(text, ip)) return ~0u;
    return static_cast<u32>(ip[0]) | static_cast<u32>(ip[1]) << 8 | static_cast<u32>(ip[2]) << 16 | static_cast<u32>(ip[3]) << 24;
}
PEHOST_WINAPI inline char* inet_ntoa(u32 address) {
    winsock::Books* b = winsock::books();
    if (!b) return nullptr;
    names::show(reinterpret_cast<const u8*>(&address), b->text);
    return b->text;
}
PEHOST_WINAPI inline i32 inet_pton(i32 family, const char* text, void* out) {
    using namespace winsock;
    if (family != AF_INET && family != AF_INET6) return fail(EAFNOSUPPORT);
    if (!text || !out) return fail(EFAULT);
    return family == AF_INET ? names::dotted(text, static_cast<u8*>(out)) : names::long_number(text, static_cast<u8*>(out));
}
PEHOST_WINAPI inline i32 InetPtonW(i32 family, const u16* text, void* out) {
    deeds::Text narrow;
    if (!text) return winsock::fail(winsock::EFAULT);
    return narrow.take(text) ? inet_pton(family, narrow.at, out) : 0;
}
template <class Char>
const Char* show_address(i32 family, const void* address, Char* to, u64 room) {
    using namespace winsock;
    char text[64];
    if (family != AF_INET && family != AF_INET6) return fail(EAFNOSUPPORT), nullptr;
    if (!address || !to) return fail(EFAULT), nullptr;
    if (family == AF_INET) names::show(static_cast<const u8*>(address), text);
    else names::show_long(static_cast<const u8*>(address), text);
    if (!deeds::give_text(text, to, room)) return fail(ERROR_INVALID_PARAMETER), nullptr;
    return to;
}
PEHOST_WINAPI inline const char* inet_ntop(i32 family, const void* address, char* to, uptr room) { return show_address(family, address, to, room); }
PEHOST_WINAPI inline const u16* InetNtopW(i32 family, const void* address, u16* to, uptr room) { return show_address(family, address, to, room); }

PEHOST_WINAPI inline i32 WSAAddressToStringA(const void* address, u32 bytes, const void*, char* to, u32* room) { return deeds::done(deeds::give_address(address, bytes, to, room)); }
PEHOST_WINAPI inline i32 WSAAddressToStringW(const void* address, u32 bytes, const void*, u16* to, u32* room) { return deeds::done(deeds::give_address(address, bytes, to, room)); }
PEHOST_WINAPI inline i32 WSAStringToAddressW(const u16* text, i32 family, const void*, winsock::Address* to, i32* room) {
    deeds::Text narrow;
    if (!text || !narrow.take(text)) return winsock::fail(winsock::EINVAL);
    return deeds::done(deeds::take_address(narrow.at, family, to, room));
}
PEHOST_WINAPI inline i32 WSAStringToAddressA(const char* text, i32 family, const void*, winsock::Address* to, i32* room) {
    deeds::Text copy;
    if (!text || !deeds::give_text(text, copy.at, sizeof(copy.at))) return winsock::fail(winsock::EINVAL);
    return deeds::done(deeds::take_address(copy.at, family, to, room));
}

PEHOST_WINAPI inline i32 gethostname(char* to, i32 room) {
    if (!winsock::g_net.started) return winsock::fail(winsock::NOTINITIALISED);
    return to && room > 0 && deeds::give_text(winsock::OWN_NAME, to, static_cast<u64>(room)) ? 0 : winsock::fail(winsock::EFAULT);
}
PEHOST_WINAPI inline i32 GetHostNameW(u16* to, i32 room) {
    if (!winsock::g_net.started) return winsock::fail(winsock::NOTINITIALISED);
    return to && room > 0 && deeds::give_text(winsock::OWN_NAME, to, static_cast<u64>(room)) ? 0 : winsock::fail(winsock::EFAULT);
}
PEHOST_WINAPI inline winsock::HostEntry* gethostbyname(const char* name) {
    if (winsock::g_net.started) return winsock::host_entry(name ? name : "");
    winsock::fail(winsock::NOTINITIALISED);
    return nullptr;
}
PEHOST_WINAPI inline winsock::HostEntry* gethostbyaddr(const u8* address, i32 bytes, i32 family) {
    using namespace winsock;
    const bool home = address && bytes == 4 && family == AF_INET && address[0] == 127;
    if (g_net.started && home) return host_entry("localhost");
    fail(!g_net.started ? NOTINITIALISED : !address ? EFAULT : family != AF_INET ? EAFNOSUPPORT : HOST_NOT_FOUND);
    return nullptr;
}
PEHOST_WINAPI inline winsock::ServiceEntry* getservbyname(const char* name, const char* protocol) {
    const bool lines = !protocol || names::same(protocol, "tcp"), letters = !protocol || names::same(protocol, "udp");
    return winsock::service_entry(name ? names::service_named(name, lines, letters) : nullptr, protocol);
}
PEHOST_WINAPI inline winsock::ServiceEntry* getservbyport(i32 port, const char* protocol) {
    const bool lines = !protocol || names::same(protocol, "tcp"), letters = !protocol || names::same(protocol, "udp");
    return winsock::service_entry(names::service_at(__builtin_bswap16(static_cast<u16>(port)), lines, letters), protocol);
}
PEHOST_WINAPI inline winsock::ProtocolEntry* getprotobyname(const char* name) { return winsock::protocol_entry(name ? name : "", 0); }
PEHOST_WINAPI inline winsock::ProtocolEntry* getprotobynumber(i32 number) { return winsock::protocol_entry(nullptr, number); }

PEHOST_WINAPI inline i32 getaddrinfo(const char* host, const char* service, const winsock::AddrInfo* hints, winsock::AddrInfo** out) {
    const i32 e = winsock::g_net.started ? winsock::info(host, service, hints, out, false) : winsock::NOTINITIALISED;
    if (e) set_last_error(static_cast<u32>(e));
    return e;
}
PEHOST_WINAPI inline i32 GetAddrInfoW(const u16* host, const u16* service, const winsock::AddrInfo* hints, winsock::AddrInfo** out) {
    deeds::Text name, port;
    i32 e = winsock::NOTINITIALISED;
    if ((host && !name.take(host)) || (service && !port.take(service))) e = winsock::HOST_NOT_FOUND;
    else if (winsock::g_net.started) e = winsock::info(host ? name.at : nullptr, service ? port.at : nullptr, hints, out, true);
    if (e) set_last_error(static_cast<u32>(e));
    return e;
}
PEHOST_WINAPI inline void freeaddrinfo(winsock::AddrInfo* list) { winsock::drop_info(list); }
PEHOST_WINAPI inline void FreeAddrInfoW(winsock::AddrInfo* list) { winsock::drop_info(list); }

PEHOST_WINAPI inline i32 getnameinfo(const winsock::Address* address, i32 bytes, char* host, u32 host_room, char* service, u32 service_room, i32 flags) {
    const i32 e = winsock::name_info(address, bytes, host, host_room, service, service_room, flags);
    if (e) set_last_error(static_cast<u32>(e));
    return e;
}
PEHOST_WINAPI inline i32 GetNameInfoW(const winsock::Address* address, i32 bytes, u16* host, u32 host_room, u16* service, u32 service_room, i32 flags) {
    char name[64], port[64];
    i32 e = winsock::name_info(address, bytes, host ? name : nullptr, host && host_room ? sizeof(name) : 0, service ? port : nullptr, service && service_room ? sizeof(port) : 0, flags);
    if (!e && host && host_room && !deeds::give_text(name, host, host_room)) e = ERROR_INSUFFICIENT_BUFFER;
    if (!e && service && service_room && !deeds::give_text(port, service, service_room)) e = ERROR_INSUFFICIENT_BUFFER;
    if (e) set_last_error(static_cast<u32>(e));
    return e;
}

PEHOST_WINAPI inline i32 WSAEnumProtocolsW(const i32* wanted, winsock::ProtocolInfo<u16>* out, u32* bytes) { return winsock::protocols(wanted, out, bytes); }
PEHOST_WINAPI inline i32 WSAEnumProtocolsA(const i32* wanted, winsock::ProtocolInfo<char>* out, u32* bytes) { return winsock::protocols(wanted, out, bytes); }

}

namespace pehost {

inline const ImportTable* socket_imports() {
#define PEHOST_N(name) { "ws2_32.dll", #name, reinterpret_cast<void*>(&win32::name) }
    static const Import items[] = {
        PEHOST_N(accept), PEHOST_N(bind), PEHOST_N(closesocket), PEHOST_N(connect), PEHOST_N(getpeername), PEHOST_N(getsockname), PEHOST_N(getsockopt), PEHOST_N(htonl), PEHOST_N(htons),
        PEHOST_N(ioctlsocket), PEHOST_N(inet_addr), PEHOST_N(inet_ntoa), PEHOST_N(listen), PEHOST_N(ntohl), PEHOST_N(ntohs), PEHOST_N(recv), PEHOST_N(recvfrom), PEHOST_N(select), PEHOST_N(send),
        PEHOST_N(sendto), PEHOST_N(setsockopt), PEHOST_N(shutdown), PEHOST_N(socket), PEHOST_N(gethostbyaddr), PEHOST_N(gethostbyname), PEHOST_N(getprotobyname), PEHOST_N(getprotobynumber),
        PEHOST_N(getservbyname), PEHOST_N(getservbyport), PEHOST_N(gethostname), PEHOST_N(GetHostNameW), PEHOST_N(getaddrinfo), PEHOST_N(freeaddrinfo), PEHOST_N(getnameinfo), PEHOST_N(GetAddrInfoW),
        PEHOST_N(FreeAddrInfoW), PEHOST_N(GetNameInfoW), PEHOST_N(inet_ntop), PEHOST_N(inet_pton), PEHOST_N(InetNtopW), PEHOST_N(InetPtonW), PEHOST_N(WSAStartup), PEHOST_N(WSACleanup),
        PEHOST_N(WSAGetLastError), PEHOST_N(WSASetLastError), PEHOST_N(WSASocketA), PEHOST_N(WSASocketW), PEHOST_N(WSAAccept), PEHOST_N(WSAConnect), PEHOST_N(WSASend), PEHOST_N(WSASendTo),
        PEHOST_N(WSARecv), PEHOST_N(WSARecvFrom), PEHOST_N(WSASendDisconnect), PEHOST_N(WSARecvDisconnect), PEHOST_N(WSAIoctl), PEHOST_N(WSAPoll), PEHOST_N(WSAGetOverlappedResult),
        PEHOST_N(WSACreateEvent), PEHOST_N(WSACloseEvent), PEHOST_N(WSASetEvent), PEHOST_N(WSAResetEvent), PEHOST_N(WSAWaitForMultipleEvents), PEHOST_N(WSAEventSelect), PEHOST_N(WSAEnumNetworkEvents),
        PEHOST_N(WSAAddressToStringA), PEHOST_N(WSAAddressToStringW), PEHOST_N(WSAStringToAddressA), PEHOST_N(WSAStringToAddressW), PEHOST_N(WSAEnumProtocolsA), PEHOST_N(WSAEnumProtocolsW),
        PEHOST_N(__WSAFDIsSet),
        { "mswsock.dll", "AcceptEx", reinterpret_cast<void*>(&win32::AcceptEx) },
        { "mswsock.dll", "GetAcceptExSockaddrs", reinterpret_cast<void*>(&win32::GetAcceptExSockaddrs) },
        { "kernel32.dll", "SetFileCompletionNotificationModes", reinterpret_cast<void*>(&win32::SetFileCompletionNotificationModes) },
    };
#undef PEHOST_N
    static const ImportTable table{ items, sizeof(items) / sizeof(items[0]), sound_imports() };
    return &table;
}

}
