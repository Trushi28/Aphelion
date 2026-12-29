#pragma once
#include "text.hpp"

#pragma GCC push_options
#pragma GCC optimize("O2")
namespace mach::memory {

constexpr u64 HEAD = 16;
constexpr u64 LEAST = 32;
constexpr u64 USED = 1, BEFORE_USED = 2, MOVED = 4, MAPPED = 8, FLAGS = 15;
constexpr u64 CHUNK = 1ull << 20;
constexpr u64 LARGEST_CHUNK = 8ull << 20;
constexpr u64 DIRECT = 1ull << 20;
constexpr u64 LARGEST = 1ull << 40;
constexpr u32 STEPS = 16;
constexpr u32 LEVELS = 24;

struct Block {
    u64 before;
    u64 tag;

    u64 size() const { return tag & ~FLAGS; }
    Block* next() { return reinterpret_cast<Block*>(reinterpret_cast<u8*>(this) + size()); }
    Block* previous() { return reinterpret_cast<Block*>(reinterpret_cast<u8*>(this) - before); }
    u8* data() { return reinterpret_cast<u8*>(this) + HEAD; }
};

struct Free : Block {
    Free* left;
    Free* right;
};

struct Heap {
    Lock lock;
    u32 level_map = 0;
    u32 step_map[LEVELS] = {};
    Free* list[LEVELS][STEPS] = {};
    u64 next_chunk = CHUNK;
    u64 used = 0;

    struct Place {
        u32 level, step;
    };

    static Place place(u64 size) {
        u64 units = size / 16;
        if (units < STEPS) return { 0, static_cast<u32>(units) };
        u32 top = 63 - static_cast<u32>(__builtin_clzll(units));
        return { top - 3, static_cast<u32>(units >> (top - 4)) & (STEPS - 1) };
    }

    void insert(Block* b, u64 size) {
        Free* f = static_cast<Free*>(b);
        f->tag = size | BEFORE_USED;
        Block* n = f->next();
        n->before = size;
        n->tag &= ~BEFORE_USED;
        Place p = place(size);
        f->left = nullptr;
        f->right = list[p.level][p.step];
        if (f->right) f->right->left = f;
        list[p.level][p.step] = f;
        level_map |= 1u << p.level;
        step_map[p.level] |= 1u << p.step;
    }

    void remove(Free* f) {
        Place p = place(f->size());
        if (f->left) f->left->right = f->right;
        else list[p.level][p.step] = f->right;
        if (f->right) f->right->left = f->left;
        if (!list[p.level][p.step]) {
            step_map[p.level] &= ~(1u << p.step);
            if (!step_map[p.level]) level_map &= ~(1u << p.level);
        }
    }

    Free* find(u64 size) {
        u64 rounded = size;
        if (size / 16 >= STEPS) rounded += (16ull << (59 - __builtin_clzll(size / 16))) - 16;
        Place p = place(rounded);
        if (p.level >= LEVELS) return nullptr;
        u32 steps = step_map[p.level] & (~0u << p.step);
        if (!steps) {
            u32 levels = p.level + 1 < 32 ? level_map & (~0u << (p.level + 1)) : 0;
            if (!levels) return nullptr;
            p.level = static_cast<u32>(__builtin_ctz(levels));
            steps = step_map[p.level];
        }
        return list[p.level][__builtin_ctz(steps)];
    }

    bool grow(u64 size) {
        u64 bytes = most(next_chunk, (size + 2 * HEAD + PAGE - 1) & ~static_cast<u64>(PAGE - 1));
        u8* at = static_cast<u8*>(map_memory(bytes));
        if (!at && bytes == next_chunk) at = static_cast<u8*>(map_memory(bytes = (size + 2 * HEAD + PAGE - 1) & ~static_cast<u64>(PAGE - 1)));
        if (!at) return false;
        if (next_chunk < LARGEST_CHUNK) next_chunk *= 2;
        Block* b = reinterpret_cast<Block*>(at);
        Block* end = reinterpret_cast<Block*>(at + bytes - HEAD);
        end->tag = USED;
        insert(b, bytes - HEAD);
        return true;
    }

    void split(Block* b, u64 have, u64 want, u64 flags) {
        if (have - want < LEAST) want = have;
        b->tag = want | USED | flags;
        Block* n = b->next();
        if (want == have) {
            n->tag |= BEFORE_USED;
            return;
        }
        u64 rest = have - want;
        Block* after = reinterpret_cast<Block*>(reinterpret_cast<u8*>(n) + rest);
        if (!(after->tag & USED)) {
            remove(static_cast<Free*>(after));
            rest += after->size();
        }
        insert(n, rest);
    }

    static u64 rounded(u64 bytes) { return most((bytes + HEAD + 15) & ~15ull, LEAST); }

    u8* take(u64 bytes) {
        if (bytes > LARGEST) return nullptr;
        if (bytes >= DIRECT) {
            u64 size = (bytes + HEAD + PAGE - 1) & ~static_cast<u64>(PAGE - 1);
            Block* b = static_cast<Block*>(map_memory(size));
            if (!b) return nullptr;
            b->tag = size | USED | MAPPED;
            return b->data();
        }
        u64 size = rounded(bytes);
        Guard guard(lock);
        Free* f = find(size);
        if (!f && (!grow(size) || !(f = find(size)))) return nullptr;
        remove(f);
        split(f, f->size(), size, BEFORE_USED);
        return f->data();
    }

