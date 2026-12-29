#pragma once
#include "nslists.hpp"

namespace mach::oc {

struct Value : Object {
    Str* type;
    u8* at;
    u64 bytes;
};
/// Begins like the constant whole numbers a compiler writes; its constant fractions hold only their value.
struct Number : Object {
    const char* type;
    union {
        i64 whole;
        f64 real;
    };
};
struct Date : Object {
    f64 at;
};
struct Exception : Object {
    Str* name;
    Str* reason;
    id facts;
};
struct Error : Object {
    Str* domain;
    i64 code;
    id facts;
};
struct Url : Object {
    Str* text;
};
struct Uuid : Object {
    u8 at[16];
};
struct Signature : Object {
    char* types;
    List<const char*> part;
};
struct Invocation : Object {
    Signature* how;
    u64* place;
    u8* store;
    u8* result;
    u64 result_bytes;
    bool keeps;
    bool called;
};

MACH_KIND(NSValue, NSObject, Value)
MACH_KIND(NSNumber, NSValue, Number)
MACH_KIND_AS(NumberTrue, "__NSCFBoolean", &NSNumber, sizeof(Number))
MACH_KIND_AS(ConstantWhole, "NSConstantIntegerNumber", &NSNumber, sizeof(Number))
MACH_KIND_AS(ConstantDouble, "NSConstantDoubleNumber", &NSNumber, 16)
MACH_KIND_AS(ConstantFloat, "NSConstantFloatNumber", &NSNumber, 16)
MACH_KIND(NSNull, NSObject, NsObject)
MACH_KIND(NSDate, NSObject, Date)
MACH_KIND(NSException, NSObject, Exception)
MACH_KIND(NSError, NSObject, Error)
MACH_KIND(NSURL, NSObject, Url)
MACH_KIND(NSUUID, NSObject, Uuid)
MACH_KIND(NSMethodSignature, NSObject, Signature)
MACH_KIND(NSInvocation, NSObject, Invocation)

struct Kept {
    Head head;
    Number number;
};
inline constexpr char TYPES[] = "c\0C\0s\0S\0i\0I\0q\0Q\0f\0d";
inline constinit Kept g_true{ { 1, 0, 0 }, { { &NumberTrue.plain }, TYPES, { 1 } } };
inline constinit Kept g_false{ { 1, 0, 0 }, { { &NumberTrue.plain }, TYPES, { 0 } } };
struct KeptNull {
    Head head;
    NsObject object;
};
inline constinit KeptNull g_null{ { 1, 0, 0 }, { { &NSNull.plain } } };
inline id null_object() { return &g_null.object; }

inline bool is_real(char type) { return type == 'd' || type == 'f'; }
inline const char* type_text(char type) {
    for (u32 i = 0; i < sizeof(TYPES); i += 2)
        if (TYPES[i] == type) return TYPES + i;
    return TYPES;
}
inline char type_of(const Number* n) { return n->isa == &ConstantDouble.plain ? 'd' : n->isa == &ConstantFloat.plain ? 'f' : *n->type; }
inline f64 fraction(const Number* n) {
    if (n->isa == &ConstantDouble.plain) return *reinterpret_cast<const f64*>(&n->type);
    if (n->isa == &ConstantFloat.plain) return *reinterpret_cast<const f32*>(&n->type);
    return n->real;
}
inline Number* new_number(char type, i64 whole) {
    Number* n = make<Number>(NSNumber);
    n->type = type_text(type);
    n->whole = whole;
    return n;
}
inline Number* new_real(char type, f64 real) {
    Number* n = make<Number>(NSNumber);
    n->type = type_text(type);
    n->real = real;
    return n;
}
inline id truth(bool v) { return v ? &g_true.number : &g_false.number; }
inline id number(i64 v) { return later(new_number('q', v)); }
inline id number(f64 v) { return later(new_real('d', v)); }
inline i64 whole_of(const Number* n) {
    if (!is_real(type_of(n))) return n->whole;
    const f64 v = fraction(n);
    if (v != v) return 0;
    return v >= 9.2233720368547758e18 ? 0x7FFFFFFFFFFFFFFFll : v <= -9.2233720368547758e18 ? -0x7FFFFFFFFFFFFFFFll - 1 : static_cast<i64>(v);
}
inline f64 real_of(const Number* n) { return is_real(type_of(n)) ? fraction(n) : type_of(n) == 'Q' ? static_cast<f64>(static_cast<u64>(n->whole)) : static_cast<f64>(n->whole); }

/// The shortest digits that read back as the same number.
inline void write_real(f64 v, bool narrow, char* to, u64 room) {
    if (v != v) {
        strlcpy(to, "nan", room);
        return;
    }
    if (v - v != 0) {
        strlcpy(to, v < 0 ? "-inf" : "inf", room);
        return;
    }
    for (i32 digits = narrow ? 6 : 15; digits <= (narrow ? 9 : 17); ++digits) {
        snprintf(to, room, "%.*g", digits, v);
        const f64 back = strtod(to, nullptr);
        if (narrow ? static_cast<f32>(back) == static_cast<f32>(v) : back == v) return;
    }
}
inline Str* number_text(const Number* n) {
    char b[64];
    if (is_real(type_of(n))) write_real(fraction(n), type_of(n) == 'f', b, sizeof(b));
    else if (type_of(n) == 'Q') snprintf(b, sizeof(b), "%llu", static_cast<u64>(n->whole));
    else snprintf(b, sizeof(b), "%lld", n->whole);
    return text(b);
}
inline i64 compare(const Number* a, const Number* b) {
    if (is_real(type_of(a)) || is_real(type_of(b))) {
        const f64 x = real_of(a), y = real_of(b);
        return x < y ? -1 : x > y ? 1 : 0;
    }
    const __int128 x = type_of(a) == 'Q' ? static_cast<__int128>(static_cast<u64>(a->whole)) : a->whole;
    const __int128 y = type_of(b) == 'Q' ? static_cast<__int128>(static_cast<u64>(b->whole)) : b->whole;
    return x < y ? -1 : x > y ? 1 : 0;
}

/// What a type in a method's description takes: its size, and which registers carry it.
struct Measure {
    u64 size;
    u64 align;
    u8 real[2];
    bool memory;
};
inline const char* skip_marks(const char* t) {
    while (*t && strchr("rnNoORVA", *t)) ++t;
    return t;
}
inline const char* measure(const char* t, u64 at, Measure* m) {
    t = skip_marks(t);
    const auto one = [&](u64 bytes, bool real) {
        const u64 where = (at + m->size + bytes - 1) & ~(bytes - 1);
        m->align = most(m->align, bytes);
        m->size = where + bytes - at;
        if (where + bytes > 16) m->memory = true;
        else if (!real) m->real[where / 8] = 0;
        else if (m->real[where / 8] == 2) m->real[where / 8] = 1;
    };
    switch (*t) {
        case 'c': case 'C': case 'B': one(1, false); return t + 1;
        case 's': case 'S': one(2, false); return t + 1;
        case 'i': case 'I': case 'l': case 'L': one(4, false); return t + 1;
        case 'f': one(4, true); return t + 1;
        case 'd': one(8, true); return t + 1;
        case 'D': m->memory = true; one(16, true); return t + 1;
        case 'v': return t + 1;
        case 'q': case 'Q': case ':': case '#': case '*': one(8, false); return t + 1;
        case '@':
            one(8, false);
            ++t;
            if (*t == '?') {
                ++t;
                if (*t == '<') {
                    u32 deep = 0;
                    do {
                        deep += *t == '<';
                        deep -= *t == '>';
                        ++t;
                    } while (*t && deep);
                }
            } else if (*t == '"') {
                for (++t; *t && *t != '"'; ++t) {}
                if (*t) ++t;
            }
            return t;
        case '^': {
            one(8, false);
            Measure unused{};
            return measure(t + 1, 0, &unused);
        }
        case '?': return t + 1;
        case 'b':
            for (++t; *t >= '0' && *t <= '9'; ++t) {}
            one(4, false);
            return t;
        case '[': {
            u64 n = 0;
            for (++t; *t >= '0' && *t <= '9'; ++t) n = n * 10 + static_cast<u64>(*t - '0');
            const char* each = t;
            for (u64 i = 0; i < most<u64>(least<u64>(n, 4096), 1); ++i) t = measure(each, at, m);
            return *t == ']' ? t + 1 : t;
        }
        case '{': case '(': {
            const char end = *t == '{' ? '}' : ')';
            const char* name = ++t;
            while (*t && *t != '=' && *t != end) ++t;
            (void)name;
            if (*t == '=') ++t;
            u64 widest = m->size;
            const u64 start = m->size;
            while (*t && *t != end) {
                if (*t == '"') {
                    for (++t; *t && *t != '"'; ++t) {}
                    if (*t) ++t;
                }
                if (end == ')') m->size = start;
                const char* next = measure(t, at, m);
                if (next == t) break;
                t = next;
                widest = most(widest, m->size);
            }
            m->size = (widest + most<u64>(m->align, 1) - 1) & ~(most<u64>(m->align, 1) - 1);
            return *t == end ? t + 1 : t;
        }
        default: return *t ? t + 1 : t;
    }
}
inline Measure measure(const char* t) {
    Measure m{ 0, 1, { 2, 2 }, false };
    measure(t, 0, &m);
    if (m.size > 16) m.memory = true;
    return m;
}

inline id signature_of(const char* types) {
    if (!types) return nullptr;
    Signature* s = make<Signature>(NSMethodSignature);
    s->types = strdup(types);
    const char* t = s->types;
    while (*t) {
        const char* first = skip_marks(t);
        s->part.push(first);
        Measure unused{ 0, 1, { 2, 2 }, false };
        const char* next = measure(t, 0, &unused);
        if (next == t) break;
        t = next;
        while (*t >= '0' && *t <= '9') ++t;
    }
    if (!s->part.count) s->part.push("v");
    return later(s);
}

/// The registers and the stack of a call, as `mach_call` loads them and `mach_forward` keeps them.
struct Frame {
    f64 real[8][2];
    u64 pad;
    u64 r9, r8, rcx, rdx, rsi, rdi, rax;
    u64 base, back;
    u64 stack[];

