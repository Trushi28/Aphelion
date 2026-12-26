#include <cosmos/apic.hpp>
#include <cosmos/dma.hpp>
#include <cosmos/idt.hpp>
#include <cosmos/netcard.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/virtio.hpp>

namespace netcard {

namespace {

using namespace virtio;

constexpr u16 TRANSITIONAL = 0x1000;
constexpr u16 MODERN = 0x1041;
constexpr u32 HAS_MAC = 1u << 5;
constexpr u32 HAS_STATUS = 1u << 16;
constexpr u32 HEADER_BYTES = 12;
constexpr u32 BUFFER_BYTES = 2048;

void fence() { __atomic_thread_fence(__ATOMIC_SEQ_CST); }

struct Queue {
    dma::Buffer rings;
    dma::Buffer buffers;
    volatile Descriptor* descriptors = nullptr;
    volatile Available* available = nullptr;
    volatile Used* used = nullptr;
    volatile u16* bell = nullptr;
    u16 number = 0;
    u16 size = 0;
    u16 seen = 0;
    u16 offered = 0;
    u16 rung = 0;

    bool set_up(volatile Common* c, volatile u8* notify, u32 multiplier, u16 which, bool in, bool messages) {
        number = which;
        c->queue_select = which;
        size = c->queue_size < ENTRIES ? c->queue_size : ENTRIES;
        if (size < 2 || (size & (size - 1))) return false;
        rings = dma::alloc(3 * 4096);
        buffers = dma::alloc(size * BUFFER_BYTES);
        if (!rings.ok() || !buffers.ok()) return false;
        memset(rings.virt, 0, 3 * 4096);
        u8* base = static_cast<u8*>(rings.virt);
        descriptors = reinterpret_cast<volatile Descriptor*>(base);
        available = reinterpret_cast<volatile Available*>(base + 4096);
        used = reinterpret_cast<volatile Used*>(base + 8192);
        for (u32 i = 0; i < size; ++i) {
            descriptors[i].address = buffers.phys + i * BUFFER_BYTES;
            descriptors[i].length = BUFFER_BYTES;
            descriptors[i].flags = in ? WRITE : 0;
            descriptors[i].next = 0;
        }
        c->queue_size = size;
        c->queue_desc = rings.phys;
        c->queue_driver = rings.phys + 4096;
        c->queue_device = rings.phys + 8192;
        if (messages) {
            c->queue_msix_vector = 0;
            if (c->queue_msix_vector == NO_VECTOR) return false;
        }
        bell = reinterpret_cast<volatile u16*>(notify + static_cast<u64>(c->queue_notify_off) * multiplier);
        c->queue_enable = 1;
        return true;
    }

    u8* buffer(u32 i) const { return static_cast<u8*>(buffers.virt) + i * BUFFER_BYTES; }
    bool finished() const { return used->index != seen; }
    void offer(u16 id) {
        available->ring[offered % size] = id;
        fence();
        available->index = ++offered;
    }
    void ring() {
        fence();
        if (rung == offered) return;
        rung = offered;
        if (!(used->flags & 1)) *bell = number;
    }
};

class VirtioCard final : public Card {
public:
    const char* model() const override { return "virtio network card"; }
    const char* signals() const override { return messages_ ? "MSI-X" : "polled"; }

    bool start(pci::Address a, u64 hhdm);

protected:
    bool arrived() override { return in_.finished(); }

    bool take(u8* out, u32* length) override {
        while (in_.finished()) {
            fence();
            const u32 id = in_.used->ring[in_.seen % in_.size].id;
            const u32 bytes = in_.used->ring[in_.seen % in_.size].length;
            ++in_.seen;
            if (id >= in_.size) { ++spoiled; continue; }
            const bool good = bytes >= HEADER_BYTES + LEAST_FRAME && bytes <= HEADER_BYTES + MOST_FRAME;
            if (good) {
                *length = bytes - HEADER_BYTES;
                memcpy(out, in_.buffer(id) + HEADER_BYTES, *length);
            } else {
                ++spoiled;
            }
            in_.offer(static_cast<u16>(id));
            if (good) return true;
        }
        return false;
    }

