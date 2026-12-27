#include <begin.hpp>
#include <cosmos/trapabi.hpp>
#include <cosmos/handleabi.hpp>
#include <cosmos/fileabi.hpp>

extern "C" void fuzz_syscall(const u64* in, u64* out);

asm(R"(
.pushsection .text
.globl fuzz_syscall
.type fuzz_syscall,@function
fuzz_syscall:
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    pushq %rsi
    movq %rdi, %r11
    movabsq $0x1111111111111111, %rbx
    movabsq $0x2222222222222222, %rbp
    movabsq $0x3333333333333333, %r12
    movabsq $0x4444444444444444, %r13
    movabsq $0x5555555555555555, %r14
    movabsq $0x6666666666666666, %r15
    movq 0(%r11), %rax
    movq 8(%r11), %rdi
    movq 16(%r11), %rsi
    movq 24(%r11), %rdx
    movq 32(%r11), %r10
    movq 40(%r11), %r8
    movq 48(%r11), %r9
    syscall
    movq (%rsp), %rcx
    movq %rax, 0(%rcx)
    movq %rbx, 8(%rcx)
    movq %rbp, 16(%rcx)
    movq %r12, 24(%rcx)
    movq %r13, 32(%rcx)
    movq %r14, 40(%rcx)
    movq %r15, 48(%rcx)
    movq %rdi, 56(%rcx)
    movq %rsi, 64(%rcx)
    movq %rdx, 72(%rcx)
    movq %r10, 80(%rcx)
    movq %r8, 88(%rcx)
    movq %r9, 96(%rcx)
    addq $8, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret
.size fuzz_syscall, .-fuzz_syscall
.popsection
)");

namespace {

using namespace userabi;

constexpr u64 WINDOW = 0x100000000000ull;
constexpr u64 RACE_X = WINDOW + 0x1000000;
constexpr u64 RACE_Y = WINDOW + 0x1100000;
constexpr u64 EDGE = WINDOW + 0x1200000;
constexpr u64 SWEEP_PAGES = 256;
constexpr u64 THREAD_STACKS = WINDOW + 0x2000000;
constexpr u64 OUT = 0xDEADBEEFCAFEF00Dull;
constexpr i64 ERR_LOWEST = -19;
constexpr u32 SWEEP_CALLS = 6000;
constexpr u32 RACE_CALLS = 1500;
constexpr u32 HANDLE_RACE_CALLS = 2500;
constexpr u32 MAX_REPORTS = 24;
constexpr u64 SWEEP_BUDGET_MS = 6000;
constexpr u64 RACE_BUDGET_MS = 3000;
constexpr u64 PROCESS_WAIT_MS = 10000;
constexpr u32 BUDGET_SWEEP = 1;
constexpr u32 BUDGET_REMAP = 2;
constexpr u32 BUDGET_HANDLES = 4;
constexpr u32 BUDGET_STORM = 8;
constexpr u32 CHAIN_DEPTH = 600;
constexpr u32 STORM_ROUNDS = 40;
constexpr u64 STORM_BUDGET_MS = 6000;
constexpr i64 STORM_STATUS = 77;
constexpr i64 THREAD_SLOTS_STATUS = 78;

constexpr u8 NODE_KIND_FOLDER = 1;
constexpr u64 R_READ = 1;
constexpr u64 R_WRITE = 2;
constexpr u64 R_APPEND = 4;
constexpr u64 R_ENUM = 8;
constexpr u64 R_CREATE = 16;
constexpr u64 R_UNLINK = 32;
constexpr u64 R_DELEGATE = 256;
constexpr u64 R_EXEC = 512;
constexpr u64 R_RENAME = 64;

u64 g_scratch_dir;
u64 g_apps_dir;
u64 g_exit_file;
u64 g_spin_file;
u64 g_p_proc;
bool g_children_in_pool = true;
u64 g_p_vmo;
u64 g_p_chan[4];
u32 g_p_chan_count;

u64 slen(const char* s) {
    u64 n = 0;
    while (s[n]) ++n;
    return n;
}

struct Line {
    char text[221];
    u64 used = 0;

    void add(const char* s) {
        while (*s && used < sizeof(text) - 1) text[used++] = *s++;
    }

    void add(u64 v) {
        char t[20];
        u32 n = 0;
        do {
            t[n++] = static_cast<char>('0' + v % 10);
            v /= 10;
        } while (v);
        while (n && used < sizeof(text) - 1) text[used++] = t[--n];
    }

    void addi(i64 v) {
        if (v < 0) {
            add("-");
            add(static_cast<u64>(-v));
        } else {
            add(static_cast<u64>(v));
        }
    }

    void hex(u64 v) {
        add("0x");
        bool started = false;
        for (int shift = 60; shift >= 0; shift -= 4) {
            u32 d = static_cast<u32>((v >> shift) & 15);
            if (d == 0 && !started && shift != 0) continue;
            started = true;
            if (used < sizeof(text) - 1) text[used++] = static_cast<char>(d < 10 ? '0' + d : 'a' + d - 10);
        }
    }

    const char* c_str() {
        text[used] = 0;
        return text;
    }

