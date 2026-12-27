use crate::html::{Kind, Page, Style};
use alloc::collections::BTreeMap;
use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;
use canvas::path::round;
use canvas::{Face, Writer};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Ink {
    Text,
    Soft,
    Head,
    Link(u16),
}

#[derive(Clone, Debug, PartialEq)]
pub struct Piece {
    pub x: f32,
    pub wide: f32,
    pub face: Face,
    pub size: f32,
    pub ink: Ink,
    pub text: String,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Back {
    Clear,
    Code,
    Quote,
    Rule,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Row {
    pub y: i32,
    pub h: i32,
    pub base: i32,
    pub back: Back,
    pub pieces: Vec<Piece>,
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Flow {
    pub rows: Vec<Row>,
    pub tall: i32,
    pub names: BTreeMap<String, i32>,
}

fn words(text: &str) -> impl Iterator<Item = &str> {
    let mut rest = text;
    core::iter::from_fn(move || {
        if rest.is_empty() {
            return None;
        }
        let end = if rest.starts_with([' ', '\n']) { 1 } else { rest.find([' ', '\n']).unwrap_or(rest.len()) };
        let (word, more) = rest.split_at(end);
        rest = more;
        Some(word)
    })
}

struct Pen<'a, 'w> {
    writer: &'a Writer<'w>,
    flow: Flow,
    room: f32,
    left: f32,
    x: f32,
    size: f32,
    back: Back,
    pieces: Vec<Piece>,
}

impl Pen<'_, '_> {
    fn end_row(&mut self) {
        let size = self.pieces.iter().map(|p| p.size).fold(self.size, f32::max);
        let h = round(size * 1.5);
        let base = self.flow.tall + round(size * 1.08);
        let pieces = core::mem::take(&mut self.pieces);
        self.flow.rows.push(Row { y: self.flow.tall, h, base, back: self.back, pieces });
        self.flow.tall += h;
        self.x = self.left;
    }

    fn put(&mut self, word: &str, face: Face, size: f32, ink: Ink) {
        let wide = self.writer.wide(face, size, word);
        match self.pieces.last_mut().filter(|p| p.face == face && p.size == size && p.ink == ink) {
            Some(p) => {
                p.text.push_str(word);
                p.wide = self.x + wide - p.x;
            }
            None => self.pieces.push(Piece { x: self.x, wide, face, size, ink, text: word.into() }),
        }
        self.x += wide;
    }

    fn word(&mut self, word: &str, face: Face, size: f32, ink: Ink, keeps_spaces: bool) {
        if word == "\n" {
            return self.end_row();
        }
        if self.x + self.writer.wide(face, size, word) > self.room && self.x > self.left {
            self.end_row();
        }
        if word == " " && self.x <= self.left && !keeps_spaces {
            return;
        }
        let mut rest = word;
        while self.left + self.writer.wide(face, size, rest) > self.room {
            let next = rest.chars().next().map_or(0, char::len_utf8);
            let cut = self.writer.place(face, size, rest, self.room - self.left - size).max(next);
            if cut >= rest.len() {
                break;
            }
            self.put(&rest[..cut], face, size, ink);
            self.end_row();
            rest = &rest[cut..];
        }
        self.put(rest, face, size, ink);
    }
}

/// Places a page on rows of the given width.
pub fn lay(page: &Page, writer: &Writer<'_>, room: i32, scale: u16) -> Flow {
    let by = |v: f32| v * scale as f32 / 100.0;
    let mut pen = Pen { writer, flow: Flow::default(), room: room.max(40) as f32, left: 0.0, x: 0.0, size: by(16.0), back: Back::Clear, pieces: Vec::new() };
    let mut last = Kind::Text;
    for (i, b) in page.blocks.iter().enumerate() {
        let (size, head) = match b.kind {
            Kind::Heading(1) => (30.0, true),
            Kind::Heading(2) => (23.0, true),
            Kind::Heading(3) => (19.0, true),
            Kind::Heading(_) => (16.5, true),
            Kind::Code => (14.0, false),
            _ => (16.0, false),
        };
        let gap = match (last, b.kind) {
            _ if i == 0 => 0.0,
            (_, Kind::Heading(n)) => if n <= 2 { 24.0 } else { 16.0 },
            (Kind::Item(_), Kind::Item(_)) => 3.0,
            (Kind::Code, Kind::Code) | (Kind::Quote, Kind::Quote) => 0.0,
            _ => 11.0,
        };
        last = b.kind;
        pen.flow.tall += round(by(gap));
        for n in &b.names {
            pen.flow.names.entry(n.clone()).or_insert(pen.flow.tall);
        }
        pen.size = by(size);
        pen.back = match b.kind {
            Kind::Code => Back::Code,
            Kind::Quote => Back::Quote,
            Kind::Rule => Back::Rule,
            _ => Back::Clear,
        };
        pen.left = by(match b.kind {
            Kind::Item(deep) => 24.0 + 22.0 * deep as f32,
            Kind::Code | Kind::Quote => 14.0,
            _ => 0.0,
        }).min(pen.room / 2.0);
        pen.x = pen.left;
        if b.kind == Kind::Rule {
            pen.end_row();
            continue;
        }
        if !b.mark.is_empty() {
            let wide = writer.wide(Face::Plain, pen.size, &b.mark);
            pen.pieces.push(Piece { x: (pen.left - by(8.0) - wide).max(0.0), wide, face: Face::Plain, size: pen.size, ink: Ink::Soft, text: b.mark.clone() });
        }
        for r in &b.runs {
            let Style { strong, mono, soft, link } = r.style;
            let face = match (mono || b.kind == Kind::Code, strong || head) {
                (true, true) => Face::MonoStrong,
                (true, false) => Face::Mono,
                (false, true) => Face::Strong,
                (false, false) => Face::Plain,
            };
            let ink = match link {
                Some(n) => Ink::Link(n),
                None if head => Ink::Head,
                None if soft => Ink::Soft,
                None => Ink::Text,
            };
            for w in words(&r.text) {
                pen.word(w, face, pen.size, ink, b.kind == Kind::Code);
            }
        }
        if !pen.pieces.is_empty() {
            pen.end_row();
        }
    }
    pen.flow
}

/// The same page as rows of letters; each link is followed by its number.
pub fn letters(page: &Page, cols: usize) -> Vec<(bool, String)> {
    let cols = cols.max(20);
    let mut rows = Vec::new();
    let mut last = Kind::Text;
    for (i, b) in page.blocks.iter().enumerate() {
        let near = matches!((last, b.kind), (Kind::Item(_), Kind::Item(_)) | (Kind::Code, Kind::Code) | (Kind::Quote, Kind::Quote));
        if i > 0 && !near {
            rows.push((false, String::new()));
        }
        last = b.kind;
        let head = matches!(b.kind, Kind::Heading(_));
        let left = match b.kind {
            Kind::Item(deep) => 4 + 2 * deep as usize,
            Kind::Code | Kind::Quote => 2,
            _ => 0,
        };
        if b.kind == Kind::Rule {
            rows.push((false, "─".repeat(cols.min(40))));
            continue;
        }
        let mark = format!("{:>w$}", if b.mark.is_empty() { String::new() } else { format!("{} ", b.mark) }, w = left);
        let (mut row, mut wide) = (mark.clone(), mark.chars().count());
        let blank = " ".repeat(left);
        let start = left.max(wide);
        for (n, r) in b.runs.iter().enumerate() {
            let ends = r.style.link.filter(|l| b.runs.get(n + 1).is_none_or(|next| next.style.link != Some(*l)));
            let text = match ends {
                Some(l) => format!("{}[{}]", r.text.trim_end(), l + 1) + if r.text.ends_with(' ') { " " } else { "" },
                None => r.text.clone(),
            };
            for w in words(&text) {
                let long = w.chars().count();
                if w == "\n" || wide + long > cols && wide > start {
                    rows.push((head, core::mem::replace(&mut row, blank.clone())));
                    wide = left;
                    if w == "\n" {
                        continue;
                    }
                }
                if w == " " && wide <= start && b.kind != Kind::Code {
                    continue;
                }
                for c in w.chars() {
                    if wide >= cols {
                        rows.push((head, core::mem::replace(&mut row, blank.clone())));
                        wide = left;
                    }
                    row.push(c);
                    wide += 1;
                }
            }
        }
        rows.push((head, row));
    }
    rows.iter_mut().for_each(|r| r.1.truncate(r.1.trim_end().len()));
    rows
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::html::read;
    use canvas::{LETTERS, Letters};

    const PAGE: &str = "<h1>A heading that is long</h1><p>Some words and <a href=/a>a <b>link</b> of words</a> that go on for a while, <code>mono</code>.</p><ul><li>one<li>two</ul><pre>  x\n    y = 1</pre><hr><p id=end>averyveryveryverylongwordthatneverendsanddoesnotfitanywhere";

    #[test]
    fn rows_stay_within_the_width_and_in_order() {
        let writer = Writer::new(Letters::open(LETTERS).unwrap());
        for (room, scale) in [(700, 100), (200, 100), (90, 150), (1500, 200), (10, 100)] {
            let f = lay(&read(PAGE), &writer, room, scale);
            let mut y = 0;
            for r in &f.rows {
                assert!(r.y >= y && r.base > r.y && r.base < r.y + r.h);
                y = r.y + r.h;
                let widest = r.pieces.iter().map(|p| p.x + p.wide).fold(0.0, f32::max);
                assert!(widest <= room.max(40) as f32 + 34.0 * scale as f32 / 100.0, "{widest} in {room}: {r:?}");
            }
            assert_eq!(f.tall, y);
            assert!(f.names["end"] > 0);
            let all: String = f.rows.iter().flat_map(|r| &r.pieces).map(|p| p.text.replace(' ', "")).collect();
            assert!(all.contains("averyveryveryverylongwordthatneverendsanddoesnotfitanywhere") && all.contains("Someword"));
        }
    }

    #[test]
    fn letters_show_the_same_page() {
        let rows = letters(&read(PAGE), 30);
        assert!(rows[0].0 && !rows[2].0);
        let rows: Vec<String> = rows.into_iter().map(|r| r.1).collect();
        assert!(rows.iter().all(|r| r.chars().count() <= 30), "{rows:?}");
        assert_eq!(&rows[..8], ["A heading that is long", "", "Some words and a link of", "words[1] that go on for a", "while, mono.", "", "  • one", "  • two"]);
        assert_eq!(&rows[9..11], ["    x", "      y = 1"]);
    }
}
