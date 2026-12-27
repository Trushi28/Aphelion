use alloc::collections::VecDeque;
use alloc::string::String;
use alloc::vec;
use alloc::vec::Vec;

pub const INK: u32 = 0xDDE3F0;
pub const PAPER: u32 = 0x10131F;
const KEPT: usize = 2000;
const MOST_NUMBERS: usize = 16;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Cell {
    pub c: char,
    pub ink: u32,
    pub paper: u32,
    pub bold: bool,
    pub line: bool,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Pen {
    ink: Option<u32>,
    paper: Option<u32>,
    bold: bool,
    dim: bool,
    line: bool,
    turned: bool,
}

const PLAIN: Pen = Pen { ink: None, paper: None, bold: false, dim: false, line: false, turned: false };

fn mixed(a: u32, b: u32) -> u32 {
    (a >> 1 & 0x7F7F7F) + (b >> 1 & 0x7F7F7F)
}

impl Pen {
    fn cell(&self, c: char) -> Cell {
        let (ink, paper) = (self.ink.unwrap_or(INK), self.paper.unwrap_or(PAPER));
        let ink = if self.dim { mixed(ink, paper) } else { ink };
        let (ink, paper) = if self.turned { (paper, ink) } else { (ink, paper) };
        Cell { c, ink, paper, bold: self.bold, line: self.line }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum State {
    Text,
    Escape,
    Skip,
    Numbers,
    Words,
    WordsEnd,
}

/// A screen of letters that understands what text programs write.
pub struct Term {
    pub cols: usize,
    pub rows: usize,
    grid: Vec<Cell>,
    other: Option<(Vec<Cell>, usize, usize)>,
    past: VecDeque<Vec<Cell>>,
    pub x: usize,
    pub y: usize,
    wrap: bool,
    pen: Pen,
    kept: (usize, usize, Pen),
    top: usize,
    end: usize,
    state: State,
    numbers: Vec<u32>,
    mark: u8,
    words: String,
    bytes: Vec<u8>,
    boxes: bool,
    pub cursor: bool,
    pub far_arrows: bool,
    pub title: String,
    pub reply: Vec<u8>,
    changed: Vec<bool>,
}

const COLOURS: [u32; 16] = [
    0x2A3046, 0xF0717B, 0x7ED9A7, 0xE9C46A, 0x6EA8FF, 0xC792EA, 0x66D0D6, 0xC8D0E4, 0x5F6985, 0xFF8F98, 0x9DEBBF, 0xFFD98A, 0x93C0FF, 0xDDB1F7, 0x8FE6EA, 0xFFFFFF,
];

fn colour(n: u32) -> u32 {
    match n {
        0..16 => COLOURS[n as usize],
        16..232 => {
            let part = |v: u32| if v == 0 { 0 } else { 55 + v * 40 };
            let n = n - 16;
            part(n / 36) << 16 | part(n / 6 % 6) << 8 | part(n % 6)
        }
        _ => (8 + (n.min(255) - 232) * 10) * 0x010101,
    }
}

fn boxed(c: char) -> char {
    match c {
        'j' => '┘', 'k' => '┐', 'l' => '┌', 'm' => '└', 'n' => '┼', 'q' => '─', 't' => '├', 'u' => '┤', 'v' => '┴', 'w' => '┬', 'x' => '│', 'a' => '▒', '`' => '◆', '~' => '·',
        c => c,
    }
}

impl Term {
    pub fn new(cols: usize, rows: usize) -> Term {
        let (cols, rows) = (cols.max(2), rows.max(2));
        Term {
            cols,
            rows,
            grid: vec![PLAIN.cell(' '); cols * rows],
            other: None,
            past: VecDeque::new(),
            x: 0,
            y: 0,
            wrap: false,
            pen: PLAIN,
            kept: (0, 0, PLAIN),
            top: 0,
            end: rows,
            state: State::Text,
            numbers: Vec::new(),
            mark: 0,
            words: String::new(),
            bytes: Vec::new(),
            boxes: false,
            cursor: true,
            far_arrows: false,
            title: String::new(),
            reply: Vec::new(),
            changed: vec![true; rows],
        }
    }

    /// Gives the screen another size. Rows that no longer fit go into the past.
    pub fn resize(&mut self, cols: usize, rows: usize) {
        let (cols, rows) = (cols.max(2), rows.max(2));
        if self.other.is_some() || (cols, rows) == (self.cols, self.rows) {
            return;
        }
        let gone = (self.y + 1).saturating_sub(rows);
        let mut grid = vec![PLAIN.cell(' '); cols * rows];
        for y in 0..self.rows {
            let row = &self.grid[y * self.cols..(y + 1) * self.cols];
            if y < gone {
                self.past.push_back(row.to_vec());
            } else if y - gone < rows {
                let n = cols.min(self.cols);
                grid[(y - gone) * cols..(y - gone) * cols + n].copy_from_slice(&row[..n]);
            }
        }
        while self.past.len() > KEPT {
            self.past.pop_front();
        }
        (self.grid, self.cols, self.rows) = (grid, cols, rows);
        (self.x, self.y, self.wrap) = (self.x.min(cols - 1), self.y - gone, false);
        (self.top, self.end, self.kept) = (0, rows, (0, 0, PLAIN));
        self.changed = vec![true; rows];
    }

    pub fn past(&self) -> usize {
        self.past.len()
    }

    /// One row as it is seen when somebody looked `back` rows into the past.
    pub fn row(&self, y: usize, back: usize) -> &[Cell] {
        let back = back.min(self.past.len());
        if y < back { &self.past[self.past.len() - back + y] } else { &self.grid[(y - back) * self.cols..(y - back + 1) * self.cols] }
    }

    pub fn take_changed(&mut self) -> Vec<usize> {
        let rows = self.changed.iter().enumerate().filter(|c| *c.1).map(|c| c.0).collect();
        self.changed.fill(false);
        rows
    }

    pub fn is_blank(&self) -> bool {
        self.past.is_empty() && self.other.is_none() && self.grid.iter().all(|c| c.c == ' ' && c.paper == PAPER)
    }

    /// Whether a program that uses the whole screen is on it.
    pub fn on_other(&self) -> bool {
        self.other.is_some()
    }

    fn touch(&mut self, y: usize) {
        self.changed[y] = true;
    }

    fn clear(&mut self, from: usize, to: usize) {
        let blank = Pen { turned: false, line: false, ..self.pen }.cell(' ');
        self.grid[from..to].fill(blank);
        (from / self.cols..to.div_ceil(self.cols)).for_each(|y| self.changed[y] = true);
    }

    fn roll_up(&mut self, top: usize, n: usize) {
        let (cols, end) = (self.cols, self.end);
        let n = n.min(end - top);
        if top == 0 && end == self.rows && self.other.is_none() {
            for y in 0..n {
                self.past.push_back(self.grid[y * cols..(y + 1) * cols].to_vec());
            }
            while self.past.len() > KEPT {
                self.past.pop_front();
            }
        }
        self.grid.copy_within((top + n) * cols..end * cols, top * cols);
        self.clear((end - n) * cols, end * cols);
        (top..end).for_each(|y| self.changed[y] = true);
    }

    fn roll_down(&mut self, top: usize, n: usize) {
        let (cols, end) = (self.cols, self.end);
        let n = n.min(end - top);
        self.grid.copy_within(top * cols..(end - n) * cols, (top + n) * cols);
        self.clear(top * cols, (top + n) * cols);
        (top..end).for_each(|y| self.changed[y] = true);
    }

    fn go(&mut self, x: usize, y: usize) {
        self.touch(self.y);
        (self.x, self.y, self.wrap) = (x.min(self.cols - 1), y.min(self.rows - 1), false);
        self.touch(self.y);
    }

    fn down(&mut self) {
        if self.y + 1 == self.end {
            self.roll_up(self.top, 1);
        } else if self.y + 1 < self.rows {
            self.go(self.x, self.y + 1);
        }
        self.wrap = false;
    }

    fn put(&mut self, c: char) {
        if matches!(c, '\u{200B}'..='\u{200F}' | '\u{FE00}'..='\u{FE0F}' | '\u{0300}'..='\u{036F}') {
            return;
        }
        if self.wrap {
            self.x = 0;
            self.down();
        }
        let c = if self.boxes { boxed(c) } else { c };
        self.grid[self.y * self.cols + self.x] = self.pen.cell(c);
        self.touch(self.y);
        if self.x + 1 == self.cols { self.wrap = true } else { self.x += 1 }
    }

    pub fn write(&mut self, bytes: &[u8]) {
        for &b in bytes {
            if !self.bytes.is_empty() && self.state == State::Text {
                if b & 0xC0 == 0x80 {
                    self.bytes.push(b);
                    let need = match self.bytes[0] { 0xF0.. => 4, 0xE0.. => 3, _ => 2 };
                    if self.bytes.len() == need {
                        let c = core::str::from_utf8(&self.bytes).ok().and_then(|s| s.chars().next()).unwrap_or('\u{FFFD}');
                        self.bytes.clear();
                        self.put(c);
                    }
                    continue;
                }
                self.bytes.clear();
                self.put('\u{FFFD}');
            }
            self.byte(b);
        }
    }

    fn byte(&mut self, b: u8) {
        match self.state {
            State::Words => match b {
                0x07 => self.said(),
                0x1B => self.state = State::WordsEnd,
                _ if self.words.len() < 200 => self.words.push(b as char),
                _ => {}
            },
            State::WordsEnd => {
                self.said();
                if b != b'\\' {
                    self.state = State::Escape;
                    self.byte(b);
                }
            }
            _ if b == 0x1B => {
                self.state = State::Escape;
                self.numbers.clear();
                self.mark = 0;
            }
            _ if b < 0x20 => self.control(b),
            State::Text if b == 0x7F => {}
            State::Text if b < 0x80 => self.put(b as char),
            State::Text if b >= 0xC2 && b < 0xF5 => self.bytes.push(b),
            State::Text => self.put('\u{FFFD}'),
            State::Escape => self.escape(b),
            State::Skip => {
                if self.mark == b'(' {
                    self.boxes = b == b'0';
                }
                self.state = State::Text;
            }
            State::Numbers => match b {
                b'0'..=b'9' => {
                    if self.numbers.is_empty() {
                        self.numbers.push(0);
                    }
                    if let Some(n) = self.numbers.last_mut() {
                        *n = (*n * 10 + (b - b'0') as u32).min(99_999);
                    }
                }
                b';' | b':' => {
                    if self.numbers.is_empty() {
                        self.numbers.push(0);
                    }
                    if self.numbers.len() < MOST_NUMBERS {
                        self.numbers.push(0);
                    }
                }
                b'<'..=b'?' | b' '..=b'/' => self.mark = b,
                0x40..=0x7E => {
                    self.state = State::Text;
                    self.order(b);
                }
                _ => self.state = State::Text,
            },
        }
    }

    fn said(&mut self) {
        self.state = State::Text;
        if let Some((what, text)) = self.words.split_once(';') {
            if matches!(what, "0" | "2") {
                let bytes: Vec<u8> = text.chars().map(|c| c as u8).collect();
                self.title = String::from_utf8_lossy(&bytes).into_owned();
            }
        }
    }

    fn control(&mut self, b: u8) {
        match b {
            b'\r' => self.go(0, self.y),
            b'\n' | 0x0B | 0x0C => self.down(),
            0x08 => self.go(self.x.saturating_sub(1), self.y),
            b'\t' => self.go((self.x / 8 + 1) * 8, self.y),
            0x0E => self.boxes = true,
            0x0F => self.boxes = false,
            _ => {}
        }
    }

    fn escape(&mut self, b: u8) {
        self.state = State::Text;
        match b {
            b'[' => self.state = State::Numbers,
            b']' | b'P' | b'^' | b'_' => {
                self.words.clear();
                self.state = State::Words;
            }
            b'(' | b')' | b'*' | b'+' | b'#' | b'%' | b' ' => {
                self.mark = b;
                self.state = State::Skip;
            }
            b'7' => self.kept = (self.x, self.y, self.pen),
            b'8' => self.back(),
            b'D' => self.down(),
            b'E' => {
                self.x = 0;
                self.down();
            }
            b'M' if self.y == self.top => self.roll_down(self.top, 1),
            b'M' => self.go(self.x, self.y.saturating_sub(1)),
            b'c' => *self = Term { past: core::mem::take(&mut self.past), title: core::mem::take(&mut self.title), ..Term::new(self.cols, self.rows) },
            _ => {}
        }
    }

    fn back(&mut self) {
        let (x, y, pen) = self.kept;
        self.pen = pen;
        self.go(x, y);
    }

    fn number(&self, i: usize, or: u32) -> usize {
        self.numbers.get(i).copied().filter(|&n| n != 0).unwrap_or(or) as usize
    }

    fn order(&mut self, b: u8) {
        let n = self.number(0, 1);
        let (x, y, cols) = (self.x, self.y, self.cols);
        let line = y * cols;
        let asked = self.numbers.first().copied().unwrap_or(0);
        match (self.mark, b) {
            (b'?', b'h' | b'l') => {
                for mode in self.numbers.clone() {
                    self.mode(mode, b == b'h');
                }
            }
            (0, b'A') => self.go(x, y.saturating_sub(n).max(if y >= self.top { self.top } else { 0 })),
            (0, b'B' | b'e') => self.go(x, (y + n).min(if y < self.end { self.end - 1 } else { self.rows - 1 })),
            (0, b'C' | b'a') => self.go(x + n, y),
            (0, b'D') => self.go(x.saturating_sub(n), y),
            (0, b'E') => self.go(0, y + n),
            (0, b'F') => self.go(0, y.saturating_sub(n)),
            (0, b'G' | b'`') => self.go(n - 1, y),
            (0, b'd') => self.go(x, n - 1),
            (0, b'H' | b'f') => self.go(self.number(1, 1) - 1, n - 1),
            (0, b'J') => match asked {
                0 => self.clear(line + x, self.rows * cols),
                1 => self.clear(0, line + x + 1),
                2 => self.clear(0, self.rows * cols),
                _ => self.past.clear(),
            },
            (0, b'K') => match asked {
                0 => self.clear(line + x, line + cols),
                1 => self.clear(line, line + x + 1),
                _ => self.clear(line, line + cols),
            },
            (0, b'X') => self.clear(line + x, line + (x + n).min(cols)),
            (0, b'P') => {
                let n = n.min(cols - x);
                self.grid.copy_within(line + x + n..line + cols, line + x);
                self.clear(line + cols - n, line + cols);
            }
            (0, b'@') => {
                let n = n.min(cols - x);
                self.grid.copy_within(line + x..line + cols - n, line + x + n);
                self.clear(line + x, line + x + n);
            }
            (0, b'L') if (self.top..self.end).contains(&y) => self.roll_down(y, n),
            (0, b'M') if (self.top..self.end).contains(&y) => {
                let kept = core::mem::take(&mut self.past);
                self.roll_up(y, n);
                self.past = kept;
            }
            (0, b'S') => self.roll_up(self.top, n),
            (0, b'T') => self.roll_down(self.top, n),
            (0, b'r') => {
                let (top, end) = (n - 1, self.number(1, self.rows as u32).min(self.rows));
                if top + 1 < end {
                    (self.top, self.end) = (top, end);
                    self.go(0, 0);
                }
            }
            (0, b's') => self.kept = (x, y, self.pen),
            (0, b'u') => self.back(),
            (0, b'm') => self.paint(),
            (0, b'n') if asked == 6 => self.reply.extend_from_slice(alloc::format!("\x1b[{};{}R", y + 1, x + 1).as_bytes()),
            (0, b'n') if asked == 5 => self.reply.extend_from_slice(b"\x1b[0n"),
            (0, b'c') => self.reply.extend_from_slice(b"\x1b[?62;22c"),
            _ => {}
        }
    }

    fn mode(&mut self, mode: u32, on: bool) {
        match mode {
            1 => self.far_arrows = on,
            25 => {
                self.cursor = on;
                self.touch(self.y);
            }
            47 | 1047 | 1049 => {
                if on && self.other.is_none() {
                    self.other = Some((core::mem::take(&mut self.grid), self.x, self.y));
                    self.grid = vec![PLAIN.cell(' '); self.cols * self.rows];
                } else if let (false, Some((grid, x, y))) = (on, self.other.take_if(|_| !on)) {
                    self.grid = grid;
                    (self.top, self.end) = (0, self.rows);
                    self.go(x, y);
                }
                self.changed.fill(true);
            }
            _ => {}
        }
    }

    fn paint(&mut self) {
        if self.numbers.is_empty() {
            self.numbers.push(0);
        }
        let all = core::mem::take(&mut self.numbers);
        let mut i = 0;
        while i < all.len() {
            let p = &mut self.pen;
            match all[i] {
                0 => *p = PLAIN,
                1 => p.bold = true,
                2 => p.dim = true,
                4 => p.line = true,
                7 => p.turned = true,
                22 => (p.bold, p.dim) = (false, false),
                24 => p.line = false,
                27 => p.turned = false,
                n @ 30..=37 => p.ink = Some(colour(n - 30)),
                n @ 40..=47 => p.paper = Some(colour(n - 40)),
                n @ 90..=97 => p.ink = Some(colour(n - 82)),
                n @ 100..=107 => p.paper = Some(colour(n - 92)),
                39 => p.ink = None,
                49 => p.paper = None,
                which @ (38 | 48) => {
                    let c = match all.get(i + 1) {
                        Some(5) => {
                            i += 2;
                            all.get(i).map(|&n| colour(n))
                        }
                        Some(2) => {
                            let part = |k: usize| all.get(i + k).copied().unwrap_or(0).min(255);
                            let c = part(2) << 16 | part(3) << 8 | part(4);
                            i += 4;
                            Some(c)
                        }
                        _ => None,
                    };
                    if which == 38 { p.ink = c.or(p.ink) } else { p.paper = c.or(p.paper) }
                }
                _ => {}
            }
            i += 1;
        }
    }

    pub fn text(&self) -> String {
        let mut all = String::new();
        for y in 0..self.rows {
            let row: String = self.row(y, 0).iter().map(|c| c.c).collect();
            all.push_str(row.trim_end());
            all.push('\n');
        }
        all.truncate(all.trim_end().len());
        all
    }
}

/// What a key writes, the way text programs expect it.
pub fn key_bytes(sym: u16, letter: Option<char>, (shift, alt, ctrl): (bool, bool, bool), far_arrows: bool) -> Vec<u8> {
    let mut out = Vec::new();
    let one = |b: u8| if alt { vec![0x1B, b] } else { vec![b] };
    let (last, number) = match sym {
        1 => return one(b'\r'),
        2 => return one(if ctrl { 8 } else { 0x7F }),
        3 if shift => return b"\x1b[Z".to_vec(),
        3 => return one(b'\t'),
        4 => return one(0x1B),
        5..=10 => (b"ABDCHF"[sym as usize - 5], 0),
        11..=14 => (0, [5, 6, 2, 3][sym as usize - 11]),
        15..=18 => (b'P' + (sym - 15) as u8, 0),
        19..=26 => (0, [15, 17, 18, 19, 20, 21, 23, 24][sym as usize - 19]),
        _ => {
            let Some(c) = letter else { return out };
            if alt {
                out.push(0x1B);
            }
            if ctrl && c.is_ascii() {
                out.push(match c { ' ' => 0, '?' => 0x7F, c => c as u8 & 0x1F });
            } else {
                out.extend_from_slice(c.encode_utf8(&mut [0; 4]).as_bytes());
            }
            return out;
        }
    };
    let mods = 1 + shift as u8 + 2 * alt as u8 + 4 * ctrl as u8;
    if last != 0 && mods == 1 {
        return vec![0x1B, if far_arrows || (b'P'..=b'S').contains(&last) { b'O' } else { b'[' }, last];
    }
    out.extend_from_slice(b"\x1b[");
    out.extend_from_slice(alloc::format!("{}", if number == 0 { 1 } else { number }).as_bytes());
    if mods > 1 {
        out.extend_from_slice(&[b';', b'0' + mods]);
    }
    out.push(if last != 0 { last } else { b'~' });
    out
}

/// Takes one key off the front as letter, sign and held keys, or `None` when the rest of it has not come yet.
pub fn key_of(b: &mut Vec<u8>) -> Option<(u32, u16, u8)> {
    const CTRL: u8 = 2;
    let (k, n) = match *b.first()? {
        b'\r' | b'\n' => ((0, 1, 0), 1),
        0x7F | 8 => ((0, 2, 0), 1),
        b'\t' => ((0, 3, 0), 1),
        c @ 1..=26 => (((c - 1 + b'a') as u32, 0, CTRL), 1),
        0x1B if b.len() == 1 => ((0, 4, 0), 1),
        0x1B if matches!(b[1], b'[' | b'O') => {
            let end = b[2..].iter().position(|c| (0x40..=0x7E).contains(c))? + 2;
            let held = if b[2..end].ends_with(b";5") { CTRL } else { 0 };
            let sym = match (b[end], b[2]) {
                (b'A', _) => 5,
                (b'B', _) => 6,
                (b'C', _) => 8,
                (b'D', _) => 7,
                (b'H', _) => 9,
                (b'F', _) => 10,
                (b'~', b'5') => 11,
                (b'~', b'6') => 12,
                (b'~', b'2') => 13,
                (b'~', b'3') => 14,
                _ => 0,
            };
            ((0, sym, held), end + 1)
        }
        0x1B => ((0, 4, 0), 1),
        c if c < 0x20 => ((0, 0, 0), 1),
        lead => {
            let long = match lead { 0xF0.. => 4, 0xE0.. => 3, 0xC0.. => 2, _ => 1 };
            let c = core::str::from_utf8(b.get(..long)?).ok().and_then(|s| s.chars().next());
            ((c.map_or(0, |c| c as u32), 0, 0), long)
        }
    };
    b.drain(..n);
    Some(k)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn shown(cols: usize, rows: usize, text: &str) -> Term {
        let mut t = Term::new(cols, rows);
        t.write(text.as_bytes());
        t
    }

    #[test]
    fn text_wraps_and_rolls_into_the_past() {
        let t = shown(5, 3, "abcdefg\r\nhi\r\njkl\r\nmn");
        assert_eq!((t.text().as_str(), t.past()), ("hi\njkl\nmn", 2));
        assert_eq!(t.row(0, 1).iter().map(|c| c.c).collect::<String>(), "fg   ");
        assert_eq!(shown(5, 3, "abcde\r\nx").text(), "abcde\nx");
    }

    #[test]
    fn the_cursor_goes_where_it_is_sent() {
        assert_eq!(shown(8, 3, "\x1b[2;3Hx\x1b[Ay\x1b[1Gz\x1b[3dw").text(), "z  y\n  x\n w");
        assert_eq!(shown(8, 4, "a\r\nb\r\nc\r\nd\x1b[2;3r\x1b[3;1H\nX\x1b[r").text(), "a\nc\nX\nd");
        assert_eq!(shown(8, 4, "a\r\nb\r\nc\x1b[2;1H\x1b[L!").text(), "a\n!\nb\nc");
        assert_eq!(shown(8, 2, "abcdef\x1b[1;3H\x1b[2P").text(), "abef");
        assert_eq!(shown(8, 2, "abcdef\x1b[1;3H\x1b[2@").text(), "ab  cdef");
    }

    #[test]
    fn colours_and_the_other_screen() {
        let t = shown(9, 2, "\x1b[1;31mr\x1b[0;38;2;1;2;3mg\x1b[48;5;16;7mb\x1b[mn");
        let row = t.row(0, 0);
        assert!(row[0].bold && row[0].ink == COLOURS[1] && row[1].ink == 0x010203);
        assert_eq!((row[2].ink, row[2].paper, row[3].ink), (0, 0x010203, INK));
        let mut t = shown(9, 2, "old\x1b[?1049h\x1b[Hnew");
        assert_eq!(t.text(), "new");
        t.write(b"\x1b[?1049l!");
        assert_eq!(t.text(), "old!");
    }

    #[test]
    fn questions_titles_and_boxes() {
        let mut t = shown(9, 3, "\x1b]0;a title\x07ab\x1b[6n\x1b(0qx\x1b(B\x1b]2;caf\u{e9}\x1b\\");
        assert_eq!((t.title.as_str(), core::mem::take(&mut t.reply)), ("café", b"\x1b[1;3R".to_vec()));
        assert_eq!(t.text(), "ab─│");
        assert_eq!(shown(9, 2, "a\u{301}é₹").text(), "aé₹");
    }

    #[test]
    fn keys_write_what_programs_expect() {
        let none = (false, false, false);
        assert_eq!(key_bytes(5, None, none, false), b"\x1b[A");
        assert_eq!(key_bytes(5, None, none, true), b"\x1bOA");
        assert_eq!(key_bytes(7, None, (false, false, true), false), b"\x1b[1;5D");
        assert_eq!(key_bytes(14, None, none, false), b"\x1b[3~");
        assert_eq!(key_bytes(15, None, none, false), b"\x1bOP");
        assert_eq!(key_bytes(0, Some('c'), (false, false, true), false), [3]);
        assert_eq!(key_bytes(0, Some('é'), (false, true, false), false), "\x1bé".as_bytes());
        assert!(key_bytes(0, None, none, false).is_empty() && key_bytes(26, None, none, false) == b"\x1b[24~");
    }

    #[test]
    fn another_size_keeps_what_was_written() {
        let mut t = Term::new(20, 5);
        for i in 0..5 {
            t.write(format!("{}row {i}", if i == 0 { "" } else { "\r\n" }).as_bytes());
        }
        t.resize(30, 3);
        assert_eq!((t.text().trim_end(), t.past(), t.x, t.y), ("row 2\nrow 3\nrow 4", 2, 5, 2));
        assert_eq!(t.row(0, 2)[..5].iter().map(|c| c.c).collect::<String>(), "row 0");
        t.resize(4, 6);
        assert_eq!((t.text().trim_end(), t.x, t.y), ("row\nrow\nrow", 3, 2));
        t.write(b"\x1b[?1049h");
        t.resize(80, 24);
        assert_eq!((t.cols, t.rows), (4, 6));
        t.write(b"\x1b[?1049l\x1b[6;1Hend\r\n");
        assert_eq!(t.past(), 3);
    }

    #[test]
    fn random_bytes_never_break_it() {
        let mut state = 0x1234_5678_9ABC_DEF1u64;
        let mut next = |n: u64| {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            state % n
        };
        let good = b"\x1b[0123456789;;;?hlHJKLMPXSTr@mABCDEFGdnsu()0B78cDEM]\x07\\ \r\n\t\x08xyz\xC3\xA9\xE2\x82\xB9";
        for size in [(2, 2), (9, 4), (80, 25)] {
            let mut t = Term::new(size.0, size.1);
            for _ in 0..200_000 {
                let b = if next(9) == 0 { next(256) as u8 } else { good[next(good.len() as u64) as usize] };
                t.write(&[b]);
                assert!(t.x < t.cols && t.y < t.rows && t.top < t.end && t.end <= t.rows && t.past() <= KEPT);
                t.reply.clear();
                if next(5000) == 0 {
                    t.resize(2 + next(100) as usize, 2 + next(50) as usize);
                }
            }
        }
    }
}
