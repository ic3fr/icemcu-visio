"""Carte vectorielle du firmware AVIONS -> src/avions/vecdata.c

Sources libres (a telecharger dans un dossier, passe en argument) :
  Natural Earth 1:10m (domaine public), github.com/nvkelso/natural-earth-vector :
    ne_10m_coastline.geojson, ne_10m_admin_0_boundary_lines_land.geojson,
    ne_10m_rivers_lake_centerlines.geojson, ne_10m_roads.geojson
  GeoNames (CC-BY 4.0), download.geonames.org/export/dump/cities5000.zip :
    cities5000.txt  (villes de plus de 5 000 habitants, noms sans accents)

Zone : France et alentours. Deux niveaux de detail par trace : fin (zooms
proches) et grossier (zooms larges), simplifies par Douglas-Peucker.

    python3 scripts/make_vecmap.py <dossier_des_donnees>
"""
import json
import os
import sys

LAT0, LAT1, LON0, LON1 = 41.0, 52.0, -6.0, 10.0
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KINDS = {"coast": 0, "border": 1, "river": 2, "road": 3}
TOL_FINE, TOL_COARSE = 0.004, 0.03          # degres


def inside(p, m=0.3):
    return LAT0 - m <= p[1] <= LAT1 + m and LON0 - m <= p[0] <= LON1 + m


def dp(pts, tol):
    if len(pts) < 3:
        return pts
    keep = [False] * len(pts)
    keep[0] = keep[-1] = True
    stack = [(0, len(pts) - 1)]
    while stack:
        a, b = stack.pop()
        ax, ay = pts[a]
        bx, by = pts[b]
        dx, dy = bx - ax, by - ay
        L = (dx * dx + dy * dy) ** 0.5 or 1e-12
        best, bi = -1, -1
        for i in range(a + 1, b):
            px, py = pts[i]
            d = abs(dy * (px - ax) - dx * (py - ay)) / L
            if d > best:
                best, bi = d, i
        if best > tol:
            keep[bi] = True
            stack += [(a, bi), (bi, b)]
    return [p for p, k in zip(pts, keep) if k]


def lines_of(geom):
    if geom is None:
        return []
    if geom["type"] == "LineString":
        return [geom["coordinates"]]
    if geom["type"] == "MultiLineString":
        return geom["coordinates"]
    return []


def clip(line):
    """decoupe une ligne en morceaux restant dans la zone"""
    out, cur = [], []
    for p in line:
        if inside(p):
            cur.append((p[0], p[1]))
        elif cur:
            out.append(cur)
            cur = []
    if cur:
        out.append(cur)
    return [c for c in out if len(c) >= 2]


def load(path, kind, keep=lambda pr: True):
    res = []
    for f in json.load(open(path))["features"]:
        if not keep(f["properties"]):
            continue
        for ln in lines_of(f["geometry"]):
            for c in clip(ln):
                res.append((kind, c))
    return res


def main(src):
    feats = []
    feats += load(os.path.join(src, "ne_10m_coastline.geojson"), KINDS["coast"])
    feats += load(os.path.join(src, "ne_10m_admin_0_boundary_lines_land.geojson"), KINDS["border"])
    feats += load(os.path.join(src, "ne_10m_rivers_lake_centerlines.geojson"), KINDS["river"],
                  lambda p: (p.get("scalerank") or 99) <= 9)
    feats += load(os.path.join(src, "ne_10m_roads.geojson"), KINDS["road"],
                  lambda p: p.get("type") in ("Major Highway", "Beltway") and p.get("featurecla") == "Road")

    pts, lines = [], []                  # lines : (kind, lod, start, n, bbox)
    for kind, c in feats:
        for lod, tol in ((0, TOL_FINE), (1, TOL_COARSE)):
            s = dp(c, tol)
            if len(s) < 2:
                continue
            lons = [p[0] for p in s]
            lats = [p[1] for p in s]
            lines.append((kind, lod, len(pts), len(s), min(lats), max(lats), min(lons), max(lons)))
            pts += s

    towns = []
    for row in open(os.path.join(src, "cities5000.txt"), encoding="utf-8"):
        c = row.rstrip("\n").split("\t")
        lat, lon, pop = float(c[4]), float(c[5]), int(c[14] or 0)
        if LAT0 <= lat <= LAT1 and LON0 <= lon <= LON1 and pop >= 5000:
            name = c[2][:20].replace("\\", "").replace('"', "")
            towns.append((pop, lat, lon, name))
    towns.sort(reverse=True)

    e = lambda v: int(round(v * 1e5))
    o = ["// genere par scripts/make_vecmap.py - ne pas modifier",
         "// Natural Earth (domaine public) et GeoNames (CC-BY 4.0)",
         '#include "vecmap.h"', ""]
    o.append(f"const int32_t VEC_PTS[{len(pts) * 2}] = {{  // lat, lon x 1e5")
    for i in range(0, len(pts), 8):
        o.append("  " + ",".join(f"{e(p[1])},{e(p[0])}" for p in pts[i:i + 8]) + ",")
    o.append("};")
    o.append(f"const VecLine VEC_LINES[{len(lines)}] = {{")
    for k, lod, s, n, la0, la1, lo0, lo1 in lines:
        o.append(f"  {{{k},{lod},{n},{s},{e(la0)},{e(la1)},{e(lo0)},{e(lo1)}}},")
    o.append("};")
    o.append(f"const int VEC_LINE_N = {len(lines)};")
    o.append(f"const VecTown VEC_TOWNS[{len(towns)}] = {{   // les plus peuplees d'abord")
    for pop, lat, lon, name in towns:
        o.append(f'  {{{e(lat)},{e(lon)},{pop},"{name}"}},')
    o.append("};")
    o.append(f"const int VEC_TOWN_N = {len(towns)};")
    with open(os.path.join(ROOT, "src", "avions", "vecdata.c"), "w") as f:
        f.write("\n".join(o) + "\n")
    print(f"{len(lines)} traces, {len(pts)} points, {len(towns)} villes")


if __name__ == "__main__":
    main(sys.argv[1])
