# Windows programs

Aphelion is not POSIX and not Windows, and does not try to be. Running Windows programs is a separate layer: a program in ring 3, the PE host (`userland/pehost`), loads an unmodified `.exe` into its own address space and answers its calls with Aphelion's own handles. The kernel knows no Windows call. It only looks at the first bytes of a file to pick the host.

Licence rule for this layer: ReactOS, Wine, Sogen and NeptuneOS are behaviour references only. Their source is not read and no code is copied. The inputs are Microsoft's published formats and API contracts and the behaviour of real programs.

Everything here is tested in QEMU, with and without KVM. It has not run on a physical machine, and no real Windows was available for comparison.

## Running a program

In Halo or on the Desk, choose the file or say its name. In Helm, type its path, or copy it to `ram:/apps` and type its name:

```
copy disk:/games/moth.exe ram:/apps/moth.exe
moth one two
```

- A program is found with or without `.exe`. `run` in front of it also shows the exit status.
- **The constellation it works in is `C:\`**, and it cannot leave it. The folder the program lies in is `A:\`, which can only be read.
- `ram:/apps` is in memory and is filled again at every start. It holds the samples the self-test uses, among them `argv.exe`, `files.exe`, `threads.exe`, `snake.exe` and `pacman.exe`.
- What a program lacks is said before it starts: every missing function is named with its library.

`make peinfo` builds a tool that tells beforehand, on your own computer:

```
build/peinfo --supported docs/pe-supported.txt program.exe
build/peinfo --coverage --supported docs/pe-supported.txt ~/windows-tools/*.exe
```

The first prints headers, sections and every import, and marks what is `MISSING`. The second reads many programs and ranks the missing functions by how many of them need each one. It counts names only: "all provided" means that the program loads, not that every call does what the program hopes, and what it looks for with `GetProcAddress` is not seen.

[pe-supported.txt](pe-supported.txt) lists the functions, about 1,900 in 24 libraries, and [pe32-supported.txt](pe32-supported.txt) those for 32-bit programs. The lists are made from the host's own tables, and `make test-pehost` fails when they are out of date (`make pe-supported` writes them anew). Four functions marked `stub` exist only so that programs load; they always fail.

A function is provided when a standard, the public documentation or a real program fixes what it returns. Where the answer would be a guess, it stays missing and is named.

## Reading the file (`kernel/include/cosmos/pe.hpp`)

A header without dependencies that never allocates. The kernel, the host, `peinfo` and the tests use the same code.

| Function | What it does |
| --- | --- |
| `parse(file, size, &image)` | Validates every header, section and directory the loader will touch and fills an `Image` (about 8 KiB). On any failure the image is zeroed. |
| `plan(image, runs, cap)` | Merged page runs: headers read-only, each section at its own protection, gaps read-only. Returns the full count even when `cap` is smaller. |
| `map(image, file, size, buffer, bytes)` | Copies headers and section data into a zeroed image of `size_of_image` bytes. |
| `relocate(image, buffer, base, &applied)` | Applies DIR64, HIGHLOW and ABSOLUTE relocations for a 64 KiB-aligned base. |
| `bind_imports(image, buffer, resolver, ctx, &report)` | Resolves every import by name or ordinal. Nothing is written unless everything resolved; otherwise the report counts what is missing and names the first 32. |
| `tls_info(image, buffer, base, &tls)` | Template, zero fill, index slot and callbacks of the thread-local data. |
| `find_export(...)` | Finds an export by name or ordinal and checks every table against the image. |

Accepted are PE32+ for x86-64 and PE32 for i386, with at most 96 sections and 16 MiB of image. Section alignment is a power of two from 4096 to 1 MiB, file alignment one from 512 to 65536. Sections must ascend without overlap, every directory must lie inside one section or the headers, and the entry point in an executable section.

Refused on purpose:

- A section that is writable and executable at once. Windows allows it and some packers rely on it.
- .NET programs (`ManagedUnsupported`).
- A 64-bit program that can only live at one address. A 32-bit one gets that address if it is free.
- Relocations that touch the headers or gaps, and thread callbacks outside executable memory.

## Starting a program

1. The host receives the [start-up message](RING3.md#the-start-up-contract) with the program file, its folder, the folder to work in, the standard streams and the lines to sound, network and windows. The arguments become a command line by the Microsoft quoting rules, and each `NAME=value` a variable.
2. The file is parsed, mapped, relocated and bound. DLLs it imports are loaded first, see below.
3. The thread block (TEB), the process block (PEB) with its process parameters, the thread-local data (up to 1 MiB) and a stack are made. The stack has the size the file asks for, between 64 KiB and 1 MiB.
4. Every page gets its protection, `gs` (`fs` for 32-bit) points at the TEB, the thread callbacks run, and then the program.

A program that cannot start ends with the status Windows uses: `0xC000007B` bad image, `0xC0000018` conflicting addresses, `0xC0000017` no memory, `0xC0000139` a function is missing, `0xC0000142` a DLL refused to start.

The documented fields of TEB and PEB that start-up code reads are filled in. All others are zero.

| File in `userland/pehost` | Contents |
| --- | --- |
| `host.hpp`, `main.cpp`, `link.hpp` | loading and starting; the hooks to Aphelion; the hooks as a structure, so that the tests can supply their own |
| `modules.hpp` | DLL files |
| `win32.hpp`, `win32x.hpp`, `fsys.hpp` | `kernel32.dll`: process, memory, files, locale, errors |
| `threads.hpp`, `objects.hpp`, `sync.hpp`, `pool.hpp` | threads, events, mutexes, semaphores, locks, the thread pool |
| `memory.hpp`, `mapping.hpp`, `heap.hpp` | `VirtualAlloc`, file mappings, the heap |
| `io.hpp`, `child.hpp` | pipes, completion ports, child processes |
| `msvcrt.hpp`, `ucrt.hpp`, `crtx.hpp`, `stdlib.hpp`, `streams.hpp`, `format.hpp`, `scan.hpp`, `decimal.hpp`, `precise.hpp` | the C runtimes `msvcrt.dll` and `ucrtbase.dll` |
| `vcrt.hpp`, `seh.hpp`, `cxx.hpp`, `dwarf.hpp` | `vcruntime140.dll` and exceptions |
| `console.hpp`, `screens.hpp`, `codepages.hpp`, `codec.hpp`, `cmdline.hpp` | the console, text and command lines |

The parts for windows, sound, sockets and 32-bit programs are named in their own sections. All of it is free of a C library, so the tests compile the same text as Aphelion does.

**Library names.** `kernelbase.dll` and the `api-ms-win-*` sets are answered from `kernel32`, `api-ms-win-crt-*` from `ucrtbase`, and `vcruntime140_1.dll` from `vcruntime140`. One rule (`pe_modules.hpp`) serves the host and `peinfo`. A function that is in the `kernel32` table resolves from any of these sets, also where Windows would refuse it.

## DLL files

A DLL is looked for in the folder the program lies in, by file name only: as it is written, then in small letters. A name without an extension gets `.dll`.

- **Static imports** are loaded with the program, to a depth of 4, and `LoadLibrary` loads others later. There can be 16 at once, each with 16 it depends on. Counts of references decide when one goes.
- **`DllMain` and thread callbacks** run in the order Windows documents, for processes and for threads. One that returns `FALSE` makes `LoadLibrary` fail with error 1114, or the program with `0xC0000142`. `TerminateProcess` and `abort` end without them.
- **Forwarders** are followed through other DLLs and the built-in ones, up to 8 steps.

Limits: no `PATH`, no system folder, no manifests, and `AddDllDirectory` is missing. A DLL must be able to move. It is read whole, up to 16 MiB. `GetModuleFileName` of a DLL gives its name in small letters without a folder. A process has 512 mappings for programs, DLLs, stacks and files together, and each run of pages with one protection takes one.

## Files

Names are relative to the current directory, or absolute as `\name` or `C:\name`. `A:\name` is the program's own folder, flat and read-only. Another drive, a network name or `\\?\` is `ERROR_PATH_NOT_FOUND`. Both separators work, and `..` stops at the root. Making, writing, listing, renaming, copying, replacing and deleting files and directories work with the errors Windows gives, also delete-on-close and overlapped requests.

Limits:

- Names keep their case, so `Data.txt` and `data.txt` are two files. A path has at most 255 bytes and each part of it 51, and there are no short (8.3) names.
- 32 files and 8 searches at once, 32 MiB for each file. `FindFirstFile` does not return `.` and `..`.
- What one handle has written may be seen through another only after the first is closed. Sharing modes are ignored and `LockFile` is missing.
- There is one time for each file, the one of the last change. `SetFileTime` keeps that one, to the millisecond.
- No links, streams or attributes other than directory and normal.

## Threads and waiting

`CreateThread`, `_beginthreadex`, events, mutexes, semaphores, critical sections, SRW locks, condition variables, `InitOnce`, `WaitOnAddress`, thread-local and fiber-local storage work and block for real. The host's own structures have locks that do nothing until a second thread exists.

- At most 32 threads at once, the first included. The next `CreateThread` fails with `ERROR_NOT_ENOUGH_MEMORY`. Threads that end make room for others.
- 384 handles over 256 objects.
- A wait that nobody can end stops the program with `STATUS_POSSIBLE_DEADLOCK` instead of hanging. That is decided only when every running thread waits without limit on a word that has not changed, three times 25 ms apart. A wait that something outside can end, such as reading input, does not count.
- `SuspendThread` and `TerminateThread` fail with `ERROR_NOT_SUPPORTED`; `PulseEvent` and `SignalObjectAndWait` are missing. Priorities and processor masks are taken and change nothing. The stack size asked for is ignored: a thread's stack is as large as the first one.

## Text, language and environment

- The system code page is UTF-8. 437 (the IBM PC set), 1252 (western) and 28591 (Latin-1) are there when a program names them; a character such a page has not becomes the default character, without the look-alikes Windows substitutes. Other pages are refused.
- The language is US English and the time zone UTC. `CompareString`, `LCMapString` and `GetStringType` know upper and lower case and classes only for ASCII, so a program that sorts other letters gets them in the order of their numbers.
- 256 variables. `getenv` and `GetEnvironmentVariable` read the same ones. Helm passes `SHELL=helm`.
- The system calls itself Windows 10, build 19045.
- `HeapReAlloc` with `HEAP_ZERO_MEMORY` clears from the old block's real size. That can be a few bytes more than was asked for, and those bytes keep what they held.

## Tests

- **`make test-pe`** checks the parser under the address and undefined-behaviour sanitizers: about fifty damaged headers with the exact answer for each, 4,000 random layouts against independent checks, every truncation of the samples, sweeps over headers and tables, 300,000 random header rewrites, and images made by two linkers, `lld` and MinGW's (`tools/pe-samples`). Of 348 single changes to `pe.hpp`, 323 were caught and the other 25 change nothing that can be seen.
- **`make test-pehost`** and **`make test-pehost32`** run real Windows programs on the Linux computer that builds Aphelion, with the same host code and stand-ins for the kernel and Cornea. 480,000 single-byte changes of four programs and 120,000 random rewrites either fail with a known status or load consistently. The parts are checked on their own as well: the heap against a model, UTF-8 for every character, `printf` and command lines against glibc and the documented examples, files over a file system in memory, and threads with real parallelism.
- **The boot self-test** starts 15 samples with the 64-bit host and 15 with the 32-bit one, compares their status, and checks that a DLL, a text file and a native program are refused.
- **`tools/ci-shell.sh`, `ci-sound.sh`, `ci-net.sh` and `ci-halo.sh`** use Windows programs on Aphelion as a user would.
- **`tools/real-binaries.sh <folder>`** downloads `ninja` and Microsoft's runtime libraries, prints their SHA-256 and runs them in the Linux harness, and `tools/ci-real.sh <folder>` on Aphelion. They are never committed and not part of CI.

To run one program on the Linux computer: `build/pehost_host_test --run program.exe ["command line"]`. The program's code runs natively and is not kept in a cage, so use it only for programs you would run anyway.

The host and the program share one address space. The host is no protection from the program; what a program can reach is decided by the handles the process was given.

## The C runtime, and `msvcp140.dll`

A C++ program built with Microsoft's compiler, using Microsoft's own unmodified `msvcp140.dll`, runs on Aphelion (`stdcxx.cpp`: streams, strings, containers, locale facets, threads, files and exceptions). `peinfo --coverage` reports nothing missing for that DLL. What it took:

- **Streams.** `streams.hpp` is one stream table for `msvcrt` and `ucrtbase` over the files described above: `fopen` in every mode, buffering, `ungetc`, `fgetpos`, text and binary mode, wide streams, `scanf`, and standard input.
- **Numbers.** `decimal.hpp` and `format.hpp` print and read `double` exactly, with correct rounding, and are compared with glibc. `pow`, `lgamma` and their relatives are computed in extra precision (`precise.hpp`).
- **Thread pool.** Work, timer and wait objects run on the host's own threads (`pool.hpp`).
- **`rand_s`** uses the processor's random generator and fails when there is none; it is never given weak numbers.

## Exceptions and memory

- **Exceptions.** `__try`/`__except`/`__finally`, C++ `throw` and `catch` in the Microsoft ABI, and C++ programs built by MinGW with their own runtime inside all work (`seh.hpp`, `cxx.hpp`, `dwarf.hpp`). A hardware fault reaches the program as an exception through the kernel's [trap host](RING3.md#trap-host). Vectored handlers, the unhandled filter, `signal` and `longjmp` work with them.
- **Memory.** `VirtualAlloc` and its family reserve, commit, protect and free at page granularity (`memory.hpp`). `CreateFileMapping` and `MapViewOfFile` map files and anonymous memory (`mapping.hpp`). Data imported from a DLL (MinGW's pseudo-relocations) and delay-loaded DLLs work.
- **Writable and executable pages.** The kernel never maps a page both ways. A program that asks for it gets a page that switches between writable and executable each time a fault shows which one it needs.

Limits:

- An exception that leaves `DllMain` ends the process. Dynamic exception specifications are not checked, and `RtlAddFunctionTable` is not provided, so code generated at run time cannot be unwound.
- An instruction that overwrites its own page cannot make progress on a writable-and-executable page and is reported as a fault.
- A mapping is at most 64 MiB, and there are 32 mappings and 64 views. A named mapping is shared inside one process only. A view and `ReadFile` on the same file do not see each other's changes until the view is flushed, and a view that was never flushed is lost if the process is killed.
- No image mappings (`SEC_IMAGE`), large pages or write watch. A fixed address is honoured only inside the host's own address window.

## Pipes, child processes and completion ports

An unmodified `ninja.exe` builds a project on Aphelion: it starts eight programs side by side, collects their output through named pipes and a completion port, starts a ninth when they are done, reports a failing command with its output and exit code, and has nothing to do the second time. `tools/ci-real.sh` checks this on a booted machine and `tools/real-binaries.sh` in the host harness.

- **Pipes** (`io.hpp`): `CreatePipe`, named pipes with several instances, `ConnectNamedPipe`, overlapped reads, writes and connects, `GetOverlappedResult` and `CancelIo(Ex)`. One host thread, started at the first overlapped request, waits on every pipe and child for the whole process.
- **Completion ports**: `CreateIoCompletionPort`, `GetQueuedCompletionStatus(Ex)` and `PostQueuedCompletionStatus`. A cancelled or broken request comes out as a failure that names its `OVERLAPPED`.
- **Processes** (`child.hpp`): `CreateProcessA/W` finds the program as Windows does (the program's directory, the current one, then `PATH`), passes the command line, environment, directory and three standard handles, and runs it in a second PE host, which is an Aphelion process of its own. `WaitForSingleObject`, `GetExitCodeProcess` and `TerminateProcess` work on it.
- **Shared files.** A child that is handed a file writes into the same open file as its parent. The kernel makes this work for every program, see [Files, pipes and processes](RING3.md#files-pipes-and-processes-from-files-h3).

Tests: `procs.exe` (MinGW) checks all of it from inside a program, in the harness, in the kernel self-test and from the shell. `pehost_lib_test` has 105 checks over a fake host for limits, refusals, clean-up and the order of events. 14 deliberate single-line faults in the two files are each caught.

Limits:

- A child gets its three standard handles and nothing else; other inheritable handles are not passed on. It can only be another Windows program: there is no `cmd.exe`, so a command that needs a shell fails.
- Children end when their parent does. Their process id is one the parent chose, not the one the child sees.
- `CREATE_SUSPENDED`, debugging and extended start-up information are refused. Control events are not delivered: a break sent to a child's group ends it with `0xC000013A`.
- Named pipes exist inside one process and carry bytes, not messages. There are 128 pipe ends, 16 ports and 48 children.
- A file given to a child as its output is appended to by both sides. A file given as its input is read from the start. A missing standard handle is the null device.

## Clocks

`QueryPerformanceCounter` and the system time are in nanoseconds from `clock_ns` (40): the processor's counter when the kernel measured it, it is invariant, and all cores agree on it, otherwise a hardware timer that all cores share (HPET or the ACPI timer). The 10 ms tick is used only when a machine has neither. Boots without an HPET are part of CI. `GetSystemTimePreciseAsFileTime` adds the time of day at the start to that counter, so the two always move together. Local time is UTC. This has been run under QEMU with and without KVM, not on real hardware.

## The console

A Windows program started at the prompt has a console. `ReadConsoleA/W` and `ReadFile` give edited lines (echo, Backspace, Ctrl+Z for the end), `ReadConsoleInputA/W`, `PeekConsoleInput`, `_getch`, `_getche` and `_kbhit` give single keys with virtual key codes and modifiers, `SetConsoleMode` switches between them, and `WriteConsole`, `SetConsoleCursorPosition`, `SetConsoleTextAttribute`, `FillConsoleOutputCharacter` and `GetConsoleScreenBufferInfo` draw. Ctrl+C runs the handlers of `SetConsoleCtrlHandler` in the program and in every child that shares its console, and ends a program without one with `0xC000013A`. In a pipeline the same calls fail as they do for a redirected handle.

The host translates: keys arrive as the bytes a terminal sends, and drawing leaves as escape codes (`userland/pehost/console.hpp`). The state of one console lives in a page that a family of programs shares, so a key is read by one of them only. A program that uses the console keeps one helper thread.

A program can make up to four more screens (`CreateConsoleScreenBuffer`), draw on them unseen (`WriteConsole`, `WriteConsoleOutputW`, `FillConsoleOutputCharacter`) and show one with `SetConsoleActiveScreenBuffer`. Such a screen is a grid of cells kept by the host (`screens.hpp`). It knows the documented escape codes when the program asks for them with `SetConsoleMode`: cursor movement, erasing, inserting and deleting, margins, 16 colours, 256 colours and full colours. Showing it uses the terminal's alternate screen, so leaving it, or ending, brings back what was there before.

The console has a code page for output and one for input (`SetConsoleOutputCP`, `SetConsoleCP`). Bytes written while it is 437 are shown as the line-drawing characters they are.

Limits: cells cannot be read back, `FillConsoleOutputAttribute` and mouse events are not provided, a screen has the size of the terminal and that size cannot be changed, and there is no font to ask about. A question sent as an escape code to a second screen (`ESC [6n`) is not answered. A key is reported as pressed and released at once, because the terminal does not say when it is let go; `GetKeyState` answers from the last key that was read.

Tests: `tools/pehost_console_tests.hpp` and `tools/pehost_desktop_tests.hpp` on the host, and `typing.exe` (MinGW), which `ci-shell.sh` types into: single letters, arrows as numbers and as events, Ctrl+B, a line without echo, a corrected line with characters outside ASCII, text at a place, colours and Ctrl+C. The second file also throws random and broken escape codes at screens of every small size.

## Desktop libraries, and playing NetHack

`NetHack.exe` 5.0.0, as the NetHack team built it with Microsoft's compiler, runs unmodified: a new game, saving, going on with the saved game, in its plain display and in its windowed one (`-wcurses`).

```
tools/get-nethack.sh ~/nethack          download it from nethack.org and check it
tools/ci-nethack.sh ~/nethack           play it by script on a booted Aphelion
```

To play it yourself, put the files on a disk with `build/stellarfs load <disk image> <list>`, where each line of the list is a path on Aphelion, a tab and the file on your computer, type `nethack.exe` on the Desk, or `run NetHack.exe` in its folder in Helm. The Desk's front page starts a Windows program in the folder it lies in, so its saved games stay beside it. A word after its name that is a thing on the front page keeps it there instead, and inside a constellation it always works in that constellation, where it then keeps separate games.

It asks for functions of libraries that belong to a Windows desktop. `userland/pehost/desktop.hpp` answers them, and the rule is that nothing is invented:

| Asked for | Answer |
| --- | --- |
| hashes and random bytes (`bcrypt.dll`) | real: MD4, MD5, SHA-1, SHA-256 (`digest.hpp`) and the processor's random generator. Ciphers and keyed hashes are refused. |
| dates and times in words | real, in US English (`calendar.hpp`) |
| `wsprintfW`, identifiers, keyboard tables, movable memory, `PeekNamedPipe` | real |
| the user's folders | `C:\Profile` with `AppData\Local`, `AppData\Roaming`, `Documents`, `Desktop` and `Saved Games`, and `C:\ProgramData`. `C:` is the constellation the program works in; a folder is made when it is first asked for. |
| the clipboard | text is shared with every window on Aphelion; other kinds stay inside the program |
| windows, message boxes, fonts, the registry | real, see [Windows and controls](#windows-and-controls). Without a screen for windows a message box is printed: one with only an OK button counts as answered, a question returns 0, the documented failure. |
| sounds | real, see below |
| opening a web page (`ShellExecuteA`) | "no program for this" |
| `dbghelp.dll` | a program linked to it starts, but every call fails; `LoadLibrary` does not find it |

A program's own path is `C:\name.exe` when that file really is in the folder it works in, and `A:\name.exe` otherwise.

## Sound

`userland/pehost/winmm.hpp` answers `winmm.dll` with a voice of Chorus (see [SOUND.md](SOUND.md)): the 18 `waveOut` functions, `PlaySound` and `sndPlaySound` for files and memory, once or in a loop, and `timeGetTime` with its companions. `Beep` plays a real tone and takes its time. Headers finish when their last sample has been taken, in order, and are reported by function or event. Without a speaker `waveOutGetNumDevs` is 0, nothing opens, and `Beep` rings the terminal's bell.

`tools/pe-samples/song.c` checks it from the program's side, and `tools/ci-sound.sh` compares what came out of the sound chip.

Limits:

- `waveOutSetVolume` takes the louder of the two sides; there is no balance. The volume belongs to the program and does not change the Desk's loudness.
- Reports to a window or a thread (`CALLBACK_WINDOW`, `CALLBACK_THREAD`) are refused.
- `PlaySound` does not know resources or the names of system sounds, and plays no default sound for a missing file.
- A sound of less than two seconds from `PlaySound` is heard but not listed among the voices.
- No recording (`waveIn`), no MIDI, no DirectSound, XAudio2 or WASAPI. Many games use one of those.
- Eight devices at once in one program, 256 headers waiting in each.

## Sockets

`userland/pehost/winsock.hpp` answers `ws2_32.dll`, `wsock32.dll` and `mswsock.dll` through Comet (see [NETWORK.md](NETWORK.md)), by name and by ordinal: blocking and non-blocking sockets, `select`, `WSAPoll`, network events (`WSAEventSelect`), overlapped calls with events and completion ports, `AcceptEx`, `ConnectEx` and `GetAcceptExSockaddrs`, socket options, and names (`getaddrinfo` in both widths, `gethostbyname`, services and protocols). `ReadFile`, `WriteFile` and `CancelIoEx` work on sockets as well.

`tools/pe-samples/net.c` makes 113 checks. `make test-pehost` runs it against the kernel's own streams and a stand-in for Comet, and `tools/ci-net.sh` on Aphelion, where it also downloads a file and serves visitors. Under Wine, run as a program for comparison, 109 of the 113 agree. The others: sending on a socket that was never connected, an address that is too short, a refused letter (Wine does not report it), and the error that ends a wait when the socket is closed; there the answers follow what Microsoft documents.

`userland/pehost/scan.hpp` reads numbers and words from text (`sscanf`, `fscanf` and their `_s` forms), which the sample needed, with the sizes Windows gives them.

Limits:

- IPv4 only. No raw sockets, no out-of-band data, no completion routines, no `WSARecvMsg`, `WSASendMsg`, `TransmitFile`, `DisconnectEx` or `WSADuplicateSocket`, no lists of interfaces and no `iphlpapi.dll`.
- `AcceptEx` that also wants the first data is refused, and so is a condition function in `WSAAccept`.
- Sockets are not passed to child programs.
- A letter to the outside holds at most 1,472 bytes, one at home 16,356. Buffers always hold 64 KiB. Keep-alive settings are stored and change nothing.
- `IP_TTL` and joining a multicast group are refused. An address becomes a name only for this computer itself.
- `%ls` and `%lc` read ASCII only.
- `curl.exe` and BusyBox for Windows still miss about a hundred functions that have nothing to do with sockets (security descriptors, LDAP, volumes). Go programs for Windows are refused, because their images are larger than 16 MiB and need vectored exceptions and thread contexts.

## 32-bit programs

A PE32 program for i386 runs in a host of its own, `pehost32`. It is the same source as `pehost`, compiled for 32 bits, so both know the same functions. The processor runs 32-bit code itself; nothing is emulated. Whoever starts a program (the kernel's launcher, Moons, Halo, a Windows program with `CreateProcess`) reads the file's header and picks the host. A program of one size can start one of the other and gets its exit code.

What had to be written anew is what the two worlds do differently:

- **Calls.** `stdcall`, `cdecl`, `fastcall` and `thiscall` instead of one convention. `gate32.asm` holds the ways in and out.
- **Thread block.** `fs` points at it, with 32-bit fields.
- **Exceptions.** The handlers form a chain on the stack that starts at `fs:[0]`, instead of tables in the file (`seh32.hpp`, `chain32.hpp`). C++ exceptions of Microsoft's compiler (`cxx32.hpp`) and of MinGW both work.
- **Old functions** that only 32-bit C libraries have, such as `_ftol` and the `_CI` family (`old32.hpp`).

The host sits at `0x7A000000`; programs and their memory lie below it. `docs/pe32-supported.txt` is the list of functions, made by the same rule as the 64-bit one, and `peinfo --supported32` reads it. `make test-pehost32` runs the 32-bit samples on Linux, and the boot self-test, the shell, sound and network lanes run them on Aphelion.

Not there: 16-bit code.

## Windows and controls

A Windows program can open windows. Each one is an ordinary window of Cornea, with Aphelion's bar around it, and lies beside native ones. Nothing of Windows is copied: the controls are drawn anew in Aphelion's look, with its letters, and the messages behind them follow the documentation.

| Part | Files |
| --- | --- |
| drawing: pens, brushes, regions, bitmaps, text, all 256 raster operations | `region.hpp`, `letters.hpp`, `gdi.hpp`, `dib.hpp`, `gdi32.hpp` |
| windows, messages, hooks, timers, focus, scroll bars, menus | `pane.hpp`, `windows.hpp`, `input.hpp`, `frames.hpp`, `menus.hpp`, `user32.hpp` |
| buttons, labels, text fields, lists, combo boxes, status bar, progress bar, slider | `controls.hpp`, `edit.hpp`, `lists.hpp`, `tools.hpp`, `look.hpp` |
| dialogs, message boxes, Open, Save as, Find, Replace, Font, Colour | `dialogs.hpp`, `filebox.hpp` |
| clipboard, resources, settings, text and path functions | `clip.hpp`, `resources.hpp`, `settings.hpp`, `words.hpp` |

- **Where a window is.** A program is told a place on the screen that Cornea never sees: windows go where the user puts them. Menus, open lists and tips are leaves of their window (see [RING3.md](RING3.md)).
- **Sharpness.** A program that says it knows about scaled screens draws in real points. All others draw as at 100 %, and their picture is enlarged.
- **Settings.** The registry is a file anybody can read, `C:\Profile\settings.reg`, in the text form `regedit` writes. It holds only what programs put there. Two programs that write at the same time do not lose each other's keys.
- **Files.** `C:\` is the constellation the program works in, so Open and Save as cannot leave it.

Three programs written for this, `drawing.c`, `windows.c` and `extras.c`, print what every call did: 950 lines in all. The same files ran under Wine, and both sizes say the same on Aphelion, line for line. `notes.c` is a small application and `boxes.c` opens the dialogs; `make test-pehost` and `make test-pehost32` play them with keys and clicks from the `.play` files next to them, on a stand-in for Cornea (`tools/pehost_stage.hpp`). The session `apps` of `tools/ci-halo.sh` starts the first four from Halo's line on Aphelion itself. Wine's own Notepad, Minesweeper and Clock were tried by hand and work; they are not part of the repository.

Limits:

- No Direct3D, OpenGL, GDI+ or Direct2D, so no game that draws with them. No COM objects, no OLE, no drag and drop, no printing.
- Of the common controls there are the status bar, the progress bar and the slider. Toolbars, tabs, trees, list views and property sheets are missing; a program that creates one gets an error.
- The fonts are Aphelion's two, whatever name is asked for; fonts from files or from the program are not loaded. Widths differ from Windows, so text may break elsewhere.
- Windows cannot be layered, transparent or cut to a shape; those calls are taken and change nothing. A program can neither minimise nor maximise its window. It can bring one of its windows before another of its own, but never before those of other programs. There is no icon beside the clock.
- Templates and hooks for the file, find, font and colour dialogs are ignored, and one file is chosen at a time. Services, permissions and other users' settings do not exist in the registry.
- The keyboard is a US one, and nothing composes Chinese, Japanese or Korean.
