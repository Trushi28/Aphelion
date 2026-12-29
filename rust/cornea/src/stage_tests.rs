use super::*;
use canvas::{LETTERS, Letters};
use std::collections::BTreeMap;

const W: i32 = 960;
const H: i32 = 600;

fn colour(id: Id, at: usize) -> u32 {
    solid((id.wrapping_mul(0x2F6B1D) & 0x7F7F7F) ^ (at as u32 / 7 % 32))
}

#[derive(Default)]
struct Program {
    size: (i32, i32),
    seat: Seat,
    asked: Option<(i32, i32)>,
    lazy: bool,
    told: Vec<Tell>,
    turn: u32,
}

struct Room {
    stage: Stage<'static>,
    pixels: Vec<u32>,
    programs: BTreeMap<Id, Program>,
    at: u64,
    drawn: i64,
}

impl Room {
    fn new() -> Room {
        let writer = Writer::new(Letters::open(LETTERS).unwrap());
        Room { stage: Stage::new(W, H, 100, writer), pixels: vec![0; (W * H) as usize], programs: BTreeMap::new(), at: 1_000 * MS, drawn: 0 }
    }

    fn answer(&mut self, id: Id) {
        let Some(p) = self.programs.get_mut(&id) else { return };
        let Some((w, h)) = p.asked.take() else { return };
        p.size = (w, h);
        p.turn += 1;
        let turn = p.turn;
        self.stage.say(id, Say::Sheet { w: w as u16, h: h as u16 }, &mut |_, _| unreachable!());
        self.stage.say(id, Say::Done { turn, areas: vec![] }, &mut |at, row| row.iter_mut().enumerate().for_each(|(i, p)| *p = colour(id, at + i)));
    }

    fn hear(&mut self) {
        while !self.stage.out.is_empty() {
            for o in core::mem::take(&mut self.stage.out) {
                match o {
                    Out::Drop(id) => drop(self.programs.remove(&id).expect("dropped twice")),
                    Out::Tell(id, t) => {
                        let p = self.programs.get_mut(&id).expect("a closed program was told something");
                        match &t {
                            Tell::Open { w, h, seat, .. } => (p.asked, p.seat) = (Some((*w as i32, *h as i32)), *seat),
                            Tell::Size { w, h, .. } => p.asked = Some((*w as i32, *h as i32)),
                            Tell::Seat(seat) => p.seat = *seat,
                            _ => {}
                        }
                        p.told.push(t);
                        if !p.lazy {
                            self.answer(id);
                        }
                    }
                }
            }
        }
    }

    fn open(&mut self, w: u16, h: u16, title: &str) -> Id {
        self.open_at(w, h, title, [0; 16], false)
    }

    fn open_at(&mut self, w: u16, h: u16, title: &str, seat: Seat, lazy: bool) -> Id {
        let id = self.stage.open(&Ask { w, h, title: title.into(), name: "test".into(), seat }).unwrap();
        self.programs.insert(id, Program { lazy, ..Program::default() });
        self.hear();
        id
    }

    fn leaf(&mut self, to: Id, from: Area, side: Side, w: u16, h: u16) -> Id {
        let id = self.stage.open_leaf(to, &Leaf { from, side, w, h }).unwrap();
        self.programs.insert(id, Program::default());
        self.hear();
        id
    }

    fn quit(&mut self, id: Id) {
        self.programs.remove(&id);
        self.stage.gone(id);
        self.hear();
    }

    fn wait(&mut self, ms: u64) {
        let end = self.at + ms * MS;
        while self.at < end {
            self.at = (self.at + 16 * MS).min(end);
            self.stage.step(self.at);
            self.stage.beat();
            self.hear();
            self.draw();
        }
    }

    fn resize(&mut self, w: i32, h: i32) {
        self.stage.resize(w, h);
        self.pixels = vec![0xDEAD_BEEF; (w * h) as usize];
        self.hear();
    }

    fn draw(&mut self) {
        self.drawn += self.stage.draw(&mut self.pixels).iter().map(|a| a.pixels()).sum::<i64>();
    }

    fn sense(&mut self, kind: Kind, code: u16, a: i32, b: i32) {
        self.at += 2 * MS;
        self.stage.step(self.at);
        self.stage.feel(&Sense { at_ns: self.at, kind, source: 1, code, a, b, extra: 0, tool: 2, held: self.stage.held });
        self.hear();
    }

    fn to(&mut self, x: i32, y: i32) {
        let part = |v: i32, most: i32| (v * 65536 + 32768) / most;
        let (w, h) = (self.stage.screen.w, self.stage.screen.h);
        let (x, y) = (x.min(w - 1), y.min(h - 1));
        self.sense(Kind::Place, 0, part(x, w), part(y, h));
        assert_eq!(self.stage.spot(), (x, y));
    }

    fn click(&mut self) {
        self.sense(Kind::Button, 1, 1, 0);
        self.sense(Kind::Button, 1, 0, 0);
    }

    fn drag(&mut self, from: (i32, i32), to: (i32, i32)) {
        self.to(from.0, from.1);
        self.sense(Kind::Button, 1, 1, 0);
        for i in 1..=8 {
            self.to(from.0 + (to.0 - from.0) * i / 8, from.1 + (to.1 - from.1) * i / 8);
            self.draw();
        }
        self.sense(Kind::Button, 1, 0, 0);
    }

    fn key(&mut self, code: u16, down: bool, held: u8) {
        self.stage.held = held;
        self.sense(Kind::Key, code, down as i32, 0);
    }

    fn body(&self, id: Id) -> Area {
        self.stage.windows[self.stage.find(id).unwrap()].body
    }

    fn at(&self, x: i32, y: i32) -> u32 {
        self.pixels[(y * self.stage.screen.w + x) as usize]
    }

