#pragma once
#include <cosmos/keymap.hpp>
#include <cosmos/types.hpp>

namespace usbkeys {

constexpr u16 E0 = 0xE000;
constexpr u8 FIRST_HELD = 0xE0;
constexpr u8 MUTE = 0x7F, LOUDER = 0x80, SOFTER = 0x81;
constexpr u16 MEDIA_MUTE = 0xE2, MEDIA_LOUDER = 0xE9, MEDIA_SOFTER = 0xEA;

constexpr u16 CODES[] = {
    0, 0, 0, 0, 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26,
    0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C, 0x02, 0x03,
    0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x1C, 0x01, 0x0E, 0x0F, 0x39, 0x0C, 0x0D, 0x1A,
    0x1B, 0x2B, 0x2B, 0x27, 0x28, 0x29, 0x33, 0x34, 0x35, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40,
    0x41, 0x42, 0x43, 0x44, 0x57, 0x58, E0 | 0x37, 0x46, 0, E0 | 0x52, E0 | 0x47, E0 | 0x49, E0 | 0x53, E0 | 0x4F, E0 | 0x51, E0 | 0x4D,
    E0 | 0x4B, E0 | 0x50, E0 | 0x48, 0x45, E0 | 0x35, 0x37, 0x4A, 0x4E, E0 | 0x1C, 0x4F, 0x50, 0x51, 0x4B, 0x4C, 0x4D, 0x47,
    0x48, 0x49, 0x52, 0x53, 0x56, E0 | 0x5D,
};
constexpr u32 CODE_COUNT = sizeof(CODES) / sizeof(CODES[0]);
constexpr u16 HELD_CODES[8] = {0x1D, 0x2A, 0x38, E0 | 0x5B, E0 | 0x1D, 0x36, E0 | 0x38, E0 | 0x5C};

constexpr bool is_held(u8 usage) { return usage >= FIRST_HELD && usage < FIRST_HELD + 8; }
constexpr u16 code_of(u8 usage) { return is_held(usage) ? HELD_CODES[usage - FIRST_HELD] : usage < CODE_COUNT ? CODES[usage] : 0; }
constexpr bool is_lock(u8 usage) { return usage == 0x39 || usage == 0x47 || usage == 0x53; }

constexpr u8 usage_of(u16 code) {
    for (u32 i = 0; i < 8; ++i) if (HELD_CODES[i] == code) return static_cast<u8>(FIRST_HELD + i);
    for (u32 i = 4; code && i < CODE_COUNT; ++i) if (CODES[i] == code) return static_cast<u8>(i);
    return code == (E0 | 0x20) ? MUTE : code == (E0 | 0x30) ? LOUDER : code == (E0 | 0x2E) ? SOFTER : 0;
}

constexpr u16 media_of(u8 usage) { return usage == MUTE ? MEDIA_MUTE : usage == LOUDER ? MEDIA_LOUDER : usage == SOFTER ? MEDIA_SOFTER : 0; }

class Board {
public:
    bool change(u8 usage, bool down, input::Key* out) {
        fresh_ = false;
        const u16 code = code_of(usage);
        if (!is_held(usage)) {
            if (down) { last_ = code && !is_lock(usage) ? usage : 0; fresh_ = last_ != 0; }
            else if (usage == last_) last_ = 0;
        }
        return send(code, !down, out);
    }

    bool again(input::Key* out) { return last_ && send(code_of(last_), false, out); }

    u8 last() const { return last_; }
    bool holding() const { return last_ != 0; }
    bool fresh() const { return fresh_; }
    u8 lights() const { return static_cast<u8>((decoder_.num_on() ? 1 : 0) | (decoder_.caps_on() ? 2 : 0)); }
    u8 mods() const { return decoder_.mods(); }

private:
    bool send(u16 code, bool up, input::Key* out) {
        if (!code) return false;
        if (code & E0) (void)decoder_.feed(0xE0, out);
        return decoder_.feed(static_cast<u8>((code & 0x7F) | (up ? 0x80 : 0)), out);
    }

    input::Set1Decoder decoder_;
    u8 last_ = 0;
    bool fresh_ = false;
};

class ScanReader {
public:
    bool feed(u8 byte, u8* usage, bool* down) {
        if (skip_) { --skip_; return false; }
        if (byte == 0xE0) { far_ = true; return false; }
        const bool far = far_;
        far_ = false;
        if (byte == 0xE1) { skip_ = 5; return false; }
        if (byte == 0x00 || byte == 0xFF || byte == 0xFA || byte == 0xFE) return false;
        const u8 code = byte & 0x7F;
        if (far && (code == 0x2A || code == 0x36)) return false;
        *usage = usage_of(static_cast<u16>(code | (far ? E0 : 0)));
        *down = !(byte & 0x80);
        return *usage != 0;
    }

private:
    bool far_ = false;
    u8 skip_ = 0;
};

}
