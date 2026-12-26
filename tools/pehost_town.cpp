#include "pehost_town.hpp"
#include "../userland/include/names.hpp"
#include "../userland/include/plug.hpp"
#include <cosmos/blockdev.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/lens.hpp>
#include <cosmos/lens_channel.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/pmm.hpp>
#include <cosmos/serial.hpp>

extern "C" int printf(const char*, ...);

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
    u64 now[2] = {};
    linux_call(228, 1, reinterpret_cast<u64>(now));
    return now[0] * 1000000000ull + now[1];
}

void nap() {
    const u64 span[2] = { 0, 200000 };
    linux_call(35, reinterpret_cast<u64>(span), 0);
}

u32 g_busy = 0;
struct Alone {
    Alone() {
        while (__atomic_exchange_n(&g_busy, 1, __ATOMIC_ACQUIRE)) linux_call(24);
    }
    ~Alone() { __atomic_store_n(&g_busy, 0, __ATOMIC_RELEASE); }
};

constexpr u64 ARENA = 256ull << 20;
constexpr u32 CLASSES = 24;
u64 g_arena = 0, g_used = 0;
u64 g_free[CLASSES];

u32 class_of(u64 bytes) {
    u32 k = 5;
    while (k < CLASSES && (1ull << k) < bytes) ++k;
    return k;
}

void* take(u64 bytes) {
    const u32 k = class_of(bytes + 16);
    if (k >= CLASSES) return nullptr;
    u64 at = g_free[k];
    if (at) {
        g_free[k] = *reinterpret_cast<u64*>(at + 8);
    } else {
        if (!g_arena) g_arena = static_cast<u64>(linux_call(9, 0, ARENA, 3, 0x22, ~0ull));
        if (g_used + (1ull << k) > ARENA) return nullptr;
        at = g_arena + g_used;
        g_used += 1ull << k;
    }
    *reinterpret_cast<u64*>(at) = k;
    __builtin_memset(reinterpret_cast<void*>(at + 16), 0, (1ull << k) - 16);
    return reinterpret_cast<void*>(at + 16);
}

void give_back(void* p) {
    if (!p) return;
    const u64 at = reinterpret_cast<u64>(p) - 16, k = *reinterpret_cast<u64*>(at);
    *reinterpret_cast<u64*>(at + 8) = g_free[k];
    g_free[k] = at;
}

lens::Domain* g_domain = nullptr;

template <typename R>
i64 plain(const R& r) { return r.ok() ? 0 : fileabi::error_of(r.status()); }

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
void yield() {}
void mutex_wait(const u64*, u64) {}
void mutex_wake(const u64*) {}
u64 self_token() { return 1; }
bool WaitQueue::wait_until_for(bool (*ready)(void*), void* arg, u64, const void*) { return ready(arg); }
u32 WaitQueue::wake_all() { return 0; }
}

namespace universe {
u64 alloc(int order) { return static_cast<u64>(linux_call(9, 0, 4096ull << order, 3, 0x22, ~0ull)); }
void free(u64 at, int order) { linux_call(11, at, 4096ull << order); }
u64 total_bytes() { return 64ull << 20; }
}

namespace kheap {
void* alloc(usize n) { return take(n); }
void* alloc_zeroed(usize n) { return take(n); }
void free(void* p) { give_back(p); }
}

namespace clock {
u64 now_ms() { return host_ns() / 1000000; }
u64 uptime_ms() { return host_ns() / 1000000; }
}

namespace serial {
void printf(const char*, ...) {}
void writeln(const char*) {}
}

namespace lx::net {
struct Os {
    static u32 fate(u64 h) {
        auto fate = lens::fate_of(*g_domain, lens::Lens(h));
        return fate.ok() ? fate.value() : 0;
    }
};
}

namespace town {
extern bool g_open;
i64 ask(const u8* b, u64 length, const u64* given, u64 count);
void tend();
}

