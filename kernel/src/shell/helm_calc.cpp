#include <cosmos/helm_rows.hpp>
#include <cosmos/civil.hpp>
#include <cosmos/clock.hpp>

namespace helm {

namespace {

enum class Unit : u8 { Number, Size, Span, Date };

struct Value {
    i64 num;
    i64 den;
    Unit unit;
};

constexpr i64 LARGEST = 0x7FFFFFFFFFFFFFFFll;

i64 magnitude(i64 v) { return v < 0 ? -v : v; }

i64 common(i64 a, i64 b) {
    while (b) { i64 t = a % b; a = b; b = t; }
    return a ? a : 1;
}

bool times(i64 a, i64 b, i64* out) { return !__builtin_mul_overflow(a, b, out) && *out >= -LARGEST; }
bool plus(i64 a, i64 b, i64* out) { return !__builtin_add_overflow(a, b, out) && *out >= -LARGEST; }

struct Scale {
    const char* name;
    i64 num;
    i64 den;
    Unit unit;
};

constexpr Scale SCALES[] = {
    {"b", 1, 1, Unit::Size}, {"kib", 1ll << 10, 1, Unit::Size}, {"mib", 1ll << 20, 1, Unit::Size}, {"gib", 1ll << 30, 1, Unit::Size}, {"tib", 1ll << 40, 1, Unit::Size},
    {"kb", 1000, 1, Unit::Size}, {"mb", 1000000, 1, Unit::Size}, {"gb", 1000000000, 1, Unit::Size}, {"tb", 1000000000000, 1, Unit::Size},
    {"ms", 1, 1, Unit::Span}, {"s", 1000, 1, Unit::Span}, {"min", 60000, 1, Unit::Span}, {"h", 3600000, 1, Unit::Span}, {"d", 86400000, 1, Unit::Span}, {"w", 604800000, 1, Unit::Span},
};

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
bool letter(char c) { return lower(c) >= 'a' && lower(c) <= 'z'; }
bool digit(char c) { return c >= '0' && c <= '9'; }

const Scale* scale_named(const char* s, u32 n) {
    for (const Scale& u : SCALES) {
        u32 k = 0;
        while (k < n && u.name[k] && lower(s[k]) == u.name[k]) ++k;
        if (k == n && !u.name[k]) return &u;
    }
    return nullptr;
}

struct Reader {
    const char* s;
    u32 i = 0;
    u64 now_ms = 0;
    const char* why = nullptr;
    u32 depth = 0;

    bool fail(const char* text) { if (!why) why = text; return false; }
    void space() { while (s[i] == ' ' || s[i] == '\t') ++i; }

    bool word(const char* w) {
        space();
        u32 k = 0;
        while (w[k] && lower(s[i + k]) == w[k]) ++k;
        if (w[k] || letter(s[i + k])) return false;
        i += k;
        return true;
    }

    bool settle(Value* v) {
        if (v->den < 0) { v->num = -v->num; v->den = -v->den; }
        i64 g = common(magnitude(v->num), v->den);
        v->num /= g;
        v->den /= g;
        return true;
    }

    bool multiply(Value* a, const Value& b) {
        i64 g = common(magnitude(a->num), b.den), h = common(magnitude(b.num), a->den);
        if (!times(a->num / g, b.num / h, &a->num) || !times(a->den / h, b.den / g, &a->den)) return fail("the answer is too large to work out exactly");
        return settle(a);
    }

    bool divide(Value* a, const Value& b) {
        if (b.num == 0) return fail("cannot divide by zero");
        Value turned{b.num < 0 ? -b.den : b.den, magnitude(b.num), b.unit};
        return multiply(a, turned);
    }

    bool add(Value* a, const Value& b, bool minus) {
        i64 g = common(a->den, b.den);
        i64 left, right, den, sum;
        if (!times(a->num, b.den / g, &left) || !times(b.num, a->den / g, &right) || !times(a->den, b.den / g, &den) || !plus(left, minus ? -right : right, &sum))
            return fail("the answer is too large to work out exactly");
        a->num = sum;
        a->den = den;
        return settle(a);
    }

