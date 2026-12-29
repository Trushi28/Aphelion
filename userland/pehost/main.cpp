#include <aphelion.hpp>
#include <begin.hpp>
#include <song.hpp>
#include <cosmos/fileabi.hpp>
#include <cosmos/handleabi.hpp>
#include "call.hpp"
#include "host.hpp"
#include "tables.hpp"
#include "win32x.hpp"

#ifndef __i386__
asm(R"(
.text
.globl pehost_trap_entry
.type pehost_trap_entry,@function
pehost_trap_entry:
    subq $520, %rsp
    fxsave (%rsp)
    movq %rsp, %rsi
    callq pehost_trap
    ud2
.size pehost_trap_entry, .-pehost_trap_entry
)");
#endif

extern "C" const u8 pehost_trap_entry[];
#ifdef __i386__
extern "C" const u8 pehost_thread_entry[];
#endif
extern "C" const u8 __text_end[];
extern "C" const u8 __code_end[];
extern "C" const u8 __frame_table[];

namespace {

bool set_teb_hook(void* teb);

constexpr bool NARROW = sizeof(void*) == 4;
constexpr u64 CODE_AT = NARROW ? userabi::NARROW_CODE_BASE : userabi::HIGH_CODE_BASE;
constexpr u32 TRAP_STACK = 4096;

struct alignas(16) TrapArea {
    trapabi::Record record;
    u8 stack[TRAP_STACK];
};

TrapArea g_traps[pehost::sync::MAX_SLOTS + 1];

bool arm_thread(const pehost::Teb* teb) {
    u64 slot = teb->host_slot;
    if (slot > pehost::sync::IO_SLOT) return false;
    TrapArea& area = g_traps[slot];
    return sys::trap_thread(reinterpret_cast<u64>(&area.record), reinterpret_cast<u64>(area.stack + TRAP_STACK)) == 0;
}

bool set_teb_hook(void* teb) {
    const u64 at = reinterpret_cast<u64>(teb);
    return (NARROW ? sys::set_fs_base(at) : sys::set_gs_base(at)) == 0 && arm_thread(static_cast<const pehost::Teb*>(teb));
}

const u8* frame_table(u64 pc) { return !NARROW && pc >= CODE_AT && pc < reinterpret_cast<u64>(__text_end) ? __frame_table : nullptr; }

constexpr u64 IMAGE_AT = NARROW ? 0 : 0x100100000000ull;
constexpr u64 MAX_FILE = 16ull << 20;
constexpr u64 RW = 3;
constexpr u64 RIGHT_READ = 1;
constexpr u64 PAGE = pehost::PAGE;

struct Platform {
    u8* reserve(u64 bytes, bool image) {
        u64 pages = (bytes + PAGE - 1) / PAGE;
        u64 vmo = 0;
        if (sys::vmo_create(pages, &vmo) != 0) return nullptr;
        i64 at = sys::vm_map(vmo, image ? IMAGE_AT : 0, 0, pages, RW);
        sys::handle_close(vmo);
        return at > 0 ? reinterpret_cast<u8*>(at) : nullptr;
    }
    u8* reserve_at(u64 at, u64 bytes) {
        const u64 pages = (bytes + PAGE - 1) / PAGE;
        u64 vmo = 0;
        if (sys::vmo_create(pages, &vmo) != 0) return nullptr;
        const i64 got = sys::vm_map(vmo, at, 0, pages, RW);
        sys::handle_close(vmo);
        return got == static_cast<i64>(at) ? reinterpret_cast<u8*>(at) : nullptr;
    }
    bool release(u8* at, u64 bytes) { return sys::vm_unmap(reinterpret_cast<u64>(at), (bytes + PAGE - 1) / PAGE) == 0; }
    bool protect(u8* at, u64 bytes, u32 prot) { return sys::vm_protect(reinterpret_cast<u64>(at), bytes / PAGE, prot) == 0; }
    bool set_teb(pehost::Teb* teb) { return set_teb_hook(teb); }
    u64 thread_id() { return static_cast<u64>(sys::gettid()); }
    void log(const char* text) {
        output::write(text, length_of(text));
        output::write("\n", 1);
    }
    u64 call(void* function, u64 a, u64 b, u64 c, void* top) { return pehost_call3(function, a, b, c, top); }
};

void exit_process(u32 code) {
    pehost::console::leave_screens();
    sys::exit(static_cast<i32>(code));
}

u8* reserve_memory(u64 bytes) {
    u64 pages = (bytes + PAGE - 1) / PAGE;
    u64 vmo = 0;
    if (sys::vmo_create(pages, &vmo) != 0) return nullptr;
    i64 at = sys::vm_map(vmo, 0, 0, pages, RW);
    sys::handle_close(vmo);
    return at > 0 ? reinterpret_cast<u8*>(at) : nullptr;
}

bool protect_memory(u8* at, u64 bytes, u32 prot) { return sys::vm_protect(reinterpret_cast<u64>(at), bytes / PAGE, prot) == 0; }

void sleep_ms(u32 milliseconds) {
    static u64 pair[2];
    if (milliseconds == 0) {
        sys::yield();
        return;
    }
    if (pair[0] == 0 && sys::pipe_create(16, pair) != 0) {
        pair[0] = 0;
        return;
    }
    struct {
        u64 handle;
        u32 want;
        u32 got;
    } entry = { pair[0], 1, 0 };
    sys::handle_wait(&entry, 1, milliseconds == 0xFFFFFFFFu ? ~0ull : milliseconds);
}

void say(const char* text) { output::write(text, length_of(text)); }

i64 write_console(u32 stream, const void* data, u32 length) { return stream == 2 ? output::write_error(data, length) : output::write(data, length); }

u64 g_directory = 0;

u8* read_file(const char* name, u64* size) {
    if (g_directory == 0) return nullptr;
    u64 length = length_of(name);
    if (length == 0 || length > fileabi::MAX_PATH) return nullptr;
    u64 handle = 0;
    if (sys::file_open(g_directory, name, length, RIGHT_READ, &handle) != 0) return nullptr;
    fileabi::Stat st{};
    u8* buffer = nullptr;
    if (sys::file_stat(handle, &st) == 0 && st.kind == fileabi::KIND_FILE && st.size != 0 && st.size <= MAX_FILE) {
        buffer = reserve_memory(st.size);
        if (buffer) {
            u64 have = 0;
            while (have < st.size) {
                i64 n = sys::file_read(handle, have, buffer + have, st.size - have);
                if (n <= 0) break;
                have += static_cast<u64>(n);
            }
            if (have == st.size) {
                *size = st.size;
            } else {
                sys::vm_unmap(reinterpret_cast<u64>(buffer), (st.size + PAGE - 1) / PAGE);
                buffer = nullptr;
            }
        }
    }
    sys::handle_close(handle);
    return buffer;
}

void unmap_memory(u8* at, u64 bytes) { sys::vm_unmap(reinterpret_cast<u64>(at), (bytes + PAGE - 1) / PAGE); }

bool read_clock(pehost::Clock* out) {
    userabi::ClockRecord record{};
    if (sys::clock(&record) != 0) return false;
    out->counter = sys::clock_ns() / 100;
    out->frequency = 10000000;
    out->wall_valid = (record.flags & userabi::CLOCK_WALL_VALID) != 0;
    out->wall_ms = out->wall_valid ? record.wall_ms : 0;
    out->uptime_ms = record.uptime_ms;
    out->cores = static_cast<u32>(record.flags >> userabi::CLOCK_CORES_SHIFT) & userabi::CLOCK_CORES_MASK;
    return true;
}

constexpr u32 MAX_FILES = 64;
u64 g_files[MAX_FILES];

i64 file_open_hook(const char* name, u64* size) {
    if (g_directory == 0) return -1;
    u64 length = length_of(name);
    if (!fileabi::path_len_ok(length)) return -1;
    u32 slot = 0;
    while (slot < MAX_FILES && g_files[slot] != 0) ++slot;
    if (slot == MAX_FILES) return -1;
    u64 handle = 0;
    if (sys::file_open(g_directory, name, length, RIGHT_READ, &handle) != 0) return -1;
    fileabi::Stat st{};
    if (sys::file_stat(handle, &st) != 0 || st.kind != fileabi::KIND_FILE) {
        sys::handle_close(handle);
        return -1;
    }
    g_files[slot] = handle;
    *size = st.size;
    return slot;
}

i64 file_read_hook(i64 slot, u64 offset, void* buffer, u64 length) {
    if (slot < 0 || slot >= MAX_FILES || g_files[slot] == 0) return -1;
    return sys::file_read(g_files[slot], offset, buffer, length);
}

void file_close_hook(i64 slot) {
    if (slot < 0 || slot >= MAX_FILES || g_files[slot] == 0) return;
    sys::handle_close(g_files[slot]);
    g_files[slot] = 0;
}

u64 g_directory_listing = 0;

i32 dir_entry_hook(u64 index, char* name, u32 capacity, u64* size, u64* mtime_ms, bool* directory) {
    if (g_directory == 0 || capacity == 0) return 0;
    if (index == 0 || g_directory_listing == 0) {
        u64 fresh = 0;
        if (sys::dir_list(g_directory, &fresh) < 0) return 0;
        if (g_directory_listing != 0) sys::handle_close(g_directory_listing);
        g_directory_listing = fresh;
    }
    fileabi::DirEntry entry{};
    if (sys::dir_entry(g_directory_listing, index, &entry) != 0) return 0;
    u32 n = 0;
    while (entry.name[n] && n + 1 < capacity) {
        name[n] = entry.name[n];
        ++n;
    }
    name[n] = 0;
    *size = entry.size;
    *mtime_ms = entry.mtime_ms;
    *directory = entry.kind == fileabi::KIND_DIRECTORY;
    return 1;
}

u64 g_work = 0;
u64 g_work_delegate = 0;

struct WorkFile {
    u64 handle;
    bool owned;
    u64 listing;
};

WorkFile g_work_files[MAX_FILES];

u64 work_rights(u32 want) {
    u64 rights = g_work_delegate;
    if (want & pehost::FS_WANT_READ) rights |= 1;
    if (want & pehost::FS_WANT_WRITE) rights |= 2 | 4;
    if (want & pehost::FS_WANT_LIST) rights |= 8;
    return rights;
}

i64 work_slot(u64 handle, bool owned) {
    for (u32 slot = 0; slot < MAX_FILES; ++slot) {
        if (g_work_files[slot].handle == 0) {
            g_work_files[slot] = WorkFile{ handle, owned, 0 };
            return slot;
        }
    }
    return -1;
}

bool work_free_slot() {
    for (u32 slot = 0; slot < MAX_FILES; ++slot) {
        if (g_work_files[slot].handle == 0) return true;
    }
    return false;
}

u64 work_handle(i64 slot) {
    if (slot < 0 || slot >= MAX_FILES) return 0;
    return g_work_files[slot].handle;
}

bool work_info(u64 handle, pehost::FsInfo* info) {
    fileabi::Stat st{};
    if (sys::file_stat(handle, &st) != 0) return false;
    info->size = st.size;
    info->mtime_ms = st.mtime_ms;
    info->kind = st.kind == fileabi::KIND_DIRECTORY ? pehost::FS_DIRECTORY : pehost::FS_FILE;
    info->reserved = 0;
    return true;
}

i64 work_adopt(u64 handle, bool owned, pehost::FsInfo* info) {
    if (!work_info(handle, info)) {
        if (owned) sys::handle_close(handle);
        return pehost::FS_FAILED;
    }
    i64 slot = work_slot(handle, owned);
    if (slot < 0) {
        if (owned) sys::handle_close(handle);
        return pehost::FS_NO_SPACE;
    }
    return slot;
}

i64 fs_open_hook(const char* path, u32 want, pehost::FsInfo* info) {
    if (g_work == 0) return pehost::FS_DENIED;
    if (!work_free_slot()) return pehost::FS_NO_SPACE;
    u64 length = length_of(path);
    if (length == 0) return work_adopt(g_work, false, info);
    if (!fileabi::path_len_ok(length)) return pehost::FS_NOT_FOUND;
    u64 handle = 0;
    i64 e = sys::file_open(g_work, path, length, work_rights(want), &handle);
    if (e != 0) return e < 0 ? e : pehost::FS_FAILED;
    return work_adopt(handle, true, info);
}

i64 fs_create_hook(const char* path, u32 directory, u32 want, pehost::FsInfo* info) {
    if (g_work == 0) return pehost::FS_DENIED;
    u64 length = length_of(path);
    if (!fileabi::path_len_ok(length)) return pehost::FS_NOT_FOUND;
    u64 handle = 0;
    if (directory) {
        i64 e = sys::file_create(g_work, path, length, 0, fileabi::CREATE_DIRECTORY, &handle);
        return e == 0 ? 0 : (e < 0 ? e : pehost::FS_FAILED);
    }
    if (!work_free_slot()) return pehost::FS_NO_SPACE;
    i64 e = sys::file_create(g_work, path, length, work_rights(want), 0, &handle);
    if (e != 0) return e < 0 ? e : pehost::FS_FAILED;
    return work_adopt(handle, true, info);
}

i64 fs_read_hook(i64 slot, u64 offset, void* buffer, u64 length) {
    u64 handle = work_handle(slot);
    return handle ? sys::file_read(handle, offset, buffer, length) : pehost::FS_FAILED;
}

i64 fs_write_hook(i64 slot, u64 offset, const void* buffer, u64 length) {
    u64 handle = work_handle(slot);
    return handle ? sys::file_write(handle, offset, buffer, length) : pehost::FS_FAILED;
}

i64 fs_resize_hook(i64 slot, u64 size) {
    u64 handle = work_handle(slot);
    return handle ? sys::file_resize(handle, size) : pehost::FS_FAILED;
}

i64 fs_set_time_hook(i64 slot, u64 mtime_ms) {
    u64 handle = work_handle(slot);
    return handle ? sys::file_set_time(handle, mtime_ms) : pehost::FS_FAILED;
}

void fs_close_hook(i64 slot) {
    if (slot < 0 || slot >= MAX_FILES || g_work_files[slot].handle == 0) return;
    if (g_work_files[slot].owned) sys::handle_close(g_work_files[slot].handle);
    if (g_work_files[slot].listing != 0) sys::handle_close(g_work_files[slot].listing);
    g_work_files[slot] = WorkFile{};
}

i64 fs_stat_hook(i64 slot, pehost::FsInfo* info) {
    u64 handle = work_handle(slot);
    return handle && work_info(handle, info) ? 0 : pehost::FS_FAILED;
}

i64 fs_remove_hook(const char* path, u32 directory) {
    if (g_work == 0) return pehost::FS_DENIED;
    u64 length = length_of(path);
    if (!fileabi::path_len_ok(length)) return pehost::FS_NOT_FOUND;
    return sys::file_unlink(g_work, path, length, directory ? fileabi::UNLINK_DIRECTORY : 0);
}

i64 fs_rename_hook(const char* from, const char* to, u32 replace) {
    if (g_work == 0) return pehost::FS_DENIED;
    u64 from_length = length_of(from);
    u64 to_length = length_of(to);
    if (!fileabi::path_len_ok(from_length) || !fileabi::path_len_ok(to_length)) return pehost::FS_NOT_FOUND;
    return sys::file_rename(g_work, from, from_length, to, to_length, fileabi::RENAME_UNWRITTEN | (replace ? fileabi::RENAME_REPLACE : 0));
}

i32 fs_entry_hook(i64 slot, u64 index, char* name, u32 capacity, pehost::FsInfo* info) {
    u64 handle = work_handle(slot);
    if (handle == 0 || capacity == 0) return -1;
    u64& listing = g_work_files[slot].listing;
    if (listing == 0 && sys::dir_list(handle, &listing) < 0) return -1;
    fileabi::DirEntry entry{};
    i64 r = sys::dir_entry(listing, index, &entry);
    if (r != 0) return r > 0 ? 1 : -1;
    u32 n = 0;
    while (entry.name[n] && n + 1 < capacity) {
        name[n] = entry.name[n];
        ++n;
    }
    name[n] = 0;
    info->size = entry.size;
    info->mtime_ms = entry.mtime_ms;
    info->kind = entry.kind == fileabi::KIND_DIRECTORY ? pehost::FS_DIRECTORY : pehost::FS_FILE;
    info->reserved = 0;
    return 0;
}

constexpr u64 RIGHT_ENUMERATE = 8;
constexpr u64 RIGHT_DELEGATE = 256;
constexpr u64 RIGHT_EXECUTE = 512;
constexpr u64 RIGHTS_ALL = lens::RIGHTS_ALL_BITS;

u64 g_stdin = 0;
u64 g_stdin_position = 0;
bool g_stdin_null = false;

i64 read_stdin_hook(void* buffer, u32 length) {
    if (g_stdin_null) return 0;
    if (g_stdin == 0) return -1;
    u64 want = length < fileabi::MAX_IO ? length : fileabi::MAX_IO;
    for (;;) {
        i64 n = sys::file_read(g_stdin, g_stdin_position, buffer, want);
        if (n > 0) g_stdin_position += static_cast<u64>(n);
        if (n != handleabi::ERR_AGAIN) return n;
        handleabi::WaitEntry entry{ g_stdin, handleabi::WAIT_READABLE | handleabi::WAIT_HANGUP, 0 };
        i64 waited = sys::handle_wait(&entry, 1, handleabi::WAIT_FOREVER);
        if (waited < 0) return waited;
    }
}

i64 pipe_make_hook(u64 bytes, u64* reader, u64* writer) {
    u64 pair[2] = {};
    i64 e = sys::pipe_create(bytes, pair);
    if (e != 0) return e;
    *reader = pair[0];
    *writer = pair[1];
    return 0;
}

i64 pipe_read_hook(u64 handle, void* buffer, u64 length) { return sys::file_read(handle, 0, buffer, length < fileabi::MAX_IO ? length : fileabi::MAX_IO); }

i64 pipe_write_hook(u64 handle, const void* buffer, u64 length) { return sys::file_write(handle, 0, buffer, length < fileabi::MAX_IO ? length : fileabi::MAX_IO); }

i64 handle_copy_hook(u64 handle, u64* out) { return sys::handle_narrow(handle, RIGHTS_ALL, out); }

void handle_close_hook(u64 handle) { sys::handle_close(handle); }

static_assert(sizeof(pehost::IoWait) == sizeof(handleabi::WaitEntry) && pehost::IO_WAIT_MAX == handleabi::MAX_WAIT_ENTRIES);
static_assert(pehost::IO_READABLE == handleabi::WAIT_READABLE && pehost::IO_WRITABLE == handleabi::WAIT_WRITABLE && pehost::IO_HANGUP == handleabi::WAIT_HANGUP);
static_assert(pehost::FS_AT_END == fileabi::AT_END);
static_assert(pehost::IO_AGAIN == handleabi::ERR_AGAIN && pehost::IO_CLOSED == handleabi::ERR_CLOSED && pehost::CHILD_TOO_MUCH_TEXT == handleabi::ERR_TOOBIG);

i64 io_wait_hook(pehost::IoWait* entries, u32 count, u64 timeout_ms) {
    i64 r = sys::handle_wait(entries, count, timeout_ms);
    return r == handleabi::ERR_TIMEDOUT ? 0 : r;
}

pehost::StandardHandle copy_of(u64 handle, bool null) {
    if (null) return { pehost::Standard::Null, 0 };
    u64 copy = 0;
    if (handle == 0 || handle_copy_hook(handle, &copy) != 0) return {};
    return { pehost::Standard::Handle, copy };
}

i64 pipe_peek_hook(u64 handle, u64 skip, void* buffer, u64 length) { return sys::file_read(handle, fileabi::PEEK | skip, buffer, length < fileabi::MAX_IO ? length : fileabi::MAX_IO); }

u64 g_console_page = 0;

pehost::StandardHandle standard_copy_hook(u32 stream) {
    if (stream == 0) return copy_of(g_stdin, g_stdin_null);
    const output::Sink& sink = stream == 2 && output::g_apart ? output::g_errors : output::g_out;
    return copy_of(sink.handle, sink.discard);
}

i64 file_copy_hook(i64 slot, u64* out) {
    u64 handle = work_handle(slot);
    return handle ? handle_copy_hook(handle, out) : pehost::FS_FAILED;
}

u64 g_host = 0;
u64 g_partner = 0;
u64 g_panes = 0;

struct Bundle {
    u64 slot[startup::SLOT_COUNT] = {};

