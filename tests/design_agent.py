"""Contract checks for the native Zerix design tools. Pass the zerix-agent path."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


EXAMPLES = Path(__file__).resolve().parents[1] / "examples"


def stock(kind="Plate", **shape):
    return {"shape": {"kind": kind, **shape}}


class AgentDesign(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix design ")
        self.addCleanup(tmp.cleanup)
        self.workspace = Path(tmp.name)

    def call(self, operation, *, success=True, **args):
        process = subprocess.run(
            [AGENT, "--workspace", str(self.workspace), "call", "zerix_" + operation],
            input=json.dumps(args, ensure_ascii=False).encode(), cwd=self.workspace,
            capture_output=True, timeout=120)
        output = json.loads(process.stdout)
        self.assertEqual(process.returncode == 0, success, (operation, output, process.stderr[:200]))
        self.assertIs(output["ok"], success)
        if not success:
            self.assertTrue(output["error"])
        return output

    def test_build_every_catalog_preset(self):
        catalog = self.call("catalog")
        presets = catalog["presets"]
        self.assertEqual({p["shape"]["kind"] for p in presets}, {
            "Plate", "Cylinder", "Flange", "Bolt", "Nut", "Gear", "Sketch", "Shaft", "Lathe", "Loft", "Sheet"})
        model = self.call("design", output="stock.zasm", parts=presets)
        self.assertEqual(model["solids"], len(presets))
        saved = self.call("definition", input="stock.zasm")
        for expected, row in zip(presets, saved["parts"]):
            self.assertEqual(expected["shape"], row["shape"])
            self.assertEqual(expected["rgb"], row["rgb"])
            self.assertEqual(expected["density"], row["density"])

    def test_nested_joints_and_anchor_numbers(self):
        parts = [
            stock(height=8, count=3, diameter=6, pitch=18),
            dict(stock("Cylinder", length=12, bore=0, height=10), parentId=1,
                 mate="Slider", target="HoleTop", hole=3, axis="X", travel=7),
            dict(stock(length=30, width=12, height=4, fillet=0, count=2, diameter=4, pitch=20),
                 parentId=2, mate="Hinge", source="Hole", sourceHole=1, travel=90)
        ]
        model = self.call("design", title="حرکت", output="حرکت.zasm", parts=parts)
        _, slider, hinge = model["parts"]
        self.assertEqual((slider["hole"], hinge["sourceHole"]), (3, 1))
        self.assertEqual((slider["mate"], hinge["mate"]), ("Slider", "Hinge"))
        for got, want in zip(hinge["originMm"], [25, 10, 18]):
            self.assertAlmostEqual(got, want, places=5)
        saved = self.call("definition", input="حرکت.zasm", id=3)
        self.assertEqual(len(saved["parts"]), 1)
        self.assertEqual(saved["parts"][0]["sourceHole"], 1)
        self.assertEqual(saved["parts"][0]["parentId"], 2)

    def test_solved_profile_and_constraint_updates(self):
        points = [[0, 0], [30, 0], [30, 10], [0, 10]]
        rules = [dict(rule="FixX", a=1, b=1, value=0), dict(rule="FixY", a=1, b=1, value=0),
                 dict(rule="DeltaX", a=1, b=2, value=40), dict(rule="DeltaY", a=1, b=4, value=10),
                 dict(rule="Horizontal", a=1, b=2), dict(rule="Vertical", a=2, b=3),
                 dict(rule="Horizontal", a=3, b=4), dict(rule="Vertical", a=4, b=1)]
        part = stock("Sketch", points=points, constraints=rules, height=6)
        model = self.call("design", output="sketch.zasm", parts=[part])
        row = model["parts"][0]
        self.assertAlmostEqual(row["volumeMm3"], 2400)
        self.assertEqual(row["constraints"][2], rules[2])
        self.assertEqual(row["dof"], 0)
        rules[2]["value"] = 60
        edited = self.call("edit", input="sketch.zasm", output="long.zasm",
                           parts=[{"id": 1, "shape": {"constraints": rules}}])
        self.assertAlmostEqual(edited["volumeSumMm3"], 3600)
        definition = self.call("definition", input="long.zasm")
        self.assertEqual(definition["parts"][0]["shape"]["constraints"][2], rules[2])

    def test_transactional_removal_and_remapping(self):
        self.call("design", output="v1.zasm", parts=[
            stock(), stock(height=7), dict(stock("Nut"), parentId=2, mate="Stack")])
        original = (self.workspace / "v1.zasm").read_bytes()
        for patch in ({"remove": [2]}, {"parts": [{"id": 2, "density": 1}], "remove": [2]},
                      {"remove": [1, 1]}, {"parts": [{"id": 2, "parentId": 2}]},
                      {"parts": [{"id": 1, "name": "a"}, {"id": 1, "name": "b"}]}):
            self.call("edit", input="v1.zasm", output="failed.zasm", success=False, **patch)
            self.assertFalse((self.workspace / "failed.zasm").exists())
        edited = self.call("edit", input="v1.zasm", output="v2.zasm", remove=[1],
                           parts=[{"id": 2, "shape": {"height": 14}, "rgb": "de7733"},
                                  dict(stock("Bolt"), parentId=2, mate="Stack")])
        self.assertEqual([x["parentId"] for x in edited["parts"]], [0, 1, 1])
        self.assertAlmostEqual(edited["parts"][1]["originMm"][2], 14, places=5)
        self.assertEqual((self.workspace / "v1.zasm").read_bytes(), original)
        self.assertEqual(self.call("definition", input="v2.zasm", id=1)["parts"][0]["rgb"], "de7733")

    def test_embedded_imports_and_private_payload(self):
        for file in ("mount.step", "mount.zirex"):
            shutil.copyfile(EXAMPLES / file, self.workspace / file)
        parts = [{"import": "mount.step"}, {"import": "mount.zirex"}]
        model = self.call("design", output="mixed.zasm", parts=parts)
        self.assertAlmostEqual(model["parts"][0]["volumeMm3"], model["parts"][1]["volumeMm3"], places=3)
        for file in ("mount.step", "mount.zirex"):
            (self.workspace / file).unlink()
        info = self.call("definition", input="mixed.zasm")
        self.assertEqual(info["parts"][0]["shape"], {"kind": "STEP"})
        self.assertNotIn("step", info["parts"][0])
        self.assertLess(len(json.dumps(info)), 3000)
        revised = self.call("edit", input="mixed.zasm", output="moved.zasm",
                            parts=[{"id": 1, "offset": [50, 0, 0]}])
        self.assertAlmostEqual(revised["volumeSumMm3"], model["volumeSumMm3"])
        copied = self.call("edit", input="moved.zasm", output="cloned.zasm",
                           parts=[{"copyId": 1, "name": "Duplicate", "offset": [250, 0, 0]}])
        self.assertEqual(copied["parts"][2]["type"], "STEP")
        self.assertEqual(copied["parts"][0]["originMm"], [50, 0, 0])
        self.assertEqual(copied["parts"][2]["originMm"], [250, 0, 0])
        self.assertAlmostEqual(copied["parts"][0]["volumeMm3"], copied["parts"][2]["volumeMm3"])

    def test_strict_design_failures_publish_nothing(self):
        for row in (stock("Cylinder", width=1), stock("Cube"), stock(lenght=30),
                    stock(count=1.5), dict(stock(), travel=5), dict(stock(), parentId=1),
                    dict(stock(), offset=[5, 6]), dict(stock(), rgb="FF010X"),
                    {"copyId": 1}, {"import": "../away.step"}, {"import": "sample.zasm"}, {"shape": {}},
                    stock("Sketch", points=[[0, 0], [1, 1], [1, 0]],
                          constraints=[dict(rule="Length", a=0, b=1, value=4)])):
            with self.subTest(row=row):
                self.call("design", output="invalid.zasm", parts=[row], success=False)
                self.assertFalse((self.workspace / "invalid.zasm").exists())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path)
    AGENT = parser.parse_args().agent.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
