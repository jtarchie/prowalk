#!/usr/bin/env python3
"""Writes the image-only host's page: web/shell.html with web/pack.js as its script, asking for the PNG by hash."""
import hashlib
import sys

shell, loader, png, out = sys.argv[1:5]
version = hashlib.sha256(open(png, "rb").read()).hexdigest()[:12]
script = "<script>\n" + open(loader).read().replace("PACK_VERSION", version) + "</script>"
open(out, "w").write(open(shell).read().replace("{{{ SCRIPT }}}", script))
print(f"{out}: loads {png} as v={version}")
