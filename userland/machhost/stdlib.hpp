#pragma once
#include "stdio.hpp"
#include "threads.hpp"

namespace mach {

using Compare = i32 (*)(const void*, const void*);
using CompareWith = i32 (*)(void*, const void*, const void*);

inline void swap_items(u8* a, u8* b, u64 size) {
    u8 part[64];
    while (size) {
        u64 n = least<u64>(size, sizeof(part));
        memcpy(part, a, n);
        memcpy(a, b, n);
        memcpy(b, part, n);
        a += n;
        b += n;
        size -= n;
    }
}

template <class F>
void sift(u8* base, u64 at, u64 count, u64 size, F&& below) {
    for (;;) {
        u64 child = at * 2 + 1;
        if (child >= count) return;
        if (child + 1 < count && below(base + child * size, base + (child + 1) * size)) ++child;
        if (!below(base + at * size, base + child * size)) return;
        swap_items(base + at * size, base + child * size, size);
        at = child;
    }
}

template <class F>
void sort_items(u8* base, u64 count, u64 size, u32 depth, F&& below) {
    while (count > 12) {
        if (depth-- == 0) {
            for (u64 i = count / 2; i-- > 0;) sift(base, i, count, size, below);
            for (u64 i = count; i-- > 1;) {
                swap_items(base, base + i * size, size);
                sift(base, 0, i, size, below);
            }
            return;
        }
        u8 *a = base, *b = base + count / 2 * size, *c = base + (count - 1) * size;
        if (below(b, a)) swap_items(a, b, size);
        if (below(c, b)) {
            swap_items(b, c, size);
            if (below(b, a)) swap_items(a, b, size);
        }
        swap_items(base, b, size);
        u64 i = 0, k = count;
        for (;;) {
            do ++i;
            while (i < count && below(base + i * size, base));
            do --k;
            while (below(base, base + k * size));
            if (i >= k) break;
            swap_items(base + i * size, base + k * size, size);
        }
        swap_items(base, base + k * size, size);
        u64 right = count - k - 1;
        if (k < right) {
            sort_items(base, k, size, depth, below);
            base += (k + 1) * size;
            count = right;
        } else {
            sort_items(base + (k + 1) * size, right, size, depth, below);
            count = k;
        }
    }
    for (u64 i = 1; i < count; ++i)
        for (u64 k = i; k > 0 && below(base + k * size, base + (k - 1) * size); --k) swap_items(base + k * size, base + (k - 1) * size, size);
}

inline u32 sort_depth(u64 count) { return count ? 2 * static_cast<u32>(64 - __builtin_clzll(count)) : 0; }

inline void qsort(void* base, u64 count, u64 size, Compare order) {
    if (size) sort_items(static_cast<u8*>(base), count, size, sort_depth(count), [&](const u8* a, const u8* b) { return order(a, b) < 0; });
}
inline void qsort_r(void* base, u64 count, u64 size, void* with, CompareWith order) {
    if (size) sort_items(static_cast<u8*>(base), count, size, sort_depth(count), [&](const u8* a, const u8* b) { return order(with, a, b) < 0; });
}
inline i32 heapsort(void* base, u64 count, u64 size, Compare order) {
    if (!size) return static_cast<i32>(fail(EINVAL));
    sort_items(static_cast<u8*>(base), count, size, 0, [&](const u8* a, const u8* b) { return order(a, b) < 0; });
    return 0;
}
inline i32 mergesort(void* raw, u64 count, u64 size, Compare order) {
    if (size < 8) return static_cast<i32>(fail(EINVAL));
    u8* base = static_cast<u8*>(raw);
    u8* spare = static_cast<u8*>(malloc(count * size));
    if (!spare) return -1;
    u8 *from = base, *to = spare;
    for (u64 run = 1; run < count; run *= 2) {
        for (u64 at = 0; at < count; at += 2 * run) {
            u64 a = at, middle = least(at + run, count), b = middle, end = least(at + 2 * run, count);
            for (u64 k = at; k < end; ++k) {
                bool left = a < middle && (b >= end || order(from + a * size, from + b * size) <= 0);
                memcpy(to + k * size, from + (left ? a++ : b++) * size, size);
            }
        }
        u8* t = from;
        from = to;
        to = t;
    }
    if (from != base) memcpy(base, from, count * size);
    free(spare);
    return 0;
}
inline void* bsearch(const void* key, const void* base, u64 count, u64 size, Compare order) {
    const u8* at = static_cast<const u8*>(base);
    while (count) {
        const u8* middle = at + count / 2 * size;
        i32 r = order(key, middle);
        if (r == 0) return const_cast<u8*>(middle);
        if (r > 0) {
            at = middle + size;
            count = (count - 1) / 2;
        } else {
            count /= 2;
        }
    }
    return nullptr;
}

struct Node {
    const void* key;
    Node* left;
    Node* right;
};
inline void* tfind(const void* key, Node* const* root, Compare order) {
    if (!root) return nullptr;
    for (Node* n = *root; n;) {
        i32 r = order(key, n->key);
        if (r == 0) return n;
        n = r < 0 ? n->left : n->right;
    }
    return nullptr;
}
inline void* tsearch(const void* key, Node** root, Compare order) {
    if (!root) return nullptr;
    while (*root) {
        i32 r = order(key, (*root)->key);
        if (r == 0) return *root;
        root = r < 0 ? &(*root)->left : &(*root)->right;
    }
    Node* n = static_cast<Node*>(malloc(sizeof(Node)));
    if (n) *(*root = n) = { key, nullptr, nullptr };
    return n;
}
inline void* tdelete(const void* key, Node** root, Compare order) {
    if (!root || !*root) return nullptr;
    Node* parent = *root;
    for (i32 r; (r = order(key, (*root)->key)) != 0;) {
        parent = *root;
        root = r < 0 ? &(*root)->left : &(*root)->right;
        if (!*root) return nullptr;
    }
    Node* gone = *root;
    if (!gone->left) {
        *root = gone->right;
    } else if (!gone->right) {
        *root = gone->left;
    } else {
        Node** at = &gone->right;
        while ((*at)->left) at = &(*at)->left;
        Node* next = *at;
        *at = next->right;
        next->left = gone->left;
        next->right = gone->right;
        *root = next;
    }
    free(gone);
    return parent;
}
inline void twalk_from(const Node* n, void (*visit)(const void*, i32, i32), i32 level) {
    if (!n->left && !n->right) return visit(n, 3, level);
    visit(n, 0, level);
    if (n->left) twalk_from(n->left, visit, level + 1);
    visit(n, 1, level);
    if (n->right) twalk_from(n->right, visit, level + 1);
    visit(n, 2, level);
}
inline void twalk(const Node* root, void (*visit)(const void*, i32, i32)) {
    if (root && visit) twalk_from(root, visit, 0);
}

struct Ending {
    void (*run)(void*);
    void* argument;
    const void* image;
};
struct EndingBlock {
    EndingBlock* next;
    u32 used;
    Ending item[62];
};
inline constinit EndingBlock g_first_endings{};
inline constinit EndingBlock* g_endings = &g_first_endings;
inline constinit Lock g_endings_lock{};
inline constinit volatile u32 g_exiting = 0;

inline i32 cxa_atexit(void (*run)(void*), void* argument, const void* image) {
    Guard guard(g_endings_lock);
    if (g_endings->used == 62) {
        EndingBlock* b = static_cast<EndingBlock*>(malloc(sizeof(EndingBlock)));
        if (!b) return -1;
        b->next = g_endings;
        b->used = 0;
        g_endings = b;
    }
    g_endings->item[g_endings->used++] = { run, argument, image };
    return 0;
}
inline void run_plain(void* f) { reinterpret_cast<void (*)()>(f)(); }
inline i32 atexit(void (*run)()) { return cxa_atexit(&run_plain, reinterpret_cast<void*>(run), nullptr); }
inline void cxa_finalize(const void* image) {
    g_endings_lock.take();
    bool again = true;
    while (again) {
        again = false;
        for (EndingBlock* b = g_endings; b && !again; b = b->next) {
            for (u32 i = b->used; i-- > 0;) {
                Ending e = b->item[i];
                if (!e.run || (image && e.image != image)) continue;
                b->item[i].run = nullptr;
                g_endings_lock.give();
                e.run(e.argument);
                g_endings_lock.take();
                again = true;
                break;
            }
        }
    }
    g_endings_lock.give();
}

inline constinit void (*g_run_terminators)() = nullptr;

[[noreturn]] inline void exit(i32 status) {
    if (__atomic_exchange_n(&g_exiting, 1u, __ATOMIC_ACQ_REL) && self()->exiting == false) {
        for (;;) lx::call(lx::PAUSE);
    }
    self()->exiting = false;
    end_locals(self());
    cxa_finalize(nullptr);
    if (g_run_terminators) g_run_terminators();
    flush_at_exit();
    quit(status);
}

inline constinit char** g_environ = nullptr;
inline constinit char** g_own_environ = nullptr;
inline constinit u64 g_environ_room = 0;
inline constinit Lock g_environ_lock{};
inline constinit const char* g_program_name = "";

inline char** find_variable(const char* name, u64 n) {
    if (!g_environ) return nullptr;
    for (char** e = g_environ; *e; ++e)
        if (strncmp(*e, name, n) == 0 && (*e)[n] == '=') return e;
    return nullptr;
}
inline char* getenv(const char* name) {
    Guard guard(g_environ_lock);
    u64 n = strlen(name);
    char** e = n && !strchr(name, '=') ? find_variable(name, n) : nullptr;
    return e ? *e + n + 1 : nullptr;
}
inline i32 place_variable(char* text, u64 n) {
    if (char** e = find_variable(text, n)) {
        *e = text;
        return 0;
    }
    u64 count = 0;
    while (g_environ && g_environ[count]) ++count;
    if (g_environ != g_own_environ || count + 2 > g_environ_room) {
        u64 room = count + 32;
        char** grown = static_cast<char**>(malloc(room * sizeof(char*)));
        if (!grown) return -1;
        memcpy(grown, g_environ, count * sizeof(char*));
        if (g_environ == g_own_environ) free(g_own_environ);
        g_environ = g_own_environ = grown;
        g_environ_room = room;
    }
    g_environ[count] = text;
    g_environ[count + 1] = nullptr;
    return 0;
}
inline i32 setenv(const char* name, const char* value, i32 replace) {
    if (!name || !*name || strchr(name, '=')) return static_cast<i32>(fail(EINVAL));
    Guard guard(g_environ_lock);
    u64 n = strlen(name), v = strlen(value);
    if (!replace && find_variable(name, n)) return 0;
    char* text = static_cast<char*>(malloc(n + v + 2));
    if (!text) return -1;
    memcpy(text, name, n);
    text[n] = '=';
    memcpy(text + n + 1, value, v + 1);
    return place_variable(text, n);
}
inline i32 putenv(char* text) {
    const char* at = strchr(text, '=');
    if (!at || at == text) return static_cast<i32>(fail(EINVAL));
    Guard guard(g_environ_lock);
    return place_variable(text, static_cast<u64>(at - text));
}
inline i32 unsetenv(const char* name) {
    if (!name || !*name || strchr(name, '=')) return static_cast<i32>(fail(EINVAL));
    Guard guard(g_environ_lock);
    while (char** e = find_variable(name, strlen(name)))
        do e[0] = e[1];
        while (*e++);
    return 0;
}

inline void arc4random_buf(void* to, u64 n) {
    if (random_bytes(to, n) != 0) abort();
}
inline u32 arc4random() {
    u32 v;
    arc4random_buf(&v, 4);
    return v;
}
inline u32 arc4random_uniform(u32 limit) {
    if (limit < 2) return 0;
    u32 least_value = (0 - limit) % limit, v;
    do v = arc4random();
    while (v < least_value);
    return v % limit;
}
inline i32 getentropy(void* to, u64 n) {
    if (n > 256) return static_cast<i32>(fail(EIO));
    return random_bytes(to, n) == 0 ? 0 : static_cast<i32>(fail(EIO));
}

constexpr i64 RAND_LARGEST = 0x7FFFFFFF;
inline constinit u64 g_rand = 1;
inline i32 next_rand(u64* state) {
    i64 x = static_cast<i64>(*state % (RAND_LARGEST + 1));
    if (x == 0) x = 123459876;
    x = 16807 * (x % 127773) - 2836 * (x / 127773);
    if (x < 0) x += RAND_LARGEST;
    *state = static_cast<u64>(x);
    return static_cast<i32>(x);
}
inline i32 rand() { return next_rand(&g_rand); }
inline void srand(u32 seed) { g_rand = seed; }
inline i32 rand_r(u32* seed) {
    u64 state = *seed;
    i32 r = next_rand(&state);
    *seed = static_cast<u32>(state);
    return r;
}

struct Additive {
    u32 word[31];
    u32 at;
    bool ready;
};
inline constinit Additive g_additive{};
inline constinit Lock g_additive_lock{};
inline i64 step_additive() {
    Additive& a = g_additive;
    u32 back = (a.at + 28) % 31;
    u32 v = a.word[a.at] += a.word[back];
    a.at = (a.at + 1) % 31;
    return v >> 1;
}
inline void seed_additive(u32 seed) {
    Additive& a = g_additive;
    i64 x = seed ? seed : 1;
    for (u32 i = 0; i < 31; ++i) {
        a.word[i] = static_cast<u32>(x);
        i64 v = static_cast<i32>(x);
        v = 16807 * (v % 127773) - 2836 * (v / 127773);
        x = v < 0 ? v + RAND_LARGEST : v;
    }
    a.at = 3;
    a.ready = true;
    for (u32 i = 0; i < 310; ++i) step_additive();
}
inline i64 random() {
    Guard guard(g_additive_lock);
    if (!g_additive.ready) seed_additive(1);
    return step_additive();
}
inline void srandom(u32 seed) {
    Guard guard(g_additive_lock);
    seed_additive(seed);
}
inline void srandomdev() { srandom(arc4random()); }
inline void sranddev() { srand(arc4random()); }

inline char* basename_r(const char* path, char* to) {
    const char* last = path ? path + strlen(path) : "";
    if (!path || !*path) return strcpy(to, ".");
    while (last > path + 1 && last[-1] == '/') --last;
    if (last == path + 1 && *path == '/') return strcpy(to, "/");
    const char* first = last;
    while (first > path && first[-1] != '/') --first;
    if (last - first >= static_cast<i64>(PATH_MAX)) {
        self()->error = ENAMETOOLONG;
        return nullptr;
    }
    memcpy(to, first, static_cast<u64>(last - first));
    to[last - first] = 0;
    return to;
}
inline char* basename(char* path) {
    static char kept[PATH_MAX];
    return basename_r(path, kept);
}
inline char* dirname(char* path) {
    static char kept[PATH_MAX];
    if (!path || !*path) return strcpy(kept, ".");
    const char* end = path + strlen(path);
    while (end > path + 1 && end[-1] == '/') --end;
    while (end > path && end[-1] != '/') --end;
    if (end == path) return strcpy(kept, ".");
    while (end > path + 1 && end[-1] == '/') --end;
    if (end - path >= static_cast<i64>(PATH_MAX)) {
        self()->error = ENAMETOOLONG;
        return nullptr;
    }
    memcpy(kept, path, static_cast<u64>(end - path));
    kept[end - path] = 0;
    return kept;
}

inline void strmode(u32 mode, char* to) {
    u32 kind = mode & 0170000;
    *to++ = kind == 0040000 ? 'd' : kind == 0020000 ? 'c' : kind == 0060000 ? 'b' : kind == 0100000 ? '-' : kind == 0120000 ? 'l' : kind == 0140000 ? 's' : kind == 0010000 ? 'p' : '?';
    for (u32 i = 0; i < 9; ++i) *to++ = mode >> (8 - i) & 1 ? "rwxrwxrwx"[i] : '-';
    if (mode & 04000) to[-7] = to[-7] == 'x' ? 's' : 'S';
    if (mode & 02000) to[-4] = to[-4] == 'x' ? 's' : 'S';
    if (mode & 01000) to[-1] = to[-1] == 'x' ? 't' : 'T';
    *to++ = ' ';
    *to = 0;
}

constexpr i32 MATCH_NO_ESCAPE = 1, MATCH_PATH = 2, MATCH_PERIOD = 4, MATCH_LEADING_DIR = 8, MATCH_ANY_CASE = 16;

inline const char* match_set(const char* p, u8 c, i32 flags, bool* hit) {
    auto fold = [&](u8 x) { return flags & MATCH_ANY_CASE ? plain_lower(static_cast<char>(x)) : x; };
    bool other = *p == '!' || *p == '^';
    if (other) ++p;
    bool found = false;
    c = fold(c);
    for (bool first = true; first || *p != ']'; first = false) {
        if (!*p) return nullptr;
        if (p[0] == '[' && p[1] == ':') {
            char name[16];
            u32 n = 0;
            const char* q = p + 2;
            while (*q && *q != ':' && n < 15) name[n++] = *q++;
            name[n] = 0;
            if (q[0] == ':' && q[1] == ']') {
                u64 kind = wctype(name);
                found |= maskrune(c, kind) != 0 || ((flags & MATCH_ANY_CASE) && (kind & (CT_UPPER | CT_LOWER)) && maskrune(c, CT_ALPHA));
                p = q + 2;
                continue;
            }
        }
        if (*p == '\\' && !(flags & MATCH_NO_ESCAPE) && p[1]) ++p;
        u8 low = static_cast<u8>(*p++), high = low;
        if (p[0] == '-' && p[1] && p[1] != ']') {
            ++p;
            if (*p == '\\' && !(flags & MATCH_NO_ESCAPE) && p[1]) ++p;
            high = static_cast<u8>(*p++);
        }
        if (fold(low) <= c && c <= fold(high)) found = true;
    }
    *hit = found != other;
    return p + 1;
}

inline i32 fnmatch_from(const char* p, const char* s, i32 flags, const char* start, u32 depth) {
    for (;;) {
        char c = *p++;
        bool hidden = *s == '.' && (flags & MATCH_PERIOD) && (s == start || ((flags & MATCH_PATH) && s[-1] == '/'));
        switch (c) {
            case 0: return *s == 0 || ((flags & MATCH_LEADING_DIR) && *s == '/') ? 0 : 1;
            case '?':
                if (!*s || (*s == '/' && (flags & MATCH_PATH)) || hidden) return 1;
                ++s;
                break;
            case '*': {
                while (*p == '*') ++p;
                if (hidden) return 1;
                if (!*p) return !(flags & MATCH_PATH) || (flags & MATCH_LEADING_DIR) || !strchr(s, '/') ? 0 : 1;
                if (depth == 0) return 1;
                for (;; ++s) {
                    if (fnmatch_from(p, s, flags, start, depth - 1) == 0) return 0;
                    if (!*s || (*s == '/' && (flags & MATCH_PATH))) return 1;
                }
            }
            case '[': {
                if (!*s || (*s == '/' && (flags & MATCH_PATH)) || hidden) return 1;
                bool hit = false;
                const char* next = match_set(p, static_cast<u8>(*s), flags, &hit);
                if (next) {
                    if (!hit) return 1;
                    p = next;
                    ++s;
                    break;
                }
                if (*s != '[') return 1;
                ++s;
                break;
            }
            case '\\':
                if (!(flags & MATCH_NO_ESCAPE) && *p) c = *p++;
                [[fallthrough]];
            default:
                if (c != *s && !((flags & MATCH_ANY_CASE) && plain_lower(c) == plain_lower(*s))) return 1;
                ++s;
                break;
        }
    }
}
inline i32 fnmatch(const char* pattern, const char* text, i32 flags) { return fnmatch_from(pattern, text, flags, text, 64); }

inline constinit i32 g_optind = 1, g_opterr = 1, g_optopt = 0, g_optreset = 0;
inline constinit char* g_optarg = nullptr;
inline constinit const char* g_option_at = nullptr;
inline constinit i32 g_option_first = 1, g_option_place = 1;

inline i32 bad_option(const char* options, const char* format, i32 option) {
    g_optopt = option;
    if (g_opterr && *options != ':') fprintf(g_error_out, format, g_program_name, option);
    return '?';
}

inline i32 getopt(i32 argc, char* const* argv, const char* options) {
    if (g_optreset || g_optind == 0) {
        g_option_at = nullptr;
        if (g_optind == 0) g_optind = 1;
        g_optreset = 0;
    }
    const char* rules = *options == '+' || *options == '-' ? options + 1 : options;
    if (!g_option_at || !*g_option_at) {
        g_option_at = nullptr;
        if (g_optind >= argc || !argv[g_optind] || argv[g_optind][0] != '-' || !argv[g_optind][1]) return -1;
        if (argv[g_optind][1] == '-' && !argv[g_optind][2]) {
            ++g_optind;
            return -1;
        }
        g_option_at = argv[g_optind] + 1;
    }
    i32 c = static_cast<u8>(*g_option_at++);
    const char* rule = c == ':' || c == ';' ? nullptr : strchr(rules, c);
    if (!rule) {
        if (!*g_option_at) ++g_optind;
        return bad_option(rules, "%s: illegal option -- %c\n", c);
    }
    if (rule[1] != ':') {
        g_optarg = nullptr;
        if (!*g_option_at) ++g_optind;
        return c;
    }
    g_optarg = nullptr;
    if (*g_option_at) {
        g_optarg = const_cast<char*>(g_option_at);
    } else if (rule[2] != ':') {
        if (++g_optind >= argc) {
            g_option_at = nullptr;
            bad_option(rules, "%s: option requires an argument -- %c\n", c);
            return *rules == ':' ? ':' : '?';
        }
        g_optarg = argv[g_optind];
    }
    g_option_at = nullptr;
    ++g_optind;
    return c;
}

struct Option {
    const char* name;
    i32 argument;
    i32* flag;
    i32 value;
};

inline void move_back(char** argv, i32 from, i32 to) {
    char* kept = argv[from];
    for (i32 i = from; i > to; --i) argv[i] = argv[i - 1];
    argv[to] = kept;
}

inline i32 long_option(i32 argc, char* const* argv, const char* options, const Option* longs, i32* index, bool single) {
    const char* text = argv[g_optind] + (argv[g_optind][1] == '-' ? 2 : 1);
    const char* end = text + strcspn(text, "=");
    u64 n = static_cast<u64>(end - text);
    i32 found = -1;
    bool unclear = false;
    for (i32 i = 0; longs[i].name; ++i) {
        if (strncmp(longs[i].name, text, n) != 0) continue;
        if (!longs[i].name[n]) {
            found = i;
            unclear = false;
            break;
        }
        if (single && n == 1) continue;
        if (found >= 0 && (longs[found].argument != longs[i].argument || longs[found].flag != longs[i].flag || longs[found].value != longs[i].value)) unclear = true;
        if (found < 0) found = i;
    }
    bool quiet = *options == ':' || !g_opterr;
    if (single && found < 0) return -2;
    ++g_optind;
    if (found < 0 || unclear) {
        if (!quiet) fprintf(g_error_out, unclear ? "%s: option `--%.*s' is ambiguous\n" : "%s: unrecognized option `--%.*s'\n", g_program_name, static_cast<i32>(n), text);
        g_optopt = 0;
        return '?';
    }
    const Option& o = longs[found];
    g_optarg = nullptr;
    if (*end == '=') {
        if (o.argument == 0) {
            if (!quiet) fprintf(g_error_out, "%s: option `--%s' doesn't allow an argument\n", g_program_name, o.name);
            g_optopt = o.flag ? 0 : o.value;
            return '?';
        }
        g_optarg = const_cast<char*>(end + 1);
    } else if (o.argument == 1) {
        if (g_optind >= argc) {
            if (!quiet) fprintf(g_error_out, "%s: option `--%s' requires an argument\n", g_program_name, o.name);
            g_optopt = o.flag ? 0 : o.value;
            return *options == ':' ? ':' : '?';
        }
        g_optarg = argv[g_optind++];
    }
    if (index) *index = found;
    if (!o.flag) return o.value;
    *o.flag = o.value;
    return 0;
}

inline i32 getopt_any(i32 argc, char* const* argv, const char* options, const Option* longs, i32* index, bool long_only) {
    bool keep_order = *options == '+' || getenv("POSIXLY_CORRECT") != nullptr;
    bool in_order = *options == '-';
    if (*options == '+' || *options == '-') ++options;
    if (g_optreset || g_optind == 0) {
        g_option_at = nullptr;
        if (g_optind == 0) g_optind = 1;
        g_optreset = 0;
    }
    char** list = const_cast<char**>(argv);
    auto settle = [&](i32 r) {
        if (g_option_at && *g_option_at) return r;
        i32 used = g_optind - g_option_place;
        for (i32 i = 0; g_option_place > g_option_first && i < used; ++i) move_back(list, g_option_place + i, g_option_first + i);
        g_optind = g_option_first + used;
        return r;
    };
    if (g_option_at && *g_option_at) return settle(getopt(argc, argv, options));
    i32 first = g_optind, at = first;
    while (at < argc && (argv[at][0] != '-' || !argv[at][1])) {
        if (keep_order) return -1;
        if (in_order) {
            g_optarg = argv[g_optind++];
            return 1;
        }
        ++at;
    }
    if (at >= argc) return -1;
    g_optind = at;
    g_option_first = first;
    g_option_place = at;
    i32 r;
    bool finished = argv[at][1] == '-' && !argv[at][2];
    if (finished) {
        ++g_optind;
        r = -1;
    } else if (argv[at][1] == '-') {
        r = long_option(argc, argv, options, longs, index, false);
    } else {
        r = long_only ? long_option(argc, argv, options, longs, index, true) : -2;
        if (r == -2) r = getopt(argc, argv, options);
    }
    return settle(r);
}
inline i32 getopt_long(i32 argc, char* const* argv, const char* options, const Option* longs, i32* index) { return getopt_any(argc, argv, options, longs, index, false); }
inline i32 getopt_long_only(i32 argc, char* const* argv, const char* options, const Option* longs, i32* index) { return getopt_any(argc, argv, options, longs, index, true); }

inline char* setlocale(i32 category, const char* name) {
    static char joined[7 * 32];
    if (category < 0 || category > 6) return nullptr;
    if (name) {
        if (strchr(name, '/')) name = category == 0 ? "C" : name;
        char chosen[7][32];
        for (i32 i = 1; i < 7; ++i) {
            strcpy(chosen[i], g_names[i]);
            if (category != 0 && category != i) continue;
            const char* want = name;
            if (!*want) {
                static const char* const variables[] = { "", "LC_COLLATE", "LC_CTYPE", "LC_MONETARY", "LC_NUMERIC", "LC_TIME", "LC_MESSAGES" };
                for (const char* v : { "LC_ALL", variables[i], "LANG" })
                    if ((want = getenv(v)) && *want) break;
                if (!want || !*want) want = "C";
            }
            if (!known_locale(want) || strlen(want) >= 32) return nullptr;
            strcpy(chosen[i], want);
        }
        for (i32 i = 1; i < 7; ++i) strcpy(g_names[i], chosen[i]);
        g_locale = known_locale(g_names[2]);
        g_longest_character = g_locale == &g_unicode ? 4 : 1;
    }
    if (category) return g_names[category];
    bool same = true;
    for (i32 i = 2; i < 7; ++i) same &= strcmp(g_names[i], g_names[1]) == 0;
    if (same) return g_names[1];
    char* to = joined;
    for (i32 i = 1; i < 7; ++i) {
        if (i > 1) *to++ = '/';
        to = stpcpy(to, g_names[i]);
    }
    return joined;
}
inline Locale* newlocale(i32 mask, const char* name, Locale* base) {
    if (!name) name = "C";
    const char* want = name;
    if (!*want)
        for (const char* v : { "LC_ALL", "LC_CTYPE", "LANG" })
            if ((want = getenv(v)) && *want) break;
    if (!want || !*want) want = "C";
    Locale* known = known_locale(want);
    if (!known) {
        self()->error = ENOENT;
        return nullptr;
    }
    return mask & 2 ? known : base ? locale_or(base) : &g_plain;
}
inline i32 freelocale(Locale*) { return 0; }
inline Locale* duplocale(Locale* l) { return locale_or(l); }

}
