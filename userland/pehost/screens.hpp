#pragma once
#include "win32x.hpp"
#include <cosmos/utf8.hpp>

namespace pehost::console {

constexpr u32 PLAIN = 7;
constexpr u32 COLOUR_MASK = 0xFF;
constexpr u32 LEADING = 0x100;
constexpr u32 TRAILING = 0x200;
constexpr u32 REVERSED = 0x4000;
constexpr u32 UNDERLINED = 0x8000;
constexpr u32 LOOK_MASK = COLOUR_MASK | REVERSED | UNDERLINED;

constexpr u32 OUT_PROCESSED = 1;
constexpr u32 OUT_WRAP = 2;
constexpr u32 OUT_CODES = 4;
constexpr u32 OUT_NO_RETURN = 8;
constexpr u32 OUT_GRID = 16;
constexpr u32 SCREEN_MODES = OUT_PROCESSED | OUT_WRAP | OUT_CODES | OUT_NO_RETURN | OUT_GRID;

struct Coord {
    i16 x;
    i16 y;
};

struct CursorInfo {
    u32 size;
    i32 visible;
};

struct Cell {
    u16 unit;
    u16 attributes;
};
static_assert(sizeof(Cell) == 4);

constexpr u8 COLOUR_ORDER[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };
constexpr u32 FROM_ATTRIBUTES = 0;
constexpr u32 FULL_COLOUR = 1u << 24;
constexpr u32 TABLE_COLOUR = 2u << 24;

struct Ink {
    u32 front;
    u32 back;

    bool operator==(const Ink& other) const { return front == other.front && back == other.back; }
};

struct Spot {
    Cell cell;
    Ink ink;
};

struct Area {
    i16 left;
    i16 top;
    i16 right;
    i16 bottom;

    bool empty() const { return left > right || top > bottom; }
};
static_assert(sizeof(Area) == 8);

using Say = void (*)(const char* text, u32 length);

inline u32 number(char* out, u32 v) {
    char digits[10];
    u32 n = 0;
    do digits[n++] = static_cast<char>('0' + v % 10);
    while (v /= 10);
    for (u32 i = 0; i < n; ++i) out[i] = digits[n - 1 - i];
    return n;
}

class Brush {
public:
    explicit Brush(Say say) : say_(say) {}
    ~Brush() { flush(); }
    Brush(const Brush&) = delete;
    Brush& operator=(const Brush&) = delete;

    void flush() {
        if (used_) say_(text_, used_);
        used_ = 0;
    }

    Brush& add(const char* s) {
        room();
        while (*s) text_[used_++] = *s++;
        return *this;
    }

    Brush& move(u32 x, u32 y) {
        add("\x1b[");
        used_ += number(text_ + used_, y + 1);
        text_[used_++] = ';';
        used_ += number(text_ + used_, x + 1);
        text_[used_++] = 'H';
        return *this;
    }

    Brush& colour(u32 attributes, Ink ink = {}) {
        if ((attributes & LOOK_MASK) == PLAIN && ink == Ink{}) return add("\x1b[0m");
        const u32 front = attributes & 15;
        const u32 back = attributes >> 4 & 15;
        add("\x1b[0;");
        if (ink.front) pour(38, ink.front);
        else used_ += number(text_ + used_, (front & 8 ? 90 : 30) + COLOUR_ORDER[front & 7]);
        if (ink.back || back) text_[used_++] = ';';
        if (ink.back) pour(48, ink.back);
        else if (back) used_ += number(text_ + used_, (back & 8 ? 100 : 40) + COLOUR_ORDER[back & 7]);
        if (attributes & UNDERLINED) add(";4");
        if (attributes & REVERSED) add(";7");
        text_[used_++] = 'm';
        return *this;
    }

    Brush& sign(u32 cp) {
        room();
        used_ += utf8::encode(cp < 0x20 || cp == 0x7F ? ' ' : cp, text_ + used_);
        return *this;
    }

