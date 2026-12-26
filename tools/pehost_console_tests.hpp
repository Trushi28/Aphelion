#pragma once
#include "pehost_io_tests.hpp"

namespace console_tests {

using namespace pehost;
using namespace pehost::win32;
using console::Record;
using io_tests::failed_with;
using io_tests::fresh;

constexpr u64 KEYS = 77;

struct Text {
    char at[4096] = {};
    u32 length = 0;

    Text() = default;
    Text(const char* s) { add(s, strlen(s)); }
    Text(const void* s, u64 n) { add(s, n); }
    void add(const void* s, u64 n) {
        if (n > sizeof(at) - 1 - length) n = sizeof(at) - 1 - length;
        memcpy(at + length, s, n);
        at[length += static_cast<u32>(n)] = 0;
    }
    void drop(u64 n) {
        length -= static_cast<u32>(n);
        memmove(at, at + n, length);
        at[length] = 0;
    }
    void clear() { length = at[0] = 0; }
    bool operator==(const Text& o) const { return length == o.length && !memcmp(at, o.at, length); }
};

struct Later {
    const char* piece[4] = {};
};

struct Terminal {
    Text keys;
    Text screen;
    Later later;
    u32 next = 0;
    bool gone = false;
    bool answers = true;
    u32 waits = 0;
    console::Shared page{};
} g_term;

i64 term_read(u64 handle, void* buffer, u64 length) {
    if (handle != KEYS) return io_tests::pipe_read(handle, buffer, length);
    if (!g_term.keys.length) return g_term.gone ? 0 : IO_AGAIN;
    const u64 n = (length < g_term.keys.length ? length : g_term.keys.length);
    memcpy(buffer, g_term.keys.at, n);
    g_term.keys.drop(n);
    return static_cast<i64>(n);
}

i64 term_peek(u64 handle, u64 skip, void* buffer, u64 length) {
    if (handle != KEYS) return -8;
    if (skip >= g_term.keys.length) return g_term.gone ? 0 : IO_AGAIN;
    const u64 n = (length < g_term.keys.length - skip ? length : g_term.keys.length - skip);
    memcpy(buffer, g_term.keys.at + skip, n);
    return static_cast<i64>(n);
}

i64 term_write(u32, const void* data, u32 length) {
    g_term.screen.add(data, length);
    if (g_term.answers && length == 4 && !memcmp(data, "\x1b[6n", 4)) g_term.keys.add("\x1b[5;9R", 6);
    return length;
}

i64 term_wait(IoWait* entries, u32 count, u64) {
    ++g_term.waits;
    const char* piece = g_term.next < 4 ? g_term.later.piece[g_term.next++] : nullptr;
    if (!piece) {
        g_term.gone = true;
        return 0;
    }
    g_term.keys.add(piece, strlen(piece));
    if (count) entries[0].got = IO_READABLE;
    return 1;
}

void begin(Later later, const Text& keys) {
    g_term = Terminal{};
    g_term.later = later;
    g_term.keys = keys;
    console::Setup setup{ &g_term.page, KEYS, { true, true, true }, 80, 25, false, false };
    if (!console::begin(setup)) expect(false, "console: it starts");
}

void start(Runtime& rt, Later later = {}, const Text& keys = Text()) {
    fresh(&rt);
    begin(later, keys);
}

u32 g_error = 0;

Text line(u32 cap = 100) {
    char text[2100] = {};
    u32 n = 99;
    const bool good = ReadFile(HANDLE_STDIN, text, cap, &n, nullptr) != 0;
    g_error = last_error();
    return good ? Text(text, n) : Text("<failed>");
}

bool wide(const char16_t* wanted, u32 cap = 100) {
    u16 text[200] = {};
    u32 n = 99;
    u32 length = 0;
    while (wanted[length]) ++length;
    return ReadConsoleW(HANDLE_STDIN, text, cap, &n, nullptr) && n == length && !memcmp(text, wanted, n * 2);
}

u32 mode_of(u64 handle) {
    u32 mode = ~0u;
    GetConsoleMode(handle, &mode);
    return mode;
}

void line_tests(Runtime& rt) {
    start(rt, { "hel", "lo\r", "two\rthree\r" });
    expect(line() == "hello\r\n" && g_term.screen == "hello\n" && line() == "two\r\n" && line() == "three\r\n" && line() == "<failed>" && g_error == 109, "console: a line arrives when Enter is pressed, ends in CR LF and is shown as typed");
    start(rt, {}, "abcdef\r");
    expect(line(4) == "abcd" && line(4) == "ef\r\n", "console: a short read leaves the rest of the line for the next");
    start(rt, {}, "wrong\x7f\x7f\x7f\x7f\x7fright\x1b[A\x1b[3~\x1bOP\r");
    expect(line() == "right\r\n" && g_term.screen == "wrong\b \b\b \b\b \b\b \b\b \bright\n", "console: Backspace rubs out, and arrow and function keys type nothing");
    start(rt, { "throw away", "\x1b", "kept\r" });
    expect(line() == "kept\r\n", "console: Esc alone empties the line");
    start(rt, {}, "\x1a\rnext\r");
    expect(line() == "" && line() == "next\r\n", "console: Ctrl+Z at the start of a line ends the input for one read");
    start(rt, {}, "a\x1a\r");
    expect(line() == "a\x1a\r\n", "console: Ctrl+Z further on is an ordinary character");
    start(rt, {}, "\xc3\xa9\xf0\x9f\x9a\x80\r");
    expect(wide(u"\u00e9\U0001F680\r\n"), "console: wide reads give UTF-16");
    start(rt, {}, "\xf0\x9f\x9a\x80z\r");
    const char16_t HIGH[] = { 0xD83D, 0 }, LOW[] = { 0xDE80, 0 };
    expect(wide(HIGH, 1) && wide(LOW, 1) && wide(u"z\r\n", 9), "console: a pair split by a one unit read is finished by the next");
    start(rt, { "ab\x03" "cd\r" });
    expect(line() == "" && g_error == 995 && g_term.screen == "^C\n" && g_term.page.interrupts == 1, "console: Ctrl+C ends a line read with nothing and says why");
    expect(line() == "abcd\r\n", "console: typing goes on");
    start(rt, { "pass\r" });
    expect(SetConsoleMode(HANDLE_STDIN, 3) == 1 && line() == "pass\r\n" && !g_term.screen.length, "console: without echo a password is not shown");
    Text many;
    for (u32 i = 0; i < 1500; ++i) many.add("x", 1);
    many.add("\r", 1);
    start(rt, {}, many);
    expect(line(2000).length == ttyline::Line::EDIT + 2, "console: a line too long is cut, and still ends");
    Text text;
    start(rt, {}, "one\rtwo\r");
    char c;
    while (msvcrt::_read(0, &c, 1) == 1 && c != '\n') text.add(&c, 1);
    expect(text == "one" && msvcrt::_isatty(0) == 64 && msvcrt::_isatty(1) == 64, "console: the C library sees a terminal and plain line ends");
}

void raw_tests(Runtime& rt) {
    start(rt, { "q" });
    expect(SetConsoleMode(HANDLE_STDIN, 1) == 1 && line() == "q" && !g_term.screen.length, "console: without line input a key arrives at once");
    start(rt, {}, "a\r\x7f\x1b[Ab");
    expect(SetConsoleMode(HANDLE_STDIN, 0) == 1 && line() == "a\r\bb", "console: raw input turns Enter and Backspace into their Windows codes and leaves out arrows");
    start(rt);
    expect(SetConsoleMode(HANDLE_STDIN, console::INPUT_VT) == 1 && (g_term.keys = "\x03\x1b[A", true) && line() == "\x03\x1b[A" && g_term.page.interrupts == 0, "console: with escape sequences asked for, bytes arrive untouched, Ctrl+C too");
    start(rt);
    expect(mode_of(HANDLE_STDIN) == console::INPUT_USUAL && mode_of(HANDLE_STDOUT) == console::OUTPUT_USUAL && failed_with(SetConsoleMode(HANDLE_STDIN, 4), ERROR_INVALID_PARAMETER) && failed_with(SetConsoleMode(HANDLE_STDIN, 0x10000), ERROR_INVALID_PARAMETER) &&
               failed_with(GetConsoleMode(0x100, nullptr), ERROR_INVALID_HANDLE) && failed_with(GetConsoleMode(HANDLE_STDIN, nullptr), ERROR_INVALID_PARAMETER),
           "console: modes are kept, and echo without lines or an unknown bit is refused");
    u64 copy = 0;
    expect(DuplicateHandle(~0ull, HANDLE_STDIN, ~0ull, &copy, 0, 0, 2) == 1 && GetFileType(copy) == 2 && mode_of(copy) == console::INPUT_USUAL && GetFileType(HANDLE_STDOUT) == 2 && CloseHandle(copy) == 1, "console: a copy of the handle is the same console");
}

void event_tests(Runtime& rt) {
    Record r[8] = {};
    u32 n = 0;
    start(rt, {}, "aA\x1b[1;5C\x18");
    expect(GetNumberOfConsoleInputEvents(HANDLE_STDIN, &n) == 1 && n == 8 && PeekConsoleInputW(HANDLE_STDIN, r, 1, &n) == 1 && n == 1 && r[0].vk == 'A' && g_term.keys.length == 9, "console: peeking takes nothing");
    expect(ReadConsoleInputW(HANDLE_STDIN, r, 1, &n) == 1 && n == 1 && r[0].type == 1 && r[0].down == 1 && r[0].vk == 'A' && r[0].unit == 'a' && r[0].scan == 30 && r[0].control == 0 && GetNumberOfConsoleInputEvents(HANDLE_STDIN, &n) == 1 && n == 7,
           "console: a key goes down first");
    expect(ReadConsoleInputW(HANDLE_STDIN, r, 8, &n) == 1 && n == 7 && r[0].down == 0 && r[0].unit == 'a' && r[1].vk == 'A' && r[1].unit == 'A' && r[1].control == console::SHIFT && r[3].vk == 0x27 && r[3].unit == 0 && r[3].control == (console::LEFT_CTRL | console::ENHANCED) &&
               r[5].vk == 'X' && r[5].unit == 0x18 && r[5].control == console::LEFT_CTRL,
           "console: then up, with Shift, Ctrl and arrows named");
    start(rt, { "\r" });
    expect(PeekConsoleInputW(HANDLE_STDIN, r, 8, &n) == 1 && n == 0 && ReadConsoleInputW(HANDLE_STDIN, r, 8, &n) == 1 && n == 2 && r[0].vk == 0x0D && r[0].unit == '\r', "console: reading events waits for one, peeking does not");
    start(rt, {}, "\xf0\x9f\x9a\x80");
    expect(ReadConsoleInputW(HANDLE_STDIN, r, 3, &n) == 1 && n == 3 && r[0].unit == 0xD83D && r[2].unit == 0xDE80 && ReadConsoleInputW(HANDLE_STDIN, r, 3, &n) == 1 && n == 1 && r[0].unit == 0xDE80 && r[0].down == 0, "console: a character beyond 16 bits is two keys");
    start(rt, {}, "junk");
    expect(WaitForSingleObject(HANDLE_STDIN, 0) == WAIT_OBJECT_0 && FlushConsoleInputBuffer(HANDLE_STDIN) == 1 && !g_term.keys.length && WaitForSingleObject(HANDLE_STDIN, 0) == WAIT_TIMEOUT, "console: the keyboard can be waited for and emptied");
    start(rt, {}, "g\x1b[A\x1bOP\x03\xc3\xa9");
    expect(msvcrt::_kbhit() == 1 && msvcrt::_getch() == 'g' && msvcrt::_getch() == 0xE0 && msvcrt::_kbhit() == 1 && msvcrt::_getch() == 72 && msvcrt::_getch() == 0 && msvcrt::_getch() == 59 && msvcrt::_getch() == 3 && msvcrt::_getwch() == 0xE9 && msvcrt::_kbhit() == 0 &&
               mode_of(HANDLE_STDIN) == console::INPUT_USUAL,
           "console: _getch gives arrows and function keys in two parts, and leaves the mode alone");
}

void screen_tests(Runtime& rt) {
    console::ScreenInfo info{};
    u32 n = 0;
    start(rt, {}, "typed\x1b[Aahead");
    expect(GetConsoleScreenBufferInfo(HANDLE_STDOUT, &info) == 1 && info.cursor.x == 8 && info.cursor.y == 4 && info.size.x == 80 && info.size.y == 25 && info.right == 79 && info.bottom == 24 && info.attributes == 7 && !g_term.keys.length, "console: the screen's size and cursor");
    expect(SetConsoleMode(HANDLE_STDIN, console::INPUT_VT) == 1 && line() == "typed\x1b[Aahead", "console: what was typed before the answer is not lost");
    start(rt);
    g_term.answers = false;
    expect(failed_with(GetConsoleScreenBufferInfo(HANDLE_STDOUT, &info), ERROR_TIMEOUT), "console: a terminal that does not answer is reported");
    start(rt);
    expect(SetConsoleCursorPosition(HANDLE_STDOUT, { 3, 4 }) == 1 && g_term.screen == "\x1b[5;4H" && failed_with(SetConsoleCursorPosition(HANDLE_STDOUT, { 80, 0 }), ERROR_INVALID_PARAMETER) && failed_with(SetConsoleCursorPosition(HANDLE_STDOUT, { 0, -1 }), ERROR_INVALID_PARAMETER), "console: the cursor moves inside the screen only");
    g_term.screen.clear();
    expect(SetConsoleTextAttribute(HANDLE_STDOUT, 0x1C) == 1 && g_term.screen == "\x1b[0;91;44m" && SetConsoleTextAttribute(HANDLE_STDOUT, 7) == 1 && g_term.screen == "\x1b[0;91;44m\x1b[0m", "console: colours");
    g_term.screen.clear();
    expect(FillConsoleOutputCharacterA(HANDLE_STDOUT, ' ', 80 * 25, { 78, 24 }, &n) == 1 && n == 2 && g_term.screen == "\x1b" "7\x1b[25;79H  \x1b" "8", "console: filling stops at the end of the screen");
    console::CursorInfo cursor{ 25, 0 };
    expect(SetConsoleCursorInfo(HANDLE_STDOUT, &cursor) == 1 && GetConsoleCursorInfo(HANDLE_STDOUT, &cursor) == 1 && cursor.visible == 0 && failed_with(SetConsoleCursorPosition(HANDLE_STDIN, { 0, 0 }), ERROR_INVALID_HANDLE), "console: the cursor hides, and the keyboard has no cursor");
}

Text g_called;
i32 PEHOST_WINAPI first(u32 event) { g_called.add(event ? "1b" : "10", 2); return 0; }
i32 PEHOST_WINAPI second(u32) { g_called.add("2", 1); return 1; }
i32 PEHOST_WINAPI third(u32) { g_called.add("3", 1); return 0; }
u32 g_code;
void note_exit(u32 code) { g_code = code; }
bool cannot_spawn(void (*)(u64), u64, u8*) { return false; }

void interrupt_tests(Runtime& rt) {
    start(rt, {}, "early");
    console::attend();
    IoWait entry{};
    u64 patience = sync::FOREVER;
    expect(!console::watched(&entry, &patience) && patience == console::SLICE_MS && g_term.keys == "early", "console: watching takes no keys, and does not spin on keys nobody reads");
    g_term.keys.add("x\x03y", 3);
    rt.exit_process = &note_exit;
    rt.spawn = &cannot_spawn;
    g_code = 0;
    console::attend();
    expect(g_code == console::INTERRUPTED_EXIT && g_term.keys == "y" && g_term.page.interrupts == 1, "console: Ctrl+C ends a program that is not reading, even when no thread can be made");
    expect(SetConsoleMode(HANDLE_STDIN, 0) == 1 && line() == "earlyx" "y", "console: and the keys around it stay");
    g_code = 0;
    SetConsoleCtrlHandler(nullptr, 1);
    SetConsoleMode(HANDLE_STDIN, console::INPUT_USUAL);
    g_term.keys = "\x03";
    console::attend();
    expect(g_code == 0 && !g_term.keys.length && console::ignores_interrupts(), "console: a program may ignore it");
    SetConsoleCtrlHandler(nullptr, 0);
    expect(GenerateConsoleCtrlEvent(0, 0) == 1, "console: a program may ask for it");
    console::attend();
    expect(g_code == console::INTERRUPTED_EXIT, "console: and gets it");

    SetConsoleCtrlHandler(reinterpret_cast<void*>(&first), 1);
    SetConsoleCtrlHandler(reinterpret_cast<void*>(&second), 1);
    SetConsoleCtrlHandler(reinterpret_cast<void*>(&third), 1);
    g_called.clear();
    g_code = 0;
    console::control_main(nullptr);
    const bool stopped = g_called == "32" && g_code == 0;
    SetConsoleCtrlHandler(reinterpret_cast<void*>(&second), 0);
    g_called.clear();
    console::control_main(nullptr);
    expect(stopped && g_called == "310" && g_code == console::INTERRUPTED_EXIT, "console: handlers are asked newest first until one says yes");
    SetConsoleCtrlHandler(reinterpret_cast<void*>(&first), 0);
    SetConsoleCtrlHandler(reinterpret_cast<void*>(&third), 0);
    rt.spawn = &io_tests::no_spawn;
}

void random_tests(Runtime& rt) {
    u32 state = 5;
    auto rng = [&] {
        state ^= state << 13;
        state ^= state >> 17;
        return state ^= state << 5;
    };
    const char* const pieces[] = { "\x1b", "[", "O", "A", "~", ";", "1", "5", "\x03", "\xc3\xa9", "\xf0\x9f", "\x7f", "\r", "z", "\xff", "\x1b[6n", "R", "\x1b[1;2H", "\x01" };
    bool good = true;
    fresh(&rt);
    for (u32 round = 0; round < 3000 && good; ++round) {
        Text keys;
        for (u32 i = rng() % 200; i; --i) {
            const char byte = static_cast<char>(rng());
            const char* piece = pieces[rng() % (sizeof(pieces) / sizeof(pieces[0]))];
            if (rng() % 4) keys.add(piece, strlen(piece));
            else keys.add(&byte, 1);
        }
        for (u32 at = 0; at < keys.length && good;) {
            const console::Key k = console::decode(reinterpret_cast<const u8*>(keys.at) + at, static_cast<u32>(keys.length - at));
            good = k.bytes >= 1 && k.bytes <= keys.length - at;
            at += k.bytes;
        }
        begin({}, keys);
        SetConsoleMode(HANDLE_STDIN, rng() % 2 ? 0 : console::INPUT_USUAL);
        u32 total = 0;
        GetNumberOfConsoleInputEvents(HANDLE_STDIN, &total);
        const u32 taken_before = total;
        u32 seen = 0;
        while (total && good) {
            Record peeked[5] = {}, got[5] = {};
            u32 a = 0, b = 0;
            const u32 want = 1 + rng() % 5;
            PeekConsoleInputW(HANDLE_STDIN, peeked, want, &a);
            ReadConsoleInputW(HANDLE_STDIN, got, want, &b);
            seen += b;
            good = a == b && b && !memcmp(peeked, got, sizeof(got));
            GetNumberOfConsoleInputEvents(HANDLE_STDIN, &total);
        }
        good = good && seen >= taken_before;
    }
    expect(good, "console: any bytes decode, and what is peeked at is what is read");
}

void run() {
    static Runtime rt = g_recording;
    rt.clock = &thr::clock;
    rt.write_console = &term_write;
    rt.futex_wait = &linux_threads::futex_wait;
    rt.futex_wake = &linux_threads::futex_wake;
    rt.spawn = &io_tests::no_spawn;
    rt.set_teb = &linux_threads::set_teb;
    rt.pipe_make = &io_tests::pipe_make;
    rt.pipe_read = &term_read;
    rt.pipe_peek = &term_peek;
    rt.pipe_write = &io_tests::pipe_write;
    rt.handle_copy = &io_tests::handle_copy;
    rt.handle_close = &io_tests::handle_close;
    rt.io_wait = &term_wait;
    rt.standard_copy = &io_tests::standard_copy;
    memory::reset();
    line_tests(rt);
    raw_tests(rt);
    event_tests(rt);
    screen_tests(rt);
    random_tests(rt);
    interrupt_tests(rt);
    console::g_console = console::State{};
    fresh(&rt);
    sync::reset();
    g_runtime = &g_recording;
}

}
