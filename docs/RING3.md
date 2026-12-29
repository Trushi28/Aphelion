# Ring 3 foundation (series R)

This series lets the kernel run unprivileged code in its own address space, enter the kernel through `syscall`, survive a misbehaving program, and clean up after it. It is the base for the Cornea userland renderer and for the APX, ELF and PE/NT executors.

## What was added

| Piece | Where |
|---|---|
| `syscall` entry and exit, `user_enter` | `kernel/src/arch/x86_64/syscall.asm` |
| `swapgs` on every ring-3 interrupt entry and exit, paranoid entry for NMI, #DF and #MC | `kernel/src/arch/x86_64/isr.asm` |
| Per-core `CoreLocal` (user rsp scratch, kernel rsp) reachable through GS | `gdt.hpp`, `gdt.cpp` |
| MSR setup per core (EFER.SCE, STAR, LSTAR, FMASK, GS bases) | `userland::init_core` |
| Process table, address-space build, thread launch, teardown, kill, reaping | `kernel/src/userland/process.cpp` (shared types and declarations in `internal.hpp`) |
| Starting a process from an APX file, the start-up message | `kernel/src/userland/spawn.cpp` |
| Syscall table, `syscall_dispatch`, per-core MSR setup | `kernel/src/userland/syscall.cpp` |
| Syscall handlers by area: base and clock, threads and futex, handles and channels, memory, files and processes | `sys_base.cpp`, `sys_thread.cpp`, `sys_handle.cpp`, `sys_vm.cpp`, `sys_file.cpp` (all in `kernel/src/userland/`) |
| Native syscall ABI constants | `kernel/include/cosmos/userabi.hpp` |
| Safe user memory copy | `kernel/include/cosmos/usercopy.hpp` |
| User-fault hook (terminate the process instead of panicking) | `idt::set_user_fault_handler` |
| Per-thread user GS and FS bases: saved and restored on every context switch | `usergs.hpp`, `orbital.cpp` (`arrive`) |
| `lfence` after the conditional `swapgs`, and the byte-level check that it stays there | `isr.asm`, `entrycheck.hpp`, `userland_selftest.cpp` |
| Policy for NMI, #DF and #MC from ring 3, frame quarantine | `ringabort.hpp`, `fault.cpp`, `idt.cpp` |
| `IST_MCE` stack, `CR4.MCE` | `gdt.cpp`, `percore.cpp` |
| Threads in a process, group exit and external kill | `procgroup.hpp`, `slotpub.hpp`, `process.cpp`, `sys_thread.cpp`, `idt.cpp` (return-to-user hook) |
| Per-process handle table, channels that carry handles, handle syscalls | `lens_channel.hpp`, `lens_channel.cpp`, `lens.cpp` (`detach`, `attach`), `lens_stream.cpp` (`acquire`, `await_streams`), `handleabi.hpp`, `sys_handle.cpp` |
| Memory objects, per-process region table, `vm_map`, `vm_unmap`, `vm_protect` | `memobj.hpp`, `memobj.cpp`, `vmregion.hpp`, `sys_vm.cpp` |
| Page tables freed when a user range is unmapped | `vmm.cpp` (`reclaim_tables`) |
| Ring-3 test programs (including x87, SSE and AVX state checks) and orchestrator | `blobs.asm`, `userland_selftest.cpp` |
| Host tests for copy, ABI and GS-switch rules | `tools/userland_host_test.cpp` (`make test-userland`) |

## Invariants

- In ring 0, outside the first and last instructions of an entry stub, `GS_BASE` is this core's `CoreLocal` and `KERNEL_GS_BASE` is the running thread's user GS base. `orbital::arrive` saves it into the outgoing Satellite and loads the incoming one's on every switch that involves a thread with an address space, and loads 0 when a kernel thread runs. A new thread starts at 0. The FS base (`MSR_FS_BASE`) follows the same rule. `swapgs` does not touch it and the kernel never uses FS, so it needs no entry-stub handling, only the same save and restore on a switch.
- A user GS base must be below the canonical hole. The paranoid entry tells a kernel GS from a user GS by the sign of `GS_BASE`, so a user base in the kernel half would be mistaken for the kernel's.
- In ring 3 the two are swapped.
- Interrupts entering from ring 3 swap on entry and on exit. The decision is the saved CS, so it cannot disagree with the hardware.
- NMI, #DF and #MC can land inside the window between `syscall` and `swapgs`. They read `GS_BASE`, swap only when it is a user value, and swap back on exit.
- `syscall` runs with IF, TF, DF, AC, NT and IOPL cleared (`SFMASK`). Clearing AC matters because a user-set AC would turn SMAP off for the kernel.
- The kernel never dereferences a user virtual address. `usercopy` translates each page through the process page tables and reads or writes through the direct map, so SMAP never needs to be lifted and a bad pointer cannot fault in ring 0.
- `sysret` is used only when the return RIP is below the canonical hole. Otherwise the process is terminated, because `sysret` with a non-canonical RCX faults in ring 0 on Intel.
- The `sysret` base in `STAR` is `0x13`, with the privilege bits already set. Intel forces them on the stack selector, AMD does not, so with `0x10` ring 3 ran with SS `0x18` on AMD and the next interrupt could not return to it. `userabi.hpp` checks both selectors at compile time.
- The flags `sysret` restores come from user-controlled R11 and are masked with `SYSRET_KEEP` (`0xCD5`): carry, parity, auxiliary carry, zero, sign, direction and overflow are kept, and IF is always set. Direction and overflow are the process's own state, so keeping them costs nothing; trap, nested task, I/O privilege level and the rest are cleared.
- Both interrupt entry stubs execute `lfence` after the conditional `swapgs` join point, so a mispredicted branch cannot run kernel code on a user GS base (the speculative-`swapgs` class). `syscall_entry` swaps unconditionally and needs no fence. The self-test reads the emitted bytes of `isr_common` and `isr_paranoid` and fails if an `lfence` does not follow the first `swapgs` within a few bytes, so removing the fence breaks the boot test.
- The kernel stack for `syscall` comes from `CoreLocal.kernel_rsp`, which `gdt::set_kernel_stack` updates together with `TSS.rsp0` on every context switch.

## Native syscall ABI

Number in `rax`, arguments in `rdi, rsi, rdx, r10, r8, r9`, result in `rax`. Everything except `rax`, `rcx` and `r11` is preserved. Errors are small negative numbers. This is the one table of all 51 calls, numbers 0 to 50; the sections below explain them.

