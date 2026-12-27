use canvas::Area;

pub const BAR: i32 = 58;
pub const FOOT: i32 = 38;
pub const PAST: i32 = 58;
pub const SIDE: i32 = 196;
pub const LOOK: i32 = 252;
pub const HEAD: i32 = 28;

/// Where the parts of the window are.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Plan {
    pub scale: u16,
    pub bar: Area,
    pub side: Area,
    pub main: Area,
    pub look: Area,
    pub past: Area,
    pub foot: Area,
}

impl Plan {
    pub fn new((w, h): (i32, i32), scale: u16, past: bool, look: bool) -> Plan {
        let by = |v: i32| (v * scale as i32 + 50) / 100;
        let bar = Area::new(0, 0, w, by(BAR).min(h));
        let foot = Area::new(0, (h - by(FOOT)).max(bar.bottom()), w, by(FOOT).min(h - bar.h));
        let tall = if past { by(PAST).min((foot.y - bar.bottom()).max(0)) } else { 0 };
        let past = Area::new(0, foot.y - tall, w, tall);
        let body = (past.y - bar.bottom()).max(0);
        let side = Area::new(0, bar.bottom(), if w >= by(560) { by(SIDE) } else { 0 }, body);
        let wide = if look && w >= by(780) { by(LOOK) } else { 0 };
        let look = Area::new(w - wide, bar.bottom(), wide, body);
        let main = Area::new(side.right(), bar.bottom(), look.x - side.right(), body);
        Plan { scale, bar, side, main, look, past, foot }
    }

    pub fn by(&self, v: i32) -> i32 {
        (v * self.scale as i32 + 50) / 100
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Way {
    #[default]
    Icons,
    List,
    Tiles,
}

/// Things in rows and columns that can be rolled.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Grid {
    pub area: Area,
    pub cell: (i32, i32),
    pub across: usize,
    pub count: usize,
    pub edge: i32,
}

impl Grid {
    pub fn new(plan: &Plan, way: Way, count: usize) -> Grid {
        let m = plan.main;
        let edge = plan.by(12);
        let head = if way == Way::List { plan.by(HEAD) } else { 0 };
        let area = Area::new(m.x, m.y + head, m.w, (m.h - head).max(0));
        let room = (m.w - 2 * edge).max(1);
        let (least, tall) = match way {
            Way::Icons => (plan.by(118), plan.by(128)),
            Way::Tiles => (plan.by(190), plan.by(92)),
            Way::List => (room, plan.by(32)),
        };
        let across = (room / least.max(1)).max(1);
        Grid { area, cell: (room / across, tall), across: across as usize, count, edge }
    }

    pub fn tall(&self) -> i32 {
        (self.count.div_ceil(self.across) as i32).saturating_mul(self.cell.1).saturating_add(2 * self.edge)
    }

    pub fn lowest(&self) -> i32 {
        (self.tall() - self.area.h).max(0)
    }

    pub fn place(&self, i: usize, top: i32) -> Area {
        let (x, y) = ((i % self.across) as i32, (i / self.across) as i32);
        Area::new(self.area.x + self.edge + x * self.cell.0, self.area.y + self.edge - top + y * self.cell.1, self.cell.0, self.cell.1)
    }

    /// The things that are at least partly seen.
    pub fn seen(&self, top: i32) -> core::ops::Range<usize> {
        let first = ((top - self.edge).max(0) / self.cell.1) as usize * self.across;
        let rows = (self.area.h / self.cell.1 + 2) as usize;
        first.min(self.count)..(first + rows * self.across).min(self.count)
    }

    pub fn at(&self, x: i32, y: i32, top: i32) -> Option<usize> {
        if !self.area.holds(x, y) {
            return None;
        }
        let (x, y) = (x - self.area.x - self.edge, y - self.area.y - self.edge + top);
        if x < 0 || y < 0 || x / self.cell.0 >= self.across as i32 {
            return None;
        }
        Some((y / self.cell.1) as usize * self.across + (x / self.cell.0) as usize).filter(|&i| i < self.count)
    }

    /// The things a rubber band touches.
    pub fn under(&self, band: Area, top: i32) -> impl Iterator<Item = usize> {
        let g = *self;
        self.seen(top).filter(move |&i| g.place(i, top).grown(-g.edge / 2).meets(band))
    }

    /// How far to roll so that this thing is seen whole.
    pub fn follow(&self, i: usize, top: i32) -> i32 {
        let p = self.place(i.min(self.count.saturating_sub(1)), 0);
        let (from, to) = (p.y - self.area.y - self.edge, p.bottom() - self.area.y + self.edge - self.area.h);
        top.max(to).min(from).clamp(0, self.lowest())
    }