    fn told(&mut self, id: Id) -> Vec<Tell> {
        core::mem::take(&mut self.programs.get_mut(&id).unwrap().told)
    }

    fn check_leaves(&self) {
        for (i, w) in self.stage.windows.iter().enumerate() {
            let Some(t) = w.tie else { continue };
            if w.leaving {
                continue;
            }
            let p = self.stage.find(t.to).expect("a leaf without its window");
            assert!(p < i && self.stage.windows[p..i].iter().skip(1).all(|o| self.stage.root(o.id) == self.stage.root(w.id)), "a leaf strayed");
        }
        assert!(self.stage.front.is_none_or(|f| self.stage.root(f) == f), "a leaf is in front");
    }

    fn check_whole(&mut self, what: &str) {
        self.draw();
        let was = self.pixels.clone();
        self.stage.damage.add(self.stage.screen);
        self.draw();
        if let Some(i) = (0..was.len()).find(|&i| was[i] != self.pixels[i]) {
            self.save("wrong-now");
            self.pixels = was;
            self.save("wrong-was");
            panic!("{what}: a pixel at {},{} was left behind", i as i32 % self.stage.screen.w, i as i32 / self.stage.screen.w);
        }
    }

    fn save(&self, name: &str) {
        let Ok(folder) = std::env::var("CORNEA_PICTURES") else { return };
        let mut b = format!("P6\n{} {}\n255\n", self.stage.screen.w, self.stage.screen.h).into_bytes();
        self.pixels.iter().for_each(|c| b.extend_from_slice(&[(c >> 16) as u8, (c >> 8) as u8, *c as u8]));
        std::fs::write(format!("{folder}/{name}.ppm"), b).unwrap();
    }
}

#[test]
fn a_window_shows_exactly_the_pixels_of_its_program() {
    let mut r = Room::new();
    let id = r.open(300, 200, "Colours");
    r.wait(300);
    let (b, r_) = (r.body(id), 13);
    assert_eq!((b.w, b.h), (300, 200));
    for y in 0..b.h {
        for x in 0..b.w {
            let near = (x < r_ || x >= b.w - r_) && y >= b.h - r_;
            let edge = x == 0 || x == b.w - 1 || y == b.h - 1;
            if !near && !edge && !r.stage.pointed.holds(b.x + x, b.y + y) {
                assert_eq!(r.at(b.x + x, b.y + y), colour(id, (y * 300 + x) as usize), "{x},{y}");
            }
        }
    }
    let sky = look::sky(W, H, 0);
    let outer = r.stage.outer(r.stage.frame(0));
    for (i, (&now, &sky)) in r.pixels.iter().zip(&sky.pixels).enumerate() {
        let (x, y) = (i as i32 % W, i as i32 / W);
        assert!(outer.holds(x, y) || now == sky, "{x},{y} is not the sky");
    }
    r.save("one");
}

#[test]
fn a_dragged_window_follows_the_pointer_and_leaves_nothing_behind() {
    let mut r = Room::new();
    let (a, b) = (r.open(300, 200, "Below"), r.open(260, 160, "Above"));
    r.wait(300);
    let was = r.body(b);
    r.drag((was.x + 60, was.y - 20), (was.x + 160, was.y + 60));
    r.wait(50);
    assert_eq!(r.body(b), was.moved(100, 80));
    r.check_whole("after a drag");
    let below = r.body(a);
    r.to(below.x + 5, below.y + 5);
    r.click();
    assert_eq!(r.stage.front, Some(a));
    let told = r.told(a);
    assert!(told.contains(&Tell::Point { how: Point::Down, button: 1, held: 0, clicks: 1, x: 5, y: 5 }) && told.contains(&Tell::Front(true)));
    assert!(r.told(b).contains(&Tell::Front(false)));
    r.check_whole("after a click");
    r.save("two");
}

#[test]
fn dragging_to_the_edges_fills_the_screen_or_half_of_it() {
    let mut r = Room::new();
    let id = r.open(300, 200, "Snap");
    r.wait(300);
    let free = r.body(id);
    let hold = (free.x + 60, free.y - 20);
    for (to, want) in [((480, 0), Area::new(0, 38, W, H - 38)), ((0, 300), Area::new(8, 46, 468, 546)), ((W - 1, 300), Area::new(484, 46, 468, 546))] {
        let b = r.body(id);
        let from = if b == free { hold } else { (b.x + 60, b.y - 20) };
        r.drag(from, to);
        r.wait(100);
        r.check_whole("while filling");
        r.wait(300);
        assert_eq!(r.body(id), want);
        assert_eq!(r.programs[&id].size, (want.w, want.h));
        r.check_whole("after filling");
    }
    r.key(code::LEFT_STAR, true, 0);
    r.key(code::DOWN, true, 0);
    r.key(code::DOWN, false, 0);
    r.key(code::LEFT_STAR, false, 0);
    r.wait(300);
    assert_eq!((r.body(id).w, r.body(id).h), (300, 200));
    let b = r.body(id);
    r.to(b.x + 40, b.y - 20);
    r.click();
    r.click();
    r.wait(300);
    assert_eq!(r.body(id), Area::new(0, 38, W, H - 38));
}

