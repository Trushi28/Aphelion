#pragma once
#include <cosmos/types.hpp>

namespace usbkeys {

constexpr u32 REPORT_BYTES = 8;
constexpr u32 KEYS_AT_ONCE = 6;
constexpr u32 MOST_CODES = 48;
constexpr u16 E0 = 0xE000;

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

constexpr u16 code_of(u8 usage) { return usage < CODE_COUNT ? CODES[usage] : 0; }
constexpr bool is_lock(u8 usage) { return usage == 0x39 || usage == 0x47 || usage == 0x53; }

class Keys {
public:
    u32 report(const u8* r, u32 length, u8 (&out)[MOST_CODES]) {
        fresh_ = false;
        if (length < 3) return 0;
        u32 n = 0;
        for (u32 bit = 0; bit < 8; ++bit)
            if ((held_ ^ r[0]) >> bit & 1) put(out, n, HELD_CODES[bit], !(r[0] >> bit & 1));
        held_ = r[0];

        u8 now[KEYS_AT_ONCE] = {};
        for (u32 i = 0; i < KEYS_AT_ONCE && i + 2 < length; ++i) {
            if (r[i + 2] >= 1 && r[i + 2] <= 3) return n;
            if (!in(now, r[i + 2])) now[i] = r[i + 2];
        }
        for (u8 was : down_) {
            if (!was || in(now, was)) continue;
            put(out, n, code_of(was), true);
            if (was == last_) last_ = 0;
        }
        for (u8 key : now) {
            if (!key || in(down_, key)) continue;
            put(out, n, code_of(key), false);
            last_ = code_of(key) && !is_lock(key) ? key : 0;
            fresh_ = last_ != 0;
        }
        for (u32 i = 0; i < KEYS_AT_ONCE; ++i) down_[i] = now[i];
        return n;
    }

    u32 again(u8 (&out)[MOST_CODES]) const {
        u32 n = 0;
        if (last_) put(out, n, code_of(last_), false);
        return n;
    }

    u32 let_go(u8 (&out)[MOST_CODES]) {
        constexpr u8 nothing[REPORT_BYTES] = {};
        return report(nothing, REPORT_BYTES, out);
    }

    bool holding() const { return last_ != 0; }
    bool fresh() const { return fresh_; }

private:
    static bool in(const u8 (&keys)[KEYS_AT_ONCE], u8 key) {
        for (u8 k : keys) if (k == key) return true;
        return false;
    }

    static void put(u8 (&out)[MOST_CODES], u32& n, u16 code, bool up) {
        if (!code) return;
        if (code & E0) out[n++] = 0xE0;
        out[n++] = static_cast<u8>((code & 0x7F) | (up ? 0x80 : 0));
    }

    u8 held_ = 0;
    u8 down_[KEYS_AT_ONCE] = {};
    u8 last_ = 0;
    bool fresh_ = false;
};

}
