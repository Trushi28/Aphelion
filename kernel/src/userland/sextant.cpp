#include "keeper.hpp"
#include <cosmos/acpi.hpp>
#include <cosmos/memobj.hpp>
#include <cosmos/pmm.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/sextant.hpp>
#include <cosmos/touch.hpp>
#include <cosmos/vmm.hpp>

namespace sextant {

namespace {

constexpr u32 PAGE = 4096;
constexpr u32 MOST_TABLES = 64;
constexpr u32 MOST_TRIES = 3;
constexpr u32 MOST_PEEKS = 200000;
constexpr u32 MOST_PAGES = 48;
constexpr const char* HID_OVER_I2C = "0C50";
constexpr u8 PACKED_ID[] = { 0x41, 0xD0, 0x0C, 0x50 };

acpi::CodeTable g_table[MOST_TABLES];
u32 g_tables = 0;
u32 g_tries = 0;
u32 g_found = 0;
bool g_done = false;

struct Question { u64 address, bytes; };

class Window final : public lens::Stream {
public:
    const char* name() const override { return "firmware"; }
    lens::Readiness ready() override { return lens::Ready::Readable | lens::Ready::Writable; }
    void retain() override {}
    void release() override {}

    lens::Result<usize> write(lens::ConstBytes src) override {
        if (src.size() != sizeof(Question)) return lens::Result<usize>::fail(lens::Status::Unsupported);
        memcpy(&asked_, src.data(), sizeof(asked_));
        return lens::Result<usize>::success(sizeof(asked_));
    }

    lens::Result<usize> read(lens::Bytes dst) override {
        const Question q = asked_;
        asked_ = Question{};
        const bool sized = q.bytes == 1 || q.bytes == 2 || q.bytes == 4 || q.bytes == 8;
        if (dst.size() != sizeof(u64) || !sized || q.address % q.bytes || !q.address || universe::is_ram(q.address, q.bytes) || peeks_ >= MOST_PEEKS) return lens::Result<usize>::fail(lens::Status::Denied);
        ++peeks_;
        const volatile u8* at = page(q.address & ~(PAGE - 1ull));
        if (!at) return lens::Result<usize>::fail(lens::Status::Denied);
        at += q.address % PAGE;
        const u64 v = q.bytes == 1 ? *at : q.bytes == 2 ? *reinterpret_cast<const volatile u16*>(at) : q.bytes == 4 ? *reinterpret_cast<const volatile u32*>(at) : *reinterpret_cast<const volatile u64*>(at);
        memcpy(dst.data(), &v, sizeof(v));
        return lens::Result<usize>::success(sizeof(v));
    }

private:
    const volatile u8* page(u64 phys) {
        for (u32 i = 0; i < pages_; ++i)
            if (seen_[i].phys == phys) return seen_[i].at;
        if (pages_ == MOST_PAGES) return nullptr;
        const volatile u8* at = static_cast<const volatile u8*>(constellation::map_firmware(phys, PAGE));
        if (at) seen_[pages_++] = Seen{ phys, at };
        return at;
    }

