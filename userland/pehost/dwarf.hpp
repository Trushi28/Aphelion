#pragma once
#include <cosmos/types.hpp>

namespace pehost::dwarf {

constexpr u32 COLUMNS = 33;
constexpr u32 RETURN_COLUMN = 16;
constexpr u32 STACK_COLUMN = 7;
constexpr u32 FIRST_VECTOR = 17;
constexpr u32 STATES = 4;
constexpr u32 EXPRESSION_STACK = 16;

struct Memory {
    u64 low;
    u64 high;

    bool holds(u64 at, u64 bytes) const { return at >= low && at <= high && bytes <= high - at; }
};

struct Machine {
    u64 general[RETURN_COLUMN + 1];
    u64 vector[16][2];
};

#if defined(__SANITIZE_ADDRESS__)
#define PEHOST_RAW __attribute__((no_sanitize("address", "undefined"), noinline))
#else
#define PEHOST_RAW
#endif

template <typename T>
PEHOST_RAW inline T peek(u64 at) {
    T v;
    __builtin_memcpy(&v, reinterpret_cast<const void*>(at), sizeof(T));
    return v;
}

struct Reader {
    const u8* at;
    const u8* end;
    bool bad;

    Reader(const u8* a, const u8* e) : at(a), end(e), bad(a == nullptr || a > e) {}

    bool has(u64 n) {
        if (!bad && n <= static_cast<u64>(end - at)) return true;
        bad = true;
        return false;
    }

    template <typename T>
    T take() {
        if (!has(sizeof(T))) return T{};
        T v = peek<T>(reinterpret_cast<u64>(at));
        at += sizeof(T);
        return v;
    }

    void skip(u64 n) {
        if (has(n)) at += n;
    }

    u64 unsigned_number() {
        u64 v = 0;
        for (u32 shift = 0; !bad; shift += 7) {
            u8 b = take<u8>();
            if (shift < 64) v |= static_cast<u64>(b & 0x7F) << shift;
            if (!(b & 0x80)) break;
        }
        return v;
    }

    i64 signed_number() {
        u64 v = 0;
        for (u32 shift = 0; !bad;) {
            u8 b = take<u8>();
            if (shift < 64) v |= static_cast<u64>(b & 0x7F) << shift;
            shift += 7;
            if (!(b & 0x80)) {
                if ((b & 0x40) && shift < 64) v |= ~0ull << shift;
                break;
            }
        }
        return static_cast<i64>(v);
    }