    u64& whole(u32 i) { return i < 3 ? (i == 0 ? rdi : i == 1 ? rsi : rdx) : i == 3 ? rcx : i == 4 ? r8 : r9; }
    f64* vector(u32 i) { return real[7 - i]; }
};
static_assert(__builtin_offsetof(Frame, stack) == 208 && __builtin_offsetof(Frame, rax) == 184);

struct Call {
    u64 whole[6];
    f64 real[8];
    const u64* stack;
    u64 stack_words;
    Imp run;
    u64 back[2];
    f64 back_real[2];
};

}

asm(R"(
.text
.globl mach_call
.hidden mach_call
.p2align 4
.type mach_call, @function
mach_call:
    .cfi_startproc
    pushq %rbp
    .cfi_def_cfa_offset 16
    .cfi_offset 6, -16
    movq %rsp, %rbp
    .cfi_def_cfa_register 6
    pushq %rbx
    subq $8, %rsp
    .cfi_offset 3, -24
    movq %rdi, %rbx
    movq 120(%rbx), %rcx
    movq 112(%rbx), %rsi
    leaq 1(%rcx), %rax
    andq $-2, %rax
    shlq $3, %rax
    subq %rax, %rsp
    movq %rsp, %rdi
    cld
    rep movsq
    movsd 48(%rbx), %xmm0
    movsd 56(%rbx), %xmm1
    movsd 64(%rbx), %xmm2
    movsd 72(%rbx), %xmm3
    movsd 80(%rbx), %xmm4
    movsd 88(%rbx), %xmm5
    movsd 96(%rbx), %xmm6
    movsd 104(%rbx), %xmm7
    movq 0(%rbx), %rdi
    movq 8(%rbx), %rsi
    movq 16(%rbx), %rdx
    movq 24(%rbx), %rcx
    movq 32(%rbx), %r8
    movq 40(%rbx), %r9
    movl $8, %eax
    callq *128(%rbx)
    movq %rax, 136(%rbx)
    movq %rdx, 144(%rbx)
    movsd %xmm0, 152(%rbx)
    movsd %xmm1, 160(%rbx)
    movq -8(%rbp), %rbx
    leave
    .cfi_def_cfa 7, 8
    ret
    .cfi_endproc
.size mach_call, .-mach_call
)");
extern "C" void mach_call(mach::oc::Call* c);
static_assert(__builtin_offsetof(mach::oc::Call, run) == 128 && __builtin_offsetof(mach::oc::Call, back_real) == 152);

namespace mach::oc {

inline Invocation* new_invocation(Signature* how) {
    Invocation* v = make<Invocation>(NSInvocation);
    v->how = keep(how);
    const u64 n = how->part.count;
    v->place = static_cast<u64*>(calloc(n + 1, 8));
    u64 bytes = 0;
    for (u64 i = 1; i < n; ++i) {
        v->place[i] = bytes;
        bytes += (most<u64>(measure(how->part[i]).size, 8) + 15) & ~15ull;
    }
    v->place[0] = bytes;
    v->store = static_cast<u8*>(calloc(1, bytes + 16));
    v->result_bytes = measure(how->part[0]).size;
    v->result = static_cast<u8*>(calloc(1, v->result_bytes + 32));
    return v;
}

template <class Whole, class Real, class Stack>
void place_arguments(const Invocation* v, bool large, Whole whole, Real real, Stack stack) {
    u32 wholes = large ? 1 : 0, reals = 0;
    u64 words = 0;
    for (u64 i = 1; i < v->how->part.count; ++i) {
        const Measure m = measure(v->how->part[i]);
        u8* at = v->store + v->place[i];
        const u32 parts = m.size > 8 ? 2 : 1;
        u32 needs_whole = 0, needs_real = 0;
        for (u32 k = 0; k < parts; ++k) ++(m.real[k] == 1 ? needs_real : needs_whole);
        if (!m.memory && wholes + needs_whole <= 6 && reals + needs_real <= 8) {
            for (u32 k = 0; k < parts; ++k)
                if (m.real[k] == 1) real(reals++, at + 8 * k);
                else whole(wholes++, at + 8 * k);
            continue;
        }
        if (m.align > 8 && (words & 1)) ++words;
        for (u64 k = 0; k < (m.size + 7) / 8; ++k) stack(words++, at + 8 * k);
    }
}

inline void run_invocation(Invocation* v, Imp run) {
    Call c{};
    const Measure back = measure(v->how->part[0]);
    List<u64> stack{};
    const bool large = back.memory;
    if (large) c.whole[0] = lx::at(v->result);
    place_arguments(
        v, large, [&](u32 i, const u8* from) { memcpy(&c.whole[i], from, 8); }, [&](u32 i, const u8* from) { memcpy(&c.real[i], from, 8); },
        [&](u64 i, const u8* from) {
            u64 w;
            memcpy(&w, from, 8);
            while (stack.count < i) stack.push(0);
            stack.push(w);
        });
    c.stack = stack.at;
    c.stack_words = stack.count;
    c.run = run;
    mach_call(&c);
    stack.drop();
    v->called = true;
    if (large) return;
    u32 whole = 0, real = 0;
    for (u32 k = 0; k * 8 < v->result_bytes; ++k) memcpy(v->result + 8 * k, back.real[k] == 1 ? static_cast<const void*>(&c.back_real[real++]) : &c.back[whole++], 8);
}

inline constinit bool (*g_forgive)(id, SEL) = nullptr;

}

