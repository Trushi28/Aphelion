use crate::error::{Error, Result, check};
use crate::handle::{Handle, Rights};
use crate::raw::sys;
use alloc::string::String;
use alloc::vec::Vec;
use core::time::Duration;

const AT_END: u64 = u64::MAX;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Kind {
    File,
    Folder,
    Stream,
}

impl Kind {
    fn from_code(code: u32) -> Kind {
        match code {
            0 => Kind::File,
            1 => Kind::Folder,
            _ => Kind::Stream,
        }
    }
}

#[repr(C)]
#[derive(Default)]
struct Record {
    size: u64,
    mtime_ms: u64,
    kind: u32,
    links: u32,
    flags: u32,
    reserved: u32,
}

#[repr(C)]
struct Row {
    size: u64,
    mtime_ms: u64,
    kind: u32,
    name_len: u32,
    name: [u8; 248],
    star: u64,
}

#[derive(Clone, Debug)]
pub struct About {
    pub size: u64,
    pub changed: Duration,
    pub kind: Kind,
    pub names: u32,
    pub read_only: bool,
}

#[derive(Clone, Debug)]
pub struct Entry {
    pub name: String,
    /// Two names with the same number are the same thing.
    pub star: u64,
    pub size: u64,
    pub changed: Duration,
    pub kind: Kind,
}

pub(crate) fn stream_flags(handle: &Handle) -> u32 {
    let mut r = Record::default();
    check(sys!(FILE_STAT, handle.raw(), &raw mut r)).map_or(0, |_| r.flags)
}

pub(crate) fn about(handle: &Handle) -> Result<About> {
    let mut r = Record::default();
    check(sys!(FILE_STAT, handle.raw(), &raw mut r))?;
    Ok(About { size: r.size, changed: Duration::from_millis(r.mtime_ms), kind: Kind::from_code(r.kind), names: r.links, read_only: r.flags & 1 != 0 })
}

pub(crate) fn star(handle: &Handle) -> Result<u64> {
    let mut id = [0u64; 2];
    check(sys!(FILE_IDENTITY, handle.raw(), id.as_mut_ptr()))?;
    Ok(id[0])
}

#[derive(Debug)]
pub struct File(pub Handle);

impl File {
    pub fn about(&self) -> Result<About> {
        about(&self.0)
    }

    pub fn star(&self) -> Result<u64> {
        star(&self.0)
    }

    pub fn read_at(&self, at: u64, to: &mut [u8]) -> Result<usize> {
        check(sys!(FILE_READ, self.0.raw(), at, to.as_mut_ptr(), to.len())).map(|n| n as usize)
    }

    /// Fills all of it, or fails.
    pub fn read_whole(&self, at: u64, to: &mut [u8]) -> Result<()> {
        let mut have = 0;
        while have < to.len() {
            match self.read_at(at + have as u64, &mut to[have..])? {
                0 => return Err(Error::Invalid),
                n => have += n,
            }
        }
        Ok(())
    }

    pub fn write_at(&self, mut at: u64, mut bytes: &[u8]) -> Result<()> {
        while !bytes.is_empty() {
            let n = check(sys!(FILE_WRITE, self.0.raw(), at, bytes.as_ptr(), bytes.len()))?;
            if n == 0 {
                return Err(Error::NoSpace);
            }
            bytes = &bytes[n as usize..];
            at = if at == AT_END { at } else { at + n };
        }
        Ok(())
    }

    pub fn append(&self, bytes: &[u8]) -> Result<()> {
        self.write_at(AT_END, bytes)
    }

    pub fn resize(&self, size: u64) -> Result<()> {
        check(sys!(FILE_RESIZE, self.0.raw(), size)).map(drop)
    }

    pub fn read_all(&self) -> Result<Vec<u8>> {
        let mut all = Vec::new();
        let mut part = [0u8; 4096];
        loop {
            match self.read_at(all.len() as u64, &mut part)? {
                0 => return Ok(all),
                n => all.extend_from_slice(&part[..n]),
            }
        }
    }

    pub fn read_text(&self) -> Result<String> {
        String::from_utf8(self.read_all()?).map_err(|_| Error::NotText)
    }
}

#[derive(Debug)]
pub struct Folder(pub Handle);

impl Folder {
    fn open(&self, path: &str, rights: Rights) -> Result<Handle> {
        let mut out = 0u64;
        check(sys!(FILE_OPEN, self.0.raw(), path.as_ptr(), path.len(), rights.0, &raw mut out))?;
        Ok(unsafe { Handle::from_raw(out) })
    }

