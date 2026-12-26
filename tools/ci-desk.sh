#!/bin/sh
set -eu

ISO="${ISO:-build/aphelion-desk.iso}"
STELLARFS="${STELLARFS:-build/stellarfs}"
CORES="${1:-2}"
LIMIT="${DESK_TIMEOUT:-150}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
ACCEL="${ACCEL:-tcg}"
PICTURES="${PICTURES:-}"
case "$ACCEL" in
    tcg) CPU="-cpu max" ;;
    kvm) CPU="-enable-kvm -cpu host,+invtsc" ;;
    *) echo "unknown ACCEL: $ACCEL (tcg or kvm)" >&2; exit 2 ;;
esac
DIR="$(mktemp -d)"
QPID=""
trap 'kill "$QPID" 2>/dev/null || true; rm -rf "$DIR"' EXIT
mkdir -p "$LOG_DIR"

cat > "$DIR/session.py" <<'PY'
import codecs, os, re, socket, sys, time, unicodedata

scenario, directory, qpid, limit, log_path, pictures = sys.argv[1], sys.argv[2], int(sys.argv[3]), float(sys.argv[4]), sys.argv[5], sys.argv[6]
deadline = time.time() + limit
transcript = bytearray()
exec(compile(open("tools/glass.py").read(), "tools/glass.py", "exec"))
glass = Glass()

def alive():
    try:
        os.kill(qpid, 0)
        with open("/proc/%d/stat" % qpid) as f:
            return f.read().split()[2] != "Z"
    except (OSError, IOError):
        return False

def keep():
    with open(log_path, "wb") as f:
        f.write(transcript)

def fail(reason):
    keep()
    print("FAIL (desk %s, %s): %s\n%s" % (scenario, log_path, reason, glass.show()))
    sys.exit(1)

def connect(name):
    path = os.path.join(directory, name)
    while time.time() < deadline:
        if os.path.exists(path):
            s = socket.socket(socket.AF_UNIX)
            try:
                s.connect(path)
                s.setblocking(False)
                return s
            except OSError:
                s.close()
        time.sleep(0.1)
    fail("QEMU never opened the %s socket" % name)

def pump(seconds):
    end = time.time() + seconds
    while time.time() < end:
        try:
            data = serial.recv(65536)
            if not data:
                return False
            transcript.extend(data)
            glass.feed(data)
            return True
        except BlockingIOError:
            time.sleep(0.02)
    return True

checks = 0

def see(want, what, wait=20, absent=None):
    global checks
    checks += 1
    end = min(time.time() + wait, deadline)
    more = True
    while True:
        s = glass.show()
        if re.search(want, s) and not (absent and re.search(absent, s)):
            return
        if not more or time.time() > end:
            fail("expected %s: /%s/%s" % (what, want, " without /%s/" % absent if absent else ""))
        more = pump(0.2)

def send(data):
    serial.sendall(data.encode("utf-8"))

def do(line, want, what, wait=20, absent=None):
    send(line)
    see(re.escape("▸ " + line), "the line being typed", wait)
    send("\r")
    see(want, what, wait, absent)

ESC = "\x1b"

def rest(seconds):
    end = time.time() + seconds
    while time.time() < end:
        pump(0.05)

def esc():
    send(ESC)
    rest(0.3)

def picture(name):
    if not pictures:
        return
    rest(0.5)
    path = os.path.join(pictures, name + ".ppm")
    monitor.sendall(("screendump %s\n" % path).encode())
    rest(1)

serial = connect("serial")
monitor = connect("monitor")
see("Name what you want to see", "the desk", wait=max(1, deadline - time.time()))
picture(scenario + "-first")

if scenario == "nodisk":
    do("new café ₹", "keeps it and goes back", "the page being written")
    send("day one 日本\rsecond line")
    see("second line", "typed words")
    esc()
    see("changed café ₹", "the page kept")
    send("12*30 + 4")
    see("= 364", "a sum answered before Enter")
    esc()
    do("café ₹ into trip", "put café ₹ into trip", "a new constellation in memory")
    do("café ₹ into work", "needs a disk", "the honest limit without a disk")
    do("memory", "galaxies", "the memory report")
    esc()
    send("help\r")
    send(ESC)
    rest(0.1)
    send("memory")
    see("▸ memory", "Escape and a letter sent while a page is being drawn", absent="Everything you have")
    esc()
    do("yesterday", "no moments are kept yet", "no past without a disk")
    do("helm", "aphelion .*▸", "the line shell")
    send("say from helm\r")
    see("from helm\n", "the line shell answering")
    send("desk\r")
    see("☆ trip 1", "the desk again")
