"""Blender background helper. Report actual evaluated assembly centers in CAD mm."""
import json
import math
import sys

import bpy

path, times = sys.argv[sys.argv.index("--")+1:]
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.fps = 24
scene.render.fps_base = 1
assert bpy.ops.import_scene.gltf(filepath=path) == {"FINISHED"}
parts = {int(o["zirex_index"])+1:o for o in scene.objects if o.type=="MESH"}
frames = []
for t in json.loads(times):
    frame = t * scene.render.fps
    scene.frame_set(math.floor(frame), subframe=frame % 1)
    depsgraph = bpy.context.evaluated_depsgraph_get()
    frames.append({i: list(o.evaluated_get(depsgraph).matrix_world.translation * 1000)
                   for i, o in parts.items()})
print("ZERIX_FRAMES " + json.dumps(frames))
