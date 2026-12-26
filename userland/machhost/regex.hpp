#pragma once
#include "stdlib.hpp"

namespace mach {

struct Regex {
    i32 magic;
    u64 groups;
    const char* end;
    struct Compiled* compiled;
};
static_assert(sizeof(Regex) == 32);
struct RegexMatch {
    i64 start, end;
};

constexpr i32 REG_EXTENDED = 1, REG_ICASE = 2, REG_NOSUB = 4, REG_NEWLINE = 8, REG_LITERAL = 16, REG_PEND = 32, REG_ENHANCED = 0x100;
constexpr i32 REG_NOTBOL = 1, REG_NOTEOL = 2, REG_STARTEND = 4;
constexpr i32 REG_NOMATCH = 1, REG_BADPAT = 2, REG_ECOLLATE = 3, REG_ECTYPE = 4, REG_EESCAPE = 5, REG_ESUBREG = 6, REG_EBRACK = 7, REG_EPAREN = 8, REG_EBRACE = 9, REG_BADBR = 10,
              REG_ERANGE = 11, REG_ESPACE = 12, REG_BADRPT = 13, REG_INVARG = 16;

namespace regex {

constexpr u32 LONGEST = 40000;
constexpr u32 MOST_GROUPS = 64;
constexpr u32 MOST_REPEATS = 255;
constexpr u32 DEEPEST = 200;
constexpr u32 NONE = 0xFFFFFFFF;
constexpr u32 STEPS = 20000000;

enum class Op : u8 { One, Any, Set, Split, Jump, Save, LineStart, LineEnd, WordStart, WordEnd, Edge, Inside, Back, Mark, Moved, Match };

struct Code {
    Op op;
    bool last_first;
    u32 a, b;
};
struct Range {
    u32 low, high;
};
struct Set {
    u32 first, count;
    u32 classes, not_classes;
    bool negated;
};

template <class T>
struct List {
    T* item = nullptr;
    u32 count = 0, room = 0;
    bool failed = false;

    bool add(const T& v) {
        if (count == room) {
            u32 more = room ? room * 2 : 32;
            T* grown = static_cast<T*>(realloc(item, more * sizeof(T)));
            if (!grown) {
                failed = true;
                return false;
            }
            item = grown;
            room = more;
        }
        item[count++] = v;
        return true;
    }
};

}

struct Compiled {
    regex::List<regex::Code> code;
    regex::List<regex::Range> range;
    regex::List<regex::Set> set;
    u32 groups = 0;
    u32 marks = 0;
    i32 flags = 0;
    bool backs = false;
    bool utf8 = false;
};

namespace regex {

constexpr u32 WORD = CT_ALPHA | CT_DIGIT;
inline bool word(u32 c) { return c == '_' || (c != NONE && maskrune(static_cast<i32>(c), WORD)); }

struct Parser {
    Compiled& out;
    const char* at;
    const char* end;
    i32 flags;
    i32 error = 0;
    u32 depth = 0;
    u32 closed[2] = {};

    bool extended() const { return flags & REG_EXTENDED; }
    bool enhanced() const { return flags & REG_ENHANCED; }
    bool more() const { return at < end; }
    bool fail(i32 e) {
        if (!error) error = e;
        return false;
    }
    bool emit(Op op, u32 a = 0, u32 b = 0, bool last_first = false) {
        if (out.code.count >= LONGEST || !out.code.add({ op, last_first, a, b })) return fail(REG_ESPACE);
        return true;
    }
    u32 here() const { return out.code.count; }

