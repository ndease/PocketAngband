#!/usr/bin/env python3
"""Draw the Pocket's library images for PocketAngband.

  platform  Platforms/_images/angband.bin, 521x165: Angband's title
            screen (lib/screens/news.txt), the logo and the mountains,
            redrawn as line art rather than text, dark on light like
            Analogue's own platform images.
  icon      Cores/<Author.Core>/icon.bin, 36x36: two mountain peaks,
            drawn at Analogue's recommended 2x2 pixel scale.

Format: 16-bit pixels with the value in the upper 8 bits (0xFF00 on,
0x0000 off), stored rotated 90 degrees counter-clockwise, as Analogue's
"Packaging a Core" docs say for the icon. What the docs leave out was
read from other cores' files (December 2026): the words are big-endian,
rows of the rotated image are stored top to bottom, and the value is ink:
the Pocket shows 255 minus it, so 0 is the light background. (A platform
image that ships with its PNG decodes as that PNG's negative.) Everything
here is drawn in ink; the PNG previews show it as the Pocket does.

    python3 tools/mkimages.py platform NEWS_TXT OUT.bin [PREVIEW.png]
    python3 tools/mkimages.py icon OUT.bin [PREVIEW.png]
"""
import re
import struct
import sys
import zlib

PLAT_W, PLAT_H = 521, 165
ICON = 36

# Title screen rows and columns to use: the mountains and the logo.
ROW0, ROW1 = 1, 13          # 0-based lines of news.txt, end exclusive
COL0, COL1 = 7, 77          # columns, end exclusive
CELL_W, CELL_H = 7, 13      # pixels per character cell
SS = 4                      # supersampling for smooth edges

MOUNTAIN = 0x60             # ink of the mountains (mid grey)
LOGO = 0xFF                 # ink of the logo (black)
STROKE = 2.0                # logo line width, in pixels

# Logo strokes per character, as polylines in cell units (0..1; y down).
STROKES = {
    '_': [[(0, 1), (1, 1)]],
    '|': [[(.5, 0), (.5, 1)]],
    '/': [[(0, 1), (1, 0)]],
    '\\': [[(0, 0), (1, 1)]],
    '(': [[(.85, 0), (.35, .3), (.35, .7), (.85, 1)]],
    ')': [[(.15, 0), (.65, .3), (.65, .7), (.15, 1)]],
    '`': [[(.35, .05), (.6, .35)]],
    "'": [[(.5, .05), (.5, .35)]],
    ',': [[(.55, .7), (.45, 1)]],
    '.': [[(.45, .9), (.55, .9)]],
}


def parse(path):
    """Return the title screen as rows of (char, colour) cells."""
    rows = []
    for line in open(path, encoding="utf-8").read().split("\n"):
        cells, colour = [], None
        for m in re.finditer(r"\{(/|[a-z ]+)\}|([^{])", line):
            if m.group(1):
                colour = None if m.group(1) == "/" else m.group(1)
            else:
                cells.append((m.group(2), colour))
        rows.append(cells)
    return rows


def cell(rows, r, c):
    if 0 <= r < len(rows) and 0 <= c < len(rows[r]):
        return rows[r][c]
    return (" ", None)


def fill_poly(buf, w, h, pts, value, over=False):
    """Fill a simple polygon (even-odd) into a w*h buffer: the brighter
    value wins, or this one if over."""
    ys = [p[1] for p in pts]
    for y in range(max(0, int(min(ys))), min(h, int(max(ys)) + 1)):
        yc = y + .5
        xs = []
        for i in range(len(pts)):
            (x0, y0), (x1, y1) = pts[i], pts[(i + 1) % len(pts)]
            if (y0 <= yc < y1) or (y1 <= yc < y0):
                xs.append(x0 + (yc - y0) * (x1 - x0) / (y1 - y0))
        xs.sort()
        for a, b in zip(xs[0::2], xs[1::2]):
            for x in range(max(0, int(a + .5)), min(w, int(b + .5))):
                buf[y * w + x] = value if over else max(buf[y * w + x], value)


def stroke(buf, w, h, p0, p1, width, value, over=False):
    """A line of the given width, as a filled quad with square ends."""
    (x0, y0), (x1, y1) = p0, p1
    dx, dy = x1 - x0, y1 - y0
    n = (dx * dx + dy * dy) ** .5 or 1
    ux, uy = dx / n * width / 2, dy / n * width / 2
    nx, ny = -uy, ux
    fill_poly(buf, w, h, [(x0 - ux + nx, y0 - uy + ny), (x1 + ux + nx, y1 + uy + ny),
                          (x1 + ux - nx, y1 + uy - ny), (x0 - ux - nx, y0 - uy - ny)], value, over)


