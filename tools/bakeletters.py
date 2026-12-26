#!/usr/bin/env python3
import argparse
import struct
import sys

from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.ttLib import TTCollection, TTFont

MAGIC = 0x5254_4C41
VERSION = 1
LETTERS = [
    (0x20, 0x7E), (0xA0, 0x17F), (0x192, 0x192), (0x1A0, 0x1A1), (0x1AF, 0x1B0), (0x1CD, 0x1DC), (0x218, 0x21B), (0x237, 0x237),
    (0x2C6, 0x2C7), (0x2D8, 0x2DD), (0x384, 0x3CE), (0x400, 0x45F), (0x490, 0x493), (0x49A, 0x49B), (0x4A2, 0x4A3), (0x4AE, 0x4B3),
    (0x4BA, 0x4BB), (0x4D8, 0x4D9), (0x4E8, 0x4E9), (0x1E80, 0x1E85), (0x1E9E, 0x1E9E), (0x1EA0, 0x1EF9), (0x2010, 0x2027),
    (0x202F, 0x203E), (0x2044, 0x2044), (0x2070, 0x208E), (0x20A0, 0x20C0), (0x2100, 0x2122), (0x2126, 0x2126), (0x212E, 0x212E),
    (0x2150, 0x215E), (0x2190, 0x21FF), (0x2200, 0x2265), (0x2300, 0x232B), (0x23CE, 0x23CF), (0x2500, 0x259F), (0x25A0, 0x25FF),
    (0x2605, 0x2606), (0x2610, 0x2612), (0x2660, 0x2666), (0x2713, 0x2717), (0x2764, 0x2764), (0xFFFD, 0xFFFD),
]
KERNED = [(0x20, 0x7E), (0xC0, 0xFF), (0x2018, 0x201D)]


def varint(n):
    out = bytearray()
    while n > 127:
        out.append(n & 127 | 128)
        n >>= 7
    out.append(n)
    return bytes(out)


def zigzag(n):
    return n * 2 if n >= 0 else -n * 2 - 1


def contours(glyphs, name):
    pen = DecomposingRecordingPen(glyphs)
    glyphs[name].draw(pen)
    out, now = [], []
    for what, points in pen.value:
        if what == "moveTo":
            now = [(points[0], 1)]
        elif what == "lineTo":
            now.append((points[0], 1))
        elif what == "qCurveTo":
            if points[-1] is None:
                now = [(p, 0) for p in points[:-1]]
            else:
                now += [(p, 0) for p in points[:-1]] + [(points[-1], 1)]
        elif what == "closePath":
            if len(now) > 1 and now[0] == now[-1]:
                now.pop()
            if len(now) > 2:
                out.append(now)
        else:
            sys.exit("a glyph has a segment of an unknown kind: " + what)
    return out


def outline(shapes):
    out = bytearray(varint(len(shapes)))
    x = y = 0
    for shape in shapes:
        out += varint(len(shape))
        for (px, py), on in shape:
            px, py = round(px), round(py)
            out += varint(zigzag(px - x) << 1 | on) + varint(zigzag(py - y))
            x, y = px, py
    return bytes(out)


def pairs(font, cmap):
    wanted = [cp for a, b in KERNED for cp in range(a, b + 1) if cp in cmap]
    names = {cmap[cp] for cp in wanted}
    if "GPOS" not in font:
        return {}
    table = font["GPOS"].table
    lookups = sorted({i for f in table.FeatureList.FeatureRecord if f.FeatureTag == "kern" for i in f.Feature.LookupListIndex})
    found = {}
    for i in lookups:
        done = set()
        for sub in table.LookupList.Lookup[i].SubTable:
            if sub.LookupType == 9:
                sub = sub.ExtSubTable
            if sub.LookupType != 2:
                continue
            covered = [g for g in sub.Coverage.glyphs if g in names]
            if sub.Format == 1:
                for g, record in zip(sub.Coverage.glyphs, sub.PairSet):
                    if g not in names:
                        continue
                    for pair in record.PairValueRecord:
                        if pair.SecondGlyph in names and (g, pair.SecondGlyph) not in done:
                            done.add((g, pair.SecondGlyph))
                            found[g, pair.SecondGlyph] = found.get((g, pair.SecondGlyph), 0) + (pair.Value1.XAdvance if pair.Value1 and hasattr(pair.Value1, "XAdvance") else 0)
            else:
                for g in covered:
                    row = sub.Class1Record[sub.ClassDef1.classDefs.get(g, 0)].Class2Record
                    for h in names:
                        if (g, h) in done:
                            continue
                        value = row[sub.ClassDef2.classDefs.get(h, 0)].Value1
                        done.add((g, h))
                        amount = value.XAdvance if value and hasattr(value, "XAdvance") else 0
                        if amount:
                            found[g, h] = found.get((g, h), 0) + amount
    return {k: v for k, v in found.items() if v}


def bake(font, mono):
    cmap = font.getBestCmap()
    glyphs = font.getGlyphSet()
    units = font["head"].unitsPerEm
    names, runs = [".notdef"], []
    number = {".notdef": 0}
    for a, b in LETTERS:
        for cp in range(a, b + 1):
            name = cmap.get(cp)
            if name is None:
                continue
            if name not in number:
                number[name] = len(names)
                names.append(name)
            n = number[name]
            if runs and runs[-1][0] + runs[-1][1] == cp and runs[-1][2] + runs[-1][1] == n:
                runs[-1][1] += 1
            else:
                runs.append([cp, 1, n])
    shapes = [outline(contours(glyphs, n)) for n in names]
    places, at = [0], 0
    for s in shapes:
        at += len(s)
        places.append(at)
    kerns = [] if mono else sorted((number[a], number[b], v) for (a, b), v in pairs(font, cmap).items())
    os2, hhea = font["OS/2"], font["hhea"]
    out = struct.pack("<HhhHHHHHI", units, hhea.ascent, hhea.descent, max(hhea.lineGap, 0), os2.sxHeight, os2.sCapHeight, len(runs), len(names), len(kerns))
    out += b"".join(struct.pack("<IHH", *r) for r in runs)
    out += b"".join(struct.pack("<I", p) for p in places)
    out += b"".join(struct.pack("<H", round(glyphs[n].width)) for n in names)
    out += b"".join(struct.pack("<HHh", *k) for k in kerns)
    out += b"".join(shapes)
    print("%4d glyphs, %4d runs, %5d kerned pairs, %6d bytes" % (len(names), len(runs), len(kerns), len(out)))
    return out + bytes(-len(out) % 4)


def main():
    p = argparse.ArgumentParser(description="Bakes font outlines into the file Cornea hands to every program that draws text")
    p.add_argument("inter", help="Inter.ttc, version 4")
    p.add_argument("mono", help="JetBrainsMono-Regular.ttf")
    p.add_argument("mono_bold", help="JetBrainsMono-Bold.ttf")
    p.add_argument("out")
    a = p.parse_args()
    faces = {f["name"].getDebugName(4): f for f in TTCollection(a.inter).fonts}
    baked = [bake(faces["Inter Regular"], False), bake(faces["Inter SemiBold"], False), bake(TTFont(a.mono), True), bake(TTFont(a.mono_bold), True)]
    head = struct.pack("<IHH", MAGIC, VERSION, len(baked))
    at = len(head) + 8 * len(baked)
    for b in baked:
        head += struct.pack("<II", at, len(b))
        at += len(b)
    with open(a.out, "wb") as f:
        f.write(head + b"".join(baked))
    print("%s: %d bytes" % (a.out, at))


if __name__ == "__main__":
    main()
