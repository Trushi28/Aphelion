#include <cosmos/desk.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/comet.hpp>
#include <cosmos/cornea.hpp>
#include <cosmos/input.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/songs.hpp>
#include <cosmos/xhci.hpp>

namespace desk {

namespace {

struct Room {
    Desk desk;
    helm::Shell* shell;
    bool guest;
};

Room* g_room;
constexpr u64 LOOK_MS = 400;
constexpr u64 SOUND_LOOK_MS = 100;
constexpr u64 WORD_MS = 1500;

u64 all_news() { return moons::news() + errands::news() + chorus::news() + comet::news(); }

bool sounding() {
    songs::Sound s;
    songs::look(&s);
    return s.now.voices != 0;
}

void screen_write(void*, const char* text, u32 n) {
    cornea::write(text, n);
    serial::console_write(text, n);
}

Finish run(void* ctx, const char* folder, const char* program, u32 argc, char** argv, bool alone) {
    Room& r = *static_cast<Room*>(ctx);
    const helm::Visit v = helm::visit(*r.shell, folder, program, argc, argv, alone);
    Finish f{ v.status, v.drew, {} };
    copy_text(f.note, sizeof(f.note), v.note);
    return f;
}

bool report(void* ctx, const char* line, helm::Sink to) {
    helm::Shell& sh = *static_cast<Room*>(ctx)->shell;
    if (!to.fn) return helm::run_line(sh, line) == 0;
    const helm::Sink screen = sh.terminal;
    const u32 cols = sh.cols;
    sh.terminal = to;
    sh.color = false;
    sh.cols = static_cast<Room*>(ctx)->desk.cols - 4;
    const int status = helm::run_line(sh, line);
    sh.terminal = screen;
    sh.color = true;
    sh.cols = cols;
    return status == 0;
}

void clear() { screen_write(nullptr, "\x1b[0m\x1b[2J\x1b[H\x1b[?25h", 17); }

void to_helm(void* ctx) {
    Room& r = *static_cast<Room*>(ctx);
    if (r.guest) { r.desk.leave = true; return; }
    clear();
    helm::talk(*r.shell);
    r.shell->quit = false;
}

void power(void* ctx, bool restart) {
    clear();
    (void)helm::run_line(*static_cast<Room*>(ctx)->shell, restart ? "restart" : "sunset");
}

Hooks hooks_of(Room& r) {
    Hooks h{};
    h.ctx = &r;
    h.write = &screen_write;
    h.run = &run;
    h.report = &report;
    h.helm = &to_helm;
    h.power = &power;
    h.now = [](void*) { return clock::now_ms(); };
    h.moment = [](void*, u64* id) { return nebula::disk_snapshot(id); };
    h.forget_moment = [](void*, u64 id) { return nebula::disk_snapshot_delete(id); };
    h.moon = [](void*, const char* name, moons::Row* out) { return moons::look(name, out); };
    h.tell_moon = [](void*, const char* word, const char* name) { return moons::tell(word, name); };
    h.sound = [](void*, songs::Sound* out) { songs::look(out); };
    h.hush = [](void*) { return chorus::hush(); };
    h.turn = [](void*, bool up, u8* loudness) { return chorus::turn(up, loudness); };
    h.play = [](void*, const char* folder, const char* name, bool record) { return record ? songs::record(folder, name) : songs::play(folder, name); };
    h.errand = [](void*, errands::Kind kind, const char* folder, u32 count, const char* const* words) { return errands::begin(kind, folder, count, words); };
    h.recall = [](void*) { return comet::recall(); };
    h.comet = [](void*, Sent* out) {
        *out = Sent{};
        out->there = comet::running();
        (void)errands::going(errands::Kind::Bring, out->bringing, sizeof(out->bringing));
        (void)errands::going(errands::Kind::Offer, out->offering, sizeof(out->offering));
    };
    return h;
}

bool stay(Room& r) {
    cornea::Metrics m = cornea::metrics();
    if (!open(r.desk, hooks_of(r), m.cols, m.rows)) {
        serial::writeln("[desk] could not open");
        return false;
    }
    cornea::scroll_view(-0x7FFFFFFF);
    paint(r.desk);
    u64 news = all_news();
    u64 between = serial::lines_between();
    u64 said = 0;
    while (!r.desk.leave) {
        input::Key k;
        if (!helm::take_kept_key(k) && !input::read_for(k, sounding() ? SOUND_LOOK_MS : LOOK_MS)) {
            if (serial::lines_between() != between && !r.desk.waiting) {
                between = serial::lines_between();
                repaint(r.desk);
            }
            if (r.desk.waiting) continue;
            const u64 fresh = all_news();
            bool changed = fresh != news;
            errands::Word word;
            xhci::Word plug;
            const u64 now = clock::now_ms();
            const bool read = !said || now - said >= WORD_MS;
            if (read && errands::take_word(&word)) {
                sound_word(r.desk, word);
                said = now;
                changed = true;
            } else if (read && xhci::take_word(&plug)) {
                errands::Word told{};
                told.bad = plug.bad;
                copy_text(told.text, sizeof(told.text), plug.text);
                sound_word(r.desk, told);
                said = now;
                changed = true;
            }
            if (!changed) continue;
            news = fresh;
            paint(r.desk);
            continue;
        }
        news = all_news();
        press(r.desk, k);
        const cornea::Metrics now = cornea::metrics();
        if (!r.desk.waiting && (now.cols != m.cols || now.rows != m.rows)) {
            m = now;
            resize(r.desk, m.cols, m.rows);
        }
        if (!r.desk.waiting && !input::pending()) paint(r.desk);
    }
    close(r.desk);
    clear();
    return true;
}

int cmd_desk(helm::Shell& sh, helm::Io& io, u32, char**) {
    if (g_room && !g_room->guest) {
        sh.quit = true;
        return 0;
    }
    if (g_room) return 0;
    if (!io.out.terminal()) { helm::print_error(io, "the desk needs the whole screen, so it cannot be piped"); return 1; }
    io.out.flush();
    Room* r = static_cast<Room*>(kheap::alloc_zeroed(sizeof(Room)));
    if (!r) { helm::print_error(io, "out of memory"); return 1; }
    r->shell = &sh;
    r->guest = true;
    g_room = r;
    const bool opened = stay(*r);
    g_room = nullptr;
    kheap::free(r);
    if (!opened) helm::print_error(io, "the desk could not open; see the kernel log");
    return opened ? 0 : 1;
}

constexpr helm::Command COMMANDS[] = {
    {"desk", "desk", "the desk: name what you want and it appears; `helm` there comes back here", &cmd_desk},
};

constexpr helm::Table TABLE{"desk", COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0])};

void loop(void*) {
    Room* r = static_cast<Room*>(kheap::alloc_zeroed(sizeof(Room)));
    helm::Shell* sh = r ? helm::open_shell() : nullptr;
    if (!sh) {
        serial::writeln("[desk] out of memory");
        return;
    }
    r->shell = sh;
    g_room = r;
    if (stay(*r)) return;
    g_room = nullptr;
    helm::talk(*sh);
}

}

void register_command() { helm::register_table(&TABLE); }

bool spawn() { return orbital::spawn("desk", &loop, nullptr) != nullptr; }

}
