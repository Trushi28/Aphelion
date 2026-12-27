#pragma once

namespace pehost::seh {

inline bool dispatch(Record* rec, Context* c) {
    if (rec->code == CODE_CXX) ++thread_state().processing;
    const dwarf::Memory stack = stack_of_thread();
    const uptr here = reinterpret_cast<uptr>(__builtin_frame_address(0));
    if (stack.holds(here, 8) && here - stack.low < HANDLER_ROOM) {
        rec->code = STATUS_STACK_OVERFLOW;
        stop_unhandled(rec, "the stack is used up");
    }
    if (ask_vectored(rec, c, false)) {
        ask_vectored(rec, c, true);
        return true;
    }
    uptr nested = 0;
    for (uptr node = chain(); node != CHAIN_END;) {
        if (!link_ok(node, stack)) {
            rec->flags |= STACK_INVALID;
            break;
        }
        if (const Guard* g = guard_at(node)) {
            if (g->mark == Mark::Cleanup && rec->code == CODE_CXX) terminate_program();
            if (g->mark == Mark::Handler) {
                rec->flags |= NESTED_CALL;
                if (g->frame > nested) nested = g->frame;
            }
        } else {
            const u32 answer = ask_handler(rec, node, c, Mark::Handler);
            if (node == nested) {
                rec->flags &= ~NESTED_CALL;
                nested = 0;
            }
            if (answer == CONTINUE_EXECUTION) {
                if (rec->flags & NONCONTINUABLE) raise_from(c, rec, STATUS_NONCONTINUABLE);
                ask_vectored(rec, c, true);
                return true;
            }
            if (answer != CONTINUE_SEARCH && answer != NESTED_EXCEPTION) raise_from(c, rec, STATUS_INVALID_DISPOSITION);
        }
        const uptr next = reinterpret_cast<const Link*>(node)->next;
        if (next <= node) {
            rec->flags |= STACK_INVALID;
            break;
        }
        node = next;
    }
    return ask_unhandled(rec, c);
}

inline void dispatch_or_stop(Record* rec, Context* c) {
    if (!dispatch(rec, c)) return;
    drop_locks();
    resume(*c);
}

inline void unwind_chain(uptr target, Record* rec, Context* c) {
    Record local{};
    if (!rec) {
        local.code = STATUS_UNWIND;
        local.address = c->rip;
        rec = &local;
    }
    rec->flags |= UNWINDING | (target ? 0 : EXIT_UNWIND);
    const dwarf::Memory stack = stack_of_thread();
    uptr node = chain();
    while (node != CHAIN_END && node != target) {
        if (!link_ok(node, stack) || (target && node > target)) detail::stop("a program unwound to a frame that is not on its stack", STATUS_BAD_STACK);
        if (const Guard* g = guard_at(node)) {
            if (g->mark == Mark::Catch) close_catch(*g->held, rec);
        } else if (ask_handler(rec, node, c, Mark::Unwinder) != CONTINUE_SEARCH) {
            detail::stop("an exception handler gave an answer that means nothing while unwinding", STATUS_INVALID_DISPOSITION);
        }
        const uptr next = reinterpret_cast<const Link*>(node)->next;
        if (next <= node) detail::stop("a stack could not be followed while it was unwound", STATUS_BAD_STACK);
        set_chain(next);
        node = next;
    }
    if (target && node != target) detail::stop("a program unwound to a frame that is not on its stack", STATUS_BAD_STACK);
    drop_locks();
}

struct Scope3 {
    i32 outer;
    uptr filter;
    uptr handler;
};

struct Frame3 {
    Link link;
    uptr table;
    i32 level;
    u32 base;
};

inline uptr base_of(uptr frame) { return frame + 16; }

inline void local_unwind(uptr at, const Scope3* table, i32 stop, i32 none) {
    Frame3* frame = reinterpret_cast<Frame3*>(at);
    while (frame->level != none && frame->level != stop) {
        const Scope3 s = table[frame->level];
        frame->level = s.outer;
        if (s.filter == 0) pehost_call_inside(s.handler, base_of(at));
    }
}

inline void forget_cxx(Record* rec);

inline u32 scoped_handler(Record* rec, uptr at, Context* c, const Scope3* table, i32 none) {
    Frame3* frame = reinterpret_cast<Frame3*>(at);
    if (rec->flags & ANY_UNWIND) {
        local_unwind(at, table, none, none);
        return CONTINUE_SEARCH;
    }
    Pointers p{ rec, c };
    *reinterpret_cast<uptr*>(at - 4) = reinterpret_cast<uptr>(&p);
    for (i32 level = frame->level; level != none; level = table[level].outer) {
        const Scope3 s = table[level];
        if (s.filter == 0) continue;
        const i32 answer = static_cast<i32>(pehost_call_inside(s.filter, base_of(at)));
        if (answer < 0) return CONTINUE_EXECUTION;
        if (answer == 0) continue;
        forget_cxx(rec);
        unwind_chain(at, rec, c);
        local_unwind(at, table, level, none);
        frame->level = s.outer;
        pehost_jump_inside(s.handler, base_of(at), 0);
    }
    return CONTINUE_SEARCH;
}

inline void describe_jump(Context& c, const JumpBuffer& b, u32 value) {
    c.flags = 0x10007;
    c.eax = value;
    c.ebp = b.ebp;
    c.ebx = b.ebx;
    c.edi = b.edi;
    c.esi = b.esi;
    c.esp = b.esp + 4;
    c.rip = b.rip;
    c.eflags = 0x202;
}

constexpr uptr FAULT_CONTEXT = 0x10;
constexpr uptr FAULT_RECORD = FAULT_CONTEXT + sizeof(Context);
constexpr uptr FAULT_FRAME = FAULT_RECORD + sizeof(Record) + 0x14;

struct Registers {
    u64 general[16];
    u64 rip;
    u8 floating[512];
    u32 mxcsr;
};

inline bool prepare_fault(const trapabi::Record& t, const u8* floating, const Teb* teb, u64* new_rsp, const char** why, u32* code) {
    if (teb == nullptr || t.rsp < teb->stack_limit || t.rsp > teb->stack_base) {
        const bool below = teb && t.rsp < teb->stack_limit && teb->stack_limit - t.rsp < 0x100000;
        *why = below ? "the stack overflowed" : "a fault on a stack that is not the thread's own";
        *code = below ? STATUS_STACK_OVERFLOW : STATUS_BAD_STACK;
        return false;
    }
    if (t.rsp - teb->stack_limit < FAULT_FRAME + 32 + HANDLER_ROOM) {
        *why = "the stack overflowed";
        *code = STATUS_STACK_OVERFLOW;
        return false;
    }
    const uptr at = (static_cast<uptr>(t.rsp) - 32 - FAULT_FRAME) & ~15u;
    Context* c = reinterpret_cast<Context*>(at + FAULT_CONTEXT);
    Record* rec = reinterpret_cast<Record*>(at + FAULT_RECORD);
    static Registers shared[sync::MAX_SLOTS + 1];
    Registers& r = shared[teb->host_slot <= sync::MAX_SLOTS ? teb->host_slot : sync::MAX_SLOTS];
    const u64 general[16] = { t.rax, t.rcx, t.rdx, t.rbx, t.rsp, t.rbp, t.rsi, t.rdi, 0, 0, 0, 0, 0, 0, 0, 0 };
    for (u32 i = 0; i < 16; ++i) r.general[i] = general[i];
    r.rip = t.rip;
    for (u32 i = 0; i < 512; ++i) r.floating[i] = floating[i];
    __builtin_memcpy(&r.mxcsr, floating + 24, 4);
    u8* raw = reinterpret_cast<u8*>(c);
    for (u32 i = 0; i < sizeof(Context); ++i) raw[i] = 0;
    c->flags = WHOLE_CONTEXT;
    for (u32 i = 0; i < 512; ++i) c->floating[i] = floating[i];
    c->float_words[0] = 0xFFFF0000u | floating[0] | (floating[1] << 8);
    c->float_words[1] = 0xFFFF0000u | floating[2] | (floating[3] << 8);
    u32 tags = 0;
    for (u32 i = 0; i < 8; ++i) {
        if ((floating[4] & (1u << i)) == 0) tags |= 3u << (2 * i);
    }
    c->float_words[2] = 0xFFFF0000u | tags;
    for (u32 i = 0; i < 80; ++i) c->float_registers[i] = floating[32 + i / 10 * 16 + i % 10];
    c->cs = userabi::SELECTOR_USER_CODE32;
    c->ds = c->es = c->ss = c->fs = c->gs = userabi::SELECTOR_USER_DATA;
    c->eflags = static_cast<u32>(t.rflags);
    c->eax = static_cast<u32>(t.rax);
    c->ecx = static_cast<u32>(t.rcx);
    c->edx = static_cast<u32>(t.rdx);
    c->ebx = static_cast<u32>(t.rbx);
    c->esp = static_cast<u32>(t.rsp);
    c->ebp = static_cast<u32>(t.rbp);
    c->esi = static_cast<u32>(t.rsi);
    c->edi = static_cast<u32>(t.rdi);
    c->rip = static_cast<u32>(t.rip);
    describe_fault(t, r, rec);
    *new_rsp = at;
    return true;
}

}

