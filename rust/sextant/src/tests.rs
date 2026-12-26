use crate::aml::{Machine, ROOT, Trouble, Value, World};
use crate::find::{Pad, Pin, Place, needs, pads, unpack_id};
use crate::make::*;
use std::collections::BTreeMap;
use std::vec::Vec;
use std::{eprintln, format, vec};

#[derive(Default)]
struct Memory(BTreeMap<u64, u8>);

impl Machine for Memory {
    fn peek(&mut self, space: u8, address: u64, bytes: u8) -> Option<u64> {
        (space == 0).then(|| (0..u64::from(bytes)).rev().fold(0, |v, i| v << 8 | u64::from(self.0.get(&address.wrapping_add(i)).copied().unwrap_or(0))))
    }
}

fn run(body: &[B], args: &[Value]) -> Result<Value, Trouble> {
    let t = table(b"DSDT", &[method("TEST", args.len() as u8, body)]);
    let mut w = World::new(Memory::default());
    w.load(&t)?;
    assert_eq!(w.skipped, 0);
    w.ask(ROOT, b"TEST", args)
}

fn is_int(v: Result<Value, Trouble>, wanted: u64) {
    match v {
        Ok(Value::Int(i)) => assert_eq!(i, wanted),
        other => panic!("{other:?} instead of {wanted}"),
    }
}

fn is_bytes(v: Result<Value, Trouble>, wanted: &[u8]) {
    match v {
        Ok(Value::Bytes(b) | Value::Text(b)) => assert_eq!(*b.borrow(), wanted),
        other => panic!("{other:?} instead of {wanted:?}"),
    }
}

fn found(t: &[u8], memory: &[(u64, u8)]) -> Vec<Pad> {
    let mut w = World::new(Memory(memory.iter().copied().collect()));
    w.load(t).unwrap();
    assert_eq!(w.skipped, 0);
    pads(&mut w)
}

#[test]
fn a_laptop_says_where_its_touchpad_is() {
    let one = found(&laptop(&[]), &[]);
    let wanted = Pad {
        path: "\\_SB.I2CA.TPDE".into(),
        id: "XXXX0000".into(),
        bus: Place::Memory(0xFEDC_2000),
        pace: Some([0x64, 0xB4, 0x1E]),
        speed: 400_000,
        address: 0x15,
        register: Some(0x20),
        pin: Some(Pin { pins: 0xFED8_1500, number: 9, low: true }),
    };
    assert_eq!(one, vec![wanted]);
    assert_eq!(one[0].line(), "pad\tXXXX0000\tmemory\tfedc2000\t64\tb4\t1e\t61a80\t15\t20\tfed81500\t9\t1");
    let two = found(&laptop(&[]), &[(0x1004, 3)]);
    assert_eq!((two[0].id.as_str(), two[0].address), ("MSFT0001", 0x2C));
}

#[test]
fn what_is_absent_is_not_found() {
    assert!(found(&laptop(&[method("_STA", 0, &[give(int(0))])]), &[]).is_empty());
    assert!(found(&laptop(&[name("_CID", text("PNP0C51"))]), &[]).is_empty());
    assert!(found(&laptop(&[method("_CRS", 0, &[give(int(3))])]), &[]).is_empty());
    let silent = found(&laptop(&[method("_DSM", 4, &[give(path("NONE"))])]), &[]);
    assert_eq!(silent[0].register, None);
}

#[test]
fn a_bus_on_pci_is_told_by_its_place() {
    let t = table(b"DSDT", &[scope("\\_SB", &[device("PCI0", &[
        name("_HID", int(eisa("PNP0A08"))),
        device("I2C1", &[name("_ADR", int(0x0015_0001)), device("TPD0", &[
            name("_HID", text("ELAN0001")),
            name("_CID", pack(&[int(eisa("PNP0C50"))])),
            name("_CRS", buffer(&list(&[i2c(0x15, 100_000, "\\_SB.PCI0.I2C1"), pin(7, false, "\\_SB.PCI0")]))),
        ])]),
    ])])]);
    let one = &found(&t, &[])[0];
    assert_eq!((one.bus, one.speed, one.register, one.pin, one.pace), (Place::Pci { device: 0x15, function: 1 }, 100_000, None, None, None));
    assert_eq!(one.line(), "pad\tELAN0001\tpci\ta9\t0\t0\t0\t186a0\t15\t0\t0\t0\t0");
}

