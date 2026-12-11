#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""
Draw Quish's icons: a QR finder eye whose tail is a fish hook, so the mark
is a Q, a QR code and a phish at once. Gold on a black tile with a gold rim,
the same family as the P4wnP1 panel's icon that sits beside it.

    python3 tools/make_icons.py

Writes assets/images/store-icon.png (256, the store listing) and
quish.png / quish_100.png / quish_80.png (the APPLaunch launcher).
Drawn at 1024 and reduced, so the edges are anti-aliased at every size.
"""
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "assets" / "images"

S = 1024
GOLD_TOP = (246, 218, 134)  # the light catching the top edge
GOLD_MID = (217, 176, 74)
GOLD_LOW = (160, 116, 30)  # brass in shadow
TILE_IN = (30, 26, 19)  # a warm black, lit from the centre
TILE_OUT = (4, 4, 4)


def vertical_gold(size: int) -> Image.Image:
    g = Image.new("RGB", (1, size))
    for y in range(size):
        t = y / (size - 1)
        if t < 0.45:
            a, b, u = GOLD_TOP, GOLD_MID, t / 0.45
        else:
            a, b, u = GOLD_MID, GOLD_LOW, (t - 0.45) / 0.55
        g.putpixel((0, y), tuple(round(a[i] + (b[i] - a[i]) * u) for i in range(3)))
    return g.resize((size, size))


def radial_tile() -> Image.Image:
    small = 256
    im = Image.new("RGB", (small, small))
    c = (small - 1) / 2
    for y in range(small):
        for x in range(small):
            r = min(1.0, (((x - c) ** 2 + (y - c * 0.85) ** 2) ** 0.5) / (small * 0.62))
            im.putpixel((x, y), tuple(round(TILE_IN[i] + (TILE_OUT[i] - TILE_IN[i]) * r) for i in range(3)))
    return im.resize((S, S), Image.BICUBIC)


def glyph_mask() -> Image.Image:
    """The mark in white on black: finder eye, then the hook."""
    import math

    m = Image.new("L", (S, S), 0)
    d = ImageDraw.Draw(m)
    # Finder eye: 7 modules, 1-module ring, 1-module gap, 3-module pupil.
    mod = 56
    ox, oy = 246, 196
    side = 7 * mod
    d.rounded_rectangle([ox, oy, ox + side, oy + side], radius=40, fill=255)
    d.rounded_rectangle([ox + mod, oy + mod, ox + side - mod, oy + side - mod], radius=14, fill=0)
    d.rounded_rectangle([ox + 2 * mod, oy + 2 * mod, ox + 5 * mod, oy + 5 * mod], radius=12, fill=255)

    # The hook, stamped as round dabs along one path so every joint is smooth:
    # a shank leaving the ring's corner like a Q's tail, a bend that turns it
    # down, back and up, and a short point.
    w = 58
    pts = []
    x0, y0 = ox + side - 44, oy + side - 44
    x1, y1 = x0 + 132, y0 + 132
    for i in range(41):
        u = i / 40
        pts.append((x0 + (x1 - x0) * u, y0 + (y1 - y0) * u))
    r = 80
    cx, cy = x1 - r * math.sqrt(0.5), y1 + r * math.sqrt(0.5)
    for i in range(1, 91):
        a = math.radians(-45 + 225 * i / 90)
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    ex, ey = pts[-1]
    rise = 58
    for i in range(1, 21):
        pts.append((ex, ey - rise * i / 20))
    for x, y in pts:
        d.ellipse([x - w / 2, y - w / 2, x + w / 2, y + w / 2], fill=255)
    # the point: a sharp tip on the end of the rise
    ty = ey - rise
    d.polygon([(ex - w / 2, ty), (ex + w / 2, ty), (ex - w * 0.12, ty - w * 1.05)], fill=255)
    # the barb, on the inside of the point, raked back toward the bend
    d.polygon([(ex + w / 2 - 4, ty - 6), (ex + w / 2 + w * 0.78, ty + w * 0.95), (ex + w / 2 - 4, ty + w * 0.75)], fill=255)
    return m


def draw(size: int) -> Image.Image:
    radius = 210
    tile_mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(tile_mask).rounded_rectangle([0, 0, S - 1, S - 1], radius=radius, fill=255)

    gold = vertical_gold(S)
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    im.paste(gold, (0, 0), tile_mask)  # the rim is what is left of this
    inner = Image.new("L", (S, S), 0)
    rim = 22
    ImageDraw.Draw(inner).rounded_rectangle([rim, rim, S - 1 - rim, S - 1 - rim], radius=radius - rim, fill=255)
    im.paste(radial_tile(), (0, 0), inner)

    g = glyph_mask()
    # a soft shadow under the mark so it sits on the tile rather than in it
    shadow = g.filter(ImageFilter.GaussianBlur(18)).point(lambda v: v * 0.55)
    shadow = ImageChops.offset(shadow, 0, 14)
    im.paste((0, 0, 0), (0, 0), ImageChops.multiply(shadow, inner))
    im.paste(gold, (0, 0), g)
    return im.resize((size, size), Image.LANCZOS)


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    draw(256).save(OUT / "store-icon.png")
    for name, size in (("quish.png", 100), ("quish_100.png", 100), ("quish_80.png", 80)):
        draw(size).save(OUT / name)
    print("icons written to", OUT)


if __name__ == "__main__":
    main()
