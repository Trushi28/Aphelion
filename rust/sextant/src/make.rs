//! Writes table code for the tests.

use std::vec;
use std::vec::Vec;

pub type B = Vec<u8>;

pub fn all(parts: &[B]) -> B {
    parts.concat()
}

fn length(n: usize) -> B {
    match n {
        0..=0x3E => vec![(n + 1) as u8],
        0x3F..=0xFFD => vec![0x40 | (n + 2 & 15) as u8, (n + 2 >> 4) as u8],
        _ => vec![0x80 | (n + 3 & 15) as u8, (n + 3 >> 4) as u8, (n + 3 >> 12) as u8],
    }
}

pub fn wrap(op: &[u8], body: B) -> B {
    all(&[op.to_vec(), length(body.len()), body])
}

pub fn path(s: &str) -> B {
    let mut out = B::new();
    let mut rest = s;
    while let Some(c) = rest.chars().next().filter(|c| "\\^".contains(*c)) {
        out.push(c as u8);
        rest = &rest[1..];
    }
    let parts: Vec<&str> = rest.split('.').filter(|p| !p.is_empty()).collect();
    match parts.len() {
        0 => out.push(0),
        1 => {}
        2 => out.push(0x2E),
        n => out.extend([0x2F, n as u8]),
    }
    for p in parts {
        let mut name = [b'_'; 4];
        name[..p.len()].copy_from_slice(p.as_bytes());
        out.extend(name);
    }
    out
}

pub fn int(v: u64) -> B {
    match v {
        0 => vec![0],
        1 => vec![1],
        2..=0xFF => vec![0x0A, v as u8],
        0x100..=0xFFFF => [&[0x0B][..], &(v as u16).to_le_bytes()].concat(),
        0x1_0000..=0xFFFF_FFFF => [&[0x0C][..], &(v as u32).to_le_bytes()].concat(),
        _ => [&[0x0E][..], &v.to_le_bytes()].concat(),
    }
}

pub fn text(s: &str) -> B {
    [&[0x0D][..], s.as_bytes(), &[0]].concat()
}

pub fn buffer(b: &[u8]) -> B {
    wrap(&[0x11], all(&[int(b.len() as u64), b.to_vec()]))
}

pub fn pack(items: &[B]) -> B {
    wrap(&[0x12], all(&[vec![items.len() as u8], items.concat()]))
}

pub fn scope(p: &str, body: &[B]) -> B {
    wrap(&[0x10], all(&[path(p), body.concat()]))
}

pub fn device(p: &str, body: &[B]) -> B {
    wrap(&[0x5B, 0x82], all(&[path(p), body.concat()]))
}

pub fn name(p: &str, v: B) -> B {
    all(&[vec![0x08], path(p), v])
}

pub fn method(p: &str, args: u8, body: &[B]) -> B {
    wrap(&[0x14], all(&[path(p), vec![args], body.concat()]))
}

pub fn call(p: &str, args: &[B]) -> B {
    all(&[path(p), args.concat()])
}

pub fn when(test: B, body: &[B]) -> B {
    wrap(&[0xA0], all(&[test, body.concat()]))
}

pub fn otherwise(body: &[B]) -> B {
    wrap(&[0xA1], body.concat())
}

pub fn during(test: B, body: &[B]) -> B {
    wrap(&[0xA2], all(&[test, body.concat()]))
}

pub fn give(v: B) -> B {
    all(&[vec![0xA4], v])
}

pub fn store(v: B, to: B) -> B {
    all(&[vec![0x70], v, to])
}

pub fn local(i: u8) -> B {
    vec![0x60 + i]
}

pub fn arg(i: u8) -> B {
    vec![0x68 + i]
}

pub fn op(code: &[u8], parts: &[B]) -> B {
    all(&[code.to_vec(), parts.concat()])
}

pub fn region(p: &str, space: u8, at: u64, bytes: u64) -> B {
    all(&[vec![0x5B, 0x80], path(p), vec![space], int(at), int(bytes)])
}

pub fn fields(region: &str, access: u8, items: &[(&str, usize)]) -> B {
    let mut body = all(&[path(region), vec![access]]);
    for (name, bits) in items {
        body.extend(if name.is_empty() { vec![0] } else { path(name) });
        body.extend(match *bits {
            n @ 0..=0x3F => vec![n as u8],
            n => vec![0x40 | (n & 15) as u8, (n >> 4) as u8],
        });
    }
    wrap(&[0x5B, 0x81], body)
}

pub fn table(kind: &[u8; 4], body: &[B]) -> B {
    let body = body.concat();
    let mut head = vec![0u8; 36];
    head[..4].copy_from_slice(kind);
    head[4..8].copy_from_slice(&(36 + body.len() as u32).to_le_bytes());
    head[8] = 2;
    all(&[head, body])
}

pub fn eisa(id: &str) -> u64 {
    let b = id.as_bytes();
    let letters = (0..3).fold(0u32, |v, i| v << 5 | u32::from(b[i] - b'@'));
    (letters << 16 | u32::from_str_radix(&id[3..], 16).unwrap()).swap_bytes().into()
}