| Nr | Name | Arguments | Result |
|---|---|---|---|
| 0 | exit | status | does not return |
| 1 | yield | none | 0 |
| 2 | gettid | none | thread id |
| 3 | debug_write | pointer, length (at most 512) | bytes written, or an error |
| 4 | set_gs_base | base, below `0x0000800000000000` | 0, or -3 for a base in or above the canonical hole |
| 5 | get_gs_base | none | the calling thread's GS base |
| 6 | set_fs_base | base, below `0x0000800000000000` | 0, or -3 for a base in or above the canonical hole |
| 7 | get_fs_base | none | the calling thread's FS base |
| 8 | thread_create | entry, stack top, argument (arrives in `rdi`) | the new thread's id, -3 for an entry or stack that is zero or at or above `0x0000800000000000`, -4 at the limits |
| 9 | thread_exit | status | does not return |
| 10 | thread_join | thread id | the joined thread's exit status, or -3 for an unknown id, the caller itself or an id above 32 bits |
| 11 | handle_close | handle | 0, or -8 for a bad or stale handle |
| 12 | handle_info | handle | `(subtype << 24) | (kind << 16) | rights`, kind 3 being a stream, subtype 1 a channel end, 2 a memory object and 5 the end of a cord (0 for files), or -8 |
| 13 | handle_narrow | handle, rights mask, pointer to a u64 | 0, the new handle is stored through the pointer; its rights are the old ones ANDed with the mask |
| 14 | channel_create | pointer to two u64 | 0, the two ends are stored through the pointer |
| 15 | channel_send | channel, bytes, length (at most 256), handles, count (at most 16) | 0, or an error |
| 16 | channel_recv | channel, buffer, capacity, handle array, handle capacity, flags (bit 0 blocks) | `(handles << 32) | bytes`, or an error |
| 17 | handle_wait | pointer to entries `{handle u64, want u32, got u32}`, count (1 to 128), timeout in ms (all ones waits forever) | how many entries are ready, with `got` filled in, or an error |
| 18 | vmo_create | pages (1 to 16384), flags (must be 0), pointer to a u64 | 0, the handle is stored through the pointer, with rights read, write, execute and delegate. -3 for zero pages or non-zero flags, -9 above 16384 pages, -4 when the system-wide budget or the handle table is full |
| 19 | vm_map | memory object handle, address (0 chooses), offset in pages, pages, protection | the address mapped, or an error. Protection is 0 no access, 1 read, 3 read-write or 5 read-execute |
| 20 | vm_unmap | address, pages | 0, or -13 if any page of the range is not mapped (nothing is changed) |
| 21 | vm_protect | address, pages, protection | 0, or -13 if any page of the range is not mapped, -7 if the new protection is beyond what the mapping may have (nothing is changed) |
| 22 | vmo_size | memory object handle | the size in pages, or -3 for a handle that is not a memory object |
| 23 | file_open | dir, path, path_len, rights, out | 0, handle in `*out` |
| 24 | file_read | handle, offset, buf, len | bytes read, 0 at end of file or when a pipe's writer is gone. On a pipe an offset with bit 63 set looks ahead: it returns the bytes after the first `offset & ~bit 63` waiting ones and takes none |
| 25 | file_write | handle, offset, buf, len | bytes written. An offset of all ones writes at the end of the file, wherever that is when the call runs; it needs only Append, any other offset needs Write. A length of 0 changes nothing but makes the caller the writer of the file, or reports -18 if another handle already is |
| 26 | file_stat | handle, out | 0, 32-byte record: size, mtime_ms, kind (0 file, 1 directory, 2 stream), links, flags. For the reading end of a pipe and for a cord, size is the number of bytes waiting; for any other stream it is 0. Flags of a cord: 4, the other end has finished; 8, the cord is broken |
| 27 | file_create | dir, path, path_len, rights, flags, out | 0; flag 1 makes a directory and `out` is not written |
| 28 | dir_entry | dir, index, out | 0 and a 280-byte record (size, time, kind, length of the name, 248 bytes for the name, identity), or 1 when `index` is past the end |
| 29 | pipe_create | capacity, out[2] | 0, read end then write end |
| 30 | process_create | file, arg handle or 0, out, flags (0) | 0, process handle in `*out` |
| 31 | process_status | process handle, out | 0 and the status as a 64-bit value, or -5 while it runs |
| 32 | process_kill | process handle | 0, or -6 if it is already ending |
| 33 | clock | out | 0 and a 32-byte record: uptime_ms, wall_ms (0 unless the wall clock is trusted; both come from one reading, so their difference changes only when the clock is set, and with `clock_ns` it gives the exact time), tsc_khz, flags (1 wall valid, 2 TSC usable, bits 8 to 15 the number of running cores) |
| 34 | futex_wait | address, expected, timeout in ms or all ones for none | 0 when woken, -5 at once when the word no longer holds `expected`, -10 on timeout, -3 for an address that is null, not 4-byte aligned or not in user space |
| 35 | futex_wake | address, count | 0, the number woken is not reported (the kernel returned the number until 2026-11-20, which the table did not say; nothing used it) |
| 36 | file_unlink | dir, path, path_len, flags | 0; flag 1 means the target must be a directory, flag 0 that it must be a file, and a mismatch is -16; -17 for a directory that is not empty, -18 for a node in use, -15 not found. Needs the Unlink right on `dir` |
| 37 | file_rename | dir, from, from_len, to, to_len, flags | 0; both paths are relative to `dir` and may be in different directories of the same realm; flag 1 replaces an existing target, otherwise an existing target is -12. Flag 2 refuses a file that is being written with -18; without it the file moves and its writer goes on under the new name. A target that is being written is always -18. Needs the Rename right on `dir`, and Unlink as well when replacing |
| 38 | file_resize | handle, size | 0; the handle needs Write |
| 39 | dir_list | dir, out | the number of entries; a listing handle in `*out` that holds the entries as they were. `dir_entry` reads any of them at once, where on a directory it walks from the start each time. Needs the Enumerate right on `dir` |
| 40 | clock_ns | | nanoseconds since boot, never backwards. From the TSC when it is invariant, measured and agreed between cores, otherwise from the HPET or the ACPI PM timer, which all cores share, and from the 10 ms timer tick only when a machine has neither |
| 41 | trap_host | entry, code base, code bytes, wants | 0; wants bit 0 delivers faults to `entry`, bit 1 sends it every `syscall` issued outside the code range, bit 2 interrupts a thread that has run outside that range for 20 ms (record kind 3), 0 removes the host. -3 for an entry outside the range, an unknown bit, or a caller outside the range it asks to exempt |
| 42 | trap_thread | record address, stack top | 0; where this thread's trap record is written and the stack the host runs on, both 16-byte aligned. Two zeros remove them |
| 43 | trap_return | record address | does not return; every register is loaded from the record. -2 for an unreadable record, -3 for a `rip` of zero or at or above the user limit |
| 44 | file_set_time | handle, mtime_ms | 0; sets the modification time of a file or directory, all ones for now. A time past the year 9999 is -3. On a file being written it is kept with the unwritten data, a later write replaces it, and it is stored when the data is. The handle needs Write |
| 45 | process_usage | process handle or 0, out | 0 and four 64-bit counts of nanoseconds: user and kernel time of the process, then user and kernel time of the calling thread. 0 asks about the caller; for another process the thread counts are 0 and the handle needs Read. Charged from the TSC at every system call, thread switch and timer tick, so it is measured and not sampled; interrupts and faults taken in user mode count as user time. -1 when the TSC rate is unknown |
| 46 | cord_create | capacity (1 to 65536) of each direction, flags, out[2] | 0, the two ends, each with read, write, append and delegate. Flag 1 (*whole*) makes a write go in completely or not at all (-5), and refuses one above half the capacity (-9). Flag 2 (*polite*) counts dropping the first end as having finished, unless it left something unread or the cord is broken already; flag 4 does so for the second; without it, dropping an end that did not finish breaks the cord, so a program that dies in the middle does not look like one that was done |
| 47 | cord_finish | cord end, how | 0. How 0: this end has said everything, the other reads what is left and then 0. How 1: the cord is broken, both ends get -6 once what was sent has been read. Needs Write; -3 for anything that is not a cord |
| 48 | file_link | dir, from, from_len, to, to_len | 0; the file `from` can be found under the name `to` as well, and stays one file. Both paths are relative to `dir`. A name that is taken is -12, a folder -16, a realm where a file has one name only (memory) -3. Needs the Create right on `dir` |
| 49 | file_identity | handle, out | 0 and two 64-bit numbers. Two handles with the same pair are the same file or folder, whatever its names are. `dir_entry` tells the first number too |
| 50 | moment | disk, what, id, out | 0. What 0 keeps the whole disk as it is now and stores the number of that moment, 1 forgets the moment `id` (-15 if there is none), 2 stores a handle to a folder that can only be read and holds one folder for each moment, named by its number. `disk` must be the root of the disk with the Freeze right, which only the shell and the Desk get |

The GS and FS bases are per thread and independent of each other. A new thread reads 0 for both. A base need not point at mapped memory; an access through `gs:` or `fs:` to an unmapped address faults like any other. A Linux ELF executor uses FS for thread-local storage and a Windows PE host uses GS for the TEB, so both are native.

Errors: -1 no such call, -2 bad pointer, -3 bad argument, -4 limit, -5 would block, -6 peer closed, -7 right missing or protection refused, -8 bad or stale handle, -9 message or buffer too big, -10 timed out, -11 cancelled, -12 address range already mapped, -13 address range not mapped, -14 an image that fails validation, -15 not found, -16 wrong kind of object, -17 directory not empty, -18 node busy, -19 no space left. A call number of 51 or more returns -1.

## Handles and channels (H1)

Every process owns a handle table: the Lens `Domain` of 128 slots, protected by a mutex because the threads of a process share it. A handle is a 64-bit value holding a slot index and a generation, so a closed handle never names a later object that reuses its slot. Each handle carries a rights mask, and rights can only shrink (`handle_narrow`, or the rights given when one is moved). The table is closed completely when the last thread of the process leaves, which is what makes a dying process visible to the peers of its channels at once and not when the parent gets around to reaping it.

