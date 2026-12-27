typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef long long i64;

#ifdef _M_IX86
typedef unsigned int word;
#define API __stdcall
#define PAIR ".long"
#else
typedef u64 word;
#define API
#define PAIR ".quad"
#endif

extern "C" {
__declspec(dllimport) void *API GetStdHandle(u32);
__declspec(dllimport) int API WriteFile(void *, const void *, u32, u32 *, void *);
__declspec(dllimport) __declspec(noreturn) void API ExitProcess(u32);
__declspec(dllimport) void API RaiseException(u32, u32, u32, const word *);
__declspec(dllimport) int API VirtualProtect(void *, word, u32, u32 *);
__declspec(dllimport) void *API AddVectoredExceptionHandler(u32, void *);
__declspec(dllimport) u32 API RemoveVectoredExceptionHandler(void *);
__declspec(dllimport) void *API SetUnhandledExceptionFilter(void *);
__declspec(dllimport) u16 API RtlCaptureStackBackTrace(u32, u32, void **, u32 *);
__declspec(dllimport) void *API CreateThread(void *, word, void *, void *, u32, u32 *);
__declspec(dllimport) u32 API WaitForSingleObject(void *, u32);
__declspec(dllimport) int API CloseHandle(void *);
__declspec(dllimport) void _initterm(void **, void **);
__declspec(dllimport) word strlen(const char *);
__declspec(dllimport) void *__current_exception();
__declspec(dllimport) int __uncaught_exceptions();
__declspec(dllimport) void *_set_se_translator(void *);
__declspec(dllimport) void *signal(int, void *);
__declspec(dllimport) int _seh_filter_exe(u32, void *);
__declspec(dllimport) void *set_terminate(void *);
#ifdef _M_IX86
typedef int jmp_buf[16];
int __cdecl _setjmp(jmp_buf);
#define _setjmpex _setjmp
#else
typedef struct __declspec(align(16)) { u64 part[2]; } Slot;
typedef Slot jmp_buf[16];
int __cdecl _setjmpex(jmp_buf);
#endif
__declspec(dllimport) __declspec(noreturn) void longjmp(jmp_buf, int);
unsigned long _exception_code();
void *_exception_info();
int _abnormal_termination();
int _fltused = 0;
}

#pragma function(strlen)
#pragma intrinsic(_setjmpex)

__asm__(".section .rdata,\"dr\"\n.globl \"??_7type_info@@6B@\"\n.p2align 3\n\"??_7type_info@@6B@\":\n" PAIR " 0, 0\n.text\n");

void operator delete(void *) noexcept {}
void operator delete(void *, word) noexcept {}

#define NOINLINE __declspec(noinline)

struct Record {
    u32 code, flags;
    Record *next;
    void *address;
    u32 count;
    word information[15];
};
#ifdef _M_IX86
struct Context {
    u8 head[0x98];
    u32 general[8];
    u32 rip;
};
#else
struct Context {
    u8 head[0x78];
    u64 general[16];
    u64 rip;
};
#endif
struct Pointers {
    Record *record;
    Context *context;
};

static int failures;
static int trace[64];
static int trace_count;

static void say(const char *text) {
    u32 n = 0, wrote;
    while (text[n]) n++;
    WriteFile(GetStdHandle((u32)-11), text, n, &wrote, 0);
}

static NOINLINE void check(bool ok, const char *what) {
    if (ok) return;
    failures++;
    say("FAIL ");
    say(what);
    say("\r\n");
}

static NOINLINE void mark(int v) {
    if (trace_count < 64) trace[trace_count++] = v;
}

static NOINLINE bool traced(const int *want, int n) {
    bool ok = trace_count == n;
    for (int i = 0; ok && i < n; i++) ok = trace[i] == want[i];
    trace_count = 0;
    return ok;
}
#define TRACED(...) ([] { static const int want[] = { __VA_ARGS__ }; return traced(want, (int)(sizeof(want) / sizeof(want[0]))); }())

static u32 volatile zero;
static NOINLINE u32 read_at(word at) { return *(volatile u32 *)at; }
static NOINLINE void write_at(word at, u32 v) { *(volatile u32 *)at = v; }
static int volatile quotient;
static NOINLINE void divide(int a, int b) { quotient = a / b; }
static NOINLINE void bad_instruction() { __asm__ volatile("ud2"); }
static NOINLINE void stop_here() { __asm__ volatile("int3"); }
static NOINLINE void halt() { __asm__ volatile("hlt"); }

