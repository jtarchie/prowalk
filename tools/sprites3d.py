#!/usr/bin/env python3
"""Regenerates a creature's letter grids, one per pose and facing, from its 3D model in tools/models.

The models are Sculta-Pipe scripts, built by the pinned sculta-3d npm package (needs node). This script turns
each one through every facing and records which part covers each pixel; the game shades the grids as it does
every creature. Needs numpy. Run from the repo root: python3 tools/sprites3d.py walker
"""
import math
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

SCULTA = "sculta-3d@0.4.6"
ROOT = Path(__file__).resolve().parent.parent
MODELS = ROOT / "tools" / "models"
TURNS = 32  # must match art_Turns in art.h
SAMPLES = 4  # samples per pixel edge

# One entry per creature. cols and rows are the sprite canvas and must match the sizes in art.h. elev is the
# camera's height in degrees. letters maps a part's name (up to the first underscore) to the creature's region
# letter. detail lists parts smaller than a pixel: each takes the one pixel it covers most, if that many samples of it show in all.
# below is how many canvas rows lie under the ground line (default 0), for creatures seen from higher up.
# A pose is its enum name, the model files to join, and the variables to set first.
CREATURES = {
    "walker": {
        "out": "src/art_walker.c",
        "array": "art_walkerGrids[art_WalkerPoses][art_Turns][art_WalkerRows][art_WalkerCols + 1]",
        "enum": "art_Walker",
        "cols": 16,
        "rows": 18,
        "elev": 8.0,  # low, so the hat brim does not hide the face
        "letters": {"leg": "L", "boot": "b", "cloak": "C", "pack": "P", "scarf": "S", "head": "K", "hair": "R",
                    "eye": "e", "hand": "K", "brim": "H", "crown": "H"},
        "detail": {"e": 5},
        # ponytail: Sit is stored for all 32 turns though the game draws only 8 and 24 (about 9 KB); store two if size matters
        "poses": [
            ("Stand", ["walker_legs", "walker_body"], {"ang": 0}),
            ("StepA", ["walker_legs", "walker_body"], {"ang": 28}),
            ("StepB", ["walker_legs", "walker_body"], {"ang": -28}),
            ("Sit", ["walker_legs_sit", "walker_body"], {}),
        ],
    },
    "fox": {
        "out": "src/art_fox.c",
        "array": "art_foxGrids[art_FoxPoses][art_Turns][art_FoxRows][art_FoxCols + 1]",
        "enum": "art_Fox",
        "cols": 32,
        "rows": 22,
        "below": 4,
        "elev": 25.0,  # higher than the walker: head-on, a long body would hide behind its own head
        "letters": {"leg": "s", "body": "F", "chest": "C", "head": "F", "cheek": "C", "snout": "C", "nose": "n",
                    "eye": "e", "ear": "F", "eartip": "s", "tail": "T", "tip": "C"},
        "detail": {"e": 4, "n": 3},
        "poses": [("Stand", ["fox"], {"ang": 0}), ("StepA", ["fox"], {"ang": 22}), ("StepB", ["fox"], {"ang": -22})],
    },
}


def source(files, variables):
    """A pose's Sculta-Pipe source: its variables, then its model files in order."""
    lines = [f"{k} = {v}" for k, v in variables.items()]
    return "\n".join(lines + [(MODELS / f"{f}.sculta").read_text() for f in files]) + "\n"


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


def grid(spec, verts, tris, parts, az):
    """One facing as rows of letters: seen straight on with no perspective, the nearest part wins each sample."""
    a, e, n = math.radians(az), math.radians(spec["elev"]), SAMPLES
    COLS, ROWS, LETTERS, DETAIL = spec["cols"], spec["rows"], spec["letters"], spec["detail"]
    x = verts[:, 0] * math.cos(a) - verts[:, 1] * math.sin(a)
    y = verts[:, 0] * math.sin(a) + verts[:, 1] * math.cos(a)
    z = verts[:, 2]
    px = (COLS / 2 + x) * n
    py = (ROWS - spec.get("below", 0) - (y * math.sin(e) + z * math.cos(e))) * n
    depth = y * math.cos(e) - z * math.sin(e)
    # feet nearer the camera sit a little under the ground line, so the bottom edge gets a pixel of slack
    if px.min() < 0 or px.max() > COLS * n or py.min() < 0 or py.max() > (ROWS + 1) * n:
        sys.exit(f"model leaves the {COLS}x{ROWS} canvas at {az:g} degrees: widen it or shrink the model")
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
    seen = {p: int(np.isin(owner, [i for i, q in enumerate(parts) if q == p]).sum()) for p in set(parts)}
    for r in range(ROWS):
        row = []
        for c in range(COLS):
            cell = [i for i in owner[r * n:(r + 1) * n, c * n:(c + 1) * n].ravel() if i >= 0]
            big = [letter[i] for i in cell if letter[i] not in DETAIL]
            for p in {parts[i] for i in cell if letter[i] in DETAIL}:
                count = sum(parts[i] == p for i in cell)
                if seen[p] >= DETAIL[LETTERS[p.split("_")[0]]] and count > most.get(p, (0,))[0]:
                    most[p] = (count, r, c)
            if len(cell) < n * n / 2 or not big:
                row.append(".")
            else:
                row.append(max(sorted(set(big)), key=big.count))
        rows.append(row)
    for p, (_, r, c) in most.items():
        rows[r][c] = LETTERS[p.split("_")[0]]
    return ["".join(row) for row in rows]


def grids(c):
    """Every pose of a creature as [pose][turn][row]; turn 0 faces the camera, then clockwise on screen."""
    out = []
    with tempfile.TemporaryDirectory() as tmp:
        for name, files, variables in c["poses"]:
            verts, tris, parts = build(source(files, variables), Path(tmp), name)
            out.append([grid(c, verts, tris, parts, t * 360.0 / TURNS - 90) for t in range(TURNS)])
    return out


def main():
    if len(sys.argv) != 2 or sys.argv[1] not in CREATURES:
        sys.exit(f"usage: sprites3d.py {'|'.join(CREATURES)}")
    c = CREATURES[sys.argv[1]]
    out = ["// Generated by tools/sprites3d.py from the 3D model in tools/models; edit the model, never these grids.",
           '#include "art_internal.h"', "", "// clang-format off", f"const char {c['array']} = {{"]
    for (name, _, _), turns in zip(c["poses"], grids(c)):
        out.append(f"    {{ // {c['enum']}{name}")
        out += ["        {" + ", ".join(f'"{r}"' for r in rows) + "}," for rows in turns]
        out.append("    },")
    out += ["};", "// clang-format on", ""]
    (ROOT / c["out"]).write_text("\n".join(out))
    print(f"wrote {c['out']}")


if __name__ == "__main__":
    main()
