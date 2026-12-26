#pragma once
#include "child.hpp"
#include "console.hpp"
#include "mapping.hpp"
#include "threads.hpp"

namespace pehost {

namespace pool {

constexpr u32 MAX_ITEMS = 64;
constexpr u32 MAX_THREADS = 16;
constexpr u64 IDLE_MS = 2000;
constexpr u64 NEVER = ~0ull;

enum class Kind : u8 { Work, Timer, Wait };

struct Item {
    bool used;
    bool closing;
    Kind kind;
    void* callback;
    void* context;
    u32 pending;
    u32 running;
    u32 result;
    u64 due;
    u32 period;
    u64 handle;
};

struct Environment {
    u32 version;
    u32 padding;
    void* pool;
    void* cleanup_group;
    void* cancel;
    void* race_dll;
    void* activation;
    void* finalization;
    u32 flags;
};

struct Instance {
    u64 module;
    u64 event;
};

struct State {
    Item items[MAX_ITEMS];
    u32 threads;
    u32 idle;
    u32 next;
};

inline State g_pool;

inline void reset() {
    for (Item& i : g_pool.items) i = Item{};
    g_pool.threads = g_pool.idle = g_pool.next = 0;
}

inline u64 now_ms() {
    u64 now = 0;
    sync::monotonic_ms(&now);
    return now;
}

inline Item* item_of(void* p, Kind kind) {
    for (Item& i : g_pool.items)
        if (&i == p) return i.used && !i.closing && i.kind == kind ? &i : nullptr;
    return nullptr;
}

inline void retire(Item& i) {
    if (i.closing && i.pending == 0 && i.running == 0) i = Item{};
}

inline u32 items_left() {
    u32 n = 0;
    for (const Item& i : g_pool.items) n += i.used;
    return n;
}

inline u64 deadline_of(const i64* when) {
    i64 v = *when;
    u64 now = now_ms();
    if (v <= 0) return now + (0 - static_cast<u64>(v) + 9999) / 10000;
    u32 parts[2];
    win32::GetSystemTimeAsFileTime(parts);
    u64 wall = static_cast<u64>(parts[1]) << 32 | parts[0];
    u64 at = static_cast<u64>(v);
    return at <= wall ? now : now + (at - wall + 9999) / 10000;
}

inline u64 collect() {
    u64 nearest = NEVER;
    u64 now = now_ms();
    u64 me = objects::thread_key();
    for (Item& i : g_pool.items) {
        if (!i.used || i.closing) continue;
        if (i.kind == Kind::Wait && i.handle) {
            sync::Object* o = objects::resolve(i.handle);
            bool ready = o && o->kind != sync::OBJ_NONE && objects::ready(*o, me);
            if (ready || !o || i.due <= now) {
                if (ready) {
                    objects::take(*o, me);
                    objects::changed();
                }
                i.result = ready ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
                i.handle = 0;
                i.due = NEVER;
                ++i.pending;
                continue;
            }
        }
        if (i.kind == Kind::Timer && i.due <= now) {
            ++i.pending;
            i.due = i.period ? now + i.period : NEVER;
        }
        if (i.due < nearest) nearest = i.due;
    }
    return nearest == NEVER ? NEVER : nearest - now;
}

inline Item* next_pending() {
    for (u32 k = 0; k < MAX_ITEMS; ++k) {
        u32 at = (g_pool.next + k) % MAX_ITEMS;
        if (!g_pool.items[at].used || g_pool.items[at].pending == 0) continue;
        g_pool.next = at + 1;
        return &g_pool.items[at];
    }
    return nullptr;
}

inline bool start_thread();

inline u32 pending_total() {
    u32 n = 0;
    for (const Item& i : g_pool.items) n += i.used ? i.pending : 0;
    return n;
}

inline bool watching() {
    for (const Item& i : g_pool.items)
        if (i.used && (i.due != NEVER || i.handle)) return true;
    return false;
}

inline bool wants_thread() { return pending_total() > g_pool.idle && g_pool.threads < MAX_THREADS; }

inline bool wants_watcher() { return g_pool.idle == 0 && g_pool.threads < MAX_THREADS && watching(); }

inline void run(Item& item, Kind kind, void* callback, void* context, u32 result) {
    Instance instance{ 0, 0 };
    if (kind == Kind::Wait) reinterpret_cast<void(PEHOST_WINAPI*)(Instance*, void*, Item*, u32)>(callback)(&instance, context, &item, result);
    else reinterpret_cast<void(PEHOST_WINAPI*)(Instance*, void*, Item*)>(callback)(&instance, context, &item);
    if (instance.event) win32::SetEvent(instance.event);
    {
        sync::Host guard;
        --item.running;
        retire(item);
        objects::changed();
    }
    if (instance.module) win32::FreeLibrary(instance.module);
}

PEHOST_WINAPI inline u32 thread_main(void*) {
    u64 idle_since = NEVER;
    for (;;) {
        u32 epoch = sync::load(&objects::table().epoch);
        Item* item = nullptr;
        Item copy{};
        u64 timeout = NEVER;
        bool more = false;
        {
            sync::Host guard;
            timeout = collect();
            item = next_pending();
            if (item) {
                --item->pending;
                ++item->running;
                copy = *item;
                more = wants_thread() || wants_watcher();
            } else {
                u64 now = now_ms();
                if (idle_since == NEVER) idle_since = now;
                bool spare = g_pool.threads > 1 || items_left() == 0;
                if (spare && now - idle_since >= IDLE_MS) {
                    --g_pool.threads;
                    return 0;
                }
                if (spare && timeout > IDLE_MS - (now - idle_since)) timeout = IDLE_MS - (now - idle_since);
                ++g_pool.idle;
            }
        }
        if (item) {
            idle_since = NEVER;
            if (more) start_thread();
            run(*item, copy.kind, copy.callback, copy.context, copy.result);
            continue;
        }
        sync::block(&objects::table().epoch, epoch, timeout == NEVER ? sync::FOREVER : timeout);
        sync::Host guard;
        --g_pool.idle;
    }
}

inline bool start_thread() {
    {
        sync::Host guard;
        if (g_pool.threads >= MAX_THREADS) return true;
        ++g_pool.threads;
    }
    u64 handle = win32::CreateThread(nullptr, 0, reinterpret_cast<void*>(&thread_main), nullptr, 0, nullptr);
    if (handle) {
        objects::close(handle);
        return true;
    }
    sync::Host guard;
    --g_pool.threads;
    return false;
}

inline Item* create(Kind kind, void* callback, void* context, const Environment* environment) {
    if (!callback) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return nullptr;
    }
    if (environment && (environment->pool || environment->cleanup_group || environment->finalization)) {
        set_last_error(ERROR_NOT_SUPPORTED);
        return nullptr;
    }
    Item* made = nullptr;
    bool first = false;
    {
        sync::Host guard;
        for (Item& i : g_pool.items) {
            if (i.used) continue;
            i = Item{ true, false, kind, callback, context, 0, 0, 0, NEVER, 0, 0 };
            made = &i;
            break;
        }
        first = g_pool.threads == 0;
    }
    if (made && first && !start_thread()) {
        sync::Host guard;
        *made = Item{};
        made = nullptr;
    }
    if (!made) set_last_error(ERROR_NOT_ENOUGH_MEMORY);
    return made;
}

inline void close(void* p, Kind kind) {
    sync::Host guard;
    Item* i = item_of(p, kind);
    if (!i) return;
    i->closing = true;
    i->due = NEVER;
    i->handle = 0;
    retire(*i);
    objects::changed();
}

inline void settle(void* p, Kind kind, bool cancel) {
    for (;;) {
        u32 epoch = sync::load(&objects::table().epoch);
        {
            sync::Host guard;
            Item* i = item_of(p, kind);
            if (!i) return;
            if (cancel) i->pending = 0;
            if (i->pending == 0 && i->running == 0) return;
        }
        sync::block(&objects::table().epoch, epoch, sync::FOREVER);
    }
}

}

