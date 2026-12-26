#pragma once
#include "../include/names.hpp"
#include "system.hpp"

namespace mach {

constexpr i32 ENOTSOCK = 38, ENOPROTOOPT = 42, ENETDOWN = 50;
constexpr i32 AF_LOCAL = 1, AF_INET = 2, AF_INET6 = 30;
constexpr i32 SOCK_LINES = 1, SOCK_LETTERS = 2;
constexpr i32 LEVEL_SOCKET = 0xFFFF, LEVEL_IP = 0, LEVEL_TCP = 6, LEVEL_UDP = 17;
constexpr i32 SO_LINGER = 0x80, SO_SNDBUF = 0x1001, SO_RCVBUF = 0x1002, SO_SNDTIMEO = 0x1005, SO_RCVTIMEO = 0x1006, SO_ERROR = 0x1007, SO_NREAD = 0x1020, SO_NOSIGPIPE = 0x1022, SO_LINGER_SEC = 0x1080;
constexpr i32 TICKS = 100;
constexpr u32 INET_TEXT = 46;

namespace lx {
constexpr u64 SENDFILE = 40, SOCKET = 41, CONNECT = 42, SENDTO = 44, RECVFROM = 45, SENDMSG = 46, RECVMSG = 47, SHUTDOWN = 48, BIND = 49, LISTEN = 50, GETSOCKNAME = 51, GETPEERNAME = 52, SOCKETPAIR = 53,
              SETSOCKOPT = 54, GETSOCKOPT = 55, ACCEPT4 = 288;
constexpr i32 AF_INET6 = 10;
constexpr u64 MSG_NOSIGNAL = 0x4000;
}

struct SockAddr {
    u8 length;
    u8 family;
    u8 rest[126];
};
struct SockAddrIn {
    u8 length;
    u8 family;
    u8 port[2];
    u8 ip[4];
    u8 zero[8];
};
struct LinuxAddr {
    u16 family;
    u8 rest[126];
};
struct Message {
    void* name;
    u32 name_bytes;
    Iovec* parts;
    i32 count;
    void* control;
    u32 control_bytes;
    i32 flags;
};
struct LinuxMessage {
    void* name;
    u32 name_bytes, pad;
    Iovec* parts;
    u64 count;
    void* control;
    u64 control_bytes;
    i32 flags, pad2;
};
static_assert(sizeof(SockAddrIn) == 16 && sizeof(Message) == 48 && sizeof(LinuxMessage) == 56);

inline i32 linux_family(i32 f) { return f == AF_INET6 ? lx::AF_INET6 : f; }

inline i64 to_linux(const void* from, u32 bytes, LinuxAddr* to) {
    const SockAddr* a = static_cast<const SockAddr*>(from);
    if (!from) return -14;
    if (bytes < 2 || bytes > sizeof(LinuxAddr)) return -22;
    to->family = static_cast<u16>(linux_family(a->family));
    memcpy(to->rest, a->rest, bytes - 2);
    return bytes;
}
inline void from_linux(LinuxAddr& from, u32 bytes, void* to, u32* room) {
    if (!to || !room) return;
    SockAddr out{};
    if (bytes >= 2) {
        if (from.family == AF_LOCAL && bytes == 2) bytes = 16;
        out.length = static_cast<u8>(bytes);
        out.family = static_cast<u8>(from.family == lx::AF_INET6 ? AF_INET6 : from.family);
        memcpy(out.rest, from.rest, bytes - 2);
    }
    memcpy(to, &out, least(bytes, *room));
    *room = bytes;
}

struct BitPair {
    u32 darwin, linux_bit;
};
constexpr BitPair MESSAGE_FLAGS[] = { { 1, 1 }, { 2, 2 }, { 4, 4 }, { 8, 0x80 }, { 0x10, 0x20 }, { 0x20, 8 }, { 0x40, 0x100 }, { 0x80, 0x40 }, { 0x80000, 0x4000 } };
inline u32 linux_message_flags(i32 fd, i32 flags) {
    u32 out = quiet_socket(fd) ? static_cast<u32>(lx::MSG_NOSIGNAL) : 0;
    for (const BitPair& p : MESSAGE_FLAGS) out |= static_cast<u32>(flags) & p.darwin ? p.linux_bit : 0;
    return out;
}
inline i32 darwin_message_flags(u32 flags) {
    u32 out = 0;
    for (const BitPair& p : MESSAGE_FLAGS) out |= flags & p.linux_bit ? p.darwin : 0;
    return static_cast<i32>(out);
}

inline i32 socket(i32 family, i32 type, i32 protocol) {
    const i64 fd = checked(lx::call(lx::SOCKET, static_cast<u32>(linux_family(family)), static_cast<u32>(type & 0xFF), static_cast<u32>(protocol)));
    if (fd >= 0) set_quiet(static_cast<i32>(fd), false);
    return static_cast<i32>(fd);
}
inline i32 socketpair(i32 family, i32 type, i32 protocol, i32* fd) {
    const i64 r = checked(lx::call(lx::SOCKETPAIR, static_cast<u32>(linux_family(family)), static_cast<u32>(type & 0xFF), static_cast<u32>(protocol), lx::at(fd)));
    if (r == 0) set_quiet(fd[0], false), set_quiet(fd[1], false);
    return static_cast<i32>(r);
}
inline i32 bind(i32 fd, const void* at, u32 bytes) {
    LinuxAddr a;
    const i64 n = to_linux(at, bytes, &a);
    return static_cast<i32>(checked(n < 0 ? n : lx::call(lx::BIND, static_cast<u32>(fd), lx::at(&a), static_cast<u64>(n))));
}
inline i32 connect(i32 fd, const void* at, u32 bytes) {
    LinuxAddr a;
    const i64 n = to_linux(at, bytes, &a);
    const i64 r = checked(n < 0 ? n : lx::call(lx::CONNECT, static_cast<u32>(fd), lx::at(&a), static_cast<u64>(n)));
    return static_cast<i32>(r == 0 && a.family == 0 ? fail(EAFNOSUPPORT) : r);
}
inline i32 listen(i32 fd, i32 most) { return static_cast<i32>(checked(lx::call(lx::LISTEN, static_cast<u32>(fd), static_cast<u32>(most)))); }
inline i32 accept(i32 fd, void* from, u32* room) {
    LinuxAddr a{};
    u32 bytes = sizeof(a);
    const i64 flags = lx::call(lx::FCNTL, static_cast<u32>(fd), 3);
    const i64 r = checked(lx::call(lx::ACCEPT4, static_cast<u32>(fd), lx::at(&a), lx::at(&bytes), flags > 0 ? static_cast<u64>(flags & lx::O_NONBLOCK) : 0));
    if (r < 0) return -1;
    set_quiet(static_cast<i32>(r), false);
    from_linux(a, bytes, from, room);
    return static_cast<i32>(r);
}
inline i32 shutdown(i32 fd, i32 how) { return static_cast<i32>(checked(lx::call(lx::SHUTDOWN, static_cast<u32>(fd), static_cast<u32>(how)))); }

inline i32 name_of(u64 call, i32 fd, void* to, u32* room) {
    LinuxAddr a{};
    u32 bytes = sizeof(a);
    const i64 r = checked(lx::call(call, static_cast<u32>(fd), lx::at(&a), lx::at(&bytes)));
    if (r == 0) from_linux(a, bytes, to, room);
    return static_cast<i32>(r);
}
inline i32 getsockname(i32 fd, void* to, u32* room) { return name_of(lx::GETSOCKNAME, fd, to, room); }
inline i32 getpeername(i32 fd, void* to, u32* room) { return name_of(lx::GETPEERNAME, fd, to, room); }

inline i64 recvfrom(i32 fd, void* to, u64 bytes, i32 flags, void* from, u32* room) {
    LinuxAddr a{};
    u32 n = sizeof(a);
    const i64 r = checked(lx::call(lx::RECVFROM, static_cast<u32>(fd), lx::at(to), bytes, linux_message_flags(fd, flags) & ~static_cast<u32>(lx::MSG_NOSIGNAL), from ? lx::at(&a) : 0, from ? lx::at(&n) : 0));
    if (r >= 0 && from) from_linux(a, a.family ? n : 0, from, room);
    return r;
}
inline i64 recv(i32 fd, void* to, u64 bytes, i32 flags) { return recvfrom(fd, to, bytes, flags, nullptr, nullptr); }
inline i64 sendto(i32 fd, const void* from, u64 bytes, i32 flags, const void* to, u32 to_bytes) {
    LinuxAddr a;
    const i64 n = to ? to_linux(to, to_bytes, &a) : 0;
    return checked(n < 0 ? n : lx::call(lx::SENDTO, static_cast<u32>(fd), lx::at(from), bytes, linux_message_flags(fd, flags), to ? lx::at(&a) : 0, static_cast<u64>(n)));
}
inline i64 send_bytes(i32 fd, const void* from, u64 bytes, i32 flags) { return sendto(fd, from, bytes, flags, nullptr, 0); }

inline i64 recvmsg(i32 fd, Message* m, i32 flags) {
    LinuxAddr a{};
    LinuxMessage l{ m->name ? &a : nullptr, m->name ? static_cast<u32>(sizeof(a)) : 0, 0, m->parts, static_cast<u32>(m->count), nullptr, 0, 0, 0 };
    const i64 r = checked(lx::call(lx::RECVMSG, static_cast<u32>(fd), lx::at(&l), linux_message_flags(fd, flags) & ~static_cast<u32>(lx::MSG_NOSIGNAL)));
    if (r < 0) return r;
    if (m->name) from_linux(a, a.family ? l.name_bytes : 0, m->name, &m->name_bytes);
    m->control_bytes = 0;
    m->flags = darwin_message_flags(static_cast<u32>(l.flags));
    return r;
}
inline i64 sendmsg(i32 fd, const Message* m, i32 flags) {
    LinuxAddr a;
    const i64 n = m->name && m->name_bytes ? to_linux(m->name, m->name_bytes, &a) : 0;
    if (n < 0) return checked(n);
    if (m->control && m->control_bytes) return fail(ENOTSUP);
    LinuxMessage l{ n ? &a : nullptr, static_cast<u32>(n), 0, m->parts, static_cast<u32>(m->count), nullptr, 0, 0, 0 };
    return checked(lx::call(lx::SENDMSG, static_cast<u32>(fd), lx::at(&l), linux_message_flags(fd, flags)));
}

struct OptionPair {
    i32 level, name, linux_level, linux_name;
    bool truth;
};
constexpr OptionPair OPTIONS[] = {
    { LEVEL_SOCKET, 0x0001, 1, 1, true }, { LEVEL_SOCKET, 0x0002, 1, 30, true }, { LEVEL_SOCKET, 0x0004, 1, 2, true }, { LEVEL_SOCKET, 0x0008, 1, 9, true }, { LEVEL_SOCKET, 0x0010, 1, 5, true },
    { LEVEL_SOCKET, 0x0020, 1, 6, true }, { LEVEL_SOCKET, 0x0100, 1, 10, true }, { LEVEL_SOCKET, 0x0200, 1, 15, true }, { LEVEL_SOCKET, SO_SNDBUF, 1, 7, false }, { LEVEL_SOCKET, SO_RCVBUF, 1, 8, false },
    { LEVEL_SOCKET, 0x1003, 1, 19, false }, { LEVEL_SOCKET, 0x1004, 1, 18, false }, { LEVEL_SOCKET, SO_ERROR, 1, 4, false }, { LEVEL_SOCKET, 0x1008, 1, 3, false },
    { LEVEL_TCP, 1, 6, 1, false }, { LEVEL_TCP, 2, 6, 2, false }, { LEVEL_TCP, 4, 6, 3, false }, { LEVEL_TCP, 0x10, 6, 4, false }, { LEVEL_TCP, 0x101, 6, 5, false }, { LEVEL_TCP, 0x102, 6, 6, false },
    { LEVEL_IP, 3, 0, 1, false }, { LEVEL_IP, 4, 0, 2, false },
};
inline const OptionPair* find_option(i32 level, i32 name) {
    for (const OptionPair& o : OPTIONS)
        if (o.level == level && o.name == name) return &o;
    return nullptr;
}
inline bool is_socket(i32 fd) {
    u32 type, bytes = 4;
    return checked(lx::call(lx::GETSOCKOPT, static_cast<u32>(fd), 1, 3, lx::at(&type), lx::at(&bytes))) == 0;
}

inline i32 setsockopt(i32 fd, i32 level, i32 name, const void* value, u32 bytes) {
    if (!is_socket(fd)) return -1;
    if (!value) return static_cast<i32>(fail(EFAULT));
    auto set = [&](u64 number, const void* v, u64 n) { return static_cast<i32>(checked(lx::call(lx::SETSOCKOPT, static_cast<u32>(fd), 1, number, lx::at(v), n))); };
    i32 whole = 0;
    if (level == LEVEL_SOCKET) switch (name) {
        case SO_NOSIGPIPE:
            if (bytes < 4) return static_cast<i32>(fail(EINVAL));
            memcpy(&whole, value, 4);
            set_quiet(fd, whole != 0);
            return 0;
        case SO_SNDTIMEO:
        case SO_RCVTIMEO: {
            Timeval t;
            if (bytes < sizeof(t)) return static_cast<i32>(fail(EINVAL));
            memcpy(&t, value, sizeof(t));
            if (t.sec < 0 || t.usec < 0 || t.usec >= 1000000) return static_cast<i32>(fail(EDOM));
            const i64 to[2] = { t.sec, t.usec };
            return set(name == SO_SNDTIMEO ? 21 : 20, to, 16);
        }
        case SO_LINGER:
        case SO_LINGER_SEC: {
            i32 linger[2];
            if (bytes < sizeof(linger)) return static_cast<i32>(fail(EINVAL));
            memcpy(linger, value, sizeof(linger));
            if (name == SO_LINGER) linger[1] = linger[1] > 0 ? (linger[1] - 1) / TICKS + 1 : 0;
            return set(13, linger, 8);
        }
    }
    const OptionPair* o = find_option(level, name);
    if (!o || name == SO_ERROR) return static_cast<i32>(fail(ENOPROTOOPT));
    if (bytes < 4) return static_cast<i32>(fail(EINVAL));
    return static_cast<i32>(checked(lx::call(lx::SETSOCKOPT, static_cast<u32>(fd), static_cast<u32>(o->linux_level), static_cast<u32>(o->linux_name), lx::at(value), 4)));
}
inline i32 getsockopt(i32 fd, i32 level, i32 name, void* value, u32* bytes) {
    if (!is_socket(fd)) return -1;
    if (!value || !bytes) return static_cast<i32>(fail(EFAULT));
    auto give = [&](const void* from, u32 n) {
        *bytes = least(n, *bytes);
        memcpy(value, from, *bytes);
        return 0;
    };
    u32 n = 4;
    i32 whole = 0;
    if (level == LEVEL_SOCKET) switch (name) {
        case SO_NOSIGPIPE: whole = quiet_socket(fd); return give(&whole, 4);
        case SO_NREAD: lx::call(lx::IOCTL, static_cast<u32>(fd), 0x541B, lx::at(&whole)); return give(&whole, 4);
        case SO_SNDTIMEO:
        case SO_RCVTIMEO: {
            i64 raw[2] = {};
            n = 16;
            if (checked(lx::call(lx::GETSOCKOPT, static_cast<u32>(fd), 1, name == SO_SNDTIMEO ? 21 : 20, lx::at(raw), lx::at(&n))) < 0) return -1;
            const Timeval t{ raw[0], static_cast<i32>(raw[1]), 0 };
            return give(&t, sizeof(t));
        }
        case SO_LINGER:
        case SO_LINGER_SEC: {
            i32 linger[2] = {};
            n = 8;
            if (checked(lx::call(lx::GETSOCKOPT, static_cast<u32>(fd), 1, 13, lx::at(linger), lx::at(&n))) < 0) return -1;
            if (name == SO_LINGER) linger[1] *= TICKS;
            return give(linger, 8);
        }
    }
    const OptionPair* o = find_option(level, name);
    if (!o) return static_cast<i32>(fail(ENOPROTOOPT));
    if (checked(lx::call(lx::GETSOCKOPT, static_cast<u32>(fd), static_cast<u32>(o->linux_level), static_cast<u32>(o->linux_name), lx::at(&whole), lx::at(&n))) < 0) return -1;
    if (o->truth) whole = whole ? name : 0;
    if (level == LEVEL_SOCKET && name == SO_ERROR && whole) whole = darwin_error(whole);
    if (level == LEVEL_SOCKET && (name == SO_SNDBUF || name == SO_RCVBUF)) whole /= 2;
    return give(&whole, 4);
}

inline i32 sendfile(i32 file, i32 fd, i64 offset, i64* length, const void* extra, i32 flags) {
    if (extra) return static_cast<i32>(fail(ENOTSUP));
    if (!length || offset < 0 || *length < 0 || flags) return static_cast<i32>(fail(EINVAL));
    const i64 want = *length;
    i64 done = 0, r = 0;
    *length = 0;
    while (!want || done < want) {
        r = lx::call(lx::SENDFILE, static_cast<u32>(fd), static_cast<u32>(file), lx::at(&offset), want ? static_cast<u64>(want - done) : 0x7FFFF000);
        if (r <= 0) break;
        done += r;
    }
    *length = done;
    return static_cast<i32>(r < 0 ? checked(r) : 0);
}

inline names::Say look_up(const char* name, names::Answer* to) {
    u8 asked[names::MOST_QUESTION], heard[names::MOST_ANSWER];
    u16 id = 0;
    lx::call(lx::GETRANDOM, lx::at(&id), 2, 0);
    to->count = 0;
    const u32 n = names::question(name, id, asked);
    if (!n) return names::Say::NoSuchName;
    const i64 fd = lx::call(lx::SOCKET, AF_INET, SOCK_LETTERS | lx::O_CLOEXEC, 0);
    if (fd < 0) return names::Say::TryAgain;
    const u8 there[16] = { AF_INET, 0, 0, names::PORT, 127, 0, 0, 1 };
    names::Say said = names::Say::TryAgain;
    if (lx::call(lx::CONNECT, static_cast<u64>(fd), lx::at(there), 16) == 0)
        for (u32 turn = 0; turn < names::TRIES && said == names::Say::TryAgain; ++turn) {
            if (lx::call(lx::SENDTO, static_cast<u64>(fd), lx::at(asked), n, lx::MSG_NOSIGNAL) < 0) break;
            const u64 until = clock_gettime_nsec_np(6) + names::PATIENCE_MS * 1000000ull;
            for (;;) {
                const u64 now = clock_gettime_nsec_np(6);
                Pollfd one{ static_cast<i32>(fd), 1, 0 };
                if (now >= until || lx::call(lx::POLL, lx::at(&one), 1, (until - now + 999999) / 1000000) == 0) break;
                const i64 got = lx::call(lx::RECVFROM, static_cast<u64>(fd), lx::at(heard), sizeof(heard), 0x40);
                if (got == -4 || got == -11) continue;
                if (got < 0) break;
                names::read(heard, static_cast<u32>(got), asked, n, to);
                if (to->say == names::Say::NotMine) continue;
                said = to->say;
                break;
            }
        }
    lx::call(lx::CLOSE, static_cast<u64>(fd));
    return said;
}

constexpr i32 AI_PASSIVE = 1, AI_CANONNAME = 2, AI_NUMERICHOST = 4, AI_NUMERICSERV = 0x1000, AI_KNOWN = 0x1F07 | 0x200;
constexpr i32 EAI_AGAIN = 2, EAI_BADFLAGS = 3, EAI_FAIL = 4, EAI_FAMILY = 5, EAI_MEMORY = 6, EAI_NONAME = 8, EAI_SOCKTYPE = 10, EAI_BADHINTS = 12, EAI_PROTOCOL = 13, EAI_OVERFLOW = 14;

struct AddrInfo {
    i32 flags, family, type, protocol;
    u32 length;
    char* name;
    SockAddrIn* address;
    AddrInfo* next;
};
static_assert(sizeof(AddrInfo) == 48 && __builtin_offsetof(AddrInfo, name) == 24);

inline i32 host_named(const char* name, bool digits_only, names::Answer* to) {
    to->count = 0;
    strlcpy(to->name, name, sizeof(to->name));
    if (names::number(name, to->ip[0])) {
        to->count = 1;
        return 0;
    }
    if (digits_only) return EAI_NONAME;
    if (names::same(name, "localhost") || names::same(name, "localhost.")) {
        const u8 home[4] = { 127, 0, 0, 1 };
        memcpy(to->ip[0], home, 4);
        to->count = 1;
        return 0;
    }
    switch (look_up(name, to)) {
        case names::Say::Found: return 0;
        case names::Say::TryAgain: return EAI_AGAIN;
        case names::Say::Nonsense: return EAI_FAIL;
        default: return EAI_NONAME;
    }
}

inline void freeaddrinfo(AddrInfo* list) {
    while (list) {
        AddrInfo* next = list->next;
        free(list->name);
        free(list);
        list = next;
    }
}

inline i32 getaddrinfo(const char* host, const char* service, const AddrInfo* hints, AddrInfo** out) {
    *out = nullptr;
    const AddrInfo want = hints ? *hints : AddrInfo{};
    if (!host && !service) return EAI_NONAME;
    if (want.length || want.name || want.address || want.next) return EAI_BADHINTS;
    if ((want.flags & ~AI_KNOWN) || ((want.flags & AI_CANONNAME) && !host)) return EAI_BADFLAGS;
    if (want.family && want.family != AF_INET && want.family != AF_INET6) return EAI_FAMILY;
    if (want.type < 0 || want.type > 3) return EAI_SOCKTYPE;
    if ((want.type == SOCK_LINES && want.protocol && want.protocol != LEVEL_TCP) || (want.type == SOCK_LETTERS && want.protocol && want.protocol != LEVEL_UDP)) return EAI_BADHINTS;
    const bool letters = want.type != SOCK_LINES && (!want.protocol || want.protocol == LEVEL_UDP), lines = want.type != SOCK_LETTERS && (!want.protocol || want.protocol == LEVEL_TCP);
    u32 port = 0;
    bool to_letters = letters, to_lines = lines;
    if (service && *service && !names::port_number(service, &port)) {
        const names::Service* s = want.flags & AI_NUMERICSERV ? nullptr : names::service_named(service, lines, letters);
        if (!s) return EAI_NONAME;
        port = s->port;
        to_letters = letters && s->letters;
        to_lines = lines && s->lines;
    }
    if (want.family == AF_INET6) return EAI_NONAME;
    names::Answer found;
    if (host) {
        if (const i32 e = host_named(host, want.flags & AI_NUMERICHOST, &found)) return e;
    } else {
        const u8 own[4] = { static_cast<u8>(want.flags & AI_PASSIVE ? 0 : 127), 0, 0, static_cast<u8>(want.flags & AI_PASSIVE ? 0 : 1) };
        memcpy(found.ip[0], own, 4);
        found.count = 1;
    }
    AddrInfo** at = out;
    for (u32 i = 0; i < found.count; ++i)
        for (const i32 type : { SOCK_LETTERS, SOCK_LINES, 3 }) {
            if (type == 3 ? want.type != 3 : !(type == SOCK_LETTERS ? to_letters : to_lines) || want.type == 3) continue;
            AddrInfo* one = static_cast<AddrInfo*>(malloc(sizeof(AddrInfo) + sizeof(SockAddrIn)));
            char* name = one && (want.flags & AI_CANONNAME) && at == out ? strdup(found.name) : nullptr;
            if (!one || ((want.flags & AI_CANONNAME) && at == out && !name)) {
                free(one);
                freeaddrinfo(*out);
                *out = nullptr;
                return EAI_MEMORY;
            }
            *one = AddrInfo{ 0, AF_INET, type, type == SOCK_LINES ? LEVEL_TCP : type == SOCK_LETTERS ? LEVEL_UDP : want.protocol, sizeof(SockAddrIn), name, reinterpret_cast<SockAddrIn*>(one + 1), nullptr };
            *one->address = SockAddrIn{ sizeof(SockAddrIn), AF_INET, { static_cast<u8>(port >> 8), static_cast<u8>(port) }, { found.ip[i][0], found.ip[i][1], found.ip[i][2], found.ip[i][3] }, {} };
            *at = one;
            at = &one->next;
        }
    return 0;
}

inline const char* gai_strerror(i32 e) {
    static const char* const text[] = { "no error", "Address family for nodename not supported", "Temporary failure in name resolution", "Invalid value for ai_flags", "Non-recoverable failure in name resolution", "ai_family not supported",
                                        "Memory allocation failure", "No address associated with nodename", "nodename nor servname provided, or not known", "servname not supported for ai_socktype", "ai_socktype not supported", "System error",
                                        "Bad hints", "Resolved protocol is unknown", "Argument buffer overflow" };
    return e >= 0 && e < static_cast<i32>(sizeof(text) / sizeof(text[0])) ? text[e] : "Unknown error";
}

inline i32 getnameinfo(const SockAddrIn* a, u32 bytes, char* host, u32 host_room, char* service, u32 service_room, i32 flags) {
    if (!a || a->family != AF_INET) return EAI_FAMILY;
    if (bytes != sizeof(SockAddrIn)) return EAI_FAIL;
    if (service && service_room) {
        const u32 port = names::word(a->port);
        const names::Service* s = flags & 8 ? nullptr : names::service_at(port, !(flags & 0x10), flags & 0x10);
        char text[12];
        names::show_number(port, text);
        if (strlcpy(service, s ? s->name : text, service_room) >= service_room) return EAI_OVERFLOW;
    }
    if (host && host_room) {
        const bool home = a->ip[0] == 127 && !a->ip[1] && !a->ip[2] && a->ip[3] == 1;
        char text[16];
        names::show(a->ip, text);
        if (!home && (flags & 4) && !(flags & 2)) return EAI_NONAME;
        if (strlcpy(host, home && !(flags & 2) ? "localhost" : text, host_room) >= host_room) return EAI_OVERFLOW;
    }
    return 0;
}

struct HostEntry {
    char* name;
    char** aliases;
    i32 family, length;
    char** list;
};
struct ServiceEntry {
    char* name;
    char** aliases;
    i32 port;
    char* protocol;
};
struct ProtocolEntry {
    char* name;
    char** aliases;
    i32 number;
};
struct Books {
    names::Answer found;
    char* list[names::MOST_FOUND + 1];
    char* none;
    HostEntry host;
    ServiceEntry service;
    ProtocolEntry protocol;
    char text[INET_TEXT];
};
inline constinit i32 g_host_error = 0;

inline Books* books() {
    Thread* t = self();
    if (!t->books) t->books = calloc(1, sizeof(Books));
    return static_cast<Books*>(t->books);
}

inline HostEntry* gethostbyname2(const char* name, i32 family) {
    Books* b = family == AF_INET ? books() : nullptr;
    if (!b) {
        g_host_error = 3;
        return nullptr;
    }
    if (const i32 e = host_named(name, false, &b->found)) {
        g_host_error = e == EAI_AGAIN ? 2 : e == EAI_FAIL ? 3 : 1;
        return nullptr;
    }
    for (u32 i = 0; i < b->found.count; ++i) b->list[i] = reinterpret_cast<char*>(b->found.ip[i]);
    b->list[b->found.count] = nullptr;
    b->host = { b->found.name, &b->none, AF_INET, 4, b->list };
    g_host_error = 0;
    return &b->host;
}
inline HostEntry* gethostbyname(const char* name) { return gethostbyname2(name, AF_INET); }
inline HostEntry* gethostbyaddr(const void* at, u32 bytes, i32 family) {
    const u8* ip = static_cast<const u8*>(at);
    if (family == AF_INET && bytes == 4 && ip[0] == 127 && !ip[1] && !ip[2] && ip[3] == 1) return gethostbyname("localhost");
    g_host_error = 1;
    return nullptr;
}
inline const char* hstrerror(i32 e) {
    static const char* const text[] = { "Resolver Error 0 (no error)", "Unknown host", "Host name lookup failure", "Unknown server error", "No address associated with name" };
    return e < 0 ? "Resolver internal error" : e < 5 ? text[e] : "Unknown resolver error";
}
inline void herror(const char* what) {
    const char* text = hstrerror(g_host_error);
    if (what && *what) fprintf(g_error_out, "%s: %s\n", what, text);
    else fprintf(g_error_out, "%s\n", text);
}

inline ServiceEntry* service_entry(const names::Service* s, const char* protocol) {
    Books* b = s ? books() : nullptr;
    if (!b) return nullptr;
    const char* kind = protocol ? protocol : s->lines ? "tcp" : "udp";
    b->service = { const_cast<char*>(s->name), &b->none, (s->port & 0xFF) << 8 | s->port >> 8, const_cast<char*>(strcmp(kind, "udp") ? "tcp" : "udp") };
    return &b->service;
}
inline ServiceEntry* getservbyname(const char* name, const char* protocol) { return service_entry(names::service_named(name, !protocol || !strcmp(protocol, "tcp"), !protocol || !strcmp(protocol, "udp")), protocol); }
inline ServiceEntry* getservbyport(i32 port, const char* protocol) {
    return service_entry(names::service_at(static_cast<u32>((port & 0xFF) << 8 | (port >> 8 & 0xFF)), !protocol || !strcmp(protocol, "tcp"), !protocol || !strcmp(protocol, "udp")), protocol);
}
inline ProtocolEntry* protocol_entry(const char* name, i32 number) {
    static constexpr struct { const char* name; i32 number; } known[] = { { "ip", 0 }, { "icmp", 1 }, { "tcp", 6 }, { "udp", 17 } };
    for (const auto& one : known) {
        if (name ? strcmp(one.name, name) != 0 : one.number != number) continue;
        Books* b = books();
        if (!b) return nullptr;
        b->protocol = { const_cast<char*>(one.name), &b->none, one.number };
        return &b->protocol;
    }
    return nullptr;
}
inline ProtocolEntry* getprotobyname(const char* name) { return protocol_entry(name, 0); }
inline ProtocolEntry* getprotobynumber(i32 number) { return protocol_entry(nullptr, number); }

inline i32 inet_aton(const char* text, u8* ip) { return names::number(text, ip); }
inline u32 inet_addr(const char* text) {
    u8 ip[4];
    if (!names::number(text, ip)) return ~0u;
    u32 v;
    memcpy(&v, ip, 4);
    return v;
}
inline char* inet_ntoa(u32 v) {
    Books* b = books();
    if (!b) return nullptr;
    names::show(reinterpret_cast<const u8*>(&v), b->text);
    return b->text;
}
inline i32 inet_pton(i32 family, const char* text, u8* to) {
    if (family == AF_INET) return names::dotted(text, to);
    if (family == AF_INET6) return names::long_number(text, to);
    return static_cast<i32>(fail(EAFNOSUPPORT));
}
inline const char* inet_ntop(i32 family, const u8* from, char* to, u32 room) {
    char text[INET_TEXT];
    if (family != AF_INET && family != AF_INET6) return fail(EAFNOSUPPORT), nullptr;
    if (family == AF_INET) names::show(from, text);
    else names::show_long(from, text);
    if (strlen(text) + 1 > room) return fail(ENOSPC), nullptr;
    return strcpy(to, text);
}

}
