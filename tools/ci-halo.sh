#!/bin/sh
set -eu

CORES="${1:-2}"
ACCEL="${ACCEL:-tcg}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
HALO_ISO="${HALO_ISO:-build/aphelion-halo.iso}"
DESK_ISO="${DESK_ISO:-build/aphelion-desk.iso}"
STELLARFS="${STELLARFS:-build/stellarfs}"
PROGRAMS="${PROGRAMS:-build/rust}"
SESSIONS="${SESSIONS:-drawn plain mouse apps macs}"
case "$ACCEL" in tcg|kvm) ;; *) echo "unknown ACCEL: $ACCEL (tcg or kvm)" >&2; exit 2 ;; esac
export CORES ACCEL LOG_DIR HALO_ISO DESK_ISO STELLARFS
DIR="$(mktemp -d)"
trap 'rm -rf "$DIR"' EXIT
mkdir -p "$LOG_DIR" "$DIR/web"

cat > "$DIR/web/index.html" <<'H'
<!doctype html><title>First page</title><nav><a href=/no>menu</a></nav><main><h1>First page</h1><p><a href="second.html">The first link on this page leads to the second page, and it is long enough to click on</a></p><p>Some <b>words</b> to read, so that the menu is left away: Aphelion shows pages as text, with links that work and nothing that runs behind your back.</p></main>
H
echo '<!doctype html><title>Second page</title><h1>Second page</h1><p>You are here.' > "$DIR/web/second.html"
echo '<!doctype html><title>Ask</title><form action=/found.html><input type=hidden name=in value="all of it"><p><input name=q placeholder="What?"> <button name=go value=1>Find</button></form><form action=/post method=post><p><input name=word> <input type=submit value=Send></form>' > "$DIR/web/ask.html"
echo '<!doctype html><title>Moved</title><meta http-equiv=refresh content="0; url=/second.html">' > "$DIR/web/found.html"
printf 'milk\nbread\n' > "$DIR/shopping.txt"

fs() { "$STELLARFS" "$@" >"$DIR/fs.log" 2>&1 || { cat "$DIR/fs.log"; exit 1; }; }
truncate -s 64M "$DIR/disk.img"
fs mkfs "$DIR/disk.img"
fs mkdir "$DIR/disk.img" /r
fs put "$DIR/disk.img" /r/swatch.apx "$PROGRAMS/swatch.apx"
fs put "$DIR/disk.img" /r/shopping.txt "$DIR/shopping.txt"
cp "$DIR/disk.img" "$DIR/apps.img"
fs mkdir "$DIR/apps.img" /w
for s in windows drawing extras notes; do
    fs put "$DIR/apps.img" "/w/$s.exe" "tools/pe-samples/bin/$s.exe"
    fs put "$DIR/apps.img" "/w/${s}32.exe" "tools/pe-samples/bin32/$s.exe"
done
cp "$DIR/disk.img" "$DIR/macs.img"
fs mkdir "$DIR/macs.img" /w
for s in notes drawing parts; do fs put "$DIR/macs.img" "/w/mac$s" "tools/macho-samples/bin/$s"; done
fs put "$DIR/macs.img" /w/list.exe tools/pe-samples/bin/notes.exe

cat > "$DIR/drive.py" <<'PY'
import functools, http.server, json, os, re, shutil, socket, subprocess, sys, threading, time

session, directory, web = sys.argv[1], sys.argv[2], sys.argv[3]
accel, cores, logs = os.environ["ACCEL"], os.environ["CORES"], os.environ["LOG_DIR"]
slow = accel == "tcg"
deadline = time.time() + (420 if slow else 100)
transcript = bytearray()
W, H = 1280, 800
proc = None


asked = []


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):
        asked.append(self.path)
        super().do_GET()

    def do_POST(self):
        asked.append(self.path + " " + self.rfile.read(int(self.headers["Content-Length"])).decode())
        self.send_response(303)
        self.send_header("Location", "/second.html")
        self.send_header("Content-Length", "0")
        self.end_headers()


