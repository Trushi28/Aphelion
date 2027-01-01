#include <cosmos/keyboard.hpp>
#include <cosmos/input.hpp>
#include <cosmos/idt.hpp>
#include <cosmos/apic.hpp>
#include <cosmos/cpu.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/nsclock.hpp>
#include <cosmos/ps2mouse.hpp>
#include <cosmos/orbital.hpp>

namespace keyboard {

namespace {

constexpr u16 PORT_DATA = 0x60;
constexpr u16 PORT_STATUS_CMD = 0x64;

constexpr u8 ST_OUTPUT_FULL = 0x01;
constexpr u8 ST_INPUT_FULL = 0x02;
constexpr u8 ST_AUX = 0x20;
constexpr u8 ST_ERRORS = 0xC0;

constexpr u32 SPINS = 200000;
constexpr u32 FLUSH_LIMIT = 256;
constexpr u32 DRAIN_LIMIT = 32;
constexpr u32 MOUSE_ANSWERS = 8;
constexpr u8 MOUSE_OK = 0xFA;
constexpr u8 MOUSE_ID = 0xF2;
constexpr u8 MOUSE_RATE = 0xF3;
constexpr u8 MOUSE_ON = 0xF4;
constexpr u8 MOUSE_PLAIN = 0xF6;
constexpr u32 LOOK_MS = 8;
constexpr u32 TRUSTING_LOOK_MS = 250;
constexpr u64 ENOUGH_BYTES = 8;

Status g_status = Status::NotStarted;
bool g_irq_routed = false;
u64 g_irq_count = 0;
u64 g_polled = 0;
u64 g_brought = 0;
u8 g_config = 0;
cpu::Spinlock g_lock;
ps2mouse::Decoder g_mouse;
bool g_mouse_here = false;

bool wait_input_clear() {
    for (u32 i = 0; i < SPINS; ++i) {
        if (!(cpu::in8(PORT_STATUS_CMD) & ST_INPUT_FULL)) return true;
        cpu::io_wait();
    }
    return false;
}

bool wait_output_full() {
    for (u32 i = 0; i < SPINS; ++i) {
        if (cpu::in8(PORT_STATUS_CMD) & ST_OUTPUT_FULL) return true;
        cpu::io_wait();
    }
    return false;
}

bool controller_cmd(u8 cmd) {
    if (!wait_input_clear()) return false;
    cpu::out8(PORT_STATUS_CMD, cmd);
    return true;
}

bool controller_data(u8 data) {
    if (!wait_input_clear()) return false;
    cpu::out8(PORT_DATA, data);
    return true;
}

void flush_output() {
    for (u32 i = 0; i < FLUSH_LIMIT; ++i) {
        if (!(cpu::in8(PORT_STATUS_CMD) & ST_OUTPUT_FULL)) return;
        cpu::in8(PORT_DATA);
        cpu::io_wait();
    }
}

u32 drain_locked(bool from_poll) {
    u32 n = 0;
    while (n < DRAIN_LIMIT) {
        u8 st = cpu::in8(PORT_STATUS_CMD);
        if (st == 0xFF || !(st & ST_OUTPUT_FULL)) break;
        u8 b = cpu::in8(PORT_DATA);
        ++n;
        if (st & ST_ERRORS) continue;
        if (st & ST_AUX) {
            if (g_mouse_here) g_mouse.feed(b, nsclock::now(), [](const hid::Change& c) { input::feed_change(c, senseabi::PS2_MOUSE); });
            continue;
        }
        ++(from_poll ? g_polled : g_brought);
        input::feed_scancode(b);
    }
    return n;
}

void keyboard_isr(idt::Frame*) {
    g_lock.lock();
    ++g_irq_count;
    drain_locked(false);
    g_lock.unlock();
    apic::eoi();
}

/// An interrupt with the wrong polarity still comes now and then, so it has to bring clearly more than looking does.
bool interrupt_works() {
    return __atomic_load_n(&g_brought, __ATOMIC_RELAXED) > 4 * __atomic_load_n(&g_polled, __ATOMIC_RELAXED) + ENOUGH_BYTES;
}

void watch(void*) {
    bool told = false;
    for (;;) {
        orbital::sleep_ms(interrupt_works() ? TRUSTING_LOOK_MS : LOOK_MS);
        poll();
        if (told || interrupt_works() || g_polled < 4 * ENOUGH_BYTES) continue;
        told = true;
        serial::printf("[keyboard] its interrupt does not bring the keys (%lu came, %lu bytes by interrupt, %lu by looking), so it is looked at every %u ms\n",
                       g_irq_count, g_brought, g_polled, LOOK_MS);
    }
}

bool mouse_byte(u8* out) {
    for (u32 i = 0; i < MOUSE_ANSWERS && wait_output_full(); ++i) {
        const bool from_mouse = cpu::in8(PORT_STATUS_CMD) & ST_AUX;
        const u8 b = cpu::in8(PORT_DATA);
        if (!from_mouse) continue;
        *out = b;
        return true;
    }
    return false;
}

bool tell_mouse(u8 b) {
    u8 answer = 0;
    return controller_cmd(0xD4) && controller_data(b) && mouse_byte(&answer) && answer == MOUSE_OK;
}

u8 ask_mouse_id() {
    u8 id = ps2mouse::PLAIN;
    return tell_mouse(MOUSE_ID) && mouse_byte(&id) ? id : ps2mouse::PLAIN;
}

bool set_rates(u8 a, u8 b, u8 c) {
    const u8 rates[] = {a, b, c};
    for (u8 rate : rates) if (!tell_mouse(MOUSE_RATE) || !tell_mouse(rate)) return false;
    return true;
}

bool start_mouse() {
    if (!controller_cmd(0xA8) || !tell_mouse(MOUSE_PLAIN)) return false;
    u8 id = ps2mouse::PLAIN;
    if (set_rates(200, 100, 80) && ask_mouse_id() == ps2mouse::WHEEL) {
        id = ps2mouse::WHEEL;
        if (set_rates(200, 200, 80) && ask_mouse_id() == ps2mouse::FIVE_BUTTONS) id = ps2mouse::FIVE_BUTTONS;
    }
    if (!set_rates(100, 100, 100) || !tell_mouse(MOUSE_ON)) return false;
    g_mouse.become(id);
    return true;
}

}

Status init(u8 vector) {
    g_status = Status::NotStarted;

    u8 first = cpu::in8(PORT_STATUS_CMD);
    if (first == 0xFF) {
        g_status = Status::Absent;
        return g_status;
    }

    if (!controller_cmd(0xAD) || !controller_cmd(0xA7)) {
        g_status = Status::Unresponsive;
        return g_status;
    }
    flush_output();

    if (!controller_cmd(0x20) || !wait_output_full()) {
        g_status = Status::Unresponsive;
        return g_status;
    }
    u8 config = cpu::in8(PORT_DATA);
    config = static_cast<u8>((config | 0x01 | 0x40) & ~0x02 & ~0x10);
    if (!controller_cmd(0x60) || !controller_data(config)) {
        g_status = Status::Unresponsive;
        return g_status;
    }

    if (controller_cmd(0x20) && wait_output_full()) g_config = cpu::in8(PORT_DATA);
    else g_config = config;

    g_mouse_here = start_mouse();
    if (!g_mouse_here) (void)controller_cmd(0xA7);
    flush_output();
    config = static_cast<u8>(g_config | (g_mouse_here ? 0x02 : 0));
    if (g_mouse_here) config = static_cast<u8>(config & ~0x20);
    if (config != g_config && controller_cmd(0x60) && controller_data(config)) g_config = config;

    idt::set_handler(vector, &keyboard_isr);

    if (!controller_cmd(0xAE)) {
        g_status = Status::Unresponsive;
        return g_status;
    }

    if (controller_data(0xF4)) wait_output_full();
    g_lock.lock();
    drain_locked(false);
    g_lock.unlock();

    g_status = Status::Ready;
    return g_status;
}

Status status() { return g_status; }
bool has_mouse() { return g_mouse_here; }
const char* mouse_name() { return !g_mouse_here ? "none" : g_mouse.id() == ps2mouse::PLAIN ? "plain" : g_mouse.id() == ps2mouse::WHEEL ? "with a wheel" : "with a wheel and five buttons"; }

const char* status_name(Status s) {
    switch (s) {
        case Status::NotStarted: return "not started";
        case Status::Absent: return "absent (no i8042 answers on ports 0x60/0x64)";
        case Status::Unresponsive: return "unresponsive (i8042 never became ready)";
        case Status::Ready: return "ready";
    }
    return "?";
}

void set_irq_routed(bool routed) { g_irq_routed = routed; }
bool irq_routed() { return g_irq_routed; }

void poll() {
    if (g_status != Status::Ready) return;
    u64 flags = cpu::irq_save();
    g_lock.lock();
    drain_locked(true);
    g_lock.unlock();
    cpu::irq_restore(flags);
}

bool spawn() { return g_status != Status::Ready || orbital::spawn("keys", &watch, nullptr); }

u64 irq_count() { return g_irq_count; }
u64 polled_bytes() { return g_polled; }
u8 config_byte() { return g_config; }

}
