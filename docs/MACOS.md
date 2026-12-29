# macOS programs

Aphelion runs unmodified 64-bit x86 macOS programs: command-line tools, and small programs with windows. The program file is loaded by our own version of macOS's loader (`dyld`) and linked against our own versions of its system library (`libSystem`), of the Objective-C runtime, and of a part of `Foundation` and `AppKit`. Nothing from Apple is used or needed.

Everything here is tested in QEMU, with and without KVM. It has not run on a physical machine.

## Running a program

```
run macos
twin disk:/p/grep ram:/apps/grep
run grep -n an words.txt
```

`macos` is a sample that is always installed: it checks files, memory, threads, signals, libraries and child processes, and prints how many checks failed.

- **Universal files** work. The 64-bit x86 part is used. A program built only for Apple's own processors (ARM) is refused by name.
- **Libraries sit next to the program** or in a `lib` folder beside the program's own folder. `@rpath`, `@loader_path` and `@executable_path` are followed first.
- **The working folder is the root**, `/program` is the program's own folder and `/tmp` is a folder named `tmp`, as for [Linux programs](LINUX.md).
- **A missing library** stops the program before it starts. If it is one of Apple's, the message says that it is a part of macOS Aphelion does not have.
- **A missing function** in our system library stops the program when it is called, and the message names it. A program that never calls it runs. A function missing from any other library is reported before the program starts.

## How it works

The macOS runtime (`userland/machhost`) is itself a Linux program: one position-independent file without a C library that makes about 90 different Linux system calls. The Linux host carries it inside its own file. When a program turns out to be a Mach-O file, the Linux host loads the runtime in its place, and the runtime finds the real program through `/proc/self/exe`.

This has two advantages. Files, threads, signals, memory and child processes are the ones the Linux host already provides and tests. And the same file runs on an ordinary Linux machine:

```
build/userland/machhost.elf tools/macho-samples/bin/suite
```

So its behaviour can be checked against Linux and glibc without starting Aphelion.

| Piece | Where |
|---|---|
| Mach-O parser, header only, no allocation | `kernel/include/cosmos/macho.hpp` |
| Loader: mapping, libraries, fixups, thread-local variables, `dlopen` | `userland/machhost/dyld.hpp` |
| The table of about 1,000 functions and variables of the system library | `userland/machhost/exports.inc` |
| The table of about 540 more for the frameworks, and of 150 classes | `frameworks.inc`, `kinds.inc` |
| Objective-C: classes, messages, categories, blocks, exceptions | `objc.hpp`, `nsobject.hpp`, `nsthrow.hpp` |
| `Foundation`: text, lists, numbers, dates, files, settings, threads | the files that begin with `ns` |
| `AppKit`: drawing, windows, menus, controls, panels | the files that begin with `ak` |
| Structures and numbers of the macOS interface | `userland/machhost/abi.hpp` |
| Files, folders, temporary files | `files.hpp` |
| `stdio`, printing and reading numbers | `stdio.hpp`, `format.hpp`, `scan.hpp`, `number.hpp` |
| Threads, locks, thread-local storage | `threads.hpp` |
| Signals and their frames | `signals.hpp` |
| `posix_spawn`, `exec`, waiting | `process.hpp` |
| `kqueue`, `poll`, `sysctl`, memory maps | `system.hpp` |
| Memory allocation | `memory.hpp` |
| Sockets and names | `net.hpp` |
| Regular expressions | `regex.hpp` |
| Mathematics | `math.hpp` |
| Text, wide characters, time, sorting, options | `text.hpp`, `locale.hpp`, `time.hpp`, `stdlib.hpp` |

All of it was written for this project from public documentation, the C and POSIX standards, and the constants that the Go and LLVM projects publish. No source of Darling or of Apple's libraries was read.

Both ways of storing link information are read: the older opcode lists and the chained fixups of current linkers. The segments that hold constants are made read-only after they are filled in.

## Programs with windows

A window of a macOS program is an ordinary Aphelion window. It stands beside native and Windows ones, has the same bar and buttons, and shares the clipboard with them.

- **The menu bar** is a strip at the top of each main window, because Aphelion has no bar across the whole screen.
- **Ctrl is the Command key.** Ctrl+C copies, Ctrl+Q quits, and menus show it that way. Alt is Option, and the Star key is Control.
- **Closing the last window ends the program**, even one that would stay open on a Mac, because there is no Dock from which it could be called back. A program can still refuse to quit, for example to ask about unsaved work.
- **Open and Save** start in the folder the program works in, which it sees as `/`. They cannot leave it.
- **Settings** (`NSUserDefaults`) are kept in `/tmp/Library/Preferences`, one file for each program.
- **Without a desk**, in Helm on the text screen for example, a program that wants to show a window says `There is no desk to show windows on.` and ends with status 1.

What is there: windows, sheets and panels, menus with shortcuts, buttons, text fields, text views with undo, search fields, sliders, steppers, switches, pop-ups, segments, progress bars, tables, tabs, split, stack and scroll views, alerts, Open and Save, timers, and drawing with `NSBezierPath`, `CGContext`, gradients and pictures. Classes built in code, with or without automatic reference counting, categories, blocks and exceptions work.

What is not there:

