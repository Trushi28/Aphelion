#pragma once

typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned uint32_t;
typedef long long int64_t;
typedef unsigned long long uint64_t;
typedef unsigned long size_t;
typedef long ssize_t;
typedef long intptr_t;
typedef long long off_t;
typedef long time_t;
typedef __builtin_va_list va_list;
#define NULL ((void*)0)
#define va_start __builtin_va_start
#define va_end __builtin_va_end
#define INODE64(NAME) __asm("_" #NAME "$INODE64")

typedef struct FILE FILE;
extern FILE *__stdinp, *__stdoutp, *__stderrp;
#define stdin __stdinp
#define stdout __stdoutp
#define stderr __stderrp
int* __error(void);
#define errno (*__error())
enum { EPERM = 1, ENOENT = 2, EINTR = 4, EBADF = 9, EEXIST = 17, EINVAL = 22, EAGAIN = 35, ENOTEMPTY = 66, EBUSY = 16, EDEADLK = 11, ETIMEDOUT = 60, ESRCH = 3, ENOTDIR = 20, ENOSYS = 78, EAFNOSUPPORT = 47 };

int printf(const char*, ...) __attribute__((format(printf, 1, 2)));
int fprintf(FILE*, const char*, ...) __attribute__((format(printf, 2, 3)));
int snprintf(char*, size_t, const char*, ...) __attribute__((format(printf, 3, 4)));
int sscanf(const char*, const char*, ...);
int fscanf(FILE*, const char*, ...);
int puts(const char*);
FILE* fopen(const char*, const char*);
FILE* popen(const char*, const char*);
int pclose(FILE*);
int fclose(FILE*);
size_t fread(void*, size_t, size_t, FILE*);
size_t fwrite(const void*, size_t, size_t, FILE*);
char* fgets(char*, int, FILE*);
int fseek(FILE*, long, int);
long ftell(FILE*);
int fflush(FILE*);
int ungetc(int, FILE*);
int fgetc(FILE*);
FILE* tmpfile(void);
FILE* open_memstream(char**, size_t*);

void* malloc(size_t);
void* calloc(size_t, size_t);
void* realloc(void*, size_t);
void free(void*);
void exit(int) __attribute__((noreturn));
void abort(void) __attribute__((noreturn));
int atexit(void (*)(void));
char* getenv(const char*);
int setenv(const char*, const char*, int);
void qsort(void*, size_t, size_t, int (*)(const void*, const void*));
double strtod(const char*, char**);
long strtol(const char*, char**, int);
char* realpath(const char*, char*) __asm("_realpath$DARWIN_EXTSN");
char* mkdtemp(char*);
int system(const char*);

void* memcpy(void*, const void*, size_t);
void* memset(void*, int, size_t);
int memcmp(const void*, const void*, size_t);
size_t strlen(const char*);
int strcmp(const char*, const char*);
int strncmp(const char*, const char*, size_t);
char* strcpy(char*, const char*);
char* strcat(char*, const char*);
char* strchr(const char*, int);
char* strrchr(const char*, int);
char* strstr(const char*, const char*);
char* strerror(int);

struct timespec {
    time_t tv_sec;
    long tv_nsec;
};
struct timeval {
    time_t tv_sec;
    int tv_usec;
};
struct stat {
    int32_t st_dev;
    uint16_t st_mode, st_nlink;
    uint64_t st_ino;
    uint32_t st_uid, st_gid;
    int32_t st_rdev;
    struct timespec st_atimespec, st_mtimespec, st_ctimespec, st_birthtimespec;
    off_t st_size;
    int64_t st_blocks;
    int32_t st_blksize;
    uint32_t st_flags, st_gen;
    int32_t st_lspare;
    int64_t st_qspare[2];
};
struct dirent {
    uint64_t d_ino, d_seekoff;
    uint16_t d_reclen, d_namlen;
    uint8_t d_type;
    char d_name[1024];
};
typedef struct DIR DIR;

