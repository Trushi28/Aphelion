bits 64
section .text
extern isr_dispatch

FLAGS_FROM_USER equ 0x40400

%macro CLEAR_USER_FLAGS 0
    pushfq
    and qword [rsp], ~FLAGS_FROM_USER
    popfq
%endmacro

%macro ISR_NOERR 1
global isr%1
isr%1:
    push 0
    push %1
    jmp isr_common
%endmacro

%macro ISR_ERR 1
global isr%1
isr%1:
    push %1
    jmp isr_common
%endmacro

%macro ISR_NOERR_P 1
global isr%1
isr%1:
    push 0
    push %1
    jmp isr_paranoid
%endmacro

%macro ISR_ERR_P 1
global isr%1
isr%1:
    push %1
    jmp isr_paranoid
%endmacro

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR_P 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR_P 8
ISR_NOERR 9
ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17
ISR_NOERR_P 18
ISR_NOERR 19
ISR_NOERR 20
ISR_ERR   21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR   29
ISR_ERR   30
ISR_NOERR 31

ISR_NOERR 32
ISR_NOERR 33
ISR_NOERR 34
ISR_NOERR 35
ISR_NOERR 36
ISR_NOERR 37
ISR_NOERR 38
ISR_NOERR 39
ISR_NOERR 40
ISR_NOERR 41
ISR_NOERR 48
ISR_NOERR 49
ISR_NOERR 255

global isr_common
global isr_entered
isr_common:
    test qword [rsp + 24], 3
    jz .from_kernel
    swapgs
.from_kernel:
    lfence
isr_entered:
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15

    CLEAR_USER_FLAGS
    mov rdi, rsp
    call isr_dispatch

    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax

    add rsp, 16
    test qword [rsp + 8], 3
    jz isr_to_kernel
    swapgs
isr_to_kernel:
    iretq

global isr_paranoid
isr_paranoid:
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15

    xor ebx, ebx
    mov ecx, 0xC0000101
    rdmsr
    test edx, edx
    js .gs_is_kernel
    swapgs
    mov ebx, 1
.gs_is_kernel:
    lfence
    CLEAR_USER_FLAGS
    mov rdi, rsp
    call isr_dispatch

    test ebx, ebx
    jz .gs_unchanged
    swapgs
.gs_unchanged:
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax

    add rsp, 16
    iretq

section .data
global isr_stub_table
isr_stub_table:
%assign i 0
%rep 32
    dq isr %+ i
%assign i i+1
%endrep
    dq isr32
    dq isr33
    dq isr34
    dq isr35
    dq isr36
    dq isr37
    dq isr38
    dq isr39
    dq isr40
    dq isr41
    dq isr255
    dq isr48
    dq isr49

section .note.GNU-stack noalloc noexec nowrite
