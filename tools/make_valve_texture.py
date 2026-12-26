"""Generate a brighter, smoother brass texture for the valve tops."""

import math
import os
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TARGET = os.path.join(ROOT, "assets", "valve_texture.png")

W = H = 512
# Muted brass sampled from tests/more_like_This_texture.jpg (~128,110,76).
BASE = (0.52, 0.45, 0.31)

image = Image.new("RGB", (W, H))
pixels = image.load()
for y in range(H):
    v = y / (H - 1)
    band = 0.5 + 0.5 * math.sin(y * 0.055 + 0.7)
    shade = 0.95 + 0.05 * band
    gradient = 1.02 - 0.04 * v
    for x in range(W):
        sheen = 0.98 + 0.02 * math.sin((x / W) * 2 * math.pi + v * 1.5)
        factor = shade * gradient * sheen
        pixels[x, y] = tuple(min(255, int(255 * c * factor)) for c in BASE)

image.save(TARGET)
print("WROTE", TARGET)
