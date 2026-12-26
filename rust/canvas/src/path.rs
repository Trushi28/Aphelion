use crate::area::Area;
use crate::paint::Canvas;
use alloc::vec;
use alloc::vec::Vec;
use core::arch::x86_64::{_mm_cvtss_f32, _mm_set_ss, _mm_sqrt_ss};

pub type Point = (f32, f32);

pub fn root(v: f32) -> f32 {
    unsafe { _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(v))) }
}

pub fn floor(v: f32) -> i32 {
    let n = v as i32;
    n - (n as f32 > v) as i32
}

pub fn ceil(v: f32) -> i32 {
    -floor(-v)
}

pub fn round(v: f32) -> i32 {
    floor(v + 0.5)
}

const ERROR: f32 = 0.02;
const MOST_SIDE: i32 = 4096;

#[derive(Clone, Debug, Default)]
pub struct Path {
    points: Vec<Point>,
    ends: Vec<usize>,
}

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Mask {
    pub x: i32,
    pub y: i32,
    pub w: i32,
    pub h: i32,
    pub cover: Vec<u8>,
}

impl Mask {
    pub fn draw(&self, on: &mut Canvas<'_>, x: i32, y: i32, c: u32) {
        on.mask(x + self.x, y + self.y, self.w, &self.cover, c);
    }

    pub fn area(&self) -> Area {
        Area::new(self.x, self.y, self.w, self.h)
    }
}

impl Path {
    pub fn new() -> Path {
        Path::default()
    }

    fn here(&self) -> Point {
        self.points.last().copied().unwrap_or_default()
    }

    pub fn start(&mut self, p: Point) -> &mut Path {
        self.close();
        self.points.push(p);
        self
    }

    pub fn line(&mut self, p: Point) -> &mut Path {
        self.points.push(p);
        self
    }

    pub fn curve(&mut self, by: Point, to: Point) -> &mut Path {
        let from = self.here();
        let (bx, by_) = (from.0 - 2.0 * by.0 + to.0, from.1 - 2.0 * by.1 + to.1);
        let n = ceil(root(root(bx * bx + by_ * by_) / (4.0 * ERROR))).clamp(1, 64);
        for i in 1..=n {
            let t = i as f32 / n as f32;
            let (a, b, c) = ((1.0 - t) * (1.0 - t), 2.0 * t * (1.0 - t), t * t);
            self.points.push((a * from.0 + b * by.0 + c * to.0, a * from.1 + b * by.1 + c * to.1));
        }
        self
    }

    pub fn close(&mut self) -> &mut Path {
        if self.points.len() > self.ends.last().copied().unwrap_or(0) {
            self.ends.push(self.points.len());
        }
        self
    }

    pub fn circle(&mut self, (x, y): Point, r: f32) -> &mut Path {
        const K: f32 = 0.414_213_56;
        let d = r * core::f32::consts::FRAC_1_SQRT_2;
        self.start((x + r, y));
        for (by, to) in [((r, r * K), (d, d)), ((r * K, r), (0.0, r)), ((-r * K, r), (-d, d)), ((-r, r * K), (-r, 0.0)), ((-r, -r * K), (-d, -d)), ((-r * K, -r), (0.0, -r)), ((r * K, -r), (d, -d)), ((r, -r * K), (r, 0.0))] {
            self.curve((x + by.0, y + by.1), (x + to.0, y + to.1));
        }
        self.close()
    }

    pub fn stroke(&mut self, a: Point, b: Point, wide: f32) -> &mut Path {
        let (dx, dy) = (b.0 - a.0, b.1 - a.1);
        let long = root(dx * dx + dy * dy);
        if long > 0.0 {
            let (nx, ny) = (-dy / long * wide / 2.0, dx / long * wide / 2.0);
            self.start((a.0 + nx, a.1 + ny)).line((b.0 + nx, b.1 + ny)).line((b.0 - nx, b.1 - ny)).line((a.0 - nx, a.1 - ny)).close();
        }
        self
    }

    pub fn mask(&mut self) -> Mask {
        self.close();
        let (mut least, mut most) = ((f32::MAX, f32::MAX), (f32::MIN, f32::MIN));
        for &(x, y) in &self.points {
            if !x.is_finite() || !y.is_finite() {
                return Mask::default();
            }
            least = (least.0.min(x), least.1.min(y));
            most = (most.0.max(x), most.1.max(y));
        }
        if self.points.is_empty() {
            return Mask::default();
        }
        let (left, top) = (floor(least.0), floor(least.1));
        let (w, h) = (ceil(most.0).saturating_sub(left), ceil(most.1).saturating_sub(top));
        if w <= 0 || h <= 0 || w > MOST_SIDE || h > MOST_SIDE {
            return Mask::default();
        }
        let stride = w as usize + 2;
        let mut turns = vec![0.0f32; stride * h as usize];
        let mut from = 0;
        for &end in &self.ends {
            let contour = &self.points[from..end];
            from = end;
            for (i, &p) in contour.iter().enumerate() {
                let q = contour[(i + 1) % contour.len()];
                edge(&mut turns, stride, (p.0 - left as f32, p.1 - top as f32), (q.0 - left as f32, q.1 - top as f32));
            }
        }
        let mut cover = Vec::with_capacity(w as usize * h as usize);
        for row in turns.chunks_exact(stride) {
            let mut sum = 0.0f32;
            cover.extend(row[..w as usize].iter().map(|t| {
                sum += t;
                (sum.abs().min(1.0) * 255.0 + 0.5) as u8
            }));
        }
        Mask { x: left, y: top, w, h, cover }
    }
}

