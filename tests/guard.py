"""First-breach search tested against analytic slider and rotary mechanisms."""
import argparse
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest


def cube(name, x=0, y=0, z=0, **extra):
    return {"name": name, "shape": {"kind": "Plate", "length": 10, "width": 10,
            "height": 10, "fillet": 0, "count": 0}, "offset": [x, y, z], "angles": [0, 0, 0],
            "parent": -1, "mate": 0, "hole": 0, "rgb": "789abc", "density": 2.7, **extra}


def slider(name="کشویی", parent=0):
    return cube(name, 20, parent=parent, mate=5, source="Origin", target="Origin", axis="X",
                lower=0, upper=4800, travel=7)


def hinge():
    return cube("Arm", 100, 0, 5, parent=0, mate=4, source="Left", target="Origin", axis="Z",
                lower=0, upper=3600, travel=0)


class Guard(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Zerix guard ")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.model = self.root / "مونتاژ.zasm"
        self.plan = self.root / "حرکت.zmotion"
        self.write([cube("Base"), slider(), cube("Stop", 2120)], {2: [(0, 0), (4, 4800)]})

    def write(self, parts, lanes):
        self.model.write_text(json.dumps({"schema":"zirex.assembly/1", "title":"Test cell",
                                         "parts":parts}), encoding="utf-8")
        tracks = []
        for number, positions in lanes.items():
            part = parts[number-1]
            tracks.append({"joint":number, "type":"Hinge" if part["mate"] == 4 else "Slider",
                           "axis":part["axis"], "name":part["name"],
                           "keys":[{"time":t, "value":v} for t, v in positions]})
        self.plan.write_text(json.dumps({"schema":"zerix.motion/1", "seconds":4,
                                        "tracks":tracks}), encoding="utf-8")

    def command(self, *args, success=True):
        before = [f.read_bytes() for f in (self.model, self.plan)]
        p = subprocess.run([CLI, "assembly", *map(str, args)], cwd=self.root, timeout=180,
                           stdin=subprocess.DEVNULL, capture_output=True)
        self.assertEqual(before, [f.read_bytes() for f in (self.model, self.plan)])
        self.assertEqual(p.returncode, 0 if success else 1, (p.stderr[-400:], p.stdout[:400]))
        data = json.loads(p.stdout)
        self.assertIs(data["ok"], success)
        if not success:
            self.assertTrue(data["error"])
        return data

    def guard(self, a=2, b=3, clearance=0, tolerance=.1, budget=512, default=False, output=None):
        report = self.command("guard", self.model.name, "default" if default else self.plan.name,
                              a, b, clearance, tolerance, budget, *([output] if output else []))
        self.assertEqual(report["schema"], "zerix.guard/1")
        self.assertEqual({report["a"],report["b"]}, {a,b})
        self.assertEqual((report["seconds"], report["clearanceMm"], report["toleranceMs"],
                          report["budget"]), (4,clearance,tolerance,budget))
        self.assertIn(report["status"], ("Clear", "Violation", "Unresolved"))
        self.assertTrue(report["warning"])
        self.assertIsInstance(report["resolved"], bool)
        self.assertIsInstance(report["exhausted"], bool)
        self.assertLessEqual(report["checks"], budget)
        self.assertEqual(len(report["probes"]), report["checks"])
        times = [p["time"] for p in report["probes"]]
        self.assertEqual(times, sorted(set(times)))
        hits = []
        for p in report["probes"]:
            self.assertTrue(0 <= p["time"] <= 4)
            self.assertIn(p["state"], ("Clear", "Near", "Contact", "Interference"))
            self.assertGreaterEqual(p["gapMm"], 0)
            self.assertGreaterEqual(p["overlapMm3"], 0)
            if p["state"] != "Clear":
                hits.append(p["time"])
                self.assertLessEqual(p["gapMm"], max(clearance, 1.e-6)+1.e-8)
        if hits:
            self.assertEqual(report["status"], "Violation")
            self.assertEqual(report["firstHit"], min(hits))
            self.assertTrue(0 <= report["possibleFrom"] <= min(hits))
            self.assertAlmostEqual(report["bracketMs"], 1000*(min(hits)-report["possibleFrom"]))
        else:
            self.assertNotEqual(report["status"], "Violation")
            self.assertIsNone(report["firstHit"])
            self.assertIsNone(report["bracketMs"])
        if report["status"] == "Clear":
            self.assertTrue(report["resolved"])
            self.assertIsNone(report["possibleFrom"])
            self.assertGreater(report["lowerBoundMm"], clearance)
        elif report["status"] == "Unresolved":
            self.assertFalse(report["resolved"])
            self.assertTrue(0 <= report["possibleFrom"] <= 4)
        return report

    def first(self, report, expected):
        self.assertEqual(report["status"], "Violation")
        self.assertTrue(report["resolved"], (report["checks"], report["bracketMs"]))
        self.assertLessEqual(report["bracketMs"], report["toleranceMs"] + 1.e-8)
        self.assertLessEqual(report["possibleFrom"], expected + 1.e-7)
        self.assertGreaterEqual(report["firstHit"], expected - 1.e-7)

    def test_brief_crossing_between_uniform_samples(self):
        # The slider travels 40 mm per sample, passing the stop halfway
        # through a step. Each cube is only 10 mm long.
        coarse = self.command("sweep", self.model.name, self.plan.name, 121, 0)
        self.assertEqual((coarse["contacts"], coarse["interferences"], coarse["errors"]), (0,0,0))
        report = self.guard(output="گزارش.json")
        self.first(report, 2090/1200)
        for p in report["probes"]:
            separation = abs(2100-1200*p["time"]) - 10
            self.assertAlmostEqual(p["gapMm"], max(0,separation), delta=2.e-6)
            self.assertAlmostEqual(p["overlapMm3"], 100*max(0,-separation), delta=.001)
        file = json.loads((self.root/"گزارش.json").read_bytes())
        for key in ("schema", "status", "possibleFrom", "firstHit", "probes"):
            self.assertEqual(file[key], report[key])

    def test_reversed_pair_and_positive_clearance(self):
        report = self.guard(3, 2, clearance=2.5, tolerance=.01)
        self.first(report, (2090-2.5)/1200)
        witness = next(p for p in report["probes"] if p["time"] == report["firstHit"])
        self.assertEqual(witness["state"], "Near")

    def test_hidden_key_and_first_of_two_visits(self):
        # A two-millisecond outward stroke, then a later, more conspicuous visit.
        self.write([cube("Base"), slider(), cube("Stop", 42)],
                   {2: [(0,0), (1.001,0), (1.003,20), (1.005,0), (2,20), (4,0)]})
        self.first(self.guard(tolerance=.01), 1.001 + .002*12/20)

    def test_full_turn_off_center_hinge(self):
        # An eccentric track starts and ends at the same orientation. The
        # hinge's source is 5 mm left of its center. The tip orbits at R=200.
        self.write([cube("Base"), hinge(), cube("Tip", 195, parent=1), cube("Stop", 100, 200)],
                   {2: [(0,0), (4,360)]})
        # The last separating axis closes at 200 cos(t) = 5(1+cos(t)+sin(t)).
        angle = math.pi/2 - 2*math.atan(1/39)
        report = self.guard(3, 4)
        self.first(report, 4*angle/(2*math.pi))
        self.command("sequence", self.model.name, self.plan.name, report["firstHit"], "pose.zasm")
        pair = self.command("pair", "pose.zasm", 3, 4)
        self.assertIn(pair["state"], ("Contact", "Interference"))

    def test_common_motion_preserves_clearance(self):
        # Both descendants undergo ten revolutions but never change their
        # 2 mm separation. Their shared motion must not consume the budget.
        self.write([cube("Base"), hinge(), cube("A", 1000, parent=1), cube("B", 1012, parent=1)],
                   {2: [(0,0), (4,3600)]})
        report = self.guard(3, 4, clearance=1.5, budget=8)
        self.assertEqual(report["status"], "Clear")
        self.assertLessEqual(report["lowerBoundMm"], 2 + 1.e-6)
        self.first(self.guard(3, 4, clearance=2), 0)

    def test_two_approaching_sliders(self):
        self.write([cube("Left"), slider(), cube("Right", 96, angles=[0,0,180]),
                    slider("Return", parent=2)], {2: [(0,0),(4,40)], 4: [(0,0),(4,40)]})
        self.first(self.guard(2, 4), (56-10)/20)

    def test_adjacent_knots_and_static_margin(self):
        parts = [cube("Left"), slider(), cube("Right", 96, angles=[0,0,180]),
                 slider("Return", parent=2)]
        self.write(parts, {2: [(0,0),(.3,1),(4,2)], 4: [(0,0),(.1+.2,1),(4,2)]})
        result = self.guard(2, 4)
        self.assertEqual(result["status"], "Clear")
        self.assertGreater(result["lowerBoundMm"], 41.99)
        self.assertLessEqual(result["lowerBoundMm"], 42)
        self.write([cube("Base"), hinge(), cube("A", 100, parent=1), cube("B", 112, parent=1)],
                   {2: [(0,0),(4,360)]})
        uncertain = self.guard(3, 4, clearance=1.9999999)
        self.assertEqual(uncertain["status"], "Unresolved")
        self.assertEqual(uncertain["checks"], 1)
        self.assertFalse(uncertain["exhausted"])

    def test_limited_budget(self):
        # With a tiny budget and a true crossing, a missing witness must
        # never be mistaken for clearance.
        report = self.guard(tolerance=.01, budget=8)
        self.assertNotEqual(report["status"], "Clear")
        self.assertLessEqual(report["possibleFrom"], 2090/1200 + 1.e-7)
        if not report["resolved"]:
            self.assertTrue(report["exhausted"])
        else:
            self.first(report, 2090/1200)

    def test_default_and_invalid_inputs_preserve_destination(self):
        self.assertEqual(self.guard(default=True)["status"], "Violation")
        original = self.root/"keep.json"
        original.write_bytes(b"untouched")
        base = ["guard", self.model.name, self.plan.name]
        for args in [(2,2,0,1,128), (0,2,0,1,128), (1,4,0,1,128), (2,3,-1,1,128),
                     (2,3,1001,1,128), (2,3,0,.001,128), (2,3,0,101,128), (2,3,"nan",1,128),
                     (2,3,0,1,7), (2,3,0,1,4097), (2,3,0,1,"10.5")]:
            with self.subTest(args=args):
                self.command(*base, *args, "bad.json", success=False)
                self.assertFalse((self.root/"bad.json").exists())
        for path in (original.name, "bad.csv"):
            self.command(*base, 2, 3, 0, 1, 128, path, success=False)
        self.assertEqual(original.read_bytes(), b"untouched")
        self.assertFalse((self.root/"bad.csv").exists())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
