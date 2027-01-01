# Architecture

How the kernel is built today. For where it is going, see the [README](../README.md).

## The "Cosmos" naming model

Every subsystem shares one naming scheme instead of generic OS-dev vocabulary, and the
metaphor maps onto the real mechanics:

| Subsystem | Term | Meaning |
|---|---|---|
| Physical memory | **Universe** | Buddy allocator (`mm/pmm.cpp`) |
| Kernel allocations | **Kernel heap** | Slab classes over Universe (`mm/kheap.cpp`), backs `new` and `delete` |
| | Galaxy / Orbit / Planet | A firmware-reported region / one buddy free list / one allocated block |
| Virtual memory | **Constellation** | An address space (one PML4); *The Core* is the kernel's own |
| Scheduler | **Orbital** | MLFQ scheduler (`sched/orbital.cpp`) |
| | Sun / Satellite / Orbit | A core / a kernel thread / a priority ring (4 of them) |
| Filesystem | **Stellar FS** | Graph-based COW filesystem (`fs/stellar.cpp`) |
| | Star / Constellation | Any object (file or directory) / a directory |

### Boot sequence

```mermaid
flowchart LR
  A["Limine hands off"] --> B["GDT / TSS / IDT"]
  B --> C["Universe: buddy allocator"]
  C --> D["The Core: own page tables, CR3 switch"]
  D --> D2["Kernel heap"]
  D2 --> E["x2APIC or xAPIC"]
  E --> F["ACPI MADT, IOAPIC, keyboard"]
  F --> G["Block drivers and Stellar FS"]
  G --> H["Reclaim bootloader memory"]
  H --> I["Wake APs"]
  I --> J["Orbital scheduler"]
```

### Memory

**Physical (`Universe`).** Real buddy split and coalesce, spinlock-protected so every core
can allocate concurrently. DMA buffers are tracked in a table sorted by address, so turning a pointer back into a
physical address is a binary search and a foreign pointer is refused.

**Kernel heap (`kheap`).** `kheap::alloc` and `kheap::free` sit on top of Universe, and `operator new` and
`operator delete` (`mm/new.cpp`) call them. Requests up to 2048 bytes come from 14 size classes (16, 32, 48, 64, 96, 128,
192, 256, 384, 512, 768, 1024, 1536, 2048). Each class has its own lock and a list of slabs that still have free
objects; a slab is 1 to 4 pages taken from Universe, carries a 64-byte header, and holds at least four objects.
Larger requests take exactly the pages they need straight from Universe: the buddy block is rounded up to a power of
two, and the unused tail is handed back at once. A one-`u32`-per-page map records which pages belong to a slab class
and where a large block starts, so `free` needs no size argument and rejects anything it never handed out. Freed
objects are filled with `0xDD`; the next allocation of that object checks the fill, so a write to freed memory stops
the kernel with a message instead of corrupting something later. Freeing an object twice, freeing the middle of an
object, freeing a large block twice and freeing a pointer the heap does not own are all fatal. Every pointer is
16-byte aligned; larger alignments are not supported and `operator new` has no aligned form, so asking for one fails to
link instead of misbehaving. `operator new` stops the kernel when memory runs out (there are no exceptions), while
`kheap::alloc` returns `nullptr`. A slab that becomes empty goes back to Universe unless it is the only one with free
space in its class. `kheap::stats()` reports live objects and bytes, slab and large-block pages, call counts and
failed allocations. Everything in the kernel whose size is not known beforehand comes from it: files in memory, listings, memory
objects, messages, the screen's backbuffer and Helm's rows.

**Virtual (`Constellation`).** The Core is built fresh instead of continuing on Limine's
tables (`mm/vmm.cpp`): reusing bootloader-reclaimable memory before replacing the tables that
point into it is a real use-after-free.

**Everything after boot is SMP-safe.** One lock covers all page-table edits. Changing or removing an existing
mapping (`map_*` over a present entry, `unmap`, `protect`, replacing a page table) ends in a TLB shootdown
(`arch/x86_64/tlb.cpp`): the editing core publishes the range, sends a fixed IPI (vector `0x30`) to every other
core that can hold the translation, and waits for each to acknowledge before it frees anything. Adding a mapping
where there was none needs no shootdown. Cores that spin on either lock keep servicing pending shootdowns, so two
cores can never wait on each other with interrupts off. A core joins the set once its IDT and APIC are up
(`tlb::init_core()`), and the boot self-test proves the protocol: every core reads a page, the page is remapped,
protected and unmapped, and every core must see the change at once.

**Address spaces.** `constellation::Space` is one PML4. All 256 kernel-half slots are populated at boot and copied
into every new space, so a later kernel mapping is visible in all of them without touching any space. User spaces
(`create_space`, `space_map`, `space_unmap`, `space_protect`, `activate`, `destroy_space`) only accept addresses
below `USER_LIMIT`, set the U/S bit at every level, and refuse writable+executable mappings. A user-space change
only shoots down the cores that currently have that space loaded. Programs run in ring 3 in these spaces; see [RING3.md](RING3.md).

**Firmware tables.** The direct map no longer aliases reserved memory above 4 GiB. `map_firmware()` hands out a
pointer for any physical range: the direct-map address when it is already covered, otherwise an uncached,
read-only, non-executable window at `FIRMWARE_REGION_BASE`. ACPI parsing goes through it.

**Memory map size.** The kernel copies at most 512 memory-map entries from the bootloader. If the firmware reports more, the
boot stops with a message instead of quietly dropping the rest.

**Known limits.** Firmware windows made by `map_firmware()` are never unmapped, and the window has a fixed budget. Page tables
emptied by `unmap` are not freed. A page fault in the kernel is a panic; a fault taken in ring 3 ends the process (see [RING3.md](RING3.md)). Physical frames have no
reference counts, so nothing can be shared copy-on-write. The DMA table holds at most 256 live buffers.

**Per-core protections.** Besides NX, WP and PAT, each core turns on SMEP and SMAP when the CPU has them. SMAP is
never lifted: the kernel does not touch user addresses directly. `usercopy` walks the process page tables and copies
through the direct map, so no `stac`/`clac` is needed.

### Scheduler (Orbital)

