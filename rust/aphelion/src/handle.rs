use crate::error::{Error, Result, check};
use crate::raw::{FOREVER, sys};
use core::ops::BitOr;
use core::time::Duration;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Rights(pub u16);

impl Rights {
    pub const READ: Rights = Rights(1);
    pub const WRITE: Rights = Rights(1 << 1);
    pub const APPEND: Rights = Rights(1 << 2);
    pub const ENUMERATE: Rights = Rights(1 << 3);
    pub const CREATE: Rights = Rights(1 << 4);
    pub const UNLINK: Rights = Rights(1 << 5);
    pub const RENAME: Rights = Rights(1 << 6);
    /// To keep and forget moments of a whole disk.
    pub const FREEZE: Rights = Rights(1 << 7);
    pub const DELEGATE: Rights = Rights(1 << 8);
    pub const EXECUTE: Rights = Rights(1 << 9);

    pub const fn without(self, other: Rights) -> Rights {
        Rights(self.0 & !other.0)
    }

    pub const fn has(self, other: Rights) -> bool {
        self.0 & other.0 == other.0
    }
}

impl BitOr for Rights {
    type Output = Rights;
    fn bitor(self, other: Rights) -> Rights {
        Rights(self.0 | other.0)
    }
}

#[derive(Debug, PartialEq, Eq)]
pub struct Handle(u64);

impl Handle {
    /// # Safety
    /// `raw` must be a live handle that nothing else will close.
    pub unsafe fn from_raw(raw: u64) -> Handle {
        Handle(raw)
    }

    pub fn raw(&self) -> u64 {
        self.0
    }

    pub fn into_raw(self) -> u64 {
        let raw = self.0;
        core::mem::forget(self);
        raw
    }

    pub fn rights(&self) -> Result<Rights> {
        check(sys!(HANDLE_INFO, self.0)).map(|info| Rights(info as u16))
    }

    pub(crate) fn subtype(&self) -> Option<u8> {
        check(sys!(HANDLE_INFO, self.0)).ok().map(|info| (info >> 24) as u8)
    }

    pub fn narrow(&self, rights: Rights) -> Result<Handle> {
        let mut out = 0u64;
        check(sys!(HANDLE_NARROW, self.0, rights.0, &raw mut out))?;
        Ok(Handle(out))
    }

    pub fn wait(&self, want: Ready, limit: Option<Duration>) -> Result<Ready> {
        let mut one = [Watch::new(self, want)];
        wait_any(&mut one, limit)?;
        Ok(one[0].got())
    }
}

impl Drop for Handle {
    fn drop(&mut self) {
        let _ = sys!(HANDLE_CLOSE, self.0);
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Ready(pub u32);

impl Ready {
    pub const READABLE: Ready = Ready(1);
    pub const WRITABLE: Ready = Ready(2);
    pub const HANGUP: Ready = Ready(4);

    pub const fn has(self, other: Ready) -> bool {
        self.0 & other.0 != 0
    }
}

impl BitOr for Ready {
    type Output = Ready;
    fn bitor(self, other: Ready) -> Ready {
        Ready(self.0 | other.0)
    }
}

#[repr(C)]
pub struct Watch<'a> {
    handle: u64,
    want: u32,
    got: u32,
    life: core::marker::PhantomData<&'a Handle>,
}

impl<'a> Watch<'a> {
    pub fn new(handle: &'a Handle, want: Ready) -> Watch<'a> {
        Watch { handle: handle.0, want: want.0, got: 0, life: core::marker::PhantomData }
    }

    pub fn got(&self) -> Ready {
        Ready(self.got)
    }
}

pub(crate) fn milliseconds(limit: Option<Duration>) -> u64 {
    match limit {
        None => FOREVER,
        Some(d) => u64::try_from(d.as_nanos().div_ceil(1_000_000)).unwrap_or(FOREVER - 1).min(FOREVER - 1),
    }
}

pub fn wait_any(entries: &mut [Watch<'_>], limit: Option<Duration>) -> Result<usize> {
    if entries.is_empty() {
        return Err(Error::Invalid);
    }
    check(sys!(HANDLE_WAIT, entries.as_mut_ptr(), entries.len(), milliseconds(limit))).map(|n| n as usize)
}
