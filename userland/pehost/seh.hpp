#pragma once
#include <cosmos/trapabi.hpp>
#include "call.hpp"
#include "dwarf.hpp"
#include "win32.hpp"

#if defined(__SANITIZE_ADDRESS__)
extern "C" void __asan_unpoison_memory_region(const volatile void* at, usize bytes);
#endif

#ifndef __i386__
asm(R"(
.text
.macro PEHOST_STORE base, off
    movq %rax, \off+0x78(\base)
    movq %rcx, \off+0x80(\base)
    movq %rdx, \off+0x88(\base)
    movq %rbx, \off+0x90(\base)
    movq %rbp, \off+0xA0(\base)
    movq %rsi, \off+0xA8(\base)
    movq %rdi, \off+0xB0(\base)
    movq %r8, \off+0xB8(\base)
    movq %r9, \off+0xC0(\base)
    movq %r10, \off+0xC8(\base)
    movq %r11, \off+0xD0(\base)
    movq %r12, \off+0xD8(\base)
    movq %r13, \off+0xE0(\base)
    movq %r14, \off+0xE8(\base)
    movq %r15, \off+0xF0(\base)
    pushfq
    popq %rax
    movl %eax, \off+0x44(\base)
    movl $0x10000F, \off+0x30(\base)
    stmxcsr \off+0x34(\base)
    movw %cs, \off+0x38(\base)
    movw %ds, \off+0x3A(\base)
    movw %es, \off+0x3C(\base)
    movw %fs, \off+0x3E(\base)
    movw %gs, \off+0x40(\base)
    movw %ss, \off+0x42(\base)
    fxsave \off+0x100(\base)
.endm

.globl RtlCaptureContextEntry
.type RtlCaptureContextEntry,@function
RtlCaptureContextEntry:
    PEHOST_STORE %rcx, 0
    leaq 8(%rsp), %rax
    movq %rax, 0x98(%rcx)
    movq (%rsp), %rax
    movq %rax, 0xF8(%rcx)
    movq 0x78(%rcx), %rax
    retq
.size RtlCaptureContextEntry, .-RtlCaptureContextEntry

.type pehost_capture_call,@function
pehost_capture_call:
    leaq -0x518(%rsp), %rsp
    PEHOST_STORE %rsp, 0x40
    leaq 0x520(%rsp), %rax
    movq %rax, 0x40+0x98(%rsp)
    movq 0x518(%rsp), %rax
    movq %rax, 0x40+0xF8(%rsp)
    movq 0x40+0x78(%rsp), %rax
    movq 0x518+0x28(%rsp), %r10
    movq %r10, 0x28(%rsp)
    movq 0x518+0x30(%rsp), %r10
    movq %r10, 0x30(%rsp)
    movq %r9, 0x20(%rsp)
    movq %r8, %r9
    movq %rdx, %r8
    movq %rcx, %rdx
    leaq 0x40(%rsp), %rcx
    callq *%rax
.globl pehost_capture_return
pehost_capture_return:
    addq $0x518, %rsp
    retq
.size pehost_capture_call, .-pehost_capture_call

.macro PEHOST_CAPTURED name, target
.globl \name
.type \name,@function
\name:
    leaq \target(%rip), %rax
    jmp pehost_capture_call
.size \name, .-\name
.endm

PEHOST_CAPTURED RaiseExceptionEntry, pehost_raise
PEHOST_CAPTURED RtlUnwindExEntry, pehost_unwind
PEHOST_CAPTURED RtlUnwindEntry, pehost_unwind_plain
PEHOST_CAPTURED RtlCaptureStackBackTraceEntry, pehost_backtrace
PEHOST_CAPTURED _CxxThrowExceptionEntry, pehost_throw

.globl pehost_fault_entry
.type pehost_fault_entry,@function
pehost_fault_entry:
    leaq 0x40(%rsp), %rcx
    leaq 0x510(%rsp), %rdx
    callq pehost_dispatch_fault
.globl pehost_fault_return
pehost_fault_return:
    ud2
.size pehost_fault_entry, .-pehost_fault_entry

.globl pehost_invoke_handler
.type pehost_invoke_handler,@function
pehost_invoke_handler:
    .cfi_startproc
    subq $0x38, %rsp
    .cfi_adjust_cfa_offset 0x38
    movq %r9, 0x28(%rsp)
    movq 0x60(%rsp), %rax
    callq *%rax
.globl pehost_invoke_return
pehost_invoke_return:
    addq $0x38, %rsp
    .cfi_adjust_cfa_offset -0x38
    retq
    .cfi_endproc
.size pehost_invoke_handler, .-pehost_invoke_handler

.globl pehost_consolidate
.type pehost_consolidate,@function
pehost_consolidate:
    .cfi_startproc
    subq $0x38, %rsp
    .cfi_adjust_cfa_offset 0x38
    movq %rdx, 0x20(%rsp)
    movq %r8, 0x28(%rsp)
    movq %rcx, %rax
    movq %rdx, %rcx
    callq *%rax
.globl pehost_consolidate_return
pehost_consolidate_return:
    addq $0x38, %rsp
    .cfi_adjust_cfa_offset -0x38
    retq
    .cfi_endproc
.size pehost_consolidate, .-pehost_consolidate

.globl pehost_call_cleanup
.type pehost_call_cleanup,@function
pehost_call_cleanup:
    .cfi_startproc
    subq $0x28, %rsp
    .cfi_adjust_cfa_offset 0x28
    movq %rcx, %rax
    movq %rdx, %rcx
    movq %r8, %rdx
    movq %r9, %r8
    callq *%rax
.globl pehost_cleanup_return
pehost_cleanup_return:
    addq $0x28, %rsp
    .cfi_adjust_cfa_offset -0x28
    retq
    .cfi_endproc
.size pehost_call_cleanup, .-pehost_call_cleanup

.globl pehost_restore
.type pehost_restore,@function
pehost_restore:
    fxrstor 0x100(%rdi)
    ldmxcsr 0x34(%rdi)
    movl %ss, %eax
    pushq %rax
    pushq 0x98(%rdi)
    movl 0x44(%rdi), %eax
    pushq %rax
    movl %cs, %eax
    pushq %rax
    pushq 0xF8(%rdi)
    movq 0x78(%rdi), %rax
    movq 0x80(%rdi), %rcx
    movq 0x88(%rdi), %rdx
    movq 0x90(%rdi), %rbx
    movq 0xA0(%rdi), %rbp
    movq 0xA8(%rdi), %rsi
    movq 0xB8(%rdi), %r8
    movq 0xC0(%rdi), %r9
    movq 0xC8(%rdi), %r10
    movq 0xD0(%rdi), %r11
    movq 0xD8(%rdi), %r12
    movq 0xE0(%rdi), %r13
    movq 0xE8(%rdi), %r14
    movq 0xF0(%rdi), %r15
    movq 0xB0(%rdi), %rdi
    iretq
.size pehost_restore, .-pehost_restore

.globl SetJumpEntry
.type SetJumpEntry,@function
SetJumpEntry:
    movq %rdx, 0x00(%rcx)
    movq %rbx, 0x08(%rcx)
    leaq 8(%rsp), %rax
    movq %rax, 0x10(%rcx)
    movq %rbp, 0x18(%rcx)
    movq %rsi, 0x20(%rcx)
    movq %rdi, 0x28(%rcx)
    movq %r12, 0x30(%rcx)
    movq %r13, 0x38(%rcx)
    movq %r14, 0x40(%rcx)
    movq %r15, 0x48(%rcx)
    movq (%rsp), %rax
    movq %rax, 0x50(%rcx)
    stmxcsr 0x58(%rcx)
    fnstcw 0x5C(%rcx)
    movdqa %xmm6, 0x60(%rcx)
    movdqa %xmm7, 0x70(%rcx)
    movdqa %xmm8, 0x80(%rcx)
    movdqa %xmm9, 0x90(%rcx)
    movdqa %xmm10, 0xA0(%rcx)
    movdqa %xmm11, 0xB0(%rcx)
    movdqa %xmm12, 0xC0(%rcx)
    movdqa %xmm13, 0xD0(%rcx)
    movdqa %xmm14, 0xE0(%rcx)
    movdqa %xmm15, 0xF0(%rcx)
    xorl %eax, %eax
    retq
.size SetJumpEntry, .-SetJumpEntry
)");

