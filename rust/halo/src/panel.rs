use crate::clock::Clock;
use crate::face::{EDGE, FAINT, GLOW, Hand, Hit, Hits, INK, LIGHT, MINT, Mark, NIGHT, PANEL, SOFT, STOP, Scene, hand};
use crate::habits::{Doing, Voice};
use crate::mind::{LOUDEST, Net};
use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;
use canvas::paint::{paint, solid};
use canvas::shapes::Corners;
use canvas::{Area, Canvas, Face, Path, Writer};

pub const WIDE: i32 = 372;
const MOST_VOICES: usize = 3;
const VOICE: i32 = 56;
const CALM: i32 = 52;
const SOUND: i32 = 54;
const NET: i32 = 50;
const MONTH: i32 = 218;
const FEET: i32 = 58;
const EDGES: i32 = 12;

/// How high the panel has to be for what it shows, before scaling.
pub fn tall(s: &Scene) -> i32 {
    let voices = s.voices.len().min(MOST_VOICES) as i32;
    2 * EDGES + if voices == 0 { CALM } else { voices * VOICE } + SOUND * s.known.sound.there as i32 + NET + MONTH * s.known.clock.is_some() as i32 + FEET
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Knob {
    Play,
    Pause,
    Stop,
    Back,
    Next,
}

impl Hand<'_, '_, '_, '_> {
    /// A round button with a sign of players on it.
    pub fn knob(&mut self, a: Area, knob: Knob, lit: bool, strong: bool) {
        let back = if strong { solid(LIGHT) } else { paint(EDGE, if lit { 44 } else { 20 }) };
        self.on.round(a, Corners::all(a.w as f32), back);
        if strong && lit {
            self.on.round(a, Corners::all(a.w as f32), paint(EDGE, 40));
        }
        let c = solid(if strong { NIGHT } else { INK });
        let at = |x: f32, y: f32| (a.x as f32 + a.w as f32 * x, a.y as f32 + a.h as f32 * y);
        let mut shape = |points: &[(f32, f32)]| {
            let mut p = Path::new();
            for (i, &(x, y)) in points.iter().enumerate() {
                if i == 0 { p.start(at(x, y)) } else { p.line(at(x, y)) };
            }
            p.close();
            p.mask().draw(self.on, 0, 0, c);
        };
        let mut bar = |x: f32, w: f32| shape(&[(x, 0.32), (x + w, 0.32), (x + w, 0.68), (x, 0.68)]);
        match knob {
            Knob::Pause => {
                bar(0.36, 0.09);
                bar(0.55, 0.09);
            }
            Knob::Stop => shape(&[(0.35, 0.35), (0.65, 0.35), (0.65, 0.65), (0.35, 0.65)]),
            Knob::Play => shape(&[(0.40, 0.30), (0.71, 0.5), (0.40, 0.70)]),
            Knob::Next => {
                bar(0.62, 0.07);
                shape(&[(0.33, 0.32), (0.61, 0.5), (0.33, 0.68)]);
            }
            Knob::Back => {
                bar(0.31, 0.07);
                shape(&[(0.67, 0.32), (0.39, 0.5), (0.67, 0.68)]);
            }
        }
    }

    /// A line with a filled part and a knob; `part` is from 0 to 1.
    pub fn slider(&mut self, a: Area, part: f32, lit: bool, c: u32) -> i32 {
        let thick = self.by(5);
        let track = Area::new(a.x, a.y + (a.h - thick) / 2, a.w, thick);
        self.on.round(track, Corners::all(thick as f32), solid(0x3A4258));
        let x = a.x + (a.w as f32 * part.clamp(0.0, 1.0)) as i32;
        self.on.round(Area::new(a.x, track.y, x - a.x, thick), Corners::all(thick as f32), solid(c));
        let r = self.by(if lit { 16 } else { 14 });
        self.on.round(Area::new(x - r / 2, a.y + (a.h - r) / 2, r, r), Corners::all(r as f32), solid(INK));
        x
    }

    pub fn button(&mut self, a: Area, text: &str, lit: bool, warns: bool) {
        self.on.round(a, Corners::all(self.size(9)), if warns { paint(STOP, if lit { 90 } else { 46 }) } else { paint(EDGE, if lit { 42 } else { 22 }) });
        let base = self.base(a, Face::Strong, 13);
        self.middle(a, base, Face::Strong, 13, text, solid(INK));
    }

    /// How loud it was lately.
    pub fn bars(&mut self, a: Area, bars: &[u8], c: u32) {
        let step = self.by(5).max(2);
        let room = (a.w / step) as usize;
        for (i, &b) in bars.iter().skip(bars.len().saturating_sub(room)).enumerate() {
            let high = (a.h * b as i32 / 8).max(self.by(2));
            self.on.round(Area::new(a.x + i as i32 * step, a.bottom() - high, step - self.by(2).max(1), high), Corners::all(1.0), c);
        }
    }

    fn line(&mut self, a: Area) {
        self.on.fill(Area::new(a.x, a.y, a.w, 1), paint(EDGE, 22));
    }
}

fn voice(h: &mut Hand<'_, '_, '_, '_>, a: Area, i: usize, v: &Voice, s: &Scene, hits: &mut Hits) {
    let k = h.by(36);
    h.mark(Area::new(a.x, a.y + (a.h - k) / 2, k, k), if v.doing == Doing::Listening { Mark::Film } else { Mark::Song }, &v.name);
    let r = h.by(32);
    let stop = Area::new(a.right() - r, a.y + (a.h - r) / 2, r, r);
    h.knob(stop, Knob::Stop, s.over == Some(Hit::End(i)), false);
    hits.push((stop, Hit::End(i)));
    let mut right = stop.x - h.by(8);
    if v.doing != Doing::Listening {
        let play = stop.moved(-r - h.by(8), 0);
        h.knob(play, if v.doing == Doing::Paused { Knob::Play } else { Knob::Pause }, s.over == Some(Hit::Hold(i)), true);
        hits.push((play, Hit::Hold(i)));
        right = play.x - h.by(8);
    }
    let x = a.x + k + h.by(12);
    h.text(x, a.y + h.by(25), Face::Strong, 14, &v.name, solid(INK), right - x);
    let under = Area::new(x, a.y + h.by(31), (right - x).min(h.by(130)), h.by(14));
    match v.doing {
        Doing::Singing if !s.bars.is_empty() && i == 0 => h.bars(under, &s.bars, solid(MINT)),
        doing => {
            let words = match doing {
                Doing::Singing => "playing",
                Doing::Paused => "paused",
                Doing::Listening => "listening",
            };
            h.text(x, a.y + h.by(43), Face::Plain, 12, words, solid(SOFT), right - x);
        }
    }
}

fn month(h: &mut Hand<'_, '_, '_, '_>, a: Area, c: &Clock) {
    let names = ["Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"];
    h.text(a.x + h.by(4), a.y + h.by(28), Face::Strong, 14, &c.month_and_year(), solid(INK), a.w);
    let (w, tall) = (a.w / 7, h.by(25));
    let top = a.y + h.by(42);
    for (i, n) in names.iter().enumerate() {
        h.middle(Area::new(a.x + i as i32 * w, top, w, tall), top + h.by(14), Face::Plain, 11, n, solid(FAINT));
    }
    let (first, days) = c.month_shape();
    for day in 1..=days {
        let at = (first + day - 1) as i32;
        let cell = Area::new(a.x + at % 7 * w, top + h.by(20) + at / 7 * tall, w, tall);
        let today = day == c.day;
        if today {
            let r = h.by(23);
            h.on.round(Area::new(cell.x + (w - r) / 2, cell.y + (tall - r) / 2, r, r), Corners::all(r as f32), solid(GLOW));
        }
        let base = h.base(cell, Face::Plain, 13);
        h.middle(cell, base, if today { Face::Strong } else { Face::Plain }, 13, &format!("{day}"), solid(if today { NIGHT } else if at % 7 > 4 { SOFT } else { INK }));
    }
}

/// What opens over the end of the strip: what plays, how loud, the network, the month and the way out.
pub fn panel(on: &mut Canvas<'_>, writer: &mut Writer<'_>, (w, tall): (i32, i32), scale: u16, s: &Scene) -> Hits {
    let mut h = hand(on, writer, scale);
    let h = &mut h;
    let mut hits: Hits = Vec::new();
    let whole = Area::new(0, 0, w, tall);
    let k = Corners::all(h.size(16));
    h.on.round(whole, k, paint(PANEL, 250));
    h.on.ring(whole, k, 1.0, paint(EDGE, 40));
    hits.push((whole, Hit::Nothing));
    let (x, wide) = (h.by(18), w - 2 * h.by(18));
    let mut y = h.by(EDGES);

    if s.voices.is_empty() {
        let a = Area::new(x, y, wide, h.by(CALM));
        let base = h.base(a, Face::Plain, 14);
        h.text(a.x + h.by(4), base, Face::Plain, 14, "Nothing is playing", solid(SOFT), a.w);
        let b = Area::new(a.right() - h.by(104), a.y + h.by(11), h.by(104), h.by(30));
        h.button(b, "Open Music", s.over == Some(Hit::Music), false);
        hits.push((b, Hit::Music));
        y = a.bottom();
    }
    for (i, v) in s.voices.iter().take(MOST_VOICES).enumerate() {
        let a = Area::new(x, y, wide, h.by(VOICE));
        voice(h, a, i, v, s, &mut hits);
        y = a.bottom();
    }

    if s.known.sound.there {
        let a = Area::new(x, y, wide, h.by(SOUND));
        h.line(a);
        let loud = s.known.sound.loudness;
        let icon = Area::new(a.x, a.y + (a.h - h.by(34)) / 2, h.by(34), h.by(34));
        if s.over == Some(Hit::Speaker) {
            h.on.round(icon, Corners::all(h.size(9)), paint(EDGE, 28));
        }
        h.speaker(icon.grown(-h.by(8)), loud == 0);
        hits.push((icon, Hit::Speaker));
        let track = Area::new(icon.right() + h.by(12), a.y, a.right() - h.by(40) - icon.right() - h.by(12), a.h);
        h.slider(track, loud as f32 / LOUDEST as f32, matches!(s.over, Some(Hit::Loud(_))), LIGHT);
        let base = h.base(a, Face::Strong, 14);
        let words = if loud == 0 { String::from("off") } else { format!("{loud}") };
        let long = h.wide(Face::Strong, 14, &words);
        h.text(a.right() - long - h.by(2), base, Face::Strong, 14, &words, solid(SOFT), long + 4);
        let step = track.w / LOUDEST as i32;
        for n in 0..=LOUDEST {
            hits.push((Area::new(track.x + n as i32 * step - step / 2, a.y, step, a.h), Hit::Loud(n)));
        }
        y = a.bottom();
    }

    let a = Area::new(x, y, wide, h.by(NET));
    h.line(a);
    let c = match s.known.net {
        Net::Online(_) => MINT,
        Net::Asking | Net::Unknown => GLOW,
        _ => STOP,
    };
    let dot = Area::new(a.x + h.by(12), a.y + (a.h - h.by(10)) / 2, h.by(10), h.by(10));
    h.on.round(dot, Corners::all(dot.w as f32), solid(c));
    let base = h.base(a, Face::Plain, 14);
    let words = match &s.known.net {
        Net::Online(at) => format!("Online as {at}"),
        other => String::from(other.words()),
    };
    h.text(a.x + h.by(46), base, Face::Plain, 14, &words, solid(if s.over == Some(Hit::Net) { INK } else { SOFT }), a.w - h.by(50));
    hits.push((a, Hit::Net));
    y = a.bottom();

    if let Some(c) = &s.known.clock {
        let a = Area::new(x, y, wide, h.by(MONTH));
        h.line(a);
        month(h, a, c);
        y = a.bottom();
    }

    let a = Area::new(x, y, wide, h.by(FEET));
    h.line(a);
    let gap = h.by(8);
    let each = (a.w - 2 * gap) / 3;
    for (i, (text, hit, warns)) in [("Settings", Hit::Settings, false), ("Restart", Hit::Restart, false), ("Turn off", Hit::Off, true)].into_iter().enumerate() {
        let b = Area::new(a.x + i as i32 * (each + gap), a.y + h.by(14), each, h.by(34));
        let sure = s.sure == Some(hit);
        h.button(b, if sure { "Click again" } else { text }, s.over == Some(hit) || sure, warns || sure);
        hits.push((b, hit));
    }
    hits
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::face::{hit, tests::{drawn, scene}};

    #[test]
    fn everything_on_the_panel_can_be_clicked() {
        for scale in [100u16, 150, 250] {
            for many in [0, 1, 3, 5] {
                let mut s = scene();
                s.voices = (0..many).map(|i| Voice { name: format!("a song with a name that is long {i}.wav"), doing: [Doing::Singing, Doing::Paused, Doing::Listening][i % 3] }).collect();
                s.bars = (0..24).map(|i| i % 9).collect();
                let size = (WIDE * scale as i32 / 100, tall(&s) * scale as i32 / 100);
                let (_, hits) = drawn(&format!("panel-{scale}-{many}"), panel, size, scale, &s);
                let mut want = Vec::from([Hit::Speaker, Hit::Loud(0), Hit::Loud(5), Hit::Loud(10), Hit::Net, Hit::Settings, Hit::Restart, Hit::Off]);
                want.extend((0..many.min(3)).map(Hit::End));
                want.extend((0..many.min(2)).map(Hit::Hold));
                want.extend((many == 0).then_some(Hit::Music));
                for w in want {
                    let (a, _) = hits.iter().find(|h| h.1 == w).unwrap_or_else(|| panic!("{w:?} at {scale} with {many}"));
                    assert_eq!(hit(&hits, a.x + a.w / 2, a.y + a.h / 2), Some(w));
                    assert!(Area::new(0, 0, size.0, size.1).covers(*a), "{w:?} {a:?} {size:?}");
                }
            }
        }
    }
}
