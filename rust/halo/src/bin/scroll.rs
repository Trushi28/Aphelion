#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use aphelion::io::{Stream, pipe};
use aphelion::channel::Channel;
use aphelion::pane::{Pane, Panes};
use aphelion::pane::canvas::paint::{paint, solid};
use aphelion::pane::canvas::path::round;
use aphelion::pane::canvas::shapes::Corners;
use aphelion::pane::canvas::talk::{HELD_ALT, HELD_CTRL, HELD_SHIFT, How, Key, Shape, Tell};
use aphelion::pane::canvas::{Area, Canvas, Face, Writer};
use aphelion::process::{Ending, Out, Process};
use aphelion::{Error, Ready, Result, Start, Watch, time, wait_any};
use core::time::Duration;
use halo::bag::{Bag, Found};
use halo::places::{Make, called};
use halo::rows::draw_row;
use halo::term::{INK, PAPER, Term, key_bytes};

const COLS: usize = 92;
const ROWS: usize = 28;
const LETTER: i32 = 15;
const EDGE: i32 = 8;
const PIPE: usize = 16 * 1024;
const KEYS: usize = 4096;
const READS: usize = 24;
const OPENS_AFTER: Duration = Duration::from_millis(600);
const MAY_DRAW: Duration = Duration::from_millis(300);
const CTRL_C: u8 = 3;

aphelion::main!(run);

struct Screen {
    pane: Pane,
    writer: Writer<'static>,
    size: f32,
    cell: (f32, i32),
    left: (i32, i32),
    back: usize,
    rolled: i32,
}

impl Screen {
    fn open(start: &Start, title: &str) -> Result<Screen> {
        let panes = start.panes.as_ref().ok_or(Error::NotFound)?;
        let mut pane = panes.open(title, (COLS as i32 * LETTER * 3 / 5 + 2 * EDGE) as u16, (ROWS as i32 * LETTER * 13 / 10 + 2 * EDGE) as u16)?;
        pane.set_shape(Shape::Text)?;
        let writer = pane.writer().ok_or(Error::Invalid)?;
        let mut s = Screen { pane, writer, size: 0.0, cell: (0.0, 0), left: (0, 0), back: 0, rolled: 0 };
        s.fit();
        Ok(s)
    }

    /// The letters grow and shrink with the window; the number of rows and columns stays.
    fn fit(&mut self) {
        let (w, h) = self.pane.size();
        let edge = self.pane.by(EDGE);
        let one = self.writer.wide(Face::Mono, 100.0, "M") / 100.0;
        let size = ((w - 2 * edge) as f32 / (COLS as f32 * one)).min((h - 2 * edge) as f32 / (ROWS as f32 * 1.3)).max(5.0);
        self.size = (size * 4.0) as i32 as f32 / 4.0;
        self.cell = (self.size * one, (self.size * 1.3) as i32);
        self.left = ((w - (self.cell.0 * COLS as f32) as i32) / 2, (h - self.cell.1 * ROWS as i32) / 2);
    }

    fn row_area(&self, y: usize) -> Area {
        Area::new(0, self.left.1 + y as i32 * self.cell.1, self.pane.size().0, self.cell.1)
    }

    fn draw(&mut self, term: &Term, all: bool, rows: &[usize], over: Option<&str>) -> Result<()> {
        let areas: Vec<Area> = if all || self.back > 0 { Vec::from([self.pane.area()]) } else { rows.iter().map(|&y| self.row_area(y)).collect() };
        if areas.is_empty() {
            return Ok(());
        }
        let (size, cell, left, back) = (self.size, self.cell, self.left, self.back);
        let whole = self.pane.area();
        let bar = self.pane.by(30);
        let writer = &mut self.writer;
        let paint_all = |on: &mut Canvas<'_>| {
            let clip = on.clip();
            on.put(clip, solid(PAPER));
            for y in 0..term.rows {
                let top = left.1 + y as i32 * cell.1;
                if on.shows(Area::new(0, top, whole.w, cell.1)) {
                    draw_row(on, writer, term.row(y, back), (left.0, top), cell, size);
                }
            }
            if term.cursor && back == 0 && over.is_none() {
                let x = left.0 + round(term.x as f32 * cell.0);
                let at = Area::new(x, left.1 + term.y as i32 * cell.1, round(cell.0).max(2), cell.1);
                on.fill(at, paint(INK, 110));
            }
            if back > 0 {
                let track = Area::new(whole.w - 6, 4, 3, whole.h - 8);
                let all_rows = (term.past() + term.rows) as i32;
                let long = (track.h * term.rows as i32 / all_rows).max(24);
                let from = track.y + (track.h - long) * (term.past() - back) as i32 / (term.past() as i32).max(1);
                on.round(Area::new(track.x, from, 3, long), Corners::all(1.5), paint(0xFFFFFF, 90));
            }
            if let Some(words) = over {
                let a = Area::new(0, whole.h - bar, whole.w, bar);
                on.put(a, solid(0x20263A));
                let base = a.y + round((a.h as f32 + writer.letters().capital(Face::Plain, bar as f32 * 0.44)) / 2.0);
                writer.write(on, bar as f32 * 0.4, base, Face::Plain, bar as f32 * 0.44, words, solid(0xE8ECF6));
            }
        };
        self.pane.draw(&areas, paint_all)
    }
}

