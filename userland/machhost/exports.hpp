#pragma once
#include "kinds.hpp"

namespace mach {

inline constinit u64 g_guard = 0;
inline constinit void* g_foundation[32] = {};
inline constinit const RuneLocale* g_runes_now = &g_runes;

#define MACH_AS(NAME, WHAT) { NAME, reinterpret_cast<const void*>(&WHAT) }
#define MACH_F(WHAT) { "_" #WHAT, reinterpret_cast<const void*>(&WHAT) }
#define MACH_2(WHAT, SUFFIX) { "_" #WHAT, reinterpret_cast<const void*>(&WHAT) }, { "_" #WHAT SUFFIX, reinterpret_cast<const void*>(&WHAT) }
#define MACH_I(WHAT) MACH_2(WHAT, "$INODE64")
#define MACH_X(WHAT) MACH_2(WHAT, "$DARWIN_EXTSN")
#define MACH_N(WHAT) MACH_2(WHAT, "$NOCANCEL")
#define MACH_CHK(WHAT) { "___" #WHAT "_chk", reinterpret_cast<const void*>(&WHAT##_chk) }
#define MACH_R(WHAT) MACH_F(WHAT), MACH_F(WHAT##f), MACH_F(WHAT##l)

const dyld::Export g_exports[] = {
#include "exports.inc"
#include "frameworks.inc"
};

constexpr u32 EXPORTS = sizeof(g_exports) / sizeof(g_exports[0]);
constexpr u32 EXPORT_SLOTS = 8192;
static_assert(EXPORTS * 2 < EXPORT_SLOTS);
inline constinit u16 g_export_slot[EXPORT_SLOTS] = {};

inline u32 hash_name(const char* name) {
    u32 h = 2166136261u;
    for (; *name; ++name) h = (h ^ static_cast<u8>(*name)) * 16777619u;
    return h ^ h >> 15;
}

inline bool index_exports() {
    for (u32 i = 0; i < EXPORTS; ++i) {
        u32 at = hash_name(g_exports[i].name) % EXPORT_SLOTS;
        while (g_export_slot[at]) {
            if (strcmp(g_exports[g_export_slot[at] - 1].name, g_exports[i].name) == 0) return false;
            at = (at + 1) % EXPORT_SLOTS;
        }
        g_export_slot[at] = static_cast<u16>(i + 1);
    }
    return true;
}

inline const void* dyld::find_system(const char* name) {
    for (u32 at = hash_name(name) % EXPORT_SLOTS; g_export_slot[at]; at = (at + 1) % EXPORT_SLOTS) {
        const Export& e = g_exports[g_export_slot[at] - 1];
        if (strcmp(e.name, name) == 0) return e.address;
    }
    if (const void* at = oc::class_symbol(name)) return at;
    for (const oc::Constant* c = oc::g_constants; c; c = c->next)
        if (*name == '_' && strcmp(c->name, name + 1) == 0) return &c->value;
    return nullptr;
}

}