    u64 pointer(u8 encoding, u64 data_base) {
        if (encoding == 0xFF) return 0;
        u64 here = reinterpret_cast<u64>(at);
        u64 v = 0;
        switch (encoding & 0x0F) {
            case 0x00: case 0x04: case 0x0C: v = take<u64>(); break;
            case 0x01: v = unsigned_number(); break;
            case 0x02: v = take<u16>(); break;
            case 0x03: v = take<u32>(); break;
            case 0x09: v = static_cast<u64>(signed_number()); break;
            case 0x0A: v = static_cast<u64>(static_cast<i64>(take<i16>())); break;
            case 0x0B: v = static_cast<u64>(static_cast<i64>(take<i32>())); break;
            default: bad = true; return 0;
        }
        switch (encoding & 0x70) {
            case 0x00: break;
            case 0x10: v += here; break;
            case 0x30: v += data_base; break;
            default: bad = true; return 0;
        }
        return v;
    }
};

enum class Rule : u8 { Same, Undefined, Offset, ValueOffset, Register, Expression, ValueExpression };

struct Column {
    const u8* code;
    i32 value;
    Rule rule;
};

struct Row {
    Column columns[COLUMNS];
    u32 cfa_register;
    i64 cfa_offset;
    const u8* cfa_code;
    u64 cfa_bytes;
};

struct Description {
    const u8* initial;
    const u8* initial_end;
    const u8* code;
    const u8* code_end;
    u64 begin;
    u64 length;
    u64 code_align;
    i64 data_align;
    u64 return_column;
};

inline bool describe(const u8* entry, Description* out) {
    Reader head(entry, entry + 4);
    u32 length = head.take<u32>();
    if (length == 0 || length >= 0xFFFFFFF0u) return false;
    Reader r(entry + 4, entry + 4 + length);
    const u8* id_at = r.at;
    u32 id = r.take<u32>();
    if (r.bad || id == 0) return false;
    const u8* cie = id_at - id;
    Reader cie_head(cie, cie + 4);
    u32 cie_length = cie_head.take<u32>();
    if (cie_length == 0 || cie_length >= 0xFFFFFFF0u) return false;
    Reader c(cie + 4, cie + 4 + cie_length);
    if (c.take<u32>() != 0) return false;
    u8 version = c.take<u8>();
    if (version != 1 && version != 3) return false;
    const u8* augmentation = c.at;
    while (!c.bad && c.take<u8>() != 0) {}
    out->code_align = c.unsigned_number();
    out->data_align = c.signed_number();
    out->return_column = version == 1 ? c.take<u8>() : c.unsigned_number();
    u8 encoding = 0;
    bool sized = augmentation[0] == 'z';
    if (sized) {
        u64 bytes = c.unsigned_number();
        if (!c.has(bytes)) return false;
        const u8* after = c.at + bytes;
        for (const u8* p = augmentation + 1; *p; ++p) {
            if (*p == 'R') encoding = c.take<u8>();
            else if (*p == 'L') c.take<u8>();
            else if (*p == 'P') {
                u8 how = c.take<u8>();
                c.pointer(how & 0x0F, 0);
            } else if (*p != 'S') return false;
        }
        c.at = after;
    } else if (augmentation[0] != 0) {
        return false;
    }
    if (c.bad) return false;
    out->initial = c.at;
    out->initial_end = c.end;
    out->begin = r.pointer(encoding, 0);
    out->length = r.pointer(encoding & 0x0F, 0);
    if (sized) r.skip(r.unsigned_number());
    out->code = r.at;
    out->code_end = r.end;
    return !r.bad;
}

inline const u8* locate(const u8* header, u64 pc) {
    if (header == nullptr || header[0] != 1 || header[2] != 0x03 || header[3] != 0x3B) return nullptr;
    u64 base = reinterpret_cast<u64>(header);
    Reader r(header + 4, header + 32);
    r.pointer(header[1], base);
    u32 count = r.take<u32>();
    if (r.bad || count == 0) return nullptr;
    u64 table = reinterpret_cast<u64>(r.at);
    auto start = [&](u32 i) { return base + static_cast<u64>(static_cast<i64>(peek<i32>(table + 8ull * i))); };
    if (pc < start(0)) return nullptr;
    u32 low = 0;
    u32 high = count;
    while (high - low > 1) {
        u32 middle = low + (high - low) / 2;
        if (start(middle) <= pc) low = middle;
        else high = middle;
    }
    return reinterpret_cast<const u8*>(base + static_cast<u64>(static_cast<i64>(peek<i32>(table + 8ull * low + 4))));
}

struct Stepper {
    Machine* machine;
    Memory memory;

    bool general(u64 column, u64* out) const {
        if (column > RETURN_COLUMN) return false;
        *out = machine->general[column];
        return true;
    }

