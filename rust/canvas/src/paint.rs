use crate::area::Area;
use alloc::vec;
use alloc::vec::Vec;

const EVEN: u32 = 0x00FF_00FF;
const HALF: u32 = 0x0080_0080;

#[inline(always)]
pub const fn scaled(c: u32, by: u32) -> u32 {
    let a = (c & EVEN) * by + HALF;
    let b = (c >> 8 & EVEN) * by + HALF;
    ((a + (a >> 8 & EVEN)) >> 8 & EVEN) | ((b + (b >> 8 & EVEN)) & !EVEN)
}

#[inline(always)]
pub const fn over(under: u32, c: u32) -> u32 {
    c.wrapping_add(scaled(under, 255 - (c >> 24)))
}

pub const fn paint(rgb: u32, alpha: u8) -> u32 {
    scaled(rgb | 0xFF00_0000, alpha as u32)
}

pub const fn solid(rgb: u32) -> u32 {
    rgb | 0xFF00_0000
}

pub const fn between(a: u32, b: u32, part: u32) -> u32 {
    scaled(a, 255 - part).wrapping_add(scaled(b, part))
}

pub fn lay(under: &mut [u32], c: &[u32]) {
    for (d, &s) in under.iter_mut().zip(c) {
        *d = over(*d, s);
    }
}

pub fn lay_faded(under: &mut [u32], c: &[u32], alpha: u32) {
    for (d, &s) in under.iter_mut().zip(c) {
        *d = over(*d, scaled(s, alpha));
    }
}

pub fn lay_colour(under: &mut [u32], c: u32) {
    match c >> 24 {
        0 => {}
        255 => under.fill(c),
        _ => under.iter_mut().for_each(|d| *d = over(*d, c)),
    }
}

pub fn lay_mask(under: &mut [u32], mask: &[u8], c: u32) {
    for (d, &m) in under.iter_mut().zip(mask) {
        if m != 0 {
            *d = over(*d, scaled(c, m as u32));
        }
    }
}

#[derive(Clone, Copy, Debug)]
pub struct Picture<'a> {
    pub pixels: &'a [u32],
    pub w: i32,
    pub h: i32,
    pub opaque: bool,
}

impl<'a> Picture<'a> {
    pub fn new(pixels: &'a [u32], w: i32, h: i32, opaque: bool) -> Picture<'a> {
        assert!(w >= 0 && h >= 0 && pixels.len() >= w as usize * h as usize, "the picture is larger than its pixels");
        Picture { pixels, w, h, opaque }
    }

    pub fn row(&self, y: i32, x0: i32, x1: i32) -> &'a [u32] {
        let at = y as usize * self.w as usize;
        &self.pixels[at + x0 as usize..at + x1 as usize]
    }
}

pub struct Canvas<'a> {
    pixels: &'a mut [u32],
    stride: usize,
    clip: Area,
    left: i32,
    top: i32,
}

impl<'a> Canvas<'a> {
    pub fn new(pixels: &'a mut [u32], w: i32, h: i32) -> Canvas<'a> {
        assert!(w >= 0 && h >= 0 && pixels.len() >= w as usize * h as usize, "the canvas is larger than its pixels");
        Canvas { pixels, stride: w as usize, clip: Area::new(0, 0, w, h), left: 0, top: 0 }
    }

    pub fn clip(&self) -> Area {
        self.clip.moved(-self.left, -self.top)
    }

    pub fn within(&mut self, a: Area) -> Canvas<'_> {
        Canvas { clip: self.clip.common(a.moved(self.left, self.top)), pixels: self.pixels, stride: self.stride, left: self.left, top: self.top }
    }