extern "C" const u8 pehost_capture_return[];
extern "C" const u8 pehost_fault_entry[];
extern "C" const u8 pehost_fault_return[];
extern "C" const u8 pehost_invoke_return[];
extern "C" const u8 pehost_consolidate_return[];
extern "C" const u8 pehost_cleanup_return[];
#endif

namespace pehost::seh {

constexpr u32 CODE_CXX = 0xE06D7363u;
constexpr u32 STATUS_LONGJUMP = 0x80000026u;
constexpr u32 STATUS_CONSOLIDATE = 0x80000029u;
constexpr u32 STATUS_BREAKPOINT = 0x80000003u;
constexpr u32 STATUS_SINGLE_STEP = 0x80000004u;
constexpr u32 STATUS_MISALIGNMENT = 0x80000002u;
constexpr u32 STATUS_ACCESS_VIOLATION = 0xC0000005u;
constexpr u32 STATUS_ILLEGAL_INSTRUCTION = 0xC000001Du;
constexpr u32 STATUS_NONCONTINUABLE = 0xC0000025u;
constexpr u32 STATUS_INVALID_DISPOSITION = 0xC0000026u;
constexpr u32 STATUS_UNWIND = 0xC0000027u;
constexpr u32 STATUS_BAD_STACK = 0xC0000028u;
constexpr u32 STATUS_FLOAT_DENORMAL = 0xC000008Du;
constexpr u32 STATUS_FLOAT_DIVIDE = 0xC000008Eu;
constexpr u32 STATUS_FLOAT_INEXACT = 0xC000008Fu;
constexpr u32 STATUS_FLOAT_INVALID = 0xC0000090u;
constexpr u32 STATUS_FLOAT_OVERFLOW = 0xC0000091u;
constexpr u32 STATUS_FLOAT_STACK = 0xC0000092u;
constexpr u32 STATUS_FLOAT_UNDERFLOW = 0xC0000093u;
constexpr u32 STATUS_INTEGER_DIVIDE = 0xC0000094u;
constexpr u32 STATUS_INTEGER_OVERFLOW = 0xC0000095u;
constexpr u32 STATUS_PRIVILEGED = 0xC0000096u;
constexpr u32 STATUS_STACK_OVERFLOW = 0xC00000FDu;
constexpr u32 STATUS_FASTFAIL = 0xC0000409u;

constexpr u32 NONCONTINUABLE = 0x01;
constexpr u32 UNWINDING = 0x02;
constexpr u32 EXIT_UNWIND = 0x04;
constexpr u32 STACK_INVALID = 0x08;
constexpr u32 NESTED_CALL = 0x10;
constexpr u32 TARGET_UNWIND = 0x20;
constexpr u32 COLLIDED_UNWIND = 0x40;
constexpr u32 ANY_UNWIND = UNWINDING | EXIT_UNWIND | TARGET_UNWIND | COLLIDED_UNWIND;

constexpr u32 CONTINUE_EXECUTION = 0;
constexpr u32 CONTINUE_SEARCH = 1;
constexpr u32 NESTED_EXCEPTION = 2;

constexpr i32 FILTER_RESUME = -1;

constexpr u32 WANT_EXCEPT = 1;
constexpr u32 WANT_UNWIND = 2;
constexpr u32 CHAINED = 4;

constexpr u32 PARAMETERS = 15;
constexpr u64 HANDLER_ROOM = 0x5000;
constexpr u64 RED_ZONE = 128;

#ifdef __i386__
}

#include "seh32.hpp"

namespace pehost::seh {
#else

constexpr u32 RAX = 0;
constexpr u32 RSP = 4;

struct Context {
    u64 home[6];
    u32 flags;
    u32 mxcsr;
    u16 segments[6];
    u32 eflags;
    u64 debug[6];
    u64 general[16];
    u64 rip;
    alignas(16) u8 floating[512];
    u8 vector[26 * 16];
    u64 control[6];
};

static_assert(sizeof(Context) == 1232 && __builtin_offsetof(Context, general) == 0x78 && __builtin_offsetof(Context, rip) == 0xF8);
static_assert(__builtin_offsetof(Context, floating) == 0x100 && __builtin_offsetof(Context, vector) == 0x300 && __builtin_offsetof(Context, control) == 0x4A0);

constexpr u32 VECTORS = 160;

struct Record {
    u32 code;
    u32 flags;
    Record* next;
    uptr address;
    u32 count;
    u32 padding;
    uptr information[PARAMETERS];
};

static_assert(sizeof(Record) == 152);

struct Pointers {
    Record* record;
    Context* context;
};

struct Function {
    u32 begin;
    u32 end;
    u32 unwind;
};

struct Saved {
    u64* vector[16];
    u64* general[16];
};

struct DispatcherContext {
    u64 pc;
    u64 image;
    const Function* function;
    u64 frame;
    u64 target;
    Context* context;
    void* handler;
    const u8* data;
    void* history;
    u32 scope;
    u32 fill;
};

static_assert(sizeof(DispatcherContext) == 0x50);

struct Dispatch : DispatcherContext {
    bool unwinding;
    bool state_known;
    i32 state;
};

struct JumpBuffer {
    u64 frame, rbx, rsp, rbp, rsi, rdi, r12, r13, r14, r15, rip;
    u32 mxcsr;
    u16 control;
    u16 spare;
    u64 vector[10][2];
};

static_assert(sizeof(JumpBuffer) == 256);

using Handler = u32(PEHOST_WINAPI*)(Record*, u64, Context*, Dispatch*);
using Filter = i32(PEHOST_WINAPI*)(Pointers*);

}

extern "C" {
PEHOST_WINAPI void RtlCaptureContextEntry(pehost::seh::Context*);
PEHOST_WINAPI void RaiseExceptionEntry(u32, u32, u32, const uptr*);
PEHOST_WINAPI void RtlUnwindExEntry(uptr, uptr, pehost::seh::Record*, uptr, pehost::seh::Context*, void*);
PEHOST_WINAPI void _CxxThrowExceptionEntry(uptr, uptr);
PEHOST_WINAPI void RtlUnwindEntry(uptr, uptr, pehost::seh::Record*, uptr);
PEHOST_WINAPI u16 RtlCaptureStackBackTraceEntry(u32, u32, void**, u32*);
PEHOST_WINAPI i32 SetJumpEntry(pehost::seh::JumpBuffer*, uptr);
PEHOST_WINAPI u32 pehost_invoke_handler(pehost::seh::Record*, uptr, pehost::seh::Context*, pehost::seh::Dispatch*, void*);
PEHOST_WINAPI uptr pehost_consolidate(uptr, pehost::seh::Record*, pehost::seh::Context*);
PEHOST_WINAPI uptr pehost_call_cleanup(uptr, uptr, uptr, uptr);
[[noreturn]] void pehost_restore(const pehost::seh::Context*);
}

