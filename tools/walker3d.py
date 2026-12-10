#!/usr/bin/env python3
"""Regenerates src/art_walker.c: the walker as letter grids, one per pose and facing, from a small 3D model.

The model is written in Sculta-Pipe and built by the pinned sculta-3d npm package (needs node); this script
turns it through every facing and records which part covers each pixel. The game shades the grids as it does
every creature. Needs numpy. Run from the repo root: python3 tools/walker3d.py
"""
import math
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

SCULTA = "sculta-3d@0.4.6"
OUT = Path(__file__).resolve().parent.parent / "src" / "art_walker.c"
TURNS, COLS, ROWS = 32, 16, 18  # must match art_WalkerTurns/Cols/Rows in art.h
ELEV = 8.0  # camera height in degrees: low, so the hat brim does not hide the face
SAMPLES = 4  # samples per pixel edge
DETAIL = {"e": 3}  # a part smaller than a pixel takes the one pixel it covers most, given this many samples
POSES = ["Stand", "StepA", "StepB", "Sit"]  # order of the art_Walker* enum
# ponytail: Sit is stored for all 32 turns though the game draws only 8 and 24 (about 9 KB); store two if size matters
STRIDE = 28.0

# part name (up to the first underscore) -> the creature's region letter
LETTERS = {"leg": "L", "boot": "b", "cloak": "C", "pack": "P", "scarf": "S", "head": "K", "hair": "R", "eye": "e",
           "hand": "K", "brim": "H", "crown": "H"}


def model(pose):
    """Sculta-Pipe source: units are sprite pixels, Z is up, the walker faces +X."""
    hip, leg, boot = 4.5, 3.4, 1.1
    ang = {"Stand": 0.0, "StepA": STRIDE, "StepB": -STRIDE, "Sit": 0.0}[pose]
    rad = math.radians(abs(ang))
    dz = (leg + boot) * math.cos(rad) + 1.7 * math.sin(rad) - hip  # the lowest boot corner stays on the ground
    s = ""
    if pose == "Sit":
        dz = -1.0  # seated a pixel lower, thighs level, boots hanging
        for side, y in (("l", 1.3), ("r", -1.3)):
            s += f"leg_{side} = cyl(0.95, 3.6, segs=8) | rot(0, 90, 0) | move(1.8, {y}, 2.0)\n"
            s += f"boot_{side} = box(1.5, 1.9, 1.4) | move(3.6, {y}, 0.7)\n"
    else:
        for side, y, a in (("l", 1.3, -ang), ("r", -1.3, ang)):
            s += (f"leg_{side} = cyl(0.95, {leg}, segs=8) | move(0, 0, {-leg / 2}) | rot(0, {a}, 0)"
                  f" | move(0, {y}, {hip + dz})\n")
            s += (f"boot_{side} = box(2.6, 1.9, 1.2) | move(0.4, 0, {-leg - 0.5}) | rot(0, {a}, 0)"
                  f" | move(0, {y}, {hip + dz})\n")
    up = f" | move(0, 0, {dz})\n"
    swing = ang / STRIDE * 1.2  # hands swing against the legs
    s += "cloak = revolve([(0, 3.2), (3.2, 3.2), (4.7, 4.6), (4.6, 6.5), (3.6, 8.6), (2.6, 9.6), (0, 9.6)], segs=16)" + up
    s += "pack = box(2.6, 5, 4.6) | move(-4.6, 0, 6.6)" + up
    s += "scarf = cyl(3.1, 1.2, segs=16) | move(0, 0, 9.9)" + up
    s += "head = sphere(2.2, segs=16) | move(0.5, 0, 11.7)" + up
    s += "_front = box(5, 6, 6) | move(2.3, 0, 0)\n"
    s += "hair = sphere(2.4, segs=16) | cut(_front) | move(0.5, 0, 11.8)" + up
    s += "eye_l = box(0.5, 0.7, 0.8) | move(2.15, 1.4, 11.86)" + up
    s += "eye_r = box(0.5, 0.7, 0.8) | move(2.15, -1.4, 11.86)" + up
    s += f"hand_l = sphere(0.8, segs=8) | move({0.6 + swing}, 4.5, 5.4)" + up
    s += f"hand_r = sphere(0.8, segs=8) | move({0.6 - swing}, -4.5, 5.4)" + up
    s += "brim = cyl(7, 0.7, segs=20) | move(0, 0, 13.7)" + up
    s += "crown = cone(4, 2.2, 3, segs=16) | move(0, 0, 15.5)" + up
    return s


