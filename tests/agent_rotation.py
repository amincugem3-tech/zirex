"""Check rigid rotations through real agent preview and publication calls."""
import hashlib
import itertools
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest


def around(point, pivot, axis, degrees):
    """Rotate in one of the three coordinate planes (independent of CAD math)."""
    result = list(point)
    i, j = (axis + 1) % 3, (axis + 2) % 3
    a, b = point[i] - pivot[i], point[j] - pivot[j]
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    result[i] = pivot[i] + c*a - s*b
    result[j] = pivot[j] + s*a + c*b
    return result


class Rotation(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix rotation ")
        cls.addClassCleanup(tmp.cleanup)
        cls.root = Path(tmp.name)
        cls.source = cls.root / "مونتاژ.zasm"
        # Base's axes in world coordinates are +Y, -X, +Z. After the 90°
        # hinge, the child basis becomes +Y, +Z, +X. Its Top is the pivot.
        cls.initial = cls.call("design", output=cls.source.name, parts=[
            {"shape": {"kind": "Plate", "height": 10}, "offset": [40, 17, -4], "angles": [0, 0, 90]},
            {"shape": {"kind": "Plate", "height": 10}, "parentId": 1, "mate": "Hinge",
             "source": "Top", "target": "Top", "axis": "X", "travel": 90, "offset": [4, -2, 7]},
            {"shape": {"kind": "Cylinder"}, "parentId": 2, "mate": "Slider",
             "axis": "Y", "upper": 10, "travel": 5, "offset": [3, 4, 1]},
            {"shape": {"kind": "Bolt"}, "parentId": 1, "mate": "Stack", "offset": [3, 7, 0]},
        ])
        cls.original = cls.source.read_bytes()

    @classmethod
    def call(cls, name, *, read=False, error=False, **args):
        cmd = [AGENT, "--workspace", cls.root]
        if read:
            cmd.append("--read-only")
        result = subprocess.run(cmd + ["call", "zerix_" + name], input=json.dumps(args).encode(),
                                capture_output=True, timeout=180)
        data = json.loads(result.stdout)
        if result.returncode != int(error) or data["ok"] == error:
            raise AssertionError((name, result.returncode, str(data)[:500]))
        return data

    def tearDown(self):
        self.assertEqual(self.source.read_bytes(), self.original)

    def vector(self, actual, expected):
        self.assertEqual(len(actual), 3)
        for a, b in zip(actual, expected):
            self.assertAlmostEqual(a, b, places=7)

    def test_pivots_and_reference_frames(self):
        for frame, axis, pivot, degrees, world_axis, sign, point in [
            ("world", "Z", "attachment", 33.5, 2, 1, [42, 21, 13]),
            ("parent", "Y", "origin", -40, 0, -1, [32, 21, 13]),
            ("local", "Y", "center", 75, 2, 1, [37, 21, 13]),
            ("world", "Y", "origin", 90, 1, 1, [32, 21, 13]),
        ]:
            with self.subTest(frame=frame, axis=axis, pivot=pivot):
                rotation = dict(id=2, frame=frame, axis=axis, pivot=pivot, degrees=degrees)
                request = dict(input=self.source.name, rotation=rotation)
                preview = self.call("definition", read=True, id=2, **request)
                self.assertEqual(preview["inputSha256"], hashlib.sha256(self.original).hexdigest())
                self.assertEqual(preview["parts"][0]["angles"], [0, 0, 0])
                report = preview["rotation"]
                self.assertEqual(report["movedIds"], [2, 3])
                self.vector(report["worldPivotMm"], point)
                self.vector(report["worldAxis"], [sign if k == world_axis else 0 for k in range(3)])
                output = f"{frame}-{pivot}.zasm"
                saved = self.call("edit", output=output, expectedSha256=preview["inputSha256"], **request)
                self.assertEqual(saved["rotation"], report)
                self.assertAlmostEqual(saved["massG"], self.initial["massG"], places=8)
                for old, new in zip(self.initial["parts"], saved["parts"]):
                    origin = old["originMm"]
                    if old["id"] in [2, 3]:
                        origin = around(origin, point, world_axis, sign*degrees)
                    self.vector(new["originMm"], origin)
                    if "travel" in old:
                        self.assertEqual(new["travel"], old["travel"])
                prior = json.loads(self.original)
                modified = json.loads((self.root / output).read_bytes())
                for key in ["angles", "offset"]:
                    prior["parts"][1].pop(key)
                    modified["parts"][1].pop(key)
                self.assertEqual(prior, modified)
                if pivot == "attachment":
                    self.vector(report["parentOffsetMm"], [4, -2, 7])
                self.call("edit", output=output, error=True, **request)

    def test_slider_on_oblique_parent(self):
        angles = [21.5, -13, 58]
        source = self.call("design", output="rail.zasm", parts=[
            {"shape": {"kind": "Plate"}, "angles": angles},
            {"shape": {"kind": "Plate"}, "angles": [-37, 18, 10], "parentId": 1,
             "mate": "Slider", "source": "Top", "target": "Origin", "offset": [3, -4, 9],
             "axis": "Y", "upper": 15, "travel": 7},
            {"shape": {"kind": "Bolt"}, "parentId": 2, "mate": "Stack", "offset": [10, 5, 0]},
        ])
        # Travel adds 7 mm along the rail's own Y before the parent turns.
        point = [3, 3, 9]
        for axis, value in enumerate(angles):
            point = around(point, [0, 0, 0], axis, value)
        result = self.call("edit", input="rail.zasm", output="tilted.zasm",
                           rotation=dict(id=2, axis="Z", degrees=-51))
        self.vector(result["rotation"]["worldPivotMm"], point)
        self.assertEqual(result["rotation"]["movedIds"], [2, 3])
        self.assertEqual(result["rotation"]["parentOffsetMm"], [3, -4, 9])
        self.assertEqual(result["parts"][1]["travel"], 7)
        for old, new in zip(source["parts"][1:], result["parts"][1:]):
            self.vector(new["originMm"], around(old["originMm"], point, 2, -51))

    def test_gimbal_lock_and_turn_in_place(self):
        for pitch in [-90, 90, 89.999999, 450]:
            with self.subTest(pitch=pitch):
                # The root's initial local Y is world -X. Its own origin never moves.
                report = self.call("edit", input=self.source.name, output=f"pitch{pitch}.zasm",
                                   rotation=dict(id=1, frame="local", axis="Y", degrees=pitch))
                summary = report["rotation"]
                self.assertEqual(summary["movedIds"], [1, 2, 3, 4])
                self.assertEqual(summary["pivot"], "attachment")
                self.vector(summary["worldDeltaMm"], [0, 0, 0])
                for old, new in zip(self.initial["parts"], report["parts"]):
                    self.vector(new["originMm"], around(old["originMm"], [40, 17, -4], 0, -pitch))

    def test_defaults_and_linked_dimensions(self):
        base = Path(__file__).resolve().parents[1] / "examples/parameters.zasm"
        (self.root / base.name).write_bytes(base.read_bytes())
        result = self.call("edit", input=base.name, output="turned.zasm",
                           rotation=dict(id=1, axis="Z", degrees=45))
        prior = json.loads(base.read_bytes())
        self.assertEqual(result["rotation"]["frame"], "world")
        self.assertEqual(result["parameters"], prior["parameters"])
        self.assertEqual(result["parts"][0]["bindings"], prior["parts"][0]["bindings"])

    def mesh_points(self, filename):
        """Decode the static GLB exporter's Y-up metres as Z-up millimetres."""
        data = (self.root / filename).read_bytes()
        header, version, size, length, chunk_type = struct.unpack_from("<4sIII4s", data)
        self.assertEqual((header, version, size, chunk_type), (b"glTF", 2, len(data), b"JSON"))
        doc = json.loads(data[20:20+length])
        buf = memoryview(data)[28+length:]
        self.assertEqual(len(doc["nodes"]), 15)
        for node in doc["nodes"]:
            primitive = doc["meshes"][node["mesh"]]["primitives"][0]
            pos = doc["accessors"][primitive["attributes"]["POSITION"]]
            self.assertEqual((pos["type"], pos["componentType"]), ("VEC3", 5126))
            view = doc["bufferViews"][pos["bufferView"]]
            start = view.get("byteOffset", 0) + pos.get("byteOffset", 0)
            points = []
            for idx in range(pos["count"]):
                raw = struct.unpack_from("<fff", buf, start + idx*view.get("byteStride", 12))
                x, z, neg_y = [(v+t)*1000 for v, t in zip(raw, node["translation"])]
                points.append([x, -neg_y, z])
            yield points

    def compare_positions(self, expected, actual, component):
        # OCCT may enumerate the same face vertices in a different order on
        # another platform. Consume each expected vertex exactly once. Search
        # neighboring bins so that a rounding boundary cannot split a match.
        tolerance = 0.0001  # mm for this fixture
        def cell(point):
            return tuple(math.floor(v/tolerance) for v in point)

        bins = {}
        for point in expected:
            bins.setdefault(cell(point), []).append(point)
        offsets = list(itertools.product((0, -1, 1), repeat=3))
        for point in actual:
            x, y, z = cell(point)
            for dx, dy, dz in offsets:
                key = (x+dx, y+dy, z+dz)
                candidates = bins.get(key)
                if candidates:
                    match = min(candidates, key=lambda p: math.dist(p, point))
                    if math.dist(match, point) < tolerance:
                        candidates.remove(match)
                        if not candidates:
                            del bins[key]
                        break
            else:
                self.fail(f"Component {component} has an unexpected vertex at {point}")
        self.assertEqual(len(bins), 0, component)

    def test_stage_export(self):
        job = Path(__file__).resolve().parents[1] / "examples/rotate-job.json"
        result = subprocess.run([AGENT, "--workspace", self.root, "batch"],
                                input=job.read_bytes(), capture_output=True, timeout=180, check=True)
        report = json.loads(result.stdout)
        self.assertTrue(report["ok"])
        before, preview, after, _, _ = [step["result"] for step in report["steps"]]
        self.assertEqual(preview["rotation"], after["rotation"])
        self.assertEqual(after["rotation"]["movedIds"], [8, 9, 10, 11])
        self.vector(after["rotation"]["worldPivotMm"], [-20, -10, 33])
        self.assertAlmostEqual(before["massG"], after["massG"], places=6)

        step = self.call("inspect", input="rotated.step", read=True)
        self.assertTrue(step["geometryValid"])
        self.assertEqual(step["solids"], 15)
        self.assertTrue(math.isclose(step["volumeMm3"], sum(p["volumeMm3"] for p in before["parts"]),
                                     rel_tol=1e-8))
        self.call("convert", input="stage.zasm", output="original.glb")
        for index, (prior, current) in enumerate(zip(self.mesh_points("original.glb"),
                                                      self.mesh_points("rotated.glb")), 1):
            self.assertEqual(len(prior), len(current))
            self.assertTrue(prior)
            if 8 <= index <= 11:
                prior = [around(p, [-20, -10, 33], 2, -45) for p in prior]
            self.compare_positions(prior, current, index)

    def test_rejections_do_not_write(self):
        rotation = dict(id=2, axis="Y", degrees=10)
        request = dict(input=self.source.name, rotation=rotation)
        output = "rejected.zasm"
        self.call("definition", error=True, id=1, **request)
        mixed = dict(translation=dict(id=2, deltaMm=[1, 2, 3]))
        self.call("definition", error=True, **mixed, **request)
        self.call("edit", error=True, output=output, read=True, **request)
        for change in (mixed, {"title": "new"}, {"remove": [1]}, {"parts": [{"id": 1, "name": "other"}]},
                       {"expectedSha256": "0"*64}):
            self.call("edit", error=True, output=output, **change, **request)
        for patch in ({"id": 5}, {"frame": "global"}, {"axis": "A"}, {"pivot": "wrong"},
                      {"degrees": 0}, {"degrees": -720}, {"degrees": 1e7}):
            self.call("edit", error=True, input=self.source.name, output=output, rotation={**rotation, **patch})
        self.assertFalse((self.root / output).exists())


if __name__ == "__main__":
    AGENT = sys.argv.pop(1)
    unittest.main()
