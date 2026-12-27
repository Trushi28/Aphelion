use crate::channel::Channel;
use crate::comet::Comet;
use crate::pane::Panes;
use crate::error::{Error, Result, check};
use crate::file::{File, Folder};
use crate::handle::{Handle, Ready, Rights};
use crate::heap::unmap;
use crate::io::Stream;
use crate::raw::{PAGE, sys};
use crate::sound::Speaker;
use crate::start::{self, FLAG_NULL_ERRORS, FLAG_NULL_OUTPUT, FLAG_TERMINALS};
use alloc::vec::Vec;
use core::time::Duration;

const FLAG_NULL_INPUT: u16 = 4;

pub enum Out {
    Log,
    Nowhere,
    Stream(Stream),
    File(File),
}

pub struct Launch<'a> {
    program: &'a File,
    host: Option<&'a File>,
    partner: Option<&'a File>,
    args: Vec<&'a str>,
    environment: Vec<&'a str>,
    work: Option<&'a Folder>,
    home: Option<&'a Folder>,
    input: Option<Stream>,
    keys: Option<(Stream, (u16, u16))>,
    out: Out,
    errors: Option<Out>,
    sound: Option<&'a Speaker>,
    comet: Option<&'a Comet>,
    panes: Option<&'a Panes>,
    alone: bool,
    past: bool,
}

#[derive(Debug)]
pub struct Process(Handle);

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Ending {
    Status(i64),
    Fault(u8),
    Killed,
}

fn share(handle: &Handle) -> Result<Handle> {
    handle.narrow(handle.rights()?)
}

fn share_folder(folder: &Folder, whole: bool) -> Result<Handle> {
    let rights = folder.0.rights()?;
    folder.0.narrow(if whole { rights } else { rights.without(Rights::FREEZE) })
}

fn place(out: Out, null: u16, flags: &mut u16) -> Option<Handle> {
    match out {
        Out::Log => None,
        Out::Nowhere => {
            *flags |= null;
            None
        }
        Out::Stream(s) => Some(s.0),
        Out::File(f) => Some(f.0),
    }
}

fn text_object(text: &[u8]) -> Result<Handle> {
    let pages = text.len().div_ceil(PAGE);
    let mut raw = 0u64;
    check(sys!(VMO_CREATE, pages, 0, &raw mut raw))?;
    let object = unsafe { Handle::from_raw(raw) };
    let at = check(sys!(VM_MAP, object.raw(), 0, 0, pages, 3))? as usize;
    unsafe { core::ptr::copy_nonoverlapping(text.as_ptr(), at as *mut u8, text.len()) };
    unmap(at, text.len());
    Ok(object)
}

/// The program that runs this Windows program, and the one for those of the other word size.
pub fn windows_hosts(program: &File) -> [&'static str; 2] {
    if is_narrow(|at, to| program.read_at(at, to).unwrap_or(0)) { ["pehost32", "pehost"] } else { ["pehost", "pehost32"] }
}

fn is_narrow(mut read: impl FnMut(u64, &mut [u8]) -> usize) -> bool {
    let (mut head, mut mark) = ([0u8; 64], [0u8; 6]);
    if read(0, &mut head) != head.len() || !head.starts_with(b"MZ") {
        return false;
    }
    let at = u32::from_le_bytes([head[60], head[61], head[62], head[63]]);
    read(at as u64, &mut mark) == mark.len() && mark == *b"PE\0\0\x4C\x01"
}

