use crate::error::{Error, Result, check};
use crate::handle::{Handle, Ready};
use crate::raw::sys;

pub const WHOLE: u64 = 1;
pub const POLITE: u64 = 2;
pub const OTHER_POLITE: u64 = 4;
pub const MOST: usize = 65536;
const SUBTYPE: u8 = 5;
const BROKEN: u32 = 8;

/// One end of a two-way line between two programs.
#[derive(Debug)]
pub struct Cord(pub Handle);

impl Cord {
    pub fn pair(bytes: usize, flags: u64) -> Result<(Cord, Cord)> {
        let mut ends = [0u64; 2];
        check(sys!(CORD_CREATE, bytes, flags, ends.as_mut_ptr()))?;
        let [a, b] = ends.map(|raw| Cord(unsafe { Handle::from_raw(raw) }));
        Ok((a, b))
    }

    pub fn from_handle(handle: Handle) -> Option<Cord> {
        (handle.subtype() == Some(SUBTYPE)).then_some(Cord(handle))
    }

    pub fn try_read(&self, to: &mut [u8]) -> Result<usize> {
        check(sys!(FILE_READ, self.0.raw(), 0, to.as_mut_ptr(), to.len())).map(|n| n as usize)
    }

    pub fn try_write(&self, bytes: &[u8]) -> Result<usize> {
        check(sys!(FILE_WRITE, self.0.raw(), 0, bytes.as_ptr(), bytes.len())).map(|n| n as usize)
    }

    /// Waits for something to read; 0 means the other side has said everything.
    pub fn read(&self, to: &mut [u8]) -> Result<usize> {
        loop {
            match self.try_read(to) {
                Err(Error::NotReady) => self.0.wait(Ready::READABLE, None)?,
                other => return other,
            };
        }
    }

    pub fn write_all(&self, mut bytes: &[u8]) -> Result<()> {
        while !bytes.is_empty() {
            match self.try_write(&bytes[..bytes.len().min(MOST)]) {
                Err(Error::NotReady) => {
                    self.0.wait(Ready::WRITABLE, None)?;
                }
                other => bytes = &bytes[other?..],
            }
        }
        Ok(())
    }

    /// Nothing more will be said from this side; the other side may go on.
    pub fn finish(&self) -> Result<()> {
        check(sys!(CORD_FINISH, self.0.raw(), 0)).map(drop)
    }

    /// Whether the line was broken rather than ended.
    pub fn is_cut(&self) -> bool {
        crate::file::stream_flags(&self.0) & BROKEN != 0
    }

    /// Ends both directions in a way the other side can tell from an ordinary end.
    pub fn cut(&self) -> Result<()> {
        check(sys!(CORD_FINISH, self.0.raw(), 1)).map(drop)
    }
}
