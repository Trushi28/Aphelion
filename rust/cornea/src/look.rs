use canvas::paint::{Canvas, Sheet, paint, solid};
use canvas::path::{Mask, Path, floor, root};
use canvas::shapes::Corners;
use canvas::talk::Shape;
use canvas::Area;

pub const NIGHT: u32 = 0x0B0E1C;
pub const DUSK: u32 = 0x1B1537;
pub const GLOW: u32 = 0xFF9E64;
pub const VIOLET: u32 = 0x7C5CFF;
pub const BAR: u32 = 0x20263A;
pub const BAR_BEHIND: u32 = 0x181C2B;
pub const PAPER: u32 = 0x121623;
pub const INK: u32 = 0xE8ECF6;
pub const INK_BEHIND: u32 = 0x8A93AB;
pub const EDGE: u32 = 0xFFFFFF;
pub const STOP: u32 = 0xFF6B7A;
pub const LIGHT: u32 = 0x6EA8FF;

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Look {
    pub scale: u16,
    pub bar: i32,
    pub corner: f32,
    pub soft: i32,
    pub drop: i32,
    pub gap: i32,
    pub letter: f32,
    pub grip: i32,
    pub reach: i32,
    pub button: i32,
}

impl Look {
    pub fn new(scale: u16) -> Look {
        let by = |v: i32| (v * scale as i32 + 50) / 100;
        Look { scale, bar: by(38), corner: by(12) as f32, soft: by(34), drop: by(10), gap: by(8), letter: by(14) as f32, grip: by(7), reach: by(18), button: by(26) }
    }

    pub fn by(&self, v: i32) -> i32 {
        (v * self.scale as i32 + 50) / 100
    }

    pub fn corners(&self) -> Corners {
        Corners::all(self.corner)
    }
}

fn dots(x: i32, y: i32) -> u32 {
    let mut n = (x as u32).wrapping_mul(0x9E37_79B1) ^ (y as u32).wrapping_mul(0x85EB_CA77);
    n = (n ^ n >> 15).wrapping_mul(0x2C1B_3C6D);
    n = (n ^ n >> 12).wrapping_mul(0x297A_2D39);
    n ^ n >> 15
}

struct Mood {
    night: u32,
    dusk: u32,
    glow: u32,
    veil: u32,
    /// How strong the glow and the veil are.
    warm: f32,
    cool: f32,
    lines: u8,
    /// Where the sun is, in parts of the screen.
    sun: (f32, f32),
}

const MOODS: [Mood; 5] = [
    Mood { night: NIGHT, dusk: DUSK, glow: GLOW, veil: VIOLET, warm: 0.62, cool: 0.22, lines: 34, sun: (0.80, 1.06) },
    Mood { night: 0x07121B, dusk: 0x0C2A2E, glow: 0x5BE0A8, veil: 0x2F7BD9, warm: 0.40, cool: 0.34, lines: 26, sun: (0.22, 1.10) },
    Mood { night: 0x1C1226, dusk: 0x4A2238, glow: 0xFFC27A, veil: 0xE0607E, warm: 0.70, cool: 0.34, lines: 30, sun: (0.50, 1.12) },
    Mood { night: 0x050A18, dusk: 0x0B1D3F, glow: 0x6EA8FF, veil: 0x3157C9, warm: 0.34, cool: 0.30, lines: 28, sun: (0.86, -0.08) },
    Mood { night: 0x10131C, dusk: 0x171B27, glow: 0x171B27, veil: 0x171B27, warm: 0.0, cool: 0.0, lines: 0, sun: (0.80, 1.06) },
];

pub fn sky(w: i32, h: i32, which: u8) -> Sheet {
    let m = &MOODS[which as usize % MOODS.len()];
    let mut s = Sheet::new(w, h, solid(m.night));
    let size = w.max(h) as f32;
    let sun = (w as f32 * m.sun.0, h as f32 * m.sun.1);
    let parts = |c: u32| [(c >> 16 & 0xFF) as f32, (c >> 8 & 0xFF) as f32, (c & 0xFF) as f32];
    let (night, dusk, glow, violet) = (parts(m.night), parts(m.dusk), parts(m.glow), parts(m.veil));
    for y in 0..h {
        let down = y as f32 / h.max(1) as f32;
        let row = &mut s.pixels[(y * w) as usize..((y + 1) * w) as usize];
        for (x, p) in row.iter_mut().enumerate() {
            let (dx, dy) = (x as f32 - sun.0, y as f32 - sun.1);
            let far = root(dx * dx + dy * dy) / size;
            let near = (1.0 - far / 0.34).max(0.0);
            let halo = (1.0 - far / 0.85).max(0.0);
            let (warm, cool) = (near * near * near * m.warm, halo * halo * m.cool);
            let noise = (dots(x as i32, y) & 0xFF) as f32 / 255.0;
            let mut c = 0xFF;
            for k in 0..3 {
                let base = night[k] + (dusk[k] - night[k]) * down;
                let v = base + (violet[k] - base) * cool;
                let v = v + (glow[k] - v) * warm;
                c = c << 8 | (v + noise).clamp(0.0, 255.0) as u32;
            }
            *p = c;
        }
    }
    if m.lines == 0 {
        return s;
    }
    let mut on = s.canvas();
    stars(&mut on, w, h);
    for (i, r) in [0.42f32, 0.58, 0.78, 1.02].iter().enumerate() {
        orbit(&mut on, sun, r * size, paint(0xB9C4FF, m.lines - 6 * i as u8));
    }
    s
}

