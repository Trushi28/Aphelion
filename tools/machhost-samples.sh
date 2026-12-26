#!/bin/sh
set -eu

HOST="${1:-build/userland/machhost.elf}"
BIN="$(cd "$(dirname "$0")/macho-samples/bin" && pwd)"
case "$HOST" in /*) ;; *) HOST="$PWD/$HOST" ;; esac
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cd "$WORK"
failures=0
check() {
    description="$1" status="$2" want="$3"
    shift 3
    rc=0
    out="$(timeout -s KILL "${LIMIT:-60}" "$HOST" "$@" 2>&1)" || rc=$?
    if [ "$rc" = "$status" ] && printf '%s\n' "$out" | grep -qF -- "$want"; then
        echo "ok    $description"
    else
        echo "FAIL  $description: status $rc, not $status, or without \"$want\""
        printf '%s\n' "$out" | tail -n 5
        failures=$((failures + 1))
    fi
}
check "a program built for macOS" 0 "hello from a macOS program" "$BIN/greet"
check "a universal file" 0 "hello from a macOS program" "$BIN/universal"
check "a program for ARM is refused" 127 "built for another processor" "$BIN/arm"
check "a missing function is named when it is called" 134 "_" "$BIN/missing" x
check "files, memory, threads, signals, time and children, with chained fixups" 0 " 0 failed" "$BIN/suite"
check "the same with the older link information" 0 " 0 failed" "$BIN/suite-old"
check "sockets, letters, addresses and names, at home" 0 " 0 failed" "$BIN/net" home
printf 'not a program' > plain
check "a file that is no program is refused" 127 "not a Mach-O file" ./plain
head -c 5000 "$BIN/suite" > short
check "a cut-off program is refused" 127 "[machhost]" ./short
[ "$failures" = 0 ] || { echo "$failures FAILED"; exit 1; }
