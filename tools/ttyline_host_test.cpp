#include <cosmos/ttyline.hpp>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <random>
#include <signal.h>
#include <string>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static long g_checks = 0, g_failed = 0;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { if (++g_failed < 12) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static std::string shown(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        char b[8];
        if (c < 0x20 || c >= 0x7F) snprintf(b, sizeof(b), "\\x%02x", c), out += b;
        else out += static_cast<char>(c);
    }
    return out;
}

static std::string typed(ttyline::Line& line, const std::string& keys, const ttyline::Settings& s, std::string* echo) {
    std::string events;
    for (unsigned char c : keys) {
        ttyline::Event e = line.feed(c, s, [&](const char* t, u32 n) { echo->append(t, n); });
        if (e != ttyline::Event::None) events += e == ttyline::Event::Interrupt ? 'i' : e == ttyline::Event::Quit ? 'q' : 's';
    }
    return events;
}

static std::string all_of(ttyline::Line& line, bool canonical, u32 step) {
    std::string out;
    while (line.readable()) {
        u8 b[4096];
        u32 n = line.read(b, step, canonical);
        out += "<" + std::string(reinterpret_cast<char*>(b), n) + ">";
    }
    return out;
}

static void by_hand() {
    using ttyline::COOKED;
    static ttyline::Line line;
    std::string echo;
    CHECK(typed(line, "helo\x7Flo\r", COOKED, &echo).empty() && all_of(line, true, 100) == "<hello\n>" && echo == "helo\b \blo\n", "backspace edits the line: %s", shown(echo).c_str());
    echo.clear();
    typed(line, "one two\x17three\r", COOKED, &echo);
    CHECK(all_of(line, true, 100) == "<one three\n>", "Ctrl+W takes one word");
    typed(line, "junk\x15ok\r", COOKED, &echo);
    CHECK(all_of(line, true, 100) == "<ok\n>", "Ctrl+U takes the line");
    typed(line, "no end", COOKED, &echo);
    CHECK(!line.readable(), "an unfinished line cannot be read");
    typed(line, "\x04", COOKED, &echo);
    CHECK(all_of(line, true, 100) == "<no end>", "Ctrl+D hands over what is there");
    typed(line, "\x04", COOKED, &echo);
    CHECK(all_of(line, true, 100) == "<>", "Ctrl+D on an empty line is the end of the input");
    CHECK(typed(line, "abc\x03", COOKED, &echo) == "i" && !line.readable(), "Ctrl+C drops the line and is reported");
    typed(line, "\x1b[Aup\x1bOB\x1b[1;5C\r", COOKED, &echo);
    CHECK(all_of(line, true, 100) == "<up\n>", "arrow keys do not end up in a line");
    echo.clear();
    typed(line, "\xE2\x82\xB9\x7F" "a\xC3\xA9\x7F\r", COOKED, &echo);
    CHECK(all_of(line, true, 100) == "<a\n>" && echo == "\xE2\x82\xB9\b \ba\xC3\xA9\b \b\n", "a whole character is taken back: %s", shown(echo).c_str());
    typed(line, "abcdef\r", COOKED, &echo);
    CHECK(all_of(line, true, 4) == "<abcd><ef\n>", "a long line can be read in pieces");
    ttyline::Settings raw{};
    typed(line, "ab\r\x03\x7F", raw, &echo);
    CHECK(all_of(line, false, 2) == "<ab><\r\x03><\x7F>", "nothing is touched without settings");
    typed(line, "half", COOKED, &echo);
    line.settings_changed(COOKED, raw);
    CHECK(all_of(line, false, 100) == "<half>", "what was typed is not lost when line editing is turned off");
    std::string flood(20000, 'x');
    typed(line, flood + "\r", COOKED, &echo);
    CHECK(all_of(line, true, 4096).size() == ttyline::Line::EDIT + 3, "a line that is too long is cut, not overrun");
    for (int i = 0; i < 3000; ++i) typed(line, "ab\r", COOKED, &echo);
    CHECK(line.waiting() <= ttyline::Line::ROOM && line.waiting() % 3 == 0, "a full queue drops whole lines");
    line.flush();

    auto key = [](u32 cp, u8 last, u8 number, int mods, bool app = false) {
        u8 b[16];
        u32 n = ttyline::encode_key(cp, last, number, mods & 1, mods & 2, mods & 4, app, b);
        return std::string(reinterpret_cast<char*>(b), n);
    };
    CHECK(key(0, 'A', 0, 0) == "\x1b[A" && key(0, 'A', 0, 0, true) == "\x1bOA" && key(0, 'C', 0, 4) == "\x1b[1;5C" && key(0, 'A', 0, 1, true) == "\x1b[1;2A", "arrow keys");
    CHECK(key(0, 0, 3, 0) == "\x1b[3~" && key(0, 0, 15, 1) == "\x1b[15;2~" && key(0, 'P', 0, 0) == "\x1bOP", "other keys");
    CHECK(key('c', 0, 0, 4) == "\x03" && key('x', 0, 0, 2) == "\x1bx" && key(0x20B9, 0, 0, 0) == "\xE2\x82\xB9" && key(' ', 0, 0, 4) == std::string(1, '\0'), "text keys");
}