static u32 seen_code;
static word seen_kind, seen_address;
static NOINLINE int note(void *raw, int answer) {
    Pointers *p = (Pointers *)raw;
    seen_code = p->record->code;
    seen_kind = p->record->count > 0 ? p->record->information[0] : 99;
    seen_address = p->record->count > 1 ? p->record->information[1] : 99;
    return answer;
}

static NOINLINE int guarded(int which) {
    seen_code = 0;
    __try {
        switch (which) {
            case 0: read_at(0x10); break;
            case 1: write_at(0x20, 1); break;
            case 2: divide(5, (int)zero); break;
            case 3: divide((int)0x80000000, (int)zero - 1); break;
            case 4: bad_instruction(); break;
            case 5: stop_here(); break;
            case 6: halt(); break;
            case 7: strlen((const char *)0x30); break;
            case 8: { word args[2] = { 11, 22 }; RaiseException(0xE0001234, 0, 2, args); break; }
#ifndef _M_IX86
            case 9: read_at(0x8000000000000000ull); break;
#endif
            case 10: ((void (*)())0x40)(); break;
        }
        return 0;
    } __except (note(_exception_info(), 1)) {
        return (int)_exception_code();
    }
}

static NOINLINE void faults() {
    check(guarded(0) == (int)0xC0000005 && seen_kind == 0 && seen_address == 0x10, "a bad read is an access violation with its address");
    check(guarded(1) == (int)0xC0000005 && seen_kind == 1 && seen_address == 0x20, "a bad write says it was a write");
    check(guarded(2) == (int)0xC0000094, "a division by zero");
    check(guarded(3) == (int)0xC0000095, "a division that overflows");
    check(guarded(4) == (int)0xC000001D, "an illegal instruction");
    check(guarded(5) == (int)0x80000003, "a breakpoint");
    check(guarded(6) == (int)0xC0000096, "a privileged instruction");
    check(guarded(7) == (int)0xC0000005 && seen_address == 0x30, "a bad pointer given to a library function comes back to the caller");
    check(guarded(8) == (int)0xE0001234 && seen_kind == 11 && seen_address == 22, "RaiseException brings its arguments");
#ifndef _M_IX86
    check(guarded(9) == (int)0xC0000005 && seen_kind == 0 && seen_address == ~0ull, "an address that is not canonical");
#endif
    check(guarded(10) == (int)0xC0000005 && seen_kind == 8 && seen_address == 0x40, "a call to nowhere");
    check(guarded(11) == 0 && seen_code == 0, "nothing happens when nothing goes wrong");
}

static NOINLINE void finally_inner() {
    __try {
        mark(1);
        RaiseException(0xE0000001, 0, 0, 0);
        mark(99);
    } __finally {
        mark(_abnormal_termination() ? 2 : 98);
    }
}

static NOINLINE void order() {
    __try {
        __try {
            finally_inner();
        } __except (mark(3), 0) {
            mark(97);
        }
    } __except (mark(4), 1) {
        mark(5);
    }
    check(TRACED(1, 3, 4, 2, 5), "filters run first, then the finally blocks, then the handler");
    __try {
        mark(1);
    } __finally {
        mark(_abnormal_termination() ? 96 : 2);
    }
    check(TRACED(1, 2), "a finally block runs on the normal way out");
}

static NOINLINE int skip_ud2(void *raw) {
    Pointers *p = (Pointers *)raw;
    if (p->record->code != 0xC000001D) return 0;
    p->context->rip += 2;
    p->context->general[3] += 5;
    return -1;
}

static NOINLINE word ud2_with_rbx(word v) {
    word out;
#ifdef _M_IX86
    __asm__ volatile("movl %1, %%ebx\n ud2\n movl %%ebx, %0" : "=r"(out) : "r"(v) : "ebx");
#else
    __asm__ volatile("movq %1, %%rbx\n ud2\n movq %%rbx, %0" : "=r"(out) : "r"(v) : "rbx");
#endif
    return out;
}

static NOINLINE word resumed() {
    word r = 0;
    __try {
        r = ud2_with_rbx(40);
    } __except (skip_ud2(_exception_info())) {
        r = 1;
    }
    return r;
}

static NOINLINE int commit(void *raw, u8 *page) {
    Pointers *p = (Pointers *)raw;
    u32 old;
    if (p->record->code != 0xC0000005 || p->record->information[1] != (word)page + 8) return 0;
    return VirtualProtect(page, 4096, 4, &old) ? -1 : 0;
}

