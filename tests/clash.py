"""Whole-assembly interference scan checks. Pass the path to zerix-cli."""

import argparse
from collections import Counter
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


def box(x=0, y=0, z=0, **extra):
    return {"name": "Block", "shape": {"kind": "Plate", "length": 10, "width": 10,
            "height": 10, "fillet": 0}, "offset": [x, y, z], "angles": [0, 0, 0],
            "parent": -1, "mate": 0, "hole": 0, "rgb": "789abc", "density": 2.7,
            **extra}


class Scan(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix clash ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.path = self.root / "parts.zasm"

    def write(self, *parts):
        self.path.write_text(json.dumps({"schema": "zirex.assembly/1",
                             "title": "Scan", "parts": parts}), encoding="utf-8")

    def scan(self, *args, success=True):
        before = self.path.read_bytes()
        p = subprocess.run([CLI, "assembly", "scan", self.path.name, *map(str, args)],
                           cwd=self.root, stdin=subprocess.DEVNULL,
                           capture_output=True, timeout=120)
        self.assertEqual(self.path.read_bytes(), before)
        self.assertEqual(p.returncode, 0 if success else 1, (p.stderr, p.stdout[:300]))
        report = json.loads(p.stdout)
        self.assertIs(report["ok"], success)
        if not success:
            self.assertTrue(report["error"])
            return
        self.assertTrue(report["complete"])
        self.assertEqual(report["errors"], 0)
        n = len(json.loads(before)["parts"])
        self.assertEqual(report["pairs"], n * (n - 1) // 2)
        self.assertEqual(report["pairs"], report["checked"] + report["skipped"])
        rows = report["findings"]
        self.assertLessEqual(len(rows), report["checked"])
        self.assertTrue(all(1 <= row["a"] < row["b"] <= n for row in rows))
        self.assertEqual(len(rows), len({(row["a"], row["b"]) for row in rows}))
        counts = Counter(row["state"] for row in rows)
        for state, key in [("Interference", "interferences"), ("Contact", "contacts"),
                           ("Near", "near")]:
            self.assertEqual(report[key], counts[state])
        return report

    def test_interference_first_and_threshold_inclusive(self):
        # Four 10 mm cubes. Consecutive pairs have contact, 0.2 mm gap and
        # 2 mm penetration. Every other pair can be ruled out by the boxes.
        self.write(box(), box(10), box(20.2), box(28.2))
        r = self.scan()
        self.assertEqual(r["clearanceMm"], 0.2)
        self.assertEqual(r["checked"], 3)
        rows = r["findings"]
        self.assertEqual([(i["a"], i["b"], i["state"]) for i in rows],
                         [(3, 4, "Interference"), (1, 2, "Contact"), (2, 3, "Near")])
        self.assertAlmostEqual(rows[0]["overlapMm3"], 200)
        self.assertAlmostEqual(rows[2]["gapMm"], .2)
        self.assertEqual(len(self.scan(0)["findings"]), 2)

    def test_diagonal_gap(self):
        self.write(box(), box(13, 14))
        self.assertEqual(self.scan(4.99)["skipped"], 1)
        self.assertAlmostEqual(self.scan(5)["findings"][0]["gapMm"], 5)

    def test_hollow_component(self):
        self.write(box(shape={"kind": "Cylinder", "length": 20, "bore": 10}),
                   box(shape={"kind": "Cylinder", "length": 8, "bore": 0}))
        r = self.scan()
        self.assertEqual(r["checked"], 1)
        self.assertEqual(r["findings"], [])
        self.assertAlmostEqual(self.scan(1)["findings"][0]["gapMm"], 1)

    def test_world_transform_and_parent(self):
        # A long plate rotated to follow the Y axis. Its child at local X=45
        # overlaps its end by 10 mm, although their unrotated bounds would miss.
        self.write(box(100, 10, angles=[0, 0, 90], shape={"kind": "Plate", "length": 100,
                       "width": 10, "height": 10, "fillet": 0}), box(45, parent=0),
                   box(100, 65.1))
        r = self.scan(.1)
        self.assertEqual(r["interferences"], 1)
        self.assertAlmostEqual(r["findings"][0]["overlapMm3"], 1000)
        self.assertEqual(r["near"], 2)

    def test_single_and_sparse_limit(self):
        self.write(box())
        self.assertEqual(self.scan()["pairs"], 0)
        self.write(*(box(i * 20) for i in range(96)))
        r = self.scan()
        self.assertEqual(r["skipped"], 4560)
        self.assertEqual(r["findings"], [])

    def test_invalid_threshold(self):
        self.write(box(), box(11))
        for value in ["-1", "1000.0001", "inf", "nan", "wrong"]:
            with self.subTest(value=value):
                self.scan(value, success=False)
        self.assertEqual(self.scan(1000)["near"], 1)

    def test_supplied_assemblies(self):
        examples = Path(__file__).resolve().parents[1] / "examples"
        for name, contacts, near in [("drive", 19, 4), ("flange", 13, 8)]:
            with self.subTest(name=name):
                self.path.write_bytes((examples / (name + ".zasm")).read_bytes())
                r = self.scan()
                self.assertEqual(r["pairs"], 105)
                self.assertEqual(r["interferences"], 0)
                self.assertEqual(r["contacts"], contacts)
                self.assertEqual(r["near"], near)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=["clash.py"], verbosity=2)
