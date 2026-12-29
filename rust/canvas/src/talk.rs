use crate::area::Area;
use crate::shell::{News, Order};
use alloc::string::String;
use alloc::vec::Vec;

pub const MAGIC: [u8; 4] = *b"PANE";
pub const VERSION: u8 = 1;
pub const MOST_BYTES: usize = 256;
pub const MOST_NAME: usize = 48;
pub const MOST_TITLE: usize = 120;
pub const MOST_AREAS: usize = 30;
pub const MOST_SIDE: i32 = 8192;
pub const MOST_KEPT: usize = 1 << 20;
/// Asks on the line, with a channel, what the screen is like; the answer is one `Tell::Look`.
pub const LOOK: [u8; 5] = *b"LOOK\x01";

pub type Seat = [u8; 16];

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Ask {
    pub w: u16,
    pub h: u16,
    pub seat: Seat,
    pub name: String,
    pub title: String,
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
#[repr(u8)]
pub enum Shape {
    #[default]
    Arrow = 0,
    Hand = 1,
    Text = 2,
    Cross = 3,
    Move = 4,
    Wide = 5,
    Tall = 6,
    Falling = 7,
    Rising = 8,
    None = 9,
}

const SHAPES: [Shape; 10] = [Shape::Arrow, Shape::Hand, Shape::Text, Shape::Cross, Shape::Move, Shape::Wide, Shape::Tall, Shape::Falling, Shape::Rising, Shape::None];

/// Where a leaf lies. It turns to the other side when there is no room.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
#[repr(u8)]
pub enum Side {
    #[default]
    Below = 0,
    Beside = 1,
}

/// A small pane without a frame that belongs to another one, such as a menu. The area is the thing it opens from, counted from the corner of that pane.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Leaf {
    pub from: Area,
    pub side: Side,
    pub w: u16,
    pub h: u16,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Say {
    Sheet { w: u16, h: u16 },
    Done { turn: u32, areas: Vec<Area> },
    Title(String),
    Limits { least: (u16, u16), most: (u16, u16) },
    Shape(Shape),
    Soon,
    Leaf(Leaf),
    Keep { bytes: u32 },
    Fetch,
    /// The window in front lets the one that knows this number come before it.
    Give { word: u64 },
    Take { word: u64 },
    Order(Order),
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub enum How {
    Up = 0,
    Down = 1,
    Again = 2,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub enum Touch {
    In = 0,
    Out = 1,
    Move = 2,
    Down = 3,
    Up = 4,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub enum Step {
    Begin = 0,
    Go = 1,
    End = 2,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Key {
    pub code: u16,
    pub how: How,
    pub held: u8,
    pub sym: u16,
    pub letter: u32,
}

pub const HELD_SHIFT: u8 = 1;
pub const HELD_CTRL: u8 = 2;
pub const HELD_ALT: u8 = 4;
pub const HELD_ALTGR: u8 = 8;
pub const HELD_STAR: u8 = 16;

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Tell {
    Open { w: u16, h: u16, scale: u16, seat: Seat },
    Size { w: u16, h: u16, scale: u16 },
    Seat(Seat),
    Back { turn: u32 },
    Tick { at_ns: u64 },
    Key(Key),
    Point { how: Touch, button: u8, held: u8, clicks: u8, x: i16, y: i16 },
    Roll { x: i16, y: i16 },
    Pinch { step: Step, scale: u16 },
    Front(bool),
    Close,
    Missed,
    Look { w: u16, h: u16, scale: u16 },
    Kept { turn: u32, bytes: u32 },
    Ended(String),
    News(News),
}

/// How far a leaf lies from the corner of the pane it belongs to, as the seat in its `Open` says it.
pub fn leaf_place(seat: &Seat) -> (i32, i32) {
    (i16::from_le_bytes([seat[0], seat[1]]) as i32, i16::from_le_bytes([seat[2], seat[3]]) as i32)
}

pub fn plain(text: &str, most: usize) -> String {
    let mut out = String::new();
    for c in text.chars().map(|c| if c.is_control() { ' ' } else { c }) {
        if out.len() + c.len_utf8() > most {
            break;
        }
        out.push(c);
    }
    out
}

pub(crate) struct Out(pub(crate) Vec<u8>);

impl Out {
    pub(crate) fn new(tag: u8) -> Out {
        let mut b = Vec::with_capacity(32);
        b.push(tag);
        Out(b)
    }

    pub(crate) fn half(mut self, v: u16) -> Out {
        self.0.extend_from_slice(&v.to_le_bytes());
        self
    }

    pub(crate) fn byte(mut self, v: u8) -> Out {
        self.0.push(v);
        self
    }

    pub(crate) fn bytes(mut self, v: &[u8]) -> Out {
        self.0.extend_from_slice(v);
        self
    }
}

pub(crate) struct In<'a>(pub(crate) &'a [u8]);

impl<'a> In<'a> {
    pub(crate) fn take(&mut self, n: usize) -> Option<&'a [u8]> {
        let (part, rest) = self.0.split_at_checked(n)?;
        self.0 = rest;
        Some(part)
    }

    pub(crate) fn byte(&mut self) -> Option<u8> {
        self.take(1).map(|b| b[0])
    }

    pub(crate) fn half(&mut self) -> Option<u16> {
        self.take(2).map(|b| u16::from_le_bytes([b[0], b[1]]))
    }

    pub(crate) fn word(&mut self) -> Option<u32> {
        self.take(4).map(|b| u32::from_le_bytes([b[0], b[1], b[2], b[3]]))
    }

    fn long(&mut self) -> Option<u64> {
        Some(self.word()? as u64 | (self.word()? as u64) << 32)
    }

    fn seat(&mut self) -> Option<Seat> {
        self.take(16)?.try_into().ok()
    }

    pub(crate) fn text(&mut self, most: usize) -> Option<String> {
        let text = core::str::from_utf8(core::mem::take(&mut self.0)).ok()?;
        (text.len() <= most).then(|| plain(text, most))
    }

    pub(crate) fn end<T>(self, v: T) -> Option<T> {
        self.0.is_empty().then_some(v)
    }
}

impl Ask {
    pub fn write(&self) -> Vec<u8> {
        let (name, title) = (plain(&self.name, MOST_NAME), plain(&self.title, MOST_TITLE));
        let mut b = MAGIC.to_vec();
        b.extend_from_slice(&[VERSION, name.len() as u8]);
        b.extend_from_slice(&self.w.to_le_bytes());
        b.extend_from_slice(&self.h.to_le_bytes());
        b.extend_from_slice(&self.seat);
        b.extend_from_slice(name.as_bytes());
        b.extend_from_slice(title.as_bytes());
        b
    }

    pub fn read(b: &[u8]) -> Option<Ask> {
        let mut r = In(b);
        if r.take(4)? != MAGIC || r.byte()? != VERSION {
            return None;
        }
        let long = r.byte()? as usize;
        let (w, h, seat) = (r.half()?, r.half()?, r.seat()?);
        let name = In(r.take(long)?).text(MOST_NAME)?;
        let title = r.text(MOST_TITLE)?;
        (w > 0 && h > 0 && w as i32 <= MOST_SIDE && h as i32 <= MOST_SIDE).then_some(Ask { w, h, seat, name, title })
    }
}

impl Say {
    pub fn write(&self) -> Vec<u8> {
        match self {
            Say::Sheet { w, h } => Out::new(b'S').half(*w).half(*h).0,
            Say::Done { turn, areas } => {
                assert!(areas.len() <= MOST_AREAS);
                let mut b = Out::new(b'D').bytes(&turn.to_le_bytes());
                for a in areas {
                    for v in [a.x, a.y, a.w, a.h] {
                        b = b.half(v.clamp(0, MOST_SIDE) as u16);
                    }
                }
                b.0
            }
            Say::Title(text) => Out::new(b'T').bytes(plain(text, MOST_TITLE).as_bytes()).0,
            Say::Limits { least, most } => Out::new(b'L').half(least.0).half(least.1).half(most.0).half(most.1).0,
            Say::Shape(s) => Out::new(b'P').byte(*s as u8).0,
            Say::Soon => Out::new(b'W').0,
            Say::Leaf(l) => {
                let near = |v: i32| v.clamp(i16::MIN as i32, i16::MAX as i32) as u16;
                Out::new(b'J').half(near(l.from.x)).half(near(l.from.y)).half(near(l.from.w)).half(near(l.from.h)).byte(l.side as u8).half(l.w).half(l.h).0
            }
            Say::Keep { bytes } => Out::new(b'K').bytes(&bytes.to_le_bytes()).0,
            Say::Fetch => Out::new(b'G').0,
            Say::Give { word } => Out::new(b'U').bytes(&word.to_le_bytes()).0,
            Say::Take { word } => Out::new(b'V').bytes(&word.to_le_bytes()).0,
            Say::Order(o) => o.write(),
        }
    }

    pub fn read(b: &[u8]) -> Option<Say> {
        let mut r = In(b);
        match r.byte()? {
            b'S' => {
                let (w, h) = (r.half()?, r.half()?);
                if w == 0 || h == 0 || w as i32 > MOST_SIDE || h as i32 > MOST_SIDE {
                    return None;
                }
                r.end(Say::Sheet { w, h })
            }
            b'D' => {
                let turn = r.word()?;
                let mut areas = Vec::new();
                while !r.0.is_empty() {
                    let mut side = || r.half().map(i32::from);
                    areas.push(Area::new(side()?, side()?, side()?, side()?));
                }
                (areas.len() <= MOST_AREAS).then_some(Say::Done { turn, areas })
            }
            b'T' => r.text(MOST_TITLE).map(Say::Title),
            b'L' => {
                let (least, most) = ((r.half()?, r.half()?), (r.half()?, r.half()?));
                r.end(Say::Limits { least, most })
            }
            b'P' => {
                let s = *SHAPES.get(r.byte()? as usize)?;
                r.end(Say::Shape(s))
            }
            b'W' => r.end(Say::Soon),
            b'J' => {
                let mut near = || r.half().map(|v| v as i16 as i32);
                let from = Area::new(near()?, near()?, near()?, near()?);
                let side = *[Side::Below, Side::Beside].get(r.byte()? as usize)?;
                let (w, h) = (r.half()?, r.half()?);
                let fine = from.w >= 0 && from.h >= 0 && w > 0 && h > 0 && w as i32 <= MOST_SIDE && h as i32 <= MOST_SIDE;
                r.end(Say::Leaf(Leaf { from, side, w, h })).filter(|_| fine)
            }
            b'K' => {
                let bytes = r.word()?;
                r.end(Say::Keep { bytes }).filter(|_| bytes as usize <= MOST_KEPT)
            }
            b'G' => r.end(Say::Fetch),
            b'U' => {
                let word = r.long()?;
                r.end(Say::Give { word })
            }
            b'V' => {
                let word = r.long()?;
                r.end(Say::Take { word })
            }
            _ => Order::read(b).map(Say::Order),
        }
    }
}

impl Tell {
    pub fn write(&self) -> Vec<u8> {
        match self {
            Tell::Open { w, h, scale, seat } => Out::new(b'o').half(*w).half(*h).half(*scale).bytes(seat).0,
            Tell::Size { w, h, scale } => Out::new(b's').half(*w).half(*h).half(*scale).0,
            Tell::Seat(seat) => Out::new(b'p').bytes(seat).0,
            Tell::Back { turn } => Out::new(b'b').bytes(&turn.to_le_bytes()).0,
            Tell::Tick { at_ns } => Out::new(b't').bytes(&at_ns.to_le_bytes()).0,
            Tell::Key(k) => Out::new(b'k').half(k.code).byte(k.how as u8).byte(k.held).half(k.sym).bytes(&k.letter.to_le_bytes()).0,
            Tell::Point { how, button, held, clicks, x, y } => Out::new(b'm').bytes(&[*how as u8, *button, *held, *clicks]).half(*x as u16).half(*y as u16).0,
            Tell::Roll { x, y } => Out::new(b'r').half(*x as u16).half(*y as u16).0,
            Tell::Pinch { step, scale } => Out::new(b'z').byte(*step as u8).half(*scale).0,
            Tell::Front(on) => Out::new(b'f').byte(*on as u8).0,
            Tell::Close => Out::new(b'c').0,
            Tell::Missed => Out::new(b'l').0,
            Tell::Look { w, h, scale } => Out::new(b'i').half(*w).half(*h).half(*scale).0,
            Tell::Kept { turn, bytes } => Out::new(b'y').bytes(&turn.to_le_bytes()).bytes(&bytes.to_le_bytes()).0,
            Tell::Ended(why) => Out::new(b'e').bytes(plain(why, MOST_TITLE).as_bytes()).0,
            Tell::News(n) => n.write(),
        }
    }

    pub fn read(b: &[u8]) -> Option<Tell> {
        let mut r = In(b);
        let tag = r.byte()?;
        let told = match tag {
            b'o' => Tell::Open { w: r.half()?, h: r.half()?, scale: r.half()?, seat: r.seat()? },
            b's' => Tell::Size { w: r.half()?, h: r.half()?, scale: r.half()? },
            b'p' => Tell::Seat(r.seat()?),
            b'b' => Tell::Back { turn: r.word()? },
            b't' => Tell::Tick { at_ns: r.long()? },
            b'k' => {
                let code = r.half()?;
                let how = *[How::Up, How::Down, How::Again].get(r.byte()? as usize)?;
                Tell::Key(Key { code, how, held: r.byte()?, sym: r.half()?, letter: r.word()? })
            }
            b'm' => {
                let how = *[Touch::In, Touch::Out, Touch::Move, Touch::Down, Touch::Up].get(r.byte()? as usize)?;
                Tell::Point { how, button: r.byte()?, held: r.byte()?, clicks: r.byte()?, x: r.half()? as i16, y: r.half()? as i16 }
            }
            b'r' => Tell::Roll { x: r.half()? as i16, y: r.half()? as i16 },
            b'z' => Tell::Pinch { step: *[Step::Begin, Step::Go, Step::End].get(r.byte()? as usize)?, scale: r.half()? },
            b'f' => Tell::Front(r.byte()? != 0),
            b'c' => Tell::Close,
            b'l' => Tell::Missed,
            b'i' => Tell::Look { w: r.half()?, h: r.half()?, scale: r.half()? },
            b'y' => Tell::Kept { turn: r.word()?, bytes: r.word()? },
            b'e' => return r.text(MOST_TITLE).map(Tell::Ended),
            _ => return News::read(b).map(Tell::News),
        };
        r.end(told)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::area::tests::dice;

    #[test]
    fn sizes_out_of_reach_are_refused() {
        let most = MOST_SIDE as u16;
        for (w, h, fine) in [(1, 1, true), (most, most, true), (0, 5, false), (5, 0, false), (most + 1, 5, false), (5, most + 1, false), (65535, 65535, false)] {
            let ask = Ask { w, h, ..Ask::default() };
            assert_eq!(Ask::read(&ask.write()).is_some(), fine, "{w} by {h}");
            assert_eq!(Say::read(&Say::Sheet { w, h }.write()).is_some(), fine, "{w} by {h}");
        }
    }

    fn says() -> Vec<Say> {
        vec![
            Say::Sheet { w: 640, h: 480 },
            Say::Done { turn: 0xDEAD_BEEF, areas: vec![] },
            Say::Done { turn: 7, areas: (0..MOST_AREAS as i32).map(|i| Area::new(i, 2 * i, 100, 8192)).collect() },
            Say::Title("caf\u{e9} \u{20b9}".into()),
            Say::Limits { least: (1, 2), most: (3, 4) },
            Say::Shape(Shape::Rising),
            Say::Soon,
            Say::Leaf(Leaf { from: Area::new(-5, 20, 300, 0), side: Side::Beside, w: 120, h: 400 }),
            Say::Keep { bytes: MOST_KEPT as u32 },
            Say::Fetch,
            Say::Give { word: 0x0102_0304_0506_0708 },
            Say::Take { word: u64::MAX },
        ]
    }

    fn tells() -> Vec<Tell> {
        vec![
            Tell::Open { w: 1, h: 2, scale: 150, seat: [9; 16] },
            Tell::Size { w: 65535, h: 1, scale: 100 },
            Tell::Seat([3; 16]),
            Tell::Back { turn: 88 },
            Tell::Tick { at_ns: 0x0102_0304_0506_0708 },
            Tell::Key(Key { code: 0x29, how: How::Again, held: 15, sym: 300, letter: 0x1F600 }),
            Tell::Point { how: Touch::Up, button: 3, held: 1, clicks: 2, x: -5, y: 3000 },
            Tell::Roll { x: -120, y: 32767 },
            Tell::Pinch { step: Step::End, scale: 1200 },
            Tell::Front(true),
            Tell::Close,
            Tell::Missed,
            Tell::Look { w: 1280, h: 760, scale: 125 },
            Tell::Kept { turn: 9, bytes: 70_000 },
            Tell::Ended("too many windows".into()),
        ]
    }

    #[test]
    fn everything_said_is_read_back_and_fits() {
        for s in says() {
            let b = s.write();
            assert!(b.len() <= MOST_BYTES);
            assert_eq!(Say::read(&b), Some(s));
        }
        for t in tells() {
            let b = t.write();
            assert!(b.len() <= MOST_BYTES);
            assert_eq!(Tell::read(&b), Some(t));
        }
        let ask = Ask { w: 600, h: 400, seat: [1; 16], name: "swatch".into(), title: "Colours \u{2014} one".into() };
        assert_eq!(Ask::read(&ask.write()), Some(ask));
        let longest = Ask { w: 1, h: 1, seat: [0; 16], name: "n".repeat(300), title: "\u{20b9}".repeat(300) }.write();
        assert!(longest.len() <= MOST_BYTES);
        let read = Ask::read(&longest).unwrap();
        assert!(read.name.len() == MOST_NAME && read.title.len() == MOST_TITLE);
    }

    #[test]
    fn cut_or_longer_messages_are_refused() {
        for b in says().iter().filter(|s| !matches!(s, Say::Title(_) | Say::Done { .. })).map(Say::write) {
            assert!((0..b.len()).all(|n| Say::read(&b[..n]).is_none()));
            assert_eq!(Say::read(&[&b[..], &[0]].concat()), None);
        }
        for b in tells().iter().filter(|t| !matches!(t, Tell::Ended(_))).map(Tell::write) {
            assert!((0..b.len()).all(|n| Tell::read(&b[..n]).is_none()));
            assert_eq!(Tell::read(&[&b[..], &[0]].concat()), None);
        }
        assert_eq!(Say::read(&Say::Sheet { w: 0, h: 5 }.write()), None);
        assert_eq!(Say::read(&Say::Sheet { w: 8193, h: 5 }.write()), None);
        assert_eq!(Say::read(&[&b"D\0\0\0\0"[..], &[0; 8 * (MOST_AREAS + 1)]].concat()), None);
        assert_eq!(Say::read(b"T\xFF"), None);
        assert_eq!(Say::read(&Say::Keep { bytes: MOST_KEPT as u32 + 1 }.write()), None);
        for l in [Leaf { w: 0, h: 5, ..Leaf::default() }, Leaf { w: 5, h: 8193, ..Leaf::default() }, Leaf { w: 5, h: 5, from: Area::new(0, 0, -1, 0), side: Side::Below }] {
            assert_eq!(Say::read(&Say::Leaf(l).write()), None);
        }
        assert_eq!(Ask::read(&Ask { w: 0, h: 1, ..Ask::default() }.write()), None);
    }

    #[test]
    fn random_bytes_never_panic_and_what_is_read_can_be_written() {
        let mut roll = dice(4242);
        let mut seeds: Vec<Vec<u8>> = says().iter().map(Say::write).chain(tells().iter().map(Tell::write)).collect();
        seeds.push(Ask { w: 5, h: 5, name: "a".into(), title: "b".into(), seat: [0; 16] }.write());
        for _ in 0..200_000 {
            let mut b = seeds[roll(seeds.len() as i32) as usize].clone();
            for _ in 0..roll(4) {
                let at = roll(b.len() as i32) as usize;
                b[at] = roll(256) as u8;
            }
            b.truncate(b.len() - roll(2) as usize);
            if let Some(s) = Say::read(&b) {
                let again = s.write();
                assert_eq!(Say::read(&again).map(|s| s.write()), Some(again));
            }
            if let Some(t) = Tell::read(&b) {
                assert_eq!(Tell::read(&t.write()), Some(t));
            }
            let _ = Ask::read(&b);
        }
    }

    #[test]
    fn titles_cannot_carry_control_letters() {
        assert_eq!(Say::read(b"Ta\x1b[2J\nb"), Some(Say::Title("a [2J b".into())));
    }
}
