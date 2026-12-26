#pragma once
#include <cosmos/songabi.hpp>

namespace voice {

inline u64 g_line = 0;

struct Line {
    u8* memory = nullptr;
    u64 bytes = 0;
    u64 talk = 0;
};

struct Door {
    bool (*open)(const u8* request, u32 length, u64 bytes, Line* out) = nullptr;
    i64 (*hear)(u64 talk, u8* reply, u32 capacity) = nullptr;
    void (*say)(u64 talk, const u8* word, u32 length) = nullptr;
    void (*close)(const Line& line) = nullptr;
};

struct Voice {
    const Door* door = nullptr;
    songabi::Shape shape{};
    Line line{};
    char name[songabi::MAX_NAME + 1] = {};
    u64 frames = 0;
    u64 written = 0;
    u64 origin = 0;
    u64 base = 0;
    u64 base_ms = 0;
    u8 loudness = songabi::WHOLE;
    bool live = false;
    bool finished = false;
    bool paused = false;

    void begin(const Door* d, const songabi::Shape& s, const char* called, u64 now_ms) {
        *this = Voice{};
        door = d;
        shape = s;
        for (u32 i = 0; called && called[i] && i < songabi::MAX_NAME; ++i) name[i] = called[i];
        frames = (songabi::memory_bytes(s) - songabi::DATA) / s.frame();
        connect(now_ms);
    }

    u64 taken(u64 now_ms) const {
        if (live) {
            const u64 read = __atomic_load_n(count(songabi::READ), __ATOMIC_ACQUIRE);
            return read < written - origin ? origin + read : written;
        }
        if (paused) return base;
        const u64 passed = now_ms > base_ms ? (now_ms - base_ms) * shape.rate / 1000 : 0;
        return passed < written - base ? base + passed : written;
    }

    u64 put(const u8* from, u64 wanted, u64 now_ms) {
        const u64 heard = taken(now_ms);
        if (!live && heard == written) {
            base = written;
            base_ms = now_ms;
        }
        u64 n = frames - (written - heard);
        if (n > wanted) n = wanted;
        if (live && n) {
            const u32 frame = shape.frame();
            u8* data = line.memory + songabi::DATA;
            u64 at = (written - origin) % frames * frame;
            for (u64 i = 0; i < n * frame; ++i) {
                data[at] = from[i];
                if (++at == frames * frame) at = 0;
            }
            __atomic_store_n(count(songabi::WRITTEN), written - origin + n, __ATOMIC_RELEASE);
        }
        written += n;
        return n;
    }

    void listen(u64 now_ms) {
        u8 reply[songabi::MAX_REPLY];
        for (u32 round = 0; live && round < 64; ++round) {
            const i64 n = door->hear(line.talk, reply, sizeof(reply));
            if (n == 0) return;
            if (n > 0 && reply[0] == songabi::DONE) finished = true;
            if (n > 0 && reply[0] != songabi::REFUSED) continue;
            const bool ended = finished;
            lose(now_ms);
            if (n < 0 && !ended) connect(now_ms);
            return;
        }
    }

    void pause(bool on, u64 now_ms) {
        if (paused == on) return;
        if (!live) {
            base = taken(now_ms);
            base_ms = now_ms;
        }
        paused = on;
        say_pause();
    }

    void set_loudness(u8 percent) {
        loudness = percent;
        say_loudness();
    }

    void end() {
        if (live) __atomic_store_n(reinterpret_cast<u32*>(line.memory + songabi::OVER), 1u, __ATOMIC_RELEASE);
    }

    void drop(u64 now_ms) {
        lose(now_ms);
        base = written;
    }

private:
    u64* count(u32 at) const { return reinterpret_cast<u64*>(line.memory + at); }

    void connect(u64 now_ms) {
        base = origin = written;
        base_ms = now_ms;
        u8 request[songabi::MAX_REQUEST];
        const u32 n = songabi::write_request(shape, name, request);
        live = door && door->open && door->open(request, n, songabi::memory_bytes(shape), &line);
        if (!live) return;
        if (loudness != songabi::WHOLE) say_loudness();
        if (paused) say_pause();
    }

    void lose(u64 now_ms) {
        if (!live) return;
        base = taken(now_ms);
        base_ms = now_ms;
        live = false;
        door->close(line);
        line = {};
    }

    void say_pause() {
        const u8 word = paused ? songabi::PAUSE : songabi::RESUME;
        if (live) door->say(line.talk, &word, 1);
    }

    void say_loudness() {
        const u8 word[2] = { songabi::LOUDNESS, loudness };
        if (live) door->say(line.talk, word, 2);
    }
};

}
