#!/bin/sh
set -eu

CORES="${1:-2}"
ACCEL="${ACCEL:-tcg}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
LINE_ISO="${LINE_ISO:-build/aphelion-shell.iso}"
DESK_ISO="${DESK_ISO:-build/aphelion-desk.iso}"
USB_ISO="${USB_ISO:-build/aphelion-usb.iso}"
SESSIONS="${SESSIONS:-typing polled nec plugging pointing old desk stick}"
case "$ACCEL" in
    tcg) JOBS="${JOBS:-3}" ;;
    kvm) JOBS="${JOBS:-4}" ;;
    *) echo "unknown ACCEL: $ACCEL (tcg or kvm)" >&2; exit 2 ;;
esac
export CORES ACCEL LOG_DIR LINE_ISO DESK_ISO USB_ISO
DIR="$(mktemp -d)"
trap 'rm -rf "$DIR"' EXIT
mkdir -p "$LOG_DIR"

cat > "$DIR/drive.py" <<'PY'
import json, os, re, shutil, socket, subprocess, sys, time

session, directory = sys.argv[1], sys.argv[2]
accel, cores = os.environ["ACCEL"], os.environ["CORES"]
log_path = os.path.join(os.environ["LOG_DIR"], "usbkeys-%s-%s-%s.log" % (session, accel, cores))
slow = accel == "tcg"
deadline = time.time() + (420 if slow else 180)
transcript = bytearray()
KEYS = {" ": "spc", ".": "dot", "-": "minus", "/": "slash", ",": "comma", "\n": "ret", "\t": "tab", ";": "semicolon", "=": "equal", "'": "apostrophe"}
SHIFTED = {"_": "minus", ":": "semicolon", "\"": "apostrophe", "?": "slash", "+": "equal", "!": "1", "*": "8", "(": "9", ")": "0", "|": "backslash", "~": "grave_accent", ">": "dot", "<": "comma"}


def finish(reason=None):
    with open(log_path, "wb") as f:
        f.write(transcript)
    try:
        proc.kill()
        proc.wait()
    except NameError:
        pass
    if reason:
        tail = transcript.decode("utf-8", "replace").replace("\r", "")[-1800:]
        print("FAIL (usbkeys %s): %s\n%s" % (session, reason, tail))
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
    finish("QEMU never opened " + path)


CONTROLLER = {"polled": "qemu-xhci,id=xhci,msi=off,msix=off", "nec": "nec-usb-xhci,id=xhci,msi=on,msix=off"}.get(session, "qemu-xhci,id=xhci")
HUBS = ["-device", "usb-hub,bus=xhci.0,port=1,id=hub", "-device", "usb-hub,bus=xhci.0,port=1.3,id=inner"]
BOARD = ["-device", "usb-kbd,bus=xhci.0,port=1.3.2,id=board"]
if session == "stick":
    stick = os.path.join(directory, "stick.img")
    shutil.copy(os.environ["USB_ISO"], stick)
    os.truncate(stick, 96 << 20)
    disk = ["-drive", "if=none,id=stick,file=%s,format=raw" % stick, "-device", "usb-storage,bus=xhci.0,port=2,drive=stick,bootindex=0"]
    devices = HUBS + BOARD + disk
else:
    iso = os.environ["DESK_ISO" if session == "desk" else "LINE_ISO"]
    devices = ["-cdrom", iso, "-boot", "d"] + (HUBS if session not in ("plugging", "old") else []) + (BOARD if session not in ("plugging", "desk", "old") else [])

cpu = ["-enable-kvm", "-cpu", "host,+invtsc"] if accel == "kvm" else ["-cpu", "max"]
serial_path, qmp_path = os.path.join(directory, "serial"), os.path.join(directory, "qmp")
proc = subprocess.Popen(["qemu-system-x86_64", "-M", "q35" if session == "old" else "q35,i8042=off", *cpu, "-m", "512M", "-smp", cores, "-display", "none", "-no-reboot",
                         "-serial", "unix:%s,server=on,wait=off" % serial_path, "-qmp", "unix:%s,server=on,wait=off" % qmp_path,
                         *(["-device", CONTROLLER] if session != "old" else []), *devices], stdout=subprocess.DEVNULL, stderr=open(os.path.join(directory, "err"), "wb"))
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
            finish("QEMU refused %s: %s" % (command, answer["error"]["desc"]))


