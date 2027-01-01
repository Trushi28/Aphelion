import fcntl, functools, os, pty, re, select, shlex, shutil, signal, socket, struct, subprocess, sys, termios, time

print = functools.partial(print, flush=True)
USAGE = "usage: linux-compare.py <iso> <stellarfs> <work dir> <log> <cores> <kvm|tcg> <program dir> <cases file> [extra files to put in the working folder...]"
if len(sys.argv) < 9:
    sys.exit(USAGE)
iso, stellarfs, work, log_path, cores, accel, programs, cases_path = sys.argv[1:9]
extra = sys.argv[9:]
LIMIT = float(os.environ.get("CASE_LIMIT", "25" if accel == "kvm" else "120"))
SHOW = int(os.environ.get("SHOW", "6"))
LOADER = os.environ.get("LOADER")

PIPE, TERMINAL, TALK = range(3)
# These print a folder in the order in which the file system gives it, and no file system promises one.
ORDERLESS = ("find",)
cases = []
for line in open(cases_path):
    line = line.rstrip("\n")
    if not line.strip() or line.startswith("#"):
        continue
    if line.startswith("\t"):
        keys, pattern = line[1:].split("\t")
        cases[-1][0] = TALK
        cases[-1][2].append((keys.encode().decode("unicode_escape").encode(), pattern))
    elif line.startswith("terminal "):
        cases.append([TERMINAL, line[9:], []])
    else:
        cases.append([PIPE, line, []])
wanted = []
if any(kind != PIPE for kind, _, _ in cases):
    wanted += [name for name in ("stty", "sleep") if os.path.exists(os.path.join(programs, name))]
for _, case, _ in cases:
    name = case.split()[0]
    path = os.path.join(programs, name)
    if os.path.exists(path) and name not in wanted:
        wanted.append(name)
missing = sorted({c.split()[0] for _, c, _ in cases} - set(wanted))


def narrow(path):
    with open(path, "rb") as f:
        return f.read(5) == b"\x7fELF\x01"


def needed(path):
    found = {}
    folder = "lib32/" if narrow(path) else ""
    text = subprocess.run(["ldd", path], capture_output=True, text=True).stdout
    for line in text.splitlines():
        m = re.match(r"\s*(?:(\S+) => )?(/\S+) \(0x", line)
        if m:
            found[folder + os.path.basename(m[1] or m[2])] = os.path.realpath(m[2])
    return found


libraries = {}
if LOADER:
    libraries = {n: os.path.join(programs, n) for n in sorted(os.listdir(programs)) if n.endswith(".dylib")}
else:
    for name in wanted:
        libraries.update(needed(os.path.join(programs, name)))
    if libraries:
        name = "libgcc_s.so.1"
        for folder, size in (("", "-m64"), ("lib32/", "-m32")):
            path = subprocess.run(["gcc", size, "-print-file-name=" + name], capture_output=True, text=True).stdout.strip()
            if os.path.isabs(path) and narrow(path) == (size == "-m32"):
                libraries[folder + name] = os.path.realpath(path)

here = os.path.join(work, "here")
os.makedirs(os.path.join(here, "tmp"))
for path in extra:
    shutil.copy(path, here)
image = os.path.join(work, "disk.img")


def fs(*a):
    r = subprocess.run([stellarfs, a[0], image, *a[1:]], capture_output=True, text=True)
    if r.returncode:
        sys.exit("FAIL stellarfs %s: %s" % (" ".join(a), (r.stdout + r.stderr).strip()[-300:]))


with open(image, "wb") as f:
    f.truncate(256 << 20)
fs("mkfs")
fs("mkdir", "/p")
fs("mkdir", "/w")
fs("mkdir", "/w/tmp")
copies = {}
for name in wanted:
    copies[name] = os.path.join(programs, name)
copies.update(libraries)
if any(name.startswith("lib32/") for name in copies):
    fs("mkdir", "/p/lib32")
for name, path in copies.items():
    fs("put", "/p/" + name, path)
for name in sorted(n for n in os.listdir(here) if n != "tmp"):
    fs("put", "/w/" + name, os.path.join(here, name))

