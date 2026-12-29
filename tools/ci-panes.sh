#!/bin/sh
set -eu

CORES="${1:-2}"
ACCEL="${ACCEL:-tcg}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
LINE_ISO="${LINE_ISO:-build/aphelion-shell.iso}"
STELLARFS="${STELLARFS:-build/stellarfs}"
PROGRAMS="${PROGRAMS:-build/rust}"
JOBS="${JOBS:-3}"
case "$ACCEL" in
    tcg) SESSIONS="${SESSIONS:-windows fall panic windows-card fall-card panic-card touch moth}" ;;
    kvm) SESSIONS="${SESSIONS:-windows fall panic windows-card fall-card panic-card touch moth moth-card speed speed-card}" ;;
    *) echo "unknown ACCEL: $ACCEL (tcg or kvm)" >&2; exit 2 ;;
esac
export CORES ACCEL LOG_DIR LINE_ISO
DIR="$(mktemp -d)"
trap 'rm -rf "$DIR"' EXIT
mkdir -p "$LOG_DIR"

fs() { "$STELLARFS" "$@" >"$DIR/fs.log" 2>&1 || { cat "$DIR/fs.log"; exit 1; }; }
truncate -s 64M "$DIR/disk.img"
fs mkfs "$DIR/disk.img"
fs mkdir "$DIR/disk.img" /r
for program in swatch moth; do fs put "$DIR/disk.img" "/r/$program.apx" "$PROGRAMS/$program.apx"; done
python3 -I "$(dirname "$0")/touchtable.py" "$DIR/touch.aml"

cat > "$DIR/drive.py" <<'PY'
import json, os, re, shutil, socket, subprocess, sys, time

session, directory, disk = sys.argv[1], sys.argv[2], sys.argv[3]
accel, cores, logs = os.environ["ACCEL"], os.environ["CORES"], os.environ["LOG_DIR"]
log_path = os.path.join(logs, "panes-%s-%s-%s.log" % (session, accel, cores))
slow = accel == "tcg"
deadline = time.time() + (420 if slow else 150)
transcript = bytearray()
name, _, card = session.partition("-")
W, H = (1920, 1080) if name == "speed" else (1024, 768)


def finish(reason=None):
    with open(log_path, "wb") as f:
        f.write(transcript)
    try:
        if reason:
            shoot("wrong")
        proc.kill()
        proc.wait()
    except NameError:
        pass
    if reason:
        tail = transcript.decode("utf-8", "replace").replace("\r", "")[-2500:]
        print("FAIL (panes %s): %s\n%s" % (session, reason, tail))
        sys.exit(1)


def connect(path):
    while time.time() < deadline:
        s = socket.socket(socket.AF_UNIX)
        try:
            s.connect(path)
            return s
        except OSError:
            s.close()
            time.sleep(0.1)
    sys.exit("QEMU never opened " + path)


mine = os.path.join(directory, "disk.img")
shutil.copy(disk, mine)
cpu = ["-enable-kvm", "-cpu", "host,+invtsc"] if accel == "kvm" else ["-cpu", "max"]
serial_path, qmp_path = os.path.join(directory, "serial"), os.path.join(directory, "qmp")
proc = subprocess.Popen(["qemu-system-x86_64", "-M", "q35", *cpu, "-m", "768M", "-smp", cores, "-display", "none", "-no-reboot", "-vga", "none",
                         "-device", "%s,edid=on,xres=%d,yres=%d" % ("virtio-vga" if card else "VGA", W, H), "-serial", "unix:%s,server=on,wait=off" % serial_path, "-qmp", "unix:%s,server=on,wait=off" % qmp_path,
                         "-cdrom", os.environ["LINE_ISO"], "-boot", "d", "-drive", "file=%s,if=none,id=d0,format=raw" % mine, "-device", "virtio-blk-pci,drive=d0",
                         "-device", "qemu-xhci,id=xhci", "-device", "usb-tablet,bus=xhci.0", "-device", "usb-kbd,bus=xhci.0",
                         *(["-acpitable", "file=" + os.path.join(sys.argv[4], "touch.aml")] if name == "touch" else [])],
                        stdout=subprocess.DEVNULL, stderr=open(os.path.join(directory, "err"), "wb"))
serial = connect(serial_path)
serial.setblocking(False)
qmp = connect(qmp_path).makefile("rw")
qmp.readline()


def tell(command, **arguments):
    qmp.write(json.dumps({"execute": command, "arguments": arguments}) + "\n")
    qmp.flush()
    while True:
        answer = json.loads(qmp.readline())
        if "return" in answer:
            return answer["return"]
        if "error" in answer:
            raise SystemExit("QEMU refused %s: %s" % (command, answer["error"]["desc"]))


