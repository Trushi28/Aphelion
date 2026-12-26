#pragma once
#include <cosmos/types.hpp>

namespace crc32 {

constexpr u32 START = 0xFFFFFFFFu;

struct Tables {
    u32 at[8][256];
};

constexpr Tables make_tables() {
    Tables t{};
    for (u32 i = 0; i < 256; ++i) {
        u32 c = i;
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        t.at[0][i] = c;
    }
    for (u32 k = 1; k < 8; ++k)
        for (u32 i = 0; i < 256; ++i) t.at[k][i] = (t.at[k - 1][i] >> 8) ^ t.at[0][t.at[k - 1][i] & 0xFF];
    return t;
}

inline constexpr Tables TABLES = make_tables();

constexpr u32 word(const u8* p) {
    return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8) | (static_cast<u32>(p[2]) << 16) | (static_cast<u32>(p[3]) << 24);
}

constexpr u32 update(u32 state, const u8* p, u64 n) {
    const auto& t = TABLES.at;
    for (; n >= 8; p += 8, n -= 8) {
        const u32 a = state ^ word(p), b = word(p + 4);
        state = t[7][a & 0xFF] ^ t[6][(a >> 8) & 0xFF] ^ t[5][(a >> 16) & 0xFF] ^ t[4][a >> 24] ^
                t[3][b & 0xFF] ^ t[2][(b >> 8) & 0xFF] ^ t[1][(b >> 16) & 0xFF] ^ t[0][b >> 24];
    }
    for (; n; ++p, --n) state = t[0][(state ^ *p) & 0xFF] ^ (state >> 8);
    return state;
}

constexpr u32 of(const u8* p, u64 n) { return update(START, p, n) ^ START; }

}
