use crate::{DAMAGED, Picture, Read, STRANGE, seen_through, sized, solid};
use alloc::vec::Vec;

pub fn read(b: &[u8]) -> Read<Picture> {
    let word = |at: usize| b.get(at..at + 4).map(|v| u32::from_le_bytes([v[0], v[1], v[2], v[3]])).ok_or(DAMAGED);
    let half = |at: usize| b.get(at..at + 2).map(|v| u16::from_le_bytes([v[0], v[1]])).ok_or(DAMAGED);
    let (from, head) = (word(10)? as usize, word(14)? as usize);
    if head < 40 {
        return Err(STRANGE);
    }
    let (w, tall) = (word(18)? as i32, word(22)? as i32);
    let (bits, packed) = (half(28)? as usize, word(30)?);
    if w <= 0 || tall == 0 || tall == i32::MIN {
        return Err(DAMAGED);
    }
    if !matches!(bits, 1 | 4 | 8 | 24 | 32) || !(packed == 0 || packed == 3 && bits == 32) {
        return Err(STRANGE);
    }
    let (w, h) = (w as usize, tall.unsigned_abs() as usize);
    let n = sized(w, h)?;
    let named = if bits > 8 { 0 } else { match word(46)? as usize { 0 => 1 << bits, n => n.min(256) } };
    let names = b.get(14 + head..14 + head + named * 4).ok_or(DAMAGED)?;
    let line = (w * bits).div_ceil(32) * 4;
    if b.len() < from + line * h {
        return Err(DAMAGED);
    }
    let mut pixels = Vec::with_capacity(n);
    let see = packed == 3 && head >= 56 && word(66)? == 0xFF00_0000;
    if packed == 3 && (word(54)?, word(58)?, word(62)?) != (0xFF_0000, 0xFF00, 0xFF) {
        return Err(STRANGE);
    }
    for y in 0..h {
        let at = from + line * if tall > 0 { h - 1 - y } else { y };
        let row = b.get(at..at + line).ok_or(DAMAGED)?;
        for x in 0..w {
            pixels.push(match bits {
                24 => solid(row[x * 3 + 2], row[x * 3 + 1], row[x * 3]),
                32 if see => seen_through(row[x * 4 + 2], row[x * 4 + 1], row[x * 4], row[x * 4 + 3]),
                32 => solid(row[x * 4 + 2], row[x * 4 + 1], row[x * 4]),
                _ => {
                    let i = (row[x * bits / 8] >> (8 - bits - x * bits % 8)) as usize & ((1 << bits) - 1);
                    let c = names.get(i * 4..i * 4 + 4).ok_or(DAMAGED)?;
                    solid(c[2], c[1], c[0])
                }
            });
        }
    }
    Ok(Picture { w, h, pixels })
}
