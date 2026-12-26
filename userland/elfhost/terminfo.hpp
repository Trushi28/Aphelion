#pragma once
#include "abi.hpp"

namespace lx::terminfo {

constexpr char NAME[] = "xterm-256color|the Aphelion console";
constexpr char FOLDER[] = "usr/share/terminfo";
constexpr char SHELF[] = "usr/share/terminfo/x";
constexpr char ENTRY[] = "usr/share/terminfo/x/xterm-256color";

constexpr u32 FLAGS[] = { 1, 4, 14, 25, 28 };
constexpr u32 FLAG_COUNT = 29;

struct Number {
    u32 at;
    u16 value;
};

constexpr Number NUMBERS[] = { { 0, 80 }, { 1, 8 }, { 2, 24 }, { 13, 256 }, { 14, 0x7FFF } };
constexpr u32 NUMBER_COUNT = 15;

struct Capability {
    u32 at;
    const char* text;
};

constexpr Capability CAPABILITIES[] = {
    { 0, "\x1b[Z" },
    { 1, "\a" },
    { 2, "\r" },
    { 3, "\x1b[%i%p1%d;%p2%dr" },
    { 5, "\x1b[H\x1b[2J" },
    { 6, "\x1b[K" },
    { 7, "\x1b[J" },
    { 8, "\x1b[%i%p1%dG" },
    { 10, "\x1b[%i%p1%d;%p2%dH" },
    { 11, "\n" },
    { 12, "\x1b[H" },
    { 13, "\x1b[?25l" },
    { 14, "\b" },
    { 16, "\x1b[?25h" },
    { 17, "\x1b[C" },
    { 19, "\x1b[A" },
    { 21, "\x1b[P" },
    { 22, "\x1b[M" },
    { 25, "\x1b(0" },
    { 27, "\x1b[1m" },
    { 28, "\x1b[?1049h" },
    { 30, "\x1b[2m" },
    { 34, "\x1b[7m" },
    { 35, "\x1b[7m" },
    { 36, "\x1b[4m" },
    { 37, "\x1b[%p1%dX" },
    { 38, "\x1b(B" },
    { 39, "\x1b(B\x1b[m" },
    { 40, "\x1b[?1049l" },
    { 43, "\x1b[27m" },
    { 44, "\x1b[24m" },
    { 49, "\x1b[!p" },
    { 53, "\x1b[L" },
    { 55, "\x7f" },
    { 59, "\x1b[3~" },
    { 61, "\x1bOB" },
    { 66, "\x1bOP" },
    { 67, "\x1b[21~" },
    { 68, "\x1bOQ" },
    { 69, "\x1bOR" },
    { 70, "\x1bOS" },
    { 71, "\x1b[15~" },
    { 72, "\x1b[17~" },
    { 73, "\x1b[18~" },
    { 74, "\x1b[19~" },
    { 75, "\x1b[20~" },
    { 76, "\x1bOH" },
    { 77, "\x1b[2~" },
    { 79, "\x1bOD" },
    { 81, "\x1b[6~" },
    { 82, "\x1b[5~" },
    { 83, "\x1bOC" },
    { 84, "\x1b[1;2B" },
    { 85, "\x1b[1;2A" },
    { 87, "\x1bOA" },
    { 88, "\x1b[?1l" },
    { 89, "\x1b[?1h" },
    { 103, "\x1b" "E" },
    { 105, "\x1b[%p1%dP" },
    { 106, "\x1b[%p1%dM" },
    { 107, "\x1b[%p1%dB" },
    { 108, "\x1b[%p1%d@" },
    { 109, "\x1b[%p1%dS" },
    { 110, "\x1b[%p1%dL" },
    { 111, "\x1b[%p1%dD" },
    { 112, "\x1b[%p1%dC" },
    { 113, "\x1b[%p1%dT" },
    { 114, "\x1b[%p1%dA" },
    { 121, "%p1%c\x1b[%p2%{1}%-%db" },
    { 123, "\x1b[!p" },
    { 126, "\x1b" "8" },
    { 127, "\x1b[%i%p1%dd" },
    { 128, "\x1b" "7" },
    { 129, "\n" },
    { 130, "\x1bM" },
    { 131, "%?%p9%t\x1b(0%e\x1b(B%;\x1b[0%?%p6%t;1%;%?%p5%t;2%;%?%p2%t;4%;%?%p1%p3%|%t;7%;m" },
    { 134, "\t" },
    { 146, "``aaffggiijjkkllmmnnooppqqrrssttuuvvwwxxyyzz{{||}}~~" },
    { 148, "\x1b[Z" },
    { 151, "\x1b[?7h" },
    { 152, "\x1b[?7l" },
    { 164, "\x1bOF" },
    { 165, "\x1bOM" },
    { 191, "\x1b[3;2~" },
    { 194, "\x1b[1;2F" },
    { 199, "\x1b[1;2H" },
    { 200, "\x1b[2;2~" },
    { 201, "\x1b[1;2D" },
    { 204, "\x1b[6;2~" },
    { 206, "\x1b[5;2~" },
    { 210, "\x1b[1;2C" },
    { 216, "\x1b[23~" },
    { 217, "\x1b[24~" },
    { 269, "\x1b[1K" },
    { 293, "\x1b[%i%d;%dR" },
    { 294, "\x1b[6n" },
    { 295, "\x1b[?%[;0123456789]c" },
    { 296, "\x1b[c" },
    { 297, "\x1b[39;49m" },
    { 359, "\x1b[%?%p1%{8}%<%t3%p1%d%e%p1%{16}%<%t9%p1%{8}%-%d%e38;5;%p1%d%;m" },
    { 360, "\x1b[%?%p1%{8}%<%t4%p1%d%e%p1%{16}%<%t10%p1%{8}%-%d%e48;5;%p1%d%;m" },
};
constexpr u32 CAPABILITY_COUNT = 361;

constexpr u32 length_of(const char* text) {
    u32 n = 0;
    while (text[n]) ++n;
    return n;
}

constexpr u32 text_bytes() {
    u32 n = 0;
    for (const Capability& c : CAPABILITIES) n += length_of(c.text) + 1;
    return n;
}

constexpr u32 HEAD = 12;
constexpr u32 PADDING = (sizeof(NAME) + FLAG_COUNT) % 2;
constexpr u32 SIZE = HEAD + sizeof(NAME) + FLAG_COUNT + PADDING + 2 * NUMBER_COUNT + 2 * CAPABILITY_COUNT + text_bytes();

struct Image {
    u8 bytes[SIZE];
};

constexpr Image build() {
    Image out{};
    u32 at = 0;
    auto half = [&](u32 v) {
        out.bytes[at++] = static_cast<u8>(v);
        out.bytes[at++] = static_cast<u8>(v >> 8);
    };
    const u32 head[] = { 0x11A, static_cast<u32>(sizeof(NAME)), FLAG_COUNT, NUMBER_COUNT, CAPABILITY_COUNT, text_bytes() };
    for (u32 v : head) half(v);
    for (char c : NAME) out.bytes[at++] = static_cast<u8>(c);
    for (u32 i : FLAGS) out.bytes[at + i] = 1;
    at += FLAG_COUNT + PADDING;
    for (u32 i = 0, next = 0; i < NUMBER_COUNT; ++i) {
        const bool here = next < sizeof(NUMBERS) / sizeof(NUMBERS[0]) && NUMBERS[next].at == i;
        half(here ? NUMBERS[next++].value : 0xFFFF);
    }
    u32 text = 0;
    for (u32 i = 0, next = 0; i < CAPABILITY_COUNT; ++i) {
        const bool here = CAPABILITIES[next].at == i;
        half(here ? text : 0xFFFF);
        if (here) text += length_of(CAPABILITIES[next++].text) + 1;
    }
    for (const Capability& c : CAPABILITIES) {
        for (const char* p = c.text; *p; ++p) out.bytes[at++] = static_cast<u8>(*p);
        out.bytes[at++] = 0;
    }
    return out;
}

inline constexpr Image IMAGE = build();
static_assert(SIZE <= 4096);

}
