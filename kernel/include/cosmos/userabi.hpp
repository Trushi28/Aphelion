#pragma once
#include <cosmos/types.hpp>

namespace userabi {

constexpr u64 SYS_EXIT = 0;
constexpr u64 SYS_YIELD = 1;
constexpr u64 SYS_GETTID = 2;
constexpr u64 SYS_DEBUG_WRITE = 3;
constexpr u64 SYS_SET_GS_BASE = 4;
constexpr u64 SYS_GET_GS_BASE = 5;
constexpr u64 SYS_SET_FS_BASE = 6;
constexpr u64 SYS_GET_FS_BASE = 7;
constexpr u64 SYS_THREAD_CREATE = 8;
constexpr u64 SYS_THREAD_EXIT = 9;
constexpr u64 SYS_THREAD_JOIN = 10;
constexpr u64 SYS_HANDLE_CLOSE = 11;
constexpr u64 SYS_HANDLE_INFO = 12;
constexpr u64 SYS_HANDLE_NARROW = 13;
constexpr u64 SYS_CHANNEL_CREATE = 14;
constexpr u64 SYS_CHANNEL_SEND = 15;
constexpr u64 SYS_CHANNEL_RECV = 16;
constexpr u64 SYS_HANDLE_WAIT = 17;
constexpr u64 SYS_VMO_CREATE = 18;
constexpr u64 SYS_VM_MAP = 19;
constexpr u64 SYS_VM_UNMAP = 20;
constexpr u64 SYS_VM_PROTECT = 21;
constexpr u64 SYS_VMO_SIZE = 22;
constexpr u64 SYS_FILE_OPEN = 23;
constexpr u64 SYS_FILE_READ = 24;
constexpr u64 SYS_FILE_WRITE = 25;
constexpr u64 SYS_FILE_STAT = 26;
constexpr u64 SYS_FILE_CREATE = 27;
constexpr u64 SYS_DIR_ENTRY = 28;
constexpr u64 SYS_PIPE_CREATE = 29;
constexpr u64 SYS_PROCESS_CREATE = 30;
constexpr u64 SYS_PROCESS_STATUS = 31;
constexpr u64 SYS_PROCESS_KILL = 32;
constexpr u64 SYS_CLOCK = 33;
constexpr u64 SYS_FUTEX_WAIT = 34;
constexpr u64 SYS_FUTEX_WAKE = 35;
constexpr u64 SYS_FILE_UNLINK = 36;
constexpr u64 SYS_FILE_RENAME = 37;
constexpr u64 SYS_FILE_RESIZE = 38;
constexpr u64 SYS_DIR_LIST = 39;
constexpr u64 SYS_CLOCK_NS = 40;
constexpr u64 SYS_TRAP_HOST = 41;
constexpr u64 SYS_TRAP_THREAD = 42;
constexpr u64 SYS_TRAP_RETURN = 43;
constexpr u64 SYS_FILE_SET_TIME = 44;
constexpr u64 SYS_PROCESS_USAGE = 45;
constexpr u64 SYS_CORD_CREATE = 46;
constexpr u64 SYS_CORD_FINISH = 47;
constexpr u64 SYS_FILE_LINK = 48;
constexpr u64 SYS_FILE_IDENTITY = 49;
constexpr u64 SYS_MOMENT = 50;
constexpr u64 SYS_COUNT = 51;

constexpr i64 ERR_NOSYS = -1;
constexpr i64 ERR_FAULT = -2;
constexpr i64 ERR_INVAL = -3;
constexpr i64 ERR_LIMIT = -4;

constexpr u64 DEBUG_WRITE_MAX = 512;
constexpr u64 FUTEX_FOREVER = ~0ull;


constexpr u64 CLOCK_WALL_VALID = 1;
constexpr u64 CLOCK_TSC_USABLE = 2;
constexpr u64 CLOCK_CORES_SHIFT = 8;
constexpr u64 CLOCK_CORES_MASK = 0xFF;
constexpr u64 CLOCK_FLAGS_ALL = CLOCK_WALL_VALID | CLOCK_TSC_USABLE;

struct UsageRecord {
    u64 user_ns;
    u64 kernel_ns;
    u64 thread_user_ns;
    u64 thread_kernel_ns;
};
static_assert(sizeof(UsageRecord) == 32, "the usage record is part of the user ABI");

struct ClockRecord {
    u64 uptime_ms;
    u64 wall_ms;
    u64 tsc_khz;
    u64 flags;
};

static_assert(sizeof(ClockRecord) == 32, "the clock record is part of the user ABI");

constexpr bool tsc_usable(u64 tsc_khz, bool assumed, bool invariant) { return tsc_khz != 0 && !assumed && invariant; }

constexpr i32 FAULT_STATUS_BASE = -256;
constexpr i32 FAULT_STATUS_FLOOR = FAULT_STATUS_BASE - 31;

constexpr i32 fault_status(u64 vector) { return FAULT_STATUS_BASE - static_cast<i32>(vector & 31); }
constexpr bool is_fault_status(i32 status) { return status <= FAULT_STATUS_BASE && status >= FAULT_STATUS_FLOOR; }
constexpr u64 fault_vector(i32 status) { return static_cast<u64>(FAULT_STATUS_BASE - status); }

constexpr i32 STATUS_KILLED = -512;

constexpr u32 MAX_LIVE_THREADS = 40;
constexpr u32 MAX_THREAD_SLOTS = 64;

constexpr u64 USER_LIMIT = 0x0000800000000000ull;
constexpr bool futex_address_ok(u64 address) { return address != 0 && (address & 3) == 0 && address <= USER_LIMIT - 4; }

constexpr u64 CODE_BASE = 0x0000000000400000ull;
constexpr u64 DATA_BASE = 0x0000000000800000ull;
constexpr u64 HIGH_CODE_BASE = 0x00007F8000000000ull;
constexpr u64 DATA_DISTANCE = DATA_BASE - CODE_BASE;
constexpr u64 HIGH_DATA_BASE = HIGH_CODE_BASE + DATA_DISTANCE;
constexpr u64 NARROW_CODE_BASE = 0x000000007A000000ull;
constexpr u64 NARROW_DATA_BASE = NARROW_CODE_BASE + DATA_DISTANCE;
constexpr u64 NARROW_WINDOW = 0x0000000060000000ull;
constexpr u64 STACK_TOP = 0x00007FFFFFF00000ull;
constexpr u32 STACK_PAGES = 8;
constexpr u32 MAX_CODE_PAGES = 512;
constexpr u32 MAX_DATA_PAGES = 512;

constexpr u64 SELECTOR_USER_DATA = 0x1B;
constexpr u64 SELECTOR_USER_CODE = 0x23;
constexpr u64 SELECTOR_USER_CODE32 = 0x2B;
constexpr u64 LOW_LIMIT = 1ull << 32;
constexpr u64 SELECTOR_KERNEL_CODE = 0x08;
constexpr u64 STAR_SYSRET_BASE = 0x13;
constexpr u64 STAR_VALUE = (STAR_SYSRET_BASE << 48) | (SELECTOR_KERNEL_CODE << 32);

constexpr u64 sysret_stack_selector(u64 star) { return ((star >> 48) + 8) & 0xFFFF; }
constexpr u64 sysret_code_selector(u64 star) { return (((star >> 48) + 16) & 0xFFFF) | 3; }

static_assert(sysret_stack_selector(STAR_VALUE) == SELECTOR_USER_DATA, "AMD loads SS from STAR without setting its privilege bits");
static_assert(sysret_code_selector(STAR_VALUE) == SELECTOR_USER_CODE, "sysret must return to the user code selector");

constexpr u64 SYSCALL_FMASK = 0x47700;
constexpr u64 SYSRET_RFLAGS_KEEP = 0xCD5;
constexpr u64 USER_RFLAGS_INITIAL = 0x202;

}
