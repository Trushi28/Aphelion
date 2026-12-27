CODE32 equ 0x2B
CODE64 equ 0x23
DATA equ 0x1B
START_STACK equ 32768

global _start
global pehost_trap_entry
global pehost_thread_entry
global _ZN3sys4callEyyyyyyy
extern aphelion_main
extern pehost_trap

section .text.start progbits alloc exec nowrite align=16

bits 64

%macro segments 0
    mov ecx, DATA
    mov ds, ecx
    mov es, ecx
    mov ss, ecx
%endmacro

%macro narrow 1
    push qword CODE32
    push %1
    o64 retf
%endmacro

_start:
    segments
    mov fs, ecx
    mov esp, start_stack_top
    push rsi
    push rdi
    narrow start32

pehost_thread_entry:
    segments
    mov fs, ecx
    mov eax, [rsp]
    and esp, -16
    push rdi
    sub esp, 4
    mov dword [rsp], 0
    narrow rax

pehost_trap_entry:
    segments
    sub esp, 520
    fxsave [rsp]
    mov eax, esp
    sub esp, 12
    mov dword [rsp], 0
    mov [rsp + 4], edi
    mov [rsp + 8], eax
    narrow pehost_trap

align 16
gate64:
    mov esp, esp
    push rdi
    push rsi
    mov rax, [rsp + 28]
    mov rdi, [rsp + 36]
    mov rsi, [rsp + 44]
    mov rdx, [rsp + 52]
    mov r10, [rsp + 60]
    mov r8, [rsp + 68]
    mov r9, [rsp + 76]
    syscall
    mov ecx, DATA
    mov ss, ecx
    mov rdx, rax
    shr rdx, 32
    pop rsi
    pop rdi
    retf

bits 32

align 16
_ZN3sys4callEyyyyyyy:
    call CODE64:gate64
    ret

start32:
    xor ebp, ebp
    call aphelion_main
    push edx
    push eax
    push 0
    push 0
    call _ZN3sys4callEyyyyyyy
    ud2

section .bss nobits alloc noexec write align=16
    resb START_STACK
start_stack_top:
    resb 16

section .note.GNU-stack noalloc noexec nowrite progbits
