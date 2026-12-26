//! Looks for the touchpads and touch screens that hang on an I2C bus, which no bus can tell about by itself.

use crate::aml::{Answer, Machine, ROOT, Trouble, Value, World};
use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;

const PRESENT: u64 = 1;
const WORKING: u64 = 8;
const HID_OVER_I2C: [&str; 2] = ["PNP0C50", "ACPI0C50"];
const PCI_ROOTS: [&str; 2] = ["PNP0A03", "PNP0A08"];
const AMD_PINS: [&str; 3] = ["AMDI0030", "AMDI0031", "AMD0030"];
const HID_QUESTIONS: [u8; 16] = [0xF7, 0xF6, 0xDF, 0x3C, 0x67, 0x42, 0x55, 0x45, 0xAD, 0x05, 0xB3, 0x0A, 0x3D, 0x89, 0x38, 0xDE];
const FAST: u32 = 400_000;
const MOST_PADS: usize = 8;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Place {
    Memory(u64),
    Pci { device: u8, function: u8 },
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Pin {
    pub pins: u64,
    pub number: u16,
    pub low: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Pad {
    pub path: String,
    pub id: String,
    pub bus: Place,
    /// How long the clock line is high and low, and how long data is held, as the firmware wants it for this speed.
    pub pace: Option<[u16; 3]>,
    pub speed: u32,
    pub address: u16,
    pub register: Option<u16>,
    pub pin: Option<Pin>,
}

impl Pad {
    /// The pad as one line of words for the kernel, every number in base 16.
    pub fn line(&self) -> String {
        let (kind, at) = match self.bus {
            Place::Memory(at) => ("memory", at),
            Place::Pci { device, function } => ("pci", u64::from(device) << 3 | u64::from(function)),
        };
        let [high, low, hold] = self.pace.unwrap_or_default();
        let pin = self.pin.unwrap_or(Pin { pins: 0, number: 0, low: false });
        let id: String = self.id.chars().take(16).collect();
        format!(
            "pad\t{id}\t{kind}\t{at:x}\t{high:x}\t{low:x}\t{hold:x}\t{:x}\t{:x}\t{:x}\t{:x}\t{:x}\t{:x}",
            self.speed,
            self.address,
            self.register.unwrap_or(0),
            pin.pins,
            pin.number,
            u8::from(pin.low)
        )
    }
}

/// What a list of resources says that matters here.
#[derive(Debug, Default, Clone, PartialEq, Eq)]
pub struct Needs {
    pub memory: Option<u64>,
    pub i2c: Option<(u16, u32, String)>,
    pub pin: Option<(u16, bool, String)>,
}

fn word(b: &[u8], at: usize) -> Option<u16> {
    Some(u16::from_le_bytes(b.get(at..at + 2)?.try_into().ok()?))
}

fn long(b: &[u8], at: usize) -> Option<u32> {
    Some(u32::from_le_bytes(b.get(at..at + 4)?.try_into().ok()?))
}

fn quad(b: &[u8], at: usize) -> Option<u64> {
    Some(u64::from_le_bytes(b.get(at..at + 8)?.try_into().ok()?))
}

fn text(b: &[u8], at: usize) -> Option<String> {
    let rest = b.get(at..)?;
    let end = rest.iter().position(|&c| c == 0)?;
    core::str::from_utf8(&rest[..end]).ok().map(String::from)
}

pub fn needs(mut b: &[u8]) -> Needs {
    let mut n = Needs::default();
    while let Some(&tag) = b.first() {
        let (head, length) = if tag & 0x80 == 0 {
            (1, usize::from(tag & 7))
        } else {
            let Some(length) = word(b, 1) else { break };
            (3, length.into())
        };
        if tag & 0xF8 == 0x78 {
            break;
        }
        let Some(one) = b.get(..head + length) else { break };
        let _ = take(&mut n, tag, one);
        b = &b[head + length..];
    }
    n
}

fn take(n: &mut Needs, tag: u8, b: &[u8]) -> Option<()> {
    let memory = match tag {
        0x85 | 0x86 => long(b, 4)?.into(),
        0x87 if *b.get(3)? == 0 => long(b, 10)?.into(),
        0x8A if *b.get(3)? == 0 => quad(b, 14)?,
        0x8E if *b.get(5)? == 1 && n.i2c.is_none() => {
            let own = usize::from(word(b, 10)?);
            n.i2c = Some((word(b, 16)?, long(b, 12)?, text(b, 12 + own)?));
            return Some(());
        }
        0x8C if *b.get(4)? == 0 && n.pin.is_none() => {
            let number = word(b, word(b, 14)?.into())?;
            n.pin = Some((number, word(b, 7)? >> 1 & 3 == 1, text(b, word(b, 17)?.into())?));
            return Some(());
        }
        _ => return Some(()),
    };
    if n.memory.is_none() && memory != 0 {
        n.memory = Some(memory);
    }
    Some(())
}

/// The seven letters and digits that are packed into a number.
pub fn unpack_id(v: u64) -> String {
    let v = (v as u32).swap_bytes();
    let letter = |at: u32| char::from(b'@' + (v >> at & 31) as u8);
    format!("{}{}{}{:04X}", letter(26), letter(21), letter(16), v & 0xFFFF)
}

pub fn ids<M: Machine>(w: &mut World<M>, n: u32) -> Vec<String> {
    let mut all = Vec::new();
    for name in [b"_HID", b"_CID"] {
        let Ok(v) = w.ask(n, name, &[]) else { continue };
        let items = match v {
            Value::Pack(p) => p.borrow().clone(),
            v => alloc::vec![v],
        };
        for v in items {
            match v {
                Value::Int(i) => all.push(unpack_id(i)),
                Value::Text(t) => all.push(String::from_utf8_lossy(&t.borrow()).into_owned()),
                _ => {}
            }
        }
    }
    all
}

fn known(ids: &[String], among: &[&str]) -> bool {
    ids.iter().any(|id| among.contains(&id.as_str()))
}

fn number<M: Machine>(w: &mut World<M>, n: u32, name: &[u8; 4]) -> Answer<u64> {
    match w.ask(n, name, &[])? {
        Value::Int(i) => Ok(i),
        _ => Err(Trouble::Wrong),
    }
}

fn status<M: Machine>(w: &mut World<M>, n: u32) -> u64 {
    if w.has(n, b"_STA") { number(w, n, b"_STA").unwrap_or(0) } else { 0xF }
}

fn resources<M: Machine>(w: &mut World<M>, n: u32) -> Option<Needs> {
    match w.ask(n, b"_CRS", &[]).ok()? {
        Value::Bytes(b) => Some(needs(&b.borrow())),
        _ => None,
    }
}

/// Does what a system does first with the tables: every device that is there gets its first call, those above before those below.
pub fn wake<M: Machine>(w: &mut World<M>) -> Vec<u32> {
    let _ = w.ask(ROOT, b"_INI", &[]);
    if let Some(sb) = w.named(ROOT, "\\_SB") {
        let _ = w.ask(sb, b"_INI", &[]);
    }
    let mut here = Vec::new();
    let mut waiting: Vec<u32> = alloc::vec![ROOT];
    while let Some(n) = waiting.pop() {
        if w.is_device(n) {
            let status = status(w, n);
            if status & PRESENT != 0 {
                let _ = w.ask(n, b"_INI", &[]);
                here.push(n);
            } else if status & WORKING == 0 {
                continue;
            }
        }
        let below: Vec<u32> = w.children(n).collect();
        waiting.extend(below.into_iter().rev());
    }
    here
}

fn bus<M: Machine>(w: &mut World<M>, n: u32) -> Option<Place> {
    if let Some(at) = resources(w, n).and_then(|r| r.memory) {
        return Some(Place::Memory(at));
    }
    let at = number(w, n, b"_ADR").ok()?;
    let above = w.parent(n)?;
    let root = ids(w, above);
    if !known(&root, &PCI_ROOTS) || number(w, above, b"_BBN").unwrap_or(0) != 0 {
        return None;
    }
    Some(Place::Pci { device: u8::try_from(at >> 16).ok().filter(|&d| d < 32)?, function: u8::try_from(at & 0xFFFF).ok().filter(|&f| f < 8)? })
}

fn pace<M: Machine>(w: &mut World<M>, n: u32, speed: u32) -> Option<[u16; 3]> {
    let Value::Pack(p) = w.ask(n, if speed >= FAST { b"FMCN" } else { b"SSCN" }, &[]).ok()? else { return None };
    let p = p.borrow();
    let mut out = [0; 3];
    for (to, v) in out.iter_mut().zip(p.iter()) {
        let Value::Int(v) = v else { return None };
        *to = u16::try_from(*v).ok()?;
    }
    (p.len() >= 3 && out[0] > 0 && out[1] > 0).then_some(out)
}

fn pad<M: Machine>(w: &mut World<M>, n: u32, here: &[u32]) -> Option<Pad> {
    let id = ids(w, n).into_iter().next()?;
    let needs = resources(w, n)?;
    let (address, speed, from) = needs.i2c?;
    let master = w.named(n, &from).filter(|m| here.contains(m))?;
    let bus = bus(w, master)?;
    let pace = pace(w, master, speed);
    let question = [Value::bytes(&HID_QUESTIONS), Value::Int(1), Value::Int(1), Value::Pack(Default::default())];
    let register = match w.ask(n, b"_DSM", &question) {
        Ok(Value::Int(i)) => u16::try_from(i).ok(),
        _ => None,
    };
    let pin = needs.pin.and_then(|(number, low, from)| {
        let pins = w.named(n, &from)?;
        if !known(&ids(w, pins), &AMD_PINS) {
            return None;
        }
        Some(Pin { pins: resources(w, pins)?.memory?, number, low })
    });
    Some(Pad { path: w.path_of(n), id, bus, pace, speed, address, register, pin })
}

pub fn pads<M: Machine>(w: &mut World<M>) -> Vec<Pad> {
    let here = wake(w);
    let mut found = Vec::new();
    for &n in &here {
        if found.len() < MOST_PADS && known(&ids(w, n), &HID_OVER_I2C) {
            found.extend(pad(w, n, &here));
        }
    }
    found
}
