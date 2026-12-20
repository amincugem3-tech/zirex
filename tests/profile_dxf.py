"""Read exported profile contours with ezdxf. Run with the path to zerix-cli."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

import ezdxf


BOX = [[2, 0], [22, 0], [22, 10], [2, 10]]


class ProfileDxf(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix DXF ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.project = self.root / "profile.zasm"

    def write(self, points=BOX, **fields):
        # The sketch should always be exported in its own local frame.
        base = {"name": "Base", "shape": {"kind": "Plate"}, "offset": [15, 11, 12],
                "angles": [0, 0, 45], "parent": -1, "mate": 0, "hole": 0,
                "rgb": "337799", "density": 2.7}
        item = dict(base, name="Profile", parent=0, mate=1,
                    shape={"kind": "Sketch", "points": points, **fields})
        doc = {"schema": "zirex.assembly/1", "title": "Profiles", "parts": [base, item]}
        self.project.write_text(json.dumps(doc), encoding="utf-8")

    def profile(self, offset, dest="پروفیل ۱.dxf", part=2, success=True):
        before = self.project.read_bytes()
        path = self.root / dest
        prior = path.read_bytes() if path.exists() else None
        proc = subprocess.run([CLI, "assembly", "profile", self.project.name, str(part),
                               str(offset), dest], cwd=self.root, capture_output=True,
                              stdin=subprocess.DEVNULL, timeout=120)
        self.assertEqual(self.project.read_bytes(), before)
        self.assertEqual(proc.returncode, 0 if success else 1, (proc.stderr, proc.stdout[:300]))
        reply = json.loads(proc.stdout)
        self.assertIs(reply["ok"], success)
        if not success:
            self.assertTrue(reply["error"])
            self.assertEqual(path.read_bytes() if path.exists() else None, prior)
            return
        doc = ezdxf.readfile(path)
        audit = doc.audit()
        self.assertFalse(audit.errors)
        self.assertFalse(audit.fixes)
        self.assertEqual(doc.units, 4)
        loops = []
        for entity in doc.modelspace():
            self.assertEqual(entity.dxftype(), "LWPOLYLINE")
            self.assertTrue(entity.closed)
            pts = entity.get_points("xy")
            self.assertGreaterEqual(len(pts), 3)
            self.assertNotEqual(pts[0], pts[-1])
            xs, ys = zip(*pts)
            loops.append((entity.dxf.layer, min(xs), min(ys), max(xs), max(ys)))
        self.assertEqual(reply["loops"], len(loops))
        return sorted(loops)

    def test_local_frame_and_clockwise_input(self):
        self.write(BOX[::-1])
        for offset in (0, 1.25, -2.5):
            with self.subTest(offset=offset):
                self.assertEqual(self.profile(offset, f"contour{offset}.dxf"),
                                 [("OUTLINE", 2-offset, -offset, 22+offset, 10+offset)])

    def test_solved_lathe_section(self):
        # The radius at B and C is driven to 24 by two FixX constraints.
        self.write(kind="Lathe", sweep=90, constraints=[
            {"rule": "FixX", "a": index, "b": index, "value": 24} for index in (1, 2)])
        self.assertEqual(self.profile(0), [("OUTLINE", 2, 0, 24, 10)])

    def test_thin_neck_splits(self):
        self.write([[0, 0], [10, 0], [10, 4], [20, 4], [20, 0], [30, 0],
                    [30, 10], [20, 10], [20, 6], [10, 6], [10, 10], [0, 10]])
        self.assertEqual(self.profile(-1.5), [("OUTLINE", 1.5, 1.5, 8.5, 8.5),
                                             ("OUTLINE", 21.5, 1.5, 28.5, 8.5)])

    def test_slot_closes_into_inner_loop(self):
        self.write([[0, 0], [30, 0], [30, 30], [16, 30], [16, 25], [25, 25],
                    [25, 5], [5, 5], [5, 25], [14, 25], [14, 30], [0, 30]])
        self.assertEqual(self.profile(1.5), [("INNER", 6.5, 6.5, 23.5, 23.5),
                                            ("OUTLINE", -1.5, -1.5, 31.5, 31.5)])

    def test_empty_invalid_wrong_part_and_overwrite(self):
        self.write()
        for delta in (-5, -7, 1000.1, "bad", "nan", 1e-8):
            with self.subTest(delta=delta):
                self.profile(delta, success=False)
        self.profile(0, part=1, success=False)
        self.profile(0, part=3, success=False)
        self.profile(0, dest="bad.txt", success=False)
        (self.root / "keep.dxf").write_bytes(b"keep")
        self.profile(1, dest="keep.dxf", success=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=["profile_dxf.py"], verbosity=2)
