#!/bin/sh
set -eu

ISO="${ISO:-build/aphelion-shell.iso}"
CORES="${1:-2}"
LIMIT="${SHELL_TIMEOUT:-120}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
ACCEL="${ACCEL:-tcg}"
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
import os, re, socket, sys, time

scenario, directory, qpid, limit, log_path = sys.argv[1], sys.argv[2], int(sys.argv[3]), float(sys.argv[4]), sys.argv[5]
deadline = time.time() + limit
transcript = bytearray()
PROMPT = "▸"

def alive():
    try:
        os.kill(qpid, 0)
        with open("/proc/%d/stat" % qpid) as f:
            return f.read().split()[2] != "Z"
    except (OSError, IOError):
        return False

def fail(reason):
    with open(log_path, "wb") as f:
        f.write(transcript)
    tail = COLOUR.sub(b"", bytes(transcript)).decode("utf-8", "replace")
    tail = re.sub(r"[^\n]*\r(?!\n)", "", tail).replace("\r", "")[-2200:]
    print("FAIL (shell %s, %s): %s\n%s" % (scenario, log_path, reason, tail))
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
        time.sleep(0.2)
    fail("QEMU never opened the %s socket" % name)

def pump(sock, seconds):
    end = time.time() + seconds
    while time.time() < end:
        try:
            data = sock.recv(4096)
            if not data:
                return False
            transcript.extend(data)
        except BlockingIOError:
            time.sleep(0.05)
    return True

COLOUR = re.compile(rb"\x1b(?:\[[0-9;?]*[A-Za-z]|\][^\x07]*\x07)")

def shown(start):
    text, at = bytearray(), []
    raw = bytes(transcript[start:])
    end = 0
    for m in COLOUR.finditer(raw):
        text += raw[end:m.start()]
        at.extend(range(end, m.start()))
        end = m.end()
    text += raw[end:]
    at.extend(range(end, len(raw)))
    return bytes(text), at

def expect(sock, pattern, what, wait=20, after=None):
    rx = re.compile(pattern.encode("utf-8"), re.S)
    start = len(transcript) if after is None else after
    end = min(time.time() + wait, deadline)
    more = True
    while True:
        text, at = shown(start)
        m = rx.search(text)
        if m:
            return start + (at[m.end() - 1] + 1 if m.end() else 0)
        if not more or time.time() >= end:
            fail("expected %s" % what)
        more = pump(sock, 0.2)

def send(sock, data):
    sock.sendall(data if isinstance(data, bytes) else data.encode("utf-8"))

def run(sock, line, pattern, what, wait=20):
    mark = len(transcript)
    send(sock, line + "\r")
    got = expect(sock, "\r\n" + pattern.replace(".*", ".*?"), what, wait=wait, after=mark)
    expect(sock, PROMPT, "the prompt after %s" % what, wait=wait, after=got)

def finish(serial, monitor, closing):
    send(serial, "restart\r")
    end = time.time() + 30
    while time.time() < end and alive():
        pump(serial, 0.3)
    if alive():
        fail("the machine did not reset after the restart command")
    text = transcript.decode("utf-8", "replace")
    for bad in ("UNHANDLED INTERRUPT", "FATAL", "MISMATCH", "KERNEL PANIC", "two commands are called"):
        if bad in text:
            fail("the serial log contains " + bad)
    with open(log_path, "wb") as f:
        f.write(transcript)
    print("ok: " + closing)

serial = connect("serial")
monitor = connect("monitor")