#[test]
fn edges_and_corners_size_a_window_within_its_limits() {
    let mut r = Room::new();
    let id = r.open(300, 200, "Sizes");
    r.wait(300);
    let b = r.body(id);
    r.drag((b.right() + 2, b.bottom() + 2), (b.right() + 52, b.bottom() + 32));
    r.wait(50);
    assert_eq!(r.body(id), Area::new(b.x, b.y, 350, 230));
    r.drag((b.x - 3, b.y + 100), (b.x + 600, b.y + 100));
    r.wait(50);
    assert_eq!(r.body(id), Area::new(b.x + 350 - 140, b.y, 140, 230));
    assert_eq!(r.programs[&id].size, (140, 230));
    r.stage.say(id, Say::Limits { least: (200, 100), most: (200, 100) }, &mut |_, _| {});
    assert!(!matches!(r.stage.hit(b.x + 210 - 3, b.y + 100), Some((_, Part::Edge(_)))));
    let (f, body) = (r.stage.frame(0), r.body(id));
    assert_eq!(r.stage.knobs(0), [Knob::Close]);
    let whole = r.stage.knob_area(f, 1);
    assert_eq!(r.stage.hit(whole.x + 5, whole.y + 5).unwrap().1, Part::Bar);
    r.to(f.x + 30, f.y + 10);
    r.click();
    r.click();
    r.wait(300);
    assert_eq!(r.body(id), body);
    r.check_whole("after sizing");
}

#[test]
fn a_slow_program_is_told_one_size_at_a_time_and_the_last_one_at_the_end() {
    let mut r = Room::new();
    let id = r.open(300, 200, "Slow");
    r.wait(300);
    r.programs.get_mut(&id).unwrap().lazy = true;
    r.told(id);
    let b = r.body(id);
    r.drag((b.right() + 2, b.y + 50), (b.right() + 90, b.y + 50));
    let sizes = |t: &[Tell]| t.iter().filter(|t| matches!(t, Tell::Size { .. })).count();
    assert_eq!(sizes(&r.told(id)), 1);
    r.check_whole("while the program is behind");
    r.answer(id);
    r.hear();
    assert_eq!(sizes(&r.told(id)), 1);
    r.answer(id);
    r.hear();
    assert_eq!(r.programs[&id].size.0, 388);
    assert_eq!(sizes(&r.told(id)), 0);
}

#[test]
fn keys_go_to_the_front_window_and_always_come_up_again() {
    let mut r = Room::new();
    let (a, b) = (r.open(200, 100, "A"), r.open(200, 100, "B"));
    r.wait(300);
    r.key(0x04, true, 0);
    r.key(code::LEFT_ALT, true, HELD_ALT);
    r.key(code::TAB, true, HELD_ALT);
    r.wait(40);
    r.check_whole("with the list of windows");
    r.save("switch");
    assert_eq!(r.stage.front, Some(b));
    r.key(code::LEFT_ALT, false, 0);
    assert_eq!(r.stage.front, Some(a));
    r.key(0x04, false, 0);
    r.key(0x05, true, 0);
    r.key(0x05, false, 0);
    let keys = |t: Vec<Tell>| -> Vec<(u16, How)> { t.into_iter().filter_map(|t| if let Tell::Key(k) = t { Some((k.code, k.how)) } else { None }).collect() };
    let first = keys(r.told(b));
    assert_eq!(first.iter().filter(|k| k.0 == 0x04).copied().collect::<Vec<_>>(), [(0x04, How::Down), (0x04, How::Up)]);
    assert!(first.iter().all(|k| k.0 != code::TAB));
    assert_eq!(keys(r.told(a)), [(0x05, How::Down), (0x05, How::Up)]);
    r.wait(100);
    r.check_whole("after the list of windows");
}

#[test]
fn closing_asks_first_and_insists_later() {
    let mut r = Room::new();
    let id = r.open(300, 200, "Stubborn");
    r.wait(300);
    let k = r.stage.knob_area(r.stage.frame(0), 0);
    r.to(k.x + 5, k.y + 5);
    r.wait(20);
    r.save("knob");
    r.click();
    assert!(r.told(id).contains(&Tell::Close));
    r.click();
    assert!(!r.told(id).contains(&Tell::Close) && r.programs.contains_key(&id));
    r.wait(1200);
    r.click();
    assert!(!r.programs.contains_key(&id));
    r.wait(300);
    assert!(r.stage.is_empty());
    r.check_whole("after closing");
}

#[test]
fn windows_come_back_to_their_places_after_cornea_starts_again() {
    let mut r = Room::new();
    let ids: Vec<Id> = (0..4).map(|i| r.open(200 + 20 * i, 150, "Back")).collect();
    r.wait(300);
    let b = r.body(ids[1]);
    r.drag((b.x + 40, b.y - 20), (b.x - 100, b.y + 60));
    let b = r.body(ids[2]);
    r.drag((b.x + 40, b.y - 20), (0, 200));
    r.wait(400);
    let order: Vec<Id> = r.stage.windows.iter().map(|w| w.id).collect();
    let before: Vec<Area> = order.iter().map(|&id| r.body(id)).collect();
    let front = r.stage.front.unwrap();
    for turned in 0..ids.len() {
        let mut again = Room::new();
        let mut map = BTreeMap::new();
        for id in ids.iter().cycle().skip(turned).take(ids.len()) {
            map.insert(*id, again.open_at(9, 9, "Back", r.programs[id].seat, false));
            again.wait(20);
        }
        again.wait(400);
        assert_eq!(again.stage.windows.iter().map(|w| w.id).collect::<Vec<_>>(), order.iter().map(|id| map[id]).collect::<Vec<_>>());
        assert_eq!(order.iter().map(|id| again.body(map[id])).collect::<Vec<_>>(), before);
        assert_eq!(again.stage.front, Some(map[&front]));
        let new = again.open(200, 100, "New");
        again.wait(400);
        assert_eq!(again.stage.windows.last().map(|w| w.id), Some(new));
        assert!(again.stage.windows.iter().rev().skip(1).all(|w| w.turn < again.stage.windows.last().unwrap().turn));
    }
}

