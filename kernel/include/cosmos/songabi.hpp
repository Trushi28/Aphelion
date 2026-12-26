#pragma once
#include <cosmos/types.hpp>

namespace songabi {

constexpr u8 VERSION = 1;
constexpr u32 HEADER = 12;
constexpr u32 MAX_NAME = 48;
constexpr u32 MAX_REQUEST = HEADER + MAX_NAME;
constexpr u32 WRITTEN = 0;
constexpr u32 READ = 64;
constexpr u32 OVER = 128;
constexpr u32 DATA = 4096;
constexpr u32 LEAST_FRAMES = 1024;
constexpr u32 LEAST_RATE = 4000;
constexpr u32 MOST_RATE = 192000;
constexpr u32 MOST_CHANNELS = 8;
constexpr u32 MAX_REPLY = 256;

constexpr u8 SING = 1;
constexpr u8 DONE = '.';
constexpr u8 REFUSED = '?';
constexpr u8 LOUDNESS = 'g';
constexpr u8 PAUSE = 'p';
constexpr u8 RESUME = 'r';
constexpr u32 WHOLE = 100;

enum class Form : u8 { U8 = 1, S16, S24, S32, F32 };

constexpr u32 bytes_of(Form f) { return f == Form::U8 ? 1 : f == Form::S16 ? 2 : f == Form::S24 ? 3 : 4; }

struct Shape {
    Form form = Form::S16;
    u8 channels = 2;
    u32 rate = 48000;

    constexpr u32 frame() const { return bytes_of(form) * channels; }
    constexpr bool good() const { return rate >= LEAST_RATE && rate <= MOST_RATE && channels >= 1 && channels <= MOST_CHANNELS; }
};

constexpr u64 memory_bytes(const Shape& s) {
    const u64 frames = s.rate / 4 < LEAST_FRAMES ? LEAST_FRAMES : s.rate / 4;
    return (DATA + frames * s.frame() + 4095) / 4096 * 4096;
}

inline u32 write_request(const Shape& s, const char* name, u8 (&out)[MAX_REQUEST]) {
    const u8 head[HEADER] = { 'S', 'O', 'N', 'G', VERSION, SING, static_cast<u8>(s.form), s.channels, static_cast<u8>(s.rate), static_cast<u8>(s.rate >> 8), static_cast<u8>(s.rate >> 16), static_cast<u8>(s.rate >> 24) };
    u32 n = 0;
    for (u8 b : head) out[n++] = b;
    for (u32 i = 0; name && name[i] && n < MAX_REQUEST; ++i) out[n++] = name[i] >= 0x20 && name[i] < 0x7F ? static_cast<u8>(name[i]) : static_cast<u8>('?');
    return n;
}

}
