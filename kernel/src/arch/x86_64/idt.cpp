#include <cosmos/idt.hpp>
#include <cosmos/gdt.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/framebuffer.hpp>
#include <cosmos/glass.hpp>
#include <cosmos/cpu.hpp>
#include <cosmos/vmm.hpp>

constexpr u32 STUBS = idt::VEC_LAST_DEVICE + 1u;
extern "C" u64 isr_stub_table[STUBS + 3];

namespace idt {

struct PACKED Gate {
    u16 offset_low;
    u16 selector;
    u8  ist;
    u8  type_attr;
    u16 offset_mid;
    u32 offset_high;
    u32 reserved;
};
struct PACKED Descriptor { u16 limit; u64 base; };

alignas(16) static Gate g_idt[256];
static Handler g_handlers[256];
static AbortHandler g_user_fault;
static AbortHandler g_user_abort;
static Handler g_user_return;
static AbortHandler g_kernel_nmi;

static void set_gate(u8 vec, u64 isr, u16 selector, u8 ist, u8 type_attr) {
    g_idt[vec].offset_low  = isr & 0xFFFF;
    g_idt[vec].selector    = selector;
    g_idt[vec].ist         = ist;
    g_idt[vec].type_attr   = type_attr;
    g_idt[vec].offset_mid  = (isr >> 16) & 0xFFFF;
    g_idt[vec].offset_high = static_cast<u32>(isr >> 32);
    g_idt[vec].reserved    = 0;
}

static const char* exception_name(u64 v) {
    static const char* names[32] = {
        "Divide Error", "Debug", "NMI", "Breakpoint", "Overflow",
        "BOUND Range Exceeded", "Invalid Opcode", "Device Not Available",
        "Double Fault", "Coprocessor Segment Overrun", "Invalid TSS",
        "Segment Not Present", "Stack-Segment Fault", "General Protection Fault",
        "Page Fault", "Reserved", "x87 FP Exception", "Alignment Check",
        "Machine Check", "SIMD FP Exception", "Virtualization Exception",
        "Control Protection Exception", "Reserved", "Reserved", "Reserved",
        "Reserved", "Reserved", "Reserved", "Hypervisor Injection",
        "VMM Communication", "Security Exception", "Reserved"
    };
    return v < 32 ? names[v] : "Unknown";
}

static void default_panic(Frame* f) {
    serial::enter_panic();
    u64 cr2; asm volatile("mov %%cr2, %0" : "=r"(cr2));
    serial::printf("\n!!! UNHANDLED INTERRUPT: %s (vector %lu, error %lu)\n",
                    exception_name(f->vector), f->vector, f->error_code);
    serial::printf("    rip=%p cs=%lx rflags=%lx rsp=%p cr2=%p\n",
                    f->rip, f->cs, f->rflags, f->rsp, cr2);
    if (constellation::in_stack_guard(cr2) || constellation::in_stack_guard(f->rsp))
        serial::writeln("    the faulting address is in a kernel stack guard page: kernel stack overflow");
    if (gdt::in_ist_guard(cr2) || gdt::in_ist_guard(f->rsp))
        serial::writeln("    the faulting address is in an IST stack guard page: fault-handler stack overflow");
    if (fb::ready()) {
        glass::enter_panic();
        fb::enter_panic();
        fb::printf(0xFF4040, "\n!!! KERNEL PANIC: %s (vec %d)\n",
                    exception_name(f->vector), static_cast<int>(f->vector));
        fb::printf(0xFF4040, "    rip=%x cr2=%x\n",
                    static_cast<unsigned>(f->rip), static_cast<unsigned>(cr2));
    }
    cpu::hang();
}

static bool user_abort_vector(u64 v) { return v == 2 || v == 8 || v == 18; }

static bool user_fault_vector(u64 v) { return v < 32 && !user_abort_vector(v); }

extern "C" void isr_dispatch(Frame* f) {
    if ((f->cs & 3) == 3) {
        if (user_fault_vector(f->vector) && g_user_fault && g_user_fault(f)) {
            if (g_user_return) g_user_return(f);
            return;
        }
        if (user_abort_vector(f->vector) && g_user_abort && g_user_abort(f)) return;
    } else if (f->vector == 2 && g_kernel_nmi && g_kernel_nmi(f)) {
        return;
    }
    Handler h = g_handlers[f->vector];
    if (h) h(f);
    else default_panic(f);
    if ((f->cs & 3) == 3 && g_user_return) g_user_return(f);
}

void set_handler(u8 vector, Handler h) { g_handlers[vector] = h; }
void set_user_fault_handler(AbortHandler h) { g_user_fault = h; }
void set_user_abort_handler(AbortHandler h) { g_user_abort = h; }
void set_user_return_handler(Handler h) { g_user_return = h; }
void set_kernel_nmi_handler(AbortHandler h) { g_kernel_nmi = h; }

static void spurious_handler(Frame*) {}

static void load_idtr() {
    Descriptor desc{ sizeof(g_idt) - 1, reinterpret_cast<u64>(g_idt) };
    asm volatile("lidt %0" :: "m"(desc));
}

void init() {
    static bool built = false;
    if (built) { load_idtr(); return; }
    built = true;

    for (auto& h : g_handlers) h = nullptr;
    g_handlers[VEC_SPURIOUS] = &spurious_handler;
    for (auto& g : g_idt) __builtin_memset(&g, 0, sizeof(g));

    constexpr u8 TYPE_INTR64 = 0x8E;

    for (int v = 0; v < 32; ++v) {
        u8 ist = 0;
        if (v == 8) ist = gdt::IST_DOUBLE_FAULT;
        if (v == 2) ist = gdt::IST_NMI;
        if (v == 18) ist = gdt::IST_MCE;
        set_gate(static_cast<u8>(v), isr_stub_table[v], gdt::KCODE_SEL, ist, TYPE_INTR64);
    }
    for (int v = 32; v <= VEC_LAST_DEVICE; ++v)
        set_gate(static_cast<u8>(v), isr_stub_table[v], gdt::KCODE_SEL, 0, TYPE_INTR64);
    set_gate(0xFF, isr_stub_table[STUBS], gdt::KCODE_SEL, 0, TYPE_INTR64);
    set_gate(VEC_TLB_SHOOTDOWN, isr_stub_table[STUBS + 1], gdt::KCODE_SEL, 0, TYPE_INTR64);
    set_gate(VEC_RESCHED, isr_stub_table[STUBS + 2], gdt::KCODE_SEL, 0, TYPE_INTR64);

    load_idtr();
}

}
