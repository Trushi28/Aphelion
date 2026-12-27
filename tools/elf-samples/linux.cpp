using u8 = unsigned char;
using u32 = unsigned;
using u64 = unsigned long;
using i64 = long;

namespace {

#ifdef __i386__
constexpr i64 READ = 3, WRITE = 4, CLOSE = 6, LSEEK = 19, MMAP = 192, MPROTECT = 125, MUNMAP = 91, SIGACTION = 174, PIPE = 42, WAIT4 = 114, UNLINK = 10,
              GETTID = 224, TKILL = 238, FUTEX = 240, EXIT_GROUP = 252, OPENAT = 295;
constexpr u32 NEXT_IN_CONTEXT = 5 + 14;

i64 call(i64 nr, u64 a = 0, u64 b = 0, u64 c = 0, u64 d = 0, u64 e = 0, u64 f = 0) {
    u64 last[2] = { static_cast<u64>(nr), f };
    i64 result;
    asm volatile("pushl %%ebp\n\tmovl 4(%%eax), %%ebp\n\tmovl (%%eax), %%eax\n\tint $0x80\n\tpopl %%ebp" : "=a"(result) : "0"(last), "b"(a), "c"(b), "d"(c), "S"(d), "D"(e) : "memory");
    return result;
}
#else
constexpr i64 READ = 0, WRITE = 1, CLOSE = 3, LSEEK = 8, MMAP = 9, MPROTECT = 10, MUNMAP = 11, SIGACTION = 13, PIPE = 22, WAIT4 = 61, UNLINK = 87,
              GETTID = 186, TKILL = 200, FUTEX = 202, EXIT_GROUP = 231, OPENAT = 257;
constexpr u32 NEXT_IN_CONTEXT = 5 + 16;

i64 call(i64 nr, u64 a = 0, u64 b = 0, u64 c = 0, u64 d = 0, u64 e = 0, u64 f = 0) {
    i64 result;
    register u64 r10 asm("r10") = d;
    register u64 r8 asm("r8") = e;
    register u64 r9 asm("r9") = f;
    asm volatile("syscall" : "=a"(result) : "a"(nr), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
    return result;
}
#endif
constexpr i64 HERE = -100;

template <typename T>
u64 at(T* p) { return reinterpret_cast<u64>(p); }

u32 g_failures = 0;
u32 g_checks = 0;
volatile u32 g_word = 0;
volatile u32 g_tid = 0;
volatile u32 g_seen = 0;
volatile u32 g_signals = 0;
u32 g_table[4] = { 1, 2, 3, 4 };
u32* volatile g_pointer = g_table + 2;

u64 length(const char* s) {
    u64 n = 0;
    while (s[n]) ++n;
    return n;
}

void say(const char* s) { call(WRITE, 1, at(s), length(s)); }

void check(bool good, const char* what) {
    ++g_checks;
    if (good) return;
    ++g_failures;
    say("linux sample: failed: ");
    say(what);
    say("\n");
}

bool same(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}

struct Action {
    void (*handler)(int, u64*, u64*);
    u64 flags;
    void (*restorer)();
    unsigned long long mask;
};

void on_signal(int number, u64*, u64* context) {
    g_signals = g_signals + 1;
    if (number == 11) context[NEXT_IN_CONTEXT] += 2;
}

extern "C" void come_back();
extern "C" i64 start_thread(u64 flags, void* stack, volatile u32* parent, volatile u32* child, void (*entry)());
extern "C" i64 start_child(void* stack, const char* path, const char* const* argv);
extern "C" void read_nothing(u64 address);
#ifdef __i386__
asm(R"(
.text
come_back:
    movl $173, %eax
    int $0x80
start_thread:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    movl 20(%esp), %ebx
    movl 24(%esp), %ecx
    movl 28(%esp), %edx
    movl 32(%esp), %edi
    movl 36(%esp), %ebp
    xorl %esi, %esi
    movl $120, %eax
    int $0x80
    testl %eax, %eax
    jnz 1f
    call *%ebp
    xorl %ebx, %ebx
    movl $1, %eax
    int $0x80
start_child:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    movl $0x4111, %ebx
    movl 20(%esp), %ecx
    movl 24(%esp), %ebp
    movl 28(%esp), %edi
    xorl %edx, %edx
    xorl %esi, %esi
    movl $120, %eax
    int $0x80
    testl %eax, %eax
    jnz 1f
    movl %ebp, %ebx
    movl %edi, %ecx
    xorl %edx, %edx
    movl $11, %eax
    int $0x80
    movl $99, %ebx
    movl $1, %eax
    int $0x80
1:  popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret
read_nothing:
    movl 4(%esp), %ecx
    movb (%ecx), %al
    ret
)");
#else
asm(R"(
.text
come_back:
    movl $15, %eax
    syscall
start_thread:
    movq %rcx, %r10
    movq %r8, %r9
    xorl %r8d, %r8d
    movl $56, %eax
    syscall
    testq %rax, %rax
    jnz 1f
    call *%r9
    xorl %edi, %edi
    movl $60, %eax
    syscall
1:  ret
start_child:
    pushq %r12
    pushq %r13
    movq %rsi, %r12
    movq %rdx, %r13
    movq %rdi, %rsi
    movl $0x4111, %edi
    xorl %edx, %edx
    xorl %r10d, %r10d
    xorl %r8d, %r8d
    movl $56, %eax
    syscall
    testq %rax, %rax
    jnz 1f
    movq %r12, %rdi
    movq %r13, %rsi
    xorl %edx, %edx
    movl $59, %eax
    syscall
    movl $99, %edi
    movl $60, %eax
    syscall
1:  popq %r13
    popq %r12
    ret
read_nothing:
    movb (%rdi), %al
    ret
)");
#endif

void in_thread() {
    g_seen = 77;
    __atomic_store_n(&g_word, 1u, __ATOMIC_SEQ_CST);
    call(FUTEX, at(&g_word), 1, 1);
}

void files() {
    char text[16] = {};
    i64 fd = call(OPENAT, HERE, at("sample.txt"), 0x42, 0644);
    check(fd == 3 && call(WRITE, fd, at("hello"), 5) == 5 && call(LSEEK, fd, 1, 0) == 1 && call(READ, fd, at(text), 16) == 4 && same(text, "ello"), "a file is written and read back");
    check(call(UNLINK, at("sample.txt")) == 0 && call(LSEEK, fd, 0, 0) == 0 && call(READ, fd, at(text), 16) == 5 && call(CLOSE, fd) == 0, "a deleted file can still be read");
    check(call(OPENAT, HERE, at("sample.txt"), 0) == -2, "and is gone");
}

void memory() {
    u8* p = reinterpret_cast<u8*>(call(MMAP, 0, 1 << 20, 3, 0x22, ~0ul, 0));
    p[0] = 1;
    p[(1 << 20) - 1] = 2;
    check(p[4096] == 0 && call(MPROTECT, at(p), 4096, 1) == 0 && p[0] == 1, "memory is mapped, zero and protected");
    Action a{ on_signal, 0x44000004, come_back, 0 };
    check(call(SIGACTION, 11, at(&a), 0, 8) == 0 && call(SIGACTION, 10, at(&a), 0, 8) == 0, "handlers are set");
    call(MUNMAP, at(p), 1 << 20);
    read_nothing(at(p));
    check(g_signals == 1, "a bad read arrives as a signal and the program goes on");
    call(TKILL, call(GETTID), 10);
    check(g_signals == 2, "a signal the program sends itself arrives");
}

void threads() {
    alignas(16) static u8 stack[16384];
    g_tid = 1;
    i64 tid = start_thread(0x3D0F00 & ~0x80000ul, stack + sizeof(stack), &g_seen, &g_tid, in_thread);
    check(tid > 0, "a thread starts");
    while (__atomic_load_n(&g_word, __ATOMIC_SEQ_CST) == 0) call(FUTEX, at(&g_word), 0, 0);
    for (u32 now; (now = __atomic_load_n(&g_tid, __ATOMIC_SEQ_CST)) != 0;) call(FUTEX, at(&g_tid), 0, now);
    check(g_word == 1 && g_seen == 77, "it runs, wakes the first thread and ends");
}

void children() {
    alignas(16) static u8 stack[16384];
    const char* argv[] = { "sample", "child", nullptr };
    int fd[2] = {}, status = 0;
    char byte = 'x';
    check(call(PIPE, at(fd)) == 0 && call(WRITE, fd[1], at(&byte), 1) == 1 && call(READ, fd[0], at(&byte), 1) == 1, "a pipe carries a byte");
    i64 pid = start_child(stack + sizeof(stack), "/proc/self/exe", argv);
    check(pid > 0 && call(WAIT4, pid, at(&status), 0, 0) == pid && status == 5 << 8, "a child runs this program again and its status comes back");
}

}

extern "C" __attribute__((visibility("hidden"))) u8 __ehdr_start[];

#ifdef __i386__
static void settle_addresses() {}
#else
static __attribute__((noinline)) void settle_addresses() {
    constexpr u64 TABLE = 7, BYTES = 8, RELATIVE = 8;
    u64 table = 0, bytes = 0;
    u64* d;
    asm(".weak _DYNAMIC\n.hidden _DYNAMIC\nleaq _DYNAMIC(%%rip), %0" : "=r"(d));
    for (; d && *d; d += 2) {
        if (d[0] == TABLE) table = d[1];
        if (d[0] == BYTES) bytes = d[1];
    }
    u64 base = at(__ehdr_start);
    for (u64* r = reinterpret_cast<u64*>(base + table); bytes; bytes -= 24, r += 3)
        if (r[1] == RELATIVE) *reinterpret_cast<u64*>(base + r[0]) = base + r[2];
}
#endif

static __attribute__((noinline)) void run_checks(u64* stack) {
    char** argv = reinterpret_cast<char**>(stack + 1);
    if (stack[0] == 2 && same(argv[1], "child")) call(EXIT_GROUP, 5);
    check(stack[0] >= 1 && *g_pointer == 3, "arguments and data are in place");
    files();
    memory();
    threads();
    children();
    say(g_failures ? "linux sample: FAILED\n" : "linux sample: every check passed\n");
    call(EXIT_GROUP, g_failures ? 1 : 11);
}

extern "C" __attribute__((used)) void sample_main(u64* stack) {
    settle_addresses();
    asm volatile("" : : : "memory");
    run_checks(stack);
}

#ifdef __i386__
asm(R"(
.globl _start
_start:
    xorl %ebp, %ebp
    movl %esp, %eax
    andl $-16, %esp
    subl $12, %esp
    pushl %eax
    call sample_main
)");
#else
asm(R"(
.globl _start
_start:
    xorl %ebp, %ebp
    movq %rsp, %rdi
    andq $-16, %rsp
    call sample_main
)");
#endif
