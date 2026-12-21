"""Analytical checks of assembly mass, center and central moments."""

import argparse
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest


def item(xyz=(0, 0, 0), density=1, **fields):
    component = {
        "name": "Block", "shape": {"kind": "Plate", "length": 10, "width": 10,
                                   "height": 10, "fillet": 0, "count": 0},
        "offset": xyz, "angles": [0, 0, 0], "parent": -1, "mate": 0, "hole": 0,
        "rgb": "5590AC", "density": density,
    }
    component.update(fields)
    return component


def diagonal(x, y, z):
    return [[x, 0, 0], [0, y, 0], [0, 0, z]]


class Mass(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix mass ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)

    def cli(self, *args, success=True):
        proc = subprocess.run([CLI, *args], cwd=self.root, timeout=100, capture_output=True,
                              stdin=subprocess.DEVNULL)
        self.assertEqual(proc.returncode, 0 if success else 1, (proc.stderr, proc.stdout[:300]))
        reply = json.loads(proc.stdout.decode("utf-8"))
        self.assertIs(reply["ok"], success, (args, reply))
        return reply

    def analyze(self, *parts, success=True):
        path = self.root / "وزن.zasm"
        data = {"schema": "zirex.assembly/1", "title": "Mass test", "parts": parts}
        before = json.dumps(data).encode("utf-8")
        path.write_bytes(before)
        result = self.cli("assembly", "mass", path.name, success=success)
        self.assertEqual(path.read_bytes(), before)
        return result

    def checkNumbers(self, actual, expected):
        if isinstance(expected, (list, tuple)):
            self.assertEqual(len(actual), len(expected))
            for a, b in zip(actual, expected):
                self.checkNumbers(a, b)
        else:
            self.assertAlmostEqual(actual, expected, delta=max(1e-6, abs(expected)*1e-7))

    def test_far_rotated_block(self):
        shape = dict(kind="Plate", length=80, width=50, height=10, fillet=0)
        expected = [40*2600/12, 40*6500/12, 40*8900/12]
        for offset in (0, 990000):
            result = self.analyze(item([offset, -offset, offset], shape=shape, angles=[0, 0, 45]))
            self.checkNumbers(result["massG"], 40)
            self.checkNumbers(result["volumeMm3"], 40000)
            for x, y in zip(result["centerMm"], [offset, -offset, offset+5]):
                self.assertAlmostEqual(x, y, places=6)
            self.checkNumbers(result["principalGmm2"], expected)
            mid = (expected[0]+expected[1])/2
            self.checkNumbers(result["inertiaGmm2"], [[mid, -6500, 0],
                                                       [-6500, mid, 0], [0, 0, expected[2]]])

    def test_two_densities_and_parallel_axes(self):
        # 1 and 3 gram cubes separated by a 3D vector (40,20,-10).
        result = self.analyze(item(), item([40, 20, -10], density=3))
        self.checkNumbers(result["massG"], 4)
        self.checkNumbers(result["centerMm"], [30, 15, -2.5])
        self.assertEqual([r["id"] for r in result["parts"]], [1, 2])
        self.checkNumbers([r["massG"] for r in result["parts"]], [1, 3])
        self.checkNumbers(result["parts"][1]["centerMm"], [40, 20, -5])
        base = 4*200/12
        self.checkNumbers(result["inertiaGmm2"], [[base+375, -600, 300],
                                                  [-600, base+1275, 150],
                                                  [300, 150, base+1500]])
        self.checkNumbers(result["principalGmm2"], [base, base+1575, base+1575])

    def test_rotated_hollow_cylinder(self):
        cylinder = dict(kind="Cylinder", length=20, bore=12, height=10)
        result = self.analyze(item(shape=cylinder, angles=[0, 90, 0]))
        mass = .64 * math.pi
        axial = mass*136/2
        transverse = mass*(3*136+100)/12
        self.checkNumbers(result["massG"], mass)
        self.checkNumbers(result["centerMm"], [5, 0, 0])
        self.checkNumbers(result["inertiaGmm2"], diagonal(axial, transverse, transverse))

    def test_rotated_parent(self):
        result = self.analyze(item([5, 3, 10], angles=[90, 0, 0]), item(parent=0, mate=1))
        self.checkNumbers(result["centerMm"], [5, -7, 10])
        self.checkNumbers(result["parts"][1]["centerMm"], [5, -12, 10])
        self.checkNumbers(result["inertiaGmm2"], diagonal(2*500/12, 2*200/12, 2*500/12))

    def test_asymmetric_profile_centroid(self):
        self.cli("assembly", "sample", "bracket", "bracket.zasm")
        result = self.cli("assembly", "mass", "bracket.zasm")
        self.checkNumbers(result["centerMm"], [65/3, 35/3, 12.5])
        self.checkNumbers(result["massG"], 60.75)
        self.assertGreater(result["inertiaGmm2"][0][1], 0)

    def test_count_overlaps_and_reject_bad_inputs(self):
        result = self.analyze(item(), item())
        self.checkNumbers(result["massG"], 2)
        self.checkNumbers(result["volumeMm3"], 2000)
        self.analyze(item(density=0), success=False)
        self.cli("assembly", "mass", "absent.zasm", success=False)
        self.cli("assembly", "mass", "absent.zasm", "extra", success=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=["mass.py"], verbosity=2)