extern "C" {

__attribute__((used, noreturn)) inline void pehost_capture(pehost::seh::Context* c, const uptr* args) {
    pehost::seh::Context* out = reinterpret_cast<pehost::seh::Context*>(args[0]);
    c->esp += 4;
    out->flags = c->flags;
    __builtin_memcpy(&out->gs, &c->gs, __builtin_offsetof(pehost::seh::Context, floating) - __builtin_offsetof(pehost::seh::Context, gs));
    pehost::seh::resume(*c);
}

__attribute__((used, noreturn)) inline void pehost_raise(pehost::seh::Context* c, const uptr* args) {
    using namespace pehost::seh;
    c->esp += 16;
    Record rec{};
    rec.code = args[0];
    rec.flags = args[1] & NONCONTINUABLE;
    rec.address = c->rip;
    if (const uptr* information = reinterpret_cast<const uptr*>(args[3])) {
        rec.count = args[2] > PARAMETERS ? PARAMETERS : args[2];
        for (u32 i = 0; i < rec.count; ++i) rec.information[i] = information[i];
    }
    dispatch_or_stop(&rec, c);
    resume(*c);
}

__attribute__((used, noreturn)) inline void pehost_unwind(pehost::seh::Context* c, const uptr* args) {
    using namespace pehost::seh;
    c->esp += 16;
    unwind_chain(args[0], reinterpret_cast<Record*>(args[2]), c);
    c->eax = args[3];
    resume(*c);
}

__attribute__((used, noreturn)) inline void pehost_dispatch_fault(pehost::seh::Context* c, pehost::seh::Record* rec) {
    using namespace pehost::seh;
    const u32 standard = 0x1F80;
    asm volatile("fninit; ldmxcsr %0" : : "m"(standard));
    if (rec->code == STATUS_FASTFAIL) stop_unhandled(rec, "the program stopped itself with a fast fail");
    dispatch(rec, c);
    resume(*c);
}

__attribute__((used)) inline void pehost_mark_jump(pehost::seh::JumpBuffer* b, u32 count, const uptr* extra) {
    using namespace pehost::seh;
    const bool plain = count == 0xFFFFFFFFu;
    b->chain = chain();
    b->unwind = 0;
    b->cookie = plain ? 0 : JUMP_COOKIE;
    b->level = -1;
    if (b->chain != CHAIN_END && stack_of_thread().holds(b->chain, sizeof(Frame3))) b->level = reinterpret_cast<const Frame3*>(b->chain)->level;
    if (plain || count == 0) return;
    b->unwind = extra[0];
    if (count > 1) b->level = static_cast<i32>(extra[1]);
    for (u32 i = 0; i < 6; ++i) b->data[i] = i + 2 < count ? extra[i + 2] : 0;
}

}

