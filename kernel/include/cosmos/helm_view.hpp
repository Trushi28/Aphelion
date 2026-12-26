#pragma once
#include <cosmos/types.hpp>

namespace helm::view {

constexpr u32 CELLS = 512;
constexpr u32 PLAIN = ~0u;
constexpr u32 FAINT = 1u << 31;

struct Cell {
    u32 cp;
    u32 look;
    u32 width;

    constexpr bool operator==(const Cell&) const = default;
};

struct Row {
    Cell cell[CELLS];
    u32 count;
    u32 cursor;

    void begin() { count = cursor = 0; }
    void add(u32 cp, u32 look, u32 width) {
        if (count < CELLS) cell[count++] = Cell{ cp, look, width };
    }
    u32 width(u32 to) const {
        u32 w = 0;
        for (u32 i = 0; i < to; ++i) w += cell[i].width;
        return w;
    }
};

class Line {
public:
    Row& next() { return row_[side_ ^ 1]; }
    bool shown() const { return shown_; }
    void forget() { shown_ = false; }

    template <class Out, class Prompt>
    void draw(Out& out, Prompt prompt) {
        const Row& now = next();
        const Row& was = row_[side_];
        u32 same = 0;
        if (shown_) {
            const u32 both = now.count < was.count ? now.count : was.count;
            while (same < both && now.cell[same] == was.cell[same]) ++same;
            const bool differs = same < now.count || same < was.count;
            while (differs && same && same < now.count && now.cell[same].width == 0) --same;
            if (!differs) {
                move(out, was.cursor, now.cursor);
                side_ ^= 1;
                return;
            }
        } else {
            prompt();
        }
        u32 at = now.width(same);
        if (shown_) move(out, was.cursor, at);
        u32 look = PLAIN;
        for (u32 i = same; i < now.count; ++i) {
            const Cell& c = now.cell[i];
            if (c.look != look) {
                look = c.look;
                out.reset();
                if (look != PLAIN && (look & FAINT)) out.str("\x1b[2m");
                if (look != PLAIN) out.rgb(look & ~FAINT);
            }
            out.cp(c.cp);
            at += c.width;
        }
        if (look != PLAIN) out.reset();
        if (!shown_ || was.width(was.count) > at) out.str("\x1b[K");
        move(out, at, now.cursor);
        side_ ^= 1;
        shown_ = true;
    }

private:
    template <class Out>
    static void move(Out& out, u32 from, u32 to) {
        if (from == to) return;
        out.str("\x1b[");
        out.num(from > to ? from - to : to - from);
        out.put(from > to ? 'D' : 'C');
    }

    Row row_[2];
    u32 side_;
    bool shown_;
};

}
