#include <cosmos/netcard.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/timesrc.hpp>

namespace netcard {

namespace {

constexpr u32 BUSY_MS = 1;
constexpr u32 IDLE_MS = 8;
constexpr u32 BUSY_ROUNDS = 250;
constexpr u32 TEST_LINK_MS = 5000;
constexpr u32 TEST_ANSWER_MS = 10000;
constexpr u32 TEST_ROUNDS = 1200;
constexpr u32 TEST_AHEAD = 32;

Card* g_card = nullptr;
const char* g_status = "no network card found";

u16 get16(const u8* p) { return static_cast<u16>(p[0] | p[1] << 8); }
void put16(u8* p, u32 v) {
    p[0] = static_cast<u8>(v);
    p[1] = static_cast<u8>(v >> 8);
}

void watch(void*) {
    u64 seen = 0;
    for (u32 idle = 0;;) {
        orbital::sleep_ms(idle < BUSY_ROUNDS ? BUSY_MS : IDLE_MS);
        const u64 moved = g_card->moved();
        idle = moved != seen ? 0 : idle + (idle < BUSY_ROUNDS);
        seen = moved;
        if (g_card->look()) lens::stream_event();
    }
}

}

lens::Result<usize> Card::read(lens::Bytes dst) {
    if (dst.size() < MARK_BYTES + MOST_FRAME) return lens::Result<usize>::fail(lens::Status::Unsupported);
    u8* out = dst.data();
    usize n = 0;
    {
        Quiet quiet(lock_);
        const bool up = linked();
        __atomic_store_n(&up_, up, __ATOMIC_RELEASE);
        if (up != told_) {
            put16(out, NEWS | 1);
            out[MARK_BYTES] = up;
            n = MARK_BYTES + 1;
            told_ = up;
        }
    }
    while (dst.size() - n >= MARK_BYTES + MOST_FRAME) {
        Quiet quiet(lock_);
        u32 length = 0;
        if (!take(out + n + MARK_BYTES, &length)) break;
        put16(out + n, length);
        n += MARK_BYTES + length;
        ++received;
    }
    Quiet quiet(lock_);
    received_all();
    return n ? lens::Result<usize>::success(n) : lens::Result<usize>::fail(lens::Status::NotReady);
}

lens::Result<usize> Card::write(lens::ConstBytes src) {
    const u8* from = src.data();
    for (usize at = 0; at < src.size();) {
        if (src.size() - at < MARK_BYTES) return lens::Result<usize>::fail(lens::Status::Unsupported);
        const u32 length = get16(from + at);
        if (length < LEAST_FRAME || length > MOST_FRAME || length > src.size() - at - MARK_BYTES) return lens::Result<usize>::fail(lens::Status::Unsupported);
        at += MARK_BYTES + length;
    }
    usize done = 0;
    while (done < src.size()) {
        Quiet quiet(lock_);
        if (!room()) break;
        const u32 length = get16(from + done);
        put(from + done + MARK_BYTES, length);
        done += MARK_BYTES + length;
        ++sent;
    }
    Quiet quiet(lock_);
    if (done) sent_all();
    return done || !src.size() ? lens::Result<usize>::success(done) : lens::Result<usize>::fail(lens::Status::NotReady);
}

lens::Readiness Card::ready() {
    Quiet quiet(lock_);
    lens::Readiness r{};
    if (arrived() || linked() != told_) r = r | lens::Ready::Readable;
    if (!room()) call_when_room();
    if (room()) r = r | lens::Ready::Writable;
    return r;
}

void Card::release() {
    if (__atomic_sub_fetch(&refs_, 1u, __ATOMIC_ACQ_REL) != 0) return;
    Quiet quiet(lock_);
    told_ = false;
}

bool Card::look() {
    const lens::Readiness r = ready();
    return r.has(lens::Ready::Readable) || !r.has(lens::Ready::Writable);
}

bool init(u64 hhdm) {
    if (timesrc::tsc_khz() == 0) timesrc::calibrate(10, 4, false);
    g_card = find_virtio(hhdm);
    if (!g_card) g_card = find_intel(hhdm);
    if (!g_card) {
        serial::printf("[net] %s\n", g_status);
        return false;
    }
    g_status = "ready";
    const u8* m = g_card->mac;
    serial::printf("[net] %s, address %x:%x:%x:%x:%x:%x, %s\n", g_card->model(), static_cast<unsigned>(m[0]), static_cast<unsigned>(m[1]), static_cast<unsigned>(m[2]),
                   static_cast<unsigned>(m[3]), static_cast<unsigned>(m[4]), static_cast<unsigned>(m[5]), g_card->signals());
    return true;
}

bool spawn() {
    if (!g_card || g_card->signals()[0] != 'p') return true;
    return orbital::spawn("netcard", &watch, nullptr) != nullptr;
}

Card* card() { return g_card; }
const char* status() { return g_status; }

bool selftest(char* said, u32 room) {
    const auto say = [&](const char* text) {
        u32 n = 0;
        for (; text[n] && n + 1 < room; ++n) said[n] = text[n];
        said[n] = 0;
    };
    Card& c = *g_card;
    c.retain();
    u8* in = static_cast<u8*>(kheap::alloc(16384));
    u8* out = static_cast<u8*>(kheap::alloc(MARK_BYTES + MOST_FRAME));
    bool up = false, told = false, sound = in && out;
    u32 asked = 0, answered = 0, strange = 0;
    u32 most_at_once = 0;
    const auto hear = [&] {
        lens::Result<usize> r = c.read(lens::Bytes(in, 16384));
        if (!r.ok()) {
            sound = sound && r.status() == lens::Status::NotReady;
            return false;
        }
        u32 frames = 0;
        for (usize at = 0; at < r.value();) {
            const u32 mark = get16(in + at), length = mark & ~NEWS;
            const u8* f = in + at + MARK_BYTES;
            at += MARK_BYTES + length;
            if (at > r.value()) { sound = false; break; }
            if (mark & NEWS) { up = f[0]; told = true; continue; }
            ++frames;
            const bool answer = length >= 42 && f[12] == 8 && f[13] == 6 && f[21] == 2 && f[28] == 10 && f[29] == 0 && f[30] == 2 && f[31] == 2;
            if (answer && !memcmp(f, c.mac, MAC_BYTES)) ++answered;
            else ++strange;
        }
        if (frames > most_at_once) most_at_once = frames;
        return true;
    };
    const u8 tiny[MARK_BYTES + 13] = { 13, 0 };
    if (sound) {
        put16(out, MOST_FRAME + 1);
        sound = !c.write(lens::ConstBytes(tiny, sizeof(tiny))).ok() && !c.write(lens::ConstBytes(out, MARK_BYTES + MOST_FRAME)).ok() && !c.write(lens::ConstBytes(out, 1)).ok()
                && !c.read(lens::Bytes(in, MOST_FRAME)).ok();
    }
    u64 start = clock::uptime_ms();
    while (sound && !up && clock::uptime_ms() - start < TEST_LINK_MS)
        if (!hear()) orbital::sleep_ms(2);
    start = clock::uptime_ms();
    while (sound && up && answered < TEST_ROUNDS && clock::uptime_ms() - start < TEST_ANSWER_MS) {
        while (asked < TEST_ROUNDS && asked - answered < TEST_AHEAD) {
            const u32 length = asked % 5 == 0 ? MOST_FRAME : 60 + asked % 900;
            memset(out, 0, MARK_BYTES + MOST_FRAME);
            put16(out, length);
            u8* f = out + MARK_BYTES;
            memset(f, 0xFF, MAC_BYTES);
            memcpy(f + 6, c.mac, MAC_BYTES);
            const u8 head[] = { 8, 6, 0, 1, 8, 0, 6, 4, 0, 1 };
            memcpy(f + 12, head, sizeof(head));
            memcpy(f + 22, c.mac, MAC_BYTES);
            const u8 whom[] = { 10, 0, 2, 2 };
            memcpy(f + 38, whom, sizeof(whom));
            lens::Result<usize> r = c.write(lens::ConstBytes(out, MARK_BYTES + length));
            if (!r.ok()) {
                sound = sound && r.status() == lens::Status::NotReady;
                break;
            }
            sound = sound && r.value() == MARK_BYTES + length;
            ++asked;
        }
        if (!c.ready().has(lens::Ready::Readable)) orbital::sleep_ms(1);
        (void)hear();
        if (answered == 0 && clock::uptime_ms() - start > TEST_LINK_MS) break;
    }
    const u64 took = clock::uptime_ms() - start;
    if (in) kheap::free(in);
    if (out) kheap::free(out);
    c.release();
    if (!sound) { say("the card took or gave something impossible"); return false; }
    if (!told || !up) { say("no cable"); return true; }
    if (!answered) { say("nobody answers at 10.0.2.2, so only sending was tried"); return true; }
    serial::printf("[net] %u questions, %u answers in %lu ms, %u at once, %u other frame(s), %lu spoiled\n", asked, answered, took, most_at_once, strange, c.spoiled);
    say(answered == TEST_ROUNDS ? "" : "answers were lost");
    return answered == TEST_ROUNDS;
}

}