extern "C" [[gnu::used, gnu::visibility("hidden")]] mach::oc::Imp mach_objc_forward(mach::oc::Frame* f, u64 large) {
    using namespace mach::oc;
    const id o = reinterpret_cast<id>(large ? f->rsi : f->rdi);
    const SEL name = reinterpret_cast<SEL>(large ? f->rdx : f->rsi);
    const id other = send(o, SEL_("forwardingTargetForSelector:"), name);
    if (other && other != o) {
        (large ? f->rsi : f->rdi) = mach::lx::at(other);
        return find(other, name);
    }
    Signature* how = send<Signature*>(o, SEL_("methodSignatureForSelector:"), name);
    if (!how) {
        if (!large && g_forgive && g_forgive(o, name)) {
            f->rax = f->rdx = 0;
            return nullptr;
        }
        send<void>(o, SEL_("doesNotRecognizeSelector:"), name);
        mach::abort();
    }
    Invocation* v = later(new_invocation(how));
    place_arguments(
        v, large != 0, [&](u32 i, u8* to) { memcpy(to, &f->whole(i), 8); }, [&](u32 i, u8* to) { memcpy(to, f->vector(i), 8); }, [&](u64 i, u8* to) { memcpy(to, &f->stack[i], 8); });
    send<void>(o, SEL_("forwardInvocation:"), v);
    if (large) {
        memcpy(reinterpret_cast<void*>(f->rdi), v->result, v->result_bytes);
        f->rax = f->rdi;
        return nullptr;
    }
    const Measure back = measure(how->part[0]);
    u32 whole = 0, real = 0;
    for (u32 k = 0; k * 8 < v->result_bytes && k < 2; ++k) memcpy(back.real[k] == 1 ? static_cast<void*>(f->vector(real++)) : whole++ ? &f->rdx : &f->rax, v->result + 8 * k, 8);
    return nullptr;
}

