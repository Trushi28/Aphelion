#pragma once
#include "entry.hpp"

asm(R"(
.text
.macro mach_look selector, slow
    movq %r11, -8(%rsp)
    movq 16(%r11), %r11
    movq \selector, %r10
    shrq $3, %r10
    andq (%r11), %r10
    shlq $4, %r10
    leaq 16(%r11,%r10), %r11
1:  cmpq (%r11), \selector
    je 2f
    cmpq $0, (%r11)
    je 3f
    addq $16, %r11
    jmp 1b
2:  jmpq *8(%r11)
3:  movq -8(%rsp), %r11
    jmp \slow
.endm

.macro mach_entry name
.globl \name
.hidden \name
.p2align 4
\name:
.endm

.macro mach_keep
    .cfi_startproc
    pushq %rbp
    .cfi_def_cfa_offset 16
    .cfi_offset 6, -16
    movq %rsp, %rbp
    .cfi_def_cfa_register 6
    subq $192, %rsp
    movq %rax, -8(%rbp)
    movq %rdi, -16(%rbp)
    movq %rsi, -24(%rbp)
    movq %rdx, -32(%rbp)
    movq %rcx, -40(%rbp)
    movq %r8, -48(%rbp)
    movq %r9, -56(%rbp)
    movaps %xmm0, -80(%rbp)
    movaps %xmm1, -96(%rbp)
    movaps %xmm2, -112(%rbp)
    movaps %xmm3, -128(%rbp)
    movaps %xmm4, -144(%rbp)
    movaps %xmm5, -160(%rbp)
    movaps %xmm6, -176(%rbp)
    movaps %xmm7, -192(%rbp)
.endm

.macro mach_back
    movq -8(%rbp), %rax
    movq -16(%rbp), %rdi
    movq -24(%rbp), %rsi
    movq -32(%rbp), %rdx
    movq -40(%rbp), %rcx
    movq -48(%rbp), %r8
    movq -56(%rbp), %r9
    movaps -80(%rbp), %xmm0
    movaps -96(%rbp), %xmm1
    movaps -112(%rbp), %xmm2
    movaps -128(%rbp), %xmm3
    movaps -144(%rbp), %xmm4
    movaps -160(%rbp), %xmm5
    movaps -176(%rbp), %xmm6
    movaps -192(%rbp), %xmm7
    leave
.endm

mach_entry mach_send
    testq %rdi, %rdi
    je mach_send_nil
    movq (%rdi), %r11
    mach_look %rsi, mach_send_slow
mach_entry mach_send_real
    testq %rdi, %rdi
    je mach_send_nil_real
    movq (%rdi), %r11
    mach_look %rsi, mach_send_slow
mach_entry mach_send_pair
    testq %rdi, %rdi
    je mach_send_nil_pair
    movq (%rdi), %r11
    mach_look %rsi, mach_send_slow
mach_entry mach_send_large
    testq %rsi, %rsi
    je mach_send_nil_large
    movq (%rsi), %r11
    mach_look %rdx, mach_send_slow_large
mach_entry mach_send_super
    movq 8(%rdi), %r11
    movq (%rdi), %rdi
    mach_look %rsi, mach_send_slow
mach_entry mach_send_super_large
    movq 8(%rsi), %r11
    movq (%rsi), %rsi
    mach_look %rdx, mach_send_slow_large
mach_entry mach_send_above
    movq 8(%rdi), %r11
    movq 8(%r11), %r11
    movq (%rdi), %rdi
    mach_look %rsi, mach_send_slow
mach_entry mach_send_above_large
    movq 8(%rsi), %r11
    movq 8(%r11), %r11
    movq (%rsi), %rsi
    mach_look %rdx, mach_send_slow_large

mach_send_nil:
    xorl %eax, %eax
    xorl %edx, %edx
    pxor %xmm0, %xmm0
    pxor %xmm1, %xmm1
    ret
mach_send_nil_pair:
    fldz
mach_send_nil_real:
    fldz
    ret
mach_send_nil_large:
    movq %rdi, %rax
    ret

mach_send_slow:
    mach_keep
    movq %r11, %rdx
    xorl %ecx, %ecx
    call mach_objc_find
    movq %rax, %r11
    mach_back
    jmpq *%r11
    .cfi_endproc
mach_send_slow_large:
    mach_keep
    movq %rsi, %rdi
    movq %rdx, %rsi
    movq %r11, %rdx
    movl $1, %ecx
    call mach_objc_find
    movq %rax, %r11
    mach_back
    jmpq *%r11
    .cfi_endproc

mach_entry mach_forward
    mach_keep
    leaq -192(%rbp), %rdi
    xorl %esi, %esi
    call mach_objc_forward
    testq %rax, %rax
    jne 1f
    mach_back
    ret
1:  movq %rax, %r11
    mach_back
    jmpq *%r11
    .cfi_endproc
mach_entry mach_forward_large
    mach_keep
    leaq -192(%rbp), %rdi
    movl $1, %esi
    call mach_objc_forward
    testq %rax, %rax
    jne 1f
    mach_back
    ret
1:  movq %rax, %r11
    mach_back
    jmpq *%r11
    .cfi_endproc
)");

extern "C" {
extern char mach_send[], mach_send_real[], mach_send_pair[], mach_send_large[], mach_send_super[], mach_send_super_large[], mach_send_above[], mach_send_above_large[], mach_forward[], mach_forward_large[];
}

