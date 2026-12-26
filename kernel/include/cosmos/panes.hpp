#pragma once
#include <cosmos/lens_channel.hpp>
#include <cosmos/types.hpp>

namespace panes {

bool spawn();
bool running();
bool away();
void come_back();
u64 news();
lens::Lens give(lens::Table& to);

}