cpu = ["-enable-kvm", "-cpu", "host,+invtsc"] if accel == "kvm" else ["-cpu", "max"]
serial = os.path.join(work, "serial")
qemu = subprocess.Popen(["qemu-system-x86_64", "-M", "q35", *cpu, "-m", "768M", "-smp", cores, "-cdrom", iso, "-drive", "file=%s,if=none,id=d0,format=raw" % image,
                         "-device", "virtio-blk-pci,drive=d0", "-display", "none", "-monitor", "none", "-no-reboot", "-serial", "unix:%s,server=on,wait=off" % serial],
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
PROMPT = re.compile(rb"\x1b\[0m\x1b\[K(?!.*\x1b\[0m\x1b\[K)", re.S)
seen = bytearray()


def stop(message, code):
    qemu.kill()
    qemu.wait()
    with open(log_path, "wb") as f:
        f.write(seen)
    print(message)
    sys.exit(code)


sock = socket.socket(socket.AF_UNIX)
for _ in range(100):
    try:
        sock.connect(serial)
        break
    except OSError:
        time.sleep(0.1)
else:
    stop("FAIL the machine did not start", 1)


def drain(seconds):
    if select.select([sock], [], [], seconds)[0]:
        data = sock.recv(65536)
        if not data:
            stop("FAIL the machine stopped", 1)
        seen.extend(data)
        return True
    return False


def until(pattern, start, limit):
    end = time.time() + limit
    compiled = re.compile(pattern, re.S)
    while True:
        m = compiled.search(seen, start)
        if m:
            return m
        if time.time() > end:
            return None
        drain(0.05)


def command(line, pattern, limit):
    mark = len(seen)
    for c in line.encode() + b"\r":
        sock.send(bytes([c]))
        drain(0.002)
    m = until(rb"\r\n" + pattern, mark, limit)
    return mark, m


SHELL = rb"\xe2\x96\xb8 \x1b\[0m"
if not until(SHELL, 0, 60 if accel == "kvm" else 240):
    stop("FAIL no shell prompt", 1)
if any(name.startswith("lib32/") for name in copies):
    command("plant ram:/apps/lib32", rb".*?" + SHELL, 20)
for name in copies:
    m = command("twin disk:/p/%s ram:/apps/%s" % (name, name), rb"(.*?)" + SHELL, 60)[1]
    if not m or b"cannot" in m[1]:
        stop("FAIL copying " + name + (": " + re.sub(r"\x1b\[[0-9;]*[mK]", "", m[1].decode("utf-8", "replace")).strip() if m else ""), 1)
command("go disk:/w", rb".*?" + SHELL, 20)

NOISE = re.compile(r"^\[(orbital|clock|user \d+|universe|timer|nebula|stellar)\][^\n]*\n", re.M)
LEFT = "\x1b[!p"
ENV = {"SHELL": "helm", "HOME": "/tmp", "TERM": "xterm-256color", "COLORTERM": "truecolor", "LANG": "C.UTF-8", "PATH": "/usr/bin:/bin"}
ENDED = rb"  exit status (-?\d+).*?" + SHELL
size = None
if "stty" in copies:
    m = command("run stty size", rb".*?(\d+) (\d+)\r\n.*?" + ENDED, LIMIT)[1]
    if not m or m[3] != b"0":
        stop("FAIL the size of the terminal is not known", 1)
    size = struct.pack("HHHH", int(m[1]), int(m[2]), 0, 0)


def plain(raw):
    text = raw.decode("utf-8", "replace").replace("\r\n", "\n").replace("\r", "")
    return NOISE.sub("", re.sub(r"\x1b\[[0-9;]*[mK]", "", text))


def raw_text(raw):
    return NOISE.sub("", re.sub(rb"\r+\n", b"\n", raw).decode("utf-8", "replace"))


def without_shell(text):
    cut = text.rfind(LEFT)
    if cut < 0 or re.sub(r"\x1b\[[0-9;]*m", "", text[cut + len(LEFT):]):
        return text + "<the shell did not reset the terminal>"
    return text[:cut]


def lines_of(name, text):
    lines = text.strip("\n").split("\n")
    return sorted(lines) if name in ORDERLESS else lines


def take_terminal():
    for one in (signal.SIGINT, signal.SIGQUIT):
        signal.signal(one, signal.SIG_DFL)
    fcntl.ioctl(0, termios.TIOCSCTTY, 0)


class Session:
    def __init__(self, words, path):
        self.master, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, size)
        self.process = subprocess.Popen(words, executable=path, cwd=here, env=ENV, stdin=slave, stdout=slave, stderr=slave, start_new_session=True,
                                        preexec_fn=take_terminal)
        os.close(slave)
        self.out = bytearray()

    def more(self, seconds):
        if not select.select([self.master], [], [], seconds)[0]:
            return False
        try:
            data = os.read(self.master, 65536)
        except OSError:
            return None
        self.out.extend(data)
        return bool(data) or None

    def until(self, pattern, start, limit):
        end = time.time() + limit
        while time.time() < end:
            m = pattern.search(self.out, start)
            if m:
                return m
            if self.more(0.05) is None:
                return pattern.search(self.out, start)
        return None

    def finish(self, limit):
        end = time.time() + limit
        while time.time() < end and self.more(0.05) is not None:
            pass
        try:
            return self.process.wait(max(0.1, end - time.time()))
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()
            return None
        finally:
            os.close(self.master)


INTERRUPT = b"\x03"
STARTED = 0.3


def spread(pattern):
    if not re.fullmatch(r"[A-Za-z0-9 ]+", pattern):
        return pattern.encode()
    return rb"(?:\x1b\[[0-9;?>]*[ -/]*[@-~])*".join(re.escape(c).encode() for c in pattern)


