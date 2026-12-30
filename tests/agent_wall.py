"""Cross-check wall statistics and exports via CLI, local calls and MCP stdio."""
import argparse
import csv
import hashlib
import math
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
DEFAULT = {"input": "plate.zirex", "id": 1, "lowerMm": 12, "upperMm": 60}
CLASSES = ("thinMm2", "inRangeMm2", "thickMm2", "unresolvedMm2")


class Wall(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory(prefix="Zerix wall ")
        self.addCleanup(work.cleanup)
        self.folder = Path(work.name)
        self.command = [AGENT, "--workspace", self.folder]
        shutil.copyfile(ROOT / "examples/plate.zirex", self.folder / "plate.zirex")

    def invoke(self, command, payload=None, error=False):
        p = subprocess.run(command, input=payload, capture_output=True, timeout=180)
        result = json.loads(p.stdout)
        self.assertEqual(p.returncode, int(error), result.get("error"))
        self.assertIs(result["ok"], not error, result.get("error"))
        if error:
            self.assertTrue(result["error"])
        return result

    def call(self, *, write=False, readonly=False, error=False, **changes):
        args = {**DEFAULT, **changes}
        command = self.command + (["--read-only"] if readonly else [])
        command.extend(["call", "zerix_wall_export" if write else "zerix_wall"])
        result = self.invoke(command, json.dumps(args).encode(), error)
        if not error:
            data = (self.folder / args["input"]).read_bytes()
            self.assertEqual(result["inputSha256"], hashlib.sha256(data).hexdigest())
            if write:
                data = (self.folder / args["output"]).read_bytes()
                self.assertEqual(result["sha256"], hashlib.sha256(data).hexdigest())
        return result

    def check_stats(self, row):
        area = row["areaMm2"]
        self.assertAlmostEqual(sum(row[k] for k in CLASSES), area, places=6)
        if area:
            self.assertAlmostEqual(row["thinPercent"], 100 * row["thinMm2"] / area)
            self.assertAlmostEqual(row["coveragePercent"], 100 * (1 - row["unresolvedMm2"] / area))
        if not row["measured"]:
            for key in ("minMm", "meanMm", "maxMm", "thinnest"):
                self.assertIsNone(row[key])
            return
        self.assertLessEqual(row["measured"], row["triangles"])
        self.assertGreater(row["minMm"], 0)
        self.assertLessEqual(row["minMm"], row["meanMm"] + 1e-8)
        self.assertLessEqual(row["meanMm"], row["maxMm"] + 1e-8)
        ray = row["thinnest"]
        self.assertGreater(ray["opposite"], 0)
        self.assertEqual(len(ray["from"]), 3)
        self.assertEqual(len(ray["to"]), 3)
        self.assertEqual(ray["distanceMm"], row["minMm"])
        self.assertAlmostEqual(math.dist(ray["from"], ray["to"]), row["minMm"])
        if "face" in row:
            self.assertEqual(ray["face"], row["face"])

    def check_totals(self, report):
        self.check_stats(report)
        rows = report["faces"]
        self.assertEqual([r["face"] for r in rows], list(range(1, report["faceCount"] + 1)))
        for row in rows:
            self.check_stats(row)
        for key in ("triangles", "measured", "areaMm2", *CLASSES):
            self.assertAlmostEqual(sum(row[key] for row in rows), report[key], places=6)
        ray = report["thinnest"]
        self.assertEqual(rows[ray["face"] - 1]["thinnest"], ray)
        covered = report["areaMm2"] - report["unresolvedMm2"]
        weighted = sum(r["meanMm"] * (r["areaMm2"] - r["unresolvedMm2"]) for r in rows if r["measured"])
        self.assertAlmostEqual(report["meanMm"], weighted / covered)

    def test_plate_step_and_cli(self):
        # The inward chord lengths of the 80 x 50 x 10 plate are 10, 50 and 80.
        direct = self.call(readonly=True, faces=True)
        self.check_totals(direct)
        self.assertEqual([direct[k] for k in CLASSES], [8000, 1600, 1000, 0])
        self.assertAlmostEqual(direct["meanMm"], 240000 / 10600)
        self.assertAlmostEqual(direct["minMm"], 10)
        self.assertAlmostEqual(direct["maxMm"], 80)
        self.assertEqual(direct["faceCount"], 6)
        inclusive = self.call(lowerMm=10, upperMm=80, expectedSha256=direct["inputSha256"])
        self.assertEqual(inclusive["inRangeMm2"], 10600)
        self.assertNotIn("faces", inclusive)
        model = self.folder / "plate.stp"
        self.invoke([CLI, "convert", self.folder / "plate.zirex", model])
        imported = self.call(input=model.name, faces=True)
        for key in (*CLASSES, "meanMm", "minMm", "maxMm"):
            self.assertAlmostEqual(imported[key], direct[key])
        self.check_totals(imported)
        report = self.folder / "ضخامت.json"
        command = [CLI, "wall", model, "1", "12", "60", report]
        result = self.invoke(command)
        self.assertEqual(result["faces"], imported["faces"])
        saved = report.read_bytes()
        self.assertEqual(json.loads(saved)["faces"], result["faces"])
        self.invoke(command, error=True)
        self.assertEqual(report.read_bytes(), saved)

    def test_placed_component(self):
        model = json.loads((ROOT / "examples/drive.zasm").read_bytes())
        bed = model["parts"][0]
        bed["shape"]["fillet"] = 0
        bed["angles"] = [0, 90, 0]
        bed["offset"] = [300, 0, 0]
        # An overlapping component should not intercept any wall ray.
        model["parts"] = [dict(bed, offset=[302, 0, 0], name="Another plate"), bed]
        (self.folder / "rotated.zasm").write_text(json.dumps(model), encoding="utf-8")
        r = self.call(input="rotated.zasm", id=2, faces=True)
        self.assertEqual(r["id"], 2)
        self.assertEqual(r["name"], bed["name"])
        self.check_totals(r)
        self.assertAlmostEqual(r["minMm"], 10)
        ray = r["thinnest"]
        self.assertGreater(ray["from"][0], 200)
        self.assertAlmostEqual(abs(ray["from"][0] - ray["to"][0]), 10)

    def test_housing_batch_and_exports(self):
        batch = self.invoke(self.command + ["batch"], (ROOT / "examples/wall-job.json").read_bytes())
        results = [s["result"] for s in batch["steps"]]
        self.assertEqual(len(results), 5)
        detail = self.call(input="wall-case.zasm", lowerMm=3, upperMm=7, faces=True)
        self.check_totals(detail)
        self.assertGreater(detail["thinMm2"], 0)
        self.assertGreater(detail["thickMm2"], 0)
        self.assertAlmostEqual(detail["faces"][11]["minMm"], 2, delta=.06)
        for row in results[1:4]:
            self.assertEqual(row["thinPercent"], detail["thinPercent"])
            self.assertNotIn("faces", row)
        comparison = results[4]
        self.assertTrue(comparison["complete"])
        self.assertEqual(comparison["parameter"], "wall")
        self.assertEqual(comparison["inputSha256"], detail["inputSha256"])
        self.assertEqual([row["value"] for row in comparison["rows"]], [2, 3, 3.5, 4])
        for row in comparison["rows"]:
            self.assertTrue(row["ok"])
            self.assertNotIn("faces", row)
            self.check_stats(row)
        self.assertEqual(comparison["rows"][0]["thinPercent"], detail["thinPercent"])
        self.assertGreater(comparison["rows"][2]["assemblyMassG"], comparison["rows"][0]["assemblyMassG"])
        self.assertEqual(json.loads((self.folder / "wall-report.json").read_bytes())["faces"], detail["faces"])
        with (self.folder / "wall-report.csv").open(encoding="utf-8-sig", newline="") as stream:
            csv_rows = list(csv.DictReader(stream))
        self.assertEqual(len(csv_rows), detail["faceCount"])
        for row, expected in zip(csv_rows, detail["faces"]):
            self.assertEqual([int(row[k]) for k in ("id", "face")], [1, expected["face"]])
            self.assertEqual([float(row[k]) for k in ("lowerMm", "upperMm")], [3, 7])
            for key, value in expected.items():
                if key == "thinnest":
                    continue
                if value is None:
                    self.assertEqual(row[key], "")
                else:
                    self.assertAlmostEqual(float(row[key]), value, places=5)
            ray = expected["thinnest"]
            if ray:
                self.assertEqual(int(row["opposite"]), ray["opposite"])
                for side in ("from", "to"):
                    self.assertEqual([float(row[side + axis]) for axis in "XYZ"], ray[side])
            else:
                for column in ("opposite", "fromX", "fromY", "fromZ", "toX", "toY", "toZ"):
                    self.assertEqual(row[column], "")
        revised = self.folder / "revised.zasm"
        self.invoke([CLI, "assembly", "configure", self.folder / "wall-case.zasm", "wall", "3.5", revised])
        update = self.call(input=revised.name, lowerMm=3, upperMm=7, faces=True)
        self.assertAlmostEqual(update["faces"][11]["minMm"], 3.5, delta=.06)
        self.assertEqual(update["faces"][11]["thinMm2"], 0)
        for key in (*CLASSES, "meanMm", "minMm", "maxMm", "coveragePercent"):
            self.assertAlmostEqual(update[key], comparison["rows"][2][key])

    def test_variant_failures_and_readonly(self):
        source = self.folder / "housing.zasm"
        shutil.copyfile(ROOT / "examples/housing.zasm", source)
        before = source.read_bytes()
        args = dict(input=source.name, id=1, lowerMm=3, upperMm=7, parameter="wall",
                    values=[2, 0, 3.5, 2], expectedSha256=hashlib.sha256(before).hexdigest())
        command = self.command + ["--read-only", "call", "zerix_wall_variants"]
        report = self.invoke(command, json.dumps(args).encode())
        self.assertEqual(report["inputSha256"], args["expectedSha256"])
        self.assertFalse(report["complete"])
        self.assertEqual((report["succeeded"], report["failed"]), (3, 1))
        first, bad, revised, duplicate = report["rows"]
        self.assertEqual(first, duplicate)
        self.assertFalse(bad["ok"])
        self.assertTrue(bad["error"])
        self.assertNotIn("assemblyMassG", bad)
        self.assertGreater(first["thinMm2"], 0)
        self.assertEqual(revised["thinMm2"], 0)
        self.assertGreater(revised["unresolvedMm2"], 0)
        for patch in (dict(id=2), dict(parameter="unknown"), dict(lowerMm=7),
                      dict(values=[]), dict(values=[2] * 10), dict(values=[3.5, "2"]),
                      dict(expectedSha256="0" * 64), dict(output="changed.zasm"),
                      dict(input="plate.zirex", expectedSha256=hashlib.sha256(
                          (self.folder / "plate.zirex").read_bytes()).hexdigest())):
            self.invoke(command, json.dumps({**args, **patch}).encode(), error=True)
        self.assertEqual(source.read_bytes(), before)
        self.assertEqual({p.name for p in self.folder.iterdir()}, {"plate.zirex", source.name})

    def test_invalid_inputs_and_protected_outputs(self):
        plate = self.folder / "plate.zirex"
        before = plate.read_bytes()
        for change in (dict(id=0), dict(id=2), dict(id=1.5), dict(lowerMm=0), dict(upperMm=100001),
                       dict(lowerMm=60), dict(lowerMm=61), dict(lowerMm=-1), dict(upperMm="60"),
                       dict(expectedSha256="0"*64), dict(readonly=True), dict(output="bad.svg"),
                       dict(output="../outside.json"), dict(faces=True)):
            self.call(write=True, error=True, **{"output": "blocked.csv", **change})
        self.call(output="unexpected.csv", error=True)
        self.call(faces=1, error=True)
        for bad in ("1 0 2", "1 NaN 1", "1 5 5", "1 6 2", "1 2 100001", "2 4 5", "1.5 4 5"):
            self.invoke([CLI, "wall", plate, *bad.split(), self.folder / "bad.csv"], error=True)
        self.assertEqual(list(self.folder.iterdir()), [plate])
        self.assertEqual(before, plate.read_bytes())
        published = self.call(write=True, output="دیواره.csv")
        self.assertEqual(published["mimeType"], "text/csv")
        self.call(write=True, output="دیواره.csv", lowerMm=4, error=True)
        self.assertEqual(hashlib.sha256((self.folder / "دیواره.csv").read_bytes()).hexdigest(), published["sha256"])

    def test_readonly_mcp(self):
        calls = [
            {"id": 0, "method": "initialize", "params": {"protocolVersion": "2025-06-18",
              "capabilities": {}, "clientInfo": {"name": "wall-tests", "version": "1"}}},
            {"method": "notifications/initialized"},
            {"id": 1, "method": "tools/list"},
            {"id": 2, "method": "tools/call", "params": {"name": "zerix_wall", "arguments": DEFAULT}},
            {"id": 3, "method": "tools/call", "params": {"name": "zerix_wall_export",
              "arguments": {**DEFAULT, "output": "x.json"}}}]
        payload = "".join(json.dumps({"jsonrpc": "2.0", **call}) + "\n" for call in calls).encode()
        raw = subprocess.check_output(self.command + ["--read-only", "stdio"], input=payload, timeout=120)
        replies = {r["id"]: r for r in map(json.loads, raw.splitlines())}
        tools = {t["name"] for t in replies[1]["result"]["tools"]}
        self.assertIn("zerix_wall", tools)
        self.assertIn("zerix_wall_variants", tools)
        self.assertNotIn("zerix_wall_export", tools)
        self.assertEqual(replies[2]["result"]["structuredContent"]["areaMm2"], 10600)
        self.assertIn("error", replies[3])
        self.assertFalse((self.folder / "x.json").exists())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path)
    parser.add_argument("cli", type=Path)
    opts = parser.parse_args()
    AGENT = opts.agent.resolve(strict=True)
    CLI = opts.cli.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
