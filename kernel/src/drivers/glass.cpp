#include <cosmos/glass.hpp>
#include <cosmos/cornea.hpp>
#include <cosmos/input.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/pmm.hpp>
#include <cosmos/screencard.hpp>
#include <cosmos/serial.hpp>

namespace glass {

namespace {

constexpr u32 PAGE = 4096;
constexpr u32 PIXEL = 4;

fb::Info g_info{};
u64 g_hhdm = 0;
bool g_present = false;
bool g_native = false;
bool g_panicked = false;

const u8* page_of(const memobj::Object& o, u64 at) { return reinterpret_cast<const u8*>(g_hhdm + memobj::frame(&o, static_cast<u32>(at / PAGE))) + at % PAGE; }

u32 packed(u32 p) {
    return ((p >> 16 & 0xFF) << g_info.red_shift) | ((p >> 8 & 0xFF) << g_info.green_shift) | ((p & 0xFF) << g_info.blue_shift);
}

void put_row(const memobj::Object& from, u32 x, u32 y, u32 width) {
    u8* to = const_cast<u8*>(g_info.base) + y * g_info.pitch + static_cast<u64>(x) * PIXEL;
    u64 at = (y * g_info.width + x) * PIXEL;
    for (u64 left = static_cast<u64>(width) * PIXEL; left;) {
        const u64 here = PAGE - at % PAGE, n = left < here ? left : here;
        const u8* source = page_of(from, at);
        if (g_native) {
            memcpy(to, source, n);
        } else {
            for (u64 i = 0; i < n; i += PIXEL) *reinterpret_cast<u32*>(to + i) = packed(*reinterpret_cast<const u32*>(source + i));
        }
        to += n;
        at += n;
        left -= n;
    }
}

class Pane final : public lens::Stream {
public:
    const char* name() const override { return "glass"; }
    lens::Readiness ready() override { return lens::Ready::Readable | lens::Ready::Writable; }
    void retain() override { __atomic_add_fetch(&refs_, 1u, __ATOMIC_RELAXED); }
    void release() override { __atomic_sub_fetch(&refs_, 1u, __ATOMIC_ACQ_REL); }

    lens::Result<usize> read(lens::Bytes dst) override {
        if (dst.size() < sizeof(Facts)) return lens::Result<usize>::fail(lens::Status::Unsupported);
        lock_.lock();
        const u32 width = sheet_ ? width_ : static_cast<u32>(g_info.width), height = sheet_ ? height_ : static_cast<u32>(g_info.height);
        const Facts f{width, height, width * PIXEL, sheet_ && card_ ? KIND_CARD : KIND_PLAIN, shown_, areas_};
        told_ = true;
        lock_.unlock();
        memcpy(dst.data(), &f, sizeof(f));
        return lens::Result<usize>::success(sizeof(f));
    }

    lens::Result<usize> write(lens::ConstBytes src) override {
        const usize bytes = src.size();
        if (!bytes || bytes % sizeof(Area) || bytes / sizeof(Area) > MOST_AREAS) return lens::Result<usize>::fail(lens::Status::Unsupported);
        Area areas[MOST_AREAS];
        memcpy(areas, src.data(), bytes);
        lock_.lock();
        bool on = sheet_ && !__atomic_load_n(&g_panicked, __ATOMIC_ACQUIRE);
        if (on && !told_) {
            lock_.unlock();
            return lens::Result<usize>::success(bytes);
        }
        u32 n = 0;
        for (u32 i = 0; on && i < bytes / sizeof(Area); ++i) {
            Area a = areas[i];
            if (a.x >= width_ || a.y >= height_ || !a.width || !a.height) continue;
            if (a.width > width_ - a.x) a.width = static_cast<u16>(width_ - a.x);
            if (a.height > height_ - a.y) a.height = static_cast<u16>(height_ - a.y);
            areas[n++] = a;
        }
        if (on && n && card_) {
            on = screencard::draw(areas, n);
            forget_old();
        } else if (on) {
            for (u32 i = 0; i < n; ++i)
                for (u32 y = 0; y < areas[i].height; ++y) put_row(*sheet_, areas[i].x, areas[i].y + y, areas[i].width);
            asm volatile("sfence" ::: "memory");
        }
        if (on) {
            ++shown_;
            areas_ += n;
        }
        lock_.unlock();
        return on ? lens::Result<usize>::success(bytes) : lens::Result<usize>::fail(lens::Status::Closed);
    }

