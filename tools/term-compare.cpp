#include <cosmos/types.hpp>

namespace mem {
inline void copy(void* to, const void* from, usize n) { memcpy(to, from, n); }
inline void move(void* to, const void* from, usize n) { memmove(to, from, n); }
}

#include "../kernel/src/console/term.cpp"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <unistd.h>
#include <csignal>
#include <vterm.h>

constexpr u32 COLS = 24, ROWS = 8;
static term::Cell g_grid[COLS * ROWS], g_alt[COLS * ROWS];
static term::Terminal g_ours;

static std::string shown(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        char b[8];
        if (c < 0x20 || c >= 0x7F) snprintf(b, sizeof(b), "\\x%02x", c), out += b;
        else out += static_cast<char>(c);
    }
    return out;
}

static std::string g_now;

static void stuck(int) {
    const std::string text = "stuck after " + shown(g_now) + "\n";
    (void)!write(1, text.data(), text.size());
    _exit(3);
}

static std::string piece(std::mt19937& r) {
    auto n = [&](unsigned below) { return std::to_string(r() % below); };
    auto csi = [&](const std::string& body) { return "\x1b[" + body; };
    switch (r() % 40) {
        case 0: case 1: case 2: case 3: case 4: case 5: {
            std::string s;
            for (unsigned k = 1 + r() % 12; k; --k) s += static_cast<char>('a' + r() % 24);
            return s;
        }
        case 6: return "\xC3\xA9\xD0\x96";
        case 7: return "\xE2\x82\xB9";
        case 8: return "\n";
        case 9: return "\r";
        case 10: return "\b";
        case 11: return "\r\t";
        case 12: return csi(n(10) + ";" + n(28) + "H");
        case 13: return csi(n(6) + std::string(1, "ABCDEFGd"[r() % 8]));
        case 14: return csi(std::string(1, "012"[r() % 3]) + (r() % 2 ? "K" : "J"));
        case 15: { const char f = "LMP@X"[r() % 5]; return (f == 'P' || f == '@' ? "\x1b" "7\x1b[r\x1b" "8" : "") + csi(n(5) + f) + (f == 'L' || f == 'M' ? "\r" : ""); }
        case 16: return csi(n(4) + std::string(1, "ST"[r() % 2]));
        case 17: { unsigned a = 1 + r() % 7; return csi(std::to_string(a) + ";" + std::to_string(a + 1 + r() % 3) + "r"); }
        case 18: return csi("r");
        case 19: return "\x1b" "7";
        case 20: return "\x1b" "8";
        case 21: return "\x1bM";
        case 22: return "\x1b" + std::string(1, "DE"[r() % 2]);
        case 23: return csi(r() % 2 ? "?1049h" : "?1049l");
        case 24: return "\r" + csi(r() % 2 ? "?7h" : "?7l");
        case 25: return csi(std::to_string((r() % 2 ? 30 : 40) + r() % 8) + "m");
        case 26: return csi(std::to_string((r() % 2 ? 90 : 100) + r() % 8) + "m");
        case 27: return csi((r() % 2 ? "38;5;" : "48;5;") + n(16) + "m");
        case 28: return csi((r() % 2 ? "38;2;" : "48;2;") + n(256) + ";" + n(256) + ";" + n(256) + "m");
        case 29: return csi(r() % 2 ? "38;2;10;20;30;1m" : "48;2;40;50;60;4m");
        case 30: { static const char* const a[] = {"0", "1", "4", "7", "22", "24", "27", "39", "49", "1;7", "4:0", "4:1"}; return csi(std::string(a[r() % 12]) + "m"); }
        case 31: return csi(">4;2m");
        case 32: return csi(r() % 2 ? "2 q" : "?25h");
        case 33: return "\x1bP+q544e\x1b\\";
        case 34: return "\x1b]11;?\x07";
        case 35: return r() % 2 ? "\x1b(0" : "\x1b(B";
        case 36: return "\b" + csi(std::to_string(1 + r() % 3) + (r() % 2 ? "Z" : "I"));
        case 37: return "\x1b=";
        case 38: return "\rx" + csi(std::to_string(1 + r() % 4) + "b");
        default: return "\x1b[m";
    }
}

