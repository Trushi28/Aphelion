use core::arch::asm;

macro_rules! numbers {
    ($($name:ident = $value:expr;)*) => { $(pub const $name: u64 = $value;)* };
}

numbers! {
    EXIT = 0; YIELD = 1; GETTID = 2; DEBUG_WRITE = 3;
    THREAD_CREATE = 8; THREAD_EXIT = 9; THREAD_JOIN = 10;
    HANDLE_CLOSE = 11; HANDLE_INFO = 12; HANDLE_NARROW = 13;
    CHANNEL_CREATE = 14; CHANNEL_SEND = 15; CHANNEL_RECV = 16; HANDLE_WAIT = 17;
    VMO_CREATE = 18; VM_MAP = 19; VM_UNMAP = 20; VMO_SIZE = 22;
    FILE_OPEN = 23; FILE_READ = 24; FILE_WRITE = 25; FILE_STAT = 26; FILE_CREATE = 27;
    PIPE_CREATE = 29; PROCESS_CREATE = 30; PROCESS_STATUS = 31; PROCESS_KILL = 32;
    CLOCK = 33; FUTEX_WAIT = 34; FUTEX_WAKE = 35; FILE_UNLINK = 36; FILE_RENAME = 37;
    FILE_RESIZE = 38; DIR_LIST = 39; CLOCK_NS = 40; DIR_ENTRY = 28;
    CORD_CREATE = 46; CORD_FINISH = 47; FILE_LINK = 48; FILE_IDENTITY = 49; MOMENT = 50;
}

pub const PAGE: usize = 4096;
pub const FOREVER: u64 = u64::MAX;
pub const DEBUG_WRITE_MAX: usize = 512;
pub const MAX_IO: usize = 65536;

/// # Safety
/// The arguments must be what the numbered call expects; pointers must be valid for it.
#[inline]
pub unsafe fn call(number: u64, a: [u64; 6]) -> i64 {
    let result: i64;
    unsafe {
        asm!("syscall", inlateout("rax") number as i64 => result, in("rdi") a[0], in("rsi") a[1], in("rdx") a[2],
             in("r10") a[3], in("r8") a[4], in("r9") a[5], lateout("rcx") _, lateout("r11") _, options(nostack));
    }
    result
}

macro_rules! sys {
    ($number:ident $(, $value:expr)*) => {{
        let given = [$($value as u64),*];
        let mut all = [0u64; 6];
        all[..given.len()].copy_from_slice(&given);
        unsafe { $crate::raw::call($crate::raw::$number, all) }
    }};
}
pub(crate) use sys;
