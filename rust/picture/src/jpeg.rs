use crate::{DAMAGED, Picture, Read, STRANGE, sized, solid};
use alloc::vec::Vec;

const ZIGZAG: [u8; 64] = [
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55,
    62, 63,
];

#[derive(Clone)]
struct Code {
    most: [i32; 17],
    first: [i32; 17],
    index: [usize; 17],
    symbol: Vec<u8>,
}

impl Code {
    fn new(count: &[u8], symbol: &[u8]) -> Read<Code> {
        let mut c = Code { most: [-1; 17], first: [0; 17], index: [0; 17], symbol: symbol.to_vec() };
        let (mut code, mut at) = (0i32, 0usize);
        for l in 1..17 {
            let n = count[l - 1] as i32;
            c.first[l] = code;
            c.index[l] = at;
            code += n;
            at += n as usize;
            if code > 1 << l {
                return Err(DAMAGED);
            }
            if n > 0 {
                c.most[l] = code - 1;
            }
            code <<= 1;
        }
        Ok(c)
    }
}

struct Bits<'a> {
    from: &'a [u8],
    at: usize,
    held: u32,
    count: u32,
}

impl Bits<'_> {
    /// After the end of the data come zeros, so a file that was cut short still shows its first part.
    fn bit(&mut self) -> i32 {
        if self.count == 0 {
            self.held = match (self.from.get(self.at), self.from.get(self.at + 1)) {
                (Some(0xFF), Some(0)) => {
                    self.at += 2;
                    0xFF
                }
                (Some(0xFF), _) | (None, _) => 0,
                (Some(&b), _) => {
                    self.at += 1;
                    b as u32
                }
            };
            self.count = 8;
        }
        self.count -= 1;
        (self.held >> self.count & 1) as i32
    }

    fn number(&mut self, n: u8) -> i32 {
        let v = (0..n).fold(0, |v, _| v << 1 | self.bit());
        if n > 0 && v < 1 << (n - 1) { v - (1 << n) + 1 } else { v }
    }

    fn read(&mut self, c: &Code) -> Read<u8> {
        let mut code = 0;
        for l in 1..17 {
            code = code << 1 | self.bit();
            if c.most[l] >= code && code >= c.first[l] {
                return c.symbol.get(c.index[l] + (code - c.first[l]) as usize).copied().ok_or(DAMAGED);
            }
        }
        Err(DAMAGED)
    }

    fn ended(&self) -> bool {
        self.at >= self.from.len()
    }

    fn restart(&mut self) {
        self.count = 0;
        while self.at + 1 < self.from.len() {
            if self.from[self.at] == 0xFF && matches!(self.from[self.at + 1], 0xD0..=0xD7) {
                self.at += 2;
                return;
            }
            if self.from[self.at] == 0xFF && !matches!(self.from[self.at + 1], 0 | 0xFF) {
                return;
            }
            self.at += 1;
        }
    }
}

#[derive(Clone, Default)]
struct Part {
    id: u8,
    across: usize,
    down: usize,
    amounts: usize,
    dc: usize,
    ac: usize,
    last: i32,
    line: usize,
    seen: Vec<u8>,
}

/// One direction of the inverse cosine transform, in whole numbers with 12 bits after the point.
fn turn(v: [i64; 8]) -> [i64; 8] {
    const C: [i64; 8] = [4096, 4017, 3784, 3406, 2896, 2276, 1567, 799];
    let half = (v[0] + v[4]) * C[4];
    let less = (v[0] - v[4]) * C[4];
    let (a, b) = (v[2] * C[2] + v[6] * C[6], v[2] * C[6] - v[6] * C[2]);
    let even = [half + a, less + b, less - b, half - a];
    let odd = [
        v[1] * C[1] + v[3] * C[3] + v[5] * C[5] + v[7] * C[7],
        v[1] * C[3] - v[3] * C[7] - v[5] * C[1] - v[7] * C[5],
        v[1] * C[5] - v[3] * C[1] + v[5] * C[7] + v[7] * C[3],
        v[1] * C[7] - v[3] * C[5] + v[5] * C[3] - v[7] * C[1],
    ];
    core::array::from_fn(|i| if i < 4 { even[i] + odd[i] } else { even[7 - i] - odd[7 - i] })
}

