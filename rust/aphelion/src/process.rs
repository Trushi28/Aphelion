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
use crate::start::{self, FLAG_NULL_ERRORS, FLAG_NULL_OUTPUT};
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
    args: Vec<&'a str>,
    environment: Vec<&'a str>,
    work: Option<&'a Folder>,
    home: Option<&'a Folder>,
    input: Option<Stream>,
    out: Out,
    errors: Option<Out>,
    sound: Option<&'a Speaker>,
    comet: Option<&'a Comet>,
    panes: Option<&'a Panes>,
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

impl<'a> Launch<'a> {
    pub fn new(program: &'a File, name: &'a str) -> Launch<'a> {
        Launch { program, host: None, args: Vec::from([name]), environment: Vec::new(), work: None, home: None, input: None, out: Out::Log, errors: None, sound: None, comet: None, panes: None }
    }

    pub fn arg(mut self, text: &'a str) -> Self {
        self.args.push(text);
        self
    }

    pub fn through(mut self, host: &'a File) -> Self {
        self.host = Some(host);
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

    pub fn start(self) -> Result<Process> {
        let mut flags = if self.input.is_none() { FLAG_NULL_INPUT } else { 0 };
        let mut slot: [Option<Handle>; start::SLOTS] = [const { None }; start::SLOTS];
        if let Some(host) = self.host {
            slot[start::PROGRAM] = Some(self.program.0.narrow(Rights::READ | Rights::DELEGATE)?);
            slot[start::HOST] = Some(share(&host.0)?);
        }
        slot[start::DIRECTORY] = self.home.map(|f| share(&f.0)).transpose()?;
        slot[start::WORK] = self.work.map(|f| share(&f.0)).transpose()?;
        slot[start::INPUT] = self.input.map(|s| s.0);
        slot[start::SOUND] = self.sound.map(Speaker::share).transpose()?;
        slot[start::COMET] = self.comet.map(Comet::share).transpose()?;
        slot[start::PANES] = self.panes.map(Panes::share).transpose()?;
        slot[start::OUTPUT] = place(self.out, FLAG_NULL_OUTPUT, &mut flags);
        slot[start::ERRORS_SLOT] = self.errors.and_then(|e| place(e, FLAG_NULL_ERRORS, &mut flags));
        let present = slot.iter().enumerate().fold(0, |mask, (i, h)| mask | (h.is_some() as u32) << i);
        let (bytes, text) = start::encode(&self.args, &self.environment, present, flags)?;
        slot[start::TEXT] = text.map(|t| text_object(&t)).transpose()?;
        let (ours, theirs) = Channel::pair()?;
        ours.send(&bytes, slot.into_iter().flatten().collect())?;
        let mut raw = 0u64;
        check(sys!(PROCESS_CREATE, self.host.unwrap_or(self.program).0.raw(), theirs.0.raw(), &raw mut raw, 0))?;
        core::mem::forget(theirs);
        Ok(Process(unsafe { Handle::from_raw(raw) }))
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