#[test]
fn numbers_are_reckoned_as_the_tables_mean_them() {
    let nothing = || vec![0u8];
    let sum = |code: u8, a, b| op(&[code], &[int(a), int(b), nothing()]);
    for (code, a, b, wanted) in [(0x72, 5, 7, 12), (0x74, 5, 7, u64::MAX - 1), (0x77, 6, 7, 42), (0x79, 1, 9, 512), (0x79, 1, 64, 0), (0x7A, 512, 9, 1), (0x7B, 12, 10, 8), (0x7D, 12, 10, 14), (0x7F, 12, 10, 6), (0x85, 17, 5, 2)] {
        is_int(run(&[give(sum(code, a, b))], &[]), wanted);
    }
    is_int(run(&[op(&[0x78], &[int(17), int(5), local(0), local(1)]), give(op(&[0x72], &[op(&[0x77], &[local(1), int(10), nothing()]), local(0), nothing()]))], &[]), 32);
    assert_eq!(run(&[give(sum(0x85, 1, 0))], &[]).unwrap_err(), Trouble::Wrong);
    is_int(run(&[give(op(&[0x81], &[int(0x90), nothing()]))], &[]), 8);
    is_int(run(&[give(op(&[0x82], &[int(0x90), nothing()]))], &[]), 5);
    is_int(run(&[give(op(&[0x5B, 0x28], &[int(0x1234), nothing()]))], &[]), 1234);
    is_int(run(&[give(op(&[0x5B, 0x29], &[int(1234), nothing()]))], &[]), 0x1234);
    is_int(run(&[give(op(&[0x92, 0x93], &[int(3), int(4)]))], &[]), u64::MAX);
    is_int(run(&[give(op(&[0x90], &[int(3), int(0)]))], &[]), 0);
    is_int(run(&[give(op(&[0x99], &[text("0x1F"), nothing()]))], &[]), 31);
}

#[test]
fn loops_and_choices_go_the_right_way() {
    let body = [
        store(int(0), local(0)),
        store(int(0), local(1)),
        during(int(1), &[
            op(&[0x75], &[local(0)]),
            when(op(&[0x94], &[local(0), int(10)]), &[vec![0xA5]]),
            when(op(&[0x7B], &[local(0), int(1), vec![0]]), &[vec![0x9F]]),
            op(&[0x72], &[local(1), local(0), local(1)]),
        ]),
        when(op(&[0x93], &[local(1), int(30)]), &[store(int(7), local(2))]),
        otherwise(&[store(int(8), local(2))]),
        give(op(&[0x72], &[local(1), local(2), vec![0]])),
    ];
    is_int(run(&body, &[]), 37);
}

#[test]
fn copies_are_copies_and_references_are_not() {
    let body = [
        name("BUFF", buffer(&[1, 2, 3, 4])),
        store(path("BUFF"), local(0)),
        store(int(9), op(&[0x88], &[local(0), int(1), vec![0]])),
        op(&[0x8B], &[path("BUFF"), int(2), path("LAST")]),
        store(int(0xBBAA), path("LAST")),
        give(op(&[0x73], &[local(0), path("BUFF"), vec![0]])),
    ];
    is_bytes(run(&body, &[]), &[1, 9, 3, 4, 1, 2, 0xAA, 0xBB]);
    let t = table(b"DSDT", &[
        method("SET1", 1, &[store(int(5), arg(0))]),
        method("TEST", 0, &[store(int(1), local(0)), call("SET1", &[op(&[0x71], &[local(0)])]), call("SET1", &[local(1)]), give(local(0))]),
    ]);
    let mut w = World::new(Memory::default());
    w.load(&t).unwrap();
    is_int(w.ask(ROOT, b"TEST", &[]), 5);
}