    Bundle() = default;
    Bundle(const Bundle&) = delete;
    Bundle& operator=(const Bundle&) = delete;
    ~Bundle() {
        for (u64 h : slot)
            if (h) sys::handle_close(h);
    }

    u32 present() const {
        u32 mask = 0;
        for (u32 i = 0; i < startup::SLOT_COUNT; ++i) mask |= slot[i] ? 1u << i : 0;
        return mask;
    }

    i64 send(u64 channel, const u8* message, u32 length) {
        u64 list[startup::MAX_HANDLES];
        u32 count = 0;
        for (u64 h : slot)
            if (h) list[count++] = h;
        i64 e = sys::channel_send(channel, message, length, list, count);
        if (e != 0) return e;
        for (u64& h : slot) h = 0;
        return 0;
    }
};

i64 text_object(const startup::Strings& strings, u32 bytes, u64* out) {
    u64 pages = (static_cast<u64>(bytes) + PAGE - 1) / PAGE;
    i64 e = sys::vmo_create(pages, out);
    if (e != 0) return e;
    i64 at = sys::vm_map(*out, 0, 0, pages, RW);
    if (at <= 0) return at < 0 ? at : pehost::FS_FAILED;
    u8* to = reinterpret_cast<u8*>(at);
    startup::write_text(strings, [&](u8 b) { *to++ = b; });
    sys::vm_unmap(static_cast<u64>(at), pages);
    return 0;
}

i64 open_place(const pehost::ChildStart& start, u64 base, u64* out) {
    constexpr u64 WANTED = RIGHT_READ | RIGHT_ENUMERATE | RIGHT_DELEGATE;
    u64 rights = WANTED | (static_cast<u64>(sys::handle_info(base)) & RIGHT_EXECUTE);
    u64 parent = static_cast<u64>(start.name - start.program);
    return parent < 2 ? sys::handle_narrow(base, rights, out) : sys::file_open(base, start.program, parent - 1, rights, out);
}

bool other_size(u64 program) {
    const bool narrow = pe::narrow_program([program](u64 at, u8* to, usize n) {
        const i64 got = sys::file_read(program, at, to, n);
        return got > 0 ? static_cast<usize>(got) : 0;
    });
    return narrow != NARROW;
}

i64 child_start_hook(const pehost::ChildStart& start, u64* process) {
    Bundle bundle;
    startup::Strings strings;
    const u32 streams[3] = { startup::STDIN, startup::STDOUT, startup::STDERR };
    const u16 nulls[3] = { startup::FLAG_NULL_INPUT, startup::FLAG_NULL_OUTPUT, startup::FLAG_NULL_ERRORS };
    const u16 terminals[3] = { startup::FLAG_TERMINAL_INPUT, startup::FLAG_TERMINAL_OUTPUT, startup::FLAG_TERMINAL_ERRORS };
    for (u32 i = 0; i < 3; ++i) {
        if (start.standard[i].kind == pehost::Standard::Handle) bundle.slot[streams[i]] = start.standard[i].handle;
        if (start.standard[i].kind == pehost::Standard::Null) strings.nulls = static_cast<u16>(strings.nulls | nulls[i]);
        if (start.standard[i].terminal) strings.terminals = static_cast<u16>(strings.terminals | terminals[i]);
    }
    strings.ignore_interrupts = start.ignore_interrupts;
    u64 base = start.from_program_directory ? g_directory : g_work;
    if (g_host == 0 || base == 0) return pehost::FS_DENIED;
    i64 e = sys::file_open(base, start.program, length_of(start.program), RIGHT_READ | RIGHT_DELEGATE, &bundle.slot[startup::PROGRAM]);
    if (e == 0) e = open_place(start, base, &bundle.slot[startup::DIRECTORY]);
    if (e == 0 && g_work) e = handle_copy_hook(g_work, &bundle.slot[startup::WORK]);
    u64 host = g_host;
    u64 partner = g_partner;
    if (e == 0 && other_size(bundle.slot[startup::PROGRAM])) {
        if (partner == 0) return pehost::FS_DENIED;
        host = g_partner;
        partner = g_host;
    }
    if (e == 0) e = handle_copy_hook(host, &bundle.slot[startup::HOST]);
    if (e == 0 && partner) e = handle_copy_hook(partner, &bundle.slot[startup::PARTNER]);
    if (e == 0 && strings.terminals) {
        strings.columns = pehost::console::g_console.page->columns;
        strings.rows = pehost::console::g_console.page->rows;
        e = handle_copy_hook(pehost::console::g_console.keys, &bundle.slot[startup::KEYS]);
        if (e == 0) e = handle_copy_hook(g_console_page, &bundle.slot[startup::SHARED]);
    }
    if (e == 0 && voice::g_line) e = handle_copy_hook(voice::g_line, &bundle.slot[startup::SOUND]);
    if (e == 0 && g_panes) e = handle_copy_hook(g_panes, &bundle.slot[startup::PANES]);
    if (e == 0 && cometline::g_line) e = handle_copy_hook(cometline::g_line, &bundle.slot[startup::COMET]);
    if (e != 0) return e;

    const char* argv[startup::COMMAND_LINE_STRINGS] = { start.name, start.command_line };
    strings.argv = argv;
    strings.argc = startup::COMMAND_LINE_STRINGS;
    strings.command_line = true;
    strings.env = start.environment;
    strings.envc = start.environment_count;
    strings.start_at = start.directory && start.directory[0] ? start.directory : nullptr;
    u32 text = 0;
    i32 measured = startup::measure(strings, &text);
    if (measured != startup::OK) return measured == startup::ERR_MALFORMED ? pehost::FS_FAILED : pehost::CHILD_TOO_MUCH_TEXT;
    if (text > startup::MAX_TEXT && (e = text_object(strings, text, &bundle.slot[startup::TEXT])) != 0) return e;
    u8 message[startup::MAX_MESSAGE];
    u32 length = 0;
    if (startup::encode(strings, bundle.present(), message, sizeof(message), &length) != startup::OK) return pehost::FS_FAILED;

    u64 ends[2] = {};
    e = sys::channel_create(ends);
    if (e != 0) return e;
    e = bundle.send(ends[0], message, length);
    if (e == 0) e = sys::process_create(host, ends[1], process);
    if (e != 0) sys::handle_close(ends[1]);
    sys::handle_close(ends[0]);
    return e;
}

i64 child_status_hook(u64 process, i64* status) { return sys::process_status(process, status); }

i64 child_kill_hook(u64 process) { return sys::process_kill(process); }

constexpr pehost::NetDoor NET_DOOR{
    [](handleabi::WaitEntry* e, u64 count, u64 ms) { return sys::handle_wait(e, count, ms); },
    [](u64 h) { return sys::handle_close(h); },
    [](u64* pair) { return sys::channel_create(pair); },
    [](u64 h, const void* b, u64 n, const u64* given, u64 count) { return sys::channel_send(h, b, n, given, count); },
    [](u64 h, void* b, u64 room, u64* given, u64 count, bool wait) { return sys::channel_recv(h, b, room, given, count, wait); },
    [](u64 bytes, u64 flags, u64* pair) { return sys::cord_create(bytes, flags, pair); },
    [](u64 h, u64 how) { return sys::cord_finish(h, how); },
    [](u64 h, fileabi::Stat* st) { return sys::file_stat(h, st); },
    [](u64 h, u64 offset, void* to, u64 n) { return sys::file_read(h, offset, to, n); },
    [](u64 h, u64 offset, const void* from, u64 n) { return sys::file_write(h, offset, from, n); },
};

void install_io(pehost::Runtime& r) {
    r.net = &NET_DOOR;
    r.pipe_make = &pipe_make_hook;
    r.pipe_read = &pipe_read_hook;
    r.pipe_write = &pipe_write_hook;
    r.pipe_peek = &pipe_peek_hook;
    r.handle_copy = &handle_copy_hook;
    r.handle_close = &handle_close_hook;
    r.io_wait = &io_wait_hook;
    r.standard_copy = &standard_copy_hook;
    r.file_copy = &file_copy_hook;
    r.child_start = &child_start_hook;
    r.child_status = &child_status_hook;
    r.child_kill = &child_kill_hook;
}

i32 futex_wait_hook(volatile u32* word, u32 expected, u64 timeout_ms) {
    i64 r = sys::futex_wait(word, expected, timeout_ms);
    return r == handleabi::ERR_TIMEDOUT ? 1 : 0;
}

void futex_wake_hook(volatile u32* word) { sys::futex_wake(word, 0x7FFFFFFF); }

bool spawn_hook(void (*entry)(u64), u64 argument, u8* stack_top) {
#ifdef __i386__
    *reinterpret_cast<void (**)(u64)>(stack_top) = entry;
    entry = reinterpret_cast<void (*)(u64)>(pehost_thread_entry);
#endif
    return sys::thread_create(entry, reinterpret_cast<u64>(stack_top), argument) > 0;
}

bool place_hook(u64 at, u64 bytes, u32 prot) {
    u64 vmo = 0;
    if (sys::vmo_create(bytes / PAGE, &vmo) != 0) return false;
    i64 r = sys::vm_map(vmo, at, 0, bytes / PAGE, prot);
    sys::handle_close(vmo);
    return r == static_cast<i64>(at);
}

bool share_create_hook(u64 bytes, u64* share) { return sys::vmo_create(bytes / PAGE, share) == 0; }

bool share_map_hook(u64 share, u64 at, u64 offset, u64 bytes, u32 prot) { return sys::vm_map(share, at, offset / PAGE, bytes / PAGE, prot) == static_cast<i64>(at); }

void share_close_hook(u64 share) { sys::handle_close(share); }

u8* sheet_make_hook(u64 bytes, u64* object) {
    const u64 pages = (bytes + PAGE - 1) / PAGE;
    if (sys::vmo_create(pages, object) != 0) return nullptr;
    const i64 at = sys::vm_map(*object, 0, 0, pages, RW);
    if (at > 0) return reinterpret_cast<u8*>(at);
    sys::handle_close(*object);
    return nullptr;
}

const u8* object_map_hook(u64 object, u64* bytes) {
    const i64 pages = sys::vmo_size(object);
    const i64 at = pages > 0 ? sys::vm_map(object, 0, 0, static_cast<u64>(pages), 1) : 0;
    *bytes = at > 0 ? static_cast<u64>(pages) * PAGE : 0;
    return at > 0 ? reinterpret_cast<const u8*>(at) : nullptr;
}

pehost::Runtime g_runtime = { &exit_process, &write_console, &reserve_memory, &protect_memory, &sleep_ms, &read_file, &unmap_memory,
                              &read_clock, &file_open_hook, &file_read_hook, &file_close_hook, &dir_entry_hook, &read_stdin_hook,
                              &futex_wait_hook, &futex_wake_hook, &spawn_hook, &set_teb_hook,
                              &fs_open_hook, &fs_create_hook, &fs_read_hook, &fs_write_hook, &fs_resize_hook, &fs_close_hook, &fs_stat_hook,
                              &fs_remove_hook, &fs_rename_hook, &fs_entry_hook, &frame_table, &place_hook, &share_create_hook, &share_map_hook, &share_close_hook, vmregion::MAX_MAPPED_PAGES * PAGE, &fs_set_time_hook };
pehost::Prepared g_prepared;

char g_command_line[pehost::MAX_COMMAND_LINE];
begin::Start g_start;

void seed_environment(const startup::Parsed& parsed) {
    for (u32 i = 0; i < parsed.envc; ++i) {
        pehost::win32::env_seed(parsed.env[i]);
    }
}

}

