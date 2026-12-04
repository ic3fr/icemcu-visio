"""Genere les icones des onglets (masques alpha 8 bits) en Python pur.
Chaque icone = fonction inside(x, y) sur un carre 24x24 ; sur-echantillonnage 6x6
pour l'anticrenelage. Sorties : icons.c (LVGL) + preview.png (agrandi x8)."""
import math, sys, zlib, struct

N = 24
SS = 6

def poly_inside(x, y, pts):
    c = False
    j = len(pts) - 1
    for i in range(len(pts)):
        xi, yi = pts[i]; xj, yj = pts[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            c = not c
        j = i
    return c

def seg_dist(px, py, ax, ay, bx, by):
    vx, vy = bx - ax, by - ay
    t = max(0.0, min(1.0, ((px - ax) * vx + (py - ay) * vy) / (vx * vx + vy * vy)))
    return math.hypot(px - (ax + t * vx), py - (ay + t * vy))

# ---- Terre (globe) -----------------------------------------------------------
def earth(x, y):
    dx, dy = x - 12, y - 12
    r = math.hypot(dx, dy)
    if abs(r - 9.6) < 0.95: return True
    if r < 9.6:
        if abs(dy) < 0.8: return True                       # equateur
        e = math.hypot(dx / 4.6, dy / 9.6)                  # meridien ellipse
        if abs(e - 1) * 4.6 < 0.8: return True
        for ly in (-5.4, 5.4):                              # paralleles
            if abs(dy - ly) < 0.7: return True
    return False

# ---- Soleil ------------------------------------------------------------------
def sun(x, y):
    dx, dy = x - 12, y - 12
    if math.hypot(dx, dy) < 4.7: return True
    for k in range(8):
        a = k * math.pi / 4
        c, s = math.cos(a), math.sin(a)
        if seg_dist(dx, dy, 7.2 * c, 7.2 * s, 10.4 * c, 10.4 * s) < 1.0: return True
    return False

# ---- Lune (croissant) --------------------------------------------------------
def moon(x, y):
    return math.hypot(x - 11.5, y - 12.5) < 9.0 and math.hypot(x - 15.6, y - 8.6) > 7.4

# ---- Saturne -----------------------------------------------------------------
def saturn(x, y):
    dx, dy = x - 12, y - 12
    a = math.radians(-22)
    u = dx * math.cos(a) + dy * math.sin(a)
    v = -dx * math.sin(a) + dy * math.cos(a)
    def band(ro, rvo, ri, rvi):
        return math.hypot(u / ro, v / rvo) < 1 and math.hypot(u / ri, v / rvi) > 1
    planet = math.hypot(dx, dy) < 5.6
    ring = band(11.4, 3.9, 8.3, 2.3)
    if ring:
        if v > 0: return True                                # avant de l'anneau
        if math.hypot(dx, dy) > 6.6: return True              # arriere, hors planete
    if planet and not (v > 0 and band(12.3, 4.8, 7.4, 1.5)):  # ecart devant
        return True
    return False

# ---- Fusee (pointe en haut a droite) -------------------------------------------
def rocket(x, y):
    sx, sy = x - 12.6, y - 11.4
    t = math.radians(45)
    lx = sx * math.cos(t) + sy * math.sin(t)
    ly = -sx * math.sin(t) + sy * math.cos(t)
    body = math.hypot(lx / 3.5, (ly + 0.5) / 9.0) < 1 and ly < 5.0
    window = math.hypot(lx, ly + 2.6) < 1.55
    fin_l = poly_inside(lx, ly, [(-2.6, 0.8), (-6.4, 6.6), (-2.6, 4.9)])
    fin_r = poly_inside(lx, ly, [(2.6, 0.8), (6.4, 6.6), (2.6, 4.9)])
    flame = poly_inside(lx, ly, [(-1.7, 6.2), (1.7, 6.2), (0.0, 10.2)])
    return (body and not window) or fin_l or fin_r or flame

# ---- Etoile --------------------------------------------------------------------
STAR = []
for k in range(10):
    r = 10.8 if k % 2 == 0 else 4.4
    a = -math.pi / 2 + k * math.pi / 5
    STAR.append((12 + r * math.cos(a), 12.7 + r * math.sin(a)))
def star(x, y):
    return poly_inside(x, y, STAR)

# ---- Oeil (16x16) : a l'oeil nu ------------------------------------------------
def eye(x, y):
    # amande = intersection de deux disques ; contour + pupille
    def lens(R, c):
        return math.hypot(x - 8, y - (8 + c)) < R and math.hypot(x - 8, y - (8 - c)) < R
    outline = lens(8.8, 4.6) and not lens(7.4, 4.6)
    pupil = math.hypot(x - 8, y - 8) < 2.7
    return outline or pupil

# ---- Telescope (16x16) ----------------------------------------------------------
def telescope(x, y):
    a = math.radians(-28)                       # tube incline vers le haut a droite
    dx, dy = x - 8.0, y - 6.2
    u = dx * math.cos(a) + dy * math.sin(a)     # le long du tube
    v = -dx * math.sin(a) + dy * math.cos(a)    # en travers
    half = 1.5 + 0.06 * (u + 6.5)               # s'evase vers l'avant
    tube = -6.5 < u < 6.0 and abs(v) < half
    eyepiece = -8.0 < u <= -6.5 and abs(v) < 0.9
    legs = (seg_dist(x, y, 7.6, 8.4, 3.6, 15.2) < 0.75 or
            seg_dist(x, y, 8.4, 8.4, 12.4, 15.2) < 0.75)
    return tube or eyepiece or legs

# ---- Engrenage (reglages) --------------------------------------------------------
def gear(x, y):
    dx, dy = x - 12, y - 12
    r = math.hypot(dx, dy)
    a = math.atan2(dy, dx)
    # 8 dents : rayon exterieur module par un creneau adouci
    teeth = 8
    phase = (a * teeth / (2 * math.pi)) % 1.0
    tooth = 0.18 < phase < 0.62
    outer = 10.6 if tooth else 8.0
    return 3.6 < r < outer

# ---- Meteo (24x24) -----------------------------------------------------------------
def cloud_at(x, y, cx, cy, s=1.0, pad=0.0):
    """Nuage plein centre en (cx, cy), echelle s ; pad dilate la forme (en pixels)."""
    u, v = (x - cx) / s, (y - cy) / s
    p = pad / s
    if math.hypot(u + 4.8, v - 0.8) < 3.4 + p: return True
    if math.hypot(u + 0.5, v + 1.8) < 4.6 + p: return True
    if math.hypot(u - 4.4, v - 0.6) < 3.6 + p: return True
    return seg_dist(u, v, -5.0, 1.4, 5.0, 1.4) < 2.6 + p

def wx_cloud(x, y):
    return cloud_at(x, y, 12, 13.5, 1.25)

def _small_sun(x, y, cx, cy):
    dx, dy = x - cx, y - cy
    if math.hypot(dx, dy) < 3.3: return True
    for k in range(8):
        a = k * math.pi / 4
        c, s_ = math.cos(a), math.sin(a)
        if seg_dist(dx, dy, 5.0 * c, 5.0 * s_, 7.0 * c, 7.0 * s_) < 0.8: return True
    return False

def wx_sun_cloud(x, y):
    if cloud_at(x, y, 14, 15, 1.05): return True
    return _small_sun(x, y, 8.5, 8.5) and not cloud_at(x, y, 14, 15, 1.05, pad=1.4)

def wx_moon_cloud(x, y):
    if cloud_at(x, y, 14, 15, 1.05): return True
    crescent = math.hypot(x - 8.5, y - 8.5) < 5.2 and math.hypot(x - 11.2, y - 6.2) > 4.3
    return crescent and not cloud_at(x, y, 14, 15, 1.05, pad=1.4)

def wx_fog(x, y):
    for yy, x0, x1 in ((6, 4, 20), (10.5, 2, 17), (15, 6, 22), (19.5, 3, 18)):
        if seg_dist(x, y, x0, yy, x1, yy) < 1.2: return True
    return False

def wx_rain(x, y):
    if cloud_at(x, y, 12, 9.5, 1.1): return True
    for x0 in (7.5, 12.5, 17.5):
        if seg_dist(x, y, x0, 16.0, x0 - 1.6, 21.0) < 0.95: return True
    return False

def wx_snow(x, y):
    if cloud_at(x, y, 12, 9.5, 1.1): return True
    for cx, cy in ((7.5, 18.0), (12.0, 21.0), (16.5, 18.0)):
        if math.hypot(x - cx, y - cy) < 1.5: return True
    return False

BOLT = [(12.8, 14.5), (9.0, 19.8), (11.9, 19.8), (10.2, 23.6), (15.8, 17.6), (12.8, 17.6), (14.8, 14.5)]
def wx_storm(x, y):
    if cloud_at(x, y, 12, 9.0, 1.1) and not poly_inside(x, y, [(a, b - 0.0) for a, b in BOLT]): return True
    return poly_inside(x, y, BOLT)

# ---- Avion (vu de dessus, nez en haut) ----------------------------------------------
PLANE = [(12, 1.5), (13.6, 4.5), (13.6, 9.5), (22.5, 14.5), (22.5, 16.5), (13.6, 13.8),
         (13.2, 19.0), (16.5, 21.5), (16.5, 23.0), (12, 21.8), (7.5, 23.0), (7.5, 21.5),
         (10.8, 19.0), (10.4, 13.8), (1.5, 16.5), (1.5, 14.5), (10.4, 9.5), (10.4, 4.5)]
def plane(x, y):
    return poly_inside(x, y, PLANE)

# ---- Antenne qui emet (pylone + ondes) ---------------------------------------------------
def antenna(x, y):
    # pylone en A
    if seg_dist(x, y, 12, 9, 7, 23) < 0.9 or seg_dist(x, y, 12, 9, 17, 23) < 0.9: return True
    if seg_dist(x, y, 9.2, 17.5, 14.8, 17.5) < 0.8: return True
    if math.hypot(x - 12, y - 8.5) < 2.0: return True
    # ondes de part et d'autre
    for r in (5.0, 8.5):
        d = abs(math.hypot(x - 12, y - 8.5) - r)
        a = math.degrees(math.atan2(y - 8.5, x - 12))
        if d < 0.85 and (abs(a) < 40 or abs(a) > 140): return True
    return False

# ---- Ballon-sonde (ballon + fil + sonde) -----------------------------------------------
def balloon(x, y):
    if math.hypot((x - 12) / 6.6, (y - 8.0) / 7.4) < 1: return True          # ballon
    if poly_inside(x, y, [(10.2, 14.6), (13.8, 14.6), (12.0, 16.6)]): return True   # noeud
    if seg_dist(x, y, 12, 16.4, 12, 19.6) < 0.6: return True                 # fil
    return 9.6 < x < 14.4 and 19.4 < y < 23.2                               # sonde

# (nom, fonction, taille)
ICONS = [("gear", gear, 24), ("earth", earth, 24), ("sun", sun, 24), ("moon", moon, 24),
         ("saturn", saturn, 24), ("rocket", rocket, 24), ("star", star, 24),
         ("eye", eye, 16), ("telescope", telescope, 16),
         ("wx_cloud", wx_cloud, 24), ("wx_sun_cloud", wx_sun_cloud, 24),
         ("wx_moon_cloud", wx_moon_cloud, 24), ("wx_fog", wx_fog, 24),
         ("wx_rain", wx_rain, 24), ("wx_snow", wx_snow, 24), ("wx_storm", wx_storm, 24),
         ("plane", plane, 24), ("antenna", antenna, 24), ("balloon", balloon, 24)]

def render(fn, n):
    px = []
    for j in range(n):
        for i in range(n):
            k = 0
            for b in range(SS):
                for a in range(SS):
                    if fn(i + (a + 0.5) / SS, j + (b + 0.5) / SS): k += 1
            px.append(round(255 * k / (SS * SS)))
    return px

def write_png(path, w, h, gray):
    raw = b"".join(b"\x00" + bytes(gray[y * w:(y + 1) * w]) for y in range(h))
    def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))

