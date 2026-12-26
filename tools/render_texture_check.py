"""Headless check render of the trumpet with the generated brass texture."""

import os
import bpy
from mathutils import Vector

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MODEL = os.path.join(ROOT, "assets", "trumpet.glb")
TEXTURE = os.path.join(ROOT, "assets", "brass_texture.png")
VALVE_TEXTURE = os.path.join(ROOT, "assets", "valve_texture.png")
NORMAL = os.path.join(ROOT, "assets", "brass_normal.png")
ROUGHNESS = os.path.join(ROOT, "assets", "brass_roughness.png")
REFERENCE = "/home/dani/Downloads/textures/high_res_trumpet_refrenece.jpeg"
OUTPUT = os.path.join(ROOT, "assets", "texture_check.png")


def build_material(material, image_path=TEXTURE):
    material.use_nodes = True
    nodes = material.node_tree.nodes
    links = material.node_tree.links
    nodes.clear()
    output = nodes.new("ShaderNodeOutputMaterial")
    shader = nodes.new("ShaderNodeBsdfPrincipled")
    shader.inputs["Metallic"].default_value = 1.0
    shader.inputs["Roughness"].default_value = 0.18

    coord = nodes.new("ShaderNodeNewGeometry")
    separate = nodes.new("ShaderNodeSeparateXYZ")
    combine = nodes.new("ShaderNodeCombineXYZ")
    scale = nodes.new("ShaderNodeVectorMath")
    scale.operation = "SCALE"
    scale.inputs[3].default_value = 0.35
    links.new(coord.outputs["Position"], separate.inputs["Vector"])
    links.new(separate.outputs["X"], combine.inputs["X"])
    links.new(separate.outputs["Z"], combine.inputs["Y"])
    links.new(combine.outputs["Vector"], scale.inputs[0])

    def map_image(path):
        node = nodes.new("ShaderNodeTexImage")
        node.image = bpy.data.images.load(path, check_existing=True)
        node.extension = "REPEAT"
        links.new(scale.outputs["Vector"], node.inputs["Vector"])
        return node

    color = map_image(image_path)
    links.new(color.outputs["Color"], shader.inputs["Base Color"])

    roughness = map_image(ROUGHNESS)
    links.new(roughness.outputs["Color"], shader.inputs["Roughness"])

    normal_image = map_image(NORMAL)
    normal_map = nodes.new("ShaderNodeNormalMap")
    normal_map.inputs["Strength"].default_value = 0.30
    links.new(normal_image.outputs["Color"], normal_map.inputs["Color"])
    links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])

    links.new(shader.outputs["BSDF"], output.inputs["Surface"])


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=MODEL)
    for obj in bpy.data.objects:
        if obj.type != "MESH" or not obj.name.startswith("Valve"):
            continue
        if "_button" not in obj.name and "_stem" not in obj.name:
            continue
        for index, material in enumerate(obj.data.materials):
            if material:
                copy = material.copy()
                copy.name = material.name + "_valve"
                obj.data.materials[index] = copy
                build_material(copy, VALVE_TEXTURE)
    for material in bpy.data.materials:
        if not material.name.endswith("_valve"):
            build_material(material)

    bpy.ops.object.camera_add(location=(0.0, -10.0, 4.2))
    camera = bpy.context.object
    camera.rotation_euler = (Vector((0, 0, 0)) - camera.location).to_track_quat("-Z", "Y").to_euler()
    bpy.context.scene.camera = camera

    def area_light(location, energy, size):
        bpy.ops.object.light_add(type="AREA", location=location)
        light = bpy.context.object.data
        light.energy = energy
        light.shape = "RECTANGLE"
        light.size = size
        light.size_y = size * 0.35

    area_light((1.5, -4.0, 6.0), 1800, 10.0)
    area_light((-4.0, -2.0, 4.0), 900, 7.0)
    area_light((0.0, 5.0, 5.0), 1200, 5.0)
    bpy.context.scene.world.color = (0.03, 0.03, 0.03)

    scene = bpy.context.scene
    try:
        scene.render.engine = "BLENDER_EEVEE_NEXT"
    except TypeError:
        scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 1200
    scene.render.resolution_y = 600
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = OUTPUT
    bpy.ops.render.render(write_still=True)
    print("RENDERED", OUTPUT)


if __name__ == "__main__":
    main()
