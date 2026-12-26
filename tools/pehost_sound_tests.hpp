#pragma once
#include "pehost_desktop_tests.hpp"

namespace sound_tests {

using namespace pehost;
using winmm::Clip;
using winmm::Device;
using winmm::WaveHeader;
using songabi::Form;
using songabi::Shape;

constexpr u64 ROOM = 1 << 20;

struct Chorus {
    alignas(8) u8 memory[ROOM];
    u8 request[songabi::MAX_REQUEST];
    u32 length;
    u64 bytes;
    u32 opened;
    u32 closed;
    bool refuses;
    char said[64];
    u32 said_length;
    const char* answer;
    bool gone;
} g_chorus;

bool open(const u8* request, u32 length, u64 bytes, voice::Line* out) {
    Chorus& c = g_chorus;
    if (c.refuses || bytes > ROOM) return false;
    memcpy(c.request, request, length);
    c.length = length;
    c.bytes = bytes;
    memset(c.memory, 0, bytes);
    ++c.opened;
    c.gone = false;
    *out = { c.memory, bytes, 9 };
    return true;
}

i64 hear(u64, u8* reply, u32 capacity) {
    Chorus& c = g_chorus;
    if (c.answer) {
        const u32 n = static_cast<u32>(strlen(c.answer));
        memcpy(reply, c.answer, n < capacity ? n : capacity);
        c.answer = nullptr;
        return n;
    }
    return c.gone ? -1 : 0;
}

void say(u64, const u8* word, u32 length) {
    for (u32 i = 0; i < length && g_chorus.said_length < sizeof(g_chorus.said); ++i) g_chorus.said[g_chorus.said_length++] = static_cast<char>(word[i]);
}

void close(const voice::Line&) { ++g_chorus.closed; }

constexpr voice::Door DOOR{ &open, &hear, &say, &close };

u64& count(u32 at) { return *reinterpret_cast<u64*>(g_chorus.memory + at); }

struct Wave {
    u8 bytes[400];
    u32 length = 0;