namespace os {

using lens::Lens;

lens::Table& table() { return *reinterpret_cast<lens::Table*>(g_domain); }

i64 handle_close(u64 h) { return plain(lens::close(*g_domain, Lens(h))); }

i64 channel_create(u64* pair) {
    Lens a, b;
    auto made = lens::channel::create(table(), &a, &b);
    pair[0] = a.raw;
    pair[1] = b.raw;
    return plain(made);
}

i64 channel_send(u64 h, const void* bytes, u64 length, const u64* given, u64 count) {
    if (h == 1ull << 58) return town::ask(static_cast<const u8*>(bytes), length, given, count);
    Lens handles[2] = { Lens(count ? given[0] : 0), Lens() };
    return plain(lens::channel::send(table(), Lens(h), lens::ConstBytes(static_cast<const u8*>(bytes), length), handles, static_cast<u32>(count)));
}

i64 channel_recv(u64 h, void* bytes, u64 capacity, u64* given, u64 many, bool) {
    Lens handles[2];
    auto r = lens::channel::receive(table(), Lens(h), lens::Bytes(static_cast<u8*>(bytes), capacity), handles, static_cast<u32>(many), false, nullptr, nullptr);
    if (!r.ok()) return handleabi::error_of(r.status());
    if (r.value().handles) given[0] = handles[0].raw;
    return static_cast<i64>(static_cast<u64>(r.value().handles) << 32 | r.value().bytes);
}

i64 cord_create(u64 bytes, u64 flags, u64* pair) {
    Lens a, b;
    auto made = lens::make_cord(*g_domain, bytes, static_cast<u32>(flags), &a, &b);
    pair[0] = a.raw;
    pair[1] = b.raw;
    return plain(made);
}

i64 cord_finish(u64 h, u64 how) { return plain(lens::finish_cord(*g_domain, Lens(h), how == handleabi::CORD_BROKEN)); }

i64 file_read(u64 h, u64 offset, void* to, u64 length) {
    const u64 n = fileabi::clamp_io(length);
    if (!n) return 0;
    auto r = lens::read(*g_domain, Lens(h), offset, lens::Bytes(static_cast<u8*>(to), n));
    return r.ok() ? static_cast<i64>(r.value()) : fileabi::error_of(r.status());
}

i64 file_write(u64 h, u64 offset, const void* from, u64 length) {
    auto r = lens::write(*g_domain, Lens(h), offset, lens::ConstBytes(static_cast<const u8*>(from), fileabi::clamp_io(length)));
    return r.ok() ? static_cast<i64>(r.value()) : fileabi::error_of(r.status());
}

i64 handle_wait(handleabi::WaitEntry* entries, u64 count, u64) {
    if (count == 0 || count > handleabi::MAX_WAIT_ENTRIES) return userabi::ERR_INVAL;
    lens::Wait waits[handleabi::MAX_WAIT_ENTRIES];
    lens::Stream* streams[handleabi::MAX_WAIT_ENTRIES];
    for (u64 i = 0; i < count; ++i) {
        if (!handleabi::wait_want_ok(entries[i].want)) return userabi::ERR_INVAL;
        lens::Readiness want;
        want.bits = static_cast<u8>(entries[i].want);
        waits[i] = lens::Wait{ Lens(entries[i].handle), want, lens::Readiness() };
    }
    auto pinned = lens::acquire(*g_domain, waits, static_cast<u32>(count), streams);
    if (!pinned.ok()) return handleabi::error_of(pinned.status());
    auto r = lens::await_streams(streams, waits, static_cast<u32>(count), 0, nullptr, nullptr);
    lens::unpin(streams, static_cast<u32>(count));
    for (u64 i = 0; i < count; ++i) entries[i].got = waits[i].got.bits;
    return r.ok() ? static_cast<i64>(r.value()) : r.status() == lens::Status::TimedOut ? 0 : handleabi::error_of(r.status());
}

}

#include "elfhost_town.inc"

