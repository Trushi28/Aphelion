use crate::clock::Clock;
use crate::face::{EDGE, FAINT, GLOW, Hand, INK, LIGHT, MINT, NIGHT, PANEL, SOFT, STOP, hand};
use crate::habits::{Doing, Habits, Voice};
use crate::mind::LOUDEST;
use crate::panel::Knob;
use crate::rows::draw_row;
use crate::term::Term;
use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;
use canvas::paint::{paint, solid};
use canvas::shapes::Corners;
use canvas::shell::{SKIES, SPEEDS};
use canvas::{Area, Canvas, Face, Writer};

pub const LEAST: (u16, u16) = (640, 480);
const SIDE: i32 = 176;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
#[repr(u8)]
pub enum Part {
    #[default]
    Sound,
    Screen,
    Sky,
    Time,
    Network,
    Pointer,
    Keys,
    About,
}

pub const PARTS: [(Part, &str); 8] = [
    (Part::Sound, "Sound"),
    (Part::Screen, "Screen"),
    (Part::Sky, "Sky"),
    (Part::Time, "Time"),
    (Part::Network, "Network"),
    (Part::Pointer, "Pointer"),
    (Part::Keys, "Keys"),
    (Part::About, "This computer"),
];

pub const SIZES: [u16; 6] = [100, 125, 150, 175, 200, 250];
/// Cities and their minutes ahead of the middle of the world, in winter.
pub const CITIES: [(&str, i64); 15] = [
    ("Honolulu", -600), ("Los Angeles", -480), ("Denver", -420), ("Chicago", -360), ("New York", -300), ("São Paulo", -180), ("London", 0), ("Berlin", 60),
    ("Cairo", 120), ("Moscow", 180), ("Dubai", 240), ("Delhi", 330), ("Bangkok", 420), ("Shanghai", 480), ("Tokyo", 540),
];
/// What the kernel can tell about the computer, by the name it has there.
pub const PAGES: [(&str, &str); 4] = [("about", "About"), ("memory", "Memory"), ("storage", "Disks"), ("usb", "USB")];
/// The colours of each sky at its top, its foot and its brightest place.
const TONES: [[u32; 3]; SKIES.len()] = [[0x0B0E1A, 0x2A1B4A, 0xFF9E5E], [0x07121B, 0x0C2A2E, 0x5BE0A8], [0x1C1226, 0x4A2238, 0xFFC27A], [0x050A18, 0x0B1D3F, 0x6EA8FF], [0x10131C, 0x171B27, 0x232A3B]];
const KEYS: [(&str, &str); 10] = [
    ("Star", "asks what you want, from anywhere"),
    ("Star + Tab", "shows every window"),
    ("Star + arrows", "puts the window at a side, or whole"),
    ("Star + 1 to 4", "goes to another space"),
    ("Star + Q", "closes the window"),
    ("Alt + Tab", "goes to the next window"),
    ("Page keys, wheel", "move through a page or a list"),
    ("F4 in the Desk", "changes between keyboard and explorer"),
    ("Sound keys", "louder, softer, silent"),
    ("Esc", "leaves what you are in the middle of"),
];

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Press {
    Part(Part),
    Loud(u8),
    Speaker,
    Try,
    Music,
    Hold(usize),
    End(usize),
    Size(u16),
    Sky(u8),
    Twelve(bool),
    Zone(i64),
    Ahead(i64),
    Speed(u8),
    Turned(bool),
    Recall,
    Page(usize),
    Restart,
    Off,
}

#[derive(Default)]
pub struct Look {
    pub part: Part,
    pub habits: Habits,
    pub zone: i64,
    pub clock: Option<Clock>,
    pub loud: u8,
    pub speaks: bool,
    pub voices: Vec<Voice>,
    pub screen: (i32, i32),
    pub scale: u16,
    /// Which page of the kernel is open, and what it says.
    pub page: usize,
    pub told: Option<Term>,
    pub online: String,
    pub sure: Option<Press>,
    pub over: Option<Press>,
    /// Whether changes can be kept.
    pub keeps: bool,
}

pub fn press_at(hits: &[(Area, Press)], x: i32, y: i32) -> Option<Press> {
    let (a, p) = hits.iter().rev().find(|(a, _)| a.holds(x, y))?;
    let step = |most: i32| (((x - a.x) * most + a.w / 2) / a.w.max(1)).clamp(0, most);
    Some(match p {
        Press::Loud(_) => Press::Loud(step(LOUDEST as i32) as u8),
        Press::Speed(_) => Press::Speed(1 + step(SPEEDS as i32 - 1) as u8),
        p => *p,
    })
}

