#![cfg_attr(not(test), no_std)]

extern crate alloc;

pub mod area;
pub mod letters;
pub mod paint;
pub mod path;
pub mod shapes;
pub mod shell;
pub mod talk;
pub mod write;

pub use area::{Area, Areas};
pub use letters::{Face, Letters};
pub use paint::{Canvas, Picture, paint};
pub use path::{Mask, Path};
pub use write::Writer;

pub static LETTERS: &[u8] = include_bytes!("../data/letters.bin");
