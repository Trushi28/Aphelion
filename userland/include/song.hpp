#pragma once
#include "aphelion.hpp"
#include "voice.hpp"
#include <cosmos/handleabi.hpp>

namespace song {

constexpr u64 PATIENCE_MS = 1000;
constexpr u64 SHARED_RIGHTS = static_cast<u64>(lens::Right::Read) | static_cast<u64>(lens::Right::Write) | static_cast<u64>(lens::Right::Delegate);

inline bool open(const u8* request, u32 length, u64 bytes, voice::Line* out) {
    if (voice::g_line == 0) return false;
    const u64 pages = bytes / vmregion::PAGE;
    u64 ends[2] = {}, memory = 0, shared = 0;
    if (sys::vmo_create(pages, &memory) != 0) return false;
    const i64 at = sys::vm_map(memory, 0, 0, pages, vmregion::PROT_READ | vmregion::PROT_WRITE);
    bool ok = at > 0 && sys::handle_narrow(memory, SHARED_RIGHTS, &shared) == 0 && sys::channel_create(ends) == 0;
    if (ok) {
        const u64 given[2] = { ends[1], shared };
        i64 e = sys::channel_send(voice::g_line, request, length, given, 2);
        if (e == handleabi::ERR_AGAIN) {
            handleabi::WaitEntry wait{ voice::g_line, handleabi::WAIT_WRITABLE, 0 };
            if (sys::handle_wait(&wait, 1, PATIENCE_MS) > 0) e = sys::channel_send(voice::g_line, request, length, given, 2);
        }
        ok = e == 0;
        if (ok) ends[1] = shared = 0;
    }
    sys::handle_close(memory);
    if (shared) sys::handle_close(shared);
    if (ends[1]) sys::handle_close(ends[1]);
    if (ok) {
        *out = { reinterpret_cast<u8*>(at), bytes, ends[0] };
        return true;
    }
    if (ends[0]) sys::handle_close(ends[0]);
    if (at > 0) sys::vm_unmap(static_cast<u64>(at), pages);
    return false;
}

inline i64 hear(u64 talk, u8* reply, u32 capacity) {
    const i64 got = sys::channel_recv(talk, reply, capacity, nullptr, 0, 0);
    if (got == handleabi::ERR_AGAIN) return 0;
    if (got < 0) return -1;
    const u32 n = handleabi::recv_bytes(got);
    if (n == 0) reply[0] = 0;
    return n ? n : 1;
}

inline void say(u64 talk, const u8* word, u32 length) { (void)sys::channel_send(talk, word, length, nullptr, 0); }

inline void close(const voice::Line& line) {
    sys::handle_close(line.talk);
    sys::vm_unmap(reinterpret_cast<u64>(line.memory), line.bytes / vmregion::PAGE);
}

inline constexpr voice::Door DOOR{ &open, &hear, &say, &close };

}
