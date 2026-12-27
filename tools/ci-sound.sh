#!/bin/sh
set -eu

CORES="${1:-2}"
WANTED="${2:-all}"
ISO="${ISO:-build/aphelion-desk.iso}"
STELLARFS="${STELLARFS:-build/stellarfs}"
HECKLER="${HECKLER:-build/rust/heckler.apx}"
ACCEL="${ACCEL:-tcg}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
case "$ACCEL" in tcg) JOBS="${JOBS:-3}" ;; kvm) JOBS="${JOBS:-7}" ;; *) echo "unknown ACCEL: $ACCEL (tcg or kvm)" >&2; exit 2 ;; esac
for f in "$ISO" "$STELLARFS" "$HECKLER"; do [ -e "$f" ] || { echo "$f is missing: run make iso, make stellarfs and make rust" >&2; exit 2; }; done

mkdir -p "$LOG_DIR"
DIR="$(mktemp -d)"
trap 'if [ -n "${KEEP:-}" ]; then echo "kept: $DIR"; else rm -rf "$DIR"; fi' EXIT

gcc -O2 -w -static tools/linux-samples/dsp.c -o "$DIR/dsp"
case "$WANTED" in all | *linux32*) gcc -m32 -march=x86-64 -O2 -w -static tools/linux-samples/dsp.c -o "$DIR/dsp32" ;; esac

cat >"$DIR/session.py" <<'PY'
import array, math, os, random, re, select, shutil, socket, struct, subprocess, sys, time, wave

name, root, iso, stellarfs, heckler, accel, cores = sys.argv[1:8]
here = os.path.join(root, name)
os.makedirs(here)
ROWS, COLS = 100, 240
exec(open("tools/glass.py").read())
slow = 1 if accel == "kvm" else 4
at = lambda n: os.path.join(here, n)
results = []


def check(good, what):
    results.append(good)
    print(f"{'ok   ' if good else 'FAIL '} {name}: {what}", flush=True)
    return good


def noise(path, frames, seed, most=20000):
    dice = random.Random(seed)
    values = [dice.randint(1, most) * dice.choice((1, -1)) for _ in range(frames * 2)]
    f = wave.open(path, "wb")
    f.setparams((2, 2, 48000, frames, "NONE", ""))
    f.writeframes(struct.pack(f"<{len(values)}h", *values))
    f.close()
    return values


def windows_noise(seed, count):
    out = []
    for _ in range(count):
        seed = (seed * 1664525 + 1013904223) & 0xFFFFFFFF
        out.append(((seed >> 16) % 20000 + 1) * (1 if seed & 0x8000 else -1))
    return out


def tone(path, rate, channels, width, hertz, seconds):
    f = wave.open(path, "wb")
    f.setparams((channels, width, rate, 0, "NONE", ""))
    top = (1 << (8 * width - 1)) * 0.3
    out = bytearray()
    for n in range(int(rate * seconds)):
        v = int(top * math.sin(2 * math.pi * hertz * n / rate))
        out += (v + 128 if width == 1 else v).to_bytes(width, "little", signed=width > 1) * channels
    f.writeframes(bytes(out))
    f.close()


