#!/bin/sh
set -u

NAME="${1%%:*}"
WANTED="${1#*:}"
OUT="$BUILD/pe32"
SAMPLES=tools/pe-samples/bin32
mkdir -p "$OUT/work-$NAME"
case "$NAME" in argv) LINE='argv.exe one "two three"' ;; *) LINE="$NAME.exe" ;; esac
printf abc | timeout 60 "$OUT/run" "$SAMPLES/$NAME.exe" "$LINE" --dlls "$SAMPLES" --work "$OUT/work-$NAME" > "$OUT/$NAME.txt" 2>&1
STATUS=$?
if [ "$STATUS" != "$WANTED" ] || grep -aq 'FAIL' "$OUT/$NAME.txt"; then
    echo "$NAME.exe as a 32-bit program: status $STATUS instead of $WANTED"
    cat "$OUT/$NAME.txt"
    exit 1
fi
echo "$NAME.exe: the 32-bit build passes under the 32-bit host"
