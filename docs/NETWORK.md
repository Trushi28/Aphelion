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
| `bring http://example.org` | the same, but in the open from the start; see [below](#in-secret-or-in-the-open) |
| `2 offer` | lets other computers have what is at 2, at `http://THIS-COMPUTER:8000`, until `recall` |
| `knock example.org` | asks whether anybody is there, and how long the way is |
| `comet` | which program is talking to which computer at this moment |
| `alone PROGRAM` | starts a program that cannot reach any other computer |
| `recall` | ends every conversation of every program |

`recall` and `alone` need no rule list and no password. What a program was not given, it cannot use, and what it holds can be taken
back at any time. In the line shell (Helm) `recall` already shows what you typed, so there it is
`comet recall`, and `comet afresh` ends Comet itself and starts a new one.

In Halo, an address or `look up comets` opens a window that shows the page. Fields, lists and buttons of a page work: what you type is sent the way the page asks for it, with the address or
(POST) after it. A field for a password is refused on a page that is not secret. Anything that is no address is looked for on the web, by Bing, because other search pages turn away a
reader that does not run scripts. No cookies are kept, so nothing that needs you to sign in will work. The window says that it is `Visit` and nothing else about this computer.

Nothing is kept of a thing that did not arrive whole. A name that is taken becomes `map 2.png`. Only what you offer can be fetched,
by its name, and nothing beside it.

## In secret or in the open

You do not have to know what `https` is. `bring wikipedia.org` first asks the place to talk in secret, so nobody on the way can read
or change anything, and the place has to prove that it is who it says. Then one of three things happens:

| What the place does | What you get |
| --- | --- |
| It proves who it is | The thing, without another word |
| It cannot talk in secret at all | The thing, and a note: `example.org does not talk in secret, so others could read or change it` |
| Its proof is wrong, or something was changed on the way | Nothing, and a sentence that says why. It is never tried again in the open |

The reasons for a refusal are plain sentences: the proof ran out on a day, only counts from a day, is for another name, or nobody
this computer trusts vouches for it. If the computer does not know what day it is, it says that instead of guessing.

With `https://` in front there is no second try in the open. With `http://` in front there is no first try in secret. A secret
conversation that is sent on to an open one is refused.

**What you cannot see:** somebody on the way can block the secret line, and then the place looks as if it had none. The note
is all that tells you. Write `https://` where it matters.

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
| Talking in secret (TLS) | `rust/seal`, on top of the `rustls` library in `rust/vendor` |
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

**Secrets stay in the program that has them.** Comet and the kernel only see sealed bytes. TLS 1.2 and 1.3 are spoken by `bring`
itself, with X25519 or P-256 to agree on a key and AES-GCM or ChaCha20-Poly1305 to seal. The protocol is `rustls`, the arithmetic
comes from the RustCrypto crates, and the authorities that are trusted are Mozilla's list. All of it is in the repository as
copies with unchanged source, without their tests and examples; `rust/seal` connects them to Aphelion and takes its chance numbers from the processor (`rdrand`). Without
`rdrand` nothing is said in secret.

**If Comet falls**, the kernel starts it again. Conversations that were going on are broken, and programs are told so. The card
stays with the kernel, and nothing that arrives in the meantime is mixed up with what comes later.

The exact messages are in [RING3.md](RING3.md#network). Windows programs reach all this through `ws2_32.dll`
([WINDOWS.md](WINDOWS.md)), Linux programs through socket calls ([LINUX.md](LINUX.md)), and macOS programs
through the same ([MACOS.md](MACOS.md)).

## Limits

- IPv4 only. No IPv6.
- `offer` speaks plain HTTP only: what you offer can be read on the way.
- `bring` does not ask whether a certificate was called back before its time (no OCSP, no revocation lists). The list of
  authorities is as old as the build. There is no key agreement that would withstand a quantum computer, and RSA keys below 2,048 bits are refused.
- A place with a certificate of its own making cannot be trusted by hand from the Desk. `bring ADDRESS NAME trusting FILE` exists for a
  program that is started by its file, which is how the tests use it.
- `rustls` is widely used and was reviewed by others; `rust/seal`, which connects it, was not.
- Linux, Windows and macOS programs do not use any of this. They carry their own TLS.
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
  The seal's tests talk to a `rustls` server in all nine cipher suites with both key agreements, try certificates that ran out, do not count yet,
  are for others or come from nobody, flip and cut what is on the way, and check that no changed byte is ever handed on.
- **`make test-lens`** checks cords, **`make test-names`** the reading of names and addresses against the C library of the computer it runs on.
- **`make test-elfhost`** gives random socket programs to Linux and to our host and compares the answers. **`make test-pehost`** and
  **`make test-machhost`** run a program with its own checks.
- **`make test-desk`** covers the words, and damaged reports from Comet.
- **The boot self-test** sends 1,200 questions through the card and counts the answers.
- **`tools/ci-net.sh 2`** boots Aphelion and compares checksums: on four cards and with polling instead of interrupts,
  without a cable, without a card, between two Aphelions over a network that loses every fiftieth packet, with Linux, macOS and Windows programs, while
  a native program (`rust/samples/src/bin/pest.rs`) sends Comet hundreds of broken requests, and while Comet itself is ended in the
  middle of a download. The session `secret` uses servers made with OpenSSL: good ones of several kinds, each kind of bad certificate, a stranger on the
  way who changes one bit, a line that is cut, and places without https. Nothing that was refused may leave a file or have been asked for.