    bool evaluate(const u8* code, u64 bytes, const u64* seed, u64* out) const {
        Reader r(code, code + bytes);
        u64 stack[EXPRESSION_STACK];
        u32 depth = 0;
        if (seed) stack[depth++] = *seed;
        while (!r.bad && r.at < r.end) {
            u8 op = r.take<u8>();
            u64 push = 0;
            if (op >= 0x30 && op <= 0x4F) push = op - 0x30u;
            else if (op >= 0x70 && op <= 0x8F) {
                if (!general(op - 0x70u, &push)) return false;
                push += static_cast<u64>(r.signed_number());
            } else {
                switch (op) {
                    case 0x08: push = r.take<u8>(); break;
                    case 0x09: push = static_cast<u64>(static_cast<i64>(r.take<i8>())); break;
                    case 0x0A: push = r.take<u16>(); break;
                    case 0x0B: push = static_cast<u64>(static_cast<i64>(r.take<i16>())); break;
                    case 0x0C: push = r.take<u32>(); break;
                    case 0x0D: push = static_cast<u64>(static_cast<i64>(r.take<i32>())); break;
                    case 0x10: push = r.unsigned_number(); break;
                    case 0x11: push = static_cast<u64>(r.signed_number()); break;
                    case 0x06:
                        if (depth == 0 || !memory.holds(stack[depth - 1], 8)) return false;
                        push = peek<u64>(stack[--depth]);
                        break;
                    case 0x23:
                        if (depth == 0) return false;
                        push = stack[--depth] + r.unsigned_number();
                        break;
                    case 0x1A: case 0x1C: case 0x21: case 0x22: case 0x24: case 0x2A: {
                        if (depth < 2) return false;
                        u64 b = stack[--depth];
                        u64 a = stack[--depth];
                        if (op == 0x1A) push = a & b;
                        else if (op == 0x1C) push = a - b;
                        else if (op == 0x21) push = a | b;
                        else if (op == 0x22) push = a + b;
                        else if (op == 0x24) push = b < 64 ? a << b : 0;
                        else push = static_cast<i64>(a) >= static_cast<i64>(b) ? 1 : 0;
                        break;
                    }
                    default: return false;
                }
            }
            if (depth == EXPRESSION_STACK) return false;
            stack[depth++] = push;
        }
        if (r.bad || depth == 0) return false;
        *out = stack[depth - 1];
        return true;
    }

    static bool run(const Description& d, const u8* code, const u8* end, u64 target, bool bounded, const Row* initial, Row* row) {
        Row saved[STATES];
        u32 depth = 0;
        u64 at = d.begin;
        Reader r(code, end);
        auto aligned = [&](u64 n) { return static_cast<i64>(n * static_cast<u64>(d.data_align)); };
        auto set = [&](u64 column, Rule rule, i64 value, const u8* bytes = nullptr) {
            if (value != static_cast<i32>(value)) r.bad = true;
            else if (column < COLUMNS) row->columns[column] = Column{ bytes, static_cast<i32>(value), rule };
        };
        auto advance = [&](u64 delta) {
            u64 next = at + delta * d.code_align;
            if (bounded && next > target) return false;
            at = next;
            return true;
        };
        while (!r.bad && r.at < r.end) {
            u8 op = r.take<u8>();
            u8 low = op & 0x3F;
            if ((op & 0xC0) == 0x40) {
                if (!advance(low)) return true;
                continue;
            }
            if ((op & 0xC0) == 0x80) {
                set(low, Rule::Offset, aligned(r.unsigned_number()));
                continue;
            }
            if ((op & 0xC0) == 0xC0) {
                if (initial && low < COLUMNS) row->columns[low] = initial->columns[low];
                continue;
            }
            switch (op) {
                case 0x00: break;
                case 0x02: if (!advance(r.take<u8>())) return !r.bad; break;
                case 0x03: if (!advance(r.take<u16>())) return !r.bad; break;
                case 0x04: if (!advance(r.take<u32>())) return !r.bad; break;
                case 0x05: { u64 c = r.unsigned_number(); set(c, Rule::Offset, aligned(r.unsigned_number())); break; }
                case 0x06: { u64 c = r.unsigned_number(); if (initial && c < COLUMNS) row->columns[c] = initial->columns[c]; break; }
                case 0x07: set(r.unsigned_number(), Rule::Undefined, 0); break;
                case 0x08: set(r.unsigned_number(), Rule::Same, 0); break;
                case 0x09: { u64 c = r.unsigned_number(); set(c, Rule::Register, static_cast<i64>(r.unsigned_number())); break; }
                case 0x0A:
                    if (depth == STATES) return false;
                    saved[depth++] = *row;
                    break;
                case 0x0B:
                    if (depth == 0) return false;
                    *row = saved[--depth];
                    break;
                case 0x0C: row->cfa_register = static_cast<u32>(r.unsigned_number()); row->cfa_offset = static_cast<i64>(r.unsigned_number()); row->cfa_code = nullptr; break;
                case 0x0D: row->cfa_register = static_cast<u32>(r.unsigned_number()); row->cfa_code = nullptr; break;
                case 0x0E: row->cfa_offset = static_cast<i64>(r.unsigned_number()); break;
                case 0x0F: row->cfa_bytes = r.unsigned_number(); row->cfa_code = r.at; r.skip(row->cfa_bytes); break;
                case 0x10: case 0x16: {
                    u64 c = r.unsigned_number();
                    u64 n = r.unsigned_number();
                    set(c, op == 0x10 ? Rule::Expression : Rule::ValueExpression, static_cast<i64>(n), r.at);
                    r.skip(n);
                    break;
                }
                case 0x11: { u64 c = r.unsigned_number(); set(c, Rule::Offset, aligned(static_cast<u64>(r.signed_number()))); break; }
                case 0x12: row->cfa_register = static_cast<u32>(r.unsigned_number()); row->cfa_offset = aligned(static_cast<u64>(r.signed_number())); row->cfa_code = nullptr; break;
                case 0x13: row->cfa_offset = aligned(static_cast<u64>(r.signed_number())); break;
                case 0x14: { u64 c = r.unsigned_number(); set(c, Rule::ValueOffset, aligned(r.unsigned_number())); break; }
                case 0x15: { u64 c = r.unsigned_number(); set(c, Rule::ValueOffset, aligned(static_cast<u64>(r.signed_number()))); break; }
                case 0x2E: r.unsigned_number(); break;
                default: return false;
            }
        }
        return !r.bad;
    }

