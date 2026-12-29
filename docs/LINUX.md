# Linux programs

Aphelion runs unmodified x86 Linux command-line programs, 64-bit and 32-bit, static and dynamic. A ring-3 program, the ELF host (`userland/elfhost`), loads them and answers their system calls. No Linux code enters the kernel: the kernel hands each `syscall` instruction of the program to the host (see "Trap host" in [RING3.md](RING3.md)), and the host does the work with Aphelion's own handles.

Everything here is tested in QEMU, with and without KVM. It has not run on a physical machine.

## Running a program

`tools/load-tools.sh IMAGE` puts `bash`, `vim`, `less`, `sqlite3` and others, with their libraries and vim's runtime files, into the
constellation `tools` of a disk image. On the desk, `2 with vim` or `bash` then starts them in the constellation you are looking at.

In Helm, type its path, or copy it to `ram:/apps` and type its name:

```
disk:/p/grep -n an words.txt
copy disk:/p/grep ram:/apps/grep
grep -n an words.txt
```

`run` in front of it also shows the exit status.

- **The working folder is the root.** The program sees the constellation on the desk, or Helm's current directory, as `/`. It cannot name anything outside it.
- **Libraries sit next to the program.** A dynamic program names its loader, usually `/lib64/ld-linux-x86-64.so.2`. The host looks for the file name of anything under `/lib`, `/lib64`, `/usr/lib` or their `x86_64-linux-gnu` folders beside the program. Copy the loader and every library `ldd` lists there. Aphelion ships none of them: glibc and the programs keep their own licences and are never committed.
- **Libraries of 32-bit programs** have the same names as the 64-bit ones, so they go into a folder `lib32` beside the program. What is not there is looked for beside the program itself.
- **Shared files** under `/usr/share` are looked for in a folder `share` beside the program, after the working folder.
- **The program's own folder** is also visible as `/program`, read-only.
- **`/tmp`** is a folder named `tmp` in the working folder. The host makes it the first time a program needs it.
- **`/dev/null`, `/dev/zero`, `/dev/full`, `/dev/random` and `/dev/urandom`** exist, and so does `/proc/self/exe`. `/dev/tty`, `/dev/stdin`, `/dev/stdout`, `/dev/stderr` and `/dev/fd` name the terminal and the open descriptors. There is no other `/dev` or `/proc`, except two names the macOS runtime uses for its windows.
- **`/dev/dsp`** plays sound the old, simple way (OSS): write samples to it, set speed, channels and form with `ioctl`. It exists only when the computer has a speaker. See "Sound".
- **Scripts** that start with `#!` run if the interpreter they name can be found.

## The pieces

| Piece | Where |
|---|---|
| ELF parser, header only, no allocation | `kernel/include/cosmos/elf.hpp` |
| Loader, first stack, `execve`, scripts, children | `userland/elfhost/exec.hpp` |
| Memory map, filled on first use | `userland/elfhost/memory.hpp` |
| Paths, descriptors, deleted files, renames | `userland/elfhost/files.hpp` |
| Reads, writes, listings, copies | `userland/elfhost/io.hpp` |
| `poll`, `select`, `epoll`, `eventfd` | `userland/elfhost/events.hpp` |
| Threads, futexes, children, process groups | `userland/elfhost/tasks.hpp` |
| `fork` | `userland/elfhost/fork.hpp` |
| The terminal, and the one terminal description it needs | `userland/elfhost/terminal.hpp`, `terminfo.hpp` |
| `/dev/dsp` | `userland/elfhost/sound.hpp` |
| Signals and their frames | `userland/elfhost/signals.hpp` |
| The table of calls | `userland/elfhost/calls.hpp` |
| 32-bit programs: structures, calls, signal frames | `userland/elfhost/shape.hpp`, `calls32.hpp`, `signals32.hpp` |

The host itself loads near the top of the address space (`0x7F8000000000`), because ordinary Linux programs are linked for `0x400000`.

### Memory

`mmap` only records the request. The host asks the kernel for memory when a page is first touched, in pieces that grow from 64 KiB to 4 MiB with the size of the area. So a program can reserve far more than it uses, within the kernel's limit of 128 MiB of used memory for each process.

### 32-bit programs

The host is the same 64-bit program for both sizes. A 32-bit program runs in the processor's 32-bit mode and makes its calls with `int 0x80`. The kernel has no gate for that, so it arrives as a fault, and the host reads the call out of the registers. That costs a little more than a 64-bit call.