    memobj::Object* hang(bool may_use_card) {
        take_down();
        lock_.lock();
        u32 width = static_cast<u32>(g_info.width), height = static_cast<u32>(g_info.height);
        bool card = may_use_card && screencard::start(&width, &height);
        memobj::Object* o = memobj::create(pages(width, height));
        if (o && card && !screencard::hold(*o, width, height)) {
            card = false;
            memobj::discard(o);
            width = static_cast<u32>(g_info.width);
            height = static_cast<u32>(g_info.height);
            o = memobj::create(pages(width, height));
        }
        if (o) {
            o->retain();
            sheet_ = o;
            width_ = width;
            height_ = height;
            card_ = card;
            told_ = true;
        } else if (card) {
            screencard::stop();
        }
        lock_.unlock();
        return o;
    }

    void take_down() {
        lock_.lock();
        memobj::Object* old = sheet_;
        sheet_ = nullptr;
        if (old && card_) screencard::stop();
        forget_old();
        lock_.unlock();
        if (old) old->release();
    }

    memobj::Object* follow() {
        lock_.lock();
        u32 width = 0, height = 0;
        memobj::Object* o = sheet_ && card_ && !old_ && told_ && screencard::wants(&width, &height) ? memobj::create(pages(width, height)) : nullptr;
        if (o && !screencard::swap(*o, width, height)) {
            memobj::discard(o);
            o = nullptr;
        }
        if (o) {
            o->retain();
            old_ = sheet_;
            sheet_ = o;
            width_ = width;
            height_ = height;
            told_ = false;
        }
        lock_.unlock();
        return o;
    }

private:
    void forget_old() {
        if (old_) old_->release();
        old_ = nullptr;
    }

    static u32 pages(u32 width, u32 height) { return static_cast<u32>((static_cast<u64>(width) * height * PIXEL + PAGE - 1) / PAGE); }

    orbital::Mutex lock_;
    memobj::Object* sheet_ = nullptr;
    memobj::Object* old_ = nullptr;
    bool told_ = true;
    u32 width_ = 0;
    u32 height_ = 0;
    bool card_ = false;
    u64 shown_ = 0;
    u64 areas_ = 0;
    u32 refs_ = 0;
};

class Senses final : public lens::Stream {
public:
    const char* name() const override { return "senses"; }
    void retain() override {}
    void release() override {}
    lens::Result<usize> write(lens::ConstBytes) override { return lens::Result<usize>::fail(lens::Status::Unsupported); }

    lens::Readiness ready() override {
        if (!input::senses_taken()) return lens::Ready::Hangup;
        return input::senses_waiting() ? lens::Readiness(lens::Ready::Readable) : lens::Readiness();
    }

