#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <stdlib.h>

#include "../kernel/src/drivers/xhci_internal.hpp"
#include <cosmos/input.hpp>
#include <cosmos/hid.hpp>
#include <cosmos/serial.hpp>

static int g_failures = 0;
static bool g_loud = false;
static u64 g_now = 1;
static long g_buffers = 0;
static std::string g_typed;
static std::string g_pointed;
static std::map<u32, u32> g_pressed;
static u32 g_dice = 1;

static void expect(bool cond, const char* what) {
    if (cond && !g_loud) return;
    printf("%-96s %s\n", what, cond ? "ok" : "FAIL");
    if (!cond) ++g_failures;
}
static void check(bool cond, const char* what) { g_loud = true; expect(cond, what); g_loud = false; }
static u32 roll(u32 n) { g_dice = g_dice * 1664525u + 1013904223u; return (g_dice >> 8) % n; }

struct Fake {
    enum Kind { Hub, Board, Mouse, Receiver, Pad, Stick, Odd } kind = Board;
    bool told = false;
    std::map<u32, std::string> wishes;
    xhci::Speed speed = xhci::Speed::Full;
    Fake* up = nullptr;
    u32 port = 0;
    u32 ports = 4;
    Fake* below[16] = {};
    bool connected[16] = {};
    u32 change[16] = {};
    bool enabled[16] = {};
    bool powered[16] = {};
    bool multi_tt = false;
    u32 slot = 0;
    u8 configuration = 0;
    bool idle = false;
    bool boot = false;
    u8 lights = 0xFF;
    std::deque<std::vector<u8>> reports;
    std::deque<std::vector<u8>> second;
    bool halted = false;
    u32 refuse_address = 0;
    u32 first_packet = 0;
    u32 fail_next = 0;
    u32 fail_reports = 0;
    bool silent = false;
    bool lies = false;
    bool stubborn = false;
    std::string name = "Fake";

    bool here() const { return up ? up->connected[port] && up->below[port] == this && up->here() : port != 0; }
};

struct Slot {
    bool used = false;
    Fake* device = nullptr;
    bool configured = false;
    u32 pipe_dci = 0;
    std::vector<u32> pipes;
    u32 first_packet = 0;
    std::set<u32> dcis;
    bool hub = false;
    u32 hub_ports = 0;
};

static Fake* g_root[9];
static u32 g_portsc[9];
static Slot g_slots[65];
static u32 g_most_slots = 32;
static std::vector<Fake*> g_all;
static u64 g_dcbaa[65];
static volatile u32 g_bells[65];
static bool g_dead_controller = false;
static bool g_stuck_commands = false;
struct Queued { u64 trb; u64 data; u32 length; };
static std::map<u64, std::deque<Queued>> g_rings;

static Fake* fake(Fake::Kind kind, xhci::Speed speed = xhci::Speed::Full) {
    Fake* f = new Fake;
    f->kind = kind;
    f->speed = speed;
    g_all.push_back(f);
    return f;
}

static void plug(Fake* f, u32 root) {
    f->port = root;
    f->up = nullptr;
    g_root[root] = f;
    g_portsc[root] |= xhci::PORT_CCS | xhci::PORT_CSC;
    xhci::g_ctrl[0].port_due[root] = g_now;
}
static void plug(Fake* f, Fake* hub, u32 port) {
    f->up = hub;
    f->port = port;
    hub->below[port] = f;
    hub->connected[port] = true;
    hub->change[port] |= 1;
}
static void pull(Fake* f) {
    if (f->up) {
        f->up->connected[f->port] = false;
        f->up->enabled[f->port] = false;
        f->up->below[f->port] = nullptr;
        f->up->change[f->port] |= 1;
        f->up = nullptr;
    } else if (f->port) {
        g_root[f->port] = nullptr;
        g_portsc[f->port] = (g_portsc[f->port] & ~(xhci::PORT_CCS | xhci::PORT_PED)) | xhci::PORT_CSC;
        xhci::g_ctrl[0].port_due[f->port] = g_now;
    }
    f->port = 0;
}
static void tap(Fake* f, u8 usage, u8 held = 0) {
    f->reports.push_back({held, 0, usage, 0, 0, 0, 0, 0});
    f->reports.push_back({0, 0, 0, 0, 0, 0, 0, 0});
}

namespace dma {
Buffer alloc(u64 bytes) {
    Buffer b;
    b.virt = aligned_alloc(4096, (bytes + 4095) & ~4095ull);
    __builtin_memset(b.virt, 0, (bytes + 4095) & ~4095ull);
    b.phys = reinterpret_cast<u64>(b.virt);
    b.bytes = bytes;
    ++g_buffers;
    return b;
}
void release(Buffer& b) {
    free(b.virt);
    b = Buffer{};
    --g_buffers;
}
}

namespace input {
bool push(const Key& k) {
    g_typed += k.sym == Sym::None ? static_cast<char>(k.cp) : '#';
    return true;
}
void press(usbkeys::Board& board, u8 usage, bool down, u8 source) {
    Key k;
    u32& pressed = g_pressed[source << 8 | usage];
    expect(source >= 1 && source <= 32 && pressed != down, "tree: a key goes down and up in turn");
    pressed = down;
    if (board.change(usage, down, &k)) (void)push(k);
}
void press_again(usbkeys::Board& board, u8) {
    Key k;
    if (board.again(&k)) (void)push(k);
}
void feed_change(const hid::Change& c, u8 source) {
    const char* names[] = {"key", "media", "button", "move", "place", "wheel", "finger", "fingers"};
    expect(source >= 1 && source <= 32 && c.event != hid::Event::Key, "tree: a change names the device it came from");
    if (c.event == hid::Event::Button) {
        u32& pressed = g_pressed[1u << 16 | static_cast<u32>(c.role) << 24 | source << 8 | c.code];
        expect(pressed != static_cast<u32>(c.a), "tree: a button goes down and up in turn");
        pressed = static_cast<u32>(c.a);
    }
    if (g_pointed.size() < 4096) g_pointed += std::string(names[static_cast<int>(c.event)]) + " " + std::to_string(c.code) + " " + std::to_string(c.a) + " " + std::to_string(c.b) + ";";
}
}

