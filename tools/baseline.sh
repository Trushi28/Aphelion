#!/bin/sh
set -eu

for file in "$@"; do
    code="$(mktemp)"
    trap 'rm -f "$code"' EXIT
    objdump -d --no-show-raw-insn "$file" >"$code"
    [ "$(grep -cE '^ *[0-9a-f]+:' "$code")" -gt 0 ] || { echo "$file: there is no code to look at" >&2; exit 1; }
    found="$(grep -cE '[[:space:]]v[a-z0-9]+[[:space:]].*%[xyz]mm' "$code" || true)"
    if [ "$found" != 0 ]; then
        echo "$file: $found AVX instructions, which would spoil the registers of the program it carries" >&2
        grep -m 3 -E '[[:space:]]v[a-z0-9]+[[:space:]].*%[xyz]mm' "$code" >&2
        exit 1
    fi
    rm -f "$code"
done
