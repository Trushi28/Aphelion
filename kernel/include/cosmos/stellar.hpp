#pragma once
#include <cosmos/types.hpp>

namespace stellar {

constexpr u32 TYPE_FREE = 0;
constexpr u32 TYPE_FILE = 1;
constexpr u32 TYPE_CONSTELLATION = 2;

constexpr u64 ROOT_STAR = 0;
constexpr u64 INVALID_STAR = 0xFFFFFFFFFFFFFFFFull;

constexpr u64 LIVE = 0;
constexpr u32 SNAPSHOT_MAX = 915;
constexpr u32 NAME_MAX_LEN = 51;

constexpr u32 RENAME_NOREPLACE = 1u << 0;

constexpr u32 FLAG_EXTENT_TABLE = 1u << 0;
constexpr u32 USER_FLAGS_MASK = 0xFFFF0000u;

struct StatInfo {
    u32 type, nlink, flags, sector_count;
    u64 size_bytes, mtime, gen;
    u32 extents;
};

enum class Status : i32 {
    Ok = 0,
    NotMounted,
    NotFormatted,
    InvalidArgument,
    InvalidName,
    NotFound,
    Exists,
    NotADirectory,
    IsADirectory,
    NotEmpty,
    NoSpace,
    NoMemory,
    Io,
    Checksum,
    Corrupt,
    Busy,
    NoSuchSnapshot,
    TooManySnapshots,
    Unsupported,
    WouldCycle,
    Internal,
};
const char* status_name(Status s);

constexpr u64 READ_ERROR = INVALID_STAR;

struct IoStats { u64 reads, writes, cache_hits; };

bool format(u64 total_sectors, Status* why = nullptr);
bool mount(Status* why = nullptr);
bool can_auto_format();
void init(u64 hhdm_offset);

u64 create_file(u64 parent, const char* name, const void* data, u64 size, Status* why = nullptr);
u64 create_constellation(u64 parent, const char* name, Status* why = nullptr);

u64 read_file(u64 star, void* buf, u64 max_size, u64 snap = LIVE, Status* why = nullptr);
u64 read_range(u64 star, u64 offset, void* buf, u64 length, u64 snap = LIVE, Status* why = nullptr, u64* version = nullptr);
u64 find(u64 dir_star, const char* name, u64 snap = LIVE, Status* why = nullptr);
u64 resolve(const char* path, u64 snap = LIVE, Status* why = nullptr);
u64 resolve_parent(const char* path, char* leaf, u64 leaf_size, u64 snap = LIVE, Status* why = nullptr);

using ListCallback = void (*)(const char* name, u64 star, u32 type, void* ctx);
void list(u64 dir_star, ListCallback cb, void* ctx, u64 snap = LIVE, Status* why = nullptr);

u64 write_file(u64 star, const void* data, u64 size, Status* why = nullptr);
u64 snapshot(Status* why = nullptr);
u64 snapshot_subtree(u64 dir_star, Status* why = nullptr);
u64 snapshot_scope(u64 snap, Status* why = nullptr);
u32 snapshot_count();
u32 snapshot_ids(u64* out, u32 max);
bool link(u64 dir_star, const char* name, u64 target, Status* why = nullptr);
bool unlink(u64 dir_star, const char* name, Status* why = nullptr);
bool rename(u64 src_dir, const char* src_name, u64 dst_dir, const char* dst_name, u32 flags = 0, Status* why = nullptr);
bool rename_path(const char* from, const char* to, u32 flags = 0, Status* why = nullptr);
bool delete_snapshot(u64 snap, Status* why = nullptr);
u32 live_snapshot_count();
u64 gc(Status* why = nullptr);
void begin_batch();
bool end_batch(Status* why = nullptr);
void abort_batch();
u32 crc32(const void* data, u64 len);
bool verify_file(u64 star, u64 snap = LIVE, Status* why = nullptr);

struct CheckReport {
    u64 snapshots, nodes, dirs, files, entries;
    u64 bad_crc, bad_files, unmarked, leaked, bad_links, bad_structure, bad_bitmap;
    bool ok() const { return !bad_crc && !bad_files && !unmarked && !bad_links && !bad_structure && !bad_bitmap; }
};
bool check(CheckReport* out, bool deep = true, Status* why = nullptr);

IoStats io_stats();
u64 free_space_sectors();
u64 bitmap_ram_bytes();

struct BitmapStats { u64 page_reads, page_writes, early_writes; };
BitmapStats bitmap_stats();
struct BitmapSummary { u64 pages, known_pages, known_free_sectors; };
BitmapSummary bitmap_summary();
u64 free_failures();
u64 total_sectors();
bool stat(u64 star, StatInfo* out, u64 snap = LIVE, Status* why = nullptr);
bool set_flags(u64 star, u32 flags, Status* why = nullptr);
bool set_time(u64 star, u64 mtime_ms, Status* why = nullptr);
void set_clock(u64 (*fn)());

void test_set_hash_mask(u64 mask);
void test_set_legacy_unlink(bool on);

struct TreeShape {
    u64 leaves, internals, entries;
    u32 min_leaf, min_internal_keys, depth;
    bool uniform;
};
bool test_dir_shape(u64 dir_star, TreeShape* out);
bool test_catalog_shape(TreeShape* out);
void test_set_check_window(u64 sectors, u64 stars);
void test_set_bitmap_cache_slots(u32 n);
void test_set_max_extent_sectors(u64 n);
u64 test_first_sector(u64 star, u64 snap = LIVE);
u64 test_csum_sector(u64 star, u64 snap = LIVE);
u64 test_snap_table_sector(u32 page);
void test_set_gc_window_pages(u64 pages);
bool test_bitmap_summary_ok();

}
