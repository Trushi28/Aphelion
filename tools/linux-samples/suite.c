#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fenv.h>
#include <immintrin.h>
#include <locale.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <setjmp.h>
#include <signal.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/times.h>
#include <sys/uio.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

extern char** environ;

static int g_failures;
static int g_checks;

#define CHECK(condition)                                                                  \
    do {                                                                                  \
        ++g_checks;                                                                       \
        if (!(condition)) {                                                               \
            ++g_failures;                                                                 \
            printf("FAIL line %d: %s (errno %d)\n", __LINE__, #condition, errno);         \
        }                                                                                 \
    } while (0)
#define FAILS(call, error) CHECK((errno = 0, (long)(call)) == -1 && errno == (error))

static long long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000ll + t.tv_nsec / 1000000;
}

static void put_file(const char* name, const char* text) {
    int fd = open(name, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    CHECK(fd >= 0 && write(fd, text, strlen(text)) == (ssize_t)strlen(text));
    close(fd);
}

static int same_file(const char* name, const char* text) {
    char b[4096];
    int fd = open(name, O_RDONLY);
    ssize_t n = fd < 0 ? -1 : read(fd, b, sizeof(b) - 1);
    if (fd >= 0) close(fd);
    if (n < 0) return 0;
    b[n] = 0;
    return !strcmp(b, text);
}

static void files(void) {
    char b[256];
    struct stat st, other;
    int fd = open("f.txt", O_CREAT | O_EXCL | O_RDWR, 0644);
    CHECK(fd >= 0);
    FAILS(open("f.txt", O_CREAT | O_EXCL | O_RDWR, 0644), EEXIST);
    CHECK(write(fd, "hello world", 11) == 11 && lseek(fd, 0, SEEK_CUR) == 11);
    CHECK(pread(fd, b, 5, 6) == 5 && !memcmp(b, "world", 5) && lseek(fd, 0, SEEK_CUR) == 11);
    CHECK(pwrite(fd, "W", 1, 6) == 1 && lseek(fd, 0, SEEK_SET) == 0 && read(fd, b, 64) == 11 && !memcmp(b, "hello World", 11) && read(fd, b, 64) == 0);
    CHECK(fstat(fd, &st) == 0 && st.st_size == 11 && S_ISREG(st.st_mode) && st.st_nlink == 1 && st.st_blksize > 0);
    CHECK(stat("f.txt", &other) == 0 && other.st_size == 11 && other.st_ino == st.st_ino && other.st_dev == st.st_dev);
    int second = open("f.txt", O_RDONLY);
    CHECK(second >= 0 && read(second, b, 64) == 11 && !memcmp(b, "hello World", 11));
    CHECK(pwrite(fd, "J", 1, 0) == 1 && pread(second, b, 1, 0) == 1 && b[0] == 'J');
    int third = open("f.txt", O_WRONLY | O_APPEND);
    CHECK(third >= 0 && write(third, "!!", 2) == 2 && fstat(fd, &st) == 0 && st.st_size == 13);
    FAILS(read(third, b, 1), EBADF);
    FAILS(write(second, b, 1), EBADF);
    CHECK((fcntl(third, F_GETFL) & (O_ACCMODE | O_APPEND)) == (O_WRONLY | O_APPEND));
    CHECK(ftruncate(fd, 4) == 0 && fstat(second, &st) == 0 && st.st_size == 4);
    CHECK(lseek(fd, 10, SEEK_SET) == 10 && write(fd, "z", 1) == 1 && pread(fd, b, 64, 0) == 11 && !memcmp(b, "Jell\0\0\0\0\0\0z", 11));
    CHECK(lseek(fd, -1, SEEK_END) == 10);
    FAILS(lseek(fd, -1, SEEK_SET), EINVAL);
    FAILS(lseek(fd, 0, 99), EINVAL);
    CHECK(close(third) == 0 && close(second) == 0 && close(fd) == 0);
    FAILS(close(fd), EBADF);
    FAILS(open("missing", O_RDONLY), ENOENT);
    FAILS(open("missing/x", O_CREAT | O_RDWR, 0644), ENOENT);
    FAILS(open("f.txt/x", O_RDONLY), ENOTDIR);
    FAILS(open("f.txt/", O_RDONLY), ENOTDIR);
    FAILS(open("f.txt", O_RDONLY | O_DIRECTORY), ENOTDIR);
    FAILS(open(".", O_RDWR), EISDIR);
    FAILS(open("", O_RDONLY), ENOENT);
    FAILS(open((char*)8, O_RDONLY), EFAULT);
    fd = open("f.txt", O_RDWR | O_TRUNC);
    CHECK(fstat(fd, &st) == 0 && st.st_size == 0);
    struct iovec v[3] = { { "ab", 2 }, { "", 0 }, { "cde", 3 } };
    CHECK(writev(fd, v, 3) == 5);
    char x[2], y[8];
    struct iovec r[2] = { { x, 2 }, { y, 8 } };
    CHECK(lseek(fd, 0, SEEK_SET) == 0 && readv(fd, r, 2) == 5 && !memcmp(x, "ab", 2) && !memcmp(y, "cde", 3));
    FAILS(read(fd, (void*)16, 4) + (lseek(fd, 0, SEEK_SET), 0), EFAULT);
    FAILS(read(fd, (void*)16, 4), EFAULT);
    FAILS(write(fd, (void*)16, 4), EFAULT);
    CHECK(fsync(fd) == 0 && fdatasync(fd) == 0);
    int out = open("copy.txt", O_CREAT | O_RDWR | O_TRUNC, 0644);
    off_t from = 1;
    CHECK(sendfile(out, fd, &from, 3) == 3 && from == 4 && same_file("copy.txt", "bcd"));
    close(out);
    close(fd);
    CHECK(truncate("copy.txt", 2) == 0 && same_file("copy.txt", "bc"));
    CHECK(access("copy.txt", R_OK | W_OK) == 0);
    FAILS(access("nope", F_OK), ENOENT);
    CHECK(rename("copy.txt", "f.txt") == 0 && same_file("f.txt", "bc"));
    FAILS(rename("copy.txt", "q"), ENOENT);
    put_file("other.txt", "keep");
    FAILS(renameat2(AT_FDCWD, "f.txt", AT_FDCWD, "other.txt", RENAME_NOREPLACE), EEXIST);
    CHECK(unlink("other.txt") == 0 && unlink("f.txt") == 0);
    FAILS(unlink("f.txt"), ENOENT);
    fd = open("/dev/null", O_RDWR);
    CHECK(fd >= 0 && write(fd, "x", 1) == 1 && read(fd, b, 9) == 0 && fstat(fd, &st) == 0 && S_ISCHR(st.st_mode));
    close(fd);
    fd = open("/dev/zero", O_RDONLY);
    memset(b, 1, sizeof(b));
    CHECK(read(fd, b, 256) == 256 && b[0] == 0 && b[255] == 0);
    close(fd);
    fd = open("/dev/full", O_WRONLY);
    FAILS(write(fd, "x", 1), ENOSPC);
    close(fd);
    CHECK(!isatty(open("/dev/null", O_RDWR)));
    FILE* f = fopen("big.bin", "w+");
    for (int i = 0; i < 60000; ++i) fprintf(f, "%07d\n", i);
    CHECK(ftell(f) == 480000 && fseek(f, 8 * 54321, SEEK_SET) == 0 && fgets(b, 64, f) && atoi(b) == 54321);
    CHECK(fclose(f) == 0 && unlink("big.bin") == 0);
}

static void file_times(void) {
    struct stat st;
    struct timespec t[2] = { { 0, UTIME_OMIT }, { 1500000000, 123000000 } };
    int fd = open("t.txt", O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(write(fd, "abc", 3) == 3 && futimens(fd, t) == 0 && fstat(fd, &st) == 0 && st.st_mtim.tv_sec == 1500000000 && st.st_mtim.tv_nsec == 123000000);
    CHECK(close(fd) == 0 && stat("t.txt", &st) == 0 && st.st_mtim.tv_sec == 1500000000 && st.st_size == 3);
    t[1].tv_sec = 5;
    CHECK(utimensat(AT_FDCWD, "t.txt", t, 0) == 0 && stat("t.txt", &st) == 0 && st.st_mtim.tv_sec == 5);
    t[1].tv_nsec = UTIME_OMIT;
    CHECK(utimensat(AT_FDCWD, "t.txt", t, 0) == 0 && stat("t.txt", &st) == 0 && st.st_mtim.tv_sec == 5);
    CHECK(utimensat(AT_FDCWD, "t.txt", NULL, 0) == 0 && stat("t.txt", &st) == 0 && st.st_mtim.tv_sec > 1700000000);
    t[1].tv_nsec = 1000000000;
    FAILS(utimensat(AT_FDCWD, "t.txt", t, 0), EINVAL);
    FAILS(utimensat(AT_FDCWD, "nothing", NULL, 0), ENOENT);
    struct timeval v[2] = { { 1, 0 }, { 7, 9000 } };
    CHECK(utimes("t.txt", v) == 0 && stat("t.txt", &st) == 0 && st.st_mtim.tv_sec == 7 && st.st_mtim.tv_nsec == 9000000);
    CHECK(mkdir("td", 0755) == 0 && utimes("td", v) == 0 && stat("td", &st) == 0 && st.st_mtime == 7 && rmdir("td") == 0 && unlink("t.txt") == 0);
    char name[] = "/tmp/suiteXXXXXX";
    fd = mkstemp(name);
    CHECK(fd >= 0 && write(fd, "x", 1) == 1 && close(fd) == 0 && same_file(name, "x") && unlink(name) == 0);
    FILE* f = tmpfile();
    CHECK(f && fputs("temporary", f) >= 0 && fflush(f) == 0 && fseek(f, 0, SEEK_SET) == 0 && fgetc(f) == 't' && fclose(f) == 0);
}

static int count_entries(const char* name, int* folders);

static void open_files(void) {
    char b[64] = { 0 };
    struct stat st;
    int folders = 0;
    const int entries = count_entries(".", &folders);
    CHECK(entries >= folders && folders >= 2);
    int fd = open("gone", O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(write(fd, "abc", 3) == 3 && unlink("gone") == 0 && access("gone", F_OK) == -1 && errno == ENOENT);
    CHECK(fstat(fd, &st) == 0 && st.st_nlink == 0 && st.st_size == 3 && write(fd, "def", 3) == 3 && pread(fd, b, 64, 0) == 6 && !strcmp(b, "abcdef"));
    int other = open("gone", O_CREAT | O_EXCL | O_RDWR, 0644);
    CHECK(other >= 0 && write(other, "new", 3) == 3 && fstat(other, &st) == 0 && st.st_size == 3 && st.st_nlink == 1);
    CHECK(pread(fd, b, 64, 0) == 6 && close(fd) == 0 && close(other) == 0 && same_file("gone", "new"));
    fd = open("gone", O_RDONLY);
    int twin = open("gone", O_RDONLY);
    CHECK(unlink("gone") == 0 && close(twin) == 0 && read(fd, b, 64) == 3 && !memcmp(b, "new", 3) && close(fd) == 0);
    mkdir("od", 0755);
    fd = open("od/x", O_CREAT | O_RDWR, 0644);
    CHECK(write(fd, "1", 1) == 1 && unlink("od/x") == 0 && rmdir("od") == 0 && pread(fd, b, 1, 0) == 1 && close(fd) == 0);
    put_file("old", "old text");
    put_file("next", "next text");
    fd = open("old", O_RDONLY);
    CHECK(rename("next", "old") == 0 && read(fd, b, 64) == 8 && !memcmp(b, "old text", 8) && same_file("old", "next text") && close(fd) == 0);
    fd = open("old", O_RDWR | O_APPEND);
    CHECK(write(fd, "!", 1) == 1 && rename("old", "moved") == 0 && write(fd, "?", 1) == 1 && same_file("moved", "next text!?") && close(fd) == 0 && same_file("moved", "next text!?") && access("old", F_OK) == -1);
    struct flock lock = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
    fd = open("moved", O_RDWR);
    CHECK(fcntl(fd, F_SETLK, &lock) == 0);
    lock.l_type = F_RDLCK;
    CHECK(fcntl(fd, F_SETLKW, &lock) == 0);
    lock.l_type = F_WRLCK;
    CHECK(fcntl(fd, F_GETLK, &lock) == 0 && lock.l_type == F_UNLCK && fcntl(fd, F_SETLK, &lock) == 0);
    lock.l_type = 9;
    FAILS(fcntl(fd, F_SETLK, &lock), EINVAL);
    twin = open("moved", O_RDWR);
    CHECK(flock(fd, LOCK_SH) == 0 && flock(twin, LOCK_SH | LOCK_NB) == 0);
    FAILS(flock(twin, LOCK_EX | LOCK_NB), EWOULDBLOCK);
    CHECK(flock(fd, LOCK_UN) == 0 && flock(twin, LOCK_EX | LOCK_NB) == 0);
    FAILS(flock(fd, LOCK_SH | LOCK_NB), EWOULDBLOCK);
    CHECK(close(twin) == 0 && flock(fd, LOCK_EX) == 0 && close(fd) == 0 && unlink("moved") == 0);
    CHECK(count_entries(".", &folders) == entries);
}

static int count_entries(const char* name, int* folders) {
    DIR* d = opendir(name);
    if (!d) return -1;
    int n = 0;
    for (struct dirent* e; (e = readdir(d));) {
        ++n;
        if (e->d_type == DT_DIR) ++*folders;
    }
    closedir(d);
    return n;
}

static void directories(void) {
    char b[512];
    struct stat st;
    CHECK(mkdir("d", 0755) == 0);
    FAILS(mkdir("d", 0755), EEXIST);
    FAILS(mkdir("d/e/f", 0755), ENOENT);
    CHECK(mkdir("d/e", 0755) == 0 && stat("d", &st) == 0 && S_ISDIR(st.st_mode));
    put_file("d/one", "1");
    put_file("d/two", "22");
    int folders = 0;
    CHECK(count_entries("d", &folders) == 5 && folders == 3);
    int dir = open("d", O_RDONLY | O_DIRECTORY);
    CHECK(dir >= 0 && fstatat(dir, "two", &st, 0) == 0 && st.st_size == 2);
    int fd = openat(dir, "one", O_RDONLY);
    CHECK(fd >= 0 && read(fd, b, 8) == 1 && b[0] == '1');
    close(fd);
    FAILS(read(dir, b, 8), EISDIR);
    CHECK(mkdirat(dir, "g", 0700) == 0 && unlinkat(dir, "g", AT_REMOVEDIR) == 0);
    FAILS(rmdir("d"), ENOTEMPTY);
    FAILS(rmdir("d/one"), ENOTDIR);
    CHECK(unlink("d/e") == -1 && (errno == EISDIR || errno == EPERM));
    char before[256], after[256];
    CHECK(getcwd(before, sizeof(before)) != NULL);
    errno = 0;
    CHECK(getcwd(b, 1) == NULL && errno == ERANGE);
    CHECK(chdir("d/e") == 0 && getcwd(after, sizeof(after)) && strlen(after) >= 4 && !strcmp(after + strlen(after) - 4, "/d/e"));
    CHECK(access("../one", F_OK) == 0 && access("./.././two", F_OK) == 0 && chdir("..") == 0 && access("two", F_OK) == 0);
    CHECK(fchdir(dir) == 0 && access("one", F_OK) == 0 && chdir(before) == 0);
    FAILS(chdir("nowhere"), ENOENT);
    FAILS(access("d/one/../two", F_OK), ENOTDIR);
    CHECK(rename("d", "m") == 0 && access("m/one", F_OK) == 0 && fstatat(dir, "two", &st, 0) == 0);
    FAILS(rename("m", "m/e/x"), EINVAL);
    close(dir);
    DIR* d = opendir("m");
    CHECK(d != NULL);
    long at = telldir(d);
    struct dirent* e = readdir(d);
    char first[256];
    strcpy(first, e->d_name);
    readdir(d);
    rewinddir(d);
    e = readdir(d);
    CHECK(e && !strcmp(first, e->d_name) && at == 0);
    closedir(d);
    CHECK(unlink("m/one") == 0 && unlink("m/two") == 0 && rmdir("m/e") == 0 && rmdir("m") == 0);
    CHECK(readlink("/proc/self/exe", b, sizeof(b)) > 0 && b[0] == '/');
}

static void descriptors(void) {
    char b[64];
    int p[2];
    CHECK(pipe(p) == 0 && p[0] != p[1]);
    int waiting = -1;
    CHECK(ioctl(p[0], FIONREAD, &waiting) == 0 && waiting == 0);
    CHECK(write(p[1], "abc", 3) == 3 && ioctl(p[0], FIONREAD, &waiting) == 0 && waiting == 3 && read(p[0], b, 64) == 3 && !memcmp(b, "abc", 3));
    int copy = dup(p[1]);
    CHECK(copy >= 0 && close(p[1]) == 0 && write(copy, "x", 1) == 1 && read(p[0], b, 64) == 1);
    CHECK(dup2(copy, 40) == 40 && fcntl(40, F_GETFD) == 0 && close(copy) == 0);
    CHECK(fcntl(40, F_SETFD, FD_CLOEXEC) == 0 && fcntl(40, F_GETFD) == FD_CLOEXEC);
    int high = fcntl(40, F_DUPFD_CLOEXEC, 50);
    CHECK(high == 50 && fcntl(high, F_GETFD) == FD_CLOEXEC && close(high) == 0);
    FAILS(lseek(p[0], 0, SEEK_SET), ESPIPE);
    CHECK(close(40) == 0 && read(p[0], b, 64) == 0 && close(p[0]) == 0);
    FAILS(dup2(p[0], 41), EBADF);
    CHECK(pipe2(p, O_NONBLOCK | O_CLOEXEC) == 0 && fcntl(p[0], F_GETFL) == O_NONBLOCK && fcntl(p[1], F_GETFD) == FD_CLOEXEC);
    FAILS(read(p[0], b, 8), EAGAIN);
    size_t total = 0;
    static char block[4096];
    for (ssize_t n; (n = write(p[1], block, sizeof(block))) > 0;) total += (size_t)n;
    CHECK(errno == EAGAIN && total == 65536);
    struct pollfd f[2] = { { p[0], POLLIN, 0 }, { p[1], POLLOUT, 0 } };
    CHECK(poll(f, 2, 0) == 1 && f[0].revents == POLLIN && f[1].revents == 0);
    while (read(p[0], block, sizeof(block)) > 0) {}
    CHECK(poll(f, 2, 1000) == 1 && f[0].revents == 0 && f[1].revents == POLLOUT);
    long long start = now_ms();
    CHECK(poll(f, 1, 60) == 0 && now_ms() - start >= 60);
    close(p[1]);
    CHECK(poll(f, 1, 1000) == 1 && f[0].revents == POLLHUP);
    fd_set set;
    FD_ZERO(&set);
    FD_SET(p[0], &set);
    CHECK(select(p[0] + 1, &set, NULL, NULL, NULL) == 1 && FD_ISSET(p[0], &set));
    close(p[0]);
    f[0].fd = p[0];
    CHECK(poll(f, 1, 0) == 1 && f[0].revents == POLLNVAL);
    struct timeval tv = { 0, 20000 };
    start = now_ms();
    CHECK(select(0, NULL, NULL, NULL, &tv) == 0 && now_ms() - start >= 19);
    int made[140], n = 0;
    while (n < 140 && (made[n] = open("/dev/null", O_RDONLY)) >= 0) ++n;
    CHECK(n > 60);
    while (n) close(made[--n]);
}

static int g_set;
static int g_pipe[2];
static void* adds_later(void* p) {
    struct epoll_event e = { .events = EPOLLIN, .data.u64 = 77 };
    usleep(30000);
    write(g_pipe[1], "x", 1);
    epoll_ctl(g_set, EPOLL_CTL_ADD, g_pipe[0], &e);
    return p;
}
static void* counts_later(void* p) {
    unsigned long long v = 5;
    usleep(20000);
    write(*(int*)p, &v, 8);
    return NULL;
}

static void events(void) {
    unsigned long long v = 0;
    char b[64];
    struct epoll_event e = { 0 }, got[8];
    int c = eventfd(3, EFD_NONBLOCK | EFD_CLOEXEC);
    CHECK(c >= 0 && read(c, &v, 8) == 8 && v == 3);
    FAILS(read(c, &v, 8), EAGAIN);
    v = 4;
    CHECK(write(c, &v, 8) == 8 && write(c, &v, 8) == 8 && read(c, &v, 8) == 8 && v == 8);
    FAILS(read(c, &v, 4), EINVAL);
    v = ~0ull;
    FAILS(write(c, &v, 8), EINVAL);
    int s = eventfd(2, EFD_SEMAPHORE | EFD_NONBLOCK);
    CHECK(read(s, &v, 8) == 8 && v == 1 && read(s, &v, 8) == 8 && v == 1);
    FAILS(read(s, &v, 8), EAGAIN);
    close(s);
    struct pollfd f = { c, POLLIN | POLLOUT, 0 };
    CHECK(poll(&f, 1, 0) == 1 && f.revents == POLLOUT);

    int set = epoll_create1(EPOLL_CLOEXEC), p[2];
    CHECK(set >= 0 && pipe2(p, O_NONBLOCK) == 0);
    e.events = EPOLLIN;
    e.data.u64 = 1;
    CHECK(epoll_ctl(set, EPOLL_CTL_ADD, p[0], &e) == 0);
    FAILS(epoll_ctl(set, EPOLL_CTL_ADD, p[0], &e), EEXIST);
    FAILS(epoll_ctl(set, EPOLL_CTL_MOD, p[1], &e), ENOENT);
    FAILS(epoll_ctl(set, EPOLL_CTL_DEL, p[1], NULL), ENOENT);
    FAILS(epoll_ctl(set, EPOLL_CTL_ADD, 99, &e), EBADF);
    FAILS(epoll_ctl(set, EPOLL_CTL_ADD, set, &e), EINVAL);
    FAILS(epoll_wait(p[0], got, 8, 0), EINVAL);
    FAILS(epoll_wait(set, got, 0, 0), EINVAL);
    int file = open("/proc/self/exe", O_RDONLY);
    FAILS(epoll_ctl(set, EPOLL_CTL_ADD, file, &e), EPERM);
    close(file);
    long long start = now_ms();
    CHECK(epoll_wait(set, got, 8, 0) == 0 && epoll_wait(set, got, 8, 40) == 0 && now_ms() - start >= 40);
    CHECK(write(p[1], "ab", 2) == 2 && epoll_wait(set, got, 8, 1000) == 1 && got[0].events == EPOLLIN && got[0].data.u64 == 1);
    CHECK(epoll_wait(set, got, 8, 0) == 1 && poll(&(struct pollfd){ set, POLLIN, 0 }, 1, 0) == 1);
    CHECK(read(p[0], b, 64) == 2 && epoll_wait(set, got, 8, 0) == 0 && poll(&(struct pollfd){ set, POLLIN, 0 }, 1, 0) == 0);

    e.events = EPOLLIN | EPOLLOUT | EPOLLRDHUP | EPOLLET;
    e.data.u64 = 2;
    CHECK(epoll_ctl(set, EPOLL_CTL_MOD, p[0], &e) == 0 && epoll_wait(set, got, 8, 0) == 0);
    CHECK(write(p[1], "abc", 3) == 3 && epoll_wait(set, got, 8, 1000) == 1 && got[0].events == EPOLLIN && got[0].data.u64 == 2 && epoll_wait(set, got, 8, 20) == 0);
    CHECK(read(p[0], b, 1) == 1 && epoll_wait(set, got, 8, 0) == 0 && write(p[1], "d", 1) == 1 && epoll_wait(set, got, 8, 1000) == 1);
    CHECK(read(p[0], b, 64) == 3 && read(p[0], b, 64) == -1 && write(p[1], "e", 1) == 1 && epoll_wait(set, got, 8, 1000) == 1 && read(p[0], b, 64) == 1);
    e.data.u64 = 3;
    CHECK(epoll_ctl(set, EPOLL_CTL_ADD, p[1], &e) == 0 && epoll_wait(set, got, 8, 1000) == 1 && got[0].events == EPOLLOUT && got[0].data.u64 == 3 && epoll_wait(set, got, 8, 0) == 0);
    static char block[70000];
    CHECK(write(p[1], block, sizeof(block)) == 65536 && write(p[1], block, 1) == -1 && errno == EAGAIN);
    CHECK(epoll_wait(set, got, 8, 0) == 1 && got[0].data.u64 == 2);
    CHECK(read(p[0], block, sizeof(block)) == 65536 && epoll_wait(set, got, 8, 1000) == 1 && got[0].data.u64 == 3 && got[0].events == EPOLLOUT);
    CHECK(epoll_ctl(set, EPOLL_CTL_DEL, p[1], NULL) == 0);
    e.events = EPOLLIN | EPOLLONESHOT;
    CHECK(epoll_ctl(set, EPOLL_CTL_MOD, p[0], &e) == 0 && write(p[1], "f", 1) == 1 && epoll_wait(set, got, 8, 1000) == 1 && epoll_wait(set, got, 8, 0) == 0);
    CHECK(epoll_ctl(set, EPOLL_CTL_MOD, p[0], &e) == 0 && epoll_wait(set, got, 8, 0) == 1);
    e.events = 0;
    CHECK(read(p[0], b, 64) == 1 && epoll_ctl(set, EPOLL_CTL_MOD, p[0], &e) == 0 && close(p[1]) == 0 && epoll_wait(set, got, 8, 1000) == 1 && got[0].events == EPOLLHUP);
    CHECK(close(p[0]) == 0 && epoll_wait(set, got, 8, 0) == 0);

    e.events = EPOLLIN;
    e.data.u64 = 9;
    pthread_t t;
    CHECK(epoll_ctl(set, EPOLL_CTL_ADD, c, &e) == 0);
    pthread_create(&t, NULL, counts_later, &c);
    CHECK(epoll_wait(set, got, 8, 5000) == 1 && got[0].data.u64 == 9 && read(c, &v, 8) == 8 && v == 5);
    pthread_join(t, NULL);
    g_set = set;
    pipe(g_pipe);
    pthread_create(&t, NULL, adds_later, NULL);
    start = now_ms();
    CHECK(epoll_wait(set, got, 8, 5000) == 1 && got[0].data.u64 == 77 && now_ms() - start < 4000);
    pthread_join(t, NULL);
    close(g_pipe[0]);
    close(g_pipe[1]);
    int many[40][2], made = 0, seen = 0;
    for (; made < 40 && pipe(many[made]) == 0; ++made) {
        e.data.u64 = (unsigned)made;
        CHECK(epoll_ctl(set, EPOLL_CTL_ADD, many[made][0], &e) == 0);
    }
    CHECK(made == 40 && write(many[39][1], "z", 1) == 1 && epoll_wait(set, got, 8, 1000) == 1 && got[0].data.u64 == 39);
    for (int i = 0; i < 40; ++i) write(many[i][1], "z", 1);
    while (seen < 40) {
        int n = epoll_wait(set, got, 8, 1000);
        if (n <= 0) break;
        for (int i = 0; i < n; ++i) {
            unsigned long long at = got[i].data.u64;
            if (at < 40 && read(many[at][0], b, 64) > 0) ++seen;
        }
    }
    CHECK(seen == 40 && epoll_wait(set, got, 8, 0) == 0);
    for (int i = 0; i < 40; ++i) {
        close(many[i][0]);
        close(many[i][1]);
    }
    CHECK(close(set) == 0 && close(c) == 0);
}

static void memory(void) {
    long page = sysconf(_SC_PAGESIZE);
    CHECK(page == 4096);
    char* a = mmap(NULL, 64 << 20, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    CHECK(a != MAP_FAILED);
    CHECK(mprotect(a + (32 << 20), 1 << 20, PROT_READ | PROT_WRITE) == 0);
    memset(a + (32 << 20), 7, 1 << 20);
    CHECK(a[(32 << 20) + 12345] == 7);
    CHECK(madvise(a + (32 << 20), 1 << 20, MADV_DONTNEED) == 0 && a[(32 << 20) + 12345] == 0);
    a[(32 << 20)] = 5;
    a[(32 << 20) + 4096] = 6;
    CHECK(madvise(a + (32 << 20), 4096, MADV_DONTNEED) == 0 && a[32 << 20] == 0 && a[(32 << 20) + 4096] == 6);
    CHECK(munmap(a, 64 << 20) == 0);
    char* m = mmap(NULL, 3 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    for (int i = 0; i < 3 * page; ++i) m[i] = (char)(i * 7);
    char* grown = mremap(m, 3 * page, 500 * page, MREMAP_MAYMOVE);
    CHECK(grown != MAP_FAILED);
    int good = 1;
    for (int i = 0; i < 3 * page; ++i) good = good && grown[i] == (char)(i * 7);
    CHECK(good && grown[400 * page] == 0);
    CHECK(munmap(grown + page, page) == 0 && grown[0] == 0 && grown[2 * page] == (char)(2 * page * 7));
    CHECK(mmap(grown + page, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == grown + page && grown[page] == 0);
    CHECK(mmap(grown, page, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == MAP_FAILED && errno == EEXIST);
    CHECK(munmap(grown, 500 * page) == 0);
    FAILS((long)mmap(NULL, 0, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0), EINVAL);
    FAILS(munmap((void*)1, 4096), EINVAL);
    FAILS(mprotect((void*)(1ull << 40), 4096, PROT_READ), ENOMEM);
    put_file("map.bin", "mapped file content");
    int fd = open("map.bin", O_RDONLY);
    char* f = mmap(NULL, 100, PROT_READ, MAP_PRIVATE, fd, 0);
    CHECK(f != MAP_FAILED && !strcmp(f, "mapped file content") && f[4000] == 0);
    char* w = mmap(NULL, 100, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
    w[0] = 'M';
    CHECK(f[0] == 'm' && same_file("map.bin", "mapped file content"));
    close(fd);
    CHECK(!strcmp(f, "mapped file content") && munmap(f, 100) == 0 && munmap(w, 100) == 0);
    unlink("map.bin");
    void* top = sbrk(0);
    CHECK(sbrk(100000) == top);
    memset(top, 3, 100000);
    CHECK(sbrk(-100000) == (char*)top + 100000 && sbrk(100000) == top && ((char*)top)[50000] == 0 && sbrk(-100000) != (void*)-1);
    void* list[200];
    for (int i = 0; i < 200; ++i) {
        list[i] = malloc((size_t)(i * 997 + 1));
        memset(list[i], i, (size_t)(i * 997 + 1));
    }
    good = 1;
    for (int i = 0; i < 200; ++i) good = good && ((unsigned char*)list[i])[i * 997] == i;
    for (int i = 0; i < 200; i += 2) free(list[i]);
    for (int i = 1; i < 200; i += 2) list[i] = realloc(list[i], 300000);
    for (int i = 1; i < 200; i += 2) good = good && ((unsigned char*)list[i])[i * 997] == i;
    for (int i = 1; i < 200; i += 2) free(list[i]);
    CHECK(good);
}

static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cond = PTHREAD_COND_INITIALIZER;
static int g_turn;
static long g_sum;
static __thread int t_local = 5;
static pthread_key_t g_key;
static atomic_int g_destroyed;
static atomic_int g_cleaned;

static void destroyed(void* p) { atomic_fetch_add(&g_destroyed, (int)(long)p); }
static void cleaned(void* p) { atomic_fetch_add(&g_cleaned, (int)(long)p); }

static void* adder(void* p) {
    t_local += (int)(long)p;
    pthread_setspecific(g_key, (void*)1);
    char* own = malloc(100000);
    memset(own, 1, 100000);
    for (int i = 0; i < 2000; ++i) {
        pthread_mutex_lock(&g_mutex);
        ++g_sum;
        pthread_mutex_unlock(&g_mutex);
    }
    free(own);
    return (void*)(long)t_local;
}

static void* ponger(void* p) {
    int me = (int)(long)p;
    for (int i = 0; i < 300; ++i) {
        pthread_mutex_lock(&g_mutex);
        while (g_turn != me) pthread_cond_wait(&g_cond, &g_mutex);
        g_turn = !me;
        pthread_cond_broadcast(&g_cond);
        pthread_mutex_unlock(&g_mutex);
    }
    return NULL;
}

static void* sleeper(void* p) {
    pthread_cleanup_push(cleaned, (void*)1);
    if (p) read(*(int*)p, &(char){ 0 }, 1);
    else for (;;) pause();
    pthread_cleanup_pop(0);
    return NULL;
}

static pthread_mutex_t g_robust;
static void* dies_holding(void* p) {
    pthread_mutex_lock(&g_robust);
    return p;
}

static void threads(void) {
    pthread_t t[30];
    void* r;
    CHECK(pthread_key_create(&g_key, destroyed) == 0);
    int good = 1;
    for (long i = 0; i < 30; ++i) good = good && pthread_create(&t[i], NULL, adder, (void*)i) == 0;
    CHECK(good);
    for (long i = 0; i < 30; ++i) good = good && pthread_join(t[i], &r) == 0 && (long)r == i + 5;
    CHECK(good && g_sum == 60000 && t_local == 5 && atomic_load(&g_destroyed) == 30);
    for (int i = 0; i < 150; ++i) {
        good = good && pthread_create(&t[0], NULL, adder, NULL) == 0 && pthread_join(t[0], NULL) == 0;
    }
    CHECK(good);
    pthread_create(&t[0], NULL, ponger, (void*)0);
    pthread_create(&t[1], NULL, ponger, (void*)1);
    CHECK(pthread_join(t[0], NULL) == 0 && pthread_join(t[1], NULL) == 0);
    struct timespec limit;
    long long start = now_ms();
    clock_gettime(CLOCK_REALTIME, &limit);
    limit.tv_nsec += 50000000;
    if (limit.tv_nsec >= 1000000000) {
        limit.tv_nsec -= 1000000000;
        ++limit.tv_sec;
    }
    pthread_mutex_lock(&g_mutex);
    CHECK(pthread_cond_timedwait(&g_cond, &g_mutex, &limit) == ETIMEDOUT);
    CHECK(now_ms() - start >= 49);
    pthread_mutex_unlock(&g_mutex);
    int p[2];
    pipe(p);
    pthread_create(&t[0], NULL, sleeper, p);
    pthread_create(&t[1], NULL, sleeper, NULL);
    usleep(20000);
    CHECK(pthread_cancel(t[0]) == 0 && pthread_cancel(t[1]) == 0);
    CHECK(pthread_join(t[0], &r) == 0 && r == PTHREAD_CANCELED && pthread_join(t[1], &r) == 0 && r == PTHREAD_CANCELED && atomic_load(&g_cleaned) == 2);
    close(p[0]);
    close(p[1]);
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_setrobust(&a, PTHREAD_MUTEX_ROBUST);
    pthread_mutex_init(&g_robust, &a);
    pthread_create(&t[0], NULL, dies_holding, NULL);
    pthread_join(t[0], NULL);
    CHECK(pthread_mutex_lock(&g_robust) == EOWNERDEAD && pthread_mutex_consistent(&g_robust) == 0 && pthread_mutex_unlock(&g_robust) == 0);
    pthread_barrier_t bar;
    CHECK(pthread_barrier_init(&bar, NULL, 1) == 0 && pthread_barrier_wait(&bar) == PTHREAD_BARRIER_SERIAL_THREAD);
    cpu_set_t cores;
    CHECK(sched_getaffinity(0, sizeof(cores), &cores) == 0 && CPU_COUNT(&cores) >= 1 && sysconf(_SC_NPROCESSORS_ONLN) >= 1);
}

static volatile sig_atomic_t g_got, g_code, g_nested;
static void* volatile g_address;
#ifdef __i386__
enum { NEXT = REG_EIP };
#else
enum { NEXT = REG_RIP };
#endif
static sigjmp_buf g_back;
static char* g_page;

static void simple(int s) { g_got = s; }
static void full(int s, siginfo_t* i, void* c) {
    (void)c;
    g_got = s;
    g_code = i->si_code;
    g_address = i->si_addr;
}
static void repairs(int s, siginfo_t* i, void* c) {
    (void)c;
    g_got = s;
    g_code = i->si_code;
    g_address = i->si_addr;
#ifdef __AVX__
    __m256i junk = _mm256_set1_epi32(0x55);
    asm volatile("" : : "x"(junk));
#endif
    asm volatile("vpcmpeqb %%ymm5, %%ymm5, %%ymm5" : : : "xmm5");
    mprotect(g_page, 4096, PROT_READ | PROT_WRITE);
}
static void skips(int s, siginfo_t* i, void* c) {
    (void)i;
    g_got = s;
    ((ucontext_t*)c)->uc_mcontext.gregs[NEXT] += 2;
}
static void jumps(int s) { siglongjmp(g_back, s); }
static void on_other(int s) {
    char here;
    stack_t st;
    sigaltstack(NULL, &st);
    g_got = s;
    g_code = (st.ss_flags & SS_ONSTACK) && &here >= (char*)st.ss_sp && &here < (char*)st.ss_sp + st.ss_size;
    siglongjmp(g_back, 1);
}
static void nests(int s) {
    if (s == SIGUSR1) {
        raise(SIGUSR2);
        g_nested = g_got;
    }
    g_got = s;
}
static __attribute__((noinline)) int overflow(int n) {
    volatile char big[4096];
    big[0] = (char)n;
    return overflow(n + 1) + big[0];
}
static void* interrupts(void* p) {
    usleep(30000);
    pthread_kill(*(pthread_t*)p, SIGUSR1);
    return NULL;
}
static void* late_writer(void* p) {
    usleep(60000);
    write(*(int*)p, "k", 1);
    return NULL;
}

static void set(int s, void (*h)(int), int flags) {
    struct sigaction a = { 0 };
    a.sa_handler = h;
    a.sa_flags = flags;
    sigemptyset(&a.sa_mask);
    CHECK(sigaction(s, &a, NULL) == 0);
}
static void set_full(int s, void (*h)(int, siginfo_t*, void*), int flags) {
    struct sigaction a = { 0 };
    a.sa_sigaction = h;
    a.sa_flags = flags | SA_SIGINFO;
    sigemptyset(&a.sa_mask);
    CHECK(sigaction(s, &a, NULL) == 0);
}

static void signals(void) {
    sigset_t block, old, waiting;
    set(SIGUSR1, simple, 0);
    CHECK(raise(SIGUSR1) == 0 && g_got == SIGUSR1);
    sigemptyset(&block);
    sigaddset(&block, SIGUSR1);
    g_got = 0;
    CHECK(sigprocmask(SIG_BLOCK, &block, &old) == 0 && kill(getpid(), SIGUSR1) == 0 && g_got == 0);
    CHECK(sigpending(&waiting) == 0 && sigismember(&waiting, SIGUSR1) == 1);
    CHECK(sigprocmask(SIG_SETMASK, &old, NULL) == 0 && g_got == SIGUSR1);
    sigprocmask(SIG_BLOCK, &block, NULL);
    kill(getpid(), SIGUSR1);
    g_got = 0;
    int s = 0;
    CHECK(sigwait(&block, &s) == 0 && s == SIGUSR1 && g_got == 0);
    struct timespec tick = { 0, 20000000 };
    FAILS(sigtimedwait(&block, NULL, &tick), EAGAIN);
    kill(getpid(), SIGUSR1);
    FAILS(sigsuspend(&old), EINTR);
    CHECK(g_got == SIGUSR1 && sigprocmask(SIG_BLOCK, NULL, &waiting) == 0 && sigismember(&waiting, SIGUSR1) == 1);
    sigprocmask(SIG_SETMASK, &old, NULL);
    set(SIGUSR1, nests, 0);
    set(SIGUSR2, nests, 0);
    raise(SIGUSR1);
    CHECK(g_nested == SIGUSR2 && g_got == SIGUSR1);
    set(SIGUSR1, simple, SA_RESETHAND);
    raise(SIGUSR1);
    struct sigaction was;
    CHECK(sigaction(SIGUSR1, NULL, &was) == 0 && was.sa_handler == SIG_DFL);
    signal(SIGUSR1, SIG_IGN);
    CHECK(raise(SIGUSR1) == 0);

    g_page = mmap(NULL, 4096, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    set_full(SIGSEGV, repairs, 0);
    if (__builtin_cpu_supports("avx2")) {
        unsigned char in[32], out[32];
        for (int i = 0; i < 32; ++i) in[i] = (unsigned char)(i * 9 + 1);
        asm volatile("vmovdqu %1, %%ymm5\n movb $1, (%2)\n vmovdqu %%ymm5, %0" : "=m"(out) : "m"(in), "r"(g_page + 100) : "xmm5", "memory");
        CHECK(!memcmp(in, out, 32));
    } else {
        g_page[100] = 1;
    }
    CHECK(g_got == SIGSEGV && g_code == SEGV_ACCERR && g_address == g_page + 100 && g_page[100] == 1);
    munmap(g_page, 4096);
    set(SIGSEGV, jumps, SA_NODEFER);
    if (!(s = sigsetjmp(g_back, 1))) *(volatile int*)g_page = 1;
    CHECK(s == SIGSEGV);
    set_full(SIGILL, skips, 0);
    g_got = 0;
    asm volatile("ud2");
    CHECK(g_got == SIGILL);
    set(SIGFPE, jumps, 0);
    volatile int zero = 0;
    if (!(s = sigsetjmp(g_back, 1))) zero = 1000 / zero;
    CHECK(s == SIGFPE);
    set_full(SIGTRAP, full, 0);
    asm volatile("int3");
    CHECK(g_got == SIGTRAP && g_code == SI_KERNEL);
    stack_t alternate = { malloc(65536), 0, 65536 };
    CHECK(sigaltstack(&alternate, NULL) == 0);
    set(SIGSEGV, on_other, SA_ONSTACK);
    if (!sigsetjmp(g_back, 1)) overflow(0);
    CHECK(g_got == SIGSEGV && g_code == 1);
    alternate.ss_flags = SS_DISABLE;
    CHECK(sigaltstack(&alternate, NULL) == 0);
    set(SIGSEGV, SIG_DFL, 0);

    pthread_t self = pthread_self(), helper, second;
    int p[2];
    char c = 0;
    pipe(p);
    set(SIGUSR1, simple, 0);
    pthread_create(&helper, NULL, interrupts, &self);
    FAILS(read(p[0], &c, 1), EINTR);
    pthread_join(helper, NULL);
    set(SIGUSR1, simple, SA_RESTART);
    g_got = 0;
    pthread_create(&helper, NULL, interrupts, &self);
    pthread_create(&second, NULL, late_writer, &p[1]);
    CHECK(read(p[0], &c, 1) == 1 && c == 'k' && g_got == SIGUSR1);
    pthread_join(helper, NULL);
    pthread_join(second, NULL);
    pthread_create(&helper, NULL, interrupts, &self);
    struct timespec want = { 2, 0 }, left = { 0, 0 };
    FAILS(nanosleep(&want, &left), EINTR);
    CHECK(left.tv_sec == 1);
    pthread_join(helper, NULL);
    pthread_create(&helper, NULL, interrupts, &self);
    struct pollfd f = { p[0], POLLIN, 0 };
    FAILS(poll(&f, 1, 5000), EINTR);
    pthread_join(helper, NULL);
    close(p[0]);
    set(SIGPIPE, simple, 0);
    g_got = 0;
    FAILS(write(p[1], "x", 1), EPIPE);
    CHECK(g_got == SIGPIPE);
    signal(SIGPIPE, SIG_DFL);
    close(p[1]);
    FAILS(kill(getpid(), 99), EINVAL);
    CHECK(kill(getpid(), 0) == 0);
    FAILS(syscall(SYS_tgkill, getpid(), 999999, 0), ESRCH);
}

static pid_t start(const char* mode, posix_spawn_file_actions_t* actions) {
    pid_t pid = -1;
    char* argv[] = { "suite", (char*)mode, NULL };
    int e = posix_spawn(&pid, "/proc/self/exe", actions, NULL, argv, environ);
    CHECK(e == 0);
    return pid;
}

static void children(void) {
    int s = 0;
    char b[128];
    pid_t pid = start("exit", NULL);
    CHECK(waitpid(pid, &s, 0) == pid && WIFEXITED(s) && WEXITSTATUS(s) == 42);
    FAILS(waitpid(pid, &s, 0), ECHILD);
    pid = start("crash", NULL);
    CHECK(waitpid(pid, &s, 0) == pid && WIFSIGNALED(s) && WTERMSIG(s) == SIGSEGV);
    pid = start("abort", NULL);
    CHECK(waitpid(pid, &s, 0) == pid && WIFSIGNALED(s) && WTERMSIG(s) == SIGABRT);
    pid = start("wait", NULL);
    CHECK(waitpid(pid, &s, WNOHANG) == 0 && kill(pid, 0) == 0 && kill(pid, SIGTERM) == 0);
    CHECK(waitpid(pid, &s, 0) == pid && WIFSIGNALED(s) && WTERMSIG(s) == SIGTERM);
    int in[2], out[2];
    pipe(in);
    pipe(out);
    posix_spawn_file_actions_t a;
    posix_spawn_file_actions_init(&a);
    posix_spawn_file_actions_adddup2(&a, in[0], 0);
    posix_spawn_file_actions_adddup2(&a, out[1], 1);
    for (int i = 0; i < 2; ++i) {
        posix_spawn_file_actions_addclose(&a, in[i]);
        posix_spawn_file_actions_addclose(&a, out[i]);
    }
    setenv("SUITE_WORD", "carried", 1);
    pid = start("upper", &a);
    close(in[0]);
    close(out[1]);
    CHECK(write(in[1], "through a child", 15) == 15 && close(in[1]) == 0);
    ssize_t n = 0, got;
    while ((got = read(out[0], b + n, sizeof(b) - (size_t)n)) > 0) n += got;
    close(out[0]);
    CHECK(n == 23 && !memcmp(b, "THROUGH A CHILD carried", 23));
    CHECK(waitpid(-1, &s, 0) == pid && WIFEXITED(s) && WEXITSTATUS(s) == 0);
    posix_spawn_file_actions_destroy(&a);
    posix_spawn_file_actions_init(&a);
    posix_spawn_file_actions_addopen(&a, 1, "out.txt", O_CREAT | O_WRONLY | O_TRUNC, 0644);
    pid = start("say", &a);
    CHECK(waitpid(pid, &s, 0) == pid && same_file("out.txt", "said\n") && unlink("out.txt") == 0);
    posix_spawn_file_actions_destroy(&a);
    mkdir("sub", 0755);
    posix_spawn_file_actions_init(&a);
    posix_spawn_file_actions_addchdir_np(&a, "sub");
    pid = start("touch", &a);
    CHECK(waitpid(pid, &s, 0) == pid && access("sub/touched", F_OK) == 0 && unlink("sub/touched") == 0 && rmdir("sub") == 0);
    posix_spawn_file_actions_destroy(&a);
    char* argv[] = { "x", NULL };
    CHECK(posix_spawn(&pid, "/no/such/program", NULL, NULL, argv, environ) == ENOENT);
    FAILS(waitpid(-1, &s, 0), ECHILD);
    pid = vfork();
    if (pid == 0) _exit(9);
    CHECK(pid > 0 && waitpid(pid, &s, 0) == pid && WEXITSTATUS(s) == 9);
    pid = vfork();
    if (pid == 0) {
        execl("/proc/self/exe", "suite", "exec", (char*)NULL);
        _exit(1);
    }
    CHECK(waitpid(pid, &s, 0) == pid && WIFEXITED(s) && WEXITSTATUS(s) == 42);
    set(SIGCHLD, simple, SA_RESTART);
    g_got = 0;
    sigset_t block, old;
    sigemptyset(&block);
    sigaddset(&block, SIGCHLD);
    sigprocmask(SIG_BLOCK, &block, &old);
    pid = start("exit", NULL);
    while (g_got != SIGCHLD) sigsuspend(&old);
    sigprocmask(SIG_SETMASK, &old, NULL);
    siginfo_t info;
    memset(&info, 0, sizeof(info));
    CHECK(waitid(P_PID, (id_t)pid, &info, WEXITED) == 0 && info.si_code == CLD_EXITED && info.si_status == 42 && info.si_pid == pid);
    signal(SIGCHLD, SIG_DFL);
    pid_t many[6];
    for (int i = 0; i < 6; ++i) many[i] = start("exit", NULL);
    int seen = 0;
    while ((pid = wait(&s)) > 0)
        for (int i = 0; i < 6; ++i) seen += many[i] == pid && WEXITSTATUS(s) == 42;
    CHECK(seen == 6);
    put_file("script", "#!/proc/self/exe script\n");
    chmod("script", 0755);
    char* sargv[] = { "ignored", "last", NULL };
    CHECK(posix_spawn(&pid, "./script", NULL, NULL, sargv, environ) == 0 && waitpid(pid, &s, 0) == pid && WIFEXITED(s) && WEXITSTATUS(s) == 77);
    unlink("script");
}

static int ended_with(pid_t pid, int code) {
    int s = -1;
    pid_t got;
    while ((got = waitpid(pid, &s, 0)) < 0 && errno == EINTR) {}
    return got == pid && WIFEXITED(s) && WEXITSTATUS(s) == code;
}

static int g_forked_before, g_forked_parent, g_forked_child;
static void forks_before(void) { ++g_forked_before; }
static void forks_parent(void) { ++g_forked_parent; }
static void forks_child(void) { ++g_forked_child; }

static volatile int g_stop;
static void* spins(void* p) {
    volatile long* n = p;
    while (!g_stop) ++*n;
    return NULL;
}
static void* blocks(void* p) {
    char c;
    return (void*)read(*(int*)p, &c, 1);
}
static void* execs(void* p) {
    execl("/proc/self/exe", "suite", (char*)p, (char*)NULL);
    return NULL;
}

struct Meeting {
    atomic_int value;
    sem_t there, back;
    pthread_mutex_t mutex;
    long total;
};

static long born_wide(unsigned long flags, void* stack, const unsigned char* in, unsigned char* mine) {
    long pid;
#ifdef __i386__
    asm volatile("vmovdqu (%%esi), %%ymm6\n vmovdqu (%%esi), %%ymm7\n xorl %%edx, %%edx\n int $0x80\n"
                 "testl %%eax, %%eax\n jnz 2f\n"
                 "vptest %%ymm6, %%ymm6\n vpcmpeqb (%%esi), %%ymm6, %%ymm6\n vpcmpeqb (%%esi), %%ymm7, %%ymm7\n vpand %%ymm6, %%ymm7, %%ymm7\n vpmovmskb %%ymm7, %%ebx\n"
                 "notl %%ebx\n testl %%ebx, %%ebx\n setnz %%bl\n movzbl %%bl, %%ebx\n vpxor %%ymm6, %%ymm6, %%ymm6\n vpxor %%ymm7, %%ymm7, %%ymm7\n movl $1, %%eax\n int $0x80\n ud2\n"
                 "2: vmovdqu %%ymm6, (%%edi)\n vmovdqu %%ymm7, 32(%%edi)\n vzeroupper"
                 : "=a"(pid), "+b"(flags), "+c"(stack) : "0"(120L), "S"(in), "D"(mine) : "edx", "xmm6", "xmm7", "memory", "cc");
#else
    asm volatile("vmovdqu (%[in]), %%ymm6\n vmovdqu (%[in]), %%ymm15\n xorl %%edx, %%edx\n xorl %%r10d, %%r10d\n xorl %%r8d, %%r8d\n syscall\n"
                 "testq %%rax, %%rax\n jnz 2f\n"
                 "vptest %%ymm6, %%ymm6\n vpcmpeqb (%[in]), %%ymm6, %%ymm6\n vpcmpeqb (%[in]), %%ymm15, %%ymm7\n vpand %%ymm6, %%ymm7, %%ymm7\n vpmovmskb %%ymm7, %%edi\n"
                 "notl %%edi\n testl %%edi, %%edi\n setnz %%dil\n movzbl %%dil, %%edi\n vpxor %%ymm6, %%ymm6, %%ymm6\n vpxor %%ymm15, %%ymm15, %%ymm15\n movl $60, %%eax\n syscall\n ud2\n"
                 "2: vmovdqu %%ymm6, (%[mine])\n vmovdqu %%ymm15, 32(%[mine])\n vzeroupper"
                 : "=a"(pid), "+D"(flags), "+S"(stack) : "0"(56L), [in] "r"(in), [mine] "r"(mine)
                 : "rcx", "r11", "rdx", "r10", "r8", "xmm6", "xmm7", "xmm15", "memory", "cc");
#endif
    return pid;
}

static void wide_children(void) {
    if (!__builtin_cpu_supports("avx2")) return;
    unsigned char in[32], mine[64];
    for (int i = 0; i < 32; ++i) in[i] = (unsigned char)(i * 13 + 5);
    static const unsigned long ways[] = { SIGCHLD, SIGCHLD | CLONE_VM | CLONE_VFORK };
    for (int way = 0; way < 2; ++way) {
        memset(mine, 0, sizeof mine);
        const long pid = born_wide(ways[way], NULL, in, mine);
        CHECK(pid > 0 && ended_with((pid_t)pid, 0));
        CHECK(!memcmp(mine, in, 32) && !memcmp(mine + 32, in, 32));
    }
}

static void forked_memory(void) {
    static int word = 1;
    int local = 2;
    char* heap = malloc(100000);
    memset(heap, 3, 100000);
    size_t big = 24 << 20;
    char* wide = mmap(NULL, big, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    for (size_t i = 0; i < big; i += 4096) wide[i] = (char)(i >> 12);
    char* closed = mmap(NULL, 12288, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    memset(closed, 7, 12288);
    mprotect(closed + 4096, 4096, PROT_NONE);
    mprotect(closed + 8192, 4096, PROT_READ);
    pid_t pid = fork();
    if (pid == 0) {
        int good = word == 1 && local == 2 && heap[99999] == 3 && closed[0] == 7 && closed[8192] == 7;
        for (size_t i = 0; i < big; i += 4096) good = good && wide[i] == (char)(i >> 12) && wide[i + 4095] == 0;
        word = local = 9;
        memset(heap, 9, 100000);
        memset(wide, 9, big);
        mprotect(closed + 4096, 4096, PROT_READ);
        good = good && closed[4096] == 7;
        free(heap);
        heap = malloc(300000);
        memset(heap, 1, 300000);
        _exit(good ? 11 : 1);
    }
    CHECK(pid > 0 && ended_with(pid, 11));
    int same = word == 1 && local == 2 && heap[0] == 3 && heap[99999] == 3;
    for (size_t i = 0; i < big; i += 4096) same = same && wide[i] == (char)(i >> 12);
    CHECK(same);
    pid = fork();
    if (pid == 0) {
        closed[4096] = 1;
        _exit(1);
    }
    int s;
    CHECK(waitpid(pid, &s, 0) == pid && WIFSIGNALED(s) && WTERMSIG(s) == SIGSEGV);
    pid = fork();
    if (pid == 0) {
        closed[8192] = 1;
        _exit(1);
    }
    CHECK(waitpid(pid, &s, 0) == pid && WIFSIGNALED(s) && WTERMSIG(s) == SIGSEGV);
    munmap(wide, big);
    munmap(closed, 12288);
    free(heap);
}

static void forked_sharing(void) {
    struct Meeting* m = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    CHECK(m != MAP_FAILED);
    char* far = (char*)m + (1 << 20) - 1;
    atomic_store(&m->value, 5);
    CHECK(madvise(m, 4096, MADV_DONTNEED) == 0 && atomic_load(&m->value) == 5);
    sem_init(&m->there, 1, 0);
    sem_init(&m->back, 1, 0);
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_setpshared(&a, PTHREAD_PROCESS_SHARED);
    pthread_mutex_init(&m->mutex, &a);
    pid_t pid[3];
    for (int i = 0; i < 3; ++i) {
        pid[i] = fork();
        if (pid[i] == 0) {
            sem_wait(&m->there);
            for (int k = 0; k < 200; ++k) {
                pthread_mutex_lock(&m->mutex);
                long now = m->total;
                if (k % 40 == 0) sched_yield();
                m->total = now + 1;
                pthread_mutex_unlock(&m->mutex);
            }
            *far = 'z';
            atomic_fetch_add(&m->value, 1);
            sem_post(&m->back);
            pid_t inner = fork();
            if (inner == 0) {
                atomic_fetch_add(&m->value, 10);
                _exit(0);
            }
            _exit(ended_with(inner, 0) ? 0 : 1);
        }
    }
    for (int i = 0; i < 3; ++i) sem_post(&m->there);
    for (int i = 0; i < 3; ++i) sem_wait(&m->back);
    CHECK(m->total == 600 && *far == 'z');
    for (int i = 0; i < 3; ++i) CHECK(ended_with(pid[i], 0));
    CHECK(atomic_load(&m->value) == 38);
    CHECK(munmap(m, 1 << 20) == 0);
}

static void forked_files(void) {
    char b[64];
    put_file("shared.txt", "0123456789abcdefghij");
    int fd = open("shared.txt", O_RDWR);
    CHECK(read(fd, b, 4) == 4);
    pid_t pid = fork();
    if (pid == 0) _exit(read(fd, b, 5) == 5 && !memcmp(b, "45678", 5) && lseek(fd, 0, SEEK_CUR) == 9 ? 3 : 1);
    CHECK(ended_with(pid, 3) && lseek(fd, 0, SEEK_CUR) == 9 && read(fd, b, 2) == 2 && !memcmp(b, "9a", 2));
    pid = fork();
    if (pid == 0) {
        lseek(fd, 2, SEEK_SET);
        _exit(write(fd, "XY", 2) == 2 ? 3 : 1);
    }
    CHECK(ended_with(pid, 3) && write(fd, "Z", 1) == 1 && pread(fd, b, 6, 0) == 6 && !memcmp(b, "01XYZ5", 6));
    close(fd);
    CHECK(unlink("shared.txt") == 0);
    fd = open("gone.txt", O_CREAT | O_RDWR, 0644);
    CHECK(write(fd, "still here", 10) == 10 && unlink("gone.txt") == 0);
    int p[2];
    pipe(p);
    pid = fork();
    if (pid == 0) {
        close(p[1]);
        while (read(p[0], b, 1) > 0) {}
        _exit(pread(fd, b, 10, 0) == 10 && !memcmp(b, "still here", 10) ? 4 : 1);
    }
    close(fd);
    close(p[0]);
    FAILS(access("gone.txt", F_OK), ENOENT);
    close(p[1]);
    CHECK(ended_with(pid, 4));
    int up[2], down[2];
    pipe(up);
    pipe(down);
    pid = fork();
    if (pid == 0) {
        close(up[0]);
        close(down[1]);
        ssize_t n;
        while ((n = read(down[0], b, sizeof(b))) > 0) {
            for (ssize_t i = 0; i < n; ++i) b[i] ^= 32;
            write(up[1], b, (size_t)n);
        }
        _exit(5);
    }
    close(up[1]);
    close(down[0]);
    CHECK(write(down[1], "Flip", 4) == 4 && read(up[0], b, sizeof(b)) == 4 && !memcmp(b, "fLIP", 4));
    close(down[1]);
    CHECK(read(up[0], b, sizeof(b)) == 0 && ended_with(pid, 5));
    close(up[0]);
}

static void forked_exec(void) {
    char b[256], number[16], hidden[16];
    int p[2];
    pipe(p);
    put_file("carried.txt", "abcdefgh");
    int fd = open("carried.txt", O_RDONLY), secret = open("carried.txt", O_RDONLY | O_CLOEXEC);
    lseek(fd, 3, SEEK_SET);
    snprintf(number, sizeof(number), "%d", fd);
    snprintf(hidden, sizeof(hidden), "%d", secret);
    pid_t pid = fork();
    if (pid == 0) {
        sigset_t set;
        sigemptyset(&set);
        sigaddset(&set, SIGUSR2);
        sigprocmask(SIG_BLOCK, &set, NULL);
        raise(SIGUSR2);
        signal(SIGHUP, SIG_IGN);
        signal(SIGTERM, simple);
        umask(027);
        mkdir("deep", 0755);
        chdir("deep");
        char self[16];
        snprintf(self, sizeof(self), "%d", getpid());
        dup2(p[1], 1);
        execl("/proc/self/exe", "suite", "carried", number, hidden, self, (char*)NULL);
        _exit(1);
    }
    close(p[1]);
    ssize_t n = 0, got;
    while ((got = read(p[0], b + n, sizeof(b) - (size_t)n - 1)) > 0) n += got;
    b[n] = 0;
    close(p[0]);
    CHECK(!strcmp(b, "def pid ok, secret closed, HUP ignored, TERM default, USR2 waits, umask 27, in deep\n"));
    if (strstr(b, "deep") == NULL) printf("  got: %s\n", b);
    CHECK(ended_with(pid, 6) && lseek(fd, 0, SEEK_CUR) == 6);
    close(fd);
    close(secret);
    unlink("carried.txt");
    rmdir("deep");
    pid = fork();
    if (pid == 0) {
        static volatile long counted;
        int never[2];
        pipe(never);
        pthread_t id;
        pthread_create(&id, NULL, spins, (void*)&counted);
        pthread_create(&id, NULL, blocks, &never[0]);
        while (!counted) sched_yield();
        execs("exit");
        _exit(1);
    }
    CHECK(ended_with(pid, 42));
    pid = fork();
    if (pid == 0) {
        pthread_t id;
        pthread_create(&id, NULL, execs, "exit");
        for (;;) pause();
    }
    CHECK(ended_with(pid, 42));
    pid = fork();
    if (pid == 0) {
        execl("/no/such/program", "x", (char*)NULL);
        _exit(errno == ENOENT ? 8 : 1);
    }
    CHECK(ended_with(pid, 8));
    pid = fork();
    if (pid == 0) {
        alarm(1);
        execl("/proc/self/exe", "suite", "wait", (char*)NULL);
        _exit(1);
    }
    int s;
    CHECK(waitpid(pid, &s, 0) == pid && WIFSIGNALED(s) && WTERMSIG(s) == SIGALRM);
}

static void forked_signals(void) {
    int s;
    sigset_t block, old;
    sigemptyset(&block);
    sigaddset(&block, SIGUSR1);
    set_full(SIGUSR1, full, SA_SIGINFO);
    g_got = 0;
    pid_t me = getpid();
    pid_t pid = fork();
    if (pid == 0) _exit(getppid() == me && kill(me, SIGUSR1) == 0 ? 0 : 1);
    for (int i = 0; i < 2000 && g_got != SIGUSR1; ++i) usleep(1000);
    CHECK(g_got == SIGUSR1 && ended_with(pid, 0));
    int p[2];
    pipe(p);
    sigprocmask(SIG_BLOCK, &block, &old);
    pid = fork();
    if (pid == 0) {
        g_got = 0;
        write(p[1], "r", 1);
        while (g_got != SIGUSR1) sigsuspend(&old);
        _exit(12);
    }
    sigprocmask(SIG_SETMASK, &old, NULL);
    char c;
    CHECK(read(p[0], &c, 1) == 1 && kill(pid, SIGUSR1) == 0 && ended_with(pid, 12));
    pid = fork();
    if (pid == 0) {
        g_got = 0;
        write(p[1], "r", 1);
        while (g_got != SIGUSR1) {}
        _exit(13);
    }
    CHECK(read(p[0], &c, 1) == 1 && kill(pid, SIGUSR1) == 0 && ended_with(pid, 13));
    pid = fork();
    if (pid == 0) {
        signal(SIGTERM, SIG_IGN);
        write(p[1], "r", 1);
        for (;;) pause();
    }
    CHECK(read(p[0], &c, 1) == 1 && kill(pid, SIGTERM) == 0);
    usleep(60000);
    CHECK(waitpid(pid, &s, WNOHANG) == 0 && kill(pid, SIGKILL) == 0 && waitpid(pid, &s, 0) == pid && WIFSIGNALED(s) && WTERMSIG(s) == SIGKILL);
    sigprocmask(SIG_BLOCK, &block, &old);
    raise(SIGUSR1);
    pid = fork();
    if (pid == 0) {
        sigset_t now;
        sigpending(&now);
        _exit(sigismember(&now, SIGUSR1) ? 1 : 14);
    }
    CHECK(ended_with(pid, 14));
    g_got = 0;
    sigprocmask(SIG_SETMASK, &old, NULL);
    CHECK(g_got == SIGUSR1);
    pid_t group[2];
    for (int i = 0; i < 2; ++i) {
        group[i] = fork();
        if (group[i] == 0) {
            setpgid(0, i ? group[0] : 0);
            write(p[1], "r", 1);
            for (;;) pause();
        }
        setpgid(group[i], group[0]);
    }
    CHECK(read(p[0], &c, 1) == 1 && read(p[0], &c, 1) == 1);
    CHECK(getpgid(group[0]) == group[0] && getpgid(group[1]) == group[0] && getpgrp() == getpgid(0) && getpgrp() != group[0]);
    CHECK(kill(-group[0], 0) == 0 && kill(-group[0], SIGTERM) == 0);
    int gone = 0;
    while (waitpid(-group[0], &s, 0) > 0) gone += WIFSIGNALED(s) && WTERMSIG(s) == SIGTERM;
    CHECK(gone == 2);
    FAILS(kill(-group[0], SIGTERM), ESRCH);
    pid = fork();
    if (pid == 0) _exit(setsid() == getpid() && getsid(0) == getpid() && getpgrp() == getpid() && setsid() == -1 && errno == EPERM ? 15 : 1);
    CHECK(ended_with(pid, 15));
    set(SIGCHLD, simple, SA_RESTART);
    g_got = 0;
    pid = fork();
    if (pid == 0) _exit(16);
    while (g_got != SIGCHLD) usleep(1000);
    CHECK(ended_with(pid, 16));
    signal(SIGCHLD, SIG_DFL);
    signal(SIGUSR1, SIG_DFL);
    close(p[0]);
    close(p[1]);
}

static void forks(void) {
    fflush(stdout);
    int p[2];
    pid_t ids[4] = { 0 }, me = getpid();
    pipe(p);
    pid_t pid = fork();
    if (pid == 0) {
        ids[0] = getpid();
        ids[1] = (pid_t)syscall(SYS_gettid);
        ids[2] = getppid();
        write(p[1], ids, sizeof(ids));
        _exit(7);
    }
    CHECK(pid > 0 && read(p[0], ids, sizeof(ids)) == sizeof(ids) && ids[0] == pid && ids[1] == pid && ids[2] == me && ended_with(pid, 7));
    FAILS(waitpid(pid, NULL, 0), ECHILD);
    for (int code = 126; code < 256; code += 43) {
        if ((pid = fork()) == 0) _exit(code);
        CHECK(pid > 0 && ended_with(pid, code));
    }
    pthread_atfork(forks_before, forks_parent, forks_child);
    static volatile long counted;
    pthread_t id;
    pthread_create(&id, NULL, spins, (void*)&counted);
    pid = fork();
    if (pid == 0) {
        long before = counted;
        usleep(30000);
        pthread_t mine;
        void* got = NULL;
        int good = counted == before && g_forked_child == 1 && pthread_create(&mine, NULL, adder, NULL) == 0 && pthread_join(mine, &got) == 0;
        _exit(good ? 9 : 1);
    }
    CHECK(ended_with(pid, 9) && g_forked_before == 1 && g_forked_parent == 1 && g_forked_child == 0);
    g_stop = 1;
    pthread_join(id, NULL);
    g_stop = 0;
    double x = 1.5;
    __m128d wide = _mm_set_pd(2.25, 4.5);
    pid = fork();
    if (pid == 0) _exit(x == 1.5 && _mm_cvtsd_f64(wide) == 4.5 && _mm_cvtsd_f64(_mm_unpackhi_pd(wide, wide)) == 2.25 ? 10 : 1);
    CHECK(ended_with(pid, 10));
    pid_t many[20];
    int right = 0;
    for (int i = 0; i < 20; ++i) {
        many[i] = fork();
        if (many[i] == 0) _exit(20 + i);
    }
    for (int i = 0; i < 20; ++i) right += many[i] > 0 && ended_with(many[i], 20 + i);
    CHECK(right == 20);
    right = 0;
    for (int i = 0; i < 120; ++i) {
        pid = fork();
        if (pid == 0) _exit(i);
        right += pid > 0 && ended_with(pid, i);
    }
    CHECK(right == 120);
    close(p[0]);
    close(p[1]);
    wide_children();
    forked_memory();
    forked_sharing();
    forked_files();
    forked_exec();
    forked_signals();
}

static int carried(char** argv) {
    char b[8] = { 0 }, c, where[256];
    int fd = atoi(argv[2]), secret = atoi(argv[3]);
    struct sigaction hup, term;
    sigset_t waiting;
    sigaction(SIGHUP, NULL, &hup);
    sigaction(SIGTERM, NULL, &term);
    sigpending(&waiting);
    read(fd, b, 3);
    const mode_t mask = umask(0);
    printf("%s pid %s, secret %s, HUP %s, TERM %s, USR2 %s, umask %o, in %s\n", b, atoi(argv[4]) == getpid() ? "ok" : "changed", read(secret, &c, 1) < 0 && errno == EBADF ? "closed" : "open",
           hup.sa_handler == SIG_IGN ? "ignored" : "lost", term.sa_handler == SIG_DFL ? "default" : "kept", sigismember(&waiting, SIGUSR2) ? "waits" : "lost", (unsigned)mask, strrchr(getcwd(where, sizeof(where)), '/') + 1);
    return 6;
}

static double cpu_ms(clockid_t clock) {
    struct timespec t;
    return clock_gettime(clock, &t) ? -1 : t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static double work_ms(struct rusage *r) { return r->ru_utime.tv_sec * 1e3 + r->ru_utime.tv_usec / 1e3 + r->ru_stime.tv_sec * 1e3 + r->ru_stime.tv_usec / 1e3; }

static void work(double ms) {
    double from = cpu_ms(CLOCK_THREAD_CPUTIME_ID);
    while (cpu_ms(CLOCK_THREAD_CPUTIME_ID) - from < ms)
        for (volatile int i = 0; i < 5000; ++i) {}
}

static void *works(void *ms) {
    work(*(double *)ms);
    return 0;
}

static void usage(void) {
    struct rusage before, after, below;
    double span = 40, from = cpu_ms(CLOCK_MONOTONIC);
    CHECK(getrusage(RUSAGE_SELF, &before) == 0);
    work(span);
    CHECK(getrusage(RUSAGE_SELF, &after) == 0);
    double spent = work_ms(&after) - work_ms(&before);
    CHECK(spent >= span * 0.9 && spent <= cpu_ms(CLOCK_MONOTONIC) - from + 2);
    double idle = cpu_ms(CLOCK_PROCESS_CPUTIME_ID);
    usleep(150000);
    CHECK(cpu_ms(CLOCK_PROCESS_CPUTIME_ID) - idle < 100);

    pthread_t two[2];
    double mine = cpu_ms(CLOCK_THREAD_CPUTIME_ID), all = cpu_ms(CLOCK_PROCESS_CPUTIME_ID);
    for (int i = 0; i < 2; ++i) CHECK(pthread_create(&two[i], 0, works, &span) == 0);
    for (int i = 0; i < 2; ++i) pthread_join(two[i], 0);
    mine = cpu_ms(CLOCK_THREAD_CPUTIME_ID) - mine;
    all = cpu_ms(CLOCK_PROCESS_CPUTIME_ID) - all;
    CHECK(all >= 2 * span * 0.9);
    CHECK(mine < all / 2);
    if (mine >= all / 2) printf("one thread worked %.1f ms of %.1f ms\n", mine, all);

    CHECK(getrusage(RUSAGE_CHILDREN, &before) == 0);
    pid_t child = fork();
    if (child == 0) {
        struct rusage own;
        if (getrusage(RUSAGE_CHILDREN, &own) || work_ms(&own) != 0) _exit(1);
        pid_t below_it = fork();
        if (below_it == 0) {
            work(span);
            _exit(0);
        }
        int status;
        _exit(waitpid(below_it, &status, 0) == below_it && status == 0 ? 0 : 2);
    }
    CHECK(getrusage(RUSAGE_CHILDREN, &after) == 0 && work_ms(&after) == work_ms(&before));
    int status = -1;
    CHECK(wait4(child, &status, 0, &below) == child && status == 0);
    CHECK(work_ms(&below) >= span * 0.9);
    CHECK(getrusage(RUSAGE_CHILDREN, &after) == 0 && work_ms(&after) - work_ms(&before) >= span * 0.9);

    struct tms ticks;
    CHECK(times(&ticks) != (clock_t)-1 && ticks.tms_utime + ticks.tms_stime >= 10 && ticks.tms_cutime + ticks.tms_cstime >= 3);
    clockid_t own;
    CHECK(clock_getcpuclockid(getpid(), &own) == 0 && cpu_ms(own) >= 3 * span * 0.9);
    FAILS(getrusage(7, &after), EINVAL);
    FAILS(syscall(SYS_getrusage, RUSAGE_SELF, 8), EFAULT);
    struct timespec soon = { 0, 1000 };
    CHECK(clock_nanosleep(CLOCK_THREAD_CPUTIME_ID, 0, &soon, 0) == EINVAL);
}

static void others(void) {
    struct utsname u;
    CHECK(uname(&u) == 0 && !strcmp(u.sysname, "Linux") && !strcmp(u.machine, "x86_64"));
    struct timespec a, b;
    struct timeval tv;
    clock_gettime(CLOCK_REALTIME, &a);
    gettimeofday(&tv, NULL);
    CHECK(llabs((long long)tv.tv_sec - a.tv_sec) <= 1 && llabs((long long)time(NULL) - a.tv_sec) <= 1 && a.tv_sec > 1700000000);
    long long least = 0, most = 0, before = 0, wall, after, end;
    int steady = 1;
    for (int i = 0; i == 0 || after < end; ++i) {
        clock_gettime(CLOCK_MONOTONIC, &a);
        before = a.tv_sec * 1000000000ll + a.tv_nsec;
        clock_gettime(CLOCK_REALTIME, &a);
        wall = a.tv_sec * 1000000000ll + a.tv_nsec;
        clock_gettime(CLOCK_MONOTONIC, &a);
        after = a.tv_sec * 1000000000ll + a.tv_nsec;
        if (i == 0) least = wall - after, most = wall - before, end = before + 45000000;
        if (wall - after > least) least = wall - after;
        if (wall - before < most) most = wall - before;
        steady = steady && least <= most + 100000;
    }
    CHECK(steady);
    clock_gettime(CLOCK_MONOTONIC, &a);
    usleep(5000);
    clock_gettime(CLOCK_MONOTONIC, &b);
    CHECK((b.tv_sec - a.tv_sec) * 1000000000ll + b.tv_nsec - a.tv_nsec >= 5000000);
    a.tv_nsec += 30000000;
    if (a.tv_nsec >= 1000000000) {
        a.tv_nsec -= 1000000000;
        ++a.tv_sec;
    }
    CHECK(clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &a, NULL) == 0);
    clock_gettime(CLOCK_MONOTONIC, &b);
    CHECK(b.tv_sec > a.tv_sec || (b.tv_sec == a.tv_sec && b.tv_nsec >= a.tv_nsec));
    unsigned char r[64] = { 0 };
    int bits = 0;
    CHECK(getrandom(r, sizeof(r), 0) == 64);
    for (int i = 0; i < 64; ++i) bits += __builtin_popcount(r[i]);
    CHECK(bits > 150 && bits < 362);
    struct rlimit l;
    CHECK(getrlimit(RLIMIT_NOFILE, &l) == 0 && l.rlim_cur >= 64 && getrlimit(RLIMIT_STACK, &l) == 0);
    char name[16];
    CHECK(prctl(PR_SET_NAME, "a name") == 0 && prctl(PR_GET_NAME, name) == 0 && !strcmp(name, "a name"));
    CHECK(getppid() >= 0 && getuid() == geteuid() && syscall(SYS_gettid) == getpid());
    FAILS(syscall(9999), ENOSYS);
    CHECK(getenv("PATH_THAT_IS_NOT_SET") == NULL);
    setlocale(0, "");
    CHECK(strtod("2.5e3", NULL) == 2500.0 && fegetround() == FE_TONEAREST);
}

static int starts(char** argv) {
    char path[512];
    const ssize_t n = readlink("/proc/self/exe", path, 256);
    if (n <= 0) return 1;
    path[n] = 0;
    char* name = strrchr(path, '/') + 1;
    printf("%d bits: %s starts %s\n", (int)sizeof(void*) * 8, name, argv[0]);
    fflush(stdout);
    strcpy(name, argv[0]);
    execv(path, argv);
    return 1;
}

int main(int argc, char** argv) {
    if (argc > 1) {
        if (!strcmp(argv[1], "exit")) return 42;
        if (!strcmp(argv[1], "crash")) return *(volatile int*)8;
        if (!strcmp(argv[1], "abort")) abort();
        if (!strcmp(argv[1], "wait")) for (;;) pause();
        if (!strcmp(argv[1], "start") && argc > 2) return starts(argv + 2);
        if (!strcmp(argv[1], "say")) return puts("said") < 0;
        if (!strcmp(argv[1], "touch")) return open("touched", O_CREAT | O_WRONLY, 0644) < 0;
        if (!strcmp(argv[1], "script")) return argc == 4 && !strcmp(argv[2], "./script") && !strcmp(argv[3], "last") ? 77 : 1;
        if (!strcmp(argv[1], "carried")) return carried(argv);
        if (!strcmp(argv[1], "exec")) {
            execl("/proc/self/exe", "suite", "exit", (char*)NULL);
            return 1;
        }
        if (!strcmp(argv[1], "upper")) {
            for (int c; (c = getchar()) != EOF;) putchar(c >= 'a' && c <= 'z' ? c - 32 : c);
            printf(" %s", getenv("SUITE_WORD"));
            return 0;
        }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    struct { const char* name; void (*run)(void); } parts[] = { { "files", files }, { "times", file_times }, { "open", open_files }, { "events", events }, { "directories", directories }, { "descriptors", descriptors }, { "memory", memory },
                                                                { "threads", threads }, { "signals", signals }, { "children", children }, { "forks", forks }, { "usage", usage }, { "others", others } };
    for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) {
        if (argc > 1 && strcmp(argv[1], parts[i].name)) continue;
        int before = g_failures;
        long long started = now_ms();
        parts[i].run();
        printf("%s: %s", parts[i].name, g_failures == before ? "ok" : "FAILED");
        if (getenv("SUITE_TIMES")) printf(" (%lld ms)", now_ms() - started);
        printf("\n");
    }
    printf("linux suite: %d checks, failures=%d\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
