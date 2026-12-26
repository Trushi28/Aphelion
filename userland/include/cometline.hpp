#pragma once
#include <cosmos/types.hpp>

namespace cometline {

inline u64 g_line = 0;

constexpr u8 VERSION = 0xC1;
constexpr u32 HEADER = 8;
constexpr u32 MOST_NAME = 32;
constexpr u32 MOST_REQUEST = 256;
constexpr u32 HELLO = 16;
constexpr u32 LETTER = 8;
constexpr u32 MOST_LETTER = 16356;
constexpr u32 CORD_ROOM = 65536;
constexpr u16 NOBODY = 0xFFFF;
constexpr u16 NOT_CARRIED = 0xFFFE;
constexpr u8 POLITE_VISITORS = 1;
constexpr u8 SHUT = 2;
constexpr char OPEN[] = { 'o', 'p', 'e', 'n' };

enum class Ask : u8 { Call = 'c', Answer = 'a', Post = 'p', Find = 'f', Knock = 'k', State = 's' };
enum class Why : u8 { None, Refused, Silent, NoWay, NoNetwork, NoSuchName, PortTaken, TooMany, NoNamers, Broken, Nonsense, NoComet, Recalled };

struct Place {
    u8 ip[4];
    u16 port;

    constexpr u32 number() const { return static_cast<u32>(ip[0]) << 24 | static_cast<u32>(ip[1]) << 16 | static_cast<u32>(ip[2]) << 8 | ip[3]; }
    constexpr bool anywhere() const { return number() == 0; }
    constexpr bool home() const { return ip[0] == 127; }
    constexpr bool operator==(const Place& o) const { return number() == o.number() && port == o.port; }
};

struct Hello {
    Why why;
    Place here;
    Place there;
};

struct Letter {
    u16 length;
    Place place;
};

struct State {
    bool card, cable, address;
    Place here;
};

constexpr u16 two(const u8* b) { return static_cast<u16>(b[0] | b[1] << 8); }

constexpr void put_two(u8* b, u16 v) {
    b[0] = static_cast<u8>(v);
    b[1] = static_cast<u8>(v >> 8);
}

constexpr u32 write_ip(char* out, const Place& p) {
    u32 n = 0;
    for (u32 i = 0; i < 4; ++i) {
        const u8 v = p.ip[i];
        if (i) out[n++] = '.';
        if (v >= 100) out[n++] = static_cast<char>('0' + v / 100);
        if (v >= 10) out[n++] = static_cast<char>('0' + v / 10 % 10);
        out[n++] = static_cast<char>('0' + v % 10);
    }
    return n;
}

constexpr u32 request(u8 (&out)[MOST_REQUEST], Ask ask, u8 flags, const char* name, const char* place, u32 place_length, u16 port, u16 own) {
    if (place_length > MOST_REQUEST - HEADER - MOST_NAME) return 0;
    u32 n = 0;
    for (; name && name[n] && n < MOST_NAME; ++n) out[HEADER + n] = name[n] > ' ' && name[n] < 127 ? static_cast<u8>(name[n]) : static_cast<u8>('_');
    out[0] = VERSION;
    out[1] = static_cast<u8>(ask);
    out[2] = flags;
    out[3] = static_cast<u8>(n);
    put_two(out + 4, port);
    put_two(out + 6, own);
    for (u32 i = 0; i < place_length; ++i) out[HEADER + n + i] = static_cast<u8>(place[i]);
    return HEADER + n + place_length;
}

constexpr u32 request(u8 (&out)[MOST_REQUEST], Ask ask, u8 flags, const char* name, const Place& place, u16 own) {
    char text[16] = {};
    return request(out, ask, flags, name, text, place.anywhere() ? 0 : write_ip(text, place), place.port, own);
}

constexpr Why why_of(u8 code) { return code <= static_cast<u8>(Why::Recalled) ? static_cast<Why>(code) : Why::Broken; }

constexpr Hello read_hello(const u8 (&b)[HELLO]) {
    return { why_of(b[0]), { { b[4], b[5], b[6], b[7] }, two(b + 8) }, { { b[12], b[13], b[14], b[15] }, two(b + 10) } };
}

constexpr Letter read_letter(const u8 (&b)[LETTER]) { return { two(b), { { b[4], b[5], b[6], b[7] }, two(b + 2) } }; }

constexpr void write_letter(u8* out, u16 length, const Place& to) {
    put_two(out, length);
    put_two(out + 2, to.port);
    for (u32 i = 0; i < 4; ++i) out[4 + i] = to.ip[i];
}

constexpr bool read_state(const u8* b, u64 length, State* out) {
    if (length < 11 || b[0] != 0 || b[2] > 32) return false;
    *out = { (b[1] & 1) != 0, (b[1] & 2) != 0, (b[1] & 4) != 0, { { b[3], b[4], b[5], b[6] }, 0 } };
    return true;
}

}
