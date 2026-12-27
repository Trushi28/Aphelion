#![no_std]
#![no_main]

extern crate alloc;

mod world;

use alloc::string::{String, ToString};
use aphelion::{Rights, Start};
use halo::screen::Screen;
use halo::term::Term;
use world::{Face, World};

pub const COLS: usize = 104;
pub const ROWS: usize = 28;

unsafe extern "C" {
    fn helm_core_run(disk: u64, programs: u64, only_one: bool) -> bool;
}

aphelion::main!(run);

fn run(start: Start) -> Result<(), String> {
    let words = |e: aphelion::Error| e.to_string();
    let apps = start.home.ok_or("I was given no programs")?;
    let share = |f: &aphelion::file::Folder| f.0.rights().and_then(|r| f.0.narrow(r)).map_err(words);
    let disk = start.work.as_ref().map(share).transpose()?;
    let programs = apps.0.narrow(Rights::READ | Rights::ENUMERATE | Rights::DELEGATE).map_err(words)?;
    let only_one = start.args.iter().any(|a| a == "first");
    let face = match start.keys {
        Some(keys) => Face::Text { keys, heard: alloc::vec::Vec::new(), size: start.screen.unwrap_or((80, 25)) },
        None => {
            let screen = Screen::open(start.panes.as_ref().ok_or("there is no screen for windows")?, "Shell", COLS, ROWS).map_err(words)?;
            Face::Window { screen, term: Term::new(COLS, ROWS), all: true, drew: core::time::Duration::ZERO }
        }
    };
    world::begin(World { face, line: start.parent, disk: start.work, apps, sound: start.sound, comet: start.comet, panes: start.panes, waiting: Default::default() });
    let good = unsafe { helm_core_run(disk.as_ref().map_or(0, |d| d.raw()), programs.raw(), only_one) };
    if good { Ok(()) } else { Err("the shell could not open".into()) }
}
