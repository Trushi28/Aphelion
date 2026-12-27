#include "keeper.hpp"
#include <cosmos/cornea.hpp>
#include <cosmos/glass.hpp>
#include <cosmos/input.hpp>
#include <cosmos/halo.hpp>
#include <cosmos/panes.hpp>
#include <cosmos/serial.hpp>

namespace panes {

namespace {

constexpr u32 FIRST_REST_MS = 100;
constexpr lens::Rights MAY_OPEN = lens::Right::Write | lens::Right::Delegate;

lens::Table* g_home = nullptr;
lens::Lens g_ask;
lens::Lens g_hear;
lens::Lens g_crown;
lens::Lens g_hear_crown;
u32 g_away = 0;
char g_place[2][8];
const char* g_argv[] = { "cornea", g_place[0], g_place[1] };

lens::Lens lend(lens::Lens from, lens::Table& to, lens::Rights rights) {
    userland::Hold home(g_home->lock);
    lens::Result<lens::Lens> r = lens::delegate(g_home->domain, from, to.domain, rights);
    return r.ok() ? r.value() : lens::Lens();
}

lens::Lens put(lens::Table& to, lens::Stream* stream, lens::Rights rights) {
    lens::Result<lens::Lens> r = lens::alloc_slot(to.domain, nullptr, nebula::Node{ 0, 0 }, nebula::Node{ 0, 0 }, rights, false, 0, stream->name(), stream);
    return r.ok() ? r.value() : lens::Lens();
}

bool asked_at(lens::Lens line) {
    lens::Wait wait{ line, lens::Ready::Readable, lens::Readiness() };
    lens::Stream* stream = nullptr;
    {
        userland::Hold home(g_home->lock);
        if (!lens::acquire(g_home->domain, &wait, 1, &stream).ok()) return false;
    }
    const bool any = stream->ready().intersects(lens::Ready::Readable);
    lens::unpin(&stream, 1);
    return any;
}

bool asked() { return asked_at(g_hear_crown) || asked_at(g_hear); }

bool hand_over(userland::Keeper& k) {
    using lens::Right;
    memobj::Object* sheet = glass::hang();
    if (!sheet) return false;
    lens::Lens handles[5];
    {
        userland::Hold table(k.handles->lock);
        handles[0] = lend(g_hear, *k.handles, Right::Read | Right::Delegate);
        handles[1] = put(*k.handles, glass::pane(), Right::Read | Right::Write | Right::Delegate);
        handles[2] = put(*k.handles, sheet, Right::Read | Right::Write | Right::Delegate);
        handles[3] = put(*k.handles, glass::senses(), Right::Read | Right::Delegate);
        handles[4] = lend(g_hear_crown, *k.handles, Right::Read | Right::Delegate);
    }
    for (const lens::Lens& h : handles)
        if (h.is_null()) return false;
    return input::take_senses(false) && lens::channel::send(*k.handles, k.line, lens::ConstBytes(reinterpret_cast<const u8*>("glass"), 5), handles, 5).ok();
}

void follow_screen(userland::Keeper& k) {
    using lens::Right;
    memobj::Object* sheet = glass::follow();
    if (!sheet) return;
    userland::Hold hold(k.lock);
    lens::Lens handle;
    {
        userland::Hold table(k.handles->lock);
        handle = put(*k.handles, sheet, Right::Read | Right::Write | Right::Delegate);
    }
    const bool told = !handle.is_null() && lens::channel::send(*k.handles, k.line, lens::ConstBytes(reinterpret_cast<const u8*>("glass"), 5), &handle, 1).ok();
    if (!told && k.process) (void)userland::kill(k.process);
}

bool hear_place(const char* text, u32 bytes) {
    if (bytes < 3 || text[0] != 'a' || text[1] != 't' || text[2] != ' ') return false;
    char place[2][8] = {};
    u32 word = 0, n = 0;
    for (u32 i = 3; i < bytes; ++i) {
        if (text[i] == ' ' && word == 0 && n) {
            word = 1;
            n = 0;
        } else if (text[i] >= '0' && text[i] <= '9' && n + 1 < sizeof(place[0])) {
            place[word][n++] = text[i];
        } else {
            return false;
        }
    }
    if (word == 0 || n == 0) return false;
    memcpy(g_place, place, sizeof(place));
    return true;
}

userland::Keeper g_keeper{
    "cornea",
    "corneawatch",
    [] { return !away() && asked(); },
    [](userland::Keeper&, userland::Startup* s) {
        s->argv = g_argv;
        s->argc = g_place[1][0] ? 3 : 1;
        return true;
    },
    [](userland::Keeper& k) {
        if (!hand_over(k)) return false;
        cornea::rest(true);
        return true;
    },
    &hear_place,
    [] {
        input::leave_senses();
        glass::take_down();
        cornea::rest(false);
    },
    [](userland::Keeper& k) {
        if (away()) (void)k.afresh();
        else follow_screen(k);
    },
    FIRST_REST_MS,
};

}

bool spawn() {
    if (!possible()) {
        serial::writeln("[cornea] not started: there is no screen it can draw on");
        return true;
    }
    lens::Table* home = static_cast<lens::Table*>(kheap::alloc_zeroed(sizeof(lens::Table)));
    if (!home) return false;
    new (home) lens::Table();
    if (!lens::channel::create(*home, &g_ask, &g_hear).ok() || !lens::channel::create(*home, &g_crown, &g_hear_crown).ok()) {
        lens::close_all(home->domain);
        kheap::free(home);
        return false;
    }
    g_home = home;
    input::set_rescue([] {
        if (!running() && !away()) return false;
        __atomic_xor_fetch(&g_away, 1, __ATOMIC_ACQ_REL);
        return true;
    });
    return g_keeper.spawn();
}

bool possible() { return glass::present() && cornea::metrics().backbuffer; }

bool away() { return __atomic_load_n(&g_away, __ATOMIC_ACQUIRE) != 0; }
void go_away() { __atomic_store_n(&g_away, 1, __ATOMIC_RELEASE); }
void come_back() { __atomic_store_n(&g_away, 0, __ATOMIC_RELEASE); }
bool running() { return g_keeper.alive(); }
u64 news() { return g_keeper.news(); }

lens::Lens give(lens::Table& to) {
    if (!g_home) return lens::Lens();
    if (!halo::here()) come_back();
    return lend(g_ask, to, MAY_OPEN);
}

lens::Lens give_crown(lens::Table& to) { return g_home ? lend(g_crown, to, MAY_OPEN) : lens::Lens(); }

}
