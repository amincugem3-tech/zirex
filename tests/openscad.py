"""Check exported parametric designs with an independent OpenSCAD installation."""

from collections import Counter
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest


def run(*args, failure=False):
    result = subprocess.run(args, capture_output=True, timeout=60)
    if bool(result.returncode) != failure:
        raise AssertionError((args, result.returncode, result.stdout, result.stderr))
    return result


def tessellate(path, *options, failure=False):
    target = path.with_suffix(".stl")
    result = run("openscad", "--hardwarnings", "--export-format", "binstl",
                 *options, "-o", target, path, failure=failure)
    if failure:
        return result.stderr
    return target.read_bytes()


def determinant(a, b, c):
    x, y, z = a
    u, v, w = b
    r, s, t = c
    return x * (v*t - w*s) + y * (w*r - u*t) + z * (u*s - v*r)


class OpenScadTest(unittest.TestCase):
    def check_mesh(self, data, size, volume, holes):
        count, = struct.unpack_from("<I", data, 80)
        self.assertEqual(len(data), 84 + 50*count)
        vertices = set()
        edges = Counter()
        terms = []
        for face in struct.iter_unpack("<12x9f2x", data[84:]):
            a, b, c = face[:3], face[3:6], face[6:9]
            vertices.update((a, b, c))
            edges.update(((a, b), (b, c), (c, a)))
            terms.append(determinant(a, b, c))
        # One closed surface with a handle for each through-hole.
        self.assertTrue(all(n == 1 and edges[b, a] == 1 for (a, b), n in edges.items()))
        self.assertEqual(len(vertices) - len(edges)//2 + count, 2 - 2*holes)
        for coords, dimension in zip(zip(*vertices), size):
            self.assertAlmostEqual(min(coords), 0, delta=0.00005)
            self.assertAlmostEqual(max(coords), dimension, delta=0.00005)
        # 256 segments per circle incur about 0.010% volume error for a cylinder.
        self.assertAlmostEqual(math.fsum(terms)/6, volume, delta=volume*0.0002)

    def test_native_shapes(self):
        for options in ([], ["--fillet", "6.25", "--holes", "4", "--diameter", "8", "--pitch", "18"],
                        ["--profile", "cylinder", "--length", "40.5", "--holes", "1",
                         "--diameter", "12", "--thickness", "15.5"]):
            with self.subTest(options=options), tempfile.TemporaryDirectory() as temp:
                script = Path(temp) / "Part 01.scad"
                model = json.loads(run(CLI, "create", script, *options).stdout)
                self.check_mesh(tessellate(script), model["sizeMm"], model["volumeMm3"],
                                model["part"]["holes"])

    def test_customizer(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "plate.zirex"
            script = path.with_suffix(".scad")
            run(CLI, "create", path)
            run(CLI, "convert", path, script)
            self.check_mesh(tessellate(script, "-D", "thickness=12"), (80, 50, 12), 48000, 0)
            self.assertIn(b"The bores would touch", tessellate(
                script, "-D", "holes=2", "-D", "pitch=2", failure=True))
            self.assertEqual(json.loads(run(CLI, "inspect", path).stdout)["part"]["thickness"], 10)

    def test_step_rejected(self):
        with tempfile.TemporaryDirectory() as temp:
            step = Path(temp) / "plate.step"
            run(CLI, "create", step)
            run(CLI, "convert", step, step.with_suffix(".scad"), failure=True)
            self.assertFalse(step.with_suffix(".scad").exists())


if __name__ == "__main__":
    CLI = Path(sys.argv.pop(1)).resolve()
    unittest.main()
