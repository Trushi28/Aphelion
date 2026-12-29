#include "../userland/pehost/call.hpp"
#include "../userland/pehost/host.hpp"
#include "../userland/pehost/tables.hpp"
#include "pehost_stage.hpp"

#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <asm/ldt.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

static_assert(sizeof(void*) == 4);

extern "C" int strcmp(const char*, const char*);

namespace {

constexpr u64 PAGE = pehost::PAGE;
constexpr u32 HOST_LOW = 0x60000000u, HOST_HIGH = 0x7A000000u;

pthread_mutex_t g_map_lock = PTHREAD_MUTEX_INITIALIZER;
const char* g_dlls = nullptr;
const char* g_work = nullptr;
const char* g_stage = nullptr;
bool g_faults = false;

int protection(u32 prot) { return (prot & 1 ? PROT_READ : 0) | (prot & 2 ? PROT_WRITE : 0) | (prot & 4 ? PROT_EXEC : 0); }

u8* map_at(u32 at, u64 bytes, int prot) {
    void* p = mmap(reinterpret_cast<void*>(at), bytes, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) return nullptr;
    if (p != reinterpret_cast<void*>(at)) {
        munmap(p, bytes);
        return nullptr;
    }
    return static_cast<u8*>(p);
}

u8* reserve(u64 bytes) {
    static u32 next = HOST_LOW;
    pthread_mutex_lock(&g_map_lock);
    u8* got = nullptr;
    const u32 room = static_cast<u32>((bytes + 0xFFFF) & ~0xFFFFull);
    for (u32 turn = 0; turn < 4096 && !got; ++turn) {
        if (room > HOST_HIGH - next) next = HOST_LOW;
        got = map_at(next, bytes, PROT_READ | PROT_WRITE);
        next += room;
    }
    pthread_mutex_unlock(&g_map_lock);
    return got;
}

bool protect(u8* at, u64 bytes, u32 prot) { return mprotect(at, bytes, protection(prot)) == 0; }
void unmap(u8* at, u64 bytes) { munmap(at, (bytes + PAGE - 1) & ~(PAGE - 1)); }

void exit_process(u32 code) {
    if (g_stage) stage::finish();
    fflush(stdout);
    fprintf(stderr, "exit status %d\n", static_cast<i32>(code));
    _exit(static_cast<int>(code & 0xFF));
}

i64 write_console(u32 stream, const void* data, u32 length) { return write(stream == 2 ? 2 : 1, data, length); }

void sleep_ms(u32 ms) {
    if (ms == 0) {
        sched_yield();
        return;
    }
    timespec t{ static_cast<time_t>(ms / 1000), static_cast<long>(ms % 1000 * 1000000) };
    nanosleep(&t, nullptr);
}

struct File {
    bool there;
    bool directory;
    u64 size;
    u64 mtime_ms;
};

File look(int fd, const char* path) {
    struct statx st{};
    if (statx(fd, path, path[0] ? 0 : AT_EMPTY_PATH, STATX_BASIC_STATS, &st) != 0) return File{};
    return File{ true, S_ISDIR(st.stx_mode), st.stx_size, st.stx_mtime.tv_sec * 1000ull + st.stx_mtime.tv_nsec / 1000000 };
}

u8* whole_file(const char* path, u64* size) {
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return nullptr;
    const File f = look(fd, "");
    u8* p = !f.directory && f.size ? reserve(f.size) : nullptr;
    *size = f.size;
    for (u64 have = 0; p && have < f.size;) {
        const ssize_t n = read(fd, p + have, f.size - have);
        if (n <= 0) break;
        have += n;
    }
    close(fd);
    return p;
}

u8* read_file(const char* name, u64* size) {
    char path[512];
    if (!g_dlls) return nullptr;
    snprintf(path, sizeof(path), "%s/%s", g_dlls, name);
    return whole_file(path, size);
}

bool clock_now(pehost::Clock* out) {
    static u64 started = 0;
    timespec t{}, w{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    clock_gettime(CLOCK_REALTIME, &w);
    if (!started) started = w.tv_sec * 1000ull + w.tv_nsec / 1000000 - (t.tv_sec * 1000ull + t.tv_nsec / 1000000);
    out->counter = t.tv_sec * 10000000ull + t.tv_nsec / 100;
    out->frequency = 10000000;
    out->wall_ms = started + t.tv_sec * 1000ull + t.tv_nsec / 1000000;
    out->wall_valid = true;
    out->cores = 4;
    out->uptime_ms = t.tv_sec * 1000ull + t.tv_nsec / 1000000;
    return true;
}

i64 file_open(const char* name, u64* size) {
    char path[512];
    if (!g_dlls) return -1;
    snprintf(path, sizeof(path), "%s/%s", g_dlls, name);
    const int fd = open(path, O_RDONLY);
    *size = fd >= 0 ? look(fd, "").size : 0;
    return fd;
}
i64 file_read(i64 fd, u64 offset, void* to, u64 n) { return pread64(static_cast<int>(fd), to, n, offset); }
void file_close(i64 fd) { close(static_cast<int>(fd)); }

i64 read_stdin(void* to, u32 n) { return read(0, to, n); }

i32 futex_wait(volatile u32* word, u32 expected, u64 ms) {
    timespec t{ static_cast<time_t>(ms / 1000), static_cast<long>(ms % 1000 * 1000000) };
    return syscall(SYS_futex, word, FUTEX_WAIT, expected, ms == ~0ull ? nullptr : &t) < 0 && errno == ETIMEDOUT ? 1 : 0;
}
void futex_wake(volatile u32* word) { syscall(SYS_futex, word, FUTEX_WAKE, 0x7FFFFFFF); }

void on_fault(int, siginfo_t*, void* raw) {
    ucontext_t* u = static_cast<ucontext_t*>(raw);
    greg_t* g = u->uc_mcontext.gregs;
    trapabi::Record t{};
    t.kind = trapabi::KIND_FAULT;
    t.code = userabi::SELECTOR_USER_CODE32;
    t.vector = static_cast<u32>(g[REG_TRAPNO]);
    t.error = static_cast<u32>(g[REG_ERR]);
    t.address = static_cast<u32>(u->uc_mcontext.cr2);
    if (t.vector == 3) g[REG_EIP] -= 1;
    t.rax = static_cast<u32>(g[REG_EAX]), t.rbx = static_cast<u32>(g[REG_EBX]), t.rcx = static_cast<u32>(g[REG_ECX]), t.rdx = static_cast<u32>(g[REG_EDX]);
    t.rsi = static_cast<u32>(g[REG_ESI]), t.rdi = static_cast<u32>(g[REG_EDI]), t.rbp = static_cast<u32>(g[REG_EBP]);
    t.rip = static_cast<u32>(g[REG_EIP]), t.rflags = static_cast<u32>(g[REG_EFL]), t.rsp = static_cast<u32>(g[REG_ESP]);
    if (g_faults) {
        const u32* sp = reinterpret_cast<const u32*>(g[REG_ESP]);
        fprintf(stderr, "fault %u at %08x address %08x eax %08x ebx %08x ecx %08x edx %08x esi %08x edi %08x ebp %08x esp %08x:", static_cast<u32>(t.vector), static_cast<u32>(t.rip),
                static_cast<u32>(t.address), static_cast<u32>(t.rax), static_cast<u32>(t.rbx), static_cast<u32>(t.rcx), static_cast<u32>(t.rdx), static_cast<u32>(t.rsi),
                static_cast<u32>(t.rdi), static_cast<u32>(t.rbp), static_cast<u32>(t.rsp));
        for (u32 i = 0; i < 12; ++i) fprintf(stderr, " %08x", sp[i]);
        fprintf(stderr, "\n");
    }
    if (pehost::seh::settle_memory(t, pehost::sync::teb_now())) return;
    u64 rsp = 0;
    const char* why = "";
    u32 code = 0;
    const u8* legacy = reinterpret_cast<const u8*>(u->uc_mcontext.fpregs);
    if (!pehost::seh::prepare_fault(t, legacy + 112, pehost::sync::teb_now(), &rsp, &why, &code)) pehost::detail::stop(why, code);
    g[REG_EIP] = reinterpret_cast<greg_t>(pehost_fault_entry);
    g[REG_ESP] = static_cast<greg_t>(rsp);
    g[REG_EFL] &= ~0x500;
}

void arm() {
    constexpr usize BYTES = 0x20000;
    static u8 areas[pehost::sync::MAX_SLOTS + 1][BYTES];
    static volatile u32 used = 0;
    const u32 mine = __atomic_fetch_add(&used, 1, __ATOMIC_SEQ_CST);
    if (mine > pehost::sync::MAX_SLOTS) return;
    stack_t alternate{};
    alternate.ss_sp = areas[mine];
    alternate.ss_size = BYTES;
    sigaltstack(&alternate, nullptr);
    struct sigaction action{};
    action.sa_sigaction = &on_fault;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    static const int signals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP };
    for (int sig : signals) sigaction(sig, &action, nullptr);
}

bool set_teb(void* teb) {
    static __thread int entry = -1;
    user_desc d{};
    d.entry_number = entry;
    d.base_addr = reinterpret_cast<unsigned>(teb);
    d.limit = 0xFFFFF;
    d.seg_32bit = 1;
    d.limit_in_pages = 1;
    d.useable = 1;
    if (syscall(SYS_set_thread_area, &d) != 0) return false;
    entry = d.entry_number;
    asm volatile("movw %w0, %%fs" : : "r"(entry * 8 + 3));
    return true;
}

struct Launch {
    void (*entry)(u64);
    u64 argument;
};

void* trampoline(void* raw) {
    const Launch launch = *static_cast<Launch*>(raw);
    delete static_cast<Launch*>(raw);
    arm();
    launch.entry(launch.argument);
    return nullptr;
}

bool spawn(void (*entry)(u64), u64 argument, u8*) {
    Launch* launch = new Launch{ entry, argument };
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    const pehost::sync::Slot& slot = pehost::sync::g_sync.slots[argument < pehost::sync::MAX_SLOTS ? argument : 0];
    if (slot.stack) pthread_attr_setstack(&attr, slot.stack, slot.stack_bytes);
    const int r = pthread_create(&thread, &attr, &trampoline, launch);
    pthread_attr_destroy(&attr);
    if (r != 0) delete launch;
    return r == 0;
}

i64 refusal() {
    switch (errno) {
        case ENOENT: return pehost::FS_NOT_FOUND;
        case EEXIST: return pehost::FS_EXISTS;
        case EACCES: case EPERM: return pehost::FS_DENIED;
        case ENOTDIR: case EISDIR: return pehost::FS_WRONG_TYPE;
        case ENOTEMPTY: return pehost::FS_NOT_EMPTY;
        case ENOSPC: return pehost::FS_NO_SPACE;
        default: return pehost::FS_FAILED;
    }
}

const char* inside(const char* path, char* room) {
    snprintf(room, 1024, "%s/%s", g_work, path);
    return room;
}

void tell(const File& f, pehost::FsInfo* info) {
    info->size = f.size;
    info->mtime_ms = f.mtime_ms;
    info->kind = f.directory ? pehost::FS_DIRECTORY : pehost::FS_FILE;
    info->reserved = 0;
}

i64 fs_stat(i64 fd, pehost::FsInfo* info) {
    const File f = look(static_cast<int>(fd), "");
    if (!f.there) return refusal();
    tell(f, info);
    return 0;
}

i64 adopt(int fd, pehost::FsInfo* info) { return fd < 0 ? refusal() : fs_stat(fd, info) == 0 ? fd : pehost::FS_FAILED; }

i64 fs_open(const char* path, u32 want, pehost::FsInfo* info) {
    char room[1024];
    const File f = look(AT_FDCWD, inside(path, room));
    if (!f.there) return refusal();
    if (f.directory) return adopt(open(room, O_RDONLY | O_DIRECTORY), info);
    return adopt(open(room, want & pehost::FS_WANT_WRITE ? O_RDWR : O_RDONLY), info);
}

constexpr int WRITTEN = 64;
char g_written[WRITTEN][256];

i64 fs_create(const char* path, u32 directory, u32, pehost::FsInfo* info) {
    char room[1024];
    inside(path, room);
    if (directory) return mkdir(room, 0755) == 0 ? 0 : refusal();
    const i64 fd = adopt(open(room, O_RDWR | O_CREAT | O_EXCL, 0644), info);
    if (fd >= 0 && fd < WRITTEN) snprintf(g_written[fd], sizeof(g_written[fd]), "%s", path);
    return fd;
}

void fs_close(i64 fd) {
    if (fd >= 0 && fd < WRITTEN) g_written[fd][0] = 0;
    close(static_cast<int>(fd));
}

i64 fs_write(i64 fd, u64 offset, const void* from, u64 n) {
    if (offset == pehost::FS_AT_END) offset = look(static_cast<int>(fd), "").size;
    return pwrite64(static_cast<int>(fd), from, n, offset);
}
i64 fs_resize(i64 fd, u64 size) { return ftruncate64(static_cast<int>(fd), size) == 0 ? 0 : refusal(); }

i64 fs_remove(const char* path, u32 directory) {
    char room[1024];
    return (directory ? rmdir(inside(path, room)) : unlink(inside(path, room))) == 0 ? 0 : refusal();
}

i64 fs_rename(const char* from, const char* to, u32 replace) {
    char a[1024], b[1024];
    for (const char* busy : g_written)
        if (!strcmp(busy, from)) return pehost::FS_BUSY;
    inside(from, a);
    inside(to, b);
    if (!replace && access(b, F_OK) == 0) return pehost::FS_EXISTS;
    return rename(a, b) == 0 ? 0 : refusal();
}

i32 fs_entry(i64 fd, u64 index, char* name, u32 capacity, pehost::FsInfo* info) {
    DIR* d = fdopendir(openat(static_cast<int>(fd), ".", O_RDONLY | O_DIRECTORY));
    if (!d) return -1;
    i32 answer = 1;
    for (dirent* e; (e = readdir(d));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (index--) continue;
        tell(look(static_cast<int>(fd), e->d_name), info);
        snprintf(name, capacity, "%s", e->d_name);
        answer = 0;
        break;
    }
    closedir(d);
    return answer;
}

i32 dir_entry(u64 index, char* name, u32 capacity, u64* size, u64* mtime_ms, bool* directory) {
    const int fd = g_dlls ? open(g_dlls, O_RDONLY | O_DIRECTORY) : -1;
    if (fd < 0) return 0;
    pehost::FsInfo info{};
    const i32 r = fs_entry(fd, index, name, capacity, &info);
    close(fd);
    *size = info.size;
    *mtime_ms = info.mtime_ms;
    *directory = info.kind == pehost::FS_DIRECTORY;
    return r == 0;
}

i64 fs_set_time(i64 fd, u64 ms) {
    const timespec t[2] = { { static_cast<time_t>(ms / 1000), static_cast<long>(ms % 1000 * 1000000) }, { static_cast<time_t>(ms / 1000), static_cast<long>(ms % 1000 * 1000000) } };
    return futimens(static_cast<int>(fd), t) == 0 ? 0 : refusal();
}

bool place(u64 at, u64 bytes, u32 prot) { return map_at(static_cast<u32>(at), bytes, protection(prot)) != nullptr; }

bool share_create(u64 bytes, u64* share) {
    const int fd = memfd_create("pe", MFD_CLOEXEC);
    if (fd < 0 || ftruncate64(fd, bytes) != 0) return false;
    *share = fd;
    return true;
}
bool share_map(u64 share, u64 at, u64 offset, u64 bytes, u32 prot) {
    void* p = mmap64(reinterpret_cast<void*>(static_cast<u32>(at)), bytes, protection(prot), MAP_SHARED | MAP_FIXED_NOREPLACE, static_cast<int>(share), offset);
    return p == reinterpret_cast<void*>(static_cast<u32>(at));
}
void share_close(u64 share) { close(static_cast<int>(share)); }

struct Platform {
    u8* reserve(u64 bytes, bool) { return ::reserve(bytes); }
    u8* reserve_at(u64 at, u64 bytes) { return map_at(static_cast<u32>(at), bytes, PROT_READ | PROT_WRITE); }
    bool release(u8* at, u64 bytes) { return munmap(at, bytes) == 0; }
    bool protect(u8* at, u64 bytes, u32 prot) { return ::protect(at, bytes, prot); }
    bool set_teb(pehost::Teb* teb) { return ::set_teb(teb); }
    u64 thread_id() { return static_cast<u64>(syscall(SYS_gettid)); }
    void log(const char* text) { fprintf(stderr, "%s\n", text); }
    u64 call(void* function, u64 a, u64 b, u64 c, void* top) { return pehost_call3(function, a, b, c, top); }
};

i64 pipe_make(u64, u64* reader, u64* writer) {
    int two[2];
    if (pipe2(two, O_NONBLOCK) != 0) return -1;
    *reader = static_cast<u64>(two[0]);
    *writer = static_cast<u64>(two[1]);
    return 0;
}
i64 pipe_read(u64 h, void* to, u64 n) { return read(static_cast<int>(h), to, static_cast<size_t>(n)); }
i64 pipe_write(u64 h, const void* from, u64 n) { return write(static_cast<int>(h), from, static_cast<size_t>(n)); }
i64 io_wait(pehost::IoWait* e, u32 count, u64 ms) {
    pollfd list[pehost::IO_WAIT_MAX];
    for (u32 i = 0; i < count; ++i) list[i] = { static_cast<int>(e[i].handle), static_cast<short>((e[i].want & 1 ? POLLIN : 0) | (e[i].want & 2 ? POLLOUT : 0)), 0 };
    const int n = poll(list, count, ms > 0x7FFFFFFF ? -1 : static_cast<int>(ms));
    for (u32 i = 0; i < count; ++i) e[i].got = (list[i].revents & POLLIN ? 1u : 0u) | (list[i].revents & POLLOUT ? 2u : 0u) | (list[i].revents & (POLLHUP | POLLERR) ? 4u : 0u);
    return n < 0 ? 0 : n;
}

u8* stage_map(u64 bytes) {
    void* p = mmap(nullptr, static_cast<size_t>(bytes), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? nullptr : static_cast<u8*>(p);
}
u8* stage_load(const char* path, u64* bytes) {
    u8* text = whole_file(path, bytes);
    if (!text) return nullptr;
    u8* out = stage_map(*bytes + 1);
    if (out) __builtin_memcpy(out, text, static_cast<size_t>(*bytes));
    unmap(text, *bytes);
    return out;
}
bool stage_save(const char* path, const u8* head, u64 head_bytes, const u8* body, u64 body_bytes) {
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    const bool fine = fwrite(head, 1, static_cast<size_t>(head_bytes), f) == head_bytes && fwrite(body, 1, static_cast<size_t>(body_bytes), f) == body_bytes;
    return fclose(f) == 0 && fine;
}
u64 stage_now() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<u64>(t.tv_sec) * 1000 + static_cast<u64>(t.tv_nsec) / 1000000;
}
constexpr stage::Door STAGE_DOOR{ &stage_map, [](u8* at, u64 bytes) { munmap(at, static_cast<size_t>(bytes)); }, &stage_now, [] { usleep(1000); }, &stage_load, &stage_save,
                                  [](const char* text, u64 bytes) { (void)!write(1, text, static_cast<size_t>(bytes)); }, &exit_process };

pehost::Runtime g_runtime;
pehost::Prepared g_prepared;

void install(pehost::Runtime& r) {
    r.exit_process = &exit_process;
    r.write_console = &write_console;
    r.reserve = &reserve;
    r.protect = &protect;
    r.sleep_ms = &sleep_ms;
    r.read_file = &read_file;
    r.unmap = &unmap;
    r.clock = &clock_now;
    r.file_open = &file_open;
    r.file_read = &file_read;
    r.file_close = &file_close;
    r.dir_entry = &dir_entry;
    r.read_stdin = &read_stdin;
    r.futex_wait = &futex_wait;
    r.futex_wake = &futex_wake;
    r.spawn = &spawn;
    r.set_teb = &set_teb;
    if (g_work) {
        r.fs_open = &fs_open;
        r.fs_create = &fs_create;
        r.fs_read = &file_read;
        r.fs_write = &fs_write;
        r.fs_resize = &fs_resize;
        r.fs_close = &fs_close;
        r.fs_stat = &fs_stat;
        r.fs_remove = &fs_remove;
        r.fs_rename = &fs_rename;
        r.fs_entry = &fs_entry;
        r.fs_set_time = &fs_set_time;
    }
    r.place = &place;
    r.share_create = &share_create;
    r.share_map = &share_map;
    r.share_close = &share_close;
    r.memory_limit = 128ull << 20;
    if (!g_stage) return;
    r.pipe_make = &pipe_make;
    r.pipe_read = &pipe_read;
    r.pipe_write = &pipe_write;
    r.io_wait = &io_wait;
    if (!stage::open(r, STAGE_DOOR, g_stage, "rust/canvas/data/letters.bin")) {
        printf("the stage could not be opened\n");
        exit(2);
    }
}

}

