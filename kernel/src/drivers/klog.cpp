#include <cosmos/klog.hpp>
#include <cosmos/cpu.hpp>

namespace klog {

namespace {

Ring<CAPACITY> g_ring;
cpu::Spinlock g_lock;
constexpr u32 PATIENCE = 100000;
bool g_hopeless = false;

bool try_lock() { return !__atomic_exchange_n(&g_lock.locked, 1, __ATOMIC_ACQUIRE); }

/* Somebody who reads the log is done in a moment. Only a fault in the middle of reading leaves the lock taken for good. */
bool lock_soon() {
    bool mine = try_lock();
    for (u32 i = 0; !mine && !g_hopeless && i < PATIENCE; ++i) {
        asm volatile("pause");
        mine = try_lock();
    }
    g_hopeless = !mine;
    return mine;
}

}

void put(char c) {
    u64 flags = cpu::irq_save();
    if (lock_soon()) {
        g_ring.put(c);
        g_lock.unlock();
    }
    cpu::irq_restore(flags);
}

u64 tail() { return g_ring.tail_seq(); }

u32 read(u64& seq, char* out, u32 max) {
    u64 flags = cpu::irq_save();
    g_lock.lock();
    u32 n = g_ring.read(seq, out, max);
    g_lock.unlock();
    cpu::irq_restore(flags);
    return n;
}

u64 dropped(u64 from) {
    u64 flags = cpu::irq_save();
    g_lock.lock();
    u64 d = g_ring.dropped(from);
    g_lock.unlock();
    cpu::irq_restore(flags);
    return d;
}

}
