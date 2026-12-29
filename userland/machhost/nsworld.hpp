#pragma once
#include "nsthrow.hpp"

namespace mach::oc {

inline f64 uptime() { return static_cast<f64>(mach_absolute_time()) / 1e9; }
constexpr f64 FOREVER = 1e18;

struct Timer : Object {
    f64 at;
    f64 every;
    bool repeats;
    bool dead;
    id target;
    SEL name;
    id facts;
    void* block;
};
struct Job {
    f64 at;
    id target;
    SEL name;
    id argument;
    void* block;
    void (*run)(void*);
    void* with;
    volatile u32* done;
};
struct Watch {
    i32 fd;
    void (*run)(void* with);
    void* with;
};
struct Loop {
    Lock lock;
    List<Timer*> timers;
    List<Job> jobs;
    List<Watch> watches;
    i32 bell;
    bool stop;
    u32 deep;
};
inline constinit Loop g_main_loop{};
inline constinit Loop g_clock_loop{};
inline constinit volatile u32 g_clock_runs = 0;
/// Windows are painted right before the main loop goes to sleep.
inline constinit void (*g_before_wait)() = nullptr;

inline Loop& this_loop() {
    Thread* t = self();
    if (t == &g_main_thread) return g_main_loop;
    if (!t->loop) t->loop = calloc(1, sizeof(Loop));
    return *static_cast<Loop*>(t->loop);
}
inline void ring(Loop& l) {
    if (const i32 fd = __atomic_load_n(&l.bell, __ATOMIC_ACQUIRE)) {
        const u64 one = 1;
        lx::call(lx::WRITE, static_cast<u32>(fd), lx::at(&one), 8);
    }
}
inline void post(Loop& l, Job j) {
    retain(j.target);
    retain(j.argument);
    j.block = block_copy(j.block);
    {
        Guard guard(l.lock);
        l.jobs.push(j);
    }
    ring(l);
}
inline void add_timer(Loop& l, Timer* t) {
    if (!t || t->dead) return;
    {
        Guard guard(l.lock);
        for (Timer* had : l.timers)
            if (had == t) return;
        l.timers.push(keep(t));
    }
    ring(l);
}
inline void kill_timer(Timer* t) {
    if (t->dead) return;
    t->dead = true;
    let_go(t->target);
    let_go(t->facts);
    void* b = t->block;
    t->block = nullptr;
    block_release(b);
}

inline void run_job(Job& j) {
    if (j.block) call_block(j.block);
    else if (j.run) j.run(j.with);
    else send<void>(j.target, j.name, j.argument);
    block_release(j.block);
    release(j.argument);
    release(j.target);
    if (j.done) {
        __atomic_store_n(j.done, 1, __ATOMIC_RELEASE);
        futex_wake(j.done, 1);
    }
}

/// One turn: everything that is due, then whatever comes in, waiting for it no longer than `until`.
inline bool run_slice(Loop& l, f64 until) {
    if (!l.bell) __atomic_store_n(&l.bell, static_cast<i32>(lx::call(lx::EVENTFD2, 0, 0x80800)), __ATOMIC_RELEASE);
    bool any = false;
    const f64 now = uptime();
    u64 left;
    {
        Guard guard(l.lock);
        left = l.jobs.count;
    }
    for (u64 i = 0; left; --left) {
        Job j{};
        {
            Guard guard(l.lock);
            if (i >= l.jobs.count) break;
            if (l.jobs[i].at > now) {
                ++i;
                continue;
            }
            j = l.jobs[i];
            l.jobs.remove(i);
        }
        PoolGuard pool;
        run_job(j);
        any = true;
        if (l.stop) return true;
    }
    List<Timer*> due{};
    f64 next = until;
    {
        Guard guard(l.lock);
        for (u64 i = 0; i < l.timers.count;) {
            Timer* t = l.timers[i];
            if (t->dead) {
                l.timers.remove(i);
                due.push(t);
                continue;
            }
            if (t->at <= now) due.push(keep(t));
            ++i;
        }
    }
    for (Timer* t : due) {
        if (!t->dead) {
            PoolGuard pool;
            any = true;
            if (t->repeats) {
                const f64 step = t->every > 0.0001 ? t->every : 0.0001;
                t->at += step;
                if (t->at <= now) t->at = now + step;
            }
            if (t->block) call_block(t->block, t);
            else send<void>(t->target, t->name, t);
            if (!t->repeats) kill_timer(t);
        }
        release(t);
    }
    due.drop();
    if (&l == &g_main_loop && g_before_wait) g_before_wait();
    List<Pollfd> wait{};
    List<Watch> watches{};
    {
        Guard guard(l.lock);
        for (const Timer* t : l.timers) next = least(next, t->dead ? now : t->at);
        for (const Job& j : l.jobs) next = least(next, j.at);
        wait.push({ l.bell, 1, 0 });
        for (const Watch& w : l.watches) {
            wait.push({ w.fd, 1, 0 });
            watches.push(w);
        }
    }
    const f64 left_time = any || l.stop ? 0 : (next - uptime()) * 1000;
    const i32 r = poll(wait.at, static_cast<u32>(wait.count), left_time <= 0 ? 0 : left_time > 3600000 ? 3600000 : static_cast<i32>(left_time) + 1);
    if (r > 0) {
        if (wait[0].revents) {
            u64 seen;
            lx::call(lx::READ, static_cast<u32>(l.bell), lx::at(&seen), 8);
        }
        for (u64 i = 1; i < wait.count; ++i)
            if (wait[i].revents) {
                PoolGuard pool;
                watches[i - 1].run(watches[i - 1].with);
                any = true;
            }
    }
    wait.drop();
    watches.drop();
    return any;
}
inline void run_until(Loop& l, f64 until) {
    ++l.deep;
    while (!l.stop) {
        (void)run_slice(l, until);
        if (uptime() >= until) break;
        if (&l != &g_main_loop && &l != &g_clock_loop) {
            Guard guard(l.lock);
            if (!l.timers.count && !l.jobs.count && !l.watches.count) break;
        }
    }
    l.stop = false;
    --l.deep;
}

inline void after(f64 seconds, id target, SEL name, id argument) { post(this_loop(), { uptime() + seconds, target, name, argument, nullptr, nullptr, nullptr, nullptr }); }
inline void cancel_after(id target, SEL name, id argument, bool every) {
    Loop& l = this_loop();
    for (;;) {
        Job j{};
        {
            Guard guard(l.lock);
            for (u64 i = 0; i < l.jobs.count; ++i) {
                const Job& now = l.jobs[i];
                if (now.target != target || !target || now.done || (!every && (now.name != name || (now.argument != argument && !equal(now.argument, argument))))) continue;
                j = now;
                l.jobs.remove(i);
                break;
            }
        }
        if (!j.target) return;
        release(j.argument);
        release(j.target);
    }
}
inline void wait_for(volatile u32* done) {
    while (!__atomic_load_n(done, __ATOMIC_ACQUIRE)) futex_wait(done, 0);
}
inline void on_main(id target, SEL name, id argument, bool wait) {
    if (wait && self() == &g_main_thread) return send<void>(target, name, argument);
    volatile u32 done = 0;
    post(g_main_loop, { 0, target, name, argument, nullptr, nullptr, nullptr, wait ? &done : nullptr });
    if (wait) wait_for(&done);
}

inline Loop& clock_loop() {
    u32 none = 0;
    if (__atomic_compare_exchange_n(&g_clock_runs, &none, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        Thread* t = nullptr;
        if (pthread_create(&t, nullptr, [](void*) -> void* {
                for (;;) run_until(g_clock_loop, FOREVER);
            }, nullptr) == 0) pthread_detach(t);
    }
    return g_clock_loop;
}

struct LoopObject : Object {
    Loop* loop;
};
struct Condition2 : Object {
    Mutex lock;
    Condition bell;
    i64 state;
    Str* name;
};
struct ThreadObject : Object {
    Thread* thread;
    id target;
    SEL name;
    id argument;
    void* block;
    Dict* books;
    Str* title;
    bool cancelled;
    bool runs;
    bool over;
    bool main;
};
struct Note : Object {
    Str* name;
    id object;
    id facts;
};
struct Listener : Object {
    id watcher;
    SEL call;
    Str* name;
    id object;
    void* block;
    bool gone;
};
struct Center : Object {
    List<Listener*> all;
};
struct Operation : Object {
    void* block;
    void* after;
    Array* needs;
    id target;
    SEL name;
    id argument;
    volatile u32 over;
    bool runs;
    bool cancelled;
};
struct OperationQueue : Object {
    Object* queue;
    Object* group;
    Str* title;
    i64 most;
    bool main;
    bool held;
};

MACH_KIND(NSTimer, NSObject, Timer)
MACH_KIND(NSRunLoop, NSObject, LoopObject)
MACH_KIND(NSThread, NSObject, ThreadObject)
MACH_KIND(NSLock, NSObject, Condition2)
MACH_KIND(NSRecursiveLock, NSObject, Condition2)
MACH_KIND(NSCondition, NSObject, Condition2)
MACH_KIND(NSConditionLock, NSObject, Condition2)
MACH_KIND(NSNotification, NSObject, Note)
MACH_KIND(NSNotificationCenter, NSObject, Center)
MACH_KIND_AS(ListenerKind, "__NSObserver", &NSObject, sizeof(Listener))
MACH_KIND(NSOperation, NSObject, Operation)
MACH_KIND(NSBlockOperation, NSOperation, Operation)
MACH_KIND(NSInvocationOperation, NSOperation, Operation)
MACH_KIND(NSOperationQueue, NSObject, OperationQueue)

inline Timer* new_timer(f64 every, bool repeats) {
    Timer* t = make<Timer>(NSTimer);
    t->every = every;
    t->at = uptime() + (every > 0 ? every : 0.0001);
    t->repeats = repeats;
    return t;
}

MACH_FILL(NSTimer) {
    c.gone([](Timer* t) { kill_timer(t); });
    static constexpr auto with_target = [](f64 every, id target, SEL name, id facts, bool repeats) {
        Timer* t = later(new_timer(every, repeats));
        t->target = retain(target);
        t->name = name;
        t->facts = retain(facts);
        return t;
    };
    static constexpr auto with_block = [](f64 every, bool repeats, void* block) {
        Timer* t = later(new_timer(every, repeats));
        t->block = block_copy(block);
        return t;
    };
    c.at("timerWithTimeInterval:target:selector:userInfo:repeats:", [](Class, SEL, f64 every, id target, SEL name, id facts, bool repeats) -> id { return with_target(every, target, name, facts, repeats); });
    c.at("scheduledTimerWithTimeInterval:target:selector:userInfo:repeats:", [](Class, SEL, f64 every, id target, SEL name, id facts, bool repeats) -> id {
        Timer* t = with_target(every, target, name, facts, repeats);
        add_timer(this_loop(), t);
        return t;
    });
    c.at("timerWithTimeInterval:repeats:block:", [](Class, SEL, f64 every, bool repeats, void* block) -> id { return with_block(every, repeats, block); });
    c.at("scheduledTimerWithTimeInterval:repeats:block:", [](Class, SEL, f64 every, bool repeats, void* block) -> id {
        Timer* t = with_block(every, repeats, block);
        add_timer(this_loop(), t);
        return t;
    });
    c.on("initWithFireDate:interval:target:selector:userInfo:repeats:", [](Timer* self, SEL, Date* at, f64 every, id target, SEL name, id facts, bool repeats) -> id {
        self->at = uptime() + at->at - now_date();
        self->every = every;
        self->repeats = repeats;
        self->target = retain(target);
        self->name = name;
        self->facts = retain(facts);
        return self;
    });
    c.on("initWithFireDate:interval:repeats:block:", [](Timer* self, SEL, Date* at, f64 every, bool repeats, void* block) -> id {
        self->at = uptime() + at->at - now_date();
        self->every = every;
        self->repeats = repeats;
        self->block = block_copy(block);
        return self;
    });
    c.on("invalidate", [](Timer* self, SEL) { kill_timer(self); });
    c.on("isValid", [](Timer* self, SEL) { return !self->dead; });
    c.on("userInfo", [](Timer* self, SEL) -> id { return self->facts; });
    c.on("timeInterval", [](Timer* self, SEL) -> f64 { return self->repeats ? self->every : 0; });
    c.on("tolerance", [](Timer*, SEL) -> f64 { return 0; });
    c.on("setTolerance:", [](Timer*, SEL, f64) {});
    c.on("fireDate", [](Timer* self, SEL) -> id { return later(new_date(now_date() + self->at - uptime())); });
    c.on("setFireDate:", [](Timer* self, SEL, Date* d) {
        self->at = uptime() + d->at - now_date();
        ring(this_loop());
    });
    c.on("fire", [](Timer* self, SEL) {
        if (self->dead) return;
        if (self->block) call_block(self->block, self);
        else send<void>(self->target, self->name, self);
        if (!self->repeats) kill_timer(self);
    });
}

inline LoopObject* loop_object(Loop& l) {
    static constinit LoopObject* main = nullptr;
    if (&l == &g_main_loop && main) return main;
    LoopObject* o = make<LoopObject>(NSRunLoop);
    o->loop = &l;
    if (&l == &g_main_loop) return main = o;
    return later(o);
}
MACH_FILL(NSRunLoop) {
    c.at("currentRunLoop", [](Class, SEL) -> id { return loop_object(this_loop()); });
    c.at("mainRunLoop", [](Class, SEL) -> id { return loop_object(g_main_loop); });
    c.on("run", [](LoopObject* self, SEL) { run_until(*self->loop, FOREVER); });
    c.on("runUntilDate:", [](LoopObject* self, SEL, Date* d) { run_until(*self->loop, uptime() + d->at - now_date()); });
    c.on("runMode:beforeDate:", [](LoopObject* self, SEL, id, Date* d) {
        const f64 until = uptime() + d->at - now_date();
        while (!run_slice(*self->loop, until) && uptime() < until) {}
        return true;
    });
    c.on("addTimer:forMode:", [](LoopObject* self, SEL, Timer* t, id) { add_timer(*self->loop, t); });
    c.on("currentMode", [](LoopObject* self, SEL) -> id { return self->loop->deep ? text("kCFRunLoopDefaultMode") : nullptr; });
    c.on("getCFRunLoop", [](id self, SEL) -> void* { return self; });
    c.on("performSelector:target:argument:order:modes:", [](LoopObject* self, SEL, SEL name, id target, id argument, u64, id) { post(*self->loop, { 0, target, name, argument, nullptr, nullptr, nullptr, nullptr }); });
    c.on("performBlock:", [](LoopObject* self, SEL, void* block) { post(*self->loop, { 0, nullptr, nullptr, nullptr, block, nullptr, nullptr, nullptr }); });
    c.on("addPort:forMode:", [](id, SEL, id, id) {});
}

inline ThreadObject* main_thread_object() {
    static constinit ThreadObject* main = nullptr;
    static constinit Lock lock{};
    Guard guard(lock);
    if (!main) {
        main = make<ThreadObject>(NSThread);
        main->thread = &g_main_thread;
        main->main = main->runs = true;
    }
    return main;
}
inline ThreadObject* thread_object() {
    Thread* t = self();
    if (t == &g_main_thread) return main_thread_object();
    if (id had = tied(&NSThread.plain, t)) return static_cast<ThreadObject*>(had);
    ThreadObject* o = later(make<ThreadObject>(NSThread));
    o->thread = t;
    o->runs = true;
    tie(&NSThread.plain, t, o, 1);
    return o;
}
inline void sleep_for(f64 seconds) {
    if (seconds <= 0) return;
    Timespec t{ static_cast<i64>(seconds), static_cast<i64>((seconds - floor(seconds)) * 1e9) };
    while (nanosleep(&t, &t) < 0) {}
}
inline void start_thread(ThreadObject* o) {
    if (o->runs || o->over) raise("NSInvalidArgumentException", "*** -[NSThread start]: attempt to start the thread again");
    o->runs = true;
    retain(o);
    Thread* t = nullptr;
    const i32 e = pthread_create(
        &t, nullptr,
        [](void* with) -> void* {
            ThreadObject* o = static_cast<ThreadObject*>(with);
            o->thread = self();
            tie(&NSThread.plain, self(), o, 1);
            {
                PoolGuard pool;
                send<void>(o, SEL_("main"));
            }
            o->runs = false;
            o->over = true;
            tie(&NSThread.plain, self(), nullptr, 1);
            release(o);
            return nullptr;
        },
        o);
    if (e) {
        o->runs = false;
        release(o);
        return;
    }
    pthread_detach(t);
}
MACH_FILL(NSThread) {
    c.gone([](ThreadObject* o) {
        release(o->target);
        release(o->argument);
        block_release(o->block);
        release(o->books);
        release(o->title);
    });
    c.at("currentThread", [](Class, SEL) -> id { return thread_object(); });
    c.at("mainThread", [](Class, SEL) -> id { return main_thread_object(); });
    c.at("isMainThread", [](Class, SEL) { return self() == &g_main_thread; });
    c.at("isMultiThreaded", [](Class, SEL) { return true; });
    c.at("sleepForTimeInterval:", [](Class, SEL, f64 s) { sleep_for(s); });
    c.at("sleepUntilDate:", [](Class, SEL, Date* d) { sleep_for(d->at - now_date()); });
    c.at("exit", [](Class, SEL) { pthread_exit(nullptr); });
    c.at("callStackSymbols", [](Class, SEL) -> id { return later(new_array(nullptr, 0)); });
    c.at("detachNewThreadSelector:toTarget:withObject:", [](Class, SEL, SEL name, id target, id argument) {
        ThreadObject* o = later(make<ThreadObject>(NSThread));
        o->target = retain(target);
        o->name = name;
        o->argument = retain(argument);
        start_thread(o);
    });
    c.at("detachNewThreadWithBlock:", [](Class, SEL, void* block) {
        ThreadObject* o = later(make<ThreadObject>(NSThread));
        o->block = block_copy(block);
        start_thread(o);
    });
    c.on("initWithTarget:selector:object:", [](ThreadObject* self, SEL, id target, SEL name, id argument) -> id {
        self->target = retain(target);
        self->name = name;
        self->argument = retain(argument);
        return self;
    });
    c.on("initWithBlock:", [](ThreadObject* self, SEL, void* block) -> id {
        self->block = block_copy(block);
        return self;
    });
    c.on("main", [](ThreadObject* self, SEL) {
        if (self->block) call_block(self->block);
        else if (self->target) send<void>(self->target, self->name, self->argument);
    });
    c.on("start", [](ThreadObject* self, SEL) { start_thread(self); });
    c.on("cancel", [](ThreadObject* self, SEL) { self->cancelled = true; });
    c.on("isCancelled", [](ThreadObject* self, SEL) { return self->cancelled; });
    c.on("isExecuting", [](ThreadObject* self, SEL) { return self->runs; });
    c.on("isFinished", [](ThreadObject* self, SEL) { return self->over; });
    c.on("isMainThread", [](ThreadObject* self, SEL) { return self->main; });
    c.on("name", [](ThreadObject* self, SEL) -> id { return self->title ? self->title : text(""); });
    c.on("setName:", [](ThreadObject* self, SEL, id s) { assign(self->title, s); });
    c.on("threadDictionary", [](ThreadObject* self, SEL) -> id {
        if (!self->books) self->books = new_dict();
        return self->books;
    });
    for (const char* n : { "setStackSize:", "setQualityOfService:" }) c.on(n, [](id, SEL, u64) {});
    c.on("setThreadPriority:", [](id, SEL, f64) {});
}

template <i32 KIND>
void lock_kind(Adder& c) {
    c.gone([](Condition2* l) {
        pthread_mutex_destroy(&l->lock);
        pthread_cond_destroy(&l->bell);
        release(l->name);
    });
    c.on("init", [](Condition2* self, SEL) -> id {
        MutexAttr a;
        pthread_mutexattr_init(&a);
        pthread_mutexattr_settype(&a, KIND);
        pthread_mutex_init(&self->lock, &a);
        pthread_cond_init(&self->bell, nullptr);
        return self;
    });
    c.on("lock", [](Condition2* self, SEL) { pthread_mutex_lock(&self->lock); });
    c.on("unlock", [](Condition2* self, SEL) { pthread_mutex_unlock(&self->lock); });
    c.on("tryLock", [](Condition2* self, SEL) { return pthread_mutex_trylock(&self->lock) == 0; });
    c.on("lockBeforeDate:", [](Condition2* self, SEL, Date* d) {
        while (pthread_mutex_trylock(&self->lock)) {
            if (now_date() >= d->at) return false;
            usleep(500);
        }
        return true;
    });
    c.on("name", [](Condition2* self, SEL) -> id { return self->name; });
    c.on("setName:", [](Condition2* self, SEL, id s) { assign(self->name, s); });
}
inline Timespec until_date(const Date* d) {
    const f64 at = d->at + 978307200;
    return { static_cast<i64>(floor(at)), static_cast<i64>((at - floor(at)) * 1e9) };
}
MACH_FILL(NSLock) { lock_kind<0>(c); }
MACH_FILL(NSRecursiveLock) { lock_kind<2>(c); }
MACH_FILL(NSCondition) {
    lock_kind<0>(c);
    c.on("wait", [](Condition2* self, SEL) { pthread_cond_wait(&self->bell, &self->lock); });
    c.on("waitUntilDate:", [](Condition2* self, SEL, Date* d) {
        const Timespec t = until_date(d);
        return pthread_cond_timedwait(&self->bell, &self->lock, &t) == 0;
    });
    c.on("signal", [](Condition2* self, SEL) { pthread_cond_signal(&self->bell); });
    c.on("broadcast", [](Condition2* self, SEL) { pthread_cond_broadcast(&self->bell); });
}
MACH_FILL(NSConditionLock) {
    lock_kind<0>(c);
    c.on("initWithCondition:", [](Condition2* self, SEL, i64 state) -> id {
        send(self, SEL_("init"));
        self->state = state;
        return self;
    });
    c.on("condition", [](Condition2* self, SEL) -> i64 { return self->state; });
    c.on("lockWhenCondition:", [](Condition2* self, SEL, i64 state) {
        pthread_mutex_lock(&self->lock);
        while (self->state != state) pthread_cond_wait(&self->bell, &self->lock);
    });
    c.on("lockWhenCondition:beforeDate:", [](Condition2* self, SEL, i64 state, Date* d) {
        const Timespec t = until_date(d);
        pthread_mutex_lock(&self->lock);
        while (self->state != state)
            if (pthread_cond_timedwait(&self->bell, &self->lock, &t)) {
                pthread_mutex_unlock(&self->lock);
                return false;
            }
        return true;
    });
    c.on("unlockWithCondition:", [](Condition2* self, SEL, i64 state) {
        self->state = state;
        pthread_cond_broadcast(&self->bell);
        pthread_mutex_unlock(&self->lock);
    });
}

inline Note* new_note(id name, id object, id facts) {
    Note* n = make<Note>(NSNotification);
    n->name = static_cast<Str*>(retain(name));
    n->object = retain(object);
    n->facts = retain(facts);
    return n;
}
MACH_FILL(NSNotification) {
    c.gone([](Note* n) {
        release(n->name);
        release(n->object);
        release(n->facts);
    });
    c.at("notificationWithName:object:", [](Class, SEL, id name, id object) -> id { return later(new_note(name, object, nullptr)); });
    c.at("notificationWithName:object:userInfo:", [](Class, SEL, id name, id object, id facts) -> id { return later(new_note(name, object, facts)); });
    c.on("name", [](Note* self, SEL) -> id { return self->name; });
    c.on("object", [](Note* self, SEL) -> id { return self->object; });
    c.on("userInfo", [](Note* self, SEL) -> id { return self->facts; });
    c.on("copyWithZone:", [](id self, SEL, void*) -> id { return retain(self); });
}
MACH_FILL(ListenerKind) {
    c.gone([](Listener* l) {
        release(l->name);
        block_release(l->block);
    });
}

inline constinit Lock g_center_lock{};
inline Center* center() {
    static constinit Center* one = nullptr;
    if (!one) one = make<Center>(NSNotificationCenter);
    return one;
}
inline void post_note(Center* to, Note* n) {
    List<Listener*> now{};
    {
        Guard guard(g_center_lock);
        for (Listener* l : to->all)
            if ((!l->name || same(l->name, n->name)) && (!l->object || l->object == n->object)) now.push(keep(l));
    }
    for (Listener* l : now) {
        if (!l->gone) {
            if (!l->block) {
                const id o = l->watcher;
                send<void>(o, l->call, n);
            } else call_block(l->block, n);
        }
        release(l);
    }
    now.drop();
}
inline void post_note(const char* name, id object, id facts = nullptr) { post_note(center(), later(new_note(text(name), object, facts))); }
inline void stop_listening(Center* from, id who, const Str* name, id object, bool every) {
    for (;;) {
        Listener* gone = nullptr;
        {
            Guard guard(g_center_lock);
            for (u64 i = 0; i < from->all.count && !gone; ++i) {
                Listener* l = from->all[i];
                if (l != who && l->watcher != who) continue;
                if (!every && ((name && !same(l->name, name)) || (object && l->object != object))) continue;
                gone = l;
                from->all.remove(i);
            }
        }
        if (!gone) return;
        gone->gone = true;
        release(gone);
    }
}
MACH_FILL(NSNotificationCenter) {
    c.at("defaultCenter", [](Class, SEL) -> id { return center(); });
    c.on("addObserver:selector:name:object:", [](Center* self, SEL, id who, SEL call, Str* name, id object) {
        Listener* l = make<Listener>(ListenerKind);
        l->watcher = who;
        l->call = call;
        l->name = keep(name);
        l->object = object;
        Guard guard(g_center_lock);
        self->all.push(l);
    });
    c.on("addObserverForName:object:queue:usingBlock:", [](Center* self, SEL, Str* name, id object, id, void* block) -> id {
        Listener* l = make<Listener>(ListenerKind);
        l->name = keep(name);
        l->object = object;
        l->block = block_copy(block);
        Guard guard(g_center_lock);
        self->all.push(keep(l));
        return later(l);
    });
    c.on("postNotification:", [](Center* self, SEL, Note* n) { post_note(self, n); });
    c.on("postNotificationName:object:", [](Center* self, SEL, id name, id object) { post_note(self, later(new_note(name, object, nullptr))); });
    c.on("postNotificationName:object:userInfo:", [](Center* self, SEL, id name, id object, id facts) { post_note(self, later(new_note(name, object, facts))); });
    c.on("removeObserver:", [](Center* self, SEL, id who) { stop_listening(self, who, nullptr, nullptr, true); });
    c.on("removeObserver:name:object:", [](Center* self, SEL, id who, Str* name, id object) { stop_listening(self, who, name, object, false); });
}

/// Queues of blocks. A queue starts its tasks in order; one that must be alone waits for the others and holds up the rest.
struct Queue;
struct Group : Object {
    volatile u32 count;
    Lock lock;
    List<Job> then;
    List<Queue*> then_on;
};
struct Task {
    void* block;
    void (*run)(void*);
    void* with;
    Group* group;
    volatile u32* turn;
    bool alone;
};
struct Queue : Object {
    i32 kind;
    u32 running;
    u32 held;
    bool blocked;
    Lock lock;
    List<Task> tasks;
    char* label;
    Queue* onto;
    void* specific[8][2];
};
struct Semaphore : Object {
    volatile u32 value;
};
struct Source : Object {
    i32 kind;
    u32 held;
    Timer* timer;
    Queue* queue;
    void* handler;
    void* ended;
    void (*handler_run)(void*);
    void* context;
    f64 first, every;
    bool dead;
    bool ready;
};
constexpr i32 QUEUE_MAIN = 0, QUEUE_ANY = 1, QUEUE_SERIAL = 2, QUEUE_TOGETHER = 3;

MACH_KIND_AS(DispatchObject, "OS_dispatch_object", &NSObject, sizeof(NsObject))
MACH_KIND_AS(QueueKind, "OS_dispatch_queue", &DispatchObject, sizeof(Queue))
MACH_KIND_AS(GroupKind, "OS_dispatch_group", &DispatchObject, sizeof(Group))
MACH_KIND_AS(SemaphoreKind, "OS_dispatch_semaphore", &DispatchObject, sizeof(Semaphore))
MACH_KIND_AS(SourceKind, "OS_dispatch_source", &DispatchObject, sizeof(Source))
MACH_FILL(DispatchObject) {}
MACH_FILL(QueueKind) {
    c.gone([](Queue* q) {
        free(q->label);
        q->tasks.drop();
    });
}
MACH_FILL(GroupKind) {
    c.gone([](Group* g) {
        g->then.drop();
        g->then_on.drop();
    });
}
MACH_FILL(SemaphoreKind) {}
inline void fire_source(Source* s);
MACH_FILL(SourceKind) {
    c.on("fire:", [](Source* self, SEL, id) { fire_source(self); });
    c.gone([](Source* s) {
        release(s->timer);
        release(s->queue);
        block_release(s->handler);
        block_release(s->ended);
    });
}

struct KeptQueue {
    Head head;
    Queue queue;
};
inline constinit char g_main_label[] = "com.apple.main-thread";
inline constinit char g_any_label[] = "com.apple.root.default-qos";
inline constinit KeptQueue g_main_queue{ { 1u << 30, 0, 0 }, { { &QueueKind.plain }, QUEUE_MAIN, 0, 0, false, {}, {}, g_main_label, nullptr, {} } };
inline constinit KeptQueue g_any_queue{ { 1u << 30, 0, 0 }, { { &QueueKind.plain }, QUEUE_ANY, 0, 0, false, {}, {}, g_any_label, nullptr, {} } };

struct Ready {
    Queue* queue;
    Task task;
};
struct Workers {
    Lock lock;
    List<Ready> ready;
    volatile u32 bell;
    u32 idle, all;
};
inline constinit Workers g_workers{};
constexpr u32 WORKERS = 48;
inline u64 g_queue_key = 0;

inline void pump(Queue* q);
inline void leave_group(Group* g);

inline void run_task(Queue* q, const Task& t) {
    void* before = pthread_getspecific(g_queue_key);
    pthread_setspecific(g_queue_key, q);
    {
        PoolGuard pool;
        if (t.block) call_block(t.block);
        else t.run(t.with);
    }
    pthread_setspecific(g_queue_key, before);
    block_release(t.block);
    if (t.group) leave_group(t.group);
}
inline void finish_task(Queue* q) {
    {
        Guard guard(q->lock);
        --q->running;
        q->blocked = false;
    }
    pump(q);
    release(q);
}
inline void* work(void*) {
    Workers& w = g_workers;
    for (;;) {
        Ready r{};
        u32 seen;
        {
            Guard guard(w.lock);
            seen = w.bell;
            if (w.ready.count) {
                r = w.ready[0];
                w.ready.remove(0);
                --w.idle;
            }
        }
        if (!r.queue) {
            Timespec real{};
            lx::call(lx::CLOCK_GETTIME, 1, lx::at(&real));
            real.sec += 5;
            const bool woken = futex_wait(&w.bell, seen, &real) == 0 || w.bell != seen;
            if (woken) continue;
            Guard guard(w.lock);
            if (w.ready.count) continue;
            --w.idle;
            --w.all;
            return nullptr;
        }
        run_task(r.queue, r.task);
        finish_task(r.queue);
        Guard guard(w.lock);
        ++w.idle;
    }
}
inline void give_work(Queue* q, const Task& t) {
    Workers& w = g_workers;
    bool more = false;
    {
        Guard guard(w.lock);
        w.ready.push({ q, t });
        w.bell = w.bell + 1;
        if (w.ready.count > w.idle && w.all < WORKERS) {
            more = true;
            ++w.all;
            ++w.idle;
        }
    }
    futex_wake(&w.bell, 1);
    if (!more) return;
    Thread* fresh = nullptr;
    if (pthread_create(&fresh, nullptr, &work, nullptr) == 0) pthread_detach(fresh);
    else {
        Guard guard(w.lock);
        --w.all;
        --w.idle;
    }
}
inline void pump(Queue* q) {
    for (;;) {
        Task t{};
        {
            Guard guard(q->lock);
            if (!q->tasks.count || q->held || q->blocked || (q->tasks[0].alone && q->running)) return;
            t = q->tasks[0];
            q->tasks.remove(0);
            ++q->running;
            q->blocked = t.alone;
        }
        retain(q);
        if (t.turn) {
            __atomic_store_n(t.turn, 1, __ATOMIC_RELEASE);
            futex_wake(t.turn, 1);
        } else give_work(q, t);
    }
}
struct MainTask {
    Task task;
};
inline void add_task(Queue* q, Task t) {
    if (!g_queue_key) pthread_key_create(&g_queue_key, nullptr);
    if (t.block && !t.turn) t.block = block_copy(t.block);
    if (q->kind == QUEUE_MAIN) {
        MainTask* m = static_cast<MainTask*>(malloc(sizeof(MainTask)));
        m->task = t;
        return post(g_main_loop, { 0, nullptr, nullptr, nullptr, nullptr, [](void* with) {
                                      const MainTask m = *static_cast<MainTask*>(with);
                                      free(with);
                                      run_task(&g_main_queue.queue, m.task);
                                  }, m, nullptr });
    }
    if (q->kind == QUEUE_SERIAL) t.alone = true;
    if (q->kind == QUEUE_ANY) t.alone = false;
    {
        Guard guard(q->lock);
        q->tasks.push(t);
    }
    pump(q);
}
inline void run_now(Queue* q, void* block, void (*run)(void*), void* with, bool alone) {
    if (!g_queue_key) pthread_key_create(&g_queue_key, nullptr);
    const auto go = [&] {
        void* before = pthread_getspecific(g_queue_key);
        pthread_setspecific(g_queue_key, q);
        if (block) call_block(block);
        else run(with);
        pthread_setspecific(g_queue_key, before);
    };
    if (q->kind == QUEUE_MAIN) {
        if (self() == &g_main_thread) return go();
        volatile u32 done = 0;
        post(g_main_loop, { 0, nullptr, nullptr, nullptr, block, run, with, &done });
        return wait_for(&done);
    }
    if (q->kind == QUEUE_ANY) return go();
    volatile u32 turn = 0;
    add_task(q, { block, run, with, nullptr, &turn, alone });
    wait_for(&turn);
    go();
    finish_task(q);
}

inline void leave_group(Group* g) {
    List<Job> then{};
    List<Queue*> on{};
    {
        Guard guard(g->lock);
        if (__atomic_sub_fetch(&g->count, 1, __ATOMIC_ACQ_REL)) return;
        then = g->then;
        on = g->then_on;
        g->then = {};
        g->then_on = {};
    }
    futex_wake(&g->count, 0x7FFFFFFF);
    for (u64 i = 0; i < then.count; ++i) {
        add_task(on[i], { then[i].block, then[i].run, then[i].with, nullptr, nullptr, false });
        block_release(then[i].block);
        release(on[i]);
    }
    then.drop();
    on.drop();
}

/// The time of `dispatch_time`: nanoseconds of the clock that stands still in sleep, or the end of time.
inline f64 when(u64 at) { return at == ~0ull ? FOREVER : at == 0 ? uptime() : static_cast<i64>(at) < 0 ? uptime() + static_cast<f64>(-static_cast<i64>(at)) / 1e9 - (now_date() + 978307200) : static_cast<f64>(at) / 1e9; }

/// Waits while `word` holds `seen`; false once the time is up.
inline bool wait_while(volatile u32* word, u32 seen, f64 until) {
    const f64 left = until - uptime();
    if (left <= 0) return false;
    if (until >= FOREVER) {
        futex_wait(word, seen);
        return true;
    }
    Timespec t{};
    lx::call(lx::CLOCK_GETTIME, 1, lx::at(&t));
    const f64 at = static_cast<f64>(t.nsec) / 1e9 + left;
    t.sec += static_cast<i64>(floor(at));
    t.nsec = static_cast<i64>((at - floor(at)) * 1e9);
    futex_wait(word, seen, &t);
    return true;
}

namespace gcd {

inline Queue* dispatch_get_global_queue(i64, u64) { return &g_any_queue.queue; }
inline Queue* dispatch_get_main() { return &g_main_queue.queue; }
inline Queue* dispatch_queue_create(const char* label, const void* how) {
    Queue* q = make<Queue>(QueueKind);
    q->kind = how ? QUEUE_TOGETHER : QUEUE_SERIAL;
    q->label = strdup(label ? label : "");
    return q;
}
inline Queue* dispatch_queue_create_with_target(const char* label, const void* how, Queue*) { return dispatch_queue_create(label, how); }
inline const char* dispatch_queue_get_label(Queue* q) {
    if (!q) q = g_queue_key ? static_cast<Queue*>(pthread_getspecific(g_queue_key)) : nullptr;
    if (!q) q = &g_main_queue.queue;
    return q->label;
}
inline Queue* dispatch_get_current_queue() {
    Queue* q = g_queue_key ? static_cast<Queue*>(pthread_getspecific(g_queue_key)) : nullptr;
    return q ? q : self() == &g_main_thread ? &g_main_queue.queue : &g_any_queue.queue;
}
inline void dispatch_queue_set_specific(Queue* q, void* key, void* value, void*) {
    for (auto& s : q->specific)
        if (!s[0] || s[0] == key) {
            s[0] = key;
            s[1] = value;
            return;
        }
}
inline void* dispatch_queue_get_specific(Queue* q, void* key) {
    for (auto& s : q->specific)
        if (s[0] == key) return s[1];
    return nullptr;
}
inline void* dispatch_get_specific(void* key) { return dispatch_queue_get_specific(dispatch_get_current_queue(), key); }
inline void dispatch_async(Queue* q, void* block) { add_task(q, { block, nullptr, nullptr, nullptr, nullptr, false }); }
inline void dispatch_async_f(Queue* q, void* with, void (*run)(void*)) { add_task(q, { nullptr, run, with, nullptr, nullptr, false }); }
inline void dispatch_barrier_async(Queue* q, void* block) { add_task(q, { block, nullptr, nullptr, nullptr, nullptr, true }); }
inline void dispatch_barrier_async_f(Queue* q, void* with, void (*run)(void*)) { add_task(q, { nullptr, run, with, nullptr, nullptr, true }); }
inline void dispatch_sync(Queue* q, void* block) { run_now(q, block, nullptr, nullptr, false); }
inline void dispatch_sync_f(Queue* q, void* with, void (*run)(void*)) { run_now(q, nullptr, run, with, false); }
inline void dispatch_barrier_sync(Queue* q, void* block) { run_now(q, block, nullptr, nullptr, true); }
inline void dispatch_barrier_sync_f(Queue* q, void* with, void (*run)(void*)) { run_now(q, nullptr, run, with, true); }
inline void dispatch_apply(u64 n, Queue*, void* block) {
    for (u64 i = 0; i < n; ++i) call_block(block, i);
}
inline void dispatch_apply_f(u64 n, Queue*, void* with, void (*run)(void*, u64)) {
    for (u64 i = 0; i < n; ++i) run(with, i);
}
inline u64 dispatch_time(u64 from, i64 more) {
    if (from == ~0ull) return from;
    if (static_cast<i64>(from) < 0) return static_cast<u64>(static_cast<i64>(from) - more);
    const i64 at = static_cast<i64>(from ? from : mach_absolute_time()) + more;
    return at < 1 ? 1 : static_cast<u64>(at);
}
inline u64 dispatch_walltime(const Timespec* from, i64 more) {
    Timespec t{};
    if (from) t = *from;
    else clock_gettime(0, &t);
    return static_cast<u64>(-(t.sec * 1000000000 + t.nsec + more));
}
struct Delayed {
    Queue* queue;
    Task task;
};
inline void after_time(u64 at, Queue* q, Task t) {
    Delayed* d = static_cast<Delayed*>(malloc(sizeof(Delayed)));
    t.block = block_copy(t.block);
    *d = { keep(q), t };
    post(clock_loop(), { when(at), nullptr, nullptr, nullptr, nullptr, [](void* with) {
                            const Delayed d = *static_cast<Delayed*>(with);
                            free(with);
                            add_task(d.queue, d.task);
                            block_release(d.task.block);
                            release(d.queue);
                        }, d, nullptr });
}
inline void dispatch_after(u64 at, Queue* q, void* block) { after_time(at, q, { block, nullptr, nullptr, nullptr, nullptr, false }); }
inline void dispatch_after_f(u64 at, Queue* q, void* with, void (*run)(void*)) { after_time(at, q, { nullptr, run, with, nullptr, nullptr, false }); }

inline void once_with(i64* flag, void* block, void (*run)(void*), void* with) {
    volatile u32* word = reinterpret_cast<volatile u32*>(flag);
    u32 seen = 0;
    if (__atomic_load_n(flag, __ATOMIC_ACQUIRE) == -1) return;
    if (__atomic_compare_exchange_n(word, &seen, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE)) {
        if (block) call_block(block);
        else run(with);
        __atomic_store_n(flag, -1, __ATOMIC_RELEASE);
        futex_wake(word, 0x7FFFFFFF);
        return;
    }
    while (__atomic_load_n(flag, __ATOMIC_ACQUIRE) != -1) futex_wait(word, 1);
}
inline void dispatch_once(i64* flag, void* block) { once_with(flag, block, nullptr, nullptr); }
inline void dispatch_once_f(i64* flag, void* with, void (*run)(void*)) { once_with(flag, nullptr, run, with); }

inline Group* dispatch_group_create() { return make<Group>(GroupKind); }
inline void dispatch_group_enter(Group* g) { __atomic_add_fetch(&g->count, 1, __ATOMIC_ACQ_REL); }
inline void dispatch_group_leave(Group* g) { leave_group(g); }
inline void dispatch_group_async(Group* g, Queue* q, void* block) {
    dispatch_group_enter(g);
    add_task(q, { block, nullptr, nullptr, g, nullptr, false });
}
inline void dispatch_group_async_f(Group* g, Queue* q, void* with, void (*run)(void*)) {
    dispatch_group_enter(g);
    add_task(q, { nullptr, run, with, g, nullptr, false });
}
inline i64 dispatch_group_wait(Group* g, u64 until) {
    const f64 end = when(until);
    for (;;) {
        const u32 n = __atomic_load_n(&g->count, __ATOMIC_ACQUIRE);
        if (!n) return 0;
        if (!wait_while(&g->count, n, end)) return 49;
    }
}
inline void notify(Group* g, Queue* q, void* block, void (*run)(void*), void* with) {
    {
        Guard guard(g->lock);
        if (g->count) {
            g->then.push({ 0, nullptr, nullptr, nullptr, block_copy(block), run, with, nullptr });
            g->then_on.push(keep(q));
            return;
        }
    }
    add_task(q, { block, run, with, nullptr, nullptr, false });
}
inline void dispatch_group_notify(Group* g, Queue* q, void* block) { notify(g, q, block, nullptr, nullptr); }
inline void dispatch_group_notify_f(Group* g, Queue* q, void* with, void (*run)(void*)) { notify(g, q, nullptr, run, with); }

inline Semaphore* dispatch_semaphore_create(i64 value) {
    if (value < 0) return nullptr;
    Semaphore* s = make<Semaphore>(SemaphoreKind);
    s->value = static_cast<u32>(value);
    return s;
}
inline i64 dispatch_semaphore_wait(Semaphore* s, u64 until) {
    const f64 end = when(until);
    for (;;) {
        u32 n = __atomic_load_n(&s->value, __ATOMIC_ACQUIRE);
        while (n)
            if (__atomic_compare_exchange_n(&s->value, &n, n - 1, false, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE)) return 0;
        if (!wait_while(&s->value, 0, end)) return 49;
    }
}
inline i64 dispatch_semaphore_signal(Semaphore* s) {
    __atomic_add_fetch(&s->value, 1, __ATOMIC_RELEASE);
    futex_wake(&s->value, 1);
    return 0;
}

inline void dispatch_retain(id o) { retain(o); }
inline void dispatch_release(id o) { release(o); }
[[noreturn]] inline void dispatch_main() {
    for (;;) run_until(g_main_loop, FOREVER);
}

inline const char g_timer_type = 0, g_other_type = 0;
inline Source* dispatch_source_create(const void* type, u64, u64, Queue* q) {
    if (type != &g_timer_type) return nullptr;
    Source* s = make<Source>(SourceKind);
    s->held = 1;
    s->queue = keep(q ? q : &g_any_queue.queue);
    return s;
}
inline void arm(Source* s) {
    if (s->held || s->dead || !s->ready) return;
    if (s->timer) kill_timer(s->timer);
    let_go(s->timer);
    if (s->first >= FOREVER) return;
    Timer* t = new_timer(s->every, s->every < FOREVER && s->every > 0);
    t->at = s->first;
    t->target = retain(s);
    t->name = SEL_("fire:");
    s->timer = t;
    add_timer(clock_loop(), t);
}
inline void dispatch_source_set_timer(Source* s, u64 first, u64 every, u64) {
    s->first = when(first);
    s->every = every == ~0ull ? FOREVER : static_cast<f64>(every) / 1e9;
    s->ready = true;
    arm(s);
}
inline void dispatch_source_set_event_handler(Source* s, void* block) {
    void* old = s->handler;
    s->handler = block_copy(block);
    block_release(old);
}
inline void dispatch_source_set_event_handler_f(Source* s, void (*run)(void*)) { s->handler_run = run; }
inline void dispatch_source_set_cancel_handler(Source* s, void* block) {
    void* old = s->ended;
    s->ended = block_copy(block);
    block_release(old);
}
inline void dispatch_source_cancel(Source* s) {
    if (s->dead) return;
    s->dead = true;
    if (s->timer) kill_timer(s->timer);
    if (s->ended) dispatch_async(s->queue, s->ended);
}
inline i64 dispatch_source_testcancel(Source* s) { return s->dead; }
inline u64 dispatch_source_get_data(Source*) { return 1; }
inline void dispatch_resume(id o) {
    if (is_a(o, SourceKind)) {
        Source* s = static_cast<Source*>(o);
        if (s->held && --s->held == 0) arm(s);
        return;
    }
    if (!is_a(o, QueueKind)) return;
    Queue* q = static_cast<Queue*>(o);
    {
        Guard guard(q->lock);
        if (q->held) --q->held;
    }
    pump(q);
}
inline void dispatch_suspend(id o) {
    if (is_a(o, SourceKind)) {
        Source* s = static_cast<Source*>(o);
        if (s->held++ == 0 && s->timer) {
            kill_timer(s->timer);
            let_go(s->timer);
        }
    } else if (is_a(o, QueueKind)) {
        Guard guard(static_cast<Queue*>(o)->lock);
        ++static_cast<Queue*>(o)->held;
    }
}
inline void dispatch_activate(id o) {
    if (is_a(o, SourceKind)) dispatch_resume(o);
}
inline void dispatch_set_target_queue(id, Queue*) {}
inline void dispatch_set_context(id o, void* c) {
    if (is_a(o, SourceKind)) static_cast<Source*>(o)->context = c;
}
inline void* dispatch_get_context(id o) { return is_a(o, SourceKind) ? static_cast<Source*>(o)->context : nullptr; }
inline const void* dispatch_queue_attr_make_with_qos_class(const void* a, u32, i32) { return a; }

}

inline void fire_source(Source* s) {
    if (s->dead) return;
    if (s->handler) gcd::dispatch_async(s->queue, s->handler);
    else if (s->handler_run) gcd::dispatch_async_f(s->queue, s->context, s->handler_run);
}

inline bool perform(Operation* o) {
    if (o->over) return false;
    for (u64 i = 0; o->needs && i < o->needs->count; ++i) wait_for(&static_cast<Operation*>(o->needs->at[i])->over);
    o->runs = true;
    if (!o->cancelled) send<void>(o, SEL_("main"));
    o->runs = false;
    __atomic_store_n(&o->over, 1, __ATOMIC_RELEASE);
    futex_wake(&o->over, 0x7FFFFFFF);
    if (o->after) call_block(o->after);
    return true;
}
MACH_FILL(NSOperation) {
    c.gone([](Operation* o) {
        block_release(o->block);
        block_release(o->after);
        release(o->needs);
        release(o->target);
        release(o->argument);
    });
    c.on("main", [](Operation* self, SEL) {
        if (self->block) call_block(self->block);
        else if (self->target) send<void>(self->target, self->name, self->argument);
    });
    c.on("start", [](Operation* self, SEL) { perform(self); });
    c.on("cancel", [](Operation* self, SEL) { self->cancelled = true; });
    c.on("isCancelled", [](Operation* self, SEL) { return self->cancelled; });
    c.on("isExecuting", [](Operation* self, SEL) { return self->runs; });
    c.on("isFinished", [](Operation* self, SEL) { return self->over != 0; });
    c.on("isReady", [](id, SEL) { return true; });
    c.on("isConcurrent", [](id, SEL) { return false; });
    c.on("isAsynchronous", [](id, SEL) { return false; });
    c.on("waitUntilFinished", [](Operation* self, SEL) { wait_for(&self->over); });
    c.on("addDependency:", [](Operation* self, SEL, id o) {
        if (!self->needs) self->needs = new_list();
        put(self->needs, o);
    });
    c.on("dependencies", [](Operation* self, SEL) -> id { return listed(self->needs); });
    c.on("setCompletionBlock:", [](Operation* self, SEL, void* block) {
        void* old = self->after;
        self->after = block_copy(block);
        block_release(old);
    });
    for (const char* n : { "setQueuePriority:", "setQualityOfService:" }) c.on(n, [](id, SEL, i64) {});
}
MACH_FILL(NSBlockOperation) {
    c.at("blockOperationWithBlock:", [](Class, SEL, void* block) -> id {
        Operation* o = later(make<Operation>(NSBlockOperation));
        o->block = block_copy(block);
        return o;
    });
}
MACH_FILL(NSInvocationOperation) {
    c.on("initWithTarget:selector:object:", [](Operation* self, SEL, id target, SEL name, id argument) -> id {
        self->target = retain(target);
        self->name = name;
        self->argument = retain(argument);
        return self;
    });
}
inline OperationQueue* main_operations() {
    static constinit OperationQueue* one = nullptr;
    if (!one) {
        one = make<OperationQueue>(NSOperationQueue);
        one->queue = &g_main_queue.queue;
        one->group = gcd::dispatch_group_create();
        one->main = true;
        one->most = 1;
    }
    return one;
}
inline void add_operation(OperationQueue* q, Operation* o) {
    retain(o);
    gcd::dispatch_group_async_f(static_cast<Group*>(q->group), static_cast<Queue*>(q->queue), o, [](void* with) {
        send<void>(static_cast<id>(with), SEL_("start"));
        release(static_cast<id>(with));
    });
}
MACH_FILL(NSOperationQueue) {
    c.gone([](OperationQueue* q) {
        release(q->queue);
        release(q->group);
        release(q->title);
    });
    c.at("mainQueue", [](Class, SEL) -> id { return main_operations(); });
    c.at("currentQueue", [](Class, SEL) -> id { return self() == &g_main_thread ? main_operations() : nullptr; });
    c.on("init", [](OperationQueue* self, SEL) -> id {
        self->queue = gcd::dispatch_queue_create("operations", &g_any_queue);
        self->group = gcd::dispatch_group_create();
        self->most = -1;
        return self;
    });
    c.on("addOperation:", [](OperationQueue* self, SEL, Operation* o) { add_operation(self, o); });
    c.on("addOperationWithBlock:", [](OperationQueue* self, SEL, void* block) {
        Operation* o = later(make<Operation>(NSBlockOperation));
        o->block = block_copy(block);
        add_operation(self, o);
    });
    c.on("addOperations:waitUntilFinished:", [](OperationQueue* self, SEL, Array* all, bool wait) {
        for (u64 i = 0; i < all->count; ++i) add_operation(self, static_cast<Operation*>(all->at[i]));
        for (u64 i = 0; wait && i < all->count; ++i) wait_for(&static_cast<Operation*>(all->at[i])->over);
    });
    c.on("waitUntilAllOperationsAreFinished", [](OperationQueue* self, SEL) { gcd::dispatch_group_wait(static_cast<Group*>(self->group), ~0ull); });
    c.on("operationCount", [](OperationQueue* self, SEL) -> u64 { return static_cast<Group*>(self->group)->count; });
    c.on("maxConcurrentOperationCount", [](OperationQueue* self, SEL) -> i64 { return self->most; });
    c.on("setMaxConcurrentOperationCount:", [](OperationQueue* self, SEL, i64 n) {
        self->most = n;
        if (!self->main) static_cast<Queue*>(self->queue)->kind = n == 1 ? QUEUE_SERIAL : QUEUE_TOGETHER;
    });
    c.on("name", [](OperationQueue* self, SEL) -> id { return self->title; });
    c.on("setName:", [](OperationQueue* self, SEL, id s) { assign(self->title, s); });
    c.on("setQualityOfService:", [](id, SEL, i64) {});
    c.on("cancelAllOperations", [](id, SEL) {});
    c.on("setSuspended:", [](OperationQueue* self, SEL, bool held) {
        if (self->main || held == self->held) return;
        self->held = held;
        held ? gcd::dispatch_suspend(self->queue) : gcd::dispatch_resume(self->queue);
    });
}

}
