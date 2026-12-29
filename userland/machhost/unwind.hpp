#pragma once
#include "entry.hpp"

asm(R"(
.text
.macro mach_unwinding name, run
.globl \name
.hidden \name
.p2align 4
\name:
    .cfi_startproc
    subq $72, %rsp
    .cfi_def_cfa_offset 80
    movq %rbx, 0(%rsp)
    movq %rbp, 8(%rsp)
    movq %r12, 16(%rsp)
    movq %r13, 24(%rsp)
    movq %r14, 32(%rsp)
    movq %r15, 40(%rsp)
    leaq 80(%rsp), %rax
    movq %rax, 48(%rsp)
    movq 72(%rsp), %rax
    movq %rax, 56(%rsp)
    movq %rsp, %rdx
    call \run
    addq $72, %rsp
    .cfi_def_cfa_offset 8
    ret
    .cfi_endproc
.endm
mach_unwinding mach_unwind_raise, mach_raise_from
mach_unwinding mach_unwind_resume, mach_resume_from
mach_unwinding mach_unwind_again, mach_again_from
mach_unwinding mach_unwind_trace, mach_trace_from

.globl mach_land
.hidden mach_land
mach_land:
    movq 56(%rdi), %rcx
    movq 128(%rdi), %rax
    movq %rax, -8(%rcx)
    movq 0(%rdi), %rax
    movq 8(%rdi), %rdx
    movq 24(%rdi), %rbx
    movq 48(%rdi), %rbp
    movq 96(%rdi), %r12
    movq 104(%rdi), %r13
    movq 112(%rdi), %r14
    movq 120(%rdi), %r15
    leaq -8(%rcx), %rsp
    cld
    ret

.globl mach_try
.hidden mach_try
.globl mach_try_caught
.hidden mach_try_caught
.p2align 4
mach_try:
    .cfi_startproc
    subq $8, %rsp
    .cfi_def_cfa_offset 16
    movq %rdi, %rax
    movq %rsi, %rdi
    call *%rax
mach_try_after:
    xorl %eax, %eax
mach_try_caught:
    addq $8, %rsp
    .cfi_def_cfa_offset 8
    ret
    .cfi_endproc
.globl mach_try_after
.hidden mach_try_after
)");

namespace mach::unwind {

enum Reason : i32 { NONE = 0, FOREIGN = 1, FATAL_2 = 2, FATAL_1 = 3, STOPPED = 4, END = 5, HANDLER = 6, INSTALL = 7, CONTINUE = 8 };
constexpr i32 SEARCH = 1, CLEANUP = 2, HANDLER_FRAME = 4;

struct Flight {
    u64 kind;
    void (*drop)(i32, Flight*);
    u64 stop;
    u64 at;
};
struct Regs {
    u64 rbx, rbp, r12, r13, r14, r15, rsp, rip;
};
struct Context;
using Personality = i32 (*)(i32, i32, u64, Flight*, Context*);

/// Where a function begins and ends, and how to leave it.
struct Place {
    u64 start, end;
    u64 data;
    Personality personality;
    u32 compact;
    const u8* fde;
    bool known;
    bool signal;
};
enum : u32 { RAX = 0, RDX = 1, RCX = 2, RBX = 3, RSI = 4, RDI = 5, RBP = 6, RSP = 7, R12 = 12, R13 = 13, R14 = 14, R15 = 15, RIP = 16 };
struct Context {
    u64 reg[17];
    u64 cfa;
    Place place;
    bool exact;
};
static_assert(__builtin_offsetof(Context, reg) == 0);

}

extern "C" {
i32 mach_unwind_raise(mach::unwind::Flight* f);
[[noreturn]] void mach_unwind_resume(mach::unwind::Flight* f);
i32 mach_unwind_again(mach::unwind::Flight* f);
i32 mach_unwind_trace(void* run, void* with);
[[noreturn]] void mach_land(const mach::unwind::Context* c);
void* mach_try(void (*run)(void*), void* with);
extern char mach_try_caught[], mach_try_after[];
extern const char __ehdr_start[] __attribute__((visibility("hidden")));
}

