#pragma once
#ifdef __i386__
#include "cxx32.hpp"
#else
#include "seh.hpp"

namespace pehost::cxx {

using seh::CatchFrame;
using seh::Context;
using seh::Dispatch;
using seh::Image;
using seh::Record;

constexpr u32 MAGIC_FIRST = 0x19930520u;
constexpr u32 MAGIC_FLAGS = 0x19930522u;
constexpr i32 OUTSIDE = -1;

constexpr u32 SYNCHRONOUS_ONLY = 1;
constexpr u32 NO_EXCEPT = 4;

constexpr u32 TYPE_CONST = 1;
constexpr u32 TYPE_VOLATILE = 2;
constexpr u32 TYPE_UNALIGNED = 4;
constexpr u32 TYPE_REFERENCE = 8;
constexpr u32 TYPE_ONLY_CXX = 0x40;

constexpr u32 KIND_SIMPLE = 1;
constexpr u32 KIND_REFERENCE_ONLY = 2;
constexpr u32 KIND_VIRTUAL_BASE = 4;

constexpr u32 NAME_AT = 16;

struct Cursor {
    Image image;
    u64 at;
    bool bad;

    u8 byte() {
        if (!seh::in_image(image, at, 1)) {
            bad = true;
            return 0;
        }
        return dwarf::peek<u8>(image.base + at++);
    }

    u32 word() {
        if (!seh::in_image(image, at, 4)) {
            bad = true;
            return 0;
        }
        u32 v = dwarf::peek<u32>(image.base + at);
        at += 4;
        return v;
    }

    u32 number() {
        u8 first = byte();
        u32 extra = !(first & 1) ? 0 : !(first & 2) ? 1 : !(first & 4) ? 2 : !(first & 8) ? 3 : 4;
        if (extra == 4) return word();
        u32 v = first >> (extra + 1);
        for (u32 i = 0; i < extra; ++i) v |= static_cast<u32>(byte()) << (7 - extra + 8 * i);
        return v;
    }
};

struct Action {
    enum Kind : u8 { None, Funclet, Destroy, DestroyPointed } kind;
    u32 code;
    u32 object;
};

struct Try {
    i32 low;
    i32 high;
    i32 catch_high;
    u32 handlers;
    u32 count;
};

struct Catch {
    u32 adjectives;
    u32 type;
    u32 object;
    u32 handler;
    u32 frame;
    u32 next[2];
};

struct Function {
    Image image;
    bool compact;
    bool is_catch;
    u32 flags;
    u32 start;
    u32 unwinds;
    u32 unwind_count;
    u32 tries;
    u32 try_count;
    u32 states;
    u32 state_count;
    u32 parent_slot;
    bool bad;

    static Function open(const Dispatch& d, bool compact) {
        Function f{};
        f.image = Image{ d.image, 0 };
        if (!seh::image_at(d.pc, &f.image)) {
            f.bad = true;
            return f;
        }
        f.compact = compact;
        const seh::Function* own = d.function;
        const seh::Function* first = seh::primary(f.image, own);
        f.start = first->begin;
        u64 at = seh::image_read<u32>(f.image, reinterpret_cast<u64>(d.data) - f.image.base);
        Cursor c{ f.image, at, at == 0 };
        if (compact) f.read_compact(c, own->begin);
        else f.read_plain(c);
        f.bad = f.bad || c.bad;
        return f;
    }

    void read_plain(Cursor& c) {
        u32 magic = c.word() & 0x1FFFFFFF;
        if (magic < MAGIC_FIRST || magic > MAGIC_FLAGS) bad = true;
        unwind_count = c.word();
        unwinds = c.word();
        try_count = c.word();
        tries = c.word();
        state_count = c.word();
        states = c.word();
        c.word();
        if (magic > MAGIC_FIRST) c.word();
        if (magic >= MAGIC_FLAGS) flags = c.word();
        if (!seh::in_image(image, unwinds, 8ull * unwind_count) || !seh::in_image(image, tries, 20ull * try_count) || !seh::in_image(image, states, 8ull * state_count)) bad = true;
    }

