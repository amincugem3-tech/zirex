"""Rebuild the comparison and check both clearance limits and the exported geometry."""

import base64
import csv
import hashlib
from html.parser import HTMLParser
import itertools
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
import unittest

LAB = Path(__file__).resolve().parents[1] / "labs" / "fit-study"
STATIC = {"study.json", "study.csv", "source.zasm", "balanced.step", "viewer.js", "THREE-LICENSE.txt"}
OPTION_FILES = {f"option-{i}.{ext}" for i in (3, 4, 5) for ext in ("zasm", "glb")}


class Page(HTMLParser):
    def __init__(self):
        super().__init__()
        self.links = set()
        self.blocks = []
        self.reading = False

    def handle_starttag(self, tag, attrs):
        node = dict(attrs)
        if tag == "script" and node.get("type") == "application/json":
            self.reading = True
        for key in ("href", "src"):
            target = node.get(key)
            if target and not target.startswith("#"):
                self.links.add(target.removeprefix("./"))

    def handle_data(self, data):
        if self.reading:
            self.blocks.append(json.loads(data))

    def handle_endtag(self, tag):
        if tag == "script":
            self.reading = False


class FitStudyLab(unittest.TestCase):
    def check_model(self, out, index, encoded, diameter):
        model = json.loads((out / f"option-{index}.zasm").read_bytes())
        values = {p["name"]: p["value"] for p in model["parameters"]}
        self.assertAlmostEqual(values["clearance"], (diameter - 24) / 2)
        self.assertAlmostEqual(values["bore_d"], diameter)
        self.assertEqual(len(model["parts"]), 9)
        data = (out / f"option-{index}.glb").read_bytes()
        self.assertEqual(base64.b64decode(encoded, validate=True), data)
        self.assertEqual(struct.unpack_from("<4sII", data), (b"glTF", 2, len(data)))
        size, tag = struct.unpack_from("<I4s", data, 12)
        self.assertEqual(tag, b"JSON")
        gltf = json.loads(data[20:20+size])
        self.assertEqual(sum("mesh" in node for node in gltf["nodes"]), 9)
        # A stale preview could contain the right node names but a different bore.
        # Zerix GLB uses metres and Y-up. Read the actual interleaved vertices.
        housing, = (n for n in gltf["nodes"] if n["name"] == "Bearing housing")
        primitive = gltf["meshes"][housing["mesh"]]["primitives"][0]
        acc = gltf["accessors"][primitive["attributes"]["POSITION"]]
        self.assertEqual((acc["componentType"], acc["type"]), (5126, "VEC3"))
        view = gltf["bufferViews"][acc["bufferView"]]
        start = 28 + size + view.get("byteOffset", 0) + acc.get("byteOffset", 0)
        points = (struct.unpack_from("<3f", data, start + i * view.get("byteStride", 12))
                  for i in range(acc["count"]))
        self.assertAlmostEqual(min(math.hypot(x, z) for x, _, z in points)*2000, diameter, delta=5e-6)

    def check_study(self, out):
        self.assertEqual({p.name for p in out.iterdir()}, STATIC | OPTION_FILES | {"index.html"})
        page = Page()
        page.feed((out / "index.html").read_text(encoding="utf-8"))
        page.close()
        self.assertLessEqual(STATIC, page.links)
        self.assertLessEqual(page.links, STATIC | OPTION_FILES)
        for name in ("viewer.js", "THREE-LICENSE.txt"):
            self.assertEqual((out / name).read_bytes(), (LAB / "example" / name).read_bytes())
        self.assertEqual(len(page.blocks), 2)
        report = json.loads((out / "study.json").read_bytes())
        self.assertIn(report, page.blocks)
        models, = (block for block in page.blocks if block != report)
        self.assertEqual(set(models), {"3", "4", "5"})
        src = (out / "source.zasm").read_bytes()
        self.assertEqual(report["inputSha256"], hashlib.sha256(src).hexdigest())
        self.assertTrue(report["complete"])
        self.assertEqual((report["succeeded"], report["failed"], report["eligibleCount"]), (6, 0, 3))
        self.assertEqual((report["nearestIndex"], report["balancedIndex"]), (3, 4))
        self.assertEqual((report["parameter"], report["baseValue"]), ("clearance", .15))
        self.assertAlmostEqual(report["base"]["holeDiameterMm"], 24.3)
        self.assertFalse(report["base"]["meetsWindow"])
        with (out / "study.csv").open(newline="", encoding="utf-8-sig") as file:
            table = list(csv.DictReader(file))
        self.assertEqual(len(report["rows"]), 6)
        self.assertEqual(len(table), 6)
        for i, (row, cells) in enumerate(zip(report["rows"], table), 1):
            value = (154+i)/1000
            diameter = 24 + 2*value
            # Recompute the extrema from all diameter and temperature corners.
            gaps = [((diameter + dh)*(1+23e-6*h) - (24+ds)*(1+12e-6*s))/2
                    for dh, ds, h, s in itertools.product((-.02, .02), (-.01, .01), (0, 20), (0, 80))]
            lo, hi = min(gaps), max(gaps)
            valid = lo >= .13 and hi <= .18
            self.assertEqual(row["index"], i)
            self.assertTrue(row["ok"] and row["scanComplete"])
            self.assertEqual((row["interferences"], row["errors"], row["pairs"]), (0, 0, 36))
            self.assertEqual(row["eligible"], valid)
            self.assertEqual(cells["eligible"], str(valid).lower())
            for key, expected in (("value", value), ("holeDiameterMm", diameter),
                                  ("minRadialMm", lo), ("maxRadialMm", hi),
                                  ("lowerMarginMm", lo-.13), ("upperMarginMm", .18-hi),
                                  ("worstMarginMm", min(lo-.13, .18-hi))):
                self.assertAlmostEqual(row[key], expected, places=10)
                self.assertAlmostEqual(float(cells[key]), expected, places=10)
            if valid:
                self.check_model(out, i, models[str(i)], diameter)
        step = (out / "balanced.step").read_bytes()
        self.assertTrue(step.startswith(b"ISO-10303-21;") and b"END-ISO-10303-21;" in step)
        # Housing and washer both follow the linked bore of the balanced copy.
        radii = [float(v) for v in re.findall(rb"CYLINDRICAL_SURFACE\('[^']*',#\d+,([0-9.E+-]+)\)", step)]
        self.assertEqual(sum(math.isclose(r, 12.158, abs_tol=1e-8) for r in radii), 2)

    def test_build(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "مقایسه طرح‌ها"
            cmd = [sys.executable, "-B", LAB / "build.py", "--agent", AGENT, "--out", out]
            subprocess.run(cmd, check=True, timeout=180)
            self.check_study(out)
            snapshots = {p.name: p.read_bytes() for p in out.iterdir()}
            attempt = subprocess.run(cmd, capture_output=True, timeout=20)
            self.assertNotEqual(attempt.returncode, 0)
            self.assertEqual(snapshots, {p.name: p.read_bytes() for p in out.iterdir()})


if __name__ == "__main__":
    AGENT = Path(sys.argv[1]).resolve(strict=True)
    unittest.main(argv=[sys.argv[0]])
