#pragma once
#include <cosmos/hid.hpp>

namespace ps2mouse {

constexpr u64 GAP_NS = 200000000;
constexpr u8 PLAIN = 0;
constexpr u8 WHEEL = 3;
constexpr u8 FIVE_BUTTONS = 4;

class Decoder {
public:
    void become(u8 id) { *this = Decoder{}; id_ = id; }
    u8 id() const { return id_; }

    template <class F>
    void feed(u8 byte, u64 now_ns, F&& emit) {
        if (count_ && now_ns - last_ns_ > GAP_NS) count_ = 0;
        last_ns_ = now_ns;
        if (!count_ && !(byte & 0x08)) return;
        packet_[count_++] = byte;
        if (count_ < (id_ == PLAIN ? 3u : 4u)) return;
        count_ = 0;
        const u8 head = packet_[0];
        i32 dx = head & 0x40 ? 0 : static_cast<i32>(packet_[1]) - (head & 0x10 ? 256 : 0);
        i32 dy = head & 0x80 ? 0 : static_cast<i32>(packet_[2]) - (head & 0x20 ? 256 : 0);
        u8 now = head & 7;
        i32 wheel = 0, pan = 0;
        if (id_ == WHEEL) wheel = -static_cast<i32>(static_cast<i8>(packet_[3]));
        if (id_ == FIVE_BUTTONS) {
            const i32 turn = static_cast<i32>(packet_[3] & 0xF) - (packet_[3] & 8 ? 16 : 0);
            if (turn == 2 || turn == -2) pan = turn / 2;
            else wheel = -turn;
            now = static_cast<u8>(now | (packet_[3] >> 1 & 0x18));
        }
        using hid::Change;
        using hid::Event;
        using hid::Role;
        if (dx || dy) emit(Change{Event::Move, Role::Mouse, 0, dx, -dy});
        for (u32 i = 0; i < 5; ++i)
            if ((now ^ down_) >> i & 1) emit(Change{Event::Button, Role::Mouse, static_cast<u16>(i + 1), now >> i & 1, 0});
        down_ = now;
        if (wheel || pan) emit(Change{Event::Wheel, Role::Mouse, 0, wheel * hid::NOTCH, pan * hid::NOTCH});
    }

private:
    u8 id_ = PLAIN;
    u8 packet_[4] = {};
    u32 count_ = 0;
    u8 down_ = 0;
    u64 last_ns_ = 0;
};

}
