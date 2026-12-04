"""Icones des onglets (emojis Twemoji) -> src/common/emoji.c

Twemoji (c) Twitter / contributeurs, licence CC-BY 4.0 :
github.com/jdecked/twemoji (assets/72x72). Images dans assets/emoji/.
Deux versions par icone, SIZE x SIZE :
  emo_<nom>      couleurs + alpha (LV_IMG_CF_TRUE_COLOR_ALPHA) : theme "Couleurs"
  (et emo_<nom>_xl / emo_<nom>_xl_lum en SIZE_XL pour le menu plein ecran)
  emo_<nom>_lum  luminance x alpha (LV_IMG_CF_ALPHA_8BIT) : teintee par la couleur
                 des themes monochromes (vert, ambre, rouge, kaki, bleu)

    python scripts/make_emoji.py     (necessite Pillow)
"""
import os
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "assets", "emoji")
NAMES = ["gear", "earth", "sun", "moon", "saturn", "rocket", "star", "antenna", "plane", "balloon"]
SIZE = 28        # onglets
SIZE_XL = 56     # menu plein ecran (un toucher)


def arr(name, data):
    o = [f"static const uint8_t {name}_map[] = {{"]
    for i in range(0, len(data), 24):
        o.append("  " + ",".join(f"0x{v:02x}" for v in data[i:i + 24]) + ",")
    o.append("};")
    return o


def main():
    out = ["// genere par scripts/make_emoji.py - ne pas modifier",
           "// Twemoji (c) Twitter et contributeurs, CC-BY 4.0", "#include <lvgl.h>", ""]
    for n, size, sfx in [(n, SIZE_XL, "_xl") for n in NAMES]:   # seule la taille du menu sert
        im = Image.open(os.path.join(SRC, n + ".png")).convert("RGBA")
        im = im.convert("RGBa").resize((size, size), Image.LANCZOS).convert("RGBA")
        col, lum = bytearray(), bytearray()
        for r, g, b, a in im.getdata():
            v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            col += bytes((v & 0xFF, v >> 8, a))
            l = (0.299 * r + 0.587 * g + 0.114 * b) / 255.0
            lum.append(int(round(a * (0.30 + 0.70 * l))))       # les zones sombres restent visibles
        for suffix, data, cf in (("", col, "LV_IMG_CF_TRUE_COLOR_ALPHA"), ("_lum", lum, "LV_IMG_CF_ALPHA_8BIT")):
            nm = f"emo_{n}{sfx}{suffix}"
            out += arr(nm, data)
            out += [f"const lv_img_dsc_t {nm} = {{",
                    f"  .header = {{ .cf = {cf}, .always_zero = 0, .reserved = 0, .w = {size}, .h = {size} }},",
                    f"  .data_size = {len(data)},", f"  .data = {nm}_map,", "};", ""]
    with open(os.path.join(ROOT, "src", "common", "emoji.c"), "w") as f:
        f.write("\n".join(out) + "\n")
    print(f"{len(NAMES)} icones {SIZE_XL}x{SIZE_XL}")


if __name__ == "__main__":
    main()
