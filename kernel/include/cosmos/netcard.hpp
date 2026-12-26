#pragma once
#include <cosmos/cpu.hpp>
#include <cosmos/lens.hpp>
#include <cosmos/pci.hpp>

namespace netcard {

constexpr u32 LEAST_FRAME = 14;
constexpr u32 MOST_FRAME = 1514;
constexpr u32 MARK_BYTES = 2;
constexpr u16 NEWS = 0x8000;
constexpr u32 MAC_BYTES = 6;

class Card : public lens::Stream {
public:
    const char* name() const override { return "network card"; }
    lens::Result<usize> read(lens::Bytes dst) override;
    lens::Result<usize> write(lens::ConstBytes src) override;
    lens::Readiness ready() override;
    void retain() override { __atomic_add_fetch(&refs_, 1u, __ATOMIC_RELAXED); }
    void release() override;

    virtual const char* model() const = 0;
    virtual const char* signals() const = 0;
    bool look();
    u64 moved() const { return __atomic_load_n(&received, __ATOMIC_RELAXED) + __atomic_load_n(&sent, __ATOMIC_RELAXED); }
    bool up() const { return __atomic_load_n(&up_, __ATOMIC_ACQUIRE); }
    u8 mac[MAC_BYTES] = {};
    u64 received = 0;
    u64 sent = 0;
    u64 spoiled = 0;

protected:
    virtual bool take(u8* out, u32* length) = 0;
    virtual bool arrived() = 0;
    virtual void received_all() = 0;
    virtual bool room() = 0;
    virtual void call_when_room() = 0;
    virtual void put(const u8* frame, u32 length) = 0;
    virtual void sent_all() = 0;
    virtual bool linked() = 0;

    cpu::Spinlock lock_;

private:
    u32 refs_ = 0;
    bool up_ = false;
    bool told_ = false;
};

struct Quiet {
    explicit Quiet(cpu::Spinlock& l) : lock_(l), flags_(cpu::irq_save()) { lock_.lock(); }
    ~Quiet() {
        lock_.unlock();
        cpu::irq_restore(flags_);
    }
    Quiet(const Quiet&) = delete;
    Quiet& operator=(const Quiet&) = delete;
private:
    cpu::Spinlock& lock_;
    u64 flags_;
};

Card* find_virtio(u64 hhdm);
Card* find_intel(u64 hhdm);

bool init(u64 hhdm);
bool spawn();
Card* card();
const char* status();
bool selftest(char* said, u32 room);

}
