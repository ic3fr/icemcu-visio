"""Ajoute les petites communes (1 000 a 5 000 habitants) autour de chez soi a la
carte d'AVIONS (src/avions/vecdata.c, tableau VEC_TOWNS).

La carte est toujours centree sur le lieu configure et ne depasse pas 200 km :
seules les communes dans un rayon de RADIUS km sont gardees (toute la France
prendrait ~500 Ko de flash). A relancer si le lieu change de region.

Source : GeoNames (CC-BY 4.0), download.geonames.org/export/dump/cities1000.zip

    python3 scripts/add_small_towns.py cities1000.txt [lat lon [rayon_km]]
    (par defaut : lieu de src/common/config.h, 230 km)
"""
import math
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.path.join(ROOT, "src", "avions", "vecdata.c")


def home():
    txt = open(os.path.join(ROOT, "src", "common", "config.h")).read()
    lat = float(re.search(r"#define DEFAULT_LATITUDE\s+([-\d.]+)", txt).group(1))
    lon = float(re.search(r"#define DEFAULT_LONGITUDE\s+([-\d.]+)", txt).group(1))
    return lat, lon


def dist(a, b, c, d):
    p = math.pi / 180
    x = math.sin(a * p) * math.sin(c * p) + math.cos(a * p) * math.cos(c * p) * math.cos((b - d) * p)
    return 6371 * math.acos(max(-1.0, min(1.0, x)))


def main():
    src = sys.argv[1]
    lat0, lon0 = (float(sys.argv[2]), float(sys.argv[3])) if len(sys.argv) > 3 else home()
    radius = float(sys.argv[4]) if len(sys.argv) > 4 else 230.0
    txt = open(DATA).read()
    m = re.search(r"const VecTown VEC_TOWNS\[\d+\] = \{[^\n]*\n(.*?)\n\};\nconst int VEC_TOWN_N = \d+;", txt, re.S)
    rows = re.findall(r'\{(-?\d+),(-?\d+),(\d+),"([^"]*)"\}', m.group(1))
    towns = [(int(p), int(a), int(b), n) for a, b, p, n in rows if int(p) >= 5000]   # retire un ajout precedent
    big = len(towns)
    for row in open(src, encoding="utf-8"):
        c = row.rstrip("\n").split("\t")
        lat, lon, pop = float(c[4]), float(c[5]), int(c[14] or 0)
        if 1000 <= pop < 5000 and dist(lat0, lon0, lat, lon) <= radius:
            name = c[2][:20].replace("\\", "").replace('"', "")
            towns.append((pop, int(round(lat * 1e5)), int(round(lon * 1e5)), name))
    towns.sort(key=lambda t: -t[0])
    body = "\n".join(f'  {{{a},{b},{p},"{n}"}},' for p, a, b, n in towns)
    new = (f"const VecTown VEC_TOWNS[{len(towns)}] = {{   // les plus peuplees d'abord\n{body}\n}};\n"
           f"const int VEC_TOWN_N = {len(towns)};")
    txt = txt[:m.start()] + new + txt[m.end():]
    open(DATA, "w").write(txt)
    print(f"{big} villes de plus de 5 000 habitants + {len(towns) - big} petites communes "
          f"a moins de {radius:.0f} km de ({lat0}, {lon0})")


if __name__ == "__main__":
    main()