mouse = session == "mouse"
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=web))
threading.Thread(target=server.serve_forever, daemon=True).start()
SITE = "10.0.2.2:%d" % server.server_port


def finish(reason=None):
    with open(os.path.join(logs, "halo-%s-%s-%s.log" % (session, accel, cores)), "wb") as f:
        f.write(transcript)
    if reason:
        try:
            shoot("wrong")
        except (OSError, ValueError, NameError):
            pass
    if proc:
        proc.kill()
        proc.wait()
    if reason:
        print("FAIL (halo %s): %s\n%s" % (session, reason, plain(0)[-2500:]))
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


cpu = ["-enable-kvm", "-cpu", "host,+invtsc"] if accel == "kvm" else ["-cpu", "max"]
serial_path, qmp_path, disk = (os.path.join(directory, n) for n in ("serial", "qmp", "disk.img"))
if mouse:
    page = os.path.join(directory, "places.html")
    with open(page, "w") as f:
        f.write('<!doctype html><title>My places</title><h1>My places</h1><p><a href="http://%s/">This is a page of my own, and this whole line leads to a site in the web</a>' % SITE)
    subprocess.run([os.environ["STELLARFS"], "put", disk, "/r/places.html", page], check=True, stdout=subprocess.DEVNULL)
proc = subprocess.Popen(["qemu-system-x86_64", "-M", "q35", *cpu, "-m", "768M", "-smp", cores, "-display", "none", "-no-reboot", "-vga", "none",
                         "-device", "VGA,edid=on,xres=%d,yres=%d" % (W, H), "-serial", "unix:%s,server=on,wait=off" % serial_path, "-qmp", "unix:%s,server=on,wait=off" % qmp_path,
                         "-cdrom", os.environ["DESK_ISO" if session == "plain" else "HALO_ISO"], "-boot", "d", "-drive", "file=%s,if=none,id=d0,format=raw" % disk, "-device", "virtio-blk-pci,drive=d0",
                         "-device", "qemu-xhci,id=xhci", "-device", "usb-tablet,bus=xhci.0", *([] if mouse else ["-device", "usb-kbd,bus=xhci.0"]),
                         "-audiodev", "none,id=a", "-device", "ich9-intel-hda", "-device", "hda-duplex,audiodev=a", "-netdev", "user,id=n", "-device", "virtio-net-pci,netdev=n,id=net0"],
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
                return False
            transcript.extend(data)
            if b"UNHANDLED INTERRUPT" in transcript[-len(data) - 40:]:
                time.sleep(0.5)
                finish("the kernel fell")
        except BlockingIOError:
            if time.time() >= end:
                return True
            time.sleep(0.005)


def plain(since):
    return re.sub(rb"\x1b\[[0-9;?]*[A-Za-z]", b" ", bytes(transcript[since:])).decode("utf-8", "replace").replace("\r", "")


def expect(pattern, what, since, wait=12):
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
    path = os.path.join(logs if name == "wrong" or os.environ.get("KEEP") else directory, "halo-%s-%s.ppm" % (session, name))
    tell("screendump", filename=os.path.abspath(path))
    return Shot(path)


def until(test, what, wait=8):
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


def press(down):
    event({"type": "btn", "data": {"down": down, "button": "left"}})


def move(x, y):
    event({"type": "abs", "data": {"axis": "x", "value": (x * 32768 + 16384) // W}}, {"type": "abs", "data": {"axis": "y", "value": (y * 32768 + 16384) // H}})


def click(x, y):
    since = len(transcript)
    move(x, y)
    pump(0.08)
    for down in (True, False):
        press(down)
        pump(0.05)
    return since


def keys(*names):
    if mouse:
        finish("this session has no keys")
    since = len(transcript)
    for down, order in ((True, names), (False, names[::-1])):
        for n in order:
            event({"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": n}}})
            pump(0.02)
    return since


NAMES = {" ": "spc", ".": "dot", "/": "slash", "-": "minus", "=": "equal"}


def say(text):
    keys("meta_l")
    pump(0.4)
    for c in text:
        keys("shift", "semicolon") if c == ":" else keys(NAMES.get(c, c))
    pump(0.2)
    return keys("ret")


def tap(text):
    for c in text:
        keys("shift", "semicolon") if c == ":" else keys(NAMES.get(c, c))
    return keys("ret")


def line(text):
    since = len(transcript)
    serial.setblocking(True)
    serial.sendall(text.encode())
    serial.setblocking(False)
    return since


def window(title, since):
    return int(expect(r'\[halo\] window (\d+) is "%s"' % title, "a window called " + title, since)[1])


exec(compile(open(os.path.join(directory, "..", session + ".py")).read(), session + ".py", "exec"))
finish()
print("ok (halo %s, %s, %s core(s))" % (session, accel, cores))
PY

cat > "$DIR/mouse.py" <<'PY'
STRIP = H - 23
FOOD, CORNER, LINK = 0xFF9E64, 0x171D2D, 0x7FB2FF
TILE = 30


def find(colour, shot, top=0, wide=1):
    raw, want = shot.data, colour.to_bytes(3, "big") * wide
    i = raw.find(want, top * W * 3)
    while i >= 0 and i % 3:
        i = raw.find(want, i + 1)
    return None if i < 0 else (i // 3 % W, i // 3 // W)


def menu(column, row):
    click(26, STRIP)
    pump(0.5)
    return click(397 + 121 * column, 228 + 116 * row)


expect(r"\[halo\] \d+ things can be opened", "the things on the disk", 0, 25)
expect(r"\[usb\] ready: 0 keyboard\(s\), 1 pointer\(s\)", "a pointer and no keyboard", 0)
expect(r"\[halo\] online", "the network", 0)
pump(0.5)

since = click(896, 479)
expect(r"\[desk\] page shopping.txt", "the page that was clicked", since)
window("Desk.*", since)

since = menu(4, 1)
expect(r"\[halo\] started visit .*places", "the page of links from the tiles over the window", since)
expect(r"visit: .* is here, 2 blocks and 1 links", "that page", since)
shot = until(lambda s: find(LINK, s, 100), "the link on that page")
shoot("places")
x, y = find(LINK, shot, 100)
since = click(x + 40, y + 4)
expect(r"visit: .* is here, \d+ blocks", "the site behind the link", since)
if "/" not in asked:
    finish("the site was never asked for its page")
shoot("site")

since = menu(0, 1)
window("Snake", since)
expect(r"snake: is here, best 0", "a game that was never played", since)
corner = find(CORNER, until(lambda s: find(CORNER, s, 0, TILE), "the board"), 0, TILE)


def food_of(shot):
    for y in range(16):
        for x in range(24):
            if shot.at(corner[0] + x * TILE + 8, corner[1] + y * TILE + 16) == FOOD:
                return x, y
    return None


for round in range(3):
    food = food_of(until(food_of, "something to eat"))
    move(corner[0] + food[0] * TILE + 15, corner[1] + food[1] * TILE + 15)
    press(True)
    until(lambda s: food_of(s) != food, "the snake where the pointer led it", 12)
    press(False)
    if round == 1:
        shoot("snake")
points = int(expect(r"snake: over with (\d+)\s", "the end at the wall", since, 12)[1])
if points < 30:
    finish("three pieces of food gave %d points" % points)
shoot("over")
since = menu(0, 1)
expect(r"snake: is here, best %d" % points, "the best game being kept", since)
since = menu(1, 1)
window("Pacman", since)
since = click(400, 650)
expect(r"pacman: begins", "the other game", since)
pump(3)
shoot("pacman")
PY

cat > "$DIR/drawn.py" <<'PY'
STRIP = H - 23
GREEN = 0x2F6F4F


def is_text(shot):
    return all(shot.at(3, y) == 0x0A0A14 for y in range(0, H, 5))


expect(r"\[halo\] is here", "Halo", 0, 25)
expect(r"\[halo\] \d+ things can be opened", "the things on the disk", 0)
expect(r"\[halo\] online", "the network", 0)
expect(r"\[usb\] ready: 1 keyboard\(s\), 1 pointer\(s\)", "a keyboard and a pointer", 0)
pump(0.5)

since = click(640, 479)
card = window("swatch 1", since)
until(lambda s: s.at(640, 400) == GREEN, "the window of the program that was clicked")
since = keys("o")
expect(r"swatch 1: gives an order that only the shell may give", "the program trying to be the shell", since)
expect(r"\[halo\] window %d is gone" % card, "Cornea throwing it out" , since)
if re.search(r"\[halo\] space", plain(since)):
    finish("a program that is not the shell changed the space")
until(lambda s: s.at(640, 400) == GREEN, "the program with a new window")

since = click(134, STRIP)
expect(r"\[halo\] space 2", "the second space by mouse", since)
until(lambda s: s.at(640, 400) != GREEN, "the second space without that window")
since = keys("meta_l", "1")
expect(r"\[halo\] space 1", "the first space by keys", since)
until(lambda s: s.at(640, 400) == GREEN, "the window in the first space")

since = say("close")
expect(r"swatch 1: closing", "the window closes when it is told so", since)
expect(r"\[halo\] window \d+ is gone", "it is gone", since)

took = []
for _ in range(3):
    since = say("swatch")
    begun = time.time()
    window("swatch 1", since)
    took.append(time.time() - begun)
    pump(0.3)
    since = keys("alt", "f4")
    expect(r"\[halo\] window \d+ is gone", "Alt+F4 closes it", since)
if min(took) > (4 if slow else 0.7):
    finish("a program needs %.2f s to show its window" % min(took))

since = say("hello")
window("hello", since)
since = keys("ret")
expect(r"\[halo\] window \d+ is gone", "Enter closes the window of a program that is finished", since)

since = say("shell")
shell = window("Shell", since)
expect(r"\[halo\] sound", "a start that is over", 0)
pump(0.6)
since = tap("run hello")
expect(r"\[Shell\] aphelion .* run hello", "the line that was typed", since)
expect(r"\[Shell\] runs apps:hello", "a program started from the shell", since)
pump(0.4)
since = tap("leave")
expect(r"\[halo\] window %d is gone" % shell, "the shell closing when it is told to", since)

since = say(SITE)
expect(r"visit: http://%s is here, 3 blocks and 1 links" % re.escape(SITE), "the first page without its menu", since)
window("Visit", since)
pump(0.4)
since = click(400, 200)
expect(r"visit: http://%s/second.html is here" % re.escape(SITE), "the page behind the link", since)
pump(0.3)
since = keys("alt", "left")
expect(r"visit: http://%s is here" % re.escape(SITE), "the way back", since)

since = say(SITE + "/ask.html")
expect(r"visit: http://%s/ask.html is here" % re.escape(SITE), "a page with forms", since)
pump(0.3)
keys("tab")
since = tap("moon and sun")
expect(r"visit: http://%s/second.html is here" % re.escape(SITE), "the page that the found page sends people on to", since)
if "/found.html?in=all+of+it&q=moon+and+sun&go=1" not in asked:
    finish("the form was not sent as it should be: %s" % asked)
since = keys("alt", "left")
expect(r"visit: http://%s/ask.html is here" % re.escape(SITE), "the way back to the forms", since)
pump(0.2)
for _ in range(3):
    keys("tab")
since = tap("hello")
expect(r"visit: http://%s/second.html is here" % re.escape(SITE), "the page after a form that posts", since)
if "/post word=hello" not in asked:
    finish("the form was not posted: %s" % asked)

since = say("sound 3")
expect(r"\[halo\] sound 3", "a softer sound", since)
since = keys("volumeup")
expect(r"\[halo\] sound 4", "a louder sound by its key", since)
since = keys("audiomute")
expect(r"\[halo\] sound 0", "silence", since)

tell("set_link", name="net0", up=False)
expect(r"\[halo\] note: the network cable is out", "a word about the cable", since)
tell("set_link", name="net0", up=True)
expect(r"\[halo\] note: the cable is in again", "a word when it is back", since)

since = say("files")
expect(r"\[desk\] is here with \d+ things", "the Desk in a window", since)
window("Desk .* Everything", since)
since = say("files")
pump(1)
if re.search(r"started desk|\[desk\] is here", plain(since)):
    finish("a second Desk instead of the first one")
since = keys("ctrl", "alt", "esc")
until(is_text, "the Desk as text")
expect(r"goes back to the windows", "how to come back", since)
since = line("halo\r")
expect(r"\[cornea\] drawing on", "Cornea again", since)
window("First page", since)
until(lambda s: not is_text(s), "the windows again")
pump(0.5)

click(27, STRIP)
pump(0.4)
for c in "turn off":
    keys(NAMES.get(c, c))
pump(0.2)
since = keys("ret")
expect(r"\[power\] poweroff", "the computer switching off", since)
PY

cat > "$DIR/plain.py" <<'PY'
expect(r"name what you want", "the Desk", 0, 25)
expect(r"\[usb\] ready", "the start to be over", 0)
pump(0.5)
since = line("halo\r")
expect(r"Say what you want, or an address", "Halo as text", since)
expect(r"online", "the network", since)
since = line("12*(3+4)")
expect(r"84", "a sum", since)
since = line("\x1b")
pump(0.3)
since = line("hello")
expect(r"Enter starts hello, a program that comes with Aphelion", "what Enter will do", since)
since = line("\r")
expect(r"Any key goes back to Halo", "the end of the program", since)
since = line(" ")
expect(r"Say what you want", "Halo again", since)
since = line("shell\r")
expect(r"Helm, the shell", "the shell as text", since)
since = line("orbit | order id | first 2\r")
expect(r"@2 .*\n.*2 rows", "rows about the kernel's own work", since)
since = line("about\r")
expect(r"kernel\s+Aphelion", "a page from the kernel", since)
since = line("hello\r")
expect(r"hello from a C\+\+ APX program", "a program in the shell", since)
since = line("hello | count\r")
expect(r"@1\s+1\s+6\s+29\s+29", "what a program wrote, as rows", since)
since = line("open notes.txt\r")
expect(r"the text screen has no windows", "an honest answer", since)
since = line("leave\r")
expect(r"the shell is closed", "Halo after the shell", since)
since = line("louder\r")
expect(r"sound 8", "a louder sound", since)
since = line(SITE + "\r")
expect(r"link on this page leads.*\s.*\[1\]", "the page with a number behind its link", since)
expect(r"a number opens that link", "what to do next", since)
since = line("1\r")
expect(r"You are here", "the second page", since)
expect(r"a number opens that link", "the question again", since)
since = line("back\r")
expect(r"leads.*\s.*\[1\]", "the first page again", since)
expect(r"a number opens that link", "the question again", since)
since = line("\r")
expect(r"Say what you want", "Halo again", since)
since = line(SITE + "/ask.html\r")
expect(r"\[f2: What\?\] \[f3: Find\]", "fields with their numbers", since)
since = line("f2 a star\r")
expect(r"You are here", "the page after the form", since)
if "/found.html?in=all+of+it&q=a+star&go=1" not in asked:
    finish("the form was not sent as it should be: %s" % asked)
expect(r"a number opens that link", "the question again", since)
since = line("\r")
expect(r"Say what you want", "Halo again", since)
since = line("overview")
expect(r"nothing is open", "an honest answer", since)
since = line("\x1b")
pump(0.3)
since = line("\x1b")
expect(r"back on the desk", "the Desk again", since)
since = line("halo\r")
expect(r"Say what you want", "Halo once more", since)
since = line("turn off\r")
expect(r"\[power\] poweroff", "the computer switching off", since)
PY

cat > "$DIR/apps.py" <<'PY'
ACCENT = (0x3B73E8).to_bytes(3, "big")


def told(name, since):
    return [m.strip() for m in re.findall(r"(?m)^\[user \d+\] \[%s\] ?(.*)$" % name, plain(since)) if m.strip()]


def edge(shot):
    i = shot.data.find(ACCENT * 100)
    while i >= 0 and i % 3:
        i = shot.data.find(ACCENT * 100, i + 1)
    return None if i < 0 else (i // 3 % W, i // 3 // W)


expect(r"\[usb\] ready: 1 keyboard", "a keyboard", 0)
pump(1)
for name in ("windows", "drawing", "extras", "windows32", "drawing32", "extras32"):
    since = say("start " + name)
    expect(r"\[%s\] \w+ done" % name, "the end of " + name, since, 20)
    pump(0.3)
    with open("tools/pe-samples/%s.txt" % name.replace("32", "")) as f:
        want = [l.strip() for l in f if l.strip() and not l.startswith("stage: ")]
    got = told(name, since)
    wrong = [(a, b) for a, b in zip(want, got) if a != b]
    if wrong or len(got) < len(want):
        finish("%s says %d lines of %d, and first something else at %r" % (name, len(got), len(want), wrong[:1]))
for name in ("notes", "notes32"):
    since = say("start " + name)
    window("Notes", since)
    pump(0.5)
    since = len(transcript)
    tap("milk")
    expect(r"added \(1 in the list\)", "a line typed into %s and taken with Enter" % name, since)
    for c in "bread":
        keys(c)
    x, y = edge(until(edge, "the frame around the field that has the keyboard"))
    since = click(x + 344, y + 20)
    expect(r"added \(2 in the list\)", "a button of %s pressed with the mouse" % name, since)
    since = keys("alt", "f4")
    expect(r"\[%s\] notes done 2" % name, "%s closing when it is asked to" % name, since)
PY

cat > "$DIR/macs.py" <<'PY'
def said(what, meaning, since, wait=12):
    return expect(r"(?m)^\[user \d+\] \[\w+\] ?" + what, meaning, since, wait)


expect(r"\[usb\] ready: 1 keyboard", "a keyboard", 0)
pump(1)
since = say("start macparts")
said(r"parts: \d+ checks, 0 failed", "a Mac program that finds all its views, controls and texts in order", since, 20)
pump(0.3)
since = say("start macdrawing")
window("Drawing", since)
said(r"drawing: \d+ checks, 0 failed", "a Mac program whose drawings are right", since)
since = keys("alt", "f4")
expect(r"\[halo\] window \d+ is gone", "its window closing", since)
pump(0.3)

since = say("start macnotes")
window("Untitled", since)
pump(0.6)
since = tap("kept by a mac")
keys("ctrl", "s")
window("Save", since)
pump(0.5)
since = tap("mac.txt")
said(r"saved mac.txt with 14 letters", "a file saved by a Mac program", since)
pump(0.5)
since = keys("ctrl", "a")
keys("backspace")
for c in "word":
    keys(c)
keys("ctrl", "a")
keys("ctrl", "c")
keys("ctrl", "o")
window("Open", since)
pump(0.6)
keys("down")
click(400, 300)
pump(0.6)
keys("home")
since = keys("ret")
said(r"opened mac.txt", "the panel in front again after a press behind it, and the file that was saved", since)
pump(0.4)

since = say("start list")
window("Notes", since)
pump(0.6)
since = keys("ctrl", "v")
keys("ret")
said(r"status: added \(1 in the list\)", "a Windows program taking the word a Mac program copied", since)
since = keys("alt", "f4")
said(r"notes done 1", "the Windows program closing", since)
pump(0.6)
since = keys("alt", "f4")
expect(r"\[halo\] window \d+ is gone", "the Mac program closing when it is asked to", since)
PY

for s in $SESSIONS; do
    mkdir "$DIR/$s"
    case "$s" in apps | macs) mv "$DIR/$s.img" "$DIR/$s/disk.img" ;; *) cp "$DIR/disk.img" "$DIR/$s/disk.img" ;; esac
    ( python3 -I "$DIR/drive.py" "$s" "$DIR/$s" "$DIR/web" > "$DIR/$s.out" 2>&1 || echo "$s" >> "$DIR/failed" ) &
done
wait
for s in $SESSIONS; do cat "$DIR/$s.out"; done
[ ! -e "$DIR/failed" ]
