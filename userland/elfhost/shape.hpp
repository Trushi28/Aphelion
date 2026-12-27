#pragma once
#include "abi.hpp"

namespace lx::shape {

constexpr u64 LARGE = 1ull << 62;

template <typename T>
struct Of {
    static constexpr bool DIFFERS = false;
};

template <typename T>
constexpr bool DIFFERS = Of<T>::DIFFERS;

template <typename T, u64 N>
    requires DIFFERS<T>
struct Of<T[N]> {
    static constexpr bool DIFFERS = true;
    struct Small {
        typename Of<T>::Small item[N];
    };
    static void widen(const Small& s, T (*out)[N]) {
        for (u64 i = 0; i < N; ++i) Of<T>::widen(s.item[i], &(*out)[i]);
    }
    static void shrink(const T (&t)[N], Small* s) {
        for (u64 i = 0; i < N; ++i) Of<T>::shrink(t[i], &s->item[i]);
    }
    static void settle(T (*t)[N])
        requires requires(T* one) { Of<T>::settle(one); }
    {
        for (u64 i = 0; i < N; ++i) Of<T>::settle(&(*t)[i]);
    }
};

constexpr u32 low(u64 v) { return static_cast<u32>(v); }
constexpr i32 low(i64 v) { return static_cast<i32>(v); }

template <>
struct Of<Timespec> {
    static constexpr bool DIFFERS = true;
    struct Small {
        i32 seconds, nanoseconds;
    };
    static void widen(const Small& s, Timespec* t) { *t = { s.seconds, s.nanoseconds }; }
    static void shrink(const Timespec& t, Small* s) { *s = { low(t.seconds), low(t.nanoseconds) }; }
    static void settle(Timespec* t) { t->nanoseconds = static_cast<u32>(t->nanoseconds); }
};

template <>
struct Of<Stat> {
    static constexpr bool DIFFERS = true;
    struct __attribute__((packed)) Small {
        u64 device;
        u32 pad;
        u32 inode_low;
        u32 mode;
        u32 links;
        u32 uid;
        u32 gid;
        u64 special;
        u32 pad_after;
        i64 size;
        u32 block_bytes;
        u64 blocks;
        u32 accessed[2];
        u32 modified[2];
        u32 changed[2];
        u64 inode;
    };
    static_assert(sizeof(Small) == 96);
    static void shrink(const Stat& t, Small* s) {
        auto moment = [](const Timespec& at, u32 (&to)[2]) {
            to[0] = low(static_cast<u64>(at.seconds));
            to[1] = low(static_cast<u64>(at.nanoseconds));
        };
        *s = Small{ t.device, 0, low(t.inode), t.mode, low(t.links), t.uid, t.gid, t.special, 0, t.size, static_cast<u32>(t.block_bytes), static_cast<u64>(t.blocks), {}, {}, {}, t.inode };
        u32 times[3][2];
        moment(t.accessed, times[0]);
        moment(t.modified, times[1]);
        moment(t.changed, times[2]);
        __builtin_memcpy(s->accessed, times, sizeof(times));
    }
};

template <>
struct Of<Vector> {
    static constexpr bool DIFFERS = true;
    struct Small {
        u32 base, bytes;
    };
    static void widen(const Small& s, Vector* t) { *t = { s.base, static_cast<u64>(static_cast<i64>(static_cast<i32>(s.bytes))) }; }
};

template <>
struct Of<Message> {
    static constexpr bool DIFFERS = true;
    struct Small {
        u32 name, name_bytes, parts, count, extra, extra_bytes, flags;
    };
    static_assert(sizeof(Small) == 28);
    static void widen(const Small& s, Message* t) { *t = { s.name, s.name_bytes, 0, s.parts, s.count, s.extra, s.extra_bytes, s.flags, 0 }; }
    static void shrink(const Message& t, Small* s) { *s = { low(t.name), t.name_bytes, low(t.parts), low(t.count), low(t.extra), low(t.extra_bytes), t.flags }; }
};

template <>
struct Of<ManyMessage> {
    static constexpr bool DIFFERS = true;
    struct Small {
        Of<Message>::Small message;
        u32 bytes;
    };
    static_assert(sizeof(Small) == 32);
};

template <>
struct Of<FileLock> {
    static constexpr bool DIFFERS = true;
    struct Small {
        i16 type, whence;
        i32 start, length, pid;
    };
    struct __attribute__((packed)) Large {
        i16 type, whence;
        i64 start, length;
        i32 pid;
    };
    static_assert(sizeof(Small) == 16 && sizeof(Large) == 24);
    static void widen(const Small& s, FileLock* t) { *t = { s.type, s.whence, s.start, s.length, s.pid }; }
    static void widen(const Large& s, FileLock* t) { *t = { s.type, s.whence, s.start, s.length, s.pid }; }
    static void shrink(const FileLock& t, Small* s) { *s = { t.type, t.whence, low(t.start), low(t.length), t.pid }; }
    static void shrink(const FileLock& t, Large* s) { *s = { t.type, t.whence, t.start, t.length, t.pid }; }
};

template <>
struct Of<Action> {
    static constexpr bool DIFFERS = true;
    struct Small {
        u32 handler, flags, restorer, mask[2];
    };
    static_assert(sizeof(Small) == 20);
    static void widen(const Small& s, Action* t) { *t = { s.handler, s.flags, s.restorer, s.mask[0] | static_cast<u64>(s.mask[1]) << 32 }; }
    static void shrink(const Action& t, Small* s) { *s = { low(t.handler), low(t.flags), low(t.restorer), { low(t.mask), low(t.mask >> 32) } }; }
};

template <>
struct Of<AltStack> {
    static constexpr bool DIFFERS = true;
    struct Small {
        u32 base;
        i32 flags;
        u32 bytes;
    };
    static void widen(const Small& s, AltStack* t) { *t = { s.base, s.flags, 0, s.bytes }; }
    static void shrink(const AltStack& t, Small* s) { *s = { low(t.base), t.flags, low(t.bytes) }; }
};

constexpr bool tells_address(const SigInfo& t) {
    return t.code > 0 && (t.signal == static_cast<i32>(SIGSEGV) || t.signal == static_cast<i32>(SIGBUS) || t.signal == static_cast<i32>(SIGFPE) || t.signal == static_cast<i32>(SIGILL) || t.signal == static_cast<i32>(SIGTRAP));
}

template <>
struct Of<SigInfo> {
    static constexpr bool DIFFERS = true;
    struct Small {
        i32 signal, error, code;
        u32 rest[29];
    };
    static_assert(sizeof(Small) == 128);
    static void shrink(const SigInfo& t, Small* s) {
        *s = Small{ t.signal, t.error, t.code, {} };
        if (tells_address(t)) {
            s->rest[0] = low(t.address);
        } else if (t.code == SI_TIMER) {
            s->rest[0] = static_cast<u32>(t.timer.id);
            s->rest[1] = static_cast<u32>(t.timer.missed);
            s->rest[2] = low(t.timer.value);
        } else {
            s->rest[0] = static_cast<u32>(t.sender.pid);
            s->rest[1] = t.sender.uid;
            s->rest[2] = static_cast<u32>(t.sender.status);
        }
    }
};

template <>
struct Of<Limit> {
    static constexpr bool DIFFERS = true;
    struct Small {
        u32 soft, hard;
    };
    static constexpr u64 up(u32 v) { return v == ~0u ? ~0ull : v; }
    static constexpr u32 down(u64 v) { return v >= ~0u ? ~0u : low(v); }
    static void widen(const Small& s, Limit* t) { *t = { up(s.soft), up(s.hard) }; }
    static void shrink(const Limit& t, Small* s) { *s = { down(t.soft), down(t.hard) }; }
};

template <>
struct Of<MaskAt> {
    static constexpr bool DIFFERS = true;
    struct Small {
        u32 at, bytes;
    };
    static void widen(const Small& s, MaskAt* t) { *t = { s.at, s.bytes }; }
};

template <>
struct Of<Moments> {
    static constexpr bool DIFFERS = true;
    struct Small {
        i32 accessed, modified;
    };
    static void widen(const Small& s, Moments* t) { *t = { s.accessed, s.modified }; }
};

template <>
struct Of<Ticks> {
    static constexpr bool DIFFERS = true;
    struct Small {
        u32 part[4];
    };
    static void shrink(const Ticks& t, Small* s) {
        for (u32 i = 0; i < 4; ++i) s->part[i] = low(t.part[i]);
    }
};

}
