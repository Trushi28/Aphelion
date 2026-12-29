#![no_std]
#![no_main]

extern crate alloc;

use alloc::collections::VecDeque;
use alloc::format;
use alloc::string::String;
use alloc::vec;
use alloc::vec::Vec;
use aphelion::channel::{Channel, Message};
use aphelion::io::Stream;
use aphelion::shared::Shared;
use aphelion::{Error, Handle, Ready, Result, Start, Watch, println, time, wait_any};
use canvas::talk::{Ask, LOOK, Say, Tell, Touch};
use canvas::{LETTERS, Letters, Writer};
use core::time::Duration;
use cornea::sense;
use cornea::stage::{Id, Out, Stage};

const FRAME: u64 = 16_666_667;
const QUIET: u64 = 200_000_000;
const PATIENCE: usize = 8;
const SENSES: usize = 128;
const WAITING: usize = 200;
const MOST_WAITING: usize = 1000;
const FACTS: usize = 32;

aphelion::main!(run);

struct Guest {
    id: Id,
    trusted: bool,
    talk: Channel,
    memory: Option<Shared>,
    post: VecDeque<Tell>,
    letters: Option<Handle>,
    kept: Option<Handle>,
}

/// What somebody copied last.
#[derive(Default)]
struct Kept {
    text: Option<Shared>,
    bytes: u32,
    turn: u32,
}

enum Heard {
    Fine,
    Wrong,
    Grown(Guest),
}

fn is_passing(t: &Tell) -> bool {
    matches!(t, Tell::Key(_) | Tell::Point { .. } | Tell::Roll { .. } | Tell::Pinch { .. } | Tell::Tick { .. })
}

fn is_move(t: &Tell) -> bool {
    matches!(t, Tell::Point { how: Touch::Move, .. })
}

impl Guest {
    fn put(&mut self, t: Tell) {
        if is_move(&t) && self.post.back().is_some_and(is_move) {
            self.post.pop_back();
        }
        self.post.push_back(t);
        if self.post.len() > WAITING && self.post.iter().any(is_passing) {
            self.post.retain(|t| !is_passing(t));
            self.post.push_back(Tell::Missed);
        }
    }

    fn send(&mut self) -> bool {
        while let Some(t) = self.post.front() {
            let handles = match t {
                Tell::Open { .. } => self.letters.take().into_iter().collect(),
                Tell::Kept { .. } => self.kept.take().into_iter().collect(),
                _ => Vec::new(),
            };
            match self.talk.send(&t.write(), handles) {
                Ok(()) => drop(self.post.pop_front()),
                Err(Error::NotReady) => return self.post.len() < MOST_WAITING,
                Err(_) => return false,
            }
        }
        true
    }
}

#[derive(Default)]
struct Count {
    frames: u64,
    late: u64,
    spent: u64,
    longest: u64,
}

struct Cornea<'a> {
    stage: Stage<'a>,
    guests: Vec<Guest>,
    line: Channel,
    shell: Channel,
    glass: Stream,
    senses: Stream,
    sheet: Shared,
    letters: Shared,
    kept: Kept,
    pixels: usize,
    size: (i32, i32),
    due: u64,
    flowing: bool,
    quiet_from: u64,
    parent: Channel,
    told: (i32, i32),
    tell_at: u64,
    count: Count,
}

fn now() -> u64 {
    time::since_start().as_nanos() as u64
}