class Machine:
    def __init__(self, files, sound, env={}):
        with open(at("list"), "w") as f:
            f.writelines(f"/{n}\t{p}\n" for n, p in files)
        subprocess.run(["truncate", "-s", "64M", at("disk")], check=True)
        for c in (["mkfs", at("disk")], ["load", at("disk"), at("list")]):
            subprocess.run([stellarfs, *c], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.log, self.glass = bytearray(), Glass()
        fast = ["-enable-kvm", "-cpu", "host,+invtsc"] if accel == "kvm" else ["-cpu", "max"]
        self.qemu = subprocess.Popen(["qemu-system-x86_64", "-M", "q35", *fast, "-m", "256M", "-smp", cores, "-cdrom", iso, "-display", "none", "-no-reboot",
                                      "-drive", f"file={at('disk')},format=raw,if=none,id=d", "-device", "nvme,serial=a,drive=d", *sound,
                                      "-serial", f"unix:{at('s')},server=on,wait=off", "-monitor", f"unix:{at('m')},server=on,wait=off"],
                                     env={**os.environ, **env}, stdout=subprocess.DEVNULL, stderr=open(at("err"), "w"))
        self.serial, self.monitor = self.reach("s"), self.reach("m")

    def reach(self, n):
        for _ in range(200):
            s = socket.socket(socket.AF_UNIX)
            try:
                s.connect(at(n))
                s.setblocking(False)
                return s
            except OSError:
                time.sleep(0.05)
        sys.exit(f"FAIL  {name}: QEMU did not start: {open(at('err')).read()}")

    def watch(self, seconds, until=None):
        end = time.time() + seconds
        while time.time() < end:
            if until and re.search(until, self.glass.show()):
                return True
            if select.select([self.serial], [], [], 0.05)[0]:
                b = self.serial.recv(65536)
                if not b:
                    return False
                self.log.extend(b)
                self.glass.feed(b)
        return False

    def say(self, text, until, what, wait=10):
        self.serial.sendall(text.encode() + b"\r")
        return self.see(until, what, wait)

    def see(self, until, what, wait=10):
        good = check(self.watch(wait * slow, until), what)
        if not good:
            print(self.glass.show())
        return good

    def leave(self):
        self.monitor.sendall(b"quit\n")
        self.qemu.wait(20)
        text = self.log.decode("utf-8", "replace")
        check("panic" not in text and "FATAL" not in text and "chorus] the keeper" not in text, "the kernel and the chorus stayed healthy")


def heard():
    raw = open(at("out.wav"), "rb").read()[44:]
    a = array.array("h")
    a.frombytes(raw[: len(raw) // 4 * 4])
    return a


def scaled(values, gain):
    whole = lambda v: int(v - 0.5) if v < 0 else int(v + 0.5)
    return [whole(v * gain) for v in values]


def find(out, want, start=0):
    head = want[:8]
    for i in range(start, len(out) - len(want) + 2, 2):
        if all(abs(out[i + k] - head[k]) <= 1 for k in range(8)):
            wrong = sum(1 for k in range(len(want)) if abs(out[i + k] - want[k]) > 1)
            return i + len(want), wrong
    return -1, len(want)


def spectrum(out, start, frames, hertz):
    a = b = whole = 0.0
    for n in range(frames):
        v = out[(start + n) * 2]
        a += v * math.cos(2 * math.pi * hertz * n / 48000)
        b += v * math.sin(2 * math.pi * hertz * n / 48000)
        whole += v * v
    return 2 * (a * a + b * b) / frames / whole if whole else 0.0


WAV = ["-audiodev", f"wav,id=a,path={at('out.wav')},out.frequency=48000,out.channels=2,out.format=s16", "-device", "ich9-intel-hda", "-device", "hda-duplex,audiodev=a"]
UP = "Aphelion"
QUIET = r"◆ Aphelion +\d\d:\d\d"
LEVEL = {7: 0.3548, 10: 1.0}

if name == "exact":
    song = noise(at("song.wav"), 48000 * 2, 1)
    whole = open(at("song.wav"), "rb").read()
    open(at("song.wav"), "wb").write(whole[:12] + b"LIST" + struct.pack("<I", 100001) + bytes(100002) + whole[12:])
    m = Machine([("song.wav", at("song.wav")), ("page.txt", "Makefile")], WAV)
    m.see("song.wav", "the desk is up", 30)
    m.say("song.wav", "[▁-█]+ song.wav, 0:02", "a song plays while the desk stays usable")
    m.say("page.txt", "TARGET|KDIR", "a page opens while the song plays")
    m.serial.sendall(b"\x1b")
    m.see(QUIET, "the song ends by itself")
    for n in (8, 9, 10):
        m.say("louder", f"loudness {n} of 10", f"louder makes it {n}")
    m.say("louder", "does not get louder", "ten is the most")
    m.watch(3)
    m.say("song.wav", "[▁-█]+ song.wav", "the song plays again")
    m.see(QUIET, "and ends again")
    m.watch(1.5)
    m.leave()
    out = heard()
    end, wrong = find(out, scaled(song, LEVEL[7]))
    check(wrong == 0, f"at loudness 7 every one of {len(song)} samples is right ({wrong} wrong)")
    end, wrong = find(out, song, max(end, 0))
    check(wrong == 0, f"at loudness 10 every one of {len(song)} samples is the file's own ({wrong} wrong)")
    check(end > 0 and not any(out[end:]), "silence follows")
elif name == "heckled":
    song = noise(at("song.wav"), 48000 * 9, 2)
    m = Machine([("song.wav", at("song.wav")), ("heckler.apx", heckler)], WAV)
    m.see("song.wav", "the desk is up", 30)
    m.say("song.wav", "[▁-█]+ song.wav, 0:09", "a long song starts")
    m.say("heckler.apx", "the heckler gives up|THE HECKLER WON", "the heckler has had its say", 25)
    said = m.glass.show()
    check("WRONG" not in said and "HECKLER WON" not in said, "nothing it did got through")
    if "WRONG" in said:
        print(said)
    m.serial.sendall(b"\r")
    m.see(QUIET, "the song ends by itself", 15)
    m.watch(1.5)
    m.leave()
    end, wrong = find(heard(), scaled(song, LEVEL[7]))
    check(wrong == 0, f"every one of {len(song)} samples of the song is right ({wrong} wrong)")
elif name == "forms":
    kinds = [("a.wav", 44100, 1, 2, 1000), ("b.wav", 22050, 2, 1, 700), ("c.wav", 96000, 2, 3, 2000), ("d.wav", 8000, 1, 4, 500)]
    for n, *rest in kinds:
        tone(at(n), *rest, 0.6)
    open(at("e.tune"), "w").write("pace 100\nthe only note\nflute: a\n")
    open(at("f.tune"), "w").write("bell: c h\n")
    open(at("g.tune"), "w").write("pace 60\na long note\nflute: a" + " -" * 19 + "\n")
    m = Machine([(n, at(n)) for n in ("a.wav", "b.wav", "c.wav", "d.wav", "e.tune", "f.tune", "g.tune")], WAV)
    m.see("a.wav", "the desk is up", 30)
    for n, *_ in kinds:
        m.say(n, f"[▁-█]+ {n}", f"{n} plays")
        m.see(QUIET, f"{n} ends")
    m.say("e.tune", "[▁-█]+ the only note", "a tune plays and its words are shown")
    m.see(QUIET, "the tune ends")
    m.say("f.tune", 'line 1: "h" is not something I can play', "a mistake in a tune is explained")
    m.say("g.tune", "a long note", "a tune of twenty seconds starts")
    m.say("hush", "hushed", "hush ends it")
    m.see(QUIET, "it is quiet")
    m.watch(1.5)
    m.leave()
    out = heard()
    loud = [i for i in range(0, len(out) // 2, 240) if any(abs(v) > 40 for v in out[i * 2 : i * 2 + 480])]
    starts = [i for k, i in enumerate(loud) if k == 0 or i - loud[k - 1] > 240 * 5]
    for (n, *_, hertz), start in zip(kinds + [("e.tune", 440)], starts):
        part = spectrum(out, start + 4800, 14400, hertz)
        check(part > 0.85, f"{n} sounds at {hertz} hertz ({part:.2f} of it)")
    check(len(starts) == 6, f"six sounds came out ({len(starts)})")
    check(loud[-1] - starts[-1] < 48000 * 10, f"hush cut the last one off after {(loud[-1] - starts[-1]) / 48000:.1f} seconds")
elif name in ("windows", "narrow", "linux", "linux32"):
    file, word, path, parts = {
        "windows": ("song.exe", "song", "tools/pe-samples/bin/song.exe", (("three pieces in a row", 1, 57600, 1), ("a loop of twenty rounds", 5, 960, 20), ("a wave file", 77, 19200, 1))),
        "narrow": ("song32.exe", "song", "tools/pe-samples/bin32/song.exe", (("three pieces in a row", 1, 57600, 1), ("a loop of twenty rounds", 5, 960, 20), ("a wave file", 77, 19200, 1))),
        "linux": ("dsp", "dsp", os.path.join(root, "dsp"), (("a second in odd pieces", 11, 96000, 1), ("what a child plays", 22, 19200, 1), ("what is left at the end of the program", 33, 19200, 1))),
        "linux32": ("dsp32", "dsp", os.path.join(root, "dsp32"), (("a second in odd pieces", 11, 96000, 1), ("what a child plays", 22, 19200, 1), ("what is left at the end of the program", 33, 19200, 1))),
    }[name]
    what = {"windows": "Windows", "narrow": "32-bit Windows", "linux": "Linux", "linux32": "32-bit Linux"}[name]
    m = Machine([(file, path)], WAV)
    m.see(file, "the desk is up", 30)
    m.say(file, word + r" done failures=\d+", f"a {what} program that plays sound runs to its end", 25)
    said = m.glass.show()
    if not check(word + " done failures=0" in said and "FAIL" not in said, "and is content with all it saw"):
        print(said)
    m.serial.sendall(b"\r")
    m.see(QUIET, "nothing of it is left playing")
    m.watch(1.5)
    m.leave()
    out, end = heard(), 0
    for what, seed, count, times in parts:
        end, wrong = find(out, scaled(windows_noise(seed, count) * times, LEVEL[7]), max(end, 0))
        check(wrong == 0, f"{what}: every sample is right ({wrong} wrong)")
elif name == "record":
    voice = [v for n in range(48000 * 30) for v in (1 + n % 30000, -1 - (n * 7) % 30000)]
    with open(at("voice.raw"), "wb") as f:
        f.write(struct.pack(f"<{len(voice)}h", *voice))
    with open(at("asound.conf"), "w") as f:
        f.write('pcm.!default { type null }\nctl.!default { type null }\npcm.nowhere { type null }\n'
                f'pcm.voice {{ type file\n slave.pcm "nowhere"\n file "/dev/null"\n infile "{at("voice.raw")}"\n format raw }}\n')
    known = "alsa" in subprocess.run(["qemu-system-x86_64", "-audiodev", "help"], capture_output=True, text=True).stdout.split()
    backend = "alsa,id=a,in.dev=voice,out.dev=nowhere,in.frequency=48000,in.channels=2,in.format=s16" if known else "none,id=a"
    m = Machine([("page.txt", "Makefile")], ["-audiodev", backend, "-device", "ich9-intel-hda", "-device", "hda-duplex,audiodev=a"], {"ALSA_CONFIG_PATH": at("asound.conf")})
    m.see("page.txt", "the desk is up", 30)
    for n in ("idea.wav", "idea 2.wav"):
        m.say("record idea", "● listening", "the top line says that the microphone listens")
        m.watch(1.5)
        m.say("hush", f"{n} is on the desk", f"hush keeps {n}")
        m.see(f"◆ +{n}", "it appears by itself")
    m.leave()
    for n in ("idea.wav", "idea 2.wav"):
        with open(at("got.wav"), "wb") as f:
            subprocess.run([stellarfs, "cat", at("disk"), "/" + n], check=True, stdout=f, stderr=subprocess.DEVNULL)
        w = wave.open(at("got.wav"))
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        check(w.getparams()[:3] == (2, 2, 48000) and len(a) > 48000, f"{n} holds {len(a) // 2 / 48000:.1f} seconds")
        frames = list(zip(a[::2], a[1::2]))
        while known and frames and frames[0] == (0, 0):
            frames.pop(0)
        if known:
            first = next((k for k in range(30000 * 7) if voice[2 * k : 2 * k + 2] == list(frames[0])), -1) if frames else -1
            good = first >= 0 and all(l == 1 + (first + k) % 30000 for k, (l, _) in enumerate(frames)) and all(r == -1 - ((l - 1) * 7) % 30000 for l, r in frames)
            check(good, f"{n} is what the microphone gave, without a hole")
        else:
            print(f"note  {name}: this QEMU has no ALSA, so what was recorded could only be measured, not compared")
elif name == "mute":
    tone(at("a.wav"), 48000, 2, 2, 440, 0.2)
    m = Machine([("a.wav", at("a.wav")), ("song.exe", "tools/pe-samples/bin/song.exe"), ("dsp", os.path.join(root, "dsp"))], [])
    m.see("a.wav", "the desk is up", 30)
    for line in ("a.wav", "louder", "hush", "record idea"):
        m.say(line, "this computer has no sound", f"{line}: the desk says there is no sound")
        m.say("home", QUIET, "and goes on")
    for file, word in (("song.exe", "song"), ("dsp", "dsp")):
        m.say(file, word + " without a speaker failures=0", f"{file} is told so too")
        m.serial.sendall(b"\r")
    m.leave()
sys.exit(0 if all(results) else 1)
PY

case "$WANTED" in all) SESSIONS="exact heckled forms windows narrow linux linux32 record mute" ;; *) SESSIONS="$WANTED" ;; esac
export DIR ISO STELLARFS HECKLER ACCEL CORES
printf '%s\n' $SESSIONS | xargs -P "$JOBS" -I{} sh -c 'python3 "$DIR/session.py" {} "$DIR" "$ISO" "$STELLARFS" "$HECKLER" "$ACCEL" "$CORES" >"$DIR/{}.txt" 2>&1 || : >"$DIR/{}.bad"'
BAD=0
for s in $SESSIONS; do
    cat "$DIR/$s.txt"
    cp "$DIR/$s.txt" "$LOG_DIR/sound-$s-$ACCEL-$CORES.txt"
    [ ! -e "$DIR/$s.bad" ] || BAD=1
done
[ "$BAD" = 0 ] || { echo "FAIL: sound on Aphelion"; exit 1; }
echo "ok: what is played is heard, and what is heard is kept"