Four rings with growing slices (2, 4, 8, 16 ticks of 10 ms) and a CPU allotment per ring (8, 16, 32 ticks; the last
ring has none). A Satellite is demoted when it has used its ring's allotment, whether or not it yielded in between,
so a task cannot stay in the top ring by yielding just before its slice ends. `yield()` no longer promotes anything.
A Satellite that slept for at least five ticks moves up one ring on wake; short sleeps change nothing. Every 50 ticks
each core boots everything back to the top ring. The policy is pure code in `mlfq.hpp` and the queues are in
`runq.hpp`, both of which `make test-sched` exercises on the host, including a task that tries to game the policy.
Context switching lives in `sched/context_switch.asm` + `orbital.cpp`; preemption comes off the APIC timer.

**Each Sun has its own four-ring run queue and lock.** A Sun with nothing local scans the others through a registry
of started cores (never holding its own lock) and steals the highest-priority ready Satellite. A new or woken
Satellite is placed on an idle core when there is one, otherwise locally.

**Idle Suns sleep until told.** The idle loop is `cli`, publish the idle flag, re-check the queues, `sti; hlt`, so a
wake-up cannot slip between the check and the halt. Placing work on another core sends it a reschedule IPI
(vector `0x31`). The handler re-checks that there is something to run, so a stale IPI costs a few cycles. A woken
Satellite in a higher ring than the one running on its core preempts it the same way (a self-IPI when the target is
the sending core), instead of waiting for the next 10 ms tick.

**One Satellite may be prompt.** The mixer of the sound has 43 ms before a gap is heard, and with one Sun a turn or two
of its equals can use that up. A prompt Satellite wakes on the top ring, goes before its equals and preempts them. It
gets no more time than others: if it does not sleep, it sinks through the rings like any other. Only the kernel gives
this out, and only Chorus has it.

Finished Satellites (entry returns, `exit_current()` or `exit_with(status)`) go on a global zombie list and are
reaped by whichever Sun idles next. Each Satellite has an id, and a ring of the last 256 exit records lets
`join(id, &status, timeout_ms)` return `Exited`, `TimedOut`, `Unknown` (never existed, or evicted from the ring) or
`Self`.

