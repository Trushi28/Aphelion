use crate::page::{Page, Promise, Pull};
use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;

pub const FIRST_REST: u64 = 1_000;
pub const FALLS_ALLOWED: u32 = 5;
pub const CALM: u64 = 60_000;
pub const PATIENCE: u64 = 30_000;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Phase {
    New,
    Waxing,
    Full,
    Eclipsed,
    Fallen,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Act {
    Start(usize),
    Stop(usize),
    Note(usize, String),
}

pub trait World {
    fn changed(&self, moon: usize, page: &str) -> Option<u64>;
    fn says(&self, moon: usize, page: &str, text: &str) -> bool;
}

#[derive(Debug)]
pub struct Moon {
    pub name: String,
    pub page: Page,
    pub phase: Phase,
    pub why: String,
    alive: bool,
    finished: bool,
    started: u64,
    started_wall: u64,
    falls: u32,
    rest_until: u64,
    asked: bool,
    resting: bool,
    sound: bool,
    last_rise: Option<u64>,
    seen_change: Option<u64>,
}

#[derive(Debug, Default)]
pub struct Sky {
    pub moons: Vec<Moon>,
}

fn holds(promise: &Promise, at: usize, life: Option<u64>, now_wall: u64, world: &dyn World) -> bool {
    match promise {
        Promise::Running => life.is_some(),
        Promise::Exists(p) => world.changed(at, p).is_some(),
        Promise::Fresh(p, age) => world.changed(at, p).is_some_and(|t| now_wall.saturating_sub(t) <= *age),
        Promise::Says(p, text) => life.is_some_and(|since| world.changed(at, p).is_some_and(|t| t >= since)) && world.says(at, p, text),
    }
}

fn broken(promise: &Promise) -> String {
    match promise {
        Promise::Running => "it stopped running".into(),
        Promise::Exists(p) => format!("there is no page {p}"),
        Promise::Fresh(p, age) => format!("{p} is older than {} seconds", age / 1000),
        Promise::Says(p, text) => format!("{p} does not say \"{text}\""),
    }
}

impl Moon {
    fn turn(&mut self, at: usize, phase: Phase, why: String, acts: &mut Vec<Act>) {
        if self.phase != phase || self.why != why {
            let said = if why.is_empty() { format!("{phase:?}") } else { format!("{phase:?}: {why}") };
            acts.push(Act::Note(at, said));
            self.phase = phase;
            self.why = why;
        }
    }

    fn pulled(&mut self, at: usize, now: u64, kept: bool, world: &dyn World) -> bool {
        if core::mem::take(&mut self.asked) {
            return true;
        }
        match &self.page.pull {
            Pull::Always => !kept,
            Pull::Asked => false,
            Pull::Every(gap) => self.last_rise.is_none_or(|t| now - t >= *gap),
            Pull::Changes(p) => {
                let seen = world.changed(at, p);
                let news = seen.is_some() && seen != self.seen_change;
                self.seen_change = seen;
                news
            }
        }
    }
}

impl Sky {
    pub fn put(&mut self, name: &str, page: Page) -> usize {
        let moon = Moon {
            name: name.to_string(),
            page,
            phase: Phase::New,
            why: String::new(),
            alive: false,
            finished: false,
            started: 0,
            started_wall: 0,
            falls: 0,
            rest_until: 0,
            asked: false,
            resting: false,
            sound: true,
            last_rise: None,
            seen_change: None,
        };
        self.moons.push(moon);
        self.moons.len() - 1
    }

    pub fn put_broken(&mut self, name: &str, why: &str) -> usize {
        let page = Page { about: String::new(), run: Vec::new(), promise: Promise::Running, pull: Pull::Asked, needs: Vec::new() };
        let at = self.put(name, page);
        let m = &mut self.moons[at];
        m.phase = Phase::Fallen;
        m.why = why.to_string();
        m.sound = false;
        at
    }

    pub fn alive(&self, at: usize) -> bool {
        self.moons[at].alive
    }

    pub fn rest(&mut self, at: usize) -> Vec<Act> {
        let mut acts = Vec::new();
        let m = &mut self.moons[at];
        if m.sound {
            m.resting = true;
            m.turn(at, Phase::New, "resting until you wake it".into(), &mut acts);
            if m.alive {
                acts.push(Act::Stop(at));
            }
        }
        acts
    }

    pub fn ask(&mut self, at: usize) {
        let m = &mut self.moons[at];
        if !m.sound {
            return;
        }
        m.resting = false;
        m.asked = true;
        m.falls = 0;
        m.rest_until = 0;
        if m.phase == Phase::Fallen {
            m.phase = Phase::New;
            m.why.clear();
        }
    }

    pub fn ended(&mut self, at: usize, now: u64, well: bool, how: &str) -> Vec<Act> {
        let mut acts = Vec::new();
        let m = &mut self.moons[at];
        m.alive = false;
        if m.resting {
            return acts;
        }
        if now - m.started >= CALM {
            m.falls = 0;
        }
        if well && !m.page.promise.needs_life() {
            m.finished = true;
            return acts;
        }
        m.fall(at, now, how, &mut acts);
        acts
    }

    pub fn step(&mut self, now: u64, now_wall: u64, world: &dyn World) -> Vec<Act> {
        let mut acts = Vec::new();
        for at in 0..self.moons.len() {
            let missing = self.moons[at].page.needs.iter().find(|n| !self.moons.iter().any(|m| m.name == **n && m.phase == Phase::Full)).cloned();
            let m = &mut self.moons[at];
            if m.phase == Phase::Fallen || m.resting {
                continue;
            }
            let kept = holds(&m.page.promise, at, m.alive.then_some(m.started_wall), now_wall, world);
            if m.alive {
                match (missing, kept) {
                    (Some(n), _) => m.turn(at, Phase::Eclipsed, format!("it needs {n}"), &mut acts),
                    (None, true) => m.turn(at, Phase::Full, String::new(), &mut acts),
                    (None, false) if now - m.started < PATIENCE => m.turn(at, Phase::Waxing, String::new(), &mut acts),
                    (None, false) => {
                        let why = broken(&m.page.promise);
                        m.turn(at, Phase::Eclipsed, why, &mut acts);
                        if m.page.pull == Pull::Always {
                            acts.push(Act::Stop(at));
                        }
                    }
                }
                continue;
            }
            if core::mem::take(&mut m.finished) {
                if kept {
                    m.falls = 0;
                } else {
                    let how = format!("it ended well, but {}", broken(&m.page.promise));
                    m.fall(at, now, &how, &mut acts);
                    continue;
                }
            }
            if now < m.rest_until {
                continue;
            }
            if let Some(n) = missing {
                m.turn(at, Phase::Eclipsed, format!("it needs {n}"), &mut acts);
                continue;
            }
            if m.pulled(at, now, kept, world) {
                m.alive = true;
                m.started = now;
                m.started_wall = now_wall;
                m.last_rise = Some(now);
                m.turn(at, Phase::Waxing, String::new(), &mut acts);
                acts.push(Act::Start(at));
            } else if kept {
                m.falls = 0;
                m.turn(at, Phase::Full, String::new(), &mut acts);
            } else {
                let why = if m.last_rise.is_some() { broken(&m.page.promise) } else { String::new() };
                m.turn(at, if why.is_empty() { Phase::New } else { Phase::Eclipsed }, why, &mut acts);
            }
        }
        acts
    }
}

impl Moon {
    fn fall(&mut self, at: usize, now: u64, how: &str, acts: &mut Vec<Act>) {
        self.falls += 1;
        self.asked = self.falls < FALLS_ALLOWED;
        if !self.asked {
            self.turn(at, Phase::Fallen, format!("{how}, {} times in a row; ask for it to try again", self.falls), acts);
            return;
        }
        let rest = FIRST_REST << (self.falls - 1);
        self.rest_until = now + rest;
        self.turn(at, Phase::New, format!("{how}; trying again in {} s", rest / 1000), acts);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::page::{MAX_BYTES, MAX_WORDS, read};
    use std::cell::RefCell;
    use std::collections::BTreeMap;

    #[derive(Default)]
    struct Pages(RefCell<BTreeMap<String, (u64, String)>>);

    impl Pages {
        fn write(&self, name: &str, at: u64, text: &str) {
            self.0.borrow_mut().insert(name.into(), (at, text.into()));
        }
    }

    impl World for Pages {
        fn changed(&self, _: usize, page: &str) -> Option<u64> {
            self.0.borrow().get(page).map(|p| p.0)
        }
        fn says(&self, _: usize, page: &str, text: &str) -> bool {
            self.0.borrow().get(page).is_some_and(|p| p.1.contains(text))
        }
    }

    fn starts(acts: &[Act]) -> usize {
        acts.iter().filter(|a| matches!(a, Act::Start(_))).count()
    }

    fn sky(pages: &[(&str, &str)]) -> Sky {
        let mut s = Sky::default();
        for (name, text) in pages {
            s.put(name, read(text).unwrap());
        }
        s
    }

    #[test]
    fn a_running_moon_is_full_and_rises_again_after_a_fall() {
        let (mut s, w) = (sky(&[("a", "runs a.apx")]), Pages::default());
        assert_eq!(starts(&s.step(0, 0, &w)), 1);
        assert_eq!(starts(&s.step(100, 0, &w)), 0);
        assert_eq!(s.moons[0].phase, Phase::Full);
        s.ended(0, 200, false, "it ended with status 3");
        assert_eq!((s.moons[0].phase, s.moons[0].why.as_str()), (Phase::New, "it ended with status 3; trying again in 1 s"));
        assert_eq!(starts(&s.step(1199, 0, &w)), 0);
        assert_eq!(starts(&s.step(1200, 0, &w)), 1);
    }

    #[test]
    fn it_gives_up_after_five_quick_falls_and_tries_again_when_asked() {
        let (mut s, w) = (sky(&[("a", "runs a.apx")]), Pages::default());
        let (mut rises, mut times) = (0, Vec::new());
        for now in (0..600_000).step_by(100) {
            if starts(&s.step(now, 0, &w)) == 1 {
                rises += 1;
                times.push(now);
                s.ended(0, now, false, "it broke");
            }
        }
        assert_eq!((rises, times), (5, vec![0, 1000, 3000, 7000, 15000]));
        assert_eq!(s.moons[0].phase, Phase::Fallen);
        assert!(s.moons[0].why.starts_with("it broke, 5 times in a row"));
        s.ask(0);
        assert_eq!(starts(&s.step(700_000, 0, &w)), 1);
    }

    #[test]
    fn a_long_calm_run_forgives_earlier_falls() {
        let (mut s, w) = (sky(&[("a", "runs a.apx")]), Pages::default());
        let mut now = 0;
        for _ in 0..20 {
            while starts(&s.step(now, 0, &w)) == 0 {
                now += 100;
            }
            now += CALM;
            s.ended(0, now, false, "it broke");
        }
        assert_ne!(s.moons[0].phase, Phase::Fallen);
    }

    #[test]
    fn a_job_that_ends_well_without_keeping_its_promise_falls() {
        let (mut s, w) = (sky(&[("a", "runs a.apx\nkeeps page x exists")]), Pages::default());
        let mut rises = 0;
        for now in (0..600_000).step_by(100) {
            if starts(&s.step(now, 0, &w)) == 1 {
                rises += 1;
                s.ended(0, now, true, "it ended with status 0");
            }
        }
        assert_eq!((rises, s.moons[0].phase), (5, Phase::Fallen));
        assert!(s.moons[0].why.starts_with("it ended well, but there is no page x"));
    }

    #[test]
    fn a_page_is_kept_fresh_without_running_all_the_time() {
        let (mut s, w) = (sky(&[("a", "runs a.apx\nkeeps page x newer than 10 minutes")]), Pages::default());
        let mut rises = 0;
        for now in (0..3_600_000).step_by(1000) {
            if starts(&s.step(now, now, &w)) == 1 {
                rises += 1;
                w.write("x", now, "");
                s.ended(0, now, true, "");
            }
        }
        assert_eq!((rises, s.moons[0].phase), (6, Phase::Full));
    }

    #[test]
    fn a_moon_waits_for_what_it_needs_and_says_so() {
        let (mut s, w) = (sky(&[("a", "runs a.apx\nneeds b"), ("b", "runs b.apx\nkeeps page b.txt says ready")]), Pages::default());
        assert_eq!(s.step(0, 0, &w).iter().filter(|a| matches!(a, Act::Start(1))).count(), 1);
        assert_eq!((s.moons[0].phase, s.moons[0].why.as_str()), (Phase::Eclipsed, "it needs b"));
        w.write("b.txt", 5, "now ready");
        let acts = [s.step(10, 0, &w), s.step(20, 0, &w)].concat();
        assert!(acts.contains(&Act::Start(0)));
        s.step(30, 0, &w);
        assert_eq!(s.moons[0].phase, Phase::Full);
        w.write("b.txt", 6, "gone");
        s.step(40, 0, &w);
        s.step(50, 0, &w);
        assert_eq!((s.moons[0].phase, s.moons[0].why.as_str()), (Phase::Eclipsed, "it needs b"));
    }

    #[test]
    fn a_word_from_an_earlier_life_does_not_count() {
        let (mut s, w) = (sky(&[("a", "runs a.apx\nkeeps page x says ready")]), Pages::default());
        w.write("x", 900, "ready");
        assert_eq!(starts(&s.step(0, 1000, &w)), 1);
        s.step(10, 1010, &w);
        assert_eq!(s.moons[0].phase, Phase::Waxing);
        w.write("x", 1020, "ready");
        s.step(30, 1030, &w);
        assert_eq!(s.moons[0].phase, Phase::Full);
        s.ended(0, 40, true, "it ended");
        assert_eq!((s.moons[0].phase, s.moons[0].why.as_str()), (Phase::New, "it ended; trying again in 1 s"));
        assert_eq!(starts(&s.step(1040, 2040, &w)), 1);
        s.step(1050, 2050, &w);
        assert_eq!(s.moons[0].phase, Phase::Waxing);
    }

    #[test]
    fn a_result_outlives_the_program_that_made_it() {
        let (mut s, w) = (sky(&[("a", "runs a.apx\nkeeps page x exists")]), Pages::default());
        w.write("x", 1, "");
        for now in 0..100 {
            assert_eq!(starts(&s.step(now * 1000, 0, &w)), 0);
        }
        assert_eq!(s.moons[0].phase, Phase::Full);
    }

    #[test]
    fn alive_is_not_enough_when_the_promise_is_broken() {
        let (mut s, w) = (sky(&[("a", "runs a.apx\nkeeps page x exists")]), Pages::default());
        s.step(0, 0, &w);
        assert!(s.step(PATIENCE - 1, 0, &w).is_empty());
        let acts = s.step(PATIENCE, 0, &w);
        assert!(acts.contains(&Act::Stop(0)) && s.moons[0].phase == Phase::Eclipsed);
    }

    #[test]
    fn a_resting_moon_stays_down_until_it_is_woken() {
        let (mut s, w) = (sky(&[("a", "runs a.apx")]), Pages::default());
        s.step(0, 0, &w);
        assert!(s.rest(0).contains(&Act::Stop(0)));
        assert!(s.ended(0, 10, false, "it was stopped").is_empty());
        for now in (100..900_000).step_by(1000) {
            assert!(s.step(now, 0, &w).is_empty());
        }
        assert_eq!((s.moons[0].phase, s.moons[0].why.as_str()), (Phase::New, "resting until you wake it"));
        s.ask(0);
        assert_eq!(starts(&s.step(900_000, 0, &w)), 1);
    }

    #[test]
    fn waking_starts_the_count_of_falls_anew() {
        let (mut s, w) = (sky(&[("a", "runs a.apx")]), Pages::default());
        let mut now = 0;
        for _ in 0..FALLS_ALLOWED - 1 {
            assert_eq!(starts(&s.step(now, 0, &w)), 1);
            s.ended(0, now, false, "it ended");
            now += FIRST_REST << FALLS_ALLOWED;
        }
        s.ask(0);
        assert_eq!(starts(&s.step(now, 0, &w)), 1);
        s.ended(0, now, false, "it ended");
        assert_eq!((s.moons[0].phase, s.moons[0].why.as_str()), (Phase::New, "it ended; trying again in 1 s"));
        s.ask(0);
        assert_eq!(starts(&s.step(now, 0, &w)), 1);
    }

    #[test]
    fn a_page_that_cannot_be_read_stays_fallen_with_its_reason() {
        let (mut s, w) = (Sky::default(), Pages::default());
        s.put_broken("a", "line 1: nonsense");
        s.ask(0);
        assert!(s.rest(0).is_empty() && s.step(0, 0, &w).is_empty());
        assert_eq!((s.moons[0].phase, s.moons[0].why.as_str()), (Phase::Fallen, "line 1: nonsense"));
    }

    #[test]
    fn the_other_ways_to_rise() {
        let text = "runs a.apx\nkeeps page x exists\nrises ";
        let w = Pages::default();
        w.write("x", 1, "");
        let mut asked = sky(&[("a", &format!("{text}asked"))]);
        assert_eq!(starts(&asked.step(0, 0, &w)), 0);
        asked.ask(0);
        assert_eq!(starts(&asked.step(1, 0, &w)), 1);
        let mut every = sky(&[("a", &format!("{text}every 2 hours"))]);
        let mut rises = 0;
        for now in (0..86_400_000).step_by(10_000) {
            rises += starts(&every.step(now, 0, &w));
            every.ended(0, now, true, "");
        }
        assert_eq!(rises, 12);
        let mut changes = sky(&[("a", &format!("{text}page y changes"))]);
        assert_eq!(starts(&changes.step(0, 0, &w)), 0);
        w.write("y", 7, "");
        assert_eq!(starts(&changes.step(1, 0, &w)), 1);
        changes.ended(0, 2, true, "");
        assert_eq!(starts(&changes.step(3, 0, &w)), 0);
        w.write("y", 8, "");
        assert_eq!(starts(&changes.step(4, 0, &w)), 1);
    }

    #[test]
    fn pages_that_make_no_sense_are_explained() {
        for (text, part) in [
            ("", "does not say what it runs"),
            ("runs", "line 1: \"runs\" needs a program"),
            ("runs a\nruns b", "line 2: \"runs\" is said twice"),
            ("runs ../a", "cannot be the name"),
            ("runs \"a", "never closed"),
            ("runs a\nrestart always", "\"restart\" is not known"),
            ("runs a\nkeeps page x newer than 0 minutes", "longer than nothing"),
            ("runs a\nkeeps page x newer than 99999999999999999999 days", "not a whole number"),
            ("runs a\nkeeps page x newer than 18446744073709551615 days", "longer than a year"),
            ("runs a\nkeeps page x newer than 213503982335 days", "longer than a year"),
            ("runs a/b", "cannot be the name"),
            ("runs disk:a", "cannot be the name"),
            ("runs .desk", "cannot be the name"),
            ("runs a\nkeeps page x says \"\"", "a promise is one of"),
            ("runs a\nkeeps page x newer than 3 fortnights", "is not a time"),
            ("runs a\nrises asked", "can only rise"),
            ("runs a\nkeeps page x says ready\nrises every 2 hours", "can only rise"),
        ] {
            let e = read(text).unwrap_err();
            assert!(e.contains(part), "{text:?} gave {e:?}");
        }
        let words = |n: usize| format!("runs{}", " a".repeat(n));
        assert_eq!(read(&words(MAX_WORDS)).unwrap().run.len(), MAX_WORDS);
        assert!(read(&words(MAX_WORDS + 1)).unwrap_err().contains("more than 32 words"));
        let long = |n: usize| format!("runs a\nabout {}", "x".repeat(n - 13));
        assert_eq!(long(MAX_BYTES).len(), MAX_BYTES);
        assert!(read(&long(MAX_BYTES)).is_ok());
        assert!(read(&long(MAX_BYTES + 1)).unwrap_err().contains("longer than 4096 bytes"));
        assert_eq!(read("runs \"my tool\" \"two words\"").unwrap().run, ["my tool", "two words"]);
    }

    #[test]
    fn random_worlds_never_start_twice_and_random_pages_never_panic() {
        let mut state = 0x2545F4914F6CDD1Du64;
        let mut next = |below: u64| {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            state % below
        };
        let bits = ["runs ", "a.apx ", "keeps ", "page ", "x ", "exists", "newer than ", "3 ", "minutes", "rises ", "asked", "every ", "\n", "\"", "needs ", "b", "\u{20b9}", " "];
        for _ in 0..100_000 {
            let text: String = (0..next(16)).map(|_| bits[next(bits.len() as u64) as usize]).collect();
            let _ = read(&text);
        }
        for _ in 0..300 {
            let mut s = sky(&[("a", "runs a\nneeds b"), ("b", "runs b\nkeeps page x exists"), ("c", "runs c\nkeeps page x newer than 5 seconds\nrises every 9 seconds"), ("d", "runs d\nkeeps page y exists\nrises page x changes\nneeds b")]);
            let w = Pages::default();
            let (mut now, mut alive) = (0, [false; 4]);
            for _ in 0..400 {
                now += next(4000);
                match next(6) {
                    0 => w.write("x", now, ""),
                    1 => drop(w.0.borrow_mut().remove("x")),
                    2 => w.write("y", now, ""),
                    3 => {
                        let at = next(4) as usize;
                        if core::mem::take(&mut alive[at]) {
                            s.ended(at, now, next(2) == 0, "it broke");
                        }
                    }
                    4 if next(8) == 0 => s.ask(next(4) as usize),
                    _ => {}
                }
                for act in s.step(now, now, &w) {
                    match act {
                        Act::Start(at) => assert!(!core::mem::replace(&mut alive[at], true)),
                        Act::Stop(at) => assert!(alive[at]),
                        Act::Note(at, said) => assert!(at < 4 && !said.is_empty()),
                    }
                }
                for (m, up) in s.moons.iter().zip(alive) {
                    assert!(m.phase != Phase::Fallen || !up);
                }
            }
        }
    }
}