impl<'a> Launch<'a> {
    pub fn new(program: &'a File, name: &'a str) -> Launch<'a> {
        Launch { program, host: None, partner: None, args: Vec::from([name]), environment: Vec::new(), work: None, home: None, input: None, keys: None, out: Out::Log, errors: None, sound: None, comet: None, panes: None, alone: false, past: false }
    }

    pub fn arg(mut self, text: &'a str) -> Self {
        self.args.push(text);
        self
    }

    pub fn through(mut self, host: &'a File) -> Self {
        self.host = Some(host);
        self
    }

    /// The host for programs of the other word size, for a program that starts others.
    pub fn partner(mut self, host: &'a File) -> Self {
        self.partner = Some(host);
        self
    }

    pub fn setting(mut self, text: &'a str) -> Self {
        self.environment.push(text);
        self
    }

    pub fn work(mut self, folder: &'a Folder) -> Self {
        self.work = Some(folder);
        self
    }

    pub fn home(mut self, folder: &'a Folder) -> Self {
        self.home = Some(folder);
        self
    }

    pub fn input(mut self, stream: Stream) -> Self {
        self.input = Some(stream);
        self
    }

    /// Makes the program talk to a person: it reads these keys, and what it writes is shown on so many columns and rows.
    pub fn keys(mut self, keys: Stream, columns: u16, rows: u16) -> Self {
        self.keys = Some((keys, (columns, rows)));
        self
    }

    pub fn sound(mut self, speaker: &'a Speaker) -> Self {
        self.sound = Some(speaker);
        self
    }

    pub fn panes(mut self, panes: &'a Panes) -> Self {
        self.panes = Some(panes);
        self
    }

    pub fn comet(mut self, comet: &'a Comet) -> Self {
        self.comet = Some(comet);
        self
    }

    pub fn out(mut self, out: Out) -> Self {
        self.out = out;
        self
    }

    pub fn errors(mut self, out: Out) -> Self {
        self.errors = Some(out);
        self
    }

    /// Hands on the right to keep and forget moments of the disk, if the working folder carries it.
    pub fn with_the_past(mut self) -> Self {
        self.past = true;
        self
    }

    /// Lets the program go on when the one that started it ends or lets go of it.
    pub fn on_its_own(mut self) -> Self {
        self.alone = true;
        self
    }

    pub fn start(self) -> Result<Process> {
        self.start_with_line().map(|s| s.0)
    }

    /// Keeps the line to the program too; at the other end it is `Start::parent`.
    pub fn start_with_line(self) -> Result<(Process, Channel)> {
        let mut flags = if self.keys.is_some() { FLAG_TERMINALS } else if self.input.is_none() { FLAG_NULL_INPUT } else { 0 };
        let screen = self.keys.as_ref().map_or((0, 0), |k| k.1);
        let mut slot: [Option<Handle>; start::SLOTS] = [const { None }; start::SLOTS];
        if let Some(host) = self.host {
            slot[start::PROGRAM] = Some(self.program.0.narrow(Rights::READ | Rights::DELEGATE)?);
            slot[start::HOST] = Some(share(&host.0)?);
        }
        slot[start::PARTNER] = self.partner.map(|h| share(&h.0)).transpose()?;
        slot[start::DIRECTORY] = self.home.map(|f| share_folder(f, false)).transpose()?;
        slot[start::WORK] = self.work.map(|f| share_folder(f, self.past)).transpose()?;
        slot[start::INPUT] = self.input.map(|s| s.0);
        slot[start::KEYS] = self.keys.map(|k| k.0.0);
        slot[start::SOUND] = self.sound.map(Speaker::share).transpose()?;
        slot[start::COMET] = self.comet.map(Comet::share).transpose()?;
        slot[start::PANES] = self.panes.map(Panes::share).transpose()?;
        slot[start::OUTPUT] = place(self.out, FLAG_NULL_OUTPUT, &mut flags);
        slot[start::ERRORS_SLOT] = self.errors.and_then(|e| place(e, FLAG_NULL_ERRORS, &mut flags));
        let present = slot.iter().enumerate().fold(0, |mask, (i, h)| mask | (h.is_some() as u32) << i);
        let (bytes, text) = start::encode(&self.args, &self.environment, present, flags, screen)?;
        slot[start::TEXT] = text.map(|t| text_object(&t)).transpose()?;
        let (ours, theirs) = Channel::pair()?;
        ours.send(&bytes, slot.into_iter().flatten().collect())?;
        let mut raw = 0u64;
        check(sys!(PROCESS_CREATE, self.host.unwrap_or(self.program).0.raw(), theirs.0.raw(), &raw mut raw, 0))?;
        core::mem::forget(theirs);
        let process = Process(unsafe { Handle::from_raw(raw) });
        if self.alone {
            match ours.send(b"yours", Vec::from([process.share()?.0])) {
                Err(Error::Closed) => {}
                other => other?,
            }
        }
        Ok((process, ours))
    }
}

impl Process {
    pub fn handle(&self) -> &Handle {
        &self.0
    }

    pub fn ending(&self) -> Result<Option<Ending>> {
        let mut status = 0i64;
        match check(sys!(PROCESS_STATUS, self.0.raw(), &raw mut status)) {
            Err(Error::NotReady) => Ok(None),
            Err(e) => Err(e),
            Ok(_) => Ok(Some(match status {
                -512 => Ending::Killed,
                -287..=-256 => Ending::Fault((-256 - status) as u8),
                other => Ending::Status(other),
            })),
        }
    }

    pub fn wait(&self) -> Result<Ending> {
        loop {
            if let Some(ending) = self.ending()? {
                return Ok(ending);
            }
            self.0.wait(Ready::READABLE | Ready::HANGUP, None)?;
        }
    }

    pub fn wait_for(&self, limit: Duration) -> Result<Option<Ending>> {
        match self.0.wait(Ready::READABLE | Ready::HANGUP, Some(limit)) {
            Err(Error::TimedOut) => Ok(None),
            other => {
                other?;
                self.ending()
            }
        }
    }

    pub fn kill(&self) -> Result<()> {
        check(sys!(PROCESS_KILL, self.0.raw())).map(drop)
    }

    pub fn share(&self) -> Result<Process> {
        self.0.narrow(Rights(self.0.rights()?.0)).map(Process)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_header_tells_the_word_size() {
        let file = |mark: &[u8], at: u32| {
            let mut f = alloc::vec![0u8; 64];
            f[..2].copy_from_slice(b"MZ");
            f[60..].copy_from_slice(&at.to_le_bytes());
            f.resize(128, 0);
            f.extend_from_slice(mark);
            f
        };
        let narrow = |f: &[u8]| {
            is_narrow(|at, to| {
                let rest = f.get(at as usize..).unwrap_or(&[]);
                let n = rest.len().min(to.len());
                to[..n].copy_from_slice(&rest[..n]);
                n
            })
        };
        assert!(narrow(&file(b"PE\0\0\x4C\x01", 128)));
        assert!(!narrow(&file(b"PE\0\0\x64\x86", 128)));
        assert!(!narrow(&file(b"PE\0\0\x4C", 128)));
        assert!(!narrow(&file(b"PE\0\0\x4C\x01", u32::MAX)));
        assert!(!narrow(b"MZ") && !narrow(b""));
    }
}