impl Cornea<'_> {
    fn welcome(&mut self, trusted: bool) -> Result<()> {
        for _ in 0..PATIENCE {
            let line = if trusted { &self.shell } else { &self.line };
            let message = match line.try_receive() {
                Ok(m) => m,
                Err(Error::NotReady) => return Ok(()),
                Err(e) => return Err(e),
            };
            let mut handles = message.handles.into_iter();
            let (Some(talk), None) = (handles.next().and_then(Channel::from_handle), handles.next()) else { continue };
            if message.bytes == LOOK {
                let (w, h) = self.stage.space_for_windows();
                let answer = Tell::Look { w: w as u16, h: h as u16, scale: self.stage.scale() };
                let _ = talk.send(&answer.write(), self.letters.share_to_read().into_iter().collect());
                continue;
            }
            let Some(ask) = Ask::read(&message.bytes) else { continue };
            match self.stage.open(&ask) {
                Some(id) => self.guests.push(Guest { id, trusted, talk, memory: None, post: VecDeque::new(), letters: self.letters.share_to_read().ok(), kept: None }),
                None => drop(talk.send(&Tell::Ended(String::from("there are too many windows")).write(), Vec::new())),
            }
        }
        Ok(())
    }

    /// The window around this machine, or the screen itself, has another size now.
    fn follow(&mut self) -> Result<()> {
        loop {
            let sheet = match self.parent.try_receive() {
                Ok(m) if m.bytes == b"glass" => Shared::open(m.handles.into_iter().next().ok_or(Error::Invalid)?)?,
                Ok(_) => continue,
                Err(Error::NotReady) => return Ok(()),
                Err(e) => return Err(e),
            };
            let (w, h) = size_of(&self.glass, &sheet)?;
            self.sheet = sheet;
            self.pixels = w as usize * h as usize * 4;
            if (w, h) != self.size {
                self.size = (w, h);
                self.stage.resize(w, h);
            }
            println!("[cornea] drawing on {w}x{h} at {} percent", self.stage.scale());
        }
    }

    fn feel(&mut self) -> Result<()> {
        let mut bytes = [0u8; SENSES * sense::BYTES];
        for _ in 0..PATIENCE {
            match self.senses.try_read(&mut bytes) {
                Ok(0) | Err(Error::NotReady) => return Ok(()),
                Ok(n) => sense::read(&bytes[..n]).iter().for_each(|s| self.stage.feel(s)),
                Err(e) => return Err(e),
            }
        }
        Ok(())
    }

    fn hear(&mut self) {
        let (mut left, mut grown) = (Vec::new(), Vec::new());
        for g in &mut self.guests {
            for _ in 0..PATIENCE {
                let heard = match g.talk.try_receive() {
                    Ok(m) => obey(&mut self.stage, &mut self.kept, g, m, self.pixels),
                    Err(Error::NotReady) => break,
                    Err(_) => Heard::Wrong,
                };
                match heard {
                    Heard::Fine => {}
                    Heard::Grown(leaf) => grown.push(leaf),
                    Heard::Wrong => {
                        left.push(g.id);
                        break;
                    }
                }
            }
        }
        self.guests.append(&mut grown);
        self.drop_guests(&left);
    }

    fn drop_guests(&mut self, left: &[Id]) {
        if !left.is_empty() {
            self.guests.retain(|g| !left.contains(&g.id));
            left.iter().for_each(|&id| self.stage.gone(id));
        }
    }

    fn post(&mut self) {
        while !self.stage.out.is_empty() {
            let mut left = Vec::new();
            for o in core::mem::take(&mut self.stage.out) {
                match o {
                    Out::Tell(id, t) => self.guests.iter_mut().filter(|g| g.id == id).for_each(|g| g.put(t.clone())),
                    Out::Drop(id) => {
                        self.guests.iter_mut().filter(|g| g.id == id).for_each(|g| _ = g.send());
                        left.push(id);
                    }
                }
            }
            self.guests.retain(|g| !left.contains(&g.id));
        }
        let left: Vec<Id> = self.guests.iter_mut().filter_map(|g| (!g.send()).then_some(g.id)).collect();
        self.drop_guests(&left);
    }

    fn show(&mut self, at: u64) -> Result<()> {
        self.stage.beat();
        self.post();
        let behind = at.saturating_sub(self.due);
        if self.stage.is_dirty() {
            let areas = self.stage.draw(self.sheet.pixels());
            let bytes: Vec<u8> = areas.iter().flat_map(|a| [a.x, a.y, a.w, a.h]).flat_map(|v| (v as u16).to_le_bytes()).collect();
            if !bytes.is_empty() {
                self.glass.try_write(&bytes)?;
            }
            let spent = now().saturating_sub(at);
            let c = &mut self.count;
            c.frames += 1;
            c.late += (self.flowing && behind > FRAME / 2) as u64;
            c.spent += spent;
            c.longest = c.longest.max(spent);
        }
        self.flowing = self.stage.moving();
        self.due = if behind > FRAME { at + FRAME } else { self.due + FRAME };
        Ok(())
    }

    /// Tells the keeper where the pointer is, so that it is there again should Cornea fall.
    fn tell(&mut self, at: u64) {
        let (x, y) = self.stage.pointer();
        if (x, y) == self.told || at < self.tell_at {
            return;
        }
        self.tell_at = at + QUIET;
        if self.parent.send(format!("at {x} {y}").as_bytes(), Vec::new()).is_ok() {
            self.told = (x, y);
        }
    }

    fn wait(&mut self, at: u64) {
        let want = Ready::READABLE | Ready::HANGUP;
        let mut watch = vec![Watch::new(&self.line.0, want), Watch::new(&self.shell.0, want), Watch::new(&self.senses.0, want), Watch::new(&self.parent.0, want)];
        watch.extend(self.guests.iter().map(|g| Watch::new(&g.talk.0, if g.post.is_empty() { want } else { want | Ready::WRITABLE })));
        let frame = (self.stage.is_dirty() || self.stage.moving()).then_some(self.due);
        let quiet = self.guests.is_empty().then_some(self.quiet_from + QUIET);
        let word = (self.stage.pointer() != self.told).then_some(self.tell_at);
        let until = [frame, quiet, word, self.stage.waits_until()].into_iter().flatten().min();
        let limit = until.map(|u| Duration::from_nanos(u.saturating_sub(at)));
        if limit != Some(Duration::ZERO) {
            let _ = wait_any(&mut watch, limit);
        }
    }

    fn keep(&mut self) -> Result<()> {
        loop {
            self.stage.step(now());
            self.follow()?;
            self.welcome(true)?;
            self.welcome(false)?;
            self.feel()?;
            self.hear();
            self.post();
            let at = now();
            self.stage.step(at);
            if at >= self.due && (self.stage.is_dirty() || self.stage.moving()) {
                self.show(at)?;
            }
            let at = now();
            if !self.guests.is_empty() || !self.stage.is_empty() {
                self.quiet_from = at;
            } else if at >= self.quiet_from + QUIET {
                return Ok(());
            }
            self.tell(at);
            self.wait(at);
        }
    }
}