struct Pair { int master, slave; };

static Pair open_pair() {
    int m = posix_openpt(O_RDWR | O_NOCTTY);
    if (m < 0 || grantpt(m) || unlockpt(m)) return { -1, -1 };
    int s = open(ptsname(m), O_RDWR | O_NOCTTY | O_NONBLOCK);
    fcntl(m, F_SETFL, O_NONBLOCK);
    return { m, s };
}

static std::string drain(int fd, bool records, u32 step) {
    std::string out;
    char b[8192];
    for (;;) {
        ssize_t n = read(fd, b, step);
        if (n < 0) return out;
        if (records) out += "<" + std::string(b, static_cast<size_t>(n)) + ">";
        else if (n == 0) return out;
        else out.append(b, static_cast<size_t>(n));
    }
}

static std::string screen(const std::string& bytes) {
    std::string row, all;
    size_t x = 0;
    auto put = [&](char c) { if (row.size() <= x) row.resize(x + 1, ' '); row[x++] = c; };
    for (char c : bytes) {
        if (c == '\n') { all += row + "\n"; row.clear(); x = 0; }
        else if (c == '\r') x = 0;
        else if (c == '\b') { if (x) --x; }
        else if (c == '\t') { x = (x / 8 + 1) * 8; }
        else put(c);
    }
    while (!row.empty() && row.back() == ' ') row.pop_back();
    char at[32];
    snprintf(at, sizeof(at), "@%zu", x);
    return all + row + at;
}

