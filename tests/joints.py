"""Integration checks for named attachment points and driven joints in zerix-cli."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


def plate(length=40, width=20, height=6, **overrides):
    return dict(kind="Plate", length=length, width=width, height=height, fillet=0,
                **overrides)


def part(shape=None, **changes):
    row = dict(name="Link", shape=shape or plate(), offset=[0, 0, 0], angles=[0, 0, 0],
               parent=-1, mate=0, hole=0, rgb="7799aa", density=2.7)
    row.update(changes)
    return row


class Joints(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="Zerix joints ")
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)

    def cli(self, *args, success=True):
        result = subprocess.run([CLI, "assembly", *map(str, args)], cwd=self.root,
                                capture_output=True, stdin=subprocess.DEVNULL, timeout=120)
        self.assertEqual(result.returncode, 0 if success else 1,
                         (args, result.stderr[:300], result.stdout[:300]))
        reply = json.loads(result.stdout.decode("utf-8"))
        self.assertIs(reply["ok"], success, (args, reply))
        if not success:
            self.assertTrue(reply["error"])
        return reply

    def write(self, *parts):
        path = self.root / "source.zasm"
        data = {"schema": "zirex.assembly/1", "title": "Fixture", "parts": parts}
        path.write_text(json.dumps(data), encoding="utf-8")
        return path.name

    def origin(self, row, xyz):
        self.assertEqual(len(row["originMm"]), 3)
        for actual, expected in zip(row["originMm"], xyz):
            self.assertAlmostEqual(actual, expected, delta=1e-5)

    def test_bounds_and_rotated_child(self):
        # The plate has local bounds [-20,20] x [-10,10] x [0,6].
        locations = {"Origin": [0, 0, 0], "Center": [0, 0, 3], "Top": [0, 0, 6],
                     "Bottom": [0, 0, 0], "Left": [-20, 0, 3], "Right": [20, 0, 3],
                     "Front": [0, -10, 3], "Back": [0, 10, 3]}
        probes = [part(parent=0, mate=3, target=target, source="Origin")
                  for target in locations]
        # Turn the child's top point from +Z to +X before placing it on the right face.
        rotated = part(plate(height=4), parent=0, mate=3, target="Right", source="Top",
                       angles=[0, 90, 0], offset=[1, 0, 0])
        rows = self.cli("inspect", self.write(part(), *probes, rotated))["parts"]
        for row, xyz in zip(rows[1:-1], locations.values()):
            self.origin(row, xyz)
        self.origin(rows[-1], [17, 0, 3])

    def test_default_anchors_track_noncentered_profile(self):
        # The profile's bounding box center is (15, 7), away from its sketch origin.
        profile = dict(kind="Sketch", height=5, points=[[5, 2], [25, 2], [25, 12], [5, 12]])
        base = part(offset=[4, 5, 6], angles=[0, 0, 90])
        child = part(profile, parent=0, mate=3)
        for height in (6, 11):
            base["shape"]["height"] = height
            rows = self.cli("inspect", self.write(base, child))["parts"]
            self.origin(rows[1], [4+7, 5-15, 6+height])

    def test_both_hole_references_track_pattern_edits(self):
        for pitch, thickness, spacing in [(20, 6, 12), (31, 10, 18)]:
            base = part(plate(90, 30, thickness, count=3, diameter=6, pitch=pitch),
                        offset=[5, 8, 2], angles=[0, 0, 90])
            child = part(plate(40, 16, 5, count=2, diameter=4, pitch=spacing),
                         parent=0, mate=3, target="HoleTop", hole=0, source="Hole",
                         sourceHole=1, angles=[0, 0, 90])
            name = self.write(base, child)
            copy = f"copy-{pitch}.zasm"
            self.cli("convert", name, copy)
            row = self.cli("inspect", copy)["parts"][1]
            self.origin(row, [5+spacing/2, 8-pitch, 2+thickness])
            saved = json.loads((self.root / copy).read_text(encoding="utf-8"))["parts"][1]
            self.assertEqual((saved["target"], saved["source"], saved["sourceHole"]),
                             ("HoleTop", "Hole", 1))
            for invalid in (dict(hole=3), dict(sourceHole=2)):
                self.cli("inspect", self.write(base, dict(child, **invalid)), success=False)

    def test_flange_face_and_gear_web_holes(self):
        flange = part(dict(kind="Flange", count=4, pitch=76, height=10, rise=12))
        gear = part(dict(kind="Gear", count=24, module=2, webHoles=4, pitch=30,
                         diameter=5, height=8, bore=10))
        probe = part(parent=0, mate=3, target="HoleTop", hole=1, source="Origin")
        # A flange hole ends at the flange face below the raised hub.
        self.origin(self.cli("inspect", self.write(flange, probe))["parts"][1], [0, 38, 10])
        probe["hole"] = 2
        self.origin(self.cli("inspect", self.write(gear, probe))["parts"][1], [-15, 0, 8])
        # Gear web holes have their own count, unrelated to the tooth count.
        probe["hole"] = 4
        self.cli("inspect", self.write(gear, probe), success=False)

    def test_hinge_pivot_precedes_child_orientation(self):
        root = part(offset=[10, 20, 3], angles=[0, 0, 90])
        link = part(plate(12, 4, 2), parent=0, mate=4, target="Right", source="Left",
                    angles=[90, 0, 0], offset=[1, 2, 4], axis="Z", lower=0, upper=90, travel=0)
        end = part(parent=1, mate=3, target="Right", source="Origin")
        source = self.write(root, link, end)
        before = (self.root / source).read_bytes()
        first = self.cli("inspect", source)
        # World-space pivot (8,41,10). The link points along +Y at 0°, then −X at 90°.
        self.origin(first["parts"][1], [7, 47, 10])
        self.origin(first["parts"][2], [8, 53, 10])
        result = self.cli("joint", source, 2, 90, "بازو.zasm")
        self.assertAlmostEqual(result["massG"], first["massG"], places=5)
        for data in (result, self.cli("inspect", "بازو.zasm")):
            self.assertEqual(data["parts"][1]["travel"], 90)
            self.origin(data["parts"][1], [2, 40, 10])
            self.origin(data["parts"][2], [-4, 41, 10])
        self.assertEqual((self.root / source).read_bytes(), before)
        returned = self.cli("joint", "بازو.zasm", 2, 0, "back.zasm")
        self.origin(returned["parts"][2], [8, 53, 10])

    def test_slider_local_axis_and_dependent_hinge(self):
        rail = part(angles=[90, 0, 0])
        slider = part(plate(12, 4, 2), parent=0, mate=5, target="Top", source="Top",
                      offset=[1, 2, 3], angles=[0, 90, 0], axis="Y", lower=-5, upper=20, travel=2)
        arm = part(parent=1, mate=4, target="Origin", source="Origin",
                   axis="X", lower=-90, upper=90, travel=90)
        tip = part(parent=2, mate=3, target="Origin", source="Origin", offset=[0, 4, 0])
        source = self.write(rail, slider, arm, tip)
        for t in (-5, 1.25, 20):
            dest = f"slider-{t}.zasm"
            self.cli("joint", source, 2, t, dest)
            rows = self.cli("inspect", dest)["parts"]
            self.assertEqual(rows[1]["travel"], t)
            # Parent's Y axis points up in world space. Slider top is +2 along world X.
            self.origin(rows[1], [-1, -9, 2+t])
            self.origin(rows[2], [-1, -9, 2+t])
            self.origin(rows[3], [3, -9, 2+t])
        # Reverse just the hinge. Translation of the preceding slider must persist.
        rows = self.cli("joint", dest, 3, -90, "reverse.zasm")["parts"]
        self.origin(rows[3], [-5, -9, 22])

    def test_loft_station_anchors_follow_design(self):
        parent = part(dict(kind="Loft", length=74, width=62, height=68, midX=53, midY=37,
                           endX=46, endY=30, shiftX=15, shiftY=7, twist=35, wall=3),
                      angles=[0, 0, 90], offset=[3, 5, 7])
        inlet = part(shape=parent["shape"].copy(), parent=0, mate=3, target="Outlet",
                     source="Inlet")
        for x, y, h in ((15, 7, 68), (-5, 3, 80)):
            parent["shape"].update(shiftX=x, shiftY=y, height=h)
            rows = self.cli("inspect", self.write(parent, inlet))["parts"]
            self.origin(rows[1], [3-y, 5+x, 7+h])

    def test_invalid_references_and_joint_limits(self):
        moving = part(parent=0, mate=4, axis="Y", lower=-10, upper=10, travel=0,
                      target="Top", source="Bottom")
        for bad in [dict(parent=-1), dict(target="Hole"), dict(source="HoleTop"),
                    dict(target="Unknown"), dict(source="Unknown"), dict(axis="W"),
                    dict(travel=11), dict(travel=-11), dict(upper=-10), dict(lower=20),
                    dict(travel="0")]:
            with self.subTest(bad=bad):
                self.cli("inspect", self.write(part(), dict(moving, **bad)), success=False)

    def test_joint_edits_preserve_inputs_and_failed_outputs(self):
        moving = part(parent=0, mate=5, axis="X", lower=-5, upper=25, travel=0)
        fixed = part(parent=1, mate=3)
        source = self.write(part(), moving, fixed)
        before = (self.root / source).read_bytes()
        existing = self.root / "keep.zasm"
        existing.write_bytes(b"untouched")
        self.cli("joint", source, 2, 4, existing.name, success=False)
        self.assertEqual(existing.read_bytes(), b"untouched")
        for i, t in ((0, 2), (1, 2), (3, 2), (4, 2), (2, -5.01), (2, 26),
                     (2, "nan"), (2, "bad")):
            with self.subTest(component=i, value=t):
                self.cli("joint", source, i, t, "bad.zasm", success=False)
                self.assertFalse((self.root / "bad.zasm").exists())
        self.assertEqual((self.root / source).read_bytes(), before)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=["joints.py"], verbosity=2)