def build(src, tmp, name):
    """Runs Sculta and returns (vertices, triangles, part name per triangle)."""
    script, obj = tmp / f"{name}.sculta", tmp / f"{name}.obj"
    script.write_text(src)
    r = subprocess.run(["npx", "-y", SCULTA, "eval", "--scene", "--out", str(obj), str(script)], capture_output=True,
                       text=True, check=False)
    if r.returncode != 0 or not obj.exists():
        sys.exit(f"sculta failed on {name}:\n{r.stdout}{r.stderr}")
    verts, tris, parts, cur = [], [], [], None
    for line in obj.read_text().splitlines():
        t = line.split()
        if not t:
            continue
        if t[0] == "o":
            cur = t[1]
        elif t[0] == "v":
            verts.append([float(v) for v in t[1:4]])
        elif t[0] == "f":
            idx = [int(v.split("/")[0]) - 1 for v in t[1:]]
            for i in range(1, len(idx) - 1):  # the many-sided faces Sculta writes are convex, so a fan is exact
                tris.append([idx[0], idx[i], idx[i + 1]])
                parts.append(cur)
    return np.array(verts), np.array(tris), parts


def grid(verts, tris, parts, az):
    """One facing as rows of letters: seen straight on with no perspective, the nearest part wins each sample."""
    a, e, n = math.radians(az), math.radians(ELEV), SAMPLES
    x = verts[:, 0] * math.cos(a) - verts[:, 1] * math.sin(a)
    y = verts[:, 0] * math.sin(a) + verts[:, 1] * math.cos(a)
    z = verts[:, 2]
    px = (COLS / 2 + x) * n
    py = (ROWS - (y * math.sin(e) + z * math.cos(e))) * n
    depth = y * math.cos(e) - z * math.sin(e)
    zbuf = np.full((ROWS * n, COLS * n), np.inf)
    owner = np.full((ROWS * n, COLS * n), -1, dtype=int)
    for ti, (i0, i1, i2) in enumerate(tris):
        x0, x1 = int(max(0, math.floor(min(px[i0], px[i1], px[i2])))), int(min(COLS * n - 1, math.ceil(max(px[i0], px[i1], px[i2]))))
        y0, y1 = int(max(0, math.floor(min(py[i0], py[i1], py[i2])))), int(min(ROWS * n - 1, math.ceil(max(py[i0], py[i1], py[i2]))))
        den = (py[i1] - py[i2]) * (px[i0] - px[i2]) + (px[i2] - px[i1]) * (py[i0] - py[i2])
        if x0 > x1 or y0 > y1 or abs(den) < 1e-12:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        w0 = ((py[i1] - py[i2]) * (gx - px[i2]) + (px[i2] - px[i1]) * (gy - py[i2])) / den
        w1 = ((py[i2] - py[i0]) * (gx - px[i2]) + (px[i0] - px[i2]) * (gy - py[i2])) / den
        w2 = 1 - w0 - w1
        d = w0 * depth[i0] + w1 * depth[i1] + w2 * depth[i2]
        zs = zbuf[y0:y1 + 1, x0:x1 + 1]
        hit = (w0 >= 0) & (w1 >= 0) & (w2 >= 0) & (d < zs)
        zs[hit] = d[hit]
        owner[y0:y1 + 1, x0:x1 + 1][hit] = ti
    letter = [LETTERS[p.split("_")[0]] for p in parts]
    rows, most = [], {}
    for r in range(ROWS):
        row = []
        for c in range(COLS):
            cell = [i for i in owner[r * n:(r + 1) * n, c * n:(c + 1) * n].ravel() if i >= 0]
            big = [letter[i] for i in cell if letter[i] not in DETAIL]
            for p in {parts[i] for i in cell if letter[i] in DETAIL}:
                count = sum(parts[i] == p for i in cell)
                if count >= DETAIL[LETTERS[p.split("_")[0]]] and count > most.get(p, (0,))[0]:
                    most[p] = (count, r, c)
            if len(cell) < n * n / 2 or not big:
                row.append(".")
            else:
                row.append(max(sorted(set(big)), key=big.count))
        rows.append(row)
    for p, (_, r, c) in most.items():
        rows[r][c] = LETTERS[p.split("_")[0]]
    return ["".join(row) for row in rows]


def main():
    out = ["// Generated by tools/walker3d.py from a 3D model; edit the model there, never these grids.",
           '#include "art_internal.h"', "", "// clang-format off",
           "const char art_walkerGrids[art_WalkerPoses][art_WalkerTurns][art_WalkerRows][art_WalkerCols + 1] = {"]
    with tempfile.TemporaryDirectory() as tmp:
        for pose in POSES:
            verts, tris, parts = build(model(pose), Path(tmp), pose)
            out.append(f"    {{ // art_Walker{pose}")
            for t in range(TURNS):
                rows = grid(verts, tris, parts, t * 360.0 / TURNS - 90)  # turn 0 faces the camera, then clockwise
                out.append("        {" + ", ".join(f'"{r}"' for r in rows) + "},")
            out.append("    },")
    out += ["};", "// clang-format on", ""]
    OUT.write_text("\n".join(out))
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
