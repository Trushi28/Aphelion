#![cfg_attr(not(test), no_std)]
#![forbid(unsafe_code)]

extern crate alloc;

mod bmp;
mod inflate;
mod jpeg;
mod png;

use alloc::vec;
use alloc::vec::Vec;

pub use inflate::inflate;

/// More than this does not fit the memory a preview may use.
pub const MOST_PIXELS: usize = 24_000_000;
const DAMAGED: &str = "the picture is damaged";
const TOO_BIG: &str = "the picture is too big to show here";
const STRANGE: &str = "this kind of picture is not understood yet";

type Read<T> = Result<T, &'static str>;

/// Colours are 0xAARRGGBB and already multiplied with their alpha.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Picture {
    pub w: usize,
    pub h: usize,
    pub pixels: Vec<u32>,
}

fn sized(w: usize, h: usize) -> Read<usize> {
    let n = w.checked_mul(h).filter(|&n| n > 0).ok_or(DAMAGED)?;
    if n > MOST_PIXELS { Err(TOO_BIG) } else { Ok(n) }
}

const fn solid(r: u8, g: u8, b: u8) -> u32 {
    0xFF00_0000 | (r as u32) << 16 | (g as u32) << 8 | b as u32
}

fn seen_through(r: u8, g: u8, b: u8, a: u8) -> u32 {
    let m = |c: u8| (c as u32 * a as u32 + 127) / 255;
    (a as u32) << 24 | m(r) << 16 | m(g) << 8 | m(b)
}

/// The kind of picture is told by its first bytes, never by its name.
pub fn read(b: &[u8]) -> Read<Picture> {
    match b {
        [0x89, b'P', b'N', b'G', b'\r', b'\n', 0x1A, b'\n', rest @ ..] => png::read(rest),
        [0xFF, 0xD8, rest @ ..] => jpeg::read(rest),
        [b'B', b'M', ..] => bmp::read(b),
        _ => Err(STRANGE),
    }
}

impl Picture {
    /// The same picture so that it fits, with all its pixels averaged. It never grows.
    pub fn fitted(&self, w: usize, h: usize) -> Picture {
        let (w, h) = (w.max(1), h.max(1));
        if self.w <= w && self.h <= h {
            return self.clone();
        }
        let (tw, th) = if self.w * h > self.h * w { (w, (self.h * w / self.w).max(1)) } else { ((self.w * h / self.h).max(1), h) };
        let mut pixels = Vec::with_capacity(tw * th);
        let edge = |i: usize, from: usize, to: usize| i * from / to;
        let mut sums = vec![[0u32; 5]; tw];
        for y in 0..th {
            sums.fill([0; 5]);
            let (y0, y1) = (edge(y, self.h, th), edge(y + 1, self.h, th).max(edge(y, self.h, th) + 1));
            for row in self.pixels.chunks_exact(self.w).take(y1).skip(y0) {
                for (x, s) in sums.iter_mut().enumerate() {
                    let (x0, x1) = (edge(x, self.w, tw), edge(x + 1, self.w, tw).max(edge(x, self.w, tw) + 1));
                    for &p in &row[x0..x1] {
                        for (k, part) in s.iter_mut().take(4).enumerate() {
                            *part += p >> (24 - 8 * k) & 255;
                        }
                        s[4] += 1;
                    }
                }
            }
            pixels.extend(sums.iter().map(|s| (0..4).fold(0, |c, k| c << 8 | (s[k] + s[4] / 2) / s[4])));
        }
        Picture { w: tw, h: th, pixels }
    }
}

#[cfg(test)]
mod tests;