    template <class Any>
    void cells(const Any* row, u32 count) {
        u32 look = ~0u;
        Ink ink{};
        for (u32 i = 0; i < count; ++i) {
            const Cell& c = cell_of(row[i]);
            if ((c.attributes & TRAILING) && i && (cell_of(row[i - 1]).attributes & LEADING)) continue;
            if ((c.attributes & LOOK_MASK) != look || !(ink_of(row[i]) == ink)) {
                look = c.attributes & LOOK_MASK;
                ink = ink_of(row[i]);
                colour(look, ink);
            }
            const u16 next = i + 1 < count ? cell_of(row[i + 1]).unit : u16{ 0 };
            if (c.unit >= 0xD800 && c.unit < 0xDC00 && next >= 0xDC00 && next < 0xE000) {
                sign(0x10000 + (static_cast<u32>(c.unit - 0xD800) << 10) + (next - 0xDC00u));
                ++i;
            } else {
                sign(c.unit >= 0xD800 && c.unit < 0xE000 ? 0xFFFD : c.unit);
            }
        }
    }

private:
    static const Cell& cell_of(const Cell& c) { return c; }
    static const Cell& cell_of(const Spot& s) { return s.cell; }
    static Ink ink_of(const Cell&) { return {}; }
    static Ink ink_of(const Spot& s) { return s.ink; }

    void pour(u32 which, u32 ink) {
        used_ += number(text_ + used_, which);
        text_[used_++] = ';';
        if ((ink & 0xFF000000u) == TABLE_COLOUR) {
            text_[used_++] = '5';
            text_[used_++] = ';';
            used_ += number(text_ + used_, ink & 0xFF);
            return;
        }
        text_[used_++] = '2';
        for (u32 shift = 24; shift;) {
            shift -= 8;
            text_[used_++] = ';';
            used_ += number(text_ + used_, ink >> shift & 0xFF);
        }
    }

    void room() {
        if (used_ + 48 > sizeof(text_)) flush();
    }

    Say say_;
    char text_[1024];
    u32 used_ = 0;
};

inline Area common(Area a, Area b) {
    return Area{ a.left > b.left ? a.left : b.left, a.top > b.top ? a.top : b.top, a.right < b.right ? a.right : b.right, a.bottom < b.bottom ? a.bottom : b.bottom };
}

struct Blit {
    Area to;
    u32 from_x;
    u32 from_y;
};

inline bool clip(Coord source, Coord from, Area wanted, u32 columns, u32 rows, Blit* out) {
    if (source.x <= 0 || source.y <= 0 || from.x < 0 || from.y < 0 || from.x >= source.x || from.y >= source.y) return false;
    const i32 right = static_cast<i32>(wanted.left) + source.x - from.x - 1;
    const i32 bottom = static_cast<i32>(wanted.top) + source.y - from.y - 1;
    if (right < wanted.right) wanted.right = static_cast<i16>(right);
    if (bottom < wanted.bottom) wanted.bottom = static_cast<i16>(bottom);
    const Area screen{ 0, 0, static_cast<i16>(columns - 1), static_cast<i16>(rows - 1) };
    out->to = common(wanted, screen);
    if (out->to.empty()) return false;
    out->from_x = static_cast<u32>(from.x + (out->to.left - wanted.left));
    out->from_y = static_cast<u32>(from.y + (out->to.top - wanted.top));
    return true;
}

class Codes {
public:
    static constexpr u32 MOST = 16;
    static constexpr u32 LARGEST = 32767;
    enum class Step { Text, Nothing, Control, Escape };

    Step take(u16 c) {
        switch (at_) {
            case At::Text:
                if (c != 0x1B) return Step::Text;
                at_ = At::Escape;
                return Step::Nothing;
            case At::Escape: return escape(c);
            case At::Charset: at_ = At::Text; return Step::Nothing;
            case At::Control: return control(c);
            case At::String:
                if (c == 0x07) at_ = At::Text;
                else if (c == 0x1B) at_ = At::StringEnd;
                return Step::Nothing;
            case At::StringEnd:
                if (c == '\\') {
                    at_ = At::Text;
                    return Step::Nothing;
                }
                return escape(c);
        }
        return Step::Nothing;
    }

    u16 final() const { return final_; }
    u16 mark() const { return mark_; }
    u32 count() const { return count_; }
    u32 value(u32 i) const { return i < count_ ? values_[i] : 0; }
    u32 many(u32 i) const { return value(i) ? value(i) : 1; }

private:
    enum class At : u8 { Text, Escape, Charset, Control, String, StringEnd };

    Step escape(u16 c) {
        at_ = At::Text;
        if (c == '[') {
            at_ = At::Control;
            count_ = 1;
            values_[0] = 0;
            mark_ = 0;
            strange_ = false;
            return Step::Nothing;
        }
        if (c == ']' || c == 'P' || c == '_' || c == '^' || c == 'X') {
            at_ = At::String;
            return Step::Nothing;
        }
        if (c == '(' || c == ')' || c == '*' || c == '+' || c == '#' || c == '%' || c == ' ') {
            at_ = At::Charset;
            return Step::Nothing;
        }
        if (c == 0x1B) {
            at_ = At::Escape;
            return Step::Nothing;
        }
        if (c < 0x20) return Step::Text;
        final_ = c;
        return Step::Escape;
    }

