#!/bin/sh
set -eu

usage() {
    echo "usage: tools/load-tools.sh IMAGE [program...]" >&2
    echo "  puts Linux programs of this computer, with the libraries they name, into the constellation 'tools' of a Stellar image" >&2
    echo "  IMAGE is created (512 MiB) if it does not exist; without programs: bash vim less sqlite3 lua bc jq tree file and the basic commands" >&2
    exit 2
}

[ $# -ge 1 ] || usage
case "$1" in -*) usage ;; esac
IMAGE="$1"
shift
FS="${STELLARFS:-build/stellarfs}"
GROUP="${GROUP:-tools}"
[ -x "$FS" ] || { echo "$FS is missing; run: make stellarfs" >&2; exit 1; }
if [ $# -eq 0 ]; then
    set -- bash vim less sqlite3 lua bc jq tree file ls cat cp mv rm mkdir grep sed awk sort uniq head tail wc cut tr find xargs diff date sleep stty env od tee
fi

LIST="$(mktemp)"
LOG="$(mktemp)"
trap 'rm -f "$LIST" "$LOG"' EXIT
fs() {
    "$FS" "$@" > "$LOG" 2>&1 || { cat "$LOG" >&2; echo "stellarfs $1 failed on $IMAGE" >&2; exit 1; }
}
MISSING=""
for name in "$@"; do
    path="$(command -v -- "$name" 2>/dev/null || true)"
    case "$path" in
        /*) ;;
        *) for dir in /usr/bin /bin; do [ -x "$dir/$name" ] && path="$dir/$name" && break; path=""; done ;;
    esac
    if [ -z "$path" ]; then MISSING="$MISSING $name"; continue; fi
    printf '%s\t%s\n' "$(basename "$name")" "$path" >> "$LIST"
    ldd "$path" 2>/dev/null | sed -n 's/.*=> \(\/[^ ]*\).*/\1/p; s/^[[:space:]]*\(\/[^ ]*\) .*/\1/p' | while read -r lib; do
        printf '%s\t%s\n' "$(basename "$lib")" "$lib"
    done >> "$LIST"
done
sort -u -k1,1 -t"$(printf '\t')" "$LIST" -o "$LIST"
COUNT="$(wc -l < "$LIST")"
sed -i "s|^|/$GROUP/|" "$LIST"
for name in "$@"; do
    [ "$name" = vim ] || continue
    for runtime in /usr/share/vim/vim[0-9]*; do
        [ -f "$runtime/defaults.vim" ] || continue
        find "$runtime" -type f ! -path '*/doc/*' ! -path '*/lang/*' ! -path '*/spell/*' ! -path '*/tutor/*' ! -path '*/keymap/*' ! -path '*/print/*' ! -path '*/tools/*' ! -path '*/macros/*' |
            while read -r file; do printf '/%s/%s\t%s\n' "$GROUP" "${file#/usr/}" "$file"; done >> "$LIST"
    done
done

if [ ! -e "$IMAGE" ]; then
    truncate -s 512M "$IMAGE"
    fs mkfs "$IMAGE"
    echo "created $IMAGE"
fi
fs load "$IMAGE" "$LIST"
fs fsck "$IMAGE"
echo "$COUNT programs and libraries are in '$GROUP' of $IMAGE"
[ -z "$MISSING" ] || echo "not on this computer, left out:$MISSING"
