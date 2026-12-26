"""Audit local machining layouts with ezdxf. Run with the path to zerix-cli."""
import argparse
from collections import Counter, defaultdict
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest

import ezdxf


SAMPLE = Path(__file__).resolve().parents[1] / "examples" / "machining.zasm"


def xy(point):
    return tuple(round(float(c), 6) for c in (point[0], point[1]))


def transformed(x, y, angle, u, v):
    c, s = math.cos(math.radians(angle)), math.sin(math.radians(angle))
    return xy((x + c * u - s * v, y + s * u + c * v))


class CutLayout(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix layout ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.project = self.root / "source.zasm"

    def plate(self, cuts, **params):
        # World pose must never affect the nominal machining profiles.
        shape = dict(kind="Plate", length=120, width=80, height=12, fillet=0, count=0, cuts=cuts)
        shape.update(params)
        stock = {"name": "Stock", "shape": shape, "offset": [15, -20, 4], "angles": [18, 9, -30],
                 "parent": -1, "mate": 0, "hole": 0, "rgb": "337799", "density": 2.7}
        source = {"schema": "zirex.assembly/3", "title": "Machining", "parameters": [], "parts": [stock]}
        self.project.write_text(json.dumps(source), encoding="utf-8")

    def layout(self, part=1, output="نمای بالا.dxf", success=True):
        original = self.project.read_bytes()
        dest = self.root / output
        previous = dest.read_bytes() if dest.exists() else None
        proc = subprocess.run([CLI, "assembly", "layout", self.project.name, str(part), output],
                              stdin=subprocess.DEVNULL, capture_output=True, timeout=180, cwd=self.root)
        self.assertEqual(self.project.read_bytes(), original)
        self.assertEqual(proc.returncode, 0 if success else 1, (proc.stderr, proc.stdout[:300]))
        reply = json.loads(proc.stdout)
        self.assertIs(reply["ok"], success)
        if not success:
            self.assertTrue(reply["error"])
            self.assertEqual(dest.read_bytes() if dest.exists() else None, previous)
            return
        doc = ezdxf.readfile(dest)
        audit = doc.audit()
        self.assertFalse(audit.errors)
        self.assertFalse(audit.fixes)
        self.assertEqual(doc.units, 4)
        layers = defaultdict(list)
        for entity in doc.modelspace():
            layer = entity.dxf.layer
            self.assertIn(layer, doc.layers)
            self.assertIn(entity.dxftype(), {"LINE", "ARC", "CIRCLE"})
            if entity.dxftype() == "LINE":
                self.assertEqual(entity.dxf.start.z, 0)
                self.assertEqual(entity.dxf.end.z, 0)
            else:
                self.assertEqual(entity.dxf.center.z, 0)
                self.assertEqual(tuple(entity.dxf.extrusion), (0, 0, 1))
            layers[layer].append(entity)
        return dict(layers)

    def closed(self, entities, lines, arcs=0):
        self.assertEqual(len(entities), lines + arcs)
        self.assertEqual(sum(e.dxftype() == "LINE" for e in entities), lines)
        self.assertEqual(sum(e.dxftype() == "ARC" for e in entities), arcs)
        vertices = Counter()
        for e in entities:
            start, end = ((e.dxf.start, e.dxf.end) if e.dxftype() == "LINE"
                          else (e.start_point, e.end_point))
            self.assertNotEqual(xy(start), xy(end))
            vertices.update([xy(start), xy(end)])
        self.assertEqual(set(vertices.values()), {2})
        return set(vertices)

    def rectangle(self, entities, x, y, length, width, angle=0):
        expected = {transformed(x, y, angle, u * length / 2, v * width / 2)
                    for u in (-1, 1) for v in (-1, 1)}
        self.assertEqual(self.closed(entities, 4), expected)

    def slot(self, entities, x, y, length, width, angle):
        half = (length - width) / 2
        radius = width / 2
        transform = lambda u, v: transformed(x, y, angle, u, v)
        expected = {transform(u, v) for u in (-half, half) for v in (-radius, radius)}
        self.assertEqual(self.closed(entities, 2, 2), expected)
        for arc in (e for e in entities if e.dxftype() == "ARC"):
            self.assertAlmostEqual(arc.dxf.radius, radius)
            self.assertAlmostEqual((arc.dxf.end_angle - arc.dxf.start_angle) % 360, 180)
            # Check outward semicircles. An inward arc has the same two endpoints.
            side = 1 if xy(arc.dxf.center) == transform(half, 0) else -1
            self.assertEqual(xy(arc.dxf.center), transform(side * half, 0))
            midpoint = math.radians(arc.dxf.start_angle + 90)
            center = arc.dxf.center
            point = (center.x + radius * math.cos(midpoint), center.y + radius * math.sin(midpoint))
            self.assertEqual(xy(point), transform(side * length / 2, 0))

    def test_linked_sample(self):
        self.project.write_bytes(SAMPLE.read_bytes())
        layers = self.layout()
        self.rectangle(layers.pop("STOCK"), 0, 0, 120, 78)
        self.rectangle(layers.pop("OP01_Pocket_recess_D5"), 0, 0, 72, 44)
        self.slot(layers.pop("OP02_Slot_guide_THRU"), 0, 0, 48, 12, 0)
        for i, center in enumerate([(-48, -27), (48, -27), (-48, 27), (48, 27)], 1):
            hole, = layers.pop(f"OP{i+2:02}_Hole_mount{i}_THRU")
            self.assertEqual(hole.dxftype(), "CIRCLE")
            self.assertEqual(xy(hole.dxf.center), center)
            self.assertEqual(hole.dxf.radius, 4)
        self.assertFalse(layers)

    def test_rotated_tools_and_rounded_drilled_stock(self):
        self.plate([
            dict(key="feed", kind="Slot", x=24, y=19, length=25, width=7, angle=30, depth=0, suppressed=False),
            dict(key="seat", kind="Pocket", x=-24, y=20, length=22, width=12, angle=-30, depth=2.5, suppressed=False),
        ], fillet=5, count=3, diameter=6, pitch=32)
        layers = self.layout()
        stock = layers.pop("STOCK")
        self.assertEqual(self.closed(stock, 4, 4), {(u * x, v * y) for u in (-1, 1) for v in (-1, 1)
                                                   for x, y in ((60, 35), (55, 40))})
        for arc in (e for e in stock if e.dxftype() == "ARC"):
            self.assertEqual(arc.dxf.radius, 5)
            self.assertEqual((arc.dxf.end_angle - arc.dxf.start_angle) % 360, 90)
            self.assertEqual(tuple(map(abs, xy(arc.dxf.center))), (55, 35))
        holes = layers.pop("STOCK_HOLES")
        self.assertEqual([e.dxftype() for e in holes], ["CIRCLE"] * 3)
        self.assertCountEqual([(xy(e.dxf.center), e.dxf.radius) for e in holes],
                              [((-32, 0), 3), ((0, 0), 3), ((32, 0), 3)])
        self.slot(layers.pop("OP01_Slot_feed_THRU"), 24, 19, 25, 7, 30)
        self.rectangle(layers.pop("OP02_Pocket_seat_D2.5"), -24, 20, 22, 12, -30)
        self.assertFalse(layers)

    def test_suppressed_operations_keep_their_positions(self):
        left = dict(key="left", kind="Hole", x=-25, y=0, width=6, depth=0, suppressed=False)
        hidden = dict(left, key="off", x=0, suppressed=True)
        right = dict(left, key="right", x=25, depth=3)
        self.plate([left, hidden, right])
        first = self.layout()
        self.assertEqual(set(first), {"STOCK", "OP01_Hole_left_THRU", "OP03_Hole_right_D3"})
        self.plate([right, hidden, left])
        second = self.layout(output="reordered.dxf")
        self.assertEqual(set(second), {"STOCK", "OP01_Hole_right_D3", "OP03_Hole_left_THRU"})
        self.assertEqual(xy(second["OP01_Hole_right_D3"][0].dxf.center), (25, 0))
        self.assertEqual(xy(second["OP03_Hole_left_THRU"][0].dxf.center), (-25, 0))

    def test_no_active_cuts(self):
        self.plate([], count=2, pitch=30, diameter=6)
        self.layout(success=False)
        self.plate([dict(key="off", kind="Hole", x=0, y=0, width=4, depth=0, suppressed=True)])
        self.layout(success=False)

    def test_invalid_selection_geometry_extension_and_overwrite(self):
        self.project.write_bytes(SAMPLE.read_bytes())
        for part in (0, 2, 6, "unknown"):
            with self.subTest(part=part):
                self.layout(part=part, success=False)
        self.layout(output="bad.txt", success=False)
        (self.root / "keep.dxf").write_bytes(b"keep")
        self.layout(output="keep.dxf", success=False)
        self.plate([dict(key="miss", kind="Hole", x=300, y=0, width=8, depth=0, suppressed=False)])
        self.layout(success=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