/// Copies the text, so that the program it came from can end or change it.
fn keep(kept: &mut Kept, from: Handle, bytes: u32) -> Option<()> {
    let theirs = Shared::open(from).ok().filter(|s| s.len() >= bytes as usize)?;
    let mut text = vec![0; bytes as usize];
    theirs.read(0, &mut text);
    core::str::from_utf8(&text).ok()?;
    let ours = Shared::new(text.len().max(1)).ok()?;
    ours.write(0, &text);
    *kept = Kept { text: Some(ours), bytes, turn: kept.turn.wrapping_add(1) };
    Some(())
}

fn obey(stage: &mut Stage<'_>, kept: &mut Kept, g: &mut Guest, m: Message, most: usize) -> Heard {
    let Some(say) = Say::read(&m.bytes) else { return Heard::Wrong };
    if matches!(say, Say::Order(_)) && !g.trusted {
        return Heard::Wrong;
    }
    let given = m.handles.into_iter().next();
    match say {
        Say::Sheet { w, h } => {
            let pixels = w as usize * h as usize;
            let memory = given.filter(|_| pixels <= most).and_then(|o| Shared::open(o).ok()).filter(|s| s.len() / 4 >= pixels);
            if memory.is_none() {
                return Heard::Wrong;
            }
            g.memory = memory;
        }
        Say::Leaf(leaf) => {
            let Some(talk) = given.and_then(Channel::from_handle) else { return Heard::Wrong };
            return match stage.open_leaf(g.id, &leaf) {
                Some(id) => Heard::Grown(Guest { id, trusted: false, talk, memory: None, post: VecDeque::new(), letters: None, kept: None }),
                None => {
                    let _ = talk.send(&Tell::Ended(String::from("there are too many windows")).write(), Vec::new());
                    Heard::Fine
                }
            };
        }
        Say::Keep { bytes } => {
            let Some(from) = given else { return Heard::Wrong };
            if stage.is_front(g.id) && keep(kept, from, bytes).is_none() {
                return Heard::Wrong;
            }
            return Heard::Fine;
        }
        Say::Fetch => {
            let text = kept.text.as_ref().filter(|_| stage.is_front(g.id)).and_then(|t| t.share_to_read().ok());
            let bytes = if text.is_some() { kept.bytes } else { 0 };
            g.kept = text;
            stage.tell(g.id, Tell::Kept { turn: kept.turn, bytes });
            return Heard::Fine;
        }
        _ => {}
    }
    let memory = &g.memory;
    stage.say(g.id, say, &mut |at, row| {
        if let Some(s) = memory {
            s.read_pixels(at, row);
        }
    });
    Heard::Fine
}

