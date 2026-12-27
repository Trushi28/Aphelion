use crate::{DAMAGED, Picture, Read, STRANGE, inflate, seen_through, sized, solid};
use alloc::vec::Vec;

fn word(b: &[u8]) -> usize {
    b.iter().take(4).fold(0, |n, &b| n << 8 | b as usize)
}

struct Head {
    w: usize,
    h: usize,
    depth: usize,
    colour: u8,
    laced: bool,
}

impl Head {
    fn parts(&self) -> usize {
        match self.colour {
            2 => 3,
            4 => 2,
            6 => 4,
            _ => 1,
        }
    }

    fn row(&self, w: usize) -> usize {
        (w * self.depth * self.parts()).div_ceil(8)
    }
}

const PASSES: [(usize, usize, usize, usize); 7] = [(0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2)];

fn unfilter(kind: u8, row: &mut [u8], above: &[u8], step: usize) -> Read<()> {
    for i in 0..row.len() {
        let left = if i >= step { row[i - step] } else { 0 };
        let corner = if i >= step { above[i - step] } else { 0 };
        let up = above[i];
        let guess = match kind {
            0 => return Ok(()),
            1 => left,
            2 => up,
            3 => ((left as u16 + up as u16) / 2) as u8,
            4 => {
                let (a, b, c) = (left as i16, up as i16, corner as i16);
                let (pa, pb, pc) = ((b - c).abs(), (a - c).abs(), (a + b - 2 * c).abs());
                if pa <= pb && pa <= pc { left } else if pb <= pc { up } else { corner }
            }
            _ => return Err(DAMAGED),
        };
        row[i] = row[i].wrapping_add(guess);
    }
    Ok(())
}

struct Colours<'a> {
    head: &'a Head,
    palette: &'a [u8],
    clear: &'a [u8],
}

impl Colours<'_> {
    fn at(&self, row: &[u8], x: usize) -> Read<u32> {
        let h = self.head;
        let part = |k: usize| -> u8 {
            let i = x * h.parts() + k;
            match h.depth {
                8 => row[i],
                16 => row[i * 2],
                d => row[i * d / 8] >> (8 - d - i * d % 8) & ((1 << d) - 1) as u8,
            }
        };
        let whole = |k: usize| if h.depth == 16 { let i = (x * h.parts() + k) * 2; (row[i] as u16) << 8 | row[i + 1] as u16 } else { part(k) as u16 };
        let hidden = |parts: usize| self.clear.len() >= parts * 2 && (0..parts).all(|k| (self.clear[k * 2] as u16) << 8 | self.clear[k * 2 + 1] as u16 == whole(k));
        Ok(match h.colour {
            0 => {
                let v = if h.depth < 8 { (part(0) as u16 * 255 / ((1 << h.depth) - 1)) as u8 } else { part(0) };
                if hidden(1) { 0 } else { solid(v, v, v) }
            }
            2 => if hidden(3) { 0 } else { solid(part(0), part(1), part(2)) },
            3 => {
                let i = part(0) as usize;
                let c = self.palette.get(i * 3..i * 3 + 3).ok_or(DAMAGED)?;
                seen_through(c[0], c[1], c[2], self.clear.get(i).copied().unwrap_or(255))
            }
            4 => seen_through(part(0), part(0), part(0), part(1)),
            _ => seen_through(part(0), part(1), part(2), part(3)),
        })
    }
}

pub fn read(mut b: &[u8]) -> Read<Picture> {
    let (mut head, mut data, mut palette, mut clear): (Option<Head>, Vec<u8>, &[u8], &[u8]) = (None, Vec::new(), &[], &[]);
    while b.len() >= 12 {
        let n = word(b);
        let name = &b[4..8];
        let Some(body) = b.get(8..n.saturating_add(8)) else { break };
        match name {
            b"IHDR" => {
                if body.len() != 13 || body[10] != 0 || body[11] != 0 {
                    return Err(DAMAGED);
                }
                let h = Head { w: word(body), h: word(&body[4..]), depth: body[8] as usize, colour: body[9], laced: body[12] == 1 };
                let fits = match h.colour {
                    0 => matches!(h.depth, 1 | 2 | 4 | 8 | 16),
                    3 => matches!(h.depth, 1 | 2 | 4 | 8),
                    2 | 4 | 6 => matches!(h.depth, 8 | 16),
                    _ => false,
                };
                if !fits || body[12] > 1 {
                    return Err(STRANGE);
                }
                sized(h.w, h.h)?;
                head = Some(h);
            }
            b"PLTE" => palette = body,
            b"tRNS" => clear = body,
            b"IDAT" => data.extend_from_slice(body),
            b"IEND" => break,
            _ => {}
        }
        b = b.get(n + 12..).unwrap_or(&[]);
    }
    let head = head.ok_or(DAMAGED)?;
    let whole = [(0, 0, 1, 1)];
    let passes: &[(usize, usize, usize, usize)] = if head.laced { &PASSES } else { &whole };
    let size = |&(x, y, dx, dy): &(usize, usize, usize, usize)| (head.w.saturating_sub(x).div_ceil(dx), head.h.saturating_sub(y).div_ceil(dy));
    let need: usize = passes.iter().map(size).filter(|s| s.0 > 0).map(|(w, h)| (head.row(w) + 1) * h).sum();
    let body = data.get(2..).ok_or(DAMAGED)?;
    if data[0] & 15 != 8 || data[1] & 32 != 0 {
        return Err(DAMAGED);
    }
    let mut bytes = inflate(body, need)?;
    if bytes.len() < need {
        return Err(DAMAGED);
    }
    let mut picture = Picture { w: head.w, h: head.h, pixels: alloc::vec![0; sized(head.w, head.h)?] };
    let colours = Colours { head: &head, palette, clear };
    let step = (head.depth * head.parts()).div_ceil(8);
    let mut rest = &mut bytes[..];
    for pass in passes {
        let (w, h) = size(pass);
        if w == 0 {
            continue;
        }
        let mut above = alloc::vec![0u8; head.row(w)];
        for y in 0..h {
            let (line, more) = rest.split_at_mut(head.row(w) + 1);
            rest = more;
            let (kind, row) = line.split_at_mut(1);
            unfilter(kind[0], row, &above, step)?;
            let to = &mut picture.pixels[(pass.1 + y * pass.3) * head.w..][..head.w];
            for x in 0..w {
                to[pass.0 + x * pass.2] = colours.at(row, x)?;
            }
            above.copy_from_slice(row);
        }
    }
    Ok(picture)
}
