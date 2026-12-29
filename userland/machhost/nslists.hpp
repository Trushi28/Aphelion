#pragma once
#include "nstext.hpp"

#pragma GCC push_options
#pragma GCC optimize("O2")
namespace mach::oc {

/// Begins like the constant arrays a compiler writes.
struct Array : Object {
    u64 count;
    id* at;
    u64 room;
    u64 changes;
};
struct Entry {
    id key;
    id value;
    u64 hash;
};
/// Dictionaries and sets: entries in the order they came, found through a table of their places.
struct Dict : Object {
    u64 pad;
    u64 count;
    Entry* at;
    u32* index;
    u64 used;
    u64 slots;
    u64 changes;
};
/// A dictionary the compiler wrote; the first look into it makes one of ours.
struct ConstantDict : Object {
    u64 how;
    u64 count;
    id const* keys;
    id const* values;
};
struct Walker : Object {
    id list;
    u64 at;
    i32 how;
};
struct Indexes : Object {
    List<Range> parts;
};
struct IndexPath : Object {
    List<u64> parts;
};
struct SortRule : Object {
    Str* key;
    bool up;
    SEL name;
    void* block;
};
struct Walk {
    u64 state;
    id* items;
    u64* changes;
    u64 extra[5];
};

MACH_KIND(NSArray, NSObject, Array)
MACH_KIND(NSMutableArray, NSArray, Array)
MACH_KIND(NSDictionary, NSObject, Dict)
MACH_KIND(NSMutableDictionary, NSDictionary, Dict)
MACH_KIND(NSSet, NSObject, Dict)
MACH_KIND_AS(ConstantArray, "NSConstantArray", &NSArray, 24)
MACH_KIND_AS(ConstantDictionary, "NSConstantDictionary", &NSDictionary, sizeof(ConstantDict))
MACH_KIND(NSMutableSet, NSSet, Dict)
MACH_KIND(NSCountedSet, NSMutableSet, Dict)
MACH_KIND(NSOrderedSet, NSArray, Array)
MACH_KIND(NSEnumerator, NSObject, Walker)
MACH_KIND(NSIndexSet, NSObject, Indexes)
MACH_KIND(NSMutableIndexSet, NSIndexSet, Indexes)
MACH_KIND(NSIndexPath, NSObject, IndexPath)
MACH_KIND(NSSortDescriptor, NSObject, SortRule)

inline bool equal(id a, id b) {
    if (a == b) return true;
    if (!a || !b) return false;
    if (is_text(a) && is_text(b)) return same(static_cast<Str*>(a), static_cast<Str*>(b));
    return send<bool>(a, SEL_("isEqual:"), b);
}
inline u64 hash_of(id o) { return is_text(o) ? hash_of(static_cast<Str*>(o)) : send<u64>(o, SEL_("hash")); }

inline void put(Array* a, u64 where, id o) {
    if (!o) raise("NSInvalidArgumentException", "*** -[__NSArrayM insertObject:atIndex:]: object cannot be nil");
    if (where > a->count) raise("NSRangeException", "*** -[__NSArrayM insertObject:atIndex:]: index %llu beyond bounds [0 .. %lld]", where, static_cast<i64>(a->count) - 1);
    if (a->count == a->room) {
        a->room = a->room ? a->room * 2 : 8;
        a->at = static_cast<id*>(realloc(a->at, a->room * sizeof(id)));
        if (!a->at) List<u8>::refuse_memory();
    }
    memmove(a->at + where + 1, a->at + where, (a->count - where) * sizeof(id));
    a->at[where] = retain(o);
    ++a->count;
    ++a->changes;
}
inline void put(Array* a, id o) { put(a, a->count, o); }
inline void take_out(Array* a, u64 where) {
    if (where >= a->count) raise("NSRangeException", "*** -[__NSArrayM removeObjectAtIndex:]: index %llu beyond bounds [0 .. %lld]", where, static_cast<i64>(a->count) - 1);
    id old = a->at[where];
    memmove(a->at + where, a->at + where + 1, (a->count - where - 1) * sizeof(id));
    --a->count;
    ++a->changes;
    release(old);
}
inline void clear(Array* a) {
    while (a->count) take_out(a, a->count - 1);
}
inline Array* new_array(id const* from, u64 count) {
    Array* a = make<Array>(NSArray);
    a->at = count ? static_cast<id*>(malloc(count * sizeof(id))) : nullptr;
    a->room = a->count = count;
    for (u64 i = 0; i < count; ++i) {
        if (!from[i]) raise("NSInvalidArgumentException", "*** -[__NSPlaceholderArray initWithObjects:count:]: attempt to insert nil object from objects[%llu]", i);
        a->at[i] = retain(from[i]);
    }
    return a;
}
inline Array* new_list() { return make<Array>(NSMutableArray); }
inline id item(const Array* a, u64 i) {
    if (i >= a->count) raise("NSRangeException", "*** -[__NSArrayI objectAtIndex:]: index %llu beyond bounds [0 .. %lld]", i, static_cast<i64>(a->count) - 1);
    return a->at[i];
}
inline u64 place_of(const Array* a, id o, bool same_one = false) {
    for (u64 i = 0; i < a->count; ++i)
        if (a->at[i] == o || (!same_one && equal(a->at[i], o))) return i;
    return NOT_FOUND;
}

constexpr u32 EMPTY = 0, DELETED = ~0u;

inline u32* slot_of(const Dict* d, id key, u64 hash) {
    if (!d->slots) return nullptr;
    for (u64 i = hash % d->slots;; i = (i + 1) % d->slots) {
        u32& s = d->index[i];
        if (s == EMPTY) return nullptr;
        if (s == DELETED) continue;
        const Entry& e = d->at[s - 1];
        if (e.hash == hash && equal(e.key, key)) return &s;
    }
}
inline const Dict* opened(const Dict* d);
inline Entry* entry_of(const Dict* d, id key) {
    if (!d || !key || !d->count) return nullptr;
    d = opened(d);
    const u32* s = slot_of(d, key, hash_of(key));
    return s ? &d->at[*s - 1] : nullptr;
}
inline id value_of(const Dict* d, id key) {
    const Entry* e = entry_of(d, key);
    return e ? e->value : nullptr;
}
inline id value_of(const Dict* d, const char* key) { return value_of(d, text(key)); }

inline void rebuild(Dict* d, u64 slots) {
    u64 n = 0;
    for (u64 i = 0; i < d->used; ++i)
        if (d->at[i].key) d->at[n++] = d->at[i];
    d->used = n;
    if (slots != d->slots) {
        free(d->index);
        d->index = static_cast<u32*>(malloc(slots * 4));
        d->at = static_cast<Entry*>(realloc(d->at, slots * sizeof(Entry)));
        if (!d->index || !d->at) List<u8>::refuse_memory();
        d->slots = slots;
    }
    memset(d->index, 0, slots * 4);
    for (u64 i = 0; i < n; ++i) {
        u64 at = d->at[i].hash % slots;
        while (d->index[at]) at = (at + 1) % slots;
        d->index[at] = static_cast<u32>(i + 1);
    }
}
inline void put(Dict* d, id key, id value, bool copies = true) {
    if (!key) raise("NSInvalidArgumentException", "*** -[__NSDictionaryM setObject:forKey:]: key cannot be nil");
    const u64 hash = hash_of(key);
    ++d->changes;
    if (const u32* s = slot_of(d, key, hash)) {
        Entry& e = d->at[*s - 1];
        id old = e.value;
        e.value = retain(value);
        release(old);
        return;
    }
    if ((d->used + 1) * 3 > d->slots * 2) rebuild(d, d->count * 3 + 3 > d->slots * 2 ? (d->slots ? d->slots * 2 : 8) : d->slots);
    u64 at = hash % d->slots;
    while (d->index[at] != EMPTY && d->index[at] != DELETED) at = (at + 1) % d->slots;
    d->at[d->used] = { copies ? send(key, SEL_("copyWithZone:"), static_cast<void*>(nullptr)) : retain(key), retain(value), hash };
    d->index[at] = static_cast<u32>(++d->used);
    ++d->count;
}
inline void take_out(Dict* d, id key) {
    if (!key || !d->count) return;
    u32* s = slot_of(d, key, hash_of(key));
    if (!s) return;
    Entry& e = d->at[*s - 1];
    const Entry old = e;
    e = {};
    *s = DELETED;
    --d->count;
    ++d->changes;
    release(old.key);
    release(old.value);
}
inline void clear(Dict* d) {
    for (u64 i = 0; i < d->used; ++i) {
        const Entry old = d->at[i];
        d->at[i] = {};
        release(old.key);
        release(old.value);
    }
    d->used = d->count = 0;
    ++d->changes;
    if (d->slots) memset(d->index, 0, d->slots * 4);
}
inline Dict* new_dict(Kind& k = NSMutableDictionary) { return make<Dict>(k); }
inline void put(Dict* d, const char* key, id value) {
    if (value) put(d, text(key), value);
}
inline const Dict* opened(const Dict* d) {
    if (!d || d->isa != &ConstantDictionary.plain) return d;
    static constinit u64 key = 0;
    const ConstantDict* c = reinterpret_cast<const ConstantDict*>(d);
    const id o = const_cast<Dict*>(d);
    if (id had = tied(o, &key)) return static_cast<Dict*>(had);
    Dict* fresh = later(new_dict(NSDictionary));
    for (u64 i = 0; i < c->count; ++i) put(fresh, c->keys[i], c->values[i], false);
    tie(o, &key, fresh, 1);
    return static_cast<Dict*>(tied(o, &key));
}
template <class Each>
void each(const Dict* d, Each run) {
    d = opened(d);
    for (u64 i = 0; d && i < d->used; ++i)
        if (d->at[i].key) run(d->at[i].key, d->at[i].value);
}
inline Array* keys_of(const Dict* d) {
    Array* a = later(new_list());
    each(d, [&](id k, id) { put(a, k); });
    return a;
}

/// Anything that can be gone through, as a list of its own.
inline Array* listed(id o) {
    if (!o) return later(new_array(nullptr, 0));
    if (is_a(o, NSArray)) return later(new_array(static_cast<Array*>(o)->at, static_cast<Array*>(o)->count));
    if (is_a(o, NSSet) || is_a(o, NSDictionary)) return keys_of(static_cast<Dict*>(o));
    Array* a = later(new_list());
    for (id next; (next = send(o, SEL_("nextObject")));) put(a, next);
    return a;
}

inline Walker* new_walker(id list, i32 how) {
    Walker* w = later(make<Walker>(NSEnumerator));
    w->list = retain(list);
    w->how = how;
    return w;
}

template <class Order>
void sort(id* at, u64 count, Order order) {
    if (count < 2) return;
    id* spare = static_cast<id*>(malloc(count * sizeof(id)));
    for (u64 width = 1; width < count; width *= 2) {
        for (u64 i = 0; i < count; i += 2 * width) {
            u64 a = i, b = least(i + width, count);
            const u64 a_end = b, b_end = least(i + 2 * width, count);
            for (u64 k = i; k < b_end; ++k) spare[k] = b >= b_end || (a < a_end && order(at[a], at[b]) <= 0) ? at[a++] : at[b++];
        }
        memcpy(at, spare, count * sizeof(id));
    }
    free(spare);
}
inline i64 by_rules(const Array* rules, id a, id b) {
    for (u64 i = 0; i < rules->count; ++i) {
        const SortRule* r = static_cast<SortRule*>(rules->at[i]);
        const id x = r->key ? send(a, SEL_("valueForKeyPath:"), r->key) : a, y = r->key ? send(b, SEL_("valueForKeyPath:"), r->key) : b;
        const i64 way = r->block ? call_block<i64>(r->block, x, y) : !x ? (y ? -1 : 0) : send<i64>(x, r->name, y);
        if (way) return r->up ? way : -way;
    }
    return 0;
}

inline void indent(Str* to, u64 deep) { append(to, text_of("%*s", static_cast<i32>(deep * 4), "")); }
inline Str* quoted(id o) {
    Str* s = reinterpret_cast<Str*>(description_of(o));
    bool plain = s->count != 0;
    for (u64 i = 0; plain && i < s->count; ++i) {
        const u32 u = unit(s, i);
        plain = (u >= '0' && u <= '9') || (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z');
    }
    if (plain) return s;
    Str* to = later(new_text(NSMutableString, s->count + 2));
    append(to, text("\""));
    for (u64 i = 0; i < s->count; ++i) {
        const u16 u = unit(s, i);
        if (u == '"' || u == '\\') append(to, text("\\"));
        if (u == '\n') append(to, text("\\n"));
        else if (u >= 128) append(to, text_of("\\U%04x", u));
        else splice(to, to->count, 0, &u, 1);
    }
    append(to, text("\""));
    return to;
}
inline Str* describe(id o, u64 deep) {
    if (!is_a(o, NSArray) && !is_a(o, NSDictionary) && !is_a(o, NSSet)) return quoted(o);
    Str* s = later(new_text(NSMutableString, 64));
    const bool pairs = is_a(o, NSDictionary), set = is_a(o, NSSet);
    append(s, text(pairs ? "{\n" : set ? "{(\n" : "(\n"));
    if (pairs) {
        Array* keys = keys_of(static_cast<Dict*>(o));
        sort(keys->at, keys->count, [](id a, id b) { return is_text(a) && is_text(b) ? compare(static_cast<Str*>(a), static_cast<Str*>(b), 0) : 0; });
        for (u64 i = 0; i < keys->count; ++i) {
            indent(s, deep + 1);
            append(s, quoted(keys->at[i]));
            append(s, text(" = "));
            id v = value_of(static_cast<Dict*>(o), keys->at[i]);
            if (is_a(v, NSArray) || is_a(v, NSDictionary)) append(s, text("    "));
            append(s, describe(v, deep + 1));
            append(s, text(";\n"));
        }
    } else {
        const Array* all = listed(o);
        for (u64 i = 0; i < all->count; ++i) {
            indent(s, deep + 1);
            append(s, describe(all->at[i], deep + 1));
            append(s, text(i + 1 < all->count ? ",\n" : "\n"));
        }
    }
    indent(s, deep);
    append(s, text(pairs ? "}" : set ? ")}" : ")"));
    return s;
}

inline u64 walk(id* at, u64 count, u64* changes, Walk* w) {
    if (w->state) return 0;
    w->state = 1;
    w->items = at;
    w->changes = changes;
    return count;
}

/// The arguments of `...Objects: a, b, c, nil`.
struct Several {
    List<id> list;
    Several(id first, VaList args) {
        for (id o = first; o; o = __builtin_va_arg(args, id)) list.push(o);
    }
    ~Several() { list.drop(); }
    Several(const Several&) = delete;
    Several& operator=(const Several&) = delete;
};

MACH_FILL(NSArray) {
    c.gone([](Array* a) {
        for (u64 i = 0; i < a->count; ++i) release(a->at[i]);
        free(a->at);
    });
    c.at("array", [](Class c, SEL) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("init"))); });
    c.at("arrayWithObject:", [](Class c, SEL, id o) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithObjects:count:"), &o, u64{ 1 })); });
    c.at("arrayWithArray:", [](Class c, SEL, id o) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithArray:"), o)); });
    c.at("arrayWithObjects:count:", [](Class c, SEL, id* at, u64 n) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithObjects:count:"), at, n)); });
    {
        struct Listed {
            static id run(Class k, SEL, id first, ...) {
                VaList args;
                __builtin_va_start(args, first);
                const Several all(first, args);
                __builtin_va_end(args);
                return autorelease(send(send(k, SEL_("alloc")), SEL_("initWithObjects:count:"), all.list.at, all.list.count));
            }
        };
        add_method(c.kind.meta_facts, SEL_("arrayWithObjects:"), "@@:@", reinterpret_cast<Imp>(&Listed::run));
    }
    c.on("initWithObjects:count:", [](Array* self, SEL, id* at, u64 n) -> id {
        for (u64 i = 0; i < n; ++i) {
            if (!at[i]) raise("NSInvalidArgumentException", "*** -[__NSPlaceholderArray initWithObjects:count:]: attempt to insert nil object from objects[%llu]", i);
            put(self, at[i]);
        }
        return self;
    });
    {
        struct Listed {
            static id run(Array* self, SEL, id first, ...) {
                VaList args;
                __builtin_va_start(args, first);
                const Several all(first, args);
                __builtin_va_end(args);
                for (id o : all.list) put(self, o);
                return self;
            }
        };
        add_method(c.kind.facts, SEL_("initWithObjects:"), "@@:@", reinterpret_cast<Imp>(&Listed::run));
    }
    c.on("initWithArray:", [](Array* self, SEL, id from) -> id {
        const Array* o = listed(from);
        for (u64 i = 0; i < o->count; ++i) put(self, o->at[i]);
        return self;
    });
    c.on("initWithArray:copyItems:", [](Array* self, SEL, Array* o, bool copies) -> id {
        for (u64 i = 0; o && i < o->count; ++i) put(self, copies ? autorelease(send(o->at[i], SEL_("copy"))) : o->at[i]);
        return self;
    });
    c.on("copyWithZone:", [](Array* self, SEL, void*) -> id { return is_a(self, NSMutableArray) ? static_cast<id>(new_array(self->at, self->count)) : retain(self); });
    c.on("mutableCopyWithZone:", [](Array* self, SEL, void*) -> id {
        Array* a = new_list();
        for (u64 i = 0; i < self->count; ++i) put(a, self->at[i]);
        return a;
    });
    c.on("count", [](Array* self, SEL) -> u64 { return self->count; });
    c.on("objectAtIndex:", [](Array* self, SEL, u64 i) -> id { return item(self, i); });
    c.on("objectAtIndexedSubscript:", [](Array* self, SEL, u64 i) -> id { return item(self, i); });
    c.on("firstObject", [](Array* self, SEL) -> id { return self->count ? self->at[0] : nullptr; });
    c.on("lastObject", [](Array* self, SEL) -> id { return self->count ? self->at[self->count - 1] : nullptr; });
    c.on("containsObject:", [](Array* self, SEL, id o) { return place_of(self, o) != NOT_FOUND; });
    c.on("indexOfObject:", [](Array* self, SEL, id o) -> u64 { return place_of(self, o); });
    c.on("indexOfObjectIdenticalTo:", [](Array* self, SEL, id o) -> u64 { return place_of(self, o, true); });
    c.on("indexOfObject:inRange:", [](Array* self, SEL, id o, Range r) -> u64 {
        for (u64 i = r.at; i < r.at + r.count && i < self->count; ++i)
            if (equal(self->at[i], o)) return i;
        return NOT_FOUND;
    });
    c.on("indexOfObjectPassingTest:", [](Array* self, SEL, void* block) -> u64 {
        signed char stop = 0;
        for (u64 i = 0; i < self->count && !stop; ++i)
            if (call_block<bool>(block, self->at[i], i, &stop)) return i;
        return NOT_FOUND;
    });
    c.on("indexesOfObjectsPassingTest:", [](Array* self, SEL, void* block) -> id {
        Indexes* s = later(make<Indexes>(NSMutableIndexSet));
        signed char stop = 0;
        for (u64 i = 0; i < self->count && !stop; ++i)
            if (call_block<bool>(block, self->at[i], i, &stop)) send<void>(s, SEL_("addIndex:"), i);
        return s;
    });
    c.on("objectsAtIndexes:", [](Array* self, SEL, Indexes* which) -> id {
        Array* a = later(new_list());
        for (const Range& r : which->parts)
            for (u64 i = r.at; i < r.at + r.count; ++i) put(a, item(self, i));
        return a;
    });
    c.on("subarrayWithRange:", [](Array* self, SEL, Range r) -> id {
        if (r.at > self->count || r.count > self->count - r.at) raise("NSRangeException", "*** -[NSArray subarrayWithRange:]: range {%llu, %llu} extends beyond bounds [0 .. %lld]", r.at, r.count, static_cast<i64>(self->count) - 1);
        return later(new_array(self->at + r.at, r.count));
    });
    c.on("arrayByAddingObject:", [](Array* self, SEL, id o) -> id {
        Array* a = later(new_list());
        for (u64 i = 0; i < self->count; ++i) put(a, self->at[i]);
        put(a, o);
        return a;
    });
    c.on("arrayByAddingObjectsFromArray:", [](Array* self, SEL, Array* o) -> id {
        Array* a = later(new_list());
        for (u64 i = 0; i < self->count; ++i) put(a, self->at[i]);
        for (u64 i = 0; o && i < o->count; ++i) put(a, o->at[i]);
        return a;
    });
    c.on("componentsJoinedByString:", [](Array* self, SEL, Str* by) -> id {
        Str* s = later(new_text(NSMutableString, 32));
        for (u64 i = 0; i < self->count; ++i) {
            if (i) append(s, by);
            append(s, reinterpret_cast<Str*>(description_of(self->at[i])));
        }
        return s;
    });
    c.on("isEqualToArray:", [](id self, SEL, id o) { return send<bool>(self, SEL_("isEqual:"), o); });
    c.on("isEqual:", [](Array* self, SEL, id other) {
        const Array* o = static_cast<Array*>(other);
        if (!is_a(other, NSArray) || o->count != self->count) return false;
        for (u64 i = 0; i < self->count; ++i)
            if (!equal(self->at[i], o->at[i])) return false;
        return true;
    });
    c.on("hash", [](Array* self, SEL) -> u64 { return self->count; });
    c.on("description", [](id self, SEL) -> id { return describe(self, 0); });
    c.on("descriptionWithLocale:", [](id self, SEL, id) -> id { return describe(self, 0); });
    c.on("descriptionWithLocale:indent:", [](id self, SEL, id, u64 deep) -> id { return describe(self, deep); });
    c.on("objectEnumerator", [](id self, SEL) -> id { return new_walker(self, 1); });
    c.on("reverseObjectEnumerator", [](id self, SEL) -> id {
        Walker* w = new_walker(self, -1);
        w->at = static_cast<Array*>(self)->count;
        return w;
    });
    c.on("countByEnumeratingWithState:objects:count:", [](Array* self, SEL, Walk* w, id*, u64) -> u64 { return walk(self->at, self->count, &self->changes, w); });
    c.on("makeObjectsPerformSelector:", [](Array* self, SEL, SEL name) {
        const Array* all = listed(self);
        for (u64 i = 0; i < all->count; ++i) send<void>(all->at[i], name);
    });
    c.on("makeObjectsPerformSelector:withObject:", [](Array* self, SEL, SEL name, id a) {
        const Array* all = listed(self);
        for (u64 i = 0; i < all->count; ++i) send<void>(all->at[i], name, a);
    });
    c.on("enumerateObjectsUsingBlock:", [](Array* self, SEL, void* block) {
        signed char stop = 0;
        for (u64 i = 0; i < self->count && !stop; ++i) call_block(block, self->at[i], i, &stop);
    });
    c.on("enumerateObjectsWithOptions:usingBlock:", [](Array* self, SEL, u64 how, void* block) {
        signed char stop = 0;
        for (u64 i = 0; i < self->count && !stop; ++i) {
            const u64 k = how & 2 ? self->count - 1 - i : i;
            call_block(block, self->at[k], k, &stop);
        }
    });
    c.on("sortedArrayUsingSelector:", [](Array* self, SEL, SEL name) -> id {
        Array* a = later(new_array(self->at, self->count));
        sort(a->at, a->count, [&](id x, id y) { return send<i64>(x, name, y); });
        return a;
    });
    c.on("sortedArrayUsingComparator:", [](Array* self, SEL, void* block) -> id {
        Array* a = later(new_array(self->at, self->count));
        sort(a->at, a->count, [&](id x, id y) { return call_block<i64>(block, x, y); });
        return a;
    });
    c.on("sortedArrayWithOptions:usingComparator:", [](Array* self, SEL, u64, void* block) -> id {
        Array* a = later(new_array(self->at, self->count));
        sort(a->at, a->count, [&](id x, id y) { return call_block<i64>(block, x, y); });
        return a;
    });
    c.on("sortedArrayUsingFunction:context:", [](Array* self, SEL, i64 (*order)(id, id, void*), void* with) -> id {
        Array* a = later(new_array(self->at, self->count));
        sort(a->at, a->count, [&](id x, id y) { return order(x, y, with); });
        return a;
    });
    c.on("sortedArrayUsingDescriptors:", [](Array* self, SEL, Array* rules) -> id {
        Array* a = later(new_array(self->at, self->count));
        sort(a->at, a->count, [&](id x, id y) { return by_rules(rules, x, y); });
        return a;
    });
    c.on("filteredArrayUsingPredicate:", [](Array* self, SEL, id rule) -> id {
        Array* a = later(new_list());
        for (u64 i = 0; i < self->count; ++i)
            if (send<bool>(rule, SEL_("evaluateWithObject:"), self->at[i])) put(a, self->at[i]);
        return a;
    });
    c.on("getObjects:range:", [](Array* self, SEL, id* to, Range r) {
        for (u64 i = 0; i < r.count; ++i) to[i] = item(self, r.at + i);
    });
    c.on("getObjects:", [](Array* self, SEL, id* to) { memcpy(to, self->at, self->count * sizeof(id)); });
    c.on("firstObjectCommonWithArray:", [](Array* self, SEL, Array* o) -> id {
        for (u64 i = 0; i < self->count; ++i)
            if (place_of(o, self->at[i]) != NOT_FOUND) return self->at[i];
        return nullptr;
    });
    c.on("valueForKey:", [](Array* self, SEL, Str* key) -> id {
        if (same(key, "@count") || same(key, "count")) return send(self, SEL_("valueForKeyPath:"), text("@count"));
        Array* a = later(new_list());
        id none = send(*kind_named("NSNull"), SEL_("null"));
        for (u64 i = 0; i < self->count; ++i) {
            id v = send(self->at[i], SEL_("valueForKey:"), key);
            put(a, v ? v : none);
        }
        return a;
    });
}

template <class T>
void stays(Adder& c) {
    c.on("retain", [](T* self, SEL) -> id { return self; });
    c.on("release", [](T*, SEL) {});
    c.on("autorelease", [](T* self, SEL) -> id { return self; });
}
struct EmptyArray : Object {
    u64 count;
    id* at;
};
inline constinit EmptyArray g_no_array{ { &ConstantArray.plain }, 0, nullptr };
inline constinit ConstantDict g_no_dict{ { &ConstantDictionary.plain }, 1, 0, nullptr, nullptr };
inline constinit const void* g_no_array_place = &g_no_array;
inline constinit const void* g_no_dict_place = &g_no_dict;
inline constinit u64 g_never_changes = 0;
MACH_FILL(ConstantArray) {
    stays<Array>(c);
    c.on("countByEnumeratingWithState:objects:count:", [](Array* self, SEL, Walk* w, id*, u64) -> u64 { return walk(self->at, self->count, &g_never_changes, w); });
}
MACH_FILL(ConstantDictionary) { stays<Dict>(c); }

MACH_FILL(NSMutableArray) {
    c.at("arrayWithCapacity:", [](Class, SEL, u64) -> id { return later(new_list()); });
    c.on("initWithCapacity:", [](id self, SEL, u64) -> id { return self; });
    c.on("addObject:", [](Array* self, SEL, id o) { put(self, o); });
    c.on("insertObject:atIndex:", [](Array* self, SEL, id o, u64 i) { put(self, i, o); });
    c.on("removeObjectAtIndex:", [](Array* self, SEL, u64 i) { take_out(self, i); });
    c.on("removeLastObject", [](Array* self, SEL) {
        if (self->count) take_out(self, self->count - 1);
    });
    c.on("removeAllObjects", [](Array* self, SEL) { clear(self); });
    c.on("removeObject:", [](Array* self, SEL, id o) {
        o = autorelease(retain(o));
        for (u64 i = self->count; i-- > 0;)
            if (equal(self->at[i], o)) take_out(self, i);
    });
    c.on("removeObjectIdenticalTo:", [](Array* self, SEL, id o) {
        for (u64 i = self->count; i-- > 0;)
            if (self->at[i] == o) take_out(self, i);
    });
    c.on("removeObjectsInArray:", [](Array* self, SEL, Array* o) {
        for (u64 i = self->count; o && i-- > 0;)
            if (place_of(o, self->at[i]) != NOT_FOUND) take_out(self, i);
    });
    c.on("removeObjectsInRange:", [](Array* self, SEL, Range r) {
        for (u64 i = 0; i < r.count; ++i) take_out(self, r.at);
    });
    c.on("removeObjectsAtIndexes:", [](Array* self, SEL, Indexes* which) {
        for (u64 p = which->parts.count; p-- > 0;)
            for (u64 i = 0; i < which->parts[p].count; ++i) take_out(self, which->parts[p].at);
    });
    c.on("insertObjects:atIndexes:", [](Array* self, SEL, Array* fresh, Indexes* which) {
        u64 n = 0;
        for (const Range& r : which->parts)
            for (u64 i = r.at; i < r.at + r.count && n < fresh->count; ++i) put(self, i, fresh->at[n++]);
    });
    static constexpr auto change = [](Array* self, u64 i, id o) {
        if (!o) raise("NSInvalidArgumentException", "*** -[__NSArrayM setObject:atIndexedSubscript:]: object cannot be nil");
        if (i == self->count) return put(self, o);
        (void)item(self, i);
        assign(self->at[i], o);
        ++self->changes;
    };
    c.on("replaceObjectAtIndex:withObject:", [](Array* self, SEL, u64 i, id o) {
        (void)item(self, i);
        change(self, i, o);
    });
    c.on("setObject:atIndexedSubscript:", [](Array* self, SEL, id o, u64 i) { change(self, i, o); });
    c.on("addObjectsFromArray:", [](Array* self, SEL, id from) {
        const Array* o = listed(from);
        for (u64 i = 0; i < o->count; ++i) put(self, o->at[i]);
    });
    c.on("setArray:", [](Array* self, SEL, id from) {
        const Array* o = listed(from);
        clear(self);
        for (u64 i = 0; i < o->count; ++i) put(self, o->at[i]);
    });
    c.on("exchangeObjectAtIndex:withObjectAtIndex:", [](Array* self, SEL, u64 a, u64 b) {
        id x = item(self, a), y = item(self, b);
        self->at[a] = y;
        self->at[b] = x;
        ++self->changes;
    });
    c.on("sortUsingSelector:", [](Array* self, SEL, SEL name) {
        sort(self->at, self->count, [&](id x, id y) { return send<i64>(x, name, y); });
        ++self->changes;
    });
    c.on("sortUsingComparator:", [](Array* self, SEL, void* block) {
        sort(self->at, self->count, [&](id x, id y) { return call_block<i64>(block, x, y); });
        ++self->changes;
    });
    c.on("sortUsingFunction:context:", [](Array* self, SEL, i64 (*order)(id, id, void*), void* with) {
        sort(self->at, self->count, [&](id x, id y) { return order(x, y, with); });
        ++self->changes;
    });
    c.on("sortUsingDescriptors:", [](Array* self, SEL, Array* rules) {
        sort(self->at, self->count, [&](id x, id y) { return by_rules(rules, x, y); });
        ++self->changes;
    });
}

MACH_FILL(NSOrderedSet) {
    c.at("orderedSet", [](Class c, SEL) -> id { return later(make_object(c)); });
    c.at("orderedSetWithArray:", [](Class c, SEL, id from) -> id {
        Array* s = static_cast<Array*>(later(make_object(c)));
        const Array* o = listed(from);
        for (u64 i = 0; i < o->count; ++i)
            if (place_of(s, o->at[i]) == NOT_FOUND) put(s, o->at[i]);
        return s;
    });
    c.on("array", [](Array* self, SEL) -> id { return later(new_array(self->at, self->count)); });
}

MACH_FILL(NSDictionary) {
    c.gone([](Dict* d) {
        clear(d);
        free(d->at);
        free(d->index);
    });
    c.at("dictionary", [](Class c, SEL) -> id { return later(make_object(c)); });
    c.at("dictionaryWithObject:forKey:", [](Class c, SEL, id v, id k) -> id {
        Dict* d = static_cast<Dict*>(later(make_object(c)));
        put(d, k, v);
        return d;
    });
    c.at("dictionaryWithObjects:forKeys:count:", [](Class c, SEL, id* v, id* k, u64 n) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithObjects:forKeys:count:"), v, k, n)); });
    c.at("dictionaryWithObjects:forKeys:", [](Class c, SEL, Array* v, Array* k) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithObjects:forKeys:count:"), v->at, k->at, k->count)); });
    c.at("dictionaryWithDictionary:", [](Class c, SEL, id o) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithDictionary:"), o)); });
    {
        struct Listed {
            static id run(Class k, SEL, id first, ...) {
                VaList args;
                __builtin_va_start(args, first);
                const Several all(first, args);
                __builtin_va_end(args);
                Dict* d = static_cast<Dict*>(later(make_object(k)));
                for (u64 i = 0; i + 1 < all.list.count; i += 2) put(d, all.list[i + 1], all.list[i]);
                return d;
            }
        };
        add_method(c.kind.meta_facts, SEL_("dictionaryWithObjectsAndKeys:"), "@@:@", reinterpret_cast<Imp>(&Listed::run));
    }
    c.on("initWithObjects:forKeys:count:", [](Dict* self, SEL, id* v, id* k, u64 n) -> id {
        for (u64 i = 0; i < n; ++i) {
            if (!v[i] || !k[i]) raise("NSInvalidArgumentException", "*** -[__NSPlaceholderDictionary initWithObjects:forKeys:count:]: attempt to insert nil object from objects[%llu]", i);
            put(self, k[i], v[i]);
        }
        return self;
    });
    c.on("initWithObjects:forKeys:", [](Dict* self, SEL, Array* v, Array* k) -> id {
        for (u64 i = 0; i < k->count; ++i) put(self, k->at[i], item(v, i));
        return self;
    });
    {
        struct Listed {
            static id run(Dict* self, SEL, id first, ...) {
                VaList args;
                __builtin_va_start(args, first);
                const Several all(first, args);
                __builtin_va_end(args);
                for (u64 i = 0; i + 1 < all.list.count; i += 2) put(self, all.list[i + 1], all.list[i]);
                return self;
            }
        };
        add_method(c.kind.facts, SEL_("initWithObjectsAndKeys:"), "@@:@", reinterpret_cast<Imp>(&Listed::run));
    }
    c.on("initWithDictionary:", [](Dict* self, SEL, Dict* o) -> id {
        each(o, [&](id k, id v) { put(self, k, v); });
        return self;
    });
    c.on("copyWithZone:", [](Dict* self, SEL, void*) -> id {
        if (!is_a(self, NSMutableDictionary)) return retain(self);
        Dict* d = new_dict(NSDictionary);
        each(self, [&](id k, id v) { put(d, k, v); });
        return d;
    });
    c.on("mutableCopyWithZone:", [](Dict* self, SEL, void*) -> id {
        Dict* d = new_dict();
        each(self, [&](id k, id v) { put(d, k, v); });
        return d;
    });
    c.on("count", [](Dict* self, SEL) -> u64 { return self->count; });
    c.on("objectForKey:", [](Dict* self, SEL, id k) -> id { return value_of(self, k); });
    c.on("objectForKeyedSubscript:", [](Dict* self, SEL, id k) -> id { return value_of(self, k); });
    c.on("valueForKey:", [](Dict* self, SEL, Str* k) -> id { return k && k->count && unit(k, 0) == '@' ? send(self, SEL_("valueForKeyPath:"), k) : value_of(self, k); });
    c.on("allKeys", [](Dict* self, SEL) -> id { return keys_of(self); });
    c.on("allValues", [](Dict* self, SEL) -> id {
        Array* a = later(new_list());
        each(self, [&](id, id v) { put(a, v); });
        return a;
    });
    c.on("allKeysForObject:", [](Dict* self, SEL, id o) -> id {
        Array* a = later(new_list());
        each(self, [&](id k, id v) {
            if (equal(v, o)) put(a, k);
        });
        return a;
    });
    c.on("objectsForKeys:notFoundMarker:", [](Dict* self, SEL, Array* k, id none) -> id {
        Array* a = later(new_list());
        for (u64 i = 0; i < k->count; ++i) {
            id v = value_of(self, k->at[i]);
            put(a, v ? v : none);
        }
        return a;
    });
    c.on("keysSortedByValueUsingSelector:", [](Dict* self, SEL, SEL name) -> id {
        Array* a = keys_of(self);
        sort(a->at, a->count, [&](id x, id y) { return send<i64>(value_of(self, x), name, value_of(self, y)); });
        return a;
    });
    c.on("isEqualToDictionary:", [](id self, SEL, id o) { return send<bool>(self, SEL_("isEqual:"), o); });
    c.on("isEqual:", [](Dict* self, SEL, id other) {
        const Dict* o = static_cast<Dict*>(other);
        if (!is_a(other, NSDictionary) || o->count != self->count) return false;
        bool good = true;
        each(self, [&](id k, id v) { good = good && equal(value_of(o, k), v); });
        return good;
    });
    c.on("hash", [](Dict* self, SEL) -> u64 { return self->count; });
    c.on("description", [](id self, SEL) -> id { return describe(self, 0); });
    c.on("descriptionWithLocale:indent:", [](id self, SEL, id, u64 deep) -> id { return describe(self, deep); });
    c.on("keyEnumerator", [](Dict* self, SEL) -> id { return new_walker(keys_of(self), 1); });
    c.on("objectEnumerator", [](id self, SEL) -> id { return new_walker(send(self, SEL_("allValues")), 1); });
    c.on("enumerateKeysAndObjectsUsingBlock:", [](Dict* self, SEL, void* block) {
        signed char stop = 0;
        each(self, [&](id k, id v) {
            if (!stop) call_block(block, k, v, &stop);
        });
    });
    c.on("enumerateKeysAndObjectsWithOptions:usingBlock:", [](Dict* self, SEL, u64, void* block) { send<void>(self, SEL_("enumerateKeysAndObjectsUsingBlock:"), block); });
    c.on("countByEnumeratingWithState:objects:count:", [](Dict* self, SEL, Walk* w, id* to, u64 room) -> u64 {
        self = const_cast<Dict*>(opened(self));
        w->items = to;
        w->changes = &self->changes;
        u64 n = 0;
        for (; w->state < self->used && n < room; ++w->state)
            if (self->at[w->state].key) to[n++] = self->at[w->state].key;
        return n;
    });
}

MACH_FILL(NSMutableDictionary) {
    c.at("dictionaryWithCapacity:", [](Class, SEL, u64) -> id { return later(new_dict()); });
    c.on("initWithCapacity:", [](id self, SEL, u64) -> id { return self; });
    c.on("setObject:forKey:", [](Dict* self, SEL, id v, id k) {
        if (!v) raise("NSInvalidArgumentException", "*** -[__NSDictionaryM setObject:forKey:]: object cannot be nil (key: %s)", bytes_of(reinterpret_cast<Str*>(description_of(k))));
        put(self, k, v);
    });
    static constexpr auto set = [](Dict* self, id v, id k) {
        if (v) put(self, k, v);
        else take_out(self, k);
    };
    c.on("setObject:forKeyedSubscript:", [](Dict* self, SEL, id v, id k) { set(self, v, k); });
    c.on("setValue:forKey:", [](Dict* self, SEL, id v, id k) { set(self, v, k); });
    c.on("removeObjectForKey:", [](Dict* self, SEL, id k) { take_out(self, k); });
    c.on("removeObjectsForKeys:", [](Dict* self, SEL, Array* k) {
        for (u64 i = 0; i < k->count; ++i) take_out(self, k->at[i]);
    });
    c.on("removeAllObjects", [](Dict* self, SEL) { clear(self); });
    c.on("addEntriesFromDictionary:", [](Dict* self, SEL, Dict* o) { each(o, [&](id k, id v) { put(self, k, v); }); });
    c.on("setDictionary:", [](Dict* self, SEL, Dict* o) {
        o = static_cast<Dict*>(autorelease(send(o, SEL_("copy"))));
        clear(self);
        each(o, [&](id k, id v) { put(self, k, v); });
    });
}

MACH_FILL(NSSet) {
    c.gone([](Dict* d) {
        clear(d);
        free(d->at);
        free(d->index);
    });
    c.at("set", [](Class c, SEL) -> id { return later(make_object(c)); });
    c.at("setWithObject:", [](Class c, SEL, id o) -> id {
        Dict* d = static_cast<Dict*>(later(make_object(c)));
        put(d, o, nullptr, false);
        return d;
    });
    c.at("setWithArray:", [](Class c, SEL, id o) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithArray:"), o)); });
    c.at("setWithSet:", [](Class c, SEL, id o) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithArray:"), o)); });
    c.at("setWithObjects:count:", [](Class c, SEL, id* at, u64 n) -> id {
        Dict* d = static_cast<Dict*>(later(make_object(c)));
        for (u64 i = 0; i < n; ++i) put(d, at[i], nullptr, false);
        return d;
    });
    {
        struct Listed {
            static id run(Class k, SEL, id first, ...) {
                VaList args;
                __builtin_va_start(args, first);
                const Several all(first, args);
                __builtin_va_end(args);
                Dict* d = static_cast<Dict*>(later(make_object(k)));
                for (id o : all.list) put(d, o, nullptr, false);
                return d;
            }
        };
        add_method(c.kind.meta_facts, SEL_("setWithObjects:"), "@@:@", reinterpret_cast<Imp>(&Listed::run));
    }
    for (const char* n : { "initWithArray:", "initWithSet:" })
        c.on(n, [](Dict* self, SEL, id from) -> id {
            const Array* o = listed(from);
            for (u64 i = 0; i < o->count; ++i) put(self, o->at[i], nullptr, false);
            return self;
        });
    static constexpr auto copied = [](Dict* self, Kind& k) {
        Dict* d = new_dict(k);
        each(self, [&](id o, id) { put(d, o, nullptr, false); });
        return d;
    };
    c.on("copyWithZone:", [](Dict* self, SEL, void*) -> id { return is_a(self, NSMutableSet) ? static_cast<id>(copied(self, NSSet)) : retain(self); });
    c.on("mutableCopyWithZone:", [](Dict* self, SEL, void*) -> id { return copied(self, NSMutableSet); });
    c.on("count", [](Dict* self, SEL) -> u64 { return self->count; });
    c.on("member:", [](Dict* self, SEL, id o) -> id {
        const Entry* e = entry_of(self, o);
        return e ? e->key : nullptr;
    });
    c.on("containsObject:", [](Dict* self, SEL, id o) { return entry_of(self, o) != nullptr; });
    c.on("anyObject", [](Dict* self, SEL) -> id {
        for (u64 i = 0; i < self->used; ++i)
            if (self->at[i].key) return self->at[i].key;
        return nullptr;
    });
    c.on("allObjects", [](Dict* self, SEL) -> id { return keys_of(self); });
    c.on("objectEnumerator", [](Dict* self, SEL) -> id { return new_walker(keys_of(self), 1); });
    static constexpr auto inside = [](const Dict* a, const Dict* b) {
        bool good = true;
        each(a, [&](id o, id) { good = good && entry_of(b, o); });
        return good;
    };
    c.on("isEqual:", [](Dict* self, SEL, id other) { return is_a(other, NSSet) && static_cast<Dict*>(other)->count == self->count && inside(self, static_cast<Dict*>(other)); });
    c.on("isEqualToSet:", [](Dict* self, SEL, Dict* o) { return o && o->count == self->count && inside(self, o); });
    c.on("isSubsetOfSet:", [](Dict* self, SEL, Dict* o) { return inside(self, o); });
    c.on("intersectsSet:", [](Dict* self, SEL, Dict* o) {
        bool any = false;
        each(self, [&](id v, id) { any = any || entry_of(o, v); });
        return any;
    });
    c.on("setByAddingObject:", [](Dict* self, SEL, id o) -> id {
        Dict* d = later(copied(self, NSSet));
        put(d, o, nullptr, false);
        return d;
    });
    c.on("hash", [](Dict* self, SEL) -> u64 { return self->count; });
    c.on("description", [](id self, SEL) -> id { return describe(self, 0); });
    c.on("enumerateObjectsUsingBlock:", [](Dict* self, SEL, void* block) {
        signed char stop = 0;
        each(self, [&](id o, id) {
            if (!stop) call_block(block, o, &stop);
        });
    });
    c.on("makeObjectsPerformSelector:", [](Dict* self, SEL, SEL name) {
        const Array* all = keys_of(self);
        for (u64 i = 0; i < all->count; ++i) send<void>(all->at[i], name);
    });
    c.on("countByEnumeratingWithState:objects:count:", [](Dict* self, SEL, Walk* w, id* to, u64 room) -> u64 {
        self = const_cast<Dict*>(opened(self));
        w->items = to;
        w->changes = &self->changes;
        u64 n = 0;
        for (; w->state < self->used && n < room; ++w->state)
            if (self->at[w->state].key) to[n++] = self->at[w->state].key;
        return n;
    });
}
MACH_FILL(NSMutableSet) {
    c.at("setWithCapacity:", [](Class c, SEL, u64) -> id { return later(make_object(c)); });
    c.on("initWithCapacity:", [](id self, SEL, u64) -> id { return self; });
    c.on("addObject:", [](Dict* self, SEL, id o) {
        if (!o) raise("NSInvalidArgumentException", "*** -[__NSSetM addObject:]: object cannot be nil");
        if (!entry_of(self, o)) put(self, o, nullptr, false);
    });
    c.on("removeObject:", [](Dict* self, SEL, id o) { take_out(self, o); });
    c.on("removeAllObjects", [](Dict* self, SEL) { clear(self); });
    c.on("addObjectsFromArray:", [](Dict* self, SEL, Array* o) {
        for (u64 i = 0; o && i < o->count; ++i)
            if (!entry_of(self, o->at[i])) put(self, o->at[i], nullptr, false);
    });
    c.on("unionSet:", [](Dict* self, SEL, Dict* o) {
        each(o, [&](id v, id) {
            if (!entry_of(self, v)) put(self, v, nullptr, false);
        });
    });
    c.on("minusSet:", [](Dict* self, SEL, Dict* o) {
        const Array* all = keys_of(o);
        for (u64 i = 0; i < all->count; ++i) take_out(self, all->at[i]);
    });
    c.on("intersectSet:", [](Dict* self, SEL, Dict* o) {
        const Array* all = keys_of(self);
        for (u64 i = 0; i < all->count; ++i)
            if (!entry_of(o, all->at[i])) take_out(self, all->at[i]);
    });
}
MACH_FILL(NSCountedSet) {}

MACH_FILL(NSEnumerator) {
    c.gone([](Walker* w) { release(w->list); });
    c.on("nextObject", [](Walker* self, SEL) -> id {
        const Array* a = static_cast<Array*>(self->list);
        if (!a) return nullptr;
        if (self->how < 0) return self->at ? a->at[--self->at] : nullptr;
        return self->at < a->count ? a->at[self->at++] : nullptr;
    });
    c.on("allObjects", [](Walker* self, SEL) -> id { return listed(self); });
    c.on("countByEnumeratingWithState:objects:count:", [](id self, SEL, Walk* w, id* to, u64 room) -> u64 {
        w->state = 1;
        w->items = to;
        w->changes = &g_never_changes;
        u64 n = 0;
        while (n < room)
            if (id o = send(self, SEL_("nextObject"))) to[n++] = o;
            else break;
        return n;
    });
}

inline void add_range(Indexes* s, Range r) {
    if (!r.count) return;
    u64 a = r.at, b = r.at + r.count, i = 0;
    while (i < s->parts.count) {
        const Range p = s->parts[i];
        if (p.at + p.count < a) {
            ++i;
            continue;
        }
        if (p.at > b) break;
        a = least(a, p.at);
        b = most(b, p.at + p.count);
        s->parts.remove(i);
    }
    s->parts.insert(i, { a, b - a });
}
inline void cut_range(Indexes* s, Range r) {
    const u64 a = r.at, b = r.at + r.count;
    for (u64 i = 0; i < s->parts.count;) {
        const Range p = s->parts[i];
        const u64 end = p.at + p.count;
        if (end <= a || p.at >= b) {
            ++i;
            continue;
        }
        s->parts.remove(i);
        if (end > b) s->parts.insert(i, { b, end - b });
        if (p.at < a) s->parts.insert(i++, { p.at, a - p.at });
        if (end > b) ++i;
    }
}
inline bool has_index(const Indexes* s, u64 i) {
    for (const Range& r : s->parts)
        if (i >= r.at && i < r.at + r.count) return true;
    return false;
}

MACH_FILL(NSIndexSet) {
    c.gone([](Indexes* s) { s->parts.drop(); });
    c.at("indexSet", [](Class c, SEL) -> id { return later(make_object(c)); });
    c.at("indexSetWithIndex:", [](Class c, SEL, u64 i) -> id {
        Indexes* s = static_cast<Indexes*>(later(make_object(c)));
        add_range(s, { i, 1 });
        return s;
    });
    c.at("indexSetWithIndexesInRange:", [](Class c, SEL, Range r) -> id {
        Indexes* s = static_cast<Indexes*>(later(make_object(c)));
        add_range(s, r);
        return s;
    });
    c.on("initWithIndex:", [](Indexes* self, SEL, u64 i) -> id {
        add_range(self, { i, 1 });
        return self;
    });
    c.on("initWithIndexesInRange:", [](Indexes* self, SEL, Range r) -> id {
        add_range(self, r);
        return self;
    });
    c.on("initWithIndexSet:", [](Indexes* self, SEL, Indexes* o) -> id {
        for (const Range& r : o->parts) add_range(self, r);
        return self;
    });
    c.on("count", [](Indexes* self, SEL) -> u64 {
        u64 n = 0;
        for (const Range& r : self->parts) n += r.count;
        return n;
    });
    c.on("firstIndex", [](Indexes* self, SEL) -> u64 { return self->parts.count ? self->parts[0].at : NOT_FOUND; });
    c.on("lastIndex", [](Indexes* self, SEL) -> u64 { return self->parts.count ? self->parts.last().at + self->parts.last().count - 1 : NOT_FOUND; });
    c.on("containsIndex:", [](Indexes* self, SEL, u64 i) { return has_index(self, i); });
    c.on("indexGreaterThanIndex:", [](Indexes* self, SEL, u64 i) -> u64 {
        for (const Range& r : self->parts)
            if (r.at + r.count > i + 1) return most(r.at, i + 1);
        return NOT_FOUND;
    });
    c.on("indexLessThanIndex:", [](Indexes* self, SEL, u64 i) -> u64 {
        for (u64 k = self->parts.count; k-- > 0;)
            if (self->parts[k].at < i) return least(self->parts[k].at + self->parts[k].count, i) - 1;
        return NOT_FOUND;
    });
    c.on("isEqualToIndexSet:", [](Indexes* self, SEL, Indexes* o) { return o && self->parts.count == o->parts.count && memcmp(self->parts.at, o->parts.at, o->parts.count * sizeof(Range)) == 0; });
    c.on("isEqual:", [](Indexes* self, SEL, id other) { return is_a(other, NSIndexSet) && send<bool>(self, SEL_("isEqualToIndexSet:"), other); });
    c.on("enumerateIndexesUsingBlock:", [](Indexes* self, SEL, void* block) {
        signed char stop = 0;
        for (const Range& r : self->parts)
            for (u64 i = r.at; i < r.at + r.count && !stop; ++i) call_block(block, i, &stop);
    });
    static constexpr auto copied = [](Indexes* self, Kind& k) {
        Indexes* s = make<Indexes>(k);
        for (const Range& r : self->parts) s->parts.push(r);
        return s;
    };
    c.on("copyWithZone:", [](Indexes* self, SEL, void*) -> id { return copied(self, NSIndexSet); });
    c.on("mutableCopyWithZone:", [](Indexes* self, SEL, void*) -> id { return copied(self, NSMutableIndexSet); });
}
MACH_FILL(NSMutableIndexSet) {
    c.on("addIndex:", [](Indexes* self, SEL, u64 i) { add_range(self, { i, 1 }); });
    c.on("addIndexesInRange:", [](Indexes* self, SEL, Range r) { add_range(self, r); });
    c.on("addIndexes:", [](Indexes* self, SEL, Indexes* o) {
        for (const Range& r : o->parts) add_range(self, r);
    });
    c.on("removeIndex:", [](Indexes* self, SEL, u64 i) { cut_range(self, { i, 1 }); });
    c.on("removeIndexesInRange:", [](Indexes* self, SEL, Range r) { cut_range(self, r); });
    c.on("removeAllIndexes", [](Indexes* self, SEL) { self->parts.count = 0; });
}

MACH_FILL(NSIndexPath) {
    c.gone([](IndexPath* p) { p->parts.drop(); });
    c.at("indexPathWithIndex:", [](Class c, SEL, u64 i) -> id {
        IndexPath* p = static_cast<IndexPath*>(later(make_object(c)));
        p->parts.push(i);
        return p;
    });
    c.at("indexPathForItem:inSection:", [](Class c, SEL, i64 item, i64 section) -> id {
        IndexPath* p = static_cast<IndexPath*>(later(make_object(c)));
        p->parts.push(static_cast<u64>(section));
        p->parts.push(static_cast<u64>(item));
        return p;
    });
    c.on("length", [](IndexPath* self, SEL) -> u64 { return self->parts.count; });
    c.on("indexAtPosition:", [](IndexPath* self, SEL, u64 i) -> u64 { return i < self->parts.count ? self->parts[i] : NOT_FOUND; });
    c.on("section", [](IndexPath* self, SEL) -> i64 { return self->parts.count ? static_cast<i64>(self->parts[0]) : 0; });
    c.on("item", [](IndexPath* self, SEL) -> i64 { return self->parts.count > 1 ? static_cast<i64>(self->parts[1]) : 0; });
}

MACH_FILL(NSSortDescriptor) {
    c.gone([](SortRule* r) {
        release(r->key);
        block_release(r->block);
    });
    c.at("sortDescriptorWithKey:ascending:", [](Class c, SEL, Str* key, bool up) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithKey:ascending:"), key, up)); });
    c.at("sortDescriptorWithKey:ascending:selector:", [](Class c, SEL, Str* key, bool up, SEL name) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithKey:ascending:selector:"), key, up, name)); });
    c.at("sortDescriptorWithKey:ascending:comparator:", [](Class c, SEL, Str* key, bool up, void* block) -> id {
        SortRule* r = static_cast<SortRule*>(later(make_object(c)));
        r->key = keep(key);
        r->up = up;
        r->block = block_copy(block);
        return r;
    });
    c.on("initWithKey:ascending:", [](SortRule* self, SEL, Str* key, bool up) -> id {
        self->key = keep(key);
        self->up = up;
        self->name = SEL_("compare:");
        return self;
    });
    c.on("initWithKey:ascending:selector:", [](SortRule* self, SEL, Str* key, bool up, SEL name) -> id {
        self->key = keep(key);
        self->up = up;
        self->name = name;
        return self;
    });
    c.on("key", [](SortRule* self, SEL) -> id { return self->key; });
    c.on("ascending", [](SortRule* self, SEL) { return self->up; });
    c.on("selector", [](SortRule* self, SEL) -> SEL { return self->name; });
    c.on("compareObject:toObject:", [](SortRule* self, SEL, id a, id b) -> i64 {
        id one = self;
        Array* rules = later(new_array(&one, 1));
        return by_rules(rules, a, b);
    });
}

}
#pragma GCC pop_options
