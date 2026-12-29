#pragma once
#include "akpanels.hpp"

namespace mach::oc {

inline void end_thread(Thread* t) {
    empty_pool(t);
    if (Loop* l = static_cast<Loop*>(t->loop)) {
        if (l->bell > 0) lx::call(lx::CLOSE, static_cast<u32>(l->bell));
        for (Timer* timer : l->timers) release(timer);
        l->timers.drop();
        l->jobs.drop();
        l->watches.drop();
        free(l);
    }
    if (List<Context*>* left = static_cast<List<Context*>*>(t->canvases)) {
        for (Context* g : *left) release(g);
        left->drop();
        free(left);
    }
    free(t->thrown);
    t->loop = t->thrown = t->canvases = t->canvas = nullptr;
}

namespace api {

inline void ns_log(Str* f, ...) {
    VaList args;
    __builtin_va_start(args, f);
    PoolGuard pool;
    write_log(later(format_list(f, args)));
    __builtin_va_end(args);
}
inline void ns_logv(Str* f, VaList args) {
    PoolGuard pool;
    write_log(later(format_list(f, args)));
}
inline id ns_string_from_class(Class c) { return c ? text(info_of(c)->name) : nullptr; }
inline Class ns_class_from_string(Str* s) { return class_named(bytes_of(s)); }
inline id ns_string_from_selector(SEL s) { return s ? text(s) : nullptr; }
inline SEL ns_selector_from_string(Str* s) { return s ? name_of(bytes_of(s)) : nullptr; }
inline Handler ns_get_uncaught() { return g_uncaught; }
inline void ns_set_uncaught(Handler h) { g_uncaught = h; }

}

}
