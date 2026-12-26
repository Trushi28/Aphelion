typedef unsigned int u32;
typedef unsigned long long u64;

extern "C" {
__declspec(dllimport) void *GetStdHandle(u32);
__declspec(dllimport) int WriteFile(void *, const void *, u32, u32 *, void *);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(u32);
__declspec(dllimport) void *CreateThread(void *, u64, void *, void *, u32, u32 *);
__declspec(dllimport) u32 WaitForSingleObject(void *, u32);
__declspec(dllimport) int CloseHandle(void *);
__declspec(dllimport) int strcmp(const char *, const char *);
__declspec(dllimport) int _Mtx_init_in_situ(void *, int);
__declspec(dllimport) int _Mtx_lock(void *);
__declspec(dllimport) int _Mtx_unlock(void *);
__declspec(dllimport) int _initialize_onexit_table(void *);
int _fltused = 0;
}

__asm__(".section .rdata,\"dr\"\n.globl \"??_7type_info@@6B@\"\n.p2align 3\n\"??_7type_info@@6B@\":\n.quad 0, 0\n.text\n");

void operator delete(void *) noexcept {}
void operator delete(void *, u64) noexcept {}

struct _Mbstatet;

namespace std {

template <class E> struct char_traits;
template <class S> class fpos;
class locale;

class exception {
public:
    exception(const exception &);
    virtual ~exception() noexcept;
    virtual const char *what() const;
    const char *text;
    bool owned;
};

class ios_base {
public:
    virtual ~ios_base() noexcept;
    void exceptions(int);
};

template <class E, class T = char_traits<E>> class basic_streambuf {
public:
    virtual ~basic_streambuf() noexcept;
    virtual void _Lock();
    virtual void _Unlock();

protected:
    basic_streambuf();
    virtual int overflow(int);
    virtual int pbackfail(int);
    virtual long long showmanyc();
    virtual int underflow();
    virtual int uflow();
    virtual long long xsgetn(E *, long long);
    virtual long long xsputn(const E *, long long);
    virtual fpos<_Mbstatet> seekoff(long long, int, int);
    virtual fpos<_Mbstatet> seekpos(fpos<_Mbstatet>, int);
    virtual basic_streambuf *setbuf(E *, long long);
    virtual int sync();
    virtual void imbue(const locale &);
    void *fields[12];
};

template <class S> class fpos {
public:
    long long a, b;
    S *c;
};

template <class E, class T = char_traits<E>> class basic_ios : public ios_base {
public:
    void clear(int, bool);
    basic_streambuf<E, T> *rdbuf(basic_streambuf<E, T> *);
};

template <class E, class T = char_traits<E>> class basic_ostream : virtual public basic_ios<E, T> {
public:
    basic_ostream &operator<<(int);
    basic_ostream &operator<<(double);
    basic_ostream &operator<<(bool);
    basic_ostream &operator<<(unsigned long long);
    basic_ostream &operator<<(const void *);
    basic_ostream &flush();
};

template <class E, class T = char_traits<E>> class basic_istream : virtual public basic_ios<E, T> {
public:
    basic_istream &operator>>(int &);
    basic_istream &operator>>(double &);
};

extern __declspec(dllimport) basic_ostream<char> cout;
extern __declspec(dllimport) basic_istream<char> cin;

[[noreturn]] void __cdecl _Xlength_error(const char *);
[[noreturn]] void __cdecl _Xout_of_range(const char *);
[[noreturn]] void __cdecl _Xbad_alloc();
[[noreturn]] void __cdecl _Throw_Cpp_error(int);

}

void __cdecl __ExceptionPtrCreate(void *);
void __cdecl __ExceptionPtrDestroy(void *);
void __cdecl __ExceptionPtrCopy(void *, const void *);
void __cdecl __ExceptionPtrCurrentException(void *);
[[noreturn]] void __cdecl __ExceptionPtrRethrow(const void *);
bool __cdecl __ExceptionPtrToBool(const void *);

#define NOINLINE __declspec(noinline)

static int failures;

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

static char collected[512];
static u32 collected_count;

static NOINLINE bool collected_is(const char *want) {
    collected[collected_count] = 0;
    collected_count = 0;
    bool same = strcmp(collected, want) == 0;
    if (!same) {
        say("got ");
        say(collected);
        say("\r\n");
    }
    return same;
}

class Collector : public std::basic_streambuf<char> {
public:
    ~Collector() noexcept override {}

protected:
    int overflow(int c) override {
        if (c != -1 && collected_count + 1 < sizeof(collected)) collected[collected_count++] = (char)c;
        return c == -1 ? 0 : c;
    }
};

class Refuser : public std::basic_streambuf<char> {
public:
    ~Refuser() noexcept override {}

protected:
    int overflow(int) override { throw 1234; }
};

class Source : public std::basic_streambuf<char> {
public:
    const char *at;
    ~Source() noexcept override {}

protected:
    int underflow() override { return *at ? (unsigned char)*at : -1; }
    int uflow() override { return *at ? (unsigned char)*at++ : -1; }
};

