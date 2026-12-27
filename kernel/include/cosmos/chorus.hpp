#pragma once
#include <cosmos/lens_channel.hpp>
#include <cosmos/types.hpp>

namespace chorus {

constexpr u32 NAME_BYTES = 49;
constexpr u32 MOST_VOICES = 24;
constexpr u32 BARS = 24;
constexpr u8 HIGHEST = 8;
constexpr u8 LOUDEST = 10;
constexpr u8 FIRST_LOUDNESS = 7;

enum class Doing : u8 { Singing, Paused, Listening };

struct Voice {
    char name[NAME_BYTES];
    Doing doing;
};

struct State {
    u8 loudness = FIRST_LOUDNESS;
    u8 bar[BARS] = {};
    u32 bars = 0;
    Voice voice[MOST_VOICES] = {};
    u32 voices = 0;

    bool hear(const char* text, u32 length);
};

bool spawn();
bool running();
u32 words(char* out, u32 cap);
u64 news();
void look(State* out);
bool hush();
bool tell(const char* text, u32 bytes);
bool turn(bool up, u8* loudness);
bool set(u8 loudness);
lens::Lens give(lens::Table& to);

}
