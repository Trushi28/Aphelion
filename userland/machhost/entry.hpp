#pragma once
#include "misc.hpp"

asm(R"(
.text
.globl mach_signal_return
.hidden mach_signal_return
mach_signal_return:
    movl $15, %eax
    syscall
    ud2

.globl mach_clone
.hidden mach_clone
mach_clone:
    movq %rcx, %r10
    movl $56, %eax
    syscall
    testq %rax, %rax
    jz 1f
    ret
1:  xorl %ebp, %ebp
    movq %r8, %rdi
    call *%r9
    ud2

.globl mach_leave
.hidden mach_leave
mach_leave:
    movl $11, %eax
    syscall
    xorl %edi, %edi
    movl $60, %eax
    syscall
    ud2

.globl mach_vfork_run
.hidden mach_vfork_run
mach_vfork_run:
    pushq %rbx
    pushq %r12
    subq $8, %rsp
    movq %rdi, %rbx
    movq %rsi, %r12
    movl $58, %eax
    syscall
    testq %rax, %rax
    jz 1f
    addq $8, %rsp
    popq %r12
    popq %rbx
    ret
1:  movq %r12, %rdi
    call *%rbx
    ud2

.globl mach_vfork
.hidden mach_vfork
mach_vfork:
    popq %rsi
    movl $58, %eax
    syscall
    pushq %rsi
    testq %rax, %rax
    js 1f
    ret
1:  movq %rax, %rdi
    jmp mach_vfork_failed

.globl mach_setjmp
.hidden mach_setjmp
mach_setjmp:
    movl $1, %esi
    jmp mach_sigsetjmp
.globl mach_setjmp_plain
.hidden mach_setjmp_plain
mach_setjmp_plain:
    xorl %esi, %esi
.globl mach_sigsetjmp
.hidden mach_sigsetjmp
mach_sigsetjmp:
    movq %rbx, 0(%rdi)
    movq %rbp, 8(%rdi)
    movq %r12, 16(%rdi)
    movq %r13, 24(%rdi)
    movq %r14, 32(%rdi)
    movq %r15, 40(%rdi)
    leaq 8(%rsp), %rax
    movq %rax, 48(%rdi)
    movq (%rsp), %rax
    movq %rax, 56(%rdi)
    stmxcsr 64(%rdi)
    fnstcw 68(%rdi)
    movl %esi, 72(%rdi)
    testl %esi, %esi
    jnz mach_keep_mask
    xorl %eax, %eax
    ret

.globl mach_longjmp
.hidden mach_longjmp
mach_longjmp:
    movq %rdi, %rbx
    movl %esi, %r12d
    cmpl $0, 72(%rbx)
    je 1f
    andq $-16, %rsp
    call mach_restore_mask
1:  movl %r12d, %eax
    testl %eax, %eax
    jnz 2f
    incl %eax
2:  movq %rbx, %rdi
    movq 0(%rdi), %rbx
    movq 8(%rdi), %rbp
    movq 16(%rdi), %r12
    movq 24(%rdi), %r13
    movq 32(%rdi), %r14
    movq 40(%rdi), %r15
    movq 48(%rdi), %rsp
    ldmxcsr 64(%rdi)
    fldcw 68(%rdi)
    cld
    jmpq *56(%rdi)

.globl mach_enter
.hidden mach_enter
mach_enter:
    movq %rdi, %rsp
    movq %rsi, %rax
    xorl %ebx, %ebx
    xorl %ecx, %ecx
    xorl %edx, %edx
    xorl %esi, %esi
    xorl %edi, %edi
    xorl %ebp, %ebp
    xorl %r8d, %r8d
    xorl %r9d, %r9d
    jmpq *%rax
)");

static_assert(__builtin_offsetof(mach::Thread, local) - __builtin_offsetof(mach::Thread, slot) == 6224);

asm(R"(
.text
.globl mach_local_get
.hidden mach_local_get
mach_local_get:
    movq 8(%rdi), %rax
    movq %gs:6224(,%rax,8), %rax
    testq %rax, %rax
    jz 1f
    addq 16(%rdi), %rax
    ret
1:  pushq %rbp
    movq %rsp, %rbp
    pushq %rcx
    pushq %rdx
    pushq %rsi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    subq $520, %rsp
    andq $-16, %rsp
    fxsave (%rsp)
    movq 16(%rdi), %rsi
    movq 8(%rdi), %rdi
    call mach_local_slow
    fxrstor (%rsp)
    leaq -56(%rbp), %rsp
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rbp
    ret
)");

extern "C" {
extern char mach_setjmp[], mach_setjmp_plain[], mach_sigsetjmp[], mach_longjmp[];
[[noreturn]] void mach_enter(void* stack, unsigned long entry);
void __divti3();
void __udivti3();
void __modti3();
void __umodti3();
void __multi3();
void __extendhfsf2();
void __truncsfhf2();
void __truncdfhf2();
void __floattidf();
void __floatuntidf();
void __fixdfti();
void __fixunsdfti();
void __floattisf();
void __floatuntisf();
void __fixsfti();
void __fixunssfti();
double __powidf2(double, int);
float __powisf2(float, int);

}
