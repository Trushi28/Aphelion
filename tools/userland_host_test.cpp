#include <cosmos/types.hpp>
#include <cosmos/userabi.hpp>
#include <cosmos/usercopy.hpp>
#include <cosmos/usergs.hpp>
#include <cosmos/ringabort.hpp>
#include <cosmos/entrycheck.hpp>
#include <cosmos/procgroup.hpp>
#include <cosmos/slotpub.hpp>
#include <cosmos/handleabi.hpp>
#include <cosmos/vmregion.hpp>
#include <cosmos/apx.hpp>
#include <cosmos/fileabi.hpp>
#include <cosmos/startup.hpp>
#include <stdio.h>
#include <pthread.h>
#include <cosmos/trapabi.hpp>
#include <sched.h>

static int g_failures = 0;

static void expect(bool cond, const char* what) {
    printf("%-72s %s\n", what, cond ? "ok" : "FAIL");
    if (!cond) ++g_failures;
}

struct FakeSpace {
    static constexpr u64 LIMIT = 0x0000800000000000ull;
    static constexpr u64 PAGE = 4096;

    struct Page {
        u64 va;
        bool writable;
        u8 bytes[PAGE];
    };

    static constexpr u32 MAX_PAGES = 8;
    Page* pages[MAX_PAGES] = {};
    u32 count = 0;

    ~FakeSpace() { for (u32 i = 0; i < count; ++i) delete pages[i]; }

    Page* add(u64 va, bool writable) {
        Page* p = new Page{ va, writable, {} };
        pages[count++] = p;
        return p;
    }

    bool need_write = false;

    usercopy::Window window(u64 uva) {
        for (u32 i = 0; i < count; ++i) {
            Page* p = pages[i];
            if (uva >= p->va && uva < p->va + PAGE) {
                if (need_write && !p->writable) return { nullptr, 0 };
                return { p->bytes + (uva - p->va), p->va + PAGE - uva };
            }
        }
        return { nullptr, 0 };
    }
};

static void range_tests() {
    constexpr u64 L = FakeSpace::LIMIT;
    expect(usercopy::range_ok(0, 0, L), "range: an empty copy at zero is fine");
    expect(usercopy::range_ok(L, 0, L), "range: an empty copy exactly at the limit is fine");
    expect(!usercopy::range_ok(L + 1, 0, L), "range: starting past the limit is refused");
    expect(usercopy::range_ok(L - 8, 8, L), "range: ending exactly at the limit is fine");
    expect(!usercopy::range_ok(L - 8, 9, L), "range: one byte over the limit is refused");
    expect(!usercopy::range_ok(~0ull - 7, 16, L), "range: wrap-around is refused");
    expect(!usercopy::range_ok(0x1000, ~0ull, L), "range: an enormous length is refused");
    expect(!usercopy::range_ok(0xFFFF800000000000ull, 8, L), "range: a kernel-half pointer is refused");
}

static void copy_tests() {
    FakeSpace s;
    auto* a = s.add(0x400000, true);
    auto* b = s.add(0x401000, true);
    auto* c = s.add(0x402000, true);
    s.add(0x403000, false);
    for (u64 i = 0; i < 4096; ++i) { a->bytes[i] = static_cast<u8>(i); b->bytes[i] = static_cast<u8>(i + 7); }

    u8 out[64];
    expect(usercopy::copy_in(s, 0x400010, out, 16) && out[0] == 0x10 && out[15] == 0x1F, "copy_in: inside one page");
    expect(usercopy::copy_in(s, 0x400FF8, out, 16) && out[7] == static_cast<u8>(0xFF) && out[8] == 7,
           "copy_in: straddling two mapped pages");
    expect(!usercopy::copy_in(s, 0x403FF8, out, 16), "copy_in: running into an unmapped page fails");
    expect(!usercopy::copy_in(s, 0x404000, out, 1), "copy_in: an unmapped start fails");
    expect(usercopy::copy_in(s, 0x1234, out, 0), "copy_in: zero length never touches memory");
    expect(!usercopy::copy_in(s, 0xFFFF800000000000ull, out, 8), "copy_in: kernel pointer refused");
    expect(!usercopy::copy_in(s, FakeSpace::LIMIT - 4, out, 8), "copy_in: straddling the user limit refused");

    s.need_write = true;
    u8 payload[32];
    for (u32 i = 0; i < 32; ++i) payload[i] = static_cast<u8>(0xA0 + i);
    expect(usercopy::copy_out(s, 0x400FF0, payload, 32) && a->bytes[0xFF0] == 0xA0 && b->bytes[0xF] == 0xBF,
           "copy_out: writing across two writable pages");

    u8 more[32];
    __builtin_memset(more, 0x55, sizeof(more));
    expect(!usercopy::copy_out(s, 0x402FF0, more, 32), "copy_out: running into a read-only page fails");
    bool clean = true;
    for (u32 i = 0xFF0; i < 4096; ++i) if (c->bytes[i] != 0) clean = false;
    expect(clean, "copy_out: a refused write leaves the writable part untouched");

    FakeSpace t;
    auto* w = t.add(0x500000, true);
    t.add(0x501000, false);
    t.need_write = true;
    u8 fill[8192];
    __builtin_memset(fill, 0x77, sizeof(fill));
    bool refused = !usercopy::copy_out(t, 0x500800, fill, 4096);
    bool untouched = true;
    for (u32 i = 0; i < 4096; ++i) if (w->bytes[i] != 0) untouched = false;
    expect(refused && untouched, "copy_out: validates every page before writing the first byte");
}

static void abi_tests() {
    static_assert(userabi::SYS_COUNT == 51, "the native table has fifty-one entries in this series");
    static_assert(userabi::SYS_THREAD_CREATE == 8 && userabi::SYS_THREAD_EXIT == 9 && userabi::SYS_THREAD_JOIN == 10, "the thread calls follow the FS ones");
    static_assert(!userabi::is_fault_status(userabi::STATUS_KILLED), "a kill is not mistaken for a fault");
    static_assert(userabi::MAX_LIVE_THREADS <= userabi::MAX_THREAD_SLOTS && userabi::MAX_THREAD_SLOTS < procgroup::LIVE_MAX, "the thread limits fit the group word");
    static_assert(userabi::SYS_SET_GS_BASE == 4 && userabi::SYS_GET_GS_BASE == 5, "the GS base calls keep their numbers");
    static_assert(userabi::SYS_SET_FS_BASE == 6 && userabi::SYS_GET_FS_BASE == 7, "the FS base calls follow the GS ones");
    static_assert(usergs::MSR_FS_BASE == 0xC0000100 && usergs::MSR_KERNEL_GS_BASE == 0xC0000102, "the two base MSRs are the architectural ones");
    static_assert(userabi::USER_LIMIT == 0x0000800000000000ull, "the user limit is the bottom of the canonical hole");
    static_assert(userabi::is_fault_status(userabi::fault_status(14)), "a fault status is recognised");
    static_assert(!userabi::is_fault_status(0) && !userabi::is_fault_status(42) && !userabi::is_fault_status(-1),
                  "ordinary exit statuses are not mistaken for faults");
    static_assert(userabi::fault_vector(userabi::fault_status(13)) == 13, "the vector round-trips");
    expect(userabi::fault_status(14) == -270, "fault status for #PF is -270");
    expect(userabi::fault_status(0) == -256, "fault status for #DE is -256");
    expect(userabi::fault_status(13) == -269, "fault status for #GP is -269");
    expect(userabi::STACK_TOP % 4096 == 0 && userabi::CODE_BASE % 4096 == 0 && userabi::DATA_BASE % 4096 == 0,
           "the fixed user layout is page aligned");
    expect(userabi::STACK_TOP < 0x0000800000000000ull, "the user stack sits below the canonical hole");
    expect(userabi::CODE_BASE + userabi::MAX_CODE_PAGES * 4096ull <= userabi::DATA_BASE, "code and data regions do not overlap");
    expect((userabi::SYSCALL_FMASK & (1ull << 9)) && (userabi::SYSCALL_FMASK & (1ull << 10)) && (userabi::SYSCALL_FMASK & (1ull << 18)),
           "SFMASK clears IF, DF and AC on every syscall");
    expect((userabi::SYSRET_RFLAGS_KEEP & ((1ull << 9) | (1ull << 8) | (1ull << 14) | (1ull << 18) | (3ull << 12))) == 0,
           "sysret never carries IF, TF, NT, AC or IOPL back from user-controlled r11");
    expect(userabi::SELECTOR_USER_DATA == 0x1B && userabi::SELECTOR_USER_CODE == 0x23,
           "user selectors match the GDT order used by SYSRET");
    expect(userabi::sysret_stack_selector(userabi::STAR_VALUE) == userabi::SELECTOR_USER_DATA && userabi::sysret_code_selector(userabi::STAR_VALUE) == userabi::SELECTOR_USER_CODE,
           "STAR gives ring 3 its stack selector on a CPU that adds no privilege bits");
    expect(userabi::sysret_stack_selector((0x10ull << 48) | (0x08ull << 32)) != userabi::SELECTOR_USER_DATA,
           "the check rejects a STAR base without privilege bits, which only Intel tolerates");
}

struct FakeMsr {
    u64 value = 0;
    u32 reads = 0;
    u32 writes = 0;
    u64 read() { ++reads; return value; }
    void write(u64 v) { ++writes; value = v; }
};

static void gs_base_tests() {
    constexpr u64 L = userabi::USER_LIMIT;
    expect(usergs::base_ok(0, L), "gs base: zero is accepted");
    expect(usergs::base_ok(L - 1, L), "gs base: the last canonical user address is accepted");
    expect(!usergs::base_ok(L, L), "gs base: the first address of the canonical hole is refused");
    expect(!usergs::base_ok(0xFFFF800000000000ull, L), "gs base: a kernel-half address is refused");
    expect(!usergs::base_ok(~0ull, L), "gs base: all ones is refused");

    {
        FakeMsr m;
        u64 slot = 111;
        usergs::switch_to(m, false, &slot, false, 0);
        expect(m.reads == 0 && m.writes == 0 && slot == 111, "gs switch: kernel to kernel never touches the MSR");
    }
    {
        FakeMsr m;
        u64 slot = 0;
        usergs::switch_to(m, false, &slot, true, 0x7000);
        expect(m.value == 0x7000 && m.reads == 0 && m.writes == 1, "gs switch: kernel to user loads the user value without reading");
    }
    {
        FakeMsr m;
        m.value = 0x5000;
        u64 slot = 0;
        usergs::switch_to(m, true, &slot, false, 0xDEAD);
        expect(slot == 0x5000 && m.value == 0, "gs switch: user to kernel saves the live value and clears the MSR");
    }
    {
        FakeMsr m;
        m.value = 0;
        u64 slot = 9;
        usergs::switch_to(m, true, &slot, false, 0);
        expect(slot == 0 && m.writes == 0, "gs switch: user to kernel with a zero base skips the write");
    }
    {
        FakeMsr m;
        m.value = 0x5000;
        u64 slot = 0;
        usergs::switch_to(m, true, &slot, true, 0x5000);
        expect(slot == 0x5000 && m.reads == 1 && m.writes == 0, "gs switch: user to user with an equal base skips the write");
    }
    {
        FakeMsr m;
        m.value = 0x5000;
        u64 slot = 0;
        usergs::switch_to(m, true, &slot, true, 0x6000);
        expect(slot == 0x5000 && m.value == 0x6000 && m.writes == 1, "gs switch: user to user saves one base and loads the other");
    }
    {
        FakeMsr m;
        m.value = 0x5000;
        u64 slot = 0;
        usergs::switch_to(m, false, &slot, true, 0);
        expect(m.value == 0 && m.writes == 1, "gs switch: a new user thread never inherits a stale base from a kernel thread's MSR state");
    }
}

struct ModelThread {
    bool user;
    u64 slot;
    u64 expected;
    int on_core;
};

static u64 next_random(u64& s) {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return s;
}

static void gs_model_test() {
    constexpr u32 CORES = 4;
    constexpr u32 THREADS = 12;
    constexpr u32 STEPS = 400000;
    FakeMsr msr[CORES];
    ModelThread t[THREADS];
    int running[CORES];
    for (u32 i = 0; i < THREADS; ++i) t[i] = { (i % 3) != 0, 0, 0, -1 };
    for (u32 c = 0; c < CORES; ++c) running[c] = -1;

    u64 rng = 0x9E3779B97F4A7C15ull;
    bool leaked = false;
    bool lost = false;
    bool kernel_dirty = false;
    u64 switches = 0;

    for (u32 step = 0; step < STEPS; ++step) {
        u32 c = static_cast<u32>(next_random(rng) % CORES);
        u32 pick = static_cast<u32>(next_random(rng) % THREADS);
        if (t[pick].on_core >= 0) continue;

        int old = running[c];
        bool old_user = old >= 0 && t[old].user;
        u64 dummy = 0;
        u64* old_slot = old >= 0 ? &t[old].slot : &dummy;
        usergs::switch_to(msr[c], old_user, old_slot, t[pick].user, t[pick].slot);
        if (old >= 0) {
            t[old].on_core = -1;
            if (old_user && t[old].slot != t[old].expected) lost = true;
        }
        t[pick].on_core = static_cast<int>(c);
        running[c] = static_cast<int>(pick);
        ++switches;

        u64 want = t[pick].user ? t[pick].expected : 0;
        if (msr[c].value != want) {
            if (t[pick].user) leaked = true;
            else kernel_dirty = true;
        }

        if (t[pick].user && (next_random(rng) & 3) == 0) {
            u64 v = next_random(rng) & (userabi::USER_LIMIT - 1);
            msr[c].write(v);
            t[pick].expected = v;
        }
    }
    expect(switches > STEPS / 4, "gs model: the randomised schedule performed a meaningful number of switches");
    expect(!leaked, "gs model: every user thread always runs with its own base after any switch");
    expect(!kernel_dirty, "gs model: a kernel thread never runs with a user base left in the MSR");
    expect(!lost, "gs model: a base set by a thread is saved exactly when it is switched out");
}

static void fs_gs_pair_model_test() {
    constexpr u32 CORES = 4;
    constexpr u32 THREADS = 12;
    constexpr u32 STEPS = 300000;
    struct Pair { FakeMsr gs; FakeMsr fs; };
    struct Thr { bool user; u64 gs_slot; u64 fs_slot; u64 gs_want; u64 fs_want; int on_core; };
    Pair msr[CORES];
    Thr t[THREADS];
    int running[CORES];
    for (u32 i = 0; i < THREADS; ++i) t[i] = { (i % 3) != 0, 0, 0, 0, 0, -1 };
    for (u32 c = 0; c < CORES; ++c) running[c] = -1;
    u64 rng = 0xD1B54A32D192ED03ull;
    bool crossed = false, leaked = false, dirty = false;
    for (u32 step = 0; step < STEPS; ++step) {
        u32 c = static_cast<u32>(next_random(rng) % CORES);
        u32 pick = static_cast<u32>(next_random(rng) % THREADS);
        if (t[pick].on_core >= 0) continue;
        int old = running[c];
        bool old_user = old >= 0 && t[old].user;
        u64 dg = 0, df = 0;
        usergs::switch_to(msr[c].gs, old_user, old >= 0 ? &t[old].gs_slot : &dg, t[pick].user, t[pick].gs_slot);
        usergs::switch_to(msr[c].fs, old_user, old >= 0 ? &t[old].fs_slot : &df, t[pick].user, t[pick].fs_slot);
        if (old >= 0) t[old].on_core = -1;
        t[pick].on_core = static_cast<int>(c);
        running[c] = static_cast<int>(pick);
        if (t[pick].user) {
            if (msr[c].gs.value != t[pick].gs_want || msr[c].fs.value != t[pick].fs_want) leaked = true;
            if (t[pick].gs_want == t[pick].fs_want && t[pick].gs_want != 0) crossed = true;
        } else if (msr[c].gs.value != 0 || msr[c].fs.value != 0) {
            dirty = true;
        }
        if (t[pick].user && (next_random(rng) & 3) == 0) {
            u64 g = (next_random(rng) & (userabi::USER_LIMIT - 1)) | 1;
            u64 f = (next_random(rng) & (userabi::USER_LIMIT - 1)) | 2;
            if (next_random(rng) & 1) { msr[c].gs.write(g); t[pick].gs_want = g; }
            else { msr[c].fs.write(f); t[pick].fs_want = f; }
        }
    }
    expect(!leaked, "fs/gs model: each user thread always runs with both of its own bases, whichever one changed last");
    expect(!dirty, "fs/gs model: a kernel thread never runs with either user base loaded");
    expect(!crossed, "fs/gs model: writing one base never changes the other");
}

