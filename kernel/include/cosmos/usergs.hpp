#pragma once
#include <cosmos/types.hpp>

namespace usergs {

constexpr u32 MSR_FS_BASE = 0xC0000100;
constexpr u32 MSR_KERNEL_GS_BASE = 0xC0000102;

struct Selectors {
    u16 ds = 0, es = 0, fs = 0, gs = 0;
    constexpr bool operator==(const Selectors&) const = default;
};

template <typename Cpu>
inline void switch_selectors(Cpu& cpu, bool old_is_user, Selectors* old_slot, bool next_is_user, const Selectors& want, u64 fs_base, u64 gs_base) {
    if (!old_is_user && !next_is_user) return;
    const Selectors live = cpu.read();
    if (old_is_user) *old_slot = live;
    if (!next_is_user || live == want) return;
    if (live.ds != want.ds) cpu.load_ds(want.ds);
    if (live.es != want.es) cpu.load_es(want.es);
    if (live.fs != want.fs) cpu.load_fs(want.fs, fs_base);
    if (live.gs != want.gs) cpu.load_gs(want.gs, gs_base);
}

constexpr bool base_ok(u64 base, u64 limit) { return base < limit; }

template <typename Msr>
inline void switch_to(Msr& msr, bool old_is_user, u64* old_slot, bool next_is_user, u64 next_value) {
    if (!old_is_user && !next_is_user) return;
    u64 live = 0;
    if (old_is_user) {
        live = msr.read();
        *old_slot = live;
    }
    u64 want = next_is_user ? next_value : 0;
    if (old_is_user && live == want) return;
    msr.write(want);
}

}
