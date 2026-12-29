#!/bin/sh
set -eu

HOST="${1:-build/userland/machhost.elf}"
STAGE="${2:-build/machhost_stage}"
SAMPLES="$(cd "$(dirname "$0")/macho-samples" && pwd)"
BIN="$SAMPLES/bin"
LETTERS="$(cd "$(dirname "$0")/../rust/canvas/data" && pwd)/letters.bin"
case "$HOST" in /*) ;; *) HOST="$PWD/$HOST" ;; esac
case "$STAGE" in /*) ;; *) STAGE="$PWD/$STAGE" ;; esac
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
mkdir own
export TMPDIR="$WORK/own"
check "Objective-C: messages, blocks, exceptions, texts, lists, queues, files and dates" 0 " 0 failed" "$BIN/objects"
check "the same with the older link information" 0 " 0 failed" "$BIN/objects-old"
check "an exception that nobody catches ends the program with its reason" 134 "uncaught exception 'Loud', reason: 'nobody caught" "$BIN/objects" throw
check "AppKit without a desk: views, controls, menus, tables, texts, colours, shapes and events" 0 " 0 failed" "$BIN/parts"
[ -z "$(ls -A own)" ] || { echo "FAIL  the samples left files behind"; failures=$((failures + 1)); }
printf 'not a program' > plain
check "a file that is no program is refused" 127 "not a Mach-O file" ./plain
head -c 5000 "$BIN/suite" > short
check "a cut-off program is refused" 127 "[machhost]" ./short
play() {
    name="$1"
    mkdir "home-$name"
    rc=0
    HOME="$WORK/home-$name" TMPDIR="$WORK/home-$name" timeout -s KILL "${LIMIT:-60}" "$STAGE" "$SAMPLES/$name.play" "$LETTERS" "$HOST" "$BIN/$name" > "$name.txt" 2> "$name.err" || rc=$?
    if [ "$rc" = 0 ] && diff "$SAMPLES/$name.txt" "$name.txt" > "$name.diff"; then
        echo "ok    a session with the windows of $name"
    else
        echo "FAIL  a session with the windows of $name: status $rc, or it does not say what $name.txt says"
        head -n 20 "$name.diff" "$name.err"
        : > "$name.bad"
    fi
}
for name in controls notes drawing extras; do play "$name" & done
wait
for name in *.bad; do [ ! -e "$name" ] || failures=$((failures + 1)); done
rc=0
timeout -s KILL 60 "$HOST" "$BIN/controls" > alone.txt 2>&1 || rc=$?
if [ "$rc" = 1 ] && grep -qF "no desk to show windows on" alone.txt; then
    echo "ok    a program with windows says that there is no desk"
else
    echo "FAIL  a program with windows and no desk: status $rc"
    tail -n 5 alone.txt
    failures=$((failures + 1))
fi
[ "$failures" = 0 ] || { echo "$failures FAILED"; exit 1; }
