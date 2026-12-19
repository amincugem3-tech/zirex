"""Integration checks for zerix-cli assembly commands, using Python 3.9+ only."""

import argparse
import base64
import csv
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest


def component(name="Block", shape=None, **fields):
    row = {
        "name": name, "shape": shape or {"kind": "Plate", "length": 80, "width": 50,
                                        "height": 10, "fillet": 0, "count": 0},
        "offset": [0, 0, 0], "angles": [0, 0, 0], "parent": -1, "mate": 0,
        "hole": 0, "rgb": "aBb4f1", "density": 2.7,
    }
    row.update(fields)
    return row


class AssemblyCLI(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix Assembly ")
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)

    def cli(self, *args, success=True):
        proc = subprocess.run([CLI, *map(str, args)], cwd=self.folder, capture_output=True,
                              stdin=subprocess.DEVNULL, timeout=120)
        self.assertEqual(proc.returncode, 0 if success else 1, (args, proc.stderr, proc.stdout[:300]))
        reply = json.loads(proc.stdout.decode("utf-8"))
        self.assertIs(reply["ok"], success, (args, reply))
        if not success:
            self.assertTrue(reply["error"])
        return reply

    def write(self, *parts, **overrides):
        data = {"schema": "zirex.assembly/1", "title": "Test cell", "parts": parts}
        data.update(overrides)
        path = self.folder / "test.zasm"
        path.write_text(json.dumps(data, ensure_ascii=False), encoding="utf-8")
        return path.name

    def vector(self, actual, expected):
        self.assertEqual(len(actual), 3)
        for a, b in zip(actual, expected):
            self.assertAlmostEqual(a, b, delta=1e-5)

    def test_examples(self):
        for example in ("drive", "flange"):
            with self.subTest(example=example):
                name = example + ".zasm"
                initial = self.cli("assembly", "sample", example, name)
                restored = self.cli("assembly", "inspect", name)
                rows = restored["parts"]
                self.assertEqual(initial["title"], restored["title"])
                self.assertEqual(restored["solids"], len(rows))
                self.assertEqual([r["id"] for r in rows], list(range(1, len(rows) + 1)))
                self.assertAlmostEqual(initial["massG"], sum(r["massG"] for r in rows), places=5)
                self.assertAlmostEqual(initial["volumeSumMm3"],
                                       sum(r["volumeMm3"] for r in rows), places=4)
                written = json.loads((self.folder / name).read_text(encoding="utf-8"))
                self.assertEqual(len(written["parts"]), len(rows))
                if example == "drive":
                    gears = [c["shape"] for c in written["parts"] if c["shape"]["kind"] == "Gear"]
                    self.assertEqual(sorted(g["count"] for g in gears), [18, 30])
                    self.assertEqual(gears[0]["module"], gears[1]["module"])
                    centers = [r["originMm"] for r in rows if r["type"] == "Gear"]
                    expected = sum(g["module"] * g["count"] / 2 for g in gears)
                    self.assertAlmostEqual(math.dist(*centers), expected)
                    pair = [r["id"] for r in rows if r["type"] == "Gear"]
                    mesh = self.cli("assembly", "pair", name, *pair)
                    self.assertEqual(mesh["state"], "Contact")
                    self.assertAlmostEqual(mesh["overlapMm3"], 0)
                    # Wrong phase should put the teeth inside one another.
                    written["parts"][pair[1]-1]["angles"][2] = 0
                    (self.folder / name).write_text(json.dumps(written), encoding="utf-8")
                    clash = self.cli("assembly", "pair", name, *pair)
                    self.assertEqual(clash["state"], "Interference")
                    self.assertAlmostEqual(clash["overlapMm3"], 297.906, delta=.25)
                else:
                    kinds = [r["type"] for r in rows]
                    self.assertEqual(kinds.count("Shaft"), 1)
                    self.assertEqual(kinds.count("Flange"), 2)
                    self.assertEqual(kinds.count("Bolt"), 6)
                    self.assertEqual(kinds.count("Nut"), 6)
                    hole = kinds.index("Flange") + 1
                    bolt = kinds.index("Bolt") + 1
                    nut = kinds.index("Nut") + 1
                    self.assertAlmostEqual(self.cli("assembly", "pair", name, hole, bolt)["gapMm"], .5)
                    self.assertAlmostEqual(self.cli("assembly", "pair", name, nut, bolt)["gapMm"], .05)

    def test_contact_and_clearance(self):
        for offset, state, gap, volume in [
            ([83, 54, 0], "Clearance", 5, 0),
            ([0, 0, 10], "Contact", 0, 0),
            ([60, 0, 0], "Interference", 0, 10000),
        ]:
            with self.subTest(state=state):
                name = self.write(component(), component(offset=offset))
                result = self.cli("assembly", "pair", name, 1, 2)
                self.assertEqual(result["state"], state)
                self.assertAlmostEqual(result["gapMm"], gap)
                self.assertAlmostEqual(result["overlapMm3"], volume)
        # The shaft and sleeve have overlapping bounds but a 1 mm radial gap.
        name = self.write(component(shape={"kind": "Cylinder", "length": 20, "bore": 10}),
                          component(shape={"kind": "Cylinder", "length": 8, "bore": 0}))
        self.assertAlmostEqual(self.cli("assembly", "pair", name, 2, 1)["gapMm"], 1)

    def test_cut_fuse_common(self):
        name = self.write(component(), component(offset=[60, 0, 0]))
        before = (self.folder / name).read_bytes()
        for op, volume in [("cut", 30000), ("fuse", 70000), ("common", 10000)]:
            with self.subTest(operation=op):
                path = op + ".step"
                result = self.cli("assembly", "boolean", name, 1, 2, op, path)
                self.assertEqual(result["solids"], 1)
                self.assertAlmostEqual(result["volumeMm3"], volume, places=5)
                self.assertAlmostEqual(self.cli("inspect", path)["volumeMm3"], volume, places=5)
        self.assertEqual((self.folder / name).read_bytes(), before)
        self.assertAlmostEqual(self.cli("inspect", name)["volumeSumMm3"], 80000)

    def test_stacked_chain_moves_in_parent_coordinates(self):
        bed = component(offset=[1, 2, 3], angles=[0, 0, 90])
        spacer = component(parent=0, mate=1, offset=[10, 0, 0], angles=[90, 0, 0])
        cap = component(parent=1, mate=1, offset=[2, 0, 0])
        for thickness in (10, 17):
            bed["shape"]["height"] = thickness
            name = self.write(bed, spacer, cap)
            stats = self.cli("inspect", name)
            self.vector(stats["parts"][1]["originMm"], [1, 12, 3 + thickness])
            # Parent's local Z axis lies on world X. Its local X is world Y.
            self.vector(stats["parts"][2]["originMm"], [11, 14, 3 + thickness])
            self.vector(stats["parts"][0]["lowMm"], [-24, -38, 3])
            self.vector(stats["parts"][0]["highMm"], [26, 42, 3 + thickness])

    def test_bolt_circle_follows_parent(self):
        flange = component(shape={"kind": "Flange", "count": 4, "pitch": 76},
                           offset=[11, 4, 17], angles=[0, 0, 90])
        bolt = component(shape={"kind": "Bolt"}, parent=0, mate=2, hole=1, offset=[0, 0, -2])
        for pitch in (76, 80):
            flange["shape"]["pitch"] = pitch
            name = self.write(flange, bolt)
            self.vector(self.cli("inspect", name)["parts"][1]["originMm"], [11 - pitch/2, 4, 15])
        flange["shape"]["count"] = 1
        self.cli("inspect", self.write(flange, bolt), success=False)

    def test_assembly_step_and_embedded_part(self):
        name = self.write(component(), component(offset=[100, 0, 0]))
        step = "مجموعه 1.step"
        self.cli("assembly", "convert", name, step)
        restored = self.cli("inspect", step)
        self.assertEqual(restored["solids"], 2)
        self.assertAlmostEqual(restored["volumeMm3"], 80000, places=4)
        self.vector(restored["sizeMm"], [180, 50, 10])
        payload = base64.b64encode((self.folder / step).read_bytes()).decode("ascii")
        (self.folder / step).unlink()
        embedded = self.write(component(shape={"kind": "STEP"}, step=payload, offset=[0, 0, 3]))
        self.cli("convert", embedded, "copy.zasm")
        stats = self.cli("inspect", "copy.zasm")
        self.assertEqual(stats["solids"], 2)
        self.assertEqual(len(stats["parts"]), 1)
        self.vector(stats["parts"][0]["lowMm"], [-40, -25, 3])
        self.assertAlmostEqual(stats["massG"], 216, places=5)

    def test_bill_of_materials(self):
        labels = ['موتور "A", محور', '=B2+1', '+4', '-10', '@name']
        name = self.write(*(component(label, offset=[i*100, 0, 0]) for i, label in enumerate(labels)))
        self.cli("convert", name, "parts.csv")
        with (self.folder / "parts.csv").open("r", newline="", encoding="utf-8-sig") as src:
            rows = list(csv.DictReader(src, strict=True))
        self.assertEqual(len(rows), len(labels))
        self.assertEqual([r["Name"] for r in rows], [labels[0]] + ["'" + s for s in labels[1:]])
        for i, row in enumerate(rows):
            self.assertNotIn(None, row)
            self.assertEqual(int(row["Item"]), i + 1)
            self.assertAlmostEqual(float(row["Mass g"]), 108)
            self.assertAlmostEqual(float(row["X mm"]), 100 * i)

    def test_malformed_assemblies(self):
        invalid = [
            {"schema": "zirex.assembly/2"}, {"title": ""}, {"parts": []},
            {"parts": [component()] * 97}, {"parts": [None]}, {"parts": "oops"},
        ]
        for data in invalid:
            with self.subTest(document=list(data)):
                self.cli("inspect", self.write(component(), **data), success=False)
        cases = [
            {"name": "  "}, {"name": "two\nrows"}, {"parent": 0}, {"parent": 3},
            {"parent": -2}, {"mate": 1}, {"mate": -1}, {"hole": 64},
            {"density": 0}, {"density": 31}, {"density": "2.7"}, {"offset": [1, 2]},
            {"angles": [0, None, 45]}, {"offset": [1e9, 0, 0]}, {"shape": {"kind": "invalid"}},
            {"shape": {"kind": "Plate", "height": -10}}, {"shape": {"kind": "Gear", "count": 20.1}},
            {"shape": {"kind": "Sketch", "points": [[0, 0], [1, 2, 3], [3, 0]]}},
            {"shape": {"kind": "STEP"}, "step": "%%%"},
            {"shape": {"kind": "STEP"}, "step": "bm90IFNURVA="},
        ]
        cases.extend({"rgb": c} for c in ["gg00bb", "fff", "+abcde", "0x1234", " 12345", "0000a "])
        for changes in cases:
            with self.subTest(changes=changes):
                self.cli("inspect", self.write(component(**changes)), success=False)
        self.cli("inspect", self.write(component(), component(parent=0, mate=2)), success=False)
        (self.folder / "broken.zasm").write_text('{"parts":', encoding="utf-8")
        self.cli("inspect", "broken.zasm", success=False)

    def test_no_overwrites_or_partial_results(self):
        name = self.write(component(), component(offset=[100, 0, 0]))
        original = (self.folder / name).read_bytes()
        self.cli("assembly", "convert", name, name, success=False)
        existing = self.folder / "existing.step"
        existing.write_bytes(b"keep")
        self.cli("assembly", "boolean", name, 1, 2, "fuse", existing.name, success=False)
        self.assertEqual(existing.read_bytes(), b"keep")
        for a, b in [(1, 1), (0, 2), (1, 3)]:
            self.cli("assembly", "pair", name, a, b, success=False)
        for operation in ("common", "unknown"):
            self.cli("assembly", "boolean", name, 1, 2, operation, "empty.step", success=False)
            self.assertFalse((self.folder / "empty.step").exists())
        self.assertEqual((self.folder / name).read_bytes(), original)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=["assembly_cli.py"], verbosity=2)