namespace mach::oc {

using f64 = double;
using f32 = float;

struct Object;
struct ClassRecord;
struct Info;
using id = Object*;
using Class = ClassRecord*;
using SEL = const char*;
using Imp = void (*)();

struct Bucket {
    SEL name;
    Imp run;
};
struct Cache {
    u64 mask;
    u64 used;
    Bucket at[2];
};
struct Object {
    Class isa;
};
struct ClassRecord : Object {
    Class super;
    Cache* cache;
    Info* info;
    u64 facts;
};
static_assert(sizeof(ClassRecord) == 40);

struct MethodEntry {
    SEL name;
    const char* types;
    Imp run;
};
struct Methods {
    MethodEntry* at;
    u32 count;
    u32 room;
    Methods* next;
};
struct IvarEntry {
    u64* offset;
    const char* name;
    const char* type;
    u32 align;
    u32 size;
};
struct PropertyEntry {
    const char* name;
    const char* facts;
};
struct EntryList {
    u32 each;
    u32 count;
    const u8* first() const { return reinterpret_cast<const u8*>(this + 1); }
};
struct Protocol;
struct ProtocolList {
    u64 count;
    Protocol* at[];
};
struct Protocol : Object {
    const char* name;
    ProtocolList* above;
    EntryList* must;
    EntryList* class_must;
    EntryList* may;
    EntryList* class_may;
    EntryList* properties;
    u32 size;
    u32 flags;
};
struct Facts {
    u32 flags;
    u32 start;
    u32 size;
    u32 pad;
    const u8* strong;
    const char* name;
    const EntryList* methods;
    const ProtocolList* protocols;
    const EntryList* ivars;
    const u8* weak;
    const EntryList* properties;
};
struct Category {
    const char* name;
    Class of;
    const EntryList* methods;
    const EntryList* class_methods;
    const ProtocolList* protocols;
    const EntryList* properties;
};

constexpr u32 IS_META = 1, IS_ROOT = 2;

template <class T>
struct Link {
    const T* what;
    Link* next;
};

struct Kind;

struct Info {
    const char* name;
    Class of;
    Class plain;
    bool meta;
    bool counts_itself;
    bool builds;
    bool absent;
    volatile u32 woken;
    Thread* waking;
    u32 start, size;
    Methods* methods;
    Link<ProtocolList>* protocols;
    Link<EntryList>* properties;
    const EntryList* ivars;
    IvarEntry* own_ivars;
    u32 own_ivar_count;
    void (*gone)(id);
    Class next;
};

struct Head {
    volatile u32 count;
    u32 marks;
    u64 spare;
};
constexpr u32 HAS_WEAK = 1, HAS_BOOKS = 2;

inline constinit Cache g_empty{};
inline constinit u64 g_no_table[4] = {};
inline Cache* empty_cache() { return &g_empty; }

inline constinit Lock g_lock{};
inline constinit Class g_classes = nullptr;

template <class T>
struct List {
    T* at = nullptr;
    u64 count = 0;
    u64 room = 0;

    void reserve(u64 n) {
        if (n <= room) return;
        room = most<u64>(n, room ? room * 2 : 8);
        at = static_cast<T*>(realloc(at, room * sizeof(T)));
        if (!at) refuse_memory();
    }
    static void refuse_memory() {
        say("[machhost] there is not enough memory\n");
        abort();
    }
    void insert(u64 where, const T& v) {
        const T copy = v;
        reserve(count + 1);
        memmove(static_cast<void*>(at + where + 1), at + where, (count - where) * sizeof(T));
        at[where] = copy;
        ++count;
    }
    void push(const T& v) { insert(count, v); }
    void remove(u64 where, u64 n = 1) {
        memmove(static_cast<void*>(at + where), at + where + n, (count - where - n) * sizeof(T));
        count -= n;
    }
    void drop() {
        free(at);
        *this = List{};
    }
    T& operator[](u64 i) { return at[i]; }
    const T& operator[](u64 i) const { return at[i]; }
    T* begin() const { return at; }
    T* end() const { return at + count; }
    T& last() { return at[count - 1]; }
};

/// Every name of a message exists once, so two names are the same when their addresses are.
struct Names {
    struct Name {
        Name* next;
        u64 hash;
        char text[];
    };
    Name** way;
    u64 ways, count;
    Lock lock;