struct Guest {
    process: Process,
    keys: Stream,
    make: Make,
    held: Vec<u8>,
}

impl Guest {
    fn type_bytes(&mut self, bytes: &[u8]) -> Result<()> {
        if bytes.contains(&CTRL_C) && !matches!(self.make, Make::Linux | Make::Mac) {
            return self.process.kill();
        }
        if self.held.len() < KEYS {
            self.held.extend_from_slice(bytes);
        }
        self.pass_on();
        Ok(())
    }

    fn pass_on(&mut self) {
        while !self.held.is_empty() {
            match self.keys.try_write(&self.held) {
                Ok(n) if n > 0 => drop(self.held.drain(..n)),
                Err(Error::NotReady) | Ok(_) => return,
                Err(_) => self.held.clear(),
            }
        }
    }
}

fn typed(k: &Key, far_arrows: bool) -> Vec<u8> {
    if k.how == How::Up {
        return Vec::new();
    }
    key_bytes(k.sym, char::from_u32(k.letter).filter(|c| *c != '\0'), (k.held & HELD_SHIFT != 0, k.held & HELD_ALT != 0, k.held & HELD_CTRL != 0), far_arrows)
}

fn ending(e: Ending) -> (bool, String) {
    match e {
        Ending::Status(0) => (true, "it is finished".into()),
        Ending::Status(n) => (false, format!("it ended with trouble ({n})")),
        Ending::Fault(_) => (false, "it fell over".into()),
        Ending::Killed => (true, "it was stopped".into()),
    }
}

