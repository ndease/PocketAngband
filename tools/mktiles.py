#!/usr/bin/env python3
"""Prepare Angband's tilesets for the Pocket: lib/tiles as the game data
archive's tiles/ directory, with each tile sheet converted from PNG to a
raw RGB565 image the frontend can use without decoding anything.

    mktiles.py ANGBAND_LIB OUT_DIR

Only the tilesets in KEEP are included (see LICENSE and docs/DESIGN.md:
Adam Bolt's may be used for any purpose; the original 8x8 set falls under
Angband's terms). Their entries in lib/tiles/list.txt are copied as they
are, and so are their .prf files; each N.png becomes N.pkt:

    b"PKTL"  u16 width  u16 height  u32 reserved
    width * height little-endian RGB565 pixels, row by row

A pixel that is (mostly) transparent in the PNG is stored as TRANSPARENT;
an opaque pixel that happens to have that value is nudged to black.
"""
import os
import shutil
import struct
import sys
import zlib

KEEP = {"old", "adam-bolt"}
TRANSPARENT = 0x0020      # a near-black no tile uses: green's lowest bit


def read_png(path):
    """Decode an 8-bit RGBA, RGB or palette PNG to (w, h, [(r,g,b,a)...])."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        sys.exit(f"mktiles: {path} is not a PNG")
    pos, idat, plte, trns = 8, bytearray(), None, None
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        pos += 12 + n
        if kind == b"IHDR":
            w, h, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", body)
        elif kind == b"PLTE":
            plte = body
        elif kind == b"tRNS":
            trns = body
        elif kind == b"IDAT":
            idat += body
        elif kind == b"IEND":
            break
    if depth != 8 or interlace or ctype not in (2, 3, 6):
        sys.exit(f"mktiles: {path}: unsupported PNG (depth {depth}, type {ctype})")
    bpp = {2: 3, 3: 1, 6: 4}[ctype]
    raw = zlib.decompress(bytes(idat))
    stride = w * bpp
    prev = bytearray(stride)
    pixels = []
    off = 0
    for _ in range(h):
        ftype = raw[off]
        line = bytearray(raw[off + 1:off + 1 + stride])
        off += 1 + stride
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if ftype == 1:
                line[i] = (line[i] + a) & 0xFF
            elif ftype == 2:
                line[i] = (line[i] + b) & 0xFF
            elif ftype == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 0xFF
            elif ftype == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 0xFF
        prev = line
        for x in range(w):
            if ctype == 6:
                pixels.append(tuple(line[x * 4:x * 4 + 4]))
            elif ctype == 2:
                pixels.append(tuple(line[x * 3:x * 3 + 3]) + (255,))
            else:
                k = line[x]
                alpha = trns[k] if trns and k < len(trns) else 255
                pixels.append(tuple(plte[k * 3:k * 3 + 3]) + (alpha,))
    return w, h, pixels


def to_pkt(w, h, pixels):
    out = bytearray(struct.pack("<4sHHI", b"PKTL", w, h, 0))
    for r, g, b, a in pixels:
        if a < 128:
            v = TRANSPARENT
        else:
            v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
            if v == TRANSPARENT:
                v = 0
        out += struct.pack("<H", v)
    return bytes(out)


def main():
    lib, out = sys.argv[1], sys.argv[2]
    src = os.path.join(lib, "tiles")
    os.makedirs(out, exist_ok=True)

    # list.txt: keep the header comments and the KEEP modes' blocks.
    blocks, cur = [], []
    for line in open(os.path.join(src, "list.txt")):
        if line.startswith("name:"):
            blocks.append(cur)
            cur = []
        cur.append(line)
    blocks.append(cur)
    kept = [blocks[0]] + [b for b in blocks[1:]
                          if any(l.strip() in ("directory:" + d for d in KEEP) for l in b)]
    with open(os.path.join(out, "list.txt"), "w") as f:
        f.writelines(l for b in kept for l in b)

    for d in sorted(KEEP):
        os.makedirs(os.path.join(out, d), exist_ok=True)
        for name in sorted(os.listdir(os.path.join(src, d))):
            path = os.path.join(src, d, name)
            if name.endswith(".prf"):
                shutil.copyfile(path, os.path.join(out, d, name))
            elif name.endswith(".png"):
                w, h, px = read_png(path)
                with open(os.path.join(out, d, name[:-4] + ".pkt"), "wb") as f:
                    f.write(to_pkt(w, h, px))


if __name__ == "__main__":
    main()
