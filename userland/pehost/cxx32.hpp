#pragma once
#include "seh.hpp"

namespace pehost::cxx {

using seh::CatchFrame;
using seh::Context;
using seh::Guard;
using seh::Mark;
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

struct Unwind {
    i32 outer;
    uptr action;
};

struct Type {
    uptr table;
    uptr spare;
    char name[1];
};

struct Catch {
    u32 adjectives;
    const Type* type;
    i32 object;
    uptr handler;
};

struct Try {
    i32 low, high, last;
    u32 count;
    const Catch* handlers;
};

struct Function {
    u32 magic;
    i32 states;
    const Unwind* unwind;
    u32 try_count;
    const Try* tries;
    u32 ip_count;
    uptr ip_map;
    uptr allowed;
    u32 flags;
};

struct Kind {
    u32 properties;
    const Type* type;
    i32 member, table, entry;
    u32 bytes;
    uptr copy;
};

struct Kinds {
    u32 count;
    const Kind* items[1];
};

struct Info {
    u32 attributes;
    uptr destroy;
    uptr forward;
    const Kinds* kinds;
};

struct Frame {
    seh::Link link;
    i32 state;
    u32 base;
};

[[noreturn]] inline void corrupt() { detail::stop("the C++ exception tables of a program make no sense", STATUS_INVALID_IMAGE_FORMAT); }

inline uptr base_of(const Frame* frame) { return reinterpret_cast<uptr>(&frame->base); }

inline bool is_cxx(const Record* rec) {
    return rec->code == seh::CODE_CXX && rec->count >= 3 && rec->information[0] >= MAGIC_FIRST && rec->information[0] <= MAGIC_FLAGS;
}

inline uptr object_of(const Record* rec) { return rec && is_cxx(rec) ? rec->information[1] : 0; }

inline const Info* info_of(const Record* rec) { return reinterpret_cast<const Info*>(rec->information[2]); }

inline u32 flags_of(const Function* f) { return f->magic >= MAGIC_FLAGS ? f->flags : 0; }

inline void unwind_states(const Function* f, Frame* frame, i32 target) {
    while (frame->state > target) {
        if (frame->state >= f->states) corrupt();
        const Unwind u = f->unwind[frame->state];
        if (u.outer >= frame->state) corrupt();
        frame->state = u.outer;
        if (u.action == 0) continue;
        Guard guard(Mark::Cleanup, reinterpret_cast<uptr>(frame));
        pehost_call_inside(u.action, base_of(frame));
    }
}

inline bool same_type(const Type* a, const Type* b) {
    if (a == b) return true;
    const char* x = a->name;
    const char* y = b->name;
    while (*x && *x == *y) {
        ++x;
        ++y;
    }
    return *x == *y;
}

inline bool catches_all(const Catch& c) { return c.type == nullptr || c.type->name[0] == 0; }

inline bool matches(const Catch& c, const Info* thrown, const Kind* kind) {
    if (catches_all(c)) return true;
    if (!same_type(c.type, kind->type)) return false;
    if ((kind->properties & KIND_REFERENCE_ONLY) && !(c.adjectives & TYPE_REFERENCE)) return false;
    return (thrown->attributes & (TYPE_CONST | TYPE_VOLATILE | TYPE_UNALIGNED) & ~c.adjectives) == 0;
}

inline uptr adjusted(uptr object, const Kind* kind) {
    if (object == 0) return 0;
    uptr at = object + static_cast<uptr>(kind->member);
    if (kind->table >= 0) {
        const uptr offsets = *reinterpret_cast<const uptr*>(object + static_cast<uptr>(kind->table));
        at += static_cast<uptr>(kind->table) + *reinterpret_cast<const uptr*>(offsets + static_cast<uptr>(kind->entry));
    }
    return at;
}

inline void copy_plain(uptr to, uptr from, u32 bytes) {
    u8* a = reinterpret_cast<u8*>(to);
    const u8* b = reinterpret_cast<const u8*>(from);
    for (u32 i = 0; i < bytes; ++i) a[i] = b[i];
}

inline void bind_object(const Catch& c, uptr object, const Kind* kind, const Frame* frame) {
    if (c.object == 0 || catches_all(c)) return;
    const uptr slot = base_of(frame) + static_cast<uptr>(c.object);
    if (c.adjectives & TYPE_REFERENCE) {
        *reinterpret_cast<uptr*>(slot) = adjusted(object, kind);
    } else if (kind->properties & KIND_SIMPLE) {
        copy_plain(slot, object, kind->bytes);
        if (kind->bytes == sizeof(uptr)) *reinterpret_cast<uptr*>(slot) = adjusted(*reinterpret_cast<const uptr*>(slot), kind);
    } else if (kind->copy == 0) {
        copy_plain(slot, adjusted(object, kind), kind->bytes);
    } else {
        Guard guard(Mark::Cleanup, reinterpret_cast<uptr>(frame));
        pehost_call_member(kind->copy, slot, adjusted(object, kind), kind->properties & KIND_VIRTUAL_BASE ? 1 : 0);
    }
}

inline void destroy(const Record* rec) {
    if (!is_cxx(rec) || !info_of(rec)) return;
    if (rec->information[1] == 0 || info_of(rec)->destroy == 0) return;
    Guard guard(Mark::Cleanup, 0);
    pehost_call_member(info_of(rec)->destroy, rec->information[1], 0, 0);
}

inline void forget_stale(seh::ThreadState& t) {
    const uptr here = reinterpret_cast<uptr>(__builtin_frame_address(0));
    if (!seh::stack_of_thread().holds(here, 8)) return;
    while (t.catches && reinterpret_cast<uptr>(t.catches) < here) t.catches = t.catches->below;
}

[[noreturn]] inline void enter_catch(const Function* f, Frame* frame, const Try& block, const Catch& c, Record* rec, Context* context) {
    seh::unwind_chain(reinterpret_cast<uptr>(frame), rec, context);
    unwind_states(f, frame, block.low);
    frame->state = block.high + 1;
    uptr next;
    {
        seh::ThreadState& t = seh::thread_state();
        forget_stale(t);
        uptr* const slot = reinterpret_cast<uptr*>(frame) - 1;
        CatchFrame held{ t.catches, rec, context, object_of(rec), slot, *slot };
        t.catches = &held;
        t.current = rec;
        t.current_context = context;
        if (t.processing > 0 && is_cxx(rec)) --t.processing;
        {
            Guard guard(Mark::Catch, reinterpret_cast<uptr>(frame), &held);
            next = pehost_call_inside(c.handler, base_of(frame));
        }
        seh::close_catch(held, nullptr);
    }
    if (next == 0) corrupt();
    seh::set_chain(reinterpret_cast<uptr>(frame));
    pehost_jump_inside(next, base_of(frame), *reinterpret_cast<const uptr*>(reinterpret_cast<uptr>(frame) - 4));
}

inline void search(const Function* f, Frame* frame, Record* rec, Context* context) {
    const bool cxx = is_cxx(rec);
    const Info* thrown = cxx ? info_of(rec) : nullptr;
    const Kinds* kinds = thrown ? thrown->kinds : nullptr;
    const i32 state = frame->state;
    bool translated = cxx;
    for (u32 i = 0; i < f->try_count; ++i) {
        const Try& block = f->tries[i];
        if (state < block.low || state > block.high) continue;
        if (!translated) {
            translated = true;
            seh::Pointers p{ rec, context };
            void* translator = seh::thread_state().translator;
            if (translator) reinterpret_cast<void(PEHOST_CDECL*)(u32, seh::Pointers*)>(translator)(rec->code, &p);
        }
        for (u32 k = 0; k < block.count; ++k) {
            const Catch& c = block.handlers[k];
            if (c.handler == 0) corrupt();
            if (!cxx) {
                if (!catches_all(c) || (c.adjectives & TYPE_ONLY_CXX)) continue;
                enter_catch(f, frame, block, c, rec, context);
            }
            for (u32 n = 0; kinds && n < kinds->count; ++n) {
                if (!matches(c, thrown, kinds->items[n])) continue;
                bind_object(c, rec->information[1], kinds->items[n], frame);
                enter_catch(f, frame, block, c, rec, context);
            }
        }
    }
    if (cxx && (flags_of(f) & NO_EXCEPT)) seh::terminate_program();
}

}