static NOINLINE void resuming() {
    check(resumed() == 45, "a filter can change registers and resume after the instruction");
    __declspec(align(4096)) static u8 page[4096] = { 1 };
    u32 old = 0;
    check(VirtualProtect(page, 4096, 2, &old) && old == 4, "a page of data is made read-only");
    bool caught = false;
    __try {
        write_at((word)page + 8, 77);
    } __except (commit(_exception_info(), page)) {
        caught = true;
    }
    check(!caught && *(u32 *)(page + 8) == 77, "a filter can make a page writable and retry the write");
}

static NOINLINE int faulty_filter(u32 code) {
    mark(code == 0xE0000002 ? 1 : 2);
    if (code != 0xE0000002) return 0;
    read_at(0x50);
    return 1;
}

static NOINLINE void nested_filter() {
    int got = 0;
    __try {
        __try {
            RaiseException(0xE0000002, 0, 0, 0);
        } __except (faulty_filter(_exception_code())) {
            got = 1;
        }
    } __except (seen_code = _exception_code(), 1) {
        got = 2;
    }
    check(got == 2 && seen_code == 0xC0000005 && TRACED(1, 2), "an exception inside a filter goes to the outer handler");
}

static NOINLINE void bad_finally() {
    __try {
        __try {
            RaiseException(0xE0000003, 0, 0, 0);
        } __finally {
            mark(1);
            RaiseException(0xE0000004, 0, 0, 0);
        }
    } __finally {
        mark(2);
    }
}

static NOINLINE void collided() {
    u32 code = 0;
    __try {
        bad_finally();
    } __except (code = _exception_code(), 1) {
        mark(3);
    }
    check(TRACED(1, 2, 3) && code == 0xE0000004, "an exception inside a finally block replaces the first and nothing runs twice");
}

static NOINLINE void noncontinuable() {
    u32 second = 0;
    __try {
        __try {
            RaiseException(0xE0000005, 1, 0, 0);
        } __except (_exception_code() == 0xE0000005 ? -1 : 0) {
            mark(9);
        }
    } __except (second = _exception_code(), 1) {
    }
    check(second == 0xC0000025, "resuming an exception that cannot be resumed is an exception itself");
    trace_count = 0;
}

static NOINLINE long API vectored(Pointers *p) {
    if (p->record->code == 0xE0000006) {
        mark(1);
        return -1;
    }
    return 0;
}

static NOINLINE void vectors() {
    void *h = AddVectoredExceptionHandler(1, (void *)vectored);
    int r = 0;
    __try {
        RaiseException(0xE0000006, 0, 0, 0);
        r = 1;
    } __except (1) {
        r = 2;
    }
    check(r == 1 && TRACED(1), "a vectored handler runs first and can resume");
    check(RemoveVectoredExceptionHandler(h) == 1 && RemoveVectoredExceptionHandler(h) == 0, "it is removed once");
    __try {
        RaiseException(0xE0000006, 0, 0, 0);
        r = 1;
    } __except (1) {
        r = 2;
    }
    check(r == 2, "and is gone then");
}

struct Guard {
    int id;
    NOINLINE Guard(int i) : id(i) { mark(i); }
    NOINLINE ~Guard() { mark(-id); }
};

struct Base {
    int b;
    virtual int kind() { return 1; }
};
struct Other {
    int o;
    virtual int other() { return 7; }
};
struct Derived : Other, Base {
    int d;
    int kind() override { return 2; }
};
struct Shared {
    int s;
};
struct Left : virtual Shared {
    int l;
};

static int copies, alive;
struct Counted {
    int v;
    NOINLINE Counted(int x) : v(x) { alive++; }
    NOINLINE Counted(const Counted &c) : v(c.v) {
        alive++;
        copies++;
    }
    NOINLINE ~Counted() { alive--; }
};

static NOINLINE void toss(int which) {
    Guard g(10);
    switch (which) {
        case 0: throw 42;
        case 1: throw 2.5;
        case 2: { Derived d; d.o = 1; d.b = 2; d.d = 3; throw d; }
        case 3: { static Derived d; d.b = 5; throw &d; }
        case 4: throw Counted(6);
        case 5: { Left l; l.s = 8; l.l = 9; throw l; }
        case 6: throw "text";
        case 7: throw (Derived *)0;
    }
}

