#pragma once
#include "win32x.hpp"
#include "threads.hpp"
#include "../include/voice.hpp"

namespace pehost::winmm {

using songabi::Form;
using songabi::Shape;

constexpr u32 NOERROR = 0, BADDEVICEID = 2, INVALHANDLE = 5, NOMEM = 7, NOTSUPPORTED = 8, BADERRNUM = 9, INVALFLAG = 10, INVALPARAM = 11, BADFORMAT = 32, STILLPLAYING = 33, UNPREPARED = 34;
constexpr u32 HEADER_DONE = 1, HEADER_PREPARED = 2, HEADER_BEGINLOOP = 4, HEADER_ENDLOOP = 8, HEADER_INQUEUE = 16;
constexpr u32 OPEN_QUERY = 1, OPEN_KNOWN = 0x1F, CALLBACK_MASK = 0x70000, CALLBACK_FUNCTION = 0x30000, CALLBACK_EVENT = 0x50000;
constexpr u32 SAY_OPEN = 0x3BB, SAY_CLOSE = 0x3BC, SAY_DONE = 0x3BD;
constexpr u32 TIME_MS = 1, TIME_SAMPLES = 2, TIME_BYTES = 4;
constexpr u32 SOUND_ASYNC = 1, SOUND_MEMORY = 4, SOUND_LOOP = 8, SOUND_NOSTOP = 0x10, SOUND_PURGE = 0x40, SOUND_ALIAS = 0x10000, SOUND_FILENAME = 0x20000, SOUND_RESOURCE = 0x40004;
constexpr u32 MAPPER = ~0u;
constexpr u32 MAX_DEVICES = 8;
constexpr u32 MAX_QUEUE = 256;
constexpr u32 FOR_EVER = ~0u;
constexpr u32 LOOK_MS = 5;
constexpr u32 ENDING_MS = 1000;
constexpr u64 MAX_CLIP = 64ull << 20;
constexpr u64 FIRST_HANDLE = 0x534F4E00;

struct WaveHeader {
    u8* data;
    u32 length;
    u32 recorded;
    uptr user;
    u32 flags;
    u32 loops;
    WaveHeader* next;
    uptr reserved;
};

struct [[gnu::packed]] MmTime {
    u32 type;
    u32 value;
    u32 rest;
};

struct Caps {
    u16 maker;
    u16 product;
    u32 version;
    u16 name[32];
    u32 formats;
    u16 channels;
    u16 reserved;
    u32 support;
};

static_assert(sizeof(WaveHeader) == (sizeof(void*) == 8 ? 48 : 32) && sizeof(MmTime) == 12 && sizeof(Caps) == 84);

struct Item {
    WaveHeader* header;
    u64 end;
};

struct Ear {
    u32 kind;
    u64 callback;
    u64 instance;
};

struct Device {
    sync::Lock lock;
    voice::Voice voice;
    Item queue[MAX_QUEUE];
    u64 head;
    u64 tail;
    u64 feed;
    u64 loop_at;
    u64 loop_from;
    u32 loops;
    bool looping;
    u32 fed;
    u64 zero;
    Ear ear;
    u64 thread;
    u32 thread_id;
    volatile u32 calls;
    volatile u32 age;
    bool used;
    bool brief;
    bool closing;
    u8* owned;
    WaveHeader own[2];
};

struct State {
    sync::Lock lock;
    Device devices[MAX_DEVICES];
    u32 volume;
    u32 player;
    u32 player_age;
};

inline State g_winmm = { {}, {}, 0xFFFFFFFFu, MAX_DEVICES, 0 };

inline bool present() { return g_runtime && g_runtime->sound && g_runtime->sound->open && sync::available(); }

inline u16 half(const u8* p) { return static_cast<u16>(p[0] | p[1] << 8); }
inline u32 word(const u8* p) { return half(p) | static_cast<u32>(half(p + 2)) << 16; }

inline bool shape_of(const u8* f, u64 there, Shape* out) {
    constexpr u8 TAIL[14] = { 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71 };
    constexpr u32 PLAIN = 1, FLOATING = 3, EXTENDED = 0xFFFE;
    if (there < 16) return false;
    u32 kind = half(f);
    const u32 channels = half(f + 2), bits = half(f + 14);
    if (kind == EXTENDED) {
        if (there < 40 || half(f + 16) < 22) return false;
        for (u32 i = 0; i < sizeof(TAIL); ++i)
            if (f[26 + i] != TAIL[i]) return false;
        kind = half(f + 24);
    }
    Shape s;
    if (kind == PLAIN && bits >= 8 && bits <= 32 && bits % 8 == 0) s.form = static_cast<Form>(bits / 8);
    else if (kind == FLOATING && bits == 32) s.form = Form::F32;
    else return false;
    s.channels = static_cast<u8>(channels > 255 ? 0 : channels);
    s.rate = word(f + 4);
    if (!s.good() || half(f + 12) != s.frame()) return false;
    *out = s;
    return true;
}

struct Clip {
    Shape shape;
    const u8* data;
    u32 bytes;
};

inline bool clip_of(const u8* b, u64 size, Clip* out) {
    const auto tagged = [&](u64 at, const char* tag) { return b[at] == static_cast<u8>(tag[0]) && b[at + 1] == static_cast<u8>(tag[1]) && b[at + 2] == static_cast<u8>(tag[2]) && b[at + 3] == static_cast<u8>(tag[3]); };
    if (size < 12 || !tagged(0, "RIFF") || !tagged(8, "WAVE")) return false;
    bool known = false;
    for (u64 at = 12; at + 8 <= size;) {
        const u64 body = at + 8, wanted = word(b + at + 4), there = wanted < size - body ? wanted : size - body;
        if (tagged(at, "fmt ")) {
            if (!shape_of(b + body, there, &out->shape)) return false;
            known = true;
        } else if (tagged(at, "data")) {
            if (!known) return false;
            out->data = b + body;
            out->bytes = static_cast<u32>(there / out->shape.frame() * out->shape.frame());
            return out->bytes != 0;
        }
        if (wanted > size - body) return false;
        at = body + wanted + (wanted & 1);
    }
    return false;
}

inline u64 now() { return win32::GetTickCount64(); }

inline u8 loudness_of(u32 volume) {
    const u32 left = volume & 0xFFFF, right = volume >> 16, most = left > right ? left : right;
    return static_cast<u8>((most * songabi::WHOLE + 0x7FFF) / 0xFFFF);
}

inline u32 index_of(const Device& d) { return static_cast<u32>(&d - g_winmm.devices); }
inline u64 handle_of(const Device& d) { return FIRST_HANDLE + index_of(d) * 4; }

inline Device* device_of(u64 handle) {
    if (handle < FIRST_HANDLE || handle >= FIRST_HANDLE + MAX_DEVICES * 4 || handle % 4) return nullptr;
    Device* d = &g_winmm.devices[(handle - FIRST_HANDLE) / 4];
    return __atomic_load_n(&d->used, __ATOMIC_ACQUIRE) && !d->brief && !d->closing ? d : nullptr;
}

inline void notify(u64 handle, const Ear& ear, u32 message, WaveHeader* h) {
    using Callback = void(PEHOST_WINAPI*)(uptr, u32, uptr, uptr, uptr);
    if (ear.kind == CALLBACK_FUNCTION && ear.callback) reinterpret_cast<Callback>(ear.callback)(handle, message, ear.instance, reinterpret_cast<u64>(h), 0);
    if (ear.kind == CALLBACK_EVENT && ear.callback) win32::SetEvent(ear.callback);
}

inline void call(Device& d) {
    sync::add(&d.calls, 1);
    sync::wake(&d.calls);
}

inline bool feed(Device& d) {
    const u64 t = now();
    const u32 frame = d.voice.shape.frame();
    bool any = false;
    while (d.feed < d.tail) {
        Item& item = d.queue[d.feed % MAX_QUEUE];
        const WaveHeader& h = *item.header;
        if (d.fed == 0 && (h.flags & HEADER_BEGINLOOP) && !d.looping && h.loops > 1) {
            d.looping = true;
            d.loops = h.loops;
            d.loop_at = d.feed;
            d.loop_from = d.voice.written;
        }
        const u32 whole = h.length / frame;
        if (d.fed < whole) {
            const u64 n = d.voice.put(h.data + static_cast<u64>(d.fed) * frame, whole - d.fed, t);
            if (n == 0) return any;
            any = true;
            d.fed += static_cast<u32>(n);
            if (d.fed < whole) return any;
        }
        item.end = d.voice.written;
        d.fed = 0;
        if (d.looping && (h.flags & HEADER_ENDLOOP)) {
            if (d.loops > 1 && d.voice.written != d.loop_from) {
                if (d.loops != FOR_EVER) --d.loops;
                d.feed = d.loop_at;
                d.loop_from = d.voice.written;
                continue;
            }
            d.looping = false;
        }
        ++d.feed;
    }
    return any;
}

inline WaveHeader* finished(Device& d, bool all) {
    sync::Guard guard(d.lock);
    if (d.head == d.tail) return nullptr;
    const u64 fed = d.looping ? d.loop_at : d.feed;
    if (!all && (d.head >= fed || d.queue[d.head % MAX_QUEUE].end > d.voice.taken(now()))) return nullptr;
    WaveHeader* h = d.queue[d.head++ % MAX_QUEUE].header;
    __atomic_store_n(&h->flags, (h->flags & ~HEADER_INQUEUE) | HEADER_DONE, __ATOMIC_RELEASE);
    return h;
}

inline void tell_finished(Device& d, bool all) {
    while (WaveHeader* h = finished(d, all)) notify(handle_of(d), d.ear, SAY_DONE, h);
}

inline void leave(Device& d) {
    d.voice.end();
    for (const u64 from = now(); d.voice.live && !d.voice.finished && now() - from < ENDING_MS;) {
        d.voice.listen(now());
        if (d.voice.live && !d.voice.finished) g_runtime->sleep_ms(LOOK_MS);
    }
    {
        sync::Guard guard(d.lock);
        d.voice.drop(now());
    }
    if (d.owned) g_world.heap.free(d.owned);
    d.owned = nullptr;
    sync::Guard guard(g_winmm.lock);
    sync::add(&d.age, 1);
    __atomic_store_n(&d.used, false, __ATOMIC_RELEASE);
    sync::wake(&d.age);
}

PEHOST_WINAPI inline u32 pump(void* argument) {
    Device& d = *static_cast<Device*>(argument);
    for (;;) {
        const u32 calls = sync::load(&d.calls);
        bool waiting = false, over = false;
        {
            sync::Guard guard(d.lock);
            d.voice.listen(now());
            feed(d);
            waiting = d.head != d.tail && !d.voice.paused;
            over = d.closing || (d.brief && d.head == d.tail);
        }
        if (over) break;
        tell_finished(d, false);
        sync::block(&d.calls, calls, waiting ? LOOK_MS : sync::FOREVER);
    }
    leave(d);
    return 0;
}

inline const char* program_name() {
    const char* path = g_world.module_path;
    const char* name = path;
    for (const char* p = path; *p; ++p)
        if (*p == '\\' || *p == '/' || *p == ':') name = p + 1;
    return name;
}

inline Device* begin(const Shape& shape, bool brief, const char* name) {
    sync::Guard guard(g_winmm.lock);
    for (Device& d : g_winmm.devices) {
        if (d.used) continue;
        d.head = d.tail = d.feed = d.loop_at = d.loop_from = d.zero = 0;
        d.fed = d.loops = 0;
        d.looping = d.closing = false;
        d.ear = {};
        d.brief = brief;
        d.owned = nullptr;
        d.voice.begin(g_runtime->sound, shape, name, now());
        if (!d.voice.live) return nullptr;
        d.voice.set_loudness(loudness_of(g_winmm.volume));
        __atomic_store_n(&d.used, true, __ATOMIC_RELEASE);
        return &d;
    }
    return nullptr;
}

inline bool start(Device& d) {
    d.thread = win32::CreateThread(nullptr, 0, reinterpret_cast<void*>(&pump), &d, 0, &d.thread_id);
    if (d.thread) {
        if (d.brief) win32::CloseHandle(d.thread);
        return true;
    }
    leave(d);
    return false;
}

inline bool push(Device& d, WaveHeader* h) {
    if (d.tail - d.head == MAX_QUEUE) return false;
    __atomic_store_n(&h->flags, (h->flags & ~HEADER_DONE) | HEADER_INQUEUE, __ATOMIC_RELEASE);
    d.queue[d.tail++ % MAX_QUEUE] = { h, ~0ull };
    return true;
}

inline void reset(Device& d) {
    {
        sync::Guard guard(d.lock);
        const Shape shape = d.voice.shape;
        const u8 loudness = d.voice.loudness;
        d.voice.drop(now());
        d.feed = d.tail;
        d.fed = 0;
        d.looping = false;
        if (!d.brief && !d.closing) {
            d.voice.begin(g_runtime->sound, shape, program_name(), now());
            d.voice.set_loudness(loudness);
        }
        d.zero = 0;
    }
    tell_finished(d, true);
    call(d);
}

inline Device* player() {
    if (g_winmm.player >= MAX_DEVICES) return nullptr;
    Device& d = g_winmm.devices[g_winmm.player];
    return d.used && sync::load(&d.age) == g_winmm.player_age ? &d : nullptr;
}

inline void silence_player() {
    sync::Guard guard(g_winmm.lock);
    Device* d = player();
    g_winmm.player = MAX_DEVICES;
    if (!d) return;
    d->closing = true;
    reset(*d);
}

inline bool player_busy() {
    sync::Guard guard(g_winmm.lock);
    return player() != nullptr;
}

struct Piece {
    const u8* data;
    u32 bytes;
    u32 loops;
};

inline bool play(const Shape& shape, const Piece (&pieces)[2], u8* owned, bool wait) {
    constexpr u64 SHORT_MS = 2000;
    silence_player();
    u64 bytes = 0;
    for (const Piece& p : pieces) bytes += static_cast<u64>(p.bytes) * p.loops;
    const bool is_short = bytes / shape.frame() * 1000 / shape.rate < SHORT_MS;
    Device* d = begin(shape, true, is_short ? "" : program_name());
    if (!d) {
        if (owned) g_world.heap.free(owned);
        return false;
    }
    d->owned = owned;
    for (u32 i = 0; i < 2; ++i) {
        if (pieces[i].bytes == 0) continue;
        d->own[i] = { const_cast<u8*>(pieces[i].data), pieces[i].bytes, 0, 0, HEADER_PREPARED | (pieces[i].loops > 1 ? HEADER_BEGINLOOP | HEADER_ENDLOOP : 0), pieces[i].loops, nullptr, 0 };
        push(*d, &d->own[i]);
    }
    const u32 age = sync::load(&d->age);
    {
        sync::Guard guard(g_winmm.lock);
        g_winmm.player = index_of(*d);
        g_winmm.player_age = age;
    }
    if (!start(*d)) return false;
    while (wait && sync::load(&d->age) == age) sync::block(&d->age, age, sync::FOREVER);
    return true;
}

inline u8* read_clip(const char* path, u64* size) {
    constexpr u32 READ_ACCESS = 0x80000000u, SHARE_READ = 1, OPEN_EXISTING = 3;
    const u64 file = win32::CreateFileA(path, READ_ACCESS, SHARE_READ, nullptr, OPEN_EXISTING, 0, 0);
    if (file == INVALID_HANDLE) return nullptr;
    i64 bytes = 0;
    u8* out = nullptr;
    if (win32::GetFileSizeEx(file, &bytes) && bytes > 0 && static_cast<u64>(bytes) <= MAX_CLIP) out = static_cast<u8*>(g_world.heap.alloc(static_cast<u64>(bytes)));
    u64 have = 0;
    while (out && have < static_cast<u64>(bytes)) {
        u32 n = 0;
        const u64 left = static_cast<u64>(bytes) - have;
        if (!win32::ReadFile(file, out + have, static_cast<u32>(left), &n, nullptr) || n == 0) break;
        have += n;
    }
    win32::CloseHandle(file);
    *size = have;
    return out;
}

inline i32 play_named(const char* sound, u32 flags) {
    if (sound == nullptr || (flags & SOUND_PURGE)) {
        silence_player();
        return 1;
    }
    if (!present() || (flags & SOUND_ALIAS) || (flags & SOUND_RESOURCE) == SOUND_RESOURCE) return 0;
    if ((flags & SOUND_NOSTOP) && player_busy()) return 0;
    const bool given = (flags & SOUND_MEMORY) != 0;
    const u8* bytes = reinterpret_cast<const u8*>(sound);
    u8* owned = nullptr;
    u64 size = 0;
    if (given) size = static_cast<u64>(word(bytes + 4)) + 8;
    else bytes = owned = read_clip(sound, &size);
    Clip clip{};
    if (!bytes || size > MAX_CLIP || !clip_of(bytes, size, &clip)) {
        if (owned) g_world.heap.free(owned);
        return 0;
    }
    const bool async = (flags & SOUND_ASYNC) != 0;
    const Piece pieces[2] = { { clip.data, clip.bytes, async && (flags & SOUND_LOOP) ? FOR_EVER : 1 }, {} };
    return play(clip.shape, pieces, owned, !async);
}

inline bool tone(u32 hertz, u32 milliseconds, bool wait) {
    constexpr u32 RATE = 48000, HEIGHT = 6000;
    if (!present() || milliseconds == 0) return false;
    i16* one = static_cast<i16*>(g_world.heap.alloc(RATE * 2));
    if (!one) return false;
    for (u32 n = 0; n < RATE; ++n) {
        const u32 phase = static_cast<u32>((static_cast<u64>(n) * hertz + RATE / 4) % RATE);
        const u32 up = phase < RATE / 2 ? phase : RATE - phase;
        one[n] = hertz * 2 > RATE ? 0 : static_cast<i16>(static_cast<i32>(up * 2 * HEIGHT / (RATE / 2)) - static_cast<i32>(HEIGHT));
    }
    const u8* data = reinterpret_cast<const u8*>(one);
    const u32 whole = milliseconds / 1000, rest = milliseconds % 1000 * (RATE / 1000) * 2;
    const Piece pieces[2] = { { data, whole ? RATE * 2 : 0, whole }, { data, rest, 1 } };
    return play({ Form::S16, 1, RATE }, pieces, reinterpret_cast<u8*>(one), wait);
}

template <class C>
u32 error_text(u32 error, C* text, u32 size) {
    constexpr struct {
        u32 code;
        const char* text;
    } KNOWN[] = { { NOERROR, "There is no error." }, { BADDEVICEID, "There is no such sound device." }, { INVALHANDLE, "That is not an open sound device." }, { NOMEM, "There is no memory or no voice left for this sound." },
                  { NOTSUPPORTED, "This cannot be done here." }, { INVALFLAG, "An unknown flag was given." }, { INVALPARAM, "An argument makes no sense." }, { BADFORMAT, "Sound of that kind cannot be played." },
                  { STILLPLAYING, "The device is still playing." }, { UNPREPARED, "The header was not prepared." } };
    if (!text || size == 0) return INVALPARAM;
    for (const auto& k : KNOWN) {
        if (k.code != error) continue;
        u32 n = 0;
        for (; k.text[n] && n + 1 < size; ++n) text[n] = static_cast<C>(k.text[n]);
        text[n] = 0;
        return NOERROR;
    }
    return BADERRNUM;
}

inline Caps caps() {
    constexpr u32 ALL_COMMON = 0xFFFFF, VOLUME = 4;
    Caps c{ 0, 0, 0x100, {}, ALL_COMMON, 2, 0, VOLUME };
    constexpr char NAME[] = "Chorus";
    for (u32 i = 0; NAME[i]; ++i) c.name[i] = static_cast<u8>(NAME[i]);
    return c;
}

inline bool there(u64 device) { return present() && (device == 0 || static_cast<u32>(device) == MAPPER || device_of(device)); }

inline u32 usable(const WaveHeader* h, u32 size) { return h && size >= sizeof(WaveHeader) ? NOERROR : INVALPARAM; }

}