using ringabort::Action;

static ringabort::Mce base_mce() {
    ringabort::Mce m{};
    m.mcg_status = ringabort::MCG_MCIP | ringabort::MCG_EIPV | ringabort::MCG_RIPV;
    m.banks = 4;
    m.phys_mask = ringabort::phys_mask(48);
    return m;
}

static constexpr u64 UC_OWNED = ringabort::STATUS_VAL | ringabort::STATUS_UC | ringabort::STATUS_ADDRV;

static void abort_policy_tests() {
    static_assert(ringabort::on_nmi(true) == Action::Resume, "an NMI in ring 3 is not the process's fault");
    static_assert(ringabort::on_nmi(false) == Action::Panic, "an unexpected NMI in ring 0 is still fatal");
    static_assert(ringabort::on_double_fault(true) == Action::Kill, "a double fault in ring 3 ends the process");
    static_assert(ringabort::on_double_fault(false) == Action::Panic, "a double fault in ring 0 is fatal");
    static_assert(ringabort::nmi_latch_assert(0xC1, ringabort::NMI_CLEAR_SERR) == 0x05,
                  "asserting the SERR clear bit keeps only the low control bits and adds the clear bit");
    static_assert(ringabort::nmi_latch_release(0xC5, ringabort::NMI_CLEAR_SERR) == 0x01,
                  "releasing the SERR clear bit leaves the other control bits as read");
    static_assert((ringabort::nmi_latch_assert(0xCD, ringabort::NMI_CLEAR_IOCHK) & ringabort::NMI_CLEAR_IOCHK) != 0,
                  "the IOCHK latch is cleared by raising its disable bit");
    static_assert((ringabort::nmi_latch_release(0xCF, ringabort::NMI_CLEAR_SERR) & ringabort::NMI_CLEAR_SERR) == 0,
                  "releasing drops the SERR disable bit again");
    static_assert((ringabort::nmi_latch_assert(0xFF, ringabort::NMI_CLEAR_SERR) & (ringabort::NMI_SERR | ringabort::NMI_IOCHK)) == 0,
                  "the status bits are never written back");
    expect(ringabort::phys_mask(48) == 0x0000FFFFFFFFF000ull, "phys mask: 48 bits keeps bits 12..47");
    expect(ringabort::phys_mask(52) == 0x000FFFFFFFFFF000ull, "phys mask: 52 bits keeps bits 12..51");
    expect(ringabort::phys_mask(64) == ringabort::phys_mask(52), "phys mask: an absurd width is clamped to 52");
    expect(ringabort::phys_mask(0) == ringabort::phys_mask(32), "phys mask: a zero width falls back to 32");

    u64 owned[2] = { 0x12345000ull, 0x23456000ull };
    auto owns = [&](u64 f) { return f == owned[0] || f == owned[1]; };

    {
        ringabort::Mce m = base_mce();
        m.status[1] = UC_OWNED;
        m.addr[1] = 0x12345678ull;
        auto v = ringabort::judge_machine_check(true, m, owns);
        expect(v.action == Action::Kill && v.poisoned == 1 && v.frames[0] == 0x12345000ull,
               "mce: an uncorrectable error in the process's own frame kills it and names the frame");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[1] = UC_OWNED;
        m.addr[1] = 0x12345678ull;
        expect(ringabort::judge_machine_check(false, m, owns).action == Action::Panic, "mce: the same error seen from ring 0 is fatal");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = UC_OWNED;
        m.addr[0] = 0x12345000ull;
        m.mcg_status &= ~ringabort::MCG_MCIP;
        expect(ringabort::judge_machine_check(true, m, owns).action == Action::Panic, "mce: without MCIP the state is not trusted");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = UC_OWNED;
        m.addr[0] = 0x12345000ull;
        m.mcg_status &= ~ringabort::MCG_EIPV;
        expect(ringabort::judge_machine_check(true, m, owns).action == Action::Panic,
               "mce: an error not tied to the interrupted instruction is not blamed on the process");
    }
    {
        ringabort::Mce m = base_mce();
        m.mcg_status &= ~ringabort::MCG_RIPV;
        m.status[0] = UC_OWNED;
        m.addr[0] = 0x12345000ull;
        expect(ringabort::judge_machine_check(true, m, owns).action == Action::Kill,
               "mce: a non-restartable error is fine because the process is being killed anyway");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = UC_OWNED | ringabort::STATUS_PCC;
        m.addr[0] = 0x12345000ull;
        expect(ringabort::judge_machine_check(true, m, owns).action == Action::Panic, "mce: corrupted processor context is fatal");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = ringabort::STATUS_VAL | ringabort::STATUS_PCC;
        m.status[1] = UC_OWNED;
        m.addr[1] = 0x12345000ull;
        expect(ringabort::judge_machine_check(true, m, owns).action == Action::Panic,
               "mce: processor-context corruption in any valid bank is fatal, even a corrected one");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = ringabort::STATUS_PCC;
        m.status[1] = UC_OWNED;
        m.addr[1] = 0x12345000ull;
        expect(ringabort::judge_machine_check(true, m, owns).action == Action::Kill, "mce: a bank that is not valid is ignored entirely");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = ringabort::STATUS_VAL | ringabort::STATUS_UC;
        expect(ringabort::judge_machine_check(true, m, owns).action == Action::Panic,
               "mce: an uncorrectable error with no address cannot be tied to the process");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = ringabort::STATUS_VAL | ringabort::STATUS_UC;
        m.addr[0] = 0x12345000ull;
        expect(ringabort::judge_machine_check(true, m, owns).action == Action::Panic,
               "mce: a leftover address whose valid bit is clear is never trusted, even when it matches an owned frame");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = UC_OWNED | ringabort::STATUS_OVER;
        m.addr[0] = 0x12345000ull;
        expect(ringabort::judge_machine_check(true, m, owns).action == Action::Panic, "mce: an overflowed uncorrectable error lost information");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = UC_OWNED;
        m.addr[0] = 0x99999000ull;
        expect(ringabort::judge_machine_check(true, m, owns).action == Action::Panic, "mce: a frame the process does not own is fatal");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = UC_OWNED;
        m.addr[0] = 0x12345000ull;
        m.status[1] = UC_OWNED;
        m.addr[1] = 0x99999000ull;
        expect(ringabort::judge_machine_check(true, m, owns).action == Action::Panic,
               "mce: one foreign frame among owned ones makes the whole event fatal");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = ringabort::STATUS_VAL;
        m.status[1] = ringabort::STATUS_VAL | ringabort::STATUS_ADDRV;
        m.addr[1] = 0x12345000ull;
        expect(ringabort::judge_machine_check(true, m, owns).action == Action::Panic,
               "mce: only corrected errors with MCIP set is an inconsistent state and is fatal");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = ringabort::STATUS_VAL | ringabort::STATUS_ADDRV;
        m.addr[0] = 0x99999000ull;
        m.status[1] = UC_OWNED;
        m.addr[1] = 0x23456000ull;
        auto v = ringabort::judge_machine_check(true, m, owns);
        expect(v.action == Action::Kill && v.poisoned == 1 && v.frames[0] == 0x23456000ull,
               "mce: a corrected error elsewhere neither blocks the kill nor poisons its frame");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = UC_OWNED;
        m.addr[0] = 0x12345000ull;
        m.status[1] = UC_OWNED;
        m.addr[1] = 0x12345FF8ull;
        auto v = ringabort::judge_machine_check(true, m, owns);
        expect(v.action == Action::Kill && v.poisoned == 1, "mce: two errors in one frame poison it once");
    }
    {
        ringabort::Mce m = base_mce();
        m.status[0] = UC_OWNED;
        m.addr[0] = 0x12345000ull;
        m.status[1] = UC_OWNED;
        m.addr[1] = 0x23456000ull;
        auto v = ringabort::judge_machine_check(true, m, owns);
        expect(v.action == Action::Kill && v.poisoned == 2 && v.frames[0] == 0x12345000ull && v.frames[1] == 0x23456000ull,
               "mce: two different owned frames are both poisoned, in bank order");
    }
    {
        ringabort::Mce m = base_mce();
        m.banks = 5;
        auto many = [&](u64) { return true; };
        for (u32 i = 0; i < 5; ++i) {
            m.status[i] = UC_OWNED;
            m.addr[i] = 0x10000000ull + i * 0x1000;
        }
        expect(ringabort::judge_machine_check(true, m, many).action == Action::Panic,
               "mce: more distinct poisoned frames than the process record holds is fatal");
    }
    {
        ringabort::Mce m = base_mce();
        m.addr[0] = 0x12345000ull | (0x3Full << 56);
        m.status[0] = UC_OWNED;
        auto v = ringabort::judge_machine_check(true, m, owns);
        expect(v.action == Action::Kill && v.frames[0] == 0x12345000ull,
               "mce: bits above the physical width (the LSB field on AMD) are masked off before matching");
    }
    {
        ringabort::Mce m = base_mce();
        m.banks = 200;
        m.status[31] = UC_OWNED;
        m.addr[31] = 0x23456000ull;
        auto v = ringabort::judge_machine_check(true, m, owns);
        expect(v.action == Action::Kill && v.frames[0] == 0x23456000ull, "mce: a bank count beyond the array is clamped, never read past");
    }
    {
        ringabort::Mce m = base_mce();
        m.banks = 0;
        expect(ringabort::judge_machine_check(true, m, owns).action == Action::Panic, "mce: no banks to read means nothing to blame");
    }
}

