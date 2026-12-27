use crate::mind::Core;
use crate::outside::{clear_screen, wait, with};
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use aphelion::Error;
use aphelion::file::Folder;
use core::time::Duration;

const TURN: Duration = Duration::from_millis(1000);
const SOON: Duration = Duration::from_millis(150);

/// Takes one key off the front as letter, sign and held keys, or `None` when the rest of it has not come yet.
fn key(b: &mut Vec<u8>) -> Option<(u32, u16, u8)> {
    const CTRL: u8 = 2;
    let (k, n) = match *b.first()? {
        b'\r' | b'\n' => ((0, 1, 0), 1),
        0x7F | 8 => ((0, 2, 0), 1),
        b'\t' => ((0, 3, 0), 1),
        c @ 1..=26 => (((c - 1 + b'a') as u32, 0, CTRL), 1),
        0x1B if b.len() == 1 => ((0, 4, 0), 1),
        0x1B if matches!(b[1], b'[' | b'O') => {
            let end = b[2..].iter().position(|c| (0x40..=0x7E).contains(c))? + 2;
            let held = if b[2..end].ends_with(b";5") { CTRL } else { 0 };
            let sym = match (b[end], b[2]) {
                (b'A', _) => 5,
                (b'B', _) => 6,
                (b'C', _) => 8,
                (b'D', _) => 7,
                (b'H', _) => 9,
                (b'F', _) => 10,
                (b'~', b'5') => 11,
                (b'~', b'6') => 12,
                (b'~', b'2') => 13,
                (b'~', b'3') => 14,
                _ => 0,
            };
            ((0, sym, held), end + 1)
        }
        0x1B => ((0, 4, 0), 1),
        c if c < 0x20 => ((0, 0, 0), 1),
        lead => {
            let long = match lead { 0xF0.. => 4, 0xE0.. => 3, 0xC0.. => 2, _ => 1 };
            let c = core::str::from_utf8(b.get(..long)?).ok().and_then(|s| s.chars().next());
            ((c.map_or(0, |c| c as u32), 0, 0), long)
        }
    };
    b.drain(..n);
    Some(k)
}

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
        while let Some((letter, sym, held)) = key(&mut heard) {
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