int main(int argc, char** argv) {
    const unsigned seed = argc > 1 ? static_cast<unsigned>(atoi(argv[1])) : 1;
    const int rounds = argc > 2 ? atoi(argv[2]) : 20000;
    std::mt19937 r(seed);
    signal(SIGALRM, stuck);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    term::Palette palette{};
    for (u32 i = 0; i < 16; ++i) palette.ansi[i] = 0x101010 * i + 0x010203;
    palette.default_fg = 0xD0D1D2;
    palette.default_bg = 0x0A0B0C;
    auto color = [](u32 rgb) {
        VTermColor c;
        vterm_color_rgb(&c, static_cast<u8>(rgb >> 16), static_cast<u8>(rgb >> 8), static_cast<u8>(rgb));
        return c;
    };
    long wrong = 0;
    for (int round = 0; round < rounds; ++round) {
        VTerm* vt = vterm_new(ROWS, COLS);
        vterm_set_utf8(vt, 1);
        VTermState* state = vterm_obtain_state(vt);
        VTermScreen* screen = vterm_obtain_screen(vt);
        vterm_screen_enable_altscreen(screen, 1);
        for (int i = 0; i < 16; ++i) {
            VTermColor c = color(palette.ansi[i]);
            vterm_state_set_palette_color(state, i, &c);
        }
        VTermColor fg = color(palette.default_fg), bg = color(palette.default_bg);
        vterm_screen_set_default_colors(screen, &fg, &bg);
        vterm_screen_reset(screen, 1);
        g_ours.init(g_grid, COLS, ROWS, palette);
        g_ours.set_alternate(g_alt);
        g_ours.write("\x1b[20l");
        g_ours.write("\x1b" "7");
        vterm_input_write(vt, "\x1b" "7", 2);
        std::string all;
        bool bad = false;
        for (unsigned k = 1 + r() % 40; k && !bad; --k) {
            const std::string p = piece(r);
            all += p;
            g_now = all;
            alarm(3);
            vterm_input_write(vt, p.data(), p.size());
            g_ours.write(p.data(), static_cast<u32>(p.size()));
            VTermPos at;
            vterm_state_get_cursorpos(state, &at);
            char why[160] = "";
            if (at.row != static_cast<int>(g_ours.cursor_row()) || at.col != static_cast<int>(g_ours.cursor_col()))
                snprintf(why, sizeof(why), "the cursor is at %u,%u, libvterm has %d,%d", g_ours.cursor_row(), g_ours.cursor_col(), at.row, at.col);
            for (u32 y = 0; y < ROWS && !*why; ++y) {
                for (u32 x = 0; x < COLS && !*why; ++x) {
                    VTermScreenCell cell;
                    vterm_screen_get_cell(screen, VTermPos{static_cast<int>(y), static_cast<int>(x)}, &cell);
                    const term::Cell& mine = g_ours.cell(x, y);
                    if (term::cell_attr(mine) & term::WIDE_TAIL) continue;
                    if (cell.chars[0] == ~0u) continue;
                    vterm_screen_convert_color_to_rgb(screen, &cell.fg);
                    vterm_screen_convert_color_to_rgb(screen, &cell.bg);
                    auto rgb = [](const VTermColor& c) { return static_cast<u32>(c.rgb.red) << 16 | static_cast<u32>(c.rgb.green) << 8 | c.rgb.blue; };
                    const u32 cp = cell.chars[0] ? cell.chars[0] : ' ', own = term::cell_cp(mine), attr = term::cell_attr(mine);
                    const u32 theirs = (cell.attrs.bold ? term::BOLD : 0u) | (cell.attrs.underline ? term::UNDERLINE : 0u) | (cell.attrs.reverse ? term::REVERSE : 0u);
                    if (x == COLS - 1 && cp == ' ' && own == ' ') continue;
                    if (cp != own || (own != ' ' && rgb(cell.fg) != mine.fg) || rgb(cell.bg) != mine.bg || (own != ' ' && theirs != (attr & (term::BOLD | term::UNDERLINE | term::REVERSE))))
                        snprintf(why, sizeof(why), "cell %u,%u is U+%04X fg %06X bg %06X attr %u, libvterm has U+%04X fg %06X bg %06X attr %u", y, x, own, mine.fg, mine.bg, attr, cp, rgb(cell.fg), rgb(cell.bg), theirs);
                }
            }
            if (!*why) continue;
            bad = true;
            if (++wrong <= 3) printf("after %s: %s\n", shown(all).c_str(), why);
        }
        vterm_free(vt);
    }
    printf("%d random screens, %ld differ from libvterm\n", rounds, wrong);
    return wrong != 0;
}
