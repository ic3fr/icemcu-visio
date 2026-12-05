"""Icones d'applications du lanceur : assets/icons/<nom>.jpg -> code C + JPEG web.

Pour chaque image (carre arrondi a bord noir, sur fond blanc) :
  - le blanc exterieur (atteint depuis les coins) devient transparent ;
  - l'image est recadree sur le carre, puis reduite a SIZE x SIZE ;
  - ecran : image LVGL LV_IMG_CF_TRUE_COLOR_ALPHA (RGB565 + alpha, 3 octets/pixel)
    dans src/launcher/appicons.c ;
  - page web : JPEG WEB x WEB sur fond noir, dans src/launcher/appicons_web.h.

    python scripts/make_app_icons.py      (necessite Pillow)
"""
import io
import os
from collections import deque

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "assets", "icons")
# image source quand elle differe du nom de l'icone
SOURCE = {"spectreplus": "mp3", "lanscan": "reseau2"}

NAMES = ["astro", "radio", "avion", "sphere", "horloge", "spectre", "visage", "reseau", "spectreplus", "anspectre", "ais", "satellites", "lanscan", "facette", "vsisa", "param"]
SIZE = 80       # ecran : 3 icones par ligne, pages a faire glisser
WEB = 120       # page web


def is_white(p):
    return p[0] > 215 and p[1] > 215 and p[2] > 215


def cut(path):
    im = Image.open(path).convert("RGB")
    w, h = im.size
    px = im.load()
    bg = bytearray(w * h)                       # 1 = blanc exterieur
    q = deque()
    for x, y in ((0, 0), (w - 1, 0), (0, h - 1), (w - 1, h - 1)):
        if is_white(px[x, y]):
            bg[y * w + x] = 1
            q.append((x, y))
    while q:
        x, y = q.popleft()
        for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if 0 <= nx < w and 0 <= ny < h and not bg[ny * w + nx] and is_white(px[nx, ny]):
                bg[ny * w + nx] = 1
                q.append((nx, ny))
    xs = [i % w for i in range(w * h) if not bg[i]]
    ys = [i // w for i in range(w * h) if not bg[i]]
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    side = max(x1 - x0, y1 - y0) + 1
    cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
    box = (cx - side // 2, cy - side // 2, cx - side // 2 + side, cy - side // 2 + side)
    rgba = im.convert("RGBA")
    a = rgba.load()
    for i in range(w * h):
        if bg[i]:
            a[i % w, i // w] = (0, 0, 0, 0)
    return rgba.crop(box)


def shrink(im, n):
    return im.convert("RGBa").resize((n, n), Image.LANCZOS).convert("RGBA")


def main():
    c = ['// genere par scripts/make_app_icons.py - ne pas modifier',
         '#include <lvgl.h>', '']
    web = ['// genere par scripts/make_app_icons.py - ne pas modifier',
           '#pragma once', '#include <Arduino.h>', '']
    for name in NAMES:
        big = cut(os.path.join(SRC, SOURCE.get(name, name) + ".jpg"))
        small = shrink(big, SIZE)
        data = bytearray()
        for r, g, b, al in small.getdata():
            v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            data += bytes((v & 0xFF, v >> 8, al))
        c.append(f'static const uint8_t {name}_map[] = {{')
        for i in range(0, len(data), 24):
            c.append('  ' + ','.join(f'0x{v:02x}' for v in data[i:i + 24]) + ',')
        c.append('};')
        c.append(f'const lv_img_dsc_t appicon_{name} = {{')
        c.append(f'  .header = {{ .cf = LV_IMG_CF_TRUE_COLOR_ALPHA, .always_zero = 0, .reserved = 0, .w = {SIZE}, .h = {SIZE} }},')
        c.append(f'  .data_size = {len(data)},')
        c.append(f'  .data = {name}_map,')
        c.append('};')
        c.append('')

        # version "phosphore" : luminance x alpha (LV_IMG_CF_ALPHA_8BIT), teintee
        # a l'ecran par la couleur du theme (recolor) sur un carre noir
        lum = bytearray()
        for r, g, b, al in small.getdata():
            l = (0.299 * r + 0.587 * g + 0.114 * b) / 255.0
            l = min(1.0, max(0.0, (l - 0.08) / 0.70)) ** 0.9
            lum.append(int(round(l * al)))
        c.append(f'static const uint8_t {name}_lum_map[] = {{')
        for i in range(0, len(lum), 24):
            c.append('  ' + ','.join(f'0x{v:02x}' for v in lum[i:i + 24]) + ',')
        c.append('};')
        c.append(f'const lv_img_dsc_t appicon_{name}_lum = {{')
        c.append(f'  .header = {{ .cf = LV_IMG_CF_ALPHA_8BIT, .always_zero = 0, .reserved = 0, .w = {SIZE}, .h = {SIZE} }},')
        c.append(f'  .data_size = {len(lum)},')
        c.append(f'  .data = {name}_lum_map,')
        c.append('};')
        c.append('')

        w = shrink(big, WEB)
        flat = Image.new("RGB", (WEB, WEB), (0, 0, 0))
        flat.paste(w, mask=w.split()[3])
        buf = io.BytesIO()
        flat.save(buf, "JPEG", quality=85, optimize=True)
        jb = buf.getvalue()
        web.append(f'static const uint8_t WEBICON_{name.upper()}[{len(jb)}] PROGMEM = {{')
        for i in range(0, len(jb), 24):
            web.append('  ' + ','.join(f'0x{v:02x}' for v in jb[i:i + 24]) + ',')
        web.append('};')
        small.save(os.path.join(SRC, f"{name}_{SIZE}.png"))
        print(f"{name}: ecran {len(data)} o, web {len(jb)} o")

    with open(os.path.join(ROOT, "src", "launcher", "appicons.c"), "w") as f:
        f.write("\n".join(c) + "\n")
    with open(os.path.join(ROOT, "src", "launcher", "appicons_web.h"), "w") as f:
        f.write("\n".join(web) + "\n")


if __name__ == "__main__":
    main()