fn block(from: &[i32; 64], to: &mut [u8], line: usize) {
    let mut rows = [[0i64; 8]; 8];
    for (y, row) in rows.iter_mut().enumerate() {
        *row = turn(core::array::from_fn(|x| from[y * 8 + x] as i64));
    }
    for x in 0..8 {
        let column = turn(core::array::from_fn(|y| rows[y][x]));
        for (y, v) in column.iter().enumerate() {
            to[y * line + x] = ((v + (1 << 25) >> 26) + 128).clamp(0, 255) as u8;
        }
    }
}

struct Frame {
    w: usize,
    h: usize,
    parts: Vec<Part>,
}

fn frame(b: &[u8]) -> Read<Frame> {
    if b.len() < 6 || b[0] != 8 {
        return Err(STRANGE);
    }
    let two = |at: usize| (b[at] as usize) << 8 | b[at + 1] as usize;
    let (h, w, n) = (two(1), two(3), b[5] as usize);
    sized(w, h)?;
    if n != 1 && n != 3 {
        return Err(STRANGE);
    }
    let mut parts = Vec::new();
    for p in b.get(6..6 + n * 3).ok_or(DAMAGED)?.chunks_exact(3) {
        let (across, down) = ((p[1] >> 4) as usize, (p[1] & 15) as usize);
        if !matches!(across, 1 | 2 | 4) || !matches!(down, 1 | 2 | 4) || p[2] > 3 {
            return Err(DAMAGED);
        }
        parts.push(Part { id: p[0], across, down, amounts: p[2] as usize, ..Part::default() });
    }
    if n == 1 {
        (parts[0].across, parts[0].down) = (1, 1);
    }
    Ok(Frame { w, h, parts })
}

struct Tables {
    amounts: [[i32; 64]; 4],
    dc: [Option<Code>; 4],
    ac: [Option<Code>; 4],
    every: usize,
}

impl Tables {
    fn amounts(&mut self, mut b: &[u8]) -> Read<()> {
        while let [head, rest @ ..] = b {
            let (wide, to) = (head >> 4 != 0, (head & 15) as usize);
            let size = if wide { 128 } else { 64 };
            let body = rest.get(..size).ok_or(DAMAGED)?;
            let table = self.amounts.get_mut(to).ok_or(DAMAGED)?;
            for (i, &at) in ZIGZAG.iter().enumerate() {
                table[at as usize] = if wide { (body[i * 2] as i32) << 8 | body[i * 2 + 1] as i32 } else { body[i] as i32 };
            }
            b = &rest[size..];
        }
        Ok(())
    }

    fn codes(&mut self, mut b: &[u8]) -> Read<()> {
        while let [head, rest @ ..] = b {
            let count = rest.get(..16).ok_or(DAMAGED)?;
            let n = count.iter().map(|&n| n as usize).sum::<usize>();
            let code = Code::new(count, rest.get(16..16 + n).ok_or(DAMAGED)?)?;
            let to = if head >> 4 == 0 { &mut self.dc } else { &mut self.ac };
            *to.get_mut((head & 15) as usize).ok_or(DAMAGED)? = Some(code);
            b = &rest[16 + n..];
        }
        Ok(())
    }
}

