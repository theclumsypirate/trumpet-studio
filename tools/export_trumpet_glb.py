"""Export the trumpet from the source .blend as a GLB with named valve parts."""

import os
import bpy

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, "assets", "Trumpet-2.blend")
TARGET = os.path.join(ROOT, "assets", "trumpet.glb")

VALVE_PARTS = {
    # Valve numbering starts at the mouthpiece (x=-3) and runs toward the bell (x=+3).
    # Blender object name: (valve number, role)
    "Cylinder.006": (1, "body"),   # x=-0.813, closest to mouthpiece
    "Cylinder.015": (1, "stem"),
    "Cylinder.018": (1, "button"),
    "Cylinder.007": (2, "body"),   # x=-0.483, middle valve
    "Cylinder.016": (2, "stem"),
    "Cylinder.019": (2, "button"),
    "Cylinder.008": (3, "body"),   # x=-0.144, closest to bell
    "Cylinder.017": (3, "stem"),
    "Cylinder.020": (3, "button"),
}

# Thin detached water-key plates that float on one side of the horn and read
# as stray sticks in the GUI. They are not part of the visible instrument.
REMOVE_PARTS = {"Cylinder.030", "Cylinder.035"}

# The mouthpiece parts get a silver finish instead of gold.
MOUTHPIECE_PARTS = {"Cylinder.001": "Mouthpiece", "Cylinder.002": "Leadpipe"}


def main():
    bpy.ops.wm.open_mainfile(filepath=SOURCE)

    for obj in list(bpy.data.objects):
        if (obj.type != "MESH" or obj.name.startswith("Plane")
                or obj.name in REMOVE_PARTS):
            bpy.data.objects.remove(obj, do_unlink=True)

    for name, (number, role) in VALVE_PARTS.items():
        obj = bpy.data.objects.get(name)
        if obj:
            obj.name = "Valve%d_%s" % (number, role)

    for name, new_name in MOUTHPIECE_PARTS.items():
        obj = bpy.data.objects.get(name)
        if obj:
            obj.name = new_name

    bpy.ops.object.select_all(action="DESELECT")
    for obj in bpy.data.objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = next(iter(bpy.data.objects))
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    bpy.ops.export_scene.gltf(
        filepath=TARGET,
        export_format="GLB",
        use_selection=True,
        export_apply=True,
        export_yup=True,
        export_materials="EXPORT",
        export_normals=True,
        export_cameras=False,
        export_lights=False,
    )
    print("EXPORTED", TARGET, os.path.getsize(TARGET))


if __name__ == "__main__":
    main()
