#pragma once
#include "pehost_console_tests.hpp"
#include "pehost_broken_tests.hpp"

namespace desktop_tests {

using namespace pehost;
using namespace pehost::win32;
using console::Area;
using console::Cell;
using console::Coord;
using console::Screen;
using console::Spot;
using console_tests::g_term;
using console_tests::line;
using console_tests::start;
using io_tests::failed_with;
using io_tests::fresh;

const u16* w(const char16_t* s) { return reinterpret_cast<const u16*>(s); }

u32 units(const char16_t* s) {
    u32 n = 0;
    while (s[n]) ++n;
    return n;
}

bool is(const u16* got, const char16_t* wanted) { return !memcmp(got, wanted, (units(wanted) + 1) * 2); }

void page_tests(Runtime& rt) {
    bool back = true;
    for (u32 page : { 437u, 1252u, 28591u }) {
        for (u32 b = 0; b < 256; ++b) {
            u16 unit = 0;
            u8 again = 0;
            codepages::wide(page, static_cast<u8>(b), &unit);
            back = back && codepages::narrow(page, unit, &again) && again == b && (b >= 0x80 || unit == b);
        }
    }
    expect(back, "pages: every byte of 437, 1252 and Latin-1 has a character of its own and comes back from it");
    u16 wide[16] = {};
    expect(MultiByteToWideChar(437, 0, "\x80\x9B\xB3\xC4\xDA\xDB\xE1\xFE\xFF", -1, wide, 16) == 10 && is(wide, u"\u00C7\u00A2\u2502\u2500\u250C\u2588\u00DF\u25A0\u00A0"), "pages: the IBM PC set has the line drawing characters where they belong");
    expect(MultiByteToWideChar(1252, 0, "\x80\x85\x93\x99\x9F\xE9", 6, wide, 6) == 6 && !memcmp(wide, u"\u20AC\u2026\u201C\u2122\u0178\u00E9", 12), "pages: the western set has its own characters from 80 to 9F");
    expect(MultiByteToWideChar(437, 0, "abc", 3, nullptr, 0) == 3 && failed_with(MultiByteToWideChar(437, 0, "abc", 3, wide, 2), ERROR_INSUFFICIENT_BUFFER) && failed_with(MultiByteToWideChar(932, 0, "abc", 3, wide, 8), ERROR_INVALID_PARAMETER), "pages: sizes are asked for and checked, and other pages are refused");
    char bytes[16] = {};
    i32 used = 9;
    expect(WideCharToMultiByte(437, 0, w(u"\u2502a\u4E2D"), 3, bytes, 16, nullptr, &used) == 3 && !memcmp(bytes, "\xB3" "a?", 3) && used == 1, "pages: a character the page has not is a question mark, and says so");
    expect(WideCharToMultiByte(1252, 0, w(u"\u20AC\u2502"), 2, bytes, 16, "#", &used) == 2 && !memcmp(bytes, "\x80#", 2) && used == 1 && WideCharToMultiByte(1252, 0, w(u"ok"), -1, bytes, 16, "#", &used) == 3 && used == 0, "pages: or the sign the program chose");
    expect(failed_with(WideCharToMultiByte(437, 0x80, w(u"a"), 1, bytes, 16, nullptr, nullptr), ERROR_INVALID_FLAGS) && failed_with(WideCharToMultiByte(437, 0, w(u"abc"), 3, bytes, 2, nullptr, nullptr), ERROR_INSUFFICIENT_BUFFER) && WideCharToMultiByte(437, 0, w(u"abc"), 3, nullptr, 0, nullptr, nullptr) == 3,
           "pages: refusing strange characters is a choice of UTF-8 only");
    u8 info[20] = {};
    expect(GetCPInfo(437, info) == 1 && *reinterpret_cast<u32*>(info) == 1 && info[4] == '?' && IsValidCodePage(437) && IsValidCodePage(28591) && !IsValidCodePage(932), "pages: one byte is one character");

    u32 n = 0;
    start(rt);
    expect(GetConsoleOutputCP() == 65001 && GetConsoleCP() == 65001 && failed_with(SetConsoleOutputCP(932), ERROR_INVALID_PARAMETER) && SetConsoleOutputCP(437) == 1 && GetConsoleOutputCP() == 437 && GetConsoleCP() == 65001, "pages: the console has a page for writing and one for reading");
    expect(WriteFile(HANDLE_STDOUT, "\xDA\xC4x", 3, &n, nullptr) == 1 && n == 3 && g_term.screen == "\xE2\x94\x8C\xE2\x94\x80x", "pages: bytes are shown through the console's page");
    g_term.screen.clear();
    expect(WriteConsoleW(HANDLE_STDOUT, w(u"\u00E9"), 1, &n, nullptr) == 1 && g_term.screen == "\xC3\xA9" && msvcrt::_write(1, "\x82", 1) == 1 && g_term.screen == "\xC3\xA9\xC3\xA9", "pages: wide text is not touched, and the C library goes through the page too");
    char long_text[1000];
    memset(long_text, 0xDB, sizeof(long_text));
    g_term.screen.clear();
    expect(WriteConsoleA(HANDLE_STDOUT, long_text, 1000, &n, nullptr) == 1 && n == 1000 && g_term.screen.length == 3000 && !memcmp(g_term.screen.at + 2997, "\xE2\x96\x88", 3), "pages: a long text is translated whole");
    console::g_console.terminal[1] = false;
    g_term.screen.clear();
    expect(WriteFile(HANDLE_STDOUT, "\xDA", 1, &n, nullptr) == 1 && g_term.screen == "\xDA", "pages: bytes for a file are left alone");
    start(rt, {}, "\xC3\xA9\xE4\xB8\xAD!\r");
    expect(SetConsoleCP(437) == 1 && line() == "\x82?!\r\n", "pages: typed text arrives in the console's page");
    console::Record r[4] = {};
    start(rt, {}, "\xC3\xA9");
    expect(SetConsoleCP(437) == 1 && ReadConsoleInputA(HANDLE_STDIN, r, 1, &n) == 1 && r[0].unit == 0x82 && FlushConsoleInputBuffer(HANDLE_STDIN) == 1 && WriteConsoleInputA(HANDLE_STDIN, r, 1, &n) == 1 && n == 1 && ReadConsoleInputW(HANDLE_STDIN, r, 1, &n) == 1 && r[0].unit == 0xE9,
           "pages: and so do key events, in both directions");
    start(rt, {}, "\xC3\xA9");
    expect(ReadConsoleInputA(HANDLE_STDIN, r, 1, &n) == 1 && r[0].unit == '?', "pages: a byte event cannot hold a character of several bytes");
}

struct Sheet {
    static constexpr u32 MOST = 4096;
    Spot* cells;
    Screen screen{};

