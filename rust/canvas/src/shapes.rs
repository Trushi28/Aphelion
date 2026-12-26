use crate::area::Area;
use crate::paint::{Canvas, Picture, lay_colour, lay_mask, over, scaled};
use crate::path::{ceil, root};

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Corners {
    pub top: f32,
    pub bottom: f32,
}

impl Corners {
    pub const SQUARE: Corners = Corners { top: 0.0, bottom: 0.0 };

    pub const fn all(r: f32) -> Corners {
        Corners { top: r, bottom: r }
    }

    fn fitted(self, a: Area) -> Corners {
        let most = a.w.min(a.h) as f32 / 2.0;
        Corners { top: self.top.clamp(0.0, most), bottom: self.bottom.clamp(0.0, most) }
    }

    fn reach(self) -> f32 {
        self.top.max(self.bottom)
    }
}

fn outside(a: Area, k: Corners, x: i32, y: i32) -> f32 {
    let r = if 2 * (y - a.y) < a.h { k.top } else { k.bottom };
    let far = |p: i32, from: i32, long: i32| {
        let half = long as f32 / 2.0;
        (p as f32 + 0.5 - from as f32 - half).abs() - half + r
    };
    let (dx, dy) = (far(x, a.x, a.w), far(y, a.y, a.h));
    let (ox, oy) = (dx.max(0.0), dy.max(0.0));
    root(ox * ox + oy * oy) + dx.max(dy).min(0.0) - r
}

fn part(v: f32) -> u32 {
    (v.clamp(0.0, 1.0) * 255.0 + 0.5) as u32
}

const FALL: [u8; 33] = [255, 253, 251, 247, 242, 235, 227, 217, 206, 193, 180, 165, 150, 135, 120, 105, 91, 78, 66, 55, 45, 36, 29, 22, 17, 13, 9, 6, 4, 3, 2, 1, 0];

fn fall(beyond: f32, soft: f32) -> u32 {
    let at = ((beyond / soft + 1.0) * 16.0).clamp(0.0, 32.0);
    let i = (at as usize).min(31);
    let f = ((at - i as f32) * 256.0) as u32;
    (FALL[i] as u32 * (256 - f) + FALL[i + 1] as u32 * f) >> 8
}

