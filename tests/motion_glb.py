"""Check GLB motion tracks against the linear stage. Add --blender PATH for playback."""
import argparse
import json
import math
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

EXAMPLE = Path(__file__).resolve().parents[1] / "examples/stage.zasm"
BLENDER = None


def glb(path):
    data = path.read_bytes()
    magic, version, size, n, chunk = struct.unpack_from("<4sIII4s", data)
    if (magic, version, size, chunk) != (b"glTF", 2, len(data), b"JSON"):
        raise ValueError("Invalid GLB header")
    binary = data[n+28:]
    if struct.unpack_from("<I4s", data, n+20) != (len(binary), b"BIN\0"):
        raise ValueError("Invalid GLB binary chunk")
    return json.loads(data[20:n+20]), binary


def track(model, data, index, shape):
    acc = model["accessors"][index]
    if (acc["type"], acc["componentType"]) != (shape, 5126):
        raise ValueError("Expected a float animation accessor")
    view = model["bufferViews"][acc["bufferView"]]
    record = struct.Struct("<" + {"VEC3":"3f", "VEC4":"4f", "SCALAR":"f"}[shape])
    start = view.get("byteOffset", 0)
    offset = acc.get("byteOffset", 0)
    step = view.get("byteStride", record.size)
    if offset + step*(acc["count"]-1) + record.size > view["byteLength"]:
        raise ValueError("Track runs off the end of its buffer view")
    return [record.unpack_from(data, start+offset+i*step) for i in range(acc["count"])]


def gltf(x, y, z):
    return (x*.001, z*.001, -y*.001)


def stage_centers(slider, hinge):
    """Known fixture in CAD coordinates, independent of the exported transforms."""
    x = slider - 48
    a = math.radians(hinge)
    u, v = 25*math.cos(a), 25*math.sin(a)
    return {1: (0, 0, 5), 2: (0, -24, 14), 6: (x, 0, 23), 7: (x, -10, 30.5),
            8: (x+u, -10+v, 37), 9: (x, -10, 37.15),
            10: (x+2*u, -10+2*v, 52), 11: (x+2*u, -10+2*v, 50.65)}


