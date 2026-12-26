#pragma once
#include <cosmos/lens_channel.hpp>
#include <cosmos/types.hpp>

namespace comet {

constexpr u32 NAME_BYTES = 33;
constexpr u32 PLACE_BYTES = 49;
constexpr u32 ADDRESS_BYTES = 19;
constexpr u32 MOST_FOLK = 24;

enum class Doing : u8 { Calling, Visited, Waiting, Posting, Asking };
enum class Cable : u8 { NoCard, Out, In };

struct Folk {
    char name[NAME_BYTES];
    char place[PLACE_BYTES];
    Doing doing;
};

struct State {
    Cable cable = Cable::NoCard;
    char address[ADDRESS_BYTES] = {};
    Folk folk[MOST_FOLK] = {};
    u32 count = 0;

    bool hear(const char* text, u32 length);
};

bool spawn();
bool running();
u64 news();
void look(State* out);
bool afresh();
bool recall();
lens::Lens give(lens::Table& to);

}
