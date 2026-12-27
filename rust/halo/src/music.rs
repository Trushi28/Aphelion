use crate::face::{EDGE, FAINT, GLOW, INK, LIGHT, MINT, Mark, NIGHT, PANEL, SOFT, STOP, hand};
use crate::mind::LOUDEST;
use crate::panel::Knob;
use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;
use canvas::paint::{paint, solid};
use canvas::shapes::Corners;
use canvas::{Area, Canvas, Face, Writer};

/// Songs that are there before anybody brought one.
pub const BUILT_IN: [(&str, &str); 3] = [
    ("First light", "First light\npace 200\ntimes 2\nbell: e5 - g5 - | b5 - a5 g5 | e5 - d5 - | e5 - - -\npluck soft: c4+g4 - e4 - | g4 - d4 - | a3+e4 - c4 - | g3+d4 - b3 -\norgan soft: c3 - - - | g2 - - - | a2 - - - | g2 - - -\n\nThe planet turns towards the star\nbell: c6 - b5 a5 | g5 - e5 - | a5 - g5 e5 | d5 - - -\npluck soft: f3+c4 - a3 - | c4 - g3 - | f3+c4 - a3 - | g3+d4 - b3 -\norgan soft: f2 - - - | c3 - - - | f2 - - - | g2 - - -\ndrum soft: x . t . | o . t . | x . t . | o . t t\n\nHome\nbell: e5 - g5 - | b5 - d6 - | c6 - - - | - - - -\npluck soft: c4+g4 - e4 - | g4 - d4 - | c4+e4+g4 - - - | - - - -\norgan soft: c3 - - - | g2 - - - | c3 - - - | - - - -\n"),
    ("Ode to Joy", "Beethoven, 1824\npace 240\ntimes 2\nflute: e5 e5 f5 g5 | g5 f5 e5 d5 | c5 c5 d5 e5 | e5 - d5 d5\npluck soft: c4 - g3 - | c4 - g3 - | c4 - g3 - | g3 - - -\n\npace 240\nflute: d5 d5 e5 c5 | d5 e5 c5 - | d5 e5 d5 c5 | d5 - g4 -\npluck soft: g3 - c4 - | g3 - c4 - | g3 - c4 - | g3 - - -\n\nflute: e5 e5 f5 g5 | g5 f5 e5 d5 | c5 c5 d5 e5 | d5 - c5 c5\npluck soft: c4 - g3 - | c4 - g3 - | c4 - g3 - | g3 - c4 -\n"),
    ("Night watch", "Night watch\npace 160\ntimes 3\npluck: a3 e4 a4 c5 | b4 e4 c4 e4 | f3 c4 f4 a4 | g4 d4 b3 d4\norgan soft: a2 - - - | - - - - | f2 - - - | g2 - - -\nflute soft: . . e5 - | - - d5 - | c5 - - - | b4 - - -\n\nStill nothing moves\npluck: a3 e4 a4 c5 | e5 c5 a4 e4 | a3+e4+a4 - - - | - - - -\norgan soft: a2 - - - | - - - - | a2 - - - | - - - -\n"),
];

pub const LEAST: (u16, u16) = (460, 320);
const HEAD: i32 = 58;
const FOOT: i32 = 112;
const ROW: i32 = 52;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Press {
    Row(usize),
    Play,
    Stop,
    Back,
    Next,
    /// Somewhere in the song, in thousandths.
    Place(u16),
    Loud(u8),
    Speaker,
    /// The thumb of the list, or its track.
    Bar,
}

#[derive(Clone, Debug, Default)]
pub struct Row {
    pub name: String,
    pub about: String,
    pub seconds: Option<u64>,
}

#[derive(Clone, Debug, Default)]
pub struct Playing {
    pub row: usize,
    pub name: String,
    pub words: String,
    pub at: u64,
    pub long: u64,
    pub paused: bool,
}

#[derive(Default)]
pub struct Look {
    pub rows: Vec<Row>,
    pub chosen: usize,
    pub top: i32,
    pub playing: Option<Playing>,
    pub bars: Vec<u8>,
    pub loud: u8,
    /// Whether this computer can be heard at all.
    pub speaks: bool,
    pub trouble: String,
    pub over: Option<Press>,
}

