#include <cosmos/apic.hpp>
#include <cosmos/pci.hpp>
#include <cosmos/vmm.hpp>

namespace pci {

namespace {

constexpr u8 MSI = 0x05;
constexpr u8 MSIX = 0x11;
constexpr u32 MOST_CAPABILITIES = 48;
constexpr u16 MSIX_ON = 1u << 15;
constexpr u16 MSIX_MASKED = 1u << 14;

u8 capability(Address a, u8 wanted) {
    if (!(read16(a, 0x06) & 0x10)) return 0;
    u8 at = read8(a, 0x34) & 0xFC;
    for (u32 hops = 0; at && hops < MOST_CAPABILITIES; ++hops) {
        if (read8(a, at) == wanted) return at;
        at = read8(a, static_cast<u8>(at + 1)) & 0xFC;
    }
    return 0;
}

bool send_msix(Address a, u8 cap, u64 hhdm, u8 vector) {
    const u32 where = read32(a, static_cast<u8>(cap + 4));
    const u64 bar = bar_address(a, static_cast<int>(where & 7));
    if (!bar) return false;
    const u64 table = bar + (where & ~7u);
    if (!constellation::map_4k(hhdm + (table & ~0xFFFull), table & ~0xFFFull, constellation::WRITABLE | constellation::NO_CACHE | constellation::NO_EXECUTE)) return false;
    const u16 control = static_cast<u16>(read16(a, static_cast<u8>(cap + 2)) | MSIX_ON);
    write16(a, static_cast<u8>(cap + 2), static_cast<u16>(control | MSIX_MASKED));
    volatile u32* entry = reinterpret_cast<volatile u32*>(hhdm + table);
    entry[3] = 1;
    entry[0] = 0xFEE00000u | (apic::id() << 12);
    entry[1] = 0;
    entry[2] = vector;
    entry[3] = 0;
    write16(a, static_cast<u8>(cap + 2), static_cast<u16>(control & ~MSIX_MASKED));
    return true;
}

void send_msi(Address a, u8 cap, u8 vector) {
    const u16 control = read16(a, static_cast<u8>(cap + 2));
    const bool wide = (control & 0x80) != 0;
    write32(a, static_cast<u8>(cap + 4), 0xFEE00000u | (apic::id() << 12));
    if (wide) write32(a, static_cast<u8>(cap + 8), 0);
    write16(a, static_cast<u8>(cap + (wide ? 12 : 8)), vector);
    write16(a, static_cast<u8>(cap + 2), static_cast<u16>((control & ~0x70u) | 1u));
}

}

Message send_messages(Address a, u64 hhdm, u8 vector, bool plain) {
    if (const u8 cap = plain ? 0 : capability(a, MSIX); cap && send_msix(a, cap, hhdm, vector)) return Message::MsiX;
    if (const u8 cap = capability(a, MSI)) {
        send_msi(a, cap, vector);
        return Message::Msi;
    }
    return Message::None;
}

}
