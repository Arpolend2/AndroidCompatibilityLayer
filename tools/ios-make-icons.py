#!/usr/bin/env python3
"""Draws Megler's icons and launch images for iOS into a folder.

    python3 tools/ios-make-icons.py OUT_DIR

Megler's mark, as on Windows 10 Mobile (app/Megler/Assets/
make-assets.ps1): a white M of round strokes with a green dot under its
middle, on black. Drawn four times larger and scaled down, for smooth edges.
"""
import os
import sys

from PIL import Image, ImageDraw

STROKE = [(0.14, 0.80), (0.14, 0.20), (0.50, 0.60), (0.86, 0.20), (0.86, 0.80)]
WIDTH = 0.15
DOT = (0.50, 0.86, 0.075)
GREEN = (0x3D, 0xDC, 0x84)


def draw(width, height, fraction):
    k = 4
    w, h = width * k, height * k
    img = Image.new('RGB', (w, h), (0, 0, 0))
    g = ImageDraw.Draw(img)
    side = min(w, h) * fraction
    x0, y0 = (w - side) / 2, (h - side) / 2
    pts = [(x0 + x * side, y0 + y * side) for x, y in STROKE]
    r = WIDTH * side / 2
    g.line(pts, fill=(255, 255, 255), width=int(WIDTH * side))
    for p in pts:
        g.ellipse((p[0] - r, p[1] - r, p[0] + r, p[1] + r), fill=(255, 255, 255))
    dr = DOT[2] * side
    cx, cy = x0 + DOT[0] * side, y0 + DOT[1] * side
    g.ellipse((cx - dr, cy - dr, cx + dr, cy + dr), fill=GREEN)
    return img.resize((width, height), Image.LANCZOS)


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    icons = {'Icon.png': 57, 'Icon@2x.png': 114, 'Icon-72.png': 72, 'Icon-72@2x.png': 144, 'Icon-60@2x.png': 120,
             'Icon-76.png': 76, 'Icon-76@2x.png': 152}
    for name, side in icons.items():
        draw(side, side, 0.70).save(os.path.join(out, name))
    launch = {'Default.png': (320, 480), 'Default@2x.png': (640, 960), 'Default-568h@2x.png': (640, 1136),
              'Default-Portrait~ipad.png': (768, 1024), 'Default-Landscape~ipad.png': (1024, 768),
              'Default-Portrait@2x~ipad.png': (1536, 2048), 'Default-Landscape@2x~ipad.png': (2048, 1536)}
    for name, (w, h) in launch.items():
        draw(w, h, 0.30).save(os.path.join(out, name))


if __name__ == '__main__':
    main()
