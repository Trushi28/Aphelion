#pragma once
#include <cosmos/i2cplace.hpp>

namespace touch {

constexpr u32 MOST = 4;

void init(u64 hhdm);
void found(const Place& place);

}