namespace win32 {

PEHOST_WINAPI inline void* CreateThreadpoolWork(void* callback, void* context, const pool::Environment* environment) {
    return pool::create(pool::Kind::Work, callback, context, environment);
}

PEHOST_WINAPI inline void* CreateThreadpoolTimer(void* callback, void* context, const pool::Environment* environment) {
    return pool::create(pool::Kind::Timer, callback, context, environment);
}

PEHOST_WINAPI inline void* CreateThreadpoolWait(void* callback, void* context, const pool::Environment* environment) {
    return pool::create(pool::Kind::Wait, callback, context, environment);
}

PEHOST_WINAPI inline void SubmitThreadpoolWork(void* work) {
    bool more;
    {
        sync::Host guard;
        pool::Item* i = pool::item_of(work, pool::Kind::Work);
        if (!i) return;
        ++i->pending;
        more = pool::wants_thread();
        objects::changed();
    }
    if (more) pool::start_thread();
}

PEHOST_WINAPI inline void SetThreadpoolTimer(void* timer, const i64* due, u32 period, u32) {
    bool more;
    {
        sync::Host guard;
        pool::Item* i = pool::item_of(timer, pool::Kind::Timer);
        if (!i) return;
        i->due = due ? pool::deadline_of(due) : pool::NEVER;
        i->period = due ? period : 0;
        more = pool::wants_watcher();
        objects::changed();
    }
    if (more) pool::start_thread();
}

PEHOST_WINAPI inline void SetThreadpoolWait(void* wait, u64 handle, const i64* timeout) {
    bool more;
    {
        sync::Host guard;
        pool::Item* i = pool::item_of(wait, pool::Kind::Wait);
        if (!i) return;
        if (handle && !objects::resolve(handle)) {
            set_last_error(ERROR_INVALID_HANDLE);
            handle = 0;
        }
        i->handle = handle;
        i->due = handle && timeout ? pool::deadline_of(timeout) : pool::NEVER;
        more = pool::wants_watcher();
        objects::changed();
    }
    if (more) pool::start_thread();
}

PEHOST_WINAPI inline void WaitForThreadpoolWorkCallbacks(void* work, i32 cancel) { pool::settle(work, pool::Kind::Work, cancel != 0); }

PEHOST_WINAPI inline void WaitForThreadpoolTimerCallbacks(void* timer, i32 cancel) { pool::settle(timer, pool::Kind::Timer, cancel != 0); }

PEHOST_WINAPI inline void WaitForThreadpoolWaitCallbacks(void* wait, i32 cancel) { pool::settle(wait, pool::Kind::Wait, cancel != 0); }

PEHOST_WINAPI inline void CloseThreadpoolWork(void* work) { pool::close(work, pool::Kind::Work); }

PEHOST_WINAPI inline void CloseThreadpoolTimer(void* timer) { pool::close(timer, pool::Kind::Timer); }

PEHOST_WINAPI inline void CloseThreadpoolWait(void* wait) { pool::close(wait, pool::Kind::Wait); }

PEHOST_WINAPI inline void FreeLibraryWhenCallbackReturns(pool::Instance* instance, u64 module) { instance->module = module; }

PEHOST_WINAPI inline void SetEventWhenCallbackReturns(pool::Instance* instance, u64 event) { instance->event = event; }

}

inline const ImportTable* kernel32p_table() {
#define PEHOST_P(name) { "kernel32.dll", #name, reinterpret_cast<void*>(&win32::name) }
    static const Import items[] = {
        PEHOST_P(CreateThreadpoolWork), PEHOST_P(CreateThreadpoolTimer), PEHOST_P(CreateThreadpoolWait), PEHOST_P(SubmitThreadpoolWork),
        PEHOST_P(SetThreadpoolTimer), PEHOST_P(SetThreadpoolWait), PEHOST_P(WaitForThreadpoolWorkCallbacks), PEHOST_P(WaitForThreadpoolTimerCallbacks),
        PEHOST_P(WaitForThreadpoolWaitCallbacks), PEHOST_P(CloseThreadpoolWork), PEHOST_P(CloseThreadpoolTimer), PEHOST_P(CloseThreadpoolWait),
        PEHOST_P(FreeLibraryWhenCallbackReturns), PEHOST_P(SetEventWhenCallbackReturns),
    };
#undef PEHOST_P
    static const ImportTable table{ items, sizeof(items) / sizeof(items[0]), kernel32c_table() };
    return &table;
}

}
