#pragma once
#include "scan.hpp"
#include "vcrt.hpp"
#include "stdlib.hpp"

namespace pehost::ucrt {

using msvcrt::File;

constexpr u64 PRINTF_STANDARD_SNPRINTF = 2;
constexpr i32 ARGV_NONE = 0;
constexpr i32 ARGV_UNEXPANDED = 1;
constexpr i32 ARGV_EXPANDED = 2;

struct OnexitTable {
    void** first;
    void** last;
    void** end;
};

inline i32 g_argc_value = 0;
inline u16* g_wide_nothing[1] = { nullptr };
inline u16** g_wide_argv = g_wide_nothing;
inline bool g_wide_ready = false;
inline u16** g_wide_environment = g_wide_nothing;
inline bool g_wide_environment_ready = false;
inline i32 g_new_mode = 0;
inline void* g_invalid_parameter = nullptr;
inline i32 g_daylight = 0;
inline i32 g_timezone = 0;
inline char g_zone_name[] = "UTC";
inline char* g_tzname[2] = { g_zone_name, g_zone_name };
inline void* g_quick_exit[msvcrt::MAX_ONEXIT];
inline u32 g_quick_exit_count = 0;

inline void reset() {
    msvcrt::reset();
    reset_extra();
    msvcrt::reset_library();
    g_argc_value = 0;
    g_wide_ready = false;
    g_wide_argv = g_wide_nothing;
    g_wide_environment = g_wide_nothing;
    g_wide_environment_ready = false;
    g_new_mode = 0;
    g_invalid_parameter = nullptr;
    g_quick_exit_count = 0;
}

namespace detail {

inline i32 narrow_arguments() {
    if (!msvcrt::prepare_arguments()) return msvcrt::ERR_NOMEM;
    g_argc_value = static_cast<i32>(msvcrt::g_argc);
    return 0;
}

inline u16** wide_list(char* const* list) {
    u64 count = 0;
    u64 units = 0;
    for (; list[count]; ++count) units += msvcrt::detail::length_of(list[count]) + 1;
    u16** wide = static_cast<u16**>(g_world.heap.alloc((count + 1) * sizeof(u16*) + units * sizeof(u16)));
    if (!wide) return nullptr;
    u16* at = reinterpret_cast<u16*>(wide + count + 1);
    for (u64 i = 0; i < count; ++i) {
        wide[i] = at;
        at += codec::utf8_to_utf16(reinterpret_cast<const u8*>(list[i]), msvcrt::detail::length_of(list[i]), at, msvcrt::detail::length_of(list[i]), false);
        *at++ = 0;
    }
    wide[count] = nullptr;
    return wide;
}

inline i32 wide_environment() {
    if (g_wide_environment_ready) return 0;
    if (!msvcrt::prepare_environment()) return msvcrt::ERR_NOMEM;
    u16** list = wide_list(msvcrt::g_environment);
    if (!list) return msvcrt::ERR_NOMEM;
    g_wide_environment = list;
    g_wide_environment_ready = true;
    return 0;
}

inline i32 wide_arguments() {
    i32 r = narrow_arguments();
    if (r != 0) return r;
    if (g_wide_ready) return 0;
    u16** list = wide_list(msvcrt::g_argv);
    if (!list) return msvcrt::ERR_NOMEM;
    g_wide_argv = list;
    g_wide_ready = true;
    return 0;
}

inline bool standard_snprintf(u64 options) { return (options & PRINTF_STANDARD_SNPRINTF) != 0; }

}

PEHOST_CDECL inline File* __acrt_iob_func(u32 index) { return index < 3 ? &msvcrt::g_iob[index] : nullptr; }

PEHOST_CDECL inline i32 __stdio_common_vfprintf(u64, File* fp, const char* f, void*, fmt::VaList ap) { return msvcrt::print_to(fp, f, ap, fmt::Style::Universal); }

PEHOST_CDECL inline i32 __stdio_common_vfwprintf(u64, File*, const u16*, void*, fmt::VaList) {
    msvcrt::errno_ref() = msvcrt::ERR_INVAL;
    return -1;
}

PEHOST_CDECL inline i32 __stdio_common_vsprintf(u64 options, char* buffer, uptr count, const char* f, void*, fmt::VaList ap) {
    msvcrt::detail::BufferSink sink{ buffer, count, 0 };
    i64 r = fmt::format(sink, f, ap, fmt::Style::Universal);
    if (r < 0) {
        msvcrt::errno_ref() = msvcrt::ERR_INVAL;
        if (count) buffer[0] = 0;
        return -1;
    }
    u64 total = static_cast<u64>(r);
    if (detail::standard_snprintf(options)) {
        if (count) buffer[total < count ? total : count - 1] = 0;
        return static_cast<i32>(total);
    }
    if (total < count) buffer[total] = 0;
    return total > count ? -1 : static_cast<i32>(total);
}

PEHOST_CDECL inline i32 _configure_narrow_argv(i32 mode) {
    if (mode < ARGV_NONE || mode > ARGV_EXPANDED) return msvcrt::ERR_INVAL;
    if (mode == ARGV_NONE) {
        msvcrt::g_argc = 0;
        msvcrt::g_argv = msvcrt::g_nothing;
        msvcrt::g_args_ready = true;
        g_argc_value = 0;
        return 0;
    }
    return detail::narrow_arguments();
}

PEHOST_CDECL inline i32 _configure_wide_argv(i32 mode) {
    if (mode < ARGV_NONE || mode > ARGV_EXPANDED) return msvcrt::ERR_INVAL;
    if (mode == ARGV_NONE) {
        msvcrt::g_argc = 0;
        msvcrt::g_argv = msvcrt::g_nothing;
        msvcrt::g_args_ready = true;
        g_wide_argv = g_wide_nothing;
        g_wide_ready = true;
        g_argc_value = 0;
        return 0;
    }
    return detail::wide_arguments();
}

PEHOST_CDECL inline i32* __p___argc() {
    detail::narrow_arguments();
    return &g_argc_value;
}

PEHOST_CDECL inline char*** __p___argv() {
    detail::narrow_arguments();
    return &msvcrt::g_argv;
}

PEHOST_CDECL inline u16*** __p___wargv() {
    detail::wide_arguments();
    return &g_wide_argv;
}

PEHOST_CDECL inline char*** __p__environ() {
    msvcrt::prepare_environment();
    return &msvcrt::g_environment;
}

PEHOST_CDECL inline u16*** __p__wenviron() {
    detail::wide_environment();
    return &g_wide_environment;
}

PEHOST_CDECL inline char** _get_initial_narrow_environment() { return *__p__environ(); }

PEHOST_CDECL inline u16** _get_initial_wide_environment() { return *__p__wenviron(); }

PEHOST_CDECL inline i32 _initialize_narrow_environment() { return msvcrt::prepare_environment() ? 0 : -1; }

PEHOST_CDECL inline i32 _initialize_wide_environment() { return detail::wide_environment() == 0 ? 0 : -1; }

PEHOST_CDECL inline i32* __p__fmode() { return &msvcrt::g_fmode; }

PEHOST_CDECL inline i32* __p__commode() { return &msvcrt::g_commode; }

PEHOST_CDECL inline i32 _set_fmode(i32 mode) {
    if (mode != 0 && mode != 0x4000 && mode != 0x8000) return msvcrt::ERR_INVAL;
    msvcrt::g_fmode = mode;
    return 0;
}

PEHOST_CDECL inline i32 _get_fmode(i32* mode) {
    if (mode == nullptr) return msvcrt::ERR_INVAL;
    *mode = msvcrt::g_fmode;
    return 0;
}

PEHOST_CDECL inline void _set_app_type(i32 type) { msvcrt::g_app_type = type; }

PEHOST_CDECL inline i32 _set_new_mode(i32 mode) {
    if (mode != 0 && mode != 1) return -1;
    i32 old = g_new_mode;
    g_new_mode = mode;
    return old;
}

PEHOST_CDECL inline void* _set_invalid_parameter_handler(void* handler) {
    void* old = g_invalid_parameter;
    g_invalid_parameter = handler;
    return old;
}

PEHOST_CDECL inline i32 _configthreadlocale(i32) { return 0; }

PEHOST_CDECL inline i32 _crt_atexit(void* fn) { return msvcrt::_onexit(fn) ? 0 : -1; }

PEHOST_CDECL inline i32 _crt_at_quick_exit(void* fn) {
    if (g_quick_exit_count == msvcrt::MAX_ONEXIT) return -1;
    g_quick_exit[g_quick_exit_count++] = fn;
    return 0;
}

PEHOST_CDECL inline void _c_exit() {}

PEHOST_CDECL inline i32 _initialize_onexit_table(OnexitTable* table) {
    if (table == nullptr) return -1;
    table->first = table->last = table->end = nullptr;
    return 0;
}

PEHOST_CDECL inline i32 _register_onexit_function(OnexitTable* table, void* fn) {
    if (table == nullptr) return -1;
    if (table->last == table->end) {
        u64 used = static_cast<u64>(table->last - table->first);
        u64 grown = used ? used * 2 : 8;
        void** moved = static_cast<void**>(g_world.heap.resize(table->first, grown * sizeof(void*)));
        if (moved == nullptr) return -1;
        table->first = moved;
        table->last = moved + used;
        table->end = moved + grown;
    }
    *table->last++ = fn;
    return 0;
}

PEHOST_CDECL inline i32 _execute_onexit_table(OnexitTable* table) {
    if (table == nullptr) return -1;
    void** first = table->first;
    void** last = table->last;
    table->first = table->last = table->end = nullptr;
    while (last > first) {
        void* fn = *--last;
        if (fn) reinterpret_cast<void(PEHOST_CDECL*)()>(fn)();
    }
    if (first) g_world.heap.free(first);
    return 0;
}

PEHOST_CDECL inline void _fpreset() { asm volatile("fninit"); }

PEHOST_CDECL inline i32* __daylight() { return &g_daylight; }

PEHOST_CDECL inline i32* __timezone() { return &g_timezone; }

PEHOST_CDECL inline char** __tzname() { return g_tzname; }

PEHOST_CDECL inline void _tzset() {}

}