A channel is a pair of ends. Each end can read, write and be delegated. A message is up to 256 bytes and up to 16 handles, and each end holds up to 16 messages waiting. Sending a handle moves it: it leaves the sender's table when the message is accepted and appears in the receiver's table, with the same rights, when the message is received. Nothing is copied and nothing can be sent twice. A handle can only be sent if it carries the Delegate right. A channel end cannot be sent over its own channel (that would let a queue hold the only reference to itself).

What is guaranteed:
- A send either moves every handle or none. Bad, stale, repeated or non-delegable handles refuse the whole send and every handle stays where it was with its old value.
- A receive either delivers the bytes and every handle or leaves the message queued. A buffer that is too small (-9), a table without room for the handles (-4) and a bad pointer (-2) all leave the message in the queue. The destination buffers are probed for writability before anything is consumed; this is sound because every kernel copy into or out of user memory holds the process's address-space lock, which `vm_map`, `vm_unmap` and `vm_protect` also hold.
- A message that was queued when its sender closed is still delivered. When the last reference to an end goes away, the messages waiting for that end are discarded and the handles inside them are released, so their peers see the hang-up. Ends waiting inside those messages are released from a list, not by recursion, so the depth of nesting does not cost kernel stack.
- A receiver blocked in `channel_recv` or `handle_wait` is woken by `kill` and by a fatal fault in a sibling thread. The stream is pinned while a thread waits, so another thread closing the handle cannot free it underneath the waiter.

The kernel uses the same objects. `lens::Table` pairs a domain with its lock, `lens::channel::create/send/receive` take a table, and `userland::launch_with(name, image, table, handle)` moves one handle out of a kernel table into the new process and passes its value to the first thread in `rdi`. The handle is consumed even if the launch then fails.

Limits: a message carries 16 handles at most, so a service that has to hand over more must send several messages. There is no flow control beyond the 16-message queue. Cycles longer than one channel (end A of channel 1 queued on channel 2 whose only other end is queued on channel 1) leak, as they do in other capability kernels; the direct case is refused. At most 1024 channels exist in the whole system (`MAX_CHANNELS`) and `channel_create` returns -4 beyond that. The limit is shared, so a program that leaks cycles on purpose can use it up for every other program; there is no per-process quota yet. Memory objects (H2) and files, pipes and processes (H3) are handles too, see below.

## Threads, group exit and kill

A process is a group of threads that share one address space. Process creation starts one thread at the image entry. `thread_create` starts another at an entry point with the stack pointer the caller supplies and one argument in `rdi`, with every other register zero and FS and GS bases zero. The stack must already be mapped. It can be in the data pages or in memory mapped with `vm_map`; a thread whose stack pointer points at unmapped memory faults at its first push and the process dies.

Limits: 40 threads alive at once (32 for a program and room for the threads a host program keeps for itself) and 64 slots. A finished thread keeps its slot until it has been joined, so its status can still be read; once it is joined, no other thread is still inside `thread_join` on it and the scheduler has given its stack back, the slot is used again when the others have run out. A program that joins its threads can create any number of them, one that never joins stops at 63. Both limits report -4. The kernel's thread pool is shared, so `thread_create` also reports -4 when the pool is empty.

`thread_create` enters the function with the stack pointer exactly as given, as if a call had just pushed a return address, so a caller that wants the System V alignment (the stack pointer is 8 modulo 16 at entry) passes a 16-byte aligned top minus 8. The function must not return; it ends with `thread_exit`.

