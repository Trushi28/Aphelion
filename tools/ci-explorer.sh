#!/bin/sh
set -eu

CORES="${1:-2}"
ACCEL="${ACCEL:-tcg}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
ISO="${ISO:-build/aphelion-halo.iso}"
STELLARFS="${STELLARFS:-build/stellarfs}"
PICTURES="${PICTURES:-}"
case "$ACCEL" in tcg|kvm) ;; *) echo "unknown ACCEL: $ACCEL (tcg or kvm)" >&2; exit 2 ;; esac
export CORES ACCEL LOG_DIR ISO PICTURES
DIR="$(mktemp -d)"
trap 'rm -rf "$DIR"' EXIT
mkdir -p "$LOG_DIR"

printf 'The sea was calm at dawn.\nWe left the harbour at six.\n' > "$DIR/notes"
printf 'bread\nmilk\ncandles\n' > "$DIR/shopping"
printf 'first the boat, then the rest\n' > "$DIR/plan"
printf 'pace 240\nbell: c5 e5 g5\n' > "$DIR/bells"
fs() { "$STELLARFS" "$@" > "$DIR/fs.log" 2>&1 || { cat "$DIR/fs.log"; exit 1; }; }
truncate -s 64M "$DIR/disk.img"
fs mkfs "$DIR/disk.img"
fs mkdir "$DIR/disk.img" /trip
fs mkdir "$DIR/disk.img" /work
put() { fs put "$DIR/disk.img" "$1" "$2"; sleep 0.02; }
put /sunset.png rust/picture/samples/plain.png
put /work/bells.tune "$DIR/bells"
put "/notes from the sea.txt" "$DIR/notes"
put /shopping.txt "$DIR/shopping"
put /plan.txt "$DIR/plan"

cat > "$DIR/drive.py" <<'PY'
import json, os, re, shutil, socket, subprocess, sys, time

hand, directory = sys.argv[1], sys.argv[2]
accel, cores, logs, pictures = (os.environ[n] for n in ("ACCEL", "CORES", "LOG_DIR", "PICTURES"))
slow = 4 if accel == "tcg" else 1
deadline = time.time() + 90 * slow
transcript = bytearray()
W, H = 1280, 800
own = os.path.join(directory, hand)
os.makedirs(own)
serial_path, qmp_path, disk = (os.path.join(own, n) for n in ("serial", "qmp", "disk.img"))
shutil.copy(os.path.join(directory, "disk.img"), disk)
cpu = ["-enable-kvm", "-cpu", "host,+invtsc"] if accel == "kvm" else ["-cpu", "max"]
proc = subprocess.Popen(["qemu-system-x86_64", "-M", "q35", *cpu, "-m", "768M", "-smp", cores, "-display", "none", "-no-reboot", "-vga", "none",
                         "-device", "VGA,edid=on,xres=%d,yres=%d" % (W, H), "-serial", "unix:%s,server=on,wait=off" % serial_path, "-qmp", "unix:%s,server=on,wait=off" % qmp_path,
                         "-cdrom", os.environ["ISO"], "-boot", "d", "-drive", "file=%s,if=none,id=d0,format=raw" % disk, "-device", "virtio-blk-pci,drive=d0",
                         "-device", "qemu-xhci,id=xhci", "-device", "usb-tablet,bus=xhci.0", "-device", "usb-kbd,bus=xhci.0", "-nic", "none"],
                        stdout=subprocess.DEVNULL, stderr=open(os.path.join(own, "err"), "wb"))


def plain(since):
    return re.sub(rb"\x1b\[[0-9;?]*[A-Za-z]", b"", bytes(transcript[since:])).decode("utf-8", "replace").replace("\r", "")


def finish(reason=None):
    with open(os.path.join(logs, "explorer-%s-%s-%s.log" % (hand, accel, cores)), "wb") as f:
        f.write(transcript)
    if reason:
        try:
            picture("wrong", logs)
        except (OSError, ValueError, NameError):
            pass
    proc.kill()
    proc.wait()
    if reason:
        print("FAIL (explorer by %s): %s\n%s" % (hand, reason, "\n".join(l for l in plain(0).split("\n") if "[desk]" in l or "[halo]" in l)[-2500:]))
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
                return False
            transcript.extend(data)
        except BlockingIOError:
            if time.time() >= end:
                return True
            time.sleep(0.005)