out_c, preview = sys.argv[1], sys.argv[2]
data = [(name, size, render(fn, size)) for name, fn, size in ICONS]

# apercu : icones cote a cote, agrandies x8
Z, GAP = 8, 16
W = sum(size * Z + GAP for _, size, _ in data) + GAP; H = N * Z + 2 * GAP
img = [0] * (W * H)
ox = GAP
for _, size, px in data:
    for j in range(size * Z):
        for i in range(size * Z):
            img[(GAP + j) * W + ox + i] = px[(j // Z) * size + i // Z]
    ox += size * Z + GAP
write_png(preview, W, H, img)

with open(out_c, "w") as f:
    f.write("// Genere par scripts/gen_icons.py — icones (masques alpha 8 bits).\n")
    f.write("// La couleur est appliquee au dessin (recolor) : suit le theme jour/nuit.\n")
    f.write('#include <lvgl.h>\n#include "icons.h"\n\n')
    for name, size, px in data:
        f.write("static const uint8_t %s_map[%d] = {\n" % (name, len(px)))
        for j in range(size):
            f.write("  " + ",".join("%3d" % v for v in px[j * size:(j + 1) * size]) + ",\n")
        f.write("};\n")
        f.write("const lv_img_dsc_t icon_%s = {\n" % name)
        f.write("  .header = { .cf = LV_IMG_CF_ALPHA_8BIT, .always_zero = 0, .reserved = 0, .w = %d, .h = %d },\n" % (size, size))
        f.write("  .data_size = %d,\n  .data = %s_map,\n};\n\n" % (len(px), name))
print("ok", [n for n, _, _ in data])
