#include "internal.hpp"
#include <cosmos/clock.hpp>

namespace userland::impl {

namespace {

trapabi::Host host_of(const Process* p) {
    u64 wants = __atomic_load_n(&p->trap_wants, __ATOMIC_ACQUIRE);
    if (wants == 0) return {};
    return { __atomic_load_n(&p->trap_entry, __ATOMIC_RELAXED), __atomic_load_n(&p->trap_base, __ATOMIC_RELAXED),
             __atomic_load_n(&p->trap_bytes, __ATOMIC_RELAXED), wants };
}

bool deliver(Process* p, idt::Frame* f, const trapabi::Host& h, u64 kind, u64 address) {
    Thread* t = current_thread();
    if (!t || t->in_trap || t->trap_record == 0) return false;
    trapabi::Record record = trapabi::capture(*f, kind, address);
    if (!user_write(p, t->trap_record, &record, sizeof(record))) return false;
    t->in_trap = true;
    trapabi::enter(*f, h, t->trap_record, t->trap_stack);
    return true;
}

}

bool divert_fault(Process* p, idt::Frame* f, u64 address) {
    trapabi::Host h = host_of(p);
    return (h.wants & trapabi::WANT_FAULTS) != 0 && deliver(p, f, h, trapabi::KIND_FAULT, address);
}

void divert_tick(Process* p, idt::Frame* f) {
    Thread* t = current_thread();
    if (!t || t->in_trap) return;
    trapabi::Host h = host_of(p);
    if (!trapabi::tick_due(h, f->rip, t->guest_since_ms, clock::uptime_ms())) return;
    cpu::sti();
    t->guest_since_ms = 0;
    (void)deliver(p, f, h, trapabi::KIND_TICK, 0);
}

Diverted divert_syscall(Process* p, idt::Frame* f) {
    trapabi::Host h = host_of(p);
    if ((h.wants & trapabi::WANT_SYSCALLS) == 0 || trapabi::issued_by_host(h, f->rip)) return Diverted::No;
    return deliver(p, f, h, trapabi::KIND_SYSCALL, 0) ? Diverted::Yes : Diverted::Refused;
}

i64 sys_trap_host(idt::Frame* f) {
    Process* p = current_process();
    trapabi::Host h{ f->rdi, f->rsi, f->rdx, f->r10 };
    if (h.wants != 0 && !trapabi::host_ok(h)) return userabi::ERR_INVAL;
    if ((h.wants & trapabi::WANT_SYSCALLS) != 0 && !trapabi::issued_by_host(h, f->rip)) return userabi::ERR_INVAL;
    VmGuard guard(p->slots);
    __atomic_store_n(&p->trap_wants, 0ull, __ATOMIC_SEQ_CST);
    __atomic_store_n(&p->trap_entry, h.entry, __ATOMIC_RELAXED);
    __atomic_store_n(&p->trap_base, h.base, __ATOMIC_RELAXED);
    __atomic_store_n(&p->trap_bytes, h.bytes, __ATOMIC_RELAXED);
    __atomic_store_n(&p->trap_wants, h.wants, __ATOMIC_RELEASE);
    return 0;
}

i64 sys_trap_thread(idt::Frame* f) {
    Thread* t = current_thread();
    bool remove = f->rdi == 0 && f->rsi == 0;
    if (!remove && !trapabi::area_ok(f->rdi, f->rsi)) return userabi::ERR_INVAL;
    t->trap_record = f->rdi;
    t->trap_stack = f->rsi;
    return 0;
}

i64 sys_trap_return(idt::Frame* f) {
    trapabi::Record record{};
    if (!user_read(current_process(), f->rdi, &record, sizeof(record))) return userabi::ERR_FAULT;
    if (!trapabi::resumable(record)) return userabi::ERR_INVAL;
    Thread* t = current_thread();
    t->in_trap = false;
    t->guest_since_ms = clock::uptime_ms() | 1;
    trapabi::resume(*f, record);
    return 0;
}

}
