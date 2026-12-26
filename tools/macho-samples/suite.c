#include "mac.h"

int extra_started(void);
int extra_count(void);
const char* extra_text(void);
int extra_add(int, int);
const char* extra_chosen(void);
extern int extra_value;
extern int* extra_pointer;
int base_value(void);
int extra_absent(void) __attribute__((weak_import));
__attribute__((weak)) const char* extra_choice(void) { return "program"; }

static int g_failed;
static int g_checks;
static char g_self[1024];
static char g_folder[1024];

static void check(int good, const char* what, int line) {
    ++g_checks;
    if (good) return;
    ++g_failed;
    printf("FAIL line %d: %s (errno %d)\n", line, what, errno);
}
#define CHECK(X) check((X) != 0, #X, __LINE__)

static const char* in(const char* name) {
    static char text[4][1200];
    static int turn;
    char* t = text[turn++ % 4];
    snprintf(t, 1200, "%s/%s", g_folder, name);
    return t;
}

static void files(void) {
    char text[256];
    struct stat st;
    int fd = open(in("a.txt"), O_RDWR | O_CREAT | O_EXCL, 0644);
    CHECK(fd >= 3);
    CHECK(write(fd, "hello, file\n", 12) == 12);
    CHECK(open(in("a.txt"), O_RDWR | O_CREAT | O_EXCL, 0644) == -1 && errno == EEXIST);
    CHECK(lseek(fd, 7, SEEK_SET) == 7 && read(fd, text, 100) == 5 && memcmp(text, "file\n", 5) == 0);
    CHECK(pwrite(fd, "J", 1, 0) == 1 && pread(fd, text, 5, 0) == 5 && memcmp(text, "Jello", 5) == 0);
    CHECK(fstat(fd, &st) == 0 && st.st_size == 12 && (st.st_mode & 0170000) == 0100000 && st.st_nlink >= 1);
    struct stat named;
    CHECK(st.st_ino != 0 && stat(in("a.txt"), &named) == 0 && named.st_ino == st.st_ino && stat(g_folder, &named) == 0 && named.st_ino != st.st_ino);
    CHECK(ftruncate(fd, 5) == 0 && fstat(fd, &st) == 0 && st.st_size == 5);
    CHECK(close(fd) == 0 && close(fd) == -1 && errno == EBADF);
    CHECK(open(in("nothing"), O_RDONLY) == -1 && errno == ENOENT);
    CHECK(stat(in("a.txt"), &st) == 0 && st.st_size == 5);
    CHECK(rename(in("a.txt"), in("b.txt")) == 0 && access(in("a.txt"), 0) == -1 && access(in("b.txt"), 0) == 0);
    CHECK(mkdir(in("sub"), 0755) == 0 && mkdir(in("sub"), 0755) == -1 && errno == EEXIST);
    for (int i = 0; i < 20; ++i) {
        snprintf(text, sizeof(text), "sub/file-%02d", i);
        FILE* f = fopen(in(text), "w");
        CHECK(f != NULL);
        if (f) CHECK(fprintf(f, "number %d\n", i) > 0 && fclose(f) == 0);
    }
    CHECK(rmdir(in("sub")) == -1 && errno == ENOTEMPTY && unlink(in("sub")) == -1 && errno == EPERM);
    DIR* d = opendir(in("sub"));
    CHECK(d != NULL);
    int seen = 0, dots = 0, bad = 0;
    struct dirent* e;
    while (d && (e = readdir(d))) {
        if (e->d_name[0] == '.') ++dots;
        else if (strncmp(e->d_name, "file-", 5) == 0 && e->d_namlen == 7 && e->d_type == 8) seen |= 1 << strtol(e->d_name + 5, NULL, 10);
        else ++bad;
    }
    CHECK(d && closedir(d) == 0 && seen == (1 << 20) - 1 && dots == 2 && bad == 0);
    FILE* f = fopen(in("sub/file-07"), "r+");
    int n = 0;
    CHECK(f && fscanf(f, "number %d", &n) == 1 && n == 7);
    CHECK(f && fseek(f, 0, SEEK_END) == 0 && ftell(f) == 9 && fwrite("more\n", 1, 5, f) == 5);
    CHECK(f && fseek(f, 0, SEEK_SET) == 0 && fgets(text, sizeof(text), f) && strcmp(text, "number 7\n") == 0 && fgets(text, sizeof(text), f) && strcmp(text, "more\n") == 0);
    CHECK(f && !fgets(text, sizeof(text), f) && fclose(f) == 0);
    char here[1024];
    CHECK(getcwd(here, sizeof(here)) != NULL);
    CHECK(chdir(in("sub")) == 0 && access("file-03", 0) == 0 && chdir(here) == 0);
    char full[1024], again[1100];
    snprintf(again, sizeof(again), "%s/sub/../sub/./file-04", g_folder);
    CHECK(realpath(again, full) && strcmp(strrchr(full, '/'), "/file-04") == 0 && !strstr(full, ".."));
    char* made = NULL;
    size_t length = 0;
    FILE* m = open_memstream(&made, &length);
    for (int i = 0; i < 1000; ++i) fprintf(m, "%d,", i);
    CHECK(fclose(m) == 0 && length == 3890 && strlen(made) == 3890 && strcmp(made + 3886, "999,") == 0);
    free(made);
    fd = open(in("map"), O_RDWR | O_CREAT, 0600);
    CHECK(write(fd, "mapped contents", 15) == 15);
    char* p = mmap(NULL, 4096, PROT_READ, MAP_PRIVATE, fd, 0);
    CHECK(p != (char*)-1 && memcmp(p, "mapped contents", 15) == 0 && p[20] == 0 && munmap(p, 4096) == 0);
    close(fd);
    unsigned total = 0;
    char* big = malloc(3000000);
    for (int i = 0; i < 3000000; ++i) big[i] = (char)(i * 7 + i / 999);
    f = fopen(in("big"), "w");
    CHECK(f && fwrite(big, 1000, 3000, f) == 3000 && fclose(f) == 0);
    memset(big, 0, 3000000);
    f = fopen(in("big"), "r");
    CHECK(f && fread(big, 1, 3000000, f) == 3000000 && fgetc(f) == -1 && fclose(f) == 0);
    for (int i = 0; i < 3000000; ++i) total += (unsigned char)big[i] != (unsigned char)(i * 7 + i / 999);
    CHECK(total == 0);
    free(big);
}

