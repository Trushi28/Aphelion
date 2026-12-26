#pragma once
#include <cosmos/apic.hpp>
#include <cosmos/cpu.hpp>
#include <cosmos/idt.hpp>
#include <cosmos/types.hpp>

namespace iowake {

class Halt {
public:
    template <typename Ready>
    void until_interrupt(Ready ready) {
        __atomic_store_n(&core_, apic::id() + 1, __ATOMIC_SEQ_CST);
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if (ready()) return;
        cpu::sti_halt();
        cpu::cli();
    }

    void completed() {
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        u32 core = __atomic_load_n(&core_, __ATOMIC_SEQ_CST);
        if (core != 0 && core - 1 != apic::id()) apic::send_ipi(core - 1, idt::VEC_RESCHED);
    }

private:
    u32 core_ = 0;
};

}
