use crate::letters::{Face, Letters};
use crate::paint::Canvas;
use crate::path::{Mask, floor};
use alloc::collections::BTreeMap;
use alloc::string::String;

const STEPS: f32 = 4.0;
const MOST_KEPT: usize = 3 << 20;
const EACH: usize = 96;

type Key = (Face, u16, u16, u8);

pub struct Writer<'a> {
    letters: Letters<'a>,
    kept: BTreeMap<Key, Mask>,
    bytes: usize,
}

fn stronger(cover: &mut [u8]) {
    for c in cover {
        let v = *c as u32;
        *c = (v + v * (255 - v) / 900) as u8;
    }
}

impl<'a> Writer<'a> {
    pub fn new(letters: Letters<'a>) -> Writer<'a> {
        Writer { letters, kept: BTreeMap::new(), bytes: 0 }
    }

    pub fn letters(&self) -> &Letters<'a> {
        &self.letters
    }

    fn walk(&self, face: Face, size: f32, text: &str, mut each: impl FnMut(usize, f32, u16) -> bool) -> f32 {
        let (mut x, mut last) = (0.0, None);
        for (at, c) in text.char_indices() {
            let g = self.letters.glyph(face, c);
            if let Some(last) = last {
                x += self.letters.kern(face, size, last, g);
            }
            if !each(at, x, g) {
                return x;
            }
            x += self.letters.wide(face, size, g);
            last = Some(g);
        }
        x
    }

    pub fn wide(&self, face: Face, size: f32, text: &str) -> f32 {
        self.walk(face, size, text, |_, _, _| true)
    }

    pub fn place(&self, face: Face, size: f32, text: &str, x: f32) -> usize {
        let mut found = text.len();
        self.walk(face, size, text, |at, from, g| {
            let past = x < from + self.letters.wide(face, size, g) / 2.0;
            if past {
                found = at;
            }
            !past
        });
        found
    }

    pub fn cut(&self, face: Face, size: f32, text: &str, room: f32) -> String {
        if self.wide(face, size, text) <= room {
            return text.into();
        }
        let left = room - self.wide(face, size, "\u{2026}");
        let mut keep = 0;
        self.walk(face, size, text, |at, x, _| {
            if x <= left {
                keep = at;
            }
            x <= left
        });
        let mut short = String::from(text[..keep].trim_end());
        if left >= 0.0 {
            short.push('\u{2026}');
        }
        short
    }

    pub fn write(&mut self, on: &mut Canvas<'_>, x: f32, base: i32, face: Face, size: f32, text: &str, c: u32) -> f32 {
        let (clip, long) = (on.clip(), size as i32 * 2 + 2);
        let shown = base + long > clip.y && base - long < clip.bottom();
        let (mut at, mut last) = (x, None);
        for letter in text.chars() {
            let g = self.letters.glyph(face, letter);
            if let Some(last) = last {
                at += self.letters.kern(face, size, last, g);
            }
            if shown && at + long as f32 > clip.x as f32 && at - (long as f32) < clip.right() as f32 {
                let steps = floor(at * STEPS + 0.5);
                self.shape(face, size, g, steps.rem_euclid(STEPS as i32) as u8).draw(on, steps.div_euclid(STEPS as i32), base, c);
            }
            at += self.letters.wide(face, size, g);
            last = Some(g);
        }
        at - x
    }

    fn shape(&mut self, face: Face, size: f32, glyph: u16, step: u8) -> &Mask {
        let key = (face, (size * 16.0) as u16, glyph, step);
        if self.bytes > MOST_KEPT {
            self.kept.clear();
            self.bytes = 0;
        }
        let (letters, bytes) = (&self.letters, &mut self.bytes);
        self.kept.entry(key).or_insert_with(|| {
            let mut m = letters.path(face, size, glyph, step as f32 / STEPS).mask();
            stronger(&mut m.cover);
            *bytes += m.cover.len() + EACH;
            m
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::LETTERS;
    use crate::area::Area;
    use crate::paint::{Sheet, solid};

    fn writer() -> Writer<'static> {
        Writer::new(Letters::open(LETTERS).unwrap())
    }

    #[test]
    fn text_is_as_wide_as_measured_and_stays_in_place_when_cut_up() {
        let mut w = writer();
        let text = "AVAST, Tomorrow \u{2014} caf\u{e9}";
        let wide = w.wide(Face::Plain, 17.0, text);
        let mut whole = Sheet::new(260, 40, solid(0));
        assert_eq!(w.write(&mut whole.canvas(), 8.0, 28, Face::Plain, 17.0, text, solid(0xFFFFFF)), wide);
        let ink = |s: &Sheet, x: i32| (0..40).any(|y| s.pixels[(y * 260 + x) as usize] != solid(0));
        let last = (0..260).rev().find(|&x| ink(&whole, x)).unwrap();
        assert!((last as f32 - 8.0 - wide).abs() < 3.0);
        let mut parts = Sheet::new(260, 40, solid(0));
        for x in (0..260).step_by(37) {
            w.write(&mut parts.canvas().within(Area::new(x, 0, 37, 40)), 8.0, 28, Face::Plain, 17.0, text, solid(0xFFFFFF));
        }
        assert!(whole.pixels == parts.pixels);
    }

    #[test]
    fn long_text_is_cut_with_dots() {
        let w = writer();
        let text = "A rather long name for a window";
        assert_eq!(w.cut(Face::Plain, 14.0, text, 1000.0), text);
        for room in [0.0, 9.0, 30.0, 77.0, 140.0] {
            let short = w.cut(Face::Plain, 14.0, text, room);
            assert!(w.wide(Face::Plain, 14.0, &short) <= room + 0.01, "{room}: {short}");
            assert!(room < 40.0 || (short.ends_with('\u{2026}') && short.len() > 4));
        }
    }

    #[test]
    fn a_place_in_the_text_is_found_from_its_position() {
        let w = writer();
        let text = "na\u{ef}ve text";
        for (at, _) in text.char_indices() {
            assert_eq!(w.place(Face::Plain, 20.0, text, w.wide(Face::Plain, 20.0, &text[..at]) + 0.2), at);
        }
        assert_eq!(w.place(Face::Plain, 20.0, text, 9999.0), text.len());
        assert_eq!(w.place(Face::Plain, 20.0, "", 5.0), 0);
    }

    #[test]
    fn the_kept_shapes_stay_bounded() {
        let mut w = writer();
        let mut s = Sheet::new(400, 200, solid(0));
        for size in 10..150 {
            w.write(&mut s.canvas(), 0.0, 150, Face::Strong, size as f32, "The quick brown fox jumps", solid(0xFFFFFF));
            assert!(w.bytes <= MOST_KEPT + 64 * 1024);
        }
    }
}
