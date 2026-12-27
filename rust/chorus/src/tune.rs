use crate::sinc::{RATE, sine};
use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec;
use alloc::vec::Vec;

const MOST_NOTES: usize = 20_000;
const MOST_FRAMES: u64 = RATE as u64 * 60 * 60;
const MOST_TIMES: u32 = 100;
const PACES: core::ops::RangeInclusive<u32> = 10..=2000;
const FIRST_PACE: u32 = 240;
const LET_GO: u32 = RATE / 40;
const WAVE: usize = 1024;
const SEMITONE: f64 = 1.059_463_094_359_295_3;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Voice {
    Bell,
    Pluck,
    Organ,
    Flute,
    Buzz,
    Drum,
}

const VOICES: [(&str, Voice); 6] = [("bell", Voice::Bell), ("pluck", Voice::Pluck), ("organ", Voice::Organ), ("flute", Voice::Flute), ("buzz", Voice::Buzz), ("drum", Voice::Drum)];
const MANNERS: [(&str, f32); 3] = [("soft", 0.4), ("loud", 1.6), ("", 1.0)];

type Partial = (f32, f32, f32);

struct Timbre {
    rise: f32,
    partials: &'static [Partial],
}

impl Voice {
    fn timbre(self) -> Timbre {
        let (rise, partials): (f32, &[Partial]) = match self {
            Voice::Bell => (0.002, &[(1.0, 0.55, 1.1), (2.76, 0.25, 0.5), (5.4, 0.12, 0.2), (8.93, 0.06, 0.1)]),
            Voice::Pluck => (0.002, &[(1.0, 0.5, 0.6), (2.0, 0.25, 0.35), (3.0, 0.15, 0.22), (4.0, 0.1, 0.15), (5.0, 0.06, 0.1)]),
            Voice::Organ => (0.012, &[(1.0, 0.45, 0.0), (2.0, 0.25, 0.0), (3.0, 0.12, 0.0), (4.0, 0.12, 0.0)]),
            Voice::Flute => (0.05, &[(1.0, 0.75, 0.0), (2.0, 0.15, 0.0), (3.0, 0.06, 0.0)]),
            Voice::Buzz => (0.004, &[(1.0, 0.5, 0.0), (3.0, 0.166, 0.0), (5.0, 0.1, 0.0), (7.0, 0.071, 0.0), (9.0, 0.055, 0.0)]),
            Voice::Drum => (0.001, &[]),
        };
        Timbre { rise, partials }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Hit {
    Thump,
    Snap,
    Tick,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Pitch {
    Key(i32),
    Hit(Hit),
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Note {
    pub from: u64,
    pub frames: u32,
    pub pitch: Pitch,
    pub voice: Voice,
    pub loud: f32,
    pub lean: f32,
}

#[derive(Debug, Default, PartialEq)]
pub struct Tune {
    pub notes: Vec<Note>,
    pub words: Vec<(u64, String)>,
    pub frames: u64,
}

fn key(text: &str) -> Option<i32> {
    let mut left = text.chars();
    let base = match left.next()?.to_ascii_lowercase() {
        'c' => 0,
        'd' => 2,
        'e' => 4,
        'f' => 5,
        'g' => 7,
        'a' => 9,
        'b' => 11,
        _ => return None,
    };
    let rest = left.as_str();
    let (bend, octave) = match rest.as_bytes().first() {
        Some(b'#') => (1, &rest[1..]),
        Some(b'b') => (-1, &rest[1..]),
        _ => (0, rest),
    };
    let octave = match octave.as_bytes() {
        [] => 4,
        [d @ b'0'..=b'8'] => (d - b'0') as i32,
        _ => return None,
    };
    Some((octave + 1) * 12 + base + bend)
}

fn pitch(voice: Voice, text: &str) -> Option<Pitch> {
    if voice != Voice::Drum {
        return key(text).map(Pitch::Key);
    }
    Some(Pitch::Hit(match text {
        "x" => Hit::Thump,
        "o" => Hit::Snap,
        "t" => Hit::Tick,
        _ => return None,
    }))
}

fn names() -> String {
    VOICES.map(|(name, _)| name).join(", ")
}

struct Line {
    voice: Voice,
    loud: f32,
    steps: Vec<Vec<(Pitch, u32)>>,
}

fn line(number: usize, name: &str, steps: &str) -> Result<Line, String> {
    let mut words = name.split_whitespace();
    let first = words.next().unwrap_or("").to_lowercase();
    let Some(&(_, voice)) = VOICES.iter().find(|(n, _)| *n == first) else {
        return Err(format!("line {number}: I have no \"{first}\"; I have {}", names()));
    };
    let manner = words.next().unwrap_or("").to_lowercase();
    let Some(&(_, loud)) = MANNERS.iter().find(|(n, _)| *n == manner).filter(|_| words.next().is_none()) else {
        return Err(format!("line {number}: an instrument can be soft or loud, not \"{}\"", name.trim()[first.len()..].trim()));
    };
    let mut all: Vec<Vec<(Pitch, u32)>> = Vec::new();
    let mut held = None;
    for step in steps.split_whitespace() {
        match step {
            "|" => {}
            "." => {
                held = None;
                all.push(Vec::new());
            }
            "-" => {
                let Some(at) = held else {
                    return Err(format!("line {number}: \"-\" holds the note before it, and there is none"));
                };
                let sounding: &mut Vec<(Pitch, u32)> = &mut all[at];
                sounding.iter_mut().for_each(|(_, steps)| *steps += 1);
                all.push(Vec::new());
            }
            _ => {
                let mut together = Vec::new();
                for one in step.split('+') {
                    let Some(p) = pitch(voice, one) else {
                        let hint = if voice == Voice::Drum { "a drum plays x, o or t" } else { "a note is a letter from a to g, then # or b if you like, then a height from 0 to 8" };
                        return Err(format!("line {number}: \"{one}\" is not something I can play; {hint}"));
                    };
                    together.push((p, 1));
                }
                held = Some(all.len());
                all.push(together);
            }
        }
    }
    Ok(Line { voice, loud, steps: all })
}

fn numbered(row: &str, word: &str) -> Option<u32> {
    let mut words = row.split_whitespace();
    let named = words.next()?.eq_ignore_ascii_case(word);
    let number = words.next()?.parse().ok()?;
    (named && words.next().is_none()).then_some(number)
}

#[derive(Default)]
struct Verse {
    lines: Vec<Line>,
    words: Vec<String>,
    times: u32,
}

impl Tune {
    fn add(&mut self, verse: Verse, pace: u32) -> Result<(), String> {
        let step = RATE as u64 * 60 / pace as u64;
        let steps = verse.lines.iter().map(|l| l.steps.len()).max().unwrap_or(0) as u64;
        self.words.extend(verse.words.into_iter().map(|w| (self.frames, w)));
        for _ in 0..verse.times.max(1) {
            for (place, line) in verse.lines.iter().enumerate() {
                let lean = if verse.lines.len() < 2 { 0.0 } else { place as f32 / (verse.lines.len() - 1) as f32 - 0.5 };
                for (at, together) in line.steps.iter().enumerate() {
                    for (pitch, long) in together {
                        if self.notes.len() == MOST_NOTES {
                            return Err(format!("this is longer than {MOST_NOTES} notes"));
                        }
                        let frames = (*long as u64 * step).min(MOST_FRAMES) as u32;
                        self.notes.push(Note { from: self.frames + at as u64 * step, frames, pitch: *pitch, voice: line.voice, loud: line.loud, lean });
                    }
                }
            }
            self.frames += steps * step;
            if self.frames > MOST_FRAMES {
                return Err("this would play for more than an hour".to_string());
            }
        }
        Ok(())
    }
}

pub fn read(text: &str) -> Result<Tune, String> {
    let mut tune = Tune::default();
    let mut verse = Verse::default();
    let mut pace = FIRST_PACE;
    for (n, row) in text.lines().chain([""]).enumerate() {
        let (number, row) = (n + 1, row.trim());
        if row.is_empty() {
            tune.add(core::mem::take(&mut verse), pace)?;
            continue;
        }
        if let Some((name, steps)) = row.split_once(':') {
            verse.lines.push(line(number, name, steps)?);
            continue;
        }
        if let Some(n) = numbered(row, "pace") {
            if !PACES.contains(&n) {
                return Err(format!("line {number}: a pace is {} to {} steps in a minute", PACES.start(), PACES.end()));
            }
            if !verse.lines.is_empty() {
                return Err(format!("line {number}: a pace comes before the notes of its verse"));
            }
            pace = n;
        } else if let Some(n) = numbered(row, "times") {
            if !(1..=MOST_TIMES).contains(&n) {
                return Err(format!("line {number}: a verse can be played 1 to {MOST_TIMES} times"));
            }
            verse.times = n;
        } else {
            verse.words.push(row.to_string());
        }
    }
    if tune.notes.is_empty() {
        return Err(format!("there are no notes on this page; a line of notes looks like \"bell: c e g c5\" and I have {}", names()));
    }
    tune.notes.sort_by_key(|n| n.from);
    Ok(tune)
}

pub fn pace_of(key: i32) -> f64 {
    let mut hz = 440.0;
    for _ in 69..key {
        hz *= SEMITONE;
    }
    for _ in key..69 {
        hz /= SEMITONE;
    }
    hz
}

struct Tone {
    turn: f32,
    step: f32,
    loud: f32,
    fade: f32,
}

struct Sounding {
    tones: Vec<Tone>,
    age: u32,
    frames: u32,
    rise: u32,
    sides: [f32; 2],
    noise: f32,
    noise_fade: f32,
    sink: f32,
}

pub struct Player<T> {
    tune: T,
    next: usize,
    at: u64,
    now: Vec<Sounding>,
    wave: Vec<f32>,
    dice: u32,
}

fn fade(half: f32) -> f32 {
    if half == 0.0 { 1.0 } else { 1.0 - core::f32::consts::LN_2 / (half * RATE as f32) }
}

impl<T: core::ops::Deref<Target = Tune>> Player<T> {
    pub fn new(tune: T) -> Player<T> {
        let wave = (0..=WAVE).map(|n| sine(n as f64 / WAVE as f64) as f32).collect();
        Player { tune, next: 0, at: 0, now: Vec::new(), wave, dice: 0x2545_F491 }
    }

    pub fn at(&self) -> u64 {
        self.at
    }

    /// What was sounding there is not heard; the notes that begin later are.
    pub fn go_to(&mut self, frame: u64) {
        self.at = frame;
        self.next = self.tune.notes.partition_point(|n| n.from < frame);
        self.now.clear();
    }

    fn start(&mut self, note: Note) {
        let timbre = note.voice.timbre();
        let whole = 9000.0 * note.loud;
        let mut s = Sounding {
            tones: Vec::new(),
            age: 0,
            frames: note.frames,
            rise: (timbre.rise * RATE as f32) as u32 + 1,
            sides: [1.0 - note.lean * 0.6, 1.0 + note.lean * 0.6],
            noise: 0.0,
            noise_fade: 1.0,
            sink: 1.0,
        };
        match note.pitch {
            Pitch::Key(key) => {
                let hz = pace_of(key) as f32;
                let heard = timbre.partials.iter().filter(|(ratio, _, _)| ratio * hz < RATE as f32 * 0.45);
                s.tones = heard.map(|&(ratio, loud, half)| Tone { turn: 0.0, step: ratio * hz / RATE as f32, loud: loud * whole, fade: fade(half) }).collect();
            }
            Pitch::Hit(hit) => {
                let (hz, loud, half, noise, noise_half, sink) = match hit {
                    Hit::Thump => (130.0, 1.6, 0.09, 0.0, 0.0, 0.99985),
                    Hit::Snap => (190.0, 0.5, 0.05, 0.9, 0.05, 1.0),
                    Hit::Tick => (0.0, 0.0, 0.0, 0.5, 0.012, 1.0),
                };
                s.frames = RATE / 2;
                s.tones = if loud > 0.0 { vec![Tone { turn: 0.0, step: hz / RATE as f32, loud: loud * whole, fade: fade(half) }] } else { Vec::new() };
                (s.noise, s.noise_fade, s.sink) = (noise * whole, fade(noise_half), sink);
            }
        }
        self.now.push(s);
    }

    fn roll(&mut self) -> f32 {
        self.dice ^= self.dice << 13;
        self.dice ^= self.dice >> 17;
        self.dice ^= self.dice << 5;
        self.dice as i32 as f32 / 2_147_483_648.0
    }

    fn frame(&mut self) -> Option<[f32; 2]> {
        while let Some(note) = self.tune.notes.get(self.next).filter(|n| n.from <= self.at).copied() {
            self.next += 1;
            self.start(note);
        }
        if self.now.is_empty() && self.at >= self.tune.frames {
            return None;
        }
        self.at += 1;
        let noise = if self.now.iter().any(|s| s.noise > 0.0) { self.roll() } else { 0.0 };
        let wave = &self.wave;
        let mut sum = [0.0; 2];
        self.now.retain_mut(|s| {
            let mut v = noise * s.noise;
            s.noise *= s.noise_fade;
            for t in &mut s.tones {
                let place = t.turn * WAVE as f32;
                let low = place as usize;
                v += (wave[low] + (wave[low + 1] - wave[low]) * (place - low as f32)) * t.loud;
                t.turn += t.step;
                t.turn -= t.turn as u32 as f32;
                t.step *= s.sink;
                t.loud *= t.fade;
            }
            let left = s.frames - s.age;
            let edge = (s.age as f32 / s.rise as f32).min(left as f32 / LET_GO.min(s.frames) as f32).min(1.0);
            sum[0] += v * edge * s.sides[0];
            sum[1] += v * edge * s.sides[1];
            s.age += 1;
            s.age < s.frames
        });
        Some(sum)
    }

    pub fn fill(&mut self, out: &mut [[f32; 2]]) -> usize {
        for (n, slot) in out.iter_mut().enumerate() {
            match self.frame() {
                Some(f) => *slot = f,
                None => return n,
            }
        }
        out.len()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn keys(text: &str) -> Vec<(u64, u32, i32)> {
        let step = RATE as u64 * 60 / FIRST_PACE as u64;
        let key = |n: &Note| if let Pitch::Key(k) = n.pitch { k } else { -1 };
        read(text).unwrap().notes.iter().map(|n| (n.from / step, n.frames / step as u32, key(n))).collect()
    }

    fn sound(text: &str) -> Vec<[f32; 2]> {
        let tune = read(text).unwrap();
        let mut player = Player::new(&tune);
        let mut all = Vec::new();
        let mut block = [[0.0; 2]; 480];
        loop {
            let n = player.fill(&mut block);
            all.extend_from_slice(&block[..n]);
            if n < block.len() {
                return all;
            }
        }
    }

    #[test]
    fn notes_have_the_right_height() {
        for (text, k) in [("a", 69), ("c", 60), ("c#", 61), ("db", 61), ("b3", 59), ("C5", 72), ("c0", 12), ("b8", 119), ("bb4", 70)] {
            assert_eq!(key(text), Some(k), "{text}");
        }
        for text in ["", "h", "c9", "c##", "4", "c44", "é", "a-"] {
            assert_eq!(key(text), None, "{text}");
        }
        assert!((pace_of(69) - 440.0).abs() < 1e-9 && (pace_of(60) - 261.6256).abs() < 1e-3 && (pace_of(81) - 880.0).abs() < 1e-6);
    }

    #[test]
    fn a_page_becomes_notes_in_time() {
        assert_eq!(keys("bell: c . d - | e+g"), [(0, 1, 60), (2, 2, 62), (4, 1, 64), (4, 1, 67)]);
        assert_eq!(keys("bell: c d\norgan: e\n\nbell: f"), [(0, 1, 60), (0, 1, 64), (1, 1, 62), (2, 1, 65)]);
        assert_eq!(keys("times 3\nbell: c ."), [(0, 1, 60), (2, 1, 60), (4, 1, 60)]);
        assert_eq!(keys("bell: c - - ."), [(0, 3, 60)]);
    }

    #[test]
    fn words_and_pace_are_kept_with_their_verse() {
        let t = read("Morning\npace 120\nbell: c c\n\nthe sun is up\nsoft light\npace 60\nbell loud: c\n").unwrap();
        assert_eq!(t.words, [(0, "Morning".into()), (48000, "the sun is up".into()), (48000, "soft light".into())]);
        assert_eq!((t.notes[1].from, t.notes[2].from, t.notes[2].frames, t.frames), (24000, 48000, 48000, 96000));
        assert_eq!(t.notes[2].loud, 1.6);
    }

    #[test]
    fn mistakes_are_explained_with_their_line() {
        for (text, wanted) in [
            ("\nbel: c", "line 2: I have no \"bel\""),
            ("bell: c h", "line 1: \"h\" is not something I can play"),
            ("drum: x c", "a drum plays x, o or t"),
            ("bell: - c", "there is none"),
            ("bell: c . -", "there is none"),
            ("bell quiet: c", "soft or loud, not \"quiet\""),
            ("pace 5\nbell: c", "a pace is 10 to 2000"),
            ("bell: c\npace 60", "comes before the notes"),
            ("times 101\nbell: c", "1 to 100 times"),
            ("just words", "there are no notes"),
            ("", "there are no notes"),
        ] {
            let said = read(text).unwrap_err();
            assert!(said.contains(wanted), "{text:?}: {said}");
        }
    }

    #[test]
    fn a_page_cannot_ask_for_too_much() {
        let many = format!("pace 2000\ntimes 100\nbell: {}", "c ".repeat(201));
        assert!(read(&many).unwrap_err().contains("20000 notes"));
        let long = format!("pace 10\ntimes 100\nbell: c {}", ". ".repeat(9));
        assert!(read(&long).unwrap_err().contains("more than an hour"));
    }

    #[test]
    fn every_instrument_sounds_and_ends() {
        for (name, _) in VOICES {
            let text = format!("{name}: {}", if name == "drum" { "x o t" } else { "c g5 c2" });
            let all = sound(&text);
            let peak = all.iter().flatten().fold(0.0f32, |m, v| m.max(v.abs()));
            let jump = all.windows(2).map(|w| (w[1][0] - w[0][0]).abs()).fold(0.0, f32::max);
            assert!((2000.0..20000.0).contains(&peak), "{name}: {peak}");
            assert!(name == "drum" || jump < 4000.0, "{name}: {jump}");
            assert!(all.len() >= 36000 && all.len() < 36000 + RATE as usize, "{name}: {}", all.len());
            assert!(all.last().unwrap()[0].abs() < 60.0, "{name}: {:?}", all.last());
        }
    }

    #[test]
    fn overtones_nobody_could_hear_are_left_out() {
        let tune = read("pluck: b8 c").unwrap();
        let mut player = Player::new(&tune);
        player.start(tune.notes[0]);
        player.start(tune.notes[1]);
        assert_eq!((player.now[0].tones.len(), player.now[1].tones.len()), (2, 5));
    }

    #[test]
    fn the_last_drum_rings_out() {
        assert_eq!(sound("pace 2000\ndrum: x").len(), RATE as usize / 2);
    }

    #[test]
    fn a_note_sounds_at_its_pitch() {
        let all = sound("pace 60\nflute: a");
        let ups = all.windows(2).filter(|w| w[0][0] <= 0.0 && w[1][0] > 0.0).count();
        assert!(ups.abs_diff(440) <= 1, "{ups}");
    }

    #[test]
    fn random_pages_never_panic() {
        let parts = ["bell:", "drum:", "pace", "times", "c", "g#", "-", ".", "+", "x", "|", "\n", "\n\n", " ", "9", "120", "é", ":", "c+e", "loud", "4294967296"];
        let mut state = 0x9E37_79B9_7F4A_7C15u64;
        let mut next = || {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            state as usize
        };
        let mut good = 0;
        for round in 0..100_000 {
            let mut text = String::from(if round % 2 == 0 { "bell: c " } else { "" });
            for _ in 0..next() % 14 {
                text.push_str(parts[next() % parts.len()]);
                if next() % 3 != 0 {
                    text.push(' ');
                }
            }
            if let Ok(tune) = read(&text) {
                good += 1;
                if round % 50 == 0 && tune.frames < RATE as u64 * 4 {
                    Player::new(&tune).fill(&mut [[0.0; 2]; 2000]);
                }
            }
        }
        assert!(good > 500, "{good}");
    }
}