fn scan(f: &mut Frame, t: &Tables, head: &[u8], data: &[u8]) -> Read<Picture> {
    let n = *head.first().ok_or(DAMAGED)? as usize;
    if n != f.parts.len() {
        return Err(STRANGE);
    }
    for p in head.get(1..1 + n * 2).ok_or(DAMAGED)?.chunks_exact(2) {
        let part = f.parts.iter_mut().find(|q| q.id == p[0]).ok_or(DAMAGED)?;
        (part.dc, part.ac) = ((p[1] >> 4) as usize, (p[1] & 15) as usize);
    }
    let (most_across, most_down) = f.parts.iter().fold((1, 1), |m, p| (p.across.max(m.0), p.down.max(m.1)));
    let (across, down) = (f.w.div_ceil(8 * most_across), f.h.div_ceil(8 * most_down));
    for p in &mut f.parts {
        p.line = across * p.across * 8;
        p.seen = alloc::vec![128; p.line * down * p.down * 8];
    }
    let mut bits = Bits { from: data, at: 0, held: 0, count: 0 };
    'all: for at in 0..across * down {
        if t.every > 0 && at > 0 && at % t.every == 0 {
            bits.restart();
            f.parts.iter_mut().for_each(|p| p.last = 0);
        }
        if bits.ended() {
            break 'all;
        }
        for p in &mut f.parts {
            let dc = t.dc.get(p.dc).and_then(|c| c.as_ref()).ok_or(DAMAGED)?;
            let ac = t.ac.get(p.ac).and_then(|c| c.as_ref()).ok_or(DAMAGED)?;
            let amounts = &t.amounts[p.amounts];
            for k in 0..p.across * p.down {
                let mut v = [0i32; 64];
                let size = bits.read(dc)?;
                if size > 11 {
                    return Err(DAMAGED);
                }
                p.last = (p.last + bits.number(size)).clamp(-32768, 32767);
                v[0] = p.last * amounts[0];
                let mut i = 1;
                while i < 64 {
                    let s = bits.read(ac)?;
                    let (skip, size) = ((s >> 4) as usize, s & 15);
                    if size == 0 {
                        if skip < 15 {
                            break;
                        }
                        i += 16;
                        continue;
                    }
                    i += skip;
                    let to = *ZIGZAG.get(i).ok_or(DAMAGED)? as usize;
                    v[to] = bits.number(size) * amounts[to];
                    i += 1;
                }
                let (x, y) = (at % across * p.across + k % p.across, at / across * p.down + k / p.across);
                block(&v, &mut p.seen[y * 8 * p.line + x * 8..], p.line);
            }
        }
    }
    let mut pixels = Vec::with_capacity(f.w * f.h);
    for y in 0..f.h {
        let row = |p: &Part| y * p.down / most_down * p.line;
        let starts: Vec<usize> = f.parts.iter().map(row).collect();
        for x in 0..f.w {
            let v = |i: usize| f.parts[i].seen[starts[i] + x * f.parts[i].across / most_across] as i32;
            pixels.push(if n == 1 {
                solid(v(0) as u8, v(0) as u8, v(0) as u8)
            } else {
                let (l, b, r) = (v(0) << 16, v(1) - 128, v(2) - 128);
                let c = |v: i32| ((v + (1 << 15)) >> 16).clamp(0, 255) as u8;
                solid(c(l + 91881 * r), c(l - 22554 * b - 46802 * r), c(l + 116130 * b))
            });
        }
    }
    Ok(Picture { w: f.w, h: f.h, pixels })
}

pub fn read(mut b: &[u8]) -> Read<Picture> {
    let mut t = Tables { amounts: [[1; 64]; 4], dc: [const { None }; 4], ac: [const { None }; 4], every: 0 };
    let mut f = None;
    loop {
        let from = b.iter().position(|&c| c == 0xFF).ok_or(DAMAGED)?;
        b = &b[from + 1..];
        let kind = *b.first().ok_or(DAMAGED)?;
        if matches!(kind, 0 | 0x01 | 0xD0..=0xD8 | 0xFF) {
            continue;
        }
        let n = b.get(1..3).map(|n| (n[0] as usize) << 8 | n[1] as usize).filter(|&n| n >= 2).ok_or(DAMAGED)?;
        let body = b.get(3..n + 1).ok_or(DAMAGED)?;
        let rest = &b[n + 1..];
        match kind {
            0xC0 | 0xC1 => f = Some(frame(body)?),
            0xC2 | 0xC3 | 0xC5..=0xC7 | 0xC9..=0xCB | 0xCD..=0xCF => return Err(STRANGE),
            0xC4 => t.codes(body)?,
            0xDB => t.amounts(body)?,
            0xDD => t.every = body.get(..2).map(|v| (v[0] as usize) << 8 | v[1] as usize).ok_or(DAMAGED)?,
            0xDA => return scan(f.as_mut().ok_or(DAMAGED)?, &t, body, rest),
            0xD9 => return Err(DAMAGED),
            _ => {}
        }
        b = rest;
    }
}
