#![cfg_attr(not(test), no_std)]

extern crate alloc;

pub mod channel;
pub mod comet;
pub mod cord;
pub mod error;
pub mod file;
pub mod handle;
#[cfg_attr(feature = "hosted", allow(dead_code))]
mod heap;
pub mod io;
pub mod pane;
#[cfg(not(any(test, feature = "hosted")))]
mod memory;
pub mod process;
pub mod raw;
pub mod shared;
pub mod sound;
pub mod start;
pub mod sync;
pub mod thread;
pub mod time;

pub use error::{Error, Result};
pub use handle::{Handle, Ready, Rights, Watch, wait_any};
pub use start::Start;

#[cfg(not(any(test, feature = "hosted")))]
#[global_allocator]
static HEAP: heap::Heap = heap::Heap::new();

#[macro_export]
macro_rules! main {
    ($run:path) => {
        #[unsafe(no_mangle)]
        extern "C" fn aphelion_main(channel: u64) -> i64 {
            $crate::start::enter(channel, $run)
        }
    };
}

pub fn exit(status: i64) -> ! {
    let _ = raw::sys!(EXIT, status);
    loop {
        core::hint::spin_loop();
    }
}

#[cfg(not(any(test, feature = "hosted")))]
#[panic_handler]
fn panic(info: &core::panic::PanicInfo<'_>) -> ! {
    static AGAIN: core::sync::atomic::AtomicBool = core::sync::atomic::AtomicBool::new(false);
    if !AGAIN.swap(true, core::sync::atomic::Ordering::SeqCst) {
        eprintln!("{info}");
    }
    exit(start::PANICKED)
}

#[cfg(not(any(test, feature = "hosted")))]
core::arch::global_asm!(
    ".section .text.start,\"ax\",@progbits",
    ".globl _start",
    ".type _start,@function",
    "_start:",
    "xorl %ebp, %ebp",
    "andq $-16, %rsp",
    "call aphelion_main",
    "movq %rax, %rdi",
    "xorl %eax, %eax",
    "syscall",
    "ud2",
    ".size _start, .-_start",
    ".text",
    options(att_syntax)
);