    static u64 hash_of(const char* s) {
        u64 h = 14695981039346656037ull;
        for (; *s; ++s) h = (h ^ static_cast<u8>(*s)) * 1099511628211ull;
        return h ^ h >> 29;
    }
    SEL find(const char* text, bool make = true) {
        const u64 h = hash_of(text);
        Guard guard(lock);
        for (Name* n = ways ? way[h % ways] : nullptr; n; n = n->next)
            if (n->hash == h && strcmp(n->text, text) == 0) return n->text;
        if (!make) return nullptr;
        if (count >= ways) grow();
        const u64 bytes = strlen(text) + 1;
        Name* n = static_cast<Name*>(malloc(sizeof(Name) + bytes));
        if (!n) List<u8>::refuse_memory();
        n->hash = h;
        memcpy(n->text, text, bytes);
        n->next = way[h % ways];
        way[h % ways] = n;
        ++count;
        return n->text;
    }
    void grow() {
        const u64 more = ways ? ways * 2 : 2048;
        Name** fresh = static_cast<Name**>(calloc(more, sizeof(Name*)));
        if (!fresh) List<u8>::refuse_memory();
        for (u64 i = 0; i < ways; ++i)
            while (Name* n = way[i]) {
                way[i] = n->next;
                n->next = fresh[n->hash % more];
                fresh[n->hash % more] = n;
            }
        free(way);
        way = fresh;
        ways = more;
    }
};
inline constinit Names g_names{};

inline SEL name_of(const char* text) { return g_names.find(text); }

#define SEL_(TEXT)                                                \
    ([]() -> ::mach::oc::SEL {                                    \
        static constinit ::mach::oc::SEL kept = nullptr;          \
        if (!kept) kept = ::mach::oc::name_of(TEXT);              \
        return kept;                                              \
    }())

inline Head* head_of(id o) { return reinterpret_cast<Head*>(o) - 1; }

/// A class of ours: its record is what programs link against, and its methods are filled in when somebody first asks.
struct Adder;
struct Kind {
    const char* name;
    Kind* super;
    u32 size;
    void (*fill)(Adder&);
    ClassRecord plain, meta;
    Info facts, meta_facts;
};

#define MACH_KIND_AS(NAME, TEXT, SUPER, SIZE)                                                                                                                                            \
    void fill_##NAME(::mach::oc::Adder& c);                                                                                                                                              \
    extern ::mach::oc::Kind NAME;                                                                                                                                                        \
    inline constinit ::mach::oc::Kind NAME{ TEXT, SUPER, SIZE, &fill_##NAME, { { &NAME.meta }, nullptr, &::mach::oc::g_empty, nullptr, 0 }, \
                                            { { nullptr }, nullptr, &::mach::oc::g_empty, nullptr, 0 }, {}, {} };
#define MACH_KIND(NAME, SUPER, SHAPE) MACH_KIND_AS(NAME, #NAME, &SUPER, sizeof(SHAPE))
#define MACH_FILL(NAME) inline void fill_##NAME([[maybe_unused]] ::mach::oc::Adder& c)

inline void add_method(Info& i, SEL name, const char* types, Imp run) {
    Methods*& m = i.methods;
    if (!m) m = static_cast<Methods*>(calloc(1, sizeof(Methods)));
    if (m->count == m->room) {
        m->room = m->room ? m->room * 2 : 16;
        m->at = static_cast<MethodEntry*>(realloc(m->at, m->room * sizeof(MethodEntry)));
        if (!m->at) List<u8>::refuse_memory();
    }
    m->at[m->count++] = { name, types, run };
}

template <u64 N>
struct Letters {
    char at[N + 1] = {};
};
template <u64 N>
Letters(const char (&)[N]) -> Letters<N - 1>;
template <u64... N>
constexpr auto joined(const Letters<N>&... part) {
    Letters<(N + ... + 0)> all;
    u64 at = 0;
    const auto add = [&](const auto& p) {
        for (const char* c = p.at; *c; ++c) all.at[at++] = *c;
    };
    (add(part), ...);
    return all;
}
template <u64 N>
constexpr Letters<N - 1> letters(const char (&text)[N]) {
    Letters<N - 1> l;
    for (u64 i = 0; i + 1 < N; ++i) l.at[i] = text[i];
    return l;
}

struct Point {
    f64 x, y;
};
struct Size {
    f64 w, h;
};
struct Rect {
    f64 x, y, w, h;
};
struct Range {
    u64 at, count;
};

template <class T>
constexpr auto code_of() {
    if constexpr (__is_same(T, void)) return letters("v");
    else if constexpr (__is_same(T, bool) || __is_same(T, signed char)) return letters("c");
    else if constexpr (__is_same(T, char)) return letters("c");
    else if constexpr (__is_same(T, u8)) return letters("C");
    else if constexpr (__is_same(T, u16)) return letters("S");
    else if constexpr (__is_same(T, i16)) return letters("s");
    else if constexpr (__is_same(T, u32)) return letters("I");
    else if constexpr (__is_same(T, i32)) return letters("i");
    else if constexpr (__is_same(T, u64) || __is_same(T, unsigned long)) return letters("Q");
    else if constexpr (__is_same(T, i64) || __is_same(T, long)) return letters("q");
    else if constexpr (__is_same(T, f64)) return letters("d");
    else if constexpr (__is_same(T, f32)) return letters("f");
    else if constexpr (__is_same(T, SEL)) return letters(":");
    else if constexpr (__is_same(T, Class)) return letters("#");
    else if constexpr (__is_same(T, Point)) return letters("{CGPoint=dd}");
    else if constexpr (__is_same(T, Size)) return letters("{CGSize=dd}");
    else if constexpr (__is_same(T, Rect)) return letters("{CGRect={CGPoint=dd}{CGSize=dd}}");
    else if constexpr (__is_same(T, Range)) return letters("{_NSRange=QQ}");
    else if constexpr (requires(T t) { t->isa; }) return letters("@");
    else return letters("^v");
}
template <class R, class S, class... A>
struct Shape {
    static constexpr auto TEXT = joined(code_of<R>(), letters("@:"), code_of<A>()...);
};
template <class R, class S, class... A>
constexpr const char* types_of(R (*)(S, SEL, A...)) {
    return Shape<R, S, A...>::TEXT.at;
}

struct Adder {
    Kind& kind;

