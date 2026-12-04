"""Convertit une image (JPG, PNG, HEIC...) en image de demarrage pour la carte.

Recadre au centre pour remplir 320 x 240, puis ecrit des pixels RGB565
(uint16 little-endian) : le format de /splash.raw lu par le lanceur.
Utilise "sips" (fourni avec macOS) : aucune dependance a installer.

    python3 scripts/make_splash.py photo.jpg sortie/splash.raw [apercu.bmp]
"""
import os
import struct
import subprocess
import sys
import tempfile

W, H = 320, 240


def sips(*args):
    return subprocess.run(["sips", *args], check=True, capture_output=True, text=True).stdout


def size_of(path):
    out = sips("-g", "pixelWidth", "-g", "pixelHeight", path)
    vals = {}
    for line in out.splitlines():
        line = line.strip()
        if line.startswith("pixelWidth:"):
            vals["w"] = int(line.split(":")[1])
        elif line.startswith("pixelHeight:"):
            vals["h"] = int(line.split(":")[1])
    return vals["w"], vals["h"]


def read_bmp(path):
    data = open(path, "rb").read()
    off = struct.unpack_from("<I", data, 10)[0]
    w, h = struct.unpack_from("<ii", data, 18)
    bpp = struct.unpack_from("<H", data, 28)[0]
    if bpp not in (24, 32):
        raise SystemExit("BMP %d bits non gere" % bpp)
    bottom_up = h > 0
    h = abs(h)
    step = bpp // 8
    row = (w * step + 3) & ~3
    px = []
    for y in range(h):
        sy = h - 1 - y if bottom_up else y
        base = off + sy * row
        for x in range(w):
            b, g, r = data[base + x * step: base + x * step + 3]
            px.append((r, g, b))
    return w, h, px


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    src, dst = sys.argv[1], sys.argv[2]
    preview = sys.argv[3] if len(sys.argv) > 3 else None
    with tempfile.TemporaryDirectory() as tmp:
        work = os.path.join(tmp, "img.bmp")
        sips("-s", "format", "bmp", src, "--out", work)
        w, h = size_of(work)
        s = max(W / w, H / h)                       # remplir l'ecran, puis recadrer
        nw, nh = max(W, round(w * s)), max(H, round(h * s))
        sips("-z", str(nh), str(nw), work)
        sips("-c", str(H), str(W), work)            # recadrage centre
        bw, bh, px = read_bmp(work)
        if (bw, bh) != (W, H):
            raise SystemExit("taille inattendue %dx%d" % (bw, bh))
        if preview:
            sips("-s", "format", "bmp", work, "--out", preview)
    out = bytearray()
    for r, g, b in px:
        out += struct.pack("<H", ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3))
    os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
    open(dst, "wb").write(out)
    print("ok : %s (%d octets)" % (dst, len(out)))


if __name__ == "__main__":
    main()