pub fn ahead(zone: i64) -> String {
    match zone {
        0 => String::from("the same as in London in winter"),
        z => format!("{}:{:02} {} London in winter", z.abs() / 60, z.abs() % 60, if z > 0 { "ahead of" } else { "behind" }),
    }
}

struct Page<'h, 'c, 'p, 'w, 'l> {
    h: &'h mut Hand<'c, 'p, 'w, 'l>,
    s: &'h Look,
    hits: Vec<(Area, Press)>,
    x: i32,
    y: i32,
    w: i32,
}

impl Page<'_, '_, '_, '_, '_> {
    fn title(&mut self, title: &str, words: &str) {
        self.h.text(self.x, self.y + self.h.by(24), Face::Strong, 20, title, solid(INK), self.w);
        self.y += self.h.by(38);
        if !words.is_empty() {
            self.words(words, SOFT);
        }
        self.y += self.h.by(14);
    }

    /// As many rows as it takes.
    fn words(&mut self, text: &str, c: u32) {
        let mut row = String::new();
        for word in text.split(' ').chain([""]) {
            let longer = if row.is_empty() { String::from(word) } else { format!("{row} {word}") };
            if word.is_empty() || self.h.wide(Face::Plain, 13, &longer) > self.w {
                self.y += self.h.by(19);
                self.h.text(self.x, self.y - self.h.by(5), Face::Plain, 13, &row, solid(c), self.w);
                row = String::from(word);
            } else {
                row = longer;
            }
        }
    }

    fn label(&mut self, text: &str) {
        self.y += self.h.by(32);
        self.h.text(self.x, self.y - self.h.by(6), Face::Strong, 13, text, solid(SOFT), self.w);
        self.y += self.h.by(4);
    }

    /// Buttons side by side, in as many rows as it takes. The chosen one is lit.
    fn choices<'t>(&mut self, all: impl Iterator<Item = (&'t str, Press, bool)>) {
        let (gap, high) = (self.h.by(8), self.h.by(34));
        let mut x = self.x;
        for (text, press, chosen) in all {
            let wide = self.h.wide(Face::Strong, 13, text) + self.h.by(28);
            if x > self.x && x + wide > self.x + self.w {
                x = self.x;
                self.y += high + gap;
            }
            let a = Area::new(x, self.y, wide, high);
            if chosen {
                self.h.on.round(a, Corners::all(self.h.size(9)), solid(LIGHT));
                let base = self.h.base(a, Face::Strong, 13);
                self.h.middle(a, base, Face::Strong, 13, text, solid(NIGHT));
            } else {
                let sure = self.s.sure == Some(press);
                self.h.button(a, if sure { "Again" } else { text }, self.s.over == Some(press) || sure, press == Press::Off || sure);
            }
            self.hits.push((a, press));
            x += wide + gap;
        }
        self.y += high + self.h.by(10);
    }

    fn slide(&mut self, part: f32, press: Press, ends: [&str; 2]) {
        let wide = self.w.min(self.h.by(360));
        let a = Area::new(self.x + self.h.by(8), self.y, wide - self.h.by(16), self.h.by(36));
        let lit = self.s.over.is_some_and(|o| core::mem::discriminant(&o) == core::mem::discriminant(&press));
        self.h.slider(a, part, lit, LIGHT);
        self.hits.push((a, press));
        self.y += self.h.by(48);
        let base = self.y - self.h.by(6);
        self.h.text(self.x, base, Face::Plain, 12, ends[0], solid(FAINT), wide);
        let long = self.h.wide(Face::Plain, 12, ends[1]);
        self.h.text(self.x + wide - long, base, Face::Plain, 12, ends[1], solid(FAINT), wide);
        self.y += self.h.by(8);
    }

    fn sound(&mut self) {
        let s = self.s;
        if !s.speaks {
            return self.title("Sound", "This computer has no sound that I know of. In QEMU, make run adds it.");
        }
        self.title("Sound", "");
        let y = self.y;
        let icon = Area::new(self.x, y, self.h.by(36), self.h.by(36));
        if s.over == Some(Press::Speaker) {
            self.h.on.round(icon, Corners::all(self.h.size(9)), paint(EDGE, 28));
        }
        self.h.speaker(icon.grown(-self.h.by(8)), s.loud == 0);
        self.hits.push((icon, Press::Speaker));
        let by = self.h.by(48);
        (self.x, self.w) = (self.x + by, self.w - by);
        self.slide(s.loud as f32 / LOUDEST as f32, Press::Loud(0), ["silent", "loud"]);
        (self.x, self.w) = (self.x - by, self.w + by);
        self.choices([("Play a sound", Press::Try, false), ("Open Music", Press::Music, false)].into_iter());
        self.label("Who can be heard");
        if s.voices.is_empty() {
            return self.words("Nothing plays now.", SOFT);
        }
        for (i, v) in s.voices.iter().take(4).enumerate() {
            let a = Area::new(self.x, self.y, self.w, self.h.by(42));
            let r = self.h.by(30);
            let base = self.h.base(a, Face::Plain, 14);
            let stop = Area::new(a.right() - r, a.y + (a.h - r) / 2, r, r);
            self.h.knob(stop, Knob::Stop, s.over == Some(Press::End(i)), false);
            self.hits.push((stop, Press::End(i)));
            if v.doing != Doing::Listening {
                let play = stop.moved(-r - self.h.by(8), 0);
                self.h.knob(play, if v.doing == Doing::Paused { Knob::Play } else { Knob::Pause }, s.over == Some(Press::Hold(i)), false);
                self.hits.push((play, Press::Hold(i)));
            }
            let text = if v.doing == Doing::Listening { format!("{} listens to the microphone", v.name) } else { v.name.clone() };
            self.h.text(a.x, base, Face::Plain, 14, &text, solid(INK), a.w - 2 * r - self.h.by(24));
            self.y += a.h;
        }
    }

    fn screen(&mut self) {
        let s = self.s;
        self.title("Screen", &format!("The picture is {} by {} dots. In QEMU, started with make run, it follows the size of the window.", s.screen.0, s.screen.1));
        self.label("How large everything is");
        let names: Vec<String> = SIZES.iter().map(|n| format!("{n} %")).collect();
        let auto = format!("Automatic ({} %)", s.scale);
        let one = [(if s.habits.taste.scale == 0 { auto.as_str() } else { "Automatic" }, Press::Size(0), s.habits.taste.scale == 0)];
        self.choices(one.into_iter().chain(SIZES.iter().zip(&names).map(|(&n, name)| (name.as_str(), Press::Size(n), s.habits.taste.scale == n))));
    }

    fn sky(&mut self) {
        let s = self.s;
        self.title("Sky", "What is behind the windows.");
        let gap = self.h.by(14);
        let each = ((self.w - 2 * gap) / 3).min(self.h.by(190));
        let high = each * 10 / 16;
        for (i, (name, tone)) in SKIES.iter().zip(TONES).enumerate() {
            let a = Area::new(self.x + (i % 3) as i32 * (each + gap), self.y + (i / 3) as i32 * (high + self.h.by(40)), each, high);
            let k = Corners::all(self.h.size(10));
            self.h.on.round(a, k, solid(tone[0]));
            let mix = |a: u32, b: u32, n: u32, of: u32| [16, 8, 0].iter().fold(0, |c, k| c << 8 | ((a >> k & 255) * (of - n) + (b >> k & 255) * n) / of);
            let rows = high / 2;
            for y in 0..rows {
                let c = mix(tone[0], tone[1], y as u32, rows as u32);
                self.h.on.fill(Area::new(a.x + self.h.by(1), a.y + high / 2 + y - self.h.by(10), a.w - self.h.by(2), 1), solid(c));
            }
            let r = high / 3;
            self.h.on.round(Area::new(a.right() - r - self.h.by(14), a.bottom() - r - self.h.by(12), r, r), Corners::all(r as f32), solid(tone[2]));
            let chosen = s.habits.taste.sky as usize == i;
            let lit = s.over == Some(Press::Sky(i as u8));
            self.h.on.ring(a, k, self.h.size(if chosen { 3 } else { 1 }), if chosen { solid(GLOW) } else { paint(EDGE, if lit { 150 } else { 60 }) });
            self.h.middle(a, a.bottom() + self.h.by(20), if chosen { Face::Strong } else { Face::Plain }, 13, name, solid(if chosen { INK } else { SOFT }));
            self.hits.push((a, Press::Sky(i as u8)));
        }
    }

    fn time(&mut self) {
        let s = self.s;
        let now = s.clock.as_ref().map_or(String::from("The clock of this computer is not set."), |c| format!("{}, {}", s.habits.time(c), c.date()));
        self.title("Time", "");
        self.h.text(self.x, self.y + self.h.by(18), Face::Strong, 17, &now, solid(GLOW), self.w);
        self.y += self.h.by(32);
        self.words(&format!("That is {}.", ahead(s.zone)), SOFT);
        self.label("Hours");
        self.choices([("14:05", Press::Twelve(false), !s.habits.twelve), ("2:05 pm", Press::Twelve(true), s.habits.twelve)].into_iter());
        self.label("The same time as in");
        self.choices(CITIES.iter().map(|&(name, z)| (name, Press::Zone(z), s.zone == z)));
        self.label("Or move the clock, for summer time and other places");
        self.choices([("− 1 hour", Press::Ahead(-60), false), ("− 15 minutes", Press::Ahead(-15), false), ("+ 15 minutes", Press::Ahead(15), false), ("+ 1 hour", Press::Ahead(60), false)].into_iter());
    }

    fn pointer(&mut self) {
        let s = self.s;
        self.title("Pointer", "");
        self.label("How fast it goes");
        self.slide((s.habits.taste.speed.max(1) - 1) as f32 / (SPEEDS - 1) as f32, Press::Speed(1), ["slow", "fast"]);
        self.words("This is for mice and touchpads. In QEMU the pointer follows your own one, which this does not change.", FAINT);
        self.label("Turning the wheel towards you");
        self.choices([("shows what is below", Press::Turned(false), !s.habits.taste.turned), ("shows what is above", Press::Turned(true), s.habits.taste.turned)].into_iter());
    }

    fn keys(&mut self) {
        self.title("Keys", "The Star key is the one with the logo of the maker, often between Ctrl and Alt.");
        for (key, words) in KEYS {
            self.y += self.h.by(25);
            let base = self.y - self.h.by(6);
            self.h.text(self.x, base, Face::Strong, 13, key, solid(INK), self.h.by(170));
            self.h.text(self.x + self.h.by(170), base, Face::Plain, 13, words, solid(SOFT), self.w - self.h.by(170));
        }
    }

    fn told(&mut self, bottom: i32) {
        let Some(t) = &self.s.told else { return self.words("Asking…", SOFT) };
        let size = self.h.size(12);
        let cell = (self.h.writer.wide(Face::Mono, size, "M"), self.h.by(17));
        let back = Area::new(self.x, self.y, self.w, bottom - self.y);
        self.h.on.round(back, Corners::all(self.h.size(10)), solid(crate::term::PAPER));
        let inside = back.grown(-self.h.by(10));
        let mut part = self.h.on.within(inside);
        for y in 0..t.rows.min((inside.h / cell.1).max(0) as usize) {
            draw_row(&mut part, self.h.writer, t.row(y, 0), (inside.x, inside.y + y as i32 * cell.1), cell, size);
        }
    }
}

