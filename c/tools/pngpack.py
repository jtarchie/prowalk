#!/usr/bin/env python3
"""Packs files into one lossless greyscale PNG, for hosts that only accept images (web/pack.html unpacks it)."""
import struct
import sys
import zlib

out, files = sys.argv[1], sys.argv[2:]
blobs = [open(f, "rb").read() for f in files]
data = struct.pack("<I", len(blobs)) + b"".join(struct.pack("<I", len(b)) for b in blobs) + b"".join(blobs)
w = 2048
h = -(-len(data) // w)
data += bytes(w * h - len(data))
raw = b"".join(b"\0" + data[y * w:(y + 1) * w] for y in range(h))


def chunk(kind, body):
    return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))


png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0))
png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
open(out, "wb").write(png)
print(f"{out}: {len(png)} bytes, {w}x{h}")
