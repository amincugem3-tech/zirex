"""Integration checks for native sheet persistence, parametric edits and unfolding."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "services" / "ai"))
sys.dont_write_bytecode = True
from zerix_ai import Zerix, ZerixError


class SheetTools(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Zerix ورق ")
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.z = Zerix(self.folder, agent=AGENT)
        self.read = Zerix(self.folder, agent=AGENT, read_only=True)
        self.stock = self.z.call("zerix_sample", {"name": "sheet", "output": "base.zasm"})
        self.ref = {"input": "base.zasm", "id": 1, "expectedSha256": self.stock["sha256"]}

    def cli(self, *args):
        p = subprocess.run([CLI, "assembly", *args], cwd=self.folder, capture_output=True, timeout=100)
        self.assertEqual(p.returncode, 0, (p.stderr, p.stdout))
        return json.loads(p.stdout)

    def test_roundtrip_and_section(self):
        shape = dict(kind="Sheet", length=26, width=42, height=2.5, kFactor=.32, bends=[
            dict(angle=66, radius=4, length=25), dict(angle=-82.5, radius=3, length=34)])
        model = self.z.call("zerix_design", {"parts": [{"shape": shape}], "output": "part.zasm"})
        self.assertEqual(model["solids"], 1)
        source = {"input": "part.zasm", "id": 1}
        definition = self.read.call("zerix_definition", source)
        self.assertEqual(definition["parts"][0]["shape"], shape)
        report = self.read.call("zerix_unfold", source)
        self.assertAlmostEqual(report["flatLengthMm"], 85+math.radians(66)*4.8+math.radians(82.5)*3.8)
        section = self.read.call("zerix_section", dict(source, axis="Y", offsetMm=0))
        mid = 85 + math.radians(66)*5.25 + math.radians(82.5)*4.25
        self.assertAlmostEqual(section["areaMm2"], mid*2.5, places=5)
        self.assertAlmostEqual(model["volumeSumMm3"], mid*2.5*42, places=5)
        self.assertAlmostEqual(section["perimeterMm"], 2*(mid+2.5), places=5)
        self.assertEqual(report["bends"], self.cli("unfold", "part.zasm", "1")["bends"])

    def test_calibration_changes_flat_only(self):
        for k in (0., .35, .5):
            blank = 156+2*math.pi*(4+2*k)
            fit = self.read.call("zerix_calibrate", dict(self.ref, blankLengthMm=blank))
            self.assertAlmostEqual(fit["kFactor"], k)
            self.assertAlmostEqual(fit["flatLengthMm"], blank)
            self.assertEqual(fit["previousKFactor"], .42)
            self.assertAlmostEqual(self.cli("calibrate", "base.zasm", "1", str(blank))["kFactor"], k)
        change = self.z.call("zerix_edit", {"input": "base.zasm", "output": "half.zasm",
                                          "parts": [{"id": 1, "shape": {"kFactor": .5}}]})
        metrics = self.read.call("zerix_unfold", {"input": "half.zasm", "id": 1})
        self.assertAlmostEqual(change["massG"], self.stock["massG"])
        self.assertAlmostEqual(metrics["blankMassG"], change["massG"])
        self.assertGreater(metrics["flatLengthMm"], self.read.call("zerix_unfold", self.ref)["flatLengthMm"])
        diff = self.read.call("zerix_compare", {"input": "base.zasm", "candidate": "half.zasm"})
        self.assertIn("K-factor", diff["changes"][0]["change"])
        self.assertNotIn("Geometry", diff["changes"][0]["change"])
        for length in (10, 200):
            with self.assertRaises(ZerixError):
                self.read.call("zerix_calibrate", dict(self.ref, blankLengthMm=length))

    def test_bindings_and_formats(self):
        self.z.call("zerix_configure", {"input": "base.zasm", "output": "thicker.zasm",
            "parameters": [{"name": "stock", "value": 3}],
            "bindings": [{"id": 1, "field": name, "expression": expr}
                         for name, expr in [("length","stock + 19"), ("height","stock"), ("width","stock * 16")]]})
        update = self.cli("configure", "thicker.zasm", "stock", "2.5", "updated.zasm")
        ref = dict(input="updated.zasm", id=1)
        sheet = self.read.call("zerix_unfold", ref)
        self.assertEqual((sheet["firstStraightMm"], sheet["widthMm"], sheet["thicknessMm"]), (21.5,40,2.5))
        self.assertAlmostEqual(sheet["flatLengthMm"], 155.5+2*math.pi*(4+.42*2.5))
        self.assertEqual(sheet["bends"], update["parts"][0]["sheet"]["bends"])
        for ext, mime in [("dxf","image/vnd.dxf"), ("svg","image/svg+xml"), ("csv","text/csv")]:
            name = "ورق." + ext
            args = dict(ref, output=name)
            result = self.z.call("zerix_unfold_export", args)
            self.assertEqual(result["mimeType"], mime)
            with self.assertRaises(ZerixError):
                self.z.call("zerix_unfold_export", args)
            self.assertEqual(hashlib.sha256((self.folder/name).read_bytes()).hexdigest(), result["sha256"])

    def test_invalid_folds_and_stale_state(self):
        for fields in ({"bends": []}, {"bends": [{"angle": 45, "length": 10}]},
                       {"bends": [{"angle": 0, "radius": 4, "length": 10}]},
                       {"bends": [{"angle": 90, "radius": 4, "length": 22}]*4},
                       {"height": 101}, {"kFactor": .55}, {"kind":"Plate", "kFactor": .1}):
            with self.assertRaises(ZerixError):
                self.z.call("zerix_edit", {"input": "base.zasm", "output": "bad.zasm",
                                          "parts": [{"id": 1, "shape": fields}]})
            self.assertFalse((self.folder/"bad.zasm").exists())
        with self.assertRaises(ZerixError):
            self.z.call("zerix_unfold_export", dict(self.ref, expectedSha256="0"*64, output="stale.dxf"))
        with self.assertRaises(ZerixError):
            self.read.call("zerix_unfold_export", dict(self.ref, output="blocked.csv"))
        self.assertEqual(list(self.folder.iterdir()), [self.folder/"base.zasm"])

    def test_schema_version(self):
        doc = json.loads((self.folder/"base.zasm").read_bytes())
        self.assertEqual(doc["schema"], "zirex.assembly/4")
        for version in (1, 2, 3):
            previous = dict(doc, schema="zirex.assembly/" + str(version))
            if version == 1:
                del previous["parameters"]
            (self.folder/"wrong.zasm").write_text(json.dumps(previous), encoding="utf-8")
            with self.assertRaises(ZerixError):
                self.read.call("zerix_inspect", {"input": "wrong.zasm"})
        del doc["parts"][0]["shape"]["bends"][0]["radius"]
        (self.folder/"wrong.zasm").write_text(json.dumps(doc), encoding="utf-8")
        with self.assertRaises(ZerixError):
            self.read.call("zerix_inspect", {"input": "wrong.zasm"})
        self.z.call("zerix_edit", {"input":"base.zasm", "output":"plain.zasm",
                                  "parts":[{"id":1, "shape":{"kind":"Plate"}}]})
        self.assertEqual(json.loads((self.folder/"plain.zasm").read_bytes())["schema"], "zirex.assembly/1")

    def test_batch(self):
        job = (ROOT / "examples/sheet-job.json").read_bytes()
        p = subprocess.run([AGENT, "--workspace", self.folder, "batch"], input=job,
                           capture_output=True, timeout=180)
        self.assertEqual(p.returncode, 0, p.stdout[-500:])
        steps = [s["result"] for s in json.loads(p.stdout)["steps"]]
        self.assertEqual(len(steps), 10)
        self.assertAlmostEqual(steps[2]["kFactor"], steps[5]["kFactor"])
        self.assertAlmostEqual(steps[6]["flatLengthMm"], 185.5)
        solid = self.read.call("zerix_inspect", {"input":"rail.step"})
        self.assertEqual(solid["solids"], 1)
        self.assertAlmostEqual(solid["volumeMm3"], 55*steps[8]["areaMm2"], places=4)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path)
    parser.add_argument("cli", type=Path)
    options = parser.parse_args()
    AGENT = options.agent.resolve(strict=True)
    CLI = options.cli.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
