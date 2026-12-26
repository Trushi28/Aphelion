import os, re, select, socket, sys, time

path, limit, log_path, summary = sys.argv[1], float(sys.argv[2]), sys.argv[3], sys.argv[4]
deadline = time.time() + limit
seen = bytearray()
PROMPT = "▸".encode()

def stop(message, code):
    with open(log_path, "wb") as f:
        f.write(seen)
    print(message)
    sys.exit(code)

def fail(reason):
    stop("FAIL (%s): %s\n%s" % (log_path, reason, seen.decode("utf-8", "replace").replace("\r", "")[-1800:]), 1)

while not os.path.exists(path):
    if time.time() > deadline:
        fail("QEMU never opened its serial socket")
    time.sleep(0.1)
sock = socket.socket(socket.AF_UNIX)
sock.connect(path)
sock.settimeout(0.2)

def expect(pattern, what, start):
    rx = re.compile(pattern, re.S)
    while True:
        m = rx.search(bytes(seen[start:]))
        if m:
            return start + m.end()
        if time.time() > deadline:
            fail("timed out waiting for " + what)
        try:
            data = sock.recv(4096)
            if not data:
                fail("QEMU closed the serial line while waiting for " + what)
            seen.extend(data)
        except socket.timeout:
            pass

def drain(wait):
    end = time.time() + wait
    while True:
        if time.time() > deadline:
            fail("timed out while typing")
        if select.select([sock], [], [], max(0, end - time.time()))[0]:
            data = sock.recv(4096)
            if not data:
                fail("QEMU closed the serial line while typing")
            seen.extend(data)
        elif time.time() >= end:
            return

def run(line, pattern, what):
    mark = len(seen)
    for c in line.encode() + b"\r":
        while not select.select([], [sock], [], 0)[1]:
            drain(0.01)
        sock.send(bytes([c]))
        drain(0.004)
    at = expect(b"\r\n" + pattern, what, mark)
    expect(PROMPT, "the prompt after " + what, at)
    print("ok    " + what)

expect(PROMPT, "the shell prompt", 0)
for step in sys.stdin.read().splitlines():
    if step.strip():
        line, pattern, what = step.split("\t")
        run(line, pattern.encode(), what)
text = seen.decode("utf-8", "replace")
for bad in ("UNHANDLED INTERRUPT", "FATAL", "KERNEL PANIC", "MISMATCH"):
    if bad in text:
        fail("the serial log contains " + bad)
stop("ok: " + summary, 0)
