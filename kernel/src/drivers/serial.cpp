#include <cosmos/serial.hpp>
#include <cosmos/cpu.hpp>
#include <cosmos/klog.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/nsclock.hpp>
#include <cosmos/input.hpp>
#include <cosmos/idt.hpp>
#include <cosmos/apic.hpp>
#include <cosmos/whole_text.hpp>

namespace serial {

static constexpr u16 COM1 = 0x3F8;
static constexpr u32 TX_SPINS = 4000000;
static constexpr u32 TX_STUCK_SPINS = 2000;
static constexpr u32 RX_QUEUE = 256;
static constexpr u32 TX_LOCK_SPINS = 50000000;
static constexpr u32 RX_DRAIN_LIMIT = 64;
static constexpr u32 ISR_ROUNDS = 8;
static constexpr u32 TX_BURST = 14;
static constexpr u32 LATE = 8192;
static constexpr u32 SENT = 1u << 31;

static bool g_present = false;
static bool g_rx_irq = false;
static u64 g_rx_bytes = 0;
static u64 g_tx_drops = 0;
static u64 g_between = 0;
static bool g_only_noted = false;
static volatile bool g_tx_stuck = false;
static u8 g_tx_status = 0;
static u32 g_tx_burst = 1;
static u32 g_tx_room = 0;
static cpu::Spinlock g_rx_lock;
static bool g_writing = false;
static char g_late[LATE];
static u32 g_late_head = 0;
static u32 g_late_tail = 0;
static char g_cut[whole_text::LONGEST];
static u32 g_cut_bytes = 0;

struct Arrival {
    u64 ns;
    u8 byte;
};

static Arrival g_rx_queue[RX_QUEUE];
static u32 g_rx_head = 0;
static u32 g_rx_tail = 0;

void init() {
    cpu::out8(COM1 + 7, 0xA5);
    u8 a = cpu::in8(COM1 + 7);
    cpu::out8(COM1 + 7, 0x5A);
    u8 b = cpu::in8(COM1 + 7);
    g_present = a == 0xA5 && b == 0x5A && cpu::in8(COM1 + 5) != 0xFF;
    if (!g_present) return;
    cpu::g_last_words = &enter_panic;

    cpu::out8(COM1 + 1, 0x00);
    cpu::out8(COM1 + 3, 0x80);
    cpu::out8(COM1 + 0, 0x01);
    cpu::out8(COM1 + 1, 0x00);
    cpu::out8(COM1 + 3, 0x03);
    cpu::out8(COM1 + 2, 0xC7);
    g_tx_burst = (cpu::in8(COM1 + 2) & 0xC0) == 0xC0 ? TX_BURST : 1;
    g_tx_room = 0;
    cpu::out8(COM1 + 4, 0x0B);
    for (u32 i = 0; i < RX_DRAIN_LIMIT && (cpu::in8(COM1 + 5) & 0x01); ++i) cpu::in8(COM1);
}

bool present() { return g_present; }
bool rx_irq_enabled() { return g_rx_irq; }
u64 rx_bytes() { return g_rx_bytes; }
u64 tx_drops() { return g_tx_drops; }
u64 lines_between() { return __atomic_load_n(&g_between, __ATOMIC_RELAXED); }

static bool wait_tx() {
    u32 limit = g_tx_stuck ? TX_STUCK_SPINS : TX_SPINS;
    for (u32 spins = 0; spins < limit; ++spins) {
        g_tx_status = cpu::in8(COM1 + 5);
        if (g_tx_status & 0x20) {
            g_tx_stuck = false;
            return true;
        }
        cpu::io_wait();
    }
    g_tx_stuck = true;
    ++g_tx_drops;
    return false;
}

static bool room_tx() {
    if (g_tx_room) return true;
    if (!wait_tx()) return false;
    g_tx_room = g_tx_burst;
    return true;
}

static void emit(char c) {
    if (!g_present) return;
    if (c == '\n') {
        if (!room_tx()) return;
        --g_tx_room;
        cpu::out8(COM1, '\r');
    }
    if (!room_tx()) return;
    --g_tx_room;
    cpu::out8(COM1, static_cast<u8>(c));
}

static cpu::Spinlock g_tx_lock;

struct TxGuard {
    u64 flags;
    bool held;
    TxGuard() {
        flags = cpu::irq_save();
        held = false;
        for (u32 spins = 0; spins < TX_LOCK_SPINS; ++spins) {
            if (!__atomic_exchange_n(&g_tx_lock.locked, 1, __ATOMIC_ACQUIRE)) {
                held = true;
                break;
            }
            asm volatile("pause");
        }
    }
    ~TxGuard() {
        if (held) g_tx_lock.unlock();
        cpu::irq_restore(flags);
    }
};

static void putc_raw(char c) {
    klog::put(c);
    if (g_only_noted) return;
    if (c == '\n') __atomic_add_fetch(&g_between, 1ull, __ATOMIC_RELAXED);
    if (g_writing && g_late_head - g_late_tail < LATE) g_late[g_late_head++ % LATE] = c;
    else emit(c);
}

static void write_raw(const char* s) { while (*s) putc_raw(*s++); }

void putc(char c) {
    TxGuard guard;
    putc_raw(c);
}

static void collect_rx() {
    for (u32 n = 0; n < RX_DRAIN_LIMIT && g_rx_head - g_rx_tail < RX_QUEUE; ++n) {
        u8 lsr = cpu::in8(COM1 + 5);
        if (lsr == 0xFF || !(lsr & 0x01)) return;
        u8 byte = cpu::in8(COM1);
        if (lsr & 0x0E) continue;
        ++g_rx_bytes;
        g_rx_queue[g_rx_head++ % RX_QUEUE] = { nsclock::now(), byte };
    }
}

static void hand_on_rx() {
    while (g_rx_tail != g_rx_head) {
        const Arrival a = g_rx_queue[g_rx_tail++ % RX_QUEUE];
        input::feed_serial(a.byte, a.ns);
    }
}

static void collect_if_free() {
    if (__atomic_exchange_n(&g_rx_lock.locked, 1, __ATOMIC_ACQUIRE)) return;
    collect_rx();
    g_rx_lock.unlock();
}

static void enter_writing() {
    for (;;) {
        {
            TxGuard guard;
            if (!g_writing) {
                g_writing = true;
                return;
            }
        }
        orbital::yield();
    }
}

static bool leave_writing() {
    TxGuard guard;
    for (u32 sent = 0; g_late_tail != g_late_head; ++sent) {
        if (sent == TX_BURST) return false;
        emit(g_late[g_late_tail++ % LATE]);
    }
    g_writing = false;
    return true;
}

static u32 send_burst(const char* s, u32 n, bool* returned) {
    TxGuard guard;
    if (g_tx_room == 0) {
        g_tx_status = cpu::in8(COM1 + 5);
        if (g_rx_irq && (g_tx_status & 0x01)) collect_if_free();
        if (!(g_tx_status & 0x20)) return 0;
        g_tx_stuck = false;
        g_tx_room = g_tx_burst;
    }
    char burst[TX_BURST];
    u32 count = 0, taken = 0;
    while (count < g_tx_room && taken < n) {
        *returned = s[taken] == '\n' && !*returned;
        burst[count++] = *returned ? '\r' : s[taken++];
    }
    cpu::out8_string(COM1, burst, count);
    g_tx_room -= count;
    return count ? taken | SENT : 0;
}

static void send(const char* s, u32 n) {
    bool returned = false;
    u32 spins = 0;
    for (u32 i = 0; i < n;) {
        const u32 sent = send_burst(s + i, n - i, &returned);
        if (sent) {
            i += sent & ~SENT;
            spins = 0;
            continue;
        }
        cpu::io_wait();
        if (++spins < (g_tx_stuck ? TX_STUCK_SPINS : TX_SPINS)) continue;
        g_tx_stuck = true;
        ++g_tx_drops;
        returned = false;
        spins = 0;
        ++i;
    }
}

/* What the text ends with may be half a sequence. It waits for the other half, so that a line of the kernel cannot come between. */
static void send_whole(const char* s, u32 n) {
    while (n && g_cut_bytes) {
        if (g_cut_bytes == sizeof(g_cut)) {
            send(g_cut, g_cut_bytes);
            g_cut_bytes = 0;
            break;
        }
        g_cut[g_cut_bytes++] = *s++;
        --n;
        const u32 left = whole_text::cut_off(g_cut, g_cut_bytes);
        if (left == g_cut_bytes) continue;
        send(g_cut, g_cut_bytes - left);
        __builtin_memmove(g_cut, g_cut + g_cut_bytes - left, left);
        g_cut_bytes = left;
    }
    if (!n) return;
    const u32 left = whole_text::cut_off(s, n);
    send(s, n - left);
    __builtin_memcpy(g_cut, s + n - left, left);
    g_cut_bytes = left;
}

void console_write(const char* s, u32 n) {
    if (g_present && n) {
        enter_writing();
        send_whole(s, n);
        while (!leave_writing()) {}
    }
    if (g_rx_irq) poll_rx();
}

/* Other cores write into the log all the time, so it is read from where it ended before the line was written. */
static bool in_log(u64 from, const char* what) {
    const u64 end = klog::tail();
    u32 met = 0;
    char part[64];
    while (what[met] && from < end) {
        const u32 n = klog::read(from, part, sizeof(part));
        for (u32 i = 0; i < n && what[met]; ++i) met = part[i] == what[met] ? met + 1 : part[i] == what[0] ? 1 : 0;
    }
    return !what[met];
}

bool selftest() {
    constexpr char LINE[] = "[serial] this line waited for its turn\n";
    if (!g_present) return true;
    enter_writing();
    bool waited = false;
    {
        TxGuard guard;
        const u32 from = g_late_head, room = LATE - (from - g_late_tail);
        write_raw(LINE);
        waited = g_late_head - from == (room < sizeof(LINE) - 1 ? room : sizeof(LINE) - 1);
    }
    while (!leave_writing()) {}
    constexpr char NOTE[] = "[serial] this line is only in the log";
    const u64 before = klog::tail();
    note("%s\n", NOTE);
    return waited && in_log(before, NOTE);
}

void enter_panic() {
    TxGuard guard;
    while (g_late_tail != g_late_head) emit(g_late[g_late_tail++ % LATE]);
    g_writing = g_only_noted = false;
}

void finish() {
    enter_panic();
    if (!g_present) return;
    const u32 limit = g_tx_stuck ? TX_STUCK_SPINS : TX_SPINS;
    for (u32 spins = 0; spins < limit && (cpu::in8(COM1 + 5) & 0x60) != 0x60; ++spins) cpu::io_wait();
}

void write(const char* s) {
    TxGuard guard;
    write_raw(s);
}

void writeln(const char* s) {
    TxGuard guard;
    write_raw(s);
    putc_raw('\n');
}

static void drain_rx() {
    collect_rx();
    hand_on_rx();
}

static void rx_isr(idt::Frame*) {
    g_rx_lock.lock();
    for (u32 i = 0; i < ISR_ROUNDS; ++i) {
        u8 iir = cpu::in8(COM1 + 2);
        if (iir & 0x01) break;
        cpu::in8(COM1 + 6);
        drain_rx();
    }
    g_rx_lock.unlock();
    apic::eoi();
}

bool enable_rx_irq(u8 vector) {
    if (!g_present) return false;
    idt::set_handler(vector, &rx_isr);
    cpu::out8(COM1 + 4, 0x0B);
    cpu::out8(COM1 + 1, 0x01);
    g_rx_irq = true;
    return true;
}

void poll_rx() {
    if (!g_present) return;
    u64 flags = cpu::irq_save();
    g_rx_lock.lock();
    drain_rx();
    g_rx_lock.unlock();
    cpu::irq_restore(flags);
}

static void put_uint(u64 v, u32 base, bool upper, u32 width = 0, bool zero = false) {
    char buf[32];
    const char* digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    int i = 0;
    if (v == 0) buf[i++] = '0';
    while (v) { buf[i++] = digits[v % base]; v /= base; }
    for (u32 pad = static_cast<u32>(i); pad < width; ++pad) putc_raw(zero ? '0' : ' ');
    while (i--) putc_raw(buf[i]);
}

static void put_int(i64 v, u32 width = 0, bool zero = false) {
    if (v < 0) { putc_raw('-'); put_uint(static_cast<u64>(-v), 10, false, width > 0 ? width - 1 : 0, zero); }
    else put_uint(static_cast<u64>(v), 10, false, width, zero);
}

static void print_list(const char* fmt, __builtin_va_list ap) {
    for (const char* p = fmt; *p; ++p) {
        if (*p != '%') { putc_raw(*p); continue; }
        bool zero = false;
        u32 width = 0;
        if (*(p + 1) == '0') { zero = true; ++p; }
        while (*(p + 1) >= '0' && *(p + 1) <= '9') width = width * 10 + static_cast<u32>(*++p - '0');
        switch (*++p) {
            case 's': write_raw(__builtin_va_arg(ap, const char*)); break;
            case 'c': putc_raw(static_cast<char>(__builtin_va_arg(ap, int))); break;
            case 'd': put_int(__builtin_va_arg(ap, int), width, zero); break;
            case 'u': put_uint(__builtin_va_arg(ap, unsigned), 10, false, width, zero); break;
            case 'x': put_uint(__builtin_va_arg(ap, unsigned), 16, false, width, zero); break;
            case 'p': write_raw("0x"); put_uint(__builtin_va_arg(ap, u64), 16, false); break;
            case 'l':
                if (*(p + 1) == 'u') { ++p; put_uint(__builtin_va_arg(ap, u64), 10, false, width, zero); }
                else if (*(p + 1) == 'd') { ++p; put_int(__builtin_va_arg(ap, i64), width, zero); }
                else if (*(p + 1) == 'x') { ++p; put_uint(__builtin_va_arg(ap, u64), 16, false, width, zero); }
                break;
            case '%': putc_raw('%'); break;
            default: putc_raw('%'); putc_raw(*p); break;
        }
    }
}

void printf(const char* fmt, ...) {
    TxGuard guard;
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    print_list(fmt, ap);
    __builtin_va_end(ap);
}

void note(const char* fmt, ...) {
    TxGuard guard;
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    g_only_noted = true;
    print_list(fmt, ap);
    g_only_noted = false;
    __builtin_va_end(ap);
}

}