    bool open_up(u32 where, u32 count) {
        u32 total = here();
        for (u32 i = 0; i < count; ++i)
            if (!emit(Op::Jump)) return false;
        Code* c = out.code.item;
        for (u32 i = total; i-- > where;) c[i + count] = c[i];
        for (u32 i = where; i < here(); ++i) {
            if (i < where + count) continue;
            if (c[i].op != Op::Split && c[i].op != Op::Jump) continue;
            if (c[i].a >= where) c[i].a += count;
            if (c[i].op == Op::Split && c[i].b >= where) c[i].b += count;
        }
        return true;
    }
    bool copy(u32 from, u32 length) {
        u32 to = here();
        for (u32 i = 0; i < length; ++i) {
            Code c = out.code.item[from + i];
            if (c.op == Op::Split || c.op == Op::Jump) {
                c.a = c.a - from + to;
                if (c.op == Op::Split) c.b = c.b - from + to;
            }
            if (!emit(c.op, c.a, c.b, c.last_first)) return false;
        }
        return true;
    }

    u32 next_character() {
        if (out.utf8) {
            i32 c;
            Partial p{};
            u64 n = decode(&c, at, static_cast<u64>(end - at), &p, true);
            if (n >= 1 && n <= 4) {
                at += n;
                return static_cast<u32>(c);
            }
        }
        return static_cast<u8>(*at++);
    }
    u32 fold(u32 c) const { return flags & REG_ICASE ? static_cast<u32>(tolower_any(static_cast<i32>(c))) : c; }

    bool literal(u32 c) { return emit(Op::One, fold(c)); }

    bool set_element(u32* c) {
        if (at + 1 < end && *at == '[' && (at[1] == '.' || at[1] == '=')) {
            char kind = at[1];
            at += 2;
            if (!more()) return fail(REG_EBRACK);
            *c = next_character();
            if (at + 1 >= end) return fail(REG_EBRACK);
            if (at[0] != kind || at[1] != ']') return fail(REG_ECOLLATE);
            at += 2;
            return true;
        }
        *c = next_character();
        return true;
    }

    bool bracket() {
        if (end - at >= 6 && (strncmp(at, "[:<:]]", 6) == 0 || strncmp(at, "[:>:]]", 6) == 0)) {
            Op op = at[2] == '<' ? Op::WordStart : Op::WordEnd;
            at += 6;
            return emit(op);
        }
        Set s{ out.range.count, 0, 0, 0, false };
        if (more() && *at == '^') {
            s.negated = true;
            ++at;
        }
        for (bool first = true;; first = false) {
            if (!more()) return fail(REG_EBRACK);
            if (*at == ']' && !first) break;
            if (at + 1 < end && at[0] == '[' && at[1] == ':') {
                char name[16];
                u32 n = 0;
                at += 2;
                while (more() && *at != ':' && n < 15) name[n++] = *at++;
                name[n] = 0;
                if (at + 1 >= end) return fail(REG_EBRACK);
                u64 mask = at[0] == ':' && at[1] == ']' ? wctype(name) : 0;
                if (!mask) return fail(REG_ECTYPE);
                if ((flags & REG_ICASE) && (mask & (CT_UPPER | CT_LOWER))) mask |= CT_UPPER | CT_LOWER;
                s.classes |= static_cast<u32>(mask);
                at += 2;
                continue;
            }
            u32 low, high;
            if (!set_element(&low)) return false;
            high = low;
            if (at + 1 < end && at[0] == '-' && at[1] != ']') {
                ++at;
                if (!set_element(&high)) return false;
                if (high < low) return fail(REG_ERANGE);
            }
            if (!out.range.add({ low, high })) return fail(REG_ESPACE);
            ++s.count;
        }
        ++at;
        if (!out.set.add(s)) return fail(REG_ESPACE);
        return emit(Op::Set, out.set.count - 1);
    }

    bool class_set(u32 classes, bool with_line, bool negated) {
        Set s{ out.range.count, 0, classes, 0, negated };
        if (with_line) {
            if (!out.range.add({ '_', '_' })) return fail(REG_ESPACE);
            s.count = 1;
        }
        if (!out.set.add(s)) return fail(REG_ESPACE);
        return emit(Op::Set, out.set.count - 1);
    }