tell("qmp_capabilities")


def pump(seconds):
    end = time.time() + seconds
    while True:
        try:
            data = serial.recv(65536)
            if not data:
                finish("the machine stopped")
            transcript.extend(data)
            if name != "panic" and b"UNHANDLED INTERRUPT" in transcript[-len(data) - 40:]:
                time.sleep(0.5)
                finish("the kernel fell")
        except BlockingIOError:
            if time.time() >= end:
                return
            time.sleep(0.005)


def plain(since):
    return re.sub(rb"\x1b\[[0-9;?]*[A-Za-z]", b"", bytes(transcript[since:])).decode("utf-8", "replace").replace("\r", "")


def expect(pattern, what, since, wait=20):
    end = min(time.time() + wait * (4 if slow else 1), deadline)
    while time.time() < end:
        m = re.search(pattern, plain(since))
        if m:
            return m
        pump(0.05)
    finish("expected " + what)


class Shot:
    def __init__(self, path):
        with open(path, "rb") as f:
            data = f.read()
        head = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", data)
        self.w, self.h, self.data = int(head[1]), int(head[2]), data[head.end():]

    def at(self, x, y):
        i = (y * self.w + x) * 3
        return self.data[i] << 16 | self.data[i + 1] << 8 | self.data[i + 2]


def shoot(name="now"):
    path = os.path.join(logs if name == "wrong" or os.environ.get("KEEP") else directory, "panes-%s-%s.ppm" % (session, name))
    tell("screendump", filename=os.path.abspath(path))
    return Shot(path)


def until(test, what, wait=10):
    end = min(time.time() + wait * (4 if slow else 1), deadline)
    while True:
        shot = shoot()
        if test(shot):
            return shot
        if time.time() > end:
            finish("expected on the screen: " + what)
        pump(0.05)


def event(*events):
    tell("input-send-event", events=list(events))


