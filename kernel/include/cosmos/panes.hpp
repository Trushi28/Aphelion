#pragma once
#include <cosmos/lens_channel.hpp>
#include <cosmos/types.hpp>

namespace panes {

bool spawn();
bool possible();
bool running();
bool away();
void go_away();
void come_back();
u64 news();
lens::Lens give(lens::Table& to);
lens::Lens give_crown(lens::Table& to);

}