fn stars(on: &mut Canvas<'_>, w: i32, h: i32) {
    let cell = 46;
    for cy in 0..h / cell + 1 {
        for cx in 0..w / cell + 1 {
            let n = dots(cx + 991, cy + 17);
            if n % 5 < 3 {
                continue;
            }
            let (x, y) = (cx * cell + (n >> 8) as i32 % cell, cy * cell + (n >> 16) as i32 % cell);
            let high = 255 - (y * 230 / h.max(1)).min(230) as u32;
            let bright = (40 + (n >> 24) % 130) * high / 255;
            let r = 0.55 + (n >> 20 & 7) as f32 * 0.09;
            Path::new().circle((x as f32, y as f32), r).mask().draw(on, 0, 0, paint(0xDCE4FF, bright as u8));
        }
    }
}

fn orbit(on: &mut Canvas<'_>, (cx, cy): (f32, f32), r: f32, c: u32) {
    let clip = on.clip();
    for y in clip.y..clip.bottom() {
        let dy = y as f32 + 0.5 - cy;
        let reach = |r: f32| root((r * r - dy * dy).max(0.0));
        let (near, far) = (reach(r - 1.0), reach(r + 1.0));
        let left = floor(cx - near) + 2;
        for (from, to) in [(floor(cx - far) - 1, left), ((floor(cx + near) - 1).max(left), floor(cx + far) + 2)] {
            for x in from.max(clip.x)..to.min(clip.right()) {
                let dx = x as f32 + 0.5 - cx;
                let off = (root(dx * dx + dy * dy) - r).abs();
                if off < 1.0 {
                    on.fill(Area::new(x, y, 1, 1), canvas::paint::scaled(c, ((1.0 - off) * 255.0) as u32));
                }
            }
        }
    }
}

pub struct Pointer {
    dark: Mask,
    light: Mask,
}

impl Pointer {
    pub fn area(&self) -> Area {
        self.dark.area().around(self.light.area())
    }

    pub fn draw(&self, on: &mut Canvas<'_>, x: i32, y: i32) {
        self.dark.draw(on, x, y, paint(0x05070E, 235));
        self.light.draw(on, x, y, solid(0xFFFFFF));
    }

    pub fn new(shape: Shape, scale: u16) -> Pointer {
        let k = scale as f32 / 100.0;
        let (mut dark, mut light) = (Path::new(), Path::new());
        match shape {
            Shape::None => {}
            Shape::Arrow => {
                corner(&mut dark, k, &[(0.0, 0.0), (0.0, 18.6), (4.6, 14.6), (7.7, 21.4), (11.9, 19.5), (8.9, 12.9), (15.0, 12.4)]);
                corner(&mut light, k, &[(1.4, 3.0), (1.4, 15.4), (5.1, 12.3), (8.4, 19.5), (10.1, 18.7), (6.9, 11.6), (11.5, 11.3)]);
            }
            Shape::Hand => {
                hand(&mut dark, k, 1.4);
                hand(&mut light, k, 0.0);
            }
            Shape::Text => {
                for (path, more) in [(&mut dark, 1.2), (&mut light, 0.0)] {
                    bar(path, k, (0.0, -8.0), (0.0, 8.0), 1.4 + 2.0 * more, more);
                    bar(path, k, (-3.0, -8.5), (3.0, -8.5), 1.4 + 2.0 * more, more);
                    bar(path, k, (-3.0, 8.5), (3.0, 8.5), 1.4 + 2.0 * more, more);
                }
            }
            Shape::Cross => {
                for (path, more) in [(&mut dark, 1.2), (&mut light, 0.0)] {
                    bar(path, k, (0.0, -9.0), (0.0, 9.0), 1.5 + 2.0 * more, more);
                    bar(path, k, (-9.0, 0.0), (9.0, 0.0), 1.5 + 2.0 * more, more);
                }
            }
            Shape::Move | Shape::Wide | Shape::Tall | Shape::Falling | Shape::Rising => {
                let d = core::f32::consts::FRAC_1_SQRT_2;
                let ways: &[(f32, f32)] = match shape {
                    Shape::Wide => &[(1.0, 0.0)],
                    Shape::Tall => &[(0.0, 1.0)],
                    Shape::Falling => &[(d, d)],
                    Shape::Rising => &[(d, -d)],
                    _ => &[(1.0, 0.0), (0.0, 1.0)],
                };
                for &way in ways {
                    arrows(&mut dark, k, way, 1.3);
                    arrows(&mut light, k, way, 0.0);
                }
            }
        }
        Pointer { dark: dark.mask(), light: light.mask() }
    }
}

