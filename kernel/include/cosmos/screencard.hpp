#pragma once
#include <cosmos/glass.hpp>

namespace screencard {

bool find(u64 hhdm);
bool present();
bool start(u32* width, u32* height);
bool hold(const memobj::Object& sheet, u32 width, u32 height);
bool swap(const memobj::Object& sheet, u32 width, u32 height);
bool draw(const glass::Area* areas, u32 count);
bool wants(u32* width, u32* height);
void stop();
void enter_panic();

}
