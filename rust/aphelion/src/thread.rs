use crate::error::{Result, check};
use crate::heap::{map, unmap};
use crate::raw::sys;
use alloc::boxed::Box;
use alloc::sync::Arc;
use core::mem::ManuallyDrop;

use crate::sync::Mutex;

pub const STACK: usize = 256 * 1024;

struct Work {
    run: Box<dyn FnOnce() + Send>,
}

pub struct Thread<T> {
    id: u64,
    stack: usize,
    answer: Arc<Mutex<Option<T>>>,
}

core::arch::global_asm!(
    ".text",
    ".type aphelion_thread,@function",
    "aphelion_thread:",
    "xorl %ebp, %ebp",
    "andq $-16, %rsp",
    "call {go}",
    "ud2",
    ".size aphelion_thread, .-aphelion_thread",
    go = sym go,
    options(att_syntax)
);

unsafe extern "C" {
    fn aphelion_thread(work: u64);
}

extern "C" fn go(work: *mut Work) -> ! {
    let work = unsafe { Box::from_raw(work) };
    (work.run)();
    loop {
        let _ = sys!(THREAD_EXIT, 0);
    }
}

pub fn spawn<T: Send + 'static>(run: impl FnOnce() -> T + Send + 'static) -> Result<Thread<T>> {
    let answer = Arc::new(Mutex::new(None));
    let slot = answer.clone();
    let run = Box::new(move || {
        let value = run();
        *slot.lock() = Some(value);
    });
    let stack = map(STACK)?;
    let work = Box::into_raw(Box::new(Work { run }));
    let entry = aphelion_thread as unsafe extern "C" fn(u64);
    match check(sys!(THREAD_CREATE, entry as usize, stack + STACK - 16, work)) {
        Ok(id) => Ok(Thread { id, stack, answer }),
        Err(e) => {
            drop(unsafe { Box::from_raw(work) });
            unmap(stack, STACK);
            Err(e)
        }
    }
}

impl<T> Thread<T> {
    pub fn id(&self) -> u64 {
        self.id
    }

    pub fn join(self) -> Result<T> {
        let me = ManuallyDrop::new(self);
        let answer = unsafe { core::ptr::read(&me.answer) };
        check(sys!(THREAD_JOIN, me.id))?;
        unmap(me.stack, STACK);
        let value = answer.lock().take();
        value.ok_or(crate::Error::Cancelled)
    }
}

pub fn current() -> u64 {
    sys!(GETTID) as u64
}

pub fn give_way() {
    let _ = sys!(YIELD);
}
