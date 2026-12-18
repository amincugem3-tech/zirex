"""Round-trip DXF and check SVG profiles with an independent reader.

Usage: python tests/drawing.py path/to/zirex-cli
Dependency: ezdxf (pip install ezdxf or set PYTHONPATH to its src folder).
"""

import argparse
from pathlib import Path
import subprocess
import tempfile
import unittest
from xml.etree import ElementTree

import ezdxf


class TestDrawing(unittest.TestCase):
    def check_drawing(self, profile, length, width, thickness, fillet, holes, diameter, pitch):
        cylinder = profile == "cylinder"
        height = length if cylinder else width
        width_args = [] if cylinder else ["--width", str(width)]
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "Zirex 01"
            for extension in (".dxf", ".svg"):
                subprocess.run([
                    CLI, "create", path.with_suffix(extension),
                    "--profile", profile, "--length", str(length), *width_args,
                    "--thickness", str(thickness), "--fillet", str(fillet),
                    "--holes", str(holes), "--diameter", str(diameter), "--pitch", str(pitch),
                ], check=True, stdout=subprocess.DEVNULL)

            doc = ezdxf.readfile(path.with_suffix(".dxf"))
            svg = ElementTree.parse(path.with_suffix(".svg")).getroot()

        audit = doc.audit()
        self.assertFalse(audit.errors)
        self.assertFalse(audit.fixes)
        self.assertEqual(doc.units, 4)  # millimetres
        self.assertEqual(svg.get("width"), f"{length}mm")
        self.assertEqual(svg.get("height"), f"{height}mm")

        drawing = doc.modelspace()
        outline = drawing.query('*[layer=="OUTLINE"]')
        circles = svg.findall(".//{*}circle")
        self.assertEqual(len(circles), holes + int(cylinder))
        if cylinder:
            self.assertEqual(len(outline), 1)
            self.assertEqual(outline[0].dxftype(), "CIRCLE")
            self.assertEqual(outline[0].dxf.radius, length / 2)
            self.assertEqual(tuple(outline[0].dxf.center), (length / 2, length / 2, 0))
            self.assertEqual(float(circles.pop(0).get("r")), length / 2)
        else:
            self.assertEqual(len(outline), 8 if fillet else 4)
            self.assertEqual(float(svg.find(".//{*}rect").get("rx")), fillet)

            def endpoint(entity, start):
                if entity.dxftype() == "ARC":
                    self.assertEqual(entity.dxf.radius, fillet)
                    self.assertEqual((entity.dxf.end_angle - entity.dxf.start_angle) % 360, 90)
                    return entity.start_point if start else entity.end_point
                self.assertEqual(entity.dxftype(), "LINE")
                return entity.dxf.start if start else entity.dxf.end

            for i, current in enumerate(outline):
                # The profile is closed. Check endpoints including the last-to-first join.
                delta = endpoint(current, True).distance(endpoint(outline[i - 1], False))
                self.assertLess(delta, 1e-10)

        bores = drawing.query('CIRCLE[layer=="BORES"]')
        self.assertEqual(len(bores), holes)
        for i, hole in enumerate(bores):
            x = length / 2 + (i - (holes - 1) / 2) * pitch
            self.assertEqual(hole.dxf.radius, diameter / 2)
            self.assertEqual(tuple(hole.dxf.center), (x, height / 2, 0))
            svg_hole = circles[i]
            self.assertEqual(float(svg_hole.get("cx")), x)
            self.assertEqual(float(svg_hole.get("cy")), height / 2)
            self.assertEqual(float(svg_hole.get("r")), diameter / 2)

    def test_rectangle(self):
        self.check_drawing("plate", 80, 50, 10, 0, 0, 8, 20)

    def test_fillets_and_holes(self):
        self.check_drawing("plate", 80, 50, 10, 5, 3, 8, 22)

    def test_cylinder(self):
        self.check_drawing("cylinder", 80, 50, 10, 0, 1, 22, 20)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=["drawing.py"])
