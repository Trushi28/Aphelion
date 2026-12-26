#pragma once
#include <cosmos/types.hpp>

namespace blockcache {

constexpr u64 BLOCK = 4096;
constexpr u32 WAYS = 4;
constexpr u64 CHUNK_BLOCKS = 256;
constexpr u32 MAX_CHUNKS = 128;

struct Key {
    u64 file;
    u64 version;
    u64 block;
    u64 checksum;

    constexpr bool operator==(const Key&) const = default;
};

struct Entry {
    Key key;
    u64 used;
};

struct Stats {
    u64 hits;
    u64 misses;
};

template <class Memory>
class Cache {
public:
    void limit(u64 bytes) {
        clear();
        chunks_ = static_cast<u32>(bytes / (CHUNK_BLOCKS * BLOCK));
        if (chunks_ > MAX_CHUNKS) chunks_ = MAX_CHUNKS;
    }

    void clear() {
        for (Chunk& c : chunk_) {
            if (c.data) Memory::release(c.data, CHUNK_BLOCKS * BLOCK);
            if (c.entry) Memory::release(c.entry, CHUNK_BLOCKS * sizeof(Entry));
            c = Chunk{};
        }
    }

    const u8* find(const Key& key) {
        Entry* set = nullptr;
        u8* data = nullptr;
        if (locate(key, &set, &data, false)) {
            for (u32 w = 0; w < WAYS; ++w) {
                if (set[w].used == 0 || !(set[w].key == key)) continue;
                set[w].used = ++clock_;
                ++stats_.hits;
                return data + w * BLOCK;
            }
        }
        ++stats_.misses;
        return nullptr;
    }

    void keep(const Key& key, const u8* from, u64 bytes) {
        Entry* set = nullptr;
        u8* data = nullptr;
        if (bytes == 0 || bytes > BLOCK || !locate(key, &set, &data, true)) return;
        u32 at = 0;
        for (u32 w = 0; w < WAYS; ++w) {
            if (set[w].used && set[w].key == key) {
                at = w;
                break;
            }
            if (set[w].used < set[at].used) at = w;
        }
        __builtin_memcpy(data + at * BLOCK, from, bytes);
        set[at] = Entry{ key, ++clock_ };
    }

    Stats stats() const { return stats_; }

private:
    struct Chunk {
        Entry* entry = nullptr;
        u8* data = nullptr;
    };

    static u64 mix(const Key& k) {
        u64 h = (k.file ^ k.version) * 0x9E3779B97F4A7C15ull;
        h = (h ^ (h >> 32) ^ k.block) * 0xD6E8FEB86659FD93ull;
        return h ^ (h >> 32);
    }

    bool locate(const Key& key, Entry** set, u8** data, bool make) {
        if (chunks_ == 0) return false;
        const u64 h = mix(key);
        Chunk& c = chunk_[h % chunks_];
        if (!c.data) {
            if (!make) return false;
            void* entry = Memory::reserve(CHUNK_BLOCKS * sizeof(Entry));
            void* room = entry ? Memory::reserve(CHUNK_BLOCKS * BLOCK) : nullptr;
            if (!room) {
                if (entry) Memory::release(entry, CHUNK_BLOCKS * sizeof(Entry));
                return false;
            }
            c = Chunk{ static_cast<Entry*>(entry), static_cast<u8*>(room) };
        }
        const u64 at = (h >> 32) % (CHUNK_BLOCKS / WAYS) * WAYS;
        *set = c.entry + at;
        *data = c.data + at * BLOCK;
        return true;
    }

    Chunk chunk_[MAX_CHUNKS];
    u32 chunks_ = 0;
    u64 clock_ = 0;
    Stats stats_{};
};

}
