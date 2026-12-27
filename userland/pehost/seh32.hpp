#pragma once

asm(R"(
.text
.type pehost_capture_call,@function
pehost_capture_call:
    subl $0x2CC, %esp
    movl %edi, 0x9C(%esp)
    movl %esi, 0xA0(%esp)
    movl %ebx, 0xA4(%esp)
    movl %edx, 0xA8(%esp)
    movl %ecx, 0xAC(%esp)
    movl %ebp, 0xB4(%esp)
    pushfl
    popl 0xC0(%esp)
    movl 0x2CC(%esp), %ecx
    movl %ecx, 0xB0(%esp)
    movl 0x2D0(%esp), %ecx
    movl %ecx, 0xB8(%esp)
    leal 0x2D4(%esp), %edx
    movl %edx, 0xC4(%esp)
    movl %gs, %ecx
    movl %ecx, 0x8C(%esp)
    movl %fs, %ecx
    movl %ecx, 0x90(%esp)
    movl %es, %ecx
    movl %ecx, 0x94(%esp)
    movl %ds, %ecx
    movl %ecx, 0x98(%esp)
    movl %cs, %ecx
    movl %ecx, 0xBC(%esp)
    movl %ss, %ecx
    movl %ecx, 0xC8(%esp)
    movl $0x10007, (%esp)
    cld
    movl %esp, %ecx
    pushl %edx
    pushl %ecx
    call *%eax
    ud2
.size pehost_capture_call, .-pehost_capture_call

.macro PEHOST_CAPTURED name, target
.globl \name
.type \name,@function
\name:
    pushl %eax
    movl $\target, %eax
    jmp pehost_capture_call
.size \name, .-\name
.endm

PEHOST_CAPTURED RtlCaptureContextEntry, pehost_capture
PEHOST_CAPTURED RaiseExceptionEntry, pehost_raise
PEHOST_CAPTURED RtlUnwindEntry, pehost_unwind
PEHOST_CAPTURED _CxxThrowExceptionEntry, pehost_throw

.globl pehost_fault_entry
.type pehost_fault_entry,@function
pehost_fault_entry:
    leal 0x10(%esp), %eax
    leal 0x2DC(%esp), %edx
    cld
    pushl %edx
    pushl %eax
    call pehost_dispatch_fault
    ud2
.size pehost_fault_entry, .-pehost_fault_entry

.globl pehost_invoke_handler
.type pehost_invoke_handler,@function
pehost_invoke_handler:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    pushl 20(%ebp)
    pushl 16(%ebp)
    pushl 12(%ebp)
    pushl 8(%ebp)
    call *24(%ebp)
    leal -12(%ebp), %esp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    cld
    ret
.size pehost_invoke_handler, .-pehost_invoke_handler

.globl pehost_call_inside
.type pehost_call_inside,@function
pehost_call_inside:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    pushl %ebp
    movl 24(%esp), %eax
    movl 28(%esp), %ebp
    call *%eax
    popl %ebp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    cld
    ret
.size pehost_call_inside, .-pehost_call_inside

.globl pehost_jump_inside
.type pehost_jump_inside,@function
pehost_jump_inside:
    movl 4(%esp), %eax
    movl 8(%esp), %ebp
    movl 12(%esp), %ecx
    testl %ecx, %ecx
    jz 1f
    movl %ecx, %esp
1:
    jmp *%eax
.size pehost_jump_inside, .-pehost_jump_inside

.globl pehost_call_member
.type pehost_call_member,@function
pehost_call_member:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    movl 12(%ebp), %ecx
    movl 16(%ebp), %edx
    testl %edx, %edx
    jz 2f
    cmpl $0, 20(%ebp)
    jz 1f
    pushl 20(%ebp)
1:
    pushl %edx
2:
    call *8(%ebp)
    leal -12(%ebp), %esp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret
.size pehost_call_member, .-pehost_call_member

.globl pehost_restore
.type pehost_restore,@function
pehost_restore:
    movl 4(%esp), %eax
    movl 0xC4(%eax), %edx
    movl 0xB8(%eax), %ecx
    movl %ecx, -4(%edx)
    movl 0xC0(%eax), %ecx
    movl %ecx, -8(%edx)
    movl 0xB0(%eax), %ecx
    movl %ecx, -12(%edx)
    movl 0xA8(%eax), %ecx
    movl %ecx, -16(%edx)
    movl 0x9C(%eax), %edi
    movl 0xA0(%eax), %esi
    movl 0xA4(%eax), %ebx
    movl 0xB4(%eax), %ebp
    movl 0xAC(%eax), %ecx
    leal -16(%edx), %esp
    popl %edx
    popl %eax
    popfl
    ret
.size pehost_restore, .-pehost_restore

.globl SetJump3Entry
.type SetJump3Entry,@function
SetJump3Entry:
    movl 4(%esp), %edx
    movl %ebp, 0x00(%edx)
    movl %ebx, 0x04(%edx)
    movl %edi, 0x08(%edx)
    movl %esi, 0x0C(%edx)
    movl %esp, 0x10(%edx)
    movl (%esp), %eax
    movl %eax, 0x14(%edx)
    leal 12(%esp), %eax
    pushl %eax
    pushl 12(%esp)
    pushl %edx
    call pehost_mark_jump
    addl $12, %esp
    xorl %eax, %eax
    ret
.size SetJump3Entry, .-SetJump3Entry

.globl SetJumpEntry
.type SetJumpEntry,@function
SetJumpEntry:
    movl 4(%esp), %edx
    movl %ebp, 0x00(%edx)
    movl %ebx, 0x04(%edx)
    movl %edi, 0x08(%edx)
    movl %esi, 0x0C(%edx)
    movl %esp, 0x10(%edx)
    movl (%esp), %eax
    movl %eax, 0x14(%edx)
    pushl $0
    pushl $-1
    pushl %edx
    call pehost_mark_jump
    addl $12, %esp
    xorl %eax, %eax
    ret
.size SetJumpEntry, .-SetJumpEntry

.globl CxxFrameHandlerEntry
.type CxxFrameHandlerEntry,@function
CxxFrameHandlerEntry:
    pushl 16(%esp)
    pushl 16(%esp)
    pushl 16(%esp)
    pushl 16(%esp)
    pushl %eax
    call pehost_cxx_frame
    addl $20, %esp
    ret
.size CxxFrameHandlerEntry, .-CxxFrameHandlerEntry
)");