#[test]
fn packages_and_words() {
    let p = || pack(&[int(4), text("abc"), pack(&[int(6), int(7)]), buffer(&[8])]);
    let at = |of: B, i| op(&[0x83, 0x88], &[of, int(i), vec![0]]);
    is_int(run(&[store(p(), local(0)), give(op(&[0x87], &[local(0)]))], &[]), 4);
    is_int(run(&[store(p(), local(0)), give(at(at(local(0), 2), 1))], &[]), 7);
    is_bytes(run(&[store(p(), local(0)), give(op(&[0x73], &[at(local(0), 1), int(0xD), vec![0]]))], &[]), b"abcD");
    is_int(run(&[give(op(&[0x89], &[pack(&[int(3), int(5), int(9)]), vec![1], int(9), vec![0], int(0), int(0)]))], &[]), 2);
    is_bytes(run(&[give(op(&[0x9E], &[text("firmware"), int(4), int(9), vec![0]]))], &[]), b"ware");
    is_int(run(&[give(op(&[0x93], &[text("one"), text("one")]))], &[]), u64::MAX);
    assert!(matches!(run(&[store(p(), local(0)), give(at(local(0), 4))], &[]), Err(Trouble::Wrong)));
}

#[test]
fn what_is_written_is_read_back_but_never_leaves() {
    let t = table(b"DSDT", &[
        region("MINE", 0, 0x100, 16),
        fields("MINE", 3, &[("AAAA", 4), ("BBBB", 12), ("CCCC", 32), ("", 16), ("DDDD", 64)]),
        method("TEST", 0, &[store(int(0xFED), path("BBBB")), store(int(0x1234_5678), path("CCCC")), give(path("BBBB"))]),
        method("NEXT", 0, &[give(path("CCCC"))]),
        method("HIGH", 0, &[give(path("AAAA"))]),
    ]);
    let before: BTreeMap<u64, u8> = [(0x100, 0x5A), (0x101, 0x11)].into();
    let mut w = World::new(Memory(before.clone()));
    w.load(&t).unwrap();
    is_int(w.ask(ROOT, b"TEST", &[]), 0xFED);
    is_int(w.ask(ROOT, b"NEXT", &[]), 0x1234_5678);
    is_int(w.ask(ROOT, b"HIGH", &[]), 0xA);
    assert_eq!(w.machine.0, before);
    assert!(w.ask(ROOT, b"DDDD", &[]).is_ok());
    let outside = table(b"DSDT", &[region("TINY", 0, 0, 2), fields("TINY", 1, &[("", 12), ("OVER", 8)])]);
    let mut w = World::new(Memory::default());
    w.load(&outside).unwrap();
    assert_eq!(w.ask(ROOT, b"OVER", &[]).unwrap_err(), Trouble::Wrong);
}

#[test]
fn a_table_that_never_ends_is_given_up() {
    assert_eq!(run(&[during(int(1), &[vec![0xA3]])], &[]).unwrap_err(), Trouble::Long);
    let t = table(b"DSDT", &[method("TEST", 0, &[give(call("TEST", &[]))])]);
    let deep = std::thread::Builder::new().stack_size(200 * 1024).spawn(move || {
        let mut w = World::new(Memory::default());
        w.load(&t).unwrap();
        assert_eq!(w.ask(ROOT, b"TEST", &[]).unwrap_err(), Trouble::Deep);
        let mut nest = int(1);
        for _ in 0..500 {
            nest = op(&[0x72], &[nest, int(1), vec![0]]);
        }
        let t = table(b"DSDT", &[method("TEST", 0, &[give(nest)])]);
        let mut w = World::new(Memory::default());
        w.load(&t).unwrap();
        assert_eq!(w.ask(ROOT, b"TEST", &[]).unwrap_err(), Trouble::Deep);
        let mut nest = pack(&[int(1)]);
        for _ in 0..200 {
            nest = pack(&[nest]);
        }
        let t = table(b"DSDT", &[name("TEST", nest)]);
        let mut w = World::new(Memory::default());
        w.load(&t).unwrap();
        assert!(w.ask(ROOT, b"TEST", &[]).is_err());
        let mut nest = when(int(1), &[]);
        for _ in 0..200 {
            nest = when(int(1), &[nest]);
        }
        let mut scopes = device("LAST", &[]);
        for _ in 0..300 {
            scopes = device("DEEP", &[scopes]);
        }
        let mut w = World::new(Memory::default());
        let t = table(b"DSDT", &[nest]);
        w.load(&t).unwrap();
        let t = table(b"DSDT", &[scopes]);
        w.load(&t).unwrap();
    });
    deep.unwrap().join().unwrap();
}