    bool group() {
        if (++depth > DEEPEST) return fail(REG_ESPACE);
        u32 n = ++out.groups;
        if (n >= MOST_GROUPS) return fail(REG_ESPACE);
        if (!emit(Op::Save, n * 2) || !choices(true)) return false;
        if (extended() ? !more() || *at != ')' : end - at < 2 || at[0] != '\\' || at[1] != ')') return fail(REG_EPAREN);
        at += extended() ? 1 : 2;
        --depth;
        if (n < 64) closed[n / 32] |= 1u << (n % 32);
        return emit(Op::Save, n * 2 + 1);
    }

    bool escaped(bool* can_repeat) {
        ++at;
        if (!more()) return fail(REG_EESCAPE);
        char c = *at;
        if (!extended() && c == '(') {
            ++at;
            return group();
        }
        if (c >= '1' && c <= '9' && (!extended() || enhanced())) {
            u32 n = static_cast<u32>(c - '0');
            if (!(closed[0] >> n & 1)) return fail(REG_ESUBREG);
            ++at;
            out.backs = true;
            return emit(Op::Back, n);
        }
        if (c == '<' || c == '>') {
            ++at;
            *can_repeat = false;
            return emit(c == '<' ? Op::WordStart : Op::WordEnd);
        }
        if (enhanced()) {
            u32 classes = c == 'w' || c == 'W' ? WORD : c == 's' || c == 'S' ? CT_SPACE : c == 'd' || c == 'D' ? CT_DIGIT : 0;
            if (classes) {
                ++at;
                return class_set(classes, classes == WORD, c < 'a');
            }
            if (c == 'b' || c == 'B') {
                ++at;
                *can_repeat = false;
                return emit(c == 'b' ? Op::Edge : Op::Inside);
            }
            const char* from = "nrtfae";
            if (const char* k = strchr(from, c)) {
                ++at;
                return literal(static_cast<u8>("\n\r\t\f\a\033"[k - from]));
            }
        }
        return literal(next_character());
    }

    bool number(u32* v) {
        if (!more() || !fmt::digit(*at)) return false;
        *v = 0;
        while (more() && fmt::digit(*at)) {
            *v = *v * 10 + static_cast<u32>(*at++ - '0');
            if (*v > MOST_REPEATS) *v = MOST_REPEATS + 1;
        }
        return true;
    }

    bool star(u32 from, bool nullable) {
        if (nullable) {
            u32 mark = out.marks++;
            if (!open_up(from, 2)) return false;
            if (!emit(Op::Moved, mark) || !emit(Op::Jump, from)) return false;
            out.code.item[from] = { Op::Split, false, from + 1, here() };
            out.code.item[from + 1] = { Op::Mark, false, mark, 0 };
            return true;
        }
        if (!open_up(from, 1) || !emit(Op::Jump, from)) return false;
        out.code.item[from] = { Op::Split, false, from + 1, here() };
        return true;
    }

    bool can_be_empty(u32 from) {
        u8* seen = static_cast<u8*>(calloc(1, here() + 1));
        u32* list = static_cast<u32*>(malloc((here() + 1) * 2 * sizeof(u32)));
        bool empty = false;
        if (seen && list) {
            u32 n = 0;
            list[n++] = from;
            while (n && !empty) {
                u32 pc = list[--n];
                if (pc >= here()) {
                    empty = true;
                    break;
                }
                if (seen[pc]) continue;
                seen[pc] = 1;
                const Code& c = out.code.item[pc];
                if (c.op == Op::One || c.op == Op::Any || c.op == Op::Set) continue;
                if (c.op == Op::Jump) list[n++] = c.a;
                else if (c.op == Op::Split) {
                    list[n++] = c.a;
                    list[n++] = c.b;
                } else {
                    list[n++] = pc + 1;
                }
            }
        } else {
            fail(REG_ESPACE);
        }
        free(seen);
        free(list);
        return empty;
    }