static void* sleeper(void* at);
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_more = PTHREAD_COND_INITIALIZER, g_room = PTHREAD_COND_INITIALIZER;
static pthread_rwlock_t g_shared = PTHREAD_RWLOCK_INITIALIZER;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static pthread_key_t g_key;
static int g_queue[8], g_in, g_out, g_ended, g_onces;
static long g_total, g_pair[2];
static __thread int t_number = 5;
static __thread long t_big[600];

static void once(void) { ++g_onces; }
static void key_end(void* value) { __atomic_add_fetch(&g_ended, *(int*)value, __ATOMIC_SEQ_CST); free(value); }

static void* adder(void* at) {
    long n = (long)at;
    pthread_once(&g_once, once);
    int* kept = malloc(sizeof(int));
    *kept = 1;
    pthread_setspecific(g_key, kept);
    t_number += (int)n;
    t_big[599] = n;
    for (int i = 0; i < 20000; ++i) {
        pthread_mutex_lock(&g_lock);
        ++g_total;
        pthread_mutex_unlock(&g_lock);
    }
    int own = extra_count();
    return (void*)(long)(t_number == 5 + n && t_big[599] == n && t_big[0] == 0 && own == 41 && *(int*)pthread_getspecific(g_key) == 1);
}
static void* producer(void* at) {
    for (long i = 1; i <= 5000; ++i) {
        pthread_mutex_lock(&g_lock);
        while (g_in - g_out == 8) pthread_cond_wait(&g_room, &g_lock);
        g_queue[g_in++ % 8] = (int)i;
        pthread_cond_signal(&g_more);
        pthread_mutex_unlock(&g_lock);
    }
    return at;
}
static void* consumer(void* at) {
    long sum = 0;
    (void)at;
    for (;;) {
        pthread_mutex_lock(&g_lock);
        while (g_in == g_out) pthread_cond_wait(&g_more, &g_lock);
        int v = g_queue[g_out % 8];
        if (v == -1) {
            pthread_mutex_unlock(&g_lock);
            return (void*)sum;
        }
        ++g_out;
        sum += v;
        pthread_cond_signal(&g_room);
        pthread_mutex_unlock(&g_lock);
    }
}
static void* sharer(void* at) {
    long bad = 0;
    for (int i = 0; i < 3000; ++i) {
        if (i % 8 == (long)at) {
            pthread_rwlock_wrlock(&g_shared);
            ++g_pair[0];
            ++g_pair[1];
        } else {
            pthread_rwlock_rdlock(&g_shared);
            bad += g_pair[0] != g_pair[1];
        }
        pthread_rwlock_unlock(&g_shared);
    }
    return (void*)bad;
}
static char g_order[8];
static void note_text(void* text) { strcat(g_order, text); }
static void* cleaner(void* at) {
    errno = 7;
    pthread_cleanup_push(note_text, "a");
    pthread_cleanup_push(note_text, "b");
    pthread_cleanup_push(note_text, "x");
    pthread_cleanup_pop(0);
    pthread_cleanup_push(note_text, "c");
    pthread_cleanup_pop(1);
    if (errno == 7) pthread_exit(at);
    pthread_cleanup_pop(0);
    pthread_cleanup_pop(0);
    return NULL;
}
static pthread_key_t g_again;
static int g_rounds;
static void again_end(void* value) {
    if (++g_rounds < 3) pthread_setspecific(g_again, value);
}
static void* again(void* at) {
    pthread_setspecific(g_again, at);
    return at;
}
static void* leaver(void* at) { pthread_exit((char*)at + 1); }
static void* quiet(void* at) {
    __atomic_add_fetch((int*)at, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

static void threads(void) {
    pthread_t t[8];
    void* r;
    CHECK(pthread_key_create(&g_key, key_end) == 0);
    int good = 0;
    for (long i = 0; i < 8; ++i) CHECK(pthread_create(&t[i], NULL, adder, (void*)i) == 0);
    for (int i = 0; i < 8; ++i) good += pthread_join(t[i], &r) == 0 && r == (void*)1;
    CHECK(good == 8 && g_total == 160000 && g_ended == 8 && g_onces == 1);
    CHECK(t_number == 5 && t_big[599] == 0);
    CHECK(pthread_create(&t[0], NULL, producer, NULL) == 0 && pthread_create(&t[1], NULL, consumer, NULL) == 0 && pthread_create(&t[2], NULL, consumer, NULL) == 0);
    pthread_join(t[0], NULL);
    pthread_mutex_lock(&g_lock);
    while (g_in != g_out) {
        pthread_mutex_unlock(&g_lock);
        usleep(1000);
        pthread_mutex_lock(&g_lock);
    }
    g_queue[g_in++ % 8] = -1;
    pthread_cond_broadcast(&g_more);
    pthread_mutex_unlock(&g_lock);
    long sum = 0;
    for (int i = 1; i < 3; ++i) {
        pthread_join(t[i], &r);
        sum += (long)r;
    }
    CHECK(sum == 5000L * 5001 / 2);
    long bad = 0;
    for (long i = 0; i < 4; ++i) pthread_create(&t[i], NULL, sharer, (void*)i);
    for (int i = 0; i < 4; ++i) {
        pthread_join(t[i], &r);
        bad += (long)r;
    }
    CHECK(bad == 0 && g_pair[0] == 1500 && g_pair[1] == 1500);
    CHECK(pthread_create(&t[0], NULL, leaver, (void*)41) == 0 && pthread_join(t[0], &r) == 0 && r == (void*)42);
    CHECK(pthread_create(&t[0], NULL, cleaner, (void*)6) == 0 && pthread_join(t[0], &r) == 0 && r == (void*)6 && strcmp(g_order, "cba") == 0);
    CHECK(pthread_key_create(&g_again, again_end) == 0 && pthread_create(&t[0], NULL, again, (void*)8) == 0 && pthread_join(t[0], &r) == 0 && r == (void*)8 && g_rounds == 3);
    CHECK(pthread_create(&t[0], NULL, sleeper, NULL) == 0 && pthread_detach(t[0]) == 0 && pthread_detach(t[0]) == EINVAL && pthread_join(t[0], &r) == EINVAL);
    pthread_mutexattr_t kind;
    pthread_mutex_t m;
    pthread_mutexattr_init(&kind);
    pthread_mutexattr_settype(&kind, PTHREAD_MUTEX_RECURSIVE);
    CHECK(pthread_mutex_init(&m, &kind) == 0 && pthread_mutex_lock(&m) == 0 && pthread_mutex_lock(&m) == 0 && pthread_mutex_unlock(&m) == 0 && pthread_mutex_unlock(&m) == 0 && pthread_mutex_destroy(&m) == 0);
    pthread_mutexattr_settype(&kind, PTHREAD_MUTEX_ERRORCHECK);
    CHECK(pthread_mutex_init(&m, &kind) == 0 && pthread_mutex_lock(&m) == 0 && pthread_mutex_lock(&m) == EDEADLK && pthread_mutex_trylock(&m) == EBUSY && pthread_mutex_unlock(&m) == 0);
    struct timeval now;
    gettimeofday(&now, NULL);
    struct timespec until = { now.tv_sec, now.tv_usec * 1000 + 30000000L };
    if (until.tv_nsec >= 1000000000) until = (struct timespec){ until.tv_sec + 1, until.tv_nsec - 1000000000 };
    pthread_cond_t never;
    pthread_cond_init(&never, NULL);
    pthread_mutex_lock(&g_lock);
    CHECK(pthread_cond_timedwait(&never, &g_lock, &until) == ETIMEDOUT);
    pthread_mutex_unlock(&g_lock);
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&a, 65536);
    int done = 0, started = 0;
    for (int i = 0; i < 60; ++i) {
        if (pthread_create(&t[0], &a, quiet, &done) == 0) ++started;
        else usleep(2000);
        if (i % 10 == 9) usleep(5000);
    }
    for (int i = 0; i < 2000 && __atomic_load_n(&done, __ATOMIC_SEQ_CST) != started; ++i) usleep(1000);
    CHECK(started >= 50 && done == started);
}

static volatile int g_signals, g_last, g_code;
static void* volatile g_address;
static sigjmp_buf g_back;
static void on_plain(int s) {
    ++g_signals;
    g_last = s;
    errno = 99;
}
static void on_illegal(int s, siginfo_t* info, void* context) {
    struct ucontext* c = context;
    g_last = s;
    g_address = info->si_addr;
    c->uc_mcontext->rip += 2;
    c->uc_mcontext->rax = 77;
}
static void on_fault(int s, siginfo_t* info, void* context) {
    (void)context;
    g_last = s;
    g_address = info->si_addr;
    g_code = info->si_code;
    siglongjmp(g_back, 3);
}
static void* sleeper(void* at) {
    struct timespec t = { 5, 0 };
    (void)at;
    return (void*)(long)(nanosleep(&t, NULL) == -1 && errno == EINTR);
}

static void signals(void) {
    struct sigaction a = { .sa_handler = on_plain }, old;
    CHECK(sigaction(SIGUSR1, &a, NULL) == 0 && raise(SIGUSR1) == 0 && g_signals == 1 && g_last == SIGUSR1);
    CHECK(kill(getpid(), SIGUSR1) == 0 && g_signals == 2);
    sigset_t block = 1u << (SIGUSR1 - 1), before, waiting;
    CHECK(sigprocmask(SIG_BLOCK, &block, &before) == 0 && raise(SIGUSR1) == 0 && g_signals == 2 && sigpending(&waiting) == 0 && (waiting & block));
    CHECK(sigprocmask(SIG_SETMASK, &before, NULL) == 0 && g_signals == 3);
    CHECK(sigaction(SIGUSR1, NULL, &old) == 0 && old.sa_handler == on_plain);
    a = (struct sigaction){ .sa_sigaction = on_fault, .sa_flags = SA_SIGINFO };
    CHECK(sigaction(SIGSEGV, &a, NULL) == 0 && sigaction(SIGBUS, &a, NULL) == 0);
    for (int i = 0; i < 3; ++i) {
        int r = sigsetjmp(g_back, 1);
        if (r == 0) *(volatile int*)0x1238 = 1;
        CHECK(r == 3 && (g_last == SIGSEGV || g_last == SIGBUS) && g_address == (void*)0x1238);
        g_address = NULL;
    }
    errno = 5;
    CHECK(raise(SIGUSR1) == 0 && errno == 5 && g_signals == 4);
    a = (struct sigaction){ .sa_sigaction = on_illegal, .sa_flags = SA_SIGINFO | SA_RESETHAND };
    CHECK(sigaction(SIGILL, &a, NULL) == 0);
    long v77 = 0;
    __asm__ volatile("ud2" : "+a"(v77) : : "memory");
    CHECK(v77 == 77 && g_last == SIGILL && g_address != NULL);
    CHECK(sigaction(SIGILL, NULL, &old) == 0 && old.sa_handler == NULL);
    pthread_t t;
    void* r = NULL;
    CHECK(pthread_create(&t, NULL, sleeper, NULL) == 0);
    usleep(30000);
    int sent = g_signals;
    CHECK(pthread_kill(t, SIGUSR1) == 0 && pthread_join(t, &r) == 0 && r == (void*)1 && g_signals == sent + 1);
    jmp_buf j;
    volatile int count = 0;
    double held = 1.5;
    int v = setjmp(j);
    ++count;
    if (count < 5) longjmp(j, count == 1 ? 0 : count);
    CHECK(count == 5 && v == 4 && held == 1.5);
}

static int (*const g_fixed[2])(const char*, const char*) = { strcmp, strcmp };
#ifdef OLD
#define POKE_STATUS status == 33 << 8 || (status & 0x7F) == SIGSEGV
#else
#define POKE_STATUS (status & 0x7F) == SIGSEGV || (status & 0x7F) == SIGBUS
#endif

static int run(char* const* argv, const char* output, int* pid) {
    posix_spawn_file_actions_t f;
    posix_spawn_file_actions_init(&f);
    if (output) posix_spawn_file_actions_addopen(&f, 1, output, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    int e = posix_spawn(pid, argv[0], &f, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&f);
    return e;
}

static char g_order[8];
static void add_order(char c) {
    size_t n = strlen(g_order);
    if (n + 1 < sizeof(g_order)) g_order[n] = c, g_order[n + 1] = 0;
}
static void fork_before(void) { add_order('b'); }
static void fork_parent(void) { add_order('p'); }
static void fork_child(void) { add_order('c'); }
static void fork_first(void) {
    g_order[0] = 0;
    add_order('f');
}
static void* doubled(void* at) { return (void*)((long)at * 2); }
static volatile int g_busy;
static void* allocates(void* at) {
    while (g_busy) {
        char* p = malloc(300);
        snprintf(p, 300, "%d", 5);
        free(p);
    }
    return at;
}
static void* forks_often(void* at) {
    (void)at;
    for (int i = 0; i < 12; ++i) {
        int status = 0, pid = fork();
        if (pid == 0) {
            char* p = malloc(5000);
            if (p) snprintf(p, 5000, "%d", i);
            printf("%s", "");
            _exit(p ? i : 99);
        }
        if (pid < 0 || waitpid(pid, &status, 0) != pid || status != i << 8) return NULL;
    }
    return (void*)1;
}

static void processes(void) {
    int pid = 0, status = 0;
    char text[256] = { 0 };
    char* argv[] = { g_self, "child", "one two", "", NULL };
    CHECK(run(argv, in("child.txt"), &pid) == 0 && pid > 0 && waitpid(pid, &status, 0) == pid && status == 21 << 8);
    FILE* f = fopen(in("child.txt"), "r");
    CHECK(f && fgets(text, sizeof(text), f) && strcmp(text, "child 4 [one two] []\n") == 0);
    if (f) fclose(f);
    char* gone[] = { "/no/such/program", NULL };
    CHECK(run(gone, NULL, &pid) == ENOENT);
    char* killed[] = { g_self, "abort", NULL };
    CHECK(run(killed, NULL, &pid) == 0 && waitpid(pid, &status, 0) == pid && (status & 0x7F) == SIGABRT);
    char* stuck[] = { g_self, "sleep", NULL };
    CHECK(run(stuck, NULL, &pid) == 0 && waitpid(pid, &status, 1) == 0 && kill(pid, SIGTERM) == 0 && waitpid(pid, &status, 0) == pid && (status & 0x7F) == SIGTERM);
    CHECK(run(stuck, NULL, &pid) == 0 && kill(pid, SIGUSR1) == 0 && waitpid(pid, &status, 0) == pid && (status & 0x7F) == SIGUSR1);
    char* poke[] = { g_self, "poke", NULL };
    CHECK(run(poke, NULL, &pid) == 0 && waitpid(pid, &status, 0) == pid && (POKE_STATUS));
    int ends[2];
    CHECK(pipe(ends) == 0);
    posix_spawn_file_actions_t a;
    posix_spawn_file_actions_init(&a);
    posix_spawn_file_actions_adddup2(&a, ends[1], 1);
    posix_spawn_file_actions_addclose(&a, ends[0]);
    posix_spawn_file_actions_addclose(&a, ends[1]);
    CHECK(posix_spawn(&pid, g_self, &a, NULL, argv, environ) == 0);
    close(ends[1]);
    memset(text, 0, sizeof(text));
    size_t have = 0;
    for (ssize_t n; (n = read(ends[0], text + have, sizeof(text) - 1 - have)) > 0;) have += (size_t)n;
    CHECK(strcmp(text, "child 4 [one two] []\n") == 0 && waitpid(pid, &status, 0) == pid && close(ends[0]) == 0);
    CHECK(waitpid(-1, &status, 0) == -1 && errno == 10);
    CHECK(pthread_atfork(fork_before, fork_parent, fork_child) == 0 && pthread_atfork(fork_first, NULL, NULL) == 0);
    int me = getpid(), kept = 5;
    CHECK(pipe(ends) == 0);
    pid = fork();
    if (pid == 0) {
        int good = getpid() != me && getppid() == me && strcmp(g_order, "fbc") == 0 && kept == 5;
        kept = 6;
        pthread_t t;
        void* r = NULL;
        good = good && pthread_create(&t, NULL, doubled, (void*)21) == 0 && pthread_join(t, &r) == 0 && r == (void*)42;
        char* room = malloc(100000);
        good = good && room != NULL && write(ends[1], good ? "good" : "bad!", 4) == 4;
        free(room);
        _exit(good ? 9 : 1);
    }
    CHECK(pid > 0 && strcmp(g_order, "fbp") == 0);
    CHECK(read(ends[0], text, 4) == 4 && memcmp(text, "good", 4) == 0 && waitpid(pid, &status, 0) == pid && status == 9 << 8 && kept == 5);
    close(ends[0]);
    close(ends[1]);
    pthread_t busy[2];
    void* fine = NULL;
    g_busy = 1;
    CHECK(pthread_create(&busy[0], NULL, allocates, NULL) == 0 && pthread_create(&busy[1], NULL, allocates, NULL) == 0);
    pthread_t forker;
    CHECK(pthread_create(&forker, NULL, forks_often, NULL) == 0 && pthread_join(forker, &fine) == 0 && fine == (void*)1);
    g_busy = 0;
    pthread_join(busy[0], NULL);
    pthread_join(busy[1], NULL);
    const int line = socket(2, 1, 0);
    CHECK(line >= 0 && close(line) == 0);
}

static void* ringer(void* at) {
    struct kevent k = { 9, EVFILT_USER, 0, NOTE_TRIGGER, 0, NULL };
    usleep(20000);
    kevent((int)(long)at, &k, 1, NULL, 0, NULL);
    return NULL;
}

static void events(void) {
    int ends[2], q = kqueue();
    CHECK(q >= 0 && pipe(ends) == 0);
    struct kevent add[2] = { { (uint64_t)ends[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0, (void*)77 }, { 9, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, (void*)88 } }, got[4];
    struct timespec none = { 0, 0 }, some = { 3, 0 };
    CHECK(kevent(q, add, 2, NULL, 0, NULL) == 0 && kevent(q, NULL, 0, got, 4, &none) == 0);
    CHECK(write(ends[1], "abc", 3) == 3 && kevent(q, NULL, 0, got, 4, &some) == 1 && got[0].ident == (uint64_t)ends[0] && got[0].filter == EVFILT_READ && got[0].data == 3 && got[0].udata == (void*)77);
    CHECK(kevent(q, NULL, 0, got, 4, &none) == 0);
    pthread_t t;
    pthread_create(&t, NULL, ringer, (void*)(long)q);
    CHECK(kevent(q, NULL, 0, got, 4, &some) == 1 && got[0].filter == EVFILT_USER && got[0].ident == 9 && got[0].udata == (void*)88);
    pthread_join(t, NULL);
    struct pollfd p = { ends[0], 1, 0 };
    CHECK(poll(&p, 1, 0) == 1 && (p.revents & 1));
    char text[8];
    CHECK(read(ends[0], text, 8) == 3 && poll(&p, 1, 0) == 0);
    close(ends[1]);
    CHECK(kevent(q, NULL, 0, got, 4, &some) == 1 && (got[0].flags & EV_EOF));
    close(ends[0]);
    close(q);
}

static void libraries(void) {
    CHECK(extra_started() == 7 && extra_add(2, 3) == 5 && extra_value == 1234 && extra_pointer == &extra_value);
    CHECK(strcmp(extra_text(), "from the library") == 0 && strcmp(extra_chosen(), "program") == 0);
    CHECK(extra_absent == NULL && base_value() == 555);
    void* h = dlopen("@executable_path/plugin.dylib", 2);
    if (!h) printf("dlopen: %s\n", dlerror());
    int (*plugin)(int) = h ? (int (*)(int))dlsym(h, "plugin_run") : NULL;
    CHECK(plugin && plugin(1) == 102 && plugin(1) == 103);
    CHECK(h && !dlsym(h, "nothing_here") && strstr(dlerror(), "nothing_here") && !dlerror() && dlclose(h) == 0);
    CHECK(!dlopen("no-such-library.dylib", 2) && strstr(dlerror(), "no-such-library"));
    CHECK(dlsym((void*)-2, "strlen") == (void*)strlen);
    char path[1024];
    uint32_t room = sizeof(path);
    CHECK(_NSGetExecutablePath(path, &room) == 0 && access(path, 0) == 0);
}

static int by_text(const void* a, const void* b) { return strcmp(*(const char* const*)a, *(const char* const*)b); }

static void others(void) {
    const char* words[] = { "pear", "apple", "fig", "banana", "kiwi" };
    qsort(words, 5, sizeof(words[0]), by_text);
    CHECK(strcmp(words[0], "apple") == 0 && strcmp(words[4], "pear") == 0);
    char text[200];
    snprintf(text, sizeof(text), "%.3f %5d|%-5s|%x %lld %g", 3.14159, 42, "ab", 255, 1LL << 40, 1e100);
    CHECK(strcmp(text, "3.142    42|ab   |ff 1099511627776 1e+100") == 0);
    CHECK(strtod("0.1", NULL) == 0.1 && sin(1) > 0.8414 && sin(1) < 0.8415 && pow(2, 10) == 1024 && floor(-1.5) == -2);
    time_t t = 1766534400;
    CHECK(strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", gmtime(&t)) == 19 && strcmp(text, "2025-12-24 00:00:00") == 0);
    CHECK(time(NULL) > 1700000000);
    uint32_t base[2];
    uint64_t start = mach_absolute_time();
    usleep(10000);
    uint64_t spent = mach_absolute_time() - start;
    CHECK(mach_timebase_info(base) == 0 && spent * base[0] / base[1] >= 10000000 && spent * base[0] / base[1] < 5000000000);
    CHECK(setenv("A_NAME", "value", 1) == 0 && strcmp(getenv("A_NAME"), "value") == 0);
    CHECK(strcmp(strerror(ENOENT), "No such file or directory") == 0 && strcmp(strerror(EAGAIN), "Resource temporarily unavailable") == 0);
    int cores = 0;
    size_t bytes = sizeof(cores);
    CHECK(sysctlbyname("hw.ncpu", &cores, &bytes, NULL, 0) == 0 && cores >= 1 && cores == sysconf(58));
    CHECK(sysconf(29) == 4096);
    char* p = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    CHECK(p != (char*)-1 && p[65535] == 0 && mprotect(p, 4096, PROT_READ) == 0 && munmap(p, 65536) == 0);
}

static int clear(const char* folder) {
    DIR* d = opendir(folder);
    if (!d) return 0;
    struct dirent* e;
    int fine = 1;
    while ((e = readdir(d))) {
        char path[1024];
        struct stat st;
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        snprintf(path, sizeof(path), "%s/%s", folder, e->d_name);
        fine = lstat(path, &st) == 0 && ((st.st_mode & 0170000) == 0040000 ? clear(path) : unlink(path) == 0) && fine;
    }
    return closedir(d) == 0 && rmdir(folder) == 0 && fine;
}

static void at_end(void) { printf("the end handler ran\n"); }

int main(int argc, char** argv) {
    uint32_t room = sizeof(g_self);
    _NSGetExecutablePath(g_self, &room);
    if (argc > 1 && strcmp(argv[1], "child") == 0) {
        printf("child %d", argc);
        for (int i = 2; i < argc; ++i) printf(" [%s]", argv[i]);
        printf("\n");
        return 21;
    }
    if (argc > 1 && strcmp(argv[1], "abort") == 0) abort();
    if (argc > 1 && strcmp(argv[1], "poke") == 0) {
        void* volatile* to = (void* volatile*)&g_fixed[argc - 1];
        *to = NULL;
        return 33;
    }
    if (argc > 1 && strcmp(argv[1], "sleep") == 0) {
        usleep(20000000);
        return 0;
    }
    const char* base = getenv("TMPDIR");
    char here[512];
    if (!base && !getcwd(here, sizeof(here))) return 2;
    snprintf(g_folder, sizeof(g_folder), "%s/macho-XXXXXX", base ? base : here);
    if (!mkdtemp(g_folder)) {
        printf("no folder for the tests: %s\n", strerror(errno));
        return 2;
    }
    static const struct {
        const char* name;
        void (*run)(void);
    } parts[] = { { "files", files }, { "threads", threads }, { "signals", signals }, { "processes", processes }, { "events", events }, { "libraries", libraries }, { "others", others } };
    for (unsigned i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) {
        if (argc > 1 && strcmp(argv[1], parts[i].name) != 0) continue;
        int before = g_checks, bad = g_failed;
        parts[i].run();
        printf("%s: %d checks, %d failed\n", parts[i].name, g_checks - before, g_failed - bad);
        fflush(stdout);
    }
    CHECK(clear(g_folder));
    atexit(at_end);
    printf("macOS suite: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}