int main(int argc, char** argv) {
    const char* line = "pe.exe";
    const char* env[32];
    u32 envs = 0;
    for (int i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "--faults")) g_faults = true;
        else if (!strcmp(argv[i], "--dlls") && i + 1 < argc) g_dlls = argv[++i];
        else if (!strcmp(argv[i], "--work") && i + 1 < argc) g_work = argv[++i];
        else if (!strcmp(argv[i], "--stage") && i + 1 < argc) g_stage = argv[++i];
        else if (!strcmp(argv[i], "--env") && i + 1 < argc && envs < 32) env[envs++] = argv[++i];
        else line = argv[i];
    }
    if (argc < 2) return 2;
    if (!strcmp(argv[1], "--list-supported")) {
        for (const pehost::ImportTable* t = pehost::all_imports(); t; t = t->next) {
            for (u32 i = 0; i < t->count; ++i) printf("%s!%s%s\n", t->items[i].dll, t->items[i].name, t == pehost::kernel32_stub_table() ? " stub" : "");
        }
        return 0;
    }
    install(g_runtime);
    pehost::g_runtime = &g_runtime;
    u64 size = 0;
    u8* file = whole_file(argv[1], &size);
    if (!file) return 2;
    Platform platform;
    arm();
    const pehost::ImportTable* imports = pehost::all_imports();
    i64 status = pehost::load(platform, file, size, *imports, &g_prepared);
    if (status == 0) {
        pehost::attach(g_prepared, imports, pehost::Config{ line, "pe.exe" });
        for (u32 i = 0; i < envs; ++i) pehost::win32::env_seed(env[i]);
        status = pehost::start(platform, g_prepared);
    }
    fflush(stdout);
    fprintf(stderr, "exit status %d\n", static_cast<i32>(status));
    return static_cast<int>(status) & 0xFF;
}
