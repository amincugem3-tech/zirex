"""Run the bundled taper search against actual OCCT geometry."""
import csv
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "labs" / "mold" / "draft_study.py"
BASE = ROOT / "examples" / "mold.zasm"


class MoldLab(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.out = Path(temp.name) / "طرح منتخب"
        self.original = BASE.read_bytes()

    def tearDown(self):
        self.assertEqual(self.original, BASE.read_bytes())

    def launch(self, *args, fail=False):
        result = subprocess.run([sys.executable, SCRIPT, "--cli", CLI, "--out", self.out, *args],
                                capture_output=True, timeout=120)
        self.assertEqual(result.returncode == 0, not fail, result.stderr)
        if not fail:
            return json.loads((self.out / "study.json").read_bytes())

    def test_candidate(self):
        study = self.launch()
        chosen = study["candidate"]
        self.assertEqual(chosen["noseReliefMm"], .27)
        self.assertEqual(study["previous"]["noseReliefMm"], .26)
        self.assertLess(study["previous"]["faceMinDeg"], 3)
        self.assertAlmostEqual(chosen["faceMinDeg"], 3.09097, places=5)
        self.assertAlmostEqual(chosen["blockedMm2"], study["baseline"]["blockedMm2"])
        self.assertLessEqual(len(study["measurements"]), 11)
        model = self.out / "candidate.zasm"
        parameters = {p["name"]: p["value"] for p in json.loads(model.read_bytes())["parameters"]}
        self.assertEqual(parameters, {"bore_d": 16, "panel_gap": 5, "nose_relief": .27})
        current = json.loads(subprocess.check_output([CLI, "draft", model, "1", "0", "0", "1", "3"], timeout=60))
        self.assertEqual(current["faces"][13]["shallowMm2"], 0)
        self.assertAlmostEqual(current["faces"][13]["minAngleDeg"], chosen["faceMinDeg"])
        with (self.out / "study.csv").open(encoding="utf-8") as f:
            self.assertEqual(len(list(csv.DictReader(f))), len(study["measurements"]))
        html = (self.out / "index.html").read_text(encoding="utf-8")
        for text in ("3.0910°", "0.27 mm", "candidate.zasm", "<svg", "study.json", "study.csv"):
            self.assertIn(text, html)
        self.assertNotIn("https:", html)
        model.write_bytes(b"edited")
        self.launch(fail=True)
        self.assertEqual(model.read_bytes(), b"edited")

    def test_lower_bound(self):
        study = self.launch("--min-deg", "0.5")
        self.assertTrue(study["candidate"]["meetsAngle"])
        self.assertLessEqual(study["candidate"]["noseReliefMm"], .12)
        if study["previous"]:
            self.assertFalse(study["previous"]["meetsAngle"])
            self.assertGreater(study["previous"]["facetNormalCount"], 0)
        else:
            self.assertEqual(study["candidate"]["noseReliefMm"], .1)

    def test_upper_angle(self):
        study = self.launch("--min-deg", "12")
        self.assertEqual(study["candidate"]["noseReliefMm"], 1.07)
        self.assertFalse(study["previous"]["meetsAngle"])

    def test_invalid_angle(self):
        for value in (".49", "12.1", "inf", "nan"):
            self.launch("--min-deg", value, fail=True)
            self.assertFalse(self.out.exists())


if __name__ == "__main__":
    CLI = Path(sys.argv.pop(1)).resolve(strict=True)
    unittest.main()