    lens::Result<usize> read(lens::Bytes dst) override {
        if (dst.size() < sizeof(senseabi::Sense)) return lens::Result<usize>::fail(lens::Status::Unsupported);
        if (!input::senses_taken()) return lens::Result<usize>::fail(lens::Status::Closed);
        input::pump();
        usize n = 0;
        for (senseabi::Sense s; n + sizeof(s) <= dst.size() && input::next_sense(s); n += sizeof(s)) memcpy(dst.data() + n, &s, sizeof(s));
        return n ? lens::Result<usize>::success(n) : lens::Result<usize>::fail(lens::Status::NotReady);
    }
};

Pane g_pane;
Senses g_senses;

}

void init(const fb::Info& info, u64 hhdm) {
    g_info = info;
    g_hhdm = hhdm;
    g_native = info.red_shift == 16 && info.green_shift == 8 && info.blue_shift == 0;
    g_present = info.base && info.bpp == 32 && info.pitch % PIXEL == 0 && info.width && info.height && info.width <= MOST_SIDE && info.height <= MOST_SIDE;
}

bool present() { return g_present && g_info.width * g_info.height * PIXEL <= static_cast<u64>(memobj::MAX_PAGES) * PAGE; }

lens::Stream* pane() { return &g_pane; }
lens::Stream* senses() { return &g_senses; }

memobj::Object* hang() { return g_pane.hang(true); }

void take_down() { g_pane.take_down(); }

memobj::Object* follow() { return g_pane.follow(); }

void enter_panic() {
    __atomic_store_n(&g_panicked, true, __ATOMIC_RELEASE);
    screencard::enter_panic();
}

bool selftest() {
    if (!present()) return true;
    Facts f{};
    const Area whole{0, 0, 0xFFFF, 0xFFFF}, outside{0xFFFF, 0xFFFF, 9, 9};
    bool ok = !g_pane.write(lens::ConstBytes(reinterpret_cast<const u8*>(&whole), sizeof(whole))).ok();
    u64 holes[64];
    for (u64& at : holes) at = universe::alloc(0);
    for (u32 i = 0; i < 64; i += 2)
        if (holes[i]) universe::free(holes[i], 0);
    memobj::Object* o = g_pane.hang(false);
    for (u32 i = 1; i < 64; i += 2)
        if (holes[i]) universe::free(holes[i], 0);
    if (!o) return false;
    const u32 w = static_cast<u32>(g_info.width), h = static_cast<u32>(g_info.height);
    const auto pixel = [&](u32 x, u32 y) -> u32& { return *reinterpret_cast<u32*>(const_cast<u8*>(page_of(*o, (static_cast<u64>(y) * w + x) * PIXEL))); };
    const u32 xs[] = {0, 1, w / 4, w / 2, w * 3 / 4, w - 1}, ys[] = {0, 1, 2, 7, h / 3, h - 1};
    for (u32 y : ys) for (u32 x : xs) pixel(x, y) = (x * 7 + y * 13) & 0xFFFFFF;
    ok = ok && g_pane.write(lens::ConstBytes(reinterpret_cast<const u8*>(&outside), sizeof(outside))).ok();
    ok = ok && g_pane.write(lens::ConstBytes(reinterpret_cast<const u8*>(&whole), sizeof(whole))).ok();
    ok = ok && !g_pane.write(lens::ConstBytes(reinterpret_cast<const u8*>(&whole), 7)).ok();
    for (u32 y : ys)
        for (u32 x : xs) {
            const u32 seen = *reinterpret_cast<const volatile u32*>(g_info.base + y * g_info.pitch + static_cast<u64>(x) * PIXEL);
            ok = ok && (seen & 0xFFFFFF) == (packed((x * 7 + y * 13) & 0xFFFFFF) & 0xFFFFFF);
        }
    ok = ok && g_pane.read(lens::Bytes(reinterpret_cast<u8*>(&f), sizeof(f))).ok() && f.width == w && f.height == h && f.shown >= 2;
    ok = ok && g_senses.read(lens::Bytes(reinterpret_cast<u8*>(&f), sizeof(f))).status() == lens::Status::Closed;
    take_down();
    if (!screencard::present()) return ok;
    for (u32 round = 0; ok && round < 2; ++round) {
        o = hang();
        ok = o && g_pane.write(lens::ConstBytes(reinterpret_cast<const u8*>(&whole), sizeof(whole))).ok();
        const Area pieces[] = { { 0, 0, 1, 1 }, { 5, 7, 64, 33 }, { 0xFFFF, 0, 1, 1 }, { 300, 200, 0xFFFF, 0xFFFF } };
        Area many[MOST_AREAS];
        for (u32 i = 0; i < MOST_AREAS; ++i) many[i] = pieces[i % 4];
        ok = ok && g_pane.write(lens::ConstBytes(reinterpret_cast<const u8*>(many), sizeof(many))).ok();
        ok = ok && g_pane.read(lens::Bytes(reinterpret_cast<u8*>(&f), sizeof(f))).ok() && f.kind == KIND_CARD && screencard::present();
        take_down();
    }
    return ok;
}

}
