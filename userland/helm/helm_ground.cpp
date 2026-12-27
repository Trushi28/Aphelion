#include "host.hpp"
#include "../desk/far.hpp"
#include <cosmos/clock.hpp>
#include <cosmos/cornea.hpp>
#include <cosmos/desk_host.hpp>
#include <cosmos/helm.hpp>
#include <cosmos/input.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/pmm.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/stellar.hpp>

namespace kheap {

void* alloc(usize bytes) { return helm_host_alloc(bytes); }
void free(void* p) { helm_host_free(p); }
void* alloc_zeroed(usize bytes) {
    void* p = helm_host_alloc(bytes);
    if (p) mem::zero(p, bytes);
    return p;
}

}

namespace universe {

u64 alloc(int order) { return reinterpret_cast<u64>(helm_host_pages(usize{1} << order)); }
void free(u64 at, int order) { helm_host_free_pages(reinterpret_cast<void*>(at), usize{1} << order); }
u64 total_bytes() { return 64ull << 20; }

}

namespace orbital {

u64 self_token() { return 4; }
void yield() {}
void mutex_wait(const u64*, u64) {}
void mutex_wake(const u64*) {}
void sleep_ms(u32 ms) { helm_host_sleep(ms); }
Satellite* spawn(const char*, EntryFn, void*) { return nullptr; }
bool WaitQueue::wait_until_for(bool (*ready)(void*), void* ctx, u64, const void*) { return ready(ctx); }
u32 WaitQueue::wake_all() { return 0; }

}

namespace clock {

u64 now_ms() { return helm_host_now(); }
u64 uptime_ms() { return helm_host_uptime(); }
bool wall_valid() { return helm_host_now() != 0; }

}

namespace serial {

void writeln(const char* text) { helm_host_note(text); }
void printf(const char* text, ...) { helm_host_note(text); }
void console_write(const char*, u32) {}

}

namespace cornea {

namespace {

constexpr term::Palette THEME = {
    {0x2A3046, 0xF0717B, 0x7ED9A7, 0xE9C46A, 0x6EA8FF, 0xC792EA, 0x66D0D6, 0xC8D0E4, 0x5F6985, 0xFF8F98, 0x9DEBBF, 0xFFD98A, 0x93C0FF, 0xDDB1F7, 0x8FE6EA, 0xFFFFFF},
    0xDDE3F0,
    0x10131F,
};

}

const term::Palette& theme() { return THEME; }
void write(const char* s, u32 n) { helm_host_write(s, n); }
bool scroll_view(i32 rows) { helm_host_roll(rows); return true; }
Metrics metrics() {
    Metrics m{};
    helm_host_size(&m.cols, &m.rows);
    return m;
}

}

namespace input {

bool read_for(Key& out, u64 wait_ms) {
    u32 letter = 0;
    u16 sym = 0;
    u8 held = 0;
    if (!helm_host_key(wait_ms, &letter, &sym, &held)) return false;
    out = Key{letter, static_cast<Sym>(sym), held};
    return true;
}
bool try_read(Key& out) { return read_for(out, 0); }
void read(Key& out) { while (!read_for(out, ~0ull)) {} }
u32 pending() { return helm_host_keys_waiting(); }

}

namespace desk { void register_command() {} }

namespace {

u64 g_disk;
constinit far::Realm g_programs{"apps", ~2ull};

struct Ids {
    u64* id;
    u32 most, count;
};

}

namespace nebula {

u32 disk_generation() { return 1; }
Status disk_snapshot(u64* id) { return far::status_of(sys::moment(g_disk, fileabi::MOMENT_KEEP, 0, id)); }
Status disk_snapshot_delete(u64 id) { return far::status_of(sys::moment(g_disk, fileabi::MOMENT_FORGET, id, nullptr)); }

}

namespace stellar {

u32 snapshot_ids(u64* out, u32 most) {
    Ids ids{out, most, 0};
    (void)far::past.list(far::past.root(), [](const char* name, nebula::Kind, nebula::Node, void* ctx) {
        Ids& all = *static_cast<Ids*>(ctx);
        u64 v = 0;
        if (helm::parse_u64(name, &v) && all.count < all.most) all.id[all.count++] = v;
    }, &ids);
    return ids.count;
}

}

extern "C" usize strlen(const char* s) {
    usize n = 0;
    while (*const_cast<const volatile char*>(s + n)) ++n;
    return n;
}

extern "C" bool helm_core_run(u64 disk, u64 programs, bool only_one) {
    g_disk = disk;
    g_programs.begin(programs, 0);
    if (disk) {
        far::disk.begin(disk, 0);
        far::past.begin(0, disk);
        nebula::Info past;
        if (!nebula::register_realm(&far::disk)) return false;
        if (far::past.info(far::past.root(), &past) == nebula::Status::Ok) (void)nebula::register_realm(&far::past);
    }
    const bool known = nebula::register_realm(nebula::ram_realm()) && nebula::register_realm(&g_programs);
    const lens::Done roots = known ? lens::mint_boot_roots() : lens::Done::fail(lens::Status::Unavailable);
    if (!roots.ok()) {
        serial::writeln(lens::status_name(roots.status()));
        return false;
    }
    helm::undo::begin_names(helm_host_now() + helm_host_uptime());
    helm::Shell* sh = helm::open_shell(only_one);
    if (!sh) return false;
    helm::talk(*sh);
    helm::undo::release(*sh);
    return true;
}
