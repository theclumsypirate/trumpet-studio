"""Generate a clean, glossy brass texture (no random grain) with Pillow."""

import math
import os
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TARGET = os.path.join(ROOT, "assets", "brass_texture.png")

W = H = 512
BASE = (0.90, 0.70, 0.30)

image = Image.new("RGB", (W, H))
pixels = image.load()
for y in range(H):
    v = y / (H - 1)
    # Very soft brushed bands; no per-pixel noise, so the surface stays clean.
    band = 0.5 + 0.5 * math.sin(y * 0.11) + 0.25 * math.sin(y * 0.031 + 1.1)
    shade = 0.90 + 0.10 * band
    gradient = 1.04 - 0.08 * v
    for x in range(W):
        sheen = 0.97 + 0.03 * math.sin((x / W) * 2 * math.pi + v * 2.5)
        factor = shade * gradient * sheen
        pixels[x, y] = tuple(min(255, int(255 * c * factor)) for c in BASE)

image.save(TARGET)
print("WROTE", TARGET)
