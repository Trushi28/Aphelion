use crate::term::{Cell, PAPER};
use canvas::paint::solid;
use canvas::path::round;
use canvas::{Area, Canvas, Face, Writer};

fn lines_of(c: char) -> Option<[bool; 4]> {
    Some(match c {
        '─' => [true, true, false, false],
        '│' => [false, false, true, true],
        '┌' => [false, true, false, true],
        '┐' => [true, false, false, true],
        '└' => [false, true, true, false],
        '┘' => [true, false, true, false],
        '├' => [false, true, true, true],
        '┤' => [true, false, true, true],
        '┬' => [true, true, false, true],
        '┴' => [true, true, true, false],
        '┼' => [true; 4],
        _ => return None,
    })
}

/// The place of each of the eight dots of a braille letter, as column and row.
const DOTS: [(i32, i32); 8] = [(0, 0), (0, 1), (0, 2), (1, 0), (1, 1), (1, 2), (0, 3), (1, 3)];

/// Draws one row of a text screen.
pub fn draw_row(on: &mut Canvas<'_>, writer: &mut Writer<'_>, row: &[Cell], (left, top): (i32, i32), (wide, tall): (f32, i32), size: f32) {
    let x_of = |x: usize| left + round(x as f32 * wide);
    let mut x = 0;
    while x < row.len() {
        let c = row[x];
        let same = row[x..].iter().take_while(|o| o.paper == c.paper).count();
        if c.paper != PAPER {
            on.put(Area::new(x_of(x), top, x_of(x + same) - x_of(x), tall), solid(c.paper));
        }
        x += same;
    }
    let base = top + round(size * 1.0);
    for (x, c) in row.iter().enumerate() {
        let (from, to) = (x_of(x), x_of(x + 1));
        if c.line {
            on.put(Area::new(from, base + (size / 8.0) as i32, to - from, (size / 14.0).max(1.0) as i32), solid(c.ink));
        }
        if c.c == ' ' {
            continue;
        }
        if let Some([l, r, u, d]) = lines_of(c.c) {
            let thin = (size / 12.0).max(1.0) as i32;
            let (mx, my) = ((from + to - thin) / 2, top + (tall - thin) / 2);
            if l || r {
                let (a, b) = (if l { from } else { mx }, if r { to } else { mx + thin });
                on.put(Area::new(a, my, b - a, thin), solid(c.ink));
            }
            if u || d {
                let (a, b) = (if u { top } else { my }, if d { top + tall } else { my + thin });
                on.put(Area::new(mx, a, thin, b - a), solid(c.ink));
            }
            continue;
        }
        if let bits @ 0x2800..=0x28FF = c.c as u32 {
            let side = (size / 9.0).max(1.0) as i32;
            for (i, (col, row)) in DOTS.into_iter().enumerate() {
                if bits >> i & 1 != 0 {
                    on.put(Area::new(from + (to - from) * (2 * col + 1) / 4 - side / 2, top + tall * (2 * row + 1) / 8 - side / 2, side, side), solid(c.ink));
                }
            }
            continue;
        }
        if c.c == '█' {
            on.put(Area::new(from, top, to - from, tall), solid(c.ink));
            continue;
        }
        let mut b = [0; 4];
        writer.write(on, from as f32, base, if c.bold { Face::MonoStrong } else { Face::Mono }, size, c.c.encode_utf8(&mut b), solid(c.ink));
    }
}
