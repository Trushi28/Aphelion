# Sound

Sound on Aphelion belongs to Chorus, a small program that mixes everything that plays and hands out what the microphone
hears. Programs do not open a device. They hold a line to Chorus and ask it for a voice.

Everything here is tested in QEMU, with and without KVM, where every sample that leaves the emulated sound chip is recorded
and compared. **It has never played through a real speaker or listened to a real microphone.**

## On the Desk

| You type | What happens |
| --- | --- |
| a sound's name or number | it plays while you go on working; its name, its picture and a tune's words are in the top line |
| `louder` · `softer` | one of ten steps, `0` is silence |
| `hush` | everything stops, a recording is kept |
| `record idea` | listens until `hush`, then `idea.wav` is on the desk; a name that is taken becomes `idea 2.wav` |

In Halo a song opens in the window called Music, which has all your songs in a list, a line to jump in, and next, before, again and loudness. The panel at the bottom right has a row for everybody who plays
or listens, with a pause for each.

Wave files (`.wav`) with 8, 16, 24 or 32 bits or 32-bit floating point, 1 to 8 channels and 4,000 to 192,000 samples a
second can be played. Up to eight can play or record at once from the Desk.

### Tunes

A page called `NAME.tune` is music written in words:

```
Morning
pace 240
times 2
bell: c e g c5 | g - e .
organ soft: c3 - - - | g2 - - -
drum: x . o . | x t o t
```

- A line with a colon is an instrument and its steps: `bell`, `pluck`, `organ`, `flute`, `buzz` or `drum`, each of them `soft`
  or `loud` if you like.
- A step is a note (`c`, `f#`, `bb3`), several at once (`c+e+g`), `-` to hold the last one, or `.` for silence. `|` is only for the eye. A
  drum plays `x`, `o` and `t`.
- Lines without an empty line between them play together. An empty line starts the next verse.
- `pace` is the number of steps in a minute, `times` repeats a verse. Any other line is words, shown when its verse begins.

A mistake is explained with its line number. A page holds up to 20,000 notes and plays for an hour at most.

## How it works

| Piece | Where |
| --- | --- |
| Reading a sound chip's description, header only | `kernel/include/cosmos/hdacodec.hpp` |
| The driver for Intel HD Audio | `kernel/src/drivers/hda.cpp` |
| Starting Chorus and keeping it up | `kernel/src/userland/chorus.cpp`, `keeper.cpp` (shared with the moons) |
| The mixer, wave files, tunes | `rust/chorus` |
| For programs in Rust | `aphelion::sound` |
| For programs in C++, and inside the Windows and Linux hosts | `userland/include/voice.hpp`, `song.hpp` |

**The driver** only moves samples. It gives Chorus two things for the speaker and two for the microphone: the memory the chip
reads from or writes to, and a stream that starts, stops and tells how many samples have gone by. What has been played is
wiped at once, so if Chorus stops there is silence and not the last moment over and over. The driver finds the way from a
converter to a socket by itself and does not rely on a list of known chips.

**A voice** is a piece of shared memory with a channel. The program puts samples in, Chorus takes them out, and each keeps its
own count. A slow or broken program can only spoil its own voice. Chorus brings every voice to 48,000 samples a
second, adds them up and turns the sum down smoothly when it would be too loud. One voice at full loudness comes out as it went
in, to the last bit.

**If Chorus falls**, the kernel starts it again with the loudness it had. C++, Windows and Linux programs ask for a new voice and
go on; what was waiting at that moment is lost. When you `hush`, they go on in silence at the same pace, so a program
that waits for its sound to end does not hang.

The exact messages are in [RING3.md](RING3.md#sound). Windows programs reach all this through `winmm.dll`
([WINDOWS.md](WINDOWS.md)) and Linux programs through `/dev/dsp` ([LINUX.md](LINUX.md)).

## Limits

- One sound chip, one speaker mix and one microphone. All analogue outputs of the chip play the same.
- Only HD Audio. No USB sound, no HDMI or DisplayPort sound, no Bluetooth.
- A chip must be able to play 48,000 samples a second with 16 bits, and to send message-signalled interrupts.
- A chip on a laptop may need settings of its maker that the standard does not describe. None are built in, so
  a real laptop may stay silent.
- The driver does not notice headphones being plugged in; speaker and headphones both play.
- 24 voices at a time.
- The mixer runs before other threads of the same rank, so that a busy computer with one processor does not tear holes into
  the sound. A program that delivers its own sound too late still leaves gaps.
- What plays is heard about 40 to 130 milliseconds later. That is fine for music and too slow for playing an instrument.
- Any program that is given the line may use the microphone. The top line always shows who listens.
- A program can leave its voice without a name, and then the panel does not list it. `hush` ends it all the same. Listening cannot be hidden this way.
- macOS programs have no sound yet; it needs the frameworks that come with programs with windows.

## Tests

- **`make test-hda`** reads a hand-made laptop chip, loops, lists that lie and 20,000 chips with random answers.
- **`make test-rust`** measures the mixer: tones keep their height to 60 dB, and random pages never stop it.
- **`make test-pehost`** and **`make test-elfhost`** run the Windows and Linux sides against a stand-in for Chorus.
- **The boot self-test** starts and stops the speaker and the microphone twice each and checks the pace, the interrupts and that
  no sample is lost at the start.
- **`tools/ci-sound.sh 2`** plays and records on a booted Aphelion and compares the samples that come out: exact copies at two
  loudnesses, a song while another program behaves as badly as it can, five kinds of files, Windows and Linux programs, two
  recordings, and a computer without sound.