    template <class F>
    void on(const char* name, F f) {
        auto run = +f;
        add_method(kind.facts, name_of(name), types_of(run), reinterpret_cast<Imp>(run));
    }
    template <class F>
    void at(const char* name, F f) {
        auto run = +f;
        add_method(kind.meta_facts, name_of(name), types_of(run), reinterpret_cast<Imp>(run));
    }
    template <class F>
    void gone(F f) {
        kind.facts.gone = reinterpret_cast<void (*)(id)>(+f);
    }
};

struct NsObject : Object {};
MACH_KIND_AS(NSObject, "NSObject", nullptr, sizeof(NsObject))
MACH_KIND_AS(NSProxy, "NSProxy", nullptr, sizeof(NsObject))
MACH_KIND_AS(ProtocolKind, "Protocol", &NSObject, sizeof(Protocol))

inline Info* info_of(Class c);

inline bool has_own(const Info& i, SEL name) {
    for (const Methods* m = i.methods; m; m = m->next)
        for (u32 k = 0; k < m->count; ++k)
            if (m->at[k].name == name) return true;
    return false;
}

inline void judge(Info& i) {
    const Info* above = i.of->super ? i.of->super->info : nullptr;
    const bool plain = i.of == &NSObject.plain || i.of == &NSProxy.plain;
    i.counts_itself = above ? above->counts_itself : !plain;
    if (!plain) i.counts_itself |= has_own(i, SEL_("retain")) || has_own(i, SEL_("release"));
    if (i.meta) i.counts_itself = true;
    i.builds = (above && above->builds) || has_own(i, SEL_(".cxx_construct"));
}

inline void realize_kind(Kind& k) {
    if (k.plain.info) return;
    if (k.super) realize_kind(*k.super);
    Kind* root = &k;
    while (root->super) root = root->super;
    k.plain.super = k.super ? &k.super->plain : nullptr;
    k.meta.super = k.super ? &k.super->meta : &k.plain;
    k.meta.isa = &root->meta;
    k.facts.name = k.meta_facts.name = k.name;
    k.facts.of = k.facts.plain = k.meta_facts.plain = &k.plain;
    k.meta_facts.of = &k.meta;
    k.meta_facts.meta = true;
    k.facts.size = k.size;
    k.facts.start = k.super ? k.super->size : 0;
    k.meta_facts.size = sizeof(ClassRecord);
    Adder adder{ k };
    k.fill(adder);
    judge(k.facts);
    k.facts.next = g_classes;
    g_classes = &k.plain;
    __atomic_store_n(&k.plain.info, &k.facts, __ATOMIC_RELEASE);
    judge(k.meta_facts);
    __atomic_store_n(&k.meta.info, &k.meta_facts, __ATOMIC_RELEASE);
}

inline Kind* kind_of(Class c);

inline Methods* read_methods(const EntryList* from) {
    if (!from || !from->count) return nullptr;
    Methods* m = static_cast<Methods*>(calloc(1, sizeof(Methods)));
    m->count = m->room = from->count;
    m->at = static_cast<MethodEntry*>(malloc(from->count * sizeof(MethodEntry)));
    if (!m->at) List<u8>::refuse_memory();
    const bool small = (from->each & 0x80000000u) != 0;
    const u32 each = small ? 12 : from->each & 0xFFFC;
    for (u32 i = 0; i < from->count; ++i) {
        const u8* e = from->first() + static_cast<u64>(i) * each;
        if (small) {
            const i32* part = reinterpret_cast<const i32*>(e);
            const auto near = [&](u32 k) { return e + k * 4 + part[k]; };
            m->at[i] = { name_of(*reinterpret_cast<const char* const*>(near(0))), reinterpret_cast<const char*>(near(1)), reinterpret_cast<Imp>(const_cast<u8*>(near(2))) };
        } else {
            const MethodEntry& big = *reinterpret_cast<const MethodEntry*>(e);
            m->at[i] = { name_of(big.name), big.types, big.run };
        }
    }
    return m;
}

inline void add_methods(Info& i, Methods* m) {
    if (!m) return;
    m->next = i.methods;
    i.methods = m;
}
template <class T>
void add_link(Link<T>*& to, const T* what) {
    if (what) to = new (malloc(sizeof(Link<T>))) Link<T>{ what, to };
}

inline const Facts* facts_of(Class c) { return reinterpret_cast<const Facts*>(c->facts & ~7ull); }

inline bool realized(Class c) { return c->info && c->info != reinterpret_cast<Info*>(g_no_table); }

inline void realize_locked(Class c) {
    if (realized(c)) return;
    if (Kind* k = kind_of(c)) return realize_kind(*k);
    Class meta = c->isa;
    if (c->super) realize_locked(c->super);
    Info* pair = static_cast<Info*>(calloc(2, sizeof(Info)));
    if (!pair) List<u8>::refuse_memory();
    const auto take = [](Info& i, Class of, Class plain, bool is_meta) {
        const Facts& f = *facts_of(of);
        i.name = f.name;
        i.of = of;
        i.plain = plain;
        i.meta = is_meta;
        i.start = f.start;
        i.size = f.size;
        add_methods(i, read_methods(f.methods));
        add_link(i.protocols, f.protocols);
        add_link(i.properties, f.properties);
        i.ivars = f.ivars;
        of->cache = empty_cache();
    };
    take(pair[0], c, c, false);
    take(pair[1], meta, c, true);
    const u32 above = c->super ? c->super->info->size : 0;
    if (above > pair[0].start) {
        u32 widest = 8;
        const EntryList* v = pair[0].ivars;
        const auto each = [&](auto what) {
            for (u32 i = 0; v && i < v->count; ++i) what(*reinterpret_cast<const IvarEntry*>(v->first() + static_cast<u64>(i) * v->each));
        };
        each([&](const IvarEntry& e) { widest = most(widest, e.align == ~0u ? 8u : 1u << e.align); });
        const u32 away = (above - pair[0].start + widest - 1) & ~(widest - 1);
        each([&](const IvarEntry& e) {
            if (e.offset) *reinterpret_cast<u32*>(e.offset) += away;
        });
        pair[0].start += away;
        pair[0].size += away;
    }
    judge(pair[0]);
    pair[0].next = g_classes;
    g_classes = c;
    __atomic_store_n(&c->info, &pair[0], __ATOMIC_RELEASE);
    if (meta->super && !realized(meta->super)) realize_locked(meta->super->isa == meta->super ? c->super : meta->super);
    judge(pair[1]);
    __atomic_store_n(&meta->info, &pair[1], __ATOMIC_RELEASE);
}

inline Info* info_of(Class c) {
    Info* i = __atomic_load_n(&c->info, __ATOMIC_ACQUIRE);
    if (i && i != reinterpret_cast<Info*>(g_no_table)) return i;
    Guard guard(g_lock);
    realize_locked(c);
    return c->info;
}

inline const MethodEntry* entry_locked(Class c, SEL name) {
    for (; c; c = c->super) {
        realize_locked(c);
        for (const Methods* m = c->info->methods; m; m = m->next)
            for (u32 i = 0; i < m->count; ++i)
                if (m->at[i].name == name) return &m->at[i];
    }
    return nullptr;
}
inline const MethodEntry* entry(Class c, SEL name) {
    if (!c) return nullptr;
    Guard guard(g_lock);
    return entry_locked(c, name);
}

inline Imp cached(Class c, SEL name) {
    const Cache* k = __atomic_load_n(&c->cache, __ATOMIC_ACQUIRE);
    for (const Bucket* b = k->at + (reinterpret_cast<u64>(name) >> 3 & k->mask); b->name; ++b)
        if (b->name == name) return b->run;
    return nullptr;
}

/// Old tables are left alone, because another thread may be looking into one.
inline void remember(Class c, SEL name, Imp run) {
    constexpr u64 BEYOND = 8;
    Guard guard(g_lock);
    if (cached(c, name)) return;
    const auto place = [](Cache* k, SEL n, Imp r) {
        Bucket* b = k->at + (reinterpret_cast<u64>(n) >> 3 & k->mask);
        Bucket* end = k->at + k->mask + BEYOND;
        while (b < end && b->name) ++b;
        if (b == end) return false;
        b->run = r;
        __atomic_store_n(&b->name, n, __ATOMIC_RELEASE);
        ++k->used;
        return true;
    };
    Cache* now = c->cache;
    if (now != empty_cache() && (now->used + 1) * 4 <= (now->mask + 1) * 3 && place(now, name, run)) return;
    for (u64 slots = now == empty_cache() ? 16 : (now->mask + 1) * 2;; slots *= 2) {
        Cache* fresh = static_cast<Cache*>(calloc(1, sizeof(Cache) + (slots + BEYOND + 1) * sizeof(Bucket)));
        if (!fresh) return;
        fresh->mask = slots - 1;
        bool good = place(fresh, name, run);
        for (u64 i = 0; good && now != empty_cache() && i < now->mask + BEYOND; ++i)
            if (now->at[i].name) good = place(fresh, now->at[i].name, now->at[i].run);
        if (good) return __atomic_store_n(&c->cache, fresh, __ATOMIC_RELEASE);
        free(fresh);
    }
}

inline void forget_all_locked() {
    for (Class c = g_classes; c; c = c->info->next) {
        __atomic_store_n(&c->cache, empty_cache(), __ATOMIC_RELEASE);
        __atomic_store_n(&c->isa->cache, empty_cache(), __ATOMIC_RELEASE);
        judge(*c->info);
    }
}

}

