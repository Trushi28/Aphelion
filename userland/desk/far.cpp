#include "far.hpp"
#include <cosmos/kheap.hpp>
#include <cosmos/nebula_realms.hpp>

namespace far {

using nebula::Kind;
using nebula::Node;
using nebula::Status;

constinit Realm disk{"disk", LIVE};
constinit Realm past{"snap", ALL_MOMENTS};
constinit Realm programs{"ram", PROGRAMS};

namespace {

constexpr u32 FIRST_SPOTS = 1024;
constexpr u32 MOST_SPOTS = 1u << 17;
constexpr char LOBBY[] = "apps";
constexpr u64 LOOK = static_cast<u64>(lens::Right::Read);
constexpr u64 LIST = LOOK | static_cast<u64>(lens::Right::Enumerate);
constexpr u64 CHANGE = LOOK | static_cast<u64>(lens::Right::Write);

bool same(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

u64 number(const char* s) {
    u64 v = 0;
    for (; *s >= '0' && *s <= '9'; ++s) v = v * 10 + static_cast<u64>(*s - '0');
    return *s ? 0 : v;
}

Kind kind_of(u32 raw) { return raw == fileabi::KIND_DIRECTORY ? Kind::Dir : Kind::File; }

}

Spot* Spots::slot(Node n) const {
    u32 at = static_cast<u32>(((n.id ^ n.scope * 0xD6E8FEB86659FD93ull) * 0x9E3779B97F4A7C15ull) >> 32) & (capacity_ - 1);
    while (spot_[at].used && (spot_[at].id != n.id || spot_[at].scope != n.scope)) at = (at + 1) & (capacity_ - 1);
    return spot_ + at;
}

const Spot* Spots::find(Node n) const {
    if (!capacity_) return nullptr;
    const Spot* s = slot(n);
    return s->used ? s : nullptr;
}

bool Spots::note(Node n, u64 parent, bool top, Kind kind, const char* name) {
    if (count_ * 2 >= capacity_) {
        if (capacity_ >= MOST_SPOTS) forget_all();
        const u32 more = capacity_ ? capacity_ * 2 : FIRST_SPOTS;
        Spot* fresh = static_cast<Spot*>(kheap::alloc_zeroed(sizeof(Spot) * more));
        if (!fresh) return false;
        Spot* const was = spot_;
        const u32 had = capacity_;
        spot_ = fresh;
        capacity_ = more;
        for (u32 i = 0; i < had; ++i) if (was[i].used) *slot(Node{was[i].id, was[i].scope}) = was[i];
        if (was) kheap::free(was);
    }
    Spot* s = slot(n);
    if (!s->used) ++count_;
    s->id = n.id;
    s->scope = n.scope;
    s->parent = parent;
    s->top = top;
    s->kind = kind;
    s->used = true;
    u32 i = 0;
    for (; name[i] && i < nebula::NAME_BYTES; ++i) s->name[i] = name[i];
    s->name[i] = 0;
    return true;
}

void Spots::forget_all() {
    if (spot_) kheap::free(spot_);
    spot_ = nullptr;
    capacity_ = count_ = 0;
}

Status status_of(i64 e) {
    switch (e) {
        case fileabi::ERR_NOTFOUND: return Status::NotFound;
        case handleabi::ERR_EXISTS: return Status::Exists;
        case fileabi::ERR_WRONGTYPE: return Status::NotADirectory;
        case fileabi::ERR_NOTEMPTY: return Status::NotEmpty;
        case fileabi::ERR_BUSY: return Status::Busy;
        case fileabi::ERR_NOSPACE: return Status::NoSpace;
        case userabi::ERR_LIMIT: return Status::NoMemory;
        case userabi::ERR_INVAL: return Status::Unsupported;
        case handleabi::ERR_DENIED: return Status::Denied;
        case handleabi::ERR_TOOBIG: return Status::TooLarge;
        default: return e >= 0 ? Status::Ok : Status::Io;
    }
}

i64 Realm::Door::shut() {
    if (!mine) return 0;
    mine = false;
    return sys::handle_close(handle);
}

void Realm::begin(u64 handle, u64 of_disk) {
    end();
    handle_ = handle;
    disk_ = of_disk;
}

void Realm::end() {
    if (scope_ == ALL_MOMENTS && handle_) (void)sys::handle_close(handle_);
    spots_.forget_all();
    handle_ = disk_ = 0;
    root_ = ~0ull;
}

Status Realm::ready() {
    if (!handle_ && scope_ == ALL_MOMENTS && disk_) {
        const i64 e = sys::moment(disk_, fileabi::MOMENT_LOOK, 0, &handle_);
        if (e < 0) { handle_ = 0; return Status::Unavailable; }
    }
    if (!handle_) return Status::Unavailable;
    if (root_ != ~0ull) return Status::Ok;
    if (scope_ == ALL_MOMENTS) { root_ = 1; return Status::Ok; }
    fileabi::Identity me{};
    const i64 e = sys::file_identity(handle_, &me);
    if (e < 0) return status_of(e);
    root_ = me.star;
    return Status::Ok;
}

Node Realm::root() {
    if (scope_ == PROGRAMS) return Node{0, PROGRAMS};
    (void)ready();
    return Node{root_, scope_};
}

Node Realm::child(Node dir, const char* name, u64 star) const {
    return Node{star, scope_ == ALL_MOMENTS && is_root(dir) ? number(name) : dir.scope};
}

void Realm::note(Node dir, const char* name, Node node, Kind kind) { (void)spots_.note(node, dir.id, is_root(dir), kind, name); }

Status Realm::way_to(Node node, Way& way) const {
    const Spot* part[nebula::path::MAX_COMPONENTS];
    u32 n = 0;
    way.n = 0;
    for (Node at = node; !is_root(at);) {
        const Spot* s = spots_.find(at);
        if (!s) return Status::NotFound;
        if (n == nebula::path::MAX_COMPONENTS) return Status::InvalidPath;
        part[n++] = s;
        if (s->top) break;
        at.id = s->parent;
    }
    while (n) {
        const char* s = part[--n]->name;
        if (way.n) way.text[way.n++] = '/';
        for (; *s; ++s) {
            if (way.n + 1 >= fileabi::MAX_PATH) return Status::InvalidPath;
            way.text[way.n++] = *s;
        }
    }
    way.text[way.n] = 0;
    return Status::Ok;
}

Status Realm::way_in(Node dir, const char* name, Way& way) const {
    const Status st = way_to(dir, way);
    if (st != Status::Ok) return st;
    if (way.n) way.text[way.n++] = '/';
    for (; *name; ++name) {
        if (way.n >= fileabi::MAX_PATH) return Status::InvalidPath;
        way.text[way.n++] = *name;
    }
    way.text[way.n] = 0;
    return Status::Ok;
}

Status Realm::open(Node node, u64 rights, Door& door) {
    Status st = ready();
    if (st != Status::Ok) return st;
    if (is_root(node)) { door.handle = handle_; return Status::Ok; }
    Way way;
    st = way_to(node, way);
    if (st != Status::Ok) return st;
    const i64 e = sys::file_open(handle_, way.text, way.n, rights, &door.handle);
    if (e < 0) return status_of(e);
    door.mine = true;
    fileabi::Identity me{};
    if (sys::file_identity(door.handle, &me) < 0 || me.star != node.id) return Status::NotFound;
    return Status::Ok;
}

Status Realm::find(Node dir, const char* name, Node* out) {
    Status st = ready();
    if (st != Status::Ok) return st;
    if (is_lobby(dir)) {
        if (!same(name, LOBBY)) return Status::NotFound;
        *out = Node{root_, scope_};
        return Status::Ok;
    }
    Way way;
    st = way_in(dir, name, way);
    if (st != Status::Ok) return st;
    Door door;
    const i64 e = sys::file_open(handle_, way.text, way.n, LOOK, &door.handle);
    if (e < 0) return status_of(e);
    door.mine = true;
    fileabi::Identity me{};
    fileabi::Stat about{};
    if (sys::file_identity(door.handle, &me) < 0 || sys::file_stat(door.handle, &about) < 0) return Status::Io;
    *out = child(dir, name, me.star);
    note(dir, name, *out, kind_of(about.kind));
    return Status::Ok;
}

Status Realm::info(Node node, nebula::Info* out) {
    *out = nebula::Info{};
    if (is_lobby(node)) { out->kind = Kind::Dir; out->links = 1; out->read_only = true; return ready(); }
    Door door;
    const Status st = open(node, LOOK, door);
    if (st != Status::Ok) return st;
    fileabi::Stat about{};
    const i64 e = sys::file_stat(door.handle, &about);
    if (e < 0) return status_of(e);
    *out = nebula::Info{kind_of(about.kind), about.size, about.mtime_ms, about.links, (about.flags & fileabi::STAT_READ_ONLY) != 0, false};
    return Status::Ok;
}

Status Realm::list(Node dir, nebula::ChildFn fn, void* ctx) {
    if (is_lobby(dir)) {
        const Status st = ready();
        if (st == Status::Ok) fn(LOBBY, Kind::Dir, Node{root_, scope_}, ctx);
        return st;
    }
    Door door, all;
    const Status st = open(dir, LIST, door);
    if (st != Status::Ok) return st;
    i64 e = sys::dir_list(door.handle, &all.handle);
    if (e < 0) return status_of(e);
    all.mine = true;
    fileabi::DirEntry row;
    for (u64 i = 0;; ++i) {
        e = sys::dir_entry(all.handle, i, &row);
        if (e == fileabi::DIR_END) return Status::Ok;
        if (e < 0) return status_of(e);
        if (row.name_len > nebula::NAME_BYTES) continue;
        char name[nebula::NAME_BYTES + 1];
        mem::copy(name, row.name, row.name_len);
        name[row.name_len] = 0;
        if (hides && hides(name)) continue;
        const Node node = child(dir, name, row.star);
        note(dir, name, node, kind_of(row.kind));
        fn(name, kind_of(row.kind), node, ctx);
    }
}

Status Realm::read_range(Node file, u64 offset, void* buf, u64 length, u64* got, u64* version) {
    *got = 0;
    Door door;
    const Status st = open(file, LOOK, door);
    if (st != Status::Ok) return st;
    fileabi::Stat about{};
    if (sys::file_stat(door.handle, &about) >= 0) *version = about.mtime_ms;
    while (*got < length) {
        const i64 n = sys::file_read(door.handle, offset + *got, static_cast<u8*>(buf) + *got, length - *got);
        if (n < 0) return status_of(n);
        if (n == 0) break;
        *got += static_cast<u64>(n);
    }
    return Status::Ok;
}

Status Realm::read_all(Node file, void* buf, u64 capacity, u64* size) {
    u64 version = 0;
    return read_range(file, 0, buf, capacity, size, &version);
}

Status Realm::write_all(Node file, const void* data, u64 size) {
    Door door;
    const Status st = open(file, CHANGE, door);
    if (st != Status::Ok) return st;
    for (u64 at = 0; at < size;) {
        const i64 n = sys::file_write(door.handle, at, static_cast<const u8*>(data) + at, size - at);
        if (n <= 0) return n < 0 ? status_of(n) : Status::NoSpace;
        at += static_cast<u64>(n);
    }
    const i64 e = sys::file_resize(door.handle, size);
    return status_of(e < 0 ? e : door.shut());
}

Status Realm::make(Node dir, const char* name, u64 flags, Node* out) {
    Status st = ready();
    if (st != Status::Ok) return st;
    if (!writable()) return Status::ReadOnly;
    Way way;
    st = way_in(dir, name, way);
    if (st != Status::Ok) return st;
    Door door;
    const i64 e = sys::file_create(handle_, way.text, way.n, LOOK, flags, &door.handle);
    if (e < 0) return status_of(e);
    if (flags & fileabi::CREATE_DIRECTORY) return find(dir, name, out);
    door.mine = true;
    fileabi::Identity me{};
    if (sys::file_identity(door.handle, &me) < 0) return Status::Io;
    *out = child(dir, name, me.star);
    note(dir, name, *out, Kind::File);
    return Status::Ok;
}

Status Realm::create_file(Node dir, const char* name, Node* out) { return make(dir, name, 0, out); }
Status Realm::make_dir(Node dir, const char* name, Node* out) { return make(dir, name, fileabi::CREATE_DIRECTORY, out); }

Status Realm::remove(Node dir, const char* name) {
    if (!writable()) return Status::ReadOnly;
    Node node;
    Status st = find(dir, name, &node);
    if (st != Status::Ok) return st;
    Way way;
    st = way_in(dir, name, way);
    if (st != Status::Ok) return st;
    const Spot* s = spots_.find(node);
    return status_of(sys::file_unlink(handle_, way.text, way.n, s && s->kind == Kind::Dir ? fileabi::UNLINK_DIRECTORY : 0));
}

Status Realm::rename(Node from_dir, const char* from, Node to_dir, const char* to, bool replace) {
    if (!writable()) return Status::ReadOnly;
    Way a, b;
    Status st = ready();
    if (st == Status::Ok) st = way_in(from_dir, from, a);
    if (st == Status::Ok) st = way_in(to_dir, to, b);
    if (st != Status::Ok) return st;
    st = status_of(sys::file_rename(handle_, a.text, a.n, b.text, b.n, replace ? fileabi::RENAME_REPLACE : 0));
    Node moved;
    if (st == Status::Ok) (void)find(to_dir, to, &moved);
    return st;
}

Status Realm::set_time(Node node, u64 mtime_ms) {
    if (!writable()) return Status::ReadOnly;
    Door door;
    const Status st = open(node, CHANGE, door);
    return st != Status::Ok ? st : status_of(sys::file_set_time(door.handle, mtime_ms));
}

Status Realm::link(Node dir, const char* name, Node file) {
    if (!writable()) return Status::ReadOnly;
    Way a, b;
    Status st = ready();
    if (st == Status::Ok) st = way_to(file, a);
    if (st == Status::Ok) st = way_in(dir, name, b);
    if (st != Status::Ok) return st;
    const i64 e = sys::file_link(handle_, a.text, a.n, b.text, b.n);
    if (e < 0) return status_of(e);
    note(dir, name, file, Kind::File);
    return Status::Ok;
}

}

namespace nebula {

bool disk_is_mounted() { return far::disk.available(); }

}
