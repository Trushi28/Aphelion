use alloc::vec::Vec;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Area {
    pub x: i32,
    pub y: i32,
    pub w: i32,
    pub h: i32,
}

impl Area {
    pub const NONE: Area = Area { x: 0, y: 0, w: 0, h: 0 };

    pub const fn new(x: i32, y: i32, w: i32, h: i32) -> Area {
        Area { x, y, w, h }
    }

    pub const fn is_empty(self) -> bool {
        self.w <= 0 || self.h <= 0
    }

    pub const fn right(self) -> i32 {
        self.x.saturating_add(self.w)
    }

    pub const fn bottom(self) -> i32 {
        self.y.saturating_add(self.h)
    }

    pub const fn pixels(self) -> i64 {
        if self.is_empty() { 0 } else { self.w as i64 * self.h as i64 }
    }

    pub fn common(self, o: Area) -> Area {
        let (x, y) = (self.x.max(o.x), self.y.max(o.y));
        let a = Area::new(x, y, self.right().min(o.right()).saturating_sub(x), self.bottom().min(o.bottom()).saturating_sub(y));
        if a.is_empty() || self.is_empty() || o.is_empty() { Area::NONE } else { a }
    }

    pub fn meets(self, o: Area) -> bool {
        !self.common(o).is_empty()
    }

    pub fn around(self, o: Area) -> Area {
        if self.is_empty() {
            return o;
        }
        if o.is_empty() {
            return self;
        }
        let (x, y) = (self.x.min(o.x), self.y.min(o.y));
        Area::new(x, y, self.right().max(o.right()) - x, self.bottom().max(o.bottom()) - y)
    }

    pub fn shifted(self, x: i32, y: i32) -> Area {
        Area::new(self.x + x, self.y + y, self.w, self.h)
    }

    pub fn holds(self, x: i32, y: i32) -> bool {
        x >= self.x && y >= self.y && x < self.right() && y < self.bottom()
    }

    pub fn covers(self, o: Area) -> bool {
        o.is_empty() || self.common(o) == o
    }

    pub const fn grown(self, by: i32) -> Area {
        Area::new(self.x - by, self.y - by, self.w + 2 * by, self.h + 2 * by)
    }

    pub const fn moved(self, x: i32, y: i32) -> Area {
        Area::new(self.x + x, self.y + y, self.w, self.h)
    }
}

pub const MOST: usize = 24;
const SLACK: i64 = 2048;

#[derive(Clone, Debug, Default)]
pub struct Areas {
    list: Vec<Area>,
}

impl Areas {
    pub const fn new() -> Areas {
        Areas { list: Vec::new() }
    }

    pub fn add(&mut self, mut a: Area) {
        if a.is_empty() || self.list.iter().any(|o| o.covers(a)) {
            return;
        }
        while let Some(i) = self.list.iter().position(|&o| a.around(o).pixels() <= a.pixels() + o.pixels() - a.common(o).pixels() + SLACK) {
            a = a.around(self.list.swap_remove(i));
        }
        self.list.push(a);
        if self.list.len() > MOST {
            self.join_closest();
        }
    }

    fn join_closest(&mut self) {
        let mut best = (i64::MAX, 0, 1);
        for i in 0..self.list.len() {
            for j in i + 1..self.list.len() {
                let (a, b) = (self.list[i], self.list[j]);
                let waste = a.around(b).pixels() - a.pixels() - b.pixels();
                if waste < best.0 {
                    best = (waste, i, j);
                }
            }
        }
        let b = self.list.swap_remove(best.2);
        let a = self.list.swap_remove(best.1);
        self.list.push(a.around(b));
    }

    pub fn list(&self) -> &[Area] {
        &self.list
    }

    pub fn is_empty(&self) -> bool {
        self.list.is_empty()
    }

    pub fn clear(&mut self) {
        self.list.clear();
    }

    pub fn holds(&self, x: i32, y: i32) -> bool {
        self.list.iter().any(|a| a.holds(x, y))
    }
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;

    pub fn dice(seed: u64) -> impl FnMut(i32) -> i32 {
        let mut s = seed | 1;
        move |below| {
            s ^= s << 13;
            s ^= s >> 7;
            s ^= s << 17;
            ((s >> 8) % below as u64) as i32
        }
    }

    #[test]
    fn common_and_around_agree_with_counting() {
        let mut roll = dice(5);
        for _ in 0..3000 {
            let mut any = || Area::new(roll(12) - 2, roll(12) - 2, roll(9) - 1, roll(9) - 1);
            let (a, b) = (any(), any());
            let (c, u) = (a.common(b), a.around(b));
            for y in -3..24 {
                for x in -3..24 {
                    let (in_a, in_b) = (!a.is_empty() && a.holds(x, y), !b.is_empty() && b.holds(x, y));
                    assert_eq!(c.holds(x, y), in_a && in_b);
                    assert!(!(in_a || in_b) || u.holds(x, y));
                }
            }
            assert_eq!(a.meets(b), c.pixels() > 0);
            assert_eq!(a.covers(b), b.is_empty() || c == b);
        }
    }

    #[test]
    fn nothing_added_is_ever_forgotten() {
        let mut roll = dice(77);
        for round in 0..200 {
            let mut areas = Areas::new();
            let size = if round % 2 == 0 { 400 } else { 40 };
            let mut added = Vec::new();
            for _ in 0..roll(90) {
                let a = Area::new(roll(1900), roll(1000), roll(size), roll(size));
                areas.add(a);
                added.push(a);
                assert!(areas.list().len() <= MOST);
            }
            for a in added.iter().filter(|a| !a.is_empty()) {
                for (x, y) in [(a.x, a.y), (a.right() - 1, a.y), (a.x, a.bottom() - 1), (a.right() - 1, a.bottom() - 1), (a.x + a.w / 2, a.y + a.h / 2)] {
                    assert!(areas.holds(x, y));
                }
            }
        }
    }

    #[test]
    fn far_apart_areas_stay_apart() {
        let mut areas = Areas::new();
        areas.add(Area::new(0, 0, 100, 100));
        areas.add(Area::new(1000, 900, 100, 100));
        assert_eq!(areas.list().len(), 2);
        areas.add(Area::new(90, 0, 100, 100));
        assert_eq!(areas.list().len(), 2);
        areas.add(Area::new(0, 0, 0, 50));
        assert_eq!(areas.list().iter().map(|a| a.pixels()).sum::<i64>(), 19000 + 10000);
    }
}