elif scenario == "disk-first":
    do("new lisbon plan.txt", "keeps it and goes back", "a new page")
    send("day one\rday two")
    see("day two", "the words")
    esc()
    do("new hotel", "keeps it and goes back", "a second page")
    send("sea view")
    see("sea view", "the words")
    esc()
    do("everything", "2  □|2 +□", "two things")
    send("lisbon plan.txt into tr")
    see("a new constellation", "the line explaining itself")
    send("ip and summer\r")
    see("put lisbon plan.txt into trip and summer", "one thing in two constellations")
    picture("filed")
    do("trip", "things in trip", "the constellation", absent=r"\d+ +□ +hotel")
    do("1 out", "took lisbon plan.txt out of trip", "out of one of them")
    do("undo", "undone: took", "undo")
    do("home", "hotel", "the top")
    do("hotel into trip", "put hotel into trip", "filing the hotel")
    do("hotel away", "threw away hotel", "away", absent=r"\d+ +□ +hotel")
    do("gone", "□ +hotel", "gone")
    do("1 restore", "brought back hotel", "restore")
    do("now", "□ +hotel", "back on the desk")
    do("programs", "echo", "the programs that come with the system")
    send("ech")
    see("named “ech”", "live filtering", absent="argv.exe")
    esc()
    do("echo words for a program", "any key returns", "a program", wait=60)
    see("words for a program", "its output")
    send("x")
    see("★ +echo", "the list again")
    do("learn tidy", "learning tidy", "a routine")
    do("hotel into work", "put hotel into work", "a step of it")
    do("done", "learned", "the routine kept")
    do("new loop.routine", "keeps it and goes back", "a routine written by hand")
    send("loop")
    see("Esc keeps it", "its only line")
    esc()
    do("loop", "too deep", "a routine that calls itself being stopped")
    do("loop.routine away", "threw away loop.routine", "away with it")
    do("moments", "1 +○", "the moments kept so far")
    picture("moments")
    do("1", "the past, as it was", "looking back")
    do("now", "Aphelion|everything", "the present")
    do("work", "things in work", "its constellation")
    do("home", "☆ work 1", "the top")
    picture("home")
    do("sky", "1 trip  2", "the map of all constellations")
    picture("sky")
    do("stars", ".", "the stars")
    rest(1.5)
    picture("stars")
    send("q")
    see("Esc goes back", "the desk after the stars")
elif scenario == "disk-second":
    see("☆ trip 2", "the constellations after a restart")
    do("lisbon plan.txt", "day two", "the page after a restart")
    picture("page")
    esc()
    do("lisbon plan.txt about", "shines in +(trip, summer|summer, trip)", "one thing in two constellations after a restart")
    esc()
    do("undo", "nothing to undo", "undo starting afresh")
    do("hotel out of work", "took hotel out of work", "the place the routine gave it")
    do("tidy", "put hotel into work", "the routine after a restart")
    do("work", "□ +hotel", "its work")
    send("hotel ed")
    see("change hotel", "the grey ending being understood")
    send("\r")
    see("type to change the page", "the editor")
    send("big ")
    esc()
    see("changed hotel", "the change kept")
    do("trip", "things in trip", "the other constellation")
    do("hotel", "big sea view", "the same change seen from there")
    esc()

elif scenario == "moons-first":
    see("☆ sky \\d", "the constellation of the moons")
    do("moons", "● +clock.moon +full", "a page that is kept fresh", wait=30)
    see("● +door.moon +full", "a program that says it is ready", wait=30)
    see("● +guest.moon +full", "one that needed it", wait=30)
    see("× +broken.moon +fallen", "a program that crashes is given up", wait=60)
    see("× +typo.moon +fallen", "a page that makes no sense")
    do("typo.moon", "line 2: \"keep\" is not known", "the reason in plain words")
    esc()
    do("broken.moon", "it ended with status 101, 5 times in a row", "why it was given up")
    see("on purpose", "what the program said, in its diary")
    esc()
    send("door rest")
    see("let door.moon rest until you wake it", "what Enter will do")
    send("\r")
    see("○ +door.moon +new", "a moon at rest")
    see("◑ +guest.moon +eclipsed", "the one that needs it in its shadow")
    do("guest.moon", "eclipsed: it needs door", "and its reason")
    esc()
    do("door wake", "● +door.moon +full", "awake again")
    see("● +guest.moon +full", "and out of the shadow")
    do("guest.moon away", "threw away guest.moon", "throwing a moon away")
    see("typo.moon", "the others", absent="guest.moon +[a-z]+ +just")
    do("undo", "◐ +guest.moon|● +guest.moon", "and taking that back", wait=30)
    see("● +guest.moon +full", "it rises again", wait=30)
    do("edit broken.moon", "type to change the page", "changing a moon")
    for key in ("\x1b[B", "\x1b[F"):
        send(key)
        rest(0.1)
    send("\x7f" * 5 + "stay")
    esc()
    see("changed broken.moon", "the change kept")
    see("● +broken.moon +full", "a repaired moon rises by itself", wait=30)
    picture("moons")

elif scenario == "moons-second":
    do("moons", "● +clock.moon +full", "the clock after a restart", wait=30)
    see("● +broken.moon +full", "the repaired one", wait=30)
    do("window.moon wake", "× +window.moon +fallen", "a Windows program as a moon, which says each time that it failed", wait=60)
    do("window.moon", "it ended with status 3, 5 times in a row", "its status")
    see(r"argv\[2\]=<two>", "its words in the diary")
    esc()
    do("door.diary", "staying[^~]*staying[^~]*staying", "a diary that goes on after a restart")
    esc()