    Step control(u16 c) {
        if (c >= '0' && c <= '9') {
            u32& v = values_[count_ - 1];
            v = v * 10 + (c - '0');
            if (v > LARGEST) v = LARGEST;
            return Step::Nothing;
        }
        if (c == ';') {
            if (count_ < MOST) values_[count_++] = 0;
            else strange_ = true;
            return Step::Nothing;
        }
        if (c >= 0x3C && c <= 0x3F) {
            mark_ = c;
            return Step::Nothing;
        }
        if (c == 0x1B) {
            at_ = At::Escape;
            return Step::Nothing;
        }
        if (c < 0x20) return Step::Text;
        if (c < 0x40) {
            strange_ = true;
            return Step::Nothing;
        }
        at_ = At::Text;
        final_ = c;
        return strange_ || c > 0x7E ? Step::Nothing : Step::Control;
    }

    At at_ = At::Text;
    bool strange_ = false;
    u16 mark_ = 0;
    u16 final_ = 0;
    u32 count_ = 0;
    u32 values_[MOST] = {};
};

struct Pen {
    u16 attributes;
    bool bold;
    Ink ink;
};

struct Screen {
    Spot* cells;
    u16 columns;
    u16 rows;
    Coord cursor;
    Pen pen;
    Coord kept_cursor;
    Pen kept_pen;
    u16 top;
    u16 bottom;
    Codes codes;
    u32 mode;
    CursorInfo look;
    u32 first_dirty;
    u32 last_dirty;
    bool waiting_to_wrap;

    void begin(Spot* memory, u32 wide, u32 high, u16 with) {
        cells = memory;
        columns = static_cast<u16>(wide);
        rows = static_cast<u16>(high);
        cursor = { 0, 0 };
        pen = { with, false, {} };
        kept_cursor = cursor;
        kept_pen = pen;
        top = 0;
        bottom = static_cast<u16>(high - 1);
        codes = Codes{};
        mode = OUT_PROCESSED | OUT_WRAP;
        look = { 25, 1 };
        waiting_to_wrap = false;
        for (u32 i = 0; i < wide * high; ++i) cells[i] = blank();
        all_dirty();
    }

    void use(u16 attributes) { pen = { attributes, false, {} }; }
    u16 look_of(const Pen& p) const { return static_cast<u16>(p.attributes | (p.bold && !p.ink.front ? 8 : 0)); }
    Spot blank() const { return { { ' ', static_cast<u16>(pen.attributes & ~(REVERSED | UNDERLINED)) }, { 0, pen.ink.back } }; }

    Spot* row(u32 y) const { return cells + static_cast<u64>(y) * columns; }
    bool dirty() const { return first_dirty <= last_dirty; }
    void clean() {
        first_dirty = 1;
        last_dirty = 0;
    }
    void all_dirty() {
        first_dirty = 0;
        last_dirty = rows - 1u;
    }
    void touch(u32 y) {
        if (!dirty()) {
            first_dirty = last_dirty = y;
            return;
        }
        if (y < first_dirty) first_dirty = y;
        if (y > last_dirty) last_dirty = y;
    }

    void place(Coord at) {
        cursor = at;
        waiting_to_wrap = false;
    }

    void wipe(u32 y, u32 from, u32 to) {
        for (u32 x = from; x < to && x < columns; ++x) row(y)[x] = blank();
        touch(y);
    }

    void roll(u32 first, u32 last, u32 lines, bool up) {
        const u32 height = last - first + 1;
        if (lines > height) lines = height;
        for (u32 i = 0; i < height; ++i) {
            const u32 to = up ? first + i : last - i;
            if (i + lines < height) {
                const Spot* from = row(up ? to + lines : to - lines);
                for (u32 x = 0; x < columns; ++x) row(to)[x] = from[x];
                touch(to);
            } else {
                wipe(to, 0, columns);
            }
        }
    }

    void line_feed() {
        if (static_cast<u32>(cursor.y) == bottom) roll(top, bottom, 1, true);
        else if (cursor.y + 1 < rows) ++cursor.y;
    }