static NOINLINE int catching(int which) {
    Guard g(20);
    try {
        Guard h(30);
        toss(which);
        return 0;
    } catch (int v) {
        return v;
    } catch (Counted c) {
        return 100 + c.v;
    } catch (Base &b) {
        return 200 + b.b + b.kind();
    } catch (Base *b) {
        return b ? 300 + b->b : 399;
    } catch (Shared &s) {
        return 400 + s.s;
    } catch (const char *t) {
        return 500 + t[0];
    } catch (...) {
        return 600;
    }
}

static NOINLINE void cxx_basic() {
    check(catching(0) == 42 && TRACED(20, 30, 10, -10, -30, -20), "a thrown int is caught and every destructor runs once, inside out");
    check(catching(1) == 600, "a double falls through to catch (...)");
    check(catching(2) == 204, "a derived object is caught as its second base");
    check(catching(3) == 305, "a derived pointer is adjusted to its base");
    check(catching(4) == 106 && alive == 0, "a caught copy and the thrown object are both destroyed");
    check(catching(5) == 408, "a virtual base is found");
    check(catching(6) == 500 + 't', "a string literal is a const char *");
    check(catching(7) == 399, "a null pointer stays null");
    check(catching(8) == 0, "no throw, no catch");
    trace_count = 0;
}

static NOINLINE void rethrow() {
    try {
        throw;
    } catch (Counted &c) {
        c.v++;
        throw;
    }
}

static NOINLINE int rethrown() {
    int r = 0;
    try {
        try {
            throw Counted(1);
        } catch (Counted &c) {
            c.v = 50;
            rethrow();
        }
    } catch (Counted &c) {
        r = c.v * 10 + alive;
    }
    return r;
}

static NOINLINE int nested_catch() {
    int r = 0;
    try {
        try {
            throw 1;
        } catch (int a) {
            Guard g(1);
            try {
                Guard h(2);
                throw 2.0;
            } catch (double) {
                r += a;
                throw Counted(7);
            }
        }
    } catch (Counted &c) {
        r += c.v * 10;
    }
    return r;
}

static NOINLINE int not_same_try() {
    int turns = 0;
    try {
        try {
            throw 1;
        } catch (int) {
            turns++;
            if (turns < 5) throw 2;
        }
    } catch (int v) {
        return v * 10 + turns;
    }
    return -1;
}

static NOINLINE int in_a_loop() {
    int sum = 0;
    for (int i = 0; i < 200; i++) {
        try {
            if (i % 3 == 0) throw i;
            sum += 1000;
        } catch (int v) {
            if (v % 2) continue;
            sum += v;
        }
    }
    return sum;
}

static int during;
struct Watcher {
    NOINLINE ~Watcher() {
        during = __uncaught_exceptions();
        try {
            throw 5;
        } catch (int) {
            during += 10 * __uncaught_exceptions();
        }
    }
};

static NOINLINE int in_a_destructor() {
    try {
        Watcher w;
        throw 9.0;
    } catch (double) {
        return __uncaught_exceptions();
    }
}

static NOINLINE void cxx_nesting() {
    check(rethrown() == 511 && alive == 0, "throw; passes the same object on and it dies once");
    check(nested_catch() == 71 && alive == 0 && TRACED(1, 2, -2, -1), "a throw out of a nested catch block unwinds that block's own objects");
    check(not_same_try() == 21, "a throw in a catch block is not caught by the same try");
    int want = 0;
    for (int i = 0; i < 200; i++) want += i % 3 ? 1000 : i % 2 ? 0 : i;
    check(in_a_loop() == want, "a try in a loop catches every time");
    check(in_a_destructor() == 0 && during == 11, "a destructor can throw and catch while another exception passes");
}

static NOINLINE void throw_in_callback() {
    Guard g(3);
    throw 77;
}

static NOINLINE void through_the_host() {
    void *table[] = { (void *)throw_in_callback };
    int r = 0;
    double keep = 1.5;
    __asm__ volatile("" : "+x"(keep));
    try {
        Guard g(2);
        _initterm(table, table + 1);
    } catch (int v) {
        r = v;
    }
    check(r == 77 && keep == 1.5 && TRACED(2, 3, -3, -2), "an exception passes through a library function that called back");
}

static NOINLINE int mixed_inner() {
    try {
        Guard g(4);
        RaiseException(0xE0000007, 0, 0, 0);
    } catch (...) {
        return 1;
    }
    return 0;
}