    bool date(Value* v) {
        char text[24];
        u32 n = 0;
        while (n + 1 < sizeof(text) && (digit(s[i + n]) || s[i + n] == '-' || s[i + n] == ':' || (s[i + n] == 'T' && n == 10))) { text[n] = s[i + n]; ++n; }
        text[n] = 0;
        u64 ms = 0;
        if (!rows::parse_value(rows::Kind::Time, text, &ms)) return fail("that is not a date: write 2026-10-01 or 2026-10-01T12:30");
        i += n;
        *v = Value{static_cast<i64>(ms), 1, Unit::Date};
        return true;
    }

    bool number(Value* v) {
        u32 n = 0;
        while (digit(s[i + n])) ++n;
        if (n == 4 && s[i + 4] == '-' && digit(s[i + 5]) && digit(s[i + 6]) && s[i + 7] == '-') return date(v);
        *v = Value{0, 1, Unit::Number};
        bool any = false, point = false;
        for (;; ++i) {
            char c = s[i];
            if (c == '.' && !point && digit(s[i + 1])) { point = true; continue; }
            if (c == '_' && any && digit(s[i + 1])) continue;
            if (!digit(c)) break;
            any = true;
            if (!times(v->num, 10, &v->num) || !plus(v->num, c - '0', &v->num) || (point && !times(v->den, 10, &v->den))) return fail("that number has too many digits");
        }
        if (!any) return fail("a number was expected");
        settle(v);
        u32 back = i;
        space();
        u32 len = 0;
        while (letter(s[i + len])) ++len;
        const Scale* u = len ? scale_named(s + i, len) : nullptr;
        if (u) {
            i += len;
            if (!multiply(v, Value{u->num, u->den, Unit::Number})) return false;
            v->unit = u->unit;
        } else {
            i = back;
            if (letter(s[i])) return fail("unknown unit: sizes are B KiB MiB GiB TiB KB MB GB TB, times are ms s min h d w");
        }
        return true;
    }

    bool atom(Value* v) {
        space();
        if (depth > 24) return fail("too many brackets inside one another");
        if (s[i] == '-' || s[i] == '+') {
            const bool minus = s[i++] == '-';
            ++depth;
            bool ok = power(v);
            --depth;
            if (ok && v->unit == Unit::Date) return fail("a date cannot be negative");
            if (ok && minus) v->num = -v->num;
            return ok;
        }
        if (s[i] == '(') {
            ++i;
            ++depth;
            bool ok = sum(v);
            --depth;
            if (!ok) return false;
            space();
            if (s[i] != ')') return fail("a closing bracket is missing");
            ++i;
        } else if (word("now")) {
            if (!now_ms) return fail("the clock is not set");
            *v = Value{static_cast<i64>(now_ms), 1, Unit::Date};
        } else if (!s[i]) {
            return fail("a number was expected at the end");
        } else if (!number(v)) {
            return false;
        }
        space();
        if (s[i] == '%') {
            ++i;
            if (v->unit != Unit::Number) return fail("a percentage has to be a plain number");
            return divide(v, Value{100, 1, Unit::Number});
        }
        return true;
    }

    bool power(Value* v) {
        if (!atom(v)) return false;
        space();
        if (s[i] != '^') return true;
        ++i;
        Value e;
        ++depth;
        bool ok = depth <= 24 ? power(&e) : fail("too many brackets inside one another");
        --depth;
        if (!ok) return false;
        if (v->unit != Unit::Number || e.unit != Unit::Number || e.den != 1) return fail("a power needs plain numbers, and the second has to be whole");
        if (v->num == 0 && e.num < 0) return fail("cannot divide by zero");
        u64 count = static_cast<u64>(magnitude(e.num));
        Value base = *v;
        if (e.num < 0) {
            base = Value{1, 1, Unit::Number};
            if (!divide(&base, *v)) return false;
        }
        *v = Value{1, 1, Unit::Number};
        if (base.den == 1 && magnitude(base.num) <= 1) {
            if (count && (base.num == 0 || (base.num < 0 && (count & 1)))) *v = base;
            return true;
        }
        if (count > 63) return fail("the answer is too large to work out exactly");
        while (count--)
            if (!multiply(v, base)) return false;
        return true;
    }