    void read_compact(Cursor& c, u32 own_start) {
        u8 head = c.byte();
        is_catch = head & 1;
        flags = (head & 0x20 ? SYNCHRONOUS_ONLY : 0) | (head & 0x40 ? NO_EXCEPT : 0);
        if (head & 4) c.number();
        if (head & 8) unwinds = c.word();
        if (head & 0x10) tries = c.word();
        states = c.word();
        if (head & 2) {
            Cursor s{ image, states, false };
            u32 segments = s.number();
            u32 chosen = 0;
            u32 chosen_start = 0;
            for (u32 i = 0; i < segments && !s.bad; ++i) {
                u32 begin = s.word();
                u32 map = s.word();
                if (begin == own_start || (chosen == 0 && begin == start)) {
                    chosen = map;
                    chosen_start = begin;
                }
            }
            states = chosen;
            if (chosen) start = chosen_start;
            if (s.bad) bad = true;
        }
        if (is_catch) parent_slot = c.number();
        if (unwinds) {
            Cursor u{ image, unwinds, false };
            unwind_count = u.number();
            unwinds = static_cast<u32>(u.at);
            if (u.bad) bad = true;
        }
        if (tries) {
            Cursor t{ image, tries, false };
            try_count = t.number();
            tries = static_cast<u32>(t.at);
            if (t.bad) bad = true;
        }
        if (states) {
            Cursor s{ image, states, false };
            state_count = s.number();
            states = static_cast<u32>(s.at);
            if (s.bad) bad = true;
        }
    }

    i32 state_at(u64 pc) const {
        u32 rva = static_cast<u32>(pc - image.base);
        i32 state = OUTSIDE;
        Cursor c{ image, states, false };
        u32 address = start;
        for (u32 i = 0; i < state_count && !c.bad; ++i) {
            address = compact ? address + c.number() : c.word();
            i32 value = compact ? static_cast<i32>(c.number()) - 1 : static_cast<i32>(c.word());
            if (rva < address) break;
            state = value;
        }
        return state;
    }

    bool read_unwind(Cursor& c, u32* back, Action* action) const {
        u32 packed = c.number();
        *back = packed >> 2;
        *action = Action{};
        switch (packed & 3) {
            case 1: action->kind = Action::Destroy; break;
            case 2: action->kind = Action::DestroyPointed; break;
            case 3: action->kind = Action::Funclet; break;
            default: break;
        }
        if (action->kind != Action::None) action->code = c.word();
        if (action->kind == Action::Destroy || action->kind == Action::DestroyPointed) action->object = c.number();
        return !c.bad;
    }

    bool unwind_entry(i32 state, i32* outer, Action* action) const {
        if (state < 0 || static_cast<u32>(state) >= unwind_count) return false;
        if (!compact) {
            Cursor c{ image, unwinds + 8ull * static_cast<u32>(state), false };
            *outer = static_cast<i32>(c.word());
            u32 code = c.word();
            *action = Action{ code ? Action::Funclet : Action::None, code, 0 };
            return !c.bad && *outer < state && *outer >= OUTSIDE;
        }
        Cursor c{ image, unwinds, false };
        u32 back = 0;
        for (i32 i = 0; i < state; ++i) {
            Action skipped;
            if (!read_unwind(c, &back, &skipped)) return false;
        }
        u64 here = c.at;
        if (!read_unwind(c, &back, action)) return false;
        if (here < static_cast<u64>(unwinds) + back) {
            *outer = OUTSIDE;
            return true;
        }
        u64 wanted = here - back;
        Cursor s{ image, unwinds, false };
        for (i32 i = 0; i < state; ++i) {
            if (s.at == wanted) {
                *outer = i;
                return true;
            }
            Action skipped;
            if (!read_unwind(s, &back, &skipped)) return false;
        }
        return false;
    }

    Try next_try(Cursor& c) const {
        Try t{};
        t.low = static_cast<i32>(compact ? c.number() : c.word());
        t.high = static_cast<i32>(compact ? c.number() : c.word());
        t.catch_high = static_cast<i32>(compact ? c.number() : c.word());
        if (!compact) t.count = c.word();
        t.handlers = c.word();
        if (compact) {
            Cursor h{ image, t.handlers, false };
            t.count = h.number();
            t.handlers = static_cast<u32>(h.at);
            if (h.bad) c.bad = true;
        }
        return t;
    }

    Catch next_catch(Cursor& c) const {
        Catch k{};
        if (!compact) {
            k.adjectives = c.word();
            k.type = c.word();
            k.object = c.word();
            k.handler = c.word();
            k.frame = c.word();
            return k;
        }
        u8 head = c.byte();
        if (head & 1) k.adjectives = c.number();
        if (head & 2) k.type = c.word();
        if (head & 4) k.object = c.number();
        k.handler = c.word();
        u32 continuations = (head >> 4) & 3;
        for (u32 i = 0; i < continuations && i < 2; ++i) k.next[i] = head & 8 ? c.word() : start + c.number();
        return k;
    }