impl Canvas<'_> {
    fn cut(&mut self, a: Area, k: Corners, mut whole: impl FnMut(i32, i32, &mut [u32]), mut one: impl FnMut(i32, i32, &mut u32, u32)) {
        let k = k.fitted(a);
        self.rows(a, |from, y, row| {
            let r = if 2 * (y - a.y) < a.h { k.top } else { k.bottom };
            let edge = (y - a.y).min(a.bottom() - 1 - y);
            let n = if edge >= ceil(r) { 0 } else { ceil(r) };
            let end = from + row.len() as i32;
            let (left, right) = ((a.x + n).clamp(from, end), (a.right() - n).clamp(from, end).max((a.x + n).clamp(from, end)));
            for x in (from..left).chain(right..end) {
                one(x, y, &mut row[(x - from) as usize], part(0.5 - outside(a, k, x, y)));
            }
            whole(left, y, &mut row[(left - from) as usize..(right - from) as usize]);
        });
    }

    pub fn round(&mut self, a: Area, k: Corners, c: u32) {
        self.cut(a, k, |_, _, row| lay_colour(row, c), |_, _, d, by| *d = over(*d, scaled(c, by)));
    }

    pub fn round_picture(&mut self, a: Area, k: Corners, x: i32, y: i32, p: &Picture<'_>) {
        let seen = a.common(Area::new(x, y, p.w, p.h));
        if seen != a {
            return self.within(seen).round_picture_whole(a, k, x, y, p);
        }
        self.round_picture_whole(a, k, x, y, p);
    }

    fn round_picture_whole(&mut self, a: Area, k: Corners, x: i32, y: i32, p: &Picture<'_>) {
        let lay = |from: i32, line: i32, row: &mut [u32]| {
            let part = p.row(line - y, from - x, from - x + row.len() as i32);
            if p.opaque { row.copy_from_slice(part) } else { crate::paint::lay(row, part) }
        };
        self.cut(a, k, lay, |px, line, d, by| *d = over(*d, scaled(p.pixels[(line - y) as usize * p.w as usize + (px - x) as usize], by)));
    }

    pub fn ring(&mut self, a: Area, k: Corners, thick: f32, c: u32) {
        let k = k.fitted(a);
        let edge = ceil(k.reach().max(thick));
        self.rows(a, |from, y, row| {
            let near = (y - a.y).min(a.bottom() - 1 - y) < edge;
            for (i, d) in row.iter_mut().enumerate() {
                let x = from + i as i32;
                if !near && x - a.x >= edge && a.right() - 1 - x >= edge {
                    continue;
                }
                let far = outside(a, k, x, y);
                let by = part((0.5 - far).min(1.0) - (0.5 - far - thick).max(0.0));
                *d = over(*d, scaled(c, by));
            }
        });
    }

    pub fn shadow(&mut self, a: Area, k: Corners, soft: i32, hole: Area, c: u32) {
        if soft <= 0 {
            return;
        }
        let k = k.fitted(a);
        let n = ceil(k.reach()) + soft;
        let mut line = [0u8; 256];
        self.rows(a.grown(soft), |from, y, row| {
            let end = from + row.len() as i32;
            let mut shade = |x0: i32, x1: i32, row: &mut [u32]| {
                let (x0, x1) = (x0.max(from), x1.min(end));
                let mut x = x0;
                while x < x1 {
                    let to = (x + line.len() as i32).min(x1);
                    for (i, m) in line[..(to - x) as usize].iter_mut().enumerate() {
                        *m = fall(outside(a, k, x + i as i32, y), soft as f32) as u8;
                    }
                    lay_mask(&mut row[(x - from) as usize..(to - from) as usize], &line[..(to - x) as usize], c);
                    x = to;
                }
            };
            let (left, right) = (a.x - soft + n, a.right() + soft - n);
            if left >= right {
                return shade(from, end, row);
            }
            let hidden = y >= hole.y && y < hole.bottom() && !hole.is_empty();
            shade(from, if hidden { left.min(hole.x) } else { left }, row);
            shade(if hidden { right.max(hole.right()) } else { right }, end, row);
            let (x0, x1) = (left.clamp(from, end), right.clamp(from, end));
            if x0 < x1 {
                let same = scaled(c, fall(outside(a, k, (left + right) / 2, y), soft as f32));
                if !hidden {
                    lay_colour(&mut row[(x0 - from) as usize..(x1 - from) as usize], same);
                } else {
                    let (h0, h1) = (hole.x.clamp(x0, x1), hole.right().clamp(x0, x1));
                    lay_colour(&mut row[(x0 - from) as usize..(h0 - from) as usize], same);
                    lay_colour(&mut row[(h1 - from) as usize..(x1 - from) as usize], same);
                }
            }
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::area::tests::dice;
    use crate::paint::{Sheet, paint, solid};

    fn covered(s: &Sheet) -> f32 {
        s.pixels.iter().map(|&c| (c & 0xFF) as f32 / 255.0).sum()
    }

    #[test]
    fn round_boxes_have_the_true_size() {
        for (w, h, r) in [(40, 30, 0.0f32), (40, 30, 6.0), (41, 33, 12.5), (30, 30, 15.0), (30, 30, 99.0), (3, 60, 9.0)] {
            let mut s = Sheet::new(w + 4, h + 4, solid(0));
            s.canvas().round(Area::new(2, 2, w, h), Corners::all(r), solid(0xFFFFFF));
            let k = r.min(w.min(h) as f32 / 2.0);
            let size = (w * h) as f32 - (4.0 - core::f32::consts::PI) * k * k;
            assert!((covered(&s) - size).abs() < 0.3 + k * 0.12, "{w}x{h} r {r}: {} against {size}", covered(&s));
        }
    }

    #[test]
    fn shapes_drawn_in_pieces_look_the_same() {
        let mut roll = dice(31);
        let art = Sheet { pixels: (0..70 * 50).map(|i| solid(i * 7919)).collect(), w: 70, h: 50 };
        for kind in 0..4 {
            for _ in 0..150 {
                let a = Area::new(roll(40) - 5, roll(30) - 5, 2 + roll(60), 2 + roll(40));
                let k = Corners { top: roll(20) as f32, bottom: roll(20) as f32 };
                let (soft, hole) = (1 + roll(20), a.grown(-3));
                let draw = |c: &mut Canvas<'_>| match kind {
                    0 => c.round(a, k, paint(0xFFAA33, 200)),
                    1 => c.ring(a, k, 1.5, solid(0x33FF66)),
                    2 => c.shadow(a, k, soft, hole, paint(0xFFFFFF, 160)),
                    _ => c.round_picture(a, k, a.x - 2, a.y - 1, &art.picture(true)),
                };
                let (mut whole, mut parts) = (Sheet::new(80, 60, solid(0x101010)), Sheet::new(80, 60, solid(0x101010)));
                draw(&mut whole.canvas());
                let (cut_x, cut_y) = (roll(80), roll(60));
                for piece in [Area::new(0, 0, cut_x, cut_y), Area::new(cut_x, 0, 80, cut_y), Area::new(0, cut_y, cut_x, 60), Area::new(cut_x, cut_y, 80, 60)] {
                    draw(&mut parts.canvas().within(piece));
                }
                assert!(whole.pixels == parts.pixels, "kind {kind} {a:?} {k:?} cut at {cut_x},{cut_y}");
            }
        }
    }

    #[test]
    fn a_shadow_fades_outwards_and_skips_only_its_hole() {
        let a = Area::new(40, 40, 100, 60);
        let (mut s, mut holed) = (Sheet::new(180, 140, solid(0)), Sheet::new(180, 140, solid(0)));
        s.canvas().shadow(a, Corners::all(10.0), 24, Area::NONE, solid(0xFFFFFF));
        let hole = Area::new(45, 45, 90, 50);
        holed.canvas().shadow(a, Corners::all(10.0), 24, hole, solid(0xFFFFFF));
        for y in 0..140 {
            for x in 0..180 {
                let (one, two) = (s.pixels[(y * 180 + x) as usize], holed.pixels[(y * 180 + x) as usize]);
                assert!(one == two || (hole.holds(x, y) && two == solid(0)), "{x},{y}: {one:08x} {two:08x}");
            }
        }
        let along: Vec<u32> = (0..64).map(|i| s.pixels[70 * 180 + 63 - i] & 0xFF).collect();
        assert!(along.windows(2).all(|p| p[0] >= p[1]) && along[0] > 250 && along[63] == 0);
        assert!((80..=105).contains(&(s.pixels[70 * 180 + 40] & 0xFF)));
    }

    #[test]
    fn a_ring_is_as_thick_as_asked() {
        let mut s = Sheet::new(60, 60, solid(0));
        s.canvas().ring(Area::new(5, 5, 50, 50), Corners::all(12.0), 2.0, solid(0xFFFFFF));
        let row: Vec<u32> = (0..60).map(|x| s.pixels[30 * 60 + x] & 0xFF).collect();
        assert_eq!((row[4], row[5], row[6], row[7], row[30], row[53], row[54], row[55]), (0, 255, 255, 0, 0, 255, 255, 0));
    }
}
