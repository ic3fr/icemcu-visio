"""Visage "hologramme" (style holo6) -> src/visage/holodata.c

A partir du scan 3D Lee Perry-Smith (CC-BY 3.0, assets/head/LeePerrySmith.glb) :
  - peau : surface echantillonnee finement, regroupee en cellules de 0,022
    (position + normale) -> points fins eclaires ;
  - noeuds : cellules de 0,085 -> points plus lumineux ;
  - liens : chaque noeud relie a ses 3 plus proches voisins (meme orientation).
Tete et cou seulement (sans epaules ni dessous du menton), 1,7 unite de haut.

    python scripts/make_holo.py      (necessite numpy, pygltflib)
"""
import os
import numpy as np
import pygltflib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCALE = 140


def main():
    g = pygltflib.GLTF2().load(os.path.join(ROOT, "assets", "head", "LeePerrySmith.glb"))
    blob = g.binary_blob()
    prim = g.meshes[0].primitives[0]

    def acc(i):
        a = g.accessors[i]; bv = g.bufferViews[a.bufferView]
        n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[a.type]
        dt = {5126: np.float32, 5123: np.uint16, 5125: np.uint32}[a.componentType]
        arr = np.frombuffer(blob, dtype=dt, count=a.count * n, offset=(bv.byteOffset or 0) + (a.byteOffset or 0))
        return arr.reshape(-1, n) if n > 1 else arr

    P = acc(prim.attributes.POSITION).astype(np.float64)
    Nn = acc(prim.attributes.NORMAL).astype(np.float64)
    I = acc(prim.indices).reshape(-1, 3)
    rng = np.random.default_rng(1)
    a, b, c = P[I[:, 0]], P[I[:, 1]], P[I[:, 2]]
    area = np.linalg.norm(np.cross(b - a, c - a), axis=1) / 2
    tri = np.repeat(np.arange(len(I)), np.maximum(1, (area / area.sum() * 500000).astype(int)))
    u = rng.random(len(tri)); v = rng.random(len(tri)); m = u + v > 1; u[m] = 1 - u[m]; v[m] = 1 - v[m]
    S = a[tri] + (b[tri] - a[tri]) * u[:, None] + (c[tri] - a[tri]) * v[:, None]
    NS = Nn[I[tri, 0]] * (1 - u - v)[:, None] + Nn[I[tri, 1]] * u[:, None] + Nn[I[tri, 2]] * v[:, None]
    NS /= np.linalg.norm(NS, axis=1)[:, None]
    S = (S - (S.max(0) + S.min(0)) / 2) * (2.0 / (S.max(0) - S.min(0))[1])
    keep = (S[:, 1] > -0.55) & ~((S[:, 1] < -0.1) & (np.abs(S[:, 0]) > 0.32)) & (NS[:, 1] > -0.6)
    S, NS = S[keep], NS[keep]
    S = (S - (S.max(0) + S.min(0)) / 2) * (1.7 / (S.max(0) - S.min(0))[1])

    def vox(cell):
        d = {}
        for k, p, n in zip(map(tuple, np.floor(S / cell).astype(int)), S, NS):
            if k in d: d[k][0] += p; d[k][1] += n; d[k][2] += 1
            else: d[k] = [p.copy(), n.copy(), 1]
        return (np.array([q[0] / q[2] for q in d.values()]),
                np.array([q[1] / np.linalg.norm(q[1]) for q in d.values()]))

    LEVELS = (0.034, 0.028, 0.024, 0.020)                 # densites de peau proposees dans le menu
    skins = [vox(c) for c in LEVELS]
    ND, NDN = vox(0.085)
    E = set()
    for i in range(len(ND)):
        d = np.linalg.norm(ND - ND[i], axis=1); d[i] = 9
        for j in np.argsort(d)[:3]:
            if d[j] < 0.13 and NDN[i] @ NDN[j] > 0.3: E.add((min(i, j), max(i, j)))
    E = sorted(E)

    def q8(x, s): return np.clip(np.round(x * s), -127, 127).astype(int).ravel()
    # contours (yeux et bouche) : points poses sur la peau la plus fine
    SKf = skins[-1][0]
    def onSkin(x, y):
        d = (SKf[:, 0] - x) ** 2 + (SKf[:, 1] - y) ** 2
        d[SKf[:, 2] < 0.2] = 9
        return SKf[np.argmin(d), 2] + 0.012
    CONT = []
    for ex in (-0.17, 0.17):                                    # yeux : ellipses
        for k in range(24):
            t = k / 24 * 2 * np.pi
            x, y = ex + 0.075 * np.cos(t), 0.19 + 0.028 * np.sin(t)
            CONT.append((x, y, onSkin(x, y)))
    for k in range(20):                                         # levres : contour exterieur
        t = k / 20 * 2 * np.pi
        x, y = 0.135 * np.cos(t), -0.29 + (0.035 if np.sin(t) > 0 else 0.045) * np.sin(t)
        CONT.append((x, y, onSkin(x, y)))
    CONT = np.array(CONT)

    out = ["// genere par scripts/make_holo.py - ne pas modifier",
           "// scan 3D Lee Perry-Smith (Infinite-Realities), licence CC-BY 3.0", "#include <stdint.h>", "",
           f"const float HOLO_SCALE = {SCALE}.0f;",
           f"const int HOLO_LEVELS = {len(LEVELS)}, HOLO_NODE_N = {len(ND)}, HOLO_EDGE_N = {len(E)};",
           "const int HOLO_SKIN_COUNT[] = {" + ",".join(str(len(k[0])) for k in skins) + "};",
           "const int HOLO_SKIN_OFFSET[] = {" + ",".join(str(sum(len(k[0]) for k in skins[:i])) for i in range(len(skins))) + "};",
           "const int HOLO_CONT_EYE = 24, HOLO_CONT_MOUTH = 20;   // points par oeil, par bouche"]
    SKall = np.concatenate([k[0] for k in skins]); SKNall = np.concatenate([k[1] for k in skins])
    for name, arr, typ in (("HOLO_SKIN", q8(SKall, SCALE), "int8_t"), ("HOLO_SKIN_NRM", q8(SKNall, 127), "int8_t"),
                           ("HOLO_CONT", q8(CONT, SCALE), "int8_t"),
                           ("HOLO_NODE", q8(ND, SCALE), "int8_t"), ("HOLO_NODE_NRM", q8(NDN, 127), "int8_t"),
                           ("HOLO_EDGE", np.array(E).ravel(), "uint16_t")):
        out.append(f"const {typ} {name}[{len(arr)}] = {{")
        for i in range(0, len(arr), 24):
            out.append("  " + ",".join(map(str, arr[i:i + 24])) + ",")
        out.append("};")
    with open(os.path.join(ROOT, "src", "visage", "holodata.c"), "w") as f:
        f.write("\n".join(out) + "\n")
    print("peau", [len(k[0]) for k in skins], f"noeuds {len(ND)}, liens {len(E)}")


if __name__ == "__main__":
    main()
