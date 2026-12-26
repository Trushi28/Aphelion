#pragma once
#include <cosmos/types.hpp>
#include <cosmos/cpu.hpp>

namespace orbital {

u64 self_token();
void mutex_wait(const u64* word, u64 contended);
void mutex_wake(const u64* word);

class Mutex {
public:
    void lock() {
        u64 me = self_token();
        if (owner() == me) { ++depth_; return; }
        if (!claim(me)) lock_contended(me);
        depth_ = 1;
    }
    bool try_lock() {
        u64 me = self_token();
        if (owner() == me) { ++depth_; return true; }
        if (!claim(me)) return false;
        depth_ = 1;
        return true;
    }
    void unlock() {
        if (!held_by_me()) cpu::hang();
        if (--depth_ != 0) return;
        if (__atomic_exchange_n(&word_, 0, __ATOMIC_ACQ_REL) & CONTENDED) mutex_wake(&word_);
    }
    bool held_by_me() const { return owner() == self_token(); }

private:
    static constexpr u64 NO_SCHEDULER = 1;
    static constexpr u64 CONTENDED = 2;

    u64 owner() const { return __atomic_load_n(&word_, __ATOMIC_RELAXED) & ~CONTENDED; }

    bool claim(u64 value) {
        u64 expected = 0;
        return __atomic_compare_exchange_n(&word_, &expected, value, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
    }

    void lock_contended(u64 me) {
        if (me == NO_SCHEDULER) {
            while (!claim(me)) cpu::pause();
            return;
        }
        for (;;) {
            u64 seen = __atomic_load_n(&word_, __ATOMIC_RELAXED);
            if (seen == 0) {
                if (claim(me | CONTENDED)) return;
                continue;
            }
            if (!(seen & CONTENDED) &&
                !__atomic_compare_exchange_n(&word_, &seen, seen | CONTENDED, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) continue;
            mutex_wait(&word_, CONTENDED);
        }
    }

    u64 word_ = 0;
    u32 depth_ = 0;
};

}
