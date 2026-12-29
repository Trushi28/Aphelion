#pragma once
#include "signals.hpp"

extern "C" long mach_clone(u64 flags, void* stack, volatile u32* parent, volatile u32* child, void* thread, void (*entry)(void*));
extern "C" [[noreturn]] void mach_leave(void* map, u64 bytes);

namespace mach {

[[noreturn]] void exit(i32 status);

constexpr i64 SIG_THREAD = 0x54485244, SIG_THREAD_ATTR = 0x54485244, SIG_MUTEX = 0x4D555458, SIG_MUTEX_START = 0x32AAABA7, SIG_MUTEX_ERRORS = 0x32AAABA1, SIG_MUTEX_RECURSIVE = 0x32AAABA2, SIG_MUTEX_FAIR = 0x32AAABA3,
              SIG_MUTEX_ATTR = 0x4D545841, SIG_COND = 0x434F4E44, SIG_COND_START = 0x3CB0B1BB, SIG_COND_ATTR = 0x434E4441, SIG_ONCE_START = 0x30B1BCBA, SIG_ONCE = 0x4F4E4345,
              SIG_RWLOCK = 0x52574C4B, SIG_RWLOCK_START = 0x2DA8B3B4, SIG_RWLOCK_ATTR = 0x52574C41;
constexpr u64 THREAD_STACK = 512 * 1024;
constexpr u64 LEAST_STACK = 16 * 1024;
constexpr i32 JOINABLE = 1, DETACHED = 2;
constexpr u32 LEFT = 1, ENDED = 2;
constexpr u32 LOCAL_IMAGES = 64;

struct Cleanup {
    void (*routine)(void*);
    void* argument;
    Cleanup* next;
};

struct ThreadAttr {
    i64 sig;
    u64 stack;
    void* stack_at;
    u64 guard;
    i32 state;
    i32 policy;
    i32 priority;
    i32 inherit;
    u8 rest[16];
};
static_assert(sizeof(ThreadAttr) == 64);

struct LocalImage {
    const void* start;
    u64 bytes;
    u64 whole;
    u32 align;
};

inline constinit Thread g_main_thread{};
inline constinit Lock g_threads_lock{};
inline constinit Thread* g_threads = nullptr;
inline constinit volatile u32 g_thread_count = 1;
inline constinit Lock g_keys_lock{};
inline constinit bool g_key_used[KEYS] = {};
inline constinit void (*g_key_end[KEYS])(void*) = {};
inline constinit LocalImage g_local_image[LOCAL_IMAGES] = {};
inline constinit volatile u32 g_local_images = 0;

static_assert(__builtin_offsetof(Thread, cleanup) == 8 && __builtin_offsetof(Thread, slot) == 16);

struct LocalEnd {
    void (*run)(void*);
    void* object;
    LocalEnd* next;
};
constexpr u32 LOCAL_ENDS = 9;

inline void bind_thread(Thread* t) {
    t->sig = SIG_THREAD;
    t->slot[0] = t;
    t->slot[1] = &t->error;
    lx::call(lx::ARCH_PRCTL, 0x1001, lx::at(t->slot));
}

inline void start_main_thread(u64 stack_top) {
    Thread* t = &g_main_thread;
    bind_thread(t);
    t->id = static_cast<u32>(lx::call(lx::GETTID));
    t->alive = 1;
    t->stack_top = stack_top;
    t->stack_low = stack_top - (8ull << 20);
    g_threads = t;
}

inline void* local_address(u64 image, u64 offset) {
    Thread* t = self();
    if (!t->local[image]) {
        const LocalImage& l = g_local_image[image];
        u32 saved = static_cast<u32>(t->error);
        u8* made = static_cast<u8*>(memory::aligned(most<u64>(l.align, 16), l.whole));
        if (!made) {
            say("no memory for thread-local variables\n");
            abort();
        }
        memcpy(made, l.start, l.bytes);
        memset(made + l.bytes, 0, l.whole - l.bytes);
        t->error = static_cast<i32>(saved);
        t->local[image] = made;
    }
    return static_cast<u8*>(t->local[image]) + offset;
}

inline i32 at_thread_end(void (*run)(void*), void* object, void*) {
    LocalEnd* e = static_cast<LocalEnd*>(malloc(sizeof(LocalEnd)));
    if (!e) return -1;
    Thread* t = self();
    *e = { run, object, static_cast<LocalEnd*>(t->slot[LOCAL_ENDS]) };
    t->slot[LOCAL_ENDS] = e;
    return 0;
}

inline void end_locals(Thread* t) {
    while (LocalEnd* e = static_cast<LocalEnd*>(t->slot[LOCAL_ENDS])) {
        t->slot[LOCAL_ENDS] = e->next;
        e->run(e->object);
        free(e);
    }
}

inline void run_key_ends(Thread* t) {
    for (u32 round = 0; round < 4; ++round) {
        bool any = false;
        for (u32 i = 0; i < KEYS; ++i) {
            void* value = t->slot[FIRST_KEY + i];
            if (!value) continue;
            t->slot[FIRST_KEY + i] = nullptr;
            void (*run)(void*);
            {
                Guard guard(g_keys_lock);
                run = g_key_used[i] ? g_key_end[i] : nullptr;
            }
            if (!run) continue;
            run(value);
            any = true;
        }
        if (!any) return;
    }
}

inline void unlist_thread(Thread* t) {
    Guard guard(g_threads_lock);
    for (Thread** at = &g_threads; *at; at = &(*at)->next)
        if (*at == t) {
            *at = t->next;
            return;
        }
}

inline void block_all() {
    u64 all = ~0ull;
    lx::call(lx::SIGPROCMASK, 0, lx::at(&all), 0, 8);
}

inline constinit void (*g_end_pool)(Thread*) = nullptr;

[[noreturn]] inline void pthread_exit(void* result) {
    Thread* t = self();
    t->result = result;
    t->exiting = true;
    while (t->cleanup) {
        Cleanup* c = t->cleanup;
        t->cleanup = c->next;
        c->routine(c->argument);
    }
    if (g_end_pool) g_end_pool(t);
    end_locals(t);
    run_key_ends(t);
    if (__atomic_sub_fetch(&g_thread_count, 1, __ATOMIC_ACQ_REL) == 0) exit(0);
    for (void*& p : t->local) {
        free(p);
        p = nullptr;
    }
    free(t->books);
    t->books = nullptr;
    block_all();
    unlist_thread(t);
    if (t == &g_main_thread) {
        t->alive = 0;
        futex_wake(&t->alive, 0x7FFFFFFF);
        for (;;) lx::call(lx::EXIT, 0);
    }
    if (__atomic_fetch_or(&t->released, ENDED, __ATOMIC_ACQ_REL) & LEFT) {
        lx::call(lx::SET_TID_ADDRESS, 0);
        mach_leave(reinterpret_cast<void*>(t->map_low), t->map_bytes);
    }
    for (;;) lx::call(lx::EXIT, 0);
}

inline void thread_entry(void* at) {
    Thread* t = static_cast<Thread*>(at);
    bind_thread(t);
    t->id = static_cast<u32>(lx::call(lx::GETTID));
    lx::call(lx::SIGPROCMASK, 2, lx::at(&t->mask), 0, 8);
    pthread_exit(t->start(t->argument));
}

inline i32 pthread_attr_init(ThreadAttr* a) {
    *a = ThreadAttr{};
    a->sig = SIG_THREAD_ATTR;
    a->stack = THREAD_STACK;
    a->guard = PAGE;
    a->state = JOINABLE;
    a->policy = 1;
    a->priority = 31;
    a->inherit = 1;
    return 0;
}
inline bool good(const ThreadAttr* a) { return a && a->sig == SIG_THREAD_ATTR; }
inline i32 pthread_attr_destroy(ThreadAttr* a) {
    if (!good(a)) return EINVAL;
    a->sig = 0;
    return 0;
}
inline i32 pthread_attr_setstacksize(ThreadAttr* a, u64 bytes) {
    if (!good(a) || bytes < LEAST_STACK || bytes % PAGE) return EINVAL;
    a->stack = bytes;
    return 0;
}
inline i32 pthread_attr_getstacksize(const ThreadAttr* a, u64* bytes) {
    if (!good(a)) return EINVAL;
    *bytes = a->stack;
    return 0;
}
inline i32 pthread_attr_setstack(ThreadAttr* a, void* at, u64 bytes) {
    if (!good(a) || bytes < LEAST_STACK || bytes % PAGE || reinterpret_cast<u64>(at) % PAGE) return EINVAL;
    a->stack_at = at;
    a->stack = bytes;
    return 0;
}
inline i32 pthread_attr_getstack(const ThreadAttr* a, void** at, u64* bytes) {
    if (!good(a)) return EINVAL;
    *at = a->stack_at;
    *bytes = a->stack;
    return 0;
}
inline i32 pthread_attr_setguardsize(ThreadAttr* a, u64 bytes) {
    if (!good(a) || bytes % PAGE) return EINVAL;
    a->guard = bytes;
    return 0;
}
inline i32 pthread_attr_getguardsize(const ThreadAttr* a, u64* bytes) {
    if (!good(a)) return EINVAL;
    *bytes = a->guard;
    return 0;
}
inline i32 pthread_attr_setdetachstate(ThreadAttr* a, i32 state) {
    if (!good(a) || (state != JOINABLE && state != DETACHED)) return EINVAL;
    a->state = state;
    return 0;
}
inline i32 pthread_attr_getdetachstate(const ThreadAttr* a, i32* state) {
    if (!good(a)) return EINVAL;
    *state = a->state;
    return 0;
}
inline i32 pthread_attr_setscope(ThreadAttr* a, i32 scope) { return good(a) && scope == 1 ? 0 : good(a) && scope == 2 ? ENOTSUP : EINVAL; }

inline i32 pthread_create(Thread** out, const ThreadAttr* a, void* (*start)(void*), void* argument) {
    if (a && !good(a)) return EINVAL;
    ThreadAttr plain;
    if (!a) {
        pthread_attr_init(&plain);
        a = &plain;
    }
    u64 head = (sizeof(Thread) + PAGE - 1) & ~static_cast<u64>(PAGE - 1);
    bool given = a->stack_at != nullptr;
    u64 guard = given ? 0 : a->guard;
    u64 bytes = head + guard + (given ? 0 : a->stack);
    u8* at = static_cast<u8*>(map_memory(bytes));
    if (!at) return EAGAIN;
    if (guard) lx::call(lx::MPROTECT, lx::at(at), guard, 0);
    u8* top = at + bytes - head;
    Thread* t = reinterpret_cast<Thread*>(top);
    t->map_low = lx::at(at);
    t->map_bytes = bytes;
    t->stack_top = given ? lx::at(a->stack_at) + a->stack : lx::at(top);
    t->stack_low = t->stack_top - a->stack;
    t->start = start;
    t->argument = argument;
    t->released = a->state == DETACHED ? LEFT : 0;
    t->alive = 1;
    u64 all = ~0ull;
    lx::call(lx::SIGPROCMASK, 0, lx::at(&all), lx::at(&t->mask), 8);
    u64 kept = t->mask;
    {
        Guard hold(g_threads_lock);
        t->next = g_threads;
        g_threads = t;
    }
    __atomic_add_fetch(&g_thread_count, 1, __ATOMIC_ACQ_REL);
    if (out) *out = t;
    constexpr u64 FLAGS = 0x100 | 0x200 | 0x400 | 0x800 | 0x10000 | 0x40000 | 0x200000;
    i64 r = mach_clone(FLAGS, reinterpret_cast<void*>(t->stack_top & ~15ull), nullptr, &t->alive, t, &thread_entry);
    if (r < 0) {
        __atomic_sub_fetch(&g_thread_count, 1, __ATOMIC_ACQ_REL);
        unlist_thread(t);
        unmap_memory(at, bytes);
    }
    lx::call(lx::SIGPROCMASK, 2, lx::at(&kept), 0, 8);
    return r < 0 ? EAGAIN : 0;
}

inline void wait_until_gone(Thread* t) {
    for (u32 v; (v = __atomic_load_n(&t->alive, __ATOMIC_ACQUIRE)) != 0;) lx::call(lx::FUTEX, reinterpret_cast<u64>(&t->alive), 0, v, 0);
}
inline i32 pthread_join(Thread* t, void** result) {
    if (!t) return ESRCH;
    if (t == self()) return EDEADLK;
    if (__atomic_load_n(&t->released, __ATOMIC_ACQUIRE) & LEFT) return EINVAL;
    wait_until_gone(t);
    if (result) *result = t->result;
    if (t != &g_main_thread) unmap_memory(reinterpret_cast<void*>(t->map_low), t->map_bytes);
    return 0;
}
inline i32 pthread_detach(Thread* t) {
    u32 was = __atomic_fetch_or(&t->released, LEFT, __ATOMIC_ACQ_REL);
    if (was & LEFT) return EINVAL;
    if ((was & ENDED) && t != &g_main_thread) {
        wait_until_gone(t);
        unmap_memory(reinterpret_cast<void*>(t->map_low), t->map_bytes);
    }
    return 0;
}
inline Thread* pthread_self() { return self(); }
inline i32 pthread_equal(Thread* a, Thread* b) { return a == b; }
inline i32 pthread_kill(Thread* t, i32 s) { return t ? raise_in(t, s) : ESRCH; }
inline i32 pthread_threadid_np(Thread* t, u64* id) {
    *id = (t ? t : self())->id;
    return 0;
}
inline i32 pthread_main_np() { return self() == &g_main_thread; }
inline u32 pthread_mach_thread_np(Thread* t) { return t->id; }
inline void* pthread_get_stackaddr_np(Thread* t) { return reinterpret_cast<void*>(t->stack_top); }
inline u64 pthread_get_stacksize_np(Thread* t) { return t->stack_top - t->stack_low; }
inline i32 pthread_setname_np(const char* name) {
    if (strlen(name) >= THREAD_NAME) return ENAMETOOLONG;
    strcpy(self()->name, name);
    return 0;
}
inline i32 pthread_getname_np(Thread* t, char* to, u64 room) {
    strlcpy(to, t->name, room);
    return 0;
}
inline i32 sched_yield() { return static_cast<i32>(checked(lx::call(lx::SCHED_YIELD))); }
inline void pthread_yield_np() { sched_yield(); }
inline i32 pthread_setcancelstate(i32 state, i32* old) {
    if (state != 0 && state != 1) return EINVAL;
    if (old) *old = 1;
    return 0;
}
inline i32 pthread_setcanceltype(i32 kind, i32* old) {
    if (kind != 0 && kind != 2) return EINVAL;
    if (old) *old = 2;
    return 0;
}
inline i32 pthread_cancel(Thread*) { return ENOTSUP; }
inline void pthread_testcancel() {}
struct SchedParam {
    i32 priority;
    char opaque[4];
};
inline i32 pthread_getschedparam(Thread*, i32* policy, SchedParam* p) {
    *policy = 1;
    p->priority = 31;
    return 0;
}
inline i32 pthread_setschedparam(Thread*, i32 policy, const SchedParam*) { return policy == 1 ? 0 : ENOTSUP; }

inline i32 pthread_key_create(u64* key, void (*end)(void*)) {
    Guard guard(g_keys_lock);
    for (u32 i = 0; i < KEYS; ++i) {
        if (g_key_used[i]) continue;
        g_key_used[i] = true;
        g_key_end[i] = end;
        *key = FIRST_KEY + i;
        return 0;
    }
    return EAGAIN;
}
inline i32 pthread_key_delete(u64 key) {
    if (key < FIRST_KEY || key >= FIRST_KEY + KEYS) return EINVAL;
    Guard threads(g_threads_lock);
    Guard guard(g_keys_lock);
    if (!g_key_used[key - FIRST_KEY]) return EINVAL;
    g_key_used[key - FIRST_KEY] = false;
    for (Thread* t = g_threads; t; t = t->next) t->slot[key] = nullptr;
    return 0;
}
inline void* pthread_getspecific(u64 key) { return key < FIRST_KEY + KEYS ? self()->slot[key] : nullptr; }
inline i32 pthread_setspecific(u64 key, const void* value) {
    if (key < FIRST_KEY || key >= FIRST_KEY + KEYS || !g_key_used[key - FIRST_KEY]) return EINVAL;
    self()->slot[key] = const_cast<void*>(value);
    return 0;
}

struct MutexAttr {
    i64 sig;
    i32 kind;
    i32 protocol;
};
struct Mutex {
    i64 sig;
    Lock lock;
    volatile u32 owner;
    u32 depth;
    u32 kind;
    u8 rest[40];
};
static_assert(sizeof(Mutex) == 64 && sizeof(MutexAttr) == 16);
constexpr u32 PLAIN = 0, CHECKING = 1, RECURSIVE = 2;

inline i32 pthread_mutexattr_init(MutexAttr* a) {
    *a = { SIG_MUTEX_ATTR, 0, 0 };
    return 0;
}
inline i32 pthread_mutexattr_destroy(MutexAttr* a) {
    a->sig = 0;
    return 0;
}
inline i32 pthread_mutexattr_settype(MutexAttr* a, i32 kind) {
    if (a->sig != SIG_MUTEX_ATTR || kind < 0 || kind > 2) return EINVAL;
    a->kind = kind;
    return 0;
}
inline i32 pthread_mutexattr_gettype(const MutexAttr* a, i32* kind) {
    if (a->sig != SIG_MUTEX_ATTR) return EINVAL;
    *kind = a->kind;
    return 0;
}
inline i32 pthread_mutexattr_setpshared(MutexAttr* a, i32 shared) { return a->sig != SIG_MUTEX_ATTR ? EINVAL : shared == 2 ? 0 : ENOTSUP; }
inline i32 pthread_mutexattr_setprotocol(MutexAttr* a, i32 protocol) {
    if (a->sig != SIG_MUTEX_ATTR || protocol < 0 || protocol > 2) return EINVAL;
    a->protocol = protocol;
    return 0;
}

inline i32 pthread_mutex_init(Mutex* m, const MutexAttr* a) {
    if (a && a->sig != SIG_MUTEX_ATTR) return EINVAL;
    *m = Mutex{};
    m->sig = SIG_MUTEX;
    m->kind = a ? static_cast<u32>(a->kind) : PLAIN;
    return 0;
}
inline i32 mutex_kind(const Mutex* m) {
    switch (__atomic_load_n(&m->sig, __ATOMIC_RELAXED)) {
        case SIG_MUTEX: return static_cast<i32>(m->kind);
        case SIG_MUTEX_START:
        case SIG_MUTEX_FAIR: return PLAIN;
        case SIG_MUTEX_ERRORS: return CHECKING;
        case SIG_MUTEX_RECURSIVE: return RECURSIVE;
        default: return -1;
    }
}
inline i32 pthread_mutex_destroy(Mutex* m) {
    if (mutex_kind(m) < 0) return EINVAL;
    if (m->lock.word) return EBUSY;
    m->sig = 0;
    return 0;
}
inline i32 take_mutex(Mutex* m, bool wait) {
    i32 kind = mutex_kind(m);
    if (kind < 0) return EINVAL;
    u32 me = self()->id;
    if (kind != PLAIN && __atomic_load_n(&m->owner, __ATOMIC_RELAXED) == me) {
        if (kind == CHECKING) return wait ? EDEADLK : EBUSY;
        if (m->depth == ~0u) return EAGAIN;
        ++m->depth;
        return 0;
    }
    if (wait) m->lock.take();
    else if (!m->lock.try_take()) return EBUSY;
    __atomic_store_n(&m->owner, me, __ATOMIC_RELAXED);
    m->depth = 1;
    return 0;
}
inline i32 pthread_mutex_lock(Mutex* m) { return take_mutex(m, true); }
inline i32 pthread_mutex_trylock(Mutex* m) { return take_mutex(m, false); }
inline i32 pthread_mutex_unlock(Mutex* m) {
    i32 kind = mutex_kind(m);
    if (kind < 0) return EINVAL;
    if (kind != PLAIN) {
        if (__atomic_load_n(&m->owner, __ATOMIC_RELAXED) != self()->id) return EPERM;
        if (--m->depth) return 0;
    }
    __atomic_store_n(&m->owner, 0u, __ATOMIC_RELAXED);
    m->lock.give();
    return 0;
}

struct Condition {
    i64 sig;
    volatile u32 turn;
    volatile u32 waiting;
    u8 rest[32];
};
static_assert(sizeof(Condition) == 48);

inline i32 pthread_cond_init(Condition* c, const void*) {
    *c = Condition{};
    c->sig = SIG_COND;
    return 0;
}
inline bool good(const Condition* c) { return c->sig == SIG_COND || c->sig == SIG_COND_START; }
inline i32 pthread_cond_destroy(Condition* c) {
    if (!good(c)) return EINVAL;
    if (c->waiting) return EBUSY;
    c->sig = 0;
    return 0;
}
inline i32 wake_condition(Condition* c, u32 count) {
    if (!good(c)) return EINVAL;
    __atomic_add_fetch(&c->turn, 1, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&c->waiting, __ATOMIC_SEQ_CST)) futex_wake(&c->turn, count);
    return 0;
}
inline i32 pthread_cond_signal(Condition* c) { return wake_condition(c, 1); }
inline i32 pthread_cond_broadcast(Condition* c) { return wake_condition(c, 0x7FFFFFFF); }
inline i32 wait_condition(Condition* c, Mutex* m, const Timespec* until, bool realtime) {
    if (!good(c) || mutex_kind(m) < 0) return EINVAL;
    __atomic_add_fetch(&c->waiting, 1, __ATOMIC_SEQ_CST);
    u32 seen = __atomic_load_n(&c->turn, __ATOMIC_SEQ_CST);
    i32 e = pthread_mutex_unlock(m);
    if (e) {
        __atomic_sub_fetch(&c->waiting, 1, __ATOMIC_SEQ_CST);
        return e;
    }
    i64 r = futex_wait(&c->turn, seen, until, realtime);
    __atomic_sub_fetch(&c->waiting, 1, __ATOMIC_SEQ_CST);
    pthread_mutex_lock(m);
    return r == -110 ? ETIMEDOUT : 0;
}
inline bool good_time(const Timespec* t) { return t && t->nsec >= 0 && t->nsec < 1000000000 && t->sec >= 0; }
inline i32 pthread_cond_wait(Condition* c, Mutex* m) { return wait_condition(c, m, nullptr, false); }
inline i32 pthread_cond_timedwait(Condition* c, Mutex* m, const Timespec* until) { return good_time(until) ? wait_condition(c, m, until, true) : EINVAL; }
inline i32 pthread_cond_timedwait_relative_np(Condition* c, Mutex* m, const Timespec* length) {
    if (!good_time(length)) return EINVAL;
    Timespec now;
    lx::call(lx::CLOCK_GETTIME, 1, lx::at(&now));
    now.nsec += length->nsec;
    now.sec += least<i64>(length->sec, 1ll << 40) + now.nsec / 1000000000;
    now.nsec %= 1000000000;
    return wait_condition(c, m, &now, false);
}
inline i32 pthread_condattr_init(MutexAttr* a) {
    a->sig = SIG_COND_ATTR;
    return 0;
}
inline i32 pthread_condattr_destroy(MutexAttr* a) {
    a->sig = 0;
    return 0;
}

