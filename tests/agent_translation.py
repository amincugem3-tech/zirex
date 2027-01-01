"""Exercise the same relative parent/world move through read and publish tools."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


class Translation(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory(prefix="Zerix move ")
        cls.addClassCleanup(temp.cleanup)
        cls.root = Path(temp.name)
        cls.source = cls.root / "مفصل.zasm"
        cls.command = [AGENT, "--workspace", cls.root]
        # A rotated, translated base, a live hinge at a nonzero angle, its
        # child slider and a sibling which must stay fixed for a hinge move.
        cls.start = cls.call("design", output=cls.source.name, parts=[
            {"shape": {"kind": "Plate"}, "angles": [0, 0, 90], "offset": [40, 17, -4]},
            {"shape": {"kind": "Plate"}, "parentId": 1, "mate": "Hinge",
             "axis": "X", "travel": 90, "offset": [4, -2, 7]},
            {"shape": {"kind": "Cylinder"}, "parentId": 2, "mate": "Slider",
             "axis": "Y", "upper": 10, "travel": 5, "offset": [0, 4, 0]},
            {"shape": {"kind": "Bolt"}, "parentId": 1, "mate": "Stack"},
        ])
        cls.original = cls.source.read_bytes()

    @classmethod
    def call(cls, name, *, read=False, error=False, **args):
        cmd = cls.command + (["--read-only"] if read else []) + ["call", "zerix_" + name]
        proc = subprocess.run(cmd, input=json.dumps(args).encode(), capture_output=True, timeout=180)
        result = json.loads(proc.stdout)
        if proc.returncode != int(error) or result["ok"] == error:
            raise AssertionError((name, proc.returncode, str(result)[:500]))
        return result

    def tearDown(self):
        self.assertEqual(self.source.read_bytes(), self.original)

    def checkVector(self, actual, expected):
        self.assertEqual(len(actual), 3)
        for value, target in zip(actual, expected):
            self.assertAlmostEqual(value, target, places=9)

    def test_preview_and_export(self):
        for frame, delta, world_delta, offset in [
            ("world", [3, 2, -6], [3, 2, -6], [6, -5, 1]),
            ("parent", [3, 2, -6], [-2, 3, -6], [7, 0, 1]),
        ]:
            with self.subTest(frame=frame):
                move = {"id": 2, "frame": frame, "deltaMm": delta}
                args = dict(input=self.source.name, translation=move)
                preview = self.call("definition", read=True, id=2, **args)
                self.assertEqual(preview["parts"][0]["offset"], [4, -2, 7])
                self.assertEqual(preview["inputSha256"], hashlib.sha256(self.original).hexdigest())
                report = preview["translation"]
                self.assertEqual(report["movedIds"], [2, 3])
                self.checkVector(report["worldDeltaMm"], world_delta)
                self.checkVector(report["parentOffsetMm"], offset)
                output = frame + ".zasm"
                saved = self.call("edit", output=output, expectedSha256=preview["inputSha256"], **args)
                self.assertEqual(saved["translation"], report)
                self.assertAlmostEqual(saved["massG"], self.start["massG"], places=8)
                for part, prior in zip(saved["parts"], self.start["parts"]):
                    shift = world_delta if part["id"] in (2, 3) else [0, 0, 0]
                    for key in ("originMm", "lowMm", "highMm"):
                        self.checkVector(part[key], [n + d for n, d in zip(prior[key], shift)])
                source = json.loads(self.original)
                rebuilt = json.loads((self.root / output).read_bytes())
                self.checkVector(rebuilt["parts"][1].pop("offset"), offset)
                source["parts"][1].pop("offset")
                self.assertEqual(source, rebuilt)
                self.call("edit", output=output, error=True, **args)  # Cannot replace.

    def test_nested_frame(self):
        # Rz(90) Rx(90) maps (x,y,z) to (z,x,y). Its translation is irrelevant.
        world = self.call("definition", read=True, input=self.source.name,
                          translation={"id": 3, "deltaMm": [1, 2, 3]})["translation"]
        self.assertEqual(world["frame"], "world")
        self.checkVector(world["parentOffsetMm"], [2, 7, 1])
        parent = self.call("definition", read=True, input=self.source.name,
                           translation={"id": 3, "frame": "parent", "deltaMm": [2, 3, 1]})["translation"]
        self.checkVector(world["afterOriginMm"], parent["afterOriginMm"])
        self.assertEqual(parent["movedIds"], [3])

    def test_preserve_parameters(self):
        base = Path(__file__).resolve().parents[1] / "examples/parameters.zasm"
        (self.root / base.name).write_bytes(base.read_bytes())
        result = self.call("edit", input=base.name, output="shifted.zasm",
                           translation={"id": 1, "frame": "parent", "deltaMm": [1, 2, 3]})
        before = json.loads(base.read_bytes())
        self.assertEqual(result["parameters"], before["parameters"])
        self.assertEqual(result["parts"][0]["bindings"], before["parts"][0]["bindings"])
        self.checkVector(result["translation"]["worldDeltaMm"], [1, 2, 3])

    def test_rejections_do_not_publish(self):
        move = {"id": 2, "deltaMm": [0, 1, 0]}
        target = self.root / "reject.zasm"
        args = dict(input=self.source.name, output=target.name, translation=move)
        self.call("edit", read=True, error=True, **args)
        self.call("edit", expectedSha256="0" * 64, error=True, **args)
        self.call("definition", input=self.source.name, id=1, translation=move, read=True, error=True)
        for changes in ({"title": "other"}, {"remove": [4]}, {"parts": [{"id": 1, "offset": [0, 0, 0]}]}):
            self.call("edit", error=True, **args, **changes)
        for patch in ({"frame": "local"}, {"id": 5}, {"deltaMm": [1]}, {"deltaMm": [0, 0, 0]},
                      {"deltaMm": [0, 1000000, 0]}):
            self.call("edit", error=True, **{**args, "translation": {**move, **patch}})
        self.assertFalse(target.exists())


if __name__ == "__main__":
    AGENT = sys.argv.pop(1)
    unittest.main()