    Cursor try_cursor() const { return Cursor{ image, tries, false }; }
};

struct Frame {
    u64 parent;
    i32 floor;
};

inline Frame frame_of(const Function& f, const Dispatch& d) {
    Frame r{ d.frame, OUTSIDE };
    if (f.compact) {
        if (f.is_catch) r.parent = dwarf::peek<u64>(d.frame + f.parent_slot);
        return r;
    }
    u32 begin = seh::primary(f.image, d.function)->begin;
    Cursor t = f.try_cursor();
    for (u32 i = 0; i < f.try_count && !t.bad; ++i) {
        Try block = f.next_try(t);
        Cursor h{ f.image, block.handlers, false };
        for (u32 k = 0; k < block.count && !h.bad; ++k) {
            Catch c = f.next_catch(h);
            if (c.handler == begin) return Frame{ dwarf::peek<u64>(d.frame + c.frame), block.high };
        }
    }
    return r;
}

inline bool is_cxx(const Record* rec) {
    return rec->code == seh::CODE_CXX && rec->count >= 4 && rec->information[0] >= MAGIC_FIRST && rec->information[0] <= MAGIC_FLAGS;
}

struct Thrown {
    u64 object;
    u64 info;
    Image image;

    explicit Thrown(const Record* rec) : object(rec->information[1]), info(rec->information[2]), image{ rec->information[3], 0 } {
        if (!seh::image_at(info, &image)) info = 0;
    }

