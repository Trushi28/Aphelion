use super::*;
use std::fs;
use std::path::PathBuf;

fn samples() -> Vec<(String, Vec<u8>)> {
    let dir = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("samples");
    let mut all: Vec<_> = fs::read_dir(dir)
        .unwrap()
        .map(|e| e.unwrap().path())
        .filter(|p| p.extension().is_some_and(|e| e != "raw"))
        .map(|p| (p.file_name().unwrap().to_str().unwrap().to_owned(), fs::read(p).unwrap()))
        .collect();
    all.sort();
    all
}

fn answer(name: &str) -> Picture {
    let b = fs::read(PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("samples").join(format!("{name}.raw"))).unwrap();
    let word = |at: usize| u32::from_le_bytes(b[at..at + 4].try_into().unwrap()) as usize;
    let pixels = b[8..].chunks_exact(4).map(|p| (p[3] as u32) << 24 | (p[0] as u32) << 16 | (p[1] as u32) << 8 | p[2] as u32).collect();
    Picture { w: word(0), h: word(4), pixels }
}

fn far(a: u32, b: u32) -> u32 {
    (0..4).map(|k| (a >> (8 * k) & 255).abs_diff(b >> (8 * k) & 255)).max().unwrap()
}

#[test]
fn every_flavour_reads_as_other_programs_read_it() {
    let mut seen = 0;
    for (name, b) in samples() {
        if name == "progressive.jpg" {
            assert_eq!(read(&b), Err(STRANGE));
            continue;
        }
        let (got, want) = (read(&b).unwrap_or_else(|e| panic!("{name}: {e}")), answer(&name));
        assert_eq!((got.w, got.h, got.pixels.len()), (want.w, want.h, want.pixels.len()), "{name}");
        let off: Vec<u32> = got.pixels.iter().zip(&want.pixels).map(|(a, b)| far(*a, *b)).collect();
        let (most, mean) = (*off.iter().max().unwrap(), off.iter().sum::<u32>() as f64 / off.len() as f64);
        if name.ends_with(".jpg") {
            assert!(most <= 3 && mean <= 1.0, "{name}: up to {most}, {mean:.2} on average");
        } else {
            assert_eq!(most, 0, "{name}");
        }
        seen += 1;
    }
    assert!(seen >= 24, "{seen}");
}

#[test]
fn damaged_files_never_harm() {
    let mut n = 0x9E37_79B9_7F4A_7C15u64;
    let mut roll = move || {
        n ^= n << 13;
        n ^= n >> 7;
        n ^= n << 17;
        n as usize
    };
    let (mut fine, mut bad) = (0, 0);
    let mut count = |r: Read<Picture>| match r {
        Ok(p) => {
            assert_eq!(p.pixels.len(), p.w * p.h);
            fine += 1;
        }
        Err(_) => bad += 1,
    };
    for (_, b) in samples() {
        for end in 0..b.len().min(700) {
            count(read(&b[..end]));
        }
        for _ in 0..400 {
            let mut c = b.clone();
            for _ in 0..1 + roll() % 4 {
                let at = if roll() % 2 == 0 { roll() % c.len().min(80) } else { roll() % c.len() };
                c[at] = roll() as u8;
            }
            if c.get(16..24).is_some_and(|d| d[0] | d[1] | d[4] | d[5] != 0) && c[1] == b'P' {
                continue;
            }
            count(read(&c));
        }
    }
    assert!(fine > 500 && bad > 5000, "{fine} {bad}");
}

#[test]
fn a_small_file_cannot_take_all_memory() {
    let mut huge = fs::read(PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("samples/rgb.png")).unwrap();
    huge[16..24].copy_from_slice(&[0, 1, 0, 0, 0, 1, 0, 0]);
    assert_eq!(read(&huge), Err(TOO_BIG));
    let mut wrap = huge.clone();
    wrap[16..24].copy_from_slice(&[0xFF; 8]);
    assert!(read(&wrap).is_err());
    let zeros = [0x01, 0x00, 0x00, 0xFF, 0xFF];
    assert_eq!(inflate(&zeros, 0), Ok(Vec::new()));
    let bomb = [0x01, 0xFF, 0x00, 0x00, 0xFF];
    assert_eq!(inflate(&bomb, 10), Err(TOO_BIG));
}

#[test]
fn smaller_pictures_keep_shape_and_colour() {
    let p = Picture { w: 100, h: 50, pixels: vec![0xFF20_4060; 5000] };
    let s = p.fitted(20, 20);
    assert_eq!((s.w, s.h), (20, 10));
    assert!(s.pixels.iter().all(|&c| c == 0xFF20_4060));
    assert_eq!(p.fitted(400, 400), p);
    let thin = Picture { w: 1, h: 900, pixels: vec![0xFF00_0000; 900] }.fitted(30, 30);
    assert_eq!((thin.w, thin.h), (1, 30));
    let half = Picture { w: 2, h: 1, pixels: vec![0xFF00_0000, 0xFFFF_FFFF] }.fitted(1, 1);
    assert_eq!(half.pixels, [0xFF80_8080]);
}
