"""Verify stepped bore sizing and temperature bounds across CLI, file tools and read-only MCP."""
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
SETTINGS = json.loads((ROOT / "examples/window-settings.json").read_bytes())


def invoke(command, args=None, fail=False):
    data = None if args is None else json.dumps(args).encode()
    process = subprocess.run(command, input=data, capture_output=True, timeout=120)
    out = json.loads(process.stdout)
    if process.returncode != int(fail) or out["ok"] == fail:
        raise AssertionError((process.returncode, str(out)[-500:], process.stderr[-300:]))
    return out


class Window(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.folder = Path(temp.name) / "لقی حرارتی"
        cls.folder.mkdir()
        cls.model = cls.folder / "housing.zasm"
        cls.command = [AGENT, "--workspace", cls.folder]
        invoke([CLI, "assembly", "sample", "parameters", cls.model])
        scan = invoke(cls.command+["call", "zerix_fits"], dict(input=cls.model.name, holeId=2, shaftId=1))
        pair, = scan["pairs"]
        ids = ("holeId", "holeFace", "shaftId", "shaftFace")
        cls.cli = [CLI, "fit-window", cls.model, *(str(pair[k]) for k in ids)]
        cls.req = dict({k: pair[k] for k in ids}, input=cls.model.name,
                       expectedSha256=scan["inputSha256"], settings=SETTINGS)
        cls.settings = cls.folder / "تنظیمات.json"
        cls.settings.write_text(json.dumps(SETTINGS), encoding="utf-8")

    def call(self, operation="fit_window", write=False, fail=False, **changes):
        command = self.command + ([] if write else ["--read-only"])
        return invoke(command+["call", "zerix_"+operation], {**self.req, **changes}, fail)

    def test_bounds_and_rebuild(self):
        report = self.call()
        self.assertFalse(report["meetsWindow"])
        self.assertTrue(report["stepFeasible"])
        self.assertEqual((report["lowerCorner"], report["upperCorner"]), (1, 2))
        self.assertAlmostEqual(report["minBoreChangeUm"], 13.0496)
        self.assertAlmostEqual(report["recommendedChangeUm"], 14)
        self.assertAlmostEqual(report["recommendedDiameterMm"], 24.314)
        # Rebuild a copy via the linked radial parameter, rescan, and check the prediction.
        model = invoke(self.command+["call", "zerix_configure"],
                       dict(input=self.model.name, expectedSha256=self.req["expectedSha256"],
                            parameters=[dict(name="clearance", value=round(
                                (report["recommendedDiameterMm"]-report["shaftDiameterMm"])/2, 8))],
                            output="revised.zasm"))
        ref = dict(input=model["output"], expectedSha256=model["sha256"])
        pair, = invoke(self.command+["call", "zerix_fits"], dict(**ref, holeId=2, shaftId=1))["pairs"]
        revised = self.call(**ref, holeFace=pair["holeFace"], shaftFace=pair["shaftFace"])
        self.assertTrue(revised["meetsWindow"])
        self.assertEqual(revised["recommendedChangeUm"], 0)
        self.assertAlmostEqual(revised["minRadialMm"], report["recommendedMinRadialMm"])
        self.assertAlmostEqual(revised["maxRadialMm"], report["recommendedMaxRadialMm"])
        self.assertEqual(hashlib.sha256(self.model.read_bytes()).hexdigest(), self.req["expectedSha256"])

    def test_upper_limit_and_step(self):
        for limit, feasible in ((.177, False), (.1775, True)):
            report = self.call(settings=dict(SETTINGS, maximumRadialMm=limit))
            self.assertEqual(report["feasible"], feasible)
            self.assertFalse(report["stepFeasible"])
            self.assertIsNone(report["recommendedChangeUm"])
            self.assertIsNone(report["recommendedDiameterMm"])

    def test_cli_and_export(self):
        command = self.cli+["--settings", self.settings]
        target = self.folder/"جدول.csv"
        cli = invoke(command+[target])
        invoke(command+[target], fail=True)
        for ext, mime in (("json", "application/json"), ("csv", "text/csv")):
            name = "window."+ext
            result = self.call("fit_window_export", write=True, output=name)
            self.assertEqual(result["mimeType"], mime)
            self.assertEqual(result["corners"], cli["corners"])
            self.assertEqual(hashlib.sha256((self.folder/name).read_bytes()).hexdigest(), result["sha256"])
            self.call("fit_window_export", write=True, output=name, fail=True)
        self.assertEqual(target.read_bytes(), (self.folder/"window.csv").read_bytes())
        saved = json.loads((self.folder/"window.json").read_bytes())
        report = self.call()
        report.pop("ok")
        self.assertEqual(saved, report)
        with target.open(newline="", encoding="utf-8-sig") as file:
            table = list(csv.DictReader(file))
        self.assertEqual(len(table), 4)
        for row, (h, s) in zip(table, itertools.product((0, 20), (0, 80))):
            self.assertEqual((float(row["holeDeltaC"]), float(row["shaftDeltaC"])), (h, s))
            bounds = [(b*(1+23e-6*h) - j*(1+12e-6*s))/2
                      for b, j in itertools.product((24.28, 24.32), (23.99, 24.01))]
            self.assertAlmostEqual(float(row["lowerMarginMm"]), min(bounds)-.13, places=11)
            self.assertAlmostEqual(float(row["upperMarginMm"]), .18-max(bounds), places=11)
            self.assertEqual(float(row["recommendedChangeUm"]), 14)

    def test_access_and_errors(self):
        for bad in (dict(holeFace=1), dict(expectedSha256="0"*64), dict(settings=None),
                    dict(settings={}), dict(settings=dict(SETTINGS, boreStepUm=0)),
                    dict(settings=dict(SETTINGS, holeStartC=-1001)),
                    dict(settings=dict(SETTINGS, maximumRadialMm=.12)),
                    dict(settings=dict(SETTINGS, shaftStartC="0")), dict(settings=dict(SETTINGS, typo=2))):
            self.call(fail=True, **bad)
        self.call("fit", fail=True)  # Window-only settings cannot be silently ignored in a ramp.
        self.call("fit_window_export", output="blocked.csv", fail=True)
        for name in ("blocked.step", "../blocked.json"):
            self.call("fit_window_export", write=True, output=name, fail=True)
        invoke(self.cli, fail=True)
        invoke(self.cli+["--settings", ROOT/"examples/fit-settings.json"], fail=True)
        invoke(self.cli+["--settings", self.settings, self.folder/"blocked.step"], fail=True)
        self.assertFalse(any(self.folder.glob("blocked.*")))

    def test_mcp_readonly(self):
        calls = [
            {"id": 0, "method": "initialize", "params": {"protocolVersion": "2025-06-18",
              "capabilities": {}, "clientInfo": {"name": "window-tests", "version": "1"}}},
            {"method": "notifications/initialized"},
            {"id": 1, "method": "tools/list"},
            {"id": 2, "method": "tools/call", "params": {"name": "zerix_fit_window", "arguments": self.req}}]
        payload = "".join(json.dumps({"jsonrpc": "2.0", **call}) + "\n" for call in calls).encode()
        raw = subprocess.check_output(self.command + ["--read-only", "stdio"], input=payload, timeout=120)
        replies = {r["id"]: r for r in map(json.loads, raw.splitlines())}
        tools = {t["name"] for t in replies[1]["result"]["tools"]}
        self.assertIn("zerix_fit_window", tools)
        self.assertNotIn("zerix_fit_window_export", tools)
        self.assertEqual(replies[2]["result"]["structuredContent"]["recommendedChangeUm"], 14)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
