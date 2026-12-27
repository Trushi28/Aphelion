#pragma once

asm(R"(
.text
.macro PEHOST_ONE name, target
.globl \name
.type \name,@function
\name:
    subl $12, %esp
    fstpl (%esp)
    call \target
    addl $12, %esp
    ret
.size \name, .-\name
.endm
.macro PEHOST_TWO name, target
.globl \name
.type \name,@function
\name:
    subl $20, %esp
    fstpl 8(%esp)
    fstpl (%esp)
    call \target
    addl $20, %esp
    ret
.size \name, .-\name
.endm
PEHOST_ONE CiSqrtEntry, pehost_sqrt
PEHOST_ONE CiExpEntry, pehost_exp
PEHOST_ONE CiLogEntry, pehost_log
PEHOST_ONE CiLog10Entry, pehost_log10
PEHOST_TWO CiPowEntry, pehost_pow
PEHOST_TWO CiFmodEntry, pehost_fmod

.globl FtolEntry
.type FtolEntry,@function
FtolEntry:
    subl $12, %esp
    fnstcw 8(%esp)
    movw 8(%esp), %ax
    orw $0x0C00, %ax
    movw %ax, 10(%esp)
    fldcw 10(%esp)
    fistpll (%esp)
    fldcw 8(%esp)
    movl (%esp), %eax
    movl 4(%esp), %edx
    addl $12, %esp
    ret
.size FtolEntry, .-FtolEntry
)");

extern "C" {
void CiSqrtEntry();
void CiExpEntry();
void CiLogEntry();
void CiLog10Entry();
void CiPowEntry();
void CiFmodEntry();
void FtolEntry();
__attribute__((used)) inline double pehost_sqrt(double x) { return pehost::msvcrt::sqrt(x); }
__attribute__((used)) inline double pehost_exp(double x) { return pehost::msvcrt::exp(x); }
__attribute__((used)) inline double pehost_log(double x) { return pehost::msvcrt::log(x); }
__attribute__((used)) inline double pehost_log10(double x) { return pehost::msvcrt::log10(x); }
__attribute__((used)) inline double pehost_pow(double x, double y) { return pehost::ucrt::pow(x, y); }
__attribute__((used)) inline double pehost_fmod(double x, double y) { return pehost::msvcrt::fmod(x, y); }
}

namespace pehost::msvcrt {

inline i32 g_adjust_fdiv = 0;

PEHOST_CDECL inline File* __p__iob() { return g_iob; }

PEHOST_CDECL inline char*** __p___initenv() { return &g_initenv; }

PEHOST_CDECL inline i32 time(i32* out) {
    const i32 now = static_cast<i32>(_time64(nullptr));
    if (out) *out = now;
    return now;
}

PEHOST_CDECL inline ucrt::Tm* gmtime(const i32* t) {
    const i64 wide = t ? *t : -1;
    return _gmtime64(&wide);
}

PEHOST_CDECL inline i32 mktime(ucrt::Tm* t) {
    const i64 wide = _mktime64(t);
    return wide > 0x7FFFFFFF ? -1 : static_cast<i32>(wide);
}

PEHOST_CDECL inline double difftime(i32 end, i32 start) { return static_cast<double>(end) - start; }

}

namespace pehost {

inline const ImportTable* old_table() {
#define PEHOST_OLD(name) { "msvcrt.dll", #name, reinterpret_cast<void*>(&msvcrt::name) }
#define PEHOST_SINCE(name, function) { "msvcrt.dll", name, reinterpret_cast<void*>(&function) }
#define PEHOST_WIDE_TIME(name, function) { "msvcrt.dll", name, reinterpret_cast<void*>(&msvcrt::function) }, { "ucrtbase.dll", name, reinterpret_cast<void*>(&msvcrt::function) }
    static const Import items[] = {
        PEHOST_OLD(__p__iob), PEHOST_OLD(__p___initenv), PEHOST_SINCE("__p__fmode", ucrt::__p__fmode), PEHOST_SINCE("__p__commode", ucrt::__p__commode),
        PEHOST_SINCE("__p__environ", ucrt::__p__environ), PEHOST_SINCE("__p__wenviron", ucrt::__p__wenviron), PEHOST_SINCE("__p___argc", ucrt::__p___argc),
        PEHOST_SINCE("__p___argv", ucrt::__p___argv), PEHOST_SINCE("__p___wargv", ucrt::__p___wargv), PEHOST_SINCE("_adjust_fdiv", msvcrt::g_adjust_fdiv),
        PEHOST_SINCE("_CIsqrt", CiSqrtEntry), PEHOST_SINCE("_CIexp", CiExpEntry), PEHOST_SINCE("_CIlog", CiLogEntry), PEHOST_SINCE("_CIlog10", CiLog10Entry),
        PEHOST_SINCE("_CIpow", CiPowEntry), PEHOST_SINCE("_CIfmod", CiFmodEntry), PEHOST_SINCE("_ftol", FtolEntry), PEHOST_SINCE("_ftol2", FtolEntry),
        PEHOST_OLD(time), PEHOST_OLD(gmtime), PEHOST_OLD(mktime), PEHOST_OLD(difftime), PEHOST_SINCE("localtime", msvcrt::gmtime),
        PEHOST_WIDE_TIME("_time32", time), PEHOST_WIDE_TIME("_gmtime32", gmtime), PEHOST_WIDE_TIME("_localtime32", gmtime),
        PEHOST_WIDE_TIME("_mktime32", mktime), PEHOST_WIDE_TIME("_difftime32", difftime),
    };
#undef PEHOST_OLD
#undef PEHOST_SINCE
#undef PEHOST_WIDE_TIME
    static const ImportTable table{ items, sizeof(items) / sizeof(items[0]), msvcrt::library_table() };
    return &table;
}

}