    Wave& text(const char* s) {
        while (*s) bytes[length++] = static_cast<u8>(*s++);
        return *this;
    }
    Wave& number(u32 value, u32 size) {
        for (; size; --size, value >>= 8) bytes[length++] = static_cast<u8>(value);
        return *this;
    }
    Wave& format(u32 kind, u32 channels, u32 rate, u32 bits, u32 frame) { return text("fmt ").number(16, 4).number(kind, 2).number(channels, 2).number(rate, 4).number(rate * frame, 4).number(frame, 2).number(bits, 2); }
    Wave& head() { return text("RIFF").number(0, 4).text("WAVE"); }
    Wave& data(u32 claimed, u32 there) {
        text("data").number(claimed, 4);
        for (u32 i = 0; i < there; ++i) bytes[length++] = static_cast<u8>(i);
        return *this;
    }
};

bool reads(const Wave& w, Clip* out) {
    u8* exact = static_cast<u8*>(malloc(w.length ? w.length : 1));
    memcpy(exact, w.bytes, w.length);
    const bool good = winmm::clip_of(exact, w.length, out);
    const bool inside = !good || (out->data >= exact && out->data + out->bytes <= exact + w.length);
    free(exact);
    return good && inside;
}

void wave_tests() {
    Clip c{};
    expect(reads(Wave{}.head().format(1, 2, 44100, 16, 4).data(8, 8), &c) && c.shape.form == Form::S16 && c.shape.channels == 2 && c.shape.rate == 44100 && c.bytes == 8, "sound: a plain wave file is read");
    expect(reads(Wave{}.head().text("LIST").number(3, 4).number(0, 4).format(1, 1, 8000, 8, 1).data(5, 5), &c) && c.shape.form == Form::U8 && c.bytes == 5, "sound: other chunks are stepped over, odd ones too");
    expect(reads(Wave{}.head().format(1, 2, 48000, 16, 4).data(4000, 10), &c) && c.bytes == 8, "sound: a file cut short gives the whole frames that are there");
    Wave wide = Wave{}.head().text("fmt ").number(40, 4).number(0xFFFE, 2).number(2, 2).number(96000, 4).number(576000, 4).number(6, 2).number(24, 2).number(22, 2).number(24, 2).number(3, 4).number(1, 4).number(0x00100000, 4).number(0xAA000080, 4).number(0x719B3800, 4);
    expect(reads(Wave(wide).data(12, 12), &c) && c.shape.form == Form::S24 && c.bytes == 12, "sound: the long description is understood");
    Wave unsaid = wide;
    unsaid.bytes[36] = 0;
    expect(!reads(unsaid.data(12, 12), &c) && !reads(Wave{}.head().text("fmt ").number(16, 4).number(0xFFFE, 2).number(2, 2).number(96000, 4).number(576000, 4).number(6, 2).number(24, 2), &c), "sound: a long description has to be all there");
    wide.bytes[50] ^= 1;
    bool refused = !reads(Wave(wide).data(12, 12), &c);
    refused = refused && !reads(Wave{}.head().format(2, 2, 48000, 16, 4).data(8, 8), &c) && !reads(Wave{}.head().format(1, 0, 48000, 16, 0).data(8, 8), &c) && !reads(Wave{}.head().format(1, 9, 48000, 16, 18).data(18, 18), &c) && !reads(Wave{}.head().format(1, 258, 48000, 8, 2).data(8, 8), &c);
    refused = refused && !reads(Wave{}.head().format(1, 2, 1, 16, 4).data(8, 8), &c) && !reads(Wave{}.head().format(1, 2, 48000, 16, 5).data(10, 10), &c) && !reads(Wave{}.head().format(3, 2, 48000, 16, 4).data(8, 8), &c) && !reads(Wave{}.head().format(1, 2, 48000, 40, 10).data(10, 10), &c);
    refused = refused && !reads(Wave{}.head().data(8, 8), &c) && !reads(Wave{}.head().format(1, 2, 48000, 16, 4).data(0, 0), &c) && !reads(Wave{}.head().format(1, 2, 48000, 16, 4), &c) && !reads(Wave{}.head().text("junk").number(~0u, 4).format(1, 2, 48000, 16, 4), &c) && !reads(Wave{}.text("RIFX").number(0, 4).text("WAVE"), &c);
    expect(refused, "sound: unknown packings, contradictions and missing parts are refused");
    const Wave good = Wave{}.head().text("LIST").number(4, 4).number(7, 4).format(1, 2, 44100, 16, 4).data(32, 32);
    bool sound = true;
    for (u32 n = 0; n < good.length; ++n) {
        Wave w = good;
        w.length = n;
        const bool ok = reads(w, &c);
        sound = sound && ok == (n >= good.length - 28);
    }
    expect(sound, "sound: a file may end anywhere");
    for (u32 round = 0; round < (g_quick ? 2000u : 60000u); ++round) {
        Wave w = good;
        for (u32 k = 0; k < 1 + below(4); ++k) w.bytes[below(w.length)] = static_cast<u8>(rnd());
        w.length = static_cast<u32>(below(4) ? w.length : below(w.length + 1));
        if (reads(w, &c)) sound = sound && c.shape.good() && c.bytes % c.shape.frame() == 0 && c.bytes;
    }
    expect(sound, "sound: damaged files are read inside their bounds");
}

void ring_tests() {
    static voice::Voice v;
    static i16 from[40000];
    for (u32 i = 0; i < 40000; ++i) from[i] = static_cast<i16>(rnd());
    const Shape mono{ Form::S16, 1, 8000 };
    Chorus& c = g_chorus;
    c = Chorus{};
    v.begin(&DOOR, mono, "a\tname", 0);
    expect(v.live && c.length == songabi::HEADER + 6 && !memcmp(c.request, "SONG\x01\x01\x02\x01\x40\x1F\0\0a?name", 18) && c.bytes == songabi::DATA + 4096 && v.frames == 2048, "voice: it asks for what it wants, with a plain name");
    u64 at = 0, read = 0;
    bool same = true;
    while (at < 30000 && same) {
        const u64 wanted = 1 + below(900), n = v.put(reinterpret_cast<const u8*>(from + at), wanted, 0);
        same = n <= wanted && (n == wanted || at + n - read == v.frames);
        at += n;
        same = same && count(songabi::WRITTEN) == at;
        const u64 heard = below(at - read + 1);
        for (u64 i = read; i < read + heard; ++i) same = same && reinterpret_cast<const i16*>(c.memory + songabi::DATA)[i % v.frames] == from[i];
        read += heard;
        count(songabi::READ) = read;
        same = same && v.taken(0) == read;
    }
    expect(same, "voice: what goes in comes out, whatever the sizes");
    count(songabi::READ) = at + 5000;
    expect(v.taken(0) == at, "voice: nobody has heard more than was sung");
    c.answer = "?hushed";
    count(songabi::READ) = at - 100;
    v.listen(1000);
    expect(!v.live && c.closed == 1 && c.opened == 1 && v.taken(1000) == at - 100 && v.taken(1005) == at - 60 && v.taken(9000) == at, "voice: hushed, it goes on in silence at the same pace");
    const u64 n = v.put(reinterpret_cast<const u8*>(from), 1000, 9000);
    expect(n == 1000 && v.taken(9000) == at && v.taken(9050) == at + 400 && v.taken(9125) == at + 1000, "voice: silence starts over after a pause");
    v.begin(&DOOR, mono, "x", 0);
    v.put(reinterpret_cast<const u8*>(from), 500, 0);
    count(songabi::READ) = 200;
    v.set_loudness(40);
    v.pause(true, 0);
    c.said_length = 0;
    c.gone = true;
    v.listen(0);
    expect(v.live && c.opened == 3 && c.said_length == 3 && !memcmp(c.said, "g\x28p", 3) && v.taken(0) == 500 && count(songabi::WRITTEN) == 0, "voice: when the chorus starts again, it asks again and stays paused and soft");
    v.put(reinterpret_cast<const u8*>(from), 10, 0);
    expect(count(songabi::WRITTEN) == 10 && v.taken(0) == 500 && v.written == 510, "voice: its own count goes on");
    c.gone = true;
    c.refuses = true;
    v.listen(0);
    const u64 still = v.written;
    v.put(reinterpret_cast<const u8*>(from), 100, 1000);
    expect(!v.live && v.taken(5000) == still && v.written == still + 100, "voice: paused silence stands still");
    v.pause(false, 5000);
    expect(v.taken(5001) == still + 8 && v.taken(6000) == v.written, "voice: and goes on");
    c.refuses = false;
    v.begin(&DOOR, mono, "x", 0);
    v.end();
    c.answer = ".";
    v.listen(0);
    expect(v.live && v.finished && *reinterpret_cast<u32*>(c.memory + songabi::OVER) == 1, "voice: it hears that all has been heard");
}

void queue_tests(Runtime& rt) {
    rt.sound = &DOOR;
    static Device d;
    static u8 bytes[4 * 4000];
    for (u32 i = 0; i < 4000; ++i) reinterpret_cast<u32*>(bytes)[i] = i + 1;
    Chorus& c = g_chorus;
    c = Chorus{};
    const Shape stereo{ Form::S16, 2, 4000 };
    d = Device{};
    d.used = true;
    d.voice.begin(&DOOR, stereo, "q", 0);
    const auto heard = [&](u64 frame) { return reinterpret_cast<const u32*>(c.memory + songabi::DATA)[frame % d.voice.frames]; };
    WaveHeader h[4] = { { bytes, 40, 0, 0, 2 | 4, 3, nullptr, 0 }, { bytes + 40, 40, 0, 0, 2 | 8, 0, nullptr, 0 }, { bytes + 80, 3, 0, 0, 2, 0, nullptr, 0 }, { bytes + 80, 4, 0, 0, 2, 0, nullptr, 0 } };
    for (WaveHeader& one : h) winmm::push(d, &one);
    winmm::feed(d);
    bool order = d.voice.written == 61 && heard(60) == 21;
    for (u32 i = 0; i < 60; ++i) order = order && heard(i) == i % 20 + 1;
    expect(order, "queue: a loop over two headers plays them in turn, and a header without a whole frame is stepped over");
    count(songabi::READ) = 49;
    const bool early = winmm::finished(d, false) != nullptr;
    count(songabi::READ) = 50;
    const bool one = winmm::finished(d, false) == &h[0] && (h[0].flags & 0x11) == 1 && winmm::finished(d, false) == nullptr && (h[1].flags & 0x11) == 0x10;
    count(songabi::READ) = 60;
    expect(!early && one && winmm::finished(d, false) == &h[1] && winmm::finished(d, false) == &h[2] && winmm::finished(d, false) == nullptr, "queue: a header is done when its last frame has been taken, not before");
    count(songabi::READ) = 61;
    winmm::finished(d, false);
    WaveHeader empty{ bytes, 0, 0, 0, 2 | 4 | 8, ~0u, nullptr, 0 };
    winmm::push(d, &empty);
    winmm::feed(d);
    expect(winmm::finished(d, false) == &empty, "queue: an endless loop of nothing ends");
    WaveHeader endless{ bytes, 400, 0, 0, 2 | 4 | 8, ~0u, nullptr, 0 };
    winmm::push(d, &endless);
    winmm::feed(d);
    count(songabi::READ) = d.voice.written;
    bool on = winmm::finished(d, false) == nullptr;
    winmm::feed(d);
    on = on && winmm::finished(d, false) == nullptr && d.looping;
    d.loops = 1;
    count(songabi::READ) = d.voice.written;
    winmm::feed(d);
    count(songabi::READ) = d.voice.written;
    expect(on && winmm::finished(d, false) == &endless && (d.voice.written - 61) % 100 == 0, "queue: a loop without an end can be broken, and plays its round to the end");
    static WaveHeader many[winmm::MAX_QUEUE + 1];
    for (WaveHeader& one : many) one = { bytes, 40, 0, 0, 2, 0, nullptr, 0 };
    bool full = true;
    for (u32 i = 0; i <= winmm::MAX_QUEUE; ++i) full = full && winmm::push(d, &many[i]) == (i < winmm::MAX_QUEUE);
    winmm::reset(d);
    bool all = d.head == d.tail && c.opened == 2;
    for (u32 i = 0; i < winmm::MAX_QUEUE; ++i) all = all && (many[i].flags & 0x11) == 1;
    winmm::feed(d);
    all = all && d.voice.written == 0 && d.feed == d.tail;
    expect(full && all && many[winmm::MAX_QUEUE].flags == 2, "queue: it has an end, and a reset empties it");
    expect(winmm::loudness_of(0) == 0 && winmm::loudness_of(0xFFFFFFFF) == 100 && winmm::loudness_of(0x80000000) == 50 && winmm::loudness_of(0x0000FFFF) == 100, "volume: the louder side counts");
    rt.sound = nullptr;
}

void run() {
    static Runtime rt = g_recording;
    rt.clock = &thr::clock;
    rt.futex_wait = &linux_threads::futex_wait;
    rt.futex_wake = &linux_threads::futex_wake;
    rt.set_teb = &linux_threads::set_teb;
    io_tests::fresh(&rt);
    wave_tests();
    ring_tests();
    queue_tests(rt);
    io_tests::fresh(&rt);
    sync::reset();
}

}
