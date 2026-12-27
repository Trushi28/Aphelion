use crate::mind::Core;
use crate::outside::{clear_screen, wait, with};
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use aphelion::Error;
use aphelion::file::Folder;
use core::time::Duration;
use halo::term::key_of;

const TURN: Duration = Duration::from_millis(1000);
const SOON: Duration = Duration::from_millis(150);

/// The Desk as plain text on a terminal, without Cornea.
pub fn run(disk: Option<Folder>, apps: Folder, (cols, rows): (u16, u16)) -> Result<(), String> {
    let mut core = Core::open(disk, apps, cols as u32, rows as u32).ok_or("the Desk could not open")?;
    let keys = with(|o| o.keys.as_ref().map(|k| k.0.narrow(k.0.rights()?))).ok_or("there are no keys")?.map_err(|e: Error| e.to_string())?;
    let keys = aphelion::io::Stream(keys);
    with(|o| o.wide = cols.saturating_sub(4));
    let (mut heard, mut dirty) = (Vec::new(), true);
    loop {
        let told = with(|o| {
            o.hear_shell();
            o.look_after()
        });
        let (news, smeared) = with(|o| (core::mem::take(&mut o.news) | core::mem::take(&mut o.bars), core::mem::take(&mut o.smeared)));
        let waits = core.state().waiting;
        dirty |= news && !waits;
        if smeared && !waits {
            core.repaint();
            dirty = false;
        }
        if let Some(w) = told {
            core.heard(&w.text, w.bad, w.made);
            dirty = true;
        }
        if dirty && !core.state().waiting {
            core.paint();
        }
        dirty = false;
        let mut b = [0u8; 256];
        match keys.try_read(&mut b) {
            Ok(0) => break,
            Ok(n) => heard.extend_from_slice(&b[..n]),
            Err(Error::NotReady) => {
                wait(&[Some(&keys.0)], if with(|o| o.busy()) { SOON } else { TURN });
                continue;
            }
            Err(e) => return Err(e.to_string()),
        }
        while let Some((letter, sym, held)) = key_of(&mut heard) {
            if letter != 0 || sym != 0 {
                core.press(letter, sym, held);
                dirty = true;
            }
        }
        if core.state().leave {
            break;
        }
    }
    drop(core);
    clear_screen();
    Ok(())
}