#ifdef __i386__
#include "old32.hpp"
#endif

namespace pehost {

inline const ImportTable* runtime_imports() {
#define PEHOST_SHARED(name) { "ucrtbase.dll", #name, reinterpret_cast<void*>(&msvcrt::name) }
#define PEHOST_UCRT(name) { "ucrtbase.dll", #name, reinterpret_cast<void*>(&ucrt::name) }
    static const Import items[] = {
        PEHOST_SHARED(_errno), PEHOST_SHARED(fwrite), PEHOST_SHARED(fputc), PEHOST_SHARED(fputs), PEHOST_SHARED(puts),
        PEHOST_SHARED(putchar), PEHOST_SHARED(fflush), PEHOST_SHARED(setvbuf), PEHOST_SHARED(malloc), PEHOST_SHARED(calloc), PEHOST_SHARED(free),
        PEHOST_SHARED(realloc), PEHOST_SHARED(memcpy), PEHOST_SHARED(memmove), PEHOST_SHARED(memset), PEHOST_SHARED(memcmp),
        PEHOST_SHARED(strlen), PEHOST_SHARED(wcscpy), PEHOST_SHARED(wcscat), PEHOST_SHARED(wcslen), PEHOST_SHARED(wcscmp), PEHOST_SHARED(wcsncmp), PEHOST_SHARED(_wcsicmp), PEHOST_SHARED(_wcsnicmp), PEHOST_SHARED(wcsspn), PEHOST_SHARED(wcscspn), PEHOST_SHARED(wcspbrk), PEHOST_SHARED(wcsncpy), PEHOST_SHARED(wcsncat), PEHOST_SHARED(strcmp), PEHOST_SHARED(strncmp), PEHOST_SHARED(_stricmp), PEHOST_SHARED(_strnicmp), PEHOST_SHARED(strcpy),
        PEHOST_SHARED(wcsnlen), PEHOST_SHARED(strcspn), PEHOST_SHARED(wcscpy_s), PEHOST_SHARED(_wcsdup), PEHOST_SHARED(islower),
        PEHOST_SHARED(isupper), PEHOST_SHARED(isspace), PEHOST_SHARED(tolower), PEHOST_SHARED(copysign), PEHOST_SHARED(frexp),
        PEHOST_SHARED(setlocale), PEHOST_SHARED(_wsetlocale), PEHOST_SHARED(fopen), PEHOST_SHARED(_wfopen), PEHOST_SHARED(fopen_s),
        PEHOST_SHARED(_fsopen), PEHOST_SHARED(_wfsopen), PEHOST_SHARED(fclose), PEHOST_SHARED(fread), PEHOST_SHARED(fgetc), PEHOST_SHARED(getchar), PEHOST_SHARED(fgets),
        { "ucrtbase.dll", "getc", reinterpret_cast<void*>(&msvcrt::fgetc) }, { "ucrtbase.dll", "putc", reinterpret_cast<void*>(&msvcrt::fputc) },
        PEHOST_SHARED(ungetc), PEHOST_SHARED(fgetwc), PEHOST_SHARED(ungetwc), PEHOST_SHARED(fputwc), PEHOST_SHARED(fseek), PEHOST_SHARED(_fseeki64),
        PEHOST_SHARED(ftell), PEHOST_SHARED(_ftelli64), PEHOST_SHARED(fgetpos), PEHOST_SHARED(fsetpos), PEHOST_SHARED(rewind), PEHOST_SHARED(feof),
        PEHOST_SHARED(ferror), PEHOST_SHARED(clearerr), PEHOST_SHARED(_lock_file), PEHOST_SHARED(_unlock_file), PEHOST_SHARED(_get_stream_buffer_pointers),
        PEHOST_SHARED(___lc_codepage_func), PEHOST_SHARED(___mb_cur_max_func),
        PEHOST_SHARED(strncpy), PEHOST_SHARED(strcat), PEHOST_SHARED(strchr), PEHOST_SHARED(strrchr), PEHOST_SHARED(strstr),
        PEHOST_SHARED(getenv), PEHOST_SHARED(strerror), PEHOST_SHARED(localeconv), PEHOST_SHARED(_onexit), PEHOST_SHARED(_cexit),
        PEHOST_SHARED(exit), PEHOST_SHARED(_exit), PEHOST_SHARED(abort), PEHOST_SHARED(signal), PEHOST_SHARED(_initterm),
        PEHOST_SHARED(_initterm_e), PEHOST_SHARED(_beginthreadex), PEHOST_SHARED(_endthreadex), PEHOST_SHARED(_beginthread), PEHOST_SHARED(_endthread),
#ifndef __i386__
        PEHOST_SHARED(__C_specific_handler),
#endif
        PEHOST_SHARED(__setusermatherr),
        PEHOST_UCRT(__acrt_iob_func), PEHOST_UCRT(__stdio_common_vfprintf), PEHOST_UCRT(__stdio_common_vfwprintf),
        PEHOST_UCRT(__stdio_common_vsprintf), PEHOST_UCRT(__stdio_common_vsscanf), PEHOST_UCRT(__stdio_common_vfscanf), PEHOST_UCRT(_configure_narrow_argv), PEHOST_UCRT(_configure_wide_argv),
        PEHOST_UCRT(__p___argc), PEHOST_UCRT(__p___argv), PEHOST_UCRT(__p___wargv), PEHOST_UCRT(__p__environ),
        PEHOST_UCRT(__p__wenviron), PEHOST_UCRT(_get_initial_narrow_environment), PEHOST_UCRT(_get_initial_wide_environment),
        PEHOST_UCRT(_initialize_narrow_environment), PEHOST_UCRT(_initialize_wide_environment), PEHOST_UCRT(__p__fmode),
        PEHOST_UCRT(__p__commode), PEHOST_UCRT(_set_fmode), PEHOST_UCRT(_get_fmode), PEHOST_UCRT(_set_app_type),
        PEHOST_UCRT(_set_new_mode), PEHOST_UCRT(_set_invalid_parameter_handler), PEHOST_UCRT(_configthreadlocale),
        PEHOST_UCRT(_crt_atexit), PEHOST_UCRT(_crt_at_quick_exit), PEHOST_UCRT(_c_exit), PEHOST_UCRT(_initialize_onexit_table),
        PEHOST_UCRT(_register_onexit_function), PEHOST_UCRT(_execute_onexit_table), PEHOST_UCRT(_fpreset), PEHOST_UCRT(__daylight),
        PEHOST_UCRT(__timezone), PEHOST_UCRT(__tzname), PEHOST_UCRT(_tzset),
        PEHOST_UCRT(strtod), PEHOST_UCRT(strtof), PEHOST_UCRT(wcstod), PEHOST_UCRT(wcstof), PEHOST_UCRT(pow), PEHOST_UCRT(powf),
        PEHOST_UCRT(lgamma), PEHOST_UCRT(lgammaf), PEHOST_UCRT(lgammal), PEHOST_UCRT(_dclass), PEHOST_UCRT(_fdclass), PEHOST_UCRT(_dsign),
        PEHOST_UCRT(_fdsign), PEHOST_UCRT(__pctype_func), PEHOST_UCRT(___lc_collate_cp_func), PEHOST_UCRT(___lc_locale_name_func), PEHOST_UCRT(__strncnt), PEHOST_UCRT(_lock_locales),
        PEHOST_UCRT(_unlock_locales), PEHOST_UCRT(_Getdays), PEHOST_UCRT(_Getmonths), PEHOST_UCRT(_W_Getdays), PEHOST_UCRT(_W_Getmonths), PEHOST_UCRT(_Gettnames),
        PEHOST_UCRT(_W_Gettnames), PEHOST_UCRT(_Strftime), PEHOST_UCRT(_Wcsftime), PEHOST_UCRT(strftime), PEHOST_UCRT(wcsftime), PEHOST_UCRT(__stdio_common_vsprintf_s),
        PEHOST_UCRT(_set_new_handler), PEHOST_UCRT(_callnewh), PEHOST_UCRT(set_terminate), PEHOST_UCRT(_get_terminate), PEHOST_UCRT(terminate), PEHOST_UCRT(_seh_filter_dll), PEHOST_UCRT(_seh_filter_exe),
        PEHOST_UCRT(rand_s), PEHOST_UCRT(_wchdir), PEHOST_UCRT(_wgetcwd), PEHOST_UCRT(_wremove), PEHOST_UCRT(_wrmdir), PEHOST_UCRT(_wrename),
    };
#undef PEHOST_SHARED
#undef PEHOST_UCRT
    static const ImportTable table{ items, sizeof(items) / sizeof(items[0]),
#ifdef __i386__
                                    old_table()
#else
                                    msvcrt::library_table()
#endif
    };
    return &table;
}

}
