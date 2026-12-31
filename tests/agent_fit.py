"""Drive one shaft fit through both automation entry points and independent bounds."""
import csv
import hashlib
import itertools
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

AGENT, CLI = sys.argv[1:3]
ROOT = Path(__file__).resolve().parents[1]
PAIR = dict(input="housing.zasm", holeId=2, holeFace=7, shaftId=1, shaftFace=2)
SETTINGS = json.loads((ROOT / "examples/fit-settings.json").read_bytes())


def invoke(cmd, args=None, fail=False):
    data = None if args is None else json.dumps(args).encode()
    process = subprocess.run(cmd, input=data, capture_output=True, timeout=120)
    out = json.loads(process.stdout)
    if process.returncode != int(fail) or out["ok"] == fail:
        raise AssertionError((process.returncode, str(out)[-500:], process.stderr[-300:]))
    return out


class Fits(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.folder = Path(temp.name) / "محفظه و شفت"
        cls.folder.mkdir()
        cls.command = [AGENT, "--workspace", cls.folder]
        batch = json.loads((ROOT / "examples/fit-job.json").read_bytes())
        cls.results = [row["result"] for row in invoke(cls.command+["batch"], batch)["steps"]]
        cls.model = cls.folder / "housing.zasm"
        cls.sha = hashlib.sha256(cls.model.read_bytes()).hexdigest()

    def call(self, tool, args, write=False, fail=False):
        cmd = self.command + ([] if write else ["--read-only"])
        return invoke(cmd + ["call", "zerix_"+tool], args, fail)

    def test_scan(self):
        scanned = self.call("fits", dict(input=self.model.name))
        self.assertEqual(scanned["inputSha256"], self.sha)
        self.assertEqual(scanned["pairCount"], 8)
        self.assertEqual(scanned["pairs"], invoke([CLI, "fits", self.model])["pairs"])
        self.assertEqual(scanned["pairs"], json.loads((self.folder/"fits.json").read_bytes())["pairs"])
        self.assertEqual(scanned["pairs"][0]["overlapMm"], 32)
        filtered = self.call("fits", dict(input=self.model.name, holeId=2, shaftId=1))
        self.assertEqual(filtered["pairs"], scanned["pairs"][:1])
        self.assertEqual(self.call("fits", dict(input=self.model.name, holeId=1, shaftId=2))["pairs"], [])

    def test_operating_limits(self):
        report = self.call("fit", dict(**PAIR, settings=SETTINGS, expectedSha256=self.sha))
        self.assertEqual(report["settings"], SETTINGS)
        self.assertEqual(report["fit"], "clearance")
        self.assertFalse(report["meetsRequirement"])
        self.assertFalse(report["meetsSweepRequirement"])
        self.assertEqual(len(report["sweep"]), 21)
        with (self.folder/"fit.csv").open(newline="", encoding="utf-8-sig") as file:
            table = list(csv.DictReader(file))
        self.assertEqual(len(table), 21)
        for i, row in enumerate(report["sweep"]):
            t = i/20
            radii = [h*(1+23e-6*20*t)/2 - s*(1+12e-6*80*t)/2
                     for h, s in itertools.product((24.28, 24.32), (23.99, 24.01))]
            self.assertAlmostEqual(row["minRadialMm"], min(radii), places=11)
            self.assertAlmostEqual(row["maxRadialMm"], max(radii), places=11)
            self.assertAlmostEqual(float(table[i]["marginMm"]), min(radii)-.13, places=11)
        self.assertAlmostEqual(report["requiredBoreIncreaseUm"], 1.87993523)
        self.assertEqual(len(self.results), 10)
        before, after = self.results[2], self.results[9]
        self.assertEqual(before["sweep"], report["sweep"])
        self.assertAlmostEqual(after["holeDiameterMm"], 24.302)
        self.assertTrue(after["meetsSweepRequirement"])
        self.assertAlmostEqual(after["minRadialMm"], .13006006)
        self.assertEqual(after["requiredBoreIncreaseUm"], 0)
        self.assertNotEqual(before["inputSha256"], after["inputSha256"])

    def test_cli_and_exports(self):
        command = [CLI, "fit", self.model, "2", "7", "1", "2"]
        nominal = invoke(command)
        self.assertAlmostEqual(nominal["minRadialMm"], .15)
        self.assertIsNone(nominal["crossingFraction"])
        target = self.folder/"آزمون.json"
        full = command+["--settings", ROOT/"examples/fit-settings.json", target]
        result = invoke(full)
        saved = json.loads((self.folder/"fit.json").read_bytes())
        self.assertEqual(saved.pop("inputSha256"), self.sha)
        self.assertEqual(json.loads(target.read_bytes()), saved)
        self.assertEqual(result["sweep"], saved["sweep"])
        invoke(full, fail=True)
        for name in ("bore", "shaft"):
            self.assertTrue(invoke([CLI, "inspect", self.folder/(name+".step")])["geometryValid"])
        invoke(command+["--settings"], fail=True)
        invoke(command+["--settings", self.model], fail=True)
        invoke(command+[self.folder/"blocked.step"], fail=True)

    def test_access_and_errors(self):
        for bad in (dict(shaftId=2), dict(shaftFace=3), dict(holeFace=1), dict(expectedSha256="0"*64),
                    dict(settings={"holePpmK": 501}), dict(settings={"shaftDeltaC": "80"}),
                    dict(settings={"shaftLowUm": 10}), dict(settings={"requiredRadialMm": -1}),
                    dict(settings={"typo": 12}), dict(settings=None), dict(input="../housing.zasm")):
            self.call("fit", {**PAIR, **bad}, fail=True)
        for name in ("fit.json", "blocked.glb", "../blocked.json"):
            self.call("fit_export", dict(**PAIR, output=name), write=True, fail=True)
        self.call("fits_export", dict(input=self.model.name, output="scan.csv"), write=True, fail=True)
        self.call("fit_export", dict(**PAIR, output="blocked.csv"), fail=True)
        self.call("fits_export", dict(input=self.model.name, output="blocked.json"), fail=True)
        self.assertFalse(any(self.folder.glob("blocked.*")))
        self.assertEqual(hashlib.sha256(self.model.read_bytes()).hexdigest(), self.sha)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
