import glob
import os
import re
import sys

HOST, SYSTEM = sys.argv[1], sys.argv[2]
TARGETS = "[ x86_64-macos, arm64-macos ]"


def listed(path):
    names = set()
    for line in open(path):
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
    return names


def write(path, install, names, classes=()):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as out:
        out.write("--- !tapi-tbd\ntbd-version: 4\ntargets: %s\ninstall-name: '%s'\nexports:\n  - targets: %s\n    symbols: [ " % (TARGETS, install, TARGETS))
        out.write(", ".join("'" + n + "'" for n in sorted(names)))
        out.write(" ]\n")
        if classes:
            out.write("    objc-classes: [ " + ", ".join(sorted(classes)) + " ]\n")
        out.write("...\n")


write(SYSTEM + "/usr/lib/libSystem.tbd", "/usr/lib/libSystem.B.dylib", listed(HOST + "/exports.inc"))
frame = listed(HOST + "/frameworks.inc")
drawn = set(re.findall(r"^inline [^=\n]*?[ *&](NS\w+)\(", "".join(open(p).read() for p in glob.glob(HOST + "/ak*.hpp")), re.M))
home = {"Foundation": set(), "AppKit": set(), "CoreFoundation": set(), "CoreGraphics": set(), "QuartzCore": set(), "objc": set()}
for n in frame:
    plain = n.lstrip("_")
    if plain in drawn or plain.startswith(("NSApp", "NSFontWeight", "NSViewNo")):
        home["AppKit"].add(n)
        continue
    home["CoreFoundation" if plain.startswith(("CF", "kCF")) else "CoreGraphics" if plain.startswith(("CG", "kCG")) else "Foundation" if plain.startswith("NS") and "Concrete" not in plain else "objc"].add(n)
classes = {"Foundation": set(), "AppKit": set(), "QuartzCore": set()}
for path in glob.glob(HOST + "/*.hpp"):
    where = "AppKit" if os.path.basename(path).startswith("ak") else "Foundation"
    found = re.findall(r"^MACH_KIND\((\w+),", open(path).read(), re.M)
    classes[where].update(n for n in found if n.startswith("NS"))
    classes["QuartzCore"].update(n for n in found if n.startswith("CA"))
classes["Foundation"].discard("NSObject")
write(SYSTEM + "/usr/lib/libobjc.tbd", "/usr/lib/libobjc.A.dylib", home["objc"], {"NSObject"})
for name in ("Foundation", "AppKit", "CoreFoundation", "CoreGraphics", "QuartzCore"):
    folder = "/System/Library/Frameworks/%s.framework/" % name
    version = "A" if name.startswith(("Core", "Quartz")) else "C"
    write(SYSTEM + folder + name + ".tbd", folder + "Versions/" + version + "/" + name, home[name], classes.get(name, ()))
