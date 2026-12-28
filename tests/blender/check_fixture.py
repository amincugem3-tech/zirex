"""Cross-check SCARA jaw clearance in all three animated GLBs using Blender."""
from pathlib import Path
import math
import sys

import bpy

examples = Path(sys.argv[sys.argv.index("--") + 1]).resolve()


def bounds(obj):
    points = [obj.matrix_world @ vertex.co for vertex in obj.data.vertices]
    return [(1000 * min(axis), 1000 * max(axis)) for axis in zip(*points)]


def shared_extent(a, b):
    # Positive for overlapping axis intervals. For the parallel, flat faces
    # at mid-stroke this yields the actual signed vertical overlap.
    return tuple(min(ah, bh) - max(al, bl) for (al, ah), (bl, bh) in zip(a, b))


for model, height in [("fixture", 51), ("fixture-low", 42), ("fixture-selected", 40)]:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.fps, scene.render.fps_base = 20, 1
    assert bpy.ops.import_scene.gltf(filepath=str(examples / (model + ".glb"))) == {"FINISHED"}
    parts = {int(o["zirex_index"]) + 1: o for o in scene.objects if o.type == "MESH"}
    assert sorted(parts) == list(range(1, 21))
    hits = 0
    for frame in range(81):
        scene.frame_set(frame)
        graph = bpy.context.evaluated_depsgraph_get()
        wall = bounds(parts[20].evaluated_get(graph))
        assert math.dist(wall[2], (9, height+9)) < .001
        for jaw in (15, 16):
            box = bounds(parts[jaw].evaluated_get(graph))
            overlap = shared_extent(box, wall)
            if frame in (23, 57):
                assert math.dist(overlap, (7, 12, height-45)) < .001, (model, jaw, frame, overlap)
            if min(overlap) > .001:
                hits += 1
    print(f"{model} at 20 fps, 81 poses, {hits} overlapping jaw and divider bounds")
    assert hits == (28 if height == 51 else 0), (model, hits)
