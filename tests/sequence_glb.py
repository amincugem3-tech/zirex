"""Verify multi-joint timelines. Pass a CLI path and optionally --blender /path/to/blender."""
import argparse
from bisect import bisect_right
from copy import deepcopy
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
from motion_glb import EXAMPLE, glb, gltf, stage_centers, track

BLENDER = None


def linear(a, b, t):
    return a + (b-a)*t


def sample(times, values, t):
    """glTF LINEAR for translation and shortest-path spherical interpolation for rotation."""
    i = max(0, min(len(times)-2, bisect_right(times, t)-1))
    u = (t-times[i])/(times[i+1]-times[i])
    a, b = values[i:i+2]
    if len(a) == 4:
        dot = sum(x*y for x, y in zip(a, b))
        if dot < 0:
            b = tuple(-y for y in b)
        angle = math.acos(min(1., abs(dot)))
        if angle > 1e-6:
            return [(math.sin((1-u)*angle)*x+math.sin(u*angle)*y)/math.sin(angle)
                    for x, y in zip(a, b)]
    return [linear(x, y, u) for x, y in zip(a, b)]


def cross(a, b):
    x, y, z = a
    u, v, w = b
    return (y*w-z*v, z*u-x*w, x*v-y*u)


def centers(model, channels, time):
    """Accumulate each mesh origin from the exported tree, without evaluating CAD poses."""
    nodes = model["nodes"]
    transform = {}
    if time is not None:
        for index, (field, times, values) in channels.items():
            transform[index] = {field: sample(times, values, time)}

    def apply(index, point):
        node = {**nodes[index], **transform.get(index, {})}
        x, y, z, w = node.get("rotation", [0, 0, 0, 1])
        q = (x, y, z)
        v = cross(q, point)
        vv = cross(q, v)
        shift = node.get("translation", [0]*3)
        return [s+p+2*(w*a+b) for s, p, a, b in zip(shift, point, v, vv)]

    parent = {child: i for i, node in enumerate(nodes) for child in node.get("children", [])}
    result = {}
    for i, node in enumerate(nodes):
        if "mesh" not in node:
            continue
        p = [0]*3
        for _ in range(len(nodes)):
            p = apply(i, p)
            i = parent.get(i)
            if i is None:
                break
        else:
            raise ValueError("Cycle in exported GLB node tree")
        result[node["extras"]["zirex_index"]+1] = p
    return result


def value_at(keys, t):
    for a, b in zip(keys, keys[1:]):
        if t <= b["time"]:
            return linear(a["value"], b["value"], (t-a["time"])/(b["time"]-a["time"]))
    raise ValueError("Outside motion range")


class SequenceTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Zerix sequence ")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.model = self.root / "میز خطی.zasm"
        self.model.write_bytes(EXAMPLE.read_bytes())
        self.plan = self.run_cli("default", "حرکت.zmotion")
        self.sequence = json.loads(self.plan.read_bytes())

    def run_cli(self, source, output, t=None, success=True):
        dest = self.root / output
        args = [CLI, "assembly", "sequence", self.model.name, source]
        if t is not None:
            args.append(str(t))
        args.append(output)
        inputs = [self.model] if source == "default" else [self.model, self.root / source]
        before = [f.read_bytes() for f in inputs]
        existing = dest.read_bytes() if dest.exists() else None
        r = subprocess.run(args, cwd=self.root, timeout=180, capture_output=True)
        self.assertEqual(r.returncode, 0 if success else 1, (r.stderr, r.stdout[:500]))
        reply = json.loads(r.stdout)
        self.assertIs(reply["ok"], success)
        self.assertEqual(before, [f.read_bytes() for f in inputs])
        if not success:
            self.assertTrue(reply["error"])
            self.assertEqual(dest.read_bytes() if dest.exists() else None, existing)
        return dest

    def close(self, a, b, tolerance=1e-6):
        self.assertEqual(len(a), len(b))
        for x, y in zip(a, b):
            self.assertAlmostEqual(x, y, delta=tolerance)

    def verify_glb(self, path, times, rotated=False):
        model, binary = glb(path)
        spec = self.sequence["tracks"]
        self.assertEqual(len(model["meshes"]), 15)
        self.assertEqual(len(model["nodes"]), 17)
        pivots = {row["joint"]: 15+i for i, row in enumerate(spec)}
        nodes = model["nodes"]
        self.assertCountEqual(nodes[pivots[6]]["children"], [5, 6, pivots[8]])
        self.assertCountEqual(nodes[pivots[8]]["children"], range(7, 11))
        roots = model["scenes"][model.get("scene", 0)]["nodes"]
        self.assertCountEqual(roots, [*range(5), *range(11, 15), pivots[6]])
        anim, = model["animations"]
        channels = {}
        for channel in anim["channels"]:
            idx = channel["target"]["node"]
            field = channel["target"]["path"]
            self.assertIn(idx, pivots.values())
            self.assertNotIn(idx, channels)
            self.assertEqual(field, "translation" if idx == pivots[6] else "rotation")
            sampler = anim["samplers"][channel["sampler"]]
            self.assertEqual(sampler.get("interpolation", "LINEAR"), "LINEAR")
            keys = [x for x, in track(model, binary, sampler["input"], "SCALAR")]
            values = track(model, binary, sampler["output"], "VEC3" if field=="translation" else "VEC4")
            self.assertEqual(len(keys), len(values))
            self.close([keys[0], keys[-1]], [0, self.sequence["seconds"]])
            self.assertTrue(all(b>a for a, b in zip(keys, keys[1:])))
            if field == "rotation":
                for q in values:
                    self.assertAlmostEqual(math.hypot(*q), 1., places=6)
            channels[idx] = (field, keys, values)
        self.assertEqual(len(channels), 2)
        keys = {row["joint"]: row["keys"] for row in spec}
        # Inactive animation preserves both nonzero positions from the assembly.
        for t in (None, *times):
            actual = centers(model, channels, t)
            self.assertEqual(len(actual), 15)
            slide, angle = (28, 42) if t is None else (value_at(keys[6], t), value_at(keys[8], t))
            for part, (x, y, z) in stage_centers(slide, angle).items():
                expected = gltf(z+13, y+20, 25-x) if rotated else gltf(x, y, z)
                self.close(actual[part], expected, tolerance=2e-6)

    def test_default_and_pose_sampling(self):
        self.assertEqual(self.sequence["schema"], "zerix.motion/1")
        self.assertEqual(self.sequence["seconds"], 4)
        expected = {6: [10,82,82,10,10], 8: [-30,-30,105,105,-30]}
        self.assertEqual(len(self.sequence["tracks"]), 2)
        for row in self.sequence["tracks"]:
            self.assertEqual([k["time"] for k in row["keys"]], list(range(5)))
            self.assertEqual([k["value"] for k in row["keys"]], expected[row["joint"]])
        self.verify_glb(self.run_cli(self.plan.name, "مسیر.glb"), [i/8 for i in range(33)])
        for i, (t, slide, hinge) in enumerate([(0,10,-30), (.25,28,-30), (1.75,82,71.25),
                                               (2.5,46,105), (3.5,10,37.5), (4,10,-30)]):
            path = self.run_cli(self.plan.name, f"frame{i}.zasm", t=t)
            parts = json.loads(path.read_bytes())["parts"]
            self.assertEqual(len(parts), 15)
            self.close([parts[5]["travel"], parts[7]["travel"]], [slide, hinge])

    def test_rotated_bed_reversed_tracks_simultaneous_motion(self):
        spec = json.loads(self.model.read_bytes())
        spec["parts"][0].update(offset=[13, 20, 25], angles=[0, 90, 0])
        self.model.write_text(json.dumps(spec), encoding="utf-8")
        self.sequence["tracks"].sort(key=lambda row: -row["joint"])
        hinge, slider = self.sequence["tracks"]
        hinge["keys"] = [{"time": 0, "value": 119}, {"time": 1.25, "value": -20},
                         {"time": 4, "value": 85}]
        slider["keys"] = [{"time": 0, "value": 31}, {"time": 4, "value": 90}]
        self.plan.write_text(json.dumps(self.sequence), encoding="utf-8")
        self.verify_glb(self.run_cli(self.plan.name, "nested.glb"), [i/8 for i in range(33)], rotated=True)

    def test_invalid_sequences_preserve_files(self):
        base = self.sequence
        (self.root/"keep.glb").write_bytes(b"keep")
        for t in (-.1, 4.1, "nan"):
            self.run_cli(self.plan.name, "invalid.zasm", t=t, success=False)
        self.run_cli(self.plan.name, "keep.glb", success=False)
        self.run_cli("default", self.plan.name, success=False)
        track0 = base["tracks"][0]
        many = [{"time": i/16, "value": 20} for i in range(65)]
        for patch in ({"schema": "zerix.motion/2"}, {"seconds": 0}, {"tracks": []},
                      {"tracks": [track0, track0]}, {"tracks": [dict(track0, joint=1)]},
                      {"tracks": [dict(track0, keys=many)]}, {"tracks": [dict(track0, keys=[])]}):
            self.plan.write_text(json.dumps({**base, **patch}), encoding="utf-8")
            self.run_cli(self.plan.name, "invalid.glb", success=False)
        for key, patch in [(0, {"time": .1}), (1, {"time": 0}), (1, {"time": .0001}),
                           (-1, {"time": 3.9}), (1, {"value": 1000}), (1, {"value": "0"})]:
            altered = deepcopy(base)
            altered["tracks"][0]["keys"][key].update(patch)
            self.plan.write_text(json.dumps(altered), encoding="utf-8")
            self.run_cli(self.plan.name, "invalid.glb", success=False)

    def test_blender(self):
        if not BLENDER:
            self.skipTest("Pass --blender PATH to evaluate imported action frames.")
        path = self.run_cli(self.plan.name, "two-tracks.glb")
        samples = [i/4 for i in range(17)]
        p = subprocess.run([BLENDER, "--background", "--factory-startup", "--disable-autoexec",
                            "--python-exit-code", "1", "--python", Path(__file__).parent/"blender/check_motion.py",
                            "--", path, json.dumps(samples)], capture_output=True, timeout=180)
        self.assertEqual(p.returncode, 0, (p.stdout+p.stderr)[-1500:])
        marker = next(line for line in p.stdout.splitlines() if line.startswith(b"ZERIX_FRAMES "))
        frames = json.loads(marker.split(b" ", 1)[1])
        self.assertEqual(len(frames), len(samples))
        keys = {row["joint"]: row["keys"] for row in self.sequence["tracks"]}
        for t, frame in zip(samples, frames):
            self.assertEqual(len(frame), 15)
            for part, center in stage_centers(value_at(keys[6], t), value_at(keys[8], t)).items():
                self.close(frame[str(part)], center, tolerance=.01)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--blender", type=Path)
    args = parser.parse_args()
    CLI = args.executable.resolve(strict=True)
    BLENDER = args.blender.resolve(strict=True) if args.blender else None
    unittest.main(argv=[__file__], verbosity=2)
