use crate::{DAMAGED, Read, TOO_BIG};
use alloc::vec::Vec;

const FAST: u32 = 9;

struct Bits<'a> {
    from: &'a [u8],
    at: usize,
    held: u64,
    count: u32,
}

impl Bits<'_> {
    fn fill(&mut self) {
        while self.count <= 56 {
            let Some(&b) = self.from.get(self.at) else { return };
            self.held |= (b as u64) << self.count;
            self.at += 1;
            self.count += 8;
        }
    }

    fn take(&mut self, n: u32) -> Read<u32> {
        if self.count < n {
            self.fill();
            if self.count < n {
                return Err(DAMAGED);
            }
        }
        let v = self.held & ((1 << n) - 1);
        self.held >>= n;
        self.count -= n;
        Ok(v as u32)
    }
}

struct Code {
    fast: Vec<u16>,
    count: [u16; 16],
    symbol: Vec<u16>,
}

impl Code {
    fn new(lengths: &[u8]) -> Read<Code> {
        let mut count = [0u16; 16];
        lengths.iter().for_each(|&l| count[l as usize] += 1);
        count[0] = 0;
        let (mut left, mut first, mut next) = (1i32, [0u16; 16], [0u32; 16]);
        let mut code = 0u32;
        for l in 1..16 {
            left = left * 2 - count[l] as i32;
            if left < 0 {
                return Err(DAMAGED);
            }
            first[l] = first[l - 1] + count[l - 1];
            code = (code + count[l - 1] as u32) << 1;
            next[l] = code;
        }
        let mut symbol = alloc::vec![0u16; lengths.len()];
        let mut fast = alloc::vec![0u16; 1 << FAST];
        for (s, &l) in lengths.iter().enumerate().filter(|(_, l)| **l != 0) {
            let l = l as usize;
            symbol[first[l] as usize] = s as u16;
            first[l] += 1;
            if l as u32 <= FAST {
                let from = (next[l] << (32 - l)).reverse_bits() as usize;
                for at in (from..1 << FAST).step_by(1 << l) {
                    fast[at] = (s as u16) << 4 | l as u16;
                }
            }
            next[l] += 1;
        }
        Ok(Code { fast, count, symbol })
    }

    fn read(&self, bits: &mut Bits<'_>) -> Read<usize> {
        if bits.count < 15 {
            bits.fill();
        }
        let hit = self.fast[bits.held as usize & ((1 << FAST) - 1)];
        if hit != 0 && (hit & 15) as u32 <= bits.count {
            bits.held >>= hit & 15;
            bits.count -= (hit & 15) as u32;
            return Ok((hit >> 4) as usize);
        }
        let (mut code, mut first, mut index) = (0i32, 0i32, 0i32);
        for l in 1..16 {
            code |= bits.take(1)? as i32;
            let n = self.count[l] as i32;
            if code - n < first {
                return self.symbol.get((index + code - first) as usize).map(|&s| s as usize).ok_or(DAMAGED);
            }
            index += n;
            first = (first + n) << 1;
            code <<= 1;
        }
        Err(DAMAGED)
    }
}

fn tables(bits: &mut Bits<'_>) -> Read<(Code, Code)> {
    const ORDER: [usize; 19] = [16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15];
    let (long, far, own) = (bits.take(5)? as usize + 257, bits.take(5)? as usize + 1, bits.take(4)? as usize + 4);
    let mut lengths = [0u8; 19];
    for &at in ORDER.iter().take(own) {
        lengths[at] = bits.take(3)? as u8;
    }
    let code = Code::new(&lengths)?;
    let mut all = Vec::with_capacity(long + far);
    while all.len() < long + far {
        let (value, times) = match code.read(bits)? {
            s @ 0..16 => (s as u8, 1),
            16 => (*all.last().ok_or(DAMAGED)?, 3 + bits.take(2)?),
            17 => (0, 3 + bits.take(3)?),
            _ => (0, 11 + bits.take(7)?),
        };
        all.extend((0..times).map(|_| value));
    }
    if all.len() > long + far || long > 286 {
        return Err(DAMAGED);
    }
    Ok((Code::new(&all[..long])?, Code::new(&all[long..])?))
}

/// Unpacks a DEFLATE stream that makes at most `most` bytes.
pub fn inflate(from: &[u8], most: usize) -> Read<Vec<u8>> {
    const LONG: [u16; 29] = [3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258];
    const LONG_MORE: [u8; 29] = [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0];
    const FAR: [u16; 30] = [1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577];
    let mut bits = Bits { from, at: 0, held: 0, count: 0 };
    let mut out: Vec<u8> = Vec::new();
    loop {
        let last = bits.take(1)? == 1;
        let (long, far) = match bits.take(2)? {
            0 => {
                let _ = bits.take(bits.count % 8)?;
                let n = bits.take(16)?;
                if bits.take(16)? != n ^ 0xFFFF {
                    return Err(DAMAGED);
                }
                if out.len() + n as usize > most {
                    return Err(TOO_BIG);
                }
                for _ in 0..n {
                    out.push(bits.take(8)? as u8);
                }
                if last {
                    return Ok(out);
                }
                continue;
            }
            1 => {
                let mut l = [8u8; 288];
                l[144..256].fill(9);
                l[256..280].fill(7);
                (Code::new(&l)?, Code::new(&[5; 30])?)
            }
            2 => tables(&mut bits)?,
            _ => return Err(DAMAGED),
        };
        loop {
            match long.read(&mut bits)? {
                s @ 0..256 => out.push(s as u8),
                256 => break,
                s => {
                    let k = s - 257;
                    let n = *LONG.get(k).ok_or(DAMAGED)? as usize + bits.take(LONG_MORE[k] as u32)? as usize;
                    let f = far.read(&mut bits)?;
                    let back = *FAR.get(f).ok_or(DAMAGED)? as usize + bits.take(if f < 2 { 0 } else { f as u32 / 2 - 1 })? as usize;
                    let from = out.len().checked_sub(back).ok_or(DAMAGED)?;
                    if out.len() + n > most {
                        return Err(TOO_BIG);
                    }
                    for i in 0..n {
                        out.push(out[from + i]);
                    }
                }
            }
            if out.len() > most {
                return Err(TOO_BIG);
            }
        }
        if last {
            return Ok(out);
        }
    }
}
