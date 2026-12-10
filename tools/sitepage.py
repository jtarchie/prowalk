#!/usr/bin/env python3
"""Lays out the published site: the page from web/shell.html and web/load.js, and each build's script and module.

Both builds go in assets/ under a name made from their content. The page names the pair it wants, so a browser or a
CDN holding an old page still gets the old pair, never a new module with an old script.
"""
import hashlib
import pathlib
import shutil
import sys

shell, loader, single, threaded, out = map(pathlib.Path, sys.argv[1:6])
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
(out / "prowalk.html").write_text(shell.read_text().replace("{{{ SCRIPT }}}", "<script>\n" + js + "</script>"))
web = shell.parent
for name in ("prowalk-icon-192.png", "prowalk-icon-512.png"):
    shutil.copy(web / name, assets / name)
for name in ("prowalk-manifest.json", "prowalk-fn.js"):
    shutil.copy(web / name, out / name)
print(f"{out}: prowalk-{st}, prowalk-mt-{mt}")
