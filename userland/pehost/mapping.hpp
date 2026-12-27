#pragma once
#include "threads.hpp"
#include "win32x.hpp"

namespace pehost {

constexpr u32 ERROR_FILE_INVALID = 1006;
constexpr u32 ERROR_MAPPED_ALIGNMENT = 1132;
constexpr u32 ERROR_INVALID_ADDRESS = 487;

struct SystemInfo {
    u16 architecture;
    u16 reserved;
    u32 page_size;
    uptr lowest;
    uptr highest;
    uptr processor_mask;
    u32 processors;
    u32 processor_type;
    u32 granularity;
    u16 level;
    u16 revision;
};

struct MemoryStatus {
    u32 length;
    u32 load;
    u64 total_physical;
    u64 free_physical;
    u64 total_page_file;
    u64 free_page_file;
    u64 total_virtual;
    u64 free_virtual;
    u64 free_extended;
};

struct SystemTime {
    u16 year, month, weekday, day, hour, minute, second, milliseconds;
};

static_assert(sizeof(SystemInfo) == (sizeof(void*) == 8 ? 48 : 36) && sizeof(MemoryStatus) == 64 && sizeof(SystemTime) == 16);

namespace mapping {

constexpr u32 MAX_MAPPINGS = 32;
constexpr u32 MAX_VIEWS = 64;
constexpr u32 SEC_COMMIT = 0x8000000;
constexpr u32 SEC_RESERVE = 0x4000000;
constexpr u32 MAP_COPY = 1;
constexpr u32 MAP_WRITE = 2;
constexpr u32 MAP_READ = 4;
constexpr u32 MAP_EXECUTE = 0x20;
constexpr i64 NO_FILE = -1;

struct Mapping {
    bool used;
    u64 share;
    u64 bytes;
    u32 protect;
    i64 file;
    bool remove;
    char path[256];
};

struct View {
    u64 base;
    u64 offset;
    u64 bytes;
    i32 object;
    bool writes;
};

struct State {
    Mapping items[MAX_MAPPINGS];
    View views[MAX_VIEWS];
};

inline State g_maps;

inline Mapping* mapping_of(const sync::Object& o) { return &g_maps.items[o.count]; }

inline Mapping* holder_of(i64 platform) {
    for (Mapping& m : g_maps.items)
        if (m.used && m.file == platform) return &m;
    return nullptr;
}

inline bool keep_file(i64 platform, const char* remove) {
    Mapping* m = holder_of(platform);
    if (!m) return false;
    if (remove) {
        m->remove = true;
        detail::copy_text(m->path, sizeof(m->path), remove);
    }
    return true;
}

inline bool still_open(i64 platform) {
    for (const OpenFile& f : g_extra.files)
        if (f.used && f.work && f.platform == platform) return true;
    return false;
}

inline void release(u32 index) {
    Mapping& m = g_maps.items[index];
    if (!m.used) return;
    g_runtime->share_close(m.share);
    m.used = false;
    if (m.file != NO_FILE && !still_open(m.file) && !keep_file(m.file, m.remove ? m.path : nullptr)) {
        g_runtime->fs_close(m.file);
        if (m.remove) g_runtime->fs_remove(m.path, 0);
    }
    m = Mapping{};
}

inline View* view_at(u64 address) {
    for (View& v : g_maps.views)
        if (v.base && address >= v.base && address - v.base < memory::up(v.bytes, memory::PAGE_BYTES)) return &v;
    return nullptr;
}

inline bool write_back(const View& v, u64 from, u64 bytes) {
    const Mapping& m = *mapping_of(objects::table().items[v.object]);
    if (!v.writes || m.file == NO_FILE) return true;
    if (from >= v.bytes) return true;
    if (bytes == 0 || bytes > v.bytes - from) bytes = v.bytes - from;
    return fsys::write_at(m.file, v.offset + from, reinterpret_cast<const void*>(v.base + from), bytes) == static_cast<i64>(bytes);
}

inline void flush_all() {
    sync::Host guard;
    for (const View& v : g_maps.views)
        if (v.base) write_back(v, 0, 0);
}

inline bool fill(u64 share, u64 bytes, bool (*read)(void* context, u64 offset, void* buffer, u64 length), void* context) {
    u64 at = 0;
    if (memory::place_view(0, share, 0, bytes, memory::PAGE_READWRITE, &at) != 0) return false;
    bool ok = read(context, 0, reinterpret_cast<void*>(at), bytes);
    memory::release(at, memory::Kind::Mapped);
    return ok;
}

inline bool read_file(void* context, u64 offset, void* buffer, u64 length) {
    const OpenFile* f = static_cast<const OpenFile*>(context);
    u64 want = offset < f->size ? f->size - offset : 0;
    if (want > length) want = length;
    u64 got = 0;
    while (got < want) {
        u8* to = static_cast<u8*>(buffer) + got;
        i64 n = f->work ? g_runtime->fs_read(f->platform, offset + got, to, want - got) : g_runtime->file_read(f->platform, offset + got, to, want - got);
        if (n <= 0) return false;
        got += static_cast<u64>(n);
    }
    return true;
}

inline bool read_memory(void* context, u64, void* buffer, u64 length) {
    __builtin_memcpy(buffer, context, length);
    return true;
}

inline u64 create(u64 file, u32 protect, u64 bytes, const char* name) {
    u32 kind = protect & 0xFF;
    u32 flags = protect & ~0xFFu;
    memory::Decoded d;
    if (kind == memory::PAGE_NOACCESS || kind == memory::PAGE_EXECUTE || !memory::decode(kind, &d) || (flags & ~(SEC_COMMIT | SEC_RESERVE)) != 0) {
        set_last_error(flags & ~(SEC_COMMIT | SEC_RESERVE) ? ERROR_NOT_SUPPORTED : ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (!g_runtime->share_create) {
        set_last_error(ERROR_NOT_SUPPORTED);
        return 0;
    }
    sync::Host guard;
    if (name && name[0]) {
        bool wrong = false;
        i32 found = objects::find_named(sync::OBJ_MAPPING, name, &wrong);
        if (found >= 0) {
            u64 handle = wrong ? 0 : objects::handle_for(found);
            set_last_error(wrong ? ERROR_INVALID_HANDLE : (handle ? ERROR_ALREADY_EXISTS : ERROR_NOT_ENOUGH_MEMORY));
            return handle;
        }
    }
    OpenFile* f = nullptr;
    bool writes = kind == memory::PAGE_READWRITE || kind == memory::PAGE_EXECUTE_READWRITE;
    if (file != INVALID_HANDLE) {
        f = detail::file_of(file);
        if (!f || f->directory) {
            set_last_error(ERROR_INVALID_HANDLE);
            return 0;
        }
        if (writes && !f->writable) {
            set_last_error(ERROR_ACCESS_DENIED);
            return 0;
        }
        win32::refresh_size(f);
        if (bytes == 0) bytes = f->size;
        if (bytes == 0) {
            set_last_error(ERROR_FILE_INVALID);
            return 0;
        }
        if (bytes > f->size && !writes) {
            set_last_error(ERROR_NOT_ENOUGH_MEMORY);
            return 0;
        }
    }
    if (bytes == 0 || bytes > memory::PIECE) {
        set_last_error(bytes == 0 ? ERROR_INVALID_PARAMETER : ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    u32 slot = 0;
    while (slot < MAX_MAPPINGS && g_maps.items[slot].used) ++slot;
    if (slot == MAX_MAPPINGS) {
        set_last_error(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    i64 kept = NO_FILE;
    if (f && writes) {
        kept = f->platform;
        if (bytes > f->size) {
            i64 grown = g_runtime->fs_resize(kept, bytes);
            if (grown < 0) {
                set_last_error(fsys::translate(grown, fsys::E_DISK_FULL));
                return 0;
            }
            f->size = bytes;
        }
    }
    u64 share = 0;
    u32 error = 0;
    if (!g_runtime->share_create(memory::up(bytes, memory::PAGE_BYTES), &share)) error = memory::E_COMMITMENT;
    else if (f && !fill(share, bytes, &read_file, f)) error = ERROR_ACCESS_DENIED;
    i32 index = error ? -1 : objects::allocate(sync::OBJ_MAPPING, name);
    if (index >= 0) {
        g_maps.items[slot] = Mapping{ true, share, bytes, kind, kept, false, {} };
        objects::table().items[index].count = static_cast<i32>(slot);
        u64 handle = objects::handle_for(index);
        if (handle) {
            set_last_error(0);
            return handle;
        }
        objects::table().items[index] = sync::Object{};
        g_maps.items[slot] = Mapping{};
    }
    if (share) g_runtime->share_close(share);
    set_last_error(error ? error : ERROR_NOT_ENOUGH_MEMORY);
    return 0;
}

inline u64 map(u64 handle, u32 access, u64 offset, u64 bytes, u64 wanted) {
    sync::Host guard;
    i32 index = -1;
    sync::Object* o = objects::resolve(handle, &index);
    if (!o || o->kind != sync::OBJ_MAPPING) {
        set_last_error(ERROR_INVALID_HANDLE);
        return 0;
    }
    const Mapping& m = *mapping_of(*o);
    if (offset % memory::GRAIN != 0) {
        set_last_error(ERROR_MAPPED_ALIGNMENT);
        return 0;
    }
    if (offset >= m.bytes || bytes > memory::up(m.bytes, memory::PAGE_BYTES) - offset) {
        set_last_error(ERROR_ACCESS_DENIED);
        return 0;
    }
    if (bytes == 0 || bytes > m.bytes - offset) bytes = m.bytes - offset;
    bool writes = (access & MAP_WRITE) != 0;
    bool copies = !writes && (access & MAP_COPY) != 0;
    bool executes = (access & MAP_EXECUTE) != 0;
    memory::Decoded had;
    memory::decode(m.protect, &had);
    bool may_write = m.protect == memory::PAGE_READWRITE || m.protect == memory::PAGE_EXECUTE_READWRITE;
    bool may_execute = had.dual || (had.native & memory::NATIVE_EXEC) != 0;
    if ((access & (MAP_COPY | MAP_WRITE | MAP_READ | MAP_EXECUTE)) == 0 || (writes && !may_write) || (executes && !may_execute)) {
        set_last_error((access & 0x27) == 0 ? ERROR_INVALID_PARAMETER : ERROR_ACCESS_DENIED);
        return 0;
    }
    View* v = nullptr;
    for (View& each : g_maps.views)
        if (!v && each.base == 0) v = &each;
    if (!v) {
        set_last_error(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    u32 protect = writes ? memory::PAGE_READWRITE : (copies ? memory::PAGE_WRITECOPY : memory::PAGE_READONLY);
    if (executes) protect = protect << 4;
    u64 at = 0;
    u32 error = 0;
    if (copies) {
        u64 source = 0;
        u64 share = 0;
        error = memory::place_view(0, m.share, offset, bytes, memory::PAGE_READONLY, &source);
        if (error == 0) {
            u64 span = memory::up(bytes, memory::PAGE_BYTES);
            if (!g_runtime->share_create(span, &share) || !fill(share, span, &read_memory, reinterpret_cast<void*>(source))) error = memory::E_COMMITMENT;
            memory::release(source, memory::Kind::Mapped);
            if (error == 0) error = memory::place_view(wanted, share, 0, bytes, protect, &at);
            if (share) g_runtime->share_close(share);
        }
    } else {
        error = memory::place_view(wanted, m.share, offset, bytes, protect, &at);
    }
    if (error) {
        set_last_error(error);
        return 0;
    }
    *v = View{ at, offset, bytes, index, writes };
    ++o->refs;
    return at;
}

}

namespace win32 {

PEHOST_WINAPI inline void* VirtualAlloc(void* address, uptr bytes, u32 type, u32 protect) {
    constexpr u32 COMMIT = 0x1000, RESERVE = 0x2000, RESET = 0x80000, RESET_UNDO = 0x1000000, TOP_DOWN = 0x100000;
    u64 wanted = reinterpret_cast<u64>(address);
    memory::Decoded d;
    if ((type & (RESET | RESET_UNDO)) != 0) {
        memory::Shown shown;
        bool known = bytes != 0 && (type == RESET || type == RESET_UNDO) && memory::query(wanted, &shown) && shown.state == memory::SHOWN_COMMIT;
        if (known) return address;
        set_last_error(bytes == 0 || (type != RESET && type != RESET_UNDO) ? ERROR_INVALID_PARAMETER : ERROR_INVALID_ADDRESS);
        return nullptr;
    }
    if (bytes == 0 || wanted + bytes < wanted || (type & (COMMIT | RESERVE)) == 0 || !memory::decode(protect, &d) || (protect & 0xFF) == memory::PAGE_WRITECOPY ||
        (protect & 0xFF) == memory::PAGE_EXECUTE_WRITECOPY) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return nullptr;
    }
    if ((type & ~(COMMIT | RESERVE | TOP_DOWN)) != 0 || !g_runtime->place) {
        set_last_error(ERROR_NOT_SUPPORTED);
        return nullptr;
    }
    u64 base = 0;
    u32 error = 0;
    bool fresh = (type & RESERVE) != 0 || address == nullptr;
    if (fresh) {
        error = memory::reserve(wanted, bytes, protect, &base);
        if (error == 0 && (type & COMMIT)) {
            u64 lo = wanted ? memory::down(wanted, memory::PAGE_BYTES) : base;
            error = memory::commit(lo, memory::up((wanted ? wanted : base) + bytes, memory::PAGE_BYTES), protect);
            if (error) memory::release(base, memory::Kind::Private);
        }
    } else {
        base = memory::down(wanted, memory::PAGE_BYTES);
        error = memory::commit(base, memory::up(wanted + bytes, memory::PAGE_BYTES), protect);
    }
    if (error) {
        set_last_error(error);
        return nullptr;
    }
    return reinterpret_cast<void*>(base);
}

PEHOST_WINAPI inline i32 VirtualFree(void* address, uptr bytes, u32 type) {
    u64 at = reinterpret_cast<u64>(address);
    u32 error;
    if (type == 0x8000) {
        error = bytes ? ERROR_INVALID_PARAMETER : memory::release(at, memory::Kind::Private);
    } else if (type == 0x4000) {
        u64 lo = memory::down(at, memory::PAGE_BYTES);
        error = at + bytes < at ? ERROR_INVALID_PARAMETER : memory::decommit(bytes ? lo : at, bytes ? memory::up(at + bytes, memory::PAGE_BYTES) : 0);
    } else {
        error = ERROR_INVALID_PARAMETER;
    }
    if (error) set_last_error(error);
    return error == 0;
}

PEHOST_WINAPI inline void* VirtualAllocEx(uptr process, void* address, uptr bytes, u32 type, u32 protect) {
    if (process == CURRENT_PROCESS) return VirtualAlloc(address, bytes, type, protect);
    set_last_error(ERROR_INVALID_HANDLE);
    return nullptr;
}

PEHOST_WINAPI inline i32 VirtualFreeEx(uptr process, void* address, uptr bytes, u32 type) {
    if (process == CURRENT_PROCESS) return VirtualFree(address, bytes, type);
    set_last_error(ERROR_INVALID_HANDLE);
    return 0;
}

PEHOST_WINAPI inline i32 VirtualProtectEx(uptr process, void* address, uptr bytes, u32 protect, u32* old) {
    if (process == CURRENT_PROCESS) return VirtualProtect(address, bytes, protect, old);
    set_last_error(ERROR_INVALID_HANDLE);
    return 0;
}

PEHOST_WINAPI inline uptr VirtualQueryEx(uptr process, const void* address, MemoryBasicInformation* info, uptr length) {
    if (process == CURRENT_PROCESS) return VirtualQuery(address, info, length);
    set_last_error(ERROR_INVALID_HANDLE);
    return 0;
}

inline i32 locked_range(void* address, u64 bytes) {
    u64 at = reinterpret_cast<u64>(address);
    u64 end = at + bytes;
    memory::Shown shown;
    if (bytes == 0 || end < at) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    while (at < end) {
        if (!memory::query(at, &shown) || shown.state != memory::SHOWN_COMMIT || (shown.protect & (memory::PAGE_NOACCESS | memory::PAGE_GUARD))) {
            set_last_error(998);
            return 0;
        }
        at = shown.base + shown.bytes;
    }
    return 1;
}

PEHOST_WINAPI inline i32 VirtualLock(void* address, uptr bytes) { return locked_range(address, bytes); }

PEHOST_WINAPI inline i32 VirtualUnlock(void* address, uptr bytes) { return locked_range(address, bytes); }

PEHOST_WINAPI inline void* LocalAlloc(u32 flags, uptr bytes) {
    if ((flags & ~0x40u) != 0) {
        set_last_error(ERROR_NOT_SUPPORTED);
        return nullptr;
    }
    return HeapAlloc(GetProcessHeap(), flags & 0x40 ? HEAP_ZERO_MEMORY : 0, bytes);
}

PEHOST_WINAPI inline uptr GetLargePageMinimum() { return 0; }

PEHOST_WINAPI inline i32 FlushInstructionCache(uptr process, const void*, uptr) {
    if (process == CURRENT_PROCESS) return 1;
    set_last_error(ERROR_INVALID_HANDLE);
    return 0;
}

PEHOST_WINAPI inline void GetSystemInfo(SystemInfo* out) {
    u32 a = 0, b = 0, c = 0, d = 0;
    asm volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1), "c"(0));
    u32 family = (a >> 8) & 15;
    u32 model = (a >> 4) & 15;
    if (family == 15 || family == 6) model |= (a >> 12) & 0xF0;
    if (family == 15) family += (a >> 20) & 0xFF;
    u32 cores = detail::processors();
    *out = SystemInfo{ static_cast<u16>(WIDE ? 9 : 0), 0, 4096, memory::LOWEST, memory::LIMIT - 1, static_cast<uptr>(cores >= 8 * sizeof(uptr) ? ~0ull : (1ull << cores) - 1), cores, WIDE ? 8664u : 586u, static_cast<u32>(memory::GRAIN), static_cast<u16>(family),
                       static_cast<u16>(model << 8 | (a & 15)) };
}

PEHOST_WINAPI inline void GetNativeSystemInfo(SystemInfo* out) { GetSystemInfo(out); }

PEHOST_WINAPI inline i32 GlobalMemoryStatusEx(MemoryStatus* out) {
    if (out == nullptr || out->length != sizeof(MemoryStatus)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    u64 total = g_runtime->memory_limit;
    u64 used = memory::backed_bytes();
    if (used > total) used = total;
    u64 room = memory::WINDOW_END - memory::WINDOW_BASE;
    *out = MemoryStatus{ sizeof(MemoryStatus), total ? static_cast<u32>(used * 100 / total) : 100, total, total - used, total, total - used, room, room - used, 0 };
    return 1;
}

PEHOST_WINAPI inline uptr CreateFileMappingA(uptr file, void*, u32 protect, u32 high, u32 low, const char* name) {
    return mapping::create(file, protect, static_cast<u64>(high) << 32 | low, name);
}

PEHOST_WINAPI inline uptr CreateFileMappingW(uptr file, void*, u32 protect, u32 high, u32 low, const u16* name) {
    char narrow[sync::OBJECT_NAME];
    if (name && !objects::name_of_wide(name, narrow)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    return mapping::create(file, protect, static_cast<u64>(high) << 32 | low, name ? narrow : nullptr);
}

PEHOST_WINAPI inline uptr OpenFileMappingA(u32, i32, const char* name) { return objects::open(sync::OBJ_MAPPING, name); }

PEHOST_WINAPI inline uptr OpenFileMappingW(u32, i32, const u16* name) {
    char narrow[sync::OBJECT_NAME];
    if (!name || !objects::name_of_wide(name, narrow)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    return objects::open(sync::OBJ_MAPPING, narrow);
}

PEHOST_WINAPI inline uptr MapViewOfFileEx(uptr handle, u32 access, u32 high, u32 low, uptr bytes, void* wanted) {
    return mapping::map(handle, access, static_cast<u64>(high) << 32 | low, bytes, reinterpret_cast<u64>(wanted));
}

PEHOST_WINAPI inline uptr MapViewOfFile(uptr handle, u32 access, u32 high, u32 low, uptr bytes) { return MapViewOfFileEx(handle, access, high, low, bytes, nullptr); }

PEHOST_WINAPI inline i32 FlushViewOfFile(const void* address, uptr bytes) {
    sync::Host guard;
    u64 at = reinterpret_cast<u64>(address);
    mapping::View* v = mapping::view_at(at);
    if (!v) {
        set_last_error(ERROR_INVALID_ADDRESS);
        return 0;
    }
    if (mapping::write_back(*v, memory::down(at - v->base, memory::PAGE_BYTES), bytes ? bytes + at % memory::PAGE_BYTES : 0)) return 1;
    set_last_error(fsys::E_DISK_FULL);
    return 0;
}

PEHOST_WINAPI inline i32 UnmapViewOfFile(const void* address) {
    sync::Host guard;
    mapping::View* v = mapping::view_at(reinterpret_cast<u64>(address));
    if (!v) {
        set_last_error(ERROR_INVALID_ADDRESS);
        return 0;
    }
    mapping::write_back(*v, 0, 0);
    memory::release(v->base, memory::Kind::Mapped);
    i32 object = v->object;
    *v = mapping::View{};
    objects::unref(object);
    return 1;
}

}

namespace times {

constexpr u64 TICKS_PER_DAY = 864000000000ull;
constexpr u64 LATEST = 0x7FFFFFFFFFFFFFFFull;

struct Date {
    u64 year;
    u32 month;
    u32 day;
};

constexpr Date date_of(u64 days) {
    u64 z = days + 584694;
    u64 era = z / 146097;
    u64 of_era = z - era * 146097;
    u64 year = (of_era - of_era / 1460 + of_era / 36524 - of_era / 146096) / 365;
    u64 of_year = of_era - (365 * year + year / 4 - year / 100);
    u64 shifted = (5 * of_year + 2) / 153;
    u32 day = static_cast<u32>(of_year - (153 * shifted + 2) / 5 + 1);
    u32 month = static_cast<u32>(shifted < 10 ? shifted + 3 : shifted - 9);
    return Date{ year + era * 400 + (month <= 2 ? 1 : 0), month, day };
}

constexpr u64 days_of(u64 year, u32 month, u32 day) {
    u64 y = year - (month <= 2 ? 1 : 0);
    u64 era = y / 400;
    u64 of_era_year = y - era * 400;
    u64 of_year = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    return era * 146097 + of_era_year * 365 + of_era_year / 4 - of_era_year / 100 + of_year - 584694;
}

static_assert(days_of(1601, 1, 1) == 0 && days_of(1970, 1, 1) == 134774 && date_of(134774).year == 1970 && date_of(0).month == 1);

constexpr bool leap(u64 y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

constexpr u32 days_in(u64 year, u32 month) {
    constexpr u8 lengths[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return month == 2 && leap(year) ? 29 : lengths[month - 1];
}

inline u64 load(const void* from) {
    u64 v;
    __builtin_memcpy(&v, from, 8);
    return v;
}

inline SystemTime split(u64 ticks) {
    u64 days = ticks / TICKS_PER_DAY;
    u64 ms = ticks % TICKS_PER_DAY / 10000;
    Date d = date_of(days);
    return SystemTime{ static_cast<u16>(d.year), static_cast<u16>(d.month), static_cast<u16>((days + 1) % 7), static_cast<u16>(d.day), static_cast<u16>(ms / 3600000),
                       static_cast<u16>(ms / 60000 % 60), static_cast<u16>(ms / 1000 % 60), static_cast<u16>(ms % 1000) };
}

inline bool join(const SystemTime& t, u64* out) {
    if (t.year < 1601 || t.year > 30827 || t.month < 1 || t.month > 12 || t.day < 1 || t.day > days_in(t.year, t.month) || t.hour > 23 || t.minute > 59 || t.second > 59 || t.milliseconds > 999) return false;
    *out = days_of(t.year, t.month, t.day) * TICKS_PER_DAY + ((t.hour * 60ull + t.minute) * 60 + t.second) * 10000000 + t.milliseconds * 10000ull;
    return true;
}

}

namespace win32 {

PEHOST_WINAPI inline void GetSystemTime(SystemTime* out) {
    u64 now;
    GetSystemTimePreciseAsFileTime(reinterpret_cast<u32*>(&now));
    *out = times::split(now);
}

PEHOST_WINAPI inline void GetLocalTime(SystemTime* out) { GetSystemTime(out); }

PEHOST_WINAPI inline i32 FileTimeToSystemTime(const void* file, SystemTime* out) {
    u64 ticks = times::load(file);
    if (ticks > times::LATEST) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    *out = times::split(ticks);
    return 1;
}

PEHOST_WINAPI inline i32 SystemTimeToFileTime(const SystemTime* in, void* file) {
    u64 ticks;
    if (!times::join(*in, &ticks)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    __builtin_memcpy(file, &ticks, 8);
    return 1;
}

PEHOST_WINAPI inline i32 FileTimeToLocalFileTime(const void* in, void* out) {
    __builtin_memmove(out, in, 8);
    return 1;
}

PEHOST_WINAPI inline i32 LocalFileTimeToFileTime(const void* in, void* out) { return FileTimeToLocalFileTime(in, out); }

PEHOST_WINAPI inline i32 SystemTimeToTzSpecificLocalTime(const void* zone, const SystemTime* in, SystemTime* out) {
    if (zone) {
        set_last_error(ERROR_NOT_SUPPORTED);
        return 0;
    }
    u64 ticks;
    if (!times::join(*in, &ticks)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    *out = *in;
    return 1;
}

PEHOST_WINAPI inline i32 CompareFileTime(const void* a, const void* b) {
    u64 x = times::load(a);
    u64 y = times::load(b);
    return x < y ? -1 : x > y;
}

PEHOST_WINAPI inline u32 GetTimeZoneInformation(u8* out) {
    for (u32 i = 0; i < 172; ++i) out[i] = 0;
    const char* name = "UTC";
    for (u32 i = 0; name[i]; ++i) out[4 + i * 2] = out[88 + i * 2] = static_cast<u8>(name[i]);
    return 0;
}

PEHOST_WINAPI inline i32 QueryUnbiasedInterruptTime(u64* out) {
    Clock c;
    if (!out || !detail::read_clock(&c)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    *out = detail::ticks_of(c);
    return 1;
}

}

inline const ImportTable* kernel32m_table() {
#define PEHOST_M(name) { "kernel32.dll", #name, reinterpret_cast<void*>(&win32::name) }
    static const Import items[] = {
        PEHOST_M(VirtualAlloc), PEHOST_M(VirtualFree), PEHOST_M(VirtualAllocEx), PEHOST_M(VirtualFreeEx),
        PEHOST_M(VirtualProtectEx), PEHOST_M(VirtualQueryEx), PEHOST_M(VirtualLock), PEHOST_M(VirtualUnlock),
        PEHOST_M(GetLargePageMinimum), PEHOST_M(FlushInstructionCache), PEHOST_M(GetSystemInfo), PEHOST_M(GetNativeSystemInfo),
        PEHOST_M(GlobalMemoryStatusEx), PEHOST_M(CreateFileMappingA), PEHOST_M(CreateFileMappingW), PEHOST_M(OpenFileMappingA),
        PEHOST_M(OpenFileMappingW), PEHOST_M(MapViewOfFile), PEHOST_M(MapViewOfFileEx), PEHOST_M(FlushViewOfFile),
        PEHOST_M(UnmapViewOfFile), PEHOST_M(GetSystemTime), PEHOST_M(GetLocalTime), PEHOST_M(FileTimeToSystemTime),
        PEHOST_M(SystemTimeToFileTime), PEHOST_M(FileTimeToLocalFileTime), PEHOST_M(LocalFileTimeToFileTime), PEHOST_M(SystemTimeToTzSpecificLocalTime),
        PEHOST_M(CompareFileTime), PEHOST_M(GetTimeZoneInformation), PEHOST_M(QueryUnbiasedInterruptTime), PEHOST_M(LocalAlloc),
    };
#undef PEHOST_M
    static const ImportTable table{ items, sizeof(items) / sizeof(items[0]), kernel32t_table() };
    return &table;
}

}
