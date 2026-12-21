"""Sampled joint travel checks. Supply an absolute or relative zerix-cli path."""

import argparse
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest


def cube(x=0, y=0, **fields):
    return {"name": "Block", "shape": {"kind": "Plate", "length": 10, "width": 10,
            "height": 10, "fillet": 0}, "offset": [x, y, 0], "angles": [0, 0, 0],
            "parent": -1, "mate": 0, "hole": 0, "rgb": "789abc", "density": 2.7,
            **fields}


def slider(**changes):
    return cube(**dict({"mate": 5, "axis": "X", "target": "Origin", "source": "Origin",
                        "parent": 0, "lower": 0, "upper": 50, "travel": 0}, **changes))


class Travel(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix travel ")
        self.addCleanup(tmp.cleanup)
        self.file = Path(tmp.name) / "travel test.zasm"

    def write(self, *parts):
        self.file.write_text(json.dumps({"schema": "zirex.assembly/1", "title": "Travel check",
                                         "parts": parts}), encoding="utf-8")

    def study(self, joint, moving, fixed, samples, success=True):
        before = self.file.read_bytes()
        args = [joint, moving, fixed, samples]
        p = subprocess.run([CLI, "assembly", "study", self.file.name, *map(str, args)],
                           cwd=self.file.parent, stdin=subprocess.DEVNULL,
                           capture_output=True, timeout=120)
        self.assertEqual(self.file.read_bytes(), before)
        self.assertEqual(p.returncode, 0 if success else 1, (p.stderr, p.stdout[:300]))
        report = json.loads(p.stdout)
        self.assertIs(report["ok"], success)
        if not success:
            self.assertTrue(report["error"])
            self.assertNotIn("rows", report)
            return
        self.assertEqual([report[k] for k in ("joint", "moving", "fixed", "samples")], args)
        rows = report["rows"]
        self.assertEqual(len(rows), samples)
        self.assertEqual(report["contacts"], sum(r["state"] == "Contact" for r in rows))
        self.assertEqual(report["interferences"], sum(r["state"] == "Interference" for r in rows))
        self.assertEqual(report["minGapMm"], min(r["gapMm"] for r in rows))
        self.assertEqual(report["maxOverlapMm3"], max(r["overlapMm3"] for r in rows))
        return report

    def test_slider_visits_both_limits_and_interior(self):
        self.write(cube(), slider(travel=17), cube(25))
        result = self.study(2, 2, 3, 11)
        self.assertEqual(result["unit"], "mm")
        self.assertEqual((result["interferences"], result["contacts"]), (3, 2))
        for i, row in enumerate(result["rows"]):
            center_distance = abs(25 - 5 * i)
            self.assertAlmostEqual(row["value"], i * 5)
            self.assertAlmostEqual(row["gapMm"], max(0, center_distance - 10))
            self.assertAlmostEqual(row["overlapMm3"], max(0, 10 - center_distance) * 100)
            state = ("Clearance" if center_distance > 10 else
                     "Contact" if center_distance == 10 else "Interference")
            self.assertEqual(row["state"], state)

    def test_hinge_descendant_and_sparse_sampling(self):
        # The tip lies at (20, 0), (0, 20), then (-20, 0) as the joint turns.
        self.write(cube(), slider(mate=4, axis="Z", upper=180),
                   cube(20, parent=1), cube(0, 22))
        r = self.study(2, 3, 4, 3)
        self.assertEqual(r["unit"], "deg")
        self.assertEqual([v["value"] for v in r["rows"]], [0, 90, 180])
        self.assertEqual(r["interferences"], 1)
        self.assertAlmostEqual(r["maxOverlapMm3"], 800)
        sparse = self.study(2, 3, 4, 2)
        self.assertEqual(sparse["interferences"], 0)
        self.assertAlmostEqual(sparse["minGapMm"], math.hypot(10, 12))

    def test_negative_limits_and_rotated_parent(self):
        # Local positive X on the slider points along world Y.
        self.write(cube(10, 0, angles=[0, 0, 90]),
                   slider(lower=-15, upper=15), cube(10, 30))
        result = self.study(2, 2, 3, 61)
        self.assertEqual(result["interferences"], 0)
        for i, row in enumerate(result["rows"]):
            self.assertAlmostEqual(row["value"], i / 2 - 15)
            self.assertAlmostEqual(row["gapMm"], 35 - i / 2)

    def test_linear_stage(self):
        p = subprocess.run([CLI, "assembly", "sample", "stage", self.file.name],
                           cwd=self.file.parent, stdin=subprocess.DEVNULL,
                           capture_output=True, timeout=120)
        self.assertEqual(p.returncode, 0, (p.stderr, p.stdout[:300]))
        result = self.study(6, 6, 5, 12)
        self.assertEqual((result["interferences"], result["contacts"]), (1, 1))
        self.assertAlmostEqual(result["rows"][9]["gapMm"], 10)
        self.assertEqual(result["rows"][10]["state"], "Contact")
        # A 10 x 70 x 10 intersection with two radius 3 corner reliefs.
        relief = 2 * (3**2 - math.pi * 3**2 / 4) * 10
        self.assertAlmostEqual(result["rows"][11]["overlapMm3"], 7000 - relief, delta=.01)

    def test_invalid_component_roles_and_limits(self):
        self.write(cube(), slider(), cube(20, parent=1), cube(25))
        for case in [(0, 2, 4, 5), (1, 2, 4, 5), (2, 4, 3, 5), (2, 2, 3, 5),
                     (2, 3, 2, 5), (2, 2, 2, 5), (2, 3, 5, 5), (2, 5, 1, 5),
                     (2, 2, 4, 1), (2, 2, 4, 62), (2, 2, 4, 2.5), (2, 2, 4, "bad")]:
            with self.subTest(case=case):
                self.study(*case, success=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=["travel.py"], verbosity=2)
