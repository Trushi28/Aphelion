#!/bin/sh
set -eu

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEST="${1:-}"
if [ -z "$DEST" ]; then
    echo "usage: tools/real-macos.sh <empty or new directory outside the repository>" >&2
    exit 2
fi
mkdir -p "$DEST"
DEST="$(cd "$DEST" && pwd)"
case "$DEST/" in
    "$ROOT"/*) echo "refusing to use a directory inside the repository: third-party binaries are never committed" >&2; exit 2 ;;
esac

echo "This downloads macOS builds of common command-line tools from conda-forge. Nothing is run."
mkdir -p "$DEST/packages" "$DEST/bin"
cat > "$DEST/packages.txt" <<'LIST'
4bb2269d0084394f6cd4810f57581a2751422646374d26cdbbaa34cbb66ad1c6  bash-5.3-h8213351_0.conda
4ed83961876dc8844a6f0df49c07b408efbaea275ffb0b37133e24c006990b3a  bzip2-1.0.8-h374f1ed_10.conda
a0e582dc00ea2ea7d7952e18758a4b40bfd941685a751b11109fbb4fcd65e217  coreutils-9.12-had63097_0.conda
56a2e0a52467401b33aed153f5ea9fbf7a11b9e3a2a209df3b83bf8d907703a1  diffutils-3.12-h2287256_0.conda
0fdc0f7437d88325b58f0c313269a125f011c957069de7f440b81c169ee69f98  findutils-4.10.0-h9f1239b_1.conda
ed60b0ccb2019aed8981a54bcc604613c67cf22b73ea147192c80e43540ec7cf  gawk-5.4.2-h7251bdc_0.conda
0299029e3c0d7483f33e9e0d83268e76fa9a383d9a1693e44c083f20fa08aa12  grep-3.12-hcd56cfd_3.conda
891be95d8fd8110b6f8e1673d029761a540f099e9bc62e90a35b03ee17f2629e  jq-1.8.2-ha3d0635_1.conda
f3239ace7b17f953b8e736d20e3c0f6ca6cd560bbcd75f9f37c96c9c4b97ff4f  liblzma-5.8.5-ha1762fc_0.conda
f04ef5510faa979f28c37961c9e7f3dcbbea1d8afada2590e985e3cdbe324f49  libsqlite-3.55.0-h1c5d342_100.conda
6251fd09aed83011533d5ad3aa5ea3734a4f6bf930284129bc95c7963cb45e05  libzlib-1.3.2-ha1762fc_4.conda
fc79919b9b0ce50c782fb76aeff1b9656024c64a9ef38495a42392974aa01555  lua-5.1.5-h215610b_4.conda
01eb5a54d986b550da0698a95687228bd4bd241633ae5dfc4310d3153a150867  make-4.4.1-hd77389f_4.conda
12c1d676b9a0e8109b576672519312c5428308f3f3d7706f8717e2f536d5d9e7  ncurses-6.6-hcc0dc9a_1.conda
a24c22864b0bf1fb04031137f743bd9c68c72efbba306bf7a8ccc63d7ce47aed  oniguruma-6.9.10-had63097_1.conda
1a714a7e20a701035c3cf7541186e6a784e4b33bd19d3b6943d56dbf394d36ce  pigz-2.8-h380d223_2.conda
4ddda328e3aa998b1d7909880f9064c679935edf3089ec087d6ca1e1db323342  readline-8.3-h79c474b_2.conda
87f35901fade7342fa8b7ad971349411dd6adae0fcffd9ee3f753b2308916964  sed-4.10-h2c5793c_1.conda
3ed620b71e488564496d84b6e632ff40e0d63308a236110244856679904777f9  sqlite-3.55.0-heede045_100.conda
a7a7cb659ca45211c28b1f12e3c6c24e2d9036c3889ca00b400d10056ae8f661  tree-2.3.2-ha1e9b39_0.conda
996032331c62319a3fb4fe4450b7d720dbb0fb44a0f2a3ab55caef7b9e90225b  xz-tools-5.8.5-ha1762fc_0.conda
d56bf285212f994bd5a5dada92a97a417b4f8c5effdf0e4039c54ad6d57b6b06  zstd-1.6.0-h7710f1d_0.conda
64368a142b262c400cf15e649bfeca1d07cf41f39521e5284036c42533a2dad5  gmp-6.3.0-h65442b7_3.conda
865e6651370587a36e49e9bff35f35c4dd78a094f8482a7705de68d785e76943  libexpat-2.11.0-h3332baf_0.conda
2389e03a58ed0f5e8f2469eb4d4ba80d0af378b38854ae5eee65e5b641244082  libiconv-1.18-h4ae439b_3.conda
aaf099afea3f75bf0946f37a50ca0056f28b05fd92393ad37f8a575914bcc72c  libintl-1.0-h98e67c8_0.conda
eeda17302e3f010866b64dcbcaa0b0ee6e2986c3b63534c34654911017949db7  mpfr-4.2.2-ha50206a_1.conda
2937e932b0de85d38990dd10fa163a8b9c0ae552310c89f27252afcd34115d63  pcre2-10.49-h31793e3_0.conda
LIST

cat > "$DEST/unpack.py" <<'PY'
import hashlib, io, os, subprocess, sys, tarfile, urllib.request, zipfile

dest = sys.argv[1]
for line in open(os.path.join(dest, "packages.txt")):
    want, name = line.split()
    path = os.path.join(dest, "packages", name)
    if not os.path.exists(path):
        request = urllib.request.Request("https://conda.anaconda.org/conda-forge/osx-64/" + name, headers={"User-Agent": "python-urllib"})
        data = urllib.request.urlopen(request, timeout=120).read()
        with open(path + ".part", "wb") as f:
            f.write(data)
        os.rename(path + ".part", path)
    data = open(path, "rb").read()
    if hashlib.sha256(data).hexdigest() != want:
        sys.exit("FAIL %s is not the file that was checked: delete it and try again" % name)
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        packed = z.read(next(n for n in z.namelist() if n.startswith("pkg-") and n.endswith(".tar.zst")))
    tar = tarfile.open(fileobj=io.BytesIO(subprocess.run(["zstd", "-dc"], input=packed, stdout=subprocess.PIPE, check=True).stdout))
    for m in tar.getmembers():
        folder, base = os.path.split(m.name)
        if folder != "bin" and not (folder == "lib" and base.endswith(".dylib")):
            continue
        try:
            source = tar.extractfile(m)
        except KeyError:
            source = None
        if source is None:
            continue
        body = source.read()
        if body[:4] not in (b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe"):
            continue
        out = os.path.join(dest, "bin", base)
        with open(out, "wb") as f:
            f.write(body)
        os.chmod(out, 0o755)
print("%d programs and libraries in %s/bin" % (len(os.listdir(os.path.join(dest, "bin"))), dest))
PY
python3 -I "$DEST/unpack.py" "$DEST"
