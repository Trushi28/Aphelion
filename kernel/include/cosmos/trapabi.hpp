#pragma once
#include <cosmos/types.hpp>
#include <cosmos/userabi.hpp>

namespace trapabi {

constexpr u64 WANT_FAULTS = 1;
constexpr u64 WANT_SYSCALLS = 2;
constexpr u64 WANT_TICKS = 4;
constexpr u64 WANT_ALL = WANT_FAULTS | WANT_SYSCALLS;
constexpr u64 WANT_KNOWN = WANT_ALL | WANT_TICKS;

constexpr u64 KIND_FAULT = 1;
constexpr u64 KIND_SYSCALL = 2;
constexpr u64 KIND_TICK = 3;

constexpr u64 TICK_MS = 20;

constexpr u64 FLAGS_KEPT = 0xCD5;
constexpr u64 FLAGS_FORCED = 0x202;
constexpr u64 SYSCALL_BYTES = 2;

constexpr u64 VECTOR_SYSCALL = 0x100;
constexpr u64 VECTOR_FULL_RETURN = 0x101;

struct Record {
    u64 kind;
    u64 vector;
    u64 error;
    u64 address;
    u64 rax, rbx, rcx, rdx, rsi, rdi, rbp;
    u64 r8, r9, r10, r11, r12, r13, r14, r15;
    u64 rip;
    u64 rflags;
    u64 rsp;
    u64 code;
    u64 reserved;
};

static_assert(sizeof(Record) == 192, "the trap record is part of the user ABI");

struct Host {
    u64 entry;
    u64 base;
    u64 bytes;
    u64 wants;
};

constexpr bool host_ok(const Host& h) {
    if (h.wants == 0 || (h.wants & ~WANT_KNOWN) != 0) return false;
    if (h.base == 0 || h.base >= userabi::USER_LIMIT || h.bytes == 0 || h.bytes > userabi::USER_LIMIT - h.base) return false;
    return h.entry >= h.base && h.entry - h.base < h.bytes;
}

constexpr bool issued_by_host(const Host& h, u64 rip_after) {
    if (rip_after < SYSCALL_BYTES) return false;
    u64 at = rip_after - SYSCALL_BYTES;
    return at >= h.base && at - h.base < h.bytes;
}

constexpr bool tick_due(const Host& h, u64 rip, u64 since_ms, u64 now_ms) {
    return (h.wants & WANT_TICKS) != 0 && since_ms != 0 && now_ms >= since_ms && now_ms - since_ms >= TICK_MS && rip < userabi::USER_LIMIT && (rip < h.base || rip - h.base >= h.bytes);
}

constexpr bool area_ok(u64 record, u64 stack_top) {
    return record != 0 && (record & 15) == 0 && record <= userabi::USER_LIMIT - sizeof(Record) && (stack_top & 15) == 0 && stack_top >= 4096 &&
           stack_top <= userabi::USER_LIMIT;
}

constexpr bool narrow(const Record& r) { return r.code == userabi::SELECTOR_USER_CODE32; }

constexpr bool resumable(const Record& r) {
    if (r.reserved != 0 || r.rip == 0) return false;
    if (narrow(r)) return r.rip < userabi::LOW_LIMIT && r.rsp < userabi::LOW_LIMIT;
    return (r.code == userabi::SELECTOR_USER_CODE || r.code == 0) && r.rip < userabi::USER_LIMIT;
}

constexpr u64 clean_flags(u64 flags) { return (flags & FLAGS_KEPT) | FLAGS_FORCED; }

template <typename Frame>
Record capture(const Frame& f, u64 kind, u64 address) {
    bool fault = kind == KIND_FAULT;
    const u64 kept = f.cs == userabi::SELECTOR_USER_CODE32 ? userabi::LOW_LIMIT - 1 : ~0ull;
    return { kind, fault ? f.vector : 0, fault ? f.error_code : 0, address, f.rax & kept, f.rbx & kept, f.rcx & kept, f.rdx & kept, f.rsi & kept, f.rdi & kept, f.rbp & kept,
             f.r8, f.r9, f.r10, f.r11, f.r12, f.r13, f.r14, f.r15, f.rip & kept, f.rflags, f.rsp & kept, f.cs, 0 };
}

template <typename Frame>
void enter(Frame& f, const Host& h, u64 record, u64 stack_top) {
    f.rax = f.rbx = f.rcx = f.rdx = f.rsi = f.rbp = 0;
    f.r8 = f.r9 = f.r10 = f.r11 = f.r12 = f.r13 = f.r14 = f.r15 = 0;
    f.rdi = record;
    f.rip = h.entry;
    f.cs = userabi::SELECTOR_USER_CODE;
    f.ss = userabi::SELECTOR_USER_DATA;
    f.rsp = stack_top - 8;
    f.rflags = FLAGS_FORCED;
}

template <typename Frame>
void resume(Frame& f, const Record& r) {
    f.rax = r.rax;
    f.rbx = r.rbx;
    f.rcx = r.rcx;
    f.rdx = r.rdx;
    f.rsi = r.rsi;
    f.rdi = r.rdi;
    f.rbp = r.rbp;
    f.r8 = r.r8;
    f.r9 = r.r9;
    f.r10 = r.r10;
    f.r11 = r.r11;
    f.r12 = r.r12;
    f.r13 = r.r13;
    f.r14 = r.r14;
    f.r15 = r.r15;
    f.rip = r.rip;
    f.cs = narrow(r) ? userabi::SELECTOR_USER_CODE32 : userabi::SELECTOR_USER_CODE;
    f.ss = userabi::SELECTOR_USER_DATA;
    f.rflags = clean_flags(r.rflags);
    f.rsp = r.rsp;
    f.vector = VECTOR_FULL_RETURN;
}

}
