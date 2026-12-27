#include "keeper.hpp"
#include <cosmos/chorus.hpp>
#include <cosmos/hda.hpp>
#include <cosmos/input.hpp>
#include <cosmos/serial.hpp>

namespace chorus {

namespace {

constexpr lens::Rights MAY_SING = lens::Right::Write | lens::Right::Delegate;

State g_state;
char g_words[lens::channel::MAX_BYTES];
u32 g_words_bytes = 0;
u8 g_loudness = FIRST_LOUDNESS;
u8 g_before_mute = FIRST_LOUDNESS;
char g_step[4];
const char* g_argv[] = { "chorus", g_step };
lens::Table* g_home = nullptr;
lens::Lens g_sing;
lens::Lens g_hear;

lens::Lens put(lens::Table& to, lens::Stream* stream, lens::Rights rights) {
    lens::Result<lens::Lens> r = lens::alloc_slot(to.domain, nullptr, nebula::Node{ 0, 0 }, nebula::Node{ 0, 0 }, rights, false, 0, stream->name(), stream);
    return r.ok() ? r.value() : lens::Lens();
}

lens::Lens lend(lens::Lens from, lens::Table& to, lens::Rights rights) {
    userland::Hold home(g_home->lock);
    lens::Result<lens::Lens> r = lens::delegate(g_home->domain, from, to.domain, rights);
    return r.ok() ? r.value() : lens::Lens();
}

bool greet(userland::Keeper& k) {
    using lens::Right;
    char which[2];
    lens::Lens handles[5];
    u32 letters = 0, count = 0;
    {
        userland::Hold table(k.handles->lock);
        handles[count++] = lend(g_hear, *k.handles, Right::Read | Right::Delegate);
        for (u32 i = 0; i < 2; ++i) {
            const hda::Side side = i == 0 ? hda::Side::Play : hda::Side::Record;
            if (!hda::present(side)) continue;
            which[letters++] = side == hda::Side::Play ? 'P' : 'R';
            handles[count++] = put(*k.handles, hda::deck(side), Right::Read | Right::Write | Right::Delegate);
            handles[count++] = put(*k.handles, hda::ring(side), Right::Read | Right::Write | Right::Delegate);
        }
    }
    for (u32 i = 0; i < count; ++i)
        if (handles[i].is_null()) return false;
    return lens::channel::send(*k.handles, k.line, lens::ConstBytes(reinterpret_cast<const u8*>(which), letters), handles, count).ok();
}

void press(u16 key) {
    u8 now = 0;
    if (key != usbkeys::MEDIA_MUTE) {
        (void)turn(key == usbkeys::MEDIA_LOUDER, &now);
        return;
    }
    State s;
    look(&s);
    if (s.loudness) g_before_mute = s.loudness;
    (void)set(s.loudness ? 0 : g_before_mute);
}

userland::Keeper g_keeper{
    "chorus",
    "chorusmaster",
    [] { return true; },
    [](userland::Keeper&, userland::Startup* s) {
        u32 n = 0;
        if (g_loudness >= 10) g_step[n++] = static_cast<char>('0' + g_loudness / 10);
        g_step[n++] = static_cast<char>('0' + g_loudness % 10);
        g_step[n] = 0;
        s->argv = g_argv;
        s->argc = 2;
        return true;
    },
    &greet,
    [](const char* text, u32 bytes) {
        if (bytes > sizeof(g_words) || !g_state.hear(text, bytes)) return false;
        mem::copy(g_words, text, bytes);
        g_words_bytes = bytes;
        return true;
    },
    [] { g_state.voices = g_state.bars = g_words_bytes = 0; },
    [](userland::Keeper&) {
        while (const u16 key = input::take_media()) press(key);
    },
    1000,
    true,
};

}

bool spawn() {
    if (!hda::present(hda::Side::Play) && !hda::present(hda::Side::Record)) {
        serial::printf("[chorus] not started: %s\n", hda::status());
        return true;
    }
    lens::Table* home = static_cast<lens::Table*>(kheap::alloc_zeroed(sizeof(lens::Table)));
    if (!home) return false;
    new (home) lens::Table();
    if (!lens::channel::create(*home, &g_sing, &g_hear).ok()) {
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
    out->loudness = g_loudness;
}

u32 words(char* out, u32 cap) {
    userland::Hold hold(g_keeper.lock);
    if (g_words_bytes > cap) return 0;
    mem::copy(out, g_words, g_words_bytes);
    return g_words_bytes;
}

bool hush() { return g_keeper.tell("hush", 4); }
bool tell(const char* text, u32 bytes) { return g_keeper.tell(text, bytes); }

bool set(u8 loudness) {
    const char word[2] = { '=', static_cast<char>(loudness) };
    if (loudness > LOUDEST || !g_keeper.tell(word, sizeof(word))) return false;
    userland::Hold hold(g_keeper.lock);
    g_loudness = loudness;
    return true;
}

bool turn(bool up, u8* loudness) {
    u8 next = 0;
    {
        userland::Hold hold(g_keeper.lock);
        next = static_cast<u8>(up ? (g_loudness < LOUDEST ? g_loudness + 1 : LOUDEST) : (g_loudness ? g_loudness - 1 : 0));
    }
    if (!set(next)) return false;
    *loudness = next;
    return true;
}

lens::Lens give(lens::Table& to) { return g_home ? lend(g_sing, to, MAY_SING) : lens::Lens(); }

}