struct Once {
    i64 sig;
    volatile u32 state;
    u32 rest;
};
inline i32 pthread_once(Once* o, void (*run)()) {
    if (__atomic_load_n(&o->sig, __ATOMIC_ACQUIRE) == SIG_ONCE) return 0;
    if (o->sig != SIG_ONCE_START) return EINVAL;
    u32 none = 0;
    if (__atomic_compare_exchange_n(&o->state, &none, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE)) {
        run();
        __atomic_store_n(&o->state, 2u, __ATOMIC_RELEASE);
        __atomic_store_n(&o->sig, SIG_ONCE, __ATOMIC_RELEASE);
        futex_wake(&o->state, 0x7FFFFFFF);
        return 0;
    }
    while (__atomic_load_n(&o->state, __ATOMIC_ACQUIRE) == 1) futex_wait(&o->state, 1);
    return 0;
}

struct ReadWrite {
    i64 sig;
    Lock lock;
    volatile u32 turn;
    i32 readers;
    u32 writers_waiting;
    volatile u32 writer;
    u8 rest[172];
};
static_assert(sizeof(ReadWrite) == 200);

inline i32 pthread_rwlock_init(ReadWrite* l, const void*) {
    *l = ReadWrite{};
    l->sig = SIG_RWLOCK;
    return 0;
}
inline bool good(const ReadWrite* l) { return l->sig == SIG_RWLOCK || l->sig == SIG_RWLOCK_START; }
inline i32 pthread_rwlock_destroy(ReadWrite* l) {
    if (!good(l)) return EINVAL;
    if (l->readers) return EBUSY;
    l->sig = 0;
    return 0;
}
inline i32 take_shared(ReadWrite* l, bool exclusive, bool wait) {
    if (!good(l)) return EINVAL;
    if (l->writer == self()->id) return wait ? EDEADLK : EBUSY;
    l->lock.take();
    bool counted = false;
    for (;;) {
        bool can = exclusive ? l->readers == 0 : l->readers >= 0 && l->writers_waiting == 0;
        if (can || !wait) {
            if (counted) --l->writers_waiting;
            if (can) l->readers = exclusive ? -1 : l->readers + 1;
            if (can && exclusive) l->writer = self()->id;
            l->lock.give();
            return can ? 0 : EBUSY;
        }
        if (exclusive && !counted) {
            ++l->writers_waiting;
            counted = true;
        }
        u32 seen = l->turn;
        l->lock.give();
        futex_wait(&l->turn, seen);
        l->lock.take();
    }
}
inline i32 pthread_rwlock_rdlock(ReadWrite* l) { return take_shared(l, false, true); }
inline i32 pthread_rwlock_tryrdlock(ReadWrite* l) { return take_shared(l, false, false); }
inline i32 pthread_rwlock_wrlock(ReadWrite* l) { return take_shared(l, true, true); }
inline i32 pthread_rwlock_trywrlock(ReadWrite* l) { return take_shared(l, true, false); }
inline i32 pthread_rwlock_unlock(ReadWrite* l) {
    if (!good(l)) return EINVAL;
    l->lock.take();
    if (l->readers == 0 || (l->readers < 0 && l->writer != self()->id)) {
        l->lock.give();
        return EPERM;
    }
    if (l->readers < 0) {
        l->readers = 0;
        l->writer = 0;
    } else {
        --l->readers;
    }
    bool wake = l->readers == 0;
    if (wake) l->turn = l->turn + 1;
    l->lock.give();
    if (wake) futex_wake(&l->turn, 0x7FFFFFFF);
    return 0;
}

inline void os_unfair_lock_lock(Lock* l) { l->take(); }
inline bool os_unfair_lock_trylock(Lock* l) { return l->try_take(); }
inline void os_unfair_lock_unlock(Lock* l) { l->give(); }

inline i32 ulock_wait(u32 operation, void* at, u64 value, u32 micros) {
    if ((operation & 0xFF) != 1 && (operation & 0xFF) != 2) return static_cast<i32>(fail(EINVAL));
    Timespec until;
    if (micros) {
        lx::call(lx::CLOCK_GETTIME, 1, lx::at(&until));
        until.nsec += micros % 1000000 * 1000ll;
        until.sec += micros / 1000000 + until.nsec / 1000000000;
        until.nsec %= 1000000000;
    }
    i64 r = futex_wait(static_cast<volatile u32*>(at), static_cast<u32>(value), micros ? &until : nullptr);
    if (r == 0 || r == -11) return 0;
    if (operation & 0x1000000) return -darwin_error(r);
    return static_cast<i32>(checked(r));
}
inline i32 ulock_wake(u32 operation, void* at, u64) {
    futex_wake(static_cast<volatile u32*>(at), operation & 0x100 ? 0x7FFFFFFF : 1);
    return 0;
}

}
