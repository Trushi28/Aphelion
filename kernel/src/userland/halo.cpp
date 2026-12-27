#include "keeper.hpp"
#include <cosmos/chorus.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/comet.hpp>
#include <cosmos/cornea.hpp>
#include <cosmos/desk_host.hpp>
#include <cosmos/halo.hpp>
#include <cosmos/helm_rows.hpp>
#include <cosmos/moons.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/panes.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/xhci.hpp>

namespace halo {

namespace {

constexpr u32 FIRST_REST_MS = 200;
constexpr u32 ANSWER_BYTES = 64u << 10;
constexpr u32 ANSWER_COLS = 100;
constexpr u32 LEAST_COLS = 24;
constexpr u64 WORD_MS = 1500;
constexpr u64 BARS_MS = 80;
constexpr u32 VOICE_NAME = 48;
constexpr const char* TABLES[] = {"orbit", "suns", "memory"};
constexpr const char* PAGES[] = {"about", "orbit", "suns", "memory", "storage", "usb", "log", "comet"};

u32 g_told = ~0u;
u64 g_moons = 0;
u64 g_song = 0;
u64 g_song_at = 0;
bool g_here = false;
bool g_leaving = false;

bool says(const char* text, u32 bytes, const char* word) {
    u32 n = 0;
    while (word[n]) ++n;
    return n == bytes && mem::compare(text, word, n) == 0;
}

void leave(void* restart) {
    if (helm::Shell* sh = helm::open_shell()) (void)helm::run_line(*sh, restart ? "restart" : "sunset");
    __atomic_store_n(&g_leaving, false, __ATOMIC_RELEASE);
}

void power(bool restart) {
    static char yes;
    if (__atomic_exchange_n(&g_leaving, true, __ATOMIC_ACQ_REL)) return;
    if (!orbital::spawn("nightfall", &leave, restart ? &yes : nullptr)) __atomic_store_n(&g_leaving, false, __ATOMIC_RELEASE);
}

struct Answer {
    char* text;
    u32 n;

