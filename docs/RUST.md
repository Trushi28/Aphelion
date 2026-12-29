# Native programs in Rust

`rust/aphelion` is a crate for programs that run on Aphelion itself, without the Linux host. It needs no other crate, is
`no_std` with `alloc`, and calls the kernel through the table in [RING3.md](RING3.md).

```rust
#![no_std]
#![no_main]
extern crate alloc;

use aphelion::{Start, println, thread};

aphelion::main!(run);

fn run(start: Start) -> aphelion::Result<()> {
    let sum = thread::spawn(|| (1..=100).sum::<u32>())?.join()?;
    println!("{} arguments, {sum}", start.args.len());
    if let Some(work) = &start.work {
        work.write("sum.txt")?.append(b"done\n")?;
    }
    Ok(())
}
```

An error that reaches the end is printed in words and becomes exit status 1. A panic is printed with its place and ends the
program with status 101.

| Module | What it holds |
| --- | --- |
| `file` | `Folder` and `File`. There are no global paths: a program can open only what lies under a folder it was given |
| `process` | `Launch`: a program, its words, its folders, its streams; `Process` to wait for it or end it |
| `io`, `channel` | byte streams, and messages of up to 256 bytes that can carry handles |
| `thread`, `sync` | threads, `Mutex`, `Signal` |
| `sound` | `Speaker`: ask for a voice to sing with or to listen with; see [SOUND.md](SOUND.md) |
| `pane` | windows: ask Cornea for one, hand it pictures, hear keys and the pointer; `rust/canvas` draws the pictures. See [RING3.md](RING3.md#windows) |
| `comet`, `cord` | conversations with other computers, and the two-way stream they arrive on; see [NETWORK.md](NETWORK.md) |
| `shared` | memory that two programs see |
| `time` | time since the start, wall time, sleeping |
| `handle` | what a program holds: rights, narrowing them, waiting for several things at once |

## Building one

Cargo 1.87 or newer is needed. On Debian and Ubuntu take it from `rustup` if the packaged one is older.

Put the source in `rust/samples/src/bin/NAME.rs`, then:

```sh
make rust                        # builds the samples and packs tour and helper
make build/rust/NAME.apx         # packs yours
make test-rust                   # the crates' own tests, on this computer
tools/ci-rust.sh 2               # runs the tour on Aphelion in QEMU
build/stellarfs put disk.img /NAME.apx build/rust/NAME.apx
```

`apxpack` turns the finished ELF file into an APX image, the same step the C++ programs take.

## Crates from others

Nothing is downloaded when you build. Copies of the crates that `rust/seal` needs are in `rust/vendor`, with their licences, and Cargo compares
each file with its checksum. `tools/vendor.py` makes the folder again after a change to a version; it needs the internet, leaves out
tests and examples, and keeps 20 crates by name only because Cargo wants to see them although nothing here uses them.

TLS needs more stack than the 32 KiB a program starts with. Call it from a thread, which has 256 KiB.

## Limits

- No `std`, so crates that need it do not build. Crates that are `no_std` with `alloc` usually do: `rustls` and the RustCrypto crates run in `bring`.
- The compiler runs on Linux, not on Aphelion.
- A panic ends the program; it cannot be caught.
- A thread that nobody joins keeps its stack until the program ends.
- The network is `aphelion::comet`, with calls, visitors, letters and names. `seal::Talk` puts TLS over any line. There is no HTTP library; `rust/comet/src/http.rs` has the little that `bring` needs.
