#pragma once
#include <cosmos/types.hpp>

namespace errands {

constexpr u32 MOST = 12;
constexpr u32 MOST_WORDS = 48;
constexpr u32 LINE_BYTES = 160;

enum class Kind : u8 { Song, Recording, Bring, Knock, Offer };

struct Word {
    bool bad;
    bool made;
    char text[LINE_BYTES];
};

bool begin(Kind kind, const char* folder, u32 count, const char* const* words);
u32 going(Kind kind, char* line, u32 room);
bool take_word(Word* out);
u64 news();

}