static NOINLINE void numbers() {
    Collector c;
    auto *old = std::cout.rdbuf(&c);
    std::cout << 12345 << -7 << true << 18446744073709551615ull;
    check(collected_is("12345-7118446744073709551615"), "integers");
    std::cout << 3.25 << 1e100 << -0.001 << 1.0 / 3;
    check(collected_is("3.251e+100-0.0010.333333"), "doubles");
    std::cout.rdbuf(old);
}

static NOINLINE void reading() {
    Source s;
    s.at = "  42 -6.5e2 x";
    auto *old = std::cin.rdbuf(&s);
    int a = 0, b = 9;
    double d = 0;
    std::cin >> a >> d;
    check(a == 42 && d == -650.0, "an int and a double are read back");
    std::cin >> b;
    check(b == 0, "something that is not a number is zero");
    std::cin.rdbuf(old);
}

static NOINLINE void inside_the_library() {
    Refuser r;
    auto *old = std::cout.rdbuf(&r);
    int got = 0;
    try {
        std::cout << 5;
    } catch (...) {
        got = 1;
    }
    check(got == 0, "the library catches what the buffer throws");
    std::cout.clear(0, false);
    std::cout.exceptions(4);
    try {
        std::cout << 6;
    } catch (int v) {
        got = v;
    }
    check(got == 1234, "and throws it again when asked to");
    std::cout.exceptions(0);
    std::cout.clear(0, false);
    std::cout.exceptions(4);
    got = 0;
    try {
        std::cout.clear(4, false);
    } catch (std::exception &e) {
        got = strcmp(e.what(), "ios_base::badbit set: iostream stream error") == 0 ? 1 : 2;
    }
    check(got == 1, "ios_base::failure says which bit was set");
    std::cout.exceptions(0);
    std::cout.clear(0, false);
    std::cout.rdbuf(old);
}

static NOINLINE const char *thrown_by(int which, char *out) {
    try {
        switch (which) {
            case 0: std::_Xlength_error("too long");
            case 1: std::_Xout_of_range("too far");
            case 2: std::_Xbad_alloc();
            case 3: std::_Throw_Cpp_error(5);
        }
    } catch (std::exception &e) {
        const char *t = e.what();
        int i = 0;
        for (; t[i] && i < 60; i++) out[i] = t[i];
        out[i] = 0;
    }
    return out;
}

static NOINLINE void library_errors() {
    char text[64];
    check(strcmp(thrown_by(0, text), "too long") == 0, "std::length_error from the library");
    check(strcmp(thrown_by(1, text), "too far") == 0, "std::out_of_range from the library");
    check(strcmp(thrown_by(2, text), "bad allocation") == 0, "std::bad_alloc from the library");
    check(thrown_by(3, text)[0] != 0, "std::system_error from the library");
}

static int alive;
struct Thing {
    int v;
    NOINLINE Thing(int x) : v(x) { alive++; }
    NOINLINE Thing(const Thing &t) : v(t.v) { alive++; }
    NOINLINE ~Thing() { alive--; }
};

static NOINLINE void kept_exceptions() {
    void *kept[2], *copy[2];
    __ExceptionPtrCreate(kept);
    check(!__ExceptionPtrToBool(kept), "an exception_ptr starts empty");
    try {
        throw Thing(31);
    } catch (Thing &) {
        __ExceptionPtrDestroy(kept);
        __ExceptionPtrCurrentException(kept);
    }
    check(__ExceptionPtrToBool(kept) && alive == 1, "std::current_exception keeps a copy");
    __ExceptionPtrCopy(copy, kept);
    int got = 0;
    for (int i = 0; i < 2; i++) {
        try {
            __ExceptionPtrRethrow(copy);
        } catch (Thing &t) {
            got += t.v;
        }
    }
    check(got == 62 && alive == 1, "std::rethrow_exception throws it as often as asked");
    __ExceptionPtrDestroy(copy);
    __ExceptionPtrDestroy(kept);
    check(alive == 0, "the last exception_ptr destroys it");
}

static __declspec(align(16)) char mutex[128];
static int counter;

static u32 __stdcall count_up(void *) {
    for (int i = 0; i < 2000; i++) {
        _Mtx_lock(mutex);
        int v = counter;
        if (i % 50 == 0) {
            try {
                std::_Xout_of_range("in a thread");
            } catch (std::exception &) {
                v++;
            }
        } else {
            v++;
        }
        counter = v;
        _Mtx_unlock(mutex);
    }
    return 0;
}

static NOINLINE void threads() {
    void *h[4];
    _Mtx_init_in_situ(mutex, 1);
    for (int i = 0; i < 4; i++) h[i] = CreateThread(0, 0, (void *)count_up, 0, 0, 0);
    for (int i = 0; i < 4; i++) {
        WaitForSingleObject(h[i], 60000);
        CloseHandle(h[i]);
    }
    check(counter == 8000, "std::mutex keeps four threads apart while they throw");
}

extern "C" void entry() {
    numbers();
    reading();
    inside_the_library();
    library_errors();
    kept_exceptions();
    threads();
    std::cout << 20261222;
    std::cout.flush();
    say(failures ? "\r\nstdcxx done with failures\r\n" : "\r\nstdcxx done failures=0\r\n");
    ExitProcess(failures ? 1 : 0);
}
