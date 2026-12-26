import os
import re
import sys

names = set()
for line in open(sys.argv[1]):
    m = re.match(r'\s*MACH_(\w+)\(("?)([^",)]+)"?', line)
    if not m:
        continue
    kind, quoted, name = m.groups()
    if kind == "AS":
        names.add(name)
        continue
    suffix = {"I": "$INODE64", "X": "$DARWIN_EXTSN", "N": "$NOCANCEL"}.get(kind)
    if kind == "CHK":
        names.add("___" + name + "_chk")
    elif kind == "R":
        names.update("_" + name + s for s in ("", "f", "l"))
    else:
        names.add("_" + name)
        if suffix:
            names.add("_" + name + suffix)
os.makedirs(sys.argv[2])
with open(sys.argv[2] + "/libSystem.tbd", "w") as out:
    out.write("--- !tapi-tbd\ntbd-version: 4\ntargets: [ x86_64-macos, arm64-macos ]\ninstall-name: '/usr/lib/libSystem.B.dylib'\nexports:\n  - targets: [ x86_64-macos, arm64-macos ]\n    symbols: [ ")
    out.write(", ".join("'" + n + "'" for n in sorted(names)))
    out.write(" ]\n...\n")
