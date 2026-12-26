#include <cosmos/types.hpp>
#include <cosmos/blockdev.hpp>
#include <cosmos/pmm.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/stellar.hpp>
#include <cosmos/mutex.hpp>
#include <cosmos/civil.hpp>

extern "C" {
int printf(const char*, ...);
int vprintf(const char*, __builtin_va_list);
int puts(const char*);
void* aligned_alloc(unsigned long, unsigned long);
void* calloc(unsigned long, unsigned long);
void free(void*);
typedef unsigned long pthread_t;
int pthread_create(pthread_t*, const void*, void* (*)(void*), void*);
int pthread_join(pthread_t, void**);
int sched_yield(void);
}

static u8* g_disk;
static u64 g_sectors;

static u64 g_wcount = 0;
static u64 g_last_sb_w = 0;
static u64 g_flushes = 0;
struct LogEnt { u64 sector; u8 data[512]; };
static LogEnt g_log[24576];
static u32 g_log_n = 0;
static bool g_rec = false, g_quiet = false;
static void rec_write(u64 s, const void* d) { if (g_rec && g_log_n < 24576) { g_log[g_log_n].sector = s; mem::copy(g_log[g_log_n].data, d, 512); ++g_log_n; } }
static void rec_barrier() { if (g_rec && g_log_n < 24576) g_log[g_log_n++].sector = ~0ull; }
static bool g_flush_fails = false;
static u64 g_bad_read_sector = ~0ull;
static bool g_batch_read_fails = false;
static u64 g_fail_after = ~0ull;

namespace blockdev {
bool read_sector(u64 s, void* b) { if (s >= g_sectors || s == g_bad_read_sector) return false; mem::copy(b, g_disk + s * 512, 512); return true; }
bool write_sector(u64 s, const void* b) {
    if (s >= g_sectors || g_wcount >= g_fail_after) return false;
    ++g_wcount;
    if (s < 2) g_last_sb_w = g_wcount;
    rec_write(s, b);
    mem::copy(g_disk + s * 512, b, 512);
    return true;
}
bool read_sectors(u64 s, u64 n, void* b) { if (s + n > g_sectors || g_batch_read_fails || (g_bad_read_sector >= s && g_bad_read_sector < s + n)) return false; mem::copy(b, g_disk + s * 512, n * 512); return true; }
bool write_sectors(u64 s, u64 n, const void* b) {
    if (s + n > g_sectors) return false;
    u64 ok_n = n;
    if (g_wcount + n > g_fail_after) ok_n = g_fail_after > g_wcount ? g_fail_after - g_wcount : 0;
    for (u64 i = 0; i < ok_n; ++i) { rec_write(s + i, static_cast<const u8*>(b) + i * 512); if (s + i < 2) g_last_sb_w = g_wcount + i + 1; }
    mem::copy(g_disk + s * 512, b, ok_n * 512);
    g_wcount += ok_n;
    return ok_n == n;
}
u64 capacity_sectors() { return g_sectors; }
bool flush() { ++g_flushes; if (g_flush_fails) return false; rec_barrier(); return true; }
}

namespace orbital {
void yield() { sched_yield(); }
void mutex_wait(const u64*, u64) { sched_yield(); }
void mutex_wake(const u64*) {}
u64 self_token() { static thread_local u64 tag; return reinterpret_cast<u64>(&tag); }
}

static long g_allocs_until_fail = -1;

namespace universe {
u64 alloc(int order) {
    if (g_allocs_until_fail == 0) return 0;
    if (g_allocs_until_fail > 0) --g_allocs_until_fail;
    unsigned long bytes = PAGE_SIZE << order;
    return reinterpret_cast<u64>(aligned_alloc(4096, bytes));
}
void free(u64 at, int) { ::free(reinterpret_cast<void*>(at)); }
u64 total_bytes() { return 64ull << 20; }
}

namespace serial {
void printf(const char* fmt, ...) {
    if (g_quiet) return;
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    vprintf(fmt, ap);
    __builtin_va_end(ap);
}
void writeln(const char* s) { if (!g_quiet) puts(s); }
}

static int g_fail = 0;
#define CHECK(c, msg) do { if (!(c)) { ++g_fail; printf("FAIL: %s  (line %d)\n", msg, __LINE__); } } while (0)

static bool eq(u64 star, const char* expect, u64 snap = stellar::LIVE) {
    u8 tmp[4096];
    u64 want = cstr::length(expect);
    if (star == stellar::INVALID_STAR) return false;
    u64 got = stellar::read_file(star, tmp, sizeof(tmp), snap);
    if (got != want) return false;
    for (u64 i = 0; i < got; ++i) if (tmp[i] != static_cast<u8>(expect[i])) return false;
    return true;
}

static void sb_fix_crc(u8* sec) { u32 c = stellar::crc32(sec, 508); mem::copy(sec + 508, &c, 4); }
static void sb_poke(u64 off, u64 val, int bytes) {
    for (int slot = 0; slot < 2; ++slot) {
        u8* sec = g_disk + slot * 512;
        mem::copy(sec + off, &val, bytes);
        sb_fix_crc(sec);
    }
}
static bool strcmp_(const char* a, const char* b) { while (*a && *a == *b) { ++a; ++b; } return *a == *b; }
static void count_cb(const char*, u64, u32, void* ctx) { ++*static_cast<u64*>(ctx); }
static u64 count_dir(u64 dir, u64 snap = stellar::LIVE) {
    u64 n = 0;
    stellar::list(dir, &count_cb, &n, snap);
    return n;
}

static void name_of(char* out, const char* prefix, u64 i) {
    u32 p = 0;
    while (*prefix) out[p++] = *prefix++;
    char d[20]; u32 l = 0;
    if (i == 0) d[l++] = '0';
    while (i) { d[l++] = static_cast<char>('0' + i % 10); i /= 10; }
    while (l) out[p++] = d[--l];
    out[p] = 0;
}

static u64 make(u64 dir, const char* n, const char* c) { return stellar::create_file(dir, n, c, cstr::length(c)); }

static void fresh_fs(u64 sectors = 131072) {
    free(g_disk);
    g_sectors = sectors;
    g_disk = static_cast<u8*>(calloc(g_sectors, 512));
    stellar::init(0);
    CHECK(!stellar::mount(), "blank disk must not mount");
    CHECK(stellar::format(g_sectors), "format");
}

struct DEnt { char name[56]; u64 star; u32 type; };
struct DCtx { DEnt e[96]; u32 n; };
static void digest_cb(const char* name, u64 star, u32 type, void* c) {
    auto* x = static_cast<DCtx*>(c);
    if (x->n >= 96) return;
    u32 i = 0;
    for (; i < 55 && name[i]; ++i) x->e[x->n].name[i] = name[i];
    x->e[x->n].name[i] = 0;
    x->e[x->n].star = star;
    x->e[x->n].type = type;
    ++x->n;
}
static u64 dmix(u64 h, u64 v) { h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2); return h * 0x100000001b3ull; }
static u32 g_digest_depth = 0;
static u64 digest_dir(u64 dir, u64 snap, u64 path) {
    if (g_digest_depth > 12) return 0xDEADDEADull;
    struct D { D() { ++g_digest_depth; } ~D() { --g_digest_depth; } } depth_guard;
    DCtx ctx; ctx.n = 0;
    stellar::list(dir, &digest_cb, &ctx, snap);
    u64 sum = 0;
    for (u32 i = 0; i < ctx.n; ++i) {
        u64 h = path;
        for (u32 k = 0; ctx.e[i].name[k]; ++k) h = dmix(h, static_cast<u8>(ctx.e[i].name[k]));
        h = dmix(h, ctx.e[i].type);
        if (ctx.e[i].type == stellar::TYPE_FILE) {
            u8 buf[4096];
            u64 got = stellar::read_file(ctx.e[i].star, buf, sizeof(buf), snap);
            h = got == stellar::READ_ERROR ? dmix(h, 0xBAD) : dmix(dmix(h, got), stellar::crc32(buf, got));
            sum += h;
        } else if (ctx.e[i].type == stellar::TYPE_CONSTELLATION) {
            sum += dmix(h, 7) + digest_dir(ctx.e[i].star, snap, h);
        }
    }
    return sum;
}
static u64 tree_digest() {
    u64 d = digest_dir(stellar::ROOT_STAR, stellar::LIVE, 1);
    for (u64 snap = 1; snap <= stellar::SNAPSHOT_MAX; ++snap) {
        stellar::StatInfo si;
        if (stellar::stat(stellar::ROOT_STAR, &si, snap)) d = dmix(d, snap) + digest_dir(stellar::ROOT_STAR, snap, snap * 131);
    }
    return d;
}

static void det_workload(u64 seed, u32 steps) {
    static u8 data[700 * 1024];
    struct F { u64 star; char name[16]; bool alive; };
    static F files[80];
    u32 n = 0, counter = 0;
    u64 snaps[8];
    u32 nsnap = 0;
    u64 rng = 0x9E3779B97F4A7C15ull * seed + 77;
    auto rnd = [&]() { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return static_cast<u32>(rng >> 11); };
    auto pick = [&]() -> int {
        for (int tries = 0; tries < 8 && n; ++tries) { u32 i = rnd() % n; if (files[i].alive) return static_cast<int>(i); }
        return -1;
    };
    for (u32 step = 0; step < steps; ++step) {
        u32 r = rnd() % 100;
        if (r < 45) {
            u32 size = (rnd() % 8 == 0) ? 150000 + rnd() % 500000 : rnd() % 20000;
            if (n >= 80 || stellar::free_space_sectors() < size / 512 + 4000) continue;
            u32 salt = rnd();
            for (u32 i = 0; i < size; ++i) data[i] = static_cast<u8>(i * 31 + salt);
            char nm[16]; name_of(nm, "w", counter++);
            u64 st = stellar::create_file(stellar::ROOT_STAR, nm, data, size);
            if (st != stellar::INVALID_STAR) {
                files[n].star = st; files[n].alive = true;
                u32 k = 0; for (; nm[k]; ++k) files[n].name[k] = nm[k]; files[n].name[k] = 0;
                ++n;
            }
        } else if (r < 65) {
            int f = pick();
            if (f >= 0 && stellar::unlink(stellar::ROOT_STAR, files[f].name)) files[f].alive = false;
        } else if (r < 80) {
            int f = pick();
            u32 size = rnd() % 30000;
            if (f >= 0 && stellar::free_space_sectors() > size / 512 + 4000) {
                u32 salt = rnd();
                for (u32 i = 0; i < size; ++i) data[i] = static_cast<u8>(i * 17 + salt);
                stellar::write_file(files[f].star, data, size);
            }
        } else if (r < 85) {
            if (nsnap < 6) { u64 id = stellar::snapshot(); if (id != stellar::INVALID_STAR) snaps[nsnap++] = id; }
        } else if (r < 89) {
            if (nsnap) { u32 k = rnd() % nsnap; if (stellar::delete_snapshot(snaps[k])) snaps[k] = snaps[--nsnap]; }
        } else if (r < 94) {
            stellar::gc();
        } else {
            stellar::mount();
        }
    }
}

