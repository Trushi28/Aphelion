#ifndef GAME_CONSOLE
#define GAME_CONSOLE
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <mmsystem.h>

enum { BLACK, NAVY, GREEN, TEAL, RED, PLUM, OLIVE, SILVER, GRAY, BLUE, LIME, AQUA, CORAL, PINK, YELLOW, WHITE };
#define ON(back, ink) ((WORD)((back) << 4 | (ink)))

enum { BOARD_W = 80, BOARD_H = 25, RATE = 22050, LONGEST = RATE * 2 };

static HANDLE keys, first_screen, screen;
static CHAR_INFO now[BOARD_H][BOARD_W], was[BOARD_H][BOARD_W];
static int wide, high, left, top;

static void put(int x, int y, const char *text, WORD colour) {
    for (; *text; ++text, ++x)
        if (x >= 0 && x < wide && y >= 0 && y < high) {
            now[y][x].Char.UnicodeChar = (unsigned char)*text;
            now[y][x].Attributes = colour;
        }
}

static void middle(int y, const char *text, WORD colour) { put((wide - (int)strlen(text)) / 2, y, text, colour); }

static void show(void) {
    for (int y = 0; y < high; ++y) {
        int from = 0, to = wide - 1;
        while (from < wide && !memcmp(&now[y][from], &was[y][from], sizeof(CHAR_INFO))) ++from;
        if (from == wide) continue;
        while (!memcmp(&now[y][to], &was[y][to], sizeof(CHAR_INFO))) --to;
        COORD size = {BOARD_W, 1}, begin = {(SHORT)from, 0};
        SMALL_RECT at = {(SHORT)(left + from), (SHORT)(top + y), (SHORT)(left + to), (SHORT)(top + y)};
        WriteConsoleOutputW(screen, now[y], size, begin, &at);
        memcpy(was[y], now[y], sizeof(was[y]));
    }
}

static int open_board(int w, int h, const char *title) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    CONSOLE_CURSOR_INFO cursor = {1, FALSE};
    keys = GetStdHandle(STD_INPUT_HANDLE);
    first_screen = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!GetConsoleScreenBufferInfo(first_screen, &info)) {
        printf("%s is played in a console window\n", title);
        return 0;
    }
    left = (info.srWindow.Right - info.srWindow.Left + 1 - w) / 2;
    top = (info.srWindow.Bottom - info.srWindow.Top + 1 - h) / 2;
    if (info.srWindow.Right - info.srWindow.Left + 1 < w || info.srWindow.Bottom - info.srWindow.Top + 1 < h) {
        printf("%s needs a window of %d by %d letters\n", title, w, h);
        return 0;
    }
    screen = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CONSOLE_TEXTMODE_BUFFER, NULL);
    if (screen == INVALID_HANDLE_VALUE) return 0;
    wide = w;
    high = h;
    SetConsoleTitleA(title);
    SetConsoleCursorInfo(screen, &cursor);
    SetConsoleActiveScreenBuffer(screen);
    return 1;
}

static void close_board(void) {
    PlaySoundA(NULL, NULL, 0);
    SetConsoleActiveScreenBuffer(first_screen);
    CloseHandle(screen);
}

/* The next key that went down, or 0 when none waits. */
static int next_key(void) {
    INPUT_RECORD r;
    DWORD n;
    while (PeekConsoleInputW(keys, &r, 1, &n) && n) {
        if (!ReadConsoleInputW(keys, &r, 1, &n) || !n) break;
        if (r.EventType == KEY_EVENT && r.Event.KeyEvent.bKeyDown) return r.Event.KeyEvent.wVirtualKeyCode;
    }
    return 0;
}

static int way_of(int key) {
    switch (key) {
        case VK_UP: case 'W': return 0;
        case VK_RIGHT: case 'D': return 1;
        case VK_DOWN: case 'S': return 2;
        case VK_LEFT: case 'A': return 3;
    }
    return -1;
}

/* From one pitch to another in so many milliseconds. */
typedef struct { int from, to, ms; } Note;

static void play(const Note *notes, int count, int loud) {
    static struct { char riff[4]; DWORD all; char wave[8]; DWORD size; WORD form, channels; DWORD rate, bytes; WORD frame, bits; char data[4]; DWORD length; short at[LONGEST]; } sound[2];
    static int which;
    which ^= 1;
    short *out = sound[which].at;
    int n = 0;
    unsigned turn = 0;
    for (int i = 0; i < count; ++i) {
        const int long_ = RATE * notes[i].ms / 1000;
        for (int k = 0; k < long_ && n < LONGEST; ++k) {
            const int pitch = notes[i].from + (notes[i].to - notes[i].from) * k / long_;
            const int edge = k < long_ - k ? k : long_ - k;
            turn += (unsigned)(65536LL * pitch / RATE);
            const int at = (int)(turn & 65535), up = at < 32768 ? at - 16384 : 49151 - at;
            out[n++] = (short)(pitch ? up * loud / 100 * (edge < 80 ? edge : 80) / 80 / 2 : 0);
        }
    }
    memcpy(sound[which].riff, "RIFF", 4);
    memcpy(sound[which].wave, "WAVEfmt ", 8);
    memcpy(sound[which].data, "data", 4);
    sound[which].size = 16;
    sound[which].form = sound[which].channels = 1;
    sound[which].rate = RATE;
    sound[which].bytes = RATE * 2;
    sound[which].frame = 2;
    sound[which].bits = 16;
    sound[which].length = (DWORD)n * 2;
    sound[which].all = 36 + (DWORD)n * 2;
    PlaySoundA((const char *)&sound[which], NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

#define CARD ON(SILVER, BLACK)
#define PLAY(notes, loud) play(notes, (int)(sizeof(notes) / sizeof(notes[0])), loud)

#endif