    void add(const char* s, u32 bytes) {
        if (bytes > ANSWER_BYTES - n) bytes = ANSWER_BYTES - n;
        mem::copy(text + n, s, bytes);
        n += bytes;
    }
    void add(const char* s) { add(s, static_cast<u32>(cstr::length(s))); }
};

u32 columns_of(const char* what, u32& bytes) {
    u32 at = bytes, cols = 0, ten = 1;
    while (at && what[at - 1] >= '0' && what[at - 1] <= '9' && bytes - at < 4) {
        cols += static_cast<u32>(what[--at] - '0') * ten;
        ten *= 10;
    }
    if (at == bytes || !at || what[at - 1] != ' ') return ANSWER_COLS;
    bytes = at - 1;
    return cols < LEAST_COLS ? LEAST_COLS : cols > ANSWER_COLS ? ANSWER_COLS : cols;
}

bool page_text(const char* line, u32 cols, Answer& to) {
    static helm::Shell* sh = nullptr;
    if (!sh) sh = helm::quiet_shell(ANSWER_COLS);
    if (!sh) return false;
    sh->cols = cols;
    sh->terminal = helm::Sink{[](void* ctx, const char* s, u32 n) { static_cast<Answer*>(ctx)->add(s, n); }, &to};
    (void)helm::run_line(*sh, line);
    sh->terminal = helm::Sink{nullptr, nullptr};
    return true;
}

bool page_rows(const char* page, Answer& to) {
    namespace rows = helm::rows;
    static helm::Shell* sh = nullptr;
    if (!sh) sh = helm::quiet_shell(ANSWER_COLS);
    const helm::Command* command = sh ? helm::find_command(page) : nullptr;
    rows::Table* t = command ? static_cast<rows::Table*>(kheap::alloc_zeroed(sizeof(rows::Table))) : nullptr;
    if (!t) return false;
    {
        helm::Writer out(helm::Sink{nullptr, nullptr}, false, false);
        helm::Io io{ out, out, nullptr, 0, false, nullptr, t, nullptr, 0 };
        char name[16] = {};
        mem::copy(name, page, cstr::length(page) < sizeof(name) ? cstr::length(page) : sizeof(name) - 1);
        char* argv[] = { name, nullptr };
        (void)command->fn(*sh, io, 1, argv);
    }
    {
        helm::Writer w(helm::Sink{[](void* ctx, const char* s, u32 n) { static_cast<Answer*>(ctx)->add(s, n); }, &to}, false, false);
        for (u32 c = 0; c < t->cols; ++c) {
            if (c) w.put('\t');
            w.num(static_cast<u64>(t->col[c].kind));
            w.str(t->col[c].name);
        }
        for (u32 r = 0; r < t->rows; ++r) {
            w.put('\n');
            for (u32 c = 0; c < t->cols; ++c) {
                if (c) w.put('\t');
                if (rows::is_null(*t, r, c)) continue;
                if (t->col[c].kind != rows::Kind::Text) { w.num(rows::num_at(*t, r, c)); continue; }
                u32 n = 0;
                const char* text = rows::text_at(*t, r, c, &n);
                for (u32 i = 0; i < n; ++i) w.put(static_cast<u8>(text[i]) < 0x20 ? ' ' : text[i]);
            }
        }
        w.str("\n#");
        w.str(t->note);
    }
    rows::release(*t);
    kheap::free(t);
    return true;
}

bool moon_rows(Answer& to) {
    moons::Row* row = static_cast<moons::Row*>(kheap::alloc(sizeof(moons::Row) * moons::MOST));
    if (!row) return false;
    const u32 count = moons::list(row, moons::MOST);
    for (u32 i = 0; i < count; ++i) {
        const char phase[] = {'\t', static_cast<char>('0' + static_cast<u32>(row[i].phase)), '\t'};
        to.add(row[i].name);
        to.add(phase, sizeof(phase));
        to.add(row[i].why);
        to.add("\n");
    }
    kheap::free(row);
    return true;
}

bool acted(const char* what, u32 bytes, const Stage& stage, Answer& to) {
    if (says(what, bytes, "halo")) {
        if (g_here) panes::come_back();
        return g_here;
    }
    if (says(what, bytes, "alternates")) {
        if (!stage.show(stage.ctx, "")) return false;
        char number[12];
        u32 at = sizeof(number);
        u32 left = cornea::terminal().alternates();
        do { number[--at] = static_cast<char>('0' + left % 10); left /= 10; } while (left);
        to.add(number + at, static_cast<u32>(sizeof(number)) - at);
        return true;
    }
    if (says(what, bytes, "sky")) return stage.show(stage.ctx, "sky");
    return says(what, bytes, "helm") && stage.show(stage.ctx, "helm");
}

lens::Lens written_out(lens::Table& table, const Answer& a) {
    lens::Lens reader, writer;
    if (!lens::make_pipe(table.domain, a.n ? a.n : 1, &reader, &writer).ok()) return lens::Lens();
    const lens::Result<usize> put = lens::write(table.domain, writer, 0, lens::ConstBytes(reinterpret_cast<const u8*>(a.text), a.n));
    const bool whole = !a.n || (put.ok() && put.value() == a.n);
    (void)lens::close(table.domain, writer);
    if (whole) return reader;
    (void)lens::close(table.domain, reader);
    return lens::Lens();
}

void answer(lens::Table& table, lens::Lens line, const char* what, u32 bytes, const Stage* stage) {
    char word[lens::channel::MAX_BYTES];
    if (bytes >= sizeof(word)) bytes = sizeof(word) - 1;
    word[0] = '.';
    mem::copy(word + 1, what, bytes);
    Answer a{ static_cast<char*>(kheap::alloc(ANSWER_BYTES)), 0 };
    lens::Lens reader;
    if (a.text) {
        u32 n = bytes;
        const u32 cols = columns_of(what, n);
        bool good = (says(what, n, "moons") && moon_rows(a)) || (stage && acted(what, n, *stage, a));
        for (const char* page : TABLES) {
            const u32 name = static_cast<u32>(cstr::length(page));
            good = good || (bytes == name + 5 && mem::compare(what, page, name) == 0 && says(what + name, 5, " rows") && page_rows(page, a));
        }
        for (const char* page : PAGES) good = good || (says(what, n, page) && page_text(page, cols, a));
        if (good) reader = written_out(table, a);
        kheap::free(a.text);
    }
    const bool sent = lens::channel::send(table, line, lens::ConstBytes(reinterpret_cast<const u8*>(word), bytes + 1), &reader, reader.is_null() ? 0 : 1).ok();
    if (!sent && !reader.is_null()) (void)lens::close(table.domain, reader);
}

bool tell_moon(const char* text, u32 bytes, const char* word) {
    const u32 n = static_cast<u32>(cstr::length(word));
    if (bytes < n + 2 || bytes - n - 1 >= moons::NAME_BYTES || text[n] != ' ' || mem::compare(text, word, n) != 0) return false;
    char name[moons::NAME_BYTES] = {};
    mem::copy(name, text + n + 1, bytes - n - 1);
    for (const char* p = name; p < name + bytes - n - 1; ++p) if (static_cast<u8>(*p) < 0x20) return false;
    return moons::tell(word, name);
}

bool tell_voice(const char* text, u32 bytes) {
    if (says(text, bytes, "hold") || says(text, bytes, "go")) {
        (void)chorus::tell(text, bytes);
        return true;
    }
    constexpr const char* WORDS[] = {"hold ", "go ", "end "};
    for (const char* word : WORDS) {
        const u32 n = static_cast<u32>(cstr::length(word));
        if (bytes <= n || bytes > n + VOICE_NAME || mem::compare(text, word, n) != 0) continue;
        for (u32 i = n; i < bytes; ++i) if (static_cast<u8>(text[i]) < 0x20) return true;
        (void)chorus::tell(text, bytes);
        return true;
    }
    return false;
}

bool hear(lens::Table& table, lens::Lens line, const char* text, u32 bytes, const Stage* stage = nullptr) {
    if (bytes && text[0] == '?') answer(table, line, text + 1, bytes - 1, stage);
    else if (tell_moon(text, bytes, "wake") || tell_moon(text, bytes, "rest") || tell_voice(text, bytes)) {}
    else if (says(text, bytes, "recall")) (void)comet::recall();
    else if (says(text, bytes, "desk")) panes::go_away();
    else if (says(text, bytes, "off")) power(false);
    else if (says(text, bytes, "restart")) power(true);
    else if (says(text, bytes, "hush")) (void)chorus::hush();
    else if (bytes == 2 && text[0] == '=' && static_cast<u8>(text[1]) <= chorus::LOUDEST) (void)chorus::set(static_cast<u8>(text[1]));
    else return false;
    return true;
}

struct Word {
    char text[lens::channel::MAX_BYTES];
    u32 n = 0;

