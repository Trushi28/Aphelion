use crate::error::{Error, Result, check};
use crate::handle::{Handle, Ready};
use crate::raw::{DEBUG_WRITE_MAX, sys};
use crate::sync::Mutex;
use alloc::vec::Vec;
use core::fmt;

#[derive(Debug)]
pub struct Stream(pub Handle);

pub fn pipe(bytes: usize) -> Result<(Stream, Stream)> {
    let mut ends = [0u64; 2];
    check(sys!(PIPE_CREATE, bytes, ends.as_mut_ptr()))?;
    let [read, write] = ends.map(|raw| Stream(unsafe { Handle::from_raw(raw) }));
    Ok((read, write))
}

impl Stream {
    pub fn read(&self, to: &mut [u8]) -> Result<usize> {
        loop {
            match check(sys!(FILE_READ, self.0.raw(), 0, to.as_mut_ptr(), to.len())) {
                Err(Error::NotReady) => self.0.wait(Ready::READABLE, None)?,
                other => return other.map(|n| n as usize),
            };
        }
    }

    pub fn try_read(&self, to: &mut [u8]) -> Result<usize> {
        check(sys!(FILE_READ, self.0.raw(), 0, to.as_mut_ptr(), to.len())).map(|n| n as usize)
    }

    pub fn try_write(&self, bytes: &[u8]) -> Result<usize> {
        check(sys!(FILE_WRITE, self.0.raw(), 0, bytes.as_ptr(), bytes.len())).map(|n| n as usize)
    }

    pub fn read_to_end(&self) -> Result<Vec<u8>> {
        let mut all = Vec::new();
        let mut part = [0u8; 4096];
        loop {
            match self.read(&mut part)? {
                0 => return Ok(all),
                n => all.extend_from_slice(&part[..n]),
            }
        }
    }

    pub fn write_all(&self, mut bytes: &[u8]) -> Result<()> {
        while !bytes.is_empty() {
            match check(sys!(FILE_WRITE, self.0.raw(), 0, bytes.as_ptr(), bytes.len())) {
                Err(Error::NotReady) => {
                    self.0.wait(Ready::WRITABLE, None)?;
                }
                Ok(0) => return Err(Error::Closed),
                other => bytes = &bytes[other? as usize..],
            }
        }
        Ok(())
    }
}

pub(crate) enum Sink {
    Log,
    Nowhere,
    Stream(Stream),
    File(crate::file::File),
    SameAsOut,
}

impl Sink {
    fn write(&self, bytes: &[u8]) -> Result<()> {
        match self {
            Sink::Nowhere | Sink::SameAsOut => Ok(()),
            Sink::Stream(s) => s.write_all(bytes),
            Sink::File(f) => f.append(bytes),
            Sink::Log => bytes.chunks(DEBUG_WRITE_MAX).try_for_each(|part| check(sys!(DEBUG_WRITE, part.as_ptr(), part.len())).map(drop)),
        }
    }
}

pub(crate) static OUT: Mutex<Sink> = Mutex::new(Sink::Log);
pub(crate) static ERRORS: Mutex<Sink> = Mutex::new(Sink::SameAsOut);

pub fn write_out(bytes: &[u8]) -> Result<()> {
    OUT.lock().write(bytes)
}

/// The place this program writes to, for handing it to another program.
pub fn share_out() -> Result<Stream> {
    match &*OUT.lock() {
        Sink::Stream(s) => s.0.narrow(s.0.rights()?).map(Stream),
        _ => Err(Error::NotFound),
    }
}

pub fn write_error(bytes: &[u8]) -> Result<()> {
    let errors = ERRORS.lock();
    if matches!(*errors, Sink::SameAsOut) { write_out(bytes) } else { errors.write(bytes) }
}

#[doc(hidden)]
pub fn print(error: bool, text: fmt::Arguments<'_>) {
    let text = alloc::fmt::format(text);
    let _ = if error { write_error(text.as_bytes()) } else { write_out(text.as_bytes()) };
}

#[macro_export]
macro_rules! print {
    ($($text:tt)*) => { $crate::io::print(false, ::core::format_args!($($text)*)) };
}

#[macro_export]
macro_rules! println {
    () => { $crate::print!("\n") };
    ($($text:tt)*) => { $crate::print!("{}\n", ::core::format_args!($($text)*)) };
}

#[macro_export]
macro_rules! eprintln {
    ($($text:tt)*) => { $crate::io::print(true, ::core::format_args!("{}\n", ::core::format_args!($($text)*))) };
}