    bool repeat(u32 from, u32 least_count, u32 most_count) {
        bool nullable = can_be_empty(from);
        if (error) return false;
        u32 length = here() - from;
        if (most_count == 0) {
            out.code.count = from;
            return true;
        }
        for (u32 i = 1; i < least_count; ++i)
            if (!copy(from, length)) return false;
        if (most_count == NONE) {
            u32 at_star = from;
            if (least_count) {
                at_star = here();
                if (!copy(from, length)) return false;
            }
            return star(at_star, nullable);
        }
        u32 optional = most_count - least_count;
        u32 body = from;
        if (least_count == 0) {
            if (!open_up(from, 1)) return false;
            out.code.item[from] = { Op::Split, false, from + 1, NONE };
            body = from + 1;
            --optional;
        }
        for (u32 i = 0; i < optional; ++i) {
            if (!emit(Op::Split, here() + 1, NONE) || !copy(body, length)) return false;
        }
        for (u32 i = from; i < here(); ++i)
            if (out.code.item[i].op == Op::Split && out.code.item[i].b == NONE) out.code.item[i].b = here();
        return true;
    }

    bool ends_here(bool inside) const {
        if (!more()) return true;
        if (extended()) return *at == '|' || (*at == ')' && inside);
        return end - at >= 2 && at[0] == '\\' && ((at[1] == ')' && inside) || (at[1] == '|' && enhanced()));
    }

    bool sequence(bool inside) {
        bool first = true;
        while (!ends_here(inside)) {
            u32 from = here();
            bool can_repeat = true, anchored = false;
            char c = *at;
            if (flags & REG_LITERAL) {
                if (!literal(next_character())) return false;
                continue;
            }
            if (c == '\\') {
                if (!extended() && at + 1 < end && at[1] == ')') return fail(REG_EPAREN);
                if (!extended() && at + 1 < end && at[1] == '{' && first) return fail(REG_BADRPT);
                if (!escaped(&can_repeat)) return false;
            } else if (c == '[') {
                ++at;
                if (!bracket()) return false;
            } else if (c == '.') {
                ++at;
                if (!emit(Op::Any)) return false;
            } else if (extended() && c == '(') {
                ++at;
                if (!group()) return false;
            } else if (extended() && c == ')') {
                return fail(REG_EPAREN);
            } else if (c == '^' && (extended() || first)) {
                ++at;
                anchored = true;
                if (!emit(Op::LineStart)) return false;
                if (extended() && more() && (*at == '*' || *at == '+' || *at == '?')) return fail(REG_BADRPT);
            } else if (c == '$' && (extended() || (++at, ends_here(inside)))) {
                if (extended()) ++at;
                if (!emit(Op::LineEnd)) return false;
            } else if (extended() && (c == '*' || c == '+' || c == '?' || (c == '{' && at + 1 < end && fmt::digit(at[1])))) {
                return fail(REG_BADRPT);
            } else {
                if (!extended() && c == '$') --at;
                if (!literal(next_character())) return false;
            }
            if (anchored && !extended()) continue;
            first = false;
            for (;;) {
                if (!more()) break;
                u32 low = NONE, high = NONE;
                c = *at;
                bool escape = !extended() && c == '\\' && at + 1 < end;
                char mark = escape ? at[1] : c;
                if (c == '*') {
                    low = 0;
                    ++at;
                } else if ((extended() || (escape && enhanced())) && (mark == '+' || mark == '?')) {
                    low = mark == '+';
                    high = mark == '+' ? NONE : 1;
                    at += escape ? 2 : 1;
                } else if (extended() ? c == '{' && at + 1 < end && fmt::digit(at[1]) : escape && mark == '{') {
                    at += escape ? 2 : 1;
                    if (!number(&low)) return fail(REG_BADBR);
                    high = low;
                    if (more() && *at == ',') {
                        ++at;
                        high = NONE;
                        number(&high);
                    }
                    if (!more()) return fail(REG_EBRACE);
                    if (extended() ? *at != '}' : end - at < 2 || at[0] != '\\' || at[1] != '}') return fail(REG_BADBR);
                    at += extended() ? 1 : 2;
                    if (low > MOST_REPEATS || (high != NONE && (high > MOST_REPEATS || high < low))) return fail(REG_BADBR);
                } else {
                    break;
                }
                if (!can_repeat) return fail(REG_BADRPT);
                if (!repeat(from, low, high)) return false;
            }
        }
        return true;
    }