#[test]
fn made_up_seats_do_not_upset_the_order() {
    let mut r = Room::new();
    let first = r.open(200, 100, "First");
    r.wait(50);
    let own = r.programs[&first].seat;
    for _ in 0..3000 {
        let mut seat = own;
        seat[12..16].copy_from_slice(&(r.stage.turn + (1 << 20)).to_le_bytes());
        let id = r.open_at(200, 100, "Forged", seat, true);
        r.quit(id);
    }
    assert!(r.stage.turn > 1 << 31);
    let (a, b) = (r.open(200, 100, "A"), r.open(200, 100, "B"));
    r.wait(400);
    assert_eq!(r.stage.windows.iter().map(|w| w.id).collect::<Vec<_>>(), [first, a, b]);
    assert!(r.stage.windows.is_sorted_by_key(|w| w.turn) && r.stage.turn < 1 << 31);
}

#[test]
fn a_window_that_leaves_the_list_of_windows_makes_room_for_the_next() {
    let mut r = Room::new();
    let ids: Vec<Id> = (0..3).map(|_| r.open(200, 100, "Listed")).collect();
    r.wait(300);
    r.stage.turn_to(-1);
    assert_eq!(r.stage.switch.as_ref().map(|s| s.list[s.at]), Some(ids[0]));
    r.quit(ids[0]);
    r.stage.end_switch(true);
    r.wait(300);
    assert_eq!(r.stage.front, Some(ids[1]));
}

#[test]
fn a_window_that_is_leaving_says_nothing_more() {
    let mut r = Room::new();
    let id = r.open(300, 200, "Leaving");
    r.wait(300);
    r.quit(id);
    r.wait(30);
    assert!(r.stage.windows[0].leaving);
    let mut asked = 0;
    r.stage.say(id, Say::Title("Back".into()), &mut |_, _| ());
    r.stage.say(id, Say::Done { turn: 9, areas: vec![] }, &mut |_, _| asked += 1);
    assert_eq!((asked, r.stage.windows[0].title.as_str()), (0, "Leaving"));
    assert!(r.stage.out.is_empty());
}

#[test]
fn the_front_window_can_hand_its_place_to_one_that_knows_the_word() {
    let mut r = Room::new();
    let (dialog, page, other) = (r.open(200, 150, "Dialog"), r.open(400, 300, "Page"), r.open(300, 200, "Other"));
    r.wait(300);
    r.stage.bring(page);
    let say = |r: &mut Room, id, what| r.stage.say(id, what, &mut |_, _| {});
    say(&mut r, dialog, Say::Take { word: 7 });
    assert_eq!(r.stage.front, Some(page), "nobody comes to the front unasked");
    say(&mut r, other, Say::Give { word: 7 });
    assert_eq!(r.stage.front, Some(page), "only the window in front can give its place away");
    say(&mut r, page, Say::Give { word: 8 });
    assert_eq!(r.stage.front, Some(page), "and only to the one that knows the word");
    say(&mut r, page, Say::Give { word: 7 });
    assert_eq!(r.stage.front, Some(dialog), "the words may come in this order");
    r.stage.bring(page);
    say(&mut r, page, Say::Give { word: 9 });
    say(&mut r, dialog, Say::Take { word: 9 });
    assert_eq!(r.stage.front, Some(dialog), "or in the other");
    r.stage.bring(page);
    say(&mut r, page, Say::Give { word: 5 });
    r.stage.bring(other);
    say(&mut r, dialog, Say::Take { word: 5 });
    assert_eq!(r.stage.front, Some(other), "a gift ends when the user picks another window");
    r.wait(400);
    r.check_whole("after handing the front around");
}

#[test]
fn limits_that_contradict_each_other_leave_a_window_that_can_be_used() {
    let mut r = Room::new();
    let id = r.open(400, 300, "Odd");
    r.wait(300);
    let f = r.stage.frame(0);
    assert!(r.stage.part(0, f.right() + 2, f.y + 150).is_some());
    r.stage.say(id, Say::Limits { least: (500, 350), most: (200, 100) }, &mut |_, _| ());
    assert!(r.stage.part(0, f.right() + 2, f.y + 150).is_none(), "a window that can have only one size has no edge to pull");
    r.wait(400);
    r.check_whole("after contradicting limits");
}

#[test]
fn a_new_window_comes_to_the_front_although_others_were_used_meanwhile() {
    let mut r = Room::new();
    let (a, b) = (r.open(300, 200, "A"), r.open(300, 200, "B"));
    r.wait(300);
    let slow = r.open_at(300, 200, "Slow", [0; 16], true);
    r.wait(100);
    r.stage.bring(a);
    r.stage.bring(b);
    assert_eq!(r.stage.front, Some(b));
    r.answer(slow);
    r.wait(400);
    assert_eq!(r.stage.front, Some(slow));
    assert_eq!(r.stage.windows.last().map(|w| w.id), Some(slow));
    r.check_whole("after a slow program");
}

#[test]
fn a_window_whose_picture_comes_after_that_of_its_dialog_stays_below_it() {
    let mut r = Room::new();
    let page = r.open_at(400, 300, "Page", [0; 16], true);
    let dialog = r.open(200, 150, "Dialog");
    r.wait(100);
    assert_eq!(r.stage.front, Some(dialog));
    r.answer(page);
    r.wait(400);
    assert_eq!(r.stage.front, Some(dialog));
    assert_eq!(r.stage.windows.iter().map(|w| (w.id, w.shown)).collect::<Vec<_>>(), [(page, true), (dialog, true)]);
    r.stage.bring(page);
    assert_eq!(r.stage.front, Some(page), "it can be brought to the front all the same");
    r.check_whole("after a late first picture");
}

#[test]
fn there_is_an_end_to_windows() {
    let mut r = Room::new();
    let ids: Vec<Id> = (0..MOST_WINDOWS).map(|_| r.open_at(100, 100, "Many", [0; 16], true)).collect();
    let ask = Ask { w: 9, h: 9, title: "One more".into(), name: "test".into(), seat: [0; 16] };
    assert_eq!(r.stage.open(&ask), None);
    r.quit(ids[0]);
    assert!(r.stage.open(&ask).is_some());
}

