#include <cosmos/types.hpp>
#include <cosmos/blockdev.hpp>
#include <cosmos/pmm.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/mutex.hpp>
#include <cosmos/stellar.hpp>
#include <cosmos/civil.hpp>

extern "C" {
int printf(const char*, ...);
int vdprintf(int, const char*, __builtin_va_list);
int dprintf(int, const char*, ...);
int puts(const char*);
int putchar(int);
int open(const char*, int, ...);
int close(int);
long pread(int, void*, unsigned long, long);
long pwrite(int, const void*, unsigned long, long);
long lseek(int, long, int);
int ftruncate(int, long);
int fsync(int);
int clock_gettime(int, long*);
int strcmp(const char*, const char*);
void free(void*);
void* aligned_alloc(unsigned long, unsigned long);
void exit(int);
}

static int g_fd = -1;
static u64 g_sectors = 0;

namespace blockdev {
bool read_sector(u64 s, void* b) { return s < g_sectors && pread(g_fd, b, 512, static_cast<long>(s * 512)) == 512; }
bool write_sector(u64 s, const void* b) { return s < g_sectors && pwrite(g_fd, b, 512, static_cast<long>(s * 512)) == 512; }
bool read_sectors(u64 s, u64 n, void* b) { return s + n <= g_sectors && pread(g_fd, b, n * 512, static_cast<long>(s * 512)) == static_cast<long>(n * 512); }
bool write_sectors(u64 s, u64 n, const void* b) { return s + n <= g_sectors && pwrite(g_fd, b, n * 512, static_cast<long>(s * 512)) == static_cast<long>(n * 512); }
u64 capacity_sectors() { return g_sectors; }
bool flush() { return fsync(g_fd) == 0; }
}
namespace universe {
u64 alloc(int order) { return reinterpret_cast<u64>(aligned_alloc(4096, PAGE_SIZE << order)); }
void free(u64 at, int) { __builtin_free(reinterpret_cast<void*>(at)); }
u64 total_bytes() { return 64ull << 20; }
}
namespace serial {
void printf(const char* fmt, ...) { __builtin_va_list ap; __builtin_va_start(ap, fmt); vdprintf(2, fmt, ap); __builtin_va_end(ap); }
void writeln(const char* s) { dprintf(2, "%s\n", s); }
}
namespace orbital {
void yield() {}
void mutex_wait(const u64*, u64) {}
void mutex_wake(const u64*) {}
u64 self_token() { return 1; }
}

static u64 parse_u64(const char* s) { u64 v = 0; while (*s >= '0' && *s <= '9') v = v * 10 + static_cast<u64>(*s++ - '0'); return v; }

static void ls_cb(const char* name, u64 star, u32 type, void* ctx) {
    u64 depth = *static_cast<u64*>(ctx);
    stellar::StatInfo si{};
    stellar::stat(star, &si);
    for (u64 i = 0; i < depth; ++i) printf("  ");
    if (type == stellar::TYPE_CONSTELLATION) printf("%s/  (star %llu", name, star);
    else printf("%s  (star %llu, %llu bytes, %u link(s)", name, star, si.size_bytes, si.nlink);
    if (si.extents > 1) printf(", %u extents", si.extents);
    if (si.mtime) {
        char iso[21];
        civil::format_iso(civil::from_unix(si.mtime / 1000), iso);
        printf(", mtime %s", iso);
    }
    printf(")\n");
    if (type == stellar::TYPE_CONSTELLATION) { u64 d = depth + 1; stellar::list(star, &ls_cb, &d); }
}

static u64 host_clock() {
    long now[2] = { 0, 0 };
    clock_gettime(0, now);
    return static_cast<u64>(now[0]) * 1000 + static_cast<u64>(now[1]) / 1000000;
}

static int complain(const char* what, stellar::Status st) {
    printf("%s: %s\n", what, stellar::status_name(st));
    return 1;
}

static int make_directory(const char* path) {
    stellar::Status st = stellar::Status::Ok;
    char leaf[stellar::NAME_MAX_LEN + 1];
    u64 parent = stellar::resolve_parent(path, leaf, sizeof(leaf), stellar::LIVE, &st);
    if (parent == stellar::INVALID_STAR || stellar::create_constellation(parent, leaf, &st) == stellar::INVALID_STAR) return complain(path, st);
    return 0;
}

static int put_file(const char* path, const char* local) {
    int fd = open(local, 0);
    if (fd < 0) { printf("cannot open %s\n", local); return 2; }
    long size = lseek(fd, 0, 2);
    u8* data = size < 0 ? nullptr : static_cast<u8*>(aligned_alloc(4096, (static_cast<u64>(size) + 8192) & ~4095ull));
    if (!data) { printf("cannot read %s\n", local); close(fd); return 2; }
    for (long have = 0; have < size;) {
        long n = pread(fd, data + have, static_cast<unsigned long>(size - have), have);
        if (n <= 0) { printf("cannot read %s\n", local); close(fd); return 2; }
        have += n;
    }
    close(fd);
    stellar::Status st = stellar::Status::Ok;
    char leaf[stellar::NAME_MAX_LEN + 1];
    u64 parent = stellar::resolve_parent(path, leaf, sizeof(leaf), stellar::LIVE, &st);
    if (parent == stellar::INVALID_STAR) { free(data); return complain(path, st); }
    u64 star = stellar::find(parent, leaf, stellar::LIVE, &st);
    u64 made = star == stellar::INVALID_STAR ? stellar::create_file(parent, leaf, data, static_cast<u64>(size), &st)
                                             : stellar::write_file(star, data, static_cast<u64>(size), &st);
    free(data);
    if (made == stellar::INVALID_STAR) return complain(path, st);
    return 0;
}