def expect(pattern, what, since, wait=12):
    end = min(time.time() + wait * slow, deadline)
    while time.time() < end:
        if m := re.search(pattern, plain(since)):
            return m
        pump(0.05)
    finish("expected %s: %s" % (what, pattern))


def picture(name, where=pictures):
    if where:
        pump(0.4 * slow)
        tell("screendump", filename=os.path.abspath(os.path.join(where, "explorer-%s-%s.ppm" % (hand, name))))


def event(*events):
    tell("input-send-event", events=list(events))


def to(x, y):
    event({"type": "abs", "data": {"axis": "x", "value": (x * 32768 + 16384) // W}}, {"type": "abs", "data": {"axis": "y", "value": (y * 32768 + 16384) // H}})


def button(down, which="left"):
    event({"type": "btn", "data": {"down": down, "button": which}})


def click(at, which="left", times=1):
    to(*at)
    pump(0.1 * slow)
    for _ in range(times):
        button(True, which)
        pump(0.04)
        button(False, which)
        pump(0.06)
    pump(0.15 * slow)


def drag(a, b):
    to(*a)
    pump(0.1 * slow)
    button(True)
    for i in range(1, 11):
        to(a[0] + (b[0] - a[0]) * i // 10, a[1] + (b[1] - a[1]) * i // 10)
        pump(0.03 * slow)
    button(False)
    pump(0.15 * slow)


def keys(*names):
    for down, order in ((True, names), (False, names[::-1])):
        for n in order:
            event({"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": n}}})
            pump(0.02)


def write(text):
    for c in text:
        keys({" ": "spc", ".": "dot", "\n": "ret"}.get(c, c))


FILES, TURN_OFF = (384, 363), (896, 479)
BACK, CLOCK, NOW, OLDEST = (178, 85), (981, 85), (1064, 637), (310, 637)
SIDE = {"everything": 139, "trip": 203, "pages": 331, "gone": 491}
OPEN, AWAY, RESTORE, CLOSE = (965, 625), (1060, 625), (1060, 568), (1068, 130)
EMPTY = (700, 420)
thing = lambda n: (421 + 127 * ((n - 1) % 4), 170 + 128 * ((n - 1) // 4))
side = lambda name: (230, SIDE[name])


def choose(at, n):
    click(at, "right")
    click((at[0] + 60, at[1] + 18 + 32 * (n - 1)))


def rename():
    choose(thing(2), 3)
    write("groceries.txt\n")


JOB = [
    ("keep moment", "kept", lambda: choose(EMPTY, 7)),
    ("pages", None, lambda: click(side("pages"))),
    ("3 into trip", "put notes from the sea.txt into trip", lambda: drag(thing(3), side("trip"))),
    ("2 as groceries.txt", "called shopping.txt groceries.txt from now on", rename),
    ("1 away", "threw away plan.txt", lambda: (click(thing(1)), click(AWAY))),
    ("undo", "undone: threw away plan.txt", lambda: choose(EMPTY, 3)),
    ("everything", None, lambda: click(side("everything"))),
    ("sunset.png away", "threw away sunset.png", lambda: drag(thing(5), side("gone"))),
    ("moment 1", None, lambda: (click(CLOCK), drag(NOW, OLDEST))),
    ("sunset.png restore", "brought back sunset.png", lambda: (click(thing(5)), click(RESTORE))),
    ("now", None, lambda: drag(OLDEST, NOW)),
]

expect(r"\[halo\] \d+ things can be opened", "the things on the disk", 0, 40)
pump(0.3 * slow)
if hand == "mouse":
    click(FILES)
else:
    keys("meta_l")
    pump(0.3 * slow)
    write("files\n")
expect(r"\[desk\] is here with 5 things", "the Desk with the things of the disk", 0)
pump(0.6 * slow)
if hand == "keyboard":
    keys("f4")
    expect(r"\[desk\] keyboard face", "the other face", 0)
for step, (words, says, by_mouse) in enumerate(JOB):
    since = len(transcript)
    if hand == "mouse":
        by_mouse()
    else:
        write(words + "\n")
    if says:
        expect(r"\[desk\] says: .*" + re.escape(says), "what the Desk says to `%s`" % words, since)
    else:
        pump(0.5 * slow)
    picture("%02d" % step)
since = len(transcript)
if hand == "mouse":
    click(side("pages"))
    click(thing(1), times=2)
    expect(r"\[desk\] page plan.txt", "a page opened by a double click", since)
    click(CLOSE)
else:
    write("plan.txt\n")
    expect(r"\[desk\] page plan.txt", "a page opened by its name", since)
    keys("esc")
pump(0.4 * slow)
picture("end")
keys("meta_l")
pump(0.4 * slow)
since = len(transcript)
write("turn off\n")
expect(r"\[power\] poweroff", "the computer switching off", since)
said = [l for l in re.findall(r"\[desk\] says: (.*)", plain(0))]
with open(os.path.join(own, "said"), "w") as f:
    f.write("\n".join(said) + "\n")
if hand == "mouse":
    did = re.findall(r"\[desk\] mouse: (.*)", plain(0))
    wanted = {w for w, *_ in JOB} - {"keep moment", "undo", "2 as groceries.txt", "sunset.png away", "sunset.png restore"} | {"keep moment", "undo", "5 away", "5 restore"}
    missing = sorted(wanted - set(did))
    if missing:
        finish("the mouse did not say %s, only %s" % (missing, did))
finish()
print("ok (explorer by %s, %s, %s core(s))" % (hand, accel, cores))
PY

bad=0
for hand in keyboard mouse; do python3 "$DIR/drive.py" "$hand" "$DIR" > "$DIR/$hand.out" 2>&1 || : > "$DIR/$hand.bad" & done
wait
for hand in keyboard mouse; do cat "$DIR/$hand.out"; [ ! -e "$DIR/$hand.bad" ] || bad=1; done
[ "$bad" = 0 ] || exit 1

tree() {
    "$STELLARFS" fsck "$DIR/$1/disk.img" > "$DIR/$1/fsck" 2>&1 && grep -q "fsck: clean" "$DIR/$1/fsck" || { echo "FAIL (explorer): the disk after the $1 is not clean"; cat "$DIR/$1/fsck"; exit 1; }
    "$STELLARFS" ls "$DIR/$1/disk.img" 2>/dev/null | sed -E 's/\(star [0-9]+, ?//; s/, mtime [^)]*\)//; s/mtime [^)]*\)//'
}
tree keyboard > "$DIR/tree.keyboard"
tree mouse > "$DIR/tree.mouse"
grep -v '^ *\.' "$DIR/tree.mouse" > "$DIR/seen" || true
for want in 'groceries.txt' 'notes from the sea.txt' 'plan.txt' 'sunset.png'; do grep -q "$want" "$DIR/seen" || { echo "FAIL (explorer): $want is not on the disk"; cat "$DIR/tree.mouse"; exit 1; }; done
sort "$DIR/tree.keyboard" > "$DIR/a"
sort "$DIR/tree.mouse" > "$DIR/b"
diff "$DIR/a" "$DIR/b" > "$DIR/diff" || { echo "FAIL (explorer): keyboard (<) and mouse (>) leave different disks"; cat "$DIR/diff"; exit 1; }
diff "$DIR/keyboard/said" "$DIR/mouse/said" > "$DIR/diff" || { echo "FAIL (explorer): keyboard (<) and mouse (>) were told different things"; cat "$DIR/diff"; exit 1; }
echo "ok (explorer): $(wc -l < "$DIR/b") names on the disk and $(wc -l < "$DIR/mouse/said") answers are the same by keyboard and by mouse"
