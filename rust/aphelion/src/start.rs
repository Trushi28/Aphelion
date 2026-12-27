use crate::channel::{Channel, MAX_BYTES, MAX_HANDLES, Message};
use crate::comet::Comet;
use crate::error::{Error, Result, check};
use crate::file::{self, File, Folder, Kind};
use crate::handle::Handle;
use crate::heap::unmap;
use crate::io::{ERRORS, OUT, Sink, Stream};
use crate::pane::Panes;
use crate::raw::{PAGE, sys};
use crate::sound::Speaker;
use alloc::string::String;
use alloc::vec::Vec;

pub(crate) const MAGIC: u32 = 0x5453_5041;
pub(crate) const VERSION: u16 = 6;
pub(crate) const HEADER: usize = 28;
pub(crate) const MAX_ARGS: usize = 1024;
pub(crate) const MAX_ENV: usize = 256;
pub(crate) const MAX_LONG_TEXT: usize = 128 * 1024;
pub(crate) const SLOTS: usize = 14;
pub(crate) const PROGRAM: usize = 0;
pub(crate) const DIRECTORY: usize = 1;
pub(crate) const INPUT: usize = 2;
pub(crate) const OUTPUT: usize = 3;
pub(crate) const WORK: usize = 4;
pub(crate) const ERRORS_SLOT: usize = 5;
pub(crate) const TEXT: usize = 6;
pub(crate) const HOST: usize = 7;
pub(crate) const KEYS: usize = 8;
pub(crate) const SOUND: usize = 10;
pub(crate) const COMET: usize = 11;
pub(crate) const PANES: usize = 12;
pub(crate) const PARTNER: usize = 13;
pub(crate) const FLAG_NULL_OUTPUT: u16 = 8;
pub(crate) const FLAG_NULL_ERRORS: u16 = 16;
pub(crate) const FLAG_TERMINALS: u16 = 32 | 64 | 128;
const FLAG_COMMAND_LINE: u16 = 1;
const FLAG_START_AT: u16 = 2;
const FLAG_ALL: u16 = 511;

pub const BAD_START: i64 = 125;
pub const PANICKED: i64 = 101;

#[derive(Debug, Default)]
pub struct Start {
    pub args: Vec<String>,
    pub environment: Vec<String>,
    pub program: Option<File>,
    pub home: Option<Folder>,
    pub work: Option<Folder>,
    pub input: Option<Stream>,
    pub keys: Option<Stream>,
    pub screen: Option<(u16, u16)>,
    pub sound: Option<Speaker>,
    pub comet: Option<Comet>,
    pub panes: Option<Panes>,
    pub parent: Option<Channel>,
}

#[derive(Debug, PartialEq, Eq)]
struct Header {
    flags: u16,
    args: usize,
    environment: usize,
    present: u32,
    text: usize,
    columns: u16,
    rows: u16,
}

fn header(bytes: &[u8], handles: usize) -> Result<Header> {
    if bytes.len() < HEADER || bytes.len() > MAX_BYTES {
        return Err(Error::Invalid);
    }
    let word = |at: usize| u32::from_le_bytes([bytes[at], bytes[at + 1], bytes[at + 2], bytes[at + 3]]);
    let half = |at: usize| u16::from_le_bytes([bytes[at], bytes[at + 1]]);
    let h = Header { flags: half(6), args: word(8) as usize, environment: word(12) as usize, present: word(16), text: word(20) as usize, columns: half(24), rows: half(26) };
    let apart = h.present & 1 << TEXT != 0;
    let sound = word(0) == MAGIC
        && half(4) == VERSION
        && h.flags & !FLAG_ALL == 0
        && h.present >> SLOTS == 0
        && h.args <= MAX_ARGS
        && h.environment <= MAX_ENV
        && h.present.count_ones() as usize == handles
        && if apart { bytes.len() == HEADER && h.text != 0 && h.text <= MAX_LONG_TEXT } else { h.text == bytes.len() - HEADER };
    if sound { Ok(h) } else { Err(Error::Invalid) }
}

fn strings(h: &Header, text: &[u8]) -> Result<(Vec<String>, Vec<String>)> {
    let wanted = h.args + h.environment + (h.flags & FLAG_START_AT != 0) as usize;
    let mut all = Vec::new();
    if let Some((&last, body)) = text.split_last() {
        if last != 0 {
            return Err(Error::Invalid);
        }
        for part in body.split(|&b| b == 0) {
            all.push(String::from_utf8(part.to_vec()).map_err(|_| Error::NotText)?);
        }
    }
    if all.len() != wanted {
        return Err(Error::Invalid);
    }
    all.truncate(h.args + h.environment);
    let environment = all.split_off(h.args);
    if h.flags & FLAG_COMMAND_LINE != 0 {
        return Err(Error::Invalid);
    }
    Ok((all, environment))
}

