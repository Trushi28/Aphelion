#pragma once
#include "fork.hpp"
#include "panes.hpp"

namespace lx::calls {

constexpr u32 SELECT_WORDS = 16;

struct Args {
    u64 a, b, c, d, e, f;
};

inline i64 duplicate(Thread& t, i64 fd, u32 lowest, bool close_on_exec);

inline i64 open_number(Thread& t, i32 number, u32 flags) {
    Path path;
    {
        fs::Held f(*t.process, number);
        if (!f) return ENOENT;
        if (f->kind != Kind::Regular && f->kind != Kind::Directory) {
            if ((fs::wants_read(flags) && !fs::wants_read(f->flags)) || (fs::wants_write(flags) && !fs::wants_write(f->flags))) return EACCES;
            return duplicate(t, number, 0, (flags & O_CLOEXEC) != 0);
        }
        if (!f->named) return duplicate(t, number, 0, (flags & O_CLOEXEC) != 0);
        path = f->path;
    }
    return fs::open_path(*t.process, path, flags);
}

inline i64 open(Thread& t, i64 dirfd, u64 at, u32 flags) {
    Path path;
    i64 e = fs::resolve_guest(*t.process, dirfd, at, &path);
    if (e) return e;
    if (const i32 number = fs::numbered(path); number >= 0) return open_number(t, number, flags);
    fs::follow(&path);
    return fs::open_path(*t.process, path, flags);
}

inline i64 info_at(Thread& t, i64 dirfd, u64 at, u32 flags, Info* info) {
    char first = 1;
    if (flags & AT_EMPTY_PATH) {
        if (at && !mem::get(at, &first)) return EFAULT;
        if (!at) first = 0;
    }
    if (!first) {
        if (static_cast<i32>(dirfd) != AT_FDCWD) {
            fs::Held f(*t.process, static_cast<i32>(dirfd));
            return f ? fs::info_of(*f, info) : EBADF;
        }
        fs::Place place;
        Path cwd;
        {
            Guard guard(t.process->lock);
            cwd = t.process->cwd;
        }
        return fs::look(cwd, &place, info);
    }
    Path path;
    fs::Place place;
    i64 e = fs::resolve_guest(*t.process, dirfd, at, &path);
    if (e) return e;
    if (const i32 number = fs::numbered(path); number >= 0) {
        fs::Held f(*t.process, number);
        return f ? fs::info_of(*f, info) : ENOENT;
    }
    fs::follow(&path);
    return fs::look(path, &place, info);
}

inline i64 stat(Thread& t, i64 dirfd, u64 at, u32 flags, u64 out) {
    if (flags & ~(AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT | AT_EMPTY_PATH)) return EINVAL;
    Info info;
    i64 e = info_at(t, dirfd, at, flags, &info);
    if (e) return e;
    Stat st;
    fs::fill_stat(info, &st);
    return mem::put(out, st) ? 0 : EFAULT;
}

inline i64 stat_fd(Thread& t, i64 fd, u64 out) {
    fs::Held f(*t.process, fd);
    if (!f) return EBADF;
    Info info;
    i64 e = fs::info_of(*f, &info);
    if (e) return e;
    Stat st;
    fs::fill_stat(info, &st);
    return mem::put(out, st) ? 0 : EFAULT;
}

inline i64 statx(Thread& t, i64 dirfd, u64 at, u32 flags, u32 mask, u64 out) {
    if ((flags & ~(AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT | AT_EMPTY_PATH | AT_STATX_SYNC_TYPE)) || (mask & 0x80000000u)) return EINVAL;
    Info info;
    i64 e = info_at(t, dirfd, at, flags, &info);
    if (e) return e;
    Statx st;
    fs::fill_statx(info, &st);
    return mem::put(out, st) ? 0 : EFAULT;
}

inline i64 access(Thread& t, i64 dirfd, u64 at, u64 mode, u32 flags) {
    if ((mode & ~7ull) || (flags & ~(AT_EACCESS | AT_SYMLINK_NOFOLLOW | AT_EMPTY_PATH))) return EINVAL;
    Info info;
    i64 e = info_at(t, dirfd, at, flags, &info);
    if (e) return e;
    u32 owner = (info.mode >> 6) & 7;
    return (mode & ~static_cast<u64>(owner)) ? EACCES : 0;
}

inline i64 duplicate(Thread& t, i64 fd, u32 lowest, bool close_on_exec) {
    Process& p = *t.process;
    if (lowest >= p.fd_limit) return EINVAL;
    fs::Held f(p, fd);
    if (!f) return EBADF;
    fs::keep(&*f);
    i64 made;
    {
        Guard guard(p.lock);
        made = fs::give_fd_locked(p, &*f, lowest, close_on_exec);
    }
    if (made < 0) fs::release(&*f);
    return made;
}

inline i64 duplicate_to(Thread& t, i64 fd, i64 to, u32 flags, bool strict) {
    Process& p = *t.process;
    if (flags & ~O_CLOEXEC) return EINVAL;
    fs::Held f(p, fd);
    if (!f) return EBADF;
    if (fd == to) return strict ? EINVAL : fd;
    if (to < 0 || to >= p.fd_limit) return EBADF;
    fs::keep(&*f);
    File* old = nullptr;
    {
        Guard guard(p.lock);
        if (p.fd[to].open) old = &fs::g_files[p.fd[to].file];
        p.fd[to] = Descriptor{ fs::index_of(&*f), true, (flags & O_CLOEXEC) != 0 };
    }
    if (old) fs::release(old);
    return to;
}

inline i64 claim(File& f) {
    if (f.kind != Kind::Regular) return EBADF;
    File* w = &f;
    Guard guard(fs::g_files_lock);
    if (!f.writer) w = fs::writer_of(f.identity);
    if (!w) return ENOLCK;
    u8 nothing = 0;
    i64 e = os::file_write(w->handle, 0, &nothing, 0);
    return e == fileabi::ERR_BUSY ? EAGAIN : fs::error_of(e);
}

template <typename Try>
i64 until_free(Thread& t, bool wait, Try attempt) {
    for (;;) {
        i64 e = attempt();
        if (e != EAGAIN || !wait) return e;
        e = task::block(t, nullptr, 0, os::clock_ns() + events::SLICE_NS);
        if (e < 0) return e == EINTR ? RESTART : e;
    }
}

inline i64 range_ok(File& f, const FileLock& lock) {
    constexpr i64 MOST = 0x7FFFFFFFFFFFFFFF;
    i64 from = 0;
    if (lock.whence == 1) from = static_cast<i64>(fs::Seat(f).at);
    if (lock.whence == 2) {
        u64 size = 0;
        if (const i64 e = fs::size_now(f, &size)) return e;
        from = static_cast<i64>(size);
    }
    if (lock.start > MOST - from) return EOVERFLOW;
    from += lock.start;
    if (from < 0) return EINVAL;
    if (lock.length > 0) return lock.length - 1 > MOST - from ? EOVERFLOW : 0;
    return from + lock.length < 0 ? EINVAL : 0;
}

inline i64 record_lock(Thread& t, File& f, u64 what, u64 at) {
    constexpr u64 ASK = 5, WAIT = 7;
    constexpr i16 SHARED = 0, EXCLUSIVE = 1, NONE = 2;
    FileLock lock{};
    if (!mem::get(at, &lock)) return EFAULT;
    if (lock.type < SHARED || lock.type > NONE || lock.whence < 0 || lock.whence > 2) return EINVAL;
    if (f.kind != Kind::Regular || (f.flags & O_PATH)) return EBADF;
    if (what == ASK && lock.type == NONE) return EINVAL;
    if (const i64 e = range_ok(f, lock)) return e;
    if (what == ASK) {
        i64 e = claim(f);
        if (e && e != EAGAIN) return e;
        if (e) lock = FileLock{ EXCLUSIVE, 0, 0, 0, -1 };
        else lock.type = NONE;
        return mem::put(at, lock) ? 0 : EFAULT;
    }
    if (lock.type == NONE) return 0;
    if (!(lock.type == EXCLUSIVE ? fs::wants_write(f.flags) : fs::wants_read(f.flags))) return EBADF;
    return until_free(t, what == WAIT, [&] { return claim(f); });
}

inline i64 whole_lock(Thread& t, i64 fd, u64 operation) {
    constexpr u64 SHARED = 1, EXCLUSIVE = 2, NO_WAIT = 4, DROP = 8;
    u64 kind = operation & ~NO_WAIT;
    if (kind != SHARED && kind != EXCLUSIVE && kind != DROP) return EINVAL;
    fs::Held f(*t.process, fd);
    if (!f || (f->flags & O_PATH)) return EBADF;
    if (kind == DROP) {
        f->held_lock = 0;
        return 0;
    }
    if (f->kind != Kind::Regular) return ENOLCK;
    return until_free(t, !(operation & NO_WAIT), [&]() -> i64 {
        i64 e = claim(*f);
        if (e) return e;
        Guard guard(fs::g_files_lock);
        if (f->held_lock != kind) f->held_lock = 0;
        for (const File& other : fs::g_files)
            if (other.refs && &other != &*f && other.identity == f->identity && other.held_lock && (other.held_lock == EXCLUSIVE || kind == EXCLUSIVE)) return EAGAIN;
        f->held_lock = static_cast<u8>(kind);
        return 0;
    });
}

inline i64 control(Thread& t, i64 fd, u64 what, u64 value) {
    constexpr u32 CHANGEABLE = O_APPEND | O_NONBLOCK | O_DIRECT;
    fs::Held f(*t.process, fd);
    if (!f) return EBADF;
    switch (what) {
        case 0: return duplicate(t, fd, static_cast<u32>(least(value, ~0u)), false);
        case 1030: return duplicate(t, fd, static_cast<u32>(least(value, ~0u)), true);
        case 1: return t.process->fd[fd].close_on_exec;
        case 2: {
            Guard guard(t.process->lock);
            if (!t.process->fd[fd].open) return EBADF;
            t.process->fd[fd].close_on_exec = (value & 1) != 0;
            return 0;
        }
        case 3: return f->flags;
        case 4: f->flags = (f->flags & ~CHANGEABLE) | (static_cast<u32>(value) & CHANGEABLE); return 0;
        case 5:
        case 6:
        case 7: return record_lock(t, *f, what, value);
        case 1031:
        case 1032:
            if (f->kind != Kind::PipeRead && f->kind != Kind::PipeWrite) return EBADF;
            return what == 1031 && value > PIPE_BYTES ? EPERM : static_cast<i64>(PIPE_BYTES);
        default: return EINVAL;
    }
}

inline i64 device_control(Thread& t, i64 fd, u64 what, u64 value) {
    fs::Held f(*t.process, fd);
    if (!f) return EBADF;
    constexpr u64 FIOCLEX = 0x5451, FIONCLEX = 0x5450, FIONBIO = 0x5421, FIONREAD = 0x541B;
    if (what == FIOCLEX || what == FIONCLEX) return control(t, fd, 2, what == FIOCLEX);
    if (what == FIONREAD && f->kind == Kind::Socket && net::of(*f).plug.phase == net::Phase::Listening) return EINVAL;
    if (what == FIONREAD && f->kind == Kind::Socket) return mem::put(value, net::next_bytes(*f)) ? 0 : EFAULT;
    if (what == FIONREAD && f->kind == Kind::PipeRead) return mem::put(value, static_cast<u32>(events::waiting_in(*f))) ? 0 : EFAULT;
    if (what != FIONBIO && f->kind == Kind::Sound) return snd::control(*f, static_cast<u32>(what), value);
    if (what != FIONBIO && (f->kind == Kind::Line || f->kind == Kind::Sheet)) return panes::control(*t.process, *f, what, value);
    if (what != FIONBIO) return f->kind == Kind::Terminal ? tty::control(t, what, value) : ENOTTY;
    u32 on = 0;
    if (!mem::get(value, &on)) return EFAULT;
    f->flags = on ? f->flags | O_NONBLOCK : f->flags & ~O_NONBLOCK;
    return 0;
}

inline i64 make_pipe(Thread& t, u64 at, u32 flags) {
    if (flags & ~(O_CLOEXEC | O_NONBLOCK | O_DIRECT)) return EINVAL;
    if (flags & O_DIRECT) return EINVAL;
    if (!mem::writable(at, 8)) return EFAULT;
    u64 pair[2] = {};
    i64 e = os::pipe_create(PIPE_BYTES, pair);
    if (e) return fs::error_of(e);
    u32 kept = flags & O_NONBLOCK;
    bool on_exec = (flags & O_CLOEXEC) != 0;
    File* reader = fs::new_file(Kind::PipeRead, kept, pair[0]);
    if (!reader) {
        os::handle_close(pair[0]);
        os::handle_close(pair[1]);
        return ENFILE;
    }
    File* writer = fs::new_file(Kind::PipeWrite, kept | O_WRONLY, pair[1]);
    if (!writer) {
        os::handle_close(pair[1]);
        fs::release(reader);
        return ENFILE;
    }
    {
        Guard guard(fs::g_files_lock);
        writer->identity = reader->identity;
    }
    i32 fd[2];
    fd[0] = static_cast<i32>(fs::give_fd(*t.process, reader, on_exec));
    if (fd[0] < 0) {
        fs::release(writer);
        return fd[0];
    }
    fd[1] = static_cast<i32>(fs::give_fd(*t.process, writer, on_exec));
    if (fd[1] < 0) {
        (void)fs::close_fd(*t.process, fd[0]);
        return fd[1];
    }
    return mem::put(at, fd) ? 0 : EFAULT;
}

inline i64 map(Thread& t, const Args& x) {
    u64 address = x.a, bytes = x.b, offset = x.f;
    u32 prot = static_cast<u32>(x.c), flags = static_cast<u32>(x.d), type = flags & MAP_TYPE;
    if (bytes == 0 || (offset & (PAGE - 1)) || (prot & ~PROT_ALL)) return EINVAL;
    if (type != MAP_SHARED && type != MAP_PRIVATE && type != MAP_SHARED_VALIDATE) return EINVAL;
    if (flags & MAP_HUGETLB) return ENOMEM;
    if (flags & MAP_GROWSDOWN) return EOPNOTSUPP;
    mem::Where where = (flags & MAP_FIXED_NOREPLACE) ? mem::Where::ExactlyIfFree : (flags & MAP_FIXED) ? mem::Where::Exactly : mem::Where::Anywhere;
    if (flags & MAP_ANONYMOUS) return mem::map(address, bytes, prot, where, true, type != MAP_PRIVATE);
    fs::Held f(*t.process, static_cast<i32>(x.e));
    if (!f) return EBADF;
    if (f->kind == Kind::Zero) return mem::map(address, bytes, prot, where, true, type != MAP_PRIVATE);
    if (f->kind == Kind::Sheet) return panes::map(*f, bytes, offset, prot, type != MAP_PRIVATE, where == mem::Where::Anywhere);
    if (f->kind != Kind::Regular) return ENODEV;
    if ((f->flags & O_PATH) || !fs::wants_read(f->flags)) return EACCES;
    if (type != MAP_PRIVATE && fs::wants_write(f->flags)) return ENODEV;
    if (type != MAP_PRIVATE && (prot & PROT_WRITE)) return EACCES;
    if (mem::writable_code(prot)) return EACCES;
    u64 size = 0;
    i64 e = fs::size_now(*f, &size);
    if (e) return e;
    i64 at = mem::map(address, bytes, PROT_READ | PROT_WRITE, where, false);
    if (at < 0) return at;
    u64 content = offset < size ? least(size - offset, bytes) : 0;
    e = content ? io::read_regular(*f, offset, static_cast<u64>(at), content) : 0;
    if (e >= 0 && static_cast<u64>(e) != content) e = content && !mem::writable(static_cast<u64>(at), content) ? ENOMEM : EIO;
    if (e >= 0 && prot != (PROT_READ | PROT_WRITE)) e = mem::protect(static_cast<u64>(at), bytes, prot);
    if (e < 0) {
        (void)mem::unmap(static_cast<u64>(at), bytes);
        return e == EFAULT ? ENOMEM : e;
    }
    return at;
}

inline i64 advise(u64 at, u64 bytes, u64 advice) {
    constexpr u64 DONTNEED = 4, FREE = 8;
    if (advice == DONTNEED) return mem::discard(at, bytes);
    if (at & (PAGE - 1)) return EINVAL;
    if (advice <= 3 || advice == FREE || (advice >= 14 && advice <= 17) || advice == 20 || advice == 21) return 0;
    return EINVAL;
}

inline i64 remap(const Args& x) {
    constexpr u64 MAY_MOVE = 1;
    if (x.d & ~MAY_MOVE) return EINVAL;
    return mem::resize(x.a, x.b, x.c, (x.d & MAY_MOVE) != 0);
}

inline i64 poll(Thread& t, u64 at, u64 count, u64 deadline) {
    if (count > events::MAX_POLLS) return EINVAL;
    Poll list[events::MAX_POLLS];
    u64 bytes = count * sizeof(Poll);
    if (!mem::writable(at, bytes)) return EFAULT;
    __builtin_memcpy(list, reinterpret_cast<const void*>(at), bytes);
    i64 r = events::poll(t, list, static_cast<u32>(count), deadline);
    if (r >= 0) {
        if (!mem::writable(at, bytes)) return EFAULT;
        __builtin_memcpy(reinterpret_cast<void*>(at), list, bytes);
    }
    return r;
}

inline i64 select(Thread& t, u64 count, const u64 (&sets)[3], u64 deadline) {
    if (static_cast<i32>(count) < 0) return EINVAL;
    count = least(count, SELECT_WORDS * 64);
    const u64 word = mem::word_bytes(), bytes = (count + word * 8 - 1) / (word * 8) * word;
    u64 want[3][SELECT_WORDS] = {};
    u64 got[3][SELECT_WORDS] = {};
    for (u32 k = 0; k < 3; ++k) {
        if (!sets[k]) continue;
        if (!mem::writable(sets[k], bytes)) return EFAULT;
        __builtin_memcpy(want[k], reinterpret_cast<const void*>(sets[k]), bytes);
    }
    Poll list[MAX_FDS];
    u32 n = 0;
    for (u32 fd = 0; fd < count; ++fd) {
        i16 events = 0;
        u64 bit = 1ull << (fd % 64);
        if (want[0][fd / 64] & bit) events |= POLLIN;
        if (want[1][fd / 64] & bit) events |= POLLOUT;
        bool special = (want[2][fd / 64] & bit) != 0;
        if (!events && !special) continue;
        if (fd >= MAX_FDS) return EBADF;
        list[n++] = Poll{ static_cast<i32>(fd), events, 0 };
    }
    i64 r = events::poll(t, list, n, deadline);
    if (r < 0) return r;
    i64 total = 0;
    for (u32 i = 0; i < n; ++i) {
        if (list[i].returned & POLLNVAL) return EBADF;
        u32 fd = static_cast<u32>(list[i].fd);
        u64 bit = 1ull << (fd % 64);
        if ((want[0][fd / 64] & bit) && (list[i].returned & (POLLIN | POLLHUP | POLLERR))) {
            got[0][fd / 64] |= bit;
            ++total;
        }
        if ((want[1][fd / 64] & bit) && (list[i].returned & (POLLOUT | POLLERR))) {
            got[1][fd / 64] |= bit;
            ++total;
        }
    }
    for (u32 k = 0; k < 3; ++k) {
        if (!sets[k]) continue;
        if (!mem::writable(sets[k], bytes)) return EFAULT;
        __builtin_memcpy(reinterpret_cast<void*>(sets[k]), got[k], bytes);
    }
    return total;
}

template <typename Wait>
i64 with_mask(Thread& t, u64 mask_at, u64 set_bytes, Wait wait) {
    if (!mask_at) return wait();
    u64 mask = 0;
    if (set_bytes != 8) return EINVAL;
    if (!mem::get(mask_at, &mask)) return EFAULT;
    t.mask_after = t.mask;
    t.restore_mask = true;
    t.mask = mask & ~task::UNBLOCKABLE;
    return wait();
}

inline i64 futex(Thread& t, const Args& x) {
    u32 operation = static_cast<u32>(x.b);
    bool wall = (operation & FUTEX_REALTIME) != 0;
    u32 value = static_cast<u32>(x.c);
    u64 deadline = NEVER;
    switch (operation & ~(FUTEX_PRIVATE | FUTEX_REALTIME)) {
        case FUTEX_WAIT: {
            i64 e = sysinfo::deadline_after(x.d, &deadline);
            return e ? e : task::futex_wait(t, x.a, value, ~0u, deadline);
        }
        case FUTEX_WAIT_BITSET: {
            i64 e = sysinfo::deadline_at(x.d, wall, &deadline);
            return e ? e : task::futex_wait(t, x.a, value, static_cast<u32>(x.f), deadline);
        }
        case FUTEX_WAKE: return task::futex_wake(x.a, value, ~0u);
        case FUTEX_WAKE_BITSET: return task::futex_wake(x.a, value, static_cast<u32>(x.f));
        case FUTEX_REQUEUE: return task::futex_requeue(x.a, value, x.e, static_cast<u32>(x.d), false, 0);
        case FUTEX_CMP_REQUEUE: return task::futex_requeue(x.a, value, x.e, static_cast<u32>(x.d), true, static_cast<u32>(x.f));
        default: return ENOSYS;
    }
}

struct LocalBlock {
    u32 entry, base, limit, flags;
};
constexpr u32 LOCAL_ENTRY = 12;
constexpr u32 FLAT_ENTRY = userabi::SELECTOR_USER_DATA >> 3;
constexpr u32 EMPTY_BLOCK = 0x28;

inline i64 local_block(CloneArgs* c) {
    if (!mem::g.narrow || !(c->flags & CLONE_SETTLS)) return 0;
    LocalBlock b;
    if (!mem::get(c->tls, &b)) return EFAULT;
    if (b.entry != LOCAL_ENTRY && b.entry != FLAT_ENTRY) return EINVAL;
    c->tls = b.base;
    return 0;
}

inline i64 clone3(Thread& t, u64 at, u64 bytes) {
    CloneArgs c{};
    if (bytes < sizeof(c)) return EINVAL;
    if (bytes > PAGE) return E2BIG;
    if (!mem::readable(at, bytes)) return EFAULT;
    __builtin_memcpy(&c, reinterpret_cast<const void*>(at), sizeof(c));
    for (u64 i = sizeof(c); i < bytes; ++i)
        if (reinterpret_cast<const u8*>(at)[i]) return E2BIG;
    if ((c.stack == 0) != (c.stack_bytes == 0)) return EINVAL;
    const i64 e = local_block(&c);
    return e ? e : fork::clone(t, c);
}

inline void notice_strike(const task::Ended& ended) {
    if (ended.signal && (task::bit(ended.signal) & task::KEY_SIGNALS)) __atomic_store_n(&task::g_key_is_near, true, __ATOMIC_RELAXED);
}

inline i64 wait4(Thread& t, i64 pid, u64 status_at, u64 options, u64 usage_at) {
    if (options & ~static_cast<u64>(WAIT4_KNOWN)) return EINVAL;
    task::Ended ended{};
    i64 r = task::wait_child(t, static_cast<i32>(pid), (options & WNOHANG) != 0, false, &ended);
    if (r <= 0) return r;
    notice_strike(ended);
    i32 status = ended.signal ? static_cast<i32>(ended.signal) : (ended.code & 0xFF) << 8;
    if (status_at && !mem::put(status_at, status)) return EFAULT;
    if (usage_at && !mem::put(usage_at, sysinfo::usage_of(ended.spent))) return EFAULT;
    return r;
}

inline i64 waitid(Thread& t, u64 kind, u64 id, u64 info_at, u64 options) {
    if (!(options & WEXITED) || (options & ~static_cast<u64>(WAIT4_KNOWN | WEXITED | WNOWAIT))) return EINVAL;
    if (kind > 2 || (kind == 1 && static_cast<i32>(id) <= 0) || (kind == 2 && static_cast<i32>(id) < 0)) return EINVAL;
    task::Ended ended{};
    i64 r = task::wait_child(t, kind == 0 ? task::ANY_CHILD : kind == 1 ? static_cast<i32>(id) : -static_cast<i64>(static_cast<i32>(id)), (options & WNOHANG) != 0, (options & WNOWAIT) != 0, &ended);
    if (r < 0) return r;
    SigInfo info{};
    if (r > 0) {
        notice_strike(ended);
        info.signal = SIGCHLD;
        info.code = ended.signal ? CLD_KILLED : CLD_EXITED;
        info.sender.pid = static_cast<i32>(ended.pid);
        info.sender.uid = USER_ID;
        info.sender.status = ended.signal ? static_cast<i32>(ended.signal) : ended.code;
    }
    return info_at && !mem::put(info_at, info) ? EFAULT : 0;
}

inline i64 change_directory(Thread& t, const Path& to) {
    fs::Place place;
    Info info;
    i64 e = fs::look(to, &place, &info);
    if (e) return e;
    if (info.kind != Kind::Directory) return ENOTDIR;
    Guard guard(t.process->lock);
    t.process->cwd = to;
    t.process->cwd.directory = false;
    return 0;
}

inline i64 current_directory(Thread& t, u64 at, u64 bytes) {
    char text[PATH_CAP + 1];
    u32 n;
    {
        Guard guard(t.process->lock);
        n = t.process->cwd.length;
        text[0] = '/';
        __builtin_memcpy(text + 1, t.process->cwd.text, n + 1);
    }
    if (bytes < n + 2) return ERANGE;
    if (!mem::writable(at, n + 2)) return EFAULT;
    __builtin_memcpy(reinterpret_cast<void*>(at), text, n + 2);
    return n + 2;
}

inline i64 read_link(Thread& t, i64 dirfd, u64 at, u64 out, u64 bytes) {
    if (static_cast<i64>(bytes) <= 0) return EINVAL;
    Path path;
    i64 e = fs::resolve_guest(*t.process, dirfd, at, &path);
    if (e) return e;
    Path target;
    bool found = false;
    if (same_text(path.text, "proc/self/exe") && fs::g_program.length) {
        target = fs::g_program;
        found = true;
    } else if (starts_with(path.text, "proc/self/fd/") && path.text[13]) {
        i64 fd = 0;
        for (const char* d = path.text + 13; *d && fd < MAX_FDS; ++d) fd = *d >= '0' && *d <= '9' ? fd * 10 + (*d - '0') : MAX_FDS;
        fs::Held f(*t.process, fd);
        if (!f || !f->named) return ENOENT;
        target = f->path;
        found = true;
    }
    if (!found) {
        fs::Place place;
        Info info;
        e = fs::look(path, &place, &info);
        return e ? e : EINVAL;
    }
    char text[PATH_CAP + 1];
    text[0] = '/';
    __builtin_memcpy(text + 1, target.text, target.length + 1);
    u64 n = least(bytes, target.length + 1);
    if (!mem::writable(out, n)) return EFAULT;
    __builtin_memcpy(reinterpret_cast<void*>(out), text, n);
    return static_cast<i64>(n);
}

inline i64 rename(Thread& t, i64 from_fd, u64 from_at, i64 to_fd, u64 to_at, u64 flags) {
    constexpr u64 NO_REPLACE = 1;
    if (flags & ~NO_REPLACE) return EINVAL;
    Path from, to;
    i64 e = fs::resolve_guest(*t.process, from_fd, from_at, &from);
    if (e == 0) e = fs::folder_of(from);
    if (e == 0) e = fs::resolve_guest(*t.process, to_fd, to_at, &to);
    return e ? e : fs::rename_path(from, to, !(flags & NO_REPLACE));
}

inline i64 unlink(Thread& t, i64 dirfd, u64 at, u64 flags) {
    if (flags & ~static_cast<u64>(AT_REMOVEDIR)) return EINVAL;
    Path path;
    i64 e = fs::resolve_guest(*t.process, dirfd, at, &path);
    return e ? e : fs::remove_path(path, (flags & AT_REMOVEDIR) != 0);
}

inline i64 make_directory(Thread& t, i64 dirfd, u64 at) {
    Path path;
    i64 e = fs::resolve_guest(*t.process, dirfd, at, &path);
    return e ? e : fs::make_directory(path);
}

constexpr i64 mode_answer(u64 mode) { return (mode & 0600) == 0600 && !(mode & 07000) ? 0 : EPERM; }
constexpr i64 owner_answer(u64 user, u64 group) {
    bool keep_user = static_cast<u32>(user) == ~0u || user == USER_ID;
    bool keep_group = static_cast<u32>(group) == ~0u || group == USER_ID;
    return keep_user && keep_group ? 0 : EPERM;
}

inline i64 for_path(Thread& t, i64 dirfd, u64 at, u32 flags, i64 answer) {
    Info info;
    i64 e = info_at(t, dirfd, at, flags, &info);
    return e ? e : answer;
}

inline i64 for_fd(Thread& t, i64 fd, i64 answer) {
    fs::Held f(*t.process, fd);
    return f ? answer : EBADF;
}

inline i64 resize_file(File& f, i64 size) {
    if (size < 0) return EINVAL;
    if (f.kind == Kind::Sheet && fs::wants_write(f.flags)) return panes::resize(f, size);
    if (f.kind != Kind::Regular || !fs::wants_write(f.flags) || (f.flags & O_PATH)) return EINVAL;
    Guard guard(f.lock);
    i64 e = os::file_resize(f.handle, static_cast<u64>(size));
    return e ? fs::error_of(e) : 0;
}

inline i64 truncate(Thread& t, u64 at, i64 size) {
    if (size < 0) return EINVAL;
    i64 fd = open(t, AT_FDCWD, at, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return fd;
    i64 e;
    {
        fs::Held f(*t.process, fd);
        e = f ? resize_file(*f, size) : EBADF;
    }
    (void)fs::close_fd(*t.process, fd);
    return e;
}

inline i64 stamp(const Path& path, u64 mtime_ms) {
    fs::Place place;
    Info info;
    i64 e = fs::look(path, &place, &info);
    if (e || place.special != Kind::Free) return e;
    if (place.library) return EPERM;
    Guard guard(fs::g_files_lock);
    if (File* w = fs::writer_of(info.identity)) return fs::error_of(os::file_set_time(w->handle, mtime_ms));
    u64 handle = 0;
    e = fs::open_native(place, RIGHT_WRITE, &handle);
    if (e) return e;
    e = os::file_set_time(handle, mtime_ms);
    os::handle_close(handle);
    return fs::error_of(e);
}

inline i64 wanted_time(u64 times_at, bool micro, u64* mtime_ms, bool* leave) {
    constexpr i64 NOW = 0x3FFFFFFF, OMIT = 0x3FFFFFFE;
    *mtime_ms = fileabi::TIME_NOW;
    *leave = false;
    if (!times_at) return 0;
    Timespec times[2];
    if (!mem::get(times_at, &times)) return EFAULT;
    for (Timespec& at : times) {
        if (!micro && (at.nanoseconds == NOW || at.nanoseconds == OMIT)) continue;
        if (at.nanoseconds < 0 || at.nanoseconds >= (micro ? 1000000 : 1000000000)) return EINVAL;
    }
    const Timespec& m = times[1];
    if (!micro && m.nanoseconds == NOW) return 0;
    if (!micro && m.nanoseconds == OMIT) {
        *leave = true;
        return 0;
    }
    if (m.seconds < 0 || static_cast<u64>(m.seconds) > fileabi::MAX_TIME_MS / 1000) return EINVAL;
    *mtime_ms = static_cast<u64>(m.seconds) * 1000 + static_cast<u64>(m.nanoseconds) / (micro ? 1000 : 1000000);
    return 0;
}

inline i64 set_times(Thread& t, i64 dirfd, u64 at, u64 times_at, u32 flags, bool micro = false) {
    if (flags & ~(AT_SYMLINK_NOFOLLOW | AT_EMPTY_PATH)) return EINVAL;
    u64 mtime_ms = 0;
    bool leave = false;
    i64 e = wanted_time(times_at, micro, &mtime_ms, &leave);
    if (e) return e;
    Path path;
    if (at) {
        e = fs::resolve_guest(*t.process, dirfd, at, &path);
        if (e) return e;
    } else {
        fs::Held f(*t.process, static_cast<i32>(dirfd));
        if (!f) return EBADF;
        if (!f->named) return 0;
        path = f->path;
    }
    if (leave) {
        fs::Place place;
        Info info;
        return fs::look(path, &place, &info);
    }
    return stamp(path, mtime_ms);
}

inline i64 set_time_seconds(Thread& t, u64 at, u64 pair_at) {
    if (!pair_at) return set_times(t, AT_FDCWD, at, 0, 0);
    Moments pair;
    if (!mem::get(pair_at, &pair)) return EFAULT;
    if (pair.modified < 0 || static_cast<u64>(pair.modified) > fileabi::MAX_TIME_MS / 1000) return EINVAL;
    Path path;
    i64 e = fs::resolve_guest(*t.process, AT_FDCWD, at, &path);
    return e ? e : stamp(path, static_cast<u64>(pair.modified) * 1000);
}

inline i64 close_range(Thread& t, u64 first, u64 last, u64 flags) {
    constexpr u64 ON_EXEC = 4;
    if ((flags & ~ON_EXEC) || first > last) return EINVAL;
    for (u64 fd = first; fd <= last && fd < MAX_FDS; ++fd) {
        if (flags & ON_EXEC) {
            Guard guard(t.process->lock);
            if (t.process->fd[fd].open) t.process->fd[fd].close_on_exec = true;
        } else {
            (void)fs::close_fd(*t.process, static_cast<i64>(fd));
        }
    }
    return 0;
}

inline i64 random(u64 at, u64 bytes, u64 flags) {
    if (flags & ~7ull) return EINVAL;
    u8 probe;
    if (!io::random_bytes(&probe, 1)) return ENOSYS;
    return io::fill_guest(at, least(bytes, 0x1FFFFFF), true);
}

inline i64 three_ids(u64 a, u64 b, u64 c) { return mem::put(a, USER_ID) && mem::put(b, USER_ID) && mem::put(c, USER_ID) ? 0 : EFAULT; }

inline i64 vectors(Thread& t, i64 fd, const Args& x, bool write) {
    fs::Held f(*t.process, fd);
    if (!f) return EBADF;
    if (f->kind == Kind::Epoll) return EINVAL;
    if (f->kind == Kind::Socket) {
        if (x.c > MAX_VECTORS) return EINVAL;
        const net::Parts parts{ x.b, static_cast<u32>(x.c), {} };
        u64 bytes = 0;
        if (const i64 e = parts.total(&bytes); e || !bytes) return e;
        return write ? net::send(t, *f, parts, 0, nullptr) : net::read(t, *f, parts);
    }
    return io::each_vector(x.b, x.c, [&](u64 at, u64 bytes, i64) { return write ? io::write_file(t, *f, at, bytes) : io::read_file(t, *f, at, bytes); });
}

inline i64 for_socket(Thread& t, u64 number, const Args& x) {
    fs::Held f(*t.process, static_cast<i32>(x.a));
    if (!f || (f->flags & O_PATH)) return EBADF;
    if (f->kind == Kind::Line && (number == SYS_sendmsg || number == SYS_recvmsg)) return panes::message(t, *f, x.b, static_cast<u32>(x.c), number == SYS_sendmsg);
    if (f->kind != Kind::Socket) return ENOTSOCK;
    const u32 flags = static_cast<u32>(x.d);
    switch (number) {
        case SYS_connect: return net::connect(t, *f, x.b, static_cast<u32>(x.c));
        case SYS_accept: return net::accept(t, *f, x.b, x.c, 0);
        case SYS_accept4: return net::accept(t, *f, x.b, x.c, flags);
        case SYS_sendto: {
            net::Place to{};
            bool none = true;
            if (x.e && x.f)
                if (const i64 e = net::read_address(x.e, static_cast<u32>(x.f), &to, &none)) return e;
            return net::send(t, *f, net::one(x.b, least(x.c, MAX_TRANSFER)), flags, none ? nullptr : &to);
        }
        case SYS_recvfrom: {
            net::Place from{};
            u32 told = 0;
            const i64 n = net::receive(t, *f, net::one(x.b, least(x.c, MAX_TRANSFER)), flags, &from, &told);
            if (n < 0 || !x.e) return n;
            const i64 e = net::give_address(x.e, x.f, net::of(*f), from);
            return e ? e : n;
        }
        case SYS_sendmsg: return net::message(t, *f, x.b, static_cast<u32>(x.c), true);
        case SYS_recvmsg: return net::message(t, *f, x.b, static_cast<u32>(x.c), false);
        case SYS_sendmmsg: return net::messages(t, *f, x.b, static_cast<u32>(x.c), flags, 0, true);
        case SYS_recvmmsg: return net::messages(t, *f, x.b, static_cast<u32>(x.c), flags, x.e, false);
        case SYS_shutdown: return net::shutdown(*f, static_cast<u32>(x.b));
        case SYS_bind: return net::bind(*f, x.b, static_cast<u32>(x.c));
        case SYS_listen: return net::listen(*f);
        case SYS_getsockname: return net::own_name(*f, x.b, x.c, false);
        case SYS_getpeername: return net::own_name(*f, x.b, x.c, true);
        case SYS_setsockopt: return net::set_option(*f, static_cast<u32>(x.b), static_cast<u32>(x.c), x.d, static_cast<u32>(x.e));
        default: return net::get_option(*f, static_cast<u32>(x.b), static_cast<u32>(x.c), x.d, x.e);
    }
}

inline i64 answer(Thread& t, u64 number, const Args& x) {
    Process& p = *t.process;
    const i64 fd = static_cast<i32>(x.a);
    switch (number) {
        case SYS_read: {
            fs::Held f(p, fd);
            return f ? io::read_file(t, *f, x.b, x.c) : EBADF;
        }
        case SYS_write: {
            fs::Held f(p, fd);
            return f ? io::write_file(t, *f, x.b, x.c) : EBADF;
        }
        case SYS_readv: return vectors(t, fd, x, false);
        case SYS_writev: return vectors(t, fd, x, true);
        case SYS_pread64: return io::at_offset(t, fd, x.b, x.c, static_cast<i64>(x.d), false);
        case SYS_pwrite64: return io::at_offset(t, fd, x.b, x.c, static_cast<i64>(x.d), true);
        case SYS_preadv:
        case SYS_pwritev:
            return io::each_vector(x.b, x.c, [&](u64 at, u64 bytes, i64 done) { return io::at_offset(t, fd, at, bytes, static_cast<i64>(x.d) + done, number == SYS_pwritev); });
        case SYS_open: return open(t, AT_FDCWD, x.a, static_cast<u32>(x.b));
        case SYS_creat: return open(t, AT_FDCWD, x.a, O_CREAT | O_WRONLY | O_TRUNC);
        case SYS_openat: return open(t, fd, x.b, static_cast<u32>(x.c));
        case SYS_close: return fs::close_fd(p, fd);
        case SYS_close_range: return close_range(t, static_cast<u32>(x.a), static_cast<u32>(x.b), x.c);
        case SYS_stat:
        case SYS_lstat: return stat(t, AT_FDCWD, x.a, 0, x.b);
        case SYS_fstat: return stat_fd(t, fd, x.b);
        case SYS_newfstatat: return stat(t, fd, x.b, static_cast<u32>(x.d), x.c);
        case SYS_statx: return statx(t, fd, x.b, static_cast<u32>(x.c), static_cast<u32>(x.d), x.e);
        case SYS_access: return access(t, AT_FDCWD, x.a, x.b, 0);
        case SYS_faccessat: return access(t, fd, x.b, x.c, 0);
        case SYS_faccessat2: return access(t, fd, x.b, x.c, static_cast<u32>(x.d));
        case SYS_lseek: {
            fs::Held f(p, fd);
            return f ? io::seek(*f, static_cast<i64>(x.b), x.c) : EBADF;
        }
        case SYS_getdents64: {
            fs::Held f(p, fd);
            return f ? io::list_directory(*f, x.b, static_cast<u32>(x.c)) : EBADF;
        }
        case SYS_sendfile: return io::transfer(t, fd, 0, static_cast<i32>(x.b), x.c, x.d);
        case SYS_copy_file_range: return x.f ? EINVAL : io::transfer(t, static_cast<i32>(x.c), x.d, fd, x.b, x.e);
        case SYS_dup: return duplicate(t, fd, 0, false);
        case SYS_dup2: return duplicate_to(t, fd, static_cast<i32>(x.b), 0, false);
        case SYS_dup3: return duplicate_to(t, fd, static_cast<i32>(x.b), static_cast<u32>(x.c), true);
        case SYS_fcntl: return control(t, fd, static_cast<u32>(x.b), x.c);
        case SYS_ioctl: return device_control(t, fd, static_cast<u32>(x.b), x.c);
        case SYS_flock: return whole_lock(t, fd, x.b);
        case SYS_fsync:
        case SYS_fdatasync:
        case SYS_syncfs:
        case SYS_fadvise64: return for_fd(t, fd, 0);
        case SYS_sync: return 0;
        case SYS_fallocate: return for_fd(t, fd, EOPNOTSUPP);
        case SYS_truncate: return truncate(t, x.a, static_cast<i64>(x.b));
        case SYS_ftruncate: {
            fs::Held f(p, fd);
            return f ? resize_file(*f, static_cast<i64>(x.b)) : EBADF;
        }
        case SYS_pipe: return make_pipe(t, x.a, 0);
        case SYS_pipe2: return make_pipe(t, x.a, static_cast<u32>(x.b));
        case SYS_poll: return poll(t, x.a, static_cast<u32>(x.b), static_cast<i32>(x.c) < 0 ? NEVER : os::clock_ns() + static_cast<u32>(x.c) * MS);
        case SYS_ppoll: {
            u64 deadline = 0;
            i64 e = sysinfo::deadline_after(x.c, &deadline);
            return e ? e : with_mask(t, x.d, x.e, [&] { return poll(t, x.a, static_cast<u32>(x.b), deadline); });
        }
        case SYS_select: {
            u64 deadline = NEVER;
            Timespec limit;
            if (x.e) {
                if (!mem::get(x.e, &limit)) return EFAULT;
                if (limit.seconds < 0 || limit.nanoseconds < 0) return EINVAL;
                deadline = os::clock_ns() + least(static_cast<u64>(limit.seconds), 1ull << 32) * sysinfo::SECOND + least(static_cast<u64>(limit.nanoseconds), 1ull << 40) * 1000;
            }
            return select(t, x.a, { x.b, x.c, x.d }, deadline);
        }
        case SYS_pselect6: {
            u64 deadline = 0;
            MaskAt mask{};
            i64 e = sysinfo::deadline_after(x.e, &deadline);
            if (e) return e;
            if (x.f && !mem::get(x.f, &mask)) return EFAULT;
            return with_mask(t, mask.at, mask.bytes, [&] { return select(t, x.a, { x.b, x.c, x.d }, deadline); });
        }
        case SYS_epoll_create: return static_cast<i32>(x.a) <= 0 ? EINVAL : events::make_set(p, 0);
        case SYS_epoll_create1: return events::make_set(p, static_cast<u32>(x.a));
        case SYS_epoll_ctl: return events::change_set(p, fd, x.b, static_cast<i32>(x.c), x.d);
        case SYS_epoll_wait: return events::wait_set(t, fd, x.b, static_cast<i32>(x.c), static_cast<i32>(x.d) < 0 ? NEVER : os::clock_ns() + static_cast<u32>(x.d) * MS);
        case SYS_epoll_pwait: {
            u64 deadline = static_cast<i32>(x.d) < 0 ? NEVER : os::clock_ns() + static_cast<u32>(x.d) * MS;
            return with_mask(t, x.e, x.f, [&] { return events::wait_set(t, fd, x.b, static_cast<i32>(x.c), deadline); });
        }
        case SYS_epoll_pwait2: {
            u64 deadline = 0;
            i64 e = sysinfo::deadline_after(x.d, &deadline);
            return e ? e : with_mask(t, x.e, x.f, [&] { return events::wait_set(t, fd, x.b, static_cast<i32>(x.c), deadline); });
        }
        case SYS_eventfd: return events::make_counter(p, static_cast<u32>(x.a), 0);
        case SYS_eventfd2: return events::make_counter(p, static_cast<u32>(x.a), static_cast<u32>(x.b));
        case SYS_getcwd: return current_directory(t, x.a, x.b);
        case SYS_chdir: {
            Path to;
            i64 e = fs::resolve_guest(p, AT_FDCWD, x.a, &to);
            return e ? e : change_directory(t, to);
        }
        case SYS_fchdir: {
            fs::Held f(p, fd);
            if (!f) return EBADF;
            return f->kind == Kind::Directory ? change_directory(t, f->path) : ENOTDIR;
        }
        case SYS_mkdir: return make_directory(t, AT_FDCWD, x.a);
        case SYS_mkdirat: return make_directory(t, fd, x.b);
        case SYS_rmdir: return unlink(t, AT_FDCWD, x.a, AT_REMOVEDIR);
        case SYS_unlink: return unlink(t, AT_FDCWD, x.a, 0);
        case SYS_unlinkat: return unlink(t, fd, x.b, static_cast<u32>(x.c));
        case SYS_rename: return rename(t, AT_FDCWD, x.a, AT_FDCWD, x.b, 0);
        case SYS_renameat: return rename(t, fd, x.b, static_cast<i32>(x.c), x.d, 0);
        case SYS_renameat2: return rename(t, fd, x.b, static_cast<i32>(x.c), x.d, static_cast<u32>(x.e));
        case SYS_link:
        case SYS_linkat:
        case SYS_symlink:
        case SYS_symlinkat: return EPERM;
        case SYS_readlink: return read_link(t, AT_FDCWD, x.a, x.b, static_cast<u64>(static_cast<i32>(x.c)));
        case SYS_readlinkat: return read_link(t, fd, x.b, x.c, static_cast<u64>(static_cast<i32>(x.d)));
        case SYS_chmod: return for_path(t, AT_FDCWD, x.a, 0, mode_answer(x.b));
        case SYS_fchmod: return for_fd(t, fd, mode_answer(x.b));
        case SYS_fchmodat: return for_path(t, fd, x.b, 0, mode_answer(x.c));
        case SYS_chown:
        case SYS_lchown: return for_path(t, AT_FDCWD, x.a, 0, owner_answer(x.b, x.c));
        case SYS_fchown: return for_fd(t, fd, owner_answer(x.b, x.c));
        case SYS_fchownat: return for_path(t, fd, x.b, static_cast<u32>(x.e), owner_answer(x.c, x.d));
        case SYS_utimensat: return set_times(t, fd, x.b, x.c, static_cast<u32>(x.d));
        case SYS_futimesat: return set_times(t, fd, x.b, x.c, 0, true);
        case SYS_utimes: return set_times(t, AT_FDCWD, x.a, x.b, 0, true);
        case SYS_utime: return set_time_seconds(t, x.a, x.b);
        case SYS_umask: {
            Guard guard(p.lock);
            u32 before = p.umask;
            p.umask = static_cast<u32>(x.a) & 0777;
            return before;
        }

        case SYS_mmap: return map(t, x);
        case SYS_munmap: return mem::unmap(x.a, x.b);
        case SYS_mprotect: return mem::protect(x.a, x.b, static_cast<u32>(x.c));
        case SYS_mremap: return remap(x);
        case SYS_brk: return static_cast<i64>(mem::move_heap(x.a));
        case SYS_madvise: return advise(x.a, x.b, x.c);
        case SYS_msync: return mem::residency(x.a, x.b, 0) == ENOMEM ? ENOMEM : 0;
        case SYS_mincore: return mem::residency(x.a, x.b, x.c);
        case SYS_mlock: return mem::pin(x.a, x.b);
        case SYS_munlock:
        case SYS_mlockall:
        case SYS_munlockall: return 0;

        case SYS_clone: {
            CloneArgs c{};
            c.flags = x.a & ~0xFFull;
            c.exit_signal = x.a & 0xFF;
            c.stack = x.b;
            c.parent_tid = x.c;
            c.child_tid = x.d;
            c.tls = x.e;
            return fork::clone(t, c);
        }
        case SYS_clone3: return clone3(t, x.a, x.b);
        case SYS_vfork: {
            CloneArgs c{};
            c.flags = CLONE_VM | CLONE_VFORK;
            c.exit_signal = SIGCHLD;
            return fork::clone(t, c);
        }
        case SYS_fork: {
            CloneArgs c{};
            c.exit_signal = SIGCHLD;
            return fork::clone(t, c);
        }
        case SYS_execve: return fork::execute(t, AT_FDCWD, x.a, x.b, x.c);
        case SYS_execveat: return x.e ? EINVAL : fork::execute(t, fd, x.b, x.c, x.d);
        case SYS_exit:
            if (task::leave_borrowed(t, static_cast<i64>(x.a & 0xFF))) {
                t.parent_side = true;
                return 0;
            }
            if (__atomic_load_n(&task::g_live, __ATOMIC_ACQUIRE) == 1 && task::struck_at_the_end(t)) return RESTART_ALWAYS;
            task::leave_thread(t, static_cast<i32>(x.a));
        case SYS_exit_group:
            if (task::leave_borrowed(t, static_cast<i64>(x.a & 0xFF))) {
                t.parent_side = true;
                return 0;
            }
            if (task::struck_at_the_end(t)) return RESTART_ALWAYS;
            task::leave_process(static_cast<i64>(x.a & 0xFF));
        case SYS_wait4: return wait4(t, static_cast<i64>(x.a), x.b, static_cast<u32>(x.c), x.d);
        case SYS_waitid: return waitid(t, x.a, x.b, x.c, static_cast<u32>(x.d));
        case SYS_futex: return futex(t, x);
        case SYS_set_tid_address: t.clear_tid = x.a; return t.tid;
        case SYS_set_robust_list:
            if (x.b != 24) return EINVAL;
            t.robust = x.a;
            return 0;
        case SYS_get_robust_list: return x.a == 0 && mem::put(x.b, t.robust) && mem::put(x.c, u64{ 24 }) ? 0 : x.a ? EPERM : EFAULT;
        case SYS_sched_yield: os::yield(); return 0;

        case SYS_rt_sigaction: return sig::set_action(t, x.a, x.b, x.c, x.d);
        case SYS_rt_sigprocmask: return sig::set_mask(t, x.a, x.b, x.c, x.d);
        case SYS_rt_sigpending: tty::look(t); return x.b > 8 ? EINVAL : mem::put(x.a, (t.pending | task::g_pending) & t.mask) ? 0 : EFAULT;
        case SYS_rt_sigsuspend: {
            u64 mask = 0;
            if (x.b != 8) return EINVAL;
            return mem::get(x.a, &mask) ? sig::suspend(t, mask) : EFAULT;
        }
        case SYS_rt_sigtimedwait: {
            u64 deadline = 0;
            i64 e = sysinfo::deadline_after(x.c, &deadline);
            return e ? e : sig::wait_for(t, x.a, x.b, deadline, x.d);
        }
        case SYS_sigaltstack: return sig::set_alternate(t, x.a, x.b);
        case SYS_alarm: return timers::alarm(t, x.a);
        case SYS_getitimer: return timers::get_interval(x.a, x.b);
        case SYS_setitimer: return timers::set_interval(t, static_cast<u32>(x.a), x.b, x.c);
        case SYS_timer_create: return timers::make(static_cast<u64>(static_cast<i32>(x.a)), x.b, x.c);
        case SYS_timer_settime: return timers::set(t, static_cast<u32>(x.a), x.b, x.c, x.d);
        case SYS_timer_gettime: return timers::get(static_cast<u32>(x.a), x.b);
        case SYS_timer_getoverrun: return timers::missed(static_cast<u32>(x.a));
        case SYS_timer_delete: return timers::remove(static_cast<u32>(x.a));
        case SYS_pause: return sig::suspend(t, t.mask);
        case SYS_kill: return sig::send(t, static_cast<i32>(x.a), x.b);
        case SYS_tkill: return sig::send_thread(t, -1, static_cast<i32>(x.a), x.b);
        case SYS_tgkill: return static_cast<i32>(x.a) <= 0 ? EINVAL : sig::send_thread(t, static_cast<i32>(x.a), static_cast<i32>(x.b), x.c);

        case SYS_getpid: return p.pid;
        case SYS_getpgrp: return p.group;
        case SYS_getpgid: return task::group_of(p, static_cast<i32>(x.a), false);
        case SYS_getsid: return task::group_of(p, static_cast<i32>(x.a), true);
        case SYS_setpgid: return task::set_group(t, static_cast<i32>(x.a), static_cast<i32>(x.b));
        case SYS_setsid: return task::new_session(p);
        case SYS_getppid: return p.parent;
        case SYS_gettid: return task::is_child(t) ? p.pid : t.tid;
        case SYS_getuid:
        case SYS_geteuid:
        case SYS_getgid:
        case SYS_getegid: return USER_ID;
        case SYS_setuid:
        case SYS_setgid: return static_cast<u32>(x.a) == USER_ID ? 0 : EPERM;
        case SYS_getresuid:
        case SYS_getresgid: return three_ids(x.a, x.b, x.c);
        case SYS_getgroups: return 0;
        case SYS_uname: return sysinfo::name(x.a);
        case SYS_sysinfo: return sysinfo::memory(x.a);
        case SYS_getrusage: return sysinfo::usage(static_cast<i32>(x.a), x.b);
        case SYS_times: return sysinfo::times(x.a);
        case SYS_getrlimit: return sysinfo::limits(t, 0, x.a, 0, x.b);
        case SYS_setrlimit: return sysinfo::limits(t, 0, x.a, x.b, 0);
        case SYS_prlimit64: return sysinfo::limits(t, x.a, x.b, x.c, x.d);
        case SYS_prctl: return sysinfo::process_control(t, static_cast<u32>(x.a), x.b);
        case SYS_arch_prctl: return sysinfo::thread_base(t, static_cast<u32>(x.a), x.b);
        case SYS_getpriority: return x.a <= 2 ? 20 : EINVAL;
        case SYS_sched_getscheduler:
        case SYS_sched_get_priority_max:
        case SYS_sched_get_priority_min: return 0;
        case SYS_sched_getparam: return mem::put(x.b, 0u) ? 0 : EFAULT;
        case SYS_sched_getaffinity: return sysinfo::affinity(x.b, x.c);
        case SYS_getrandom: return random(x.a, x.b, x.c);

        case SYS_clock_gettime: {
            u64 ns = 0;
            i64 e = sysinfo::read_clock(x.a, &ns);
            return e ? e : mem::put(x.b, sysinfo::spec(ns)) ? 0 : EFAULT;
        }
        case SYS_clock_getres: {
            u64 ns = 0;
            i64 e = sysinfo::read_clock(x.a, &ns);
            return e || !x.b ? e : mem::put(x.b, Timespec{ 0, 1 }) ? 0 : EFAULT;
        }
        case SYS_gettimeofday: {
            Timespec now = sysinfo::spec(sysinfo::wall_ns());
            now.nanoseconds /= 1000;
            return !x.a || mem::put(x.a, now) ? 0 : EFAULT;
        }
        case SYS_time: {
            i64 now = static_cast<i64>(sysinfo::wall_ns() / sysinfo::SECOND);
            return x.a && !mem::put(x.a, now) ? EFAULT : now;
        }
        case SYS_nanosleep: return sysinfo::sleep(t, 1, false, x.a, x.b);
        case SYS_clock_nanosleep: return sysinfo::sleep(t, x.a, (x.b & 1) != 0, x.c, x.d);
        case SYS_socket: return net::make(p, static_cast<u32>(x.a), x.b, static_cast<u32>(x.c), 0);
        case SYS_socketpair: return x.d ? net::make(p, static_cast<u32>(x.a), x.b, static_cast<u32>(x.c), x.d) : EFAULT;
        case SYS_connect:
        case SYS_accept:
        case SYS_accept4:
        case SYS_sendto:
        case SYS_recvfrom:
        case SYS_sendmsg:
        case SYS_recvmsg:
        case SYS_sendmmsg:
        case SYS_recvmmsg:
        case SYS_shutdown:
        case SYS_bind:
        case SYS_listen:
        case SYS_getsockname:
        case SYS_getpeername:
        case SYS_setsockopt:
        case SYS_getsockopt: return for_socket(t, number, x);
        default: return ENOSYS;
    }
}

inline void syscall(Thread& t) {
    trapabi::Record& r = t.record;
    u64 number = r.rax;
    if (number == SYS_rt_sigreturn) {
        if (!sig::come_back(t)) sig::force(t, SIGSEGV, SignalNote{ SI_KERNEL, 0, 0, 0 });
        sig::deliver(t, false, 0);
        return;
    }
    Args x{ r.rdi, r.rsi, r.rdx, r.r10, r.r8, r.r9 };
    i64 result = answer(t, number, x);
    task::attend(t);
    if (t.parent_side) {
        t.parent_side = false;
        sig::deliver(t, false, 0);
        return;
    }
    r.rax = static_cast<u64>(result);
    sig::deliver(t, true, number);
}

}

#include "calls32.hpp"

namespace lx::calls {

inline void trap(Thread& t) {
    task::leave_if_replaced(t);
    if (mem::g.narrow && trapabi::narrow(t.record)) {
        narrow_trap(t);
    } else if (t.record.kind == trapabi::KIND_SYSCALL) {
        syscall(t);
    } else {
        if (t.record.kind == trapabi::KIND_TICK) task::attend(t);
        else sig::on_fault(t);
        sig::deliver(t, false, 0);
    }
    task::leave_if_replaced(t);
}

}
