#!/bin/sh
set -eu

CORES="${1:-2}"
WANTED="${2:-all}"
ISO="${ISO:-build/aphelion-desk.iso}"
STELLARFS="${STELLARFS:-build/stellarfs}"
ACCEL="${ACCEL:-tcg}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
case "$ACCEL" in tcg) JOBS="${JOBS:-3}" ;; kvm) JOBS="${JOBS:-6}" ;; *) echo "unknown ACCEL: $ACCEL (tcg or kvm)" >&2; exit 2 ;; esac
for f in "$ISO" "$STELLARFS" build/userland/bring.apx; do [ -e "$f" ] || { echo "$f is missing: run make iso and make stellarfs" >&2; exit 2; }; done

mkdir -p "$LOG_DIR"
DIR="$(mktemp -d)"
trap 'if [ -n "${KEEP:-}" ]; then echo "kept: $DIR"; else rm -rf "$DIR"; fi' EXIT

case "$WANTED" in all | *linux*)
    gcc -O2 -w -static tools/linux-samples/net.c -o "$DIR/net-static" 2>/dev/null
    gcc -O2 -w tools/linux-samples/net.c -o "$DIR/net-dynamic"
    gcc -m32 -march=x86-64 -O2 -w -static tools/linux-samples/net.c -o "$DIR/net32-static" 2>/dev/null
    gcc -m32 -march=x86-64 -O2 -w tools/linux-samples/net.c -o "$DIR/net32-dynamic"
    if command -v go >/dev/null; then
        for size in amd64:go-net 386:go32-net; do CGO_ENABLED=0 GOARCH="${size%:*}" GOCACHE="${GOCACHE:-$DIR/go}" GOFLAGS=-mod=mod go build -o "$DIR/${size#*:}" tools/linux-samples/net.go; done
    fi
    ;;
esac
case "$WANTED" in all | *mac*)
    if command -v go >/dev/null; then CGO_ENABLED=0 GOOS=darwin GOARCH=amd64 GOCACHE="${GOCACHE:-$DIR/go}" GOFLAGS=-mod=mod go build -o "$DIR/go-line" tools/linux-samples/line.go; fi
    ;;
esac

cat >"$DIR/session.py" <<'PY'
import atexit, hashlib, http.client, http.server, os, random, re, select, socket, ssl, struct, subprocess, sys, threading, time

name, root, iso, stellarfs, accel, cores = sys.argv[1:7]
here = os.path.join(root, name)
os.makedirs(here)
ROWS, COLS = 100, 200
PEST = "build/rust/pest.apx"
BRING = os.environ.get("BRING", "build/userland/bring.apx")
exec(open("tools/glass.py").read())
slow = 1 if accel == "kvm" else 4
at = lambda n: os.path.join(here, n)
results = []
dice = random.Random(name)
ESC = "\x1b"


def check(good, what):
    results.append(bool(good))
    print(f"{'ok   ' if good else 'FAIL '} {name}: {what}", flush=True)
    return good


