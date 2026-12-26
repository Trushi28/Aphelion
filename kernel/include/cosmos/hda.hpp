#pragma once
#include <cosmos/lens.hpp>
#include <cosmos/memobj.hpp>

namespace hda {

constexpr u32 RATE = 48000;
constexpr u32 FRAME_BYTES = 4;
constexpr u32 PERIOD_BYTES = 2048;
constexpr u32 RING_PAGES = 8;
constexpr u32 RING_BYTES = RING_PAGES * 4096;
constexpr u32 PERIODS = RING_BYTES / PERIOD_BYTES;

enum class Side : u8 { Play, Record };

struct Position {
    u64 frames;
    u32 running;
    u32 faults;
};

static_assert(sizeof(Position) == 16);

bool init(u64 hhdm);
bool present(Side side);
const char* status();
u32 codec_vendor();
bool selftest();

lens::Stream* deck(Side side);
memobj::Object* ring(Side side);

}
