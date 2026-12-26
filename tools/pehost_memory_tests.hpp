#pragma once

namespace memory_tests {

using namespace pehost::win32;
using pehost::last_error;
using pehost::set_last_error;
namespace mem = pehost::memory;

struct Fake {
    static constexpr u64 PAGES = 0x4000;
    u8 state[PAGES];
    u32 places;
    u32 unmaps;
    u32 protects;
    u64 fail_place_over;
    bool fail_protect;
    bool wrong;
} g_fake;

constexpr u64 AT = mem::WINDOW_BASE;
constexpr u8 MAPPED = 0x80;

template <class Each>
bool each_page(u64 at, u64 bytes, Each&& each) {
    if (at % 4096 || bytes % 4096 || bytes == 0 || at < AT || at + bytes > AT + Fake::PAGES * 4096) return false;
    bool ok = true;
    for (u64 p = (at - AT) / 4096; p < (at - AT + bytes) / 4096; ++p) ok = each(g_fake.state[p]) && ok;
    return ok;
}

bool fake_place(u64 at, u64 bytes, u32 prot) {
    if (bytes > g_fake.fail_place_over) return false;
    ++g_fake.places;
    if (!each_page(at, bytes, [&](u8& s) {
            bool clear = s == 0;
            s = static_cast<u8>(MAPPED | prot);
            return clear;
        }))
        g_fake.wrong = true;
    return true;
}

bool fake_protect(u8* at, u64 bytes, u32 prot) {
    if (g_fake.fail_protect) return false;
    ++g_fake.protects;
    if ((prot & 6) == 6 || !each_page(reinterpret_cast<u64>(at), bytes, [&](u8& s) {
            bool there = s != 0;
            s = static_cast<u8>(MAPPED | prot);
            return there;
        }))
        g_fake.wrong = true;
    return true;
}

void fake_unmap(u8* at, u64 bytes) {
    ++g_fake.unmaps;
    if (!each_page(reinterpret_cast<u64>(at), bytes, [](u8& s) {
            bool there = s != 0;
            s = 0;
            return there;
        }))
        g_fake.wrong = true;
}

void fresh(pehost::Runtime& r) {
    g_fake = Fake{};
    g_fake.fail_place_over = ~0ull;
    r = pehost::Runtime{};
    r.place = &fake_place;
    r.protect = &fake_protect;
    r.unmap = &fake_unmap;
    pehost::g_runtime = &r;
    mem::reset();
}

struct Model {
    static constexpr u32 PAGES = 2048;
    u32 allocation[PAGES];
    u32 protect[PAGES];
    bool committed[PAGES];
};

u32 native_of(u32 protect) {
    mem::Decoded d;
    return mem::decode(protect, &d) ? (d.guard ? 0 : d.native) : 99;
}

void random_model() {
    static pehost::Runtime r;
    static Model m;
    fresh(r);
    m = Model{};
    u32 seed = 12345;
    auto next = [&](u32 n) {
        seed = seed * 1103515245u + 12345u;
        return (seed >> 12) % n;
    };
    static const u32 protects[] = { 1, 2, 4, 0x10, 0x20, 0x40, 0x104 };
    bool results = true, agrees = true, tidy = true;
    u32 counts[4] = {};
    for (u32 step = 0; step < 60000; ++step) {
        u32 page = next(Model::PAGES - 64);
        u32 pages = 1 + next(next(4) ? 12 : 300);
        if (page + pages > Model::PAGES) pages = Model::PAGES - page;
        u32 want = protects[next(7)];
        u64 at = AT + page * 4096ull;
        void* where = reinterpret_cast<void*>(at);
        u32 what = next(8);
        if (what < 2) {
            u32 lo = page / 16 * 16;
            u32 hi = page + pages;
            bool free = true;
            for (u32 i = lo; i < Model::PAGES && i < (hi + 15) / 16 * 16; ++i) free = free && m.allocation[i] == 0;
            void* got = VirtualAlloc(where, pages * 4096ull, what ? 0x3000 : 0x2000, want);
            bool ok = got == reinterpret_cast<void*>(AT + lo * 4096ull);
            results = results && ok == free && (ok || (got == nullptr && last_error() == 487));
            if (ok) {
                ++counts[0];
                for (u32 i = lo; i < hi; ++i) {
                    m.allocation[i] = lo + 1;
                    m.committed[i] = what && i >= page;
                    m.protect[i] = m.committed[i] ? want : 0;
                }
            }
        } else if (what < 5) {
            bool inside = m.allocation[page] != 0;
            for (u32 i = page; i < page + pages; ++i) inside = inside && m.allocation[i] == m.allocation[page];
            void* got = VirtualAlloc(where, pages * 4096ull, 0x1000, want);
            results = results && (got == where) == inside;
            if (got) {
                ++counts[1];
                for (u32 i = page; i < page + pages; ++i) m.committed[i] = true, m.protect[i] = want;
            }
        } else if (what == 5) {
            bool inside = m.allocation[page] != 0;
            for (u32 i = page; i < page + pages; ++i) inside = inside && m.committed[i] && m.allocation[i] == m.allocation[page];
            u32 old = 0xDEAD;
            i32 got = VirtualProtect(where, pages * 4096ull, want, &old);
            results = results && (got == 1) == inside && old == (inside ? m.protect[page] : 0xDEADu);
            if (got) {
                ++counts[2];
                for (u32 i = page; i < page + pages; ++i) m.protect[i] = want;
            }
        } else if (what == 6) {
            bool inside = m.allocation[page] != 0;
            for (u32 i = page; i < page + pages; ++i) inside = inside && m.allocation[i] == m.allocation[page];
            i32 got = VirtualFree(where, pages * 4096ull, 0x4000);
            results = results && (got == 1) == inside;
            if (got)
                for (u32 i = page; i < page + pages; ++i) m.committed[i] = false, m.protect[i] = 0;
        } else {
            bool exact = m.allocation[page] == page + 1;
            i32 got = VirtualFree(where, 0, 0x8000);
            results = results && (got == 1) == exact;
            if (got) {
                ++counts[3];
                for (u32 i = page; i < Model::PAGES && m.allocation[i] == page + 1; ++i) m.allocation[i] = 0, m.committed[i] = false, m.protect[i] = 0;
            }
        }
        if (step % 16 != 0) continue;
        for (u32 i = 0; i < Model::PAGES; ++i) {
            u8 s = g_fake.state[i];
            u32 live = m.committed[i] ? native_of(m.protect[i]) : 0;
            bool dual = mem::is_dual(m.protect[i]);
            bool same_live = m.committed[i] ? s == (MAPPED | live) || (dual && s == (MAPPED | 5)) : s == 0 || s == MAPPED;
            agrees = agrees && same_live && (m.allocation[i] != 0 || s == 0);
        }
        u64 cursor = AT;
        while (cursor < AT + Model::PAGES * 4096ull) {
            pehost::MemoryBasicInformation q;
            if (VirtualQuery(reinterpret_cast<void*>(cursor), &q, sizeof(q)) != sizeof(q) || q.region_size == 0) {
                agrees = false;
                break;
            }
            u32 i = static_cast<u32>((cursor - AT) / 4096);
            u32 state = m.allocation[i] == 0 ? 0x10000 : (m.committed[i] ? 0x1000 : 0x2000);
            u32 end = i;
            while (end < Model::PAGES && m.allocation[end] == m.allocation[i] && m.committed[end] == m.committed[i] && m.protect[end] == m.protect[i]) ++end;
            bool last = end == Model::PAGES;
            agrees = agrees && q.state == state && (last || q.region_size == (end - i) * 4096ull) && (state != 0x1000 || q.protect == m.protect[i]) &&
                     (state == 0x10000 || q.allocation_base == AT + (m.allocation[i] - 1) * 4096ull);
            cursor += q.region_size;
        }
        for (u32 i = 0; i + 1 < mem::g_table.count; ++i) {
            const mem::Run& a = mem::g_table.runs[i];
            tidy = tidy && a.base < a.end && a.end <= mem::g_table.runs[i + 1].base && !mem::detail::alike(a, mem::g_table.runs[i + 1]);
        }
    }
    expect(results && counts[0] > 200 && counts[1] > 500 && counts[2] > 100 && counts[3] > 50, "60000 random reserves, commits, protects, decommits and releases succeed and fail exactly when a page-by-page model says so");
    expect(agrees, "VirtualQuery and the real page protections match the model after them");
    expect(tidy && !g_fake.wrong, "the table stays sorted and merged, and the platform is never asked to map twice, unmap nothing, or allow writing and executing together");
    for (u32 i = 0; i < Model::PAGES; ++i)
        if (m.allocation[i] == i + 1) VirtualFree(reinterpret_cast<void*>(AT + i * 4096ull), 0, 0x8000);
    bool empty = mem::g_table.count == 0;
    for (u8 s : g_fake.state) empty = empty && s == 0;
    expect(empty, "releasing everything leaves no record and no mapping");
}

void edges() {
    static pehost::Runtime r;
    fresh(r);
    set_last_error(0);
    expect(VirtualAlloc(nullptr, 0, 0x3000, 4) == nullptr && last_error() == 87 && VirtualAlloc(nullptr, 4096, 0, 4) == nullptr && last_error() == 87 && VirtualAlloc(nullptr, 4096, 0x3000, 3) == nullptr && last_error() == 87 &&
               VirtualAlloc(nullptr, 4096, 0x3000, 8) == nullptr && last_error() == 87 && VirtualAlloc(nullptr, 4096, 0x3000, 0x101) == nullptr && last_error() == 87 && VirtualAlloc(nullptr, 4096, 0x20003000, 4) == nullptr &&
               last_error() == pehost::ERROR_NOT_SUPPORTED && g_fake.places == 0,
           "VirtualAlloc refuses no size, no type, an unknown protection, copy-on-write, a guarded no-access page and large pages");
    u8* a = static_cast<u8*>(VirtualAlloc(nullptr, 1ull << 40, 0x2000, 4));
    expect(a == reinterpret_cast<u8*>(AT) && g_fake.places == 0, "a terabyte can be reserved without using any memory");
    for (u32 i = 0; i < 64; ++i) VirtualAlloc(a + i * 4096, 1, 0x1000, 4);
    expect(g_fake.places == 1 && mem::backed_bytes() == mem::CHUNK, "64 commits of one page inside a reservation share one mapping");
    expect(VirtualAlloc(a + (1ull << 40), 4096, 0x1000, 4) == nullptr && last_error() == 487 && VirtualFree(a + 4096, 0, 0x8000) == 0 && last_error() == 487 && VirtualFree(a, 4096, 0x8000) == 0 && last_error() == 87 &&
               VirtualFree(a, 0, 0xC000) == 0 && last_error() == 87,
           "committing outside, releasing from the middle, releasing part, and mixing the two kinds of free are refused");
    expect(VirtualFree(a, 0, 0x4000) == 1 && mem::backed_bytes() == 0 && VirtualFree(a, 0, 0x8000) == 1 && mem::g_table.count == 0, "decommitting a whole reservation returns its memory and keeps the addresses until it is released");
    g_fake.fail_place_over = 8192;
    u8* b = static_cast<u8*>(VirtualAlloc(nullptr, 1u << 20, 0x2000, 4));
    expect(VirtualAlloc(b, 8192, 0x1000, 4) == b && mem::backed_bytes() == 8192, "when a whole chunk does not fit in memory, exactly the pages asked for are committed");
    expect(VirtualAlloc(b + 8192, 12288, 0x1000, 4) == nullptr && last_error() == 1455 && VirtualAlloc(nullptr, 65536, 0x3000, 4) == nullptr && last_error() == 1455 && mem::g_table.count == 2,
           "running out of memory is ERROR_COMMITMENT_LIMIT and leaves no reservation behind");
    g_fake.fail_place_over = ~0ull;
    g_fake.fail_protect = true;
    u32 old = 7;
    expect(VirtualProtect(b, 4096, 2, &old) == 0 && last_error() == 8 && old == 7 && mem::live_native(reinterpret_cast<u64>(b)) == 3, "a protection the platform refuses changes nothing");
    g_fake.fail_protect = false;
    pehost::SystemInfo info;
    GetSystemInfo(&info);
    expect(info.architecture == 9 && info.page_size == 4096 && info.granularity == 65536 && info.lowest == 0x10000 && info.highest == 0x7FFFFFFEFFFF && info.processors >= 1 && info.level >= 6, "GetSystemInfo reports x64, 4 KiB pages and 64 KiB steps");
    r.memory_limit = 1u << 20;
    pehost::MemoryStatus status{};
    expect(GlobalMemoryStatusEx(&status) == 0 && last_error() == 87, "GlobalMemoryStatusEx wants its size filled in");
    status.length = sizeof(status);
    expect(GlobalMemoryStatusEx(&status) == 1 && status.total_physical == 1u << 20 && status.free_physical == (1u << 20) - 8192, "and reports what this process may still use");
    VirtualFree(b, 0, 0x8000);

    u32 made = 0;
    while (made < 3000 && VirtualAlloc(nullptr, 4096, 0x2000, 4)) ++made;
    expect(made == mem::MAX_RUNS && last_error() == 8 && !g_fake.wrong && mem::g_table.count <= mem::MAX_RUNS, "a full table refuses more allocations and is not overrun");
    mem::reset();
}

void faults() {
    static pehost::Runtime r;
    fresh(r);
    u8* p = static_cast<u8*>(VirtualAlloc(nullptr, 3 * 4096, 0x3000, 0x40));
    u64 at = reinterpret_cast<u64>(p);
    trapabi::Record t{};
    t.vector = 14;
    t.address = at + 4096;
    t.rip = at + 4096;
    t.error = 0x15;
    expect(mem::live_native(at) == 3 && mem::fault(t, 1) == mem::Fault::Resume && mem::live_native(at + 4096) == 5 && mem::live_native(at) == 3 && mem::live_native(at + 8192) == 3,
           "running a writable-and-executable page makes that page executable and no other");
    t.error = 7;
    t.rip = 0x1000;
    expect(mem::fault(t, 1) == mem::Fault::Resume && mem::live_native(at + 4096) == 3, "writing to it again makes it writable");
    t.error = 0x15;
    mem::fault(t, 1);
    mem::open_for_write(p, 3 * 4096);
    expect(mem::live_native(at + 4096) == 3, "a buffer about to be filled by the kernel is made writable first");
    t.address = t.rip = at;
    u32 rounds = 0;
    while (rounds < 30000) {
        t.error = rounds % 2 ? 7 : 0x15;
        if (mem::fault(t, 1) != mem::Fault::Resume) break;
        ++rounds;
    }
    expect(rounds == mem::STALL_LIMIT, "an instruction that writes to its own page can never finish and is reported instead of looping");
    t.address = at + 3 * 4096;
    expect(mem::fault(t, 1) == mem::Fault::Unknown, "a fault outside every allocation is not ours");
    u32 old;
    VirtualProtect(p, 4096, 2, &old);
    t.address = at;
    t.error = 7;
    expect(mem::fault(t, 1) == mem::Fault::Unknown, "neither is a write to a read-only page");
    VirtualProtect(p, 2 * 4096, 0x104, &old);
    pehost::MemoryBasicInformation q;
    bool armed = mem::live_native(at) == 0 && mem::fault(t, 1) == mem::Fault::Guard && mem::live_native(at) == 3 && mem::live_native(at + 4096) == 0;
    VirtualQuery(p, &q, sizeof(q));
    expect(armed && q.protect == 4 && q.region_size == 4096 && mem::fault(t, 1) == mem::Fault::Resume, "a guard page reports its first touch and is ordinary memory after it");
    t.vector = 13;
    expect(mem::fault(t, 1) == mem::Fault::Unknown && !g_fake.wrong, "other faults are left alone");
    VirtualFree(p, 0, 0x8000);
}

u64 g_time_ms;
u64 g_time_ns;
u64 g_time_up;

bool fake_clock(pehost::Clock* out) {
    out->counter = g_time_ns;
    out->frequency = 1000000000;
    out->wall_ms = g_time_ms;
    out->wall_valid = true;
    out->cores = 6;
    out->uptime_ms = g_time_up;
    return true;
}

void times() {
    static pehost::Runtime r;
    fresh(r);
    r.clock = &fake_clock;
    u64 last = 0;
    bool forward = true, close_by = true, fine = false;
    u64 start_ms = 1700000000000ull;
    for (u32 i = 0; i < 200000; ++i) {
        u64 true_ns = i * 137ull + 3400000;
        g_time_ns = 5000000000ull + true_ns;
        g_time_up = 5000 + true_ns / 10000000 * 10;
        g_time_ms = start_ms + g_time_up - 5000;
        u64 now, coarse;
        GetSystemTimePreciseAsFileTime(reinterpret_cast<u32*>(&now));
        GetSystemTimeAsFileTime(reinterpret_cast<u32*>(&coarse));
        forward = forward && now >= last && now >= coarse;
        close_by = close_by && now == (start_ms + pehost::FILETIME_UNIX_EPOCH_MS) * 10000 + true_ns / 100;
        if (i && now != last && now - last <= 2) fine = true;
        last = now;
    }
    expect(forward && close_by && fine, "the precise time moves in steps of 100 ns, never goes back, and is never behind the ordinary time and is exactly the truth");
    expect(GetActiveProcessorCount(0xFFFF) == 6, "the processor count comes from the kernel");
    pehost::SystemTime s{ 2000, 2, 0, 29, 23, 59, 58, 999 };
    u64 ticks = 0;
    pehost::SystemTime back{};
    expect(SystemTimeToFileTime(&s, &ticks) == 1 && ticks == 125963423989990000ull && FileTimeToSystemTime(&ticks, &back) == 1 && back.year == 2000 && back.month == 2 && back.day == 29 && back.weekday == 2 && back.hour == 23 &&
               back.minute == 59 && back.second == 58 && back.milliseconds == 999,
           "a leap day converts to a file time and back, with its weekday");
    bool every = true;
    u32 days = 0;
    for (u32 year = 1601; year <= 2405; ++year) {
        for (u32 month = 1; month <= 12; ++month) {
            u32 length = month == 2 ? (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0) ? 29 : 28) : (month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31);
            for (u32 day = 1; day <= length; ++day, ++days) {
                pehost::SystemTime d{ static_cast<u16>(year), static_cast<u16>(month), 0, static_cast<u16>(day), 0, 0, 0, 0 };
                u64 f = 0;
                pehost::SystemTime e{};
                every = every && SystemTimeToFileTime(&d, &f) == 1 && f == days * 864000000000ull && FileTimeToSystemTime(&f, &e) == 1 && e.year == year && e.month == month && e.day == day && e.weekday == (days + 1) % 7;
            }
            pehost::SystemTime over{ static_cast<u16>(year), static_cast<u16>(month), 0, static_cast<u16>(length + 1), 0, 0, 0, 0 };
            u64 none = 0;
            every = every && SystemTimeToFileTime(&over, &none) == 0;
        }
    }
    expect(every, "every day from 1601 to 2405 converts both ways, and the day after each month's last is refused");
    u64 huge = ~0ull;
    expect(FileTimeToSystemTime(&huge, &back) == 0 && last_error() == 87, "a file time past the signed range is refused");
}

void run() {
    pehost::Runtime* before = pehost::g_runtime;
    edges();
    random_model();
    faults();
    times();
    mem::reset();
    pehost::g_runtime = before;
}

}
