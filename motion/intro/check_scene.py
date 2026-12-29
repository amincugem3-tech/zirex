"""Run inside Blender with the saved scene open. See README.md."""
from pathlib import Path
import json
from math import isclose, pi
import bpy

scene = bpy.context.scene
parts = json.loads((Path(__file__).resolve().parents[2]/"examples/drive.zasm").read_bytes())["parts"]
wheel, pinion = [parts[i]["shape"] for i in (2, 5)]
assert not bpy.data.libraries
assert scene.camera and scene.frame_start == 1 and scene.frame_end == 150
assert scene.render.fps == 30 and scene.render.fps_base == 1
assert len(scene.timeline_markers) == 7
for letter in "ZERIX":
    assert scene.objects[letter].type == "MESH"
axes = [scene.objects[key+" / Axis"] for key in ["Wheel", "Pinion"]]
spacing = (axes[1].location.x-axes[0].location.x)*20
assert isclose(spacing, parts[4]["offset"][0]-parts[1]["offset"][0], abs_tol=.0001)
assert isclose(spacing, (wheel["count"]+pinion["count"])*wheel["module"]/2, abs_tol=.0001)
rotors = [scene.objects["Involute / %dT"%spec["count"]].parent for spec in (wheel, pinion)]
original_frame = scene.frame_current
positions = []
for number in [1, 21, 42, 59, 90, 130, 150]:
    scene.frame_set(number)
    roll = sum(rotor.rotation_euler.z*spec["count"] for rotor, spec in zip(rotors, [wheel, pinion]))
    assert isclose(roll, pi, abs_tol=.0001), "Incorrect ratio or gear phase"
    positions.append(tuple(tuple(scene.objects[key].matrix_world.translation)
                           for key in ("Crown", "Foot", "Index")))
assert positions[0] != positions[4] and positions[-2] == positions[-1]
scene.frame_set(original_frame)
print("Editable camera, assembly distance, gear phase, timeline and logo verified.")
