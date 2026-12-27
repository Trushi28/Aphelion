#pragma once
#include "signals.hpp"

namespace lx::sig {

struct NarrowMachine {
    u16 gs, gs_pad, fs, fs_pad, es, es_pad, ds, ds_pad;
    u32 edi, esi, ebp, esp, ebx, edx, ecx, eax, vector, error, eip;
    u16 cs, cs_pad;
    u32 eflags, esp_then;
    u16 ss, ss_pad;
    u32 floating, old_mask, address;
};
static_assert(sizeof(NarrowMachine) == 88);

struct NarrowContext {
    u32 flags, link;
    shape::Of<AltStack>::Small stack;
    NarrowMachine machine;
    u32 mask[2];
};
static_assert(sizeof(NarrowContext) == 116);

struct NarrowFrame {
    u32 return_to;
    i32 signal;
    NarrowMachine machine;
    u32 mask_high;
};

struct NarrowInfoFrame {
    u32 return_to;
    i32 signal;
    u32 info_at, context_at;
    shape::Of<SigInfo>::Small info;
    NarrowContext context;
};

struct OldFloating {
    u32 control, status, tags, instruction, code, operand, data;
    u8 stack[8][10];
    u16 state, magic;
};
static_assert(sizeof(OldFloating) == 112);

inline u32 tag_of(const u8* value) {
    const u32 exponent = (value[8] | value[9] << 8) & 0x7FFF;
    u64 digits;
    __builtin_memcpy(&digits, value, 8);
    if (exponent == 0x7FFF) return 2;
    if (exponent == 0) return digits ? 2 : 1;
    return digits >> 63 ? 0 : 2;
}

inline void old_from_new(const u8* now, OldFloating* old) {
    u16 control, status;
    __builtin_memcpy(&control, now, 2);
    __builtin_memcpy(&status, now + 2, 2);
    *old = OldFloating{};
    old->control = 0xFFFF0000u | control;
    old->status = 0xFFFF0000u | status;
    old->state = status;
    __builtin_memcpy(&old->instruction, now + 8, 4);
    __builtin_memcpy(&old->operand, now + 16, 4);
    old->code = 0x23;
    old->data = 0xFFFF002Bu;
    const u32 top = status >> 11 & 7;
    u32 tags = 0;
    for (u32 i = 0; i < 8; ++i) {
        const u8* value = now + 32 + 16 * i;
        __builtin_memcpy(old->stack[i], value, 10);
        const u32 place = (top + i) & 7;
        tags |= (now[4] & 1u << place ? tag_of(value) : 3u) << (2 * place);
    }
    old->tags = 0xFFFF0000u | tags;
}

inline void new_from_old(const OldFloating& old, u8* now) {
    const u16 control = static_cast<u16>(old.control), status = static_cast<u16>(old.status);
    __builtin_memcpy(now, &control, 2);
    __builtin_memcpy(now + 2, &status, 2);
    now[4] = 0;
    for (u32 i = 0; i < 8; ++i) {
        if ((old.tags >> (2 * i) & 3) != 3) now[4] = static_cast<u8>(now[4] | 1u << i);
        __builtin_memcpy(now + 32 + 16 * i, old.stack[i], 10);
    }
}

inline u64 narrow_frame_bytes() { return sizeof(NarrowInfoFrame) + sizeof(OldFloating) + state_bytes() + 64 + 16; }

inline void fill_machine(const Thread& t, u64 floating, NarrowMachine* m) {
    const trapabi::Record& r = t.record;
    const bool fault = r.kind == trapabi::KIND_FAULT;
    *m = NarrowMachine{};
    m->gs = t.gs ? 0x63 : 0;
    m->es = m->ds = m->ss = 0x2B;
    m->cs = 0x23;
    m->edi = shape::low(r.rdi);
    m->esi = shape::low(r.rsi);
    m->ebp = shape::low(r.rbp);
    m->esp = m->esp_then = shape::low(r.rsp);
    m->ebx = shape::low(r.rbx);
    m->edx = shape::low(r.rdx);
    m->ecx = shape::low(r.rcx);
    m->eax = shape::low(r.rax);
    m->vector = fault ? shape::low(r.vector) : 0;
    m->error = fault ? shape::low(r.error) : 0;
    m->address = fault ? shape::low(r.address) : 0;
    m->eip = shape::low(r.rip);
    m->eflags = shape::low(r.rflags);
    m->floating = shape::low(floating);
    m->old_mask = shape::low(t.restore_mask ? t.mask_after : t.mask);
}

inline bool build_narrow_frame(Thread& t, u32 signal, const SignalNote& note, const Action& a) {
    trapabi::Record& r = t.record;
    const bool told = (a.flags & SA_SIGINFO) != 0;
    const u64 top = choose_stack(t, a), size = told ? sizeof(NarrowInfoFrame) : sizeof(NarrowFrame);
    if (top < narrow_frame_bytes() || top > mem::NARROW_HIGHEST) return false;
    const u64 fresh = (top - state_bytes()) & ~63ull, floating = fresh - sizeof(OldFloating);
    const u64 base = ((floating - size + 4) & ~15ull) - 4;
    if (!mem::writable(base, top - base)) return false;
    save_state(reinterpret_cast<u8*>(fresh), t.floating);
    old_from_new(t.floating, reinterpret_cast<OldFloating*>(floating));
    const u64 mask = t.restore_mask ? t.mask_after : t.mask;
    if (told) {
        NarrowInfoFrame& f = *reinterpret_cast<NarrowInfoFrame*>(base);
        f = NarrowInfoFrame{};
        f.return_to = shape::low(a.restorer);
        f.signal = static_cast<i32>(signal);
        f.info_at = shape::low(reinterpret_cast<u64>(&f.info));
        f.context_at = shape::low(reinterpret_cast<u64>(&f.context));
        SigInfo info;
        fill_note(&info, signal, note);
        shape::Of<SigInfo>::shrink(info, &f.info);
        f.context.flags = g_extended.on ? UC_XSTATE : 0;
        shape::Of<AltStack>::shrink(t.alternate, &f.context.stack);
        if (on_alternate(t, r.rsp)) f.context.stack.flags = SS_ONSTACK;
        fill_machine(t, floating, &f.context.machine);
        f.context.mask[0] = shape::low(mask);
        f.context.mask[1] = shape::low(mask >> 32);
        r.rdx = f.info_at;
        r.rcx = f.context_at;
    } else {
        NarrowFrame& f = *reinterpret_cast<NarrowFrame*>(base);
        f = NarrowFrame{};
        f.return_to = shape::low(a.restorer);
        f.signal = static_cast<i32>(signal);
        fill_machine(t, floating, &f.machine);
        f.mask_high = shape::low(mask >> 32);
        r.rdx = r.rcx = 0;
    }
    r.rax = signal;
    r.rip = a.handler;
    r.rsp = base;
    r.code = userabi::SELECTOR_USER_CODE32;
    r.rflags &= ~(RFLAGS_DIRECTION | 0x100);
    return true;
}

inline bool wear_machine(Thread& t, const NarrowMachine& m) {
    if (m.eip == 0 || m.eip >= mem::NARROW_HIGHEST) return false;
    if (m.floating) {
        OldFloating old;
        const u64 fresh = m.floating + sizeof(OldFloating);
        if ((fresh & 63) || !mem::get(m.floating, &old) || !mem::readable(fresh, state_bytes()) || !state_ok(reinterpret_cast<const u8*>(fresh))) return false;
        load_state(reinterpret_cast<const u8*>(fresh), t.floating);
        new_from_old(old, t.floating);
    }
    trapabi::Record& r = t.record;
    r.rdi = m.edi;
    r.rsi = m.esi;
    r.rbp = m.ebp;
    r.rsp = m.esp;
    r.rbx = m.ebx;
    r.rdx = m.edx;
    r.rcx = m.ecx;
    r.rax = m.eax;
    r.rip = m.eip;
    r.rflags = (m.eflags & RFLAGS_KEPT) | trapabi::FLAGS_FORCED;
    return true;
}

inline bool come_back_narrow(Thread& t, bool told) {
    if (!told) {
        NarrowFrame f;
        if (!mem::get(t.record.rsp - 8, &f) || !wear_machine(t, f.machine)) return false;
        t.mask = (f.machine.old_mask | static_cast<u64>(f.mask_high) << 32) & ~task::UNBLOCKABLE;
        return true;
    }
    NarrowContext c;
    if (!mem::get(t.record.rsp - 4 + __builtin_offsetof(NarrowInfoFrame, context), &c) || !wear_machine(t, c.machine)) return false;
    t.mask = (c.mask[0] | static_cast<u64>(c.mask[1]) << 32) & ~task::UNBLOCKABLE;
    AltStack stack;
    shape::Of<AltStack>::widen(c.stack, &stack);
    keep_alternate(t, stack);
    return true;
}

}
