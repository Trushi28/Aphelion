#pragma once
#include <cosmos/types.hpp>

namespace nsclock {

constexpr u32 WANTED_HANDOFFS = 200;
constexpr u32 TURN_PAUSES = 2000;

struct WarpCheck {
    u64 lock;
    u64 last;
    u64 last_owner;
    u64 warps;
    u64 worst;

    bool step(u64 owner, u64 (*read)()) {
        while (__atomic_exchange_n(&lock, 1, __ATOMIC_ACQUIRE)) __builtin_ia32_pause();
        u64 now = read();
        bool handoff = last_owner != 0 && last_owner != owner;
        if (now < last) {
            ++warps;
            if (last - now > worst) worst = last - now;
        } else {
            last = now;
        }
        __atomic_store_n(&last_owner, owner, __ATOMIC_RELAXED);
        __atomic_store_n(&lock, 0, __ATOMIC_RELEASE);
        return handoff;
    }

    void let_others(u64 owner) const {
        for (u32 i = 0; i < TURN_PAUSES && __atomic_load_n(&last_owner, __ATOMIC_RELAXED) == owner; ++i) __builtin_ia32_pause();
    }
};

struct Rate {
    u64 tsc_base;
    u64 ns_base;
    u64 mult;
};

constexpr u64 mult_for(u64 khz) { return khz ? (1000000ull << 32) / khz : 0; }

constexpr u64 scale(u64 ticks, u64 mult) { return static_cast<u64>((static_cast<unsigned __int128>(ticks) * mult) >> 32); }

constexpr u64 at(const Rate& r, u64 tsc) { return r.ns_base + (tsc > r.tsc_base ? scale(tsc - r.tsc_base, r.mult) : 0); }

constexpr Rate retune(const Rate& r, u64 tsc, u64 khz) { return { tsc, at(r, tsc), mult_for(khz) }; }

void watch_boot_core();
void check_core(u32 core);
bool all_compared();
void start(bool invariant);
void refine();
void poll();
bool uses_tsc();
bool has_counter();
u64 now();
bool selftest();

}
