#!/bin/sh
set -u

NAME="${1%%:*}"
WANTED="${1#*:}"
OUT="$BUILD/pe32"
SAMPLES=tools/pe-samples/bin32
mkdir -p "$OUT/work-$NAME"
case "$NAME" in argv) LINE='argv.exe one "two three"' ;; *) LINE="$NAME.exe" ;; esac
STAGE=
[ -f "tools/pe-samples/$NAME.play" ] && STAGE="--stage tools/pe-samples/$NAME.play"
printf abc | timeout 60 "$OUT/run" "$SAMPLES/$NAME.exe" "$LINE" $STAGE --dlls "$SAMPLES" --work "$OUT/work-$NAME" > "$OUT/$NAME.txt" 2>&1
STATUS=$?
if [ -f "tools/pe-samples/$NAME.txt" ]; then
    tr -d '\r' < "$OUT/$NAME.txt" | grep -av '^exit status ' | diff -a "tools/pe-samples/$NAME.txt" - > "$OUT/$NAME.diff" || { echo "$NAME.exe as a 32-bit program does not say what tools/pe-samples/$NAME.txt says"; cat "$OUT/$NAME.diff"; exit 1; }
fi
if [ "$STATUS" != "$WANTED" ] || grep -aq 'FAIL' "$OUT/$NAME.txt"; then
    echo "$NAME.exe as a 32-bit program: status $STATUS instead of $WANTED"
    cat "$OUT/$NAME.txt"
    exit 1
fi
echo "$NAME.exe: the 32-bit build passes under the 32-bit host"
