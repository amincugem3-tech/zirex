"""Cross-check draft statistics and exports via CLI, local calls and MCP stdio."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
DEFAULT = {"input": "plate.zirex", "id": 1, "direction": [0, 0, 1], "minDeg": 2}
CLASSES = ("positiveMm2", "negativeMm2", "shallowMm2", "blockedMm2")


class Draft(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory(prefix="Zerix draft ")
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
        command.extend(["call", "zerix_draft_export" if write else "zerix_draft"])
        result = self.invoke(command, json.dumps(args).encode(), error)
        if not error:
            data = (self.folder / args["input"]).read_bytes()
            self.assertEqual(result["inputSha256"], hashlib.sha256(data).hexdigest())
            if write:
                data = (self.folder / args["output"]).read_bytes()
                self.assertEqual(result["sha256"], hashlib.sha256(data).hexdigest())
        return result

    def check_totals(self, report):
        self.assertAlmostEqual(sum(report[k] for k in CLASSES), report["areaMm2"], places=6)
        review = report["shallowMm2"] + report["blockedMm2"]
        self.assertAlmostEqual(report["reviewPercent"], 100 * review / report["areaMm2"])
        if "faces" in report:
            rows = report["faces"]
            self.assertEqual([r["face"] for r in rows], list(range(1, report["faceCount"] + 1)))
            for key in ("triangles", "areaMm2", *CLASSES):
                self.assertAlmostEqual(sum(row[key] for row in rows), report[key], places=6)

    def test_plate_step_and_cli(self):
        # A plain 80 x 50 x 10 mm plate. None of its facets can block an outward ray.
        direct = self.call(readonly=True, faces=True, direction=[0, 0, 12])
        self.assertEqual(direct["direction"], [0, 0, 1])
        self.assertEqual([direct[k] for k in CLASSES], [4000, 4000, 2600, 0])
        self.assertEqual(direct["faceCount"], 6)
        self.check_totals(direct)
        x_axis = self.call(direction=[1, 0, 0], expectedSha256=direct["inputSha256"])
        self.assertEqual([x_axis[k] for k in CLASSES], [500, 500, 9600, 0])
        self.assertNotIn("faces", x_axis)
        tilted = self.call(direction=[1, 1, 1])
        self.assertEqual([tilted[k] for k in CLASSES], [5300, 5300, 0, 0])
        shallow = self.call(direction=[1, 1, 1], minDeg=45)
        self.assertEqual(shallow["shallowMm2"], 10600)
        plate = self.folder / "plate.zirex"
        model = self.folder / "plate.stp"
        self.invoke([CLI, "convert", plate, model])
        imported = self.call(input=model.name, faces=True)
        for key in CLASSES:
            self.assertAlmostEqual(imported[key], direct[key])
        self.check_totals(imported)
        report = self.folder / "بررسی.json"
        command = [CLI, "draft", model, "1", "0", "0", "1", "2", report]
        result = self.invoke(command)
        self.assertEqual(result["faces"], imported["faces"])
        saved = report.read_bytes()
        self.assertEqual(json.loads(saved)["faces"], result["faces"])
        self.invoke(command, error=True)
        self.assertEqual(report.read_bytes(), saved)

    def test_component_world_direction(self):
        model = json.loads((ROOT / "examples/drive.zasm").read_bytes())
        bed = model["parts"][0]
        bed["shape"]["fillet"] = 0
        bed["angles"] = [0, 90, 0]
        # A separate plate directly ahead must not count as a self-undercut.
        model["parts"] = [dict(bed, offset=[100, 0, 0], name="Adjacent plate"), bed]
        (self.folder / "rotated.zasm").write_text(json.dumps(model), encoding="utf-8")
        x = self.call(input="rotated.zasm", id=2, direction=[1, 0, 0])
        self.assertEqual(x["id"], 2)
        self.assertEqual(x["name"], bed["name"])
        self.assertAlmostEqual(x["positiveMm2"], bed["shape"]["length"] * bed["shape"]["width"])
        self.assertEqual(x["blockedMm2"], 0)

    def test_sample_batch_and_face_exports(self):
        batch = self.invoke(self.command + ["batch"], (ROOT / "examples/draft-job.json").read_bytes())
        results = [s["result"] for s in batch["steps"]]
        self.assertEqual(len(results), 6)
        for index, row in enumerate(results[1:4]):
            self.assertEqual(row["direction"], [int(axis == index) for axis in range(3)])
            self.check_totals(row)
        z = results[3]
        self.assertGreater(z["blockedMm2"], 0)
        self.assertGreater(z["shallowMm2"], 0)
        for row in results[4:]:
            self.assertEqual(row["reviewPercent"], z["reviewPercent"])
            self.assertNotIn("faces", row)
        detail = self.call(input="draft-case.zasm", faces=True)
        self.check_totals(detail)
        self.assertEqual(detail["facetNormalCount"], 0)
        self.assertEqual(detail["faces"][5]["sampleBlocker"], 8)
        self.assertNotIn("sampleBlocker", detail["faces"][0])
        self.assertEqual(json.loads((self.folder / "draft-Z.json").read_bytes())["faces"], detail["faces"])
        with (self.folder / "draft-Z.csv").open(encoding="utf-8-sig", newline="") as stream:
            csv_rows = list(csv.DictReader(stream))
        self.assertEqual(len(csv_rows), detail["faceCount"])
        for row, expected in zip(csv_rows, detail["faces"]):
            self.assertEqual(row["sampleBlocker"], str(expected.get("sampleBlocker", "")))
            self.assertEqual([int(row[k]) for k in ("id", "face")], [1, expected["face"]])
            self.assertEqual([float(row[k]) for k in ("dirX", "dirY", "dirZ", "minDeg")], [0, 0, 1, 2])
            for key in (*CLASSES, "areaMm2", "minAngleDeg", "maxAngleDeg", "reviewPercent", "triangles"):
                self.assertAlmostEqual(float(row[key]), expected[key], places=5)
        reverse = self.call(input="draft-case.zasm", direction=[0, 0, -2])
        self.assertAlmostEqual(reverse["positiveMm2"], z["negativeMm2"])
        self.assertAlmostEqual(reverse["negativeMm2"], z["positiveMm2"])
        self.assertAlmostEqual(reverse["blockedMm2"], z["blockedMm2"])

    def test_invalid_inputs_and_protected_outputs(self):
        plate = self.folder / "plate.zirex"
        before = plate.read_bytes()
        for change in (dict(id=0), dict(id=2), dict(id=1.5), dict(minDeg=-1), dict(minDeg=45.01),
                       dict(direction=[0, 0, 0]), dict(direction=[1, 0]), dict(direction=[1, 2, 3, 4]),
                       dict(direction=["1", 0, 0]), dict(expectedSha256="0"*64), dict(readonly=True),
                       dict(output="bad.svg"), dict(output="../outside.json"), dict(faces=True)):
            self.call(write=True, error=True, **{"output": "blocked.csv", **change})
        self.call(output="unexpected.csv", error=True)
        self.call(faces=1, error=True)
        for bad in ("1 0 0 0 2", "1 NaN 0 0 1", "1 0 1 0 46", "1 0 1 0 -1", "2 0 0 1 0", "1.5 0 0 1 2"):
            self.invoke([CLI, "draft", plate, *bad.split(), self.folder / "bad.csv"], error=True)
        self.assertEqual(list(self.folder.iterdir()), [plate])
        self.assertEqual(before, plate.read_bytes())
        published = self.call(write=True, output="شیب.csv")
        self.assertEqual(published["mimeType"], "text/csv")
        self.call(write=True, output="شیب.csv", direction=[0, 1, 0], error=True)
        self.assertEqual(hashlib.sha256((self.folder / "شیب.csv").read_bytes()).hexdigest(), published["sha256"])

    def test_readonly_mcp(self):
        calls = [
            {"id": 0, "method": "initialize", "params": {"protocolVersion": "2025-06-18",
              "capabilities": {}, "clientInfo": {"name": "draft-tests", "version": "1"}}},
            {"method": "notifications/initialized"},
            {"id": 1, "method": "tools/list"},
            {"id": 2, "method": "tools/call", "params": {"name": "zerix_draft", "arguments": DEFAULT}},
            {"id": 3, "method": "tools/call", "params": {"name": "zerix_draft_export",
              "arguments": {**DEFAULT, "output": "x.json"}}}]
        payload = "".join(json.dumps({"jsonrpc": "2.0", **call}) + "\n" for call in calls).encode()
        raw = subprocess.check_output(self.command + ["--read-only", "stdio"], input=payload, timeout=120)
        replies = {r["id"]: r for r in map(json.loads, raw.splitlines())}
        tools = {t["name"] for t in replies[1]["result"]["tools"]}
        self.assertIn("zerix_draft", tools)
        self.assertNotIn("zerix_draft_export", tools)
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