class Machine:
    def __init__(self, files, net, tag="a", memory="256M"):
        self.at = lambda n: at(f"{tag}-{n}")
        with open(self.at("list"), "w") as f:
            f.writelines(f"/{n}\t{p}\n" for n, p in files)
        subprocess.run(["truncate", "-s", "256M", self.at("disk")], check=True)
        for c in (["mkfs", self.at("disk")], ["load", self.at("disk"), self.at("list")]):
            subprocess.run([stellarfs, *c], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.log, self.glass = bytearray(), Glass()
        fast = ["-enable-kvm", "-cpu", "host,+invtsc"] if accel == "kvm" else ["-cpu", "max"]
        self.qemu = subprocess.Popen(["qemu-system-x86_64", "-M", "q35", *fast, "-m", memory, "-smp", cores, "-cdrom", iso, "-display", "none", "-no-reboot",
                                      "-drive", f"file={self.at('disk')},format=raw,if=none,id=d", "-device", "nvme,serial=a,drive=d", *net,
                                      "-serial", f"unix:{self.at('s')},server=on,wait=off", "-monitor", f"unix:{self.at('m')},server=on,wait=off"],
                                     stdout=subprocess.DEVNULL, stderr=open(self.at("err"), "w"))
        atexit.register(self.qemu.kill)
        self.serial, self.monitor = self.reach("s"), self.reach("m")

    def reach(self, n):
        for _ in range(200):
            s = socket.socket(socket.AF_UNIX)
            try:
                s.connect(self.at(n))
                s.setblocking(False)
                return s
            except OSError:
                time.sleep(0.05)
        sys.exit(f"FAIL  {name}: QEMU did not start: {open(self.at('err')).read()}")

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

    def key_back(self):
        self.watch(10 * slow, "any key returns to the desk")
        self.serial.sendall(b" ")
        self.watch(5 * slow, "name what you want to see")

    def run(self, text, until, what, wait=10):
        good = self.say(text, until, what, wait)
        self.key_back()
        return good

    def leave(self, falls=0):
        self.monitor.sendall(b"quit\n")
        self.qemu.wait(20)
        text = self.log.decode("utf-8", "replace")
        fell = len(re.findall(r"comet\] the keeper", text))
        check(not re.search(r"panic|FATAL", text) and fell == falls, f"the kernel stayed healthy, and Comet fell {falls} times" if falls else "the kernel and Comet stayed healthy")

    def kept(self, n):
        r = subprocess.run([stellarfs, "cat", self.at("disk"), "/" + n], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        return r.stdout if r.returncode == 0 else None

    def same(self, n, bytes):
        got = self.kept(n)
        check(got is not None and hashlib.sha256(got).digest() == hashlib.sha256(bytes).digest(), f"{n} on the disk has the right checksum ({len(got) if got is not None else 'nothing'} of {len(bytes)} bytes)")


big = dice.randbytes(20_000_000 if accel == "kvm" else 5_000_000)
odd = dice.randbytes(300_001)
small = b"hello from outside\n"
drips = threading.Event()


pair = threading.Barrier(2)


class Server(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    asked = []

    def log_message(self, *a):
        pass

    def do_GET(self):
        Server.asked.append((self.path, dict(self.headers), self.server.server_address[1]))
        where = self.path.split("?")[0]
        whole = {"/big.bin": big, "/odd.bin": odd, "/small.txt": small, "/": small, "/caf%C3%A9%20list.txt": small, "/empty.txt": b""}.get(where)
        if whole is not None:
            self.send_response(200)
            self.send_header("Content-Length", str(len(whole)))
            self.end_headers()
            self.wfile.write(whole)
        elif where in ("/first.txt", "/second.txt"):
            try:
                pair.wait(30)
            except threading.BrokenBarrierError:
                pass
            self.send_response(200)
            self.send_header("Content-Length", str(len(small)))
            self.end_headers()
            self.wfile.write(small)
        elif where == "/chunks.bin":
            self.send_response(200)
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            i = 0
            while i < len(odd):
                n = dice.randint(1, 20000)
                part = odd[i : i + n]
                self.wfile.write(b"%x;why=not\r\n%s\r\n" % (len(part), part))
                i += n
            self.wfile.write(b"0\r\nX: y\r\n\r\n")
        elif where in ("/old.bin", "/rude.bin"):
            self.wfile.write(b"HTTP/1.0 200 OK\r\n\r\n" + odd)
            self.wfile.flush()
            if where == "/old.bin" and isinstance(self.connection, ssl.SSLSocket):
                try:
                    self.connection.unwrap()
                except OSError:
                    pass
            self.close_connection = True
        elif where.startswith("/to/"):
            self.send_response(301)
            self.send_header("Location", where[4:].replace("_", "/"))
            self.send_header("Content-Length", "0")
            self.end_headers()
        elif where.startswith("/turn"):
            self.send_response(302)
            self.send_header("Location", {"/turn1": "turn2", "/turn2": "/odd.bin"}.get(where, "/turning"))
            self.send_header("Content-Length", "0")
            self.end_headers()
        elif where == "/short.bin":
            self.send_response(200)
            self.send_header("Content-Length", str(len(odd)))
            self.end_headers()
            self.wfile.write(odd[:200_000])
            self.close_connection = True
        elif where == "/drip.bin":
            self.send_response(200)
            self.send_header("Content-Length", "1000000")
            self.end_headers()
            try:
                for _ in range(600):
                    self.wfile.write(bytes(1000))
                    time.sleep(0.1)
            except OSError:
                drips.set()
            self.close_connection = True
        else:
            self.send_error(404)


def serve(sealed=None):
    s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Server)
    s.daemon_threads = True
    s.handle_error = lambda *a: None
    if sealed:
        s.socket = sealed.wrap_socket(s.socket, server_side=True, do_handshake_on_connect=False)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return s.server_address[1]


class Papers:
    def __init__(self):
        self.ca = self.make("ca", None, (-9, 900), ["-addext", "basicConstraints=critical,CA:TRUE"])

    def make(self, name, whose, days, more, kind="ec"):
        when = lambda d: time.strftime("%Y%m%d%H%M%SZ", time.gmtime(time.time() + d * 86400))
        key = ["ec", "-pkeyopt", "ec_paramgen_curve:P-256"] if kind == "ec" else ["rsa:2048"]
        paper, secret = at(name + ".pem"), at(name + ".key")
        subprocess.run(["openssl", "req", "-x509", "-newkey", *key, "-nodes", "-keyout", secret, "-out", paper, "-subj", f"/CN={name}",
                        "-not_before", when(days[0]), "-not_after", when(days[1]), *more], check=True, capture_output=True)
        return paper, secret

    def server(self, name, places="IP:10.0.2.2,IP:10.0.2.100", days=(-2, 30), own=False, kind="ec", tune=None):
        vouched = [] if own else ["-CA", self.ca[0], "-CAkey", self.ca[1]]
        c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        c.load_cert_chain(*self.make(name, places, days, [*vouched, "-addext", f"subjectAltName={places}", "-addext", "basicConstraints=critical,CA:FALSE"], kind))
        if tune:
            tune(c)
        return serve(c)


def between(port, change):
    """A stranger on the way who hands everything on, except what `change` makes of the answers."""
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("127.0.0.1", 0))
    s.listen(8)

    def carry(a, b, how):
        done = 0
        try:
            while data := a.recv(16384):
                changed = how(data, done)
                done += len(data)
                if changed is None:
                    break
                b.sendall(changed)
        except OSError:
            pass
        for one in (a, b):
            try:
                one.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    def meet():
        while True:
            a, _ = s.accept()
            b = socket.create_connection(("127.0.0.1", port))
            threading.Thread(target=carry, args=(a, b, lambda d, n: d), daemon=True).start()
            threading.Thread(target=carry, args=(b, a, change), daemon=True).start()

    threading.Thread(target=meet, daemon=True).start()
    return s.getsockname()[1]


def free_port(kind=socket.SOCK_STREAM):
    s = socket.socket(socket.AF_INET, kind)
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def echo_letters():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0))

    def back():
        while True:
            b, who = s.recvfrom(4096)
            s.sendto(b, who)

    threading.Thread(target=back, daemon=True).start()
    return s.getsockname()[1]