static void entry_fence_tests() {
    using entrycheck::Verdict;
    const u8 good[] = { 0x48, 0x89, 0xE7, 0x0F, 0x01, 0xF8, 0xBB, 0x01, 0, 0, 0, 0x0F, 0xAE, 0xE8, 0x90 };
    const u8 adjacent[] = { 0x0F, 0x01, 0xF8, 0x0F, 0xAE, 0xE8 };
    const u8 bare[] = { 0x90, 0x0F, 0x01, 0xF8, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
    const u8 late[] = { 0x0F, 0x01, 0xF8, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x0F, 0xAE, 0xE8 };
    const u8 before[] = { 0x0F, 0xAE, 0xE8, 0x0F, 0x01, 0xF8, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
    const u8 none[] = { 0x90, 0x90, 0x90, 0x90 };
    const u8 cut[] = { 0x90, 0x0F, 0x01, 0xF8, 0x0F };
    const u8 second[] = { 0x0F, 0x01, 0xF8, 0x0F, 0xAE, 0xE8, 0x90, 0x0F, 0x01, 0xF8, 0x90 };
    expect(entrycheck::first_swapgs(good, sizeof(good)) == Verdict::Fenced, "entry fence: an lfence a few bytes after swapgs is found");
    expect(entrycheck::first_swapgs(adjacent, sizeof(adjacent)) == Verdict::Fenced, "entry fence: an lfence right after swapgs is found");
    expect(entrycheck::first_swapgs(bare, sizeof(bare)) == Verdict::Unfenced, "entry fence: a swapgs with no lfence is reported");
    expect(entrycheck::first_swapgs(late, sizeof(late)) == Verdict::Unfenced, "entry fence: an lfence beyond the reach does not count");
    expect(entrycheck::first_swapgs(before, sizeof(before)) == Verdict::Unfenced, "entry fence: an lfence before the swapgs does not count");
    expect(entrycheck::first_swapgs(none, sizeof(none)) == Verdict::NoSwapgs, "entry fence: code without swapgs is reported as such");
    expect(entrycheck::first_swapgs(cut, sizeof(cut)) == Verdict::Unfenced, "entry fence: a truncated window never reads past it");
    expect(entrycheck::first_swapgs(second, sizeof(second)) == Verdict::Fenced, "entry fence: only the first swapgs is judged (the exit swapgs is not fenced)");
    expect(entrycheck::first_swapgs(good, 2) == Verdict::NoSwapgs, "entry fence: a window shorter than an instruction is safe");
}

static void procgroup_tests() {
    using namespace procgroup;
    u64 w = 0;
    expect(finished(w), "group: a zeroed word is not a running group");
    expect(!try_enter(&w, 8), "group: nothing can join a group that never started");
    expect(!request_exit(&w, 5), "group: a group that never started cannot be told to exit");
    start(&w);
    expect(live(load(&w)) == 1 && !dying(load(&w)) && !finished(load(&w)), "group: a started group has one live thread");
    expect(try_enter(&w, 3) && try_enter(&w, 3), "group: threads join up to the limit");
    expect(!try_enter(&w, 3), "group: the limit is enforced");
    expect(live(load(&w)) == 3, "group: three threads are live");
    Leave l = leave(&w, 7);
    expect(!l.last && live(load(&w)) == 2, "group: a thread leaving while others remain is not the last");
    expect(request_exit(&w, -512), "group: the first exit request wins");
    expect(!request_exit(&w, 9), "group: a second exit request is refused");
    expect(status(load(&w)) == -512 && dying(load(&w)), "group: the winning status is kept");
    expect(!try_enter(&w, 8), "group: nothing can join a dying group");
    l = leave(&w, 11);
    expect(!l.last && !finished(load(&w)), "group: a leave in a dying group with others left is not last");
    l = leave(&w, 13);
    expect(l.last && l.status == -512 && finished(load(&w)), "group: the last leaver of a dying group reports the winning status");
    expect(status(load(&w)) == -512, "group: the finished word keeps that status");
    expect(!request_exit(&w, 1), "group: a finished group refuses a late kill");
    expect(!try_enter(&w, 8), "group: a finished group refuses new threads");
    expect(!leave(&w, 3).last, "group: leaving a finished group changes nothing");

    start(&w);
    try_enter(&w, 4);
    leave(&w, 5);
    l = leave(&w, 42);
    expect(l.last && l.status == 42 && !dying(load(&w)), "group: with no exit request the last thread's own status is the result");

    start(&w);
    request_exit(&w, userabi::fault_status(14));
    l = leave(&w, 0);
    expect(l.last && l.status == userabi::fault_status(14), "group: a fault status survives the round trip");
    expect(pack(2, true, -1) == ((2ull << 32) | (1ull << 48) | 0xFFFFFFFFull), "group: the word layout is fixed");
    expect(status(pack(1, false, -1)) == -1 && live(pack(1, false, -1)) == 1, "group: a negative status does not leak into the count");

    constexpr u64 L = 0x0000800000000000ull;
    expect(entry_ok(0x400000, 0x7FFFFFF00000, L), "thread args: ordinary values are accepted");
    expect(!entry_ok(0, 0x1000, L), "thread args: a zero entry is refused");
    expect(!entry_ok(0x400000, 0, L), "thread args: a zero stack is refused");
    expect(!entry_ok(L, 0x1000, L), "thread args: an entry at the canonical hole is refused");
    expect(!entry_ok(0x400000, L, L), "thread args: a stack at the canonical hole is refused");
    expect(!entry_ok(0xFFFF800000000000ull, 0x1000, L), "thread args: a kernel-half entry is refused");
    expect(!entry_ok(0x400000, 0xFFFFFFFFFFFFFFF0ull, L), "thread args: a kernel-half stack is refused");
    expect(entry_ok(L - 1, L - 1, L), "thread args: the last user byte is accepted");
}

static void procgroup_model_test() {
    using namespace procgroup;
    u64 state = 0x243F6A8885A308D3ull;
    auto next = [&]() { state = state * 6364136223846793005ull + 1442695040888963407ull; return static_cast<u32>(state >> 33); };
    bool ok = true;
    for (u32 round = 0; round < 2000 && ok; ++round) {
        u64 w = 0;
        start(&w);
        u32 m_live = 1;
        bool m_dying = false, m_done = false;
        i32 m_status = 0;
        const u32 limit = 1 + next() % 6;
        for (u32 step = 0; step < 40 && ok; ++step) {
            switch (next() % 3) {
            case 0: {
                bool want = !m_done && !m_dying && m_live < limit;
                bool got = try_enter(&w, limit);
                if (want != got) ok = false;
                if (want) ++m_live;
                break;
            }
            case 1: {
                i32 v = static_cast<i32>(next() % 2000) - 1000;
                bool want = !m_done && !m_dying;
                bool got = request_exit(&w, v);
                if (want != got) ok = false;
                if (want) { m_dying = true; m_status = v; }
                break;
            }
            default: {
                i32 own = static_cast<i32>(next() % 2000) - 1000;
                Leave r = leave(&w, own);
                if (m_done) { if (r.last) ok = false; break; }
                --m_live;
                bool want_last = m_live == 0;
                if (want_last) {
                    m_done = true;
                    if (!m_dying) m_status = own;
                    if (!r.last || r.status != m_status) ok = false;
                } else if (r.last) ok = false;
                break;
            }
            }
            u64 cur = load(&w);
            if (live(cur) != m_live || dying(cur) != m_dying || finished(cur) != m_done) ok = false;
            if ((m_dying || m_done) && status(cur) != m_status) ok = false;
        }
    }
    expect(ok, "group model: 2000 random sequences agree with a plain model");
}

struct GroupStress {
    u64 word;
    u32 limit;
    u32 lasts;
    u32 winners;
    i32 winner_value;
    u32 entered;
    u32 left;
};

struct GroupWorker {
    GroupStress* shared;
    u32 seed;
    i32 own;
};

static void* group_worker(void* arg) {
    GroupWorker* me = static_cast<GroupWorker*>(arg);
    GroupStress* g = me->shared;
    u32 state = me->seed;
    auto next = [&]() { state = state * 1664525u + 1013904223u; return state >> 8; };
    for (u32 i = 0; i < 200; ++i) {
        switch (next() % 3) {
        case 0:
            if (procgroup::try_enter(&g->word, g->limit)) {
                __atomic_add_fetch(&g->entered, 1u, __ATOMIC_RELAXED);
                procgroup::Leave l = procgroup::leave(&g->word, 0);
                __atomic_add_fetch(&g->left, 1u, __ATOMIC_RELAXED);
                if (l.last) __atomic_add_fetch(&g->lasts, 1u, __ATOMIC_RELAXED);
            }
            break;
        case 1:
            if (next() % 40 == 0) {
                i32 v = me->own + 1000;
                if (procgroup::request_exit(&g->word, v)) {
                    __atomic_add_fetch(&g->winners, 1u, __ATOMIC_RELAXED);
                    g->winner_value = v;
                }
            }
            break;
        default:
            break;
        }
    }
    procgroup::Leave l = procgroup::leave(&g->word, me->own);
    __atomic_add_fetch(&g->left, 1u, __ATOMIC_RELAXED);
    if (l.last) __atomic_add_fetch(&g->lasts, 1u, __ATOMIC_RELAXED);
    return nullptr;
}

static void procgroup_stress_test() {
    bool ok = true;
    for (u32 round = 0; round < 300 && ok; ++round) {
        constexpr u32 THREADS = 6;
        GroupStress g{};
        g.limit = 8;
        procgroup::start(&g.word);
        GroupWorker workers[THREADS];
        pthread_t ids[THREADS];
        for (u32 i = 0; i < THREADS - 1; ++i) {
            if (!procgroup::try_enter(&g.word, 64)) ok = false;
        }
        for (u32 i = 0; i < THREADS; ++i) {
            workers[i] = { &g, round * 31 + i * 7919 + 1, static_cast<i32>(i + 1) };
            pthread_create(&ids[i], nullptr, &group_worker, &workers[i]);
        }
        for (u32 i = 0; i < THREADS; ++i) pthread_join(ids[i], nullptr);
        u64 final_word = procgroup::load(&g.word);
        if (!procgroup::finished(final_word)) ok = false;
        if (g.lasts != 1) ok = false;
        if (g.entered + THREADS != g.left) ok = false;
        if (g.winners > 1) ok = false;
        if (g.winners == 1 && procgroup::status(final_word) != g.winner_value) ok = false;
        if (g.winners == 0 && (procgroup::status(final_word) < 1 || procgroup::status(final_word) > static_cast<i32>(THREADS))) ok = false;
    }
    expect(ok, "group stress: 300 rounds of 6 racing threads end with one last leaver and a consistent status");
}


struct RefOps {
    int refs[16] = {};
    void retain(void* o) { ++refs[reinterpret_cast<usize>(o)]; }
    void release(void* o) { --refs[reinterpret_cast<usize>(o)]; }
};

struct Cell {
    int obj;
    u32 offset;
    u32 prot;
    u32 max;
    bool operator==(const Cell&) const = default;
};

struct PageModel {
    static constexpr u32 SLOTS = 1024;
    bool present[SLOTS] = {};
    Cell cell[SLOTS] = {};
    u32 total = 0;

    u32 count(u64 page) const { return page < SLOTS && present[page] ? 1 : 0; }
    u32 size() const { return total; }
    void set(u64 page, const Cell& c) {
        if (!present[page]) ++total;
        present[page] = true;
        cell[page] = c;
    }
    void erase(u64 page) {
        if (present[page]) --total;
        present[page] = false;
    }
    Cell* find(u64 page) { return page < SLOTS && present[page] ? &cell[page] : nullptr; }
    bool operator==(const PageModel& o) const {
        if (total != o.total) return false;
        for (u32 i = 0; i < SLOTS; ++i) {
            if (present[i] != o.present[i]) return false;
            if (present[i] && !(cell[i] == o.cell[i])) return false;
        }
        return true;
    }
};

static u64 page_of(u64 va) { return (va - vmregion::WINDOW_BASE) / vmregion::PAGE; }
static u64 va_of(u64 page) { return vmregion::WINDOW_BASE + page * vmregion::PAGE; }

template <u32 N>
static PageModel expand(const vmregion::Map<N>& m) {
    PageModel out;
    for (u32 i = 0; i < m.count(); ++i) {
        const vmregion::Region& r = m.at(i);
        for (u32 k = 0; k < r.pages; ++k)
            out.set(page_of(r.base) + k, Cell{ static_cast<int>(reinterpret_cast<usize>(r.object)), r.offset + k, r.prot, r.max });
    }
    return out;
}

template <u32 N>
static bool refs_match(const vmregion::Map<N>& m, const RefOps& ops) {
    int entries[16] = {};
    for (u32 i = 0; i < m.count(); ++i) ++entries[reinterpret_cast<usize>(m.at(i).object)];
    for (int id = 0; id < 16; ++id)
        if (ops.refs[id] != entries[id]) return false;
    return true;
}

template <u32 N>
static bool fully_merged(const vmregion::Map<N>& m) {
    for (u32 i = 0; i + 1 < m.count(); ++i)
        if (vmregion::mergeable(m.at(i), m.at(i + 1))) return false;
    return true;
}

static u32 rng_next(u64& s) {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return static_cast<u32>(s >> 11);
}

static void vmregion_basic_tests() {
    using namespace vmregion;
    expect(check_prot(PROT_READ, PROT_ALL) == Status::Ok, "vmregion: read is a valid protection");
    expect(check_prot(PROT_READ | PROT_WRITE, PROT_ALL) == Status::Ok, "vmregion: read-write is valid");
    expect(check_prot(PROT_READ | PROT_EXEC, PROT_ALL) == Status::Ok, "vmregion: read-execute is valid");
    expect(check_prot(PROT_READ | PROT_WRITE | PROT_EXEC, PROT_ALL) == Status::Denied, "vmregion: write plus execute is denied");
    expect(check_prot(PROT_WRITE, PROT_ALL) == Status::Invalid, "vmregion: write without read is invalid");
    expect(check_prot(PROT_NONE, PROT_ALL) == Status::Ok && check_prot(PROT_NONE, PROT_READ) == Status::Ok, "vmregion: no access is a valid protection whatever the handle allows");
    expect(check_prot(PROT_READ | 8, PROT_ALL) == Status::Invalid, "vmregion: unknown bits are invalid");
    expect(check_prot(PROT_READ | PROT_WRITE, PROT_READ) == Status::Denied, "vmregion: beyond the handle's maximum is denied");
    expect(check_prot(PROT_READ, PROT_READ) == Status::Ok, "vmregion: equal to the maximum is fine");

    expect(range_ok(WINDOW_BASE, 1), "vmregion: the first window page is valid");
    expect(!range_ok(WINDOW_BASE - PAGE, 1), "vmregion: below the window is refused");
    {
        Map<8> low;
        int object = 0;
        u64 at = 0;
        const Region under{ 0x400000, 4, 0, PROT_READ, PROT_ALL, &object };
        expect(low.check_free(0x400000, 1) == Status::Invalid && low.insert(under) == Status::Invalid, "vmregion: a map refuses low addresses");
        low.open_low();
        expect(low.check_free(LOW_BASE - PAGE, 1) == Status::Invalid && low.check_free(0, 1) == Status::Invalid && low.check_free(LOW_BASE, 1) == Status::Ok, "vmregion: until they are opened, and the lowest 64 KiB stay closed");
        expect(low.insert(under) == Status::Ok && low.check_free(0x403000, 1) == Status::Exists && low.covered(0x400000, 4) && low.consistent(), "vmregion: an open map takes a low region like any other");
        expect(low.find_gap(1, &at) == Status::Ok && at == WINDOW_BASE, "vmregion: an address the kernel chooses is never a low one");
    }
    {
        constexpr u64 GAPS = userabi::NARROW_WINDOW, LIMIT = userabi::NARROW_CODE_BASE;
        Map<8> narrow;
        int object = 0;
        u64 at = 0;
        narrow.open_narrow(GAPS, LIMIT);
        expect(narrow.find_gap(4, &at) == Status::Ok && at == GAPS, "vmregion: a narrow map hands out low addresses");
        expect(narrow.insert({ GAPS, 4, 0, PROT_READ, PROT_ALL, &object }) == Status::Ok && narrow.find_gap(1, &at) == Status::Ok && at == GAPS + 4 * PAGE, "vmregion: one behind the other");
        expect(narrow.check_free(LIMIT - PAGE, 1) == Status::Ok && narrow.check_free(LIMIT - PAGE, 2) == Status::Invalid && narrow.check_free(LIMIT, 1) == Status::Invalid, "vmregion: nothing reaches the program's own code");
        expect(narrow.check_free(WINDOW_BASE, 1) == Status::Invalid && narrow.check_free(0x400000, 16) == Status::Ok && narrow.check_free(LOW_BASE - PAGE, 1) == Status::Invalid, "vmregion: the usual window is closed and the low end open");
        expect(narrow.insert({ LIMIT - MAX_OBJECT_PAGES * PAGE, MAX_OBJECT_PAGES, 0, PROT_READ, PROT_ALL, &object }) == Status::Ok && narrow.consistent(), "vmregion: a region may end exactly at the limit");
        u64 cursor = GAPS + 4 * PAGE;
        while (cursor + 12288 * PAGE <= LIMIT - MAX_OBJECT_PAGES * PAGE && narrow.count() < 3) {
            expect(narrow.insert({ cursor, 12288, 0, PROT_READ, PROT_ALL, &object }) == Status::Ok, "vmregion: a large region goes in between");
            cursor += 12288 * PAGE;
        }
        expect(narrow.find_gap(1, &at) == Status::Ok && at == cursor && narrow.find_gap(static_cast<u32>((LIMIT - GAPS) / PAGE) > MAX_MAPPED_PAGES ? MAX_MAPPED_PAGES : 1, &at) == Status::Ok, "vmregion: gaps are found up to the limit");
    }
    expect(!range_ok(WINDOW_END, 1), "vmregion: at the window end is refused");
    expect(range_ok(WINDOW_END - PAGE, 1), "vmregion: the last window page is valid");
    expect(!range_ok(WINDOW_END - PAGE, 2), "vmregion: running past the window end is refused");
    expect(!range_ok(WINDOW_BASE + 1, 1), "vmregion: an unaligned base is refused");
    expect(!range_ok(WINDOW_BASE, 0), "vmregion: zero pages is refused");
    expect(!range_ok(WINDOW_BASE, MAX_MAPPED_PAGES + 1), "vmregion: more than the process limit is refused");
    expect(!range_ok(~0ull & ~(PAGE - 1), 1), "vmregion: the top of the address space is refused");
    expect(!range_ok(WINDOW_BASE, 0xFFFFFFFFull), "vmregion: a huge page count cannot wrap");

    RefOps ops;
    Map<> m;
    u64 at = 0;
    expect(m.find_gap(4, &at) == Status::Ok && at == WINDOW_BASE, "vmregion: an empty map hands out the window base");
    ops.refs[1] = 1;
    expect(m.insert({ WINDOW_BASE, 4, 0, PROT_READ, PROT_ALL, reinterpret_cast<void*>(1) }) == Status::Ok, "vmregion: first insert");
    expect(m.find_gap(2, &at) == Status::Ok && at == WINDOW_BASE + 4 * PAGE, "vmregion: the next gap follows the first region");
    expect(m.check_free(WINDOW_BASE + 3 * PAGE, 1) == Status::Exists, "vmregion: overlapping the last page is refused");
    expect(m.check_free(WINDOW_BASE + 4 * PAGE, 1) == Status::Ok, "vmregion: the page after is free");
    expect(m.check_free(WINDOW_BASE - PAGE, 2) == Status::Invalid, "vmregion: straddling the window start is invalid");
    expect(m.insert({ WINDOW_BASE + 2 * PAGE, 1, 0, PROT_READ, PROT_ALL, reinterpret_cast<void*>(1) }) == Status::Exists, "vmregion: inserting inside is refused");
    expect(m.insert({ WINDOW_BASE + 8 * PAGE, 1, 0, PROT_READ | PROT_WRITE | PROT_EXEC, PROT_ALL, reinterpret_cast<void*>(1) }) == Status::Invalid,
           "vmregion: an invalid protection is refused at insert");
    expect(m.insert({ WINDOW_BASE + 8 * PAGE, 1, 0, PROT_READ | PROT_WRITE, PROT_READ, reinterpret_cast<void*>(1) }) == Status::Invalid,
           "vmregion: a protection above the maximum is refused at insert");
    expect(m.find(WINDOW_BASE + 3 * PAGE + 5) && !m.find(WINDOW_BASE + 4 * PAGE), "vmregion: lookup respects the region end");
    expect(m.unmap(WINDOW_BASE + 8 * PAGE, 1, ops) == Status::NotMapped, "vmregion: unmapping nothing reports not mapped");
    expect(m.unmap(WINDOW_BASE + 3 * PAGE, 2, ops) == Status::NotMapped && m.count() == 1 && m.mapped_pages() == 4,
           "vmregion: a range with a hole is refused and changes nothing");
    expect(m.protect(WINDOW_BASE + 3 * PAGE, 2, PROT_READ, ops) == Status::NotMapped, "vmregion: protecting across a hole is refused");
    expect(m.unmap(WINDOW_BASE + PAGE, 2, ops) == Status::Ok && m.count() == 2 && m.mapped_pages() == 2 && ops.refs[1] == 2,
           "vmregion: punching a hole splits one region in two and takes a reference");
    expect(m.at(0).pages == 1 && m.at(1).base == WINDOW_BASE + 3 * PAGE && m.at(1).offset == 3, "vmregion: the right half keeps its object offset");
    m.clear(ops);
    expect(m.count() == 0 && m.mapped_pages() == 0 && ops.refs[1] == 0, "vmregion: clear releases every reference");
}

template <u32 N>
static void vmregion_model_run(u32 seed_index, u32 steps, u32 span, u32 max_len) {
    using namespace vmregion;
    u64 rng = 0x9E3779B97F4A7C15ull ^ (static_cast<u64>(seed_index) * 0xD1B54A32D192ED03ull);
    RefOps ops;
    Map<N> m;
    PageModel model;
    bool agree = true;
    bool refs_ok = true;
    bool merged_ok = true;
    bool consistent_ok = true;
    u32 limits = 0;
    u32 done[6] = {};
    for (u32 step = 0; step < steps && agree; ++step) {
        u32 op = rng_next(rng) % 10;
        u32 pages = 1 + rng_next(rng) % max_len;
        u64 base_page = rng_next(rng) % span;
        u64 base = va_of(base_page);
        if (op < 4) {
            int obj = 1 + static_cast<int>(rng_next(rng) % 5);
            u32 max = PROT_READ | ((rng_next(rng) & 1) ? PROT_WRITE : 0) | ((rng_next(rng) & 1) ? PROT_EXEC : 0);
            u32 choices[4] = { PROT_READ, PROT_READ | PROT_WRITE, PROT_READ | PROT_EXEC, PROT_NONE };
            u32 prot = choices[rng_next(rng) % 4];
            u32 offset = rng_next(rng) % 40;
            bool fixed = rng_next(rng) & 1;
            if (!fixed) {
                u64 gap = 0;
                Status g = m.find_gap(pages, &gap);
                u64 expect_page = 0;
                for (;; ++expect_page) {
                    bool free_run = true;
                    for (u32 k = 0; k < pages && free_run; ++k)
                        if (model.count(expect_page + k)) { free_run = false; expect_page += k; }
                    if (free_run) break;
                }
                if (g != Status::Ok || gap != va_of(expect_page)) agree = false;
                base = gap;
            }
            ops.refs[obj]++;
            Region r{ base, pages, offset, prot, max, reinterpret_cast<void*>(static_cast<usize>(obj)) };
            Status want = Status::Ok;
            for (u32 k = 0; k < pages && want == Status::Ok; ++k)
                if (model.count(page_of(base) + k)) want = Status::Exists;
            if (want == Status::Ok && check_prot(prot, max) != Status::Ok) want = Status::Invalid;
            Status got = m.insert(r);
            if (got == Status::Limit) {
                ++limits;
                ops.refs[obj]--;
            } else {
                if (got != want) agree = false;
                if (got == Status::Ok) {
                    for (u32 k = 0; k < pages; ++k) model.set(page_of(base) + k, Cell{ obj, offset + k, prot, max });
                } else {
                    ops.refs[obj]--;
                }
            }
            ++done[0];
        } else if (op < 7) {
            bool whole = true;
            for (u32 k = 0; k < pages; ++k) whole = whole && model.count(base_page + k);
            Status got = m.unmap(base, pages, ops);
            if (got == Status::Limit) {
                ++limits;
            } else {
                if (got != (whole ? Status::Ok : Status::NotMapped)) agree = false;
                if (got == Status::Ok)
                    for (u32 k = 0; k < pages; ++k) model.erase(base_page + k);
            }
            ++done[1];
        } else if (op < 9) {
            u32 choices[6] = { PROT_READ, PROT_READ | PROT_WRITE, PROT_READ | PROT_EXEC, PROT_READ | PROT_WRITE | PROT_EXEC, PROT_WRITE, PROT_NONE };
            u32 prot = choices[rng_next(rng) % 6];
            bool whole = true;
            bool allowed = true;
            for (u32 k = 0; k < pages; ++k) {
                Cell* c = model.find(base_page + k);
                if (!c) { whole = false; continue; }
                if (prot & ~c->max) allowed = false;
            }
            Status want = check_prot(prot, PROT_ALL);
            if (want == Status::Ok) want = !whole ? Status::NotMapped : (allowed ? Status::Ok : Status::Denied);
            Status got = m.protect(base, pages, prot, ops);
            if (got == Status::Limit) {
                ++limits;
            } else {
                if (got != want) agree = false;
                if (got == Status::Ok) {
                    for (u32 k = 0; k < pages; ++k) model.find(base_page + k)->prot = prot;
                    if (!fully_merged(m)) merged_ok = false;
                }
            }
            ++done[2];
        } else {
            const Region* r = m.find(base);
            Cell* c = model.find(base_page);
            if ((r != nullptr) != (c != nullptr)) agree = false;
            else if (r && static_cast<int>(reinterpret_cast<usize>(r->object)) != c->obj) agree = false;
            ++done[3];
        }
        if (!(expand(m) == model)) agree = false;
        if (!refs_match(m, ops)) refs_ok = false;
        if (!m.consistent()) consistent_ok = false;
        if (m.mapped_pages() != model.size()) agree = false;
    }
    char label[128];
    snprintf(label, sizeof(label), "vmregion: model run %u (%u regions max) agrees page by page", seed_index, N);
    expect(agree, label);
    expect(refs_ok, "vmregion: references always equal the number of entries");
    expect(consistent_ok, "vmregion: entries stay sorted, disjoint and valid");
    expect(merged_ok, "vmregion: protect leaves no mergeable neighbours");
    expect(done[0] && done[1] && done[2], "vmregion: every operation kind ran");
    m.clear(ops);
    bool zero = true;
    for (int id = 0; id < 16; ++id) zero = zero && ops.refs[id] == 0;
    expect(zero, "vmregion: clearing releases everything the run took");
    if (N < 16) expect(limits > 0, "vmregion: a small table hits its limit and stays consistent");
}

static void vmregion_limit_tests() {
    using namespace vmregion;
    RefOps ops;
    Map<4> m;
    void* obj = reinterpret_cast<void*>(1);
    for (u32 i = 0; i < 4; ++i) {
        ops.refs[1]++;
        expect(m.insert({ WINDOW_BASE + i * 2 * PAGE, 1, 0, PROT_READ, PROT_ALL, obj }) == Status::Ok, "vmregion: filling the table");
    }
    ops.refs[1]++;
    expect(m.insert({ WINDOW_BASE + 100 * PAGE, 1, 0, PROT_READ, PROT_ALL, obj }) == Status::Limit, "vmregion: a full table refuses another region");
    ops.refs[1]--;
    Map<4> one;
    RefOps ops2;
    ops2.refs[1] = 1;
    one.insert({ WINDOW_BASE, 10, 0, PROT_READ, PROT_ALL, obj });
    ops2.refs[1] = 1;
    expect(one.protect(WINDOW_BASE + 9 * PAGE, 1, PROT_READ | PROT_WRITE, ops2) == Status::Ok && one.count() == 2, "vmregion: protecting the last page splits off one entry");
    expect(one.protect(WINDOW_BASE + 7 * PAGE, 1, PROT_READ | PROT_WRITE, ops2) == Status::Ok && one.count() == 4, "vmregion: protecting a middle page splits into three");
    expect(one.protect(WINDOW_BASE + 4 * PAGE, 1, PROT_READ | PROT_WRITE, ops2) == Status::Limit && one.count() == 4,
           "vmregion: a split that would exceed the table is refused untouched");
    expect(ops2.refs[1] == 4, "vmregion: references equal entries at the limit");
    one.protect(WINDOW_BASE + 9 * PAGE, 1, PROT_READ, ops2);
    one.protect(WINDOW_BASE + 7 * PAGE, 1, PROT_READ, ops2);
    expect(one.count() == 1 && ops2.refs[1] == 1 && one.at(0).pages == 10, "vmregion: restoring the protection merges the region back");

    Map<2> two;
    RefOps ops3;
    ops3.refs[1] = 1;
    two.insert({ WINDOW_BASE, 10, 0, PROT_READ, PROT_ALL, obj });
    expect(two.protect(WINDOW_BASE + 3 * PAGE, 2, PROT_READ | PROT_WRITE, ops3) == Status::Limit && two.count() == 1 && ops3.refs[1] == 1,
           "vmregion: a middle protect needing two extra entries is refused untouched");
    expect(two.unmap(WINDOW_BASE + 3 * PAGE, 2, ops3) == Status::Ok && two.count() == 2 && ops3.refs[1] == 2,
           "vmregion: a hole needing one extra entry fits");
    expect(two.unmap(WINDOW_BASE + 6 * PAGE, 1, ops3) == Status::Limit && two.count() == 2 && ops3.refs[1] == 2,
           "vmregion: a second hole is refused untouched");
    expect(two.unmap(WINDOW_BASE, 3, ops3) == Status::Ok && two.count() == 1 && ops3.refs[1] == 1, "vmregion: trimming the front needs no extra entry");

    Map<8> adj;
    RefOps ops4;
    ops4.refs[1] = 2;
    adj.insert({ WINDOW_BASE, 2, 0, PROT_READ, PROT_ALL, obj });
    adj.insert({ WINDOW_BASE + 2 * PAGE, 2, 2, PROT_READ, PROT_ALL, obj });
    expect(adj.count() == 2, "vmregion: insert alone does not merge");
    expect(adj.protect(WINDOW_BASE, 4, PROT_READ, ops4) == Status::Ok && adj.count() == 1 && ops4.refs[1] == 1 && adj.at(0).pages == 4,
           "vmregion: a no-op protect merges contiguous neighbours");
    ops4.refs[2] = 1;
    adj.insert({ WINDOW_BASE + 4 * PAGE, 2, 4, PROT_READ, PROT_ALL, reinterpret_cast<void*>(2) });
    ops4.refs[1]++;
    adj.insert({ WINDOW_BASE + 6 * PAGE, 2, 7, PROT_READ, PROT_ALL, obj });
    adj.protect(WINDOW_BASE, 8, PROT_READ, ops4);
    expect(adj.count() == 3, "vmregion: different objects or non-contiguous offsets never merge");
    adj.clear(ops4);
}

static void vmregion_tests() {
    vmregion_basic_tests();
    vmregion_limit_tests();
    for (u32 i = 0; i < 6; ++i) vmregion_model_run<64>(i, 6000, 120, 24);
    for (u32 i = 0; i < 4; ++i) vmregion_model_run<6>(100 + i, 4000, 40, 8);
}

static void handle_abi_tests() {
    using lens::Status;
    static_assert(userabi::SYS_HANDLE_CLOSE == 11 && userabi::SYS_HANDLE_WAIT == 17, "the handle calls follow the thread ones");
    static_assert(userabi::SYS_CHANNEL_CREATE == userabi::SYS_HANDLE_NARROW + 1 && userabi::SYS_CHANNEL_SEND == userabi::SYS_CHANNEL_CREATE + 1 &&
                  userabi::SYS_CHANNEL_RECV == userabi::SYS_CHANNEL_SEND + 1, "the channel calls are consecutive");
    static_assert(sizeof(handleabi::WaitEntry) == 16, "a wait entry is 16 bytes");
    static_assert(handleabi::WAIT_READABLE == 1 && handleabi::WAIT_WRITABLE == 2 && handleabi::WAIT_HANGUP == 4, "wait bits match the Lens readiness bits");

    bool all_mapped = true;
    bool ok_only_zero = true;
    for (i32 v = 0; v <= static_cast<i32>(Status::Cancelled); ++v) {
        i64 e = handleabi::error_of(static_cast<Status>(v));
        if (v == 0 ? e != 0 : e >= 0) ok_only_zero = false;
        if (e < handleabi::ERR_CANCELLED) all_mapped = false;
    }
    expect(ok_only_zero, "errors: Ok maps to zero and every other status to a negative number");
    expect(all_mapped, "errors: every status maps to a defined error code");
    expect(handleabi::error_of(Status::NotReady) == handleabi::ERR_AGAIN, "errors: NotReady is AGAIN");
    expect(handleabi::error_of(Status::Closed) == handleabi::ERR_CLOSED, "errors: Closed is CLOSED");
    expect(handleabi::error_of(Status::Denied) == handleabi::ERR_DENIED, "errors: Denied is DENIED");
    expect(handleabi::error_of(Status::BadLens) == handleabi::ERR_BADHANDLE && handleabi::error_of(Status::StaleLens) == handleabi::ERR_BADHANDLE,
           "errors: bad and stale handles are BADHANDLE");
    expect(handleabi::error_of(Status::TooLarge) == handleabi::ERR_TOOBIG, "errors: TooLarge is TOOBIG");
    expect(handleabi::error_of(Status::TimedOut) == handleabi::ERR_TIMEDOUT, "errors: TimedOut is TIMEDOUT");
    expect(handleabi::error_of(Status::Cancelled) == handleabi::ERR_CANCELLED, "errors: Cancelled is CANCELLED");
    expect(handleabi::error_of(Status::TableFull) == userabi::ERR_LIMIT && handleabi::error_of(Status::NoMemory) == userabi::ERR_LIMIT,
           "errors: a full table and no memory are LIMIT");
    expect(handleabi::error_of(Status::Unsupported) == userabi::ERR_INVAL && handleabi::error_of(Status::Busy) == userabi::ERR_INVAL,
           "errors: a wrong object type and a repeated handle are INVAL");

    i64 codes[] = { userabi::ERR_NOSYS, userabi::ERR_FAULT, userabi::ERR_INVAL, userabi::ERR_LIMIT, handleabi::ERR_AGAIN, handleabi::ERR_CLOSED,
                    handleabi::ERR_DENIED, handleabi::ERR_BADHANDLE, handleabi::ERR_TOOBIG, handleabi::ERR_TIMEDOUT, handleabi::ERR_CANCELLED };
    bool distinct = true;
    for (u32 i = 0; i < sizeof(codes) / sizeof(codes[0]); ++i) {
        if (codes[i] != -1 - static_cast<i64>(i)) distinct = false;
        for (u32 j = i + 1; j < sizeof(codes) / sizeof(codes[0]); ++j) if (codes[i] == codes[j]) distinct = false;
    }
    expect(distinct, "errors: the eleven codes are -1 through -11 with no repeats");

    u64 info = handleabi::info_pack(0x103, 3);
    expect(info == 0x30103 && handleabi::info_rights(info) == 0x103 && handleabi::info_kind(info) == 3, "info: rights and kind pack and unpack");
    expect(handleabi::info_pack(lens::RIGHTS_ALL_BITS, 255) > 0, "info: the largest value stays positive as a return value");
    i64 packed = handleabi::recv_pack(256, 4);
    expect(packed > 0 && handleabi::recv_bytes(packed) == 256 && handleabi::recv_handles(packed) == 4, "recv: bytes and handle count pack and unpack");
    expect(handleabi::recv_pack(0, 0) == 0, "recv: an empty message is zero");
    expect(handleabi::recv_pack(0xFFFFFFFFu, 0x7FFFFFFFu) > 0, "recv: even extreme values never look like an error");
    expect(handleabi::wait_want_ok(1) && handleabi::wait_want_ok(7) && !handleabi::wait_want_ok(0) && !handleabi::wait_want_ok(8) && !handleabi::wait_want_ok(0x100),
           "wait: only the three readiness bits are accepted, and at least one");
    expect(lens::RIGHTS_ALL_BITS == 0x3FF, "rights: the ten rights occupy the low ten bits");
    expect(static_cast<u16>(lens::Right::Read) == 1 && static_cast<u16>(lens::Right::Write) == 2 && static_cast<u16>(lens::Right::Delegate) == 0x100,
           "rights: the bit values the ring-3 test programs assume");
    expect(static_cast<u16>(lens::Right::Execute) == 0x200, "rights: execute is bit nine");
}

static void vm_abi_tests() {
    using vmregion::Status;
    expect(userabi::SYS_VMO_CREATE == 18 && userabi::SYS_VM_MAP == 19 && userabi::SYS_VM_UNMAP == 20 && userabi::SYS_VM_PROTECT == 21 &&
           userabi::SYS_VMO_SIZE == 22 && userabi::SYS_COUNT == 51, "vm abi: syscall numbers 18 to 22");
    expect(handleabi::ERR_EXISTS == -12 && handleabi::ERR_NOTMAPPED == -13, "vm abi: new error codes continue the series");
    expect(handleabi::vm_error(Status::Ok) == 0 && handleabi::vm_error(Status::Invalid) == userabi::ERR_INVAL &&
           handleabi::vm_error(Status::Denied) == handleabi::ERR_DENIED && handleabi::vm_error(Status::Exists) == handleabi::ERR_EXISTS &&
           handleabi::vm_error(Status::Limit) == userabi::ERR_LIMIT && handleabi::vm_error(Status::NotMapped) == handleabi::ERR_NOTMAPPED,
           "vm abi: every region status maps to its own code");
    u64 info = handleabi::info_pack(0x3FF, 3, handleabi::SUBTYPE_MEMOBJ);
    expect(handleabi::info_rights(info) == 0x3FF && handleabi::info_kind(info) == 3 && handleabi::info_subtype(info) == 2 && info > 0,
           "vm abi: info carries the stream subtype and stays positive");
    expect(handleabi::info_pack(0x103, 3) == 0x30103, "vm abi: the subtype defaults to none and the old packing is unchanged");

    expect(vmregion::pte_flags(vmregion::PROT_READ) == vmregion::PTE_NO_EXECUTE, "vm abi: read maps NX");
    expect(vmregion::pte_flags(vmregion::PROT_NONE) == (vmregion::PTE_NO_EXECUTE | vmregion::PTE_NO_ACCESS), "vm abi: no access maps NX and closed to ring 3");
    expect(vmregion::pte_flags(vmregion::PROT_READ | vmregion::PROT_WRITE) == (vmregion::PTE_NO_EXECUTE | vmregion::PTE_WRITABLE), "vm abi: read-write maps NX and writable");
    expect(vmregion::pte_flags(vmregion::PROT_READ | vmregion::PROT_EXEC) == 0, "vm abi: read-execute maps executable and read-only");
    bool wx = false;
    for (u32 prot = 0; prot < 16; ++prot) {
        if (vmregion::check_prot(prot, vmregion::PROT_ALL) != Status::Ok) continue;
        u64 f = vmregion::pte_flags(prot);
        if ((f & vmregion::PTE_WRITABLE) && !(f & vmregion::PTE_NO_EXECUTE)) wx = true;
    }
    expect(!wx, "vm abi: no accepted protection yields a writable and executable page");
}

static u64 xs_state = 0x9E3779B97F4A7C15ull;
static u64 xs() {
    xs_state ^= xs_state << 13;
    xs_state ^= xs_state >> 7;
    xs_state ^= xs_state << 17;
    return xs_state;
}

static bool apx_oracle(const u8* b, u64 n) {
    if (n < 64) return false;
    auto r32 = [&](int o) { return static_cast<u64>(b[o]) | (static_cast<u64>(b[o + 1]) << 8) | (static_cast<u64>(b[o + 2]) << 16) | (static_cast<u64>(b[o + 3]) << 24); };
    if (r32(0) != 0x31585041ull) return false;
    if ((b[4] | (b[5] << 8)) != 1) return false;
    if ((b[6] | (b[7] << 8)) != 64) return false;
    for (int i = 44; i < 64; ++i) if (b[i]) return false;
    u64 flags = r32(8), coff = r32(12), cbytes = r32(16), entry = r32(20), dpages = r32(24), doff = r32(28), dbytes = r32(32), fbytes = r32(36), sum = r32(40);
    if (flags > 2) return false;
    if (cbytes == 0 || cbytes > 512ull * 4096) return false;
    if (dpages > 512) return false;
    if (dbytes > dpages * 4096) return false;
    if (entry >= cbytes) return false;
    if (coff % 16 || doff % 16) return false;
    if (coff < 64) return false;
    if (n > 64 + 2ull * 512 * 4096) return false;
    if (fbytes != n) return false;
    if (coff + cbytes > n) return false;
    u64 end = coff + cbytes;
    if (dbytes == 0) {
        if (doff != 0) return false;
    } else {
        if (doff < 64 || doff + dbytes > n) return false;
        bool disjoint = doff + dbytes <= coff || doff >= coff + cbytes;
        if (!disjoint) return false;
        if (doff + dbytes > end) end = doff + dbytes;
    }
    if (end != n) return false;
    u32 c = 0xFFFFFFFFu;
    for (u64 i = 64; i < n; ++i) {
        c ^= b[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return static_cast<u64>(~c) == sum;
}

static_assert(apx::code_base(0) == userabi::CODE_BASE && apx::code_base(apx::FLAG_HIGH) == userabi::HIGH_CODE_BASE);
static_assert(userabi::HIGH_CODE_BASE >= vmregion::WINDOW_END && userabi::HIGH_DATA_BASE + apx::MAX_DATA_BYTES <= userabi::STACK_TOP - userabi::STACK_PAGES * apx::PAGE, "a high image lies between the window and the stack");
static_assert(apx::code_base(apx::FLAG_NARROW) == userabi::NARROW_CODE_BASE && userabi::NARROW_DATA_BASE + apx::MAX_DATA_BYTES <= 0x80000000ull, "a narrow image lies below 2 GiB, so its addresses keep their value as signed words");
static_assert(userabi::DATA_DISTANCE >= apx::MAX_CODE_BYTES, "the data of an image starts behind the largest code");

static usize apx_build(u8* out, usize cap, u32 code_bytes, u32 entry, u32 dpages, u32 dbytes, u8 seed) {
    static u8 code[apx::MAX_CODE_BYTES + 16];
    static u8 data[apx::MAX_DATA_BYTES + 16];
    for (u32 i = 0; i < code_bytes; ++i) code[i] = static_cast<u8>(seed + i * 7);
    for (u32 i = 0; i < dbytes; ++i) data[i] = static_cast<u8>(seed ^ (i * 13));
    usize w = 0;
    if (!apx::pack(code, code_bytes, entry, dpages, data, dbytes, out, cap, &w)) return 0;
    return w;
}

static void apx_tests() {
    static u8 buf[apx::MAX_FILE_BYTES + 64];

    struct Tiny {
        u8 bytes[128];
        usize n;
    };
    constexpr Tiny tiny = [] {
        constexpr u8 tiny_code[4] = { 0x90, 0x90, 0xC3, 0xCC };
        Tiny t{};
        apx::pack(tiny_code, 4, 2, 1, nullptr, 0, t.bytes, 128, &t.n);
        return t;
    }();
    static_assert(tiny.n == 68, "a header plus four code bytes");
    static_assert(apx::parse(tiny.bytes, tiny.n).status == apx::Status::Ok, "a packed image parses at compile time");
    expect(apx::crc32(reinterpret_cast<const u8*>("123456789"), 9) == 0xCBF43926u, "crc32 matches the standard check value");

    struct Shape { u32 code, entry, dpages, dbytes; };
    const Shape shapes[] = {
        { 1, 0, 0, 0 }, { 4096, 4095, 0, 0 }, { 100, 50, 1, 0 }, { 100, 99, 1, 1 }, { 4097, 4096, 2, 4096 },
        { 17, 3, 8, 8 * 4096 }, { 512 * 4096, 512 * 4096 - 1, 512, 512 * 4096 }, { 512 * 4096, 0, 0, 0 }, { 33, 32, 64, 4095 },
    };
    bool all_round = true;
    for (const Shape& sh : shapes) {
        usize n = apx_build(buf, sizeof(buf), sh.code, sh.entry, sh.dpages, sh.dbytes, static_cast<u8>(sh.code));
        apx::Parsed p = apx::parse(buf, n);
        bool ok = n != 0 && p.status == apx::Status::Ok && p.header.code_bytes == sh.code && p.header.entry_offset == sh.entry &&
                  p.header.data_pages == sh.dpages && p.header.data_bytes == sh.dbytes && p.header.file_bytes == n &&
                  p.header.code_offset == 64 && apx_oracle(buf, n);
        if (ok && sh.dbytes) ok = p.header.data_offset % 16 == 0 && p.header.data_offset >= 64 + sh.code && p.header.data_offset < 64 + sh.code + 16;
        if (!ok) all_round = false;
    }
    expect(all_round, "apx: packed images of every shape parse and match the oracle");

    expect(apx_build(buf, sizeof(buf), 512 * 4096 + 1, 0, 0, 0, 1) != 0 ? apx::parse(buf, apx::pack_size(512 * 4096 + 1, 0)).status == apx::Status::CodeTooLarge : true,
           "apx: code above the limit is refused");

    usize n = apx_build(buf, sizeof(buf), 300, 17, 2, 120, 5);
    static u8 good[apx::MAX_FILE_BYTES + 64];
    for (usize i = 0; i < n; ++i) good[i] = buf[i];

    bool trunc_ok = true;
    for (usize t = 0; t < n; ++t) {
        apx::Parsed p = apx::parse(good, t);
        if (p.status == apx::Status::Ok || apx_oracle(good, t)) trunc_ok = false;
    }
    expect(trunc_ok, "apx: every truncation of a valid image is refused");

    bool grow_ok = true;
    for (usize extra = 1; extra < 40; ++extra) {
        for (usize i = 0; i < n; ++i) buf[i] = good[i];
        for (usize i = 0; i < extra; ++i) buf[n + i] = static_cast<u8>(i);
        if (apx::parse(buf, n + extra).status == apx::Status::Ok) grow_ok = false;
    }
    expect(grow_ok, "apx: trailing bytes are refused");

    u64 mismatches = 0, accepted = 0, rejected = 0;
    for (usize pos = 0; pos < n; ++pos) {
        for (u32 v = 0; v < 256; ++v) {
            if (v == good[pos]) continue;
            for (usize i = 0; i < n; ++i) buf[i] = good[i];
            buf[pos] = static_cast<u8>(v);
            bool a = apx::parse(buf, n).status == apx::Status::Ok;
            bool o = apx_oracle(buf, n);
            if (a != o) ++mismatches;
            if (a) ++accepted; else ++rejected;
            if (pos >= 64 && a) ++mismatches;
        }
    }
    expect(mismatches == 0, "apx: every single-byte mutation agrees with the independent oracle");
    expect(rejected > accepted, "apx: most single-byte mutations are refused");
    printf("    (%llu accepted, %llu refused)\n", static_cast<unsigned long long>(accepted), static_cast<unsigned long long>(rejected));

    u64 bit_miss = 0;
    for (usize pos = 0; pos < n; ++pos) {
        for (int bit = 0; bit < 8; ++bit) {
            for (usize i = 0; i < n; ++i) buf[i] = good[i];
            buf[pos] ^= static_cast<u8>(1u << bit);
            if ((apx::parse(buf, n).status == apx::Status::Ok) != apx_oracle(buf, n)) ++bit_miss;
        }
    }
    expect(bit_miss == 0, "apx: every single-bit flip agrees with the oracle");

    u64 field_miss = 0, field_ok = 0;
    for (int round = 0; round < 400000; ++round) {
        for (usize i = 0; i < n; ++i) buf[i] = good[i];
        int fields = 1 + static_cast<int>(xs() % 3);
        for (int f = 0; f < fields; ++f) {
            int off = static_cast<int>((xs() % 11) * 4);
            u32 v;
            switch (xs() % 7) {
                case 0: v = 0; break;
                case 1: v = 0xFFFFFFFFu; break;
                case 2: v = 0xFFFFFFF0u; break;
                case 3: v = static_cast<u32>(xs()); break;
                case 4: v = static_cast<u32>(xs() % 0x20000); break;
                case 5: v = static_cast<u32>(n + (xs() % 5)) - 2; break;
                default: v = static_cast<u32>(xs() % 600); break;
            }
            if (off == 0 && (xs() & 3)) continue;
            if (off == 4 && (xs() & 3)) continue;
            apx::wr32(buf + off, v);
        }
        if (xs() & 1) {
            u32 crc = apx::crc32(buf + 64, n - 64);
            apx::wr32(buf + 40, crc);
        }
        bool a = apx::parse(buf, n).status == apx::Status::Ok;
        bool o = apx_oracle(buf, n);
        if (a != o) ++field_miss;
        if (a) ++field_ok;
    }
    expect(field_miss == 0, "apx: 400k random header-field rewrites agree with the oracle");
    expect(field_ok > 0, "apx: the field fuzz reached accepted images");

    u64 rand_miss = 0;
    for (int round = 0; round < 20000; ++round) {
        usize len = static_cast<usize>(xs() % 300);
        for (usize i = 0; i < len; ++i) buf[i] = static_cast<u8>(xs());
        if (apx::parse(buf, len).status == apx::Status::Ok || apx_oracle(buf, len)) ++rand_miss;
    }
    expect(rand_miss == 0, "apx: random garbage is never accepted");

    u64 big_miss = 0;
    for (int round = 0; round < 250; ++round) {
        u32 cb = 1 + static_cast<u32>(xs() % (512 * 4096));
        u32 dp = static_cast<u32>(xs() % 513);
        u32 db = dp ? static_cast<u32>(xs() % (dp * 4096ull + 1)) : 0;
        u32 en = static_cast<u32>(xs() % cb);
        usize w = apx_build(buf, sizeof(buf), cb, en, dp, db, static_cast<u8>(round));
        if (!w) { ++big_miss; continue; }
        if (apx::parse(buf, w).status != apx::Status::Ok || !apx_oracle(buf, w)) ++big_miss;
        if (apx::parse(buf, w - 1).status == apx::Status::Ok) ++big_miss;
        usize flip = static_cast<usize>(xs() % w);
        buf[flip] ^= static_cast<u8>(1u << (xs() % 8));
        if ((apx::parse(buf, w).status == apx::Status::Ok) != apx_oracle(buf, w)) ++big_miss;
    }
    expect(big_miss == 0, "apx: 250 random shapes round-trip, refuse truncation, and agree with the oracle after a flip");

    for (usize i = 0; i < n; ++i) buf[i] = good[i];
    apx::Parsed head = apx::parse_header(buf, 64, n);
    expect(head.status == apx::Status::Ok, "apx: the header alone validates against the full file size");
    expect(apx::parse_header(buf, 63, n).status == apx::Status::Truncated, "apx: a short header read is Truncated");
    expect(apx::parse_header(buf, 64, n + 1).status == apx::Status::SizeMismatch, "apx: a wrong file size is refused");
    expect(apx::parse_header(buf, 64, 0xFFFFFFFFFFull).status == apx::Status::SizeMismatch, "apx: an enormous file size is refused");
    const char* names[] = { apx::status_name(apx::Status::Ok), apx::status_name(apx::Status::BadChecksum), apx::status_name(apx::Status::Overlap) };
    expect(names[0][0] == 'o' && names[1][0] == 'c' && names[2][0] == 's', "apx: status names are populated");
}

static usize apx_forge(u8* out, usize cap, u32 code_off, u32 code_bytes, u32 entry, u32 dpages, u32 data_off, u32 data_bytes, usize total) {
    if (total > cap) return 0;
    for (usize i = 0; i < total; ++i) out[i] = static_cast<u8>(i * 31 + 7);
    apx::Header h{};
    h.code_offset = code_off;
    h.code_bytes = code_bytes;
    h.entry_offset = entry;
    h.data_pages = dpages;
    h.data_offset = data_off;
    h.data_bytes = data_bytes;
    h.file_bytes = static_cast<u32>(total);
    h.checksum = apx::crc32(out + 64, total - 64);
    apx::encode(h, out);
    return total;
}

static void apx_layout_tests() {
    static u8 big[0x500200];
    auto st = [&](u32 co, u32 cb, u32 en, u32 dp, u32 doff, u32 db, usize total) {
        usize n = apx_forge(big, sizeof(big), co, cb, en, dp, doff, db, total);
        return apx::parse(big, n).status;
    };
    expect(st(64, 100, 0, 1, 176, 16, 192) == apx::Status::Ok, "apx layout: code then aligned data is accepted");
    expect(st(64, 100, 0, 1, 165, 16, 181) == apx::Status::Misaligned, "apx layout: an unaligned data section is refused");
    expect(st(65, 100, 0, 1, 0, 0, 165) == apx::Status::Misaligned, "apx layout: an unaligned code section is refused");
    expect(st(64, 100, 0, 1, 16, 16, 164) == apx::Status::BadDataRange, "apx layout: data inside the header is refused");
    expect(st(128, 100, 0, 0, 0, 0, 228) == apx::Status::Ok, "apx layout: padding between the header and the code is accepted");
    expect(st(0x500000, 16, 0, 0, 0, 0, 0x500010) == apx::Status::SizeMismatch, "apx layout: a padded file above the size cap is refused");
    expect(st(64 + 4096, 16, 0, 1, 64, 16, 64 + 4096 + 16) == apx::Status::Ok, "apx layout: data placed before the code is accepted");
    expect(st(64, 100, 0, 1, 80, 16, 164) == apx::Status::Overlap, "apx layout: data inside the code is refused");
    expect(st(64, 100, 100, 1, 176, 16, 192) == apx::Status::BadEntry, "apx layout: an entry one past the code is refused");
    expect(st(64, 100, 99, 1, 176, 16, 192) == apx::Status::Ok, "apx layout: the last code byte is a valid entry");
    expect(st(64, 100, 0, 0, 176, 16, 192) == apx::Status::DataTooLarge, "apx layout: data without pages is refused");
    expect(st(64, 100, 0, 1, 0, 0, 164) == apx::Status::Ok, "apx layout: data pages without initial data are accepted");
    expect(st(64, 100, 0, 1, 64, 0, 164) == apx::Status::BadDataRange, "apx layout: a data offset without data is refused");
}

static void file_abi_tests() {
    using lens::Status;
    static_assert(userabi::SYS_FILE_OPEN == 23 && userabi::SYS_PROCESS_KILL == 32, "syscall numbers 23 to 32");
    expect(userabi::SYS_FILE_OPEN == 23 && userabi::SYS_FILE_READ == 24 && userabi::SYS_FILE_WRITE == 25 && userabi::SYS_FILE_STAT == 26 &&
               userabi::SYS_FILE_CREATE == 27 && userabi::SYS_DIR_ENTRY == 28 && userabi::SYS_PIPE_CREATE == 29 &&
               userabi::SYS_PROCESS_CREATE == 30 && userabi::SYS_PROCESS_STATUS == 31 && userabi::SYS_PROCESS_KILL == 32,
           "file abi: syscall numbers 23 to 32");
    expect(fileabi::path_len_ok(1) && fileabi::path_len_ok(255) && !fileabi::path_len_ok(0) && !fileabi::path_len_ok(256) && !fileabi::path_len_ok(~0ull),
           "file abi: path lengths 1 to 255 only");
    expect(fileabi::path_text_ok("a/b", 3) && !fileabi::path_text_ok("a\0b", 3) && !fileabi::path_text_ok("a", 0), "file abi: embedded NULs are refused");
    expect(fileabi::rights_ok(0x3FF) && fileabi::rights_ok(0) && !fileabi::rights_ok(0x400) && !fileabi::rights_ok(0x10000) && !fileabi::rights_ok(1ull << 40),
           "file abi: only the ten defined rights are accepted");
    expect(fileabi::clamp_io(0) == 0 && fileabi::clamp_io(1) == 1 && fileabi::clamp_io(65536) == 65536 && fileabi::clamp_io(65537) == 65536 && fileabi::clamp_io(~0ull) == 65536,
           "file abi: a transfer is clamped to 64 KiB");
    expect(fileabi::error_of(Status::NotFound) == fileabi::ERR_NOTFOUND && fileabi::error_of(Status::Exists) == handleabi::ERR_EXISTS &&
               fileabi::error_of(Status::NotADirectory) == fileabi::ERR_WRONGTYPE && fileabi::error_of(Status::IsADirectory) == fileabi::ERR_WRONGTYPE &&
               fileabi::error_of(Status::NotAFile) == fileabi::ERR_WRONGTYPE,
           "file abi: not-found, exists and wrong-type have their own codes");
    expect(fileabi::error_of(Status::Denied) == handleabi::ERR_DENIED && fileabi::error_of(Status::NotReady) == handleabi::ERR_AGAIN &&
               fileabi::error_of(Status::Closed) == handleabi::ERR_CLOSED && fileabi::error_of(Status::StaleLens) == handleabi::ERR_BADHANDLE &&
               fileabi::error_of(Status::TableFull) == userabi::ERR_LIMIT && fileabi::error_of(Status::ReadOnly) == handleabi::ERR_DENIED,
           "file abi: other statuses keep the handle ABI codes");
    expect(fileabi::error_of(Status::NotEmpty) == fileabi::ERR_NOTEMPTY && fileabi::error_of(Status::Busy) == fileabi::ERR_BUSY && fileabi::error_of(Status::NoSpace) == fileabi::ERR_NOSPACE,
           "file abi: a directory that is not empty, a busy file and a full disk have their own codes");
    expect(fileabi::ERR_NOTEMPTY == -17 && fileabi::ERR_BUSY == -18 && fileabi::ERR_NOSPACE == -19 && fileabi::ERR_NOTEMPTY != fileabi::ERR_WRONGTYPE,
           "file abi: the new error numbers");
    expect(userabi::SYS_FILE_UNLINK == 36 && userabi::SYS_FILE_RENAME == 37 && userabi::SYS_FILE_RESIZE == 38 && fileabi::UNLINK_FLAGS_MASK == 1 && fileabi::RENAME_FLAGS_MASK == 3,
           "file abi: unlink, rename and resize are numbers 36 to 38 with one flag each");
    bool distinct = true;
    const i64 codes[] = { userabi::ERR_NOSYS, userabi::ERR_FAULT, userabi::ERR_INVAL, userabi::ERR_LIMIT, handleabi::ERR_AGAIN, handleabi::ERR_CLOSED,
                          handleabi::ERR_DENIED, handleabi::ERR_BADHANDLE, handleabi::ERR_TOOBIG, handleabi::ERR_TIMEDOUT, handleabi::ERR_CANCELLED,
                          handleabi::ERR_EXISTS, handleabi::ERR_NOTMAPPED, handleabi::ERR_BADIMAGE, fileabi::ERR_NOTFOUND, fileabi::ERR_WRONGTYPE };
    for (usize i = 0; i < sizeof(codes) / sizeof(codes[0]); ++i)
        for (usize j = i + 1; j < sizeof(codes) / sizeof(codes[0]); ++j)
            if (codes[i] == codes[j]) distinct = false;
    expect(distinct, "file abi: every error code is distinct");
    expect(fileabi::stat_flags(false, false) == 0 && fileabi::stat_flags(true, false) == fileabi::STAT_READ_ONLY &&
               fileabi::stat_flags(false, true) == fileabi::STAT_DYNAMIC && fileabi::stat_flags(true, true) == 3,
           "file abi: stat flags");
    expect(handleabi::info_subtype(handleabi::info_pack(5, 3, static_cast<u8>(handleabi::SUBTYPE_PROCESS))) == 3, "file abi: the process subtype round-trips through handle_info");
    expect(fileabi::PROCESS_RIGHTS.has(lens::Right::Read) && fileabi::PROCESS_RIGHTS.has(lens::Right::Write) && fileabi::PROCESS_RIGHTS.has(lens::Right::Delegate) &&
               !fileabi::PROCESS_RIGHTS.has(lens::Right::Execute),
           "file abi: a process handle carries read, write and delegate");
    expect(fileabi::LAUNCH_RIGHTS.has_all(lens::Right::Read | lens::Right::Execute) && !fileabi::LAUNCH_RIGHTS.has(lens::Right::Write),
           "file abi: launching needs read and execute");
    expect(sizeof(fileabi::Stat) == 32 && sizeof(fileabi::DirEntry) == 280 && fileabi::MAX_PIPE_BYTES == 65536, "file abi: record sizes");
    expect(apx::MAX_FILE_BYTES == 64 + 512ull * 4096 * 2, "file abi: the largest image is a header plus the code and data limits");
    expect(userabi::CODE_BASE + static_cast<u64>(userabi::MAX_CODE_PAGES) * 4096 <= userabi::DATA_BASE &&
               userabi::DATA_BASE + static_cast<u64>(userabi::MAX_DATA_PAGES) * 4096 < userabi::STACK_TOP - userabi::STACK_PAGES * 4096ull,
           "file abi: the raised code and data limits still fit their regions");
}

struct FakeFrame {
    u64 r15, r14, r13, r12, r11, r10, r9, r8, rbp, rdi, rsi, rdx, rcx, rbx, rax, vector, error_code, rip, cs, rflags, rsp, ss;
};

struct FakeSelectors {
    usergs::Selectors now;
    u64 fs_base = 1, gs_base = 1;
    u32 loads = 0;
    usergs::Selectors read() { return now; }
    void load_ds(u16 v) { now.ds = v; ++loads; }
    void load_es(u16 v) { now.es = v; ++loads; }
    void load_fs(u16 v, u64 base) { now.fs = v; fs_base = base; ++loads; }
    void load_gs(u16 v, u64 base) { now.gs = v; gs_base = base; ++loads; }
};

static void selector_tests() {
    using usergs::Selectors;
    const Selectors flat{ 0x1B, 0x1B, 0x1B, 0x1B }, none{}, mixed{ 0x1B, 0, 0, 0x23 };
    Selectors slot = mixed;
    FakeSelectors a{ flat };
    usergs::switch_selectors(a, false, &slot, false, none, 7, 8);
    expect(a.loads == 0 && slot == mixed, "selectors: nothing happens between two threads of the kernel");
    usergs::switch_selectors(a, true, &slot, false, none, 7, 8);
    expect(a.loads == 0 && slot == flat && a.now == flat, "selectors: a thread that leaves keeps a note, and the kernel does not care");
    usergs::switch_selectors(a, false, &slot, true, flat, 7, 8);
    expect(a.loads == 0 && a.fs_base == 1 && a.gs_base == 1, "selectors: equal ones are not loaded again");
    slot = none;
    usergs::switch_selectors(a, true, &slot, true, mixed, 7, 8);
    expect(slot == flat && a.now == mixed && a.loads == 3 && a.fs_base == 7 && a.gs_base == 8, "selectors: FS and GS are loaded with the base that belongs to them");
    usergs::switch_selectors(a, false, &slot, true, flat, 5, 6);
    expect(a.now == flat && slot == flat && a.fs_base == 5 && a.gs_base == 6, "selectors: what counts is what the processor holds, not who ran before");
}

static void trap_abi_tests() {
    using namespace trapabi;
    static_assert(userabi::SYS_TRAP_HOST == 41 && userabi::SYS_TRAP_THREAD == 42 && userabi::SYS_TRAP_RETURN == 43 && userabi::SYS_FILE_SET_TIME == 44 && userabi::SYS_PROCESS_USAGE == 45 && userabi::SYS_CORD_CREATE == 46 && userabi::SYS_CORD_FINISH == 47 && userabi::SYS_FILE_LINK == 48 && userabi::SYS_FILE_IDENTITY == 49 && userabi::SYS_MOMENT == 50 && userabi::SYS_COUNT == 51 && fileabi::time_ok(0) && fileabi::time_ok(fileabi::MAX_TIME_MS) && !fileabi::time_ok(fileabi::MAX_TIME_MS + 1) && fileabi::time_ok(~0ull) && !fileabi::time_ok(~0ull - 1), "the trap calls are numbers 41 to 43");
    const Host good{ 0x401000, 0x400000, 0x200000, WANT_ALL };
    expect(host_ok(good) && host_ok({ 0x400000, 0x400000, 1, WANT_FAULTS }), "trap abi: a host entry anywhere in its range is accepted");
    expect(!host_ok({ 0x3FFFFF, 0x400000, 0x1000, 1 }) && !host_ok({ 0x401000, 0x400000, 0x1000, 1 }) && !host_ok({ 0x400000, 0x400000, 0, 1 }) && !host_ok({ 0, 0, 0x1000, 1 }) &&
               !host_ok({ 0x400000, 0x400000, 0x1000, 0 }) && !host_ok({ 0x400000, 0x400000, 0x1000, 8 }) && host_ok({ 0x400000, 0x400000, 0x1000, WANT_KNOWN }) && !host_ok({ 0x400000, 0x400000, userabi::USER_LIMIT, 1 }) &&
               !host_ok({ 0x400000, 0x400000, ~0ull, 1 }) && !host_ok({ userabi::USER_LIMIT, userabi::USER_LIMIT, 1, 1 }),
           "trap abi: an entry outside the range, an empty or wrapping range and unknown bits are refused");
    expect(issued_by_host(good, 0x400002) && issued_by_host(good, 0x600001) && !issued_by_host(good, 0x600002) && !issued_by_host(good, 0x400001) && !issued_by_host(good, 0) &&
               !issued_by_host(good, 1),
           "trap abi: a system call belongs to the host when its first byte is in the range");
    const Host ticking{ 0x401000, 0x400000, 0x200000, WANT_KNOWN };
    expect(tick_due(ticking, 0x700000, 100, 100 + TICK_MS) && !tick_due(ticking, 0x700000, 100, 99 + TICK_MS) && !tick_due(ticking, 0x700000, 0, 5000) && !tick_due(ticking, 0x700000, 100, 50) && !tick_due(good, 0x700000, 100, 5000),
           "trap abi: a tick comes after enough time in foreign code, and only to a host that asked");
    expect(!tick_due(ticking, 0x400000, 100, 5000) && !tick_due(ticking, 0x5FFFFF, 100, 5000) && tick_due(ticking, 0x600000, 100, 5000) && tick_due(ticking, 0x3FFFFF, 100, 5000) && !tick_due(ticking, userabi::USER_LIMIT, 100, 5000),
           "trap abi: a tick never interrupts the host's own code");
    expect(area_ok(0x10000, 0x20000) && !area_ok(0x10008, 0x20000) && !area_ok(0x10000, 0x20008) && !area_ok(0, 0x20000) && !area_ok(0x10000, 0) &&
               !area_ok(userabi::USER_LIMIT - 176, 0x20000) && area_ok(userabi::USER_LIMIT - 192, userabi::USER_LIMIT) && !area_ok(0x10000, userabi::USER_LIMIT + 16) && !area_ok(~0ull & ~15ull, 0x20000),
           "trap abi: the record and the stack must be aligned and in user space");
    bool good_code = true;
    FakeFrame f;
    u64* words = reinterpret_cast<u64*>(&f);
    for (u32 i = 0; i < sizeof(f) / 8; ++i) words[i] = 0x1111 * (i + 1);
    f.cs = userabi::SELECTOR_USER_CODE;
    const FakeFrame before = f;
    Record r = capture(f, KIND_FAULT, 0xABC);
    expect(r.kind == 1 && r.vector == before.vector && r.error == before.error_code && r.address == 0xABC, "trap abi: a fault record names its vector, error and address");
    expect(r.code == before.cs && r.reserved == 0 && !narrow(r), "trap abi: a record tells which code segment was running");
    FakeFrame low = before;
    low.cs = userabi::SELECTOR_USER_CODE32;
    low.rax = low.rsp = low.rip = 0xFFFFFFFF80001234ull;
    low.r8 = ~0ull;
    const Record thin = capture(low, KIND_FAULT, 0);
    expect(narrow(thin) && thin.rax == 0x80001234 && thin.rsp == 0x80001234 && thin.rip == 0x80001234 && thin.r8 == ~0ull && resumable(thin), "trap abi: 32-bit code has 32 bits of each of its registers");
    resume(low, thin);
    expect(low.cs == userabi::SELECTOR_USER_CODE32 && low.rip == 0x80001234, "trap abi: 32-bit code goes on as 32-bit code");
    static const u64 codes[] = { 0x08, 0x10, 0x18, 0x1B, 0x20, 0x28, 0x30, 0x33, 0x1002B, ~0ull };
    for (u64 code : codes) {
        Record other = thin;
        other.code = code;
        good_code = good_code && !resumable(other);
    }
    Record wide = thin, tall = thin, marked = thin, plain = thin;
    wide.rip = userabi::LOW_LIMIT;
    tall.rsp = userabi::LOW_LIMIT;
    marked.reserved = 1;
    plain.code = 0;
    expect(good_code && !resumable(wide) && !resumable(tall) && !resumable(marked) && resumable(plain) && !narrow(plain), "trap abi: no other segment is ever loaded, and 32-bit code stays below 4 GiB");
    Record c = capture(f, KIND_SYSCALL, 0);
    expect(c.kind == 2 && c.vector == 0 && c.error == 0 && c.rax == before.rax, "trap abi: a system call record has no vector");
    enter(f, good, 0x10000, 0x20000);
    expect(f.rdi == 0x10000 && f.rip == good.entry && f.rsp == 0x20000 - 8 && f.rflags == FLAGS_FORCED && f.rax == 0 && f.rcx == 0 && f.r11 == 0 && f.r15 == 0 && f.cs == userabi::SELECTOR_USER_CODE && f.ss == userabi::SELECTOR_USER_DATA,
           "trap abi: the host starts with its record, its stack and nothing of the guest's, as 64-bit code in ring 3");
    resume(f, r);
    bool same = true;
    const u64* now = reinterpret_cast<const u64*>(&f);
    const u64* old = reinterpret_cast<const u64*>(&before);
    for (u32 i = 0; i < 15; ++i) same = same && now[i] == old[i];
    expect(same && f.rip == before.rip && f.rsp == before.rsp && f.cs == userabi::SELECTOR_USER_CODE && f.ss == userabi::SELECTOR_USER_DATA && f.vector == VECTOR_FULL_RETURN, "trap abi: resuming a record puts every register back, and only a selector of ring 3");
    expect(clean_flags(~0ull) == (FLAGS_KEPT | FLAGS_FORCED) && clean_flags(0) == FLAGS_FORCED && (clean_flags(~0ull) & 0x3F100ull & ~0x200ull) == 0, "trap abi: a record cannot turn interrupts off, trace, or raise its I/O privilege");
    Record away = r;
    away.rip = userabi::USER_LIMIT;
    Record nowhere = r;
    nowhere.rip = 0;
    expect(resumable(r) && !resumable(away) && !resumable(nowhere), "trap abi: a record resumes in user space only");
}

static void clock_abi_tests() {
    static_assert(userabi::SYS_CLOCK == 33 && userabi::SYS_COUNT == 51, "the clock call is number 33");
    static_assert(sizeof(userabi::ClockRecord) == 32, "the clock record is four words");
    expect(__builtin_offsetof(userabi::ClockRecord, uptime_ms) == 0 && __builtin_offsetof(userabi::ClockRecord, wall_ms) == 8 &&
               __builtin_offsetof(userabi::ClockRecord, tsc_khz) == 16 && __builtin_offsetof(userabi::ClockRecord, flags) == 24,
           "clock abi: the record fields are at offsets 0, 8, 16 and 24");
    expect(userabi::CLOCK_WALL_VALID == 1 && userabi::CLOCK_TSC_USABLE == 2 && userabi::CLOCK_FLAGS_ALL == 3 && (userabi::CLOCK_WALL_VALID & userabi::CLOCK_TSC_USABLE) == 0,
           "clock abi: two distinct flag bits");
    bool table_ok = true;
    for (u32 mask = 0; mask < 8; ++mask) {
        bool invariant = (mask & 1) != 0, assumed = (mask & 2) != 0, known = (mask & 4) != 0;
        bool want = invariant && !assumed && known;
        table_ok = table_ok && userabi::tsc_usable(known ? 2000000 : 0, assumed, invariant) == want;
    }
    expect(table_ok, "clock abi: the counter is only offered when it is calibrated, measured and invariant");
    expect(!userabi::tsc_usable(0, false, true) && userabi::tsc_usable(1, false, true) && !userabi::tsc_usable(~0ull, true, true), "clock abi: a zero frequency or an assumed one is never usable");
}

static bool same_text(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

struct StartupCase {
    u8 message[startup::MAX_MESSAGE];
    u32 length = 0;
    startup::Header header;
    startup::Parsed parsed;

    i32 take(const u8* bytes, u32 n, u32 handles, const u8* apart = nullptr) {
        startup::clear(&parsed);
        i32 r = startup::decode(bytes, n, handles, &header);
        if (r != startup::OK) return r;
        return startup::split(header, apart ? apart : bytes + sizeof(startup::Header), &parsed);
    }
};

static void null_handle_tests() {
    using namespace startup;
    static ::StartupCase c;
    const char* argv[] = { "prog" };
    const u16 flags[] = { FLAG_NULL_INPUT, FLAG_NULL_OUTPUT, FLAG_NULL_ERRORS };
    const u32 slots[] = { STDIN, STDOUT, STDERR };
    bool kept = true;
    bool refused = true;
    for (u32 i = 0; i < 3; ++i) {
        Strings s{ argv, 1 };
        s.nulls = flags[i];
        for (u32 k = 0; k < 3; ++k) {
            u32 present = 1u << slots[k];
            i32 r = encode(s, present, c.message, sizeof(c.message), &c.length);
            if (k == i) {
                refused = refused && r == ERR_MALFORMED;
                Strings plain{ argv, 1 };
                refused = refused && encode(plain, present, c.message, sizeof(c.message), &c.length) == OK;
                reinterpret_cast<Header*>(c.message)->flags = flags[i];
                refused = refused && c.take(c.message, c.length, 1) == ERR_MALFORMED;
            } else {
                kept = kept && r == OK && c.take(c.message, c.length, 1) == OK && c.parsed.nulls == flags[i];
            }
        }
    }
    expect(kept, "startup: which standard handles are the null device survives");
    expect(refused, "startup: a standard handle cannot be the null device and a handle at once");
    Strings wrong{ argv, 1 };
    wrong.nulls = FLAG_START_AT;
    expect(encode(wrong, 0, c.message, sizeof(c.message), &c.length) == ERR_MALFORMED, "startup: only the null-device flags are taken as such");
}

static void terminal_tests() {
    using namespace startup;
    static ::StartupCase c;
    const char* argv[] = { "prog" };
    constexpr u32 IN = 1u << STDIN, OUT = 1u << STDOUT, ERR = 1u << STDERR, KEY = 1u << KEYS;
    auto sent = [&](u16 terminals, u32 present, u16 columns, u16 rows, u16 nulls = 0) {
        Strings s{ argv, 1 };
        s.terminals = terminals;
        s.nulls = nulls;
        s.columns = columns;
        s.rows = rows;
        i32 r = encode(s, present, c.message, sizeof(c.message), &c.length);
        if (r == OK) {
            r = c.take(c.message, c.length, static_cast<u32>(__builtin_popcount(present)));
            if (r == OK && (c.parsed.terminals != terminals || c.parsed.columns != columns || c.parsed.rows != rows || c.parsed.nulls != nulls || c.parsed.present != present)) return -100;
            return r;
        }
        Strings plain{ argv, 1 };
        if (encode(plain, present & ~KEY, c.message, sizeof(c.message), &c.length) != OK) return r;
        Header* h = reinterpret_cast<Header*>(c.message);
        h->flags = static_cast<u16>(terminals | nulls);
        h->present = static_cast<decltype(h->present)>(present);
        h->columns = columns;
        h->rows = rows;
        return c.take(c.message, c.length, static_cast<u32>(__builtin_popcount(present))) == r ? r : -101;
    };
    expect(sent(FLAG_TERMINALS, OUT | ERR | KEY, 160, 50) == OK, "startup: a program at a terminal gets its keyboard and size");
    expect(sent(FLAG_TERMINAL_OUTPUT | FLAG_TERMINAL_ERRORS, IN | OUT | ERR | KEY, 80, 24) == OK, "startup: the keyboard comes along when text is piped in");
    expect(sent(FLAG_TERMINAL_OUTPUT, OUT, 80, 24) == OK, "startup: a screen without a keyboard is accepted");
    expect(sent(FLAG_TERMINAL_INPUT, 0, 80, 24) == ERR_MALFORMED, "startup: input from a terminal needs the keyboard");
    expect(sent(FLAG_TERMINALS, IN | OUT | ERR | KEY, 80, 24) == ERR_MALFORMED && sent(FLAG_TERMINALS, OUT | ERR | KEY, 80, 24, FLAG_NULL_INPUT) == ERR_MALFORMED, "startup: input is the keyboard, a handle or the null device, never two of them");
    expect(sent(0, KEY, 0, 0) == ERR_MALFORMED, "startup: a keyboard without a terminal is refused");
    expect(sent(FLAG_TERMINALS, OUT | ERR | KEY | 1u << SHARED, 80, 24) == OK && sent(FLAG_TERMINAL_OUTPUT, OUT | 1u << SHARED, 80, 24) == ERR_MALFORMED, "startup: shared terminal state comes only with the keyboard");
    expect(sent(FLAG_TERMINAL_OUTPUT, 0, 80, 24) == ERR_MALFORMED && sent(FLAG_TERMINAL_ERRORS, OUT, 80, 24) == ERR_MALFORMED, "startup: a terminal for output needs the handle to write to");
    expect(sent(FLAG_TERMINAL_OUTPUT, OUT, 0, 24) == ERR_MALFORMED && sent(FLAG_TERMINAL_OUTPUT, OUT, 80, 0) == ERR_MALFORMED && sent(0, OUT, 80, 24) == ERR_MALFORMED, "startup: a terminal has a size and nothing else does");
}

static void startup_tests() {
    using startup::Strings;
    static StartupCase c;
    const char* argv[] = { "prog", "-n", "two words", "" };
    const char* env[] = { "A=1", "PATH=ram:/apps" };
    u32 present = (1u << startup::PROGRAM) | (1u << startup::STDIN) | (1u << startup::STDOUT);
    Strings plain{ argv, 4, env, 2 };
    expect(startup::encode(plain, present, c.message, sizeof(c.message), &c.length) == startup::OK, "startup: encode succeeds");
    expect(c.length == sizeof(startup::Header) + 5 + 3 + 10 + 1 + 4 + 15, "startup: length is header plus every string with its terminator");
    expect(c.take(c.message, c.length, 3) == startup::OK, "startup: decode of a fresh encoding succeeds");
    startup::Parsed& p = c.parsed;
    expect(p.argc == 4 && p.envc == 2 && p.present == present && !p.command_line && !p.start_at, "startup: counts and presence survive");
    expect(same_text(p.argv[0], "prog") && same_text(p.argv[1], "-n") && same_text(p.argv[2], "two words") && same_text(p.argv[3], ""), "startup: arguments survive in order, including an empty one");
    expect(p.argv[4] == nullptr && p.env[2] == nullptr, "startup: both lists are null-terminated");
    expect(same_text(p.env[0], "A=1") && same_text(p.env[1], "PATH=ram:/apps"), "startup: environment survives in order");
    expect(startup::handle_index(present, startup::PROGRAM) == 0 && startup::handle_index(present, startup::DIRECTORY) == -1 &&
           startup::handle_index(present, startup::STDIN) == 1 && startup::handle_index(present, startup::STDOUT) == 2,
           "startup: handle indices pack the present slots in slot order");
    expect(startup::handle_index(present, 4) == -1 && !startup::has(present, 9), "startup: slots past the table are absent");

    u8 buf[startup::MAX_MESSAGE];
    u32 len = 0;
    expect(startup::encode(Strings{}, 0, buf, sizeof(buf), &len) == startup::OK && len == sizeof(startup::Header) && c.take(buf, len, 0) == startup::OK && p.argc == 0 && p.argv[0] == nullptr && p.env[0] == nullptr,
           "startup: an empty start-up is just the header and decodes to empty lists");

    const char* line[] = { "tool.exe", "tool.exe  \"a b\"   c" };
    Strings raw{ line, 2, env, 1 };
    raw.command_line = true;
    raw.start_at = "src/obj";
    expect(startup::encode(raw, 0, buf, sizeof(buf), &len) == startup::OK && c.take(buf, len, 0) == startup::OK && p.command_line && p.argc == 2 && same_text(p.argv[0], line[0]) && same_text(p.argv[1], line[1]) && p.envc == 1 && same_text(p.start_at, "src/obj"),
           "startup: a program name with its raw command line and a starting directory survive");
    raw.argc = 1;
    expect(startup::encode(raw, 0, buf, sizeof(buf), &len) == startup::ERR_MALFORMED, "startup: a raw command line is exactly two strings");
    null_handle_tests();
    terminal_tests();

    static const char* many[startup::MAX_ARGS + 1];
    for (u32 i = 0; i <= startup::MAX_ARGS; ++i) many[i] = "x";
    u32 bytes = 0;
    expect(startup::measure(Strings{ many, startup::MAX_ARGS }, &bytes) == startup::OK && bytes == 2 * startup::MAX_ARGS, "startup: the maximum argument count is accepted");
    expect(startup::measure(Strings{ many, startup::MAX_ARGS + 1 }, &bytes) == startup::ERR_TOO_MANY && startup::measure(Strings{ argv, 1, many, startup::MAX_ENV + 1 }, &bytes) == startup::ERR_TOO_MANY, "startup: one argument or variable past the maximum is refused");

    char big[startup::MAX_TEXT];
    for (u32 i = 0; i < sizeof(big); ++i) big[i] = 'a';
    big[sizeof(big) - 1] = 0;
    const char* fits[] = { big };
    expect(startup::encode(Strings{ fits, 1 }, 0, buf, sizeof(buf), &len) == startup::OK && len == startup::MAX_MESSAGE, "startup: text that fills the message exactly is accepted");
    const char* over[] = { big, "" };
    expect(startup::encode(Strings{ over, 2 }, 0, buf, sizeof(buf), &len) == startup::ERR_TOO_LARGE && len == 0, "startup: text one byte past the message is refused and reports no length");
    constexpr u32 APART = 1u << startup::TEXT;
    static u8 text[startup::MAX_LONG_TEXT];
    u32 at = 0;
    expect(startup::encode(Strings{ over, 2 }, APART, buf, sizeof(buf), &len) == startup::OK && len == sizeof(startup::Header), "startup: the same text beside the message is accepted");
    startup::write_text(Strings{ over, 2 }, [&](u8 b) { text[at++] = b; });
    expect(at == startup::MAX_TEXT + 1 && c.take(buf, len, 1, text) == startup::OK && p.argc == 2 && same_text(p.argv[0], big) && same_text(p.argv[1], ""), "startup: text beside the message is read from there");
    text[at - 1] = 'x';
    expect(c.take(buf, len, 1, text) == startup::ERR_MALFORMED && p.argc == 0, "startup: text beside the message must end with a terminator");
    text[at - 1] = 0;
    text[3] = 0;
    expect(c.take(buf, len, 1, text) == startup::ERR_MALFORMED && p.argc == 0 && p.argv[0] == nullptr, "startup: more strings beside the message than declared is refused");
    static char huge[startup::MAX_LONG_TEXT + 1];
    for (u32 i = 0; i < sizeof(huge); ++i) huge[i] = 'h';
    huge[startup::MAX_LONG_TEXT - 1] = 0;
    const char* largest[] = { huge };
    expect(startup::measure(Strings{ largest, 1 }, &bytes) == startup::OK && bytes == startup::MAX_LONG_TEXT, "startup: 128 KiB of text is accepted");
    startup::Header stated{};
    bool longest = startup::encode(Strings{ largest, 1 }, APART, buf, sizeof(buf), &len) == startup::OK && startup::decode(buf, len, 1, &stated) == startup::OK && stated.text == startup::MAX_LONG_TEXT;
    ++reinterpret_cast<startup::Header*>(buf)->text;
    expect(longest && startup::decode(buf, len, 1, &stated) == startup::ERR_MALFORMED && stated.text == 0, "startup: a message that claims more than 128 KiB beside it is refused");
    huge[startup::MAX_LONG_TEXT - 1] = 'h';
    huge[startup::MAX_LONG_TEXT] = 0;
    expect(startup::measure(Strings{ largest, 1 }, &bytes) == startup::ERR_TOO_LARGE && bytes == 0, "startup: one byte more is refused");
    expect(startup::encode(Strings{}, APART, buf, sizeof(buf), &len) == startup::ERR_MALFORMED, "startup: nothing beside the message is refused");

    expect(startup::encode(Strings{ argv, 1 }, 1u << startup::SLOT_COUNT, buf, sizeof(buf), &len) == startup::ERR_MALFORMED, "startup: a presence bit past the table is refused");
    expect(startup::encode(Strings{ argv, 1 }, 0, buf, sizeof(startup::Header) - 1, &len) == startup::ERR_MALFORMED, "startup: a buffer smaller than the header is refused");
    const char* holes[] = { "a", nullptr };
    expect(startup::encode(Strings{ holes, 2 }, 0, buf, sizeof(buf), &len) == startup::ERR_MALFORMED, "startup: a null string is refused");
    expect(startup::encode(Strings{ nullptr, 1 }, 0, buf, sizeof(buf), &len) == startup::ERR_MALFORMED, "startup: a count without a list is refused");
    u8 small[sizeof(startup::Header) + 4];
    expect(startup::encode(Strings{ argv, 2 }, 0, small, sizeof(small), &len) == startup::ERR_TOO_LARGE, "startup: a caller buffer smaller than the text is refused, not overrun");

    u8 bad[startup::MAX_MESSAGE];
    startup::Header h;
    auto fresh = [&]() {
        for (u32 i = 0; i < c.length; ++i) bad[i] = c.message[i];
        for (u32 i = 0; i < sizeof(h); ++i) reinterpret_cast<u8*>(&h)[i] = bad[i];
    };
    auto store = [&]() { for (u32 i = 0; i < sizeof(h); ++i) bad[i] = reinterpret_cast<const u8*>(&h)[i]; };
    auto refused = [&](i32 want, u32 handles = 3) {
        store();
        bool ok = c.take(bad, c.length, handles) == want && p.argc == 0 && p.argv[0] == nullptr && p.env[0] == nullptr;
        fresh();
        return ok;
    };
    fresh();
    expect(refused(startup::ERR_MALFORMED, 2) && refused(startup::ERR_MALFORMED, 4), "startup: a handle count that disagrees with presence is refused");
    expect(c.take(bad, c.length - 1, 3) == startup::ERR_MALFORMED && c.take(bad, sizeof(startup::Header) - 1, 0) == startup::ERR_MALFORMED && c.take(nullptr, 0, 0) == startup::ERR_MALFORMED &&
               c.take(bad, startup::MAX_MESSAGE + 1, 3) == startup::ERR_MALFORMED, "startup: a truncated, missing or oversized message is refused");
    h.magic ^= 1;
    expect(refused(startup::ERR_MALFORMED), "startup: a wrong magic is refused");
    h.version = startup::VERSION - 1;
    bool older = refused(startup::ERR_VERSION);
    h.version = startup::VERSION + 1;
    expect(refused(startup::ERR_VERSION) && older, "startup: another version is reported as such");
    h.argc = startup::MAX_ARGS + 1;
    bool args = refused(startup::ERR_TOO_MANY);
    h.envc = startup::MAX_ENV + 1;
    expect(refused(startup::ERR_TOO_MANY) && args, "startup: a count past the maximum is refused");
    h.argc = 3;
    bool fewer = refused(startup::ERR_MALFORMED);
    h.argc = 5;
    bool more = refused(startup::ERR_MALFORMED);
    h.flags = startup::FLAG_START_AT;
    expect(refused(startup::ERR_MALFORMED) && fewer && more, "startup: a number of strings that differs from the text is refused");
    h.flags = 32;
    bool unknown = refused(startup::ERR_MALFORMED);
    h.flags = startup::FLAG_COMMAND_LINE;
    expect(refused(startup::ERR_MALFORMED) && unknown, "startup: an unknown flag, or a raw command line of four strings, is refused");
    h.present = 0x380;
    expect(refused(startup::ERR_MALFORMED), "startup: a presence bit past the table is refused on decode");
    h.text += 1;
    bool longer = refused(startup::ERR_MALFORMED);
    h.present = present | APART;
    expect(refused(startup::ERR_MALFORMED, 4) && longer, "startup: a text length that disagrees with the message is refused");
    bad[c.length - 1] = 'x';
    expect(c.take(bad, c.length, 3) == startup::ERR_MALFORMED, "startup: text that is not terminated is refused");
    u32 state = 7;
    bool sane = true;
    for (u32 round = 0; round < 200000; ++round) {
        fresh();
        for (u32 k = 1 + round % 4; k > 0; --k) {
            state = state * 1103515245u + 12345u;
            bad[(state >> 16) % (round % 3 ? sizeof(startup::Header) : c.length)] = static_cast<u8>(state >> 8);
        }
        if (c.take(bad, c.length, 3) != startup::OK) continue;
        u32 total = 0;
        for (u32 i = 0; i < p.argc; ++i) total += static_cast<u32>(__builtin_strlen(p.argv[i])) + 1;
        for (u32 i = 0; i < p.envc; ++i) total += static_cast<u32>(__builtin_strlen(p.env[i])) + 1;
        if (p.start_at) total += static_cast<u32>(__builtin_strlen(p.start_at)) + 1;
        sane = sane && total == c.length - sizeof(startup::Header);
    }
    expect(sane, "startup: 200000 damaged messages are refused or decode to strings that fill the text exactly");
}

static void futex_abi_tests() {
    static_assert(userabi::SYS_FUTEX_WAIT == 34 && userabi::SYS_FUTEX_WAKE == 35 && userabi::SYS_COUNT == 51, "the futex calls are numbers 34 and 35");
    expect(userabi::futex_address_ok(0x800000) && userabi::futex_address_ok(4) && userabi::futex_address_ok(userabi::USER_LIMIT - 4), "futex: aligned user addresses, including the last word below the limit, are accepted");
    expect(!userabi::futex_address_ok(0) && !userabi::futex_address_ok(1) && !userabi::futex_address_ok(2) && !userabi::futex_address_ok(3) && !userabi::futex_address_ok(0x800002),
           "futex: null and every misalignment are refused");
    expect(!userabi::futex_address_ok(userabi::USER_LIMIT) && !userabi::futex_address_ok(userabi::USER_LIMIT - 2) && !userabi::futex_address_ok(0xFFFF800000000000ull) && !userabi::futex_address_ok(~0ull & ~3ull),
           "futex: the user limit, kernel addresses and the top of the address space are refused");
    expect(userabi::FUTEX_FOREVER == ~0ull, "futex: all ones means wait without a timeout");
}


static void slotpub_sequential_tests() {
    slotpub::Roster<4> r;
    r.reset();
    expect(r.count() == 0 && !r.visible(0) && !r.visible(3) && !r.visible(4), "slotpub: a fresh roster has nothing reserved and nothing visible");
    expect(r.reserve() == 0 && r.reserve() == 1 && r.count() == 2, "slotpub: indices are handed out in order and counted");
    expect(!r.visible(0) && !r.visible(1), "slotpub: a reserved slot is not visible until it is published");
    r.publish(1);
    expect(!r.visible(0) && r.visible(1), "slotpub: publishing one slot does not publish its neighbour");
    expect(r.reserve() == 2 && r.reserve() == 3 && r.reserve() == 4 && r.reserve() == 4 && r.count() == 4, "slotpub: a full roster reports its size and stops counting");
    expect(!r.visible(4) && !r.visible(~0u), "slotpub: an index past the end is never visible");
    r.publish(2);
    r.retire(2);
    expect(!r.visible(2) && r.count() == 4, "slotpub: a retired slot is no longer visible");
    expect(r.reserve() == 2 && !r.visible(2), "slotpub: a full roster hands out a retired slot, not yet visible");
    expect(r.reserve() == 4, "slotpub: a retired slot is handed out once");
    r.publish(2);
    expect(r.visible(2), "slotpub: a reused slot can be published again");
    r.retire(0);
    r.reset();
    expect(r.count() == 0 && !r.visible(1), "slotpub: reset forgets every reservation and publication");
    expect(r.reserve() == 0 && r.reserve() == 1 && r.reserve() == 2 && r.reserve() == 3 && r.reserve() == 4, "slotpub: reset forgets retired slots too");
}

struct SlotPayload {
    u64 a, b, c, d;
};

constexpr u32 SLOT_COUNT = 16;
constexpr u32 SLOT_WRITERS = 4;

struct SlotTable {
    slotpub::Roster<SLOT_COUNT> roster;
    SlotPayload slots[SLOT_COUNT];
    bool publish_first;
    volatile u32 finished_writers;
    u32 seen_twice;
    u32 torn;
    u32 checked;
    u32 owner[SLOT_COUNT];
};

static bool payload_whole(const SlotPayload& p) {
    return p.a != 0 && p.b == ~p.a && p.c == p.a * 3 && p.d == (p.a ^ 0x5555555555555555ull);
}

static void* slot_writer(void* arg) {
    SlotTable* t = static_cast<SlotTable*>(arg);
    for (;;) {
        u32 index = t->roster.reserve();
        if (index >= SLOT_COUNT) break;
        __atomic_add_fetch(&t->owner[index], 1u, __ATOMIC_RELAXED);
        SlotPayload& p = t->slots[index];
        u64 a = static_cast<u64>(index) + 1;
        if (t->publish_first) t->roster.publish(index);
        p.a = a;
        sched_yield();
        p.b = ~a;
        sched_yield();
        p.c = a * 3;
        sched_yield();
        p.d = a ^ 0x5555555555555555ull;
        if (!t->publish_first) t->roster.publish(index);
        sched_yield();
    }
    __atomic_add_fetch(&t->finished_writers, 1u, __ATOMIC_ACQ_REL);
    return nullptr;
}

static void* slot_reader(void* arg) {
    SlotTable* t = static_cast<SlotTable*>(arg);
    while (__atomic_load_n(&t->finished_writers, __ATOMIC_ACQUIRE) < SLOT_WRITERS) {
        u32 n = t->roster.count();
        for (u32 i = 0; i < n; ++i) {
            if (!t->roster.visible(i)) continue;
            ++t->checked;
            if (!payload_whole(t->slots[i])) ++t->torn;
        }
        sched_yield();
    }
    return nullptr;
}

static void slotpub_run(SlotTable& t, bool publish_first) {
    t.roster.reset();
    t.publish_first = publish_first;
    t.finished_writers = 0;
    t.seen_twice = 0;
    t.torn = 0;
    t.checked = 0;
    for (u32 i = 0; i < SLOT_COUNT; ++i) {
        t.slots[i] = SlotPayload{};
        t.owner[i] = 0;
    }
    pthread_t writers[SLOT_WRITERS];
    pthread_t reader;
    pthread_create(&reader, nullptr, &slot_reader, &t);
    for (u32 i = 0; i < SLOT_WRITERS; ++i) pthread_create(&writers[i], nullptr, &slot_writer, &t);
    for (u32 i = 0; i < SLOT_WRITERS; ++i) pthread_join(writers[i], nullptr);
    pthread_join(reader, nullptr);
    for (u32 i = 0; i < SLOT_COUNT; ++i)
        if (t.owner[i] != 1) ++t.seen_twice;
}

static void slotpub_race_tests() {
    static SlotTable t;
    u32 torn_total = 0;
    u32 checked_total = 0;
    u32 duplicate_total = 0;
    bool all_published = true;
    for (u32 round = 0; round < 200; ++round) {
        slotpub_run(t, false);
        torn_total += t.torn;
        checked_total += t.checked;
        duplicate_total += t.seen_twice;
        for (u32 i = 0; i < SLOT_COUNT; ++i) all_published = all_published && t.roster.visible(i) && payload_whole(t.slots[i]);
        all_published = all_published && t.roster.count() == SLOT_COUNT;
    }
    expect(duplicate_total == 0, "slotpub: 200 races of 4 writers, no index is ever handed to two of them");
    expect(all_published, "slotpub: every slot ends published, whole, and the roster reports exactly its size");
    expect(checked_total > 0 && torn_total == 0, "slotpub: a reader never sees a published slot that is only partly written");

    u32 caught = 0;
    for (u32 round = 0; round < 200 && caught == 0; ++round) {
        slotpub_run(t, true);
        caught += t.torn;
    }
    expect(caught > 0, "slotpub: publishing before the slot is written is caught by the same test (it has teeth)");
}


struct SyscallRows {
    u32 count;
    u64 number[64];
    char name[64][32];
};

static usize read_whole_file(const char* path, char* buffer, usize capacity) {
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    usize n = fread(buffer, 1, capacity - 1, f);
    fclose(f);
    buffer[n] = 0;
    return n;
}

static bool name_char(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; }

static bool starts_with_at(const char* text, const char* word) {
    for (; *word; ++word, ++text)
        if (*text != *word) return false;
    return true;
}

static void rows_from_doc(const char* text, SyscallRows* out) {
    out->count = 0;
    const char* section = nullptr;
    for (const char* p = text; *p; ++p)
        if ((p == text || p[-1] == '\n') && starts_with_at(p, "## Native syscall ABI")) {
            section = p;
            break;
        }
    if (!section) return;
    for (const char* p = section; *p;) {
        const char* line = p;
        if (line != section && starts_with_at(line, "## ")) break;
        if (line[0] == '|' && line[1] == ' ' && line[2] >= '0' && line[2] <= '9') {
            const char* q = line + 2;
            u64 n = 0;
            while (*q >= '0' && *q <= '9') n = n * 10 + static_cast<u64>(*q++ - '0');
            if (q[0] == ' ' && q[1] == '|' && q[2] == ' ' && out->count < 64) {
                q += 3;
                u32 len = 0;
                while (name_char(*q) && len < 31) out->name[out->count][len++] = *q++;
                out->name[out->count][len] = 0;
                out->number[out->count++] = n;
            }
        }
        while (*p && *p != '\n') ++p;
        if (*p) ++p;
    }
}

static void rows_from_dispatch_source(const char* text, SyscallRows* out) {
    out->count = 0;
    const char* p = text;
    for (; *p; ++p)
        if (starts_with_at(p, "g_table[")) break;
    for (; *p && out->count < 64; ++p) {
        if (p[0] == '&' && starts_with_at(p + 1, "sys_")) {
            const char* q = p + 5;
            u32 len = 0;
            while (name_char(*q) && len < 31) out->name[out->count][len++] = *q++;
            out->name[out->count][len] = 0;
            out->number[out->count] = out->count;
            ++out->count;
        }
        if (p[0] == '}' && p[1] == ';') break;
    }
}

static void rows_from_abi_header(const char* text, SyscallRows* out) {
    out->count = 0;
    for (const char* p = text; *p && out->count < 64; ++p) {
        if (!((p == text || p[-1] == '\n') && starts_with_at(p, "constexpr u64 SYS_"))) continue;
        const char* q = p + 18;
        char upper[32];
        u32 len = 0;
        while (((*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') || *q == '_') && len < 31) upper[len++] = *q++;
        upper[len] = 0;
        if (__builtin_strcmp(upper, "COUNT") == 0) continue;
        while (*q == ' ' || *q == '=') ++q;
        u64 n = 0;
        while (*q >= '0' && *q <= '9') n = n * 10 + static_cast<u64>(*q++ - '0');
        for (u32 i = 0; i < len; ++i) out->name[out->count][i] = (upper[i] >= 'A' && upper[i] <= 'Z') ? static_cast<char>(upper[i] - 'A' + 'a') : upper[i];
        out->name[out->count][len] = 0;
        out->number[out->count++] = n;
    }
}

static u32 syscall_table_problems(const SyscallRows& doc, const SyscallRows& dispatch, const SyscallRows& abi, u32 expected) {
    u32 problems = 0;
    if (doc.count != expected) ++problems;
    if (dispatch.count != expected) ++problems;
    if (abi.count != expected) ++problems;
    for (u32 i = 0; i < doc.count && i < dispatch.count; ++i) {
        if (doc.number[i] != i) ++problems;
        if (__builtin_strcmp(doc.name[i], dispatch.name[i]) != 0) ++problems;
        bool found = false;
        for (u32 k = 0; k < abi.count; ++k)
            if (abi.number[k] == i && __builtin_strcmp(abi.name[k], doc.name[i]) == 0) found = true;
        if (!found) ++problems;
    }
    return problems;
}

static void syscall_table_doc_tests() {
    static char doc_text[1 << 19];
    static char source_text[1 << 16];
    static char abi_text[1 << 16];
    static SyscallRows doc;
    static SyscallRows dispatch;
    static SyscallRows abi;
    bool read = read_whole_file("docs/RING3.md", doc_text, sizeof(doc_text)) && read_whole_file("kernel/src/userland/syscall.cpp", source_text, sizeof(source_text)) &&
                read_whole_file("kernel/include/cosmos/userabi.hpp", abi_text, sizeof(abi_text));
    expect(read, "syscall table: the documentation, the dispatch table and the ABI header can be read from the repository root");
    if (!read) return;
    rows_from_doc(doc_text, &doc);
    rows_from_dispatch_source(source_text, &dispatch);
    rows_from_abi_header(abi_text, &abi);
    expect(doc.count == userabi::SYS_COUNT && dispatch.count == userabi::SYS_COUNT && abi.count == userabi::SYS_COUNT, "syscall table: the document, the dispatch table and the ABI header each list every call");
    expect(syscall_table_problems(doc, dispatch, abi, userabi::SYS_COUNT) == 0, "syscall table: the RING3.md table, the dispatch table and the SYS_ numbers agree on every number and name");

    static SyscallRows broken;
    broken = doc;
    __builtin_memcpy(broken.name[3], doc.name[4], 32);
    expect(syscall_table_problems(broken, dispatch, abi, userabi::SYS_COUNT) > 0, "syscall table: a renamed documentation row is noticed");
    broken = doc;
    broken.count = doc.count - 1;
    expect(syscall_table_problems(broken, dispatch, abi, userabi::SYS_COUNT) > 0, "syscall table: a missing documentation row is noticed");
    broken = doc;
    broken.number[7] = 8;
    expect(syscall_table_problems(broken, dispatch, abi, userabi::SYS_COUNT) > 0, "syscall table: a row with the wrong number is noticed");
    static SyscallRows reordered;
    reordered = dispatch;
    __builtin_memcpy(reordered.name[10], dispatch.name[11], 32);
    expect(syscall_table_problems(doc, reordered, abi, userabi::SYS_COUNT) > 0, "syscall table: a dispatch table out of order is noticed");
    static SyscallRows wrong_abi;
    wrong_abi = abi;
    wrong_abi.number[5] = 6;
    expect(syscall_table_problems(doc, dispatch, wrong_abi, userabi::SYS_COUNT) > 0, "syscall table: a SYS_ constant with the wrong number is noticed");
    static SyscallRows extra;
    extra = dispatch;
    extra.count = dispatch.count + 1;
    expect(syscall_table_problems(doc, extra, abi, userabi::SYS_COUNT) > 0, "syscall table: a call added to the dispatch table and not documented is noticed");
}

int main() {
    entry_fence_tests();
    range_tests();
    copy_tests();
    abi_tests();
    gs_base_tests();
    gs_model_test();
    fs_gs_pair_model_test();
    abort_policy_tests();
    procgroup_tests();
    procgroup_model_test();
    procgroup_stress_test();
    handle_abi_tests();
    vmregion_tests();
    vm_abi_tests();
    apx_tests();
    apx_layout_tests();
    file_abi_tests();
    clock_abi_tests();
    trap_abi_tests();
    selector_tests();
    startup_tests();
    futex_abi_tests();
    slotpub_sequential_tests();
    slotpub_race_tests();
    syscall_table_doc_tests();
    printf("%s\n", g_failures ? "FAILED" : "all passed");
    return g_failures ? 1 : 0;
}