extern "C" mach::oc::Imp mach_objc_find(mach::oc::id self, mach::oc::SEL name, mach::oc::Class c, u64 large);

namespace mach::oc {

inline Imp find(id o, SEL name) {
    const Imp f = cached(o->isa, name);
    return f ? f : mach_objc_find(o, name, o->isa, 0);
}

template <class R = id, class T, class... A>
R send(T* to, SEL name, A... a) {
    id o = reinterpret_cast<id>(to);
    if (!o) return R();
    return reinterpret_cast<R (*)(id, SEL, A...)>(find(o, name))(o, name, a...);
}
template <class R = id, class T, class... A>
R send_above(Kind& from, T* to, SEL name, A... a) {
    id o = reinterpret_cast<id>(to);
    (void)info_of(&from.plain);
    Class c = from.plain.super;
    Imp f = cached(c, name);
    if (!f) f = mach_objc_find(o, name, c, 0);
    return reinterpret_cast<R (*)(id, SEL, A...)>(f)(o, name, a...);
}
template <class R = id, class... A>
R send(Kind& to, SEL name, A... a) {
    return send<R>(&to.plain, name, a...);
}

inline bool answers(id o, SEL name) { return o && entry(o->isa, name) != nullptr; }
template <class T>
bool answers(T* o, SEL name) {
    return answers(reinterpret_cast<id>(o), name);
}

inline bool is_a(Class c, Class of) {
    for (; c; c = c->super)
        if (c == of) return true;
    return false;
}
template <class T>
bool is_a(T* o, Kind& of) {
    return o && is_a(reinterpret_cast<id>(o)->isa, &of.plain);
}

inline void wake_class(Class c) {
    Info* i = info_of(c);
    if (__atomic_load_n(&i->woken, __ATOMIC_ACQUIRE) == 2) return;
    if (c->super) wake_class(c->super);
    u32 seen = 0;
    if (!__atomic_compare_exchange_n(&i->woken, &seen, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE)) {
        if (i->waking == self()) return;
        while (__atomic_load_n(&i->woken, __ATOMIC_ACQUIRE) == 1) futex_wait(&i->woken, 1);
        return;
    }
    i->waking = self();
    const SEL name = SEL_("initialize");
    const MethodEntry* e = entry(c->isa, name);
    if (e && !kind_of(c)) reinterpret_cast<void (*)(id, SEL)>(e->run)(c, name);
    __atomic_store_n(&i->woken, 2, __ATOMIC_RELEASE);
    futex_wake(&i->woken, 0x7FFFFFFF);
}

[[noreturn]] inline void not_there(const char* what) {
    char text[600];
    snprintf(text, sizeof(text), "[machhost] %s used the class %s, which Aphelion's version of macOS's frameworks does not have\n", g_program_name, what);
    say(text);
    abort();
}

}