namespace mach::unwind {

struct Reader {
    const u8* at;

    template <class T>
    T take() {
        T v;
        memcpy(&v, at, sizeof(T));
        at += sizeof(T);
        return v;
    }
    u64 whole() {
        u64 v = 0;
        for (u32 shift = 0;; shift += 7) {
            const u8 b = *at++;
            if (shift < 64) v |= static_cast<u64>(b & 0x7F) << shift;
            if (!(b & 0x80)) return v;
        }
    }
    i64 with_sign() {
        u64 v = 0;
        for (u32 shift = 0;;) {
            const u8 b = *at++;
            if (shift < 64) v |= static_cast<u64>(b & 0x7F) << shift;
            shift += 7;
            if (b & 0x80) continue;
            if (shift < 64 && (b & 0x40)) v |= ~0ull << shift;
            return static_cast<i64>(v);
        }
    }
    u64 pointer(u8 how, u64 base = 0) {
        if (how == 0xFF) return 0;
        const u64 here = lx::at(at);
        u64 v = 0;
        switch (how & 0x0F) {
            case 0x00: case 0x04: case 0x0C: v = take<u64>(); break;
            case 0x01: v = whole(); break;
            case 0x02: v = take<u16>(); break;
            case 0x03: v = take<u32>(); break;
            case 0x09: v = static_cast<u64>(with_sign()); break;
            case 0x0A: v = static_cast<u64>(static_cast<i64>(take<i16>())); break;
            case 0x0B: v = static_cast<u64>(static_cast<i64>(take<i32>())); break;
            default: return 0;
        }
        if (!v) return 0;
        if ((how & 0x70) == 0x10) v += here;
        else if ((how & 0x70) == 0x30) v += base;
        if (how & 0x80) v = *reinterpret_cast<const u64*>(v);
        return v;
    }
};

struct Cie {
    u64 code;
    i64 data;
    u64 back;
    u8 how;
    u8 how_data;
    u64 personality;
    bool sized;
    bool signal;
    const u8* begin;
    const u8* end;
};
struct Fde {
    Cie cie;
    u64 start, bytes;
    u64 data;
    const u8* begin;
    const u8* end;
};

inline bool read_cie(const u8* at, Cie* c) {
    Reader r{ at };
    u64 bytes = r.take<u32>();
    if (bytes == 0xFFFFFFFF) bytes = r.take<u64>();
    c->end = r.at + bytes;
    if (r.take<u32>() != 0) return false;
    const u8 version = r.take<u8>();
    if (version != 1 && version != 3) return false;
    const char* marks = reinterpret_cast<const char*>(r.at);
    r.at += strlen(marks) + 1;
    c->code = r.whole();
    c->data = r.with_sign();
    c->back = version == 1 ? r.take<u8>() : r.whole();
    c->how = 0;
    c->how_data = 0xFF;
    c->personality = 0;
    c->sized = c->signal = false;
    if (*marks == 'z') {
        const u64 n = r.whole();
        const u8* after = r.at + n;
        c->sized = true;
        for (++marks; *marks; ++marks) {
            if (*marks == 'R') c->how = r.take<u8>();
            else if (*marks == 'L') c->how_data = r.take<u8>();
            else if (*marks == 'S') c->signal = true;
            else if (*marks == 'P') {
                const u8 how = r.take<u8>();
                c->personality = r.pointer(how);
            } else break;
        }
        r.at = after;
    }
    c->begin = r.at;
    return true;
}
inline bool read_fde(const u8* at, Fde* f) {
    Reader r{ at };
    u64 bytes = r.take<u32>();
    if (bytes == 0) return false;
    if (bytes == 0xFFFFFFFF) bytes = r.take<u64>();
    f->end = r.at + bytes;
    const u8* here = r.at;
    const u32 back = r.take<u32>();
    if (!back || !read_cie(here - back, &f->cie)) return false;
    f->start = r.pointer(f->cie.how);
    f->bytes = r.pointer(f->cie.how & 0x0F);
    f->data = 0;
    if (f->cie.sized) {
        const u64 n = r.whole();
        const u8* after = r.at + n;
        if (f->cie.how_data != 0xFF && n) f->data = r.pointer(f->cie.how_data);
        r.at = after;
    }
    f->begin = r.at;
    return true;
}

struct Rule {
    enum : u8 { Same, Offset, ValueOffset, Register, Expression, ValueExpression, Gone } kind;
    i64 value;
};
struct Row {
    Rule reg[17];
    u32 base;
    i64 away;
    const u8* formula;
};

inline u64 work_out(const u8* from, const Context& c, u64 first) {
    Reader r{ from };
    const u64 bytes = r.whole();
    const u8* end = r.at + bytes;
    u64 stack[16] = { first };
    u32 n = 1;
    const auto push = [&](u64 v) {
        if (n < 16) stack[n++] = v;
    };
    const auto pop = [&] { return n ? stack[--n] : 0; };
    while (r.at < end) {
        const u8 op = r.take<u8>();
        if (op >= 0x30 && op <= 0x4F) push(op - 0x30u);
        else if (op >= 0x70 && op <= 0x80) push(c.reg[op - 0x70] + static_cast<u64>(r.with_sign()));
        else if (op == 0x06) push(*reinterpret_cast<const u64*>(pop()));
        else if (op == 0x08) push(r.take<u8>());
        else if (op == 0x09) push(static_cast<u64>(static_cast<i64>(r.take<signed char>())));
        else if (op == 0x0A) push(r.take<u16>());
        else if (op == 0x0B) push(static_cast<u64>(static_cast<i64>(r.take<i16>())));
        else if (op == 0x0C) push(r.take<u32>());
        else if (op == 0x0D) push(static_cast<u64>(static_cast<i64>(r.take<i32>())));
        else if (op == 0x10) push(r.whole());
        else if (op == 0x11) push(static_cast<u64>(r.with_sign()));
        else if (op == 0x12) {
            const u64 v = pop();
            push(v);
            push(v);
        } else if (op == 0x13) (void)pop();
        else if (op == 0x23) push(pop() + r.whole());
        else {
            const u64 b = pop(), a = pop();
            if (op == 0x1A) push(a & b);
            else if (op == 0x1C) push(a - b);
            else if (op == 0x1E) push(a * b);
            else if (op == 0x21) push(a | b);
            else if (op == 0x22) push(a + b);
            else if (op == 0x24) push(b < 64 ? a << b : 0);
            else if (op == 0x25) push(b < 64 ? a >> b : 0);
            else if (op == 0x2A) push(static_cast<i64>(a) >= static_cast<i64>(b));
            else return 0;
        }
    }
    return pop();
}

inline bool run_rules(const u8* from, const u8* end, const Cie& c, u64 at, u64 until, Row* row, const Row& first) {
    Reader r{ from };
    Row kept[4];
    u32 n = 0;
    const auto set = [&](u64 reg, u8 kind, i64 value) {
        if (reg < 17) row->reg[reg] = { static_cast<decltype(Rule::Same)>(kind), value };
    };
    const auto formula = [&] {
        const i64 v = static_cast<i64>(lx::at(r.at));
        const u64 bytes = r.whole();
        r.at += bytes;
        return v;
    };
    while (r.at < end) {
        const u8 op = r.take<u8>();
        const u8 low = op & 0x3F;
        switch (op >> 6) {
            case 1:
                at += low * c.code;
                if (at > until) return true;
                continue;
            case 2: set(low, Rule::Offset, static_cast<i64>(r.whole()) * c.data); continue;
            case 3:
                if (low < 17) row->reg[low] = first.reg[low];
                continue;
            default: break;
        }
        switch (op) {
            case 0x00: break;
            case 0x01:
                at = r.pointer(c.how);
                if (at > until) return true;
                break;
            case 0x02: case 0x03: case 0x04:
                at += (op == 2 ? r.take<u8>() : op == 3 ? r.take<u16>() : r.take<u32>()) * c.code;
                if (at > until) return true;
                break;
            case 0x05: {
                const u64 reg = r.whole();
                set(reg, Rule::Offset, static_cast<i64>(r.whole()) * c.data);
                break;
            }
            case 0x06: {
                const u64 reg = r.whole();
                if (reg < 17) row->reg[reg] = first.reg[reg];
                break;
            }
            case 0x07: set(r.whole(), Rule::Gone, 0); break;
            case 0x08: set(r.whole(), Rule::Same, 0); break;
            case 0x09: {
                const u64 reg = r.whole();
                set(reg, Rule::Register, static_cast<i64>(r.whole()));
                break;
            }
            case 0x0A:
                if (n == 4) return false;
                kept[n++] = *row;
                break;
            case 0x0B:
                if (!n) return false;
                *row = kept[--n];
                break;
            case 0x0C:
                row->base = static_cast<u32>(r.whole());
                row->away = static_cast<i64>(r.whole());
                row->formula = nullptr;
                break;
            case 0x0D: row->base = static_cast<u32>(r.whole()); break;
            case 0x0E: row->away = static_cast<i64>(r.whole()); break;
            case 0x0F:
                row->formula = r.at;
                (void)formula();
                break;
            case 0x10: case 0x16: {
                const u64 reg = r.whole();
                set(reg, op == 0x10 ? Rule::Expression : Rule::ValueExpression, formula());
                break;
            }
            case 0x11: {
                const u64 reg = r.whole();
                set(reg, Rule::Offset, r.with_sign() * c.data);
                break;
            }
            case 0x12:
                row->base = static_cast<u32>(r.whole());
                row->away = r.with_sign() * c.data;
                row->formula = nullptr;
                break;
            case 0x13: row->away = r.with_sign() * c.data; break;
            case 0x14: {
                const u64 reg = r.whole();
                set(reg, Rule::ValueOffset, static_cast<i64>(r.whole()) * c.data);
                break;
            }
            case 0x2E: (void)r.whole(); break;
            default: return false;
        }
    }
    return true;
}

inline bool leave_by_fde(Context& c) {
    Fde f;
    if (!read_fde(c.place.fde, &f)) return false;
    Row first{}, row{};
    if (!run_rules(f.cie.begin, f.cie.end, f.cie, 0, ~0ull, &first, first)) return false;
    row = first;
    if (!run_rules(f.begin, f.end, f.cie, f.start, c.exact ? c.reg[RIP] : c.reg[RIP] - 1, &row, first)) return false;
    if (!row.formula && row.base > 15) return false;
    const u64 cfa = row.formula ? work_out(row.formula, c, 0) : c.reg[row.base] + static_cast<u64>(row.away);
    if (!cfa) return false;
    Context next = c;
    for (u32 i = 0; i < 17; ++i) {
        const Rule& rule = row.reg[i];
        switch (rule.kind) {
            case Rule::Offset: next.reg[i] = *reinterpret_cast<const u64*>(cfa + static_cast<u64>(rule.value)); break;
            case Rule::ValueOffset: next.reg[i] = cfa + static_cast<u64>(rule.value); break;
            case Rule::Register: next.reg[i] = rule.value < 17 ? c.reg[rule.value] : 0; break;
            case Rule::Expression: next.reg[i] = *reinterpret_cast<const u64*>(work_out(reinterpret_cast<const u8*>(rule.value), c, cfa)); break;
            case Rule::ValueExpression: next.reg[i] = work_out(reinterpret_cast<const u8*>(rule.value), c, cfa); break;
            case Rule::Gone: next.reg[i] = 0; break;
            default: break;
        }
    }
    if (row.reg[RIP].kind == Rule::Same) return false;
    if (row.reg[RSP].kind == Rule::Same) next.reg[RSP] = cfa;
    next.exact = f.cie.signal;
    c = next;
    return true;
}

/// The short form macOS uses for most functions: one number that says where the registers were put.
inline bool leave_by_number(Context& c) {
    const u32 e = c.place.compact;
    constexpr u32 SAVED[7] = { 0, RBX, R12, R13, R14, R15, RBP };
    const auto word = [](u64 at) { return *reinterpret_cast<const u64*>(at); };
    const u32 mode = e >> 24 & 15;
    if (mode == 1) {
        const u64 base = c.reg[RBP];
        u64 at = base - 8 * (e >> 16 & 0xFF);
        for (u32 i = 0; i < 5; ++i, at += 8)
            if (const u32 which = e >> (3 * i) & 7) {
                if (which > 6) return false;
                c.reg[SAVED[which]] = word(at);
            }
        c.reg[RBP] = word(base);
        c.reg[RIP] = word(base + 8);
        c.reg[RSP] = base + 16;
        c.exact = false;
        return true;
    }
    if (mode != 2 && mode != 3) return false;
    u64 bytes = (e >> 16 & 0xFF) * 8;
    if (mode == 3) {
        u32 taken;
        memcpy(&taken, reinterpret_cast<const void*>(c.place.start + (e >> 16 & 0xFF)), 4);
        bytes = taken + (e >> 13 & 7) * 8;
    }
    const u32 count = e >> 10 & 7;
    if (count > 6) return false;
    u32 order[6] = {}, rest = e & 0x3FF;
    for (u32 i = 0; i < count; ++i) {
        u32 ways = 1;
        for (u32 k = i + 1; k < count; ++k) ways *= 6 - k;
        order[i] = rest / ways;
        rest %= ways;
    }
    bool used[7] = {};
    u64 at = c.reg[RSP] + bytes - 8 - 8 * count;
    for (u32 i = 0; i < count; ++i, at += 8) {
        u32 left = order[i], which = 0;
        for (u32 k = 1; k < 7; ++k) {
            if (used[k]) continue;
            if (left-- == 0) {
                which = k;
                break;
            }
        }
        if (!which) return false;
        used[which] = true;
        c.reg[SAVED[which]] = word(at);
    }
    c.reg[RIP] = word(at);
    c.reg[RSP] = at + 8;
    c.exact = false;
    return true;
}

inline bool find_own(u64 pc, Place* p) {
    const u64 base = lx::at(__ehdr_start);
    const u64* head = reinterpret_cast<const u64*>(base);
    u16 count;
    memcpy(&count, __ehdr_start + 56, 2);
    const u8* table = nullptr;
    u64 end = 0;
    for (u32 i = 0; i < count; ++i) {
        const u32* h = reinterpret_cast<const u32*>(base + head[4] + i * 56ull);
        const u64* w = reinterpret_cast<const u64*>(h);
        if (h[0] == 1) end = most(end, base + w[2] + w[5]);
        if (h[0] == 0x6474E550) table = reinterpret_cast<const u8*>(base + w[2]);
    }
    if (pc < base || pc >= end || !table || table[0] != 1 || table[2] != 3 || table[3] != 0x3B) return false;
    Reader r{ table + 4 };
    (void)r.pointer(table[1]);
    const u32 n = r.take<u32>();
    struct Row {
        i32 start, fde;
    };
    const Row* row = reinterpret_cast<const Row*>(r.at);
    const i64 want = static_cast<i64>(pc - lx::at(table));
    u32 low = 0, high = n;
    while (low < high) {
        const u32 mid = (low + high) / 2;
        if (row[mid].start <= want) low = mid + 1;
        else high = mid;
    }
    if (!low) return false;
    Fde f;
    const u8* at = table + row[low - 1].fde;
    if (!read_fde(at, &f) || pc < f.start || pc >= f.start + f.bytes) return false;
    *p = { f.start, f.start + f.bytes, f.data, reinterpret_cast<Personality>(f.cie.personality), 0x04000000, at, true, f.cie.signal };
    return true;
}

inline bool find_in(const u8* image, const u8* info, u64 info_bytes, const u8* frames, u64 frame_bytes, u64 pc, Place* p) {
    const u32* h = reinterpret_cast<const u32*>(info);
    const auto have = [&](u64 at, u64 bytes) { return at <= info_bytes && bytes <= info_bytes - at; };
    if (info_bytes < 28 || h[0] != 1 || !have(h[5], h[6] * 12ull) || h[6] < 2 || !have(h[1], h[2] * 4ull) || !have(h[3], h[4] * 4ull)) return false;
    const u32 want = static_cast<u32>(pc - lx::at(image));
    const u32* first = reinterpret_cast<const u32*>(info + h[5]);
    u32 low = 0, high = h[6] - 1;
    if (want < first[0] || want >= first[high * 3]) return false;
    while (high - low > 1) {
        const u32 mid = (low + high) / 2;
        (first[mid * 3] <= want ? low : high) = mid;
    }
    const u32* entry = first + low * 3;
    if (!entry[1] || !have(entry[1], 12)) return false;
    const u8* page = info + entry[1];
    u32 kind;
    u16 at, count;
    memcpy(&kind, page, 4);
    memcpy(&at, page + 4, 2);
    memcpy(&count, page + 6, 2);
    const u32 each = kind == 2 ? 8 : 4;
    if (!count || (kind != 2 && kind != 3) || !have(entry[1] + static_cast<u64>(at), static_cast<u64>(count) * each)) return false;
    const u32* list = reinterpret_cast<const u32*>(page + at);
    const auto start_of = [&](u32 i) { return kind == 2 ? list[i * 2] : entry[0] + (list[i] & 0xFFFFFF); };
    u32 a = 0, b = count;
    if (want < start_of(0)) return false;
    while (b - a > 1) {
        const u32 mid = (a + b) / 2;
        (start_of(mid) <= want ? a : b) = mid;
    }
    u32 number;
    if (kind == 2) number = list[a * 2 + 1];
    else {
        const u32 which = list[a] >> 24;
        u16 own, owns;
        memcpy(&own, page + 8, 2);
        memcpy(&owns, page + 10, 2);
        if (which < h[2]) memcpy(&number, info + h[1] + which * 4ull, 4);
        else if (which - h[2] < owns && have(entry[1] + static_cast<u64>(own) + (which - h[2]) * 4ull, 4)) memcpy(&number, page + own + (which - h[2]) * 4ull, 4);
        else return false;
    }
    *p = {};
    p->known = true;
    p->start = lx::at(image) + start_of(a);
    p->end = a + 1u < count ? lx::at(image) + start_of(a + 1) : lx::at(image) + entry[3];
    p->compact = number;
    if ((number >> 24 & 15) == 4) {
        const u32 away = number & 0xFFFFFF;
        Fde f;
        if (away + 8ull > frame_bytes || !read_fde(frames + away, &f)) return false;
        p->fde = frames + away;
        p->data = f.data;
        p->personality = reinterpret_cast<Personality>(f.cie.personality);
        return true;
    }
    if (number & 0x40000000) {
        u64 from = entry[2], to = entry[5];
        if (from > to || !have(from, to - from)) return false;
        const u32* data = reinterpret_cast<const u32*>(info);
        const u32 own = start_of(a);
        for (from /= 4, to /= 4; from + 1 < to; from += 2)
            if (data[from] == own) p->data = lx::at(image) + data[from + 1];
    }
    if (const u32 which = number >> 28 & 3) {
        if (which > h[4]) return false;
        u32 slot;
        memcpy(&slot, info + h[3] + (which - 1) * 4ull, 4);
        p->personality = *reinterpret_cast<const Personality*>(image + slot);
    }
    return true;
}

inline bool find_place(u64 pc, Place* p) {
    *p = {};
    if (find_own(pc, p)) return true;
    for (u32 i = 0; i < dyld::g_modules; ++i) {
        const dyld::Module& m = *dyld::g_module[i];
        const u64 base = m.image.low + m.slide;
        if (pc < base || pc - base >= m.image.span()) continue;
        const macho::Special *info = nullptr, *frames = nullptr;
        for (u32 k = 0; k < m.image.specials; ++k) {
            if (m.image.special[k].kind == macho::Section::Unwind) info = &m.image.special[k];
            if (m.image.special[k].kind == macho::Section::Frames) frames = &m.image.special[k];
        }
        if (!info) return false;
        return find_in(reinterpret_cast<const u8*>(base), reinterpret_cast<const u8*>(info->address + m.slide), info->bytes, frames ? reinterpret_cast<const u8*>(frames->address + m.slide) : nullptr,
                       frames ? frames->bytes : 0, pc, p);
    }
    return false;
}

inline bool arrive(Context& c) { return c.reg[RIP] > 4096 && find_place(c.exact ? c.reg[RIP] : c.reg[RIP] - 1, &c.place); }
inline bool leave(Context& c) {
    const u64 was = c.reg[RSP];
    if (!(c.place.fde ? leave_by_fde(c) : leave_by_number(c))) return false;
    return c.reg[RSP] > was;
}
inline Context begin(const Regs& r) {
    Context c{};
    c.reg[RBX] = r.rbx;
    c.reg[RBP] = r.rbp;
    c.reg[R12] = r.r12;
    c.reg[R13] = r.r13;
    c.reg[R14] = r.r14;
    c.reg[R15] = r.r15;
    c.reg[RSP] = r.rsp;
    c.reg[RIP] = r.rip;
    return c;
}

inline bool ours(const Context& c) { return c.reg[RIP] == reinterpret_cast<u64>(mach_try_after); }

/// The frame's own mark: the stack as its caller had it, which no other frame shares.
inline u64 mark_of(const Context& c) {
    Context above = c;
    return leave(above) ? above.reg[RSP] : 0;
}

inline i32 walk_down(Flight* f, Context c) {
    for (;;) {
        if (!arrive(c)) return FATAL_2;
        const u64 mark = mark_of(c);
        const bool last = mark == f->at;
        if (ours(c) && last) {
            c.reg[RAX] = lx::at(f);
            c.reg[RIP] = reinterpret_cast<u64>(mach_try_caught);
            mach_land(&c);
        }
        if (c.place.personality) {
            c.cfa = mark;
            const i32 r = c.place.personality(1, CLEANUP | (last ? HANDLER_FRAME : 0), f->kind, f, &c);
            if (r == INSTALL) mach_land(&c);
            if (r != CONTINUE || last) return FATAL_2;
        }
        if (!leave(c)) return FATAL_2;
    }
}
inline i32 raise_from(Flight* f, const Regs& r) {
    Context c = begin(r);
    for (;;) {
        if (!arrive(c)) return END;
        const u64 mark = mark_of(c);
        bool found = ours(c);
        if (!found && c.place.personality) {
            c.cfa = mark;
            const i32 answer = c.place.personality(1, SEARCH, f->kind, f, &c);
            found = answer == HANDLER;
            if (!found && answer != CONTINUE) return FATAL_1;
        }
        if (found) {
            f->stop = 0;
            f->at = mark;
            return walk_down(f, begin(r));
        }
        if (!leave(c)) return END;
    }
}

inline u64 get_register(const Context* c, i32 i) { return i >= 0 && i < 17 ? c->reg[i] : 0; }
inline void set_register(Context* c, i32 i, u64 v) {
    if (i >= 0 && i < 17) c->reg[i] = v;
}
inline u64 get_ip(const Context* c) { return c->reg[RIP]; }
inline u64 get_ip_info(const Context* c, i32* before) {
    *before = c->exact;
    return c->reg[RIP];
}
inline void set_ip(Context* c, u64 v) { c->reg[RIP] = v; }
inline u64 get_data(const Context* c) { return c->place.data; }
inline u64 get_start(const Context* c) { return c->place.start; }
inline u64 get_cfa(const Context* c) { return c->reg[RSP]; }
inline u64 get_base(const Context*) { return 0; }
inline void delete_flight(Flight* f) {
    if (f->drop) f->drop(FOREIGN, f);
}
inline void* enclosing(u64 pc) {
    Place p;
    return find_place(pc, &p) ? reinterpret_cast<void*>(p.start) : nullptr;
}

/// What a function that catches says about itself: which stretch of code leads where, and for what kinds of exception.
struct Landing {
    u64 pad = 0;
    i64 select = 0;
    bool handler = false;
};
template <class Fits>
Landing look_up(const Context* c, Fits fits) {
    Landing none;
    const u8* data = reinterpret_cast<const u8*>(c->place.data);
    if (!data) return none;
    Reader r{ data };
    const u8 start_how = r.take<u8>();
    const u64 start = start_how == 0xFF ? c->place.start : r.pointer(start_how);
    const u8 type_how = r.take<u8>();
    const u8* types = nullptr;
    if (type_how != 0xFF) {
        const u64 away = r.whole();
        types = r.at + away;
    }
    const u8 call_how = r.take<u8>();
    const u64 call_bytes = r.whole();
    const u8* actions = r.at + call_bytes;
    const u64 pc = c->reg[RIP] - (c->exact ? 0 : 1) - c->place.start;
    while (r.at < actions) {
        const u64 from = r.pointer(call_how), bytes = r.pointer(call_how), pad = r.pointer(call_how);
        const u64 action = r.whole();
        if (pc < from) break;
        if (pc >= from + bytes) continue;
        if (!pad) return none;
        Landing l{ start + pad, 0, false };
        if (!action) return l;
        Reader a{ actions + action - 1 };
        for (;;) {
            const i64 select = a.with_sign();
            const u8* here = a.at;
            const i64 next = a.with_sign();
            if (select > 0 && types) {
                const u32 each = (type_how & 15) == 3 || (type_how & 15) == 11 ? 4 : (type_how & 15) == 2 || (type_how & 15) == 10 ? 2 : 8;
                Reader t{ types - select * each };
                if (fits(t.pointer(type_how))) return { l.pad, select, true };
            }
            if (!next) return l;
            a.at = here + next;
        }
    }
    return none;
}
template <class Fits>
i32 judge(i32 actions, Flight* f, Context* c, Fits fits) {
    const Landing l = look_up(c, fits);
    if (!l.pad) return CONTINUE;
    if (actions & SEARCH) return l.handler ? HANDLER : CONTINUE;
    c->reg[RAX] = lx::at(f);
    c->reg[RDX] = static_cast<u64>(actions & HANDLER_FRAME ? l.select : 0);
    c->reg[RIP] = l.pad;
    return INSTALL;
}
inline i32 personality_c(i32 version, i32 actions, u64, Flight* f, Context* c) {
    if (version != 1) return FATAL_1;
    return judge(actions, f, c, [](u64) { return false; });
}

}

extern "C" {
[[gnu::used, gnu::visibility("hidden")]] i32 mach_raise_from(mach::unwind::Flight* f, void*, const mach::unwind::Regs* r) { return mach::unwind::raise_from(f, *r); }
[[gnu::used, gnu::visibility("hidden")]] void mach_resume_from(mach::unwind::Flight* f, void*, const mach::unwind::Regs* r) {
    (void)mach::unwind::walk_down(f, mach::unwind::begin(*r));
    mach::say("[machhost] an exception could not be passed on\n");
    mach::abort();
}
[[gnu::used, gnu::visibility("hidden")]] i32 mach_again_from(mach::unwind::Flight* f, void*, const mach::unwind::Regs* r) { return mach::unwind::raise_from(f, *r); }
[[gnu::used, gnu::visibility("hidden")]] i32 mach_trace_from(i32 (*run)(mach::unwind::Context*, void*), void* with, const mach::unwind::Regs* r) {
    using namespace mach::unwind;
    Context c = begin(*r);
    while (arrive(c)) {
        if (const i32 answer = run(&c, with)) return answer == NONE ? END : FATAL_1;
        if (!leave(c)) break;
    }
    return END;
}
}