namespace pehost::seh {
#endif

struct Image {
    u64 base;
    u64 bytes;
};

inline bool image_at(u64 pc, Image* out) {
    if (g_world.prepared && g_world.image) {
        u64 base = reinterpret_cast<u64>(g_world.image);
        u64 bytes = g_world.prepared->image.size_of_image;
        if (pc >= base && pc - base < bytes) {
            *out = Image{ base, bytes };
            return true;
        }
    }
    for (u32 i = 0; i < modules::MAX_MODULES; ++i) {
        const modules::Module& m = modules::g_state.items[i];
        u64 base = reinterpret_cast<u64>(m.base);
        if (m.used && m.base && pc >= base && pc - base < m.bytes) {
            *out = Image{ base, m.bytes };
            return true;
        }
    }
    return false;
}

inline bool in_image(const Image& image, u64 rva, u64 bytes) { return rva <= image.bytes && bytes <= image.bytes - rva; }

template <typename T>
inline T image_read(const Image& image, u64 rva) {
    return in_image(image, rva, sizeof(T)) ? dwarf::peek<T>(image.base + rva) : T{};
}

#ifdef __i386__
}

#include "chain32.hpp"

namespace pehost::seh {
#else
inline const Function* function_at(const Image& image, u64 pc) {
    u64 pe_at = image_read<u32>(image, 0x3C);
    if (image_read<u32>(image, pe_at) != 0x4550 || image_read<u16>(image, pe_at + 24) != 0x20B) return nullptr;
    if (image_read<u32>(image, pe_at + 24 + 108) < 4) return nullptr;
    u64 table = image_read<u32>(image, pe_at + 24 + 112 + 24);
    u32 count = image_read<u32>(image, pe_at + 24 + 112 + 28) / sizeof(Function);
    if (table == 0 || (table & 3) != 0 || count == 0 || !in_image(image, table, static_cast<u64>(count) * sizeof(Function))) return nullptr;
    const Function* all = reinterpret_cast<const Function*>(image.base + table);
    u64 rva = pc - image.base;
    u32 low = 0;
    u32 high = count;
    while (low < high) {
        u32 middle = low + (high - low) / 2;
        if (rva < all[middle].begin) high = middle;
        else if (rva >= all[middle].end) low = middle + 1;
        else {
            const Function* f = &all[middle];
            if ((f->unwind & 1) == 0) return f;
            u64 other = f->unwind & ~1u;
            return (other & 3) == 0 && in_image(image, other, sizeof(Function)) ? reinterpret_cast<const Function*>(image.base + other) : nullptr;
        }
    }
    return nullptr;
}

struct UnwindInfo {
    u8 version;
    u8 flags;
    u8 prologue;
    u8 count;
    u8 frame_register;
    u32 frame_offset;
    u64 codes;
    u64 tail;
};

inline bool unwind_info(const Image& image, const Function* f, UnwindInfo* out) {
    u64 at = f->unwind;
    if ((at & 3) != 0 || !in_image(image, at, 4)) return false;
    u32 head = image_read<u32>(image, at);
    out->version = head & 7;
    out->flags = (head >> 3) & 31;
    out->prologue = static_cast<u8>(head >> 8);
    out->count = static_cast<u8>(head >> 16);
    out->frame_register = (head >> 24) & 15;
    out->frame_offset = (head >> 28) * 16;
    out->codes = at + 4;
    out->tail = at + 4 + 2ull * ((out->count + 1u) & ~1u);
    return (out->version == 1 || out->version == 2) && in_image(image, out->codes, out->tail - out->codes);
}

constexpr u32 CHAIN_LIMIT = 32;

inline const Function* primary(const Image& image, const Function* f) {
    for (u32 i = 0; i < CHAIN_LIMIT; ++i) {
        UnwindInfo info;
        if (!unwind_info(image, f, &info) || !(info.flags & CHAINED)) return f;
        if (!in_image(image, info.tail, sizeof(Function))) return f;
        f = reinterpret_cast<const Function*>(image.base + info.tail);
    }
    return f;
}

struct Unwound {
    void* handler;
    const u8* data;
    u64 frame;
};

inline bool pop(Context& c, const dwarf::Memory& stack, u64* out) {
    u64 at = c.general[RSP];
    if (!stack.holds(at, 8)) return false;
    *out = dwarf::peek<u64>(at);
    c.general[RSP] = at + 8;
    return true;
}

inline bool finish_epilogue(const Image& image, const Function* f, const UnwindInfo& info, u64 pc, Context& c, const dwarf::Memory& stack, bool* taken) {
    u64 at = pc - image.base;
    auto byte = [&](u64 i) { return image_read<u8>(image, at + i); };
    Context work = c;
    *taken = false;
    u8 rex = (byte(0) & 0xF0) == 0x40 ? byte(0) : 0;
    if (rex == 0x48 && byte(1) == 0x83 && byte(2) == 0xC4) {
        work.general[RSP] += static_cast<u64>(static_cast<i64>(static_cast<i8>(byte(3))));
        at += 4;
    } else if (rex == 0x48 && byte(1) == 0x81 && byte(2) == 0xC4) {
        work.general[RSP] += static_cast<u64>(static_cast<i64>(image_read<i32>(image, at + 3)));
        at += 7;
    } else if ((rex & 0xFE) == 0x48 && byte(1) == 0x8D && info.frame_register != 0 && ((byte(2) >> 3) & 7) == RSP) {
        u8 modrm = byte(2);
        u32 base = (modrm & 7u) | ((rex & 1u) << 3);
        u32 length = 3;
        if ((modrm & 7) == 4) {
            if (byte(3) != 0x24) return true;
            ++length;
        }
        if (base != info.frame_register) return true;
        i64 displacement = 0;
        if (modrm >> 6 == 1) displacement = static_cast<i8>(byte(length++));
        else if (modrm >> 6 == 2) {
            displacement = image_read<i32>(image, at + length);
            length += 4;
        } else if (modrm >> 6 == 3 || (modrm & 7) == 5) return true;
        work.general[RSP] = work.general[base] + static_cast<u64>(displacement);
        at += length;
    }
    for (u32 pops = 0; pops < 16; ++pops) {
        u32 high = byte(0) == 0x41 ? 8 : 0;
        u8 op = byte(high ? 1 : 0);
        if ((op & 0xF8) != 0x58 || (op & 7) + high == RSP) break;
        if (!pop(work, stack, &work.general[(op & 7) + high])) return false;
        at += high ? 2 : 1;
    }
    u8 op = byte(0);
    bool leaves = op == 0xC3 || op == 0xC2 || ((op == 0xF3 || op == 0xF2) && byte(1) == 0xC3);
    if (op == 0xEB || op == 0xE9) {
        u64 next = at + (op == 0xEB ? 2 : 5);
        u64 target = next + static_cast<u64>(op == 0xEB ? static_cast<i64>(static_cast<i8>(byte(1))) : static_cast<i64>(image_read<i32>(image, at + 1)));
        if (target < f->begin || target >= f->end) {
            const Function* other = target < image.bytes ? function_at(image, image.base + target) : nullptr;
            leaves = !other || (other->begin == target && primary(image, other) == other);
        }
    }
    if (op == 0xFF && byte(1) == 0x25) leaves = true;
    if ((op & 0xF8) == 0x48 && byte(1) == 0xFF && (byte(2) == 0x25 || (byte(2) & 0xF8) == 0xE0)) leaves = true;
    if (!leaves) return true;
    if (!pop(work, stack, &work.rip)) return false;
    c = work;
    *taken = true;
    return true;
}

inline u32 slots_of(u8 version, u8 op, u8 detail) {
    switch (op) {
        case 1: return detail ? 3 : 2;
        case 4: case 8: return 2;
        case 5: case 9: return 3;
        case 6: return version == 2 ? 1 : 2;
        case 7: return version == 2 ? 2 : 3;
        default: return 1;
    }
}

inline bool virtual_unwind(u32 want, const Image& image, u64 pc, const Function* f, Context& c, const dwarf::Memory& stack, Saved* saved, Unwound* out) {
    *out = Unwound{};
    UnwindInfo info;
    if (!unwind_info(image, f, &info)) return false;
    u64 offset = pc - image.base - f->begin;
    bool past_prologue = offset >= info.prologue || (info.flags & CHAINED);
    bool framed = info.frame_register != 0;
    if (framed && !past_prologue) {
        framed = false;
        for (u32 i = 0; i < info.count;) {
            u16 code = image_read<u16>(image, info.codes + 2ull * i);
            if (((code >> 8) & 15) == 3 && (code & 0xFF) <= offset) framed = true;
            i += slots_of(info.version, (code >> 8) & 15, code >> 12);
        }
    }
    u64 frame = framed ? c.general[info.frame_register] - info.frame_offset : c.general[RSP];
    out->frame = frame;
    if (offset >= info.prologue) {
        bool taken = false;
        if (!finish_epilogue(image, f, info, pc, c, stack, &taken)) return false;
        if (taken) return true;
    }
    bool machine = false;
    bool first = true;
    for (u32 link = 0; link < CHAIN_LIMIT; ++link) {
        for (u32 i = 0; i < info.count;) {
            u16 code = image_read<u16>(image, info.codes + 2ull * i);
            u8 op = (code >> 8) & 15;
            u8 detail = static_cast<u8>(code >> 12);
            u32 slots = slots_of(info.version, op, detail);
            if (i + slots > info.count) return false;
            auto near = [&] { return static_cast<u64>(image_read<u16>(image, info.codes + 2ull * (i + 1))); };
            auto far = [&] { return static_cast<u64>(image_read<u32>(image, info.codes + 2ull * (i + 1))); };
            if (first && !past_prologue && (code & 0xFF) > offset) {
                i += slots;
                continue;
            }
            switch (op) {
                case 0:
                    if (saved) saved->general[detail] = reinterpret_cast<u64*>(c.general[RSP]);
                    if (detail == RSP) {
                        if (!stack.holds(c.general[RSP], 8)) return false;
                        c.general[RSP] = dwarf::peek<u64>(c.general[RSP]);
                    } else if (!pop(c, stack, &c.general[detail])) return false;
                    break;
                case 1: c.general[RSP] += detail ? far() : near() * 8; break;
                case 2: c.general[RSP] += detail * 8ull + 8; break;
                case 3: c.general[RSP] = c.general[info.frame_register] - info.frame_offset; break;
                case 4: case 5: {
                    u64 at = frame + (op == 4 ? near() * 8 : far());
                    if (!stack.holds(at, 8)) return false;
                    if (saved) saved->general[detail] = reinterpret_cast<u64*>(at);
                    c.general[detail] = dwarf::peek<u64>(at);
                    break;
                }
                case 6: case 7: if (info.version != 2) return false; break;
                case 8: case 9: {
                    u64 at = frame + (op == 8 ? near() * 16 : far());
                    if (!stack.holds(at, 16)) return false;
                    if (saved) saved->vector[detail] = reinterpret_cast<u64*>(at);
                    u64 pair[2] = { dwarf::peek<u64>(at), dwarf::peek<u64>(at + 8) };
                    __builtin_memcpy(c.floating + VECTORS + 16 * detail, pair, 16);
                    break;
                }
                case 10: {
                    u64 at = c.general[RSP] + (detail ? 8 : 0);
                    if (!stack.holds(at, 40)) return false;
                    c.rip = dwarf::peek<u64>(at);
                    c.general[RSP] = dwarf::peek<u64>(at + 24);
                    machine = true;
                    break;
                }
                default: return false;
            }
            i += slots;
        }
        if (!(info.flags & CHAINED)) break;
        if (!in_image(image, info.tail, sizeof(Function))) return false;
        f = reinterpret_cast<const Function*>(image.base + info.tail);
        if (!unwind_info(image, f, &info) || link + 1 == CHAIN_LIMIT) return false;
        first = false;
    }
    if (!machine && !pop(c, stack, &c.rip)) return false;
    if (past_prologue && (info.flags & want)) {
        u32 handler = image_read<u32>(image, info.tail);
        if (handler != 0 && handler < image.bytes) {
            out->handler = reinterpret_cast<void*>(image.base + handler);
            out->data = reinterpret_cast<const u8*>(image.base + info.tail + 4);
        }
    }
    return true;
}

inline dwarf::Memory stack_of_thread() {
    const Teb* t = detail::current_teb();
    return dwarf::Memory{ t->stack_limit, t->stack_base };
}

constexpr u8 DWARF_ORDER[16] = { 0, 2, 1, 3, 6, 7, 5, 4, 8, 9, 10, 11, 12, 13, 14, 15 };

inline bool step_host(Context& c, const dwarf::Memory& stack, bool interrupted) {
    const u8* header = g_runtime->frame_table ? g_runtime->frame_table(c.rip) : nullptr;
    if (!header) return false;
    dwarf::Machine m;
    for (u32 i = 0; i < 16; ++i) m.general[i] = c.general[DWARF_ORDER[i]];
    m.general[dwarf::RETURN_COLUMN] = c.rip;
    __builtin_memcpy(m.vector, c.floating + VECTORS, sizeof(m.vector));
    dwarf::Stepper s{ &m, stack };
    if (!s.step(header, interrupted)) return false;
    for (u32 i = 0; i < 16; ++i) c.general[DWARF_ORDER[i]] = m.general[i];
    c.rip = m.general[dwarf::RETURN_COLUMN];
    __builtin_memcpy(c.floating + VECTORS, m.vector, sizeof(m.vector));
    return true;
}

struct CatchFrame {
    CatchFrame* below;
    Record* record;
    Context* context;
    u64 object;
    i32 outer_state;
    bool rethrown;
};

struct ThreadState {
    Record* current;
    Context* current_context;
    CatchFrame* catches;
    i32 processing;
    u32 filtering;
    void* translator;
};

inline ThreadState g_threads[sync::MAX_SLOTS];

inline ThreadState& thread_state() {
    u64 index = detail::current_teb()->host_slot;
    return g_threads[index < sync::MAX_SLOTS ? index : 0];
}

inline void reset_thread(u32 slot) { g_threads[slot] = ThreadState{}; }

inline void leave_catch(CatchFrame& frame, const Record* next);
[[noreturn]] inline void terminate_program();
inline u64 catch_block(Record* rec);
inline void dispatch_or_stop(Record* rec, Context* c);

namespace detail = pehost::detail;

enum class Place { Guest, End, Broken };

struct Walk {
    Context context;
    bool interrupted;
    u32 scope;
    bool state_known;
    i32 state;

