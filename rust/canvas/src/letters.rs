use crate::path::Path;
use alloc::vec::Vec;

const MAGIC: u32 = 0x5254_4C41;
const VERSION: u16 = 1;
const HEAD: usize = 20;
const RUN: usize = 8;
const KERN: usize = 6;
const MOST_CONTOURS: usize = 256;
const MOST_POINTS: usize = 4096;

#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
#[repr(u8)]
pub enum Face {
    Plain = 0,
    Strong = 1,
    Mono = 2,
    MonoStrong = 3,
}

const FACES: usize = 4;
const BORROWED: u16 = 0x8000;

impl Face {
    fn sister(self) -> Face {
        match self {
            Face::Plain => Face::Mono,
            Face::Strong => Face::MonoStrong,
            Face::Mono => Face::Plain,
            Face::MonoStrong => Face::Strong,
        }
    }
}

#[derive(Clone, Copy, Debug)]
struct Set<'a> {
    units: f32,
    up: f32,
    down: f32,
    x_height: f32,
    capital: f32,
    runs: &'a [u8],
    places: &'a [u8],
    wide: &'a [u8],
    kerns: &'a [u8],
    shapes: &'a [u8],
}

#[derive(Clone, Copy, Debug)]
pub struct Letters<'a> {
    sets: [Set<'a>; FACES],
}

fn half(b: &[u8], at: usize) -> u16 {
    b.get(at..at + 2).map_or(0, |b| u16::from_le_bytes([b[0], b[1]]))
}

fn word(b: &[u8], at: usize) -> u32 {
    b.get(at..at + 4).map_or(0, |b| u32::from_le_bytes([b[0], b[1], b[2], b[3]]))
}

fn split<'a>(rest: &mut &'a [u8], bytes: usize) -> Option<&'a [u8]> {
    let (part, after) = rest.split_at_checked(bytes)?;
    *rest = after;
    Some(part)
}

fn number(b: &[u8], at: &mut usize) -> Option<u32> {
    let mut n = 0u32;
    for shift in (0..28).step_by(7) {
        let byte = *b.get(*at)?;
        *at += 1;
        n |= ((byte & 127) as u32) << shift;
        if byte & 128 == 0 {
            return Some(n);
        }
    }
    None
}

fn signed(n: u32) -> i32 {
    (n >> 1) as i32 ^ -((n & 1) as i32)
}