fn corner(path: &mut Path, k: f32, points: &[(f32, f32)]) {
    for (i, p) in points.iter().enumerate() {
        let p = (p.0 * k, p.1 * k);
        if i == 0 { path.start(p) } else { path.line(p) };
    }
    path.close();
}

fn bar(path: &mut Path, k: f32, a: (f32, f32), b: (f32, f32), wide: f32, more: f32) {
    let (dx, dy) = (b.0 - a.0, b.1 - a.1);
    let long = root(dx * dx + dy * dy).max(0.001);
    let (ex, ey) = (dx / long * more, dy / long * more);
    path.stroke(((a.0 - ex) * k, (a.1 - ey) * k), ((b.0 + ex) * k, (b.1 + ey) * k), wide * k);
}

fn arrows(path: &mut Path, k: f32, (x, y): (f32, f32), more: f32) {
    let at = |along: f32, side: f32| ((x * along - y * side) * k, (y * along + x * side) * k);
    let (tip, base, wide, thin) = (10.5 + 1.5 * more, 5.5 - 0.6 * more, 4.4 + 1.6 * more, 0.9 + more);
    path.start(at(tip, 0.0)).line(at(base, wide)).line(at(base, thin)).line(at(-base, thin)).line(at(-base, wide));
    path.line(at(-tip, 0.0)).line(at(-base, -wide)).line(at(-base, -thin)).line(at(base, -thin)).line(at(base, -wide)).close();
}

fn hand(path: &mut Path, k: f32, more: f32) {
    let p = |x: f32, y: f32| (x * k, y * k);
    let m = more;
    path.start(p(-1.6 - m, 1.4)).curve(p(-1.6 - m, -0.4 - m), p(0.0, -0.4 - m)).curve(p(1.6 + m, -0.4 - m), p(1.6 + m, 1.4)).line(p(1.6 + m, 7.4 - m));
    path.line(p(7.6, 8.6 - m)).curve(p(10.2 + m, 9.2 - m), p(10.0 + m, 11.8)).line(p(8.8 + m, 18.6 + m)).line(p(-0.8 - m * 0.4, 18.6 + m));
    path.line(p(-5.4 - m, 12.4 + m * 0.4)).curve(p(-6.0 - m, 10.4 - m), p(-4.0, 10.0 - m)).line(p(-1.6 - m, 11.6 - m)).close();
}

pub fn cross(on: &mut Canvas<'_>, a: Area, wide: f32, c: u32) {
    let (x0, y0, x1, y1) = (a.x as f32, a.y as f32, a.right() as f32, a.bottom() as f32);
    Path::new().stroke((x0, y0), (x1, y1), wide).mask().draw(on, 0, 0, c);
    Path::new().stroke((x0, y1), (x1, y0), wide).mask().draw(on, 0, 0, c);
}



#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_sky_is_opaque_and_dark_enough_for_light_text() {
        let s = sky(320, 200, 0);
        assert!(s.pixels.iter().all(|c| c >> 24 == 255));
        let top: u32 = s.pixels[..3200].iter().map(|c| (c >> 8) & 0xFF).sum::<u32>() / 3200;
        assert!(top < 40, "{top}");
        assert!(sky(320, 200, 0).pixels == s.pixels);
        assert_eq!(sky(1, 1, 3).pixels.len(), 1);
    }

    #[test]
    fn every_pointer_has_a_light_shape_inside_a_dark_one() {
        for shape in [Shape::Arrow, Shape::Hand, Shape::Text, Shape::Cross, Shape::Move, Shape::Wide, Shape::Tall, Shape::Falling, Shape::Rising] {
            for scale in [100, 150, 200] {
                let p = Pointer::new(shape, scale);
                assert!(p.light.cover.iter().any(|&c| c == 255), "{shape:?}");
                assert!(p.dark.area().covers(p.light.area()), "{shape:?} {:?} {:?}", p.dark.area(), p.light.area());
                assert!(p.area().grown(1).holds(0, 0), "{shape:?} does not touch the place it points at");
            }
        }
        assert!(Pointer::new(Shape::None, 100).area().is_empty());
    }
}