    bool choices(bool inside) {
        u32 from = here();
        if (!sequence(inside)) return false;
        while (more() && (extended() ? *at == '|' : at[0] == '\\' && end - at >= 2 && at[1] == '|' && enhanced())) {
            if (flags & REG_LITERAL) break;
            at += extended() ? 1 : 2;
            if (!open_up(from, 1) || !emit(Op::Jump, NONE)) return false;
            out.code.item[from] = { Op::Split, false, from + 1, here() };
            u32 leave = here() - 1;
            if (!choices(inside)) return false;
            out.code.item[leave].a = here();
            return true;
        }
        return true;
    }
};

struct Input {
    const Compiled& c;
    const char* start;
    const char* low;
    const char* end;
    i32 flags;

    u32 at(const char* p, u32* used) const {
        if (p >= end) {
            *used = 0;
            return NONE;
        }
        if (c.utf8 && static_cast<u8>(*p) >= 0x80) {
            i32 v;
            Partial state{};
            u64 n = decode(&v, p, static_cast<u64>(end - p), &state, true);
            if (n >= 1 && n <= 4) {
                *used = static_cast<u32>(n);
                return static_cast<u32>(v);
            }
        }
        *used = 1;
        return static_cast<u8>(*p);
    }
    u32 before(const char* p) const {
        if (p <= low) return NONE;
        if (c.utf8 && static_cast<u8>(p[-1]) >= 0x80) {
            for (u32 n = 2; n <= 4 && p - n >= low; ++n) {
                u32 used, v = at(p - n, &used);
                if (used == n) return v;
            }
        }
        return static_cast<u8>(p[-1]);
    }
    bool in_set(const Set& s, u32 v) const {
        if (s.negated && v == '\n' && (c.flags & REG_NEWLINE)) return false;
        auto has = [&](u32 x) {
            for (u32 i = 0; i < s.count; ++i)
                if (x >= c.range.item[s.first + i].low && x <= c.range.item[s.first + i].high) return true;
            return s.classes && maskrune(static_cast<i32>(x), s.classes) != 0;
        };
        bool hit = has(v);
        if (!hit && (c.flags & REG_ICASE)) hit = has(static_cast<u32>(tolower_any(static_cast<i32>(v)))) || has(static_cast<u32>(toupper_any(static_cast<i32>(v))));
        return hit != s.negated;
    }
    bool takes(const Code& k, u32 v) const {
        if (v == NONE) return false;
        if (k.op == Op::One) return k.a == v || ((c.flags & REG_ICASE) && k.a == static_cast<u32>(tolower_any(static_cast<i32>(v))));
        if (k.op == Op::Any) return v != '\n' || !(c.flags & REG_NEWLINE);
        return in_set(c.set.item[k.a], v);
    }
    bool holds(const Code& k, const char* p) const {
        u32 used, next = at(p, &used), last = before(p);
        switch (k.op) {
            case Op::LineStart: return (p == start && !(flags & REG_NOTBOL)) || (last == '\n' && (c.flags & REG_NEWLINE));
            case Op::LineEnd: return (p == end && !(flags & REG_NOTEOL)) || (next == '\n' && (c.flags & REG_NEWLINE));
            case Op::WordStart: return word(next) && !word(last);
            case Op::WordEnd: return !word(next) && word(last);
            case Op::Edge: return word(next) != word(last);
            case Op::Inside: return word(next) == word(last);
            default: return true;
        }
    }
};

using Slots = i32*;

struct Runner {
    const Input& in;
    u32 slots;
    u32 kept;
    u32 count;
    i32* memory = nullptr;
    Slots best = nullptr;
    bool found = false;
    u32 steps = 0;