tell("qmp_capabilities")


exec(compile(open("tools/glass.py").read(), "tools/glass.py", "exec"))
glass = Glass()


def pump(seconds):
    end = time.time() + seconds
    while time.time() < end:
        try:
            data = serial.recv(65536)
            if not data:
                finish("the machine stopped")
            transcript.extend(data)
            glass.feed(data)
        except BlockingIOError:
            time.sleep(0.01)


def plain(since):
    return re.sub(rb"\x1b\[[0-9;?]*[A-Za-z]", b"", bytes(transcript[since:])).decode("utf-8", "replace").replace("\r", "")


def expect(pattern, what, since, wait=30):
    end = min(time.time() + wait * (4 if slow else 1), deadline)
    while time.time() < end:
        m = re.search(pattern, plain(since))
        if m:
            return m
        pump(0.1)
    finish("expected " + what)


def see(pattern, what, wait=30):
    end = min(time.time() + wait * (4 if slow else 1), deadline)
    while time.time() < end:
        if re.search(pattern, glass.show()):
            return
        pump(0.1)
    finish("expected " + what + "\n" + glass.show())


def event(keys, down):
    tell("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}} for k in keys])


GAP = 0.03 if slow else 0.012


def press(*keys):
    for k in keys:
        event([k], True)
        pump(GAP)
    for k in reversed(keys):
        event([k], False)
        pump(GAP)


def type_text(text):
    for ch in text:
        if ch in KEYS:
            press(KEYS[ch])
        elif ch in SHIFTED:
            press("shift", SHIFTED[ch])
        elif ch.isupper():
            press("shift", ch.lower())
        else:
            press(ch)


def run(text, pattern, what, wait=30):
    since = len(transcript)
    type_text(text + "\n")
    return expect(pattern, what, since, wait)


def ready(boards):
    expect(r"\[usb\] ready: %d keyboard\(s\)" % boards, "the USB tree being ready with %d keyboard(s)" % boards, 0, 90)
    if session != "desk":
        expect("▸", "the shell prompt", 0, 60)
    pump(1.0 if slow else 0.4)


def held(key, seconds):
    since = len(transcript)
    event([key], True)
    pump(seconds)
    event([key], False)
    pump(0.6)
    return since


def typing():
    ready(1)
    run("echo Typed over USB", r"\nTyped over USB", "a typed line running")
    run("echo \"a_b:c?d+e(f)<g>\"", r"\na_b:c\?d\+e\(f\)<g>", "shifted signs")
    press("caps_lock")
    run("ECHO loud", r"\nLOUD", "caps lock turning letters over")
    press("caps_lock")
    long = "the quick brown fox jumps over the lazy dog 0123456789 " * 3
    run("echo " + long.strip(), r"\n" + re.escape(long.strip()[:60]), "a long line without a lost key")
    since = len(transcript)
    type_text("echo wrongg")
    press("backspace")
    press("home")
    press("end")
    type_text(" way\n")
    expect(r"\nwrong way", "backspace, home and end", since)
    press("up")
    run("", r"\nwrong way", "the arrow key bringing the last line back")

    type_text("echo ")
    held("x", 1.5)
    since = len(transcript)
    type_text("\n")
    m = expect(r"\n(x+)\n", "a held key", since)
    lowest, highest = (8, 60) if slow else (25, 45)
    if not lowest <= len(m.group(1)) <= highest:
        finish("a key held for 1.5 seconds typed %d letters" % len(m.group(1)))
    since = len(transcript)
    pump(1.0)
    if "x" in plain(since):
        finish("the key went on after it was let go")
    listing()


def listing():
    since = len(transcript)
    type_text("usb\n")
    expect(r"  5  QEMU USB Hub", "the hub in the list", since)
    expect(r"  5\.3  QEMU USB Hub", "the hub behind the hub", since)
    expect(r"  5\.3\.2  QEMU USB Keyboard .*keyboard", "the keyboard behind both", since)
    expect({"polled": r"ports, polled", "nec": r"ports, MSI\n"}.get(session, r"ports, MSI-X\n"), "how the controller speaks up", since)


def short():
    ready(1)
    run("echo Typed over USB", r"\nTyped over USB", "a typed line running")
    listing()


def plugging():
    ready(0)
    since = len(transcript)
    tell("device_add", driver="usb-hub", bus="xhci.0", port="2", id="hub")
    expect(r"\[usb\] QEMU USB Hub at 6,", "a hub plugged in while running", since)
    for turn in range(4):
        since = len(transcript)
        tell("device_add", driver="usb-kbd", bus="xhci.0", port="2.4", id="board")
        expect(r"\[usb\] QEMU USB Keyboard at 6\.4,", "a keyboard plugged into it", since)
        run("echo turn %d" % turn, r"\nturn %d" % turn, "typing on it")
        type_text("echo ")
        event(["y"], True)
        pump(0.8)
        since = len(transcript)
        tell("device_del", id="board")
        expect(r"\[usb\] QEMU USB Keyboard left 6\.4", "the keyboard leaving", since)
        pump(0.3)
        since = len(transcript)
        pump(1.0)
        if "y" in plain(since):
            finish("a key held on an unplugged keyboard went on typing")
        serial.sendall(b"\r")
        pump(0.3)
    tell("device_add", driver="usb-kbd", bus="xhci.0", port="2.1", id="first")
    tell("device_add", driver="usb-kbd", bus="xhci.0", port="3", id="second")
    tell("device_add", driver="usb-mouse", bus="xhci.0", port="2.2", id="mouse")
    expect(r"at 6\.1,.*keyboard", "a keyboard on the hub", 0)
    expect(r"at 7,.*keyboard", "a keyboard on the computer", 0)
    expect(r"at 6\.2,.*mouse", "a mouse being named", 0)
    since = len(transcript)
    tell("device_del", id="hub")
    expect(r"\[usb\] QEMU USB Hub left 6", "the hub leaving", since)
    left = plain(since)
    if "Keyboard left 6.1" not in left or "Mouse left 6.2" not in left:
        finish("the devices on the hub did not leave with it")
    run("echo still here", r"\nstill here", "the other keyboard going on")
    since = len(transcript)
    type_text("usb\n")
    expect(r"  7  QEMU USB Keyboard", "the keyboard that stayed", since)
    if re.search(r"6\.1|6\.2|6  QEMU", plain(since)):
        finish("a device that left is still in the list")


def mouse(*events):
    tell("input-send-event", events=[{"type": kind, "data": {"axis": what, "value": value}} if kind != "btn" else {"type": "btn", "data": {"button": what, "down": value}} for kind, what, value in events])
    pump(GAP)


def felt(pattern, what, since):
    return expect(pattern.replace("SOURCE", r"[0-9]+"), what, since)


def strokes():
    since = len(transcript)
    mouse(("rel", "x", 25), ("rel", "y", -7))
    felt(r"move from SOURCE: 0 25 -7\n", "a step of the mouse", since)
    for number, button in enumerate(("left", "right", "middle"), 1):
        since = len(transcript)
        mouse(("btn", button, True))
        felt(r"button from SOURCE: %d 1 0\n" % number, "the %s button going down" % button, since)
        mouse(("btn", button, False))
        felt(r"button from SOURCE: %d 0 0\n" % number, "the %s button going up" % button, since)
    for name, way in (("wheel-up", 120), ("wheel-down", -120)):
        since = len(transcript)
        mouse(("btn", name, True))
        mouse(("btn", name, False))
        felt(r"wheel from SOURCE: 0 %d 0\n" % way, "the wheel turning", since)
    since = len(transcript)
    total = 0
    for step in range(200):
        tell("input-send-event", events=[{"type": "rel", "data": {"axis": "x", "value": 3}}])
    end = time.time() + (20 if slow else 5)
    while total != 600 and time.time() < end:
        pump(0.1)
        total = sum(int(v) for v in re.findall(r"move from [0-9]+: 0 (-?[0-9]+) 0\n", plain(since)))
    if total != 600:
        finish("200 steps of 3 became %d" % total)


def pointing():
    ready(1)
    tell("device_add", driver="usb-mouse", bus="xhci.0", port="2", id="mouse")
    expect(r"\[usb\] QEMU USB Mouse at 6,.*: mouse\n", "the mouse being found", 0)
    since = len(transcript)
    type_text("feel\n")
    expect("Escape leaves", "the word that shows what is felt", since)
    pump(0.3)
    strokes()
    since = len(transcript)
    event(["a"], True)
    felt(r"key from SOURCE: 4 1 97\n", "a key going down", since)
    felt(r"key from SOURCE: 4 2 97\n.*(\n.*)*key from SOURCE: 4 2 97\n", "the key repeating", since)
    event(["a"], False)
    felt(r"key from SOURCE: 4 0 0\n", "the key going up", since)
    mouse(("btn", "left", True))
    since = len(transcript)
    tell("device_del", id="mouse")
    felt(r"button from SOURCE: 1 0 0\n", "the button of a mouse that is pulled out being let go", since)
    pump(0.5)
    tell("device_add", driver="usb-tablet", bus="xhci.0", port="2", id="tablet")
    expect(r"\[usb\] QEMU USB Tablet at 6,.*: pointer\n", "the tablet being found", since)
    since = len(transcript)
    mouse(("abs", "x", 0x7FFF), ("abs", "y", 0x4000))
    felt(r"place from SOURCE: 0 65535 32768\n", "a place on the tablet", since)
    mouse(("btn", "left", True))
    felt(r"button from SOURCE: 1 1 0\n", "the button of the tablet", since)
    press("esc")
    pump(0.5)
    run("echo back to typing", r"\nback to typing", "the shell going on")
    since = len(transcript)
    type_text("usb\n")
    expect(r"  6  QEMU USB Tablet .*pointer", "the tablet in the list", since)


def old():
    expect(r"\[keyboard\] i8042: ready, controller config [0-9a-f]+, mouse: with a wheel", "the old mouse being found", 0, 60)
    expect("▸", "the shell prompt", 0, 60)
    pump(1.0 if slow else 0.4)
    run("echo Typed the old way", r"\nTyped the old way", "a typed line running")
    since = len(transcript)
    type_text("feel\n")
    expect("Escape leaves", "the word that shows what is felt", since)
    pump(0.3)
    strokes()
    since = len(transcript)
    event(["shift"], True)
    event(["a"], True)
    felt(r"key from 64: 225 1 0\n(.*\n)*.*key from 64: 4 1 65\n", "shift and a letter", since)
    event(["a"], False)
    event(["shift"], False)
    felt(r"key from 64: 4 0 0\n(.*\n)*.*key from 64: 225 0 0\n", "both going up", since)
    press("esc")
    pump(0.5)
    run("echo back to typing", r"\nback to typing", "the shell going on")


def desk():
    ready(0)
    see("name what you want to see", "the desk", 60)
    tell("device_add", driver="usb-kbd", bus="xhci.0", port="1.3.2", id="board")
    see(r"QEMU USB Keyboard is plugged in, so type away", "the desk welcoming the keyboard")
    type_text("devices\n")
    see(r"5\.3\.2 +QEMU USB Keyboard", "the desk showing what is plugged in")
    press("esc")
    tell("device_del", id="board")
    see(r"QEMU USB Keyboard is gone", "the desk saying that it left")


def stick_session():
    ready(1)
    m = run("storage init erase", r"storage init erase ([0-9]+)", "the size to confirm")
    run("storage init erase " + m.group(1), r"window formatted and mounted", "the window being formatted", 90)
    run("usb", r"QEMU USB HARDDRIVE .*disk", "the stick in the list")
    run("say words from the keyboard | write disk:/note", r"▸", "a file written to the stick")
    run("read disk:/note", r"\nwords from the keyboard", "the file read back")


{"typing": typing, "polled": short, "nec": short, "plugging": plugging, "pointing": pointing, "old": old, "desk": desk, "stick": stick_session}[session]()
for bad in ("UNHANDLED INTERRUPT", "FATAL", "MISMATCH", "KERNEL PANIC", "stopped answering", "stopped working"):
    if bad in transcript.decode("utf-8", "replace"):
        finish("the log contains " + bad)
finish()
print("ok (usbkeys %s, %s, %s core(s))" % (session, accel, cores))
PY

for s in $SESSIONS; do mkdir "$DIR/$s"; echo "$s"; done |
    xargs -P "$JOBS" -I{} sh -c 'python3 -I "$1/drive.py" "$2" "$1/$2" > "$1/$2.out" 2>&1 || touch "$1/$2.bad"; cat "$1/$2.out"; cat "$1/$2/err" 2>/dev/null' _ "$DIR" {}
for s in $SESSIONS; do [ ! -e "$DIR/$s.bad" ] || exit 1; done