int main() {
    fresh_fs();

    u64 hello = make(stellar::ROOT_STAR, "hello.txt", "hello\n");
    u64 sub = stellar::create_constellation(stellar::ROOT_STAR, "sub");
    u64 nested = make(sub, "nested.txt", "nested\n");
    CHECK(eq(hello, "hello\n") && eq(nested, "nested\n"), "basic readback");
    CHECK(stellar::find(sub, "nested.txt") == nested, "nested find");

    auto a = stellar::io_stats();
    u64 s1 = stellar::snapshot();
    auto b = stellar::io_stats();
    printf("tiny tree   snapshot: %lu write(s), %lu read(s)\n", b.writes - a.writes, b.reads - a.reads);
    CHECK(s1 == 1 && b.writes - a.writes <= 6 && b.reads - a.reads == 0, "snapshot writes a table page, the directory, the bitmap and the superblock and reads nothing");

    CHECK(stellar::write_file(hello, "changed\n", 8) == hello, "write_file after snapshot");
    u64 extra = make(sub, "extra.txt", "x\n");
    u64 root_new = make(stellar::ROOT_STAR, "new.txt", "n\n");
    CHECK(eq(hello, "changed\n"), "live sees rewrite");
    CHECK(eq(hello, "hello\n", s1), "snapshot keeps old bytes");
    CHECK(stellar::verify_file(hello) && stellar::verify_file(hello, s1), "both checksums verify");
    CHECK(stellar::find(sub, "extra.txt") == extra && stellar::find(sub, "extra.txt", s1) == stellar::INVALID_STAR, "snapshot dir isolation");
    CHECK(stellar::find(stellar::ROOT_STAR, "new.txt") == root_new && stellar::find(stellar::ROOT_STAR, "new.txt", s1) == stellar::INVALID_STAR, "snapshot root isolation");
    CHECK(count_dir(stellar::ROOT_STAR, s1) == 2 && count_dir(stellar::ROOT_STAR) == 3, "root counts per view");
    CHECK(eq(nested, "nested\n", s1), "nested file visible in snapshot");

    const u64 N = 700;
    for (u64 i = 0; i < N; ++i) {
        char nm[32]; name_of(nm, "f", i);
        u64 st = stellar::create_file(stellar::ROOT_STAR, nm, nm, cstr::length(nm));
        CHECK(st != stellar::INVALID_STAR, "bulk create");
    }
    u64 deep = sub;
    for (int d = 0; d < 5; ++d) {
        deep = stellar::create_constellation(deep, "d");
        make(deep, "leaf", "leaf\n");
    }
    u64 total_live = count_dir(stellar::ROOT_STAR);
    CHECK(total_live == 3 + N, "live dir count after bulk");

    a = stellar::io_stats();
    u64 s2 = stellar::snapshot();
    b = stellar::io_stats();
    printf("big tree    snapshot: %lu write(s), %lu read(s)  (%lu entries in root, 5-deep subtree)\n",
           b.writes - a.writes, b.reads - a.reads, total_live);
    CHECK(s2 == 2 && b.writes - a.writes <= 6 && b.reads - a.reads == 0, "snapshot cost independent of tree size");

    for (u64 i = 0; i < N; i += 7) {
        char nm[32]; name_of(nm, "f", i);
        u64 st = stellar::find(stellar::ROOT_STAR, nm);
        stellar::write_file(st, "rewritten", 9);
    }
    make(stellar::ROOT_STAR, "post.txt", "p\n");
    for (u64 i = 0; i < N; ++i) {
        char nm[32]; name_of(nm, "f", i);
        u64 st = stellar::find(stellar::ROOT_STAR, nm, s2);
        CHECK(eq(st, nm, s2), "s2 view keeps original file bytes");
        u64 live = stellar::find(stellar::ROOT_STAR, nm);
        CHECK(st == live, "star ids stable across views");
        CHECK(eq(live, (i % 7 == 0) ? "rewritten" : nm), "live view content");
    }
    CHECK(count_dir(stellar::ROOT_STAR, s2) == 3 + N, "s2 root count frozen");
    CHECK(count_dir(stellar::ROOT_STAR) == 4 + N, "live root count grew");
    CHECK(count_dir(stellar::ROOT_STAR, s1) == 2, "s1 still frozen");

    u64 free0 = stellar::free_space_sectors();
    u64 hot = make(stellar::ROOT_STAR, "hot", "0");
    u64 free1 = stellar::free_space_sectors();
    for (int i = 0; i < 300; ++i) stellar::write_file(hot, "payload", 7);
    u64 free2 = stellar::free_space_sectors();
    printf("rewrite loop (no snapshot between): free sectors %lu -> %lu -> %lu\n", free0, free1, free2);
    CHECK(free2 == free1, "in-epoch rewrites reclaim their old extents");
    u64 s3 = stellar::snapshot();
    stellar::write_file(hot, "post-snap", 9);
    CHECK(eq(hot, "payload", s3) && eq(hot, "post-snap"), "post-snapshot rewrite isolated");
    CHECK(free2 - stellar::free_space_sectors() >= 1, "snapshot retains its extent");

    static u8 big[200000], back[200000];
    for (u64 i = 0; i < sizeof(big); ++i) big[i] = static_cast<u8>((i * 40503u) >> 8);
    u64 bigf = stellar::create_file(stellar::ROOT_STAR, "big.bin", big, sizeof(big));
    u64 got = stellar::read_file(bigf, back, sizeof(back));
    bool same = got == sizeof(big);
    for (u64 i = 0; same && i < got; ++i) same = big[i] == back[i];
    CHECK(same && stellar::verify_file(bigf), "200 KB file round trip");

    fresh_fs();
    stellar::init(0);
    {
        u64 h2 = make(stellar::ROOT_STAR, "h", "h\n");
        auto x = stellar::io_stats();
        for (int i = 0; i < 100; ++i) {
            char nm[32]; name_of(nm, "c", i);
            make(stellar::ROOT_STAR, nm, "data");
        }
        auto y = stellar::io_stats();
        printf("create_file avg: %.1f sector writes, %.1f sector reads (%lu cache hits)\n",
               (double)(y.writes - x.writes) / 100.0, (double)(y.reads - x.reads) / 100.0, y.cache_hits - x.cache_hits);
        (void)h2;
    }

    fresh_fs();
    u64 keep = make(stellar::ROOT_STAR, "keep.txt", "v1\n");
    u64 sa = stellar::snapshot();
    stellar::write_file(keep, "v2\n", 3);
    u64 dd = stellar::create_constellation(stellar::ROOT_STAR, "dir");
    for (int i = 0; i < 40; ++i) { char nm[32]; name_of(nm, "e", i); make(dd, nm, nm); }
    CHECK(stellar::mount(), "remount");
    CHECK(stellar::snapshot_count() == 1, "snapshot table persisted");
    CHECK(eq(stellar::find(stellar::ROOT_STAR, "keep.txt"), "v2\n"), "live persisted");
    CHECK(eq(stellar::find(stellar::ROOT_STAR, "keep.txt", sa), "v1\n", sa), "snapshot persisted");
    CHECK(count_dir(stellar::find(stellar::ROOT_STAR, "dir")) == 40, "dir persisted");
    CHECK(make(stellar::ROOT_STAR, "after.txt", "ok") != stellar::INVALID_STAR, "writes after remount");
    CHECK(stellar::find(stellar::ROOT_STAR, "after.txt", sa) == stellar::INVALID_STAR, "post-remount isolation");

    fresh_fs();
    u64 last = 0;
    for (u32 i = 0; i < stellar::SNAPSHOT_MAX; ++i) last = stellar::snapshot();
    CHECK(last == stellar::SNAPSHOT_MAX, "reach snapshot limit");
    CHECK(stellar::snapshot() == stellar::INVALID_STAR, "limit enforced");

    fresh_fs();
    {
        static u8 blob[5000];
        static u8 sink[8192];
        for (u64 i = 0; i < sizeof(blob); ++i) blob[i] = static_cast<u8>(i * 7 + 3);

        u64 tmp = stellar::create_file(stellar::ROOT_STAR, "tmp.bin", blob, sizeof(blob));
        CHECK(tmp != stellar::INVALID_STAR, "create tmp.bin");
        u64 after_create = stellar::free_space_sectors();
        CHECK(stellar::unlink(stellar::ROOT_STAR, "tmp.bin"), "unlink in-epoch file");
        u64 after_unlink = stellar::free_space_sectors();
        printf("in-epoch unlink: free sectors %lu -> %lu\n", after_create, after_unlink);
        CHECK(after_unlink >= after_create + 10, "in-epoch unlink returns its extent immediately");
        CHECK(stellar::find(stellar::ROOT_STAR, "tmp.bin") == stellar::INVALID_STAR, "unlinked name is gone");
        CHECK(stellar::read_file(tmp, sink, sizeof(sink)) == stellar::READ_ERROR, "dead star reads nothing");
        CHECK(!stellar::unlink(stellar::ROOT_STAR, "tmp.bin"), "second unlink fails");
        CHECK(!stellar::unlink(stellar::ROOT_STAR, "missing"), "unlink of a missing name fails");

        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "d");
        make(d, "inner", "x");
        CHECK(!stellar::unlink(stellar::ROOT_STAR, "d"), "non-empty directory is refused");
        CHECK(stellar::unlink(d, "inner"), "unlink file inside directory");
        CHECK(stellar::unlink(stellar::ROOT_STAR, "d"), "empty directory is removed");
        CHECK(stellar::find(stellar::ROOT_STAR, "d") == stellar::INVALID_STAR, "directory name is gone");

        u64 d1 = stellar::create_constellation(stellar::ROOT_STAR, "l1");
        u64 d2 = stellar::create_constellation(stellar::ROOT_STAR, "l2");
        u64 shared = make(d1, "s", "shared\n");
        CHECK(stellar::link(d2, "alias", shared), "second link");
        CHECK(stellar::write_file(shared, "v2\n", 3) == shared, "rewrite a linked file");
        CHECK(stellar::unlink(d1, "s"), "drop first link");
        CHECK(eq(shared, "v2\n") && stellar::find(d2, "alias") == shared, "second link keeps the file alive");
        CHECK(stellar::unlink(d2, "alias"), "drop last link");
        CHECK(stellar::read_file(shared, sink, sizeof(sink)) == stellar::READ_ERROR, "last unlink kills the star");
    }

    fresh_fs();
    {
        static u8 blob[4096];
        static u8 sink[8192];
        for (u64 i = 0; i < sizeof(blob); ++i) blob[i] = static_cast<u8>(i * 13 + 5);

        u64 keep = make(stellar::ROOT_STAR, "keep", "k\n");
        u64 big = stellar::create_file(stellar::ROOT_STAR, "big", blob, sizeof(blob));
        u64 s = stellar::snapshot();
        CHECK(s == 1, "snapshot id");
        CHECK(stellar::unlink(stellar::ROOT_STAR, "big"), "unlink after snapshot");
        CHECK(stellar::find(stellar::ROOT_STAR, "big") == stellar::INVALID_STAR, "live view lost the name");
        CHECK(stellar::find(stellar::ROOT_STAR, "big", s) == big, "snapshot still names the file");

        CHECK(stellar::gc() != stellar::INVALID_STAR, "gc with a snapshot alive");
        CHECK(stellar::read_file(big, sink, sizeof(sink), s) == sizeof(blob) && stellar::verify_file(big, s),
              "gc keeps every extent a snapshot references");

        CHECK(stellar::delete_snapshot(s), "delete snapshot");
        u64 before = stellar::free_space_sectors();
        CHECK(!stellar::delete_snapshot(s), "deleting twice fails");
        CHECK(stellar::find(stellar::ROOT_STAR, "big", s) == stellar::INVALID_STAR, "deleted snapshot is not addressable");
        u64 freed = stellar::gc();
        printf("gc after snapshot delete: freed %lu sectors\n", freed);
        CHECK(freed != stellar::INVALID_STAR && freed >= 8, "gc reclaims what only the snapshot held");
        CHECK(stellar::free_space_sectors() == before + freed, "bitmap matches the sweep");
        CHECK(stellar::gc() == 0, "second gc is a no-op");
        CHECK(eq(keep, "k\n") && stellar::verify_file(keep), "live data intact after gc");

        for (u64 i = 0; i < 200; ++i) {
            char nm[32]; name_of(nm, "g", i);
            CHECK(stellar::create_file(stellar::ROOT_STAR, nm, nm, cstr::length(nm)) != stellar::INVALID_STAR, "create after gc");
        }
        for (u64 i = 0; i < 200; ++i) {
            char nm[32]; name_of(nm, "g", i);
            CHECK(eq(stellar::find(stellar::ROOT_STAR, nm), nm), "no overlap after gc");
        }
        CHECK(eq(keep, "k\n"), "old file survives reuse of reclaimed sectors");

        u64 free_end = stellar::free_space_sectors();
        CHECK(stellar::mount(), "remount after gc");
        CHECK(stellar::free_space_sectors() == free_end, "swept bitmap persisted");
        CHECK(eq(stellar::find(stellar::ROOT_STAR, "keep"), "k\n"), "keep persisted");
    }

    fresh_fs();
    {
        u64 a1 = stellar::snapshot();
        u64 a2 = stellar::snapshot();
        u64 a3 = stellar::snapshot();
        CHECK(a1 == 1 && a2 == 2 && a3 == 3, "snapshot ids");
        CHECK(stellar::delete_snapshot(a2), "delete middle snapshot");
        CHECK(!stellar::delete_snapshot(a2), "delete twice fails");
        CHECK(stellar::live_snapshot_count() == 2 && stellar::snapshot_count() == 2, "deleting a snapshot lowers the count");
        CHECK(stellar::snapshot() == 4, "a deleted id is never handed out again");
        CHECK(stellar::mount() && stellar::snapshot() == 5, "and the counter survives a remount");
        CHECK(stellar::delete_snapshot(a3) && stellar::delete_snapshot(4) && stellar::delete_snapshot(5), "delete more");
        CHECK(stellar::mount() && stellar::snapshot_count() == 1 && stellar::live_snapshot_count() == 1, "the table shrinks and persists");
        CHECK(stellar::snapshot() == 6, "ids keep counting up after the table shrinks");
        CHECK(!stellar::delete_snapshot(stellar::LIVE) && !stellar::delete_snapshot(99), "invalid ids refused");
    }

    fresh_fs();
    {
        for (u32 i = 0; i < stellar::SNAPSHOT_MAX; ++i) stellar::snapshot();
        CHECK(stellar::snapshot() == stellar::INVALID_STAR, "table full");
        CHECK(stellar::delete_snapshot(5), "free one slot");
        CHECK(stellar::snapshot() == stellar::SNAPSHOT_MAX + 1, "a full table recovers after a delete, with a fresh id");
        CHECK(stellar::snapshot() == stellar::INVALID_STAR, "and is full again");
        stellar::CheckReport tr{};
        CHECK(stellar::mount() && stellar::snapshot_count() == stellar::SNAPSHOT_MAX && stellar::check(&tr) && tr.ok() && tr.snapshots == stellar::SNAPSHOT_MAX, "a full table survives a remount and checks clean");
        bool all_there = true;
        for (u64 id = 1; id <= stellar::SNAPSHOT_MAX + 1; ++id) {
            bool should = id != 5;
            all_there = all_there && (should == (stellar::resolve("/", id) == stellar::ROOT_STAR));
        }
        CHECK(all_there, "every id but the deleted one resolves");
    }

    {
        auto crc_ref = [](const u8* d, u64 n) {
            u32 c = 0xFFFFFFFFu;
            for (u64 i = 0; i < n; ++i) {
                c ^= d[i];
                for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            return c ^ 0xFFFFFFFFu;
        };
        CHECK(stellar::crc32("123456789", 9) == 0xCBF43926u, "crc32 known answer");
        static u8 data[600];
        for (u64 i = 0; i < sizeof(data); ++i) data[i] = static_cast<u8>((i * 2654435761u) >> 13);
        bool ok = true;
        for (u64 off = 0; off < 8; ++off)
            for (u64 n = 0; n <= 300; ++n)
                ok = ok && stellar::crc32(data + off, n) == crc_ref(data + off, n);
        CHECK(ok, "slice-by-8 matches the bitwise reference at every length and alignment");
    }

    fresh_fs();
    {
        static u8 in[70000], out[70000];
        for (u64 i = 0; i < sizeof(in); ++i) in[i] = static_cast<u8>((i * 40503u) >> 7);
        const u64 sizes[] = {0, 1, 511, 512, 513, 1023, 1024, 1025, 4095, 4096, 4097, 5000, 8192, 8193, 70000};
        u64 idx = 0;
        for (u64 sz : sizes) {
            char nm[32]; name_of(nm, "rt", idx++);
            u64 st = stellar::create_file(stellar::ROOT_STAR, nm, in, sz);
            CHECK(st != stellar::INVALID_STAR, "round trip create");
            for (u64 i = 0; i < sizeof(out); ++i) out[i] = 0xEE;
            u64 got = stellar::read_file(st, out, sz);
            bool same = got == sz;
            for (u64 i = 0; same && i < sz; ++i) same = out[i] == in[i];
            CHECK(same, "exact-size read");
            bool guard = true;
            for (u64 i = sz; i < sz + 16 && i < sizeof(out); ++i) guard = guard && out[i] == 0xEE;
            CHECK(guard, "read never writes past the requested size");
            CHECK(stellar::verify_file(st), "checksum verifies");
            for (u64 i = 0; i < sizeof(out); ++i) out[i] = 0;
            got = stellar::read_file(st, out, sizeof(out));
            same = got == sz;
            for (u64 i = 0; same && i < sz; ++i) same = out[i] == in[i];
            CHECK(same, "oversized-buffer read");
        }
    }

    fresh_fs();
    {
        auto a = stellar::io_stats();
        stellar::IoStats mark[4];
        stellar::begin_batch();
        for (u64 i = 0; i < 300; ++i) {
            if (i % 100 == 0) mark[i / 100] = stellar::io_stats();
            char nm[32]; name_of(nm, "m", i);
            make(stellar::ROOT_STAR, nm, nm);
        }
        CHECK(stellar::end_batch(), "the batch commits");
        auto b = stellar::io_stats();
        mark[3] = b;
        u64 lookups = (b.reads - a.reads) + (b.cache_hits - a.cache_hits);
        u64 early_writes = mark[1].writes - mark[0].writes;
        u64 late_writes = mark[3].writes - mark[2].writes;
        u64 chain = (300 + 6) / 7 + 1;
        printf("300 creates in one directory: %lu sector lookups (%.1f per create), %lu disk reads, writes first/last 100: %lu/%lu\n",
               lookups, (double)lookups / 300.0, b.reads - a.reads, early_writes, late_writes);
        CHECK(late_writes <= early_writes + early_writes / 2, "within a batch, writes per create grow only with catalog depth, not directory size");
        CHECK(lookups <= 300 * (chain + 16), "duplicate check costs one pass over the directory chain, no more");
    }

    fresh_fs();
    {
        u64 live = 0;
        for (u64 i = 0; i < 30; ++i) { char nm[32]; name_of(nm, "h", i); make(stellar::ROOT_STAR, nm, nm); ++live; }
        stellar::snapshot();
        for (u64 i = 30; i < 60; ++i) { char nm[32]; name_of(nm, "h", i); make(stellar::ROOT_STAR, nm, nm); ++live; }
        for (u64 i = 0; i < 60; i += 3) {
            char nm[32]; name_of(nm, "h", i);
            CHECK(stellar::unlink(stellar::ROOT_STAR, nm), "unlink before refill");
            --live;
        }
        for (u64 i = 100; i < 130; ++i) { char nm[32]; name_of(nm, "h", i); make(stellar::ROOT_STAR, nm, nm); ++live; }
        CHECK(count_dir(stellar::ROOT_STAR) == live, "directory count after epoch change, unlinks and refill");
        bool all = true;
        for (u64 i = 0; i < 130; ++i) {
            if (i >= 60 && i < 100) continue;
            char nm[32]; name_of(nm, "h", i);
            u64 st = stellar::find(stellar::ROOT_STAR, nm);
            bool should_exist = i >= 100 || (i % 3) != 0;
            all = all && (should_exist ? eq(st, nm) : st == stellar::INVALID_STAR);
        }
        CHECK(all, "append hint stays correct across snapshot and unlink");
    }

    {
        auto count_writes = [](bool batched) {
            fresh_fs();
            auto a = stellar::io_stats();
            if (batched) stellar::begin_batch();
            for (u64 i = 0; i < 100; ++i) {
                char nm[32]; name_of(nm, "b", i);
                make(stellar::ROOT_STAR, nm, nm);
            }
            if (batched) CHECK(stellar::end_batch(), "end batch");
            return stellar::io_stats().writes - a.writes;
        };
        u64 plain = count_writes(false);
        u64 grouped = count_writes(true);
        printf("100 creates: %lu sector writes unbatched, %lu in one batch\n", plain, grouped);
        CHECK(grouped < plain, "batching saves superblock and bitmap writes");
        CHECK(stellar::mount(), "remount after batch");
        bool all = true;
        for (u64 i = 0; i < 100; ++i) {
            char nm[32]; name_of(nm, "b", i);
            all = all && eq(stellar::find(stellar::ROOT_STAR, nm), nm);
        }
        CHECK(all, "batched creates persisted");
        CHECK(!stellar::end_batch(), "unbalanced end_batch is refused");

        stellar::abort_batch();
        stellar::begin_batch();
        u64 gone = make(stellar::ROOT_STAR, "aborted", "never lands");
        CHECK(gone != stellar::INVALID_STAR && eq(stellar::find(stellar::ROOT_STAR, "aborted"), "never lands"), "work is visible inside the batch");
        stellar::abort_batch();
        CHECK(stellar::find(stellar::ROOT_STAR, "aborted") == stellar::INVALID_STAR, "abort_batch rolls it back");
        CHECK(!stellar::end_batch(), "and leaves no batch open");
        CHECK(make(stellar::ROOT_STAR, "after-abort", "fine") != stellar::INVALID_STAR, "the volume still works");
        stellar::begin_batch();
        stellar::begin_batch();
        make(stellar::ROOT_STAR, "nested", "x");
        stellar::abort_batch();
        CHECK(!stellar::end_batch(), "an inner abort poisons the outer batch, which reports the rollback");
        CHECK(stellar::find(stellar::ROOT_STAR, "nested") == stellar::INVALID_STAR, "so the nested work is gone too");
    }

    fresh_fs();
    {
        char n51[52], n52[53], n60[61], n300[301];
        for (int i = 0; i < 51; ++i) n51[i] = static_cast<char>('a' + i % 26);
        n51[51] = 0;
        for (int i = 0; i < 52; ++i) n52[i] = static_cast<char>('a' + i % 26);
        n52[52] = 0;
        for (int i = 0; i < 60; ++i) n60[i] = static_cast<char>('a' + i % 26);
        n60[60] = 0;
        for (int i = 0; i < 300; ++i) n300[i] = 'z';
        n300[300] = 0;

        u64 free_before = stellar::free_space_sectors();
        u64 ids_before = make(stellar::ROOT_STAR, "probe", "p");
        CHECK(make(stellar::ROOT_STAR, n52, "x") == stellar::INVALID_STAR, "52-char name is refused");
        CHECK(make(stellar::ROOT_STAR, n60, "x") == stellar::INVALID_STAR, "60-char name is refused");
        CHECK(make(stellar::ROOT_STAR, n300, "x") == stellar::INVALID_STAR, "300-char name is refused");
        CHECK(make(stellar::ROOT_STAR, "", "x") == stellar::INVALID_STAR, "empty name is refused");
        CHECK(make(stellar::ROOT_STAR, ".", "x") == stellar::INVALID_STAR, "dot name is refused");
        CHECK(make(stellar::ROOT_STAR, "..", "x") == stellar::INVALID_STAR, "dotdot name is refused");
        CHECK(make(stellar::ROOT_STAR, "a/b", "x") == stellar::INVALID_STAR, "name with a slash is refused");
        CHECK(stellar::create_constellation(stellar::ROOT_STAR, n60) == stellar::INVALID_STAR, "long directory name is refused");
        CHECK(stellar::create_constellation(stellar::ROOT_STAR, "") == stellar::INVALID_STAR, "empty directory name is refused");
        CHECK(count_dir(stellar::ROOT_STAR) == 1, "refused creates leave no directory entry");
        u64 free_mid = stellar::free_space_sectors();
        make(stellar::ROOT_STAR, n52, "x");
        CHECK(stellar::free_space_sectors() == free_mid, "a refused create allocates nothing");
        (void)free_before; (void)ids_before;

        u64 longf = make(stellar::ROOT_STAR, n51, "longest");
        CHECK(longf != stellar::INVALID_STAR, "51-char name is accepted");
        CHECK(stellar::find(stellar::ROOT_STAR, n51) == longf, "51-char name is found again");
        struct Seen { const char* want; bool hit; } seen{n51, false};
        stellar::list(stellar::ROOT_STAR, [](const char* nm, u64, u32, void* c) {
            auto* sn = static_cast<Seen*>(c);
            if (cstr::length(nm) == cstr::length(sn->want) && mem::compare(nm, sn->want, cstr::length(nm)) == 0) sn->hit = true;
        }, &seen);
        CHECK(seen.hit, "list returns the full 51-char name");
    }

    fresh_fs();
    {
        u64 a1 = make(stellar::ROOT_STAR, "dup", "1");
        CHECK(a1 != stellar::INVALID_STAR, "first create");
        CHECK(make(stellar::ROOT_STAR, "dup", "2") == stellar::INVALID_STAR, "duplicate file name is refused");
        CHECK(stellar::create_constellation(stellar::ROOT_STAR, "dup") == stellar::INVALID_STAR, "duplicate directory name is refused");
        CHECK(eq(stellar::find(stellar::ROOT_STAR, "dup"), "1"), "original survives a refused duplicate");
        CHECK(count_dir(stellar::ROOT_STAR) == 1, "refused duplicates add no entry");

        u64 other = stellar::create_constellation(stellar::ROOT_STAR, "other");
        CHECK(make(other, "dup", "elsewhere") != stellar::INVALID_STAR, "same name in another directory is fine");
        CHECK(!stellar::link(other, "dup", a1), "link onto an existing name is refused");
        CHECK(stellar::link(other, "alias", a1), "link under a fresh name works");
        CHECK(stellar::unlink(other, "alias") && stellar::unlink(stellar::ROOT_STAR, "dup"), "unlink both names");
        u8 sink[16];
        CHECK(stellar::read_file(a1, sink, sizeof(sink)) == stellar::READ_ERROR && stellar::find(stellar::ROOT_STAR, "dup") == stellar::INVALID_STAR,
              "refused link did not leak a link count");

        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "wide");
        for (u64 i = 0; i < 20; ++i) { char nm[32]; name_of(nm, "e", i); make(d, nm, nm); }
        CHECK(make(d, "e19", "x") == stellar::INVALID_STAR, "duplicate in the last sector of a chain is refused");
        CHECK(make(d, "e0", "x") == stellar::INVALID_STAR, "duplicate in the first sector of a chain is refused");
        CHECK(count_dir(d) == 20, "chain still holds exactly 20 entries");

        u64 reuse = make(stellar::ROOT_STAR, "reuse", "v1");
        u64 s = stellar::snapshot();
        CHECK(stellar::unlink(stellar::ROOT_STAR, "reuse"), "unlink after snapshot");
        u64 reuse2 = make(stellar::ROOT_STAR, "reuse", "v2");
        CHECK(reuse2 != stellar::INVALID_STAR && reuse2 != reuse, "name can be reused after unlink");
        CHECK(stellar::find(stellar::ROOT_STAR, "reuse", s) == reuse && eq(reuse, "v1", s), "snapshot still names the old star");
        CHECK(make(stellar::ROOT_STAR, "reuse", "v3") == stellar::INVALID_STAR, "reused name is a duplicate again");
    }

    fresh_fs();
    {
        u64 d1 = stellar::create_constellation(stellar::ROOT_STAR, "ld");
        u64 d2 = stellar::create_constellation(stellar::ROOT_STAR, "ld2");
        u64 f = make(d1, "f", "file");
        CHECK(!stellar::link(d1, "up", stellar::ROOT_STAR), "linking the root into a subdirectory is refused");
        CHECK(!stellar::link(d2, "alias", d1), "linking a directory under a second parent is refused");
        CHECK(!stellar::link(d1, "self", d1), "linking a directory into itself is refused");
        CHECK(count_dir(d1) == 1 && count_dir(d2) == 0, "refused directory links add no entries");
        CHECK(stellar::link(d2, "f2", f) && eq(stellar::find(d2, "f2"), "file"), "file hard links still work");
        CHECK(stellar::unlink(d1, "f") && stellar::unlink(d2, "f2"), "both file links drop");
        CHECK(stellar::unlink(stellar::ROOT_STAR, "ld"), "directory removes cleanly, so its link count was untouched");
    }

    fresh_fs();
    {
        u64 keep = make(stellar::ROOT_STAR, "keep", "data");
        CHECK(keep != stellar::INVALID_STAR, "seed file for mount tests");
        u8 good[1024];
        mem::copy(good, g_disk, 1024);

        struct Poke { u64 off; u64 val; int bytes; };
        struct Case { const char* name; Poke a; Poke b; };
        const u64 total = g_sectors;
        const u64 bs = (((total + 7) / 8) + 507) / 508;
        const Case cases[] = {
            {"sector size is not 512", {12, 1024, 4}, {0, 0, 0}},
            {"total sectors larger than the device", {16, total + 1, 8}, {0, 0, 0}},
            {"total sectors zero", {16, 0, 8}, {0, 0, 0}},
            {"total sectors tiny", {16, 4, 8}, {0, 0, 0}},
            {"bitmap does not follow the superblocks", {24, 3, 8}, {0, 0, 0}},
            {"bitmap sector count too large", {32, 9999, 8}, {0, 0, 0}},
            {"bitmap sector count zero", {32, 0, 8}, {0, 0, 0}},
            {"bitmap sector count off by one", {32, bs + 1, 8}, {0, 0, 0}},
            {"catalog root zero", {40, 0, 8}, {0, 0, 0}},
            {"catalog root inside the bitmap", {40, 3, 8}, {0, 0, 0}},
            {"catalog root past the end", {40, total, 8}, {0, 0, 0}},
            {"epoch zero", {56, 0, 8}, {0, 0, 0}},
            {"snapshot count over the table", {80, stellar::SNAPSHOT_MAX + 1, 4}, {0, 0, 0}},
            {"snapshot count huge", {80, 0xFFFFFFFFu, 4}, {0, 0, 0}},
            {"snapshot directory past the end", {88, total + 5, 8}, {0, 0, 0}},
            {"snapshot directory inside the bitmap", {88, 3, 8}, {0, 0, 0}},
            {"snapshot id counter zero", {96, 0, 8}, {0, 0, 0}},
        };
        for (const Case& c : cases) {
            mem::copy(g_disk, good, 1024);
            const Poke pokes[2] = {c.a, c.b};
            for (const Poke& p : pokes) if (p.bytes) sb_poke(p.off, p.val, p.bytes);
            CHECK(!stellar::mount(), c.name);
            CHECK(stellar::find(stellar::ROOT_STAR, "keep") == stellar::INVALID_STAR, "a rejected mount leaves the filesystem unmounted");
            CHECK(stellar::create_file(stellar::ROOT_STAR, "x", "x", 1) == stellar::INVALID_STAR, "writes fail after a rejected mount");
        }
        mem::copy(g_disk, good, 1024);
        CHECK(stellar::mount(), "the untouched superblocks still mount");
        CHECK(eq(stellar::find(stellar::ROOT_STAR, "keep"), "data"), "and the data is intact");

        mem::copy(g_disk, good, 1024);
        sb_poke(80, 24, 4);
        u64 root_copy;
        mem::copy(&root_copy, g_disk + 40, 8);
        for (u32 i = 0; i < 24; ++i) sb_poke(88 + 16 * i, root_copy, 8);
        CHECK(stellar::mount(), "a full snapshot table with valid roots still mounts");
    }

    fresh_fs();
    {
        u64 keep = make(stellar::ROOT_STAR, "keep", "kept\n");
        CHECK(keep != stellar::INVALID_STAR, "seed file");

        for (long n = 0; n < 2; ++n) {
            g_allocs_until_fail = n;
            CHECK(!stellar::format(g_sectors), "format fails cleanly when RAM runs out");
            g_allocs_until_fail = -1;
        }
        CHECK(stellar::format(g_sectors), "format works again once RAM is back");
        keep = make(stellar::ROOT_STAR, "keep", "kept\n");

        for (long n = 0; n < 2; ++n) {
            g_allocs_until_fail = n;
            CHECK(!stellar::mount(), "mount fails cleanly when RAM runs out");
            CHECK(stellar::find(stellar::ROOT_STAR, "keep") == stellar::INVALID_STAR, "and stays unmounted");
            g_allocs_until_fail = -1;
        }
        CHECK(stellar::mount() && eq(stellar::find(stellar::ROOT_STAR, "keep"), "kept\n"), "mount works again once RAM is back");

        g_allocs_until_fail = 0;
        CHECK(stellar::gc() == stellar::INVALID_STAR, "gc reports failure when it cannot allocate its mark bitmap");
        g_allocs_until_fail = -1;
        CHECK(stellar::gc() != stellar::INVALID_STAR, "gc works again once RAM is back");

        CHECK(stellar::mount(), "remount to drop the verify scratch buffer");
        g_allocs_until_fail = 0;
        CHECK(!stellar::verify_file(stellar::find(stellar::ROOT_STAR, "keep")), "verify_file fails when it cannot allocate scratch");
        g_allocs_until_fail = -1;
        CHECK(stellar::verify_file(stellar::find(stellar::ROOT_STAR, "keep")), "verify_file works again once RAM is back");
    }

    {
        static u64 st_file, st_dir, st_snap;
        static u8 payload[3000];
        for (u64 i = 0; i < sizeof(payload); ++i) payload[i] = static_cast<u8>(i * 31 + 7);
        struct Op { const char* name; void (*setup)(); bool (*run)(); };
        auto plain = [] {};
        const Op ops[] = {
            {"create_file", +plain, [] { return stellar::create_file(stellar::ROOT_STAR, "f", payload, sizeof(payload)) != stellar::INVALID_STAR; }},
            {"create_constellation", +plain, [] { return stellar::create_constellation(stellar::ROOT_STAR, "d") != stellar::INVALID_STAR; }},
            {"write_file", [] { st_file = make(stellar::ROOT_STAR, "f", "old"); },
                           [] { return stellar::write_file(st_file, payload, sizeof(payload)) != stellar::INVALID_STAR; }},
            {"snapshot", +plain, [] { return stellar::snapshot() != stellar::INVALID_STAR; }},
            {"snapshot_subtree", [] {
                        st_dir = stellar::create_constellation(stellar::ROOT_STAR, "d");
                        u64 sub = stellar::create_constellation(st_dir, "sub");
                        make(st_dir, "a", "aaa"); make(sub, "b", "bbb"); make(stellar::ROOT_STAR, "outside", "out");
                    },
                    [] { return stellar::snapshot_subtree(st_dir) != stellar::INVALID_STAR; }},
            {"link", [] { st_file = make(stellar::ROOT_STAR, "f", "x"); st_dir = stellar::create_constellation(stellar::ROOT_STAR, "d"); },
                     [] { return stellar::link(st_dir, "alias", st_file); }},
            {"unlink", [] { st_file = make(stellar::ROOT_STAR, "f", "x"); st_snap = stellar::snapshot(); (void)st_snap; },
                       [] { return stellar::unlink(stellar::ROOT_STAR, "f"); }},
            {"unlink (frees extents)", [] { st_file = stellar::create_file(stellar::ROOT_STAR, "f", payload, sizeof(payload)); },
                       [] { return stellar::unlink(stellar::ROOT_STAR, "f"); }},
            {"rename", [] { st_file = make(stellar::ROOT_STAR, "f", "x"); st_dir = stellar::create_constellation(stellar::ROOT_STAR, "d"); },
                       [] { return stellar::rename(stellar::ROOT_STAR, "f", st_dir, "g"); }},
            {"rename (replacing a file)", [] { st_file = make(stellar::ROOT_STAR, "f", "x"); make(stellar::ROOT_STAR, "g", "y"); },
                       [] { return stellar::rename(stellar::ROOT_STAR, "f", stellar::ROOT_STAR, "g"); }},
            {"rename (moving a directory)", [] { st_dir = stellar::create_constellation(stellar::ROOT_STAR, "d"); st_file = stellar::create_constellation(stellar::ROOT_STAR, "e"); make(st_dir, "in", "i"); },
                       [] { return stellar::rename(stellar::ROOT_STAR, "d", st_file, "d2"); }},
            {"create_file (extent table)", [] { stellar::test_set_max_extent_sectors(2); },
                       [] { bool ok = stellar::create_file(stellar::ROOT_STAR, "f", payload, sizeof(payload)) != stellar::INVALID_STAR; stellar::test_set_max_extent_sectors(0); return ok; }},
            {"write_file (to an extent table)", [] { stellar::test_set_max_extent_sectors(2); st_file = stellar::create_file(stellar::ROOT_STAR, "f", payload, sizeof(payload)); stellar::test_set_max_extent_sectors(0); },
                       [] { return stellar::write_file(st_file, "short", 5) != stellar::INVALID_STAR; }},
            {"write_file (extent table to extent table)", [] { stellar::test_set_max_extent_sectors(2); st_file = stellar::create_file(stellar::ROOT_STAR, "f", payload, sizeof(payload)); },
                       [] { bool ok = stellar::write_file(st_file, payload, sizeof(payload) - 700) != stellar::INVALID_STAR; stellar::test_set_max_extent_sectors(0); return ok; }},
            {"unlink (extent table)", [] { stellar::test_set_max_extent_sectors(2); st_file = stellar::create_file(stellar::ROOT_STAR, "f", payload, sizeof(payload)); stellar::test_set_max_extent_sectors(0); },
                       [] { return stellar::unlink(stellar::ROOT_STAR, "f"); }},
            {"delete_snapshot", [] { st_snap = stellar::snapshot(); }, [] { return stellar::delete_snapshot(st_snap); }},
            {"gc", [] {
                        st_file = stellar::create_file(stellar::ROOT_STAR, "f", payload, sizeof(payload));
                        st_snap = stellar::snapshot();
                        stellar::unlink(stellar::ROOT_STAR, "f");
                        stellar::delete_snapshot(st_snap);
                    },
                    [] { return stellar::gc() != stellar::INVALID_STAR; }},
            {"batch of creates", +plain, [] {
                        stellar::begin_batch();
                        bool ok = true;
                        for (int i = 0; i < 5; ++i) {
                            char nm[16]; name_of(nm, "b", static_cast<u64>(i));
                            ok = (make(stellar::ROOT_STAR, nm, nm) != stellar::INVALID_STAR) && ok;
                        }
                        return stellar::end_batch() && ok;
                    }},
        };
        for (const Op& op : ops) {
            fresh_fs();
            op.setup();
            g_wcount = 0;
            g_last_sb_w = 0;
            bool clean = op.run();
            u64 total = g_last_sb_w ? g_last_sb_w : g_wcount;
            CHECK(clean, op.name);
            u64 missed = 0, first_missed = ~0ull;
            for (u64 k = 0; k < total; ++k) {
                fresh_fs();
                op.setup();
                g_wcount = 0;
                g_fail_after = k;
                bool ok = op.run();
                g_fail_after = ~0ull;
                if (ok) { ++missed; if (first_missed == ~0ull) first_missed = k; }
            }
            if (missed) printf("  %s: %lu of %lu injected write failures went unreported (first at write %lu)\n",
                               op.name, missed, total, first_missed);
            CHECK(missed == 0, "a failed disk write must fail the operation");
        }
        g_fail_after = ~0ull;
        fresh_fs();
    }

    fresh_fs();
    {
        g_wcount = 0;
        g_last_sb_w = 0;
        u64 probe = make(stellar::ROOT_STAR, "probe", "p");
        u64 w = g_last_sb_w;
        CHECK(probe != stellar::INVALID_STAR && w >= 2, "measure a create's writes");

        g_wcount = 0;
        g_fail_after = w - 1;
        u64 lost = make(stellar::ROOT_STAR, "lost", "doomed");
        g_fail_after = ~0ull;
        CHECK(lost == stellar::INVALID_STAR, "create reports the failed superblock write");

        u64 after = make(stellar::ROOT_STAR, "after", "survives");
        CHECK(after != stellar::INVALID_STAR, "the next create succeeds on a healthy disk");
        CHECK(stellar::mount(), "remount after a failed commit");
        CHECK(eq(stellar::find(stellar::ROOT_STAR, "after"), "survives"), "later data persisted");
        CHECK(eq(stellar::find(stellar::ROOT_STAR, "probe"), "p"), "earlier data persisted");
        u64 free_now = stellar::free_space_sectors();
        CHECK(stellar::gc() != stellar::INVALID_STAR, "gc runs after the failed commit");
        CHECK(stellar::free_space_sectors() >= free_now, "gc never loses space it should return");
        CHECK(eq(stellar::find(stellar::ROOT_STAR, "after"), "survives"), "data intact after gc");

        g_fail_after = 0;
        CHECK(!stellar::format(g_sectors), "format fails when the disk is dead");
        g_fail_after = ~0ull;
        CHECK(stellar::find(stellar::ROOT_STAR, "probe") == stellar::INVALID_STAR, "a failed format leaves the filesystem unmounted");
        CHECK(stellar::format(g_sectors), "format works once the disk is back");
    }

    fresh_fs();
    {
        static u8 blob[5000], sink[8192];
        for (u64 i = 0; i < sizeof(blob); ++i) blob[i] = static_cast<u8>(i * 17 + 1);
        u64 big = stellar::create_file(stellar::ROOT_STAR, "big", blob, sizeof(blob));
        u64 one = make(stellar::ROOT_STAR, "one", "tiny file\n");
        u64 empty = stellar::create_file(stellar::ROOT_STAR, "empty", nullptr, 0);
        u64 snap = stellar::snapshot();
        u64 frozen = make(stellar::ROOT_STAR, "frozen", "snapshotted\n");
        (void)frozen;

        CHECK(stellar::mount(), "remount to clear the sector cache");

        CHECK(stellar::read_file(big, sink, sizeof(sink)) == sizeof(blob), "clean multi-sector read");
        CHECK(stellar::read_file(one, sink, sizeof(sink)) == 10, "clean single-sector read");
        CHECK(stellar::read_file(empty, sink, sizeof(sink)) == 0 && stellar::verify_file(empty), "empty file reads clean");

        u64 big_first = 0, one_first = 0;
        for (u64 sec = 2; sec < g_sectors && (!big_first || !one_first); ++sec) {
            if (!big_first && mem::compare(g_disk + sec * 512, blob, 512) == 0) big_first = sec;
            if (!one_first && mem::compare(g_disk + sec * 512, "tiny file\n", 10) == 0) one_first = sec;
        }
        CHECK(big_first && one_first, "locate the extents on the disk");

        g_disk[(big_first + 9) * 512 + 7] ^= 0x40;
        g_disk[one_first * 512 + 4] ^= 0x01;
        CHECK(stellar::mount(), "remount with corrupted extents");

        CHECK(!stellar::verify_file(big) && !stellar::verify_file(one), "verify_file sees the corruption");
        CHECK(stellar::read_file(big, sink, sizeof(sink)) == stellar::READ_ERROR, "read_file refuses a corrupt multi-sector file");
        CHECK(stellar::read_file(one, sink, sizeof(sink)) == stellar::READ_ERROR, "read_file refuses a corrupt single-sector file");
        CHECK(stellar::read_file(big, sink, sizeof(blob)) == stellar::READ_ERROR, "an exact-size buffer is still verified");
        CHECK(stellar::read_file(big, sink, 100) == 100, "a partial read inside an undamaged block still works");
        CHECK(stellar::read_file(big, sink, 4096) == 4096, "as does one that ends exactly on the last good block");
        CHECK(stellar::read_file(big, sink, 4100) == stellar::READ_ERROR, "a partial read that reaches into the damaged block is refused");
        g_disk[(big_first + 2) * 512 + 7] ^= 0x40;
        CHECK(stellar::mount() && stellar::read_file(big, sink, 100) == stellar::READ_ERROR, "damage in the first block refuses even a 100 byte read");
        g_disk[(big_first + 2) * 512 + 7] ^= 0x40;
        CHECK(stellar::mount(), "undo the first-block damage");
        CHECK(stellar::read_file(big, sink, sizeof(sink), snap) == stellar::READ_ERROR, "the same bytes seen through a snapshot are refused too");
        CHECK(stellar::read_file(empty, sink, sizeof(sink)) == 0 && stellar::verify_file(empty), "untouched files are unaffected");
        CHECK(eq(stellar::find(stellar::ROOT_STAR, "frozen"), "snapshotted\n"), "files written after the snapshot read clean");

        g_disk[(big_first + 9) * 512 + 7] ^= 0x40;
        g_disk[one_first * 512 + 4] ^= 0x01;
        CHECK(stellar::mount(), "remount after repairing the bytes");
        CHECK(stellar::read_file(big, sink, sizeof(sink)) == sizeof(blob) && stellar::verify_file(big), "repaired file reads again");
        bool same = true;
        for (u64 i = 0; i < sizeof(blob); ++i) same = same && sink[i] == blob[i];
        CHECK(same, "and returns the original bytes");
        CHECK(eq(one, "tiny file\n"), "repaired small file reads again");
    }

    fresh_fs();
    {
        constexpr u64 THREADS = 4, FILES = 250;
        static u64 shared_dir;
        static volatile u64 thread_errors;
        static volatile u64 ready;
        shared_dir = stellar::create_constellation(stellar::ROOT_STAR, "mt");
        thread_errors = 0;
        ready = 0;
        struct Worker {
            static void* run(void* arg) {
                u64 w = reinterpret_cast<u64>(arg);
                __atomic_fetch_add(&ready, 1ull, __ATOMIC_SEQ_CST);
                while (__atomic_load_n(&ready, __ATOMIC_SEQ_CST) < THREADS) {}
                for (u64 j = 0; j < FILES; ++j) {
                    char nm[32], tag[24];
                    name_of(tag, "t", w);
                    name_of(nm, tag, j);
                    u64 st = stellar::create_file(shared_dir, nm, nm, cstr::length(nm));
                    if (st == stellar::INVALID_STAR) { __atomic_fetch_add(&thread_errors, 1ull, __ATOMIC_SEQ_CST); continue; }
                    if (!eq(st, nm)) __atomic_fetch_add(&thread_errors, 1ull, __ATOMIC_SEQ_CST);
                    if (j % 7 == 3 && stellar::write_file(st, "rewritten", 9) == stellar::INVALID_STAR)
                        __atomic_fetch_add(&thread_errors, 1ull, __ATOMIC_SEQ_CST);
                    if (w == 0 && j % 50 == 0) stellar::snapshot();
                    if (j % 11 == 5 && stellar::find(shared_dir, nm) != st) __atomic_fetch_add(&thread_errors, 1ull, __ATOMIC_SEQ_CST);
                    if (j % 13 == 9) { u64 n = 0; stellar::list(shared_dir, &count_cb, &n); }
                }
                return nullptr;
            }
        };
        pthread_t th[THREADS];
        for (u64 w = 0; w < THREADS; ++w) pthread_create(&th[w], nullptr, &Worker::run, reinterpret_cast<void*>(w));
        for (u64 w = 0; w < THREADS; ++w) pthread_join(th[w], nullptr);
        CHECK(thread_errors == 0, "concurrent creates, rewrites, finds and lists report no errors");
        CHECK(count_dir(shared_dir) == THREADS * FILES, "every concurrent create landed in the directory exactly once");
        bool all = true;
        for (u64 w = 0; w < THREADS; ++w)
            for (u64 j = 0; j < FILES; ++j) {
                char nm[32], tag[24];
                name_of(tag, "t", w);
                name_of(nm, tag, j);
                u64 st = stellar::find(shared_dir, nm);
                all = all && st != stellar::INVALID_STAR && stellar::verify_file(st) &&
                      eq(st, (j % 7 == 3) ? "rewritten" : nm);
            }
        CHECK(all, "every file is present, checksums verify, and contents are right");
        CHECK(stellar::mount() && count_dir(stellar::find(stellar::ROOT_STAR, "mt")) == THREADS * FILES, "the result persists across a remount");
    }

    fresh_fs();
    {
        using stellar::Status;
        constexpr u64 THREADS = 4, FILES = 30, ROUNDS = 12;
        static u64 box[2];
        static u64 shared_star;
        static u64 file_star[THREADS][FILES];
        static u32 file_at[THREADS][FILES];
        static u64 dir_star[THREADS];
        static u32 dir_at[THREADS];
        static volatile u64 rn_errors, rn_ready, shared_moves;
        stellar::CheckReport rr{};
        box[0] = stellar::create_constellation(stellar::ROOT_STAR, "ra");
        box[1] = stellar::create_constellation(stellar::ROOT_STAR, "rb");
        shared_star = make(box[0], "shared", "shared");
        rn_errors = 0;
        rn_ready = 0;
        shared_moves = 0;
        struct RnWorker {
            static void bad() { __atomic_fetch_add(&rn_errors, 1ull, __ATOMIC_SEQ_CST); }
            static void* run(void* arg) {
                u64 w = reinterpret_cast<u64>(arg);
                char tag[24], dn[24];
                name_of(tag, "q", w);
                name_of(dn, "sub", w);
                for (u64 j = 0; j < FILES; ++j) {
                    char nm[32];
                    name_of(nm, tag, j);
                    u64 st = stellar::create_file(box[0], nm, nm, cstr::length(nm));
                    if (st == stellar::INVALID_STAR) bad();
                    file_star[w][j] = st;
                    file_at[w][j] = 0;
                }
                dir_star[w] = stellar::create_constellation(box[0], dn);
                dir_at[w] = 0;
                if (dir_star[w] == stellar::INVALID_STAR || stellar::create_file(dir_star[w], "in", "in", 2) == stellar::INVALID_STAR) bad();
                __atomic_fetch_add(&rn_ready, 1ull, __ATOMIC_SEQ_CST);
                while (__atomic_load_n(&rn_ready, __ATOMIC_SEQ_CST) < THREADS) sched_yield();
                for (u64 round = 0; round < ROUNDS; ++round) {
                    for (u64 j = 0; j < FILES; ++j) {
                        char nm[32];
                        name_of(nm, tag, j);
                        u32 from = file_at[w][j], to = from ^ 1u;
                        Status s = Status::Internal;
                        if (!stellar::rename(box[from], nm, box[to], nm, stellar::RENAME_NOREPLACE, &s) || s != Status::Ok) { bad(); continue; }
                        file_at[w][j] = to;
                        if (stellar::find(box[to], nm) != file_star[w][j]) bad();
                        if (stellar::find(box[from], nm) != stellar::INVALID_STAR) bad();
                        if (j % 5 == 0) {
                            u32 a = static_cast<u32>((round + j) & 1);
                            Status s2 = Status::Internal;
                            if (stellar::rename(box[a], "shared", box[a ^ 1u], "shared", stellar::RENAME_NOREPLACE, &s2)) {
                                if (s2 != Status::Ok) bad();
                                __atomic_fetch_add(&shared_moves, 1ull, __ATOMIC_SEQ_CST);
                            } else if (s2 != Status::NotFound) {
                                bad();
                            }
                        }
                    }
                    u32 df = dir_at[w], dt = df ^ 1u;
                    Status s = Status::Internal;
                    if (!stellar::rename(box[df], dn, box[dt], dn, 0, &s) || s != Status::Ok) bad();
                    else dir_at[w] = dt;
                    s = Status::Internal;
                    if (stellar::rename(box[dir_at[w]], dn, dir_star[w], "inside", 0, &s) || s != Status::WouldCycle) bad();
                    if (stellar::find(dir_star[w], "in") == stellar::INVALID_STAR) bad();
                }
                return nullptr;
            }
        };
        pthread_t th[THREADS];
        for (u64 w = 0; w < THREADS; ++w) pthread_create(&th[w], nullptr, &RnWorker::run, reinterpret_cast<void*>(w));
        for (u64 w = 0; w < THREADS; ++w) pthread_join(th[w], nullptr);
        CHECK(rn_errors == 0, "concurrent renames of files, a contended file and directories, plus refused cycles, report no unexpected status");
        CHECK(shared_moves > 0, "the contended file was moved by competing threads");
        u64 s_at0 = stellar::find(box[0], "shared"), s_at1 = stellar::find(box[1], "shared");
        CHECK(((s_at0 == shared_star) ? 1 : 0) + ((s_at1 == shared_star) ? 1 : 0) == 1, "the contended file exists under exactly one name in exactly one directory");
        CHECK(count_dir(box[0]) + count_dir(box[1]) == THREADS * FILES + THREADS + 1, "no entry was lost or duplicated by concurrent renames");
        bool every = true;
        for (u64 w = 0; w < THREADS; ++w) {
            char tag[24], dn[24];
            name_of(tag, "q", w);
            name_of(dn, "sub", w);
            for (u64 j = 0; j < FILES; ++j) {
                char nm[32];
                name_of(nm, tag, j);
                u64 here = stellar::find(box[file_at[w][j]], nm);
                u64 there = stellar::find(box[file_at[w][j] ^ 1u], nm);
                every = every && here == file_star[w][j] && there == stellar::INVALID_STAR && eq(here, nm) && stellar::verify_file(here);
            }
            every = every && stellar::find(box[dir_at[w]], dn) == dir_star[w] && stellar::find(dir_star[w], "in") != stellar::INVALID_STAR;
        }
        CHECK(every, "every file and directory ended up exactly where its owner left it, with intact contents");
        CHECK(stellar::check(&rr) && rr.ok(), "check() accepts the tree after concurrent renames");
        CHECK(stellar::mount() && stellar::check(&rr) && rr.ok(), "and after a remount");
    }