namespace mach::oc {

inline Exception* new_exception(id name, id reason, id facts) {
    Exception* e = make<Exception>(NSException);
    e->name = static_cast<Str*>(retain(name));
    e->reason = static_cast<Str*>(retain(reason));
    e->facts = retain(facts);
    return e;
}
[[noreturn]] inline void raise(const char* name, const char* f, ...) {
    VaList args;
    __builtin_va_start(args, f);
    FormatSink sink;
    (void)fmt::format(sink, f, args);
    __builtin_va_end(args);
    Str* reason = later(read_utf8(sink.list.at, sink.list.count, false));
    sink.list.drop();
    throw_object(new_exception(text(name), reason, nullptr));
}

inline Error* new_error(id domain, i64 code, id facts) {
    Error* e = make<Error>(NSError);
    e->domain = static_cast<Str*>(retain(domain));
    e->code = code;
    e->facts = retain(facts);
    return e;
}
inline id error_with(const char* domain, i64 code, const char* what) {
    Dict* d = later(new_dict());
    put(d, "NSLocalizedDescription", text(what));
    return later(new_error(text(domain), code, d));
}
inline id file_error(i32 error, const Str* path, bool writes) {
    const char* name = path ? bytes_of(last_part(path)) : "";
    i64 code = writes ? 512 : 256;
    const char* why = "";
    if (error == ENOENT) {
        code = writes ? 4 : 260;
        why = writes ? " because the folder doesn’t exist" : " because there is no such file";
    } else if (error == EACCES || error == EPERM) {
        code = writes ? 513 : 257;
        why = " because you don’t have permission";
    } else if (error == EEXIST) {
        code = 516;
        why = " because an item with the same name already exists";
    } else if (error == -1) {
        code = writes ? 517 : 261;
        why = " because its text is in another form";
    }
    Dict* d = later(new_dict());
    char line[1200];
    snprintf(line, sizeof(line), "The file “%s” couldn’t be %s%s.", name, writes ? "saved" : "opened", why);
    put(d, "NSLocalizedDescription", text(line));
    if (path) put(d, "NSFilePath", const_cast<Str*>(path));
    if (error > 0) put(d, "NSUnderlyingError", later(new_error(text("NSPOSIXErrorDomain"), error, nullptr)));
    return later(new_error(text("NSCocoaErrorDomain"), code, d));
}

inline bool read_whole(const char* path, List<u8>* to, i32* error) {
    const i32 fd = open(path, O_RDONLY | O_CLOEXEC, 0);
    if (fd < 0) {
        *error = *error_place();
        return false;
    }
    for (;;) {
        to->reserve(to->count + 65536);
        const i64 n = read(fd, to->at + to->count, 65536);
        if (n < 0) {
            *error = *error_place();
            close(fd);
            to->drop();
            return false;
        }
        if (!n) break;
        to->count += static_cast<u64>(n);
    }
    close(fd);
    return true;
}
inline bool write_whole(const char* path, const void* from, u64 bytes, bool safely, i32* error) {
    char other[PATH_MAX + 32];
    snprintf(other, sizeof(other), safely ? "%s.%08x" : "%s", path, arc4random());
    const auto refuse = [&] {
        *error = *error_place();
        return false;
    };
    const i32 fd = open(other, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return refuse();
    const u8* at = static_cast<const u8*>(from);
    while (bytes) {
        const i64 n = write(fd, at, bytes);
        if (n <= 0) {
            refuse();
            close(fd);
            if (safely) unlink(other);
            return false;
        }
        at += n;
        bytes -= static_cast<u64>(n);
    }
    if (close(fd) < 0) return refuse();
    if (safely && rename(other, path) < 0) {
        refuse();
        unlink(other);
        return false;
    }
    return true;
}

inline void add_escaped(Str* to, const Str* s, const char* plain) {
    const char* b = bytes_of(s);
    for (; *b; ++b) {
        const u8 u = static_cast<u8>(*b);
        const bool good = (u >= '0' && u <= '9') || (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || strchr(plain, u);
        char one[4] = { static_cast<char>(u), 0, 0, 0 };
        if (!good) snprintf(one, sizeof(one), "%%%02X", u);
        append(to, text(one));
    }
}
inline Str* unescaped(const Str* s) {
    const char* b = bytes_of(s);
    List<char> list{};
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; };
    for (; *b; ++b) {
        if (*b == '%' && digit(b[1]) >= 0 && digit(b[2]) >= 0) {
            list.push(static_cast<char>(digit(b[1]) << 4 | digit(b[2])));
            b += 2;
        } else list.push(*b);
    }
    Str* to = later(read_utf8(list.at, list.count, false));
    list.drop();
    return to;
}
inline Url* new_url(Str* s) {
    Url* u = make<Url>(NSURL);
    u->text = keep(s);
    return u;
}
inline Url* file_url(const Str* path, bool folder = false) {
    if (!path) return nullptr;
    Str* s = later(new_text(NSMutableString, 32));
    append(s, text("file://"));
    if (!path->count || unit(path, 0) != '/') {
        char here[PATH_MAX];
        if (getcwd(here, sizeof(here))) add_escaped(s, text(here), "/-._~!$&'()*+,;=:@");
        append(s, text("/"));
    }
    add_escaped(s, path, "/-._~!$&'()*+,;=:@");
    if (folder && unit(s, s->count - 1) != '/') append(s, text("/"));
    return later(new_url(s));
}
/// The parts of an address: where each one begins and how long it is.
struct UrlParts {
    Range scheme{ 0, 0 }, user{ 0, 0 }, host{ 0, 0 }, port{ 0, 0 }, path{ 0, 0 }, query{ 0, 0 }, fragment{ 0, 0 };
    bool has_host = false, has_query = false, has_fragment = false;
};
inline UrlParts parts_of(const Str* s) {
    UrlParts p;
    u64 at = 0, end = s->count;
    for (u64 i = 0; i < end; ++i) {
        const u32 u = unit(s, i);
        if (u == ':' && i) {
            p.scheme = { 0, i };
            at = i + 1;
        }
        if (!((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (i && ((u >= '0' && u <= '9') || u == '+' || u == '-' || u == '.')))) break;
    }
    const auto find = [&](u64 from, u64 to, u32 what) {
        while (from < to && unit(s, from) != what) ++from;
        return from;
    };
    const u64 hash = find(at, end, '#');
    if (hash < end) {
        p.has_fragment = true;
        p.fragment = { hash + 1, end - hash - 1 };
        end = hash;
    }
    const u64 ask = find(at, end, '?');
    if (ask < end) {
        p.has_query = true;
        p.query = { ask + 1, end - ask - 1 };
        end = ask;
    }
    if (at + 1 < end && unit(s, at) == '/' && unit(s, at + 1) == '/') {
        p.has_host = true;
        at += 2;
        const u64 stop = find(at, end, '/');
        const u64 who = find(at, stop, '@');
        if (who < stop) {
            p.user = { at, who - at };
            at = who + 1;
        }
        const u64 colon = find(at, stop, ':');
        p.host = { at, colon - at };
        if (colon < stop) p.port = { colon + 1, stop - colon - 1 };
        at = stop;
    }
    p.path = { at, end - at };
    return p;
}
inline Str* part_of(const Str* s, Range r) { return later(cut(s, r.at, r.count)); }
inline Str* path_of(id url) {
    if (!url) return nullptr;
    if (is_text(url)) return static_cast<Str*>(url);
    const Str* s = static_cast<Url*>(url)->text;
    Str* p = unescaped(part_of(s, parts_of(s).path));
    return p->count > 1 && unit(p, p->count - 1) == '/' ? later(cut(p, 0, p->count - 1)) : p;
}

inline void date_parts(f64 at, bool local, Tm* t) {
    const i64 seconds = static_cast<i64>(floor(at)) + 978307200;
    if (local) localtime_r(&seconds, t);
    else gmtime_r(&seconds, t);
}
inline f64 now_date() {
    Timespec t{};
    clock_gettime(0, &t);
    return static_cast<f64>(t.sec - 978307200) + static_cast<f64>(t.nsec) / 1e9;
}
inline Date* new_date(f64 at) {
    Date* d = make<Date>(NSDate);
    d->at = at;
    return d;
}

/// Values by their name: the getter if there is one, or the variable itself.
inline id boxed(const void* at, const char* type) {
    type = skip_marks(type);
    const auto as = [&]<class T>(T) {
        T v;
        memcpy(&v, at, sizeof(T));
        return v;
    };
    switch (*type) {
        case '@': case '#': return as(static_cast<id>(nullptr));
        case 'c': return as(static_cast<signed char>(0)) == 0 || as(static_cast<signed char>(0)) == 1 ? truth(as(static_cast<signed char>(0))) : number(static_cast<i64>(as(static_cast<signed char>(0))));
        case 'B': return truth(as(static_cast<u8>(0)));
        case 'C': return number(static_cast<i64>(as(static_cast<u8>(0))));
        case 's': return number(static_cast<i64>(as(static_cast<i16>(0))));
        case 'S': return number(static_cast<i64>(as(static_cast<u16>(0))));
        case 'i': case 'l': return number(static_cast<i64>(as(static_cast<i32>(0))));
        case 'I': case 'L': return number(static_cast<i64>(as(static_cast<u32>(0))));
        case 'q': return number(as(static_cast<i64>(0)));
        case 'Q': return later(new_number('Q', as(static_cast<i64>(0))));
        case 'd': return number(as(0.0));
        case 'f': return later(new_real('f', static_cast<f64>(as(0.0f))));
        default: return send(NSValue, SEL_("valueWithBytes:objCType:"), at, type);
    }
}
inline bool unboxed(id value, const char* type, void* to) {
    type = skip_marks(type);
    const auto put_in = [&](auto v) { memcpy(to, &v, sizeof(v)); };
    if (*type == '@' || *type == '#') {
        put_in(value);
        return true;
    }
    if (*type == '{') {
        if (value) send<void>(value, SEL_("getValue:"), to);
        return value != nullptr;
    }
    const i64 whole = value ? send<i64>(value, SEL_("longLongValue")) : 0;
    switch (*type) {
        case 'c': case 'C': case 'B': put_in(static_cast<u8>(whole)); return true;
        case 's': case 'S': put_in(static_cast<u16>(whole)); return true;
        case 'i': case 'I': case 'l': case 'L': put_in(static_cast<u32>(whole)); return true;
        case 'q': case 'Q': put_in(whole); return true;
        case 'd': put_in(value ? send<f64>(value, SEL_("doubleValue")) : 0.0); return true;
        case 'f': put_in(static_cast<f32>(value ? send<f64>(value, SEL_("doubleValue")) : 0.0)); return true;
        default: return false;
    }
}
inline const IvarEntry* variable_of(id o, const Str* key, const char* cap) {
    const char* k = bytes_of(key);
    char name[256];
    for (const char* f : { "_%s", "_is%s", "%s", "is%s" }) {
        snprintf(name, sizeof(name), f, f[1] == 'i' || f[0] == 'i' ? cap : k);
        if (const IvarEntry* i = api::class_get_ivar(o->isa, name)) return i;
    }
    return nullptr;
}
inline void capital(const Str* key, char* to, u64 room) {
    strlcpy(to, bytes_of(key), room);
    if (*to >= 'a' && *to <= 'z') *to = static_cast<char>(*to - 32);
}
inline id value_for_key(id o, Str* key) {
    if (!key) return nullptr;
    char cap[200], name[256];
    capital(key, cap, sizeof(cap));
    for (const char* f : { "get%s", "%s", "is%s" }) {
        snprintf(name, sizeof(name), f, f[0] == '%' ? bytes_of(key) : cap);
        const SEL s = g_names.find(name, false);
        const MethodEntry* e = s ? entry(o->isa, s) : nullptr;
        if (!e) continue;
        Signature* how = static_cast<Signature*>(signature_of(e->types));
        if (how->part.count != 3 || *how->part[0] == 'v') continue;
        Invocation* v = later(new_invocation(how));
        memcpy(v->store + v->place[1], &o, 8);
        memcpy(v->store + v->place[2], &s, 8);
        run_invocation(v, e->run);
        return boxed(v->result, how->part[0]);
    }
    if (const IvarEntry* i = variable_of(o, key, cap)) return boxed(reinterpret_cast<const u8*>(o) + api::ivar_get_offset(i), i->type);
    return send(o, SEL_("valueForUndefinedKey:"), key);
}
inline void set_value_for_key(id o, id value, Str* key) {
    char cap[200], name[256];
    capital(key, cap, sizeof(cap));
    for (const char* f : { "set%s:", "_set%s:" }) {
        snprintf(name, sizeof(name), f, cap);
        const SEL s = g_names.find(name, false);
        const MethodEntry* e = s ? entry(o->isa, s) : nullptr;
        if (!e) continue;
        Signature* how = static_cast<Signature*>(signature_of(e->types));
        if (how->part.count != 4) continue;
        Invocation* v = later(new_invocation(how));
        memcpy(v->store + v->place[1], &o, 8);
        memcpy(v->store + v->place[2], &s, 8);
        if (!unboxed(value, how->part[3], v->store + v->place[3])) break;
        return run_invocation(v, e->run);
    }
    if (const IvarEntry* i = variable_of(o, key, cap)) {
        u8* at = reinterpret_cast<u8*>(o) + api::ivar_get_offset(i);
        if (*skip_marks(i->type) == '@') return assign(*reinterpret_cast<id*>(at), value);
        if (unboxed(value, i->type, at)) return;
    }
    send<void>(o, SEL_("setValue:forUndefinedKey:"), value, key);
}
inline id sum_up(const Array* a, Str* how, Str* rest) {
    f64 sum = 0;
    id best = nullptr;
    Array* list = later(new_list());
    if (same(how, "@count")) return number(static_cast<i64>(a->count));
    for (u64 i = 0; i < a->count; ++i) {
        id v = rest ? send(a->at[i], SEL_("valueForKeyPath:"), rest) : a->at[i];
        if (!v) continue;
        if (same(how, "@max")) best = !best || send<i64>(best, SEL_("compare:"), v) < 0 ? v : best;
        else if (same(how, "@min")) best = !best || send<i64>(best, SEL_("compare:"), v) > 0 ? v : best;
        else if (same(how, "@unionOfObjects") || (same(how, "@distinctUnionOfObjects") && place_of(list, v) == NOT_FOUND)) put(list, v);
        else if (same(how, "@sum") || same(how, "@avg")) sum += send<f64>(v, SEL_("doubleValue"));
    }
    if (same(how, "@max") || same(how, "@min")) return best;
    if (same(how, "@sum")) return number(sum);
    if (same(how, "@avg")) return number(a->count ? sum / static_cast<f64>(a->count) : 0.0);
    return list;
}
inline id value_for_path(id o, Str* path) {
    while (o && path) {
        u64 at = 0;
        while (at < path->count && unit(path, at) != '.') ++at;
        Str* first = later(cut(path, 0, at));
        path = at < path->count ? later(cut(path, at + 1, path->count - at - 1)) : nullptr;
        if (first->count && unit(first, 0) == '@' && (is_a(o, NSArray) || is_a(o, NSSet) || is_a(o, NSDictionary))) return sum_up(listed(o), first, path);
        o = send(o, SEL_("valueForKey:"), first);
    }
    return o;
}

inline void set_value_for_path(id o, id value, Str* path) {
    u64 at = path->count;
    while (at && unit(path, at - 1) != '.') --at;
    if (at) {
        o = value_for_path(o, later(cut(path, 0, at - 1)));
        path = later(cut(path, at, path->count - at));
    }
    send<void>(o, SEL_("setValue:forKey:"), value, path);
}

MACH_FILL(NSValue) {
    c.gone([](Value* v) {
        if (is_a(v, NSNumber)) return;
        release(v->type);
        free(v->at);
    });
    c.at("valueWithBytes:objCType:", [](Class c, SEL, const void* from, const char* type) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithBytes:objCType:"), from, type)); });
    c.at("value:withObjCType:", [](Class c, SEL, const void* from, const char* type) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithBytes:objCType:"), from, type)); });
    c.on("initWithBytes:objCType:", [](Value* self, SEL, const void* from, const char* type) -> id {
        self->bytes = measure(type).size;
        self->type = keep(text(type));
        self->at = static_cast<u8*>(malloc(self->bytes + 1));
        memcpy(self->at, from, self->bytes);
        return self;
    });
    static constexpr auto keep_value = [](const auto& v, const char* type) { return send(NSValue, SEL_("valueWithBytes:objCType:"), static_cast<const void*>(&v), type); };
    c.at("valueWithPoint:", [](Class, SEL, Point v) -> id { return keep_value(v, "{CGPoint=dd}"); });
    c.at("valueWithSize:", [](Class, SEL, Size v) -> id { return keep_value(v, "{CGSize=dd}"); });
    c.at("valueWithRect:", [](Class, SEL, Rect v) -> id { return keep_value(v, "{CGRect={CGPoint=dd}{CGSize=dd}}"); });
    c.at("valueWithRange:", [](Class, SEL, Range v) -> id { return keep_value(v, "{_NSRange=QQ}"); });
    c.at("valueWithPointer:", [](Class, SEL, void* v) -> id { return keep_value(v, "^v"); });
    c.at("valueWithNonretainedObject:", [](Class, SEL, id v) -> id { return keep_value(v, "^v"); });
    c.on("getValue:", [](Value* self, SEL, void* to) { memcpy(to, self->at, self->bytes); });
    c.on("getValue:size:", [](Value* self, SEL, void* to, u64 room) { memcpy(to, self->at, least(room, self->bytes)); });
    c.on("objCType", [](Value* self, SEL) -> const char* { return bytes_of(self->type); });
    static constexpr auto read = []<class T>(const Value* v, T none) {
        if (v->bytes >= sizeof(T)) memcpy(&none, v->at, sizeof(T));
        return none;
    };
    c.on("pointValue", [](Value* self, SEL) -> Point { return read(self, Point{}); });
    c.on("sizeValue", [](Value* self, SEL) -> Size { return read(self, Size{}); });
    c.on("rectValue", [](Value* self, SEL) -> Rect { return read(self, Rect{}); });
    c.on("rangeValue", [](Value* self, SEL) -> Range { return read(self, Range{}); });
    c.on("pointerValue", [](Value* self, SEL) -> void* { return read(self, static_cast<void*>(nullptr)); });
    c.on("nonretainedObjectValue", [](Value* self, SEL) -> id { return read(self, static_cast<id>(nullptr)); });
    c.on("isEqualToValue:", [](id self, SEL, id o) { return send<bool>(self, SEL_("isEqual:"), o); });
    c.on("isEqual:", [](Value* self, SEL, id other) {
        const Value* o = static_cast<Value*>(other);
        return is_a(other, NSValue) && !is_a(other, NSNumber) && same(self->type, o->type) && memcmp(self->at, o->at, self->bytes) == 0;
    });
    c.on("hash", [](Value* self, SEL) -> u64 {
        u64 h = self->bytes;
        for (u64 i = 0; i < self->bytes; ++i) h = h * 31 + self->at[i];
        return h;
    });
    c.on("copyWithZone:", [](id self, SEL, void*) -> id { return retain(self); });
    c.on("description", [](Value* self, SEL) -> id {
        const char* t = bytes_of(self->type);
        if (strncmp(t, "{CGPoint", 8) == 0) return text_of("NSPoint: {%g, %g}", read(self, Point{}).x, read(self, Point{}).y);
        if (strncmp(t, "{CGSize", 7) == 0) return text_of("NSSize: {%g, %g}", read(self, Size{}).w, read(self, Size{}).h);
        if (strncmp(t, "{CGRect", 7) == 0) {
            const Rect r = read(self, Rect{});
            return text_of("NSRect: {{%g, %g}, {%g, %g}}", r.x, r.y, r.w, r.h);
        }
        if (strncmp(t, "{_NSRange", 9) == 0) return text_of("NSRange: {%llu, %llu}", read(self, Range{}).at, read(self, Range{}).count);
        return text_of("<%s: %p>", class_name(self), static_cast<void*>(self));
    });
}

MACH_FILL(NumberTrue) { stays<Number>(c); }
MACH_FILL(ConstantWhole) { stays<Number>(c); }
MACH_FILL(ConstantDouble) { stays<Number>(c); }
MACH_FILL(ConstantFloat) { stays<Number>(c); }

template <char TYPE, class T>
void number_kind(Adder& c, const char* made, const char* begun, const char* read) {
    c.at(made, [](Class, SEL, T v) -> id {
        if constexpr (TYPE == 'd' || TYPE == 'f') return later(new_real(TYPE, static_cast<f64>(v)));
        else return later(new_number(TYPE, static_cast<i64>(v)));
    });
    c.on(begun, [](id self, SEL, T v) -> id {
        release(self);
        if constexpr (TYPE == 'd' || TYPE == 'f') return new_real(TYPE, static_cast<f64>(v));
        else return new_number(TYPE, static_cast<i64>(v));
    });
    c.on(read, [](Number* self, SEL) -> T {
        if constexpr (TYPE == 'd' || TYPE == 'f') return static_cast<T>(real_of(self));
        else if constexpr (TYPE == 'Q') return is_real(type_of(self)) && fraction(self) > 0 ? static_cast<T>(fraction(self)) : static_cast<T>(whole_of(self));
        else return static_cast<T>(whole_of(self));
    });
}

MACH_FILL(NSNumber) {
    c.at("numberWithBool:", [](Class, SEL, bool v) -> id { return truth(v); });
    c.on("initWithBool:", [](id self, SEL, bool v) -> id {
        release(self);
        return truth(v);
    });
    c.on("boolValue", [](Number* self, SEL) { return is_real(type_of(self)) ? fraction(self) != 0 : self->whole != 0; });
    number_kind<'c', signed char>(c, "numberWithChar:", "initWithChar:", "charValue");
    number_kind<'C', u8>(c, "numberWithUnsignedChar:", "initWithUnsignedChar:", "unsignedCharValue");
    number_kind<'s', i16>(c, "numberWithShort:", "initWithShort:", "shortValue");
    number_kind<'S', u16>(c, "numberWithUnsignedShort:", "initWithUnsignedShort:", "unsignedShortValue");
    number_kind<'i', i32>(c, "numberWithInt:", "initWithInt:", "intValue");
    number_kind<'I', u32>(c, "numberWithUnsignedInt:", "initWithUnsignedInt:", "unsignedIntValue");
    number_kind<'q', i64>(c, "numberWithLong:", "initWithLong:", "longValue");
    number_kind<'q', i64>(c, "numberWithLongLong:", "initWithLongLong:", "longLongValue");
    number_kind<'q', i64>(c, "numberWithInteger:", "initWithInteger:", "integerValue");
    number_kind<'Q', u64>(c, "numberWithUnsignedLong:", "initWithUnsignedLong:", "unsignedLongValue");
    number_kind<'Q', u64>(c, "numberWithUnsignedLongLong:", "initWithUnsignedLongLong:", "unsignedLongLongValue");
    number_kind<'Q', u64>(c, "numberWithUnsignedInteger:", "initWithUnsignedInteger:", "unsignedIntegerValue");
    number_kind<'f', f32>(c, "numberWithFloat:", "initWithFloat:", "floatValue");
    number_kind<'d', f64>(c, "numberWithDouble:", "initWithDouble:", "doubleValue");
    c.on("stringValue", [](Number* self, SEL) -> id { return number_text(self); });
    c.on("description", [](Number* self, SEL) -> id { return number_text(self); });
    c.on("descriptionWithLocale:", [](Number* self, SEL, id) -> id { return number_text(self); });
    c.on("objCType", [](Number* self, SEL) -> const char* { return type_text(type_of(self)); });
    c.on("getValue:", [](Number* self, SEL, void* to) { unboxed(self, type_text(type_of(self)), to); });
    c.on("getValue:size:", [](Number* self, SEL, void* to, u64) { unboxed(self, type_text(type_of(self)), to); });
    c.on("compare:", [](Number* self, SEL, Number* o) -> i64 { return compare(self, o); });
    c.on("isEqual:", [](Number* self, SEL, id o) { return self == o || (is_a(o, NSNumber) && compare(self, static_cast<Number*>(o)) == 0); });
    c.on("isEqualToNumber:", [](Number* self, SEL, Number* o) { return o && compare(self, o) == 0; });
    c.on("isEqualToValue:", [](Number* self, SEL, id o) { return is_a(o, NSNumber) && compare(self, static_cast<Number*>(o)) == 0; });
    c.on("hash", [](Number* self, SEL) -> u64 { return static_cast<u64>(whole_of(self)) * 2654435761ull; });
}

MACH_FILL(NSNull) {
    c.at("null", [](Class, SEL) -> id { return null_object(); });
    c.on("retain", [](id self, SEL) -> id { return self; });
    c.on("release", [](id, SEL) {});
    c.on("autorelease", [](id self, SEL) -> id { return self; });
    c.on("copyWithZone:", [](id self, SEL, void*) -> id { return self; });
    c.on("description", [](id, SEL) -> id { return text("<null>"); });
}

MACH_FILL(NSDate) {
    c.at("date", [](Class, SEL) -> id { return later(new_date(now_date())); });
    c.at("now", [](Class, SEL) -> id { return later(new_date(now_date())); });
    c.at("dateWithTimeIntervalSinceNow:", [](Class, SEL, f64 s) -> id { return later(new_date(now_date() + s)); });
    c.at("dateWithTimeIntervalSince1970:", [](Class, SEL, f64 s) -> id { return later(new_date(s - 978307200)); });
    c.at("dateWithTimeIntervalSinceReferenceDate:", [](Class, SEL, f64 s) -> id { return later(new_date(s)); });
    c.at("dateWithTimeInterval:sinceDate:", [](Class, SEL, f64 s, Date* d) -> id { return later(new_date(d->at + s)); });
    c.at("timeIntervalSinceReferenceDate", [](Class, SEL) -> f64 { return now_date(); });
    c.at("distantFuture", [](Class, SEL) -> id { return later(new_date(63113904000.0)); });
    c.at("distantPast", [](Class, SEL) -> id { return later(new_date(-63114076800.0)); });
    c.on("init", [](Date* self, SEL) -> id {
        self->at = now_date();
        return self;
    });
    c.on("initWithTimeIntervalSinceNow:", [](Date* self, SEL, f64 s) -> id {
        self->at = now_date() + s;
        return self;
    });
    c.on("initWithTimeIntervalSince1970:", [](Date* self, SEL, f64 s) -> id {
        self->at = s - 978307200;
        return self;
    });
    c.on("initWithTimeIntervalSinceReferenceDate:", [](Date* self, SEL, f64 s) -> id {
        self->at = s;
        return self;
    });
    c.on("timeIntervalSinceReferenceDate", [](Date* self, SEL) -> f64 { return self->at; });
    c.on("timeIntervalSince1970", [](Date* self, SEL) -> f64 { return self->at + 978307200; });
    c.on("timeIntervalSinceNow", [](Date* self, SEL) -> f64 { return self->at - now_date(); });
    c.on("timeIntervalSinceDate:", [](Date* self, SEL, Date* o) -> f64 { return self->at - o->at; });
    c.on("dateByAddingTimeInterval:", [](Date* self, SEL, f64 s) -> id { return later(new_date(self->at + s)); });
    c.on("compare:", [](Date* self, SEL, Date* o) -> i64 { return self->at < o->at ? -1 : self->at > o->at ? 1 : 0; });
    c.on("earlierDate:", [](Date* self, SEL, Date* o) -> id { return o->at < self->at ? o : self; });
    c.on("laterDate:", [](Date* self, SEL, Date* o) -> id { return o->at > self->at ? o : self; });
    c.on("isEqualToDate:", [](Date* self, SEL, Date* o) { return o && self->at == o->at; });
    c.on("isEqual:", [](Date* self, SEL, id o) { return is_a(o, NSDate) && self->at == static_cast<Date*>(o)->at; });
    c.on("hash", [](Date* self, SEL) -> u64 { return static_cast<u64>(static_cast<i64>(self->at)); });
    c.on("copyWithZone:", [](id self, SEL, void*) -> id { return retain(self); });
    c.on("description", [](Date* self, SEL) -> id {
        Tm t{};
        date_parts(self->at, false, &t);
        return text_of("%04d-%02d-%02d %02d:%02d:%02d +0000", t.year + 1900, t.mon + 1, t.mday, t.hour, t.min, t.sec);
    });
}

MACH_FILL(NSException) {
    c.gone([](Exception* e) {
        release(e->name);
        release(e->reason);
        release(e->facts);
    });
    c.at("exceptionWithName:reason:userInfo:", [](Class c, SEL, id name, id reason, id facts) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithName:reason:userInfo:"), name, reason, facts)); });
    {
        struct Listed {
            static void run(Class, SEL, id name, Str* f, ...) {
                VaList args;
                __builtin_va_start(args, f);
                Str* reason = later(format_list(f, args));
                __builtin_va_end(args);
                throw_object(new_exception(name, reason, nullptr));
            }
        };
        add_method(c.kind.meta_facts, SEL_("raise:format:"), "v@:@@", reinterpret_cast<Imp>(&Listed::run));
    }
    c.at("raise:format:arguments:", [](Class, SEL, id name, Str* f, VaList args) { throw_object(new_exception(name, later(format_list(f, args)), nullptr)); });
    c.on("initWithName:reason:userInfo:", [](Exception* self, SEL, id name, id reason, id facts) -> id {
        self->name = static_cast<Str*>(send(name, SEL_("copy")));
        self->reason = static_cast<Str*>(send(reason, SEL_("copy")));
        self->facts = send(facts, SEL_("copy"));
        return self;
    });
    c.on("raise", [](id self, SEL) { throw_object(retain(self)); });
    c.on("name", [](Exception* self, SEL) -> id { return self->name; });
    c.on("reason", [](Exception* self, SEL) -> id { return self->reason; });
    c.on("userInfo", [](Exception* self, SEL) -> id { return self->facts; });
    c.on("description", [](Exception* self, SEL) -> id { return self->reason ? self->reason : self->name; });
    c.on("callStackSymbols", [](id, SEL) -> id { return later(new_array(nullptr, 0)); });
    c.on("callStackReturnAddresses", [](id, SEL) -> id { return later(new_array(nullptr, 0)); });
    c.on("copyWithZone:", [](id self, SEL, void*) -> id { return retain(self); });
}

MACH_FILL(NSError) {
    c.gone([](Error* e) {
        release(e->domain);
        release(e->facts);
    });
    c.at("errorWithDomain:code:userInfo:", [](Class c, SEL, id domain, i64 code, id facts) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithDomain:code:userInfo:"), domain, code, facts)); });
    c.on("initWithDomain:code:userInfo:", [](Error* self, SEL, id domain, i64 code, id facts) -> id {
        self->domain = static_cast<Str*>(send(domain, SEL_("copy")));
        self->code = code;
        self->facts = send(facts, SEL_("copy"));
        return self;
    });
    c.on("domain", [](Error* self, SEL) -> id { return self->domain; });
    c.on("code", [](Error* self, SEL) -> i64 { return self->code; });
    c.on("userInfo", [](Error* self, SEL) -> id { return self->facts ? self->facts : later(new_dict(NSDictionary)); });
    c.on("localizedDescription", [](Error* self, SEL) -> id {
        if (id s = value_of(static_cast<Dict*>(self->facts), "NSLocalizedDescription")) return s;
        if (same(self->domain, "NSPOSIXErrorDomain")) return text_of("The operation couldn’t be completed. %s", strerror(static_cast<i32>(self->code)));
        return text_of("The operation couldn’t be completed. (%s error %lld.)", bytes_of(self->domain), self->code);
    });
    c.on("localizedFailureReason", [](Error* self, SEL) -> id { return value_of(static_cast<Dict*>(self->facts), "NSLocalizedFailureReason"); });
    c.on("localizedRecoverySuggestion", [](Error* self, SEL) -> id { return value_of(static_cast<Dict*>(self->facts), "NSLocalizedRecoverySuggestion"); });
    c.on("description", [](Error* self, SEL) -> id { return text_of("Error Domain=%s Code=%lld \"%s\"", bytes_of(self->domain), self->code, bytes_of(send<Str*>(self, SEL_("localizedDescription")))); });
    c.on("copyWithZone:", [](id self, SEL, void*) -> id { return retain(self); });
}

MACH_FILL(NSURL) {
    c.gone([](Url* u) { release(u->text); });
    c.at("URLWithString:", [](Class, SEL, Str* s) -> id { return s && s->count ? later(new_url(s)) : nullptr; });
    c.at("URLWithString:relativeToURL:", [](Class, SEL, Str* s, Url* base) -> id {
        if (!s) return nullptr;
        if (!base || parts_of(s).scheme.count) return later(new_url(s));
        const UrlParts p = parts_of(base->text);
        Str* all = later(cut(base->text, 0, s->count && unit(s, 0) == '/' ? p.path.at : p.path.at + p.path.count, NSMutableString));
        while (all->count > p.path.at && unit(all, all->count - 1) != '/') --all->count;
        append(all, s);
        return later(new_url(all));
    });
    c.at("fileURLWithPath:", [](Class, SEL, Str* s) -> id { return file_url(s); });
    c.at("fileURLWithPath:isDirectory:", [](Class, SEL, Str* s, bool folder) -> id { return file_url(s, folder); });
    c.on("initWithString:", [](Url* self, SEL, Str* s) -> id {
        assign(self->text, s);
        return self;
    });
    c.on("initFileURLWithPath:", [](Url* self, SEL, Str* s) -> id {
        release(self);
        return retain(file_url(s));
    });
    c.on("absoluteString", [](Url* self, SEL) -> id { return self->text; });
    c.on("relativeString", [](Url* self, SEL) -> id { return self->text; });
    c.on("absoluteURL", [](id self, SEL) -> id { return self; });
    c.on("standardizedURL", [](id self, SEL) -> id { return self; });
    c.on("description", [](Url* self, SEL) -> id { return self->text; });
    c.on("path", [](id self, SEL) -> id { return path_of(self); });
    c.on("relativePath", [](id self, SEL) -> id { return path_of(self); });
    c.on("fileSystemRepresentation", [](id self, SEL) -> const char* { return bytes_of(path_of(self)); });
    c.on("isFileURL", [](Url* self, SEL) { return same(part_of(self->text, parts_of(self->text).scheme), "file"); });
    c.on("scheme", [](Url* self, SEL) -> id { return parts_of(self->text).scheme.count ? part_of(self->text, parts_of(self->text).scheme) : nullptr; });
    c.on("host", [](Url* self, SEL) -> id { return parts_of(self->text).host.count ? part_of(self->text, parts_of(self->text).host) : nullptr; });
    c.on("user", [](Url* self, SEL) -> id { return parts_of(self->text).user.count ? part_of(self->text, parts_of(self->text).user) : nullptr; });
    c.on("port", [](Url* self, SEL) -> id { return parts_of(self->text).port.count ? number(whole_in(part_of(self->text, parts_of(self->text).port), 0, 65535)) : nullptr; });
    c.on("query", [](Url* self, SEL) -> id { return parts_of(self->text).has_query ? part_of(self->text, parts_of(self->text).query) : nullptr; });
    c.on("fragment", [](Url* self, SEL) -> id { return parts_of(self->text).has_fragment ? part_of(self->text, parts_of(self->text).fragment) : nullptr; });
    c.on("lastPathComponent", [](id self, SEL) -> id { return last_part(path_of(self)); });
    c.on("pathExtension", [](id self, SEL) -> id { return send(path_of(self), SEL_("pathExtension")); });
    c.on("pathComponents", [](id self, SEL) -> id { return send(path_of(self), SEL_("pathComponents")); });
    static constexpr auto with = [](Url* self, Str* path) -> id {
        const UrlParts p = parts_of(self->text);
        Str* all = later(cut(self->text, 0, p.path.at, NSMutableString));
        add_escaped(all, path, "/-._~!$&'()*+,;=:@");
        return later(new_url(all));
    };
    c.on("URLByAppendingPathComponent:", [](Url* self, SEL, Str* part) -> id { return with(self, with_part(path_of(self), part)); });
    c.on("URLByAppendingPathComponent:isDirectory:", [](Url* self, SEL, Str* part, bool) -> id { return with(self, with_part(path_of(self), part)); });
    c.on("URLByAppendingPathExtension:", [](Url* self, SEL, Str* e) -> id { return with(self, send<Str*>(path_of(self), SEL_("stringByAppendingPathExtension:"), e)); });
    c.on("URLByDeletingLastPathComponent", [](Url* self, SEL) -> id { return with(self, without_last(path_of(self))); });
    c.on("URLByDeletingPathExtension", [](Url* self, SEL) -> id { return with(self, send<Str*>(path_of(self), SEL_("stringByDeletingPathExtension"))); });
    c.on("URLByResolvingSymlinksInPath", [](id self, SEL) -> id { return self; });
    c.on("URLByStandardizingPath", [](id self, SEL) -> id { return self; });
    c.on("checkResourceIsReachableAndReturnError:", [](id self, SEL, id* error) {
        const Str* p = path_of(self);
        if (access(bytes_of(p), 0) == 0) return true;
        if (error) *error = file_error(*error_place(), p, false);
        return false;
    });
    c.on("startAccessingSecurityScopedResource", [](id, SEL) { return true; });
    c.on("stopAccessingSecurityScopedResource", [](id, SEL) {});
    c.on("isEqual:", [](Url* self, SEL, id o) { return is_a(o, NSURL) && same(self->text, static_cast<Url*>(o)->text); });
    c.on("hash", [](Url* self, SEL) -> u64 { return hash_of(self->text); });
    c.on("copyWithZone:", [](id self, SEL, void*) -> id { return retain(self); });
}

MACH_FILL(NSUUID) {
    static constexpr auto fresh = [](Uuid* u) {
        arc4random_buf(u->at, 16);
        u->at[6] = static_cast<u8>((u->at[6] & 15) | 0x40);
        u->at[8] = static_cast<u8>((u->at[8] & 0x3F) | 0x80);
        return u;
    };
    c.at("UUID", [](Class, SEL) -> id { return later(fresh(make<Uuid>(NSUUID))); });
    c.on("init", [](Uuid* self, SEL) -> id { return fresh(self); });
    c.on("UUIDString", [](Uuid* self, SEL) -> id {
        char b[40];
        u64 n = 0;
        for (u32 i = 0; i < 16; ++i) n += static_cast<u64>(snprintf(b + n, sizeof(b) - n, i == 4 || i == 6 || i == 8 || i == 10 ? "-%02X" : "%02X", self->at[i]));
        return text(b);
    });
    c.on("description", [](id self, SEL) -> id { return send(self, SEL_("UUIDString")); });
    c.on("isEqual:", [](Uuid* self, SEL, id o) { return is_a(o, NSUUID) && memcmp(self->at, static_cast<Uuid*>(o)->at, 16) == 0; });
    c.on("hash", [](Uuid* self, SEL) -> u64 { return *reinterpret_cast<const u32*>(self->at); });
}

MACH_FILL(NSMethodSignature) {
    c.gone([](Signature* s) {
        free(s->types);
        s->part.drop();
    });
    c.at("signatureWithObjCTypes:", [](Class, SEL, const char* t) -> id { return signature_of(t); });
    c.on("numberOfArguments", [](Signature* self, SEL) -> u64 { return self->part.count - 1; });
    c.on("methodReturnType", [](Signature* self, SEL) -> const char* { return self->part[0]; });
    c.on("methodReturnLength", [](Signature* self, SEL) -> u64 { return measure(self->part[0]).size; });
    c.on("getArgumentTypeAtIndex:", [](Signature* self, SEL, u64 i) -> const char* {
        if (i + 1 >= self->part.count) raise("NSInvalidArgumentException", "-[NSMethodSignature getArgumentTypeAtIndex:]: index (%llu) out of bounds [0, %llu]", i, self->part.count - 2);
        return self->part[i + 1];
    });
}

MACH_FILL(NSInvocation) {
    static constexpr auto objects = [](Invocation* v, auto run) {
        for (u64 i = 1; i < v->how->part.count; ++i)
            if (*v->how->part[i] == '@') run(*reinterpret_cast<id*>(v->store + v->place[i]));
    };
    c.gone([](Invocation* v) {
        if (v->keeps) objects(v, [](id o) { release(o); });
        release(v->how);
        free(v->place);
        free(v->store);
        free(v->result);
    });
    c.at("invocationWithMethodSignature:", [](Class, SEL, Signature* s) -> id {
        if (!s) raise("NSInvalidArgumentException", "+[NSInvocation invocationWithMethodSignature:]: method signature argument cannot be nil");
        return later(new_invocation(s));
    });
    c.on("methodSignature", [](Invocation* self, SEL) -> id { return self->how; });
    static constexpr auto word = [](Invocation* v, u64 i) -> void*& { return *reinterpret_cast<void**>(v->store + v->place[i]); };
    c.on("target", [](Invocation* self, SEL) -> id { return static_cast<id>(word(self, 1)); });
    c.on("setTarget:", [](Invocation* self, SEL, id o) { word(self, 1) = o; });
    c.on("selector", [](Invocation* self, SEL) -> SEL { return static_cast<SEL>(word(self, 2)); });
    c.on("setSelector:", [](Invocation* self, SEL, SEL s) { word(self, 2) = const_cast<char*>(s); });
    static constexpr auto check = [](const Invocation* v, u64 i) {
        if (i + 1 >= v->how->part.count) raise("NSInvalidArgumentException", "*** -[NSInvocation argument at index]: index (%llu) out of bounds [-1, %lld]", i, static_cast<i64>(v->how->part.count) - 2);
    };
    c.on("getArgument:atIndex:", [](Invocation* self, SEL, void* to, i64 i) {
        check(self, static_cast<u64>(i));
        memcpy(to, self->store + self->place[i + 1], measure(self->how->part[static_cast<u64>(i) + 1]).size);
    });
    c.on("setArgument:atIndex:", [](Invocation* self, SEL, const void* from, i64 i) {
        check(self, static_cast<u64>(i));
        u8* at = self->store + self->place[i + 1];
        if (self->keeps && *self->how->part[static_cast<u64>(i) + 1] == '@') return assign(*reinterpret_cast<id*>(at), *static_cast<id const*>(from));
        memcpy(at, from, measure(self->how->part[static_cast<u64>(i) + 1]).size);
    });
    c.on("getReturnValue:", [](Invocation* self, SEL, void* to) { memcpy(to, self->result, self->result_bytes); });
    c.on("setReturnValue:", [](Invocation* self, SEL, const void* from) { memcpy(self->result, from, self->result_bytes); });
    c.on("retainArguments", [](Invocation* self, SEL) {
        if (self->keeps) return;
        self->keeps = true;
        objects(self, [](id o) { retain(o); });
    });
    c.on("argumentsRetained", [](Invocation* self, SEL) { return self->keeps; });
    static constexpr auto run = [](Invocation* v) {
        if (id o = static_cast<id>(word(v, 1))) run_invocation(v, find(o, static_cast<SEL>(word(v, 2))));
    };
    c.on("invoke", [](Invocation* self, SEL) { run(self); });
    c.on("invokeWithTarget:", [](Invocation* self, SEL, id o) {
        word(self, 1) = o;
        run(self);
    });
}

}
