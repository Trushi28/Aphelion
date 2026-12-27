#!/bin/sh
set -eu

CORES="${1:-2}"
ISO="${ISO:-build/aphelion-shell.iso}"
STELLARFS="${STELLARFS:-build/stellarfs}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
ACCEL="${ACCEL:-tcg}"
SAMPLES=tools/linux-samples
CASES="${CASES:-$SAMPLES/cases.txt}"
case "$ACCEL" in
    tcg | kvm) ;;
    *) echo "unknown ACCEL: $ACCEL (tcg or kvm)" >&2; exit 2 ;;
esac

mkdir -p "$LOG_DIR"
DIR="$(mktemp -d)"
trap 'rm -rf "$DIR"' EXIT
mkdir "$DIR/bin" "$DIR/data" "$DIR/work"

gcc -O2 -w -static "$SAMPLES/suite.c" -o "$DIR/bin/suite-static" -lm &
gcc -O2 -w "$SAMPLES/suite.c" -o "$DIR/bin/suite-dynamic" -lm &
gcc -O2 -w -static-pie "$SAMPLES/suite.c" -o "$DIR/bin/suite-pie" -lm &
g++ -O2 -std=c++20 "$SAMPLES/cxx.cpp" -o "$DIR/bin/cxx-dynamic" &
g++ -O2 -std=c++20 -static "$SAMPLES/cxx.cpp" -o "$DIR/bin/cxx-static" &
gcc -m32 -march=x86-64 -O2 -w -static "$SAMPLES/suite.c" -o "$DIR/bin/suite32-static" -lm &
gcc -m32 -march=x86-64 -O2 -w "$SAMPLES/suite.c" -o "$DIR/bin/suite32-dynamic" -lm &
gcc -m32 -march=x86-64 -O2 -w -static-pie "$SAMPLES/suite.c" -o "$DIR/bin/suite32-pie" -lm &
g++ -m32 -march=x86-64 -O2 -w -std=c++20 "$SAMPLES/cxx.cpp" -o "$DIR/bin/cxx32-dynamic" &
g++ -m32 -march=x86-64 -O2 -w -std=c++20 -static "$SAMPLES/cxx.cpp" -o "$DIR/bin/cxx32-static" &
if command -v rustc >/dev/null; then rustc -O "$SAMPLES/hello.rs" -o "$DIR/bin/rust-hello" & fi
if command -v go >/dev/null; then CGO_ENABLED=0 GOCACHE="${GOCACHE:-$DIR/go}" GOFLAGS=-mod=mod go build -o "$DIR/bin/go-hello" "$SAMPLES/hello.go" && CGO_ENABLED=0 GOARCH=386 GOCACHE="${GOCACHE:-$DIR/go}" GOFLAGS=-mod=mod go build -o "$DIR/bin/go32-hello" "$SAMPLES/hello.go" & fi
wait
for made in suite-static suite-dynamic suite-pie cxx-dynamic cxx-static suite32-static suite32-dynamic suite32-pie cxx32-dynamic cxx32-static; do
    [ -x "$DIR/bin/$made" ] || { echo "FAIL $made was not built" >&2; exit 1; }
done
for name in stty sleep $(awk '/^terminal / { print $2; next } !/^[#\t]/ { print $1 }' "$CASES" | sort -u); do
    [ -e "$DIR/bin/$name" ] && continue
    path="$(command -v "gnu$name" || command -v "$name" || true)"
    case "$path" in /*) cp -L "$path" "$DIR/bin/$name" ;; esac
done
for path in /usr/lib/cargo/bin/coreutils/coreutils; do [ ! -e "$path" ] || cp -L "$path" "$DIR/bin/coreutils"; done
python3 -I "$SAMPLES/data.py" "$DIR/data"

python3 -I tools/linux-compare.py "$ISO" "$STELLARFS" "$DIR/work" "$LOG_DIR/linux-$ACCEL-$CORES.log" "$CORES" "$ACCEL" "$DIR/bin" "$CASES" "$DIR"/data/*
