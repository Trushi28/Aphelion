#pragma once
#include <cosmos/types.hpp>

namespace lx {

constexpr i64 EPERM = -1;
constexpr i64 ENOENT = -2;
constexpr i64 ESRCH = -3;
constexpr i64 EINTR = -4;
constexpr i64 EIO = -5;
constexpr i64 E2BIG = -7;
constexpr i64 ENOEXEC = -8;
constexpr i64 EBADF = -9;
constexpr i64 ECHILD = -10;
constexpr i64 EAGAIN = -11;
constexpr i64 ENOMEM = -12;
constexpr i64 EACCES = -13;
constexpr i64 EFAULT = -14;
constexpr i64 EBUSY = -16;
constexpr i64 EEXIST = -17;
constexpr i64 ENODEV = -19;
constexpr i64 ENOTDIR = -20;
constexpr i64 EISDIR = -21;
constexpr i64 EINVAL = -22;
constexpr i64 ENFILE = -23;
constexpr i64 EMFILE = -24;
constexpr i64 ENOTTY = -25;
constexpr i64 ENXIO = -6;
constexpr i64 ETXTBSY = -26;
constexpr i64 EFBIG = -27;
constexpr i64 ENOSPC = -28;
constexpr i64 ESPIPE = -29;
constexpr i64 EPIPE = -32;
constexpr i64 EDOM = -33;
constexpr i64 ERANGE = -34;
constexpr i64 ENAMETOOLONG = -36;
constexpr i64 ENOLCK = -37;
constexpr i64 ENOSYS = -38;
constexpr i64 ENOTEMPTY = -39;
constexpr i64 ELOOP = -40;
constexpr i64 EOVERFLOW = -75;
constexpr i64 ENOTSOCK = -88;
constexpr i64 EDESTADDRREQ = -89;
constexpr i64 EMSGSIZE = -90;
constexpr i64 EPROTOTYPE = -91;
constexpr i64 ENOPROTOOPT = -92;
constexpr i64 EPROTONOSUPPORT = -93;
constexpr i64 ESOCKTNOSUPPORT = -94;
constexpr i64 EOPNOTSUPP = -95;
constexpr i64 EAFNOSUPPORT = -97;
constexpr i64 EADDRINUSE = -98;
constexpr i64 EADDRNOTAVAIL = -99;
constexpr i64 ENETDOWN = -100;
constexpr i64 ENETUNREACH = -101;
constexpr i64 ECONNABORTED = -103;
constexpr i64 ECONNRESET = -104;
constexpr i64 ENOBUFS = -105;
constexpr i64 EISCONN = -106;
constexpr i64 ENOTCONN = -107;
constexpr i64 ETIMEDOUT = -110;
constexpr i64 ECONNREFUSED = -111;
constexpr i64 EHOSTUNREACH = -113;
constexpr i64 EALREADY = -114;
constexpr i64 EINPROGRESS = -115;
constexpr i64 RESTART = -512;
constexpr i64 RESTART_ALWAYS = -513;

constexpr u64 PAGE = 4096;

enum Call : u64 {
    SYS_read = 0, SYS_write = 1, SYS_open = 2, SYS_close = 3, SYS_stat = 4, SYS_fstat = 5, SYS_lstat = 6, SYS_poll = 7, SYS_lseek = 8, SYS_mmap = 9,
    SYS_mprotect = 10, SYS_munmap = 11, SYS_brk = 12, SYS_rt_sigaction = 13, SYS_rt_sigprocmask = 14, SYS_rt_sigreturn = 15, SYS_ioctl = 16,
    SYS_pread64 = 17, SYS_pwrite64 = 18, SYS_readv = 19, SYS_writev = 20, SYS_access = 21, SYS_pipe = 22, SYS_select = 23, SYS_sched_yield = 24,
    SYS_mremap = 25, SYS_msync = 26, SYS_mincore = 27, SYS_madvise = 28, SYS_dup = 32, SYS_dup2 = 33, SYS_pause = 34, SYS_nanosleep = 35, SYS_getitimer = 36, SYS_alarm = 37, SYS_setitimer = 38,
    SYS_getpid = 39, SYS_sendfile = 40, SYS_socket = 41, SYS_connect = 42, SYS_accept = 43, SYS_sendto = 44, SYS_recvfrom = 45, SYS_sendmsg = 46, SYS_recvmsg = 47,
    SYS_shutdown = 48, SYS_bind = 49, SYS_listen = 50, SYS_getsockname = 51, SYS_getpeername = 52, SYS_socketpair = 53, SYS_setsockopt = 54, SYS_getsockopt = 55,
    SYS_accept4 = 288, SYS_recvmmsg = 299, SYS_sendmmsg = 307,
    SYS_clone = 56, SYS_fork = 57, SYS_vfork = 58, SYS_execve = 59, SYS_exit = 60,
    SYS_wait4 = 61, SYS_kill = 62, SYS_uname = 63, SYS_fcntl = 72, SYS_flock = 73, SYS_fsync = 74, SYS_fdatasync = 75, SYS_truncate = 76,
    SYS_ftruncate = 77, SYS_getcwd = 79, SYS_chdir = 80, SYS_fchdir = 81, SYS_rename = 82, SYS_mkdir = 83, SYS_rmdir = 84, SYS_creat = 85,
    SYS_link = 86, SYS_unlink = 87, SYS_symlink = 88, SYS_readlink = 89, SYS_chmod = 90, SYS_fchmod = 91, SYS_chown = 92, SYS_fchown = 93, SYS_lchown = 94,
    SYS_umask = 95, SYS_gettimeofday = 96, SYS_getrlimit = 97, SYS_getrusage = 98, SYS_times = 100, SYS_sysinfo = 99, SYS_getuid = 102, SYS_getgid = 104, SYS_setuid = 105,
    SYS_setgid = 106, SYS_geteuid = 107, SYS_getegid = 108, SYS_setpgid = 109, SYS_getppid = 110, SYS_getpgrp = 111, SYS_setsid = 112,
    SYS_getgroups = 115, SYS_getresuid = 118, SYS_getresgid = 120, SYS_getpgid = 121, SYS_getsid = 124, SYS_rt_sigpending = 127,
    SYS_rt_sigtimedwait = 128, SYS_rt_sigsuspend = 130, SYS_sigaltstack = 131, SYS_getpriority = 140, SYS_sched_getparam = 143,
    SYS_sched_getscheduler = 145, SYS_sched_get_priority_max = 146, SYS_sched_get_priority_min = 147, SYS_mlock = 149, SYS_munlock = 150,
    SYS_mlockall = 151, SYS_munlockall = 152, SYS_prctl = 157, SYS_arch_prctl = 158, SYS_setrlimit = 160, SYS_sync = 162, SYS_gettid = 186,
    SYS_tkill = 200, SYS_time = 201, SYS_futex = 202, SYS_sched_setaffinity = 203, SYS_sched_getaffinity = 204, SYS_getdents64 = 217,
    SYS_set_tid_address = 218, SYS_fadvise64 = 221, SYS_timer_create = 222, SYS_timer_settime = 223, SYS_timer_gettime = 224, SYS_timer_getoverrun = 225, SYS_timer_delete = 226, SYS_clock_gettime = 228, SYS_clock_getres = 229, SYS_clock_nanosleep = 230,
    SYS_exit_group = 231, SYS_tgkill = 234, SYS_waitid = 247, SYS_openat = 257, SYS_mkdirat = 258, SYS_fchownat = 260, SYS_newfstatat = 262,
    SYS_unlinkat = 263, SYS_renameat = 264, SYS_linkat = 265, SYS_symlinkat = 266, SYS_readlinkat = 267, SYS_fchmodat = 268, SYS_faccessat = 269,
    SYS_pselect6 = 270, SYS_ppoll = 271, SYS_set_robust_list = 273, SYS_get_robust_list = 274, SYS_utimensat = 280, SYS_utime = 132, SYS_utimes = 235, SYS_futimesat = 261, SYS_fallocate = 285,
    SYS_dup3 = 292, SYS_pipe2 = 293, SYS_preadv = 295, SYS_pwritev = 296, SYS_prlimit64 = 302, SYS_syncfs = 306, SYS_renameat2 = 316,
    SYS_getrandom = 318, SYS_execveat = 322, SYS_copy_file_range = 326, SYS_statx = 332, SYS_clone3 = 435, SYS_close_range = 436,
    SYS_faccessat2 = 439, SYS_epoll_create = 213, SYS_epoll_wait = 232, SYS_epoll_ctl = 233, SYS_epoll_pwait = 281, SYS_eventfd = 284,
    SYS_eventfd2 = 290, SYS_epoll_create1 = 291, SYS_epoll_pwait2 = 441,
};

constexpr i64 AT_FDCWD = -100;
constexpr u32 AT_SYMLINK_NOFOLLOW = 0x100;
constexpr u32 AT_EACCESS = 0x200;
constexpr u32 AT_REMOVEDIR = 0x200;
constexpr u32 AT_NO_AUTOMOUNT = 0x800;
constexpr u32 AT_EMPTY_PATH = 0x1000;
constexpr u32 AT_STATX_SYNC_TYPE = 0x6000;

constexpr u32 O_ACCMODE = 3;
constexpr u32 O_WRONLY = 1;
constexpr u32 O_RDWR = 2;
constexpr u32 O_CREAT = 0x40;
constexpr u32 O_EXCL = 0x80;
constexpr u32 O_TRUNC = 0x200;
constexpr u32 O_APPEND = 0x400;
constexpr u32 O_NONBLOCK = 0x800;
constexpr u32 O_DIRECT = 0x4000;
constexpr u32 O_DIRECTORY = 0x10000;
constexpr u32 O_CLOEXEC = 0x80000;
constexpr u32 O_PATH = 0x200000;
constexpr u32 O_TMPFILE = 0x400000;

constexpr u32 S_IFIFO = 0x1000;
constexpr u32 S_IFCHR = 0x2000;
constexpr u32 S_IFDIR = 0x4000;
constexpr u32 S_IFREG = 0x8000;
constexpr u32 S_IFSOCK = 0xC000;

struct Timespec {
    i64 seconds;
    i64 nanoseconds;
};

struct MaskAt {
    u64 at;
    u64 bytes;
};

struct Moments {
    i64 accessed;
    i64 modified;
};

struct Ticks {
    u64 part[4];
};

struct Stat {
    u64 device;
    u64 inode;
    u64 links;
    u32 mode;
    u32 uid;
    u32 gid;
    u32 pad;
    u64 special;
    i64 size;
    i64 block_bytes;
    i64 blocks;
    Timespec accessed;
    Timespec modified;
    Timespec changed;
    i64 unused[3];
};
static_assert(sizeof(Stat) == 144);

struct StatxTime {
    i64 seconds;
    u32 nanoseconds;
    i32 pad;
};

struct Statx {
    u32 mask;
    u32 block_bytes;
    u64 attributes;
    u32 links;
    u32 uid;
    u32 gid;
    u16 mode;
    u16 pad;
    u64 inode;
    u64 size;
    u64 blocks;
    u64 attributes_mask;
    StatxTime accessed;
    StatxTime born;
    StatxTime changed;
    StatxTime modified;
    u32 special_major;
    u32 special_minor;
    u32 device_major;
    u32 device_minor;
    u64 rest[14];
};
static_assert(sizeof(Statx) == 256);
constexpr u32 STATX_BASIC_STATS = 0x7FF;
constexpr u32 STATX_NOT_KEPT = 0x20 | 0x80;

struct Vector {
    u64 base;
    u64 bytes;
};
struct Address {
    u16 family;
    u8 port[2];
    u8 ip[4];
    u8 rest[8];
};
static_assert(sizeof(Address) == 16);

struct Message {
    u64 name;
    u32 name_bytes;
    u32 pad;
    u64 parts;
    u64 count;
    u64 extra;
    u64 extra_bytes;
    u32 flags;
    u32 pad_after;
};
static_assert(sizeof(Message) == 56);

struct ManyMessage {
    Message message;
    u32 bytes;
    u32 pad;
};
static_assert(sizeof(ManyMessage) == 64);

constexpr u32 MAX_VECTORS = 1024;
constexpr u64 MAX_TRANSFER = 0x7FFFF000;

struct __attribute__((packed)) EpollEvent {
    u32 events;
    u64 data;
};

struct FileLock {
    i16 type;
    i16 whence;
    i64 start;
    i64 length;
    i32 pid;
};

struct Poll {
    i32 fd;
    i16 events;
    i16 returned;
};
constexpr i16 POLLIN = 1;
constexpr i16 POLLOUT = 4;
constexpr i16 POLLERR = 8;
constexpr i16 POLLHUP = 16;
constexpr i16 POLLNVAL = 32;
constexpr i16 POLLRDNORM = 64;
constexpr i16 POLLWRNORM = 256;

constexpr u32 MAP_SHARED = 1;
constexpr u32 MAP_PRIVATE = 2;
constexpr u32 MAP_SHARED_VALIDATE = 3;
constexpr u32 MAP_TYPE = 15;
constexpr u32 MAP_FIXED = 0x10;
constexpr u32 MAP_ANONYMOUS = 0x20;
constexpr u32 MAP_GROWSDOWN = 0x100;
constexpr u32 MAP_HUGETLB = 0x40000;
constexpr u32 MAP_FIXED_NOREPLACE = 0x100000;

constexpr u32 PROT_READ = 1;
constexpr u32 PROT_WRITE = 2;
constexpr u32 PROT_EXEC = 4;
constexpr u32 PROT_ALL = 7;

constexpr u64 CLONE_VM = 0x100;
constexpr u64 CLONE_FS = 0x200;
constexpr u64 CLONE_FILES = 0x400;
constexpr u64 CLONE_SIGHAND = 0x800;
constexpr u64 CLONE_VFORK = 0x4000;
constexpr u64 CLONE_THREAD = 0x10000;
constexpr u64 CLONE_SYSVSEM = 0x40000;
constexpr u64 CLONE_SETTLS = 0x80000;
constexpr u64 CLONE_PARENT_SETTID = 0x100000;
constexpr u64 CLONE_CHILD_CLEARTID = 0x200000;
constexpr u64 CLONE_DETACHED = 0x400000;
constexpr u64 CLONE_CHILD_SETTID = 0x1000000;
constexpr u64 CLONE_CLEAR_SIGHAND = 0x100000000ull;
constexpr u64 CLONE_THREAD_NEEDS = CLONE_VM | CLONE_FS | CLONE_FILES | CLONE_SIGHAND | CLONE_THREAD;
constexpr u64 CLONE_THREAD_KNOWN = CLONE_THREAD_NEEDS | CLONE_SYSVSEM | CLONE_SETTLS | CLONE_PARENT_SETTID | CLONE_CHILD_CLEARTID | CLONE_CHILD_SETTID | CLONE_DETACHED;
constexpr u64 CLONE_CHILD_KNOWN = CLONE_VM | CLONE_VFORK | CLONE_SETTLS | CLONE_PARENT_SETTID | CLONE_CHILD_CLEARTID | CLONE_CHILD_SETTID | CLONE_CLEAR_SIGHAND;

struct CloneArgs {
    u64 flags;
    u64 pidfd;
    u64 child_tid;
    u64 parent_tid;
    u64 exit_signal;
    u64 stack;
    u64 stack_bytes;
    u64 tls;
};
static_assert(sizeof(CloneArgs) == 64);

constexpr u32 FUTEX_WAIT = 0;
constexpr u32 FUTEX_WAKE = 1;
constexpr u32 FUTEX_REQUEUE = 3;
constexpr u32 FUTEX_CMP_REQUEUE = 4;
constexpr u32 FUTEX_WAIT_BITSET = 9;
constexpr u32 FUTEX_WAKE_BITSET = 10;
constexpr u32 FUTEX_PRIVATE = 128;
constexpr u32 FUTEX_REALTIME = 256;
constexpr u32 FUTEX_WAITERS = 0x80000000u;
constexpr u32 FUTEX_OWNER_DIED = 0x40000000u;
constexpr u32 FUTEX_TID_MASK = 0x3FFFFFFFu;

constexpr u32 SIGHUP = 1;
constexpr u32 SIGQUIT = 3;
constexpr u32 SIGILL = 4;
constexpr u32 SIGTRAP = 5;
constexpr u32 SIGABRT = 6;
constexpr u32 SIGBUS = 7;
constexpr u32 SIGFPE = 8;
constexpr u32 SIGKILL = 9;
constexpr u32 SIGUSR1 = 10;
constexpr u32 SIGSEGV = 11;
constexpr u32 SIGUSR2 = 12;
constexpr u32 SIGPIPE = 13;
constexpr u32 SIGINT = 2;
constexpr u32 SIGTSTP = 20;
constexpr u32 SIGALRM = 14;
constexpr u32 SIGTERM = 15;
constexpr u32 SIGCHLD = 17;
constexpr u32 SIGCONT = 18;
constexpr u32 SIGSTOP = 19;
constexpr u32 SIGTTOU = 22;
constexpr u32 SIGURG = 23;
constexpr u32 SIGWINCH = 28;
constexpr u32 SIGNALS = 64;

constexpr u64 SIG_DFL = 0;
constexpr u64 SIG_IGN = 1;
constexpr u64 SA_NOCLDSTOP = 1;
constexpr u64 SA_NOCLDWAIT = 2;
constexpr u64 SA_SIGINFO = 4;
constexpr u64 SA_RESTORER = 0x04000000;
constexpr u64 SA_ONSTACK = 0x08000000;
constexpr u64 SA_RESTART = 0x10000000;
constexpr u64 SA_NODEFER = 0x40000000;
constexpr u64 SA_RESETHAND = 0x80000000;

constexpr i32 SI_USER = 0;
constexpr i32 SI_KERNEL = 0x80;
constexpr i32 SI_TIMER = -2;
constexpr i32 SI_TKILL = -6;
constexpr i32 SEGV_MAPERR = 1;
constexpr i32 SEGV_ACCERR = 2;
constexpr i32 FPE_INTDIV = 1;
constexpr i32 FPE_FLTINV = 7;
constexpr i32 ILL_ILLOPN = 2;
constexpr i32 BUS_ADRALN = 1;
constexpr i32 TRAP_BRKPT = 1;
constexpr i32 CLD_EXITED = 1;
constexpr i32 CLD_KILLED = 2;

struct Action {
    u64 handler;
    u64 flags;
    u64 restorer;
    u64 mask;
};

struct AltStack {
    u64 base;
    i32 flags;
    i32 pad;
    u64 bytes;
};
constexpr i32 SS_ONSTACK = 1;
constexpr i32 SS_DISABLE = 2;
constexpr u64 MINSIGSTKSZ = 2048;

struct SigInfo {
    i32 signal;
    i32 error;
    i32 code;
    i32 pad;
    union {
        u64 address;
        struct {
            i32 pid;
            u32 uid;
            i32 status;
        } sender;
        struct {
            i32 id;
            i32 missed;
            u64 value;
        } timer;
        u8 rest[112];
    };
};
static_assert(sizeof(SigInfo) == 128);

struct MachineContext {
    u64 r8, r9, r10, r11, r12, r13, r14, r15, rdi, rsi, rbp, rbx, rdx, rax, rcx, rsp, rip, rflags;
    u16 cs, gs, fs, ss;
    u64 error, vector, old_mask, address, floating;
    u64 reserved[8];
};
static_assert(sizeof(MachineContext) == 256);

struct Context {
    u64 flags;
    u64 link;
    AltStack stack;
    MachineContext machine;
    u64 mask;
};

struct SignalFrame {
    u64 return_to;
    Context context;
    SigInfo info;
};

constexpr u32 WNOHANG = 1;
constexpr u32 WUNTRACED = 2;
constexpr u32 WEXITED = 4;
constexpr u32 WCONTINUED = 8;
constexpr u32 WNOWAIT = 0x1000000;
constexpr u32 WAIT4_KNOWN = WNOHANG | WUNTRACED | WCONTINUED | 0xE0000000u;

struct Limit {
    u64 soft;
    u64 hard;
};
constexpr u32 LIMITS = 16;
constexpr u32 LIMIT_STACK = 3;
constexpr u32 LIMIT_CORE = 4;
constexpr u32 LIMIT_NPROC = 6;
constexpr u32 LIMIT_NOFILE = 7;

struct DirEntry {
    u64 inode;
    i64 next;
    u16 bytes;
    u8 kind;
} __attribute__((packed));
static_assert(sizeof(DirEntry) == 19);

constexpr u64 AUX_PHDR = 3;
constexpr u64 AUX_PHENT = 4;
constexpr u64 AUX_PHNUM = 5;
constexpr u64 AUX_PAGESZ = 6;
constexpr u64 AUX_BASE = 7;
constexpr u64 AUX_FLAGS = 8;
constexpr u64 AUX_ENTRY = 9;
constexpr u64 AUX_UID = 11;
constexpr u64 AUX_EUID = 12;
constexpr u64 AUX_GID = 13;
constexpr u64 AUX_EGID = 14;
constexpr u64 AUX_PLATFORM = 15;
constexpr u64 AUX_HWCAP = 16;
constexpr u64 AUX_CLKTCK = 17;
constexpr u64 AUX_SECURE = 23;
constexpr u64 AUX_RANDOM = 25;
constexpr u64 AUX_EXECFN = 31;
constexpr u64 AUX_MINSIGSTKSZ = 51;

constexpr u32 USER_ID = 1000;

}