namespace orbital {
void (*g_thread)(void*) = nullptr;
struct Satellite {};
Satellite* spawn(const char*, void (*entry)(void*), void*) { static Satellite s; g_thread = entry; return &s; }
}

namespace xhci {

Controller g_ctrl[MAX_CONTROLLERS];
u32 g_ctrl_count = 1;
orbital::Mutex g_io;

u64 now_ms() { return g_now; }
void pause_ms(u32 ms) { g_now += ms; }
void clock_moved_to_thread() {}
u32 portsc_neutral(u32 v) { return v & 0x4E00FFE9u; }

u32 rd32(volatile u8*, u32 off) {
    if (off == 0x04) return g_dead_controller ? 0xFFFFFFFFu : 0;
    const u32 port = (off - PORT_REGS) / 0x10 + 1;
    expect(port >= 1 && port <= 8, "tree: a port register that exists is read");
    return g_portsc[port] | PORT_PP;
}

void wr32(volatile u8*, u32 off, u32 v) {
    const u32 port = (off - PORT_REGS) / 0x10 + 1;
    expect(port >= 1 && port <= 8, "tree: a port register that exists is written");
    g_portsc[port] &= ~(v & PORT_CHANGE_MASK);
    expect(!(v & PORT_PED), "tree: a port is never switched off by accident");
    Fake* f = g_root[port];
    if (!(v & (PORT_PR | PORT_WPR))) return;
    g_portsc[port] |= v & PORT_WPR ? PORT_WRC | PORT_PRC : PORT_PRC;
    if (!f || f->stubborn) return;
    g_portsc[port] = (g_portsc[port] & ~(0xFu << 10)) | PORT_PED | static_cast<u32>(f->speed) << 10;
}

bool ring_init(Ring& r) {
    r.mem = dma::alloc(4096);
    g_rings[r.mem.phys].clear();
    return true;
}
void ring_free(Ring& r) {
    if (r.mem.ok()) { g_rings.erase(r.mem.phys); dma::release(r.mem); }
    r = Ring{};
}
u64 ring_push(Ring& r, u64 param, u32 status, u32) {
    static u64 next = 0x100;
    next += 16;
    g_rings[r.mem.phys].push_back({next, param, status});
    expect(g_rings[r.mem.phys].size() <= 32, "tree: a ring never overflows");
    return next;
}

bool failed(Controller&) { return g_dead_controller; }
u32* ctx_dword(Controller& c, void* base, u32 index) { return reinterpret_cast<u32*>(static_cast<u8*>(base) + index * c.context_size); }

static Fake* find(u32 root, u32 route) {
    Fake* f = root < 9 ? g_root[root] : nullptr;
    for (; f && route; route >>= 4) {
        const u32 port = route & 0xF;
        if (f->kind != Fake::Hub || port > f->ports || !f->enabled[port]) return nullptr;
        f = f->below[port];
    }
    return f;
}

static bool misled(const Fake* f) {
    for (const Fake* x = f->up; x; x = x->up) if (x->lies) return true;
    return false;
}

static void check_translator(const Fake* f, u32 tt) {
    u32 slot = 0, port = 0;
    if (f->speed == Speed::Full || f->speed == Speed::Low)
        for (const Fake* x = f; x->up; x = x->up)
            if (x->up->speed == Speed::High) { slot = x->up->slot; port = x->port; break; }
    expect((tt & 0xFF) == slot && ((tt >> 8) & 0xFF) == port, "tree: a slow device behind a fast hub names the hub that translates for it");
}

bool command(Controller& c, u64 param, u32, u32 control, u32* code, u32* slot_out, u32) {
    const u32 type = (control >> 10) & 0x3F, slot = control >> 24;
    const auto answer = [&](u32 v) { if (code) *code = v; return v == CC_SUCCESS; };
    if (g_stuck_commands) return answer(0xFFFF);
    if (type == TRB_ENABLE_SLOT) {
        for (u32 i = 1; i <= g_most_slots; ++i)
            if (!g_slots[i].used) { g_slots[i] = Slot{}; g_slots[i].used = true; *slot_out = i; return answer(CC_SUCCESS); }
        return answer(9);
    }
    expect(slot >= 1 && slot <= 64 && g_slots[slot].used, "tree: a command names a slot that is in use");
    Slot& s = g_slots[slot];
    if (type == TRB_DISABLE_SLOT) {
        if (s.device && s.device->slot == slot) s.device->slot = 0;
        s = Slot{};
        return answer(CC_SUCCESS);
    }
    const u32* add = ctx_dword(c, reinterpret_cast<void*>(param), 0);
    const u32* about = ctx_dword(c, reinterpret_cast<void*>(param), 1);
    if (type == TRB_ADDRESS_DEVICE) {
        Fake* f = find((about[1] >> 16) & 0xFF, about[0] & 0xFFFFF);
        if (!f || !f->here() || f->silent) return answer(4);
        if (f->refuse_address) { --f->refuse_address; return answer(4); }
        if (!misled(f)) {
            expect(((about[0] >> 20) & 0xF) == static_cast<u32>(f->speed), "tree: a device is addressed at its own speed");
            check_translator(f, about[2]);
        }
        expect(f->slot == 0, "tree: a device is addressed once");
        f->slot = slot;
        f->configuration = 0;
        f->halted = false;
        s.device = f;
        s.first_packet = ctx_dword(c, reinterpret_cast<void*>(param), 2)[1] >> 16;
        u32* out = ctx_dword(c, reinterpret_cast<void*>(g_dcbaa[slot]), 0);
        for (u32 i = 0; i < 4; ++i) out[i] = about[i];
        return answer(CC_SUCCESS);
    }
    if (type == TRB_CONFIGURE_ENDPOINT) {
        expect(add[1] & 1, "tree: the slot is part of every new set-up");
        expect((about[0] & 0xFFFFF) == (ctx_dword(c, reinterpret_cast<void*>(g_dcbaa[slot]), 0)[0] & 0xFFFFF), "tree: a new set-up keeps the route");
        for (u32 dci = 1; dci < 32; ++dci)
            if (add[1] >> dci & 1) {
                const u32* ep = ctx_dword(c, reinterpret_cast<void*>(param), dci + 1);
                expect((about[0] >> 27) >= dci && (ep[1] >> 16) != 0 && ep[2] & 1, "tree: a new endpoint is inside the context and has a packet size and a ring");
                expect(s.dcis.insert(dci).second, "tree: an endpoint is added once");
                if (((ep[1] >> 3) & 7) == 7) { if (!s.pipe_dci) s.pipe_dci = dci; s.pipes.push_back(dci); }
            }
        s.hub = about[0] >> 26 & 1;
        s.hub_ports = about[1] >> 24;
        u32* out = ctx_dword(c, reinterpret_cast<void*>(g_dcbaa[slot]), 0);
        for (u32 i = 0; i < 4; ++i) out[i] = about[i];
    }
    if (type == TRB_EVALUATE_CONTEXT && add[1] == 2) s.first_packet = ctx_dword(c, reinterpret_cast<void*>(param), 2)[1] >> 16;
    return answer(CC_SUCCESS);
}

bool reset_endpoint(Controller&, Device& d, Ring& ring, u32) {
    g_rings[ring.mem.phys].clear();
    return d.slot != 0;
}

static const u8 FINE_MOUSE[] = {0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02, 0x05, 0x09, 0x19, 0x01, 0x29, 0x08, 0x15, 0x00, 0x25, 0x01, 0x95, 0x08, 0x75, 0x01, 0x81, 0x02,
                                0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x16, 0x01, 0x80, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x06, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06, 0xC0};
static const u8 SECRET[] = {0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x1F, 0x09, 0x01, 0x81, 0x02, 0xC0};
static const u8 PAD[] = {0x05, 0x0D, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01, 0x09, 0x22, 0xA1, 0x02, 0x09, 0x42, 0x09, 0x47, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02, 0x09, 0x51, 0x25, 0x0F, 0x75, 0x06, 0x95, 0x01, 0x81, 0x02,
                         0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x02, 0xC0, 0x05, 0x0D, 0x09, 0x54, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02, 0xC0,
                         0x05, 0x0D, 0x09, 0x0E, 0xA1, 0x01, 0x85, 0x04, 0x09, 0x52, 0x25, 0x0A, 0x75, 0x08, 0x95, 0x01, 0xB1, 0x02, 0xC0};

static std::vector<u8> configuration_of(const Fake& f) {
    std::vector<u8> v = {9, 2, 0, 0, 1, 5, 0, 0xA0, 50};
    const auto part = [&](u8 cls, u8 sub, u8 proto, std::vector<std::vector<u8>> ends) {
        v.insert(v.end(), {9, 4, 0, 0, static_cast<u8>(ends.size()), cls, sub, proto, 0});
        for (auto& e : ends) v.insert(v.end(), e.begin(), e.end());
    };
    switch (f.kind) {
        case Fake::Hub: part(9, 0, 0, {{7, 5, 0x81, 3, 2, 0, 12}}); break;
        case Fake::Board: part(3, 1, 1, {{7, 5, 0x82, 3, 8, 0, 10}}); break;
        case Fake::Mouse: part(3, f.told ? 0 : 1, f.told ? 0 : 2, {{9, 0x21, 0x11, 1, 0, 1, 0x22, static_cast<u8>(f.told ? sizeof(FINE_MOUSE) : 0), 0}, {7, 5, 0x81, 3, 4, 0, 10}}); break;
        case Fake::Receiver:
            part(3, 1, 1, {{9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof(hid::BOOT_KEYBOARD), 0}, {7, 5, 0x81, 3, 8, 0, 10}});
            part(3, 1, 2, {{9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof(FINE_MOUSE), 0}, {7, 5, 0x82, 3, 8, 0, 10}});
            part(3, 0, 0, {{9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof(SECRET), 0}, {7, 5, 0x83, 3, 32, 0, 10}});
            v[9 + 2] = 0; v[9 + 25 + 2] = 1; v[9 + 50 + 2] = 2;
            break;
        case Fake::Pad: part(3, 0, 0, {{9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof(PAD), 0}, {7, 5, 0x81, 3, 64, 0, 10}}); break;
        case Fake::Stick: part(8, 6, 0x50, {{7, 5, 0x81, 2, 0, 2, 0}, {7, 5, 0x02, 2, 0, 2, 0}}); break;
        case Fake::Odd: part(0xFF, 0, 0, {}); break;
    }
    v[2] = static_cast<u8>(v.size());
    return v;
}

Result request(Controller&, Device& d, u8 type, u8 code, u16 value, u16 index, u16 length, u32* actual) {
    expect(d.slot && g_slots[d.slot].used && d.small.ok(), "tree: only a device with a slot is asked");
    Fake* f = g_slots[d.slot].device;
    if (!f || !f->here() || f->slot != d.slot) { g_now += 2; return Result::Error; }
    if (f->silent) { g_now += 1500; d.dead = true; return Result::Timeout; }
    if (f->fail_next) { --f->fail_next; return Result::Stall; }
    if (f->first_packet && length > 8 && g_slots[d.slot].first_packet != f->first_packet) return Result::Error;
    u8* out = static_cast<u8*>(d.small.virt);
    const auto give = [&](std::vector<u8> v) {
        if (f->lies) for (u8& b : v) if (!roll(6)) b = static_cast<u8>(roll(256));
        const u32 n = v.size() < length ? static_cast<u32>(v.size()) : length;
        __builtin_memcpy(out, v.data(), n);
        if (actual) *actual = n;
        return Result::Ok;
    };
    const u32 what = static_cast<u32>(type) << 8 | code;
    if (what == 0x8006 && value >> 8 == 1)
        return give({18, 1, 0, 2, static_cast<u8>(f->kind == Fake::Hub ? 9 : 0), 0, 0, static_cast<u8>(f->first_packet ? f->first_packet : f->speed == Speed::Low ? 8 : f->speed >= Speed::Super ? 9 : 64), 0x34, 0x12, 0x78, 0x56, 0, 1, 0, 2, 0, 1});
    if (what == 0x8006 && value >> 8 == 2) return give(configuration_of(*f));
    if (what == 0x8006 && value >> 8 == 3) {
        std::vector<u8> v = {static_cast<u8>(2 + 2 * f->name.size()), 3};
        for (char ch : f->name) { v.push_back(static_cast<u8>(ch)); v.push_back(0); }
        return give(v);
    }
    if (what == 0x0009) { expect(value == 5 || f->lies, "tree: the configuration the device named is chosen"); f->configuration = static_cast<u8>(value); return Result::Ok; }
    if (!f->configuration) { expect(false, "tree: a device is configured before its class is used"); return Result::Stall; }
    if (f->kind == Fake::Board) {
        if (what == 0x210B) { f->boot = value == 0; return Result::Ok; }
        if (what == 0x210A) { f->idle = true; return Result::Stall; }
        if (what == 0x2109) { f->lights = out[0]; return Result::Ok; }
        if (what == 0x0201) { f->halted = false; return Result::Ok; }
        return Result::Stall;
    }
    if (f->kind == Fake::Mouse || f->kind == Fake::Receiver || f->kind == Fake::Pad) {
        const auto text = [&](const u8* d, usize n) { return give(std::vector<u8>(d, d + n)); };
        if (what == 0x8106 && value == 0x2200 && f->kind == Fake::Mouse) return f->told ? text(FINE_MOUSE, sizeof(FINE_MOUSE)) : Result::Stall;
        if (what == 0x8106 && value == 0x2200 && f->kind == Fake::Pad) return text(PAD, sizeof(PAD));
        if (what == 0x8106 && value == 0x2200) return index == 0 ? text(hid::BOOT_KEYBOARD, sizeof(hid::BOOT_KEYBOARD)) : index == 1 ? text(FINE_MOUSE, sizeof(FINE_MOUSE)) : text(SECRET, sizeof(SECRET));
        if (what == 0x210B) { f->boot = value == 0; return Result::Ok; }
        if (what == 0x210A) { f->idle = true; return Result::Ok; }
        if (what == 0x2109) {
            std::string s;
            for (u32 i = 0; i < length; ++i) s += std::to_string(out[i]) + " ";
            f->wishes[value | static_cast<u32>(index) << 16] = s;
            return Result::Ok;
        }
        if (what == 0x0201) { f->halted = false; return Result::Ok; }
        return Result::Stall;
    }
    if (f->kind != Fake::Hub) return Result::Stall;
    if (what == 0x0201) { f->halted = false; return Result::Ok; }
    if (what == 0xA006) return give({9, 0x29, static_cast<u8>(f->ports), 0x20, 0, 10, 50, 0, 0xFF});
    if (what == 0xA000) return give({0, 0, 0, 0});
    if (what == 0x2001) return Result::Ok;
    if (index == 0 || index > f->ports) { expect(f->lies, "tree: only sockets a hub has are asked for"); return Result::Stall; }
    if (what == 0xA300) {
        Fake* b = f->below[index];
        u32 v = (f->connected[index] ? 1 : 0) | (f->enabled[index] ? 2 : 0) | (f->powered[index] ? 0x100 : 0) | f->change[index] << 16;
        if (b && b->speed == Speed::Low) v |= 1u << 9;
        if (b && b->speed == Speed::High) v |= 1u << 10;
        return give({static_cast<u8>(v), static_cast<u8>(v >> 8), static_cast<u8>(v >> 16), static_cast<u8>(v >> 24)});
    }
    if (what == 0x2303 && value == 8) { f->powered[index] = true; return Result::Ok; }
    if (what == 0x2303 && value == 4) {
        expect(f->powered[index], "tree: a socket has power before it is reset");
        expect(!(f->change[index] & 1u << 4), "tree: an old reset is acknowledged before a new one starts");
        f->enabled[index] = f->connected[index] && !f->below[index]->stubborn;
        f->change[index] |= 1u << 4;
        return Result::Ok;
    }
    if (what == 0x2301 && value >= 16) { f->change[index] &= ~(1u << (value - 16)); return Result::Ok; }
    return Result::Stall;
}

extern std::deque<Queued>* queue_of(u32 slot, u32 dci);

static void deliver(Controller& c) {
    for (u32 i = 1; i <= 64; ++i) {
        Slot& s = g_slots[i];
        Fake* f = s.device;
        if (!s.used || !f || !s.pipe_dci || !f->configuration || f->halted || f->slot != i) continue;
        for (u32 which = 0; which < 2 && which < s.pipes.size(); ++which) {
            const u32 dci = s.pipes[which];
            std::deque<std::vector<u8>>& from = which ? f->second : f->reports;
            for (u32 guard = 0; guard < 40; ++guard) {
                std::vector<u8> report;
                if (f->here() && f->kind == Fake::Hub) {
                    u32 bits = 0;
                    for (u32 port = 1; port <= f->ports; ++port) if (f->powered[port] && f->change[port]) bits |= 1u << port;
                    if (!bits || guard) break;
                    report = {static_cast<u8>(bits), static_cast<u8>(bits >> 8)};
                } else if (f->here()) {
                    if (from.empty()) break;
                    report = from.front();
                }
                std::deque<Queued>* q = queue_of(i, dci);
                if (!q || q->empty()) break;
                const Queued t = q->front();
                q->pop_front();
                if (!f->here() || f->fail_reports) {
                    if (f->fail_reports) --f->fail_reports;
                    f->halted = true;
                    pipe_event(c, i, dci, t.trb, 4, t.length);
                    break;
                }
                if (f->kind != Fake::Hub) from.pop_front();
                const u32 n = report.size() < t.length ? static_cast<u32>(report.size()) : t.length;
                __builtin_memcpy(reinterpret_cast<void*>(t.data), report.data(), n);
                pipe_event(c, i, dci, t.trb, n < t.length ? CC_SHORT_PACKET : CC_SUCCESS, t.length - n);
            }
            if (f->halted) break;
        }
    }
}

void drain(Controller& c) {
    static bool inside = false;
    if (inside || g_dead_controller) return;
    inside = true;
    deliver(c);
    inside = false;
}

struct Over {};
static u64 g_until = 0;
static u64 g_last_wait = 0;
static void (*g_between)() = nullptr;
void wait_for_signal(u64 ms) {
    if (g_between) g_between();
    g_last_wait = ms;
    if (g_now >= g_until) throw Over{};
    bool waiting = false;
    for (u32 i = 1; i <= 64; ++i) {
        Fake* f = g_slots[i].device;
        if (!f || !g_slots[i].pipe_dci || f->halted) continue;
        waiting = waiting || !f->reports.empty() || !f->second.empty() || !f->here();
        for (u32 port = 1; f->kind == Fake::Hub && port <= f->ports; ++port) waiting = waiting || (f->powered[port] && f->change[port]);
    }
    if (waiting) ms = 1;
    g_now += ms == ~0ull || ms > 50 ? 50 : ms ? ms : 1;
}

}