fn long_text(object: &Handle, bytes: usize) -> Result<Vec<u8>> {
    let pages = check(sys!(VMO_SIZE, object.raw()))? as usize;
    if pages < bytes.div_ceil(PAGE) {
        return Err(Error::Invalid);
    }
    let at = check(sys!(VM_MAP, object.raw(), 0, 0, bytes.div_ceil(PAGE), 1))? as usize;
    let text = unsafe { core::slice::from_raw_parts(at as *const u8, bytes) }.to_vec();
    unmap(at, bytes);
    Ok(text)
}

fn sink(handle: Option<Handle>, discard: bool, otherwise: Sink) -> Sink {
    match handle {
        _ if discard => Sink::Nowhere,
        None => otherwise,
        Some(h) if file::about(&h).is_ok_and(|a| a.kind == Kind::File) => Sink::File(File(h)),
        Some(h) => Sink::Stream(Stream(h)),
    }
}

fn accept(message: Message) -> Result<Start> {
    let h = header(&message.bytes, message.handles.len())?;
    let mut given = message.handles.into_iter();
    let mut slot: [Option<Handle>; SLOTS] = core::array::from_fn(|i| if h.present & 1 << i != 0 { given.next() } else { None });
    let (args, environment) = match slot[TEXT].take() {
        Some(object) => strings(&h, &long_text(&object, h.text)?)?,
        None => strings(&h, &message.bytes[HEADER..])?,
    };
    *OUT.lock() = sink(slot[OUTPUT].take(), h.flags & FLAG_NULL_OUTPUT != 0, Sink::Log);
    *ERRORS.lock() = sink(slot[ERRORS_SLOT].take(), h.flags & FLAG_NULL_ERRORS != 0, Sink::SameAsOut);
    let name = args.first().cloned().unwrap_or_default();
    Ok(Start {
        args,
        environment,
        program: slot[PROGRAM].take().map(File),
        home: slot[DIRECTORY].take().map(Folder),
        work: slot[WORK].take().map(Folder),
        input: slot[INPUT].take().map(Stream),
        keys: slot[KEYS].take().map(Stream),
        screen: (h.columns != 0).then_some((h.columns, h.rows)),
        sound: slot[SOUND].take().map(Speaker::new),
        comet: slot[COMET].take().map(|line| Comet::new(line, &name)),
        panes: slot[PANES].take().map(|line| Panes::new(line, &name)),
        parent: None,
    })
}

pub trait Outcome {
    fn status(self) -> i64;
}

impl Outcome for () {
    fn status(self) -> i64 {
        0
    }
}

impl Outcome for i64 {
    fn status(self) -> i64 {
        self
    }
}

impl<T: Outcome, E: core::fmt::Display> Outcome for core::result::Result<T, E> {
    fn status(self) -> i64 {
        match self {
            Ok(value) => value.status(),
            Err(e) => {
                crate::eprintln!("{e}");
                1
            }
        }
    }
}

#[doc(hidden)]
pub fn enter<T: Outcome>(channel: u64, run: fn(Start) -> T) -> i64 {
    let start = if channel == 0 {
        Ok(Start::default())
    } else {
        let parent = Channel(unsafe { Handle::from_raw(channel) });
        parent.receive().and_then(accept).map(|start| Start { parent: Some(parent), ..start })
    };
    match start {
        Ok(start) => run(start).status(),
        Err(e) => {
            crate::eprintln!("the start message is not valid: {e}");
            BAD_START
        }
    }
}

pub(crate) fn encode(args: &[&str], environment: &[&str], present: u32, flags: u16, screen: (u16, u16)) -> Result<(Vec<u8>, Option<Vec<u8>>)> {
    if args.len() > MAX_ARGS || environment.len() > MAX_ENV {
        return Err(Error::Limit);
    }
    let mut text = Vec::new();
    for part in args.iter().chain(environment) {
        if part.contains('\0') {
            return Err(Error::Invalid);
        }
        text.extend_from_slice(part.as_bytes());
        text.push(0);
    }
    if text.len() > MAX_LONG_TEXT {
        return Err(Error::TooBig);
    }
    let apart = text.len() > MAX_BYTES - HEADER;
    let present = if apart { present | 1 << TEXT } else { present };
    let mut bytes = Vec::with_capacity(MAX_BYTES);
    bytes.extend_from_slice(&MAGIC.to_le_bytes());
    bytes.extend_from_slice(&VERSION.to_le_bytes());
    bytes.extend_from_slice(&flags.to_le_bytes());
    for n in [args.len() as u32, environment.len() as u32, present, text.len() as u32, screen.0 as u32 | (screen.1 as u32) << 16] {
        bytes.extend_from_slice(&n.to_le_bytes());
    }
    if apart {
        return Ok((bytes, Some(text)));
    }
    bytes.extend_from_slice(&text);
    Ok((bytes, None))
}

