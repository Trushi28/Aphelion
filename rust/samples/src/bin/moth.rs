//! Flutters around Cornea: asks for windows it does not want, sends nonsense, hands over the wrong things and leaves without a word. Its one good window must come through it all.
#![no_std]
#![no_main]

extern crate alloc;

use alloc::string::String;
use alloc::vec::Vec;
use aphelion::channel::Channel;
use aphelion::pane::canvas::talk::{Ask, Say, Seat, Shape, Tell};
use aphelion::pane::canvas::{Area, Canvas};
use aphelion::pane::{Pane, Panes};
use aphelion::shared::Shared;
use aphelion::{Error, Handle, Ready, Result, Start, println, time};
use core::time::Duration;

aphelion::main!(run);

const BEFORE: u32 = 0xFF2F_6F4F;
const AFTER: u32 = 0xFF7F_5F2F;
const MOST_HELD: usize = 12;
const PATIENCE: Duration = Duration::from_secs(5);

struct Dice(u32);

impl Dice {
    fn roll(&mut self, below: usize) -> usize {
        self.0 = self.0.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        (self.0 >> 12) as usize % below
    }

    fn bytes(&mut self, most: usize) -> Vec<u8> {
        (0..self.roll(most + 1)).map(|_| self.roll(256) as u8).collect()
    }

    fn half(&mut self) -> u16 {
        [0, 1, 7, 300, 1024, 8192, 8193, 65535][self.roll(8)]
    }
}

fn thing(d: &mut Dice) -> Result<Handle> {
    Ok(match d.roll(3) {
        0 => Channel::pair()?.0.0,
        1 => Shared::new(4096 * (1 + d.roll(4)))?.share_to_read()?,
        _ => Shared::new(4096 * (1 + d.roll(400)))?.share()?,
    })
}

fn things(d: &mut Dice, most: usize) -> Result<Vec<Handle>> {
    (0..d.roll(most + 1)).map(|_| thing(d)).collect()
}

/// Sends if there is room; that the other side has had enough is fine too.
fn send(to: &Channel, bytes: &[u8], handles: Vec<Handle>) -> bool {
    !matches!(to.send(bytes, handles), Err(Error::Closed))
}

fn ask(line: &Channel, d: &mut Dice) -> Result<Option<Channel>> {
    let (mine, theirs) = Channel::pair()?;
    let mut seat: Seat = [0; 16];
    if d.roll(2) == 0 {
        seat.iter_mut().for_each(|b| *b = d.roll(256) as u8);
    }
    let ask = Ask { w: 1 + d.half() % 8192, h: 1 + d.half() % 8192, seat, name: String::from("moth"), title: String::from_utf8_lossy(&d.bytes(40)).into_owned() };
    line.0.wait(Ready::WRITABLE, Some(PATIENCE))?;
    let sent = line.send(&ask.write(), Vec::from([theirs.0])).is_ok();
    Ok(sent.then_some(mine))
}

fn bother(talk: &Channel, d: &mut Dice) -> Result<bool> {
    let mut area = || Area::new(d.half().into(), d.half().into(), d.half().into(), d.half().into());
    let areas: Vec<Area> = (0..3).map(|_| area()).collect();
    let sheet = |w: u16, h: u16| Say::Sheet { w, h }.write();
    Ok(match d.roll(9) {
        0 => {
            let (bytes, handles) = (d.bytes(200), things(d, 3)?);
            send(talk, &bytes, handles)
        }
        1 => send(talk, &sheet(d.half().max(1), d.half().max(1)), things(d, 1)?),
        2 => send(talk, &sheet(64, 64), Vec::from([Shared::new(64 * 64 * 4)?.share()?])),
        3 => send(talk, &sheet(64, 64), Vec::from([Shared::new(64 * 64 * 4)?.share_to_read()?])),
        4 => send(talk, &Say::Done { turn: d.roll(9) as u32, areas }.write(), Vec::new()),
        5 => send(talk, &Say::Limits { least: (d.half(), d.half()), most: (d.half(), d.half()) }.write(), Vec::new()),
        6 => (0..40).all(|i| send(talk, &Say::Title(alloc::format!("moth {i}")).write(), Vec::new())),
        7 => (0..40).all(|_| send(talk, &Say::Soon.write(), Vec::new())),
        _ => {
            let heard = talk.try_receive();
            let _ = send(talk, &Say::Shape(Shape::Hand).write(), Vec::new());
            !matches!(heard, Err(Error::Closed))
        }
    })
}

fn paint(pane: &mut Pane, colour: u32) -> Result<()> {
    let whole = pane.area();
    pane.draw_all(|c: &mut Canvas| c.fill(whole, colour))
}

fn answers(pane: &mut Pane) -> Result<bool> {
    pane.soon()?;
    let end = time::since_start() + PATIENCE;
    while let Some(left) = end.checked_sub(time::since_start()) {
        match pane.next(Some(left))? {
            Some(Tell::Tick { .. }) => return Ok(true),
            Some(Tell::Missed) => return Ok(false),
            Some(_) => {}
            None => break,
        }
    }
    Ok(false)
}

fn flutter(panes: &Panes, rounds: usize, d: &mut Dice) -> Result<(usize, usize)> {
    let line = Channel::from_handle(panes.share()?).ok_or(Error::Invalid)?;
    let mut held: Vec<Channel> = Vec::new();
    let (mut asked, mut dropped) = (0, 0);
    for _ in 0..rounds {
        match d.roll(10) {
            0 => {
                let (bytes, handles) = (d.bytes(256), things(d, 4)?);
                line.0.wait(Ready::WRITABLE, Some(PATIENCE))?;
                let _ = line.send(&bytes, handles);
            }
            1 if held.len() < MOST_HELD => {
                held.extend(ask(&line, d)?);
                asked += 1;
            }
            2 if !held.is_empty() => drop(held.swap_remove(d.roll(held.len()))),
            _ if !held.is_empty() => {
                let i = d.roll(held.len());
                if !bother(&held[i], d)? {
                    held.swap_remove(i);
                    dropped += 1;
                }
            }
            _ => {}
        }
    }
    Ok((asked, dropped))
}

fn run(start: Start) -> Result<()> {
    let number = |at: usize, otherwise: usize| start.args.get(at).and_then(|a| a.parse().ok()).unwrap_or(otherwise);
    let (rounds, seed) = (number(1, 3000), number(2, 1));
    let panes = start.panes.as_ref().ok_or(Error::NotFound)?;
    let mut good = panes.open("good", 300, 200)?;
    paint(&mut good, BEFORE)?;
    let mut d = Dice(seed as u32);
    let (asked, dropped) = flutter(panes, rounds, &mut d)?;
    paint(&mut good, AFTER)?;
    let fine = answers(&mut good)?;
    println!("moth: asked for {asked} windows, was sent away {dropped} times, its good window is {}", if fine { "well" } else { "LOST" });
    while !matches!(good.next(None)?, Some(Tell::Close)) {}
    println!("moth: gone");
    Ok(())
}
