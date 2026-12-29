#pragma once
#include "tasks.hpp"

namespace lx::tty {
inline u64 keys();
inline u32 waiting();
inline bool ready(Thread& t);
}

namespace lx::snd {
inline bool room(const File& f);
}

namespace lx::net {
inline u32 ready(const File& f, u32 want);
inline u32 watched(const File& f, u32 want, u64* handle);
inline u64 waiting(const File& f);
}

namespace lx::events {

constexpr u32 MAX_SETS = 8;
constexpr u32 MAX_POLLS = 256;
constexpr u64 SLICE_NS = 10000000;
constexpr u64 COUNTER_TOP = ~0ull - 1;
constexpr u32 IN = 0x001, OUT = 0x004, ERR = 0x008, HUP = 0x010, HALF = 0x2000, READS = 0x041, WRITES = 0x104;
constexpr u32 ONE_SHOT = 1u << 30, EDGE = 1u << 31;
constexpr u32 LEAVE = 1u << 31;

struct Source {
    File* file;
    u32 want;
    u32 got;
};

struct Watch {
    File* file;
    i32 fd;
    u32 events;
    u64 data;
    u32 reported;
    u32 serial;
    u64 waiting;
    bool armed;
};

struct Set {
    Lock lock;
    bool used;
    u32 sleepers;
    u32 serial;
    Watch watch[MAX_FDS];
};

inline constinit Lock g_sets_lock{};
inline constinit Lock g_making{};
inline constinit Lock g_glancing{};
inline constinit Set g_sets[MAX_SETS]{};
inline volatile u32 g_sets_used = 0;

inline u64 waiting_in(const File& f) {
    if (f.kind == Kind::Terminal) return tty::waiting();
    if (f.kind == Kind::Socket) return net::waiting(f);
    fileabi::Stat st{};
    return f.kind == Kind::PipeRead && os::file_stat(f.handle, &st) == 0 ? st.size : 0;
}

inline bool is_pipe(const File& f) { return f.kind == Kind::PipeRead || f.kind == Kind::PipeWrite; }

inline u32 end_wants(const File& f, u32 want) {
    u32 all = handleabi::WAIT_HANGUP;
    if (f.kind != Kind::PipeWrite && (want & READS)) all |= handleabi::WAIT_READABLE;
    if (f.kind != Kind::PipeRead && (want & WRITES)) all |= handleabi::WAIT_WRITABLE;
    return all;
}

inline u32 always_ready(const File& f, u32 want) {
    u32 can = 0;
    if (fs::wants_read(f.flags)) can |= READS;
    if (fs::wants_write(f.flags)) can |= WRITES;
    return can & want;
}

inline void poke(Set& s, const File& f) {
    u8 one = 1;
    for (u32 i = 0; i < s.sleepers; ++i) (void)os::file_write(f.listing, 0, &one, 1);
}

inline File* file_of(const Set& s) {
    for (File& f : fs::g_files)
        if (f.refs && f.kind == Kind::Epoll && &g_sets[f.position] == &s) return &f;
    return nullptr;
}

template <typename Change>
void each_watch(const File& f, Change change) {
    if (__atomic_load_n(&g_sets_used, __ATOMIC_ACQUIRE) == 0) return;
    Guard sets(g_sets_lock);
    for (Set& s : g_sets) {
        if (!s.used) continue;
        Guard guard(s.lock);
        bool changed = false;
        for (Watch& w : s.watch)
            if (w.file == &f) changed = change(w) || changed;
        File* own = changed && s.sleepers ? file_of(s) : nullptr;
        if (own) poke(s, *own);
    }
}

inline void ran_dry(const File& f, u32 bits) {
    each_watch(f, [&](Watch& w) {
        bool was = (w.reported & bits) != 0;
        w.reported &= ~bits;
        w.waiting = 0;
        return was;
    });
}

inline void stir(const File& f) {
    each_watch(f, [](Watch& w) {
        w.reported = 0;
        w.waiting = 0;
        return true;
    });
}

inline void took(const File& f, u64 bytes) {
    each_watch(f, [&](Watch& w) {
        w.waiting -= least(w.waiting, bytes);
        return false;
    });
}

inline u32 epoll_ready(Thread& t, const File& f);

inline i64 query(Thread& t, Source* source, u32 count) {
    handleabi::WaitEntry entry[handleabi::MAX_WAIT_ENTRIES];
    u32 owner[handleabi::MAX_WAIT_ENTRIES];
    u32 held = 0;
    u32 ready = 0;
    auto settle = [&]() -> i64 {
        if (!held) return 0;
        i64 r = os::handle_wait(entry, held, 0);
        if (r < 0 && r != handleabi::ERR_TIMEDOUT) return fs::error_of(r);
        for (u32 i = 0; i < held; ++i) {
            Source& s = source[owner[i]];
            const bool line = s.file->kind == Kind::Line, reads = s.file->kind == Kind::PipeRead || line;
            bool gone = (entry[i].got & handleabi::WAIT_HANGUP) != 0;
            if (gone && line) s.got |= READS & s.want;
            if (gone) s.got |= reads ? HUP : ERR | (WRITES & s.want);
            if ((entry[i].got & handleabi::WAIT_READABLE) && !(gone && !line && waiting_in(*s.file) == 0)) s.got |= READS & s.want;
            if (entry[i].got & handleabi::WAIT_WRITABLE) s.got |= WRITES & s.want;
        }
        held = 0;
        return 0;
    };
    for (u32 i = 0; i < count; ++i) {
        Source& s = source[i];
        s.got = 0;
        if (is_pipe(*s.file) || s.file->kind == Kind::Line) {
            const u32 want = end_wants(*s.file, s.want);
            entry[held] = { s.file->handle, want, 0 };
            owner[held++] = i;
            if (held == handleabi::MAX_WAIT_ENTRIES) {
                i64 e = settle();
                if (e) return e;
            }
        } else if (s.file->kind == Kind::Event) {
            Guard guard(s.file->lock);
            if (s.file->position) s.got |= READS & s.want;
            if (s.file->position < COUNTER_TOP) s.got |= WRITES & s.want;
        } else if (s.file->kind == Kind::Epoll) {
            s.got = epoll_ready(t, *s.file) & s.want;
        } else if (s.file->kind == Kind::Terminal) {
            s.got = always_ready(*s.file, s.want) & ~READS;
            if ((s.want & READS) && fs::wants_read(s.file->flags) && tty::ready(t)) s.got |= READS & s.want;
        } else if (s.file->kind == Kind::Socket) {
            s.got = net::ready(*s.file, s.want);
        } else if (s.file->kind == Kind::Sound) {
            if ((s.want & WRITES) && snd::room(*s.file)) s.got = WRITES & s.want;
        } else {
            s.got = always_ready(*s.file, s.want);
        }
    }
    i64 e = settle();
    if (e) return e;
    for (u32 i = 0; i < count; ++i) ready += source[i].got != 0;
    return ready;
}

inline i64 sleep(Thread& t, const Source* source, u32 count, u64 poked, bool slice, u64 deadline) {
    constexpr u32 ROOM = handleabi::MAX_WAIT_ENTRIES - 2;
    handleabi::WaitEntry entry[ROOM];
    u32 used = 0;
    if (poked) entry[used++] = { poked, handleabi::WAIT_READABLE, 0 };
    for (u32 i = 0; i < count; ++i) {
        const File& f = *source[i].file;
        u32 want = 0;
        u64 handle = f.kind == Kind::Terminal ? tty::keys() : f.handle;
        if (f.kind == Kind::Socket) want = net::watched(f, source[i].want, &handle);
        else if (is_pipe(f) || f.kind == Kind::Line) want = end_wants(f, source[i].want);
        else if (f.kind == Kind::Event && (source[i].want & READS)) want = handleabi::WAIT_READABLE;
        else if (f.kind == Kind::Event || f.kind == Kind::Epoll || f.kind == Kind::Sound) slice = true;
        else if (f.kind == Kind::Terminal && (source[i].want & READS)) want = handleabi::WAIT_READABLE | handleabi::WAIT_HANGUP;
        if (!want) continue;
        if (used == ROOM) {
            slice = true;
            break;
        }
        entry[used++] = { handle, want, 0 };
    }
    if (slice) deadline = least(deadline, os::clock_ns() + SLICE_NS);
    i64 r = task::block(t, entry, used, deadline);
    return r < 0 ? r : 0;
}

inline i64 poll(Thread& t, Poll* list, u32 count, u64 deadline) {
    Source source[MAX_POLLS];
    u32 owner[MAX_POLLS];
    u32 used = 0, invalid = 0;
    for (u32 i = 0; i < count; ++i) {
        list[i].returned = 0;
        if (list[i].fd < 0) continue;
        fs::Held f(*t.process, list[i].fd);
        if (!f) {
            list[i].returned = POLLNVAL;
            ++invalid;
            continue;
        }
        fs::keep(&*f);
        owner[used] = i;
        source[used++] = { &*f, static_cast<u16>(list[i].events), 0 };
    }
    i64 ready = 0;
    for (;;) {
        bool late = invalid || (deadline != NEVER && os::clock_ns() >= deadline);
        ready = query(t, source, used);
        if (ready || late) break;
        i64 e = sleep(t, source, used, 0, false, deadline);
        if (e == 0) continue;
        ready = query(t, source, used);
        if (ready == 0) ready = e;
        break;
    }
    for (u32 i = 0; i < used; ++i) {
        list[owner[i]].returned = static_cast<i16>(source[i].got);
        fs::release(source[i].file);
    }
    return ready < 0 ? ready : ready + invalid;
}

inline i64 new_paired(Process& p, Kind kind, u32 flags, bool on_exec, u64 position) {
    u64 pair[2] = {};
    i64 e = os::pipe_create(64, pair);
    if (e) return fs::error_of(e);
    File* f = fs::new_file(kind, flags, pair[0]);
    if (!f) {
        os::handle_close(pair[0]);
        os::handle_close(pair[1]);
        return ENFILE;
    }
    f->listing = pair[1];
    f->position = position;
    return fs::give_fd(p, f, on_exec);
}

constexpr u32 SEMAPHORE = 1;

inline i64 make_counter(Process& p, u32 start, u32 flags) {
    if (flags & ~(SEMAPHORE | O_NONBLOCK | O_CLOEXEC)) return EINVAL;
    i64 fd = new_paired(p, Kind::Event, O_RDWR | (flags & O_NONBLOCK), (flags & O_CLOEXEC) != 0, 0);
    if (fd < 0) return fd;
    fs::Held f(p, fd);
    if (f) f->semaphore = (flags & SEMAPHORE) != 0;
    if (f && start) {
        Guard guard(f->lock);
        u8 one = 1;
        f->position = start;
        (void)os::file_write(f->listing, 0, &one, 1);
    }
    return fd;
}

inline i64 read_counter(Thread& t, File& f, u64 to, u64 bytes) {
    if (bytes < 8) return EINVAL;
    if (!mem::writable(to, 8)) return EFAULT;
    for (;;) {
        {
            Guard guard(f.lock);
            if (f.position) {
                u64 value = f.semaphore ? 1 : f.position;
                f.position -= value;
                u8 byte;
                if (!f.position) (void)os::file_read(f.handle, 0, &byte, 1);
                return mem::put(to, value) ? 8 : EFAULT;
            }
        }
        ran_dry(f, READS);
        if (f.flags & O_NONBLOCK) return EAGAIN;
        handleabi::WaitEntry entry{ f.handle, handleabi::WAIT_READABLE, 0 };
        i64 r = task::block(t, &entry, 1, NEVER);
        if (r < 0) return r == EINTR ? RESTART : r;
    }
}

inline i64 write_counter(Thread& t, File& f, u64 from, u64 bytes) {
    u64 value = 0;
    if (bytes != 8) return EINVAL;
    if (!mem::get(from, &value)) return EFAULT;
    if (value == ~0ull) return EINVAL;
    for (;;) {
        {
            Guard guard(f.lock);
            if (value <= COUNTER_TOP - f.position) {
                u8 one = 1;
                if (!f.position && value) (void)os::file_write(f.listing, 0, &one, 1);
                f.position += value;
                break;
            }
        }
        if (f.flags & O_NONBLOCK) return EAGAIN;
        i64 r = task::block(t, nullptr, 0, os::clock_ns() + SLICE_NS);
        if (r < 0) return r == EINTR ? RESTART : r;
    }
    ran_dry(f, READS);
    return 8;
}

inline i64 make_set(Process& p, u32 flags) {
    if (flags & ~O_CLOEXEC) return EINVAL;
    Guard one(g_making);
    u32 index = MAX_SETS;
    {
        Guard guard(g_sets_lock);
        for (u32 i = 0; i < MAX_SETS && index == MAX_SETS; ++i)
            if (!g_sets[i].used) index = i;
        if (index == MAX_SETS) return EMFILE;
        Set& s = g_sets[index];
        s.used = true;
        s.sleepers = s.serial = 0;
        for (Watch& w : s.watch) w = Watch{};
        __atomic_add_fetch(&g_sets_used, 1u, __ATOMIC_ACQ_REL);
    }
    i64 fd = new_paired(p, Kind::Epoll, O_RDWR, (flags & O_CLOEXEC) != 0, index);
    if (fd < 0) {
        Guard guard(g_sets_lock);
        if (g_sets[index].used) {
            g_sets[index].used = false;
            __atomic_sub_fetch(&g_sets_used, 1u, __ATOMIC_ACQ_REL);
        }
    }
    return fd;
}

inline i64 change_set(Process& p, i64 set_fd, u64 operation, i64 fd, u64 at) {
    constexpr u64 ADD = 1, DROP = 2, CHANGE = 3;
    EpollEvent wanted{};
    if (operation != DROP && !mem::get(at, &wanted)) return EFAULT;
    fs::Held own(p, set_fd);
    fs::Held f(p, fd);
    if (!own || !f) return EBADF;
    if (own->kind != Kind::Epoll || &*own == &*f) return EINVAL;
    if (f->kind == Kind::Epoll) return EINVAL;
    if (!is_pipe(*f) && f->kind != Kind::Event && f->kind != Kind::Console && f->kind != Kind::Terminal && f->kind != Kind::Socket) return EPERM;
    Set& s = g_sets[own->position];
    Guard guard(s.lock);
    Watch* seen = nullptr;
    Watch* free = nullptr;
    for (Watch& w : s.watch) {
        if (w.file == &*f && w.fd == fd) seen = &w;
        else if (!w.file && !free) free = &w;
    }
    if (operation == ADD) {
        if (seen) return EEXIST;
        if (!free) return ENOSPC;
        seen = free;
    } else if (!seen) {
        return ENOENT;
    }
    if (operation == DROP) *seen = Watch{};
    else if (operation == ADD || operation == CHANGE) *seen = Watch{ &*f, static_cast<i32>(fd), wanted.events, wanted.data, 0, ++s.serial, 0, true };
    else return EINVAL;
    if (s.sleepers) poke(s, *own);
    return 0;
}

struct Look {
    Source source[MAX_FDS];
    u32 index[MAX_FDS];
    u32 serial[MAX_FDS];
    u32 count;
    bool quiet;
};

inline void open_look(Set& s, Look* l) {
    l->count = 0;
    l->quiet = false;
    Guard files(fs::g_files_lock);
    for (u32 i = 0; i < MAX_FDS; ++i) {
        Watch& w = s.watch[i];
        if (!w.file || !w.armed || !w.file->refs || w.file->closing) continue;
        ++w.file->refs;
        l->index[l->count] = i;
        l->serial[l->count] = w.serial;
        l->source[l->count++] = { w.file, w.events & 0xFFFF, 0 };
    }
}

inline void close_look(Look* l) {
    for (u32 i = 0; i < l->count; ++i) fs::release(l->source[i].file);
    l->count = 0;
}

inline bool fresh(const Watch& w, const Source& s, u64 waiting) {
    if (!s.got) return false;
    if (!(w.events & EDGE)) return true;
    return (s.got & ~w.reported) != 0 || ((s.got & IN) && waiting > w.waiting);
}

inline u32 epoll_ready(Thread& t, const File& f) {
    Set& s = g_sets[f.position];
    static constinit Look look{};
    Guard one(g_glancing);
    {
        Guard guard(s.lock);
        open_look(s, &look);
    }
    i64 ready = query(t, look.source, look.count);
    u32 found = 0;
    if (ready > 0) {
        Guard guard(s.lock);
        for (u32 i = 0; i < look.count; ++i) {
            const Watch& w = s.watch[look.index[i]];
            if (w.serial == look.serial[i] && w.file == look.source[i].file && fresh(w, look.source[i], waiting_in(*w.file))) found = READS;
        }
    }
    close_look(&look);
    return found;
}

inline i64 collect(Set& s, Look& l, u64 to, u32 room) {
    u32 given = 0;
    Guard guard(s.lock);
    for (u32 i = 0; i < l.count && given < room; ++i) {
        Watch& w = s.watch[l.index[i]];
        Source& found = l.source[i];
        if (w.serial != l.serial[i] || w.file != found.file || !w.armed) continue;
        u64 waiting = waiting_in(*w.file);
        bool tell = fresh(w, found, waiting);
        w.reported = (w.events & EDGE) ? found.got : 0;
        w.waiting = waiting;
        if (!tell) continue;
        EpollEvent out{ found.got, w.data };
        if (!mem::put(to + given * sizeof(out), out)) return given ? static_cast<i64>(given) : EFAULT;
        if (w.events & ONE_SHOT) w.armed = false;
        ++given;
    }
    if (given) return given;
    for (u32 i = 0; i < l.count; ++i) {
        const Watch& w = s.watch[l.index[i]];
        if (w.serial != l.serial[i] || !(w.events & EDGE)) continue;
        l.quiet = l.quiet || (w.reported & IN);
        l.source[i].want &= ~w.reported;
        if (w.reported & (HUP | ERR)) l.source[i].want = LEAVE;
    }
    return 0;
}

inline i64 wait_set(Thread& t, i64 set_fd, u64 to, i64 room, u64 deadline) {
    if (room <= 0) return EINVAL;
    fs::Held own(*t.process, set_fd);
    if (!own) return EBADF;
    if (own->kind != Kind::Epoll) return EINVAL;
    if (!mem::writable(to, sizeof(EpollEvent))) return EFAULT;
    Set& s = g_sets[own->position];
    Look look;
    look.count = 0;
    for (;;) {
        bool late = deadline != NEVER && os::clock_ns() >= deadline;
        {
            Guard guard(s.lock);
            ++s.sleepers;
            open_look(s, &look);
        }
        i64 r = query(t, look.source, look.count);
        if (r >= 0) r = collect(s, look, to, static_cast<u32>(least(static_cast<u64>(room), MAX_FDS)));
        if (r == 0 && !late) {
            u32 kept = 0;
            for (u32 i = 0; i < look.count; ++i) {
                bool done = look.source[i].want == LEAVE;
                if (done) fs::release(look.source[i].file);
                else look.source[kept++] = look.source[i];
            }
            look.count = kept;
            r = sleep(t, look.source, look.count, own->handle, look.quiet || s.sleepers > 1, deadline);
        }
        close_look(&look);
        {
            Guard guard(s.lock);
            u8 byte;
            --s.sleepers;
            while (os::file_read(own->handle, 0, &byte, 1) == 1 && !s.sleepers) {}
        }
        if (r != 0 || late) return r;
    }
}

}

namespace lx::fs {

inline void closed(File& f) {
    using namespace events;
    if (__atomic_load_n(&g_sets_used, __ATOMIC_ACQUIRE) == 0) return;
    Guard sets(g_sets_lock);
    if (f.kind == Kind::Epoll) {
        g_sets[f.position].used = false;
        __atomic_sub_fetch(&g_sets_used, 1u, __ATOMIC_ACQ_REL);
        return;
    }
    for (Set& s : g_sets) {
        if (!s.used) continue;
        Guard guard(s.lock);
        for (Watch& w : s.watch)
            if (w.file == &f) w = Watch{};
    }
}

}
