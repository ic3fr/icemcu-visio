"""Convertit la police 5x7 "GLCD" (Adafruit, incluse dans TFT_eSPI, licence BSD)
en police LVGL 8 (1 bit/pixel, 6 px d'avance, hauteur de ligne 9 px).

Contenu : ASCII 32-126 + accents francais, degre et quelques symboles, pris dans la
table CP437 de la police d'origine.

    python3 scripts/gen_glcd_font.py <glcdfont.c> src/common/font_glcd.c [apercu.png]
"""
import re
import struct
import sys
import zlib

# Unicode -> index CP437 dans la police d'origine
EXTRA = {
    0x00B0: 0xF8,  # degre
    0x00B1: 0xF1,  # plus ou moins
    0x00B2: 0xFD,  # carre
    0x00B5: 0xE6,  # micro
    0x00B7: 0xFA,  # point median
    0x00C7: 0x80, 0x00C9: 0x90,                      # C cedille, E aigu
    0x00E0: 0x85, 0x00E2: 0x83, 0x00E4: 0x84, 0x00E7: 0x87,
    0x00E8: 0x8A, 0x00E9: 0x82, 0x00EA: 0x88, 0x00EB: 0x89,
    0x00EE: 0x8C, 0x00EF: 0x8B, 0x00F4: 0x93, 0x00F6: 0x94,
    0x00F9: 0x97, 0x00FB: 0x96, 0x00FC: 0x81,
    0x2190: 0x1B, 0x2191: 0x18, 0x2192: 0x1A, 0x2193: 0x19,   # fleches
}


def load_font(path):
    txt = open(path).read()
    body = txt[txt.index("{") + 1: txt.rindex("}")]
    vals = [int(v, 16) for v in re.findall(r"0x[0-9A-Fa-f]{2}", body)]
    if len(vals) < 256 * 5:
        raise SystemExit("police incomplete : %d octets" % len(vals))
    return [vals[i * 5:(i + 1) * 5] for i in range(256)]


def glyph_rows(cols):
    """5 colonnes (bit 0 = haut) -> 8 lignes de 5 pixels."""
    return [[(cols[x] >> y) & 1 for x in range(5)] for y in range(8)]


def pack(rows):
    bits = [b for r in rows for b in r]
    out = bytearray()
    for i in range(0, len(bits), 8):
        chunk = bits[i:i + 8] + [0] * (8 - len(bits[i:i + 8]))
        v = 0
        for b in chunk:
            v = (v << 1) | b
        out.append(v)
    return out


def main():
    src, dst = sys.argv[1], sys.argv[2]
    preview = sys.argv[3] if len(sys.argv) > 3 else None
    font = load_font(src)

    codes = list(range(32, 127)) + sorted(EXTRA)
    def cp(u):
        return u if u < 127 else EXTRA[u]

    bitmap = bytearray()
    dsc = ["    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id 0 */"]
    for u in codes:
        if u == 32:
            dsc.append("    {.bitmap_index = %d, .adv_w = 96, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0}" % len(bitmap))
            continue
        rows = glyph_rows(font[cp(u)])
        idx = len(bitmap)
        bitmap += pack(rows)
        # boite 5x8 ; la ligne du bas (descendantes) est 1 px sous la ligne de base
        dsc.append("    {.bitmap_index = %d, .adv_w = 96, .box_w = 5, .box_h = 8, .ofs_x = 0, .ofs_y = -1}" % idx)

    extra = sorted(EXTRA)
    base = extra[0]
    offs = ", ".join("0x%x" % (u - base) for u in extra)

    with open(dst, "w") as f:
        f.write("// Genere par scripts/gen_glcd_font.py depuis la police 5x7 GLCD d'Adafruit\n")
        f.write("// (TFT_eSPI, licence BSD). 1 bit/pixel, 6 px d'avance, ligne de 9 px.\n")
        f.write("// ASCII + accents francais, degre, fleches (table CP437 d'origine).\n")
        f.write('#include <lvgl.h>\n\n')
        f.write("static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {\n")
        for i in range(0, len(bitmap), 16):
            f.write("    " + ", ".join("0x%02x" % b for b in bitmap[i:i + 16]) + ",\n")
        f.write("};\n\n")
        f.write("static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {\n")
        f.write(",\n".join(dsc) + "\n};\n\n")
        f.write("static const uint16_t unicode_list_1[] = {%s};\n\n" % offs)
        f.write("static const lv_font_fmt_txt_cmap_t cmaps[] = {\n")
        f.write("    {.range_start = 32, .range_length = 95, .glyph_id_start = 1,\n"
                "     .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0,\n"
                "     .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},\n")
        f.write("    {.range_start = %d, .range_length = %d, .glyph_id_start = 96,\n"
                "     .unicode_list = unicode_list_1, .glyph_id_ofs_list = NULL, .list_length = %d,\n"
                "     .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY}\n};\n\n"
                % (base, extra[-1] - base + 1, len(extra)))
        f.write("static lv_font_fmt_txt_dsc_t font_dsc = {\n"
                "    .glyph_bitmap = glyph_bitmap, .glyph_dsc = glyph_dsc, .cmaps = cmaps,\n"
                "    .kern_dsc = NULL, .kern_scale = 0, .cmap_num = 2, .bpp = 1,\n"
                "    .kern_classes = 0, .bitmap_format = 0,\n};\n\n")
        f.write("const lv_font_t font_glcd = {\n"
                "    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,\n"
                "    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,\n"
                "    .line_height = 9, .base_line = 1,\n"
                "    .subpx = LV_FONT_SUBPX_NONE,\n"
                "    .underline_position = -1, .underline_thickness = 1,\n"
                "    .dsc = &font_dsc,\n};\n")
    print("ok : %d glyphes, %d octets de bitmap" % (len(codes), len(bitmap)))

    if preview:                                  # apercu x4 d'une phrase de test
        text = "Météo 6.4°C  à è ê ç ô ù É  ↑+4.7 ↓-12  ±0.5 µs  ABCxyz 0123"
        Z = 4
        W, H = (len(text) * 6 + 4) * Z, 12 * Z
        img = [0] * (W * H)
        for i, ch in enumerate(text):
            u = ord(ch)
            if u == 32 or (u >= 127 and u not in EXTRA):
                continue
            rows = glyph_rows(font[cp(u)])
            for y in range(8):
                for x in range(5):
                    if rows[y][x]:
                        for dy in range(Z):
                            for dx in range(Z):
                                img[((2 + y) * Z + dy) * W + (2 + i * 6 + x) * Z + dx] = 255
        raw = b"".join(b"\x00" + bytes(img[y * W:(y + 1) * W]) for y in range(H))
        def chunk(t, d):
            return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
        open(preview, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 0, 0, 0, 0))
                                  + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


if __name__ == "__main__":
    main()
