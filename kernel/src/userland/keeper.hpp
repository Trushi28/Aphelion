#pragma once
#include "internal.hpp"
#include <cosmos/lens_text.hpp>

namespace userland {

struct Hold {
    explicit Hold(orbital::Mutex& m) : m_(m) { m_.lock(); }
    ~Hold() { m_.unlock(); }
    Hold(const Hold&) = delete;
    Hold& operator=(const Hold&) = delete;
private:
    orbital::Mutex& m_;
};

struct Keeper {
    const char* name;
    const char* watch;
    bool (*ready)();
    bool (*equip)(Keeper& k, Startup* s);
    bool (*greet)(Keeper& k);
    bool (*hear)(const char* text, u32 bytes);
    void (*forget)();
    void (*turn)(Keeper& k) = nullptr;
    u32 first_rest_ms = 1000;
    bool prompt = false;

    orbital::Mutex lock{};
    lens::Table* handles = nullptr;
    lens::Lens line{};
    volatile u64 heard = 0;
    volatile bool running = false;
    volatile bool settling = false;
    Process* process = nullptr;

    bool spawn();
    bool tell(const char* text, u32 bytes);
    void settle(const char* word);
    bool afresh();
    bool alive() const { return __atomic_load_n(&running, __ATOMIC_ACQUIRE); }
    u64 news() const { return __atomic_load_n(&heard, __ATOMIC_ACQUIRE); }

private:
    static void loop(void* self);
    Process* start(i64* error);
    void listen();
    void forget_all();
};

}