namespace {

char g_module_path[pehost::MAX_MODULE_PATH];

const char* module_path(const char* name, const fileabi::Stat& program) {
    if (!g_runtime.fs_open) return name;
    pehost::detail::Line path;
    path.add("C:\\");
    if (g_start.parsed.start_at && g_start.parsed.start_at[0]) path.add(g_start.parsed.start_at).add("\\");
    path.add(name);
    pehost::fsys::Resolved r;
    pehost::FsInfo info{};
    if (pehost::fsys::resolve(path.done(), &r) != 0) return name;
    const i64 h = g_runtime.fs_open(r.rel, 0, &info);
    if (h < 0) return name;
    g_runtime.fs_close(h);
    if (info.kind != pehost::FS_FILE || info.size != program.size || info.mtime_ms != program.mtime_ms) return name;
    pehost::detail::copy_text(g_module_path, sizeof(g_module_path), path.done());
    return g_module_path;
}

void open_console(Platform& platform) {
    const startup::Parsed& s = g_start.parsed;
    pehost::console::Setup setup{ nullptr, g_start.handle[startup::KEYS], {}, s.columns, s.rows, g_start.handle[startup::SHARED] != 0, s.ignore_interrupts, s.argc ? s.argv[0] : nullptr };
    if (!s.terminals || !setup.keys) return;
    const u16 terminals[3] = { startup::FLAG_TERMINAL_INPUT, startup::FLAG_TERMINAL_OUTPUT, startup::FLAG_TERMINAL_ERRORS };
    for (u32 i = 0; i < 3; ++i) setup.terminal[i] = (s.terminals & terminals[i]) != 0;
    if (!output::g_apart) setup.terminal[2] = setup.terminal[1];
    g_console_page = g_start.handle[startup::SHARED];
    if (!setup.joined && sys::vmo_create(1, &g_console_page) != 0) return;
    const i64 at = sys::vm_map(g_console_page, 0, 0, 1, RW);
    if (at <= 0) return;
    setup.page = reinterpret_cast<void*>(at);
    if (!platform.set_teb(g_prepared.teb) || !pehost::console::begin(setup)) say("[pehost] the keyboard could not be watched: Ctrl+C will not reach this program\n");
}

}

