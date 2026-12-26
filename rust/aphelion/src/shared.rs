use crate::error::{Result, check};
use crate::handle::{Handle, Rights};
use crate::raw::{PAGE, sys};
use core::arch::asm;
use core::sync::atomic::{AtomicU32, AtomicU64};

#[derive(Debug)]
pub struct Shared {
    object: Handle,
    at: usize,
    bytes: usize,
}

unsafe fn carry(to: *mut u8, from: *const u8, bytes: usize) {
    unsafe { asm!("rep movsb", inout("rdi") to => _, inout("rsi") from => _, inout("rcx") bytes => _, options(nostack, preserves_flags)) };
}

impl Shared {
    pub fn new(bytes: usize) -> Result<Shared> {
        let mut raw = 0u64;
        check(sys!(VMO_CREATE, bytes.div_ceil(PAGE), 0, &raw mut raw))?;
        Shared::open(unsafe { Handle::from_raw(raw) })
    }

    pub fn open(object: Handle) -> Result<Shared> {
        let pages = check(sys!(VMO_SIZE, object.raw()))? as usize;
        let at = check(sys!(VM_MAP, object.raw(), 0, 0, pages, 3))? as usize;
        Ok(Shared { object, at, bytes: pages * PAGE })
    }

    pub fn share(&self) -> Result<Handle> {
        self.object.narrow(Rights::READ | Rights::WRITE | Rights::DELEGATE)
    }

    pub fn len(&self) -> usize {
        self.bytes
    }

    pub fn is_empty(&self) -> bool {
        self.bytes == 0
    }

    fn place(&self, at: usize, bytes: usize) -> usize {
        assert!(at <= self.bytes && bytes <= self.bytes - at, "outside the shared memory");
        self.at + at
    }

    pub fn read(&self, at: usize, to: &mut [u8]) {
        let from = self.place(at, to.len()) as *const u8;
        unsafe { carry(to.as_mut_ptr(), from, to.len()) };
    }

    pub fn write(&self, at: usize, from: &[u8]) {
        let to = self.place(at, from.len()) as *mut u8;
        unsafe { carry(to, from.as_ptr(), from.len()) };
    }

    /// All of the memory as pixels. Whoever else has the memory must leave it alone meanwhile, as the words said over a pane make sure of.
    pub fn pixels(&mut self) -> &mut [u32] {
        unsafe { core::slice::from_raw_parts_mut(self.at as *mut u32, self.bytes / 4) }
    }

    pub fn read_pixels(&self, first: usize, to: &mut [u32]) {
        let from = self.place(first * 4, to.len() * 4) as *const u8;
        unsafe { carry(to.as_mut_ptr().cast(), from, to.len() * 4) };
    }

    pub fn share_to_read(&self) -> Result<Handle> {
        self.object.narrow(Rights::READ | Rights::DELEGATE)
    }

    pub fn count(&self, at: usize) -> &AtomicU64 {
        assert!(at.is_multiple_of(8));
        unsafe { AtomicU64::from_ptr(self.place(at, 8) as *mut u64) }
    }

    pub fn word(&self, at: usize) -> &AtomicU32 {
        assert!(at.is_multiple_of(4));
        unsafe { AtomicU32::from_ptr(self.place(at, 4) as *mut u32) }
    }
}

impl Drop for Shared {
    fn drop(&mut self) {
        let _ = sys!(VM_UNMAP, self.at, self.bytes / PAGE);
    }
}

/// Memory another program filled, mapped so that it can only be read. It stays mapped until the program ends.
pub fn seen(object: &Handle) -> Result<&'static [u8]> {
    let pages = check(sys!(VMO_SIZE, object.raw()))? as usize;
    let at = check(sys!(VM_MAP, object.raw(), 0, 0, pages, 1))? as usize;
    Ok(unsafe { core::slice::from_raw_parts(at as *const u8, pages * PAGE) })
}