    bool step(const u8* header, bool interrupted) const {
        u64 pc = machine->general[RETURN_COLUMN];
        u64 look = interrupted ? pc : pc - 1;
        const u8* entry = locate(header, look);
        Description d{};
        if (!entry || !describe(entry, &d) || look < d.begin || look - d.begin >= d.length || d.return_column != RETURN_COLUMN) return false;
        Row initial{};
        if (!run(d, d.initial, d.initial_end, 0, false, nullptr, &initial)) return false;
        Row row = initial;
        if (!run(d, d.code, d.code_end, look, true, &initial, &row)) return false;
        u64 cfa = 0;
        if (row.cfa_code) {
            if (!evaluate(row.cfa_code, row.cfa_bytes, nullptr, &cfa)) return false;
        } else {
            if (!general(row.cfa_register, &cfa)) return false;
            cfa += static_cast<u64>(row.cfa_offset);
        }
        Machine next = *machine;
        for (u32 i = 0; i < COLUMNS; ++i) {
            const Column& c = row.columns[i];
            if (c.rule == Rule::Same) continue;
            if (c.rule == Rule::Undefined) {
                if (i == RETURN_COLUMN) return false;
                continue;
            }
            bool vector = i >= FIRST_VECTOR;
            u64 where = cfa + static_cast<u64>(static_cast<i64>(c.value));
            if (c.rule == Rule::Register) {
                u64 v;
                if (vector || !general(static_cast<u64>(c.value), &v)) return false;
                next.general[i] = v;
                continue;
            }
            if (c.rule == Rule::Expression || c.rule == Rule::ValueExpression) {
                if (!evaluate(c.code, static_cast<u32>(c.value), &cfa, &where)) return false;
            }
            if (c.rule == Rule::ValueOffset || c.rule == Rule::ValueExpression) {
                if (vector) return false;
                next.general[i] = where;
                continue;
            }
            if (!memory.holds(where, vector ? 16 : 8)) return false;
            if (vector) {
                next.vector[i - FIRST_VECTOR][0] = peek<u64>(where);
                next.vector[i - FIRST_VECTOR][1] = peek<u64>(where + 8);
            } else {
                next.general[i] = peek<u64>(where);
            }
        }
        if (row.columns[STACK_COLUMN].rule == Rule::Same) next.general[STACK_COLUMN] = cfa;
        *machine = next;
        return true;
    }
};

}
