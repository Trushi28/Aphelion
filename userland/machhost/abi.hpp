#pragma once
#include <cosmos/types.hpp>

namespace mach {

constexpr i32 EPERM = 1, ENOENT = 2, ESRCH = 3, EINTR = 4, EIO = 5, ENXIO = 6, E2BIG = 7, ENOEXEC = 8, EBADF = 9, ECHILD = 10, EDEADLK = 11, ENOMEM = 12, EACCES = 13,
              EFAULT = 14, EBUSY = 16, EEXIST = 17, EXDEV = 18, ENODEV = 19, ENOTDIR = 20, EISDIR = 21, EINVAL = 22, ENFILE = 23, EMFILE = 24, ENOTTY = 25,
              ETXTBSY = 26, EFBIG = 27, ENOSPC = 28, ESPIPE = 29, EROFS = 30, EMLINK = 31, EPIPE = 32, EDOM = 33, ERANGE = 34, EAGAIN = 35, EAFNOSUPPORT = 47,
              ENOTSUP = 45, ETIMEDOUT = 60, ELOOP = 62, ENAMETOOLONG = 63, ENOTEMPTY = 66, ENOLCK = 77, ENOSYS = 78, EOVERFLOW = 84, EILSEQ = 92, ENOATTR = 93;

constexpr i32 AT_FDCWD = -2;
constexpr i32 AT_EACCESS = 0x10, AT_SYMLINK_NOFOLLOW = 0x20, AT_SYMLINK_FOLLOW = 0x40, AT_REMOVEDIR = 0x80;

constexpr i32 O_RDONLY = 0, O_WRONLY = 1, O_RDWR = 2, O_ACCMODE = 3, O_NONBLOCK = 4, O_APPEND = 8, O_SHLOCK = 0x10, O_EXLOCK = 0x20, O_ASYNC = 0x40, O_SYNC = 0x80,
              O_NOFOLLOW = 0x100, O_CREAT = 0x200, O_TRUNC = 0x400, O_EXCL = 0x800, O_EVTONLY = 0x8000, O_NOCTTY = 0x20000, O_DIRECTORY = 0x100000,
              O_SYMLINK = 0x200000, O_DSYNC = 0x400000, O_CLOEXEC = 0x1000000;

constexpr i32 F_DUPFD = 0, F_GETFD = 1, F_SETFD = 2, F_GETFL = 3, F_SETFL = 4, F_GETLK = 7, F_SETLK = 8, F_SETLKW = 9, F_PREALLOCATE = 42, F_RDADVISE = 44, F_RDAHEAD = 45,
              F_NOCACHE = 48, F_GETPATH = 50, F_FULLFSYNC = 51, F_DUPFD_CLOEXEC = 67, F_SETNOSIGPIPE = 73, F_GETNOSIGPIPE = 74, F_BARRIERFSYNC = 85;
constexpr i32 FD_CLOEXEC = 1;
constexpr i16 F_RDLCK = 1, F_UNLCK = 2, F_WRLCK = 3;

constexpr i32 MAP_SHARED = 1, MAP_PRIVATE = 2, MAP_FIXED = 0x10, MAP_NORESERVE = 0x40, MAP_NOCACHE = 0x400, MAP_JIT = 0x800, MAP_ANON = 0x1000;
constexpr i32 PROT_READ = 1, PROT_WRITE = 2, PROT_EXEC = 4;

constexpr i32 SIGHUP = 1, SIGINT = 2, SIGQUIT = 3, SIGILL = 4, SIGTRAP = 5, SIGABRT = 6, SIGFPE = 8, SIGKILL = 9, SIGBUS = 10, SIGSEGV = 11, SIGSYS = 12, SIGPIPE = 13,
              SIGALRM = 14, SIGTERM = 15, SIGCHLD = 20;
constexpr i32 SIGNALS = 32;
constexpr i32 SA_ONSTACK = 1, SA_RESTART = 2, SA_RESETHAND = 4, SA_NOCLDSTOP = 8, SA_NODEFER = 0x10, SA_NOCLDWAIT = 0x20, SA_SIGINFO = 0x40;
constexpr i32 SIG_BLOCK = 1, SIG_UNBLOCK = 2, SIG_SETMASK = 3;
constexpr i32 SS_ONSTACK = 1, SS_DISABLE = 4;

constexpr u32 PATH_MAX = 1024;
constexpr u32 PAGE = 4096;

struct Timespec {
    i64 sec;
    i64 nsec;
};

struct Timeval {
    i64 sec;
    i32 usec;
    i32 pad;
};

struct Rusage {
    Timeval user, system;
    i64 rest[14];
};

struct Rlimit {
    u64 now;
    u64 most;
};

struct Stat {
    i32 dev;
    u16 mode;
    u16 nlink;
    u64 ino;
    u32 uid;
    u32 gid;
    i32 rdev;
    i32 pad;
    Timespec atime, mtime, ctime, birthtime;
    i64 size;
    i64 blocks;
    i32 blksize;
    u32 flags;
    u32 gen;
    i32 lspare;
    i64 qspare[2];
};
static_assert(sizeof(Stat) == 144 && __builtin_offsetof(Stat, size) == 96 && __builtin_offsetof(Stat, mtime) == 48);

struct Statfs {
    u32 bsize;
    i32 iosize;
    u64 blocks, bfree, bavail, files, ffree;
    i32 fsid[2];
    u32 owner, type, flags, subtype;
    char type_name[16];
    char mounted_on[1024];
    char mounted_from[1024];
    u32 reserved[8];
};
static_assert(sizeof(Statfs) == 2168);

struct Flock {
    i64 start;
    i64 length;
    i32 pid;
    i16 type;
    i16 whence;
};

struct Dirent {
    u64 ino;
    u64 seek;
    u16 length;
    u16 name_length;
    u8 type;
    char name[1024];
};
static_assert(__builtin_offsetof(Dirent, name) == 21 && sizeof(Dirent) == 1048);

struct Termios {
    u64 iflag, oflag, cflag, lflag;
    u8 cc[20];
    u32 pad;
    u64 ispeed, ospeed;
};
static_assert(sizeof(Termios) == 72);

struct SigStack {
    void* at;
    u64 bytes;
    i32 flags;
    i32 pad;
};

struct SigAction {
    u64 handler;
    u32 mask;
    i32 flags;
};

struct SigInfo {
    i32 signo;
    i32 error;
    i32 code;
    i32 pid;
    u32 uid;
    i32 status;
    u64 address;
    u64 value;
    i64 band;
    u64 pad[7];
};
static_assert(sizeof(SigInfo) == 104);

struct MachineState {
    u16 trap;
    u16 cpu;
    u32 error;
    u64 fault_address;
    u64 rax, rbx, rcx, rdx, rdi, rsi, rbp, rsp, r8, r9, r10, r11, r12, r13, r14, r15, rip, rflags, cs, fs, gs;
    u8 reserved[8];
    u8 floating[512];
    u32 reserved1;
    u32 pad;
};
static_assert(sizeof(MachineState) == 712 && __builtin_offsetof(MachineState, rip) == 16 + 16 * 8);

struct Context {
    i32 on_stack;
    u32 mask;
    SigStack stack;
    Context* link;
    u64 machine_bytes;
    MachineState* machine;
};
static_assert(sizeof(Context) == 56);

struct Kevent {
    u64 ident;
    i16 filter;
    u16 flags;
    u32 fflags;
    i64 data;
    u64 udata;
};
static_assert(sizeof(Kevent) == 32);

struct Tm {
    i32 sec, min, hour, mday, mon, year, wday, yday, isdst;
    i64 gmtoff;
    const char* zone;
};
static_assert(sizeof(Tm) == 56);

struct Iovec {
    void* base;
    u64 length;
};

struct Pollfd {
    i32 fd;
    i16 events;
    i16 revents;
};

struct Buffer {
    u8* base;
    i32 size;
};

struct File {
    u8* p;
    i32 r;
    i32 w;
    i16 flags;
    i16 fd;
    Buffer buffer;
    i32 line_size;
    void* cookie;
    i32 (*close)(void*);
    i32 (*read)(void*, char*, i32);
    i64 (*seek)(void*, i64, i32);
    i32 (*write)(void*, const char*, i32);
    Buffer back;
    struct Extra* extra;
    i32 kept_r;
    u8 small_back[3];
    u8 one[1];
    Buffer line;
    i32 block;
    i64 offset;
};
static_assert(sizeof(File) == 152 && __builtin_offsetof(File, flags) == 16 && __builtin_offsetof(File, buffer) == 24 && __builtin_offsetof(File, back) == 88 &&
              __builtin_offsetof(File, one) == 119 && __builtin_offsetof(File, offset) == 144);

struct RuneRange {
    i32 count;
    void* entries;
};

struct RuneLocale {
    char magic[8];
    char encoding[32];
    void* get;
    void* put;
    i32 invalid;
    u32 type[256];
    i32 lower[256];
    i32 upper[256];
    RuneRange types, lowers, uppers;
    void* variable;
    i32 variable_bytes;
    i32 classes;
    void* class_names;
};
static_assert(__builtin_offsetof(RuneLocale, type) == 60 && __builtin_offsetof(RuneLocale, lower) == 1084 && __builtin_offsetof(RuneLocale, upper) == 2108);

}
