import hashlib
import json
import os
import shutil
import subprocess

TARGET = "x86_64-unknown-linux-gnu"
UNUSED_FOLDERS = ("tests", "benches", "examples", "testdata", "third-party", "ci", "k12")
SMALL = "#![no_std]\n"
root = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "rust")
home = os.path.join(root, "vendor")
config = os.path.join(root, ".cargo", "config.toml")


def cargo(*words):
    return subprocess.run(["cargo", *words], cwd=root, check=True, capture_output=True, text=True).stdout


def digest(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def compiled():
    names = set()
    for line in cargo("tree", "--workspace", "--target", TARGET, "-e", "normal,build,dev", "--prefix", "none", "--format", "{p}").splitlines():
        words = line.split()
        if len(words) > 1:
            names.add(f"{words[0]}-{words[1][1:]}")
    return names


def keep(folder, wanted):
    note = os.path.join(folder, ".cargo-checksum.json")
    with open(note) as f:
        sums = json.load(f)
    for path, dirs, files in os.walk(folder, topdown=False):
        for name in files:
            whole = os.path.join(path, name)
            if whole != note and not wanted(os.path.relpath(whole, folder)):
                os.unlink(whole)
        if not os.listdir(path):
            os.rmdir(path)
    return note, sums


def main():
    shutil.rmtree(home, ignore_errors=True)
    if os.path.exists(config):
        os.unlink(config)
    cargo("vendor", "--locked", "--quiet", "--versioned-dirs", "vendor")
    used = compiled()
    for name in sorted(os.listdir(home)):
        folder = os.path.join(home, name)
        papers = lambda p: "/" not in p and p.upper().startswith(("LICENSE", "COPY", "NOTICE", "UNLICENSE"))
        if name in used:
            note, sums = keep(folder, lambda p: p.split("/")[0] not in UNUSED_FOLDERS and not p.startswith(".") and p not in ("Cargo.lock", "Cargo.toml.orig"))
        else:
            note, sums = keep(folder, lambda p: p == "Cargo.toml" or papers(p))
            os.makedirs(os.path.join(folder, "src"), exist_ok=True)
            with open(os.path.join(folder, "src", "lib.rs"), "w") as f:
                f.write(SMALL)
        here = [os.path.relpath(os.path.join(p, n), folder) for p, _, ns in os.walk(folder) for n in ns if os.path.join(p, n) != note]
        sums["files"] = {n: sums["files"][n] if name in used else digest(os.path.join(folder, n)) for n in here}
        with open(note, "w") as f:
            json.dump(sums, f, sort_keys=True, separators=(",", ":"))
    os.makedirs(os.path.dirname(config), exist_ok=True)
    with open(config, "w") as f:
        f.write('[source.crates-io]\nreplace-with = "copies"\n\n[source.copies]\ndirectory = "vendor"\n')
    print(f"{len(used & set(os.listdir(home)))} crates in full, {len(set(os.listdir(home)) - used)} by name only")


main()