def downsample(buf, w, h, s):
    out = []
    for y in range(h // s):
        for x in range(w // s):
            t = 0
            for yy in range(s):
                row = (y * s + yy) * w + x * s
                t += sum(buf[row:row + s])
            out.append(t // (s * s))
    return out


def platform(news):
    rows = parse(news)
    cw, ch = CELL_W * SS, CELL_H * SS
    gw, gh = (COL1 - COL0) * cw, (ROW1 - ROW0) * ch
    w, h = PLAT_W * SS, PLAT_H * SS
    ox, oy = (w - gw) // 2, (h - gh) // 2
    buf = [0] * (w * h)
    peak = lambda r, c: cell(rows, r, c)[0] == "^"
    # Mountains: a clean triangle under every summit (a run of ^ with
    # nothing above it), widening one cell a row on each side as the ^
    # pyramids do, down to the last row, which is the range's base.
    def runs(r):
        out, c = [], COL0
        while c < COL1:
            if peak(r, c):
                a = c
                while c < COL1 and peak(r, c):
                    c += 1
                out.append((a, c))
            else:
                c += 1
        return out
    X = lambda c: ox + (c - COL0) * cw
    Y = lambda r: oy + (r - ROW0) * ch
    base = Y(ROW1)
    for r in range(ROW0, ROW1):
        for a, b in runs(r):
            if any(a2 <= b and b2 >= a for a2, b2 in runs(r - 1)):
                continue
            mid, depth = (X(a) + X(b)) / 2, ROW1 - r
            fill_poly(buf, w, h, [(mid, Y(r)), (mid + depth * cw, base),
                                  (mid - depth * cw, base)], MOUNTAIN)
    for a, b in runs(ROW1 - 1):
        fill_poly(buf, w, h, [(X(a), Y(ROW1 - 1)), (X(b), Y(ROW1 - 1)),
                              (X(b), base), (X(a), base)], MOUNTAIN)
    # The logo: red characters as strokes.
    logo = []
    for r in range(ROW0, ROW1):
        for c in range(COL0, COL1):
            ch_, colour = cell(rows, r, c)
            if colour != "red" or ch_ not in STROKES:
                continue
            x, y = X(c), Y(r)
            for line in STROKES[ch_]:
                pts = [(x + px * cw, y + py * ch) for px, py in line]
                logo += list(zip(pts, pts[1:]))
    # A clear plate behind the logo, as on the title screen, where it sits
    # in a gap between the mountains.
    xs = [x for seg in logo for x, _ in seg]
    ys = [y for seg in logo for _, y in seg]
    pad = 3 * SS
    fill_poly(buf, w, h, [(min(xs) - pad, min(ys) - pad), (max(xs) + pad, min(ys) - pad),
                          (max(xs) + pad, max(ys) + pad), (min(xs) - pad, max(ys) + pad)],
              0, True)
    for p0, p1 in logo:
        stroke(buf, w, h, p0, p1, STROKE * SS, LOGO)
    return downsample(buf, w, h, SS), PLAT_W, PLAT_H


# The icon: two peaks with 45-degree sides, the nearer one cut out of the
# other by a gap, on an 18x18 grid shown at 2x2.
def icon():
    def peak(r, c, top, mid):
        return r >= top and abs(c - mid) <= r - top + .5
    px = []
    for y in range(ICON):
        for x in range(ICON):
            r, c = y // 2, x // 2
            if r > 13:
                on = False
            elif peak(r, c, 8, 13.5):
                on = True
            elif peak(r, c, 6, 13.5):
                on = False
            else:
                on = peak(r, c, 5, 8.5)
            px.append(0xFF if on else 0)
    return px, ICON, ICON


def to_bin(px, w, h):
    """Rotate 90 degrees counter-clockwise and pack as 16-bit big-endian
    words, the ink in the upper byte."""
    out = bytearray()
    for y in range(w):              # rotated image is h wide, w tall
        sx = w - 1 - y
        for x in range(h):
            v = px[x * w + sx]
            out += struct.pack(">H", v << 8)
    return bytes(out)


def to_png(px, w, h):
    px = [255 - v for v in px]          # ink to brightness
    raw = b"".join(b"\0" + bytes(px[y * w:(y + 1) * w]) for y in range(h))
    chunk = lambda t, d: (struct.pack(">I", len(d)) + t + d +
                          struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def main():
    what = sys.argv[1]
    if what == "platform":
        px, w, h = platform(sys.argv[2])
        rest = sys.argv[3:]
    elif what == "icon":
        px, w, h = icon()
        rest = sys.argv[2:]
    else:
        sys.exit(__doc__)
    open(rest[0], "wb").write(to_bin(px, w, h))
    if len(rest) > 1:
        open(rest[1], "wb").write(to_png(px, w, h))


if __name__ == "__main__":
    main()