    void plain() {
        interrupted = false;
        scope = 0;
        state_known = false;
        state = 0;
    }
};

struct Labels {
    static bool at(u64 rip, const u8* label) { return rip == reinterpret_cast<u64>(label); }
};

PEHOST_WINAPI inline uptr catch_entry(Record* rec) { return catch_block(rec); }

inline Place settle(Walk& w, const dwarf::Memory& stack, bool unwinding, const Record* rec, Image* image) {
    for (;;) {
        Context& c = w.context;
        u64 rsp = c.general[RSP];
        if (Labels::at(c.rip, pehost_call3_return)) return Place::End;
        if (image_at(c.rip, image)) return stack.holds(rsp, 8) && (rsp & 7) == 0 ? Place::Guest : Place::Broken;
        if (!stack.holds(rsp, 0x40)) return Place::Broken;
        if (Labels::at(c.rip, pehost_capture_return) || Labels::at(c.rip, pehost_fault_return)) {
            bool fault = Labels::at(c.rip, pehost_fault_return);
            if (!stack.holds(rsp, 0x40 + sizeof(Context))) return Place::Broken;
            Context inner = *reinterpret_cast<const Context*>(rsp + 0x40);
            c = inner;
            w.plain();
            w.interrupted = fault;
            continue;
        }
        if (Labels::at(c.rip, pehost_invoke_return)) {
            const Dispatch* d = dwarf::peek<const Dispatch*>(rsp + 0x28);
            if (d->unwinding) {
                Context inner = *d->context;
                u32 scope = d->scope;
                bool known = d->state_known;
                i32 state = d->state;
                c = inner;
                w.plain();
                w.scope = scope;
                w.state_known = known;
                w.state = state;
                continue;
            }
        }
        if (Labels::at(c.rip, pehost_consolidate_return)) {
            Record* old = dwarf::peek<Record*>(rsp + 0x20);
            Context inner = *dwarf::peek<const Context*>(rsp + 0x28);
            bool mine = old->information[0] == reinterpret_cast<u64>(&catch_entry);
            CatchFrame* frame = mine ? reinterpret_cast<CatchFrame*>(old->information[4]) : nullptr;
            c = inner;
            w.plain();
            if (frame) {
                w.state_known = true;
                w.state = frame->outer_state;
                if (unwinding) leave_catch(*frame, rec);
            }
            continue;
        }
        if (Labels::at(c.rip, pehost_cleanup_return) && rec->code == CODE_CXX) terminate_program();
        bool unknown = !g_runtime->frame_table || !g_runtime->frame_table(c.rip);
        if (unknown && w.interrupted) {
            *image = Image{};
            return Place::Guest;
        }
        if (unknown || !step_host(c, stack, w.interrupted)) return Place::Broken;
        w.plain();
        if (c.general[RSP] <= rsp) return Place::Broken;
    }
}

#endif

inline void drop(sync::Lock& l, u32 floor) {
    if (l.depth <= floor) return;
    if (sync::g_sync.multi && l.owner != sync::self_key()) return;
    l.depth = floor + 1;
    sync::release(l);
}

inline void drop_locks() {
    u32 floor = sync::current().loader_floor;
    drop(sync::g_sync.loader, floor);
    drop(sync::g_sync.host, 0);
    drop(sync::g_sync.stdio, 0);
    drop(sync::g_sync.crt, 0);
    for (u32 i = 0; i < sync::STREAM_LOCKS; ++i) drop(sync::g_sync.streams[i], 0);
}

#ifndef __i386__
[[noreturn]] inline void resume(Context& c) {
    c.eflags = static_cast<u32>(trapabi::clean_flags(c.eflags));
    c.mxcsr &= 0xFFFF;
    u32 inner;
    __builtin_memcpy(&inner, c.floating + 24, 4);
    inner &= 0xFFFF;
    __builtin_memcpy(c.floating + 24, &inner, 4);
#if defined(__SANITIZE_ADDRESS__)
    dwarf::Memory stack = stack_of_thread();
    __asan_unpoison_memory_region(reinterpret_cast<const void*>(stack.low), stack.high - stack.low);
#endif
    pehost_restore(&c);
}

[[noreturn]] inline void resume_jump(const JumpBuffer& b, u64 value) {
    Context c{};
    RtlCaptureContextEntry(&c);
    c.general[RAX] = value;
    c.general[3] = b.rbx;
    c.general[RSP] = b.rsp;
    c.general[5] = b.rbp;
    c.general[6] = b.rsi;
    c.general[7] = b.rdi;
    c.general[12] = b.r12;
    c.general[13] = b.r13;
    c.general[14] = b.r14;
    c.general[15] = b.r15;
    c.rip = b.rip;
    c.mxcsr = b.mxcsr;
    __builtin_memcpy(c.floating, &b.control, 2);
    __builtin_memcpy(c.floating + 24, &b.mxcsr, 4);
    __builtin_memcpy(c.floating + VECTORS + 16 * 6, b.vector, sizeof(b.vector));
    resume(c);
}

[[noreturn]] inline void restore(Context& c, Record* rec) {
    drop_locks();
    if (rec && rec->code == STATUS_LONGJUMP && rec->count >= 1) resume_jump(*reinterpret_cast<const JumpBuffer*>(rec->information[0]), c.general[RAX]);
    if (rec && rec->code == STATUS_CONSOLIDATE && rec->count >= 1) c.rip = pehost_consolidate(rec->information[0], rec, &c);
    resume(c);
}

#endif

constexpr u32 MAX_VECTORED = 32;

struct Vectored {
    void* handler;
    u64 token;
    bool resumes;
};

struct VectoredList {
    Vectored items[MAX_VECTORED];
    u32 count;
    u64 next_token;
};

inline VectoredList g_vectored;

inline bool ask_vectored(Record* rec, Context* c, bool resumes) {
    VectoredList copy;
    {
        sync::Host guard;
        copy = g_vectored;
    }
    Pointers p{ rec, c };
    for (u32 i = 0; i < copy.count; ++i) {
        if (copy.items[i].resumes == resumes && reinterpret_cast<Filter>(copy.items[i].handler)(&p) == FILTER_RESUME) return true;
    }
    return false;
}

inline void where_text(detail::Line& l, u64 address) {
    Image image;
    char digits[20];
    const char* name = "the host";
    u64 shown = address;
    if (image_at(address, &image)) {
        shown = address - image.base;
        name = image.base == reinterpret_cast<u64>(g_world.image) ? "the program" : "a DLL";
        for (u32 i = 0; i < modules::MAX_MODULES; ++i) {
            const modules::Module& m = modules::g_state.items[i];
            if (m.used && reinterpret_cast<u64>(m.base) == image.base) name = m.key;
        }
    }
    u32 n = 0;
    do {
        digits[n++] = "0123456789ABCDEF"[shown & 15];
        shown >>= 4;
    } while (shown);
    l.add(name).add("+0x");
    while (n) {
        char one[2] = { digits[--n], 0 };
        l.add(one);
    }
}

[[noreturn]] inline void stop_unhandled(const Record* rec, const char* why) {
    detail::Line l;
    l.add(why).add(" at ");
    where_text(l, rec->address);
    detail::stop(l.done(), rec->code);
}

inline bool ask_unhandled(Record* rec, Context* c) {
    ThreadState& t = thread_state();
    if (t.filtering == 0) {
        ++t.filtering;
        Pointers p{ rec, c };
        void* filter = g_world.unhandled_filter;
        i32 answer = filter ? reinterpret_cast<Filter>(filter)(&p) : 0;
        --t.filtering;
        if (answer == FILTER_RESUME) return true;
        if (answer > 0) g_runtime->exit_process(rec->code);
    }
    stop_unhandled(rec, rec->flags & STACK_INVALID ? "an exception whose stack cannot be followed" : "an exception that nothing handled");
}

[[noreturn]] inline void raise_from(Context* c, Record* cause, u32 code) {
    Record rec{};
    rec.code = code;
    rec.flags = NONCONTINUABLE;
    rec.next = cause;
    rec.address = c->rip;
    dispatch_or_stop(&rec, c);
    detail::stop("a program continued after an exception that cannot be continued", code);
}

#ifndef __i386__
inline bool dispatch(Record* rec, Context* original, bool interrupted) {
    if (rec->code == CODE_CXX) ++thread_state().processing;
    dwarf::Memory stack = stack_of_thread();
    u64 here = reinterpret_cast<u64>(__builtin_frame_address(0));
    if (stack.holds(here, 8) && here - stack.low < HANDLER_ROOM) {
        rec->code = STATUS_STACK_OVERFLOW;
        stop_unhandled(rec, "the stack is used up");
    }
    if (ask_vectored(rec, original, false)) {
        ask_vectored(rec, original, true);
        return true;
    }
    Walk w;
    w.context = *original;
    w.plain();
    w.interrupted = interrupted;
    u64 nested = 0;
    for (;;) {
        Image image;
        Place place = settle(w, stack, false, rec, &image);
        if (place == Place::End) break;
        if (place == Place::Broken) {
            rec->flags |= STACK_INVALID;
            break;
        }
        u64 pc = w.context.rip;
        u64 before = w.context.general[RSP];
        const Function* f = function_at(image, pc);
        Unwound u{};
        Context next = w.context;
        bool ok = f ? virtual_unwind(WANT_EXCEPT, image, pc, f, next, stack, nullptr, &u) : pop(next, stack, &next.rip);
        if (!ok || next.general[RSP] <= before) {
            rec->flags |= STACK_INVALID;
            break;
        }
        if (u.handler) {
            Dispatch d{};
            d.pc = pc;
            d.image = image.base;
            d.function = f;
            d.frame = u.frame;
            d.context = &next;
            d.handler = u.handler;
            d.data = u.data;
            d.scope = w.scope;
            d.state_known = w.state_known;
            d.state = w.state;
            u32 answer = pehost_invoke_handler(rec, u.frame, original, &d, u.handler);
            if (u.frame == nested) {
                rec->flags &= ~NESTED_CALL;
                nested = 0;
            }
            if (answer == CONTINUE_EXECUTION) {
                if (rec->flags & NONCONTINUABLE) raise_from(original, rec, STATUS_NONCONTINUABLE);
                ask_vectored(rec, original, true);
                return true;
            }
            if (answer == NESTED_EXCEPTION) {
                rec->flags |= NESTED_CALL;
                if (d.frame > nested) nested = d.frame;
            } else if (answer != CONTINUE_SEARCH) {
                raise_from(original, rec, STATUS_INVALID_DISPOSITION);
            }
        }
        w.context = next;
        w.plain();
    }
    return ask_unhandled(rec, original);
}

inline void dispatch_or_stop(Record* rec, Context* c) {
    if (dispatch(rec, c, false)) restore(*c, nullptr);
}

[[noreturn]] inline void unwind(const Context* from, u64 target_frame, u64 target_ip, Record* rec, u64 value) {
    Record local{};
    if (!rec) {
        local.code = STATUS_UNWIND;
        local.address = from->rip;
        rec = &local;
    }
    dwarf::Memory stack = stack_of_thread();
    rec->flags = (rec->flags & ~(TARGET_UNWIND | COLLIDED_UNWIND)) | UNWINDING | (target_frame ? 0 : EXIT_UNWIND);
    Walk w;
    w.context = *from;
    w.plain();
    for (;;) {
        Image image;
        Place place = settle(w, stack, true, rec, &image);
        if (place != Place::Guest) {
            if (rec->code == STATUS_LONGJUMP && rec->count >= 1) {
                w.context.general[RAX] = value;
                restore(w.context, rec);
            }
            detail::stop(target_frame ? "a program unwound to a frame that is not on its stack" : "a program unwound its whole stack", STATUS_BAD_STACK);
        }
        u64 pc = w.context.rip;
        u64 before = w.context.general[RSP];
        const Function* f = function_at(image, pc);
        Unwound u{};
        Context next = w.context;
        bool ok = f ? virtual_unwind(WANT_UNWIND, image, pc, f, next, stack, nullptr, &u) : pop(next, stack, &next.rip);
        bool arrived = f && ok && u.frame == target_frame;
        if (!ok || (!arrived && next.general[RSP] <= before)) detail::stop("a stack could not be followed while it was unwound", STATUS_BAD_STACK);
        if (u.handler) {
            if (arrived) rec->flags |= TARGET_UNWIND;
            Dispatch d{};
            d.pc = pc;
            d.image = image.base;
            d.function = f;
            d.frame = u.frame;
            d.target = target_ip;
            d.context = &w.context;
            d.handler = u.handler;
            d.data = u.data;
            d.scope = w.scope;
            d.unwinding = true;
            d.state_known = w.state_known;
            d.state = w.state;
            u32 answer = pehost_invoke_handler(rec, u.frame, &w.context, &d, u.handler);
            if (answer != CONTINUE_SEARCH) detail::stop("an exception handler gave an answer that means nothing while unwinding", STATUS_INVALID_DISPOSITION);
            rec->flags &= ~(TARGET_UNWIND | COLLIDED_UNWIND);
        }
        if (arrived) break;
        w.context = next;
        w.plain();
    }
    w.context.general[RAX] = value;
    if (rec->code != STATUS_CONSOLIDATE) w.context.rip = target_ip;
    restore(w.context, rec);
}

#endif

template <class C>
inline bool operand_is_zero(const C& c) {
    u64 at = c.rip;
    u8 rex = 0;
    bool narrow = false;
    for (u32 i = 0; i < 4; ++i, ++at) {
        u8 b = dwarf::peek<u8>(at);
        if (b == 0x66) narrow = true;
        else if (WIDE && (b & 0xF0) == 0x40) rex = b;
        else if (b != 0xF2 && b != 0xF3 && b != 0x3E) break;
    }
    u8 op = dwarf::peek<u8>(at);
    if (op != 0xF6 && op != 0xF7) return true;
    u32 bytes = op == 0xF6 ? 1 : (rex & 8) ? 8 : narrow ? 2 : 4;
    u8 modrm = dwarf::peek<u8>(at + 1);
    u32 rm = (modrm & 7u) | ((rex & 1u) << 3);
    u64 mask = bytes == 8 ? ~0ull : (1ull << (8 * bytes)) - 1;
    if (modrm >> 6 == 3) {
        if (bytes == 1 && rex == 0 && rm >= 4) return ((c.general[rm - 4] >> 8) & 0xFF) == 0;
        return (c.general[rm] & mask) == 0;
    }
    u64 next = at + 2;
    u64 address = 0;
    if ((modrm & 7) == 4) {
        u8 sib = dwarf::peek<u8>(next++);
        u32 index = ((sib >> 3) & 7u) | ((rex & 2u) << 2);
        u32 base = (sib & 7u) | ((rex & 1u) << 3);
        if (index != 4) address += c.general[index] << (sib >> 6);
        if ((sib & 7) == 5 && modrm >> 6 == 0) {
            address += static_cast<u64>(static_cast<i64>(dwarf::peek<i32>(next)));
            next += 4;
        } else {
            address += c.general[base];
        }
    } else if ((modrm & 7) == 5 && modrm >> 6 == 0) {
        address = (WIDE ? next + 4 : 0) + static_cast<u64>(static_cast<i64>(dwarf::peek<i32>(next)));
    } else {
        address = c.general[rm];
    }
    if (modrm >> 6 == 1) address += static_cast<u64>(static_cast<i64>(dwarf::peek<i8>(next)));
    if (modrm >> 6 == 2) address += static_cast<u64>(static_cast<i64>(dwarf::peek<i32>(next)));
    if (!WIDE) address &= 0xFFFFFFFFull;
    for (u32 i = 0; i < bytes; ++i) {
        if (dwarf::peek<u8>(address + i) != 0) return false;
    }
    return true;
}

inline bool privileged(u64 at) {
    u8 op = dwarf::peek<u8>(at);
    for (u32 i = 0; i < 4 && ((WIDE && (op & 0xF0) == 0x40) || op == 0x66 || op == 0xF2 || op == 0xF3); ++i) op = dwarf::peek<u8>(++at);
    if (op == 0xF4 || op == 0xFA || op == 0xFB || (op >= 0xE4 && op <= 0xE7) || (op >= 0xEC && op <= 0xEF) || (op >= 0x6C && op <= 0x6F)) return true;
    if (op != 0x0F) return false;
    u8 second = dwarf::peek<u8>(at + 1);
    return second == 0x06 || second == 0x08 || second == 0x09 || second == 0x30 || second == 0x32 || (second >= 0x20 && second <= 0x23);
}

inline u32 floating_code(u32 raised) {
    if (raised & 0x01) return STATUS_FLOAT_INVALID;
    if (raised & 0x04) return STATUS_FLOAT_DIVIDE;
    if (raised & 0x02) return STATUS_FLOAT_DENORMAL;
    if (raised & 0x08) return STATUS_FLOAT_OVERFLOW;
    if (raised & 0x10) return STATUS_FLOAT_UNDERFLOW;
    return STATUS_FLOAT_INEXACT;
}

constexpr u32 STATUS_GUARD_PAGE = 0x80000001u;
constexpr u64 VECTOR_GUARD = 0x200;
constexpr u64 INTERRUPT_BREAKPOINT = 0x1A;
constexpr u64 INTERRUPT_FASTFAIL = 0x14A;

template <class C>
inline void describe_fault(const trapabi::Record& t, const C& c, Record* out) {
    *out = Record{};
    out->address = c.rip;
    auto access = [&](u64 kind, u64 where) {
        out->code = STATUS_ACCESS_VIOLATION;
        out->count = 2;
        out->information[0] = kind;
        out->information[1] = where;
    };
    switch (t.vector) {
        case 0: out->code = operand_is_zero(c) ? STATUS_INTEGER_DIVIDE : STATUS_INTEGER_OVERFLOW; break;
        case 1: out->code = STATUS_SINGLE_STEP; break;
        case 3: out->code = STATUS_BREAKPOINT; break;
        case 6: out->code = STATUS_ILLEGAL_INSTRUCTION; break;
        case 13:
            if (t.error == INTERRUPT_BREAKPOINT) {
                out->code = STATUS_BREAKPOINT;
                out->count = 1;
            } else if (t.error == INTERRUPT_FASTFAIL) {
                out->code = STATUS_FASTFAIL;
                out->flags = NONCONTINUABLE;
                out->count = 1;
                out->information[0] = c.general[1];
            } else if (t.error == 0 && privileged(c.rip)) {
                out->code = STATUS_PRIVILEGED;
            } else {
                access(0, ~0ull);
            }
            break;
        case 14: access(t.error & 0x10 ? 8 : (t.error >> 1) & 1, t.address); break;
        case VECTOR_GUARD:
            access(t.error & 0x10 ? 8 : (t.error >> 1) & 1, t.address);
            out->code = STATUS_GUARD_PAGE;
            break;
        case 16: {
            u16 status;
            __builtin_memcpy(&status, c.floating + 2, 2);
            out->code = status & 0x40 ? STATUS_FLOAT_STACK : floating_code(status & 0x3F);
            break;
        }
        case 17: out->code = STATUS_MISALIGNMENT; break;
        case 19: out->code = floating_code(c.mxcsr & ~(c.mxcsr >> 7) & 0x3F); break;
        default: access(0, ~0ull); break;
    }
}

inline bool settle_memory(trapabi::Record& t, const Teb* teb) {
    memory::Fault f = memory::fault(t, teb ? teb->host_slot : 0);
    if (f == memory::Fault::Guard) t.vector = VECTOR_GUARD;
    return f == memory::Fault::Resume;
}

#ifndef __i386__
constexpr u64 FAULT_FRAME = 0x40 + sizeof(Context) + sizeof(Record) + 8;

inline bool prepare_fault(const trapabi::Record& t, const u8* floating, const Teb* teb, u64* new_rsp, const char** why, u32* code) {
    u64 top = (t.rsp - RED_ZONE) & ~15ull;
    if (teb == nullptr || t.rsp < teb->stack_limit || t.rsp > teb->stack_base) {
        bool below = teb && t.rsp < teb->stack_limit && teb->stack_limit - t.rsp < 0x100000;
        *why = below ? "the stack overflowed" : "a fault on a stack that is not the thread's own";
        *code = below ? STATUS_STACK_OVERFLOW : STATUS_BAD_STACK;
        return false;
    }
    if (top < teb->stack_limit || top - teb->stack_limit < FAULT_FRAME + HANDLER_ROOM) {
        *why = "the stack overflowed";
        *code = STATUS_STACK_OVERFLOW;
        return false;
    }
    u64 at = (top - FAULT_FRAME) & ~15ull;
    Context* c = reinterpret_cast<Context*>(at + 0x40);
    Record* rec = reinterpret_cast<Record*>(at + 0x40 + sizeof(Context));
#if defined(__SANITIZE_ADDRESS__)
    __asan_unpoison_memory_region(reinterpret_cast<const void*>(at), FAULT_FRAME);
#endif
    u64* words = reinterpret_cast<u64*>(c);
    for (u32 i = 0; i < 0x100 / 8; ++i) words[i] = 0;
    for (u32 i = 0x300 / 8; i < sizeof(Context) / 8; ++i) words[i] = 0;
    for (u32 i = 0; i < 512; ++i) c->floating[i] = floating[i];
    c->flags = 0x10000F;
    __builtin_memcpy(&c->mxcsr, floating + 24, 4);
    c->segments[0] = 0x33;
    c->segments[5] = 0x2B;
    c->eflags = static_cast<u32>(t.rflags);
    const u64 general[16] = { t.rax, t.rcx, t.rdx, t.rbx, t.rsp, t.rbp, t.rsi, t.rdi, t.r8, t.r9, t.r10, t.r11, t.r12, t.r13, t.r14, t.r15 };
    for (u32 i = 0; i < 16; ++i) c->general[i] = general[i];
    c->rip = t.rip;
    describe_fault(t, *c, rec);
    *new_rsp = at;
    return true;
}

}

