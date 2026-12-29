#include <initializer_list>
#include <cosmos/types.hpp>
#include <cosmos/blockdev.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/fileabi.hpp>
#include <cosmos/handleabi.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/klog.hpp>
#include <cosmos/lens.hpp>
#include <cosmos/lens_channel.hpp>
#include <cosmos/nebula.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/pmm.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/stellar.hpp>
#include <cosmos/vmregion.hpp>
#include "../userland/elfhost/calls.hpp"

extern "C" {
int printf(const char*, ...);
int snprintf(char*, unsigned long, const char*, ...);
void setbuf(void*, char*);
extern void* stdout;
void* malloc(unsigned long);
void* calloc(unsigned long, unsigned long);
void* aligned_alloc(unsigned long, unsigned long);
void free(void*);
unsigned long strtoul(const char*, char**, int);
char* getenv(const char*);
int sched_yield(void);
int usleep(unsigned);
void* signal(int, void*);
typedef unsigned long pthread_t;
int pthread_create(pthread_t*, const void*, void* (*)(void*), void*);
int pthread_join(pthread_t, void**);
}

namespace {

i64 linux_call(u64 nr, u64 a = 0, u64 b = 0, u64 c = 0, u64 d = 0, u64 e = 0, u64 f = 0) {
    i64 result;
    register u64 r10 asm("r10") = d;
    register u64 r8 asm("r8") = e;
    register u64 r9 asm("r9") = f;
    asm volatile("syscall" : "=a"(result) : "a"(nr), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
    return result;
}

u64 host_ns() {
    lx::Timespec now{};
    linux_call(lx::SYS_clock_gettime, 1, reinterpret_cast<u64>(&now));
    return static_cast<u64>(now.seconds) * 1000000000ull + static_cast<u64>(now.nanoseconds);
}

}

namespace blockdev {
bool read_sector(u64, void*) { return false; }
bool write_sector(u64, const void*) { return false; }
bool read_sectors(u64, u64, void*) { return false; }
bool write_sectors(u64, u64, const void*) { return false; }
u64 capacity_sectors() { return 0; }
bool flush() { return true; }
}

namespace orbital {
void yield() { sched_yield(); }
void mutex_wait(const u64*, u64) { sched_yield(); }
void mutex_wake(const u64*) {}
u64 self_token() {
    static thread_local u64 tag;
    return reinterpret_cast<u64>(&tag);
}
bool WaitQueue::wait_until_for(bool (*ready)(void*), void* arg, u64 timeout_ms, const void*) {
    u64 start = host_ns();
    for (;;) {
        if (ready(arg)) return true;
        if (timeout_ms != FOREVER && host_ns() - start >= timeout_ms * 1000000) return false;
        usleep(100);
    }
}
u32 WaitQueue::wake_all() { return 0; }
}

namespace universe {
u64 alloc(int order) { return reinterpret_cast<u64>(aligned_alloc(4096, PAGE_SIZE << order)); }
void free(u64 at, int) { ::free(reinterpret_cast<void*>(at)); }
u64 total_bytes() { return 64ull << 20; }
}

namespace kheap {
void* alloc(usize n) { return malloc(n ? n : 1); }
void* alloc_zeroed(usize n) { return calloc(n ? n : 1, 1); }
void free(void* p) { ::free(p); }
}

namespace clock {
u64 now_ms() { return host_ns() / 1000000; }
u64 uptime_ms() { return host_ns() / 1000000; }
}

namespace serial {
void printf(const char*, ...) {}
void writeln(const char*) {}
}

namespace {

lens::Domain* g_domain = nullptr;
lx::Lock g_table;
lx::Lock g_region_lock;
vmregion::Map<> g_regions;
u64 g_refuse_maps = 0;
u64 g_refuse_protects = 0;
u64 g_refuse_unmaps = 0;
volatile u32 g_wakes = 0;
bool g_may_collide = false;
bool g_refuse_rename_to_visible = false;

constexpr u64 ENDED_CHILD = 1ull << 60;
constexpr u64 LISTING = 1ull << 63;
constexpr u32 LISTINGS = 64;
nebula::Listing g_listing[LISTINGS];
bool g_listing_used[LISTINGS];

constexpr u64 OBJECT = 1ull << 62;
constexpr u32 OBJECTS = 256;
struct Object {
    u64 at;
    u64 pages;
    bool used;
    u32 more;
};
Object g_object[OBJECTS];
u32 g_objects = 0;

constexpr u64 WIRE = 1ull << 61;
constexpr u32 WIRES = 16;
constexpr u32 WIRE_DEPTH = 16;
struct Wire {
    u8 text[WIRE_DEPTH][256];
    u32 length[WIRE_DEPTH];
    u32 first, count;
    bool open;
    u32 more;
    u64 given[WIRE_DEPTH];
};
Wire g_wires[WIRES];

struct Ended {
    i64 status;
};

struct Keep {
    void retain(void*) {}
    void release(void*) {}
};

struct Text {
    char at[fileabi::MAX_PATH + 1];
    bool good;
    Text(const char* from, u64 length) : at{}, good(fileabi::path_len_ok(length)) {
        if (!good) return;
        __builtin_memcpy(at, from, length);
        good = fileabi::path_text_ok(at, length);
    }
};

bool refuse(u64* budget) {
    if (*budget == 0) return false;
    return --*budget == 0;
}

i64 linux_prot(u32 prot) { return prot; }

template <typename R>
i64 plain(const R& r) { return r.ok() ? 0 : fileabi::error_of(r.status()); }

}

namespace town {
extern bool g_open;
lens::Table& table();
i64 ask(const u8* b, u64 length, const u64* given, u64 count);
void tend();
}

namespace os {

using lens::Lens;

i64 handle_close(u64 handle) {
    lx::Guard guard(g_table);
    if (handle & LISTING) {
        u32 i = static_cast<u32>(handle);
        if (i >= LISTINGS || !g_listing_used[i]) return handleabi::ERR_BADHANDLE;
        g_listing_used[i] = false;
        nebula::release(g_listing[i]);
        return 0;
    }
    if (handle & OBJECT) {
        Object& o = g_object[handle & (OBJECTS - 1)];
        if (!o.used) return handleabi::ERR_BADHANDLE;
        if (o.more) return --o.more, 0;
        linux_call(lx::SYS_munmap, o.at, o.pages * 4096);
        o = Object{};
        --g_objects;
        return 0;
    }
    if (handle & WIRE) {
        Wire& w = g_wires[handle & (WIRES - 1)];
        if (!w.open) return handleabi::ERR_BADHANDLE;
        if (w.more) return --w.more, 0;
        w.open = false;
        return 0;
    }
    return plain(lens::close(*g_domain, Lens(handle)));
}

i64 object_create(u64 pages, u64* out) {
    lx::Guard guard(g_table);
    if (refuse(&g_refuse_maps)) return userabi::ERR_LIMIT;
    if (pages == 0 || pages > vmregion::MAX_OBJECT_PAGES) return userabi::ERR_INVAL;
    for (u32 i = 0; i < OBJECTS; ++i) {
        if (g_object[i].used) continue;
        const i64 at = linux_call(lx::SYS_mmap, 0, pages * 4096, 3, lx::MAP_SHARED | lx::MAP_ANONYMOUS, ~0ull);
        if (at <= 0) return userabi::ERR_LIMIT;
        g_object[i] = Object{ static_cast<u64>(at), pages, true };
        ++g_objects;
        *out = OBJECT | i;
        return 0;
    }
    return userabi::ERR_LIMIT;
}

i64 object_map(u64 object, u64 address, u64 offset, u64 pages, u32 prot) {
    lx::Guard guard(g_region_lock);
    if (refuse(&g_refuse_maps)) return userabi::ERR_LIMIT;
    const Object& o = g_object[object & (OBJECTS - 1)];
    if (!(object & OBJECT) || !o.used) return handleabi::ERR_BADHANDLE;
    if (pages == 0 || offset > o.pages || pages > o.pages - offset) return userabi::ERR_INVAL;
    const u64 bytes = pages * 4096, from = o.at + offset * 4096;
    static u64 window = 0x180000000000ull;
    if (!address) {
        address = window;
        window = window + bytes < 0x1C0000000000ull ? window + bytes : 0x180000000000ull;
    }
    if (g_regions.insert(vmregion::Region{ address, static_cast<u32>(pages), 0, prot, vmregion::PROT_ALL, malloc(1) }) != vmregion::Status::Ok) return userabi::ERR_LIMIT;
    const i64 at = linux_call(lx::SYS_mremap, from, 0, bytes, 3, address);
    if (at != static_cast<i64>(address) || linux_call(lx::SYS_mprotect, address, bytes, linux_prot(prot)) != 0) {
        printf("FAIL: Linux refused to share %lx: %ld\n", address, at);
        __builtin_trap();
    }
    return at;
}

i64 object_pages(u64 object) {
    const Object& o = g_object[object & (OBJECTS - 1)];
    return (object & OBJECT) && o.used ? static_cast<i64>(o.pages) : handleabi::ERR_BADHANDLE;
}

i64 channel_create(u64* pair) {
    lx::Guard guard(g_table);
    if (town::g_open) {
        Lens a, b;
        auto made = lens::channel::create(town::table(), &a, &b);
        pair[0] = a.raw;
        pair[1] = b.raw;
        return plain(made);
    }
    for (u32 i = 0; i < WIRES; i += 2) {
        if (g_wires[i].open || g_wires[i + 1].open) continue;
        g_wires[i] = Wire{};
        g_wires[i + 1] = Wire{};
        g_wires[i].open = g_wires[i + 1].open = true;
        pair[0] = WIRE | i;
        pair[1] = WIRE | (i + 1);
        return 0;
    }
    return userabi::ERR_LIMIT;
}

i64 channel_send(u64 channel, const void* bytes, u64 length, const u64* given, u64 count) {
    if (channel == 1ull << 58) return town::ask(static_cast<const u8*>(bytes), length, given, count);
    lx::Guard guard(g_table);
    if (!(channel & WIRE)) {
        Lens handles[2] = { Lens(count ? given[0] : 0), Lens() };
        return plain(lens::channel::send(town::table(), Lens(channel), lens::ConstBytes(static_cast<const u8*>(bytes), length), handles, static_cast<u32>(count)));
    }
    const u32 at = static_cast<u32>(channel & (WIRES - 1));
    if (!(channel & WIRE) || !g_wires[at].open) return handleabi::ERR_BADHANDLE;
    Wire& to = g_wires[at ^ 1];
    if (length > 256 || count > 1) return handleabi::ERR_TOOBIG;
    if (!to.open) return handleabi::ERR_CLOSED;
    if (to.count == WIRE_DEPTH) return handleabi::ERR_AGAIN;
    const u32 slot = (to.first + to.count++) % WIRE_DEPTH;
    __builtin_memcpy(to.text[slot], bytes, length);
    to.length[slot] = static_cast<u32>(length);
    to.given[slot] = count ? given[0] : 0;
    return 0;
}

i64 channel_recv(u64 channel, void* bytes, u64 capacity, u64* given, u64 many, bool) {
    lx::Guard guard(g_table);
    if (!(channel & WIRE)) {
        Lens handles[2];
        auto r = lens::channel::receive(town::table(), Lens(channel), lens::Bytes(static_cast<u8*>(bytes), capacity), handles, static_cast<u32>(many), false, nullptr, nullptr);
        if (!r.ok()) return handleabi::error_of(r.status());
        if (r.value().handles) given[0] = handles[0].raw;
        return static_cast<i64>(static_cast<u64>(r.value().handles) << 32 | r.value().bytes);
    }
    const u32 at = static_cast<u32>(channel & (WIRES - 1));
    if (!(channel & WIRE) || !g_wires[at].open) return handleabi::ERR_BADHANDLE;
    Wire& w = g_wires[at];
    if (!w.count) return g_wires[at ^ 1].open ? handleabi::ERR_AGAIN : handleabi::ERR_CLOSED;
    const u32 n = w.length[w.first];
    if (n > capacity) return handleabi::ERR_TOOBIG;
    __builtin_memcpy(bytes, w.text[w.first], n);
    const u64 with = w.given[w.first];
    if (with && !many) return handleabi::ERR_TOOBIG;
    if (with) given[0] = with;
    w.first = (w.first + 1) % WIRE_DEPTH;
    --w.count;
    return static_cast<i64>(static_cast<u64>(with != 0) << 32 | n);
}

i64 handle_copy(u64 handle, u64 rights, u64* out) {
    lx::Guard guard(g_table);
    if (handle & (OBJECT | WIRE)) {
        Object& o = g_object[handle & (OBJECTS - 1)];
        Wire& w = g_wires[handle & (WIRES - 1)];
        if ((handle & OBJECT) ? !o.used : !w.open) return handleabi::ERR_BADHANDLE;
        ++((handle & OBJECT) ? o.more : w.more);
        *out = handle;
        return 0;
    }
    auto r = lens::narrow(*g_domain, Lens(handle), lens::Rights::from_bits(static_cast<u32>(rights)));
    if (r.ok()) *out = r.value().raw;
    return plain(r);
}

i64 handle_info(u64) { return static_cast<i64>(lens::RIGHTS_ALL_BITS); }

i64 handle_wait(handleabi::WaitEntry* entries, u64 count, u64 timeout_ms) {
    if (count == 0 || count > handleabi::MAX_WAIT_ENTRIES) return userabi::ERR_INVAL;
    if (entries[0].handle & WIRE) {
        const u64 since = host_ns();
        for (;; usleep(100)) {
            const u32 at = static_cast<u32>(entries[0].handle & (WIRES - 1));
            const Wire &w = g_wires[at], &far = g_wires[at ^ 1];
            const u32 now = (w.count ? handleabi::WAIT_READABLE : 0) | (far.open && far.count < WIRE_DEPTH ? handleabi::WAIT_WRITABLE : 0) | (far.open ? 0 : handleabi::WAIT_HANGUP);
            entries[0].got = now & (entries[0].want | handleabi::WAIT_HANGUP);
            for (u64 i = 1; i < count; ++i) entries[i].got = 0;
            if (entries[0].got) return 1;
            if (timeout_ms != orbital::FOREVER && host_ns() - since >= timeout_ms * 1000000) return handleabi::ERR_TIMEDOUT;
        }
    }
    lens::Wait waits[handleabi::MAX_WAIT_ENTRIES];
    lens::Stream* streams[handleabi::MAX_WAIT_ENTRIES];
    for (u64 i = 0; i < count; ++i) {
        if (!handleabi::wait_want_ok(entries[i].want)) return userabi::ERR_INVAL;
        lens::Readiness want;
        want.bits = static_cast<u8>(entries[i].want);
        waits[i] = lens::Wait{ Lens(entries[i].handle), want, lens::Readiness() };
    }
    {
        lx::Guard guard(g_table);
        auto pinned = lens::acquire(*g_domain, waits, static_cast<u32>(count), streams);
        if (!pinned.ok()) return handleabi::error_of(pinned.status());
    }
    auto r = lens::await_streams(streams, waits, static_cast<u32>(count), timeout_ms, nullptr, nullptr);
    lens::unpin(streams, static_cast<u32>(count));
    if (!r.ok()) return handleabi::error_of(r.status());
    for (u64 i = 0; i < count; ++i) entries[i].got = waits[i].got.bits;
    return static_cast<i64>(r.value());
}

i64 pipe_create(u64 bytes, u64* pair) {
    lx::Guard guard(g_table);
    Lens r, w;
    auto made = lens::make_pipe(*g_domain, bytes, &r, &w);
    if (made.ok()) {
        pair[0] = r.raw;
        pair[1] = w.raw;
    }
    return plain(made);
}

i64 cord_create(u64 bytes, u64 flags, u64* pair) {
    lx::Guard guard(g_table);
    Lens a, b;
    auto made = lens::make_cord(*g_domain, bytes, static_cast<u32>(flags), &a, &b);
    if (made.ok()) {
        pair[0] = a.raw;
        pair[1] = b.raw;
    }
    return plain(made);
}

i64 cord_finish(u64 cord, u64 how) {
    lx::Guard guard(g_table);
    return plain(lens::finish_cord(*g_domain, Lens(cord), how == handleabi::CORD_BROKEN));
}

i64 memory_map(u64 address, u64 pages, u32 prot) {
    lx::Guard guard(g_region_lock);
    if (refuse(&g_refuse_maps)) return userabi::ERR_LIMIT;
    if (pages == 0 || pages > vmregion::MAX_OBJECT_PAGES) return userabi::ERR_INVAL;
    vmregion::Status s = g_regions.insert(vmregion::Region{ address, static_cast<u32>(pages), 0, prot, vmregion::PROT_ALL, malloc(1) });
    if (s != vmregion::Status::Ok) return handleabi::vm_error(s);
    i64 at = linux_call(lx::SYS_mmap, address, pages * 4096, linux_prot(prot), lx::MAP_PRIVATE | lx::MAP_ANONYMOUS | lx::MAP_FIXED_NOREPLACE, ~0ull);
    if (at != static_cast<i64>(address)) {
        if (g_may_collide) {
            if (at >= 0) linux_call(lx::SYS_munmap, static_cast<u64>(at), pages * 4096);
            Keep keep;
            (void)g_regions.unmap(address, static_cast<u32>(pages), keep);
            return userabi::ERR_LIMIT;
        }
        printf("FAIL: Linux refused %lx for %lu pages: %ld\n", address, pages, at);
        __builtin_trap();
    }
    return 0;
}

i64 memory_unmap(u64 address, u64 pages) {
    lx::Guard guard(g_region_lock);
    if (refuse(&g_refuse_unmaps)) return userabi::ERR_LIMIT;
    Keep keep;
    vmregion::Status s = g_regions.unmap(address, static_cast<u32>(pages), keep);
    if (s == vmregion::Status::Ok) linux_call(lx::SYS_munmap, address, pages * 4096);
    return handleabi::vm_error(s);
}

i64 memory_protect(u64 address, u64 pages, u32 prot) {
    lx::Guard guard(g_region_lock);
    if (refuse(&g_refuse_protects)) return userabi::ERR_LIMIT;
    Keep keep;
    vmregion::Status s = g_regions.protect(address, static_cast<u32>(pages), prot, keep);
    if (s == vmregion::Status::Ok) linux_call(lx::SYS_mprotect, address, pages * 4096, linux_prot(prot));
    return handleabi::vm_error(s);
}

i64 file_open(u64 dir, const char* path, u64 length, u64 rights, u64* out) {
    Text text(path, length);
    if (!text.good || !fileabi::rights_ok(rights)) return userabi::ERR_INVAL;
    lx::Guard guard(g_table);
    auto r = lens::open_at(*g_domain, Lens(dir), text.at, lens::Rights::from_bits(static_cast<u32>(rights)));
    if (r.ok()) *out = r.value().raw;
    return plain(r);
}

i64 file_create(u64 dir, const char* path, u64 length, u64 rights, u64 flags, u64* out) {
    Text text(path, length);
    if (!text.good || !fileabi::rights_ok(rights)) return userabi::ERR_INVAL;
    lx::Guard guard(g_table);
    if (flags & fileabi::CREATE_DIRECTORY) return plain(lens::mkdir(*g_domain, Lens(dir), text.at, false));
    auto r = lens::create(*g_domain, Lens(dir), text.at, lens::Rights::from_bits(static_cast<u32>(rights)));
    if (r.ok()) *out = r.value().raw;
    return plain(r);
}

i64 file_unlink(u64 dir, const char* path, u64 length, u64 flags) {
    Text text(path, length);
    if (!text.good) return userabi::ERR_INVAL;
    lx::Guard guard(g_table);
    auto probe = lens::open_at(*g_domain, Lens(dir), text.at, lens::Right::Read);
    if (!probe.ok()) return fileabi::error_of(probe.status());
    auto kind = lens::kind_of(*g_domain, probe.value());
    (void)lens::close(*g_domain, probe.value());
    if (!kind.ok()) return fileabi::error_of(kind.status());
    if ((kind.value() == lens::NodeKind::Folder) != ((flags & fileabi::UNLINK_DIRECTORY) != 0)) return fileabi::ERR_WRONGTYPE;
    return plain(lens::unlink(*g_domain, Lens(dir), text.at));
}

i64 file_rename(u64 dir, const char* from, u64 from_length, const char* to, u64 to_length, u64 flags) {
    Text a(from, from_length), b(to, to_length);
    if (!a.good || !b.good) return userabi::ERR_INVAL;
    if (g_refuse_rename_to_visible && !lx::starts_with(b.at, ".gone-") && !lx::starts_with(a.at, ".gone-")) return fileabi::ERR_NOSPACE;
    lx::Guard guard(g_table);
    return plain(lens::rename(*g_domain, Lens(dir), a.at, Lens(dir), b.at, (flags & fileabi::RENAME_REPLACE) != 0));
}

i64 file_resize(u64 file, u64 size) {
    lx::Guard guard(g_table);
    return plain(lens::resize(*g_domain, Lens(file), size));
}

i64 file_set_time(u64 file, u64 mtime_ms) {
    if (!fileabi::time_ok(mtime_ms)) return userabi::ERR_INVAL;
    lx::Guard guard(g_table);
    return plain(lens::set_time(*g_domain, Lens(file), mtime_ms == fileabi::TIME_NOW ? clock::now_ms() : mtime_ms));
}

i64 file_stat(u64 file, fileabi::Stat* out) {
    lx::Guard guard(g_table);
    Lens l(file);
    fileabi::Stat st{};
    auto kind = lens::kind_of(*g_domain, l);
    if (!kind.ok()) return fileabi::error_of(kind.status());
    if (kind.value() == lens::NodeKind::Stream) {
        st.kind = fileabi::KIND_STREAM;
        auto held = lens::waiting_in(*g_domain, l);
        if (held.ok()) st.size = held.value();
        auto fate = lens::fate_of(*g_domain, l);
        if (fate.ok()) st.flags = fate.value();
    } else {
        auto info = lens::stat(*g_domain, l);
        if (!info.ok()) return fileabi::error_of(info.status());
        bool folder = info.value().kind == nebula::Kind::Dir;
        st.kind = folder ? fileabi::KIND_DIRECTORY : fileabi::KIND_FILE;
        st.size = info.value().size;
        if (!folder) {
            auto live = lens::size(*g_domain, l);
            if (live.ok()) st.size = live.value();
        }
        auto when = lens::time_of(*g_domain, l);
        st.mtime_ms = when.ok() ? when.value() : info.value().mtime_ms;
        st.links = info.value().links;
        st.flags = fileabi::stat_flags(info.value().read_only, info.value().dynamic);
    }
    *out = st;
    return 0;
}

i64 file_read(u64 file, u64 offset, void* buffer, u64 length) {
    u64 n = fileabi::clamp_io(length);
    if (n == 0) return 0;
    lx::Guard guard(g_table);
    auto r = lens::read(*g_domain, Lens(file), offset, lens::Bytes(static_cast<u8*>(buffer), n));
    return r.ok() ? static_cast<i64>(r.value()) : fileabi::error_of(r.status());
}

i64 file_write(u64 file, u64 offset, const void* buffer, u64 length) {
    lx::Guard guard(g_table);
    lens::ConstBytes data(static_cast<const u8*>(buffer), fileabi::clamp_io(length));
    auto r = offset == fileabi::AT_END ? lens::append(*g_domain, Lens(file), data) : lens::write(*g_domain, Lens(file), offset, data);
    return r.ok() ? static_cast<i64>(r.value()) : fileabi::error_of(r.status());
}

i64 dir_list(u64 dir, u64* out) {
    lx::Guard guard(g_table);
    for (u32 i = 0; i < LISTINGS; ++i) {
        if (g_listing_used[i]) continue;
        auto listed = lens::collect(*g_domain, Lens(dir), &g_listing[i], true, false);
        if (!listed.ok()) return fileabi::error_of(listed.status());
        g_listing_used[i] = true;
        *out = LISTING | i;
        return static_cast<i64>(g_listing[i].count);
    }
    return userabi::ERR_LIMIT;
}

i64 dir_entry(u64 listing, u64 index, fileabi::DirEntry* out) {
    lx::Guard guard(g_table);
    u32 i = static_cast<u32>(listing);
    if (!(listing & LISTING) || i >= LISTINGS || !g_listing_used[i]) return handleabi::ERR_BADHANDLE;
    if (index >= g_listing[i].count) return fileabi::DIR_END;
    const nebula::Entry& e = g_listing[i].items[index];
    *out = fileabi::DirEntry{};
    out->size = e.size;
    out->mtime_ms = e.mtime_ms;
    out->kind = e.kind == nebula::Kind::Dir ? fileabi::KIND_DIRECTORY : fileabi::KIND_FILE;
    while (e.name[out->name_len]) {
        out->name[out->name_len] = e.name[out->name_len];
        ++out->name_len;
    }
    return 0;
}

void (*g_before_sleep)() = nullptr;

i64 futex_wait(volatile u32* address, u32 expected, u64 timeout_ms) {
    if (g_before_sleep) g_before_sleep();
    u32 seen = __atomic_load_n(&g_wakes, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(address, __ATOMIC_SEQ_CST) != expected) return handleabi::ERR_AGAIN;
    lx::Timespec limit{ static_cast<i64>(timeout_ms / 1000), static_cast<i64>(timeout_ms % 1000 * 1000000) };
    i64 r = linux_call(lx::SYS_futex, reinterpret_cast<u64>(&g_wakes), 128, seen, timeout_ms == ~0ull ? 0 : reinterpret_cast<u64>(&limit));
    return r == lx::ETIMEDOUT ? handleabi::ERR_TIMEDOUT : 0;
}
i64 futex_wake(volatile u32*) {
    __atomic_add_fetch(&g_wakes, 1u, __ATOMIC_SEQ_CST);
    linux_call(lx::SYS_futex, reinterpret_cast<u64>(&g_wakes), 129, 0x7FFFFFFF);
    return 0;
}
u64 clock_ns() { return host_ns(); }
u64 g_wall_base_ms = 0;
i64 clock(userabi::ClockRecord* out) {
    *out = userabi::ClockRecord{};
    if (g_wall_base_ms) {
        out->uptime_ms = host_ns() / 10000000 * 10;
        out->wall_ms = g_wall_base_ms + out->uptime_ms;
        out->flags = userabi::CLOCK_WALL_VALID;
    }
    return 0;
}
void yield() { sched_yield(); }
void console(const char*, u64) {}

i64 thread_create(void (*)(u64), u64, u64) { return userabi::ERR_LIMIT; }
i64 thread_join(u64) { return 0; }
void thread_exit() { throw Ended{ 0 }; }
u32 thread_id() { return 1; }
i64 set_fs(u64) { return 0; }
i64 set_gs(u64) { return 0; }
i64 set_narrow(u64) { return 0; }
void enter(trapabi::Record*, const u8*) { throw Ended{ -1 }; }
void exit(i64 status) { throw Ended{ status }; }
Image image() { return {}; }
u64 main_stack() { return 0; }
i64 process_start(u64, u64*) { return handleabi::ERR_DENIED; }
i64 process_status(u64 process, i64* status) {
    if (process != ENDED_CHILD) return handleabi::ERR_AGAIN;
    *status = 7;
    return 0;
}
i64 process_usage(u64 process, userabi::UsageRecord* out) {
    *out = process == ENDED_CHILD ? userabi::UsageRecord{ 3000, 400, 0, 0 } : userabi::UsageRecord{ 5000000, 6000000, 1000000, 2000000 };
    return 0;
}
i64 process_kill(u64) { return 0; }

}

namespace {

int g_failures = 0;
u32 g_checks = 0;

void expect(bool good, const char* what) {
    ++g_checks;
    printf("%-108s %s\n", what, good ? "ok" : "FAIL");
    if (!good) ++g_failures;
}

u64 g_rng = 1;
u64 rnd() {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 7;
    g_rng ^= g_rng << 17;
    return g_rng * 0x2545F4914F6CDD1Dull;
}
u64 below(u64 n) { return (rnd() >> 16) % n; }
void seed(u64 s) { g_rng = s * 0x9E3779B97F4A7C15ull | 1; }

constexpr u64 ARENA = 256 * 1024;
constexpr u32 TOUCHED = 96 * 1024;
u64 g_mine = 0;
alignas(4096) u8 g_theirs[ARENA];

lx::Thread& self() { return lx::task::g_thread[0]; }
u8* mine(u64 at) { return reinterpret_cast<u8*>(g_mine + at); }

i64 host_call(u64 nr, u64 a = 0, u64 b = 0, u64 c = 0, u64 d = 0, u64 e = 0, u64 f = 0) {
    return lx::calls::answer(self(), nr, lx::calls::Args{ a, b, c, d, e, f });
}

struct At {
    u64 offset;
};

struct Arg {
    u64 value;
    bool pointer;
    Arg(u64 v) : value(v), pointer(false) {}
    Arg(i64 v) : value(static_cast<u64>(v)), pointer(false) {}
    Arg(u32 v) : value(v), pointer(false) {}
    Arg(i32 v) : value(static_cast<u64>(static_cast<i64>(v))), pointer(false) {}
    Arg(At at) : value(at.offset), pointer(true) {}
    u64 in(u64 base) const { return pointer ? base + value : value; }
};

struct Pair {
    i64 host;
    i64 real;
    bool same() const { return host == real; }
};

Pair both(u64 nr, Arg a = 0, Arg b = 0, Arg c = 0, Arg d = 0, Arg e = 0) {
    u64 r = reinterpret_cast<u64>(g_theirs);
    Pair p;
    p.host = host_call(nr, a.in(g_mine), b.in(g_mine), c.in(g_mine), d.in(g_mine), e.in(g_mine));
    p.real = linux_call(nr, a.in(r), b.in(r), c.in(r), d.in(r), e.in(r));
    return p;
}

void fill_both(u64 at, const void* from, u64 bytes) {
    __builtin_memcpy(mine(at), from, bytes);
    __builtin_memcpy(g_theirs + at, from, bytes);
}

void text_both(u64 at, const char* text) { fill_both(at, text, lx::text_length(text) + 1); }

bool arenas_match() { return memcmp(mine(0), g_theirs, TOUCHED) == 0; }

char g_trace[1024][200];
u32 g_steps = 0;
template <typename... Parts>
void step(const char* form, Parts... parts) { snprintf(g_trace[g_steps++ % 1024], 200, form, parts...); }

bool g_hushed = false;

bool wrong(const char* where, u64 run, const Pair& p) {
    if (g_hushed) return false;
    ++g_failures;
    printf("FAIL: %s, seed %lu, step %u: here %ld, Linux %ld%s\n", where, run, g_steps, p.host, p.real, arenas_match() ? "" : ", and the memory differs");
    for (u32 at = 0, told = 0; at < TOUCHED && told < 12; ++at)
        if (*mine(at) != g_theirs[at]) printf("    byte %u: %u here, %u on Linux\n", at, *mine(at), g_theirs[at]), ++told;
    const char* wanted = getenv("TRACE");
    const u32 shown = wanted ? static_cast<u32>(strtoul(wanted, nullptr, 10)) : 40;
    for (u32 i = g_steps > shown ? g_steps - shown : 0; i < g_steps; ++i) printf("    %s\n", g_trace[i % 1024]);
    return false;
}

constexpr u32 NAMES = 12;
const char* const g_name[NAMES] = { "a", "b", "c", "d", "d/a", "d/b", "e", "e/a", "d/e", "d/e/a", ".", "d/../a" };
constexpr u64 NAME_AT = 0, SECOND_AT = 256, STRUCT_AT = 1024, DATA_AT = 8192;

struct Found {
    char name[64];
    u8 type;
};

u32 parse_listing(const u8* at, i64 bytes, Found* out, u32 n) {
    for (i64 i = 0; i < bytes;) {
        u16 length = *reinterpret_cast<const u16*>(at + i + 16);
        Found& f = out[n++];
        f.type = at[i + 18];
        snprintf(f.name, sizeof(f.name), "%s", reinterpret_cast<const char*>(at + i + 19));
        i += length;
    }
    return n;
}

bool same_listing(i64 fd) {
    static Found here[128], there[128];
    u32 a = 0, b = 0;
    both(lx::SYS_lseek, fd, 0, 0);
    for (;;) {
        i64 n = host_call(lx::SYS_getdents64, static_cast<u64>(fd), g_mine + STRUCT_AT, 200);
        if (n <= 0) break;
        a = parse_listing(mine(STRUCT_AT), n, here, a);
    }
    for (;;) {
        i64 n = linux_call(lx::SYS_getdents64, static_cast<u64>(fd), reinterpret_cast<u64>(g_theirs) + STRUCT_AT, 4000);
        if (n <= 0) break;
        b = parse_listing(g_theirs + STRUCT_AT, n, there, b);
    }
    bool good = a == b;
    for (u32 i = 0; i < a && good; ++i) {
        bool found = false;
        for (u32 k = 0; k < b; ++k) found = found || (lx::same_text(here[i].name, there[k].name) && here[i].type == there[k].type);
        good = found;
    }
    __builtin_memset(mine(STRUCT_AT), 0, 4096);
    __builtin_memset(g_theirs + STRUCT_AT, 0, 4096);
    return good;
}

bool stat_matches(const Pair& p) {
    if (!p.same()) return false;
    bool good = true;
    if (p.host == 0) {
        const lx::Stat& a = *reinterpret_cast<lx::Stat*>(mine(STRUCT_AT));
        const lx::Stat& b = *reinterpret_cast<lx::Stat*>(g_theirs + STRUCT_AT);
        good = (a.mode & 0xF000) == (b.mode & 0xF000);
        if (good && (a.mode & 0xF000) == lx::S_IFREG) good = a.size == b.size && a.links == b.links;
    }
    __builtin_memset(mine(STRUCT_AT), 0, sizeof(lx::Stat));
    __builtin_memset(g_theirs + STRUCT_AT, 0, sizeof(lx::Stat));
    return good;
}

i64 pick_fd() { return static_cast<i64>(3 + below(14)); }

const char* put_name(u64 at) {
    const char* n = g_name[below(NAMES)];
    text_both(at, n);
    return n;
}

void close_everything() {
    for (i64 fd = 3; fd < 128; ++fd) both(lx::SYS_close, fd);
}

bool clear_below(const char* folder) {
    u8 raw[4096];
    Found found[64];
    u32 n = 0;
    bool same = true;
    i64 fd = linux_call(lx::SYS_open, reinterpret_cast<u64>(folder[0] ? folder : "."), lx::O_DIRECTORY);
    for (i64 got; (got = linux_call(lx::SYS_getdents64, static_cast<u64>(fd), reinterpret_cast<u64>(raw), sizeof(raw))) > 0;) n = parse_listing(raw, got, found, n);
    linux_call(lx::SYS_close, static_cast<u64>(fd));
    for (u32 i = 0; i < n; ++i) {
        if (found[i].name[0] == '.') continue;
        char path[256];
        snprintf(path, sizeof(path), "%s%s%s", folder, folder[0] ? "/" : "", found[i].name);
        bool directory = found[i].type == 4;
        if (directory) same = clear_below(path) && same;
        text_both(NAME_AT, path);
        Pair p = both(directory ? lx::SYS_rmdir : lx::SYS_unlink, At{ NAME_AT });
        same = same && p.same() && p.real == 0;
    }
    return same;
}

void clear_folder() {
    if (clear_below("")) return;
    ++g_failures;
    printf("FAIL: the two folders do not hold the same files\n");
}

bool nothing_hidden() {
    u64 listing = 0;
    i64 n = os::dir_list(lx::fs::g_work, &listing);
    bool clean = n >= 0;
    fileabi::DirEntry entry;
    for (i64 i = 0; i < n; ++i)
        if (os::dir_entry(listing, static_cast<u64>(i), &entry) == 0 && lx::starts_with(entry.name, lx::fs::HIDDEN)) clean = false;
    os::handle_close(listing);
    return clean;
}

bool shared_well = true;

bool file_run(u64 run, u32 steps) {
    seed(run);
    g_steps = 0;
    u8 data[600];
    for (u32 i = 0; i < steps; ++i) {
        Pair p{ 0, 0 };
        i64 fd = pick_fd();
        u64 length = below(sizeof(data));
        u64 offset = below(below(8) ? 900 : 9000);
        bool good = true;
        if (below(30) == 0) shared_well = lx::fs::share_offsets() && shared_well;
        switch (below(21)) {
            case 0:
            case 1:
            case 2:
            case 3: {
                static const u32 modes[] = { 0, lx::O_WRONLY, lx::O_RDWR };
                u32 flags = modes[below(3)] | (below(2) ? lx::O_CREAT : 0) | (below(8) == 0 ? lx::O_EXCL | lx::O_CREAT : 0) | (below(5) == 0 ? lx::O_APPEND : 0);
                if ((flags & lx::O_ACCMODE) && below(5) == 0) flags |= lx::O_TRUNC;
                if (!(flags & lx::O_CREAT) && below(8) == 0) flags |= lx::O_DIRECTORY;
                const char* name = put_name(NAME_AT);
                p = both(lx::SYS_open, At{ NAME_AT }, flags, 0644);
                step("open(%s, %x) = %ld", name, flags, p.real);
                break;
            }
            case 4:
            case 5:
                for (u8& b : data) b = static_cast<u8>(rnd());
                fill_both(DATA_AT, data, sizeof(data));
                p = both(lx::SYS_write, fd, At{ DATA_AT }, length);
                step("write(%ld, %lu) = %ld", fd, length, p.real);
                break;
            case 6:
                for (u8& b : data) b = static_cast<u8>(rnd());
                fill_both(DATA_AT, data, sizeof(data));
                p = both(lx::SYS_pwrite64, fd, At{ DATA_AT }, length, offset);
                step("pwrite(%ld, %lu, %lu) = %ld", fd, length, offset, p.real);
                break;
            case 7:
                p = both(lx::SYS_read, fd, At{ DATA_AT }, length);
                step("read(%ld, %lu) = %ld", fd, length, p.real);
                break;
            case 8:
            case 9:
                p = both(lx::SYS_pread64, fd, At{ DATA_AT }, length, offset);
                step("pread(%ld, %lu, %lu) = %ld", fd, length, offset, p.real);
                break;
            case 10: {
                u64 whence = below(4);
                i64 to = static_cast<i64>(below(2000)) - 700;
                p = both(lx::SYS_lseek, fd, to, whence);
                step("lseek(%ld, %ld, %lu) = %ld", fd, to, whence, p.real);
                if (whence == 3 || (p.real >= 0 && !p.same())) {
                    lx::Stat st;
                    linux_call(lx::SYS_fstat, static_cast<u64>(fd), reinterpret_cast<u64>(&st));
                    if (whence == 3 || (st.mode & 0xF000) == lx::S_IFDIR) both(lx::SYS_lseek, fd, 0, 0), p = { 0, 0 };
                }
                break;
            }
            case 11:
                p = both(lx::SYS_ftruncate, fd, offset);
                step("ftruncate(%ld, %lu) = %ld", fd, offset, p.real);
                break;
            case 12:
                p = both(lx::SYS_dup, fd);
                step("dup(%ld) = %ld", fd, p.real);
                break;
            case 13: {
                i64 to = pick_fd();
                p = both(lx::SYS_dup2, fd, to);
                step("dup2(%ld, %ld) = %ld", fd, to, p.real);
                break;
            }
            case 14:
            case 15:
                p = both(lx::SYS_close, fd);
                step("close(%ld) = %ld", fd, p.real);
                break;
            case 16: {
                const char* name = put_name(NAME_AT);
                if (name[0] == '.') break;
                p = both(lx::SYS_unlink, At{ NAME_AT });
                step("unlink(%s) = %ld", name, p.real);
                break;
            }
            case 17: {
                const char* name = put_name(NAME_AT);
                if (name[0] == '.') break;
                bool make = below(3) != 0;
                p = both(make ? lx::SYS_mkdir : lx::SYS_rmdir, At{ NAME_AT }, 0755);
                step("%s(%s) = %ld", make ? "mkdir" : "rmdir", name, p.real);
                break;
            }
            case 18: {
                const char* from = put_name(NAME_AT);
                const char* to = put_name(SECOND_AT);
                if (from[0] == '.' || to[0] == '.') break;
                p = both(lx::SYS_rename, At{ NAME_AT }, At{ SECOND_AT });
                step("rename(%s, %s) = %ld", from, to, p.real);
                break;
            }
            case 19: {
                bool by_name = below(2) != 0;
                const char* name = put_name(NAME_AT);
                p = by_name ? both(lx::SYS_stat, At{ NAME_AT }, At{ STRUCT_AT }) : both(lx::SYS_fstat, fd, At{ STRUCT_AT });
                step("stat(%s %ld) = %ld", by_name ? name : "fd", fd, p.real);
                good = stat_matches(p);
                break;
            }
            case 20: {
                text_both(NAME_AT, g_name[below(2) ? 10 : 3]);
                p = both(lx::SYS_open, At{ NAME_AT }, lx::O_DIRECTORY);
                step("list = %ld", p.real);
                if (p.same() && p.real >= 0) {
                    good = same_listing(p.real);
                    both(lx::SYS_close, p.real);
                }
                break;
            }
        }
        if (!good || !p.same() || !arenas_match()) return wrong("files", run, p);
    }
    close_everything();
    for (u32 i = 0; i < 10; ++i) {
        text_both(NAME_AT, g_name[i]);
        Pair p = both(lx::SYS_open, At{ NAME_AT }, 0);
        step("at the end, %s = %ld", g_name[i], p.real);
        if (!p.same()) return wrong("files", run, p);
        if (p.real < 0) continue;
        Pair n = both(lx::SYS_read, p.real, At{ DATA_AT }, 12000);
        both(lx::SYS_close, p.real);
        if (!n.same() || !arenas_match()) return wrong("files", run, n);
    }
    clear_folder();
    return true;
}

struct Stream {
    bool open;
    u8 kind;
};

bool event_run(u64 run, u32 steps) {
    seed(run);
    g_steps = 0;
    u8 data[300];
    u32 pipe_writes = 0;
    u32 sets = 0;
    for (u32 i = 0; i < steps; ++i) {
        Pair p{ 0, 0 };
        i64 fd = pick_fd();
        switch (below(17)) {
            case 0:
                p = both(lx::SYS_pipe2, At{ STRUCT_AT }, lx::O_NONBLOCK);
                step("pipe = %ld, %d %d", p.real, *reinterpret_cast<i32*>(g_theirs + STRUCT_AT), *reinterpret_cast<i32*>(g_theirs + STRUCT_AT + 4));
                break;
            case 1: {
                u32 kind = static_cast<u32>(below(2)), start = static_cast<u32>(below(4));
                p = both(lx::SYS_eventfd2, start, kind | lx::O_NONBLOCK);
                step("eventfd(%u, %u) = %ld", start, kind, p.real);
                break;
            }
            case 2:
                if (sets >= 4) break;
                p = both(lx::SYS_epoll_create1, 0);
                step("epoll_create = %ld", p.real);
                ++sets;
                break;
            case 3:
            case 4:
            case 5: {
                u64 length = 1 + below(200);
                if (pipe_writes > 300) break;
                ++pipe_writes;
                for (u8& b : data) b = static_cast<u8>(rnd());
                u64 count = below(20) ? below(5) : ~1ull;
                __builtin_memcpy(data, &count, 8);
                fill_both(DATA_AT, data, sizeof(data));
                p = both(lx::SYS_write, fd, At{ DATA_AT }, below(4) ? length : 8);
                step("write(%ld, %lu, value %lu) = %ld", fd, length, count, p.real);
                break;
            }
            case 6:
            case 7: {
                u64 length = below(3) ? 8 + below(290) : below(9);
                p = both(lx::SYS_read, fd, At{ DATA_AT }, length);
                step("read(%ld, %lu) = %ld", fd, length, p.real);
                break;
            }
            case 8:
                p = both(lx::SYS_close, fd);
                step("close(%ld) = %ld", fd, p.real);
                break;
            case 9: {
                i64 to = pick_fd();
                p = below(2) ? both(lx::SYS_dup, fd) : both(lx::SYS_dup2, fd, to);
                step("dup(%ld, %ld) = %ld", fd, to, p.real);
                break;
            }
            case 10:
            case 11:
            case 12: {
                i64 on = pick_fd();
                static const u32 wanted[] = { 1, 4, 5, 0, 0x2001, 1 | 1u << 30, 5 | 1u << 30 };
                lx::EpollEvent e{ wanted[below(7)], static_cast<u64>(on) };
                fill_both(STRUCT_AT, &e, sizeof(e));
                u64 how = 1 + below(3);
                lx::Stat st{};
                i64 link[8] = {};
                char name[32];
                snprintf(name, sizeof(name), "/proc/self/fd/%ld", on);
                linux_call(lx::SYS_readlink, reinterpret_cast<u64>(name), reinterpret_cast<u64>(link), 60);
                if (lx::starts_with(reinterpret_cast<char*>(link), "anon_inode:[eventpoll]")) break;
                p = both(lx::SYS_epoll_ctl, fd, how, on, At{ STRUCT_AT });
                step("epoll_ctl(%ld, %lu, %ld, %x) = %ld", fd, how, on, e.events, p.real);
                break;
            }
            case 13:
            case 14: {
                __builtin_memset(mine(DATA_AT), 0, 600);
                __builtin_memset(g_theirs + DATA_AT, 0, 600);
                p = both(lx::SYS_epoll_wait, fd, At{ DATA_AT }, 40, 0);
                step("epoll_wait(%ld) = %ld", fd, p.real);
                if (!p.same() || p.real <= 0) break;
                for (u32 side = 0; side < 2; ++side) {
                    u8* base = side ? g_theirs + DATA_AT : mine(DATA_AT);
                    lx::EpollEvent* e = reinterpret_cast<lx::EpollEvent*>(base);
                    for (i64 a = 0; a < p.real; ++a)
                        for (i64 b = a + 1; b < p.real; ++b)
                            if (e[b].data < e[a].data || (e[b].data == e[a].data && e[b].events < e[a].events)) {
                                lx::EpollEvent swap = e[a];
                                e[a] = e[b];
                                e[b] = swap;
                            }
                }
                break;
            }
            case 15: {
                lx::Poll list[12];
                u32 n = static_cast<u32>(below(12));
                static const i16 wanted[] = { 1, 4, 5, 0 };
                for (u32 k = 0; k < n; ++k) list[k] = { static_cast<i32>(pick_fd()), wanted[below(4)], 0 };
                fill_both(DATA_AT, list, sizeof(list));
                p = both(lx::SYS_poll, At{ DATA_AT }, n, 0);
                step("poll(%u) = %ld", n, p.real);
                break;
            }
            case 16: {
                u32 have = 0;
                fill_both(STRUCT_AT, &have, 4);
                p = both(lx::SYS_ioctl, fd, 0x541B, At{ STRUCT_AT });
                step("waiting(%ld) = %ld", fd, p.real);
                if (!p.same() && p.host == lx::ENOTTY) p = { 0, 0 }, fill_both(STRUCT_AT, &have, 4);
                break;
            }
        }
        if (!p.same() || !arenas_match()) return wrong("events", run, p);
    }
    close_everything();
    for (const lx::File& f : lx::fs::g_files)
        if (f.refs && &f - lx::fs::g_files > 2) return wrong("a file left open", run, { 1, 0 });
    for (const lx::events::Set& s : lx::events::g_sets)
        if (s.used) return wrong("a set left in use", run, { 1, 0 });
    return true;
}

bool edge_run(u64 run, u32 steps) {
    seed(run);
    g_steps = 0;
    u8 data[300] = {};
    fill_both(DATA_AT, data, sizeof(data));
    both(lx::SYS_epoll_create1, 0);
    u32 made = 0;
    i64 end[3][2];
    for (u32 i = 0; i < 3; ++i, ++made) {
        both(lx::SYS_pipe2, At{ STRUCT_AT }, lx::O_NONBLOCK);
        for (u32 k = 0; k < 2; ++k) {
            end[i][k] = *reinterpret_cast<i32*>(g_theirs + STRUCT_AT + k * 4);
            lx::EpollEvent e{ 0x80000005, static_cast<u64>(end[i][k]) };
            fill_both(STRUCT_AT + 64, &e, sizeof(e));
            both(lx::SYS_epoll_ctl, 3, 1, end[i][k], At{ STRUCT_AT + 64 });
        }
    }
    bool due[3] = {};
    for (u32 i = 0; i < steps; ++i) {
        u32 which = static_cast<u32>(below(3));
        if (below(12) == 0) {
            Pair p;
            do p = both(lx::SYS_read, end[which][0], At{ DATA_AT }, 8192);
            while (p.same() && p.real > 0);
            if (p.same())
                do p = both(lx::SYS_write, end[which][1], At{ DATA_AT }, 4096);
                while (p.same() && p.real > 0);
            step("fill(%ld) = %ld", end[which][1], p.real);
            if (!p.same()) return wrong("edges", run, p);
            if (below(2)) {
                both(lx::SYS_epoll_wait, 3, At{ STRUCT_AT }, 40, 0);
                due[0] = due[1] = due[2] = false;
            }
            __builtin_memset(mine(STRUCT_AT), 0, 600);
            __builtin_memset(g_theirs + STRUCT_AT, 0, 600);
            do p = both(lx::SYS_read, end[which][0], At{ DATA_AT }, 8192);
            while (p.same() && p.real > 0);
            due[which] = true;
            step("drain(%ld) = %ld", end[which][0], p.real);
            if (!p.same() || !arenas_match()) return wrong("edges", run, p);
        }
        Pair p{ 0, 0 };
        u64 length = 1 + below(200);
        switch (below(4)) {
            case 0:
                p = both(lx::SYS_write, end[which][1], At{ DATA_AT }, length);
                step("write(%ld, %lu) = %ld", end[which][1], length, p.real);
                break;
            case 1:
                p = both(lx::SYS_read, end[which][0], At{ DATA_AT }, length);
                step("read(%ld, %lu) = %ld", end[which][0], length, p.real);
                break;
            default: {
                p = both(lx::SYS_epoll_wait, 3, At{ STRUCT_AT }, 40, 0);
                step("epoll_wait = %ld here, %ld on Linux", p.host, p.real);
                const lx::EpollEvent* a = reinterpret_cast<lx::EpollEvent*>(mine(STRUCT_AT));
                const lx::EpollEvent* b = reinterpret_cast<lx::EpollEvent*>(g_theirs + STRUCT_AT);
                for (i64 k = 0; k < p.real; ++k) {
                    bool told = false;
                    for (i64 m = 0; m < p.host; ++m) told = told || (a[m].data == b[k].data && (b[k].events & 1 & ~a[m].events) == 0);
                    if (!told && (b[k].events & 1)) return wrong("an edge that was not told", run, p);
                }
                for (u32 k = 0; k < 3; ++k) {
                    bool told = false;
                    for (i64 m = 0; m < p.host; ++m) told = told || (a[m].data == static_cast<u64>(end[k][1]) && (a[m].events & 4));
                    if (due[k] && !told) return wrong("room in a pipe that was full was not told", run, p);
                    due[k] = false;
                }
                p = { 0, 0 };
                __builtin_memset(mine(STRUCT_AT), 0, 600);
                __builtin_memset(g_theirs + STRUCT_AT, 0, 600);
            }
        }
        if (!p.same() || !arenas_match()) return wrong("edges", run, p);
    }
    close_everything();
    return true;
}

bool lock_run(u64 run, u32 steps) {
    seed(run);
    g_steps = 0;
    for (u32 i = 0; i < 4; ++i) {
        text_both(NAME_AT, i < 3 ? "a" : "b");
        both(lx::SYS_open, At{ NAME_AT }, lx::O_RDWR | lx::O_CREAT, 0644);
    }
    for (u32 i = 0; i < steps; ++i) {
        i64 fd = static_cast<i64>(3 + below(5));
        Pair p;
        if (below(3)) {
            static const u32 how[] = { 1 | 4, 2 | 4, 8, 3, 4 };
            u32 h = how[below(5)];
            p = both(lx::SYS_flock, fd, h);
            step("flock(%ld, %u) = %ld", fd, h, p.real);
        } else {
            lx::FileLock lock{ static_cast<i16>(below(4)), static_cast<i16>(below(4)), 0, static_cast<i64>(below(9)), 0 };
            u64 what = 5 + below(3);
            if (what == 5 && lock.type == 2) continue;
            fill_both(STRUCT_AT, &lock, sizeof(lock));
            p = both(lx::SYS_fcntl, fd, what, At{ STRUCT_AT });
            step("fcntl(%ld, %lu, type %d from %d) = %ld", fd, what, lock.type, lock.whence, p.real);
        }
        if (!p.same() || !arenas_match()) return wrong("locks", run, p);
    }
    close_everything();
    clear_folder();
    return true;
}

template <typename Run>
void many(const char* what, Run one, u64 first, u32 runs, u32 steps) {
    u32 handles = g_domain->live;
    u32 good = 0;
    for (u32 i = 0; i < runs; ++i) {
        if (!one(first + i, steps)) break;
        ++good;
    }
    char line[160];
    snprintf(line, sizeof(line), "%s: %u runs of %u random calls give the same answers as Linux", what, runs, steps);
    expect(good == runs, line);
    if (good != runs) {
        close_everything();
        clear_folder();
        __builtin_memcpy(mine(0), g_theirs, ARENA);
        return;
    }
    expect(g_domain->live == handles && nothing_hidden(), "  and leave no handle, set or hidden file behind");
}

void failed_replace() {
    text_both(NAME_AT, "a");
    text_both(SECOND_AT, "b");
    i64 a = host_call(lx::SYS_open, g_mine + NAME_AT, lx::O_CREAT | lx::O_RDWR, 0644);
    i64 b = host_call(lx::SYS_open, g_mine + SECOND_AT, lx::O_CREAT | lx::O_RDWR, 0644);
    fill_both(DATA_AT, "keep", 5);
    host_call(lx::SYS_write, static_cast<u64>(b), g_mine + DATA_AT, 4);
    g_refuse_rename_to_visible = true;
    i64 r = host_call(lx::SYS_rename, g_mine + NAME_AT, g_mine + SECOND_AT);
    g_refuse_rename_to_visible = false;
    bool there = host_call(lx::SYS_access, g_mine + SECOND_AT, 0) == 0 && host_call(lx::SYS_access, g_mine + NAME_AT, 0) == 0;
    host_call(lx::SYS_write, static_cast<u64>(b), g_mine + DATA_AT, 4);
    host_call(lx::SYS_close, static_cast<u64>(a));
    host_call(lx::SYS_close, static_cast<u64>(b));
    i64 size = host_call(lx::SYS_stat, g_mine + SECOND_AT, g_mine + STRUCT_AT) == 0 ? reinterpret_cast<lx::Stat*>(mine(STRUCT_AT))->size : -1;
    if (r != lx::ENOSPC || !there || size != 8) printf("    a %ld, b %ld, rename %ld, both there %d, size %ld, hidden %d\n", a, b, r, there, size, !nothing_hidden());
    expect(r == lx::ENOSPC && there && size == 8 && nothing_hidden(), "a rename that fails leaves the file it would have replaced where it was");
    i64 exit_status = 0;
    b = host_call(lx::SYS_open, g_mine + SECOND_AT, lx::O_RDWR, 0);
    host_call(lx::SYS_unlink, g_mine + SECOND_AT);
    bool hidden = !nothing_hidden();
    try {
        host_call(lx::SYS_exit_group, 7);
    } catch (const Ended& e) {
        exit_status = e.status;
    }
    expect(hidden && exit_status == 7 && nothing_hidden(), "a deleted file that is still open is removed when the program exits");
    for (lx::Descriptor& d : lx::task::g_process.fd)
        if (&d - lx::task::g_process.fd > 2) d = lx::Descriptor{};
    for (lx::File& f : lx::fs::g_files)
        if (f.closing) f.refs = 0, f.kind = lx::Kind::Free, f.handle = 0, f.closing = false, f.doomed = 0;
    clear_folder();
}

constexpr u32 SPACE = 700;
constexpr u32 LIVE = 1;
struct Shadow {
    u8 live;
    u8 prot;
    u8 value;
    bool shared;
};
Shadow g_shadow[SPACE];
u32 g_shared_steps = 0;
constexpr u64 SPACE_AT = 0x300000000000ull;

bool space_holds(const char** why) {
    if (!lx::mem::sound()) return *why = "the map contradicts itself", false;
    if (!g_regions.consistent()) return *why = "the kernel's map is broken", false;
    for (u32 i = 0; i < SPACE; ++i) {
        u64 at = SPACE_AT + i * 4096ull;
        const Shadow& s = g_shadow[i];
        const lx::mem::Area* a = lx::mem::find(at);
        const vmregion::Region* r = g_regions.find(at);
        if ((a != nullptr) != (s.live != 0)) return *why = "a page is mapped that should not be, or the reverse", false;
        if (!a && r) return *why = "memory is left behind", false;
        if (!a) continue;
        if (a->prot != s.prot) return *why = "a page has the wrong protection", false;
        if (r && r->prot != lx::mem::usable(s.prot)) return *why = "the kernel has another protection", false;
        if (r && lx::mem::usable(s.prot) & lx::PROT_READ) {
            const u8* p = reinterpret_cast<const u8*>(at);
            if (p[0] != s.value || p[4095] != s.value) return *why = "a page lost its content", false;
        }
        if (!r && s.value) return *why = "a written page has no memory", false;
    }
    return true;
}

bool memory_run(u64 run, u32 steps, bool refusals) {
    seed(run);
    __builtin_memset(g_shadow, 0, sizeof(g_shadow));
    const char* why = "";
    g_steps = 0;
    for (u32 i = 0; i < steps; ++i) {
        u32 first = static_cast<u32>(below(SPACE)), count = 1 + static_cast<u32>(below(below(4) ? 12 : 200));
        if (first + count > SPACE) count = SPACE - first;
        u64 at = SPACE_AT + first * 4096ull, bytes = count * 4096ull;
        static const u8 prots[] = { 3, 3, 3, 1, 0, 5, 4 };
        u8 prot = prots[below(7)];
        bool all = true, some = false;
        for (u32 k = first; k < first + count; ++k) {
            all = all && g_shadow[k].live;
            some = some || g_shadow[k].live;
        }
        if (refusals && below(3) == 0) {
            u64 when = 1 + below(3);
            switch (below(3)) {
                case 0: g_refuse_maps = when; break;
                case 1: g_refuse_protects = when; break;
                default: g_refuse_unmaps = when;
            }
        }
        i64 want = 0, got = 0;
        bool doubtful = false;
        if (below(12) == 0) {
            const bool done = lx::mem::share_areas();
            g_shared_steps += done;
            step("share all = %d", done);
            if (!done && !refusals) printf("    more shared maps than fit, seed %lu\n", run);
        }
        switch (below(6)) {
            case 0: {
                const bool shared = below(4) == 0;
                bool polite = below(3) == 0;
                got = host_call(lx::SYS_mmap, at, bytes, prot, (shared ? lx::MAP_SHARED : lx::MAP_PRIVATE) | lx::MAP_ANONYMOUS | (polite ? lx::MAP_FIXED_NOREPLACE : lx::MAP_FIXED), ~0ull, 0);
                want = polite && some ? lx::EEXIST : static_cast<i64>(at);
                step("mmap(%u, %u, %u, %d, %d) = %ld", first, count, prot, polite, shared, got);
                if (got == want && want > 0)
                    for (u32 k = first; k < first + count; ++k) g_shadow[k] = { LIVE, prot, 0, shared };
                doubtful = true;
                break;
            }
            case 1:
                got = host_call(lx::SYS_munmap, at, bytes);
                step("munmap(%u, %u) = %ld", first, count, got);
                if (got == 0)
                    for (u32 k = first; k < first + count; ++k) g_shadow[k] = {};
                doubtful = true;
                break;
            case 2:
                got = host_call(lx::SYS_mprotect, at, bytes, prot);
                want = all ? 0 : lx::ENOMEM;
                step("mprotect(%u, %u, %u) = %ld", first, count, prot, got);
                if (got == 0)
                    for (u32 k = first; k < first + count; ++k) g_shadow[k].prot = prot;
                break;
            case 3:
                got = host_call(lx::SYS_madvise, at, bytes, 4);
                want = all ? 0 : lx::ENOMEM;
                step("discard(%u, %u) = %ld", first, count, got);
                if (got == 0)
                    for (u32 k = first; k < first + count; ++k)
                        if (!g_shadow[k].shared) g_shadow[k].value = 0;
                doubtful = true;
                break;
            default: {
                count = count > 20 ? 20 : count;
                u8 value = static_cast<u8>(1 + below(255));
                step("write(%u, %u)", first, count);
                for (u32 k = first; k < first + count; ++k) {
                    u64 page = SPACE_AT + k * 4096ull;
                    bool may = g_shadow[k].live && (g_shadow[k].prot & lx::PROT_WRITE);
                    bool can = lx::mem::writable(page, 4096);
                    if (can != may && !(may && g_refuse_maps == 0 && refusals) && !(may && refusals)) {
                        ++g_failures;
                        printf("FAIL: memory, seed %lu: page %u may be written: %d, the host says %d\n", run, k, may, can);
                        return false;
                    }
                    if (!can) continue;
                    __builtin_memset(reinterpret_cast<void*>(page), value, 4096);
                    g_shadow[k].value = value;
                }
            }
        }
        bool refused = refusals && got == lx::ENOMEM && want != lx::ENOMEM;
        g_refuse_maps = g_refuse_protects = g_refuse_unmaps = 0;
        if (refused && doubtful) {
            for (u32 k = first; k < first + count; ++k) {
                u64 page = SPACE_AT + k * 4096ull;
                const lx::mem::Area* a = lx::mem::find(page);
                if ((a != nullptr) != (g_shadow[k].live != 0) || (a && a->prot != g_shadow[k].prot)) {
                    ++g_failures;
                    printf("FAIL: memory, seed %lu: a refused call changed the map\n", run);
                    return false;
                }
                if (g_regions.find(page) == nullptr) g_shadow[k].value = 0;
                else if (g_shadow[k].prot & lx::PROT_READ) g_shadow[k].value = *reinterpret_cast<u8*>(page);
            }
        }
        if ((got != want && !refused) || !space_holds(&why)) {
            ++g_failures;
            printf("FAIL: memory, seed %lu, step %u: got %ld, wanted %ld (%s)\n", run, i, got, want, why);
            for (u32 k = g_steps > 12 ? g_steps - 12 : 0; k < g_steps; ++k) printf("    %s\n", g_trace[k % 64]);
            return false;
        }
    }
    return host_call(lx::SYS_munmap, SPACE_AT, SPACE * 4096ull) == 0 && lx::mem::find(SPACE_AT) == nullptr;
}

void memory_checks() {
    u32 good = 0;
    const u32 held = g_objects;
    for (u64 run = 1; run <= 60; ++run) good += memory_run(run, 220, false);
    expect(good == 60, "memory: 60 runs of 220 random map, protect, discard and write steps keep every page as expected");
    lx::mem::forget_shared();
    expect(g_shared_steps > 100 && g_objects == held, "and sharing some of it changes nothing and leaves no object behind");
    good = 0;
    for (u64 run = 1; run <= 60; ++run) good += memory_run(1000 + run, 220, true);
    expect(good == 60, "memory: the same while the kernel refuses some requests");

    u32 kept = lx::mem::g.areas;
    i64 wide = host_call(lx::SYS_mmap, 0, 4 << 20, 3, lx::MAP_PRIVATE | lx::MAP_ANONYMOUS, ~0ull, 0);
    u64 low = static_cast<u64>(wide), high = low + (3 << 20);
    bool apart = lx::mem::writable(low, 8) && lx::mem::writable(high, 8) && !g_regions.find(low + (2 << 20));
    g_refuse_protects = 2;
    i64 half = host_call(lx::SYS_mprotect, low, 4 << 20, 1);
    g_refuse_protects = 0;
    expect(apart && half == lx::ENOMEM && g_regions.find(low)->prot == 3 && g_regions.find(high)->prot == 3 && lx::mem::find(low)->prot == 3, "a protection change that fails half way is undone");
    host_call(lx::SYS_munmap, low, 4 << 20);
    i64 a = host_call(lx::SYS_mmap, 0, 4 << 20, 3, lx::MAP_PRIVATE | lx::MAP_ANONYMOUS, ~0ull, 0);
    expect(a > 0 && g_regions.find(static_cast<u64>(a)) == nullptr, "a large map takes no memory until it is used");
    bool filled = lx::mem::writable(static_cast<u64>(a) + 100000, 8);
    u64 at = static_cast<u64>(a);
    *reinterpret_cast<u64*>(at + 100000) = 77;
    i64 b = host_call(lx::SYS_mremap, at, 4 << 20, 8 << 20, 1);
    expect(filled && b > 0 && *reinterpret_cast<u64*>(static_cast<u64>(b) + 100000) == 77, "growing a map keeps its content");
    i64 wall = host_call(lx::SYS_mmap, static_cast<u64>(b) + (8 << 20), 4096, 1, lx::MAP_PRIVATE | lx::MAP_ANONYMOUS | lx::MAP_FIXED, ~0ull, 0);
    i64 c = host_call(lx::SYS_mremap, static_cast<u64>(b), 8 << 20, 16 << 20, 0);
    i64 d = host_call(lx::SYS_mremap, static_cast<u64>(b), 8 << 20, 16 << 20, 1);
    expect(wall > 0 && c == lx::ENOMEM && d > 0 && d != b && *reinterpret_cast<u64*>(static_cast<u64>(d) + 100000) == 77 && !lx::mem::find(static_cast<u64>(b)), "a map with no room behind it moves, with its content");
    host_call(lx::SYS_munmap, static_cast<u64>(d), 16 << 20);
    host_call(lx::SYS_munmap, static_cast<u64>(wall), 4096);
    expect(lx::mem::g.areas == kept, "and everything can be unmapped again");
    expect(host_call(lx::SYS_mmap, lx::mem::HOST_BASE, 4096, 3, lx::MAP_PRIVATE | lx::MAP_ANONYMOUS | lx::MAP_FIXED, ~0ull, 0) == lx::ENOMEM &&
               host_call(lx::SYS_munmap, lx::mem::HOST_BASE, 4096) == 0 && host_call(lx::SYS_mprotect, lx::mem::HOST_BASE, 4096, 1) == lx::ENOMEM &&
               !lx::mem::readable(lx::mem::HOST_BASE, 1),
           "a program cannot reach the host's own memory");
    expect(host_call(lx::SYS_mmap, 0, 4096, 7, lx::MAP_PRIVATE | lx::MAP_ANONYMOUS, ~0ull, 0) == lx::EACCES, "memory that is writable and executable is refused");
    u64 end = ~0ull & ~4095ull;
    expect(!lx::mem::readable(end, 4096) && !lx::mem::readable(8, ~0ull) && host_call(lx::SYS_munmap, 4096, end) == lx::EINVAL && host_call(lx::SYS_mprotect, 0x200000000000ull, end, 1) == lx::ENOMEM &&
               host_call(lx::SYS_madvise, 0x200000000000ull, end, 4) == lx::EINVAL && host_call(lx::SYS_mmap, 0, end, 3, lx::MAP_PRIVATE | lx::MAP_ANONYMOUS, ~0ull, 0) == lx::ENOMEM,
           "lengths that wrap around are refused");
}

void signal_checks() {
    lx::Thread& t = self();
    alignas(16) static u8 floating[512];
    alignas(16) static u8 before[512];
    asm volatile("fxsave64 (%0)" : : "r"(floating) : "memory");
    for (u32 i = 0; i < 256; ++i) floating[160 + i] = static_cast<u8>(i * 7);
    __builtin_memcpy(before, floating, 512);
    t.floating = floating;
    lx::sig::measure_state();
    u64 stack = static_cast<u64>(host_call(lx::SYS_mmap, 0, 65536, 3, lx::MAP_PRIVATE | lx::MAP_ANONYMOUS, ~0ull, 0));
    lx::Action a{ 0x5000, lx::SA_SIGINFO | lx::SA_RESTORER, 0x6000, 0 };
    lx::Process& p = lx::task::g_process;
    p.action[lx::SIGUSR1] = a;
    u32 exact = 0;
    seed(5);
    for (u32 run = 0; run < 300; ++run) {
        u64* r = reinterpret_cast<u64*>(&t.record);
        for (u32 i = 4; i < sizeof(trapabi::Record) / 8; ++i) r[i] = rnd();
        t.record.kind = trapabi::KIND_SYSCALL;
        t.record.rip = 0x400000 + below(1 << 20);
        t.record.rflags = trapabi::FLAGS_FORCED | (rnd() & lx::sig::RFLAGS_KEPT);
        t.record.rsp = stack + 40000 + below(20000);
        t.record.rax = 5;
        t.mask = 0;
        trapabi::Record want = t.record;
        host_call(lx::SYS_tkill, t.tid, lx::SIGUSR1);
        lx::sig::deliver(t, false, 0);
        bool entered = t.record.rip == 0x5000 && t.record.rdi == lx::SIGUSR1 && (t.record.rsp & 15) == 8 && t.record.rsp + lx::sig::frame_bytes() <= want.rsp - lx::sig::RED_ZONE + 256 &&
                       *reinterpret_cast<u64*>(t.record.rsp) == 0x6000 && t.mask == lx::task::bit(lx::SIGUSR1);
        __builtin_memset(floating + 160, 0, 256);
        t.record.rsp += 8;
        t.record.rax = lx::SYS_rt_sigreturn;
        lx::calls::syscall(t);
        bool back = memcmp(&t.record.rax, &want.rax, sizeof(want) - __builtin_offsetof(trapabi::Record, rax)) == 0 && t.mask == 0 && memcmp(floating + 160, before + 160, 256) == 0;
        exact += entered && back;
    }
    expect(exact == 300, "signals: a handler is entered with a proper frame, and coming back restores every register");
    u32 safe = 0, taken = 0;
    for (u32 run = 0; run < 20000; ++run) {
        t.record = trapabi::Record{};
        t.record.kind = trapabi::KIND_SYSCALL;
        t.record.rip = 0x400000;
        t.record.rsp = stack + 60000;
        t.record.rflags = trapabi::FLAGS_FORCED;
        t.mask = 0;
        host_call(lx::SYS_tkill, t.tid, lx::SIGUSR1);
        lx::sig::deliver(t, false, 0);
        u8* frame = reinterpret_cast<u8*>(t.record.rsp);
        u64 room = stack + 60000 - t.record.rsp;
        for (u64 n = 1 + below(6); n; --n) {
            u64 at = below(2) ? below(sizeof(lx::SignalFrame)) : below(room);
            if (below(2)) frame[at] = static_cast<u8>(rnd());
            else *reinterpret_cast<u64*>(frame + (at & ~7ull)) = below(2) ? rnd() : ~0ull << below(64);
        }
        t.record.rsp += 8;
        bool came = lx::sig::come_back(t);
        taken += came;
        const trapabi::Record& r = t.record;
        safe += !came || (r.rip != 0 && r.rip < userabi::USER_LIMIT && trapabi::clean_flags(r.rflags) == r.rflags && !(t.mask & lx::task::UNBLOCKABLE));
        t.alternate = lx::AltStack{};
        t.alternate.flags = lx::SS_DISABLE;
    }
    char line[140];
    snprintf(line, sizeof(line), "signals: 20000 damaged frames never give a state the kernel would refuse (%u were accepted)", taken);
    expect(safe == 20000 && taken > 1000, line);
    p.action[lx::SIGUSR1] = lx::Action{};
    t.mask = 0;
    host_call(lx::SYS_munmap, stack, 65536);
}

constexpr u32 FILE_BYTES = 0x3000;
u8 g_image[FILE_BYTES];

void w16(u32 at, u16 v) { __builtin_memcpy(g_image + at, &v, 2); }
void w32(u32 at, u32 v) { __builtin_memcpy(g_image + at, &v, 4); }
void w64(u32 at, u64 v) { __builtin_memcpy(g_image + at, &v, 8); }
void segment(u32 at, u32 type, u32 flags, u64 offset, u64 address, u64 file, u64 memory) {
    w32(at, type);
    w32(at + 4, flags);
    w64(at + 8, offset);
    w64(at + 16, address);
    w64(at + 24, address);
    w64(at + 32, file);
    w64(at + 40, memory);
    w64(at + 48, 0x1000);
}

void build_program(bool fixed) {
    u64 base = fixed ? 0x310000000000ull : 0;
    for (u32 i = 0; i < FILE_BYTES; ++i) g_image[i] = static_cast<u8>(i * 31 + (i >> 8));
    __builtin_memset(g_image, 0, 64 + 56 * 4);
    __builtin_memcpy(g_image, "\x7F" "ELF\x02\x01\x01", 7);
    w16(16, fixed ? 2 : 3);
    w16(18, 62);
    w32(20, 1);
    w64(24, base + 0x1010);
    w64(32, 64);
    w16(52, 64);
    w16(54, 56);
    w16(56, 3);
    segment(64, elf::PT_LOAD, 4, 0, base, 0x300, 0x300);
    segment(120, elf::PT_LOAD, 5, 0x1000, base + 0x1000, 0x800, 0x800);
    segment(176, elf::PT_LOAD, 6, 0x1F00, base + 0x2F00, 0x200, 0x5000);
}

i64 load_image(lx::exec::Loaded* out, const char** why) {
    u64 file = 0;
    (void)os::file_unlink(lx::fs::g_work, "prog", 4, 0);
    os::file_create(lx::fs::g_work, "prog", 4, lens::RIGHTS_ALL_BITS, 0, &file);
    os::file_write(file, 0, g_image, FILE_BYTES);
    os::handle_close(file);
    os::file_open(lx::fs::g_work, "prog", 4, 1, &file);
    i64 e = lx::exec::load_file(file, true, out, why);
    os::handle_close(file);
    return e;
}

void drop_all(u64 floor) {
    while (lx::mem::g.areas) {
        lx::mem::Area last = lx::mem::g.area[lx::mem::g.areas - 1];
        if (last.base < floor) return;
        host_call(lx::SYS_munmap, last.base, last.end - last.base);
    }
}

void load_checks() {
    lx::exec::Loaded out{};
    const char* why = "";
    for (u32 kind = 0; kind < 2; ++kind) {
        bool fixed = kind == 0;
        build_program(fixed);
        i64 e = load_image(&out, &why);
        u64 base = fixed ? 0x310000000000ull : out.bias;
        bool good = e == 0 && out.entry == base + 0x1010 && out.headers == base + 64 && out.header_count == 3 && lx::mem::sound();
        good = good && lx::mem::readable(base, 0x7F00) && memcmp(reinterpret_cast<void*>(base + 0x1000), g_image + 0x1000, 0x800) == 0 && memcmp(reinterpret_cast<void*>(base + 0x2F00), g_image + 0x1F00, 0x200) == 0;
        for (u64 at = base + 0x3100; good && at < base + 0x7F00; ++at) good = *reinterpret_cast<u8*>(at) == 0;
        good = good && !lx::mem::writable(base + 0x1000, 1) && lx::mem::find(base + 0x1000)->prot == 5 && lx::mem::find(base)->prot == 1 && lx::mem::writable(base + 0x2F00, 0x5000);
        expect(good, fixed ? "a program at a fixed address is loaded as its headers say" : "a program that can load anywhere is loaded with one bias");
        if (!fixed) {
            static const char text[] = "prog\0one\0\0A=1\0LONG=xxxxxxxxxxxxxxxxxxxxxxxx";
            const lx::exec::Words words{ reinterpret_cast<u64>(text), sizeof(text), 3, 2 };
            u64 top = 0;
            good = lx::exec::build_stack(out, 0x1234000, "/program/prog", words, &top, 0x330000000000ull) && (top & 15) == 0;
            u64* s = reinterpret_cast<u64*>(top);
            good = good && s[0] == 3 && lx::same_text(reinterpret_cast<char*>(s[1]), "prog") && lx::same_text(reinterpret_cast<char*>(s[3]), "") && s[4] == 0 &&
                   lx::same_text(reinterpret_cast<char*>(s[5]), "A=1") && s[7] == 0;
            bool phdr = false, interpreter = false, ended = false;
            for (u64* x = s + 8; good && !ended; x += 2) {
                phdr = phdr || (x[0] == 3 && x[1] == out.headers);
                interpreter = interpreter || (x[0] == 7 && x[1] == 0x1234000);
                ended = x[0] == 0;
            }
            expect(good && phdr && interpreter, "the first stack holds the arguments, the environment and the auxiliary values");
        }
        drop_all(0x300000000000ull);
    }
    u32 refused = 0, loaded = 0, broken = 0;
    g_may_collide = true;
    seed(9);
    for (u32 run = 0; run < 3000; ++run) {
        build_program(below(2) != 0);
        for (u64 n = 1 + below(3); n; --n) {
            u32 at = static_cast<u32>(below(64 + 56 * 3));
            if (below(2)) g_image[at] = static_cast<u8>(rnd());
            else w64(at & ~7u, below(2) ? rnd() : ~0ull << below(64));
        }
        why = "";
        i64 e = load_image(&out, &why);
        if (e == 0) ++loaded;
        else ++refused;
        if (!lx::mem::sound() || !g_regions.consistent() || (e && !why[0])) ++broken;
        for (u32 i = 0; i < lx::mem::g.areas;) {
            lx::mem::Area area = lx::mem::g.area[i];
            if (area.base <= g_mine && area.end > g_mine) ++i;
            else host_call(lx::SYS_munmap, area.base, area.end - area.base);
        }
    }
    char line[140];
    snprintf(line, sizeof(line), "3000 damaged programs are loaded (%u) or refused with a reason (%u), and the memory map stays sound", loaded, refused);
    expect(broken == 0 && loaded && refused, line);
    (void)os::file_unlink(lx::fs::g_work, "prog", 4, 0);
}

constexpr u32 WORKERS = 6;
constexpr u32 TURNS = 1500;
u32* g_word;
u32* g_condition;
u64 g_inside = 0;
u64 g_total = 0;
u32 g_worker_errors = 0;
volatile u32 g_finished = 0;

i64 call_as(lx::Thread& t, u64 nr, u64 a, u64 b, u64 c, u64 d = 0, u64 e = 0, u64 f = 0) { return lx::calls::answer(t, nr, lx::calls::Args{ a, b, c, d, e, f }); }

void lock_word(lx::Thread& t) {
    u32 seen = 0;
    if (__atomic_compare_exchange_n(g_word, &seen, 1u, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
    while (__atomic_exchange_n(g_word, 2u, __ATOMIC_ACQUIRE) != 0) {
        i64 r = call_as(t, lx::SYS_futex, reinterpret_cast<u64>(g_word), lx::FUTEX_WAIT | lx::FUTEX_PRIVATE, 2);
        if (r == lx::RESTART) {
            u32 signal;
            lx::SignalNote note;
            (void)lx::task::take_signal(t, ~0ull, &signal, &note);
        } else if (r != 0 && r != lx::EAGAIN) {
            __atomic_add_fetch(&g_worker_errors, 1u, __ATOMIC_RELAXED);
        }
    }
}

void unlock_word(lx::Thread& t) {
    if (__atomic_exchange_n(g_word, 0u, __ATOMIC_RELEASE) == 2) call_as(t, lx::SYS_futex, reinterpret_cast<u64>(g_word), lx::FUTEX_WAKE | lx::FUTEX_PRIVATE, 1);
}

void* worker(void* p) {
    lx::Thread& t = *static_cast<lx::Thread*>(p);
    for (u32 i = 0; i < TURNS; ++i) {
        lock_word(t);
        if (__atomic_add_fetch(&g_inside, 1u, __ATOMIC_SEQ_CST) != 1) __atomic_add_fetch(&g_worker_errors, 1u, __ATOMIC_RELAXED);
        ++g_total;
        if (i % 64 == 0) sched_yield();
        __atomic_sub_fetch(&g_inside, 1u, __ATOMIC_SEQ_CST);
        unlock_word(t);
        if (i % 7 == t.tid % 7) call_as(t, lx::SYS_tkill, 2 + (t.tid + i) % WORKERS, lx::SIGUSR1, 0);
    }
    __atomic_add_fetch(&g_finished, 1u, __ATOMIC_SEQ_CST);
    return nullptr;
}

void* sleeper(void* p) {
    lx::Thread& t = *static_cast<lx::Thread*>(p);
    i64 r = call_as(t, lx::SYS_futex, reinterpret_cast<u64>(g_condition), lx::FUTEX_WAIT | lx::FUTEX_PRIVATE, 0);
    if (r != 0) __atomic_add_fetch(&g_worker_errors, 1u, __ATOMIC_RELAXED);
    __atomic_add_fetch(&g_finished, 1u, __ATOMIC_SEQ_CST);
    return nullptr;
}

void futex_checks() {
    g_word = reinterpret_cast<u32*>(mine(0));
    g_condition = reinterpret_cast<u32*>(mine(64));
    *g_word = *g_condition = 0;
    lx::Process& p = lx::task::g_process;
    p.action[lx::SIGUSR1] = lx::Action{ 0x5000, lx::SA_RESTART | lx::SA_RESTORER, 0x6000, 0 };
    pthread_t id[WORKERS];
    for (u32 i = 0; i < WORKERS; ++i) {
        lx::Thread& t = lx::task::g_thread[1 + i];
        t.process = &p;
        t.tid = t.native = 2 + i;
        t.life = static_cast<u32>(lx::Life::Live);
    }
    for (u32 i = 0; i < WORKERS; ++i) pthread_create(&id[i], nullptr, worker, &lx::task::g_thread[1 + i]);
    for (u32 i = 0; i < WORKERS; ++i) pthread_join(id[i], nullptr);
    expect(g_total == WORKERS * TURNS && g_worker_errors == 0 && lx::task::g_waiters == nullptr, "six threads share a futex lock while signals interrupt their waits");
    for (u32 i = 0; i < WORKERS; ++i) lx::task::g_thread[1 + i].pending = 0;
    p.action[lx::SIGUSR1] = lx::Action{};
    g_finished = 0;
    for (u32 i = 0; i < WORKERS; ++i) pthread_create(&id[i], nullptr, sleeper, &lx::task::g_thread[1 + i]);
    auto waiting = [] {
        lx::Guard guard(lx::task::g_futex_lock);
        u32 n = 0;
        for (lx::Waiter* w = lx::task::g_waiters; w; w = w->next) ++n;
        return n;
    };
    while (waiting() != WORKERS) usleep(100);
    lx::Thread& me = self();
    u64 from = reinterpret_cast<u64>(g_condition), to = reinterpret_cast<u64>(g_word);
    i64 stale = call_as(me, lx::SYS_futex, from, lx::FUTEX_CMP_REQUEUE | lx::FUTEX_PRIVATE, 1, 100, to, 5);
    i64 moved = call_as(me, lx::SYS_futex, from, lx::FUTEX_CMP_REQUEUE | lx::FUTEX_PRIVATE, 1, 100, to, 0);
    i64 none = call_as(me, lx::SYS_futex, from, lx::FUTEX_WAKE | lx::FUTEX_PRIVATE, 100);
    i64 two = call_as(me, lx::SYS_futex, to, lx::FUTEX_WAKE | lx::FUTEX_PRIVATE, 2);
    while (__atomic_load_n(&g_finished, __ATOMIC_SEQ_CST) < 3) usleep(100);
    bool three_left = waiting() == 3;
    i64 rest = call_as(me, lx::SYS_futex, to, lx::FUTEX_WAKE | lx::FUTEX_PRIVATE, 100);
    for (u32 i = 0; i < WORKERS; ++i) pthread_join(id[i], nullptr);
    expect(stale == lx::EAGAIN && moved == 6 && none == 0 && two == 2 && three_left && rest == 3 && g_worker_errors == 0, "waiting threads move from one futex to another and wake there");
    for (u32 i = 0; i < WORKERS; ++i) lx::task::g_thread[1 + i].life = static_cast<u32>(lx::Life::Free);
}

struct Shown {
    char row[256];
    u32 at, used;
    u64 above;

    void one(char c) {
        if (c == '\n') {
            for (u32 i = 0; i < used; ++i) above = (above ^ static_cast<u8>(row[i])) * 0x100000001B3ull;
            above = above * 31 + 7;
            used = 0;
        } else if (c == '\r') {
            at = 0;
        } else if (c == '\b') {
            if (at) --at;
        } else if (c == '\t') {
            at = (at / 8 + 1) * 8;
        } else {
            while (used <= at && used < sizeof(row)) row[used++] = ' ';
            if (at < sizeof(row)) row[at++] = c;
        }
        while (used && row[used - 1] == ' ') --used;
    }
    bool same(const Shown& o) const { return at == o.at && used == o.used && above == o.above && memcmp(row, o.row, used) == 0; }
};

struct Terminals {
    i64 master = -1;
    i64 fd = -1;
    u64 keys = 0;
    u64 screen = 0;
    Shown here{}, there{};

    bool open() {
        u64 pair[2];
        if (os::pipe_create(65536, pair) != 0) return false;
        lx::tty::g_keys = pair[0];
        keys = pair[1];
        if (os::pipe_create(65536, pair) != 0) return false;
        screen = pair[0];
        lx::tty::g_screen.handle = pair[1];
        lx::tty::g_own = lx::tty::Shared{ 0, 0, lx::tty::USUAL, { 24, 80, 0, 0 }, 0, 0, {}, 0 };
        lx::tty::g_applied = lx::tty::USUAL;
        lx::tty::g_looked = 0;
        for (u64& a : lx::tty::g_answered) a = 0;
        lx::tty::g_ended = false;
        lx::tty::g_line = ttyline::Line{};
        lx::fs::g_terminal = true;
        text_both(NAME_AT, "/dev/tty");
        fd = host_call(lx::SYS_openat, lx::AT_FDCWD, g_mine + NAME_AT, lx::O_RDWR | lx::O_NONBLOCK);
        i64 m = linux_call(lx::SYS_openat, lx::AT_FDCWD, reinterpret_cast<u64>("/dev/ptmx"), lx::O_RDWR | 0400 | lx::O_NONBLOCK);
        u32 locked = 0;
        linux_call(lx::SYS_ioctl, m, 0x40045431, reinterpret_cast<u64>(&locked));
        i64 slave = linux_call(lx::SYS_ioctl, m, 0x5441, lx::O_RDWR | 0400 | lx::O_NONBLOCK);
        if (fd < 0 || m < 0 || slave < 0) return false;
        master = linux_call(lx::SYS_dup2, m, 100);
        linux_call(lx::SYS_close, m);
        if (slave != fd) {
            linux_call(lx::SYS_dup2, slave, fd);
            linux_call(lx::SYS_close, slave);
        }
        lx::tty::WindowSize size{ 24, 80, 0, 0 };
        linux_call(lx::SYS_ioctl, fd, 0x5414, reinterpret_cast<u64>(&size));
        linux_call(lx::SYS_ioctl, fd, 0x5404, reinterpret_cast<u64>(&lx::tty::USUAL));
        return true;
    }

    void close() {
        linux_call(lx::SYS_close, master);
        linux_call(lx::SYS_close, fd);
        host_call(lx::SYS_close, fd);
        os::handle_close(lx::tty::g_keys);
        os::handle_close(lx::tty::g_screen.handle);
        os::handle_close(keys);
        os::handle_close(screen);
        lx::tty::g_keys = lx::tty::g_screen.handle = 0;
        lx::fs::g_terminal = false;
    }

    u32 pending() {
        u32 n = 0;
        linux_call(lx::SYS_ioctl, fd, 0x541B, reinterpret_cast<u64>(&n));
        return n;
    }

    void type(const char* text, u32 length) {
        os::file_write(keys, 0, text, length);
        const bool busy = pending() != 0;
        linux_call(lx::SYS_write, master, reinterpret_cast<u64>(text), length);
        if (busy) usleep(300);
    }

    bool watch() {
        lx::Poll one{ static_cast<i32>(fd), 1, 0 };
        linux_call(lx::SYS_poll, reinterpret_cast<u64>(&one), 1, 0);
        lx::tty::take(self(), 0, true);
        char text[512];
        for (;;) {
            i64 n = os::file_read(screen, 0, text, sizeof(text));
            if (n <= 0) break;
            for (i64 i = 0; i < n; ++i) {
                if (text[i] == 0x1B && i + 1 < n && text[i + 1] == 'D') here.one('\n'), ++i;
                else if (text[i] == '\n') here.one('\r'), here.one('\n');
                else here.one(text[i]);
            }
        }
        for (u32 patience = 0;; ++patience) {
            for (;;) {
                i64 n = linux_call(lx::SYS_read, master, reinterpret_cast<u64>(text), sizeof(text));
                if (n <= 0) break;
                for (i64 i = 0; i < n; ++i) there.one(text[i]);
            }
            if ((here.same(there) && pending() == lx::tty::waiting()) || patience == 50) break;
            usleep(200 + patience * 100);
        }
        return here.same(there) && pending() == lx::tty::waiting();
    }
};

constexpr u32 KEY_SIGNALS[] = { lx::SIGINT, lx::SIGQUIT, lx::SIGTSTP };

bool terminal_try(u64 run, u32 steps, bool last) {
    seed(run);
    g_steps = 0;
    Terminals t;
    if (!t.open()) return printf("FAIL: no terminals to compare\n"), ++g_failures, false;
    for (u32 s : KEY_SIGNALS) lx::task::g_process.action[s].handler = lx::SIG_IGN;
    const bool switches = run % 2, raw_output = run / 2 % 2;
    const i64 fd = t.fd;
    bool good = true;
    bool unseen = false;
    for (u32 i = 0; i < steps && good; ++i) {
        Pair p{ 0, 0 };
        const u64 choice = unseen ? 3 : below(12);
        unseen = choice < 3 && below(2);
        switch (choice) {
            case 0:
            case 1:
            case 2: {
                static const char special[] = "\x7F\x7F\x7F\x15\x17\x17\x16\x12\r\r\r\n\t\x01\x1b\x11 _-.";
                char text[24];
                u32 n = 1 + static_cast<u32>(below(20));
                for (u32 k = 0; k < n; ++k) text[k] = below(3) ? "abz09 "[below(6)] : special[below(sizeof(special) - 1)];
                for (u32 k = 0; k < n; ++k)
                    if (raw_output && text[k] == '\t') text[k] = 't';
                if (!switches && below(4) == 0) text[below(n)] = 4;
                if (below(12) == 0) text[0] = "\x03\x1c\x1a"[below(3)], n = 1;
                unseen = unseen && t.pending() == 0 && !(n == 1 && (text[0] == 3 || text[0] == 0x1c || text[0] == 0x1a));
                t.type(text, n);
                char shown[100];
                u32 at = 0;
                for (u32 k = 0; k < n; ++k) at += snprintf(shown + at, 5, static_cast<u8>(text[k]) < 0x20 || text[k] == 0x7F ? "\\x%02x" : "%c", static_cast<u8>(text[k]));
                step("type %s", shown);
                break;
            }
            case 3:
            case 4:
            case 5: {
                u64 length = below(3) ? 1 + below(30) : 4096;
                both(lx::SYS_poll, At{ STRUCT_AT + 512 }, 0, 0);
                p = both(lx::SYS_read, fd, At{ DATA_AT }, length);
                step("read(%lu) = %ld", length, p.real);
                break;
            }
            case 6: {
                lx::Poll one{ static_cast<i32>(fd), static_cast<i16>(1 + below(5)), 0 };
                fill_both(STRUCT_AT, &one, sizeof(one));
                p = both(lx::SYS_poll, At{ STRUCT_AT }, 1, 0);
                step("poll(%d) = %ld, %d", one.events, p.real, reinterpret_cast<lx::Poll*>(g_theirs + STRUCT_AT)->returned);
                break;
            }
            case 7: {
                using namespace lx::tty;
                Termios n = lx::tty::USUAL;
                auto maybe = [&](u32& word, u32 bits) { if (below(4) == 0) word ^= bits; };
                maybe(n.input, ICRNL);
                maybe(n.input, INLCR);
                maybe(n.input, IXON);
                if (raw_output) maybe(n.output, OPOST);
                if (raw_output) maybe(n.output, ONLCR);
                maybe(n.local, ECHO);
                maybe(n.local, ISIG);
                maybe(n.local, IEXTEN);
                maybe(n.local, ECHOCTL);
                maybe(n.local, ECHONL);
                maybe(n.local, NOFLSH);
                maybe(n.local, ECHOKE);
                if (switches && below(2)) n.local &= ~ICANON;
                n.key[VMIN] = static_cast<u8>(below(4));
                n.key[VERASE] = below(5) ? 127 : 8;
                fill_both(STRUCT_AT, &n, sizeof(n));
                u64 how = 0x5402 + below(3);
                p = both(lx::SYS_ioctl, fd, how, At{ STRUCT_AT });
                step("set(%lx, %x %x %x, min %u) = %ld", how, n.input, n.output, n.local, n.key[VMIN], p.real);
                break;
            }
            case 8:
                p = both(lx::SYS_ioctl, fd, below(2) ? 0x5401 : 0x5413, At{ STRUCT_AT });
                step("settings or size = %ld", p.real);
                break;
            case 9: {
                static const char* const text[] = { "name: ", "one\ntwo\n", "x", "\ttab" };
                const char* w = text[below(raw_output ? 3 : 4)];
                text_both(NAME_AT, w);
                p = both(lx::SYS_write, fd, At{ NAME_AT }, lx::text_length(w));
                step("write %lu bytes = %ld", lx::text_length(w), p.real);
                break;
            }
            case 10: {
                u64 which = below(4);
                p = both(lx::SYS_ioctl, fd, 0x540B, which);
                step("flush(%lu) = %ld", which, p.real);
                break;
            }
            default: {
                lx::Stat a{}, b{};
                i64 x = host_call(lx::SYS_fstat, fd, g_mine + STRUCT_AT);
                __builtin_memcpy(&a, mine(STRUCT_AT), sizeof(a));
                i64 y = linux_call(lx::SYS_fstat, fd, reinterpret_cast<u64>(&b));
                __builtin_memcpy(mine(STRUCT_AT), g_theirs + STRUCT_AT, sizeof(a));
                p = Pair{ x == 0 ? static_cast<i64>(a.mode & 0170000) : x, y == 0 ? static_cast<i64>(b.mode & 0170000) : y };
                step("fstat = %lo", p.real);
            }
        }
        const bool screens = unseen || t.watch();
        if (p.same() && arenas_match() && screens) continue;
        good = false;
        if (last) wrong("terminal", run, p);
        if (last && !screens) printf("    the screens differ: \"%.*s\" at %u here, \"%.*s\" at %u on Linux; %u and %u bytes wait\n", t.here.used, t.here.row, t.here.at, t.there.used, t.there.row, t.there.at, lx::tty::waiting(), t.pending());
    }
    t.close();
    for (u32 s : KEY_SIGNALS) lx::task::g_process.action[s].handler = 0;
    return good;
}

bool terminal_run(u64 run, u32 steps) {
    for (u32 left = 3; left--;) {
        if (terminal_try(run, steps, left == 0)) return true;
        __builtin_memcpy(mine(0), g_theirs, ARENA);
    }
    return false;
}

struct Chorus {
    alignas(8) u8 memory[1 << 20];
    u8 heard[1 << 20];
    u64 bytes, read, length;
    u32 frame, opened, closed;
    bool slow, still;
} g_chorus;

bool chorus_open(const u8* request, u32, u64 bytes, voice::Line* out) {
    Chorus& c = g_chorus;
    if (bytes > sizeof(c.memory)) return false;
    __builtin_memset(c.memory, 0, bytes);
    c.bytes = bytes;
    c.read = 0;
    c.frame = songabi::bytes_of(static_cast<songabi::Form>(request[6])) * request[7];
    ++c.opened;
    *out = { c.memory, bytes, 1 };
    return true;
}

i64 chorus_hear(u64, u8* reply, u32) {
    Chorus& c = g_chorus;
    const u64 written = *reinterpret_cast<u64*>(c.memory + songabi::WRITTEN), frames = (c.bytes - songabi::DATA) / c.frame;
    const u64 until = c.still ? c.read : c.slow ? c.read + below(written - c.read + 1) : written;
    for (; c.read < until; ++c.read)
        for (u32 i = 0; i < c.frame; ++i) c.heard[c.length++ % sizeof(c.heard)] = c.memory[songabi::DATA + c.read % frames * c.frame + i];
    *reinterpret_cast<u64*>(c.memory + songabi::READ) = c.read;
    if (c.read != written || !*reinterpret_cast<u32*>(c.memory + songabi::OVER)) return 0;
    reply[0] = songabi::DONE;
    return 1;
}

void chorus_say(u64, const u8*, u32) {}
void chorus_close(const voice::Line&) { ++g_chorus.closed; }

constexpr voice::Door CHORUS{ &chorus_open, &chorus_hear, &chorus_say, &chorus_close };

void pane_checks() {
    using namespace lx;
    constexpr u64 NAME = STRUCT_AT + 600, HEAD = STRUCT_AT, VECTOR = STRUCT_AT + 64, EXTRA = STRUCT_AT + 128, FDS = STRUCT_AT + 200;
    const auto open_named = [&](const char* name, u64 flags) {
        __builtin_memcpy(mine(NAME), name, text_length(name) + 1);
        return host_call(SYS_open, g_mine + NAME, flags, 0);
    };
    const u32 objects = g_objects;
    bool good = open_named("/dev/pane", O_RDWR) == ENOENT && open_named("/dev/sheet", O_RDWR) == ENOENT;
    expect(good, "without a desktop there is neither a pane device nor a sheet");
    u64 ends[2] = {};
    good = os::channel_create(ends) == 0;
    fs::g_panes = ends[0];
    const i64 line = open_named("/dev/pane", O_RDWR | O_CLOEXEC), sheet = open_named("/dev/sheet", O_RDWR | O_CLOEXEC);
    good = good && line >= 0 && sheet >= 0 && host_call(SYS_ioctl, line, panes::NEW_LINE, g_mine + FDS) == 0;
    i32 pair[2] = { -1, -1 };
    __builtin_memcpy(pair, mine(FDS), 8);
    expect(good && pair[0] >= 0 && pair[1] >= 0 && pair[0] != pair[1], "a program reaches the desktop's line and makes lines of its own");

    good = host_call(SYS_mmap, 0, 4096, 3, MAP_SHARED, sheet) == EINVAL && host_call(SYS_ftruncate, sheet, 0) == EINVAL && host_call(SYS_ftruncate, sheet, panes::MOST_SHEET + 1) == EINVAL;
    good = good && host_call(SYS_ftruncate, sheet, 10000) == 0 && host_call(SYS_ftruncate, sheet, 10000) == 0 && host_call(SYS_ftruncate, sheet, 20000) == EINVAL;
    const i64 at = host_call(SYS_mmap, 0, 10000, 3, MAP_SHARED, sheet);
    good = good && at > 0 && host_call(SYS_mmap, 0, 12289, 3, MAP_SHARED, sheet) == EINVAL && host_call(SYS_mmap, 0, 4096, 3, MAP_PRIVATE, sheet) == EINVAL && host_call(SYS_mmap, 0, 4096, 5, MAP_SHARED, sheet) == EINVAL && host_call(SYS_mmap, 0, 4096, 3, MAP_SHARED, sheet, 12288) == EINVAL;
    good = good && host_call(SYS_read, sheet, g_mine + DATA_AT, 4) == EINVAL && host_call(SYS_write, sheet, g_mine + DATA_AT, 4) == EINVAL && host_call(SYS_ioctl, sheet, panes::NEW_LINE, g_mine + FDS) == ENOTTY;
    if (at > 0) __builtin_memcpy(reinterpret_cast<void*>(at + 8192), "picture", 8);
    expect(good, "a sheet has one size, is mapped shared and whole, and is no ordinary file");

    const auto message = [&](i64 fd, u64 number, u32 flags, u64 bytes, i64 with, u64 extra = panes::ENCLOSED, u32 kind = 1) {
        const Vector v[2] = { { g_mine + DATA_AT, least(bytes, 3) }, { g_mine + DATA_AT + 3, bytes - least(bytes, 3) } };
        const Message m{ 0, 0, 0, g_mine + VECTOR, 2, g_mine + EXTRA, extra, 0, 0 };
        const panes::Enclosed c{ panes::ENCLOSED, 1, kind, static_cast<i32>(with), 0 };
        __builtin_memcpy(mine(HEAD), &m, sizeof(m));
        __builtin_memcpy(mine(VECTOR), v, sizeof(v));
        if (number == SYS_sendmsg) __builtin_memcpy(mine(EXTRA), &c, sizeof(c));
        return host_call(number, fd, g_mine + HEAD, flags);
    };
    const auto poll = [&](i64 fd, i16 want) {
        const Poll p{ static_cast<i32>(fd), want, 0 };
        __builtin_memcpy(mine(HEAD), &p, sizeof(p));
        const i64 n = host_call(SYS_poll, g_mine + HEAD, 1, 0);
        Poll got;
        __builtin_memcpy(&got, mine(HEAD), sizeof(got));
        return n < 0 ? n : static_cast<i64>(got.returned);
    };
    __builtin_memcpy(mine(DATA_AT), "a word for cornea", 17);
    good = poll(pair[1], 5) == 4 && message(pair[0], SYS_sendmsg, 0x4000, 17, sheet) == 17 && poll(pair[1], 5) == 5;
    __builtin_memset(mine(DATA_AT), 0, 32);
    good = good && message(pair[1], SYS_recvmsg, 0x40000040, 256, 0) == 17 && memcmp(mine(DATA_AT), "a word for cornea", 17) == 0;
    Message got;
    panes::Enclosed with;
    __builtin_memcpy(&got, mine(HEAD), sizeof(got));
    __builtin_memcpy(&with, mine(EXTRA), sizeof(with));
    good = good && got.extra_bytes == panes::ENCLOSED && got.flags == 0 && with.fd > 2 && with.kind == 1;
    const i64 seen = good ? host_call(SYS_mmap, 0, 12288, 1, MAP_SHARED, with.fd) : 0;
    good = good && seen > 0 && memcmp(reinterpret_cast<void*>(seen + 8192), "picture", 8) == 0 && host_call(SYS_mmap, 0, 4096, 3, MAP_SHARED, with.fd) == EACCES && host_call(SYS_fstat, with.fd, g_mine + HEAD) == 0 && *reinterpret_cast<u64*>(mine(HEAD + 48)) == 12288;
    expect(good, "a word arrives whole with the sheet it carries, which the receiver may only read");

    good = message(pair[1], SYS_recvmsg, 0x40, 256, 0) == EAGAIN && message(pair[0], SYS_sendmsg, 0, 257, 0, 0) == EMSGSIZE && message(pair[0], SYS_sendmsg, 0, 0, 0, 0) == EINVAL;
    good = good && message(pair[0], SYS_sendmsg, 0, 5, 99) == EBADF && message(pair[0], SYS_sendmsg, 0, 5, 1) == EINVAL && message(pair[0], SYS_sendmsg, 0, 5, sheet, 12) == EINVAL && message(pair[0], SYS_sendmsg, 0, 5, sheet, 20, 2) == EINVAL;
    good = good && message(sheet, SYS_sendmsg, 0, 5, 0, 0) == ENOTSOCK && host_call(SYS_read, pair[0], g_mine + DATA_AT, 4) == EINVAL && host_call(SYS_connect, pair[0], g_mine, 16) == ENOTSOCK;
    u32 sent = 0;
    while (sent < 100 && message(pair[0], SYS_sendmsg, 0x40, 200, sheet) == 200) ++sent;
    good = good && sent == WIRE_DEPTH && message(pair[0], SYS_sendmsg, 0x40, 200, sheet) == EAGAIN && poll(pair[0], 5) == 0;
    good = good && message(pair[1], SYS_recvmsg, 0x40, 50, 0) == 50;
    __builtin_memcpy(&got, mine(HEAD), sizeof(got));
    __builtin_memcpy(&with, mine(EXTRA), sizeof(with));
    good = good && (got.flags & 0x20) && host_call(SYS_close, with.fd) == 0 && message(pair[1], SYS_recvmsg, 0x40, 256, 0, 0) == 200;
    __builtin_memcpy(&got, mine(HEAD), sizeof(got));
    good = good && got.flags == 8 && poll(pair[0], 5) == 4;
    expect(good, "what does not fit is refused or said to be cut, and a full line asks to be waited for");
    const u32 before = g_objects;
    good = host_call(SYS_close, pair[0]) == 0 && (poll(pair[1], 1) & 0x11) == 0x11;
    for (u32 i = 2; i < sent; ++i) {
        good = good && message(pair[1], SYS_recvmsg, 0, 256, 0) == 200;
        __builtin_memcpy(&with, mine(EXTRA), sizeof(with));
        good = good && host_call(SYS_close, with.fd) == 0;
    }
    good = good && message(pair[1], SYS_recvmsg, 0, 256, 0) == 0 && message(pair[1], SYS_sendmsg, 0, 5, 0, 0) == EPIPE && host_call(SYS_close, pair[1]) == 0 && g_objects == before;
    __builtin_memcpy(&with, mine(EXTRA), sizeof(with));
    expect(good, "after the other end is gone its last words are still heard, then comes the end");
    good = message(line, SYS_sendmsg, 0, 5, sheet) == 5 && g_wires[ends[1] & (WIRES - 1)].count == 1;
    u8 word[256];
    u64 given = 0;
    good = good && os::channel_recv(ends[1], word, sizeof(word), &given, 1, false) == (1ll << 32 | 5) && os::handle_close(given) == 0;
    expect(good, "the desktop hears what is said on its line");
    g_refuse_maps = 1;
    const i64 more = open_named("/dev/sheet", O_RDWR);
    good = more >= 0 && host_call(SYS_ftruncate, more, 4096) == ENOMEM && host_call(SYS_ftruncate, more, 4096) == 0;
    g_refuse_maps = 1;
    good = good && host_call(SYS_mmap, 0, 4096, 3, MAP_SHARED, more) == ENOMEM;
    const i64 again = host_call(SYS_mmap, 0, 4096, 3, MAP_SHARED, more);
    good = good && again > 0 && host_call(SYS_munmap, again, 4096) == 0 && host_call(SYS_close, more) == 0;
    good = good && host_call(SYS_munmap, at, 10000) == 0 && host_call(SYS_munmap, seen, 12288) == 0 && host_call(SYS_close, sheet) == 0 && host_call(SYS_close, line) == 0;
    for (u32 fd = 3; fd < MAX_FDS; ++fd)
        if (self().process->fd[fd].open && fs::g_files[self().process->fd[fd].file].kind == Kind::Sheet) (void)host_call(SYS_close, fd);
    os::handle_close(ends[0]);
    os::handle_close(ends[1]);
    fs::g_panes = 0;
    expect(good && g_objects == objects, "without memory a sheet is refused and can be tried again, and nothing stays behind");
}

void sound_checks() {
    using namespace lx;
    Chorus& c = g_chorus;
    const u64 path = g_mine + STRUCT_AT + 512, value = g_mine + STRUCT_AT, data = g_mine + DATA_AT;
    __builtin_memcpy(mine(STRUCT_AT + 512), "/dev/dsp", 9);
    const auto open = [&](u64 flags) { return host_call(SYS_open, path, flags, 0); };
    expect(open(O_WRONLY) == ENODEV, "without a chorus there is no sound device");
    voice::g_line = 7;
    snd::g_door = &CHORUS;
    i64 fd[snd::MAX_OPEN + 1];
    for (i64& f : fd) f = open(O_RDWR);
    const i64 only_path = open(O_PATH);
    bool good = fd[snd::MAX_OPEN] == EBUSY && fd[0] >= 0 && only_path >= 0 && open(0) == ENODEV && host_call(SYS_write, only_path, data, 4) == EBADF && host_call(SYS_ioctl, only_path, snd::RESET, 0) == EBADF && host_call(SYS_close, only_path) == 0;
    for (u32 i = 0; i < snd::MAX_OPEN; ++i) good = good && host_call(SYS_close, fd[i]) == 0;
    expect(good && c.opened == 0, "eight can open it at a time, and nothing is asked of the chorus before there is sound");
    constexpr u32 CALLS[] = { snd::RESET, snd::SYNC, snd::POST, snd::SPEED, snd::STEREO, snd::BLOCK_SIZE, snd::FORMAT, snd::CHANNELS, snd::FRAGMENT, snd::FORMATS, snd::SPACE, snd::CAPABILITIES, snd::PLAYED, snd::DELAY, snd::READ_SPEED, snd::READ_BITS, snd::READ_CHANNELS, 0x5099 };
    good = true;
    bool same = true;
    c.slow = true;
    static u8 sent[1 << 20];
    for (u32 round = 0; round < 300; ++round) {
        const i64 f = open(O_WRONLY | O_NONBLOCK);
        c.length = 0;
        u64 length = 0;
        bool dropped = false;
        for (u32 step = 0; step < 40; ++step) {
            if (below(3)) {
                const u64 bytes = 1 + below(3000);
                for (u64 i = 0; i < bytes; ++i) mine(DATA_AT)[i] = static_cast<u8>(rnd());
                const i64 n = host_call(SYS_write, f, data, bytes);
                good = good && (n == EAGAIN || (n > 0 && static_cast<u64>(n) <= bytes));
                for (i64 i = 0; i < n; ++i) sent[length++] = mine(DATA_AT)[i];
                continue;
            }
            const u32 call = CALLS[below(sizeof(CALLS) / sizeof(CALLS[0]))];
            const u32 given = below(2) ? static_cast<u32>(below(10)) : static_cast<u32>(rnd());
            *reinterpret_cast<u32*>(mine(STRUCT_AT)) = given;
            if (call == snd::RESET || call == snd::SYNC || call == snd::SPEED || call == snd::STEREO || call == snd::FORMAT || call == snd::CHANNELS) dropped = true;
            const i64 r = host_call(SYS_ioctl, f, call, below(9) ? value : 16);
            good = good && (r == 0 || r == EINVAL || r == EFAULT);
            const snd::Dsp& d = snd::g_dsp[0];
            good = good && d.shape.good() && d.have < d.shape.frame() && (call != snd::SPACE || r || *reinterpret_cast<i32*>(mine(STRUCT_AT + 12)) >= 0);
        }
        good = good && host_call(SYS_close, f) == 0 && !snd::g_dsp[0].used && c.opened == c.closed;
        if (!dropped) same = same && c.length <= length && length - c.length < 1 && !__builtin_memcmp(sent, c.heard, c.length);
    }
    expect(good, "any order of writes and wishes leaves the device whole, and closing gives everything back");
    c.slow = false;
    const i64 f = open(O_WRONLY);
    c.length = 0;
    for (u32 i = 0; i < 200000; ++i) sent[i] = static_cast<u8>(rnd());
    u64 at = 0;
    while (at < 200000) {
        const u64 bytes = least(1 + below(5000), 200000 - at);
        __builtin_memcpy(mine(DATA_AT), sent + at, bytes);
        if (host_call(SYS_write, f, data, bytes) != static_cast<i64>(bytes)) break;
        at += bytes;
    }
    host_call(SYS_close, f);
    expect(same && at == 200000 && c.length == at && !__builtin_memcmp(sent, c.heard, at), "a writer that waits loses nothing, whatever the sizes of its pieces");
    const auto wish = [&](i64 on, u32 what, u32 given) {
        *reinterpret_cast<u32*>(mine(STRUCT_AT)) = given;
        const i64 r = host_call(SYS_ioctl, on, what, value);
        return r ? r : static_cast<i64>(*reinterpret_cast<u32*>(mine(STRUCT_AT)));
    };
    const auto space = [&](i64 on) {
        host_call(SYS_ioctl, on, snd::SPACE, value);
        return *reinterpret_cast<snd::Space*>(mine(STRUCT_AT));
    };
    const auto played = [&](i64 on) {
        host_call(SYS_ioctl, on, snd::PLAYED, value);
        return *reinterpret_cast<snd::Count*>(mine(STRUCT_AT));
    };
    const i64 g = open(O_WRONLY | O_NONBLOCK);
    c.still = true;
    c.length = 0;
    good = wish(g, snd::STEREO, 0) == 0 && wish(g, snd::READ_CHANNELS, 0) == 1 && wish(g, snd::STEREO, 1) == 1 && wish(g, snd::READ_CHANNELS, 0) == 2 && wish(g, snd::SPEED, 1) == songabi::LEAST_RATE && wish(g, snd::SPEED, 48000) == 48000 && wish(g, snd::FORMAT, snd::AFMT_S16_LE) == snd::AFMT_S16_LE;
    good = good && wish(g, snd::FRAGMENT, 4u << 16 | 10) == (4u << 16 | 10) && wish(g, snd::BLOCK_SIZE, 0) == 1024;
    snd::Space room = space(g);
    expect(good && room.size == 1024 && room.total == 4 && room.fragments == 4 && room.bytes == 4096, "a program chooses how much may wait");
    __builtin_memcpy(mine(DATA_AT), sent, 4100);
    good = host_call(SYS_write, g, data, 4093) == 4093 && wish(g, snd::DELAY, 0) == 4093 && wish(g, snd::FRAGMENT, 4u << 16 | 11) == EINVAL;
    room = space(g);
    good = good && room.bytes == 3 && room.fragments == 0 && host_call(SYS_write, g, data + 4093, 3) == 3 && wish(g, snd::DELAY, 0) == 4096;
    i64 crumbs = 0;
    for (u32 i = 0; i < 4; ++i) crumbs += host_call(SYS_write, g, data + 4096 + i, 1) == 1;
    good = good && crumbs == 3 && host_call(SYS_write, g, data + 4099, 1) == EAGAIN && wish(g, snd::DELAY, 0) == 4099 && space(g).bytes == 0;
    expect(good && played(g).bytes == 0, "a full device takes no more than it can keep, to the byte");
    c.still = false;
    snd::Count count = played(g);
    good = count.bytes == 4096 && count.blocks == 4 && count.place == 0 && played(g).blocks == 0;
    good = good && host_call(SYS_write, g, data + 4099, 1) == 1 && wish(g, snd::DELAY, 0) == 0 && host_call(SYS_ioctl, g, snd::RESET, 0) == 0 && played(g).bytes == 4100;
    expect(good && c.length == 4100 && !__builtin_memcmp(sent, c.heard, 4100), "frames written a byte at a time arrive whole, and the count of what was played goes on after a reset");
    c.length = 0;
    good = host_call(SYS_write, g, data, 400) == 400;
    snd::finish(false);
    good = good && c.length == 400;
    c.still = true;
    good = good && host_call(SYS_write, g, data, 400) == 400;
    snd::finish(true);
    c.still = false;
    expect(good && c.length == 400 && host_call(SYS_close, g) == 0, "a program that ends is heard to its end; one that is killed is not");
    voice::g_line = 0;
    snd::g_door = nullptr;
}

void timer_checks() {
    lx::Thread& me = self();
    lx::Process& p = lx::task::g_process;
    struct Request {
        u64 value;
        i32 signal, notify, tid, pad[11];
    };
    struct Span {
        i64 every, every_ns, first, first_ns;
    };
    auto put = [&](u64 at, auto v) { __builtin_memcpy(mine(at), &v, sizeof(v)); };
    auto got = [&](u64 at) { Span s; __builtin_memcpy(&s, mine(at), sizeof(s)); return s; };
    constexpr i64 MSEC = 1000000;
    const u64 next_at = g_mine + STRUCT_AT, old_at = g_mine + STRUCT_AT + 64, id_at = g_mine + STRUCT_AT + 128, info_at = g_mine + DATA_AT;
    auto make = [&](Request r) {
        put(STRUCT_AT, r);
        i64 e = host_call(lx::SYS_timer_create, 1, next_at, id_at);
        return e ? e : static_cast<i64>(*reinterpret_cast<i32*>(mine(STRUCT_AT + 128)));
    };
    auto set = [&](i64 id, Span s, u64 how = 0) {
        put(STRUCT_AT, s);
        return host_call(lx::SYS_timer_settime, id, how, next_at, old_at);
    };
    auto wait = [&](u32 signal, i64 seconds) {
        u64 mask = lx::task::bit(signal);
        put(STRUCT_AT + 192, mask);
        put(STRUCT_AT + 200, lx::Timespec{ seconds, 0 });
        return host_call(lx::SYS_rt_sigtimedwait, g_mine + STRUCT_AT + 192, info_at, g_mine + STRUCT_AT + 200, 8);
    };
    const u64 mask = me.mask;
    me.mask = lx::task::bit(lx::SIGALRM) | lx::task::bit(32) | lx::task::bit(lx::SIGUSR1);
    i64 id = make(Request{ 0x1122334455667788, 32, 4, static_cast<i32>(me.tid), {} });
    u64 from = host_ns();
    bool good = id >= 0 && set(id, Span{ 0, 0, 0, 30 * MSEC }) == 0 && wait(32, 2) == 32;
    u64 took = (host_ns() - from) / MSEC;
    const lx::SigInfo& info = *reinterpret_cast<lx::SigInfo*>(mine(DATA_AT));
    good = good && took >= 30 && took < 500 && info.code == lx::SI_TIMER && info.timer.id == id && info.timer.value == 0x1122334455667788 && info.timer.missed == 0;
    expect(good, "a timer rings once, on time, with its value");
    from = host_ns();
    good = set(id, Span{ 0, 20 * MSEC, 0, 10 * MSEC }) == 0;
    for (u32 i = 0; i < 5; ++i) good = good && wait(32, 2) == 32;
    took = (host_ns() - from) / MSEC;
    good = good && took >= 90 && took < 600;
    usleep(70000);
    good = good && wait(32, 2) == 32 && info.timer.missed >= 2 && host_call(lx::SYS_timer_getoverrun, id) == info.timer.missed;
    good = good && host_call(lx::SYS_timer_gettime, id, next_at) == 0 && got(STRUCT_AT).every_ns == 20 * MSEC && got(STRUCT_AT).first_ns > 0 && got(STRUCT_AT).first_ns <= 20 * MSEC;
    expect(good, "a repeating timer keeps its pace and counts the rings nobody waited for");
    good = set(id, Span{}) == 0 && got(STRUCT_AT + 64).every_ns == 20 * MSEC && host_call(lx::SYS_timer_delete, id) == 0 && host_call(lx::SYS_timer_delete, id) == lx::EINVAL && set(id, Span{}) == lx::EINVAL;
    me.pending = 0;
    good = good && make(Request{ 0, 99, 0, 0, {} }) == lx::EINVAL && make(Request{ 0, 32, 4, 999999, {} }) == lx::EINVAL && make(Request{ 0, 32, 7, 0, {} }) == lx::EINVAL;
    id = make(Request{ 0, 0, 1, 0, {} });
    good = good && id >= 0 && set(id, Span{ 0, -1, 0, 5 }) == lx::EINVAL && set(id, Span{ 0, 0, 0, 1000000000 }) == lx::EINVAL && set(id, Span{ 0, 0, 5, 0 }) == 0;
    good = good && set(id, Span{ 0, 0, 0, 0 }) == 0 && got(STRUCT_AT + 64).first == 4 && host_call(lx::SYS_timer_delete, id) == 0;
    expect(good, "bad timers are refused, and one that tells nobody still counts down");
    from = host_ns();
    good = host_call(lx::SYS_alarm, 100) == 0 && host_call(lx::SYS_alarm, 1) == 100 && wait(lx::SIGALRM, 3) == lx::SIGALRM && info.code == lx::SI_KERNEL;
    took = (host_ns() - from) / MSEC;
    good = good && took >= 1000 && took < 1600 && host_call(lx::SYS_alarm, 0) == 0;
    struct Old {
        i64 every, every_us, first, first_us;
    };
    put(STRUCT_AT, Old{ 0, 0, 0, 40000 });
    good = good && host_call(lx::SYS_setitimer, 0, next_at, old_at) == 0;
    p.action[lx::SIGALRM] = lx::Action{ 0x5000, lx::SA_RESTORER, 0x6000, 0 };
    me.mask = 0;
    put(STRUCT_AT + 200, lx::Timespec{ 3, 0 });
    from = host_ns();
    good = good && host_call(lx::SYS_nanosleep, g_mine + STRUCT_AT + 200, 0) == lx::EINTR && (host_ns() - from) / MSEC < 500 && (me.pending & lx::task::bit(lx::SIGALRM));
    me.pending = 0;
    expect(good, "an alarm ends a sleep");
    const u64 word = g_mine + STRUCT_AT + 256;
    put(STRUCT_AT + 256, 0u);
    put(STRUCT_AT, Old{ 0, 0, 0, 40000 });
    good = host_call(lx::SYS_setitimer, 0, next_at, 0) == 0;
    from = host_ns();
    good = good && lx::task::futex_wait(me, word, 0, ~0u, host_ns() + 3000 * MSEC) == lx::RESTART && (host_ns() - from) / MSEC < 500;
    me.pending = 0;
    expect(good, "an alarm reaches a thread that waits on a lock");
    static lx::Thread* sleeper;
    sleeper = &me;
    os::g_before_sleep = [] {
        os::g_before_sleep = nullptr;
        lx::task::raise_on(*sleeper, lx::SIGALRM, lx::SignalNote{});
    };
    from = host_ns();
    good = lx::task::futex_wait(me, word, 0, ~0u, host_ns() + 1000 * MSEC) == lx::RESTART && (host_ns() - from) / MSEC < 500;
    me.pending = 0;
    expect(good, "a signal raised just as a thread falls asleep is not missed");
    p.action[lx::SIGALRM] = lx::Action{};
    me.mask = mask;
}

void description_checks() {
    auto open = [&](const char* name, u64 flags) {
        text_both(NAME_AT, name);
        return host_call(lx::SYS_openat, lx::AT_FDCWD, g_mine + NAME_AT, flags);
    };
    lx::Stat st{};
    text_both(NAME_AT, "/usr/share/terminfo");
    bool good = host_call(lx::SYS_stat, g_mine + NAME_AT, g_mine + STRUCT_AT) == 0;
    __builtin_memcpy(&st, mine(STRUCT_AT), sizeof(st));
    good = good && (st.mode & 0170000) == 0040000 && open("/usr/share/terminfo", 0) == lx::EACCES;
    good = good && open("/usr/share/terminfo/x/other", 0) == lx::ENOENT && open("/usr/share/terminfo/x/xterm-256color", lx::O_RDWR) == lx::EACCES;
    i64 fd = open("/usr/share/terminfo/x/xterm-256color", 0);
    good = good && fd >= 0 && host_call(lx::SYS_fstat, fd, g_mine + STRUCT_AT) == 0;
    __builtin_memcpy(&st, mine(STRUCT_AT), sizeof(st));
    good = good && (st.mode & 0170777) == 0100444 && st.size == lx::terminfo::SIZE;
    const i64 half = lx::terminfo::SIZE / 2, rest = lx::terminfo::SIZE - half;
    good = good && host_call(lx::SYS_read, fd, g_mine + DATA_AT, half) == half && host_call(lx::SYS_read, fd, g_mine + DATA_AT + half, 4000) == rest && host_call(lx::SYS_read, fd, g_mine + DATA_AT, 10) == 0;
    good = good && memcmp(mine(DATA_AT), lx::terminfo::IMAGE.bytes, lx::terminfo::SIZE) == 0;
    good = good && host_call(lx::SYS_lseek, fd, static_cast<u64>(-4), 2) == lx::terminfo::SIZE - 4 && host_call(lx::SYS_unlink, g_mine + NAME_AT) == lx::EACCES;
    good = good && host_call(lx::SYS_close, fd) == 0;
    expect(good, "programs find a description of the terminal and cannot change it");
    bool ordered = true;
    for (u32 i = 1; i < sizeof(lx::terminfo::CAPABILITIES) / sizeof(lx::terminfo::CAPABILITIES[0]); ++i) ordered = ordered && lx::terminfo::CAPABILITIES[i - 1].at < lx::terminfo::CAPABILITIES[i].at;
    expect(ordered, "the terminal's capabilities are in order");
    if (const char* to = getenv("TERMINFO_OUT")) {
        i64 out = linux_call(lx::SYS_open, reinterpret_cast<u64>(to), lx::O_CREAT | lx::O_WRONLY | lx::O_TRUNC, 0644);
        linux_call(lx::SYS_write, out, reinterpret_cast<u64>(lx::terminfo::IMAGE.bytes), lx::terminfo::SIZE);
        linux_call(lx::SYS_close, out);
    }
}

void terminal_checks() {
    Terminals t;
    if (!t.open()) return expect(false, "a terminal can be opened");
    lx::Thread& me = self();
    lx::Process& p = lx::task::g_process;
    const i64 fd = t.fd;
    auto set = [&](u32 local, u8 least, u8 tenths) {
        lx::tty::Termios n = lx::tty::USUAL;
        n.local = local;
        n.key[lx::tty::VMIN] = least;
        n.key[lx::tty::VTIME] = tenths;
        __builtin_memcpy(mine(STRUCT_AT), &n, sizeof(n));
        host_call(lx::SYS_ioctl, fd, 0x5404, g_mine + STRUCT_AT);
    };
    auto read = [&](u64 room) { return host_call(lx::SYS_read, fd, g_mine + DATA_AT, room); };
    host_call(lx::SYS_fcntl, fd, 4, lx::O_RDWR);
    set(0, 0, 0);
    bool good = read(10) == 0;
    set(0, 0, 2);
    u64 from = host_ns();
    good = good && read(10) == 0;
    u64 took = (host_ns() - from) / 1000000;
    good = good && took >= 195 && took < 600;
    set(0, 5, 1);
    t.type("abc", 3);
    from = host_ns();
    good = good && read(10) == 3;
    took = (host_ns() - from) / 1000000;
    expect(good && took >= 95 && took < 500, "a read waits for the first key, or between keys, as long as the program asked");
    set(0, 3, 0);
    static Terminals* typist;
    typist = &t;
    auto later = [](void*) -> void* {
        for (u32 i = 0; i < 3; ++i) {
            usleep(20000);
            os::file_write(typist->keys, 0, "xyz" + i, 1);
        }
        return nullptr;
    };
    pthread_t id;
    pthread_create(&id, nullptr, later, nullptr);
    good = read(10) == 3 && memcmp(mine(DATA_AT), "xyz", 3) == 0;
    pthread_join(id, nullptr);
    expect(good, "a read sleeps until enough keys have come");
    lx::tty::g_own.settings = lx::tty::USUAL;
    p.action[lx::SIGINT] = lx::Action{ 0x5000, lx::SA_RESTORER, 0x6000, 0 };
    auto interrupt = [](void*) -> void* {
        usleep(20000);
        os::file_write(typist->keys, 0, "ab\x03", 3);
        return nullptr;
    };
    pthread_create(&id, nullptr, interrupt, nullptr);
    i64 stopped = read(10);
    pthread_join(id, nullptr);
    good = stopped == lx::RESTART && (me.pending & lx::task::bit(lx::SIGINT)) && !lx::tty::g_line.readable();
    me.pending = 0;
    pthread_create(&id, nullptr, interrupt, nullptr);
    lx::Timespec nap{ 5, 0 };
    __builtin_memcpy(mine(STRUCT_AT), &nap, sizeof(nap));
    from = host_ns();
    i64 slept = host_call(lx::SYS_nanosleep, g_mine + STRUCT_AT, 0);
    pthread_join(id, nullptr);
    good = good && slept == lx::EINTR && host_ns() - from < 2000000000ull && (me.pending & lx::task::bit(lx::SIGINT));
    me.pending = 0;
    p.action[lx::SIGINT] = lx::Action{};
    expect(good, "Ctrl+C interrupts a program that reads and one that sleeps");
    const lx::Action caught{ 0x5000, lx::SA_RESTORER, 0x6000, 0 };
    p.action[lx::SIGINT] = p.action[lx::SIGQUIT] = caught;
    const u64 interrupted = lx::task::bit(lx::SIGINT);
    u64 again = lx::NEVER;
    lx::tty::g_own.group = p.group + 1;
    t.type("next\x03", 5);
    lx::tty::look(me);
    good = lx::tty::watched(nullptr, 0, &again) == 0 && again == lx::NEVER && !me.pending && lx::events::waiting_in(lx::fs::g_files[p.fd[fd].file]) == 0 && read(20) == lx::EIO;
    expect(good, "a program in the background leaves the keyboard alone and may not read it");
    lx::tty::g_own.group = p.group;
    lx::tty::look(me);
    good = me.pending == interrupted && !lx::tty::g_line.waiting() && lx::tty::g_own.press[0].group == p.group && lx::tty::g_own.press[0].after == lx::tty::g_own.taken;
    me.pending = 0;
    lx::tty::look(me);
    good = good && !me.pending;
    t.type("rest\r", 5);
    good = good && read(20) == 5 && memcmp(mine(DATA_AT), "rest\n", 5) == 0 && !me.pending;
    expect(good, "an interrupt seen early is raised once, and what was typed before it is dropped");
    lx::tty::g_own.press[0] = lx::tty::Press{ lx::tty::g_own.taken + 1, p.group, 0 };
    ++lx::tty::g_own.taken;
    lx::tty::look(me);
    good = me.pending == interrupted;
    me.pending = 0;
    lx::tty::look(me);
    good = good && !me.pending;
    lx::tty::g_own.press[1] = lx::tty::Press{ lx::tty::g_own.taken + 1, p.group + 1, 0 };
    ++lx::tty::g_own.taken;
    lx::tty::look(me);
    good = good && !me.pending;
    lx::tty::g_own.press[1] = lx::tty::Press{ lx::tty::g_own.taken + 1, 0, 0 };
    ++lx::tty::g_own.taken;
    lx::tty::look(me);
    good = good && me.pending == lx::task::bit(lx::SIGQUIT);
    me.pending = 0;
    expect(good, "an interrupt another process read reaches this one once, if it was meant for its group");
    t.type("keep\r", 5);
    lx::tty::look(me);
    good = !me.pending && lx::tty::waiting() == 0 && read(20) == 5;
    expect(good, "looking for an interrupt takes no keys");
    const u64 usual_mask = me.mask;
    auto change = [&](u64 how, u64 set) {
        __builtin_memcpy(mine(STRUCT_AT), &set, 8);
        return host_call(lx::SYS_rt_sigprocmask, how, g_mine + STRUCT_AT, 0, 8);
    };
    t.type("\x03", 1);
    good = change(0, interrupted) == 0 && me.mask == (usual_mask | interrupted) && !me.pending && !lx::task::g_pending;
    usleep(25000);
    lx::task::attend(me);
    good = good && !me.pending && !lx::task::g_pending && change(1, interrupted) == 0 && me.mask == usual_mask;
    lx::task::attend(me);
    good = good && me.pending == interrupted;
    me.pending = 0;
    lx::task::attend(me);
    good = good && !me.pending;
    expect(good, "an interrupt nobody read before a program blocks it stays typed, and comes the moment it is allowed again, once");
    lx::task::raise_on(me, lx::SIGINT, lx::SignalNote{});
    good = change(0, interrupted) == lx::RESTART_ALWAYS && me.pending == interrupted && me.mask == usual_mask;
    me.pending = 0;
    good = good && change(0, interrupted) == 0 && me.mask == (usual_mask | interrupted) && !me.pending;
    expect(good, "an interrupt that was raised already is delivered before the program blocks it, and the call starts again");
    t.type("\x03", 1);
    usleep(25000);
    lx::task::attend(me);
    good = !me.pending && !lx::task::g_pending;
    good = good && host_call(lx::SYS_rt_sigpending, g_mine + DATA_AT, 8) == 0 && *reinterpret_cast<u64*>(mine(DATA_AT)) == interrupted && lx::task::g_pending == interrupted;
    lx::task::g_pending = 0;
    good = good && change(1, interrupted) == 0 && me.mask == usual_mask;
    expect(good, "a program that blocks interrupts is not handed one in passing, and sees it when it asks");
    constexpr u32 CHILD = 77;
    lx::tty::hold(CHILD, 60000000);
    t.type("\x03", 1);
    lx::tty::look(me);
    good = !me.pending && lx::tty::watched(nullptr, 0, &again) == 0 && again == lx::tty::g_own.held_until;
    lx::tty::settled(CHILD + 1);
    lx::tty::look(me);
    good = good && !me.pending;
    lx::tty::settled(CHILD);
    lx::tty::hold_on(CHILD, 60000000);
    lx::tty::look(me);
    good = good && me.pending == interrupted;
    me.pending = 0;
    lx::tty::hold(CHILD, 30000000);
    t.type("\x03", 1);
    lx::tty::look(me);
    good = good && !me.pending;
    usleep(35000);
    lx::tty::look(me);
    good = good && me.pending == interrupted;
    me.pending = 0;
    expect(good, "keys wait while a child is being started, and no longer than that");
    t.type("\x03", 1);
    const i64 split = host_call(lx::SYS_fork);
    good = split < 0 && split != lx::RESTART_ALWAYS && !me.pending && !lx::task::g_pending;
    lx::tty::look(me);
    good = good && me.pending == interrupted;
    me.pending = 0;
    expect(good, "starting a child leaves an interrupt unread that nobody has read yet");
    lx::tty::hold(p.pid, 60000000);
    t.type("\x03", 1);
    lx::task::attend(me);
    good = !me.pending;
    __builtin_memcpy(mine(STRUCT_AT), &caught, sizeof(caught));
    good = good && host_call(lx::SYS_rt_sigaction, lx::SIGQUIT, g_mine + STRUCT_AT, 0, 8) == 0 && lx::tty::held_until() != 0;
    good = good && host_call(lx::SYS_rt_sigaction, lx::SIGINT, 0, g_mine + DATA_AT, 8) == 0 && lx::tty::held_until() != 0;
    good = good && host_call(lx::SYS_rt_sigaction, lx::SIGINT, g_mine + STRUCT_AT, 0, 8) == 0 && lx::tty::held_until() == 0;
    lx::task::attend(me);
    good = good && me.pending == interrupted;
    me.pending = 0;
    expect(good, "a new child gets its interrupt as soon as it has said what to do with one");
    lx::tty::hold(p.pid, 60000000);
    t.type("\x03", 1);
    good = host_call(lx::SYS_exit_group, 0) == lx::RESTART_ALWAYS && me.pending == interrupted && lx::tty::held_until() == 0;
    me.pending = 0;
    t.type("\x03", 1);
    good = good && host_call(lx::SYS_exit, 0) == lx::RESTART_ALWAYS && me.pending == interrupted;
    me.pending = 0;
    me.mask |= interrupted;
    t.type("\x03", 1);
    good = good && !lx::task::struck_at_the_end(me) && !me.pending;
    me.mask = usual_mask;
    lx::tty::look(me);
    good = good && me.pending == interrupted;
    me.pending = 0;
    good = good && !lx::task::struck_at_the_end(me);
    expect(good, "an interrupt typed before a program ends still reaches it, unless it is blocked");
    lx::task::attend(me);
    lx::calls::notice_strike(lx::task::Ended{ 5, 0, 0 });
    good = !lx::task::g_key_is_near;
    lx::calls::notice_strike(lx::task::Ended{ 5, lx::SIGKILL, 0 });
    good = good && !lx::task::g_key_is_near;
    lx::calls::notice_strike(lx::task::Ended{ 5, lx::SIGINT, 0 });
    t.type("\x03", 1);
    lx::task::attend(me);
    good = good && me.pending == interrupted && !lx::task::g_key_is_near;
    me.pending = 0;
    me.mask |= interrupted;
    lx::task::g_key_is_near = true;
    lx::task::attend(me);
    good = good && lx::task::g_key_is_near;
    me.mask = usual_mask;
    t.type("\x03", 1);
    lx::task::attend(me);
    good = good && me.pending == interrupted && !lx::task::g_key_is_near;
    me.pending = 0;
    expect(good, "a child that an interrupt ended makes its parent look for the same one at once");
    lx::tty::g_own.group = p.group + 1;
    lx::tty::hold(CHILD, 60000000);
    good = lx::tty::held_until() == 0;
    lx::tty::g_own.group = p.group;
    lx::tty::hold(p.pid, 60000000);
    t.type("mine\r", 5);
    good = good && read(20) == 5 && lx::tty::held_until() == 0;
    auto settling = [](void*) -> void* {
        usleep(15000);
        __atomic_store_n(&lx::tty::g_own.group, lx::task::g_process.group + 1, __ATOMIC_RELEASE);
        return nullptr;
    };
    lx::tty::g_struck_at = 0;
    lx::tty::hold(CHILD, 60000000);
    from = host_ns();
    lx::tty::let_settle(CHILD);
    bool ordered = host_ns() - from < 10000000;
    lx::tty::g_struck_at = os::clock_ns();
    pthread_create(&id, nullptr, settling, nullptr);
    from = host_ns();
    lx::tty::let_settle(CHILD);
    const u64 waited = host_ns() - from;
    pthread_join(id, nullptr);
    lx::tty::g_own.group = p.group;
    lx::tty::settled(CHILD);
    ordered = ordered && waited >= 10000000 && waited < 50000000;
    expect(ordered, "just after an interrupt a new child takes the terminal before its parent goes on");
    expect(good, "a job in the background holds nothing, and a child that reads gets its keys at once");
    p.action[lx::SIGINT] = p.action[lx::SIGQUIT] = lx::Action{};
    i64 epoll = host_call(lx::SYS_epoll_create1, 0);
    lx::EpollEvent e{ 1, 42 };
    __builtin_memcpy(mine(STRUCT_AT), &e, sizeof(e));
    good = host_call(lx::SYS_epoll_ctl, epoll, 1, fd, g_mine + STRUCT_AT) == 0;
    t.type("half", 4);
    good = good && host_call(lx::SYS_epoll_wait, epoll, g_mine + STRUCT_AT, 4, 30) == 0;
    t.type("\r", 1);
    good = good && host_call(lx::SYS_epoll_wait, epoll, g_mine + STRUCT_AT, 4, 1000) == 1 && read(100) == 5;
    good = good && host_call(lx::SYS_epoll_wait, epoll, g_mine + STRUCT_AT, 4, 0) == 0;
    host_call(lx::SYS_close, epoll);
    expect(good, "epoll reports a terminal once a whole line is there");
    os::handle_close(t.keys);
    good = read(10) == 0 && read(10) == 0;
    expect(good, "a terminal whose keyboard is gone is at its end");
    t.close();
    text_both(NAME_AT, "/dev/tty");
    expect(host_call(lx::SYS_openat, lx::AT_FDCWD, g_mine + NAME_AT, lx::O_RDWR) == lx::ENXIO, "a program without a terminal cannot open one");
}

void sharing_checks() {
    lx::Thread& me = self();
    lx::Process& p = lx::task::g_process;
    __builtin_memcpy(mine(DATA_AT), "0123456789", 10);
    text_both(NAME_AT, "together");
    const i64 a = host_call(lx::SYS_open, g_mine + NAME_AT, lx::O_CREAT | lx::O_RDWR | lx::O_TRUNC, 0644), b = host_call(lx::SYS_dup, a);
    bool good = host_call(lx::SYS_write, a, g_mine + DATA_AT, 10) == 10 && host_call(lx::SYS_lseek, a, 4, 0) == 4 && lx::fs::share_offsets();
    lx::File& file = lx::fs::g_files[p.fd[a].file];
    good = good && file.shared && file.shared->at == 4 && file.sheet;
    file.shared->at = 7;
    good = good && host_call(lx::SYS_read, b, g_mine + DATA_AT, 100) == 3 && file.shared->at == 10 && host_call(lx::SYS_lseek, a, 0, 1) == 10;
    file.shared->busy = 1;
    const u64 from = host_ns();
    good = good && host_call(lx::SYS_lseek, a, 2, 0) == 2 && host_ns() - from >= lx::fs::STUCK_NS && !file.shared->busy;
    expect(good, "a shared file has one position, and a holder that died does not keep it");
    host_call(lx::SYS_close, a);
    host_call(lx::SYS_close, b);
    good = true;
    for (u32 round = 0; round < 40 && good; ++round) {
        i64 fd[16];
        for (i64& one : fd) one = host_call(lx::SYS_open, g_mine + NAME_AT, lx::O_RDWR);
        good = lx::fs::share_offsets();
        for (u32 i = 0; i < 16; ++i)
            for (u32 k = 0; k < i; ++k) good = good && fd[i] >= 0 && lx::fs::g_files[p.fd[fd[i]].file].shared != lx::fs::g_files[p.fd[fd[k]].file].shared;
        for (i64 one : fd) host_call(lx::SYS_close, one);
    }
    expect(good && g_objects <= 3, "every shared file has a position of its own, and used-up pages are given back");

    u64 pair[2] = {}, other[2] = {};
    good = os::channel_create(pair) == 0 && os::channel_create(other) == 0;
    lx::task::g_wire = pair[0];
    lx::task::g_child[0] = lx::Child{ 77, 9, 1, other[0], false, true, 0, 0, {} };
    p.action[lx::SIGUSR1] = lx::Action{ 0x5000, lx::SA_RESTORER, 0x6000, 0 };
    const lx::Word hello{ lx::Say::Signal, lx::SIGUSR1, 55, {} }, move{ lx::Say::Group, 123, 0, {} };
    const u32 group = p.group;
    good = good && os::channel_send(pair[1], &hello, sizeof(hello), nullptr, 0) == 0 && os::channel_send(pair[1], &move, 5, nullptr, 0) == 0 && os::channel_send(pair[1], &move, sizeof(move), nullptr, 0) == 0;
    lx::task::family(me);
    good = good && me.pending == lx::task::bit(lx::SIGUSR1) && me.note[lx::SIGUSR1].pid == 55 && p.group == 123;
    p.group = group;
    me.pending = 0;
    (void)os::channel_send(other[1], &move, sizeof(move), nullptr, 0);
    lx::task::family(me);
    good = good && p.group == group;
    expect(good, "signals and groups arrive from the parent, broken messages are passed over, and a child may not move its parent");
    lx::Word got{};
    good = lx::task::kill_children(77, lx::SIGTERM, 5) == 0 && os::channel_recv(other[1], &got, sizeof(got), nullptr, 0, false) == sizeof(got) && got.what == lx::Say::Signal && got.value == lx::SIGTERM && got.pid == 5;
    good = good && lx::task::kill_children(-9, lx::SIGHUP, 5) == 0 && os::channel_recv(other[1], &got, sizeof(got), nullptr, 0, false) == sizeof(got) && got.value == lx::SIGHUP;
    good = good && lx::task::kill_children(78, lx::SIGTERM, 5) == lx::ESRCH && lx::task::kill_children(-10, lx::SIGTERM, 5) == lx::ESRCH;
    good = good && lx::task::tell_parent(lx::SIGUSR1, 5) == 0 && os::channel_recv(pair[1], &got, sizeof(got), nullptr, 0, false) == sizeof(got) && got.value == lx::SIGUSR1;
    expect(good, "signals go to a child, to a group of children and to the parent, and to nobody else");
    const lx::Word spent{ lx::Say::Spent, 0, 0, { 1000, 200 } };
    lx::task::g_child[0].handle = ENDED_CHILD;
    good = os::channel_send(other[1], &spent, sizeof(spent), nullptr, 0) == 0 && os::channel_send(other[1], &hello, sizeof(hello), nullptr, 0) == 0;
    lx::task::Ended ended{};
    good = good && lx::task::wait_child(me, 77, true, true, &ended) == 77 && ended.code == 7 && ended.spent.user == 4000 && ended.spent.kernel == 600 && lx::task::spent_waited().user == 0;
    good = good && me.pending == lx::task::bit(lx::SIGUSR1);
    me.pending = 0;
    good = good && lx::task::wait_child(me, lx::task::ANY_CHILD, true, false, &ended) == 77 && lx::task::spent_waited().user == 4000 && lx::task::spent_waited().kernel == 600 && !lx::task::g_child[0].pid;
    good = good && lx::task::wait_child(me, lx::task::ANY_CHILD, true, false, &ended) == lx::ECHILD;
    expect(good, "a finished child reports its time and its children's once, and its last signals are not lost");
    os::handle_close(pair[1]);
    lx::task::family(me);
    good = !lx::task::g_wire && p.parent == 1;
    p.action[lx::SIGUSR1] = lx::Action{};
    expect(good, "a program whose parent is gone belongs to process 1");
    os::handle_close(other[1]);

    struct { u64 seconds, micros, kernel_seconds, kernel_micros, rest[14]; } usage;
    u64 ticks[4];
    lx::Timespec time{};
    good = host_call(98, 0, g_mine + STRUCT_AT) == 0;
    __builtin_memcpy(&usage, mine(STRUCT_AT), sizeof(usage));
    good = good && usage.seconds == 0 && usage.micros == 5000 && usage.kernel_micros == 6000 && usage.rest[0] == 0;
    good = good && host_call(98, static_cast<u64>(-1ll), g_mine + STRUCT_AT) == 0 && *reinterpret_cast<u64*>(mine(STRUCT_AT + 8)) == 4 && host_call(98, 1, g_mine + STRUCT_AT) == 0 && *reinterpret_cast<u64*>(mine(STRUCT_AT + 8)) == 1000;
    good = good && host_call(98, 2, g_mine + STRUCT_AT) == lx::EINVAL && host_call(98, 0, 8) == lx::EFAULT && host_call(100, g_mine + STRUCT_AT) > 0;
    __builtin_memcpy(ticks, mine(STRUCT_AT), sizeof(ticks));
    good = good && ticks[0] == 0 && ticks[2] == 0;
    const u32 own_clock = ~p.pid << 3 | 2, strange = ~(p.pid + 1) << 3 | 2;
    good = good && host_call(lx::SYS_clock_gettime, 2, g_mine + STRUCT_AT) == 0;
    __builtin_memcpy(&time, mine(STRUCT_AT), sizeof(time));
    good = good && time.seconds == 0 && time.nanoseconds == 11000000 && host_call(lx::SYS_clock_gettime, own_clock, g_mine + STRUCT_AT) == 0 && host_call(lx::SYS_clock_gettime, strange, g_mine + STRUCT_AT) == lx::EINVAL;
    good = good && host_call(lx::SYS_clock_gettime, 3, g_mine + STRUCT_AT) == 0 && *reinterpret_cast<i64*>(mine(STRUCT_AT + 8)) == 3000000;
    expect(good, "processor time is reported for a program, its threads and its children");
    os::g_wall_base_ms = 1700000000123ull;
    auto read_ns = [&](u64 clock) {
        lx::Timespec t{};
        good = host_call(lx::SYS_clock_gettime, clock, g_mine + STRUCT_AT) == 0 && good;
        __builtin_memcpy(&t, mine(STRUCT_AT), sizeof(t));
        return t.seconds * 1000000000ll + t.nanoseconds;
    };
    good = true;
    for (const i64 until = read_ns(1) + 45000000;;) {
        const i64 before = read_ns(1), wall = read_ns(0), after = read_ns(1);
        i64 rough[2] = {};
        good = host_call(lx::SYS_gettimeofday, g_mine + STRUCT_AT) == 0 && good;
        __builtin_memcpy(rough, mine(STRUCT_AT), sizeof(rough));
        const i64 last = read_ns(1), base = 1700000000123000000ll, second = rough[0] * 1000000000ll + rough[1] * 1000;
        good = good && wall >= base + before && wall <= base + after && second + 1000 > base + after && second <= base + last;
        if (!good || after > until) break;
    }
    os::g_wall_base_ms = 0;
    expect(good, "the wall clock runs exactly with the nanosecond clock while the kernel's own moves in steps of 10 ms");
    lx::task::g_waited = lx::Spent{};

    good = true;
    struct { const char* path; i32 number; } const names[] = { { "dev/stdin", 0 }, { "dev/stdout", 1 }, { "dev/stderr", 2 }, { "dev/fd/12", 12 }, { "proc/self/fd/3", 3 }, { "dev/fd", -1 }, { "dev/fd/", -1 }, { "dev/fd/x", -1 }, { "dev/fd/1x", -1 }, { "dev/fd/99999999999", -1 }, { "dev/std", -1 } };
    for (const auto& n : names) {
        lx::Path path;
        lx::fs::set_path(&path, n.path);
        good = good && lx::fs::numbered(path) == n.number;
    }
    expect(good, "names of open files are read as their numbers");
}

void path_checks() {
    struct Case { const char* from; const char* raw; const char* want; i64 error; };
    const Case cases[] = {
        { "", "a", "a", 0 }, { "d", "a", "d/a", 0 }, { "d", "/a", "a", 0 }, { "", "//a///b/", "a/b", 0 }, { "", "./a/.", "a", 0 }, { "", "/", "", 0 }, { "", "..", "", 0 }, { "", "../../a", "a", 0 },
        { "d", "..", "", 0 }, { "", "nothere/../a", "", lx::ENOENT }, { "", "", "", lx::ENOENT },
    };
    text_both(NAME_AT, "d");
    both(lx::SYS_mkdir, At{ NAME_AT }, 0755);
    bool good = true;
    for (const Case& c : cases) {
        lx::Path from, out;
        lx::fs::set_path(&from, c.from);
        i64 e = lx::fs::normalize(from, c.raw, &out);
        if (e != c.error || (e == 0 && !lx::same_text(out.text, c.want))) {
            printf("    %s + %s: %ld %s\n", c.from, c.raw, e, out.text);
            good = false;
        }
    }
    expect(good, "paths are put in order the way Linux does");
    char wide[80];
    for (u32 i = 0; i < 79; ++i) wide[i] = 'n';
    wide[79] = 0;
    lx::Path out;
    char deep[1000];
    for (u32 i = 0; i + 1 < sizeof(deep); ++i) deep[i] = i % 2 ? '/' : 'x';
    deep[999] = 0;
    expect(lx::fs::normalize(lx::Path{}, wide, &out) == lx::ENAMETOOLONG && lx::fs::normalize(lx::Path{}, deep, &out) == lx::ENAMETOOLONG, "names and paths that are too long for this system are refused");
    clear_folder();
}

bool prepare(const char* folder) {
    if (linux_call(80, reinterpret_cast<u64>(folder)) != 0) return printf("cannot enter %s\n", folder), false;
    for (u64 fd = 3; fd < 1024; ++fd) linux_call(lx::SYS_close, fd);
    u64 limit[2] = { 128, 128 };
    linux_call(lx::SYS_setrlimit, 7, reinterpret_cast<u64>(limit));
    signal(13, reinterpret_cast<void*>(1));
    stellar::init(0);
    g_domain = &static_cast<lens::Table*>(calloc(1, sizeof(lens::Table)))->domain;
    if (!nebula::register_realm(nebula::ram_realm())) return false;
    auto root = lens::mint(*g_domain, "ram:/", lens::Rights::all());
    if (!root.ok()) return false;
    lx::fs::g_work = root.value().raw;
    lx::fs::g_delegate = lx::RIGHT_DELEGATE;
    g_regions.open_low();
    lx::Process& p = lx::task::g_process;
    lx::Thread& t = self();
    p.fd_limit = lx::MAX_FDS;
    p.pid = 1;
    p.action[lx::SIGPIPE].handler = lx::SIG_IGN;
    t.process = &p;
    t.tid = t.native = 1;
    t.life = static_cast<u32>(lx::Life::Live);
    t.alternate.flags = lx::SS_DISABLE;
    lx::task::g_live = 1;
    if (os::pipe_create(fileabi::MAX_PIPE_BYTES, lx::task::g_kick) != 0) return false;
    for (u32 i = 0; i < 3; ++i) lx::fs::give_fd(p, lx::fs::new_file(lx::Kind::Null, lx::O_RDWR, 0), false);
    i64 at = host_call(lx::SYS_mmap, 0, ARENA, 3, lx::MAP_PRIVATE | lx::MAP_ANONYMOUS, ~0ull, 0);
    if (at <= 0) return false;
    g_mine = static_cast<u64>(at);
    return lx::mem::writable(g_mine, ARENA);
}

}

#include "elfhost_town.inc"
#include "elfhost_net_test.inc"
#include "elfhost_narrow_test.inc"

int main(int argc, char** argv) {
    setbuf(stdout, nullptr);
    if (argc < 2 || !prepare(argv[1])) return 2;
    u64 first = argc > 2 ? strtoul(argv[2], nullptr, 10) : 1;
    u32 runs = argc > 3 ? static_cast<u32>(strtoul(argv[3], nullptr, 10)) : 250;
    if (argc > 4 && lx::same_text(argv[4], "i386")) {
        net_open(true);
        narrow_sockets();
        net_open(false);
        narrow_checks();
        printf("elfhost: %u checks, %d failed\n", g_checks, g_failures);
        return g_failures ? 1 : 0;
    }
    path_checks();
    many("files", file_run, first, runs, 300);
    expect(shared_well, "files could always be shared");
    many("pipes, counters and epoll", event_run, first, runs, 300);
    many("edge-triggered epoll", edge_run, first, runs / 4, 300);
    many("locks", lock_run, first, runs / 4, 100);
    net_open(true);
    many("pairs of sockets", pair_run, first, runs, 300);
    many("sockets", net_run, first, runs, 300);
    net_checks();
    narrow_sockets();
    net_open(false);
    many("terminals", terminal_run, first, runs, 200);
    terminal_checks();
    description_checks();
    sound_checks();
    pane_checks();
    if (argc > 3 && runs == 0) return g_failures ? 1 : 0;
    timer_checks();
    failed_replace();
    sharing_checks();
    memory_checks();
    signal_checks();
    futex_checks();
    load_checks();
    narrow_checks();
    printf("elfhost: %u checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
