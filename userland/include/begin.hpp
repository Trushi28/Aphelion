#pragma once
#include "aphelion.hpp"
#include "output.hpp"
#include <cosmos/handleabi.hpp>
#include <cosmos/startup.hpp>

namespace begin {

struct Start {
    startup::Parsed parsed;
    u64 handle[startup::SLOT_COUNT];
    u8 raw[startup::MAX_MESSAGE];
};

inline const u8* long_text(u64 object, u32 bytes) {
    i64 pages = sys::call(userabi::SYS_VMO_SIZE, object);
    u64 wanted = (static_cast<u64>(bytes) + vmregion::PAGE - 1) / vmregion::PAGE;
    if (pages < 0 || static_cast<u64>(pages) < wanted) return nullptr;
    i64 at = sys::vm_map(object, 0, 0, wanted, vmregion::PROT_READ);
    return at > 0 ? reinterpret_cast<const u8*>(at) : nullptr;
}

inline bool accept(u64 channel, i64 got, const u64* received, Start* out) {
    for (u32 i = 0; i < startup::SLOT_COUNT; ++i) out->handle[i] = 0;
    u32 length = handleabi::recv_bytes(got);
    u32 count = handleabi::recv_handles(got);
    startup::Header header;
    startup::clear(&out->parsed);
    bool ok = startup::decode(out->raw, length, count, &header) == startup::OK;
    if (ok) {
        i32 apart = startup::handle_index(header.present, startup::TEXT);
        const u8* text = apart < 0 ? out->raw + sizeof(startup::Header) : long_text(received[apart], header.text);
        ok = text != nullptr && startup::split(header, text, &out->parsed) == startup::OK;
    }
    u32 next = 0;
    for (u32 slot = 0; slot < startup::SLOT_COUNT; ++slot) {
        if (ok && startup::has(out->parsed.present, slot)) out->handle[slot] = received[next++];
    }
    if (!ok) {
        for (u32 i = 0; i < count; ++i) sys::handle_close(received[i]);
        return false;
    }
    sys::handle_close(channel);
    if (out->handle[startup::TEXT] != 0) sys::handle_close(out->handle[startup::TEXT]);
    out->handle[startup::TEXT] = 0;
    output::g_out = output::make_sink(out->handle[startup::STDOUT], (out->parsed.nulls & startup::FLAG_NULL_OUTPUT) != 0);
    output::g_errors = output::make_sink(out->handle[startup::STDERR], (out->parsed.nulls & startup::FLAG_NULL_ERRORS) != 0);
    output::g_apart = output::g_errors.handle != 0 || output::g_errors.discard;
    return true;
}

inline bool receive(u64 channel, Start* out) {
    u64 received[startup::MAX_HANDLES] = {};
    const i64 got = sys::channel_recv(channel, out->raw, sizeof(out->raw), received, startup::MAX_HANDLES, handleabi::RECV_BLOCK);
    return got >= 0 && accept(channel, got, received, out);
}

}