    void flush() {
        output::write(text, used);
        used = 0;
    }
};

u64 g_seed = 0x9E3779B97F4A7C15ull;
u64 g_calls;
u64 g_user_seed;
u32 g_budget_hit;
u64 g_register_checks;
u64 g_anomalies;
u64 g_failed_checks;
u8 g_succeeded[SYS_COUNT];

alignas(4096) u8 g_scratch[8192];
alignas(4096) u8 g_stacks[2][8192];

u64 g_pool[24];
u32 g_pool_count;
u64 g_stale[16];
u32 g_stale_count;
u64 g_harvest[192];
u32 g_harvest_count;
u64 g_capacity_pairs;
u64 g_p_dir;
u64 g_p_dir_ro;
u64 g_p_file;
u64 g_p_file_ro;

const char* const g_names[] = {
    "a", "b", "f1", "f2", "d1", "d1/x", "d1/y", "d2/deep/file", "pf", "n0", "..", "../sysfuzz-esc", "a/../..", "/sysfuzz-esc",
    "ram:/sysfuzz-esc", ".", "x/", "//", "a//b", "\001bad", "a b", "a:b", "x\\y", "\377\376", "........", "d1/", "d1/..", "e/../../sysfuzz-esc",
};
constexpr u32 NAME_COUNT = sizeof(g_names) / sizeof(g_names[0]);

volatile u32 g_stop;
volatile u32 g_gate;
volatile u32 g_started;
volatile u32 g_passed;
volatile u32 g_storm_word;
volatile u32 g_quick;
volatile u32 g_clock_stop;
volatile u32 g_clock_backwards;
volatile u32 g_clock_reads;
volatile u64 g_clock_latest;

u64 now_ms() {
    userabi::ClockRecord record{};
    sys::clock(&record);
    return record.uptime_ms;
}

u64 rnd() {
    g_seed ^= g_seed >> 12;
    g_seed ^= g_seed << 25;
    g_seed ^= g_seed >> 27;
    return g_seed * 0x2545F4914F6CDD1Dull;
}

u64 below(u64 n) { return rnd() % n; }

struct Raw {
    i64 value;
    bool registers_kept;
};

Raw raw_call(u64 nr, const u64* a) {
    u64 in[7] = { nr, a[0], a[1], a[2], a[3], a[4], a[5] };
    u64 out[13];
    fuzz_syscall(in, out);
    bool kept = out[1] == 0x1111111111111111ull && out[2] == 0x2222222222222222ull && out[3] == 0x3333333333333333ull &&
                out[4] == 0x4444444444444444ull && out[5] == 0x5555555555555555ull && out[6] == 0x6666666666666666ull &&
                out[7] == a[0] && out[8] == a[1] && out[9] == a[2] && out[10] == a[3] && out[11] == a[4] && out[12] == a[5];
    return { static_cast<i64>(out[0]), kept };
}

void report(const char* why, u64 nr, const u64* a, i64 value) {
    ++g_anomalies;
    if (g_anomalies > MAX_REPORTS) return;
    Line l;
    l.add("[fuzz] ANOMALY ");
    l.add(why);
    l.add(": syscall ");
    l.add(nr);
    l.add(" result ");
    l.addi(value);
    for (u32 i = 0; i < 6; ++i) {
        l.add(i ? " " : " args ");
        l.hex(a[i]);
    }
    l.flush();
}

void check(bool good, const char* what) {
    if (good) return;
    ++g_failed_checks;
    Line l;
    l.add("[fuzz] FAILED: ");
    l.add(what);
    l.flush();
}

bool plausible(u64 nr, i64 value) {
    if (nr >= SYS_COUNT) return value == ERR_NOSYS;
    if (value == ERR_NOSYS) return false;
    return value >= ERR_LOWEST;
}

bool protected_handle(u64 h) { return h != 0 && (h == g_scratch_dir || h == g_apps_dir || h == g_exit_file || h == g_spin_file || h == output::g_out.handle); }

bool creates_handles(u64 nr) {
    return nr == SYS_HANDLE_NARROW || nr == SYS_CHANNEL_CREATE || nr == SYS_CHANNEL_RECV || nr == SYS_VMO_CREATE || nr == SYS_FILE_OPEN ||
           nr == SYS_FILE_CREATE || nr == SYS_PIPE_CREATE || nr == SYS_CORD_CREATE || nr == SYS_PROCESS_CREATE || nr == SYS_DIR_LIST;
}

void keep_handles_visible(u64 nr, u64* a) {
    if (!creates_handles(nr)) return;
    for (u32 k = 0; k < 6; ++k)
        if (a[k] >= WINDOW && a[k] < WINDOW + 0x100000) a[k] = reinterpret_cast<u64>(g_scratch) + 16 * below(32);
}

void keep_protected_out(u64* a) {
    for (u32 k = 0; k < 6; ++k)
        if (protected_handle(a[k])) a[k] = 0x7777777700000003ull;
}

bool in_pool(u64 h) {
    for (u32 i = 0; i < g_pool_count; ++i)
        if (g_pool[i] == h) return true;
    return false;
}

void harvest(const u64* a) {
    for (u32 k = 0; k < 6; ++k) {
        u64 p = a[k];
        if (p < reinterpret_cast<u64>(g_scratch) || p >= reinterpret_cast<u64>(g_scratch) + 4096) continue;
        for (u32 w = 0; w < 6; ++w) {
            u64 value = reinterpret_cast<const u64*>(p)[w];
            if (value == 0 || protected_handle(value) || in_pool(value) || g_harvest_count >= sizeof(g_harvest) / sizeof(g_harvest[0])) continue;
            bool known = false;
            for (u32 i = 0; i < g_harvest_count; ++i) known = known || g_harvest[i] == value;
            if (known) continue;
            if (sys::call(SYS_HANDLE_INFO, value) >= 0) g_harvest[g_harvest_count++] = value;
        }
    }
}

i64 do_call(u64 nr, const u64* a) {
    Raw r = raw_call(nr, a);
    ++g_calls;
    ++g_register_checks;
    if (!r.registers_kept) report("registers not preserved", nr, a, r.value);
    if (!plausible(nr, r.value)) report("result outside the documented range", nr, a, r.value);
    if (r.value >= 0 && nr < SYS_COUNT) g_succeeded[nr] = 1;
    harvest(a);
    return r.value;
}

i64 call6(u64 nr, u64 a, u64 b = 0, u64 c = 0, u64 d = 0, u64 e = 0, u64 f = 0) {
    u64 args[6] = { a, b, c, d, e, f };
    return do_call(nr, args);
}

u64 scratch_at(u64 offset) { return reinterpret_cast<u64>(g_scratch) + offset; }

void close_harvested() {
    for (u32 i = 0; i < g_harvest_count; ++i) sys::handle_close(g_harvest[i]);
    g_harvest_count = 0;
}

void close_pool() {
    for (u32 i = 0; i < g_pool_count; ++i) sys::handle_close(g_pool[i]);
    g_pool_count = 0;
}

void remember_stale(u64 h) { g_stale[g_stale_count++ % (sizeof(g_stale) / sizeof(g_stale[0]))] = h; }

void refresh_pool() {
    for (u32 i = 0; i < g_pool_count; ++i) {
        sys::handle_close(g_pool[i]);
        remember_stale(g_pool[i]);
    }
    g_pool_count = 0;
    u64 pair[2] = {};
    g_p_chan_count = 0;
    for (u32 i = 0; i < 2; ++i) {
        if (call6(SYS_CHANNEL_CREATE, reinterpret_cast<u64>(pair)) == 0) {
            g_pool[g_pool_count++] = pair[0];
            g_pool[g_pool_count++] = pair[1];
            g_p_chan[g_p_chan_count++] = pair[0];
            g_p_chan[g_p_chan_count++] = pair[1];
        }
    }
    u64 vmo = 0;
    g_p_vmo = 0;
    if (sys::vmo_create(2, &vmo) == 0) g_p_vmo = g_pool[g_pool_count++] = vmo;
    u64 pipe[2] = {};
    if (sys::pipe_create(16, pipe) == 0) {
        g_pool[g_pool_count++] = pipe[0];
        g_pool[g_pool_count++] = pipe[1];
    }
    g_p_dir = g_p_dir_ro = g_p_file = g_p_file_ro = g_p_proc = 0;
    if (g_spin_file && g_children_in_pool) {
        u64 ph = 0;
        if (call6(SYS_PROCESS_CREATE, g_spin_file, 0, reinterpret_cast<u64>(&ph), 0) == 0) g_p_proc = g_pool[g_pool_count++] = ph;
    }
    if (g_scratch_dir) {
        u64 h = 0;
        if (call6(SYS_HANDLE_NARROW, g_scratch_dir, 0x3FF, reinterpret_cast<u64>(&h)) == 0) g_p_dir = g_pool[g_pool_count++] = h;
        if (call6(SYS_HANDLE_NARROW, g_scratch_dir, 9, reinterpret_cast<u64>(&h)) == 0) g_p_dir_ro = g_pool[g_pool_count++] = h;
        u64 fh = 0;
        i64 r = call6(SYS_FILE_CREATE, g_scratch_dir, reinterpret_cast<u64>("pf"), 2, 3, 0, reinterpret_cast<u64>(&fh));
        if (r == handleabi::ERR_EXISTS) r = call6(SYS_FILE_OPEN, g_scratch_dir, reinterpret_cast<u64>("pf"), 2, 3, reinterpret_cast<u64>(&fh));
        if (r == 0) {
            g_p_file = g_pool[g_pool_count++] = fh;
            if (call6(SYS_HANDLE_NARROW, fh, 1, reinterpret_cast<u64>(&h)) == 0) g_p_file_ro = g_pool[g_pool_count++] = h;
        }
    }
}

u64 pool_pick() { return g_pool_count ? g_pool[below(g_pool_count)] : 0x7777777700000001ull; }

u64 stale_pick() { return g_stale_count ? g_stale[below(g_stale_count < 16 ? g_stale_count : 16)] : 0x7777777700000002ull; }

u64 pool_chan_pick() { return g_p_chan_count ? g_p_chan[below(g_p_chan_count)] : pool_pick(); }

u64 pool_nonchan_pick() {
    for (u32 attempt = 0; attempt < 12; ++attempt) {
        u64 h = pool_pick();
        bool chan = false;
        for (u32 i = 0; i < g_p_chan_count; ++i) chan = chan || g_p_chan[i] == h;
        if (!chan) return h;
    }
    return g_p_vmo ? g_p_vmo : 0x7777777700000001ull;
}

u64 pool_vmo_pick() { return g_p_vmo ? g_p_vmo : pool_pick(); }

u64 pool_dir_pick() {
    u64 c[2];
    u32 n = 0;
    if (g_p_dir) c[n++] = g_p_dir;
    if (g_p_dir_ro) c[n++] = g_p_dir_ro;
    return n ? c[below(n)] : pool_pick();
}

u64 pool_file_pick() {
    u64 c[3];
    u32 n = 0;
    if (g_p_file) c[n++] = g_p_file;
    if (g_p_file_ro) c[n++] = g_p_file_ro;
    if (g_pool_count) c[n++] = g_pool[below(g_pool_count)];
    return n ? c[below(n)] : pool_pick();
}

u64 name_ptr() { return reinterpret_cast<u64>(g_names[below(NAME_COUNT)]); }

u64 interesting() {
    switch (below(14)) {
    case 0: return 0;
    case 1: return 1;
    case 2: return below(9);
    case 3: return ~0ull;
    case 4: return USER_LIMIT;
    case 5: return USER_LIMIT - 1 - below(4096);
    case 6: return 0xFFFF800000000000ull + below(1ull << 20);
    case 7: return 0x1000 + below(0x3FE) * 0x1000;
    case 8: return pool_pick();
    case 9: return stale_pick();
    case 10: return scratch_at(below(4096));
    case 11: return WINDOW + below(64) * 0x1000 + below(2) * 8;
    case 12: return below(1ull << 22);
    default: return rnd();
    }
}

u64 pick(const u64* values, u32 count) { return values[below(count)]; }

void shape(u64 nr, u64* a) {
    static const u64 pages[] = { 0, 1, 2, 3, 8, 4097, ~0ull };
    static const u64 prots[] = { 1, 3, 5, 7, 0, 2, 4, 0x100000001ull };
    switch (nr) {
    case SYS_DEBUG_WRITE:
        if (a[1] != 0 && a[1] <= DEBUG_WRITE_MAX) a[0] = 8;
        break;
    case SYS_FUTEX_WAIT:
        a[2] = 1 + below(2);
        break;
    case SYS_HANDLE_WAIT:
        a[2] = below(3);
        if (below(2)) a[1] = 1 + below(3);
        if (below(10) < 6) {
            u64* entries = reinterpret_cast<u64*>(g_scratch + 1280);
            u32 count = 1 + static_cast<u32>(below(3));
            for (u32 i = 0; i < count; ++i) {
                entries[2 * i] = pool_pick();
                reinterpret_cast<u32*>(&entries[2 * i + 1])[0] = static_cast<u32>(1 + below(3));
                reinterpret_cast<u32*>(&entries[2 * i + 1])[1] = 0;
            }
            a[0] = scratch_at(1280);
            a[1] = count;
        }
        break;
    case SYS_VMO_SIZE:
        if (below(10) < 7) {
            a[0] = pool_vmo_pick();
            a[1] = scratch_at(8 * below(64));
        }
        break;
    case SYS_CHANNEL_RECV:
        a[5] &= ~1ull;
        if (below(2)) {
            a[0] = pool_chan_pick();
            a[1] = scratch_at(0);
            a[2] = below(300);
            a[3] = scratch_at(512);
            a[4] = below(7);
        }
        break;
    case SYS_CHANNEL_SEND:
        if (below(2)) {
            reinterpret_cast<u64*>(g_scratch + 768)[0] = pool_nonchan_pick();
            reinterpret_cast<u64*>(g_scratch + 768)[1] = pool_nonchan_pick();
            a[0] = pool_chan_pick();
            a[1] = scratch_at(0);
            a[2] = below(8);
            a[3] = scratch_at(768);
            a[4] = below(4);
        } else {
            a[4] = 0;
        }
        break;
    case SYS_VMO_CREATE:
        a[0] = pick(pages, 7);
        if (below(4)) a[1] = 0;
        if (below(2)) a[2] = scratch_at(8 * below(64));
        break;
    case SYS_VM_MAP:
        if (below(10) < 8) {
            a[0] = pool_vmo_pick();
            a[1] = below(2) ? 0 : WINDOW + 0x1000 * below(64);
            a[2] = below(3);
            a[3] = 1 + below(4);
            a[4] = pick(prots, 8);
        }
        break;
    case SYS_VM_UNMAP:
    case SYS_VM_PROTECT:
        if (below(2)) {
            a[0] = WINDOW + 0x1000 * below(64);
            a[1] = 1 + below(4);
            a[2] = pick(prots, 8);
        }
        break;
    case SYS_CHANNEL_CREATE:
    case SYS_PIPE_CREATE:
        if (below(2)) a[nr == SYS_PIPE_CREATE ? 1 : 0] = scratch_at(16 * below(32));
        if (nr == SYS_PIPE_CREATE && below(2)) a[0] = 1 + below(64);
        break;
    case SYS_CORD_CREATE:
        if (below(4)) {
            a[0] = 1 + below(64);
            a[1] = below(9);
            a[2] = scratch_at(16 * below(32));
        }
        break;
    case SYS_CORD_FINISH:
        if (below(4)) {
            a[0] = pool_pick();
            a[1] = below(3);
        }
        break;
    case SYS_FILE_OPEN:
    case SYS_FILE_CREATE:
    case SYS_FILE_UNLINK:
    case SYS_FILE_RENAME:
        if (g_scratch_dir && below(10) < 8) {
            static const u64 rights[] = { 0, 1, 3, 9, 0x7F, 0x17F, 0x3FF, 0x400, 0x200, 2 };
            a[0] = pool_dir_pick();
            a[1] = name_ptr();
            a[2] = below(8) ? slen(reinterpret_cast<const char*>(a[1])) : below(300);
            if (nr == SYS_FILE_OPEN) {
                a[3] = pick(rights, 10);
                a[4] = scratch_at(16 * below(32));
            } else if (nr == SYS_FILE_CREATE) {
                a[3] = pick(rights, 10);
                a[4] = below(3);
                a[5] = scratch_at(16 * below(32));
            } else if (nr == SYS_FILE_UNLINK) {
                a[3] = below(3);
            } else {
                a[3] = name_ptr();
                a[4] = below(8) ? slen(reinterpret_cast<const char*>(a[3])) : below(300);
                a[5] = below(3);
            }
        }
        break;
    case SYS_FILE_READ:
    case SYS_FILE_WRITE:
        if (g_scratch_dir && below(10) < 8) {
            static const u64 offsets[] = { 0, 1, 7, 100, 4096, 5000, 1ull << 20, 1ull << 40, 1ull << 62, ~0ull };
            a[0] = pool_file_pick();
            a[1] = pick(offsets, 10);
            a[2] = scratch_at(2048 + below(512));
            a[3] = below(1300);
        }
        break;
    case SYS_FILE_LINK:
        if (g_scratch_dir && below(10) < 8) {
            a[0] = pool_dir_pick();
            a[1] = name_ptr();
            a[2] = below(8) ? slen(reinterpret_cast<const char*>(a[1])) : below(300);
            a[3] = name_ptr();
            a[4] = below(8) ? slen(reinterpret_cast<const char*>(a[3])) : below(300);
        }
        break;
    case SYS_MOMENT:
        if (g_scratch_dir && below(10) < 8) {
            a[0] = pool_dir_pick();
            a[1] = below(4);
            a[2] = below(3) ? 0 : below(100);
            a[3] = scratch_at(1024 + 8 * below(16));
        }
        break;
    case SYS_FILE_IDENTITY:
    case SYS_FILE_STAT:
        if (below(10) < 8) {
            a[0] = pool_file_pick();
            a[1] = scratch_at(1024 + 8 * below(16));
        }
        break;
    case SYS_FILE_SET_TIME:
        if (g_scratch_dir && below(10) < 8) {
            static const u64 times[] = { 0, 1, 1000000000000ull, fileabi::MAX_TIME_MS, fileabi::MAX_TIME_MS + 1, 1ull << 63, ~0ull };
            a[0] = pool_file_pick();
            a[1] = pick(times, 7);
        }
        break;
    case SYS_FILE_RESIZE:
        if (g_scratch_dir && below(10) < 8) {
            static const u64 sizes[] = { 0, 1, 100, 4096, 65536, 1ull << 20, 1ull << 40, ~0ull };
            a[0] = pool_file_pick();
            a[1] = pick(sizes, 8);
        }
        break;
    case SYS_PROCESS_CREATE:
        if (g_spin_file && below(10) < 6) {
            a[0] = below(2) ? g_exit_file : pool_pick();
            a[1] = 0;
            a[2] = scratch_at(16 * below(32));
            a[3] = below(4) == 0 ? below(3) : 0;
        }
        break;
    case SYS_PROCESS_STATUS:
    case SYS_PROCESS_USAGE:
    case SYS_PROCESS_KILL:
        if (g_p_proc && below(10) < 7) {
            a[0] = g_p_proc;
            a[1] = scratch_at(1024 + 8 * below(16));
        }
        break;
    case SYS_DIR_LIST:
        if (g_scratch_dir && below(10) < 8) {
            a[0] = pool_dir_pick();
            a[1] = scratch_at(1536 + 8 * below(16));
        }
        break;
    case SYS_DIR_ENTRY:
        if (g_scratch_dir && below(10) < 8) {
            a[0] = pool_dir_pick();
            a[1] = below(24);
            a[2] = scratch_at(1536 + 8 * below(16));
        }
        break;
    case SYS_TRAP_HOST:
        a[3] = below(4) == 0 ? 0 : a[3] | 4;
        break;
    case SYS_TRAP_RETURN: {
        static const u64 bad[] = { 0, 8, USER_LIMIT - 8, 0xFFFF800000001000ull, ~0ull };
        trapabi::Record* record = reinterpret_cast<trapabi::Record*>(g_scratch + 2048);
        record->rip = below(2) ? 0 : USER_LIMIT + below(1ull << 40);
        a[0] = below(2) ? pick(bad, 5) : reinterpret_cast<u64>(record);
        break;
    }
    default:
        break;
    }
}

bool sweepable(u64 nr) { return nr != SYS_EXIT && nr != SYS_THREAD_EXIT && nr != SYS_THREAD_CREATE; }

void sweep() {
    refresh_pool();
    u64 started = now_ms();
    for (u32 i = 0; i < SWEEP_CALLS; ++i) {
        if (i % 64 == 0 && now_ms() - started > SWEEP_BUDGET_MS) {
            g_budget_hit |= BUDGET_SWEEP;
            break;
        }
        if (i % 100 == 0) {
            close_harvested();
            refresh_pool();
        }
        u64 nr = below(40) == 0 ? SYS_COUNT + below(1000) : below(SYS_COUNT);
        if (nr < SYS_COUNT && !sweepable(nr)) continue;
        u64 a[6];
        for (u32 k = 0; k < 6; ++k) a[k] = interesting();
        shape(nr, a);
        keep_protected_out(a);
        keep_handles_visible(nr, a);
        do_call(nr, a);
    }
    close_harvested();
    close_pool();
    for (u64 page = 0; page < SWEEP_PAGES; ++page) sys::vm_unmap(WINDOW + page * 0x1000, 1);
}

u64 capacity_pairs() {
    u64 pairs[80][2];
    u64 n = 0;
    while (n < 80) {
        i64 r = sys::call(SYS_CHANNEL_CREATE, reinterpret_cast<u64>(pairs[n]));
        if (r != 0) {
            check(r == ERR_LIMIT, "a full handle table must report the limit error");
            break;
        }
        ++n;
    }
    for (u64 i = 0; i < n; ++i) {
        sys::handle_close(pairs[i][0]);
        sys::handle_close(pairs[i][1]);
    }
    return n;
}

void edges() {
    static const u64 beyond[] = { SYS_COUNT, SYS_COUNT + 1, 1000, 0xFFFFFFFFull, 1ull << 32, 1ull << 63, ~0ull };
    for (u64 nr : beyond) check(call6(nr, 1, 2, 3, 4, 5, 6) == ERR_NOSYS, "a call number past the table must report no such call");
    check(call6(SYS_THREAD_CREATE, 0, STACK_TOP) == ERR_INVAL, "thread_create with a null entry must be refused");
    check(call6(SYS_THREAD_CREATE, CODE_BASE, 0) == ERR_INVAL, "thread_create with a null stack must be refused");
    check(call6(SYS_THREAD_CREATE, USER_LIMIT, STACK_TOP) == ERR_INVAL, "thread_create with a kernel-half entry must be refused");
    check(call6(SYS_THREAD_CREATE, CODE_BASE, USER_LIMIT) == ERR_INVAL, "thread_create with a stack at the user limit must be refused");
    check(call6(SYS_THREAD_CREATE, ~0ull, ~0ull) == ERR_INVAL, "thread_create with all-ones arguments must be refused");
    check(call6(SYS_THREAD_JOIN, 0) == ERR_INVAL, "thread_join of id zero must be refused");
    check(call6(SYS_THREAD_JOIN, 1ull << 32) == ERR_INVAL, "thread_join of an id above 32 bits must be refused");
    check(call6(SYS_THREAD_JOIN, static_cast<u64>(sys::gettid())) == ERR_INVAL, "a thread must not be able to join itself");
    check(call6(SYS_SET_GS_BASE, USER_LIMIT) == ERR_INVAL, "a GS base in the canonical hole must be refused");
    check(call6(SYS_SET_FS_BASE, ~0ull) == ERR_INVAL, "an FS base in the kernel half must be refused");

    static volatile u32 word = 5;
    u64 address = reinterpret_cast<u64>(&word);
    check(call6(SYS_FUTEX_WAIT, address, 6, 5) == handleabi::ERR_AGAIN, "futex_wait on a word that differs must return at once");
    check(call6(SYS_FUTEX_WAIT, address + 1, 5, 5) == ERR_INVAL, "futex_wait on an unaligned address must be refused");
    check(call6(SYS_FUTEX_WAIT, 0, 0, 5) == ERR_INVAL, "futex_wait on null must be refused");
    check(call6(SYS_FUTEX_WAIT, USER_LIMIT - 4, 0, 5) == ERR_INVAL || call6(SYS_FUTEX_WAIT, USER_LIMIT - 4, 0, 5) == ERR_FAULT,
          "futex_wait at the very top of user space must not wait");
    check(call6(SYS_FUTEX_WAIT, address, 5, 2) == handleabi::ERR_TIMEDOUT, "futex_wait with nobody waking must time out");
    check(call6(SYS_FUTEX_WAKE, address, 0) == 0, "futex_wake of zero waiters must return zero");
}

bool page_is(const u8* p, u64 n, u8 value) {
    for (u64 i = 0; i < n; ++i)
        if (p[i] != value) return false;
    return true;
}

void close_words(const u64* words, u64 count) {
    for (u64 i = 0; i < count; ++i)
        if (words[i] != 0 && sys::call(SYS_HANDLE_INFO, words[i]) >= 0) sys::handle_close(words[i]);
}

void straddle(const char* name, u64 nr, u64 size, u64 a0, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5) {
    u8* page = reinterpret_cast<u8*>(EDGE);
    for (u64 i = 0; i < 4096; ++i) page[i] = 0xAB;
    u64 split = size / 2;
    u64 bad = EDGE + 4096 - split;
    u64 args[6] = { a0, a1, a2, a3, a4, a5 };
    u64 good[6] = { a0, a1, a2, a3, a4, a5 };
    for (u32 i = 0; i < 6; ++i) {
        if (args[i] == OUT) args[i] = bad;
        if (good[i] == OUT) good[i] = EDGE;
    }
    i64 r = do_call(nr, args);
    Line l;
    l.add("an output buffer that runs into an unmapped page must fail with nothing written: ");
    l.add(name);
    check(r == ERR_FAULT && page_is(page + 4096 - split, split, 0xAB), l.c_str());
    for (u64 i = 0; i < 4096; ++i) page[i] = 0xAB;
    do_call(nr, good);
    Line c;
    c.add("the same call on a fully mapped buffer must write to it: ");
    c.add(name);
    check(!page_is(page, size, 0xAB), c.c_str());
    close_words(reinterpret_cast<const u64*>(page), size / 8 < 6 ? size / 8 : 6);
}

void atomic_copy() {
    u64 vmo = 0;
    check(sys::vmo_create(1, &vmo) == 0, "a memory object can be created for the edge buffer");
    check(sys::vm_map(vmo, EDGE, 0, 1, 3) == static_cast<i64>(EDGE), "the edge buffer maps at its fixed address");
    check(sys::vm_map(vmo, 0x10000, 0, 1, 3) == ERR_INVAL && sys::vm_map(vmo, 0x10000000, 0, 1, 3) == ERR_INVAL, "a program at the usual address cannot map low memory");
    check(sys::vm_unmap(EDGE + 4096, 1) == handleabi::ERR_NOTMAPPED, "the page after the edge buffer is unmapped");
    u64 ch[2] = {};
    check(sys::call(SYS_CHANNEL_CREATE, reinterpret_cast<u64>(ch)) == 0, "a channel exists for the edge tests");
    straddle("channel_create", SYS_CHANNEL_CREATE, 16, OUT, 0, 0, 0, 0, 0);
    straddle("vmo_create", SYS_VMO_CREATE, 8, 1, 0, OUT, 0, 0, 0);
    straddle("handle_narrow", SYS_HANDLE_NARROW, 8, ch[0], 0xFFFF, OUT, 0, 0, 0);
    straddle("pipe_create", SYS_PIPE_CREATE, 16, 16, OUT, 0, 0, 0, 0);
    straddle("cord_create", SYS_CORD_CREATE, 16, 16, 0, OUT, 0, 0, 0);
    straddle("clock", SYS_CLOCK, 32, OUT, 0, 0, 0, 0, 0);
    straddle("file_stat", SYS_FILE_STAT, 32, ch[0], OUT, 0, 0, 0, 0);
    straddle("file_identity", SYS_FILE_IDENTITY, 16, ch[0], OUT, 0, 0, 0, 0);
    straddle("moment", SYS_MOMENT, 8, ch[0], 0, 0, OUT, 0, 0);
    straddle("dir_entry", SYS_DIR_ENTRY, 280, ch[0], 0, OUT, 0, 0, 0);
    straddle("dir_list", SYS_DIR_LIST, 8, ch[0], OUT, 0, 0, 0, 0);
    straddle("process_status", SYS_PROCESS_STATUS, 8, ch[0], OUT, 0, 0, 0, 0);
    straddle("process_usage", SYS_PROCESS_USAGE, 32, 0, OUT, 0, 0, 0, 0);
    straddle("channel_recv", SYS_CHANNEL_RECV, 16, ch[0], OUT, 16, 0, 0, 0);
    sys::handle_close(ch[0]);
    sys::handle_close(ch[1]);
    sys::vm_unmap(EDGE, 1);
    sys::handle_close(vmo);
}

void bad_pointer_leaks() {
    const u64 bad[] = { 0, 8, 0x400000 + 0x10, USER_LIMIT - 8, 0xFFFF800000001000ull, ~0ull };
    for (u32 i = 0; i < 1500; ++i) {
        u64 p = bad[i % 6];
        call6(SYS_CHANNEL_CREATE, p);
        call6(SYS_VMO_CREATE, 1, 0, p);
        call6(SYS_PIPE_CREATE, 16, p);
        call6(SYS_CORD_CREATE, 16, 0, p);
        call6(SYS_HANDLE_NARROW, pool_pick(), 0xFFFF, p);
    }
    check(capacity_pairs() == g_capacity_pairs, "bad output pointers must not leak handle slots");
}

void remapper(u64 vmo) {
    while (!__atomic_load_n(&g_stop, __ATOMIC_ACQUIRE)) {
        sys::vm_map(vmo, RACE_X, 0, 1, 3);
        sys::yield();
        sys::vm_unmap(RACE_X, 1);
        sys::yield();
    }
    sys::thread_exit(0);
}

void race_remap() {
    u64 vmo = 0;
    check(sys::vmo_create(1, &vmo) == 0, "a memory object can be created for the remap race");
    check(sys::vm_map(vmo, RACE_Y, 0, 1, 3) == static_cast<i64>(RACE_Y), "the stable view maps");
    volatile u64* stable = reinterpret_cast<volatile u64*>(RACE_Y);
    __atomic_store_n(&g_stop, 0u, __ATOMIC_RELEASE);
    i64 tid = sys::thread_create(reinterpret_cast<void (*)(u64)>(&remapper), reinterpret_cast<u64>(g_stacks[0]) + 8192 - 8, vmo);
    check(tid > 0, "the remapping thread starts");
    u64 wrote = 0;
    u64 refused = 0;
    u64 atomic_bad = 0;
    u64 leaked_bad = 0;
    g_children_in_pool = false;
    refresh_pool();
    u64 started = now_ms();
    u32 iterations = 0;
    for (u32 i = 0; i < RACE_CALLS; ++i) {
        if (i % 16 == 0 && now_ms() - started > RACE_BUDGET_MS) {
            g_budget_hit |= BUDGET_REMAP;
            break;
        }
        ++iterations;
        u64 off = 16 * (i % 64);
        for (u32 w = 0; w < 4; ++w) stable[off / 8 + w] = 0;
        i64 r = call6(SYS_CHANNEL_CREATE, RACE_X + off);
        if (r == 0) {
            ++wrote;
            u64 pair[2] = { stable[off / 8], stable[off / 8 + 1] };
            if (pair[0] == 0 || pair[1] == 0 || sys::handle_close(pair[0]) != 0 || sys::handle_close(pair[1]) != 0) ++leaked_bad;
        } else if (r == ERR_FAULT) {
            ++refused;
            if (stable[off / 8] != 0 || stable[off / 8 + 1] != 0) ++atomic_bad;
        } else {
            ++leaked_bad;
        }
        stable[off / 8] = 0;
        r = call6(SYS_VMO_CREATE, 1, 0, RACE_X + off + 8);
        if (r == 0) {
            u64 h = stable[off / 8 + 1];
            if (h == 0 || sys::handle_close(h) != 0) ++leaked_bad;
        } else if (r != ERR_FAULT) {
            ++leaked_bad;
        }
        stable[off / 8 + 1] = 0;
        r = call6(SYS_HANDLE_NARROW, g_pool[0], 0x3, RACE_X + off + 8);
        if (r == 0) {
            u64 h = stable[off / 8 + 1];
            if (h == 0 || sys::handle_close(h) != 0) ++leaked_bad;
        } else if (r == ERR_FAULT) {
            if (stable[off / 8 + 1] != 0) ++atomic_bad;
        } else {
            ++leaked_bad;
        }
        call6(SYS_CLOCK, RACE_X + off);
        call6(SYS_FILE_STAT, pool_pick(), RACE_X + off);
        sys::yield();
    }
    close_pool();
    g_children_in_pool = true;
    __atomic_store_n(&g_stop, 1u, __ATOMIC_RELEASE);
    check(sys::thread_join(static_cast<u64>(tid)) == 0, "the remapping thread ends normally");
    sys::vm_unmap(RACE_Y, 1);
    sys::handle_close(vmo);
    check(leaked_bad == 0, "a copy racing an unmap must either succeed with usable handles or fail with an error");
    check(atomic_bad == 0, "a copy racing an unmap that fails must have written nothing");
    check(capacity_pairs() == g_capacity_pairs, "copies racing unmaps must not leak handle slots");
    Line l;
    l.add("[fuzz] remap race: ");
    l.add(static_cast<u64>(iterations));
    l.add(" rounds, ");
    l.add(wrote);
    l.add(" channel_create calls wrote their result, ");
    l.add(refused);
    l.add(" were refused");
    l.flush();
}

volatile u64 g_shared[6];

void churner(u64) {
    for (u32 i = 0; i < HANDLE_RACE_CALLS && !__atomic_load_n(&g_stop, __ATOMIC_ACQUIRE); ++i) {
        u32 slot = i % 6;
        u64 old = __atomic_load_n(&g_shared[slot], __ATOMIC_ACQUIRE);
        sys::handle_close(old);
        u64 pair[2] = {};
        if (sys::call(SYS_CHANNEL_CREATE, reinterpret_cast<u64>(pair)) == 0) {
            __atomic_store_n(&g_shared[slot], pair[0], __ATOMIC_RELEASE);
            sys::handle_close(pair[1]);
        } else {
            __atomic_store_n(&g_shared[slot], 0, __ATOMIC_RELEASE);
        }
    }
    sys::thread_exit(0);
}

void race_handles() {
    __atomic_store_n(&g_stop, 0u, __ATOMIC_RELEASE);
    for (u32 i = 0; i < 6; ++i) g_shared[i] = 0;
    i64 tid = sys::thread_create(reinterpret_cast<void (*)(u64)>(&churner), reinterpret_cast<u64>(g_stacks[1]) + 8192 - 8, 0);
    check(tid > 0, "the handle churn thread starts");
    u64 handle_started = now_ms();
    for (u32 i = 0; i < HANDLE_RACE_CALLS; ++i) {
        if (i % 16 == 0 && now_ms() - handle_started > RACE_BUDGET_MS) {
            g_budget_hit |= BUDGET_HANDLES;
            break;
        }
        u64 h = __atomic_load_n(&g_shared[below(6)], __ATOMIC_ACQUIRE);
        u64 other = __atomic_load_n(&g_shared[below(6)], __ATOMIC_ACQUIRE);
        reinterpret_cast<u64*>(g_scratch + 768)[0] = other;
        switch (below(6)) {
        case 0: call6(SYS_HANDLE_INFO, h); break;
        case 1: call6(SYS_HANDLE_NARROW, h, 0x3, scratch_at(0)); break;
        case 2: call6(SYS_CHANNEL_SEND, h, scratch_at(16), 4, scratch_at(768), 1); break;
        case 3: call6(SYS_CHANNEL_RECV, h, scratch_at(64), 64, scratch_at(512), 4, 0); break;
        case 4: {
            u32 entry[4] = { static_cast<u32>(h), static_cast<u32>(h >> 32), 1, 0 };
            __builtin_memcpy(g_scratch + 1024, entry, sizeof(entry));
            call6(SYS_HANDLE_WAIT, scratch_at(1024), 1, 1);
            break;
        }
        default: call6(SYS_HANDLE_CLOSE, h); break;
        }
        close_harvested();
    }
    __atomic_store_n(&g_stop, 1u, __ATOMIC_RELEASE);
    check(sys::thread_join(static_cast<u64>(tid)) == 0, "the handle churn thread ends normally");
    for (u32 i = 0; i < 6; ++i) sys::handle_close(g_shared[i]);
    close_harvested();
    check(capacity_pairs() == g_capacity_pairs, "handles used while another thread closes them must not leak slots");
}


i64 f_open(u64 dir, const char* name, u64 rights, u64* out) {
    return call6(SYS_FILE_OPEN, dir, reinterpret_cast<u64>(name), slen(name), rights, reinterpret_cast<u64>(out));
}

i64 f_create(u64 dir, const char* name, u64 rights, u64 flags, u64* out) {
    return call6(SYS_FILE_CREATE, dir, reinterpret_cast<u64>(name), slen(name), rights, flags, reinterpret_cast<u64>(out));
}

i64 f_unlink(u64 dir, const char* name, u64 flags) { return call6(SYS_FILE_UNLINK, dir, reinterpret_cast<u64>(name), slen(name), flags); }

i64 f_rename(u64 dir, const char* from, const char* to, u64 flags) {
    return call6(SYS_FILE_RENAME, dir, reinterpret_cast<u64>(from), slen(from), reinterpret_cast<u64>(to), slen(to), flags);
}

i64 f_write(u64 h, u64 offset, const void* data, u64 n) { return call6(SYS_FILE_WRITE, h, offset, reinterpret_cast<u64>(data), n); }

i64 f_read(u64 h, u64 offset, void* data, u64 n) { return call6(SYS_FILE_READ, h, offset, reinterpret_cast<u64>(data), n); }

i64 f_stat(u64 h, fileabi::Stat* st) { return call6(SYS_FILE_STAT, h, reinterpret_cast<u64>(st)); }

i64 f_time(u64 h, u64 ms) { return call6(SYS_FILE_SET_TIME, h, ms); }
i64 f_link(u64 dir, const char* from, const char* to) { return call6(SYS_FILE_LINK, dir, reinterpret_cast<u64>(from), slen(from), reinterpret_cast<u64>(to), slen(to)); }
i64 f_identity(u64 h, fileabi::Identity* id) { return call6(SYS_FILE_IDENTITY, h, reinterpret_cast<u64>(id)); }
i64 f_resize(u64 h, u64 size) { return call6(SYS_FILE_RESIZE, h, size); }

i64 d_entry(u64 dir, u64 index, fileabi::DirEntry* e) { return call6(SYS_DIR_ENTRY, dir, index, reinterpret_cast<u64>(e)); }

void wipe(u64 dir, u32 depth) {
    for (u32 round = 0; round < 256; ++round) {
        fileabi::DirEntry e;
        if (d_entry(dir, 0, &e) != 0) return;
        bool is_dir = e.kind == fileabi::KIND_DIRECTORY;
        if (is_dir && depth < 6) {
            u64 sub = 0;
            if (f_open(dir, e.name, 0x17F, &sub) == 0) {
                wipe(sub, depth + 1);
                sys::handle_close(sub);
            }
        }
        if (f_unlink(dir, e.name, is_dir ? 1 : 0) != 0) return;
    }
}

bool same_bytes(const u8* a, const u8* b, u64 n) {
    for (u64 i = 0; i < n; ++i)
        if (a[i] != b[i]) return false;
    return true;
}

void files_model() {
    u64 D = g_scratch_dir;
    wipe(D, 0);
    fileabi::DirEntry entry;
    check(d_entry(D, 0, &entry) == fileabi::DIR_END, "the scratch directory starts empty");

    u8 pattern[1024];
    u8 back[1024];
    for (u32 i = 0; i < sizeof(pattern); ++i) pattern[i] = static_cast<u8>(i * 7 + 3);

    u64 f = 0;
    check(f_create(D, "f1", R_READ | R_WRITE, 0, &f) == 0 && f != 0, "a file can be created in the scratch directory");
    u64 dup = 0;
    check(f_create(D, "f1", R_READ | R_WRITE, 0, &dup) == handleabi::ERR_EXISTS && dup == 0, "creating a name that exists must say so and give no handle");
    check(f_write(f, 0, pattern, 700) == 700, "a write of 700 bytes reports 700");
    fileabi::Stat st;
    check(f_stat(f, &st) == 0 && st.kind == fileabi::KIND_FILE && st.size == 700, "stat reports a file of 700 bytes");
    for (u32 i = 0; i < sizeof(back); ++i) back[i] = 0;
    check(f_read(f, 0, back, 1024) == 700 && same_bytes(back, pattern, 700), "the 700 bytes read back are the ones written");
    check(f_read(f, 700, back, 64) == 0, "a read at the end of the file returns zero");
    check(f_read(f, 300, back, 1000) == 400 && same_bytes(back, pattern + 300, 400), "a read from the middle returns the rest");
    check(f_write(f, 700, pattern, 100) == 100, "a write at the end extends the file");
    check(f_stat(f, &st) == 0 && st.size == 800, "the file grew to 800 bytes");
    check(f_resize(f, 100) == 0 && f_stat(f, &st) == 0 && st.size == 100, "shrinking a file sets its size");
    check(f_read(f, 0, back, 1024) == 100 && same_bytes(back, pattern, 100), "the bytes that stay after a shrink are unchanged");
    check(f_resize(f, 0) == 0 && f_stat(f, &st) == 0 && st.size == 0, "a file can be emptied");
    check(f_resize(f, 1ull << 40) < 0, "a resize to a terabyte must be refused");
    check(f_write(f, 1ull << 62, pattern, 1) < 0, "a write at an offset of 2^62 must be refused");
    i64 far_read = f_read(f, 1ull << 62, back, 1);
    check(far_read == 0 || far_read < 0, "a read at an offset of 2^62 must return zero or an error");
    i64 past = f_write(f, 4096, pattern, 8);
    check(past < 0 || (past == 8 && f_stat(f, &st) == 0 && st.size == 4104), "a write past the end either fails or leaves the file exactly that long");
    f_resize(f, 0);

    fileabi::Stat fresh{};
    check(f_time(f, 1234567890123ull) == 0 && f_stat(f, &st) == 0 && st.mtime_ms == 1234567890123ull, "the modification time of an open file can be set");
    check(f_write(f, 0, pattern, 1) == 1 && f_stat(f, &fresh) == 0 && fresh.mtime_ms != 1234567890123ull, "a write after that replaces the time that was set");
    check(f_time(f, fileabi::MAX_TIME_MS) == 0 && f_stat(f, &st) == 0 && st.mtime_ms == fileabi::MAX_TIME_MS, "the last moment of the year 9999 is a time a file can have");
    check(f_time(f, fileabi::MAX_TIME_MS + 1) == ERR_INVAL && f_time(f, ~0ull - 1) == ERR_INVAL && f_stat(f, &st) == 0 && st.mtime_ms == fileabi::MAX_TIME_MS, "a later time is refused and changes nothing");
    check(f_time(f, 5000) == 0, "a time can be set again");

    u64 ro = 0;
    check(f_open(D, "f1", R_READ, &ro) == 0 && ro != 0, "a file can be opened read-only");
    check(f_write(ro, 0, pattern, 4) == handleabi::ERR_DENIED, "a write through a read-only handle must be denied");
    check(f_resize(ro, 10) == handleabi::ERR_DENIED, "a resize through a read-only handle must be denied");
    check(f_time(ro, 77) == handleabi::ERR_DENIED, "a time set through a read-only handle must be denied");
    sys::handle_close(f);
    check(f_stat(ro, &st) == 0 && st.mtime_ms == 5000 && st.size == 1, "a time set on an open file is kept with its data when the file is closed");
    sys::handle_close(ro);
    check(f_open(D, "f1", R_READ | R_WRITE, &f) == 0 && f_time(f, 6000) == 0 && f_stat(f, &st) == 0 && st.mtime_ms == 6000, "a time can be set on a file nobody writes to");
    check(f_time(f, fileabi::TIME_NOW) == 0 && f_stat(f, &st) == 0 && st.mtime_ms != 6000 && st.mtime_ms + 60000 >= fresh.mtime_ms, "all ones sets the present time");
    sys::handle_close(f);
    check(f_time(D, 7000) == 0 && f_stat(D, &st) == 0 && st.mtime_ms == 7000, "a directory has a time that can be set");

    u64 narrowed = 0;
    check(call6(SYS_HANDLE_NARROW, D, R_READ | R_ENUM, reinterpret_cast<u64>(&narrowed)) == 0, "the scratch directory can be narrowed");
    u64 junk = 0;
    check(f_open(narrowed, "f1", R_WRITE, &junk) == handleabi::ERR_DENIED, "a file cannot be opened with rights the directory lacks");
    check(f_create(narrowed, "zz", R_READ, 0, &junk) == handleabi::ERR_DENIED, "a directory without the create right cannot create");
    check(f_unlink(narrowed, "f1", 0) == handleabi::ERR_DENIED, "a directory without the unlink right cannot unlink");
    check(f_rename(narrowed, "f1", "f9", 0) == handleabi::ERR_DENIED, "a directory without the rename right cannot rename");
    check(f_open(narrowed, "f1", R_READ, &junk) == 0, "a narrowed directory still opens files for reading");
    sys::handle_close(junk);
    sys::handle_close(narrowed);

    fileabi::Identity one{}, two{};
    check(f_open(D, "f1", R_READ, &junk) == 0 && f_identity(junk, &one) == 0 && f_identity(D, &two) == 0 && one.star != two.star, "different things have different identities");
    u64 again = 0;
    check(f_open(D, "f1", R_READ, &again) == 0 && f_identity(again, &two) == 0 && one.star == two.star && one.scope == two.scope, "two handles to one file have one identity");
    sys::handle_close(again);
    sys::handle_close(junk);
    check(d_entry(D, 0, &entry) == 0 && entry.star == one.star, "a listing tells the same identity as the handle");
    check(f_link(D, "f1", "f2") == ERR_INVAL && f_open(D, "f2", R_READ, &junk) == fileabi::ERR_NOTFOUND, "memory gives a file one name only");
    check(f_link(D, "nothing", "f2") == fileabi::ERR_NOTFOUND && f_link(D, "f1", "f1") == handleabi::ERR_EXISTS && f_link(0, "f1", "f2") == handleabi::ERR_BADHANDLE, "a second name needs a file, a free name and a folder");
    check(f_identity(0, &one) == handleabi::ERR_BADHANDLE, "nothing has no identity");
    u64 moment = 0;
    check(sys::moment(D, fileabi::MOMENT_KEEP, 0, &moment) == handleabi::ERR_DENIED && sys::moment(D, fileabi::MOMENT_LOOK, 0, &moment) == handleabi::ERR_DENIED && sys::moment(D, fileabi::MOMENT_FORGET, 1, nullptr) == handleabi::ERR_DENIED && moment == 0, "a folder without the right to freeze keeps, shows and forgets no moment");
    check(sys::moment(0, fileabi::MOMENT_KEEP, 0, &moment) == handleabi::ERR_BADHANDLE && sys::moment(D, 3, 0, &moment) == ERR_INVAL && sys::moment(D, fileabi::MOMENT_KEEP, 5, &moment) == ERR_INVAL, "a moment needs a disk, a known wish and no number to keep one");

    u64 log = 0, twin = 0, adder = 0;
    char joined[8] = {};
    check(f_create(D, "log", R_READ | R_WRITE | R_APPEND, 0, &log) == 0 && call6(SYS_HANDLE_NARROW, log, R_READ | R_WRITE | R_APPEND, reinterpret_cast<u64>(&twin)) == 0 && call6(SYS_HANDLE_NARROW, log, R_APPEND, reinterpret_cast<u64>(&adder)) == 0,
          "a file handle can be duplicated");
    check(f_write(log, 0, "ab", 2) == 2 && f_write(twin, fileabi::AT_END, "cd", 2) == 2 && f_write(adder, fileabi::AT_END, "ef", 2) == 2 && f_write(log, fileabi::AT_END, "g", 1) == 1, "duplicates of a file handle write to one open file, and an all-ones offset writes at its end");
    check(f_write(adder, 0, "x", 1) == handleabi::ERR_DENIED && f_write(adder, 6, "x", 1) == handleabi::ERR_DENIED, "a handle that may only append cannot choose an offset");
    check(call6(SYS_FILE_READ, twin, 0, reinterpret_cast<u64>(joined), 8) == 7 && same_bytes(reinterpret_cast<const u8*>(joined), reinterpret_cast<const u8*>("abcdefg"), 7), "every duplicate reads what the others wrote");
    sys::handle_close(log);
    sys::handle_close(adder);
    check(f_write(twin, 0, "A", 1) == 1, "a duplicate outlives the handle it was made from");
    sys::handle_close(twin);
    check(f_unlink(D, "log", 0) == 0, "the shared file can be unlinked");

    check(f_create(D, "d1", 0, fileabi::CREATE_DIRECTORY, &junk) == 0, "a directory can be created");
    u64 inner = 0;
    check(f_create(D, "d1/x", R_READ | R_WRITE, 0, &inner) == 0, "a file can be created inside it");
    sys::handle_close(inner);
    check(f_unlink(D, "d1", 0) == fileabi::ERR_WRONGTYPE, "unlinking a directory as a file must be refused");
    check(f_unlink(D, "d1/x", fileabi::UNLINK_DIRECTORY) == fileabi::ERR_WRONGTYPE, "unlinking a file as a directory must be refused");
    check(f_unlink(D, "d1", fileabi::UNLINK_DIRECTORY) == fileabi::ERR_NOTEMPTY, "unlinking a directory that is not empty must say so");
    check(f_unlink(D, "d1/x", 0) == 0, "a file inside a directory can be unlinked");
    check(f_unlink(D, "d1", fileabi::UNLINK_DIRECTORY) == 0, "an empty directory can be unlinked");
    check(f_open(D, "d1", R_READ, &junk) == fileabi::ERR_NOTFOUND, "a removed directory is not found");
    check(f_open(D, "nope", R_READ, &junk) == fileabi::ERR_NOTFOUND, "a name that was never made is not found");

    u64 g = 0;
    check(f_rename(D, "f1", "f2", 0) == 0, "a file can be renamed");
    check(f_open(D, "f1", R_READ, &junk) == fileabi::ERR_NOTFOUND, "the old name is gone after a rename");
    check(f_create(D, "f3", R_READ, 0, &g) == 0, "a second file can be created");
    sys::handle_close(g);
    check(f_rename(D, "f2", "f3", 0) == handleabi::ERR_EXISTS, "a rename onto an existing name must say so");
    check(f_rename(D, "f2", "f3", fileabi::RENAME_REPLACE) == 0, "a rename with replace overwrites");
    check(f_open(D, "f2", R_READ, &junk) == fileabi::ERR_NOTFOUND, "the replaced source is gone");
    u64 w = 0;
    const char late[] = "late";
    check(f_open(D, "f3", R_READ | R_WRITE, &w) == 0 && sys::file_write(w, 0, late, 0) == 0 && f_rename(D, "f3", "f5", fileabi::RENAME_UNWRITTEN) == fileabi::ERR_BUSY,
          "a rename that asks for a file nobody writes is refused while one does");
    check(f_rename(D, "f3", "f5", 0) == 0 && sys::file_write(w, 0, late, 4) == 4 && sys::handle_close(w) == 0, "without that flag the file moves and its writer goes on");
    char moved[8] = {};
    check(f_open(D, "f5", R_READ, &w) == 0 && sys::file_read(w, 0, moved, sizeof(moved)) >= 4 && moved[0] == 'l' && moved[3] == 'e' && sys::handle_close(w) == 0, "and the data is found under the new name");
    check(f_rename(D, "f5", "f3", fileabi::RENAME_UNWRITTEN) == 0, "a file nobody writes moves with the flag");
    check(f_rename(D, "missing", "f4", 0) == fileabi::ERR_NOTFOUND, "renaming something that is not there must say so");
    wipe(D, 0);

    static const char* const escapes[] = { "..", "../sysfuzz-esc", "a/../../sysfuzz-esc", "/sysfuzz-esc", "ram:/sysfuzz-esc", "./../sysfuzz-esc", "x/..", "sub/../../sysfuzz-esc" };
    for (const char* name : escapes) {
        u64 out = 0;
        Line l;
        l.add("a path that leaves the directory must be refused: ");
        l.add(name);
        bool refused = f_create(D, name, R_READ | R_WRITE, 0, &out) < 0 && f_open(D, name, R_READ, &out) < 0 &&
                       f_create(D, name, 0, fileabi::CREATE_DIRECTORY, &out) < 0 && f_unlink(D, name, 0) < 0;
        check(refused, l.c_str());
    }
    u64 out = 0;
    check(call6(SYS_FILE_OPEN, D, reinterpret_cast<u64>("x"), 0, R_READ, reinterpret_cast<u64>(&out)) == ERR_INVAL, "an empty path must be refused");
    check(call6(SYS_FILE_OPEN, D, reinterpret_cast<u64>("x"), 256, R_READ, reinterpret_cast<u64>(&out)) == ERR_INVAL, "a path of 256 bytes must be refused");
    check(call6(SYS_FILE_OPEN, D, reinterpret_cast<u64>("a\0b"), 3, R_READ, reinterpret_cast<u64>(&out)) == ERR_INVAL, "a path with a NUL in it must be refused");
    check(call6(SYS_FILE_OPEN, D, reinterpret_cast<u64>("x"), 1, 0x400, reinterpret_cast<u64>(&out)) == ERR_INVAL, "rights outside the defined bits must be refused");
    check(call6(SYS_FILE_CREATE, D, reinterpret_cast<u64>("x"), 1, R_READ, 2, reinterpret_cast<u64>(&out)) == ERR_INVAL, "unknown create flags must be refused");
    check(call6(SYS_FILE_UNLINK, D, reinterpret_cast<u64>("x"), 1, 2) == ERR_INVAL, "unknown unlink flags must be refused");
    check(call6(SYS_FILE_RENAME, D, reinterpret_cast<u64>("x"), 1, reinterpret_cast<u64>("y"), 1, 4) == ERR_INVAL, "unknown rename flags must be refused");

    static const char* const names[] = { "n0", "n1", "n2", "n3", "n4", "n5" };
    for (const char* name : names) {
        u64 h = 0;
        check(f_create(D, name, R_READ, 0, &h) == 0, "listing setup: a file is created");
        sys::handle_close(h);
    }
    u32 found[6] = {};
    u32 total = 0;
    bool names_ok = true;
    for (u64 i = 0; i < 16; ++i) {
        i64 r = d_entry(D, i, &entry);
        if (r != 0) {
            check(r == fileabi::DIR_END, "past the last entry the listing must say end");
            break;
        }
        ++total;
        if (entry.name_len != slen(entry.name) || entry.kind != fileabi::KIND_FILE) names_ok = false;
        for (u32 k = 0; k < 6; ++k)
            if (slen(names[k]) == entry.name_len && same_bytes(reinterpret_cast<const u8*>(names[k]), reinterpret_cast<const u8*>(entry.name), entry.name_len)) ++found[k];
    }
    check(total == 6 && names_ok, "the listing has exactly the six files, with consistent names and kinds");
    bool each_once = true;
    for (u32 k = 0; k < 6; ++k) each_once = each_once && found[k] == 1;
    check(each_once, "every created name is listed exactly once");
    check(d_entry(D, ~0ull, &entry) == fileabi::DIR_END && d_entry(D, 1ull << 40, &entry) == fileabi::DIR_END, "a huge index must report the end of the listing");
    u64 listing = 0;
    check(sys::dir_list(D, &listing) == 6 && listing != 0, "a listing handle reports how many entries it holds");
    check(call6(SYS_DIR_LIST, listing, reinterpret_cast<u64>(&found[0])) < 0, "a listing is not a directory and cannot be listed");
    check(f_read(listing, 0, &entry, 8) < 0 && f_write(listing, 0, &entry, 8) < 0, "a listing cannot be read or written as bytes");
    check(call6(SYS_FILE_UNLINK, D, reinterpret_cast<u64>("n3"), 2, 0) == 0, "a file is removed while a listing holds its name");
    u32 kept = 0;
    bool still = true;
    while (kept < 16 && d_entry(listing, kept, &entry) == 0) {
        still = still && entry.name_len == 2 && entry.name[0] == 'n';
        ++kept;
    }
    check(kept == 6 && still, "a listing keeps the entries it was made with");
    check(d_entry(listing, ~0ull, &entry) == fileabi::DIR_END, "a huge index into a listing reports the end");
    u64 blind = 0;
    check(call6(SYS_HANDLE_NARROW, listing, R_READ, reinterpret_cast<u64>(&blind)) == 0 && d_entry(blind, 0, &entry) == handleabi::ERR_DENIED, "a listing without the enumerate right cannot be read");
    sys::handle_close(blind);
    sys::handle_close(listing);
    wipe(D, 0);
    check(d_entry(D, 0, &entry) == fileabi::DIR_END, "the scratch directory can be emptied again");
}

void pipe_model() {
    u64 pr[2] = {};
    check(call6(SYS_PIPE_CREATE, 0, reinterpret_cast<u64>(pr)) == ERR_INVAL, "a pipe of zero bytes must be refused");
    check(call6(SYS_PIPE_CREATE, fileabi::MAX_PIPE_BYTES + 1, reinterpret_cast<u64>(pr)) == ERR_INVAL, "a pipe past the limit must be refused");
    check(call6(SYS_PIPE_CREATE, ~0ull, reinterpret_cast<u64>(pr)) == ERR_INVAL, "a pipe of 2^64-1 bytes must be refused");
    check(call6(SYS_PIPE_CREATE, 16, reinterpret_cast<u64>(pr)) == 0 && pr[0] != 0 && pr[1] != 0, "a pipe of 16 bytes can be created");
    u8 data[64];
    u8 back[64];
    for (u32 i = 0; i < sizeof(data); ++i) data[i] = static_cast<u8>(i * 5 + 1);
    fileabi::Stat st;
    check(f_stat(pr[0], &st) == 0 && st.kind == fileabi::KIND_STREAM, "a pipe end reports itself as a stream");
    check(f_read(pr[0], 0, back, 8) == handleabi::ERR_AGAIN, "an empty pipe must report would-block, not end of file, while a writer exists");
    check(f_write(pr[0], 0, data, 4) == handleabi::ERR_DENIED, "writing to the read end must be denied");
    check(f_read(pr[1], 0, back, 4) == handleabi::ERR_DENIED, "reading from the write end must be denied");
    u64 cap = 0;
    i64 last = 0;
    while (cap <= fileabi::MAX_PIPE_BYTES) {
        last = f_write(pr[1], 0, data, 1);
        if (last != 1) break;
        ++cap;
    }
    check(last == handleabi::ERR_AGAIN, "filling a pipe one byte at a time must end in would-block");
    check(cap >= 16 && cap <= fileabi::MAX_PIPE_BYTES, "a pipe holds at least the bytes asked for and no more than the maximum");
    u64 drained = 0;
    bool drained_ok = true;
    for (;;) {
        i64 got = f_read(pr[0], 0, back, 64);
        if (got <= 0) {
            check(got == handleabi::ERR_AGAIN, "draining a pipe must end in would-block while the writer exists");
            break;
        }
        for (i64 k = 0; k < got; ++k) drained_ok = drained_ok && back[k] == data[0];
        drained += static_cast<u64>(got);
    }
    check(drained == cap && drained_ok, "a full pipe gives back exactly the bytes it took, unchanged");

    u64 sent = 0;
    u64 received = 0;
    u32 bad_order = 0;
    u32 over = 0;
    u32 would_block_wrong = 0;
    u8 chunk[32];
    u32 miscounted = 0;
    u32 peeked_wrong = 0;
    for (u32 round = 0; round < 3000; ++round) {
        u64 inflight = sent - received;
        fileabi::Stat now{};
        if (f_stat(pr[0], &now) != 0 || now.size != inflight || f_stat(pr[1], &now) != 0 || now.size != 0) ++miscounted;
        if (below(3) == 0) {
            const u64 skip = below(40);
            const u64 want = 1 + below(32);
            const u64 there = skip < inflight ? inflight - skip : 0;
            const i64 r = f_read(pr[0], fileabi::PEEK | skip, back, want);
            bool good = there ? r == static_cast<i64>(want < there ? want : there) : r == handleabi::ERR_AGAIN;
            for (i64 k = 0; good && k < r; ++k) good = back[k] == static_cast<u8>((received + skip + static_cast<u64>(k)) * 3 + 7);
            if (!good || f_stat(pr[0], &now) != 0 || now.size != inflight) ++peeked_wrong;
        }
        if (below(2)) {
            u64 want = 1 + below(32);
            for (u32 k = 0; k < want; ++k) chunk[k] = static_cast<u8>((sent + k) * 3 + 7);
            i64 w = f_write(pr[1], 0, chunk, want);
            if (w > 0) {
                if (static_cast<u64>(w) > want || inflight + static_cast<u64>(w) > cap) ++over;
                sent += static_cast<u64>(w);
            } else if (w == handleabi::ERR_AGAIN) {
                if (inflight < cap && want <= cap - inflight) ++would_block_wrong;
            } else {
                ++over;
            }
        } else {
            u64 want = 1 + below(32);
            i64 r = f_read(pr[0], 0, back, want);
            if (r > 0) {
                if (static_cast<u64>(r) > want || static_cast<u64>(r) > inflight) {
                    ++over;
                } else {
                    for (i64 k = 0; k < r; ++k)
                        if (back[k] != static_cast<u8>((received + static_cast<u64>(k)) * 3 + 7)) ++bad_order;
                    received += static_cast<u64>(r);
                }
            } else if (r == handleabi::ERR_AGAIN) {
                if (inflight != 0) ++would_block_wrong;
            } else {
                ++over;
            }
        }
    }
    check(bad_order == 0, "3,000 random reads and writes on a pipe: the bytes come out in the order they went in");
    check(over == 0, "3,000 random reads and writes on a pipe: never more out than in, never more in than it holds, no odd results");
    check(would_block_wrong == 0, "3,000 random reads and writes on a pipe: would-block only when it is empty or has no room");

    check(miscounted == 0, "3,000 random reads and writes on a pipe: its reading end always reports the bytes that wait, its writing end none");

    check(peeked_wrong == 0, "3,000 random reads and writes on a pipe: looking ahead shows the bytes that wait and takes none");
    check(f_read(pr[1], fileabi::PEEK, back, 4) == handleabi::ERR_DENIED, "looking ahead from the write end must be denied");
    check(f_read(pr[0], ~0ull, back, 4) == handleabi::ERR_AGAIN, "looking ahead by 2^63-1 bytes must find nothing");

    u64 left = sent - received;
    check(sys::handle_close(pr[1]) == 0, "the write end can be closed");
    i64 r = f_read(pr[0], 0, back, 64);
    bool tail_ok = r == static_cast<i64>(left);
    for (i64 k = 0; tail_ok && k < r; ++k) tail_ok = back[k] == static_cast<u8>((received + static_cast<u64>(k)) * 3 + 7);
    check(tail_ok, "after the writer closes, the buffered bytes can still be read, in order");
    check(f_read(pr[0], fileabi::PEEK, back, 64) == 0, "once drained, looking ahead reports the end of file too");
    check(f_read(pr[0], 0, back, 64) == 0, "once drained, a pipe whose writer is gone reads as end of file");
    sys::handle_close(pr[0]);

    check(call6(SYS_PIPE_CREATE, 16, reinterpret_cast<u64>(pr)) == 0, "a second pipe can be created");
    sys::handle_close(pr[0]);
    check(f_write(pr[1], 0, data, 4) == handleabi::ERR_CLOSED, "writing to a pipe whose reader is gone must say closed");
    sys::handle_close(pr[1]);
}

void cord_model() {
    u64 end[2] = {};
    const u64 out = reinterpret_cast<u64>(end);
    check(call6(SYS_CORD_CREATE, 0, 0, out) == ERR_INVAL && call6(SYS_CORD_CREATE, fileabi::MAX_PIPE_BYTES + 1, 0, out) == ERR_INVAL, "a cord of no bytes or past the limit must be refused");
    check(call6(SYS_CORD_CREATE, 16, handleabi::CORD_FLAGS + 1, out) == ERR_INVAL && call6(SYS_CORD_CREATE, 16, ~0ull, out) == ERR_INVAL, "unknown cord flags must be refused");
    check(call6(SYS_CORD_FINISH, 0, 0) == handleabi::ERR_BADHANDLE, "finishing nothing must be refused");
    u8 data[64], back[64];
    for (u32 flags = 0; flags <= handleabi::CORD_FLAGS; ++flags) {
        const bool whole = (flags & handleabi::CORD_WHOLE) != 0, polite = (flags & handleabi::CORD_OTHER_POLITE) != 0;
        check(call6(SYS_CORD_CREATE, 64, flags, out) == 0 && end[0] && end[1], "a cord can be created");
        check(handleabi::info_subtype(static_cast<u64>(call6(SYS_HANDLE_INFO, end[0]))) == handleabi::SUBTYPE_CORD, "a cord end says what it is");
        u64 sent[2] = {}, received[2] = {};
        u32 wrong = 0;
        for (u32 round = 0; round < 2000; ++round) {
            const u32 side = static_cast<u32>(below(2));
            const u64 want = 1 + below(48), held = sent[side ^ 1] - received[side ^ 1], room = 64 - (sent[side] - received[side]);
            if (below(2)) {
                for (u32 k = 0; k < want; ++k) data[k] = static_cast<u8>((sent[side] + k) * 3 + side);
                const i64 w = f_write(end[side], 0, data, want);
                const i64 expected = whole && want > 32 ? handleabi::ERR_TOOBIG : room == 0 || (whole && room < want) ? handleabi::ERR_AGAIN : static_cast<i64>(want < room ? want : room);
                if (w != expected) ++wrong;
                if (w > 0) sent[side] += static_cast<u64>(w);
            } else {
                const i64 r = f_read(end[side], 0, back, want);
                if (r != (held == 0 ? handleabi::ERR_AGAIN : static_cast<i64>(want < held ? want : held))) ++wrong;
                for (i64 k = 0; k < r; ++k)
                    if (back[k] != static_cast<u8>((received[side ^ 1] + static_cast<u64>(k)) * 3 + (side ^ 1))) ++wrong;
                if (r > 0) received[side ^ 1] += static_cast<u64>(r);
            }
        }
        check(wrong == 0, "2,000 random reads and writes on a cord agree with a model");
        check(call6(SYS_CORD_FINISH, end[0], 2) == ERR_INVAL && call6(SYS_CORD_FINISH, end[0], ~0ull) == ERR_INVAL, "an unknown way to finish must be refused");
        u64 reader = 0;
        check(call6(SYS_HANDLE_NARROW, end[0], R_READ, reinterpret_cast<u64>(&reader)) == 0 && call6(SYS_CORD_FINISH, reader, 0) == handleabi::ERR_DENIED, "a reading copy cannot finish a cord");
        sys::handle_close(reader);
        while (f_read(end[1], 0, back, 64) > 0) {}
        while (f_read(end[0], 0, back, 64) > 0) {}
        check(call6(SYS_CORD_FINISH, end[0], 0) == 0 && f_write(end[0], 0, data, 1) == handleabi::ERR_CLOSED && f_read(end[1], 0, back, 8) == 0, "a finished direction reads as the end");
        check(f_write(end[1], 0, data, 1) == 1 && f_read(end[0], 0, back, 8) == 1, "the other direction still works");
        sys::handle_close(end[1]);
        check(f_read(end[0], 0, back, 8) == (polite ? 0 : handleabi::ERR_CLOSED), "dropping an end is an end on a polite cord and a break on any other");
        sys::handle_close(end[0]);
        check(call6(SYS_CORD_CREATE, 64, flags, out) == 0 && f_write(end[0], 0, data, 3) == 3 && call6(SYS_CORD_FINISH, end[1], 1) == 0, "a cord can be broken");
        check(f_read(end[1], 0, back, 8) == 3 && f_read(end[1], 0, back, 8) == handleabi::ERR_CLOSED && f_read(end[0], 0, back, 8) == handleabi::ERR_CLOSED && f_write(end[0], 0, data, 1) == handleabi::ERR_CLOSED, "a broken cord gives what was sent and then says so on both ends");
        sys::handle_close(end[0]);
        sys::handle_close(end[1]);
    }
    u64 pr[2] = {};
    check(call6(SYS_PIPE_CREATE, 16, reinterpret_cast<u64>(pr)) == 0 && call6(SYS_CORD_FINISH, pr[1], 0) == ERR_INVAL, "a pipe is not a cord");
    sys::handle_close(pr[0]);
    sys::handle_close(pr[1]);

    handleabi::WaitEntry many[handleabi::MAX_WAIT_ENTRIES + 1];
    check(call6(SYS_CORD_CREATE, 64, 0, out) == 0, "a cord to wait for");
    for (handleabi::WaitEntry& w : many) w = { end[0], handleabi::WAIT_READABLE, 0 };
    check(sys::handle_wait(many, handleabi::MAX_WAIT_ENTRIES + 1, 0) == ERR_INVAL, "waiting for one more than the limit must be refused");
    check(sys::handle_wait(many, handleabi::MAX_WAIT_ENTRIES, 0) == handleabi::ERR_TIMEDOUT, "waiting for the most entries works");
    many[handleabi::MAX_WAIT_ENTRIES - 1].handle = end[1];
    check(f_write(end[0], 0, data, 1) == 1 && sys::handle_wait(many, handleabi::MAX_WAIT_ENTRIES, 1000) == 1 && many[handleabi::MAX_WAIT_ENTRIES - 1].got == handleabi::WAIT_READABLE, "and finds the last of them");
    sys::handle_close(end[0]);
    sys::handle_close(end[1]);
}

void listing_budget() {
    constexpr u32 FILES = 1300;
    constexpr u32 FULL = fileabi::MAX_LISTED_ENTRIES / FILES;
    u64 dir = 0;
    check(call6(SYS_FILE_CREATE, g_scratch_dir, reinterpret_cast<u64>("many"), 4, 0, fileabi::CREATE_DIRECTORY, 0) == 0 &&
              call6(SYS_FILE_OPEN, g_scratch_dir, reinterpret_cast<u64>("many"), 4, 0x17F, reinterpret_cast<u64>(&dir)) == 0,
          "a directory for many files is made");
    auto spell = [](u32 i, char* name) {
        name[0] = 'e';
        for (u32 k = 4; k > 0; --k, i /= 10) name[k] = static_cast<char>('0' + i % 10);
        name[5] = 0;
    };
    u32 made = 0;
    char name[6];
    for (u32 i = 0; i < FILES; ++i) {
        spell(i, name);
        u64 h = 0;
        if (f_create(dir, name, R_READ, 0, &h) == 0 && sys::handle_close(h) == 0) ++made;
    }
    check(made == FILES, "1,300 files are created in one directory");
    static u64 listings[FULL + 1];
    u32 open = 0;
    i64 last = 0;
    while (open <= FULL && (last = sys::dir_list(dir, &listings[open])) >= 0) {
        ++open;
        if (last != FILES) break;
    }
    check(open == FULL && last == ERR_LIMIT, "listings stop at the limit on entries held, with an error and not a crash");
    if (open) sys::handle_close(listings[--open]);
    u64 again = 0;
    check(sys::dir_list(dir, &again) == FILES, "closing a listing makes room for another");
    sys::handle_close(again);
    while (open) sys::handle_close(listings[--open]);
    u32 gone = 0;
    for (u32 i = 0; i < FILES; ++i) {
        spell(i, name);
        if (f_unlink(dir, name, 0) == 0) ++gone;
    }
    check(gone == FILES, "and all of them are deleted again");
    sys::handle_close(dir);
    check(call6(SYS_FILE_UNLINK, g_scratch_dir, reinterpret_cast<u64>("many"), 4, fileabi::UNLINK_DIRECTORY) == 0, "the emptied directory is removed");
}

void large_transfers() {
    constexpr u64 AT = WINDOW + 0x3000000;
    constexpr u64 BYTES = fileabi::MAX_IO;
    u64 vmo = 0;
    check(sys::vmo_create(33, &vmo) == 0 && sys::vm_map(vmo, AT, 0, 33, 3) == static_cast<i64>(AT), "buffers for the large transfers map");
    u8* out = reinterpret_cast<u8*>(AT);
    u8* in = reinterpret_cast<u8*>(AT + 17 * 4096);
    for (u64 i = 0; i < BYTES; ++i) out[i] = static_cast<u8>(i * 31 + (i >> 8));
    u64 h = 0;
    check(f_create(g_scratch_dir, "large", R_READ | R_WRITE, 0, &h) == 0, "a file for the large transfers is created");
    check(f_write(h, 0, out, BYTES) == static_cast<i64>(BYTES), "64 KiB are written in one call");
    check(f_write(h, BYTES, out, BYTES + 4096) == static_cast<i64>(BYTES), "a longer write is cut to 64 KiB");
    check(f_read(h, 0, in, BYTES) == static_cast<i64>(BYTES) && same_bytes(in, out, BYTES), "64 KiB come back in one call, unchanged");
    check(f_read(h, BYTES + 1000, in, BYTES) == static_cast<i64>(BYTES - 1000) && same_bytes(in, out + 1000, BYTES - 1000), "a read that passes the end returns what is there");
    for (u64 i = 0; i < 4096; ++i) in[15 * 4096 + i] = 0x5A;
    check(f_read(h, 0, reinterpret_cast<void*>(AT + 32 * 4096), BYTES) == ERR_FAULT, "a large read into a buffer that ends in an unmapped page is refused");
    check(f_write(h, 0, reinterpret_cast<void*>(AT + 32 * 4096), BYTES) == ERR_FAULT, "a large write from such a buffer is refused");
    check(f_read(h, 0, in, 1025) == 1025 && same_bytes(in, out, 1025), "the failed write changed nothing");
    sys::handle_close(h);
    wipe(g_scratch_dir, 0);
    sys::vm_unmap(AT, 33);
    sys::handle_close(vmo);
}

void clock_racer(u64) {
    while (!__atomic_load_n(&g_clock_stop, __ATOMIC_ACQUIRE)) {
        u64 seen = __atomic_load_n(&g_clock_latest, __ATOMIC_ACQUIRE);
        u64 t = sys::clock_ns();
        if (t < seen) __atomic_add_fetch(&g_clock_backwards, 1u, __ATOMIC_ACQ_REL);
        while (t > seen && !__atomic_compare_exchange_n(&g_clock_latest, &seen, t, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {}
        __atomic_add_fetch(&g_clock_reads, 1u, __ATOMIC_RELAXED);
    }
    sys::thread_exit(0);
}

void nanosecond_clock() {
    constexpr u64 AT = WINDOW + 0x3000000;
    constexpr u32 RACERS = 3;
    constexpr u64 SPAN_MS = 400;
    u64 vmo = 0;
    check(sys::vmo_create(RACERS, &vmo) == 0 && sys::vm_map(vmo, AT, 0, RACERS, 3) == static_cast<i64>(AT), "stacks for the clock threads map");
    i64 tids[RACERS];
    for (u32 i = 0; i < RACERS; ++i) tids[i] = sys::thread_create(&clock_racer, AT + (i + 1) * 4096 - 8, 0);
    u64 ms = now_ms();
    while (now_ms() == ms) {}
    ms = now_ms();
    u64 ns = sys::clock_ns();
    while (now_ms() < ms + SPAN_MS) {}
    u64 took_ns = sys::clock_ns() - ns;
    u64 took_ms = now_ms() - ms;
    __atomic_store_n(&g_clock_stop, 1u, __ATOMIC_RELEASE);
    for (u32 i = 0; i < RACERS; ++i) check(tids[i] > 0 && sys::thread_join(static_cast<u64>(tids[i])) == 0, "each clock thread ends");
    check(g_clock_backwards == 0, "the nanosecond clock never runs backwards, from one thread to another either");
    u64 want = took_ms * 1000000;
    u64 off = took_ns > want ? took_ns - want : want - took_ns;
    check(off <= want / 10, "the nanosecond clock and the uptime agree over 400 ms within a tenth");
    sys::vm_unmap(AT, RACERS);
    sys::handle_close(vmo);
    Line l;
    l.add("[fuzz] nanosecond clock: ");
    l.add(static_cast<u64>(g_clock_reads));
    l.add(" readings by three threads, ");
    l.add(static_cast<u64>(g_clock_backwards));
    l.add(" backwards, ");
    l.add(took_ns / 1000);
    l.add(" us against ");
    l.add(took_ms);
    l.add(" ms of uptime");
    l.flush();
}

void files_consistency() {
    u64 D = g_scratch_dir;
    u32 listed = 0;
    bool sane = true;
    bool reopened = true;
    bool ended = false;
    for (u64 i = 0; i < 512; ++i) {
        fileabi::DirEntry e;
        i64 r = d_entry(D, i, &e);
        if (r != 0) {
            ended = r == fileabi::DIR_END;
            break;
        }
        ++listed;
        if (e.name_len == 0 || e.name_len != slen(e.name)) {
            sane = false;
            continue;
        }
        u64 h = 0;
        if (f_open(D, e.name, R_READ, &h) != 0) {
            reopened = false;
            continue;
        }
        fileabi::Stat st;
        if (f_stat(h, &st) != 0 || st.kind != (e.kind == fileabi::KIND_DIRECTORY ? fileabi::KIND_DIRECTORY : fileabi::KIND_FILE)) sane = false;
        sys::handle_close(h);
    }
    check(ended, "after the sweep the scratch directory listing must end");
    check(sane, "after the sweep every listed name is non-empty, its length matches, and stat agrees with the listing");
    check(reopened, "after the sweep every listed name can be opened again");
    wipe(D, 0);
    fileabi::DirEntry e;
    check(d_entry(D, 0, &e) == fileabi::DIR_END, "after the sweep the scratch directory can be emptied");
    Line l;
    l.add("[fuzz] scratch directory after the sweep held ");
    l.add(static_cast<u64>(listed));
    l.add(" entries");
    l.flush();
}

i64 usage(u64 process, UsageRecord* out) { return call6(SYS_PROCESS_USAGE, process, reinterpret_cast<u64>(out)); }

void own_usage() {
    UsageRecord a{}, b{}, c{};
    check(usage(0, &a) == 0 && a.thread_user_ns + a.thread_kernel_ns <= a.user_ns + a.kernel_ns, "a thread uses no more time than its process");
    const u64 from = sys::clock_ns();
    volatile u64 sink = 0;
    for (u32 i = 0; i < 20000000; ++i) sink = sink + i;
    check(usage(0, &b) == 0, "the time used can be read again");
    const u64 passed = sys::clock_ns() - from, user = b.thread_user_ns - a.thread_user_ns;
    check(b.thread_user_ns > a.thread_user_ns && user <= passed + passed / 50 + 1000000, "computing counts as user time, and not more than passed");
    check(user > b.thread_kernel_ns - a.thread_kernel_ns, "a loop without system calls is mostly user time");
    for (u32 i = 0; i < 20000; ++i) (void)sys::call(SYS_GETTID);
    check(usage(0, &c) == 0 && c.thread_kernel_ns > b.thread_kernel_ns && c.user_ns >= b.user_ns && c.kernel_ns >= b.kernel_ns, "system calls count as kernel time, and no counter goes back");
    static volatile u32 still = 0;
    const u64 slept = sys::clock_ns();
    while (sys::clock_ns() - slept < 100000000) (void)sys::futex_wait(&still, 0, 50);
    const u64 asleep = sys::clock_ns() - slept;
    check(usage(0, &a) == 0 && a.thread_user_ns + a.thread_kernel_ns - c.thread_user_ns - c.thread_kernel_ns < asleep / 2, "time spent asleep does not count as time used");
}

bool process_exit_status(u64 h, i64* status) {
    u64 started = now_ms();
    while (now_ms() - started < PROCESS_WAIT_MS) {
        i64 st = 0;
        i64 r = call6(SYS_PROCESS_STATUS, h, reinterpret_cast<u64>(&st));
        if (r == 0) {
            *status = st;
            return true;
        }
        if (r != handleabi::ERR_AGAIN) return false;
        sys::yield();
    }
    return false;
}

void open_programs() {
    check(f_open(g_apps_dir, "exit42", R_READ | R_EXEC, &g_exit_file) == 0 && g_exit_file != 0, "the apps directory holds a program that exits with 42");
    check(f_open(g_apps_dir, "spin", R_READ | R_EXEC, &g_spin_file) == 0 && g_spin_file != 0, "the apps directory holds a program that never exits");
}

void process_model() {
    if (!g_exit_file || !g_spin_file) return;
    u64 SENT = 0xAAAA;
    u64 h = SENT;
    check(call6(SYS_PROCESS_CREATE, g_exit_file, 0, reinterpret_cast<u64>(&h), 1) == ERR_INVAL && (h == 0 || h == SENT), "process_create with flags must be refused and give no handle");
    u64 plain = 0;
    check(f_open(g_apps_dir, "exit42", R_READ, &plain) == 0, "a program can be opened without the execute right");
    h = SENT;
    check(call6(SYS_PROCESS_CREATE, plain, 0, reinterpret_cast<u64>(&h), 0) == handleabi::ERR_DENIED && h == 0, "a file without the execute right must not start");
    sys::handle_close(plain);
    h = SENT;
    check(call6(SYS_PROCESS_CREATE, g_apps_dir, 0, reinterpret_cast<u64>(&h), 0) < 0 && h == 0, "a directory is not a program");
    h = SENT;
    check(call6(SYS_PROCESS_CREATE, 0x7777777700000001ull, 0, reinterpret_cast<u64>(&h), 0) == handleabi::ERR_BADHANDLE && h == 0, "a handle that does not exist is not a program");

    u64 nodel = 0;
    check(call6(SYS_HANDLE_NARROW, g_apps_dir, R_READ | R_ENUM, reinterpret_cast<u64>(&nodel)) == 0, "the apps directory can be narrowed");
    h = SENT;
    check(call6(SYS_PROCESS_CREATE, g_exit_file, nodel, reinterpret_cast<u64>(&h), 0) == handleabi::ERR_DENIED && h == 0, "an argument handle without the delegate right must be refused");
    check(sys::call(SYS_HANDLE_INFO, nodel) >= 0, "a refused argument handle stays with the caller");
    sys::handle_close(nodel);

    u64 del = 0;
    check(call6(SYS_HANDLE_NARROW, g_apps_dir, R_READ | R_ENUM | R_DELEGATE, reinterpret_cast<u64>(&del)) == 0, "a delegable narrowed handle can be made");
    h = 0;
    check(call6(SYS_PROCESS_CREATE, g_exit_file, del, reinterpret_cast<u64>(&h), 0) == 0 && h != 0, "a program can be started with an argument handle");
    check(sys::call(SYS_HANDLE_INFO, del) == handleabi::ERR_BADHANDLE, "a delegated argument handle leaves the caller");
    i64 st = 0;
    check(process_exit_status(h, &st) && st == 42, "a child that exits with 42 reports 42");
    i64 again = 0;
    check(call6(SYS_PROCESS_STATUS, h, reinterpret_cast<u64>(&again)) == 0 && again == 42, "a finished child keeps reporting its status");
    check(call6(SYS_PROCESS_KILL, h) == handleabi::ERR_CLOSED, "killing a process that has ended must say closed");
    sys::handle_close(h);

    u64 ch[2] = {};
    check(call6(SYS_CHANNEL_CREATE, reinterpret_cast<u64>(ch)) == 0, "a channel exists for the type checks");
    i64 junk = 0;
    UsageRecord used{};
    check(usage(ch[0], &used) == ERR_INVAL, "process_usage on a channel must be refused");
    check(usage(0x7777777700000001ull, &used) == handleabi::ERR_BADHANDLE, "process_usage on a handle that does not exist is refused");
    check(call6(SYS_PROCESS_STATUS, ch[0], reinterpret_cast<u64>(&junk)) == ERR_INVAL, "process_status on a channel must be refused");
    check(call6(SYS_PROCESS_KILL, ch[0]) == ERR_INVAL, "process_kill on a channel must be refused");
    sys::handle_close(ch[0]);
    sys::handle_close(ch[1]);

    u64 spin = 0;
    check(call6(SYS_PROCESS_CREATE, g_spin_file, 0, reinterpret_cast<u64>(&spin), 0) == 0 && spin != 0, "a program that never exits can be started");
    i64 running = 0;
    check(call6(SYS_PROCESS_STATUS, spin, reinterpret_cast<u64>(&running)) == handleabi::ERR_AGAIN, "a running child reports would-block");
    u64 only_read = 0;
    u64 only_write = 0;
    check(call6(SYS_HANDLE_NARROW, spin, R_READ, reinterpret_cast<u64>(&only_read)) == 0 && call6(SYS_HANDLE_NARROW, spin, R_WRITE, reinterpret_cast<u64>(&only_write)) == 0, "a process handle can be narrowed");
    check(call6(SYS_PROCESS_KILL, only_read) == handleabi::ERR_DENIED, "a process handle without the write right cannot kill");
    check(call6(SYS_PROCESS_STATUS, only_write, reinterpret_cast<u64>(&running)) == handleabi::ERR_DENIED, "a process handle without the read right cannot ask for the status");
    check(call6(SYS_PROCESS_STATUS, spin, reinterpret_cast<u64>(&running)) == handleabi::ERR_AGAIN, "a refused kill leaves the child running");
    check(usage(only_write, &used) == handleabi::ERR_DENIED, "a process handle without the read right cannot ask for the time used");
    UsageRecord first{}, later{};
    check(usage(only_read, &first) == 0 && first.thread_user_ns == 0 && first.thread_kernel_ns == 0, "another process has no calling thread to report");
    const u64 from = sys::clock_ns();
    while (sys::clock_ns() - from < 60000000) sys::yield();
    const u64 waited = sys::clock_ns() - from;
    check(usage(spin, &later) == 0 && later.user_ns > first.user_ns, "a spinning child uses processor time");
    check(later.user_ns - first.user_ns <= waited + 40000000, "a child with one thread cannot use more time than passed");
    check(call6(SYS_PROCESS_KILL, only_write) == 0, "a handle with the write right can kill");
    i64 killed = 0;
    check(process_exit_status(spin, &killed) && killed == STATUS_KILLED, "a killed child reports the killed status");
    check(call6(SYS_PROCESS_KILL, spin) == handleabi::ERR_CLOSED, "a second kill must say closed");
    sys::handle_close(only_read);
    sys::handle_close(only_write);
    sys::handle_close(spin);

    constexpr u32 ROOM = 47;
    u64 hs[ROOM + 1];
    u32 made = 0;
    i64 last = 0;
    while (made <= ROOM) {
        u64 hh = 0;
        last = call6(SYS_PROCESS_CREATE, g_spin_file, 0, reinterpret_cast<u64>(&hh), 0);
        if (last != 0) {
            check(hh == 0, "a refused process_create gives no handle");
            break;
        }
        hs[made++] = hh;
    }
    check(made >= 1 && made <= ROOM && last == ERR_LIMIT, "starting children until there is no room ends with the limit error after at most 47");
    for (u32 i = 0; i < made; ++i) sys::handle_close(hs[i]);
    bool restarted = false;
    u64 restart_started = now_ms();
    while (!restarted && now_ms() - restart_started < PROCESS_WAIT_MS) {
        u64 hh = 0;
        if (call6(SYS_PROCESS_CREATE, g_spin_file, 0, reinterpret_cast<u64>(&hh), 0) == 0) {
            restarted = true;
            sys::handle_close(hh);
        } else {
            sys::yield();
        }
    }
    check(restarted, "after the children are closed, new ones can be started");
    Line l;
    l.add("[fuzz] started ");
    l.add(static_cast<u64>(made));
    l.add(" children before the limit");
    l.flush();
}

void gate_worker(u64 index) {
    __atomic_add_fetch(&g_started, 1u, __ATOMIC_ACQ_REL);
    while (__atomic_load_n(&g_gate, __ATOMIC_ACQUIRE) == 0) sys::futex_wait(&g_gate, 0, FUTEX_FOREVER);
    __atomic_add_fetch(&g_passed, 1u, __ATOMIC_ACQ_REL);
    sys::thread_exit(static_cast<i64>(100 + index));
}

void quick_worker(u64 index) {
    __atomic_add_fetch(&g_quick, 1u, __ATOMIC_ACQ_REL);
    sys::thread_exit(static_cast<i64>(200 + index));
}

u64 thread_stack_top(u64 slot) { return THREAD_STACKS + (slot + 1) * 4096 - 8; }

bool wait_for_count(volatile u32* counter, u32 want) {
    u64 started = now_ms();
    while (__atomic_load_n(counter, __ATOMIC_ACQUIRE) < want) {
        if (now_ms() - started > PROCESS_WAIT_MS) return false;
        sys::yield();
    }
    return true;
}

i32 thread_limits() {
    constexpr u64 STACKS = MAX_THREAD_SLOTS + 1;
    u64 vmo = 0;
    check(sys::vmo_create(STACKS, &vmo) == 0, "a memory object for thread stacks can be created");
    check(sys::vm_map(vmo, THREAD_STACKS, 0, STACKS, 3) == static_cast<i64>(THREAD_STACKS), "the thread stacks map");
    static u64 tids[STACKS];
    u32 made = 0;
    i64 last = 0;
    while (made < MAX_LIVE_THREADS + 1) {
        last = sys::thread_create(reinterpret_cast<void (*)(u64)>(&gate_worker), thread_stack_top(made), made);
        if (last <= 0) break;
        tids[made++] = static_cast<u64>(last);
    }
    check(last == ERR_LIMIT && made == MAX_LIVE_THREADS - 1, "threads that stay alive stop at the limit, the first included, and the next create says limit");
    check(wait_for_count(&g_started, made), "every thread that was created starts");
    check(sys::call(SYS_FUTEX_WAKE, reinterpret_cast<u64>(&g_gate), 0) == 0, "futex_wake of zero waiters returns zero");
    for (u32 i = 0; i < 200; ++i) sys::yield();
    check(__atomic_load_n(&g_passed, __ATOMIC_ACQUIRE) == 0, "a wake while the word is unchanged lets nobody through the gate");
    check(sys::call(SYS_FUTEX_WAKE, reinterpret_cast<u64>(&g_gate), 1) == 0, "a wake of one returns zero");
    for (u32 i = 0; i < 200; ++i) sys::yield();
    check(__atomic_load_n(&g_passed, __ATOMIC_ACQUIRE) == 0, "a spurious wake sends every sleeper back to sleep while the word is unchanged");
    __atomic_store_n(&g_gate, 1u, __ATOMIC_RELEASE);
    sys::call(SYS_FUTEX_WAKE, reinterpret_cast<u64>(&g_gate), MAX_LIVE_THREADS);
    bool statuses = true;
    for (u32 i = 0; i < made; ++i) statuses = statuses && sys::thread_join(tids[i]) == static_cast<i64>(100 + i);
    check(statuses, "each joined thread reports the status it ended with");
    check(__atomic_load_n(&g_passed, __ATOMIC_ACQUIRE) == made, "every sleeper got through once the word changed");
    check(sys::thread_join(tids[0]) == 100, "a finished thread can be joined again while its slot is not needed");

    u32 loose = 0;
    last = 0;
    while (made + loose < STACKS) {
        last = sys::thread_create(reinterpret_cast<void (*)(u64)>(&quick_worker), thread_stack_top(made + loose), made + loose);
        if (last <= 0) break;
        tids[made + loose] = static_cast<u64>(last);
        ++loose;
        if (loose % 8 == 0) check(wait_for_count(&g_quick, loose), "threads nobody has joined still run to their end");
    }
    check(last > 0, "slots of joined threads are used again once every slot has been used");

    bool quick = true;
    for (u32 i = made; i < made + loose; ++i) quick = quick && sys::thread_join(tids[i]) == static_cast<i64>(200 + i);
    check(quick, "threads joined long after they ended report their statuses");
    u32 more = 0;
    for (; more < 300; ++more) {
        last = sys::thread_create(reinterpret_cast<void (*)(u64)>(&quick_worker), thread_stack_top(0), more);
        if (last <= 0 || sys::thread_join(static_cast<u64>(last)) != static_cast<i64>(200 + more)) break;
    }
    check(more == 300, "a process that joins its threads can create any number of them");
    check(sys::thread_join(tids[0]) == ERR_INVAL, "a thread whose slot was used again is unknown to join");
    sys::vm_unmap(THREAD_STACKS, STACKS);
    sys::handle_close(vmo);
    u64 failed = g_failed_checks + g_anomalies;
    return static_cast<i32>(failed < 99 ? failed : 99);
}

constexpr u32 JOINERS = 6;
constexpr u32 JOIN_ROUNDS = 60;
constexpr u64 JOIN_PATIENCE_MS = 3000;

volatile u32 g_target;
volatile u32 g_release;
volatile u32 g_joining;
volatile u32 g_joined;
i64 g_join_result[JOINERS];

void joined_target(u64 round) {
    while (__atomic_load_n(&g_release, __ATOMIC_ACQUIRE) != round + 1) sys::yield();
    sys::thread_exit(static_cast<i64>(1000 + round));
}

void joiner(u64 index) {
    __atomic_add_fetch(&g_joining, 1u, __ATOMIC_ACQ_REL);
    g_join_result[index] = sys::thread_join(__atomic_load_n(&g_target, __ATOMIC_ACQUIRE));
    __atomic_add_fetch(&g_joined, 1u, __ATOMIC_ACQ_REL);
    sys::thread_exit(0);
}

void newcomer(u64) {
    u64 until = now_ms() + JOIN_PATIENCE_MS;
    while (__atomic_load_n(&g_joined, __ATOMIC_ACQUIRE) < JOINERS && now_ms() < until) sys::yield();
    sys::thread_exit(7);
}

i32 joiners_against_reuse() {
    u32 conclusive = 0;
    for (u32 round = 0; round < JOIN_ROUNDS; ++round) {
        __atomic_store_n(&g_joining, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&g_joined, 0u, __ATOMIC_RELEASE);
        i64 target = sys::thread_create(&joined_target, thread_stack_top(0), round);
        if (target <= 0) return 6;
        __atomic_store_n(&g_target, static_cast<u32>(target), __ATOMIC_RELEASE);
        u64 tids[JOINERS];
        for (u32 k = 0; k < JOINERS; ++k) {
            i64 tid = sys::thread_create(&joiner, thread_stack_top(k + 1), k);
            if (tid <= 0) return 7;
            tids[k] = static_cast<u64>(tid);
        }
        if (!wait_for_count(&g_joining, JOINERS)) return 8;
        for (u32 k = 0; k < 20; ++k) sys::yield();
        __atomic_store_n(&g_release, round + 1, __ATOMIC_RELEASE);
        i64 next = ERR_LIMIT;
        u64 until = now_ms() + JOIN_PATIENCE_MS;
        for (u32 tries = 1; next == ERR_LIMIT && now_ms() < until; ++tries) {
            next = sys::thread_create(&newcomer, thread_stack_top(JOINERS + 1), 0);
            if (tries % 64 == 0) sys::yield();
        }
        if (next <= 0) return 9;
        for (u64 tid : tids)
            if (sys::thread_join(tid) != 0) return 10;
        if (sys::thread_join(static_cast<u64>(next)) != 7) return 11;
        bool late = false;
        for (i64 got : g_join_result) {
            if (got == ERR_INVAL) late = true;
            else if (got != static_cast<i64>(1000 + round)) return 12;
        }
        if (!late) ++conclusive;
    }
    return conclusive >= JOIN_ROUNDS / 4 ? THREAD_SLOTS_STATUS : 13;
}

i32 thread_slots() {
    u64 vmo = 0;
    constexpr u64 STACKS = MAX_THREAD_SLOTS + 1;
    if (sys::vmo_create(STACKS, &vmo) != 0 || sys::vm_map(vmo, THREAD_STACKS, 0, STACKS, 3) != static_cast<i64>(THREAD_STACKS)) return 1;
    u32 made = 0;
    i64 last = 0;
    static u64 idle[MAX_THREAD_SLOTS];
    for (; made <= MAX_THREAD_SLOTS; ++made) {
        last = sys::thread_create(reinterpret_cast<void (*)(u64)>(&quick_worker), thread_stack_top(made), made);
        if (last <= 0 || made == MAX_THREAD_SLOTS) break;
        idle[made] = static_cast<u64>(last);
        if (!wait_for_count(&g_quick, made + 1)) return 2;
        for (u32 i = 0; i < 4; ++i) sys::yield();
    }
    if (last != ERR_LIMIT || made != MAX_THREAD_SLOTS - 1) return 3;
    if (sys::thread_join(idle[0]) != 200) return 4;
    last = sys::thread_create(reinterpret_cast<void (*)(u64)>(&quick_worker), thread_stack_top(made), 7);
    if (last <= 0 || sys::thread_join(static_cast<u64>(last)) != 207) return 5;
    for (u32 i = 1; i <= JOINERS; ++i)
        if (sys::thread_join(idle[i]) != static_cast<i64>(200 + i)) return 5;
    return joiners_against_reuse();
}

extern "C" void fuzz_returning_entry(u64 argument);
extern "C" void fuzz_return_stub();

asm(R"(
.pushsection .text
.globl fuzz_returning_entry
.type fuzz_returning_entry,@function
fuzz_returning_entry:
    leaq 5(%rdi), %rax
    ret
.size fuzz_returning_entry, .-fuzz_returning_entry
.globl fuzz_return_stub
.type fuzz_return_stub,@function
fuzz_return_stub:
    movq %rax, %rdi
    movl $9, %eax
    syscall
    ud2
.size fuzz_return_stub, .-fuzz_return_stub
.popsection
)");

void returning_thread() {
    u64* top = reinterpret_cast<u64*>(g_stacks[0] + 8192) - 1;
    *top = reinterpret_cast<u64>(&fuzz_return_stub);
    i64 tid = sys::thread_create(&fuzz_returning_entry, reinterpret_cast<u64>(top), 60);
    check(tid > 0, "a thread whose entry returns can be created");
    check(sys::thread_join(static_cast<u64>(tid)) == 65, "a thread entry that returns lands on the address the caller put on its stack");
}

i64 ch_send(u64 ch, const void* bytes, u64 length, const u64* handles, u64 count) {
    return call6(SYS_CHANNEL_SEND, ch, reinterpret_cast<u64>(bytes), length, reinterpret_cast<u64>(handles), count);
}

i64 ch_recv(u64 ch, void* bytes, u64 capacity, u64* handles, u64 count) {
    return call6(SYS_CHANNEL_RECV, ch, reinterpret_cast<u64>(bytes), capacity, reinterpret_cast<u64>(handles), count, 0);
}

bool make_channel(u64* pair) {
    pair[0] = pair[1] = 0;
    return call6(SYS_CHANNEL_CREATE, reinterpret_cast<u64>(pair)) == 0 && pair[0] != 0 && pair[1] != 0;
}

void channel_model() {
    u64 ab[2];
    u64 cd[2];
    check(make_channel(ab) && make_channel(cd), "two channels exist for the channel model");
    char got[16] = {};
    u64 moved = 0;
    check(ch_send(cd[1], "early", 5, nullptr, 0) == 0, "a message can wait in an end before that end moves");
    check(ch_send(ab[0], "take", 4, &cd[0], 1) == 0, "a channel end can be sent over another channel");
    check(sys::call(SYS_HANDLE_INFO, cd[0]) == handleabi::ERR_BADHANDLE, "the sent end leaves the sender");
    i64 r = ch_recv(ab[1], got, sizeof(got), &moved, 1);
    check(r >= 0 && handleabi::recv_bytes(r) == 4 && handleabi::recv_handles(r) == 1 && moved != 0, "the end arrives with its message");
    r = ch_recv(moved, got, sizeof(got), nullptr, 0);
    check(r >= 0 && handleabi::recv_bytes(r) == 5 && got[0] == 'e', "the message that waited in the end moved with it");
    check(ch_send(moved, "back", 4, nullptr, 0) == 0 && ch_recv(cd[1], got, sizeof(got), nullptr, 0) >= 0 && got[0] == 'b', "the moved end still talks to its peer");
    check(ch_send(ab[0], "self", 4, &ab[0], 1) < 0 && ch_send(ab[0], "peer", 4, &ab[1], 1) < 0, "a channel must refuse to carry either of its own ends");
    check(sys::call(SYS_HANDLE_INFO, ab[0]) >= 0 && sys::call(SYS_HANDLE_INFO, ab[1]) >= 0, "a refused end stays with the caller");
    u64 twice[2] = { moved, moved };
    check(ch_send(ab[0], "twice", 5, twice, 2) < 0 && sys::call(SYS_HANDLE_INFO, moved) >= 0, "the same end cannot be sent twice in one message");
    check(ch_send(ab[0], "lost", 4, &moved, 1) == 0, "an end can be left waiting in a queue");
    sys::handle_close(ab[0]);
    sys::handle_close(ab[1]);
    check(ch_recv(cd[1], got, sizeof(got), nullptr, 0) == handleabi::ERR_CLOSED, "closing the channel an end was waiting in hangs up on its peer");
    sys::handle_close(cd[1]);

    u64 held = 0;
    u32 depth = 0;
    for (; depth < CHAIN_DEPTH; ++depth) {
        u64 pair[2];
        if (!make_channel(pair)) break;
        if (held != 0 && ch_send(pair[0], nullptr, 0, &held, 1) != 0) {
            sys::handle_close(pair[0]);
            sys::handle_close(pair[1]);
            break;
        }
        sys::handle_close(pair[0]);
        held = pair[1];
    }
    check(depth == CHAIN_DEPTH, "channel ends can be nested 600 deep");
    check(sys::handle_close(held) == 0, "closing the outermost of 600 nested channel ends returns");
    check(capacity_pairs() == g_capacity_pairs, "the channel model must not leak handle slots");
    Line l;
    l.add("[fuzz] closed a chain of ");
    l.add(static_cast<u64>(depth));
    l.add(" channel ends, each waiting inside the next");
    l.flush();
}

void storm_sleeper(u64) {
    for (;;) sys::futex_wait(&g_storm_word, __atomic_load_n(&g_storm_word, __ATOMIC_ACQUIRE), FUTEX_FOREVER);
}

void storm_waker(u64) {
    for (;;) {
        __atomic_add_fetch(&g_storm_word, 1u, __ATOMIC_ACQ_REL);
        sys::futex_wake(&g_storm_word, 16);
        sys::yield();
    }
}

void storm_joiner(u64 tid) { sys::thread_exit(sys::thread_join(tid)); }

i64 storm(u64 rounds) {
    u64 vmo = 0;
    if (sys::vmo_create(16, &vmo) != 0 || sys::vm_map(vmo, THREAD_STACKS, 0, 16, 3) != static_cast<i64>(THREAD_STACKS)) return 1;
    i64 first = sys::thread_create(&storm_sleeper, thread_stack_top(0), 0);
    i64 second = sys::thread_create(&storm_sleeper, thread_stack_top(1), 0);
    if (first <= 0 || second <= 0) return 2;
    if (sys::thread_create(&storm_joiner, thread_stack_top(2), static_cast<u64>(first)) <= 0) return 3;
    if (sys::thread_create(&storm_joiner, thread_stack_top(3), static_cast<u64>(second)) <= 0) return 3;
    if (sys::thread_create(&storm_waker, thread_stack_top(4), 0) <= 0) return 4;
    for (u64 slot = 5; slot < 15; ++slot) {
        i64 tid = sys::thread_create(reinterpret_cast<void (*)(u64)>(&quick_worker), thread_stack_top(slot), slot);
        if (tid <= 0) return 5;
        if (sys::thread_join(static_cast<u64>(tid)) != static_cast<i64>(200 + slot)) return 6;
    }
    for (u64 i = 0; i < rounds; ++i) sys::yield();
    return STORM_STATUS;
}

begin::Start g_start;

i64 start_self(u64 self, const char* mode, const char* value, u64* child) {
    u64 pair[2];
    if (!make_channel(pair)) return ERR_LIMIT;
    const char* argv[3] = { "sysfuzz", mode, value };
    u8 message[startup::MAX_MESSAGE];
    u32 length = 0;
    bool sent = startup::encode(startup::Strings{ argv, 3 }, 0, message, sizeof(message), &length) == startup::OK && ch_send(pair[0], message, length, nullptr, 0) == 0;
    i64 created = sent ? ERR_LIMIT : ERR_INVAL;
    u64 waiting = now_ms();
    while (created == ERR_LIMIT && now_ms() - waiting < PROCESS_WAIT_MS) {
        *child = 0;
        created = call6(SYS_PROCESS_CREATE, self, pair[1], reinterpret_cast<u64>(child), 0);
        if (created == ERR_LIMIT) sys::yield();
    }
    sys::handle_close(pair[0]);
    if (created != 0) sys::handle_close(pair[1]);
    return created;
}

void kill_storm() {
    u64 self = 0;
    check(f_open(g_apps_dir, "sysfuzz", R_READ | R_EXEC, &self) == 0, "the apps directory holds the fuzzer itself for the storm");
    if (!self) return;
    u64 killed = 0;
    u64 finished = 0;
    u64 wrong = 0;
    u32 rounds = 0;
    i64 last_wrong = 0;
    u64 started = now_ms();
    for (; rounds < STORM_ROUNDS; ++rounds) {
        if (now_ms() - started > STORM_BUDGET_MS) {
            g_budget_hit |= BUDGET_STORM;
            break;
        }
        u64 child = 0;
        i64 created = start_self(self, "storm", below(2) ? "0" : "400", &child);
        if (created != 0) {
            ++wrong;
            last_wrong = created;
            break;
        }
        for (u64 spins = below(120); spins != 0; --spins) sys::yield();
        i64 request = call6(SYS_PROCESS_KILL, child);
        i64 status = 0;
        bool ended = process_exit_status(child, &status);
        if (ended && request == 0 && status == STATUS_KILLED) ++killed;
        else if (ended && request == handleabi::ERR_CLOSED && status == STORM_STATUS) ++finished;
        else {
            ++wrong;
            last_wrong = ended ? status : -9999;
        }
        sys::handle_close(child);
    }
    sys::handle_close(self);
    check(wrong == 0, "a process killed while its threads create, join, sleep and wake ends once, with the killed status or its own");
    check(capacity_pairs() == g_capacity_pairs, "the kill storm must not leak handle slots");
    Line l;
    l.add("[fuzz] kill storm: ");
    l.add(static_cast<u64>(rounds));
    l.add(" processes, ");
    l.add(killed);
    l.add(" killed, ");
    l.add(finished);
    l.add(" finished first");
    if (wrong) {
        l.add(", last wrong result ");
        l.addi(last_wrong);
    }
    l.flush();
}

bool same_text(const char* a, const char* b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

void thread_limits_in_child() {
    if (!g_apps_dir) return;
    u64 self = 0;
    check(f_open(g_apps_dir, "sysfuzz", R_READ | R_EXEC, &self) == 0, "the apps directory holds the fuzzer itself");
    if (!self) return;
    u64 h = 0;
    i64 created = ERR_LIMIT;
    u64 started = now_ms();
    while (now_ms() - started < PROCESS_WAIT_MS) {
        h = 0;
        created = call6(SYS_PROCESS_CREATE, self, 0, reinterpret_cast<u64>(&h), 0);
        if (created != ERR_LIMIT) break;
        sys::yield();
    }
    check(created == 0 && h != 0, "a second instance of the fuzzer can be started with no handles once the earlier children are reclaimed");
    i64 st = -1;
    check(process_exit_status(h, &st) && st == 0, "the second instance, which exercises the thread and futex limits, ends with status 0");
    sys::handle_close(h);
    h = 0;
    st = -1;
    check(start_self(self, "slots", "0", &h) == 0 && process_exit_status(h, &st) && st == THREAD_SLOTS_STATUS,
          "an instance that never joins stops at 63 created threads and can go on after one join");
    if (st != THREAD_SLOTS_STATUS) {
        Line l;
        l.add("[fuzz] the thread slot instance ended with ");
        l.addi(st);
        l.flush();
    }
    sys::handle_close(h);
    sys::handle_close(self);
}

u64 parse_number(const char* s) {
    u64 v = 0;
    for (; *s >= '0' && *s <= '9'; ++s) v = v * 10 + static_cast<u64>(*s - '0');
    return v;
}

}

void read_seed() {
    u64 h = 0;
    if (f_open(g_scratch_dir, "seed", R_READ, &h) != 0) return;
    char text[32] = {};
    i64 n = f_read(h, 0, text, 31);
    sys::handle_close(h);
    if (n <= 0) return;
    g_user_seed = parse_number(text);
    g_seed ^= g_user_seed * 0x9E3779B97F4A7C15ull;
}

constexpr i32 TRAPS_STATUS = 79;
constexpr u32 TRAP_THREADS = 4;
constexpr u32 TRAP_ROUNDS = 500;
constexpr u64 GUEST = WINDOW + 0x5000000;
constexpr u64 TRAP_AREAS = WINDOW + 0x5100000;
constexpr u64 HOST_BYTES = static_cast<u64>(MAX_CODE_PAGES) * 4096;

constexpr u64 TICKS_WANTED = 3;
constexpr u32 SPIN_AT = 64;

struct TrapArea {
    trapabi::Record record;
    u64 traps;
    u64 syscalls;
    u64 ticks;
    u64 escape_to;
    u64 last_address;
    u64 last_error;
};

struct Registers {
    u64 value[15];
    u64 flags;
};

extern "C" void fuzz_trap_registers(const Registers* in, Registers* out);
extern "C" u64 fuzz_trap_load(const u64* address);
extern "C" u64 fuzz_trap_divide(u64 value, u64 by);

asm(R"(
.pushsection .text
.globl fuzz_trap_registers
.type fuzz_trap_registers,@function
fuzz_trap_registers:
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    pushq %rsi
    pushq 120(%rdi)
    popfq
    movq 0(%rdi), %rax
    movq 8(%rdi), %rbx
    movq 16(%rdi), %rcx
    movq 24(%rdi), %rdx
    movq 32(%rdi), %rsi
    movq 48(%rdi), %rbp
    movq 56(%rdi), %r8
    movq 64(%rdi), %r9
    movq 72(%rdi), %r10
    movq 80(%rdi), %r11
    movq 88(%rdi), %r12
    movq 96(%rdi), %r13
    movq 104(%rdi), %r14
    movq 112(%rdi), %r15
    movq 40(%rdi), %rdi
    ud2
    pushfq
    pushq %rdi
    movq 16(%rsp), %rdi
    movq %rax, 0(%rdi)
    movq %rbx, 8(%rdi)
    movq %rcx, 16(%rdi)
    movq %rdx, 24(%rdi)
    movq %rsi, 32(%rdi)
    movq %rbp, 48(%rdi)
    movq %r8, 56(%rdi)
    movq %r9, 64(%rdi)
    movq %r10, 72(%rdi)
    movq %r11, 80(%rdi)
    movq %r12, 88(%rdi)
    movq %r13, 96(%rdi)
    movq %r14, 104(%rdi)
    movq %r15, 112(%rdi)
    popq 40(%rdi)
    popq 120(%rdi)
    cld
    popq %rsi
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret
.size fuzz_trap_registers, .-fuzz_trap_registers
.globl fuzz_trap_load
.type fuzz_trap_load,@function
fuzz_trap_load:
    movq (%rdi), %rax
    ret
.size fuzz_trap_load, .-fuzz_trap_load
.globl fuzz_trap_divide
.type fuzz_trap_divide,@function
fuzz_trap_divide:
    movq %rdi, %rax
    xorl %edx, %edx
    divq %rsi
    ret
.size fuzz_trap_divide, .-fuzz_trap_divide
.popsection
)");

[[noreturn]] void trap_entry(TrapArea* area) {
    trapabi::Record& r = area->record;
    ++area->traps;
    if (r.kind == trapabi::KIND_TICK) {
        ++area->ticks;
        if (area->ticks == TICKS_WANTED) *reinterpret_cast<volatile u32*>(r.rdi) = 1;
    } else if (r.kind == trapabi::KIND_SYSCALL) {
        ++area->syscalls;
        r.rax = r.rax * 3 + r.rdi;
    } else if (area->escape_to != 0) {
        r.rdi = r.rip;
        r.rsp = ((r.rsp - 256) & ~15ull) - 8;
        r.rip = area->escape_to;
        area->escape_to = 0;
    } else if (r.vector == 6) {
        r.rip += 2;
    } else if (r.vector == 14) {
        area->last_address = r.address;
        area->last_error = r.error;
        r.rax = 0xFA17;
        r.rip += 3;
    } else if (r.vector == 0) {
        r.rax = 0xD1F;
        r.rip += 3;
    } else {
        Line l;
        l.add("[fuzz] the trap handler met exception ");
        l.add(r.vector);
        l.add(" at ");
        l.hex(r.rip);
        l.add(" error ");
        l.hex(r.error);
        l.flush();
        sys::exit(90);
    }
    sys::trap_return(&r);
    sys::exit(91);
}

u64 trap_area_at(u32 index) { return TRAP_AREAS + index * 8192ull; }

bool take_traps(u32 index) {
    TrapArea* area = reinterpret_cast<TrapArea*>(trap_area_at(index));
    *area = TrapArea{};
    return sys::trap_thread(reinterpret_cast<u64>(area), trap_area_at(index) + 8192) == 0;
}

bool guest_code() {
    const u8 code[] = { 0x89, 0xF8, 0x89, 0xF7, 0x0F, 0x05, 0xC3 };
    const u8 spin[] = { 0x48, 0x89, 0xF0, 0x83, 0x3F, 0x00, 0x74, 0xFB, 0xC3 };
    u64 vmo = 0;
    if (sys::vmo_create(1, &vmo) != 0 || sys::vm_map(vmo, GUEST, 0, 1, 3) != static_cast<i64>(GUEST)) return false;
    for (u32 i = 0; i < sizeof(code); ++i) reinterpret_cast<u8*>(GUEST)[i] = code[i];
    for (u32 i = 0; i < sizeof(spin); ++i) reinterpret_cast<u8*>(GUEST)[SPIN_AT + i] = spin[i];
    sys::handle_close(vmo);
    return sys::vm_protect(GUEST, 1, 5) == 0;
}

using GuestCall = u64 (*)(u32 number, u32 argument);

bool trap_areas() {
    u64 vmo = 0;
    constexpr u64 PAGES = 2 * (TRAP_THREADS + 1);
    if (sys::vmo_create(PAGES, &vmo) != 0 || sys::vm_map(vmo, TRAP_AREAS, 0, PAGES, 3) != static_cast<i64>(TRAP_AREAS)) return false;
    sys::handle_close(vmo);
    return take_traps(0);
}

bool host_everything(u64 wants) { return sys::trap_host(reinterpret_cast<u64>(&trap_entry), CODE_BASE, HOST_BYTES, wants) == 0; }

void escaped(u64 came_from) {
    bool nested = came_from != 0 && fuzz_trap_load(reinterpret_cast<const u64*>(24)) == 0xFA17;
    sys::exit(nested ? TRAPS_STATUS : 92);
}

void trap_worker(u64 index) {
    if (!take_traps(static_cast<u32>(index))) sys::thread_exit(1);
    TrapArea* area = reinterpret_cast<TrapArea*>(trap_area_at(static_cast<u32>(index)));
    GuestCall guest = reinterpret_cast<GuestCall>(GUEST);
    u64 wrong = 0;
    for (u32 i = 0; i < TRAP_ROUNDS; ++i) {
        u64 address = 0x1000 * index + 8 * (i % 64);
        if (fuzz_trap_load(reinterpret_cast<const u64*>(address)) != 0xFA17 || area->last_address != address) ++wrong;
        if (guest(i, static_cast<u32>(index)) != i * 3 + index) ++wrong;
    }
    if (area->traps != 2 * TRAP_ROUNDS || area->syscalls != TRAP_ROUNDS) ++wrong;
    sys::thread_exit(wrong ? 1 : 0);
}

i32 narrow();

i32 traps(u64 variant) {
    if (variant == 3) return narrow();
    if (!guest_code() || !trap_areas()) return 1;
    TrapArea* area = reinterpret_cast<TrapArea*>(trap_area_at(0));
    GuestCall guest = reinterpret_cast<GuestCall>(GUEST);
    u64 entry = reinterpret_cast<u64>(&trap_entry);
    if (variant == 1) {
        if (!host_everything(trapabi::WANT_ALL) || sys::trap_thread(0, 0) != 0) return 2;
        guest(SYS_GETTID, 0);
        return 3;
    }
    if (variant == 2) {
        if (!host_everything(trapabi::WANT_ALL)) return 2;
        area->escape_to = 0;
        sys::trap_host(reinterpret_cast<u64>(&fuzz_trap_load), CODE_BASE, HOST_BYTES, trapabi::WANT_FAULTS);
        area->record.kind = 0;
        fuzz_trap_load(reinterpret_cast<const u64*>(16));
        sys::exit(3);
    }
    if (sys::trap_host(entry, CODE_BASE, HOST_BYTES, 8) != ERR_INVAL || sys::trap_host(entry, CODE_BASE, 0, 3) != ERR_INVAL ||
        sys::trap_host(GUEST, CODE_BASE, HOST_BYTES, 3) != ERR_INVAL || sys::trap_host(entry, CODE_BASE, USER_LIMIT, 3) != ERR_INVAL ||
        sys::trap_host(GUEST, GUEST, 4096, 2) != ERR_INVAL)
        return 4;
    if (sys::trap_thread(8, trap_area_at(1)) != ERR_INVAL || sys::trap_thread(trap_area_at(0), 0) != ERR_INVAL ||
        sys::trap_thread(USER_LIMIT, trap_area_at(1)) != ERR_INVAL)
        return 5;
    if (guest(SYS_GETTID, 0) != static_cast<u64>(sys::gettid())) return 6;
    if (!host_everything(trapabi::WANT_ALL)) return 7;

    Registers in, out;
    for (u32 i = 0; i < 15; ++i) in.value[i] = 0x0101010101010101ull * (i + 1) ^ 0xA5000000000000A5ull;
    const u64 flags[] = { 0x8D5, 0, 0xC01, 0x8C4 };
    for (u64 f : flags) {
        in.flags = f;
        fuzz_trap_registers(&in, &out);
        for (u32 i = 0; i < 15; ++i)
            if (out.value[i] != in.value[i]) return 10 + static_cast<i32>(i);
        if ((out.flags & trapabi::FLAGS_KEPT) != f) return 30;
    }
    if (area->traps != 4 || area->syscalls != 0) return 31;
    if (fuzz_trap_load(reinterpret_cast<const u64*>(0x1238)) != 0xFA17 || area->last_address != 0x1238 || area->last_error != 4) return 32;
    if (fuzz_trap_load(reinterpret_cast<const u64*>(0xFFFF800000001000ull)) != 0xFA17 || area->last_address != 0xFFFF800000001000ull || area->last_error != 5) return 33;
    if (fuzz_trap_divide(7, 0) != 0xD1F || fuzz_trap_divide(42, 6) != 7) return 34;

    if (guest(SYS_EXIT, 5) != 5 || guest(SYS_GETTID, 1) != SYS_GETTID * 3 + 1 || guest(SYS_TRAP_HOST, 0) != SYS_TRAP_HOST * 3 || guest(0x2000004, 9) != 0x2000004ull * 3 + 9) return 35;
    if (area->syscalls != 4) return 36;

    trapabi::Record bad = area->record;
    bad.rip = USER_LIMIT;
    if (sys::trap_return(&bad) != ERR_INVAL) return 37;
    bad.rip = 0;
    if (sys::trap_return(&bad) != ERR_INVAL || sys::trap_return(reinterpret_cast<const void*>(16)) != ERR_FAULT) return 38;

    u64 stacks = 0;
    if (sys::vmo_create(TRAP_THREADS * 2, &stacks) != 0 || sys::vm_map(stacks, THREAD_STACKS, 0, TRAP_THREADS * 2, 3) != static_cast<i64>(THREAD_STACKS)) return 39;
    u8* closed = reinterpret_cast<u8*>(THREAD_STACKS);
    closed[8] = 0x5A;
    u64 now_record = THREAD_STACKS + 64;
    if (sys::vm_protect(THREAD_STACKS, 1, 0) != 0) return 44;
    if (fuzz_trap_load(reinterpret_cast<const u64*>(THREAD_STACKS + 8)) != 0xFA17 || area->last_address != THREAD_STACKS + 8 || area->last_error != 5) return 45;
    if (sys::clock(reinterpret_cast<void*>(now_record)) != ERR_FAULT) return 46;
    if (sys::vm_protect(THREAD_STACKS, 1, 3) != 0 || closed[8] != 0x5A || sys::clock(reinterpret_cast<void*>(now_record)) != 0) return 47;

    i64 tids[TRAP_THREADS];
    for (u32 i = 0; i < TRAP_THREADS; ++i) tids[i] = sys::thread_create(&trap_worker, THREAD_STACKS + (i + 1) * 8192 - 8, i + 1);
    for (i64 tid : tids)
        if (tid <= 0 || sys::thread_join(static_cast<u64>(tid)) != 0) return 40;

    if (!host_everything(trapabi::WANT_KNOWN) || guest(SYS_GETTID, 1) != SYS_GETTID * 3 + 1) return 48;
    volatile u32 stop = 0;
    const u64 spun = reinterpret_cast<u64 (*)(volatile u32*, u64)>(GUEST + SPIN_AT)(&stop, 0x5A5A5A5A5A5A5A5Aull);
    if (spun != 0x5A5A5A5A5A5A5A5Aull || area->ticks != TICKS_WANTED) return 49;
    if (sys::trap_host(0, 0, 0, 0) != 0 || guest(SYS_GETTID, 0) != static_cast<u64>(sys::gettid())) return 41;
    if (!host_everything(trapabi::WANT_ALL)) return 42;
    area->escape_to = reinterpret_cast<u64>(&escaped);
    asm volatile("ud2");
    return 43;
}

constexpr i32 NARROW_STATUS = 83;
constexpr u32 NARROW_WATCHERS = 3;
constexpr u32 NARROW_TRAPS = 7;
constexpr u32 NARROW_STACK = 4096;

struct NarrowWatch {
    u32 fs_word, gs_word, stop, wrong, rounds;
};

struct NarrowSeen {
    u64 vector, error, address, code, rip, rsp;
    u8 opcode;
};

extern "C" u32 fuzz_narrow_go(void (*program)(), u8* stack_top, void* argument);
extern "C" void fuzz_narrow_traps();
extern "C" void fuzz_narrow_watch();
extern "C" void fuzz_selectors(u64 ds, u64 es, u64 fs, u64 gs);
extern "C" u64 fuzz_selectors_now();

asm(R"(
.pushsection .text
.globl fuzz_narrow_go
fuzz_narrow_go:
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, (%rsi)
    movq %rsi, %rsp
    pushq $0x2B
    pushq %rdi
    lretq
fuzz_narrow_back:
    movl %esp, %esp
    movq (%rsp), %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    movl %eax, %eax
    ret
.globl fuzz_selectors
fuzz_selectors:
    movl %edi, %ds
    movl %esi, %es
    movl %edx, %fs
    movl %ecx, %gs
    ret
.globl fuzz_selectors_now
fuzz_selectors_now:
    movl %gs, %eax
    shlq $16, %rax
    movl %fs, %ecx
    orq %rcx, %rax
    shlq $16, %rax
    movl %es, %ecx
    orq %rcx, %rax
    shlq $16, %rax
    movl %ds, %ecx
    orq %rcx, %rax
    ret
.code32
.globl fuzz_narrow_traps
fuzz_narrow_traps:
    movl $0x11111111, %ebx
    movl $0x82222222, %esi
    movl $0xC3333333, %edi
    movl $0xF4444444, %ebp
    ud2
    .byte 0x0F, 0x05
    .byte 0x0F, 0x34
    int $0x80
    int3
    movl $0x63, %eax
    movl %eax, %gs
    movl 0x1238, %eax
    movl %eax, (%edx)
    movl %ebx, 4(%edx)
    movl %esi, 8(%edx)
    movl %edi, 12(%edx)
    movl %ebp, 16(%edx)
    movl %esp, 20(%edx)
    ljmp $0x23, $fuzz_narrow_back
.globl fuzz_narrow_watch
fuzz_narrow_watch:
1:  movl %fs:0, %eax
    cmpl (%edx), %eax
    jne 3f
    movl %gs:0, %eax
    cmpl 4(%edx), %eax
    jne 3f
    movl %ds, %eax
    movl %es, %ecx
    andl %ecx, %eax
    movl %fs, %ecx
    andl %ecx, %eax
    movl %gs, %ecx
    andl %ecx, %eax
    cmpl $0x1B, %eax
    jne 3f
    pushl %es
    popl %es
    incl 16(%edx)
2:  cmpl $0, 8(%edx)
    je 1b
    ljmp $0x23, $fuzz_narrow_back
3:  incl 12(%edx)
    jmp 2b
.code64
.popsection
)");

alignas(16) u8 g_narrow_stack[NARROW_WATCHERS + 1][NARROW_STACK];
u32 g_narrow_words[NARROW_WATCHERS + 1][2];
NarrowWatch g_narrow_watch[NARROW_WATCHERS];
NarrowSeen g_narrow_seen[NARROW_TRAPS + 1];
u32 g_narrow_count = 0;

u8* narrow_top(u32 index) { return g_narrow_stack[index] + NARROW_STACK - 16; }

[[noreturn]] void narrow_entry(TrapArea* area) {
    trapabi::Record& r = area->record;
    const u8* at = reinterpret_cast<const u8*>(r.rip);
    if (g_narrow_count > NARROW_TRAPS || r.kind != trapabi::KIND_FAULT || r.rip >= LOW_LIMIT) sys::exit(93);
    g_narrow_seen[g_narrow_count++] = { r.vector, r.error, r.address, r.code, r.rip, r.rsp, at[0] == 0x0F ? at[1] : at[0] };
    r.rip += at[0] == 0xCC ? 1 : at[0] == 0xA1 ? 5 : 2;
    if (r.vector == 14) r.rax = 0xFA17;
    sys::trap_return(&r);
    sys::exit(94);
}

bool narrow_segments(u32 index) {
    fuzz_selectors(0x1B, 0x1B, 0x1B, 0x1B);
    return sys::call(SYS_SET_FS_BASE, reinterpret_cast<u64>(&g_narrow_words[index][0])) == 0 && sys::call(SYS_SET_GS_BASE, reinterpret_cast<u64>(&g_narrow_words[index][1])) == 0;
}

void narrow_watcher(u64 index) {
    if (!narrow_segments(static_cast<u32>(index))) sys::thread_exit(1);
    fuzz_narrow_go(&fuzz_narrow_watch, narrow_top(static_cast<u32>(index)), &g_narrow_watch[index]);
    sys::thread_exit(0);
}

i32 narrow() {
    constexpr u64 SPAN_NS = 200000000;
    if (!trap_areas()) return 1;
    TrapArea* area = reinterpret_cast<TrapArea*>(trap_area_at(0));
    if (sys::trap_host(reinterpret_cast<u64>(&narrow_entry), CODE_BASE, HOST_BYTES, trapabi::WANT_ALL) != 0) return 2;
    if (!narrow_segments(NARROW_WATCHERS)) return 3;
    static u32 left[6];
    fuzz_narrow_go(&fuzz_narrow_traps, narrow_top(NARROW_WATCHERS), left);
    if (left[0] != 0xFA17 || left[1] != 0x11111111 || left[2] != 0x82222222 || left[3] != 0xC3333333 || left[4] != 0xF4444444 || left[5] != reinterpret_cast<u64>(narrow_top(NARROW_WATCHERS))) return 4;
    static const u8 opcodes[NARROW_TRAPS] = { 0x0B, 0x05, 0x34, 0xCD, 0xCC, 0x8E, 0xA1 };
    static const u64 vectors[NARROW_TRAPS] = { 6, 6, 13, 13, 13, 13, 14 };
    static const u64 errors[NARROW_TRAPS] = { 0, 0, 0, 0x402, 0x1A, 0x60, 4 };
    if (g_narrow_count != NARROW_TRAPS) return 5;
    for (u32 i = 0; i < NARROW_TRAPS; ++i) {
        const NarrowSeen& s = g_narrow_seen[i];
        const bool sysenter = s.opcode == 0x34 && (s.vector == 6 || s.vector == 13);
        if (s.opcode != opcodes[i] || (s.vector != vectors[i] && !sysenter) || s.error != errors[i] || s.code != SELECTOR_USER_CODE32 || s.rsp != reinterpret_cast<u64>(narrow_top(NARROW_WATCHERS))) return 10 + static_cast<i32>(i);
    }
    if (g_narrow_seen[NARROW_TRAPS - 1].address != 0x1238) return 6;

    const u64 codes[] = { 0x08, 0x10, 0x1B, 0x20, 0x28, 0x33, 0x2B | 0x10000 };
    for (u64 code : codes) {
        trapabi::Record bad = area->record;
        bad.code = code;
        if (sys::trap_return(&bad) != ERR_INVAL) return 20;
    }
    trapabi::Record bad = area->record;
    bad.rip = LOW_LIMIT + 0x1000;
    if (sys::trap_return(&bad) != ERR_INVAL) return 21;
    bad = area->record;
    bad.rsp = LOW_LIMIT;
    if (sys::trap_return(&bad) != ERR_INVAL) return 22;
    bad = area->record;
    bad.reserved = 1;
    if (sys::trap_return(&bad) != ERR_INVAL) return 23;

    i64 tids[NARROW_WATCHERS];
    for (u32 i = 0; i < NARROW_WATCHERS; ++i) {
        g_narrow_words[i][0] = 0xF5000000u + i;
        g_narrow_words[i][1] = 0x65000000u + i;
        g_narrow_watch[i] = { g_narrow_words[i][0], g_narrow_words[i][1], 0, 0, 0 };
    }
    u64 stacks = 0;
    if (sys::vmo_create(NARROW_WATCHERS * 2, &stacks) != 0 || sys::vm_map(stacks, THREAD_STACKS, 0, NARROW_WATCHERS * 2, 3) != static_cast<i64>(THREAD_STACKS)) return 24;
    for (u32 i = 0; i < NARROW_WATCHERS; ++i) tids[i] = sys::thread_create(&narrow_watcher, THREAD_STACKS + (i + 1) * 8192 - 8, i);
    const u64 until = sys::clock_ns() + SPAN_NS;
    bool kept = true;
    static const u64 sets[][4] = { { 0, 0, 0, 0 }, { 0x1B, 0, 0x1B, 0 }, { 0x2B, 0x23, 0, 0x1B }, { 3, 2, 1, 0x18 } };
    for (u32 round = 0; sys::clock_ns() < until; ++round) {
        const u64* s = sets[round % 4];
        fuzz_selectors(s[0], s[1], s[2], s[3]);
        sys::call(SYS_SET_GS_BASE, 0x7000 + round);
        sys::yield();
        const u64 now = fuzz_selectors_now();
        for (u32 k = 0; k < 4; ++k) {
            const u64 one = now >> (16 * k) & 0xFFFF;
            kept = kept && (one == s[k] || (s[k] < 4 && one == 0));
        }
        kept = kept && sys::call(SYS_GET_GS_BASE) == 0x7000 + round;
    }
    for (NarrowWatch& w : g_narrow_watch) __atomic_store_n(&w.stop, 1u, __ATOMIC_RELEASE);
    for (i64 tid : tids)
        if (tid <= 0 || sys::thread_join(static_cast<u64>(tid)) != 0) return 25;
    for (const NarrowWatch& w : g_narrow_watch)
        if (w.wrong != 0 || w.rounds == 0) return 26;
    return kept ? NARROW_STATUS : 27;
}

void hostile_flags() {
    constexpr u64 SPAN_NS = 150000000;
    u64 before[64], after[64];
    for (u32 i = 0; i < 64; ++i) before[i] = after[i] = rnd();
    u64 until = sys::clock_ns() + SPAN_NS;
    u32 rounds = 0;
    while (sys::clock_ns() < until) {
        u64 spins = 200000;
        asm volatile("leaq -128(%%rsp), %%rsp\n pushfq\n orq $0x40400, (%%rsp)\n popfq\n 1: decq %0\n jnz 1b\n pushfq\n andq $~0x40400, (%%rsp)\n popfq\n leaq 128(%%rsp), %%rsp\n" : "+r"(spins) :: "cc", "memory");
        ++rounds;
    }
    bool same = true;
    for (u32 i = 0; i < 64; ++i) same = same && before[i] == after[i];
    check(rounds > 0 && same, "running with the direction and alignment flags set across timer interrupts harms nothing");
}

void trap_model() {
    u64 self = 0;
    if (f_open(g_apps_dir, "sysfuzz", R_READ | R_EXEC, &self) != 0) {
        check(false, "the fuzzer can open its own file for the trap tests");
        return;
    }
    const char* variants[] = { "0", "1", "2", "3" };
    const i64 want[] = { TRAPS_STATUS, fault_status(6), fault_status(14), NARROW_STATUS };
    const char* what[] = { "faults and system calls of a guest reach its host and return with every register in place",
                           "a guest's system call on a thread with no trap area ends the process instead of running",
                           "a fault inside the trap handler ends the process",
                           "32-bit code runs beside 64-bit code, keeps its segments, and reaches its host with every fault" };
    for (u32 i = 0; i < 4; ++i) {
        u64 h = 0;
        i64 st = -1;
        bool good = start_self(self, "traps", variants[i], &h) == 0 && process_exit_status(h, &st) && st == want[i];
        check(good, what[i]);
        if (!good) {
            Line l;
            l.add("[fuzz] trap instance ");
            l.add(variants[i]);
            l.add(" ended with ");
            l.addi(st);
            l.flush();
        }
        sys::handle_close(h);
    }
    sys::handle_close(self);
}

extern "C" i64 aphelion_main(u64 argument, u64 second) {
    if (argument == 0 && second == 0) return thread_limits();
    if (argument != 0) {
        i64 info = sys::call(SYS_HANDLE_INFO, argument);
        if (info >= 0 && handleabi::info_kind(static_cast<u64>(info)) == NODE_KIND_FOLDER) {
            g_scratch_dir = argument;
            g_apps_dir = second;
            read_seed();
        } else {
            begin::Start& start = g_start;
            if (!begin::receive(argument, &start)) return 100;
            if (start.parsed.argc == 3 && same_text(start.parsed.argv[1], "storm")) return storm(parse_number(start.parsed.argv[2]));
            if (start.parsed.argc == 3 && same_text(start.parsed.argv[1], "slots")) return thread_slots();
            if (start.parsed.argc == 3 && same_text(start.parsed.argv[1], "traps")) return traps(parse_number(start.parsed.argv[2]));
            if (start.parsed.argc > 1) {
                g_user_seed = parse_number(start.parsed.argv[1]);
                g_seed ^= g_user_seed * 0x9E3779B97F4A7C15ull;
            }
            for (u64& h : start.handle) {
                if (h) sys::handle_close(h);
                h = 0;
            }
            output::g_out = output::g_errors = output::Sink{};
        }
    }
    if (g_apps_dir) open_programs();
    g_capacity_pairs = capacity_pairs();
    check(g_capacity_pairs >= 32, "a fresh process can create at least 32 channels");
    edges();
    atomic_copy();
    bad_pointer_leaks();
    sweep();
    if (g_scratch_dir) files_consistency();
    check(capacity_pairs() == g_capacity_pairs, "a sweep of garbage calls must not leak handle slots");
    race_remap();
    race_handles();
    returning_thread();
    channel_model();
    if (g_scratch_dir) files_model();
    if (g_scratch_dir) large_transfers();
    if (g_scratch_dir) listing_budget();
    nanosecond_clock();
    hostile_flags();
    pipe_model();
    cord_model();
    if (g_apps_dir) {
        process_model();
        own_usage();
        thread_limits_in_child();
        trap_model();
        kill_storm();
    }

    u32 never = 0;
    for (u32 nr = 0; nr < SYS_COUNT; ++nr)
        if (!g_succeeded[nr]) ++never;
    Line l;
    l.add("[fuzz] ");
    l.add(g_calls);
    l.add(" calls, ");
    l.add(g_register_checks);
    l.add(" register checks, ");
    l.add(g_anomalies);
    l.add(" anomalies, ");
    l.add(g_failed_checks);
    l.add(" failed checks, ");
    l.add(static_cast<u64>(SYS_COUNT - never));
    l.add(" of ");
    l.add(static_cast<u64>(SYS_COUNT));
    l.add(" syscalls succeeded at least once, seed ");
    l.add(g_user_seed);
    l.flush();
    if (g_budget_hit) {
        Line budget;
        budget.add("[fuzz] time budget reached, fewer rounds than planned in:");
        if (g_budget_hit & BUDGET_SWEEP) budget.add(" sweep");
        if (g_budget_hit & BUDGET_REMAP) budget.add(" remap-race");
        if (g_budget_hit & BUDGET_HANDLES) budget.add(" handle-race");
        if (g_budget_hit & BUDGET_STORM) budget.add(" kill-storm");
        budget.flush();
    }
    Line never_line;
    never_line.add("[fuzz] never succeeded:");
    for (u32 nr = 0; nr < SYS_COUNT; ++nr) {
        if (g_succeeded[nr]) continue;
        never_line.add(" ");
        never_line.add(static_cast<u64>(nr));
    }
    never_line.flush();
    u64 bad = g_anomalies + g_failed_checks;
    return bad == 0 ? 0 : static_cast<i64>(bad < 99 ? bad : 99);
}
