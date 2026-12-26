#include <cosmos/virtio.hpp>
#include <cosmos/vmm.hpp>

namespace virtio {

namespace {

constexpr u8 CAP_VENDOR = 0x09;
constexpr u32 MOST_CAPABILITIES = 48;
constexpr u32 MOST_BYTES = 0x100000;
constexpr u32 VERSION_1 = 1u << 0;
constexpr u32 RESET_SPINS = 1000000;

enum Kind : u8 { COMMON = 1, NOTIFY = 2, FACTS = 4 };

}

const char* find(pci::Address a, u64 hhdm, Parts* out) {
    *out = Parts{};
    pci::write16(a, 0x04, static_cast<u16>(pci::read16(a, 0x04) | 0x0406));
    u8 at = pci::read16(a, 0x06) & 0x10 ? pci::read8(a, 0x34) & 0xFC : 0;
    for (u32 hops = 0; at && hops < MOST_CAPABILITIES; ++hops, at = pci::read8(a, static_cast<u8>(at + 1)) & 0xFC) {
        if (pci::read8(a, at) != CAP_VENDOR) continue;
        const u8 kind = pci::read8(a, static_cast<u8>(at + 3)), bar = pci::read8(a, static_cast<u8>(at + 4));
        if (bar > 5 || (kind != COMMON && kind != NOTIFY && kind != FACTS)) continue;
        const u64 base = pci::bar_address(a, bar);
        const u64 from = base + pci::read32(a, static_cast<u8>(at + 8));
        const u32 bytes = pci::read32(a, static_cast<u8>(at + 12));
        if (!base || !bytes || bytes > MOST_BYTES) continue;
        const u64 first = from & ~0xFFFull, end = (from + bytes + 0xFFF) & ~0xFFFull;
        if (!constellation::map_range(hhdm + first, first, end - first, constellation::WRITABLE | constellation::NO_CACHE | constellation::NO_EXECUTE)) return "its registers could not be mapped";
        if (kind == COMMON && !out->common) out->common = reinterpret_cast<volatile Common*>(hhdm + from);
        if (kind == NOTIFY && !out->notify) {
            out->notify = reinterpret_cast<volatile u8*>(hhdm + from);
            out->multiplier = pci::read32(a, static_cast<u8>(at + 16));
        }
        if (kind == FACTS && !out->facts) out->facts = reinterpret_cast<volatile u8*>(hhdm + from);
    }
    return out->common && out->notify && out->facts ? nullptr : "it is too old for this driver";
}

bool reset(volatile Common* c) {
    c->device_status = 0;
    for (u32 i = 0; c->device_status != 0; ++i) {
        if (i == RESET_SPINS) return false;
        asm volatile("pause");
    }
    return true;
}

const char* agree(volatile Common* c, u32 wanted, u32* got) {
    if (!reset(c)) return "it did not reset";
    c->device_status = ACKNOWLEDGE;
    c->device_status = ACKNOWLEDGE | DRIVER;
    c->device_feature_select = 0;
    *got = c->device_feature & wanted;
    c->device_feature_select = 1;
    if (!(c->device_feature & VERSION_1)) return "it is too old for this driver";
    c->driver_feature_select = 0;
    c->driver_feature = *got;
    c->driver_feature_select = 1;
    c->driver_feature = VERSION_1;
    c->device_status = ACKNOWLEDGE | DRIVER | FEATURES_OK;
    return c->device_status & FEATURES_OK ? nullptr : "it did not accept the driver's terms";
}

}
