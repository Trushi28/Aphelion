#pragma once
#include <cosmos/types.hpp>

#ifdef __i386__
asm(R"(
.text
.globl pehost_call3
.type pehost_call3,@function
pehost_call3:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    movl 36(%ebp), %eax
    testl %eax, %eax
    jz 1f
    movl %eax, %esp
1:
    andl $-16, %esp
    subl $4, %esp
    pushl 28(%ebp)
    pushl 20(%ebp)
    pushl 12(%ebp)
    call *8(%ebp)
    leal -12(%ebp), %esp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    xorl %edx, %edx
    cld
    ret
.size pehost_call3, .-pehost_call3
)");
#else
asm(R"(
.text
.globl pehost_call3
.globl pehost_call3_return
.type pehost_call3,@function
pehost_call3:
    pushq %rbp
    movq %rsp, %rbp
    pushq %rbx
    movq %rsp, %rbx
    movq %r8, %r9
    movq %rcx, %r8
    movq %rsi, %rcx
    movq %rdi, %rax
    testq %r9, %r9
    jz 1f
    movq %r9, %rsp
1:
    andq $-16, %rsp
    subq $32, %rsp
    callq *%rax
pehost_call3_return:
    movq %rbx, %rsp
    popq %rbx
    popq %rbp
    retq
.size pehost_call3, .-pehost_call3
)");
#endif

extern "C" u64 pehost_call3(void* function, u64 first, u64 second, u64 third, void* stack_top);
#ifndef __i386__
extern "C" const u8 pehost_call3_return[];
#endif
