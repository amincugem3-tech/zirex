"""Check the four-second SCARA example against analytic kinematics in Blender."""
import math
from pathlib import Path
import sys

import bpy
from mathutils import Vector


def expected(t):
    # The return stroke retraces the outbound path in reverse.
    t = min(t, 4 - t)
    sweep = min(1, max(0, (t - 0.5) / 1.3))
    shoulder = math.radians(-45 + 90 * sweep)
    forearm = shoulder + math.radians(60 - 120 * sweep)
    x = 100 * math.cos(shoulder) + 85 * math.cos(forearm)
    y = 100 * math.sin(shoulder) + 85 * math.sin(forearm)
    lift = min(1, t / 0.5, (2 - t) / 0.2)
    return x, y, 74 - 35 * (1 - lift)


path, = sys.argv[sys.argv.index("--") + 1:]
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.fps = 24
scene.render.fps_base = 1
assert bpy.ops.import_scene.gltf(filepath=str(Path(path).resolve())) == {"FINISHED"}
parts = {int(o["zirex_index"]) + 1: o for o in scene.objects if o.type == "MESH"}
assert len(parts) == 16

errors = []
first = {}
drift = 0.0
for frame in range(97):
    scene.frame_set(frame)
    graph = bpy.context.evaluated_depsgraph_get()
    x, y, z = expected(frame / 24)
    # GLB mesh origins are centered. Also test both bottom faces in world
    # coordinates to verify the wrist datum, jaw depth and locked yaw.
    for part, dx, dz, half_height in ((14, 0, 0, 5), (16, 16, -20, 10)):
        world = parts[part].evaluated_get(graph).matrix_world
        for offset in (0, half_height):
            actual = (world @ Vector((0, 0, -offset / 1000))) * 1000
            error = math.dist(actual, (x + dx, y, z + dz + half_height - offset))
            assert math.isfinite(error), (part, frame, actual)
            errors.append((error, frame, part))
            if frame == 0:
                first[part, offset] = actual
            elif frame == 96:
                drift = max(drift, math.dist(actual, first[part, offset]))

worst, frame, part = max(errors)
print(f"SCARA 97 frames, max error {worst:.6f} mm at frame {frame}, part {part}")
print(f"SCARA cycle closure error {drift:.6f} mm")
assert drift < 0.0001, "SCARA does not return to the start pose"
assert worst < 0.01, "SCARA trajectory differs from analytic positions"