pub fn draw(on: &mut Canvas<'_>, writer: &mut Writer<'_>, (w, tall): (i32, i32), scale: u16, s: &Look) -> Vec<(Area, Press)> {
    let mut h = hand(on, writer, scale);
    h.on.put(Area::new(0, 0, w, tall), solid(NIGHT));
    let side = h.by(SIDE);
    h.on.put(Area::new(0, 0, side, tall), solid(PANEL));
    h.on.fill(Area::new(side, 0, 1, tall), paint(EDGE, 26));
    let mut hits = Vec::new();
    for (i, (part, name)) in PARTS.into_iter().enumerate() {
        let a = Area::new(h.by(10), h.by(14) + i as i32 * h.by(40), side - h.by(20), h.by(36));
        if s.part == part {
            h.on.round(a, Corners::all(h.size(9)), paint(LIGHT, 70));
        } else if s.over == Some(Press::Part(part)) {
            h.on.round(a, Corners::all(h.size(9)), paint(EDGE, 22));
        }
        let base = h.base(a, Face::Plain, 14);
        h.text(a.x + h.by(14), base, if s.part == part { Face::Strong } else { Face::Plain }, 14, name, solid(if s.part == part { INK } else { SOFT }), a.w - h.by(20));
        hits.push((a, Press::Part(part)));
    }
    if !s.keeps {
        h.text(h.by(14), tall - h.by(18), Face::Plain, 12, "No disk to keep this on", solid(STOP), side - h.by(20));
    }
    let edge = h.by(26);
    let mut p = Page { x: side + edge, y: h.by(16), w: w - side - 2 * edge, h: &mut h, s, hits };
    match s.part {
        Part::Sound => p.sound(),
        Part::Screen => p.screen(),
        Part::Sky => p.sky(),
        Part::Time => p.time(),
        Part::Pointer => p.pointer(),
        Part::Keys => p.keys(),
        Part::Network => {
            p.title("Network", "");
            let dot = Area::new(p.x, p.y + p.h.by(6), p.h.by(10), p.h.by(10));
            p.h.on.round(dot, Corners::all(dot.w as f32), solid(if s.online.starts_with("Online") { MINT } else { GLOW }));
            p.h.text(p.x + p.h.by(20), p.y + p.h.by(16), Face::Plain, 14, &s.online, solid(INK), p.w - p.h.by(20));
            p.y += p.h.by(34);
            p.choices([("Ask for an address again", Press::Recall, false)].into_iter());
            p.told(tall - p.h.by(18));
        }
        Part::About => {
            p.title("This computer", "");
            p.choices(PAGES.iter().enumerate().map(|(i, (_, name))| (*name, Press::Page(i), s.page == i)));
            let foot = tall - p.h.by(18) - p.h.by(46);
            p.told(foot);
            p.y = foot + p.h.by(12);
            p.choices([("Restart", Press::Restart, false), ("Turn off", Press::Off, false)].into_iter());
        }
    }
    p.hits
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::face::tests::picture;

    fn look(part: Part) -> Look {
        let mut told = Term::new(80, 40);
        told.write(b"\x1b[1mAphelion\x1b[0m\r\n  processor  something\r\n");
        let voices = Vec::from([Voice { name: "rain.wav".into(), doing: Doing::Singing }, Voice { name: "idea".into(), doing: Doing::Listening }]);
        Look { part, zone: 330, clock: Some(Clock::at(1_798_293_780)), loud: 4, speaks: true, voices, screen: (1808, 1138), scale: 100, told: Some(told), online: "Online as 10.0.2.15".into(), keeps: true, ..Look::default() }
    }

    fn wanted(part: Part) -> Vec<Press> {
        match part {
            Part::Sound => Vec::from([Press::Speaker, Press::Try, Press::Music, Press::Hold(0), Press::End(0), Press::End(1)]),
            Part::Screen => SIZES.iter().map(|&n| Press::Size(n)).chain([Press::Size(0)]).collect(),
            Part::Sky => (0..SKIES.len() as u8).map(Press::Sky).collect(),
            Part::Time => CITIES.iter().map(|c| Press::Zone(c.1)).chain([Press::Twelve(true), Press::Twelve(false), Press::Ahead(-15), Press::Ahead(60)]).collect(),
            Part::Pointer => Vec::from([Press::Turned(true), Press::Turned(false)]),
            Part::Keys => Vec::new(),
            Part::Network => Vec::from([Press::Recall]),
            Part::About => Vec::from([Press::Page(0), Press::Page(3), Press::Restart, Press::Off]),
        }
    }

    #[test]
    fn every_setting_is_on_its_page_and_can_be_pressed() {
        for (size, scale) in [((780, 560), 100u16), ((640, 480), 100), ((1170, 840), 150)] {
            for (part, name) in PARTS {
                let s = look(part);
                let hits = picture(&format!("settings-{}-{name}", size.0), size, |on, writer| draw(on, writer, size, scale, &s));
                for want in wanted(part).into_iter().chain(PARTS.map(|p| Press::Part(p.0))) {
                    let (a, _) = hits.iter().find(|h| h.1 == want).unwrap_or_else(|| panic!("{want:?} on {name}"));
                    assert_eq!(press_at(&hits, a.x + a.w / 2, a.y + a.h / 2), Some(want), "{name} {size:?}");
                    assert!(Area::new(0, 0, size.0, size.1).covers(*a), "{want:?} {a:?} is outside of {size:?}");
                }
            }
        }
    }

    #[test]
    fn sliders_reach_both_ends() {
        for (part, press, ends) in [(Part::Sound, Press::Loud(0), [Press::Loud(0), Press::Loud(LOUDEST)]), (Part::Pointer, Press::Speed(1), [Press::Speed(1), Press::Speed(SPEEDS)])] {
            let s = look(part);
            let hits = picture("settings-ends", (780, 560), |on, writer| draw(on, writer, (780, 560), 100, &s));
            let (a, _) = hits.iter().find(|h| h.1 == press).unwrap();
            assert_eq!([a.x, a.right() - 1].map(|x| press_at(&hits, x, a.y + 5).unwrap()), ends);
        }
    }

    #[test]
    fn zones_are_said_in_words() {
        assert_eq!([ahead(330), ahead(-600), ahead(0)], ["5:30 ahead of London in winter", "10:00 behind London in winter", "the same as in London in winter"]);
    }
}
