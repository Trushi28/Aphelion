#include <begin.hpp>
#include <cosmos/fileabi.hpp>

namespace {

constexpr u64 READ_CHUNK = 4096;
begin::Start g_start;
static_assert(READ_CHUNK <= fileabi::MAX_IO);

}

extern "C" i64 aphelion_main(u64 channel, u64) {
    begin::Start& start = g_start;
    if (channel == 0 || !begin::receive(channel, &start)) return 100;
    char line[256];
    u64 used = 0;
    bool written = true;
    auto put = [&](char c) {
        line[used++] = c;
        if (used < sizeof(line) && c != '\n') return;
        written = output::write(line, used) >= 0 && written;
        used = 0;
    };
    for (u32 i = 1; i < start.parsed.argc; ++i) {
        if (i > 1) put(' ');
        for (const char* c = start.parsed.argv[i]; *c; ++c) put(*c);
    }
    put('\n');
    if (used) written = output::write(line, used) >= 0 && written;
    if (!written) return 101;
    u64 input = start.handle[startup::STDIN];
    if (input != 0) {
        char buffer[READ_CHUNK];
        for (;;) {
            i64 got = sys::file_read(input, 0, buffer, sizeof(buffer));
            if (got == handleabi::ERR_AGAIN) {
                handleabi::WaitEntry more{ input, handleabi::WAIT_READABLE, 0 };
                if (sys::handle_wait(&more, 1, handleabi::WAIT_FOREVER) < 0) return 102;
                continue;
            }
            if (got < 0) return 102;
            if (got == 0) break;
            if (output::write(buffer, static_cast<u64>(got)) < 0) return 101;
        }
        sys::handle_close(input);
    }
    return 0;
}
