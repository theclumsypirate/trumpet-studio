"""Lightweight headless render: trumpet with high-res texture vs reference image side-by-side.

Uses EEVEE for speed (i5 5300u friendly). Outputs a small comparison image.
"""

import bpy
import os
import math
from mathutils import Vector
from PIL import Image as PILImage
from PIL import ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MODEL = os.path.join(ROOT, "assets", "trumpet.glb")
REFERENCE = "/home/dani/Downloads/textures/high_res_trumpet_refrenece.jpeg"
TEXTURE = os.path.join(ROOT, "assets", "high_res_trumpet_texture.png")
OUTPUT = os.path.join(ROOT, "assets", "highres_comparison.png")
OUTPUT_SMALL = os.path.join(ROOT, "assets", "highres_comparison_small.png")


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)

    # Load the trumpet model
    bpy.ops.import_scene.gltf(filepath=MODEL)

    # Camera
    bpy.ops.object.camera_add(location=(0.0, -12.0, 4.5))
    cam = bpy.context.object
    cam.rotation_euler = (Vector((0, 0, 0)) - cam.location).to_track_quat("-Z", "Y").to_euler()
    bpy.context.scene.camera = cam

    # Simple light (one sun, fast)
    bpy.ops.object.light_add(type="SUN", location=(5.0, -5.0, 10.0))
    bpy.context.object.data.energy = 3.0

    # World
    world = bpy.data.worlds.new("World")
    bpy.context.scene.world = world
    world.color = (0.04, 0.04, 0.06)

    bpy.context.scene.render.engine = "CYCLES"
    # Light Cycles quickly with low samples for i5 5300u
    bpy.context.scene.cycles.samples = 64
    bpy.context.scene.cycles.max_bounces = 8
    bpy.context.scene.render.resolution_x = 1280
    bpy.context.scene.render.resolution_y = 720
    bpy.context.scene.render.resolution_percentage = 100
    bpy.context.scene.render.image_settings.file_format = "PNG"

    # Materials: assign high-res texture to all mesh objects
    tex = bpy.data.images.load(TEXTURE, check_existing=True)
    # Also load reference for later compositing
    ref = bpy.data.images.load(REFERENCE, check_existing=True)

    # Create a simple Principled BSDF material
    mat = bpy.data.materials.new(name="TrumpetMat")
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    links = mat.node_tree.links
    nodes.clear()

    output_node = nodes.new("ShaderNodeOutputMaterial")
    principled = nodes.new("ShaderNodeBsdfPrincipled")

    # Albedo input
    tex_node = nodes.new("ShaderNodeTexImage")
    tex_node.image = tex
    tex_node.location = (-400, 0)
    tex_node.interpolation = 'Closest'

    links.new(tex_node.outputs["Color"], principled.inputs["Base Color"])
    # Roughness - make it a bit rougher than mirror
    principled.inputs["Roughness"].default_value = 0.45
    principled.inputs["Metallic"].default_value = 0.85

    links.new(principled.outputs["BSDF"], output_node.inputs["Surface"])

    # Assign to all trumpet mesh objects (skip Plane)
    for obj in bpy.data.objects:
        if obj.type == "MESH" and not obj.name.startswith("Plane"):
            if obj.data.materials:
                obj.data.materials[0] = mat
            else:
                obj.data.materials.append(mat)

    # Render our trumpet
    bpy.context.scene.render.filepath = OUTPUT
    bpy.ops.render.render(write_still=True)

    # Now create side-by-side comparison with reference
    # Render reference at same camera position
    # We'll composite in Python since moving camera for reference is heavy
    # Instead: resize reference to match our render dimensions, paste alongside

    our_img = PILImage.open(OUTPUT)
    ref_img = PILImage.open(REFERENCE)

    # Resize reference to match our render height, maintaining aspect ratio
    target_h = our_img.height
    # Scale reference width proportionally
    new_w = int(ref_img.width * target_h / ref_img.height)
    ref_resized = ref_img.resize((new_w, target_h), PILImage.LANCZOS)

    # Create side-by-side canvas
    canvas = PILImage.new("RGB", (our_img.width + new_w, target_h))
    canvas.paste(our_img, (0, 0))
    canvas.paste(ref_resized, (our_img.width, 0))

    # Add simple labels
    draw = ImageDraw.Draw(canvas)
    try:
        font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 24)
    except:
        font = PILImage.ImageFont.load_default()
    draw.text((10, 10), "Our Trumpet (high-res texture)", fill=(255, 255, 255), font=font)
    draw.text((our_img.width + 10, 10), "Reference Photo", fill=(255, 255, 255), font=font)

    # Save full-size and a smaller quick-view version
    canvas.save(OUTPUT)
    # Small version for quick preview
    small = canvas.resize((640, 360), PILImage.LANCZOS)
    small.save(OUTPUT_SMALL)

    print(f"Rendered: {OUTPUT} ({our_img.size})")
    print(f"Small preview: {OUTPUT_SMALL} ({small.size})")
    print("Done - comparison image ready")


if __name__ == "__main__":
    main()
