#pragma once
#include <cosmos/dwi2c.hpp>
#include <cosmos/hid.hpp>

namespace i2chid {

constexpr u32 FACTS_BYTES = 30;
constexpr u16 VERSION = 0x0100;
constexpr u32 MOST_INPUT = 1024;
constexpr u32 MOST_SETTING = 64;
constexpr u32 RESET_PATIENCE_MS = 5000;
constexpr u32 LOOK_MS = 10;
constexpr u32 WAKE_MS = 60;
constexpr u32 MOST_IN_A_ROW = 32;
constexpr u16 USUAL_REGISTERS[] = { 0x0001, 0x0020 };

enum Order : u8 { RESET = 1, SET_REPORT = 3, SET_POWER = 8 };
constexpr u8 FEATURE = 3;

struct Facts {
    u16 description_bytes, description_at, input_at, most_input, command_at, data_at, vendor, product;
};

inline u16 word(const u8* b, u32 at) { return static_cast<u16>(b[at] | b[at + 1] << 8); }

inline bool read_facts(const u8* b, Facts* f) {
    if (word(b, 0) != FACTS_BYTES || word(b, 2) != VERSION) return false;
    *f = Facts{ word(b, 4), word(b, 6), word(b, 8), word(b, 10), word(b, 16), word(b, 18), word(b, 20), word(b, 22) };
    return f->description_bytes && f->description_bytes <= hid::MOST_BYTES && f->most_input >= 2 && f->most_input <= MOST_INPUT;
}

enum class Heard : u8 { Nothing, Report, Spoiled, Lost };

template <class Bus>
class Pad {
public:
    explicit Pad(Bus& bus) : bus_(bus) {}

    const hid::Device& hid() const { return hid_; }
    const Facts& facts() const { return facts_; }
    u64 spoiled() const { return spoiled_; }

    const char* meet(u16 address, u16 at) {
        address_ = address;
        if (!learn_facts(at)) return fault_ == dwi2c::Fault::None ? "it does not speak HID over I2C" : dwi2c::words(fault_);
        if (const char* why = wake()) return why;
        const u8 from[] = { static_cast<u8>(facts_.description_at), static_cast<u8>(facts_.description_at >> 8) };
        if (!move(from, sizeof(from), bytes_, facts_.description_bytes)) return "it does not describe itself";
        if (!hid_.learn(bytes_, facts_.description_bytes)) return "there is nothing to point or press with on it";
        return settle() ? nullptr : "it refused its settings";
    }

    const char* wake() {
        if (!order(SET_POWER, 0)) return "it does not wake up";
        bus_.port().rest_ms(WAKE_MS);
        if (!order(RESET, 0)) return "it does not start afresh";
        for (u32 waited = 0; waited < RESET_PATIENCE_MS; waited += LOOK_MS) {
            bus_.port().rest_ms(LOOK_MS);
            if (bus_.port().has_pin() && !bus_.port().calls()) continue;
            if (move(nullptr, 0, bytes_, 2) && word(bytes_, 0) == 0) return nullptr;
        }
        return "it did not come back from starting afresh";
    }

    bool settle() {
        for (u32 i = 0; i < hid_.setting_count(); ++i) {
            u8 setting[MOST_SETTING], id = 0;
            const u32 n = hid_.setting(i, setting, sizeof(setting), &id);
            if (!n || !set_feature(id, setting, n)) return false;
        }
        return true;
    }

    template <class F>
    Heard listen(F&& emit) {
        if (bus_.port().has_pin() && !bus_.port().calls()) return Heard::Nothing;
        if (!move(nullptr, 0, bytes_, facts_.most_input)) return Heard::Lost;
        const u32 length = word(bytes_, 0);
        if (length == 0) return Heard::Nothing;
        if (length <= 2 || length > facts_.most_input) {
            ++spoiled_;
            return Heard::Spoiled;
        }
        hid_.feed(bytes_ + 2, length - 2, emit);
        return Heard::Report;
    }

    template <class F>
    void let_go(F&& emit) { hid_.let_go(emit); }

private:
    bool move(const u8* out, u32 out_bytes, u8* in, u32 in_bytes) {
        fault_ = bus_.move(address_, out, out_bytes, in, in_bytes);
        return fault_ == dwi2c::Fault::None;
    }

    bool learn_facts(u16 at) {
        for (u32 i = 0; i < (at ? 1 : sizeof(USUAL_REGISTERS) / sizeof(USUAL_REGISTERS[0])); ++i) {
            const u16 place = at ? at : USUAL_REGISTERS[i];
            const u8 from[] = { static_cast<u8>(place), static_cast<u8>(place >> 8) };
            if (move(from, sizeof(from), bytes_, FACTS_BYTES) && read_facts(bytes_, &facts_)) return true;
        }
        return false;
    }

    bool order(Order what, u8 how) {
        const u8 out[] = { static_cast<u8>(facts_.command_at), static_cast<u8>(facts_.command_at >> 8), how, what };
        return move(out, sizeof(out), nullptr, 0);
    }

    bool set_feature(u8 id, const u8* report, u32 bytes) {
        u8 out[MOST_SETTING + 9];
        u32 n = 0;
        const auto put = [&](u32 v) { out[n++] = static_cast<u8>(v); };
        put(facts_.command_at);
        put(facts_.command_at >> 8);
        put(FEATURE << 4 | (id < 15 ? id : 15));
        put(SET_REPORT);
        if (id >= 15) put(id);
        put(facts_.data_at);
        put(facts_.data_at >> 8);
        put(bytes + 2);
        put((bytes + 2) >> 8);
        for (u32 i = 0; i < bytes; ++i) put(report[i]);
        return move(out, n, nullptr, 0);
    }

    Bus& bus_;
    hid::Device hid_;
    Facts facts_{};
    dwi2c::Fault fault_ = dwi2c::Fault::None;
    u64 spoiled_ = 0;
    u16 address_ = 0;
    u8 bytes_[hid::MOST_BYTES] = {};
};

}
