#pragma once

namespace io_tests {

using namespace pehost::win32;
using namespace pehost;

enum class Kind : u8 { Free, Reader, Writer, Child, Other };

struct Handle {
    Kind kind;
    u32 target;
};

struct Ring {
    u8 bytes[65536];
    u32 capacity;
    u32 count;
    u32 readers;
    u32 writers;
};

struct Start {
    char program[300];
    char name[300];
    char line[600];
    char environment[4][200];
    u32 environment_count;
    char directory[300];
    bool has_directory;
    bool from_program_directory;
    StandardHandle standard[3];
};

struct Fake {
    static constexpr u32 HANDLES = 1024;
    static constexpr u32 RINGS = 200;
    Handle handles[HANDLES];
    Ring rings[RINGS];
    u32 rings_used;
    u64 last_bytes;
    u32 fail_make_at;
    u32 makes;
    u32 fail_copy;
    i64 start_result;
    Start start;
    u32 starts;
    i64 child_status[64];
    bool child_done[64];
    u32 kills;
    bool spawn_fails;
    u32 spawns;
    u32 standard_copies;
    u32 unmaps;
} g_fake;

constexpr u64 BASE = 5000;

Handle* handle_of(u64 h) { return h > BASE && h <= BASE + Fake::HANDLES && g_fake.handles[h - BASE - 1].kind != Kind::Free ? &g_fake.handles[h - BASE - 1] : nullptr; }

u64 give(Kind kind, u32 target) {
    for (u32 i = 0; i < Fake::HANDLES; ++i) {
        if (g_fake.handles[i].kind != Kind::Free) continue;
        g_fake.handles[i] = Handle{ kind, target };
        if (kind == Kind::Reader) ++g_fake.rings[target].readers;
        if (kind == Kind::Writer) ++g_fake.rings[target].writers;
        return BASE + 1 + i;
    }
    return 0;
}

u32 open_handles() {
    u32 n = 0;
    for (const Handle& h : g_fake.handles) n += h.kind != Kind::Free ? 1 : 0;
    return n;
}

u32 objects_used() {
    u32 n = 0;
    for (const sync::Object& o : objects::table().items) n += o.kind != sync::Object{}.kind ? 1 : 0;
    return n;
}

i64 pipe_make(u64 bytes, u64* reader, u64* writer) {
    g_fake.last_bytes = bytes;
    if (++g_fake.makes == g_fake.fail_make_at || g_fake.rings_used == Fake::RINGS) return FS_FAILED;
    u32 r = g_fake.rings_used++;
    g_fake.rings[r].capacity = static_cast<u32>(bytes);
    *reader = give(Kind::Reader, r);
    *writer = give(Kind::Writer, r);
    return 0;
}

i64 pipe_peek(u64 handle, u64 skip, void* buffer, u64 length) {
    const Handle* h = handle_of(handle);
    if (!h || h->kind != Kind::Reader) return -8;
    const Ring& r = g_fake.rings[h->target];
    if (skip >= r.count) return r.writers ? IO_AGAIN : 0;
    const u64 n = length < r.count - skip ? length : r.count - skip;
    __builtin_memcpy(buffer, r.bytes + skip, n);
    return static_cast<i64>(n);
}

i64 pipe_read(u64 handle, void* buffer, u64 length) {
    Handle* h = handle_of(handle);
    if (!h || h->kind != Kind::Reader) return -8;
    if (!buffer) return -2;
    Ring& r = g_fake.rings[h->target];
    if (r.count == 0) return r.writers ? IO_AGAIN : 0;
    u32 n = length < r.count ? static_cast<u32>(length) : r.count;
    __builtin_memcpy(buffer, r.bytes, n);
    r.count -= n;
    __builtin_memmove(r.bytes, r.bytes + n, r.count);
    return n;
}

i64 pipe_write(u64 handle, const void* buffer, u64 length) {
    Handle* h = handle_of(handle);
    if (!h || h->kind != Kind::Writer) return -8;
    Ring& r = g_fake.rings[h->target];
    if (r.readers == 0) return IO_CLOSED;
    u32 room = r.capacity - r.count;
    if (room == 0) return IO_AGAIN;
    u32 n = length < room ? static_cast<u32>(length) : room;
    __builtin_memcpy(r.bytes + r.count, buffer, n);
    r.count += n;
    return n;
}

i64 handle_copy(u64 handle, u64* out) {
    Handle* h = handle_of(handle);
    if (!h || g_fake.fail_copy) return FS_FAILED;
    *out = give(h->kind, h->target);
    return 0;
}

void handle_close(u64 handle) {
    Handle* h = handle_of(handle);
    if (!h) {
        expect(false, "io: only open host handles are closed");
        return;
    }
    if (h->kind == Kind::Reader) --g_fake.rings[h->target].readers;
    if (h->kind == Kind::Writer) --g_fake.rings[h->target].writers;
    *h = Handle{};
}

i64 io_wait(IoWait*, u32, u64) { return -1; }

StandardHandle standard_copy(u32 stream) {
    ++g_fake.standard_copies;
    if (stream == 0) return { Standard::Null, 0 };
    return { Standard::Handle, give(Kind::Other, stream) };
}

i64 file_copy(i64 slot, u64* out) {
    *out = give(Kind::Other, 100 + static_cast<u32>(slot));
    return 0;
}

void keep(char* to, u32 room, const char* from) {
    u32 n = 0;
    for (; from[n] && n + 1 < room; ++n) to[n] = from[n];
    to[n] = 0;
}

i64 child_start(const ChildStart& s, u64* process) {
    Start& r = g_fake.start;
    r = Start{};
    keep(r.program, sizeof(r.program), s.program);
    keep(r.name, sizeof(r.name), s.name);
    keep(r.line, sizeof(r.line), s.command_line);
    r.environment_count = s.environment_count;
    for (u32 i = 0; i < s.environment_count && i < 4; ++i) keep(r.environment[i], 200, s.environment[i]);
    r.has_directory = s.directory != nullptr;
    if (s.directory) keep(r.directory, sizeof(r.directory), s.directory);
    r.from_program_directory = s.from_program_directory;
    for (u32 i = 0; i < 3; ++i) {
        r.standard[i] = s.standard[i];
        if (s.standard[i].kind == Standard::Handle) handle_close(s.standard[i].handle);
    }
    if (g_fake.start_result != 0) return g_fake.start_result;
    *process = give(Kind::Child, g_fake.starts++ % 64);
    return 0;
}

i64 child_status(u64 process, i64* status) {
    Handle* h = handle_of(process);
    if (!h || h->kind != Kind::Child) return -8;
    if (!g_fake.child_done[h->target]) return IO_AGAIN;
    *status = g_fake.child_status[h->target];
    return 0;
}

i64 child_kill(u64 process) {
    Handle* h = handle_of(process);
    if (!h || h->kind != Kind::Child) return -8;
    ++g_fake.kills;
    g_fake.child_done[h->target] = true;
    g_fake.child_status[h->target] = -512;
    return 0;
}

void unmap(u8* at, u64 bytes) {
    ++g_fake.unmaps;
    lx(SYS_MUNMAP, reinterpret_cast<u64>(at), bytes);
}

bool no_spawn(void (*)(u64), u64, u8*) {
    ++g_fake.spawns;
    return !g_fake.spawn_fails;
}

i64 program_open(const char* name, u64* size) {
    *size = 4;
    return same(name, "tool.exe") ? 7 : same(name, "text.exe") ? 8 : same(name, "plain") ? 7 : -1;
}

i64 program_read(i64 handle, u64 offset, void* buffer, u64 length) {
    const char* text = handle == 7 ? "MZxx" : "text";
    u64 n = 0;
    for (; n < length && offset + n < 4; ++n) static_cast<char*>(buffer)[n] = text[offset + n];
    return static_cast<i64>(n);
}

void program_close(i64) {}

void pump() {
    static IoWait list[io::MAX_WATCHED];
    io::serve(list);
}

void fresh(Runtime* rt) {
    __builtin_memset(&g_fake, 0, sizeof(g_fake));
    thr::prepare_main(rt);
    mem_reset();
    io::reset();
    g_world.standard[0] = HANDLE_STDIN;
    g_world.standard[1] = HANDLE_STDOUT;
    g_world.standard[2] = HANDLE_STDERR;
}

void make_program(const char* path, const char* text = "MZ..") {
    u32 wrote = 0;
    u64 h = CreateFileA(path, 0x40000000u, 0, nullptr, 2, 0, 0);
    WriteFile(h, text, 4, &wrote, nullptr);
    CloseHandle(h);
}

constexpr u32 OPEN = 3, READ = 0x80000000u, WRITE = 0x40000000u, ASYNC = FILE_FLAG_OVERLAPPED;
const char* const NAME = "\\\\.\\pipe\\t";

bool failed_with(bool result, u32 error) { return !result && last_error() == error; }

void pipe_tests(Runtime& rt) {
    fresh(&rt);
    u64 r = 0, w = 0;
    u32 n = 0;
    char buf[64];
    expect(CreatePipe(&r, &w, nullptr, 0) == 1 && g_fake.last_bytes == 16384 && CloseHandle(r) == 1 && CloseHandle(w) == 1 && CreatePipe(&r, &w, nullptr, 1) == 1 && g_fake.last_bytes == 4096 && CloseHandle(r) && CloseHandle(w) &&
               CreatePipe(&r, &w, nullptr, 1u << 20) == 1 && g_fake.last_bytes == 65536 && open_handles() == 2,
           "io: a pipe is as large as asked, between 4 and 64 KiB, and 16 KiB by default");
    expect(WriteFile(w, "abcdef", 6, &n, nullptr) == 1 && n == 6 && ReadFile(r, buf, 4, &n, nullptr) == 1 && n == 4 && ReadFile(r, buf + 4, 60, &n, nullptr) == 1 && n == 2 && __builtin_memcmp(buf, "abcdef", 6) == 0, "io: bytes go through in order and a read takes what is there");
    expect(failed_with(ReadFile(w, buf, 4, &n, nullptr), ERROR_ACCESS_DENIED) && failed_with(WriteFile(r, buf, 4, &n, nullptr), ERROR_ACCESS_DENIED) && ReadFile(r, buf, 0, &n, nullptr) == 1 && n == 0 && failed_with(ReadFile(r, nullptr, 4, &n, nullptr), ERROR_NOACCESS), "io: each end works one way, nothing can be read, and a null buffer is refused");
    expect(GetFileType(r) == 3 && GetFileType(w) == 3 && CloseHandle(r) == 1 && failed_with(WriteFile(w, buf, 4, &n, nullptr), ERROR_BROKEN_PIPE) && n == 0 && CloseHandle(w) == 1 && failed_with(CloseHandle(w), ERROR_INVALID_HANDLE) && failed_with(WriteFile(w, buf, 4, &n, nullptr), ERROR_INVALID_HANDLE) && open_handles() == 0,
           "io: a pipe with no reader is broken, and closed ends are gone from the host as well");
    expect(failed_with(CreatePipe(nullptr, &w, nullptr, 0), ERROR_INVALID_PARAMETER) && failed_with(CreatePipe(&r, nullptr, nullptr, 0), ERROR_INVALID_PARAMETER), "io: a pipe needs room for both handles");
    g_fake.fail_make_at = g_fake.makes + 1;
    expect(failed_with(CreatePipe(&r, &w, nullptr, 0), ERROR_NOT_ENOUGH_MEMORY) && open_handles() == 0, "io: a host without room for a pipe is reported");
    u64 list[io::MAX_PIPES];
    u32 made = 0;
    while (made + 1 < io::MAX_PIPES && CreatePipe(&list[made], &list[made + 1], nullptr, 0)) made += 2;
    u64 odd = CreateNamedPipeA(NAME, 1, 0, 1, 0, 0, 0, nullptr);
    bool full = made == io::MAX_PIPES && odd == INVALID_HANDLE && last_error() == ERROR_NOT_ENOUGH_MEMORY && failed_with(CreatePipe(&r, &w, nullptr, 0), ERROR_NOT_ENOUGH_MEMORY) && open_handles() == made;
    CloseHandle(list[0]);
    full = full && failed_with(CreatePipe(&r, &w, nullptr, 0), ERROR_NOT_ENOUGH_MEMORY) && open_handles() == made - 1;
    for (u32 i = 1; i < made; ++i) CloseHandle(list[i]);
    expect(full && open_handles() == 0, "io: 128 ends fit, and a pipe that does not fit leaves nothing behind");
    Runtime none = rt;
    none.pipe_make = nullptr;
    g_runtime = &none;
    expect(failed_with(CreatePipe(&r, &w, nullptr, 0), ERROR_NOT_SUPPORTED) && CreateNamedPipeA(NAME, 1, 0, 1, 0, 0, 0, nullptr) == INVALID_HANDLE && last_error() == ERROR_NOT_SUPPORTED, "io: a host without pipes says so");
    g_runtime = &rt;
}

void named_tests(Runtime& rt) {
    fresh(&rt);
    auto refused = [](const char* name, u32 open, u32 mode, u32 instances, u32 error) { return CreateNamedPipeA(name, open, mode, instances, 0, 0, 0, nullptr) == INVALID_HANDLE && last_error() == error; };
    expect(refused(nullptr, 1, 0, 1, ERROR_PATH_NOT_FOUND) && refused("t", 1, 0, 1, fsys::E_INVALID_NAME) && refused("\\\\.\\pipe\\", 1, 0, 1, fsys::E_INVALID_NAME) && refused("\\\\server\\pipe\\t", 1, 0, 1, fsys::E_INVALID_NAME), "io: a pipe name must be a local one with something after the prefix");
    expect(refused(NAME, 0, 0, 1, ERROR_INVALID_PARAMETER) && refused(NAME, 1, 0, 0, ERROR_INVALID_PARAMETER) && refused(NAME, 1, 0, 256, ERROR_INVALID_PARAMETER) && refused(NAME, 1, 16, 1, ERROR_INVALID_PARAMETER), "io: a direction, 1 to 255 instances and known modes are needed");
    expect(refused(NAME, 1, 4, 1, ERROR_NOT_SUPPORTED) && refused(NAME, 1, 2, 1, ERROR_NOT_SUPPORTED) && refused(NAME, 1, 1, 1, ERROR_NOT_SUPPORTED) && open_handles() == 0, "io: message pipes and the no-wait mode are refused, not treated as byte pipes");
    static char longest[pehost::io::PIPE_NAME_MAX + 12];
    keep(longest, sizeof(longest), NAME);
    for (u32 i = 9; i < 9 + io::PIPE_NAME_MAX; ++i) longest[i] = 'n';
    longest[9 + io::PIPE_NAME_MAX] = 0;
    u64 big = CreateNamedPipeA(longest, 1, 0, 1, 0, 0, 0, nullptr);
    longest[9 + io::PIPE_NAME_MAX] = 'n';
    longest[10 + io::PIPE_NAME_MAX] = 0;
    expect(big != INVALID_HANDLE && refused(longest, 1, 0, 1, fsys::E_INVALID_NAME) && CloseHandle(big) == 1, "io: a name of 256 characters fits and one more does not");

    u64 s = CreateNamedPipeA(NAME, 1, 8, 2, 100, 20000, 0, nullptr);
    expect(s != INVALID_HANDLE && last_error() == 0 && g_fake.last_bytes == 20000, "io: the larger of the two sizes is used");
    expect(refused(NAME, 1 | FILE_FLAG_FIRST_PIPE_INSTANCE, 0, 2, ERROR_ACCESS_DENIED) && refused(NAME, 3, 0, 2, ERROR_ACCESS_DENIED), "io: a second instance may not claim to be the first or go the other way");
    u64 s2 = CreateNamedPipeA("//./PIPE/T", 1, 0, 255, 0, 0, 0, nullptr);
    expect(s2 != INVALID_HANDLE && last_error() == ERROR_ALREADY_EXISTS && refused(NAME, 1, 0, 255, ERROR_PIPE_BUSY), "io: a second instance is made by any spelling of the name, and the first one's limit holds");
    expect(CreateFileA(NAME, READ, 0, nullptr, OPEN, 0, 0) == INVALID_HANDLE && last_error() == ERROR_ACCESS_DENIED && CreateFileA(NAME, WRITE, 0, nullptr, 1, 0, 0) == INVALID_HANDLE && last_error() == ERROR_INVALID_PARAMETER &&
               CreateFileA("\\\\.\\pipe\\other", WRITE, 0, nullptr, OPEN, 0, 0) == INVALID_HANDLE && last_error() == ERROR_FILE_NOT_FOUND && CreateFileA("\\\\.\\pipe\\", WRITE, 0, nullptr, OPEN, 0, 0) == INVALID_HANDLE && last_error() == fsys::E_INVALID_NAME,
           "io: a client in the wrong direction, a client that creates, and a client of nobody are refused");
    char buf[8];
    u32 n = 0;
    expect(failed_with(ReadFile(s, buf, 1, &n, nullptr), ERROR_PIPE_LISTENING), "io: a server without a client has nothing to read");
    u64 c = CreateFileA(NAME, WRITE, 0, nullptr, OPEN, 0, 0);
    u64 c2 = CreateFileA(NAME, WRITE, 0, nullptr, OPEN, 0, 0);
    expect(c != INVALID_HANDLE && c2 != INVALID_HANDLE && CreateFileA(NAME, WRITE, 0, nullptr, OPEN, 0, 0) == INVALID_HANDLE && last_error() == ERROR_PIPE_BUSY, "io: two instances take two clients and the third waits");
    expect(WriteFile(c, "one", 3, &n, nullptr) == 1 && WriteFile(c2, "two", 3, &n, nullptr) == 1 && ReadFile(s2, buf, 8, &n, nullptr) == 1 && n == 3 && __builtin_memcmp(buf, "two", 3) == 0 && ReadFile(s, buf, 8, &n, nullptr) == 1 && __builtin_memcmp(buf, "one", 3) == 0,
           "io: each client talks to its own instance");
    expect(failed_with(ConnectNamedPipe(s, nullptr), ERROR_PIPE_CONNECTED) && failed_with(ConnectNamedPipe(c, nullptr), ERROR_INVALID_FUNCTION) && failed_with(DisconnectNamedPipe(c), ERROR_INVALID_FUNCTION) && failed_with(ConnectNamedPipe(0x9999, nullptr), ERROR_INVALID_HANDLE) && failed_with(DisconnectNamedPipe(0x9999), ERROR_INVALID_HANDLE),
           "io: only the server side connects and disconnects");
    expect(DisconnectNamedPipe(s) == 1 && failed_with(ReadFile(s, buf, 1, &n, nullptr), ERROR_PIPE_NOT_CONNECTED) && failed_with(WriteFile(c, "x", 1, &n, nullptr), ERROR_BROKEN_PIPE), "io: disconnecting ends both sides");
    CloseHandle(s);
    CloseHandle(s2);
    CloseHandle(c);
    CloseHandle(c2);
    expect(open_handles() == 0 && CreateFileA(NAME, WRITE, 0, nullptr, OPEN, 0, 0) == INVALID_HANDLE && last_error() == ERROR_FILE_NOT_FOUND, "io: the name goes with the last instance");
    g_fake.fail_make_at = g_fake.makes + 2;
    expect(refused(NAME, 3, 0, 1, ERROR_NOT_ENOUGH_MEMORY) && open_handles() == 0, "io: a two-way pipe whose second half cannot be made leaves nothing behind");
    u64 duplex = CreateNamedPipeA(NAME, 3, 0, 1, 0, 0, 0, nullptr);
    u64 half = CreateFileA(NAME, READ, 0, nullptr, OPEN, 0, 0);
    expect(half != INVALID_HANDLE && failed_with(ReadFile(duplex, buf, 1, &n, nullptr), ERROR_BROKEN_PIPE) && WriteFile(duplex, "hi", 2, &n, nullptr) == 1 && ReadFile(half, buf, 8, &n, nullptr) == 1 && n == 2, "io: a client that only reads leaves the other direction broken");
    CloseHandle(duplex);
    CloseHandle(half);
    expect(open_handles() == 0, "io: no host handle is left");
}

void overlapped_tests(Runtime& rt) {
    fresh(&rt);
    char one[8] = {}, two[8] = {}, buf[8];
    u32 n = 0;
    u64 event = CreateEventA(nullptr, 1, 1, nullptr);
    u64 port = CreateIoCompletionPort(INVALID_HANDLE, 0, 0, 0);
    u64 s = CreateNamedPipeA(NAME, 3 | ASYNC, 0, 1, 4096, 4096, 0, nullptr);
    Overlapped a{}, b{};
    a.event = event;
    expect(failed_with(ReadFile(s, one, 8, &n, nullptr), ERROR_PIPE_LISTENING) && failed_with(ConnectNamedPipe(s, nullptr), ERROR_INVALID_PARAMETER) && failed_with(ConnectNamedPipe(s, &a), ERROR_IO_PENDING) && a.internal == STATUS_PENDING && WaitForSingleObject(event, 0) == WAIT_TIMEOUT && g_fake.spawns == 0,
           "io: waiting for a client resets the event, stays pending and needs no host thread");
    u64 c = CreateFileA(NAME, READ | WRITE, 0, nullptr, OPEN, 0, 0);
    expect(c != INVALID_HANDLE && a.internal == 0 && WaitForSingleObject(event, 0) == WAIT_OBJECT_0 && WaitForSingleObject(s, 0) == WAIT_OBJECT_0 && failed_with(ReadFile(s, one, 8, &n, nullptr), ERROR_INVALID_PARAMETER), "io: the client completes it, and an overlapped handle insists on an OVERLAPPED");
    expect(CreateIoCompletionPort(s, port, 42, 0) == port && failed_with(CreateIoCompletionPort(s, port, 43, 0) != 0, ERROR_INVALID_PARAMETER) && failed_with(CreateIoCompletionPort(c, port, 1, 0) != 0, ERROR_INVALID_PARAMETER) && failed_with(CreateIoCompletionPort(INVALID_HANDLE, port, 1, 0) != 0, ERROR_INVALID_PARAMETER) &&
               failed_with(CreateIoCompletionPort(0x9999, port, 1, 0) != 0, ERROR_INVALID_HANDLE) && failed_with(CreateIoCompletionPort(s, event, 1, 0) != 0, ERROR_INVALID_HANDLE),
           "io: a handle joins one port once, and only if it is overlapped");

    a = Overlapped{};
    a.event = event;
    expect(failed_with(ReadFile(s, one, 4, &n, &a), ERROR_IO_PENDING) && g_fake.spawns == 1 && failed_with(ReadFile(s, two, 4, &n, &b), ERROR_IO_PENDING) && g_fake.spawns == 1 && sync::load(&sync::g_sync.outside) == 1, "io: two reads wait, and the host thread is started once");
    pump();
    u32 got = 0;
    expect(a.internal == STATUS_PENDING && failed_with(GetOverlappedResult(s, &a, &got, 0), ERROR_IO_INCOMPLETE), "io: a round with nothing to do changes nothing");
    WriteFile(c, "abcdef", 6, &n, nullptr);
    pump();
    expect(a.internal == 0 && a.transferred == 4 && b.internal == 0 && b.transferred == 2 && __builtin_memcmp(one, "abcd", 4) == 0 && __builtin_memcmp(two, "ef", 2) == 0 && sync::load(&sync::g_sync.outside) == 0 && WaitForSingleObject(event, 0) == WAIT_OBJECT_0, "io: they are served in order when bytes come");
    CompletionEntry entries[4];
    u32 count = 0;
    expect(GetQueuedCompletionStatusEx(port, entries, 4, &count, 0, 0) == 1 && count == 2 && entries[0].key == 42 && entries[0].overlapped == &a && entries[0].bytes == 4 && entries[1].overlapped == &b && entries[1].bytes == 2, "io: both packets come out together, with key and size");

    a = Overlapped{};
    a.event = event | 1;
    WriteFile(c, "zz", 2, &n, nullptr);
    expect(ReadFile(s, one, 8, &n, &a) == 1 && n == 2 && a.transferred == 2 && failed_with(GetQueuedCompletionStatusEx(port, entries, 4, &count, 0, 0), WAIT_TIMEOUT) && count == 0, "io: an event with its low bit set keeps the packet off the port");
    b = Overlapped{};
    b.event = port;
    expect(failed_with(ReadFile(s, one, 8, &n, &b), ERROR_INVALID_HANDLE), "io: something that is not an event is refused");

    static char big[6000], back[6000];
    for (u32 i = 0; i < sizeof(big); ++i) big[i] = static_cast<char>(i * 13 + i / 200);
    b = Overlapped{};
    expect(failed_with(WriteFile(s, big, sizeof(big), &n, &b), ERROR_IO_PENDING), "io: a write larger than the pipe waits for the reader");
    expect(ReadFile(c, back, 3000, &n, nullptr) == 1 && n == 3000, "io: which takes a part");
    pump();
    expect(b.internal == 0 && b.transferred == 6000 && ReadFile(c, back + 3000, 3000, &n, nullptr) == 1 && n == 3000 && __builtin_memcmp(big, back, sizeof(big)) == 0, "io: and then the rest follows with no byte lost or doubled");
    u64 key = 0;
    Overlapped* done = nullptr;
    expect(GetQueuedCompletionStatus(port, &n, &key, &done, 0) == 1 && done == &b && n == 6000, "io: one packet for the whole write");

    a = Overlapped{};
    b = Overlapped{};
    ReadFile(s, one, 8, &n, &a);
    ReadFile(s, two, 8, &n, &b);
    Overlapped stranger{};
    expect(failed_with(CancelIoEx(s, &stranger), ERROR_NOT_FOUND) && CancelIoEx(s, &a) == 1 && a.internal == STATUS_CANCELLED && b.internal == STATUS_PENDING && failed_with(GetOverlappedResult(s, &a, &got, 0), ERROR_OPERATION_ABORTED), "io: one request can be cancelled and the other stays");
    expect(failed_with(GetQueuedCompletionStatus(port, &n, &key, &done, 0), ERROR_OPERATION_ABORTED) && done == &a, "io: a cancelled request comes through the port as a failure that names it");
    CloseHandle(c);
    pump();
    expect(b.internal == STATUS_PIPE_BROKEN && failed_with(GetQueuedCompletionStatus(port, &n, &key, &done, 0), ERROR_BROKEN_PIPE) && done == &b && key == 42, "io: a client that leaves breaks the waiting read");
    b = Overlapped{};
    expect(failed_with(ReadFile(s, two, 8, &n, &b), ERROR_BROKEN_PIPE) && failed_with(GetQueuedCompletionStatus(port, &n, &key, &done, 0), WAIT_TIMEOUT) && done == nullptr, "io: a read that fails at once leaves no packet");
    expect(DisconnectNamedPipe(s) == 1 && failed_with(ConnectNamedPipe(s, &a), ERROR_IO_PENDING) && CloseHandle(s) == 1 && a.internal == STATUS_CANCELLED && failed_with(GetQueuedCompletionStatus(port, &n, &key, &done, 0), ERROR_OPERATION_ABORTED) && done == &a, "io: closing the pipe cancels what waits on it");
    expect(CancelIo(0x9999) == 0 && last_error() == ERROR_INVALID_HANDLE && failed_with(GetOverlappedResult(s, nullptr, &got, 0), ERROR_INVALID_PARAMETER) && failed_with(GetOverlappedResult(s, &a, nullptr, 0), ERROR_INVALID_PARAMETER), "io: bad arguments are refused");

    s = CreateNamedPipeA(NAME, 1 | ASYNC, 0, 1, 0, 0, 0, nullptr);
    u64 orphan = CreateIoCompletionPort(s, 0, 7, 0);
    c = CreateFileA(NAME, WRITE, 0, nullptr, OPEN, 0, 0);
    a = Overlapped{};
    ReadFile(s, one, 8, &n, &a);
    expect(orphan != 0 && orphan != port && CloseHandle(orphan) == 1 && failed_with(GetQueuedCompletionStatus(orphan, &n, &key, &done, 0), ERROR_INVALID_HANDLE) && WriteFile(c, "q", 1, &n, nullptr) == 1, "io: a port can be closed while a handle still belongs to it");
    pump();
    expect(a.internal == 0 && a.transferred == 1 && CloseHandle(s) == 1 && CloseHandle(c) == 1 && !io::g_state.ports[1].used, "io: its requests still complete, and it goes with the last handle");
    u64 plenty[io::MAX_PORTS];
    u32 made = 0;
    while (made < io::MAX_PORTS && (plenty[made] = CreateIoCompletionPort(INVALID_HANDLE, 0, 0, 0)) != 0) ++made;
    expect(made == io::MAX_PORTS - 1 && last_error() == ERROR_NOT_ENOUGH_MEMORY, "io: there are 16 ports");
    while (made) CloseHandle(plenty[--made]);
    PostQueuedCompletionStatus(port, 1, 2, nullptr);
    expect(failed_with(PostQueuedCompletionStatus(event, 1, 2, nullptr), ERROR_INVALID_HANDLE) && failed_with(GetQueuedCompletionStatus(port, nullptr, &key, &done, 0), ERROR_INVALID_PARAMETER) && failed_with(GetQueuedCompletionStatusEx(port, entries, 0, &count, 0, 0), ERROR_INVALID_PARAMETER) && WaitForSingleObject(port, 0) == WAIT_OBJECT_0 && CloseHandle(port) == 1,
           "io: only a port takes packets, and packets left in it go with it");
    CloseHandle(event);

    g_fake.spawn_fails = true;
    io::g_state.started = false;
    handle_close(io::g_state.control_reader);
    handle_close(io::g_state.control_writer);
    s = CreateNamedPipeA(NAME, 1 | ASYNC, 0, 1, 0, 0, 0, nullptr);
    c = CreateFileA(NAME, WRITE, 0, nullptr, OPEN, 0, 0);
    a = Overlapped{};
    expect(failed_with(ReadFile(s, buf, 8, &n, &a), ERROR_NOT_ENOUGH_MEMORY) && a.internal == 0 && open_handles() == 2 && g_fake.unmaps == 1, "io: without a thread left for the host the read fails and nothing stays open");
    CloseHandle(s);
    CloseHandle(c);
    expect(open_handles() == 0 && io::error_of_status(0xC0000123u) == ERROR_NOACCESS && io::error_of_status(STATUS_PIPE_DISCONNECTED) == ERROR_PIPE_NOT_CONNECTED, "io: every status has an error");
}

void mapping_tests(Runtime& rt) {
    fresh(&rt);
    constexpr u32 COMMIT = 0x1000, RESERVE = 0x2000, DECOMMIT = 0x4000, RELEASE = 0x8000;
    char* a = static_cast<char*>(VirtualAlloc(nullptr, 4096, COMMIT | RESERVE, 4));
    char* b = static_cast<char*>(VirtualAlloc(nullptr, 3 * 4096, COMMIT | RESERVE, 4));
    expect(a && b && reinterpret_cast<u64>(a) % 65536 == 0 && reinterpret_cast<u64>(b) % 65536 == 0, "memory: every allocation starts on the 64 KiB grid, however small the one before it was");
    expect(failed_with(VirtualFree(b + 4096, 0, DECOMMIT), ERROR_INVALID_PARAMETER) && (b[4096] = 7) == 7 && VirtualFree(b, 0, DECOMMIT) == 1 && VirtualFree(b, 0, RELEASE) == 1, "memory: a whole allocation can be decommitted only by its first address");
    u64 grid = memory::WINDOW_BASE + (64ull << 30);
    expect(memory::note(grid + 0x5000, 4096, memory::Kind::Host, 4, 3) && VirtualAlloc(reinterpret_cast<void*>(grid), 4096, RESERVE, 4) == nullptr && last_error() == ERROR_INVALID_ADDRESS && VirtualAlloc(reinterpret_cast<void*>(grid + 0x10000), 4096, RESERVE, 4) != nullptr, "memory: an allocation needs its whole 64 KiB block to be free");
    memory::forget(grid + 0x5000);
    void* guarded = VirtualAlloc(nullptr, 4096, COMMIT | RESERVE, 0x40 | 0x100);
    memory::open_for_write(guarded, 16);
    expect(guarded && memory::live_native(reinterpret_cast<u64>(guarded)) == 0, "memory: filling a buffer does not quietly open a guard page");

    u32 n = 0;
    char byte = 0;
    u64 file = CreateFileA("map.bin", READ | WRITE, 0, nullptr, 2, 0, 0);
    static char content[5000];
    for (char& c : content) c = 'c';
    WriteFile(file, content, sizeof(content), &n, nullptr);
    u64 map = CreateFileMappingA(file, nullptr, 4, 0, 0, nullptr);
    char* view = reinterpret_cast<char*>(MapViewOfFile(map, 2, 0, 0, 0));
    expect(view && view[4999] == 'c' && failed_with(VirtualFree(view, 0, RELEASE), ERROR_INVALID_ADDRESS) && view[0] == 'c', "mapping: a view is not freed as if it were an allocation");
    view[4999] = 'd';
    expect(FlushViewOfFile(view, 8192) == 1 && GetFileSize(file, nullptr) == 5000 && SetFilePointer(file, 4999, nullptr, 0) == 4999 && ReadFile(file, &byte, 1, &n, nullptr) == 1 && n == 1 && byte == 'd', "mapping: a flush writes the view and never past the end of the file");
    i64 open = g_mem_opens - g_mem_closes;
    expect(UnmapViewOfFile(view) == 1 && CloseHandle(map) == 1 && g_mem_opens - g_mem_closes == open && WriteFile(file, "e", 1, &n, nullptr) == 1, "mapping: closing a mapping leaves the file open for its own handle");
    map = CreateFileMappingA(file, nullptr, 4, 0, 0, nullptr);
    expect(CloseHandle(file) == 1 && g_mem_opens - g_mem_closes == open && CloseHandle(map) == 1 && g_mem_opens - g_mem_closes == open - 1, "mapping: and closing the file first leaves it open for the mapping");
    map = CreateFileMappingA(INVALID_HANDLE, nullptr, 2, 0, 4096, nullptr);
    expect(map && failed_with(MapViewOfFile(map, 2, 0, 0, 0) != 0, ERROR_ACCESS_DENIED) && MapViewOfFile(map, 4, 0, 0, 0) != 0, "mapping: a read-only mapping gives no writable view");
    memory::reset();
}

void deadlock_tests(Runtime& rt) {
    fresh(&rt);
    sync::Slot& s = sync::g_sync.slots[0];
    volatile u32 word = 5;
    s.waiting_word = &word;
    s.waiting_expected = 5;
    s.waiting_forever = 1;
    bool alone = sync::all_stuck();
    sync::g_sync.serving = 1;
    bool served = sync::all_stuck();
    sync::g_sync.serving = 0;
    sync::g_sync.outside = 1;
    bool expecting = sync::all_stuck();
    sync::g_sync.outside = 0;
    word = 6;
    expect(alone && !served && !expecting && !sync::all_stuck(), "io: a wait is a deadlock only when no request, child or running delivery could end it");
}

void handle_tests(Runtime& rt) {
    fresh(&rt);
    u32 n = 0, flags = 9;
    char buf[8];
    u64 copy = 0;
    u64 nul = CreateFileA("\\\\.\\NUL", READ | WRITE, 0, nullptr, OPEN, 0, 0);
    Overlapped a{};
    expect(nul != INVALID_HANDLE && GetFileType(nul) == 2 && WriteFile(nul, "abc", 3, &n, nullptr) == 1 && n == 3 && ReadFile(nul, buf, 3, &n, nullptr) == 1 && n == 0 && WriteFile(nul, "abc", 3, &n, &a) == 1 && a.transferred == 3 && failed_with(ReadFile(nul, buf, 3, &n, &a), ERROR_HANDLE_EOF), "io: the null device takes everything and gives nothing");
    struct { u32 length; u64 descriptor; i32 inherit; } security = { 24, 0, 1 };
    u64 inherited = CreateFileA("nul:", READ, 0, &security, OPEN, 0, 0);
    expect(GetHandleInformation(nul, &flags) == 1 && flags == 0 && GetHandleInformation(inherited, &flags) == 1 && flags == 1 && SetHandleInformation(inherited, 1, 0) == 1 && GetHandleInformation(inherited, &flags) == 1 && flags == 0 && SetHandleInformation(nul, 1, 1) == 1 && GetHandleInformation(nul, &flags) == 1 && flags == 1,
           "io: the inherit flag comes from the security attributes and can be changed");
    expect(failed_with(SetHandleInformation(nul, 2, 2), ERROR_NOT_SUPPORTED) && SetHandleInformation(nul, 2, 0) == 1 && failed_with(SetHandleInformation(nul, 4, 0), ERROR_INVALID_PARAMETER) && failed_with(SetHandleInformation(0x9999, 1, 1), ERROR_INVALID_HANDLE) && failed_with(GetHandleInformation(0x9999, &flags), ERROR_INVALID_HANDLE) &&
               failed_with(GetHandleInformation(nul, nullptr), ERROR_INVALID_PARAMETER) && GetHandleInformation(HANDLE_STDOUT, &flags) == 1 && flags == 1,
           "io: protection from closing is refused, not ignored");

    u64 f = CreateFileA("dup.txt", READ | WRITE, 0, nullptr, 2, 0, 0);
    expect(WriteFile(f, "0123456789", 10, &n, nullptr) == 1 && DuplicateHandle(~0ull, f, ~0ull, &copy, 0, 1, 2) == 1 && copy != f && GetHandleInformation(copy, &flags) == 1 && flags == 1 && SetFilePointerEx(copy, 2, nullptr, 0) == 1 && ReadFile(f, buf, 3, &n, nullptr) == 1 && __builtin_memcmp(buf, "234", 3) == 0, "io: a duplicated file handle shares the position");
    expect(CloseHandle(f) == 1 && failed_with(ReadFile(f, buf, 1, &n, nullptr), ERROR_INVALID_HANDLE) && failed_with(CloseHandle(f), ERROR_INVALID_HANDLE) && ReadFile(copy, buf, 2, &n, nullptr) == 1 && __builtin_memcmp(buf, "56", 2) == 0 && g_mem_opens != g_mem_closes && CloseHandle(copy) == 1 && g_mem_opens == g_mem_closes, "io: and keeps the file open until the last one is closed");
    u64 out = 0;
    expect(DuplicateHandle(~0ull, HANDLE_STDOUT, ~0ull, &out, 0, 0, 2) == 1 && out != HANDLE_STDOUT && GetFileType(out) == 3 && CloseHandle(out) == 1 && failed_with(DuplicateHandle(~0ull, 0x9999, ~0ull, &out, 0, 0, 2), ERROR_INVALID_HANDLE) && failed_with(DuplicateHandle(5, nul, ~0ull, &out, 0, 0, 2), ERROR_INVALID_HANDLE) && failed_with(DuplicateHandle(~0ull, nul, 5, &out, 0, 0, 2), ERROR_INVALID_HANDLE),
           "io: standard handles can be duplicated, and other processes cannot be reached");
    expect(DuplicateHandle(~0ull, nul, ~0ull, &out, 0, 0, 1) == 1 && failed_with(CloseHandle(nul), ERROR_INVALID_HANDLE) && CloseHandle(out) == 1 && CloseHandle(inherited) == 1, "io: closing the source as it is duplicated leaves the copy");
}

void child_tests(Runtime& rt) {
    fresh(&rt);
    StartupInfo si{};
    si.size = sizeof(si);
    ProcessInformation pi{};
    auto run = [&](const char* line, u32 flags = 0, const void* environment = nullptr, const char* directory = nullptr) {
        static char text[MAX_COMMAND_LINE + 10];
        keep(text, sizeof(text), line);
        return CreateProcessA(nullptr, text, nullptr, nullptr, 0, flags, environment, directory, &si, &pi) == 1;
    };
    auto drop = [&] {
        CloseHandle(pi.process);
        CloseHandle(pi.thread);
        for (bool& d : g_fake.child_done) d = true;
        pump();
        for (bool& d : g_fake.child_done) d = false;
    };
    const Start& got = g_fake.start;
    expect(run("tool a  \"b c\"") && same(got.program, "tool.exe") && same(got.name, "tool.exe") && same(got.line, "tool a  \"b c\"") && got.from_program_directory && got.has_directory && got.directory[0] == 0, "io: a program beside this one is found without its suffix and gets its command line untouched");
    drop();
    CreateDirectoryA("bin", nullptr);
    CreateDirectoryA("my dir", nullptr);
    make_program("bin\\deep.exe");
    make_program("my dir\\two words.exe");
    make_program("local.exe");
    make_program("tool.exe");
    make_program("notes.exe", "text");
    expect(run("tool.exe") && got.from_program_directory, "io: the program's own directory comes before the current one");
    drop();
    expect(run("local x") && same(got.program, "local.exe") && !got.from_program_directory, "io: then the current directory");
    drop();
    expect(failed_with(run("deep"), ERROR_FILE_NOT_FOUND) && SetEnvironmentVariableA("PATH", "\\none;\\bin;") == 1 && run("deep") && same(got.program, "bin/deep.exe") && same(got.name, "deep.exe") && got.environment_count == 1 && same(got.environment[0], "PATH=\\none;\\bin;"), "io: then every directory of PATH");
    drop();
    expect(run("bin\\deep x") && same(got.program, "bin/deep.exe"), "io: a name with a directory is not searched for");
    drop();
    expect(run("my dir\\two words.exe  arg") && same(got.program, "my dir/two words.exe"), "io: an unquoted name with spaces is tried at each space");
    drop();
    expect(run("\"my dir\\two words\" arg") && same(got.program, "my dir/two words.exe") && failed_with(run("\"my dir\\two\" words"), ERROR_FILE_NOT_FOUND), "io: a quoted one ends at its quote");
    drop();
    expect(failed_with(run("notes"), ERROR_BAD_EXE_FORMAT) && failed_with(run("text"), ERROR_BAD_EXE_FORMAT) && failed_with(run("bin"), ERROR_FILE_NOT_FOUND) && failed_with(run(""), ERROR_INVALID_PARAMETER) && failed_with(run("   "), ERROR_FILE_NOT_FOUND) && failed_with(run("\"\""), ERROR_FILE_NOT_FOUND), "io: text files, directories and empty names are not programs");
    expect(CreateProcessA("bin\\deep.exe", nullptr, nullptr, nullptr, 0, 0, nullptr, nullptr, &si, &pi) == 1 && same(got.line, "bin\\deep.exe") && same(got.program, "bin/deep.exe"), "io: a program named apart becomes its own command line");
    drop();
    expect(failed_with(CreateProcessA("deep.exe", nullptr, nullptr, nullptr, 0, 0, nullptr, nullptr, &si, &pi), ERROR_FILE_NOT_FOUND) && failed_with(CreateProcessA("bin\\deep", nullptr, nullptr, nullptr, 0, 0, nullptr, nullptr, &si, &pi), ERROR_FILE_NOT_FOUND), "io: and is neither searched for nor given a suffix");
    expect(failed_with(run("tool", 4), ERROR_NOT_SUPPORTED) && failed_with(run("tool", 1), ERROR_NOT_SUPPORTED) && failed_with(run("tool", 2), ERROR_NOT_SUPPORTED) && failed_with(run("tool", 0x80000), ERROR_NOT_SUPPORTED), "io: suspended, debugged and extended starts are refused");
    static char longest[MAX_COMMAND_LINE + 2];
    for (u32 i = 0; i < MAX_COMMAND_LINE; ++i) longest[i] = i == 4 ? ' ' : "tool"[i % 4];
    longest[MAX_COMMAND_LINE - 1] = 0;
    bool fits = run(longest);
    drop();
    longest[MAX_COMMAND_LINE - 1] = 'x';
    expect(fits && failed_with(run(longest), ERROR_FILENAME_EXCED_RANGE), "io: 32,767 characters are accepted and one more is not");

    expect(run("tool", 0, "=C:=\\x\0A=1\0B=two words\0") && got.environment_count == 2 && same(got.environment[0], "A=1") && same(got.environment[1], "B=two words") && (drop(), run("tool", 0, "\0")) && got.environment_count == 0, "io: an environment block is passed on without its nameless entries");
    drop();
    u16 block[] = { 'E', '=', 0x20AC, 0, 'F', '=', 0, 0 };
    expect(run("tool", 0x400, block) && got.environment_count == 2 && same(got.environment[0], "E=\xE2\x82\xAC") && same(got.environment[1], "F="), "io: a wide block arrives as UTF-8");
    drop();
    u16 empty[] = { 0, 0 };
    expect(run("tool", 0x400, empty) && got.environment_count == 0, "io: an empty wide block is empty");
    drop();
    expect(run("tool", 0, nullptr, "bin") && same(got.directory, "bin") && failed_with(run("tool", 0, nullptr, "nowhere"), fsys::E_DIRECTORY) && failed_with(run("tool", 0, nullptr, "local.exe"), fsys::E_DIRECTORY), "io: the child starts in a directory that exists");
    drop();
    SetCurrentDirectoryA("my dir");
    expect(run("tool") && same(got.directory, "my dir"), "io: or in the parent's");
    drop();
    SetCurrentDirectoryA("\\");

    u32 before = open_handles();
    si.flags = STARTF_USESTDHANDLES;
    u64 r = 0, w = 0;
    CreatePipe(&r, &w, nullptr, 0);
    u64 f = CreateFileA("log.txt", WRITE, 0, nullptr, 2, 0, 0);
    si.standard[0] = r;
    si.standard[1] = f;
    si.standard[2] = w;
    u32 copies = g_fake.standard_copies;
    expect(run("tool") && got.standard[0].kind == Standard::Handle && got.standard[1].kind == Standard::Handle && got.standard[2].kind == Standard::Handle && g_fake.standard_copies == copies && open_handles() == before + 3, "io: the three streams are copies, and the parent keeps its own");
    u32 n = 0;
    expect(WriteFile(f, "x", 1, &n, nullptr) == 1 && g_extra.files[(f - FILE_HANDLE_BASE) / 4].shared, "io: a file given to a child is written at its end from then on");
    drop();
    si.standard[0] = 0;
    si.standard[1] = INVALID_HANDLE;
    si.standard[2] = 0x9999;
    expect(run("tool") && got.standard[0].kind == Standard::Null && got.standard[1].kind == Standard::Null && got.standard[2].kind == Standard::Null, "io: handles that are nothing become the null device");
    drop();
    u64 error_copy = 0;
    DuplicateHandle(~0ull, HANDLE_STDERR, ~0ull, &error_copy, 0, 1, 2);
    si.standard[2] = error_copy;
    expect(run("tool") && got.standard[2].kind == Standard::Handle && g_fake.standard_copies == copies + 1, "io: a duplicate of a standard handle is that stream");
    drop();
    si.flags = 0;
    SetStdHandle(0xFFFFFFF5u, w);
    expect(run("tool") && got.standard[0].kind == Standard::Null && got.standard[1].kind == Standard::Handle && g_fake.standard_copies == copies + 3, "io: without handles of its own a child gets the parent's current ones");
    drop();
    SetStdHandle(0xFFFFFFF5u, HANDLE_STDOUT);
    CloseHandle(r);
    CloseHandle(w);
    CloseHandle(f);
    CloseHandle(error_copy);
    expect(open_handles() == before, "io: no copy is left behind");

    u32 objects_before = objects_used();
    const struct { i64 result; u32 error; } failures[] = { { FS_NOT_FOUND, ERROR_FILE_NOT_FOUND }, { FS_DENIED, ERROR_ACCESS_DENIED }, { CHILD_TOO_MUCH_TEXT, ERROR_FILENAME_EXCED_RANGE }, { FS_FAILED, ERROR_NOT_ENOUGH_MEMORY } };
    for (const auto& each : failures) {
        g_fake.start_result = each.result;
        expect(failed_with(run("tool"), each.error) && open_handles() == before && objects_used() == objects_before && !io::g_state.children[0].used, "io: a start that the host refuses is reported and leaves nothing");
    }
    g_fake.start_result = 0;

    g_fake.starts = 0;
    u32 code = 0;
    expect(run("tool") && GetExitCodeProcess(pi.process, &code) == 1 && code == 259 && GetExitCodeThread(pi.thread, &code) == 1 && code == 259 && WaitForSingleObject(pi.process, 0) == WAIT_TIMEOUT && sync::load(&sync::g_sync.outside) == 1 && GetProcessId(pi.process) == pi.process_id && GetProcessId(~0ull) == GetCurrentProcessId() && GetProcessId(0x9999) == 0,
           "io: a running child is active");
    g_fake.child_status[0] = static_cast<i32>(0xC0000005u);
    g_fake.child_done[0] = true;
    pump();
    expect(GetExitCodeProcess(pi.process, &code) == 1 && code == 0xC0000005u && GetExitCodeThread(pi.thread, &code) == 1 && code == 0xC0000005u && WaitForSingleObject(pi.process, 0) == WAIT_OBJECT_0 && WaitForSingleObject(pi.thread, 0) == WAIT_OBJECT_0 && open_handles() == before && sync::load(&sync::g_sync.outside) == 0 && failed_with(TerminateProcess(pi.process, 1), ERROR_ACCESS_DENIED),
           "io: when it ends its code is kept, its host handle is closed, and it cannot be ended again");
    drop();
    g_fake.starts = 0;
    run("tool");
    CloseHandle(pi.process);
    CloseHandle(pi.thread);
    pump();
    bool held = open_handles() == before + 1 && io::g_state.children[0].used;
    g_fake.child_done[0] = true;
    pump();
    expect(held && open_handles() == before && !io::g_state.children[0].used, "io: a child nobody holds a handle to runs on until it ends");
    g_fake.child_done[0] = false;
    g_fake.starts = 0;
    run("tool", CREATE_NEW_PROCESS_GROUP);
    expect(failed_with(GenerateConsoleCtrlEvent(1, 12345), ERROR_INVALID_PARAMETER) && failed_with(GenerateConsoleCtrlEvent(0, 0), ERROR_NOT_SUPPORTED) && GenerateConsoleCtrlEvent(1, pi.process_id) == 1 && g_fake.kills == 1, "io: a break sent to a child's group ends it");
    pump();
    expect(GetExitCodeProcess(pi.process, &code) == 1 && code == STATUS_CONTROL_C_EXIT, "io: with the code Windows gives it");
    drop();
    g_fake.child_done[0] = false;
    g_fake.starts = 0;
    run("tool");
    expect(TerminateProcess(pi.process, 88) == 1 && failed_with(TerminateProcess(pi.process, 89), ERROR_ACCESS_DENIED) && GetExitCodeProcess(pi.process, &code) == 1 && code == 259, "io: a child that is being ended is still running");
    pump();
    expect(GetExitCodeProcess(pi.process, &code) == 1 && code == 88 && failed_with(GetExitCodeProcess(pi.process, nullptr), ERROR_INVALID_PARAMETER) && failed_with(GetExitCodeProcess(pi.thread, &code), ERROR_INVALID_HANDLE) && GetExitCodeProcess(~0ull, &code) == 1 && code == 259, "io: and then has the code it was given");
    drop();

    u64 held_handles[2 * io::MAX_CHILDREN];
    u32 children = 0;
    while (children < io::MAX_CHILDREN && run("tool")) {
        held_handles[children * 2] = pi.process;
        held_handles[children * 2 + 1] = pi.thread;
        ++children;
    }
    expect(children == io::MAX_CHILDREN && failed_with(run("tool"), ERROR_NOT_ENOUGH_MEMORY) && sync::load(&sync::g_sync.outside) == io::MAX_CHILDREN, "io: 48 children fit");
    for (bool& d : g_fake.child_done) d = true;
    pump();
    for (u32 i = 0; i < 2 * children; ++i) CloseHandle(held_handles[i]);
    expect(open_handles() == before && !io::g_state.children[io::MAX_CHILDREN - 1].used, "io: and all are given back");
    Runtime none = rt;
    none.child_start = nullptr;
    g_runtime = &none;
    expect(failed_with(run("tool"), ERROR_NOT_SUPPORTED), "io: a host without processes says so");
    g_runtime = &rt;
    expect(failed_with(CreateProcessA(nullptr, nullptr, nullptr, nullptr, 0, 0, nullptr, nullptr, &si, &pi), ERROR_INVALID_PARAMETER) && failed_with(CreateProcessA("tool.exe", nullptr, nullptr, nullptr, 0, 0, nullptr, nullptr, nullptr, &pi), ERROR_INVALID_PARAMETER) && failed_with(CreateProcessA("tool.exe", nullptr, nullptr, nullptr, 0, 0, nullptr, nullptr, &si, nullptr), ERROR_INVALID_PARAMETER),
           "io: a start needs a program and both records");
}

void run() {
    static Runtime rt = g_recording;
    rt.reserve = &thr::reserve;
    rt.clock = &thr::clock;
    rt.futex_wait = &linux_threads::futex_wait;
    rt.futex_wake = &linux_threads::futex_wake;
    rt.set_teb = &linux_threads::set_teb;
    rt.unmap = &unmap;
    rt.spawn = &no_spawn;
    linux_threads::install_memory(rt);
    rt.file_open = &program_open;
    rt.file_read = &program_read;
    rt.file_close = &program_close;
    rt.fs_open = &mem_fs_open;
    rt.fs_create = &mem_fs_create;
    rt.fs_read = &mem_fs_read;
    rt.fs_write = &mem_fs_write;
    rt.fs_resize = &mem_fs_resize;
    rt.fs_close = &mem_fs_close;
    rt.fs_stat = &mem_fs_stat;
    rt.fs_remove = &mem_fs_remove;
    rt.fs_rename = &mem_fs_rename;
    rt.fs_entry = &mem_fs_entry;
    rt.pipe_make = &pipe_make;
    rt.pipe_read = &pipe_read;
    rt.pipe_write = &pipe_write;
    rt.handle_copy = &handle_copy;
    rt.handle_close = &handle_close;
    rt.io_wait = &io_wait;
    rt.standard_copy = &standard_copy;
    rt.file_copy = &file_copy;
    rt.child_start = &child_start;
    rt.child_status = &child_status;
    rt.child_kill = &child_kill;
    memory::reset();
    pipe_tests(rt);
    named_tests(rt);
    overlapped_tests(rt);
    mapping_tests(rt);
    deadlock_tests(rt);
    handle_tests(rt);
    child_tests(rt);
    fresh(&rt);
    sync::reset();
    g_runtime = &g_recording;
}

}
