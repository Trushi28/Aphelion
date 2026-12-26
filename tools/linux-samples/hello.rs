use std::{collections::BTreeMap, fs, io::Write, process::Command, thread};

fn main() {
    if let Some(word) = std::env::args().nth(1) {
        println!("child {word}");
        std::process::exit(4);
    }
    let threads: Vec<_> = (0..8u64).map(|i| thread::spawn(move || (0..100_000u64).map(|x| x * i % 7).sum::<u64>())).collect();
    let sums: Vec<u64> = threads.into_iter().map(|t| t.join().unwrap()).collect();
    println!("rust {sums:?}");
    fs::File::create("rs.txt").unwrap().write_all(b"hello").unwrap();
    println!("{}", fs::read_to_string("rs.txt").unwrap());
    fs::remove_file("rs.txt").unwrap();
    println!("{:?}", fs::read("rs.txt").unwrap_err().kind());
    println!("{:?}", BTreeMap::from([("a", 1), ("b", 2)]));
    std::panic::set_hook(Box::new(|_| {}));
    println!("{}", std::panic::catch_unwind(|| Vec::<i32>::new()[3]).is_err());
    let child = Command::new("/proc/self/exe").arg("x").output().unwrap();
    println!("{} {:?}", String::from_utf8_lossy(&child.stdout).trim(), child.status.code());
}
