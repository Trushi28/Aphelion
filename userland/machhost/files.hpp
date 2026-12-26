#pragma once
#include "format.hpp"
#include "memory.hpp"

namespace mach {

inline i32 at_fd(i32 fd) { return fd == AT_FDCWD ? lx::AT_CWD : fd; }

inline i32 open_flags(i32 f) {
    i32 to = f & O_ACCMODE;
    if (f & O_NONBLOCK) to |= lx::O_NONBLOCK;
    if (f & O_APPEND) to |= lx::O_APPEND;
    if (f & O_SYNC) to |= lx::O_SYNC;
    if (f & O_DSYNC) to |= lx::O_DSYNC;
    if (f & O_NOFOLLOW) to |= lx::O_NOFOLLOW;
    if (f & O_CREAT) to |= lx::O_CREAT;
    if (f & O_TRUNC) to |= lx::O_TRUNC;
    if (f & O_EXCL) to |= lx::O_EXCL;
    if (f & O_NOCTTY) to |= lx::O_NOCTTY;
    if (f & O_DIRECTORY) to |= lx::O_DIRECTORY;
    if (f & O_CLOEXEC) to |= lx::O_CLOEXEC;
    if (f & O_SYMLINK) to |= lx::O_PATH | lx::O_NOFOLLOW;
    return to;
}

inline i32 darwin_flags(i64 f) {
    i32 to = static_cast<i32>(f) & O_ACCMODE;
    if (f & lx::O_NONBLOCK) to |= O_NONBLOCK;
    if (f & lx::O_APPEND) to |= O_APPEND;
    if (f & lx::O_ASYNC) to |= O_ASYNC;
    if ((f & lx::O_SYNC) == lx::O_SYNC) to |= O_SYNC;
    else if (f & lx::O_DSYNC) to |= O_DSYNC;
    return to;
}

inline constinit u64 g_quiet[16] = {};
inline bool quiet_socket(i32 fd) { return static_cast<u32>(fd) < 1024 && __atomic_load_n(&g_quiet[fd / 64], __ATOMIC_RELAXED) >> (fd % 64) & 1; }
inline void set_quiet(i32 fd, bool on) {
    if (static_cast<u32>(fd) >= 1024) return;
    const u64 bit = 1ull << (fd % 64);
    if (on) __atomic_fetch_or(&g_quiet[fd / 64], bit, __ATOMIC_RELAXED);
    else if (quiet_socket(fd)) __atomic_fetch_and(&g_quiet[fd / 64], ~bit, __ATOMIC_RELAXED);
}
inline i32 same_quiet(i32 from, i32 to) {
    if (to >= 0) set_quiet(to, quiet_socket(from));
    return to;
}

inline i32 close(i32 fd) { return static_cast<i32>(checked(lx::call(lx::CLOSE, static_cast<u32>(fd)))); }

inline i32 flock(i32 fd, i32 how) { return static_cast<i32>(checked(lx::call(lx::FLOCK, static_cast<u32>(fd), static_cast<u32>(how)))); }

inline i32 openat_with(i32 dir, const char* path, i32 flags, u32 mode) {
    i64 fd = checked(lx::call(lx::OPENAT, static_cast<u64>(at_fd(dir)), lx::at(path), static_cast<u32>(open_flags(flags)), mode));
    if (fd >= 0 && (flags & (O_SHLOCK | O_EXLOCK)) && flock(static_cast<i32>(fd), (flags & O_EXLOCK ? 2 : 1) | (flags & O_NONBLOCK ? 4 : 0)) != 0) {
        i32 e = self()->error;
        close(static_cast<i32>(fd));
        return static_cast<i32>(fail(e));
    }
    return static_cast<i32>(fd);
}

inline i32 openat(i32 dir, const char* path, i32 flags, ...) {
    VaList args;
    __builtin_va_start(args, flags);
    u32 mode = flags & O_CREAT ? __builtin_va_arg(args, u32) : 0;
    __builtin_va_end(args);
    return openat_with(dir, path, flags, mode);
}
inline i32 open(const char* path, i32 flags, ...) {
    VaList args;
    __builtin_va_start(args, flags);
    u32 mode = flags & O_CREAT ? __builtin_va_arg(args, u32) : 0;
    __builtin_va_end(args);
    return openat_with(AT_FDCWD, path, flags, mode);
}
inline i32 creat(const char* path, u32 mode) { return openat_with(AT_FDCWD, path, O_WRONLY | O_CREAT | O_TRUNC, mode); }

constexpr u64 LARGEST_IO = 0x7FFFFFFF;

inline i64 read(i32 fd, void* to, u64 n) { return n > LARGEST_IO ? fail(EINVAL) : checked(lx::call(lx::READ, static_cast<u32>(fd), lx::at(to), n)); }
inline i64 write(i32 fd, const void* from, u64 n) {
    if (n > LARGEST_IO) return fail(EINVAL);
    if (quiet_socket(fd)) {
        const i64 r = lx::call(44, static_cast<u32>(fd), lx::at(from), n, 0x4000);
        if (r != -88) return checked(r);
        set_quiet(fd, false);
    }
    return checked(lx::call(lx::WRITE, static_cast<u32>(fd), lx::at(from), n));
}
inline i64 pread(i32 fd, void* to, u64 n, i64 at) { return n > LARGEST_IO ? fail(EINVAL) : checked(lx::call(lx::PREAD, static_cast<u32>(fd), lx::at(to), n, static_cast<u64>(at))); }
inline i64 pwrite(i32 fd, const void* from, u64 n, i64 at) { return n > LARGEST_IO ? fail(EINVAL) : checked(lx::call(lx::PWRITE, static_cast<u32>(fd), lx::at(from), n, static_cast<u64>(at))); }
inline i64 readv(i32 fd, const Iovec* v, i32 n) { return checked(lx::call(lx::READV, static_cast<u32>(fd), lx::at(v), static_cast<u32>(n))); }
inline i64 writev(i32 fd, const Iovec* v, i32 n) {
    if (quiet_socket(fd)) {
        const u64 message[7] = { 0, 0, lx::at(v), static_cast<u32>(n), 0, 0, 0 };
        const i64 r = lx::call(46, static_cast<u32>(fd), lx::at(message), 0x4000);
        if (r != -88) return checked(r);
        set_quiet(fd, false);
    }
    return checked(lx::call(lx::WRITEV, static_cast<u32>(fd), lx::at(v), static_cast<u32>(n)));
}

inline i64 lseek(i32 fd, i64 offset, i32 whence) {
    if (whence < 0 || whence > 4) return fail(EINVAL);
    return checked(lx::call(lx::LSEEK, static_cast<u32>(fd), static_cast<u64>(offset), static_cast<u32>(whence == 3 ? 4 : whence == 4 ? 3 : whence)));
}

struct LinuxStat {
    u64 dev, ino, nlink;
    u32 mode, uid, gid, pad;
    u64 rdev;
    i64 size, blksize, blocks;
    Timespec atime, mtime, ctime;
    i64 unused[3];
};
static_assert(sizeof(LinuxStat) == 144);

inline void convert(const LinuxStat& from, Stat* to) {
    *to = Stat{};
    to->dev = static_cast<i32>(from.dev);
    to->mode = static_cast<u16>(from.mode);
    to->nlink = static_cast<u16>(least<u64>(from.nlink, 0x7FFF));
    to->ino = from.ino;
    to->uid = from.uid;
    to->gid = from.gid;
    to->rdev = static_cast<i32>((from.rdev >> 8 & 0xFF) << 24 | (from.rdev & 0xFF));
    to->atime = from.atime;
    to->mtime = from.mtime;
    to->ctime = from.ctime;
    to->birthtime = from.mtime;
    to->size = from.size;
    to->blocks = from.blocks;
    to->blksize = static_cast<i32>(from.blksize);
}

inline i32 stat_with(i32 dir, const char* path, Stat* out, u64 flags) {
    LinuxStat st;
    if (checked(lx::call(lx::NEWFSTATAT, static_cast<u64>(at_fd(dir)), lx::at(path), lx::at(&st), flags)) < 0) return -1;
    convert(st, out);
    return 0;
}
inline i32 stat(const char* path, Stat* out) { return stat_with(AT_FDCWD, path, out, 0); }
inline i32 lstat(const char* path, Stat* out) { return stat_with(AT_FDCWD, path, out, 0x100); }
inline i32 fstat(i32 fd, Stat* out) {
    static const char empty[] = "";
    if (fd < 0) return static_cast<i32>(fail(EBADF));
    return stat_with(fd, empty, out, 0x1000);
}
inline i32 fstatat(i32 dir, const char* path, Stat* out, i32 flags) { return stat_with(dir, path, out, flags & AT_SYMLINK_NOFOLLOW ? 0x100 : 0); }

inline i32 faccessat(i32 dir, const char* path, i32 mode, i32) { return static_cast<i32>(checked(lx::call(lx::FACCESSAT, static_cast<u64>(at_fd(dir)), lx::at(path), static_cast<u32>(mode)))); }
inline i32 access(const char* path, i32 mode) { return faccessat(AT_FDCWD, path, mode, 0); }

struct LinuxFlock {
    i16 type, whence;
    i32 pad;
    i64 start, length;
    i32 pid, pad2;
};

inline i32 path_of(i32 fd, char* to, u64 room) {
    char link[40];
    snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
    i64 n = checked(lx::call(lx::READLINKAT, static_cast<u64>(lx::AT_CWD), lx::at(link), lx::at(to), room - 1));
    if (n < 0) return -1;
    to[n] = 0;
    return 0;
}

inline i32 fcntl(i32 fd, i32 command, ...) {
    VaList args;
    __builtin_va_start(args, command);
    u64 value = __builtin_va_arg(args, u64);
    __builtin_va_end(args);
    u64 f = static_cast<u32>(fd);
    auto go = [&](u64 n, u64 v) { return static_cast<i32>(checked(lx::call(lx::FCNTL, f, n, v))); };
    switch (command) {
        case F_DUPFD: return same_quiet(fd, go(0, static_cast<u32>(value)));
        case F_DUPFD_CLOEXEC: return same_quiet(fd, go(1030, static_cast<u32>(value)));
        case F_SETNOSIGPIPE:
            if (go(1, 0) < 0) return -1;
            set_quiet(fd, value & 0xFFFFFFFF);
            return 0;
        case F_GETNOSIGPIPE: return go(1, 0) < 0 ? -1 : quiet_socket(fd);
        case F_GETFD: return go(1, 0);
        case F_SETFD: return go(2, value & 1);
        case F_GETFL: {
            i32 r = go(3, 0);
            return r < 0 ? r : darwin_flags(r);
        }
        case F_SETFL: return go(4, static_cast<u32>(open_flags(static_cast<i32>(value) & (O_NONBLOCK | O_APPEND))));
        case F_GETLK:
        case F_SETLK:
        case F_SETLKW: {
            Flock* lock = reinterpret_cast<Flock*>(value);
            if (lock->type < F_RDLCK || lock->type > F_WRLCK) return static_cast<i32>(fail(EINVAL));
            static constexpr i16 to_linux[] = { 0, 0, 2, 1 }, to_darwin[] = { F_RDLCK, F_WRLCK, F_UNLCK };
            LinuxFlock l{ to_linux[lock->type], lock->whence, 0, lock->start, lock->length, 0, 0 };
            i32 r = go(static_cast<u64>(command - F_GETLK + 5), lx::at(&l));
            if (r == 0 && command == F_GETLK) {
                lock->type = l.type >= 0 && l.type < 3 ? to_darwin[l.type] : F_UNLCK;
                if (lock->type != F_UNLCK) *lock = Flock{ l.start, l.length, l.pid, lock->type, l.whence };
            }
            return r;
        }
        case F_FULLFSYNC:
        case F_BARRIERFSYNC: return static_cast<i32>(checked(lx::call(lx::FSYNC, f)));
        case F_NOCACHE:
        case F_RDAHEAD:
        case F_RDADVISE: return go(1, 0) < 0 ? -1 : 0;
        case F_GETPATH: return path_of(fd, reinterpret_cast<char*>(value), PATH_MAX);
        default: return static_cast<i32>(fail(EINVAL));
    }
}

inline i32 dup(i32 fd) { return same_quiet(fd, static_cast<i32>(checked(lx::call(lx::DUP, static_cast<u32>(fd))))); }
inline i32 dup2(i32 fd, i32 to) { return same_quiet(fd, static_cast<i32>(checked(lx::call(lx::DUP2, static_cast<u32>(fd), static_cast<u32>(to))))); }
inline i32 pipe(i32* fd) { return static_cast<i32>(checked(lx::call(lx::PIPE2, lx::at(fd), 0))); }
inline i32 fsync(i32 fd) { return static_cast<i32>(checked(lx::call(lx::FSYNC, static_cast<u32>(fd)))); }
inline i32 fdatasync(i32 fd) { return static_cast<i32>(checked(lx::call(lx::FDATASYNC, static_cast<u32>(fd)))); }
inline void sync() { lx::call(lx::SYNC); }
inline i32 ftruncate(i32 fd, i64 size) { return static_cast<i32>(checked(lx::call(lx::FTRUNCATE, static_cast<u32>(fd), static_cast<u64>(size)))); }
inline i32 truncate(const char* path, i64 size) { return static_cast<i32>(checked(lx::call(lx::TRUNCATE, lx::at(path), static_cast<u64>(size)))); }

inline i32 mkdirat(i32 dir, const char* path, u32 mode) { return static_cast<i32>(checked(lx::call(lx::MKDIRAT, static_cast<u64>(at_fd(dir)), lx::at(path), mode))); }
inline i32 mkdir(const char* path, u32 mode) { return mkdirat(AT_FDCWD, path, mode); }

inline i32 unlinkat(i32 dir, const char* path, i32 flags) {
    i64 r = lx::call(lx::UNLINKAT, static_cast<u64>(at_fd(dir)), lx::at(path), flags & AT_REMOVEDIR ? 0x200 : 0);
    if (r == -21) r = -1;
    return static_cast<i32>(checked(r));
}
inline i32 unlink(const char* path) { return unlinkat(AT_FDCWD, path, 0); }
inline i32 rmdir(const char* path) { return unlinkat(AT_FDCWD, path, AT_REMOVEDIR); }
inline i32 remove(const char* path) {
    Stat st;
    if (lstat(path, &st) != 0) return -1;
    return (st.mode & 0170000) == 0040000 ? rmdir(path) : unlink(path);
}
inline i32 renameat(i32 from_dir, const char* from, i32 to_dir, const char* to) {
    return static_cast<i32>(checked(lx::call(lx::RENAMEAT, static_cast<u64>(at_fd(from_dir)), lx::at(from), static_cast<u64>(at_fd(to_dir)), lx::at(to))));
}
inline i32 rename(const char* from, const char* to) { return renameat(AT_FDCWD, from, AT_FDCWD, to); }
inline i32 renameatx_np(i32 from_dir, const char* from, i32 to_dir, const char* to, u32 flags) {
    if (flags & ~6u) return static_cast<i32>(fail(ENOTSUP));
    u64 kind = (flags & 4 ? 1 : 0) | (flags & 2);
    return static_cast<i32>(checked(lx::call(lx::RENAMEAT2, static_cast<u64>(at_fd(from_dir)), lx::at(from), static_cast<u64>(at_fd(to_dir)), lx::at(to), kind)));
}
inline i32 linkat(i32 a, const char* from, i32 b, const char* to, i32 flags) {
    return static_cast<i32>(checked(lx::call(lx::LINKAT, static_cast<u64>(at_fd(a)), lx::at(from), static_cast<u64>(at_fd(b)), lx::at(to), flags & AT_SYMLINK_FOLLOW ? 0x400 : 0)));
}
inline i32 link(const char* from, const char* to) { return linkat(AT_FDCWD, from, AT_FDCWD, to, 0); }
inline i32 symlinkat(const char* what, i32 dir, const char* path) { return static_cast<i32>(checked(lx::call(lx::SYMLINKAT, lx::at(what), static_cast<u64>(at_fd(dir)), lx::at(path)))); }
inline i32 symlink(const char* what, const char* path) { return symlinkat(what, AT_FDCWD, path); }
inline i64 readlinkat(i32 dir, const char* path, char* to, u64 room) { return checked(lx::call(lx::READLINKAT, static_cast<u64>(at_fd(dir)), lx::at(path), lx::at(to), room)); }
inline i64 readlink(const char* path, char* to, u64 room) { return readlinkat(AT_FDCWD, path, to, room); }

inline i32 fchmodat(i32 dir, const char* path, u16 mode, i32) { return static_cast<i32>(checked(lx::call(lx::FCHMODAT, static_cast<u64>(at_fd(dir)), lx::at(path), mode))); }
inline i32 chmod(const char* path, u16 mode) { return fchmodat(AT_FDCWD, path, mode, 0); }
inline i32 fchmod(i32 fd, u16 mode) { return static_cast<i32>(checked(lx::call(lx::FCHMOD, static_cast<u32>(fd), mode))); }
inline i32 fchownat(i32 dir, const char* path, u32 uid, u32 gid, i32 flags) {
    return static_cast<i32>(checked(lx::call(lx::FCHOWNAT, static_cast<u64>(at_fd(dir)), lx::at(path), uid, gid, flags & AT_SYMLINK_NOFOLLOW ? 0x100 : 0)));
}
inline i32 chown(const char* path, u32 uid, u32 gid) { return fchownat(AT_FDCWD, path, uid, gid, 0); }
inline i32 lchown(const char* path, u32 uid, u32 gid) { return fchownat(AT_FDCWD, path, uid, gid, AT_SYMLINK_NOFOLLOW); }
inline i32 fchown(i32 fd, u32 uid, u32 gid) { return static_cast<i32>(checked(lx::call(lx::FCHOWN, static_cast<u32>(fd), uid, gid))); }
inline u16 umask(u16 mask) { return static_cast<u16>(lx::call(lx::UMASK, mask)); }

inline i32 utimens_with(i32 dir, const char* path, const Timespec* times, i32 flags) {
    Timespec t[2];
    if (times) {
        for (u32 i = 0; i < 2; ++i) t[i] = { times[i].sec, times[i].nsec == -1 ? 0x3FFFFFFF : times[i].nsec == -2 ? 0x3FFFFFFE : times[i].nsec };
    }
    return static_cast<i32>(checked(lx::call(lx::UTIMENSAT, static_cast<u64>(at_fd(dir)), lx::at(path), times ? lx::at(t) : 0, flags & AT_SYMLINK_NOFOLLOW ? 0x100 : 0)));
}
inline i32 utimensat(i32 dir, const char* path, const Timespec* times, i32 flags) { return utimens_with(dir, path, times, flags); }
inline i32 futimens(i32 fd, const Timespec* times) { return utimens_with(fd, nullptr, times, 0); }
inline i32 utimes_with(i32 fd, const char* path, const Timeval* times, i32 flags) {
    Timespec t[2];
    if (times)
        for (u32 i = 0; i < 2; ++i) t[i] = { times[i].sec, times[i].usec * 1000ll };
    return utimens_with(fd, path, times ? t : nullptr, flags);
}
inline i32 utimes(const char* path, const Timeval* times) { return utimes_with(AT_FDCWD, path, times, 0); }
inline i32 lutimes(const char* path, const Timeval* times) { return utimes_with(AT_FDCWD, path, times, AT_SYMLINK_NOFOLLOW); }
inline i32 futimes(i32 fd, const Timeval* times) { return utimes_with(fd, nullptr, times, 0); }
inline i32 utime(const char* path, const i64* times) {
    Timespec t[2];
    if (times)
        for (u32 i = 0; i < 2; ++i) t[i] = { times[i], 0 };
    return utimens_with(AT_FDCWD, path, times ? t : nullptr, 0);
}

inline i32 chdir(const char* path) { return static_cast<i32>(checked(lx::call(lx::CHDIR, lx::at(path)))); }
inline i32 fchdir(i32 fd) { return static_cast<i32>(checked(lx::call(lx::FCHDIR, static_cast<u32>(fd)))); }
inline char* getcwd(char* to, u64 room) {
    bool made = !to;
    if (made) {
        room = most<u64>(room, PATH_MAX);
        to = static_cast<char*>(malloc(room));
        if (!to) return nullptr;
    }
    i64 n = room ? checked(lx::call(lx::GETCWD, lx::at(to), room)) : fail(EINVAL);
    if (n >= 0 && to[0] == '/') return to;
    if (n >= 0) self()->error = ENOENT;
    if (made) free(to);
    return nullptr;
}

inline i32 ioctl(i32 fd, u64 request, ...) {
    VaList args;
    __builtin_va_start(args, request);
    u64 value = __builtin_va_arg(args, u64);
    __builtin_va_end(args);
    u64 to = 0;
    switch (request) {
        case 0x40087468: to = 0x5413; break;
        case 0x4004667F: to = 0x541B; break;
        case 0x8004667E: to = 0x5421; break;
        case 0x20006601: return fcntl(fd, F_SETFD, static_cast<u64>(1));
        case 0x20006602: return fcntl(fd, F_SETFD, static_cast<u64>(0));
        default: return fcntl(fd, F_GETFD) < 0 ? -1 : static_cast<i32>(fail(ENOTTY));
    }
    return static_cast<i32>(checked(lx::call(lx::IOCTL, static_cast<u32>(fd), to, value)));
}

struct LinuxTermios {
    u32 iflag, oflag, cflag, lflag;
    u8 line, cc[19];
};

struct FlagPair {
    u32 darwin;
    u32 linux_bit;
};

constexpr FlagPair INPUT_FLAGS[] = { { 1, 1 }, { 2, 2 }, { 4, 4 }, { 8, 8 }, { 0x10, 0x10 }, { 0x20, 0x20 }, { 0x40, 0x40 }, { 0x80, 0x80 }, { 0x100, 0x100 }, { 0x200, 0x400 }, { 0x400, 0x1000 }, { 0x800, 0x800 }, { 0x2000, 0x2000 }, { 0x4000, 0x4000 } };
constexpr FlagPair OUTPUT_FLAGS[] = { { 1, 1 }, { 2, 4 }, { 0x10, 8 }, { 0x20, 0x10 }, { 0x40, 0x20 } };
constexpr FlagPair CONTROL_FLAGS[] = { { 0x100, 0x10 }, { 0x200, 0x20 }, { 0x400, 0x40 }, { 0x800, 0x80 }, { 0x1000, 0x100 }, { 0x2000, 0x200 }, { 0x4000, 0x400 }, { 0x8000, 0x800 } };
constexpr FlagPair LOCAL_FLAGS[] = { { 1, 0x800 }, { 2, 0x10 }, { 4, 0x20 }, { 8, 8 }, { 0x10, 0x40 }, { 0x20, 0x400 }, { 0x40, 0x200 }, { 0x80, 1 }, { 0x100, 2 }, { 0x400, 0x8000 }, { 0x400000, 0x100 }, { 0x80000000, 0x80 } };
constexpr u8 CONTROL_AT[20] = { 4, 11, 16, 2, 14, 3, 12, 99, 0, 1, 10, 99, 8, 9, 15, 13, 6, 5, 99, 99 };

template <u32 N>
u32 to_darwin_bits(const FlagPair (&pairs)[N], u64 v) {
    u32 out = 0;
    for (const FlagPair& p : pairs) out |= v & p.linux_bit ? p.darwin : 0;
    return out;
}
template <u32 N>
u32 to_linux_bits(const FlagPair (&pairs)[N], u64 v) {
    u32 out = 0;
    for (const FlagPair& p : pairs) out |= v & p.darwin ? p.linux_bit : 0;
    return out;
}

inline i32 tcgetattr(i32 fd, Termios* out) {
    LinuxTermios t{};
    if (checked(lx::call(lx::IOCTL, static_cast<u32>(fd), 0x5401, lx::at(&t))) < 0) return -1;
    *out = Termios{};
    out->iflag = to_darwin_bits(INPUT_FLAGS, t.iflag);
    out->oflag = to_darwin_bits(OUTPUT_FLAGS, t.oflag);
    out->cflag = to_darwin_bits(CONTROL_FLAGS, t.cflag);
    out->lflag = to_darwin_bits(LOCAL_FLAGS, t.lflag);
    for (u32 i = 0; i < 20; ++i) out->cc[i] = CONTROL_AT[i] == 99 ? 0xFF : t.cc[CONTROL_AT[i]];
    out->ispeed = out->ospeed = 38400;
    return 0;
}

inline i32 tcsetattr(i32 fd, i32 when, const Termios* in) {
    LinuxTermios t{};
    if (when < 0 || (when & 0xF) > 2) return static_cast<i32>(fail(EINVAL));
    if (checked(lx::call(lx::IOCTL, static_cast<u32>(fd), 0x5401, lx::at(&t))) < 0) return -1;
    auto merge = [](u32 was, u32 all, u32 now) { return (was & ~all) | now; };
    t.iflag = merge(t.iflag, to_linux_bits(INPUT_FLAGS, ~0ull), to_linux_bits(INPUT_FLAGS, in->iflag));
    t.oflag = merge(t.oflag, to_linux_bits(OUTPUT_FLAGS, ~0ull), to_linux_bits(OUTPUT_FLAGS, in->oflag));
    t.cflag = merge(t.cflag, to_linux_bits(CONTROL_FLAGS, ~0ull), to_linux_bits(CONTROL_FLAGS, in->cflag));
    t.lflag = merge(t.lflag, to_linux_bits(LOCAL_FLAGS, ~0ull), to_linux_bits(LOCAL_FLAGS, in->lflag));
    for (u32 i = 0; i < 20; ++i)
        if (CONTROL_AT[i] != 99) t.cc[CONTROL_AT[i]] = in->cc[i];
    return static_cast<i32>(checked(lx::call(lx::IOCTL, static_cast<u32>(fd), 0x5402 + static_cast<u32>(when & 0xF), lx::at(&t))));
}

inline i32 isatty(i32 fd) {
    Termios t;
    return tcgetattr(fd, &t) == 0;
}

struct Folder {
    i32 fd;
    u32 at;
    u32 have;
    i32 closing;
    u64 position;
    Lock lock;
    Dirent entry;
    alignas(8) u8 raw[8192];
};

struct LinuxDirent {
    u64 ino;
    i64 next;
    u16 length;
    u8 type;
    char name[1];
};

inline Folder* adopt_folder(i32 fd) {
    Folder* d = static_cast<Folder*>(malloc(sizeof(Folder)));
    if (!d) return nullptr;
    d->fd = fd;
    d->at = d->have = 0;
    d->position = 0;
    d->lock = Lock{};
    return d;
}

inline Folder* opendir(const char* path) {
    i32 fd = openat_with(AT_FDCWD, path, O_RDONLY | O_DIRECTORY | O_CLOEXEC, 0);
    if (fd < 0) return nullptr;
    Folder* d = adopt_folder(fd);
    if (!d) close(fd);
    return d;
}
inline Folder* fdopendir(i32 fd) {
    Stat st;
    if (fstat(fd, &st) != 0) return nullptr;
    if ((st.mode & 0170000) != 0040000) {
        self()->error = ENOTDIR;
        return nullptr;
    }
    return adopt_folder(fd);
}

inline i32 next_entry(Folder* d, Dirent* out) {
    Guard guard(d->lock);
    if (d->at >= d->have) {
        i64 n = lx::call(lx::GETDENTS64, static_cast<u32>(d->fd), lx::at(d->raw), sizeof(d->raw));
        if (n < 0) return darwin_error(n);
        d->at = 0;
        d->have = static_cast<u32>(n);
        if (n == 0) return -1;
    }
    const LinuxDirent* e = reinterpret_cast<const LinuxDirent*>(d->raw + d->at);
    d->at += e->length;
    d->position = static_cast<u64>(e->next);
    u64 length = strnlen(e->name, sizeof(out->name) - 1);
    out->ino = e->ino;
    out->seek = d->position;
    out->name_length = static_cast<u16>(length);
    out->length = static_cast<u16>((__builtin_offsetof(Dirent, name) + length + 8) & ~7ull);
    out->type = e->type;
    memcpy(out->name, e->name, length);
    out->name[length] = 0;
    return 0;
}
inline Dirent* readdir(Folder* d) {
    i32 e = next_entry(d, &d->entry);
    if (e > 0) self()->error = e;
    return e == 0 ? &d->entry : nullptr;
}
inline i32 readdir_r(Folder* d, Dirent* entry, Dirent** out) {
    i32 e = next_entry(d, entry);
    *out = e == 0 ? entry : nullptr;
    return e > 0 ? e : 0;
}
inline i32 closedir(Folder* d) {
    i32 fd = d->fd;
    free(d);
    return close(fd);
}
inline i32 dirfd(Folder* d) { return d->fd; }
inline i64 telldir(Folder* d) { return static_cast<i64>(d->position); }
inline void seekdir(Folder* d, i64 at) {
    Guard guard(d->lock);
    if (lx::call(lx::LSEEK, static_cast<u32>(d->fd), static_cast<u64>(at), 0) < 0) return;
    d->at = d->have = 0;
    d->position = static_cast<u64>(at);
}
inline void rewinddir(Folder* d) { seekdir(d, 0); }

using Choose = i32 (*)(const Dirent*);
using Order = i32 (*)(const void*, const void*);
inline i32 alphasort(const Dirent** a, const Dirent** b) { return strcmp((*a)->name, (*b)->name); }

inline char* realpath(const char* path, char* to) {
    if (!path) {
        self()->error = EINVAL;
        return nullptr;
    }
    if (!*path) {
        self()->error = ENOENT;
        return nullptr;
    }
    i32 fd = static_cast<i32>(checked(lx::call(lx::OPENAT, static_cast<u64>(lx::AT_CWD), lx::at(path), lx::O_PATH | lx::O_CLOEXEC)));
    if (fd < 0) return nullptr;
    char text[PATH_MAX];
    i32 r = path_of(fd, text, sizeof(text));
    i32 e = self()->error;
    close(fd);
    self()->error = e;
    if (r != 0) return nullptr;
    return to ? strcpy(to, text) : strdup(text);
}

inline i32 random_bytes(void* to, u64 n) {
    u8* at = static_cast<u8*>(to);
    while (n) {
        i64 r = lx::call(lx::GETRANDOM, lx::at(at), least<u64>(n, 256), 0);
        if (r < 0) return -1;
        at += r;
        n -= static_cast<u64>(r);
    }
    return 0;
}

inline i32 make_temporary(char* path, i32 tail, i32 flags, bool folder, bool name_only = false) {
    u64 n = strlen(path);
    char* end = path + n - (tail >= 0 && static_cast<u64>(tail) <= n ? static_cast<u64>(tail) : n);
    char* from = end;
    while (from > path && from[-1] == 'X') --from;
    if (from == end || tail < 0) return static_cast<i32>(fail(EINVAL));
    for (u32 tries = 0; tries < 100; ++tries) {
        for (char* at = from; at < end; ++at) {
            u8 r;
            do {
                if (random_bytes(&r, 1) != 0) return static_cast<i32>(fail(EIO));
            } while (r >= 248);
            *at = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"[r % 62];
        }
        i32 r;
        if (name_only) {
            Stat st;
            r = lstat(path, &st) != 0 && self()->error == ENOENT ? 0 : static_cast<i32>(fail(EEXIST));
        } else {
            r = folder ? mkdir(path, 0700) : openat_with(AT_FDCWD, path, O_RDWR | O_CREAT | O_EXCL | flags, 0600);
        }
        if (r >= 0 || self()->error != EEXIST) return r;
    }
    return -1;
}
inline i32 mkstemp(char* path) { return make_temporary(path, 0, 0, false); }
inline i32 mkstemps(char* path, i32 tail) { return make_temporary(path, tail, 0, false); }
inline i32 mkostemp(char* path, i32 flags) { return make_temporary(path, 0, flags, false); }
inline i32 mkostemps(char* path, i32 tail, i32 flags) { return make_temporary(path, tail, flags, false); }
inline char* mkdtemp(char* path) { return make_temporary(path, 0, 0, true) == 0 ? path : nullptr; }
inline char* mktemp(char* path) { return make_temporary(path, 0, 0, false, true) == 0 ? path : nullptr; }

struct LinuxSpace {
    i64 type, unit;
    u64 blocks, free_blocks, usable, files, free_files;
    i32 id[2];
    i64 name_longest, fragment, flags, spare[4];
};
static_assert(sizeof(LinuxSpace) == 120);

inline i32 describe_space(const Stat& st, i64 answer, const LinuxSpace& l, Statfs* out) {
    *out = Statfs{};
    out->bsize = PAGE;
    out->iosize = PAGE;
    out->owner = st.uid;
    out->fsid[0] = st.dev;
    strcpy(out->type_name, "aphelion");
    strcpy(out->mounted_on, "/");
    strcpy(out->mounted_from, "aphelion");
    if (answer < 0) return 0;
    out->bsize = static_cast<u32>(l.unit);
    out->iosize = static_cast<i32>(l.unit);
    out->blocks = l.blocks;
    out->bfree = l.free_blocks;
    out->bavail = l.usable;
    out->files = l.files;
    out->ffree = l.free_files;
    return 0;
}
inline i32 statfs(const char* path, Statfs* out) {
    Stat st;
    LinuxSpace l{};
    return stat(path, &st) != 0 ? -1 : describe_space(st, lx::call(137, lx::at(path), lx::at(&l)), l, out);
}
inline i32 fstatfs(i32 fd, Statfs* out) {
    Stat st;
    LinuxSpace l{};
    return fstat(fd, &st) != 0 ? -1 : describe_space(st, lx::call(138, static_cast<u32>(fd), lx::at(&l)), l, out);
}

}
