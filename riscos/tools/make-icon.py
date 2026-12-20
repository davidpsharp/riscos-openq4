#!/usr/bin/env python3
# RISC OS port, copyright David Sharp 2026.
"""Make riscos/icons/openq4-icon.png, the !openQ4 icon: the emblem from openQ4's own icon
(riscos/icons/openq4-emblem.png) as worn gunmetal with a bevel and a green glow, after Quake 4's
loading screen. Then run make-sprites.py.  Usage: make-icon.py [output.png]"""
import math, os, random, sys
from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
S = 256

def emblem_mask():
    src = Image.open(os.path.join(ROOT, "riscos", "icons", "openq4-emblem.png")).convert("RGBA")
    m = Image.new("L", (S, S), 0)
    sp, mp = src.load(), m.load()
    for y in range(S):
        for x in range(S):
            r, g, b, a = sp[x, y]
            if a > 128 and max(r, g, b) < 90:
                mp[x, y] = 255
    # Thicker (BOLD: extra pixels of stroke at 256), so the spike and horns survive at 34x34.
    bold = int(os.environ.get("BOLD", "4"))
    m = m.filter(ImageFilter.MaxFilter(5 + 2 * bold)).filter(ImageFilter.MinFilter(3))
    # Larger (SCALE: the emblem's size; the glow keeps a margin), around the emblem's centre.
    scale = float(os.environ.get("SCALE", "0.96"))
    if scale != 1:
        box = m.getbbox()
        cx, cy = (box[0] + box[2]) / 2, (box[1] + box[3]) / 2
        big = m.resize((round(S * scale), round(S * scale)), Image.LANCZOS)
        m = Image.new("L", (S, S), 0)
        m.paste(big, (round(S / 2 - cx * scale), round(S / 2 - cy * scale)))
    return m.filter(ImageFilter.GaussianBlur(0.8))

def solid(c):
    return Image.new("RGB", (S, S), c)

def metal(mask):
    out = Image.new("RGB", (S, S))
    op = out.load()
    rnd = random.Random(4)
    for y in range(S):
        f = 0.5 + 0.5 * math.cos(y / S * math.pi * 2.4 + 0.6)
        for x in range(S):
            n = rnd.randint(-10, 10)
            v = 62 + int(95 * f) + n
            op[x, y] = (v, v + 6, v + 2)
    # Scratches: short bright and dark strokes.
    d = ImageDraw.Draw(out)
    for _ in range(120):
        x, y = rnd.randint(0, S), rnd.randint(0, S)
        a = rnd.uniform(-0.6, 0.6) + (math.pi / 2 if rnd.random() < 0.5 else 0)
        L = rnd.randint(4, 14)
        c = (200, 210, 200) if rnd.random() < 0.5 else (30, 34, 32)
        d.line((x, y, x + L * math.cos(a), y + L * math.sin(a)), fill=c, width=1)
    bl = mask.filter(ImageFilter.GaussianBlur(4))
    hl = ImageChops.subtract(bl, ImageChops.offset(bl, 3, 3)).point(lambda v: min(255, v * 4))
    sh = ImageChops.subtract(bl, ImageChops.offset(bl, -3, -3)).point(lambda v: min(255, v * 4))
    out = Image.composite(solid((240, 250, 235)), out, hl)
    out = Image.composite(solid((12, 14, 12)), out, sh)
    edge = ImageChops.subtract(mask, mask.filter(ImageFilter.MinFilter(5)))
    out = Image.composite(solid((8, 10, 8)), out, edge)
    o = out.convert("RGBA")
    o.putalpha(mask)
    return o

def glow(mask):
    g = mask.filter(ImageFilter.MaxFilter(7)).filter(ImageFilter.GaussianBlur(9)).point(lambda v: min(255, int(v * 1.9)))
    layer = Image.new("RGBA", (S, S), (110, 235, 30, 0))
    layer.putalpha(g)
    return layer

def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "riscos", "icons", "openq4-icon.png")
    m = emblem_mask()
    Image.alpha_composite(glow(m), metal(m)).save(out)
    print(out)

main()
