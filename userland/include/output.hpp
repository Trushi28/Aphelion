#pragma once
#include "aphelion.hpp"
#include <cosmos/fileabi.hpp>
#include <cosmos/handleabi.hpp>

namespace output {

struct Sink {
    u64 handle = 0;
    bool discard = false;
    bool file = false;
};

inline Sink g_out;
inline Sink g_errors;
inline bool g_apart = false;

inline i64 write_all(u64 handle, const void* data, u64 length) {
    const u8* at = static_cast<const u8*>(data);
    u64 left = length;
    while (left) {
        i64 n = sys::call(userabi::SYS_FILE_WRITE, handle, 0, reinterpret_cast<u64>(at), left);
        if (n == handleabi::ERR_AGAIN) {
            handleabi::WaitEntry room{ handle, handleabi::WAIT_WRITABLE, 0 };
            i64 waited = sys::handle_wait(&room, 1, handleabi::WAIT_FOREVER);
            if (waited < 0) return waited;
            continue;
        }
        if (n < 0) return n;
        at += n;
        left -= static_cast<u64>(n);
    }
    return static_cast<i64>(length);
}

inline i64 append(u64 handle, const void* data, u64 length) {
    const u8* at = static_cast<const u8*>(data);
    for (u64 done = 0; done < length;) {
        i64 n = sys::file_write(handle, fileabi::AT_END, at + done, length - done);
        if (n < 0) return n;
        if (n == 0) return handleabi::ERR_CLOSED;
        done += static_cast<u64>(n);
    }
    return static_cast<i64>(length);
}

inline Sink make_sink(u64 handle, bool discard) {
    fileabi::Stat st{};
    return { handle, discard, handle != 0 && sys::file_stat(handle, &st) == 0 && st.kind == fileabi::KIND_FILE };
}

inline i64 write(const void* data, u64 length, const Sink& sink = g_out) {
    if (sink.discard) return static_cast<i64>(length);
    if (sink.handle != 0) return sink.file ? append(sink.handle, data, length) : write_all(sink.handle, data, length);
    const char* at = static_cast<const char*>(data);
    for (u64 left = length; left;) {
        u64 n = left < userabi::DEBUG_WRITE_MAX ? left : userabi::DEBUG_WRITE_MAX;
        i64 r = sys::debug_write(at, n);
        if (r < 0) return r;
        at += n;
        left -= n;
    }
    return static_cast<i64>(length);
}

inline i64 write_error(const void* data, u64 length) { return write(data, length, g_apart ? g_errors : g_out); }

}