def talk(case, words, path, steps):
    host = Session(words, path)
    heard = 0
    for keys, pattern in steps[:-1]:
        if keys == INTERRUPT:
            time.sleep(STARTED)
        os.write(host.master, keys)
        m = host.until(re.compile(spread(pattern), re.S), heard, 10)
        if not m:
            host.finish(0.1)
            return "Linux itself did not show %r after %r: %r" % (pattern, keys, bytes(host.out[heard:])[-200:])
        heard = m.end()
    os.write(host.master, steps[-1][0])
    status = host.finish(10)
    if status is None:
        return "on Linux it did not end"
    mark = len(seen)
    sock.send(("run " + case + "\r").encode())
    m = until(rb"exit status|\r\n", mark, LIMIT)
    heard = m.end() if m else mark
    for keys, pattern in steps[:-1]:
        if keys == INTERRUPT and accel != "kvm":
            until(rb"(?!)", heard, STARTED)
        for i in range(0, len(keys), 8):
            sock.send(keys[i:i + 8])
            if i + 8 < len(keys):
                drain(0.01)
        m = until(spread(pattern), heard, LIMIT)
        if not m:
            return "no %r after %r: %r" % (pattern, keys, bytes(seen[heard:])[-300:])
        heard = m.end()
    sock.send(steps[-1][0])
    m = until(ENDED, heard, LIMIT)
    if not m:
        return "it did not end after %r: %r" % (steps[-1][0], bytes(seen[heard:])[-300:])
    if int(m[1]) != (status if status >= 0 else 256 - status):
        return "status %d, Linux gives %d" % (int(m[1]), status)
    return None


bad = 0
done = 0
for kind, case, steps in cases:
    name = case.split()[0]
    if name in missing:
        continue
    words = shlex.split(case)
    path = os.path.abspath(os.path.join(programs, name))
    if LOADER:
        words, path = ["machhost", "--argv0", words[0], path] + words[1:], os.path.abspath(LOADER)
    started = time.time()
    if kind == TALK:
        done += 1
        wrong = talk(case, words, path, steps)
        if not wrong:
            print("ok    typing to %s (%.1f s)" % (case, time.time() - started))
            continue
        bad += 1
        print("TALK  %s: %s" % (case, wrong))
        if until(SHELL, len(seen) - 40, 0.5) is None:
            sock.send(b"\x1c")
            if until(SHELL, len(seen), 10) is None:
                stop("FAIL stopped: the shell did not come back", 1)
        continue
    if kind == TERMINAL:
        session = Session(words, path)
        returned = session.finish(30)
        expected = raw_text(bytes(session.out))
    else:
        host = subprocess.run(words, executable=path, cwd=here, env={"SHELL": "helm", "HOME": "/tmp"}, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        returned = host.returncode
        expected = host.stdout.decode("utf-8", "replace")
    started = time.time()
    mark, m = command("run " + case + (" | read" if kind == PIPE else ""), rb"((?:(?!\xe2\x96\xb8).)*?)" + ENDED, LIMIT)
    spent = time.time() - started
    done += 1
    if not m:
        bad += 1
        tail = plain(bytes(seen[mark:]))[-300:]
        print("STUCK %s\n      %r" % (case, tail))
        if until(SHELL, mark + len(case), 0.1) is None:
            stop("FAIL stopped: the shell did not come back", 1)
        continue
    got = plain(m[1]) if kind == PIPE else without_shell(raw_text(m[1]))
    status = int(m[2])
    wants = returned if returned >= 0 else 256 - returned
    a, b = lines_of(name, got), lines_of(name, expected)
    if status == wants and a == b:
        print("ok    %s%s (%.1f s)" % ("on a terminal: " if kind == TERMINAL else "", case, spent))
        continue
    bad += 1
    print("DIFF  %s: status %d, Linux gives %d" % (case, status, wants))
    shown = 0
    for i in range(max(len(a), len(b))):
        x = a[i] if i < len(a) else "<nothing>"
        y = b[i] if i < len(b) else "<nothing>"
        if x != y:
            if kind == TERMINAL:
                x, y = repr(x), repr(y)
            print("      line %d\n        here:  %s\n        Linux: %s" % (i + 1, x[:200], y[:200]))
            shown += 1
            if shown >= SHOW:
                break

for name in missing:
    print("--    %s is not on this machine, its cases were skipped" % name)
text = seen.decode("utf-8", "replace")
for word in ("UNHANDLED INTERRUPT", "FATAL", "KERNEL PANIC", "MISMATCH"):
    if word in text:
        stop("FAIL the serial log contains " + word, 1)
stop(("ok: %d commands give the same output and status as on Linux" % done) if not bad else ("FAIL %d of %d commands differ" % (bad, done)), 1 if bad else 0)