#[test]
fn time_does_not_go_back() {
    let mut r = Room::new();
    r.open(400, 300, "Timely");
    r.wait(100);
    r.stage.step(r.at - 90 * MS);
    assert_eq!(r.stage.now, r.at);
    r.wait(300);
    r.check_whole("after a step back");
}

#[test]
fn a_wheel_turn_arrives_whole_and_smoothly() {
    let mut r = Room::new();
    let id = r.open(300, 200, "Roll");
    r.wait(300);
    let b = r.body(id);
    r.to(b.x + 50, b.y + 50);
    r.told(id);
    r.sense(Kind::Wheel, 0, -240, 0);
    r.wait(400);
    let rolls: Vec<i16> = r.told(id).iter().filter_map(|t| if let Tell::Roll { y, .. } = t { Some(*y) } else { None }).collect();
    assert_eq!(rolls.iter().map(|&y| y as i32).sum::<i32>(), 120);
    assert!(rolls.len() >= 4 && !r.stage.moving());
}

#[test]
fn another_scale_keeps_every_window_reachable() {
    let mut r = Room::new();
    let id = r.open(300, 200, "Scale");
    r.wait(300);
    r.key(code::LEFT_STAR, true, 0);
    for _ in 0..8 {
        r.key(code::PLUS, true, 0);
        r.key(code::PLUS, false, 0);
        r.wait(20);
        r.check_whole("at another scale");
    }
    assert_eq!(r.stage.look.scale, 250);
    r.save("large");
    assert!(r.stage.frame(0).meets(r.stage.screen) && r.programs[&id].size.0 >= 700);
    r.key(code::ZERO, true, 0);
    assert_eq!(r.stage.look.scale, 100);
    r.wait(50);
    r.check_whole("back at the first scale");
}

#[test]
fn a_window_in_sight_stays_in_sight_when_everything_grows() {
    let mut s = shelled();
    let (near, off) = (s.r.open(220, 140, "Near the corner"), s.r.open(200, 120, "Half outside"));
    let room = s.r.stage.room();
    let put = |s: &mut Shelled, id: Id, a: Area| {
        let i = s.r.stage.find(id).unwrap();
        (s.r.stage.windows[i].free, s.r.stage.windows[i].body) = (a, a);
    };
    put(&mut s, near, Area::new(room.w - 222, room.h - 142, 220, 140));
    put(&mut s, off, Area::new(room.w - 90, 60, 200, 120));
    s.r.wait(300);
    for scale in [125, 150, 100, 200, 100] {
        let home = s.home;
        s.r.stage.say(home, Say::Order(Order::Taste(Taste { scale, ..Taste::default() })), &mut |_, _| unreachable!());
        s.r.wait(60);
        s.r.check_whole("with everything larger");
        let (room, bar) = (s.r.stage.room(), s.r.stage.look.bar);
        let (a, b) = (s.r.body(near), s.r.body(off));
        assert!(a.x >= 0 && a.y >= bar && a.right() <= room.w && a.bottom() <= room.h, "{a:?} in {room:?} at {scale}");
        assert!(b.right() > room.w && b.x < room.w, "{b:?} at {scale}");
    }
}

#[test]
fn a_screen_of_another_size_keeps_every_window() {
    let mut r = Room::new();
    let (a, b, c) = (r.open(300, 200, "A"), r.open(200, 120, "B"), r.open(200, 120, "C"));
    r.wait(300);
    let i = r.stage.find(c).unwrap();
    r.stage.set_fill(i, Fill::Whole);
    let i = r.stage.find(b).unwrap();
    r.stage.windows[i].free = Area::new(W - 210, H - 130, 200, 120);
    r.stage.windows[i].body = r.stage.windows[i].free;
    r.wait(300);
    for (w, h, scale) in [(1808, 1100, 100), (2560, 1440, 150), (400, 300, 100), (3840, 2160, 200), (W, H, 100)] {
        r.resize(w, h);
        assert_eq!(r.stage.scale(), scale);
        r.wait(60);
        r.check_whole("on another screen");
        let bar = r.stage.look.bar;
        assert_eq!(r.body(c), Area::new(0, bar, w, h - bar));
        for id in [a, b] {
            let at = r.body(id);
            assert!(at.right() > 40 && at.x < w - 40 && at.y >= bar && at.y < h, "{at:?} on {w}x{h}");
        }
        assert_eq!(r.programs[&c].size, (w, h - bar));
    }
}

#[test]
fn taste_changes_the_sky_the_size_and_the_pointer() {
    let mut s = shelled();
    let order = |s: &mut Shelled, t: Taste| {
        let id = s.home;
        s.r.stage.say(id, Say::Order(Order::Taste(t)), &mut |_, _| unreachable!());
        s.r.hear();
        s.r.draw();
        s.r.check_whole("after a change of taste");
    };
    let sky = s.r.stage.sky.pixels.clone();
    order(&mut s, Taste { sky: 1, ..Taste::default() });
    assert_ne!(sky, s.r.stage.sky.pixels);
    order(&mut s, Taste { scale: 150, ..Taste::default() });
    assert_eq!((s.r.stage.scale(), &sky == &s.r.stage.sky.pixels), (150, true));
    order(&mut s, Taste::default());
    assert_eq!(s.r.stage.scale(), 100);
    let far = |s: &mut Shelled, speed: u8| {
        order(s, Taste { speed, ..Taste::default() });
        s.r.to(100, 100);
        s.r.sense(Kind::Move, 0, 40, 0);
        s.r.stage.spot().0
    };
    assert!(far(&mut s, 1) < far(&mut s, 5) && far(&mut s, 5) < far(&mut s, 9));
}