extern "C" {

PEHOST_WINAPI void pehost_throw(pehost::seh::Context* c, uptr object, uptr info);

PEHOST_WINAPI __attribute__((used)) inline void pehost_raise(pehost::seh::Context* c, u32 code, u32 flags, u32 count, const u64* information) {
    using namespace pehost::seh;
    Record rec{};
    rec.code = code;
    rec.flags = flags & NONCONTINUABLE;
    rec.address = c->rip;
    if (information) {
        rec.count = count > PARAMETERS ? PARAMETERS : count;
        for (u32 i = 0; i < rec.count; ++i) rec.information[i] = information[i];
    }
    dispatch_or_stop(&rec, c);
}

PEHOST_WINAPI __attribute__((used)) inline void pehost_unwind(pehost::seh::Context* c, u64 frame, u64 ip, pehost::seh::Record* rec, u64 value, void*, void*) {
    pehost::seh::unwind(c, frame, ip, rec, value);
}

PEHOST_WINAPI __attribute__((used)) inline void pehost_unwind_plain(pehost::seh::Context* c, u64 frame, u64 ip, pehost::seh::Record* rec, u64 value) {
    pehost::seh::unwind(c, frame, ip, rec, value);
}

PEHOST_WINAPI __attribute__((used)) inline void pehost_dispatch_fault(pehost::seh::Context* c, pehost::seh::Record* rec) {
    using namespace pehost::seh;
    asm volatile("cld");
    u32 standard = 0x1F80;
    asm volatile("fninit; ldmxcsr %0" : : "m"(standard));
    if (rec->code == STATUS_FASTFAIL) stop_unhandled(rec, "the program stopped itself with a fast fail");
    if (dispatch(rec, c, true)) resume(*c);
}

PEHOST_WINAPI __attribute__((used)) inline u16 pehost_backtrace(pehost::seh::Context* c, u32 skip, u32 count, void** out, u32* hash) {
    using namespace pehost::seh;
    pehost::dwarf::Memory stack = stack_of_thread();
    Record none{};
    Walk w;
    w.context = *c;
    w.plain();
    u32 found = 0;
    u32 sum = 0;
    for (u32 seen = 0; found < count && found < 0xFFFF; ++seen) {
        Image image;
        if (settle(w, stack, false, &none, &image) != Place::Guest) break;
        u64 pc = w.context.rip;
        u64 before = w.context.general[RSP];
        if (seen >= skip) {
            if (out) out[found] = reinterpret_cast<void*>(pc);
            sum += static_cast<u32>(pc);
            ++found;
        }
        const Function* f = function_at(image, pc);
        Unwound u{};
        bool ok = f ? virtual_unwind(0, image, pc, f, w.context, stack, nullptr, &u) : pop(w.context, stack, &w.context.rip);
        if (!ok || w.context.general[RSP] <= before) break;
        w.plain();
    }
    if (hash) *hash = sum;
    return static_cast<u16>(found);
}

}
#else
}