elif scenario == "tools":
    see("☆ tools", "the constellation of tools")
    do("new letter", "keeps it and goes back", "a page")
    send("dear sea")
    see("dear sea", "the words")
    esc()
    do("letter into trip and post", "put letter into trip and post", "one letter in two places")
    send("letter with vim\r")
    see("dear sea[^#]*1,1", "vim with the letter", wait=60)
    picture("vim")
    send("Ahello ")
    see("dear seahello", "typing in vim")
    esc()
    send(":wq\r")
    see("vim finished", "the desk after vim", wait=30)
    do("post", "things in post", "the other constellation")
    do("letter", "dear seahello", "vim's change seen from there")
    esc()
    do("home", "Aphelion", "the top")
    do("trip", "things in trip", "a constellation to work in")
    send("bash\r")
    see("bash-[0-9.]+[$#]", "bash", wait=60)
    send("ls -l; echo sum $((6*7))\r")
    see("letter[^~]*sum 42", "bash seeing only this constellation", wait=30)
    picture("bash")
    send("exit\r")
    see("any key returns", "leaving bash", wait=30)
    send(" ")
    see("things in trip", "the desk")
    do("letter with less", "dear seahello[^~]*letter", "less", wait=60)
    send("q")
    see("less finished", "the desk after less", wait=30)
    send("sqlite3 trip.db \"create table sea(day text); insert into sea values('monday'); select day, count(*) from sea;\"\r")
    see("monday[^\n]*1", "sqlite3", wait=60)
    send(" ")
    see("▒ +trip.db", "its database on the desk")
    picture("tools")

keep()
text = transcript.decode("utf-8", "replace")
for bad in ("UNHANDLED INTERRUPT", "FATAL", "MISMATCH", "KERNEL PANIC", "out of memory"):
    if bad in text:
        fail("the serial log contains " + bad)
send(ESC)
rest(0.3)
send("restart\r")
end = time.time() + 30
while time.time() < end and alive():
    pump(0.3)
if alive():
    fail("the machine did not restart")
print("ok: desk %s, %d things seen" % (scenario, checks))
PY

session() {
    scenario="$1"
    shift
    rm -f "$DIR/serial" "$DIR/monitor"
    if [ "$scenario" != nodisk ]; then set -- -drive "file=$DIR/disk.img,format=raw,if=none,id=d" -device nvme,serial=aph,drive=d; fi
    qemu-system-x86_64 -M q35 $CPU -m 256M -smp "$CORES" -cdrom "$ISO" "$@" -display none -no-reboot \
        -serial "unix:$DIR/serial,server=on,wait=off" -monitor "unix:$DIR/monitor,server=on,wait=off" >/dev/null 2>&1 &
    QPID=$!
    python3 -I "$DIR/session.py" "$scenario" "$DIR" "$QPID" "$LIMIT" "$LOG_DIR/desk-$scenario-$CORES.log" "$PICTURES"
    kill "$QPID" 2>/dev/null || true
    wait "$QPID" 2>/dev/null || true
}

case "${PART:-all}" in all|nodisk) session nodisk ;; esac
qemu-img create -f raw "$DIR/disk.img" 64M >/dev/null
case "${PART:-all}" in
    all|disk)
        session disk-first
        session disk-second
        ;;
esac
case "${PART:-all}" in
    all|moons)
        rm -f "$DIR/disk.img"
        qemu-img create -f raw "$DIR/disk.img" 64M >/dev/null
        mkdir -p "$DIR/sky"
        printf 'about keeps the time\nruns helper write now.txt\nkeeps page now.txt newer than 5 seconds\n' > "$DIR/sky/clock.moon"
        printf 'runs helper stay ready.txt\nkeeps page ready.txt says ready\n' > "$DIR/sky/door.moon"
        printf 'runs helper stay\nneeds door\n' > "$DIR/sky/guest.moon"
        printf 'about crashes\nruns helper panic\n' > "$DIR/sky/broken.moon"
        printf 'runs helper stay\nkeep running\n' > "$DIR/sky/typo.moon"
        printf 'runs argv.exe one two\nkeeps page window.txt exists\nrises asked\n' > "$DIR/sky/window.moon"
        cp build/rust/helper.apx "$DIR/sky/helper.apx"
        for f in "$DIR"/sky/*; do printf '/sky/%s\t%s\n' "$(basename "$f")" "$f"; done > "$DIR/moons.list"
        { "$STELLARFS" mkfs "$DIR/disk.img" && "$STELLARFS" load "$DIR/disk.img" "$DIR/moons.list"; } > "$DIR/fs.log" 2>&1 || { cat "$DIR/fs.log"; exit 1; }
        session moons-first
        session moons-second
        ;;
esac
case "${PART:-all}" in
    all|tools)
        for tool in bash vim less sqlite3; do
            command -v "$tool" >/dev/null || { echo "skipped: desk tools ($tool is not on this computer)"; exit 0; }
        done
        rm -f "$DIR/disk.img"
        sh tools/load-tools.sh "$DIR/disk.img" bash vim less sqlite3 ls
        session tools
        ;;
esac
