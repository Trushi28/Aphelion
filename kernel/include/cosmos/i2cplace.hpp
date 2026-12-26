#pragma once
#include <cosmos/dwi2c.hpp>

namespace touch {

constexpr u32 ID_BYTES = 17;

struct Place {
    char id[ID_BYTES];
    bool pci;
    u64 at;
    dwi2c::Pace pace;
    u32 speed;
    u16 address;
    u16 facts_at;
    u64 pins;
    u16 pin;
    bool low;
};

class Words {
public:
    Words(const char* text, u32 bytes) : at_(text), end_(text + bytes) {}

    bool word(const char** from, u32* bytes) {
        if (done_) return false;
        *from = at_;
        while (at_ != end_ && *at_ != '\t') ++at_;
        *bytes = static_cast<u32>(at_ - *from);
        if (at_ == end_) done_ = true;
        else ++at_;
        return true;
    }

    bool is(const char* wanted) {
        const char* w;
        u32 n;
        return word(&w, &n) && same(w, n, wanted);
    }

    static bool same(const char* w, u32 n, const char* wanted) {
        for (u32 i = 0; i < n; ++i)
            if (!wanted[i] || w[i] != wanted[i]) return false;
        return !wanted[n];
    }

    template <class T>
    bool number(T* out, u64 most) {
        const char* w;
        u32 n;
        if (!word(&w, &n) || !n || n > 16) return false;
        u64 v = 0;
        for (u32 i = 0; i < n; ++i) {
            const char c = w[i];
            const u32 d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 16;
            if (d > 15) return false;
            v = v << 4 | d;
        }
        if (v > most) return false;
        *out = static_cast<T>(v);
        return true;
    }

    bool over() const { return done_; }

private:
    const char* at_;
    const char* end_;
    bool done_ = false;
};

inline bool read_place(const char* text, u32 bytes, Place* out) {
    Words w(text, bytes);
    Place p{};
    const char* id;
    u32 n;
    if (!w.is("pad") || !w.word(&id, &n) || !n || n >= ID_BYTES) return false;
    for (u32 i = 0; i < n; ++i) {
        if (id[i] <= ' ' || id[i] > '~') return false;
        p.id[i] = id[i];
    }
    const char* kind;
    if (!w.word(&kind, &n)) return false;
    p.pci = Words::same(kind, n, "pci");
    if (!p.pci && !Words::same(kind, n, "memory")) return false;
    if (!w.number(&p.at, p.pci ? 0xFF : ~0ull >> 12) || !w.number(&p.pace.high, 0xFFFF) || !w.number(&p.pace.low, 0xFFFF) || !w.number(&p.pace.hold, 0xFFFF)) return false;
    if (!w.number(&p.speed, 5000000) || !w.number(&p.address, 0x7F) || !w.number(&p.facts_at, 0xFFFF)) return false;
    if (!w.number(&p.pins, ~0ull >> 12) || !w.number(&p.pin, 0xFFFF) || !w.number(&p.low, 1) || !w.over()) return false;
    if (!p.address || (!p.pci && (!p.at || p.at & 0xFF))) return false;
    if (p.pins && p.pin >= 256) p.pins = 0;
    *out = p;
    return true;
}

}
