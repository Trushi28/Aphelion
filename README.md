```
                        ...............................
              ...........                             ...........
        .......                                                 .......
    .....         ___    ____  __  __________    ________  _   __     .....
  ...            /   |  / __ \/ / / / ____/ /   /  _/ __ \/ | / /         ...
 ..             / /| | / /_/ / /_/ / __/ / /    / // / / /  |/ /            ..
 .      *      / ___ |/ ____/ __  / /___/ /____/ // /_/ / /|  /              o
 ..           /_/  |_/_/   /_/ /_/_____/_____/___/\____/_/ |_/              ..
  ...                                                                     ...
    .....                                                             .....
        .......                                                 .......
              ...........                             ...........
                        ...............................
```

A from-scratch, non-POSIX x86_64 operating system, written in C++20.

[![CI](https://github.com/Trushi28/Aphelion/actions/workflows/ci.yml/badge.svg)](https://github.com/Trushi28/Aphelion/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

Aphelion boots through [Limine](https://github.com/limine-bootloader/limine) into a higher-half
freestanding kernel. It has no GRUB, no multiboot2, no legacy 8259 PIC and no VGA text mode. It is an
early-stage hobby project: the kernel, scheduler, storage drivers and filesystem work, and programs
run in ring 3 through a native syscall interface. Hosts for Windows (PE), Linux (ELF) and macOS
(Mach-O) programs run in user space.

## About

Aphelion is an experiment in building an operating system without inheriting POSIX. The native
interface, memory model, scheduler and filesystem are designed from scratch rather than copied from
Unix, and the hardware target is modern x86_64 only: no legacy interrupt controller, no VGA text mode,
no BIOS-era assumptions in the kernel. The long-term goal is a small system with a local AI assistant
built in, described under [Goals](#goals).

## Features

- Limine boot protocol, hybrid BIOS + UEFI ISO
- x2APIC with automatic xAPIC fallback, IOAPIC, ACPI MADT parsing, SMP
- Buddy physical memory allocator and the kernel's own page tables
- Preemptive MLFQ scheduler with per-core run queues and work-stealing
- Storage drivers for virtio-blk, AHCI/SATA (NCQ) and NVMe, behind one block-device interface
- Stellar FS, a copy-on-write filesystem with a B+tree catalog, CRC32 checksums, O(1) snapshots, B+tree directories,
  extent-table files for fragmented disks, path resolution, atomic rename, typed status codes,
  twin checksummed superblocks, flush-ordered crash-consistent commits and an fsck-style `check()`
- Cornea, a Unicode terminal console on the framebuffer: JetBrains Mono at three sizes, 24-bit colour, box drawing and
  braille, a RAM backbuffer with pixel scrolling
- PS/2 keyboard and serial input through one key-event queue, a kernel log ring and ACPI/keyboard-controller reboot
- Mice, tablets, touch screens and touchpads that are read by the description they give of themselves, over USB and I2C, with gestures (never tried
  on a real touchpad)
- Windows: a second Cornea in ring 3 puts them together, shows only finished frames, and comes back with every window in its place when it falls
- Halo, where Aphelion starts: a desktop with a home screen, windows side by side or floating, an overview, four spaces, notes, clock, sound and network.
  You click, or you say what you want in one line that shows what Enter will do. The same shell works as plain text, also over a serial line
- Visit, which shows web pages as text with links, search boxes and other forms that work (no pictures, scripts or films, so many modern sites will not work)
- Music, with your songs in a list, and Settings for the screen, sound, clock, pointer and network
- Snake and Pacman, once as programs of Aphelion with windows and sound, and once as Windows programs in text, all with the same rules
- Nebula, a non-POSIX namespace: `realm:/path` names over RAM, the Stellar disk, read-only snapshots and live kernel
  state, with Unicode names, partial I/O over whole-file Stellar handles and cross-realm copy
- The Desk, where your files are: name what you want and it appears, point at it with numbers, and a line says in plain
  words what Enter will do. Things live in constellations instead of folders, one thing can be in several, and you can
  look at how they were `yesterday`. It works by keyboard, by mouse as an explorer with pictures and a time slider, and as plain text
- Moons: helpers that are described by the promise they keep instead of by how to start them, with a keeper that runs, rests
  and explains them
- Sound: a driver for Intel HD Audio and Chorus, a mixer in ring 3. Wave files and tunes written in words play while you work,
  `record` listens, and Windows and Linux programs can play too (never tried on a real speaker)
- An `aphelion` crate for native programs in Rust
- Programs of other systems, unmodified and in user space: Linux command-line programs, Windows programs with and without windows, and small macOS
  programs, also with windows. What works and what does not is listed for [Linux](docs/LINUX.md), [Windows](docs/WINDOWS.md) and [macOS](docs/MACOS.md)
- Helm, a line shell for repairs, scripts and tests: plain words (`list`, `read`, `copy`, `find`), typed rows flowing through pipes, rows you can point at
  with `@1`, blocks, words you teach it, sums with units, `undo` for files, colours and suggestions while you type, a
  guided tour, and full-screen programs such as `vim` and `less` on the same terminal. In Halo it is a window called Shell
- Two boot entries from one ISO: a shell and a test suite
- RTC wall clock plus a tick counter, so files carry real modification times

## Goals

None of the following exists yet. This is the direction:

- **Small footprint.** Keep the whole resident system, including the AI runtime, within 100 to 200 MiB of RAM.
- **On-device AI model, written in Rust.** A lightweight local model with no Python in the stack.
- **Voice assistant.** Speech recognition and command execution in the style of Siri, built as a
  separate service from the model.

## Roadmap

- [x] Boot, memory management, SMP, scheduler
- [x] Block drivers and Stellar FS
- [x] User space: ring 3, system calls, processes, threads, handles and channels, memory objects, files and pipes
- [x] ELF loader for command-line programs, 64-bit and 32-bit, static and dynamic: 77 commands, from `coreutils` and `bash` to `sqlite3` and `ninja`, give the same output as on Linux (tested in QEMU; `fork`, sockets, job control on a live terminal, and full-screen programs such as `vim` and `less` work)
- [x] PE loader for console programs, 64-bit and 32-bit: an unmodified MSVC-built `ninja.exe` builds a project on Aphelion, C++ programs run with Microsoft's own `msvcp140.dll`, and the official Windows build of NetHack 5 can be played, saved and continued (tested in QEMU)
- [x] Windows for Windows programs, 64-bit and 32-bit: menus, buttons, text fields, lists, dialogs, clipboard and settings, beside native windows (tested in QEMU; 950 lines of what such programs see were compared with Wine; no Direct3D, no toolbars or list views)
- [x] Mach-O loader for 64-bit x86 command-line programs: 67 commands, from `bash` and coreutils to `sqlite3`, give the same output and status on Aphelion as with the same loader on Linux (tested in QEMU, never compared with a real Mac; sockets work)
- [x] Windows for macOS programs, a small part of Objective-C, `Foundation` and `AppKit`: menus, buttons, text, tables, drawing, Open and Save, beside native windows and Windows ones (tested in QEMU with our own small samples, never compared with a real Mac; only programs that build their windows in code: no nib files, no Auto Layout, no Swift)
- [x] A crate for native Rust programs, and moons, the background helpers (tested in QEMU; the crate is `no_std`, and the compiler itself does not run on Aphelion)
- [x] Sound: Intel HD Audio playback and recording, mixed in ring 3, for native, Windows and Linux programs (tested in QEMU, where every sample is compared; no real speaker or microphone yet)
- [x] Network: virtio and Intel e1000 cards, TCP, UDP, DHCP and DNS in ring 3, for native, Linux, macOS and Windows programs (tested in QEMU, where every download is compared; no real card yet, no IPv6)
- [x] `https`: tried first for every address on the Desk, with certificates checked against Mozilla's list (`rustls`, in ring 3; no revocation checks)
- [ ] Voice pipeline
- [ ] On-device model runtime

## Building

Requires a C++20 compiler (`g++` or `x86_64-elf-g++`), Rust 1.87 or newer (`cargo`; the crates it needs are in `rust/vendor`, none are downloaded), `nasm`, `xorriso`, `mtools`, `git` and QEMU.
Limine is downloaded automatically on the first build.

```sh
# Arch
sudo pacman -S base-devel rust git nasm libisoburn mtools qemu-system-x86

# Debian / Ubuntu
sudo apt install build-essential git nasm xorriso mtools qemu-system-x86 qemu-utils
# and Rust from https://rustup.rs if the packaged one is older than 1.87
# for make test-pehost32, test-machhost, ci-linux.sh, ci-net.sh and ci-sound.sh: lib32-gcc-libs (Arch, multilib) or g++-multilib
```

```sh
make iso            # build the kernel and build/aphelion.iso (-O2)
make iso OPT=-O0    # unoptimized build for debugging; objects rebuild when OPT changes
make iso FPU=1      # x87/SSE2/AVX on every core, saved per Satellite (kernel code itself stays general-register only)
make iso FACE=desk  # an image that starts with the Desk instead of Halo (FACE=line: with Helm)
make run            # boot in QEMU, with KVM if this computer has it, a sound card and a mouse that needs no catching
make run-smp        # boot with 4 cores
make run AUDIO=pa   # sound goes to PipeWire, PulseAudio, ALSA or macOS, whichever is found; name one to choose it, or none for silence
make run MIC=1      # Aphelion may also use this computer's microphone (off if nothing is said)
make run-nvme       # boot with an NVMe disk (SMP=4 for four cores)
make run-ahci       # boot with an AHCI/SATA disk
make run-headless   # serial output only
make run-test       # build the self-test image (build/aphelion-test.iso) and boot it headless; this is what CI runs
make rust           # the Rust sample programs, packed for Aphelion
make test-rust      # the Rust crate and the keeper of the moons on the host
make test-stellar   # run the filesystem tests on the host, without QEMU
make test-sched     # boot words, timer maths, run queues and the MLFQ policy on the host
make test-console   # UTF-8, terminal emulator, font blob and incremental rendering on the host
make test-input     # scancode and ANSI key decoders and the kernel log ring on the host
make test-hid       # descriptions of mice, tablets, touchpads and keyboards, real, made up and broken
make test-touch     # the touchpad drivers against a made-up I2C chip that jams, lies and pauses
make test-usb       # USB descriptor walker, BOT and SCSI builders, boot-stick identification and free-space rules
make test-usbtree   # the real hub and keyboard code on a fake bus where devices are pulled out, fail and lie
make test-usbstor   # the real USB storage layer against a fake stick: only the boot stick is ever written
make test-names     # names and addresses of other computers, against the C library of this one
make test-mm        # buddy allocator, kernel heap (including 4 threads), page tables and DMA table on the host
make test-userland  # copies to and from user memory, the system call numbers, mappings and the start-up message
make test-helm      # Helm, its parser and its words; test-desk and test-deskfar for the Desk, test-games for the rules of the games
make test-nebula    # the realms; test-lens and test-lens-types for the handles underneath
make test-hda       # the sound driver against a made-up chip
make test-acpi      # the search for the power-off values in the firmware's tables
make test-elfhost   # the Linux host next to the real Linux; test-elf for damaged files
make test-pehost    # Windows programs on this computer, without Aphelion; test-pehost32 for 32-bit ones, test-pe for damaged files
make test-machhost  # macOS programs on this computer, without Aphelion; test-macho for damaged files
make bench-stellar  # filesystem scaling benchmark on sparse virtual disks up to 8 GiB
make crash-fuzz     # kill QEMU at random instants, fsck the crashed disk, boot it again (FUZZ_KIND, FUZZ_CORES, FUZZ_ROUNDS)
make reset-disk     # delete disk.img so the next run formats a fresh filesystem
```

The first run creates `disk.img`, a 64 MB raw disk. The filesystem on it is independent of the
block driver, so switching between virtio-blk, AHCI and NVMe keeps the same files. Run
`make reset-disk` to start with a fresh filesystem.
`make iso` generates a Limine menu with two entries, **Aphelion Shell** and **Aphelion Test**.
`make iso PROFILE=usb` builds the variant meant for real hardware: the shell entry passes `storage=usb` and the
test entry `storage=off`, so no AHCI, NVMe or virtio driver ever starts and nothing on the machine's own drives can be
touched. The shell is the default in both profiles, so every `make run*` boots the shell; pick **Aphelion Test** in the menu for the self-tests, or use `make test-iso` / `make run-test`. `BOOT_DEFAULT=shell|test` and `MENU_TIMEOUT=<seconds>` change the selection.

```sh
make iso PROFILE=usb
```

Then write `build/aphelion.iso` to the whole stick. With Rufus choose **DD Image mode** when asked; `dd if=build/aphelion.iso
of=/dev/sdX` does the same. Check the device name twice: that command overwrites whatever it names.

### Using the stick as storage

With `storage=usb` the kernel starts the xHCI controller, finds the USB mass-storage drives and decides which one it
booted from: first by the GPT disk GUID that Limine reports, then by the ISO volume id (`APH` plus a hash of the
build). Only a drive that matches is ever written, and only in the free space after the image: the kernel keeps a
1 MiB gap behind the image and the backup partition table and needs at least 16 MiB. That free space is the
"window". `usb` lists the drives and what was decided for each, `storage` shows the window, and `storage init erase`
formats it after you type the size back to confirm. The window is mounted automatically on later boots.

What this means in practice:

- Use a stick larger than the image and write it in **DD mode**. Rufus's ISO/FAT32 mode makes one partition covering
  the whole stick, which leaves no provable free space, so the kernel refuses to use it.
- Two sticks written from the same ISO cannot be told apart, so with both plugged in neither gets a window.
- The stick may sit behind a hub, but not in the USB 3 half of one. UAS-only drives and 4096-byte-sector drives are not supported yet.
- USB keyboards work in every mode, also behind hubs and when they are plugged in later. The Desk says when one comes or goes, and `devices` shows
  everything that is plugged in.
- `sunset` uses the ACPI S5 sleep state (the `_S5_` package is read from the DSDT without an AML interpreter) and falls
  back to the QEMU, Bochs and VirtualBox ports under a hypervisor. It is untested on real hardware.
- The `make run*` targets let QEMU behave like a machine: `restart` restarts the guest and `sunset` exits QEMU. To keep a
  crashed guest on screen instead, run `make run QEMU_EXIT="-no-reboot -no-shutdown"`; QEMU then shows "paused" after a
  clean `sunset` too, which is the flag, not a crash.

`make run-usb` and `make run-uefi-usb` boot the usb profile in QEMU from an emulated xHCI stick (`build/usb.img`,
the ISO padded to `USB_IMG_SIZE`, 256M by default).

## Halo, the desktop

Aphelion starts with Halo. Click what you see, or press the Star key (the Windows key) and say what you want. The ring at the bottom left
opens the same line over your windows, with everything you can click below it. The clock, the sound and the network at the bottom right open a panel with what is
playing, the loudness, the connection and a calendar.

| You say | What happens |
| --- | --- |
| `nethack`, `letter` | opens the program, page or song with that name, or offers what sounds like it |
| `wikipedia.org` · `look up comets` | opens that place in the web; reads about it in Wikipedia |
| `louder` · `sound 5` · `silence` | also with the volume keys, or by a click on the bars at the bottom |
| `left` · `right` · `whole` · `free` · `close` · `close all` | what happens to the window in front |
| `windows` · `space 2` · `home` | everything that is open; another set of windows; no window in the way |
| `12 * 7` · `time` | a sum; the time and the day |
| `files` · `shell` · `music` · `settings` | your files, in the window of the Desk; a line shell; your songs; how this computer should be |
| `snake` · `pacman` | a game: arrow keys, or the mouse. P is a pause, M turns its sounds off |
| `help` · `restart` · `turn off` | examples; the computer itself |

| Keys | |
| --- | --- |
| Star, or Alt+Space | the line, from anywhere |
| Alt+Tab · Alt+F4 | the next window; close this one |
| Star and an arrow | the window on that half, all over the screen, or free again |
| Star+1 to Star+4 | another space; with Shift the window comes along |
| Ctrl+Alt+Escape | the Desk as a text screen and back, whatever the windows are doing |

Programs that write text, from Aphelion, Linux, Windows or macOS, get a window of their own. If Halo should fall, it is back a moment later, and the windows stay.
`halo` on the Desk of an image built with `FACE=desk`, or in Helm, starts Halo as plain text with the same words.

Limits: films have no viewer yet; pages of the web show no pictures, and what they do with scripts does not happen; the only keyboard layout is the US one; letters exist for Latin, Greek and Cyrillic;
there is no lock screen and there are no users; all of it has only been tried in QEMU.

## The desk

The Desk has no prompt and no current folder. It shows your things. `files` in Halo opens it as a window with two faces, and **F4** or the
button at the top right goes from one to the other. Your place, what you chose and `undo` stay the same.

**By mouse** it is an explorer: constellations and kinds of things on the left, icons or a list in the middle, a closer look on the right.

| You do | What happens |
| --- | --- |
| click · Ctrl+click · Shift+click · draw a box | chooses one, one more, a row of them, everything in the box |
| double-click | opens a page to read or change, a picture, a song, a program in its own window |
| drag onto a constellation, or onto *Thrown away* | files them there; throws them away |
| right-click | everything else: rename, a second one, offer, undo, a new page |
| the clock, then the slider | the desk as it was; *Restore* brings a thing back from there |

At the bottom it says the words that do the same, such as `3 into trip`, so one face teaches the other.

**By keyboard** you say it. There are three habits to learn:

```
pages                 see: a kind of thing, a constellation, or any part of a name
2                     point: opens the second one
1 3 into trip         act: files two things in the constellation "trip"
```

While you type, the list already shows the result, and the line above says what Enter will do, for example `→ put lisbon plan.txt
into trip, a new constellation`. Each line narrows what you see, and Esc goes back a step.

| You type | What happens |
| --- | --- |
| `trip`, then `pages`, then `newest` | what is in trip; only the pages; in another order |
| `lisb` | everything with "lisb" in its name |
| `2 as packing list` · `2 away` · `2 twice` · `2 about` | a new name, throw away, a real copy, everything known about it |
| `2 out of trip` · `trip as holiday` · `fold trip` | take one out, rename the constellation, end it and keep its things |
| `undo` · `redo` | take back and repeat any of these, and any page you changed |
| `gone`, then `1 restore` | what you threw away, and one of them back; `empty gone` asks twice |
| `yesterday` · `pages 3 days ago` · `moments` | the desk as it was; `1 restore` brings a thing back from there |
| `new shopping list` · `jot call the bank` | a page to write on; a line added to the page called jots |
| `2 with vim` · `vim #2` · `snake` | start a program, with a thing or without |
| `play bells` · `read plan` | open the thing with that name |
| `12*30 + 4` · `2 GiB in MiB` | the answer is there before you press Enter |
| `again` · `call that tidy` | does your last line again; gives it a name |
| `it is 14:05` | tells the Desk and Halo what time it is where you are |
| `learn tidy` … `done`, then `tidy` | remembers what you do in between, as a thing called `tidy.routine` |
| `sky` · `stars` · `running` · `memory` · `log` | the constellations as star maps; a flight; the machine |

- **Constellations are not folders.** A thing can be in several and is still one thing: change it in one and it has changed
  in all. A star map draws each constellation from its things; an amber star shines in more than one.
- **The past is kept for you.** A moment is taken before the first change of every hour (`keep moment` takes one now). After
  a day one per day is kept, after a month one per week, after a year one per month. They are Stellar snapshots, so they
  cost only what changed.
- **Programs still get paths.** A Linux or Windows program sees the constellation you are in as its folder. `2 about` shows the path.
- **Put tools on a disk** with `tools/load-tools.sh IMAGE`: it copies `bash`, `vim`, `less`, `sqlite3` and others from a Linux
  computer into the constellation `tools`. They keep their own licences and are never part of this repository.

### Sound

Open a `.wav` file and it plays while you go on; the top line shows its name and its picture. `louder`, `softer` and `hush` do
what they say, and `record idea` listens until you `hush`. A page called `NAME.tune` is music in words, for example
`bell: c e g c5 | g - e .`; [Sound](docs/SOUND.md) explains the rest.

### Other computers

`bring example.org/map.png` puts a thing from the web on the desk while you go on. The line is secret whenever the other side can
do that, you are told when it is not, and a place that cannot prove who it is gets refused. `2 offer` lets other computers have what is
at 2, until you `recall` it. `comet` shows which program talks to whom, `recall` ends all of it, and `alone PROGRAM` starts a
program that cannot reach anybody. [Network](docs/NETWORK.md) explains the rest.

### Moons, the helpers in the background

A moon is a page such as `greeter.moon` that states a promise. Its keeper runs the program whenever the promise is broken:

```
runs  weather.apx Lisbon
keeps page weather.txt newer than 1 hour
needs clock
```

`moons` shows them with their phase: ○ new, ◐ waxing, ● full (the promise is kept), ◑ eclipsed (with the reason), × fallen
(it gave up after five falls). `2 rest`, `2 wake` and `edit 2` act on one, and opening it shows its diary. There is nothing
to install or enable; see [Moons](docs/MOONS.md).

Limits: at most 64 constellations and 16384 things are shown; a folder inside a constellation appears as one bundle, which
can be opened and moved but not copied or brought back from the past whole; a page holds 1 MiB; pictures are PNG, BMP and
ordinary JPEG (not progressive ones, GIF or WebP), and films have no viewer yet; `undo` reaches back 32 changes and ends with the Desk,
while `gone` and moments stay; without a disk there are no moments and a thing is in one constellation at most; times are in UTC until you
say what time it is, and summer time does not come by itself; the mouse works in the window only, not on the text screen.

## Helm, the shell for repairs

You do not need Helm to use Aphelion. In Halo it is the window called Shell; it has every word but a few that only the kernel can do, `help` lists what is there, and
`leave` or Ctrl+D closes it. `helm` on the text screen of the Desk (Ctrl+Alt+Escape goes there) opens the one in the kernel, and `desk` comes back. It also
appears by itself if the Desk cannot start. It is a tool for exact work, scripts and disk care, and most of the boot tests drive it. `make iso FACE=line` builds an image that starts with it, and `FACE=desk` one that starts with the Desk.

It greets you as `aphelion <location> ▸`. Locations look like `ram:/notes`, `disk:/proj/src`, `snap:/3/proj` and
`sys:/memory`; a colon before the first slash names a realm, and `./a:b` spells a file whose name contains a colon.

| Realm | What it is |
| --- | --- |
| `ram` | memory-backed, writable, 2048 items and 96 MiB |
| `disk` | the live Stellar volume |
| `snap` | read-only Stellar snapshots, `snap:/<id>/...` |
| `sys` | read-only text files: `version uptime memory cpus tasks realms storage log` |

```
say café ₹ Ω | write ram:/greeting
read ram:/greeting
list disk:/ depth: 4 | where size > 1MiB | order size down: yes | first 5
copy tree: yes @1 ram:/kept
delete ram:/greeting
undo
= 15% of 240
= now - 2026-10-01
list ram:/apps | each { say @name is @size }
teach hi who { say hello @who }
hi Ada
tour
```

Helm does not follow the POSIX shell, and it is meant to be pleasant. New to it? Type `tour`: eleven small steps, each
one typed by you. `help` lists every word, `help <word>` explains one, and a wrong word gets a suggestion, including for
words you know from other systems (`ls`, `rm`, `grep`, `ps`).

- **Plain words.** `list`, `read`, `write`, `copy`, `move`, `delete`, `find`, `count`, `go`, `back`, `outline`. The older
  names (`chart`, `beacon`, `etch`, `twin`, `drift`, `fade`, `seek`, `tally`) still work. Options are named and may sit
  anywhere after the word: `list depth: 3 only: dir`.
- **Rows, not text.** `list`, `probe`, `realms`, `orbit`, `memory` and others produce typed rows (text, numbers, sizes such
  as `2KiB`, times such as `2026-10-01`, yes/no). `where`, `pick`, `order`, `first`, `last`, `distinct`, `count` and `bars`
  work on columns, so a size compares as a size.
- **Point at a result.** Rows are numbered. `@1` is the first row of the last result and `@{2.size}` one of its columns;
  `that` is the whole result again, without running anything twice.
- **Blocks.** `{ ... }` is a block. `each { ... }` runs it for every row, `repeat 3 { ... }` several times, and
  `watch { memory } every: 1` on a screen of its own until you press a key.
- **Your own words.** `teach greet who { say hello @who }` adds a word and keeps it on the disk. `teach` lists them, `forget`
  drops one.
- **Undo.** `undo` takes back what the last line changed with `write`, `copy`, `move`, `delete`, `plant` or `spark`. The last
  32 lines that changed files can be undone until the machine restarts. `undo show: yes` lists them.
- **Sums.** `=` works out exact sums with sizes, times, dates and percentages: `= 3GiB in MiB`, `= 90min * 4`.
- **Links.** `a ; b` runs both, `a => b` runs `b` only after success and `a !> b` only after failure. `write FILE` saves what
  arrives; there are no redirect operators. Bound values are `@name`, `@status` and `@here`.
- **While you type.** Known words are coloured, a faint ending is suggested from history (Right arrow accepts it), Tab
  completes, and long commands show how long they took. Page Up scrolls back.
- **Programs.** A program's name runs it. It gets a real terminal: Ctrl+C asks it to stop, Ctrl+\ stops it whatever it does,
  and keys it did not read come back to the prompt. `run NAME` also shows the exit status. `script FILE` runs a file of lines.

The disk is mounted in shell mode when it already holds a Stellar volume, and a completely blank disk is formatted at
boot. `kindle erase` creates an empty volume only on a disk that is blank or already carries a Stellar superblock, so a
disk with someone else's data is refused.

Limits worth knowing: files are capped at 32 MiB and partial writes are buffered in memory until `sync`, close or
exit; a pipe stage's output is capped at 8 MiB and the input a pipe gives a program at 64 KiB; globs work in the last path
component only; `find` is a plain text match that can ignore ASCII case; `undo` does not cover what a program changed,
nor a removed tree that needs more than 4 MiB of copies on `ram:`; a program cannot be paused with Ctrl+Z; the Cornea
console draws Latin, Greek, Cyrillic, symbols and box drawing but not CJK or Indic scripts, which the editor still stores
and writes correctly to a file or the serial line.

## Tested on

- QEMU q35 with a BIOS boot, using virtio-blk, AHCI and NVMe disks, on 1 to 4 cores. CI boots the
  disks and core counts that a change can affect, and the whole matrix when the kernel core changes. It runs on Ubuntu
  26.04, whose compiler makes code for newer processors unless told not to; Aphelion is always built for plain x86-64.
- The same images under KVM on an AMD Ryzen 5 7530U, with NVMe on 1 and 4 cores, the shell and the USB stack. This is
  still a virtual machine: the kernel has not been booted directly on that laptop.
- The USB stack is covered by host tests, by `tools/ci-usb.sh` (QEMU xHCI with a decoy stick) and by `tools/ci-usbkeys.sh` (keyboards and hubs on two
  emulated controllers, on machines without a PS/2 keyboard). It has not been run
  on a physical xHCI controller yet.
- Windows are covered by `tools/ci-panes.sh`, which compares the pixels, lets Cornea and the kernel fall, and measures 60 frames a second at
  1920x1080 under KVM. Nothing of this has been seen on a real screen.
- The touchpad drivers have only met a made-up chip. In QEMU there is no such controller, so there the tests end at finding the touchpad in the ACPI tables.
- Halo and the windows of Windows and macOS programs are covered by `tools/ci-halo.sh` and `tools/ci-explorer.sh`, which click and type like a user.
- Programs of other systems are covered by `tools/ci-linux.sh` and `tools/ci-macos.sh`, which compare what the same program prints here and on Linux. No real
  Windows and no real Mac was available for comparison.
- Sound is covered by `tools/ci-sound.sh` on the HD Audio chip that QEMU emulates. It has not been run on a real one.
- The network is covered by `tools/ci-net.sh` on the cards that QEMU emulates. It has not been run on a real one.
- x2APIC mode checked on a physical machine. Under QEMU without KVM the kernel falls back to xAPIC.

## Project layout

```
kernel/
  src/
    boot/       entry point and subsystem bring-up
    arch/       GDT, IDT, APIC, ACPI, IOAPIC, PCI
    mm/         physical and virtual memory
    sched/      scheduler and context switching
    console/    Cornea terminal, font and UTF-8
    drivers/    framebuffer, serial, keyboard, input queue, klog, virtio-blk, AHCI, NVMe, xHCI, USB hubs, keyboards, mice and storage, HID, I2C touchpads, HD Audio, virtio-net, virtio-gpu, Intel e1000
    fs/         Stellar FS, the Nebula namespace and its realms
    shell/      Helm: parser, line editor, commands; the loop that keeps the Desk running on the text screen
    userland/   ring 3: processes, threads, syscalls, fault policy, bundled programs
  include/cosmos/
userland/       programs that run in ring 3: C runtime, hello, echo, the mind of the Desk, the ground Helm stands on, the rules of the games, the hosts for Windows (pehost), Linux (elfhost) and macOS programs (machhost), the syscall fuzzer
rust/           the crate for native programs, the keeper of the moons, Chorus the mixer, Comet the network, Cornea the windows, Halo and the Desk, Helm in a window, the games, canvas to draw with, picture for PNG, BMP and JPEG, Sextant for the firmware's code, seal for https, samples, and copies of crates from others (vendor)
tools/          host-side tests, the font bakers, the CI boot and shell checks
docs/
```

## Documentation

- [Architecture](docs/ARCHITECTURE.md): memory, scheduler, drivers and interrupts
- [Stellar FS](docs/STELLAR.md): filesystem design, snapshots and known limitations
- [Ring 3](docs/RING3.md): the native syscall table, handles, threads, memory objects, files, fault policy
- [Moons](docs/MOONS.md): the pages, the phases, what happens after a fall
- [Sound](docs/SOUND.md): Chorus, tunes, what was tested and what was not
- [Network](docs/NETWORK.md): Comet, cords, what was tested and what was not
- [Native programs in Rust](docs/RUST.md): the crate, building and running a program
- [Linux programs](docs/LINUX.md): the user-space ELF host, how to run a program and what is refused
- [macOS programs](docs/MACOS.md): the Mach-O loader, our own system library and what is refused
- [Windows programs](docs/WINDOWS.md): the user-space PE host and what it does and does not support
- [Engineering notes](docs/ENGINEERING.md): bugs found and fixed along the way

## License

Aphelion is released under the [MIT License](LICENSE). The crates in `rust/vendor` are the work of others and keep their own
licences, which are in their folders (MIT, Apache 2.0, BSD, ISC and similar; Mozilla's list of authorities is under CDLA-Permissive 2.0).
