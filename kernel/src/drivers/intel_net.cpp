#include <cosmos/apic.hpp>
#include <cosmos/cpu.hpp>
#include <cosmos/dma.hpp>
#include <cosmos/idt.hpp>
#include <cosmos/netcard.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/timesrc.hpp>
#include <cosmos/vmm.hpp>

namespace netcard {

namespace {

constexpr u16 VENDOR = 0x8086;
struct Known { u16 id; const char* name; };
constexpr u16 ID_82574 = 0x10D3;
constexpr Known KNOWN[] = { { 0x100E, "Intel 82540EM" }, { 0x100F, "Intel 82545EM" }, { 0x1008, "Intel 82544GC" }, { ID_82574, "Intel 82574L" } };

constexpr u32 MAP_BYTES = 0x20000;
constexpr u32 CTRL = 0x0000, STATUS = 0x0008, ICR = 0x00C0, ITR = 0x00C4, IMS = 0x00D0, IMC = 0x00D8;
constexpr u32 RCTL = 0x0100, TCTL = 0x0400, TIPG = 0x0410;
constexpr u32 RDBAL = 0x2800, RDBAH = 0x2804, RDLEN = 0x2808, RDH = 0x2810, RDT = 0x2818;
constexpr u32 TDBAL = 0x3800, TDBAH = 0x3804, TDLEN = 0x3808, TDH = 0x3810, TDT = 0x3818, TXDCTL = 0x3828;
constexpr u32 RFCTL = 0x5008, MTA = 0x5200, RAL = 0x5400, RAH = 0x5404;
constexpr u32 FLOW[] = { 0x0028, 0x002C, 0x0030, 0x0170 };

constexpr u32 CTRL_LINK_RESET = 1u << 3, CTRL_SET_LINK_UP = 1u << 6, CTRL_INVERT = 1u << 7, CTRL_RESET = 1u << 26, CTRL_PHY_RESET = 1u << 31;
constexpr u32 STATUS_LINK = 1u << 1;
constexpr u32 IRQ_SENT = 1u << 0, IRQ_LINK = 1u << 2, IRQ_LOW = 1u << 4, IRQ_OVERRUN = 1u << 6, IRQ_RECEIVED = 1u << 7;
constexpr u32 RCTL_ON = 1u << 1, RCTL_BROADCAST = 1u << 15, RCTL_STRIP_CRC = 1u << 26;
constexpr u32 TCTL_ON = 1u << 1, TCTL_PAD = 1u << 3, TCTL_COLLISIONS = 15u << 4 | 64u << 12;
constexpr u32 TIPG_COPPER = 10u | 8u << 10 | 6u << 20;
constexpr u32 COUNT_DESCRIPTORS = 1u << 22;
constexpr u32 QUARTER_MS = 976;
constexpr u8 DONE = 1, END = 2;
constexpr u8 SEND_END = 1, SEND_CRC = 2, SEND_REPORT = 8;
constexpr u32 ENTRIES = 256;
constexpr u32 BUFFER_BYTES = 2048;

struct Incoming { u64 address; u16 length, checksum; u8 status, errors; u16 special; };
struct Outgoing { u64 address; u16 length; u8 offset, command, status, start; u16 special; };
static_assert(sizeof(Incoming) == 16 && sizeof(Outgoing) == 16);

void fence() { __atomic_thread_fence(__ATOMIC_SEQ_CST); }

void pause_us(u64 us) {
    const u64 khz = timesrc::tsc_khz();
    for (const u64 end = cpu::rdtsc() + us * (khz ? khz : 4000000) / 1000; cpu::rdtsc() < end;) asm volatile("pause");
}

class IntelCard final : public Card {
public:
    const char* model() const override { return name_; }
    const char* signals() const override { return messages_ ? "MSI" : "polled"; }

    void interrupted() { (void)get(ICR); }

    bool start(pci::Address a, u64 hhdm, const Known& known);

protected:
    bool arrived() override { return in_[next_in_].status & DONE; }

    bool take(u8* out, u32* length) override {
        while (in_[next_in_].status & DONE) {
            fence();
            volatile Incoming& d = in_[next_in_];
            const u32 bytes = d.length;
            const bool good = !dropping_ && (d.status & END) && !d.errors && bytes >= LEAST_FRAME && bytes <= MOST_FRAME;
            if (good) {
                *length = bytes;
                memcpy(out, buffer(in_buffers_, next_in_), bytes);
            } else {
                ++spoiled;
            }
            dropping_ = !(d.status & END);
            d.status = 0;
            next_in_ = (next_in_ + 1) % ENTRIES;
            ++returned_;
            if (returned_ >= ENTRIES / 8) received_all();
            if (good) return true;
        }
        return false;
    }

    void received_all() override {
        if (!returned_) return;
        returned_ = 0;
        fence();
        set(RDT, (next_in_ + ENTRIES - 1) % ENTRIES);
    }

    bool room() override {
        while (waiting_ && (out_[oldest_].status & DONE)) {
            oldest_ = (oldest_ + 1) % ENTRIES;
            --waiting_;
        }
        return waiting_ < ENTRIES - 1;
    }

    void call_when_room() override {
        if (messages_) set(IMS, IRQ_SENT);
    }

    void put(const u8* frame, u32 length) override {
        memcpy(buffer(out_buffers_, next_out_), frame, length);
        volatile Outgoing& d = out_[next_out_];
        d.length = static_cast<u16>(length);
        d.status = 0;
        d.command = SEND_END | SEND_CRC | SEND_REPORT;
        next_out_ = (next_out_ + 1) % ENTRIES;
        ++waiting_;
    }

    void sent_all() override {
        if (messages_) set(IMC, IRQ_SENT);
        fence();
        set(TDT, next_out_);
    }

