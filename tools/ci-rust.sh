#!/bin/sh
set -eu

CORES="${1:-2}"
ISO="${ISO:-build/aphelion-shell.iso}"
STELLARFS="${STELLARFS:-build/stellarfs}"
PROGRAMS="${PROGRAMS:-build/rust}"
LIMIT="${BOOT_TIMEOUT:-90}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
ACCEL="${ACCEL:-tcg}"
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
fs mkdir "$DIR/disk.img" /r
fs put "$DIR/disk.img" /r/tour.apx "$PROGRAMS/tour.apx"

qemu-system-x86_64 -M q35 $CPU -m 256M -smp "$CORES" -cdrom "$ISO" -drive "file=$DIR/disk.img,if=none,id=d0,format=raw" -device "virtio-blk-pci,drive=d0" \
    -audiodev none,id=a0 -device ich9-intel-hda -device hda-duplex,audiodev=a0 \
    -display none -no-reboot -monitor none -serial "unix:$DIR/serial,server=on,wait=off" >/dev/null 2>&1 &
QPID=$!

python3 -I tools/serial-session.py "$DIR/serial" "$LIMIT" "$LOG_DIR/rust-$ACCEL-$CORES.log" "a native Rust program works on Aphelion" <<'STEPS'
go disk:/r		the folder of the program is entered
run tour.apx	.*?words \{"one": 2, "three": 1, "two": 3\}[\r\n]+.*?threads 8994 \[40000, 40001, 40002, 40003\][\r\n]+.*?slept true[\r\n]+.*?file "café ₹\\nsecond\\n"[\r\n]+.*?missing there is no such thing[\r\n]+.*?listed true[\r\n]+.*?child 20000 4 9000 true[\r\n]+.*?orphan true 5 4 1[\r\n]+.*?exit status 0	memory, threads, locks, time, files, long arguments, pipes and a child program
run tour.apx child	.*?the request makes no sense.*?exit status 1	an error that reaches the end is said and becomes the exit status
STEPS
