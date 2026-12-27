#pragma once
#include <cosmos/framebuffer.hpp>
#include <cosmos/lens.hpp>
#include <cosmos/memobj.hpp>

namespace glass {

constexpr u32 MOST_SIDE = 8192;
constexpr u32 MOST_AREAS = 64;

struct Facts {
    u32 width;
    u32 height;
    u32 stride;
    u32 kind;
    u64 shown;
    u64 areas;
};
static_assert(sizeof(Facts) == 32);

struct Area {
    u16 x, y, width, height;
};
static_assert(sizeof(Area) == 8);

constexpr u32 KIND_PLAIN = 1;
constexpr u32 KIND_CARD = 2;

void init(const fb::Info& info, u64 hhdm);
bool present();

lens::Stream* pane();
lens::Stream* senses();
memobj::Object* hang();
void take_down();
memobj::Object* follow();
bool selftest();
void enter_panic();

}
