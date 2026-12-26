#!/bin/sh
set -eu

GAME="${1:-}"
CORES="${2:-2}"
ISO="${ISO:-build/aphelion-shell.iso}"
DESK_ISO="${DESK_ISO:-build/aphelion-desk.iso}"
STELLARFS="${STELLARFS:-build/stellarfs}"
LIMIT="${BOOT_TIMEOUT:-180}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
ACCEL="${ACCEL:-tcg}"
if [ -z "$GAME" ] || [ ! -f "$GAME/NetHack.exe" ]; then
    echo "usage: tools/ci-nethack.sh <directory filled by tools/get-nethack.sh> [cores]" >&2
    exit 2
fi
case "$ACCEL" in
    tcg) CPU="-cpu max" ;;
    kvm) CPU="-enable-kvm -cpu host,+invtsc" ;;
    *) echo "unknown ACCEL: $ACCEL (tcg or kvm)" >&2; exit 2 ;;
esac

mkdir -p "$LOG_DIR"
DIR="$(mktemp -d)"
QPID=""
trap '[ -z "$QPID" ] || kill "$QPID" 2>/dev/null || true; rm -rf "$DIR"' EXIT

GAME="$(cd "$GAME" && pwd)"
for f in NetHack.exe Guidebook.txt nhdat500 symbols opthelp record license sysconf.template nethackrc.template; do printf '/nethack/%s\t%s\n' "$f" "$GAME/$f"; done >"$DIR/list"
echo 'bring a lamp' >"$DIR/plan"
printf '/trip/plan.txt\t%s\n' "$DIR/plan" >>"$DIR/list"
truncate -s 64M "$DIR/disk.img"
{ "$STELLARFS" mkfs "$DIR/disk.img" && "$STELLARFS" load "$DIR/disk.img" "$DIR/list"; } >"$DIR/fs.log" 2>&1 || { cat "$DIR/fs.log"; exit 1; }

play() {
    rm -f "$DIR/serial"
    qemu-system-x86_64 -M q35 $CPU -m 512M -smp "$CORES" -cdrom "$1" -drive "file=$DIR/disk.img,if=none,id=d0,format=raw" -device "virtio-blk-pci,drive=d0" \
        -display none -no-reboot -monitor none -serial "unix:$DIR/serial,server=on,wait=off" >/dev/null 2>&1 &
    QPID=$!
    python3 -I "$DIR/play.py" "$DIR/serial" "$LIMIT" "$LOG_DIR/nethack$3-$ACCEL-$CORES.log" "$2"
    kill "$QPID" 2>/dev/null || true
    wait "$QPID" 2>/dev/null || true
    QPID=""
}

cat >"$DIR/play.py" <<'PY'
import os, re, select, socket, sys, time

exec(compile(open("tools/glass.py").read(), "tools/glass.py", "exec"))
path, limit, log_path, face = sys.argv[1], float(sys.argv[2]), sys.argv[3], sys.argv[4]
deadline = time.time() + limit
glass, seen, checks = Glass(), bytearray(), 0
PROMPT = r"disk:/nethack\S*(?: [\d.]+m?s)? ▸(?: {10}|\n|$)"

def stop(message, code):
    with open(log_path, "wb") as f:
        f.write(seen)
    print(message)
    sys.exit(code)

def fail(reason):
    stop("FAIL (%s): %s\n%s" % (log_path, reason, glass.show()), 1)

while not os.path.exists(path):
    if time.time() > deadline:
        fail("QEMU never opened its serial socket")
    time.sleep(0.1)
sock = socket.socket(socket.AF_UNIX)
sock.connect(path)

def look(wait):
    if not select.select([sock], [], [], wait)[0]:
        return False
    data = sock.recv(65536)
    if not data:
        fail("QEMU closed the serial line")
    seen.extend(data)
    glass.feed(data)
    return True

def quiet():
    while look(0.25):
        if time.time() > deadline:
            fail("the screen never came to rest")

def until(pattern, what):
    global checks
    rx = re.compile(pattern, re.S)
    while True:
        m = rx.search(glass.show())
        if m:
            quiet()
            m = rx.search(glass.show())
            if m:
                break
        if time.time() > deadline:
            fail("never saw " + (what or "a screen of the game"))
        look(0.2)
    if what:
        checks += 1
        print("ok    " + what)
    return m

def press(keys):
    for c in keys.encode():
        sock.sendall(bytes([c]))
        look(0.01)

