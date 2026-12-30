"""Cross-check CAD face IDs, distance witnesses and tolerance across CLI and agent."""
import csv
import hashlib
import json
import math
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
PAIR = dict(input="case.zasm", idA=1, faceA=12, idB=1, faceB=24)


class Caliper(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "محفظه حسگر"
        self.root.mkdir()
        self.command = [AGENT, "--workspace", self.root]
        self.model = self.root / PAIR["input"]
        shutil.copyfile(ROOT / "examples/housing.zasm", self.model)
        self.before = self.model.read_bytes()

    def tearDown(self):
        self.assertEqual(self.before, self.model.read_bytes())

    def invoke(self, args, payload=None, error=False):
        result = subprocess.run(args, input=payload, capture_output=True, timeout=90)
        data = json.loads(result.stdout)
        self.assertEqual(result.returncode, int(error), data.get("error"))
        self.assertIs(data["ok"], not error)
        return data

    def call(self, tool, args, *, error=False, readonly=True):
        cmd = self.command + (["--read-only"] if readonly else [])
        return self.invoke(cmd + ["call", "zerix_" + tool], json.dumps(args).encode(), error)

    def test_pagination_and_tolerance(self):
        args = dict(input=self.model.name, id=1)
        first = self.call("faces", dict(**args, count=11))
        self.assertEqual(first["next"], 12)
        last = self.call("faces", dict(**args, first=first["next"], count=64))
        self.assertEqual(last["faceCount"], 26)
        self.assertIsNone(last["next"])
        rows = first["faces"] + last["faces"]
        self.assertEqual([r["face"] for r in rows], list(range(1, 27)))
        self.assertEqual(self.invoke([CLI, "faces", self.model, "1"])["faces"], rows)
        report = self.call("caliper", dict(**PAIR, nominalMm=2.05, toleranceMm=.05))
        self.assertEqual(report["inputSha256"], hashlib.sha256(self.before).hexdigest())
        self.assertTrue(report["withinTolerance"])
        self.assertAlmostEqual(report["distanceMm"], 2)
        self.assertAlmostEqual(report["deviationMm"], -.05)
        self.assertEqual(report["faceA"], rows[11])
        self.assertEqual(report["faceB"], rows[23])
        self.assertAlmostEqual(report["axisDistanceMm"], 0)
        self.assertAlmostEqual(report["angleDeg"], 0)
        self.assertAlmostEqual(math.dist(report["from"], report["to"]), 2)
        bad = self.call("caliper", dict(**PAIR, nominalMm=2.051, toleranceMm=.05))
        self.assertIs(bad["withinTolerance"], False)
        self.assertEqual(list(self.root.iterdir()), [self.model])

    def test_exports(self):
        job = (ROOT / "examples/caliper-job.json").read_bytes()
        rows = [s["result"] for s in self.invoke(self.command+["batch"], job)["steps"]]
        self.assertEqual(len(rows), 9)
        self.assertFalse(rows[3]["withinTolerance"])
        self.assertTrue(rows[4]["withinTolerance"])
        self.assertEqual([rows[4][key]["diameterMm"] for key in ("faceA", "faceB")], [54, 48])
        self.assertEqual(rows[6]["mode"], "mesh")
        self.assertEqual(rows[7]["mode"], "surface")
        self.assertLess(rows[6]["minMm"], 3)
        self.assertAlmostEqual(rows[7]["minMm"], 3)
        self.assertGreater(rows[6]["thinPercent"], 24)
        self.assertEqual(rows[7]["thinPercent"], 0)
        for row in rows[8]["rows"]:
            self.assertEqual(row["mode"], "surface")
            self.assertAlmostEqual(row["minMm"], row["value"])
            self.assertLessEqual(row["coveragePercent"], 100)
        with (self.root / "caliper.csv").open(newline="", encoding="utf-8-sig") as f:
            entry, = csv.DictReader(f)
        self.assertEqual(entry["withinTolerance"], "true")
        path = self.root / "housing-3.zasm"
        cmd = [CLI, "caliper", path, "1", "12", "1", "24", "3", "0.05"]
        target = self.root / "کولیس.json"
        r = self.invoke(cmd+[target])
        self.assertEqual(r["distanceMm"], rows[4]["distanceMm"])
        self.assertEqual(json.loads(target.read_bytes()), json.loads((self.root / "caliper.json").read_bytes()))
        self.invoke(cmd+[target], error=True)
        surface = self.invoke([CLI, "wall", path, "1", "3", "7", "--surface", self.root/"wall.csv"])
        self.assertEqual(surface["faces"], json.loads((self.root/"surface.json").read_bytes())["faces"])
        with (self.root / "wall.csv").open(newline="", encoding="utf-8-sig") as f:
            self.assertEqual({row["mode"] for row in csv.DictReader(f)}, {"surface"})

    def test_step_and_invalid_inputs(self):
        path = self.root / "import.step"
        self.invoke([CLI, "convert", self.model, path])
        data = self.call("faces", {"input": path.name, "id": 1})
        # STEP import can assign a different parametric frame to the same cap.
        # Compare by height, independent of topological ordering.
        for source in (self.model.name, path.name):
            faces = self.call("faces", {"input":source, "id":1})["faces"]
            caps = {round(f["center"][2]): f["normal"] for f in faces if f["type"]=="Plane"}
            self.assertEqual(set(caps), {0, 9, 10, 21, 59, 65, 72})
            for z, n in caps.items():
                self.assertAlmostEqual(n[2], -1 if z in (0,59) else 1)
        pairs = [next(f["face"] for f in data["faces"] if f["diameterMm"] and
                      math.isclose(f["diameterMm"], d)) for d in (52, 48)]
        gap = self.call("caliper", {**PAIR, "input": path.name, "faceA": pairs[0], "faceB": pairs[1]})
        self.assertAlmostEqual(gap["distanceMm"], 2)
        for update in (dict(faceA=24), dict(faceB=27), dict(idA=0), dict(idB=2), dict(toleranceMm=1),
                       dict(nominalMm=3), dict(nominalMm=3,toleranceMm=-1)):
            self.call("caliper", {**PAIR, **update}, error=True)
        for update in (dict(first=27),dict(count=65),dict(first=0)):
            self.call("faces", {"input":self.model.name, "id":1, **update}, error=True)
        self.call("caliper_export", dict(**PAIR, output="blocked.csv"), error=True)
        self.call("caliper_export", dict(**PAIR, output="../out.json"), error=True, readonly=False)
        self.assertFalse((self.root/"blocked.csv").exists())
        self.assertFalse((self.root.parent/"out.json").exists())


if __name__ == "__main__":
    AGENT, CLI = map(Path, sys.argv[1:3])
    unittest.main(argv=[sys.argv[0]], verbosity=2)