class Motion(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix motion ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.source = self.root / "میز خطی.zasm"
        self.source.write_bytes(EXAMPLE.read_bytes())

    def export(self, joint, mode="once", seconds=4, output="حرکت.glb", success=True):
        before = self.source.read_bytes()
        dest = self.root / output
        existing = dest.read_bytes() if dest.exists() else None
        p = subprocess.run([CLI, "assembly", "motion", self.source.name, str(joint),
                            str(seconds), mode, output], cwd=self.root, capture_output=True, timeout=180)
        self.assertEqual(self.source.read_bytes(), before)
        self.assertEqual(p.returncode, 0 if success else 1, (p.stderr, p.stdout[:300]))
        reply = json.loads(p.stdout)
        self.assertIs(reply["ok"], success)
        if not success:
            self.assertTrue(reply["error"])
            self.assertEqual(dest.read_bytes() if dest.exists() else None, existing)
            return
        return dest

    def close(self, actual, expected, tolerance=1e-6):
        self.assertEqual(len(actual), len(expected))
        for x, y in zip(actual, expected):
            self.assertAlmostEqual(x, y, delta=tolerance)

    def verify(self, path, joint, mode, seconds, rotated=False):
        model, binary = glb(path)
        spec = json.loads(self.source.read_bytes())["parts"]
        driver = spec[joint-1]
        nodes = model["nodes"]
        self.assertEqual(len(nodes), len(spec)+1)
        self.assertEqual(len(model["meshes"]), len(spec))
        anim, = model["animations"]
        channel, = anim["channels"]
        sampler = anim["samplers"][channel["sampler"]]
        self.assertEqual(sampler.get("interpolation", "LINEAR"), "LINEAR")
        hinge = joint == 8
        self.assertEqual(channel["target"]["path"], "rotation" if hinge else "translation")
        pivot = channel["target"]["node"]
        self.assertNotIn("mesh", nodes[pivot])
        moving = set(nodes[pivot]["children"])
        roots = model["scenes"][model.get("scene", 0)]["nodes"]
        self.assertCountEqual(roots, set(range(len(nodes))) - moving)
        self.assertEqual({nodes[i]["extras"]["zirex_index"]+1 for i in moving}, set(range(joint, 12)))
        self.assertEqual(len(moving), 12-joint)
        children = {node["extras"]["zirex_index"]+1:i for i, node in enumerate(nodes) if "mesh" in node}
        self.assertEqual(set(children), set(range(1, len(spec)+1)))

        def position(x, y, z):
            # For the multi-turn fixture the bed is rotated +90 degrees about Y.
            return gltf(z+13, y+20, 25-x) if rotated else gltf(x, y, z)

        base = nodes[pivot].get("translation", [0]*3)
        self.close(nodes[pivot].get("rotation", [0, 0, 0, 1]), [0, 0, 0, 1])
        if hinge:
            self.close(base, position(-20, -10, 33))
        # With no action active, motion and static exports must agree.
        for part, center in stage_centers(28, 42).items():
            idx = children[part]
            offset = nodes[idx].get("translation", [0]*3)
            world = [x+y for x, y in zip(offset, base)] if idx in moving else offset
            self.close(world, position(*center))
        times = [t for t, in track(model, binary, sampler["input"], "SCALAR")]
        keys = track(model, binary, sampler["output"], "VEC4" if hinge else "VEC3")
        self.assertEqual(len(times), len(keys))
        self.assertGreaterEqual(len(times), 2)
        self.assertTrue(all(b > a for a, b in zip(times, times[1:])))
        self.close([times[0], times[-1]], [0, seconds], tolerance=1e-5)
        timespec = model["accessors"][sampler["input"]]
        self.close(timespec["min"], [0])
        self.close(timespec["max"], [seconds], tolerance=1e-5)
        if mode == "loop":
            self.assertTrue(any(abs(t-seconds/2) < 1e-5 for t in times))
        span = driver["upper"] - driver["lower"]
        for i, (t, key) in enumerate(zip(times, keys)):
            fraction = t/seconds
            if mode == "loop":
                fraction = 1 - abs(2*fraction - 1)
            travel = driver["lower"] + span*fraction
            if hinge:
                half = math.radians(travel-driver["travel"]) / 2
                axis = [1, 0, 0] if rotated else [0, 1, 0]
                expected = [math.sin(half)*x for x in axis] + [math.cos(half)]
                self.assertAlmostEqual(math.hypot(*key), 1, places=6)
                dot = sum(x*y for x, y in zip(key, expected))
                self.close(key, expected if dot >= 0 else [-x for x in expected], tolerance=2e-6)
                if i:
                    self.assertGreaterEqual(sum(x*y for x, y in zip(keys[i-1], key)), math.sqrt(.5)-1e-6)
                    self.assertLessEqual((t-times[i-1])*span*(2 if mode=="loop" else 1)/seconds, 90.0001)
            else:
                self.close(key, [x+y-z for x,y,z in zip(base,position(travel,0,0),position(28,0,0))])
        return times

    def test_slide_loop_and_static_buffers(self):
        path = self.export(6, "loop")
        self.verify(path, 6, "loop", 4)
        subprocess.run([CLI, "convert", self.source.name, "static.glb"], cwd=self.root,
                       capture_output=True, timeout=180, check=True)
        static, data = glb(self.root / "static.glb")
        animated, clip = glb(path)
        self.assertFalse(static.get("animations"))
        for key in ("meshes", "materials"):
            self.assertEqual(animated[key], static[key])
        self.assertEqual(clip[:len(data)], data)

    def test_hinge_offset_and_grip(self):
        self.verify(self.export(8, "once", 2.5), 8, "once", 2.5)

    def test_rotated_bed_and_multiple_turns(self):
        spec = json.loads(self.source.read_bytes())
        spec["parts"][0].update(offset=[13, 20, 25], angles=[0, 90, 0])
        spec["parts"][7].update(lower=-290, upper=480)
        self.source.write_text(json.dumps(spec), encoding="utf-8")
        self.verify(self.export(8, "loop", 8), 8, "loop", 8, rotated=True)
        self.verify(self.export(6, "once", .1, "slider.glb"), 6, "once", .1, rotated=True)

    def test_invalid_export_preserves_files(self):
        (self.root / "keep.glb").write_bytes(b"keep")
        for args in [(0,), (1,), (16,), (6, "invalid"), (6, "loop", .09), (8, "once", 121),
                     (6, "once", "nan"), (8, "loop", 3, "bad.stl"), (6, "once", 2, "keep.glb")]:
            with self.subTest(args=args):
                self.export(*args, success=False)

    def test_blender_playback(self):
        if not BLENDER:
            self.skipTest("Pass --blender PATH to evaluate imported action frames.")
        for joint in (6, 8):
            path = self.export(joint, "loop", 4, f"clip{joint}.glb")
            times = self.verify(path, joint, "loop", 4)
            # Blender's component interpolation agrees with SLERP at keys and half steps.
            samples = sorted(times + [(a+b)/2 for a,b in zip(times,times[1:])])
            p = subprocess.run([BLENDER, "--background", "--factory-startup", "--disable-autoexec",
                                "--python-exit-code", "1", "--python", Path(__file__).parent/"blender/check_motion.py",
                                "--", path, json.dumps(samples)], capture_output=True, timeout=180)
            self.assertEqual(p.returncode, 0, (p.stdout+p.stderr)[-1500:])
            marker = next(line for line in p.stdout.splitlines() if line.startswith(b"ZERIX_FRAMES "))
            frames = json.loads(marker.split(b" ", 1)[1])
            self.assertEqual(len(frames), len(samples))
            for t, frame in zip(samples, frames):
                fraction = 1-abs(t/2-1)
                expected = stage_centers(110*fraction, 42) if joint==6 else stage_centers(28,-40+170*fraction)
                self.assertEqual(len(frame), 15)
                for part, center in expected.items():
                    self.close(frame[str(part)], center, tolerance=.002)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--blender", type=Path)
    options = parser.parse_args()
    CLI = options.executable.resolve(strict=True)
    BLENDER = options.blender.resolve(strict=True) if options.blender else None
    unittest.main(argv=[__file__], verbosity=2)
