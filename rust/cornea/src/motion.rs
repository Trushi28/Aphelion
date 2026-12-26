use canvas::Area;

const MS: u64 = 1_000_000;

pub fn eased(part: f32) -> f32 {
    let left = 1.0 - part.clamp(0.0, 1.0);
    1.0 - left * left * left
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Box {
    pub x: f32,
    pub y: f32,
    pub w: f32,
    pub h: f32,
}

impl Box {
    pub fn of(a: Area) -> Box {
        Box { x: a.x as f32, y: a.y as f32, w: a.w as f32, h: a.h as f32 }
    }

    pub fn shrunk(a: Area, by: f32) -> Box {
        let (w, h) = (a.w as f32 * by, a.h as f32 * by);
        Box { x: a.x as f32 + (a.w as f32 - w) / 2.0, y: a.y as f32 + (a.h as f32 - h) / 2.0, w, h }
    }

    pub fn area(self) -> Area {
        let r = canvas::path::round;
        let (x, y) = (r(self.x), r(self.y));
        Area::new(x, y, r(self.x + self.w) - x, r(self.y + self.h) - y)
    }

    fn towards(self, to: Box, part: f32) -> Box {
        let go = |a: f32, b: f32| a + (b - a) * part;
        Box { x: go(self.x, to.x), y: go(self.y, to.y), w: go(self.w, to.w), h: go(self.h, to.h) }
    }
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Motion {
    pub from: Box,
    pub to: Box,
    pub clear: (f32, f32),
    pub begun: u64,
    pub long: u64,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct View {
    pub at: Area,
    pub alpha: u8,
}

impl Motion {
    pub fn new(from: Box, to: Box, clear: (f32, f32), begun: u64, ms: u64) -> Motion {
        Motion { from, to, clear, begun, long: ms * MS }
    }

    pub fn over(&self, now: u64) -> bool {
        now >= self.begun + self.long
    }

    pub fn view(&self, now: u64) -> View {
        let part = eased(now.saturating_sub(self.begun) as f32 / self.long.max(1) as f32);
        let alpha = self.clear.0 + (self.clear.1 - self.clear.0) * part;
        View { at: self.from.towards(self.to, part).area(), alpha: (alpha.clamp(0.0, 1.0) * 255.0 + 0.5) as u8 }
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Glide {
    speed: (f32, f32),
    kept: (f32, f32),
    last: u64,
    pub running: bool,
}

const SLOWEST: f32 = 25.0;
const FASTEST: f32 = 9000.0;

impl Glide {
    pub fn push(&mut self, x: f32, y: f32, now: u64) {
        let spent = now.saturating_sub(self.last).clamp(2 * MS, 200 * MS) as f32 / 1.0e9;
        let keep = if self.running || spent > 0.1 { 0.0 } else { 0.6 };
        let mix = |old: f32, new: f32| (old * keep + new / spent * (1.0 - keep)).clamp(-FASTEST, FASTEST);
        *self = Glide { speed: (mix(self.speed.0, x), mix(self.speed.1, y)), last: now, ..Glide::default() };
    }

    pub fn let_go(&mut self, now: u64) {
        let fresh = now.saturating_sub(self.last) < 60 * MS;
        self.running = fresh && self.fast();
        self.last = now;
    }

    pub fn stop(&mut self) {
        *self = Glide::default();
    }

    fn fast(&self) -> bool {
        self.speed.0.abs() > SLOWEST || self.speed.1.abs() > SLOWEST
    }

    pub fn step(&mut self, now: u64) -> (i32, i32) {
        if !self.running {
            return (0, 0);
        }
        let mut left = (now.saturating_sub(self.last).min(100 * MS) / MS) as u32;
        self.last += left as u64 * MS;
        while left > 0 {
            self.kept = (self.kept.0 + self.speed.0 / 1000.0, self.kept.1 + self.speed.1 / 1000.0);
            self.speed = (self.speed.0 * 0.9965, self.speed.1 * 0.9965);
            left -= 1;
        }
        self.running = self.fast();
        self.whole()
    }

    fn whole(&mut self) -> (i32, i32) {
        let (x, y) = (self.kept.0 as i32, self.kept.1 as i32);
        self.kept = (self.kept.0 - x as f32, self.kept.1 - y as f32);
        (x, y)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_motion_begins_and_ends_where_it_should() {
        let (a, b) = (Area::new(10, 20, 300, 200), Area::new(500, 90, 640, 480));
        let m = Motion::new(Box::of(a), Box::of(b), (0.0, 1.0), 1000, 200);
        assert_eq!(m.view(1000), View { at: a, alpha: 0 });
        assert_eq!(m.view(1000 + 200 * MS), View { at: b, alpha: 255 });
        assert_eq!(m.view(u64::MAX), View { at: b, alpha: 255 });
        assert!(!m.over(1000 + 199 * MS) && m.over(1000 + 200 * MS));
        let xs: Vec<i32> = (0..=200).map(|i| m.view(1000 + i * MS).at.x).collect();
        assert!(xs.windows(2).all(|p| p[0] <= p[1]));
    }

    #[test]
    fn a_glide_slows_down_and_stops() {
        let mut g = Glide::default();
        for i in 1..20 {
            g.push(0.0, 12.0, i * 8 * MS);
        }
        g.let_go(20 * 8 * MS);
        assert!(g.running);
        let (mut total, mut now, mut last) = (0, 160 * MS, i32::MAX);
        for _ in 0..1000 {
            now += 16 * MS;
            let (x, y) = g.step(now);
            assert!(x == 0 && y >= 0 && y <= last.saturating_add(1));
            last = y;
            total += y;
            if !g.running {
                break;
            }
        }
        assert!(!g.running && (300..600).contains(&total), "{total}");
        g.push(0.0, 50.0, now);
        g.let_go(now + 500 * MS);
        assert!(!g.running);
    }
}