extern "C" [[gnu::used, gnu::visibility("hidden")]] mach::oc::Imp mach_objc_find(mach::oc::id self, mach::oc::SEL name, mach::oc::Class c, u64 large) {
    using namespace mach::oc;
    Info* i = info_of(c);
    if (i->absent) not_there(i->name);
    if (__atomic_load_n(&i->plain->info->woken, __ATOMIC_ACQUIRE) != 2) wake_class(i->plain);
    const MethodEntry* e = entry(c, name);
    if (!e) {
        const SEL ask = i->meta ? SEL_("resolveClassMethod:") : SEL_("resolveInstanceMethod:");
        const id to = i->plain;
        const MethodEntry* asked = entry(to->isa, ask);
        if (asked && !(i->plain == &NSObject.plain) && reinterpret_cast<bool (*)(id, SEL, SEL)>(asked->run)(to, ask, name)) e = entry(c, name);
    }
    const Imp run = e ? e->run : reinterpret_cast<Imp>(large ? mach_forward_large : mach_forward);
    (void)self;
    remember(c, name, run);
    return run;
}

namespace mach::oc {

inline u64 size_of(Class c) { return (info_of(c)->size + 15ull) & ~15ull; }

inline void build(id o, Class c) {
    if (c->super) build(o, c->super);
    const SEL name = SEL_(".cxx_construct");
    for (const Methods* m = c->info->methods; m; m = m->next)
        for (u32 i = 0; i < m->count; ++i)
            if (m->at[i].name == name) reinterpret_cast<id (*)(id, SEL)>(m->at[i].run)(o, name);
}

inline id make_object(Class c, u64 extra = 0) {
    Info* i = info_of(c);
    if (i->absent) not_there(i->name);
    Head* h = static_cast<Head*>(calloc(1, sizeof(Head) + size_of(c) + extra));
    if (!h) List<u8>::refuse_memory();
    h->count = 1;
    id o = reinterpret_cast<id>(h + 1);
    o->isa = c;
    if (i->builds) build(o, c);
    return o;
}
template <class T>
T* make(Kind& k, u64 extra = 0) {
    return static_cast<T*>(make_object(&k.plain, extra));
}

/// Who points at an object without holding it, and what was tied to it. Both are looked for only if the object says so.
struct WeakPlace {
    id object;
    id* place;
    WeakPlace* next;
};
struct Book {
    id object;
    const void* key;
    id value;
    u64 way;
    Book* next;
};
constexpr u32 WAYS = 1024;
struct Sides {
    WeakPlace* weak[WAYS];
    Book* book[WAYS];
    Lock lock;
};
inline constinit Sides g_sides{};
inline u32 way_of(id o) { return static_cast<u32>(reinterpret_cast<u64>(o) >> 4) % WAYS; }

inline bool counted(id o) {
    Class c = o->isa;
    return !info_of(c)->counts_itself;
}

inline id retain(id o) {
    if (!o) return o;
    if (!counted(o)) return send(o, SEL_("retain"));
    __atomic_add_fetch(&head_of(o)->count, 1, __ATOMIC_RELAXED);
    return o;
}
inline void release_plain(id o) {
    if (__atomic_sub_fetch(&head_of(o)->count, 1, __ATOMIC_ACQ_REL) == 0) send<void>(o, SEL_("dealloc"));
}
inline void release(id o) {
    if (!o) return;
    if (!counted(o)) return send<void>(o, SEL_("release"));
    release_plain(o);
}
template <class T>
T* keep(T* o) {
    return static_cast<T*>(retain(o));
}
template <class T>
void let_go(T*& place) {
    T* old = place;
    place = nullptr;
    release(old);
}
template <class T, class V>
void assign(T*& place, V* value) {
    T* old = place;
    place = static_cast<T*>(retain(value));
    release(old);
}

struct Pool {
    List<id> list;
};
inline Pool& pool() {
    Thread* t = self();
    if (!t->pool) t->pool = calloc(1, sizeof(Pool));
    return *static_cast<Pool*>(t->pool);
}
inline id autorelease(id o) {
    if (o) pool().list.push(o);
    return o;
}
template <class T>
T* later(T* o) {
    return static_cast<T*>(autorelease(o));
}
inline u64 pool_push() { return pool().list.count + 1; }
inline void pool_pop(u64 to) {
    Pool& p = pool();
    if (!to) return;
    while (p.list.count >= to) {
        id o = p.list.last();
        --p.list.count;
        release(o);
    }
}
struct PoolGuard {
    u64 at = pool_push();
    PoolGuard() = default;
    ~PoolGuard() { pool_pop(at); }
    PoolGuard(const PoolGuard&) = delete;
    PoolGuard& operator=(const PoolGuard&) = delete;
};
inline void empty_pool(Thread* t) {
    if (!t->pool) return;
    pool_pop(1);
    static_cast<Pool*>(t->pool)->list.drop();
    free(t->pool);
    t->pool = nullptr;
}

inline void forget_place(id o, id* place) {
    for (WeakPlace** w = &g_sides.weak[way_of(o)]; *w; w = &(*w)->next)
        if ((*w)->place == place && (*w)->object == o) {
            WeakPlace* old = *w;
            *w = old->next;
            return free(old);
        }
}
inline bool lives(id o) { return !counted(o) || __atomic_load_n(&head_of(o)->count, __ATOMIC_ACQUIRE) != 0; }
inline id store_weak(id* place, id o) {
    Guard guard(g_sides.lock);
    if (*place) forget_place(*place, place);
    if (o && !lives(o)) o = nullptr;
    *place = o;
    if (!o || !counted(o)) return o;
    __atomic_or_fetch(&head_of(o)->marks, HAS_WEAK, __ATOMIC_RELAXED);
    WeakPlace*& way = g_sides.weak[way_of(o)];
    way = new (malloc(sizeof(WeakPlace))) WeakPlace{ o, place, way };
    return o;
}
inline id init_weak(id* place, id o) {
    *place = nullptr;
    return store_weak(place, o);
}
inline id load_weak_kept(id* place) {
    Guard guard(g_sides.lock);
    id o = *place;
    if (!o || !counted(o)) return retain(o);
    volatile u32& count = head_of(o)->count;
    u32 seen = count;
    while (seen && !__atomic_compare_exchange_n(&count, &seen, seen + 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {}
    return seen ? o : nullptr;
}
inline id load_weak(id* place) { return autorelease(load_weak_kept(place)); }
inline void copy_weak(id* to, id* from) {
    id o = load_weak_kept(from);
    init_weak(to, o);
    release(o);
}
inline void move_weak(id* to, id* from) {
    copy_weak(to, from);
    store_weak(from, nullptr);
}

inline id tied(id o, const void* key) {
    if (!o) return nullptr;
    Guard guard(g_sides.lock);
    for (const Book* b = g_sides.book[way_of(o)]; b; b = b->next)
        if (b->object == o && b->key == key) return b->way ? autorelease(retain(b->value)) : b->value;
    return nullptr;
}
inline void tie(id o, const void* key, id value, u64 way) {
    if (!o) return;
    if ((way & 0xFF) == 3 && value) value = send(value, SEL_("copy"));
    else if (way & 0xFF) retain(value);
    id old = nullptr;
    {
        Guard guard(g_sides.lock);
        Book** b = &g_sides.book[way_of(o)];
        while (*b && !((*b)->object == o && (*b)->key == key)) b = &(*b)->next;
        if (*b) {
            old = (*b)->way ? (*b)->value : nullptr;
            if (value) {
                (*b)->value = value;
                (*b)->way = way;
            } else {
                Book* gone = *b;
                *b = gone->next;
                free(gone);
            }
        } else if (value) {
            Book*& first = g_sides.book[way_of(o)];
            first = new (malloc(sizeof(Book))) Book{ o, key, value, way, first };
            if (counted(o)) __atomic_or_fetch(&head_of(o)->marks, HAS_BOOKS, __ATOMIC_RELAXED);
        }
    }
    release(old);
}
inline void untie_all(id o) {
    for (;;) {
        id old = nullptr;
        bool any = false;
        {
            Guard guard(g_sides.lock);
            for (Book** b = &g_sides.book[way_of(o)]; *b; b = &(*b)->next) {
                if ((*b)->object != o) continue;
                Book* gone = *b;
                *b = gone->next;
                old = gone->way ? gone->value : nullptr;
                free(gone);
                any = true;
                break;
            }
        }
        if (!any) return;
        release(old);
    }
}

/// The end of an object: what its classes hold, what is tied to it and who points at it, in this order.
inline void take_apart(id o) {
    const SEL name = SEL_(".cxx_destruct");
    for (Class c = o->isa; c; c = c->super) {
        const Info& i = *info_of(c);
        if (i.gone) i.gone(o);
        for (const Methods* m = i.methods; m; m = m->next)
            for (u32 k = 0; k < m->count; ++k)
                if (m->at[k].name == name) reinterpret_cast<void (*)(id, SEL)>(m->at[k].run)(o, name);
    }
    const u32 marks = head_of(o)->marks;
    if (marks & HAS_BOOKS) untie_all(o);
    if (marks & HAS_WEAK) {
        Guard guard(g_sides.lock);
        for (WeakPlace** w = &g_sides.weak[way_of(o)]; *w;) {
            if ((*w)->object != o) {
                w = &(*w)->next;
                continue;
            }
            WeakPlace* gone = *w;
            *gone->place = nullptr;
            *w = gone->next;
            free(gone);
        }
    }
}
inline id dispose(id o) {
    if (!o) return nullptr;
    take_apart(o);
    o->isa = nullptr;
    free(head_of(o));
    return nullptr;
}

struct Classes {
    List<Class> list;
    Lock lock;
};
inline constinit Classes g_named{};

extern Kind* const g_kinds[];
extern const u32 KINDS;

inline Kind* kind_named(const char* name) {
    for (u32 i = 0; i < KINDS; ++i)
        if (strcmp(g_kinds[i]->name, name) == 0) return g_kinds[i];
    return nullptr;
}
inline Kind* kind_of(Class c) {
    static constinit u64 low = 0, high = 0;
    if (!high) {
        u64 l = ~0ull, h = 0;
        for (u32 i = 0; i < KINDS; ++i) {
            l = least(l, lx::at(g_kinds[i]));
            h = most(h, lx::at(g_kinds[i] + 1));
        }
        low = l;
        high = h;
    }
    const u64 at = lx::at(c);
    if (at < low || at >= high) return nullptr;
    for (u32 i = 0; i < KINDS; ++i)
        if (c == &g_kinds[i]->plain || c == &g_kinds[i]->meta) return g_kinds[i];
    return nullptr;
}

inline Class class_named(const char* name) {
    if (!name) return nullptr;
    {
        Guard guard(g_named.lock);
        for (Class c : g_named.list)
            if (strcmp(info_of(c)->name, name) == 0) return c;
    }
    Kind* k = kind_named(name);
    return k ? &k->plain : nullptr;
}

/// A class nobody has written: a program may name it, and stops with its name when it uses it.
inline Class stand_in(const char* name) {
    static constinit List<Kind*> made{};
    for (Kind* k : made)
        if (strcmp(k->name, name) == 0) return &k->plain;
    Kind* k = static_cast<Kind*>(calloc(1, sizeof(Kind)));
    k->name = strdup(name);
    k->plain.isa = k->meta.isa = &k->meta;
    k->plain.super = &NSObject.plain;
    k->meta.super = &NSObject.meta;
    k->plain.cache = k->meta.cache = empty_cache();
    k->plain.info = &k->facts;
    k->meta.info = &k->meta_facts;
    for (Info* i : { &k->facts, &k->meta_facts }) {
        i->name = k->name;
        i->of = i == &k->facts ? &k->plain : &k->meta;
        i->plain = &k->plain;
        i->absent = i->counts_itself = true;
        i->woken = 2;
        i->size = sizeof(ClassRecord);
    }
    k->meta_facts.meta = true;
    made.push(k);
    return &k->plain;
}

inline bool conforms(const ProtocolList* list, const char* name) {
    for (u64 i = 0; list && i < list->count; ++i)
        if (list->at[i] && (strcmp(list->at[i]->name, name) == 0 || conforms(list->at[i]->above, name))) return true;
    return false;
}
inline bool conforms(Class c, const char* name) {
    for (; c; c = c->super)
        for (const Link<ProtocolList>* l = info_of(c)->protocols; l; l = l->next)
            if (conforms(l->what, name)) return true;
    return false;
}

struct Loads {
    const void* image;
    List<Class> classes;
    List<Category*> categories;
};
inline constinit List<Loads> g_loads{};

/// The parts of an image that describe classes, each a list of addresses that the linker has already set right.
struct ImageParts {
    const void* image;
    Class* classes;
    u64 class_count;
    Category** categories;
    u64 category_count;
    SEL* names;
    u64 name_count;
    Protocol** protocols;
    u64 protocol_count;
};

inline void attach(const Category& c) {
    if (!c.of) return;
    Info* plain = info_of(c.of);
    Info* meta = info_of(c.of->isa);
    Guard guard(g_lock);
    add_methods(*plain, read_methods(c.methods));
    add_methods(*meta, read_methods(c.class_methods));
    add_link(plain->protocols, c.protocols);
    add_link(meta->protocols, c.protocols);
    add_link(plain->properties, c.properties);
    forget_all_locked();
}

inline void take_image(const ImageParts& p) {
    for (u64 i = 0; i < p.name_count; ++i) p.names[i] = name_of(p.names[i]);
    for (u64 i = 0; i < p.protocol_count; ++i)
        if (!p.protocols[i]->isa) p.protocols[i]->isa = &ProtocolKind.plain;
    Loads loads{ p.image, {}, {} };
    const SEL load = SEL_("load");
    for (u64 i = 0; i < p.class_count; ++i) {
        Class c = p.classes[i];
        if (!c) continue;
        (void)info_of(c);
        {
            Guard guard(g_named.lock);
            g_named.list.push(c);
        }
        if (has_own(*c->isa->info, load)) loads.classes.push(c);
    }
    for (u64 i = 0; i < p.category_count; ++i) {
        Category* c = p.categories[i];
        if (!c || !c->of) continue;
        if (c->class_methods) {
            Methods* m = read_methods(c->class_methods);
            for (u32 k = 0; m && k < m->count; ++k)
                if (m->at[k].name == load) loads.categories.push(c);
            if (m) free(m->at);
            free(m);
        }
        attach(*c);
    }
    if (loads.classes.count || loads.categories.count) g_loads.push(loads);
}

inline void run_loads(const void* image) {
    const SEL load = SEL_("load");
    for (u64 n = 0; n < g_loads.count; ++n) {
        if (g_loads[n].image != image) continue;
        const Loads l = g_loads[n];
        g_loads.remove(n);
        PoolGuard pool;
        const auto run = [&](Class c, const Methods* m) {
            for (u32 k = 0; m && k < m->count; ++k)
                if (m->at[k].name == load) reinterpret_cast<void (*)(id, SEL)>(m->at[k].run)(c, load);
        };
        const auto last = [](const Methods* m) {
            while (m && m->next) m = m->next;
            return m;
        };
        for (u64 i = 0; i < l.classes.count; ++i) {
            u64 first = i;
            for (u64 k = i + 1; k < l.classes.count; ++k)
                if (is_a(l.classes[first], l.classes[k])) first = k;
            const Class c = l.classes[first];
            l.classes.at[first] = l.classes[i];
            l.classes.at[i] = c;
            run(c, last(c->isa->info->methods));
        }
        for (const Category* c : l.categories) run(c->of, read_methods(c->class_methods));
        return;
    }
}

}