    u32 word(u32 offset) const { return info ? dwarf::peek<u32>(info + offset) : 0; }
};

[[noreturn]] inline void corrupt() { detail::stop("the C++ exception tables of a program make no sense", STATUS_INVALID_IMAGE_FORMAT); }

inline void run_action(const Function& f, const Action& a, u64 frame) {
    if (a.kind == Action::None) return;
    u64 code = f.image.base + a.code;
    if (a.code >= f.image.bytes) corrupt();
    if (a.kind == Action::Funclet) pehost_call_cleanup(code, code, frame, 0);
    else if (a.kind == Action::Destroy) pehost_call_cleanup(code, frame + a.object, 0, 0);
    else pehost_call_cleanup(code, dwarf::peek<u64>(frame + a.object), 0, 0);
}

inline void unwind_states(const Function& f, Dispatch* d, u64 frame, i32 from, i32 target) {
    i32 state = from;
    while (state > target) {
        i32 outer = OUTSIDE;
        Action action{};
        if (!f.unwind_entry(state, &outer, &action)) corrupt();
        d->state_known = true;
        d->state = outer;
        run_action(f, action, frame);
        state = outer;
    }
}

inline bool same_type(u64 a, u64 b) {
    if (a == b) return true;
    const char* x = reinterpret_cast<const char*>(a + NAME_AT);
    const char* y = reinterpret_cast<const char*>(b + NAME_AT);
    while (*x && *x == *y) {
        ++x;
        ++y;
    }
    return *x == *y;
}

inline bool catches_all(const Function& f, const Catch& c) { return c.type == 0 || seh::image_read<u8>(f.image, static_cast<u64>(c.type) + NAME_AT) == 0; }

inline bool matches(const Function& f, const Catch& c, const Thrown& t, u64 kind) {
    if (catches_all(f, c)) return true;
    if (!same_type(f.image.base + c.type, t.image.base + dwarf::peek<u32>(kind + 4))) return false;
    u32 kinds = dwarf::peek<u32>(kind);
    u32 thrown = t.word(0);
    if ((kinds & KIND_REFERENCE_ONLY) && !(c.adjectives & TYPE_REFERENCE)) return false;
    return (thrown & (TYPE_CONST | TYPE_VOLATILE | TYPE_UNALIGNED) & ~c.adjectives) == 0;
}

inline u64 adjusted(u64 object, u64 kind) {
    if (object == 0) return 0;
    i32 member = dwarf::peek<i32>(kind + 8);
    i32 table = dwarf::peek<i32>(kind + 12);
    i32 entry = dwarf::peek<i32>(kind + 16);
    u64 at = object + static_cast<u64>(static_cast<i64>(member));
    if (table >= 0) {
        u64 where = object + static_cast<u64>(static_cast<i64>(table));
        u64 offsets = dwarf::peek<u64>(where);
        at += static_cast<u64>(static_cast<i64>(table)) + static_cast<u64>(static_cast<i64>(dwarf::peek<i32>(offsets + static_cast<u64>(static_cast<i64>(entry)))));
    }
    return at;
}

inline void copy_plain(u64 to, u64 from, u32 bytes) {
    u8* a = reinterpret_cast<u8*>(to);
    const u8* b = reinterpret_cast<const u8*>(from);
    for (u32 i = 0; i < bytes; ++i) a[i] = b[i];
}

inline void bind_object(const Function& f, const Catch& c, const Thrown& t, u64 kind, u64 frame) {
    if (c.object == 0 || catches_all(f, c)) return;
    u64 slot = frame + c.object;
    u32 kinds = dwarf::peek<u32>(kind);
    u32 bytes = dwarf::peek<u32>(kind + 20);
    u32 copy = dwarf::peek<u32>(kind + 24);
    if (c.adjectives & TYPE_REFERENCE) {
        u64 at = adjusted(t.object, kind);
        copy_plain(slot, reinterpret_cast<u64>(&at), 8);
    } else if (kinds & KIND_SIMPLE) {
        copy_plain(slot, t.object, bytes);
        if (bytes == 8) {
            u64 at = adjusted(dwarf::peek<u64>(slot), kind);
            copy_plain(slot, reinterpret_cast<u64>(&at), 8);
        }
    } else if (copy == 0) {
        copy_plain(slot, adjusted(t.object, kind), bytes);
    } else {
        pehost_call_cleanup(t.image.base + copy, slot, adjusted(t.object, kind), kinds & KIND_VIRTUAL_BASE ? 1 : 0);
    }
}

inline void destroy(const Record* rec) {
    if (!is_cxx(rec)) return;
    Thrown t(rec);
    u32 code = t.word(4);
    if (t.object && code) pehost_call_cleanup(t.image.base + code, t.object, 0, 0);
}

inline u64 object_of(const Record* rec) { return rec && is_cxx(rec) ? rec->information[1] : 0; }

inline bool keeps(const Record* next, u64 object) {
    if (!next || next->code != seh::STATUS_CONSOLIDATE) return false;
    if (next->information[0] != reinterpret_cast<u64>(&seh::catch_entry)) return true;
    return object_of(reinterpret_cast<const CatchFrame*>(next->information[4])->record) == object;
}

inline void close_catch(CatchFrame& frame, const Record* next) {
    seh::ThreadState& t = seh::thread_state();
    t.catches = frame.below;
    t.current = frame.below ? frame.below->record : nullptr;
    t.current_context = frame.below ? frame.below->context : nullptr;
    if (frame.object == 0 || keeps(next, frame.object)) return;
    for (const CatchFrame* c = frame.below; c; c = c->below) {
        if (c->object == frame.object) return;
    }
    destroy(frame.record);
}

inline void forget_stale(seh::ThreadState& t) {
    u64 here = reinterpret_cast<u64>(__builtin_frame_address(0));
    dwarf::Memory stack = seh::stack_of_thread();
    if (!stack.holds(here, 8)) return;
    while (t.catches && reinterpret_cast<u64>(t.catches) < here) t.catches = t.catches->below;
}

[[noreturn]] inline void enter_catch(const Function& f, Dispatch* d, const Try& block, const Catch& c, u64 parent, Record* rec, Context* context) {
    i32 outer = OUTSIDE;
    Action action{};
    if (!f.unwind_entry(block.low, &outer, &action)) corrupt();
    CatchFrame frame{ nullptr, rec, context, object_of(rec), outer, false };
    Record jump{};
    jump.code = seh::STATUS_CONSOLIDATE;
    jump.flags = seh::NONCONTINUABLE;
    jump.address = d->pc;
    jump.count = 10;
    jump.information[0] = reinterpret_cast<u64>(&seh::catch_entry);
    jump.information[1] = parent;
    jump.information[2] = f.image.base + c.handler;
    jump.information[3] = static_cast<u64>(static_cast<i64>(block.low));
    jump.information[4] = reinterpret_cast<u64>(&frame);
    jump.information[5] = c.next[0] ? f.image.base + c.next[0] : 0;
    jump.information[6] = c.next[1] ? f.image.base + c.next[1] : 0;
    jump.information[7] = f.image.base;
    RtlUnwindExEntry(d->frame, d->pc, &jump, 0, d->context, d->history);
    for (;;) asm volatile("ud2");
}

inline void search(const Function& f, Dispatch* d, Record* rec, Context* context) {
    if (f.try_count == 0 && !(f.flags & NO_EXCEPT)) return;
    i32 state = d->state_known ? d->state : f.state_at(d->pc);
    Frame frame = frame_of(f, *d);
    u64 parent = frame.parent;
    bool cxx = is_cxx(rec);
    Thrown thrown(rec);
    u64 kinds = cxx && thrown.info ? thrown.word(12) : 0;
    u32 kind_count = kinds ? dwarf::peek<u32>(thrown.image.base + kinds) : 0;
    bool translated = cxx;
    Cursor t = f.try_cursor();
    for (u32 i = 0; i < f.try_count; ++i) {
        Try block = f.next_try(t);
        if (t.bad) corrupt();
        if (state < block.low || state > block.high || block.low <= frame.floor) continue;
        if (!translated) {
            translated = true;
            seh::Pointers p{ rec, context };
            void* translator = seh::thread_state().translator;
            if (translator) reinterpret_cast<void(PEHOST_CDECL*)(u32, seh::Pointers*)>(translator)(rec->code, &p);
        }
        Cursor h{ f.image, block.handlers, false };
        for (u32 k = 0; k < block.count; ++k) {
            Catch c = f.next_catch(h);
            if (h.bad || c.handler == 0 || c.handler >= f.image.bytes) corrupt();
            if (!cxx) {
                if (!catches_all(f, c) || (c.adjectives & TYPE_ONLY_CXX)) continue;
                enter_catch(f, d, block, c, parent, rec, context);
            }
            for (u32 n = 0; n < kind_count; ++n) {
                u64 kind = thrown.image.base + dwarf::peek<u32>(thrown.image.base + kinds + 4 + 4ull * n);
                if (!matches(f, c, thrown, kind)) continue;
                bind_object(f, c, thrown, kind, parent);
                enter_catch(f, d, block, c, parent, rec, context);
            }
        }
    }
    if (cxx && (f.flags & NO_EXCEPT)) seh::terminate_program();
}

inline u32 frame_handler(Record* rec, Context* context, Dispatch* d, bool compact) {
    Function f = Function::open(*d, compact);
    if (f.bad) corrupt();
    if (rec->code != seh::CODE_CXX && rec->code != seh::STATUS_CONSOLIDATE && rec->code != seh::STATUS_LONGJUMP && (f.flags & SYNCHRONOUS_ONLY)) return seh::CONTINUE_SEARCH;
    if (!(rec->flags & seh::ANY_UNWIND)) {
        search(f, d, rec, context);
        return seh::CONTINUE_SEARCH;
    }
    if (f.unwind_count == 0) return seh::CONTINUE_SEARCH;
    Frame frame = frame_of(f, *d);
    i32 state = d->state_known ? d->state : f.state_at(d->pc);
    i32 target = frame.floor;
    if (rec->flags & seh::TARGET_UNWIND) {
        if (rec->code == seh::STATUS_CONSOLIDATE && rec->information[0] == reinterpret_cast<u64>(&seh::catch_entry)) {
            target = static_cast<i32>(rec->information[3]);
        } else if (rec->code == seh::STATUS_LONGJUMP) {
            target = f.state_at(d->target);
        }
    }
    unwind_states(f, d, frame.parent, state, target);
    return seh::CONTINUE_SEARCH;
}

}

