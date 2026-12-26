#[derive(Clone)]
pub struct Chance {
    key: [u64; 2],
    count: u64,
}

fn round(v: &mut [u64; 4]) {
    v[0] = v[0].wrapping_add(v[1]);
    v[1] = v[1].rotate_left(13) ^ v[0];
    v[0] = v[0].rotate_left(32);
    v[2] = v[2].wrapping_add(v[3]);
    v[3] = v[3].rotate_left(16) ^ v[2];
    v[0] = v[0].wrapping_add(v[3]);
    v[3] = v[3].rotate_left(21) ^ v[0];
    v[2] = v[2].wrapping_add(v[1]);
    v[1] = v[1].rotate_left(17) ^ v[2];
    v[2] = v[2].rotate_left(32);
}

pub fn siphash(key: [u64; 2], bytes: &[u8]) -> u64 {
    let mut v = [key[0] ^ 0x736f_6d65_7073_6575, key[1] ^ 0x646f_7261_6e64_6f6d, key[0] ^ 0x6c79_6765_6e65_7261, key[1] ^ 0x7465_6462_7974_6573];
    let mut take = |word: u64| {
        v[3] ^= word;
        round(&mut v);
        round(&mut v);
        v[0] ^= word;
    };
    let whole = bytes.chunks_exact(8);
    let rest = whole.remainder();
    for part in whole {
        take(u64::from_le_bytes([part[0], part[1], part[2], part[3], part[4], part[5], part[6], part[7]]));
    }
    let mut last = (bytes.len() as u64) << 56;
    for (i, &b) in rest.iter().enumerate() {
        last |= (b as u64) << (8 * i);
    }
    take(last);
    v[2] ^= 0xFF;
    for _ in 0..4 {
        round(&mut v);
    }
    v[0] ^ v[1] ^ v[2] ^ v[3]
}

impl Chance {
    pub fn new(key: [u64; 2]) -> Chance {
        Chance { key, count: 0 }
    }

    pub fn next(&mut self) -> u64 {
        self.count += 1;
        siphash(self.key, &self.count.to_le_bytes())
    }

    pub fn below(&mut self, limit: u32) -> u32 {
        ((self.next() >> 32) * limit as u64 >> 32) as u32
    }

    pub fn of(&self, what: &[u8]) -> u64 {
        siphash([self.key[1], !self.key[0]], what)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn siphash_gives_the_published_values() {
        let key = [0x0706_0504_0302_0100, 0x0f0e_0d0c_0b0a_0908];
        let message: Vec<u8> = (0..15).collect();
        assert_eq!(siphash(key, &message), 0xa129_ca61_49be_45e5);
        assert_eq!(siphash(key, &[]), 0x726f_db47_dd0e_0e31);
        assert_eq!(siphash(key, &message[..8]), 0x93f5_f579_9a93_2462);
    }

    #[test]
    fn numbers_below_a_limit_reach_all_of_them() {
        let mut chance = Chance::new([1, 2]);
        let mut seen = [0u32; 10];
        for _ in 0..10_000 {
            seen[chance.below(10) as usize] += 1;
        }
        assert!(seen.iter().all(|&n| (800..1200).contains(&n)));
    }
}