const _: () = assert!(SLOTS <= MAX_HANDLES);

#[cfg(test)]
mod tests {
    use super::*;

    fn read(bytes: &[u8], handles: usize) -> Result<(Vec<String>, Vec<String>)> {
        let h = header(bytes, handles)?;
        strings(&h, if h.present & 1 << TEXT != 0 { &[] } else { &bytes[HEADER..] })
    }

    #[test]
    fn what_is_written_is_read_back() {
        for (args, environment) in [(vec!["tour"], vec![]), (vec!["a", "", "caf\u{e9} \u{20b9}"], vec!["HOME=/", ""]), (vec![], vec![])] {
            let (bytes, apart) = encode(&args, &environment, 1 << OUTPUT, 0, (0, 0)).unwrap();
            assert!(apart.is_none());
            assert_eq!(read(&bytes, 1).unwrap(), (args.iter().map(|s| s.to_string()).collect(), environment.iter().map(|s| s.to_string()).collect()));
        }
    }

    #[test]
    fn text_moves_apart_exactly_when_it_no_longer_fits() {
        let room = MAX_BYTES - HEADER;
        let fits = "x".repeat(room - 1);
        let (bytes, apart) = encode(&[&fits], &[], 0, 0, (0, 0)).unwrap();
        assert!(apart.is_none() && bytes.len() == MAX_BYTES);
        let long = "x".repeat(room);
        let (bytes, apart) = encode(&[&long], &[], 0, 0, (0, 0)).unwrap();
        assert!(bytes.len() == HEADER && apart.unwrap().len() == room + 1);
        let h = header(&bytes, 1).unwrap();
        assert!(h.present == 1 << TEXT && h.text == room + 1);
        assert_eq!(header(&bytes, 0), Err(Error::Invalid));
    }

    #[test]
    fn limits_are_refused() {
        assert_eq!(encode(&vec![""; MAX_ARGS + 1], &[], 0, 0, (0, 0)).unwrap_err(), Error::Limit);
        assert_eq!(encode(&[], &vec![""; MAX_ENV + 1], 0, 0, (0, 0)).unwrap_err(), Error::Limit);
        assert_eq!(encode(&["a\0b"], &[], 0, 0, (0, 0)).unwrap_err(), Error::Invalid);
        assert_eq!(encode(&[&"x".repeat(MAX_LONG_TEXT)], &[], 0, 0, (0, 0)).unwrap_err(), Error::TooBig);
        assert!(encode(&[&"x".repeat(MAX_LONG_TEXT - 1)], &[], 0, 0, (0, 0)).is_ok());
    }

    #[test]
    fn each_broken_field_is_refused() {
        let (good, _) = encode(&["one", "two"], &["K=v"], 1 << WORK, 0, (0, 0)).unwrap();
        assert!(read(&good, 1).is_ok());
        for (at, value) in [(0, 0u8), (4, 9), (7, 0x80), (8, 3), (12, 0), (18, 1), (20, 1), (good.len() - 1, b'x'), (HEADER, 0xFF)] {
            let mut bad = good.clone();
            bad[at] = value;
            assert!(read(&bad, 1).is_err(), "byte {at}");
        }
        for length in 0..good.len() {
            assert!(read(&good[..length], 1).is_err(), "length {length}");
        }
        assert!(read(&good, 0).is_err() && read(&good, 2).is_err());
    }

    #[test]
    fn random_damage_never_panics() {
        let (good, _) = encode(&["one", "two", "three"], &["K=v"], 3, 0, (0, 0)).unwrap();
        let mut state = 0x9E37_79B9_7F4A_7C15u64;
        let mut next = || {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            state as usize
        };
        for _ in 0..300_000 {
            let mut bad = good.clone();
            for _ in 0..1 + next() % 4 {
                let at = next() % bad.len();
                bad[at] = next() as u8;
            }
            bad.truncate(bad.len() - next() % 3);
            if let Ok((args, environment)) = read(&bad, next() % 13) {
                assert!(args.len() <= MAX_ARGS && environment.len() <= MAX_ENV);
            }
        }
    }
}
