#include "xhci_internal.hpp"
#include <cosmos/pci.hpp>
#include <cosmos/vmm.hpp>
#include <cosmos/cpu.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/timesrc.hpp>
#include <cosmos/nsclock.hpp>
#include <cosmos/idt.hpp>
#include <cosmos/apic.hpp>

namespace xhci {

namespace {

constexpr u32 RING_TRBS = 256;
constexpr u32 EVENT_TRBS = 256;
constexpr u32 MAP_BYTES = 0x20000;

constexpr u32 TRB_SETUP = 2;
constexpr u32 TRB_DATA = 3;
constexpr u32 TRB_STATUS = 4;
constexpr u32 TRB_LINK = 6;
constexpr u32 TRB_RESET_ENDPOINT = 14;
constexpr u32 TRB_SET_TR_DEQUEUE = 16;
constexpr u32 EVT_TRANSFER = 32;
constexpr u32 EVT_COMMAND = 33;
constexpr u32 EVT_PORT = 34;

constexpr u32 CC_STALL = 6;
constexpr u32 CC_CONTEXT_STATE_ERROR = 19;

constexpr u32 CTRL_CYCLE = 1u << 0;
constexpr u32 CTRL_TC = 1u << 1;
constexpr u32 CTRL_IDT = 1u << 6;

constexpr u32 USBCMD_RS = 1u << 0;
constexpr u32 USBCMD_HCRST = 1u << 1;
constexpr u32 USBCMD_INTE = 1u << 2;
constexpr u32 USBSTS_HCH = 1u << 0;
constexpr u32 USBSTS_HSE = 1u << 2;
constexpr u32 USBSTS_EINT = 1u << 3;
constexpr u32 USBSTS_CNR = 1u << 11;
constexpr u32 USBSTS_HCE = 1u << 12;
constexpr u32 INTERRUPTER = 0x20;
constexpr u32 IMAN_PENDING = 1u << 0;
constexpr u32 IMAN_ENABLED = 1u << 1;
constexpr u32 IMOD_ONE_MS = 4000;
constexpr u32 POLL_MS = 8;
constexpr u32 POWER_UP_MS = 100;

constexpr u32 PORT_RO_MASK = (1u << 0) | (1u << 3) | (0xFu << 10) | (1u << 30);
constexpr u32 PORT_RWS_MASK = (0xFu << 5) | (1u << 9) | (0x3u << 14) | (0x7u << 25);

u64 g_hhdm = 0;
ControllerInfo g_info[MAX_CONTROLLERS];
bool g_threaded = false;
u32 g_signal = 0;
orbital::WaitQueue g_wait;

bool signalled(void*) { return __atomic_load_n(&g_signal, __ATOMIC_ACQUIRE) != 0; }

void signal() {
    __atomic_store_n(&g_signal, 1u, __ATOMIC_RELEASE);
    g_wait.wake_one();
}

void barrier() { asm volatile("" ::: "memory"); }

void wr64(volatile u8* base, u32 off, u64 v) {
    wr32(base, off, static_cast<u32>(v));
    wr32(base, off + 4, static_cast<u32>(v >> 32));
}

bool wait_until(volatile u8* base, u32 off, u32 mask, u32 value, u32 timeout_ms) {
    u64 end = now_ms() + timeout_ms;
    for (;;) {
        if ((rd32(base, off) & mask) == value) return true;
        if (now_ms() >= end) return false;
        asm volatile("pause" ::: "memory");
    }
}

bool map_region(u64 phys_base, u32 bytes) {
    for (u64 off = 0; off < bytes; off += 0x1000) {
        u64 page = phys_base + off;
        if (!constellation::map_4k(g_hhdm + page, page, constellation::WRITABLE | constellation::NO_CACHE | constellation::NO_EXECUTE))
            return false;
    }
    return true;
}

Trb* ring_trbs(Ring& r) { return static_cast<Trb*>(r.mem.virt); }

bool poll_event(Controller& c, Trb& out) {
    Trb* ev = static_cast<Trb*>(c.events.virt);
    const volatile Trb* t = &ev[c.event_dequeue];
    u32 control = t->control;
    if (((control & CTRL_CYCLE) != 0) != (c.event_cycle != 0)) return false;
    barrier();
    out.param = t->param;
    out.status = t->status;
    out.control = control;
    ++c.event_dequeue;
    if (c.event_dequeue == EVENT_TRBS) {
        c.event_dequeue = 0;
        c.event_cycle ^= 1;
    }
    u64 erdp = c.events.phys + static_cast<u64>(c.event_dequeue) * sizeof(Trb);
    wr64(c.rt, 0x20 + 0x18, erdp | (1u << 3));
    return true;
}

void dispatch(Controller& c, const Trb& ev) {
    const u32 type = (ev.control >> 10) & 0x3F;
    const u32 code = ev.status >> 24;
    const u32 residual = ev.status & 0xFFFFFF;
    if (type == EVT_COMMAND) {
        if (!c.command.active || ev.param != c.command.final_phys) return;
        c.command.code = code;
        c.command.slot = ev.control >> 24;
        c.command.done = true;
        return;
    }
    if (type == EVT_PORT) {
        const u32 port = (ev.param >> 24) & 0xFF;
        if (port == 0 || port > c.ports) return;
        c.port_due[port] = now_ms();
        signal();
        return;
    }
    if (type != EVT_TRANSFER) return;
    const u32 slot = ev.control >> 24;
    const u32 dci = (ev.control >> 16) & 0x1F;
    if (pipe_owns(c, slot, dci)) {
        pipe_event(c, slot, dci, ev.param, code, residual);
        return;
    }
    Awaited& w = c.transfer;
    if (!w.active || w.done || slot != w.slot || dci != w.dci) return;
    if (was_stopped(code)) return;
    if (ev.param == w.data_phys) w.residual = residual;
    const bool good = code == CC_SUCCESS || code == CC_SHORT_PACKET;
    if (good && ev.param != w.final_phys) return;
    w.code = code;
    w.done = true;
}

bool wait_for(Controller& c, Awaited& w, u32 timeout_ms) {
    const u64 end = now_ms() + timeout_ms;
    for (;;) {
        drain(c);
        if (w.done) break;
        if (now_ms() >= end) break;
        asm volatile("pause" ::: "memory");
    }
    w.active = false;
    return w.done;
}

struct TransferWait {
    u32 code;
    u32 residual;
    bool timed_out;
};

void await_transfer(Controller& c, u32 slot, u32 dci, u64 final_phys, u64 data_phys) {
    c.transfer = Awaited{true, false, slot, dci, final_phys, data_phys, 0, 0};
}

TransferWait wait_transfer(Controller& c, u32 timeout_ms) {
    const bool done = wait_for(c, c.transfer, timeout_ms);
    return TransferWait{c.transfer.code, c.transfer.residual, !done};
}

Result map_code(const TransferWait& w) {
    if (w.timed_out) return Result::Timeout;
    if (w.code == CC_SUCCESS || w.code == CC_SHORT_PACKET) return Result::Ok;
    if (w.code == CC_STALL) return Result::Stall;
    return Result::Error;
}

Result control_locked(Controller& c, Device& d, const usbproto::Setup& s, u32 length, bool in, u32* actual, u32 timeout_ms) {
    u64 setup_word = 0;
    __builtin_memcpy(&setup_word, &s, sizeof(setup_word));
    u32 trt = length == 0 ? 0 : (in ? 3 : 2);
    ring_push(d.ep0, setup_word, 8, (TRB_SETUP << 10) | CTRL_IDT | (trt << 16));
    u64 data_phys = 0;
    if (length) data_phys = ring_push(d.ep0, d.small.phys, length, (TRB_DATA << 10) | (in ? (1u << 16) : 0) | CTRL_ISP);
    bool status_in = !(in && length > 0);
    u64 status_phys = ring_push(d.ep0, 0, 0, (TRB_STATUS << 10) | (status_in ? (1u << 16) : 0) | CTRL_IOC);
    barrier();
    await_transfer(c, d.slot, 1, status_phys, data_phys ? data_phys : status_phys);
    c.doorbells[d.slot] = 1;
    TransferWait w = wait_transfer(c, timeout_ms);
    Result r = map_code(w);
    if (r == Result::Timeout) d.dead = true;
    if ((r == Result::Stall || r == Result::Error) && !reset_endpoint(c, d, d.ep0, 1)) d.dead = true;
    if (r == Result::Ok && actual) *actual = length > w.residual ? length - w.residual : 0;
    return r;
}

Result bulk_locked(Controller& c, Device& d, bool in, u32 length, u32* actual, u32 timeout_ms) {
    Ring& ring = in ? d.bulk_in : d.bulk_out;
    u32 dci = in ? d.in_dci : d.out_dci;
    u64 phys = ring_push(ring, d.bounce.phys, length, (TRB_NORMAL << 10) | CTRL_IOC | CTRL_ISP);
    barrier();
    await_transfer(c, d.slot, dci, phys, phys);
    c.doorbells[d.slot] = dci;
    TransferWait w = wait_transfer(c, timeout_ms);
    Result r = map_code(w);
    if (r == Result::Timeout) d.dead = true;
    if (r == Result::Ok && actual) *actual = length > w.residual ? length - w.residual : 0;
    return r;
}

Controller& ctrl_of(Device& d) { return g_ctrl[d.place.controller]; }

bool take_ownership(Controller& c, bool* took) {
    u32 xecp = (c.hccparams1 >> 16) & 0xFFFF;
    u32 off = xecp * 4;
    for (int guard = 0; guard < 64 && xecp && off + 8 <= MAP_BYTES; ++guard) {
        u32 hdr = rd32(c.cap, off);
        u32 id = hdr & 0xFF;
        if (id == 1) {
            u32 legacy = rd32(c.cap, off);
            if (legacy & (1u << 16)) {
                wr32(c.cap, off, legacy | (1u << 24));
                if (!wait_until(c.cap, off, 1u << 16, 0, 1500)) wr32(c.cap, off, rd32(c.cap, off) & ~(1u << 16));
                *took = true;
            }
            u32 ctl = rd32(c.cap, off + 4);
            ctl &= ~((1u << 0) | (1u << 4) | (0x7u << 13));
            ctl |= 0x7u << 29;
            wr32(c.cap, off + 4, ctl);
        } else if (id == 2 && off + 16 <= MAP_BYTES) {
            u32 major = (hdr >> 24) & 0xFF;
            u32 d2 = rd32(c.cap, off + 8);
            u32 first = d2 & 0xFF, count = (d2 >> 8) & 0xFF;
            u32 d3 = rd32(c.cap, off + 12);
            for (u32 p = first; p < first + count && p < 256; ++p) {
                c.usb3_ports[p] = major >= 3 ? 1 : 0;
                c.slot_types[p] = static_cast<u8>(d3 & 0x1F);
            }
        }
        u32 next = (hdr >> 8) & 0xFF;
        if (!next) break;
        off += next * 4;
    }
    return true;
}

void free_controller(Controller& c) {
    ring_free(c.commands);
    if (c.events.ok()) dma::release(c.events);
    if (c.erst.ok()) dma::release(c.erst);
    if (c.dcbaa.ok()) dma::release(c.dcbaa);
    if (c.scratch_array.ok()) dma::release(c.scratch_array);
    if (c.scratch_pages.ok()) dma::release(c.scratch_pages);
    c.events = c.erst = c.dcbaa = c.scratch_array = c.scratch_pages = dma::Buffer{};
}

void isr(idt::Frame*) {
    apic::eoi();
    for (Controller& c : g_ctrl) {
        if (!c.used || !c.signals) continue;
        if (rd32(c.op, 0x04) & USBSTS_EINT) wr32(c.op, 0x04, USBSTS_EINT);
        wr32(c.rt, INTERRUPTER, IMAN_PENDING | IMAN_ENABLED);
    }
    signal();
}

bool start(const pci::Device& dev, u32 index) {
    Controller& c = g_ctrl[index];
    c = Controller{};
    ControllerInfo& info = g_info[index];
    info = ControllerInfo{};
    info.vendor = dev.vendor_id;
    info.device = dev.device_id;
    info.bus = dev.addr.bus;
    info.slot = dev.addr.device;
    info.function = dev.addr.function;
    info.status = "not started";
    info.signals = "";

    u16 command_reg = pci::read16(dev.addr, 0x04);
    pci::write16(dev.addr, 0x04, static_cast<u16>(command_reg | 0x0406));
    u64 bar = pci::bar_address(dev.addr, 0);
    if (bar == 0 || !map_region(bar, MAP_BYTES)) {
        info.status = "BAR 0 could not be mapped";
        return false;
    }
    c.cap = reinterpret_cast<volatile u8*>(g_hhdm + bar);
    u32 caplength = *c.cap;
    c.hcsparams1 = rd32(c.cap, 0x04);
    c.hcsparams2 = rd32(c.cap, 0x08);
    c.hccparams1 = rd32(c.cap, 0x10);
    u32 dboff = rd32(c.cap, 0x14) & ~3u;
    u32 rtsoff = rd32(c.cap, 0x18) & ~0x1Fu;
    if (caplength < 0x20 || caplength > 0x100 || dboff + 0x400 > MAP_BYTES || rtsoff + 0x40 > MAP_BYTES || rd32(c.cap, 0) == 0xFFFFFFFFu) {
        info.status = "implausible capability registers";
        return false;
    }
    c.op = c.cap + caplength;
    c.rt = c.cap + rtsoff;
    c.doorbells = reinterpret_cast<volatile u32*>(c.cap + dboff);
    c.slots = c.hcsparams1 & 0xFF;
    c.ports = (c.hcsparams1 >> 24) & 0xFF;
    c.context_size = (c.hccparams1 & (1u << 2)) ? 64 : 32;
    info.ports = c.ports;
    info.slots = c.slots;
    info.context64 = c.context_size == 64;
    if (c.slots == 0 || c.ports == 0 || 0x400 + c.ports * 0x10 > MAP_BYTES) {
        info.status = "implausible port or slot count";
        return false;
    }
    if (!(rd32(c.op, 0x08) & 1)) {
        info.status = "controller does not support 4 KiB pages";
        return false;
    }

    bool took = false;
    take_ownership(c, &took);
    info.took_over_from_firmware = took;

    u32 cmd = rd32(c.op, 0x00);
    if (rd32(c.op, 0x04) & USBSTS_HCH) cmd &= ~USBCMD_RS;
    else {
        wr32(c.op, 0x00, cmd & ~USBCMD_RS);
        if (!wait_until(c.op, 0x04, USBSTS_HCH, USBSTS_HCH, 500)) {
            info.status = "controller would not halt";
            return false;
        }
    }
    wr32(c.op, 0x00, USBCMD_HCRST);
    if (!wait_until(c.op, 0x00, USBCMD_HCRST, 0, 1500) || !wait_until(c.op, 0x04, USBSTS_CNR, 0, 1500)) {
        info.status = "controller reset timed out";
        return false;
    }

    if (c.slots > 64) c.slots = 64;
    wr32(c.op, 0x38, c.slots);

    c.dcbaa = dma::alloc((c.slots + 1) * 8);
    c.events = dma::alloc(EVENT_TRBS * sizeof(Trb));
    c.erst = dma::alloc(64);
    if (!c.dcbaa.ok() || !c.events.ok() || !c.erst.ok() || !ring_init(c.commands)) {
        info.status = "out of DMA memory";
        free_controller(c);
        return false;
    }

    u32 scratch = ((c.hcsparams2 >> 21) & 0x1F) << 5 | ((c.hcsparams2 >> 27) & 0x1F);
    if (scratch) {
        c.scratch_array = dma::alloc(scratch * 8);
        c.scratch_pages = dma::alloc(static_cast<u64>(scratch) * 4096);
        if (!c.scratch_array.ok() || !c.scratch_pages.ok()) {
            info.status = "out of DMA memory for the scratchpad";
            free_controller(c);
            return false;
        }
        for (u32 i = 0; i < scratch; ++i) static_cast<u64*>(c.scratch_array.virt)[i] = c.scratch_pages.phys + static_cast<u64>(i) * 4096;
        static_cast<u64*>(c.dcbaa.virt)[0] = c.scratch_array.phys;
    }
    wr64(c.op, 0x30, c.dcbaa.phys);
    wr64(c.op, 0x18, c.commands.mem.phys | 1);

    u64* seg = static_cast<u64*>(c.erst.virt);
    seg[0] = c.events.phys;
    seg[1] = EVENT_TRBS;
    wr32(c.rt, 0x20 + 0x08, 1);
    wr64(c.rt, 0x20 + 0x18, c.events.phys);
    wr64(c.rt, 0x20 + 0x10, c.erst.phys);
    c.event_dequeue = 0;
    c.event_cycle = 1;
    const pci::Message message = pci::send_messages(dev.addr, g_hhdm, idt::VEC_USB);
    c.signals = message != pci::Message::None;
    info.signals = message == pci::Message::MsiX ? "MSI-X" : message == pci::Message::Msi ? "MSI" : "polled";
    if (c.signals) {
        idt::set_handler(idt::VEC_USB, &isr);
        wr32(c.rt, INTERRUPTER + 0x04, IMOD_ONE_MS);
        wr32(c.rt, INTERRUPTER + 0x00, IMAN_PENDING | IMAN_ENABLED);
    } else {
        wr32(c.rt, INTERRUPTER + 0x00, 0);
    }

    wr32(c.op, 0x00, USBCMD_RS | (c.signals ? USBCMD_INTE : 0));
    if (!wait_until(c.op, 0x04, USBSTS_HCH, 0, 500)) {
        info.status = "controller would not run";
        free_controller(c);
        return false;
    }
    c.used = true;
    info.started = true;
    info.status = "running";

    for (u32 port = 1; port <= c.ports; ++port) {
        const u32 off = PORT_REGS + (port - 1) * 0x10;
        const u32 v = rd32(c.op, off);
        if (!(v & PORT_PP)) wr32(c.op, off, portsc_neutral(v) | PORT_PP);
        c.port_due[port] = now_ms() + (v & PORT_PP ? 1 : POWER_UP_MS);
    }
    return true;
}

struct ScanCtx {
    u32 found = 0;
    pci::Device devices[MAX_CONTROLLERS];
};

void scan_cb(const pci::Device& d, void* ctx) {
    ScanCtx* s = static_cast<ScanCtx*>(ctx);
    if (d.class_code == 0x0C && d.subclass == 0x03 && d.prog_if == 0x30 && s->found < MAX_CONTROLLERS) s->devices[s->found++] = d;
}

}

Controller g_ctrl[MAX_CONTROLLERS];
u32 g_ctrl_count = 0;
orbital::Mutex g_io;

u64 now_ms() {
    if (g_threaded) return nsclock::now() / 1000000;
    const u64 khz = timesrc::tsc_khz();
    return cpu::rdtsc() / (khz ? khz : 2000000);
}

void pause_ms(u32 ms) {
    if (g_threaded) { orbital::sleep_ms(ms); return; }
    const u64 end = now_ms() + ms;
    while (now_ms() < end) asm volatile("pause" ::: "memory");
}

void clock_moved_to_thread() { g_threaded = true; }

u32 rd32(volatile u8* base, u32 off) { return *reinterpret_cast<volatile u32*>(base + off); }
void wr32(volatile u8* base, u32 off, u32 v) { *reinterpret_cast<volatile u32*>(base + off) = v; }

u32 portsc_neutral(u32 v) { return v & (PORT_RO_MASK | PORT_RWS_MASK); }

bool ring_init(Ring& r) {
    r.mem = dma::alloc(RING_TRBS * sizeof(Trb));
    if (!r.mem.ok()) return false;
    r.enqueue = 0;
    r.cycle = 1;
    Trb* t = ring_trbs(r);
    t[RING_TRBS - 1].param = r.mem.phys;
    t[RING_TRBS - 1].status = 0;
    t[RING_TRBS - 1].control = (TRB_LINK << 10) | CTRL_TC;
    return true;
}

void ring_free(Ring& r) {
    if (r.mem.ok()) dma::release(r.mem);
    r = Ring{};
}

u64 ring_push(Ring& r, u64 param, u32 status, u32 control) {
    Trb* t = ring_trbs(r);
    Trb& slot = t[r.enqueue];
    slot.param = param;
    slot.status = status;
    barrier();
    slot.control = control | (r.cycle ? CTRL_CYCLE : 0);
    barrier();
    u64 phys = r.mem.phys + static_cast<u64>(r.enqueue) * sizeof(Trb);
    ++r.enqueue;
    if (r.enqueue == RING_TRBS - 1) {
        Trb& link = t[RING_TRBS - 1];
        link.control = (link.control & ~CTRL_CYCLE) | (r.cycle ? CTRL_CYCLE : 0);
        barrier();
        r.enqueue = 0;
        r.cycle ^= 1;
    }
    return phys;
}

void drain(Controller& c) {
    Trb ev;
    for (u32 n = 0; n < EVENT_TRBS && poll_event(c, ev); ++n) dispatch(c, ev);
}

bool failed(Controller& c) {
    const u32 status = rd32(c.op, 0x04);
    return status == 0xFFFFFFFFu || (status & (USBSTS_HSE | USBSTS_HCE | USBSTS_HCH)) != 0;
}

bool command(Controller& c, u64 param, u32 status, u32 control, u32* code, u32* slot_out, u32 timeout_ms) {
    c.command = Awaited{true, false, 0, 0, ring_push(c.commands, param, status, control), 0, 0, 0};
    barrier();
    c.doorbells[0] = 0;
    const bool done = wait_for(c, c.command, timeout_ms);
    if (code) *code = done ? c.command.code : 0xFFFF;
    if (slot_out) *slot_out = c.command.slot;
    return done && c.command.code == CC_SUCCESS;
}

u32* ctx_dword(Controller& c, void* base, u32 index) {
    return reinterpret_cast<u32*>(static_cast<u8*>(base) + static_cast<u64>(index) * c.context_size);
}

bool reset_endpoint(Controller& c, Device& d, Ring& ring, u32 dci) {
    u32 code = 0;
    bool ok = command(c, 0, 0, (TRB_RESET_ENDPOINT << 10) | (static_cast<u32>(d.slot) << 24) | (dci << 16), &code, nullptr);
    if (!ok && code != CC_CONTEXT_STATE_ERROR) return false;
    u64 dq = ring.mem.phys + static_cast<u64>(ring.enqueue) * sizeof(Trb);
    ok = command(c, dq | (ring.cycle ? 1 : 0), 0, (TRB_SET_TR_DEQUEUE << 10) | (static_cast<u32>(d.slot) << 24) | (dci << 16), &code, nullptr);
    return ok || code == CC_CONTEXT_STATE_ERROR;
}

Result request(Controller& c, Device& d, u8 type, u8 code, u16 value, u16 index, u16 length, u32* actual) {
    const usbproto::Setup s = usbproto::setup_packet(type, code, value, index, length);
    return control_locked(c, d, s, length, (type & 0x80) != 0, actual, 1500);
}

void wait_for_signal(u64 ms) {
    bool polled = false;
    for (u32 i = 0; i < g_ctrl_count; ++i) polled = polled || (g_ctrl[i].used && !g_ctrl[i].signals);
    if (polled && ms > POLL_MS) ms = POLL_MS;
    if (ms == ~0ull) g_wait.wait_until(&signalled, nullptr);
    else if (ms) (void)g_wait.wait_until_for(&signalled, nullptr, ms);
    __atomic_store_n(&g_signal, 0u, __ATOMIC_RELEASE);
}

bool on_this_machine() {
    ScanCtx scan;
    pci::scan(&scan_cb, &scan);
    return scan.found > 0;
}

bool init(u64 hhdm_offset, bool claim_storage) {
    g_hhdm = hhdm_offset;
    g_ctrl_count = 0;
    tree_reset(claim_storage);
    ScanCtx scan;
    pci::scan(&scan_cb, &scan);
    bool any = false;
    for (u32 i = 0; i < scan.found; ++i) {
        g_io.lock();
        any = start(scan.devices[i], g_ctrl_count) || any;
        g_io.unlock();
        const ControllerInfo& info = g_info[g_ctrl_count];
        serial::printf("[xhci] %x:%x at %u:%u.%u: %s%s, %u port(s), %u slot(s), %u-byte contexts, %s\n", static_cast<unsigned>(info.vendor),
                        static_cast<unsigned>(info.device), static_cast<unsigned>(info.bus), static_cast<unsigned>(info.slot),
                        static_cast<unsigned>(info.function), info.status, info.took_over_from_firmware ? " (taken over from the firmware)" : "",
                        info.ports, info.slots, info.context64 ? 64u : 32u, info.signals);
        ++g_ctrl_count;
    }
    return any;
}

u32 controller_count() { return g_ctrl_count; }
const ControllerInfo& controller(u32 index) { return g_info[index < MAX_CONTROLLERS ? index : 0]; }

Result control(Device& dev, const usbproto::Setup& setup, void* data, u32 length, u32* actual, u32 timeout_ms) {
    if (length > SMALL_BYTES) return Result::Error;
    g_io.lock();
    if (dev.dead) { g_io.unlock(); return Result::Disconnected; }
    bool in = (setup.request_type & 0x80) != 0;
    if (!in && length) __builtin_memcpy(dev.small.virt, data, length);
    Result r = control_locked(ctrl_of(dev), dev, setup, length, in, actual, timeout_ms);
    if (r == Result::Ok && in && length && data) {
        u32 n = actual ? *actual : length;
        __builtin_memcpy(data, dev.small.virt, n < length ? n : length);
    }
    g_io.unlock();
    return r;
}

Result bulk_out(Device& dev, const void* data, u32 length, u32 timeout_ms) {
    if (length == 0 || length > BOUNCE_BYTES) return Result::Error;
    g_io.lock();
    if (dev.dead) { g_io.unlock(); return Result::Disconnected; }
    __builtin_memcpy(dev.bounce.virt, data, length);
    Result r = bulk_locked(ctrl_of(dev), dev, false, length, nullptr, timeout_ms);
    g_io.unlock();
    return r;
}

Result bulk_in(Device& dev, void* data, u32 length, u32* actual, u32 timeout_ms) {
    if (length == 0 || length > BOUNCE_BYTES) return Result::Error;
    g_io.lock();
    if (dev.dead) { g_io.unlock(); return Result::Disconnected; }
    u32 got = 0;
    Result r = bulk_locked(ctrl_of(dev), dev, true, length, &got, timeout_ms);
    if (r == Result::Ok) __builtin_memcpy(data, dev.bounce.virt, got < length ? got : length);
    if (actual) *actual = got;
    g_io.unlock();
    return r;
}

bool clear_halt(Device& dev, bool in) {
    g_io.lock();
    if (dev.dead) { g_io.unlock(); return false; }
    Controller& c = ctrl_of(dev);
    Ring& ring = in ? dev.bulk_in : dev.bulk_out;
    u32 dci = in ? dev.in_dci : dev.out_dci;
    bool ok = reset_endpoint(c, dev, ring, dci);
    if (ok) {
        u8 address = static_cast<u8>((in ? 0x80 : 0x00) | (in ? dev.storage.bulk_in : dev.storage.bulk_out));
        ok = request(c, dev, 0x02, usbproto::REQ_CLEAR_FEATURE, 0, address, 0) == Result::Ok;
    }
    g_io.unlock();
    return ok;
}

}