static NOINLINE void mixed() {
    int r = 0;
    __try {
        r = mixed_inner();
    } __except (1) {
        r = 2;
    }
    check(r == 2, "catch (...) does not catch a structured exception under /EHsc");
    trace_count = 0;
    __try {
        toss(4);
    } __except (_exception_code() == 0xE06D7363) {
        r = 3;
    }
    check(r == 3 && alive == 0 && TRACED(10, -10), "__except catches a C++ exception, runs its destructors and destroys the object");
}

struct Translated {
    u32 code;
};
static NOINLINE void translate(u32 code, void *) { throw Translated{ code }; }

static NOINLINE void translator() {
    void *old = _set_se_translator((void *)translate);
    u32 code = 0;
    __try {
        code = 1;
    } __finally {
    }
    _set_se_translator(old);
    check(code == 1 && old == 0, "a translator is set and taken back");
}

static jmp_buf jump;
static NOINLINE void leap(int v) {
    Guard g(6);
    longjmp(jump, v);
}

static NOINLINE void jumping() {
    volatile int count = 0;
    int v = _setjmpex(jump);
    count++;
    if (v == 0) leap(5);
    check(v == 5 && count == 2 && TRACED(6, -6), "longjmp comes back with its value and unwinds on the way");
}

static NOINLINE int depth(int n, void **frames) {
    if (n == 0) return RtlCaptureStackBackTrace(0, 32, frames, 0);
    int r = depth(n - 1, frames);
    __asm__ volatile("" : "+r"(r));
    return r;
}

static NOINLINE void backtrace() {
    void *a[32], *b[32];
    int m = depth(2, a), n = depth(9, b);
    check(m >= 4 && n == m + 7 && b[2] == b[3] && a[0] == b[0], "a backtrace has one entry for each call");
}

static u32 thread_code;
static u32 __stdcall thrower(void *raw) {
    int sum = 0;
    for (int i = 0; i < 300; i++) {
        try {
            Counted c((int)(word)raw);
            throw c;
        } catch (Counted &c) {
            sum += c.v;
        }
    }
    return (u32)sum;
}

static volatile long thread_sum;
static u32 __stdcall thread_body(void *raw) {
    int sum = 0;
    for (int i = 0; i < 300; i++) {
        try {
            if (i & 1) throw (int)(word)raw;
            guarded(2);
            sum += 1;
        } catch (int v) {
            sum += v;
        }
    }
    __atomic_fetch_add(&thread_sum, sum, __ATOMIC_SEQ_CST);
    return 0;
}

static NOINLINE void threads() {
    void *h[4];
    for (word i = 0; i < 4; i++) h[i] = CreateThread(0, 0, (void *)thread_body, (void *)(i + 1), 0, 0);
    for (int i = 0; i < 4; i++) {
        WaitForSingleObject(h[i], 60000);
        CloseHandle(h[i]);
    }
    check(thread_sum == 4 * 150 + 150 * (1 + 2 + 3 + 4), "four threads throw and fault at the same time");
    thrower((void *)1);
    check(alive == 0, "three hundred objects were thrown and none is left");
}

static NOINLINE int deep(int n) {
    Guard g(0);
    trace_count = 0;
    if (n == 0) throw 3;
    return deep(n - 1) + 1;
}

static NOINLINE void long_way() {
    int r = 0;
    try {
        deep(500);
    } catch (int v) {
        r = v;
    }
    trace_count = 0;
    check(r == 3, "an exception crosses five hundred frames");
}

static int last_words;
static void on_segv(int sig) {
    last_words = sig;
    say("signal handler ran\r\n");
    ExitProcess(failures ? 1 : 12);
}

static long API unhandled(Pointers *p) {
    say(p->record->code == 0xC0000005 ? "unhandled filter ran\r\n" : "unhandled filter: wrong code\r\n");
    signal(11, (void *)on_segv);
    _seh_filter_exe(p->record->code, p);
    return 0;
}

extern "C" void entry() {
    faults();
    order();
    resuming();
    nested_filter();
    collided();
    noncontinuable();
    vectors();
    cxx_basic();
    cxx_nesting();
    through_the_host();
    mixed();
    translator();
    jumping();
    backtrace();
    threads();
    long_way();
    say(failures ? "except done with failures\r\n" : "except done failures=0\r\n");
    SetUnhandledExceptionFilter((void *)unhandled);
    read_at(0x60);
    ExitProcess(3);
}
