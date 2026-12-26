#include <cosmos/touch.hpp>
#include <cosmos/nsclock.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/i2chid.hpp>
#include <cosmos/input.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/pci.hpp>
#include <cosmos/pmm.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/vmm.hpp>

namespace touch {

namespace {

constexpr u8 FIRST_SOURCE = 0x60;
constexpr u16 INTEL = 0x8086;
constexpr u8 CAP_POWER = 0x01;
constexpr u32 MOST_CAPABILITIES = 48;
constexpr u32 INTEL_RESETS = 0x204;
constexpr u32 INTEL_BYTES = 0x1000;
constexpr u32 PIN_LEVEL = 1u << 16;
constexpr u32 PINS_BYTES = 0x400;
constexpr u32 LIVELY_MS = 4;
constexpr u32 CALM_MS = 10;
constexpr u32 WITHOUT_PIN_MS = 16;
constexpr u64 LIVELY_US = 500000;
constexpr u32 MOST_TROUBLE = 10;
constexpr u32 MOST_STARTS = 4;
constexpr u32 FIRST_REST_MS = 500;

u64 g_hhdm = 0;

volatile u32* map(u64 at, u32 bytes) {
    if (at & 3 || universe::is_ram(at, bytes)) return nullptr;
    const u64 first = at & ~0xFFFull, end = (at + bytes + 0xFFF) & ~0xFFFull;
    if (!constellation::map_range(g_hhdm + first, first, end - first, constellation::WRITABLE | constellation::NO_CACHE | constellation::NO_EXECUTE)) return nullptr;
    return reinterpret_cast<volatile u32*>(g_hhdm + at);
}

struct Port {
    volatile u32* registers = nullptr;
    volatile u32* pin = nullptr;
    bool low = false;

    u32 read(u32 at) const { return registers[at / 4]; }
    void write(u32 at, u32 v) { registers[at / 4] = v; }
    bool has_pin() const { return pin != nullptr; }
    bool calls() const { return ((*pin & PIN_LEVEL) == 0) == low; }
    u64 now_us() const { return nsclock::now() / 1000; }
    void rest_ms(u32 ms) { orbital::sleep_ms(ms); }
};

struct Watch {
    Place place{};
    Port port{};
    dwi2c::Bus<Port> bus{ port };
    i2chid::Pad<dwi2c::Bus<Port>> pad{ bus };
    u8 source = 0;

    const char* reach();
    void run();
};

Watch* g_watch[MOST] = {};
u32 g_count = 0;

const char* wake_pci(u64 at, volatile u32** out) {
    const pci::Address a{ 0, static_cast<u8>(at >> 3), static_cast<u8>(at & 7) };
    if (pci::read16(a, 0) != INTEL) return "its bus controller is not where the firmware says";
    u8 cap = pci::read16(a, 0x06) & 0x10 ? pci::read8(a, 0x34) & 0xFC : 0;
    for (u32 hops = 0; cap && hops < MOST_CAPABILITIES; ++hops, cap = pci::read8(a, static_cast<u8>(cap + 1)) & 0xFC) {
        if (pci::read8(a, cap) != CAP_POWER) continue;
        const u8 state = static_cast<u8>(cap + 4);
        pci::write16(a, state, static_cast<u16>(pci::read16(a, state) & ~3u));
        orbital::sleep_ms(20);
        break;
    }
    pci::write16(a, 0x04, static_cast<u16>(pci::read16(a, 0x04) | 0x0006));
    const u64 base = pci::bar_address(a, 0);
    *out = base ? map(base, INTEL_BYTES) : nullptr;
    if (!*out) return "its bus controller has no registers";
    if ((*out)[dwi2c::TYPE / 4] != dwi2c::IS_DESIGNWARE) {
        (*out)[INTEL_RESETS / 4] = 7;
        orbital::sleep_ms(1);
    }
    return nullptr;
}

const char* Watch::reach() {
    if (place.pci) {
        if (const char* why = wake_pci(place.at, &port.registers)) return why;
    } else if (!port.registers) {
        port.registers = map(place.at, dwi2c::REGISTER_BYTES);
        if (!port.registers) return "its bus controller has no registers";
    }
    if (place.pins && !port.pin) {
        volatile u32* pins = map(place.pins, PINS_BYTES);
        if (pins && pins[place.pin] != 0xFFFFFFFF) port.pin = pins + place.pin;
        port.low = place.low;
    }
    if (!bus.start(place.speed, place.pace)) return "its bus controller does not answer";
    return pad.meet(place.address, place.facts_at);
}

void Watch::run() {
    const auto emit = [this](const hid::Change& c) {
        if (c.event != hid::Event::Key) input::feed_change(c, source);
    };
    u32 rest = FIRST_REST_MS;
    const char* told = nullptr;
    for (u32 start = 0; start < MOST_STARTS; ++start, rest *= 2) {
        if (const char* why = reach()) {
            if (why != told) serial::printf("[touch] %s on I2C: %s\n", place.id, why);
            told = why;
            orbital::sleep_ms(rest);
            continue;
        }
        serial::printf("[touch] %s on I2C, %s: %s\n", place.id, port.has_pin() ? "with its own pin" : "polled", pad.hid().name());
        told = nullptr;
        u64 last = 0;
        u32 trouble = 0, row = 0;
        while (trouble < MOST_TROUBLE) {
            const i2chid::Heard heard = pad.listen(emit);
            if (heard == i2chid::Heard::Report) {
                trouble = 0;
                last = port.now_us();
                if (++row < i2chid::MOST_IN_A_ROW) continue;
            } else if (heard != i2chid::Heard::Nothing) {
                ++trouble;
            }
            row = 0;
            const bool lively = port.now_us() - last < LIVELY_US;
            orbital::sleep_ms(!port.has_pin() ? WITHOUT_PIN_MS : lively ? LIVELY_MS : CALM_MS);
        }
        pad.let_go(emit);
        serial::printf("[touch] %s makes no sense any more; it is started afresh\n", place.id);
        orbital::sleep_ms(rest);
    }
    serial::printf("[touch] %s is given up\n", place.id);
}

}

void init(u64 hhdm) { g_hhdm = hhdm; }

void found(const Place& place) {
    for (u32 i = 0; i < g_count; ++i)
        if (g_watch[i]->place.at == place.at && g_watch[i]->place.address == place.address) return;
    if (g_count == MOST) return;
    void* room = kheap::alloc_zeroed(sizeof(Watch));
    if (!room) return;
    Watch* w = new (room) Watch();
    w->place = place;
    w->source = static_cast<u8>(FIRST_SOURCE + g_count);
    g_watch[g_count++] = w;
    if (!orbital::spawn("touch", [](void* self) { static_cast<Watch*>(self)->run(); }, w)) serial::writeln("[touch] out of memory");
}

}
