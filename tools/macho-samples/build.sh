#!/bin/sh
set -e
cd "$(dirname "$0")"
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
OUT=${1:-bin}
mkdir -p "$OUT"
python3 stub.py ../../userland/machhost "$W"
build() {
    version=$1 out=$2
    shift 2
    clang -target x86_64-apple-macos$version -O1 -Wall -Wextra -Wno-incompatible-library-redeclaration -Wno-incompatible-sysroot -ffreestanding -fno-stack-protector -nostdinc -isysroot "$W" -fuse-ld=lld -Wl,-no_uuid -Wl,-adhoc_codesign -Wl,-undefined,dynamic_lookup -nostdlib -lSystem -o "$OUT/$out" "$@"
}
build 13.0 libbase.dylib base.c -dynamiclib -Wl,-install_name,@loader_path/libbase.dylib
cp "$OUT/libbase.dylib" "$W/"
build 13.0 libextra.dylib extra.c -dynamiclib -Wl,-install_name,@rpath/libextra.dylib "-Wl,-reexport_library,$OUT/libbase.dylib"
build 13.0 suite suite.c "$OUT/libextra.dylib" -Wl,-rpath,@loader_path
clang -target x86_64-apple-macos10.13 -O1 -ffreestanding -fno-stack-protector -nostdinc -isysroot "$W" -fuse-ld=lld -Wl,-no_uuid -nostdlib -lSystem -dynamiclib -Wl,-install_name,@rpath/libextra.dylib -o "$W/libextra.dylib" extra.c "-Wl,-reexport_library,$OUT/libbase.dylib"
build 10.13 suite-old -DOLD suite.c "$W/libextra.dylib" -Wl,-rpath,@executable_path
build 13.0 plugin.dylib plugin.c "$OUT/libextra.dylib" -dynamiclib -Wl,-install_name,@rpath/plugin.dylib
build 13.0 greet greet.c
build 13.0 net net.c
build 10.13 missing missing.c
clang -target arm64-apple-macos13.0 -O1 -ffreestanding -fno-stack-protector -nostdinc -isysroot "$W" -fuse-ld=lld -Wl,-no_uuid -nostdlib -lSystem -o "$W/arm" greet.c
objects() {
    version=$1 out=$2
    shift 2
    build "$version" "$out" -fobjc-arc -fblocks -fobjc-exceptions -fexceptions -Wno-objc-root-class -Wno-unused-value -Wno-cast-function-type-mismatch -lobjc -framework Foundation "$@"
}
objects 13.0 objects objects.m
objects 10.13 objects-old objects.m
desk() {
    objects "$@" -framework AppKit -framework CoreGraphics
}
desk 13.0 controls controls.m
desk 13.0 notes notes.m
desk 10.13 drawing drawing.m
desk 13.0 extras extras.m
desk 13.0 parts parts.m
llvm-lipo -create "$OUT/greet" "$W/arm" -output "$OUT/universal"
cp "$W/arm" "$OUT/arm"