def to(x, y):
    event({"type": "abs", "data": {"axis": "x", "value": (x * 32768 + 16384) // W}}, {"type": "abs", "data": {"axis": "y", "value": (y * 32768 + 16384) // H}})


def button(down, which="left"):
    event({"type": "btn", "data": {"down": down, "button": which}})


def click(x, y, which="left"):
    to(x, y)
    pump(0.05)
    button(True, which)
    pump(0.05)
    button(False, which)


def drag(a, b, steps=20, pause=0.02):
    to(*a)
    pump(0.05)
    button(True)
    for i in range(1, steps + 1):
        to(a[0] + (b[0] - a[0]) * i // steps, a[1] + (b[1] - a[1]) * i // steps)
        pump(pause)
    button(False)


def keys(*names):
    for n in names:
        event({"type": "key", "data": {"down": True, "key": {"type": "qcode", "data": n}}})
        pump(0.03)
    for n in reversed(names):
        event({"type": "key", "data": {"down": False, "key": {"type": "qcode", "data": n}}})
        pump(0.03)


def line(text):
    since = len(transcript)
    serial.setblocking(True)
    serial.sendall(text.encode() + b"\r")
    serial.setblocking(False)
    return since


def is_text(shot):
    return all(shot.at(3, y) == 0x0A0A14 for y in range(0, H, 5))


COLOURS = [0x2F6F4F, 0x6F2F4F, 0x2F4F7F, 0x7F5F2F, 0x4F2F7F, 0x2F7F7F]


def like(a, b, far):
    return all(abs((a >> k & 255) - (b >> k & 255)) <= far for k in (0, 8, 16))


def body(shot, colour, far=0):
    corners = [(x, y) for y in range(0, shot.h, 4) for x in range(0, shot.w, 4) if all(like(shot.at(min(x + i, shot.w - 1), min(y + j, shot.h - 1)), colour, far) for i, j in ((0, 0), (8, 0), (0, 8)))]
    if not corners:
        return None
    xs, ys = [c[0] for c in corners], [c[1] for c in corners]
    return min(xs), min(ys), max(xs), max(ys)


expect(r"\[usb\] ready: 1 keyboard\(s\), 1 pointer\(s\)", "a keyboard and a pointer", 0, 25)
expect(r"▸", "the shell's prompt", 0, 10)
if card:
    expect(r"\[glass\] virtio graphics card, MSI-X", "the graphics card", 0, 1)
since = line("go disk:/r")
pump(0.5)
exec(compile(open(os.path.join(sys.argv[4], name + ".py")).read(), name + ".py", "exec"))
finish()
print("ok (panes %s, %s, %s core(s))" % (session, accel, cores))
PY

cat > "$DIR/windows.py" <<'PY'
FIRST, SECOND = COLOURS[:2]
text = shoot("text")
to(100, 700)
since = line("run swatch.apx 2")
expect(r"swatch 2: in front", "both windows open", since)
shot = until(lambda s: body(s, SECOND) and body(s, SECOND)[2] - body(s, SECOND)[0] > 340, "the second window in front of the first")
pump(0.4)
shot = shoot("open")
x, y = body(shot, SECOND)[:2]
below = body(shot, FIRST, 40)
if below is None or not (below[0] < x and below[1] < y):
    finish("the first window is not behind the second one")

click(x + 40, y + 100)
m = expect(r"swatch 2: button 1 Down 1 at (\d+) (\d+)\n(?:.*\n)*?swatch 2: button 1 Up 1", "a click reaches the window", since)
left, top = x + 40 - int(m[1]), y + 100 - int(m[2])
until(lambda s: s.at(x + 40 - 3, y + 100) == 0xFFD166 or s.at(x + 40, y + 100 - 3) == 0xFFD166, "the mark the program draws where it was clicked")
keys("a")
expect(r"swatch 2: key 0x4 Down a\nswatch 2: key 0x4 Up -", "a key goes down and comes up", since)
button(True, "wheel-down")
button(False, "wheel-down")
expect(r"swatch 2: rolled 60\n", "one notch of the wheel", since)
if "swatch 1: key" in plain(since) or "swatch 1: button" in plain(since):
    finish("the window behind felt something that was not meant for it")

drag((left + 60, top - 20), (left + 260, top + 80))
shot = until(lambda s: s.at(left + 200 + 300, top + 100 + 200) == SECOND and not like(s.at(left + 6, top + 235), SECOND, 20), "the window where it was dragged to")
left, top = left + 200, top + 100
drag((left + 361, top + 241), (left + 421, top + 291))
expect(r"swatch 2: size 420 290 at 100", "the window's new size", since)
until(lambda s: s.at(left + 418, top + 150) == SECOND, "the window drawn in its new size")

shot = shoot("moved")
bx, by = body(shot, FIRST, 40)[:2]
click(bx + 10, by + 60)
expect(r"swatch 1: in front", "a click brings the window behind to the front", since)
expect(r"swatch 2: behind", "the other one learns that it is behind", since)
event({"type": "key", "data": {"down": True, "key": {"type": "qcode", "data": "alt"}}})
pump(0.05)
keys("tab")
until(lambda s: s.at(W // 2 - 225, H // 2) != text.at(W // 2 - 225, H // 2) and any(s.at(x, H // 2 + 81) == 0x6EA8FF or s.at(x, H // 2 + 87) == 0x6EA8FF for x in range(0, W)), "the list of windows")
shoot("list")
event({"type": "key", "data": {"down": False, "key": {"type": "qcode", "data": "alt"}}})
since = len(transcript) - 200
expect(r"swatch 2: in front", "the list chooses the other window", since)

drag((left + 60, top - 20), (512, 0))
expect(r"swatch 2: size 1024 730 at 100", "a window dragged to the top fills the screen", since)
until(lambda s: s.at(5, 700) == SECOND and s.at(1019, 60) == SECOND, "the window all over the screen")
shoot("whole")
click(W - 20, 19)
expect(r"swatch 2: closing", "the cross asks the program to close", since)
until(lambda s: body(s, SECOND) is None, "the closed window gone")
keys("alt", "f4")
expect(r"swatch 1: closing\n(?:.*\n)*?every swatch is closed", "the last window closes by keys", since)
expect(r"\[cornea\] \d+ frames, \d+ late", "Cornea ends when nobody needs it", since)
until(is_text, "the text screen again, as it was")
since = len(transcript)
for key in ("u", "s", "b", "ret"):
    keys(key)
expect(r"(?i)xhci", "the keys write on the text screen again", since)
PY

cat > "$DIR/fall.py" <<'PY'
FIRST, SECOND, THIRD = COLOURS[:3]
text = shoot("text")
to(100, 700)
since = line("run swatch.apx 3")
expect(r"swatch 3: in front", "three windows open", since)
until(lambda s: body(s, THIRD), "the third window")
pump(0.4)
x, y = body(shoot(), THIRD)[:2]
drag((x + 60, y - 20), (x - 140, y + 100))
click(100, 700)
pump(0.5)
was = shoot("was")
for round in range(3):
    since = len(transcript)
    keys("ctrl", "alt", "esc")
    expect(r"\[cornea\] the keeper ended", "the keys that take Cornea away", since)
    until(is_text, "the text screen while Cornea is away")
    keys("ctrl", "alt", "esc")
    expect(r"\[cornea\] drawing on", "Cornea again", since)
    to(100, 700)
    until(lambda s: s.data == was.data, "every window back in its place, pixel by pixel")
    if round == 1:
        keys("b")
        expect(r"swatch 3: key 0x5 Down b", "keys reach the front window again", since)
since = len(transcript)
keys("p")
expect(r"panicked|on purpose", "a program that falls", since)
expect(r"\[cornea\] \d+ frames", "its windows are gone and Cornea ends", since)
until(is_text, "the text screen after the fall")
PY

cat > "$DIR/panic.py" <<'PY'
to(100, 700)
since = line("run swatch.apx 2")
expect(r"swatch 2: in front", "both windows open", since)
until(lambda s: body(s, COLOURS[1]), "the second window")
tell("inject-nmi")
expect(r"UNHANDLED INTERRUPT: NMI", "the kernel's last words on the line", since)
until(lambda s: is_text(s) and any(s.at(x, y) == 0xFF4040 for y in range(H) for x in range(0, 300)), "the kernel's last words on the screen, with no window left")
pump(0.5)
if not is_text(shoot("panic")):
    finish("something drew over the kernel's last words")
PY

cat > "$DIR/touch.py" <<'PY'
expect(r"\[sextant\] read 2 tables with \d+ names, 0 pieces left out: 1 device\(s\) to touch", "the touchpad the tables tell of", 0)
expect(r"\[touch\] TEST0001 on I2C: its bus controller does not answer", "the driver tries it, and QEMU has no such bus", 0)
expect(r"\[touch\] TEST0001 is given up", "it does not try for ever", 0)
since = line("run swatch.apx 1")
expect(r"swatch 1: in front", "windows work all the same", since)
PY

cat > "$DIR/moth.py" <<'PY'
to(100, 700)
rounds = 1500 if slow else 6000
seeds = (1,) if slow else (1, 2, 3)
for seed in seeds:
    since = line("run moth.apx %d %d" % (rounds, seed))
    m = expect(r"moth: asked for (\d+) windows, was sent away (\d+) times, its good window is (well|LOST)", "the moth to tire", since, 60)
    if m[3] != "well" or int(m[1]) < 50 or int(m[2]) < 20:
        finish("the good window did not come through: " + m[0])
    until(lambda s: body(s, 0x7F5F2F), "the good window, drawn after all the nonsense")
    keys("alt", "f4")
    expect(r"moth: gone", "the good window hears that it is to close", since)
    m = expect(r"\[cornea\] \d+ frames", "Cornea ends in good order", since)
    if len(re.findall(r"\[cornea\] drawing on", plain(since))) != 1 or "the keeper ended" in plain(since):
        finish("Cornea fell")
until(is_text, "the text screen after it")
PY

cat > "$DIR/speed.py" <<'PY'
to(100, 900)
since = line("run swatch.apx 2")
expect(r"swatch 2: in front", "both windows open", since)
until(lambda s: body(s, COLOURS[1]), "the second window")
pump(0.4)
x, y = body(shoot(), COLOURS[1])[:2]
to(x + 60, y - 20)
pump(0.1)
button(True)
begun = time.time()
n = 0
while time.time() - begun < 6:
    n += 1
    turn = n / 60
    to(int(900 + 500 * __import__("math").sin(turn)), int(500 + 300 * __import__("math").sin(turn * 1.7)))
    pump(0.003)
spent = time.time() - begun
button(False)
keys("alt", "f4")
expect(r"swatch 2: closing", "the moved window closes", since)
keys("alt", "f4")
m = expect(r"\[cornea\] (\d+) frames, (\d+) late; drawing one took (\d+) us on average and (\d+) us at most", "the count of frames", since)
frames, late, mean, most = map(int, m.groups())
print("moving a window for %.1f s at %dx%d: %d frames, %d late, %d us each on average, %d us at most" % (spent, W, H, frames, late, mean, most))
if frames < 57 * spent or late > frames // 20:
    finish("a window does not move at 60 frames a second")
PY

n=0
for s in $SESSIONS; do
    mkdir "$DIR/$s"
    ( python3 -I "$DIR/drive.py" "$s" "$DIR/$s" "$DIR/disk.img" "$DIR" > "$DIR/$s.out" 2>&1 || echo "$s" >> "$DIR/failed" ) &
    n=$((n + 1))
    [ $((n % JOBS)) -ne 0 ] || wait
done
wait
for s in $SESSIONS; do cat "$DIR/$s.out"; done
[ ! -e "$DIR/failed" ]