    Word(bool bad, const char* s) {
        text[n++] = bad ? '!' : 'n';
        for (; *s && n < sizeof(text); ++s) text[n++] = *s;
    }
};

u32 sound_now(char (&word)[4]) {
    chorus::State sound;
    chorus::look(&sound);
    const bool there = chorus::running();
    word[0] = 'v';
    word[1] = static_cast<char>(there);
    word[2] = static_cast<char>(sound.loudness);
    word[3] = static_cast<char>(sound.voices);
    return sound.loudness | sound.voices << 8 | static_cast<u32>(there) << 16;
}

template <typename Tell>
void tell_song(u64& song, u64& at, Tell tell) {
    const u64 news = chorus::news(), now = clock::uptime_ms();
    if (news == song || now - at < BARS_MS) return;
    char text[lens::channel::MAX_BYTES];
    const u32 n = chorus::words(text, sizeof(text));
    if (n && !tell(text, n)) return;
    song = news;
    at = now;
}

void turn(userland::Keeper& k) {
    char word[4];
    const u32 now = sound_now(word);
    if (now != g_told && k.tell(word, sizeof(word))) g_told = now;
    const u64 moons = moons::news();
    if (moons != g_moons && k.tell("m", 1)) g_moons = moons;
    tell_song(g_song, g_song_at, [&](const char* s, u32 n) { return k.tell(s, n); });
    xhci::Word plug;
    if (!in_sight() || !xhci::take_word(&plug)) return;
    const Word told(plug.bad, plug.text);
    (void)k.tell(told.text, told.n);
}

extern userland::Keeper g_keeper;
userland::Keeper g_keeper{
    "halo",
    "haloherald",
    [] { return !panes::away(); },
    [](userland::Keeper& k, userland::Startup* s) {
        using lens::Right;
        g_told = ~0u;
        g_moons = 0;
        g_song = ~0ull;
        lens::Lens root;
        if (desk::root(&root)) {
            lens::Result<lens::Lens> disk = lens::delegate(lens::boot_domain(), root, k.handles->domain, lens::RIGHTS_READ_WRITE | Right::Execute | Right::Delegate | Right::Freeze);
            if (disk.ok()) s->work = disk.value();
        }
        userland::Hold table(k.handles->lock);
        s->sound = chorus::give(*k.handles);
        s->comet = comet::give(*k.handles);
        s->panes = panes::give(*k.handles);
        return !s->panes.is_null();
    },
    [](userland::Keeper& k) {
        lens::Lens crown;
        {
            userland::Hold table(k.handles->lock);
            crown = panes::give_crown(*k.handles);
        }
        return !crown.is_null() && lens::channel::send(*k.handles, k.line, lens::ConstBytes(reinterpret_cast<const u8*>("crown"), 5), &crown, 1).ok();
    },
    [](const char* text, u32 bytes) { return hear(*g_keeper.handles, g_keeper.line, text, bytes); },
    [] {},
    &turn,
    FIRST_REST_MS,
};

}

bool spawn() {
    if (!panes::possible()) {
        serial::writeln("[halo] not started: there is no screen it can draw on");
        return true;
    }
    g_here = true;
    return g_keeper.spawn();
}

bool here() { return g_here; }

void attend(lens::Table& table, lens::Lens line, Ear& ear, const Stage& stage) {
    auto tell = [&](const char* s, u32 n) { return lens::channel::send(table, line, lens::ConstBytes(reinterpret_cast<const u8*>(s), n), nullptr, 0).ok(); };
    char sound[4];
    const u32 now = sound_now(sound);
    if (now != ear.sound && tell(sound, sizeof(sound))) ear.sound = now;
    const u64 moons = moons::news();
    if (moons != ear.moons && tell("m", 1)) ear.moons = moons;
    tell_song(ear.song, ear.song_at, tell);
    const u64 between = serial::lines_between();
    if (between != ear.between && tell("p", 1)) ear.between = between;
    const bool away = g_here && panes::away();
    if (away && !ear.away) {
        const Word hint(false, "this is the Desk; `halo` or Ctrl+Alt+Esc goes back to the windows");
        (void)tell(hint.text, hint.n);
    }
    ear.away = away;
    const u64 at = clock::uptime_ms();
    xhci::Word plug;
    if (!in_sight() && (!ear.said || at - ear.said >= WORD_MS) && xhci::take_word(&plug)) {
        const Word told(plug.bad, plug.text);
        (void)tell(told.text, told.n);
        ear.said = at;
    }
    for (;;) {
        u8 bytes[lens::channel::MAX_BYTES];
        lens::Result<lens::channel::Received> got = lens::channel::receive(table, line, lens::Bytes(bytes, sizeof(bytes)), nullptr, 0, false, nullptr, nullptr);
        if (!got.ok()) return;
        const char* text = reinterpret_cast<const char*>(bytes);
        if (says(text, got.value().bytes, "stopped")) ear.stop = 0;
        else if (!says(text, got.value().bytes, "desk")) (void)hear(table, line, text, got.value().bytes, &stage);
    }
}

bool ask_to_stop(lens::Table& table, lens::Lens line, Ear& ear) {
    if (ear.stop) return false;
    ear.stop = clock::uptime_ms() | 1;
    return lens::channel::send(table, line, lens::ConstBytes(reinterpret_cast<const u8*>("stop"), 4), nullptr, 0).ok();
}

bool running() { return g_keeper.alive(); }
bool in_sight() { return running() && !panes::away(); }

}
