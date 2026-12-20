"""Exercise saved constraints, dimensional edits and revolved profiles via zerix-cli."""

import argparse
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest


def rule(kind, a, b, value=0):
    return {"rule": kind, "a": a, "b": b, "value": value}


def axes(n):
    return [rule("Vertical" if i % 2 else "Horizontal", i, (i + 1) % n) for i in range(n)]


def component(shape, **changes):
    return dict({"name": shape["kind"], "shape": shape, "offset": [0, 0, 0],
                 "angles": [0, 0, 0], "parent": -1, "mate": 0, "hole": 0,
                 "density": 2.7, "rgb": "337799"}, **changes)


def bracket():
    # The input vertices intentionally miss the driven dimensions and right angles.
    return {"kind": "Sketch", "height": 5,
            "points": [[1, 0], [57, -1], [60, 9], [9, 10], [10, 39], [-1, 40]],
            "constraints": axes(6) + [
                rule("FixX", 0, 0), rule("FixY", 0, 0),
                rule("DeltaX", 0, 1, 60), rule("DeltaY", 1, 2, 10),
                rule("DeltaX", 3, 5, -10), rule("DeltaY", 0, 4, 40)]}


def sleeve(sweep=360):
    # The axial coordinate starts at 2 mm. The top is at 14, not at the 12 mm span.
    return {"kind": "Lathe", "sweep": sweep,
            "points": [[4, 2], [10, 2], [10, 14], [4, 14]],
            "constraints": axes(4) + [
                rule("FixX", 0, 0, 4), rule("FixY", 0, 0, 2),
                rule("FixX", 1, 1, 10), rule("DeltaY", 1, 2, 12)]}


