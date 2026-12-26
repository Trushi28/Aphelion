#include <conio.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

static int failures;
static HANDLE in, out;
static volatile LONG breaks;

static void check(int ok, const char *what) {
    if (!ok) {
        failures++;
        printf("FAIL %s (error %lu)\n", what, GetLastError());
        fflush(stdout);
    }
}

static void ask(const char *what) {
    printf("%s?\n", what);
    fflush(stdout);
}

static BOOL WINAPI on_break(DWORD event) {
    if (event == CTRL_C_EVENT) InterlockedIncrement(&breaks);
    return event == CTRL_C_EVENT;
}

static WORD next_key(INPUT_RECORD *r) {
    DWORD got;
    while (ReadConsoleInputW(in, r, 1, &got) && got == 1)
        if (r->EventType == KEY_EVENT && r->Event.KeyEvent.bKeyDown) return r->Event.KeyEvent.wVirtualKeyCode;
    return 0;
}

static DWORD line(WCHAR *text, DWORD room) {
    DWORD got = 0;
    check(ReadConsoleW(in, text, room - 1, &got, NULL), "a line can be read");
    text[got] = 0;
    return got;
}

int main(void) {
    INPUT_RECORD r;
    WCHAR text[64];
    DWORD mode, wrote;
    CONSOLE_SCREEN_BUFFER_INFO a, b;
    in = GetStdHandle(STD_INPUT_HANDLE);
    out = GetStdHandle(STD_OUTPUT_HANDLE);
    check(GetConsoleMode(in, &mode) && (mode & (ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT)) == (ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT), "input starts as an echoed line");
    check(GetConsoleMode(out, &wrote), "output is a console");
    check(_kbhit() == 0, "no key waits yet");

    ask("letter");
    check(_getch() == 'a', "_getch gives the letter");
    ask("arrow");
    int first = _getch();
    check((first == 0 || first == 0xE0) && _getch() == 72, "_getch gives an arrow as two numbers");
    ask("event");
    check(next_key(&r) == VK_RIGHT && r.Event.KeyEvent.uChar.UnicodeChar == 0 && (r.Event.KeyEvent.dwControlKeyState & ENHANCED_KEY), "an arrow arrives as a key event");
    ask("control");
    check(next_key(&r) == 'B' && r.Event.KeyEvent.uChar.UnicodeChar == 2 && (r.Event.KeyEvent.dwControlKeyState & LEFT_CTRL_PRESSED), "Ctrl+B arrives with its modifier");

    check(SetConsoleMode(in, mode & ~ENABLE_ECHO_INPUT), "echo can be turned off");
    ask("hidden");
    check(line(text, 64) == 8 && wcscmp(text, L"secret\r\n") == 0, "a line without echo arrives whole");
    check(SetConsoleMode(in, mode), "and on again");
    ask("shown");
    check(line(text, 64) == 7 && wcscmp(text, L"caf\u00e9\u20b9\r\n") == 0, "a corrected line arrives as UTF-16");

    printf("  ");
    fflush(stdout);
    check(GetConsoleScreenBufferInfo(out, &a) && a.dwCursorPosition.X == 2 && a.dwSize.X > 20, "the cursor is where the text ended");
    COORD to = { 10, a.dwCursorPosition.Y };
    check(SetConsoleCursorPosition(out, to) && WriteConsoleW(out, L"x\u20b9", 2, &wrote, NULL) && wrote == 2, "text can be put at a place");
    check(GetConsoleScreenBufferInfo(out, &b) && b.dwCursorPosition.X == 12 && b.dwCursorPosition.Y == a.dwCursorPosition.Y, "and the cursor follows");
    check(SetConsoleTextAttribute(out, FOREGROUND_RED | FOREGROUND_INTENSITY) && GetConsoleScreenBufferInfo(out, &b) && b.wAttributes == (FOREGROUND_RED | FOREGROUND_INTENSITY), "a colour is kept");
    printf("red\n");
    fflush(stdout);
    check(SetConsoleTextAttribute(out, a.wAttributes), "and put back");

    check(SetConsoleCtrlHandler(on_break, TRUE), "a handler for Ctrl+C is set");
    ask("break");
    for (int i = 0; i < 500 && breaks == 0; i++) Sleep(10);
    check(breaks == 1, "Ctrl+C calls the handler once");
    check(_kbhit() == 0, "nothing typed is left");
    printf("typing done failures=%d\n", failures);
    return failures ? 1 : 5;
}