#include "dispatch32.hpp"
#endif

namespace pehost::seh {

inline void reset() {
    for (u32 i = 0; i < sync::MAX_SLOTS; ++i) reset_thread(i);
    g_vectored = VectoredList{};
}

}

namespace pehost::win32 {

#ifndef __i386__
PEHOST_WINAPI inline void RtlRestoreContext(seh::Context* c, seh::Record* rec) {
    seh::Context copy = *c;
    seh::restore(copy, rec);
}

PEHOST_WINAPI inline const seh::Function* RtlLookupFunctionEntry(u64 pc, u64* base, void*) {
    seh::Image image{};
    const seh::Function* f = seh::image_at(pc, &image) ? seh::function_at(image, pc) : nullptr;
    if (base) *base = image.base;
    return f;
}

PEHOST_WINAPI inline void* RtlVirtualUnwind(u32 want, u64 base, u64 pc, const seh::Function* f, seh::Context* c, void** data, u64* frame, seh::Saved* saved) {
    seh::Image image{ base, 0x7FFFFFFF };
    seh::Image known;
    if (seh::image_at(base, &known) && known.base == base) image = known;
    seh::Unwound u{};
    if (!seh::virtual_unwind(want, image, pc, f, *c, seh::stack_of_thread(), saved, &u)) c->rip = 0;
    if (data) *data = const_cast<u8*>(u.data);
    if (frame) *frame = u.frame;
    return u.handler;
}

#endif

PEHOST_WINAPI inline i32 UnhandledExceptionFilter(seh::Pointers* p) {
    void* filter = g_world.unhandled_filter;
    return filter ? reinterpret_cast<seh::Filter>(filter)(p) : 0;
}

inline u64 add_vectored(u32 first, void* handler, bool resumes) {
    sync::Host guard;
    seh::VectoredList& l = seh::g_vectored;
    if (handler == nullptr || l.count == seh::MAX_VECTORED) {
        set_last_error(handler ? ERROR_NOT_ENOUGH_MEMORY : ERROR_INVALID_PARAMETER);
        return 0;
    }
    u32 at = first ? 0 : l.count;
    for (u32 i = l.count; i > at; --i) l.items[i] = l.items[i - 1];
    l.items[at] = seh::Vectored{ handler, ++l.next_token, resumes };
    ++l.count;
    return l.next_token;
}

inline u32 remove_vectored(u64 token, bool resumes) {
    sync::Host guard;
    seh::VectoredList& l = seh::g_vectored;
    for (u32 i = 0; i < l.count; ++i) {
        if (l.items[i].token != token || l.items[i].resumes != resumes) continue;
        for (u32 k = i + 1; k < l.count; ++k) l.items[k - 1] = l.items[k];
        --l.count;
        return 1;
    }
    return 0;
}

PEHOST_WINAPI inline uptr AddVectoredExceptionHandler(u32 first, void* handler) { return add_vectored(first, handler, false); }

PEHOST_WINAPI inline u32 RemoveVectoredExceptionHandler(uptr token) { return remove_vectored(token, false); }

PEHOST_WINAPI inline uptr AddVectoredContinueHandler(u32 first, void* handler) { return add_vectored(first, handler, true); }

PEHOST_WINAPI inline u32 RemoveVectoredContinueHandler(uptr token) { return remove_vectored(token, true); }

}