class Parametric(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix Parametric ")
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)

    def write(self, *parts):
        doc = {"schema": "zirex.assembly/1", "title": "Parametric test", "parts": parts}
        path = self.folder / "source.zasm"
        path.write_text(json.dumps(doc), encoding="utf-8")
        return path.name

    def saved_shape(self, name):
        doc = json.loads((self.folder / name).read_text(encoding="utf-8"))
        self.assertEqual(doc["schema"], "zirex.assembly/1")
        return doc["parts"][0]["shape"]

    def cli(self, *args, success=True):
        proc = subprocess.run([CLI, *map(str, args)], cwd=self.folder, capture_output=True,
                              stdin=subprocess.DEVNULL, timeout=120)
        self.assertEqual(proc.returncode, 0 if success else 1, (args, proc.stderr, proc.stdout[:300]))
        reply = json.loads(proc.stdout.decode("utf-8"))
        self.assertIs(reply["ok"], success, (args, reply))
        if not success:
            self.assertTrue(reply["error"])
        return reply

    def vector(self, actual, expected):
        self.assertEqual(len(actual), len(expected))
        for value, reference in zip(actual, expected):
            self.assertAlmostEqual(value, reference, delta=1e-5)

    def test_built_in_profiles_reopen_and_resize(self):
        for sample, kind in [("bracket", "Sketch"), ("bearing", "Lathe")]:
            with self.subTest(sample=sample):
                name = sample + ".zasm"
                initial = self.cli("assembly", "sample", sample, name)["parts"][0]
                restored = self.cli("assembly", "inspect", name)["parts"][0]
                self.assertEqual(restored["type"], kind)
                self.assertEqual(restored["dof"], 0)
                self.assertEqual(restored["constraints"], initial["constraints"])
                self.assertAlmostEqual(restored["volumeMm3"], initial["volumeMm3"], places=5)
                # The third dimension drives bracket width or the outer shoulder radius.
                value = restored["constraints"][2]["value"] + 2
                edited = self.cli("assembly", "dimension", name, 1, 3, value, "larger-" + name)
                self.assertGreater(edited["parts"][0]["volumeMm3"], restored["volumeMm3"])

    def test_solved_profile_roundtrip_and_signed_dimensions(self):
        name = self.write(component(bracket()))
        before = (self.folder / name).read_bytes()
        part = self.cli("assembly", "inspect", name)["parts"][0]
        self.assertEqual((part["dof"], part["constraintCount"]), (0, 12))
        self.assertAlmostEqual(part["volumeMm3"], 4500, places=5)
        self.cli("assembly", "convert", name, "solved.zasm")
        solved = self.saved_shape("solved.zasm")
        self.assertEqual(solved["constraints"], bracket()["constraints"])
        expected = [[0, 0], [60, 0], [60, 10], [10, 10], [10, 40], [0, 40]]
        self.assertEqual(len(solved["points"]), len(expected))
        for point, target in zip(solved["points"], expected):
            self.vector(point, target)

        # CLI numbers start at one, while the point indices in the file start at zero.
        extended = self.cli("assembly", "dimension", "solved.zasm", 1, 9, 120, "long.zasm")
        self.assertAlmostEqual(extended["volumeSumMm3"], 7500, places=5)
        self.vector(extended["sizeMm"], [120, 40, 5])
        target = "نبشی 2.zasm"
        result = self.cli("assembly", "dimension", "long.zasm", 1, 11, -14, target)
        expected_volume = (120 * 10 + 14 * 30) * 5
        self.assertAlmostEqual(result["volumeSumMm3"], expected_volume, places=5)
        restored = self.cli("assembly", "inspect", target)
        self.assertAlmostEqual(restored["massG"], expected_volume * 2.7 / 1000, places=6)
        shape = self.saved_shape(target)
        self.vector(shape["points"][3], [14, 10])
        self.assertEqual(shape["constraints"][10], rule("DeltaX", 3, 5, -14))
        self.assertEqual((self.folder / name).read_bytes(), before)

    def test_diagonal_length_and_infeasible_target(self):
        triangle = {"kind": "Sketch", "height": 2, "points": [[0, 0], [3, 0], [3, 4]],
                    "constraints": [rule("Horizontal", 0, 1), rule("Vertical", 1, 2),
                                    rule("FixX", 0, 0), rule("FixY", 0, 0),
                                    rule("DeltaX", 0, 1, 3), rule("Length", 0, 2, 5)]}
        name = self.write(component(triangle))
        stats = self.cli("assembly", "dimension", name, 1, 6, math.sqrt(45), "long.zasm")
        self.assertEqual(stats["parts"][0]["dof"], 0)
        self.vector(stats["sizeMm"], [3, 6, 2])
        self.assertAlmostEqual(stats["volumeSumMm3"], 18, delta=1e-5)
        self.cli("assembly", "dimension", name, 1, 6, 2, "short.zasm", success=False)
        self.assertFalse((self.folder / "short.zasm").exists())

    def test_free_and_redundant_rules(self):
        shape = bracket()
        del shape["constraints"]
        row = self.cli("assembly", "inspect", self.write(component(shape)))["parts"][0]
        self.assertEqual((row["dof"], row["constraintCount"]), (12, 0))
        shape["constraints"] = axes(6) + [rule("Horizontal", 1, 0)]
        row = self.cli("assembly", "inspect", self.write(component(shape)))["parts"][0]
        self.assertEqual((row["dof"], row["constraintCount"]), (6, 7))

    def test_sleeve_and_child_follow_axial_dimension(self):
        parent = component(sleeve(), offset=[10, 20, 30], angles=[0, 90, 0])
        cap = component({"kind": "Cylinder", "length": 20, "height": 2, "bore": 8},
                        parent=0, mate=1)
        name = self.write(parent, cap)
        rows = self.cli("assembly", "inspect", name)["parts"]
        self.vector(rows[1]["originMm"], [24, 20, 30])
        self.assertAlmostEqual(rows[0]["volumeMm3"], math.pi * 84 * 12, places=5)
        changed = self.cli("assembly", "dimension", name, 1, 8, 17, "long.zasm")
        self.vector(changed["parts"][1]["originMm"], [29, 20, 30])
        edited = self.cli("assembly", "dimension", "long.zasm", 1, 5, 5, "bored.zasm")
        self.assertAlmostEqual(edited["parts"][0]["volumeMm3"], math.pi * 75 * 17, places=5)
        self.assertEqual(self.saved_shape("bored.zasm")["sweep"], 360)
        self.vector(self.cli("assembly", "inspect", "bored.zasm")["parts"][1]["originMm"],
                    [29, 20, 30])

    def test_partial_turn_survives_step_export(self):
        name = self.write(component(sleeve(90)))
        self.cli("assembly", "convert", name, "quarter.step")
        body = self.cli("inspect", "quarter.step")
        self.assertEqual(body["solids"], 1)
        self.assertTrue(body["geometryValid"])
        self.vector(body["sizeMm"], [10, 10, 12])
        self.assertAlmostEqual(body["volumeMm3"], math.pi * 84 * 12 / 4, places=4)

    def test_invalid_sweeps_and_edits_crossing_axis(self):
        for sweep in (0, 0.5, 360.1, "90"):
            with self.subTest(sweep=sweep):
                self.cli("assembly", "inspect", self.write(component(sleeve(sweep))), success=False)
        name = self.write(component(sleeve()))
        before = (self.folder / name).read_bytes()
        # A negative inner radius is a solvable constraint but an invalid revolution.
        self.cli("assembly", "dimension", name, 1, 5, -2, "bad.zasm", success=False)
        self.assertFalse((self.folder / "bad.zasm").exists())
        self.assertEqual((self.folder / name).read_bytes(), before)

    def test_malformed_and_conflicting_rules(self):
        bad = [None, "invalid", [None], [rule("Unknown", 0, 1)],
               [rule("DeltaX", -1, 1)], [rule("Vertical", 0, 6)],
               [rule("Length", 1.5, 2, 5)], [rule("Length", 1, 2, -1)],
               [rule("FixY", 0, 0, "3")], [rule("FixX", 0, 0, 1), rule("FixX", 0, 0, 2)],
               [rule("Horizontal", 0, 1), rule("DeltaY", 0, 1, 2)],
               [rule("Vertical", 1, 2)] * 513]
        for i, constraints in enumerate(bad):
            with self.subTest(case=i):
                name = self.write(component(dict(bracket(), constraints=constraints)))
                self.cli("assembly", "convert", name, "bad.zasm", success=False)
                self.assertFalse((self.folder / "bad.zasm").exists())

    def test_edit_refuses_invalid_targets_and_overwrites(self):
        name = self.write(component(bracket()), component({"kind": "Plate"}))
        before = (self.folder / name).read_bytes()
        existing = self.folder / "existing.zasm"
        existing.write_bytes(b"keep")
        self.cli("assembly", "dimension", name, 1, 9, 80, existing.name, success=False)
        self.assertEqual(existing.read_bytes(), b"keep")
        # A width of 10 collapses two vertices into one even though the rules are linear.
        for part, index, value in [(0, 9, 80), (2, 9, 80), (1, 0, 80), (1, 13, 80),
                                   (1, 1, 1), (1, 2, 1), (1, 9, "nan"), (1, 9, 10)]:
            with self.subTest(part=part, index=index, value=value):
                self.cli("assembly", "dimension", name, part, index, value,
                         "bad.zasm", success=False)
                self.assertFalse((self.folder / "bad.zasm").exists())
        self.assertEqual((self.folder / name).read_bytes(), before)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=["parametric.py"], verbosity=2)
