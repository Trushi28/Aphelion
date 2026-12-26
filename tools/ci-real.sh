#!/bin/sh
set -eu

REAL="${1:-}"
CORES="${2:-2}"
ISO="${ISO:-build/aphelion-shell.iso}"
STELLARFS="${STELLARFS:-build/stellarfs}"
LIMIT="${BOOT_TIMEOUT:-120}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
ACCEL="${ACCEL:-tcg}"
if [ -z "$REAL" ] || [ ! -f "$REAL/work/ninja.exe" ]; then
    echo "usage: tools/ci-real.sh <directory filled by tools/real-binaries.sh> [cores]" >&2
    exit 2
fi
MSVCP="$(find "$REAL/x" -name msvcp140.dll | head -n 1)"
[ -n "$MSVCP" ] || { echo "msvcp140.dll was not found under $REAL/x: run tools/real-binaries.sh" >&2; exit 2; }
case "$ACCEL" in
    tcg) CPU="-cpu max" ;;
    kvm) CPU="-enable-kvm -cpu host,+invtsc" ;;
    *) echo "unknown ACCEL: $ACCEL (tcg or kvm)" >&2; exit 2 ;;
esac

mkdir -p "$LOG_DIR"
DIR="$(mktemp -d)"
QPID=""
trap '[ -z "$QPID" ] || kill "$QPID" 2>/dev/null || true; rm -rf "$DIR"' EXIT

fs() { "$STELLARFS" "$@" >"$DIR/fs.log" 2>&1 || { cat "$DIR/fs.log"; exit 1; }; }
truncate -s 64M "$DIR/disk.img"
fs mkfs "$DIR/disk.img"
fs mkdir "$DIR/disk.img" /n
fs mkdir "$DIR/disk.img" /c
fs put "$DIR/disk.img" /c/stdcxx.exe tools/pe-samples/bin/stdcxx.exe
fs put "$DIR/disk.img" /c/msvcp140.dll "$MSVCP"
for f in ninja.exe build.ninja in.txt; do fs put "$DIR/disk.img" "/n/$f" "$REAL/work/$f"; done
tools/pe-samples/ninja-project.sh "$DIR/project"
fs mkdir "$DIR/disk.img" /p
for f in "$DIR"/project/*; do fs put "$DIR/disk.img" "/p/$(basename "$f")" "$f"; done

qemu-system-x86_64 -M q35 $CPU -m 256M -smp "$CORES" -cdrom "$ISO" -drive "file=$DIR/disk.img,if=none,id=d0,format=raw" -device "virtio-blk-pci,drive=d0" \
    -display none -no-reboot -monitor none -serial "unix:$DIR/serial,server=on,wait=off" >/dev/null 2>&1 &
QPID=$!

python3 -I tools/serial-session.py "$DIR/serial" "$LIMIT" "$LOG_DIR/real-$ACCEL-$CORES.log" "the unmodified ninja.exe builds a project and msvcp140.dll serves a C++ program on Aphelion" <<'STEPS'
twin disk:/n/ninja.exe ram:/apps/ninja.exe		the unmodified ninja.exe is copied from the disk
go disk:/n		its project directory is entered
run ninja.exe --version	.*?1\.13\.2[^\r\n]*[\r\n]+.*?exit status 0	ninja --version prints its version
run ninja.exe -t targets all	.*?out\.txt: say.*?exit status 0	ninja -t targets reads build.ninja
run ninja.exe -n	.*?\[1/1\] echo hello.*?exit status 0	ninja -n plans the build
twin disk:/c/stdcxx.exe ram:/apps/stdcxx.exe; twin disk:/c/msvcp140.dll ram:/apps/msvcp140.dll		a C++ program and the unmodified msvcp140.dll are copied from the disk
run stdcxx.exe	.*?20261222.*?stdcxx done failures=0.*?exit status 0	the C++ program passes its own checks with Microsoft's msvcp140.dll
go disk:/p		the directory of a project with nine steps is entered
run ninja.exe | read	.*?\[9/9\] join\.exe whole\.txt @whole\.txt\.rsp[\r\n]+(?:\[orbital\][^\r\n]*[\r\n]+)*joined 1 into whole\.txt.*?exit status 0	ninja builds it, starting eight programs side by side and a ninth when they are done
beacon whole.txt	.*?part 0[\r\n]+part 1[\r\n]+part 2[\r\n]+part 3[\r\n]+part 4[\r\n]+part 5[\r\n]+part 6[\r\n]+part 7	the file it built holds every part in order
run ninja.exe | read	.*?ninja: no work to do\..*?exit status 0	a second build has nothing to do
delete whole.txt		the file is deleted
run ninja.exe	.*?\[1/1\] join\.exe whole\.txt.*?joined 1 into whole\.txt.*?exit status 0	ninja draws its progress on the terminal while it makes the file again
beacon whole.txt | tally	.*? 8 +16 +56 +56	and all eight lines are back
run ninja.exe broken | read	.*?FAILED: \[code=3\] broken.*?join: it broke.*?exit status 3	a command that fails is reported with its output and exit code
STEPS
