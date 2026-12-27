#pragma once

namespace pehost::seh {

struct CatchFrame {
    CatchFrame* below;
    Record* record;
    Context* context;
    uptr object;
    uptr* stack_slot;
    uptr stack;
};

struct ThreadState {
    Record* current;
    Context* current_context;
    CatchFrame* catches;
    i32 processing;
    u32 filtering;
    void* translator;
};

inline ThreadState g_threads[sync::MAX_SLOTS];

inline ThreadState& thread_state() {
    u64 index = detail::current_teb()->host_slot;
    return g_threads[index < sync::MAX_SLOTS ? index : 0];
}

inline void reset_thread(u32 slot) { g_threads[slot] = ThreadState{}; }

inline dwarf::Memory stack_of_thread() {
    const Teb* t = detail::current_teb();
    return dwarf::Memory{ t->stack_limit, t->stack_base };
}

enum class Mark : u32 { Handler, Unwinder, Cleanup, Catch };

struct Guard {
    Link link;
    Mark mark;
    uptr frame;
    CatchFrame* held;

    Guard(Mark m, uptr f, CatchFrame* c = nullptr);
    ~Guard() { set_chain(link.next); }
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;
};

PEHOST_CDECL inline u32 guard_mark(Record*, uptr, Context*, Dispatch*) { return CONTINUE_SEARCH; }

inline Guard::Guard(Mark m, uptr f, CatchFrame* c) : link{ chain(), reinterpret_cast<uptr>(&guard_mark) }, mark(m), frame(f), held(c) {
    set_chain(reinterpret_cast<uptr>(&link));
}

inline const Guard* guard_at(uptr node) {
    const Link* l = reinterpret_cast<const Link*>(node);
    return l->handler == reinterpret_cast<uptr>(&guard_mark) ? reinterpret_cast<const Guard*>(node) : nullptr;
}

inline void close_catch(CatchFrame& frame, const Record* next);
[[noreturn]] inline void terminate_program();
inline void dispatch_or_stop(Record* rec, Context* c);

namespace detail = pehost::detail;

inline bool link_ok(uptr node, const dwarf::Memory& stack) { return (node & 3) == 0 && stack.holds(node, sizeof(Link)); }

inline u32 ask_handler(Record* rec, uptr node, Context* c, Mark mark) {
    Dispatch d{ node };
    Guard guard(mark, node);
    return pehost_invoke_handler(rec, node, c, &d, reinterpret_cast<const Link*>(node)->handler);
}

[[noreturn]] inline void resume(Context& c) {
    c.eflags = static_cast<u32>(trapabi::clean_flags(c.eflags));
    if ((c.flags & HAS_FLOATING) == HAS_FLOATING) {
        alignas(16) u8 state[512];
        for (u32 i = 0; i < sizeof(state); ++i) state[i] = c.floating[i];
        for (u32 i = 0; i < 2; ++i) {
            state[i] = static_cast<u8>(c.float_words[0] >> (8 * i));
            state[2 + i] = static_cast<u8>(c.float_words[1] >> (8 * i));
            state[26 + i] = 0;
        }
        asm volatile("fxrstor (%0)" : : "r"(state) : "memory");
    }
    pehost_restore(&c);
}

}