enum { O_RDONLY = 0, O_WRONLY = 1, O_RDWR = 2, O_NONBLOCK = 4, O_APPEND = 8, O_CREAT = 0x200, O_TRUNC = 0x400, O_EXCL = 0x800, O_DIRECTORY = 0x100000, O_CLOEXEC = 0x1000000 };
enum { SEEK_SET, SEEK_CUR, SEEK_END };
int open(const char*, int, ...);
int openat(int, const char*, int, ...);
int close(int);
ssize_t read(int, void*, size_t);
ssize_t write(int, const void*, size_t);
ssize_t pread(int, void*, size_t, off_t);
ssize_t pwrite(int, const void*, size_t, off_t);
off_t lseek(int, off_t, int);
int ftruncate(int, off_t);
int dup2(int, int);
int pipe(int*);
int fcntl(int, int, ...);
int stat(const char*, struct stat*) INODE64(stat);
int lstat(const char*, struct stat*) INODE64(lstat);
int fstat(int, struct stat*) INODE64(fstat);
int mkdir(const char*, uint16_t);
int rmdir(const char*);
int unlink(const char*);
int rename(const char*, const char*);
int symlink(const char*, const char*);
ssize_t readlink(const char*, char*, size_t);
int access(const char*, int);
char* getcwd(char*, size_t);
int chdir(const char*);
DIR* opendir(const char*) INODE64(opendir);
struct dirent* readdir(DIR*) INODE64(readdir);
int closedir(DIR*);
int isatty(int);

enum { PROT_READ = 1, PROT_WRITE = 2, MAP_SHARED = 1, MAP_PRIVATE = 2, MAP_ANON = 0x1000 };
void* mmap(void*, size_t, int, int, int, off_t);
int munmap(void*, size_t);
int mprotect(void*, size_t, int);

struct cleanup {
    void (*routine)(void*);
    void* argument;
    struct cleanup* next;
};
typedef struct { long sig; struct cleanup* cleanup; char opaque[8176]; }* pthread_t;
#define pthread_cleanup_push(F, A) { struct cleanup handler = { F, A, pthread_self()->cleanup }; pthread_self()->cleanup = &handler;
#define pthread_cleanup_pop(RUN) pthread_self()->cleanup = handler.next; if (RUN) handler.routine(handler.argument); }
typedef struct { long sig; char opaque[56]; } pthread_attr_t;
typedef struct { long sig; char opaque[56]; } pthread_mutex_t;
typedef struct { long sig; char opaque[8]; } pthread_mutexattr_t;
typedef struct { long sig; char opaque[40]; } pthread_cond_t;
typedef struct { long sig; char opaque[8]; } pthread_condattr_t;
typedef struct { long sig; char opaque[192]; } pthread_rwlock_t;
typedef struct { long sig; char opaque[8]; } pthread_once_t;
typedef unsigned long pthread_key_t;
#define PTHREAD_MUTEX_INITIALIZER { 0x32AAABA7, { 0 } }
#define PTHREAD_COND_INITIALIZER { 0x3CB0B1BB, { 0 } }
#define PTHREAD_RWLOCK_INITIALIZER { 0x2DA8B3B4, { 0 } }
#define PTHREAD_ONCE_INIT { 0x30B1BCBA, { 0 } }
enum { PTHREAD_MUTEX_ERRORCHECK = 1, PTHREAD_MUTEX_RECURSIVE = 2, PTHREAD_CREATE_DETACHED = 2 };
int pthread_create(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);
int pthread_join(pthread_t, void**);
int pthread_detach(pthread_t);
pthread_t pthread_self(void);
void pthread_exit(void*) __attribute__((noreturn));
int pthread_attr_init(pthread_attr_t*);
int pthread_attr_setstacksize(pthread_attr_t*, size_t);
int pthread_attr_setdetachstate(pthread_attr_t*, int);
int pthread_mutex_init(pthread_mutex_t*, const pthread_mutexattr_t*);
int pthread_mutex_destroy(pthread_mutex_t*);
int pthread_mutex_lock(pthread_mutex_t*);
int pthread_mutex_trylock(pthread_mutex_t*);
int pthread_mutex_unlock(pthread_mutex_t*);
int pthread_mutexattr_init(pthread_mutexattr_t*);
int pthread_mutexattr_settype(pthread_mutexattr_t*, int);
int pthread_cond_init(pthread_cond_t*, const pthread_condattr_t*);
int pthread_cond_wait(pthread_cond_t*, pthread_mutex_t*);
int pthread_cond_timedwait(pthread_cond_t*, pthread_mutex_t*, const struct timespec*);
int pthread_cond_signal(pthread_cond_t*);
int pthread_cond_broadcast(pthread_cond_t*);
int pthread_rwlock_rdlock(pthread_rwlock_t*);
int pthread_rwlock_wrlock(pthread_rwlock_t*);
int pthread_rwlock_unlock(pthread_rwlock_t*);
int pthread_once(pthread_once_t*, void (*)(void));
int pthread_key_create(pthread_key_t*, void (*)(void*));
int pthread_setspecific(pthread_key_t, const void*);
void* pthread_getspecific(pthread_key_t);
int pthread_kill(pthread_t, int);

