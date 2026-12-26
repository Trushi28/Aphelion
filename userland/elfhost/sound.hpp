#pragma once
#include "events.hpp"
#include "../include/voice.hpp"

namespace lx::snd {

using songabi::Form;
using songabi::Shape;

constexpr u32 MAX_OPEN = 8;
constexpr u64 LOOK_NS = 5000000;
constexpr u64 ENDING_MS = 1000;
constexpr u32 LEAST_FRAGMENT = 4, MOST_FRAGMENT = 16;

constexpr u32 RESET = 0x5000, SYNC = 0x5001, POST = 0x5008, NONBLOCK = 0x500E;
constexpr u32 SPEED = 0xC0045002, STEREO = 0xC0045003, BLOCK_SIZE = 0xC0045004, FORMAT = 0xC0045005, CHANNELS = 0xC0045006, FRAGMENT = 0xC004500A;
constexpr u32 FORMATS = 0x8004500B, SPACE = 0x8010500C, CAPABILITIES = 0x8004500F, PLAYED = 0x800C5012, DELAY = 0x80045017;
constexpr u32 READ_SPEED = 0x80045002, READ_BITS = 0x80045005, READ_CHANNELS = 0x80045006;
constexpr u32 AFMT_U8 = 0x08, AFMT_S16_LE = 0x10;
constexpr u32 CAN_REALTIME = 0x200, CAN_MULTI = 0x4000, REVISION = 1;

struct Space {
    i32 fragments;
    i32 total;
    i32 size;
    i32 bytes;
};

struct Count {
    i32 bytes;
    i32 blocks;
    i32 place;
};

struct Dsp {
    bool used;
    bool begun;
    u8 fragment;
    u32 queue;
    u32 have;
    u8 rest[songabi::MOST_CHANNELS * 4];
    u64 before;
    u64 blocks_told;
    Shape shape;
    voice::Voice voice;
    Lock lock;
};

inline const voice::Door* g_door = nullptr;
inline constinit Dsp g_dsp[MAX_OPEN]{};
inline constinit Lock g_dsp_lock{};

constexpr Shape FIRST_SHAPE{ Form::U8, 1, 8000 };

inline u64 now() { return os::clock_ns() / 1000000; }
inline Dsp& dsp_of(const File& f) { return g_dsp[f.position]; }

inline void rest_a_while() {
    volatile u32 nothing = 0;
    (void)os::futex_wait(&nothing, 0, LOOK_NS / 1000000);
}

inline i64 open(File& f) {
    f.position = MAX_OPEN;
    if (f.flags & O_PATH) return 0;
    if (!voice::g_line || !g_door) return ENODEV;
    if (!fs::wants_write(f.flags)) return ENODEV;
    Guard guard(g_dsp_lock);
    for (u32 i = 0; i < MAX_OPEN; ++i) {
        Dsp& d = g_dsp[i];
        if (d.used) continue;
        d.begun = false;
        d.fragment = 0;
        d.queue = d.have = 0;
        d.before = d.blocks_told = 0;
        d.shape = FIRST_SHAPE;
        d.used = true;
        f.position = i;
        return 0;
    }
    return EBUSY;
}

inline u32 fragment_bytes(const Dsp& d) {
    if (d.fragment) return 1u << d.fragment;
    const u32 wanted = d.shape.rate * d.shape.frame() / 50;
    u32 size = 1u << LEAST_FRAGMENT;
    while (size * 2 <= wanted && size < (1u << MOST_FRAGMENT)) size *= 2;
    return size;
}

inline u64 room_frames(const Dsp& d) {
    const u64 ring = (songabi::memory_bytes(d.shape) - songabi::DATA) / d.shape.frame();
    const u64 asked = static_cast<u64>(d.queue) * fragment_bytes(d) / d.shape.frame();
    return asked ? least(asked, ring) : ring;
}

inline u64 waiting(const Dsp& d) { return d.begun ? d.voice.written - d.voice.taken(now()) : 0; }

inline u64 free_frames(const Dsp& d) {
    const u64 all = room_frames(d), taken = waiting(d);
    return taken < all ? all - taken : 0;
}

inline void begin(Dsp& d) {
    if (d.begun) return;
    const char* name = fs::g_program.text;
    for (const char* at = name; *at; ++at)
        if (*at == '/') name = at + 1;
    d.voice.begin(g_door, d.shape, name, now());
    d.begun = true;
}

inline u64 take(Dsp& d, const u8* from, u64 bytes) {
    const u32 frame = d.shape.frame();
    begin(d);
    d.voice.listen(now());
    u64 done = 0;
    while (done < bytes) {
        const u64 room = free_frames(d);
        if (d.have == 0 && bytes - done >= frame) {
            const u64 n = d.voice.put(from + done, least((bytes - done) / frame, room), now());
            if (n == 0) break;
            done += n * frame;
            continue;
        }
        if (d.have + 1 == frame && room == 0) break;
        d.rest[d.have++] = from[done++];
        if (d.have < frame) continue;
        (void)d.voice.put(d.rest, 1, now());
        d.have = 0;
    }
    return done;
}

inline void drop(Dsp& d) {
    if (d.begun) {
        d.before += d.voice.taken(now()) * d.shape.frame();
        d.voice.drop(now());
    }
    d.begun = false;
    d.have = 0;
}

inline void drain(Dsp& d) {
    if (!d.begun) return;
    d.voice.end();
    const u64 limit = now() + (d.voice.written - d.voice.taken(now())) * 1000 / d.shape.rate + ENDING_MS;
    while (d.voice.live && !d.voice.finished && now() < limit) {
        d.voice.listen(now());
        if (d.voice.live && !d.voice.finished) rest_a_while();
    }
    drop(d);
}

inline void close(File& f) {
    if (f.position == MAX_OPEN) return;
    Dsp& d = dsp_of(f);
    {
        Guard guard(d.lock);
        drain(d);
    }
    Guard guard(g_dsp_lock);
    d.used = false;
}

inline void finish(bool cut) {
    for (Dsp& d : g_dsp) {
        if (!d.used) continue;
        Guard guard(d.lock);
        if (cut) drop(d);
        else drain(d);
    }
}

inline void leave_behind(Dsp& d, bool kept) {
    d.used = kept;
    d.begun = false;
    d.have = 0;
    d.voice = voice::Voice{};
    d.lock = Lock{};
}

inline bool room(const File& f) {
    if (f.position == MAX_OPEN) return false;
    Dsp& d = dsp_of(f);
    Guard guard(d.lock);
    if (d.begun) d.voice.listen(now());
    return free_frames(d) * d.shape.frame() >= least(fragment_bytes(d), room_frames(d) * d.shape.frame());
}

inline i64 write(Thread& t, File& f, u64 from, u64 bytes) {
    Dsp& d = dsp_of(f);
    u64 done = 0;
    while (done < bytes) {
        const u64 there = mem::reach(from + done, least(bytes - done, fileabi::MAX_IO), PROT_READ);
        if (!there) return done ? static_cast<i64>(done) : EFAULT;
        u64 n = 0;
        {
            Guard guard(d.lock);
            n = take(d, reinterpret_cast<const u8*>(from + done), there);
        }
        done += n;
        if (n) continue;
        if (f.flags & O_NONBLOCK) return done ? static_cast<i64>(done) : EAGAIN;
        const i64 r = task::block(t, nullptr, 0, os::clock_ns() + LOOK_NS);
        if (r < 0) return done ? static_cast<i64>(done) : r == EINTR ? RESTART : r;
    }
    return static_cast<i64>(done);
}

inline i64 reshape(Dsp& d, const Shape& s) {
    if (s.form == d.shape.form && s.channels == d.shape.channels && s.rate == d.shape.rate) return 0;
    drain(d);
    d.shape = s;
    return 0;
}

inline i64 control(File& f, u32 what, u64 at) {
    if (f.position == MAX_OPEN) return EBADF;
    Dsp& d = dsp_of(f);
    Guard guard(d.lock);
    const u32 frame = d.shape.frame();
    if (d.begun) d.voice.listen(now());
    if (what == RESET) return drop(d), 0;
    if (what == SYNC) return drain(d), 0;
    if (what == POST) return 0;
    if (what == NONBLOCK) return f.flags |= O_NONBLOCK, 0;
    if (what == SPACE) {
        const u32 size = fragment_bytes(d);
        const u64 bytes = free_frames(d) * frame - (d.have && free_frames(d) ? d.have : 0);
        return mem::put(at, Space{ static_cast<i32>(bytes / size), static_cast<i32>(room_frames(d) * frame / size), static_cast<i32>(size), static_cast<i32>(bytes) }) ? 0 : EFAULT;
    }
    if (what == PLAYED) {
        const u64 bytes = d.before + (d.begun ? d.voice.taken(now()) * frame : 0), blocks = bytes / fragment_bytes(d);
        const Count c{ static_cast<i32>(bytes & 0x7FFFFFFF), static_cast<i32>(blocks > d.blocks_told ? blocks - d.blocks_told : 0), static_cast<i32>(bytes % (room_frames(d) * frame)) };
        d.blocks_told = blocks;
        return mem::put(at, c) ? 0 : EFAULT;
    }
    u32 value = 0;
    Shape s = d.shape;
    switch (what) {
        case FORMATS: value = AFMT_U8 | AFMT_S16_LE; break;
        case CAPABILITIES: value = REVISION | CAN_REALTIME | CAN_MULTI; break;
        case DELAY: value = static_cast<u32>(waiting(d) * frame + d.have); break;
        case BLOCK_SIZE: value = fragment_bytes(d); break;
        case READ_SPEED: value = s.rate; break;
        case READ_CHANNELS: value = s.channels; break;
        case READ_BITS: value = songabi::bytes_of(s.form) * 8; break;
        case SPEED:
        case STEREO:
        case FORMAT:
        case CHANNELS:
        case FRAGMENT: {
            if (!mem::get(at, &value) || !mem::writable(at, sizeof(value))) return EFAULT;
            if (what == SPEED && value) s.rate = static_cast<u32>(least(most(value, songabi::LEAST_RATE), songabi::MOST_RATE));
            if (what == CHANNELS && value) s.channels = static_cast<u8>(least(value, songabi::MOST_CHANNELS));
            if (what == STEREO) s.channels = value ? 2 : 1;
            if (what == FORMAT && value) s.form = value == AFMT_U8 ? Form::U8 : Form::S16;
            if (what == FRAGMENT) {
                if (d.begun) return EINVAL;
                d.fragment = static_cast<u8>(least(most(value & 0xFFFF, LEAST_FRAGMENT), MOST_FRAGMENT));
                d.queue = static_cast<u32>(least(most(value >> 16, 2), 0x7FFF));
                value = d.queue << 16 | d.fragment;
                break;
            }
            (void)reshape(d, s);
            value = what == SPEED ? s.rate : what == CHANNELS ? s.channels : what == STEREO ? s.channels - 1u : s.form == Form::U8 ? AFMT_U8 : AFMT_S16_LE;
            break;
        }
        default: return EINVAL;
    }
    return mem::put(at, value) ? 0 : EFAULT;
}

}
