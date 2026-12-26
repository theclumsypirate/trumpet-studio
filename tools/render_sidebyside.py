"""Render side-by-side comparison: our trumpet texture vs. the reference photo."""

import bpy
import os
from mathutils import Vector
from PIL import Image as PILImage
from PIL import ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MODEL = os.path.join(ROOT, "assets", "trumpet.glb")
REFERENCE = "/home/dani/Downloads/textures/high_res_trumpet_refrenece.jpeg"
ALBEDO = os.path.join(ROOT, "assets", "brass_texture.png")
NORMAL = os.path.join(ROOT, "assets", "brass_normal.png")
ROUGHNESS = os.path.join(ROOT, "assets", "brass_roughness.png")
OUTPUT = os.path.join(ROOT, "assets", "sidebyside_comparison.png")


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)

    # Load the trumpet model
    bpy.ops.import_scene.gltf(filepath=MODEL)

    # Camera
    bpy.ops.object.camera_add(location=(0.0, -12.0, 5.0))
    cam = bpy.context.object
    cam.rotation_euler = (Vector((0, 0, 0)) - cam.location).to_track_quat("-Z", "Y").to_euler()
    bpy.context.scene.camera = cam

    # Lights
    bpy.ops.object.light_add(type="SUN", location=(5.0, -5.0, 10.0))
    bpy.context.object.data.energy = 5.0
    bpy.ops.object.light_add(type="SUN", location=(-5.0, 5.0, 8.0))
    bpy.context.object.data.energy = 3.0

    # World
    world = bpy.data.worlds.new("World")
    bpy.context.scene.world = world
    world.color = (0.04, 0.04, 0.06)

    bpy.context.scene.render.engine = "CYCLES"
    bpy.context.scene.render.resolution_x = 1920
    bpy.context.scene.render.resolution_y = 1080
    bpy.context.scene.render.resolution_percentage = 100
    bpy.context.scene.render.image_settings.file_format = "PNG"

    # Materials
    albedo_img = bpy.data.images.load(ALBEDO, check_existing=True)
    normal_img = bpy.data.images.load(NORMAL, check_existing=True)
    rough_img = bpy.data.images.load(ROUGHNESS, check_existing=True)
    ref_img = bpy.data.images.load(REFERENCE, check_existing=True)

    for mat in bpy.data.materials:
        if mat.name == "TrumpetMat": continue
        mat.name = "TrumpetMat"

    mat = bpy.data.materials.get("TrumpetMat")
    if not mat:
        mat = bpy.data.materials.new(name="TrumpetMat")

    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    links = mat.node_tree.links
    nodes.clear()

    output_node = nodes.new("ShaderNodeOutputMaterial")
    principled = nodes.new("ShaderNodeBsdfPrincipled")

    # Albedo
    tex_albedo = nodes.new("ShaderNodeTexImage")
    tex_albedo.image = albedo_img
    tex_albedo.location = (-400, 0)

    # Normal map
    tex_normal = nodes.new("ShaderNodeTexImage")
    tex_normal.image = normal_img
    tex_normal.location = (0, 0)

    # Roughness
    tex_roughness = nodes.new("ShaderNodeTexImage")
    tex_roughness.image = rough_img
    tex_roughness.location = (400, 0)

    links.new(tex_albedo.outputs["Color"], principled.inputs["Base Color"])
    links.new(tex_roughness.outputs["Color"], principled.inputs["Roughness"])
    links.new(tex_normal.outputs["Color"], principled.inputs["Normal"])

    principled.inputs["Metallic"].default_value = 0.95
    principled.inputs["Alpha"].default_value = 1.0

    links.new(principled.outputs["BSDF"], output_node.inputs["Surface"])

    for obj in bpy.data.objects:
        if obj.type == "MESH" and not obj.name.startswith("Plane"):
            if obj.data.materials:
                obj.data.materials[0] = mat
            else:
                obj.data.materials.append(mat)

    # Render our texture
    bpy.context.scene.render.filepath = OUTPUT
    bpy.ops.render.render(write_still=True)

    # Load rendered image and reference, create side-by-side
    our_img = PILImage.open(OUTPUT)
    ref = PILImage.open(REFERENCE)

    # Resize reference to match our render height, maintaining aspect ratio
    target_h = our_img.height
    new_w = int(ref.width * target_h / ref.height)
    ref = ref.resize((new_w, target_h), PILImage.LANCZOS)

    # Create side-by-side canvas
    canvas = PILImage.new("RGB", (our_img.width + new_w, target_h))
    canvas.paste(our_img, (0, 0))
    canvas.paste(ref, (our_img.width, 0))

    # Add title band
    draw = ImageDraw.Draw(canvas)
    try:
        font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 36)
    except:
        font = PILImageFont.load_default()
    draw.text((10, 10), "Our PBR Trumpet Texture", fill=(255, 255, 255), font=font)
    draw.text((our_img.width + 10, 10), "Reference Photo", fill=(255, 255, 255), font=font)

    canvas.save(OUTPUT.replace(".png", "_with_title.png"))
    # Also save just the two images side-by-side without title
    canvas.save(OUTPUT)
    print("WROTE side-by-side comparison to", OUTPUT)
    print("Our size:", our_img.size, "Ref size:", ref.size)


if __name__ == "__main__":
    main()