    bool better(Slots a, Slots b) const {
        if (a[0] != b[0]) return a[0] < b[0];
        for (u32 i = 1; i * 2 + 1 < kept; ++i) {
            i32 as = a[i * 2], ae = a[i * 2 + 1], bs = b[i * 2], be = b[i * 2 + 1];
            if (as == bs && ae == be) continue;
            if (as < 0 || bs < 0) return bs < 0;
            if (as != bs) return as < bs;
            if (ae < as || be < bs) return false;
            return ae > be;
        }
        return false;
    }

    struct Threads {
        u32* pc;
        u32* place;
        i32* slot;
        u32 count;
    };

    void add(Threads& t, u32 pc, const char* p, Slots s, u32* stack) {
        const Code* code = in.c.code.item;
        u32 depth = 0;
        stack[depth++] = pc;
        stack[depth++] = NONE;
        i32 position = static_cast<i32>(p - in.start);
        while (depth) {
            u32 what = stack[--depth];
            u32 value = stack[--depth];
            if (what != NONE) {
                s[what] = static_cast<i32>(value);
                continue;
            }
            pc = value;
            u32 known = t.place[pc];
            bool here = known < t.count && t.pc[known] == pc;
            if (here && !better(s, t.slot + known * slots)) continue;
            if (!here) {
                known = t.count++;
                t.place[pc] = known;
                t.pc[known] = pc;
            }
            memcpy(t.slot + known * slots, s, slots * sizeof(i32));
            const Code& k = code[pc];
            auto go = [&](u32 to) {
                stack[depth++] = to;
                stack[depth++] = NONE;
            };
            switch (k.op) {
                case Op::Jump: go(k.a); break;
                case Op::Split:
                    go(k.b);
                    go(k.a);
                    break;
                case Op::Save:
                case Op::Mark: {
                    u32 which = k.op == Op::Save ? k.a : kept + k.a;
                    if (which < slots) {
                        stack[depth++] = static_cast<u32>(s[which]);
                        stack[depth++] = which;
                        s[which] = position;
                    }
                    go(pc + 1);
                    break;
                }
                case Op::Moved:
                    if (s[kept + k.a] != position) go(pc + 1);
                    break;
                case Op::LineStart:
                case Op::LineEnd:
                case Op::WordStart:
                case Op::WordEnd:
                case Op::Edge:
                case Op::Inside:
                    if (in.holds(k, p)) go(pc + 1);
                    break;
                default: break;
            }
        }
    }

    i32 run(const char* from) {
        u32 n = in.c.code.count;
        u64 each = (static_cast<u64>(n) * 2 + static_cast<u64>(n) * slots) * 4;
        u64 stack_words = static_cast<u64>(n) * 8 + 64;
        memory = static_cast<i32*>(malloc(each * 2 + stack_words * 4 + slots * 8));
        if (!memory) return REG_ESPACE;
        u32* words = reinterpret_cast<u32*>(memory);
        Threads now{ words, words + n, memory + 2 * n, 0 };
        words += each / 4;
        Threads next{ words, words + n, reinterpret_cast<i32*>(words + 2 * n), 0 };
        words += each / 4;
        u32* stack = words;
        Slots s = reinterpret_cast<i32*>(words + stack_words);
        best = s + slots;
        memset(now.place, 0, n * 4);
        memset(next.place, 0, n * 4);
        for (const char* p = from;;) {
            if (!found) {
                for (u32 i = 0; i < slots; ++i) s[i] = -1;
                s[0] = static_cast<i32>(p - in.start);
                add(now, 0, p, s, stack);
            }
            if (now.count == 0 && found) break;
            u32 used, v = in.at(p, &used);
            for (u32 i = 0; i < now.count; ++i) {
                const Code& k = in.c.code.item[now.pc[i]];
                Slots mine = now.slot + i * slots;
                if (k.op == Op::Match) {
                    i32 length = static_cast<i32>(p - in.start);
                    if (!found || mine[0] < best[0] || (mine[0] == best[0] && (length > best[1] || (length == best[1] && better(mine, best))))) {
                        memcpy(best, mine, slots * 4);
                        best[1] = length;
                        found = true;
                    }
                } else if ((k.op == Op::One || k.op == Op::Any || k.op == Op::Set) && in.takes(k, v) && (!found || mine[0] <= best[0])) {
                    memcpy(s, mine, slots * 4);
                    add(next, now.pc[i] + 1, p + used, s, stack);
                }
            }
            if (p >= in.end) break;
            p += used;
            Threads t = now;
            now = next;
            next = t;
            next.count = 0;
            if (slots <= 2 && found && (in.c.flags & REG_NOSUB)) break;
        }
        return found ? 0 : REG_NOMATCH;
    }