**Every Satellite owns its CPU state.** Each carries a private x87/SSE/AVX save area (XSAVE when the CPU has it,
FXSAVE otherwise), saved and restored eagerly on every context switch, so one Satellite's registers can never reach
another's and there is no lazy-FPU window to attack. A new Satellite starts from the architectural reset state
(control word `0x37F`, MXCSR `0x1F80`). The same switch point points the core's TSS `rsp0` at the incoming
Satellite's kernel stack and loads its address space when it differs from the outgoing one, so a Satellite can later
enter ring 3 and trap back onto its own kernel stack. The kernel itself is still built without SSE (an interrupt
handler would otherwise clobber the interrupted Satellite's registers), which is why `-mgeneral-regs-only` stays.

**Sleeping and waiting.** `sleep_ms()` parks a Satellite until the tick clock reaches its deadline. `WaitQueue`
parks Satellites until a predicate holds and wakes one or all; `wait_until_for()` adds a timeout. The queue's lock is
released only after the parked Satellite's context is saved, so a waker on another core can never run it while it is
still on the old core. A timed wait can be ended by two parties, the waker and the tick that notices the deadline.
Each wait carries an epoch and whoever advances `claimed_epoch` to it with a compare-and-swap wins, so a Satellite
is woken exactly once per wait even when both fire together. `Semaphore` and `SleepLock` are built on this; a
`SleepLock` is owned by a Satellite, is not recursive (locking twice halts with a message), and a zeroed one is a
valid unlocked lock. No global constructors run in this kernel, so every global must work as all-zero memory.

**No starvation.** Every 50 ticks each core moves everything in its lower rings back to the top ring, so a
CPU-bound Satellite that was demoted cannot be starved forever by a stream of short ones.

**Stacks are guarded.** Every pool Satellite and every Sun's idle Satellite owns a fixed
64 KiB slot in a dedicated virtual region: an unmapped guard page, 32 KiB of stack, then
unmapped space. The slots are mapped once, before the secondary cores start, and are reused
rather than freed, so no TLB shootdown is ever needed. An overflow faults into the guard
page and ends in a double fault on the IST stack, whose panic message names the overflow. The double-fault and NMI
stacks have guard pages of their own, so overflowing one of those resets the machine instead of silently corrupting
the neighbouring core's stack.

### Storage: one HAL, three drivers

```mermaid
flowchart TD
  FS["Stellar FS"] --> HAL["blockdev::Device (HAL)"]
  HAL --> V["virtio-blk: PCI, MSI-X"]
  HAL --> A["AHCI / SATA: MSI, NCQ"]
  HAL --> N["NVMe: MSI-X, 16 commands per batch"]
```

The HAL is a small virtual interface (`read_sector`, `write_sector`, batched variants, `flush`,
`capacity_sectors`). `flush` is a virtio FLUSH request, AHCI FLUSH CACHE EXT, or an NVMe Flush. Probe order is virtio-blk → AHCI → NVMe; the first that finds a disk
registers.

| Driver | Details |
|---|---|
| **virtio-blk** | Full modern virtio-pci transport (capability parsing, reset → ACK → DRIVER → FEATURES_OK → DRIVER_OK, only `VIRTIO_F_VERSION_1`), split virtqueue, MSI-X completion, 16 requests in flight |
| **AHCI / SATA** | Found by PCI class, port rebase, IDENTIFY, READ/WRITE DMA EXT, NCQ batches, MSI completion |
| **NVMe** | Admin + I/O queue pair, IDENTIFY, MSI-X (MSI fallback), PRP1 transfers through bounce buffers, 16 commands per batch |

All three wait with `cli` / check / `sti; hlt` (no lost-wakeup window) and fall back to
polling if no interrupt arrives.

### USB

The USB driver starts in every mode when the machine has an xHCI controller; `usb=off` keeps it out. Keyboards work in every mode.
Disks are different: only `storage=usb` lets the driver set one up. Otherwise a stick is listed and left alone.

`xhci` finds class 0C/03/30 devices, maps BAR0 uncached, takes the controller from the firmware (USB legacy support
handoff) and resets it. It has one command ring and one event ring; rings are 256 TRBs with a toggling link TRB, and 32- and
64-byte contexts both work. Every event goes through one dispatcher: the answer to a command, the end of a transfer
somebody waits for, a report from a keyboard or hub, or a change at a port. Whoever waits for a disk therefore also hands on the
keys that arrive meanwhile. `pci::send_messages` sets up MSI-X or MSI; a controller that has neither is looked at every 8 ms. A STALL halts the endpoint,
so the driver issues Reset Endpoint and Set TR Dequeue Pointer for it (control pipe included) and, for bulk and interrupt pipes,
CLEAR_FEATURE(ENDPOINT_HALT). A transfer that times out marks the device dead, because the ring state cannot be
trusted afterwards. All waits are bounded.

`usbtree` keeps the devices as a tree of up to 32. One Satellite, `usb`, sleeps until something happens: a port changed, a hub reported, a key is to
repeat, a pipe needs repair. A new device must stay connected for 100 ms, then its port is reset and it gets an address, with three attempts. A device
behind hubs is addressed with its route and, if it is slow and a fast hub is on the way, with the hub that translates for it. When a hub goes, everything behind it goes
first. A slot that the controller does not give back keeps its memory, since the controller might still write there. A disk that
was in use is never replaced by another device in its place, because the storage layer still holds it.

`usbkeys` (pure, host-tested) turns the eight-byte boot report into the key codes of the PS/2 decoder, so both kinds of keyboard share one layout. USB keyboards do not
repeat keys on their own; the driver does, after 400 ms and then every 33 ms. Each keyboard has its own Shift and Caps Lock, and shows its own lights.

With `storage=usb` the boot waits until the tree has been quiet for a second, at most eight, before it looks for the stick, which may sit behind a hub.

Mice, tablets, touch screens and keyboards that send something else than the boot report are read by their own description, see Input below.

What is missing: the USB 3 half of a hub is named but not driven (keyboards and mice use the other half); UAS; isochronous transfers; and any controller other than xHCI. The words `usb` in Helm
and `devices` on the Desk show the tree with the reason beside everything that is not used.

### USB storage

`storage=usb` starts the USB storage layer; no other disk driver runs.

`usbproto` (pure, host-tested) walks configuration descriptors for a Bulk-Only Transport interface (alternate setting
0, SuperSpeed companion bursts) and builds and parses CBW, CSW and the SCSI commands used: INQUIRY, TEST UNIT READY,
REQUEST SENSE, READ CAPACITY(10/16), READ and WRITE (10 or 16 as the range needs) and SYNCHRONIZE CACHE.

`usbstor` runs the BOT state machine under one command mutex: CBW, optional data stage, CSW. A stall in the data stage
clears the halt and still reads the CSW; a bad signature, tag or phase error performs the reset recovery (class reset
plus clearing both halts). Success is judged by the CSW status and by the residue: a read or write that moved fewer
bytes than asked is a failure, never a short success. UNIT ATTENTION is retried. Only 512-byte-sector media is driven.

`diskmap` (pure, host-tested) decides what a drive is. It reads LBA 0 and 1, validates the MBR, the GPT header and
entry array by CRC, and reads the ISO 9660 descriptor at LBA 64, to learn where the image ends: the end of the last
partition, the backup GPT, or the ISO volume size, whichever is highest (a damaged GPT counts as the whole drive).
`identify` compares the drive with what the kernel booted from: the GPT disk GUID from Limine's executable-file
response wins, a different GUID rejects the drive, and a drive without a GPT falls back to the volume id
`APH<12 hex>` that the Makefile stamps into the ISO and into the kernel from the same hash of the object files.
`tail` then yields the free space: start at the end of the image rounded up to 1 MiB plus a 1 MiB guard, end at the
drive's last whole MiB, at least 16 MiB, otherwise none.

Only the drive that matched exactly once gets a `Window`, a block device restricted to that range and registered
with `blockdev`. Stellar mounts it like any other disk. Nothing before that point issues a write to any USB drive,
and the window never accepts a sector outside its range. The window is never formatted at boot, not even in test
mode; `storage init erase <MiB>` in the shell formats it, and only when the typed size equals the window size and
no Stellar volume is already there.

### Locking

`orbital::Mutex` is recursive and owned by the Satellite. A waiter sets a
contended bit in the owner word and sleeps in a queue chosen by the address of the word; `unlock` wakes one waiter, and
only when that bit is set (see [Engineering notes](ENGINEERING.md), items 20 and 110). Stellar has one mutex and each block driver has
its own around every request, always acquired in that order. Before the scheduler runs, a
waiter spins. `WaitQueue`, `Semaphore` and `SleepLock` cover waiting for events, such as keyboard input.

`cpu::Spinlock` is for a few instructions at a time and is always taken with interrupts off. Otherwise the timer could switch away
from the owner while the next Satellite on that core spins for the lock. Each lock notes when the rule is broken, and the boot
self-test reports it (`[selftest] locks`).

### Boot words and the timer

Limine passes the kernel command line; `bootcfg` reads six space-separated words from it, `mode=shell|test`,
`face=halo|desk|line` (what shell mode starts with; Halo if nothing is said, and the Desk where there is no screen for windows), `storage=auto|off|usb`, `timer=auto|hpet|pm|pit`, `usb=on|off` (on if nothing is said) and `sysfuzz_seed=<decimal number>` (the seed of the ring-3 syscall fuzzer
in the test self-test; zero or absent means the built-in sequence; `make iso TEST_SEED=<n>` writes it into the test entry and
`tools/ci-seeds.sh` runs several seeds). An unknown word, or a seed that is not a decimal number that fits 64 bits, is reported and ignored. `storage` defaults to
`off` in shell mode and `auto` in test mode. With `storage=off` no virtio, AHCI or NVMe driver is started and no
filesystem is mounted, so nothing on the machine can write to a disk. **A boot with no command line is still test
mode with storage on**, so every configuration the Makefile generates names both words explicitly.

`make iso` writes `build/limine.conf` with two entries, `Aphelion Shell` (`mode=shell`) and `Aphelion Test`
(`mode=test`). `PROFILE=dev` (the default) passes `storage=auto` and boots the shell entry after 3 seconds, with the test entry one key press away in the Limine menu;
`PROFILE=usb` passes `storage=usb` on the shell entry and `storage=off` on the test entry and boots the shell after 5
seconds, so an ISO written to a stick never initialises an AHCI, NVMe or virtio driver and can reach only the USB
window described above. `BOOT_DEFAULT=shell|test` and `MENU_TIMEOUT=<seconds>` override either
profile. `make test-iso` builds `build/aphelion-test.iso`, the same menu with the test entry preselected, and CI builds that image with `MENU_TIMEOUT=0` for the boot and crash-fuzz jobs. In shell mode `kernel_main` skips the demo Satellites, the stress
workers, the filesystem test suite and the scheduler self-test, keeps the bootloader-memory reclaim task and starts
the Desk, or Helm with `face=line`. The disk is mounted when it already holds a Stellar volume. A completely blank disk (its first 64 sectors are all zero) is formatted automatically on a shell boot; a disk that holds anything else is never touched unless the user runs `kindle erase`, and the USB window is never formatted without `storage init erase`.

The APIC timer is calibrated against the first working reference of HPET, ACPI PM timer (3.579545 MHz, 24 or 32
bit as the FADT says) and the PIT, with a TSC-based timeout on every wait so a reference that does not count can no
longer hang the boot (the old PIT-only loop could). In test mode all references are measured and must agree within
25%. The TSC frequency measured at the same time is available as `timesrc::tsc_khz()`.

### Clock

`clock` (`drivers/clock.cpp`) gives the filesystem its `mtime`. It reads the CMOS RTC once after ACPI is up and
again just before the scheduler starts (the filesystem self-tests run for seconds first), then adds the time since
start, `uptime_ms()`. `now_ms()` is Unix milliseconds, or 0 if the RTC is
unreadable or reports an invalid time, so a missing clock looks the same as before. The RTC is assumed to be UTC and
in 2000 to 2099. Date math lives in `civil.hpp` so the host suite tests it.

`uptime_ms()` is the nanosecond clock in milliseconds when the TSC is invariant, was measured, and agreed on every core
at start-up. Otherwise it is a tick counter that the boot core's APIC timer advances every 10 ms, and each tick puts
it right from the HPET or the ACPI timer. Only a machine that has none of these loses time while interrupts
are masked. A thread that sleeps for less than a tick wakes on time where the TSC is invariant: its core shortens the timer once, for the
deadline that comes before the next tick. Everywhere else it wakes on the 10 ms tick.

### Console (Cornea)

`framebuffer.hpp` is now a thin compatibility layer over `cornea`. Cornea is a character-cell terminal drawn
into the Limine framebuffer. The emulator (`term.cpp`) is pure and host-tested: UTF-8 in, a grid of
`{glyph + attributes, fg, bg}` cells out, with SGR (16 colours, 256-colour and 24-bit), cursor movement, erase,
insert and delete for characters and lines, scroll regions, save/restore cursor, autowrap and OSC swallowing. It
keeps a dirty-row bitset and a record of how far the screen scrolled so the renderer can move pixels instead of
repainting.

The renderer draws into a RAM backbuffer and copies finished rows to the framebuffer in sequential runs, because
the framebuffer is mapped write-combining and reading it back is very slow. A scroll is one `memmove` in RAM plus a
row copy to the screen. If the backbuffer allocation fails (or the screen needs more than 96 MiB) it draws straight
to the framebuffer and says so on the serial log. The grid is centred, with the leftover pixels filled in the
background colour. Erase operations only mark the cells whose contents actually change, so clearing a mostly empty
screen redraws only the rows that held text, and runs of blank cells with the same background are filled with
one `rep stosq` per pixel row instead of being drawn cell by cell.

Lines that scroll off the top of a full-screen region are copied into a ring of up to 2000 lines (capped at 12 MiB)
taken from the kernel heap at boot. `cornea::scroll_view` moves a view window back through that ring and the renderer
draws from it instead of the live grid, with the cursor hidden. Any output returns the view to the bottom. Helm binds
PageUp and PageDown to a page and Shift+Up and Shift+Down to a line. The ring does not survive a terminal
reinitialisation and holds nothing for scrolls inside a smaller region, such as an editor's.

The font is JetBrains Mono (SIL OFL 1.1, notice in `kernel/data/JetBrainsMono-OFL.txt`) baked by
`tools/bakefont.py` into `kernel/data/cornea-fonts.bin` at 9x20, 11x24 and 14x31 (4-bit coverage, regular and
bold), picked by screen size. Box drawing, block elements, braille, arrows, geometric shapes, a few mathematical
symbols and the rupee sign are drawn by the baker rather than taken from the font so that lines join across cells.
The blob is linked with `incbin`. Regenerate it with
`python3 tools/bakefont.py <dir of fontsource jetbrains-mono woff files> kernel/data/cornea-fonts.bin`
(`python3 tools/bakefont.py --extend kernel/data/cornea-fonts.bin` adds only the drawn shapes that are missing and leaves every letter as it is)
(needs `fonttools` and `pillow`).

Unicode scope: Latin (including extended and Vietnamese), Greek, Cyrillic, symbols, box drawing and braille.
CJK and emoji are treated as two cells wide and draw the replacement glyph. Combining marks are dropped without
moving the cursor. Indic and Arabic scripts need shaping and are not supported. Invalid UTF-8 prints U+FFFD.

The console lock is an `orbital::Mutex`, taken only after `cornea::enable_locking()` (called once the boot core's
scheduler is up; before that the boot is single-threaded and the mutex cannot work, see ENGINEERING 40). The panic handler calls `enter_panic()` first, which makes the console
skip the lock, because the panicking Satellite may be interrupted code that held it.

### Input

`keymap.hpp` holds two pure decoders that emit `input::Key {codepoint, Sym, modifiers}`: a scancode set 1 decoder
for the PS/2 keyboard (the i8042 is told to translate, so set 2 keyboards arrive as set 1) with Shift, Ctrl, Alt,
AltGr, Caps Lock, Num Lock, the keypad, F1 to F12, the extended keys and the Pause sequence; and an ANSI decoder for
the serial port (CSI and SS3 arrows, Home/End, function keys, modifier parameters, Alt+key, UTF-8). A lone ESC is
released by a 40 ms idle timeout. The layout is US only.

Interrupt handlers do nothing but decode and push into a 256-entry queue; they never print. `input::read` blocks
on a `WaitQueue` with a lock-free predicate and wakes every 25 ms to poll both devices. Programs in ring 3 sleep until
a key is there and poll nothing, so the task `keys` looks at the keyboard every 8 ms until its interrupt has proved that it
brings the keys, and every 250 ms from then on. A keyboard whose interrupt never arrives works in both cases. The i8042 driver bounds every wait, treats a status of 0xFF as "no
controller". Its mouse port is used only when there is a mouse behind it; `ps2mouse.hpp` reads plain mice, mice with a wheel and mice with five buttons. The 16550 driver probes the scratch
register and treats a UART that does not answer as absent (output is then dropped rather than spun on) and bounds
every transmit wait. USB keyboards push into the same queue (see USB above).

**Everything that points.** `hid.hpp` (pure, host-tested) reads the description that a HID device gives of itself and turns it into a list of controls:
keys, buttons, wheels, places, fingers. The same code serves USB and I2C. A device may describe up to 112 controls in 32 reports; what goes beyond that is left
out, never written past the end. Touchpads are switched to the mode in which they report every finger, and fingers are passed on in hundredths of a
millimetre. What they mean (a tap, a scroll, a pinch, a swipe) is decided in ring 3, in Cornea. Every key, button, movement and finger is a record of 24
bytes (`senseabi.hpp`) in a ring; whoever holds the stream of senses reads them, and gets a "missed" record if it was too slow. While
nobody holds it, keys go to the text screen as before. The word `feel` in Helm shows the records as they come.

**Touchpads in laptops** hang on an I2C bus, and only the firmware knows where: in code for a small machine (AML) inside the ACPI tables. Sextant
(`rust/sextant`) runs that code in ring 3. It can read memory through a stream that refuses ordinary RAM, and whatever the code writes stays in a copy that
is thrown away, so the firmware's code changes nothing on this machine. It answers with one line for each device: which controller, which address, which pin. `touch.cpp`
checks that line and drives the device with `dwi2c.hpp` (DesignWare controllers, as AMD and Intel build them in) and `i2chid.hpp` (HID over I2C), both
tested against a made-up chip. The pin that says "there is something to read" is known for AMD processors and looked at every 4 to 10 ms;
elsewhere the device itself is asked every 16 ms. **This has never been tried on a real touchpad.** A controller that the firmware left without power is not switched on; the
kernel then says that it does not answer, and gives up after four attempts.

### The screen and windows

Two things carry the name Cornea. The one above is the text screen in the kernel. The other one (`rust/cornea`) is a program in ring 3 that puts
windows together. It starts with the first window, and ends 200 ms after the last one is closed; then the text screen is back as it was.

`glass.cpp` gives that program the screen: a memory object with the pixels, and a stream into which it writes the areas that changed. The kernel copies
those areas to the framebuffer, or hands them to a virtio graphics card (`screencard.cpp`) if there is one. The card is reset when Cornea ends, which makes it
an ordinary framebuffer again. When the window of the virtual machine changes its size, the card says so, Cornea gets a new screen of that size, and every window moves
to a place where it can be seen. After a panic nothing of this is used: drawing is refused, the card is reset, and the kernel's own small screen writes to the framebuffer.

A program asks for a window on the line in its `panes` slot (see [RING3.md](RING3.md#windows)). Its picture is a memory object of its own, and it
gets one channel for that window, so it cannot name, see or reach anybody else's. Cornea copies what has changed when the program says that a frame is done;
a half-drawn frame is never shown. `rust/canvas` holds what both sides draw with: areas, paths with smooth edges, letters (Inter and JetBrains Mono, as outlines), shadows and
rounded corners. All drawing is done by the processor.

Halo (`rust/halo`) is the desktop. It is a program in ring 3 like any other, with one thing nobody else has: a second line to Cornea, over which the kernel lets it ask for
windows (`halo.cpp`, the handle comes with the word `crown`). Only windows from that line may give orders, for example to lie under everything, to be the strip at the bottom, or to
bring, hide and close other windows. Cornea ends the window of anybody else who tries, and tells Halo which windows there are, with title, space and state.

Halo is made of parts that know nothing of each other's work. `mind.rs` turns what somebody says into a list of offers, each with a sentence that says what it does; `face.rs` draws
them and `plain.rs` writes them, so both faces mean the same. `scroll` gives a program that writes text a window, with a terminal emulator of its own (`term.rs`); it passes requests for windows on and
opens no window of its own when a program asks for one before it has written anything. `visit` fetches a page (`rust/fetch`, which `bring` uses too), makes blocks of text of it (`html.rs`) and lays them out (`flow.rs`). `form.rs` knows the fields of a page and
what is sent when a button is pressed, `links.rs` takes the detour out of links that only count clicks, and `scripts.rs` writes `‹Tamil›` instead of a row of boxes where there are no letters for a script.
`music` and `settings` are programs of their own. What you choose in Settings is a small page on the disk, `.desk/habits`; Halo reads it and tells Cornea and the others what concerns them.
The panel (`panel.rs`) shows the voices Chorus reports. A voice without a name, such as the short sounds of a game, is heard but not listed; whoever listens to the microphone always is.
What Halo starts holds a handle to itself, so it goes on when Halo falls. The kernel tells Halo about sound and devices, and Halo asks it to switch off or to change the sound. It passes
on what the window of the Desk asks the kernel. There is one such window: asked again, Halo brings it to the front and tells it what to show. With `face=halo` the Desk also starts on the
text screen and the serial line as soon as somebody looks there (Ctrl+Alt+Escape) or types.

The games (`rust/games`) have their rules in C headers without a single call to the outside (`userland/games/snake.h`, `pacman.h`): so many steps, this turn, what happened. Three things use
the same ones: the programs with windows, the Windows programs in `tools/pe-samples`, and `tools/games_host_test.cpp`, which plays hundreds of games in a second.

The volume keys go to Chorus in the kernel, so they work in every face, with or without windows.

The keeper of the moons also looks after Cornea and Halo. When Cornea falls, it is started again, and the programs ask for their windows again with their "seat", a
note with place, size and order that Cornea gave them earlier. The pointer returns to its place, too. Ctrl+Alt+Escape sends Cornea away and brings it back,
whatever it is doing, because the kernel looks for these keys itself.

| keys | what happens |
|---|---|
| Alt+Tab | choose a window from the list, with Shift backwards |
| Alt+F4, or Star+W | close the window; asked a second time after a second, it is taken from the program |
| Star+left, right | half of the screen |
| Star+up, down | the whole screen, and back |
| Star+plus, minus, 0 | everything larger, smaller, as at first |

Star is the key with the logo; Ctrl+Alt does the same. On a touchpad three fingers left or right change the window, up fills the screen and down undoes that.

A window moves at 60 frames a second on 1920x1080 under KVM (`tools/ci-panes.sh` measures it; drawing one frame took about 3.5 ms on a Ryzen 5 7530U). It has only been
seen in QEMU.

### Kernel log and power

`klog` is a 16 KiB ring fed by `serial::putc`. A write waits a moment for somebody who is reading the ring. If the lock never
becomes free, because its owner was interrupted or has fallen, the letters are left out of the ring, so printing can never hang
the kernel. Output the shell sends to the console bypasses it. `power::reboot` tries the ACPI FADT
reset register, the keyboard controller pulse, the PCI reset register at 0xCF9 and finally a triple fault.
`power::poweroff` takes the ACPI route first: `acpi::init` reads the PM1a/PM1b control blocks and the SMI command
port from the FADT and finds `Name (_S5_, Package () { SLP_TYPa, SLP_TYPb, ... })` in the DSDT (then the SSDTs) with a
small scan (`acpi_s5.hpp`, covered by `make test-acpi`) instead of an AML interpreter. Poweroff enables ACPI mode through
the SMI command port if SCI_EN is clear, then writes SLP_TYP and SLP_EN to PM1a (and PM1b). If that returns, and only
under a hypervisor (CPUID says so), it writes the QEMU, Bochs and VirtualBox power-off ports. Either way the shell
flushes the disk first.

### Nebula

Nebula is the namespace layer between the shell and storage. A path is `realm:/a/b`; realm names match
`[a-z][a-z0-9-]{0,15}` and a colon before the first slash marks one. Names are well-formed UTF-8 of at most 51 bytes
(Stellar's limit), with no control, C1, bidirectional-override, BOM or line-separator scalars, no `.` or `..`
component and no `/`. A path has at most 32 components and 512 bytes. `./a:b` names a file with a colon in a
relative path.

A `Realm` is an abstract class over opaque nodes: `root`, `find`, `info`, `list`, `read_all`, `write_all`,
`create_file`, `make_dir`, `remove` and `rename`, plus `writable`, `available` and a space report. Four are built in. `ram` keeps up to 2048 items and 96 MiB in kernel-heap blocks. `disk` forwards to
Stellar. `snap` exposes Stellar snapshots read-only as `snap:/<id>/...` by mapping the id to a snapshot scope.
`sys` renders each file on demand from live kernel state and is read-only; its files have no fixed size, so reads
accept a short or long answer and writers are refused.

Stellar writes whole files, so partial writes are layered on top. A session owns up to 16 generation-checked handles.
A writable handle reads the file into a heap buffer (at most 32 MiB); `write_at`, `append` and `resize` act on that
buffer, and `sync`, `close` or `close_session` write it back with one Stellar call. A read-only handle on the disk or
snap realm keeps no buffer: `stellar::read_range` reads just the requested blocks and verifies each one against its
CRC32, and a version token taken at open time makes a read fail with `Busy` once the file has been rewritten, instead
of mixing old and new bytes. Lens reopens the handle on that `Busy` and retries once. Partial writes stay whole-file
because Stellar extents are not shared or reference-counted between versions of a file. A registry of 64 slots keeps one
writer per file. Cross-realm `cp` and `mv` copy the file or tree and, for `mv`, remove the source afterwards;
trees deeper than 16 levels are refused. Nothing about Stellar's semantics changed; the only addition is
`stellar::snapshot_ids`, which lists live snapshot ids.

No global constructors run in the kernel, so every realm and registry is `constinit` and gets its non-zero defaults
at registration time. `nebula::selftest()` runs during the test boot; `tools/nebula_host_test.cpp` runs the whole layer
against the real Stellar code on an in-memory disk under ASan and UBSan.

### The Desk

The Desk is a program in ring 3 (`rust/desk`) with three faces: an explorer for the mouse, the keyboard face in a window, and the same on a
text screen without Cornea. All three stand on one mind, in C++, which was the kernel's Desk before and is now linked into the program
(`userland/desk`, `libdesk.a`). Its state is one object with a table of hooks (write to the screen, run a program, ask for a report, take a
moment, tell the time), so it runs unchanged in host tests.

| File in `userland/desk` | Job |
|---|---|
| `desk_sky.cpp` | gathers things and constellations from a Nebula realm, tells kinds apart, filters and sorts |
| `desk_mind.cpp` | turns a line into one `Intent` and into the sentence that explains it |
| `desk_deeds.cpp` | every change: a list of reversible steps, `gone`, moments |
| `desk_page.cpp` | the page viewer and editor |
| `desk_face.cpp` | draws a grid of cells and sends only the cells that changed |
| `desk.cpp` | keys, the trail of views, routines, programs |
| `far.cpp` | the disk, its past and the programs as Nebula realms made of system calls |
| `api.cpp`, `alone.cpp` | the way in from Rust, and the few things of the kernel that the mind expects |

| File in `rust/desk` | Job |
|---|---|
| `mind.rs` | the C++ side as one safe object |
| `outside.rs` | programs, errands, sound, moons and the line to whoever started the Desk |
| `window.rs` | mouse, keys, selection, dragging, menus, the time slider |
| `plan.rs`, `face.rs` | where everything is, and how it looks; both are plain calculations and tested on the build machine |
| `say.rs` | turns what the mouse did into words |
| `pics.rs` | reads pictures (`rust/picture`) in a second thread and keeps small ones |
| `plain.rs` | the text face |

**The mouse speaks.** The explorer changes nothing by itself. Dragging two things onto a constellation makes the line `1 3 into trip`, which goes
through the same mind as a typed one and is shown at the bottom. So there is one place where a deed is done and undone.
`tools/ci-explorer.sh` does the same job once by keyboard and once by mouse and compares the disks and the answers.

**On the text screen** `desk_loop.cpp` in the kernel starts the program with the disk and a line, and starts it again if it ends. After three quick ends
it opens Helm. What the program asks on its line is done before what it wrote afterwards is shown. Ctrl+\ asks the Desk to stop the program that it waits
for; if the Desk does not answer, the next one ends the Desk itself.

**Storage.** A constellation is a directory in the root of the disk, and a thing is a file. Being in several constellations
is several names for one star (`Realm::link`, `stellar::link`), and the Desk lists a star once. Loose things are files in the
root. Names that begin with a dot are hidden: `.gone` holds what was thrown away, by constellation, and `.desk` holds the
old contents that `undo` needs and the time of the last moment. No format changed: Helm and foreign programs see ordinary paths.

**One mind.** The sentence on the screen and the action come from the same `Intent`, made by the same call on the same line. The
line is read again at every key, so the words shown are always about what Enter would do.

**Deeds.** A change is a list of steps: link, unlink, move, make, unmake, swap. Each step has an exact inverse and none
overwrites anything. If a step fails, the earlier ones are taken back. Replaced content is first written to a file of its own and
then swapped, and a new page is written complete and then moved into place.

**Moments.** The time is written to `.desk/moment` just before the snapshot, and removed right after it, so every snapshot of the
Desk carries its own date and no other snapshot carries one. The Desk lists and thins only those; an epoch taken in Helm is never
touched.

**Programs that replace files.** Many editors write a new file and rename it over the old one, which would leave the other
constellations with the old content. After a program ends, the Desk compares the things that were shared before; if exactly one of
the names became a new star, the others are linked to it.

`tools/desk_host_test.cpp` presses keys on a real Stellar volume in memory and checks, after every key, that the bytes sent to the
terminal draw exactly the intended screen and that the font has every sign. It is built twice: against the kernel's file system directly, and through
`far.cpp` and a copy of the system calls (`tools/far_host.cpp`), as the program sees it. `tools/ci-desk.sh` does the same on a booted system: without a
disk, with one, after a restart, and with `vim`, `bash`, `less` and `sqlite3`.

### Moons

The kernel knows little about background helpers. `moons.cpp` is one Satellite that waits for a mounted disk, starts the
keeper (`ram:/apps/moons`, built from `rust/moons`) with the disk, the bundled programs and one channel, and starts it again
after a growing rest if it ends. The keeper sends a line for every change of phase; `moon_table.cpp` reads those lines and
the Desk draws from the table. `wake`, `rest` and `settle` go the other way. Before the computer restarts, `settle` lets the
keeper write its diaries. The keeper holds the only handles to its programs, so they end when it does. The rules themselves
are in [MOONS.md](MOONS.md).

### Sound

`hda.cpp` drives an Intel HD Audio chip and does nothing but move a ring of samples (32 KiB, an interrupt every 512 frames).
Mixing, file formats and tunes are in ring 3, in Chorus (`rust/chorus`). `chorus.cpp` starts it with the same `Keeper` as the moons
(`keeper.cpp`: start, listen, start again after a growing rest). The kernel holds both ends of the line programs use, so
a program's handle stays good when Chorus is started again. It also holds the loudness, for the same reason. See
[SOUND.md](SOUND.md).

### Network

`netcard.cpp` gives ring 3 one stream of frames, whichever card is behind it (`virtio_net.cpp`, `intel_net.cpp`). A read or write
carries many frames at once, and the state of the cable arrives in the same stream. Everything above frames is in Comet
(`rust/comet`), which `comet.cpp` starts with the same `Keeper`. Comet reports who talks to whom; `comet_table.cpp` reads the
report for the Desk and Helm. Conversations are cords, two rings with a memory of how they ended. See [NETWORK.md](NETWORK.md).

### Serial output

`serial::console_write` sends the terminal's text in bursts of 14 bytes and lets interrupts in between them, because a full
screen takes many milliseconds. A line the kernel prints meanwhile waits in a small buffer (8 KiB) and follows the text, so neither
is cut in two. When the kernel stops for good, `cpu::hang` first sends what is still waiting.

### Helm

Helm is the line shell for repairs and tests. It runs in the Satellite that keeps the Desk when it is opened from there, or in one named `helm` with `face=line`. It is deliberately not a POSIX shell. The code is
split by topic: `helm_parse.hpp` (the grammar), `helm_core.cpp` (running a line, values, completion, colours),
`helm_fs.cpp`, `helm_text.cpp`, `helm_rows.cpp`, `helm_builtin.cpp`, `helm_show.cpp`, `helm_disk.cpp`, `helm_sys.cpp` (the words), `helm_words.cpp` (taught
words), `helm_undo.cpp`, `helm_calc.cpp`, `helm_tour.cpp` and `helm.cpp` (the line editor and the prompt).

The window called Shell is the same source, compiled a second time for ring 3 (`rust/helm`, `userland/helm`). `helm_ground.cpp` remakes the few things of the kernel it stands on out of system calls, and
`helm_around.cpp` has the words that start programs and ask about the machine; the tables of `orbit`, `suns` and `memory` come from the kernel by way of Halo. `helm_sys.cpp` and `helm_disk.cpp` stay
in the kernel alone. If the Shell falls, a window is gone; if Helm falls, it takes the kernel along, which is one reason to have both.

A line is parsed into stages separated by `|`, joined by `;`, `=>` (run the next only after success) and `!>` (only after
failure), with single and double quotes, backslash escapes, `@name`, `@{name}`, `@status`, `@here` and blocks in braces.
`<`, `>`, `&` and `$` mean nothing. The parser reports a typed error with the column. Values are never word split. A glob
(`*`, `?`) expands only in the last path component and an empty match is an error. A brace opens a block only where a word
may start, so a brace inside a word stays text.

Options are named. After the command's name is known, an unquoted word of lowercase letters ending in a colon is taken
as a key when the command lists it in `Command::keys`, and the next word is its value (`list depth: 3`). The same word
is a realm path when it names a realm (`go sys:`); otherwise it is an error that lists the command's real options.

Data between stages is typed. A stage hands the next either bytes or a `rows::Table`: columns of kind Text, Int, Size,
Time or Flag, a cell pool and a row array, capped at 8 MiB. Row words receive rows, converting text piped in to one row per
line; `count` receives whichever arrives; every other command receives rows flattened to their body column (or an aligned
text table). Comparison is by kind, and empty cells (a directory's size) sort last in either direction and never match.
The last table shown on the terminal is kept, which is what `that`, `@1` and `@{1.size}` read.

A block is kept as text and run by the same code as a typed line, with its own frame of names (`@it`, the columns of the
row, the parameters of a taught word). Blocks, scripts and taught words may nest six deep. Helm has the 32 KiB stack of any
Satellite; with every level in use, a tree copy and a program running at the bottom, 9.4 KiB of it stayed untouched.
Taught words are a text file on the disk, `disk:/helm/words`.

`undo` keeps a journal in memory of what the file words are about to change. A step names a path and either the old
version, a rename to take back, or something to remove. On `disk:` an old version is moved aside in the volume and costs no
copy; on `ram:` it is copied, up to 4 MiB for each step. All steps of one typed line form one group and are taken back
together, newest first. A file that was changed since by something else is left alone and `undo` says so; `force: yes`
overrides that.

A pipe runs its stages one after another, so no stage needs a second thread. Commands poll `Shell::poll()` inside
their loops for Ctrl+C. `copy` and `move` refuse to replace anything without `replace: yes` and never merge directories.

The line editor works in code points and display cells: UTF-8 is validated on input, wide characters take two cells,
combining marks take none, and the line scrolls horizontally rather than wrapping. `helm_view.hpp` compares the line with
the one on the screen and sends only what differs, so a key costs a few bytes on a serial line. The host test draws 6,000
random edits both ways and compares the terminals cell by cell. History keeps the last 64 lines.

### Programs on the terminal

A program started at the prompt gets the terminal. Its input is a pipe the launcher fills with the bytes a terminal would
send for each key, its output goes to Cornea and the serial line, and the start message says that both are a terminal and
how large it is. The line rules (echo, Backspace, Ctrl+C, end of input) are not in the kernel: the Linux host and the
Windows host both run them from `ttyline.hpp`, in the program's own process. Cornea understands what full-screen programs
use: the alternate screen, scroll regions, insert and delete, colours, cursor reports and application keys. When the
program ends the shell leaves the alternate screen, resets the terminal and takes back the keys nobody read. Ctrl+C is
passed on and, if a program has not taken it after a while, the program is stopped; Ctrl+\ stops it at once.

### Programs of other systems

The kernel starts one kind of program, APX. Everything else runs inside a *host*, an APX program that loads the foreign file into
its own address space and answers its calls with Aphelion's handles. Whoever starts a program looks at the first bytes of the file
and picks the host:

| The file | Host | Where its calls arrive | Described in |
|---|---|---|---|
| PE (`MZ`), 64-bit or 32-bit | `pehost`, `pehost32` | in the functions its import table was pointed at | [WINDOWS.md](WINDOWS.md) |
| ELF or a `#!` script | `elfhost` | in the [trap host](RING3.md#trap-host): the kernel hands every foreign `syscall` back to the process | [LINUX.md](LINUX.md) |
| Mach-O | `elfhost`, which carries the macOS runtime `machhost` | in the runtime's own system library, which makes Linux calls | [MACOS.md](MACOS.md) |

A host is no safer than the program inside it: both share memory and handles. What a program can reach is decided by the handles it
was given, as for a native one. The hosts for Windows and macOS programs ask Cornea for windows with the same words as native
programs, so these windows need nothing special in Cornea or Halo.

### Reading files fast

A Stellar file block is 4 KiB and carries a checksum. `blockcache.hpp` keeps blocks that were read and verified, four ways
per set, in at most one sixteenth of the memory. The key is the file, its version, the block number and the block's
checksum, so a rewritten file can never show an old block, even when it is rewritten twice within the same millisecond.
A read that misses loads up to 16 blocks ahead; an error in a block nobody asked for yet is not reported. The drivers send
eight sectors in a request instead of one, and CRC-32 uses eight tables (`crc32.hpp`). Starting a dynamic Linux program
fell from about 200 ms to about 5 ms under KVM.

### Processor time

Every thread has a meter with two counters, time in ring 3 and time in the kernel, and shares a second one with its
process. The scheduler charges them from the time-stamp counter at each switch, at the way into and out of a system call
and at the timer. `process_usage` (call 45) returns them, and the Linux host builds `getrusage`, `times`, `wait4` and the
processor-time clocks on it.

`tools/helm_host_test.cpp` drives the parser, the shell and the real Nebula and Stellar code on a memory disk.
`tools/ci-shell.sh` boots the shell three times under QEMU (no disk, a blank virtio disk, and the same disk again
after a restart) and types through both the serial port and the emulated PS/2 keyboard.

Every script in `tools` that boots Aphelion takes `ACCEL=tcg` (the default, an emulated CPU) or
`ACCEL=kvm` (the host CPU). Both are needed: the emulated CPU follows Intel where AMD differs. `HPET=off` removes
the HPET from a `ci-boot.sh` machine.

`tools/ci-real.sh <directory>` types commands into a booted Aphelion that run the unmodified `ninja.exe` and
Microsoft's `msvcp140.dll`, including a real build. `tools/real-binaries.sh <directory>` downloads them first and
runs them in the Linux harness. `tools/ci-nethack.sh <directory>` plays the official Windows build of NetHack in
both of its displays, from the line shell and from the Desk, reading the screen as a player would (`tools/glass.py`, which `ci-desk.sh` uses too);
`tools/get-nethack.sh <directory>` downloads it. These are third-party files, are never committed, and are not part
of CI.

`tools/ci-linux.sh` and `tools/ci-macos.sh` run Linux and macOS programs on Aphelion and on the build machine and
compare output and exit status. `tools/ci-halo.sh` opens Windows and macOS programs with windows on the desktop.

Helm's `usb` lists the xHCI controllers and the tree of devices, and with `storage=usb` the drives with the verdict
for each. `storage` shows the USB window and the filesystem state. `storage init erase <MiB>` formats the
window only after the size is typed back, and `kindle erase` refuses in this mode so the stick cannot be formatted
without that confirmation.

### Hardware and interrupts

x2APIC with xAPIC fallback. ACPI/MADT parsing for CPUs, IOAPIC and Interrupt Source
Overrides. The PS/2 keyboard on IRQ1 is resolved to its real GSI and polarity/trigger flags;
the decoder in the Input section turns scancodes into key events. The FADT's IAPC boot flags and reset register
are logged at boot (`[acpi] FADT ...`), including whether the firmware declares an 8042 present. Vectors:
0x20 APIC timer, 0x21 keyboard, 0x22 virtio-blk, 0x23 AHCI, 0x24 NVMe, 0x25 serial, 0x26 sound, 0x27 USB, 0x28 network, 0x29 screen, 0x30 TLB shootdown,
0x31 reschedule.

---
