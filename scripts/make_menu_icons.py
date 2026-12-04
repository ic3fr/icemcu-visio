"""Icones couleur (style kaki du lanceur) des menus de sections des applis.

assets/icons/<nom>.jpg -> image LVGL LV_IMG_CF_TRUE_COLOR_ALPHA (RGB565 + alpha),
meme decoupe que scripts/make_app_icons.py (blanc exterieur transparent).

    python scripts/make_menu_icons.py      (necessite Pillow)
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_app_icons import cut, shrink, SRC, ROOT  # noqa: E402

# appli -> (fichier genere, [(taille en px, icones)]) ; nom C : menuicon_<nom> en 64 px,
# menuicon_<nom>_<taille> sinon
SETS = {
    "astro": ("src/astro/menuicons.c", [(64, ["globe", "soleil", "lune", "planetes", "iss", "astro"])]),
    "radio": ("src/radio/menuicons.c", [(64, ["terre", "antenne", "avion", "ballon", "iss", "soleil_ondes", "param"]),
                                        (30, ["terre", "avion", "ballon", "cloche", "iss"])]),
}


def main():
    for app, (out, groups) in SETS.items():
        c = ['// genere par scripts/make_menu_icons.py - ne pas modifier', '#include <lvgl.h>', '']
        n = 0
        for SIZE, names in groups:
          for base in names:
            name = base if SIZE == 64 else f"{base}_{SIZE}"
            n += 1
            small = shrink(cut(os.path.join(SRC, base + ".jpg")), SIZE)
            data = bytearray()
            for r, g, b, al in small.get_flattened_data() if hasattr(small, "get_flattened_data") else small.getdata():
                v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
                data += bytes((v & 0xFF, v >> 8, al))
            c.append(f'static const uint8_t m_{name}_map[] = {{')
            for i in range(0, len(data), 24):
                c.append('  ' + ','.join(f'0x{v:02x}' for v in data[i:i + 24]) + ',')
            c.append('};')
            c.append(f'const lv_img_dsc_t menuicon_{name} = {{')
            c.append(f'  .header = {{ .cf = LV_IMG_CF_TRUE_COLOR_ALPHA, .always_zero = 0, .reserved = 0, .w = {SIZE}, .h = {SIZE} }},')
            c.append(f'  .data_size = {len(data)},')
            c.append(f'  .data = m_{name}_map,')
            c.append('};')
            c.append('')
        with open(os.path.join(ROOT, out), "w") as f:
            f.write("\n".join(c))
        print(app, out, n, "icones")


if __name__ == "__main__":
    main()