    struct Seen { u64 phys; const volatile u8* at; };
    Question asked_{};
    Seen seen_[MOST_PAGES] = {};
    u32 pages_ = 0;
    u32 peeks_ = 0;
};

Window g_window;

bool speaks_of_touch(const acpi::CodeTable& t) {
    for (u32 i = 0; i + 4 <= t.bytes; ++i)
        if (!memcmp(t.at + i, HID_OVER_I2C, 4) || !memcmp(t.at + i, PACKED_ID, 4)) return true;
    return false;
}

void put(const memobj::Object& to, u64 at, const void* from, u32 bytes) {
    const u8* f = static_cast<const u8*>(from);
    while (bytes) {
        const u32 room = PAGE - static_cast<u32>(at % PAGE), n = bytes < room ? bytes : room;
        memcpy(static_cast<u8*>(universe::to_virt(memobj::frame(&to, static_cast<u32>(at / PAGE)))) + at % PAGE, f, n);
        at += n;
        f += n;
        bytes -= n;
    }
}

memobj::Object* bundle() {
    u64 bytes = 4 + 4ull * g_tables;
    for (u32 i = 0; i < g_tables; ++i) bytes += g_table[i].bytes;
    memobj::Object* o = bytes <= static_cast<u64>(memobj::MAX_PAGES) * PAGE ? memobj::create(static_cast<u32>((bytes + PAGE - 1) / PAGE)) : nullptr;
    if (!o) return nullptr;
    put(*o, 0, &g_tables, 4);
    u64 at = 4 + 4ull * g_tables;
    for (u32 i = 0; i < g_tables; ++i) {
        put(*o, 4 + 4ull * i, &g_table[i].bytes, 4);
        put(*o, at, g_table[i].at, g_table[i].bytes);
        at += g_table[i].bytes;
    }
    return o;
}

lens::Lens hand(lens::Table& to, lens::Stream* stream, lens::Rights rights) {
    lens::Result<lens::Lens> r = lens::alloc_slot(to.domain, nullptr, nebula::Node{ 0, 0 }, nebula::Node{ 0, 0 }, rights, false, 0, stream->name(), stream);
    return r.ok() ? r.value() : lens::Lens();
}

bool hear(const char* text, u32 bytes) {
    touch::Place place;
    if (touch::read_place(text, bytes, &place)) {
        ++g_found;
        touch::found(place);
        return true;
    }
    touch::Words words(text, bytes);
    u32 tables, names, skipped;
    if (!words.is("done") || !words.number(&tables, ~0u) || !words.number(&names, ~0u) || !words.number(&skipped, ~0u)) return false;
    serial::printf("[sextant] read %u tables with %u names, %u pieces left out: %u device(s) to touch\n", tables, names, skipped, g_found);
    g_done = true;
    return true;
}

userland::Keeper g_keeper{
    "sextant",
    "navigator",
    [] { return !g_done && g_tries < MOST_TRIES; },
    [](userland::Keeper&, userland::Startup*) { return true; },
    [](userland::Keeper& k) {
        using lens::Right;
        ++g_tries;
        g_found = 0;
        memobj::Object* tables = bundle();
        if (!tables) return false;
        lens::Lens handles[2];
        {
            userland::Hold table(k.handles->lock);
            handles[0] = hand(*k.handles, tables, Right::Read | Right::Delegate);
            handles[1] = hand(*k.handles, &g_window, Right::Read | Right::Write | Right::Delegate);
        }
        if (handles[0].is_null()) memobj::discard(tables);
        if (handles[0].is_null() || handles[1].is_null()) return false;
        return lens::channel::send(*k.handles, k.line, lens::ConstBytes(reinterpret_cast<const u8*>("tables"), 6), handles, 2).ok();
    },
    &hear,
    [] {},
};

}

bool selftest() {
    static Window window;
    constexpr u64 FIRST = 0xC0000, LAST = 0xFFFF0, UPPER = 0xF0000;
    u64 v = 0, again = 0;
    const auto peek = [&](u64 address, u64 bytes) {
        const Question q{ address, bytes };
        return window.write(lens::ConstBytes(reinterpret_cast<const u8*>(&q), sizeof(q))).ok() && window.read(lens::Bytes(reinterpret_cast<u8*>(&v), sizeof(v))).ok();
    };
    const u64 ram = universe::alloc(0);
    if (!ram) return false;
    bool ok = !peek(ram, 8) && !peek(ram + PAGE - 8, 8) && !peek(ram + 1, 1);
    universe::free(ram, 0);
    ok = ok && !peek(0, 1) && !peek(LAST + 1, 2) && !peek(LAST, 3) && !peek(LAST, 0) && !peek(LAST, 16) && !peek(~0ull - 7, 8);
    ok = ok && peek(LAST, 8);
    again = v;
    ok = ok && peek(LAST, 1) && v == (again & 0xFF) && peek(LAST + 4, 4) && v == again >> 32;
    ok = ok && !window.read(lens::Bytes(reinterpret_cast<u8*>(&v), sizeof(v))).ok();
    ok = ok && !window.write(lens::ConstBytes(reinterpret_cast<const u8*>(&v), sizeof(v))).ok();
    u32 pages = 0;
    for (u64 at = FIRST; at < UPPER + 0x10000; at += PAGE) pages += peek(at + 8, 4);
    return ok && pages == MOST_PAGES && peek(LAST, 8) && v == again;
}

bool spawn() {
    g_tables = acpi::code_tables(g_table, MOST_TABLES);
    bool any = false;
    for (u32 i = 0; i < g_tables; ++i) any = any || speaks_of_touch(g_table[i]);
    return !any || g_keeper.spawn();
}

}