    fn make(&self, path: &str, rights: Rights, flags: u64) -> Result<Handle> {
        let mut out = 0u64;
        check(sys!(FILE_CREATE, self.0.raw(), path.as_ptr(), path.len(), rights.0, flags, &raw mut out))?;
        Ok(unsafe { Handle::from_raw(out) })
    }

    pub fn read(&self, path: &str) -> Result<File> {
        self.open(path, Rights::READ).map(File)
    }

    pub fn program(&self, path: &str) -> Result<File> {
        self.open(path, Rights::READ | Rights::EXECUTE | Rights::DELEGATE).map(File)
    }

    pub fn write(&self, path: &str) -> Result<File> {
        let rights = Rights::READ | Rights::WRITE | Rights::APPEND;
        match self.make(path, rights, 0) {
            Err(Error::Exists) => self.open(path, rights).map(File),
            other => other.map(File),
        }
    }

    pub fn create(&self, path: &str) -> Result<File> {
        self.make(path, Rights::READ | Rights::WRITE | Rights::APPEND, 0).map(File)
    }

    pub fn folder(&self, path: &str) -> Result<Folder> {
        self.open(path, self.0.rights()?).map(Folder)
    }

    pub fn share(&self) -> Result<Folder> {
        self.0.narrow(self.0.rights()?).map(Folder)
    }

    pub fn create_folder(&self, path: &str) -> Result<Folder> {
        check(sys!(FILE_CREATE, self.0.raw(), path.as_ptr(), path.len(), 0, 1, 0))?;
        self.folder(path)
    }

    pub fn remove(&self, path: &str) -> Result<()> {
        check(sys!(FILE_UNLINK, self.0.raw(), path.as_ptr(), path.len(), 0)).map(drop)
    }

    pub fn remove_folder(&self, path: &str) -> Result<()> {
        check(sys!(FILE_UNLINK, self.0.raw(), path.as_ptr(), path.len(), 1)).map(drop)
    }

    pub fn rename(&self, from: &str, to: &str, replace: bool) -> Result<()> {
        check(sys!(FILE_RENAME, self.0.raw(), from.as_ptr(), from.len(), to.as_ptr(), to.len(), replace as u64)).map(drop)
    }

    pub fn about(&self) -> Result<About> {
        about(&self.0)
    }

    pub fn star(&self) -> Result<u64> {
        star(&self.0)
    }

    /// Opens whatever is there, a file or a folder, to look at it.
    pub fn look(&self, path: &str) -> Result<Handle> {
        self.open(path, Rights::READ)
    }

    /// Gives a file one more name. It stays one file.
    pub fn link(&self, from: &str, to: &str) -> Result<()> {
        check(sys!(FILE_LINK, self.0.raw(), from.as_ptr(), from.len(), to.as_ptr(), to.len())).map(drop)
    }

    /// Keeps the whole disk as it is now. Needs the disk itself and the right to freeze.
    pub fn keep_moment(&self) -> Result<u64> {
        let mut id = 0u64;
        check(sys!(MOMENT, self.0.raw(), 0, 0, &raw mut id))?;
        Ok(id)
    }

    pub fn forget_moment(&self, id: u64) -> Result<()> {
        check(sys!(MOMENT, self.0.raw(), 1, id)).map(drop)
    }

    /// A folder with one folder for each moment, named by its number.
    pub fn moments(&self) -> Result<Folder> {
        let mut raw = 0u64;
        check(sys!(MOMENT, self.0.raw(), 2, 0, &raw mut raw))?;
        Ok(Folder(unsafe { Handle::from_raw(raw) }))
    }

    pub fn list(&self) -> Result<Vec<Entry>> {
        let mut raw = 0u64;
        check(sys!(DIR_LIST, self.0.raw(), &raw mut raw))?;
        let listing = unsafe { Handle::from_raw(raw) };
        let mut all = Vec::new();
        let mut row = Row { size: 0, mtime_ms: 0, kind: 0, name_len: 0, name: [0; 248], star: 0 };
        while check(sys!(DIR_ENTRY, listing.raw(), all.len(), &raw mut row))? == 0 {
            let name = row.name.get(..row.name_len as usize).ok_or(Error::Invalid)?;
            all.push(Entry {
                name: core::str::from_utf8(name).map_err(|_| Error::NotText)?.into(),
                star: row.star,
                size: row.size,
                changed: Duration::from_millis(row.mtime_ms),
                kind: Kind::from_code(row.kind),
            });
        }
        Ok(all)
    }
}
