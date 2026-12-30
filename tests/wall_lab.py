"""Rebuild the housing study in a new folder and check the offline exports."""
import csv
from html.parser import HTMLParser
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

LAB = Path(__file__).resolve().parents[1] / "labs" / "housing"


class Links(HTMLParser):
    def __init__(self):
        super().__init__()
        self.files = set()
        self.ids = set()
        self.fragments = set()
        self.buttons = []

    def handle_starttag(self, tag, attrs):
        node = dict(attrs)
        if "id" in node:
            self.ids.add(node["id"])
        if tag == "button":
            self.buttons.append(node.get("aria-pressed"))
        for key in ("href", "src"):
            ref = node.get(key)
            if ref:
                if ref.startswith("#"):
                    self.fragments.add(ref[1:])
                else:
                    self.files.add(ref)


class HousingLab(unittest.TestCase):
    def check_study(self, out):
        links = Links()
        html = (out / "index.html").read_text(encoding="utf-8")
        self.assertNotIn("@@", html)
        links.feed(html)
        self.assertLessEqual(links.fragments, links.ids)
        self.assertEqual(links.buttons, ["false", "false", "true", "false"])
        self.assertEqual(links.files, {f.name for f in out.iterdir()} - {"index.html"})
        self.assertEqual(len(links.files), 14)
        rows = json.loads((out / "comparison.json").read_bytes())["rows"]
        self.assertEqual([r["value"] for r in rows], [2, 3, 3.5, 4])
        self.assertTrue(all(r["ok"] for r in rows))
        self.assertGreater(rows[0]["thinPercent"], 22)
        self.assertEqual(rows[2]["thinPercent"], 0)
        self.assertAlmostEqual(rows[2]["assemblyMassG"] - rows[0]["assemblyMassG"], 14.64, delta=.01)
        for stem, row in [("housing", rows[0]), ("housing-35", rows[2])]:
            with (out / (stem + ".csv")).open(encoding="utf-8-sig", newline="") as stream:
                self.assertEqual(len(list(csv.DictReader(stream))), 26)
            report = json.loads((out / (stem + ".json")).read_bytes())
            self.assertEqual(len(report["faces"]), 26)
            self.assertAlmostEqual(report["minMm"], row["minMm"])
            self.assertEqual((out / (stem + ".glb")).read_bytes()[:4], b"glTF")
            def inspect(ext):
                raw = subprocess.check_output([CLI, "inspect", out / (stem + ext)])
                return json.loads(raw)
            step, model = inspect(".step"), inspect(".zasm")
            self.assertTrue(step["geometryValid"])
            self.assertEqual((step["solids"], step["faces"]), (1, 26))
            self.assertAlmostEqual(step["volumeMm3"], model["volumeSumMm3"], delta=1e-5)
            self.assertAlmostEqual(model["massG"], row["assemblyMassG"], delta=1e-5)

    def test_build(self):
        self.check_study(LAB / "example")
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "آزمون محفظه"
            command = [sys.executable, LAB / "build.py", "--agent", AGENT, "--cli", CLI, "--out", out]
            subprocess.run(command, check=True, timeout=100)
            self.check_study(out)
            previous = {f.name: f.read_bytes() for f in out.iterdir()}
            attempt = subprocess.run(command, capture_output=True, timeout=30)
            self.assertNotEqual(attempt.returncode, 0)
            self.assertEqual(previous, {f.name: f.read_bytes() for f in out.iterdir()})


if __name__ == "__main__":
    AGENT, CLI = map(lambda value: Path(value).resolve(), sys.argv[1:3])
    unittest.main(argv=[sys.argv[0]])
