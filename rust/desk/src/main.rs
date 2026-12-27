#![no_std]
#![no_main]

extern crate alloc;

mod mind;
mod outside;
mod pics;
mod plain;
mod window;

use alloc::string::String;
use aphelion::Start;
use outside::Outside;

aphelion::main!(run);

fn run(start: Start) -> Result<(), String> {
    let apps = start.home.as_ref().ok_or("I was given no programs")?;
    let show = start.args.get(1).cloned();
    let text = start.keys.is_some();
    let mut around = Outside::default();
    (around.line, around.sound, around.comet) = (start.parent, start.sound, start.comet);
    around.screen = start.screen.unwrap_or((80, 25));
    around.apps = Some(apps.share().map_err(words)?);
    around.disk = start.work.as_ref().map(|d| d.share()).transpose().map_err(words)?;
    around.shown.extend(show);
    around.keys = start.keys;
    let screen = around.screen;
    let panes = start.panes;
    around.panes = panes.as_ref().map(|p| p.share().map(|h| aphelion::pane::Panes::from_line(h, "desk"))).transpose().map_err(words)?;
    around.hear_shell();
    outside::begin(around);
    let home = start.home.ok_or("I was given no programs")?;
    if text { plain::run(start.work, home, screen) } else { window::run(start.work, home, &panes.ok_or("there is no screen for windows")?) }
}

fn words(e: aphelion::Error) -> String {
    alloc::string::ToString::to_string(&e)
}
