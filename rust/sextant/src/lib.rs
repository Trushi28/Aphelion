#![no_std]

extern crate alloc;
#[cfg(test)]
extern crate std;

pub mod aml;
pub mod find;

#[cfg(test)]
mod make;
#[cfg(test)]
mod tests;
