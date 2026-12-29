#pragma once
#include "objc.hpp"

namespace mach::oc {

struct Str;
Str* text(const char* s);
Str* text_of(const char* f, ...);
const char* bytes_of(const Str* s);
bool is_text(id o);

[[noreturn]] void raise(const char* name, const char* f, ...);
[[noreturn]] void throw_object(id o);
id signature_of(const char* types);
void after(f64 seconds, id target, SEL name, id argument);
void cancel_after(id target, SEL name, id argument, bool every);
void on_main(id target, SEL name, id argument, bool wait);
id value_for_key(id o, Str* key);
void set_value_for_key(id o, id value, Str* key);
id value_for_path(id o, Str* path);
void set_value_for_path(id o, id value, Str* path);

inline id description_of(id o) { return o ? send(o, SEL_("description")) : nullptr; }

/// What a program passes along as `^{ ... }`: a small object with the code first and the kept variables behind it.
struct BlockFacts {
    u64 pad;
    u64 size;
    void (*copy)(void* to, const void* from);
    void (*drop)(const void* of);
};
struct Block : Object {
    i32 flags;
    i32 pad;
    void (*run)();
    BlockFacts* facts;
};
constexpr i32 BLOCK_HELPS = 1 << 25, BLOCK_GLOBAL = 1 << 28;

MACH_KIND_AS(BlockKind, "NSBlock", &NSObject, sizeof(Block))
MACH_KIND_AS(StackBlock, "__NSStackBlock__", &BlockKind, sizeof(Block))
MACH_KIND_AS(HeapBlock, "__NSMallocBlock__", &BlockKind, sizeof(Block))
MACH_KIND_AS(GlobalBlock, "__NSGlobalBlock__", &BlockKind, sizeof(Block))

inline void* block_copy(const void* from) {
    const Block* b = static_cast<const Block*>(from);
    if (!b) return nullptr;
    if (b->isa == &GlobalBlock.plain || (b->flags & BLOCK_GLOBAL)) return const_cast<Block*>(b);
    if (b->isa == &HeapBlock.plain) {
        __atomic_add_fetch(&head_of(const_cast<Block*>(b))->count, 1, __ATOMIC_RELAXED);
        return const_cast<Block*>(b);
    }
    Head* h = static_cast<Head*>(calloc(1, sizeof(Head) + b->facts->size));
    if (!h) List<u8>::refuse_memory();
    h->count = 1;
    Block* to = reinterpret_cast<Block*>(h + 1);
    memcpy(static_cast<void*>(to), b, b->facts->size);
    to->isa = &HeapBlock.plain;
    if (b->flags & BLOCK_HELPS) b->facts->copy(to, b);
    return to;
}
inline void block_release(const void* at) {
    Block* b = static_cast<Block*>(const_cast<void*>(at));
    if (!b || b->isa != &HeapBlock.plain) return;
    if (__atomic_sub_fetch(&head_of(b)->count, 1, __ATOMIC_ACQ_REL)) return;
    if (b->flags & BLOCK_HELPS) b->facts->drop(b);
    (void)dispose(b);
}
template <class T>
T* keep_block(T* b) {
    return static_cast<T*>(block_copy(b));
}
template <class R = void, class... A>
R call_block(void* block, A... a) {
    Block* b = static_cast<Block*>(block);
    return reinterpret_cast<R (*)(Block*, A...)>(b->run)(b, a...);
}

/// A variable marked `__block`: it moves to the heap with the first copy, and everybody follows `at`.
struct Shared {
    void* isa;
    Shared* at;
    volatile i32 flags;
    u32 size;
    void (*keep)(void* to, void* from);
    void (*drop)(void* of);
};
constexpr i32 SHARED_ONE = 2, SHARED_COUNT = 0xFFFE, SHARED_HEAP = 1 << 24, SHARED_HELPS = 1 << 25;
constexpr i32 FIELD_OBJECT = 3, FIELD_BLOCK = 7, FIELD_SHARED = 8, FIELD_WEAK = 16, FIELD_CALLER = 128;

inline Shared* copy_shared(Shared* s) {
    Shared* now = s->at;
    if (now->flags & SHARED_HEAP) {
        __atomic_add_fetch(&now->flags, SHARED_ONE, __ATOMIC_RELAXED);
        return now;
    }
    Shared* to = static_cast<Shared*>(malloc(now->size));
    if (!to) List<u8>::refuse_memory();
    memcpy(to, now, now->size);
    to->flags = (now->flags & ~SHARED_COUNT) | SHARED_HEAP | 2 * SHARED_ONE;
    to->at = to;
    now->at = to;
    if (now->flags & SHARED_HELPS) now->keep(to, now);
    return to;
}
inline void drop_shared(Shared* s) {
    s = s->at;
    if (!(s->flags & SHARED_HEAP) || (__atomic_sub_fetch(&s->flags, SHARED_ONE, __ATOMIC_ACQ_REL) & SHARED_COUNT)) return;
    if (s->flags & SHARED_HELPS) s->drop(s);
    free(s);
}
inline void block_object_assign(void* to, const void* from, i32 how) {
    void* o = const_cast<void*>(from);
    void** at = static_cast<void**>(to);
    if (how & FIELD_CALLER) *at = o;
    else if (how & FIELD_SHARED) *at = copy_shared(static_cast<Shared*>(o));
    else if ((how & 15) == FIELD_BLOCK) *at = block_copy(o);
    else *at = retain(static_cast<id>(o));
}
inline void block_object_dispose(const void* what, i32 how) {
    void* o = const_cast<void*>(what);
    if (how & FIELD_CALLER) return;
    if (how & FIELD_SHARED) drop_shared(static_cast<Shared*>(o));
    else if ((how & 15) == FIELD_BLOCK) block_release(o);
    else release(static_cast<id>(o));
}

MACH_FILL(BlockKind) {
    c.on("copy", [](id self, SEL) -> id { return static_cast<id>(block_copy(self)); });
    c.on("copyWithZone:", [](id self, SEL, void*) -> id { return static_cast<id>(block_copy(self)); });
    c.on("retain", [](id self, SEL) -> id { return static_cast<id>(block_copy(self)); });
    c.on("release", [](id self, SEL) { block_release(self); });
    c.on("autorelease", [](id self, SEL) -> id { return autorelease(self); });
}
MACH_FILL(StackBlock) {}
MACH_FILL(HeapBlock) {}
MACH_FILL(GlobalBlock) {
    c.on("retain", [](id self, SEL) -> id { return self; });
    c.on("release", [](id, SEL) {});
}

inline const char* class_name(id o) { return o ? info_of(o->isa)->name : "nil"; }

MACH_FILL(NSProxy) {
    c.at("alloc", [](Class c, SEL) -> id { return make_object(c); });
    c.at("allocWithZone:", [](Class c, SEL, void*) -> id { return make_object(c); });
    c.at("class", [](Class c, SEL) -> Class { return c; });
    c.at("retain", [](id self, SEL) -> id { return self; });
    c.at("release", [](id, SEL) {});
    c.at("autorelease", [](id self, SEL) -> id { return self; });
    c.at("respondsToSelector:", [](id self, SEL, SEL name) { return answers(self, name); });
    c.on("retain", [](id self, SEL) -> id {
        __atomic_add_fetch(&head_of(self)->count, 1, __ATOMIC_RELAXED);
        return self;
    });
    c.on("release", [](id self, SEL) { release_plain(self); });
    c.on("autorelease", [](id self, SEL) -> id { return autorelease(self); });
    c.on("retainCount", [](id self, SEL) -> u64 { return head_of(self)->count; });
    c.on("dealloc", [](id self, SEL) { dispose(self); });
    c.on("self", [](id self, SEL) -> id { return self; });
    c.on("class", [](id self, SEL) -> Class { return self->isa; });
    c.on("isProxy", [](id, SEL) { return true; });
    c.on("isEqual:", [](id self, SEL, id other) { return self == other; });
    c.on("hash", [](id self, SEL) -> u64 { return lx::at(self) >> 4; });
    c.on("description", [](id self, SEL) -> id { return reinterpret_cast<id>(text_of("<%s: %p>", class_name(self), static_cast<void*>(self))); });
    c.on("methodSignatureForSelector:", [](id, SEL, SEL) -> id { return nullptr; });
    c.on("forwardingTargetForSelector:", [](id, SEL, SEL) -> id { return nullptr; });
    c.on("doesNotRecognizeSelector:", [](id self, SEL, SEL name) { raise("NSInvalidArgumentException", "*** -[%s %s]: method not implemented", class_name(self), name); });
}

MACH_FILL(ProtocolKind) {
    c.on("name", [](Protocol* self, SEL) -> const char* { return self->name; });
    c.on("retain", [](id self, SEL) -> id { return self; });
    c.on("release", [](id, SEL) {});
}

MACH_FILL(NSObject) {
    c.at("load", [](id, SEL) {});
    c.at("initialize", [](id, SEL) {});
    c.at("alloc", [](Class c, SEL) -> id { return make_object(c); });
    c.at("allocWithZone:", [](Class c, SEL, void*) -> id { return send(c, SEL_("alloc")); });
    c.at("new", [](Class c, SEL) -> id { return send(send(c, SEL_("alloc")), SEL_("init")); });
    c.at("class", [](Class c, SEL) -> Class { return c; });
    c.at("superclass", [](Class c, SEL) -> Class { return c->super; });
    c.at("retain", [](id self, SEL) -> id { return self; });
    c.at("release", [](id, SEL) {});
    c.at("autorelease", [](id self, SEL) -> id { return self; });
    c.at("retainCount", [](id, SEL) -> u64 { return ~0ull; });
    c.at("copyWithZone:", [](id self, SEL, void*) -> id { return self; });
    c.at("mutableCopyWithZone:", [](id self, SEL, void*) -> id { return self; });
    c.at("isSubclassOfClass:", [](Class c, SEL, Class of) { return is_a(c, of); });
    c.at("isKindOfClass:", [](Class c, SEL, Class of) { return is_a(c->isa, of); });
    c.at("isMemberOfClass:", [](Class c, SEL, Class of) { return c->isa == of; });
    c.at("isEqual:", [](id self, SEL, id other) { return self == other; });
    c.at("hash", [](id self, SEL) -> u64 { return lx::at(self) >> 4; });
    c.at("self", [](id self, SEL) -> id { return self; });
    c.at("isProxy", [](id, SEL) { return false; });
    c.at("instancesRespondToSelector:", [](Class c, SEL, SEL name) { return entry(c, name) != nullptr; });
    c.at("instanceMethodForSelector:", [](Class c, SEL, SEL name) -> void* {
        const MethodEntry* e = entry(c, name);
        return reinterpret_cast<void*>(e ? e->run : reinterpret_cast<Imp>(mach_forward));
    });
    c.at("instanceMethodSignatureForSelector:", [](Class c, SEL, SEL name) -> id {
        const MethodEntry* e = entry(c, name);
        return e ? signature_of(e->types) : nullptr;
    });
    c.at("conformsToProtocol:", [](Class c, SEL, Protocol* p) { return p && conforms(c, p->name); });
    c.at("respondsToSelector:", [](id self, SEL, SEL name) { return answers(self, name); });
    c.at("resolveInstanceMethod:", [](id, SEL, SEL) { return false; });
    c.at("resolveClassMethod:", [](id, SEL, SEL) { return false; });
    c.at("description", [](Class c, SEL) -> id { return reinterpret_cast<id>(text(info_of(c)->name)); });
    c.at("debugDescription", [](id self, SEL) -> id { return description_of(self); });
    c.at("doesNotRecognizeSelector:", [](Class c, SEL, SEL name) { raise("NSInvalidArgumentException", "+[%s %s]: unrecognized selector sent to class %p", info_of(c)->name, name, static_cast<void*>(c)); });
    c.at("forwardingTargetForSelector:", [](id, SEL, SEL) -> id { return nullptr; });
    c.at("methodSignatureForSelector:", [](id self, SEL, SEL name) -> id {
        const MethodEntry* e = entry(self->isa, name);
        return e ? signature_of(e->types) : nullptr;
    });
    c.at("cancelPreviousPerformRequestsWithTarget:", [](id, SEL, id target) { cancel_after(target, nullptr, nullptr, true); });
    c.at("cancelPreviousPerformRequestsWithTarget:selector:object:", [](id, SEL, id target, SEL name, id argument) { cancel_after(target, name, argument, false); });
    c.at("poseAsClass:", [](id, SEL, Class) {});
    c.at("setVersion:", [](id, SEL, i64) {});
    c.at("version", [](id, SEL) -> i64 { return 0; });
    c.at("accessInstanceVariablesDirectly", [](id, SEL) { return true; });
    c.at("automaticallyNotifiesObserversForKey:", [](id, SEL, id) { return true; });

    c.on("init", [](id self, SEL) -> id { return self; });
    c.on("self", [](id self, SEL) -> id { return self; });
    c.on("class", [](id self, SEL) -> Class { return self->isa; });
    c.on("superclass", [](id self, SEL) -> Class { return self->isa->super; });
    c.on("retain", [](id self, SEL) -> id {
        __atomic_add_fetch(&head_of(self)->count, 1, __ATOMIC_RELAXED);
        return self;
    });
    c.on("release", [](id self, SEL) { release_plain(self); });
    c.on("autorelease", [](id self, SEL) -> id { return autorelease(self); });
    c.on("retainCount", [](id self, SEL) -> u64 { return head_of(self)->count; });
    c.on("dealloc", [](id self, SEL) { dispose(self); });
    c.on("finalize", [](id, SEL) {});
    c.on("zone", [](id, SEL) -> void* { return malloc_default_zone(); });
    c.on("isProxy", [](id, SEL) { return false; });
    c.on("copy", [](id self, SEL) -> id { return send(self, SEL_("copyWithZone:"), static_cast<void*>(nullptr)); });
    c.on("mutableCopy", [](id self, SEL) -> id { return send(self, SEL_("mutableCopyWithZone:"), static_cast<void*>(nullptr)); });
    c.on("isKindOfClass:", [](id self, SEL, Class of) { return is_a(self->isa, of); });
    c.on("isMemberOfClass:", [](id self, SEL, Class of) { return self->isa == of; });
    c.on("respondsToSelector:", [](id self, SEL, SEL name) { return answers(self, name); });
    c.on("conformsToProtocol:", [](id self, SEL, Protocol* p) { return p && conforms(self->isa, p->name); });
    c.on("isEqual:", [](id self, SEL, id other) { return self == other; });
    c.on("hash", [](id self, SEL) -> u64 { return lx::at(self) >> 4; });
    c.on("description", [](id self, SEL) -> id { return reinterpret_cast<id>(text_of("<%s: %p>", class_name(self), static_cast<void*>(self))); });
    c.on("debugDescription", [](id self, SEL) -> id { return description_of(self); });
    c.on("methodForSelector:", [](id self, SEL, SEL name) -> void* { return reinterpret_cast<void*>(find(self, name)); });
    c.on("performSelector:", [](id self, SEL, SEL name) -> id { return send(self, name); });
    c.on("performSelector:withObject:", [](id self, SEL, SEL name, id a) -> id { return send(self, name, a); });
    c.on("performSelector:withObject:withObject:", [](id self, SEL, SEL name, id a, id b) -> id { return send(self, name, a, b); });
    c.on("performSelector:withObject:afterDelay:", [](id self, SEL, SEL name, id a, f64 seconds) { after(seconds, self, name, a); });
    c.on("performSelector:withObject:afterDelay:inModes:", [](id self, SEL, SEL name, id a, f64 seconds, id) { after(seconds, self, name, a); });
    c.on("performSelectorOnMainThread:withObject:waitUntilDone:", [](id self, SEL, SEL name, id a, bool wait) { on_main(self, name, a, wait); });
    c.on("performSelectorOnMainThread:withObject:waitUntilDone:modes:", [](id self, SEL, SEL name, id a, bool wait, id) { on_main(self, name, a, wait); });
    c.on("doesNotRecognizeSelector:", [](id self, SEL, SEL name) { raise("NSInvalidArgumentException", "-[%s %s]: unrecognized selector sent to instance %p", class_name(self), name, static_cast<void*>(self)); });
    c.on("forwardingTargetForSelector:", [](id, SEL, SEL) -> id { return nullptr; });
    c.on("methodSignatureForSelector:", [](id self, SEL, SEL name) -> id {
        const MethodEntry* e = entry(self->isa, name);
        return e ? signature_of(e->types) : nullptr;
    });
    c.on("forwardInvocation:", [](id self, SEL, id call) { send<void>(self, SEL_("doesNotRecognizeSelector:"), send<SEL>(call, SEL_("selector"))); });
    c.on("awakeFromNib", [](id, SEL) {});
    c.on("prepareForInterfaceBuilder", [](id, SEL) {});
    c.on("valueForKey:", [](id self, SEL, Str* key) -> id { return value_for_key(self, key); });
    c.on("setValue:forKey:", [](id self, SEL, id value, Str* key) { set_value_for_key(self, value, key); });
    c.on("valueForKeyPath:", [](id self, SEL, Str* path) -> id { return value_for_path(self, path); });
    c.on("setValue:forKeyPath:", [](id self, SEL, id value, Str* path) { set_value_for_path(self, value, path); });
    c.on("valueForUndefinedKey:", [](id self, SEL, Str* key) -> id { raise("NSUnknownKeyException", "[<%s %p> valueForUndefinedKey:]: this class is not key value coding-compliant for the key %s.", class_name(self), static_cast<void*>(self), bytes_of(key)); });
    c.on("setValue:forUndefinedKey:", [](id self, SEL, id, Str* key) { raise("NSUnknownKeyException", "[<%s %p> setValue:forUndefinedKey:]: this class is not key value coding-compliant for the key %s.", class_name(self), static_cast<void*>(self), bytes_of(key)); });
}

/// The C side of the runtime, as programs and compilers call it.
namespace api {

inline id objc_retain(id o) { return retain(o); }
inline void objc_release(id o) { release(o); }
inline id objc_autorelease(id o) { return autorelease(o); }

id take_returned(id o);
id drop_returned(id o);

/// Whether the code behind a call takes the result over right away: then it is handed across without the pool.
inline bool takes_over(const void* back) {
    const u8* at = static_cast<const u8*>(back);
    if (at[0] != 0x48 || at[1] != 0x89 || at[2] != 0xC7) return false;
    at += 3;
    i32 away;
    u64 to;
    if (at[0] == 0xE8) {
        memcpy(&away, at + 1, 4);
        at += 5 + away;
        if (at[0] != 0xFF || at[1] != 0x25) return false;
        memcpy(&away, at + 2, 4);
        memcpy(&to, at + 6 + away, 8);
    } else if (at[0] == 0xFF && at[1] == 0x15) {
        memcpy(&away, at + 2, 4);
        memcpy(&to, at + 6 + away, 8);
    } else return false;
    return to == reinterpret_cast<u64>(&take_returned) || to == reinterpret_cast<u64>(&drop_returned);
}
[[gnu::noinline]] inline id objc_autorelease_return(id o) {
    if (!o || !takes_over(__builtin_return_address(0))) return autorelease(o);
    self()->handed = o;
    return o;
}
[[gnu::noinline]] inline id objc_retain_autorelease_return(id o) {
    retain(o);
    if (!o || !takes_over(__builtin_return_address(0))) return autorelease(o);
    self()->handed = o;
    return o;
}
inline id take_returned(id o) {
    Thread* t = self();
    if (t->handed != o || !o) return retain(o);
    t->handed = nullptr;
    return o;
}
inline id drop_returned(id o) {
    Thread* t = self();
    if (t->handed != o || !o) return o;
    t->handed = nullptr;
    release(o);
    return o;
}
inline id objc_retain_autorelease(id o) { return autorelease(retain(o)); }
inline void objc_store_strong(id* place, id o) {
    id old = *place;
    if (old == o) return;
    retain(o);
    *place = o;
    release(old);
}
inline id objc_alloc(Class c) { return send(c, SEL_("alloc")); }
inline id objc_alloc_init(Class c) { return send(send(c, SEL_("alloc")), SEL_("init")); }
inline id objc_opt_new(Class c) { return send(c, SEL_("new")); }
inline id objc_opt_self(id o) { return o; }
inline Class objc_opt_class(id o) { return send<Class>(o, SEL_("class")); }
inline signed char objc_opt_is_kind(id o, Class c) { return o && send<bool>(o, SEL_("isKindOfClass:"), c); }
inline signed char objc_opt_responds(id o, SEL name) { return o && send<bool>(o, SEL_("respondsToSelector:"), name); }
inline void objc_destroy_weak(id* place) { store_weak(place, nullptr); }
inline void objc_enumeration_mutation(id o) { raise("NSGenericException", "*** Collection <%s: %p> was mutated while being enumerated.", class_name(o), static_cast<void*>(o)); }

inline id objc_get_property(id o, SEL, i64 at, signed char atomic) {
    id* place = reinterpret_cast<id*>(reinterpret_cast<u8*>(o) + at);
    if (!atomic) return *place;
    id value;
    {
        Guard guard(g_sides.lock);
        value = *place;
        if (value && counted(value)) __atomic_add_fetch(&head_of(value)->count, 1, __ATOMIC_RELAXED);
        else if (value) return value;
    }
    return autorelease(value);
}
inline void objc_set_property(id o, SEL, i64 at, id value, signed char atomic, signed char copy) {
    id* place = reinterpret_cast<id*>(reinterpret_cast<u8*>(o) + at);
    value = copy == 2 ? send(value, SEL_("mutableCopyWithZone:"), static_cast<void*>(nullptr)) : copy ? send(value, SEL_("copyWithZone:"), static_cast<void*>(nullptr)) : retain(value);
    id old;
    if (atomic) {
        Guard guard(g_sides.lock);
        old = *place;
        *place = value;
    } else {
        old = *place;
        *place = value;
    }
    release(old);
}
inline void objc_set_property_atomic(id o, SEL s, id value, i64 at) { objc_set_property(o, s, at, value, 1, 0); }
inline void objc_set_property_nonatomic(id o, SEL s, id value, i64 at) { objc_set_property(o, s, at, value, 0, 0); }
inline void objc_set_property_atomic_copy(id o, SEL s, id value, i64 at) { objc_set_property(o, s, at, value, 1, 1); }
inline void objc_set_property_nonatomic_copy(id o, SEL s, id value, i64 at) { objc_set_property(o, s, at, value, 0, 1); }
inline void objc_copy_struct(void* to, const void* from, i64 bytes, signed char, signed char) {
    Guard guard(g_sides.lock);
    memmove(to, from, static_cast<u64>(bytes));
}

/// `@synchronized` takes one of these; an object keeps its lock for as long as somebody holds it or waits.
struct Turn {
    id object;
    u32 owner;
    u32 depth;
    u32 users;
    volatile u32 word;
    Turn* next;
};
struct Turns {
    Turn* way[WAYS];
    Lock lock;
};
inline constinit Turns g_turns{};
inline i32 objc_sync_enter(id o) {
    if (!o) return 0;
    Turn* t;
    {
        Guard guard(g_turns.lock);
        Turn*& first = g_turns.way[way_of(o)];
        for (t = first; t && t->object != o; t = t->next) {}
        if (!t) t = first = new (malloc(sizeof(Turn))) Turn{ o, 0, 0, 0, 0, first };
        ++t->users;
        if (t->owner == self()->id) {
            ++t->depth;
            return 0;
        }
    }
    Lock& lock = *reinterpret_cast<Lock*>(const_cast<u32*>(&t->word));
    lock.take();
    t->owner = self()->id;
    t->depth = 1;
    return 0;
}
inline i32 objc_sync_exit(id o) {
    if (!o) return 0;
    Guard guard(g_turns.lock);
    for (Turn** at = &g_turns.way[way_of(o)]; *at; at = &(*at)->next) {
        Turn* t = *at;
        if (t->object != o) continue;
        if (t->owner != self()->id) return -1;
        --t->users;
        if (--t->depth) return 0;
        t->owner = 0;
        reinterpret_cast<Lock*>(const_cast<u32*>(&t->word))->give();
        if (t->users) return 0;
        *at = t->next;
        free(t);
        return 0;
    }
    return -1;
}

inline Class objc_get_class(const char* name) { return class_named(name); }
inline Class objc_get_required_class(const char* name) {
    Class c = class_named(name);
    if (!c) not_there(name);
    return c;
}
inline Class objc_get_meta_class(const char* name) {
    Class c = class_named(name);
    return c ? c->isa : nullptr;
}
inline Protocol* objc_get_protocol(const char*) { return nullptr; }
inline const char* class_get_name(Class c) { return c ? info_of(c)->name : "nil"; }
inline Class class_get_superclass(Class c) { return c ? (info_of(c), c->super) : nullptr; }
inline signed char class_is_meta(Class c) { return c && info_of(c)->meta; }
inline u64 class_get_instance_size(Class c) { return c ? info_of(c)->size : 0; }
inline MethodEntry* class_get_instance_method(Class c, SEL name) { return c && name ? const_cast<MethodEntry*>(entry(c, name)) : nullptr; }
inline MethodEntry* class_get_class_method(Class c, SEL name) { return c ? class_get_instance_method(c->isa, name) : nullptr; }
inline Imp class_get_implementation(Class c, SEL name) {
    if (!c) return nullptr;
    const MethodEntry* e = entry(c, name);
    return e ? e->run : reinterpret_cast<Imp>(mach_forward);
}
inline signed char class_responds(Class c, SEL name) { return c && entry(c, name) != nullptr; }
inline signed char class_conforms(Class c, Protocol* p) { return c && p && conforms(c, p->name); }
inline id class_create_instance(Class c, u64 extra) { return c ? make_object(c, extra) : nullptr; }
inline signed char class_add_method(Class c, SEL name, Imp run, const char* types) {
    Info* i = info_of(c);
    Guard guard(g_lock);
    if (has_own(*i, name)) return 0;
    Methods* m = static_cast<Methods*>(calloc(1, sizeof(Methods)));
    m->at = static_cast<MethodEntry*>(malloc(sizeof(MethodEntry)));
    m->count = m->room = 1;
    m->at[0] = { name, strdup(types ? types : ""), run };
    add_methods(*i, m);
    forget_all_locked();
    return 1;
}
inline Imp method_set_implementation(MethodEntry* m, Imp run) {
    if (!m) return nullptr;
    Guard guard(g_lock);
    const Imp old = m->run;
    m->run = run;
    forget_all_locked();
    return old;
}
inline Imp class_replace_method(Class c, SEL name, Imp run, const char* types) {
    Info* i = info_of(c);
    for (Methods* m = i->methods; m; m = m->next)
        for (u32 k = 0; k < m->count; ++k)
            if (m->at[k].name == name) return method_set_implementation(&m->at[k], run);
    class_add_method(c, name, run, types);
    return nullptr;
}
inline void method_exchange(MethodEntry* a, MethodEntry* b) {
    if (!a || !b) return;
    Guard guard(g_lock);
    const Imp run = a->run;
    a->run = b->run;
    b->run = run;
    forget_all_locked();
}
inline Imp method_get_implementation(const MethodEntry* m) { return m ? m->run : nullptr; }
inline SEL method_get_name(const MethodEntry* m) { return m ? m->name : nullptr; }
inline const char* method_get_types(const MethodEntry* m) { return m ? m->types : nullptr; }
inline MethodEntry** class_copy_methods(Class c, u32* count) {
    if (count) *count = 0;
    if (!c) return nullptr;
    u32 n = 0;
    for (const Methods* m = info_of(c)->methods; m; m = m->next) n += m->count;
    if (!n) return nullptr;
    MethodEntry** all = static_cast<MethodEntry**>(malloc((n + 1ull) * sizeof(MethodEntry*)));
    u32 at = 0;
    for (const Methods* m = c->info->methods; m; m = m->next)
        for (u32 i = 0; i < m->count; ++i) all[at++] = &m->at[i];
    all[at] = nullptr;
    if (count) *count = n;
    return all;
}
inline const IvarEntry* class_get_ivar(Class c, const char* name) {
    for (; c && name; c = c->super) {
        const Info* i = info_of(c);
        for (u32 k = 0; i->ivars && k < i->ivars->count; ++k) {
            const IvarEntry* e = reinterpret_cast<const IvarEntry*>(i->ivars->first() + static_cast<u64>(k) * i->ivars->each);
            if (e->name && strcmp(e->name, name) == 0) return e;
        }
        for (u32 k = 0; k < i->own_ivar_count; ++k)
            if (strcmp(i->own_ivars[k].name, name) == 0) return &i->own_ivars[k];
    }
    return nullptr;
}
inline const IvarEntry** class_copy_ivars(Class c, u32* count) {
    if (count) *count = 0;
    const EntryList* l = c ? info_of(c)->ivars : nullptr;
    if (!l || !l->count) return nullptr;
    const IvarEntry** all = static_cast<const IvarEntry**>(malloc((l->count + 1ull) * sizeof(void*)));
    for (u32 k = 0; k < l->count; ++k) all[k] = reinterpret_cast<const IvarEntry*>(l->first() + static_cast<u64>(k) * l->each);
    all[l->count] = nullptr;
    if (count) *count = l->count;
    return all;
}
inline i64 ivar_get_offset(const IvarEntry* i) { return i && i->offset ? *reinterpret_cast<const i32*>(i->offset) : 0; }
inline const char* ivar_get_name(const IvarEntry* i) { return i ? i->name : nullptr; }
inline const char* ivar_get_type(const IvarEntry* i) { return i ? i->type : nullptr; }
inline id object_get_ivar(id o, const IvarEntry* i) { return o && i ? *reinterpret_cast<id*>(reinterpret_cast<u8*>(o) + ivar_get_offset(i)) : nullptr; }
inline void object_set_ivar(id o, const IvarEntry* i, id value) {
    if (o && i) *reinterpret_cast<id*>(reinterpret_cast<u8*>(o) + ivar_get_offset(i)) = value;
}
inline const PropertyEntry* class_get_property(Class c, const char* name) {
    for (; c; c = c->super)
        for (const Link<EntryList>* l = info_of(c)->properties; l; l = l->next)
            for (u32 k = 0; k < l->what->count; ++k) {
                const PropertyEntry* e = reinterpret_cast<const PropertyEntry*>(l->what->first() + static_cast<u64>(k) * l->what->each);
                if (strcmp(e->name, name) == 0) return e;
            }
    return nullptr;
}
inline const PropertyEntry** class_copy_properties(Class c, u32* count) {
    if (count) *count = 0;
    u32 n = 0;
    for (const Link<EntryList>* l = c ? info_of(c)->properties : nullptr; l; l = l->next) n += l->what->count;
    if (!n) return nullptr;
    const PropertyEntry** all = static_cast<const PropertyEntry**>(malloc((n + 1ull) * sizeof(void*)));
    u32 at = 0;
    for (const Link<EntryList>* l = c->info->properties; l; l = l->next)
        for (u32 k = 0; k < l->what->count; ++k) all[at++] = reinterpret_cast<const PropertyEntry*>(l->what->first() + static_cast<u64>(k) * l->what->each);
    all[at] = nullptr;
    if (count) *count = n;
    return all;
}
inline const char* property_get_name(const PropertyEntry* p) { return p->name; }
inline const char* property_get_facts(const PropertyEntry* p) { return p->facts; }

inline Class objc_allocate_pair(Class super, const char* name, u64) {
    if (class_named(name)) return nullptr;
    Info* above = super ? info_of(super) : nullptr;
    ClassRecord* c = static_cast<ClassRecord*>(calloc(2, sizeof(ClassRecord)));
    Info* i = static_cast<Info*>(calloc(2, sizeof(Info)));
    if (!c || !i) return nullptr;
    c[0].isa = &c[1];
    c[0].super = super;
    c[1].isa = super ? super->isa->isa : &c[1];
    c[1].super = super ? super->isa : &c[0];
    for (u32 k = 0; k < 2; ++k) {
        c[k].cache = empty_cache();
        c[k].info = &i[k];
        i[k].name = k ? i[0].name : strdup(name);
        i[k].of = &c[k];
        i[k].plain = &c[0];
        i[k].meta = k == 1;
        i[k].start = i[k].size = k ? sizeof(ClassRecord) : above ? above->size : 8;
        judge(i[k]);
    }
    return c;
}
inline void objc_register_pair(Class c) {
    {
        Guard guard(g_lock);
        c->info->next = g_classes;
        g_classes = c;
    }
    Guard guard(g_named.lock);
    g_named.list.push(c);
}
inline signed char class_add_ivar(Class c, const char* name, u64 bytes, u8 align, const char* type) {
    Info* i = info_of(c);
    const u32 unit = 1u << align;
    const u32 at = (i->size + unit - 1) & ~(unit - 1);
    i->own_ivars = static_cast<IvarEntry*>(realloc(i->own_ivars, (i->own_ivar_count + 1ull) * sizeof(IvarEntry)));
    i->own_ivars[i->own_ivar_count++] = { new (malloc(8)) u64{ at }, strdup(name), strdup(type ? type : ""), align, static_cast<u32>(bytes) };
    i->size = at + static_cast<u32>(bytes);
    return 1;
}
inline signed char class_add_protocol(Class c, Protocol* p) {
    ProtocolList* l = static_cast<ProtocolList*>(malloc(sizeof(ProtocolList) + sizeof(Protocol*)));
    l->count = 1;
    l->at[0] = p;
    add_link(info_of(c)->protocols, l);
    return 1;
}
inline Class object_get_class(id o) { return o ? o->isa : nullptr; }
inline Class object_set_class(id o, Class c) {
    if (!o) return nullptr;
    const Class old = o->isa;
    o->isa = c;
    return old;
}
inline const char* object_get_class_name(id o) { return class_name(o); }
inline signed char object_is_class(id o) { return o && info_of(o->isa)->meta; }
inline SEL sel_register(const char* name) { return name_of(name); }
inline const char* sel_get_name(SEL s) { return s ? s : "<null selector>"; }
inline signed char sel_equal(SEL a, SEL b) { return a == b; }
inline const char* protocol_get_name(const Protocol* p) { return p ? p->name : nullptr; }

/// A method made from a block: the block goes in front and the object moves back by one place.
inline Imp imp_with_block(id block) {
    u8* page = static_cast<u8*>(map_memory(PAGE));
    if (!page) return nullptr;
    const u64 b = lx::at(block_copy(block)), run = reinterpret_cast<u64>(static_cast<Block*>(block)->run);
    const u8 first[] = { 0x48, 0x89, 0xFE, 0x48, 0xBF };
    memcpy(page, first, 5);
    memcpy(page + 5, &b, 8);
    page[13] = 0x48;
    page[14] = 0xB8;
    memcpy(page + 15, &run, 8);
    page[23] = 0xFF;
    page[24] = 0xE0;
    lx::call(lx::MPROTECT, lx::at(page), PAGE, 5);
    return reinterpret_cast<Imp>(page);
}

}

}