impl<'a> Set<'a> {
    fn open(b: &'a [u8]) -> Option<Set<'a>> {
        let mut rest = b;
        let head = split(&mut rest, HEAD)?;
        let units = half(head, 0) as f32;
        let (runs, glyphs, kerns) = (half(head, 12) as usize, half(head, 14) as usize, word(head, 16) as usize);
        let of = |at: usize| half(head, at) as i16 as f32;
        let s = Set {
            units,
            up: of(2),
            down: -of(4),
            x_height: of(8),
            capital: of(10),
            runs: split(&mut rest, runs * RUN)?,
            places: split(&mut rest, (glyphs + 1) * 4)?,
            wide: split(&mut rest, glyphs * 2)?,
            kerns: split(&mut rest, kerns.checked_mul(KERN)?)?,
            shapes: rest,
        };
        (units >= 16.0 && glyphs > 0 && glyphs < BORROWED as usize).then_some(s)
    }

    fn glyph(&self, letter: char) -> Option<u16> {
        let (mut from, mut to) = (0, self.runs.len() / RUN);
        while from < to {
            let middle = (from + to) / 2;
            let (first, count) = (word(self.runs, middle * RUN), half(self.runs, middle * RUN + 4));
            match (letter as u32).checked_sub(first) {
                None => to = middle,
                Some(n) if n < count as u32 => return Some(half(self.runs, middle * RUN + 6).wrapping_add(n as u16)),
                Some(_) => from = middle + 1,
            }
        }
        None
    }

    fn kern(&self, a: u16, b: u16) -> i16 {
        let (mut from, mut to) = (0, self.kerns.len() / KERN);
        while from < to {
            let middle = (from + to) / 2;
            match (half(self.kerns, middle * KERN), half(self.kerns, middle * KERN + 2)).cmp(&(a, b)) {
                core::cmp::Ordering::Greater => to = middle,
                core::cmp::Ordering::Equal => return half(self.kerns, middle * KERN + 4) as i16,
                core::cmp::Ordering::Less => from = middle + 1,
            }
        }
        0
    }

    fn path(&self, glyph: u16, size: f32, shift: f32) -> Option<Path> {
        let at = |g: usize| word(self.places, g * 4) as usize;
        let b = self.shapes.get(at(glyph as usize)..at(glyph as usize + 1))?;
        let by = size / self.units;
        let mut path = Path::new();
        let (mut i, mut x, mut y) = (0, 0i32, 0i32);
        let contours = number(b, &mut i)? as usize;
        if contours > MOST_CONTOURS {
            return None;
        }
        let mut points: Vec<(f32, f32, bool)> = Vec::new();
        for _ in 0..contours {
            points.clear();
            let n = number(b, &mut i)? as usize;
            if n > MOST_POINTS {
                return None;
            }
            for _ in 0..n {
                let first = number(b, &mut i)?;
                x = x.wrapping_add(signed(first >> 1));
                y = y.wrapping_add(signed(number(b, &mut i)?));
                points.push((x as f32 * by + shift, -y as f32 * by, first & 1 != 0));
            }
            contour(&mut path, &points);
        }
        Some(path)
    }
}

fn contour(path: &mut Path, points: &[(f32, f32, bool)]) {
    let n = points.len();
    if n < 2 {
        return;
    }
    let middle = |a: (f32, f32, bool), b: (f32, f32, bool)| ((a.0 + b.0) / 2.0, (a.1 + b.1) / 2.0);
    let first = points.iter().position(|p| p.2);
    let start = first.map_or_else(|| middle(points[n - 1], points[0]), |i| (points[i].0, points[i].1));
    let from = first.map_or(0, |i| i + 1);
    path.start(start);
    let mut by: Option<(f32, f32, bool)> = None;
    for i in 0..n - first.is_some() as usize {
        let p = points[(from + i) % n];
        match (by, p.2) {
            (None, true) => drop(path.line((p.0, p.1))),
            (Some(b), true) => {
                path.curve((b.0, b.1), (p.0, p.1));
                by = None;
            }
            (None, false) => by = Some(p),
            (Some(b), false) => {
                path.curve((b.0, b.1), middle(b, p));
                by = Some(p);
            }
        }
    }
    if let Some(b) = by {
        path.curve((b.0, b.1), start);
    }
    path.close();
}

impl<'a> Letters<'a> {
    pub fn open(b: &'a [u8]) -> Option<Letters<'a>> {
        if word(b, 0) != MAGIC || half(b, 4) != VERSION || half(b, 6) as usize != FACES {
            return None;
        }
        let set = |i: usize| {
            let (from, long) = (word(b, 8 + i * 8) as usize, word(b, 12 + i * 8) as usize);
            Set::open(b.get(from..from.checked_add(long)?)?)
        };
        Some(Letters { sets: [set(0)?, set(1)?, set(2)?, set(3)?] })
    }

    fn set(&self, face: Face) -> &Set<'a> {
        &self.sets[face as usize]
    }

    pub fn knows(&self, face: Face, letter: char) -> bool {
        self.set(face).glyph(letter).is_some() || self.set(face.sister()).glyph(letter).is_some()
    }

    pub fn glyph(&self, face: Face, letter: char) -> u16 {
        let find = |c| self.set(face).glyph(c).or_else(|| Some(self.set(face.sister()).glyph(c)? | BORROWED));
        find(letter).or_else(|| find('\u{FFFD}')).unwrap_or(0)
    }

    pub fn wide(&self, face: Face, size: f32, glyph: u16) -> f32 {
        let (s, glyph) = match face {
            Face::Mono | Face::MonoStrong => (self.set(face), glyph.min(1)),
            _ if glyph & BORROWED != 0 => (self.set(face.sister()), glyph & !BORROWED),
            _ => (self.set(face), glyph),
        };
        half(s.wide, glyph as usize * 2) as f32 * size / s.units
    }

    pub fn kern(&self, face: Face, size: f32, a: u16, b: u16) -> f32 {
        let s = self.set(face);
        s.kern(a, b) as f32 * size / s.units
    }

    pub fn path(&self, face: Face, size: f32, glyph: u16, shift: f32) -> Path {
        let from = if glyph & BORROWED != 0 { face.sister() } else { face };
        self.set(from).path(glyph & !BORROWED, size, shift).unwrap_or_default()
    }

    pub fn up(&self, face: Face, size: f32) -> f32 {
        self.set(face).up * size / self.set(face).units
    }

    pub fn down(&self, face: Face, size: f32) -> f32 {
        self.set(face).down * size / self.set(face).units
    }

    pub fn capital(&self, face: Face, size: f32) -> f32 {
        self.set(face).capital * size / self.set(face).units
    }