    Sheet(u32 columns, u32 rows, u32 mode = 7) : cells(static_cast<Spot*>(malloc(columns * rows * sizeof(Spot)))) {
        screen.begin(cells, columns, rows, 7);
        screen.mode = mode;
        screen.clean();
    }
    ~Sheet() { free(cells); }

    bool write(const char* text) { return write(text, strlen(text)); }
    bool write(const char* text, u64 n) {
        u16 wide[MOST];
        const i64 made = codec::utf8_to_utf16(reinterpret_cast<const u8*>(text), n, wide, MOST, false);
        return screen.write(wide, static_cast<u64>(made));
    }
    bool row(u32 y, const char* wanted) const {
        for (u32 x = 0; x < screen.columns; ++x) {
            const char c = *wanted ? *wanted++ : ' ';
            if (screen.row(y)[x].cell.unit != static_cast<u8>(c)) return false;
        }
        return true;
    }
    bool at(i32 x, i32 y) const { return screen.cursor.x == x && screen.cursor.y == y; }
    const Spot& spot(u32 x, u32 y) const { return screen.row(y)[x]; }
    bool look(u32 x, u32 y, u32 attributes, u32 front = 0, u32 back = 0) const { return spot(x, y).cell.attributes == attributes && spot(x, y).ink == console::Ink{ front, back }; }
};

void sheet_tests() {
    {
        Sheet s(10, 3);
        expect(s.write("ab\tc\r\nnext\b\bXY") == false && s.row(0, "ab      c") && s.row(1, "neXY") && s.at(4, 1), "screen: text, tabs, new lines and backspace");
        expect(s.write("\r\n0123456789") == false && s.at(9, 2) && s.row(2, "0123456789") && s.write("\a!") == true && s.row(1, "0123456789") && s.row(2, "!") && s.at(1, 2), "screen: a full line wraps only when more comes, and the screen rolls up");
    }
    {
        Sheet s(10, 3, 1);
        s.write("0123456789ABC\tD");
        expect(s.row(0, "012345678D") && s.at(9, 0) && s.row(1, ""), "screen: without wrapping the last column is overwritten");
        s.screen.mode = 0;
        s.write("\r\n");
        expect(s.spot(9, 0).cell.unit == '\n', "screen: unprocessed text is stored as it is");
        Sheet t(10, 3, 9);
        t.write("ab\ncd");
        expect(t.row(0, "ab") && t.row(1, "  cd"), "screen: a line feed can keep its column");
        Sheet u(10, 3, 3);
        u.write("\x1b[31mx");
        expect(u.spot(1, 0).cell.unit == '[' && u.look(5, 0, 7), "screen: codes are only text until a program asks for them");
    }
    {
        Sheet s(20, 4);
        s.write("a\x1b[31mb\x1b[1mc\x1b[22;44md\x1b[92;103me\x1b[39;49mf\x1b[4;7mg\x1b[24;27mh\x1b[0mi");
        expect(s.look(0, 0, 0x07) && s.look(1, 0, 0x04) && s.look(2, 0, 0x0C) && s.look(3, 0, 0x14) && s.look(4, 0, 0xEA) && s.look(5, 0, 0x07) && s.look(6, 0, 0xC007) && s.look(7, 0, 0x07) && s.look(8, 0, 0x07), "screen: the sixteen colours, bold, underline and reverse");
        s.write("\r\n\x1b[38;2;1;2;3mA\x1b[48;5;200mB\x1b[38;5;9mC\x1b[38;5;256mD\x1b[38;2;1;2mE\x1b[38;7;1mF\x1b[31mG\x1b[mH");
        expect(s.look(0, 1, 7, console::FULL_COLOUR | 0x010203) && s.look(1, 1, 7, console::FULL_COLOUR | 0x010203, console::TABLE_COLOUR | 200) && s.look(2, 1, 0x0C, 0, console::TABLE_COLOUR | 200) && s.look(3, 1, 0x0C, 0, console::TABLE_COLOUR | 200) &&
                   s.look(4, 1, 0x0C, 0, console::TABLE_COLOUR | 200) && s.look(5, 1, 0x0C, 0, console::TABLE_COLOUR | 200) && s.look(6, 1, 0x04, 0, console::TABLE_COLOUR | 200) && s.look(7, 1, 7),
               "screen: full colours and the table of 256, with the broken ones left out");
        s.write("\r\n\x1b[38;5;4mI\x1b[0;48;2;9;9;7mJ");
        expect(s.look(0, 2, 0x01) && s.look(1, 2, 7, 0, console::FULL_COLOUR | 0x090907), "screen: the numbers of a colour are not read again as styles");
    }
    {
        Sheet s(10, 5);
        s.write("\x1b[3;4H*\x1b[A^\x1b[2D<\x1b[Bv\x1b[5C>\x1b[1;1f1\x1b[5d5\x1b[4G4\x1b[E\x1b[F_");
        expect(s.row(0, "1") && s.row(1, "   <^") && s.row(2, "   *v    >") && s.row(3, "_") && s.row(4, " 5 4") && s.at(1, 3), "screen: the cursor moves by codes");
        s.write("\x1b[99;99H\x1b[99A\x1b[99D");
        expect(s.at(0, 0), "screen: and stops at the edges");
        s.write("\x1b[4294967298G");
        expect(s.at(9, 0), "screen: a number too large is large, not small");
        s.write("\x1b[2;3H\x1b[32m\x1b" "7\x1b[31m\x1b[5;5H\x1b" "8x\x1b[s\x1b[H\x1b[uy");
        expect(s.look(2, 1, 2) && s.spot(2, 1).cell.unit == 'x' && s.spot(3, 1).cell.unit == 'y', "screen: a place is kept with its colours");
    }
    {
        Sheet s(6, 4);
        s.write("aaaaaabbbbbbccccccdddddd");
        s.write("\x1b[2;3H\x1b[K");
        const bool one = s.row(1, "bb");
        s.write("\x1b[3;3H\x1b[1K");
        const bool two = s.row(2, "   ccc");
        s.write("\x1b[44m\x1b[4;1H\x1b[2X");
        expect(one && two && s.row(3, "  dddd") && s.look(0, 3, 0x17), "screen: parts of a line are wiped, in the colour behind the text");
        s.write("\x1b[2;2H\x1b[J");
        const bool three = s.row(0, "aaaaaa") && s.row(1, "b") && s.row(2, "") && s.row(3, "");
        s.write("\x1b[1;3H\x1b[1J");
        const bool four = s.row(0, "   aaa") && s.row(1, "b");
        s.write("\x1b[2J");
        expect(three && four && s.row(0, "") && s.at(2, 0) && (s.write("\x1b[7J\x1b[9K"), true), "screen: and parts of the screen");
    }
    {
        Sheet s(6, 4);
        s.write("abcdef\x1b[1;2H\x1b[2@");
        const bool in = s.row(0, "a  bcd");
        s.write("\x1b[3P");
        const bool out = s.row(0, "acd");
        s.write("\x1b[2J\x1b[H1\r\n2\r\n3\r\n4\x1b[2;1H\x1b[L");
        const bool insert = s.row(0, "1") && s.row(1, "") && s.row(2, "2") && s.row(3, "3");
        s.write("\x1b[M\x1b[M");
        const bool take = s.row(1, "3") && s.row(2, "") && s.row(3, "");
        s.write("\x1b[S");
        const bool up = s.row(0, "3") && s.row(1, "");
        s.write("\x1b[2T");
        expect(in && out && insert && take && up && s.row(2, "3"), "screen: characters and lines are put in and taken out");
        s.write("\x1b[2J\x1b[H1\r\n2\r\n3\r\n4\x1b[2;3r\x1b[3;1H\nx");
        const bool held = s.row(0, "1") && s.row(1, "3") && s.row(2, "x") && s.row(3, "4");
        s.write("\x1b[2;1H\x1bM\x1b[4;1H\n\x1b[L");
        expect(held && s.row(0, "1") && s.row(1, "") && s.row(2, "3") && s.row(3, "4") && s.at(0, 3), "screen: rolling stays inside its margins");
        s.write("\x1b[1;1H\x1b[L\x1b[M\x1b[9;2r");
        expect(s.row(0, "1") && s.row(1, "") && s.row(2, "3") && s.screen.top == 1 && s.screen.bottom == 2, "screen: lines are not put in outside the margins");
        s.write("\x1b[r\x1b[99;1H\n");
        expect(s.row(0, "") && s.row(1, "3") && (s.write("\x1b[99S"), s.row(1, "") && s.row(2, "")), "screen: margins the wrong way round are refused, and no margins mean the whole screen");
    }
    {
        Sheet s(20, 2);
        s.write("a\x1b]0;a title\x07" "b\x1b]8;;x\x1b\\c\x1bPq#1\x1b\\d\x1b(0e\x1b[?25lf\x1b[?1049hg\x1b[>4;1mh\x1b[!pi\x1b[1:2mj\x1b[6nk\x1bZl");
        expect(s.row(0, "abcdefghijkl") && !s.screen.look.visible && s.look(9, 0, 7), "screen: titles, links, pictures and private codes leave no trace");
        s.write("\r\n\x1b[1;2;3;4;5;6;7;8;9;10;11;12;13;14;15;16;17;31mA\x1b[99999999999999999999CB\x1b[3\x1b[32mCC\x1b[3\r1mD");
        expect(s.spot(0, 0).cell.unit == 'A' && s.look(0, 0, 7) && s.spot(19, 0).cell.unit == 'B' && s.look(19, 0, 7) && s.row(1, "DC") && s.look(0, 1, 4) && s.look(1, 1, 2), "screen: too many numbers, huge numbers and codes cut short do no harm");
    }
    bool sound = true;
    constexpr char LETTERS[] = "ABCDEFGHJKLMPSTXdfhlmrsu@78Mc[]()?;;;;:0123456789\x1b\x1b\x1b\x1b\x1b\x1b\r\n\t\b\a wxyz";
    for (u32 round = 0; round < (g_quick ? 200u : 3000u); ++round) {
        const u32 columns = 1 + static_cast<u32>(below(12)), rows = 1 + static_cast<u32>(below(6));
        Sheet s(columns, rows, static_cast<u32>(below(4) ? 5 | below(16) : below(32)));
        for (u32 i = 0; i < 12; ++i) {
            u16 text[40];
            const u32 n = static_cast<u32>(below(40));
            for (u32 k = 0; k < n; ++k) text[k] = below(9) ? static_cast<u8>(LETTERS[below(sizeof(LETTERS) - 1)]) : static_cast<u16>(rnd());
            s.screen.write(text, n);
            const Screen& c = s.screen;
            sound = sound && c.cursor.x >= 0 && c.cursor.x < static_cast<i32>(columns) && c.cursor.y >= 0 && c.cursor.y < static_cast<i32>(rows) && c.top <= c.bottom && c.bottom < rows && (!c.dirty() || c.last_dirty < rows);
        }
    }
    expect(sound, "screen: any mixture of codes keeps the cursor, the margins and the cells in bounds");
}

void buffer_tests(Runtime& rt) {
    u32 n = 0;
    start(rt);
    auto drawn = [] {
        const bool any = g_term.screen.length != 0;
        g_term.screen.clear();
        return any;
    };
    const u64 h = CreateConsoleScreenBuffer(0xC0000000u, 0, nullptr, 1, nullptr);
    u32 mode = 0;
    expect(h != INVALID_HANDLE && GetFileType(h) == 2 && GetConsoleMode(h, &mode) == 1 && mode == 3 && !drawn(), "buffer: a new screen is made and nothing is shown");
    expect(SetConsoleMode(h, 21) == 1 && SetConsoleMode(h, 31) == 1 && failed_with(SetConsoleMode(h, 32), ERROR_INVALID_PARAMETER) && GetConsoleMode(h, &mode) == 1 && mode == 31, "buffer: its modes are the documented five");
    expect(failed_with(CreateConsoleScreenBuffer(0, 0, nullptr, 0, nullptr) != INVALID_HANDLE, ERROR_INVALID_PARAMETER) && failed_with(SetConsoleActiveScreenBuffer(HANDLE_STDIN), ERROR_INVALID_HANDLE), "buffer: it takes the only kind there is, and the keyboard is not a screen");
    SetConsoleMode(h, 7);
    console::ScreenInfo info{};
    expect(WriteConsoleW(h, w(u"\u2502\x1b[31mred"), 9, &n, nullptr) == 1 && n == 9 && WriteFile(h, "\r\nok", 4, &n, nullptr) == 1 && n == 4 && GetConsoleScreenBufferInfo(h, &info) == 1 && info.cursor.x == 2 && info.cursor.y == 1 && info.attributes == 4 && !drawn(), "buffer: writing to it moves its own cursor, unseen");
    expect(SetConsoleActiveScreenBuffer(h) == 1 && strstr(g_term.screen.at, "\x1b[?1049h") == g_term.screen.at && strstr(g_term.screen.at, "\xE2\x94\x82\x1b[0;31mred") && strstr(g_term.screen.at, "\x1b[2;1H\x1b[0;31mok") && drawn(), "buffer: shown, it is painted whole");
    WriteConsoleA(h, "!", 1, &n, nullptr);
    expect(strstr(g_term.screen.at, "ok!") && !strstr(g_term.screen.at, "red") && drawn(), "buffer: then only changed lines are painted");
    const char* rich = "\x1b[38;2;1;2;3mA\x1b[38;2;4;5;6;48;5;77mB\x1b[31m";
    WriteConsoleA(h, rich, static_cast<u32>(strlen(rich)), &n, nullptr);
    expect(strstr(g_term.screen.at, "\x1b[0;38;2;1;2;3mA\x1b[0;38;2;4;5;6;48;5;77mB") && drawn(), "buffer: full colours reach the terminal");
    WriteFile(HANDLE_STDOUT, "below", 5, &n, nullptr);
    char* left = strstr(g_term.screen.at, "\x1b[?1049l");
    char* text = strstr(g_term.screen.at, "below");
    char* again = strstr(g_term.screen.at, "\x1b[?1049h");
    expect(left && text && again && left < text && text < again && drawn(), "buffer: the first screen can still be written to behind it");
    const Cell cells[6] = { { 'a', 7 }, { 'b', 7 }, { 'c', 0x4F }, { 'd', 7 }, { 'e', 7 }, { 'f', 7 } };
    Area area{ -1, 5, 9, 9 };
    expect(WriteConsoleOutputW(h, cells, { 3, 2 }, { 0, 0 }, &area) == 1 && area.left == 0 && area.top == 5 && area.right == 1 && area.bottom == 6 && strstr(g_term.screen.at, "\x1b[6;1H\x1b[0mb\x1b[0;97;41mc") && drawn(), "buffer: a block of cells is cut to the screen");
    area = { 90, 90, 95, 95 };
    expect(WriteConsoleOutputW(h, cells, { 3, 2 }, { 0, 0 }, &area) == 1 && area.right < area.left && WriteConsoleOutputW(h, cells, { 3, 2 }, { 3, 0 }, &(area = { 0, 0, 5, 5 })) == 1 && area.right < area.left && failed_with(WriteConsoleOutputW(h, nullptr, { 3, 2 }, { 0, 0 }, &area), ERROR_INVALID_PARAMETER) && !strstr(g_term.screen.at, "abc"),
           "buffer: a block that misses the screen draws nothing");
    drawn();
    area = { 1, 1, 3, 1 };
    expect(WriteConsoleOutputW(HANDLE_STDOUT, cells, { 3, 2 }, { 0, 1 }, &area) == 1 && strstr(g_term.screen.at, "\x1b[2;2H\x1b[0mdef") && drawn(), "buffer: blocks go to the first screen too");
    expect(SetConsoleTextAttribute(h, 0x1E) == 1 && SetConsoleCursorPosition(h, { 79, 24 }) == 1 && FillConsoleOutputCharacterW(h, '#', 5, { 78, 24 }, &n) == 1 && n == 2 && GetConsoleScreenBufferInfo(h, &info) == 1 && info.attributes == 0x1E && info.cursor.x == 79 && info.cursor.y == 24, "buffer: colour, cursor and filling");
    drawn();
    expect(CloseHandle(h) == 1 && strstr(g_term.screen.at, "\x1b[?1049l") && console::g_console.shown == -1 && failed_with(WriteConsoleW(h, w(u"x"), 1, &n, nullptr), ERROR_INVALID_HANDLE), "buffer: closing the shown one brings the first screen back");
    u64 many[console::MAX_SCREENS + 1];
    bool all = true;
    for (u32 i = 0; i < console::MAX_SCREENS; ++i) all = all && (many[i] = CreateConsoleScreenBuffer(0, 0, nullptr, 1, nullptr)) != INVALID_HANDLE;
    const bool full = failed_with(CreateConsoleScreenBuffer(0, 0, nullptr, 1, nullptr) != INVALID_HANDLE, ERROR_NOT_ENOUGH_MEMORY);
    for (u32 i = 0; i < console::MAX_SCREENS; ++i) CloseHandle(many[i]);
    const u64 last = CreateConsoleScreenBuffer(0, 0, nullptr, 1, nullptr);
    expect(all && full && last != INVALID_HANDLE && CloseHandle(last) == 1, "buffer: there is room for a few, and closing makes room");
    u16 title[40] = {};
    char narrow[8] = {};
    drawn();
    expect(SetConsoleTitleW(w(u"caf\u00E9\x1b[2J")) == 1 && g_term.screen == "\x1b]0;caf\xC3\xA9 [2J\a" && GetConsoleTitleW(title, 40) == 8 && is(title, u"caf\u00E9\x1b[2J") && GetConsoleTitleA(narrow, 5) == 9 && !strcmp(narrow, "caf") && failed_with(SetConsoleTitleA(nullptr), ERROR_INVALID_PARAMETER),
           "buffer: a title is kept, and cannot smuggle codes to the terminal");
    expect(GetLargestConsoleWindowSize(HANDLE_STDOUT).x == 80 && SetConsoleScreenBufferSize(HANDLE_STDOUT, { 80, 25 }) == 1 && failed_with(SetConsoleScreenBufferSize(HANDLE_STDOUT, { 81, 25 }), ERROR_INVALID_PARAMETER) && SetConsoleWindowInfo(HANDLE_STDOUT, 1, &(area = { 0, 0, 79, 24 })) == 1 &&
               failed_with(SetConsoleWindowInfo(HANDLE_STDOUT, 1, &(area = { 0, 0, 78, 24 })), ERROR_INVALID_PARAMETER) && failed_with(GetCurrentConsoleFontEx(HANDLE_STDOUT, 0, &area), ERROR_NOT_SUPPORTED) && GetConsoleWindow() == 0,
           "buffer: the size is the terminal's, and there is no window or font to change");
}

bool digests_to(const char16_t* name, const char* text, const char* wanted) {
    void* algorithm = nullptr;
    void* hash = nullptr;
    u8 out[32] = {};
    u8 length[4] = {};
    u32 got = 0;
    if (BCryptOpenAlgorithmProvider(&algorithm, w(name), nullptr, 0) || BCryptGetProperty(algorithm, w(u"HashDigestLength"), length, 4, &got, 0) || got != 4 || length[0] != strlen(wanted) / 2) return false;
    if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0)) return false;
    bool good = true;
    for (u32 round = 0; round < 2; ++round) {
        for (const char* p = text; *p; ++p) good = good && BCryptHashData(hash, reinterpret_cast<const u8*>(p), 1, 0) == 0;
        good = good && BCryptFinishHash(hash, out, 1, 0) == desktop::NT_BAD_ARGUMENT && BCryptFinishHash(hash, out, length[0], 0) == 0;
        for (u32 i = 0; i < length[0]; ++i) {
            char pair[3];
            snprintf(pair, 3, "%02x", out[i]);
            good = good && !memcmp(pair, wanted + i * 2, 2);
        }
    }
    return good && BCryptDestroyHash(hash) == 0 && BCryptCloseAlgorithmProvider(algorithm, 0) == 0;
}

