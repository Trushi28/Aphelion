#!/bin/sh
# Puts Linux programs of this computer into the free space behind Aphelion on a USB stick.
set -eu

usage() {
    cat >&2 <<'U'
usage: tools/load-stick.sh TARGET [--replace] [program...]
  TARGET     a whole USB stick that already holds Aphelion (/dev/sdX), or an image file such as build/usb.img
  --replace  the free space already holds Aphelion files: erase them and start again
  programs   default: the list of tools/load-tools.sh and python3
U
    exit 2
}
die() { echo "load-stick: $*" >&2; exit 1; }

[ $# -ge 1 ] || usage
case "$1" in -*) usage ;; esac
TARGET="$1"
shift
REPLACE=no
[ "${1:-}" != --replace ] || { REPLACE=yes; shift; }

[ -f kernel/include/cosmos/diskmap.hpp ] && [ -x tools/load-tools.sh ] || die "run this in the folder of the Aphelion repository"
[ "$(id -u)" != 0 ] || die "run it as yourself; it asks for sudo only to read and write the stick"
PY=/usr/bin/python3
[ -x "$PY" ] || die "$PY is missing (Arch: sudo pacman -S python)"

AS=""
if [ -b "$TARGET" ]; then
    [ "$(lsblk -dno TYPE "$TARGET")" = disk ] || die "$TARGET is a partition; name the whole stick, such as /dev/sda"
    [ "$(lsblk -dno TRAN "$TARGET")" = usb ] || die "$TARGET is not a USB drive, so it is left alone"
    [ -z "$(lsblk -nro MOUNTPOINT "$TARGET" | tr -d '[:space:]')" ] || die "$TARGET is mounted; unmount it first"
    AS=sudo
elif [ ! -f "$TARGET" ]; then
    die "$TARGET does not exist"
fi

WORK=build/stick
rm -rf "$WORK"
mkdir -p "$WORK"
trap 'rm -rf "$WORK"' EXIT

cat > "$WORK/window.cpp" <<'C'
#include <cosmos/diskmap.hpp>
extern "C" {
int printf(const char*, ...);
int dprintf(int, const char*, ...);
void perror(const char*);
int open(const char*, int, ...);
long pread(int, void*, unsigned long, long);
long lseek(int, long, int);
}
static bool get(void* ctx, u64 lba, void* out) { return pread(*static_cast<int*>(ctx), out, 512, static_cast<long>(lba * 512)) == 512; }
int main(int, char** argv) {
    int fd = open(argv[1], 0);
    if (fd < 0) { perror(argv[1]); return 1; }
    const u64 sectors = static_cast<u64>(lseek(fd, 0, 2)) / 512;
    static diskmap::Image image;
    diskmap::scan(get, &fd, sectors, image);
    const char* id = image.volume_id;
    if (!image.pvd || id[0] != 'A' || id[1] != 'P' || id[2] != 'H') { dprintf(2, "there is no Aphelion on it; write the image first\n"); return 1; }
    const diskmap::Tail t = diskmap::tail(image, sectors);
    if (!t.ok) { dprintf(2, "%s\n", t.why); return 1; }
    printf("%llu %llu %s\n", static_cast<unsigned long long>(t.start_sector), static_cast<unsigned long long>(t.sectors), image.volume_id);
}
C
g++ -std=c++20 -O1 -w -Ikernel/include "$WORK/window.cpp" -o "$WORK/window"
[ -x build/stellarfs ] || make stellarfs >/dev/null
FOUND="$($AS "$WORK/window" "$TARGET")" || die "$TARGET cannot be used"
# shellcheck disable=SC2086
set -- $FOUND "$@"
START="$1" SECTORS="$2" NAME="$3"
shift 3
echo "$TARGET holds $NAME; its free space begins at sector $START and has $((SECTORS / 2048)) MiB"

VOLUME="$WORK/volume.img"
truncate -s "$((SECTORS * 512))" "$VOLUME"
build/stellarfs mkfs "$VOLUME" >"$WORK/log" 2>&1 || { cat "$WORK/log" >&2; die "the volume could not be made"; }
mark() { $AS dd if="$1" bs=512 skip="$2" count=1 2>/dev/null | head -c 8 | od -An -tx1; }
if [ "$(mark "$VOLUME" 0)" = "$(mark "$TARGET" "$START")" ] && [ "$REPLACE" = no ]; then
    die "the free space already holds Aphelion files. To erase them and start again: tools/load-stick.sh $TARGET --replace"
fi

