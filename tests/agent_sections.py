"""Check section reports against analytic sections, CLI, imported STEP and live file contracts."""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
LOW = 120 * 78 - 4 * math.pi * 4**2 - (36 * 12 + math.pi * 6**2)
HIGH = 120 * 78 - 4 * math.pi * 4**2 - 72 * 44


class Sections(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Zerix sections ")
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.command = [AGENT, "--workspace", self.folder]
        shutil.copyfile(ROOT / "examples/machining.zasm", self.folder / "stock.zasm")

    def call(self, operation="section", *, error=False, read=False, **args):
        cmd = self.command + (["--read-only"] if read else [])
        args.setdefault("input", "stock.zasm")
        args.setdefault("axis", "Z")
        p = subprocess.run(cmd + ["call", "zerix_" + operation], input=json.dumps(args).encode(),
                           capture_output=True, timeout=240)
        value = json.loads(p.stdout)
        self.assertEqual(p.returncode, int(error), value)
        self.assertIs(value["ok"], not error)
        if error:
            self.assertTrue(value["error"])
        else:
            raw = (self.folder / args["input"]).read_bytes()
            self.assertEqual(hashlib.sha256(raw).hexdigest(), value["inputSha256"])
            if "output" in args:
                raw = (self.folder / args["output"]).read_bytes()
                self.assertEqual(hashlib.sha256(raw).hexdigest(), value["sha256"])
        return value

    def test_scopes_and_plane(self):
        whole = self.call(offsetMm=8, read=True)
        self.assertEqual(whole["components"], 5)
        self.assertAlmostEqual(whole["areaMm2"], LOW + 4 * math.pi * 9, places=5)
        self.assertEqual(whole["selectedId"], 0)
        self.assertNotIn("contours", whole["parts"][0])
        part = self.call(offsetMm=8, id=1, contours=True, read=True, expectedSha256=whole["inputSha256"])
        self.assertAlmostEqual(part["areaMm2"], LOW, places=5)
        loops = part["parts"][0]["contours"]
        self.assertEqual(len(loops), 6)
        self.assertEqual(sum(loop["hole"] for loop in loops), 5)
        edges = [edge for loop in loops for edge in loop["edges"]]
        arcs = [e for e in edges if e["type"] == "arc"]
        self.assertEqual(len(arcs), 2)
        for arc in arcs:
            self.assertAlmostEqual(arc["sweepDeg"], -180)
            self.assertAlmostEqual(arc["radius"], 6)
        self.assertEqual(sum(e["type"] == "circle" for e in edges), 4)
        self.assertAlmostEqual(part["iMinMm4"], part["iUUMm4"], places=5)
        self.assertAlmostEqual(part["iMaxMm4"], part["iVVMm4"], places=5)
        upper = self.call(offsetMm=13, id=1, read=True)
        self.assertAlmostEqual(upper["areaMm2"], HIGH, places=5)
        empty = self.call(offsetMm=1000, read=True)
        self.assertTrue(empty["empty"])
        self.assertIsNone(empty["centroidMm"])
        self.assertEqual(empty["parts"], [])

    def test_midpoint_sampling_and_persistence(self):
        profile = self.call("section_study", id=1, samples=16, read=True)
        self.assertEqual(profile["occupied"], 16)
        self.assertAlmostEqual(profile["estimatedVolumeMm3"], 11 * LOW + 5 * HIGH, places=4)
        self.assertAlmostEqual(profile["volumeErrorPercent"], 0, places=5)
        self.assertAlmostEqual(profile["rows"][profile["minOccupiedSample"]-1]["areaMm2"], HIGH, places=5)
        self.assertAlmostEqual(profile["rows"][profile["maxAreaSample"]-1]["areaMm2"], LOW, places=5)
        coarse = self.call("section_study_export", id=1, samples=2, output="پروفیل.csv")
        with (self.folder / "پروفیل.csv").open(encoding="utf-8-sig", newline="") as stream:
            rows = list(csv.DictReader(stream))
        self.assertEqual(len(rows), 2)
        self.assertAlmostEqual(float(rows[0]["Area mm2"]), LOW, places=5)
        self.assertAlmostEqual(float(rows[1]["Area mm2"]), HIGH, places=5)
        self.assertLess(coarse["volumeErrorPercent"], -5)
        self.assertTrue(coarse["sampledOnly"])
        self.call("section_study_export", id=1, samples=16, output="study.json")
        self.assertEqual(json.loads((self.folder / "study.json").read_bytes())["rows"], profile["rows"])

    def test_world_axes_and_import(self):
        for source in ["plate.zirex", "bushing.zirex", "machined-wide.step"]:
            shutil.copyfile(ROOT / "examples" / source, self.folder / source)
        for axis, uv, offset, area in [("X", "YZ", 60, 500), ("Y", "ZX", 8, 800), ("Z", "XY", 5, 4000)]:
            s = self.call(axis=axis, input="plate.zirex", offsetMm=offset)
            self.assertEqual(s["uAxis"] + s["vAxis"], uv)
            self.assertAlmostEqual(s["areaMm2"], area)
            self.assertAlmostEqual(s["centroidMm"]["XYZ".index(axis)], offset)
            for i, name in enumerate(uv):
                self.assertAlmostEqual(s["centroidUVmm"][i], s["centroidMm"]["XYZ".index(name)])
        for name, center in [("plate", (40, 25, 5)), ("bushing", (20, 20, 5))]:
            # Compare the direct part with its own single-part STEP export.
            subprocess.check_output([CLI, "convert", str(self.folder / (name+".zirex")),
                                     str(self.folder / (name+".step"))], timeout=60)
            direct = self.call(input=name+".zirex", offsetMm=5)
            imported = self.call(input=name+".step", offsetMm=5)
            self.assertAlmostEqual(direct["areaMm2"], imported["areaMm2"], places=5)
            for i, expected in enumerate(center):
                self.assertAlmostEqual(direct["centroidMm"][i], expected, places=5)
                self.assertAlmostEqual(imported["centroidMm"][i], expected, places=5)
        self.assertTrue(self.call(input="plate.zirex", axis="Y", offsetMm=-8)["empty"])
        step = self.call(input="machined-wide.step", offsetMm=8, id=1)
        self.assertEqual(step["components"], 1)
        self.assertEqual(step["regions"], 5)
        expected = 144*84 - 60*12 - math.pi * (36 + 4*16 + 2.5**2 - 4*9)
        self.assertAlmostEqual(step["areaMm2"], expected, places=5)

    def test_no_write_on_failure(self):
        source = (self.folder / "stock.zasm").read_bytes()
        for patch in [dict(id=-1), dict(id=6), dict(axis="z"), dict(offsetMm="5"), dict(expectedSha256="0"*64)]:
            self.call(error=True, **{"offsetMm": 8, **patch})
        for patch in [dict(read=True), dict(offsetMm=1000), dict(output="file.txt"), dict(id=9)]:
            self.call("section_export", error=True, **{"offsetMm": 8, "output": "sheet.svg", **patch})
        for patch in [dict(samples=1), dict(samples=62), dict(samples=2.2), dict(output="file.svg"), dict(read=True)]:
            self.call("section_study_export", error=True, **{"samples": 2, "output": "scan.csv", **patch})
        self.assertEqual(list(self.folder.iterdir()), [self.folder / "stock.zasm"])
        self.assertEqual((self.folder / "stock.zasm").read_bytes(), source)
        self.call("section_export", output="actual.svg", offsetMm=8)
        prior = (self.folder / "actual.svg").read_bytes()
        self.call("section_export", output="actual.svg", offsetMm=13, error=True)
        self.assertEqual((self.folder / "actual.svg").read_bytes(), prior)

    def test_real_batch_and_cli(self):
        p = subprocess.run(self.command + ["batch"], input=(ROOT / "examples/section-job.json").read_bytes(),
                           capture_output=True, timeout=300)
        reply = json.loads(p.stdout)
        self.assertTrue(reply["ok"], reply.get("error"))
        rows = [s["result"] for s in reply["steps"]]
        self.assertEqual(len(rows), 10)
        self.assertAlmostEqual(rows[1]["areaMm2"], LOW, places=5)
        self.assertAlmostEqual(rows[5]["referenceVolumeMm3"]-rows[7]["referenceVolumeMm3"],
                               3*(LOW-HIGH), places=4)
        self.assertEqual(sum(s["areaMm2"] < 6000 for s in rows[7]["rows"]), 8)
        self.assertTrue(rows[9]["complete"])
        self.assertEqual(rows[9]["interferences"], 0)
        data = json.loads((self.folder / "deeper-Z9.json").read_bytes())
        self.assertAlmostEqual(data["areaMm2"], HIGH, places=5)
        self.assertEqual(len(data["parts"][0]["contours"]), 6)
        cmd = [CLI, "assembly", "sections", str(self.folder / "deep.zasm"), "Z", "16", "1"]
        result = json.loads(subprocess.check_output(cmd, timeout=120))
        self.assertEqual(result["rows"], rows[7]["rows"])
        for bad in [["X", "abc", "1"], ["X", "3", "7"], ["Y", "0", "0"]]:
            p = subprocess.run(cmd[:-3]+bad, capture_output=True, timeout=30)
            self.assertNotEqual(p.returncode, 0)
            self.assertFalse(json.loads(p.stdout)["ok"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path)
    parser.add_argument("cli", type=Path)
    opts = parser.parse_args()
    AGENT = opts.agent.resolve(strict=True)
    CLI = opts.cli.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
