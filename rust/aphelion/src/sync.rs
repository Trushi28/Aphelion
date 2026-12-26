use crate::error::Error;
use crate::handle::milliseconds;
use crate::raw::sys;
use core::cell::UnsafeCell;
use core::ops::{Deref, DerefMut};
use core::sync::atomic::{AtomicU32, Ordering::*};
use core::time::Duration;

pub fn wait_while(word: &AtomicU32, value: u32, limit: Option<Duration>) -> bool {
    let code = sys!(FUTEX_WAIT, word.as_ptr(), value, milliseconds(limit));
    Error::from_code(code) != Error::TimedOut
}

pub fn wake(word: &AtomicU32, count: u32) {
    let _ = sys!(FUTEX_WAKE, word.as_ptr(), count);
}

const FREE: u32 = 0;
const HELD: u32 = 1;
const WANTED: u32 = 2;

pub(crate) struct Lock(AtomicU32);

impl Lock {
    pub(crate) const fn new() -> Lock {
        Lock(AtomicU32::new(FREE))
    }

    pub(crate) fn lock(&self) {
        if self.0.compare_exchange(FREE, HELD, Acquire, Relaxed).is_ok() {
            return;
        }
        while self.0.swap(WANTED, Acquire) != FREE {
            wait_while(&self.0, WANTED, None);
        }
    }

    pub(crate) fn unlock(&self) {
        if self.0.swap(FREE, Release) == WANTED {
            wake(&self.0, 1);
        }
    }
}

pub struct Mutex<T: ?Sized> {
    lock: Lock,
    value: UnsafeCell<T>,
}

unsafe impl<T: ?Sized + Send> Send for Mutex<T> {}
unsafe impl<T: ?Sized + Send> Sync for Mutex<T> {}

impl<T> Mutex<T> {
    pub const fn new(value: T) -> Mutex<T> {
        Mutex { lock: Lock::new(), value: UnsafeCell::new(value) }
    }

    pub fn into_inner(self) -> T {
        self.value.into_inner()
    }
}

impl<T: ?Sized> Mutex<T> {
    pub fn lock(&self) -> Guard<'_, T> {
        self.lock.lock();
        Guard { mutex: self, stay: core::marker::PhantomData }
    }
}

pub struct Guard<'a, T: ?Sized> {
    mutex: &'a Mutex<T>,
    stay: core::marker::PhantomData<*const ()>,
}

unsafe impl<T: ?Sized + Sync> Sync for Guard<'_, T> {}

impl<T: ?Sized> Deref for Guard<'_, T> {
    type Target = T;
    fn deref(&self) -> &T {
        unsafe { &*self.mutex.value.get() }
    }
}

impl<T: ?Sized> DerefMut for Guard<'_, T> {
    fn deref_mut(&mut self) -> &mut T {
        unsafe { &mut *self.mutex.value.get() }
    }
}

impl<T: ?Sized> Drop for Guard<'_, T> {
    fn drop(&mut self) {
        self.mutex.lock.unlock();
    }
}

pub struct Signal(AtomicU32);

impl Signal {
    pub const fn new() -> Signal {
        Signal(AtomicU32::new(0))
    }

    pub fn wait<'a, T: ?Sized>(&self, guard: Guard<'a, T>, limit: Option<Duration>) -> (Guard<'a, T>, bool) {
        let mutex = guard.mutex;
        let seen = self.0.load(Relaxed);
        drop(guard);
        let woken = wait_while(&self.0, seen, limit);
        (mutex.lock(), woken)
    }

    pub fn one(&self) {
        self.0.fetch_add(1, Relaxed);
        wake(&self.0, 1);
    }

    pub fn all(&self) {
        self.0.fetch_add(1, Relaxed);
        wake(&self.0, u32::MAX >> 1);
    }
}

impl Default for Signal {
    fn default() -> Signal {
        Signal::new()
    }
}