- **No nib or storyboard files.** Most programs made with Xcode load their windows from such a file, so they start and show nothing, or stop. Only programs that build their windows in code work.
- **No Auto Layout.** Views are placed by frames, autoresizing masks and stack views.
- **No Swift programs, SwiftUI, Metal or OpenGL.** A program that needs one of these libraries does not start.
- No toolbars, popovers, outline or collection views, web views, printing, drag and drop, or key-value observing.
- Cells (`NSCell`) do not draw, windows are never see-through, and shadows are taken and not drawn.
- The fonts are Aphelion's two, whatever name is asked for, so widths differ from a Mac.
- No sound: `NSSound` finds nothing.
- A class that is missing stops the program when it is first used, and the message names it.

## What is refused

| Request | Answer | Why |
|---|---|---|
| `popen` and `system` without a shell | they fail | They need a program at `/bin/sh`. |
| `AF_INET6` and raw sockets | `EAFNOSUPPORT`, `EPROTONOSUPPORT` | See "Sockets". |
| `getifaddrs`, `res_*` | named when called | Not provided. |
| Frameworks other than `Foundation`, `AppKit`, `Cocoa`, `CoreFoundation`, `CoreGraphics`, `CoreText`, `QuartzCore` and `ApplicationServices` | the program does not start | Not provided. Of the last five only what small programs ask for is there. |
| The Swift runtime | the program does not start | Not provided. |
| Apple's `libc++` | the program does not start | A C++ program needs its own copies of `libc++` and `libc++abi` beside it. |
| `pthread_cancel` | `ENOTSUP` | Not provided. |
| Bessel functions, `dbm` | named when called | Not provided. |

`fork` works, with `pthread_atfork`. Before the copy the library takes every lock it owns, open streams and the allocator included, and gives them back on both sides, so the child of a program with threads can use `malloc` and `printf`. macOS itself promises less.

What [LINUX.md](LINUX.md) lists under "What is refused" and "Limits" also holds, because the Linux host does the work.

## Sockets

Lines, letters and socket pairs work, with `select`, `poll` and `kqueue`, and names through `getaddrinfo` and `gethostbyname`. The Linux host does the work, so what [LINUX.md](LINUX.md#sockets) says holds here too. In addition:

- An address is not turned back into a name, except for this computer itself.
- `sendfile` without headers and trailers. No control messages. `TCP_CONNECTIONTIMEOUT` is unknown.
- `SO_NOSIGPIPE` is not inherited by an accepted socket and not kept across `exec`.
- Go programs that only use `net` work. With `net/http` they need `Security.framework` and do not start.

## Differences from macOS

- The system reports itself as Darwin 22.6.0 (macOS 13).
- The time zone is always UTC.
- There are two locales, `C` and UTF-8. The upper, lower and class tables outside Latin, Greek and Cyrillic are approximate.
- An access to memory that is not there gives `SIGSEGV`. macOS gives `SIGBUS` in some of these cases.
- `statfs` succeeds on Aphelion with block counts of 0, which means "not counted".
- Access lists, extended attributes and resource forks do not exist.
- System calls made directly with the `syscall` instruction are not translated. Apple does not support programs that make them.
- There is no sound.

## Tests

- **`make test-macho`** checks the parser under the address and undefined-behaviour sanitizers: 3,000 random fixup lists and 3,000 random chains against the places that were written, 80,000 names in random export lists, one refusal for each kind of damage, 60,000 damaged files, and damaged copies of the samples.
- **`make test-machhost`** has two parts. The library's functions are called next to glibc's with the same random input, about 18 million comparisons. Regular expressions are compared with an exact matcher in the test, because glibc's own takes exponential time on some of the random patterns. Then the samples run on Linux. `objects` checks the Objective-C runtime and `Foundation` (185 checks, built for macOS 13 and for 10.13), and `parts` checks views, controls and texts that no window shows (204 checks). Four programs with windows, `controls`, `notes`, `drawing` and `extras`, are played with keys and clicks from the `.play` files next to them, on the stand-in for Cornea that the Windows programs use too. What they print must be the same each time, and 19 pictures of their windows must match to the point.
- **The boot self-test** runs `macos`, and starts a library as if it were a program, which must be refused.
- **`tools/ci-macos.sh`** runs twelve commands on Aphelion and compares output and status with the same runtime on Linux.
- **`tools/real-macos.sh <folder>`** downloads the macOS builds of common tools from conda-forge and checks them against fixed SHA-256 sums. `tools/ci-macos.sh 4 <folder>` then runs 55 more commands with them: `bash`, coreutils, `grep`, `sed`, `gawk`, `find`, `diff`, `xz`, `zstd`, `bzip2`, `pigz`, `jq`, `lua`, `make`, `tree` and `sqlite3`. These files keep their own licences and are never committed. This part is not in CI.

- **The session `macs` of `tools/ci-halo.sh`** uses Mac programs on the real desktop: one saves a file and opens it again, a click behind its Open panel must bring the panel back, and a Windows program takes a word that the Mac program copied.

The samples in `tools/macho-samples` are built by `build.sh` with `clang` and `ld64.lld`. The results are committed, so the other tests do not need them installed.

No real Mac was available. "The same as macOS" rests on the standards, on programs built for macOS behaving as they do elsewhere, and on the structures matching the ones Go publishes for macOS. For programs with windows there is less to rest on: how they look and what they do in which order follows Apple's public documentation and was never compared with a Mac. All of them so far are our own small samples.

52 deliberate mistakes in the parser and 25 in the runtime were tried after the unbroken code passed in the same harness. 31 went unnoticed at first. Of those, 6 change nothing a program can see. The missing checks for the other 25 were added.

In the part for windows every eleventh condition was turned around, 107 in all. The samples noticed 47. Most of the other 60 guard against odd input that no sample sends; they are not covered.
