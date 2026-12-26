#!/bin/sh
set -eu

URL="https://nethack.org/download/5.0.0/nethack-500-win-x64-4.zip"
SUM="0c45a45051dddfdbc30ca2f8da7b3e7b4f260f2dea70917eb812aa63912ee058"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEST="${1:-}"
if [ -z "$DEST" ]; then
    echo "usage: tools/get-nethack.sh <new directory outside the repository>" >&2
    exit 2
fi
mkdir -p "$DEST"
DEST="$(cd "$DEST" && pwd)"
case "$DEST/" in
    "$ROOT"/*) echo "refusing to use a directory inside the repository: third-party binaries are never committed" >&2; exit 2 ;;
esac
[ -z "$(ls -A "$DEST")" ] || { echo "$DEST is not empty" >&2; exit 2; }

ZIP="$(mktemp)"
trap 'rm -f "$ZIP"' EXIT
curl -sSfL -o "$ZIP" "$URL"
echo "$SUM  $ZIP" | sha256sum -c - >/dev/null || { echo "the archive is not the one this was written for: $URL" >&2; exit 1; }
python3 -I - "$ZIP" "$DEST" <<'PY'
import os, sys, zipfile
archive, out = sys.argv[1], os.path.realpath(sys.argv[2])
with zipfile.ZipFile(archive) as z:
    for member in z.namelist():
        if not os.path.realpath(os.path.join(out, member)).startswith(out + os.sep):
            sys.exit("unsafe path in the archive: " + member)
    z.extractall(out)
PY
echo "NetHack 5.0.0 for Windows is in $DEST"
echo "try it: tools/ci-nethack.sh $DEST"