A futex word is a 4-byte aligned address in user space. `futex_wait` sleeps only if the word still holds `expected`, so a wake that happens between the caller's check and the call is not lost. The wait queue is one per process, not one per address: `futex_wake` wakes every sleeper of the process and each of them re-checks its own word, so wakeups are spurious by design and a program must always loop on its own condition. The count argument is accepted and ignored except that 0 wakes nobody. A sleeper is also woken by a kill and by a fatal fault in a sibling thread. Where the processor's counter can be trusted, a timeout ends on time; everywhere else it is rounded up to the next 10 ms tick (see [Clock](ARCHITECTURE.md#clock)).

- `exit` ends the whole process. Every other thread is stopped.
- `thread_exit` ends the calling thread. When the last thread leaves, the process status is the status the last leaver passed, unless an `exit`, a fault or a kill came first, in which case that status wins.
- A fault in any thread (page fault, #GP, #UD, double fault, machine check) ends the whole process with the fault status.
- `thread_join` blocks until the named thread has finished and returns its status. When it returns, the joined thread has also left the group, so a thread that joins another and then calls `thread_exit` is always the later leaver and its status is the one the process keeps if it is the last. The kernel waits for the joined thread's task to exit, bounded at 5 seconds, after it sees the thread's done flag. Joining a finished thread again returns the same status. A join that is waiting when the process is being killed is woken and the thread dies.
- `userland::kill(process)` is the external kill. It returns false if the process has already finished or is already being killed. The process status is `-512` (`STATUS_KILLED`).

How a kill reaches a thread. The group word (`procgroup.hpp`, one atomic 64-bit value holding the live count, a dying bit and the status) is checked in three places: before a new thread first enters ring 3, on the way out of every syscall, and after every interrupt that arrived from ring 3 (the interrupt-exit hook in `isr_dispatch`). A thread in a ring-3 loop with no syscalls therefore dies at its next interrupt. A thread that is queued dies when it is next scheduled. `kill` sends an interrupt to every other core the address space is loaded on, so a running thread does not wait for the timer. A thread that is ready but not running still waits for a core. Over 244 kills of a process with three spinning threads (4 cores, KVM, busy machine) the median fell from 9.3 ms to 6.8 ms and the 90th percentile from 16.2 ms to 11.2 ms; the worst cases, 76 ms without and 104 ms with, did not improve. A thread that is blocked in the kernel is woken if it is in `thread_join` or `futex_wait`.

Setting the dying bit and publishing the status is one compare-and-swap, so a kill racing a thread's own `exit` or fault has exactly one winner, and a kill that arrives after the last thread left is refused.

A process killed by an exception exits with status `-256 - vector`, so a page fault is -270 and a general protection fault is -269.

## Fatal exceptions that arrive while a process is in ring 3

| Vector | What happens | Why |
|---|---|---|
| NMI (2) | Logged if the platform SERR or IOCHK latch is set (and cleared), then the process resumes | An NMI is a platform event, not something the process did. Killing it would let one core's hardware report end an innocent program |
| #DF (8) | The process is terminated with status `-264` | A double fault from ring 3 means exception delivery itself failed. The kernel stack in the TSS is valid, so the core can carry on |
| #MC (18) | Terminated with status `-274` only when every valid bank agrees the damage is confined to frames the process owns; otherwise the kernel panics | See below |

The same three vectors from ring 0 still panic, as before.

`#MC` has its own IST stack (`IST_MCE`, with a guard page) and `CR4.MCE` is now set on every core that reports MCE and MCA support. Without the IST stack a machine check landing between `syscall` and the stack switch would push its frame on the user's stack. Without `CR4.MCE` the CPU shuts down on a machine check instead of raising the exception.

A machine check kills the process only if all of these hold, using only status bits that mean the same thing on Intel and AMD: it came from ring 3, `MCG_STATUS.MCIP` and `EIPV` are set, no valid bank has `PCC` (processor context corrupt), every uncorrectable bank has no overflow, has a valid address, and that address (masked to the CPU's physical width, which also drops the LSB field AMD keeps in the top bits) is a frame the process owns. Anything else panics. The frames named are quarantined: teardown does not return them to the allocator, so the next process cannot be handed bad memory. The bank status registers and `MCG_STATUS.MCIP` are cleared before the process is terminated, because a set `MCIP` turns the next machine check into a shutdown.

Page-table frames and kernel memory are not in the process's frame list, so an error there panics.

## User address space

Code at `0x400000` (read and execute), optional data at `0x800000` (read, write, no execute), a 32 KiB stack ending at `0x7FFFFFF00000` with an unmapped page below it. These are built at launch and cannot be unmapped or changed from ring 3. W^X is enforced by `constellation::space_map`.

An APX image whose header has flag 1 is a *high* image: its code is at `0x7F8000000000` and its data follows at the usual distance. The PE host and the ELF host are high images, because the programs they load are linked for the addresses a normal image uses. A process started from a high image may also map addresses from `0x10000` up to the window. Every other process is refused those addresses, so a null pointer with a small offset still faults, and nothing below `0x10000` can be mapped by anyone. An address the kernel chooses is always in the window.

Flag 2 is a *narrow* image: a 32-bit program at `0x7A000000`. It may map addresses from `0x10000` up to there, and those the kernel chooses begin at `0x60000000`. Only the 32-bit Windows host is one. It makes native calls through a few 64-bit instructions of its own (`userland/pehost/gate32.asm`).

## Memory objects and mappings (H2)

A memory object is a fixed number of zeroed physical pages (up to 16384, 64 MiB) allocated when it is created, with a reference count. It is a Lens stream, so it lives in the handle table, moves over channels and narrows like any other handle. Rights: Read allows mapping, Write allows writable mappings, Execute allows executable mappings, Delegate allows sending the handle. A handle without Read cannot be mapped. `handle_narrow` can hand out a read-only view of the same pages.

Mappings live in the window `0x100000000000` to `0x7F0000000000`. Address 0 asks the kernel to choose (first fit from the bottom of the window); a non-zero address is exact, must be page aligned and inside the window, and is refused with -12 if any page of it is mapped, so a loader that wants a preferred base can try it and fall back to relocating. A process can have 512 mappings and 32768 mapped pages (128 MiB) at once; beyond that `vm_map` reports -4. Partial `vm_unmap` and `vm_protect` split a mapping, and `vm_protect` merges neighbours that become identical again, so toggling the protection of part of a mapping and restoring it does not use up the limit.

Protection is checked per mapping. No access (0), read (1), read-write (3) and read-execute (5) are accepted; write plus execute (7) is refused with -7, and so is anything the handle's rights do not cover. A page mapped read-write can be flipped to read-execute with `vm_protect` once code has been written to it (a JIT or loader pattern) and back. Executing a read-write page, or writing to a read-execute page, faults. `vm_protect` can never exceed the rights of the handle the mapping was made from, even if the handle is closed afterwards.

A mapping holds its own reference to the object, so closing every handle does not unmap anything, and the pages are freed when the last mapping in any process and the last handle are gone. Process exit releases all of a process's mappings. A process that is killed while its only reference to 16 pages is a mapping gives them back (the `vmspin` test checks this against `memobj::live_pages()`).

How it is made safe with several threads and cores. Each process has one address-space mutex. `vm_map`, `vm_unmap` and `vm_protect` take it, and so does every kernel copy to or from user memory, so a copy never sees a page vanish between its probe and its write, and a freed frame is never written through the direct map. `vm_unmap` removes the page-table entries and shoots down every core that has the space loaded before it drops its references, so a frame cannot be freed while another core can still reach it through a cached translation (`vmshoot` checks this: a second thread touches a page, the first unmaps it, and the second must then fault). The lock order is handle table, then address space. Empty page tables are returned when a range is unmapped, so mapping and unmapping at scattered fixed addresses does not use up memory.

Limits and things that are deliberately not done:
- W^X is a property of each mapping, not of the memory. A memory object with both a Write handle and an Execute handle can be mapped writable through one and executable through the other. Hand out handles narrowed to what each party needs; a loader that wants the stronger rule should keep the Write handle for itself and give out Execute-only ones after it has finished writing.
- Memory is allocated when the object is created, not on first touch, and the kernel maps nothing on demand: touching a page that is not mapped kills the process, unless it has a trap host. The budget over all memory objects is three quarters of the memory the machine has. One process can use all of it.
- There is no way to map less than a page or to share a mapping copy-on-write.
- A machine check in a memory-object frame kills the process and quarantines the frame only when the address-space mutex is free at that instant; if another thread of the same process is inside `vm_map` or `vm_unmap` the frame is not recognised and the kernel panics, as it does for any frame it cannot attribute.
- A thread stack in mapped memory has no guard page unless the program leaves a gap itself.

## Files, pipes and processes from files (H3)

A file or directory handle is a Lens like any other, so a process can only reach what it was handed. `file_open` and `file_create` take a directory handle and a relative path; the result can never be wider than the directory handle (rights are checked as a subset), `..`, absolute paths and a realm prefix are refused with -3, and a handle given to a process is the root of everything it can name. The new syscalls, 23 to 32:

The table of these calls, and of `dir_list` (39), is in [Native syscall ABI](#native-syscall-abi).

New error codes: -14 for an image that fails validation, -15 not found, -16 wrong kind of object (a directory where a file is needed or the reverse), and since W5d.3 -17 for a directory that is not empty, -18 for a node that is busy and -19 for no space left. Everything else uses the codes from H1 and H2; -12 is "already exists" here too. A transfer moves at most 64 KiB per call and returns the count, so callers loop. Pipes never block: an empty read or a full write returns -5, and `handle_wait` is how a process sleeps until a pipe is readable or writable. A pipe's read end carries Read and the write end carries Write, so the direction cannot be reversed by a process that holds only one end. A closed write end gives readers end-of-file once the buffer is drained; a closed read end makes writes return -6.

**Duplicates share one open file.** `handle_narrow` on a file handle, and sending the duplicate to another process, give a second handle to the same open file: both may write, each sees at once what the other wrote, and appends from both never overlap. A file still has one writer in the sense that a separate `file_open` for writing is refused with -18 while any writing handle is open. The bytes are written back whenever a writing handle closes, and the file is free for the next writer when the last writing handle is gone, even if handles that only read remain.

`process_create` reads an APX v1 image from a file handle that has both Read and Execute, validates it completely (below), builds the address space and starts one thread. The only handle the new process gets is the argument handle, which is moved out of the caller (it needs the Delegate right), and it arrives in `rdi`; a channel end is the usual choice and everything else is negotiated over it. The caller gets a process handle (Read, Write, Delegate). `handle_wait` on it reports Readable and Hangup once the process has exited, `process_status` returns the exit status (a kill gives -512, a fault gives -256 minus the vector), and `process_kill` ends it. Closing the last handle to a process kills it, as in Zircon, so there is no fire-and-forget spawn; a parent that wants a child to outlive it must hand the process handle to someone else first. The child itself will do: `Launch::on_its_own` sends it a copy of its own handle, which goes when the child ends. Exited processes whose handles are gone are freed lazily by `sweep_detached()`, which `process_create` runs first, so the 48 process slots are not used up by finished children; the kernel self-test also calls it.

APX v1 is a 64-byte header followed by a code section and an optional initial-data section. Little-endian fields: magic `APX1`, version 1, header size 64, flags (1 for a high image, 2 for a narrow one; any other bit is refused), code offset, code size, entry offset into the code, data pages, data offset, data size, total file size, CRC-32 of everything after the header, and 20 reserved bytes that must be zero. Code goes at `0x400000` (a high or narrow image has its own place, see above) read and execute, data pages 4 MiB further on read and write, with the initial bytes copied in and the rest zero. The parser (`kernel/include/cosmos/apx.hpp`) refuses a wrong magic, version, header size, flags or reserved bytes; a zero or oversized code section; an entry outside the code; more than 512 data pages or initial data larger than its pages; unaligned sections (16 bytes); sections that overlap or lie outside the file; a file size that differs from the header or from the end of the last section; and a checksum mismatch. Padding between sections is allowed and is covered by the checksum. The limits are 512 code pages and 512 data pages, so an image is at most 4,194,368 bytes. The whole file is read into a kernel buffer, validated, copied into fresh frames and freed.

Limits and things that are deliberately not done:
- The checksum detects accidents, not tampering. There is no signature, so Execute on a file is the only gate on what can run.
- File syscalls hold the caller's handle-table lock while the filesystem works, so a slow disk stalls the process's other handle operations (not other processes).
- `clock` reports the TSC as usable only when the frequency was measured against a timer (not assumed) and CPUID reports an invariant TSC; and the counters of all cores were compared at start-up without one reading behind another. `uptime_ms` is the same clock as `clock_ns` in milliseconds when the TSC is usable, and otherwise moves in steps of 10 ms.
- `dir_entry` on a directory handle lists the whole directory on every call and picks the entry at `index`, so a full walk is quadratic and entries added or removed meanwhile can be skipped or repeated. `dir_list` takes the listing once and `dir_entry` on its handle has neither problem. All listings in the system together hold at most 131,072 entries; past that `dir_list` reports -4.
- Opening a file for writing still loads all of it into kernel memory, so the 32 MiB file limit is a memory limit, not one of the format.
- A pipe read copies out of the pipe before it copies into the caller's buffer; the buffer is probed first, but if another thread unmaps it in between those bytes are lost.
- Writing past the end of a file leaves the result to the realm.
- A process can create children until the 48 process slots are gone, and there is no per-process quota. Child threads and memory are limited per process as before.
- `process_create` itself still gives the child only the one handle. Arguments, environment and standard input travel on top of that handle, as the start-up contract below.

## The syscall fuzzer

`userland/sysfuzz` is a ring-3 program that the boot self-test runs on every boot. The self-test starts it with two handles: a scratch directory in the RAM realm that it may read, write, create in and unlink from, and a narrowed copy of a directory of test programs that it may read and execute. A run started from the shell gets neither handle and skips the file and process phases below. It exits with status 0 when every check held and prints one summary line, which ends with the seed it used. The seed comes from the boot option `sysfuzz_seed=<n>` (the self-test writes it to a file in the scratch directory), from the first argument when started from the shell, or is the built-in sequence when zero; `tools/ci-seeds.sh <disk> <cores> <seed>...` builds one test ISO per seed and boots each, so a failure can be repeated with the seed in the log. It takes an optional seed as its first argument; the same seed gives the same sequence of calls, though thread timing still varies. It can also be started from the shell as `run sysfuzz [seed]`. In the self-test it takes about 2 seconds under KVM and 5 on an emulated processor with two cores. It does these things:

- **Garbage sweep.** About 6,000 calls to every call number except `exit`, `thread_exit` and `thread_create`, with arguments drawn from small numbers, all-ones, the user limit and the addresses just under it, kernel-half addresses, unmapped low pages, pointers into its own scratch buffer, handles that are live, handles that were closed, and random 64-bit values. Calls are reshaped now and then so that they get past argument checks (a real memory object for `vm_map`, a real channel for `channel_send`). Calls that could block are given a timeout of a few milliseconds or the non-blocking flag. Numbers past the table must return -1.
- **Registers.** Every call runs through an assembly stub that loads known values into `rbx`, `rbp` and `r12` to `r15`, and the call's own arguments into the argument registers, and checks that all of them came back unchanged. Only `rax`, `rcx` and `r11` may change.
- **Result range.** A result must be at least -19, and -1 is only allowed for a number past the table.
- **Output buffers that run into an unmapped page.** For fourteen calls that write a result (`process_usage`, `file_identity`, `moment`, `channel_create`, `vmo_create`, `handle_narrow`, `pipe_create`, `cord_create`, `clock`, `file_stat`, `dir_entry`, `dir_list`, `process_status`, `channel_recv`) the buffer starts in a mapped page and ends in an unmapped one. The call must return -2 and the mapped part must still hold its marker bytes; the same call on a fully mapped buffer must write.
- **Handle slots.** The program counts how many channels it can create when it starts. After bad output pointers, after the whole sweep and after each race it counts again and the number must be the same, so a call that makes a handle and loses it is found without knowing which call it was.
- **Copies racing unmaps.** A second thread maps and unmaps the page that `channel_create`, `vmo_create` and `handle_narrow` write to. The page is also mapped at a second, stable address, so the caller can read what the kernel wrote. A call that fails must have written nothing; a call that succeeds must have written handles that can be closed.
- **Handles racing closes.** One thread closes and recreates handles while another uses them in `handle_info`, `handle_narrow`, `channel_send`, `channel_recv`, `handle_wait` and `handle_close`.
- **Refusals.** `thread_create` with a null or kernel-half entry or stack, `thread_join` of an id that is zero, too large or the caller's own, a GS or FS base in the canonical hole, and `futex_wait` on null, unaligned and top-of-space addresses, each with the expected error.
- **Scratch directory model.** Create, write, read back and compare; shrink, empty and grow a file; a read at the end returns zero; a resize to a terabyte and a write at offset 2^62 are refused; a read-only handle cannot write or resize; a directory narrowed to read and enumerate cannot open files for writing, create, unlink or rename; names that exist, directories as files and files as directories, non-empty directories, rename with and without replace; eight paths that would leave the directory (`..`, `a/../..`, an absolute path, `ram:/...` and others) must each fail for create, open, make-directory and unlink; empty, 256-byte and NUL-containing paths, rights outside the defined bits and unknown flags are refused; a listing of six files shows each name once with a matching length and kind, and a huge index reports the end.
- **Pipe model.** The real capacity is measured by filling the pipe a byte at a time (it must be at least what was asked for, the kernel rounds up); what comes out is what went in, in order; 3,000 random reads and writes never return more than was written or more than the pipe holds, and would-block is only reported when the pipe is empty or has no room; after the writer closes, buffered bytes are still read and then the pipe reads as end of file; writing after the reader closes says closed; the read end cannot be written and the write end cannot be read.
- **Process model.** A flag or a file without the execute right or a directory or a missing handle is refused; an argument handle without the delegate right is refused and stays with the caller, one with it leaves the caller; a child that exits with 42 reports 42 and keeps reporting it, and a kill after that says closed; `process_status` and `process_kill` on a channel are refused; a spinning child reports would-block, cannot be killed through a handle without the write right or asked through one without the read right, is killed through one with it, and then reports the killed status; children are started until the limit error (at most 47) and, once their handles are closed, new ones can be started.
- **Real handles in the sweep.** The sweep's handle pool includes a directory (full and read-only), a file (read-write and read-only) and a running child, and the file calls are given names from a list that includes the escape paths and odd characters. Afterwards every name the directory lists must have a matching length, open again and agree with `stat`, and the directory is emptied. The fuzzer's own scratch and program handles are kept out of the sweep. Pointers into the memory-map window are replaced by scratch pointers for calls that create handles, because the handle count check can only account for handles it can read.
- **Processor time.** A channel, a missing handle and a handle without the read right are refused; computing is counted as user time and system calls as kernel time, never more than the time that passed; no counter goes back; a spinning child's time grows; a thread never shows more than its process.
- **Transfers, listings and the clock.** 64 KiB written and read back in one call, longer ones cut to 64 KiB, and a transfer whose buffer ends in an unmapped page changing nothing; a listing that keeps its entries after a file is deleted, refuses byte reads, and stops at the limit on entries held; three threads comparing `clock_ns` readings with each other, none behind, and 400 ms of it against the uptime.
- **Joining against slot reuse.** With every slot taken, six threads join one target while the first thread keeps asking for a new one. Each joiner must get the target's status, 60 times over. A joiner that was held up before its call and finds the thread gone is told so (-3); such a round proves nothing, and at least a quarter of them must be free of it.
- **Trap host.** A child instance hosts itself: `ud2` with known values in all fifteen registers and four sets of flags, page faults, a division, system calls from a separately mapped page (among them the numbers of `exit` and `trap_host`, which must not run), a fault taken while the program is being resumed elsewhere, and four threads trapping at once. Two more instances must die: one whose thread has no trap area, one that faults inside its handler.
- **Hostile flags.** The direction and alignment flags are set across many timer interrupts.
- **Checked by the self-test.** Nothing named `sysfuzz-esc` exists in the scratch directory's parent, in the realm root or beside the apps directory, and no process is left once the children have been swept.
- **Thread and futex limits.** The self-test case starts a second instance of the fuzzer with no handles (its own thread budget), which creates threads that sleep on a futex word until it changes: the forty-first live thread, counting the first, is refused with the limit error; `futex_wake` of zero waiters and wakes while the word is unchanged let nobody through, because the wait queue is one per process and every sleeper re-checks the word; once the word changes every sleeper passes and `thread_join` returns the status each thread ended with; threads that end and are never joined keep their slots, so the sixty-fourth creation is refused although only one thread is alive, and joining one of them makes room for the next.
- **Channel model.** An end sent over another channel leaves the sender, arrives with the messages that were waiting in it and still talks to its peer; a channel refuses to carry either of its own ends; an end cannot be sent twice in one message; closing a channel hangs up the peers of the ends waiting in it. A chain of 600 ends, each waiting inside the next, is built and closed.
- **Kill storm.** Forty child processes each run up to eight threads that create, exit, join, sleep on and wake a futex, and are killed after a random delay. Each must end exactly once, with the killed status, or with its own status if it finished first.
- **Time budgets.** The sweep, each race and every wait for a child have a wall-clock budget, because a `yield` hands the core to every ready task for its quantum, and the test-mode kernel keeps always-runnable demo tasks on the cores, so a loop of thousands of yields has been seen to cost a timer tick each. If a budget cuts a phase short the summary says which; the checks do not depend on the number of rounds.

It was shown to fail when the kernel is wrong. A syscall that changed `rbx` was reported as a register anomaly. A user copy that wrote in two halves failed six of the nine buffer checks. `channel_create` and `handle_narrow` returned success without delivering their handles when the buffer was unmapped between the probe and the write (ENGINEERING 99); the fuzzer failed three checks on the old code with the window widened by a yield, and none after the fix. For the later phases the kernel was broken on purpose and each break was reported: `file_stat` one byte too large, `unlink` without the file-or-directory check, `..` silently skipped in a path, a file created outside the scratch directory before the run (reported by the self-test), `process_status` one too large, `process_kill` without the rights check, a pipe read that returns bytes in reverse, a drained pipe that does not read as end of file, a write after the reader closed that reports the wrong error, and `dir_entry` off by one (that one was caught by the huge-index check; the listing checks were masked because the same break stopped the fuzzer's own cleanup from seeing the first entry). The handle-move rules, the child limit and the file-handle model beyond what is listed were not broken on purpose.

What it does not do:
- In the self-test 43 of the 51 calls succeed at least once during a run. `exit`, `thread_exit`, `thread_create`, `thread_join`, `futex_wait` and `trap_return` do not in the sweep, and `file_link` and `moment` are only refused there, because the scratch directory is in memory and not on the disk; the races use the thread calls and the refusal checks use `futex_wait`.
- `exit` and `thread_exit` are not fuzzed, and `thread_create` is only fuzzed with arguments that must be refused in the sweep (valid entries are used by the thread model above), because a thread that starts at a bad address ends the whole process.
- The sweep itself never sends a channel end over a channel, because the handle count could not account for it; the channel model does that instead. The sweep also never sends a handle count with an unshaped send.
- The races depend on timing. On one core the two threads yield to each other to alternate; on several cores they run for real, and the window in `channel_create` is a few instructions wide, so a clean run does not prove it is closed.
- It has run only under QEMU, not on hardware.

## Building ring-3 programs

`make userland` builds every C++ program in `USER_PROGRAMS` (`hello`, `echo`, `pehost`, `elfhost` and `sysfuzz`) and the 32-bit `pehost32` into `build/userland/<name>.apx`; [RUST.md](RUST.md) describes the Rust ones. The pipeline is plain host g++ and needs no cross compiler:

1. `userland/crt/start.cpp` plus `userland/<name>/*.cpp` are compiled freestanding (`-ffreestanding -nostdlib -static -no-pie -fno-exceptions -fno-rtti`) and linked with `userland/apx.ld` into an ELF. The linker script puts code and read-only data at `0x400000` (R+X) and data and bss at `0x800000` (R+W), which is exactly what an APX image describes.
2. `tools/apxpack` (`tools/apxpack.hpp` is the converter, tested on the host) reads that ELF and writes the APX image: it checks the program headers against the same constants the kernel uses and refuses anything the kernel loader would refuse, with a status that names the problem.
3. `kernel/src/userland/apps.asm` embeds the programs with `incbin`. The boot self-test writes `hello.apx` into the RAM realm and launches it as a process; it must exit with status 42.

`userland/include/aphelion.hpp` has the syscall wrappers. The argument order follows the kernel: `vm_map(vmo, address, offset_pages, pages, protection)` returns the mapped base (address 0 lets the kernel choose), and `vmo_create(pages, &handle)` takes no flags.

Limits, on purpose: no libc, no exceptions, no RTTI, and no global constructors (the linker script asserts that `.init_array` is empty, because nothing would run it). User code may use SSE and x87; the kernel saves that state. A program larger than 512 code pages or 512 data pages is refused by `apxpack`.

`make test-apxpack` builds the converter test with ASan and UBSan (`-fno-sanitize-recover=undefined`) and checks malformed ELFs, every limit at its exact boundary, every truncation, every single-byte change to the headers, 200,000 random multi-byte header rewrites, and the real `hello.elf`. Mutation check: 79 single-token mutants of `apxpack.hpp` were run against it and all 79 are killed. The first round left 12 survivors; most were exact-limit gaps (a 64-byte file, 64 program headers, code of exactly 64 pages, an output buffer of exactly the needed size, each magic byte on its own) and one was a check that could never be reached, which is now removed.

## Verifying on your machine

1. `make test-userland` runs the copy and ABI tests under ASan and UBSan.
2. `make test-iso` then `tools/ci-boot.sh nvme 1` and `tools/ci-boot.sh nvme 4`, or `make run-test` and watch the serial console.
3. Expected serial lines:
   - `[user N] hello from ring 3`
   - one `[userland] pid N 'name' took exception ...: terminated` line for each of null, readkernel, jumpkernel, privileged, divzero, datapage and threadfault
   - `[userland] case 'name': status S, expected E` for thirty-six cases, none marked `<-- wrong status`
   - `[userland] 6 concurrent processes: all exited cleanly`
   - `[userland] lfence after the conditional swapgs: ordinary entry yes, paranoid entry yes`
   - `[userland] user GS and FS bases kept per thread across 8 concurrent processes: ok`
   - `[userland] user x87, SSE, AVX and MXCSR state kept per thread across 8 concurrent processes: ok`. On a boot where the kernel has no AVX state the text reads `SSE (this boot has no AVX state)` and the AVX programs are expected to report that. With no FPU support at all the line says `skipped`
   - `[userland] handle passing kernel -> ring 3 -> kernel: status 0, handle moved out of the sender, used by the receiver, returned`
   - `[userland] kill of a process blocked in channel receive and handle wait: 2 threads were blocked, status -512 after N ms, its channel hung up`
   - `[userland] two ring-3 processes talk over a channel the kernel handed each one an end of: statuses 0 and 0`
   - `[userland] shared memory object: kernel-made, handed to ring 3 as read-write and read-only handles: status 0, the process's write is visible to the kernel`
   - `[userland] memory object freed once the last handle and mapping are gone: yes`
   - `[userland] kill of a process whose only reference to 16 pages is a mapping: status -512, 16 pages held, 0 left after teardown`
   - `[userland] process started from an APX file in the RAM realm: status 42`
   - `[userland] initial data from the image is in place and the rest of the data page is zero: status 66`
   - six `[userland] launching ...: error E, expected E` lines (no execute right -7, one flipped byte -14, shorter than a header -14, empty file -14, a directory -16, a handle that does not exist -8), none marked `<-- wrong`
   - `[userland] file and pipe syscalls from ring 3 on a directory handle: status 0, the file holds the data: yes, the nested file exists: yes`
   - `[userland] a process that spawns children from files, waits on them, kills one, and leaves two running: status 0, 4 children were reaped by the sweeper, nothing left: yes`
   - `[userland] kill 'spinner': 3 of 3 thread(s) were running, process ended with status -512 after N ms` for each of five kills (spinner and joinhang, some at once, some after a pause), none marked `<-- wrong`, then `[userland] kill of a process that already exited: refused, status stays 42`
   - With two or more cores: `[userland] NMI from ring 3: N sent, A landed in ring 3, B landed in ring 0 and were absorbed, process status 0`. With one core: `NMI from ring 3: skipped`. If A is 0 the next line says `inconclusive`
   - `[userland] frames still held: 0, processes still live: 0` followed by `[userland] memory objects still alive: 0, pages 0`
   - `[selftest] userland: ok`

## Where a first boot is most likely to fail

- Triple fault or reset right after `[userland]` lines start: the first `user_enter`. Suspects: GDT selector order against `STAR`, `TSS.rsp0` not yet set for that satellite, or the user mapping flags.
- `took exception 13` in the `hello` case: a selector or `swapgs` imbalance.
- Hang inside a syscall: `CoreLocal.kernel_rsp` not updated on that core.
- `could not be torn down`: a core still has the address space loaded after the thread exited.

## The start-up contract

A program started by the shell receives, in `rdi`, one end of a channel that already holds one message. The message is the same for every kind of program; an executor (a native program's start code, the PE host, the ELF host) reads it and sets up what its programs expect. The shell and the launcher know nothing about executors except which one a file needs, which they decide by looking at the first bytes of the file.

The message (`kernel/include/cosmos/startup.hpp`, host-tested) is a 28-byte header followed by NUL-terminated strings: magic `APST`, version 6, flags, argument count, environment count, a presence mask for the handles, the length of the text, and the columns and rows of the terminal (0 without one). The strings are the arguments (`argv[0]` is the program name) and then `NAME=value` environment entries. Handles ride in the message in slot order and only for slots that are present: program file (0), directory (1), standard input (2), standard output (3), work directory (4), standard error (5), long text (6), host (7), keys (8), shared page (9), sound (10), network (11), windows (12). Text that does not fit the message (228 bytes) travels in a read-only memory object in slot 6, up to 128 KiB. A decoder refuses a wrong magic, another version, an unknown flag, a count above 1,024 arguments or 256 variables, a text length that is not exactly the rest of the message, text that is not terminated or whose string count differs from the header, and a handle count that differs from the mask.

The flags: 1, the arguments are two strings, the program name and one unsplit command line, for systems whose programs split it themselves; 2, a last string names the directory to start in, relative to the work directory; 4, 8 and 16, standard input, output or error is the null device, which is not the same as a slot that was left empty; 32, 64 and 128, standard input, output or error is the terminal; 256, the program starts with Ctrl+C ignored.

| slot | meaning | given by the shell today |
|---|---|---|
| 0 program | the file itself, readable and delegable, for executors that load it themselves | for PE programs |
| 1 directory | the program directory (read, enumerate, delegate), the base of what the program can name | always |
| 2 stdin | the read end of a pipe, already filled and already closed at the write end, so reads end in end-of-file | when the shell has input for the program |
| 3 stdout | the write end of a pipe, or a file that is appended to | always |
| 4 work | the directory the program works in, with Read, Write, Append, Enumerate, Create, Unlink, Rename and Delegate as far as the shell itself holds them: the shell's current directory, so relative names mean what they mean at the prompt | when the shell's current directory is a folder |
| 5 stderr | as standard output; when it is empty, errors go where output goes | never |
| 6 text | a memory object with the arguments and environment | when they do not fit the message |
| 7 host | the executor's own image, readable and executable, so that it can start children like itself | for PE programs |
| 8 keys | the read end of the terminal's keys. Flag 32 says that standard input reads from it too; without the flag only a program that asks for the terminal does | on the terminal |
| 9 shared | a memory object that a family of programs shares, such as the state of one Windows console; the receiver may ignore it | never, one program gives it to the next |
| 10 sound | the line to Chorus, on which a program asks for voices (Write and Delegate) | when the computer has sound |
| 11 comet | the line to Comet, on which a program asks for conversations (Write and Delegate) | always, unless the program was started with `alone` |
| 12 panes | the line to Cornea, on which a program asks for windows (Write and Delegate) | when there is a desktop |
| 13 partner | the executor for programs of the other word size, so that a Windows program can start both kinds | for PE programs |

`userland::launch_started` builds the channel, sends the message and starts the process; `userland::apps::run` takes a `Request` (name, arguments, environment, input, callbacks) and is what the shell calls. In ring 3, `userland/include/begin.hpp` receives and decodes the message. A bad message, too many arguments or too much text is refused before anything starts (`-9` for size, `-3` for a malformed list, `-7` for a handle without the delegate right) and leaves no handle or process behind.

Limits: input from a pipe of the shell is at most 64 KiB and is complete before the program starts, while a terminal stays open; the executor, not the contract, decides what to do with a slot it does not understand.

Standard output is the write end of a pipe in the `stdout` slot, and the launcher reads the other end. `userland/include/output.hpp` writes to it, waits with `handle_wait` when it is full, and falls back to `debug_write` when the slot is empty, which now only reaches the kernel log. A program whose reader is gone gets an error; the Windows host turns it into `ERROR_BROKEN_PIPE`. Every run has its own handle table and pipe, so any number of programs can run at once, up to the process limit.

## Sound

There is no system call for sound. A program with the `sound` slot sends one message on it, with two handles: its end of a new channel, and a memory object. Chorus never answers on the line itself, only on that channel. `kernel/include/cosmos/songabi.hpp` and `rust/aphelion/src/sound.rs` hold the numbers.

The request is `SONG`, version (1), kind (1 sings, 2 listens), sample form (1 to 5: unsigned 8-bit, signed 16, 24 and 32-bit, 32-bit float), channels (1 to 8), samples a second (32 bits, 4,000 to 192,000), then a name of up to 48 bytes for people to read. Recording is always 48,000 pairs of 16-bit samples.

| offset in the memory | meaning |
|---|---|
| 0 | frames written since the start (64 bits), only the writer changes it |
| 64 | frames read since the start (64 bits), only the reader changes it |
| 128 | 1 when no more will come (32 bits) |
| 4,096 | the samples, a ring of at least 1,024 frames and at most 4 MiB |

Chorus says `+` (there is room, or there is more to read), `.` (all has been heard) or `?` with a reason, after which the voice is over; the reason `hushed` means that the user stopped it. The program may say `g` with a byte from 0 to 100 (its own loudness), `p` (pause) and `r` (go on). When either end of the channel closes, the voice ends. A count that runs ahead of the ring ends that voice and no other. Chorus takes at most four words from a voice in one turn, so nobody can keep it busy.

## Network

There is no system call for the network either. A program with the `comet` slot sends one message on it with one handle, and the answer comes on that handle. `userland/include/cometline.hpp` and `rust/aphelion/src/comet.rs` hold the numbers.

A request is `0xC1`, a kind, flags, the length of the program's name (up to 32), a port and the program's own port (16 bits each, little-endian), the name for people to read, and the place in words (a name or an address).

| kind | handle | answer |
|---|---|---|
| `c` call | a cord | a hello in the cord, then the conversation |
| `a` answer | a channel | a hello with the port; then a message with a hello and a cord for each visitor. Flag 2: the door opens only when the program sends a message, so that it can hold a port first. Flag 1: the cords of visitors end politely when the program drops them |
| `p` post | a *whole* cord | a hello with the port, then letters both ways |
| `f` find | a channel | one byte, 0 or why not, then addresses of 4 bytes |
| `k` knock | a channel | one byte, how many steps the answer had left, the address, and microseconds (32 bits) |
| `s` state | a channel | one byte, bits for card, cable, address and gate, the size of the network, the address, the gate, the name servers |

A hello is 16 bytes: 0 or the reason, three spare bytes, this address (4), this port (2), the other port (2), the other address (4). A letter is its length and port (16 bits each), an address and the data; the length `0xFFFF` means that nobody is at that place and `0xFFFE` that the last letter could not be carried. The reasons: 1 refused, 2 silent, 3 no way, 4 no network, 5 no such name, 6 port taken, 7 too many, 8 the name servers do not answer, 9 broken, 10 nonsense, 12 called back by the user.

A request that makes no sense is dropped or answered with a reason, and its handle is closed. It never disturbs anybody else's conversation.

## Windows

There is no system call for windows. A program with the `panes` slot sends one message on it with one handle, its end of a new channel, and that channel is the window. `rust/canvas/src/talk.rs` holds the numbers; `rust/aphelion/src/pane.rs` does all of this for a Rust program. Numbers are little-endian, sizes 16 bits, and no side is longer than 8,192.

The request is `PANE`, version (1), the length of the name, width, height, a seat of 16 bytes (zeros for a new window), the name of the program (up to 48 bytes) and the title (up to 120). Cornea answers on the channel with `o`: the size it gave the window, the scale in hundredths, a seat and, in a handle, the letters all programs share, readable only.

| the program says | |
|---|---|
| `S` width, height | with a handle (Read and Write): the memory object that holds the picture, four bytes a point, one row after the other |
| `D` turn (32 bits), areas | these areas (at most 30, none means everything) are finished and can be shown |
| `T` title, `L` least and most size, `P` shape of the pointer | |
| `W` | tell me when it is time for the next frame |
| `J` area, side, width, height | with a handle, its end of a new channel: a leaf, see below |
| `K` bytes (32 bits) | with a handle: the memory object holds text for the shared clipboard, 1 MiB at most; only the window in front may do this |
| `G` | give me what is on the shared clipboard |
| `U` number (64 bits) | from the window in front: the window that knows this number may come before me |
| `V` number (64 bits) | I know this number |

| Cornea says | |
|---|---|
| `s` width, height, scale | the window has another size now; the old picture is shown until a new one comes |
| `b` turn | the picture of that turn has been read, and the memory may be written again |
| `t` time (64 bits, ns) | the time for the next frame |
| `k` key, `m` pointer, `r` scroll, `z` pinch, `f` in front or not | input, only for the window it is meant for; places count from the window's own corner |
| `p` seat | to be kept, and sent along when the window has to be asked for again |
| `c` | the user wants the window closed; the program closes the channel when it is ready |
| `l` | input was left out because the program did not listen |
| `y` turn, bytes | the shared clipboard, in a handle that can only be read; the turn counts how often it changed |
| `e` reason | the window is gone |

**Leaves.** A menu, an open list or a tip may be larger than its window. Such a leaf hangs on an area of its window, below it or beside it (`J` with side 0 or 1), and Cornea chooses the side with more room. It has a channel like a window, with the same messages, but no bar and no place in the overview, and it never takes the keyboard. A click elsewhere sends it `c`, and it goes with its window.

**One window for another.** A program cannot push itself to the front. It can pass the front from one of its windows to another: the one in front says `U` with a random number, the other says `V` with the same, in either order. The offer ends as soon as any other window comes to the front. Hosts of Windows and macOS programs use it to bring a dialog back when somebody clicks on the window behind it.

**Who comes first.** A new window comes to the front with its first picture. If a newer window of the same program is in front by then, a dialog for example, it stays below that one. News of two windows travels on two lines and may arrive in any order, so for a moment two windows can both seem to be in front.

**A window of one size.** If `L` names the same least and most size, the window has no button to fill the screen and its edges do not move.

**Asking without a window.** `LOOK` and version (1), sent on the `panes` slot with one handle, gets one answer, `i`: the size of the screen, the scale and the letters. Windows programs want to know this before they open anything.

When the channel closes without `e`, Cornea has fallen. The program asks again with its last seat, for up to 20 seconds, and the user sees the window in its old place.

**The shell's line.** Windows that are asked for on a second line, which only Halo gets, may give orders. `rust/canvas/src/shell.rs` holds them: `R` role (home, strip, note, card or panel), `B` bring, `C` close, `H` hide, `F` fill (free, whole, left, right), `N` space, `M` send to a space, and `O` overview. The shell hears `w` (a window, its state, space, name and title), `g` (it is gone), `n` (the space) and `h` (the Star key was pressed alone). An order on a window from the ordinary line ends that window.

Halo's other channel is the one it was started with, and the Desk on the text screen has one like it. A `halo` or `desk` that somebody starts from the bundled programs with a terminal gets it without the crown; nothing else does. Whoever can write to `ram:/apps` could put another program there under one of these names.

| From the kernel | |
|---|---|
| `crown` | the handle of the shell's line to Cornea (only the Halo that the kernel starts) |
| `v` and three bytes | is there sound, how loud, how many voices |
| `sound` and more | the state of Chorus in its own words, at most every 80 ms |
| `m` | a moon changed its phase |
| `n` or `!` and a text | a note for the user, good or bad |
| `p` | the kernel wrote on the text screen; paint again |
| `stop` | the user wants the program ended that the shell waits for |
| `.` and a question | the answer, as one stream to read, or no handle if there is none |

| To the kernel | |
|---|---|
| `?` and `about`, `orbit`, `suns`, `memory`, `storage`, `usb`, `log` or `comet`, then a space and a width | a page of text of that width |
| `?moons` | name, phase and reason of every moon |
| `?orbit rows`, `?suns rows`, `?memory rows` | the same facts as a table: a first line with a digit for the kind and the name of each column, separated by tabs, then the plain values, and a last line that begins with `#` |
| `hold`, `go` and `end`, then a space and the name of a voice | that voice waits, goes on or ends; `hold` and `go` alone mean all of them |
| `wake NAME`, `rest NAME`, `recall`, `hush`, `off`, `restart`, `=` and the loudness (0 to 10) | does it |
| `desk` | the windows go away and the text screen is shown (only from Halo) |
| `?halo`, `?sky`, `?helm`, `?alternates`, `stopped` | only on the text screen: back to the windows; the stars; Helm, until it is left; how often a program used the second screen; the answer to `stop` |

Questions are answered in the order they came. Halo passes these words on for the window of the Desk, but no others, and gives it `show` with a place when somebody wants to see something.
The other windows that come with Halo have such a line too: `music` and `settings` hear `v` and `sound` like Halo itself, Settings says `habits` when it has written them down, and the
Shell says `open` and a place, which Halo opens as if it had been clicked.

A message that makes no sense, a memory object that is too small, or a program that lets its messages pile up ends that window and no other. There are at most 48 windows. The name in the request is what the program says of itself; nothing checks it. A seat is a wish as well: a program can put its window anywhere, also in front of others, but it learns nothing about them.

## Trap host

A program that runs foreign code (a Windows, Linux or macOS executable) is the host of that code and lives in the same address space. `trap_host` gives the kernel its entry point and the range its own code occupies. From then on:

- A fault in ring 3 no longer ends the process. The kernel writes a 192-byte record (`trapabi::Record`: kind, vector, error code, fault address, all registers, `rip`, `rflags`, `rsp`, the code segment) to the address the thread registered and enters the host with that address in `rdi`, the registered stack, clean flags and every other register zero.
- A `syscall` whose instruction lies outside the host's range arrives the same way with kind 2 and never reaches the native table. This is what keeps other systems' call numbers out of the kernel.
- `trap_return` loads all registers from a record, `rcx` and `r11` included, so it leaves through `iretq` and not `sysret`. The host may change the record first, which is how it answers a call, skips an instruction, or continues in an exception dispatcher on the guest's own stack.

A thread is inside its trap from the entry until `trap_return`. A second fault or a foreign `syscall` in that time ends the process, as does a trap on a thread without an area or with an area that cannot be written; the statuses are the usual ones, and -262 for the system call. Flags from a record are limited to the arithmetic and direction flags. `int3` arrives as vector 13 with error code `0x1A`, because its gate is not open to ring 3. The host saves the vector registers itself if it uses them.

**32-bit code.** The code segment in a record is `0x23` for 64-bit and `0x2B` for 32-bit code, and nothing else is accepted. With `0x2B`, `rip` and `rsp` must be below 4 GiB, and registers arrive cut to 32 bits. This is how the 64-bit ELF host runs i386 programs. The kernel offers no `int 0x80` gate, so that instruction arrives as vector 13 with error code `0x402`. A `syscall` instruction in 32-bit code arrives as an invalid instruction on every processor; AMD would enter the kernel, so there is an entry that turns it into that fault. Each thread keeps its own `ds`, `es`, `fs` and `gs`, selectors and bases.

This is not a security boundary: guest and host share memory and handles. What a program may do is decided by the handles the process holds, as always.

## Not covered yet

- A #DF or #MC that kills a process closes its handle table on the IST stack with interrupts off. That is harmless unless a channel lock is held by another core at that instant, in which case the exit path waits for it on that stack. Ordinary faults, syscalls and kills re-enable interrupts first.
- `CR4.FSGSBASE` is off, so ring 3 cannot use `wrgsbase`. Turning it on needs a different test than the GS sign in the paranoid entry, because user code could then put a kernel-half value in GS.
- The #DF and #MC termination paths are not exercised by any boot test. Software cannot raise either from ring 3 (`int 8` and `int 18` fault with #GP because their gates have DPL 0), and nothing can self-inject them. Their decision logic (`ringabort.hpp`) is covered by host tests including mutation checks, and the code compiles and links, but the first real run of those paths will be on hardware or under QEMU's `mce` monitor command.
- Machine-check bank registers are read through the legacy MSR addresses (`0x401` and up). Newer AMD parts with scalable MCA expose banks at other addresses, so on the target laptop the bank contents may read differently from what the policy expects. The effect is conservative: an unrecognised state panics rather than killing a process.
- A memory error larger than one page is not detected. The kernel poisons the one frame the address names.
- The NMI boot test needs at least two cores. It sends NMIs from one core to the core running a ring-3 spin loop. An NMI that lands in ring 0 is absorbed only while the test has announced one, and the test prints `inconclusive` when no NMI happened to land in ring 3. That outcome is not counted as a failure.
- No KPTI and no PCID, on purpose. KPTI answers Meltdown (rogue data cache load), which affects Intel cores and not AMD Zen, and the real-hardware target is a Zen 3 laptop. PCID only pays for itself together with KPTI or with very frequent address-space switches. If Aphelion is ever run on an affected Intel part, the kernel half of the address space is still mapped while ring 3 runs and user code can try to read it speculatively. Adding KPTI later means a second PML4 per space that maps only the entry stubs, the per-core data and the IST stacks.
- The vector-state test fills x87, XMM and YMM registers with a per-process pattern, spins across context switches and verifies every byte, so a missed save or restore shows up as a wrong exit status. It does not cover AVX-512, which the kernel does not enable.
- The kernel half of a new address space is copied when it is created. A kernel PML4 slot created later would not appear in spaces that already exist, which is how `create_space` behaved before this series.
