#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use aphelion::io::pipe;
use aphelion::channel::Channel;
use aphelion::pane::Panes;
use aphelion::pane::canvas::talk::{HELD_SHIFT, How, Tell};
use aphelion::process::{Ending, Out};
use aphelion::{Error, Ready, Start, Watch, time, wait_any};
use core::time::Duration;
use halo::bag::{Bag, Found};
use halo::places::{Make, called};
use halo::screen::{Guest, Screen, typed};
use halo::term::Term;

const COLS: usize = 92;
const ROWS: usize = 28;
const PIPE: usize = 16 * 1024;
const KEYS: usize = 4096;
const READS: usize = 24;
const OPENS_AFTER: Duration = Duration::from_millis(600);
const MAY_DRAW: Duration = Duration::from_millis(300);

aphelion::main!(run);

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
    let mut guest = Guest::new(process, keys, found.make);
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
            match start.panes.as_ref().ok_or(Error::NotFound).and_then(|p| Screen::open(p, &title, COLS, ROWS)) {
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
                    s.fit(COLS, ROWS);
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
                    all |= s.roll(y as i32, term.past());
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
