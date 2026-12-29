#!/bin/sh
set -e
cd "$(dirname "$0")"
OUT="${1:-bin32}"
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
mkdir -p "$OUT"
LD="lld-link /nodefaultlib /timestamp:0 /brepro /safeseh:no /subsystem:console /entry:mainCRTStartup"
printf 'LIBRARY kernel32.dll\nEXPORTS\nExitProcess@4\nGetStdHandle@4\nWriteFile@20\n' > "$W/kernel32.def"
llvm-dlltool -m i386 -k -d "$W/kernel32.def" -l "$W/kernel32.lib"
for f in console teb tlscb; do
    clang -target i686-pc-windows-msvc -O1 -fno-stack-protector -fno-ident -c $f.c -o "$W/$f.obj"
    $LD "/out:$OUT/$f.exe" "$W/$f.obj" "$W/kernel32.lib"
done
$LD /dynamicbase:no /fixed /base:0x400000 "/out:$OUT/fixed.exe" "$W/console.obj" "$W/kernel32.lib"
sh msvc.sh "$OUT" -O1 32
MINGW_CC=i686-w64-mingw32-gcc MINGW_CXX=i686-w64-mingw32-g++ MINGW_DLLTOOL=i686-w64-mingw32-dlltool sh mingw.sh "$W/mingw" > /dev/null
for f in stdio crt ucrt dyn sysio argv files threads gnucxx memory procs join typing song net snake pacman drawing windows notes extras boxes; do cp "$W/mingw/$f.exe" "$OUT/$f.exe"; done
for f in dllmath dllchain dllplug dllfail dlldata dlllate thrdll; do cp "$W/mingw/$f.dll" "$OUT/$f.dll"; done
