#pragma once
#include <cosmos/types.hpp>

namespace pehost::digest {

enum class Kind : u8 { Md4, Md5, Sha1, Sha256 };

constexpr u32 BLOCK = 64;
constexpr u32 LONGEST = 32;

constexpr u32 bytes_of(Kind k) { return k == Kind::Sha1 ? 20 : k == Kind::Sha256 ? 32 : 16; }

struct Hash {
    Kind kind;
    u32 state[8];
    u64 total;
    u8 held[BLOCK];
};

inline u32 turn(u32 v, u32 n) { return v << n | v >> (32 - n); }
inline u32 little(const u8* p) { return p[0] | static_cast<u32>(p[1]) << 8 | static_cast<u32>(p[2]) << 16 | static_cast<u32>(p[3]) << 24; }
inline u32 big(const u8* p) { return __builtin_bswap32(little(p)); }

constexpr u32 START[] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
constexpr u32 START_256[] = { 0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A, 0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19 };
constexpr u32 SINES[] = {
    0xD76AA478, 0xE8C7B756, 0x242070DB, 0xC1BDCEEE, 0xF57C0FAF, 0x4787C62A, 0xA8304613, 0xFD469501, 0x698098D8, 0x8B44F7AF, 0xFFFF5BB1, 0x895CD7BE, 0x6B901122, 0xFD987193, 0xA679438E, 0x49B40821,
    0xF61E2562, 0xC040B340, 0x265E5A51, 0xE9B6C7AA, 0xD62F105D, 0x02441453, 0xD8A1E681, 0xE7D3FBC8, 0x21E1CDE6, 0xC33707D6, 0xF4D50D87, 0x455A14ED, 0xA9E3E905, 0xFCEFA3F8, 0x676F02D9, 0x8D2A4C8A,
    0xFFFA3942, 0x8771F681, 0x6D9D6122, 0xFDE5380C, 0xA4BEEA44, 0x4BDECFA9, 0xF6BB4B60, 0xBEBFBC70, 0x289B7EC6, 0xEAA127FA, 0xD4EF3085, 0x04881D05, 0xD9D4D039, 0xE6DB99E5, 0x1FA27CF8, 0xC4AC5665,
    0xF4292244, 0x432AFF97, 0xAB9423A7, 0xFC93A039, 0x655B59C3, 0x8F0CCC92, 0xFFEFF47D, 0x85845DD1, 0x6FA87E4F, 0xFE2CE6E0, 0xA3014314, 0x4E0811A1, 0xF7537E82, 0xBD3AF235, 0x2AD7D2BB, 0xEB86D391,
};
constexpr u32 ROOTS[] = {
    0x428A2F98, 0x71374491, 0xB5C0FBCF, 0xE9B5DBA5, 0x3956C25B, 0x59F111F1, 0x923F82A4, 0xAB1C5ED5, 0xD807AA98, 0x12835B01, 0x243185BE, 0x550C7DC3, 0x72BE5D74, 0x80DEB1FE, 0x9BDC06A7, 0xC19BF174,
    0xE49B69C1, 0xEFBE4786, 0x0FC19DC6, 0x240CA1CC, 0x2DE92C6F, 0x4A7484AA, 0x5CB0A9DC, 0x76F988DA, 0x983E5152, 0xA831C66D, 0xB00327C8, 0xBF597FC7, 0xC6E00BF3, 0xD5A79147, 0x06CA6351, 0x14292967,
    0x27B70A85, 0x2E1B2138, 0x4D2C6DFC, 0x53380D13, 0x650A7354, 0x766A0ABB, 0x81C2C92E, 0x92722C85, 0xA2BFE8A1, 0xA81A664B, 0xC24B8B70, 0xC76C51A3, 0xD192E819, 0xD6990624, 0xF40E3585, 0x106AA070,
    0x19A4C116, 0x1E376C08, 0x2748774C, 0x34B0BCB5, 0x391C0CB3, 0x4ED8AA4A, 0x5B9CCA4F, 0x682E6FF3, 0x748F82EE, 0x78A5636F, 0x84C87814, 0x8CC70208, 0x90BEFFFA, 0xA4506CEB, 0xBEF9A3F7, 0xC67178F2,
};

inline void begin(Hash& h, Kind kind) {
    h.kind = kind;
    h.total = 0;
    for (u32 i = 0; i < 8; ++i) h.state[i] = kind == Kind::Sha256 ? START_256[i] : i < 5 ? START[i] : 0;
}

inline void md4_block(u32* s, const u8* p) {
    constexpr u8 TURNS[3][4] = { { 3, 7, 11, 19 }, { 3, 5, 9, 13 }, { 3, 9, 11, 15 } };
    constexpr u8 REVERSED[16] = { 0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15 };
    u32 v[4] = { s[0], s[1], s[2], s[3] };
    for (u32 i = 0; i < 48; ++i) {
        const u32 at = i % 16;
        const u32 word = i < 16 ? at : i < 32 ? at / 4 + at % 4 * 4 : REVERSED[at];
        const u32 b = v[1], c = v[2], d = v[3];
        const u32 mixed = i < 16 ? (b & c) | (~b & d) : i < 32 ? ((b & c) | (b & d) | (c & d)) + 0x5A827999u : (b ^ c ^ d) + 0x6ED9EBA1u;
        const u32 next = turn(v[0] + mixed + little(p + word * 4), TURNS[i / 16][i % 4]);
        v[0] = d;
        v[3] = c;
        v[2] = b;
        v[1] = next;
    }
    for (u32 i = 0; i < 4; ++i) s[i] += v[i];
}

inline void md5_block(u32* s, const u8* p) {
    constexpr u8 TURNS[4][4] = { { 7, 12, 17, 22 }, { 5, 9, 14, 20 }, { 4, 11, 16, 23 }, { 6, 10, 15, 21 } };
    u32 a = s[0], b = s[1], c = s[2], d = s[3];
    for (u32 i = 0; i < 64; ++i) {
        const u32 word = i < 16 ? i : i < 32 ? (5 * i + 1) % 16 : i < 48 ? (3 * i + 5) % 16 : 7 * i % 16;
        const u32 mixed = i < 16 ? (b & c) | (~b & d) : i < 32 ? (d & b) | (~d & c) : i < 48 ? b ^ c ^ d : c ^ (b | ~d);
        const u32 next = b + turn(a + mixed + SINES[i] + little(p + word * 4), TURNS[i / 16][i % 4]);
        a = d;
        d = c;
        c = b;
        b = next;
    }
    s[0] += a;
    s[1] += b;
    s[2] += c;
    s[3] += d;
}

inline void sha1_block(u32* s, const u8* p) {
    u32 w[80];
    for (u32 i = 0; i < 80; ++i) w[i] = i < 16 ? big(p + i * 4) : turn(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    u32 a = s[0], b = s[1], c = s[2], d = s[3], e = s[4];
    for (u32 i = 0; i < 80; ++i) {
        const u32 mixed = i < 20 ? ((b & c) | (~b & d)) + 0x5A827999u : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1u : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDCu : (b ^ c ^ d) + 0xCA62C1D6u;
        const u32 next = turn(a, 5) + mixed + e + w[i];
        e = d;
        d = c;
        c = turn(b, 30);
        b = a;
        a = next;
    }
    const u32 v[5] = { a, b, c, d, e };
    for (u32 i = 0; i < 5; ++i) s[i] += v[i];
}

inline void sha256_block(u32* s, const u8* p) {
    auto right = [](u32 v, u32 n) { return v >> n | v << (32 - n); };
    u32 w[64];
    for (u32 i = 0; i < 64; ++i) {
        if (i < 16) {
            w[i] = big(p + i * 4);
            continue;
        }
        const u32 x = w[i - 15], y = w[i - 2];
        w[i] = w[i - 16] + (right(x, 7) ^ right(x, 18) ^ x >> 3) + w[i - 7] + (right(y, 17) ^ right(y, 19) ^ y >> 10);
    }
    u32 v[8];
    for (u32 i = 0; i < 8; ++i) v[i] = s[i];
    for (u32 i = 0; i < 64; ++i) {
        const u32 one = v[7] + (right(v[4], 6) ^ right(v[4], 11) ^ right(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + ROOTS[i] + w[i];
        const u32 two = (right(v[0], 2) ^ right(v[0], 13) ^ right(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        for (u32 k = 7; k; --k) v[k] = v[k - 1];
        v[4] += one;
        v[0] = one + two;
    }
    for (u32 i = 0; i < 8; ++i) s[i] += v[i];
}

inline void block(Hash& h, const u8* p) {
    switch (h.kind) {
        case Kind::Md4: md4_block(h.state, p); break;
        case Kind::Md5: md5_block(h.state, p); break;
        case Kind::Sha1: sha1_block(h.state, p); break;
        case Kind::Sha256: sha256_block(h.state, p); break;
    }
}

inline void add(Hash& h, const u8* data, u64 bytes) {
    u32 have = static_cast<u32>(h.total % BLOCK);
    h.total += bytes;
    for (u64 i = 0; i < bytes; ++i) {
        h.held[have++] = data[i];
        if (have < BLOCK) continue;
        block(h, h.held);
        have = 0;
    }
}

inline void finish(Hash& h, u8* out) {
    const u64 bits = h.total * 8;
    const u8 mark = 0x80, zero = 0;
    add(h, &mark, 1);
    while (h.total % BLOCK != 56) add(h, &zero, 1);
    const bool reversed = h.kind == Kind::Sha1 || h.kind == Kind::Sha256;
    u8 length[8];
    for (u32 i = 0; i < 8; ++i) length[i] = static_cast<u8>(bits >> (reversed ? 56 - 8 * i : 8 * i));
    add(h, length, 8);
    for (u32 i = 0; i < bytes_of(h.kind); ++i) out[i] = static_cast<u8>(h.state[i / 4] >> (reversed ? 24 - 8 * (i % 4) : 8 * (i % 4)));
}

}