    void put(u16 unit) {
        if (waiting_to_wrap) {
            waiting_to_wrap = false;
            cursor.x = 0;
            line_feed();
        }
        row(static_cast<u32>(cursor.y))[cursor.x] = Spot{ { unit, look_of(pen) }, pen.ink };
        touch(static_cast<u32>(cursor.y));
        if (cursor.x + 1 < columns) ++cursor.x;
        else waiting_to_wrap = (mode & OUT_WRAP) != 0;
    }

    void go(i64 x, i64 y) {
        x = x < 0 ? 0 : x >= columns ? columns - 1 : x;
        y = y < 0 ? 0 : y >= rows ? rows - 1 : y;
        place({ static_cast<i16>(x), static_cast<i16>(y) });
    }

    void style() {
        for (u32 i = 0; i < codes.count(); ++i) {
            const u32 v = codes.value(i);
            const u32 plain = v % 10;
            if (v == 0) use(PLAIN);
            else if (v == 1) pen.bold = true;
            else if (v == 22) pen.bold = false;
            else if (v == 4) pen.attributes |= UNDERLINED;
            else if (v == 24) pen.attributes &= static_cast<u16>(~UNDERLINED);
            else if (v == 7) pen.attributes |= REVERSED;
            else if (v == 27) pen.attributes &= static_cast<u16>(~REVERSED);
            else if ((v >= 30 && v <= 37) || (v >= 90 && v <= 97)) front(COLOUR_ORDER[plain] | (v >= 90 ? 8u : 0u));
            else if ((v >= 40 && v <= 47) || (v >= 100 && v <= 107)) back(COLOUR_ORDER[plain] | (v >= 100 ? 8u : 0u));
            else if (v == 39) front(PLAIN);
            else if (v == 49) back(0);
            else if (v == 38 || v == 48) {
                const u32 kind = codes.value(i + 1);
                const u32 need = kind == 5 ? 2 : kind == 2 ? 4 : 0;
                if (!need || i + need >= codes.count()) return;
                bool fits = true;
                for (u32 k = 2; k <= need; ++k) fits &= codes.value(i + k) < 256;
                const u32 n = codes.value(i + 2);
                if (!fits) {
                } else if (kind == 5 && n < 16) {
                    const u32 c = COLOUR_ORDER[n & 7] | (n & 8);
                    if (v == 38) front(c);
                    else back(c);
                } else {
                    (v == 38 ? pen.ink.front : pen.ink.back) = kind == 5 ? TABLE_COLOUR | n : FULL_COLOUR | n << 16 | codes.value(i + 3) << 8 | codes.value(i + 4);
                }
                i += need;
            }
        }
    }

    void front(u32 colour) {
        pen.attributes = static_cast<u16>((pen.attributes & ~0x0Fu) | colour);
        pen.ink.front = 0;
    }

    void back(u32 colour) {
        pen.attributes = static_cast<u16>((pen.attributes & ~0xF0u) | colour << 4);
        pen.ink.back = 0;
    }

    void shift(u32 count, bool insert) {
        Spot* line = row(static_cast<u32>(cursor.y));
        const u32 from = static_cast<u32>(cursor.x);
        const u32 room = columns - from;
        if (count > room) count = room;
        for (u32 i = 0; i < room - count; ++i) {
            if (insert) line[columns - 1 - i] = line[columns - 1 - i - count];
            else line[from + i] = line[from + i + count];
        }
        const u32 gap = insert ? from : columns - count;
        wipe(static_cast<u32>(cursor.y), gap, gap + count);
    }

    void keep() {
        kept_cursor = cursor;
        kept_pen = pen;
    }

    void bring_back() {
        place(kept_cursor);
        pen = kept_pen;
    }

    void erase(u32 what, bool whole_screen) {
        const u32 x = static_cast<u32>(cursor.x), y = static_cast<u32>(cursor.y);
        if (what > 2) return;
        waiting_to_wrap = false;
        wipe(y, what == 0 ? x : 0, what == 1 ? x + 1 : columns);
        if (!whole_screen) return;
        for (u32 i = 0; i < rows; ++i)
            if ((i < y && what != 0) || (i > y && what != 1)) wipe(i, 0, columns);
    }

