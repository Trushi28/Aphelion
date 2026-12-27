#include <cosmos/helm_rows.hpp>
#include <cosmos/cornea.hpp>
#include <cosmos/input.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/civil.hpp>
#include <cosmos/kheap.hpp>

namespace helm {

namespace {

int usage(Io& io, const char* text) {
    print_error(io, text);
    return 2;
}

u32 lerp(u32 a, u32 b, u32 t, u32 max) { return (a * (max - t) + b * t) / max; }

u32 mix(u32 c0, u32 c1, u32 t, u32 max) {
    u32 r = lerp((c0 >> 16) & 255, (c1 >> 16) & 255, t, max);
    u32 g = lerp((c0 >> 8) & 255, (c1 >> 8) & 255, t, max);
    u32 b = lerp(c0 & 255, c1 & 255, t, max);
    return (r << 16) | (g << 8) | b;
}

}

void print_logo(Writer& w) {
    static const char* top[8] = {"\xE2\x96\x84\xE2\x96\x80\xE2\x96\x88", "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x88", "\xE2\x96\x88 \xE2\x96\x88",
                                 "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80", "\xE2\x96\x88  ", "\xE2\x96\x88", "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x88",
                                 "\xE2\x96\x88\xE2\x96\x84 \xE2\x96\x88"};
    static const char* bottom[8] = {"\xE2\x96\x88\xE2\x96\x80\xE2\x96\x88", "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80", "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x88",
                                    "\xE2\x96\x88\xE2\x96\x88\xE2\x96\x84", "\xE2\x96\x88\xE2\x96\x84\xE2\x96\x84", "\xE2\x96\x88", "\xE2\x96\x88\xE2\x96\x84\xE2\x96\x88",
                                    "\xE2\x96\x88 \xE2\x96\x80\xE2\x96\x88"};
    for (int line = 0; line < 2; ++line) {
        w.str("  ");
        for (u32 i = 0; i < 8; ++i) {
            w.rgb(mix(palette::AMBER, palette::EMBER, i, 7));
            w.str(line == 0 ? top[i] : bottom[i]);
            w.put(' ');
        }
        w.reset();
        w.put('\n');
    }
}

namespace {

int cmd_wipe(Shell&, Io& io, u32, char**) { io.out.str("\x1b[2J\x1b[H"); return 0; }

int cmd_unicode(Shell&, Io& io, u32, char**) {
    Writer& w = io.out;
    w.str("  latin   Aphelion \xC3\x87" "a va? Gr\xC3\xB6\xC3\x9F" "e \xC5\xBC\xC3\xB3\xC5\x82\xC4\x87\n");
    w.str("  greek   \xCE\x91\xCE\xB2\xCE\xB3 \xCE\xB4\xCE\xB5\xCE\xB6 \xCE\xA9\n");
    w.str("  cyrill  \xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82 \xD0\xBC\xD0\xB8\xD1\x80\n");
    w.str("  money   \xE2\x82\xB9 \xE2\x82\xAC $ \xC2\xA3 \xC2\xA5\n");
    w.str("  math    \xE2\x89\xA4 \xE2\x89\xA5 \xE2\x89\xA0 \xE2\x89\x88 \xC2\xB1 \xC3\x97 \xC3\xB7\n");
    w.str("  arrows  \xE2\x86\x90 \xE2\x86\x91 \xE2\x86\x92 \xE2\x86\x93 \xE2\x86\x94\n");
    w.str("  boxes   \xE2\x95\x94\xE2\x95\x90\xE2\x95\x97 \xE2\x95\xAD\xE2\x94\x80\xE2\x95\xAE \xE2\x94\x8C\xE2\x94\xAC\xE2\x94\x90 \xE2\x96\x91\xE2\x96\x92\xE2\x96\x93\xE2\x96\x88\n");
    w.str("  braille \xE2\xA3\xBF\xE2\xA3\xB6\xE2\xA3\xA4\xE2\xA0\x9B\xE2\xA0\x89\n");
    w.str("  shapes  \xE2\x97\x8F \xE2\x97\x8B \xE2\x96\xA0 \xE2\x96\xB2 \xE2\x97\x86 \xE2\x9C\x93 \xE2\x98\x85\n");
    w.rgb(palette::MIST);
    w.str("  wide characters (CJK, emoji) draw the replacement glyph; Indic and Arabic shaping is unsupported\n");
    w.reset();
    return 0;
}

int cmd_colors(Shell&, Io& io, u32, char**) {
    Writer& w = io.out;
    const term::Palette& p = cornea::theme();
    w.str("  ");
    for (u32 i = 0; i < 16; ++i) {
        w.str("\x1b[48;2;");
        w.num((p.ansi[i] >> 16) & 255); w.put(';'); w.num((p.ansi[i] >> 8) & 255); w.put(';'); w.num(p.ansi[i] & 255);
        w.str("m  ");
        if (i == 7) { w.reset(); w.str("\n  "); }
    }
    w.reset();
    w.put('\n');
    w.str("  ");
    for (u32 i = 0; i < 32; ++i) {
        w.rgb(mix(palette::AMBER, palette::ICE, i, 31));
        w.str("\xE2\x96\x88");
    }
    w.reset();
    w.put('\n');
    return 0;
}

int cmd_age(Shell&, Io& io, u32, char**) {
    u64 s = clock::uptime_ms() / 1000;
    Writer& w = io.out;
    w.str("  up ");
    w.num(s / 3600);
    w.str("h ");
    w.num((s / 60) % 60);
    w.str("m ");
    w.num(s % 60);
    w.str("s\n");
    return 0;
}

int cmd_now(Shell&, Io& io, u32, char**) {
    if (!clock::wall_valid()) {
        print_error(io, "the wall clock was not set by the firmware; only uptime is known");
        return 1;
    }
    char iso[24];
    civil::format_iso(civil::from_unix(clock::now_ms() / 1000), iso);
    io.out.str(iso);
    io.out.put('\n');
    return 0;
}

const char* sym_name(input::Sym s) {
    static const char* names[] = {"", "Enter", "Backspace", "Tab", "Escape", "Up", "Down", "Left", "Right", "Home", "End", "PageUp", "PageDown",
                                  "Insert", "Delete", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"};
    u32 i = static_cast<u32>(s);
    return i < sizeof(names) / sizeof(names[0]) ? names[i] : "?";
}

int cmd_keys(Shell&, Io& io, u32, char**) {
    Writer& w = io.out;
    w.rgb(palette::MIST);
    w.str("  press keys; Escape leaves\n");
    w.reset();
    w.flush();
    for (;;) {
        input::Key k;
        input::read(k);
        w.str("  ");
        if (k.ctrl()) w.str("Ctrl+");
        if (k.alt()) w.str("Alt+");
        if (k.shift() && k.sym != input::Sym::None) w.str("Shift+");
        if (k.sym != input::Sym::None) {
            w.rgb(palette::ICE);
            w.str(sym_name(k.sym));
        } else {
            w.rgb(palette::MINT);
            w.cp(k.cp);
            w.reset();
            w.str("  U+");
            const char* hex = "0123456789ABCDEF";
            bool started = false;
            for (int sh = 20; sh >= 0; sh -= 4) {
                u32 d = (k.cp >> sh) & 15;
                if (d || started || sh <= 12) { w.put(hex[d]); started = true; }
            }
        }
        w.reset();
        w.put('\n');
        w.flush();
        if (k.sym == input::Sym::Escape) return 0;
    }
}

int cmd_wait(Shell& sh, Io& io, u32 argc, char** argv) {
    if (argc != 2) { print_error(io, "usage: wait milliseconds"); return 2; }
    u64 ms;
    if (!parse_u64(argv[1], &ms) || ms > 3600000) { print_error(io, "usage: wait milliseconds (at most 3600000)"); return 2; }
    while (ms > 0) {
        u64 slice = ms > 50 ? 50 : ms;
        orbital::sleep_ms(static_cast<u32>(slice));
        ms -= slice;
        sh.poll_count |= 63;
        if (sh.poll()) return 130;
    }
    return 0;
}

struct Page {
    char* data;
    u32 size;
    u32 room;
    bool failed;
};

void page_write(void* ctx, const char* text, u32 n) {
    Page& p = *static_cast<Page*>(ctx);
    if (p.failed) return;
    if (p.size + n > p.room) {
        const u32 room = (p.size + n) * 2;
        char* bigger = room <= 512 * 1024 ? static_cast<char*>(kheap::alloc(room)) : nullptr;
        if (!bigger) { p.failed = true; return; }
        if (p.data) {
            mem::copy(bigger, p.data, p.size);
            kheap::free(p.data);
        }
        p.data = bigger;
        p.room = room;
    }
    mem::copy(p.data + p.size, text, n);
    p.size += n;
}

struct Screen {
    Writer& w;
    explicit Screen(Writer& to) : w(to) { w.str("\x1b[?1049h\x1b[?25l\x1b[2J\x1b[H"); }
    ~Screen() { w.str("\x1b[0m\x1b[?25h\x1b[?1049l"); w.flush(); }
};

bool wait_key(u64 ms) {
    input::Key k;
    return input::read_for(k, ms);
}

int cmd_watch(Shell& sh, Io& io, u32 argc, char** argv) {
    u64 every = 2;
    if (!opt_num(io, "every", &every)) return 2;
    if (argc != 2 || every == 0 || every > 3600) return usage(io, "usage: watch { command } every: SECONDS   (1 to 3600; any key ends it)");
    if (!io.out.terminal()) { print_error(io, "watch draws on the screen, so it cannot be piped"); return 1; }
    const bool kept = sh.keep_nothing;
    sh.keep_nothing = true;
    int status = 0;
    Page page{nullptr, 0, 0, false};
    {
        Screen screen(io.out);
        for (;;) {
            page.size = 0;
            {
                Writer out(Sink{&page_write, &page}, io.out.color(), false);
                Io inner{out, out, nullptr, 0, false, nullptr, nullptr, nullptr, 0};
                status = run_block(sh, inner, argv[1], false, false);
            }
            if (sh.aborted || sh.quit) { status = 130; break; }
            if (page.failed) break;
            const u32 rows = cornea::metrics().rows;
            Writer& w = io.out;
            w.str("\x1b[H");
            w.rgb(palette::MIST);
            w.str("every ");
            w.num(every);
            w.str("s \xC2\xB7 any key ends it \xC2\xB7 ");
            char iso[24];
            civil::format_iso(civil::from_unix(clock::now_ms() / 1000), iso);
            w.str(clock::wall_valid() ? iso : "");
            w.reset();
            w.str("\x1b[K");
            u32 line = 1;
            if (page.size && page.data[page.size - 1] == '\n') --page.size;
            w.str("\x1b[?7l\n");
            for (u32 i = 0; i < page.size && line < rows; ++i) {
                if (page.data[i] == '\n') {
                    if (++line == rows) break;
                    w.str("\x1b[K\n");
                } else {
                    w.put(page.data[i]);
                }
            }
            w.str("\x1b[0m\x1b[K\x1b[J\x1b[?7h");
            w.flush();
            if (wait_key(every * 1000)) break;
        }
    }
    if (page.data) kheap::free(page.data);
    sh.keep_nothing = kept;
    if (page.failed) { print_error(io, "the result is too long to watch"); return 1; }
    return status;
}

int cmd_sky(Shell&, Io& io, u32, char**) {
    if (!io.out.terminal()) { print_error(io, "sky draws on the screen, so it cannot be piped"); return 1; }
    constexpr u32 STARS = 160;
    constexpr i32 FAR = 1024;
    struct Star { i32 x, y, z; u32 col, row; };
    Star* star = static_cast<Star*>(kheap::alloc_zeroed(sizeof(Star) * STARS));
    if (!star) { print_error(io, "out of memory"); return 1; }
    u32 seed = static_cast<u32>(clock::uptime_ms()) | 1;
    auto roll = [&](u32 below) {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed % below;
    };
    auto place = [&](Star& s, i32 z) { s = Star{static_cast<i32>(roll(2048)) - 1024, static_cast<i32>(roll(2048)) - 1024, z, 0, 0}; };
    for (u32 i = 0; i < STARS; ++i) place(star[i], 1 + static_cast<i32>(roll(FAR)));
    const cornea::Metrics m = cornea::metrics();
    const i32 cols = static_cast<i32>(m.cols), rows = static_cast<i32>(m.rows);
    {
        Screen screen(io.out);
        Writer& w = io.out;
        auto go = [&](u32 col, u32 row) { w.str("\x1b["); w.num(row); w.put(';'); w.num(col); w.put('H'); };
        do {
            for (u32 i = 0; i < STARS; ++i) {
                Star& s = star[i];
                if (s.row) { go(s.col, s.row); w.put(' '); }
                s.row = 0;
                s.z -= 14;
                if (s.z < 1) place(s, FAR);
                const i32 col = cols / 2 + s.x * cols / 2 / s.z / 2, row = rows / 2 + s.y * rows / 2 / s.z / 2;
                if (col < 1 || row < 1 || col >= cols || row >= rows) { place(s, FAR); continue; }
                s.col = static_cast<u32>(col);
                s.row = static_cast<u32>(row);
                go(s.col, s.row);
                const u32 near = static_cast<u32>(FAR - s.z);
                w.rgb(mix(0x303848, i % 5 ? palette::TEXT : palette::AMBER, near, FAR));
                w.str(s.z < 200 ? "\xE2\x97\x8F" : s.z < 520 ? "\xE2\x80\xA2" : "\xC2\xB7");
            }
            w.reset();
            w.flush();
        } while (!wait_key(33));
    }
    kheap::free(star);
    return 0;
}

constexpr Command COMMANDS[] = {
    {"wipe", "wipe", "clear the screen (also Ctrl+L)", &cmd_wipe},
    {"unicode", "unicode", "a glyph coverage sample", &cmd_unicode},
    {"colors", "colors", "the Cornea palette", &cmd_colors},
    {"age", "age", "time since boot", &cmd_age},
    {"now", "now", "wall clock time in UTC when the firmware set one", &cmd_now},
    {"keys", "keys", "show decoded key events, Esc leaves", &cmd_keys},
    {"wait", "wait milliseconds", "pause", &cmd_wait},
    {"watch", "watch { commands }  every: SECONDS", "run a block again and again on a screen of its own, until a key is pressed", &cmd_watch, "every", 0, nullptr, "watch { orbit | order switches down: yes | first 10 } every: 1"},
    {"sky", "sky", "fly through the stars, until a key is pressed", &cmd_sky},
};

constexpr Table TABLE{"screen and time", COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0])};

}

void register_show_commands() { register_table(&TABLE); }

}