def into_the_dungeon(command, what):
    press(command + "\r")
    prompts = 0
    while True:
        until(r"--More--|>>|tutorial\?|Dlvl:\d|exit status [1-9]\d*\s+[^\n]*" + PROMPT + r"|finished with status", "")
        text = glass.show()
        if re.search("exit status|finished with status", text) and "Dlvl:" not in text:
            fail("the game ended early")
        if "tutorial?" in text:
            press("n")
        elif "--More--" in text or re.search(r">>[^\n]*\n?", text):
            press(" ")
        else:
            break
        prompts += 1
        if prompts > 12:
            fail("the game keeps asking")
        quiet()
        if glass.show() == text:
            time.sleep(0.3)
    return until(r"Dlvl:1 .*?T:(\d+)", what)

def save():
    press("S")
    until(r"Really save\?", "")
    press("y")
    until(r"any key returns to the desk", "the game is saved and the Desk waits for a key")
    press(" ")

if face == "shell":
    until(r"▸", "the shell prompt")
    press("go disk:/nethack\r")
    until(PROMPT, "the folder of the game")
    press("run NetHack.exe --version\r")
    until(r"NetHack Version 5\.0\.0.*exit status 0", "its version")
    turn = int(into_the_dungeon("run NetHack.exe -uVega-Val-Hum-Fem-Neu", "a new Valkyrie stands on the first level").group(1))
    until(r"\[Vega the Stripling", "with her name and rank")
    until(r"[│─┌┐└┘]", "walls drawn as lines")
    press("xxxx")
    quiet()
    while "--More--" in glass.show():
        press(" ")
        quiet()
    later = int(until(r"Dlvl:1 .*?T:(\d+)", "time passes in the dungeon").group(1))
    if later <= turn:
        fail("no turn has passed: %d, then %d" % (turn, later))
    press("i")
    until(r"Weapons.*Armor.*shield.*Comestibles", "her pack is shown over the map")
    press("\x1b")
    quiet()
    press("S")
    until(r"Really save\?", "a question before saving")
    press("y")
    until(r"exit status 0\s+[^\n]*" + PROMPT, "the game is saved and ends")
    again = int(into_the_dungeon("run NetHack.exe -uVega -wcurses", "the saved game goes on, in windows this time").group(1))
    if again < later:
        fail("the saved game is from turn %d, not %d" % (again, later))
    until(r"┌─{40,}┐.*welcome back to NetHack.*└─{40,}┘.*┌─{40,}┐.*Vega the", "the message, map and status windows have frames")
    press("i")
    until(r"┌─+┐.*Weapons.*Armor.*shield", "and so has her pack")
    press("\x1b")
    quiet()
    press("S")
    until(r"Really save\?", "the question again")
    press("y")
    until(r"Saving", "saving")
    press(" ")
    until(r"Be seeing you\.\.\.\s+exit status 0\s+[^\n]*" + PROMPT, "leaving closes the windows")
    if re.search("[┌┐└┘│]", glass.show()):
        fail("a window is left behind")
    press("list Profile/AppData/Local/NetHack/5.0\r")
    until(r"Vega", "the saved game is a file in the folder of the user")
    done = "ok: the unmodified NetHack.exe is played, saved and played on in both of its displays on Aphelion"
else:
    until(r"☆ nethack", "the game and a trip on the Desk")
    into_the_dungeon("nethack.exe -uVega-Val-Hum-Fem-Neu", "typing its name on the front page starts the game")
    save()
    until(r"☆ nethack", "the front page again")
    until(r"☆ nethack \d+ +☆ trip 1 *\n", "with no new constellation")
    until(r"■ +Profile [^\n]* nethack", "since the game keeps its files beside it")
    first = int(into_the_dungeon("nethack.exe -uVega", "and the next time it goes on with the saved game").group(1))
    until(r"\[Vega the Stripling", "with the same hero")
    save()
    press("trip\r")
    until(r"things in trip", "another constellation")
    into_the_dungeon("nethack.exe -uOrion-Val-Hum-Fem-Neu", "the game starts there too")
    until(r"\[Orion the Stripling", "with a hero of its own")
    save()
    done = "ok: the unmodified NetHack.exe starts from the front page of the Desk and from another constellation, and keeps its games"

text = seen.decode("utf-8", "replace")
for bad in ("UNHANDLED INTERRUPT", "FATAL", "KERNEL PANIC", "MISMATCH"):
    if bad in text:
        fail("the serial log contains " + bad)
stop(done + " (%d checks)" % checks, 0)
PY

play "$ISO" shell ""
play "$DESK_ISO" desk -desk