#[test]
fn one_bad_piece_does_not_spoil_the_rest() {
    let t = table(b"DSDT", &[
        scope("\\_SB", &[device("BAD1", &[store(int(1), path("NONE")), name("LOST", int(1))]), device("GOOD", &[name("KEPT", int(2))])]),
        scope("\\NONE", &[name("GONE", int(3))]),
        name("LAST", int(4)),
    ]);
    let mut w = World::new(Memory::default());
    w.load(&t).unwrap();
    assert_eq!(w.skipped, 2);
    let good = w.named(ROOT, "\\_SB.GOOD").unwrap();
    is_int(w.ask(good, b"KEPT", &[]), 2);
    is_int(w.ask(ROOT, b"LAST", &[]), 4);
}

#[test]
fn ids_and_resources() {
    assert_eq!(unpack_id(0x500C_D041), "PNP0C50");
    assert_eq!(eisa("PNP0C50"), 0x500C_D041);
    let n = needs(&list(&[vec![0x22, 0, 4], memory(0xFED8_1500, 0x400), pin(0x109, true, "\\_SB.GPIO"), i2c(0x2C, 400_000, "^^I2CB")]));
    assert_eq!(n.memory, Some(0xFED8_1500));
    assert_eq!(n.i2c, Some((0x2C, 400_000, "^^I2CB".into())));
    assert_eq!(n.pin, Some((0x109, true, "\\_SB.GPIO".into())));
    assert_eq!(needs(&[0x8E, 0xFF, 0xFF, 1]), Default::default());
}

#[test]
fn a_part_of_a_buffer_must_lie_inside_it() {
    let part = |at, bits| [name("BUFF", buffer(&[1, 2, 3, 4])), op(&[0x5B, 0x13], &[path("BUFF"), int(at), int(bits), path("PART")]), give(path("PART"))];
    is_int(run(&part(8, 24), &[]), 0x04_0302);
    for (at, bits) in [(8, 25), (33, 1), (0, 0), (0, 1 << 40), (u64::MAX, 2)] {
        assert_eq!(run(&part(at, bits), &[]).unwrap_err(), Trouble::Wrong);
    }
}

#[test]
fn what_a_method_names_is_gone_when_it_ends() {
    let t = table(b"DSDT", &[
        method("TEST", 1, &[
            when(op(&[0x93], &[arg(0), int(1)]), &[name("TEMP", int(7)), give(path("TEMP"))]),
            give(op(&[0x5B, 0x12], &[path("TEMP"), local(0)])),
        ]),
    ]);
    let mut w = World::new(Memory::default());
    w.load(&t).unwrap();
    is_int(w.ask(ROOT, b"TEST", &[Value::Int(1)]), 7);
    assert_eq!(w.named(ROOT, "\\TEST.TEMP"), None);
    is_int(w.ask(ROOT, b"TEST", &[Value::Int(2)]), 0);
}

#[test]
fn a_controller_that_is_absent_is_not_used() {
    let other = |there| table(b"SSDT", &[device("\\_SB.I2CB", &[
        name("_HID", text("AMDI0010")),
        name("_CRS", buffer(&list(&[memory(0xFEDC_3000, 0x1000)]))),
        name("_STA", int(there)),
    ])]);
    let first = laptop(&[name("SBFB", buffer(&list(&[i2c(0x15, 400_000, "\\_SB.I2CB")])))]);
    for (there, pads_found) in [(15, 1), (0, 0)] {
        let second = other(there);
        let mut w = World::new(Memory::default());
        w.load(&first).unwrap();
        w.load(&second).unwrap();
        assert_eq!((w.skipped, pads(&mut w).len()), (0, pads_found));
    }
}

#[test]
fn many_devices_beside_each_other_are_not_deep() {
    let names: Vec<_> = (0..400).map(|i| format!("D{i:03}")).collect();
    let mut all: Vec<B> = names.iter().map(|n| device(n, &[name("_UID", int(1))])).collect();
    all.push(name("LAST", int(4)));
    let t = table(b"DSDT", &all);
    let mut w = World::new(Memory::default());
    w.load(&t).unwrap();
    assert_eq!((w.skipped, w.devices().len()), (0, 400));
    is_int(w.ask(ROOT, b"LAST", &[]), 4);
}

