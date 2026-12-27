#pragma once
#include "calls.hpp"

namespace lx::calls {

constexpr u32 NARROW_CALLS = 512;
constexpr u16 NO_CALL = 0xFFFF;

struct Route {
    u16 from, to;
    u8 large = 0;
};

constexpr u8 B = 2, C = 4, D = 8, E = 16;

constexpr Route ROUTES[] = {
    { 1, SYS_exit }, { 2, SYS_fork }, { 3, SYS_read }, { 4, SYS_write }, { 5, SYS_open }, { 6, SYS_close }, { 8, SYS_creat }, { 9, SYS_link }, { 10, SYS_unlink },
    { 11, SYS_execve }, { 12, SYS_chdir }, { 15, SYS_chmod }, { 20, SYS_getpid }, { 23, SYS_setuid }, { 24, SYS_getuid }, { 27, SYS_alarm }, { 29, SYS_pause },
    { 30, SYS_utime }, { 33, SYS_access }, { 36, SYS_sync }, { 37, SYS_kill }, { 38, SYS_rename }, { 39, SYS_mkdir }, { 40, SYS_rmdir }, { 41, SYS_dup }, { 42, SYS_pipe },
    { 43, SYS_times }, { 45, SYS_brk }, { 46, SYS_setgid }, { 47, SYS_getgid }, { 49, SYS_geteuid }, { 50, SYS_getegid }, { 54, SYS_ioctl }, { 57, SYS_setpgid },
    { 60, SYS_umask }, { 63, SYS_dup2 }, { 64, SYS_getppid }, { 65, SYS_getpgrp }, { 66, SYS_setsid }, { 75, SYS_setrlimit }, { 77, SYS_getrusage },
    { 78, SYS_gettimeofday }, { 80, SYS_getgroups }, { 83, SYS_symlink }, { 85, SYS_readlink }, { 91, SYS_munmap }, { 94, SYS_fchmod }, { 96, SYS_getpriority }, { 104, SYS_setitimer },
    { 105, SYS_getitimer }, { 114, SYS_wait4 }, { 116, SYS_sysinfo }, { 118, SYS_fsync }, { 122, SYS_uname }, { 125, SYS_mprotect }, { 132, SYS_getpgid }, { 133, SYS_fchdir },
    { 142, SYS_select }, { 143, SYS_flock }, { 144, SYS_msync }, { 145, SYS_readv }, { 146, SYS_writev }, { 147, SYS_getsid }, { 148, SYS_fdatasync }, { 150, SYS_mlock },
    { 151, SYS_munlock }, { 152, SYS_mlockall }, { 153, SYS_munlockall }, { 155, SYS_sched_getparam }, { 157, SYS_sched_getscheduler }, { 158, SYS_sched_yield },
    { 159, SYS_sched_get_priority_max }, { 160, SYS_sched_get_priority_min }, { 162, SYS_nanosleep }, { 163, SYS_mremap }, { 168, SYS_poll }, { 172, SYS_prctl },
    { 174, SYS_rt_sigaction }, { 175, SYS_rt_sigprocmask }, { 176, SYS_rt_sigpending }, { 177, SYS_rt_sigtimedwait }, { 179, SYS_rt_sigsuspend }, { 183, SYS_getcwd },
    { 186, SYS_sigaltstack }, { 190, SYS_vfork }, { 191, SYS_getrlimit }, { 195, SYS_stat }, { 196, SYS_lstat }, { 197, SYS_fstat }, { 198, SYS_lchown }, { 199, SYS_getuid },
    { 200, SYS_getgid }, { 201, SYS_geteuid }, { 202, SYS_getegid }, { 205, SYS_getgroups }, { 207, SYS_fchown }, { 209, SYS_getresuid }, { 211, SYS_getresgid }, { 212, SYS_chown },
    { 213, SYS_setuid }, { 214, SYS_setgid }, { 218, SYS_mincore }, { 219, SYS_madvise }, { 220, SYS_getdents64 }, { 224, SYS_gettid }, { 238, SYS_tkill }, { 239, SYS_sendfile },
    { 240, SYS_futex }, { 242, SYS_sched_getaffinity }, { 252, SYS_exit_group }, { 254, SYS_epoll_create }, { 255, SYS_epoll_ctl }, { 256, SYS_epoll_wait }, { 258, SYS_set_tid_address },
    { 259, SYS_timer_create }, { 260, SYS_timer_settime }, { 261, SYS_timer_gettime }, { 262, SYS_timer_getoverrun }, { 263, SYS_timer_delete }, { 265, SYS_clock_gettime },
    { 266, SYS_clock_getres }, { 267, SYS_clock_nanosleep }, { 270, SYS_tgkill }, { 271, SYS_utimes }, { 284, SYS_waitid }, { 295, SYS_openat }, { 296, SYS_mkdirat }, { 298, SYS_fchownat },
    { 299, SYS_futimesat }, { 300, SYS_newfstatat }, { 301, SYS_unlinkat }, { 302, SYS_renameat }, { 303, SYS_linkat }, { 304, SYS_symlinkat }, { 305, SYS_readlinkat }, { 306, SYS_fchmodat },
    { 307, SYS_faccessat }, { 308, SYS_pselect6 }, { 309, SYS_ppoll }, { 319, SYS_epoll_pwait }, { 320, SYS_utimensat }, { 323, SYS_eventfd }, { 328, SYS_eventfd2 }, { 329, SYS_epoll_create1 },
    { 330, SYS_dup3 }, { 331, SYS_pipe2 }, { 337, SYS_recvmmsg }, { 340, SYS_prlimit64, C | D }, { 344, SYS_syncfs }, { 345, SYS_sendmmsg }, { 353, SYS_renameat2 }, { 355, SYS_getrandom },
    { 358, SYS_execveat }, { 359, SYS_socket }, { 360, SYS_socketpair }, { 361, SYS_bind }, { 362, SYS_connect }, { 363, SYS_listen }, { 364, SYS_accept4 }, { 365, SYS_getsockopt },
    { 366, SYS_setsockopt }, { 367, SYS_getsockname }, { 368, SYS_getpeername }, { 369, SYS_sendto }, { 370, SYS_sendmsg }, { 371, SYS_recvfrom }, { 372, SYS_recvmsg }, { 373, SYS_shutdown },
    { 377, SYS_copy_file_range }, { 383, SYS_statx }, { 403, SYS_clock_gettime, B }, { 406, SYS_clock_getres, B }, { 407, SYS_clock_nanosleep, C | D }, { 408, SYS_timer_gettime, B },
    { 409, SYS_timer_settime, C | D }, { 412, SYS_utimensat, C }, { 413, SYS_pselect6, E }, { 414, SYS_ppoll, C }, { 417, SYS_recvmmsg, E }, { 421, SYS_rt_sigtimedwait, C },
    { 422, SYS_futex, D }, { 435, SYS_clone3 }, { 436, SYS_close_range }, { 439, SYS_faccessat2 }, { 441, SYS_epoll_pwait2, D },
};

struct RouteTable {
    u16 to[NARROW_CALLS];
    u8 large[NARROW_CALLS];
};

constexpr RouteTable make_routes() {
    RouteTable t{};
    for (u16& to : t.to) to = NO_CALL;
    for (const Route& r : ROUTES) {
        t.to[r.from] = r.to;
        t.large[r.from] = r.large;
    }
    return t;
}

inline constexpr RouteTable ROUTE_TABLE = make_routes();

constexpr bool each_route_once() {
    u32 count = 0;
    for (u16 to : ROUTE_TABLE.to) count += to != NO_CALL;
    return count == sizeof(ROUTES) / sizeof(ROUTES[0]);
}
static_assert(each_route_once());

constexpr i64 sign(u64 v) { return static_cast<i32>(v); }
constexpr u64 pair_of(u64 low, u64 high) { return static_cast<u32>(low) | static_cast<u64>(static_cast<u32>(high)) << 32; }
constexpr u64 large(u64 at) { return at ? at | shape::LARGE : 0; }
constexpr u64 owner_of(u64 short_id) { return (short_id & 0xFFFF) == 0xFFFF ? ~0u : short_id & 0xFFFF; }

struct __attribute__((packed)) OldStat {
    u32 device, inode;
    u16 mode, links, uid, gid;
    u32 special, size, block_bytes, blocks;
    u32 accessed[2], modified[2], changed[2], unused[2];
};
static_assert(sizeof(OldStat) == 64);

inline i64 old_stat(const Info& info, u64 out) {
    Stat st;
    fs::fill_stat(info, &st);
    if (st.size > 0x7FFFFFFF) return EOVERFLOW;
    OldStat old{};
    old.device = shape::low(st.device);
    old.inode = shape::low(st.inode);
    old.mode = static_cast<u16>(st.mode);
    old.links = static_cast<u16>(st.links);
    old.uid = static_cast<u16>(st.uid);
    old.gid = static_cast<u16>(st.gid);
    old.special = shape::low(st.special);
    old.size = static_cast<u32>(st.size);
    old.block_bytes = static_cast<u32>(st.block_bytes);
    old.blocks = static_cast<u32>(st.blocks);
    old.accessed[0] = static_cast<u32>(st.accessed.seconds);
    old.accessed[1] = static_cast<u32>(st.accessed.nanoseconds);
    old.modified[0] = static_cast<u32>(st.modified.seconds);
    old.modified[1] = static_cast<u32>(st.modified.nanoseconds);
    old.changed[0] = static_cast<u32>(st.changed.seconds);
    old.changed[1] = static_cast<u32>(st.changed.nanoseconds);
    return mem::put(out, old) ? 0 : EFAULT;
}

inline i64 narrow_control(Thread& t, i64 fd, u64 what, u64 value) {
    constexpr u64 LARGE_LOCKS = 12, OLD_LOCKS = 5;
    if (what >= LARGE_LOCKS && what < LARGE_LOCKS + 3) return control(t, fd, what - LARGE_LOCKS + OLD_LOCKS, large(value));
    return control(t, fd, what, value);
}

inline i64 seek_large(Thread& t, i64 fd, const Args& x) {
    i64 at;
    {
        fs::Held f(*t.process, fd);
        if (!f) return EBADF;
        at = io::seek(*f, static_cast<i64>(pair_of(x.c, x.b)), x.e);
    }
    return at < 0 ? at : mem::put(x.d, at) ? 0 : EFAULT;
}

inline i64 send_file(Thread& t, const Args& x) {
    if (!x.c) return answer(t, SYS_sendfile, x);
    i32 small = 0;
    if (!mem::get(x.c, &small)) return EFAULT;
    if (small < 0) return EINVAL;
    fs::Held from(*t.process, sign(x.b)), to(*t.process, sign(x.a));
    if (!from || !to) return EBADF;
    if (&*from == &*to) return EINVAL;
    u64 source = static_cast<u64>(small), target = fs::Seat(*to).at;
    const i64 n = io::copy_between(t, *from, &source, *to, &target, x.d);
    if (n <= 0) return n;
    if (to->kind == Kind::Regular) fs::Seat(*to).at = target;
    return source > 0x7FFFFFFF ? EOVERFLOW : mem::put(x.c, static_cast<u32>(source)) ? n : EFAULT;
}

inline i64 set_local(Thread& t, u64 at) {
    LocalBlock b;
    if (!mem::get(at, &b)) return EFAULT;
    if (b.entry != ~0u && b.entry != LOCAL_ENTRY) return EINVAL;
    if (b.entry == ~0u) {
        if (t.gs) return ESRCH;
        b.entry = LOCAL_ENTRY;
        if (!mem::put(at, b.entry)) return EFAULT;
    }
    t.gs = b.base;
    return task::wear_bases(t) ? EINVAL : 0;
}

inline i64 get_local(const Thread& t, u64 at) {
    LocalBlock b;
    if (!mem::get(at, &b)) return EFAULT;
    if (b.entry != LOCAL_ENTRY) return EINVAL;
    b = t.gs ? LocalBlock{ LOCAL_ENTRY, shape::low(t.gs), 0xFFFFF, 0x51 } : LocalBlock{ LOCAL_ENTRY, 0, 0, EMPTY_BLOCK };
    return mem::put(at, b) ? 0 : EFAULT;
}

inline i64 socket_call(Thread& t, u64 which, u64 at) {
    static constexpr struct {
        u16 call;
        u8 count;
    } LIST[] = { { SYS_socket, 3 }, { SYS_bind, 3 }, { SYS_connect, 3 }, { SYS_listen, 2 }, { SYS_accept, 3 }, { SYS_getsockname, 3 }, { SYS_getpeername, 3 }, { SYS_socketpair, 4 }, { SYS_sendto, 4 }, { SYS_recvfrom, 4 },
                 { SYS_sendto, 6 }, { SYS_recvfrom, 6 }, { SYS_shutdown, 2 }, { SYS_setsockopt, 5 }, { SYS_getsockopt, 5 }, { SYS_sendmsg, 3 }, { SYS_recvmsg, 3 }, { SYS_accept4, 4 }, { SYS_recvmmsg, 5 }, { SYS_sendmmsg, 4 } };
    if (which < 1 || which > sizeof(LIST) / sizeof(LIST[0])) return EINVAL;
    const auto& one = LIST[which - 1];
    u32 word[6] = {};
    if (!mem::readable(at, one.count * sizeof(u32))) return EFAULT;
    __builtin_memcpy(word, reinterpret_cast<const void*>(at), one.count * sizeof(u32));
    return answer(t, one.call, Args{ word[0], word[1], word[2], word[3], word[4], word[5] });
}

inline i64 old_limits(Thread& t, u64 which, u64 at) {
    constexpr u32 MOST = 0x7FFFFFFF;
    const i64 e = sysinfo::limits(t, 0, which, 0, at);
    u32 pair[2];
    if (e) return e;
    if (!mem::get(at, &pair)) return EFAULT;
    for (u32& one : pair)
        if (one > MOST) one = MOST;
    return mem::put(at, pair) ? 0 : EFAULT;
}

inline i64 three_short_ids(u64 a, u64 b, u64 c) {
    const u16 id = static_cast<u16>(USER_ID);
    return mem::put(a, id) && mem::put(b, id) && mem::put(c, id) ? 0 : EFAULT;
}

template <u32 N>
bool words_at(u64 at, u32 (&out)[N]) { return mem::get(at, &out); }

inline i64 narrow_answer(Thread& t, u32 number, const Args& x) {
    const i64 fd = sign(x.a);
    switch (number) {
        case 7: return wait4(t, sign(x.a), x.b, x.c, 0);
        case 13: {
            const i32 now = static_cast<i32>(sysinfo::wall_ns() / sysinfo::SECOND);
            return x.a && !mem::put(x.a, now) ? EFAULT : now;
        }
        case 16:
        case 182: return for_path(t, AT_FDCWD, x.a, 0, owner_answer(owner_of(x.b), owner_of(x.c)));
        case 95: return for_fd(t, fd, owner_answer(owner_of(x.b), owner_of(x.c)));
        case 19: {
            fs::Held f(*t.process, fd);
            const i64 at = f ? io::seek(*f, sign(x.b), x.c) : EBADF;
            return at > 0x7FFFFFFF ? EOVERFLOW : at;
        }
        case 55:
        case 221: return narrow_control(t, fd, x.b, x.c);
        case 76: return old_limits(t, x.a, x.b);
        case 165:
        case 171: return three_short_ids(x.a, x.b, x.c);
        case 82: {
            u32 w[5];
            return words_at(x.a, w) ? answer(t, SYS_select, Args{ w[0], w[1], w[2], w[3], w[4], 0 }) : EFAULT;
        }
        case 90: {
            u32 w[6];
            return words_at(x.a, w) ? map(t, Args{ w[0], w[1], w[2], w[3], w[4], w[5] }) : EFAULT;
        }
        case 192: return map(t, Args{ x.a, x.b, x.c, x.d, x.e, x.f * PAGE });
        case 92: return truncate(t, x.a, sign(x.b));
        case 93: return answer(t, SYS_ftruncate, Args{ x.a, static_cast<u64>(sign(x.b)), 0, 0, 0, 0 });
        case 193: return truncate(t, x.a, static_cast<i64>(pair_of(x.b, x.c)));
        case 194: return answer(t, SYS_ftruncate, Args{ x.a, pair_of(x.b, x.c), 0, 0, 0, 0 });
        case 102: return socket_call(t, x.a, x.b);
        case 106:
        case 107: {
            Info info;
            const i64 e = info_at(t, AT_FDCWD, x.a, 0, &info);
            return e ? e : old_stat(info, x.b);
        }
        case 108: {
            fs::Held f(*t.process, fd);
            Info info;
            const i64 e = f ? fs::info_of(*f, &info) : EBADF;
            return e ? e : old_stat(info, x.b);
        }
        case 120: {
            CloneArgs c{};
            c.flags = x.a & ~0xFFull;
            c.exit_signal = x.a & 0xFF;
            c.stack = x.b;
            c.parent_tid = x.c;
            c.tls = x.d;
            c.child_tid = x.e;
            const i64 e = local_block(&c);
            return e ? e : fork::clone(t, c);
        }
        case 140: return seek_large(t, fd, x);
        case 180: return io::at_offset(t, fd, x.b, x.c, static_cast<i64>(pair_of(x.d, x.e)), false);
        case 181: return io::at_offset(t, fd, x.b, x.c, static_cast<i64>(pair_of(x.d, x.e)), true);
        case 333:
        case 334: return answer(t, number == 333 ? SYS_preadv : SYS_pwritev, Args{ x.a, x.b, x.c, pair_of(x.d, x.e), 0, 0 });
        case 187: return send_file(t, x);
        case 243: return set_local(t, x.a);
        case 244: return get_local(t, x.a);
        case 250:
        case 272: return for_fd(t, fd, 0);
        case 324: return for_fd(t, fd, EOPNOTSUPP);
        case 311:
            if (x.b != 12) return EINVAL;
            t.robust = x.a;
            return 0;
        case 312: return x.a ? EPERM : mem::put_word(x.b, t.robust) && mem::put_word(x.c, 12) ? 0 : EFAULT;
        default: break;
    }
    const u16 to = number < NARROW_CALLS ? ROUTE_TABLE.to[number] : NO_CALL;
    if (to == NO_CALL) return ENOSYS;
    const u8 tall = ROUTE_TABLE.large[number];
    return answer(t, to, Args{ x.a, tall & B ? large(x.b) : x.b, tall & C ? large(x.c) : x.c, tall & D ? large(x.d) : x.d, tall & E ? large(x.e) : x.e, x.f });
}

constexpr u32 OLD_SIGRETURN = 119, NEW_SIGRETURN = 173;
constexpr u64 INTERRUPT_CALL = 0x80 * 8 + 2;
constexpr u64 LOCAL_SELECTOR = LOCAL_ENTRY * 8;

inline void narrow_syscall(Thread& t) {
    trapabi::Record& r = t.record;
    const u32 number = shape::low(r.rax);
    r.rip += trapabi::SYSCALL_BYTES;
    r.kind = trapabi::KIND_SYSCALL;
    if (number == OLD_SIGRETURN || number == NEW_SIGRETURN) {
        if (!sig::come_back_narrow(t, number == NEW_SIGRETURN)) sig::force(t, SIGSEGV, SignalNote{ SI_KERNEL, 0, 0, 0 });
        sig::deliver(t, false, 0);
        return;
    }
    const i64 result = narrow_answer(t, number, Args{ shape::low(r.rbx), shape::low(r.rcx), shape::low(r.rdx), shape::low(r.rsi), shape::low(r.rdi), shape::low(r.rbp) });
    task::attend(t);
    if (t.parent_side) {
        t.parent_side = false;
        sig::deliver(t, false, 0);
        return;
    }
    r.rax = static_cast<u64>(result);
    sig::deliver(t, true, number);
}

inline u32 operand_bytes(const u8* p) {
    const u32 mode = p[0] >> 6, base = p[0] & 7;
    if (mode == 3) return 1;
    const bool scaled = base == 4;
    const u32 plain = scaled ? 2 : 1;
    if (mode == 1) return plain + 1;
    if (mode == 2) return plain + 4;
    return plain + (base == 5 || (scaled && (p[1] & 7) == 5) ? 4 : 0);
}

inline bool local_load(Thread& t) {
    trapabi::Record& r = t.record;
    if (r.vector != 13 || (r.error & ~7ull) != LOCAL_SELECTOR || !t.gs) return false;
    u8 code[8] = {};
    const u64 have = mem::reach(r.rip, sizeof(code), PROT_READ);
    __builtin_memcpy(code, reinterpret_cast<const void*>(r.rip), have);
    const u32 prefix = code[0] == 0x66;
    if (code[prefix] == 0x8E && (code[prefix + 1] >> 3 & 7) == 5) {
        r.rip += prefix + 1 + operand_bytes(code + prefix + 1);
    } else if (code[prefix] == 0x0F && code[prefix + 1] == 0xA9) {
        r.rip += prefix + 2;
        r.rsp += prefix ? 2 : 4;
    } else {
        return false;
    }
    task::wear_bases(t);
    return true;
}

inline bool wants_call(const trapabi::Record& r) {
    u8 code[2];
    return r.vector == 13 && r.error == INTERRUPT_CALL && mem::get(r.rip, &code) && code[0] == 0xCD && code[1] == 0x80;
}

inline void narrow_trap(Thread& t) {
    trapabi::Record& r = t.record;
    if (r.kind == trapabi::KIND_FAULT && wants_call(r)) {
        narrow_syscall(t);
    } else {
        if (r.kind == trapabi::KIND_TICK) task::attend(t);
        else if (r.kind != trapabi::KIND_FAULT) sig::force(t, SIGILL, SignalNote{ ILL_ILLOPN, 0, 0, r.rip });
        else if (!local_load(t)) sig::on_fault(t);
        sig::deliver(t, false, 0);
    }
    if (trapabi::narrow(r)) r.rax = shape::low(r.rax);
}

}