    void received_all() override { in_.ring(); }

    bool room() override {
        while (out_.finished()) {
            fence();
            const u32 id = out_.used->ring[out_.seen % out_.size].id;
            ++out_.seen;
            if (id < out_.size && busy_[id]) {
                busy_[id] = false;
                free_[free_count_++] = static_cast<u16>(id);
            }
        }
        return free_count_ != 0;
    }

    void call_when_room() override {
        if (messages_) out_.available->flags = 0;
        fence();
    }

    void put(const u8* frame, u32 length) override {
        const u16 id = free_[--free_count_];
        busy_[id] = true;
        u8* b = out_.buffer(id);
        memset(b, 0, HEADER_BYTES);
        memcpy(b + HEADER_BYTES, frame, length);
        out_.descriptors[id].length = HEADER_BYTES + length;
        out_.available->flags = NO_INTERRUPT;
        out_.offer(id);
    }

    void sent_all() override { out_.ring(); }
    bool linked() override { return !status_ || (*status_ & 1); }

private:
    Queue in_, out_;
    volatile u16* status_ = nullptr;
    bool messages_ = false;
    u16 free_[ENTRIES] = {};
    u32 free_count_ = 0;
    bool busy_[ENTRIES] = {};
};

VirtioCard g_virtio;

void isr(idt::Frame*) {
    apic::eoi();
    lens::stream_event();
}

bool refuse(volatile Common* c, const char* why) {
    if (c) c->device_status = FAILED;
    serial::printf("[net] virtio: %s\n", why);
    return false;
}

bool VirtioCard::start(pci::Address a, u64 hhdm) {
    Parts p;
    if (const char* why = find(a, hhdm, &p)) return refuse(nullptr, why);
    volatile Common* common = p.common;
    u32 offered = 0;
    if (const char* why = agree(common, HAS_MAC | HAS_STATUS, &offered)) return refuse(common, why);
    if (!(offered & HAS_MAC)) return refuse(common, "it has no address of its own");
    if (common->num_queues < 2) return refuse(common, "it has too few queues");
    idt::set_handler(idt::VEC_NET, &isr);
    messages_ = pci::send_messages(a, hhdm, idt::VEC_NET) == pci::Message::MsiX;
    if (messages_) common->msix_config = 0;
    if (!in_.set_up(common, p.notify, p.multiplier, 0, true, messages_) || !out_.set_up(common, p.notify, p.multiplier, 1, false, messages_)) return refuse(common, "its queues could not be set up");
    for (u32 i = 0; i < MAC_BYTES; ++i) mac[i] = p.facts[i];
    if (offered & HAS_STATUS) status_ = reinterpret_cast<volatile u16*>(p.facts + MAC_BYTES);
    for (u32 i = 0; i < out_.size; ++i) free_[free_count_++] = static_cast<u16>(i);
    if (!messages_) in_.available->flags = NO_INTERRUPT;
    out_.available->flags = NO_INTERRUPT;
    common->device_status = ACKNOWLEDGE | DRIVER | FEATURES_OK | DRIVER_OK;
    for (u32 i = 0; i < in_.size; ++i) in_.offer(static_cast<u16>(i));
    in_.ring();
    return true;
}

struct Found { pci::Address at; bool any; };

}

Card* find_virtio(u64 hhdm) {
    Found found{};
    pci::scan([](const pci::Device& d, void* ctx) {
        Found* f = static_cast<Found*>(ctx);
        if (!f->any && d.vendor_id == VENDOR && (d.device_id == TRANSITIONAL || d.device_id == MODERN)) *f = Found{ d.addr, true };
    }, &found);
    if (!found.any) return nullptr;
    new (&g_virtio) VirtioCard();
    return g_virtio.start(found.at, hhdm) ? &g_virtio : nullptr;
}

}
