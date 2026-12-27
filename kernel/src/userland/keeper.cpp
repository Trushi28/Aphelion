#include "keeper.hpp"
#include <cosmos/clock.hpp>
#include <cosmos/serial.hpp>

namespace userland {

namespace {

constexpr u32 TURN_MS = 100;
constexpr u32 LOOK_AGAIN_MS = 100;
constexpr u64 LONGEST_REST_MS = 60000;
constexpr u64 CALM_MS = 60000;
constexpr u64 SETTLE_MS = 3000;

}

void Keeper::listen() {
    for (;;) {
        u8 text[lens::channel::MAX_BYTES];
        lens::Result<lens::channel::Received> got = lens::channel::receive(*handles, line, lens::Bytes(text, sizeof(text)), nullptr, 0, false, nullptr, nullptr);
        if (!got.ok()) return;
        Hold hold(lock);
        if (hear(reinterpret_cast<const char*>(text), got.value().bytes)) __atomic_add_fetch(&heard, 1ull, __ATOMIC_ACQ_REL);
    }
}

Process* Keeper::start(i64* error) {
    using lens::Right;
    *error = userabi::ERR_LIMIT;
    lens::Domain& d = handles->domain;
    constexpr lens::Rights APPS = Right::Read | Right::Enumerate | Right::Execute | Right::Delegate;
    lens::Result<lens::Lens> ram = lens::delegate(lens::boot_domain(), lens::boot_root("ram"), d, lens::Rights::all());
    if (!ram.ok()) return nullptr;
    lens::Result<lens::Lens> apps = lens::open_at(d, ram.value(), "apps", APPS);
    if (!apps.ok()) return nullptr;
    lens::Result<lens::Lens> program = lens::open_at(d, apps.value(), name, Right::Read | Right::Execute);
    if (!program.ok()) return nullptr;
    const char* argv[] = { name };
    Startup s;
    s.argv = argv;
    s.argc = 1;
    s.directory = apps.value();
    s.line = &line;
    if (!equip(*this, &s)) return nullptr;
    Process* p = launch_started(name, *handles, program.value(), s, error);
    if (p && prompt) (void)orbital::set_prompt(p->threads[0].task_id);
    if (p && greet && !greet(*this)) serial::printf("[%s] could not be given what it needs\n", watch);
    return p;
}

void Keeper::forget_all() {
    Hold hold(lock);
    lens::close_all(handles->domain);
    line = lens::Lens();
    forget();
    __atomic_store_n(&running, false, __ATOMIC_RELEASE);
    __atomic_add_fetch(&heard, 1ull, __ATOMIC_ACQ_REL);
}

void Keeper::loop(void* self) {
    Keeper& k = *static_cast<Keeper*>(self);
    u64 rest = k.first_rest_ms;
    while (!k.settling) {
        if (!k.ready()) {
            orbital::sleep_ms(LOOK_AGAIN_MS);
            continue;
        }
        i64 error = 0;
        const u64 started = clock::uptime_ms();
        Process* p;
        {
            Hold hold(k.lock);
            p = k.start(&error);
            k.process = p;
            __atomic_store_n(&k.running, p != nullptr, __ATOMIC_RELEASE);
        }
        i32 status = static_cast<i32>(error);
        if (p) {
            while (!wait(p, &status, TURN_MS)) {
                k.listen();
                if (k.turn) k.turn(k);
            }
            k.listen();
            {
                Hold hold(k.lock);
                k.process = nullptr;
            }
            (void)reap(p);
        }
        k.forget_all();
        if (k.settling) return;
        const bool finished = p && status == 0 && !k.ready();
        if (finished || clock::uptime_ms() - started >= CALM_MS) rest = k.first_rest_ms;
        if (finished) continue;
        serial::printf("[%s] the keeper %s (%d); it starts again in %lu ms\n", k.name, p ? "ended" : "could not start", status, rest);
        orbital::sleep_ms(static_cast<u32>(rest));
        rest = rest * 2 < LONGEST_REST_MS ? rest * 2 : LONGEST_REST_MS;
    }
}

bool Keeper::spawn() {
    handles = static_cast<lens::Table*>(kheap::alloc_zeroed(sizeof(lens::Table)));
    if (!handles) return false;
    new (handles) lens::Table();
    return orbital::spawn(watch, &loop, this) != nullptr;
}

bool Keeper::tell(const char* text, u32 bytes) {
    Hold hold(lock);
    return !line.is_null() && lens::channel::send(*handles, line, lens::ConstBytes(reinterpret_cast<const u8*>(text), bytes), nullptr, 0).ok();
}

bool Keeper::afresh() {
    Hold hold(lock);
    return process && kill(process);
}

void Keeper::settle(const char* word) {
    __atomic_store_n(&settling, true, __ATOMIC_RELEASE);
    if (!alive()) return;
    u32 n = 0;
    while (word[n]) ++n;
    (void)tell(word, n);
    for (u64 from = clock::uptime_ms(); alive() && clock::uptime_ms() - from < SETTLE_MS;) orbital::sleep_ms(20);
}

}