namespace {

u64 g_namer = 0;

void answer_names() {
    static u8 letter[cometline::LETTER + 1024];
    for (;;) {
        const i64 n = os::file_read(g_namer, fileabi::PEEK, letter, cometline::LETTER);
        if (n != cometline::LETTER) return;
        const cometline::Letter from = cometline::read_letter(*reinterpret_cast<const u8(*)[8]>(letter));
        const u32 asked = from.length < 512 ? from.length : 512;
        (void)os::file_read(g_namer, 0, letter, cometline::LETTER + from.length);
        u8* b = letter + cometline::LETTER;
        u32 end = 12;
        while (end < asked && b[end]) end += b[end] + 1u;
        end += 5;
        const bool known = end <= asked && b[12] == 3 && !__builtin_memcmp(b + 13, "far", 3);
        b[2] = 0x81;
        b[3] = known ? 0x80 : 0x83;
        b[7] = known ? 2 : 0;
        b[11] = 0;
        u32 at = end;
        for (u8 host = 7; known && host < 9; ++host) {
            const u8 record[16] = { 0xC0, 12, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 10, 1, 2, host };
            __builtin_memcpy(b + at, record, sizeof(record));
            at += sizeof(record);
        }
        cometline::write_letter(letter, static_cast<u16>(at), from.place);
        (void)os::file_write(g_namer, 0, letter, cometline::LETTER + at);
    }
}

void tend_all() {
    town::tend();
    answer_names();
    town::tend();
}

template <typename Deed>
i64 alone(Deed deed) {
    Alone guard;
    const i64 r = deed();
    tend_all();
    return r;
}

i64 wait(handleabi::WaitEntry* entries, u64 count, u64 ms) {
    const u64 start = host_ns();
    for (;;) {
        const i64 r = alone([&] { return tend_all(), os::handle_wait(entries, count, 0); });
        if (r != 0 && r != handleabi::ERR_TIMEDOUT) return r;
        if (ms != ~0ull && host_ns() - start >= ms * 1000000) return 0;
        nap();
    }
}

}

const pehost::NetDoor TOWN_DOOR{
    &wait,
    [](u64 h) { return alone([&] { return os::handle_close(h); }); },
    [](u64* pair) { return alone([&] { return os::channel_create(pair); }); },
    [](u64 h, const void* b, u64 n, const u64* given, u64 count) { return alone([&] { return os::channel_send(h, b, n, given, count); }); },
    [](u64 h, void* b, u64 room, u64* given, u64 count, bool) { return alone([&] { return os::channel_recv(h, b, room, given, count, false); }); },
    [](u64 bytes, u64 flags, u64* pair) { return alone([&] { return os::cord_create(bytes, flags, pair); }); },
    [](u64 h, u64 how) { return alone([&] { return os::cord_finish(h, how); }); },
    [](u64 h, fileabi::Stat* st) {
        return alone([&]() -> i64 {
            auto held = lens::waiting_in(*g_domain, lens::Lens(h));
            if (!held.ok()) return fileabi::error_of(held.status());
            *st = fileabi::Stat{};
            st->kind = fileabi::KIND_STREAM;
            st->size = held.value();
            st->flags = lx::net::Os::fate(h);
            return 0;
        });
    },
    [](u64 h, u64 offset, void* to, u64 n) { return alone([&] { return os::file_read(h, offset, to, n); }); },
    [](u64 h, u64 offset, const void* from, u64 n) { return alone([&] { return os::file_write(h, offset, from, n); }); },
};

bool town_open() {
    static lens::Table table;
    g_domain = &table.domain;
    town::g_open = true;
    u64 pair[2] = {};
    u8 request[cometline::MOST_REQUEST];
    if (os::cord_create(65536, handleabi::CORD_WHOLE | handleabi::CORD_POLITE, pair) != 0) return false;
    const u32 n = cometline::request(request, cometline::Ask::Post, 0, "namer", cometline::Place{ {}, names::PORT }, 0);
    if (town::ask(request, n, &pair[1], 1) != 0) return false;
    u8 hello[cometline::HELLO];
    g_namer = pair[0];
    cometline::g_line = town::LINE;
    return os::file_read(g_namer, 0, hello, sizeof(hello)) == static_cast<i64>(sizeof(hello)) && hello[0] == 0;
}
