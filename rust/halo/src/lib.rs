#![cfg_attr(not(test), no_std)]

extern crate alloc;

#[cfg(not(test))]
pub mod bag;
pub mod clock;
pub mod face;
pub mod flow;
pub mod form;
pub mod habits;
pub mod html;
pub mod line;
pub mod links;
pub mod mind;
pub mod music;
pub mod panel;
pub mod places;
pub mod rows;
pub mod scripts;
#[cfg(not(test))]
pub mod screen;
pub mod settings;
pub mod sum;
pub mod term;