    void give(Block* b) {
        if (b->tag & MAPPED) return unmap_memory(b, b->size());
        Guard guard(lock);
        u64 size = b->size();
        bool before = b->tag & BEFORE_USED;
        b->tag = 0;
        Block* n = reinterpret_cast<Block*>(reinterpret_cast<u8*>(b) + size);
        if (!(n->tag & USED)) {
            remove(static_cast<Free*>(n));
            size += n->size();
        }
        if (!before) {
            b = b->previous();
            remove(static_cast<Free*>(b));
            size += b->size();
        }
        insert(b, size);
    }

    bool resize(Block* b, u64 bytes) {
        if (bytes > LARGEST) return false;
        if (b->tag & MAPPED) return bytes + HEAD <= b->size() && bytes + HEAD > b->size() / 2;
        u64 size = rounded(bytes), have = b->size();
        if (bytes >= DIRECT && size > have) return false;
        Guard guard(lock);
        if (size > have) {
            Block* n = b->next();
            if ((n->tag & USED) || have + n->size() < size) return false;
            remove(static_cast<Free*>(n));
            have += n->size();
        }
        split(b, have, size, b->tag & BEFORE_USED);
        return true;
    }
};

inline constinit Heap g_heap{};

[[noreturn]] void broken(const char* what, const void* at);

inline Block* block_of(void* p) {
    Block* b = reinterpret_cast<Block*>(static_cast<u8*>(p) - HEAD);
    if (b->tag & MOVED) b = reinterpret_cast<Block*>(b->before);
    if (reinterpret_cast<u64>(p) % 16 || !(b->tag & USED) || b->size() < LEAST) broken("pointer being freed was not allocated", p);
    return b;
}

inline u64 room(void* p) {
    Block* b = block_of(p);
    return b->size() - static_cast<u64>(static_cast<u8*>(p) - reinterpret_cast<u8*>(b));
}

inline void* aligned(u64 align, u64 bytes) {
    if (align <= 16) return g_heap.take(bytes);
    if (bytes > LARGEST || align > LARGEST) return nullptr;
    u8* raw = g_heap.take(bytes + align + HEAD);
    if (!raw) return nullptr;
    if (reinterpret_cast<u64>(raw) % align == 0) return raw;
    u8* at = reinterpret_cast<u8*>((reinterpret_cast<u64>(raw) + HEAD + align - 1) & ~(align - 1));
    Block* mark = reinterpret_cast<Block*>(at - HEAD);
    mark->before = reinterpret_cast<u64>(raw - HEAD);
    mark->tag = MOVED;
    return at;
}

}

namespace mach {

inline void* out_of_memory() {
    self()->error = ENOMEM;
    return nullptr;
}

inline void* malloc(u64 bytes) {
    void* p = memory::g_heap.take(bytes);
    return p ? p : out_of_memory();
}

inline void free(void* p) {
    if (p) memory::g_heap.give(memory::block_of(p));
}

inline void* calloc(u64 count, u64 each) {
    u64 bytes;
    if (__builtin_mul_overflow(count, each, &bytes)) return out_of_memory();
    void* p = malloc(bytes);
    if (p && bytes < memory::DIRECT) memset(p, 0, bytes);
    return p;
}

inline void* realloc(void* p, u64 bytes) {
    if (!p) return malloc(bytes);
    memory::Block* b = memory::block_of(p);
    if (b->data() == p && memory::g_heap.resize(b, bytes)) return p;
    u64 have = memory::room(p);
    void* q = malloc(bytes);
    if (!q) return nullptr;
    memcpy(q, p, least(have, bytes));
    memory::g_heap.give(b);
    return q;
}

inline void* reallocf(void* p, u64 bytes) {
    void* q = realloc(p, bytes);
    if (!q) free(p);
    return q;
}

inline i32 posix_memalign(void** out, u64 align, u64 bytes) {
    if (align < 8 || (align & (align - 1))) return EINVAL;
    void* p = memory::aligned(align, bytes);
    if (!p) return ENOMEM;
    *out = p;
    return 0;
}

inline void* aligned_alloc(u64 align, u64 bytes) {
    if (align == 0 || (align & (align - 1)) || bytes % align) {
        self()->error = EINVAL;
        return nullptr;
    }
    void* p = memory::aligned(align, bytes);
    return p ? p : out_of_memory();
}

inline void* valloc(u64 bytes) {
    void* p = memory::aligned(PAGE, bytes);
    return p ? p : out_of_memory();
}

inline u64 malloc_size(const void* p) { return p ? memory::room(const_cast<void*>(p)) : 0; }
inline u64 malloc_good_size(u64 bytes) { return memory::Heap::rounded(bytes) - memory::HEAD; }

inline char* strndup(const char* s, u64 n) {
    n = strnlen(s, n);
    char* p = static_cast<char*>(malloc(n + 1));
    if (!p) return nullptr;
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}
inline char* strdup(const char* s) { return strndup(s, strlen(s)); }

}
#pragma GCC pop_options
