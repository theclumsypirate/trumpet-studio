"""Build clean brass PBR maps from the downloaded metal and brass texture sets."""

import os
from PIL import Image, ImageEnhance, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "assets", "src")
OUT = os.path.join(ROOT, "assets")


def build_albedo():
    source = Image.open(os.path.join(SRC, "metal_0065_color_1k.jpg")).convert("RGB")
    soft = source.filter(ImageFilter.GaussianBlur(2.5))
    image = Image.blend(source, soft, 0.65)
    image = ImageEnhance.Brightness(image).enhance(1.06)
    image = ImageEnhance.Contrast(image).enhance(0.90)
    image = ImageEnhance.Color(image).enhance(1.08)
    image.save(os.path.join(OUT, "brass_texture.png"))


def build_valve_albedo():
    source = Image.open(os.path.join(SRC, "dull-brass_albedo.png")).convert("RGB")
    source = source.resize((512, 512), Image.Resampling.LANCZOS)
    soft = source.filter(ImageFilter.GaussianBlur(2.0))
    image = Image.blend(source, soft, 0.55)
    image = ImageEnhance.Brightness(image).enhance(1.12)
    image.save(os.path.join(OUT, "valve_texture.png"))


def build_normal():
    source = Image.open(os.path.join(SRC, "metal_0065_normal_opengl_1k.png")).convert("RGB")
    source = source.resize((512, 512), Image.Resampling.LANCZOS)
    flat = Image.new("RGB", source.size, (128, 128, 255))
    Image.blend(source, flat, 0.72).save(os.path.join(OUT, "brass_normal.png"))


def build_roughness():
    source = Image.open(os.path.join(SRC, "metal_0065_roughness_1k.jpg")).convert("L")
    source = source.resize((512, 512), Image.Resampling.LANCZOS)
    source = source.point(lambda v: int(28 + v * 0.30)).convert("RGB")
    source.save(os.path.join(OUT, "brass_roughness.png"))


if __name__ == "__main__":
    build_albedo()
    build_valve_albedo()
    build_normal()
    build_roughness()
    print("WROTE brass/valve/normal/roughness maps")
