#pragma once
#include <cosmos/lens_channel.hpp>
#include <cosmos/types.hpp>

namespace halo {

bool spawn();
bool here();
bool running();
bool in_sight();

struct Ear {
    u32 sound = ~0u;
    u64 moons = 0;
    u64 song = 0;
    u64 song_at = 0;
    u64 between = 0;
    u64 said = 0;
    u64 stop = 0;
    bool away = false;
};

struct Stage {
    bool (*show)(void* ctx, const char* what);
    void* ctx;
};

void attend(lens::Table& table, lens::Lens line, Ear& ear, const Stage& stage);
bool ask_to_stop(lens::Table& table, lens::Lens line, Ear& ear);

}