#[test]
fn whatever_happens_the_screen_equals_one_drawn_afresh() {
    let hands: Vec<_> = (1..=SEEDS).map(|seed| std::thread::spawn(move || random_use(0x5EED_1234_5678_9ABDu64.wrapping_mul(seed)))).collect();
    hands.into_iter().for_each(|h| h.join().unwrap());
}

const SEEDS: u64 = 6;

fn random_use(seed: u64) {
    let mut s = seed;
    let mut roll = |below: i32| {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        ((s >> 8) % below as u64) as i32
    };
    for round in 0..4 {
        let mut r = Room::new();
        for step in 0..200 {
            let ids: Vec<Id> = r.programs.keys().copied().collect();
            let some = ids.get(roll(ids.len().max(1) as i32) as usize).copied();
            match roll(if round % 2 == 0 { 28 } else { 34 }) {
                0..=1 if ids.len() < 7 => drop(r.open_at(roll(700) as u16 + 1, roll(500) as u16 + 1, "Any window", [roll(3) as u8; 16], roll(4) == 0)),
                2 if roll(3) == 0 => some.into_iter().for_each(|id| r.quit(id)),
                3..=9 => r.to(roll(W), roll(H)),
                10..=12 => r.sense(Kind::Button, 1 + roll(3) as u16, 1, 0),
                13..=15 => r.sense(Kind::Button, 1 + roll(3) as u16, 0, 0),
                16 => {
                    if let Some(id) = some {
                        let b = r.body(id);
                        if b.x > 0 && b.y > 30 && b.x + 50 < W && b.y < H {
                            r.drag((b.x + 40, b.y - 15), (roll(W), roll(H)));
                        }
                    }
                }
                17 => r.sense(Kind::Wheel, 0, (roll(5) - 2) * 120, (roll(3) - 1) * 120),
                18..=20 => {
                    let codes = [code::TAB, code::LEFT, code::RIGHT, code::UP, code::DOWN, code::F4, code::W, code::PLUS, code::MINUS, code::ZERO, code::ESCAPE, 0x04, code::LEFT_ALT, code::LEFT_STAR];
                    let c = codes[roll(codes.len() as i32) as usize];
                    r.key(c, roll(2) == 0, roll(8) as u8);
                }
                21 => some.into_iter().for_each(|id| r.answer(id)),
                22 => {
                    if let Some(id) = some {
                        let (w, h) = r.programs[&id].size;
                        let a = Area::new(roll(w.max(1)), roll(h.max(1)), roll(200), roll(100));
                        r.stage.say(id, Say::Done { turn: 1, areas: vec![a] }, &mut |_, row| row.fill(solid(step * 77)));
                        r.stage.say(id, Say::Title(format!("Title {step}")), &mut |_, _| {});
                        r.stage.say(id, Say::Give { word: roll(3) as u64 }, &mut |_, _| {});
                        r.stage.say(ids[roll(ids.len() as i32) as usize], Say::Take { word: roll(3) as u64 }, &mut |_, _| {});
                        r.stage.say(id, Say::Shape([Shape::Hand, Shape::Text, Shape::None][roll(3) as usize]), &mut |_, _| {});
                    }
                }
                23 if roll(3) == 0 => r.resize(400 + roll(500), 300 + roll(400)),
                23 => r.sense(Kind::Lost, 0, 0, 0),
                26..28 => {
                    if let Some(id) = some.filter(|_| ids.len() < 9) {
                        let from = Area::new(roll(400) - 50, roll(300) - 50, roll(100), roll(40));
                        if let Some(leaf) = r.stage.open_leaf(id, &Leaf { from, side: [Side::Below, Side::Beside][roll(2) as usize], w: 1 + roll(300) as u16, h: 1 + roll(900) as u16 }) {
                            r.programs.insert(leaf, Program { lazy: roll(4) == 0, ..Program::default() });
                        }
                    }
                }
                28.. => {
                    if let Some(id) = some {
                        let other = ids[roll(ids.len() as i32) as usize];
                        let role = [Role::Home, Role::Strip, Role::Note, Role::Card, Role::Panel][roll(5) as usize];
                        let o = match roll(9) {
                            8 => Order::Taste(Taste { scale: [0, 100, 125, 200][roll(4) as usize], sky: roll(5) as u8, speed: 1 + roll(9) as u8, turned: roll(2) == 0 }),
                            0 => Order::Role(role),
                            1 | 2 => Order::Bring(other),
                            3 => Order::Hide(other),
                            4 => Order::Fill { id: other, how: roll(5) as u8 },
                            5 => Order::Space(roll(5) as u8),
                            6 => Order::Send { id: other, space: roll(5) as u8 },
                            _ => Order::Overview,
                        };
                        r.stage.say(id, Say::Order(o), &mut |_, _| unreachable!());
                    }
                }
                _ => r.wait(roll(120) as u64),
            }
            r.hear();
            r.draw();
            r.check_leaves();
            if step % 8 == 0 {
                r.check_whole(&format!("seed {seed:x} round {round} step {step}"));
            }
        }
        let mut down = BTreeMap::new();
        r.sense(Kind::Lost, 0, 0, 0);
        for (id, p) in &r.programs {
            let mut inside = false;
            for t in &p.told {
                match t {
                    Tell::Key(k) if k.how == How::Down => assert!(down.insert((*id, k.code), ()).is_none() || k.code == 0, "a key went down twice"),
                    Tell::Key(k) if k.how == How::Up => assert!(down.remove(&(*id, k.code)).is_some(), "a key came up that was not down"),
                    Tell::Point { how: Point::In, .. } => assert!(!core::mem::replace(&mut inside, true)),
                    Tell::Point { how: Point::Out, .. } => assert!(core::mem::replace(&mut inside, false)),
                    Tell::Point { .. } => assert!(inside, "the pointer moved in a window it never entered"),
                    _ => {}
                }
            }
        }
        assert!(down.is_empty(), "{down:?}");
    }
}

