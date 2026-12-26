#pragma once
#include <cosmos/types.hpp>

namespace dwi2c {

enum Register : u32 {
    CON = 0x00, TAR = 0x04, DATA = 0x10, SLOW_HIGH = 0x14, SLOW_LOW = 0x18, FAST_HIGH = 0x1C, FAST_LOW = 0x20,
    INTERRUPT_MASK = 0x30, RAW_INTERRUPT = 0x34, CLEAR_ALL = 0x40, ENABLE = 0x6C, STATUS = 0x70,
    HOLD = 0x7C, ABORT_SOURCE = 0x80, ENABLE_STATUS = 0x9C, PARAMETERS = 0xF4, TYPE = 0xFC,
};

constexpr u32 IS_DESIGNWARE = 0x44570140;
constexpr u32 REGISTER_BYTES = 0x100;
constexpr u32 CON_MASTER = 1u << 0;
constexpr u32 CON_SLOW = 1u << 1;
constexpr u32 CON_FAST = 2u << 1;
constexpr u32 CON_RESTART = 1u << 5;
constexpr u32 CON_NO_SLAVE = 1u << 6;
constexpr u32 DATA_READ = 1u << 8;
constexpr u32 DATA_STOP = 1u << 9;
constexpr u32 DATA_RESTART = 1u << 10;
constexpr u32 RAW_ABORT = 1u << 6;
constexpr u32 STATUS_ROOM = 1u << 1;
constexpr u32 STATUS_SENT = 1u << 2;
constexpr u32 STATUS_GOT = 1u << 3;
constexpr u32 STATUS_BUSY = 1u << 5;
constexpr u32 SOURCE_NOBODY = 7;
constexpr u32 FAST_SPEED = 400000;
constexpr u32 PATIENCE_US = 25000;
constexpr u32 BYTE_US = 250;

enum class Fault : u8 { None, Nobody, Refused, Stuck };

inline const char* words(Fault f) {
    switch (f) {
        case Fault::None: return "it answered";
        case Fault::Nobody: return "nobody answers at its address";
        case Fault::Refused: return "it broke off";
        case Fault::Stuck: return "the bus is stuck";
    }
    return "";
}

struct Pace {
    u16 high = 0;
    u16 low = 0;
    u16 hold = 0;
};

template <class Port>
class Bus {
public:
    explicit Bus(Port& port) : port_(port) {}

    Port& port() { return port_; }

    bool start(u32 speed, Pace pace) {
        if (port_.read(TYPE) != IS_DESIGNWARE || !rest()) return false;
        const bool fast = speed >= FAST_SPEED;
        port_.write(INTERRUPT_MASK, 0);
        port_.write(CON, CON_MASTER | CON_NO_SLAVE | CON_RESTART | (fast ? CON_FAST : CON_SLOW));
        if (pace.high && pace.low) {
            port_.write(fast ? FAST_HIGH : SLOW_HIGH, pace.high);
            port_.write(fast ? FAST_LOW : SLOW_LOW, pace.low);
            if (pace.hold) port_.write(HOLD, pace.hold);
        }
        depth_ = (port_.read(PARAMETERS) >> 8 & 0xFF) + 1;
        return true;
    }

    Fault move(u16 address, const u8* out, u32 out_bytes, u8* in, u32 in_bytes) {
        const u32 total = out_bytes + in_bytes;
        if (!total) return Fault::None;
        if (!wait(STATUS, STATUS_BUSY, 0) || !rest()) return Fault::Stuck;
        port_.write(TAR, address & 0x3FF);
        port_.write(ENABLE, 1);
        (void)port_.read(CLEAR_ALL);
        const u64 end = port_.now_us() + PATIENCE_US + static_cast<u64>(total) * BYTE_US;
        u32 sent = 0, got = 0;
        while (sent < total || got < in_bytes) {
            if (port_.read(RAW_INTERRUPT) & RAW_ABORT) return aborted();
            while (sent < total && (sent < out_bytes || sent - out_bytes - got < depth_) && (port_.read(STATUS) & STATUS_ROOM)) {
                u32 word = sent < out_bytes ? out[sent] : DATA_READ;
                if (sent == out_bytes && out_bytes) word |= DATA_RESTART;
                if (++sent == total) word |= DATA_STOP;
                port_.write(DATA, word);
            }
            while (got < in_bytes && (port_.read(STATUS) & STATUS_GOT)) in[got++] = static_cast<u8>(port_.read(DATA));
            if (port_.now_us() > end) return stuck();
        }
        while ((port_.read(STATUS) & (STATUS_SENT | STATUS_BUSY)) != STATUS_SENT) {
            if (port_.read(RAW_INTERRUPT) & RAW_ABORT) return aborted();
            if (port_.now_us() > end) return stuck();
        }
        if (port_.read(RAW_INTERRUPT) & RAW_ABORT) return aborted();
        return rest() ? Fault::None : Fault::Stuck;
    }

private:
    bool wait(u32 at, u32 mask, u32 wanted) {
        const u64 end = port_.now_us() + PATIENCE_US;
        while ((port_.read(at) & mask) != wanted)
            if (port_.now_us() > end) return false;
        return true;
    }

    bool rest() {
        port_.write(ENABLE, 0);
        return wait(ENABLE_STATUS, 1, 0);
    }

    Fault aborted() {
        const u32 source = port_.read(ABORT_SOURCE);
        (void)rest();
        return source & SOURCE_NOBODY ? Fault::Nobody : Fault::Refused;
    }

    Fault stuck() {
        (void)rest();
        return Fault::Stuck;
    }

    Port& port_;
    u32 depth_ = 1;
};

}
