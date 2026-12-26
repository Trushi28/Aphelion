# Moons

A moon is a helper that keeps a promise while you do something else. It is one page, `NAME.moon`, that lies among your
other things. There is no list of services to edit, no order of starting to work out and no command to install one:
writing the page is enough, throwing it away ends it, `undo` brings it back.

Other systems describe what to start. A moon's page says **what must stay true**. The keeper looks at the promise and runs
the program only when the promise is not kept.

```
about  keeps the weather page fresh
runs   weather.apx Lisbon
keeps  page weather.txt newer than 1 hour
rises  always
needs  clock
```

| Line | Meaning | Without it |
| --- | --- | --- |
| `runs PROGRAM WORDS` | the program, found beside the page, then in `tools`, then in other constellations, then among the bundled programs; `.apx` and `.exe` can be left out | required |
| `keeps running` | the program itself must stay | this one |
| `keeps page P says "TEXT"` | the program must stay, and must have written TEXT into P since it started | |
| `keeps page P exists` | P must be there; the program may end | |
| `keeps page P newer than 10 minutes` | P must be fresh; the program may end | |
| `rises always` | whenever the promise is not kept | this one |
| `rises every 2 hours` · `rises page P changes` · `rises asked` | only at that time, and only for a program that may end | |
| `needs NAMES` | wait until these moons are full | |
| `about TEXT` | a note for you | |

P is the name of a thing in the same constellation. Words with spaces go in quotation marks. Times are seconds, minutes,
hours or days.

## Phases

`moons` on the Desk shows them all, and the signs change while you look.

| Sign | Phase | Meaning |
| --- | --- | --- |
| ○ | new | not up: at rest, not asked yet, or waiting a moment after a fall |
| ◐ | waxing | started, the promise is not kept yet |
| ● | full | the promise is kept |
| ◑ | eclipsed | the promise is broken or a needed moon is not full; the reason is shown |
| × | fallen | five falls in a row, or a page that makes no sense; it stays down until you wake it or change the page |

`2` opens a moon: its phase with the reason, its page, and the end of its diary. `2 rest` and `2 wake` do what they say, and
`edit 2` changes the page. A changed page takes effect within two seconds.

Everything the program says goes into `NAME.diary` beside the page, with the changes of phase and their times.

## What happens when something goes wrong

- A program that crashes, ends with a status other than 0, or ends without keeping its promise has fallen. It is tried again
  after 1, 2, 4 and 8 seconds. After the fifth fall in a row the moon stays down. A minute of life forgives earlier falls.
- A program that has not kept its promise after 30 seconds is stopped, and that is a fall too.
- When a needed moon goes down, the ones that need it are eclipsed. They are not stopped.
- If the keeper itself crashes, the kernel starts it again. Its programs end with it and rise anew, so there are never two.

## How it is built

The keeper is an ordinary ring-3 program in Rust, `rust/moons`. `sky.rs` holds the rules and touches nothing but a small
trait, so the tests run it on the build machine with invented clocks, pages and falls. The kernel starts it once a disk is
there and gives it the disk, the bundled programs and one channel. Phases come back through that channel to the Desk
(`moon_table.cpp`). A moon's program gets its own constellation as its working folder, the folder it was found in, and one
stream for what it says. It gets no handle to the rest of the disk.

## Limits

- At most 12 moons. Further ones are shown as fallen, with that reason.
- A disk is needed; without one nothing rises.
- `rest` lasts until the computer starts again. To keep a moon down, throw it away or say `rises asked`.
- Stopping is a kill. The program is not told first, so it should write its pages in one go.
- `needs` waits for phases, not for time: two moons that need each other both stay eclipsed.
- A diary holds 64 KiB; the older half goes first.
- Windows, Linux and macOS programs work as moons as far as their hosts carry them. They have no keyboard.