def echoed(port, bytes):
    s = socket.create_connection(("127.0.0.1", port), timeout=60 * slow)

    def say():
        try:
            s.sendall(bytes)
            s.shutdown(socket.SHUT_WR)
        except OSError:
            pass

    t = threading.Thread(target=say)
    t.start()
    got = bytearray()
    try:
        while b := s.recv(65536):
            got += b
    except OSError:
        pass
    t.join()
    s.close()
    return bytes == got


def crowd(m, port, who):
    got = []
    pool = [threading.Thread(target=lambda i=i: got.append(echoed(port, odd[i * 1000 :]))) for i in range(12)]
    [t.start() for t in pool]
    while any(t.is_alive() for t in pool):
        m.watch(0.2)
    check(got == [True] * 12, f"{who} gives twelve visitors at once their own words back")


def card(model, more=""):
    return ["-netdev", "user,id=n0,restrict=off" + more, "-device", f"{model},netdev=n0"]


def fetch(port, path, verb="GET", wait=30):
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=wait * slow)
    c.request(verb, path)
    r = c.getresponse()
    return r.status, r.read(), dict(r.getheaders())


MODELS = {"virtio": "virtio-net-pci", "polled": "virtio-net-pci,vectors=0", "e1000": "e1000", "e1000e": "e1000e"}

if name in MODELS:
    port = serve()
    base = f"10.0.2.2:{port}"
    m = Machine([("page.txt", "Makefile")], card(MODELS[name]))
    m.see("page.txt", "the desk is up", 30)
    m.say(f"bring {base}/big.bin", "big.bin is on the desk", f"{len(big) >> 20} MiB arrive", 40)
    m.watch(0.5)
    m.say("knock 10.0.2.2", "somebody is home at 10.0.2.2", "the neighbour is at home")
    if name == "virtio":
        for path, thing in (("chunks.bin", "chunks.bin"), ("old.bin", "old.bin"), ("turn1", "odd.bin"), ("small.txt as my letter.txt", "my letter.txt"), ("caf%C3%A9%20list.txt?x=1", "café list.txt"), ("empty.txt", "empty.txt"), ("small.txt", "small.txt")):
            m.say(f"bring http://{base}/{path}", f"{re.escape(thing)} is on the desk", f"{path.split()[0]} becomes {thing}", 20)
        m.say(f"bring {base}/small.txt", "small 2.txt is on the desk", "a second one gets a name of its own")
        for path, said in (("short.bin", "the line broke before everything was here; nothing was kept"), ("nowhere", r"there is no such thing there \(404\)"), ("turning", "only sends me from one place to the next")):
            m.say(f"bring {base}/{path}", said, f"{path}: the trouble is told")
        m.say(f"bring https://{base}/x", r"does not talk in secret \(https\) at that port", "a place that cannot talk in secret is told")
        m.say(f"bring 10.0.2.2:{free_port()}/x", "nobody answers at that port", "a closed port is told at once")
        m.say(f"bring {base}/drip.bin", r"↓ drip.bin: \d+% of 976 KiB", "the top line shows how far a slow thing is")
        m.say("comet", rf"→ bring talks to {re.escape(base)}", "comet shows who is talking")
        check("This computer is 10.0.2.15/24" in m.glass.show(), "and the address of this computer")
        m.serial.sendall(ESC.encode())
        m.watch(0.5)
        m.say("recall", "every conversation with another computer has ended|the line broke before everything", "recall ends it")
        check(drips.wait(10 * slow), "and the other side notices")
        m.watch(6)
    m.leave()
    m.same("big.bin", big)
    if name == "virtio":
        for n, bytes in (("chunks.bin", odd), ("old.bin", odd), ("odd.bin", odd), ("my letter.txt", small), ("café list.txt", small), ("empty.txt", b""), ("small.txt", small), ("small 2.txt", small)):
            m.same(n, bytes)
        left = [n for n in ("short.bin", "drip.bin", "turning", "nowhere") if m.kept(n) is not None]
        check(not left, f"nothing half is left on the disk {left or ''}")
        h = next(h for p, h, _ in Server.asked if p == "/small.txt")
        check(h.get("Host") == base and h.get("User-Agent") == "Mozilla/5.0 (compatible; Visit/1.0)", "it asks politely")
