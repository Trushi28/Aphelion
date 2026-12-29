#pragma once
#include "events.hpp"

/// The way to Cornea for programs of other systems: lines that carry words and one file at a time, and sheets of shared memory.
namespace lx::panes {

constexpr u32 MOST_WORD = 256;
constexpr u32 NEW_LINE = 0x4150AF01;
constexpr u32 DONT_WAIT = 0x40, NO_SIGNAL = 0x4000, ON_EXEC = 0x40000000, CUT_SHORT = 0x20, NO_ROOM = 0x8;
constexpr u32 SOCKET_LEVEL = 1, GIVES_FILES = 1;
constexpr u64 MOST_SHEET = static_cast<u64>(vmregion::MAX_OBJECT_PAGES) * PAGE;

struct Enclosed {
    u64 bytes;
    u32 level;
    u32 kind;
    i32 fd;
    u32 pad;
};
static_assert(sizeof(Enclosed) == 24);
constexpr u64 ENCLOSED = 20;

inline i64 open(File& f) {
    if (f.kind == Kind::Sheet || (f.flags & O_PATH)) return 0;
    if (!fs::g_panes) return ENXIO;
    const i64 rights = os::handle_info(fs::g_panes);
    const i64 e = rights < 0 ? rights : os::handle_copy(fs::g_panes, static_cast<u64>(rights), &f.handle);
    return e ? fs::error_of(e) : 0;
}

inline i64 new_line(Process& p, u64 at) {
    if (!mem::writable(at, 8)) return EFAULT;
    u64 pair[2] = {};
    if (const i64 e = os::channel_create(pair)) return fs::error_of(e);
    i32 fd[2] = { -1, -1 };
    for (u32 i = 0; i < 2; ++i) {
        File* f = fs::new_file(Kind::Line, O_RDWR, pair[i]);
        if (!f) os::handle_close(pair[i]);
        const i64 got = f ? fs::give_fd(p, f, true) : ENFILE;
        if (got >= 0) {
            fd[i] = static_cast<i32>(got);
            continue;
        }
        if (i == 0) os::handle_close(pair[1]);
        else (void)fs::close_fd(p, fd[0]);
        return got;
    }
    return mem::put(at, fd) ? 0 : EFAULT;
}

inline i64 control(Process& p, File& f, u64 what, u64 value) { return f.kind == Kind::Line && what == NEW_LINE ? new_line(p, value) : ENOTTY; }

inline i64 resize(File& f, i64 size) {
    if (size <= 0 || static_cast<u64>(size) > MOST_SHEET) return EINVAL;
    Guard guard(f.lock);
    if (f.handle) return f.position == static_cast<u64>(size) ? 0 : EINVAL;
    const i64 e = os::object_create(page_up(static_cast<u64>(size)) / PAGE, &f.handle);
    if (e) {
        f.handle = 0;
        return e == userabi::ERR_LIMIT ? ENOMEM : fs::error_of(e);
    }
    f.position = static_cast<u64>(size);
    return 0;
}

inline i64 map(File& f, u64 bytes, u64 offset, u32 prot, bool shared, bool anywhere) {
    if (!shared || !anywhere || (prot & ~(PROT_READ | PROT_WRITE)) || !(prot & PROT_READ)) return EINVAL;
    if ((prot & PROT_WRITE) && !fs::wants_write(f.flags)) return EACCES;
    Guard guard(f.lock);
    if (!f.handle || offset >= page_up(f.position) || page_up(bytes) > page_up(f.position) - offset) return EINVAL;
    return mem::map_object(f.handle, offset, bytes, prot);
}

inline i64 read_enclosed(Process& p, const Message& m, u64* handle) {
    Enclosed c{};
    *handle = 0;
    if (!m.extra_bytes) return 0;
    if (m.extra_bytes < ENCLOSED || !mem::readable(m.extra, ENCLOSED)) return EINVAL;
    __builtin_memcpy(&c, reinterpret_cast<const void*>(m.extra), ENCLOSED);
    if (c.bytes != ENCLOSED || c.level != SOCKET_LEVEL || c.kind != GIVES_FILES) return EINVAL;
    fs::Held f(p, c.fd);
    if (!f) return EBADF;
    if ((f->kind != Kind::Line && f->kind != Kind::Sheet) || !f->handle) return EINVAL;
    const i64 rights = os::handle_info(f->handle);
    const i64 e = rights < 0 ? rights : os::handle_copy(f->handle, static_cast<u64>(rights), handle);
    return e ? fs::error_of(e) : 0;
}

inline i64 wait(Thread& t, const File& f, u32 want, u32 flags) {
    if ((f.flags & O_NONBLOCK) || (flags & DONT_WAIT)) return EAGAIN;
    handleabi::WaitEntry entry{ f.handle, want | handleabi::WAIT_HANGUP, 0 };
    const i64 r = task::block(t, &entry, 1, NEVER);
    return r < 0 ? (r == EINTR ? RESTART : r) : 0;
}

inline i64 send(Thread& t, File& f, const Message& m, u32 flags) {
    u8 word[MOST_WORD];
    u64 bytes = 0;
    if ((flags & ~(DONT_WAIT | NO_SIGNAL)) || m.name_bytes) return EINVAL;
    for (u64 i = 0; i < m.count; ++i) {
        Vector v;
        if (!mem::get(m.parts + i * sizeof(Vector), &v)) return EFAULT;
        if (v.bytes > MOST_WORD - bytes) return EMSGSIZE;
        if (!v.bytes) continue;
        if (!mem::readable(v.base, v.bytes)) return EFAULT;
        __builtin_memcpy(word + bytes, reinterpret_cast<const void*>(v.base), v.bytes);
        bytes += v.bytes;
    }
    if (!bytes) return EINVAL;
    u64 handle = 0;
    if (const i64 e = read_enclosed(*t.process, m, &handle)) return e;
    for (;;) {
        i64 e = os::channel_send(f.handle, word, bytes, &handle, handle ? 1 : 0);
        if (e == 0) return static_cast<i64>(bytes);
        if (e == handleabi::ERR_AGAIN) {
            e = wait(t, f, handleabi::WAIT_WRITABLE, flags);
            if (e == 0) continue;
        } else e = fs::error_of(e);
        if (handle) os::handle_close(handle);
        return e;
    }
}

inline i64 receive(Thread& t, File& f, u64 at, Message& m, u32 flags) {
    u8 word[MOST_WORD];
    u64 handle[2] = {};
    if (flags & ~(DONT_WAIT | ON_EXEC)) return EINVAL;
    i64 r;
    for (;;) {
        r = os::channel_recv(f.handle, word, sizeof(word), handle, 2, false);
        if (r != handleabi::ERR_AGAIN) break;
        if (const i64 e = wait(t, f, handleabi::WAIT_READABLE, flags)) return e;
    }
    if (r < 0 && r != handleabi::ERR_CLOSED) return fs::error_of(r);
    const u32 bytes = r < 0 ? 0 : handleabi::recv_bytes(r), many = r < 0 ? 0 : handleabi::recv_handles(r);
    const u64 room = m.extra_bytes;
    m.flags = 0;
    m.extra_bytes = 0;
    m.name_bytes = 0;
    if (many > 1) os::handle_close(handle[1]);
    i64 trouble = 0;
    u64 done = 0;
    for (u64 i = 0; i < m.count && done < bytes; ++i) {
        Vector v;
        if (!mem::get(m.parts + i * sizeof(Vector), &v)) trouble = EFAULT;
        const u64 part = trouble ? 0 : least(v.bytes, bytes - done);
        if (part && !mem::writable(v.base, part)) trouble = EFAULT;
        if (trouble) break;
        if (part) __builtin_memcpy(reinterpret_cast<void*>(v.base), word + done, part);
        done += part;
    }
    if (done < bytes) m.flags |= CUT_SHORT;
    if (many) {
        const i64 pages = os::object_pages(handle[0]);
        File* s = !trouble && pages > 0 && room >= ENCLOSED && mem::writable(m.extra, ENCLOSED) ? fs::new_file(Kind::Sheet, 0, handle[0]) : nullptr;
        if (!s) os::handle_close(handle[0]);
        else s->position = static_cast<u64>(pages) * PAGE;
        const i64 fd = s ? fs::give_fd(*t.process, s, (flags & ON_EXEC) != 0) : -1;
        if (fd >= 0) {
            const Enclosed c{ ENCLOSED, SOCKET_LEVEL, GIVES_FILES, static_cast<i32>(fd), 0 };
            __builtin_memcpy(reinterpret_cast<void*>(m.extra), &c, ENCLOSED);
            m.extra_bytes = ENCLOSED;
        } else m.flags |= NO_ROOM;
    }
    if (trouble) return trouble;
    return mem::put(at, m) ? static_cast<i64>(done) : EFAULT;
}

inline i64 message(Thread& t, File& f, u64 at, u32 flags, bool out) {
    Message m;
    if (mem::g.narrow) return EOPNOTSUPP;
    if (!mem::get(at, &m)) return EFAULT;
    if (m.count > MAX_VECTORS) return EMSGSIZE;
    return out ? send(t, f, m, flags) : receive(t, f, at, m, flags);
}

}