pub fn clock(seconds: u64) -> String {
    if seconds >= 3600 {
        return format!("{}:{:02}:{:02}", seconds / 3600, seconds / 60 % 60, seconds % 60);
    }
    format!("{}:{:02}", seconds / 60, seconds % 60)
}

fn by(scale: u16, v: i32) -> i32 {
    (v * scale as i32 + 50) / 100
}

/// Where the list is.
pub fn list((w, h): (i32, i32), scale: u16) -> Area {
    Area::new(0, by(scale, HEAD), w, (h - by(scale, HEAD) - by(scale, FOOT)).max(0))
}

/// How far the list can be moved.
pub fn lowest(rows: usize, size: (i32, i32), scale: u16) -> i32 {
    (rows as i32 * by(scale, ROW) + by(scale, 12) - list(size, scale).h).max(0)
}

/// Where the list has to stand so that this row is seen.
pub fn showing(row: usize, top: i32, size: (i32, i32), scale: u16) -> i32 {
    let (from, high) = (row as i32 * by(scale, ROW), by(scale, ROW) + by(scale, 12));
    top.clamp((from + high - list(size, scale).h).max(0), from.max((from + high - list(size, scale).h).max(0)))
}

pub fn rows_seen(rows: usize, top: i32, size: (i32, i32), scale: u16) -> core::ops::Range<usize> {
    let row = by(scale, ROW);
    let first = (top / row).max(0) as usize;
    first.min(rows)..rows.min(first + (list(size, scale).h / row) as usize + 2)
}

pub fn press_at(hits: &[(Area, Press)], x: i32, y: i32) -> Option<Press> {
    let (a, p) = hits.iter().rev().find(|(a, _)| a.holds(x, y))?;
    Some(match p {
        Press::Place(_) => Press::Place(((x - a.x) * 1000 / a.w.max(1)).clamp(0, 1000) as u16),
        Press::Loud(_) => Press::Loud((((x - a.x) * LOUDEST as i32 + a.w / 2) / a.w.max(1)).clamp(0, LOUDEST as i32) as u8),
        p => *p,
    })
}

fn same(a: Option<Press>, b: Press) -> bool {
    a.is_some_and(|a| core::mem::discriminant(&a) == core::mem::discriminant(&b))
}