extern "C" __attribute__((used)) void pehost_trap(trapabi::Record* record, const u8* floating) {
    u64 rsp = 0;
    const char* why = "";
    u32 code = 0;
    if (pehost::seh::settle_memory(*record, pehost::sync::teb_now())) sys::trap_return(record);
    if (!pehost::seh::prepare_fault(*record, floating, pehost::sync::teb_now(), &rsp, &why, &code)) pehost::detail::stop(why, code);
    record->rip = reinterpret_cast<u64>(pehost_fault_entry);
    record->rsp = rsp;
    if (NARROW) record->code = userabi::SELECTOR_USER_CODE32;
    record->rflags = trapabi::FLAGS_FORCED;
    sys::trap_return(record);
}

extern "C" i64 aphelion_main(u64 channel, u64) {
    Platform platform;
    if (channel == 0 || !begin::receive(channel, &g_start)) {
        say("[pehost] no start-up message\n");
        return pehost::STATUS_INVALID_IMAGE_FORMAT;
    }
    u64 file = g_start.handle[startup::PROGRAM];
    g_directory = g_start.handle[startup::DIRECTORY];
    g_stdin = g_start.handle[startup::STDIN];
    g_work = g_start.handle[startup::WORK];
    g_host = g_start.handle[startup::HOST];
    g_partner = g_start.handle[startup::PARTNER];
    voice::g_line = g_start.handle[startup::SOUND];
    cometline::g_line = g_start.handle[startup::COMET];
    if (voice::g_line) g_runtime.sound = &song::DOOR;
    g_stdin_null = (g_start.parsed.nulls & startup::FLAG_NULL_INPUT) != 0;
    if (g_work == 0) g_runtime.fs_open = nullptr;
    if (g_work != 0) g_work_delegate = static_cast<u64>(sys::handle_info(g_work)) & RIGHT_DELEGATE;
    g_runtime.panes = g_panes = g_start.handle[startup::PANES];
    g_runtime.sheet_make = &sheet_make_hook;
    g_runtime.object_map = &object_map_hook;
    install_io(g_runtime);
    g_runtime.standard_null[0] = g_stdin_null;
    g_runtime.standard_null[1] = output::g_out.discard;
    g_runtime.standard_null[2] = output::g_apart ? output::g_errors.discard : output::g_out.discard;
    if (file == 0) {
        say("[pehost] the start-up message names no program\n");
        return pehost::STATUS_INVALID_IMAGE_FORMAT;
    }
    const char* line = g_start.parsed.command_line ? g_start.parsed.argv[1] : g_command_line;
    if (!g_start.parsed.command_line && !pehost::cmdline::join(g_start.parsed.argv, g_start.parsed.argc, g_command_line, sizeof(g_command_line))) {
        say("[pehost] the arguments do not fit in a command line\n");
        return pehost::STATUS_INVALID_IMAGE_FORMAT;
    }
    fileabi::Stat st{};
    if (sys::file_stat(file, &st) != 0 || st.kind != fileabi::KIND_FILE) {
        say("[pehost] the program is not a file handle\n");
        return pehost::STATUS_INVALID_IMAGE_FORMAT;
    }
    if (st.size == 0 || st.size > MAX_FILE) {
        say("[pehost] the file is empty or larger than 16 MiB\n");
        return pehost::STATUS_INVALID_IMAGE_FORMAT;
    }
    u8* buffer = platform.reserve(st.size, false);
    if (!buffer) {
        say("[pehost] no memory for the file\n");
        return pehost::STATUS_NO_MEMORY;
    }
    u64 have = 0;
    while (have < st.size) {
        i64 n = sys::file_read(file, have, buffer + have, st.size - have);
        if (n <= 0) break;
        have += static_cast<u64>(n);
    }
    if (have != st.size) {
        say("[pehost] the file could not be read completely\n");
        return pehost::STATUS_INVALID_IMAGE_FORMAT;
    }

    u64 code = reinterpret_cast<u64>(__code_end) - CODE_AT;
    if (sys::trap_host(reinterpret_cast<u64>(pehost_trap_entry), CODE_AT, code, trapabi::WANT_FAULTS) != 0) {
        say("[pehost] the kernel refused to report faults\n");
        return pehost::STATUS_NO_MEMORY;
    }
    pehost::g_runtime = &g_runtime;
    const pehost::ImportTable* imports = pehost::all_imports();
    i64 status = pehost::load(platform, buffer, st.size, *imports, &g_prepared);
    platform.release(buffer, st.size);
    sys::handle_close(file);
    if (status != 0) return status;
    pehost::attach(g_prepared, imports, pehost::Config{ line, module_path(g_start.parsed.argc ? g_start.parsed.argv[0] : "pe.exe", st) });
    seed_environment(g_start.parsed);
    open_console(platform);
    if (g_start.parsed.start_at && !pehost::win32::SetCurrentDirectoryA(g_start.parsed.start_at)) {
        say("[pehost] the working directory of the program does not exist\n");
        return pehost::STATUS_INVALID_IMAGE_FORMAT;
    }
    const i64 result = pehost::start(platform, g_prepared);
    pehost::console::leave_screens();
    return result;
}