fn size_of(glass: &Stream, sheet: &Shared) -> Result<(i32, i32)> {
    let mut facts = [0u8; FACTS];
    glass.try_read(&mut facts)?;
    let side = |at: usize| i32::from_le_bytes([facts[at], facts[at + 1], facts[at + 2], facts[at + 3]]);
    let (w, h) = (side(0), side(4));
    if w <= 0 || h <= 0 || sheet.len() / 4 < w as usize * h as usize {
        return Err(Error::Invalid);
    }
    Ok((w, h))
}

fn run(start: Start) -> Result<()> {
    let parent = start.parent.ok_or(Error::Invalid)?;
    let mut handles = parent.receive()?.handles.into_iter();
    let mut next = || handles.next().ok_or(Error::Invalid);
    let (line, glass, sheet, senses, shell) = (Channel(next()?), Stream(next()?), Shared::open(next()?)?, Stream(next()?), Channel(next()?));
    let (w, h) = size_of(&glass, &sheet)?;
    let pixels = w as usize * h as usize;
    let letters = Shared::new(LETTERS.len())?;
    letters.write(0, LETTERS);
    let writer = Writer::new(Letters::open(LETTERS).ok_or(Error::Invalid)?);
    let mut stage = Stage::new(w, h, Stage::scale_for(h), writer);
    let word = |at: usize| start.args.get(at).and_then(|a| a.parse::<i32>().ok());
    if let (Some(x), Some(y)) = (word(1), word(2)) {
        stage.start_at(x, y);
    }
    let stage_spot = stage.pointer();
    let mut all = Cornea {
        stage,
        guests: Vec::new(),
        line,
        shell,
        glass,
        senses,
        sheet,
        letters,
        kept: Kept::default(),
        pixels: pixels * 4,
        size: (w, h),
        due: 0,
        flowing: false,
        quiet_from: now(),
        told: stage_spot,
        tell_at: 0,
        parent,
        count: Count::default(),
    };
    println!("[cornea] drawing on {w}x{h} at {} percent", Stage::scale_for(h));
    let result = all.keep();
    let c = &all.count;
    println!("[cornea] {} frames, {} late; drawing one took {} us on average and {} us at most", c.frames, c.late, c.spent / 1000 / c.frames.max(1), c.longest / 1000);
    result
}
