#include "xhci_internal.hpp"
#include <cosmos/cpu.hpp>
#include <cosmos/input.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/hid.hpp>
#include <cosmos/usbkeys.hpp>

namespace xhci {

namespace {

using usbproto::MOST_HUB_PORTS;
using usbproto::MOST_HUBS_IN_A_ROW;

constexpr u64 NEVER = ~0ull;
constexpr u32 STEADY_MS = 100;
constexpr u32 RESET_MS = 800;
constexpr u32 LINK_MS = 1000;
constexpr u32 RECOVERY_MS = 20;
constexpr u32 REPAIR_MS = 50;
constexpr u32 MOST_REPAIRS = 4;
constexpr u32 ATTEMPTS = 3;
constexpr u32 REPEAT_AFTER_MS = 400;
constexpr u32 REPEAT_EVERY_MS = 33;
constexpr u32 LEAST_SETTLE_MS = 1000;
constexpr u32 MOST_SETTLE_MS = 8000;
constexpr u32 GREET_AFTER_MS = 3000;
constexpr u32 MOST_FACES = 48;
constexpr u32 WORDS = 8;
constexpr u32 HUB_FACT_BYTES = 71;
constexpr u32 CONFIG_BYTES = 1024;
constexpr u16 ENGLISH = 0x0409;
constexpr u32 EP_INTERRUPT_IN = 7;
constexpr u32 EP_BULK_IN = 6;
constexpr u32 EP_BULK_OUT = 2;

struct Board {
    usbkeys::Board board;
    u64 again_at = 0;
    u8 lights = 0xFF;
};

struct Endpoint {
    u32 dci;
    u32 type;
    u32 packet;
    u32 burst;
    u32 interval;
    Ring* ring;
};

struct Face {
    bool used = false;
    hid::Device hid;
};

Device g_dev[MAX_DEVICES];
Face g_face[MOST_FACES];
Board g_board[MAX_DEVICES];
Device* g_storage[MAX_STORAGE];
u32 g_storage_count = 0;
bool g_claim = false;
bool g_settled = false;
bool g_greet = false;

Word g_words[WORDS];
u32 g_word_head = 0;
u32 g_word_tail = 0;
cpu::Spinlock g_word_lock;

u32 index_of(const Device& d) { return static_cast<u32>(&d - g_dev); }

u32 append(char* out, u32 room, u32 n, const char* text) {
    for (; *text && n + 1 < room; ++text) out[n++] = *text;
    out[n] = 0;
    return n;
}

u32 append(char* out, u32 room, u32 n, u32 v) {
    char digits[12];
    u32 at = sizeof(digits) - 1;
    digits[at] = 0;
    do { digits[--at] = static_cast<char>('0' + v % 10); v /= 10; } while (v);
    return append(out, room, n, digits + at);
}

void path_of(const Place& p, char* out, u32 room) {
    u32 n = 0;
    if (g_ctrl_count > 1) {
        n = append(out, room, n, p.controller);
        n = append(out, room, n, ":");
    }
    n = append(out, room, n, p.root_port);
    for (u32 i = 0; i < p.hubs; ++i) {
        n = append(out, room, n, ".");
        n = append(out, room, n, (p.route >> (4 * i)) & 0xF);
    }
}

void say(bool bad, const char* name, const char* rest) {
    if (!g_greet) return;
    const u64 flags = cpu::irq_save();
    g_word_lock.lock();
    if (g_word_head - g_word_tail == WORDS) ++g_word_tail;
    Word& w = g_words[g_word_head++ % WORDS];
    w.bad = bad;
    append(w.text, sizeof(w.text), append(w.text, sizeof(w.text), 0, name), rest);
    g_word_lock.unlock();
    cpu::irq_restore(flags);
}

const char* name_of(const Device& d) {
    if (d.name[0]) return d.name;
    switch (d.kind) {
        case Kind::Hub: return "A USB hub";
        case Kind::Keyboard: return "A USB keyboard";
        case Kind::Pointer: return "A USB mouse";
        case Kind::Remote: return "A USB remote";
        case Kind::Storage: return "A USB disk";
        default: return "A USB device";
    }
}

Device* new_device() {
    for (Device& d : g_dev)
        if (!d.in_use) {
            d = Device{};
            d.in_use = true;
            g_board[index_of(d)] = Board{};
            return &d;
        }
    return nullptr;
}

Device* at(u32 controller, i32 parent, u32 port) {
    for (Device& d : g_dev) {
        if (!d.in_use || d.place.controller != controller || d.place.parent != parent) continue;
        if ((parent < 0 ? d.place.root_port : d.place.parent_port) == port && !(d.kept && d.dead && !d.slot)) return &d;
    }
    return nullptr;
}

void take_change(Device& d, const hid::Change& change) {
    const u8 source = static_cast<u8>(index_of(d) + 1);
    if (change.event != hid::Event::Key) {
        input::feed_change(change, source);
        return;
    }
    Board& b = g_board[index_of(d)];
    input::press(b.board, static_cast<u8>(change.code), change.a, source);
    if (b.board.fresh()) b.again_at = now_ms() + REPEAT_AFTER_MS;
    else if (!b.board.holding()) b.again_at = 0;
}

void drop_faces(Device& d) {
    for (Pipe& p : d.pipe) {
        p.dci = 0;
        p.broken = false;
        if (p.face < 0) continue;
        Face& f = g_face[p.face];
        f.hid.let_go([&d](const hid::Change& change) { take_change(d, change); });
        f.used = false;
        p.face = -1;
    }
}

void close_slot(Controller& c, Device& d) {
    drop_faces(d);
    if (d.slot) {
        u32 code = 0;
        const bool gone = command(c, 0, 0, (TRB_DISABLE_SLOT << 10) | (static_cast<u32>(d.slot) << 24), &code, nullptr) || code != 0xFFFF;
        if (gone) static_cast<u64*>(c.dcbaa.virt)[d.slot] = 0;
        d.slot = 0;
        if (!gone) {
            serial::writeln("[usb] the controller did not let go of a device, so its memory stays reserved");
            d.ep0 = d.bulk_in = d.bulk_out = Ring{};
            d.out_context = d.in_context = d.small = d.bounce = dma::Buffer{};
            for (Pipe& p : d.pipe) p = Pipe{};
            d.pipes = 0;
            return;
        }
    }
    for (Pipe& p : d.pipe) {
        ring_free(p.ring);
        if (p.memory.ok()) dma::release(p.memory);
        p = Pipe{};
    }
    d.pipes = 0;
    Ring* const rings[] = {&d.ep0, &d.bulk_in, &d.bulk_out};
    dma::Buffer* const buffers[] = {&d.out_context, &d.in_context, &d.small, &d.bounce};
    for (Ring* r : rings) ring_free(*r);
    for (dma::Buffer* b : buffers) {
        if (b->ok()) dma::release(*b);
        *b = dma::Buffer{};
    }
}

void leave(Controller& c, Device& d, bool tell) {
    const i32 me = static_cast<i32>(index_of(d));
    for (Device& child : g_dev)
        if (child.in_use && child.place.parent == me && child.place.controller == d.place.controller) leave(c, child, false);
    char path[PATH_BYTES];
    path_of(d.place, path, sizeof(path));
    serial::printf("[usb] %s left %s\n", name_of(d), path);
    if (tell) say(false, name_of(d), " is gone");
    d.dead = true;
    close_slot(c, d);
    if (d.kept) d.place.parent = -1;
    else d = Device{};
}

void give_up(Controller& c, Device& d, const char* why) {
    const i32 me = static_cast<i32>(index_of(d));
    for (Device& child : g_dev)
        if (child.in_use && child.place.parent == me && child.place.controller == d.place.controller) leave(c, child, false);
    close_slot(c, d);
    d.note = why;
    char path[PATH_BYTES];
    path_of(d.place, path, sizeof(path));
    serial::printf("[usb] %s at %s: %s\n", name_of(d), path, why);
}

const u8* small(const Device& d) { return static_cast<const u8*>(d.small.virt); }

bool ask(Controller& c, Device& d, u8 type, u8 code, u16 value, u16 index, u16 length, u32 least) {
    u32 got = 0;
    return request(c, d, type, code, value, index, length, &got) == Result::Ok && got >= least;
}

bool tell_with(Controller& c, Device& d, u8 type, u8 code, u16 value, u16 index, u16 length) { return request(c, d, type, code, value, index, length) == Result::Ok; }

bool tell(Controller& c, Device& d, u8 type, u8 code, u16 value, u16 index) { return tell_with(c, d, type, code, value, index, 0); }

bool wait_enabled(Controller& c, u32 port, bool* warm) {
    const u32 off = PORT_REGS + (port - 1) * 0x10;
    const u64 end = now_ms() + LINK_MS;
    for (;;) {
        const u32 v = rd32(c.op, off);
        const u32 link = (v >> 5) & 0xF;
        *warm = link == 6 || link == 10;
        if (!(v & PORT_CCS) || *warm) return false;
        if ((v & PORT_PED) && link == 0) return true;
        if (now_ms() >= end) return false;
        pause_ms(2);
    }
}

bool reset_root_port(Controller& c, u32 port, bool warm) {
    const u32 off = PORT_REGS + (port - 1) * 0x10;
    const u32 done = warm ? PORT_WRC : PORT_PRC;
    wr32(c.op, off, portsc_neutral(rd32(c.op, off)) | (warm ? PORT_WPR : PORT_PR));
    const u64 end = now_ms() + RESET_MS;
    while (!(rd32(c.op, off) & done)) {
        if (now_ms() >= end) return false;
        pause_ms(2);
    }
    u32 v = rd32(c.op, off);
    wr32(c.op, off, portsc_neutral(v) | (v & (PORT_PRC | PORT_WRC)));
    pause_ms(RECOVERY_MS);
    v = rd32(c.op, off);
    return (v & PORT_CCS) && (v & PORT_PED);
}

bool open_root_port(Controller& c, Place& p, bool first) {
    const u32 off = PORT_REGS + (p.root_port - 1) * 0x10;
    bool warm = false;
    bool open = c.usb3_ports[p.root_port] && first && wait_enabled(c, p.root_port, &warm);
    if (!open) open = reset_root_port(c, p.root_port, c.usb3_ports[p.root_port] && (warm || !first));
    const u32 speed = (rd32(c.op, off) >> 10) & 0xF;
    p.speed = speed >= 1 && speed <= 5 ? static_cast<Speed>(speed) : Speed::Unknown;
    return open && p.speed != Speed::Unknown;
}

bool hub_port_status(Controller& c, Device& hub, u32 port, u32* status) {
    if (!ask(c, hub, 0xA3, usbproto::REQ_GET_STATUS, 0, static_cast<u16>(port), 4, 4)) return false;
    *status = usbproto::get_le32(small(hub));
    return true;
}

bool open_hub_port(Controller& c, Place& p) {
    Device& hub = g_dev[p.parent];
    if (!tell(c, hub, 0x23, usbproto::REQ_SET_FEATURE, usbproto::HUB_PORT_RESET, p.parent_port)) return false;
    const u64 end = now_ms() + RESET_MS;
    u32 status = 0;
    for (;;) {
        pause_ms(10);
        if (!hub_port_status(c, hub, p.parent_port, &status)) return false;
        if (status & usbproto::HUB_RESET_DONE) break;
        if (now_ms() >= end) return false;
    }
    (void)tell(c, hub, 0x23, usbproto::REQ_CLEAR_FEATURE, usbproto::HUB_CHANGE + usbproto::HUB_PORT_RESET, p.parent_port);
    pause_ms(RECOVERY_MS);
    if (!(status & usbproto::HUB_HAS_DEVICE) || !(status & usbproto::HUB_ENABLED)) return false;
    p.speed = status & usbproto::HUB_LOW_SPEED ? Speed::Low : status & usbproto::HUB_HIGH_SPEED ? Speed::High : Speed::Full;
    p.tt_slot = p.tt_port = 0;
    if (p.speed == Speed::High) return true;
    if (hub.place.speed == Speed::High) {
        p.tt_slot = hub.slot;
        p.tt_port = p.parent_port;
    } else {
        p.tt_slot = hub.place.tt_slot;
        p.tt_port = hub.place.tt_port;
    }
    return true;
}

bool address(Controller& c, Device& d) {
    const Speed speed = d.place.speed;
    u32 code = 0, slot = 0;
    if (!command(c, 0, 0, (TRB_ENABLE_SLOT << 10) | (static_cast<u32>(c.slot_types[d.place.root_port]) << 16), &code, &slot) || slot == 0 || slot > c.slots) {
        d.note = "the controller has no room for it";
        return false;
    }
    d.slot = static_cast<u8>(slot);
    d.out_context = dma::alloc(4096);
    d.in_context = dma::alloc(4096);
    d.small = dma::alloc(SMALL_BYTES);
    if (!d.out_context.ok() || !d.in_context.ok() || !d.small.ok() || !ring_init(d.ep0)) {
        d.note = "out of memory";
        return false;
    }

    u32* wanted = ctx_dword(c, d.in_context.virt, 0);
    wanted[1] = 0x3;
    u32* about = ctx_dword(c, d.in_context.virt, 1);
    about[0] = d.place.route | (static_cast<u32>(speed) << 20) | (1u << 27);
    about[1] = static_cast<u32>(d.place.root_port) << 16;
    about[2] = d.place.tt_slot | (static_cast<u32>(d.place.tt_port) << 8);
    u32* ep0 = ctx_dword(c, d.in_context.virt, 2);
    const u32 packet = speed >= Speed::Super ? 512 : speed == Speed::Low ? 8 : 64;
    ep0[1] = (3u << 1) | (4u << 3) | (packet << 16);
    const u64 ring = d.ep0.mem.phys | 1;
    ep0[2] = static_cast<u32>(ring);
    ep0[3] = static_cast<u32>(ring >> 32);
    ep0[4] = 8;

    static_cast<u64*>(c.dcbaa.virt)[slot] = d.out_context.phys;
    if (!command(c, d.in_context.phys, 0, (TRB_ADDRESS_DEVICE << 10) | (slot << 24), &code, nullptr, 4000)) {
        d.note = "it did not accept an address";
        return false;
    }
    d.note = "it did not describe itself";
    if (!ask(c, d, 0x80, usbproto::REQ_GET_DESCRIPTOR, usbproto::DESC_DEVICE << 8, 0, 8, 8)) return false;
    u32 real = small(d)[7];
    if (speed >= Speed::Super) real = real >= 9 && real <= 15 ? 1u << real : 512;
    if (real != packet && real >= 8) {
        wanted[0] = 0;
        wanted[1] = 0x2;
        ep0[1] = (ep0[1] & 0xFFFFu) | (real << 16);
        if (!command(c, d.in_context.phys, 0, (TRB_EVALUATE_CONTEXT << 10) | (slot << 24), &code, nullptr)) return false;
    }
    if (!ask(c, d, 0x80, usbproto::REQ_GET_DESCRIPTOR, usbproto::DESC_DEVICE << 8, 0, 18, 18)) return false;
    const u8* facts = small(d);
    d.device_class = facts[4];
    d.vendor = static_cast<u16>(facts[8] | (facts[9] << 8));
    d.product = static_cast<u16>(facts[10] | (facts[11] << 8));
    const u8 name = facts[15];
    if (name && ask(c, d, 0x80, usbproto::REQ_GET_DESCRIPTOR, static_cast<u16>(usbproto::DESC_STRING << 8 | name), ENGLISH, 255, 4))
        (void)usbproto::parse_text(small(d), 255, d.name, sizeof(d.name));
    d.note = "";
    return !d.dead;
}

u32 read_configuration(Controller& c, Device& d) {
    if (!ask(c, d, 0x80, usbproto::REQ_GET_DESCRIPTOR, usbproto::DESC_CONFIG << 8, 0, 9, 9)) return 0;
    u32 total = static_cast<u32>(small(d)[2] | (small(d)[3] << 8));
    total = total < 9 ? 9 : total > CONFIG_BYTES ? CONFIG_BYTES : total;
    u32 got = 0;
    if (request(c, d, 0x80, usbproto::REQ_GET_DESCRIPTOR, usbproto::DESC_CONFIG << 8, 0, static_cast<u16>(total), &got) != Result::Ok) return 0;
    return got >= 9 ? got : 0;
}

bool configure(Controller& c, Device& d, const Endpoint* ends, u32 count) {
    u32* wanted = ctx_dword(c, d.in_context.virt, 0);
    __builtin_memset(wanted, 0, c.context_size * 33);
    wanted[1] = 1;
    const u32* was = ctx_dword(c, d.out_context.virt, 0);
    u32* about = ctx_dword(c, d.in_context.virt, 1);
    for (u32 i = 0; i < 4; ++i) about[i] = was[i];
    u32 last = about[0] >> 27;
    for (u32 i = 0; i < count; ++i) {
        const Endpoint& e = ends[i];
        if (e.dci > last) last = e.dci;
        wanted[1] |= 1u << e.dci;
        u32* ctx = ctx_dword(c, d.in_context.virt, e.dci + 1);
        const u64 ring = e.ring->mem.phys | 1;
        ctx[0] = e.interval << 16;
        ctx[1] = (3u << 1) | (e.type << 3) | (e.burst << 8) | (e.packet << 16);
        ctx[2] = static_cast<u32>(ring);
        ctx[3] = static_cast<u32>(ring >> 32);
        ctx[4] = e.packet | (e.type == EP_INTERRUPT_IN ? e.packet << 16 : 0);
    }
    about[0] = (about[0] & 0x07FFFFFFu) | (last << 27);
    if (d.hub.ok) {
        about[0] |= 1u << 26;
        about[1] = (about[1] & 0x00FFFFFFu) | (static_cast<u32>(d.hub.ports) << 24);
        if (d.place.speed == Speed::High) about[2] |= static_cast<u32>(d.hub.think_time) << 16;
    }
    u32 code = 0;
    if (command(c, d.in_context.phys, 0, (TRB_CONFIGURE_ENDPOINT << 10) | (static_cast<u32>(d.slot) << 24), &code, nullptr, 4000)) return true;
    d.note = "the controller could not set up its endpoints";
    return false;
}

bool set_configuration(Controller& c, Device& d, u8 value) {
    if (tell(c, d, 0x00, usbproto::REQ_SET_CONFIGURATION, value, 0)) return true;
    d.note = "it did not accept its configuration";
    return false;
}

void queue_pipe(Controller& c, Device& d, Pipe& p, u32 i) {
    p.trb[i] = ring_push(p.ring, p.memory.phys + i * PIPE_BYTES, p.length, (TRB_NORMAL << 10) | CTRL_IOC | CTRL_ISP);
    asm volatile("" ::: "memory");
    c.doorbells[d.slot] = p.dci;
}

void listen(Controller& c, Device& d, Pipe& p) {
    p.dci = static_cast<u8>(p.facts.endpoint * 2 + 1);
    p.next = 0;
    p.broken = false;
    for (u32 i = 0; i < PIPE_TRANSFERS; ++i) queue_pipe(c, d, p, i);
}

u16 transfer_bytes(u32 packet, u32 longest) {
    const u32 whole = ((longest > packet ? longest : packet) + packet - 1) / packet * packet;
    return static_cast<u16>(whole > PIPE_BYTES ? PIPE_BYTES / packet * packet : whole);
}

bool open_pipes(Controller& c, Device& d) {
    Endpoint ends[MOST_PIPES];
    for (u32 i = 0; i < d.pipes; ++i) {
        Pipe& p = d.pipe[i];
        p.memory = dma::alloc(PIPE_TRANSFERS * PIPE_BYTES);
        if (!p.memory.ok() || !ring_init(p.ring)) {
            d.note = "out of memory";
            return false;
        }
        p.length = p.facts.max_packet;
        ends[i] = Endpoint{p.facts.endpoint * 2u + 1, EP_INTERRUPT_IN, p.facts.max_packet, 0,
                           usbproto::pipe_interval(d.place.speed >= Speed::High, p.facts.interval), &p.ring};
    }
    return configure(c, d, ends, d.pipes) && set_configuration(c, d, d.pipe[0].facts.configuration);
}

Face* new_face(Pipe& p) {
    for (u32 i = 0; i < MOST_FACES; ++i)
        if (!g_face[i].used) {
            g_face[i].used = true;
            p.face = static_cast<i8>(i);
            return &g_face[i];
        }
    return nullptr;
}

bool send_report(Controller& c, Device& d, const Pipe& p, u8 kind, u8 id, u32 bytes) {
    return bytes && tell_with(c, d, 0x21, usbproto::REQ_HID_SET_REPORT, static_cast<u16>(kind << 8 | id), p.facts.interface_number, static_cast<u16>(bytes));
}

bool learn_face(Controller& c, Device& d, Pipe& p, const usbproto::HidPart& part) {
    Face* f = new_face(p);
    if (!f) {
        d.note = "too many keyboards and mice";
        return false;
    }
    const u16 number = p.facts.interface_number;
    const bool simple = part.boot_protocol == usbproto::PROTOCOL_KEYBOARD || part.boot_protocol == usbproto::PROTOCOL_MOUSE;
    u32 got = 0;
    const u16 length = part.description > SMALL_BYTES ? static_cast<u16>(SMALL_BYTES) : part.description;
    bool known = length && request(c, d, 0x81, usbproto::REQ_GET_DESCRIPTOR, usbproto::DESC_HID_REPORT << 8, number, length, &got) == Result::Ok &&
                 got == part.description && f->hid.learn(small(d), got) && f->hid.longest_input() <= PIPE_BYTES;
    if (known && simple) (void)tell(c, d, 0x21, usbproto::REQ_HID_SET_PROTOCOL, 1, number);
    if (!known && simple && !d.dead) {
        known = tell(c, d, 0x21, usbproto::REQ_HID_SET_PROTOCOL, 0, number) ||
                (ask(c, d, 0xA1, usbproto::REQ_HID_GET_PROTOCOL, 0, number, 1, 1) && small(d)[0] == 0);
        if (!known) d.note = "it does not describe itself and does not speak the simple protocol";
        else known = part.boot_protocol == usbproto::PROTOCOL_KEYBOARD ? f->hid.learn(hid::BOOT_KEYBOARD, sizeof(hid::BOOT_KEYBOARD))
                                                                        : f->hid.learn(hid::BOOT_MOUSE, sizeof(hid::BOOT_MOUSE));
    }
    if (!known || d.dead) {
        f->used = false;
        p.face = -1;
        return false;
    }
    (void)tell(c, d, 0x21, usbproto::REQ_HID_SET_IDLE, 0, number);
    u8* room = static_cast<u8*>(d.small.virt);
    for (u32 i = 0, bytes = 0; i < f->hid.setting_count() && !d.dead; ++i) {
        u8 id = 0;
        bytes = f->hid.setting(i, room, SMALL_BYTES, &id);
        (void)send_report(c, d, p, 3, id, bytes);
    }
    p.length = transfer_bytes(p.facts.max_packet, f->hid.longest_input());
    return !d.dead;
}

bool become_hid(Controller& c, Device& d, const usbproto::HidPart* parts, u32 count) {
    d.pipes = count;
    for (u32 i = 0; i < count; ++i) d.pipe[i].facts = parts[i].pipe;
    if (!open_pipes(c, d)) return false;
    d.note = "nothing here can use it yet";
    bool keys = false, points = false, any = false;
    const char* name = "";
    for (u32 i = 0; i < count && !d.dead; ++i) {
        if (!learn_face(c, d, d.pipe[i], parts[i])) continue;
        const hid::Device& h = g_face[d.pipe[i].face].hid;
        if (!any || (h.has(hid::Role::Touchpad) && !keys)) name = h.name();
        any = true;
        keys = keys || h.has(hid::Role::Keyboard);
        points = points || h.has(hid::Role::Mouse) || h.has(hid::Role::Touchpad) || h.has(hid::Role::Touchscreen) || h.has(hid::Role::Pen);
    }
    if (d.dead) { d.note = "it stopped answering"; return false; }
    if (!any) {
        say(false, name_of(d), " is plugged in, but nothing here can use it yet");
        return false;
    }
    for (u32 i = 0; i < count; ++i) if (d.pipe[i].face >= 0) listen(c, d, d.pipe[i]);
    d.kind = keys ? Kind::Keyboard : points ? Kind::Pointer : Kind::Remote;
    d.note = keys && points ? "keyboard and mouse" : keys ? "keyboard" : name;
    say(false, name_of(d), keys && points ? " is plugged in, so type and point away" : keys ? " is plugged in, so type away" : points ? " is plugged in, so point away" : " is plugged in");
    return true;
}

bool become_hub(Controller& c, Device& d) {
    d.kind = Kind::Hub;
    if (d.place.speed >= Speed::Super) {
        d.note = "the USB 3 half of a hub, which is not driven yet: use the other half, or a socket of the computer";
        return false;
    }
    if (d.place.hubs >= MOST_HUBS_IN_A_ROW) {
        d.note = "too many hubs in a row";
        return false;
    }
    if (!open_pipes(c, d)) return false;
    d.note = "the hub did not describe its sockets";
    u32 got = 0;
    if (request(c, d, 0xA0, usbproto::REQ_GET_DESCRIPTOR, usbproto::DESC_HUB << 8, 0, HUB_FACT_BYTES, &got) != Result::Ok) return false;
    d.hub = usbproto::parse_hub(small(d), got);
    if (!d.hub.ok || !configure(c, d, nullptr, 0)) return false;
    if (d.hub.ports > MOST_HUB_PORTS) d.hub.ports = MOST_HUB_PORTS;
    for (u32 port = 1; port <= d.hub.ports; ++port) {
        if (!tell(c, d, 0x23, usbproto::REQ_SET_FEATURE, usbproto::HUB_PORT_POWER, static_cast<u16>(port)) && d.dead) return false;
        d.port_due[port] = now_ms() + d.hub.power_ms + 1;
    }
    listen(c, d, d.pipe[0]);
    d.note = "hub";
    say(false, name_of(d), " is plugged in");
    return true;
}

bool become_storage(Controller& c, Device& d) {
    d.kind = Kind::Storage;
    if (!g_claim || g_settled || g_storage_count == MAX_STORAGE) {
        d.note = g_claim ? "a disk that came after the start: it is left alone" : "a disk: it is left alone unless the start says storage=usb";
        say(false, name_of(d), " is plugged in, and Aphelion leaves it alone");
        return false;
    }
    d.in_dci = static_cast<u8>(d.storage.bulk_in * 2 + 1);
    d.out_dci = static_cast<u8>(d.storage.bulk_out * 2);
    d.bounce = dma::alloc(BOUNCE_BYTES);
    if (!d.bounce.ok() || !ring_init(d.bulk_in) || !ring_init(d.bulk_out)) {
        d.note = "out of memory";
        return false;
    }
    const Endpoint ends[] = {{d.in_dci, EP_BULK_IN, d.storage.in_max_packet, d.storage.in_burst, 0, &d.bulk_in},
                             {d.out_dci, EP_BULK_OUT, d.storage.out_max_packet, d.storage.out_burst, 0, &d.bulk_out}};
    if (!configure(c, d, ends, 2) || !set_configuration(c, d, d.storage.configuration)) return false;
    d.kept = true;
    d.note = "disk";
    g_storage[g_storage_count++] = &d;
    return true;
}

bool become_useful(Controller& c, Device& d) {
    d.note = "it did not describe its parts";
    const u32 length = read_configuration(c, d);
    if (!length) return false;
    u8 parts[CONFIG_BYTES];
    __builtin_memcpy(parts, small(d), length);
    d.storage = usbproto::find_mass_storage(parts, length);
    if (d.storage.found) return become_storage(c, d);
    d.pipe[0].facts = usbproto::find_pipe(parts, length, usbproto::CLASS_HUB, 0, usbproto::ANY);
    d.pipes = 1;
    if (d.pipe[0].facts.found) return become_hub(c, d);
    usbproto::HidPart hids[MOST_PIPES];
    const u32 found = usbproto::find_hid_parts(parts, length, hids, MOST_PIPES);
    if (found) return become_hid(c, d, hids, found);
    d.note = "nothing here can use it yet";
    say(false, name_of(d), " is plugged in, but nothing here can use it yet");
    return false;
}

void attach(Controller& c, const Place& place) {
    Device* d = new_device();
    char path[PATH_BYTES];
    path_of(place, path, sizeof(path));
    if (!d) {
        serial::printf("[usb] too many devices: the one at %s is ignored\n", path);
        return;
    }
    d->place = place;
    bool there = false;
    for (u32 i = 0; i < ATTEMPTS && !there; ++i) {
        if (i) close_slot(c, *d);
        d->dead = false;
        d->note = "its socket would not open";
        if (place.parent >= 0 && (g_dev[place.parent].dead || !g_dev[place.parent].slot)) break;
        there = (place.parent < 0 ? open_root_port(c, d->place, i == 0) : open_hub_port(c, d->place)) && address(c, *d);
    }
    if (!there || !become_useful(c, *d)) close_slot(c, *d);
    if (!there) say(true, "Something is plugged in, but ", d->note);
    serial::printf("[usb] %s at %s, %s, %x:%x: %s\n", name_of(*d), path, speed_name(d->place.speed), static_cast<unsigned>(d->vendor),
                    static_cast<unsigned>(d->product), d->note);
}

void tend_root_port(Controller& c, u32 port) {
    const u32 ci = static_cast<u32>(&c - g_ctrl);
    const u32 off = PORT_REGS + (port - 1) * 0x10;
    c.port_due[port] = 0;
    const u32 v = rd32(c.op, off);
    if (v & PORT_CHANGE_MASK) wr32(c.op, off, portsc_neutral(v) | (v & PORT_CHANGE_MASK));
    const bool here = v & PORT_CCS;
    const bool moved = v & PORT_CSC;
    Device* d = at(ci, -1, port);
    if (d && (!here || moved)) {
        leave(c, *d, true);
        d = nullptr;
    }
    if (!here || d) {
        c.port_settling[port] = false;
        return;
    }
    if (!c.port_settling[port] || moved) {
        c.port_settling[port] = true;
        c.port_due[port] = now_ms() + STEADY_MS;
        return;
    }
    c.port_settling[port] = false;
    Place p;
    p.controller = static_cast<u8>(ci);
    p.root_port = static_cast<u8>(port);
    attach(c, p);
}

void tend_hub(Controller& c, Device& hub) {
    hub.port_due[0] = 0;
    if (!ask(c, hub, 0xA0, usbproto::REQ_GET_STATUS, 0, 0, 4, 4)) return;
    const u32 status = usbproto::get_le32(small(hub));
    for (u16 bit = 0; bit < 2; ++bit)
        if (status >> (16 + bit) & 1) (void)tell(c, hub, 0x20, usbproto::REQ_CLEAR_FEATURE, bit, 0);
}

void tend_hub_port(Controller& c, Device& hub, u32 port) {
    hub.port_due[port] = 0;
    u32 status = 0;
    if (!hub_port_status(c, hub, port, &status)) {
        if (!hub.dead) hub.port_due[port] = now_ms() + STEADY_MS;
        return;
    }
    for (u32 i = 0; i < usbproto::HUB_CHANGES; ++i)
        if (status >> (16 + i) & 1) (void)tell(c, hub, 0x23, usbproto::REQ_CLEAR_FEATURE, static_cast<u16>(usbproto::HUB_CHANGE + i), static_cast<u16>(port));
    const i32 parent = static_cast<i32>(index_of(hub));
    const bool here = status & usbproto::HUB_HAS_DEVICE;
    const bool moved = status & usbproto::HUB_CONNECT_CHANGED;
    Device* d = at(hub.place.controller, parent, port);
    if (d && (!here || moved)) {
        leave(c, *d, true);
        d = nullptr;
    }
    if (!here || d) {
        hub.port_settling[port] = false;
        return;
    }
    if (!hub.port_settling[port] || moved) {
        hub.port_settling[port] = true;
        hub.port_due[port] = now_ms() + STEADY_MS;
        return;
    }
    hub.port_settling[port] = false;
    Place p = hub.place;
    p.parent = static_cast<i8>(parent);
    p.parent_port = static_cast<u8>(port);
    p.route = usbproto::route_through(hub.place.route, hub.place.hubs, port);
    ++p.hubs;
    attach(c, p);
}

void tend_board(Controller& c, Device& d) {
    Board& b = g_board[index_of(d)];
    if (b.again_at && now_ms() >= b.again_at) {
        input::press_again(b.board, static_cast<u8>(index_of(d) + 1));
        b.again_at = now_ms() + REPEAT_EVERY_MS;
    }
    const u8 lights = b.board.lights();
    if (lights == b.lights) return;
    b.lights = lights;
    for (const Pipe& p : d.pipe) {
        u8 id = 0;
        if (p.face < 0 || d.dead) continue;
        const u32 bytes = g_face[p.face].hid.lights(lights, static_cast<u8*>(d.small.virt), SMALL_BYTES, &id);
        if (bytes) (void)send_report(c, d, p, 2, id, bytes);
    }
}

void repair(Controller& c, Device& d, Pipe& p) {
    p.repair_due = 0;
    p.broken = false;
    if (++p.errors > MOST_REPAIRS) {
        d.dead = true;
        return;
    }
    if (!reset_endpoint(c, d, p.ring, p.dci)) {
        d.dead = true;
        return;
    }
    (void)tell(c, d, 0x02, usbproto::REQ_CLEAR_FEATURE, 0, static_cast<u16>(0x80 | p.facts.endpoint));
    if (!d.dead) listen(c, d, p);
}

void lose(Controller& c) {
    c.used = false;
    serial::writeln("[xhci] the controller stopped working: everything on it is gone");
    say(true, "The USB controller stopped working", "");
    const u32 ci = static_cast<u32>(&c - g_ctrl);
    for (Device& d : g_dev)
        if (d.in_use && d.place.controller == ci) {
            d.dead = true;
            drop_faces(d);
            d.note = "its controller stopped working";
        }
}

void tend_device(Controller& c, Device& d) {
    if (d.dead && !d.kept && d.slot) {
        say(true, name_of(d), " stopped answering");
        give_up(c, d, "it stopped answering");
        return;
    }
    if (!d.slot || d.dead) return;
    for (Pipe& p : d.pipe)
        if (p.broken && !d.dead && now_ms() >= p.repair_due) repair(c, d, p);
    if (d.kind == Kind::Keyboard && !d.dead) tend_board(c, d);
    if (d.kind != Kind::Hub) return;
    for (u32 port = 0; port <= d.hub.ports && d.slot && !d.dead; ++port) {
        if (!d.port_due[port] || now_ms() < d.port_due[port]) continue;
        if (port) tend_hub_port(c, d, port);
        else tend_hub(c, d);
    }
}

u64 step() {
    g_io.lock();
    for (u32 i = 0; i < g_ctrl_count; ++i) {
        Controller& c = g_ctrl[i];
        if (!c.used) continue;
        drain(c);
        if (failed(c)) { lose(c); continue; }
        for (u32 port = 1; port <= c.ports; ++port)
            if (c.port_due[port] && now_ms() >= c.port_due[port]) tend_root_port(c, port);
    }
    for (Device& d : g_dev)
        if (d.in_use && g_ctrl[d.place.controller].used) {
            drain(g_ctrl[d.place.controller]);
            tend_device(g_ctrl[d.place.controller], d);
        }

    u64 next = NEVER;
    const auto also = [&next](u64 due) { if (due && due < next) next = due; };
    for (u32 i = 0; i < g_ctrl_count; ++i)
        for (u32 port = 1; g_ctrl[i].used && port <= g_ctrl[i].ports; ++port) also(g_ctrl[i].port_due[port]);
    for (Device& d : g_dev) {
        if (!d.in_use || !d.slot || !g_ctrl[d.place.controller].used) continue;
        if (d.dead) { if (!d.kept) also(1); continue; }
        for (const Pipe& p : d.pipe) if (p.broken) also(p.repair_due);
        if (d.kind == Kind::Keyboard) {
            const Board& b = g_board[index_of(d)];
            also(b.lights != b.board.lights() ? 1 : b.again_at);
        }
        for (u32 port = 0; d.kind == Kind::Hub && port <= d.hub.ports; ++port) also(d.port_due[port]);
    }
    const u64 now = now_ms();
    g_io.unlock();
    return next == NEVER ? NEVER : next > now ? next - now : 0;
}

void tend(void*) {
    g_io.lock();
    clock_moved_to_thread();
    const u64 started = now_ms();
    for (Controller& c : g_ctrl)
        for (u64& due : c.port_due) if (due) due = started;
    for (Device& d : g_dev) {
        for (u64& due : d.port_due) if (due) due = started;
        for (Pipe& p : d.pipe) if (p.repair_due) p.repair_due = started;
        g_board[index_of(d)].again_at = 0;
    }
    g_io.unlock();
    for (;;) {
        const u64 next = step();
        if (!g_greet && (next == NEVER || now_ms() - started > GREET_AFTER_MS)) {
            g_settled = g_greet = true;
            serial::printf("[usb] ready: %u keyboard(s), %u pointer(s)\n", keyboards(), pointers());
        }
        wait_for_signal(next == NEVER ? next : next + 1);
    }
}

void list_below(u32 controller, i32 parent, u32 ports, Listed* out, u32 room, u32& n) {
    for (u32 port = 1; port <= ports && n < room; ++port) {
        const Device* d = at(controller, parent, port);
        if (!d) continue;
        Listed& l = out[n++];
        path_of(d->place, l.path, sizeof(l.path));
        append(l.name, sizeof(l.name), 0, name_of(*d));
        l.speed = d->place.speed;
        l.vendor = d->vendor;
        l.product = d->product;
        l.kind = d->kind;
        l.note = d->note;
        if (d->kind == Kind::Hub) list_below(controller, static_cast<i32>(index_of(*d)), MOST_HUB_PORTS, out, room, n);
    }
}

}

void tree_reset(bool claim_storage) {
    g_claim = claim_storage;
    g_settled = g_greet = false;
    g_storage_count = 0;
    for (Device& d : g_dev) d = Device{};
    for (Face& f : g_face) f.used = false;
}

bool pipe_owns(const Controller& c, u32 slot, u32 dci) {
    for (const Device& d : g_dev)
        if (d.in_use && d.slot == slot && &g_ctrl[d.place.controller] == &c)
            for (const Pipe& p : d.pipe) if (dci && p.dci == dci) return true;
    return false;
}

void pipe_event(Controller& c, u32 slot, u32 dci, u64 trb, u32 code, u32 residual) {
    for (Device& d : g_dev) {
        if (!d.in_use || d.slot != slot || &g_ctrl[d.place.controller] != &c) continue;
        for (Pipe& p : d.pipe) {
            if (!dci || p.dci != dci) continue;
            if (was_stopped(code) || p.broken) return;
            const u32 i = p.next;
            if ((code != CC_SUCCESS && code != CC_SHORT_PACKET) || trb != p.trb[i]) {
                p.broken = true;
                p.repair_due = now_ms() + REPAIR_MS;
                return;
            }
            p.errors = 0;
            p.next = static_cast<u8>((i + 1) % PIPE_TRANSFERS);
            const u8* report = static_cast<const u8*>(p.memory.virt) + i * PIPE_BYTES;
            const u32 length = residual < p.length ? p.length - residual : 0;
            if (d.kind == Kind::Hub) {
                for (u32 port = 0; port <= d.hub.ports && port / 8 < length; ++port)
                    if (report[port / 8] >> (port % 8) & 1) d.port_due[port] = now_ms();
            } else if (p.face >= 0) {
                g_face[p.face].hid.feed(report, length, [&d](const hid::Change& change) { take_change(d, change); });
            }
            queue_pipe(c, d, p, i);
            return;
        }
    }
}

void settle() {
    const u64 start = now_ms();
    for (;;) {
        const u64 next = step();
        const u64 spent = now_ms() - start;
        if ((next == NEVER && spent >= LEAST_SETTLE_MS) || spent >= MOST_SETTLE_MS) break;
        pause_ms(1);
    }
    g_settled = true;
}

bool spawn() { return orbital::spawn("usb", &tend, nullptr) != nullptr; }

u32 list(Listed* out, u32 room) {
    u32 n = 0;
    g_io.lock();
    for (u32 i = 0; i < g_ctrl_count; ++i) list_below(i, -1, g_ctrl[i].ports, out, room, n);
    g_io.unlock();
    return n;
}

u32 keyboards() {
    u32 n = 0;
    g_io.lock();
    for (const Device& d : g_dev) n += d.in_use && d.kind == Kind::Keyboard && d.slot && !d.dead;
    g_io.unlock();
    return n;
}

u32 pointers() {
    u32 n = 0;
    g_io.lock();
    for (const Device& d : g_dev) {
        bool points = false;
        for (const Pipe& p : d.pipe) {
            if (p.face < 0) continue;
            const hid::Device& h = g_face[p.face].hid;
            points = points || h.has(hid::Role::Mouse) || h.has(hid::Role::Touchpad) || h.has(hid::Role::Touchscreen) || h.has(hid::Role::Pen);
        }
        n += d.in_use && d.slot && !d.dead && points;
    }
    g_io.unlock();
    return n;
}

bool take_word(Word* out) {
    const u64 flags = cpu::irq_save();
    g_word_lock.lock();
    const bool any = g_word_head != g_word_tail;
    if (any) *out = g_words[g_word_tail++ % WORDS];
    g_word_lock.unlock();
    cpu::irq_restore(flags);
    return any;
}

u32 storage_count() { return g_storage_count; }
Device* storage_device(u32 index) { return index < g_storage_count ? g_storage[index] : nullptr; }

const char* speed_name(Speed s) {
    switch (s) {
        case Speed::Low: return "low-speed (1.5 Mb/s)";
        case Speed::Full: return "full-speed (12 Mb/s)";
        case Speed::High: return "high-speed (480 Mb/s)";
        case Speed::Super: return "SuperSpeed (5 Gb/s)";
        case Speed::SuperPlus: return "SuperSpeed+ (10 Gb/s or more)";
        default: return "unknown speed";
    }
}

}
