"""Render open and pressed valve previews from the source .blend (CLI only)."""

import os
import bpy
from mathutils import Vector

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, "assets", "Trumpet-2.blend")
BUTTONS = {1: "Cylinder.020", 2: "Cylinder.019", 3: "Cylinder.018"}
STEMS = {1: "Cylinder.017", 2: "Cylinder.016", 3: "Cylinder.015"}


def setup():
    bpy.ops.wm.open_mainfile(filepath=SOURCE)
    for obj in list(bpy.data.objects):
        if obj.type != "MESH" or obj.name.startswith("Plane"):
            bpy.data.objects.remove(obj, do_unlink=True)
    bpy.ops.object.camera_add(location=(0.0, -9.0, 3.0))
    cam = bpy.context.object
    cam.rotation_euler = (Vector((0, 0, 0)) - cam.location).to_track_quat("-Z", "Y").to_euler()
    bpy.context.scene.camera = cam
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "MATERIAL"
    scene.render.resolution_x = 1200
    scene.render.resolution_y = 600
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"


def render(name, pressed, travel):
    for number, obj_name in list(BUTTONS.items()) + list(STEMS.items()):
        obj = bpy.data.objects[obj_name]
        obj.location.z -= travel if number in pressed else 0.0
    bpy.context.scene.render.filepath = os.path.join(ROOT, "assets", name)
    bpy.ops.render.render(write_still=True)


def main():
    setup()
    render("preview_open.png", set(), 0.0)
    render("preview_pressed.png", {1, 3}, 0.18)
    print("RENDERED previews")


if __name__ == "__main__":
    main()