#[test]
fn a_new_window_comes_to_the_front_even_when_its_program_is_slow() {
    let mut r = Room::new();
    let (a, b) = (r.open_at(200, 100, "A", [0; 16], true), r.open_at(200, 100, "B", [0; 16], true));
    r.answer(a);
    r.wait(50);
    assert_eq!(r.stage.front, Some(a));
    r.answer(b);
    r.wait(50);
    assert_eq!(r.stage.front, Some(b));
    assert_eq!(r.stage.windows.last().map(|w| w.id), Some(b));
}

#[test]
fn a_leaf_opens_where_there_is_room_and_follows_its_window() {
    let mut r = Room::new();
    let a = r.open(400, 300, "A");
    r.wait(300);
    let b = r.body(a);
    let bar = Area::new(10, 0, 60, 20);
    let menu = r.leaf(a, bar, Side::Below, 200, 150);
    assert_eq!(r.body(menu), Area::new(b.x + 10, b.y + 20, 200, 150));
    let more = r.leaf(menu, Area::new(0, 40, 200, 20), Side::Beside, 180, 90);
    assert_eq!(r.body(more), Area::new(b.x + 210, b.y + 60, 180, 90));
    r.wait(300);
    assert_eq!((r.stage.front, r.stage.windows.iter().map(|w| w.id).collect::<Vec<_>>()), (Some(a), vec![a, menu, more]));
    r.check_whole("two leaves");
    r.drag((b.x + 200, b.y - 15), (b.x + 140, b.y + 25));
    assert_eq!((r.body(menu).x - r.body(a).x, r.body(more).y - r.body(a).y), (10, 60));
    r.check_whole("leaves that moved");
    r.quit(more);
    r.quit(menu);
    let (b, tall) = (r.body(a), r.body(a).h);
    let low = r.leaf(a, Area::new(0, tall - 20, 100, 20), Side::Below, 100, 250);
    assert_eq!((r.body(low).bottom(), r.body(low).h), (b.bottom() - 20, 250));
    let long = r.leaf(a, Area::new(0, tall - 20, 100, 20), Side::Below, 100, 5000);
    assert_eq!((r.body(long).y, r.body(long).bottom()), (0, b.bottom() - 20));
    let wide = r.leaf(a, Area::new(b.w - 10, 0, 10, 20), Side::Beside, 700, 100);
    assert!(r.body(wide).right() <= W && r.body(wide).x >= 0, "{:?}", r.body(wide));
    r.check_whole("leaves that turned round");
}

#[test]
fn a_press_elsewhere_asks_leaves_to_go() {
    let mut r = Room::new();
    let (other, a) = (r.open(200, 100, "Other"), r.open(400, 300, "A"));
    r.wait(300);
    let b = r.body(a);
    let menu = r.leaf(a, Area::new(10, 0, 60, 20), Side::Below, 200, 150);
    let more = r.leaf(menu, Area::new(0, 40, 200, 20), Side::Beside, 100, 90);
    r.wait(300);
    let asked = |r: &mut Room, x: i32, y: i32| {
        r.told(menu);
        r.told(more);
        r.to(x, y);
        r.click();
        (r.told(menu).contains(&Tell::Close), r.told(more).contains(&Tell::Close))
    };
    assert_eq!(asked(&mut r, b.x + 230, b.y + 70), (false, false));
    assert_eq!(asked(&mut r, b.x + 100, b.y + 100), (false, false));
    assert_eq!(asked(&mut r, b.x + 300, b.y + 250), (false, false));
    assert_eq!(r.stage.front, Some(a));
    assert_eq!(asked(&mut r, b.x + 200, b.y - 15), (true, true));
    assert_eq!(asked(&mut r, 2, H - 2), (true, true));
    assert_eq!((r.stage.is_front(more), r.stage.is_front(other)), (true, false));
    r.key(0x04, true, 0);
    r.key(0x04, false, 0);
    assert!(r.told(a).iter().any(|t| matches!(t, Tell::Key(_))) && !r.told(menu).iter().any(|t| matches!(t, Tell::Key(_))));
    r.quit(a);
    r.wait(300);
    assert_eq!((r.programs.len(), r.stage.windows.len()), (1, 1));
    r.check_whole("a window that took its leaves along");
}

#[test]
fn leaves_are_no_windows_to_the_shell() {
    let Shelled { mut r, home, strip } = shelled();
    let a = r.open(300, 200, "A");
    let b = r.open(300, 200, "B");
    r.wait(300);
    news(&mut r, home);
    let menu = r.leaf(a, Area::NONE, Side::Below, 100, 50);
    let start = r.leaf(strip, Area::new(5, 0, 30, STRIP), Side::Below, 200, 300);
    r.wait(300);
    assert!(news(&mut r, home).is_empty());
    assert_eq!((r.body(start).bottom(), r.body(b).h), (H - STRIP, 200));
    order(&mut r, home, Order::Hide(a));
    r.wait(300);
    assert!(r.stage.windows[r.stage.find(menu).unwrap()].away);
    order(&mut r, home, Order::Bring(a));
    r.wait(300);
    assert!(!r.stage.windows[r.stage.find(menu).unwrap()].away);
    let order_of = |r: &Room| r.stage.windows.iter().map(|w| w.id).collect::<Vec<_>>();
    assert_eq!(order_of(&r), [home, b, a, menu, strip, start]);
    order(&mut r, home, Order::Role(Role::Card));
    r.stage.say(menu, Say::Order(Order::Role(Role::Card)), &mut |_, _| {});
    assert!(r.stage.windows[r.stage.find(menu).unwrap()].tie.is_some());
    r.check_whole("leaves and a shell");
}