    pub fn at(&mut self, a: Area) -> Canvas<'_> {
        let (left, top) = (self.left + a.x, self.top + a.y);
        Canvas { left, top, ..self.within(a) }
    }

    pub fn shows(&self, a: Area) -> bool {
        self.clip().meets(a)
    }

    pub(crate) fn rows(&mut self, a: Area, mut each: impl FnMut(i32, i32, &mut [u32])) {
        let seen = self.clip.common(a.moved(self.left, self.top));
        for y in seen.y..seen.bottom() {
            let at = y as usize * self.stride;
            each(seen.x - self.left, y - self.top, &mut self.pixels[at + seen.x as usize..at + seen.right() as usize]);
        }
    }

    pub fn fill(&mut self, a: Area, c: u32) {
        self.rows(a, |_, _, row| lay_colour(row, c));
    }

    pub fn put(&mut self, a: Area, c: u32) {
        self.rows(a, |_, _, row| row.fill(c));
    }

    pub fn fade_down(&mut self, a: Area, from: u32, to: u32) {
        let last = (a.h - 1).max(1) as u32;
        self.rows(a, |_, y, row| lay_colour(row, between(from, to, (y - a.y) as u32 * 255 / last)));
    }

    pub fn mask(&mut self, x: i32, y: i32, w: i32, mask: &[u8], c: u32) {
        if w <= 0 {
            return;
        }
        let h = (mask.len() / w as usize) as i32;
        self.rows(Area::new(x, y, w, h), |from, line, row| {
            let at = (line - y) as usize * w as usize + (from - x) as usize;
            lay_mask(row, &mask[at..at + row.len()], c);
        });
    }

    pub fn picture(&mut self, x: i32, y: i32, p: &Picture<'_>, alpha: u8) {
        self.rows(Area::new(x, y, p.w, p.h), |from, line, row| {
            let part = p.row(line - y, from - x, from - x + row.len() as i32);
            match (alpha, p.opaque) {
                (0, _) => {}
                (255, true) => row.copy_from_slice(part),
                (255, false) => lay(row, part),
                _ => lay_faded(row, part, alpha as u32),
            }
        });
    }

    pub fn stretched(&mut self, to: Area, p: &Picture<'_>, alpha: u8) {
        if (to.w, to.h) == (p.w, p.h) {
            return self.picture(to.x, to.y, p, alpha);
        }
        if to.is_empty() || p.w == 0 || p.h == 0 || alpha == 0 {
            return;
        }
        let step = |from: i32, to: i32| ((from as i64) << 16) / to as i64;
        let (sx, sy) = (step(p.w, to.w), step(p.h, to.h));
        let place = |n: i32, s: i64, most: i32| ((n as i64 * s) + s / 2 - 0x8000).clamp(0, ((most - 1) as i64) << 16);
        let halve = sx >= 0x18000 || sy >= 0x18000;
        self.rows(to, |from, line, row| {
            if halve {
                return average(p, (line - to.y, sy), (from - to.x, sx), row, alpha);
            }
            let v = place(line - to.y, sy, p.h);
            let (y0, fy) = ((v >> 16) as i32, (v >> 8 & 0xFF) as u32);
            let (a, b) = (p.row(y0, 0, p.w), p.row((y0 + 1).min(p.h - 1), 0, p.w));
            for (i, d) in row.iter_mut().enumerate() {
                let u = place(from - to.x + i as i32, sx, p.w);
                let (x0, fx) = ((u >> 16) as usize, (u >> 8 & 0xFF) as u32);
                let x1 = (x0 + 1).min(p.w as usize - 1);
                let c = between(between(a[x0], a[x1], fx), between(b[x0], b[x1], fx), fy);
                *d = over(*d, if alpha == 255 { c } else { scaled(c, alpha as u32) });
            }
        });
    }
}

fn average(p: &Picture<'_>, (line, sy): (i32, i64), (first, sx): (i32, i64), row: &mut [u32], alpha: u8) {
    let span = |n: i32, s: i64, most: i32| {
        let from = ((n as i64 * s) >> 16).clamp(0, most as i64 - 1) as i32;
        (from, (((n as i64 + 1) * s) >> 16).clamp(from as i64 + 1, most as i64) as i32)
    };
    let (y0, y1) = span(line, sy, p.h);
    for (i, d) in row.iter_mut().enumerate() {
        let (x0, x1) = span(first + i as i32, sx, p.w);
        let mut sum = [0u32; 4];
        for y in y0..y1 {
            for &c in p.row(y, x0, x1) {
                for (k, s) in sum.iter_mut().enumerate() {
                    *s += c >> (8 * k) & 0xFF;
                }
            }
        }
        let n = (x1 - x0) as u32 * (y1 - y0) as u32;
        let c = sum.iter().enumerate().fold(0, |c, (k, s)| c | ((s + n / 2) / n) << (8 * k));
        *d = over(*d, if alpha == 255 { c } else { scaled(c, alpha as u32) });
    }
}

#[derive(Clone, Debug, Default)]
pub struct Sheet {
    pub pixels: Vec<u32>,
    pub w: i32,
    pub h: i32,
}

impl Sheet {
    pub fn new(w: i32, h: i32, c: u32) -> Sheet {
        let (w, h) = (w.max(0), h.max(0));
        Sheet { pixels: vec![c; w as usize * h as usize], w, h }
    }

