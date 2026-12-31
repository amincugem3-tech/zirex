"""Run from the checkout with blender -b --python-exit-code 1 --python tests/fit_study_blender.py."""

import math
from pathlib import Path

import bpy

LAB = Path(__file__).resolve().parents[1] / "labs" / "fit-study" / "example"


def check_option(index, diameter):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    file = LAB / f"option-{index}.glb"
    status = bpy.ops.import_scene.gltf(filepath=str(file))
    assert "FINISHED" in status, status
    meshes = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
    assert len(meshes) == 9
    for part in meshes:
        assert not part.data.validate(), f"Blender repaired geometry on {part.name}"
    housing, = (obj for obj in meshes if obj.name == "Bearing housing")
    washer, = (obj for obj in meshes if obj.name == "Bronze thrust washer")
    # The sample is centred on the Z axis after Blender's Y-up conversion.
    # Both linked parts must change. The GLB vertex coordinates are in metres.
    for obj in (housing, washer):
        points = (obj.matrix_world @ vertex.co for vertex in obj.data.vertices)
        bore_mm = 2000 * min(math.hypot(p.x, p.y) for p in points)
        assert abs(bore_mm - diameter) < 1e-5, (file.name, obj.name, bore_mm, diameter)
        print(f"{file.name} / {obj.name} / {bore_mm:.6f} mm")


for row, expected in [(3, 24.314), (4, 24.316), (5, 24.318)]:
    check_option(row, expected)