    pub fn x_height(&self, face: Face, size: f32) -> f32 {
        self.set(face).x_height * size / self.set(face).units
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::LETTERS;
    use crate::area::tests::dice;

    const ALL: [Face; FACES] = [Face::Plain, Face::Strong, Face::Mono, Face::MonoStrong];

    #[test]
    fn every_letter_has_a_shape_as_wide_as_it_says() {
        let l = Letters::open(LETTERS).unwrap();
        for face in ALL {
            for c in ('!'..='~').chain("\u{e9}\u{f1}\u{df}\u{416}\u{3a9}\u{20b9}\u{2192}\u{2026}\u{201c}".chars()) {
                assert!(l.knows(face, c), "{face:?} {c}");
                let g = l.glyph(face, c);
                let m = l.path(face, 40.0, g, 0.0).mask();
                assert!(m.w > 0 && m.cover.iter().any(|&v| v > 200), "{face:?} {c} is empty");
                let wide = l.wide(face, 40.0, g);
                assert!(m.x as f32 >= -6.0 && (m.x + m.w) as f32 <= wide + 6.0, "{face:?} {c}: {} {} {wide}", m.x, m.w);
            }
            assert!(l.path(face, 40.0, l.glyph(face, ' '), 0.0).mask().cover.is_empty());
            assert_eq!(l.glyph(face, '\u{10FFFF}'), l.glyph(face, '\u{FFFD}'));
            assert!(l.knows(face, '\u{2500}') && !l.path(face, 40.0, l.glyph(face, '\u{2500}'), 0.0).mask().cover.is_empty());
        }
        assert!(l.kern(Face::Plain, 100.0, l.glyph(Face::Plain, 'A'), l.glyph(Face::Plain, 'V')) < -2.0);
        assert_eq!(l.kern(Face::Plain, 100.0, l.glyph(Face::Plain, 'n'), l.glyph(Face::Plain, 'n')), 0.0);
        let same: Vec<f32> = ['i', 'W', '.'].iter().map(|&c| l.wide(Face::Mono, 20.0, l.glyph(Face::Mono, c))).collect();
        assert!(same[0] == same[1] && same[1] == same[2]);
    }

    #[test]
    fn the_letter_o_has_a_hole_and_l_stands_on_the_line() {
        let l = Letters::open(LETTERS).unwrap();
        let o = l.path(Face::Plain, 64.0, l.glyph(Face::Plain, 'o'), 0.0).mask();
        assert_eq!(o.cover[(o.h / 2 * o.w + o.w / 2) as usize], 0);
        let bar = l.path(Face::Plain, 64.0, l.glyph(Face::Plain, 'l'), 0.0).mask();
        assert_eq!(bar.y + bar.h, 0);
    }

    #[test]
    fn sizes_that_make_no_sense_are_refused() {
        let from = word(LETTERS, 8) as usize;
        for (at, wrong) in [(0, 0u16), (0, 15), (14, 0), (14, 0x8000)] {
            let mut b = LETTERS.to_vec();
            b.resize(from + (1 << 20), 0);
            b[12..16].copy_from_slice(&(1u32 << 20).to_le_bytes());
            assert!(Letters::open(&b).is_some());
            b[from + at..from + at + 2].copy_from_slice(&wrong.to_le_bytes());
            assert!(Letters::open(&b).is_none(), "{wrong} at {at}");
        }
    }

    #[test]
    fn a_damaged_file_never_panics() {
        let mut roll = dice(1234);
        for n in (0..64).chain((0..200).map(|i| i * 1999)) {
            if let Some(l) = Letters::open(&LETTERS[..n]) {
                let _ = l.path(Face::Plain, 20.0, 5, 0.0).mask();
            }
        }
        let mut b = LETTERS.to_vec();
        for round in 0..1500 {
            let mut undo = Vec::new();
            for _ in 0..1 + roll(6) {
                let at = if round % 3 == 0 { roll(80) as usize } else { roll(b.len() as i32) as usize };
                undo.push((at, b[at]));
                b[at] = roll(256) as u8;
            }
            if let Some(l) = Letters::open(&b) {
                for _ in 0..12 {
                    let face = ALL[roll(4) as usize];
                    let g = if roll(4) == 0 { roll(65536) as u16 } else { l.glyph(face, char::from_u32(roll(0x2700) as u32).unwrap_or('x')) };
                    let _ = (l.wide(face, 20.0, g), l.kern(face, 20.0, g, 7), l.path(face, 20.0, g, 0.0).mask());
                }
            }
            undo.into_iter().rev().for_each(|(at, v)| b[at] = v);
        }
    }
}