#include "../kernel/src/drivers/usbtree.cpp"

namespace xhci {
std::deque<Queued>* queue_of(u32 slot, u32 dci) {
    for (Device& d : g_dev)
        for (Pipe& p : d.pipe)
            if (d.in_use && d.slot == slot && p.dci == dci && p.ring.mem.ok()) return &g_rings[p.ring.mem.phys];
    return nullptr;
}

static void fresh(bool claim = false) {
    for (Device& d : g_dev) d.dead = true;
    tree_reset(claim);
    for (Fake* f : g_all) delete f;
    g_all.clear();
    for (auto& f : g_root) f = nullptr;
    for (u32& p : g_portsc) p = 0;
    for (Slot& s : g_slots) s = Slot{};
    for (u64& v : g_dcbaa) v = 0;
    g_ctrl[0] = Controller{};
    g_ctrl[0].used = true;
    g_ctrl[0].signals = true;
    g_ctrl[0].slots = 64;
    g_ctrl[0].ports = 8;
    g_ctrl[0].doorbells = g_bells;
    g_ctrl[0].dcbaa.virt = g_dcbaa;
    g_typed.clear();
    g_pointed.clear();
    g_pressed.clear();
    g_buffers = 0;
    g_dead_controller = g_stuck_commands = false;
    g_most_slots = 32;
    g_between = nullptr;
    g_word_head = g_word_tail = 0;
}

static void run(u64 ms) {
    g_until = g_now + ms;
    try { orbital::g_thread(nullptr); } catch (Over&) {}
}

static std::string listing() {
    Listed l[MAX_DEVICES];
    const u32 n = list(l, MAX_DEVICES);
    std::string s;
    for (u32 i = 0; i < n; ++i) s += std::string(i ? " " : "") + l[i].path;
    return s;
}
static std::string note_at(const char* path) {
    Listed l[MAX_DEVICES];
    const u32 n = list(l, MAX_DEVICES);
    for (u32 i = 0; i < n; ++i) if (std::string(l[i].path) == path) return l[i].note;
    return "";
}
static std::string words() {
    std::string s;
    for (Word w; take_word(&w);) s += std::string(w.text) + "\n";
    return s;
}

static u32 used_slots() { u32 n = 0; for (Slot& s : g_slots) n += s.used; return n; }

static void consistent(const char* when) {
    u32 slots = 0;
    for (Device& d : g_dev) {
        if (!d.in_use) continue;
        if (d.slot) {
            ++slots;
            expect(g_slots[d.slot].used, "tree: every device's slot is open");
            expect(g_dcbaa[d.slot] == d.out_context.phys, "tree: the controller knows the context of every slot");
        } else {
            expect(!d.ep0.mem.ok() && !d.small.ok() && !d.pipe[0].memory.ok() && !d.pipe[1].memory.ok() && d.pipe[0].face < 0 && !d.out_context.ok(), "tree: a device without a slot holds no memory");
        }
        if (d.place.parent >= 0 && !(d.kept && d.dead)) expect(g_dev[d.place.parent].in_use && g_dev[d.place.parent].kind == Kind::Hub, "tree: every device hangs on a hub that is there");
    }
    if (slots != used_slots()) { printf("%s: %u slots known, %u open\n", when, slots, used_slots()); expect(false, "tree: no slot is lost"); }
}

static void plain_tests() {
    (void)spawn();
    fresh();
    Fake* hub = fake(Fake::Hub, Speed::High);
    Fake* inner = fake(Fake::Hub, Speed::Full);
    Fake* board = fake(Fake::Board, Speed::Low);
    board->name = "Clicky";
    plug(hub, 5);
    plug(inner, hub, 3);
    plug(board, inner, 2);
    run(2000);
    check(listing() == "5 5.3 5.3.2" && keyboards() == 1, "a slow keyboard behind a slow hub behind a fast one is found");
    check(g_slots[hub->slot].hub && g_slots[hub->slot].hub_ports == 4 && !g_slots[board->slot].hub, "the controller is told which devices are hubs");
    check(board->boot && board->idle && board->lights == 1, "the keyboard speaks the simple protocol, reports only changes and shows its lights");
    check(words().empty(), "what was plugged in from the start is not announced");
    tap(board, 4);
    tap(board, 5, 2);
    run(200);
    check(g_typed == "aB", "keys arrive in order");
    tap(board, 0x39);
    tap(board, 4);
    run(200);
    check(g_typed == "aBA" && board->lights == 3, "caps lock lights up");

    g_typed.clear();
    board->reports.push_back({0, 0, 6, 0, 0, 0, 0, 0});
    run(1399);
    const u32 held = static_cast<u32>(g_typed.size());
    check(held >= 28 && held <= 32, "a held key repeats thirty times a second after a short wait");
    pull(board);
    run(300);
    const u32 after = static_cast<u32>(g_typed.size());
    run(2000);
    check(g_typed.size() == after && keyboards() == 0, "a key held on a keyboard that is pulled out stops");
    check(words() == "Clicky is gone\n", "the desk is told that it left");
    plug(board, inner, 2);
    run(1000);
    check(words() == "Clicky is plugged in, so type away\n", "and that it came back");
    g_typed.clear();
    tap(board, 4);
    run(100);
    check(g_typed == "a", "a keyboard that comes back starts without caps lock");
    board->fail_reports = 1;
    tap(board, 5);
    run(500);
    check(g_typed == "ab" && keyboards() == 1, "one broken transfer is repaired and no key is lost");
    board->fail_reports = 1000;
    tap(board, 6);
    run(2000);
    check(keyboards() == 0 && note_at("5.3.2") == "it stopped answering", "a keyboard that only breaks is given up, and the list says so");
    for (Fake* f : {static_cast<Fake*>(nullptr), inner}) {
        Fake* before = fake(Fake::Board);
        Fake* swapped = fake(Fake::Board);
        before->name = "Before";
        swapped->name = "Swapped";
        const auto put = [&](Fake* which) { if (f) plug(which, f, 4); else plug(which, 8); };
        put(before);
        run(1000);
        pull(before);
        put(swapped);
        run(1000);
        g_typed.clear();
        tap(swapped, 7);
        run(100);
        check(g_typed == "d" && words().find("Before is gone\nSwapped is plugged in") != std::string::npos, "one keyboard swapped for another in an instant");
        for (u32 i = 0; i < 12; ++i) { swapped->fail_reports = 1; tap(swapped, 8); run(300); }
        check(g_typed == "deeeeeeeeeeee", "an error now and then never adds up to giving up");
        g_typed.clear();
        for (u32 i = 0; i < 4; ++i) { swapped->reports.push_back({0, 0, 9, 10, 11, 12, 13, 14}); swapped->reports.push_back({0, 0, 0}); }
        for (u32 i = 0; i < 4; ++i) swapped->reports.push_back({0, 0, 4});
        run(200);
        check(g_typed == "fghijkfghijkfghijkfghijka", "a short report is read as far as it goes");
        swapped->reports.push_back({0, 0, 0});
        tap(swapped, 4);
        run(1000);
        check(g_last_wait == ~0ull, "nobody wakes up while nothing happens");
        pull(swapped);
        run(500);
        (void)words();
    }
    Fake* tiny = fake(Fake::Board);
    tiny->first_packet = 8;
    plug(tiny, 7);
    run(1000);
    check(keyboards() == 1, "a device with small first packets is asked in small packets");
    for (u32 i = 0; i < 9; ++i) { pull(tiny); run(300); plug(tiny, 7); run(1000); }
    const std::string said = words();
    check(said.size() == 4 * std::string("Fake is gone\nFake is plugged in, so type away\n").size(), "words nobody reads push out the oldest ones");
    pull(tiny);
    pull(hub);
    run(500);
    check(listing().empty() && used_slots() == 0 && g_buffers == 0, "pulling the first hub removes everything behind it and frees all memory");
    consistent("plain");
}

static void odd_tests() {
    fresh();
    Fake* board = fake(Fake::Board);
    board->refuse_address = 2;
    plug(board, 6);
    run(3000);
    check(keyboards() == 1, "a device that needs three tries gets them");
    Fake* never = fake(Fake::Board);
    never->refuse_address = 1000;
    plug(never, 7);
    run(3000);
    check(note_at("7") == "it did not accept an address" && used_slots() == 1, "a device that never answers is listed with the reason and holds no slot");
    Fake* shut = fake(Fake::Board);
    shut->stubborn = true;
    plug(shut, 8);
    run(8000);
    check(note_at("8") == "its socket would not open", "a socket that never opens is reported");
    Fake* silent = fake(Fake::Board);
    silent->fail_next = 0;
    plug(silent, 5);
    run(1000);
    silent->silent = true;
    tap(silent, 0x39);
    run(3000);
    check(note_at("5") == "it stopped answering" && keyboards() == 1, "a keyboard that goes silent is let go without holding up the others");
    g_typed.clear();
    tap(board, 4);
    run(100);
    check(g_typed == "a", "the other keyboard still types");
    Fake* mouse = fake(Fake::Mouse);
    Fake* thing = fake(Fake::Odd);
    Fake* fast = fake(Fake::Hub, Speed::Super);
    pull(never); pull(shut); pull(silent);
    run(500);
    plug(mouse, 7);
    plug(thing, 8);
    g_ctrl[0].usb3_ports[2] = 1;
    g_portsc[2] = PORT_PED | static_cast<u32>(Speed::Super) << 10;
    plug(fast, 2);
    run(3000);
    check(note_at("7") == "mouse" && note_at("8") == "nothing here can use it yet" && note_at("2").find("USB 3 half") != std::string::npos, "a simple mouse is used, an unknown device and a USB 3 hub are named and left alone");
    check(used_slots() == 2, "and hold no slot");

    fresh();
    Fake* last = fake(Fake::Hub);
    plug(last, 5);
    for (u32 i = 0; i < 6; ++i) { Fake* next = fake(Fake::Hub); plug(next, last, 1); last = next; }
    run(9000);
    check(listing() == "5 5.1 5.1.1 5.1.1.1 5.1.1.1.1 5.1.1.1.1.1" && note_at("5.1.1.1.1.1") == "too many hubs in a row", "a sixth hub in a row is refused by name");

    fresh();
    g_most_slots = 3;
    Fake* wide = fake(Fake::Hub);
    wide->ports = 15;
    plug(wide, 5);
    Fake* boards[15];
    for (u32 i = 0; i < 15; ++i) { boards[i] = fake(Fake::Board); plug(boards[i], wide, i + 1); }
    run(20000);
    check(keyboards() == 2 && note_at("5.9") == "the controller has no room for it", "a controller without room says so");
    g_most_slots = 32;
    for (u32 i = 0; i < 15; ++i) pull(boards[i]);
    run(3000);
    for (u32 i = 0; i < 15; ++i) plug(boards[i], wide, i + 1);
    run(20000);
    check(keyboards() == 15, "fifteen keyboards on one hub");
    g_typed.clear();
    for (u32 i = 0; i < 15; ++i) tap(boards[i], static_cast<u8>(4 + i));
    run(500);
    check(g_typed.size() == 15, "and each of them types");
    Fake* extra = fake(Fake::Hub);
    extra->ports = 15;
    plug(extra, 6);
    for (u32 i = 0; i < 15; ++i) plug(fake(Fake::Board), extra, i + 1);
    Fake* over = fake(Fake::Board);
    plug(over, 7);
    run(30000);
    Listed l[MAX_DEVICES];
    check(list(l, MAX_DEVICES) == MAX_DEVICES, "the thirty-third device is ignored and nothing breaks");
    g_dead_controller = true;
    run(500);
    check(keyboards() == 0 && !g_ctrl[0].used && words().find("controller stopped working") != std::string::npos, "a controller that dies takes its devices along and says so");
}

static u32 faces() { u32 n = 0; for (const Face& f : g_face) n += f.used; return n; }

static void human_tests() {
    fresh();
    Fake* plain = fake(Fake::Mouse);
    plain->name = "Plain";
    plug(plain, 5);
    run(2000);
    check(plain->boot && note_at("5") == "mouse" && keyboards() == 0 && pointers() == 1, "a mouse that does not describe itself speaks the simple protocol");
    plain->reports.push_back({1, 3, 0xFE});
    run(100);
    check(g_pointed == "move 0 3 -2;button 1 1 0;", "and it points");
    g_pointed.clear();
    pull(plain);
    run(500);
    check(g_pointed == "button 1 0 0;" && faces() == 0, "a button held on a mouse that is pulled out is let go");
    (void)words();

    Fake* fine = fake(Fake::Mouse);
    fine->told = true;
    fine->name = "Fine";
    plug(fine, 6);
    run(1000);
    check(!fine->boot && note_at("6") == "mouse" && words() == "Fine is plugged in, so point away\n", "a mouse without the simple protocol is read from its description");
    check(g_dev[0].pipe[0].facts.max_packet == 4 && g_dev[0].pipe[0].length == 8, "a report longer than a packet gets a transfer of whole packets");
    g_pointed.clear();
    fine->reports.push_back({2, 0x80, 0x2C, 0x01, 0xD4, 0xFE, 0xFF});
    run(100);
    check(g_pointed == "move 0 300 -300;button 8 1 0;wheel 0 -120 0;", "with eight buttons, long steps and a wheel");
    pull(fine);

    Fake* both = fake(Fake::Receiver);
    both->name = "Receiver";
    plug(both, 7);
    run(1000);
    check(note_at("7") == "keyboard and mouse" && keyboards() == 1 && pointers() == 1 && faces() == 2, "a receiver is a keyboard and a mouse at once");
    check(both->wishes.count(0x200) && both->wishes[0x200] == "1 " && !both->wishes.count(0x10200), "only its keyboard half is told about lights");
    g_typed.clear();
    g_pointed.clear();
    tap(both, 4);
    both->second.push_back({2, 1, 1, 0, 0, 0, 0});
    run(100);
    check(g_typed == "a" && g_pointed == "move 0 1 0;button 1 1 0;", "both halves work side by side");
    both->fail_reports = 1;
    tap(both, 5);
    both->second.push_back({2, 0, 0, 0, 0, 0, 0});
    run(500);
    check(g_typed == "ab" && g_pointed.find("button 1 0 0;") != std::string::npos, "an error in one half stops neither");
    pull(both);

    Fake* pad = fake(Fake::Pad, Speed::High);
    pad->name = "Pad";
    plug(pad, 8);
    run(1000);
    check(note_at("8") == "touchpad" && pad->wishes[0x304] == "4 3 ", "a touchpad is told to report fingers");
    g_pointed.clear();
    pad->reports.push_back({1, 0x03 | 5 << 2, 0xFF, 0x0F, 0, 0, 1});
    pad->reports.push_back({1, 0x00 | 5 << 2, 0xFF, 0x0F, 0, 0, 1});
    run(100);
    check(g_pointed == "finger 261 10000 0;fingers 1 10000 6000;fingers 0 10000 6000;", "and it does");
    pull(pad);
    run(500);
    check(faces() == 0 && g_buffers == 0 && used_slots() == 0, "nothing is left of any of them");
}

static void storage_tests() {
    fresh(true);
    Fake* hub = fake(Fake::Hub, Speed::High);
    Fake* stick = fake(Fake::Stick, Speed::High);
    Fake* board = fake(Fake::Board, Speed::High);
    plug(hub, 5);
    plug(stick, hub, 2);
    plug(board, 6);
    settle();
    check(storage_count() == 1 && storage_device(0)->place.route == 2, "a disk behind a hub is found before the start goes on");
    run(500);
    Device* kept = storage_device(0);
    Fake* late = fake(Fake::Stick, Speed::High);
    plug(late, 7);
    run(1000);
    check(storage_count() == 1 && note_at("7").find("left alone") != std::string::npos, "a disk that comes later is left alone");
    pull(hub);
    run(500);
    check(kept->dead && kept == storage_device(0) && listing() == "6 7", "a disk that is pulled out is dead and leaves the list");
    for (u32 i = 0; i < 40; ++i) {
        Fake* b = fake(Fake::Board);
        plug(b, 8);
        run(500);
        pull(b);
        run(300);
    }
    check(kept->dead && kept->kind == Kind::Storage && kept->slot == 0, "its place is never given to another device");
    fresh(false);
    plug(fake(Fake::Stick, Speed::High), 5);
    run(1000);
    check(storage_count() == 0 && used_slots() == 0 && note_at("5").find("storage=usb") != std::string::npos, "without storage=usb no disk is touched");
}

static void stuck_test() {
    fresh();
    Fake* board = fake(Fake::Board);
    plug(board, 5);
    run(1000);
    const long held = g_buffers;
    g_stuck_commands = true;
    pull(board);
    run(500);
    check(held > 0 && g_buffers == held && listing().empty(), "memory a silent controller may still write to is never given back");
}

static void random_tests() {
    u64 typed = 0;
    for (u32 seed = 1; seed <= 400 && !g_failures; ++seed) {
        g_dice = seed * 7919;
        fresh();
        const bool wild = seed % 3 == 0;
        std::vector<Fake*> out;
        for (u32 i = 0; i < 10; ++i) {
            const u32 k = roll(10);
            const Fake::Kind rare[] = {Fake::Stick, Fake::Mouse, Fake::Receiver, Fake::Pad};
            Fake* f = fake(k < 4 ? Fake::Hub : k < 7 ? Fake::Board : rare[roll(4)], static_cast<Speed>(1 + roll(3)));
            f->told = roll(2);
            if (f->kind == Fake::Hub && f->speed == Speed::Low) f->speed = Speed::High;
            f->ports = 1 + roll(7);
            f->lies = wild && !roll(3);
            out.push_back(f);
        }
        for (u32 turn = 0; turn < 60; ++turn) {
            Fake* f = out[roll(static_cast<u32>(out.size()))];
            if (f->port) {
                if (roll(2)) pull(f);
                else if (f->kind == Fake::Board) f->fail_reports = roll(3);
                else if (f->kind != Fake::Hub && f->kind != Fake::Stick && roll(2)) {
                    for (u32 n = roll(6); n--;) {
                        std::vector<u8> r(roll(24));
                        for (u8& x : r) x = static_cast<u8>(roll(256));
                        if (!r.empty() && roll(4)) r[0] = static_cast<u8>(1 + roll(2));
                        (roll(2) ? f->reports : f->second).push_back(r);
                    }
                }
                else f->fail_next = roll(3);
            } else {
                const bool root = !roll(3);
                Fake* hub = out[roll(static_cast<u32>(out.size()))];
                bool loop = false;
                for (Fake* x = hub; x; x = x->up) loop = loop || x == f;
                const u32 port = 1 + roll(root ? 8 : hub->ports);
                if (root && !g_root[port]) plug(f, port);
                else if (!root && !loop && hub->kind == Fake::Hub && !hub->below[port] && hub->speed != Speed::Low && !(f->speed == Speed::High && hub->speed == Speed::Full)) plug(f, hub, port);
            }
            run(roll(4) ? roll(120) : 1500);
            consistent("random");
        }
        for (Fake* f : out) { f->fail_next = f->fail_reports = 0; f->reports.clear(); f->second.clear(); }
        if (!wild) {
            run(6000);
            for (Fake* f : out) {
                u32 deep = 0;
                bool sound = f->here();
                for (Fake* x = f; x->up; x = x->up) { ++deep; sound = sound && x->up->slot; }
                if (f->kind != Fake::Board || !sound || deep > 5 || !f->slot) continue;
                g_typed.clear();
                tap(f, 4);
                run(100);
                if (g_typed != "a" && g_typed != "A") { printf("seed %u: typed '%s'\n", seed, g_typed.c_str()); expect(false, "tree: a keyboard still types after all that"); }
                ++typed;
            }
        }
        for (Fake* f : out) { f->lies = false; if (f->port) pull(f); }
        run(4000);
        consistent("end");
        for (const auto& [what, pressed] : g_pressed) if (pressed) { printf("seed %u: %x is still pressed\n", seed, what); expect(false, "tree: nothing stays pressed once everything is pulled out"); }
        if (g_buffers || faces() || used_slots() || !listing().empty()) { printf("seed %u: %ld buffers, %u slots, '%s'\n", seed, g_buffers, used_slots(), listing().c_str()); expect(false, "tree: nothing is left once everything is pulled out"); }
    }
    printf("%lu keyboards typed after a random life\n", static_cast<unsigned long>(typed));
    check(typed > 200, "400 random lives of a USB tree, a third of them with devices that lie");
}

}

int main() {
    xhci::plain_tests();
    xhci::odd_tests();
    xhci::human_tests();
    xhci::storage_tests();
    xhci::stuck_test();
    xhci::random_tests();
    if (!g_failures) printf("all usbtree host tests passed\n");
    return g_failures ? 1 : 0;
}