struct Shelled {
    r: Room,
    home: Id,
    strip: Id,
}

const STRIP: i32 = 40;

fn shelled() -> Shelled {
    let mut r = Room::new();
    let (home, strip) = (r.open(300, 200, "home"), r.open(300, STRIP as u16, "strip"));
    order(&mut r, home, Order::Role(Role::Home));
    order(&mut r, strip, Order::Role(Role::Strip));
    r.wait(300);
    Shelled { r, home, strip }
}

fn order(r: &mut Room, from: Id, o: Order) {
    r.stage.say(from, Say::Order(o), &mut |_, _| unreachable!());
    r.hear();
}

fn news(r: &mut Room, id: Id) -> Vec<News> {
    r.told(id).into_iter().filter_map(|t| if let Tell::News(n) = t { Some(n) } else { None }).collect()
}

#[test]
fn a_shell_lies_under_the_windows_and_its_strip_keeps_its_place() {
    let Shelled { mut r, home, strip } = shelled();
    assert_eq!((r.body(home), r.body(strip)), (Area::new(0, 0, W, H), Area::new(0, H - STRIP, W, STRIP)));
    let a = r.open(400, 2000, "tall");
    r.wait(300);
    assert!(r.body(a).bottom() <= H - STRIP, "{:?}", r.body(a));
    order(&mut r, home, Order::Fill { id: a, how: 1 });
    r.wait(300);
    assert_eq!(r.body(a).bottom(), H - STRIP);
    r.to(W / 2, H / 2);
    r.click();
    assert_eq!(r.stage.front, Some(a));
    r.to(W / 2, H - 5);
    r.told(strip);
    r.click();
    assert!(r.told(strip).iter().any(|t| matches!(t, Tell::Point { how: Point::Down, .. })));
    for i in 0..20 {
        let b = r.open(400, 300, "more");
        r.wait(20);
        let at = r.body(b);
        assert!(at.x >= 0 && at.right() <= W && at.bottom() <= H - STRIP, "window {i} at {at:?}");
    }
    r.check_whole("many windows over a strip");
}

#[test]
fn windows_hide_come_back_and_live_in_spaces() {
    let Shelled { mut r, home, strip: _ } = shelled();
    let (a, b) = (r.open(300, 200, "A"), r.open(300, 200, "B"));
    r.wait(300);
    news(&mut r, home);
    order(&mut r, home, Order::Hide(b));
    r.wait(300);
    assert_eq!(r.stage.front, Some(a));
    assert!(news(&mut r, home).iter().any(|n| matches!(n, News::Window { id, state, .. } if *id == b && state & HIDDEN != 0)));
    order(&mut r, home, Order::Bring(b));
    r.wait(300);
    assert_eq!(r.stage.front, Some(b));
    order(&mut r, home, Order::Send { id: b, space: 2 });
    r.wait(300);
    assert_eq!((r.stage.here, r.stage.front), (0, Some(a)));
    order(&mut r, home, Order::Space(2));
    r.wait(300);
    assert_eq!((r.stage.here, r.stage.front), (2, Some(b)));
    order(&mut r, home, Order::Bring(a));
    r.wait(300);
    assert_eq!((r.stage.here, r.stage.front), (0, Some(a)));
    order(&mut r, home, Order::Space(9));
    assert_eq!(r.stage.here, 0);
    r.quit(b);
    assert!(news(&mut r, home).contains(&News::Gone(b)));
    r.check_whole("spaces");
}

#[test]
fn the_star_key_calls_the_shell_only_when_it_is_pressed_alone() {
    let Shelled { mut r, home, .. } = shelled();
    let a = r.open(300, 200, "A");
    r.wait(300);
    news(&mut r, home);
    r.key(code::LEFT_STAR, true, 0);
    r.key(code::LEFT_STAR, false, 0);
    assert_eq!(news(&mut r, home), [News::Star]);
    r.key(code::LEFT_STAR, true, 0);
    r.key(code::ONE + 1, true, 0);
    r.key(code::ONE + 1, false, 0);
    r.key(code::LEFT_STAR, false, 0);
    assert_eq!((news(&mut r, home).contains(&News::Star), r.stage.here), (false, 1));
    r.key(code::SPACE, true, HELD_ALT);
    assert!(news(&mut r, home).contains(&News::Star));
    assert!(!r.told(a).iter().any(|t| matches!(t, Tell::Key(k) if k.code == code::SPACE)));
}

#[test]
fn the_overview_stays_until_something_is_chosen() {
    let Shelled { mut r, home, .. } = shelled();
    let (a, b) = (r.open(300, 200, "A"), r.open(300, 200, "B"));
    r.wait(300);
    order(&mut r, home, Order::Overview);
    r.wait(500);
    assert!(r.stage.switch.is_some());
    r.key(code::RIGHT, true, 0);
    r.key(code::RIGHT, false, 0);
    r.key(code::ENTER, true, 0);
    r.key(code::ENTER, false, 0);
    r.wait(300);
    assert_eq!((r.stage.switch.is_none(), r.stage.front), (true, Some(a)));
    order(&mut r, home, Order::Overview);
    r.key(code::ESCAPE, true, 0);
    r.key(code::ESCAPE, false, 0);
    assert_eq!((r.stage.switch.is_none(), r.stage.front), (true, Some(a)));
    order(&mut r, home, Order::Close(b));
    assert!(r.told(b).contains(&Tell::Close));
    order(&mut r, home, Order::Close(home));
    assert!(!r.told(home).contains(&Tell::Close));
    r.check_whole("overview");
}