namespace pehost::seh {

inline void close_catch(CatchFrame& frame, const Record* next) {
    ThreadState& t = thread_state();
    t.catches = frame.below;
    *frame.stack_slot = frame.stack;
    t.current = frame.below ? frame.below->record : nullptr;
    t.current_context = frame.below ? frame.below->context : nullptr;
    if (frame.object == 0 || cxx::object_of(next) == frame.object) return;
    for (const CatchFrame* c = frame.below; c; c = c->below) {
        if (c->object == frame.object) return;
    }
    cxx::destroy(frame.record);
}

inline void forget_cxx(Record* rec) {
    if (!cxx::is_cxx(rec)) return;
    ThreadState& t = thread_state();
    if (t.processing > 0) --t.processing;
    for (const CatchFrame* c = t.catches; c; c = c->below) {
        if (c->object == cxx::object_of(rec)) return;
    }
    cxx::destroy(rec);
}

}

extern "C" {

__attribute__((used)) inline u32 pehost_cxx_frame(const pehost::cxx::Function* f, pehost::seh::Record* rec, pehost::cxx::Frame* frame, pehost::seh::Context* c, void*) {
    using namespace pehost;
    if ((f->magic & 0x1FFFFFFF) < cxx::MAGIC_FIRST || (f->magic & 0x1FFFFFFF) > cxx::MAGIC_FLAGS) cxx::corrupt();
    if (rec->code != seh::CODE_CXX && rec->code != seh::STATUS_LONGJUMP && (cxx::flags_of(f) & cxx::SYNCHRONOUS_ONLY)) return seh::CONTINUE_SEARCH;
    if (rec->flags & seh::ANY_UNWIND) cxx::unwind_states(f, frame, cxx::OUTSIDE);
    else cxx::search(f, frame, rec, c);
    return seh::CONTINUE_SEARCH;
}

__attribute__((used, noreturn)) inline void pehost_throw(pehost::seh::Context* c, const uptr* args) {
    using namespace pehost;
    c->esp += 8;
    seh::ThreadState& t = seh::thread_state();
    seh::Record rec{};
    rec.address = c->rip;
    if (args[0] == 0 && args[1] == 0) {
        cxx::forget_stale(t);
        if (!t.catches) seh::terminate_program();
        const seh::Record* old = t.catches->record;
        rec.code = old->code;
        rec.count = old->count;
        for (u32 i = 0; i < seh::PARAMETERS; ++i) rec.information[i] = old->information[i];
    } else {
        rec.code = seh::CODE_CXX;
        rec.count = 3;
        rec.information[0] = cxx::MAGIC_FIRST;
        rec.information[1] = args[0];
        rec.information[2] = args[1];
    }
    rec.flags = seh::NONCONTINUABLE;
    seh::dispatch_or_stop(&rec, c);
    seh::terminate_program();
}

}

#define PEHOST_CXX_FRAME reinterpret_cast<void*>(&CxxFrameHandlerEntry)
#define PEHOST_FRAME(dll, name) { dll, #name, reinterpret_cast<void*>(&msvcrt::name) }
#define PEHOST_FRAMES(dll)                                                                                                                       \
    PEHOST_FRAME(dll, _except_handler3), PEHOST_FRAME(dll, _except_handler4_common), PEHOST_FRAME(dll, _global_unwind2),                         \
        PEHOST_FRAME(dll, _local_unwind2), PEHOST_FRAME(dll, _local_unwind4), PEHOST_FRAME(dll, _seh_longjmp_unwind),                            \
        PEHOST_FRAME(dll, _seh_longjmp_unwind4), PEHOST_FRAME(dll, __CxxLongjmpUnwind), { dll, "_setjmp3", reinterpret_cast<void*>(&SetJump3Entry) }

namespace pehost::msvcrt {

PEHOST_WINAPI inline void __CxxLongjmpUnwind(const seh::JumpBuffer* b) {
    cxx::unwind_states(reinterpret_cast<const cxx::Function*>(b->data[0]), reinterpret_cast<cxx::Frame*>(b->chain), b->level);
}

}
