#include "keeper.hpp"
#include <cosmos/comet.hpp>
#include <cosmos/netcard.hpp>
#include <cosmos/serial.hpp>

namespace comet {

namespace {

constexpr lens::Rights MAY_CALL = lens::Right::Write | lens::Right::Delegate;

State g_state;
lens::Table* g_home = nullptr;
lens::Lens g_ask;
lens::Lens g_hear;

lens::Lens lend(lens::Lens from, lens::Table& to, lens::Rights rights) {
    userland::Hold home(g_home->lock);
    lens::Result<lens::Lens> r = lens::delegate(g_home->domain, from, to.domain, rights);
    return r.ok() ? r.value() : lens::Lens();
}

bool greet(userland::Keeper& k) {
    using lens::Right;
    netcard::Card* card = netcard::card();
    lens::Lens handles[2];
    u32 count = 0;
    u8 about[netcard::MAC_BYTES] = {};
    {
        userland::Hold table(k.handles->lock);
        handles[count++] = lend(g_hear, *k.handles, Right::Read | Right::Delegate);
        if (card) {
            lens::Result<lens::Lens> r = lens::alloc_slot(k.handles->domain, nullptr, nebula::Node{ 0, 0 }, nebula::Node{ 0, 0 }, Right::Read | Right::Write | Right::Delegate, false, 0, card->name(), card);
            handles[count++] = r.ok() ? r.value() : lens::Lens();
            mem::copy(about, card->mac, sizeof(about));
        }
    }
    for (u32 i = 0; i < count; ++i)
        if (handles[i].is_null()) return false;
    return lens::channel::send(*k.handles, k.line, lens::ConstBytes(about, card ? sizeof(about) : 1), handles, count).ok();
}

userland::Keeper g_keeper{
    "comet",
    "cometwatch",
    [] { return true; },
    [](userland::Keeper&, userland::Startup*) { return true; },
    &greet,
    [](const char* text, u32 bytes) { return g_state.hear(text, bytes); },
    [] { g_state = State{}; },
};

}

bool spawn() {
    lens::Table* home = static_cast<lens::Table*>(kheap::alloc_zeroed(sizeof(lens::Table)));
    if (!home) return false;
    new (home) lens::Table();
    if (!lens::channel::create(*home, &g_ask, &g_hear).ok()) {
        kheap::free(home);
        return false;
    }
    g_home = home;
    return g_keeper.spawn();
}

bool running() { return g_keeper.alive(); }
u64 news() { return g_keeper.news(); }

void look(State* out) {
    userland::Hold hold(g_keeper.lock);
    *out = g_state;
}

bool afresh() { return g_keeper.afresh(); }
bool recall() { return g_keeper.tell("recall", 6); }

lens::Lens give(lens::Table& to) { return g_home ? lend(g_ask, to, MAY_CALL) : lens::Lens(); }

}