#[test]
fn only_what_is_understood_is_told() {
    let odd = table(b"SSDT", &[scope("\\_SB.GPIO", &[name("_HID", text("INTC1055"))]), scope("\\_SB.I2CA", &[method("FMCN", 0, &[give(pack(&[int(0), int(9), int(9)]))])])]);
    let first = laptop(&[]);
    let mut w = World::new(Memory::default());
    w.load(&first).unwrap();
    w.load(&odd).unwrap();
    let one = &pads(&mut w)[0];
    assert_eq!((one.address, one.pin, one.pace), (0x15, None, None));
    let mut after = list(&[memory(0, 8)]);
    after.extend(memory(0x1000, 8));
    assert_eq!(needs(&after).memory, None);
}

struct Dice(u64);

impl Dice {
    fn roll(&mut self, below: usize) -> usize {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        (self.0 % below as u64) as usize
    }
}

#[test]
fn broken_tables_do_no_harm() {
    let good = laptop(&[]);
    let workers: Vec<_> = (0..6u64)
        .map(|seed| {
            let good = good.clone();
            std::thread::Builder::new()
                .stack_size(1024 * 1024)
                .spawn(move || {
                    let mut dice = Dice(0x9E37_79B9_7F4A_7C15 ^ (seed + 1) * 0x1234_5677);
                    let mut survived = 0;
                    for _ in 0..4000 {
                        let mut t = good.clone();
                        for _ in 0..1 + dice.roll(6) {
                            let at = 36 + dice.roll(t.len() - 36);
                            match dice.roll(4) {
                                0 => t[at] = dice.roll(256) as u8,
                                1 => t[at] ^= 1 << dice.roll(8),
                                2 => drop(t.drain(at..(at + dice.roll(9)).min(t.len()))),
                                _ => {
                                    let from = 36 + dice.roll(t.len() - 36);
                                    let piece = t[from..(from + dice.roll(40)).min(t.len())].to_vec();
                                    drop(t.splice(at..at, piece));
                                }
                            }
                        }
                        let mut w = World::new(Memory::default());
                        let _ = w.load(&t);
                        survived += pads(&mut w).len();
                    }
                    for _ in 0..4000 {
                        let ops = [0x08, 0x10, 0x12, 0x14, 0x5B, 0x60, 0x68, 0x70, 0x72, 0x88, 0xA0, 0xA2, 0xA4, 0x82, 0x81, 0x80, b'A', b'_', 0x00, 0x01, 0x0A, 0x11];
                        let mut t = vec![0u8; 36];
                        t.extend((0..dice.roll(300)).map(|_| if dice.roll(3) == 0 { dice.roll(256) as u8 } else { ops[dice.roll(ops.len())] }));
                        let mut w = World::new(Memory::default());
                        let _ = w.load(&t);
                        let _ = pads(&mut w);
                        let _ = needs(&t[36..]);
                    }
                    survived
                })
                .unwrap()
        })
        .collect();
    let survived: usize = workers.into_iter().map(|w| w.join().unwrap()).sum();
    assert!(survived > 1000, "{survived}");
}

/// With `SEXTANT_TABLES` naming a folder, reads the real tables in it.
#[test]
fn real_tables_are_read_whole() {
    let Ok(folder) = std::env::var("SEXTANT_TABLES") else { return };
    let mut names: Vec<_> = std::fs::read_dir(folder).unwrap().map(|e| e.unwrap().path()).collect();
    names.sort();
    let tables: Vec<Vec<u8>> = names.iter().map(|p| std::fs::read(p).unwrap()).filter(|t| t.starts_with(b"DSDT") || t.starts_with(b"SSDT")).collect();
    let mut w = World::new(Memory::default());
    for t in &tables {
        w.load(t).unwrap();
    }
    let devices = w.devices();
    let mut told = format!("{} tables, {} names, {} devices, {} pieces skipped\n", tables.len(), w.count(), devices.len(), w.skipped);
    for pad in pads(&mut w) {
        told += &format!("{} {}\n", pad.path, pad.line());
    }
    eprintln!("{told}{} answers the machine did not give", w.unknown);
    assert!(!devices.is_empty());
}