expect(serial, PROMPT, "the shell prompt", wait=max(1, deadline - time.time()))
if scenario == "nodisk":
    run(serial, "say café ₹ Ω | write ram:/u8", "", "writing Unicode to a file")
    run(serial, "read ram:/u8", "café ₹ Ω\r\n", "reading Unicode back")
    run(serial, "say x | write ram:/naïve-₹", "", "a Unicode file name")
    run(serial, "list ram:/", ".*naïve-₹", "the Unicode file name in a list")
    run(serial, "read ram:/u8 | find Ω | count", ".*rows.*\r\n@1 +1\r\n", "text flowing into rows and being counted")
    run(serial, "read ram:/u8 | find fold: yes CAF | pick text", ".*café ₹ Ω\r\n", "a case-folded match through a pipe")
    run(serial, "read ram:/u8 | find ₹ | pick line", ".*line.*\r\n@1 +1\r\n", "a non-ASCII match reporting its line")
    run(serial, "realms", ".*sys.*ram.*disk.*snap", "the realm rows")
    run(serial, "realms | where realm = sys | pick access", "read-only\r\n", "realm rows filtered by a typed column")
    run(serial, "read sys:/version", ".*Aphelion x86_64", "the sys realm version file")
    run(serial, "read sys:/memory", ".*[0-9]", "the sys realm memory file")
    run(serial, "read sys:/realms", ".*disk", "the sys realm list of realms")
    run(serial, "plant parents: yes ram:/d/e", "", "plant with parents")
    run(serial, "copy ram:/u8 ram:/d/e/copy", "", "copy")
    run(serial, "read ram:/d/e/copy", "café ₹ Ω\r\n", "the copied file")
    run(serial, "copy ram:/u8 ram:/d/e/copy", ".*already exists", "copy refusing to overwrite")
    run(serial, "move ram:/d/e/copy ram:/d/moved", "", "move")
    run(serial, "list ram:/d/e", ".*0 rows", "the emptied directory")
    run(serial, "delete tree: yes ram:/d", "", "delete tree")
    run(serial, "list ram:/d !> say rc=@status", ".*rc=1", "list failing on a removed directory, then the else link")
    run(serial, "bind v hello; say @v @status", "hello 0\r\n", "bound values")
    run(serial, "say a; fail; say @status", "a\r\n.*1\r\n", "status")
    run(serial, "ok => say then !> say else", "then\r\n", "the then link")
    run(serial, "fail => say then !> say else", ".*else\r\n", "the else link")
    run(serial, "say one two three | count", ".*lines.*words.*\r\n@1 +1 +3 +14 +14\r\n", "counting text")
    run(serial, "kindle erase", ".*no block device", "kindle without a disk")
    run(serial, "epoch take", ".*no disk volume", "epoch without a disk volume")
    run(serial, "read ram:/missing", ".*not found", "an error for a missing file")
    run(serial, "cat ram:/u8", ".*unknown command: cat", "Unix command names being absent")
    run(serial, "list depth: 0", ".*depth: takes a number", "a named option out of range")
    run(serial, "list dpth: 1", ".*does not take the option dpth:", "an unknown named option")
    run(serial, "plant parents: yes ram:/lt/a/b; go ram:/lt/a/b; here", "ram:/lt/a/b\r\n", "here after go into a nested directory")
    run(serial, "go ../..; here", "ram:/lt\r\n", "go .. walking up the parent lenses")
    run(serial, "say hi | write a/f; read a/f", "hi\r\n", "a relative path resolved from the current lens")
    run(serial, "go a/b; read ../f; back; here", "hi\r\n.*ram:/lt\r\n", "a relative read through .. and back")
    run(serial, "go ../../../..; here", "ram:/\r\n", "go above the root stopping at the root")
    run(serial, "go ram:/lt; spark ./c:d; list", ".*c:d", "a file name with a colon")
    run(serial, "probe sys:/version", ".*sys.*read-only", "a probe reporting its read-only realm")
    run(serial, "say x | write sys:/version", ".*read-only", "a write to a probe being refused")
    run(serial, "read sys:/uptime", ".*uptime_ms: [0-9]+", "the uptime probe as key: value text")
    run(serial, "read sys:/cpus", ".*sun\\.0: apic=[0-9]+ state=", "the cpus probe, one line per sun")
    run(serial, "read sys:/tasks", ".*task\\.[0-9]+: state=.*name=helm", "the tasks probe, one line per satellite")
    run(serial, "delete tree: yes ram:/lt; go ram:/", "", "cleaning up")
    run(serial, "orbit | where name = helm | pick name", ".*helm\r\n", "orbit rows filtered by name")
    run(serial, "orbit | where ring >= 0", ".*id +state +ring +sun +switches +name", "a terminal getting an aligned table")
    run(serial, "orbit | order switches down: yes | first 1 | pick id", ".*id.*\r\n@1 +[0-9]+\r\n", "orbit rows ordered by a number")
    run(serial, "orbit | where switches > 0 | pick name state | first 1", ".*name +state", "pick keeping only the named columns")
    run(serial, "suns", ".*sun +apic +state +queued +running", "the sun rows")
    run(serial, "memory", ".*universe.*heap.*ram realm", "the memory rows")
    run(serial, "list ram:/apps | pick name", ".*argv.exe.*argv32.exe.*console.exe.*crt.exe.*dllchain.dll.*dlldata.dll.*dllfail.dll.*dlllate.dll.*dllmath.dll.*dllplug.dll.*dyn.exe.*echo.*elfhost.*except.exe.*files.exe.*gnucxx.exe.*hello.*k32.exe.*libbase.dylib.*libextra.dylib.*linux.elf.*linux32.elf.*linuxpie.elf.*macos.*memory.exe.*pehost.*pehost32.*plugin.dylib.*procs.exe.*procs32.exe.*stdio.exe.*sysio.exe.*teb.exe.*thrdll.dll.*threads.exe.*tlscb.exe.*typing.exe.*typing32.exe.*ucrt.exe", "the bundled programs installed in ram:/apps")
    run(serial, "run hello", ".*exit status 42", "a native program run from the shell", wait=40)
    run(serial, "run linux.elf", ".*every check passed.*exit status 11", "a Linux program using files, memory, signals, threads and a child, run from the shell", wait=40)
    run(serial, "run linuxpie.elf", ".*every check passed.*exit status 11", "the same program built to load at any address", wait=40)
    run(serial, "run linux32.elf", ".*every check passed.*exit status 11", "the same program built for 32-bit processors", wait=40)
    run(serial, "run macos", ".*macOS suite: [0-9]+ checks, 0 failed.*exit status 0", "a macOS program using files, memory, signals, threads, libraries and children, run from the shell", wait=60)
    run(serial, "run stdio.exe", ".*Hello World.*exit status 0", "a Windows program using printf, run through the PE host from the shell", wait=40)
    run(serial, "run crt.exe", ".*exit status 7", "a Windows program's exit code coming back to the shell", wait=40)
    run(serial, "run ucrt.exe", ".*done failures=0.*exit handler 1.*exit status 7", "a Windows program linked against the universal C runtime, run through the PE host from the shell", wait=40)
    run(serial, "run dyn.exe", ".*done failures=0.*dllplug reason=0.*exit status 7", "a Windows program loading DLL files from the shell, statically and at run time, with its DLLs initialised and detached in order", wait=60)
    run(serial, "run sysio.exe", ".*sysio clock: .*sysio search: .*sysio done failures=0.*exit status 6", "a Windows program reading the clock, listing the program directory and reading its own file, from the shell", wait=60)
    run(serial, "run threads.exe", ".*threads done failures=0.*exit status 0", "a Windows program running threads, events, mutexes, semaphores, SRW locks and thread-local storage, from the shell", wait=120)
    run(serial, "run except.exe", ".*except done failures=0.*signal handler ran.*exit status 12", "a Windows program throwing and catching structured and C++ exceptions, with its last fault reaching its own handler", wait=120)
    run(serial, "run gnucxx.exe", ".*gnucxx done failures=0.*gnucxx filter c0000005.*exit status", "a MinGW C++ program with its own runtime doing the same", wait=120)
    run(serial, "run memory.exe", ".*memory done failures=0.*exit status 14", "a Windows program reserving memory, mapping files, writing code and running it, with a DLL loaded at its first call", wait=120)
    run(serial, "run procs.exe", ".*procs done failures=0.*exit status 21", "a Windows program that starts children, talks to them through pipes and collects them through a completion port", wait=120)
    run(serial, "run files.exe", ".*files done failures=0.*exit status 4", "a Windows program making, writing, listing, moving, copying and deleting files and directories in the shell's current directory", wait=120)
    run(serial, "plant parents: yes ram:/w/x; copy ram:/u8 ram:/w/x/keep; go ram:/w/x; run files.exe; go ram:/", ".*files done failures=0.*exit status 4", "the same program run from a subdirectory", wait=120)
    run(serial, "list ram:/w/x | pick name", ".*keep", "leaving that subdirectory as it found it")
    run(serial, "delete tree: yes ram:/w", "", "cleaning up")
    run(serial, "run echo a \"b c\" d", ".*a b c d.*exit status 0", "a native program given arguments from the shell", wait=40)
    run(serial, "echo spoken plainly", ".*spoken plainly", "a program name typed on its own running it", wait=40)
    run(serial, "say | argv one \"two three\"", ".*argc=3.*argv\\[0\\]=<argv.exe>.*argv\\[2\\]=<two three>.*SHELL=<helm>.*stdin 1 bytes", "a Windows program found without its suffix, given arguments and the shell's environment", wait=60)
    run(serial, "say abc | argv32 one \"two three\"", ".*argc=3.*argv\\[0\\]=<argv32.exe>.*argv\\[2\\]=<two three>.*SHELL=<helm>.*stdin 4 bytes.*abc", "a 32-bit Windows program given the same", wait=60)
    run(serial, "run procs.exe start procs32.exe start procs.exe exit 7", ".*32 bits saw procs.exe end with 7.*64 bits saw procs32.exe end with 8.*exit status 9", "a 64-bit Windows program starting a 32-bit one, which starts a 64-bit one", wait=60)
    mark = len(transcript)
    send(serial, "run argv\r")
    got = expect(serial, "SHELL=<helm>", "a Windows program waiting for typed input", wait=60, after=mark)
    send(serial, "tyxx\x08\x08ped\r")
    send(serial, "\x1a\r")
    got = expect(serial, "stdin 7 bytes.*typed.*exit status 1", "a typed line, corrected with Backspace, reaching a Windows program", wait=20, after=got)
    expect(serial, PROMPT, "the prompt after typed input", wait=10, after=got)
    mark = len(transcript)
    send(serial, "run argv\r")
    got = expect(serial, "SHELL=<helm>", "a Windows program waiting again", wait=60, after=mark)
    send(serial, "\x1c")
    got = expect(serial, "stopped", "Ctrl+\\\\ stopping a program", wait=20, after=got)
    expect(serial, PROMPT, "the prompt after stopping a program", wait=10, after=got)
    run(serial, "say abc | argv", ".*stdin 4 bytes.*abc", "text from a pipeline arriving on a Windows program's standard input", wait=60)
    run(serial, "list ram:/apps | pick name | echo", ".*argv.exe.*sysio.exe", "a table flattened to text as a native program's standard input", wait=60)
    run(serial, "run sysfuzz 7", ".*0 anomalies, 0 failed checks.*seed 7.*exit status 0", "the syscall fuzzer started from the shell with a seed", wait=120)
    run(serial, "run nosuch.exe", ".*no such program", "a missing program being reported")
    run(serial, "run ../hello", ".*nothing at that path", "a path that leads nowhere")
    run(serial, "run apps/hello", ".*exit status 42", "a program run by its path", wait=40)
    run(serial, "run ram:/u8", ".*not a program this system can run", "a text file not being run")
    run(serial, "console", ".*console: kind=stream rights=rw[-a-z]* readable=(yes|no) writable=yes", "the console lens the shell holds")
    run(serial, "read sys:/log | first 1", ".*log\\.[0-9]+: ", "the kernel log as a keyed probe")

    for typing in ("typing.exe", "typing32.exe"):
        mark = len(transcript)
        send(serial, "run " + typing + "\r")
        asked = mark
        for what, keys in (("letter", "a"), ("arrow", "\x1b[A"), ("event", "\x1b[C"), ("control", "\x02"), ("hidden", "secret\r"), ("shown", "cafx\x7fé₹\r"), ("break", "\x03")):
            asked = expect(serial, what + "\\?\r\n", "a Windows program asking for its keys: " + what, wait=60, after=asked)
            send(serial, keys)
        got = expect(serial, "typing done failures=0.*exit status 5", "a Windows program reading single keys, arrows, hidden and corrected lines and Ctrl+C, and placing coloured text", wait=30, after=asked)
        if b"secret" in shown(mark)[0]:
            fail("a line typed with echo off was shown")
        expect(serial, PROMPT, "the prompt after " + typing, wait=10, after=got)
    for game, begun in (("snake", "That was it"), ("pacman", "10  Best 10")):
        mark = len(transcript)
        send(serial, "run " + game + ".exe\r")
        got = expect(serial, "An arrow key starts", "a Windows game filling the screen: " + game, wait=60, after=mark)
        send(serial, "\x1b[C")
        got = expect(serial, begun, "the game being played: " + game, wait=40, after=got)
        send(serial, "\x1b")
        got = expect(serial, game + ": best [0-9]+.*exit status 0", "the game ending and the text being back: " + game, wait=20, after=got)
        expect(serial, PROMPT, "the prompt after the game", wait=10, after=got)
    mark = len(transcript)
    send(serial, "run threads.exe\r")
    time.sleep(0.5)
    send(serial, "say typed ahead\r")
    got = expect(serial, "threads done failures=0.*exit status 0.*\r\ntyped ahead\r\n", "keys typed while a program runs reaching the shell afterwards", wait=120, after=mark)
    expect(serial, PROMPT, "the prompt after typing ahead", wait=10, after=got)
    run(serial, "= 15% of 240", "36\r\n", "a sum worked out")
    run(serial, "= 3GiB in MiB", ".*3072", "a sum with sizes")
    run(serial, "= 1 / 0", ".*zero", "a sum without an answer")
    run(serial, "say one two | each { say got @it }", "got one two\r\n", "a block run for each row")
    run(serial, "repeat 3 { say round @it }", "round 1\r\nround 2\r\nround 3\r\n", "a block run three times")
    run(serial, "{ say one ; say two } | count", ".*lines.*words.*\r\n@1 +2 +2", "a block as one command")
    run(serial, "teach greet who { say hello @who }", "", "teaching a word")
    run(serial, "greet Ada", "hello Ada\r\n", "using a taught word")
    run(serial, "greet", ".*who", "a taught word asking for what it needs")
    run(serial, "teach", ".*greet", "the list of taught words")
    run(serial, "forget greet; greet Ada", ".*unknown command: greet|.*greet", "forgetting a word")
    run(serial, "list ram:/apps | first 2", ".*2 rows", "rows to come back to")
    run(serial, "that | pick name | count", ".*rows.*\r\n@1 +2\r\n", "the last result used again")
    run(serial, "say precious | write ram:/keep", "", "a file to change")
    run(serial, "delete ram:/keep", "", "deleting it")
    run(serial, "undo; read ram:/keep", ".*back: ram:/keep\r\nprecious\r\n", "a deleted file brought back")
    run(serial, "say newer | write ram:/keep", "", "overwriting it")
    run(serial, "read ram:/keep", "newer\r\n", "the newer text")
    run(serial, "undo; read ram:/keep", ".*back: ram:/keep\r\nprecious\r\n", "an overwritten file brought back")
    run(serial, "delete ram:/keep", "", "cleaning up")
    run(serial, "plant ram:/t; say 'say from a script' | write ram:/t/s; script ram:/t/s", ".*from a script", "a script file")
    run(serial, "outline ram:/t", ".*s", "a folder drawn as a tree")
    run(serial, "delete tree: yes ram:/t", "", "cleaning up")
    run(serial, "say old | etch ram:/o; twin ram:/o ram:/o2; drift ram:/o2 ram:/o3; beacon ram:/o3 | seek old | tally; fade ram:/o ram:/o3; chart ram:/apps | first 1", ".*rows.*\r\n@1 +1\r\n.*1 row", "the older words still working")
    run(serial, "rn hello", ".*run", "a slip of the finger being answered with a near word")
    mark = len(transcript)
    send(serial, "watch { age } every: 1\r")
    got = expect(serial, "up [0-9]+h.*up [0-9]+h", "a watched block running again", wait=15, after=mark)
    send(serial, "q")
    expect(serial, PROMPT, "the prompt after watching", wait=15, after=got)
    mark = len(transcript)
    send(serial, "sky\r")
    time.sleep(1.5)
    send(serial, " ")
    expect(serial, "\\S" + ".*" + PROMPT, "the prompt after the stars", wait=15, after=mark)

    send(serial, "read ram:/u\t")
    expect(serial, "read ram:/u8", "tab completion of a path", wait=10)
    mark = len(transcript)
    send(serial, "\r")
    got = expect(serial, "\r\ncafé ₹ Ω\r\n", "the completed command running", wait=10, after=mark)
    expect(serial, PROMPT, "the prompt after completion", wait=10, after=got)

    send(serial, "\x1b[A")
    expect(serial, "read ram:/u8", "history recall with the up arrow", wait=10)
    send(serial, "\x03")
    got = expect(serial, "\\^C", "control-C cancelling the line", wait=10)
    expect(serial, PROMPT, "a fresh prompt after control-C", wait=10, after=got)

    run(serial, "recall | last 2", ".*command.*read ram:/u8.*recall", "history as rows")
    run(serial, "comet recall", ".*every conversation with another computer has ended", "ending what goes on with other computers")
    run(serial, "help", ".*sunset", "the help text")
    run(serial, "help syntax", ".*=>", "the syntax help")

    run(serial, "say a =>", ".*missing command", "a malformed line being rejected without hanging", wait=10)
    mark = len(transcript)
    send(serial, "wait 20000\r")
    time.sleep(1.5)
    send(serial, "\x03")
    got = expect(serial, "\\^C|interrupt", "control-C interrupting a running command", wait=10, after=mark)
    expect(serial, PROMPT, "the prompt after an interrupted command", wait=10, after=got)
    mark = len(transcript)
    send(serial, "wait 1500\r")
    time.sleep(0.5)
    long = "say " + "0123456789" * 9
    send(serial, long + "\rsay and the next\r")
    got = expect(serial, "\r\n" + long[4:] + "\r\n.*\r\nand the next\r\n", "two lines typed ahead, one of them long, staying two lines", wait=20, after=mark)
    expect(serial, PROMPT, "the prompt after typing two lines ahead", wait=10, after=got)

    for key in "age":
        send(monitor, "sendkey %s\n" % key)
        time.sleep(0.15)
    send(monitor, "sendkey ret\n")
    got = expect(serial, "\r\n  up [0-9]+h [0-9]+m [0-9]+s", "age typed on the emulated PS/2 keyboard", wait=15)
    expect(serial, PROMPT, "the prompt after the PS/2 command", wait=10, after=got)

    send(monitor, "sendkey shift-h\n")
    expect(serial, "H", "a shifted letter from the PS/2 keyboard", wait=10)
    send(serial, "\x15")

    run(serial, "log 600", ".*\\[", "the kernel log tail")
    finish(serial, monitor, "shell mode without a disk: Unicode files, typed rows, links, realms, completion, interrupt, PS/2 and serial input, log and restart")

