#include "host.hpp"
#include "../desk/far.hpp"
#include <cosmos/apx.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/helm_rows.hpp>
#include <cosmos/kheap.hpp>

namespace helm {

namespace {

using nebula::path::Path;

constexpr u32 PLACE = nebula::path::TEXT_MAX;

int usage(Io& io, const char* text) {
    print_error(io, text);
    return 2;
}

bool same(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

void into_writer(void* ctx, const char* text, u32 n) { static_cast<Writer*>(ctx)->bytes(text, n); }

int no_answer(Io& io) {
    print_error(io, "the kernel does not answer this shell; start it from Halo");
    return 1;
}

int show_page(Io& io, const char* name) {
    char page[32];
    u32 cols = 0, rows = 0, n = 0;
    helm_host_size(&cols, &rows);
    for (; name[n] && n < 16; ++n) page[n] = name[n];
    page[n++] = ' ';
    cols = cols > 100 ? 100 : cols;
    if (cols >= 100) page[n++] = static_cast<char>('0' + cols / 100);
    page[n++] = static_cast<char>('0' + cols / 10 % 10);
    page[n++] = static_cast<char>('0' + cols % 10);
    page[n] = 0;
    return helm_host_ask(page, &into_writer, &io.out) ? 0 : no_answer(io);
}

struct Gather {
    char* text;
    u32 n, room;
    bool failed;
};

void into_memory(void* ctx, const char* text, u32 n) {
    Gather& g = *static_cast<Gather*>(ctx);
    if (g.n + n + 1 > g.room) {
        const u32 room = (g.n + n + 1) * 2;
        char* more = static_cast<char*>(kheap::alloc(room));
        if (!more) { g.failed = true; return; }
        if (g.text) { mem::copy(more, g.text, g.n); kheap::free(g.text); }
        g.text = more;
        g.room = room;
    }
    mem::copy(g.text + g.n, text, n);
    g.n += n;
    g.text[g.n] = 0;
}

int show_table(Io& io, const char* page) {
    Gather g{};
    rows::Table& t = *io.out_rows;
    rows::begin(t);
    if (!helm_host_ask(page, &into_memory, &g) || g.failed || !g.text) {
        if (g.text) kheap::free(g.text);
        return no_answer(io);
    }
    bool head = true;
    for (char* at = g.text; *at;) {
        char* end = at;
        while (*end && *end != '\n') ++end;
        const bool last = !*end;
        *end = 0;
        if (*at == '#') {
            rows::set_note(t, at + 1);
        } else {
            const u32 row = head ? 0 : rows::add_row(t);
            if (row == ~0u) break;
            for (u32 col = 0;; ++col) {
                char* stop = at;
                while (*stop && *stop != '\t') ++stop;
                const bool more = *stop;
                *stop = 0;
                u64 v = 0;
                if (head) {
                    if (*at) (void)rows::add_column(t, at + 1, static_cast<rows::Kind>(static_cast<u8>(*at - '0') % 5));
                } else if (col < t.cols) {
                    if (t.col[col].kind == rows::Kind::Text) rows::set_text(t, row, col, at);
                    else if (parse_u64(at, &v)) rows::set_num(t, row, col, v);
                    else rows::set_null(t, row, col);
                }
                at = stop + 1;
                if (!more) break;
            }
            head = false;
        }
        if (last) break;
        at = end + 1;
    }
    kheap::free(g.text);
    return 0;
}

int cmd_about(Shell&, Io& io, u32, char**) { return show_page(io, "about"); }
int cmd_log(Shell&, Io& io, u32, char**) { return show_page(io, "log"); }
int cmd_usb(Shell&, Io& io, u32, char**) { return show_page(io, "usb"); }
int cmd_storage(Shell&, Io& io, u32, char**) { return show_page(io, "storage"); }
int cmd_orbit(Shell&, Io& io, u32, char**) { return show_table(io, "orbit rows"); }
int cmd_suns(Shell&, Io& io, u32, char**) { return show_table(io, "suns rows"); }
int cmd_memory(Shell&, Io& io, u32, char**) { return show_table(io, "memory rows"); }

int cmd_moons(Shell&, Io& io, u32, char**) {
    static constexpr const char* PHASES[] = {"new", "waxing", "full", "eclipsed", "fallen"};
    Gather g{};
    rows::Table& t = *io.out_rows;
    rows::begin(t);
    rows::add_column(t, "moon", rows::Kind::Text);
    rows::add_column(t, "phase", rows::Kind::Text);
    rows::add_column(t, "why", rows::Kind::Text);
    if (!helm_host_ask("moons", &into_memory, &g) || g.failed) {
        if (g.text) kheap::free(g.text);
        return no_answer(io);
    }
    for (char* at = g.text; at && *at;) {
        char* part[3] = {at, nullptr, nullptr};
        u32 n = 1;
        for (; *at && *at != '\n'; ++at) if (*at == '\t' && n < 3) { *at = 0; part[n++] = at + 1; }
        const bool more = *at;
        *at = 0;
        const u32 row = n == 3 ? rows::add_row(t) : ~0u;
        if (row != ~0u) {
            const u32 phase = static_cast<u32>(part[1][0] - '0');
            rows::set_text(t, row, 0, part[0]);
            rows::set_text(t, row, 1, phase < sizeof(PHASES) / sizeof(PHASES[0]) ? PHASES[phase] : "?");
            rows::set_text(t, row, 2, part[2]);
        }
        if (more) ++at;
    }
    if (g.text) kheap::free(g.text);
    return 0;
}

int tell(Io& io, const char* word) { return helm_host_tell(word) ? 0 : no_answer(io); }

int cmd_comet(Shell&, Io& io, u32 argc, char** argv) {
    if (argc == 1) return show_page(io, "comet");
    if (argc != 2 || !same(argv[1], "recall")) return usage(io, "usage: comet [recall]");
    const int status = tell(io, "recall");
    if (!status) io.out.str("  every conversation with another computer has ended\n");
    return status;
}

int cmd_restart(Shell&, Io& io, u32, char**) {
    io.out.str("  restarting...\n");
    io.out.flush();
    return tell(io, "restart");
}

int cmd_sunset(Shell&, Io& io, u32, char**) {
    io.out.str("  powering off...\n");
    io.out.flush();
    return tell(io, "off");
}

int cmd_hush(Shell&, Io& io, u32, char**) { return tell(io, "hush"); }

int cmd_leave(Shell& sh, Io&, u32, char**) {
    sh.quit = true;
    return 0;
}

struct Text {
    char s[PLACE + 16];
    u32 n = 0;
    void add(const char* p) {
        while (*p && n + 1 < sizeof(s)) s[n++] = *p++;
        s[n] = 0;
    }
};

bool place_of(const Path& p, Text& out) {
    if (!same(p.realm, "disk") && !same(p.realm, "apps")) return false;
    out.add(p.realm);
    out.add(":");
    for (u32 i = 0; i < p.count; ++i) {
        if (i) out.add("/");
        out.add(p.comps[i]);
    }
    return true;
}

bool place_of(Shell& sh, const char* path, Text& out) {
    Path* p = static_cast<Path*>(kheap::alloc_zeroed(sizeof(Path)));
    const bool good = p && lens::text::canonical(sh.cursor, path, p) == nebula::Status::Ok && place_of(*p, out);
    if (p) kheap::free(p);
    return good;
}

int cmd_open(Shell& sh, Io& io, u32 argc, char** argv) {
    if (argc > 2) return usage(io, "usage: open [file]   (opens it in a window, as a click on it would; on its own it opens the Desk)");
    if (!helm_host_windows()) {
        print_error(io, "the text screen has no windows; `read` shows a text and a program runs by its name");
        return 1;
    }
    if (argc == 1) return tell(io, "open");
    nebula::Info info;
    const nebula::Status st = lens::text::stat(sh.cursor, argv[1], &info);
    if (st != nebula::Status::Ok) { print_status(io, "cannot open", argv[1], st); return code_of(st); }
    Text word;
    word.add("open ");
    if (info.kind == nebula::Kind::Dir || !place_of(sh, argv[1], word)) { print_error(io, "only files on the disk and programs can be opened"); return 1; }
    return tell(io, word.s);
}

bool looks_runnable(Shell& sh, const char* path) {
    lens::Result<lens::Lens> file = lens::text::grant(sh.cursor, path, lens::Right::Read);
    if (!file.ok()) return false;
    u8 head[8] = {};
    lens::Result<usize> got = lens::read(sh.cursor.domain, file.value(), 0, lens::Bytes(head, sizeof(head)));
    (void)lens::close(sh.cursor.domain, file.value());
    if (!got.ok() || got.value() < 4) return false;
    const u32 word = static_cast<u32>(head[0]) | static_cast<u32>(head[1]) << 8 | static_cast<u32>(head[2]) << 16 | static_cast<u32>(head[3]) << 24;
    return mem::compare(head, &apx::MAGIC, 4) == 0 || word == 0x464C457F || word == 0xFEEDFACF || (head[0] == 'M' && head[1] == 'Z');
}

bool comes_along(Shell& sh, const char* name, Text& path) {
    for (const char* p = name; *p; ++p) if (*p == '/' || *p == ':') return false;
    path.add("apps:/");
    path.add(name);
    return looks_runnable(sh, path.s);
}

void emit(void* ctx, const char* text, u32 n) {
    Writer& w = *static_cast<Writer*>(ctx);
    w.bytes(text, n);
    w.flush();
}

enum class Report { Exit, Quiet };

int run_program(Shell& sh, Io& io, const char* name, u32 argc, char** argv, Report how) {
    Text along, place, work;
    if (comes_along(sh, name, along)) {
        place.add("apps:");
        place.add(name);
    } else if (!looks_runnable(sh, name)) {
        print_error(io, "there is no program there");
        return 2;
    } else if (!place_of(sh, name, place)) {
        print_error(io, "only programs on the disk can run; copy it there first");
        return 1;
    }
    if (!place_of(sh.cursor.here, work)) work.add("disk:");
    HelmRun run{};
    run.place = place.s;
    run.work = work.s;
    run.argc = argc;
    run.argv = argv;
    run.input = io.in;
    run.input_size = io.in_size;
    run.has_input = io.has_in;
    run.on_screen = io.out.terminal() && !io.has_in;
    run.alone = sh.alone;
    run.emit = &emit;
    run.ctx = &io.out;
    if (run.on_screen) sh.keep_nothing = true;
    io.out.flush();
    switch (helm_host_run(&run)) {
        case HELM_STOPPED: print_error(io, "stopped"); sh.aborted = true; return 130;
        case HELM_FELL: print_error(io, "it fell over"); return 1;
        case HELM_NOT_STARTED: print_error(io, run.why); return 1;
        default: break;
    }
    if (how == Report::Quiet && run.status == 0) return 0;
    Writer& w = how == Report::Exit ? io.out : io.err;
    w.rgb(palette::MIST);
    w.str("  exit status ");
    if (run.status < 0) w.put('-');
    w.num(static_cast<u64>(run.status < 0 ? -run.status : run.status));
    w.put('\n');
    w.reset();
    return run.status == 0 ? 0 : 1;
}

int cmd_run(Shell& sh, Io& io, u32 argc, char** argv) {
    if (argc < 2) return usage(io, "usage: run name [arguments...]   (a program that comes along, or a path to one; Ctrl+C asks it to stop, Ctrl+\\ stops it)");
    return run_program(sh, io, argv[1], argc - 2, argv + 2, Report::Exit);
}

int cmd_alone(Shell& sh, Io& io, u32 argc, char** argv) {
    if (argc < 2) return usage(io, "usage: alone name [arguments...]");
    sh.alone = true;
    const int status = run_program(sh, io, argv[1], argc - 2, argv + 2, Report::Quiet);
    sh.alone = false;
    return status;
}

int cmd_program(Shell& sh, Io& io, u32 argc, char** argv) { return run_program(sh, io, argv[0], argc - 1, argv + 1, Report::Quiet); }

const Command PROGRAM_COMMAND = { "program", "name [arguments...]", "run a program that comes along, or any on the disk by its path, by typing its name", &cmd_program };

const Command* resolve_program(Shell& sh, const char* name) {
    Text path;
    return comes_along(sh, name, path) || looks_runnable(sh, name) ? &PROGRAM_COMMAND : nullptr;
}

constexpr Command COMMANDS[] = {
    {"about", "about", "what this computer is", &cmd_about},
    {"open", "open [file]", "open a file in a window, as a click on it would; on its own it opens the Desk", &cmd_open, "", 0, nullptr, "open notes.txt"},
    {"run", "run name [arguments...]", "run a program and show its exit status; its name on its own runs it too, without the status line", &cmd_run},
    {"alone", "alone name [arguments...]", "run a program that cannot reach any other computer", &cmd_alone},
    {"leave", "leave", "close this shell", &cmd_leave},
    {"hush", "hush", "silence everything that plays", &cmd_hush},
    {"orbit", "orbit", "the Satellites known to Orbital, as rows", &cmd_orbit},
    {"suns", "suns", "per-Sun scheduler state, as rows", &cmd_suns},
    {"memory", "memory", "Universe, kernel heap and ram realm usage, as rows", &cmd_memory},
    {"moons", "moons", "the programs that work in the background, as rows", &cmd_moons},
    {"log", "log", "the last lines of the kernel log", &cmd_log},
    {"usb", "usb", "xHCI controllers, devices and drives", &cmd_usb},
    {"storage", "storage", "the storage device and its volume", &cmd_storage},
    {"comet", "comet [recall]", "the network: who talks to whom; `recall` ends every conversation", &cmd_comet},
    {"restart", "restart", "restart the computer", &cmd_restart},
    {"sunset", "sunset", "turn the computer off", &cmd_sunset},
};

constexpr Table TABLE{"around here", COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0])};

}

void register_disk_commands() {}
void register_sys_commands() {
    register_table(&TABLE);
    set_program_resolver(&resolve_program);
}

void end_of_keys(Shell& sh, Writer& w) {
    w.put('\n');
    sh.quit = true;
}

void print_splash(Writer& w) {
    w.put('\n');
    print_logo(w);
    w.rgb(palette::MIST);
    w.str("  Helm, the shell \xC2\xB7 type ");
    w.rgb(palette::ICE);
    w.str("help");
    w.rgb(palette::MIST);
    w.str(", or ");
    w.rgb(palette::ICE);
    w.str("tour");
    w.rgb(palette::MIST);
    w.str(" to learn by doing\n\n");
    w.reset();
}

}
