#include <cosmos/nsclock.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/cpu.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/timesrc.hpp>

namespace nsclock {

namespace {

constexpr u64 NS_PER_MS = 1000000;
constexpr u64 CHECK_GIVE_UP_TSC = 4000000000ull;

WarpCheck g_warp;
volatile u32 g_unchecked = 0;
volatile u32 g_checked = 0;
volatile u64 g_slowest = 0;
volatile u32 g_fewest = ~0u;

volatile u32 g_sequence = 0;
Rate g_rate{};
volatile bool g_tsc = false;
volatile bool g_shared = false;
volatile bool g_shared_wraps = false;
Rate g_shared_rate{};

u64 ordered_tsc() {
    cpu::lfence();
    u64 t = cpu::rdtsc();
    cpu::lfence();
    return t;
}

u64 read_scaled() {
    for (;;) {
        u32 before = __atomic_load_n(&g_sequence, __ATOMIC_ACQUIRE);
        if (before & 1) {
            cpu::pause();
            continue;
        }
        Rate r{ __atomic_load_n(&g_rate.tsc_base, __ATOMIC_RELAXED), __atomic_load_n(&g_rate.ns_base, __ATOMIC_RELAXED), __atomic_load_n(&g_rate.mult, __ATOMIC_RELAXED) };
        u64 tsc = ordered_tsc();
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&g_sequence, __ATOMIC_RELAXED) == before) return at(r, tsc);
    }
}

template <typename Next>
void change_rate(Next next) {
    u64 flags = cpu::irq_save();
    __atomic_add_fetch(&g_sequence, 1u, __ATOMIC_SEQ_CST);
    Rate r = next(g_rate, ordered_tsc());
    __atomic_store_n(&g_rate.tsc_base, r.tsc_base, __ATOMIC_RELAXED);
    __atomic_store_n(&g_rate.ns_base, r.ns_base, __ATOMIC_RELAXED);
    __atomic_store_n(&g_rate.mult, r.mult, __ATOMIC_RELAXED);
    __atomic_add_fetch(&g_sequence, 1u, __ATOMIC_SEQ_CST);
    cpu::irq_restore(flags);
}

}

void watch_boot_core() {
    (void)g_warp.step(1, &ordered_tsc);
    g_warp.let_others(1);
}

bool all_compared() { return g_unchecked == 0; }

void check_core(u32 core) {
    u64 started = cpu::rdtsc();
    u32 handoffs = 0;
    while (handoffs < WANTED_HANDOFFS && cpu::rdtsc() - started < CHECK_GIVE_UP_TSC) {
        if (g_warp.step(core + 2ull, &ordered_tsc)) ++handoffs;
        g_warp.let_others(core + 2ull);
    }
    u64 took = cpu::rdtsc() - started;
    u64 seen = g_slowest;
    while (took > seen && !__atomic_compare_exchange_n(&g_slowest, &seen, took, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {}
    u32 few = g_fewest;
    while (handoffs < few && !__atomic_compare_exchange_n(&g_fewest, &few, handoffs, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {}
    __atomic_add_fetch(handoffs >= WANTED_HANDOFFS ? &g_checked : &g_unchecked, 1u, __ATOMIC_ACQ_REL);
}

void start(bool invariant) {
    bool agreed = g_warp.warps == 0 && g_unchecked == 0;
    bool measured = timesrc::tsc_khz() != 0 && !timesrc::last().assumed;
    if (invariant && measured && agreed) {
        change_rate([](const Rate&, u64 tsc) { return Rate{ tsc, clock::uptime_ms() * NS_PER_MS, mult_for(timesrc::tsc_khz()) }; });
        __atomic_store_n(&g_tsc, true, __ATOMIC_RELEASE);
    } else if (timesrc::shared_counter() != timesrc::Source::None) {
        g_shared_wraps = timesrc::shared_counter_wraps();
        timesrc::start_shared();
        g_shared_rate = Rate{ timesrc::shared_ticks(), clock::uptime_ms() * NS_PER_MS, timesrc::shared_mult() };
        __atomic_store_n(&g_shared, true, __ATOMIC_RELEASE);
    }
    serial::printf("[clock] TSC %s, compared on %u further core(s): %lu step(s) backwards (worst %lu ticks), %u core(s) not compared, slowest %lu ticks, fewest hand-offs %u; nanoseconds come from the %s\n",
                   invariant ? "invariant" : "not invariant", g_checked, g_warp.warps, g_warp.worst, g_unchecked, g_slowest, g_checked + g_unchecked ? g_fewest : 0, g_tsc ? "TSC" : (g_shared ? timesrc::name(timesrc::shared_counter()) : "timer tick"));
}

void refine() {
    u64 before = timesrc::tsc_khz();
    u64 khz = timesrc::refine();
    if (khz == 0) {
        serial::writeln("[clock] the TSC frequency was not refined");
        return;
    }
    if (g_tsc) change_rate([khz](const Rate& old, u64 tsc) { return retune(old, tsc, khz); });
    serial::printf("[clock] TSC frequency refined from %lu to %lu kHz\n", before, khz);
}

bool uses_tsc() { return __atomic_load_n(&g_tsc, __ATOMIC_ACQUIRE); }

bool has_counter() { return uses_tsc() || __atomic_load_n(&g_shared, __ATOMIC_ACQUIRE); }

u64 now() {
    if (uses_tsc()) return read_scaled();
    if (__atomic_load_n(&g_shared, __ATOMIC_ACQUIRE)) return at(g_shared_rate, timesrc::shared_ticks());
    return clock::uptime_ms() * NS_PER_MS;
}

void poll() {
    if (__atomic_load_n(&g_shared, __ATOMIC_ACQUIRE) && g_shared_wraps) (void)timesrc::shared_ticks();
}

bool selftest() {
    u64 previous = now();
    for (u32 i = 0; i < 1000; ++i) {
        u64 t = now();
        if (t < previous) return false;
        previous = t;
    }
    return true;
}

}
