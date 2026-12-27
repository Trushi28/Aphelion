#pragma once
#include <cosmos/fileabi.hpp>
#include <cosmos/nebula.hpp>
#include <aphelion.hpp>

namespace far {

constexpr u64 LIVE = 0;
constexpr u64 ALL_MOMENTS = ~0ull;
constexpr u64 PROGRAMS = ~1ull;

struct Spot {
    u64 id, scope, parent;
    nebula::Kind kind;
    bool top;
    bool used;
    char name[nebula::NAME_BYTES + 1];
};

class Spots {
public:
    bool note(nebula::Node node, u64 parent, bool top, nebula::Kind kind, const char* name);
    const Spot* find(nebula::Node node) const;
    void forget_all();
    u32 count() const { return count_; }

private:
    Spot* slot(nebula::Node node) const;
    Spot* spot_ = nullptr;
    u32 capacity_ = 0;
    u32 count_ = 0;
};

nebula::Status status_of(i64 error);

class Realm final : public nebula::Realm {
public:
    constexpr Realm(const char* name, u64 scope) : name_(name), scope_(scope) {}

    void begin(u64 handle, u64 disk);
    void end();
    bool (*hides)(const char* name) = nullptr;

    const char* name() const override { return name_; }
    const char* summary() const override { return name_; }
    bool writable() const override { return scope_ == LIVE; }
    bool available() const override { return handle_ != 0 || (scope_ == ALL_MOMENTS && disk_ != 0); }
    bool ranged() const override { return true; }
    nebula::Node root() override;
    nebula::Status find(nebula::Node dir, const char* name, nebula::Node* out) override;
    nebula::Status info(nebula::Node node, nebula::Info* out) override;
    nebula::Status list(nebula::Node dir, nebula::ChildFn fn, void* ctx) override;
    nebula::Status read_all(nebula::Node file, void* buf, u64 capacity, u64* size) override;
    nebula::Status read_range(nebula::Node file, u64 offset, void* buf, u64 length, u64* got, u64* version) override;
    nebula::Status write_all(nebula::Node file, const void* data, u64 size) override;
    nebula::Status create_file(nebula::Node dir, const char* name, nebula::Node* out) override;
    nebula::Status make_dir(nebula::Node dir, const char* name, nebula::Node* out) override;
    nebula::Status remove(nebula::Node dir, const char* name) override;
    nebula::Status rename(nebula::Node from_dir, const char* from, nebula::Node to_dir, const char* to, bool replace) override;
    nebula::Status set_time(nebula::Node node, u64 mtime_ms) override;
    nebula::Status link(nebula::Node dir, const char* name, nebula::Node file) override;

private:
    struct Way {
        char text[fileabi::MAX_PATH + 1];
        u32 n = 0;
    };
    struct Door {
        u64 handle = 0;
        bool mine = false;
        ~Door() { (void)shut(); }
        i64 shut();
    };

    bool is_root(nebula::Node n) const { return n.scope == scope_ && n.id == root_; }
    bool is_lobby(nebula::Node n) const { return scope_ == PROGRAMS && n.scope == PROGRAMS && n.id == 0; }
    nebula::Status ready();
    nebula::Status way_to(nebula::Node node, Way& way) const;
    nebula::Status way_in(nebula::Node dir, const char* name, Way& way) const;
    nebula::Status open(nebula::Node node, u64 rights, Door& door);
    nebula::Status make(nebula::Node dir, const char* name, u64 flags, nebula::Node* out);
    nebula::Node child(nebula::Node dir, const char* name, u64 star) const;
    void note(nebula::Node dir, const char* name, nebula::Node node, nebula::Kind kind);

    const char* name_;
    u64 scope_;
    u64 handle_ = 0;
    u64 disk_ = 0;
    u64 root_ = ~0ull;
    Spots spots_{};
};

extern Realm disk, past, programs;

}