    void obey() {
        const i64 x = cursor.x, y = cursor.y;
        const u32 n = codes.many(0);
        if (codes.mark()) {
            if (codes.mark() == '?' && (codes.final() == 'h' || codes.final() == 'l'))
                for (u32 i = 0; i < codes.count(); ++i)
                    if (codes.value(i) == 25) look.visible = codes.final() == 'h';
            return;
        }
        switch (codes.final()) {
            case 'A': go(x, y - n); break;
            case 'B': go(x, y + n); break;
            case 'C': go(x + n, y); break;
            case 'D': go(x - n, y); break;
            case 'E': go(0, y + n); break;
            case 'F': go(0, y - n); break;
            case 'G': go(static_cast<i64>(n) - 1, y); break;
            case 'd': go(x, static_cast<i64>(n) - 1); break;
            case 'H':
            case 'f': go(static_cast<i64>(codes.many(1)) - 1, static_cast<i64>(n) - 1); break;
            case 'J': erase(codes.value(0), true); break;
            case 'K': erase(codes.value(0), false); break;
            case 'X': wipe(static_cast<u32>(y), static_cast<u32>(x), static_cast<u32>(x) + n); break;
            case '@': shift(n, true); break;
            case 'P': shift(n, false); break;
            case 'S': roll(top, bottom, n, true); break;
            case 'T': roll(top, bottom, n, false); break;
            case 'L':
            case 'M':
                if (cursor.y >= top && cursor.y <= bottom) roll(static_cast<u32>(y), bottom, n, codes.final() == 'M');
                break;
            case 'r': {
                const u32 last = codes.value(1) && codes.value(1) < rows ? codes.value(1) : rows;
                if (n >= last) break;
                top = static_cast<u16>(n - 1);
                bottom = static_cast<u16>(last - 1);
                go(0, 0);
                break;
            }
            case 's': keep(); break;
            case 'u': bring_back(); break;
            case 'm': style(); break;
            default: break;
        }
    }

    void obey_escape() {
        switch (codes.final()) {
            case '7': keep(); break;
            case '8': bring_back(); break;
            case 'M':
                if (static_cast<u32>(cursor.y) == top) roll(top, bottom, 1, false);
                else go(cursor.x, cursor.y - 1);
                break;
            default: break;
        }
    }

    bool write(const u16* text, u64 count) {
        bool bell = false;
        for (u64 i = 0; i < count; ++i) {
            const u16 c = text[i];
            if ((mode & (OUT_CODES | OUT_PROCESSED)) == (OUT_CODES | OUT_PROCESSED)) {
                const Codes::Step step = codes.take(c);
                if (step == Codes::Step::Control) obey();
                if (step == Codes::Step::Escape) obey_escape();
                if (step != Codes::Step::Text) continue;
            }
            if (!(mode & OUT_PROCESSED) || c >= 0x20) {
                put(c);
                continue;
            }
            switch (c) {
                case '\a': bell = true; break;
                case '\b':
                    if (cursor.x) --cursor.x;
                    waiting_to_wrap = false;
                    break;
                case '\t':
                    do put(' ');
                    while (cursor.x % 8 && cursor.x + 1 < columns);
                    break;
                case '\n':
                    waiting_to_wrap = false;
                    if (!(mode & OUT_NO_RETURN)) cursor.x = 0;
                    line_feed();
                    break;
                case '\r': place({ 0, cursor.y }); break;
                default: put(c); break;
            }
        }
        return bell;
    }

    void blit(const Cell* source, u32 stride, const Blit& b) {
        for (i32 y = b.to.top; y <= b.to.bottom; ++y) {
            const Cell* from = source + static_cast<u64>(b.from_y + static_cast<u32>(y - b.to.top)) * stride + b.from_x;
            for (i32 x = b.to.left; x <= b.to.right; ++x) row(static_cast<u32>(y))[x] = Spot{ from[x - b.to.left], {} };
            touch(static_cast<u32>(y));
        }
    }

    u32 fill(u16 unit, u32 count, Coord at) {
        const u32 from = static_cast<u32>(at.y) * columns + static_cast<u32>(at.x);
        const u32 room = static_cast<u32>(rows) * columns - from;
        const u32 n = count < room ? count : room;
        for (u32 i = 0; i < n; ++i) cells[from + i].cell.unit = unit;
        for (u32 y = static_cast<u32>(at.y); n && y <= (from + n - 1) / columns; ++y) touch(y);
        return n;
    }

    void paint(Say say) {
        Brush b(say);
        b.add("\x1b[?25l");
        for (u32 y = first_dirty; dirty() && y <= last_dirty; ++y) {
            b.move(0, y);
            b.cells(row(y), columns);
        }
        clean();
        b.add("\x1b[0m").move(static_cast<u32>(cursor.x), static_cast<u32>(cursor.y));
        if (look.visible) b.add("\x1b[?25h");
    }
};

}