    bool linked() override { return get(STATUS) & STATUS_LINK; }

private:
    u32 get(u32 off) const { return *reinterpret_cast<volatile u32*>(regs_ + off); }
    void set(u32 off, u32 v) { *reinterpret_cast<volatile u32*>(regs_ + off) = v; }
    static u8* buffer(const dma::Buffer& b, u32 i) { return static_cast<u8*>(b.virt) + i * BUFFER_BYTES; }

    volatile u8* regs_ = nullptr;
    const char* name_ = "";
    bool messages_ = false;
    dma::Buffer rings_, in_buffers_, out_buffers_;
    volatile Incoming* in_ = nullptr;
    volatile Outgoing* out_ = nullptr;
    u32 next_in_ = 0, returned_ = 0;
    u32 next_out_ = 0, oldest_ = 0, waiting_ = 0;
    bool dropping_ = false;
};

IntelCard g_intel;

void isr(idt::Frame*) {
    g_intel.interrupted();
    apic::eoi();
    lens::stream_event();
}

bool refuse(const char* why) {
    serial::printf("[net] Intel: %s\n", why);
    return false;
}

bool IntelCard::start(pci::Address a, u64 hhdm, const Known& known) {
    name_ = known.name;
    pci::write16(a, 0x04, static_cast<u16>(pci::read16(a, 0x04) | 0x0406));
    const u64 bar = pci::bar_address(a, 0);
    if (!bar || !constellation::map_range(hhdm + bar, bar, MAP_BYTES, constellation::WRITABLE | constellation::NO_CACHE | constellation::NO_EXECUTE)) return refuse("its registers could not be mapped");
    regs_ = reinterpret_cast<volatile u8*>(hhdm + bar);
    set(IMC, ~0u);
    set(RCTL, 0);
    set(TCTL, 0);
    pause_us(10000);
    set(CTRL, get(CTRL) | CTRL_RESET);
    pause_us(20000);
    if (get(CTRL) & CTRL_RESET) return refuse("it did not reset");
    set(IMC, ~0u);
    (void)get(ICR);
    set(CTRL, (get(CTRL) & ~(CTRL_LINK_RESET | CTRL_INVERT | CTRL_PHY_RESET)) | CTRL_SET_LINK_UP);
    for (u32 off : FLOW) set(off, 0);
    for (u32 i = 0; i < 128; ++i) set(MTA + i * 4, 0);
    const u32 low = get(RAL), high = get(RAH);
    if (!(high >> 31) || (low & 1) || (!low && !(high & 0xFFFF))) return refuse("it has no address of its own");
    for (u32 i = 0; i < 4; ++i) mac[i] = static_cast<u8>(low >> (8 * i));
    mac[4] = static_cast<u8>(high);
    mac[5] = static_cast<u8>(high >> 8);

    rings_ = dma::alloc(2 * 4096);
    in_buffers_ = dma::alloc(ENTRIES * BUFFER_BYTES);
    out_buffers_ = dma::alloc(ENTRIES * BUFFER_BYTES);
    if (!rings_.ok() || !in_buffers_.ok() || !out_buffers_.ok()) return refuse("out of memory");
    memset(rings_.virt, 0, 2 * 4096);
    in_ = static_cast<volatile Incoming*>(rings_.virt);
    out_ = reinterpret_cast<volatile Outgoing*>(static_cast<u8*>(rings_.virt) + 4096);
    for (u32 i = 0; i < ENTRIES; ++i) {
        in_[i].address = in_buffers_.phys + i * BUFFER_BYTES;
        out_[i].address = out_buffers_.phys + i * BUFFER_BYTES;
    }
    if (known.id == ID_82574) {
        set(RFCTL, 0);
        set(TXDCTL, get(TXDCTL) | COUNT_DESCRIPTORS);
    }
    set(RDBAL, static_cast<u32>(rings_.phys));
    set(RDBAH, static_cast<u32>(rings_.phys >> 32));
    set(RDLEN, ENTRIES * sizeof(Incoming));
    set(RDH, 0);
    set(RDT, 0);
    set(TDBAL, static_cast<u32>(rings_.phys + 4096));
    set(TDBAH, static_cast<u32>((rings_.phys + 4096) >> 32));
    set(TDLEN, ENTRIES * sizeof(Outgoing));
    set(TDH, 0);
    set(TDT, 0);
    set(TIPG, TIPG_COPPER);
    set(TCTL, TCTL_ON | TCTL_PAD | TCTL_COLLISIONS);
    set(RCTL, RCTL_ON | RCTL_BROADCAST | RCTL_STRIP_CRC);
    fence();
    set(RDT, ENTRIES - 1);
    idt::set_handler(idt::VEC_NET, &isr);
    messages_ = pci::send_messages(a, hhdm, idt::VEC_NET, true) == pci::Message::Msi;
    if (messages_) {
        set(ITR, QUARTER_MS);
        set(IMS, IRQ_LINK | IRQ_LOW | IRQ_OVERRUN | IRQ_RECEIVED);
    }
    return true;
}

struct Found { pci::Address at; const Known* known; };

}

Card* find_intel(u64 hhdm) {
    Found found{};
    pci::scan([](const pci::Device& d, void* ctx) {
        Found* f = static_cast<Found*>(ctx);
        if (f->known || d.vendor_id != VENDOR) return;
        for (const Known& k : KNOWN)
            if (k.id == d.device_id) *f = Found{ d.addr, &k };
    }, &found);
    if (!found.known) return nullptr;
    new (&g_intel) IntelCard();
    return g_intel.start(found.at, hhdm, *found.known) ? &g_intel : nullptr;
}

}