extern "C" const u8 pehost_fault_entry[];

namespace pehost::seh {

struct Context {
    u32 flags;
    u32 debug[6];
    u32 float_words[7];
    u8 float_registers[80];
    u32 float_state;
    u32 gs, fs, es, ds;
    u32 edi, esi, ebx, edx, ecx, eax;
    u32 ebp, rip, cs, eflags, esp, ss;
    u8 floating[512];
};

static_assert(sizeof(Context) == 0x2CC && __builtin_offsetof(Context, gs) == 0x8C && __builtin_offsetof(Context, edi) == 0x9C);
static_assert(__builtin_offsetof(Context, rip) == 0xB8 && __builtin_offsetof(Context, esp) == 0xC4 && __builtin_offsetof(Context, floating) == 0xCC);

constexpr u32 HAS_FLOATING = 0x20;
constexpr u32 WHOLE_CONTEXT = 0x1003F;
constexpr uptr CHAIN_END = 0xFFFFFFFFu;

struct Record {
    u32 code;
    u32 flags;
    Record* next;
    uptr address;
    u32 count;
    uptr information[PARAMETERS];
};

static_assert(sizeof(Record) == 80);

struct Pointers {
    Record* record;
    Context* context;
};

struct Link {
    uptr next;
    uptr handler;
};

struct Dispatch {
    uptr frame;
};

struct JumpBuffer {
    u32 ebp, ebx, edi, esi, esp, rip;
    uptr chain;
    i32 level;
    u32 cookie;
    uptr unwind;
    u32 data[6];
};

static_assert(sizeof(JumpBuffer) == 64);

constexpr u32 JUMP_COOKIE = 0x56433230u;

using Handler = u32(PEHOST_CDECL*)(Record*, uptr, Context*, Dispatch*);
using Filter = i32(PEHOST_WINAPI*)(Pointers*);

}

extern "C" {
PEHOST_WINAPI void RtlCaptureContextEntry(pehost::seh::Context*);
PEHOST_WINAPI void RaiseExceptionEntry(u32, u32, u32, const uptr*);
PEHOST_WINAPI void RtlUnwindEntry(uptr, uptr, pehost::seh::Record*, uptr);
PEHOST_WINAPI void _CxxThrowExceptionEntry(uptr, uptr);
PEHOST_CDECL i32 SetJumpEntry(pehost::seh::JumpBuffer*);
PEHOST_CDECL i32 SetJump3Entry(pehost::seh::JumpBuffer*, u32, ...);
PEHOST_CDECL u32 CxxFrameHandlerEntry(pehost::seh::Record*, uptr, pehost::seh::Context*, pehost::seh::Dispatch*);
u32 pehost_invoke_handler(pehost::seh::Record*, uptr, pehost::seh::Context*, pehost::seh::Dispatch*, uptr);
uptr pehost_call_inside(uptr code, uptr base);
[[noreturn]] void pehost_jump_inside(uptr code, uptr base, uptr stack);
void pehost_call_member(uptr code, uptr self, uptr first, uptr second);
[[noreturn]] void pehost_restore(const pehost::seh::Context*);
}

namespace pehost::seh {

inline uptr chain() {
    uptr head;
    asm volatile("movl %%fs:0, %0" : "=r"(head));
    return head;
}

inline void set_chain(uptr head) { asm volatile("movl %0, %%fs:0" : : "r"(head) : "memory"); }

}