namespace pehost::seh {

inline void leave_catch(CatchFrame& frame, const Record* next) { cxx::close_catch(frame, next); }

inline u64 catch_block(Record* rec) {
    CatchFrame* frame = reinterpret_cast<CatchFrame*>(rec->information[4]);
    ThreadState& t = thread_state();
    cxx::forget_stale(t);
    frame->below = t.catches;
    t.catches = frame;
    t.current = frame->record;
    t.current_context = frame->context;
    if (t.processing > 0 && cxx::is_cxx(frame->record)) --t.processing;
    u64 handler = rec->information[2];
    u64 next = reinterpret_cast<u64(PEHOST_WINAPI*)(u64, u64)>(handler)(handler, rec->information[1]);
    if (rec->information[5]) next = next == 0 ? rec->information[5] : rec->information[6];
    cxx::close_catch(*frame, nullptr);
    if (next == 0) cxx::corrupt();
    return next;
}

}

extern "C" PEHOST_WINAPI __attribute__((used)) inline void pehost_throw(pehost::seh::Context* c, u64 object, u64 info) {
    using namespace pehost;
    seh::ThreadState& t = seh::thread_state();
    seh::Record rec{};
    rec.address = c->rip;
    if (object == 0 && info == 0) {
        cxx::forget_stale(t);
        if (!t.catches) seh::terminate_program();
        const seh::Record* old = t.catches->record;
        rec.code = old->code;
        rec.count = old->count;
        for (u32 i = 0; i < seh::PARAMETERS; ++i) rec.information[i] = old->information[i];
    } else {
        seh::Image image{};
        seh::image_at(info, &image);
        rec.code = seh::CODE_CXX;
        rec.count = 4;
        rec.information[0] = cxx::MAGIC_FIRST;
        rec.information[1] = object;
        rec.information[2] = info;
        rec.information[3] = image.base;
    }
    rec.flags = seh::NONCONTINUABLE;
    seh::dispatch_or_stop(&rec, c);
}

