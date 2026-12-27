#include <cosmos/clock.hpp>
#include <cosmos/helm.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/mutex.hpp>
#include "host.hpp"

namespace helm {

bool register_table(const Table*) { return true; }
void print_error(Io&, const char*) {}

}

#ifndef FAR_HOST

namespace kheap {

void* alloc(usize bytes) { return desk_host_alloc(bytes); }
void free(void* p) { desk_host_free(p); }
void* alloc_zeroed(usize bytes) {
    void* p = desk_host_alloc(bytes);
    if (p) mem::zero(p, bytes);
    return p;
}

}

namespace orbital {

u64 self_token() { return 4; }
void mutex_wait(const u64*, u64) {}
void mutex_wake(const u64*) {}

}

namespace clock { u64 now_ms() { return desk_host_now(); } }

extern "C" {

usize strlen(const char* s) {
    usize n = 0;
    while (*const_cast<const volatile char*>(s + n)) ++n;
    return n;
}

int strcmp(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return static_cast<int>(static_cast<u8>(*a)) - static_cast<int>(static_cast<u8>(*b));
}

char* strstr(const char* hay, const char* needle) {
    for (;; ++hay) {
        u32 n = 0;
        while (needle[n] && hay[n] == needle[n]) ++n;
        if (!needle[n]) return const_cast<char*>(hay);
        if (!*hay) return nullptr;
    }
}

}

#endif
