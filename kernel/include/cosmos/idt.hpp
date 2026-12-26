#pragma once
#include <cosmos/types.hpp>

namespace idt {

struct PACKED Frame {
    u64 r15, r14, r13, r12, r11, r10, r9, r8;
    u64 rbp, rdi, rsi, rdx, rcx, rbx, rax;
    u64 vector;
    u64 error_code;
    u64 rip, cs, rflags, rsp, ss;
};

using Handler = void (*)(Frame*);
using AbortHandler = bool (*)(Frame*);

void init();
void set_handler(u8 vector, Handler h);
void set_user_fault_handler(AbortHandler h);
void set_user_abort_handler(AbortHandler h);
void set_kernel_nmi_handler(AbortHandler h);
void set_user_return_handler(Handler h);

constexpr u8 VEC_APIC_TIMER = 0x20;
constexpr u8 VEC_VIRTIO_BLK = 0x22;
constexpr u8 VEC_AHCI       = 0x23;
constexpr u8 VEC_NVME       = 0x24;
constexpr u8 VEC_SERIAL     = 0x25;
constexpr u8 VEC_SOUND      = 0x26;
constexpr u8 VEC_USB        = 0x27;
constexpr u8 VEC_NET        = 0x28;
constexpr u8 VEC_SCREEN     = 0x29;
constexpr u8 VEC_LAST_DEVICE = VEC_SCREEN;
constexpr u8 VEC_KEYBOARD   = 0x21;
constexpr u8 VEC_TLB_SHOOTDOWN = 0x30;
constexpr u8 VEC_RESCHED    = 0x31;
constexpr u8 VEC_SPURIOUS   = 0xFF;

}
