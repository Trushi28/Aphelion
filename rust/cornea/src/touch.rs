use alloc::vec::Vec;
use canvas::path::root;
use canvas::talk::Step;

const MM: f32 = 100.0;
const MS: u64 = 1_000_000;
const TAP: u64 = 250 * MS;
const AGAIN: u64 = 180 * MS;
const STILL: f32 = 0.7 * MM;
const PINCHED: f32 = 2.0 * MM;
const SWIPED: f32 = 3.0 * MM;
const JITTER: f32 = 0.05 * MM;
const MOST: usize = 10;

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Act {
    Move { x: f32, y: f32 },
    Press(u8),
    Release(u8),
    Roll { x: f32, y: f32 },
    Rolled,
    Pinch { step: Step, scale: f32 },
    Swipe { step: Step, x: f32, y: f32 },
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Finger {
    pub id: u8,
    pub x: f32,
    pub y: f32,
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum Mode {
    Idle,
    Undecided,
    Point,
    Roll,
    Pinch { wide: f32 },
    Swipe { from: (f32, f32) },
    Spent,
}

pub struct Touch {
    mode: Mode,
    now: Vec<Finger>,
    begun: Vec<Finger>,
    since: u64,
    last: u64,
    most: usize,
    moved: bool,
    tapped: Option<u64>,
    dragging: bool,
    button: Option<u8>,
    swiped: (f32, f32),
}

impl Default for Touch {
    fn default() -> Touch {
        Touch { mode: Mode::Idle, now: Vec::new(), begun: Vec::new(), since: 0, last: 0, most: 0, moved: false, tapped: None, dragging: false, button: None, swiped: (0.0, 0.0) }
    }
}

fn middle(f: &[Finger]) -> (f32, f32) {
    let n = f.len().max(1) as f32;
    (f.iter().map(|f| f.x).sum::<f32>() / n, f.iter().map(|f| f.y).sum::<f32>() / n)
}

fn long(x: f32, y: f32) -> f32 {
    root(x * x + y * y)
}

fn spread(f: &[Finger]) -> f32 {
    let c = middle(f);
    f.iter().map(|f| long(f.x - c.0, f.y - c.1)).sum::<f32>() * 2.0 / f.len().max(1) as f32
}

fn furthest(from: &[Finger], to: &[Finger]) -> (f32, f32) {
    let mut best = (0.0, 0.0);
    for f in to {
        if let Some(o) = from.iter().find(|o| o.id == f.id) {
            let d = (f.x - o.x, f.y - o.y);
            if long(d.0, d.1) > long(best.0, best.1) {
                best = d;
            }
        }
    }
    best
}

impl Touch {
    pub fn waits_until(&self) -> Option<u64> {
        self.tapped.map(|at| at + AGAIN)
    }

    pub fn tick(&mut self, at: u64, out: &mut Vec<Act>) {
        if self.tapped.is_some_and(|t| at >= t + AGAIN) {
            self.tapped = None;
            out.push(Act::Release(1));
        }
    }

    pub fn press(&mut self, down: bool, out: &mut Vec<Act>) {
        if down && self.button.is_none() {
            self.let_go_of_tap(out);
            let which = self.now.len().clamp(1, 3) as u8;
            self.finish(out);
            self.mode = Mode::Point;
            self.moved = true;
            self.button = Some(which);
            out.push(Act::Press(which));
        } else if !down {
            if let Some(which) = self.button.take() {
                out.push(Act::Release(which));
            }
        }
    }

    fn let_go_of_tap(&mut self, out: &mut Vec<Act>) {
        if self.tapped.take().is_some() || core::mem::take(&mut self.dragging) {
            out.push(Act::Release(1));
        }
    }

    fn finish(&mut self, out: &mut Vec<Act>) {
        match self.mode {
            Mode::Roll => out.push(Act::Rolled),
            Mode::Pinch { .. } => out.push(Act::Pinch { step: Step::End, scale: 1.0 }),
            Mode::Swipe { .. } => out.push(Act::Swipe { step: Step::End, x: self.swiped.0, y: self.swiped.1 }),
            _ => {}
        }
    }

    pub fn feel(&mut self, at: u64, fingers: &[Finger], out: &mut Vec<Act>) {
        self.tick(at, out);
        let fingers = &fingers[..fingers.len().min(MOST)];
        let before = core::mem::replace(&mut self.now, fingers.to_vec());
        let same = before.len() == fingers.len() && fingers.iter().all(|f| before.iter().any(|b| b.id == f.id));
        let spent = at.saturating_sub(self.last);
        self.last = at;
        if fingers.is_empty() {
            if !before.is_empty() {
                self.lift(at, out);
            }
            return;
        }
        if before.is_empty() {
            self.since = at;
            self.most = 0;
            self.moved = false;
            self.mode = Mode::Idle;
            if fingers.len() == 1 && self.tapped.take().is_some() {
                self.dragging = true;
            } else {
                self.let_go_of_tap(out);
            }
        }
        if !same {
            self.change(before.len(), out);
            return;
        }
        self.go_on(&before, spent, out);
    }

    fn change(&mut self, before: usize, out: &mut Vec<Act>) {
        let n = self.now.len();
        self.most = self.most.max(n);
        self.begun = self.now.clone();
        if self.button.is_some() {
            return;
        }
        if n > before && !matches!(self.mode, Mode::Spent) {
            self.finish(out);
            if n > 1 && core::mem::take(&mut self.dragging) {
                out.push(Act::Release(1));
                self.moved = true;
            }
            self.mode = Mode::Undecided;
        } else if !matches!(self.mode, Mode::Undecided) {
            self.finish(out);
            self.mode = Mode::Spent;
        }
    }

    fn go_on(&mut self, before: &[Finger], spent: u64, out: &mut Vec<Act>) {
        let (was, is) = (middle(before), middle(&self.now));
        let step = (is.0 - was.0, is.1 - was.1);
        let start = middle(&self.begun);
        let far = (is.0 - start.0, is.1 - start.1);
        if self.mode == Mode::Undecided {
            self.decide(far, out);
            if self.mode == Mode::Point && !self.moved {
                self.moved = true;
                self.point(far, spent, out);
                return;
            }
        }
        match self.mode {
            Mode::Point => self.point(if self.button.is_some() { furthest(before, &self.now) } else { step }, spent, out),
            Mode::Roll if step != (0.0, 0.0) => out.push(Act::Roll { x: -step.0 / MM, y: -step.1 / MM }),
            Mode::Pinch { wide } => out.push(Act::Pinch { step: Step::Go, scale: (spread(&self.now) / wide).clamp(0.05, 20.0) }),
            Mode::Swipe { from } => {
                self.swiped = ((is.0 - from.0) / MM, (is.1 - from.1) / MM);
                out.push(Act::Swipe { step: Step::Go, x: self.swiped.0, y: self.swiped.1 });
            }
            _ => {}
        }
    }

    fn decide(&mut self, far: (f32, f32), out: &mut Vec<Act>) {
        let gone = long(far.0, far.1);
        match self.now.len() {
            1 if gone > STILL || (self.moved && gone > JITTER) || self.dragging && gone > STILL => self.mode = Mode::Point,
            2 => {
                let (was, is) = (spread(&self.begun), spread(&self.now));
                if (is - was).abs() > PINCHED && (is - was).abs() > 1.5 * gone {
                    self.moved = true;
                    self.mode = Mode::Pinch { wide: was.max(MM) };
                    out.push(Act::Pinch { step: Step::Begin, scale: 1.0 });
                } else if gone > STILL {
                    self.moved = true;
                    self.mode = Mode::Roll;
                }
            }
            3.. if gone > SWIPED => {
                self.moved = true;
                self.swiped = (0.0, 0.0);
                self.mode = Mode::Swipe { from: middle(&self.begun) };
                out.push(Act::Swipe { step: Step::Begin, x: 0.0, y: 0.0 });
            }
            _ => {}
        }
    }

    fn point(&mut self, step: (f32, f32), spent: u64, out: &mut Vec<Act>) {
        let gone = long(step.0, step.1);
        if gone < JITTER / 5.0 {
            return;
        }
        let seconds = spent.clamp(2 * MS, 40 * MS) as f32 / 1.0e9;
        let speed = gone / MM / seconds;
        let gain = 7.0 + 17.0 * ((speed - 25.0) / 200.0).clamp(0.0, 1.0);
        out.push(Act::Move { x: step.0 / MM * gain, y: step.1 / MM * gain });
    }

    fn lift(&mut self, at: u64, out: &mut Vec<Act>) {
        let quick = !self.moved && at.saturating_sub(self.since) < TAP && self.button.is_none();
        self.finish(out);
        self.mode = Mode::Idle;
        let dragged = core::mem::take(&mut self.dragging);
        if dragged {
            out.push(Act::Release(1));
        }
        if !quick {
            return;
        }
        match self.most {
            1 => {
                out.push(Act::Press(1));
                if dragged {
                    out.push(Act::Release(1));
                } else {
                    self.tapped = Some(at);
                }
            }
            n @ 2..=3 => out.extend([Act::Press(n as u8), Act::Release(n as u8)]),
            _ => {}
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    struct Hand {
        touch: Touch,
        at: u64,
        out: Vec<Act>,
    }

    impl Hand {
        fn new() -> Hand {
            Hand { touch: Touch::default(), at: 1_000_000_000, out: Vec::new() }
        }

        fn at(&mut self, places: &[(f32, f32)]) -> &mut Hand {
            self.at += 8 * MS;
            let f: Vec<Finger> = places.iter().enumerate().map(|(i, p)| Finger { id: i as u8, x: p.0 * MM, y: p.1 * MM }).collect();
            self.touch.feel(self.at, &f, &mut self.out);
            self
        }

        fn rest(&mut self, ms: u64) -> &mut Hand {
            self.at += ms * MS;
            self.touch.tick(self.at, &mut self.out);
            self
        }

        fn slide(&mut self, from: &[(f32, f32)], by: &[(f32, f32)], steps: i32) -> &mut Hand {
            for i in 0..=steps {
                let part = i as f32 / steps as f32;
                let places: Vec<(f32, f32)> = from.iter().zip(by).map(|(f, b)| (f.0 + b.0 * part, f.1 + b.1 * part)).collect();
                self.at(&places);
            }
            self
        }

        fn take(&mut self) -> Vec<Act> {
            core::mem::take(&mut self.out)
        }
    }

    fn buttons(acts: &[Act]) -> Vec<Act> {
        acts.iter().copied().filter(|a| matches!(a, Act::Press(_) | Act::Release(_))).collect()
    }

    #[test]
    fn taps_with_one_two_and_three_fingers_are_three_buttons() {
        let mut h = Hand::new();
        assert_eq!(h.at(&[(10.0, 10.0)]).at(&[(10.1, 10.0)]).at(&[]).take(), [Act::Press(1)]);
        assert_eq!(h.rest(200).take(), [Act::Release(1)]);
        assert_eq!(h.at(&[(10.0, 10.0)]).at(&[(10.0, 10.0), (30.0, 10.0)]).at(&[(10.0, 10.0)]).at(&[]).take(), [Act::Press(2), Act::Release(2)]);
        assert_eq!(h.at(&[(10.0, 10.0), (20.0, 10.0), (30.0, 10.0)]).at(&[]).take(), [Act::Press(3), Act::Release(3)]);
        assert_eq!(h.at(&[(10.0, 10.0)]).rest(400).at(&[]).rest(400).take(), []);
    }

    #[test]
    fn two_quick_taps_are_two_clicks_and_a_tap_held_drags() {
        let mut h = Hand::new();
        h.at(&[(10.0, 10.0)]).at(&[]).at(&[(10.0, 10.0)]).at(&[]);
        assert_eq!(buttons(&h.rest(300).take()), [Act::Press(1), Act::Release(1), Act::Press(1), Act::Release(1)]);
        h.at(&[(10.0, 10.0)]).at(&[]).slide(&[(10.0, 10.0)], &[(20.0, 0.0)], 10);
        let acts = h.take();
        assert!(acts[0] == Act::Press(1) && acts[1..].iter().all(|a| matches!(a, Act::Move { x, .. } if *x > 0.0)) && acts.len() > 5);
        assert_eq!(buttons(&h.at(&[]).rest(300).take()), [Act::Release(1)]);
    }

    #[test]
    fn one_finger_points_faster_when_it_moves_faster() {
        let far = |steps| {
            let mut h = Hand::new();
            let acts = h.slide(&[(10.0, 10.0)], &[(30.0, 0.0)], steps).at(&[]).rest(300).take();
            assert!(buttons(&acts).is_empty());
            acts.iter().map(|a| if let Act::Move { x, .. } = a { *x } else { 0.0 }).sum::<f32>()
        };
        let (slow, fast) = (far(300), far(12));
        assert!((190.0..230.0).contains(&slow) && fast > 2.5 * slow, "{slow} {fast}");
    }

    #[test]
    fn two_fingers_roll_and_leave_the_pointer_alone() {
        let mut h = Hand::new();
        let acts = h.slide(&[(10.0, 30.0), (30.0, 30.0)], &[(0.0, -20.0), (0.0, -20.0)], 20).at(&[(10.0, 10.0)]).at(&[(14.0, 14.0)]).at(&[]).rest(300).take();
        let rolled: f32 = acts.iter().map(|a| if let Act::Roll { y, .. } = a { *y } else { 0.0 }).sum();
        assert!((18.0..=20.1).contains(&rolled), "{rolled}");
        assert_eq!(acts.iter().filter(|a| **a == Act::Rolled).count(), 1);
        assert!(acts.iter().all(|a| matches!(a, Act::Roll { .. } | Act::Rolled)));
    }

    #[test]
    fn spreading_two_fingers_is_a_pinch() {
        let mut h = Hand::new();
        let acts = h.slide(&[(20.0, 20.0), (40.0, 20.0)], &[(-10.0, 0.0), (10.0, 0.0)], 20).at(&[]).take();
        assert_eq!(acts[0], Act::Pinch { step: Step::Begin, scale: 1.0 });
        assert!(matches!(acts[acts.len() - 2], Act::Pinch { step: Step::Go, scale } if (scale - 2.0).abs() < 0.02));
        assert!(matches!(acts[acts.len() - 1], Act::Pinch { step: Step::End, .. }));
        assert!(acts.iter().all(|a| matches!(a, Act::Pinch { .. })));
    }

    #[test]
    fn three_fingers_swipe() {
        let mut h = Hand::new();
        let acts = h.slide(&[(10.0, 20.0), (25.0, 20.0), (40.0, 20.0)], &[(30.0, 1.0); 3], 15).at(&[]).take();
        assert_eq!(acts[0], Act::Swipe { step: Step::Begin, x: 0.0, y: 0.0 });
        assert!(matches!(acts[acts.len() - 1], Act::Swipe { step: Step::End, x, .. } if x > 26.0));
        assert!(acts.iter().all(|a| matches!(a, Act::Swipe { .. })));
    }

    #[test]
    fn pressing_the_pad_with_two_fingers_is_the_right_button() {
        let mut h = Hand::new();
        h.at(&[(10.0, 10.0), (30.0, 10.0)]);
        h.touch.press(true, &mut h.out);
        h.touch.press(false, &mut h.out);
        assert_eq!(buttons(&h.at(&[]).rest(300).take()), [Act::Press(2), Act::Release(2)]);
        h.at(&[(10.0, 10.0)]);
        h.touch.press(true, &mut h.out);
        h.at(&[(10.0, 10.0), (30.0, 10.0)]).at(&[(10.0, 10.0), (36.0, 10.0)]);
        h.touch.press(false, &mut h.out);
        let acts = h.at(&[]).rest(300).take();
        assert!(matches!(acts[..], [Act::Press(1), Act::Move { x, .. }, Act::Release(1)] if x > 40.0), "{acts:?}");
    }

    #[test]
    fn random_hands_always_let_go_of_every_button() {
        let mut s = 99u64;
        let mut roll = |below: u64| {
            s ^= s << 13;
            s ^= s >> 7;
            s ^= s << 17;
            (s >> 9) % below
        };
        for _ in 0..3000 {
            let mut h = Hand::new();
            for _ in 0..roll(60) {
                match roll(8) {
                    0 => h.touch.press(true, &mut h.out),
                    1 => h.touch.press(false, &mut h.out),
                    2 => drop(h.rest(roll(400))),
                    3 => drop(h.at(&[])),
                    _ => {
                        let f: Vec<(f32, f32)> = (0..roll(6)).map(|_| (roll(90) as f32, roll(60) as f32)).collect();
                        h.at(&f);
                    }
                }
            }
            h.touch.press(false, &mut h.out);
            let acts = h.at(&[]).rest(500).take();
            let mut held = [0i32; 4];
            let (mut pinches, mut swipes) = (0, 0);
            for a in acts {
                match a {
                    Act::Press(b) => held[b as usize] += 1,
                    Act::Release(b) => held[b as usize] -= 1,
                    Act::Pinch { step: Step::Begin, .. } => pinches += 1,
                    Act::Pinch { step: Step::End, .. } => pinches -= 1,
                    Act::Swipe { step: Step::Begin, .. } => swipes += 1,
                    Act::Swipe { step: Step::End, .. } => swipes -= 1,
                    _ => {}
                }
                assert!(held.iter().all(|&n| (0..=1).contains(&n)) && (0..=1).contains(&pinches) && (0..=1).contains(&swipes));
            }
            assert!(held == [0; 4] && pinches == 0 && swipes == 0);
        }
    }
}
