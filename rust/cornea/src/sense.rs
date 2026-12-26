use alloc::vec::Vec;

pub const BYTES: usize = 24;
pub const SURE: u16 = 0x100;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Kind {
    Key,
    Media,
    Button,
    Move,
    Place,
    Wheel,
    Finger,
    Fingers,
    Lost,
}

const KINDS: [Kind; 9] = [Kind::Key, Kind::Media, Kind::Button, Kind::Move, Kind::Place, Kind::Wheel, Kind::Finger, Kind::Fingers, Kind::Lost];

pub const TOUCHPAD: u8 = 3;
pub const TOUCHSCREEN: u8 = 4;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Sense {
    pub at_ns: u64,
    pub kind: Kind,
    pub source: u8,
    pub code: u16,
    pub a: i32,
    pub b: i32,
    pub extra: u16,
    pub tool: u8,
    pub held: u8,
}

pub fn read(bytes: &[u8]) -> Vec<Sense> {
    bytes.chunks_exact(BYTES).filter_map(one).collect()
}

fn one(b: &[u8]) -> Option<Sense> {
    let word = |at: usize| i32::from_le_bytes([b[at], b[at + 1], b[at + 2], b[at + 3]]);
    let half = |at: usize| u16::from_le_bytes([b[at], b[at + 1]]);
    let kind = *KINDS.get((b[8] as usize).checked_sub(1)?)?;
    let at_ns = word(0) as u32 as u64 | (word(4) as u32 as u64) << 32;
    Some(Sense { at_ns, kind, source: b[9], code: half(10), a: word(12), b: word(16), extra: half(20), tool: b[22], held: b[23] })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn records_are_read_field_by_field() {
        let b: Vec<u8> = (1..=24).map(|n| if n == 9 { 3 } else { n }).chain([0; 24]).chain([9; 5]).collect();
        let s = read(&b);
        assert_eq!(s, [Sense { at_ns: 0x0807_0605_0403_0201, kind: Kind::Button, source: 10, code: 0x0C0B, a: 0x100F_0E0D, b: 0x1413_1211, extra: 0x1615, tool: 23, held: 24 }]);
    }
}