- **Calls.** i386 has its own numbers. Most lead to the 64-bit call of the same name. The ones that differ have code of their own: offsets in two halves, `mmap2`, `socketcall`, the old `select`, `mmap` and `stat`, `sendfile`, and the calls ending in `_time64`, which carry 64-bit times.
- **Structures.** The host reads and writes `stat64`, `timespec`, `iovec`, `msghdr`, `sigaction` and the others in their 32-bit form in one place, where memory is read and written, so the rest of the host does not know the size of the program.
- **Memory.** Everything lies below 4 GiB: the program near `0x56555000` unless it asks for another address, maps from `0x78000000` upwards, the stack at the top. The heap can grow to 512 MiB of addresses. The limit of 128 MiB of used memory is the same.
- **Thread data.** `set_thread_area` gives entry 12 and nothing else. The processor has no such entry; loading it into `gs` faults, and the host then sets the base and steps over the instruction.
- **Signals.** Both kinds of frame exist, for handlers with and without `SA_SIGINFO`.
- **File numbers** that do not fit into 32 bits are folded, so two files could in theory show the same number.
- **`uname`** says `x86_64`, as a 64-bit Linux does. There is no vDSO.
- A program can start one of the other size with `execve`.

Not there: `modify_ldt`, `vm86`, segments other than entry 12, the calls that older kernels had before `rt_sigaction` (`signal`, `sigaction`, `sigprocmask`), `getdents` without 64, and `sysenter`, which programs only use through the vDSO.

### `fork`

Aphelion has no call that copies an address space, so the host does the copy. It stops the other threads at a safe place, puts the program's memory and a copy of the host itself into memory objects, and starts a new process that maps them where they were and continues after the `fork`. Pages that were never touched are not copied. A `fork` with a wait takes about 3 ms under KVM, and longer for a program that uses much memory, because nothing is shared until it is written. A shared anonymous map or a shared semaphore is really shared. So is the position in a file that parent and child both have open.

`execve` in a program with other threads or a parent that waits replaces the program inside the same process, so the process id stays.

Parent and child talk over a channel. It carries signals between them, stops of a whole process group, and the processor time a child used. A process can signal itself, its parent, its children and its group, not an unrelated process.

### The terminal

A program started at the prompt has a terminal of the real size, with line editing, `stty` settings, Ctrl+C, and raw mode for full-screen programs. `TERM` is `xterm-256color`; its description is built into the host, so nothing has to be copied for `vim` or `less`. In a pipeline (`run ls | read`) output is a pipe, as on Linux.

While a program is being started, the keys wait for it. The host holds them from `fork` until the child runs its program, reads the terminal or ends, and never longer than half a second for the copy plus a tenth of a second after it. An interrupt typed in that moment therefore reaches the new program, not a half-made copy of the shell. Keys are looked for just before a program blocks an interrupt, and not while it is blocked.

One case remains, and it is bash's own: if Ctrl+C reaches bash after Enter but before it has started the command, bash starts the command anyway, and its prompt after the next command waits until the first one ends. Linux does the same when the interrupt is timed that way. There the moment lasts microseconds. It was never seen under KVM in 1,200 tries with random delays, but on an emulated processor, where a `fork` takes a tenth of a second, it happens now and then. For that reason the comparison waits 0.3 seconds before Ctrl+C on an emulated processor, and always on Linux itself; under KVM it is sent at once.

A thread that only computes is interrupted by the kernel every 20 ms while the host has something for it, so Ctrl+C, `alarm` and `setitimer` reach it.

### Vector registers

Linux keeps every register of a program across a system call, and compilers count on it. The host saves the lower half of the vector registers and never touches the upper half, so it must not contain AVX code. The build checks that (`tools/baseline.sh`). A child of `fork` or `vfork` and a new thread start with the whole registers of the one that made them, and a signal handler can change them without harm. AVX-512 is not switched on.

### Sound

`/dev/dsp` is a voice of Chorus (see [SOUND.md](SOUND.md)). Up to eight can be open in a program, and other programs play at the same time. Samples are unsigned 8-bit or signed 16-bit little-endian, 1 to 8 channels, 4,000 to 192,000 a second; other wishes are answered with the nearest that works, as OSS says. `SNDCTL_DSP_SETFRAGMENT` chooses how much may wait, and `poll` tells when there is room. Closing it, or ending normally, waits until all has been heard. A signal that kills the program cuts the sound off.

Aphelion's desk can `hush` it: then the program goes on in silence at the same pace. There is no recording, no `mmap` of the device, no mixer device, and no ALSA (`/dev/snd`). Programs that only know ALSA, PulseAudio or PipeWire stay silent.

### Sockets

TCP and UDP over IPv4 and `socketpair` go through Comet (see [NETWORK.md](NETWORK.md)), with `poll`, `select` and `epoll`. Random programs of socket calls are given to Linux and to this host and must get the same answers. `/etc/resolv.conf` does not exist; the C library then asks `127.0.0.1`, and Comet passes the question to the name servers of the network. Static, dynamic and Go programs find names that way.

What is different:

- `AF_INET6`, raw and ICMP sockets, `AF_UNIX` with a path and control messages (`SCM_RIGHTS`) are refused, and so are `SO_REUSEPORT`, `IP_TTL` and joining a multicast group.
- `shutdown` for reading is not noticed by the other side.
- Buffers always hold 64 KiB, whatever `SO_SNDBUF` and `SO_RCVBUF` say. `SO_KEEPALIVE` is stored and changes nothing; Comet asks after two quiet hours in any case. `SO_LINGER` with a time closes at once, with zero it breaks the connection as on Linux.
- A letter to the outside holds at most 1,472 bytes, one at home 16,356.
- A connected UDP socket sorts out strangers when it reads. A refusal is only reported to a socket that was connected.
- Visitors who wait at a listening socket when it is closed see a polite end and not a reset. A TCP socket cannot connect to itself.
- After `fork`, a UDP socket that both processes read may give a letter to either, and a connection still being made should be left to one of them.