pub fn i2c(address: u16, speed: u32, from: &str) -> B {
    let own = [&speed.to_le_bytes()[..], &address.to_le_bytes(), from.as_bytes(), &[0]].concat();
    let body = [&[1, 0, 1, 2, 0, 0, 1, 6, 0][..], &own].concat();
    [&[0x8E][..], &(body.len() as u16).to_le_bytes(), &body].concat()
}

pub fn pin(number: u16, low: bool, from: &str) -> B {
    let mut b = vec![0x8C, 0, 0, 1, 0, 1, 0, if low { 2 } else { 0 }, 0, 0, 0, 0, 0, 0, 23, 0, 0, 25, 0, 0, 0, 0, 0];
    b.extend(number.to_le_bytes());
    b.extend(from.as_bytes());
    b.push(0);
    let length = (b.len() - 3) as u16;
    b[1..3].copy_from_slice(&length.to_le_bytes());
    b
}

pub fn memory(at: u32, bytes: u32) -> B {
    [&[0x86, 9, 0, 1][..], &at.to_le_bytes(), &bytes.to_le_bytes()].concat()
}

pub fn list(parts: &[B]) -> B {
    all(&[parts.concat(), vec![0x79, 0]])
}

/// Tables like those of a laptop with an AMD processor: the touchpad says what it is only after asking who runs the machine.
pub fn laptop(pad: &[B]) -> B {
    let questions = [0xF7, 0xF6, 0xDF, 0x3C, 0x67, 0x42, 0x55, 0x45, 0xAD, 0x05, 0xB3, 0x0A, 0x3D, 0x89, 0x38, 0xDE];
    let since = |year| op(&[0x92, 0x95], &[path("OSYS"), int(year)]);
    let mut touch = vec![
        name("_HID", text("XXXX0000")),
        name("_CID", text("PNP0C50")),
        name("_UID", int(1)),
        name("SBFB", buffer(&list(&[i2c(0x15, 400_000, "\\_SB.I2CA")]))),
        name("SBFG", buffer(&list(&[pin(9, true, "\\_SB.GPIO")]))),
        method("_INI", 0, &[
            op(&[0x8B], &[path("SBFB"), int(16), path("BADR")]),
            when(op(&[0x93], &[path("TPTY"), int(3)]), &[store(text("MSFT0001"), path("_HID")), store(int(0x2C), path("BADR"))]),
        ]),
        method("_STA", 0, &[when(since(2012), &[give(int(15))]), otherwise(&[give(int(0))])]),
        method("_DSM", 4, &[
            when(op(&[0x93], &[arg(0), buffer(&questions)]), &[
                when(op(&[0x93], &[arg(2), int(0)]), &[give(buffer(&[3]))]),
                when(op(&[0x93], &[arg(2), int(1)]), &[give(int(0x20))]),
            ]),
            otherwise(&[give(buffer(&[0]))]),
        ]),
        method("_CRS", 0, &[when(since(2012), &[give(op(&[0x84], &[path("SBFB"), path("SBFG"), vec![0]]))]), give(path("SBFB"))]),
    ];
    touch.extend_from_slice(pad);
    table(b"DSDT", &[
        region("GNVS", 0, 0x1000, 0x40),
        fields("GNVS", 0, &[("OSYS", 16), ("", 12), ("LIDS", 1), ("", 3), ("TPTY", 8)]),
        scope("\\_SB", &[
            method("_INI", 0, &[
                store(int(2000), path("OSYS")),
                when(op(&[0x5B, 0x12], &[path("\\_OSI"), local(0)]), &[
                    when(call("\\_OSI", &[text("Windows 2009")]), &[store(int(2009), path("OSYS"))]),
                    when(call("\\_OSI", &[text("Windows 2015")]), &[store(int(2015), path("OSYS"))]),
                    when(call("\\_OSI", &[text("Linux")]), &[store(int(1000), path("OSYS"))]),
                ]),
            ]),
            device("GPIO", &[
                name("_HID", text("AMDI0030")),
                method("_CRS", 0, &[name("RBUF", buffer(&list(&[memory(0xFED8_1500, 0x400)]))), give(path("RBUF"))]),
            ]),
            device("I2CA", &[
                name("_HID", text("AMDI0010")),
                name("RBUF", buffer(&list(&[memory(0, 0x1000)]))),
                method("_CRS", 0, &[op(&[0x8A], &[path("RBUF"), int(4), path("BASE")]), store(int(0xFEDC_2000), path("BASE")), give(path("RBUF"))]),
                method("FMCN", 0, &[name("PKG", pack(&[int(0x64), int(0xB4), int(0x1E)])), give(path("PKG"))]),
                method("_STA", 0, &[give(int(15))]),
            ]),
        ]),
        scope("\\_SB.I2CA", &[device("TPDE", &touch)]),
    ])
}