#define PEHOST_CXX_FRAME reinterpret_cast<void*>(&vcrt::__CxxFrameHandler3)

namespace pehost::vcrt {

PEHOST_CDECL inline u32 __CxxFrameHandler3(seh::Record* rec, uptr, seh::Context* c, seh::Dispatch* d) { return cxx::frame_handler(rec, c, d, false); }

PEHOST_CDECL inline u32 __CxxFrameHandler4(seh::Record* rec, u64, seh::Context* c, seh::Dispatch* d) { return cxx::frame_handler(rec, c, d, true); }

}

namespace pehost::msvcrt {

struct Scope {
    u32 begin;
    u32 end;
    u32 handler;
    u32 target;
};

PEHOST_CDECL inline u32 __C_specific_handler(seh::Record* rec, u64 frame, seh::Context* c, seh::Dispatch* d) {
    u64 rva = d->pc - d->image;
    u32 count = dwarf::peek<u32>(reinterpret_cast<u64>(d->data));
    auto scope = [&](u32 i) { return dwarf::peek<Scope>(reinterpret_cast<u64>(d->data) + 4 + sizeof(Scope) * static_cast<u64>(i)); };
    if (!(rec->flags & seh::ANY_UNWIND)) {
        seh::Pointers p{ rec, c };
        for (u32 i = d->scope; i < count; ++i) {
            Scope s = scope(i);
            if (rva < s.begin || rva >= s.end || s.target == 0) continue;
            i32 answer = 1;
            if (s.handler != 1) answer = reinterpret_cast<i32(PEHOST_CDECL*)(seh::Pointers*, u64)>(d->image + s.handler)(&p, frame);
            if (answer < 0) return seh::CONTINUE_EXECUTION;
            if (answer == 0) continue;
            if (cxx::is_cxx(rec)) {
                seh::ThreadState& t = seh::thread_state();
                if (t.processing > 0) --t.processing;
                bool held = false;
                for (const seh::CatchFrame* k = t.catches; k; k = k->below) held = held || k->object == cxx::object_of(rec);
                if (!held) cxx::destroy(rec);
            }
            RtlUnwindExEntry(frame, d->image + s.target, rec, rec->code, d->context, d->history);
        }
        return seh::CONTINUE_SEARCH;
    }
    u64 target = d->target - d->image;
    for (u32 i = d->scope; i < count; ++i) {
        Scope s = scope(i);
        if (rva < s.begin || rva >= s.end) continue;
        if ((rec->flags & seh::TARGET_UNWIND) && target >= s.begin && target < s.end) break;
        if (s.target != 0) {
            if ((rec->flags & seh::TARGET_UNWIND) && target == s.target) break;
            continue;
        }
        d->scope = i + 1;
        reinterpret_cast<void(PEHOST_CDECL*)(u8, u64)>(d->image + s.handler)(1, frame);
    }
    return seh::CONTINUE_SEARCH;
}

PEHOST_CDECL inline void longjmp(seh::JumpBuffer* buffer, i32 value) {
    u64 answer = value ? static_cast<u32>(value) : 1;
    if (buffer->frame == 0) {
        seh::drop_locks();
        seh::resume_jump(*buffer, answer);
    }
    seh::Record rec{};
    rec.code = seh::STATUS_LONGJUMP;
    rec.count = 1;
    rec.information[0] = reinterpret_cast<u64>(buffer);
    RtlUnwindExEntry(buffer->frame, buffer->rip, &rec, answer, nullptr, nullptr);
}

}
#endif