static int load_list(const char* list) {
    int fd = open(list, 0);
    if (fd < 0) { printf("cannot open %s\n", list); return 2; }
    static char line[8192];
    u32 n = 0;
    u64 files = 0;
    char c = 0;
    bool more = true;
    for (long at = 0; more; ++at) {
        more = pread(fd, &c, 1, at) == 1;
        if (more && c != '\n') {
            if (n + 1 == sizeof(line)) { printf("a line of %s is too long\n", list); close(fd); return 2; }
            line[n++] = c;
            continue;
        }
        line[n] = 0;
        if (!n) continue;
        n = 0;
        char* local = line;
        while (*local && *local != '\t') ++local;
        if (!*local) { printf("%s: each line is a path on the image, a tab and a local file\n", line); close(fd); return 2; }
        *local++ = 0;
        for (char* p = line + 1; *p; ++p) {
            if (*p != '/') continue;
            *p = 0;
            stellar::Status st = stellar::Status::Ok;
            if (stellar::resolve(line, stellar::LIVE, &st) == stellar::INVALID_STAR && make_directory(line)) { close(fd); return 1; }
            *p = '/';
        }
        if (int rc = put_file(line, local)) { close(fd); return rc; }
        ++files;
    }
    close(fd);
    printf("loaded %llu file(s)\n", files);
    return 0;
}

static int usage() {
    printf("usage: stellarfs mkfs <image> [sectors]\n       stellarfs fsck <image> [--repair]\n       stellarfs ls <image>\n       stellarfs cat <image> <path>\n       stellarfs mkdir <image> <path>\n       stellarfs put <image> <path> <local file>\n       stellarfs load <image> <list of: path TAB local file>\n");
    return 2;
}

int main(int argc, char** argv) {
    if (argc < 3) return usage();
    const char* cmd = argv[1];
    const char* img = argv[2];
    bool mk = strcmp(cmd, "mkfs") == 0;
    g_fd = open(img, mk ? (2 | 0100) : 2, 0644);
    if (g_fd < 0) { printf("cannot open %s\n", img); return 2; }
    long size = lseek(g_fd, 0, 2);
    if (mk && argc > 3 && parse_u64(argv[3]) * 512 > static_cast<u64>(size)) { ftruncate(g_fd, static_cast<long>(parse_u64(argv[3]) * 512)); size = lseek(g_fd, 0, 2); }
    g_sectors = static_cast<u64>(size) / 512;
    stellar::init(0);
    stellar::set_clock(&host_clock);
    if (mk) {
        if (g_sectors < 64) { printf("image too small (need at least 64 sectors)\n"); return 2; }
        stellar::Status st;
        if (!stellar::format(g_sectors, &st)) { printf("format failed: %s\n", stellar::status_name(st)); return 1; }
        printf("formatted %s: %llu sectors\n", img, g_sectors);
        return 0;
    }
    stellar::Status st;
    if (!stellar::mount(&st)) { printf("mount failed: %s\n", stellar::status_name(st)); return 1; }
    if (strcmp(cmd, "fsck") == 0) {
        bool repair = argc > 3 && strcmp(argv[3], "--repair") == 0;
        stellar::CheckReport r{};
        bool ok = stellar::check(&r, true, &st);
        printf("fsck: %llu node(s), %llu dir(s), %llu file(s), %llu entr%s, %llu snapshot(s)\n", r.nodes, r.dirs, r.files, r.entries, r.entries == 1 ? "y" : "ies", r.snapshots);
        printf("      bad checksums %llu, bad files %llu, referenced-but-free %llu, bad links %llu, bad structure %llu, leaked sectors %llu\n",
               r.bad_crc, r.bad_files, r.unmarked, r.bad_links, r.bad_structure, r.leaked);
        if (repair && r.leaked) {
            u64 freed = stellar::gc();
            printf("      repair: gc reclaimed %llu leaked sector(s)\n", freed);
            ok = stellar::check(&r, true) && ok;
        }
        printf(ok ? "fsck: clean\n" : "fsck: DAMAGED (%s)\n", stellar::status_name(st));
        return ok ? 0 : 1;
    }
    if (strcmp(cmd, "mkdir") == 0 && argc > 3) return make_directory(argv[3]);
    if (strcmp(cmd, "put") == 0 && argc > 4) return put_file(argv[3], argv[4]);
    if (strcmp(cmd, "load") == 0 && argc > 3) return load_list(argv[3]);
    if (strcmp(cmd, "ls") == 0) { u64 d = 0; stellar::list(stellar::ROOT_STAR, &ls_cb, &d); return 0; }
    if (strcmp(cmd, "cat") == 0 && argc > 3) {
        u64 star = stellar::resolve(argv[3], stellar::LIVE, &st);
        if (star == stellar::INVALID_STAR) { printf("%s: %s\n", argv[3], stellar::status_name(st)); return 1; }
        stellar::StatInfo info{};
        if (!stellar::stat(star, &info, stellar::LIVE, &st)) { printf("%s: %s\n", argv[3], stellar::status_name(st)); return 1; }
        u8* buf = static_cast<u8*>(aligned_alloc(4096, (info.size_bytes + 8192) & ~4095ull));
        if (!buf) { printf("%s: too large to read\n", argv[3]); return 1; }
        u64 n = stellar::read_file(star, buf, info.size_bytes, stellar::LIVE, &st);
        if (n == stellar::READ_ERROR) { printf("%s: %s\n", argv[3], stellar::status_name(st)); return 1; }
        for (u64 i = 0; i < n; ++i) putchar(buf[i]);
        return 0;
    }
    return usage();
}