if scenario == "disk-first":
    run(serial, "list disk:/", ".*0 rows", "a blank disk being formatted and mounted at boot")
    run(serial, "kindle", ".*usage: kindle erase", "kindle asking for the erase word")
    run(serial, "kindle erase", ".*refusing to erase", "kindle refusing to erase the volume created at boot")
    run(serial, "plant parents: yes disk:/proj/src", "", "plant on the disk")
    run(serial, "say persisted ₹ | write disk:/proj/src/main", "", "writing a file to the disk")
    run(serial, "read disk:/proj/src/main", "persisted ₹\r\n", "reading it back")
    run(serial, "epoch take", ".*epoch 1 taken", "taking an epoch")
    run(serial, "epoch", ".*epoch.*path.*\r\n.*1 +snap:/1", "the epoch rows")
    run(serial, "say changed | write disk:/proj/src/main", "", "overwriting after the epoch")
    run(serial, "read snap:/1/proj/src/main", "persisted ₹\r\n", "the epoch keeping the old contents")
    run(serial, "read disk:/proj/src/main", "changed\r\n", "the live file")
    run(serial, "go snap:/1/proj/src; read main; here", "persisted ₹\r\n.*snap:/1/proj/src\r\n", "a relative read inside an epoch")
    run(serial, "go disk:/proj/src; read main; go ..; here", "changed\r\n.*disk:/proj\r\n", "relative paths on the disk")
    run(serial, "go ram:/", "", "back to ram")
    run(serial, "delete snap:/1/proj/src/main", ".*read-only", "epochs being read-only")
    run(serial, "copy tree: yes snap:/1/proj disk:/restored", "", "restoring a tree from an epoch")
    run(serial, "read disk:/restored/src/main", "persisted ₹\r\n", "the restored file")
    run(serial, "say big | write ram:/b; copy ram:/b disk:/b; read disk:/b", "big\r\n", "copying across realms")
    run(serial, "list disk:/ | where kind = dir | pick name", ".*proj.*restored", "directories on the disk found with a typed filter")
    run(serial, "audit deep: yes", ".*volume is consistent", "a deep audit")
    run(serial, "read sys:/storage", ".*", "the storage description")
    run(serial, "settle", "", "settle")
    finish(serial, monitor, "shell mode on a blank disk formatted at boot: disk and epoch realms, deep audit")