namespace pehost::win32 {

PEHOST_WINAPI inline u32 waveOutGetNumDevs() { return winmm::present(); }

PEHOST_WINAPI inline u32 waveOutGetDevCapsW(uptr device, void* out, u32 size) {
    if (!winmm::there(device)) return winmm::BADDEVICEID;
    if (!out) return winmm::INVALPARAM;
    const winmm::Caps c = winmm::caps();
    for (u32 i = 0; i < size && i < sizeof(c); ++i) static_cast<u8*>(out)[i] = reinterpret_cast<const u8*>(&c)[i];
    return winmm::NOERROR;
}

PEHOST_WINAPI inline u32 waveOutGetDevCapsA(uptr device, void* out, u32 size) {
    if (!winmm::there(device)) return winmm::BADDEVICEID;
    if (!out) return winmm::INVALPARAM;
    const winmm::Caps c = winmm::caps();
    u8 thin[52] = {};
    const u8* wide = reinterpret_cast<const u8*>(&c);
    for (u32 i = 0; i < 8; ++i) thin[i] = wide[i];
    for (u32 i = 0; i < 32; ++i) thin[8 + i] = static_cast<u8>(c.name[i]);
    for (u32 i = 0; i < 12; ++i) thin[40 + i] = wide[72 + i];
    for (u32 i = 0; i < size && i < sizeof(thin); ++i) static_cast<u8*>(out)[i] = thin[i];
    return winmm::NOERROR;
}

PEHOST_WINAPI inline u32 waveOutGetErrorTextA(u32 error, char* text, u32 size) { return winmm::error_text(error, text, size); }
PEHOST_WINAPI inline u32 waveOutGetErrorTextW(u32 error, u16* text, u32 size) { return winmm::error_text(error, text, size); }

PEHOST_WINAPI inline u32 waveOutOpen(uptr* out, u32 device, const u8* format, uptr callback, uptr instance, u32 flags) {
    using namespace winmm;
    if (!present() || (device != 0 && device != MAPPER)) return BADDEVICEID;
    const u32 kind = flags & CALLBACK_MASK;
    if (flags & ~(OPEN_KNOWN | CALLBACK_MASK)) return INVALFLAG;
    if (kind != 0 && kind != CALLBACK_FUNCTION && kind != CALLBACK_EVENT) return NOTSUPPORTED;
    if (!format) return INVALPARAM;
    constexpr u32 EXTENDED = 0xFFFE;
    Shape shape;
    if (!shape_of(format, half(format) == EXTENDED ? 18u + half(format + 16) : 16u, &shape)) return BADFORMAT;
    if (flags & OPEN_QUERY) return NOERROR;
    if (!out) return INVALPARAM;
    Device* d = begin(shape, false, program_name());
    if (!d) return NOMEM;
    d->ear = { kind, callback, instance };
    if (!start(*d)) return NOMEM;
    *out = handle_of(*d);
    notify(handle_of(*d), d->ear, SAY_OPEN, nullptr);
    return NOERROR;
}

PEHOST_WINAPI inline u32 waveOutClose(uptr handle) {
    using namespace winmm;
    Device* d = device_of(handle);
    if (!d) return INVALHANDLE;
    const u64 thread = d->thread;
    const bool from_pump = GetCurrentThreadId() == d->thread_id;
    const Ear ear = d->ear;
    {
        sync::Guard guard(d->lock);
        if (d->head != d->tail) return STILLPLAYING;
        if (d->closing) return INVALHANDLE;
        d->closing = true;
    }
    call(*d);
    if (!from_pump) WaitForSingleObject(thread, ~0u);
    CloseHandle(thread);
    notify(handle, ear, SAY_CLOSE, nullptr);
    return NOERROR;
}

PEHOST_WINAPI inline u32 waveOutPrepareHeader(uptr handle, winmm::WaveHeader* h, u32 size) {
    using namespace winmm;
    if (!device_of(handle)) return INVALHANDLE;
    if (const u32 e = usable(h, size)) return e;
    h->flags = (h->flags & ~(HEADER_DONE | HEADER_INQUEUE)) | HEADER_PREPARED;
    return NOERROR;
}

PEHOST_WINAPI inline u32 waveOutUnprepareHeader(uptr handle, winmm::WaveHeader* h, u32 size) {
    using namespace winmm;
    if (!device_of(handle)) return INVALHANDLE;
    if (const u32 e = usable(h, size)) return e;
    if (h->flags & HEADER_INQUEUE) return STILLPLAYING;
    h->flags &= ~HEADER_PREPARED;
    return NOERROR;
}

PEHOST_WINAPI inline u32 waveOutWrite(uptr handle, winmm::WaveHeader* h, u32 size) {
    using namespace winmm;
    Device* d = device_of(handle);
    if (!d) return INVALHANDLE;
    if (const u32 e = usable(h, size)) return e;
    if (!(h->flags & HEADER_PREPARED)) return UNPREPARED;
    if (h->flags & HEADER_INQUEUE) return STILLPLAYING;
    if (!h->data && h->length) return INVALPARAM;
    {
        sync::Guard guard(d->lock);
        if (!push(*d, h)) return NOMEM;
        d->voice.listen(now());
        feed(*d);
    }
    call(*d);
    return NOERROR;
}

PEHOST_WINAPI inline u32 waveOutPause(uptr handle) {
    winmm::Device* d = winmm::device_of(handle);
    if (!d) return winmm::INVALHANDLE;
    sync::Guard guard(d->lock);
    d->voice.pause(true, winmm::now());
    return winmm::NOERROR;
}

PEHOST_WINAPI inline u32 waveOutRestart(uptr handle) {
    winmm::Device* d = winmm::device_of(handle);
    if (!d) return winmm::INVALHANDLE;
    {
        sync::Guard guard(d->lock);
        d->voice.pause(false, winmm::now());
    }
    winmm::call(*d);
    return winmm::NOERROR;
}

PEHOST_WINAPI inline u32 waveOutReset(uptr handle) {
    winmm::Device* d = winmm::device_of(handle);
    if (!d) return winmm::INVALHANDLE;
    winmm::reset(*d);
    return winmm::NOERROR;
}

PEHOST_WINAPI inline u32 waveOutBreakLoop(uptr handle) {
    winmm::Device* d = winmm::device_of(handle);
    if (!d) return winmm::INVALHANDLE;
    sync::Guard guard(d->lock);
    if (d->looping) d->loops = 1;
    return winmm::NOERROR;
}

PEHOST_WINAPI inline u32 waveOutGetPosition(uptr handle, winmm::MmTime* time, u32 size) {
    using namespace winmm;
    Device* d = device_of(handle);
    if (!d) return INVALHANDLE;
    if (!time || size < sizeof(MmTime)) return INVALPARAM;
    sync::Guard guard(d->lock);
    const u64 frames = d->voice.taken(now());
    if (time->type != TIME_MS && time->type != TIME_SAMPLES) time->type = TIME_BYTES;
    time->value = static_cast<u32>(time->type == TIME_MS ? frames * 1000 / d->voice.shape.rate : time->type == TIME_SAMPLES ? frames : frames * d->voice.shape.frame());
    return NOERROR;
}

PEHOST_WINAPI inline u32 waveOutGetVolume(uptr device, u32* volume) {
    if (!winmm::there(device)) return winmm::BADDEVICEID;
    if (!volume) return winmm::INVALPARAM;
    *volume = winmm::g_winmm.volume;
    return winmm::NOERROR;
}

PEHOST_WINAPI inline u32 waveOutSetVolume(uptr device, u32 volume) {
    using namespace winmm;
    if (!there(device)) return BADDEVICEID;
    sync::Guard guard(g_winmm.lock);
    g_winmm.volume = volume;
    for (Device& d : g_winmm.devices) {
        if (!d.used) continue;
        sync::Guard inner(d.lock);
        d.voice.set_loudness(loudness_of(volume));
    }
    return NOERROR;
}

PEHOST_WINAPI inline u32 waveOutGetID(uptr handle, u32* id) {
    if (!winmm::device_of(handle)) return winmm::INVALHANDLE;
    if (!id) return winmm::INVALPARAM;
    *id = 0;
    return winmm::NOERROR;
}

PEHOST_WINAPI inline i32 PlaySoundA(const char* sound, uptr, u32 flags) { return winmm::play_named(sound, flags); }
PEHOST_WINAPI inline i32 sndPlaySoundA(const char* sound, u32 flags) { return winmm::play_named(sound, flags & 0xFFFF); }

PEHOST_WINAPI inline i32 PlaySoundW(const u16* sound, uptr, u32 flags) {
    if (!sound || (flags & winmm::SOUND_MEMORY)) return winmm::play_named(reinterpret_cast<const char*>(sound), flags);
    char path[1024];
    u64 n = 0;
    while (sound[n]) ++n;
    const i64 made = codec::utf16_to_utf8(sound, n, reinterpret_cast<u8*>(path), sizeof(path) - 1, false);
    if (made < 0) return 0;
    path[made] = 0;
    return winmm::play_named(path, flags);
}

PEHOST_WINAPI inline i32 sndPlaySoundW(const u16* sound, u32 flags) { return PlaySoundW(sound, 0, flags & 0xFFFF); }

PEHOST_WINAPI inline u32 timeGetTime() { return GetTickCount(); }

PEHOST_WINAPI inline u32 timeGetDevCaps(u32* caps, u32 size) {
    constexpr u32 NOT_THAT_WAY = 97;
    if (!caps || size < 8) return NOT_THAT_WAY;
    caps[0] = 1;
    caps[1] = 1000000;
    return 0;
}

PEHOST_WINAPI inline u32 timeBeginPeriod(u32 period) { return period ? 0 : 97; }
PEHOST_WINAPI inline u32 timeEndPeriod(u32 period) { return period ? 0 : 97; }

}