elif name == "secret":
    made = Papers()

    def only(version, ciphers):
        def tune(c):
            c.maximum_version = version
            if version < ssl.TLSVersion.TLSv1_2:
                c.minimum_version = version
            c.set_ciphers(ciphers)

        return tune

    good, plain = made.server("good"), serve()
    aes = made.server("aes", kind="rsa", tune=only(ssl.TLSVersion.TLSv1_2, "ECDHE-RSA-AES256-GCM-SHA384"))
    chacha = made.server("chacha", tune=only(ssl.TLSVersion.TLSv1_2, "ECDHE-ECDSA-CHACHA20-POLY1305"))
    old = made.server("old", kind="rsa", tune=only(ssl.TLSVersion.TLSv1_1, "ALL:@SECLEVEL=0"))
    places = "IP:10.0.2.2,IP:10.0.2.101"
    expired, future = made.server("expired", places, days=(-9, -2)), made.server("future", days=(3, 30))
    wrong, own = made.server("wrong", "DNS:other.example"), made.server("own", own=True)
    spoiled = between(good, lambda d, n: bytes([*d[:-1], d[-1] ^ 4]) if n < 150_000 <= n + len(d) else d)
    cut = between(good, lambda d, n: d if n < 150_000 else None)
    with open(at("hand.py"), "w") as f:
        f.write("import os, socket, sys, threading\ns = socket.create_connection(('127.0.0.1', int(sys.argv[1])))\n"
                "def up():\n    while b := os.read(0, 65536):\n        s.sendall(b)\n    s.shutdown(socket.SHUT_WR)\n"
                "threading.Thread(target=up, daemon=True).start()\nwhile b := s.recv(65536):\n    while b:\n        b = b[os.write(1, b):]\n")
    ways = "".join(f",guestfwd=tcp:10.0.2.{h}:{p}-cmd:{sys.executable} {at('hand.py')} {to}" for h, p, to in ((100, 443, good), (100, 80, plain), (101, 443, expired), (101, 80, plain), (102, 80, plain)))
    m = Machine([("visit.apx", BRING), ("ca.pem", made.ca[0]), ("page.txt", "Makefile")], card("virtio-net-pci", ways))
    m.see("page.txt", "the desk is up", 30)
    asked = lambda port: [p for p, _, to in Server.asked if to == port]
    note = "does not talk in secret, so others could read or change it"

    def visit(where, thing, said, what, wait=20):
        m.run(f"visit.apx {where} {thing} trusting ca.pem", said, what, wait)

    visit(f"https://10.0.2.2:{good}/big.bin", "sealed.bin", "sealed.bin is on the desk", f"{len(big) >> 20} MiB arrive in secret", 60)
    visit(f"https://10.0.2.2:{aes}/odd.bin", "aes.bin", "aes.bin is on the desk", "an older server with AES and RSA")
    visit(f"10.0.2.2:{chacha}/chunks.bin", "chacha.bin", "chacha.bin is on the desk", "an older server with ChaCha20, and nobody said https")
    visit("10.0.2.100/small.txt", "usual.txt", "usual.txt is on the desk", "an address without anything in front is asked in secret first")
    check(note not in m.glass.show() and asked(good)[-1] == "/small.txt" and not asked(plain), "and nothing is said in the open")
    check([h.get("Host") for p, h, to in Server.asked if to == good][-1] == "10.0.2.100", "with its plain name")
    visit(f"https://10.0.2.2:{good}/old.bin", "polite.bin", "polite.bin is on the desk", "an end that is announced is an end")
    visit(f"https://10.0.2.2:{good}/rude.bin", "rude.bin", "the line broke before everything was here; nothing was kept", "an end that is not announced is none")
    visit(f"https://10.0.2.2:{spoiled}/odd.bin", "spoiled.bin", "somebody on the way to 10.0.2.2 changed what was said", "one changed bit is noticed")
    visit(f"https://10.0.2.2:{cut}/odd.bin", "cut.bin", "the line broke before everything was here; nothing was kept", "a cut line is noticed")
    before = len(Server.asked)
    proof = "cannot prove who it is: "
    day = lambda d: time.strftime("%-d %B %Y", time.gmtime(time.time() + d * 86400))
    visit(f"https://10.0.2.2:{expired}/x", "no1", f"10.0.2.2 {proof}its proof ran out on {day(-2)}", "a certificate that ran out is refused")
    visit("10.0.2.101/small.txt", "no2", f"10.0.2.101 {proof}its proof ran out on {day(-2)}", "also when nobody said https")
    visit(f"https://10.0.2.2:{future}/x", "no3", f"{proof}its proof only counts from {day(3)}, and this computer thinks it is {day(0)}", "one that does not count yet is refused")
    visit(f"https://10.0.2.2:{wrong}/x", "no4", f"{proof}its proof is for other.example", "one for somebody else is refused")
    visit(f"https://10.0.2.2:{own}/x", "no5", f"{proof}nobody this computer trusts vouches for it", "one that somebody made for himself is refused")
    visit(f"https://10.0.2.2:{old}/x", "no6", "10.0.2.2 and this computer know no secret language in common", "a language from long ago is refused")
    m.say(f"bring https://10.0.2.2:{good}/small.txt as no7", f"{proof}nobody this computer trusts vouches for it", "the desk trusts nobody new")
    m.say("bring 10.0.2.100/small.txt as no8", f"{proof}nobody this computer trusts vouches for it", "and never tries again in the open")
    check(len(Server.asked) == before, "none of them was told what was wanted")
    visit(f"https://10.0.2.2:{good}/to/http:__10.0.2.2:{plain}_small.txt", "no9", "it wants to go on where everybody on the way can read and change things", "a sealed line does not lead to an open one")
    visit(f"http://10.0.2.2:{plain}/to/https:__10.0.2.2:{good}_small.txt", "up.txt", "up.txt is on the desk", "an open one may lead to a sealed one")
    visit(f"10.0.2.2:{plain}/small.txt", "open.txt", f"10.0.2.2 {note}", "a place without secrets still works, and that is told")
    m.say("bring 10.0.2.102/small.txt as silent.txt", f"10.0.2.102 {note}", "also when nobody answers at the secret port", 25)
    m.say(f"bring http://10.0.2.2:{plain}/small.txt as asked.txt", "asked.txt is on the desk", "who asks for http gets it")
    m.leave()
    for n, bytes in (("sealed.bin", big), ("aes.bin", odd), ("chacha.bin", odd), ("polite.bin", odd), ("usual.txt", small), ("up.txt", small), ("open.txt", small), ("silent.txt", small), ("asked.txt", small)):
        m.same(n, bytes)
    left = [n for n in ("rude.bin", "spoiled.bin", "cut.bin", *(f"no{i}" for i in range(1, 10))) if m.kept(n) is not None]
    check(not left, f"nothing of the others is left on the disk {left or ''}")
