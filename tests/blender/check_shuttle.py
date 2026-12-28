"""Cross-check both GLB trajectories independently in Blender.

blender --background --factory-startup --disable-autoexec --python-exit-code 1 \
    --python tests/blender/check_shuttle.py -- examples
"""
from pathlib import Path
import math
import sys

import bpy

examples = Path(sys.argv[sys.argv.index("--") + 1]).resolve()


def bounds(mesh):
    points = [mesh.matrix_world @ v.co for v in mesh.data.vertices]
    return [(1000 * min(axis), 1000 * max(axis)) for axis in zip(*points)]


def extent(a, b):
    return [min(x[1], y[1]) - max(x[0], y[0]) for x, y in zip(a, b)]


for name, shortened in [("shuttle", False), ("shuttle-short", True)]:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    # Subframe sampling at 100 fps resolves the six milliseconds between contacts.
    scene.render.fps, scene.render.fps_base = 100, 1
    assert bpy.ops.import_scene.gltf(filepath=str(examples / (name + ".glb"))) == {"FINISHED"}
    parts = {int(o["zirex_index"]) + 1: o for o in scene.objects if o.type == "MESH"}
    assert sorted(parts) == list(range(1, 7))
    stamps = set(range(0, 1201, 10))
    for base in (300, 600):
        stamps.update(base + dt for dt in (0.9921875, 1.99, 2, 2.05078125, 3, 5, 7, 8, 8.01))
    peak, minimum, hits = 0., math.inf, 0
    for t in sorted(stamps):
        frame = t / 10
        scene.frame_set(int(frame), subframe=frame-int(frame))
        graph = bpy.context.evaluated_depsgraph_get()
        for slider, start, sign in ((2, 570, 1), (4, 270, -1)):
            a = bounds(parts[slider].evaluated_get(graph))
            b = bounds(parts[slider + 1].evaluated_get(graph))
            # Both meshes are axis-aligned rectangular solids with no fillets.
            travel = min(max(t - start, 0), 30.9921875 if shortened else 60)
            assert abs(sum(a[0])/2 - sign*(travel-30)) < .0002, (name,t,slider,a)
            overlap = extent(a,b)
            distance = max(0, abs(travel-35) - 3)
            assert abs(max(0, -min(overlap))-distance) < .0002
            volume = math.prod(max(0, d) for d in overlap)
            expected = max(0, min(2, 3-abs(travel-35))) * 80
            assert abs(volume-expected) < .02, (name,t,slider,volume,expected)
            minimum = min(minimum, max(0, -min(overlap)))
            peak = max(peak, volume)
            if volume > .02:
                hits += 1
                assert not shortened and t % 10, "Uniform samples should miss this collision"
    if shortened:
        assert abs(minimum - 1.0078125) < .0002 and not hits
    else:
        assert abs(peak-160)<.02 and hits == 8
    print(f"{name}: {len(stamps)} poses, peak overlap {peak:.3f} mm3, minimum gap {minimum:.6f} mm")