WANT_PY=no
[ $# -gt 0 ] || { WANT_PY=yes; set -- bash vim less sqlite3 lua bc jq tree file ls cat cp mv rm mkdir grep sed awk sort uniq head tail wc cut tr find xargs diff date sleep stty env od tee; }
OTHERS=""
for p in "$@"; do case "$p" in python|python3) WANT_PY=yes ;; *) OTHERS="$OTHERS $p" ;; esac; done
# shellcheck disable=SC2086
[ -z "$OTHERS" ] || sh tools/load-tools.sh "$VOLUME" $OTHERS

if [ "$WANT_PY" = yes ]; then
    "$PY" -I - "$WORK" <<'P'
import compileall, os, py_compile, re, shutil, subprocess, sys, sysconfig
work = sys.argv[1]
MOST, LONGEST = 32 << 20, 51
source = os.path.realpath(sysconfig.get_path("stdlib"))
name = os.path.basename(source)
if os.path.dirname(source) != "/usr/lib":
    sys.exit(f"Python's library is in {source}; Aphelion can only find it when it is in /usr/lib")
SKIP = {"__pycache__", "site-packages", "dist-packages", "test", "tests", "idlelib", "tkinter", "turtledemo", "ensurepip", "lib2to3"}
def skip(folder, names):
    return [n for n in names if n in SKIP or n.startswith("config-") or n.endswith((".a", ".o")) or re.match(r"_?(test|xx)", n) and n.endswith(".so")]
home = os.path.join(work, name)
shutil.copytree(source, home, ignore=skip, symlinks=False, ignore_dangling_symlinks=True)
compileall.compile_dir(home, quiet=2, stripdir=work, prependdir="/usr/lib", invalidation_mode=py_compile.PycInvalidationMode.UNCHECKED_HASH)
want = {"python3": os.path.realpath("/usr/bin/python3")}
left = []
parts = [want["python3"]]
for folder, _, files in os.walk(home):
    for f in files:
        at = os.path.join(folder, f)
        if any(len(p.encode()) > LONGEST for p in os.path.relpath(at, work).split("/")) or os.path.getsize(at) > MOST:
            if not f.endswith(".pyc"):
                left.append(f)
            continue
        want[os.path.relpath(at, work)] = at
        if f.endswith(".so"):
            parts.append(at)
for at in parts:
    for line in subprocess.run(["ldd", at], capture_output=True, text=True).stdout.splitlines():
        m = re.search(r"(?:=> )?(/\S+) \(0x", line)
        if m:
            want[os.path.basename(m[1])] = m[1]
with open(os.path.join(work, "python.list"), "w") as out:
    for to, at in sorted(want.items()):
        out.write(f"/tools/{to}\t{at}\n")
print(f"{name}: {len(want)} files" + (f"; left out: {', '.join(sorted(left))}" if left else ""))
P
    build/stellarfs load "$VOLUME" "$WORK/python.list" >"$WORK/log" 2>&1 || { tail -5 "$WORK/log" >&2; die "Python could not be added"; }
fi
build/stellarfs fsck "$VOLUME" >"$WORK/log" 2>&1 || { tail -5 "$WORK/log" >&2; die "the finished volume has a fault; nothing was written to $TARGET"; }

cat > "$WORK/copy.py" <<'P'
import os, sys
volume, target, start, sectors = sys.argv[1], sys.argv[2], int(sys.argv[3]) * 512, int(sys.argv[4]) * 512
def parts(f):
    at = 0
    while at < sectors:
        try: a = os.lseek(f, at, os.SEEK_DATA)
        except OSError: return
        b = os.lseek(f, a, os.SEEK_HOLE)
        while a < b:
            n = min(4 << 20, b - a)
            yield a, n
            a += n
        at = b
src = os.open(volume, os.O_RDONLY)
dst = os.open(target, os.O_RDWR)
size = os.lseek(dst, 0, os.SEEK_END)
if os.fstat(src).st_size != sectors or start < (2 << 20) or start + sectors > size:
    sys.exit("the free space does not fit; nothing was written")
todo = list(parts(src))
# The superblocks are in the first part. They go last, so a copy that is cut short never looks finished.
todo = todo[1:] + todo[:1]
total = sum(n for _, n in todo)
done = 0
for a, n in todo:
    data = os.pread(src, n, a)
    if os.pwrite(dst, data, start + a) != n: sys.exit("the stick did not take all of it")
    done += n
    print(f"\rwriting {done >> 20} of {total >> 20} MiB", end="", flush=True)
os.fsync(dst)
os.posix_fadvise(dst, 0, 0, os.POSIX_FADV_DONTNEED)
print("\nreading it back")
for a, n in todo:
    if os.pread(dst, n, start + a) != os.pread(src, n, a): sys.exit("the stick holds something else than was written; it may be worn out")
print("GOOD: everything on the stick is as it should be")
P
$AS "$PY" -I "$WORK/copy.py" "$VOLUME" "$TARGET" "$START" "$SECTORS"