fn run(start: Start) -> core::result::Result<(), String> {
    let inside = start.args.get(1).and_then(|a| a.strip_prefix("in:"));
    let first = if inside.is_some() { 2 } else { 1 };
    let place = start.args.get(first).ok_or("scroll what? tell me a program")?.clone();
    let words = |e: Error| e.to_string();
    let onward = Channel(start.panes.as_ref().ok_or("there is no screen for windows")?.share().map_err(words)?);
    let (asked, asks) = Channel::pair().map_err(words)?;
    let theirs = Panes::from_line(asks.0, "program");
    let work = start.work.as_ref().zip(inside.filter(|i| !i.is_empty())).map(|(d, i)| d.folder(i)).transpose().map_err(words)?;
    let bag = Bag { disk: start.work.as_ref(), apps: start.home.as_ref().ok_or("I was given no programs")?, sound: start.sound.as_ref(), comet: start.comet.as_ref(), panes: Some(&theirs), work: work.as_ref() };
    let found: Found = bag.program(&place).map_err(|e| format!("{place}: {e}"))?;
    let name = called(&found.name).to_string();
    let trouble = |e: Error| format!("{name}: {e}");
    let (from, to) = pipe(PIPE).map_err(trouble)?;
    let (their_keys, keys) = pipe(KEYS).map_err(trouble)?;
    let args: Vec<&str> = start.args[first + 1..].iter().map(String::as_str).collect();
    let process = bag.start(&found, &args, Out::Stream(to), |l| l.keys(their_keys, COLS as u16, ROWS as u16)).map_err(trouble)?;
    let mut guest = Guest { process, keys, make: found.make, held: Vec::new() };
    let mut term = Term::new(COLS, ROWS);
    let mut screen: Option<Screen> = None;
    let mut title = name.clone();
    let mut said = String::new();
    let (mut open, mut over, mut drew, mut gone) = (true, None::<(bool, String)>, false, false);
    let (mut draws_itself, mut first_text) = (false, None);
    let born = time::since_start();
    let mut part = [0u8; 4096];
    loop {
        let mut watch = Vec::new();
        if open {
            watch.push(Watch::new(&from.0, Ready::READABLE | Ready::HANGUP));
        } else if over.is_none() {
            watch.push(Watch::new(guest.process.handle(), Ready::READABLE | Ready::HANGUP));
        }
        if !guest.held.is_empty() && over.is_none() {
            watch.push(Watch::new(&guest.keys.0, Ready::WRITABLE | Ready::HANGUP));
        }
        if let Some(h) = screen.as_ref().and_then(|s| s.pane.handle()) {
            watch.push(Watch::new(h, Ready::READABLE | Ready::HANGUP));
        }
        watch.push(Watch::new(&asked.0, Ready::READABLE));
        let limit = if screen.as_ref().is_some_and(|s| s.pane.has_news()) { Duration::ZERO } else if screen.is_none() && !draws_itself { MAY_DRAW } else { Duration::from_secs(5) };
        let _ = wait_any(&mut watch, Some(limit));
        drop(watch);
        while let Ok(ask) = asked.try_receive() {
            draws_itself = true;
            onward.send(&ask.bytes, ask.handles).map_err(trouble)?;
        }
        for _ in 0..READS {
            match from.try_read(&mut part) {
                _ if !open => break,
                Err(Error::NotReady) => break,
                Ok(0) | Err(_) => open = false,
                Ok(n) => {
                    term.write(&crlf(&part[..n], &mut said));
                    let reply = core::mem::take(&mut term.reply);
                    guest.type_bytes(&reply).map_err(trouble)?;
                }
            }
        }
        guest.pass_on();
        drew |= term.on_other();
        let mut all = false;
        if over.is_none() {
            if let Some(end) = guest.process.ending().map_err(trouble)? {
                while let Ok(n @ 1..) = from.try_read(&mut part) {
                    term.write(&crlf(&part[..n], &mut said));
                }
                open = false;
                let how = ending(end);
                if gone || how.0 && (drew || draws_itself || term.is_blank()) {
                    return Ok(());
                }
                if screen.is_none() && (draws_itself || term.is_blank()) {
                    return Err(format!("{name}: {}", how.1));
                }
                over = Some(how);
                all = true;
            }
        }
        let now = time::since_start();
        if first_text.is_none() && !term.is_blank() {
            first_text = Some(now);
        }
        let may_open = if found.make == Make::Native { first_text.is_some_and(|t| now - t >= MAY_DRAW) || over.is_some() } else { first_text.is_some() || now - born >= OPENS_AFTER };
        if screen.is_none() && !gone && !draws_itself && may_open {
            match Screen::open(&start, &title) {
                Ok(s) => screen = Some(s),
                Err(e) => {
                    let _ = guest.process.kill();
                    return Err(format!("{name}: no window ({e})"));
                }
            }
            all = true;
        }
        let Some(s) = &mut screen else { continue };
        while let Some(told) = s.pane.try_next().map_err(trouble)? {
            match told {
                Tell::Size { .. } => {
                    s.fit();
                    all = true;
                }
                Tell::Key(k) if over.is_some() => {
                    if k.how == How::Down && matches!(k.sym, 1 | 4) {
                        return Ok(());
                    }
                }
                Tell::Key(k) if k.held & HELD_SHIFT != 0 && matches!(k.sym, 11 | 12) => {
                    if k.how != How::Up {
                        s.back = if k.sym == 11 { (s.back + ROWS - 2).min(term.past()) } else { s.back.saturating_sub(ROWS - 2) };
                        all = true;
                    }
                }
                Tell::Key(k) => {
                    let bytes = typed(&k, term.far_arrows);
                    if !bytes.is_empty() {
                        all |= core::mem::take(&mut s.back) > 0;
                        guest.type_bytes(&bytes).map_err(trouble)?;
                    }
                }
                Tell::Roll { y, .. } => {
                    s.rolled -= y as i32;
                    let rows = s.rolled / s.cell.1.max(1);
                    s.rolled -= rows * s.cell.1;
                    let back = (s.back as i32 + rows).clamp(0, term.past() as i32) as usize;
                    all |= back != s.back;
                    s.back = back;
                }
                Tell::Close if over.is_some() => return Ok(()),
                Tell::Close => {
                    gone = true;
                    let _ = guest.process.kill();
                }
                Tell::Ended(_) => {
                    let _ = guest.process.kill();
                    return Ok(());
                }
                _ => {}
            }
        }
        if !term.title.is_empty() && term.title != title {
            title = term.title.clone();
            s.pane.set_title(&title).map_err(trouble)?;
        }
        let rows = term.take_changed();
        let words = over.as_ref().map(|o| format!("{name}: {}. Enter closes this window.", o.1));
        if !gone {
            s.draw(&term, all, &rows, words.as_deref()).map_err(trouble)?;
        }
    }
}

/// Programs end their lines with one letter; a screen wants two. What was said last is kept for the log.
fn crlf(bytes: &[u8], said: &mut String) -> Vec<u8> {
    let mut out = Vec::with_capacity(bytes.len() + 16);
    for &b in bytes {
        if b == b'\n' {
            out.push(b'\r');
            aphelion::println!("{said}");
            said.clear();
        } else if (0x20..0x7F).contains(&b) && said.len() < 200 {
            said.push(b as char);
        }
        out.push(b);
    }
    out
}