    bool product(Value* v) {
        if (!power(v)) return false;
        for (;;) {
            space();
            const bool star = s[i] == '*', slash = s[i] == '/';
            if (star || slash) ++i;
            const bool of = !star && !slash && word("of");
            const bool rest = !star && !slash && !of && word("mod");
            if (!star && !slash && !of && !rest) return true;
            Value b;
            if (!power(&b)) return false;
            if (v->unit == Unit::Date || b.unit == Unit::Date) return fail("dates can only be added to and taken from");
            if (rest) {
                if (v->unit != b.unit) return fail("mod needs two values of the same kind");
                if (b.num == 0) return fail("cannot divide by zero");
                Value share = *v;
                if (!divide(&share, b)) return false;
                i64 whole = share.num / share.den;
                if (share.num < 0 && share.num % share.den) --whole;
                Value part = b;
                if (!multiply(&part, Value{whole, 1, Unit::Number}) || !add(v, part, true)) return false;
                continue;
            }
            if (slash) {
                if (b.unit != Unit::Number && b.unit != v->unit) return fail("cannot divide those two kinds of value");
                if (!divide(v, b)) return false;
                if (b.unit != Unit::Number) v->unit = Unit::Number;
            } else {
                if (v->unit != Unit::Number && b.unit != Unit::Number) return fail("cannot multiply two sizes or two times");
                if (!multiply(v, b)) return false;
                if (b.unit != Unit::Number) v->unit = b.unit;
            }
        }
    }

    bool sum(Value* v) {
        if (!product(v)) return false;
        for (;;) {
            space();
            if (s[i] != '+' && s[i] != '-') return true;
            const bool minus = s[i++] == '-';
            Value b;
            if (!product(&b)) return false;
            Unit result = v->unit;
            if (v->unit == Unit::Date && b.unit == Unit::Date) {
                if (!minus) return fail("two dates cannot be added");
                result = Unit::Span;
            } else if (v->unit == Unit::Span && b.unit == Unit::Date && !minus) {
                result = Unit::Date;
            } else if (!(v->unit == Unit::Date && b.unit == Unit::Span) && v->unit != b.unit) {
                return fail("cannot add or take away two different kinds of value");
            }
            if (!add(v, b, minus)) return false;
            v->unit = result;
        }
    }
};

struct Text {
    char* out;
    u32 cap;
    u32 n = 0;
    void put(char c) { if (n + 1 < cap) out[n++] = c; out[n] = 0; }
    void str(const char* t) { while (*t) put(*t++); }
    void num(u64 v, u32 width = 1) {
        char back[24];
        u32 d = 0;
        while (v || d < width) { back[d++] = static_cast<char>('0' + v % 10); v /= 10; }
        while (d) put(back[--d]);
    }
};

void decimal(Text& t, i64 num, i64 den, u32 places) {
    if (num < 0) t.put('-');
    u64 top = static_cast<u64>(magnitude(num)), bottom = static_cast<u64>(den);
    u64 whole = top / bottom, rest = top % bottom;
    char digits[12];
    for (u32 i = 0; i <= places; ++i) {
        u64 d = 0, left = rest;
        rest = 0;
        for (u32 k = 0; k < 10; ++k) {
            if (rest >= bottom - left) { rest -= bottom - left; ++d; }
            else rest += left;
        }
        digits[i] = static_cast<char>(d);
    }
    bool carry = digits[places] >= 5;
    for (u32 i = places; carry && i-- > 0;) {
        carry = digits[i] == 9;
        digits[i] = carry ? 0 : static_cast<char>(digits[i] + 1);
    }
    if (carry) ++whole;
    t.num(whole);
    u32 used = places;
    while (used && !digits[used - 1]) --used;
    if (!used) return;
    t.put('.');
    for (u32 i = 0; i < used; ++i) t.put(static_cast<char>('0' + digits[i]));
}

void span(Text& t, i64 num, i64 den) {
    if (num < 0) t.put('-');
    u64 ms = static_cast<u64>(magnitude(num)) / static_cast<u64>(den);
    if (static_cast<u64>(magnitude(num)) % static_cast<u64>(den) >= static_cast<u64>(den - den / 2)) ++ms;
    static constexpr struct { u64 size; const char* name; } parts[] = {{86400000, " d"}, {3600000, " h"}, {60000, " min"}, {1000, " s"}, {1, " ms"}};
    bool any = false;
    for (const auto& p : parts) {
        u64 v = ms / p.size;
        ms %= p.size;
        if (!v) continue;
        if (any) t.put(' ');
        t.num(v);
        t.str(p.name);
        any = true;
    }
    if (!any) t.str("0 s");
}

bool write_value(const Value& v, char* out, u32 cap, const char** why) {
    Text t{out, cap};
    out[0] = 0;
    if (v.unit == Unit::Number) {
        decimal(t, v.num, v.den, 9);
    } else if (v.unit == Unit::Span) {
        span(t, v.num, v.den);
    } else if (v.unit == Unit::Size) {
        static const char* names[] = {" B", " KiB", " MiB", " GiB", " TiB"};
        u64 whole = static_cast<u64>(magnitude(v.num)) / static_cast<u64>(v.den);
        u32 step = 0;
        while (step < 4 && (whole >> (10 * (step + 1)))) ++step;
        i64 den = v.den, num = v.num;
        for (u32 i = 0; i < step * 10; ++i) {
            if (num % 2 == 0) num /= 2;
            else if (den <= LARGEST / 2) den *= 2;
            else num /= 2;
        }
        decimal(t, num, den, 3);
        t.str(names[step]);
    } else {
        i64 ms = v.num / v.den;
        if (ms < 0 || ms / 1000 >= 253402300800ll) { *why = "that date is out of range"; return false; }
        char iso[24];
        civil::format_iso(civil::from_unix(static_cast<u64>(ms) / 1000), iso);
        iso[10] = 0;
        t.str(iso);
        u64 day = static_cast<u64>(ms) / 1000 % 86400;
        if (day) {
            t.put(' ');
            t.num(day / 3600, 2);
            t.put(':');
            t.num(day / 60 % 60, 2);
            if (day % 60) { t.put(':'); t.num(day % 60, 2); }
        }
    }
    return true;
}

int cmd_calc(Shell&, Io& io, u32 argc, char** argv) {
    if (argc < 2) { print_error(io, "usage: = 15% of 240   = 3GiB / 700MiB   = now - 2026-10-01   = 1.5h * 4 in min"); return 2; }
    char text[512];
    u32 n = 0;
    for (u32 i = 1; i < argc; ++i) {
        u32 len = static_cast<u32>(cstr::length(argv[i]));
        if (n + len + 2 > sizeof(text)) { print_error(io, "the sum is too long"); return 1; }
        if (i > 1) text[n++] = ' ';
        mem::copy(text + n, argv[i], len);
        n += len;
    }
    text[n] = 0;
    char answer[calc::ANSWER_BYTES];
    const char* why = nullptr;
    if (!calc::evaluate(text, clock::now_ms(), answer, sizeof(answer), &why)) { print_error(io, why); return 1; }
    io.out.rgb(palette::MINT);
    io.out.str(answer);
    io.out.reset();
    io.out.put('\n');
    return 0;
}

constexpr Command COMMANDS[] = {
    {"=", "= SUM", "work out a sum: + - * / ^ mod, 15% of 240, sizes (3GiB), times (90min), dates (now - 2026-10-01), ... in MiB", &cmd_calc, "", CMD_LITERAL | CMD_EXACT, nullptr, "= 15% of 240"},
};

constexpr Table TABLE{"sums", COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0])};

}

