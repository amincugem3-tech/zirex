"""Verify all six wrists and right jaws using the authored joint keys.

blender -b --factory-startup --disable-autoexec --python-exit-code 1 \
    --python tests/blender/check_workcell.py -- PATH_TO_EXTRACTED_CELL_FOLDER
"""
from bisect import bisect_right
import json
import math
from pathlib import Path
import sys

import bpy


base = Path(sys.argv[-1]).resolve()
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.fps = 24
scene.render.fps_base = 1
assert bpy.ops.import_scene.gltf(filepath=str(base / 'cell.glb')) == {'FINISHED'}
parts = {int(o["zirex_index"])+1:o for o in scene.objects if o.type == 'MESH'}
assert len(parts) == 96
motion = json.loads((base / 'cell.zmotion').read_bytes())
table = {t['joint']: t['keys'] for t in motion['tracks']}
assert len(table) == 16 and all(len(k) == 64 for k in table.values())


def value(joint, t, default):
    if joint not in table:
        return default
    keys = table[joint]
    i = min(len(keys)-1, bisect_right([v['time'] for v in keys], t))
    a, b = keys[i-1:i+1]
    return a['value']+(b['value']-a['value'])*(t-a['time'])/(b['time']-a['time'])


errors = []
for frame in range(289):
    scene.frame_set(frame)
    graph = bpy.context.evaluated_depsgraph_get()
    for arm in range(6):
        t = frame/24
        s = arm*16
        a = math.radians(180*(arm%2)+value(s+5, t, 0))
        b = a+math.radians(value(s+9, t, 0))
        yaw = b+math.radians(value(s+14, t, -15))
        x = 225*(2*(arm%2)-1)+100*math.cos(a)+85*math.cos(b)
        y = 270*(arm//2-1)+100*math.sin(a)+85*math.sin(b)
        z = 74+value(s+13, t, -35)
        # GLB node positions are at mesh centers. Fixed wrist and jaw offsets
        # are expressed relative to the underside of the wrist plate.
        for part, dx, dz in ((14,0,5), (16,16,-10)):
            ref = (x+dx*math.cos(yaw), y+dx*math.sin(yaw), z+dz)
            actual = parts[s+part].evaluated_get(graph).matrix_world.translation*1000
            error = math.dist(ref, actual)
            assert math.isfinite(error)
            errors.append((error, frame, s+part))

worst, frame, component = max(errors)
print(f"WORKCELL {len(errors)} checks, maximum {worst:.7f} mm at frame {frame}, part {component}")
assert worst < .01
