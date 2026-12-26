#pragma once
#include "dyld.hpp"

namespace mach {

struct ForkWatch {
    void (*before)();
    void (*in_parent)();
    void (*in_child)();
    ForkWatch* older;
    ForkWatch* newer;
};

inline constinit Lock g_watch_lock{};
inline constinit ForkWatch* g_newest_watch = nullptr;
inline constinit ForkWatch* g_oldest_watch = nullptr;

inline i32 pthread_atfork(void (*before)(), void (*in_parent)(), void (*in_child)()) {
    ForkWatch* w = static_cast<ForkWatch*>(malloc(sizeof(ForkWatch)));
    if (!w) return ENOMEM;
    Guard guard(g_watch_lock);
    *w = { before, in_parent, in_child, g_newest_watch, nullptr };
    if (g_newest_watch) g_newest_watch->newer = w;
    else g_oldest_watch = w;
    g_newest_watch = w;
    return 0;
}

class Quiet {
public:
    Quiet() {
        const u64 all = ~0ull;
        lx::call(lx::SIGPROCMASK, 0, lx::at(&all), lx::at(&mask_), 8);
        for (Lock* l : SMALL) l->take();
        g_streams_lock.take();
        for (File* f = g_streams; f; f = f->extra->next) flockfile(f);
        memory::g_heap.lock.take();
    }
    ~Quiet() {
        memory::g_heap.lock.give();
        for (File* f = g_streams; f; f = f->extra->next) funlockfile(f);
        g_streams_lock.give();
        for (Lock* l : SMALL) l->give();
        lx::call(lx::SIGPROCMASK, 2, lx::at(&mask_), 0, 8);
    }
    Quiet(const Quiet&) = delete;
    Quiet& operator=(const Quiet&) = delete;

    static void be_alone() {
        Thread* t = self();
        t->id = static_cast<u32>(lx::call(lx::GETTID));
        for (File* f = g_streams; f; f = f->extra->next) f->extra->owner = t->id;
        t->next = nullptr;
        g_threads = t;
        g_thread_count = 1;
        dyld::g_lock_owner = t->id;
        if (t != &g_main_thread) g_main_thread.alive = 0;
    }

private:
    dyld::Turn turn_;
    static constexpr Lock* SMALL[] = { &g_watch_lock, &g_endings_lock, &g_environ_lock, &g_additive_lock, &g_actions_lock, &g_queue_lock, &g_threads_lock, &g_keys_lock };
    u64 mask_ = 0;
};

inline i32 fork() {
    for (ForkWatch* w = g_newest_watch; w; w = w->older)
        if (w->before) w->before();
    i64 r = 0;
    {
        Quiet quiet;
        r = lx::call(lx::CLONE, 17);
        if (r == 0) Quiet::be_alone();
    }
    for (ForkWatch* w = g_oldest_watch; w; w = w->newer)
        if (void (*run)() = r == 0 ? w->in_child : w->in_parent) run();
    return static_cast<i32>(checked(r));
}

}