namespace calc {

bool evaluate(const char* text, u64 now_ms, char* out, u32 cap, const char** why) {
    Reader r{text};
    r.now_ms = now_ms;
    Value v{};
    out[0] = 0;
    bool ok = r.sum(&v);
    const Scale* in = nullptr;
    if (ok && r.word("in")) {
        r.space();
        u32 n = 0;
        while (letter(r.s[r.i + n])) ++n;
        in = n ? scale_named(r.s + r.i, n) : nullptr;
        if (!in) ok = r.fail("unknown unit after in: use B KiB MiB GiB TiB KB MB GB TB, or ms s min h d w");
        else if (in->unit != v.unit) ok = r.fail("that value cannot be shown in that unit");
        else r.i += n;
    }
    r.space();
    if (ok && r.s[r.i]) ok = r.fail("something is left over at the end of the sum");
    if (ok && in) {
        ok = r.divide(&v, Value{in->num, in->den, Unit::Number});
        if (ok) {
            Text t{out, cap};
            decimal(t, v.num, v.den, 9);
            t.put(' ');
            static const char* shown[] = {"B", "KiB", "MiB", "GiB", "TiB", "KB", "MB", "GB", "TB"};
            u32 at = static_cast<u32>(in - SCALES);
            t.str(at < 9 ? shown[at] : in->name);
        }
        *why = r.why;
        return ok;
    }
    if (ok) ok = write_value(v, out, cap, &r.why);
    *why = r.why;
    return ok;
}

}

void register_calc_commands() { register_table(&TABLE); }

}
