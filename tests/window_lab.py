"""Rebuild the independent temperature study and check both models and all offline links."""

import csv
import hashlib
from html.parser import HTMLParser
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

LAB = Path(__file__).resolve().parents[1] / "labs" / "window"
FILES = {"before.zasm", "before.json", "after.zasm", "after.json",
         "after.csv", "after.step", "after.glb"}


class Links(HTMLParser):
    def __init__(self):
        super().__init__()
        self.files = set()
        self.ids = set()
        self.anchors = set()

    def handle_starttag(self, tag, attrs):
        node = dict(attrs)
        if "id" in node:
            self.ids.add(node["id"])
        for attr in ("href", "src"):
            target = node.get(attr)
            if target:
                if target.startswith("#"):
                    self.anchors.add(target[1:])
                else:
                    self.files.add(target.removeprefix("./"))


class WindowLab(unittest.TestCase):
    def check_study(self, out):
        self.assertEqual({p.name for p in out.iterdir()}, FILES | {"index.html"})
        page = (out / "index.html").read_text(encoding="utf-8")
        links = Links()
        links.feed(page)
        self.assertEqual(links.files, FILES)
        self.assertLessEqual(links.anchors, links.ids)
        self.assertNotIn("@@DATA@@", page)
        prefix, suffix = (LAB / "template.html").read_text(encoding="utf-8").split("@@DATA@@")
        self.assertTrue(page.startswith(prefix) and page.endswith(suffix))
        data = json.loads(page[len(prefix):len(page) - len(suffix)])
        self.assertEqual(set(data), {"before", "after"})
        for name, diameter in (("before", 24.3), ("after", 24.314)):
            assembly = (out / (name + ".zasm")).read_bytes()
            params = {p["name"]: p["value"] for p in json.loads(assembly)["parameters"]}
            self.assertAlmostEqual(params["clearance"], (diameter - 24) / 2)
            self.assertAlmostEqual(params["bore_d"], diameter)
            report = json.loads((out / (name + ".json")).read_bytes())
            self.assertEqual(data[name], report)
            self.assertEqual(report["inputSha256"], hashlib.sha256(assembly).hexdigest())
            self.assertEqual((report["holeId"], report["shaftId"]), (2, 1))
            self.assertEqual((report["lowerCorner"], report["upperCorner"]), (1, 2))
            self.assertAlmostEqual(report["holeDiameterMm"], diameter)
            self.assertEqual(len(report["corners"]), 4)
            for i, row in enumerate(report["corners"]):
                h, s = (i // 2) * 20, (i % 2) * 80
                self.assertEqual((row["holeDeltaC"], row["shaftDeltaC"]), (h, s))
                lo = ((diameter - .02) * (1 + h * 23e-6) - 24.01 * (1 + s * 12e-6)) / 2
                hi = ((diameter + .02) * (1 + h * 23e-6) - 23.99 * (1 + s * 12e-6)) / 2
                self.assertAlmostEqual(row["minRadialMm"], lo, places=10)
                self.assertAlmostEqual(row["maxRadialMm"], hi, places=10)
                self.assertEqual(row["meetsWindow"], .13 <= lo and hi <= .18)
        before, after = data["before"], data["after"]
        self.assertFalse(before["meetsWindow"])
        self.assertAlmostEqual(before["minBoreChangeUm"], 13.0496)
        self.assertAlmostEqual(before["maxBoreChangeUm"], 18.8128 / 1.00046)
        self.assertEqual((before["minStepChangeUm"], before["maxStepChangeUm"]), (14, 18))
        self.assertEqual(before["recommendedChangeUm"], 14)
        self.assertTrue(after["meetsWindow"])
        self.assertEqual(after["recommendedChangeUm"], 0)
        self.assertAlmostEqual(after["minRadialMm"], .1304752)
        self.assertAlmostEqual(after["maxRadialMm"], .17759682)
        with (out / "after.csv").open(newline="", encoding="utf-8-sig") as file:
            table = list(csv.DictReader(file))
        self.assertEqual(len(table), 4)
        for row, corner in zip(table, after["corners"]):
            self.assertEqual(row["allCornersMeetWindow"], "true")
            self.assertEqual(row["meetsWindow"], "true")
            for key in ("holeDeltaC", "shaftDeltaC", "minRadialMm", "maxRadialMm",
                        "lowerMarginMm", "upperMarginMm"):
                self.assertAlmostEqual(float(row[key]), corner[key], places=10)
        step = (out / "after.step").read_bytes()
        self.assertTrue(step.startswith(b"ISO-10303-21;") and b"END-ISO-10303-21;" in step)
        glb = (out / "after.glb").read_bytes()
        self.assertEqual(glb[:4], b"glTF")
        self.assertEqual(int.from_bytes(glb[8:12], "little"), len(glb))
        metadata = json.loads(glb[20:20 + int.from_bytes(glb[12:16], "little")])
        self.assertEqual(sum("mesh" in node for node in metadata["nodes"]), 9)

    def test_build(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "بررسی لقی"
            command = [sys.executable, LAB / "build.py", "--agent", AGENT, "--out", out]
            subprocess.run(command, timeout=180, check=True)
            self.check_study(out)
            previous = {p.name: p.read_bytes() for p in out.iterdir()}
            attempt = subprocess.run(command, capture_output=True, timeout=20)
            self.assertNotEqual(attempt.returncode, 0)
            self.assertEqual(previous, {p.name: p.read_bytes() for p in out.iterdir()})


if __name__ == "__main__":
    AGENT = Path(sys.argv[1]).resolve(strict=True)
    unittest.main(argv=[sys.argv[0]])
