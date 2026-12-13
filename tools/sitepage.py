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
# the game lives one folder down, so its relative addresses (assets/, the manifest) become root ones
page = shell.read_text().replace('href="assets/', 'href="/assets/').replace('href="prowalk-manifest.json"', 'href="/prowalk-manifest.json"')
js = js.replace('"assets/', '"/assets/')
(out / "prowalk").mkdir(exist_ok=True)
(out / "prowalk" / "play.html").write_text(page.replace("{{{ SCRIPT }}}", "<script>\n" + js + "</script>"))

# the name is drawn from the same grid the game's title uses: # a letter, - the trail under it
rows = re.findall(r'"([#.\-]{46})"', (web.parent / "src" / "app.c").read_text())


def runs(want, d):
    # one path of horizontal runs per colour keeps the mark a few hundred bytes, not one rect per pixel
    out = []
    for y, row in enumerate(rows):
        for m in re.finditer(f"[{re.escape(want)}]+", row):
            out.append(f"M{m.start() + d} {y + d}h{len(m.group())}v1h-{len(m.group())}z")
    return "".join(out)


cells = (
    f'<path fill="#2e2632" d="{runs("#-", 1)}"/>'
    f'<path fill="#faeccc" d="{runs("#", 0)}"/><path fill="#d9ae72" d="{runs("-", 0)}"/>'
)
mark = f'<svg class="mark" viewBox="0 0 47 {len(rows) + 1}" shape-rendering="crispEdges" role="img" aria-label="prowalk">{cells}</svg>'
# the host takes no font files, so the heading face rides inside a stylesheet (8 KB)
font = base64.b64encode((web / "prowalk-pixelify.woff2").read_bytes()).decode()
(assets / "prowalk-pixelify.css").write_text(
    '@font-face{font-family:Pixelify;src:url(data:font/woff2;base64,' + font + ') format("woff2");'
    "font-weight:600;font-display:swap}\n"
)
(out / "prowalk.html").write_text((web / "landing.html").read_text().replace("{{{ WORDMARK }}}", mark))

for seed in (3, 7, 11, 19, 42, 2024):
    subprocess.run([shot, str(seed), "900", assets / f"prowalk-shot-{seed}.png"], check=True, stdout=subprocess.DEVNULL)
for name in ("prowalk-icon-192.png", "prowalk-icon-512.png"):
    shutil.copy(web / name, assets / name)
for name in ("prowalk-manifest.json", "prowalk-fn.js"):
    shutil.copy(web / name, out / name)
print(f"{out}: prowalk-{st}, prowalk-mt-{mt}")
