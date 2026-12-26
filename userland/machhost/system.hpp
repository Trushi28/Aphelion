#pragma once
#include "process.hpp"
#include "time.hpp"

namespace mach {

constexpr u32 NAME_LONGEST = 51;
constexpr u32 PATH_LONGEST = 255;
constexpr u32 THREAD_NOTHING = 0;

inline i32 unsupported() { return static_cast<i32>(fail(ENOTSUP)); }
inline void* unsupported_null() {
    self()->error = ENOTSUP;
    return nullptr;
}
inline void* nobody() { return nullptr; }
inline i32 zero() { return 0; }
inline void nothing() {}

inline void* mmap(void* at, u64 bytes, i32 prot, i32 flags, i32 fd, i64 offset) {
    u64 to = static_cast<u64>(flags & 3);
    if (flags & MAP_FIXED) to |= lx::MAP_FIXED;
    if (flags & MAP_ANON) to |= lx::MAP_ANONYMOUS;
    if (flags & MAP_NORESERVE) to |= lx::MAP_NORESERVE;
    i64 r = lx::call(lx::MMAP, lx::at(at), bytes, static_cast<u32>(prot & 7), to, flags & MAP_ANON ? ~0ull : static_cast<u32>(fd), flags & MAP_ANON ? 0 : static_cast<u64>(offset));
    return reinterpret_cast<void*>(checked(r));
}
inline i32 munmap(void* at, u64 bytes) { return plain_call(lx::MUNMAP, lx::at(at), bytes); }
inline i32 mprotect(void* at, u64 bytes, i32 prot) { return static_cast<i32>(checked(lx::call(lx::MPROTECT, lx::at(at), bytes, static_cast<u32>(prot & 7)))); }
inline i32 madvise(void* at, u64 bytes, i32 advice) {
    if (advice < 0 || advice > 10) return static_cast<i32>(fail(EINVAL));
    if (advice > 4) return 0;
    return static_cast<i32>(checked(lx::call(lx::MADVISE, lx::at(at), bytes, static_cast<u32>(advice))));
}
inline i32 msync(void* at, u64 bytes, i32 flags) {
    return static_cast<i32>(checked(lx::call(26, lx::at(at), bytes, static_cast<u64>((flags & 1) | (flags & 2) | (flags & 0x10 ? 4 : 0)))));
}
inline i32 mlock(const void* at, u64 bytes) { return plain_call(149, lx::at(at), bytes); }
inline i32 munlock(const void* at, u64 bytes) { return plain_call(150, lx::at(at), bytes); }
inline i32 getpagesize() { return PAGE; }

inline i32 poll(Pollfd* list, u32 count, i32 milliseconds) { return static_cast<i32>(checked(lx::call(lx::POLL, lx::at(list), count, static_cast<u32>(milliseconds)))); }
inline i32 pselect(i32 count, void* readable, void* writable, void* odd, const Timespec* length, const u32* mask) {
    Timespec t;
    if (length) t = *length;
    u64 set = mask ? linux_set(*mask) : 0;
    u64 pack[2] = { mask ? lx::at(&set) : 0, 8 };
    return static_cast<i32>(checked(lx::call(lx::PSELECT6, static_cast<u32>(count), lx::at(readable), lx::at(writable), lx::at(odd), length ? lx::at(&t) : 0, lx::at(pack))));
}
inline i32 select(i32 count, void* readable, void* writable, void* odd, const Timeval* length) {
    Timespec t;
    if (length) {
        if (length->sec < 0 || length->usec < 0 || length->usec >= 1000000) return static_cast<i32>(fail(EINVAL));
        t = { length->sec, length->usec * 1000ll };
    }
    return pselect(count, readable, writable, odd, length ? &t : nullptr, nullptr);
}
inline i32 fd_set_fits(i32 fd, const void*, i32) { return fd >= 0 && fd < 1024; }

struct Names {
    char system[256], node[256], release[256], version[256], machine[256];
};
inline i32 uname(Names* out) {
    char raw[6][65];
    if (checked(lx::call(lx::UNAME, lx::at(raw))) < 0) return -1;
    *out = Names{};
    strcpy(out->system, "Darwin");
    strcpy(out->node, raw[1]);
    strcpy(out->release, "22.6.0");
    strcpy(out->version, "Darwin Kernel Version 22.6.0: Aphelion");
    strcpy(out->machine, "x86_64");
    return 0;
}
inline i32 gethostname(char* to, u64 room) {
    char raw[6][65];
    if (checked(lx::call(lx::UNAME, lx::at(raw))) < 0) return -1;
    return strlcpy(to, raw[1], room) < room ? 0 : static_cast<i32>(fail(ENAMETOOLONG));
}

inline i32 processors() {
    u64 mask[16] = {};
    i64 n = lx::call(lx::SCHED_GETAFFINITY, 0, sizeof(mask), lx::at(mask));
    i32 count = 0;
    for (i64 i = 0; i < n / 8; ++i) count += __builtin_popcountll(mask[i]);
    return most(count, 1);
}
inline u64 memory_bytes() {
    u64 raw[16] = {};
    if (lx::call(lx::SYSINFO, lx::at(raw)) < 0) return 0;
    u32 unit = static_cast<u32>(raw[13]);
    return raw[4] * (unit ? unit : 1);
}

struct SystemValue {
    const char* name;
    i32 first, second;
    u8 bytes;
    u64 (*number)();
    const char* text;
};
inline u64 processors_long() { return static_cast<u64>(processors()); }
inline u64 page_long() { return PAGE; }
inline u64 one_long() { return 1; }
inline u64 clock_long() { return 1000000000; }
inline u64 arguments_long() { return 1024 * 1024; }
inline u64 files_long() { return 128; }

inline const SystemValue* system_values(u32* count) {
    static const SystemValue list[] = {
        { "kern.ostype", 1, 1, 0, nullptr, "Darwin" },
        { "kern.osrelease", 1, 2, 0, nullptr, "22.6.0" },
        { "kern.osproductversion", 1, -1, 0, nullptr, "13.6" },
        { "kern.version", 1, 4, 0, nullptr, "Darwin Kernel Version 22.6.0: Aphelion" },
        { "kern.argmax", 1, 8, 4, &arguments_long, nullptr },
        { "kern.maxfilesperproc", 1, 29, 4, &files_long, nullptr },
        { "hw.machine", 6, 1, 0, nullptr, "x86_64" },
        { "hw.ncpu", 6, 3, 4, &processors_long, nullptr },
        { "hw.activecpu", 6, 25, 4, &processors_long, nullptr },
        { "hw.logicalcpu", 6, -1, 4, &processors_long, nullptr },
        { "hw.logicalcpu_max", 6, -1, 4, &processors_long, nullptr },
        { "hw.physicalcpu", 6, -1, 4, &processors_long, nullptr },
        { "hw.physicalcpu_max", 6, -1, 4, &processors_long, nullptr },
        { "hw.pagesize", 6, 7, 8, &page_long, nullptr },
        { "hw.memsize", 6, 24, 8, &memory_bytes, nullptr },
        { "hw.tbfrequency", 6, -1, 8, &clock_long, nullptr },
        { "hw.optional.x86_64", 6, -1, 4, &one_long, nullptr },
    };
    *count = sizeof(list) / sizeof(list[0]);
    return list;
}
inline i32 give_system_value(const SystemValue& v, void* to, u64* room, const void* fresh) {
    if (fresh) return static_cast<i32>(fail(EPERM));
    u64 number = v.number ? v.number() : 0;
    u64 bytes = v.number ? v.bytes : strlen(v.text) + 1;
    if (v.number && to && room && *room == 4) bytes = 4;
    if (!room) return static_cast<i32>(fail(EFAULT));
    u64 have = *room;
    *room = bytes;
    if (!to) return 0;
    memcpy(to, v.number ? static_cast<const void*>(&number) : v.text, least(have, bytes));
    if (have >= bytes) return 0;
    *room = have;
    return static_cast<i32>(fail(ENOMEM));
}
inline i32 sysctlbyname(const char* name, void* to, u64* room, const void* fresh, u64) {
    u32 n;
    const SystemValue* list = system_values(&n);
    for (u32 i = 0; i < n; ++i)
        if (strcmp(list[i].name, name) == 0) return give_system_value(list[i], to, room, fresh);
    return static_cast<i32>(fail(ENOENT));
}
inline i32 sysctl(const i32* name, u32 parts, void* to, u64* room, const void* fresh, u64) {
    u32 n;
    const SystemValue* list = system_values(&n);
    for (u32 i = 0; parts == 2 && i < n; ++i)
        if (list[i].first == name[0] && list[i].second == name[1]) return give_system_value(list[i], to, room, fresh);
    return static_cast<i32>(fail(ENOENT));
}

inline i64 sysconf(i32 name) {
    switch (name) {
        case 1: return 1024 * 1024;
        case 2: return 32;
        case 3: return 1000000;
        case 4: return 16;
        case 5: return 128;
        case 6: return 1;
        case 7: return 1;
        case 8: return 200112;
        case 15: return 2048;
        case 26: return 8;
        case 27: return 1;
        case 29: return PAGE;
        case 56: return 1024;
        case 57:
        case 58: return processors();
        case 70:
        case 71: return 4096;
        case 72: return 64;
        case 74: return 200112;
        case 85: return KEYS;
        case 93: return static_cast<i64>(LEAST_STACK);
        case 94: return 32;
        case 96: return 200112;
        case 107: return 0x7FFFFFFF;
        case 120: return 32;
        case 200: return static_cast<i64>(memory_bytes() / PAGE);
        default: return name >= 1 && name <= 200 ? -1 : fail(EINVAL);
    }
}
inline i64 path_value(i32 name) {
    switch (name) {
        case 1: return 1;
        case 4: return NAME_LONGEST;
        case 5: return PATH_LONGEST;
        case 6: return 4096;
        case 7:
        case 8: return 1;
        case 9: return 0xFF;
        default: return name > 0 && name < 32 ? -1 : fail(EINVAL);
    }
}
inline i64 pathconf(const char* path, i32 name) {
    Stat st;
    return stat(path, &st) == 0 ? path_value(name) : -1;
}
inline i64 fpathconf(i32 fd, i32 name) {
    Stat st;
    return fstat(fd, &st) == 0 ? path_value(name) : -1;
}
inline u64 confstr(i32 name, char* to, u64 room) {
    const char* text = name == 1 ? "/usr/bin:/bin:/usr/sbin:/sbin" : name == 65537 || name == 65538 ? "/tmp/" : nullptr;
    if (!text) {
        self()->error = EINVAL;
        return 0;
    }
    return strlcpy(to, text, room) + 1;
}
inline i32 getdtablesize() { return 128; }
inline i32 getloadavg(double*, i32) { return -1; }

inline i32 tcgetpgrp(i32 fd) {
    i32 group = 0;
    return checked(lx::call(lx::IOCTL, static_cast<u32>(fd), 0x540F, lx::at(&group))) < 0 ? -1 : group;
}
inline i32 tcsetpgrp(i32 fd, i32 group) { return static_cast<i32>(checked(lx::call(lx::IOCTL, static_cast<u32>(fd), 0x5410, lx::at(&group)))); }
inline i32 tcflush(i32 fd, i32 which) { return static_cast<i32>(checked(lx::call(lx::IOCTL, static_cast<u32>(fd), 0x540B, static_cast<u32>(which - 1)))); }
inline i32 tcdrain(i32 fd) { return static_cast<i32>(checked(lx::call(lx::IOCTL, static_cast<u32>(fd), 0x5409, 1))); }
inline u64 cfgetispeed(const Termios* t) { return t->ispeed; }
inline u64 cfgetospeed(const Termios* t) { return t->ospeed; }
inline i32 cfsetispeed(Termios* t, u64 speed) {
    t->ispeed = speed;
    return 0;
}
inline i32 cfsetospeed(Termios* t, u64 speed) {
    t->ospeed = speed;
    return 0;
}
inline void cfmakeraw(Termios* t) {
    t->iflag &= ~0x7EBull;
    t->oflag &= ~1ull;
    t->lflag &= ~0x5D8ull;
    t->cflag = (t->cflag & ~0x1300ull) | 0x300;
    t->cc[16] = 1;
    t->cc[17] = 0;
}
inline char* ttyname(i32 fd) {
    if (isatty(fd)) self()->error = ENOTTY;
    return nullptr;
}

inline i32 mach_port_done(u32, u32) { return 0; }
inline i32 vm_region_missing() { return 1; }
inline constinit u32 g_task_self = 0x103;
inline u32 mach_thread_self() { return self()->id; }
inline u32 mach_host_self() { return 0x203; }
inline i32 vm_allocate(u32, u64* at, u64 bytes, i32 flags) {
    i64 r = lx::call(lx::MMAP, flags & 1 ? 0 : *at, bytes, 3, lx::MAP_PRIVATE | lx::MAP_ANONYMOUS | (flags & 1 ? 0 : lx::MAP_FIXED_NOREPLACE), ~0ull, 0);
    if (r < 0) return 3;
    *at = static_cast<u64>(r);
    return 0;
}
inline i32 vm_deallocate(u32, u64 at, u64 bytes) { return lx::call(lx::MUNMAP, at, bytes) < 0 ? 1 : 0; }

constexpr u16 EV_ADD = 1, EV_DELETE = 2, EV_ENABLE = 4, EV_DISABLE = 8, EV_ONESHOT = 0x10, EV_CLEAR = 0x20, EV_RECEIPT = 0x40, EV_DISPATCH = 0x80, EV_ERROR = 0x4000, EV_EOF = 0x8000;
constexpr i16 EVFILT_READ = -1, EVFILT_WRITE = -2, EVFILT_USER = -10;
constexpr u32 NOTE_TRIGGER = 0x1000000;
constexpr u32 QUEUES = 8;

struct Watch {
    u64 ident;
    i16 filter;
    u16 flags;
    bool enabled;
    bool fired;
    u64 udata;
};
struct [[gnu::packed]] LinuxEvent {
    u32 events;
    u64 data;
};
struct Queue {
    i32 fd;
    i32 bell;
    bool used;
    Lock lock;
    Watch* watch;
    u32 count, room;
};
inline constinit Queue g_queue[QUEUES] = {};
inline constinit Lock g_queue_lock{};
constexpr u64 BELL = ~0ull;

inline void drop_queue(Queue& q) {
    lx::call(lx::CLOSE, static_cast<u32>(q.bell));
    free(q.watch);
    q = Queue{};
}
inline i32 kqueue() {
    Guard guard(g_queue_lock);
    i64 fd = checked(lx::call(291, 0x80000));
    if (fd < 0) return -1;
    Queue* free_one = nullptr;
    for (Queue& q : g_queue) {
        if (q.used && q.fd == fd) drop_queue(q);
        if (!q.used && !free_one) free_one = &q;
    }
    i64 bell = free_one ? checked(lx::call(lx::EVENTFD2, 0, 0x80800)) : fail(EMFILE);
    if (bell < 0) {
        lx::call(lx::CLOSE, static_cast<u64>(fd));
        return -1;
    }
    LinuxEvent e{ 1, BELL };
    lx::call(233, static_cast<u64>(fd), 1, static_cast<u64>(bell), lx::at(&e));
    *free_one = Queue{ static_cast<i32>(fd), static_cast<i32>(bell), true, {}, nullptr, 0, 0 };
    return static_cast<i32>(fd);
}
inline Queue* find_queue(i32 fd) {
    Guard guard(g_queue_lock);
    for (Queue& q : g_queue)
        if (q.used && q.fd == fd) return &q;
    return nullptr;
}
inline Watch* find_watch(Queue& q, u64 ident, i16 filter) {
    for (u32 i = 0; i < q.count; ++i)
        if (q.watch[i].ident == ident && q.watch[i].filter == filter) return &q.watch[i];
    return nullptr;
}
inline i64 renew_interest(Queue& q, u64 ident, bool known) {
    LinuxEvent e{ 0, ident };
    bool any = false;
    for (u32 i = 0; i < q.count; ++i) {
        const Watch& w = q.watch[i];
        if (w.ident != ident || w.filter == EVFILT_USER) continue;
        any = true;
        if (w.enabled) e.events |= w.filter == EVFILT_READ ? 0x2001u : 4u;
        if (w.flags & EV_CLEAR) e.events |= 0x80000000u;
    }
    i64 r = lx::call(233, static_cast<u32>(q.fd), any ? (known ? 3 : 1) : 2, ident, lx::at(&e));
    if (r == -17) r = lx::call(233, static_cast<u32>(q.fd), 3, ident, lx::at(&e));
    if (r == -2 && any) r = lx::call(233, static_cast<u32>(q.fd), 1, ident, lx::at(&e));
    return any ? r : 0;
}
inline void remove_watch(Queue& q, Watch* w) { *w = q.watch[--q.count]; }

inline i32 apply_change(Queue& q, const Kevent& k) {
    if (k.filter != EVFILT_READ && k.filter != EVFILT_WRITE && k.filter != EVFILT_USER) return ENOTSUP;
    Watch* w = find_watch(q, k.ident, k.filter);
    bool known = find_watch(q, k.ident, EVFILT_READ) || find_watch(q, k.ident, EVFILT_WRITE);
    if (k.flags & EV_DELETE) {
        if (!w) return ENOENT;
        remove_watch(q, w);
        if (k.filter != EVFILT_USER) renew_interest(q, k.ident, true);
        return 0;
    }
    if (!w) {
        if (!(k.flags & EV_ADD)) return ENOENT;
        if (q.count == q.room) {
            u32 room = q.room ? q.room * 2 : 16;
            Watch* grown = static_cast<Watch*>(realloc(q.watch, room * sizeof(Watch)));
            if (!grown) return ENOMEM;
            q.watch = grown;
            q.room = room;
        }
        w = &q.watch[q.count++];
        *w = Watch{ k.ident, k.filter, 0, true, false, 0 };
    }
    if (k.flags & EV_ADD) {
        w->flags = k.flags & (EV_CLEAR | EV_ONESHOT | EV_DISPATCH);
        w->udata = k.udata;
    }
    if (k.flags & EV_ENABLE) w->enabled = true;
    if (k.flags & EV_DISABLE) w->enabled = false;
    if (k.filter == EVFILT_USER) {
        if (k.fflags & NOTE_TRIGGER) {
            w->fired = true;
            u64 one = 1;
            lx::call(lx::WRITE, static_cast<u32>(q.bell), lx::at(&one), 8);
        }
        return 0;
    }
    i64 r = renew_interest(q, k.ident, known);
    if (r < 0) {
        remove_watch(q, find_watch(q, k.ident, k.filter));
        return r == -1 ? ENOTSUP : darwin_error(r);
    }
    return 0;
}

inline i32 kevent(i32 fd, const Kevent* changes, i32 change_count, Kevent* out, i32 room, const Timespec* length) {
    Queue* found = find_queue(fd);
    if (!found) return static_cast<i32>(fail(EBADF));
    Queue& q = *found;
    i32 made = 0;
    {
        Guard guard(q.lock);
        for (i32 i = 0; i < change_count; ++i) {
            i32 e = apply_change(q, changes[i]);
            if (!e && !(changes[i].flags & EV_RECEIPT)) continue;
            if (made >= room) return static_cast<i32>(fail(e));
            out[made] = changes[i];
            out[made].flags = EV_ERROR;
            out[made++].data = e;
        }
    }
    if (made || room <= 0) return made;
    u64 until = length ? clock_gettime_nsec_np(6) + static_cast<u64>(length->sec) * 1000000000u + static_cast<u64>(length->nsec) : 0;
    for (;;) {
        i32 wait_for = -1;
        if (length) {
            u64 now = clock_gettime_nsec_np(6);
            wait_for = now >= until ? 0 : static_cast<i32>(least<u64>((until - now + 999999) / 1000000, 0x7FFFFFFF));
        }
        LinuxEvent ready[32];
        i64 n = lx::call(232, static_cast<u32>(fd), lx::at(ready), 32, static_cast<u32>(wait_for));
        if (n < 0) return static_cast<i32>(checked(n));
        Guard guard(q.lock);
        auto finish = [&](Watch* w) {
            if (w->flags & EV_ONESHOT) {
                u64 ident = w->ident;
                bool file = w->filter != EVFILT_USER;
                remove_watch(q, w);
                if (file) renew_interest(q, ident, true);
            } else if (w->flags & EV_DISPATCH) {
                w->enabled = false;
                if (w->filter != EVFILT_USER) renew_interest(q, w->ident, true);
            }
        };
        for (i64 i = 0; i < n; ++i) {
            u64 ident = ready[i].data;
            u32 bits = ready[i].events;
            if (ident == BELL) {
                u64 drop;
                lx::call(lx::READ, static_cast<u32>(q.bell), lx::at(&drop), 8);
                bool left = false;
                for (u32 k = 0; k < q.count; ++k) {
                    Watch* w = &q.watch[k];
                    if (w->filter != EVFILT_USER || !w->fired || !w->enabled) continue;
                    if (made == room) {
                        left = true;
                        break;
                    }
                    out[made++] = { w->ident, w->filter, static_cast<u16>(w->flags & EV_CLEAR), 0, 0, w->udata };
                    if (w->flags & EV_CLEAR) w->fired = false;
                    else if (!(w->flags & (EV_ONESHOT | EV_DISPATCH))) left = true;
                    if (w->flags & EV_ONESHOT) --k;
                    finish(w);
                }
                if (left) {
                    u64 one = 1;
                    lx::call(lx::WRITE, static_cast<u32>(q.bell), lx::at(&one), 8);
                }
                continue;
            }
            for (i16 filter : { EVFILT_READ, EVFILT_WRITE }) {
                if (!(bits & (filter == EVFILT_READ ? 0x2019u : 0x1Cu)) || made == room) continue;
                Watch* w = find_watch(q, ident, filter);
                if (!w || !w->enabled) continue;
                i32 waiting = 0;
                if (filter == EVFILT_READ) lx::call(lx::IOCTL, ident, 0x541B, lx::at(&waiting));
                bool ended = bits & (filter == EVFILT_READ ? 0x2018u : 0x18u);
                out[made++] = { ident, filter, static_cast<u16>((w->flags & EV_CLEAR) | (ended ? EV_EOF : 0)), 0, filter == EVFILT_READ ? waiting : 1, w->udata };
                finish(w);
            }
        }
        if (made || (length && clock_gettime_nsec_np(6) >= until)) return made;
    }
}

}
