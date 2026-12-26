#pragma once
#include <initializer_list>
#include <sys/mman.h>

namespace {

namespace excepts {

using namespace pehost;
using seh::Context;
using seh::Image;

constexpr u64 PAGE = 4096;

struct Guarded {
    u8* at;
    u64 bytes;

    explicit Guarded(u64 pages) : bytes(pages * PAGE) {
        u8* all = static_cast<u8*>(mmap(nullptr, bytes + 2 * PAGE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
        at = all + PAGE;
        mprotect(at, bytes, PROT_READ | PROT_WRITE);
    }
    ~Guarded() { munmap(at - PAGE, bytes + 2 * PAGE); }

    u64 base() const { return reinterpret_cast<u64>(at); }
    void u16_at(u64 o, u32 v) { __builtin_memcpy(at + o, &v, 2); }
    void u32_at(u64 o, u32 v) { __builtin_memcpy(at + o, &v, 4); }
    void u64_at(u64 o, u64 v) { __builtin_memcpy(at + o, &v, 8); }
    void bytes_at(u64 o, std::initializer_list<int> v) { for (int b : v) at[o++] = static_cast<u8>(b); }
};

void uleb(u8*& p, u64 v) {
    do {
        u8 b = v & 0x7F;
        v >>= 7;
        *p++ = static_cast<u8>(b | (v ? 0x80 : 0));
    } while (v);
}

void compressed(u8*& p, u32 v) {
    if (v < 1u << 7) *p++ = static_cast<u8>(v << 1);
    else if (v < 1u << 14) {
        *p++ = static_cast<u8>((v << 2) | 1);
        *p++ = static_cast<u8>(v >> 6);
    } else if (v < 1u << 21) {
        *p++ = static_cast<u8>((v << 3) | 3);
        *p++ = static_cast<u8>(v >> 5);
        *p++ = static_cast<u8>(v >> 13);
    } else if (v < 1u << 28) {
        *p++ = static_cast<u8>((v << 4) | 7);
        *p++ = static_cast<u8>(v >> 4);
        *p++ = static_cast<u8>(v >> 12);
        *p++ = static_cast<u8>(v >> 20);
    } else {
        *p++ = 15;
        __builtin_memcpy(p, &v, 4);
        p += 4;
    }
}

void word(u8*& p, u32 v) {
    __builtin_memcpy(p, &v, 4);
    p += 4;
}

void dwarf_tests() {
    const u8 numbers[] = { 0xE5, 0x8E, 0x26, 0x7F, 0x80, 0x7F, 0x00, 0xFF };
    dwarf::Reader r(numbers, numbers + sizeof(numbers));
    bool good = r.unsigned_number() == 624485 && r.signed_number() == -1 && r.signed_number() == -128 && r.unsigned_number() == 0 && !r.bad;
    r.unsigned_number();
    expect(good && r.bad && r.take<u64>() == 0, "DWARF numbers of both signs are read, and one cut short is refused");

    Guarded stack(1);
    for (u32 i = 0; i < 512; ++i) stack.u64_at(i * 8, 0x1000 + i);
    dwarf::Machine m{};
    m.general[7] = stack.base() + 64;
    m.general[6] = 5;
    dwarf::Stepper s{ &m, dwarf::Memory{ stack.base(), stack.base() + PAGE } };
    auto value = [&](std::initializer_list<u8> code, u64* out) {
        u8 copy[32];
        u32 n = 0;
        for (u8 b : code) copy[n++] = b;
        return s.evaluate(copy, n, nullptr, out);
    };
    u64 v = 0;
    good = value({ 0x77, 0x08, 0x06 }, &v) && v == 0x1000 + 9;
    good = value({ 0x3F, 0x1A }, &v) == false && good;
    good = value({ 0x3F, 0x35, 0x1A }, &v) && v == 5 && good;
    good = value({ 0x3B, 0x3F, 0x2A }, &v) && v == 0 && value({ 0x3F, 0x3F, 0x2A }, &v) && v == 1 && good;
    good = value({ 0x31, 0x33, 0x24 }, &v) && v == 8 && value({ 0x31, 0x23, 0x7F }, &v) && v == 128 && good;
    good = value({ 0x0B, 0xFE, 0xFF }, &v) && v == static_cast<u64>(-2) && good;
    good = !value({ 0x30, 0x06 }, &v) && !value({}, &v) && !value({ 0x0A, 0x01 }, &v) && !value({ 0xFF }, &v) && good;
    expect(good, "DWARF expressions compute, and one reading outside the stack, cut short or unknown is refused");

    u8 program[64];
    u8* p = program;
    *p++ = 0x0C, uleb(p, 7), uleb(p, 8);
    *p++ = 0x90, uleb(p, 1);
    const u8* initial_end = p;
    *p++ = 0x41, *p++ = 0x0E, uleb(p, 16), *p++ = 0x86, uleb(p, 2);
    *p++ = 0x43, *p++ = 0x0D, uleb(p, 6);
    *p++ = 0x0A;
    *p++ = 0x48, *p++ = 0x0C, uleb(p, 7), uleb(p, 8), *p++ = 0xC6;
    *p++ = 0x41, *p++ = 0x0B;
    dwarf::Description d{};
    d.begin = 0x1000, d.length = 0x40, d.code_align = 1, d.data_align = -8, d.return_column = 16;
    dwarf::Row initial{};
    good = dwarf::Stepper::run(d, program, initial_end, 0, false, nullptr, &initial) && initial.cfa_register == 7 && initial.cfa_offset == 8 && initial.columns[16].rule == dwarf::Rule::Offset && initial.columns[16].value == -8;
    struct Want { u64 pc; u32 reg; i64 offset; bool rbp; };
    for (Want w : { Want{ 0x1000, 7, 8, false }, Want{ 0x1001, 7, 16, true }, Want{ 0x1004, 6, 16, true }, Want{ 0x100B, 6, 16, true }, Want{ 0x100C, 7, 8, false }, Want{ 0x100D, 6, 16, true } }) {
        dwarf::Row row = initial;
        good = dwarf::Stepper::run(d, initial_end, p, w.pc, true, &initial, &row) && row.cfa_register == w.reg && row.cfa_offset == w.offset && (row.columns[6].rule == dwarf::Rule::Offset) == w.rbp && good;
    }
    expect(good, "DWARF frame rows change at each address, and remembered rows come back");
    const u8 restore_nothing[] = { 0x0B }, remember_too_much[] = { 0x0A, 0x0A, 0x0A, 0x0A, 0x0A }, unknown[] = { 0x3E };
    dwarf::Row row = initial;
    expect(!dwarf::Stepper::run(d, restore_nothing, restore_nothing + 1, 0x1000, true, &initial, &row) && !dwarf::Stepper::run(d, remember_too_much, remember_too_much + 5, 0x1000, true, &initial, &row) &&
               !dwarf::Stepper::run(d, unknown, unknown + 1, 0x1000, true, &initial, &row),
           "restoring a row never remembered, remembering too many, and an unknown instruction are refused");

    Guarded tail(1);
    for (u32 round = 0; round < (g_quick ? 20000u : 200000u); ++round) {
        u32 n = 1 + static_cast<u32>(below(40));
        u8* code = tail.at + PAGE - n;
        for (u32 i = 0; i < n; ++i) code[i] = i < static_cast<u32>(p - program) && below(4) ? program[i] : static_cast<u8>(rnd());
        dwarf::Row some = initial;
        dwarf::Stepper::run(d, code, code + n, 0x1000 + below(0x40), below(2), &initial, &some);
        u64 out;
        s.evaluate(code, n, nullptr, &out);
    }
    expect(true, "random DWARF programs and expressions never read outside their bytes or the stack");
}

constexpr u64 CODE = 0x1000, TABLE = 0x3000, INFO = 0x3100;

struct Case {
    const char* what;
    u32 offset;
    u64 frame;
    u64 rip_slot;
    u64 rsp_after;
};

void table_function(Guarded& g, u32 index, u32 begin, u32 end, u32 unwind) {
    g.u32_at(TABLE + 12 * index, begin);
    g.u32_at(TABLE + 12 * index + 4, end);
    g.u32_at(TABLE + 12 * index + 8, unwind);
}

void header(Guarded& g, u32 functions) {
    g.u32_at(0x3C, 0x80);
    g.u32_at(0x80, 0x4550);
    g.u16_at(0x80 + 24, 0x20B);
    g.u32_at(0x80 + 24 + 108, 16);
    g.u32_at(0x80 + 24 + 112 + 24, TABLE);
    g.u32_at(0x80 + 24 + 112 + 28, functions * 12);
}

void unwind_tests() {
    Guarded image(5), stack(2);
    Image i{ image.base(), image.bytes };
    dwarf::Memory memory{ stack.base(), stack.base() + stack.bytes };
    for (u32 k = 0; k < 1024; ++k) stack.u64_at(k * 8, 0x7000 + k);
    header(image, 3);
    table_function(image, 0, CODE, CODE + 0x40, INFO);
    table_function(image, 1, CODE + 0x100, CODE + 0x140, INFO + 0x40);
    table_function(image, 2, CODE + 0x140, CODE + 0x180, INFO + 0x80);
    image.bytes_at(CODE, { 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28 });
    image.bytes_at(CODE + 0x20, { 0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5D, 0xC3 });
    image.bytes_at(INFO, { 0x09, 6, 3, 0, 6, 0x42, 2, 0x30, 1, 0x50, 0, 0 });
    image.u32_at(INFO + 12, CODE + 0x800);
    image.bytes_at(INFO + 0x40, { 0x01, 10, 3, 0x25, 10, 0x03, 5, 0x72, 1, 0x50, 0, 0 });
    image.bytes_at(INFO + 0x80, { 0x21, 4, 2, 0, 4, 0x64, 2, 0, 0, 0, 0, 0 });
    image.u32_at(INFO + 0x80 + 8, CODE + 0x100);
    image.u32_at(INFO + 0x80 + 12, CODE + 0x140);
    image.u32_at(INFO + 0x80 + 16, INFO + 0x40);

    u64 top = stack.base() + 0x800;
    auto slot = [&](u64 at) { return 0x7000 + (at - stack.base()) / 8; };
    bool all = true;
    for (Case c : { Case{ "body", 0x10, 0, 0x38, 0x40 }, Case{ "first byte", 0, 0, 0, 8 }, Case{ "after push rbp", 1, 0, 8, 0x10 }, Case{ "after push rbx", 2, 0, 0x10, 0x18 }, Case{ "epilogue", 0x20, 0, 0x38, 0x40 },
                    Case{ "epilogue after add", 0x24, 0, 0x10, 0x18 }, Case{ "epilogue after pop rbx", 0x25, 0, 8, 0x10 }, Case{ "at ret", 0x26, 0, 0, 8 } }) {
        Context x{};
        x.general[seh::RSP] = top;
        seh::Unwound u{};
        const seh::Function* f = seh::function_at(i, i.base + CODE + c.offset);
        bool ok = f && seh::virtual_unwind(seh::WANT_EXCEPT, i, i.base + CODE + c.offset, f, x, memory, nullptr, &u) && x.rip == slot(top + c.rip_slot) && x.general[seh::RSP] == top + c.rsp_after && u.frame == top;
        bool handled = u.handler == reinterpret_cast<void*>(i.base + CODE + 0x800);
        ok = ok && handled == (c.offset == 0x10);
        if (!ok) printf("  wrong at %s\n", c.what);
        all = all && ok;
    }
    expect(all, "a frame is undone correctly in its prologue, its body and its epilogue, and only the body has a handler");

    Context x{};
    x.general[5] = top + 0x20;
    x.general[seh::RSP] = top - 0x100;
    seh::Unwound u{};
    const seh::Function* f = seh::function_at(i, i.base + CODE + 0x120);
    bool ok = f && seh::virtual_unwind(0, i, i.base + CODE + 0x120, f, x, memory, nullptr, &u) && u.frame == top && x.general[5] == slot(top + 0x40) && x.rip == slot(top + 0x48) && x.general[seh::RSP] == top + 0x50;
    expect(ok, "a frame with a frame pointer is undone from that pointer, whatever the stack pointer is");
    x = Context{};
    x.general[5] = top + 0x20;
    x.general[seh::RSP] = top - 0x100;
    f = seh::function_at(i, i.base + CODE + 0x150);
    ok = f && seh::virtual_unwind(0, i, i.base + CODE + 0x150, f, x, memory, nullptr, &u) && x.rip == slot(top + 0x48) && seh::primary(i, f)->begin == CODE + 0x100;
    expect(ok, "a chained function continues with the information of its first part");
    expect(!seh::function_at(i, i.base + CODE + 0x60) && !seh::function_at(i, i.base + CODE - 1) && !seh::function_at(i, i.base + CODE + 0x180), "code between and outside the listed functions belongs to none");

    image.u32_at(INFO + 0x80 + 8, CODE + 0x140);
    image.u32_at(INFO + 0x80 + 16, INFO + 0x80);
    x = Context{};
    x.general[seh::RSP] = top;
    f = seh::function_at(i, i.base + CODE + 0x150);
    expect(f && !seh::virtual_unwind(0, i, i.base + CODE + 0x150, f, x, memory, nullptr, &u) && seh::primary(i, f) != nullptr, "information chained to itself is refused instead of looping");
    x = Context{};
    x.general[seh::RSP] = stack.base() + stack.bytes - 0x20;
    f = seh::function_at(i, i.base + CODE + 0x10);
    expect(!seh::virtual_unwind(0, i, i.base + CODE + 0x10, f, x, memory, nullptr, &u), "a frame reaching past the end of the stack is refused");

    u8 clean[0x200];
    __builtin_memcpy(clean, image.at + INFO, sizeof(clean));
    u8 clean_table[36];
    __builtin_memcpy(clean_table, image.at + TABLE, sizeof(clean_table));
    for (u32 round = 0; round < (g_quick ? 20000u : 300000u); ++round) {
        __builtin_memcpy(image.at + INFO, clean, sizeof(clean));
        __builtin_memcpy(image.at + TABLE, clean_table, sizeof(clean_table));
        for (u32 k = 1 + below(6); k > 0; --k) image.at[INFO + below(0xA0)] = static_cast<u8>(rnd());
        if (below(4) == 0) image.at[TABLE + below(36)] = static_cast<u8>(rnd());
        if (below(16) == 0) image.u32_at(TABLE + 12 * below(3) + 8, static_cast<u32>(image.bytes - 4 * below(5)));
        Context y{};
        for (u64& r : y.general) r = below(3) ? stack.base() + below(stack.bytes) : rnd();
        u64 pc = i.base + CODE + below(0x180);
        const seh::Function* g = seh::function_at(i, pc);
        if (!g) continue;
        seh::Saved saved{};
        seh::virtual_unwind(seh::WANT_EXCEPT | seh::WANT_UNWIND, i, pc, g, y, memory, &saved, &u);
        seh::primary(i, g);
    }
    expect(true, "damaged unwind information never makes the unwinder read outside the image or the stack");
}

struct Tables {
    Guarded image{ 5 };
    seh::Function* function;
    u32 data;

    Tables() {
        header(image, 1);
        table_function(image, 0, CODE, CODE + 0x100, INFO);
        image.bytes_at(INFO, { 0x19, 0, 0, 0 });
        image.u32_at(INFO + 4, CODE + 0x800);
        function = reinterpret_cast<seh::Function*>(image.at + TABLE);
        data = INFO + 8;
    }

    cxx::Function open(bool compact, u32 offset = 0x10) {
        seh::Dispatch d{};
        d.pc = image.base() + CODE + offset;
        d.image = image.base();
        d.function = function;
        d.data = image.at + data;
        return cxx::Function::open(d, compact);
    }
};

void fill_plain(Guarded& g) {
    constexpr u32 AT = 0x3200;
    g.u32_at(INFO + 8, AT);
    const u32 head[] = { 0x19930522, 3, AT + 0x40, 1, AT + 0x80, 4, AT + 0xC0, 0x30, 0, 1 };
    for (u32 k = 0; k < 10; ++k) g.u32_at(AT + 4 * k, head[k]);
    const u32 unwinds[] = { 0xFFFFFFFF, CODE + 0x900, 0, 0, 0, CODE + 0x920 };
    for (u32 k = 0; k < 6; ++k) g.u32_at(AT + 0x40 + 4 * k, unwinds[k]);
    const u32 tries[] = { 0, 1, 2, 2, AT + 0x100 };
    for (u32 k = 0; k < 5; ++k) g.u32_at(AT + 0x80 + 4 * k, tries[k]);
    const u32 states[] = { CODE, 0xFFFFFFFF, CODE + 0x10, 0, CODE + 0x20, 1, CODE + 0x80, 0xFFFFFFFF };
    for (u32 k = 0; k < 8; ++k) g.u32_at(AT + 0xC0 + 4 * k, states[k]);
    const u32 catches[] = { 9, 0x3F00, 0x28, CODE + 0x940, 0x38, 0x40, 0, 0, CODE + 0x960, 0x38 };
    for (u32 k = 0; k < 10; ++k) g.u32_at(AT + 0x100 + 4 * k, catches[k]);
}

void fill_compact(Guarded& g) {
    constexpr u32 AT = 0x3200;
    g.u32_at(INFO + 8, AT);
    u8* p = g.at + AT;
    *p++ = 0x38;
    word(p, AT + 0x40), word(p, AT + 0x80), word(p, AT + 0xC0);
    p = g.at + AT + 0x40;
    compressed(p, 3);
    u8* first = p;
    compressed(p, (1u << 2) | 3), word(p, CODE + 0x900);
    u8* second = p;
    compressed(p, static_cast<u32>(second - first) << 2);
    u8* third = p;
    compressed(p, (static_cast<u32>(third - first) << 2) | 1), word(p, CODE + 0x920), compressed(p, 300);
    p = g.at + AT + 0x80;
    compressed(p, 1), compressed(p, 0), compressed(p, 1), compressed(p, 2), word(p, AT + 0x100);
    p = g.at + AT + 0xC0;
    compressed(p, 4);
    compressed(p, 0), compressed(p, 0), compressed(p, 0x10), compressed(p, 1), compressed(p, 0x10), compressed(p, 2), compressed(p, 0x60), compressed(p, 0);
    p = g.at + AT + 0x100;
    compressed(p, 2);
    *p++ = 0x17, compressed(p, 9), word(p, 0x3F00), compressed(p, 0x28), word(p, CODE + 0x940), compressed(p, 0x55);
    *p++ = 0x29, compressed(p, 0x40), word(p, CODE + 0x960), word(p, CODE + 0x66), word(p, CODE + 0x77);
}

bool tables_right(Tables& t, bool compact) {
    cxx::Function f = t.open(compact);
    u64 base = t.image.base();
    bool ok = !f.bad && f.unwind_count == 3 && f.try_count == 1 && f.state_count == 4 && f.flags == cxx::SYNCHRONOUS_ONLY;
    ok = f.state_at(base + CODE) == -1 && f.state_at(base + CODE + 0xF) == -1 && f.state_at(base + CODE + 0x10) == 0 && f.state_at(base + CODE + 0x7F) == 1 && f.state_at(base + CODE + 0x80) == -1 && ok;
    i32 outer = 9;
    cxx::Action a{};
    ok = f.unwind_entry(0, &outer, &a) && outer == -1 && a.kind == cxx::Action::Funclet && a.code == CODE + 0x900 && ok;
    ok = f.unwind_entry(1, &outer, &a) && outer == 0 && a.kind == cxx::Action::None && ok;
    ok = f.unwind_entry(2, &outer, &a) && outer == 0 && a.code == CODE + 0x920 && a.kind == (compact ? cxx::Action::Destroy : cxx::Action::Funclet) && a.object == (compact ? 300u : 0u) && ok;
    ok = !f.unwind_entry(3, &outer, &a) && !f.unwind_entry(-1, &outer, &a) && ok;
    cxx::Cursor c = f.try_cursor();
    cxx::Try block = f.next_try(c);
    ok = !c.bad && block.low == 0 && block.high == 1 && block.catch_high == 2 && block.count == 2 && ok;
    cxx::Cursor h{ f.image, block.handlers, false };
    cxx::Catch one = f.next_catch(h), two = f.next_catch(h);
    ok = !h.bad && one.adjectives == 9 && one.type == 0x3F00 && one.object == 0x28 && one.handler == CODE + 0x940 && two.adjectives == 0x40 && two.type == 0 && two.handler == CODE + 0x960 && ok;
    if (compact) ok = one.next[0] == CODE + 0x55 && two.next[0] == CODE + 0x66 && two.next[1] == CODE + 0x77 && ok;
    else ok = one.frame == 0x38 && ok;
    return ok;
}

void walk_tables(Tables& t, bool compact) {
    cxx::Function f = t.open(compact, static_cast<u32>(below(0x100)));
    if (f.bad) return;
    f.state_at(t.image.base() + CODE + below(0x100));
    i32 outer;
    cxx::Action a;
    for (i32 s = -1; s < 6; ++s) f.unwind_entry(s, &outer, &a);
    f.unwind_entry(static_cast<i32>(rnd()), &outer, &a);
    cxx::Cursor c = f.try_cursor();
    for (u32 k = 0; k < f.try_count && !c.bad && k < 64; ++k) {
        cxx::Try block = f.next_try(c);
        cxx::Cursor h{ f.image, block.handlers, false };
        for (u32 q = 0; q < block.count && !h.bad && q < 64; ++q) f.next_catch(h);
    }
}

void table_tests() {
    Tables t;
    World& w = g_world;
    u8* old_image = w.image;
    auto* old_prepared = w.prepared;
    static Prepared prepared;
    prepared.image.size_of_image = static_cast<u32>(t.image.bytes);
    w.prepared = &prepared;
    w.image = t.image.at;

    bool good = true;
    Guarded scratch(1);
    for (u32 v : { 0u, 1u, 127u, 128u, 16383u, 16384u, 2097151u, 2097152u, 268435455u, 268435456u, 0xFFFFFFFFu }) {
        u8* p = scratch.at + 16;
        compressed(p, v);
        cxx::Cursor c{ Image{ scratch.base(), scratch.bytes }, 16, false };
        good = c.number() == v && !c.bad && c.at == static_cast<u64>(p - scratch.at) && good;
        cxx::Cursor cut{ Image{ scratch.base(), static_cast<u64>(p - scratch.at) - 1 }, 16, false };
        cut.number();
        good = cut.bad && good;
    }
    expect(good, "packed numbers of every length are read back, and refused when the image ends first");

    for (bool compact : { false, true }) {
        __builtin_memset(t.image.at + 0x3200, 0, 0x400);
        if (compact) fill_compact(t.image);
        else fill_plain(t.image);
        expect(tables_right(t, compact), compact ? "packed C++ tables give the states, clean-up steps, try blocks and handlers written into them" : "plain C++ tables give the same states, clean-up steps, try blocks and handlers");
        u8 clean[0x208];
        __builtin_memcpy(clean, t.image.at + INFO + 8, 0x208);
        for (u32 round = 0; round < (g_quick ? 20000u : 300000u); ++round) {
            __builtin_memcpy(t.image.at + INFO + 8, clean, sizeof(clean));
            for (u32 k = 1 + below(5); k > 0; --k) t.image.at[below(3) ? 0x3200 + below(0x130) : INFO + 8 + below(4)] = static_cast<u8>(rnd());
            if (below(8) == 0) t.image.u32_at(0x3200 + 4 * below(10) + (compact ? 1 : 0), static_cast<u32>(t.image.bytes - below(12)));
            walk_tables(t, compact);
        }
        expect(true, compact ? "damaged packed tables never cause a read outside the image" : "damaged plain tables never cause a read outside the image");
    }
    w.prepared = old_prepared;
    w.image = old_image;
}

pehost::Runtime g_raising;

void arm_child() {
    pthread_attr_t attr;
    void* low;
    size_t bytes;
    pthread_getattr_np(pthread_self(), &attr);
    pthread_attr_getstack(&attr, &low, &bytes);
    pthread_attr_destroy(&attr);
    Teb* t = pehost::detail::current_teb();
    t->stack_limit = reinterpret_cast<u64>(low);
    t->stack_base = reinterpret_cast<u64>(low) + bytes;
    linux_threads::arm();
}

PEHOST_WINAPI i32 resume_once(seh::Pointers* p) {
    return p->record->code == 0xE0001234u && p->record->count == 2 && p->record->information[1] == 8 ? seh::FILTER_RESUME : 0;
}

void raise_tests() {
    g_raising = thr::g_child_runtime;
    g_raising.frame_table = &linux_threads::frame_table;
    pehost::Runtime* old = g_runtime;
    g_runtime = &g_raising;
    ChildResult raised = in_child([] { arm_child(); RaiseExceptionEntry(0xE0001234u, 0, 0, nullptr); });
    ChildResult resumed = in_child([] {
        arm_child();
        const u64 information[] = { 7, 8 };
        u64 token = win32::AddVectoredExceptionHandler(1, reinterpret_cast<void*>(&resume_once));
        RaiseExceptionEntry(0xE0001234u, 0, 2, information);
        bool removed = win32::RemoveVectoredExceptionHandler(token) == 1 && win32::RemoveVectoredExceptionHandler(token) == 0;
        win32::ExitProcess(removed ? 21 : 22);
    });
    ChildResult faulted = in_child([] { arm_child(); *reinterpret_cast<volatile u32*>(0x18) = 1; });
    ChildResult divided = in_child([] { arm_child(); asm volatile("xor %%edx, %%edx; xor %%ecx, %%ecx; mov $1, %%eax; div %%ecx" : : : "rax", "rcx", "rdx", "cc"); });
    ChildResult thrown = in_child([] { arm_child(); _CxxThrowExceptionEntry(0, 0); });
    ChildResult lost = in_child([] { arm_child(); RtlUnwindEntry(8, 0, nullptr, 0); });
    g_runtime = old;
    expect(raised.exited && static_cast<u32>(raised.code) == 0xE0001234u && contains(raised.out, "status 0xE0001234"), "an exception nobody handles ends the process with its code and says so");
    expect(resumed.exited && resumed.code == 21, "a vectored handler sees the code and its parameters, resumes after the raise, and is removed once");
    expect(faulted.exited && static_cast<u32>(faulted.code) == 0xC0000005u && divided.exited && static_cast<u32>(divided.code) == 0xC0000094u, "a bad write and a division by zero end the process with the codes of Windows");
    if (!(thrown.exited && thrown.code == 3 && lost.exited && static_cast<u32>(lost.code) == seh::STATUS_BAD_STACK)) printf("  thrown %d %llx [%s] lost %d %llx [%s]\n", thrown.exited, static_cast<unsigned long long>(thrown.code), thrown.out, lost.exited, static_cast<unsigned long long>(lost.code), lost.out);
    expect(thrown.exited && thrown.code == 3 && lost.exited && static_cast<u32>(lost.code) == seh::STATUS_BAD_STACK, "rethrowing nothing terminates, and unwinding to a frame that does not exist ends the process");
}

}

void exception_tests() {
    excepts::dwarf_tests();
    excepts::unwind_tests();
    excepts::table_tests();
    excepts::raise_tests();
}

}
