#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::vec::Vec;
use aphelion::channel::Channel;
use aphelion::io::Stream;
use aphelion::shared::seen;
use aphelion::{Error, Result, Start, thread};
use sextant::aml::{Machine, World};
use sextant::find::pads;

const MEMORY: u8 = 0;
const MOST_TABLES: usize = 64;

aphelion::main!(run);

/// Asks the kernel for what lies at an address of the machine. The kernel says no to anything but the firmware's own.
struct Window(Stream);

impl Machine for Window {
    fn peek(&mut self, space: u8, address: u64, bytes: u8) -> Option<u64> {
        if space != MEMORY {
            return None;
        }
        let mut question = [0u8; 16];
        question[..8].copy_from_slice(&address.to_le_bytes());
        question[8..].copy_from_slice(&u64::from(bytes).to_le_bytes());
        self.0.write_all(&question).ok()?;
        let mut answer = [0u8; 8];
        (self.0.try_read(&mut answer).ok()? == answer.len()).then(|| u64::from_le_bytes(answer))
    }
}

fn number(b: &[u8], at: usize) -> Option<usize> {
    Some(u32::from_le_bytes(b.get(at..at + 4)?.try_into().ok()?) as usize)
}

/// The tables lie one after another behind their count and their lengths.
fn split(all: &'static [u8]) -> Option<Vec<&'static [u8]>> {
    let count = number(all, 0).filter(|&n| n <= MOST_TABLES)?;
    let mut at = 4 + 4 * count;
    let mut out = Vec::new();
    for i in 0..count {
        let end = at.checked_add(number(all, 4 + 4 * i)?)?;
        out.push(all.get(at..end)?);
        at = end;
    }
    Some(out)
}

fn look(tables: &[&'static [u8]], window: Window, parent: &Channel) -> Result<()> {
    let mut world = World::new(window);
    for t in tables {
        if world.load(t).is_err() {
            world.skipped += 1;
        }
    }
    for pad in pads(&mut world) {
        parent.send(pad.line().as_bytes(), Vec::new())?;
    }
    parent.send(format!("done\t{:x}\t{:x}\t{:x}", tables.len(), world.count(), world.skipped).as_bytes(), Vec::new())
}

fn run(start: Start) -> Result<()> {
    let parent = start.parent.ok_or(Error::Invalid)?;
    let mut handles = parent.receive()?.handles.into_iter();
    let (Some(object), Some(window)) = (handles.next(), handles.next()) else { return Err(Error::Invalid) };
    let tables = split(seen(&object)?).ok_or(Error::Invalid)?;
    thread::spawn(move || look(&tables, Window(Stream(window)), &parent))?.join()?
}
