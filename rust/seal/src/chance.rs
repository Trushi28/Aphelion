use core::arch::x86_64::{__cpuid, _rdtsc};
use core::sync::atomic::{AtomicU64, Ordering};
use rustls::crypto::{GetRandomFailed, SecureRandom};
use sha2::{Digest, Sha256};

const WORDS: usize = 8;
const TRIES: u32 = 64;
const HAS_RDRAND: u32 = 1 << 30;

#[derive(Debug)]
pub struct Chance;

fn draw() -> Option<u64> {
    for _ in 0..TRIES {
        let (value, good): (u64, u8);
        unsafe { core::arch::asm!("rdrand {0}", "setc {1}", out(reg) value, out(reg_byte) good, options(nomem, nostack)) };
        if good != 0 {
            return Some(value);
        }
    }
    None
}

/// Refuses when the processor has no source of chance, or one that is stuck.
pub fn mix(to: &mut [u8], mut draw: impl FnMut() -> Option<u64>, turn: u64, time: u64) -> Result<(), GetRandomFailed> {
    let mut last = None;
    for (i, part) in to.chunks_mut(32).enumerate() {
        let mut mixed = Sha256::new();
        for _ in 0..WORDS {
            let word = draw().filter(|w| Some(*w) != last).ok_or(GetRandomFailed)?;
            last = Some(word);
            mixed.update(word.to_le_bytes());
        }
        mixed.update(turn.to_le_bytes());
        mixed.update(time.to_le_bytes());
        mixed.update((i as u64).to_le_bytes());
        part.copy_from_slice(&mixed.finalize()[..part.len()]);
    }
    Ok(())
}

pub fn fill(to: &mut [u8]) -> Result<(), GetRandomFailed> {
    static TURN: AtomicU64 = AtomicU64::new(0);
    #[allow(unused_unsafe)]
    if unsafe { __cpuid(1) }.ecx & HAS_RDRAND == 0 {
        return Err(GetRandomFailed);
    }
    mix(to, draw, TURN.fetch_add(1, Ordering::Relaxed), unsafe { _rdtsc() })
}

impl SecureRandom for Chance {
    fn fill(&self, to: &mut [u8]) -> Result<(), GetRandomFailed> {
        fill(to)
    }
}
