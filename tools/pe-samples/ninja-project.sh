#!/bin/sh
set -eu

HERE="$(cd "$(dirname "$0")" && pwd)"
DIR="${1:?usage: tools/pe-samples/ninja-project.sh <new directory>}"
PARTS=8

mkdir "$DIR"
cp "$HERE/bin/join.exe" "$DIR/join.exe"
{
    printf 'rule join\n  command = join.exe $out $in\n'
    printf 'rule list\n  command = join.exe $out @$out.rsp\n  rspfile = $out.rsp\n  rspfile_content = $in\n'
    printf 'rule fail\n  command = join.exe --fail "it broke"\n'
    i=0
    objects=""
    while [ "$i" -lt "$PARTS" ]; do
        printf 'build out/p%d.o: join p%d.txt\n' "$i" "$i"
        printf 'part %d\n' "$i" > "$DIR/p$i.txt"
        objects="$objects out/p$i.o"
        i=$((i + 1))
    done
    printf 'build whole.txt: list%s\nbuild broken: fail p0.txt\nbuild all: phony whole.txt\ndefault all\n' "$objects"
} > "$DIR/build.ninja"