if scenario == "disk-second":
    run(serial, "read disk:/proj/src/main", "changed\r\n", "the file written in the previous boot")
    run(serial, "read disk:/restored/src/main", "persisted ₹\r\n", "the restored tree written in the previous boot")
    run(serial, "read disk:/b", "big\r\n", "the cross-realm copy written in the previous boot")
    run(serial, "go disk:/proj/src; read main; here", "changed\r\n.*disk:/proj/src\r\n", "the previous boot's file by a relative path")
    run(serial, "go ram:/", "", "back to ram")
    run(serial, "read snap:/1/proj/src/main", "persisted ₹\r\n", "the epoch surviving the restart")
    run(serial, "kindle erase", ".*refusing to erase", "kindle refusing to erase a mounted volume after the restart")
    run(serial, "audit", ".*volume is consistent", "an audit after the restart")
    finish(serial, monitor, "shell mode on the persisted disk: files, tree restore and epoch survived a restart")
PY

session() {
    scenario="$1"
    disk="$2"
    rm -f "$DIR/serial" "$DIR/monitor"
    if [ -n "$disk" ]; then
        set -- -drive "file=$disk,if=none,id=d0,format=raw" -device "virtio-blk-pci,drive=d0"
    else
        set --
    fi
    qemu-system-x86_64 -M q35 $CPU -m 256M -smp "$CORES" -cdrom "$ISO" "$@" -display none -no-reboot \
        -serial "unix:$DIR/serial,server=on,wait=off" -monitor "unix:$DIR/monitor,server=on,wait=off" >/dev/null 2>&1 &
    QPID=$!
    python3 -I "$DIR/session.py" "$scenario" "$DIR" "$QPID" "$LIMIT" "$LOG_DIR/shell-$scenario-$CORES.log"
    kill "$QPID" 2>/dev/null || true
    wait "$QPID" 2>/dev/null || true
}

session nodisk ""

qemu-img create -f raw "$DIR/disk.img" 64M >/dev/null
session disk-first "$DIR/disk.img"
session disk-second "$DIR/disk.img"