    pub fn canvas(&mut self) -> Canvas<'_> {
        Canvas::new(&mut self.pixels, self.w, self.h)
    }

    pub fn picture(&self, opaque: bool) -> Picture<'_> {
        Picture::new(&self.pixels, self.w, self.h, opaque)
    }

    pub fn area(&self) -> Area {
        Area::new(0, 0, self.w, self.h)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::area::tests::dice;

    fn exact(c: u32, by: u32) -> u32 {
        (0..4).fold(0, |all, k| all | ((((c >> (8 * k) & 0xFF) * by) as f64 / 255.0).round() as u32) << (8 * k))
    }

    #[test]
    fn scaling_rounds_exactly() {
        for v in 0..=255u32 {
            for by in 0..=255 {
                let c = v << 24 | (255 - v) << 16 | v << 8 | (v ^ 0x55);
                assert_eq!(scaled(c, by), exact(c, by), "{c:08x} by {by}");
            }
        }
    }

    #[test]
    fn mixing_never_overflows_a_channel() {
        let mut roll = dice(9);
        for _ in 0..200_000 {
            let (rgb, alpha) = (roll(1 << 24) as u32, roll(256) as u8);
            let (under, c) = (solid(roll(1 << 24) as u32), paint(rgb, alpha));
            let got = over(under, c);
            assert_eq!(got >> 24, 255);
            for k in 0..3 {
                let part = |v: u32| (v >> (8 * k) & 0xFF) as f64;
                let want = part(rgb) * alpha as f64 / 255.0 + part(under) * (255 - alpha) as f64 / 255.0;
                assert!((part(got) - want).abs() <= 1.01, "{rgb:06x} {alpha} on {under:08x} gave {got:08x}");
            }
        }
    }

    #[test]
    fn drawing_stays_inside_its_clip() {
        let mut roll = dice(3);
        let (w, h) = (40, 30);
        let art = Sheet::new(17, 11, solid(0x123456));
        for _ in 0..4000 {
            let mut s = Sheet::new(w, h, 0xFF00_0000);
            let clip = Area::new(roll(50) - 5, roll(40) - 5, roll(30), roll(30));
            let a = Area::new(roll(60) - 10, roll(50) - 10, roll(40), roll(40));
            let (kind, inner) = (roll(6), Area::new(roll(20) - 5, roll(20) - 5, roll(20), roll(20)));
            {
                let mut c = s.canvas();
                let mut c = c.within(clip);
                match kind {
                    0 => c.fill(a, paint(0xFFFFFF, 200)),
                    1 => c.picture(a.x, a.y, &art.picture(true), 255),
                    2 => c.stretched(a, &art.picture(false), 180),
                    3 => c.mask(a.x, a.y, 7, &[255; 7 * 9], solid(0xFFFFFF)),
                    4 => c.fade_down(a, solid(0xFFFFFF), solid(0x808080)),
                    _ => c.at(a).fill(inner, solid(0xFFFFFF)),
                }
            }
            for y in 0..h {
                for x in 0..w {
                    let touched = s.pixels[(y * w + x) as usize] != 0xFF00_0000;
                    let allowed = clip.holds(x, y) && (kind == 1 || kind == 3 || a.holds(x, y));
                    assert!(!touched || allowed, "kind {kind} drew at {x},{y}");
                    if clip.holds(x, y) && kind == 0 && a.holds(x, y) {
                        assert!(touched);
                    }
                    if kind == 5 {
                        assert_eq!(touched, clip.holds(x, y) && a.holds(x, y) && inner.moved(a.x, a.y).holds(x, y));
                    }
                }
            }
        }
    }

    #[test]
    fn stretching_keeps_plain_colours_and_halves_stripes() {
        let plain = Sheet::new(20, 10, solid(0x336699));
        for (w, h) in [(1, 1), (7, 3), (20, 10), (33, 40), (200, 90)] {
            let mut out = Sheet::new(w, h, 0);
            out.canvas().stretched(Area::new(0, 0, w, h), &plain.picture(true), 255);
            assert!(out.pixels.iter().all(|&c| c == solid(0x336699)), "{w}x{h}");
        }
        let stripes = Sheet { pixels: (0..400).map(|i| if i % 2 == 0 { solid(0) } else { solid(0xFFFFFF) }).collect(), w: 20, h: 20 };
        let mut out = Sheet::new(10, 10, 0);
        out.canvas().stretched(Area::new(0, 0, 10, 10), &stripes.picture(true), 255);
        assert!(out.pixels.iter().all(|&c| c == solid(0x808080)));
    }
}
