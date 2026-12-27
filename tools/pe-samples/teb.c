typedef unsigned long long u64;
typedef unsigned short u16;
__declspec(dllimport) void __stdcall ExitProcess(unsigned);
extern char __ImageBase;
unsigned entry_alignment = 99;

#ifdef _M_IX86
typedef unsigned int word;
#define IN_TEB "movl %%fs:(%1), %0"
#define STACK "movl %%esp, %0"
enum { SELF = 0x18, PROCESS = 0x30, IMAGE = 0x08, TOP = 0x04, BOTTOM = 0x08, TLS = 0x2C, THREAD = 0x20, ALIGNMENT = 3 };

__asm__(".text\n"
        ".globl _mainCRTStartup\n"
        "_mainCRTStartup:\n"
        "    movl %esp, %eax\n"
        "    andl $3, %eax\n"
        "    movl %eax, _entry_alignment\n"
        "    call _checks\n"
        "    ud2\n");
#else
typedef u64 word;
#define IN_TEB "movq %%gs:(%1), %0"
#define STACK "movq %%rsp, %0"
enum { SELF = 0x30, PROCESS = 0x60, IMAGE = 0x10, TOP = 0x08, BOTTOM = 0x10, TLS = 0x58, THREAD = 0x40, ALIGNMENT = 15 };

__asm__(".text\n"
        ".globl mainCRTStartup\n"
        "mainCRTStartup:\n"
        "    movq %rsp, %rax\n"
        "    andl $15, %eax\n"
        "    movl %eax, entry_alignment(%rip)\n"
        "    subq $40, %rsp\n"
        "    call checks\n"
        "    ud2\n");
#endif

static word in_teb(unsigned off) {
    word v;
    __asm__ volatile(IN_TEB : "=r"(v) : "r"((word)off));
    return v;
}

void checks(void) {
    unsigned code = 0;
    word teb = in_teb(SELF);
    word peb = in_teb(PROCESS);
    word sp;
    __asm__ volatile(STACK : "=r"(sp));
    if (teb == 0) code |= 1;
    if (*(word*)(peb + IMAGE) != (word)&__ImageBase) code |= 2;
    if (*(u16*)&__ImageBase != 0x5A4D) code |= 4;
    if (!(sp < in_teb(TOP) && sp > in_teb(BOTTOM))) code |= 8;
    if (in_teb(TLS) == 0) code |= 16;
    if (in_teb(THREAD) == 0) code |= 32;
    if (entry_alignment != (ALIGNMENT == 15 ? 8 : 0)) code |= 64;
    if (in_teb(TOP) - in_teb(BOTTOM) < 0x10000) code |= 128;
    ExitProcess(code);
}