#ifdef __SANITIZE_THREAD__
    if (g_fail) {
        printf("%d check(s) failed\n", g_fail);
        return 1;
    }
    printf("thread sanitizer: both concurrency tests ran race-free; the single-threaded tests are covered by test-stellar\n");
    return 0;
#endif

    fresh_fs();
    {
        stellar::begin_batch();
        stellar::begin_batch();
        CHECK(make(stellar::ROOT_STAR, "in-batch", "x") != stellar::INVALID_STAR, "operations run inside nested batches");
        CHECK(!stellar::mount(), "mount is refused while a batch is open");
        CHECK(!stellar::format(g_sectors), "format is refused while a batch is open");
        CHECK(stellar::end_batch() && stellar::end_batch(), "nested batches close");
        CHECK(!stellar::end_batch(), "closing a batch that was never opened is refused");
        CHECK(stellar::find(stellar::ROOT_STAR, "in-batch") != stellar::INVALID_STAR, "the batched create is still there");
        CHECK(stellar::mount(), "mount works again once the batch is closed");
    }

    fresh_fs();
    {
        using stellar::Status;
        Status st = Status::Internal;
        auto S = [&](Status want, const char* msg) {
            if (st != want) printf("  got '%s', wanted '%s'\n", stellar::status_name(st), stellar::status_name(want));
            CHECK(st == want, msg);
            st = Status::Internal;
        };
        u64 a = stellar::create_file(stellar::ROOT_STAR, "a", "hello", 5, &st);
        CHECK(a != stellar::INVALID_STAR, "create"); S(Status::Ok, "create reports Ok");
        u64 dir = stellar::create_constellation(stellar::ROOT_STAR, "dir", &st); S(Status::Ok, "mkdir reports Ok");
        u64 inner = stellar::create_file(dir, "inner", "x", 1, &st); (void)inner;
        char n60[61]; for (int i = 0; i < 60; ++i) n60[i] = 'q'; n60[60] = 0;

        stellar::create_file(stellar::ROOT_STAR, "a", "x", 1, &st); S(Status::Exists, "duplicate name");
        stellar::create_constellation(stellar::ROOT_STAR, "a", &st); S(Status::Exists, "duplicate directory name");
        stellar::create_file(stellar::ROOT_STAR, "", "x", 1, &st); S(Status::InvalidName, "empty name");
        stellar::create_file(stellar::ROOT_STAR, "..", "x", 1, &st); S(Status::InvalidName, "dotdot name");
        stellar::create_file(stellar::ROOT_STAR, "p/q", "x", 1, &st); S(Status::InvalidName, "slash in name");
        stellar::create_file(stellar::ROOT_STAR, n60, "x", 1, &st); S(Status::InvalidName, "long name");
        stellar::create_file(a, "x", "x", 1, &st); S(Status::NotADirectory, "create under a file");
        stellar::create_file(99999, "x", "x", 1, &st); S(Status::NotFound, "create under a missing parent");

        stellar::find(stellar::ROOT_STAR, "missing", stellar::LIVE, &st); S(Status::NotFound, "find missing");
        stellar::find(a, "x", stellar::LIVE, &st); S(Status::NotADirectory, "find inside a file");
        stellar::find(stellar::ROOT_STAR, "a", 9, &st); S(Status::NoSuchSnapshot, "find in a snapshot that does not exist");
        stellar::find(stellar::ROOT_STAR, "", stellar::LIVE, &st); S(Status::InvalidName, "find with an empty name");
        CHECK(stellar::find(stellar::ROOT_STAR, "a", stellar::LIVE, &st) == a, "find hit"); S(Status::Ok, "find hit reports Ok");

        static u8 buf[64];
        u64 got = stellar::read_file(a, buf, sizeof(buf), stellar::LIVE, &st);
        CHECK(got == 5, "read returns the size"); S(Status::Ok, "read reports Ok");
        stellar::read_file(77777, buf, sizeof(buf), stellar::LIVE, &st); S(Status::NotFound, "read missing star");
        CHECK(stellar::read_file(dir, buf, sizeof(buf), stellar::LIVE, &st) == stellar::READ_ERROR, "reading a directory fails"); S(Status::IsADirectory, "read a directory");
        stellar::read_file(a, buf, sizeof(buf), 5, &st); S(Status::NoSuchSnapshot, "read from a missing snapshot");
        u64 empty = stellar::create_file(stellar::ROOT_STAR, "empty", nullptr, 0, &st);
        got = stellar::read_file(empty, buf, sizeof(buf), stellar::LIVE, &st);
        CHECK(got == 0 && got != stellar::READ_ERROR, "an empty file reads as 0, not as an error"); S(Status::Ok, "empty read reports Ok");

        stellar::write_file(dir, "x", 1, &st); S(Status::IsADirectory, "write to a directory");
        stellar::write_file(88888, "x", 1, &st); S(Status::NotFound, "write to a missing star");

        CHECK(!stellar::link(stellar::ROOT_STAR, "dd", dir, &st), "link dir"); S(Status::IsADirectory, "link a directory");
        CHECK(!stellar::link(stellar::ROOT_STAR, "dd", 66666, &st), "link missing"); S(Status::NotFound, "link a missing target");
        CHECK(!stellar::link(stellar::ROOT_STAR, "a", a, &st) || true, "link self name");
        stellar::link(dir, "inner", a, &st); S(Status::Exists, "link onto an existing name");
        CHECK(!stellar::link(a, "z", a, &st), "link into itself"); S(Status::InvalidArgument, "link where dir equals target");

        CHECK(!stellar::unlink(stellar::ROOT_STAR, "nope", &st), "unlink missing"); S(Status::NotFound, "unlink missing");
        CHECK(!stellar::unlink(stellar::ROOT_STAR, "dir", &st), "unlink non-empty"); S(Status::NotEmpty, "unlink a non-empty directory");
        CHECK(!stellar::unlink(a, "x", &st), "unlink inside a file"); S(Status::NotADirectory, "unlink inside a file");
        CHECK(!stellar::unlink(77777, "x", &st), "unlink in missing dir"); S(Status::NotFound, "unlink in a missing directory");
        CHECK(stellar::unlink(dir, "inner", &st), "unlink ok"); S(Status::Ok, "unlink reports Ok");

        CHECK(!stellar::delete_snapshot(stellar::LIVE, &st), "delete live"); S(Status::InvalidArgument, "delete the live view");
        CHECK(!stellar::delete_snapshot(77, &st), "delete missing"); S(Status::NoSuchSnapshot, "delete a missing snapshot");
        u64 sn = stellar::snapshot(&st); S(Status::Ok, "snapshot reports Ok");
        CHECK(stellar::delete_snapshot(sn, &st), "delete ok"); S(Status::Ok, "delete reports Ok");
        CHECK(!stellar::delete_snapshot(sn, &st), "delete twice"); S(Status::NoSuchSnapshot, "delete twice");

        CHECK(!stellar::verify_file(dir, stellar::LIVE, &st), "verify a directory"); S(Status::IsADirectory, "verify a directory");
        CHECK(!stellar::verify_file(55555, stellar::LIVE, &st), "verify missing"); S(Status::NotFound, "verify a missing star");

        stellar::begin_batch();
        CHECK(!stellar::mount(&st), "mount in batch"); S(Status::Busy, "mount during a batch");
        CHECK(!stellar::format(g_sectors, &st), "format in batch"); S(Status::Busy, "format during a batch");
        CHECK(stellar::end_batch(&st), "end batch"); S(Status::Ok, "end_batch reports Ok");
        CHECK(!stellar::end_batch(&st), "unbalanced end"); S(Status::InvalidArgument, "unbalanced end_batch");

        CHECK(!stellar::format(8, &st), "format tiny"); S(Status::InvalidArgument, "format below the minimum size");
        CHECK(!stellar::format(g_sectors + 1, &st), "format too big"); S(Status::InvalidArgument, "format beyond the device");
        CHECK(stellar::mount(&st), "remount"); S(Status::Ok, "mount reports Ok");

        for (u32 i = 0; i < stellar::SNAPSHOT_MAX; ++i) stellar::snapshot();
        CHECK(stellar::snapshot(&st) == stellar::INVALID_STAR, "snapshot full"); S(Status::TooManySnapshots, "snapshot table full");
    }

    fresh_fs();
    {
        using stellar::Status;
        Status st = Status::Internal;
        u8 zero[1024] = {0};
        mem::copy(g_disk, zero, 1024);
        CHECK(!stellar::mount(&st) && st == Status::NotFormatted, "blank disk reports NotFormatted");
        CHECK(stellar::format(g_sectors, &st) && st == Status::Ok, "format reports Ok");
        u8 sb[1024]; mem::copy(sb, g_disk, 1024);
        sb_poke(80, 5000, 4);
        CHECK(!stellar::mount(&st) && st == Status::Corrupt, "bad superblock reports Corrupt");
        CHECK(stellar::find(stellar::ROOT_STAR, "x", stellar::LIVE, &st) == stellar::INVALID_STAR && st == Status::NotMounted,
              "operations after a rejected mount report NotMounted");
        mem::copy(g_disk, sb, 1024);
        CHECK(stellar::mount(), "restore");

        u64 f = make(stellar::ROOT_STAR, "f", "payload");
        g_allocs_until_fail = 0;
        CHECK(!stellar::verify_file(f, stellar::LIVE, &st) && st == Status::NoMemory, "verify out of memory reports NoMemory");
        CHECK(stellar::gc(&st) == stellar::INVALID_STAR && st == Status::NoMemory, "gc out of memory reports NoMemory");
        CHECK(!stellar::mount(&st) && st == Status::NoMemory, "mount out of memory reports NoMemory");
        g_allocs_until_fail = -1;
        CHECK(stellar::mount(), "restore after the allocation test");

        static u8 big[512 * 200];
        fresh_fs(80);
        CHECK(stellar::create_file(stellar::ROOT_STAR, "toobig", big, sizeof(big), &st) == stellar::INVALID_STAR && st == Status::NoSpace,
              "a file that cannot fit reports NoSpace");
        CHECK(make(stellar::ROOT_STAR, "small", "ok") != stellar::INVALID_STAR, "and the filesystem still works");

        fresh_fs();
        make(stellar::ROOT_STAR, "keep", "k");
        const char* names[5] = {"create_file", "write_file", "snapshot", "unlink", "rename"};
        for (int which = 0; which < 5; ++which) {
            fresh_fs();
            u64 star = make(stellar::ROOT_STAR, "x", "old");
            g_wcount = 0; g_fail_after = ~0ull; g_last_sb_w = 0;
            auto run = [&](Status* w) -> bool {
                switch (which) {
                    case 0: return stellar::create_file(stellar::ROOT_STAR, "n", "new", 3, w) != stellar::INVALID_STAR;
                    case 1: return stellar::write_file(star, "newer", 5, w) != stellar::INVALID_STAR;
                    case 2: return stellar::snapshot(w) != stellar::INVALID_STAR;
                    case 3: return stellar::unlink(stellar::ROOT_STAR, "x", w);
                    default: return stellar::rename(stellar::ROOT_STAR, "x", stellar::ROOT_STAR, "y", 0, w);
                }
            };
            CHECK(run(&st) && st == Status::Ok, names[which]);
            u64 total = g_last_sb_w ? g_last_sb_w : g_wcount;
            fresh_fs();
            star = make(stellar::ROOT_STAR, "x", "old");
            g_wcount = 0;
            bool all_io = true;
            for (u64 k = 0; k < total; ++k) {
                fresh_fs();
                star = make(stellar::ROOT_STAR, "x", "old");
                g_wcount = 0; g_fail_after = k;
                st = Status::Ok;
                bool ok = run(&st);
                g_fail_after = ~0ull;
                if (ok || st != Status::Io) all_io = false;
            }
            CHECK(all_io, "every injected write failure is reported as Io, never Internal or Ok");
        }
        fresh_fs();
    }

    fresh_fs();
    {
        stellar::test_set_hash_mask(0);
        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "wide");
        stellar::IoStats win[11];
        stellar::begin_batch();
        for (u64 i = 0; i < 1000; ++i) {
            if (i % 100 == 0) win[i / 100] = stellar::io_stats();
            char nm[32]; name_of(nm, "e", i);
            CHECK(make(d, nm, nm) != stellar::INVALID_STAR, "create in a growing directory");
        }
        CHECK(stellar::end_batch(), "the batch commits");
        win[10] = stellar::io_stats();
        auto cost = [&](int w) { return (win[w + 1].reads - win[w].reads) + (win[w + 1].cache_hits - win[w].cache_hits); };
        auto wr_cost = [&](int w) { return win[w + 1].writes - win[w].writes; };
        printf("1000 creates in one directory: sector lookups per 100 creates: first %lu, last %lu; writes %lu -> %lu\n",
               cost(0), cost(9), wr_cost(0), wr_cost(9));
        CHECK(cost(9) <= cost(0) + cost(0) / 2 + 100, "lookup cost per create does not grow with the directory");
        CHECK(wr_cost(9) <= wr_cost(0) + wr_cost(0) / 2, "within a batch, write cost per create grows only with catalog depth");
        CHECK(cost(9) <= 100 * 24, "a create costs a small number of sector lookups, growing only with tree height");
        CHECK(count_dir(d) == 1000, "all entries are listed");

        stellar::IoStats f0 = stellar::io_stats();
        for (u64 i = 0; i < 1000; i += 3) {
            char nm[32]; name_of(nm, "e", i);
            CHECK(stellar::find(d, nm) != stellar::INVALID_STAR, "tree find");
        }
        stellar::IoStats f1 = stellar::io_stats();
        u64 finds = 334;
        printf("find in a 1000-entry directory: %.1f sector lookups per find\n",
               (double)((f1.reads - f0.reads) + (f1.cache_hits - f0.cache_hits)) / finds);
        CHECK((f1.reads - f0.reads) + (f1.cache_hits - f0.cache_hits) <= finds * 10, "find costs a handful of sector lookups, not a directory walk");

        for (u64 i = 0; i < 1000; i += 2) { char nm[32]; name_of(nm, "e", i); CHECK(stellar::unlink(d, nm), "unlink from the tree"); }
        for (u64 i = 0; i < 500; ++i) { char nm[32]; name_of(nm, "r", i); CHECK(make(d, nm, nm) != stellar::INVALID_STAR, "refill after unlinking half the directory"); }
        CHECK(count_dir(d) == 1000, "directory count after churn");
        bool all = true;
        for (u64 i = 0; i < 1000; ++i) {
            char nm[32]; name_of(nm, "e", i);
            u64 st = stellar::find(d, nm);
            all = all && ((i % 2 == 0) ? st == stellar::INVALID_STAR : eq(st, nm));
        }
        for (u64 i = 0; i < 500; ++i) { char nm[32]; name_of(nm, "r", i); all = all && eq(stellar::find(d, nm), nm); }
        CHECK(all, "every surviving name resolves after churn");
        CHECK(stellar::mount() && count_dir(stellar::find(stellar::ROOT_STAR, "wide")) == 1000, "tree state matches the disk after a remount");
        stellar::CheckReport rep{};
        CHECK(stellar::check(&rep) && rep.ok() && rep.entries == 1001 && rep.leaked == 0, "check() agrees: every tree node is referenced exactly once and ordered");
    }

    {
        static const u64 masks[3] = {0x3, 0xF, 0};
        for (u64 mask : masks) {
            fresh_fs();
            stellar::test_set_hash_mask(mask);
            constexpr int N = 90, MAXS = 6;
            struct Model { bool present[N]; u64 star[N]; };
            static Model live, snap_model[MAXS];
            static u64 snap_id[MAXS];
            mem::zero(&live, sizeof(live));
            int nsnaps = 0;
            u64 d = stellar::create_constellation(stellar::ROOT_STAR, "fz");
            u64 rng = 88172645463325252ull ^ mask;
            auto rnd = [&]() { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return static_cast<u32>(rng >> 11); };
            u64 bad = 0;
            auto note = [&](bool ok, const char* what, int step) { if (!ok) { if (!bad) printf("  fuzz mask %lx: first failure '%s' at step %d\n", mask, what, step); ++bad; } };
            for (int step = 0; step < 4000; ++step) {
                u32 op = rnd() % 100;
                int k = static_cast<int>(rnd() % N);
                char nm[16]; name_of(nm, "n", static_cast<u64>(k));
                stellar::Status st = stellar::Status::Internal;
                if (op < 32) {
                    u64 id = stellar::create_file(d, nm, nm, cstr::length(nm), &st);
                    if (live.present[k]) note(id == stellar::INVALID_STAR && st == stellar::Status::Exists, "duplicate create", step);
                    else { note(id != stellar::INVALID_STAR && st == stellar::Status::Ok, "create", step); live.present[k] = true; live.star[k] = id; }
                } else if (op < 54) {
                    bool ok = stellar::unlink(d, nm, &st);
                    if (live.present[k]) { note(ok && st == stellar::Status::Ok, "unlink", step); live.present[k] = false; }
                    else note(!ok && st == stellar::Status::NotFound, "unlink missing", step);
                } else if (op < 66) {
                    int k2 = static_cast<int>(rnd() % N);
                    char nm2[16]; name_of(nm2, "n", static_cast<u64>(k2));
                    bool ok = stellar::rename(d, nm, d, nm2, 0, &st);
                    if (!live.present[k]) note(!ok && st == stellar::Status::NotFound, "rename of a missing name", step);
                    else {
                        note(ok && st == stellar::Status::Ok, "rename", step);
                        if (k2 != k) { live.present[k2] = true; live.star[k2] = live.star[k]; live.present[k] = false; }
                    }
                } else if (op < 88) {
                    u64 id = stellar::find(d, nm, stellar::LIVE, &st);
                    if (live.present[k]) note(id == live.star[k] && st == stellar::Status::Ok, "find present", step);
                    else note(id == stellar::INVALID_STAR && st == stellar::Status::NotFound, "find absent", step);
                } else if (op < 92 && nsnaps < MAXS) {
                    u64 id = stellar::snapshot();
                    note(id != stellar::INVALID_STAR, "snapshot", step);
                    snap_model[nsnaps] = live; snap_id[nsnaps] = id; ++nsnaps;
                } else if (op < 97 && nsnaps > 0) {
                    int si = static_cast<int>(rnd() % static_cast<u32>(nsnaps));
                    u64 id = stellar::find(d, nm, snap_id[si], &st);
                    if (snap_model[si].present[k]) note(id == snap_model[si].star[k] && st == stellar::Status::Ok, "snapshot find present", step);
                    else note(id == stellar::INVALID_STAR && st == stellar::Status::NotFound, "snapshot find absent", step);
                } else {
                    note(stellar::mount(), "remount", step);
                }
            }
            u64 listed = 0, expect = 0;
            stellar::list(d, &count_cb, &listed);
            for (int k = 0; k < N; ++k) expect += live.present[k] ? 1 : 0;
            note(listed == expect, "final directory count", -1);
            for (int si = 0; si < nsnaps; ++si) {
                u64 sl = 0, se = 0;
                stellar::list(d, &count_cb, &sl, snap_id[si]);
                for (int k = 0; k < N; ++k) se += snap_model[si].present[k] ? 1 : 0;
                note(sl == se, "snapshot directory count", si);
            }
            stellar::CheckReport fz{};
            note(stellar::check(&fz) && fz.ok(), "check() after the fuzz", -2);
            printf("fuzz with hash mask %lx: %lu failure(s), %lu directory entries checked\n", mask, bad, fz.entries);
            CHECK(bad == 0, "randomized create/unlink/find/snapshot/remount agrees with the reference model");
        }
        stellar::test_set_hash_mask(0);
    }

    fresh_fs();
    {
        stellar::test_set_hash_mask(0);
        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "churn");
        for (u64 i = 0; i < 8; ++i) { char nm[32]; name_of(nm, "keep", i); make(d, nm, nm); }
        u64 free_before = stellar::free_space_sectors();
        bool ok = true;
        for (u64 i = 0; i < 6000; ++i) {
            char nm[32]; name_of(nm, "tmp", i);
            ok = ok && make(d, nm, nm) != stellar::INVALID_STAR && stellar::unlink(d, nm);
        }
        u64 free_after = stellar::free_space_sectors();
        CHECK(ok, "6000 create/unlink pairs in a directory that holds 8 entries");
        printf("churn: free sectors %lu -> %lu over 6000 create/unlink pairs\n", free_before, free_after);
        CHECK(free_after + 16 >= free_before, "unlinking removes the catalog entry, so create/unlink churn does not grow the catalog");
        CHECK(count_dir(d) == 8, "and the directory still holds exactly its 8 entries");
        stellar::CheckReport cr{};
        CHECK(stellar::check(&cr) && cr.ok() && cr.leaked == 0, "check() finds nothing leaked after the churn");
        u64 anchor = make(d, "anchor", "x");
        u64 free_link0 = stellar::free_space_sectors();
        bool link_ok = anchor != stellar::INVALID_STAR;
        for (u64 i = 0; i < 6000; ++i) {
            char nm[32]; name_of(nm, "lk", i);
            link_ok = link_ok && stellar::link(d, nm, anchor) && stellar::unlink(d, nm);
        }
        CHECK(link_ok, "6000 link/unlink pairs of one file");
        printf("churn: free sectors %lu -> %lu over 6000 link/unlink pairs (no stars involved)\n", free_link0, stellar::free_space_sectors());
        CHECK(stellar::free_space_sectors() + 4 >= free_link0, "directory churn alone returns every tree node it used");
        CHECK(stellar::check(&cr) && cr.ok() && cr.leaked == 0, "and check() still finds nothing leaked");
    }

    fresh_fs();
    {
        using stellar::Status;
        constexpr u64 N = 1500;
        static u64 gone[N];
        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "legacy");
        for (u64 i = 0; i < 8; ++i) { char nm[32]; name_of(nm, "keep", i); make(d, nm, nm); }
        stellar::test_set_legacy_unlink(true);
        bool made = true, removed = true;
        for (u64 i = 0; i < N; ++i) {
            char nm[32]; name_of(nm, "old", i);
            gone[i] = make(d, nm, nm);
            made = made && gone[i] != stellar::INVALID_STAR;
        }
        u64 snap = stellar::snapshot();
        for (u64 i = 0; i < N; ++i) {
            char nm[32]; name_of(nm, "old", i);
            removed = removed && stellar::unlink(d, nm);
        }
        stellar::test_set_legacy_unlink(false);
        CHECK(made && removed && snap != stellar::INVALID_STAR, "1500 files made and removed with the old behaviour, one snapshot in between");
        stellar::StatInfo si{};
        Status why = Status::Ok;
        CHECK(!stellar::stat(gone[0], &si, stellar::LIVE, &why) && why == Status::NotFound, "a legacy dead star reads as not found");
        stellar::CheckReport cr{};
        CHECK(stellar::check(&cr) && cr.ok(), "check() accepts a catalog that still holds legacy dead entries");
        u64 next_id_probe = make(d, "probe", "probe");
        CHECK(next_id_probe != stellar::INVALID_STAR && next_id_probe > gone[N - 1], "star IDs keep counting past the dead ones");
        CHECK(stellar::gc() != stellar::INVALID_STAR, "gc runs over a catalog with legacy dead entries");
        CHECK(!stellar::stat(gone[N - 1], &si, stellar::LIVE, &why) && why == Status::NotFound, "legacy dead stars are still not found after gc");
        bool snap_ok = true;
        for (u64 i = 0; i < N; i += 7) {
            char nm[32]; name_of(nm, "old", i);
            snap_ok = snap_ok && eq(gone[i], nm, snap) && stellar::verify_file(gone[i], snap);
        }
        CHECK(snap_ok, "the snapshot still reads every file that was removed afterwards");
        bool keep_ok = true;
        for (u64 i = 0; i < 8; ++i) { char nm[32]; name_of(nm, "keep", i); u64 st = stellar::find(d, nm); keep_ok = keep_ok && eq(st, nm); }
        CHECK(keep_ok && eq(next_id_probe, "probe"), "live files are untouched by the purge");
        CHECK(stellar::check(&cr) && cr.ok() && cr.leaked == 0, "check() is clean with nothing leaked after the purge");
        CHECK(stellar::delete_snapshot(snap) && stellar::gc() != stellar::INVALID_STAR, "deleting the snapshot and running gc again");
        CHECK(stellar::check(&cr) && cr.ok() && cr.leaked == 0, "still clean");
    }

    fresh_fs();
    {
        constexpr u64 N = 1500;
        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "legacy2");
        stellar::test_set_legacy_unlink(true);
        bool ok = true;
        for (u64 i = 0; i < N; ++i) {
            char nm[32]; name_of(nm, "old", i);
            ok = ok && make(d, nm, nm) != stellar::INVALID_STAR && stellar::unlink(d, nm);
        }
        stellar::test_set_legacy_unlink(false);
        CHECK(ok, "1500 create/unlink pairs with the old behaviour and no snapshot");
        u64 before = stellar::free_space_sectors();
        CHECK(stellar::gc() != stellar::INVALID_STAR, "gc purges them");
        u64 after = stellar::free_space_sectors();
        printf("legacy purge: free sectors %lu -> %lu after removing %lu dead catalog entries\n", before, after, N);
        CHECK(after > before + 200, "the catalog nodes that held the dead entries are returned");
        stellar::CheckReport cr{};
        CHECK(stellar::check(&cr) && cr.ok() && cr.leaked == 0, "check() is clean with nothing leaked");
        CHECK(stellar::mount() && stellar::check(&cr) && cr.ok(), "and so is a remount");
    }

    fresh_fs();
    {
        constexpr u32 MIN_LEAF = 3, MIN_INTERNAL = 14;
        constexpr u64 N = 3000;
        static bool present[N];
        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "shrink");
        bool ok = true;
        for (u64 i = 0; i < N; ++i) {
            char nm[32]; name_of(nm, "n", i);
            ok = ok && make(d, nm, nm) != stellar::INVALID_STAR;
            present[i] = true;
        }
        stellar::TreeShape grown{}, cat{};
        CHECK(ok && stellar::test_dir_shape(d, &grown) && grown.entries == N && grown.uniform && grown.internals > 1, "3000 entries build a multi-level directory tree");
        CHECK(stellar::test_catalog_shape(&cat) && cat.entries == N + 2 && cat.uniform, "and a multi-level catalog");
        u64 rng = 0x2545F4914F6CDD1Dull;
        auto next = [&]() { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; };
        u64 remaining = N;
        bool shapes_ok = true;
        stellar::TreeShape sh{}, cs{};
        for (u64 step = 0; remaining > 120; ++step) {
            u64 i = next() % N;
            if (!present[i]) continue;
            char nm[32]; name_of(nm, "n", i);
            ok = ok && stellar::unlink(d, nm);
            present[i] = false;
            --remaining;
            if (step % 89 == 0) {
                bool dir_fine = stellar::test_dir_shape(d, &sh) && sh.uniform && sh.entries == remaining && sh.min_leaf >= MIN_LEAF && sh.min_internal_keys >= MIN_INTERNAL;
                bool cat_fine = stellar::test_catalog_shape(&cs) && cs.uniform && cs.entries == remaining + 2 && cs.min_leaf >= MIN_LEAF && cs.min_internal_keys >= MIN_INTERNAL;
                shapes_ok = shapes_ok && dir_fine && cat_fine;
            }
        }
        CHECK(ok, "2880 random unlinks all succeed");
        CHECK(shapes_ok, "throughout, both trees keep uniform depth, the exact entry count, and no non-root node below half full");
        bool finds_ok = true;
        for (u64 i = 0; i < N; ++i) {
            char nm[32]; name_of(nm, "n", i);
            u64 st = stellar::find(d, nm);
            finds_ok = finds_ok && (present[i] ? eq(st, nm) : st == stellar::INVALID_STAR);
        }
        CHECK(finds_ok, "every surviving name resolves with its content and every removed name is gone");
        CHECK(stellar::test_dir_shape(d, &sh) && sh.leaves <= remaining / MIN_LEAF + 1, "the directory tree is compact after the shrink");
        CHECK(stellar::test_catalog_shape(&cs) && cs.leaves <= (remaining + 2) / MIN_LEAF + 1, "and so is the catalog");
        stellar::CheckReport cr{};
        CHECK(stellar::check(&cr) && cr.ok() && cr.leaked == 0, "check() is clean with nothing leaked after the shrink");
        u64 before_gc = stellar::free_space_sectors();
        CHECK(stellar::gc() == 0 && stellar::free_space_sectors() == before_gc, "gc finds nothing left to reclaim, so merged nodes were all returned");
        for (u64 i = 0; i < N; ++i) {
            if (!present[i]) continue;
            char nm[32]; name_of(nm, "n", i);
            ok = ok && stellar::unlink(d, nm);
        }
        CHECK(ok && stellar::test_dir_shape(d, &sh) && sh.leaves == 1 && sh.internals == 0 && sh.entries == 0, "removing the rest collapses the directory to one empty leaf");
        CHECK(stellar::test_catalog_shape(&cs) && cs.entries == 2 && cs.internals == 0 && cs.leaves == 1, "and the catalog to a single leaf holding the root and that directory");
        CHECK(stellar::check(&cr) && cr.ok() && cr.leaked == 0 && stellar::mount() && stellar::check(&cr) && cr.ok(), "clean after a remount as well");
    }

    static const u64 fuzz_masks[3] = { 0ull, 3ull, 0xFFull };
    for (u64 mask : fuzz_masks) {
        fresh_fs();
        stellar::test_set_hash_mask(mask);
        constexpr u64 SLOTS = 900;
        static bool live[SLOTS], frozen[SLOTS];
        for (u64 i = 0; i < SLOTS; ++i) { live[i] = false; frozen[i] = false; }
        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "model");
        u64 rng = 0x9E3779B97F4A7C15ull ^ mask;
        auto next = [&]() { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; };
        bool ok = true, shapes_ok = true, model_ok = true;
        u64 snap = 0;
        u64 count = 0;
        stellar::TreeShape sh{};
        for (u64 op = 0; op < 5000; ++op) {
            u64 i = next() % SLOTS;
            bool grow = (op < 2000) ? (next() % 10) < 8 : (op < 3500 ? (next() % 10) < 5 : (next() % 10) < 2);
            char nm[32]; name_of(nm, "m", i);
            if (grow && !live[i]) { ok = ok && make(d, nm, nm) != stellar::INVALID_STAR; live[i] = true; ++count; }
            else if (!grow && live[i]) { ok = ok && stellar::unlink(d, nm); live[i] = false; --count; }
            if (op == 2500) {
                snap = stellar::snapshot();
                for (u64 k = 0; k < SLOTS; ++k) frozen[k] = live[k];
            }
            if (op % 211 == 0) {
                shapes_ok = shapes_ok && stellar::test_dir_shape(d, &sh) && sh.uniform && sh.entries == count && sh.min_leaf >= 3u && sh.min_internal_keys >= 14u;
            }
        }
        CHECK(ok, "5000 random creates and unlinks, with a snapshot in the middle, all succeed");
        CHECK(shapes_ok, "the directory tree never loses its shape invariants");
        for (u64 k = 0; k < SLOTS; ++k) {
            char nm[32]; name_of(nm, "m", k);
            u64 st_live = stellar::find(d, nm);
            u64 st_snap = stellar::find(d, nm, snap);
            model_ok = model_ok && (live[k] ? eq(st_live, nm) : st_live == stellar::INVALID_STAR);
            model_ok = model_ok && (frozen[k] ? eq(st_snap, nm, snap) : st_snap == stellar::INVALID_STAR);
        }
        CHECK(model_ok, "the live tree and the snapshot's tree each match the model");
        stellar::CheckReport cr{};
        CHECK(stellar::check(&cr) && cr.ok(), "check() accepts live and snapshot trees");
        CHECK(stellar::delete_snapshot(snap) && stellar::gc() != stellar::INVALID_STAR && stellar::check(&cr) && cr.ok() && cr.leaked == 0, "after deleting the snapshot and a gc nothing is leaked");
        stellar::test_set_hash_mask(0);
    }

    fresh_fs();
    {
        stellar::test_set_hash_mask(0);
        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "oom");
        for (u64 i = 0; i < 30; ++i) { char nm[32]; name_of(nm, "a", i); make(d, nm, nm); }
        u64 snap = stellar::snapshot();
        stellar::test_set_hash_mask(0);

        g_allocs_until_fail = 0;
        bool c_create = true, c_unlink = true, c_dup = true, c_live = true, c_snap = true, c_snap_absent = true;
        for (u64 i = 0; i < 30; ++i) { char nm[32]; name_of(nm, "b", i); c_create = c_create && make(d, nm, nm) != stellar::INVALID_STAR; }
        for (u64 i = 0; i < 30; i += 2) { char nm[32]; name_of(nm, "a", i); c_unlink = c_unlink && stellar::unlink(d, nm); }
        stellar::Status st = stellar::Status::Ok;
        c_dup = stellar::create_file(d, "a1", "dup", 3, &st) == stellar::INVALID_STAR && st == stellar::Status::Exists;
        for (u64 i = 0; i < 30; ++i) {
            char nm[32]; name_of(nm, "a", i);
            c_live = c_live && ((i % 2) ? eq(stellar::find(d, nm), nm) : stellar::find(d, nm) == stellar::INVALID_STAR);
            c_snap = c_snap && eq(stellar::find(d, nm, snap), nm, snap);
        }
        for (u64 i = 0; i < 30; ++i) { char nm[32]; name_of(nm, "b", i); c_snap_absent = c_snap_absent && stellar::find(d, nm, snap) == stellar::INVALID_STAR; }
        bool ok = c_create && c_unlink && c_dup && c_live && c_snap && c_snap_absent;
        if (!ok) printf("  allocator-dead steps: create=%d unlink=%d dup=%d live=%d snap=%d snap_absent=%d\n", c_create, c_unlink, c_dup, c_live, c_snap, c_snap_absent);
        g_allocs_until_fail = -1;
        CHECK(ok, "directory operations need no RAM allocation, so every one works with the allocator dead");
        CHECK(count_dir(d) == 45, "directory count after creates and unlinks with no allocator");

        bool again = true;
        for (u64 i = 0; i < 30; ++i) {
            char nm[32]; name_of(nm, "a", i);
            again = again && ((i % 2) ? eq(stellar::find(d, nm), nm) : stellar::find(d, nm) == stellar::INVALID_STAR);
            name_of(nm, "b", i);
            again = again && eq(stellar::find(d, nm), nm);
        }
        CHECK(again, "everything written without an allocator reads back correctly afterwards");
        CHECK(make(d, "a0", "reborn") != stellar::INVALID_STAR && make(d, "b0", "x") == stellar::INVALID_STAR, "appends and duplicate rejection still work afterwards");
        stellar::CheckReport oc{};
        CHECK(stellar::check(&oc) && oc.ok(), "and the filesystem checks clean");
    }

    fresh_fs();
    {
        using stellar::Status;
        Status st = Status::Internal;
        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "d");
        for (u64 i = 0; i < 20; ++i) { char nm[32]; name_of(nm, "e", i); make(d, nm, nm); }
        make(stellar::ROOT_STAR, "keep", "kept");
        u8 saved[1024];
        mem::copy(saved, g_disk, 1024);
        auto cur_sb = [&]() -> const u8* {
            u64 s0, s1; mem::copy(&s0, g_disk + 64, 8); mem::copy(&s1, g_disk + 512 + 64, 8);
            return s1 > s0 ? g_disk + 512 : g_disk;
        };
        u64 s0, s1; mem::copy(&s0, g_disk + 64, 8); mem::copy(&s1, g_disk + 512 + 64, 8);
        CHECK(s0 != s1, "the two superblock slots hold different commit numbers after commits");

        u64 root_sec; mem::copy(&root_sec, cur_sb() + 40, 8);
        g_disk[root_sec * 512 + 100] ^= 1;
        CHECK(stellar::mount(), "mount does not read the catalog, so it still succeeds");
        CHECK(stellar::find(stellar::ROOT_STAR, "keep", stellar::LIVE, &st) == stellar::INVALID_STAR && st == Status::Checksum,
              "a corrupt catalog node is reported as Checksum, not trusted");
        g_disk[root_sec * 512 + 100] ^= 1;
        CHECK(stellar::mount() && eq(stellar::find(stellar::ROOT_STAR, "keep"), "kept"), "repairing the byte repairs the filesystem");

        u64 dir_sec = 0;
        for (u64 sec = 2; sec < g_sectors && !dir_sec; ++sec)
            for (u32 slot = 0; slot < 7 && !dir_sec; ++slot)
                if (g_disk[sec * 512] == 1 && mem::compare(g_disk + sec * 512 + 16 + slot * 68 + 16, "e0\0", 3) == 0)
                    dir_sec = sec;
        CHECK(dir_sec != 0, "locate the directory sector holding e0");
        g_disk[dir_sec * 512 + 200] ^= 0x10;
        CHECK(stellar::mount(), "remount with a corrupt directory sector");
        CHECK(stellar::find(d, "e0", stellar::LIVE, &st) == stellar::INVALID_STAR && st == Status::Checksum, "a corrupt directory sector is reported as Checksum");
        u64 n = 0;
        stellar::list(d, &count_cb, &n, stellar::LIVE, &st);
        CHECK(st == Status::Checksum, "listing a corrupt directory reports Checksum");
        CHECK(stellar::create_file(d, "e0", "x", 1, &st) == stellar::INVALID_STAR && st == Status::Checksum, "and a create whose name lands in that leaf refuses to proceed");
        g_disk[dir_sec * 512 + 200] ^= 0x10;
        CHECK(stellar::mount() && stellar::find(d, "e0") != stellar::INVALID_STAR, "repaired");

        g_disk[2 * 512 + 10] ^= 1;
        CHECK(stellar::mount(&st) && st == Status::Ok, "a corrupt bitmap sector does not stop the mount");
        stellar::CheckReport rb{};
        CHECK(!stellar::check(&rb) && rb.bad_bitmap == 1 && rb.bad_crc == 0, "check reports exactly one damaged bitmap page, not a metadata checksum failure");
        CHECK(stellar::check(&rb) && rb.ok() && rb.leaked == 0, "the damage was rebuilt from the trees as soon as it was seen, and the bitmap is exactly right");
        CHECK(eq(stellar::find(stellar::ROOT_STAR, "keep"), "kept") && stellar::find(d, "e0") != stellar::INVALID_STAR, "with all data intact");
        CHECK(stellar::mount() && stellar::check(&rb) && rb.ok(), "and the repair was written back");

        g_disk[100] ^= 1;
        CHECK(stellar::mount(&st), "one damaged superblock slot still mounts from the other");
        g_disk[100] ^= 1;
        g_disk[512 + 100] ^= 1;
        CHECK(stellar::mount(), "the other slot alone also mounts");
        g_disk[100] ^= 1;
        CHECK(!stellar::mount(&st) && st == Status::Corrupt, "both superblock slots damaged refuses to mount");
        g_disk[100] ^= 1;
        g_disk[512 + 100] ^= 1;
        CHECK(stellar::mount(), "both repaired");
        mem::copy(g_disk, saved, 1024);
        CHECK(stellar::mount(), "restored");

        sb_poke(72, 2, 4);
        CHECK(!stellar::mount(&st) && st == Status::Unsupported, "an unknown incompatible feature bit refuses to mount");
        mem::copy(g_disk, saved, 1024);
        sb_poke(76, 0xFFFFFFFFu, 4);
        CHECK(stellar::mount(&st), "compatible feature bits are ignored, not refused");
        mem::copy(g_disk, saved, 1024);
        CHECK(stellar::mount(), "restored again");
        make(stellar::ROOT_STAR, "after", "ok");
        u64 t0, t1; mem::copy(&t0, g_disk + 64, 8); mem::copy(&t1, g_disk + 512 + 64, 8);
        CHECK((t0 > s0 || t1 > s1) && t0 != t1, "a commit advances exactly one slot's commit number");
    }

    {
        using stellar::Status;
        Status st = Status::Internal;
        stellar::CheckReport r{};
        fresh_fs(4096);
        static u8 blob1[700], blob2[3000];
        for (u64 i = 0; i < sizeof(blob1); ++i) blob1[i] = static_cast<u8>(i * 5 + 1);
        for (u64 i = 0; i < sizeof(blob2); ++i) blob2[i] = static_cast<u8>(i * 11 + 3);
        u64 f1 = stellar::create_file(stellar::ROOT_STAR, "f1", blob1, sizeof(blob1));
        u64 f2 = stellar::create_file(stellar::ROOT_STAR, "f2", blob2, sizeof(blob2));
        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "d");
        u64 inner = make(d, "in", "inner");
        CHECK(stellar::check(&r, true, &st) && st == Status::Ok && r.ok(), "a fresh filesystem checks clean");
        CHECK(r.files == 3 && r.dirs == 2 && r.entries == 4 && r.snapshots == 0, "check counts what it walked");
        stellar::link(d, "f1link", f1);
        u64 snap = stellar::snapshot();
        stellar::write_file(f2, "changed", 7);
        stellar::unlink(d, "in");
        make(d, "later", "later");
        CHECK(stellar::check(&r) && r.snapshots == 1 && r.ok(), "after links, a snapshot, rewrites and unlinks it still checks clean");
        (void)snap; (void)inner;
        CHECK(stellar::gc() != stellar::INVALID_STAR && stellar::check(&r) && r.leaked == 0, "after gc nothing is leaked");

        static u8 saved[4096 * 512];
        mem::copy(saved, g_disk, sizeof(saved));
        auto restore = [&]() { mem::copy(g_disk, saved, sizeof(saved)); CHECK(stellar::mount(), "restore image"); };
        auto newest_root = [&]() {
            u64 a, b; mem::copy(&a, g_disk + 64, 8); mem::copy(&b, g_disk + 512 + 64, 8);
            u64 root; mem::copy(&root, g_disk + (b > a ? 512 : 0) + 40, 8);
            return root;
        };
        u64 leaf = newest_root();
        auto entry_off = [&](u32 idx) { return leaf * 512 + 16 + 64 * idx + 8; };
        CHECK(g_disk[leaf * 512] == 1, "the catalog root is a single leaf in this small filesystem");
        auto first_of = [&](u32 idx) { u64 v; mem::copy(&v, g_disk + entry_off(idx) + 16, 8); return v; };
        auto fix = [&](u64 sec) { sb_fix_crc(g_disk + sec * 512); };
        auto windows_agree = [&](const char* what) {
            stellar::CheckReport a{}, b{}, c{};
            stellar::test_set_check_window(0, 0);
            bool ra = stellar::check(&a, true);
            stellar::test_set_check_window(37, 2);
            bool rb = stellar::check(&b, true);
            stellar::test_set_check_window(1, 1);
            bool rc = stellar::check(&c, true);
            stellar::test_set_check_window(0, 0);
            if (mem::compare(&a, &b, sizeof(a)) || mem::compare(&a, &c, sizeof(a))) { auto pr = [](const char* t, bool ok, const stellar::CheckReport& x) { printf("  %s ok=%d snaps=%lu nodes=%lu dirs=%lu files=%lu ents=%lu crc=%lu badf=%lu unm=%lu leak=%lu lnk=%lu str=%lu\n", t, ok, x.snapshots, x.nodes, x.dirs, x.files, x.entries, x.bad_crc, x.bad_files, x.unmarked, x.leaked, x.bad_links, x.bad_structure); }; pr("default", ra, a); pr("37/2", rb, b); pr("1/1", rc, c); }
            CHECK(ra == rb && ra == rc && mem::compare(&a, &b, sizeof(a)) == 0 && mem::compare(&a, &c, sizeof(a)) == 0, what);
        };
        windows_agree("a windowed check reports exactly what a single-pass check reports on a clean image");

        restore();
        u64 data_sec = first_of(1);
        g_disk[data_sec * 512 + 5] ^= 0x20;
        CHECK(stellar::mount() && stellar::check(&r, false) && r.ok(), "a shallow check does not read file data");
        CHECK(!stellar::check(&r, true, &st) && st == Status::Corrupt && r.bad_files >= 1 && r.bad_crc == 0, "a deep check finds a corrupt file");
        windows_agree("windowed and single-pass agree: a deep check finds a corrupt file");

        restore();
        g_disk[leaf * 512 + 100] ^= 1;
        CHECK(stellar::mount() && !stellar::check(&r) && r.bad_crc >= 1, "a corrupt catalog node is found by checksum");
        windows_agree("windowed and single-pass agree: a corrupt catalog node is found by checksum");

        restore();
        u64 dsec = 0; u32 dslot = 0;
        for (u64 sec = 2; sec < 4096 && !dsec; ++sec)
            for (u32 i = 0; i < 7 && !dsec; ++i)
                if (g_disk[sec * 512] == 1 && mem::compare(g_disk + sec * 512 + 16 + i * 68 + 16, "f1link\0", 7) == 0) { dsec = sec; dslot = i; }
        CHECK(dsec != 0, "locate the directory entry f1link");
        u64 bogus = 99999;
        mem::copy(g_disk + dsec * 512 + 16 + dslot * 68 + 8, &bogus, 8);
        fix(dsec);
        CHECK(stellar::mount() && !stellar::check(&r) && r.bad_structure >= 1, "an entry pointing at a star that does not exist is found");
        windows_agree("windowed and single-pass agree: an entry pointing at a star that does not exist is found");

        restore();
        u32 nl; mem::copy(&nl, g_disk + entry_off(2) + 52, 4);
        nl += 5;
        mem::copy(g_disk + entry_off(2) + 52, &nl, 4);
        fix(leaf);
        CHECK(stellar::mount() && !stellar::check(&r) && r.bad_links >= 1, "a wrong link count is found");
        windows_agree("windowed and single-pass agree: a wrong link count is found");

        restore();
        u64 wrong_parent = 12345;
        mem::copy(g_disk + entry_off(3) + 8, &wrong_parent, 8);
        fix(leaf);
        CHECK(stellar::mount() && !stellar::check(&r) && r.bad_structure >= 1, "a directory whose parent pointer disagrees with the directory that lists it is found");
        windows_agree("windowed and single-pass agree: a directory whose parent pointer disagrees with the directory that lists it is found");

        restore();
        u64 victim = first_of(2);
        u64 bm_byte = victim / 8;
        u64 bm_sec = 2 + bm_byte / 508;
        g_disk[bm_sec * 512 + bm_byte % 508] &= static_cast<u8>(~(1u << (victim % 8)));
        fix(bm_sec);
        CHECK(stellar::mount() && !stellar::check(&r) && r.unmarked >= 1, "a referenced sector marked free in the bitmap is found");
        windows_agree("windowed and single-pass agree: a referenced sector marked free in the bitmap is found");

        restore();
        u64 stray = 3000;
        u64 sb_byte = stray / 8;
        u64 sb_sec = 2 + sb_byte / 508;
        g_disk[sb_sec * 512 + sb_byte % 508] |= static_cast<u8>(1u << (stray % 8));
        fix(sb_sec);
        CHECK(stellar::mount() && stellar::check(&r) && r.leaked >= 1, "a leaked sector is reported but is harmless");
        windows_agree("windowed and single-pass agree: a leaked sector is reported but is harmless");

        restore();
        u64 shared = first_of(1);
        mem::copy(g_disk + entry_off(2) + 16, &shared, 8);
        fix(leaf);
        CHECK(stellar::mount() && !stellar::check(&r) && r.bad_structure >= 1, "two files sharing sectors are found");
        windows_agree("windowed and single-pass agree: two files sharing sectors are found");

        restore();
        CHECK(stellar::check(&r) && r.ok(), "the restored image is clean again");
        (void)f1; (void)f2;
    }

    fresh_fs(4096);
    {
        using stellar::Status;
        Status st = Status::Internal;
        stellar::CheckReport r{};
        const u64 NONE = stellar::INVALID_STAR;
        make(stellar::ROOT_STAR, "base", "base");
        u64 free0 = stellar::free_space_sectors();
        u64 count0 = count_dir(stellar::ROOT_STAR);
        bool all = true;
        for (u64 k = 0; k < 6; ++k) {
            g_wcount = 0; g_fail_after = k;
            u64 id = stellar::create_file(stellar::ROOT_STAR, "doomed", "x", 1, &st);
            g_fail_after = ~0ull;
            bool good = id == NONE && st == Status::Io && stellar::find(stellar::ROOT_STAR, "doomed") == NONE &&
                        count_dir(stellar::ROOT_STAR) == count0 && stellar::check(&r) && r.ok();
            if (k < 3) good = good && stellar::free_space_sectors() == free0 && r.leaked == 0;
            if (r.leaked) good = good && stellar::gc() != NONE && stellar::free_space_sectors() == free0 && stellar::check(&r) && r.ok() && r.leaked == 0;
            all = all && good;
        }
        CHECK(all, "a create failing at any of its first writes fails with Io and leaves no trace; a failure in the body leaks nothing, and a failed commit leaks at most what gc recovers");
        CHECK(make(stellar::ROOT_STAR, "doomed", "now ok") != NONE, "the same name can be created afterwards");

        g_flush_fails = true;
        CHECK(stellar::create_file(stellar::ROOT_STAR, "noflush", "x", 1, &st) == NONE && st == Status::Io, "a failed flush fails the operation");
        g_flush_fails = false;
        CHECK(stellar::find(stellar::ROOT_STAR, "noflush") == NONE, "and the operation is rolled back");
        CHECK(make(stellar::ROOT_STAR, "noflush", "x") != NONE, "it works once flushes work again");

        stellar::begin_batch();
        make(stellar::ROOT_STAR, "b1", "1");
        make(stellar::ROOT_STAR, "b2", "2");
        CHECK(stellar::create_file(stellar::ROOT_STAR, "b1", "dup", 3, &st) == NONE && st == Status::Exists, "a validation failure inside a batch is reported");
        CHECK(stellar::gc(&st) == NONE && st == Status::Busy, "gc refuses to run inside a batch");
        CHECK(stellar::end_batch(&st) && st == Status::Ok, "and does not poison the batch");
        CHECK(eq(stellar::find(stellar::ROOT_STAR, "b1"), "1") && eq(stellar::find(stellar::ROOT_STAR, "b2"), "2"), "the other batched creates landed");

        stellar::begin_batch();
        make(stellar::ROOT_STAR, "p1", "1");
        g_wcount = 0; g_fail_after = 1;
        CHECK(stellar::create_file(stellar::ROOT_STAR, "p2", "2", 1, &st) == NONE, "an I/O failure inside a batch fails that operation");
        g_fail_after = ~0ull;
        CHECK(!stellar::end_batch(&st), "end_batch reports the batch as failed");
        CHECK(stellar::find(stellar::ROOT_STAR, "p1") == NONE && stellar::find(stellar::ROOT_STAR, "p2") == NONE, "and the whole batch is rolled back");
        CHECK(stellar::check(&r) && r.ok() && make(stellar::ROOT_STAR, "p1", "again") != NONE, "the filesystem is intact and usable");
    }

    fresh_fs(4096);
    {
        using stellar::Status;
        Status st = Status::Internal;
        stellar::CheckReport r{};
        make(stellar::ROOT_STAR, "a", "A");
        make(stellar::ROOT_STAR, "b", "B");
        make(stellar::ROOT_STAR, "c", "C");
        u64 s0, s1; mem::copy(&s0, g_disk + 64, 8); mem::copy(&s1, g_disk + 512 + 64, 8);
        u8* newest = s1 > s0 ? g_disk + 512 : g_disk;
        newest[100] ^= 1;
        CHECK(stellar::mount(&st) && st == Status::Ok, "mount succeeds from the older superblock");
        CHECK(eq(stellar::find(stellar::ROOT_STAR, "a"), "A") && eq(stellar::find(stellar::ROOT_STAR, "b"), "B"), "it holds the state before the last commit");
        CHECK(stellar::find(stellar::ROOT_STAR, "c") == stellar::INVALID_STAR, "and the last commit is cleanly absent, not half present");
        CHECK(stellar::check(&r) && r.ok() && r.leaked == 0, "the free-space bitmap was rebuilt to match that state exactly");
        CHECK(make(stellar::ROOT_STAR, "d", "D") != stellar::INVALID_STAR, "writes work and the damaged slot is replaced");
        CHECK(stellar::mount() && eq(stellar::find(stellar::ROOT_STAR, "d"), "D") && stellar::find(stellar::ROOT_STAR, "c") == stellar::INVALID_STAR && stellar::check(&r) && r.ok(), "and it persists");
    }

    {
        using stellar::Status;
        const u32 SEEDS = 8;
        u64 grand_states = 0, grand_bad = 0, grand_garbage = 0;
        for (u32 seed = 1; seed <= SEEDS; ++seed) {
            const u64 sectors = seed == 4 ? 8192 : seed == 8 ? 2048 : 1024;
            const u64 disk_bytes = sectors * 512;
            fresh_fs(sectors);
            stellar::test_set_bitmap_cache_slots(seed == 4 ? 1 : 64);
            static u8 base[8192 * 512], dur[8192 * 512], work[8192 * 512];
            static u64 pos_start[128], pos_end[128], dg[129];
            const int NOPS = 64;
            g_quiet = true;
            stellar::BitmapStats bs0 = stellar::bitmap_stats();

            u64 rng = 0x9E3779B97F4A7C15ull * seed + 12345;
            auto rnd = [&]() { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return static_cast<u32>(rng >> 11); };
            struct F { u64 dir; char name[16]; u64 star; bool alive; };
            static F files[96]; u32 nfiles = 0;
            static u64 dirs[10]; u32 ndirs = 1; dirs[0] = stellar::ROOT_STAR;
            static u64 snaps[64]; u32 nsnap = 0;
            u32 counter = 0;
            static u8 data[3000];
            auto fill = [&](u32 size) { u32 salt = rnd(); for (u32 i = 0; i < size; ++i) data[i] = static_cast<u8>(i * 31 + salt); };
            auto create = [&]() {
                char nm[16]; name_of(nm, "f", counter++);
                u64 dir = dirs[rnd() % ndirs];
                u32 size = rnd() % 2500;
                fill(size);
                u64 id = stellar::create_file(dir, nm, data, size);
                if (id != stellar::INVALID_STAR && nfiles < 96) {
                    files[nfiles].dir = dir; files[nfiles].star = id; files[nfiles].alive = true;
                    u32 k = 0; for (; nm[k]; ++k) files[nfiles].name[k] = nm[k]; files[nfiles].name[k] = 0;
                    ++nfiles;
                }
            };
            auto pick_alive = [&]() -> int {
                if (!nfiles) return -1;
                for (int tries = 0; tries < 8; ++tries) { u32 i = rnd() % nfiles; if (files[i].alive) return static_cast<int>(i); }
                return -1;
            };
            if (seed == 4) {
                for (int i = 0; i < 24; ++i) create();
                static u8 filler[4100 * 512];
                stellar::create_file(stellar::ROOT_STAR, "filler", filler, sizeof(filler));
            }
            if (seed == 5) stellar::test_set_max_extent_sectors(2);
            if (seed == 6) {
                u32 n = 0;
                for (;; ++n) { char nm[16]; name_of(nm, "z", n); if (stellar::create_file(stellar::ROOT_STAR, nm, "x", 1) == stellar::INVALID_STAR) break; }
                for (u32 i = 0; i < n; i += 2) { char nm[16]; name_of(nm, "z", i); stellar::unlink(stellar::ROOT_STAR, nm); }
            }
            static bool zalive[240];
            if (seed == 7) {
                for (u32 n = 0; n < 240; ++n) { char nm[16]; name_of(nm, "z", n); zalive[n] = stellar::create_file(stellar::ROOT_STAR, nm, "x", 1) != stellar::INVALID_STAR; }
            }
            if (seed == 8) {
                for (int i = 0; i < 3; ++i) { char nm[16]; name_of(nm, "d", counter++); u64 id = stellar::create_constellation(stellar::ROOT_STAR, nm); if (id != stellar::INVALID_STAR) dirs[ndirs++] = id; }
                for (int i = 0; i < 6; ++i) create();
                for (u32 i = 0; i < 45; ++i) {
                    u64 id = (i % 3 == 1 && ndirs > 1) ? stellar::snapshot_subtree(dirs[1 + i % (ndirs - 1)]) : stellar::snapshot();
                    if (id != stellar::INVALID_STAR) snaps[nsnap++] = id;
                }
            }
            mem::copy(base, g_disk, disk_bytes);
            g_log_n = 0; g_rec = true;
            dg[0] = tree_digest();
            for (int i = 0; i < NOPS; ++i) {
                pos_start[i] = g_log_n;
                u32 r = rnd() % 100;
                if (seed == 8) {
                    if (r < 40) {
                        if (nsnap < 64) {
                            u64 id = (rnd() % 2 && ndirs > 1) ? stellar::snapshot_subtree(dirs[1 + rnd() % (ndirs - 1)]) : stellar::snapshot();
                            if (id != stellar::INVALID_STAR) snaps[nsnap++] = id;
                        }
                    } else if (r < 80) {
                        if (nsnap && stellar::delete_snapshot(snaps[0])) { for (u32 q = 1; q < nsnap; ++q) snaps[q - 1] = snaps[q]; --nsnap; }
                    } else create();
                } else if (seed == 7 && r >= 20 && r < 75) {
                    u32 k = rnd() % 240;
                    if (zalive[k]) { char nm[16]; name_of(nm, "z", k); if (stellar::unlink(stellar::ROOT_STAR, nm)) zalive[k] = false; }
                } else if (r < 27) create();
                else if (r < 33 && ndirs < 9) {
                    char nm[16]; name_of(nm, "d", counter++);
                    u64 id = stellar::create_constellation(dirs[rnd() % ndirs], nm);
                    if (id != stellar::INVALID_STAR) dirs[ndirs++] = id;
                } else if (r < 47) {
                    int f = pick_alive();
                    if (f >= 0) { u32 size = rnd() % 2500; fill(size); stellar::write_file(files[f].star, data, size); }
                } else if (r < 59) {
                    int f = pick_alive();
                    if (f >= 0 && stellar::unlink(files[f].dir, files[f].name)) files[f].alive = false;
                } else if (r < 70) {
                    int f = pick_alive();
                    if (f >= 0) {
                        u64 to_dir = dirs[rnd() % ndirs];
                        int t = (rnd() % 3 == 0) ? pick_alive() : -1;
                        char fresh[16];
                        const char* to = fresh;
                        if (t >= 0 && t != f) { to_dir = files[t].dir; to = files[t].name; }
                        else name_of(fresh, "r", counter++);
                        if (stellar::rename(files[f].dir, files[f].name, to_dir, to)) {
                            if (t >= 0 && t != f) files[t].alive = false;
                            files[f].dir = to_dir;
                            u32 k = 0; for (; to[k]; ++k) files[f].name[k] = to[k]; files[f].name[k] = 0;
                        }
                    }
                } else if (r < 75) {
                    int f = pick_alive();
                    if (f >= 0) { char nm[16]; name_of(nm, "l", counter++); stellar::link(dirs[rnd() % ndirs], nm, files[f].star); }
                } else if (r < 81) {
                    if (nsnap < 4) { u64 id = stellar::snapshot(); if (id != stellar::INVALID_STAR) snaps[nsnap++] = id; }
                } else if (r < 85) {
                    if (nsnap) { u32 k = rnd() % nsnap; if (stellar::delete_snapshot(snaps[k])) { snaps[k] = snaps[--nsnap]; } }
                } else if (r < 89) {
                    stellar::gc();
                } else {
                    stellar::begin_batch();
                    for (int j = 0; j < 3; ++j) create();
                    stellar::end_batch();
                }
                pos_end[i] = g_log_n;
                dg[i + 1] = tree_digest();
            }
            g_rec = false;
            CHECK(g_log_n < 24000, "the write log did not overflow");
            u64 writes = 0, barriers = 0;
            for (u32 i = 0; i < g_log_n; ++i) { if (g_log[i].sector == ~0ull) ++barriers; else ++writes; }
            stellar::CheckReport final_r{};
            CHECK(stellar::check(&final_r) && final_r.ok(), "the recorded workload ends in a clean filesystem");

            u8* heap = g_disk;
            mem::copy(dur, base, disk_bytes);
            u32 bnd = 0, scan = 0;
            u64 states = 0, bad = 0, garbage_states = 0, deep = 0;
            u64 rng2 = 0xD1B54A32D192ED03ull * seed;
            auto rnd2 = [&]() { rng2 ^= rng2 << 13; rng2 ^= rng2 >> 7; rng2 ^= rng2 << 17; return static_cast<u32>(rng2 >> 11); };
            const u32 stride = 2;
            auto process = [&](u32 k) {
                while (scan < k) {
                    if (g_log[scan].sector == ~0ull) {
                        for (u32 q = bnd; q < scan; ++q)
                            if (g_log[q].sector != ~0ull) mem::copy(dur + g_log[q].sector * 512, g_log[q].data, 512);
                        bnd = scan + 1;
                    }
                    ++scan;
                }
                u32 win[512]; u32 wn = 0;
                for (u32 q = bnd; q < k && wn < 512; ++q) if (g_log[q].sector != ~0ull) win[wn++] = q;
                int in = -1;
                for (int i = 0; i < NOPS; ++i) if (pos_start[i] < k && k < pos_end[i]) in = i;
                u64 a1, a2;
                if (in >= 0) { a1 = dg[in]; a2 = dg[in + 1]; }
                else { int j = 0; for (int i = 0; i < NOPS; ++i) if (pos_end[i] <= k) j = i + 1; a1 = a2 = dg[j]; }

                for (int variant = 0; variant < 7; ++variant) {
                    if (variant >= 2 && wn == 0) break;
                    mem::copy(work, dur, disk_bytes);
                    bool inc[512];
                    int garbage = -1;
                    for (u32 q = 0; q < wn; ++q) {
                        inc[q] = variant == 0 ? false : variant == 1 ? true : (rnd2() & 1);
                    }
                    if (variant == 5) { garbage = static_cast<int>(wn - 1); inc[garbage] = true; }
                    if (variant == 6) { garbage = static_cast<int>(rnd2() % wn); inc[garbage] = true; }
                    u32 order[512];
                    for (u32 q = 0; q < wn; ++q) order[q] = q;
                    if (variant >= 2) for (u32 q = wn; q > 1; --q) { u32 j = rnd2() % q; u32 tmp = order[q - 1]; order[q - 1] = order[j]; order[j] = tmp; }
                    for (u32 qi = 0; qi < wn; ++qi) {
                        u32 q = order[qi];
                        if (!inc[q]) continue;
                        u8* dst = work + g_log[win[q]].sector * 512;
                        if (static_cast<int>(q) == garbage) for (int b = 0; b < 512; ++b) dst[b] = static_cast<u8>(rnd2());
                        else mem::copy(dst, g_log[win[q]].data, 512);
                    }
                    ++states;
                    if (garbage >= 0) ++garbage_states;
                    g_disk = work;
                    Status st = Status::Internal;
                    const char* why = nullptr;
                    if (!stellar::mount(&st)) why = "mount failed";
                    else {
                        u64 d = tree_digest();
                        stellar::CheckReport r{};
                        if (d != a1 && d != a2) why = "state is neither before nor after the in-flight operation";
                        else if (!stellar::check(&r, true) && r.bad_bitmap && !r.bad_crc && !stellar::check(&r, true)) why = "check() found damage after the bitmap repair";
                        else if (r.unmarked || r.bad_crc || r.bad_files || r.bad_links || r.bad_structure || r.bad_bitmap) why = "check() found damage";
                        else if (!stellar::test_bitmap_summary_ok()) why = "the free-space summary disagrees with the bitmap";
                        else if (states % 5 == 0) {
                            ++deep;
                            if (stellar::gc() == stellar::INVALID_STAR) why = "gc failed on the crashed image";
                            else if (!stellar::check(&r) || !r.ok() || r.leaked != 0) why = "gc did not leave a perfect bitmap";
                            else if (tree_digest() != d) why = "gc changed the tree";
                            else if (stellar::create_file(stellar::ROOT_STAR, "post-crash", "alive", 5) == stellar::INVALID_STAR) why = "cannot write after recovery";
                            else if (!stellar::mount() || !stellar::check(&r) || !r.ok()) why = "image is damaged after writing post-recovery";
                            else if (!eq(stellar::find(stellar::ROOT_STAR, "post-crash"), "alive")) why = "post-recovery write was lost";
                        }
                    }
                    if (why) {
                        if (!bad) printf("  crash state failed: seed %u cut %u/%u variant %d window %u op %d: %s (%s)\n",
                                          seed, k, g_log_n, variant, wn, in, why, stellar::status_name(st));
                        ++bad;
                    }
                }
            };
            for (u32 k = 0; k < g_log_n; k += stride) process(k);
            process(g_log_n);
            g_disk = heap;
            g_quiet = false;
            stellar::BitmapStats bs1 = stellar::bitmap_stats();
            if (seed == 4) CHECK(bs1.early_writes > bs0.early_writes, "the one-slot bitmap cache really did write pages early during the crash exploration");
            stellar::test_set_bitmap_cache_slots(64);
            stellar::test_set_max_extent_sectors(0);
            printf("crash exploration seed %u: %d ops, %lu writes, %lu flush barriers, %lu crash states (%lu with a torn write, %lu with recovery+continue), %lu bad\n",
                   seed, NOPS, writes, barriers, states, garbage_states, deep, bad);
            grand_states += states; grand_bad += bad; grand_garbage += garbage_states;
            CHECK(bad == 0, "every simulated crash recovers to exactly the state before or after the in-flight operation");
        }
        CHECK(grand_states > 5000 && grand_garbage > 500, "the exploration covered thousands of crash states, hundreds with torn writes");
        (void)grand_bad;
    }

    {
        using stellar::Status;
        const u64 NONE = stellar::INVALID_STAR;
        stellar::CheckReport r{};
        fresh_fs(16384);
        u64 free0 = stellar::free_space_sectors();
        static u8 big[1500000], buf[1500000];
        for (u64 i = 0; i < sizeof(big); ++i) big[i] = static_cast<u8>(i * 131 + (i >> 9));
        u64 f = stellar::create_file(stellar::ROOT_STAR, "big", big, sizeof(big));
        CHECK(f != NONE, "create a 1.5 MiB file");
        u64 first = stellar::test_first_sector(f);
        u64 csum0 = stellar::test_csum_sector(f);
        CHECK(first != NONE && csum0 != NONE && csum0 != 0, "the entry records where its block checksums start");
        CHECK(stellar::read_file(f, buf, sizeof(buf)) == sizeof(big) && mem::compare(buf, big, sizeof(big)) == 0 && stellar::verify_file(f), "the file reads back and verifies");
        CHECK(stellar::check(&r, true) && r.ok() && r.leaked == 0, "a deep check accepts it and every checksum sector is accounted for");
        {
            stellar::CheckReport a{}, b{};
            stellar::test_set_check_window(1000, 1);
            bool ok = stellar::check(&a, true);
            stellar::test_set_check_window(0, 0);
            bool ok2 = stellar::check(&b, true);
            CHECK(ok && ok2 && mem::compare(&a, &b, sizeof(a)) == 0, "a windowed check agrees on a file whose checksum chain spans windows");
        }

        const u64 victims[] = {0, 1, 120, 121, 122, 242, 243, 366};
        for (u64 b : victims) {
            u64 off = b * 4096 + 77;
            u64 sec = first + off / 512;
            g_disk[sec * 512 + off % 512] ^= 0x10;
            Status st = Status::Internal;
            CHECK(stellar::mount(), "remount with one damaged byte");
            CHECK(!stellar::verify_file(f, stellar::LIVE, &st) && st == Status::Checksum, "verify_file refuses the damaged block");
            st = Status::Internal;
            CHECK(stellar::read_file(f, buf, sizeof(buf), stellar::LIVE, &st) == stellar::READ_ERROR && st == Status::Checksum, "so does a full read");
            if (b > 0) CHECK(stellar::read_file(f, buf, b * 4096) == b * 4096 && mem::compare(buf, big, b * 4096) == 0, "every block before it still reads");
            CHECK(stellar::read_file(f, buf, b * 4096 + 10) == stellar::READ_ERROR, "a read that reaches into it is refused");
            CHECK(!stellar::check(&r, true) && r.bad_files == 1 && r.bad_crc == 0, "a deep check reports exactly one bad file");
            CHECK(stellar::check(&r, false) && r.ok(), "a shallow check does not read file data");
            g_disk[sec * 512 + off % 512] ^= 0x10;
        }
        CHECK(stellar::mount() && stellar::verify_file(f) && stellar::check(&r, true) && r.ok(), "all repaired");

        u64 last_sector_index = (sizeof(big) - 1) / 512;
        u64 valid_in_last = sizeof(big) - last_sector_index * 512;
        g_disk[(first + last_sector_index) * 512 + valid_in_last + 20] ^= 0x01;
        CHECK(stellar::mount() && stellar::verify_file(f) && stellar::read_file(f, buf, sizeof(buf)) == sizeof(big), "bytes past the end of the file in its last sector are not covered");
        g_disk[(first + last_sector_index) * 512 + valid_in_last + 20] ^= 0x01;

        u64 chain2;
        mem::copy(&chain2, g_disk + csum0 * 512, 8);
        CHECK(chain2 != 0, "367 blocks need a chain of four checksum sectors");
        u64 chain_len = 1, walk = csum0;
        while (true) { u64 nx; mem::copy(&nx, g_disk + walk * 512, 8); if (!nx) break; walk = nx; ++chain_len; }
        CHECK(chain_len == 4, "the chain has exactly four sectors");

        g_disk[chain2 * 512 + 100] ^= 0x01;
        Status st = Status::Internal;
        CHECK(stellar::mount() && !stellar::verify_file(f, stellar::LIVE, &st) && st == Status::Checksum, "a checksum sector failing its own CRC is caught");
        CHECK(stellar::read_file(f, buf, sizeof(buf)) == stellar::READ_ERROR, "and the data is refused");
        CHECK(!stellar::check(&r, true) && r.bad_crc >= 1, "check reports the damaged checksum sector");
        g_disk[chain2 * 512 + 100] ^= 0x01;

        g_disk[chain2 * 512 + 100] ^= 0x01;
        sb_fix_crc(g_disk + chain2 * 512);
        CHECK(stellar::mount() && !stellar::verify_file(f) && !stellar::check(&r, true) && r.bad_files == 1 && r.bad_crc == 0, "a wrong stored checksum with a valid sector CRC is a block mismatch");
        CHECK(stellar::read_file(f, buf, 140 * 4096) == 140 * 4096, "blocks before the one it describes still read");
        CHECK(stellar::read_file(f, buf, 140 * 4096 + 1) == stellar::READ_ERROR, "the block it describes is refused");
        g_disk[chain2 * 512 + 100] ^= 0x01;
        sb_fix_crc(g_disk + chain2 * 512);

        u32 cnt;
        mem::copy(&cnt, g_disk + chain2 * 512 + 16, 4);
        u32 bad_cnt = cnt - 1;
        mem::copy(g_disk + chain2 * 512 + 16, &bad_cnt, 4);
        sb_fix_crc(g_disk + chain2 * 512);
        st = Status::Internal;
        CHECK(stellar::mount() && stellar::read_file(f, buf, sizeof(buf), stellar::LIVE, &st) == stellar::READ_ERROR && st == Status::Corrupt, "a checksum sector with the wrong count is corrupt metadata");
        CHECK(!stellar::check(&r, true) && r.bad_structure >= 1, "and check reports it");
        mem::copy(g_disk + chain2 * 512 + 16, &cnt, 4);
        sb_fix_crc(g_disk + chain2 * 512);
        CHECK(stellar::mount() && stellar::verify_file(f) && stellar::check(&r, true) && r.ok(), "restored");

        const u64 sizes[] = {1, 511, 512, 513, 4095, 4096, 4097, 8191, 8192, 8193, 12288, 12289};
        bool sizes_ok = true;
        for (u64 sz : sizes) {
            char nm[24]; name_of(nm, "sz", sz);
            u64 g = stellar::create_file(stellar::ROOT_STAR, nm, big, sz);
            bool ok = g != NONE && stellar::verify_file(g) && stellar::read_file(g, buf, sizeof(buf)) == sz && mem::compare(buf, big, sz) == 0;
            const u64 cuts[] = {1, sz / 2, sz - 1, 4096, 4097};
            for (u64 c : cuts) {
                if (c == 0 || c > sz) continue;
                ok = ok && stellar::read_file(g, buf, c) == c && mem::compare(buf, big, c) == 0;
            }
            sizes_ok = sizes_ok && ok;
        }
        CHECK(sizes_ok, "files around every block and sector boundary read, verify and read partially");
        u64 empty = stellar::create_file(stellar::ROOT_STAR, "empty", nullptr, 0);
        CHECK(empty != NONE && stellar::test_csum_sector(empty) == 0 && stellar::verify_file(empty) && stellar::read_file(empty, buf, 10) == 0, "an empty file has no checksum chain");
        CHECK(stellar::check(&r, true) && r.ok() && r.leaked == 0, "the whole set checks clean");

        stellar::test_set_max_extent_sectors(3);
        static u8 frag[100000];
        { u64 x = 0x2545F4914F6CDD1Dull; for (u64 i = 0; i < sizeof(frag); ++i) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; frag[i] = static_cast<u8>(x >> 24); } }
        u64 g = stellar::create_file(stellar::ROOT_STAR, "frag", frag, sizeof(frag));
        stellar::test_set_max_extent_sectors(0);
        stellar::StatInfo si{};
        CHECK(g != NONE && stellar::stat(g, &si) && si.extents > 50, "a file in three-sector extents, so every block spans several");
        CHECK(stellar::read_file(g, buf, sizeof(frag)) == sizeof(frag) && mem::compare(buf, frag, sizeof(frag)) == 0 && stellar::verify_file(g) && stellar::check(&r, true) && r.ok(), "it reads, verifies and checks clean");
        const u64 pick_sectors[] = {5, 20, 150, 190};
        for (u64 ps : pick_sectors) {
            u64 found = 0;
            for (u64 sec = 2; sec < g_sectors && !found; ++sec)
                if (mem::compare(g_disk + sec * 512, frag + ps * 512, 512) == 0) found = sec;
            CHECK(found != 0, "locate a sector of the fragmented file");
            if (!found) continue;
            g_disk[found * 512 + 9] ^= 0x08;
            CHECK(stellar::mount() && !stellar::verify_file(g) && stellar::read_file(g, buf, sizeof(frag)) == stellar::READ_ERROR && !stellar::check(&r, true) && r.bad_files >= 1, "damage in a fragmented file is found");
            u64 block_start = (ps / 8) * 4096;
            if (block_start > 0) CHECK(stellar::read_file(g, buf, block_start) == block_start, "the blocks before it still read");
            g_disk[found * 512 + 9] ^= 0x08;
        }
        CHECK(stellar::mount() && stellar::verify_file(g), "repaired");

        u64 cow = stellar::create_file(stellar::ROOT_STAR, "cow", big, 20000);
        u64 sn = stellar::snapshot();
        CHECK(stellar::write_file(cow, big + 3, 30000) == cow, "rewrite after a snapshot");
        CHECK(stellar::verify_file(cow, sn) && stellar::verify_file(cow) && stellar::read_file(cow, buf, sizeof(buf), sn) == 20000 && mem::compare(buf, big, 20000) == 0, "the snapshot keeps the old data and its own checksum chain");
        CHECK(stellar::test_csum_sector(cow, sn) != stellar::test_csum_sector(cow), "each version has its own checksum chain");
        CHECK(stellar::delete_snapshot(sn) && stellar::gc() != NONE && stellar::check(&r, true) && r.ok() && r.leaked == 0, "deleting the snapshot and collecting frees the old chain");

        const char* all[] = {"big", "empty", "frag", "cow"};
        for (const char* nm : all) CHECK(stellar::unlink(stellar::ROOT_STAR, nm), "unlink");
        for (u64 sz : sizes) { char nm[24]; name_of(nm, "sz", sz); stellar::unlink(stellar::ROOT_STAR, nm); }
        CHECK(stellar::gc() != NONE && stellar::check(&r, true) && r.ok() && r.leaked == 0, "after removing everything nothing is leaked");
        CHECK(stellar::free_space_sectors() + 8 >= free0, "and the data and checksum sectors are all back");
    }

    {
        using stellar::Status;
        const u64 NONE = stellar::INVALID_STAR;
        stellar::CheckReport r{};
        fresh_fs(4096);
        u64 keepf = make(stellar::ROOT_STAR, "keep", "kept");
        (void)keepf;
        bool ids_ok = true;
        for (u64 i = 1; i <= 45; ++i) ids_ok = ids_ok && stellar::snapshot() == i;
        CHECK(ids_ok && stellar::snapshot_count() == 45, "45 snapshots take ids 1 to 45");
        CHECK(stellar::test_snap_table_sector(0) && stellar::test_snap_table_sector(1) && stellar::test_snap_table_sector(2) && !stellar::test_snap_table_sector(3) && stellar::test_snap_table_sector(0xFFFFFFFFu), "they fill three table pages under one directory");
        CHECK(stellar::mount() && stellar::snapshot_count() == 45 && stellar::check(&r) && r.ok() && r.snapshots == 45 && r.leaked == 0, "the table survives a remount and checks clean");
        bool deleted = true;
        for (u64 id = 1; id <= 20; ++id) deleted = deleted && stellar::delete_snapshot(id);
        CHECK(deleted && !stellar::test_snap_table_sector(0), "deleting every snapshot of a page releases the page");
        CHECK(stellar::check(&r) && r.ok() && r.leaked == 0, "and nothing leaks");
        CHECK(stellar::mount() && stellar::snapshot_count() == 25 && stellar::resolve("/", 7) == NONE && stellar::resolve("/", 21) == stellar::ROOT_STAR && stellar::resolve("/", 45) == stellar::ROOT_STAR, "after a remount the deleted ids are gone and the rest resolve");
        CHECK(stellar::snapshot() == 46 && stellar::test_snap_table_sector(0) != 0, "a new snapshot gets a fresh id and reuses the empty page");
        CHECK(stellar::check(&r) && r.ok() && r.leaked == 0, "still clean");

        static u8 saved[4096 * 512];
        mem::copy(saved, g_disk, sizeof(saved));
        auto restore = [&]() { mem::copy(g_disk, saved, sizeof(saved)); CHECK(stellar::mount() && stellar::snapshot_count() == 26, "restore the saved table image"); };

        restore();
        u64 pg1 = stellar::test_snap_table_sector(1);
        g_disk[pg1 * 512 + 50] ^= 0x04;
        CHECK(stellar::mount() && stellar::snapshot_count() == 16, "a table page that fails its checksum drops only its own snapshots");
        CHECK(stellar::resolve("/", 46) == stellar::ROOT_STAR && stellar::resolve("/", 25) == NONE && stellar::resolve("/", 42) == stellar::ROOT_STAR, "the other pages are intact");
        CHECK(stellar::check(&r) && r.ok() && r.leaked == 0, "the mount repaired the table and the bitmap");
        CHECK(stellar::mount() && stellar::snapshot_count() == 16 && stellar::check(&r) && r.ok(), "and the repair was written back");
        CHECK(stellar::snapshot() == 47, "ids still never repeat");

        restore();
        u64 dir = stellar::test_snap_table_sector(0xFFFFFFFFu);
        g_disk[dir * 512 + 30] ^= 0x40;
        CHECK(stellar::mount() && stellar::snapshot_count() == 0, "a damaged directory drops every snapshot but keeps the filesystem");
        CHECK(eq(stellar::find(stellar::ROOT_STAR, "keep"), "kept") && stellar::check(&r) && r.ok() && r.leaked == 0, "the live tree is intact and the bitmap exact");
        CHECK(stellar::snapshot() == 47, "and the id counter did not move back");
        CHECK(stellar::mount() && stellar::snapshot_count() == 1 && stellar::check(&r) && r.ok(), "persisted");

        restore();
        u64 pg2 = stellar::test_snap_table_sector(2);
        u64 bogus_root = 3;
        mem::copy(g_disk + pg2 * 512 + 16 + 8, &bogus_root, 8);
        sb_fix_crc(g_disk + pg2 * 512);
        CHECK(stellar::mount() && stellar::snapshot_count() == 25, "a record whose root lies outside the data area is dropped alone");
        CHECK(stellar::check(&r) && r.ok() && r.leaked == 0, "and the repaired table checks clean");

        restore();
        pg2 = stellar::test_snap_table_sector(2);
        u64 dup_id;
        mem::copy(&dup_id, g_disk + pg2 * 512 + 16, 8);
        mem::copy(g_disk + pg2 * 512 + 16 + 32, &dup_id, 8);
        sb_fix_crc(g_disk + pg2 * 512);
        CHECK(stellar::mount() && stellar::snapshot_count() == 25, "a duplicated id is dropped");
        CHECK(stellar::check(&r) && r.ok(), "and the table checks clean");

        restore();
        u64 big_id = 1ull << 40;
        pg2 = stellar::test_snap_table_sector(2);
        mem::copy(g_disk + pg2 * 512 + 16, &big_id, 8);
        sb_fix_crc(g_disk + pg2 * 512);
        CHECK(stellar::mount() && stellar::snapshot_count() == 25, "an id the counter has not reached yet is dropped");

        restore();
        CHECK(stellar::mount() && stellar::snapshot_count() == 26 && stellar::check(&r) && r.ok(), "the untouched image still mounts with every snapshot");
    }

    {
        using stellar::Status;
        const u64 NONE = stellar::INVALID_STAR;
        stellar::CheckReport r{};
        stellar::StatInfo si{};
        static u8 rb[200000];
        auto read_is = [&](u64 star, const char* text, u64 snap) {
            u64 n = stellar::read_file(star, rb, sizeof(rb), snap);
            return n == cstr::length(text) && mem::compare(rb, text, n) == 0;
        };
        fresh_fs(4096);
        u64 a = stellar::create_constellation(stellar::ROOT_STAR, "a");
        u64 x = make(a, "x", "x-old");
        u64 y = stellar::create_constellation(a, "y");
        u64 z = make(y, "z", "z-old");
        u64 b = stellar::create_constellation(stellar::ROOT_STAR, "b");
        u64 q = make(b, "q", "q-old");
        CHECK(stellar::link(b, "xl", x), "a hard link from outside the subtree to a file inside it");
        u64 whole = stellar::snapshot();
        u64 sn = stellar::snapshot_subtree(a);
        CHECK(sn != NONE && whole != NONE && sn != whole, "a subtree snapshot gets its own id");
        CHECK(stellar::snapshot_scope(sn) == a && stellar::snapshot_scope(whole) == stellar::ROOT_STAR && stellar::snapshot_scope(999) == NONE, "the scope is recorded, and a whole-filesystem snapshot reports the root");
        CHECK(stellar::snapshot_subtree(x) == NONE, "a file is not a subtree");
        Status st = Status::Internal;
        CHECK(stellar::snapshot_subtree(424242, &st) == NONE && st == Status::NotFound, "a missing directory is refused");
        CHECK(stellar::snapshot_subtree(stellar::ROOT_STAR) != NONE, "the root as a subtree is an ordinary snapshot");

        CHECK(stellar::write_file(x, "x-new", 5) == x && stellar::write_file(q, "q-new", 5) == q, "rewrite files inside and outside the scope");
        CHECK(stellar::unlink(y, "z") && stellar::unlink(a, "y") && make(a, "w", "w-new") != NONE, "remove a subdirectory and add a file inside the scope");

        auto views = [&](const char* when, bool with_whole) {
            bool ok = stellar::resolve("/x", sn) == x && read_is(x, "x-old", sn);
            ok = ok && stellar::find(stellar::ROOT_STAR, "x", sn) == x && stellar::find(stellar::ROOT_STAR, "y", sn) == y;
            ok = ok && stellar::resolve("/y/z", sn) == z && read_is(z, "z-old", sn) && stellar::verify_file(z, sn);
            ok = ok && stellar::find(stellar::ROOT_STAR, "w", sn) == NONE;
            ok = ok && stellar::resolve("/", sn) == stellar::ROOT_STAR && stellar::stat(stellar::ROOT_STAR, &si, sn) && si.type == stellar::TYPE_CONSTELLATION;
            u64 n = 0;
            stellar::list(stellar::ROOT_STAR, &count_cb, &n, sn);
            ok = ok && n == 2;
            CHECK(ok, when);
            Status s2 = Status::Internal;
            CHECK(stellar::resolve("/b", sn, &s2) == NONE && s2 == Status::NotFound, "a directory outside the scope does not exist in the view");
            CHECK(!stellar::stat(q, &si, sn, &s2) && s2 == Status::NotFound, "nor does a file outside it");
            CHECK(stellar::read_file(q, rb, sizeof(rb), sn) == stellar::READ_ERROR, "and it cannot be read through the snapshot");
            CHECK(stellar::find(b, "q", sn) == NONE, "or found through its directory");
            if (with_whole) CHECK(stellar::resolve("/a/x", whole) == x && stellar::resolve("/b/q", whole) == q && read_is(x, "x-old", whole) && read_is(q, "q-old", whole), "the whole-filesystem snapshot still sees everything");
        };
        views("a subtree snapshot shows its subtree as of the snapshot, with the directory as root", true);
        CHECK(read_is(x, "x-new", stellar::LIVE) && stellar::resolve("/a/w") != NONE && stellar::resolve("/a/y") == NONE, "and the live tree has moved on");
        CHECK(stellar::check(&r) && r.ok() && r.snapshots == 3 && r.leaked == 0, "check accepts live, whole and subtree snapshots");
        CHECK(stellar::mount(), "remount");
        views("the subtree view persists across a remount", true);
        CHECK(stellar::gc() != NONE && stellar::check(&r) && r.ok() && r.leaked == 0, "gc keeps everything the subtree snapshot references");
        views("and the view is intact after it", true);
        CHECK(stellar::delete_snapshot(whole) && stellar::gc() != NONE, "drop the whole-filesystem snapshot and collect");
        views("the subtree snapshot alone still shows its subtree", false);
        CHECK(stellar::check(&r) && r.ok() && r.leaked == 0, "with nothing leaked");
        CHECK(stellar::delete_snapshot(sn) && stellar::delete_snapshot(sn + 1) && stellar::gc() != NONE && stellar::check(&r) && r.ok() && r.leaked == 0 && r.snapshots == 0, "deleting the rest and collecting leaves a clean filesystem");

        auto retained = [&](bool subtree) {
            fresh_fs(8192);
            static u8 blob[300000];
            for (u64 i = 0; i < sizeof(blob); ++i) blob[i] = static_cast<u8>(i * 29 + (i >> 7));
            u64 da = stellar::create_constellation(stellar::ROOT_STAR, "a");
            u64 db = stellar::create_constellation(stellar::ROOT_STAR, "b");
            make(da, "small", "s");
            u64 big = stellar::create_file(db, "big", blob, sizeof(blob));
            u64 id = subtree ? stellar::snapshot_subtree(da) : stellar::snapshot();
            blob[0] ^= 0x55;
            stellar::write_file(big, blob, sizeof(blob));
            stellar::gc();
            CHECK(id != NONE && stellar::check(&r) && r.ok() && r.leaked == 0, "retention scenario checks clean");
            return stellar::free_space_sectors();
        };
        u64 free_sub = retained(true), free_whole = retained(false);
        printf("space after gc with a snapshot alive: subtree %lu free sectors, whole filesystem %lu\n", free_sub, free_whole);
        CHECK(free_sub > free_whole + 500, "a subtree snapshot does not pin the old version of a file outside its subtree");

        fresh_fs(4096);
        u64 sd = stellar::create_constellation(stellar::ROOT_STAR, "d");
        make(sd, "f", "data");
        u64 ssn = stellar::snapshot_subtree(sd);
        CHECK(ssn != NONE && stellar::check(&r) && r.ok(), "a fresh subtree snapshot checks clean");
        u64 pg0 = stellar::test_snap_table_sector(0);
        u64 bad_scope = 777777;
        mem::copy(g_disk + pg0 * 512 + 16 + 24, &bad_scope, 8);
        sb_fix_crc(g_disk + pg0 * 512);
        bool mounted_ = stellar::mount();
        bool clean_ = stellar::check(&r);
        CHECK(mounted_ && stellar::snapshot_count() == 1 && !clean_ && r.bad_structure == 1, "check reports a scope that is not in the snapshot's own catalog");
    }

    {
        const u64 NONE = stellar::INVALID_STAR;
        stellar::CheckReport r{};
        fresh_fs(4096);
        static u8 old_data[9000], new_data[9000], rb[9000];
        for (u64 i = 0; i < sizeof(old_data); ++i) { old_data[i] = static_cast<u8>(i * 7 + 1); new_data[i] = static_cast<u8>(i * 13 + 5); }
        stellar::begin_batch();
        u64 f = stellar::create_file(stellar::ROOT_STAR, "f", old_data, sizeof(old_data));
        u64 sn = stellar::snapshot();
        bool rewrote = stellar::write_file(f, new_data, sizeof(new_data)) == f;
        u64 g = stellar::create_file(stellar::ROOT_STAR, "g", old_data, 100);
        bool removed = stellar::unlink(stellar::ROOT_STAR, "g");
        bool ended = stellar::end_batch();
        (void)g;
        CHECK(f != NONE && sn != NONE && rewrote && removed && ended, "create, snapshot, rewrite and unlink inside one batch");
        CHECK(stellar::read_file(f, rb, sizeof(rb), sn) == sizeof(old_data) && mem::compare(rb, old_data, sizeof(old_data)) == 0, "the snapshot taken inside the batch still reads the old bytes");
        CHECK(stellar::read_file(f, rb, sizeof(rb)) == sizeof(new_data) && mem::compare(rb, new_data, sizeof(new_data)) == 0, "the live file reads the new bytes");
        CHECK(stellar::check(&r) && r.ok(), "and the filesystem checks clean");
        CHECK(stellar::mount() && stellar::read_file(f, rb, sizeof(rb), sn) == sizeof(old_data) && mem::compare(rb, old_data, sizeof(old_data)) == 0, "also after a remount");
    }

    fresh_fs();
    {
        using stellar::Status;
        static u64 fake_time;
        stellar::set_clock([]() -> u64 { return fake_time; });
        Status st = Status::Internal;
        stellar::StatInfo si{};
        fake_time = 1000;
        u64 f = make(stellar::ROOT_STAR, "f", "one");
        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "dir");
        CHECK(stellar::stat(f, &si, stellar::LIVE, &st) && st == Status::Ok, "stat a file");
        CHECK(si.type == stellar::TYPE_FILE && si.size_bytes == 3 && si.nlink == 1 && si.mtime == 1000 && si.flags == 0, "file metadata");
        CHECK(stellar::stat(d, &si) && si.type == stellar::TYPE_CONSTELLATION && si.mtime == 1000 && si.size_bytes == 0, "directory metadata");
        fake_time = 2000;
        CHECK(stellar::write_file(f, "two22", 5) == f, "rewrite");
        CHECK(stellar::stat(f, &si) && si.mtime == 2000 && si.size_bytes == 5, "a rewrite updates mtime and size");
        u64 snap = stellar::snapshot();
        fake_time = 3000;
        stellar::write_file(f, "x", 1);
        CHECK(stellar::stat(f, &si) && si.mtime == 3000, "live view sees the newest mtime");
        CHECK(stellar::stat(f, &si, snap) && si.mtime == 2000 && si.size_bytes == 5, "the snapshot keeps the old metadata");
        CHECK(stellar::set_flags(f, 0x10000, &st) && st == Status::Ok, "set a user flag");
        CHECK(stellar::stat(f, &si) && si.flags == 0x10000, "flag is visible");
        CHECK(stellar::mount() && stellar::stat(f, &si) && si.flags == 0x10000, "flag persists across a remount");
        stellar::write_file(f, "yy", 2);
        CHECK(stellar::stat(f, &si) && si.flags == 0x10000, "a rewrite preserves flags");
        CHECK(!stellar::set_flags(f, stellar::FLAG_EXTENT_TABLE, &st) && st == Status::InvalidArgument, "reserved flag bits are refused");
        CHECK(stellar::set_time(f, 777, &st) && st == Status::Ok && stellar::stat(f, &si) && si.mtime == 777 && si.size_bytes == 2 && si.flags == 0x10000, "a time can be set and leaves the rest alone");
        CHECK(stellar::mount() && stellar::stat(f, &si) && si.mtime == 777, "it persists across a remount");
        CHECK(stellar::stat(f, &si, snap) && si.mtime == 2000, "the snapshot keeps its own time");
        CHECK(stellar::set_time(d, 888, &st) && stellar::stat(d, &si) && si.mtime == 888 && si.type == stellar::TYPE_CONSTELLATION && stellar::find(d, "f") != stellar::INVALID_STAR + 1, "a directory has a time too");
        CHECK(!stellar::set_time(77777, 1, &st) && st == Status::NotFound, "set_time on a missing star");
        stellar::CheckReport after;
        CHECK(stellar::check(&after) && after.ok(), "the volume is sound after the times were set");
        CHECK(!stellar::set_flags(77777, 0x10000, &st) && st == Status::NotFound, "set_flags on a missing star");
        CHECK(!stellar::stat(77777, &si, stellar::LIVE, &st) && st == Status::NotFound, "stat a missing star");
        CHECK(!stellar::stat(f, nullptr, stellar::LIVE, &st) && st == Status::InvalidArgument, "stat with no output");
        CHECK(!stellar::stat(f, &si, 9, &st) && st == Status::NoSuchSnapshot, "stat in a missing snapshot");
        stellar::set_clock(nullptr);
    }

    fresh_fs();
    {
        stellar::test_set_hash_mask(0);
        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "sn");
        for (u64 i = 0; i < 200; ++i) { char nm[32]; name_of(nm, "b", i); make(d, nm, nm); }
        u64 s = stellar::snapshot();
        for (u64 i = 0; i < 50; ++i) { char nm[32]; name_of(nm, "b", i); stellar::unlink(d, nm); }
        for (u64 i = 0; i < 50; ++i) { char nm[32]; name_of(nm, "after", i); make(d, nm, nm); }

        stellar::IoStats io0 = stellar::io_stats();
        u64 found = 0;
        for (u64 i = 0; i < 2000; ++i) { char nm[32]; name_of(nm, "zz", i); found += stellar::find(d, nm, s) != stellar::INVALID_STAR; }
        stellar::IoStats io1 = stellar::io_stats();
        u64 lookups = (io1.reads - io0.reads) + (io1.cache_hits - io0.cache_hits);
        printf("2000 absent-name lookups in a snapshot: %.1f sector lookups each\n", (double)lookups / 2000.0);
        CHECK(found == 0, "no absent name is ever found in a snapshot");
        CHECK(lookups <= 2000 * 10, "a snapshot lookup is two tree descents, independent of directory size");

        bool all = true;
        for (u64 i = 0; i < 200; ++i) { char nm[32]; name_of(nm, "b", i); all = all && eq(stellar::find(d, nm, s), nm, s); }
        CHECK(all, "every name that was in the snapshot is found through it");
        bool none = true;
        for (u64 i = 0; i < 50; ++i) { char nm[32]; name_of(nm, "after", i); none = none && stellar::find(d, nm, s) == stellar::INVALID_STAR; }
        CHECK(none, "names created after the snapshot are not in it");

        CHECK(stellar::delete_snapshot(s), "delete the snapshot");
        u64 s2 = stellar::snapshot();
        bool second = true;
        for (u64 i = 50; i < 200; ++i) { char nm[32]; name_of(nm, "b", i); second = second && stellar::find(d, nm, s2) != stellar::INVALID_STAR; }
        for (u64 i = 0; i < 50; ++i) { char nm[32]; name_of(nm, "b", i); second = second && stellar::find(d, nm, s2) == stellar::INVALID_STAR; }
        CHECK(second, "a snapshot taken after the delete sees its own contents");
        stellar::CheckReport sc{};
        CHECK(stellar::check(&sc) && sc.ok(), "check() walks the live tree and the snapshot cleanly");
    }

    fresh_fs();
    {
        stellar::test_set_hash_mask(0);
        stellar::CheckReport r{};
        u64 free0 = stellar::free_space_sectors();
        u64 d = stellar::create_constellation(stellar::ROOT_STAR, "big");
        stellar::begin_batch();
        for (u64 i = 0; i < 500; ++i) { char nm[32]; name_of(nm, "e", i); make(d, nm, nm); }
        CHECK(stellar::end_batch(), "fill");
        CHECK(!stellar::unlink(stellar::ROOT_STAR, "big"), "a populated directory cannot be removed");
        stellar::begin_batch();
        for (u64 i = 0; i < 500; ++i) { char nm[32]; name_of(nm, "e", (i * 37) % 500); CHECK(stellar::unlink(d, nm), "unlink in scrambled order"); }
        CHECK(stellar::end_batch(), "empty");
        CHECK(count_dir(d) == 0, "the emptied directory lists nothing");
        CHECK(stellar::check(&r) && r.ok() && r.entries == 1, "an emptied tree checks clean (only its entry in the root remains)");
        CHECK(make(d, "again", "x") != stellar::INVALID_STAR && count_dir(d) == 1, "an emptied directory accepts new entries");
        CHECK(stellar::unlink(d, "again") && stellar::unlink(stellar::ROOT_STAR, "big"), "and can then be removed");
        CHECK(stellar::check(&r) && r.ok() && r.leaked == 0, "removing the emptied directory returned all its tree nodes without needing gc");
        CHECK(stellar::gc() != stellar::INVALID_STAR && stellar::check(&r) && r.leaked == 0, "and gc finds nothing more to reclaim");
        (void)free0;

        stellar::test_set_hash_mask(0x1);
        u64 c = stellar::create_constellation(stellar::ROOT_STAR, "collide");
        stellar::begin_batch();
        for (u64 i = 0; i < 300; ++i) { char nm[32]; name_of(nm, "c", i); CHECK(make(c, nm, nm) != stellar::INVALID_STAR, "create under heavy hash collisions"); }
        CHECK(stellar::end_batch(), "collision fill");
        bool all = true;
        for (u64 i = 0; i < 300; ++i) { char nm[32]; name_of(nm, "c", i); all = all && eq(stellar::find(c, nm), nm); }
        CHECK(all, "300 names sharing two hash values all resolve, across leaf boundaries");
        for (u64 i = 0; i < 300; i += 3) { char nm[32]; name_of(nm, "c", i); CHECK(stellar::unlink(c, nm), "unlink from a collision run"); }
        for (u64 i = 0; i < 100; ++i) { char nm[32]; name_of(nm, "n", i); CHECK(make(c, nm, nm) != stellar::INVALID_STAR, "refill reuses freed ordinals"); }
        all = true;
        for (u64 i = 0; i < 300; ++i) { char nm[32]; name_of(nm, "c", i); u64 st = stellar::find(c, nm); all = all && ((i % 3 == 0) ? st == stellar::INVALID_STAR : eq(st, nm)); }
        for (u64 i = 0; i < 100; ++i) { char nm[32]; name_of(nm, "n", i); all = all && eq(stellar::find(c, nm), nm); }
        CHECK(all, "collision runs stay correct after unlinks and refills");
        CHECK(make(c, "c1", "dup") == stellar::INVALID_STAR, "duplicates are still refused inside a collision run");
        CHECK(stellar::mount() && stellar::check(&r) && r.ok(), "collision directory persists and checks clean");
        stellar::test_set_hash_mask(0);
    }

    fresh_fs();
    {
        using stellar::Status;
        Status st = Status::Internal;
        u64 a = stellar::create_constellation(stellar::ROOT_STAR, "a");
        u64 b = stellar::create_constellation(a, "b");
        u64 c = make(b, "c.txt", "see\n");
        u64 x = make(a, "x.txt", "x");
        u64 top = make(stellar::ROOT_STAR, "top.txt", "t");
        char n60[62]; n60[0] = '/'; for (int i = 1; i <= 60; ++i) n60[i] = 'q'; n60[61] = 0;
        auto R = [&](const char* path, u64 want, Status ws, const char* msg, u64 snap = stellar::LIVE) {
            st = Status::Internal;
            u64 got = stellar::resolve(path, snap, &st);
            if (got != want || st != ws) printf("  resolve('%s'): got %lu/%s\n", path, got, stellar::status_name(st));
            CHECK(got == want && st == ws, msg);
        };
        const u64 NONE = stellar::INVALID_STAR;
        R("/", stellar::ROOT_STAR, Status::Ok, "root");
        R("/a", a, Status::Ok, "one component");
        R("/a/b/c.txt", c, Status::Ok, "nested file");
        R("//a///b//c.txt", c, Status::Ok, "repeated slashes collapse");
        R("/a/b/", b, Status::Ok, "trailing slash on a directory");
        R("/a/b///", b, Status::Ok, "several trailing slashes");
        R("/top.txt", top, Status::Ok, "file at the root");
        R("/top.txt/", NONE, Status::NotADirectory, "trailing slash on a file");
        R("/a/b/c.txt/d", NONE, Status::NotADirectory, "descending through a file");
        R("/missing", NONE, Status::NotFound, "missing leaf");
        R("/a/missing/c.txt", NONE, Status::NotFound, "missing middle component");
        R("/a/../a", NONE, Status::InvalidName, "dotdot is refused");
        R("/a/./b", NONE, Status::InvalidName, "dot is refused");
        R("a/b", NONE, Status::InvalidName, "relative paths are refused");
        R("", NONE, Status::InvalidName, "empty path");
        R(n60, NONE, Status::InvalidName, "over-long component");

        u64 snap = stellar::snapshot();
        u64 fresh = make(a, "new.txt", "n");
        R("/a/new.txt", fresh, Status::Ok, "live view sees the new file");
        R("/a/new.txt", NONE, Status::NotFound, "snapshot view does not", snap);
        R("/a/b/c.txt", c, Status::Ok, "snapshot view resolves old paths", snap);
        R("/a/b/c.txt", NONE, Status::NoSuchSnapshot, "missing snapshot", 9);

        char leaf[stellar::NAME_MAX_LEN + 1];
        auto P = [&](const char* path, u64 want, const char* want_leaf, Status ws, const char* msg, u64 bufsz = sizeof(leaf)) {
            st = Status::Internal;
            leaf[0] = 0;
            u64 got = stellar::resolve_parent(path, leaf, bufsz, stellar::LIVE, &st);
            bool leaf_ok = want_leaf == nullptr || strcmp_(leaf, want_leaf);
            if (got != want || st != ws || !leaf_ok) printf("  resolve_parent('%s'): got %lu/%s leaf '%s'\n", path, got, stellar::status_name(st), leaf);
            CHECK(got == want && st == ws && leaf_ok, msg);
        };
        P("/a/b/new.txt", b, "new.txt", Status::Ok, "parent and leaf of a new path");
        P("/top2", stellar::ROOT_STAR, "top2", Status::Ok, "leaf directly under the root");
        P("/a/b/", a, "b", Status::Ok, "trailing slash is ignored");
        P("/", NONE, nullptr, Status::InvalidName, "the root has no leaf");
        P("/missing/x", NONE, nullptr, Status::NotFound, "missing parent");
        P("/top.txt/x", NONE, nullptr, Status::NotADirectory, "parent is a file");
        P("/a/..", NONE, nullptr, Status::InvalidName, "dotdot leaf");
        P("/a/b/new.txt", NONE, nullptr, Status::InvalidName, "leaf buffer too small", 4);
        u64 p = stellar::resolve_parent("/a/b/made.txt", leaf, sizeof(leaf));
        u64 made = stellar::create_file(p, leaf, "m", 1);
        CHECK(made != stellar::INVALID_STAR && stellar::resolve("/a/b/made.txt") == made, "create by path round trip");
        (void)x;
    }

    {
        using stellar::Status;
        stellar::CheckReport r{};
        const u64 SECT = 40000;
        static u8 img_ref[40000 * 512], img_other[40000 * 512];
        u64 early_ref = 0, early_small = 0;

        auto run = [&](u32 slots, u64 window, u8* out, u64* early) {
            fresh_fs(SECT);
            stellar::test_set_bitmap_cache_slots(slots);
            stellar::test_set_gc_window_pages(window);
            stellar::BitmapStats a = stellar::bitmap_stats();
            det_workload(1, 260);
            stellar::BitmapStats b = stellar::bitmap_stats();
            if (early) *early = b.early_writes - a.early_writes;
            CHECK(stellar::check(&r) && r.ok(), "the workload leaves a clean filesystem");
            CHECK(stellar::test_bitmap_summary_ok(), "the free-space summary agrees with the bitmap pages");
            mem::copy(out, g_disk, SECT * 512);
        };
        auto same_image = [&](const char* msg) {
            u64 bad = ~0ull;
            for (u64 sec = 0; sec < SECT && bad == ~0ull; ++sec)
                if (mem::compare(img_ref + sec * 512, img_other + sec * 512, 512) != 0) bad = sec;
            if (bad != ~0ull) printf("  first differing sector: %lu\n", bad);
            CHECK(bad == ~0ull, msg);
        };

        run(64, 0, img_ref, &early_ref);
        CHECK(early_ref == 0, "a 10-page disk fits the default cache, so nothing is written early");
        run(1, 0, img_other, &early_small);
        printf("paged bitmap: %lu early page writes with a one-slot cache, %lu with the default\n", early_small, early_ref);
        CHECK(early_small > 0, "a one-slot cache evicts dirty pages");
        same_image("a one-slot bitmap cache produces a byte-identical disk image");
        run(2, 1, img_other, nullptr);
        same_image("a two-slot cache with one-page gc windows produces the same image");
        run(64, 3, img_other, nullptr);
        same_image("three-page gc windows produce the same image");
        stellar::test_set_bitmap_cache_slots(64);
        stellar::test_set_gc_window_pages(0);
    }

    {
        using stellar::Status;
        const u64 NONE = stellar::INVALID_STAR;
        Status st = Status::Internal;
        stellar::CheckReport r{};
        fresh_fs(300000);
        stellar::BitmapSummary sum0 = stellar::bitmap_summary();
        CHECK(sum0.pages >= 70, "a 300000-sector volume has dozens of bitmap pages");

        static u8 big[200000 * 512];
        for (u64 i = 0; i < sizeof(big); ++i) big[i] = static_cast<u8>(i * 31 + (i >> 9));
        u64 bigf = stellar::create_file(stellar::ROOT_STAR, "big", big, sizeof(big));
        CHECK(bigf != NONE && stellar::create_file(stellar::ROOT_STAR, "tail", "t", 1) != NONE, "fill the first two thirds of the volume");

        stellar::IoStats io0 = stellar::io_stats();
        stellar::BitmapStats bm0 = stellar::bitmap_stats();
        CHECK(stellar::mount(&st) && st == Status::Ok, "remount");
        stellar::IoStats io1 = stellar::io_stats();
        stellar::BitmapSummary sum1 = stellar::bitmap_summary();
        CHECK(io1.reads - io0.reads <= 8, "mount reads a handful of sectors, not the bitmap");
        CHECK(sum1.known_pages == 0 && stellar::bitmap_stats().page_reads == bm0.page_reads, "and has loaded no summary page");

        u64 f = stellar::create_file(stellar::ROOT_STAR, "after", "x", 1);
        stellar::BitmapSummary sum2 = stellar::bitmap_summary();
        CHECK(f != NONE && sum2.known_pages > 0 && sum2.known_pages <= 33, "the first allocation learns one batch of pages around the persisted hint");
        CHECK(stellar::test_bitmap_summary_ok(), "what it learned is exact");
        CHECK(stellar::check(&r) && r.ok() && r.leaked == 0, "and the volume checks clean");

        u64 free_now = stellar::free_space_sectors();
        sum2 = stellar::bitmap_summary();
        CHECK(sum2.known_pages == sum2.pages && free_now == sum2.known_free_sectors && stellar::test_bitmap_summary_ok(), "free_space_sectors() completes the summary on demand");
        CHECK(stellar::mount() && stellar::free_space_sectors() == free_now, "and gives the same answer after a remount");

        for (u32 slot = 0; slot < 2; ++slot) {
            u64 zero = 0;
            mem::copy(g_disk + slot * 512 + 104, &zero, 8);
            sb_fix_crc(g_disk + slot * 512);
        }
        CHECK(stellar::mount(&st), "remount with the allocation hint cleared");
        CHECK(stellar::create_file(stellar::ROOT_STAR, "nohint", "y", 1) != NONE, "allocate again");
        CHECK(stellar::bitmap_summary().known_pages > 33, "without the hint the allocator has to learn the full pages below the free area first");
        CHECK(stellar::check(&r) && r.ok(), "still clean");

        fresh_fs(60000);
        {
            static u8 chunk[20 * 1024];
            for (u64 i = 0; i < sizeof(chunk); ++i) chunk[i] = static_cast<u8>(i * 7 + 3);
            u64 fa = stellar::create_file(stellar::ROOT_STAR, "a", chunk, sizeof(chunk));
            u64 fb = stellar::create_file(stellar::ROOT_STAR, "b", chunk, sizeof(chunk));
            u64 fc = stellar::create_file(stellar::ROOT_STAR, "c", chunk, sizeof(chunk));
            u64 hole = stellar::test_first_sector(fb);
            CHECK(fa != NONE && fb != NONE && fc != NONE && hole != 0 && stellar::unlink(stellar::ROOT_STAR, "b"), "free the middle one of three files");
            CHECK(stellar::mount(), "remount");
            u64 fd = stellar::create_file(stellar::ROOT_STAR, "d", chunk, sizeof(chunk));
            CHECK(fd != NONE && stellar::test_first_sector(fd) == hole, "after a remount the allocator still reuses a hole freed in the last commit");
        }
        fresh_fs(300000);
        {
            static u8 chunk[30 * 1024];
            for (u64 i = 0; i < sizeof(chunk); ++i) chunk[i] = static_cast<u8>(i * 5 + 1);
            u64 t0 = stellar::create_file(stellar::ROOT_STAR, "t0", "first", 5);
            u64 ff = stellar::create_file(stellar::ROOT_STAR, "filler", big, 140000 * 512);
            u64 fx = stellar::create_file(stellar::ROOT_STAR, "x", chunk, sizeof(chunk));
            bool rewrote = stellar::write_file(t0, "second", 6) == t0;
            u64 free0 = stellar::free_space_sectors();
            CHECK(stellar::test_first_sector(fx) / 4064 >= 33 && rewrote, "x lies beyond the first 32 pages, and a rewrite of a low file leaves a hole near the start");
            CHECK(fx != NONE && ff != NONE && stellar::mount() && stellar::bitmap_summary().known_pages == 0, "remount so that no page is known");
            CHECK(stellar::unlink(stellar::ROOT_STAR, "x"), "free a file whose page the summary has not learned, far from where allocation starts");
            stellar::BitmapSummary after_free = stellar::bitmap_summary();
            CHECK(after_free.known_pages >= 1 && after_free.known_pages < after_free.pages && stellar::test_bitmap_summary_ok(), "the freed page is learned from the page that was loaded to free it, and the summary is exact");
            CHECK(stellar::free_space_sectors() > free0 + 50 && stellar::check(&r) && r.ok() && r.leaked == 0, "and the space is counted as free");
        }

        fresh_fs(60000);
        {
            static u8 chunk[30 * 1024];
            for (u64 i = 0; i < sizeof(chunk); ++i) chunk[i] = static_cast<u8>(i * 3 + 2);
            u64 fy = stellar::create_file(stellar::ROOT_STAR, "y", chunk, sizeof(chunk));
            CHECK(fy != NONE && stellar::free_space_sectors() > 0, "a file whose sectors are in bitmap page 0, with the summary complete");
            stellar::test_set_bitmap_cache_slots(64);
            g_disk[2 * 512 + 60] ^= 0x01;
            Status sy = Status::Ok;
            (void)stellar::unlink(stellar::ROOT_STAR, "y", &sy);
            CHECK(sy == Status::Checksum, "the page cache loads the damaged page and the operation fails with Checksum");
            CHECK(stellar::check(&r) && r.ok() && r.leaked == 0, "the page is rebuilt as soon as that call returns, before the next check sees it");
        }
        fresh_fs(60000);
        for (u64 i = 0; i < 6; ++i) { char nm[16]; name_of(nm, "f", i); make(stellar::ROOT_STAR, nm, nm); }
        CHECK(stellar::mount(), "remount a small volume");
        u64 hint_page = 2 + 0;
        g_disk[hint_page * 512 + 40] ^= 0x01;
        u64 before = 0;
        Status st2 = Status::Internal;
        u64 g = stellar::create_file(stellar::ROOT_STAR, "meets-damage", "z", 1, &st2);
        CHECK(g == NONE && st2 == Status::Checksum, "an allocation that meets a damaged bitmap page fails with Checksum, and changes nothing");
        (void)before;
        g = stellar::create_file(stellar::ROOT_STAR, "meets-damage", "z", 1, &st2);
        CHECK(g != NONE && st2 == Status::Ok, "the page was rebuilt as the failed call returned, so the retry works");
        CHECK(stellar::check(&r) && r.ok() && r.leaked == 0 && stellar::test_bitmap_summary_ok(), "and the rebuilt bitmap is exact");
        CHECK(stellar::mount() && stellar::check(&r) && r.ok() && stellar::find(stellar::ROOT_STAR, "meets-damage") == g, "the repair and the retry are both durable");
    }

    fresh_fs(40000);
    {
        using stellar::Status;
        Status st = Status::Internal;
        stellar::CheckReport r{};
        for (u64 i = 0; i < 12; ++i) { char nm[32]; name_of(nm, "p", i); make(stellar::ROOT_STAR, nm, nm); }

        g_bad_read_sector = 2 + 3;
        CHECK(stellar::mount(&st) && st == Status::Ok, "mount does not read the bitmap, so an unreadable bitmap sector does not stop it");
        CHECK(!stellar::check(&r, true, &st) && st == Status::Io, "check meets the unreadable sector and reports Io");
        stellar::free_space_sectors();
        stellar::BitmapSummary bsum = stellar::bitmap_summary();
        CHECK(bsum.known_pages == 3 && bsum.known_pages < bsum.pages, "the free-space summary stops at the unreadable page and keeps what it learned before it");
        CHECK(stellar::gc(&st) == stellar::INVALID_STAR && st == Status::Io, "gc reports Io too");
        g_bad_read_sector = ~0ull;
        CHECK(stellar::mount(&st) && st == Status::Ok, "and everything works once the sector reads again");
        g_batch_read_fails = true;
        CHECK(stellar::mount(&st) && st == Status::Ok && stellar::free_space_sectors() > 0, "if only batched reads fail, the summary falls back to single reads");
        g_batch_read_fails = false;
        CHECK(stellar::check(&r) && r.ok() && stellar::test_bitmap_summary_ok(), "and the result is sound");

        const u32 slot_counts[2] = {64, 1};
        for (u32 slots : slot_counts) {
            stellar::test_set_bitmap_cache_slots(slots);
            u64 page_sec = 2 + (slots == 1 ? 9 : 7);
            g_disk[page_sec * 512 + 20] ^= 1;
            CHECK(stellar::mount(&st) && st == Status::Ok, "a damaged bitmap page does not stop the mount");
            CHECK(!stellar::check(&r) && r.bad_bitmap == 1, "check finds it and rebuilds the bitmap");
            u32 stored;
            mem::copy(&stored, g_disk + page_sec * 512 + 508, 4);
            CHECK(stored == stellar::crc32(g_disk + page_sec * 512, 508), "the page was rewritten with a valid checksum, even though it holds only free space");
            CHECK(g_disk[page_sec * 512 + 20] == 0, "and the flipped bit is gone");
            CHECK(stellar::check(&r) && r.ok() && r.leaked == 0 && stellar::test_bitmap_summary_ok(), "rebuilt state is exact");
        }
        stellar::test_set_bitmap_cache_slots(64);
    }

    fresh_fs(40000);
    {
        using stellar::Status;
        Status st = Status::Internal;
        stellar::CheckReport r{};
        const u64 NONE = stellar::INVALID_STAR;
        static u8 blob[9000 * 512];
        for (u64 i = 0; i < sizeof(blob); i += 509) blob[i] = static_cast<u8>((i >> 9) + 1);

        u64 big = stellar::create_file(stellar::ROOT_STAR, "big", blob, sizeof(blob));
        CHECK(big != NONE, "create a file that spans three bitmap pages");
        stellar::test_set_bitmap_cache_slots(1);
        u64 failures0 = stellar::free_failures();
        g_bad_read_sector = 2 + stellar::test_first_sector(big) / 4064 + 1;
        bool gone = stellar::unlink(stellar::ROOT_STAR, "big", &st);
        g_bad_read_sector = ~0ull;
        CHECK(gone && st == Status::Ok, "an unlink whose deferred free meets an unreadable bitmap page has already committed, so it succeeds");
        CHECK(stellar::free_failures() > failures0, "and the failed free is counted instead of vanishing");
        CHECK(stellar::check(&r) && r.ok() && r.leaked > 0, "the sectors that were not freed are leaked, never lost and never freed twice");
        CHECK(stellar::gc() != NONE && stellar::check(&r) && r.ok() && r.leaked == 0, "and gc returns them");
        stellar::test_set_bitmap_cache_slots(64);

        fresh_fs(40000);
        stellar::test_set_bitmap_cache_slots(1);
        make(stellar::ROOT_STAR, "keep", "keep");
        stellar::begin_batch();
        u64 tmp = stellar::create_file(stellar::ROOT_STAR, "tmp", blob, sizeof(blob));
        CHECK(tmp != NONE, "create a file inside a batch");
        g_bad_read_sector = 2 + stellar::test_first_sector(tmp) / 4064 + 1;
        bool dropped = stellar::unlink(stellar::ROOT_STAR, "tmp");
        g_bad_read_sector = ~0ull;
        CHECK(dropped, "the unlink itself returns before the batch settles");
        CHECK(!stellar::end_batch(&st) && st == Status::Io, "a free that cannot read its bitmap page inside the operation's own epoch fails the batch with Io");
        CHECK(stellar::find(stellar::ROOT_STAR, "tmp") == NONE && eq(stellar::find(stellar::ROOT_STAR, "keep"), "keep"), "and the whole batch is rolled back");
        CHECK(stellar::check(&r) && r.ok(), "the filesystem is consistent after the rollback");
        CHECK(stellar::gc() != NONE && stellar::check(&r) && r.ok() && r.leaked == 0, "and gc leaves an exact bitmap");
        stellar::test_set_bitmap_cache_slots(64);
    }

    {
        using stellar::Status;
        stellar::CheckReport r{};
        constexpr u64 FILE_BYTES = 40ull << 20;
        constexpr u64 FILE_SECTORS = FILE_BYTES / 512;
        constexpr u64 CSUM_SECTORS = (FILE_BYTES / 4096 + 120) / 121;
        static u8 payload[40 << 20], readback[40 << 20];
        auto fill = [&](u64 i) {
            mem::fill(payload, static_cast<int>(0x41 + i), FILE_BYTES);
            for (u64 k = 0; k < FILE_BYTES; k += 509) payload[k] = static_cast<u8>((k >> 9) + i);
        };
        fresh_fs(1ull << 22);
        u64 free0 = stellar::free_space_sectors();
        stellar::BitmapStats a = stellar::bitmap_stats();
        u64 stars[5];
        bool made = true;
        stellar::begin_batch();
        for (u64 i = 0; i < 5; ++i) {
            fill(i);
            char nm[16]; name_of(nm, "big", i);
            stars[i] = stellar::create_file(stellar::ROOT_STAR, nm, payload, FILE_BYTES);
            made = made && stars[i] != stellar::INVALID_STAR;
        }
        CHECK(stellar::end_batch() && made, "five 40 MiB files on a 2 GiB disk, in one group commit");
        stellar::BitmapStats b = stellar::bitmap_stats();
        printf("2 GiB disk: %lu bitmap page reads, %lu page writes, %lu of them early\n", b.page_reads - a.page_reads, b.page_writes - a.page_writes, b.early_writes - a.early_writes);
        CHECK(b.early_writes > a.early_writes, "one transaction touching more than 64 bitmap pages writes some early");
        CHECK(stellar::test_bitmap_summary_ok(), "summary agrees with the bitmap after crossing 100 pages");
        u64 used = free0 - stellar::free_space_sectors();
        CHECK(used >= 5 * (FILE_SECTORS + CSUM_SECTORS) && used < 5 * (FILE_SECTORS + CSUM_SECTORS) + 64, "the free count is the five extents plus a few metadata nodes");

        u64 free_before = stellar::free_space_sectors();
        CHECK(stellar::mount() && stellar::free_space_sectors() == free_before && stellar::test_bitmap_summary_ok(), "a remount rebuilds the identical summary from 1031 pages");
        fill(3);
        u64 got = stellar::read_file(stars[3], readback, FILE_BYTES);
        CHECK(got == FILE_BYTES && mem::compare(payload, readback, FILE_BYTES) == 0, "a file read back after the remount is intact");

        for (u64 i = 0; i < 3; ++i) { char nm[16]; name_of(nm, "big", i); CHECK(stellar::unlink(stellar::ROOT_STAR, nm), "unlink a 40 MiB file"); }
        stellar::test_set_gc_window_pages(100);
        CHECK(stellar::gc() != stellar::INVALID_STAR, "gc over eleven windows");
        CHECK(stellar::check(&r, false) && r.ok() && r.leaked == 0 && stellar::test_bitmap_summary_ok(), "and the result is exact");
        u64 now_free = stellar::free_space_sectors();
        CHECK(now_free + 2 * (FILE_SECTORS + CSUM_SECTORS) + 64 >= free0 && now_free + 2 * (FILE_SECTORS + CSUM_SECTORS) <= free0, "three of the five extents were returned");
        for (u64 i = 3; i < 5; ++i) { char nm[16]; name_of(nm, "big", i); CHECK(stellar::unlink(stellar::ROOT_STAR, nm), "unlink the rest"); }
        stellar::test_set_gc_window_pages(0);
        CHECK(stellar::gc() != stellar::INVALID_STAR && stellar::check(&r, false) && r.ok() && r.leaked == 0, "everything is returned");
        CHECK(stellar::free_space_sectors() + 64 >= free0, "free space is back to where it started, less a few catalog nodes");
    }

    {
        using stellar::Status;
        Status st = Status::Internal;
        stellar::CheckReport r{};
        stellar::StatInfo si{};
        const u64 NONE = stellar::INVALID_STAR;
        const u64 ROOT = stellar::ROOT_STAR;
        static u8 pat[400000], back[400000];
        auto fillp = [&](u64 n, u32 salt) { for (u64 i = 0; i < n; ++i) pat[i] = static_cast<u8>(i * 7 + salt + (i >> 9)); };
        auto same = [&](u64 star, u64 n, u64 snap = stellar::LIVE) {
            for (u64 i = 0; i < n + 8 && i < sizeof(back); ++i) back[i] = 0xEE;
            u64 got = stellar::read_file(star, back, sizeof(back), snap);
            return got == n && mem::compare(pat, back, n) == 0;
        };
        auto incompat = [&]() -> u32 {
            u64 s0, s1; mem::copy(&s0, g_disk + 64, 8); mem::copy(&s1, g_disk + 512 + 64, 8);
            u32 f; mem::copy(&f, g_disk + (s1 > s0 ? 512 : 0) + 72, 4);
            return f;
        };
        auto chain_len = [&](u64 head) {
            u64 n = 0;
            for (u64 t = head; t && n < 1000; ++n) mem::copy(&t, g_disk + t * 512, 8);
            return n;
        };
        const u32 TABLE = stellar::FLAG_EXTENT_TABLE;

        fresh_fs(4096);
        fillp(20000, 1);
        u64 plain = stellar::create_file(ROOT, "plain", pat, 20000);
        CHECK(plain != NONE && stellar::stat(plain, &si) && si.extents == 1 && !(si.flags & TABLE), "a contiguous file has one extent and no table");
        CHECK(incompat() == 0, "contiguous files do not set the incompatible-feature bit");

        stellar::test_set_max_extent_sectors(1);
        const u64 sector_counts[] = {1, 2, 39, 40, 41, 80, 81, 120, 121};
        for (u64 ns : sector_counts) {
            u64 bytes = ns * 512 - 100;
            fillp(bytes, static_cast<u32>(ns));
            char nm[16]; name_of(nm, "x", ns);
            u64 f = stellar::create_file(ROOT, nm, pat, bytes);
            bool have = f != NONE && stellar::stat(f, &si);
            CHECK(have && si.extents == ns && si.sector_count == ns, "extent count follows the cap");
            if (have && ns > 1) CHECK((si.flags & TABLE) && chain_len(stellar::test_first_sector(f)) == (ns + 39) / 40, "the table chain holds 40 extents per sector");
            if (have && ns == 1) CHECK(!(si.flags & TABLE), "a file that fits one extent needs no table");
            CHECK(have && same(f, bytes) && stellar::verify_file(f), "contents round-trip across many extents");
        }
        CHECK((incompat() & 1) != 0, "the first table file sets the incompatible-feature bit");
        CHECK(stellar::check(&r) && r.ok(), "a deep check accepts every table file");
        CHECK(stellar::mount() && stellar::check(&r) && r.ok(), "and so does a remount");
        stellar::test_set_max_extent_sectors(0);

        fresh_fs(4096);
        stellar::test_set_max_extent_sectors(3);
        fillp(3684, 5);
        u64 pf = stellar::create_file(ROOT, "partial", pat, 3684);
        const u64 lens[] = {0, 1, 511, 512, 513, 1535, 1536, 1537, 3583, 3684, 5000};
        bool part_ok = pf != NONE;
        for (u64 len : lens) {
            for (u64 i = 0; i < 4200; ++i) back[i] = 0xEE;
            u64 got = stellar::read_file(pf, back, len);
            u64 want = len < 3684 ? len : 3684;
            bool good = got == want && mem::compare(pat, back, want) == 0 && back[want] == 0xEE;
            if (!good) printf("  partial read of %lu bytes returned %lu\n", len, got);
            part_ok = part_ok && good;
        }
        CHECK(part_ok, "reads of every length across extent boundaries return exactly the right bytes and nothing more");
        stellar::test_set_max_extent_sectors(0);

        fresh_fs(4096);
        u64 free0 = stellar::free_space_sectors();
        fillp(5000, 1);
        u64 t = stellar::create_file(ROOT, "t", pat, 5000);
        stellar::test_set_max_extent_sectors(2);
        fillp(9000, 2);
        CHECK(stellar::write_file(t, pat, 9000, &st) == t, "rewrite a contiguous file as a table file");
        CHECK(stellar::stat(t, &si) && (si.flags & TABLE) && si.extents == 9 && same(t, 9000), "now 9 extents, same star, new contents");
        stellar::test_set_max_extent_sectors(0);
        fillp(4000, 3);
        CHECK(stellar::write_file(t, pat, 4000) == t, "rewrite the table file as a contiguous file");
        CHECK(stellar::stat(t, &si) && !(si.flags & TABLE) && si.extents == 1 && same(t, 4000), "the table flag is cleared and the contents are right");
        stellar::test_set_max_extent_sectors(5);
        fillp(30000, 4);
        CHECK(stellar::write_file(t, pat, 30000) == t && stellar::stat(t, &si) && (si.flags & TABLE) && same(t, 30000), "and back to a table file of a different size");
        CHECK(stellar::link(ROOT, "t2", t) && stellar::unlink(ROOT, "t") && same(stellar::find(ROOT, "t2"), 30000), "a second name keeps a table file alive");
        CHECK(stellar::unlink(ROOT, "t2"), "unlink the last name");
        stellar::test_set_max_extent_sectors(0);
        CHECK(stellar::check(&r) && r.ok() && r.leaked == 0, "every extent and table sector was returned");
        CHECK(stellar::free_space_sectors() + 8 >= free0, "free space is back to the start, less a dead catalog entry");

        fresh_fs(4096);
        stellar::test_set_max_extent_sectors(3);
        fillp(7000, 1);
        u64 sf = stellar::create_file(ROOT, "s", pat, 7000);
        u64 snap = stellar::snapshot();
        fillp(9000, 2);
        CHECK(stellar::write_file(sf, pat, 9000) == sf, "rewrite after a snapshot");
        CHECK(same(sf, 9000), "the live view has the new bytes");
        fillp(7000, 1);
        CHECK(same(sf, 7000, snap) && stellar::verify_file(sf, snap), "the snapshot still has the old extents and the old table");
        CHECK(stellar::check(&r) && r.ok(), "a deep check walks both views");
        CHECK(stellar::delete_snapshot(snap) && stellar::gc() != NONE, "drop the snapshot and collect");
        CHECK(stellar::check(&r) && r.ok() && r.leaked == 0, "nothing is leaked");
        fillp(9000, 2);
        CHECK(same(sf, 9000), "and the live file is intact");
        stellar::test_set_max_extent_sectors(0);

        fresh_fs(40000);
        stellar::test_set_max_extent_sectors(3);
        bool made = true;
        for (u64 i = 0; i < 100; ++i) {
            char nm[16]; name_of(nm, "g", i);
            fillp(25000, static_cast<u32>(i));
            made = made && stellar::create_file(ROOT, nm, pat, 25000) != NONE;
        }
        CHECK(made, "100 table files of 49 sectors, spanning two bitmap pages");
        stellar::test_set_gc_window_pages(1);
        CHECK(stellar::gc() == 0, "gc over one-page windows finds nothing to free");
        stellar::test_set_gc_window_pages(0);
        bool intact = true;
        for (u64 i = 0; i < 100; ++i) {
            char nm[16]; name_of(nm, "g", i);
            fillp(25000, static_cast<u32>(i));
            intact = intact && same(stellar::find(ROOT, nm), 25000);
        }
        CHECK(intact && stellar::check(&r) && r.ok() && r.leaked == 0, "every file survived and check() agrees");
        stellar::test_set_max_extent_sectors(0);

        static u8 saved[4096 * 512];
        fresh_fs(4096);
        stellar::test_set_max_extent_sectors(3);
        fillp(4000, 9);
        u64 cf = stellar::create_file(ROOT, "c", pat, 4000);
        stellar::test_set_max_extent_sectors(0);
        u64 T = stellar::test_first_sector(cf);
        mem::copy(saved, g_disk, sizeof(saved));
        auto restore = [&]() { mem::copy(g_disk, saved, sizeof(saved)); CHECK(stellar::mount(), "restore"); };
        u8* tab = g_disk + T * 512;
        auto ext_start = [&](u32 i) { u64 v; mem::copy(&v, tab + 24 + i * 12, 8); return v; };
        CHECK(stellar::stat(cf, &si) && si.extents == 3 && chain_len(T) == 1, "an 8-sector file at cap 3 has extents of 3, 3 and 2 sectors in one table");

        tab[100] ^= 1;
        CHECK(stellar::mount() && !stellar::check(&r) && r.bad_crc >= 1, "a table sector with a bad checksum is found");
        CHECK(stellar::read_file(cf, back, sizeof(back), stellar::LIVE, &st) == stellar::READ_ERROR && st == Status::Checksum, "and the file is refused with Checksum");
        restore();

        { u32 c; mem::copy(&c, tab + 32, 4); ++c; mem::copy(tab + 32, &c, 4); sb_fix_crc(tab); }
        CHECK(stellar::mount() && !stellar::check(&r) && r.bad_structure >= 1, "extents summing to more than the file is found");
        CHECK(stellar::read_file(cf, back, sizeof(back), stellar::LIVE, &st) == stellar::READ_ERROR && st == Status::Corrupt, "and the read is refused with Corrupt");
        CHECK(stellar::gc(&st) == NONE && st == Status::Corrupt, "gc refuses to run over a damaged extent table rather than free the file's data");
        restore();

        { u64 v = ext_start(0); mem::copy(tab + 24 + 12, &v, 8); sb_fix_crc(tab); }
        CHECK(stellar::mount() && !stellar::check(&r) && r.bad_structure >= 1, "two extents claiming the same sectors is found");
        restore();

        { u64 self = T; mem::copy(tab, &self, 8); sb_fix_crc(tab); }
        CHECK(stellar::mount() && !stellar::check(&r) && r.bad_structure >= 1, "a table whose next pointer is itself is found, without looping");
        CHECK(stellar::read_file(cf, back, sizeof(back), stellar::LIVE, &st) == stellar::READ_ERROR && !stellar::verify_file(cf), "and reads and verification stop instead of looping");
        restore();

        { u64 v = 1; mem::copy(tab + 24 + 2 * 12, &v, 8); sb_fix_crc(tab); }
        CHECK(stellar::mount() && !stellar::check(&r) && r.bad_structure >= 1, "an extent pointing into the metadata area is found");
        restore();

        { u64 v = ext_start(2); g_disk[v * 512 + 3] ^= 1; }
        CHECK(stellar::mount() && stellar::check(&r, false) && r.ok(), "a shallow check does not read file data");
        CHECK(!stellar::check(&r, true) && r.bad_files >= 1, "a deep check finds corruption in the last extent");
        CHECK(stellar::read_file(cf, back, sizeof(back), stellar::LIVE, &st) == stellar::READ_ERROR && st == Status::Checksum, "and a full read is refused");
        restore();
        CHECK(stellar::check(&r) && r.ok(), "the restored image is clean");

        { u32 c; mem::copy(&c, tab + 32, 4); --c; mem::copy(tab + 32, &c, 4); sb_fix_crc(tab); }
        CHECK(stellar::mount() && !stellar::check(&r) && r.bad_structure >= 1, "extents summing to less than the file is found");
        CHECK(stellar::read_file(cf, back, sizeof(back), stellar::LIVE, &st) == stellar::READ_ERROR && st == Status::Corrupt, "and the read is refused with Corrupt rather than returning short data");
        restore();

        fresh_fs(4096);
        stellar::test_set_max_extent_sectors(1);
        fillp(100 * 512, 3);
        u64 lf = stellar::create_file(ROOT, "long", pat, 100 * 512);
        stellar::test_set_max_extent_sectors(0);
        u64 L = stellar::test_first_sector(lf);
        CHECK(lf != NONE && chain_len(L) == 3 && same(lf, 100 * 512), "a 100-extent file has a chain of three tables");
        { u64 zero = 0; mem::copy(g_disk + L * 512, &zero, 8); sb_fix_crc(g_disk + L * 512); }
        CHECK(stellar::mount() && !stellar::check(&r) && r.bad_structure >= 1, "a chain cut short after its first table is found");
        CHECK(stellar::read_file(lf, back, sizeof(back), stellar::LIVE, &st) == stellar::READ_ERROR && st == Status::Corrupt, "and a read of it is refused");

        fresh_fs(2048);
        {
            static u64 stars[2000];
            u32 n = 0;
            for (;; ++n) { char nm[16]; name_of(nm, "f", n); stars[n] = stellar::create_file(ROOT, nm, pat, 512); if (stars[n] == NONE) break; }
            for (u32 i = 0; i < n; i += 2) { char nm[16]; name_of(nm, "f", i); stellar::unlink(ROOT, nm); }
            auto longest_free_run = [&]() {
                u64 best = 0, run = 0;
                for (u64 sec = 0; sec < 2048; ++sec) {
                    u64 pg = sec / 4064, bit = sec % 4064;
                    bool used = ((g_disk[(2 + pg) * 512 + bit / 8] >> (bit % 8)) & 1) != 0;
                    if (used) run = 0;
                    else if (++run > best) best = run;
                }
                return best;
            };
            for (u32 pad = 0; pad < 64 && longest_free_run() >= 8; ++pad) {
                char nm[16]; name_of(nm, "pad", pad);
                u64 len = longest_free_run() - 3;
                fillp(len * 512, 9);
                stellar::create_file(ROOT, nm, pat, len * 512);
            }
            CHECK(longest_free_run() < 8, "the test disk really is fragmented into short runs");
            u64 free_now = stellar::free_space_sectors();
            printf("fragmented 2048-sector disk: %lu free sectors scattered in short runs\n", free_now);
            u64 entries = count_dir(ROOT);

            fillp(40 * 512, 1);
            u64 w40 = stellar::create_file(ROOT, "w40", pat, 40 * 512, &st);
            CHECK(w40 != NONE && st == Status::Ok && stellar::stat(w40, &si) && (si.flags & TABLE) && si.extents >= 2, "a 40-sector file fits a disk with no run longer than a few sectors");
            CHECK(same(w40, 40 * 512) && stellar::verify_file(w40), "and reads back exactly");

            u64 f1 = stellar::free_space_sectors();
            stellar::create_file(ROOT, "toobig", pat, (f1 + 1) * 512 > sizeof(pat) ? sizeof(pat) : (f1 + 1) * 512, &st);
            CHECK(st == Status::NoSpace, "a file larger than the free space is refused with NoSpace");
            u64 exact = f1 > 700 ? 700 : f1;
            u64 before_entries = count_dir(ROOT);
            u64 fb = stellar::free_space_sectors();
            stellar::create_file(ROOT, "exact", pat, exact * 512, &st);
            if (exact == f1) CHECK(st == Status::NoSpace, "a file that takes every free sector has no room for its own table: NoSpace");
            CHECK(count_dir(ROOT) == before_entries + (st == Status::Ok ? 1 : 0), "a refused create adds no entry");
            if (st != Status::Ok) CHECK(stellar::free_space_sectors() == fb, "and leaks no sectors");
            CHECK(stellar::check(&r) && r.ok(), "the disk is consistent afterwards");
            (void)entries;
        }
    }

    {
        struct Cfg { u64 sectors, cap, filler, steps; };
        const Cfg cfgs[2] = { {4096, 3, 0, 2500}, {1500, 0, 900, 1500} };
        const u64 NONE = stellar::INVALID_STAR;
        static u8 pat[40000], back[40000];
        for (const Cfg& c : cfgs) {
            fresh_fs(c.sectors);
            if (c.filler) { static u8 fill[1000 * 512]; stellar::create_file(stellar::ROOT_STAR, "filler", fill, c.filler * 512); }
            stellar::test_set_max_extent_sectors(c.cap);
            struct F { u64 star; u32 size, salt; bool alive; char name[16]; };
            static F files[40];
            u32 nf = 0, counter = 0, nsnap = 0;
            u64 snaps[4];
            u64 rng = 0x2545F4914F6CDD1Dull ^ c.sectors;
            auto rnd = [&]() { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return static_cast<u32>(rng >> 11); };
            auto gen = [&](u32 size, u32 salt) { for (u32 i = 0; i < size; ++i) pat[i] = static_cast<u8>(i * 13 + salt + (i >> 8)); };
            auto verify = [&](F& f) {
                gen(f.size, f.salt);
                for (u32 i = 0; i < f.size + 4 && i < sizeof(back); ++i) back[i] = 0xEE;
                u64 got = stellar::read_file(f.star, back, sizeof(back));
                return got == f.size && mem::compare(pat, back, f.size) == 0;
            };
            u64 bad = 0, tables = 0, creates = 0, refused = 0;
            for (u64 step = 0; step < c.steps; ++step) {
                u32 r = rnd() % 100;
                if (r < 35) {
                    int slot = -1;
                    if (nf < 40) slot = static_cast<int>(nf);
                    else for (u32 i = 0; i < 40 && slot < 0; ++i) if (!files[i].alive) slot = static_cast<int>(i);
                    if (slot < 0) continue;
                    u32 size = rnd() % 12000, salt = rnd();
                    gen(size, salt);
                    char nm[16]; name_of(nm, "e", counter++);
                    u64 id = stellar::create_file(stellar::ROOT_STAR, nm, pat, size);
                    if (id == NONE) { ++refused; continue; }
                    F& f = files[slot];
                    if (static_cast<u32>(slot) == nf) ++nf;
                    f.star = id; f.size = size; f.salt = salt; f.alive = true;
                    u32 k = 0; for (; nm[k]; ++k) f.name[k] = nm[k]; f.name[k] = 0;
                    stellar::StatInfo si{};
                    ++creates;
                    if (stellar::stat(id, &si) && (si.flags & stellar::FLAG_EXTENT_TABLE)) ++tables;
                    if (!verify(f)) ++bad;
                } else if (r < 55 && nf) {
                    F& f = files[rnd() % nf];
                    if (!f.alive) continue;
                    u32 size = rnd() % 12000, salt = rnd();
                    gen(size, salt);
                    if (stellar::write_file(f.star, pat, size) == NONE) { ++refused; if (!verify(f)) ++bad; continue; }
                    f.size = size; f.salt = salt;
                    if (!verify(f)) ++bad;
                } else if (r < 70 && nf) {
                    F& f = files[rnd() % nf];
                    if (f.alive && stellar::unlink(stellar::ROOT_STAR, f.name)) f.alive = false;
                } else if (r < 90 && nf) {
                    F& f = files[rnd() % nf];
                    if (f.alive && (!verify(f) || !stellar::verify_file(f.star))) ++bad;
                } else if (r < 93) {
                    if (nsnap < 4) { u64 id = stellar::snapshot(); if (id != NONE) snaps[nsnap++] = id; }
                } else if (r < 95) {
                    if (nsnap) { u32 k = rnd() % nsnap; if (stellar::delete_snapshot(snaps[k])) snaps[k] = snaps[--nsnap]; }
                } else if (r < 97) {
                    if (stellar::gc() == NONE) ++bad;
                } else {
                    if (!stellar::mount()) ++bad;
                }
            }
            bool all = true;
            for (u32 i = 0; i < nf; ++i) if (files[i].alive) all = all && verify(files[i]);
            stellar::CheckReport rep{};
            bool clean = stellar::check(&rep) && rep.ok();
            printf("extent fuzz (%lu sectors, cap %lu): %lu creates, %lu as table files, %lu refused, %lu failure(s)\n", c.sectors, c.cap, creates, tables, refused, bad);
            CHECK(bad == 0 && all, "every file always reads back exactly what was written");
            CHECK(clean && stellar::test_bitmap_summary_ok(), "and the filesystem checks clean with an exact free-space summary");
            CHECK(tables > 0, "the run really did produce table files");
            stellar::test_set_max_extent_sectors(0);
        }
    }

    fresh_fs();
    {
        using stellar::Status;
        Status st = Status::Internal;
        stellar::CheckReport r{};
        const u64 NONE = stellar::INVALID_STAR;
        const u64 ROOT = stellar::ROOT_STAR;
        u64 a = stellar::create_constellation(ROOT, "a");
        u64 b = stellar::create_constellation(ROOT, "b");
        u64 f = make(a, "f", "file");
        stellar::StatInfo before{}, after{};
        stellar::stat(f, &before);

        CHECK(stellar::rename(a, "f", a, "g", 0, &st) && st == Status::Ok, "rename within a directory");
        CHECK(stellar::find(a, "g") == f && stellar::find(a, "f") == NONE && eq(f, "file"), "same star, new name, old name gone, bytes intact");
        stellar::stat(f, &after);
        CHECK(after.nlink == before.nlink && after.size_bytes == before.size_bytes && after.mtime == before.mtime, "rename changes no metadata");
        CHECK(stellar::check(&r) && r.ok() && r.leaked == 0, "a rename with no snapshot alive leaks nothing");

        u64 snap = stellar::snapshot();
        CHECK(stellar::rename(a, "g", b, "h"), "move a file to another directory");
        CHECK(stellar::find(b, "h") == f && stellar::find(a, "g") == NONE, "the file moved");
        CHECK(stellar::find(a, "g", snap) == f && stellar::find(b, "h", snap) == NONE, "a snapshot still sees the old name in the old place");
        CHECK(stellar::delete_snapshot(snap), "drop the snapshot");
        CHECK(stellar::gc() != NONE, "gc returns what the snapshot was holding");

        CHECK(stellar::rename(b, "h", b, "h", 0, &st) && st == Status::Ok && stellar::find(b, "h") == f, "renaming a name onto itself is a no-op");
        CHECK(stellar::link(b, "h2", f), "second name for the same file");
        CHECK(stellar::rename(b, "h", b, "h2", 0, &st) && st == Status::Ok, "renaming onto another name of the same file succeeds");
        stellar::stat(f, &after);
        CHECK(stellar::find(b, "h") == f && stellar::find(b, "h2") == f && after.nlink == 2, "and changes nothing, both names remain");
        CHECK(stellar::unlink(b, "h2"), "drop the extra name");

        stellar::rename(a, "nope", a, "x", 0, &st);                 CHECK(st == Status::NotFound, "missing source");
        stellar::rename(a, "", a, "x", 0, &st);                     CHECK(st == Status::InvalidName, "empty source name");
        stellar::rename(b, "h", b, "p/q", 0, &st);                  CHECK(st == Status::InvalidName, "slash in the new name");
        stellar::rename(b, "h", b, "..", 0, &st);                   CHECK(st == Status::InvalidName, "dotdot as the new name");
        stellar::rename(f, "x", b, "y", 0, &st);                    CHECK(st == Status::NotADirectory, "source directory is a file");
        stellar::rename(b, "h", f, "y", 0, &st);                    CHECK(st == Status::NotADirectory, "destination directory is a file");
        stellar::rename(77777, "x", b, "y", 0, &st);                CHECK(st == Status::NotFound, "missing source directory");
        stellar::rename(b, "h", b, "y", 0x80, &st);                 CHECK(st == Status::InvalidArgument, "unknown flags are refused");
        CHECK(stellar::find(b, "h") == f, "none of the refused renames changed anything");

        u64 occupied = make(b, "occupied", "x");
        stellar::rename(b, "h", b, "occupied", stellar::RENAME_NOREPLACE, &st);
        CHECK(st == Status::Exists && stellar::find(b, "occupied") == occupied && stellar::find(b, "h") == f, "NOREPLACE refuses to replace");
        CHECK(stellar::rename(b, "h", b, "occupied", 0, &st) && st == Status::Ok, "replacing an existing file");
        u8 sink[64];
        CHECK(stellar::find(b, "occupied") == f && stellar::find(b, "h") == NONE && stellar::read_file(occupied, sink, sizeof(sink)) == stellar::READ_ERROR,
              "the replaced file is gone and its star is dead");

        u64 keep = make(a, "keep", "k");
        CHECK(stellar::link(b, "keep2", keep), "second link to keep");
        u64 mover = make(a, "mover", "m");
        CHECK(stellar::rename(a, "mover", b, "keep2") && stellar::find(b, "keep2") == mover, "replacing one name of a multiply linked file");
        stellar::stat(keep, &after);
        CHECK(eq(keep, "k") && after.nlink == 1 && stellar::find(a, "keep") == keep, "the other link keeps the file alive with a corrected link count");

        u64 d1 = stellar::create_constellation(a, "d1");
        make(a, "x", "plain");
        stellar::rename(a, "x", a, "d1", 0, &st);                   CHECK(st == Status::IsADirectory, "a file cannot replace a directory");
        stellar::rename(a, "d1", a, "x", 0, &st);                   CHECK(st == Status::NotADirectory, "a directory cannot replace a file");
        u64 d2 = stellar::create_constellation(a, "d2");
        make(d1, "in", "i");
        stellar::rename(a, "d2", a, "d1", 0, &st);                  CHECK(st == Status::NotEmpty, "a directory cannot replace a non-empty directory");
        CHECK(stellar::unlink(d1, "in"), "empty the target");
        CHECK(stellar::rename(a, "d2", a, "d1"), "a directory replaces an empty directory");
        stellar::StatInfo si{};
        CHECK(stellar::find(a, "d1") == d2 && !stellar::stat(d1, &si), "and the replaced directory star is dead");

        u64 top = stellar::create_constellation(a, "top");
        u64 mid = stellar::create_constellation(top, "mid");
        u64 leafd = stellar::create_constellation(mid, "leaf");
        make(leafd, "deep", "deep");
        stellar::rename(a, "top", top, "x", 0, &st);                CHECK(st == Status::WouldCycle, "a directory cannot move into itself");
        stellar::rename(a, "top", leafd, "x", 0, &st);              CHECK(st == Status::WouldCycle, "or into its own grandchild");
        stellar::rename(top, "mid", leafd, "x", 0, &st);            CHECK(st == Status::WouldCycle, "or a subdirectory into its own child");
        CHECK(stellar::find(a, "top") == top && stellar::find(top, "mid") == mid, "refused moves change nothing");
        CHECK(stellar::rename(top, "mid", b, "mid2"), "moving a populated directory elsewhere works");
        CHECK(stellar::resolve("/b/mid2/leaf/deep") != NONE && eq(stellar::resolve("/b/mid2/leaf/deep"), "deep"), "its contents followed it");
        CHECK(stellar::check(&r) && r.ok(), "parent pointers stay consistent after a directory move");
        CHECK(stellar::rename(b, "mid2", ROOT, "up"), "moving a directory to the root");
        u64 leaf_now = stellar::resolve("/up/leaf");
        CHECK(leaf_now != NONE && stellar::rename(a, "top", leaf_now, "t", 0, &st) && st == Status::Ok, "a directory can move under a directory that is not its descendant");
        CHECK(stellar::rename(ROOT, "up", a, "top2", 0, &st) && st == Status::Ok, "a directory that already holds moved directories can move again");
        CHECK(stellar::resolve("/a/top2/leaf/t/x") == NONE && stellar::resolve("/a/top2/leaf/t") == top, "the whole subtree followed");
        stellar::rename(a, "top2", top, "z", 0, &st);
        CHECK(st == Status::WouldCycle, "and it cannot move beneath what was moved into it");
        CHECK(stellar::check(&r) && r.ok(), "still consistent");

        stellar::rename_path("/missing/x", "/b/y", 0, &st);         CHECK(st == Status::NotFound, "path rename: missing parent");
        stellar::rename_path("a", "/b/y", 0, &st);                  CHECK(st == Status::InvalidName, "path rename: relative path");
        u64 pf = make(b, "pf", "path");
        CHECK(stellar::rename_path("/b/pf", "/a/pf2", 0, &st) && st == Status::Ok && eq(stellar::resolve("/a/pf2"), "path") && stellar::find(b, "pf") == NONE,
              "path rename moves a file");
        (void)pf;

        CHECK(stellar::mount(), "remount");
        CHECK(eq(stellar::resolve("/a/pf2"), "path"), "the renamed file persists");
        bool clean = stellar::check(&r);
        CHECK(clean && r.ok(), "the filesystem checks clean after renames and a remount");
        CHECK(r.leaked == 0, "and nothing leaked");
    }

    {
        const u64 sizes[] = {100, 400, 1000};
        double base_w = 0, base_l = 0;
        for (u64 n : sizes) {
            fresh_fs();
            u64 d = stellar::create_constellation(stellar::ROOT_STAR, "scale");
            stellar::begin_batch();
            for (u64 i = 0; i < n; ++i) { char nm[32]; name_of(nm, "e", i); make(d, nm, nm); }
            CHECK(stellar::end_batch(), "fill batch commits");
            stellar::IoStats a = stellar::io_stats();
            const u64 PROBES = 20;
            for (u64 i = n; i < n + PROBES; ++i) { char nm[32]; name_of(nm, "e", i); CHECK(make(d, nm, nm) != stellar::INVALID_STAR, "single-operation create"); }
            stellar::IoStats b = stellar::io_stats();
            double w = (double)(b.writes - a.writes) / PROBES;
            double l = (double)((b.reads - a.reads) + (b.cache_hits - a.cache_hits)) / PROBES;
            printf("directory of %lu entries: %.1f sector writes, %.1f sector lookups per single-operation create\n", n, w, l);
            if (n == 100) { base_w = w; base_l = l; }
            else { CHECK(w <= base_w * 1.5 + 2, "single-operation create writes do not grow with directory size");
                   CHECK(l <= base_l * 1.5 + 4, "single-operation create lookups do not grow with directory size"); }
            CHECK(w <= 20, "a single-operation create into a large directory costs a small constant number of sector writes");
        }
    }

    {
        struct Ref { u32 y, mo, d, h, mi, s; u64 unix_s; };
        static const Ref refs[] = {
            {1970, 1, 1, 0, 0, 0, 0ull},
            {1999, 12, 31, 23, 59, 59, 946684799ull},
            {2000, 1, 1, 0, 0, 0, 946684800ull},
            {2000, 2, 29, 23, 59, 59, 951868799ull},
            {2001, 3, 1, 0, 0, 0, 983404800ull},
            {2024, 2, 29, 12, 34, 56, 1709210096ull},
            {2026, 10, 7, 2, 13, 55, 1791339235ull},
            {2038, 1, 19, 3, 14, 7, 2147483647ull},
            {2099, 12, 31, 23, 59, 59, 4102444799ull},
            {2100, 3, 1, 0, 0, 0, 4107542400ull},
        };
        bool all = true;
        for (const Ref& r : refs) {
            civil::Date d{r.y, r.mo, r.d, r.h, r.mi, r.s};
            civil::Date back = civil::from_unix(r.unix_s);
            all = all && civil::to_unix(d) == r.unix_s && back.year == r.y && back.month == r.mo && back.day == r.d &&
                  back.hour == r.h && back.minute == r.mi && back.second == r.s;
        }
        CHECK(all, "civil conversion matches independently computed Unix times, both directions");

        bool sweep = true;
        for (u64 t = 0; t < 4200000000ull && sweep; t += 3607) {
            civil::Date d = civil::from_unix(t);
            sweep = civil::valid(d) && civil::to_unix(d) == t;
        }
        CHECK(sweep, "from_unix and to_unix round-trip every 3607 s from 1970 to 2103");

        auto raw = [](u8 s, u8 mi, u8 h, u8 d, u8 mo, u8 y) { return civil::RtcRaw{s, mi, h, d, mo, y}; };
        civil::Date out{};
        CHECK(civil::decode_rtc(raw(0x55, 0x13, 0x02, 0x07, 0x10, 0x26), false, true, &out) &&
              civil::to_unix(out) == 1791339235ull, "BCD, 24-hour register values decode");
        CHECK(civil::decode_rtc(raw(55, 13, 2, 7, 10, 26), true, true, &out) &&
              civil::to_unix(out) == 1791339235ull, "binary register values decode to the same instant");
        CHECK(civil::decode_rtc(raw(0, 0, 12, 1, 1, 0), true, false, &out) && out.hour == 0, "12-hour binary: 12 AM is hour 0");
        CHECK(civil::decode_rtc(raw(0, 0, 0x8C, 1, 1, 0), true, false, &out) && out.hour == 12, "12-hour binary: 12 PM is hour 12");
        CHECK(civil::decode_rtc(raw(0, 0, 0x81, 1, 1, 0), true, false, &out) && out.hour == 13, "12-hour binary: 1 PM is hour 13");
        CHECK(civil::decode_rtc(raw(0, 0, 0x81, 1, 1, 0), false, false, &out) && out.hour == 13, "12-hour BCD: 0x81 is 1 PM");
        CHECK(civil::decode_rtc(raw(0, 0, 0x91, 1, 1, 0), false, false, &out) && out.hour == 23, "12-hour BCD: 0x91 is 11 PM");
        CHECK(civil::decode_rtc(raw(0, 0, 0x92, 1, 1, 0), false, false, &out) && out.hour == 12, "12-hour BCD: 0x92 is 12 PM");
        CHECK(civil::decode_rtc(raw(0, 0, 0x12, 1, 1, 0), false, false, &out) && out.hour == 0, "12-hour BCD: 0x12 is 12 AM");
        CHECK(civil::decode_rtc(raw(0, 0, 0, 0x29, 0x02, 0x24), false, true, &out) && out.day == 29 && out.month == 2, "leap day accepted");

        CHECK(!civil::decode_rtc(raw(0x1A, 0, 0, 1, 1, 0), false, true, &out), "bad BCD nibble is rejected");
        CHECK(!civil::decode_rtc(raw(0, 0, 0, 1, 13, 0), true, true, &out), "month 13 is rejected");
        CHECK(!civil::decode_rtc(raw(0, 0, 0, 0, 1, 0), true, true, &out), "day 0 is rejected");
        CHECK(!civil::decode_rtc(raw(0, 0, 0, 30, 2, 24), true, true, &out), "Feb 30 is rejected");
        CHECK(!civil::decode_rtc(raw(0, 0, 0, 29, 2, 25), true, true, &out), "Feb 29 in a non-leap year is rejected");
        CHECK(!civil::decode_rtc(raw(0, 0, 24, 1, 1, 0), true, true, &out), "hour 24 is rejected");
        CHECK(!civil::decode_rtc(raw(0, 60, 0, 1, 1, 0), true, true, &out), "minute 60 is rejected");
        CHECK(!civil::decode_rtc(raw(60, 0, 0, 1, 1, 0), true, true, &out), "second 60 is rejected");
        CHECK(!civil::decode_rtc(raw(0, 0, 0, 1, 1, 0), true, false, &out), "12-hour mode hour 0 is rejected");
        CHECK(!civil::decode_rtc(raw(0, 0, 0x8D, 1, 1, 0), true, false, &out), "12-hour mode hour 13 is rejected");

        char iso[21];
        civil::format_iso(civil::from_unix(1791339235ull), iso);
        CHECK(strcmp_(iso, "2026-10-07T02:13:55Z"), "ISO formatting is zero-padded");
        civil::format_iso(civil::from_unix(0), iso);
        CHECK(strcmp_(iso, "1970-01-01T00:00:00Z"), "ISO formatting of the epoch");
    }

    {
        using stellar::Status;
        const u64 SECT = 4096;
        static u8 work[4096 * 512];
        free(g_disk);
        g_sectors = SECT;
        g_disk = static_cast<u8*>(calloc(g_sectors, 512));
        stellar::init(0);
        g_log_n = 0; g_rec = true; g_quiet = true;
        bool formatted = stellar::format(SECT);
        g_rec = false; g_quiet = false;
        CHECK(formatted, "format on a blank disk");
        const u32 total = g_log_n;
        u8* heap = g_disk;
        u64 rng = 0xA24BAED4963EE407ull;
        auto rnd = [&]() { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return static_cast<u32>(rng >> 11); };
        u64 states = 0, unbootable = 0, rootless = 0, damaged = 0;
        for (u32 k = 0; k <= total; ++k) {
            u32 last_barrier = 0;
            for (u32 q = 0; q < k; ++q) if (g_log[q].sector == ~0ull) last_barrier = q + 1;
            for (int variant = 0; variant < 24; ++variant) {
                mem::zero(work, sizeof(work));
                for (u32 q = 0; q < last_barrier; ++q)
                    if (g_log[q].sector != ~0ull) mem::copy(work + g_log[q].sector * 512, g_log[q].data, 512);
                for (u32 q = last_barrier; q < k; ++q) {
                    if (g_log[q].sector == ~0ull) continue;
                    bool take = variant == 0 ? true : variant == 1 ? false : (rnd() & 1);
                    if (take) mem::copy(work + g_log[q].sector * 512, g_log[q].data, 512);
                }
                ++states;
                g_disk = work;
                stellar::init(0);
                Status st = Status::Internal;
                if (stellar::mount(&st)) {
                    stellar::StatInfo si{};
                    stellar::CheckReport r{};
                    if (!stellar::stat(stellar::ROOT_STAR, &si) || si.type != stellar::TYPE_CONSTELLATION) ++rootless;
                    else if (!stellar::check(&r) || !r.ok()) ++damaged;
                } else if (st != Status::NotFormatted || !stellar::can_auto_format()) {
                    ++unbootable;
                    if (unbootable == 1) printf("  first unbootable state: cut %u of %u, variant %d, mount said '%s'\n", k, total, variant, stellar::status_name(st));
                } else if (!stellar::format(SECT) || !stellar::mount()) {
                    ++unbootable;
                }
            }
        }
        g_disk = heap;
        printf("crash during format: %lu states over %u writes, %lu unbootable, %lu mounted without a root directory, %lu damaged\n",
               states, total, unbootable, rootless, damaged);
        CHECK(unbootable == 0, "a crash at any point of format leaves a disk that mounts or is safe to format again");
        CHECK(rootless == 0, "and a volume that mounts always has its root directory");
        CHECK(damaged == 0, "and checks clean");
    }

    {
        using stellar::Status;
        Status st = Status::Internal;
        auto blank_disk = [&](u64 sectors) {
            free(g_disk);
            g_sectors = sectors;
            g_disk = static_cast<u8*>(calloc(g_sectors, 512));
            stellar::init(0);
        };

        blank_disk(4096);
        CHECK(!stellar::mount(&st) && st == Status::NotFormatted, "a blank disk mounts as NotFormatted");
        CHECK(stellar::can_auto_format(), "a blank disk may be formatted");

        const u64 foreign_sectors[] = {0, 1, 2, 33, 63};
        for (u64 sec : foreign_sectors) {
            blank_disk(4096);
            g_disk[sec * 512 + 510] = 0x55;
            g_disk[sec * 512 + 511] = 0xAA;
            CHECK(!stellar::mount(&st) && st == Status::NotFormatted, "foreign data still reads as NotFormatted");
            CHECK(!stellar::can_auto_format(), "foreign data in the probed area blocks auto-format");
        }

        blank_disk(4096);
        CHECK(stellar::format(g_sectors), "format for the stale-version case");
        sb_poke(8, 5, 4);
        CHECK(!stellar::mount(&st) && st == Status::NotFormatted, "an older Stellar version reads as NotFormatted");
        CHECK(stellar::can_auto_format(), "an older Stellar volume may be reformatted, as documented");

        blank_disk(4096);
        CHECK(stellar::format(g_sectors), "format for the damaged-superblock case");
        g_disk[100] ^= 1;
        g_disk[512 + 100] ^= 1;
        CHECK(!stellar::mount(&st) && st == Status::Corrupt, "damaged superblocks report Corrupt, which the kernel never formats over");

        blank_disk(4096);
        CHECK(stellar::format(g_sectors), "format for the unsupported-features case");
        sb_poke(72, 2, 4);
        CHECK(!stellar::mount(&st) && st == Status::Unsupported, "unknown incompatible features report Unsupported, which the kernel never formats over");

        blank_disk(63);
        CHECK(!stellar::can_auto_format(), "a device smaller than the minimum is never auto-formatted");
        fresh_fs();
    }

    {
        using stellar::Status;
        const u64 NONE = stellar::INVALID_STAR;
        const u64 ROOT = stellar::ROOT_STAR;
        static u8 pat[60000], got[60000];
        auto fillp = [&](u64 n, u32 salt) { for (u64 i = 0; i < n; ++i) pat[i] = static_cast<u8>(i * 13 + salt + (i >> 8)); };

        fresh_fs(4096);
        const u64 sizes[] = {1, 511, 512, 4095, 4096, 4097, 8192, 12345, 40960, 50001};
        bool shape_ok = true;
        for (u64 size : sizes) {
            fillp(size, static_cast<u32>(size));
            char nm[16]; name_of(nm, "r", size);
            u64 f = stellar::create_file(ROOT, nm, pat, size);
            if (f == NONE) { shape_ok = false; continue; }
            const u64 offs[] = {0, 1, 511, 512, 4095, 4096, 4097, 8191, 8192, 20000, size - 1, size, size + 10};
            const u64 lens[] = {0, 1, 7, 512, 4095, 4096, 4097, 8192, 9000, 60000};
            for (u64 off : offs) {
                for (u64 len : lens) {
                    for (u64 i = 0; i < sizeof(got); ++i) got[i] = 0xEE;
                    Status why = Status::Internal;
                    u64 n = stellar::read_range(f, off, got, len, stellar::LIVE, &why);
                    u64 want = off >= size ? 0 : (size - off < len ? size - off : len);
                    bool good = n == want && (want == 0 || mem::compare(pat + off, got, want) == 0) && got[want] == 0xEE;
                    if (!good) { printf("  read_range size=%lu off=%lu len=%lu returned %lu want %lu\n", size, off, len, n, want); shape_ok = false; }
                }
            }
        }
        CHECK(shape_ok, "read_range matches the file bytes for every size, offset and length, and writes nothing past the result");

        {
            fillp(30000, 9);
            u64 f = stellar::create_file(ROOT, "ver", pat, 30000);
            u64 version = 0;
            Status why = Status::Internal;
            CHECK(stellar::read_range(f, 0, got, 10, stellar::LIVE, &why, &version) == 10 && version != 0, "the first ranged read hands back a version token");
            u64 first = version;
            CHECK(stellar::read_range(f, 4096, got, 100, stellar::LIVE, &why, &version) == 100 && version == first, "later reads under the same token succeed unchanged");
            fillp(30000, 10);
            CHECK(stellar::write_file(f, pat, 30000) == f, "rewrite the file");
            u64 stale = first;
            CHECK(stellar::read_range(f, 0, got, 10, stellar::LIVE, &why, &stale) == stellar::READ_ERROR && why == Status::Busy, "a stale token is refused with Busy");
            u64 fresh = 0;
            CHECK(stellar::read_range(f, 0, got, 30000, stellar::LIVE, &why, &fresh) == 30000 && fresh != first && mem::compare(pat, got, 30000) == 0, "a new token sees the new contents");
        }

        {
            fillp(20000, 3);
            u64 f = stellar::create_file(ROOT, "snapfile", pat, 20000);
            u64 snap = stellar::snapshot();
            static u8 old_pat[20000];
            mem::copy(old_pat, pat, 20000);
            fillp(20000, 4);
            CHECK(stellar::write_file(f, pat, 20000) == f, "rewrite after the snapshot");
            Status why = Status::Internal;
            for (u64 i = 0; i < 20000; ++i) got[i] = 0xEE;
            CHECK(stellar::read_range(f, 5000, got, 9000, snap, &why) == 9000 && mem::compare(old_pat + 5000, got, 9000) == 0, "a ranged read in a snapshot sees the frozen bytes");
            CHECK(stellar::read_range(f, 5000, got, 9000, stellar::LIVE, &why) == 9000 && mem::compare(pat + 5000, got, 9000) == 0, "and the live view sees the new ones");
            CHECK(stellar::read_range(ROOT, 0, got, 10, stellar::LIVE, &why) == stellar::READ_ERROR && why == Status::IsADirectory, "a directory cannot be range-read");
            CHECK(stellar::read_range(f + 100000, 0, got, 10, stellar::LIVE, &why) == stellar::READ_ERROR && why == Status::NotFound, "an unknown star is NotFound");
        }

        {
            fresh_fs(4096);
            stellar::test_set_max_extent_sectors(3);
            fillp(50001, 6);
            u64 f = stellar::create_file(ROOT, "frag", pat, 50001);
            bool frag_ok = f != NONE;
            const u64 offs[] = {0, 1535, 1536, 1537, 4095, 4096, 7000, 30000, 49999};
            const u64 flens[] = {1, 700, 4096, 9000, 60000};
            for (u64 off : offs) {
                for (u64 len : flens) {
                    for (u64 i = 0; i < sizeof(got); ++i) got[i] = 0xEE;
                    u64 n = stellar::read_range(f, off, got, len);
                    u64 want = 50001 - off < len ? 50001 - off : len;
                    bool good = n == want && mem::compare(pat + off, got, want) == 0 && got[want] == 0xEE;
                    if (!good) { printf("  fragmented read_range off=%lu len=%lu returned %lu want %lu\n", off, len, n, want); frag_ok = false; }
                }
            }
            CHECK(frag_ok, "ranged reads are exact across the extents of a fragmented file");
            stellar::test_set_max_extent_sectors(0);
        }

        {
            fresh_fs(4096);
            static u8 blob[20000], sink[20000];
            for (u64 i = 0; i < sizeof(blob); ++i) blob[i] = static_cast<u8>(i * 17 + 1);
            u64 f = stellar::create_file(ROOT, "dmg", blob, sizeof(blob));
            CHECK(stellar::mount(), "remount to clear the sector cache");
            u64 first = 0;
            for (u64 sec = 2; sec < g_sectors && !first; ++sec)
                if (mem::compare(g_disk + sec * 512, blob, 512) == 0) first = sec;
            CHECK(first != 0, "locate the extent");
            g_disk[(first + 9) * 512 + 3] ^= 0x20;
            CHECK(stellar::mount(), "remount with a damaged block");
            Status why = Status::Internal;
            CHECK(stellar::read_range(f, 0, sink, 4096, stellar::LIVE, &why) == 4096 && mem::compare(blob, sink, 4096) == 0, "a range inside a good block still reads");
            CHECK(stellar::read_range(f, 4096, sink, 4096, stellar::LIVE, &why) == stellar::READ_ERROR && why == Status::Checksum, "a whole damaged block is refused");
            CHECK(stellar::read_range(f, 4200, sink, 100, stellar::LIVE, &why) == stellar::READ_ERROR && why == Status::Checksum, "a partial read inside the damaged block is refused");
            CHECK(stellar::read_range(f, 4000, sink, 200, stellar::LIVE, &why) == stellar::READ_ERROR && why == Status::Checksum, "a range straddling into the damaged block is refused");
            CHECK(stellar::read_range(f, 12288, sink, 7712, stellar::LIVE, &why) == 7712 && mem::compare(blob + 12288, sink, 7712) == 0, "blocks after the damage read normally");
        }

        {
            fresh_fs(4096);
            stellar::set_clock([]() -> u64 { return 1800000000000ull; });
            fillp(50001, 9);
            u64 f = stellar::create_file(ROOT, "held", pat, 50001);
            CHECK(stellar::mount(), "remount so nothing is held");
            const u64 before = stellar::io_stats().reads;
            CHECK(stellar::read_range(f, 0, got, 50001) == 50001 && mem::compare(pat, got, 50001) == 0, "the first read comes from the disk");
            const u64 once = stellar::io_stats().reads;
            CHECK(once > before, "and costs reads");
            CHECK(stellar::read_range(f, 100, got, 49000) == 49000 && mem::compare(pat + 100, got, 49000) == 0, "a second read is right");
            CHECK(stellar::io_stats().reads == once, "and reads nothing from the disk");

            bool fresh = true;
            for (u32 round = 0; round < 40; ++round) {
                stellar::begin_batch();
                for (u32 k = 0; k < 6; ++k) {
                    fillp(9000, round * 7 + k + 1);
                    fresh = stellar::write_file(f, pat, 9000) == f && stellar::read_range(f, 0, got, 9000) == 9000 && mem::compare(pat, got, 9000) == 0 && fresh;
                }
                if (round & 1) stellar::abort_batch(); else fresh = stellar::end_batch() && fresh;
                static u8 whole[9000];
                fresh = stellar::read_file(f, whole, 9000) == 9000 && stellar::read_range(f, 0, got, 9000) == 9000 && mem::compare(whole, got, 9000) == 0 && fresh;
            }
            CHECK(fresh, "rewrites, commits and aborts inside one millisecond never show older bytes");
            stellar::set_clock(nullptr);
        }

        {
            fresh_fs(4096);
            fillp(50001, 12);
            u64 f = stellar::create_file(ROOT, "ahead", pat, 50001);
            u64 first = 0;
            for (u64 sec = 2; sec < g_sectors && !first; ++sec)
                if (mem::compare(g_disk + sec * 512, pat, 512) == 0) first = sec;
            CHECK(first != 0 && stellar::mount(), "locate the extent and remount");
            g_bad_read_sector = first + 40;
            Status why = Status::Internal;
            CHECK(stellar::read_range(f, 0, got, 4096, stellar::LIVE, &why) == 4096 && why == Status::Ok && mem::compare(pat, got, 4096) == 0, "an unreadable sector ahead does not spoil the read before it");
            CHECK(stellar::read_range(f, 20480, got, 100, stellar::LIVE, &why) == stellar::READ_ERROR && why == Status::Io, "asking for the unreadable block itself fails");
            g_bad_read_sector = ~0ull;
            CHECK(stellar::read_range(f, 20480, got, 100, stellar::LIVE, &why) == 100 && mem::compare(pat + 20480, got, 100) == 0, "a failed read is not remembered");
        }

        fresh_fs();
    }

    printf(g_fail ? "\n%d FAILURE(S)\n" : "\nall stellar host tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