namespace pehost::msvcrt {

PEHOST_CDECL inline u32 _except_handler3(seh::Record* rec, uptr frame, seh::Context* c, seh::Dispatch*) {
    return seh::scoped_handler(rec, frame, c, reinterpret_cast<const seh::Scope3*>(reinterpret_cast<const seh::Frame3*>(frame)->table), -1);
}

PEHOST_CDECL inline u32 _except_handler4_common(const uptr* cookie, void*, seh::Record* rec, uptr frame, seh::Context* c, seh::Dispatch*) {
    const uptr table = reinterpret_cast<const seh::Frame3*>(frame)->table ^ *cookie;
    return seh::scoped_handler(rec, frame, c, reinterpret_cast<const seh::Scope3*>(table + 16), -2);
}

PEHOST_CDECL inline void _global_unwind2(uptr frame) { RtlUnwindEntry(frame, 0, nullptr, 0); }

PEHOST_CDECL inline void _local_unwind2(uptr frame, i32 level) {
    seh::local_unwind(frame, reinterpret_cast<const seh::Scope3*>(reinterpret_cast<const seh::Frame3*>(frame)->table), level, -1);
}

PEHOST_CDECL inline void _local_unwind4(const uptr* cookie, uptr frame, i32 level) {
    seh::local_unwind(frame, reinterpret_cast<const seh::Scope3*>((reinterpret_cast<const seh::Frame3*>(frame)->table ^ *cookie) + 16), level, -2);
}

PEHOST_WINAPI inline void _seh_longjmp_unwind(const seh::JumpBuffer* b) { _local_unwind2(b->chain, b->level); }

PEHOST_WINAPI inline void _seh_longjmp_unwind4(const seh::JumpBuffer* b) { _local_unwind4(reinterpret_cast<const uptr*>(b->data[0]), b->chain, b->level); }

PEHOST_CDECL inline void longjmp(seh::JumpBuffer* buffer, i32 value) {
    const seh::JumpBuffer b = *buffer;
    seh::Context c{};
    seh::describe_jump(c, b, value ? static_cast<u32>(value) : 1);
    seh::Record rec{};
    rec.code = seh::STATUS_LONGJUMP;
    rec.address = b.rip;
    if (b.chain != seh::chain()) seh::unwind_chain(b.chain == seh::CHAIN_END ? 0 : b.chain, &rec, &c);
    if (b.cookie == seh::JUMP_COOKIE && b.unwind) {
        reinterpret_cast<void(PEHOST_WINAPI*)(const seh::JumpBuffer*)>(b.unwind)(buffer);
    } else if (b.chain != seh::CHAIN_END && reinterpret_cast<const seh::Link*>(b.chain)->handler == reinterpret_cast<uptr>(&_except_handler3)) {
        _local_unwind2(b.chain, b.level);
    }
    seh::drop_locks();
    seh::resume(c);
}

}

namespace pehost::win32 {

PEHOST_WINAPI inline u16 RtlCaptureStackBackTrace(u32 skip, u32 count, void** out, u32* hash) {
    const dwarf::Memory stack = seh::stack_of_thread();
    uptr frame = reinterpret_cast<uptr>(__builtin_frame_address(0));
    u32 found = 0;
    u32 sum = 0;
    for (u32 seen = 0; found < count && found < 0xFFFF && (frame & 3) == 0 && stack.holds(frame, 8); ++seen) {
        const uptr* words = reinterpret_cast<const uptr*>(frame);
        seh::Image image;
        if (!seh::image_at(words[1], &image)) break;
        if (seen >= skip) {
            if (out) out[found] = reinterpret_cast<void*>(words[1]);
            sum += words[1];
            ++found;
        }
        if (words[0] <= frame) break;
        frame = words[0];
    }
    if (hash) *hash = sum;
    return static_cast<u16>(found);
}

}
