# Network

Everything that leaves or enters Aphelion goes through Comet, a small program in ring 3. The kernel only moves frames between
the network card and Comet. A program does not open a socket and does not see the card: it holds a line to Comet and asks it for
a conversation.

Everything here is tested in QEMU, with and without KVM. **It has never run on a real network card.**

## On the Desk

| You type | What happens |
| --- | --- |
| `bring example.org/map.png` | the thing comes to the desk while you go on; the top line shows how far it is. `as map` at the end names it |
| an address on its own | the same |
| `2 offer` | lets other computers have what is at 2, at `http://THIS-COMPUTER:8000`, until `recall` |
| `knock example.org` | asks whether anybody is there, and how long the way is |
| `comet` | which program is talking to which computer at this moment |
| `alone PROGRAM` | starts a program that cannot reach any other computer |
| `recall` | ends every conversation of every program |

`recall` and `alone` need no rule list and no password. What a program was not given, it cannot use, and what it holds can be taken
back at any time. In the line shell (Helm) `recall` already shows what you typed, so there it is
`comet recall`, and `comet afresh` ends Comet itself and starts a new one.

Nothing is kept of a thing that did not arrive whole. A name that is taken becomes `map 2.png`. Only what you offer can be fetched,
by its name, and nothing beside it.

## How it works

| Piece | Where |
| --- | --- |
| What both cards share: frames in, frames out, a cable that comes and goes | `kernel/src/drivers/netcard.cpp` |
| virtio network cards | `kernel/src/drivers/virtio_net.cpp` |
| Intel e1000 and e1000e | `kernel/src/drivers/intel_net.cpp` |
| Cords, the two-way streams that carry a conversation | `kernel/src/fs/lens_stream.cpp` |
| Starting Comet and keeping it up | `kernel/src/userland/comet.cpp`, `keeper.cpp` |
| Addresses, names, TCP, UDP | `rust/comet/src` |
| `bring`, `offer`, `knock` | `rust/comet/src/bin` |
| For programs in Rust | `aphelion::comet` |
| For programs in C++, and inside the Windows and Linux hosts | `userland/include/cometline.hpp`, `plug.hpp`, `names.hpp` |

**A conversation is a cord.** The program makes one, keeps one end and sends the other to Comet with the name of a place. Comet
finds the name, calls, and writes sixteen bytes into the cord that say how it went. From then on the cord is the
conversation: what one side writes, the other reads. Because it is an ordinary handle, a program can wait for it together with
files, keys and clocks, or hand it to a child.

**A cord tells how it ended.** Either side can say that it has finished, and the other reads what is left and then the end. A
program that dies in the middle breaks the cord, so half a file never looks like a whole one.

**Comet** gets its address by DHCP and asks for names by DNS over UDP, and over TCP when an answer is too long. Its TCP
recovers from loss with selective acknowledgements and times (RACK), and paces itself with CUBIC. It starts
connections with numbers nobody can guess (keyed SipHash). Conversations between programs on the same computer
(`127.0.0.1`) go through the same code without touching the card.

**If Comet falls**, the kernel starts it again. Conversations that were going on are broken, and programs are told so. The card
stays with the kernel, and nothing that arrives in the meantime is mixed up with what comes later.

The exact messages are in [RING3.md](RING3.md#network). Windows programs reach all this through `ws2_32.dll`
([WINDOWS.md](WINDOWS.md)), Linux programs through socket calls ([LINUX.md](LINUX.md)), and macOS programs
through the same ([MACOS.md](MACOS.md)).

## Limits

- IPv4 only. No IPv6.
- `bring` and `offer` speak plain HTTP. There is no TLS on Aphelion yet, so an `https` address is refused with a sentence that says so.
  Linux, Windows and macOS programs that carry their own TLS can use it.
- One network card. Only virtio and the Intel chips that QEMU offers (82540EM, 82574L) were tried. No wireless.
- An address by DHCP, or none; it cannot be set by hand. Comet does not check first whether somebody else already uses it.
- Packets that were cut into pieces on the way are dropped. Single letters (UDP) to the outside hold 1,472 bytes, at home 16,356.
- Letters to everyone in a network can be sent and received. Joining a multicast group is refused.
- Names must be ASCII; one with other letters works in its `xn--` form.
- 192 connections, 120 programs' requests and 256 KiB on the way in each direction for each connection. When it is full, a program is told so.
- A place that does not answer is given up after about two minutes, or after ten seconds when its name has another address to try.
- A connection on which nothing happens for two hours is asked whether anybody is still there. Programs cannot change that time.
- There is no list of rules for who may call whom. A program has the line or it does not.

## Tests

- **`make test-rust`** runs Comet's own tests: two of its TCPs talk over a network that loses, doubles, swaps and spoils packets,
  and every reader of outside data gets damaged input.
- **`make test-lens`** checks cords, **`make test-names`** the reading of names and addresses against the C library of the computer it runs on.
- **`make test-elfhost`** gives random socket programs to Linux and to our host and compares the answers. **`make test-pehost`** and
  **`make test-machhost`** run a program with its own checks.
- **`make test-desk`** covers the words, and damaged reports from Comet.
- **The boot self-test** sends 1,200 questions through the card and counts the answers.
- **`tools/ci-net.sh 2`** boots Aphelion and compares checksums: on four cards and with polling instead of interrupts,
  without a cable, without a card, between two Aphelions over a network that loses every fiftieth packet, with Linux, macOS and Windows programs, while
  a native program (`rust/samples/src/bin/pest.rs`) sends Comet hundreds of broken requests, and while Comet itself is ended in the
  middle of a download.