### Files that are deleted while open

Unix programs delete files they still have open. The host moves such a file to a hidden name (`.gone-` and eight hexadecimal digits) in the working folder and deletes it at the last close. The same happens to an open file that a rename replaces. Hidden files are left out of directory listings. If the program is killed from outside, a hidden file stays behind.

### File locks

The kernel lets one process at a time write a file. The host uses that for locks: `fcntl` and `flock` locks succeed when this process is, or becomes, the writer. They wait or report a conflict when another process is. Two descriptors in one program exclude each other under `flock` as on Linux. This is enough for SQLite.

## What is refused

| Request | Answer | Why |
|---|---|---|
| `AF_INET6`, raw sockets, `AF_UNIX` sockets with a path | an error | See "Sockets". |
| Memory that is writable and executable at once | `EACCES` | The kernel never maps it. Write first, then change the protection. |
| Shared writable maps of a file | `ENODEV` | The kernel does not map files. Private and read-only maps are copies made when `mmap` is called. |
| Symbolic and hard links | `EPERM` | The file system has neither. |
| Changing a mode or owner to something else | `EPERM` | Neither is stored. Asking for what is already true succeeds. |
| A lock on a descriptor that cannot write | `ENOLCK` | See "File locks". |
| `O_TMPFILE`, `timerfd`, `signalfd`, `inotify`, `seccomp`, `io_uring` | an error | Not provided. |

## Limits

- 128 open files, 40 threads at once, 8 `epoll` sets, 32 MiB for each file, 51 bytes for each part of a name and 255 for a path.
- Ctrl+Z does not pause a program, and `bash` has no `fg` or `bg` for stopped jobs. Jobs in the background work.
- After `fork`, an `eventfd` or `epoll` set is a copy in the child and no longer connected to the parent's.
- Signals reach the process itself, its parent, its children and its group. Other processes cannot be named.
- A program file, like any file, can be 32 MiB at most. `node` is larger and does not start.
- `fsync` succeeds, but a file's data reaches the disk when its last writer closes it. A program that reads the file through another process sees the old content until then.
- Access and change times are not kept. They read as the modification time, and `statx` says they are missing.
- Every file reads as executable, because the file system stores no permissions. `ls --color` shows them all in green.
- `/etc/passwd` does not exist. `HOME` is `/tmp`. The user and group are always 1000.
- A program that asks for a `glibc` newer than the one beside it fails the same way as on Linux.

## Tests

- **`make test-elf`** checks the parser against damaged files under the address and undefined-behaviour sanitizers.
- **`make test-elfhost`** builds the host's code for Linux, on top of Aphelion's real file system and pipe code. Each random call is made twice, once through the host and once to the real Linux kernel. The results and the memory must match. By default this is 250 runs of 300 calls each for files and for pipes with `epoll`, and fewer for edge-triggered `epoll` and locks. A seed and a number of runs can be given to the program for longer runs. It also compares the memory map with a model while the kernel refuses requests, damages 20,000 signal frames and 3,000 programs, and shares a futex lock between six threads that interrupt each other with signals. For i386 every call is made once through the host and once with `int 0x80`, and both kinds of signal frame are built, damaged and read back.
- **The boot self-test** runs `linux.elf`, `linuxpie.elf` and the 32-bit `linux32.elf`, built from `tools/elf-samples/linux.cpp` without a C library.
- **`tools/ci-linux.sh`** builds a self-checking C suite (416 checks; static, dynamic and relocatable), C++, Go and Rust programs, all but Rust for both word sizes, and takes ordinary tools from the machine it runs on: coreutils, `grep`, `sed`, `gawk`, `bash`, `find`, `xz`, `zstd`, `gzip`, `sqlite3`, `lua`, `jq`, `bc`, `make` and `ninja`. It runs 61 commands on Linux and on Aphelion and compares their output and exit status. Eight more run on a terminal on both sides and must send the same bytes, escape codes included. In eight, keys are typed into `lua`, `sqlite3`, `cat`, `bash` (twice, once with Ctrl+C right after each of nine commands), `less`, `bc` and `vim`, and both systems must show the same answers and end with the same status.

Nineteen deliberate mistakes in the host's code were each caught by `make test-elfhost`, after the unbroken code passed in the same harness. Two of them went unnoticed at first, and the missing checks were added. Of 28 in the code for 32-bit programs, 22 were caught at once. Five more needed new checks, one of which exposed a real mistake in the range of file locks. The last one broke a line that had no effect; the line was removed and another breakage took its place. All 28 are caught now.
