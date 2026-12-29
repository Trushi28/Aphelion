#pragma once
#include "nsvalues.hpp"
#include "unwind.hpp"

namespace mach::oc {

using unwind::Flight;

struct CatchKind {
    const void* table;
    const char* name;
    Class of;
};
inline constinit const void* g_catch_table[4] = {};
inline constinit CatchKind g_catch_any{ &g_catch_table[2], "id", nullptr };
inline constinit CatchKind g_catch_exception{ &g_catch_table[2], "NSException", &NSException.plain };

/// An exception on its way: who throws it is held until the last `@catch` is through with it.
struct Thrown {
    Flight flight;
    id object;
    CatchKind* kind;
    Thrown* below;
    i32 users;
    bool again;
    u64 pad;
};
constexpr u64 OBJC_KIND = 0x4F424A4353594D00ull;

struct ThrowBooks {
    Thrown* caught;
};
inline ThrowBooks& throw_books() {
    Thread* t = self();
    if (!t->thrown) t->thrown = calloc(1, sizeof(ThrowBooks));
    return *static_cast<ThrowBooks*>(t->thrown);
}

using Handler = void (*)(id);
inline constinit Handler g_uncaught = nullptr;

inline void write_log(const Str* line) {
    Timespec now{};
    clock_gettime(0, &now);
    Tm t{};
    localtime_r(&now.sec, &t);
    char head[200];
    const i32 n = snprintf(head, sizeof(head), "%04d-%02d-%02d %02d:%02d:%02d.%03d %s[%d:%u] ", t.year + 1900, t.mon + 1, t.mday, t.hour, t.min, t.sec, static_cast<i32>(now.nsec / 1000000), g_program_name, getpid(), self()->id);
    const char* s = bytes_of(line);
    const u64 bytes = strlen(s);
    Iovec part[3] = { { head, static_cast<u64>(n) }, { const_cast<char*>(s), bytes }, { const_cast<char*>("\n"), 1 } };
    writev(2, part, bytes && s[bytes - 1] == '\n' ? 2 : 3);
}

[[noreturn]] inline void end_with(id o) {
    const Handler h = g_uncaught;
    g_uncaught = nullptr;
    if (h && is_a(o, NSException)) h(o);
    if (is_a(o, NSException)) {
        const Exception* e = static_cast<Exception*>(o);
        write_log(text_of("*** Terminating app due to uncaught exception '%s', reason: '%s'", bytes_of(e->name), e->reason ? bytes_of(e->reason) : "(null)"));
    } else write_log(text_of("*** Terminating app due to uncaught exception of class '%s'", class_name(o)));
    abort();
}

[[noreturn]] inline void throw_object(id o) {
    Thrown* t = static_cast<Thrown*>(calloc(1, sizeof(Thrown)));
    if (!t) List<u8>::refuse_memory();
    t->flight.kind = OBJC_KIND;
    t->object = o;
    (void)mach_unwind_raise(&t->flight);
    end_with(o);
}
inline void objc_exception_throw(id o) { throw_object(retain(o)); }

inline void forget_thrown(Thrown* t) {
    release(t->object);
    free(t);
}
inline id objc_begin_catch(Flight* f) {
    if (f->kind != OBJC_KIND) return nullptr;
    Thrown* t = reinterpret_cast<Thrown*>(f);
    ThrowBooks& b = throw_books();
    t->again = false;
    if (!t->users++) {
        t->below = b.caught;
        b.caught = t;
    }
    return t->object;
}
inline void objc_end_catch() {
    ThrowBooks& b = throw_books();
    Thrown* t = b.caught;
    if (!t || --t->users) return;
    b.caught = t->below;
    if (!t->again) forget_thrown(t);
}
inline void objc_exception_rethrow() {
    Thrown* t = throw_books().caught;
    if (!t) abort();
    t->again = true;
    (void)mach_unwind_again(&t->flight);
    end_with(t->object);
}
inline void objc_terminate() {
    const Thrown* t = throw_books().caught;
    if (t) end_with(t->object);
    abort();
}

inline i32 personality(i32 version, i32 actions, u64 kind, Flight* f, unwind::Context* c) {
    if (version != 1) return unwind::FATAL_1;
    const id o = kind == OBJC_KIND ? reinterpret_cast<Thrown*>(f)->object : nullptr;
    return unwind::judge(actions, f, c, [&](u64 at) {
        const CatchKind* k = reinterpret_cast<const CatchKind*>(at);
        return !k || (o && (k == &g_catch_any || (k->of && is_a(o->isa, k->of))));
    });
}

/// Runs something that may throw, and gives back what it threw.
template <class F>
id guarded(F run) {
    void* f = mach_try([](void* with) { (*static_cast<F*>(with))(); }, &run);
    if (!f) return nullptr;
    Flight* flight = static_cast<Flight*>(f);
    if (flight->kind != OBJC_KIND) return new_exception(text("ForeignException"), text("an exception from another language"), nullptr);
    Thrown* t = static_cast<Thrown*>(f);
    const id o = t->object;
    free(t);
    return o;
}

}