    struct Choice {
        u32 pc;
        i32 position;
        u32 slot;
        i32 value;
    };

    i32 run_backs(const char* from) {
        List<Choice> trail;
        memory = static_cast<i32*>(malloc(slots * 8));
        if (!memory) return REG_ESPACE;
        Slots s = memory;
        best = memory + slots;
        const Code* code = in.c.code.item;
        i32 result = REG_NOMATCH;
        for (const char* first = from;; ++first) {
            for (u32 i = 0; i < slots; ++i) s[i] = -1;
            s[0] = static_cast<i32>(first - in.start);
            trail.count = 0;
            u32 pc = 0;
            const char* p = first;
            auto set = [&](u32 which, i32 v) {
                trail.add({ NONE, 0, which, s[which] });
                s[which] = v;
            };
            for (;;) {
                if (++steps > STEPS || trail.failed) {
                    result = REG_ESPACE;
                    break;
                }
                const Code& k = code[pc];
                bool ok = true;
                u32 used;
                switch (k.op) {
                    case Op::One:
                    case Op::Any:
                    case Op::Set:
                        ok = in.takes(k, in.at(p, &used));
                        p += ok ? used : 0;
                        ++pc;
                        break;
                    case Op::Jump: pc = k.a; break;
                    case Op::Split:
                        trail.add({ k.b, static_cast<i32>(p - in.start), 0, 0 });
                        pc = k.a;
                        break;
                    case Op::Save:
                        set(k.a, static_cast<i32>(p - in.start));
                        ++pc;
                        break;
                    case Op::Mark:
                        set(kept + k.a, static_cast<i32>(p - in.start));
                        ++pc;
                        break;
                    case Op::Moved:
                        ok = s[kept + k.a] != p - in.start;
                        ++pc;
                        break;
                    case Op::Back: {
                        i32 a = s[k.a * 2], b = s[k.a * 2 + 1];
                        ok = a >= 0 && b >= a && in.end - p >= b - a;
                        for (i32 i = 0; ok && i < b - a; ++i) {
                            char x = in.start[a + i], y = p[i];
                            ok = x == y || ((in.c.flags & REG_ICASE) && plain_lower(x) == plain_lower(y));
                        }
                        if (ok) p += b - a;
                        ++pc;
                        break;
                    }
                    case Op::Match: {
                        i32 length = static_cast<i32>(p - in.start);
                        if (!found || length > best[1] || (length == best[1] && better(s, best))) {
                            memcpy(best, s, slots * 4);
                            best[1] = length;
                            found = true;
                        }
                        ok = false;
                        break;
                    }
                    default:
                        ok = in.holds(k, p);
                        ++pc;
                        break;
                }
                if (ok) continue;
                bool resumed = false;
                while (trail.count) {
                    Choice c = trail.item[--trail.count];
                    if (c.pc == NONE) {
                        s[c.slot] = c.value;
                        continue;
                    }
                    pc = c.pc;
                    p = in.start + c.position;
                    resumed = true;
                    break;
                }
                if (!resumed) break;
            }
            if (result == REG_ESPACE) break;
            if (found) {
                result = 0;
                break;
            }
            if (first >= in.end) break;
        }
        free(trail.item);
        return result;
    }
};

}

inline void regfree(Regex* r) {
    Compiled* c = r->compiled;
    if (!c) return;
    free(c->code.item);
    free(c->range.item);
    free(c->set.item);
    free(c);
    r->compiled = nullptr;
}

inline i32 regcomp(Regex* r, const char* pattern, i32 flags) {
    if ((flags & REG_EXTENDED) && (flags & REG_LITERAL)) return REG_INVARG;
    const char* end = flags & REG_PEND ? r->end : pattern + strlen(pattern);
    Compiled* c = static_cast<Compiled*>(malloc(sizeof(Compiled)));
    if (!c) return REG_ESPACE;
    *c = Compiled{};
    c->flags = flags;
    c->utf8 = utf8_now();
    r->compiled = c;
    regex::Parser p{ *c, pattern, end, flags };
    bool ok = p.choices(false);
    if (ok && p.more()) ok = p.fail(REG_EPAREN);
    if (ok) ok = p.emit(regex::Op::Match);
    if (!ok) {
        regfree(r);
        return p.error ? p.error : REG_ESPACE;
    }
    r->magic = 0xF265;
    r->groups = c->groups;
    return 0;
}

inline i32 regexec(const Regex* r, const char* text, u64 count, RegexMatch* out, i32 flags) {
    const Compiled* c = r->compiled;
    if (!c || r->magic != 0xF265) return REG_BADPAT;
    const char *start = text, *end;
    if (flags & REG_STARTEND) {
        start = text + out[0].start;
        end = text + out[0].end;
    } else {
        end = text + strlen(text);
    }
    if (end - start > 0x7FFFFFF0) return REG_ESPACE;
    if (c->flags & REG_NOSUB) count = 0;
    u32 kept = c->backs ? 2 * c->groups + 2 : 2 * static_cast<u32>(least<u64>(most<u64>(count, 1), c->groups + 1));
    regex::Input in{ *c, start, flags & REG_STARTEND ? text : start, end, flags };
    regex::Runner run{ in, kept + c->marks, kept, 0 };
    i32 e = c->backs ? run.run_backs(start) : run.run(start);
    if (e == 0) {
        i64 base = start - text;
        for (u64 i = 0; i < count; ++i) {
            bool have = i * 2 + 1 < kept && run.best[i * 2] >= 0 && run.best[i * 2 + 1] >= run.best[i * 2];
            out[i] = have ? RegexMatch{ base + run.best[i * 2], base + run.best[i * 2 + 1] } : RegexMatch{ -1, -1 };
        }
    }
    free(run.memory);
    return e;
}
inline i32 regnexec(const Regex* r, const char* text, u64 length, u64 count, RegexMatch* out, i32 flags) {
    RegexMatch one[1];
    if (count == 0) out = one;
    out[0] = { 0, static_cast<i64>(length) };
    return regexec(r, text, count, out, flags | REG_STARTEND);
}
inline u64 regerror(i32 e, const Regex*, char* to, u64 room) {
    static const char* const texts[] = { "no error", "regexec() failed to match", "invalid regular expression", "invalid collating element", "invalid character class", "trailing backslash (\\)",
                                         "invalid backreference number", "brackets ([ ]) not balanced", "parentheses not balanced", "braces not balanced", "invalid repetition count(s)",
                                         "invalid character range", "out of memory", "repetition-operator operand invalid", "empty (sub)expression", "\"can't happen\" -- you found a bug", "invalid argument to regex routine" };
    const char* text = e >= 0 && e <= 16 ? texts[e] : "*** unknown regexp error code ***";
    return strlcpy(to, text, room) + 1;
}

}