void secret_tests() {
    expect(digests_to(u"MD4", "abc", "a448017aaf21d8525fc10ae87aa6729d") && digests_to(u"MD5", "abc", "900150983cd24fb0d6963f7d28e17f72") && digests_to(u"SHA1", "abc", "a9993e364706816aba3e25717850c26c9cd0d89d") &&
               digests_to(u"SHA256", "abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") && digests_to(u"SHA256", "", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") &&
               digests_to(u"MD5", "12345678901234567890123456789012345678901234567890123456789012345678901234567890", "57edf4a22be3c955ac49da2e2107b67a") && digests_to(u"SHA1", "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", "84983e441c3bd26ebaae4aa1f95129e5e54670f1"),
           "secrets: the published digests, twice from one object");
    void* a = nullptr;
    void* h = nullptr;
    u8 out[64] = {};
    alignas(8) u8 object[256] = {};
    u32 got = 0;
    expect(BCryptOpenAlgorithmProvider(&a, w(u"AES"), nullptr, 0) == desktop::NT_NOT_FOUND && !a && BCryptOpenAlgorithmProvider(&a, w(u"SHA256"), nullptr, 8) == desktop::NT_NOT_SUPPORTED && BCryptOpenAlgorithmProvider(nullptr, w(u"MD5"), nullptr, 0) == desktop::NT_BAD_ARGUMENT, "secrets: ciphers and keyed digests are refused by name");
    BCryptOpenAlgorithmProvider(&a, w(u"MD5"), nullptr, 0);
    expect(BCryptGetProperty(a, w(u"ObjectLength"), nullptr, 0, &got, 0) == 0 && got == 4 && BCryptGetProperty(a, w(u"ObjectLength"), out, 3, &got, 0) == desktop::NT_TOO_SMALL && BCryptGetProperty(a, w(u"Colour"), out, 4, &got, 0) == desktop::NT_NOT_SUPPORTED && BCryptCreateHash(a, &h, object, 8, nullptr, 0, 0) == desktop::NT_TOO_SMALL &&
               BCryptCreateHash(a, &h, object, sizeof(object), nullptr, 0, 0) == 0 && h == object && BCryptDestroyHash(h) == 0 && BCryptHashData(h, out, 1, 0) == desktop::NT_BAD_HANDLE && BCryptGenRandom(a, out, 8, 0) == desktop::NT_BAD_HANDLE && BCryptCreateHash(a, &h, nullptr, 0, "k", 1, 0) == desktop::NT_NOT_SUPPORTED,
           "secrets: a program may bring its own memory, and a dead object is noticed");
    BCryptCloseAlgorithmProvider(a, 0);
    expect(BCryptCloseAlgorithmProvider(nullptr, 0) == desktop::NT_BAD_HANDLE && BCryptOpenAlgorithmProvider(&a, w(u"RNG"), nullptr, 0) == 0 && BCryptGenRandom(a, out, 21, 0) == 0 && out[21] == 0 && BCryptGenRandom(nullptr, out + 32, 21, 2) == 0 && memcmp(out, out + 32, 21) && BCryptGenRandom(nullptr, out, 4, 0) == desktop::NT_BAD_HANDLE, "secrets: random bytes differ and stay in their buffer");
    BCryptCloseAlgorithmProvider(a, 0);
    u8 id[16], other[16];
    char* text = nullptr;
    const u8 known[16] = { 0x78, 0x56, 0x34, 0x12, 0xBC, 0x9A, 0xF0, 0xDE, 1, 2, 3, 4, 5, 6, 7, 8 };
    expect(UuidCreate(id) == 0 && UuidCreate(other) == 0 && memcmp(id, other, 16) && id[7] >> 4 == 4 && id[8] >> 6 == 2 && UuidToStringA(known, &text) == 0 && !strcmp(text, "12345678-9abc-def0-0102-030405060708") && RpcStringFreeA(&text) == 0 && !text, "secrets: identifiers are random ones and print in the usual order");
}

bool date_is(const char16_t* picture, const char16_t* wanted, const SystemTime& t, u32 flags = 0) {
    u16 out[200] = {};
    const i32 n = GetDateFormatW(0x409, flags, &t, picture ? w(picture) : nullptr, out, 200);
    return n == static_cast<i32>(units(wanted)) + 1 && is(out, wanted);
}

bool time_is(const char16_t* picture, const char16_t* wanted, const SystemTime& t, u32 flags = 0) {
    u16 out[200] = {};
    const i32 n = GetTimeFormatW(0x400, flags, &t, picture ? w(picture) : nullptr, out, 200);
    return n == static_cast<i32>(units(wanted)) + 1 && is(out, wanted);
}

void calendar_tests() {
    const SystemTime eve{ 2026, 12, 0, 24, 15, 4, 5, 6 }, leap{ 2000, 2, 0, 29, 0, 0, 0, 0 }, noon{ 1999, 1, 0, 1, 12, 30, 59, 0 };
    expect(date_is(nullptr, u"12/24/2026", eve) && date_is(nullptr, u"Thursday, December 24, 2026", eve, 2) && date_is(nullptr, u"December 2026", eve, 8) && date_is(nullptr, u"December 24", eve, 16) && date_is(u"ddd dd MMM yy, dddd d MMMM yyyy", u"Thu 24 Dec 26, Thursday 24 December 2026", eve), "dates: the usual forms and pictures");
    expect(date_is(u"'day' d 'o''clock' ''yy MM M y", u"day 29 o'clock '00 02 2 0", leap) && date_is(u"ddd", u"Tue", leap) && date_is(u"dddd", u"Friday", noon) && date_is(u"'open", u"open", eve) && date_is(u"d/M/yyyyy", u"24/12/02026", eve), "dates: quoted words, leap days and long years");
    expect(time_is(nullptr, u"3:04:05 PM", eve) && time_is(nullptr, u"3:04 PM", eve, 2) && time_is(nullptr, u"3 PM", eve, 1) && time_is(nullptr, u"15:04:05", eve, 12) && time_is(nullptr, u"12:00:00 AM", leap) && time_is(nullptr, u"12:30:59 PM", noon) && time_is(u"hh:mm:ss tt|H|HH|t", u"03:04:05 PM|15|15|P", eve), "dates: times of day");
    u16 out[8] = {};
    const SystemTime wrong{ 2026, 2, 0, 30, 1, 1, 1, 1 }, late{ 2026, 1, 0, 1, 24, 0, 0, 0 };
    expect(GetDateFormatW(0x409, 0, &eve, w(u"dd"), nullptr, 0) == 3 && failed_with(GetDateFormatW(0x409, 0, &eve, w(u"dd"), out, 2), ERROR_INSUFFICIENT_BUFFER) && failed_with(GetDateFormatW(0x409, 0, &wrong, nullptr, out, 8), ERROR_INVALID_PARAMETER) && failed_with(GetTimeFormatW(0x409, 0, &late, nullptr, out, 8), ERROR_INVALID_PARAMETER) &&
               failed_with(GetDateFormatW(0x411, 0, &eve, nullptr, out, 8), ERROR_INVALID_PARAMETER) && failed_with(GetDateFormatW(0x409, 2, &eve, w(u"d"), out, 8), ERROR_INVALID_FLAGS) && failed_with(GetDateFormatW(0x409, 3, &eve, nullptr, out, 8), ERROR_INVALID_FLAGS) && failed_with(GetTimeFormatW(0x409, 64, &eve, nullptr, out, 8), ERROR_INVALID_FLAGS),
           "dates: sizes, impossible days and unknown wishes");
    u16 picture[700];
    for (u16& u : picture) u = 'x';
    picture[699] = 0;
    expect(failed_with(GetDateFormatW(0x409, 0, &eve, picture, nullptr, 0), ERROR_INVALID_PARAMETER), "dates: an endless picture is refused");
    bool days = true;
    u32 day = 6;
    for (u32 y = 2000; y < 2400; ++y)
        for (u32 m = 1; m <= 12; ++m)
            for (u32 d = 1; d <= calendar::days_in(y, m); ++d, day = (day + 1) % 7) days = days && calendar::weekday(y, m, d) == day;
    expect(days && day == 6, "dates: the day of the week is right for 400 years");
}

void format_tests() {
    static u16 out[1100];
    const u16* const f = w(u"%d|%5d|%-5d|%05d|%.3d|%i");
    expect(wsprintfW(out, f, -7, 42, 42, -42, 7, 2147483647) == 35 && is(out, u"-7|   42|42   |-0042|007|2147483647"), "wsprintf: signed numbers");
    expect(wsprintfW(out, w(u"%u|%x|%X|%#x|%08lX|%I64d|%I64x|%p"), 4000000000u, 255, 255, 255, 0xBEEF, -5ll, 0x123456789ABCull, 0x1234ull) && is(out, u"4000000000|ff|FF|0xff|0000BEEF|-5|123456789abc|0000000000001234"), "wsprintf: unsigned, hexadecimal and 64 bit numbers");
    expect(wsprintfW(out, w(u"%s|%S|%hs|%ls|%.2s|%6s|%-6s|%c%C|100%%|%q"), w(u"wide"), "thin", "thin", w(u"w"), w(u"cut"), w(u"r"), w(u"l"), 'a', 'b') && is(out, u"wide|thin|thin|w|cu|     r|l     |ab|100%|q"), "wsprintf: texts and characters");
    for (u16& u : out) u = 0xAAAA;
    expect(wsprintfW(out, w(u"%2000d"), 5) == 1023 && out[1023] == 0 && out[1024] == 0xAAAA && wsprintfW(out, w(u"%s%"), nullptr) == 6 && is(out, u"(null)"), "wsprintf: never more than 1024 characters");
}

void key_tests(Runtime& rt) {
    u8 state[256] = {};
    u16 sign = 0;
    expect(MapVirtualKeyW('A', 0) == 30 && MapVirtualKeyW(30, 1) == 'A' && MapVirtualKeyA('Z', 2) == 'Z' && MapVirtualKeyW(0xBC, 2) == ',' && MapVirtualKeyW(0x0D, 0) == 28 && MapVirtualKeyW(0x26, 0) == 72 && MapVirtualKeyW(72, 1) == 0x26 && MapVirtualKeyW(0xE048, 3) == 0x26 && MapVirtualKeyW(0x70, 0) == 59 && MapVirtualKeyW(59, 1) == 0x70 &&
               MapVirtualKeyW(0x10, 0) == 42 && MapVirtualKeyW(1, 1) == 0x1B && MapVirtualKeyW(0xFF, 0) == 0 && MapVirtualKeyW('A', 9) == 0,
           "keys: codes, places and signs of the US keyboard");
    bool round = true;
    for (u32 i = 0; i < sizeof(console::KEY_SCANS); ++i) {
        const u32 vk = console::vk_of(console::BASE_KEYS[i]);
        round = round && MapVirtualKeyW(vk, 0) == console::KEY_SCANS[i] && MapVirtualKeyW(console::KEY_SCANS[i], 1) == vk && ToAscii(vk, 0, state, &sign, 0) == 1 && sign == static_cast<u8>(console::BASE_KEYS[i]);
        state[0x10] = 0x80;
        round = round && ToAscii(vk, 0, state, &sign, 0) == 1 && sign == static_cast<u8>(console::SHIFT_KEYS[i]);
        state[0x10] = 0;
    }
    expect(round, "keys: every key that types gives its two signs");
    state[0x14] = 1;
    const bool capital = ToAscii('Q', 0, state, &sign, 0) == 1 && sign == 'Q' && ToAscii('1', 0, state, &sign, 0) == 1 && sign == '1';
    state[0x14] = 0;
    state[0x11] = 0x80;
    expect(capital && ToAscii('C', 0, state, &sign, 0) == 1 && sign == 3 && ToAscii(0xDB, 0, state, &sign, 0) == 1 && sign == 0x1B && ToAscii('1', 0, state, &sign, 0) == 0 && ToAscii(0x26, 0, state, &sign, 0) == 0 && ToAscii('C', 0x8000, state, &sign, 0) == 0, "keys: Caps Lock is for letters, and Ctrl makes control codes");
    console::Record r[2] = {};
    u32 n = 0;
    start(rt, {}, "\x18g");
    ReadConsoleInputW(HANDLE_STDIN, r, 1, &n);
    const bool held = GetKeyState(0x11) < 0 && GetKeyState(0x10) == 0;
    ReadConsoleInputW(HANDLE_STDIN, r, 2, &n);
    expect(held && GetKeyState(0x11) == 0 && GetKeyboardLayout(0) == 0x04090409, "keys: what is held down is known from the last key read");
}

void place_tests(Runtime& rt) {
    start(rt);
    const u32 local[4] = { 0xF1B32785, 0x4FCF6FBA, 0x8E7B559D, 0x9170157F };
    const u32 nowhere[4] = { 1, 2, 3, 4 };
    u16* path = nullptr;
    expect(SHGetKnownFolderPath(local, 0, 0, &path) == 0 && is(path, u"C:\\Profile\\AppData\\Local") && GetFileAttributesA("C:\\Profile\\AppData\\Local") == 0x10, "folders: a known folder is there when it has been asked for");
    CoTaskMemFree(path);
    CoTaskMemFree(nullptr);
    expect(SHGetKnownFolderPath(local, 0, 0, &path) == 0 && SHGetKnownFolderPath(nowhere, 0, 0, &path) == desktop::RESULT_MISSING && !path && SHGetKnownFolderPath(nullptr, 0, 0, &path) == desktop::RESULT_BAD_ARGUMENT, "folders: asking twice is fine, and an unknown one is not found");
    u64 token = 0;
    char home[32] = {};
    u32 size = 5;
    expect(OpenProcessToken(~0ull, 8, &token) == 1 && failed_with(GetUserProfileDirectoryA(token, home, &size), ERROR_INSUFFICIENT_BUFFER) && size == 11 && GetUserProfileDirectoryA(token, home, &size) == 1 && !strcmp(home, "C:\\Profile") && CloseHandle(token) == 1 && failed_with(GetUserProfileDirectoryA(token, home, &size), ERROR_INVALID_HANDLE) &&
               failed_with(OpenProcessToken(1234, 8, &token), ERROR_INVALID_HANDLE) && (size = 32, token = CreateEventA(nullptr, 1, 0, nullptr)) && failed_with(GetUserProfileDirectoryA(token, home, &size), ERROR_INVALID_HANDLE) && CloseHandle(token) == 1,
           "folders: the user's own folder, for a live token");
    u64 key = 9;
    expect(RegOpenKeyExW(0x80000001u, w(u"Software"), 0, 0x20019, &key) == 2 && key == 0 && RegQueryValueExW(0, w(u"x"), nullptr, nullptr, nullptr, nullptr) == 6 && RegCloseKey(0) == 6, "settings: a key nobody made is not found, and a handle nobody gave is refused");
}

void other_tests(Runtime& rt) {
    start(rt);
    void* memory = GlobalAlloc(0x42, 64);
    expect(memory && GlobalLock(memory) == memory && static_cast<u8*>(memory)[63] == 0 && GlobalUnlock(memory) == 0 && last_error() == 0 && failed_with(GlobalLock(&rt) != nullptr, ERROR_INVALID_HANDLE) && HeapValidate(GetProcessHeap(), 0, memory) == 1 && HeapValidate(GetProcessHeap(), 0, &rt) == 0 && HeapValidate(GetProcessHeap(), 0, nullptr) == 1, "memory: movable memory and heap checks");
    const u64 kept = reinterpret_cast<u64>(memory);
    constexpr u32 NOT_OPEN = 1418, NOT_FOUND = 1168;
    *static_cast<u16*>(memory) = 'k';
    expect(failed_with(SetClipboardData(13, kept) != 0, NOT_OPEN) && OpenClipboard(0) == 1 && OpenClipboard(0) == 1 && failed_with(OpenClipboard(GetDesktopWindow()), ERROR_ACCESS_DENIED) && EmptyClipboard() == 1 && SetClipboardData(13, kept) == kept && GetClipboardData(13) == kept && failed_with(GetClipboardData(8) != 0, NOT_FOUND) &&
               failed_with(SetClipboardData(8, 0x1234) != 0, ERROR_INVALID_HANDLE) && CloseClipboard() == 1 && failed_with(CloseClipboard(), NOT_OPEN) && failed_with(SetClipboardData(13, kept) != 0, NOT_OPEN),
           "clipboard: a program can paste what it copied");
    OpenClipboard(0);
    const char* thin_text = reinterpret_cast<const char*>(GetClipboardData(1));
    expect(thin_text && !strcmp(thin_text, "k") && IsClipboardFormatAvailable(1) == 1 && IsClipboardFormatAvailable(2) == 0 && CloseClipboard() == 1, "clipboard: wide text can be pasted as plain text");
    OpenClipboard(0);
    EmptyClipboard();
    expect(!g_world.heap.owns(memory) && GetClipboardData(13) == 0 && CloseClipboard() == 1, "clipboard: emptying it frees what it held");
    u32 size = 0;
    u64 needed = 0;
    expect(HeapQueryInformation(GetProcessHeap(), 0, &size, 4, &needed) == 1 && size == 0 && needed == 4 && failed_with(HeapQueryInformation(GetProcessHeap(), 0, &size, 2, &needed), ERROR_INSUFFICIENT_BUFFER) && OpenProcess(0, 0, GetCurrentProcessId()) == ~0ull && failed_with(OpenProcess(0, 0, 4) != 0, ERROR_INVALID_PARAMETER), "process: this one can be opened, others cannot");
    alignas(4) u8 version[284] = {};
    alignas(4) u8 thin[156] = {};
    *reinterpret_cast<u32*>(version) = 284;
    *reinterpret_cast<u32*>(thin) = 156;
    bool same = true;
    for (u32 major : { 5u, 6u, 10u, 11u })
        for (u32 pack : { 0u, 1u }) {
            *reinterpret_cast<u32*>(version + 4) = *reinterpret_cast<u32*>(thin + 4) = major;
            *reinterpret_cast<u16*>(version + 276) = *reinterpret_cast<u16*>(thin + 148) = static_cast<u16>(pack);
            const u64 mask = 3ull << 3 | 3ull << 15;
            same = same && VerifyVersionInfoW(version, 0x22, mask) == VerifyVersionInfoA(thin, 0x22, mask) && VerifyVersionInfoW(version, 2, mask) == (major <= 10);
        }
    *reinterpret_cast<u32*>(version) = 276;
    expect(same && VerifyVersionInfoW(version, 2, 3ull << 3) == 0 && failed_with(VerifyVersionInfoW(version, 0x20, 3ull << 15), ERROR_INVALID_PARAMETER), "process: the version is the same in both alphabets");
    u64 reader = 0, writer = 0;
    char part[4] = {};
    u32 got = 9, ready = 9, left = 9, n = 0;
    rt.pipe_peek = &io_tests::pipe_peek;
    CreatePipe(&reader, &writer, nullptr, 4096);
    const bool empty = PeekNamedPipe(reader, part, 3, &got, &ready, &left) == 1 && got == 0 && ready == 0 && left == 0;
    char many[1500];
    memset(many, 'p', sizeof(many));
    WriteFile(writer, many, sizeof(many), &n, nullptr);
    expect(empty && PeekNamedPipe(reader, part, 3, &got, &ready, &left) == 1 && got == 3 && !memcmp(part, "ppp", 4) && ready == 1500 && PeekNamedPipe(reader, nullptr, 0, nullptr, &ready, nullptr) == 1 && ready == 1500, "pipes: looking takes nothing and counts everything");
    CloseHandle(writer);
    const bool rest = PeekNamedPipe(reader, nullptr, 0, nullptr, &ready, nullptr) == 1 && ready == 1500;
    ReadFile(reader, many, sizeof(many), &n, nullptr);
    expect(rest && n == 1500 && failed_with(PeekNamedPipe(reader, nullptr, 0, nullptr, &ready, nullptr), ERROR_BROKEN_PIPE) && CloseHandle(reader) == 1 && failed_with(PeekNamedPipe(reader, nullptr, 0, nullptr, nullptr, nullptr), ERROR_INVALID_HANDLE), "pipes: an empty pipe nobody writes to any more is broken");
    rt.pipe_peek = &console_tests::term_peek;
    start(rt);
    expect(MessageBoxW(0, w(u"The text"), w(u"Title"), 0x10) == 1 && g_term.screen == "Title\nThe text\n" && failed_with(MessageBoxW(0, w(u"Sure?"), nullptr, 4), ERROR_NOT_SUPPORTED), "windows: a message is printed, and a question nobody can answer is not answered");
    g_term.screen.clear();
    expect(Beep(440, 1) == 1 && g_term.screen == "\a" && failed_with(Beep(5, 1), ERROR_INVALID_PARAMETER) && PlaySoundA("x.wav", 0, 0) == 0 && ShellExecuteA(0, nullptr, "http://x", nullptr, nullptr, 1) <= 32 && SymInitialize(~0ull, nullptr, 0) == 0, "windows: the bell rings; sound files, links and debug symbols are honestly missing");
    const uptr screen = GetDC(0);
    set_last_error(0);
    expect(screen != 0 && GetDeviceCaps(screen, 12) == 32 && ReleaseDC(0, screen) == 1 && GetDesktopWindow() != 0 && failed_with(FindWindowW(w(u"nothing like it"), nullptr) != 0, 0) && failed_with(GetWindowThreadProcessId(0x1234, nullptr) != 0, 1400) && failed_with(SendMessageW(0x1234, 0, 0, 0) != 0, 1400), "windows: there is a screen without a desktop, and a wrong window is refused");
    set_last_error(0);
    expect(LoadLibraryA("dbghelp.dll") == 0 && last_error() == ERROR_MOD_NOT_FOUND && LoadLibraryA("USER32") != 0 && LoadLibraryA("bcrypt.dll") != 0, "windows: a library that could only fail is not offered to a program that asks");
}

console_tests::Text whole_file(const char* path) {
    char room[4096] = {};
    u32 n = 0;
    const uptr h = CreateFileA(path, 0x80000000u, 3, nullptr, 3, 0, 0);
    if (h == static_cast<uptr>(-1)) return console_tests::Text("<none>");
    (void)ReadFile(h, room, sizeof(room) - 1, &n, nullptr);
    (void)CloseHandle(h);
    return console_tests::Text(room, n);
}

void settings_tests(Runtime& rt) {
    start(rt);
    uptr key = 0;
    const u32 one = 1, two = 2;
    u32 got = 0, size = 4;
    expect(RegCreateKeyExW(0x80000001u, w(u"Software\\Mine"), 0, nullptr, 0, 0xF003F, nullptr, &key, nullptr) == 0 && RegSetValueExW(key, w(u"a"), 0, 4, reinterpret_cast<const u8*>(&one), 4) == 0 && RegFlushKey(key) == 0, "settings: a program keeps a number");
    const console_tests::Text mine = whole_file("C:\\Profile\\settings.reg");
    expect(contains(mine.at, "[HKEY_CURRENT_USER\\Software\\Mine]\r\n\"a\"=dword:00000001"), "settings: and anybody can read it");
    const char more[] = "\r\n[HKEY_CURRENT_USER\\Software\\Other]\r\n\"b\"=dword:00000005\r\n";
    const uptr h = CreateFileA("C:\\Profile\\settings.reg", 0x40000000u, 3, nullptr, 3, 0, 0);
    (void)SetFilePointer(h, 0, nullptr, 2);
    expect(WriteFile(h, more, sizeof(more) - 1, &got, nullptr) == 1 && CloseHandle(h) == 1 && RegSetValueExW(key, w(u"a"), 0, 4, reinterpret_cast<const u8*>(&two), 4) == 0 && RegCloseKey(key) == 0, "settings: another program writes to the same file meanwhile");
    const console_tests::Text both = whole_file("C:\\Profile\\settings.reg");
    expect(contains(both.at, "\"a\"=dword:00000002") && !contains(both.at, "\"a\"=dword:00000001") && contains(both.at, "[HKEY_CURRENT_USER\\Software\\Other]\r\n\"b\"=dword:00000005"), "settings: what both of them wrote is kept");
    expect(RegGetValueW(0x80000001u, w(u"software\\OTHER"), w(u"B"), 0xFFFF, nullptr, &got, &size) == 0 && got == 5 && RegDeleteTreeW(0x80000001u, w(u"Software\\Other")) == 0 && !contains(whole_file("C:\\Profile\\settings.reg").at, "Other"), "settings: the first program sees it and may delete it");
    const auto create = rt.fs_create;
    rt.fs_create = [](const char*, u32, u32, FsInfo*) -> i64 { return -13; };
    size = 4;
    expect(RegCreateKeyExW(0x80000001u, w(u"Software\\Alone"), 0, nullptr, 0, 0xF003F, nullptr, &key, nullptr) == 0 && RegSetValueExW(key, w(u"c"), 0, 4, reinterpret_cast<const u8*>(&two), 4) == 0 && RegCloseKey(key) == 0 && RegGetValueW(0x80000001u, w(u"Software\\Alone"), w(u"c"), 0xFFFF, nullptr, &got, &size) == 0 && got == 2 && !contains(whole_file("C:\\Profile\\settings.reg").at, "Alone"), "settings: where nothing can be written a program keeps its own as long as it runs");
    rt.fs_create = create;
}

void run() {
    static Runtime rt = g_recording;
    rt.clock = &thr::clock;
    rt.write_console = &console_tests::term_write;
    rt.futex_wait = &linux_threads::futex_wait;
    rt.futex_wake = &linux_threads::futex_wake;
    rt.spawn = &io_tests::no_spawn;
    rt.set_teb = &linux_threads::set_teb;
    rt.pipe_make = &io_tests::pipe_make;
    rt.pipe_read = &console_tests::term_read;
    rt.pipe_peek = &console_tests::term_peek;
    rt.pipe_write = &io_tests::pipe_write;
    rt.handle_copy = &io_tests::handle_copy;
    rt.handle_close = &io_tests::handle_close;
    rt.io_wait = &console_tests::term_wait;
    rt.standard_copy = &io_tests::standard_copy;
    rt.fs_open = &mem_fs_open;
    rt.fs_create = &mem_fs_create;
    rt.fs_read = &mem_fs_read;
    rt.fs_write = &mem_fs_write;
    rt.fs_resize = &mem_fs_resize;
    rt.fs_close = &mem_fs_close;
    rt.fs_stat = &mem_fs_stat;
    rt.fs_remove = &mem_fs_remove;
    rt.fs_rename = &mem_fs_rename;
    rt.fs_entry = &mem_fs_entry;
    memory::reset();
    page_tests(rt);
    sheet_tests();
    buffer_tests(rt);
    secret_tests();
    calendar_tests();
    format_tests();
    key_tests(rt);
    place_tests(rt);
    other_tests(rt);
    settings_tests(rt);
    broken_tests::run(rt);
    console::g_console = console::State{};
    fresh(&rt);
    sync::reset();
}

}
