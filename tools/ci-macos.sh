#!/bin/sh
set -eu

CORES="${1:-2}"
REAL="${2:-}"
ISO="${ISO:-build/aphelion-shell.iso}"
STELLARFS="${STELLARFS:-build/stellarfs}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
ACCEL="${ACCEL:-tcg}"
LOADER="${LOADER:-build/userland/machhost.elf}"
SAMPLES=tools/macho-samples
export LOADER
case "$ACCEL" in
    tcg | kvm) ;;
    *) echo "unknown ACCEL: $ACCEL (tcg or kvm)" >&2; exit 2 ;;
esac
[ -x "$LOADER" ] || { echo "$LOADER is missing or cannot be run: run make userland" >&2; exit 2; }

mkdir -p "$LOG_DIR"
DIR="$(mktemp -d)"
trap 'rm -rf "$DIR"' EXIT
mkdir "$DIR/bin" "$DIR/data" "$DIR/work" "$DIR/real" "$DIR/real-work"
cp "$SAMPLES"/bin/* "$DIR/bin/"
if command -v go >/dev/null; then CGO_ENABLED=0 GOOS=darwin GOARCH=amd64 GOCACHE="${GOCACHE:-$DIR/go}" GOFLAGS=-mod=mod go build -o "$DIR/bin/go-mac" tools/linux-samples/hello.go; fi

python3 -I tools/linux-compare.py "$ISO" "$STELLARFS" "$DIR/work" "$LOG_DIR/macos-$ACCEL-$CORES.log" "$CORES" "$ACCEL" "$DIR/bin" "$SAMPLES/cases.txt"
[ -n "$REAL" ] || exit 0

for name in $(awk '!/^#/ { print $1 }' "$SAMPLES/cases-real.txt" | sort -u); do
    [ ! -e "$REAL/bin/$name" ] || cp "$REAL/bin/$name" "$DIR/real/"
done
cp "$REAL"/bin/*.dylib "$DIR/real/"
python3 -I tools/linux-samples/data.py "$DIR/data"
python3 -I tools/linux-compare.py "$ISO" "$STELLARFS" "$DIR/real-work" "$LOG_DIR/macos-real-$ACCEL-$CORES.log" "$CORES" "$ACCEL" "$DIR/real" "$SAMPLES/cases-real.txt" "$DIR"/data/*
