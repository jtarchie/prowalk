#!/usr/bin/env python3
"""Lays out the published site: the landing page, the game page from web/shell.html and web/load.js, and each
build's script and module. Screenshots come from the game's own shot tool, so no picture is kept in the repository.

Both builds go in assets/ under a name made from their content. The page names the pair it wants, so a browser or a
CDN holding an old page still gets the old pair, never a new module with an old script.
"""
import base64
import hashlib
import pathlib
import re
import shutil
import subprocess
import sys

shell, loader, single, threaded, out, shot = map(pathlib.Path, sys.argv[1:7])
assets = out / "assets"
assets.mkdir(parents=True, exist_ok=True)


def publish(build, stem):
    js, wasm = (build / "index.js").read_bytes(), (build / "index.wasm").read_bytes()
    digest = hashlib.sha256(js + wasm).hexdigest()[:12]
    for old in assets.glob(stem + "-*"):
        if old.suffix in (".js", ".wasm") and len(old.stem) == len(stem) + 13:
            old.unlink()
    (assets / f"{stem}-{digest}.js").write_bytes(js)
    (assets / f"{stem}-{digest}.wasm").write_bytes(wasm)
    return digest


st, mt = publish(single, "prowalk"), publish(threaded, "prowalk-mt")
js = loader.read_text().replace("ST_HASH", st).replace("MT_HASH", mt)
web = shell.parent
# the game lives one folder down, so its relative addresses (assets/, the manifest) are read from the site's root
page = shell.read_text().replace('<meta charset="utf-8">', '<meta charset="utf-8">\n<base href="/">', 1)
(out / "prowalk").mkdir(exist_ok=True)
(out / "prowalk" / "play.html").write_text(page.replace("{{{ SCRIPT }}}", "<script>\n" + js + "</script>"))

# the name is drawn from the same grid the game's title uses: # a letter, - the trail under it
rows = re.findall(r'"([#.\-]{46})"', (web.parent / "src" / "app.c").read_text())
cells = "".join(
    f'<rect x="{x}" y="{y}" width="1" height="1" fill="{fill}"/>'
    for dx, pick in ((1, lambda c: "#2e2632"), (0, lambda c: "#faeccc" if c == "#" else "#d9ae72"))
    for y0, row in enumerate(rows)
    for x0, c in enumerate(row)
    if c != "."
    for x, y, fill in [(x0 + dx, y0 + dx, pick(c))]
)
mark = f'<svg class="mark" viewBox="0 0 47 {len(rows) + 1}" shape-rendering="crispEdges" role="img" aria-label="prowalk">{cells}</svg>'
# the host takes no font files, so the heading face rides inside the page (8 KB)
font = "data:font/woff2;base64," + base64.b64encode((web / "prowalk-pixelify.woff2").read_bytes()).decode()
landing = (web / "landing.html").read_text().replace("{{{ WORDMARK }}}", mark).replace("{{{ FONT }}}", font)
(out / "prowalk.html").write_text(landing)

for seed in (3, 7, 11, 19, 42, 2024):
    subprocess.run([shot, str(seed), "900", assets / f"prowalk-shot-{seed}.png"], check=True, stdout=subprocess.DEVNULL)
for name in ("prowalk-icon-192.png", "prowalk-icon-512.png"):
    shutil.copy(web / name, assets / name)
for name in ("prowalk-manifest.json", "prowalk-fn.js"):
    shutil.copy(web / name, out / name)
print(f"{out}: prowalk-{st}, prowalk-mt-{mt}")