elif name == "offer":
    out = free_port()
    open(at("big.bin"), "wb").write(big)
    open(at("a & <b>.txt"), "wb").write(small)
    m = Machine([("big.bin", at("big.bin")), ("a & <b>.txt", at("a & <b>.txt")), ("secret.txt", "Makefile")], card("virtio-net-pci", f",hostfwd=tcp:127.0.0.1:{out}-:8000"))
    m.see("secret.txt", "the desk is up", 30)
    m.say("a & <b>.txt offer", "offered at http://10.0.2.15:8000", "a thing is offered")
    m.say("recall", "nothing is offered any more", "and is not any more")
    number = lambda n: re.search(r"(\d+)  \S  " + re.escape(n), m.glass.show()).group(1)
    m.say(f"{number('big.bin')} {number('a & <b>.txt')} offer", "offered at http://10.0.2.15:8000", "two things are offered")
    status, page, _ = fetch(out, "/")
    links = re.findall(r'<a href="([^"]+)">([^<]+)</a>', page.decode())
    check(status == 200 and len(links) == 2, f"the page lists both: {links}")
    check(b"<b>.txt" not in page, "names are written so that a browser shows them as they are")
    if any("big.bin" in l for l, _ in links):
        got = []
        pool = [threading.Thread(target=lambda: got.append(fetch(out, "/big.bin", wait=60))) for _ in range(4)]
        [t.start() for t in pool]
        for t in pool:
            while t.is_alive():
                m.watch(0.2)
        check(len(got) == 4 and all(s == 200 and b == big for s, b, _ in got), f"four take {len(big) >> 20} MiB each at once, whole")
    status, body, h = fetch(out, "/big.bin", "HEAD")
    check(status == 200 and body == b"" and h.get("Content-Length") == str(len(big)), "asking for the head only is fine")
    check(fetch(out, "/secret.txt")[0] == 404 and fetch(out, "/../secret.txt")[0] == 404 and fetch(out, "/%2e%2e/secret.txt")[0] == 404, "what is not offered is not given")
    for junk in (b"\0" * 5000, b"POST / HTTP/1.1\r\n\r\n", b"GET\r\n\r\n", b"GET / HTTP/1.1\r\nX: " + b"x" * 90000, b""):
        s = socket.create_connection(("127.0.0.1", out))
        s.settimeout(5 * slow)
        try:
            s.sendall(junk)
            s.shutdown(socket.SHUT_WR)
            while s.recv(4096):
                pass
        except OSError:
            pass
        s.close()
    crowd = [socket.create_connection(("127.0.0.1", out)) for _ in range(30)]
    m.watch(1)
    [s.close() for s in crowd]
    m.watch(1)
    check(fetch(out, "/")[0] == 200, "nonsense and a crowd do not end the offer")
    m.say("comet", "○ offer waits for visitors at port 8000", "comet shows the open door")
    m.serial.sendall(ESC.encode())
    m.watch(0.5)
    m.say("recall", "nothing is offered any more", "recall ends it")
    try:
        gone = not fetch(out, "/", wait=3)
    except (OSError, http.client.HTTPException):
        gone = True
    check(gone, "nobody can take anything now")
    m.leave()
