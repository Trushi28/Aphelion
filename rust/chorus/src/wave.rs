use crate::shape::{Form, Shape};

#[derive(Debug, PartialEq, Eq)]
pub struct Clip {
    pub shape: Shape,
    pub start: u64,
    pub bytes: u64,
}

const PLAIN: u16 = 1;
const FLOATING: u16 = 3;
const EXTENDED: u16 = 0xFFFE;
const EXTENDED_TAIL: [u8; 14] = [0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71];

fn half(b: &[u8], at: usize) -> Option<u16> {
    Some(u16::from_le_bytes(b.get(at..at.checked_add(2)?)?.try_into().ok()?))
}

fn word(b: &[u8], at: usize) -> Option<u32> {
    Some(u32::from_le_bytes(b.get(at..at.checked_add(4)?)?.try_into().ok()?))
}

fn format(b: &[u8]) -> Result<Shape, &'static str> {
    const SHORT: &str = "its description of the sound is cut short";
    let mut kind = half(b, 0).ok_or(SHORT)?;
    let channels = half(b, 2).ok_or(SHORT)?;
    let rate = word(b, 4).ok_or(SHORT)?;
    let frame = half(b, 12).ok_or(SHORT)?;
    let bits = half(b, 14).ok_or(SHORT)?;
    if kind == EXTENDED {
        if b.get(26..40).ok_or(SHORT)? != EXTENDED_TAIL {
            return Err("it is packed in a way I cannot unpack");
        }
        kind = half(b, 24).ok_or(SHORT)?;
    }
    let form = match (kind, bits) {
        (PLAIN, 8) => Form::U8,
        (PLAIN, 16) => Form::S16,
        (PLAIN, 24) => Form::S24,
        (PLAIN, 32) => Form::S32,
        (FLOATING, 32) => Form::F32,
        _ => return Err("it is packed in a way I cannot unpack"),
    };
    let shape = Shape::new(rate, channels, form).ok_or("its speed or its number of channels makes no sense")?;
    if frame as usize != shape.frame() {
        return Err("its description of the sound contradicts itself");
    }
    Ok(shape)
}

const MOST_PARTS: u32 = 4096;
const LONGEST_FORMAT: usize = 40;

pub fn find(size: u64, fetch: &mut dyn FnMut(u64, &mut [u8]) -> bool) -> Result<Clip, &'static str> {
    const UNREADABLE: &str = "it cannot be read";
    let mut head = [0u8; 12];
    if size < 12 {
        return Err("it is not a wave file");
    }
    if !fetch(0, &mut head) {
        return Err(UNREADABLE);
    }
    if head[..4] != *b"RIFF" || head[8..] != *b"WAVE" {
        return Err("it is not a wave file");
    }
    let mut shape = None;
    let mut at = 12u64;
    for _ in 0..MOST_PARTS {
        let body = at + 8;
        if body > size {
            return Err("there is no sound in it");
        }
        let mut part = [0u8; 8];
        if !fetch(at, &mut part) {
            return Err(UNREADABLE);
        }
        let claimed = u32::from_le_bytes([part[4], part[5], part[6], part[7]]) as u64;
        let there = claimed.min(size - body);
        match &part[..4] {
            b"fmt " => {
                let mut b = [0u8; LONGEST_FORMAT];
                let b = &mut b[..(there as usize).min(LONGEST_FORMAT)];
                if !fetch(body, b) {
                    return Err(UNREADABLE);
                }
                shape = Some(format(b)?);
            }
            b"data" => {
                let shape = shape.ok_or("the sound comes before its description")?;
                let frame = shape.frame() as u64;
                return Ok(Clip { shape, start: body, bytes: there / frame * frame });
            }
            _ => {}
        }
        at = body + claimed + (claimed & 1);
    }
    Err("it has too many parts")
}

pub fn read(b: &[u8]) -> Result<Clip, &'static str> {
    find(b.len() as u64, &mut |at, to| {
        to.copy_from_slice(&b[at as usize..][..to.len()]);
        true
    })
}

pub fn header(shape: Shape, bytes: u32) -> [u8; 44] {
    let mut h = [0u8; 44];
    let frame = shape.frame() as u16;
    let kind = if shape.form == Form::F32 { FLOATING } else { PLAIN };
    let parts: [(usize, &[u8]); 13] = [
        (0, b"RIFF"),
        (4, &bytes.saturating_add(36).to_le_bytes()),
        (8, b"WAVE"),
        (12, b"fmt "),
        (16, &16u32.to_le_bytes()),
        (20, &kind.to_le_bytes()),
        (22, &shape.channels.to_le_bytes()),
        (24, &shape.rate.to_le_bytes()),
        (28, &(shape.rate * frame as u32).to_le_bytes()),
        (32, &frame.to_le_bytes()),
        (34, &(shape.form.bytes() as u16 * 8).to_le_bytes()),
        (36, b"data"),
        (40, &bytes.to_le_bytes()),
    ];
    for (at, part) in parts {
        h[at..at + part.len()].copy_from_slice(part);
    }
    h
}

