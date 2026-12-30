"""Cross-check independent volumes, STEP/GLB exports, placement and both revision guards."""
import csv
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
AGENT, CLI = sys.argv[1:3]
PAIR = dict(input="before.zasm", candidate="after.zasm", beforeId=1, afterId=1, toleranceMm=0.1)


def invoke(command, args=None, fail=False):
    payload = None if args is None else json.dumps(args).encode()
    process = subprocess.run(command, input=payload, capture_output=True, timeout=120)
    data = json.loads(process.stdout)
    if process.returncode != int(fail) or data["ok"] == fail:
        raise AssertionError((process.returncode, str(data)[-500:], process.stderr[-300:]))
    return data


class Delta(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.root = Path(temp.name) / "صفحهٔ یاتاقان"
        cls.root.mkdir()
        cls.command = [AGENT, "--workspace", cls.root]
        job = json.loads((ROOT / "examples/delta-job.json").read_bytes())
        cls.results = [s["result"] for s in invoke(cls.command + ["batch"], job)["steps"]]

    def call(self, args, *, fail=False, write=False):
        cmd = self.command + ([] if write else ["--read-only"])
        name = "zerix_delta_export" if "output" in args else "zerix_delta"
        return invoke(cmd + ["call", name], args, fail)

    def test_material_balance(self):
        # Intersection lens of the shifted mounting hole, independent of the kernel.
        r, R, d = 6, 8, 3
        overlap = r*r*math.acos((d*d+r*r-R*R)/(2*d*r)) + R*R*math.acos((d*d+R*R-r*r)/(2*d*R))
        overlap -= math.sqrt((-d+r+R)*(d+r-R)*(d-r+R)*(d+r+R))/2
        removed = 16 * (math.pi*(22**2-18**2+r*r) - overlap)
        # One bore, four smaller mounting holes and two shallower rounded slots.
        net = 16*math.pi*(4*(R*R-r*r) - (22**2-18**2)) + 4*(18*8+16*math.pi)
        self.assertEqual(len(self.results), 12)
        for row in self.results[6:]:
            self.assertEqual(row["relation"], "mixed")
            self.assertAlmostEqual(row["netMm3"], net, places=5)
            self.assertAlmostEqual(row["removedMm3"], removed, places=5)
            self.assertAlmostEqual(row["addedMm3"], removed+net, places=5)
            self.assertAlmostEqual(row["commonMm3"], row["beforeMm3"]-removed, places=5)
            changes = row["changes"]
            self.assertEqual((changes["matchedCount"], changes["outsideCount"]), (25, 7))
            shifted, = [f for f in changes["rows"] if f["offsetMm"] > .01]
            self.assertAlmostEqual(shifted["offsetMm"], 3)
            self.assertAlmostEqual(shifted["deltaMm"], -4)
            self.assertEqual(sorted(round(r["deltaMm"]) for r in changes["rows"] if r["outside"]),
                             [-4, -4, -4, -4, 2, 2, 8])

    def test_exchange(self):
        report = json.loads((self.root / "delta.json").read_bytes())
        self.assertEqual(report["changes"], self.results[7]["changes"])
        with (self.root / "delta.csv").open(newline="", encoding="utf-8-sig") as f:
            rows = list(csv.DictReader(f))
        self.assertEqual(len(rows), 25)
        self.assertEqual(sum(r["outside"] == "true" for r in rows), 7)
        for region in ("added", "removed"):
            check = invoke([CLI, "inspect", self.root / (region+".step")])
            self.assertTrue(check["geometryValid"])
            self.assertEqual(check["solids"], report[region+"Solids"])
            self.assertAlmostEqual(check["volumeMm3"], report[region+"Mm3"], places=5)
        scene = (self.root / "changes.glb").read_bytes()
        self.assertEqual(struct.unpack_from("<4sII", scene), (b"glTF", 2, len(scene)))
        model = json.loads(scene[20:20+struct.unpack_from("<I", scene, 12)[0]])
        self.assertEqual([n["name"] for n in model["nodes"]], ["added", "removed", "common"])
        self.assertEqual(len(model["materials"]), 3)
        out = self.root / "مشترک.step"
        command = [CLI, "delta", self.root / "before.zasm", "1", self.root / "after.step", "1", "4", out, "common"]
        changed = invoke(command)
        self.assertEqual(changed["changes"]["outsideCount"], 1)
        self.assertAlmostEqual(invoke([CLI, "inspect", out])["volumeMm3"], report["commonMm3"], places=5)
        invoke(command, fail=True)

    def test_revisions(self):
        hash_at = lambda name: hashlib.sha256((self.root / name).read_bytes()).hexdigest()
        a, b = hash_at(PAIR["input"]), hash_at(PAIR["candidate"])
        guarded = dict(PAIR, expectedSha256=a, expectedCandidateSha256=b.upper())
        report = self.call(guarded)
        self.assertEqual((report["inputSha256"], report["candidateSha256"]), (a, b))
        for change in (dict(expectedSha256=b), dict(expectedCandidateSha256=a),
                       dict(candidate="../after.zasm"), dict(afterId=2), dict(toleranceMm=-1),
                       dict(candidate="after.zasm", region="added"), dict(frame="automatic")):
            self.call({**guarded, **change}, fail=True)
        self.call(dict(PAIR, output="blocked.csv"), fail=True)
        for change in (dict(output="after.zasm"), dict(output="../outside.json"),
                       dict(output="delta.csv"), dict(output="no.step"), dict(output="no.csv", region="added"),
                       dict(output="empty.step", candidate="before.zasm", region="added"),
                       dict(output="stale.csv", expectedCandidateSha256=a)):
            self.call({**PAIR, **change}, write=True, fail=True)
        for path in ("blocked.csv", "no.step", "no.csv", "empty.step", "stale.csv"):
            self.assertFalse((self.root / path).exists())
        self.assertEqual((a, b), (hash_at(PAIR["input"]), hash_at(PAIR["candidate"])))

    def test_placements(self):
        model = self.root / "rails.zasm"
        invoke([CLI, "assembly", "sample", "stage", model])
        cmd = [CLI, "delta", model, "2", model, "3", "0"]
        self.assertEqual(invoke(cmd)["relation"], "separate")
        local = invoke(cmd + ["--local"])
        self.assertEqual(local["relation"], "equal")
        self.assertEqual(local["frame"], "local")
        self.assertEqual(local["changedMm3"], 0)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