pub fn draw(on: &mut Canvas<'_>, writer: &mut Writer<'_>, size: (i32, i32), scale: u16, s: &Look) -> Vec<(Area, Press)> {
    let (w, tall) = size;
    let mut hits = Vec::new();
    let mut h = hand(on, writer, scale);
    let h = &mut h;
    h.on.put(Area::new(0, 0, w, tall), solid(NIGHT));
    let edge = h.by(18);
    let area = list(size, scale);

    if s.rows.is_empty() {
        let base = area.y + area.h / 2;
        h.middle(Area::new(edge, area.y, w - 2 * edge, area.h), base, Face::Strong, 16, "There are no songs here yet", solid(INK));
    }
    let high = h.by(ROW);
    for i in rows_seen(s.rows.len(), s.top, size, scale) {
        let (row, a) = (&s.rows[i], Area::new(edge / 2, area.y + i as i32 * high - s.top, w - edge, high));
        if a.bottom() <= area.y || a.y >= area.bottom() {
            continue;
        }
        let now = s.playing.as_ref().filter(|p| p.row == i);
        let back = a.grown(-h.by(2));
        if now.is_some() {
            h.on.round(back, Corners::all(h.size(10)), paint(LIGHT, 58));
        } else if s.over == Some(Press::Row(i)) {
            h.on.round(back, Corners::all(h.size(10)), paint(EDGE, 20));
        }
        if i == s.chosen {
            h.on.ring(back, Corners::all(h.size(10)), 1.0, paint(EDGE, 70));
        }
        let k = h.by(34);
        let at = Area::new(a.x + h.by(12), a.y + (a.h - k) / 2, k, k);
        match now {
            Some(p) if !p.paused && !s.bars.is_empty() => {
                h.on.round(at, Corners::all(k as f32 * 0.28), solid(PANEL));
                let last = &s.bars[s.bars.len().saturating_sub(5)..];
                h.bars(at.grown(-h.by(5)), last, solid(MINT));
            }
            _ => h.mark(at, Mark::Song, &row.name),
        }
        let long = row.seconds.map_or(String::new(), clock);
        let wide = h.wide(Face::Plain, 13, &long);
        let base = h.base(a, Face::Plain, 13);
        h.text(a.right() - h.by(16) - wide, base, Face::Plain, 13, &long, solid(SOFT), wide + 4);
        let x = at.right() + h.by(14);
        let room = a.right() - h.by(28) - wide - x;
        h.text(x, a.y + h.by(23), Face::Strong, 14, &row.name, solid(INK), room);
        h.text(x, a.y + h.by(40), Face::Plain, 12, &row.about, solid(FAINT), room);
        hits.push((a.common(area), Press::Row(i)));
    }
    let deep = lowest(s.rows.len(), size, scale);
    if deep > 0 {
        let track = Area::new(w - h.by(12), area.y, h.by(12), area.h);
        let long = (area.h * area.h / (area.h + deep)).max(h.by(28));
        let thumb = Area::new(track.x + h.by(4), area.y + ((area.h - long) as i64 * s.top as i64 / deep as i64) as i32, h.by(4), long);
        h.on.round(thumb, Corners::all(h.size(2)), paint(EDGE, if s.over == Some(Press::Bar) { 130 } else { 70 }));
        hits.push((track, Press::Bar));
    }

    let head = Area::new(0, 0, w, h.by(HEAD));
    h.on.put(head, solid(NIGHT));
    h.text(edge, h.by(36), Face::Strong, 20, "Music", solid(INK), w);
    let after = edge + h.wide(Face::Strong, 20, "Music") + h.by(12);
    let words = match s.rows.len() {
        1 => String::from("1 song"),
        n => format!("{n} songs"),
    };
    h.text(after, h.by(36), Face::Plain, 13, &words, solid(FAINT), w);
    if s.speaks {
        let track = Area::new(w - edge - h.by(116), 0, h.by(108), head.h);
        h.slider(track, s.loud as f32 / LOUDEST as f32, same(s.over, Press::Loud(0)), LIGHT);
        let icon = Area::new(track.x - h.by(38), (head.h - h.by(30)) / 2, h.by(30), h.by(30));
        if s.over == Some(Press::Speaker) {
            h.on.round(icon, Corners::all(h.size(8)), paint(EDGE, 26));
        }
        h.speaker(icon.grown(-h.by(6)), s.loud == 0);
        hits.push((icon, Press::Speaker));
        hits.push((track, Press::Loud(0)));
    } else {
        let text = "This computer has no sound";
        let wide = h.wide(Face::Plain, 13, text);
        h.text(w - edge - wide, h.by(36), Face::Plain, 13, text, solid(STOP), wide + 4);
    }

    let foot = Area::new(0, tall - h.by(FOOT), w, h.by(FOOT));
    h.on.put(foot, solid(PANEL));
    h.on.fill(Area::new(0, foot.y, w, 1), paint(EDGE, 26));
    let (at, long) = s.playing.as_ref().map_or((0, 0), |p| (p.at, p.long));
    let line = foot.y + h.by(24);
    let times = [clock(at), clock(long)];
    let room = h.by(54);
    let base = line + h.by(4);
    h.text(edge, base, Face::Plain, 12, &times[0], solid(SOFT), room);
    let wide = h.wide(Face::Plain, 12, &times[1]);
    h.text(w - edge - wide, base, Face::Plain, 12, &times[1], solid(SOFT), room);
    let track = Area::new(edge + room, line - h.by(12), w - 2 * (edge + room), h.by(24));
    if s.playing.is_some() {
        h.slider(track, at as f32 / long.max(1) as f32, same(s.over, Press::Place(0)), GLOW);
        hits.push((track, Press::Place(0)));
    } else {
        h.on.round(Area::new(track.x, line - h.by(2), track.w, h.by(4)), Corners::all(h.size(2)), solid(0x2B3247));
    }

    let middle = foot.y + h.by(72);
    let paused = s.playing.as_ref().is_none_or(|p| p.paused);
    let (big, small) = (h.by(46), h.by(34));
    let round = |cx: i32, r: i32| Area::new(cx - r / 2, middle - r / 2, r, r);
    let cx = w / 2;
    for (a, knob, press) in [
        (round(cx - h.by(56), small), Knob::Back, Press::Back),
        (round(cx, big), if paused { Knob::Play } else { Knob::Pause }, Press::Play),
        (round(cx + h.by(56), small), Knob::Next, Press::Next),
        (round(w - edge - small / 2, small), Knob::Stop, Press::Stop),
    ] {
        h.knob(a, knob, s.over == Some(press), press == Press::Play);
        hits.push((a, press));
    }
    let room = cx - h.by(92) - edge;
    match &s.playing {
        _ if !s.trouble.is_empty() => drop(h.text(edge, middle + h.by(5), Face::Plain, 13, &s.trouble, solid(STOP), room)),
        Some(p) => {
            let two = !p.words.is_empty();
            h.text(edge, middle + if two { -h.by(2) } else { h.by(5) }, Face::Strong, 14, &p.name, solid(INK), room);
            h.text(edge, middle + h.by(16), Face::Plain, 12, &p.words, solid(SOFT), room);
        }
        None => drop(h.text(edge, middle + h.by(5), Face::Plain, 13, "Click a song to hear it", solid(SOFT), room)),
    }
    hits
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::face::tests::picture;

    fn look(n: usize) -> Look {
        let rows = (0..n).map(|i| Row { name: format!("a song number {i}.wav"), about: "a song in trip".into(), seconds: Some(61 * i as u64) }).collect();
        let playing = Some(Playing { row: 1, name: "a song number 1.wav".into(), words: "The planet turns".into(), at: 30, long: 61, paused: false });
        Look { rows, chosen: 2, playing, bars: (0..20).map(|i| i % 9).collect(), loud: 7, speaks: true, ..Look::default() }
    }

    #[test]
    fn every_knob_can_be_pressed() {
        for (size, scale) in [((720, 520), 100u16), ((460, 320), 100), ((1080, 780), 150), ((1150, 800), 250)] {
            let mut s = look(40);
            let hits = picture(&format!("music-{}-{scale}", size.0), size, |on, writer| draw(on, writer, size, scale, &s));
            for want in [Press::Play, Press::Stop, Press::Back, Press::Next, Press::Speaker, Press::Row(1), Press::Bar] {
                let (a, _) = hits.iter().rev().find(|h| h.1 == want).unwrap_or_else(|| panic!("{want:?} {size:?}"));
                assert_eq!(press_at(&hits, a.x + a.w / 2, a.y + a.h / 2), Some(want), "{size:?} at {scale}");
            }
            for (press, most) in [(Press::Place(0), Press::Place(998)), (Press::Loud(0), Press::Loud(LOUDEST))] {
                let (a, _) = hits.iter().find(|h| h.1 == press).unwrap();
                assert_eq!(press_at(&hits, a.x, a.y + a.h / 2), Some(press));
                let end = press_at(&hits, a.right() - 1, a.y + a.h / 2).unwrap();
                assert!(end == most || matches!(end, Press::Place(990..)), "{end:?}");
            }
            for row in [0, 5, 39] {
                s.top = showing(row, s.top, size, scale);
                assert!((0..=lowest(40, size, scale)).contains(&s.top));
                let hits = picture("music-rows", size, |on, writer| draw(on, writer, size, scale, &s));
                let (a, _) = hits.iter().find(|h| h.1 == Press::Row(row)).unwrap();
                assert_eq!(a.h, (ROW * scale as i32 + 50) / 100, "row {row} is seen whole at {size:?}");
            }
        }
        picture("music-empty", (720, 520), |on, writer| draw(on, writer, (720, 520), 100, &Look::default()));
    }

    #[test]
    fn the_songs_that_come_along_can_be_played() {
        for (name, page) in BUILT_IN {
            let mut song = chorus::song::Song::written(page).unwrap_or_else(|e| panic!("{name}: {e}"));
            assert!((10..120).contains(&song.seconds()), "{name} takes {}", song.seconds());
            let mut out = Vec::new();
            while song.next(48_000, &mut out).unwrap() > 0 {}
            let loudest = out.chunks_exact(4).map(|b| f32::from_le_bytes(b.try_into().unwrap()).abs()).fold(0.0, f32::max);
            assert!((0.2..1.6).contains(&loudest), "{name}: {loudest}");
        }
    }

    #[test]
    fn times_are_written_like_on_a_player() {
        assert_eq!([clock(0), clock(61), clock(3599), clock(3661)], ["0:00", "1:01", "59:59", "1:01:01"]);
    }
}
