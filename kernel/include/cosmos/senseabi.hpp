#pragma once
#include <cosmos/types.hpp>

namespace senseabi {

enum class Kind : u8 { None, Key, Media, Button, Move, Place, Wheel, Finger, Fingers, Lost };
enum class Tool : u8 { None, Keyboard, Mouse, Touchpad, Touchscreen, Pen, Media, Settings };

constexpr i32 UP = 0;
constexpr i32 DOWN = 1;
constexpr i32 AGAIN = 2;
constexpr i32 TYPED = 3;

constexpr u8 PS2_KEYBOARD = 64;
constexpr u8 PS2_MOUSE = 65;
constexpr u8 SERIAL_LINE = 66;

struct Sense {
    u64 at_ns;
    Kind kind;
    u8 source;
    u16 code;
    i32 a;
    i32 b;
    u16 extra;
    Tool tool;
    u8 held;
};
static_assert(sizeof(Sense) == 24, "a sense is 24 bytes");

}
