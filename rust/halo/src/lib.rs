#![cfg_attr(not(test), no_std)]

extern crate alloc;

#[cfg(not(test))]
pub mod bag;
pub mod clock;
pub mod face;
pub mod flow;
pub mod html;
pub mod line;
pub mod mind;
pub mod places;
pub mod rows;
pub mod sum;
pub mod term;
