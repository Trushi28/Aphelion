#!/usr/bin/env python3
import io
import math
import pathlib
import struct
import subprocess
import sys

from PIL import Image

out = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "rust/picture/samples")
out.mkdir(parents=True, exist_ok=True)
W, H = 37, 29


def scene(alpha):
    im = Image.new("RGBA", (W, H))
    for y in range(H):
        for x in range(W):
            r = int(127 + 120 * math.sin(x / 9))
            g = y * 255 // (H - 1)
            b = (x + y) * 255 // (W + H - 2)
            a = min(255, x * 9) if alpha else 255
            im.putpixel((x, y), (r, g, b, a))
    return im


def magick(im, name, *how):
    data = io.BytesIO()
    im.save(data, "PNG")
    subprocess.run(["magick", "png:-", "-strip", *how, name], input=data.getvalue(), check=True)


def answer(path):
    if path.suffix == ".jpg":
        im = Image.open(io.BytesIO(subprocess.run(["djpeg", "-nosmooth", "-dct", "int", path], stdout=subprocess.PIPE, check=True).stdout))
    else:
        im = Image.open(path)
    if im.mode.startswith("I"):
        im = im.point(lambda v: v / 257).convert("L")
    im = im.convert("RGBA")
    raw = bytearray()
    for r, g, b, a in im.get_flattened_data():
        m = lambda c: (c * a + 127) // 255
        raw += bytes((m(r), m(g), m(b), a))
    return struct.pack("<II", *im.size) + bytes(raw)


full, clear = scene(False), scene(True)
grey = full.convert("L")
full.convert("RGB").save(out / "rgb.png", optimize=True)
clear.save(out / "rgba.png")
grey.save(out / "grey.png")
clear.convert("LA").save(out / "grey-alpha.png")
full.convert("RGB").quantize(200).save(out / "names.png")
for bits in (1, 2, 4):
    full.convert("RGB").quantize(1 << bits).save(out / f"names{bits}.png", bits=bits)
    magick(grey.convert("RGB"), f"png:{out}/grey{bits}.png", "-colorspace", "Gray", "-define", "png:color-type=0", "-define", f"png:bit-depth={bits}", "-depth", str(bits))
see = full.convert("RGB").quantize(16)
see.save(out / "names-clear.png", transparency=bytes([0, 90, 180, 255]))
full.convert("RGB").save(out / "rgb-clear.png", transparency=full.getpixel((5, 5))[:3])
magick(full.convert("RGB"), f"PNG48:{out}/rgb16.png", "-depth", "16")
magick(clear, f"PNG32:{out}/laced.png", "-interlace", "PNG")
magick(grey.convert("RGB").crop((0, 0, 3, 2)), f"png:{out}/laced-tiny.png", "-colorspace", "Gray", "-interlace", "PNG")
full.convert("RGB").save(out / "plain.png", compress_level=0)
full.convert("RGB").save(out / "rgb.bmp")
full.convert("RGB").quantize(200).save(out / "names.bmp")
grey.convert("1").save(out / "one.bmp")
clear.save(out / "rgba.bmp")
rgb = full.convert("RGB")
rgb.save(out / "444.jpg", quality=92, subsampling=0)
rgb.save(out / "422.jpg", quality=92, subsampling=1)
rgb.save(out / "420.jpg", quality=92, subsampling=2, optimize=True)
grey.save(out / "grey.jpg", quality=92)
rgb.save(out / "restart.jpg", quality=92, subsampling=2, restart_marker_blocks=2)
rgb.save(out / "progressive.jpg", quality=92, progressive=True)
for old in out.glob("*.raw"):
    old.unlink()
for path in sorted(out.iterdir()):
    if path.name != "progressive.jpg":
        (out / (path.name + ".raw")).write_bytes(answer(path))
