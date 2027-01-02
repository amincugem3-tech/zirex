"""Verify world bounding-plane alignment through both agent transform paths."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from stage_export import StageExportChecks


class Alignment(StageExportChecks, unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix alignment ")
        cls.addClassCleanup(tmp.cleanup)
        cls.root = Path(tmp.name)
        cls.source = cls.root / "مونتاژ.zasm"
        # Neither parent axes nor the local shape axes coincide with the world.
        cls.initial = cls.call("design", output=cls.source.name, parts=[
            {"shape": {"kind": "Plate"}, "angles": [17, -23, 61], "offset": [40, 17, -4]},
            {"shape": {"kind": "Plate"}, "parentId": 1, "mate": "Hinge", "source": "Top",
             "axis": "X", "travel": 37, "offset": [4, -2, 7]},
            {"shape": {"kind": "Cylinder"}, "parentId": 2, "mate": "Slider",
             "axis": "Y", "upper": 10, "travel": 5, "offset": [0, 4, 0]},
            {"shape": {"kind": "Bolt"}, "parentId": 1, "mate": "Stack", "offset": [-60, 30, 0]},
        ])
        cls.original = cls.source.read_bytes()

    @classmethod
    def call(cls, tool, *, read=False, error=False, **args):
        command = [AGENT, "--workspace", cls.root]
        if read:
            command.append("--read-only")
        proc = subprocess.run(command + ["call", "zerix_" + tool], input=json.dumps(args).encode(),
                              capture_output=True, timeout=180)
        data = json.loads(proc.stdout)
        if proc.returncode != int(error) or data["ok"] == error:
            raise AssertionError((tool, proc.returncode, str(data)[:500]))
        return data

    def tearDown(self):
        self.assertEqual(self.source.read_bytes(), self.original)

    def vector(self, actual, expected):
        self.assertEqual(len(actual), 3)
        for measured, value in zip(actual, expected):
            self.assertAlmostEqual(measured, value, places=7)

    def test_three_world_planes_and_descendant(self):
        rules = dict(id=2, targetId=4,
                     X=dict(source="min", target="max", gapMm=4.25),
                     Y=dict(source="center", target="center"),
                     Z=dict(source="max", target="min", gapMm=-1.5))
        preview = self.call("definition", read=True, input=self.source.name, id=2, alignment=rules)
        self.assertEqual(preview["inputSha256"], hashlib.sha256(self.original).hexdigest())
        self.assertEqual(preview["parts"][0]["offset"], [4, -2, 7])
        report = preview["alignment"]
        self.assertEqual(report["movedIds"], [2, 3])
        self.assertFalse(report["alreadyAligned"])
        source, target = self.initial["parts"][1], self.initial["parts"][3]
        delta = [target["highMm"][0] + 4.25 - source["lowMm"][0],
                 (target["lowMm"][1]+target["highMm"][1]-source["highMm"][1]-source["lowMm"][1])/2,
                 target["lowMm"][2] - 1.5 - source["highMm"][2]]
        self.vector(report["worldDeltaMm"], delta)
        for axis, gap in zip("XYZ", [4.25, 0, -1.5]):
            row = report[axis]
            self.assertEqual(row["gapMm"], gap)
            self.assertAlmostEqual(row["actualGapMm"], gap)
            self.assertAlmostEqual(row["afterSourceMm"] - row["targetMm"], gap)
        after = self.call("edit", input=self.source.name, output="oblique.zasm",
                          alignment=rules, expectedSha256=preview["inputSha256"])
        self.assertEqual(after["alignment"], report)
        self.assertAlmostEqual(after["massG"], self.initial["massG"])
        for old, new in zip(self.initial["parts"], after["parts"]):
            shift = delta if old["id"] in (2, 3) else [0, 0, 0]
            for key in ["originMm", "lowMm", "highMm"]:
                self.vector(new[key], [a+b for a, b in zip(old[key], shift)])
        prior = json.loads(self.original)
        output = json.loads((self.root / "oblique.zasm").read_bytes())
        # Joint travel, references, shapes and all other fields must survive.
        prior["parts"][1].pop("offset")
        self.vector(output["parts"][1].pop("offset"), report["parentOffsetMm"])
        self.assertEqual(prior, output)
        repeat = self.call("definition", input="oblique.zasm", alignment=rules)["alignment"]
        self.assertTrue(repeat["alreadyAligned"])
        self.assertEqual(repeat["movedIds"], [])
        self.assertEqual(repeat["worldDeltaMm"], [0, 0, 0])
        self.call("edit", input="oblique.zasm", output="noop.zasm", alignment=rules, error=True)
        self.assertFalse((self.root / "noop.zasm").exists())

    def test_single_axis_and_reference_parent(self):
        alignment = dict(id=3, targetId=2, Z=dict(source="min", target="max", gapMm=6))
        after = self.call("edit", input=self.source.name, output="slider.zasm", alignment=alignment)
        report = after["alignment"]
        self.assertEqual(report["movedIds"], [3])
        self.assertNotIn("X", report)
        self.assertNotIn("Y", report)
        before = self.initial["parts"][2]
        reference = self.initial["parts"][1]
        expected = reference["highMm"][2] + 6 - before["lowMm"][2]
        self.vector(report["worldDeltaMm"], [0, 0, expected])
        self.assertEqual(after["parts"][2]["travel"], before["travel"])

    def test_linear_stage(self):
        job = Path(__file__).resolve().parents[1] / "examples/align-job.json"
        result = subprocess.run([AGENT, "--workspace", self.root, "batch"],
                                input=job.read_bytes(), capture_output=True, timeout=180, check=True)
        report = json.loads(result.stdout)
        self.assertTrue(report["ok"])
        before, preview, after, _, _ = [step["result"] for step in report["steps"]]
        self.assertEqual(preview["alignment"], after["alignment"])
        self.assertEqual(after["alignment"]["X"]["actualGapMm"], -12)
        self.assertEqual(after["alignment"]["worldDeltaMm"], [60, 0, 0])
        self.assertEqual(after["alignment"]["movedIds"], [6, 7, 8, 9, 10, 11])
        self.assertEqual(after["parts"][5]["travel"], 28)
        self.assertEqual(after["parts"][4]["lowMm"][0] - after["parts"][5]["highMm"][0], 12)

        def expected(index, point):
            x, y, z = point
            return [x+60, y, z] if 6 <= index <= 11 else point

        self.verify_stage(before, after, "aligned", expected)

    def test_rejections_do_not_publish(self):
        rule = dict(source="min", target="max")
        alignment = dict(id=2, targetId=4, X=rule)
        args = dict(input=self.source.name, alignment=alignment)
        self.call("definition", error=True, id=1, **args)
        self.call("definition", error=True, input=self.source.name, alignment=dict(id=2, targetId=1))
        output = "rejected.zasm"
        self.call("edit", error=True, output=output, read=True, **args)
        for extra in ({"translation": dict(id=2, deltaMm=[1, 0, 0])},
                      {"rotation": dict(id=2, axis="Z", degrees=10)},
                      {"title": "mixed"}, {"parts": [{"id": 2, "name": "mixed"}]},
                      {"remove": [3]}, {"expectedSha256": "0"*64}):
            self.call("edit", error=True, output=output, **args, **extra)
        for patch in ({"targetId": 2}, {"targetId": 3}, {"id": 1, "targetId": 3},
                      {"targetId": 5}, {"id": 5}, {"X": {"source": "max"}},
                      {"X": {**rule, "target": "high"}}, {"X": {**rule, "gapMm": 1e7}},
                      {"Y": {"source": "min", "target": "center", "gapMm": "bad"}}):
            self.call("edit", input=self.source.name, alignment={**alignment, **patch},
                      output=output, error=True)
        self.assertFalse((self.root / output).exists())

    def test_offset_limit(self):
        self.call("design", output="limit.zasm", parts=[
            {"shape": {"kind": "Cylinder"}}, {"shape": {"kind": "Cylinder"}, "offset": [1, 0, 0]}])
        alignment = dict(id=1, targetId=2, X=dict(source="center", target="center", gapMm=1e6))
        self.call("edit", input="limit.zasm", output="overflow.zasm", alignment=alignment, error=True)
        self.assertFalse((self.root / "overflow.zasm").exists())


if __name__ == "__main__":
    AGENT = sys.argv.pop(1)
    unittest.main()
