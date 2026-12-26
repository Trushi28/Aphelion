use crate::error::{Result, check};
use crate::handle::Handle;
use crate::raw::{PAGE, sys};
use crate::sync::Lock;
use core::alloc::{GlobalAlloc, Layout};
use core::cell::UnsafeCell;
use core::ptr::null_mut;

const SMALLEST: usize = 4;
const LARGEST: usize = 15;
const CLASSES: usize = LARGEST - SMALLEST + 1;
const CHUNK: usize = 256 * 1024;

struct Shelf {
    free: [*mut u8; CLASSES],
    at: usize,
    end: usize,
}

pub struct Heap {
    lock: Lock,
    shelf: UnsafeCell<Shelf>,
}

unsafe impl Sync for Heap {}

#[cfg(not(test))]
pub(crate) fn map(bytes: usize) -> Result<usize> {
    let pages = bytes.div_ceil(PAGE);
    let mut raw = 0u64;
    check(sys!(VMO_CREATE, pages, 0, &raw mut raw))?;
    let object = unsafe { Handle::from_raw(raw) };
    check(sys!(VM_MAP, object.raw(), 0, 0, pages, 3)).map(|at| at as usize)
}

#[cfg(not(test))]
pub(crate) fn unmap(at: usize, bytes: usize) {
    let _ = sys!(VM_UNMAP, at, bytes.div_ceil(PAGE));
}

fn class_of(layout: Layout) -> Option<usize> {
    let bytes = layout.size().max(layout.align()).max(1 << SMALLEST).checked_next_power_of_two()?;
    let class = bytes.trailing_zeros() as usize;
    (class <= LARGEST).then_some(class - SMALLEST)
}

impl Heap {
    pub const fn new() -> Heap {
        Heap { lock: Lock::new(), shelf: UnsafeCell::new(Shelf { free: [null_mut(); CLASSES], at: 0, end: 0 }) }
    }
}

impl Shelf {
    fn give(&mut self, block: *mut u8, class: usize) {
        unsafe { block.cast::<*mut u8>().write(self.free[class]) };
        self.free[class] = block;
    }

    fn take(&mut self, class: usize) -> *mut u8 {
        let block = self.free[class];
        if !block.is_null() {
            self.free[class] = unsafe { block.cast::<*mut u8>().read() };
            return block;
        }
        let bytes = 1usize << (class + SMALLEST);
        if bytes > self.end - self.at.next_multiple_of(bytes).min(self.end) {
            let Ok(fresh) = map(CHUNK) else { return null_mut() };
            self.shelve_rest();
            self.at = fresh;
            self.end = fresh + CHUNK;
        }
        while !self.at.is_multiple_of(bytes) {
            self.shelve_one();
        }
        let block = self.at as *mut u8;
        self.at += bytes;
        block
    }

    fn shelve_one(&mut self) {
        let class = (self.at.trailing_zeros() as usize).min((self.end - self.at).ilog2() as usize).min(LARGEST);
        let block = self.at as *mut u8;
        self.at += 1 << class;
        self.give(block, class - SMALLEST);
    }

    fn shelve_rest(&mut self) {
        while self.at < self.end {
            self.shelve_one();
        }
    }
}

unsafe impl GlobalAlloc for Heap {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        match class_of(layout) {
            Some(class) => {
                self.lock.lock();
                let block = unsafe { &mut *self.shelf.get() }.take(class);
                self.lock.unlock();
                block
            }
            None if layout.align() > PAGE => null_mut(),
            None => map(layout.size()).map_or(null_mut(), |at| at as *mut u8),
        }
    }

    unsafe fn dealloc(&self, block: *mut u8, layout: Layout) {
        match class_of(layout) {
            Some(class) => {
                self.lock.lock();
                unsafe { &mut *self.shelf.get() }.give(block, class);
                self.lock.unlock();
            }
            None => unmap(block as usize, layout.size()),
        }
    }
}

#[cfg(test)]
pub(crate) use tests::{map, unmap};

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::BTreeMap;

    fn pages(bytes: usize) -> std::alloc::Layout {
        std::alloc::Layout::from_size_align(bytes.next_multiple_of(PAGE), PAGE).unwrap()
    }

    pub(crate) fn map(bytes: usize) -> Result<usize> {
        Ok(unsafe { std::alloc::alloc_zeroed(pages(bytes)) } as usize)
    }

    pub(crate) fn unmap(at: usize, bytes: usize) {
        unsafe { std::alloc::dealloc(at as *mut u8, pages(bytes)) }
    }

    #[test]
    fn blocks_are_aligned_apart_and_keep_their_bytes() {
        let heap = Heap::new();
        let mut live: BTreeMap<usize, (Layout, u8)> = BTreeMap::new();
        let mut state = 88172645463325252u64;
        let mut next = |below: usize| {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            state as usize % below
        };
        for round in 0..60_000usize {
            if live.len() > 400 || (next(5) < 2 && !live.is_empty()) {
                let at = *live.keys().nth(next(live.len())).unwrap();
                let (layout, mark) = live.remove(&at).unwrap();
                let bytes = unsafe { core::slice::from_raw_parts(at as *const u8, layout.size()) };
                assert!(bytes.iter().all(|&b| b == mark), "a block changed while it was in use");
                unsafe { heap.dealloc(at as *mut u8, layout) };
                continue;
            }
            let top = 1 << (1 + next(17));
            let layout = Layout::from_size_align(1 + next(top), 1 << next(13)).unwrap();
            let at = unsafe { heap.alloc(layout) } as usize;
            assert!(at != 0 && at.is_multiple_of(layout.align()));
            if let Some((&before, (l, _))) = live.range(..=at).next_back() {
                assert!(before + l.size() <= at, "two blocks overlap");
            }
            if let Some((&after, _)) = live.range(at..).next() {
                assert!(at + layout.size() <= after, "two blocks overlap");
            }
            unsafe { core::ptr::write_bytes(at as *mut u8, round as u8, layout.size()) };
            live.insert(at, (layout, round as u8));
        }
    }

    #[test]
    fn a_freed_block_is_used_again() {
        let heap = Heap::new();
        let layout = Layout::from_size_align(100, 8).unwrap();
        let first = unsafe { heap.alloc(layout) };
        unsafe { heap.dealloc(first, layout) };
        assert_eq!(first, unsafe { heap.alloc(layout) });
    }
}
