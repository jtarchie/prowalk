#!/usr/bin/env python3
"""Regenerates a creature's letter grids, one per pose and facing, from its 3D model in tools/models.

The models are Sculta-Pipe scripts, built by the pinned sculta-3d npm package (needs node). This script turns
each one through every facing and records which part covers each pixel, packed small (see pack) for the game to
unpack and shade as it does every creature. Needs numpy. Run from the repo root:
python3 tools/sprites3d.py all (or names: walker fox)
"""
import json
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

# Each creature has tools/models/<name>.json: cols and rows are its sprite canvas; below is how many canvas rows lie
# under the ground line; elev is the camera's height in degrees; letters maps a part's name (up to the first
# underscore) to the creature's region letter; detail lists parts smaller than a pixel: each takes the one pixel it
# covers most, if that many samples of it show in all. A pose is its name, the model files to join, and the variables
# to set first.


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


def pack(turns):
    """Every frame cropped to its box on the canvas, so the game file stays small (shadeTurned in art_critters.c unpacks).

    A frame is 0, x, y, width, height, then runs across its box row by row, a byte each: pixel << 4 | (length - 1),
    pixel 0 empty, else letters[pixel - 1]. Or it is 1 (a copy) or 2 (a mirror image) of an earlier frame: its index
    low byte, high byte, then x, y. Many turns are the mirror image of another, and a few repeat exactly."""
    letters = "".join(sorted({ch for pose in turns for g in pose for r in g for ch in r} - {"."}))
    if len(letters) > 15:
        sys.exit(f"{len(letters)} letters: a frame packs at most 15 and empty")
    out, seen = bytearray(), {}
    for i, g in enumerate(g for pose in turns for g in pose):
        ys = [y for y, r in enumerate(g) if r.strip(".")]
        xs = [x for r in g for x, ch in enumerate(r) if ch != "."]
        x0, y0 = (min(xs), ys[0]) if ys else (0, 0)
        w, h = (max(xs) - x0 + 1, ys[-1] - y0 + 1) if ys else (0, 0)
        block = tuple(r[x0:x0 + w] for r in g[y0:y0 + h])
        flip = tuple(r[::-1] for r in block)
        if block in seen or flip in seen:
            kind, ref = (1, seen[block]) if block in seen else (2, seen[flip])
            out += bytes([kind, ref & 255, ref >> 8, x0, y0])
            continue
        seen[block] = i
        out += bytes([0, x0, y0, w, h])
        px = [letters.index(ch) + 1 if ch != "." else 0 for ch in "".join(block)]
        j = 0
        while j < len(px):
            k = j
            while k < len(px) and px[k] == px[j] and k - j < 16:
                k += 1
            out.append(px[j] << 4 | (k - j - 1))
            j = k
    return letters, out


def emit(name, c, turns):
    n, rows, cols = len(c["poses"]), c["rows"], c["cols"]
    letters, data = pack(turns)
    out = ["// Generated by tools/sprites3d.py from the 3D model in tools/models; edit the model, never this table.",
           '#include "art_internal.h"', "", "// clang-format off",
           f"// {n} poses of {TURNS} turns on a {cols}x{rows} canvas, packed as art_internal.h's artTurns says",
           "static const unsigned char packed[] = {"]
    out += ["    " + ", ".join(f"0x{v:02x}" for v in data[i:i + 24]) + "," for i in range(0, len(data), 24)]
    names = ", ".join(f'"{p[0]}"' for p in c["poses"])
    out += ["};", f"static const char *const poses[] = {{{names}}};",
            f'const artTurns art_{name}Turns = {{poses, {n}, {rows}, {cols}, {c.get("below", 0)}, "{letters}", packed}};',
            "// clang-format on", ""]
    (ROOT / "src" / f"art_{name}.c").write_text("\n".join(out))
    print(f"wrote src/art_{name}.c", flush=True)


def write(name):
    c = json.loads((MODELS / f"{name}.json").read_text())
    emit(name, c, grids(c))


def main():
    known = sorted(p.stem for p in MODELS.glob("*.json"))
    names = known if sys.argv[1:] == ["all"] else sys.argv[1:]
    if not names or any(n not in known for n in names):
        sys.exit(f"usage: sprites3d.py all | {' '.join(known)}")
    for name in names:
        write(name)


if __name__ == "__main__":
    main()