elif name in ("linux", "linux32"):
    size, folder = ("32", "lib32/") if name == "linux32" else ("", "")
    still, moving, golang = f"net{size}-static", f"net{size}-dynamic", f"go{size}-net"
    port, letters = serve(), echo_letters()
    forked, watched = free_port(), free_port()
    programs = {n: os.path.join(root, n) for n in (still, moving, golang) if os.path.exists(os.path.join(root, n))}
    for path in re.findall(r"(/\S+) \(0x", subprocess.run(["ldd", programs[moving]], capture_output=True, text=True).stdout):
        programs[folder + os.path.basename(path)] = os.path.realpath(path)
    m = Machine(list(programs.items()) + [("page.txt", "Makefile")], card("virtio-net-pci", f",hostfwd=tcp:127.0.0.1:{forked}-:4001,hostfwd=tcp:127.0.0.1:{watched}-:4002"), memory="512M")
    m.see("page.txt", "the desk is up", 30)
    for program in (still, moving):
        m.run(f"{program} get 10.0.2.2 {port} /big.bin {program}.bin", f"net: {len(big)} of {len(big)} bytes in {program}.bin", f"{program}: {len(big) >> 20} MiB arrive", 60)
        m.run(f"{program} home", "net: 4000000 bytes went round between two processes, 0", f"{program}: two processes and eight threads talk at home", 30)
        m.run(f"{program} letters 10.0.2.2 {letters}", "net: 50 letters came back", f"{program}: letters go out and come back", 20)
        m.run(f"{program} get nobody.invalid 80 / x", "net: nobody.invalid: Name or service not known", f"{program}: a name nobody has is told by getaddrinfo", 30)
    m.run(f"{still} trouble", "net: a closed port: Connection refused.*\n.*Broken pipe.*\n.*Address family not supported", "troubles have the names Linux gives them")
    for mode, to, inside in (("forked", forked, 4001), ("watched", watched, 4002)):
        m.say(f"{moving} {mode} {inside} 12", f"net: {mode} echo at {inside}", f"the {mode} server is up")
        crowd(m, to, f"the {mode} server")
        m.see("net: 12 visitors were served", f"and the {mode} server says so")
        m.key_back()
    if golang in programs:
        m.run(f"{golang} http://10.0.2.2:{port}/big.bin", f"go-net: {len(big)} bytes, sha256 {hashlib.sha256(big).hexdigest()[:16]}", "Go's own http client gets the right bytes", 60)
        m.run(f"{golang} http://nobody.invalid/", "go-net: .*no such host", "and Go asks for names itself", 30)
    m.leave()
    m.same(f"{still}.bin", big)
    m.same(f"{moving}.bin", big)
elif name == "mac":
    port, watched = serve(), free_port()
    programs = {"net": "tools/macho-samples/bin/net", "go-line": os.path.join(root, "go-line")}
    m = Machine([(n, p) for n, p in programs.items() if os.path.exists(p)] + [("page.txt", "Makefile")], card("e1000e", f",hostfwd=tcp:127.0.0.1:{watched}-:4002"), memory="512M")
    m.see("page.txt", "the desk is up", 30)
    m.run(f"net get 10.0.2.2 {port} /big.bin mac.bin", f"net: {len(big)} of {len(big)} bytes in mac.bin", f"{len(big) >> 20} MiB arrive for a macOS program", 60)
    m.run("net home", r"net at home: \d+ checks, 0 failed", "it passes its own checks at home", 30)
    m.run("net get nobody.invalid 80 / x", "net: nobody.invalid: nodename nor servname provided, or not known", "a name nobody has is told in macOS's words", 30)
    m.say("net watched 4002 12", "net: watched echo at 4002", "a kqueue server is up")
    crowd(m, watched, "the kqueue server")
    m.see("net: 12 visitors were served by one loop, 12 came unblocked", "and it says so")
    m.key_back()
    if os.path.exists(programs["go-line"]):
        m.run(f"go-line 10.0.2.2:{port} /big.bin", f"go-line: {len(big)} bytes, sha256 {hashlib.sha256(big).hexdigest()[:16]}, 8 lines at home, .*no such host", "a Go program for macOS gets the right bytes and talks to itself", 60)
    m.leave()
    m.same("mac.bin", big)
elif name == "windows":
    port, letters, served = serve(), echo_letters(), free_port()
    m = Machine([("net.exe", "tools/pe-samples/bin/net.exe"), ("net32.exe", "tools/pe-samples/bin32/net.exe"), ("page.txt", "Makefile")], card("virtio-net-pci", f",hostfwd=tcp:127.0.0.1:{served}-:4001"), memory="512M")
    m.see("page.txt", "the desk is up", 30)
    m.run(f"net.exe get 10.0.2.2 {port} /big.bin windows.bin", f"net: {len(big)} bytes", f"{len(big) >> 20} MiB arrive for a Windows program", 60)
    m.run("net.exe home", r"net: home \d+ checks, 0 failed", "it passes its own checks at home", 40)
    m.run(f"net.exe ports 10.0.2.2 {port} /big.bin 6", f"net: 6 downloads of {len(big)} bytes, 0 wrong", "six downloads share one completion port", 90)
    m.run(f"net.exe letters 10.0.2.2 {letters} hello", "net: 10.0.2.2 said hello", "a letter goes out and comes back", 20)
    m.run("net.exe name nobody.invalid", "net: nobody.invalid: error 11001", "a name nobody has has Windows' number", 30)
    m.run("net.exe trouble 10.0.2.2 1", "net: 10.0.2.2 1: 10061", "a closed port refuses", 20)
    m.say("net.exe serve 4001 12", "net: echo at 4001", "a completion port server is up")
    crowd(m, served, "the completion port server")
    m.see(r"net: 12 visitors were served, \d+ bytes", "and it says so")
    m.key_back()
    m.run(f"net32.exe get 10.0.2.2 {port} /big.bin narrow.bin", f"net: {len(big)} bytes", "the same for a 32-bit Windows program", 60)
    m.run("net32.exe home", r"net: home \d+ checks, 0 failed", "which passes its own checks too", 40)
    m.run(f"net32.exe ports 10.0.2.2 {port} /big.bin 6", f"net: 6 downloads of {len(big)} bytes, 0 wrong", "and shares one completion port among six downloads", 90)
    m.leave()
    m.same("windows.bin", big)
    m.same("narrow.bin", big)