enum { SIGINT = 2, SIGILL = 4, SIGABRT = 6, SIGBUS = 10, SIGSEGV = 11, SIGTERM = 15, SIGCHLD = 20, SIGUSR1 = 30, SIGUSR2 = 31 };
enum { SA_ONSTACK = 1, SA_RESTART = 2, SA_RESETHAND = 4, SA_SIGINFO = 0x40, SIG_BLOCK = 1, SIG_UNBLOCK = 2, SIG_SETMASK = 3 };
typedef uint32_t sigset_t;
typedef struct {
    int si_signo, si_errno, si_code, si_pid;
    uint32_t si_uid;
    int si_status;
    void* si_addr;
    void* si_value;
    long si_band;
    unsigned long pad[7];
} siginfo_t;
struct sigaction {
    union {
        void (*sa_handler)(int);
        void (*sa_sigaction)(int, siginfo_t*, void*);
    };
    sigset_t sa_mask;
    int sa_flags;
};
struct ucontext {
    int uc_onstack;
    sigset_t uc_sigmask;
    void* uc_stack[3];
    struct ucontext* uc_link;
    size_t uc_mcsize;
    struct {
        uint16_t trapno, cpu;
        uint32_t err;
        uint64_t faultvaddr;
        uint64_t rax, rbx, rcx, rdx, rdi, rsi, rbp, rsp, r8, r9, r10, r11, r12, r13, r14, r15, rip, rflags, cs, fs, gs;
    }* uc_mcontext;
};
int sigaction(int, const struct sigaction*, struct sigaction*);
int sigprocmask(int, const sigset_t*, sigset_t*);
int sigpending(sigset_t*);
int raise(int);
int kill(int, int);
int getpid(void);
int getppid(void);
typedef int jmp_buf[37];
typedef int sigjmp_buf[38];
int setjmp(jmp_buf) __attribute__((returns_twice));
int _setjmp(jmp_buf) __attribute__((returns_twice));
int sigsetjmp(sigjmp_buf, int) __attribute__((returns_twice));
void longjmp(jmp_buf, int) __attribute__((noreturn));
void siglongjmp(sigjmp_buf, int) __attribute__((noreturn));

typedef void* posix_spawn_file_actions_t;
typedef void* posix_spawnattr_t;
int posix_spawn(int*, const char*, const posix_spawn_file_actions_t*, const posix_spawnattr_t*, char* const*, char* const*);
int posix_spawnp(int*, const char*, const posix_spawn_file_actions_t*, const posix_spawnattr_t*, char* const*, char* const*);
int posix_spawn_file_actions_init(posix_spawn_file_actions_t*);
int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t*);
int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t*, int, int);
int posix_spawn_file_actions_addclose(posix_spawn_file_actions_t*, int);
int posix_spawn_file_actions_addopen(posix_spawn_file_actions_t*, int, const char*, int, uint16_t);
int waitpid(int, int*, int);
int fork(void);
int pthread_atfork(void (*)(void), void (*)(void), void (*)(void));
int socket(int, int, int);
int execve(const char*, char* const*, char* const*);
void _exit(int) __attribute__((noreturn));
extern char** environ;

struct tm {
    int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst;
    long tm_gmtoff;
    char* tm_zone;
};
time_t time(time_t*);
int gettimeofday(struct timeval*, void*);
int clock_gettime(int, struct timespec*);
uint64_t mach_absolute_time(void);
int mach_timebase_info(uint32_t*);
int nanosleep(const struct timespec*, struct timespec*);
int usleep(uint32_t);
struct tm* gmtime(const time_t*);
size_t strftime(char*, size_t, const char*, const struct tm*);

struct kevent {
    uint64_t ident;
    int16_t filter;
    uint16_t flags;
    uint32_t fflags;
    intptr_t data;
    void* udata;
};
enum { EVFILT_READ = -1, EVFILT_WRITE = -2, EVFILT_USER = -10, EV_ADD = 1, EV_DELETE = 2, EV_CLEAR = 0x20, EV_EOF = 0x8000, NOTE_TRIGGER = 0x1000000 };
int kqueue(void);
int kevent(int, const struct kevent*, int, struct kevent*, int, const struct timespec*);
struct pollfd {
    int fd;
    short events, revents;
};
int poll(struct pollfd*, unsigned, int);

void* dlopen(const char*, int);
void* dlsym(void*, const char*);
char* dlerror(void);
int dlclose(void*);
int _NSGetExecutablePath(char*, uint32_t*);
long sysconf(int);
int sysctlbyname(const char*, void*, size_t*, void*, size_t);
double sin(double);
double pow(double, double);
double floor(double);