    pub fn step(&self, from: usize, across: i32, down: i32) -> usize {
        if self.count == 0 {
            return 0;
        }
        let last = self.count - 1;
        let to = from as i64 + across as i64 + down as i64 * self.across as i64;
        if down != 0 && to < 0 {
            return from;
        }
        if down > 0 && to > last as i64 {
            return if from / self.across < last / self.across { last } else { from };
        }
        to.clamp(0, last as i64) as usize
    }
}

/// The line of moments: the oldest on the left, today on the right.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Slider {
    pub track: Area,
    pub count: usize,
}

impl Slider {
    pub fn new(plan: &Plan, count: usize) -> Slider {
        let p = plan.past;
        let (left, right) = (plan.by(150), plan.by(64));
        Slider { track: Area::new(p.x + left, p.y + p.h / 2 - plan.by(2) + plan.by(8), (p.w - left - right).max(1), plan.by(4)), count }
    }

    /// Place 0 is today, 1 the newest moment, and so on.
    pub fn place(&self, moment: usize) -> i32 {
        self.track.right() - (moment as i64 * self.track.w as i64 / self.count.max(1) as i64) as i32
    }

    pub fn at(&self, x: i32) -> usize {
        let from_right = (self.track.right() - x).clamp(0, self.track.w) as i64;
        ((from_right * self.count as i64 * 2 + self.track.w as i64) / (2 * self.track.w as i64)) as usize
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_parts_never_overlap_and_fill_the_window() {
        for w in [120, 400, 559, 560, 780, 1000, 1600] {
            for h in [60, 100, 300, 700, 1200] {
                for scale in [100, 125, 200] {
                    for (past, look) in [(false, false), (true, false), (false, true), (true, true)] {
                        let p = Plan::new((w, h), scale, past, look);
                        let all = [p.bar, p.side, p.main, p.look, p.past, p.foot];
                        for (i, a) in all.iter().enumerate() {
                            assert!(a.w >= 0 && a.h >= 0 && a.x >= 0 && a.y >= 0 && a.right() <= w && a.bottom() <= h.max(1), "{w}x{h} {scale} {i}: {a:?}");
                            assert!(all[i + 1..].iter().all(|b| a.is_empty() || b.is_empty() || !a.meets(*b)), "{w}x{h} {scale} {i}");
                        }
                        assert_eq!(all.iter().map(|a| a.pixels()).sum::<i64>(), w as i64 * h as i64);
                    }
                }
            }
        }
    }

    #[test]
    fn what_is_drawn_is_what_is_hit() {
        for way in [Way::Icons, Way::List, Way::Tiles] {
            for count in [0, 1, 7, 200, 16384] {
                let g = Grid::new(&Plan::new((1000, 640), 100, false, true), way, count);
                for top in [0, g.lowest() / 2, g.lowest()] {
                    for i in g.seen(top) {
                        let p = g.place(i, top);
                        let mid = (p.x + p.w / 2, p.y + p.h / 2);
                        assert_eq!(g.at(mid.0, mid.1, top), g.area.holds(mid.0, mid.1).then_some(i));
                    }
                    let seen = g.seen(top);
                    assert!((0..count).step_by(97).filter(|i| !seen.contains(i)).all(|i| !g.place(i, top).meets(g.area)));
                }
            }
        }
    }

    #[test]
    fn arrows_stay_on_the_things() {
        let g = Grid { area: Area::new(0, 0, 400, 300), cell: (100, 100), across: 4, count: 10, edge: 0 };
        assert_eq!([g.step(0, -1, 0), g.step(0, 0, -1), g.step(9, 1, 0), g.step(1, 0, 1), g.step(7, 0, 1), g.step(9, 0, 1), g.step(5, 0, -1)], [0, 0, 9, 5, 9, 9, 1]);
        assert_eq!(Grid { count: 0, ..g }.step(0, 1, 1), 0);
        assert_eq!((g.follow(0, 50), g.follow(9, 0), g.follow(5, 0)), (0, 0, 0));
        let small = Grid { area: Area::new(0, 0, 400, 150), ..g };
        assert_eq!((small.follow(9, 0), small.follow(0, 150), small.follow(4, 60)), (150, 0, 60));
        assert_eq!(g.under(Area::new(90, 90, 20, 20), 0).collect::<Vec<_>>(), [0, 1, 4, 5]);
    }

    #[test]
    fn the_slider_goes_from_the_oldest_moment_to_today() {
        let s = Slider::new(&Plan::new((1000, 640), 100, true, false), 5);
        for i in 0..=5 {
            assert_eq!(s.at(s.place(i)), i);
        }
        assert_eq!((s.at(-50), s.at(5000)), (5, 0));
        let none = Slider { count: 0, ..s };
        assert_eq!((none.at(300), none.place(0)), (0, none.track.right()));
    }
}
