use crate::channel::{Channel, Message};
use crate::error::{Error, Result};
use crate::handle::{Handle, Ready, Rights};
use crate::shared::Shared;
use alloc::string::String;
use alloc::vec::Vec;
use core::sync::atomic::Ordering::{Acquire, Release};

pub const MAGIC: [u8; 4] = *b"SONG";
pub const VERSION: u8 = 1;
pub const HEADER: usize = 12;
pub const NAME: usize = 48;
pub const WRITTEN: usize = 0;
pub const READ: usize = 64;
pub const OVER: usize = 128;
pub const DATA: usize = 4096;
pub const LEAST_FRAMES: usize = 1024;
pub const MOST_BYTES: usize = 4 << 20;

pub const ROOM: u8 = b'+';
pub const DONE: u8 = b'.';
pub const REFUSED: u8 = b'?';
pub const LOUDNESS: u8 = b'g';
pub const PAUSE: u8 = b'p';
pub const RESUME: u8 = b'r';
pub const WHOLE: u8 = 100;
pub const HUSHED: &str = "hushed";

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub enum Kind {
    Sing = 1,
    Listen = 2,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Request {
    pub kind: Kind,
    pub form: u8,
    pub channels: u8,
    pub rate: u32,
    pub name: String,
}

pub fn plain(name: &str) -> String {
    let mut out = String::new();
    for c in name.chars() {
        let c = if c.is_control() { ' ' } else { c };
        if out.len() + c.len_utf8() > NAME {
            break;
        }
        out.push(c);
    }
    out
}

impl Request {
    pub fn write(&self) -> Vec<u8> {
        let mut b = Vec::with_capacity(HEADER + NAME);
        b.extend_from_slice(&MAGIC);
        b.extend_from_slice(&[VERSION, self.kind as u8, self.form, self.channels]);
        b.extend_from_slice(&self.rate.to_le_bytes());
        b.extend_from_slice(plain(&self.name).as_bytes());
        b
    }

    pub fn read(b: &[u8]) -> Option<Request> {
        if b.len() < HEADER || b.len() > HEADER + NAME || b[..4] != MAGIC || b[4] != VERSION {
            return None;
        }
        let kind = match b[5] {
            1 => Kind::Sing,
            2 => Kind::Listen,
            _ => return None,
        };
        let rate = u32::from_le_bytes([b[8], b[9], b[10], b[11]]);
        let name = plain(core::str::from_utf8(&b[HEADER..]).ok()?);
        Some(Request { kind, form: b[6], channels: b[7], rate, name })
    }
}

#[derive(Debug)]
pub struct Ring {
    pub memory: Shared,
    pub frame: usize,
    pub frames: u64,
}

impl Ring {
    pub fn new(memory: Shared, frame: usize) -> Option<Ring> {
        let frames = memory.len().checked_sub(DATA)?.checked_div(frame)?;
        (frames >= LEAST_FRAMES && memory.len() <= DATA + MOST_BYTES).then_some(Ring { memory, frame, frames: frames as u64 })
    }

    pub fn written(&self) -> u64 {
        self.memory.count(WRITTEN).load(Acquire)
    }

    pub fn read(&self) -> u64 {
        self.memory.count(READ).load(Acquire)
    }

    pub fn set_written(&self, frames: u64) {
        self.memory.count(WRITTEN).store(frames, Release);
    }

    pub fn set_read(&self, frames: u64) {
        self.memory.count(READ).store(frames, Release);
    }

    pub fn is_over(&self) -> bool {
        self.memory.word(OVER).load(Acquire) != 0
    }

    pub fn set_over(&self) {
        self.memory.word(OVER).store(1, Release);
    }

    fn pieces(&self, from: u64, bytes: usize) -> (usize, usize) {
        let place = (from % self.frames) as usize * self.frame;
        (DATA + place, bytes.min(self.frames as usize * self.frame - place))
    }

    pub fn copy_out(&self, from: u64, to: &mut [u8]) {
        let (at, first) = self.pieces(from, to.len());
        let (a, b) = to.split_at_mut(first);
        self.memory.read(at, a);
        self.memory.read(DATA, b);
    }

    pub fn copy_in(&self, at: u64, from: &[u8]) {
        let (place, first) = self.pieces(at, from.len());
        let (a, b) = from.split_at(first);
        self.memory.write(place, a);
        self.memory.write(DATA, b);
    }
}

#[derive(Debug)]
pub struct Speaker(Handle);

impl Speaker {
    pub(crate) fn new(line: Handle) -> Speaker {
        Speaker(line)
    }

    pub fn share(&self) -> Result<Handle> {
        self.0.narrow(Rights::WRITE | Rights::DELEGATE)
    }

    fn ask(&self, request: &Request, frame: usize, frames: usize) -> Result<Voice> {
        if frame == 0 {
            return Err(Error::Invalid);
        }
        let ring = Ring::new(Shared::new(DATA + frame * frames.max(LEAST_FRAMES))?, frame).ok_or(Error::Limit)?;
        loop {
            let (talk, theirs) = Channel::pair()?;
            let line = Channel(self.share()?);
            match line.send(&request.write(), Vec::from([theirs.0, ring.memory.share()?])) {
                Err(Error::NotReady) => line.0.wait(Ready::WRITABLE, None)?,
                other => return other.map(|()| Voice { talk, ring, at: 0, why: String::new() }),
            };
        }
    }

    /// A voice without a name is heard but not listed, which suits the short sounds of a game.
    pub fn sing(&self, name: &str, rate: u32, channels: u8, form: u8, frame: usize) -> Result<Voice> {
        self.ask(&Request { kind: Kind::Sing, form, channels, rate, name: String::from(name) }, frame, rate as usize / 4)
    }

    pub fn listen(&self, name: &str) -> Result<Voice> {
        self.ask(&Request { kind: Kind::Listen, form: 2, channels: 2, rate: 48000, name: String::from(name) }, 4, 24000)
    }
}

#[derive(Debug)]
pub struct Voice {
    talk: Channel,
    ring: Ring,
    at: u64,
    why: String,
}

impl Voice {
    pub fn why(&self) -> &str {
        &self.why
    }

    fn hear(&mut self) -> Result<bool> {
        let message = self.talk.receive();
        self.understand(message)
    }

    fn understand(&mut self, message: Result<Message>) -> Result<bool> {
        match message {
            Ok(m) => match m.bytes.first() {
                Some(&DONE) => Ok(true),
                Some(&REFUSED) => {
                    self.why = plain(core::str::from_utf8(&m.bytes[1..]).unwrap_or(""));
                    Err(Error::Cancelled)
                }
                _ => Ok(false),
            },
            Err(e) => Err(e),
        }
    }

    pub fn say(&self, what: &[u8]) -> Result<()> {
        self.talk.send(what, Vec::new())
    }

    pub fn write(&mut self, mut bytes: &[u8]) -> Result<()> {
        if !bytes.len().is_multiple_of(self.ring.frame) {
            return Err(Error::Invalid);
        }
        while !bytes.is_empty() {
            let used = self.at.saturating_sub(self.ring.read());
            let room = self.ring.frames.saturating_sub(used) as usize * self.ring.frame;
            if room == 0 {
                self.hear()?;
                continue;
            }
            let (now, later) = bytes.split_at(room.min(bytes.len()));
            self.ring.copy_in(self.at, now);
            self.at += (now.len() / self.ring.frame) as u64;
            self.ring.set_written(self.at);
            bytes = later;
        }
        Ok(())
    }

    /// How many frames can be written without waiting.
    pub fn room(&self) -> usize {
        self.ring.frames.saturating_sub(self.at.saturating_sub(self.ring.read())) as usize
    }

    /// How many frames were taken to be played.
    pub fn taken(&self) -> u64 {
        self.ring.read()
    }

    /// Nothing more comes. `is_done` tells when all of it was played.
    pub fn end(&self) {
        self.ring.set_over();
    }

    /// Reads what Chorus said, without waiting for it.
    pub fn is_done(&mut self) -> Result<bool> {
        loop {
            match self.talk.try_receive() {
                Err(Error::NotReady) => return Ok(false),
                message => if self.understand(message)? {
                    return Ok(true);
                },
            }
        }
    }

    pub fn finish(&mut self) -> Result<()> {
        self.ring.set_over();
        while !self.hear()? {}
        Ok(())
    }

    pub fn read(&mut self, to: &mut [u8]) -> Result<usize> {
        loop {
            let there = self.ring.written().saturating_sub(self.at).min(self.ring.frames) as usize * self.ring.frame;
            let n = there.min(to.len() / self.ring.frame * self.ring.frame);
            if n > 0 {
                self.ring.copy_out(self.at, &mut to[..n]);
                self.at += (n / self.ring.frame) as u64;
                self.ring.set_read(self.at);
                return Ok(n);
            }
            self.hear()?;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn request() -> Request {
        Request { kind: Kind::Sing, form: 2, channels: 2, rate: 44100, name: "caf\u{e9} song".into() }
    }

    #[test]
    fn a_request_is_read_back() {
        let b = request().write();
        assert_eq!(Request::read(&b), Some(request()));
        let listen = Request { kind: Kind::Listen, name: String::new(), ..request() };
        assert_eq!(Request::read(&listen.write()), Some(listen));
    }

    #[test]
    fn a_broken_request_is_refused() {
        let good = request().write();
        for (at, value) in [(0, b'X'), (3, 0), (4, 2), (5, 0), (5, 3), (HEADER, 0xFF)] {
            let mut bad = good.clone();
            bad[at] = value;
            assert_eq!(Request::read(&bad), None, "byte {at}");
        }
        for n in 0..HEADER {
            assert_eq!(Request::read(&good[..n]), None);
        }
        let mut long = good.clone();
        long.resize(HEADER + NAME + 1, b'x');
        assert_eq!(Request::read(&long), None);
    }

    #[test]
    fn names_are_made_plain() {
        assert_eq!(plain("a\tb\n\u{1b}[2J"), "a b  [2J");
        let long = plain(&"\u{20b9}".repeat(30));
        assert!(long.len() == NAME && long.chars().all(|c| c == '\u{20b9}'));
    }
}
