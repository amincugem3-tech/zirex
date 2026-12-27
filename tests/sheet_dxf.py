"""Read Zerix flat patterns with ezdxf, csv and ElementTree. Pass the zerix-cli executable."""
import argparse
import csv
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest
from xml.etree import ElementTree as ET

import ezdxf


SVG = "{http://www.w3.org/2000/svg}"


class SheetExports(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix folded sheet ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.model = self.root / "source.zasm"
        self.call("sample", "sheet", self.model.name)
        self.source = json.loads(self.model.read_bytes())
        self.part = self.source["parts"][0]

    def call(self, *args, success=True):
        result = subprocess.run([CLI, "assembly", *args], cwd=self.root, stdin=subprocess.DEVNULL,
                                capture_output=True, timeout=180)
        self.assertEqual(result.returncode, 0 if success else 1, (result.stderr, result.stdout[:400]))
        report = json.loads(result.stdout)
        self.assertIs(report["ok"], success)
        if not success:
            self.assertTrue(report["error"])
        return report

    def unfold(self, output=None, part=1, success=True):
        before = self.model.read_bytes()
        args = ["unfold", self.model.name, str(part)]
        if output:
            args.append(output)
            dest = self.root / output
            original = dest.read_bytes() if dest.exists() else None
        report = self.call(*args, success=success)
        self.assertEqual(self.model.read_bytes(), before)
        if output and success:
            self.assertTrue(dest.stat().st_size)
        if output and not success:
            self.assertEqual(original, dest.read_bytes() if dest.exists() else None)
        return report

    def drawing(self, length, width, bends):
        dest = self.root / "ورق.dxf"
        self.unfold(dest.name)
        drawing = ezdxf.readfile(dest)
        audit = drawing.audit()
        self.assertFalse(audit.errors or audit.fixes)
        self.assertEqual(drawing.units, 4)
        entities = list(drawing.modelspace())
        self.assertEqual(len(entities), 1 + len(bends))
        for entity in entities:
            self.assertIn(entity.dxf.layer, drawing.layers)
        outline, = [e for e in entities if e.dxf.layer == "CUT"]
        self.assertEqual(outline.dxftype(), "LWPOLYLINE")
        self.assertTrue(outline.closed)
        self.assertFalse(outline.has_arc or outline.has_width)
        self.assertEqual(len(outline), 4)
        corners = [(0, 0), (length, 0), (length, width), (0, width)]
        for (x, y), (u, v) in zip(outline.get_points("xy"), corners):
            self.assertAlmostEqual(x, u, places=5)
            self.assertAlmostEqual(y, v, places=5)
        lines = [e for e in entities if e.dxftype() == "LINE"]
        self.assertEqual(len(lines), len(bends))
        for line, bend in zip(sorted(lines, key=lambda e: e.dxf.start.x), bends):
            self.assertEqual(line.dxf.layer, "BEND_" + bend["Direction"])
            for p in (line.dxf.start, line.dxf.end):
                self.assertAlmostEqual(p.x, bend["Center X mm"], places=5)
                self.assertEqual(p.z, 0)
            self.assertEqual(sorted([line.dxf.start.y, line.dxf.end.y]), [0, width])

    def schedule(self, bends):
        dest = self.root / "bend schedule.csv"
        self.unfold(dest.name)
        with dest.open(encoding="utf-8-sig", newline="") as stream:
            rows = list(csv.DictReader(stream))
        self.assertEqual(len(rows), len(bends))
        for row, expected in zip(rows, bends):
            self.assertEqual(set(row), set(expected))
            for key, value in expected.items():
                if key == "Component":
                    self.assertEqual(row[key], value)
                elif key == "Direction":
                    self.assertEqual(row[key].upper(), value)
                else:
                    self.assertAlmostEqual(float(row[key]), value, places=5, msg=key)

    def verify(self, first, width, thickness, k, profile):
        # Independent neutral-axis development in part coordinates.
        allowances = [math.radians(abs(a)) * (r + k * thickness) for a, r, _ in profile]
        straights = [first] + [leg for _, _, leg in profile]
        flat = sum(straights) + sum(allowances)
        report = self.unfold()
        self.assertAlmostEqual(report["flatLengthMm"], flat)
        self.assertAlmostEqual(report["totalAllowanceMm"], sum(allowances))
        self.assertAlmostEqual(report["blankAreaMm2"], flat * width)
        self.assertAlmostEqual(report["blankMassG"], flat * width * thickness * self.part["density"] / 1000)
        self.assertEqual(len(report["bends"]), len(profile))
        bends = []
        for i, (angle, radius, length) in enumerate(profile):
            start = sum(straights[:i+1]) + sum(allowances[:i])
            center = start + allowances[i] / 2
            end = start + allowances[i]
            direction = "UP" if angle > 0 else "DOWN"
            row = report["bends"][i]
            self.assertEqual(row["direction"].upper(), direction)
            self.assertAlmostEqual(row["centerMm"], center)
            self.assertAlmostEqual(row["angleDeg"], angle)
            bends.append({"Component": self.part["name"], "Bend": i+1, "Direction": direction,
                          "Angle deg": angle, "Inside radius mm": radius, "Straight before mm": straights[i],
                          "Allowance mm": allowances[i], "Start X mm": start, "Center X mm": center,
                          "End X mm": end, "Straight after mm": length, "Flat length mm": flat,
                          "Width mm": width, "Thickness mm": thickness, "K factor": k})
        self.drawing(flat, width, bends)
        self.schedule(bends)
        self.sheet(flat, width, bends)

    def test_hat_channel(self):
        self.verify(22, 55, 2, .42, [(90, 4, 28), (-90, 4, 56), (-90, 4, 28), (90, 4, 22)])

    def test_unequal_bends_in_rotated_part(self):
        profile = [(-37.5, 3.25, 16), (68.75, 4.5, 41), (-31.25, 2, 19.5)]
        self.part.update(name='بست,"<A&B>"', angles=[22, -15, 73], offset=[123, 87, -31])
        self.part["shape"].update(length=25.5, width=48.25, height=1.5, kFactor=.33,
                                  bends=[dict(angle=a, radius=r, length=x) for a, r, x in profile])
        self.model.write_text(json.dumps(self.source), encoding="utf-8")
        self.verify(25.5, 48.25, 1.5, .33, profile)

    def test_invalid_export_preserves_originals(self):
        self.unfold("invalid.txt", success=False)
        self.unfold("missing.csv", part=0, success=False)
        (self.root / "keep.svg").write_bytes(b"keep")
        self.unfold("keep.svg", success=False)
        # A returning flange crosses the first straight. No cut file may escape.
        self.part["shape"].update(length=50, bends=[dict(angle=90, radius=4, length=x)
                                                   for x in (20, 20, 28)])
        self.model.write_text(json.dumps(self.source), encoding="utf-8")
        self.unfold("crossing.dxf", success=False)

    def sheet(self, length, width, bends):
        dest = self.root / "bend drawing.svg"
        self.unfold(dest.name)
        root = ET.parse(dest).getroot()
        self.assertEqual(root.tag, SVG + "svg")
        self.assertEqual((root.get("width"), root.get("height")), ("297mm", "210mm"))
        self.assertIn(self.part["name"], root.findtext(SVG + "title"))
        self.assertAlmostEqual(float(root.attrib["data-length-mm"]), length)
        self.assertAlmostEqual(float(root.attrib["data-width-mm"]), width)
        # Compare actual scaled paths and allowance bands, not only SVG metadata.
        outline, = [e for e in root.findall(SVG + "rect") if e.get("fill") == "none"]
        x, y, w, h = [float(outline.attrib[key]) for key in ("x", "y", "width", "height")]
        scale = h / width
        self.assertAlmostEqual(w / length, scale, places=6)
        folded = root.find(".//*[@id='folded']/" + SVG + "path")
        arcs = folded.attrib["d"].split("A")[1:]
        self.assertEqual(len(arcs), len(bends))
        for bend, arc in zip(bends, arcs):
            identifier = f"B{bend['Bend']:02}"
            group = root.find(f".//*[@id='{identifier}']")
            self.assertEqual(group.attrib["data-direction"], bend["Direction"])
            self.assertAlmostEqual(float(group.attrib["data-center-mm"]), bend["Center X mm"])
            band = group.find(SVG + "rect")
            self.assertAlmostEqual((float(band.attrib["x"]) - x) / scale, bend["Start X mm"], places=5)
            self.assertAlmostEqual(float(band.attrib["width"]) / scale, bend["Allowance mm"], places=5)
            line = group.find(SVG + "path").attrib["d"]
            u, v, p, q = map(float, line[1:].replace("L", " ").split())
            self.assertAlmostEqual(u, p)
            self.assertAlmostEqual((u - x) / scale, bend["Center X mm"], places=5)
            self.assertAlmostEqual(v, y)
            self.assertAlmostEqual(q, y + h, places=5)
            rx, ry, _, large, sweep, *_ = arc.split()
            self.assertEqual(rx, ry)
            self.assertAlmostEqual(float(rx), bend["Inside radius mm"] + bend["Thickness mm"] / 2)
            self.assertEqual(large, "0")
            self.assertEqual(sweep, "0" if bend["Direction"] == "UP" else "1")

    def test_name_is_data(self):
        name = '=A1,"<&><script>سلام</script>'
        self.part["name"] = name
        self.model.write_text(json.dumps(self.source), encoding="utf-8")
        self.unfold("test.csv")
        with (self.root / "test.csv").open(encoding="utf-8-sig", newline="") as stream:
            self.assertEqual(next(csv.DictReader(stream))["Component"], "'" + name)
        self.unfold("test.svg")
        root = ET.parse(self.root / "test.svg")
        self.assertFalse(root.findall(".//" + SVG + "script"))
        self.assertIn(name, root.findtext(SVG + "title"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
