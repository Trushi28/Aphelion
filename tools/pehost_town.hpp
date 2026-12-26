#pragma once
#include "../userland/pehost/link.hpp"

bool town_open();
extern const pehost::NetDoor TOWN_DOOR;
constexpr bool in_town(u64 handle) { return handle > 0xFFFF; }