fn edge(turns: &mut [f32], stride: usize, p: Point, q: Point) {
    if p.1 == q.1 {
        return;
    }
    let (way, p, q) = if p.1 < q.1 { (1.0, p, q) } else { (-1.0, q, p) };
    let lean = (q.0 - p.0) / (q.1 - p.1);
    let widest = (stride - 2) as f32;
    let rows = (turns.len() / stride) as i32;
    for line in floor(p.1).max(0)..ceil(q.1).min(rows) {
        let (top, bottom) = (p.1.max(line as f32), q.1.min(line as f32 + 1.0));
        let (a, b) = ((p.0 + (top - p.1) * lean).clamp(0.0, widest), (p.0 + (bottom - p.1) * lean).clamp(0.0, widest));
        let row = &mut turns[line as usize * stride..][..stride];
        let (left, right, tall) = (a.min(b), a.max(b), (bottom - top) * way);
        let (first, last) = (left as usize, right as usize);
        let mut spread = |column: usize, from: f32, to: f32, tall: f32| {
            let inside = (from + to) / 2.0 - column as f32;
            row[column] += tall * (1.0 - inside);
            row[column + 1] += tall * inside;
        };
        if first == last {
            spread(first, left, right, tall);
            continue;
        }
        let per = tall / (right - left);
        for column in first..=last {
            let (from, to) = (left.max(column as f32), right.min(column as f32 + 1.0));
            spread(column, from, to, per * (to - from));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::area::tests::dice;

    fn total(m: &Mask) -> f32 {
        m.cover.iter().map(|&c| c as f32 / 255.0).sum()
    }

    #[test]
    fn a_box_covers_exactly_its_part_of_each_pixel() {
        let m = Path::new().start((1.25, 2.5)).line((4.5, 2.5)).line((4.5, 4.0)).line((1.25, 4.0)).mask();
        assert_eq!((m.x, m.y, m.w, m.h), (1, 2, 4, 2));
        assert_eq!(m.cover, [96, 128, 128, 64, 191, 255, 255, 128]);
    }

    #[test]
    fn covered_pixels_add_up_to_the_true_size() {
        let mut roll = dice(21);
        for _ in 0..2000 {
            let mut p = || (roll(4000) as f32 / 100.0 - 10.0, roll(4000) as f32 / 100.0 - 10.0);
            let (a, b, c) = (p(), p(), p());
            let size = ((b.0 - a.0) * (c.1 - a.1) - (c.0 - a.0) * (b.1 - a.1)).abs() / 2.0;
            let m = Path::new().start(a).line(b).line(c).mask();
            assert!((total(&m) - size).abs() < 0.6 + size * 0.004, "{a:?} {b:?} {c:?}: {} against {size}", total(&m));
        }
        for r in [0.7f32, 3.0, 8.5, 40.0, 200.0] {
            let m = Path::new().circle((3.3, 9.1), r).mask();
            let size = core::f32::consts::PI * r * r;
            assert!((total(&m) - size).abs() < 0.05 + r * 0.13 + size * 0.004, "a circle of {r}: {} against {size}", total(&m));
        }
    }

    #[test]
    fn a_hole_drawn_the_other_way_round_stays_empty() {
        let mut p = Path::new();
        p.start((0.0, 0.0)).line((10.0, 0.0)).line((10.0, 10.0)).line((0.0, 10.0));
        p.start((3.0, 3.0)).line((3.0, 7.0)).line((7.0, 7.0)).line((7.0, 3.0));
        let m = p.mask();
        assert_eq!(m.cover[5 * 10 + 5], 0);
        assert_eq!(m.cover[10 + 1], 255);
        assert_eq!(total(&m), 84.0);
    }

    #[test]
    fn odd_paths_are_harmless() {
        assert_eq!(Path::new().mask(), Mask::default());
        assert_eq!(Path::new().start((5.0, 5.0)).mask(), Mask::default());
        assert_eq!(Path::new().start((f32::NAN, 0.0)).line((4.0, 4.0)).line((0.0, 4.0)).mask(), Mask::default());
        assert_eq!(Path::new().start((0.0, 0.0)).line((1.0e9, 0.0)).line((0.0, 1.0e9)).mask(), Mask::default());
        assert_eq!((floor(-1.5), ceil(-1.5), round(-1.5), round(2.5), floor(3.0), ceil(3.0)), (-2, -1, -1, 3, 3, 3));
    }
}
