#include <cosmos/input.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/keyboard.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/nsclock.hpp>
#include <cosmos/cpu.hpp>

namespace input {

namespace {

constexpr u32 CAPACITY = 256;
constexpr u64 POLL_SLICE_MS = 25;
constexpr u64 NS_PER_MS = 1000000;
constexpr u64 ESC_GAP_NS = 40 * NS_PER_MS;

Key g_ring[CAPACITY];
u32 g_head = 0;
u32 g_tail = 0;
u64 g_dropped = 0;
u64 g_total = 0;
cpu::Spinlock g_lock;
orbital::WaitQueue g_wait;
bool g_ready = false;
void (*g_hook)() = nullptr;
bool (*g_rescue)() = nullptr;
constexpr u8 USAGE_ESCAPE = 0x29;

constexpr u32 SENSES = 2048;
senseabi::Sense g_sense[SENSES];
u32 g_sense_head = 0;
u32 g_sense_tail = 0;
bool g_sense_lost = false;
bool g_taken = false;
bool g_line_taken = false;

constexpr u32 MEDIA = 16;
u16 g_media[MEDIA];
u32 g_media_head = 0;
u32 g_media_tail = 0;

usbkeys::Board g_ps2_board;
usbkeys::ScanReader g_scan;
u32 g_ps2_down[8] = {};
AnsiDecoder g_ansi;
cpu::Spinlock g_scan_lock;
cpu::Spinlock g_ansi_lock;
u64 g_ansi_last = 0;

bool has_data(void*) {
    return __atomic_load_n(&g_head, __ATOMIC_ACQUIRE) != __atomic_load_n(&g_tail, __ATOMIC_ACQUIRE);
}

bool has_senses(void*) {
    return __atomic_load_n(&g_sense_head, __ATOMIC_ACQUIRE) != __atomic_load_n(&g_sense_tail, __ATOMIC_ACQUIRE);
}

void put_sense(const senseabi::Sense& s) {
    g_sense[g_sense_head % SENSES] = s;
    __atomic_store_n(&g_sense_head, g_sense_head + 1, __ATOMIC_RELEASE);
}

bool joins(const senseabi::Sense& s) {
    if (s.kind != senseabi::Kind::Move || g_sense_head - g_sense_tail <= SENSES / 2) return false;
    senseabi::Sense& last = g_sense[(g_sense_head - 1) % SENSES];
    if (last.kind != s.kind || last.source != s.source) return false;
    last.a += s.a;
    last.b += s.b;
    last.at_ns = s.at_ns;
    return true;
}

bool sense(senseabi::Sense s) {
    u64 flags = cpu::irq_save();
    g_lock.lock();
    const bool taken = g_taken && (s.source != senseabi::SERIAL_LINE || g_line_taken);
    if (taken && !joins(s)) {
        const u32 room = SENSES - (g_sense_head - g_sense_tail);
        if (room < (g_sense_lost ? 2u : 1u)) {
            g_sense_lost = true;
        } else {
            if (g_sense_lost) put_sense(senseabi::Sense{s.at_ns, senseabi::Kind::Lost, 0, 0, 0, 0, 0, senseabi::Tool::None, 0});
            g_sense_lost = false;
            put_sense(s);
        }
    }
    g_lock.unlock();
    cpu::irq_restore(flags);
    if (taken) {
        g_wait.wake_all();
        if (g_hook) g_hook();
    }
    return taken;
}

senseabi::Sense key_sense(u16 usage, i32 how, const Key* key, u8 held, u8 source) {
    return senseabi::Sense{nsclock::now(), senseabi::Kind::Key, source, usage, how, key ? static_cast<i32>(key->cp) : 0,
                           key ? static_cast<u16>(key->sym) : static_cast<u16>(0), senseabi::Tool::Keyboard, key ? key->mods : held};
}

void typed(const Key& key, u8 source) {
    if (!sense(key_sense(0, senseabi::TYPED, &key, 0, source))) (void)push(key);
}

void note_media(u16 code) {
    if (code != usbkeys::MEDIA_MUTE && code != usbkeys::MEDIA_LOUDER && code != usbkeys::MEDIA_SOFTER) return;
    u64 flags = cpu::irq_save();
    g_lock.lock();
    if (g_media_head - g_media_tail < MEDIA) g_media[g_media_head++ % MEDIA] = code;
    g_lock.unlock();
    cpu::irq_restore(flags);
}

bool pop(Key& out) {
    u64 flags = cpu::irq_save();
    g_lock.lock();
    bool ok = g_head != g_tail;
    if (ok) {
        out = g_ring[g_tail % CAPACITY];
        __atomic_store_n(&g_tail, g_tail + 1, __ATOMIC_RELEASE);
    }
    g_lock.unlock();
    cpu::irq_restore(flags);
    return ok;
}

}

void init() {
    g_head = g_tail = 0;
    g_dropped = g_total = 0;
    g_ready = true;
}

bool ready() { return g_ready; }

void set_wake_hook(void (*hook)()) { g_hook = hook; }
void set_rescue(bool (*hook)()) { g_rescue = hook; }

bool push(const Key& key) {
    if (!g_ready) return false;
    u64 flags = cpu::irq_save();
    g_lock.lock();
    bool ok = g_head - g_tail < CAPACITY;
    if (ok) {
        g_ring[g_head % CAPACITY] = key;
        __atomic_store_n(&g_head, g_head + 1, __ATOMIC_RELEASE);
        ++g_total;
    } else {
        ++g_dropped;
    }
    g_lock.unlock();
    cpu::irq_restore(flags);
    if (ok) {
        g_wait.wake_one();
        if (g_hook) g_hook();
    }
    return ok;
}

void press(usbkeys::Board& board, u8 usage, bool down, u8 source) {
    if (const u16 media = usbkeys::media_of(usage)) {
        feed_change(hid::Change{hid::Event::Media, hid::Role::Keyboard, media, down, 0}, source);
        return;
    }
    Key key;
    const bool got = board.change(usage, down, &key);
    if (down && usage == USAGE_ESCAPE && (board.mods() & MOD_CTRL) && (board.mods() & MOD_ALT) && g_rescue && g_rescue()) return;
    if (!sense(key_sense(usage, down ? senseabi::DOWN : senseabi::UP, got ? &key : nullptr, board.mods(), source)) && got) (void)push(key);
}

void press_again(usbkeys::Board& board, u8 source) {
    Key key;
    const u8 usage = board.last();
    const bool got = board.again(&key);
    if (usage && !sense(key_sense(usage, senseabi::AGAIN, got ? &key : nullptr, board.mods(), source)) && got) (void)push(key);
}

void feed_change(const hid::Change& c, u8 source) {
    if (c.event == hid::Event::Key) return;
    if (c.event == hid::Event::Media && c.a) note_media(c.code);
    constexpr senseabi::Kind KINDS[] = {senseabi::Kind::Key, senseabi::Kind::Media, senseabi::Kind::Button, senseabi::Kind::Move,
                                        senseabi::Kind::Place, senseabi::Kind::Wheel, senseabi::Kind::Finger, senseabi::Kind::Fingers};
    (void)sense(senseabi::Sense{nsclock::now(), KINDS[static_cast<u32>(c.event)], source, c.code, c.a, c.b, 0, static_cast<senseabi::Tool>(c.role), 0});
}

u16 take_media() {
    u64 flags = cpu::irq_save();
    g_lock.lock();
    const u16 code = g_media_head != g_media_tail ? g_media[g_media_tail++ % MEDIA] : static_cast<u16>(0);
    g_lock.unlock();
    cpu::irq_restore(flags);
    return code;
}

void feed_scancode(u8 byte) {
    u8 usage = 0;
    bool down = false;
    u64 flags = cpu::irq_save();
    g_scan_lock.lock();
    if (g_scan.feed(byte, &usage, &down)) {
        u32& word = g_ps2_down[usage / 32];
        const u32 bit = 1u << (usage % 32);
        const bool was = word & bit;
        word = down ? word | bit : word & ~bit;
        const bool repeats = down && was;
        if (repeats && g_ps2_board.last() == usage) press_again(g_ps2_board, senseabi::PS2_KEYBOARD);
        else if (!repeats || (!usbkeys::is_held(usage) && !usbkeys::is_lock(usage))) press(g_ps2_board, usage, down, senseabi::PS2_KEYBOARD);
    }
    g_scan_lock.unlock();
    cpu::irq_restore(flags);
}

bool take_senses(bool with_line) {
    u64 flags = cpu::irq_save();
    g_lock.lock();
    const bool mine = !g_taken;
    if (mine) {
        g_sense_tail = g_sense_head;
        g_sense_lost = false;
        g_taken = true;
        g_line_taken = with_line;
    }
    g_lock.unlock();
    cpu::irq_restore(flags);
    return mine;
}

void leave_senses() {
    u64 flags = cpu::irq_save();
    g_lock.lock();
    g_taken = false;
    __atomic_store_n(&g_sense_tail, g_sense_head, __ATOMIC_RELEASE);
    g_lock.unlock();
    cpu::irq_restore(flags);
}

bool senses_taken() { return __atomic_load_n(&g_taken, __ATOMIC_ACQUIRE); }

u32 senses_waiting() { return __atomic_load_n(&g_sense_head, __ATOMIC_ACQUIRE) - __atomic_load_n(&g_sense_tail, __ATOMIC_ACQUIRE); }

bool next_sense(senseabi::Sense& out) {
    u64 flags = cpu::irq_save();
    g_lock.lock();
    const bool any = g_sense_head != g_sense_tail;
    if (any) {
        out = g_sense[g_sense_tail % SENSES];
        __atomic_store_n(&g_sense_tail, g_sense_tail + 1, __ATOMIC_RELEASE);
    }
    g_lock.unlock();
    cpu::irq_restore(flags);
    return any;
}

bool sense_for(senseabi::Sense& out, u64 timeout_ms) {
    const u64 start = nsclock::now();
    for (;;) {
        pump();
        if (next_sense(out)) return true;
        const u64 spent = (nsclock::now() - start) / NS_PER_MS;
        if (spent >= timeout_ms) return false;
        const u64 left = timeout_ms - spent;
        g_wait.wait_until_for(&has_senses, nullptr, left < POLL_SLICE_MS ? left : POLL_SLICE_MS);
    }
}

static bool silent_until(u64 ns) { return g_ansi.pending() && ns > g_ansi_last && ns - g_ansi_last >= ESC_GAP_NS; }

void feed_serial(u8 byte, u64 arrived_ns) {
    Key out[4];
    u64 flags = cpu::irq_save();
    g_ansi_lock.lock();
    u32 n = silent_until(arrived_ns) ? g_ansi.idle(out) : 0;
    n += g_ansi.feed(byte, out + n);
    g_ansi_last = arrived_ns;
    g_ansi_lock.unlock();
    cpu::irq_restore(flags);
    for (u32 i = 0; i < n; ++i) typed(out[i], senseabi::SERIAL_LINE);
}

bool try_read(Key& out) { return pop(out); }

void pump() {
    keyboard::poll();
    serial::poll_rx();
    u64 flags = cpu::irq_save();
    g_ansi_lock.lock();
    Key out[2];
    u32 n = 0;
    if (silent_until(nsclock::now())) n = g_ansi.idle(out);
    g_ansi_lock.unlock();
    cpu::irq_restore(flags);
    for (u32 i = 0; i < n; ++i) typed(out[i], senseabi::SERIAL_LINE);
}

bool read_for(Key& out, u64 timeout_ms) {
    u64 start = nsclock::now();
    for (;;) {
        pump();
        if (pop(out)) return true;
        u64 elapsed = (nsclock::now() - start) / NS_PER_MS;
        if (elapsed >= timeout_ms) return false;
        u64 left = timeout_ms - elapsed;
        g_wait.wait_until_for(&has_data, nullptr, left < POLL_SLICE_MS ? left : POLL_SLICE_MS);
    }
}

void read(Key& out) {
    for (;;) {
        pump();
        if (pop(out)) return;
        g_wait.wait_until_for(&has_data, nullptr, POLL_SLICE_MS);
    }
}

u32 pending() {
    u32 h = __atomic_load_n(&g_head, __ATOMIC_ACQUIRE);
    u32 t = __atomic_load_n(&g_tail, __ATOMIC_ACQUIRE);
    return h - t;
}

u64 dropped() { return g_dropped; }
u64 total() { return g_total; }

void flush() {
    Key k;
    while (pop(k)) {}
}

bool selftest() {
    flush();
    bool ok = true;
    u64 total_before = g_total;
    feed_scancode(0x1E);
    feed_scancode(0x9E);
    feed_scancode(0x2A);
    feed_scancode(0x23);
    feed_scancode(0xAA);
    Key k;
    ok = ok && try_read(k) && k == text_key('a');
    ok = ok && try_read(k) && k == text_key('H', MOD_SHIFT);
    ok = ok && !try_read(k);
    const char seq[] = "\x1b[A\xE2\x82\xB9";
    for (u32 i = 0; seq[i]; ++i) feed_serial(static_cast<u8>(seq[i]), nsclock::now());
    ok = ok && try_read(k) && k == sym_key(Sym::Up);
    ok = ok && try_read(k) && k == text_key(0x20B9);
    ok = ok && !try_read(k);
    ok = ok && g_total == total_before + 4;
    const u64 at = nsclock::now();
    feed_serial(0x1B, at);
    feed_serial('b', at + ESC_GAP_NS);
    ok = ok && try_read(k) && k == sym_key(Sym::Escape);
    ok = ok && try_read(k) && k == text_key('b');
    feed_serial(0x1B, at + 2 * ESC_GAP_NS);
    feed_serial('c', at + 3 * ESC_GAP_NS - 1);
    ok = ok && try_read(k) && k == text_key('c', MOD_ALT);
    ok = ok && !try_read(k);
    for (u32 i = 0; i < CAPACITY + 8; ++i) push(text_key('x'));
    ok = ok && pending() == CAPACITY && g_dropped >= 8;
    flush();
    ok = ok && pending() == 0;
    g_dropped = 0;
    return ok;
}

}