#[cfg(test)]
mod tests {
    use super::*;

    fn cd() -> Shape {
        Shape::new(44100, 2, Form::S16).unwrap()
    }

    fn file(shape: Shape, sound: &[u8]) -> Vec<u8> {
        let mut f = header(shape, sound.len() as u32).to_vec();
        f.extend_from_slice(sound);
        f
    }

    #[test]
    fn a_long_file_is_read_in_small_pieces() {
        let mut f = file(cd(), &[7; 40]);
        let mut part = b"LIST".to_vec();
        part.extend_from_slice(&200_001u32.to_le_bytes());
        part.resize(8 + 200_002, 0);
        f.splice(12..12, part);
        let (mut most, mut calls) = (0, 0);
        let clip = find(f.len() as u64, &mut |at, to| {
            (most, calls) = (most.max(to.len()), calls + 1);
            to.copy_from_slice(&f[at as usize..][..to.len()]);
            true
        });
        assert_eq!(clip, Ok(Clip { shape: cd(), start: 44 + 200_010, bytes: 40 }));
        assert!(most <= 40 && calls <= 6);
    }

    #[test]
    fn a_file_that_cannot_be_read_says_so() {
        let f = file(cd(), &[7; 40]);
        for fails in 0..4 {
            let mut left = fails;
            let clip = find(f.len() as u64, &mut |at, to| {
                to.copy_from_slice(&f[at as usize..][..to.len()]);
                left -= 1;
                left >= 0
            });
            assert_eq!(clip, Err("it cannot be read"), "call {fails}");
        }
    }

    #[test]
    fn a_file_of_nothing_but_parts_ends() {
        let mut f = file(cd(), &[]);
        f.truncate(36);
        f.resize(36 + 8 * 10_000, 0);
        assert_eq!(read(&f), Err("it has too many parts"));
    }

    #[test]
    fn what_is_written_is_read_back() {
        for form in [Form::U8, Form::S16, Form::S24, Form::S32, Form::F32] {
            for channels in [1, 2, 6] {
                let shape = Shape::new(22050, channels, form).unwrap();
                let f = file(shape, &vec![1; shape.frame() * 10]);
                assert_eq!(read(&f), Ok(Clip { shape, start: 44, bytes: shape.frame() as u64 * 10 }));
            }
        }
    }

    #[test]
    fn other_parts_are_stepped_over() {
        let f = file(cd(), &[7; 8]);
        let mut with = f[..36].to_vec();
        with.extend_from_slice(b"LIST\x03\0\0\0abc\0");
        with.extend_from_slice(&f[36..]);
        assert_eq!(read(&with), Ok(Clip { shape: cd(), start: 56, bytes: 8 }));
    }

    #[test]
    fn a_long_description_is_understood() {
        let mut f = b"RIFF\0\0\0\0WAVEfmt \x28\0\0\0".to_vec();
        f.extend_from_slice(&header(cd(), 0)[20..36]);
        f[20..22].copy_from_slice(&EXTENDED.to_le_bytes());
        f.extend_from_slice(&[22, 0, 16, 0, 3, 0, 0, 0, 1, 0]);
        f.extend_from_slice(&EXTENDED_TAIL);
        f.extend_from_slice(b"data\x04\0\0\0abcd");
        assert_eq!(read(&f).unwrap().shape, cd());
        f[46] ^= 1;
        assert!(read(&f).is_err());
    }

    #[test]
    fn a_file_cut_short_still_plays_what_is_there() {
        let mut f = file(cd(), &[1; 40]);
        f.truncate(44 + 27);
        assert_eq!(read(&f).unwrap().bytes, 24);
        f[40..44].copy_from_slice(&u32::MAX.to_le_bytes());
        assert_eq!(read(&f).unwrap().bytes, 24);
    }

    #[test]
    fn nonsense_is_refused() {
        let good = file(cd(), &[0; 4]);
        assert!(read(&good).is_ok());
        for (at, value) in [(0, b'X'), (8, b'X'), (20, 2), (22, 0), (27, 255), (32, 3), (34, 12), (36, b'x')] {
            let mut bad = good.clone();
            bad[at] = value;
            assert!(read(&bad).is_err(), "byte {at}");
        }
        for n in 0..44 {
            assert!(read(&good[..n]).is_err(), "length {n}");
        }
    }

    #[test]
    fn random_damage_never_panics() {
        let good = file(cd(), &[3; 64]);
        let mut state = 0x9E37_79B9_7F4A_7C15u64;
        let mut next = || {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            state as usize
        };
        for _ in 0..300_000 {
            let mut bad = good.clone();
            for _ in 0..1 + next() % 5 {
                let at = next() % bad.len();
                bad[at] = next() as u8;
            }
            bad.truncate(bad.len() - next() % 40);
            if let Ok(clip) = read(&bad) {
                assert!(clip.start + clip.bytes <= bad.len() as u64 && clip.bytes % clip.shape.frame() as u64 == 0);
            }
        }
    }
}