namespace pehost {

inline const ImportTable* sound_imports() {
#define PEHOST_S(name) { "winmm.dll", #name, reinterpret_cast<void*>(&win32::name) }
    static const Import items[] = {
        PEHOST_S(PlaySoundA), PEHOST_S(PlaySoundW), PEHOST_S(sndPlaySoundA), PEHOST_S(sndPlaySoundW), PEHOST_S(timeGetTime), PEHOST_S(timeGetDevCaps), PEHOST_S(timeBeginPeriod), PEHOST_S(timeEndPeriod),
        PEHOST_S(waveOutGetNumDevs), PEHOST_S(waveOutGetDevCapsA), PEHOST_S(waveOutGetDevCapsW), PEHOST_S(waveOutGetErrorTextA), PEHOST_S(waveOutGetErrorTextW), PEHOST_S(waveOutOpen), PEHOST_S(waveOutClose),
        PEHOST_S(waveOutPrepareHeader), PEHOST_S(waveOutUnprepareHeader), PEHOST_S(waveOutWrite), PEHOST_S(waveOutPause), PEHOST_S(waveOutRestart), PEHOST_S(waveOutReset), PEHOST_S(waveOutBreakLoop),
        PEHOST_S(waveOutGetPosition), PEHOST_S(waveOutGetVolume), PEHOST_S(waveOutSetVolume), PEHOST_S(waveOutGetID),
    };
#undef PEHOST_S
    static const ImportTable table{ items, sizeof(items) / sizeof(items[0]), runtime_imports() };
    return &table;
}

}
