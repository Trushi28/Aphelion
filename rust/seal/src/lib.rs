#![no_std]

extern crate alloc;

mod chance;
mod keys;
mod marks;
mod suites;
mod talk;
#[cfg(test)]
mod tests;
mod words;

pub use rustls::Error;
pub use talk::{Carrier, Stop, Talk, Trust};
pub use words::{Day, why};

use alloc::vec;
use rustls::crypto::CryptoProvider;

fn provider() -> CryptoProvider {
    CryptoProvider {
        cipher_suites: suites::all(),
        kx_groups: vec![&keys::CURVE_25519, &keys::NIST_256],
        signature_verification_algorithms: marks::KNOWN,
        secure_random: &chance::Chance,
        key_provider: &keys::NoKeys,
    }
}
