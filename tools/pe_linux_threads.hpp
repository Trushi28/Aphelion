#pragma once
#include <elf.h>
#include <link.h>
#include <pthread.h>
#include <signal.h>
#include <ucontext.h>
#include "../userland/pehost/ucrt.hpp"
#include <cosmos/types.hpp>

#if defined(__SANITIZE_ADDRESS__)
extern "C" const char* __asan_default_options() { return "detect_stack_use_after_return=0:use_sigaltstack=0"; }
#endif

namespace linux_threads {

inline i64 raw(u64 nr, u64 a = 0, u64 b = 0, u64 c = 0, u64 d = 0) {
    i64 result;
    register u64 r10 asm("r10") = d;
    asm volatile("syscall" : "=a"(result) : "a"(nr), "D"(a), "S"(b), "d"(c), "r"(r10) : "rcx", "r11", "memory");
    return result;
}

inline i32 futex_wait(volatile u32* word, u32 expected, u64 timeout_ms) {
    u64 spec[2];
    u64 spec_at = 0;
    if (timeout_ms != ~0ull) {
        spec[0] = timeout_ms / 1000;
        spec[1] = (timeout_ms % 1000) * 1000000;
        spec_at = reinterpret_cast<u64>(spec);
    }
    i64 r = raw(202, reinterpret_cast<u64>(word), 128, expected, spec_at);
    return r == -110 ? 1 : 0;
}

inline void futex_wake(volatile u32* word) { raw(202, reinterpret_cast<u64>(word), 129, 0x7FFFFFFF); }

inline bool set_teb(void* teb) { return raw(158, 0x1001, reinterpret_cast<u64>(teb)) == 0; }

constexpr u64 MAP_AT = 0x100000;

inline i64 map_at(u64 at, u64 bytes, u32 prot, u64 flags, u64 fd, u64 offset) {
    i64 result;
    register u64 r10 asm("r10") = flags | MAP_AT;
    register u64 r8 asm("r8") = fd;
    register u64 r9 asm("r9") = offset;
    asm volatile("syscall" : "=a"(result) : "a"(9), "D"(at), "S"(bytes), "d"(static_cast<u64>(prot)), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
    return result;
}

inline bool place(u64 at, u64 bytes, u32 prot) { return map_at(at, bytes, prot, 0x22, ~0ull, 0) == static_cast<i64>(at); }

inline bool share_create(u64 bytes, u64* share) {
    i64 fd = raw(319, reinterpret_cast<u64>("pe"), 1);
    if (fd < 0) return false;
    if (raw(77, static_cast<u64>(fd), bytes) != 0) {
        raw(3, static_cast<u64>(fd));
        return false;
    }
    *share = static_cast<u64>(fd);
    return true;
}

inline bool share_map(u64 share, u64 at, u64 offset, u64 bytes, u32 prot) { return map_at(at, bytes, prot, 1, share, offset) == static_cast<i64>(at); }

inline void share_close(u64 share) { raw(3, share); }

inline void install_memory(pehost::Runtime& r) {
    r.place = &place;
    r.share_create = &share_create;
    r.share_map = &share_map;
    r.share_close = &share_close;
    r.memory_limit = 128ull << 20;
}

inline void on_fault(int sig, siginfo_t*, void* raw_context) {
    ucontext_t* u = static_cast<ucontext_t*>(raw_context);
    greg_t* g = u->uc_mcontext.gregs;
    trapabi::Record t{};
    t.kind = trapabi::KIND_FAULT;
    t.vector = static_cast<u64>(g[REG_TRAPNO]);
    t.error = static_cast<u64>(g[REG_ERR]);
    t.address = static_cast<u64>(g[REG_CR2]);
    if (t.vector == 3) g[REG_RIP] -= 1;
    t.rax = g[REG_RAX], t.rbx = g[REG_RBX], t.rcx = g[REG_RCX], t.rdx = g[REG_RDX], t.rsi = g[REG_RSI], t.rdi = g[REG_RDI], t.rbp = g[REG_RBP];
    t.r8 = g[REG_R8], t.r9 = g[REG_R9], t.r10 = g[REG_R10], t.r11 = g[REG_R11], t.r12 = g[REG_R12], t.r13 = g[REG_R13], t.r14 = g[REG_R14], t.r15 = g[REG_R15];
    t.rip = g[REG_RIP], t.rflags = g[REG_EFL], t.rsp = g[REG_RSP];
    if (pehost::seh::settle_memory(t, pehost::sync::teb_now())) return;
    u64 rsp = 0;
    const char* why = "";
    u32 code = 0;
    if (!pehost::seh::prepare_fault(t, reinterpret_cast<const u8*>(u->uc_mcontext.fpregs), pehost::sync::teb_now(), &rsp, &why, &code)) pehost::detail::stop(why, code);
    g[REG_RIP] = reinterpret_cast<greg_t>(pehost_fault_entry);
    g[REG_RSP] = static_cast<greg_t>(rsp);
    g[REG_EFL] &= ~0x500;
}

inline void arm() {
    constexpr usize BYTES = 0x20000;
    static u8 areas[pehost::sync::MAX_SLOTS + 1][BYTES];
    static volatile u32 used = 0;
    u32 mine = __atomic_fetch_add(&used, 1, __ATOMIC_SEQ_CST);
    if (mine > pehost::sync::MAX_SLOTS) return;
    stack_t alternate{};
    alternate.ss_sp = areas[mine];
    alternate.ss_size = BYTES;
    sigaltstack(&alternate, nullptr);
    struct sigaction action{};
    action.sa_sigaction = &on_fault;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    const int signals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP };
    for (int sig : signals) sigaction(sig, &action, nullptr);
}

struct FrameSearch {
    u64 pc;
    const u8* found;
};

inline int frame_object(dl_phdr_info* info, size_t, void* raw_search) {
    FrameSearch* s = static_cast<FrameSearch*>(raw_search);
    const u8* table = nullptr;
    bool inside = false;
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const auto& p = info->dlpi_phdr[i];
        u64 at = info->dlpi_addr + p.p_vaddr;
        if (p.p_type == PT_LOAD && s->pc >= at && s->pc - at < p.p_memsz) inside = true;
        if (p.p_type == PT_GNU_EH_FRAME) table = reinterpret_cast<const u8*>(at);
    }
    if (inside) s->found = table;
    return inside;
}

inline const u8* frame_table(u64 pc) {
    FrameSearch s{ pc, nullptr };
    dl_iterate_phdr(&frame_object, &s);
    return s.found;
}

struct Launch {
    void (*entry)(u64);
    u64 argument;
};

inline void* trampoline(void* raw_launch) {
    Launch launch = *static_cast<Launch*>(raw_launch);
    delete static_cast<Launch*>(raw_launch);
    arm();
    launch.entry(launch.argument);
    return nullptr;
}

inline bool spawn(void (*entry)(u64), u64 argument, u8* top) {
    Launch* launch = new Launch{ entry, argument };
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    const pehost::sync::Slot& slot = pehost::sync::g_sync.slots[argument < pehost::sync::MAX_SLOTS ? argument : 0];
    if (slot.stack && top > slot.stack && top <= slot.stack + slot.stack_bytes) pthread_attr_setstack(&attr, slot.stack, slot.stack_bytes);
    int r = pthread_create(&thread, &attr, &trampoline, launch);
    pthread_attr_destroy(&attr);
    if (r != 0) delete launch;
    return r == 0;
}

}
