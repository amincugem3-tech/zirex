"""Cross-check world sections in DXF, SVG and CSV. Pass the zerix-cli executable."""
import argparse
from collections import Counter, defaultdict
import csv
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest
from xml.etree import ElementTree as ET

import ezdxf


DEMO = Path(__file__).resolve().parents[1] / "examples" / "machining.zasm"
SVG = "{http://www.w3.org/2000/svg}"


def xy(point):
    return round(point.x, 6), round(point.y, 6)


class SectionExports(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix section ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.model = self.root / "source.zasm"
        self.model.write_bytes(DEMO.read_bytes())

    def plate(self, name="Stock", angles=(0, 0, 0), **params):
        shape = dict(kind="Plate", length=80, width=40, height=10, fillet=0, count=0)
        shape.update(params)
        part = dict(name=name, shape=shape, offset=[10, 20, 30], angles=angles,
                    parent=-1, mate=0, hole=0, rgb="337799", density=2.7)
        data = {"schema": "zirex.assembly/1", "title": "Section QA", "parts": [part]}
        self.model.write_text(json.dumps(data), encoding="utf-8")

    def cut(self, output=None, axis="Z", offset=8, part=1, success=True):
        before = self.model.read_bytes()
        cmd = [CLI, "assembly", "section", self.model.name, axis, str(offset), str(part)]
        if output:
            cmd.append(output)
            dest = self.root / output
            original = dest.read_bytes() if dest.exists() else None
        run = subprocess.run(cmd, capture_output=True, timeout=180, cwd=self.root, stdin=subprocess.DEVNULL)
        self.assertEqual(self.model.read_bytes(), before)
        self.assertEqual(run.returncode, 0 if success else 1, (run.stderr, run.stdout[:400]))
        report = json.loads(run.stdout)
        self.assertIs(report["ok"], success)
        if not success:
            self.assertTrue(report["error"])
            if output:
                self.assertEqual(original, dest.read_bytes() if dest.exists() else None)
        elif output:
            self.assertTrue(dest.stat().st_size)
        return report

    def drawing(self, **kw):
        file = "مقطع.dxf"
        self.cut(file, **kw)
        document = ezdxf.readfile(self.root / file)
        audit = document.audit()
        self.assertFalse(audit.errors or audit.fixes)
        self.assertEqual(document.units, 4)
        layers = defaultdict(list)
        for e in document.modelspace():
            self.assertIn(e.dxf.layer, document.layers)
            self.assertIn(e.dxftype(), {"LINE", "ARC", "CIRCLE", "LWPOLYLINE"})
            layers[e.dxf.layer].append(e)
        return layers

    def test_actual_section_through_slot_and_fasteners(self):
        # Z=8 is below the pocket floor. Its outline must not appear at this depth.
        layers = self.drawing(part=0)
        self.assertEqual(set(layers), {f"PART_{i:02}" for i in range(1, 6)})
        edges = layers["PART_01"]
        circles = [e for e in edges if e.dxftype() == "CIRCLE"]
        self.assertCountEqual([(xy(e.dxf.center), e.dxf.radius) for e in circles],
                              [((u, v), 4) for u in (-48, 48) for v in (-27, 27)])
        lines = [e for e in edges if e.dxftype() == "LINE"]
        self.assertEqual(len(lines), 6)
        arcs = [e for e in edges if e.dxftype() == "ARC"]
        self.assertEqual(len(arcs), 2)
        ends = Counter()
        for edge in lines:
            ends.update([xy(edge.dxf.start), xy(edge.dxf.end)])
        for arc in arcs:
            ends.update([xy(arc.start_point), xy(arc.end_point)])
            self.assertEqual(abs(round(arc.dxf.center.x, 6)), 18)
            self.assertAlmostEqual(arc.dxf.center.y, 0)
            self.assertAlmostEqual(arc.dxf.radius, 6)
            span = (arc.dxf.end_angle - arc.dxf.start_angle) % 360
            self.assertAlmostEqual(span, 180)
            mid = math.radians(arc.dxf.start_angle + span / 2)
            # Merely testing endpoints would miss flipped semicircles.
            self.assertAlmostEqual(abs(arc.dxf.center.x + 6 * math.cos(mid)), 24)
        self.assertEqual(set(ends.values()), {2})
        top = self.cut(offset=13)
        self.assertAlmostEqual(top["areaMm2"], 120 * 78 - 72 * 44 - 64 * math.pi, places=5)
        self.assertEqual(top["holes"], 5)

    def test_world_frames_and_offsets(self):
        self.plate()
        for axis, offset, u, v, side_u, side_v in (
                ("X", 10, 20, 35, 40, 10), ("Y", 20, 35, 10, 10, 80), ("Z", 35, 10, 20, 80, 40)):
            with self.subTest(normal=axis):
                layers = self.drawing(axis=axis, offset=offset)
                self.assertEqual(list(layers), ["PART_01"])
                edges = layers["PART_01"]
                self.assertEqual(len(edges), 4)
                self.assertEqual({xy(e.dxf.start) for e in edges},
                                 {(u + i * side_u / 2, v + j * side_v / 2) for i in (-1, 1) for j in (-1, 1)})
                (self.root / "مقطع.dxf").unlink()

    def test_oblique_bore_becomes_sampled_ellipse(self):
        self.plate(angles=(30, 0, 0), count=1, diameter=8)
        offset = 30 + 5 * math.cos(math.radians(30))
        edges = self.drawing(offset=offset)["PART_01"]
        curved = [e for e in edges if e.dxftype() == "LWPOLYLINE"]
        self.assertTrue(curved)
        points = [p for e in curved for p in e.get_points("xy")]
        self.assertGreater(len(points), 12)
        for x, y in points:
            self.assertAlmostEqual((x - 10)**2 + (y - 17.5)**2 * .75, 16, places=5)

    def test_area_inertia_and_csv_total(self):
        file = self.root / "results.csv"
        self.cut(file.name, part=0)
        with file.open(encoding="utf-8-sig", newline="") as stream:
            rows = list(csv.DictReader(stream))
        self.assertEqual(len(rows), 6)
        self.assertEqual(rows[-1]["Component"], "Total")
        self.assertEqual(rows[0]["ID"], "1")
        self.assertEqual((rows[0]["U"], rows[0]["V"]), ("X", "Y"))
        self.assertAlmostEqual(float(rows[0]["Area mm2"]), 120 * 78 - 36 * 12 - 100 * math.pi, places=5)
        self.assertAlmostEqual(float(rows[0]["Perimeter mm"]), 2 * (120 + 78 + 36) + 44 * math.pi, places=5)
        summary = self.cut(part=0)
        for field, key in (("Area mm2", "areaMm2"), ("Perimeter mm", "perimeterMm"),
                           ("Iuu mm4", "iUUMm4"), ("Ivv mm4", "iVVMm4"), ("Iuv mm4", "iUVMm4"),
                           ("Imin mm4", "iMinMm4"), ("Imax mm4", "iMaxMm4")):
            self.assertAlmostEqual(float(rows[-1][field]), summary[key], places=5)

    def test_small_principal_moment_of_thin_section(self):
        self.plate(length=10000, width=.1)
        self.cut("thin.csv", offset=35)
        with (self.root / "thin.csv").open(encoding="utf-8-sig", newline="") as stream:
            part, total = csv.DictReader(stream)
        for row in (part, total):
            self.assertAlmostEqual(float(row["Imin mm4"]), 10000 * .1**3 / 12, places=8)

    def test_svg_holes_and_untrusted_names(self):
        source = json.loads(self.model.read_bytes())
        name = '=A1,"<&><script>سلام</script>'
        source["parts"][0]["name"] = name
        self.model.write_text(json.dumps(source), encoding="utf-8")
        self.cut("sheet.svg", part=0)
        root = ET.parse(self.root / "sheet.svg")
        self.assertFalse(root.findall(".//" + SVG + "script"))
        parts = [p for p in root.iter(SVG + "path") if p.get("id", "").startswith("part-")]
        self.assertEqual(len(parts), 5)
        plate = next(p for p in parts if p.get("id") == "part-01")
        self.assertEqual(plate.get("fill-rule"), "evenodd")
        self.assertEqual(plate.get("d").count("M"), 6)
        self.assertEqual(plate.get("d").count("Z"), 6)
        self.assertEqual(plate.findtext(SVG + "title"), name)
        self.assertIsNotNone(root.find(".//*[@id='centroid']"))
        self.cut("sheet.csv")
        with (self.root / "sheet.csv").open(encoding="utf-8-sig", newline="") as stream:
            self.assertEqual(next(csv.DictReader(stream))["Component"], "'" + name)

    def test_reject_invalid_exports_and_preserve_existing_files(self):
        self.plate()
        self.assertTrue(self.cut(offset=44)["empty"])
        for suffix in ("svg", "dxf", "csv"):
            self.cut("empty." + suffix, offset=44, success=False)
        self.cut("bad.txt", offset=35, success=False)
        self.cut("bad.dxf", axis="W", offset=35, success=False)
        self.cut("bad.csv", part=2, offset=35, success=False)
        (self.root / "keep.svg").write_bytes(b"keep")
        self.cut("keep.svg", offset=35, success=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