static void against_linux(unsigned seed, int rounds) {
    Pair p = open_pair();
    if (p.slave < 0) { printf("   this machine gives no pseudo-terminal, so the comparison was skipped\n"); return; }
    std::mt19937 r(seed);
    static ttyline::Line line;
    long same = 0;
    for (int round = 0; round < rounds; ++round) {
        ttyline::Settings s = ttyline::COOKED;
        s.drop_escapes = false;
        s.end_too = 0;
        s.canonical = r() % 4 != 0;
        s.signals = false;
        s.extended = r() % 4 != 0;
        s.echo = r() % 4 != 0;
        s.echo_control = r() % 4 != 0;
        s.echo_newline = r() % 4 == 0;
        s.echo_erase = r() % 5 != 0;
        s.echo_kill = r() % 5 != 0;
        s.erase_on_kill = r() % 5 != 0;
        s.cr_to_newline = r() % 4 != 0;
        s.newline_to_cr = r() % 8 == 0;
        s.ignore_cr = r() % 8 == 0;
        s.flow = r() % 2;
        termios t{};
        t.c_cflag = CS8 | CREAD;
        t.c_oflag = OPOST | ONLCR;
        t.c_iflag = (s.cr_to_newline ? ICRNL : 0) | (s.newline_to_cr ? INLCR : 0) | (s.ignore_cr ? IGNCR : 0) | (s.flow ? IXON : 0) | IUTF8;
        t.c_lflag = (s.canonical ? ICANON : 0) | (s.extended ? IEXTEN : 0) | (s.echo ? ECHO : 0) | (s.echo_erase ? ECHOE : 0) | (s.echo_kill ? ECHOK : 0) | (s.erase_on_kill ? ECHOKE : 0) | (s.echo_control ? ECHOCTL : 0) | (s.echo_newline ? ECHONL : 0);
        t.c_cc[VERASE] = s.erase;
        t.c_cc[VKILL] = s.kill;
        t.c_cc[VEOF] = s.end;
        t.c_cc[VWERASE] = s.word_erase;
        t.c_cc[VREPRINT] = s.reprint;
        t.c_cc[VLNEXT] = s.literal;
        t.c_cc[VINTR] = s.interrupt;
        t.c_cc[VQUIT] = s.quit;
        t.c_cc[VSTART] = 0x11;
        t.c_cc[VSTOP] = 0x13;
        t.c_cc[VMIN] = 1;
        tcsetattr(p.slave, TCSAFLUSH, &t);
        drain(p.slave, false, 4096);
        if (write(p.slave, "\n", 1) != 1) CHECK(false, "the pseudo-terminal refused a newline");
        drain(p.master, false, 4096);
        line.flush();
        line.wrote("\n", 1);
        std::string keys;
        static const char special[] = "\x7F\x7F\x7F\x15\x17\x17\x04\x16\x12\r\r\n\t\x01\x1b\x13\x11 _-.";
        for (u32 n = r() % 30; n; --n) keys += r() % 3 ? static_cast<char>("abz09 "[r() % 6]) : special[r() % (sizeof(special) - 1)];
        if (s.flow) std::erase(keys, '\x13');
        while (!keys.empty() && keys.back() == '\x16') keys.pop_back();
        std::string echo;
        typed(line, keys, s, &echo);
        if (write(p.master, keys.data(), keys.size()) != static_cast<ssize_t>(keys.size())) { CHECK(false, "the pseudo-terminal took too little"); break; }
        const u32 step = 1 + r() % 40;
        std::string want = drain(p.slave, s.canonical, step), got = s.canonical ? all_of(line, true, step) : "";
        if (!s.canonical) while (line.readable()) { u8 b[64]; u32 n = line.read(b, 64, false); got.append(reinterpret_cast<char*>(b), n); }
        std::string wanted = screen(drain(p.master, false, 4096)), echoed = screen(echo);
        CHECK(got == want, "keys %s (canonical %d extended %d icrnl %d inlcr %d igncr %d) read %s, Linux reads %s", shown(keys).c_str(), s.canonical, s.extended, s.cr_to_newline, s.newline_to_cr, s.ignore_cr, shown(got).c_str(), shown(want).c_str());
        CHECK(echoed == wanted, "keys %s (canonical %d extended %d echoctl %d echonl %d) show %s, Linux shows %s", shown(keys).c_str(), s.canonical, s.extended, s.echo_control, s.echo_newline, shown(echoed).c_str(), shown(wanted).c_str());
        if (got == want && echoed == wanted) ++same;
    }
    printf("   %ld of %d random sessions match the terminal of this Linux\n", same, rounds);
    close(p.master);
    close(p.slave);
}

int main(int argc, char** argv) {
    by_hand();
    against_linux(argc > 1 ? static_cast<unsigned>(atoi(argv[1])) : 7, argc > 2 ? atoi(argv[2]) : 20000);
    printf("%ld checks, %ld failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