elif name == "pest":
    port = serve()
    m = Machine([("pest.apx", PEST), ("page.txt", "Makefile")], card("virtio-net-pci"))
    m.see("page.txt", "the desk is up", 30)
    m.say(f"bring 10.0.2.2:{port}/big.bin", "big.bin", "something big is on its way")
    m.say("pest.apx", "the pest gives up|THE PEST WON", "the pest has had its say", 60)
    said = m.glass.show()
    check("WRONG" not in said and "PEST WON" not in said, "nothing it did got through")
    if "WRONG" in said:
        print(said)
    m.key_back()
    m.see(r"big\.bin +" + ("19 MiB" if accel == "kvm" else r"4\.7 MiB"), "and what was on its way arrived", 60)
    m.say(f"bring 10.0.2.2:{port}/small.txt", "small.txt is on the desk", "and more can be brought")
    m.say(f"bring 10.0.2.2:{port}/first.txt", r"on its way; the top line", "one waits for the other")
    m.serial.sendall(f"bring 10.0.2.2:{port}/second.txt\r".encode())
    told = r"(first|second).txt is on the desk"
    check(m.watch(20 * slow, told), "both end at once and one is told")
    one = re.search(told, m.glass.show())
    m.see(("second" if one and one[1] == "first" else "first") + ".txt is on the desk", "and so is the other")
    m.leave()
    m.same("big.bin", big)
elif name == "fallen":
    port = serve()
    base = f"10.0.2.2:{port}"
    m = Machine([("page.txt", "Makefile")], card("virtio-net-pci"))
    m.see("page.txt", "the desk is up", 30)
    for turn in (1, 2):
        drips.clear()
        m.say(f"bring {base}/drip.bin", r"↓ drip.bin: \d+% of 976 KiB", "something slow is on its way")
        m.say("helm", "aphelion .*▸", "the line shell opens")
        m.say("comet afresh", "Comet starts afresh", f"Comet is ended, {turn}")
        check(drips.wait(20 * slow), "whoever was talking to it notices")
        m.say("desk", "page.txt", "back on the desk")
        m.watch(3 * turn)
        m.say(f"bring {base}/odd.bin as turn {turn}.bin", rf"turn {turn}.bin is on the desk", "a new Comet carries on", 20)
    m.say("knock 10.0.2.2", "somebody is home at 10.0.2.2", "with the same address")
    m.leave(falls=2)
    m.same("turn 1.bin", odd)
    m.same("turn 2.bin", odd)
    check(m.kept("drip.bin") is None, "nothing half is left on the disk")
elif name in ("unplugged", "unplugged-virtio"):
    port = serve()
    m = Machine([("page.txt", "Makefile")], card("e1000e" if name == "unplugged" else "virtio-net-pci"))
    m.see("page.txt", "the desk is up", 30)
    m.say(f"bring 10.0.2.2:{port}/small.txt", "small.txt is on the desk", "it works with the cable in")
    m.monitor.sendall(b"set_link n0 off\n")
    m.watch(1.5)
    m.say("comet", "The network cable is out", "comet tells that the cable is out")
    m.serial.sendall(ESC.encode())
    m.watch(0.5)
    m.say(f"bring 10.0.2.2:{port}/small.txt", "not connected to a network", "without a cable that is said")
    m.monitor.sendall(b"set_link n0 on\n")
    m.watch(2)
    m.say(f"bring 10.0.2.2:{port}/odd.bin", "odd.bin is on the desk", "with the cable back it works again", 15)
    m.leave()
    m.same("odd.bin", odd)
elif name == "nocard":
    m = Machine([("page.txt", "Makefile")], ["-nic", "none"])
    m.see("page.txt", "the desk is up", 30)
    m.say("comet", "no network card", "comet tells that there is no card")
    m.serial.sendall(ESC.encode())
    m.watch(0.5)
    m.say("knock localhost", "somebody is home at localhost", "this computer can still talk to itself")
    m.say("knock 10.0.2.2", "not connected to a network", "but to nobody else")
    m.say("bring example.org/x", "not connected to a network", "a name cannot be looked up either")
    m.leave()
elif name == "two":
    LOSS = 0.02
    hub = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    hub.bind(("127.0.0.1", 0))
    hub.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 22)
    ports = [free_port(socket.SOCK_DGRAM), free_port(socket.SOCK_DGRAM)]
    macs = [f"52:54:00:00:00:0{i + 1}" for i in range(2)]
    addresses = [bytes([10, 7, 0, 11 + i]) for i in range(2)]
    gate, gate_mac = bytes([10, 7, 0, 1]), bytes([0x52, 0x54, 0, 0, 0, 0x99])
    lost, carried, asked = [0], [0], []

    def summed(b):
        s = sum(struct.unpack(f">{len(b) // 2}H", b))
        while s >> 16:
            s = (s & 0xFFFF) + (s >> 16)
        return ~s & 0xFFFF

    def udp(to_mac, to, sport, dport, data):
        h = struct.pack(">BBHHHBBH4s4s", 0x45, 0, 28 + len(data), 0, 0x4000, 64, 17, 0, gate, to)
        h = h[:10] + struct.pack(">H", summed(h)) + h[12:]
        return to_mac + gate_mac + b"\x08\x00" + h + struct.pack(">HHHH", sport, dport, 8 + len(data), 0) + data

    def answer(f, who):
        if f[12:14] == b"\x08\x06" and f[21] == 1 and f[38:42] == gate:
            return f[6:12] + gate_mac + f[12:20] + b"\0\2" + gate_mac + gate + f[22:32]
        if f[12:14] != b"\x08\x00" or f[23] != 17:
            return None
        sport, dport = struct.unpack(">HH", f[34:38])
        q = f[42:]
        if dport == 67:
            kind = q[242]
            o = b"\x63\x82\x53\x63" + bytes([53, 1, 2 if kind == 1 else 5, 54, 4]) + gate + bytes([51, 4, 0, 0, 14, 16, 1, 4, 255, 255, 255, 0, 3, 4]) + gate + bytes([6, 4]) + gate + b"\xff"
            r = bytes([2, 1, 6, 0]) + q[4:8] + bytes(8) + addresses[who] + gate + bytes(4) + q[28:44] + bytes(192) + o
            return udp(b"\xff" * 6, b"\xff" * 4, 67, 68, r)
        if dport == 53 and f[30:34] == gate:
            labels, i = [], 12
            while q[i]:
                labels.append(q[i + 1 : i + 1 + q[i]].decode())
                i += 1 + q[i]
            asked.append(".".join(labels))
            known = asked[-1] == "bee.example"
            r = q[:2] + struct.pack(">HHHHH", 0x8180 if known else 0x8183, 1, 1 if known else 0, 0, 0) + q[12 : i + 5]
            if known:
                r += b"\xc0\x0c" + struct.pack(">HHIH", 1, 1, 60, 4) + addresses[1]
            return udp(f[6:12], f[26:30], 53, sport, r)
        return None

    def carry():
        while True:
            f, src = hub.recvfrom(4096)
            who = ports.index(src[1]) if src[1] in ports else 0
            carried[0] += 1
            if dice.random() < LOSS:
                lost[0] += 1
                continue
            r = answer(f, who)
            if r:
                hub.sendto(r, ("127.0.0.1", ports[who]))
            else:
                hub.sendto(f, ("127.0.0.1", ports[1 - who]))

    threading.Thread(target=carry, daemon=True).start()
    open(at("big.bin"), "wb").write(big)
    net = lambda i: ["-netdev", f"socket,id=n0,udp=127.0.0.1:{hub.getsockname()[1]},localaddr=127.0.0.1:{ports[i]}", "-device", f"{['virtio-net-pci', 'e1000e'][i]},netdev=n0,mac={macs[i]}"]
    b = Machine([("big.bin", at("big.bin"))], net(1), "b")
    a = Machine([("page.txt", "Makefile")], net(0), "a")
    b.see("big.bin", "the second computer is up", 30)
    b.say("big.bin offer", "offered at http://10.7.0.12:8000", "it offers a thing", 20)
    a.see("page.txt", "the first computer is up", 30)
    a.say("knock bee.example", "somebody is home at bee.example|nobody answers", "it finds the other one by its name", 20)
    a.say("bring bee.example:8000/big.bin", "big.bin is on the desk", f"{len(big) >> 20} MiB cross a network that loses every fiftieth packet", 60)
    a.say("bring 10.7.0.77/x", "no way to that place", "an address nobody has is told soon", 15)
    a.say("bring nobody.example/x", "no place has that name", "a name nobody has is told", 20)
    check(lost[0] > carried[0] // 100 > 0, f"{lost[0]} of {carried[0]} packets were lost on the way")
    check("bee.example" in asked and asked.count("bee.example") <= 6, "names were asked for, and then remembered")
    b.watch(1)
    a.leave()
    b.leave()
    a.same("big.bin", big)
sys.exit(0 if all(results) else 1)
PY

case "$WANTED" in all) SESSIONS="two secret offer linux linux32 mac windows pest fallen virtio polled e1000 e1000e unplugged unplugged-virtio nocard" ;; *) SESSIONS="$WANTED" ;; esac
export DIR ISO STELLARFS ACCEL CORES
printf '%s\n' $SESSIONS | xargs -P "$JOBS" -I{} sh -c 'python3 "$DIR/session.py" {} "$DIR" "$ISO" "$STELLARFS" "$ACCEL" "$CORES" >"$DIR/{}.txt" 2>&1 || : >"$DIR/{}.bad"'
BAD=0
for s in $SESSIONS; do
    cat "$DIR/$s.txt"
    cp "$DIR/$s.txt" "$LOG_DIR/net-$s-$ACCEL-$CORES.txt"
    [ ! -e "$DIR/$s.bad" ] || BAD=1
done
[ "$BAD" = 0 ] || { echo "FAIL: networking on Aphelion"; exit 1; }
echo "ok: what is sent arrives, and what cannot be sent is told"
