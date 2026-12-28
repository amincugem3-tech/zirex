"""Multi-pair clearance, broad-phase safety and incomplete audit behavior."""
import argparse
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
from guard import cube, hinge, slider

EXAMPLES = Path(__file__).resolve().parents[1] / "examples"


class Audit(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Zerix بازبینی ")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.model, self.clip = "مدل.zasm", "مسیر.zmotion"
        for target, name in [(self.model, "shuttle.zasm"), (self.clip, "shuttle.zmotion")]:
            (self.root / target).write_bytes((EXAMPLES / name).read_bytes())

    def configure(self, parts, tracks):
        (self.root/self.model).write_text(json.dumps({
            "schema": "zirex.assembly/1", "title": "Test", "parts": parts}), encoding="utf-8")
        lanes = []
        for j, points in tracks.items():
            body = parts[j-1]
            lanes.append(dict(joint=j, name=body["name"], type="Slider" if body["mate"] == 5 else "Hinge",
                              axis=body["axis"], keys=[dict(time=t, value=v) for t, v in points]))
        (self.root/self.clip).write_text(json.dumps({
            "schema": "zerix.motion/1", "seconds": 4, "tracks": lanes}), encoding="utf-8")

    def command(self, *args, valid=True):
        cmd = [CLI, "assembly", *map(str, args)]
        result = subprocess.run(cmd, cwd=self.root, capture_output=True, timeout=120)
        self.assertEqual(result.returncode, 0 if valid else 1, (cmd, result.stderr[-300:], result.stdout[:300]))
        report = json.loads(result.stdout)
        self.assertIs(report["ok"], valid)
        return report

    def audit(self, scope="moving", mm=0, ms=.1, pair=512, budget=8192, saved=False):
        result = self.command("audit", self.model, self.clip, scope, mm, ms, pair, budget,
                              *(["پایش.json"] if saved else []))
        self.assertEqual(result["schema"], "zerix.audit/1")
        rows = result["rows"]
        pairs = [(r["a"], r["b"]) for r in rows]
        self.assertEqual(pairs, sorted(set(pairs)))
        self.assertTrue(all(i < j for i, j in pairs))
        self.assertEqual(len(rows), result["selected"])
        self.assertEqual(result["totalPairs"], result["selected"] + result["excluded"])
        self.assertEqual(result["checks"], sum(r["checks"] for r in rows))
        self.assertLessEqual(result["checks"], budget)
        self.assertEqual(result["unfinished"], sum(not r["resolved"] for r in rows))
        self.assertEqual(result["complete"], bool(rows) and not result["unfinished"])
        for field, status in [("violations","Violation"), ("clear","Clear"), ("unresolved","Unresolved"),
                              ("errors","Error")]:
            self.assertEqual(result[field], sum(r["status"] == status for r in rows))
        hits = [r for r in rows if r["firstHit"] is not None]
        if hits:
            first = min(hits, key=lambda row: row["firstHit"])
            self.assertEqual([result["firstA"],result["firstB"]], [first["a"],first["b"]])
            self.assertEqual(result["firstHit"], first["firstHit"])
            start = min(r["possibleFrom"] for r in rows if r["possibleFrom"] is not None)
            self.assertAlmostEqual(result["bracketMs"], 1000*(result["firstHit"] - start))
            self.assertEqual(result["resolved"], result["bracketMs"] <= ms)
        else:
            for k in ("firstA","firstB","firstHit","bracketMs"):
                self.assertIsNone(result[k])
            self.assertEqual(result["status"], "Clear" if result["complete"] else "Unresolved")
        for r in rows:
            self.assertLessEqual(r["checks"], pair)
            if r["status"] == "Clear":
                self.assertGreater(r["lowerBoundMm"], mm)
                self.assertIsNone(r["possibleFrom"])
        return result

    def test_twin_shuttle(self):
        result = self.audit(saved=True)
        self.assertEqual((result["selected"],result["violations"],result["culled"],result["checks"]),
                         (9,2,7,26))
        self.assertEqual((result["firstA"],result["firstB"]), (4,5))
        self.assertEqual(json.loads((self.root/"پایش.json").read_bytes())["rows"], result["rows"])
        self.assertTrue(result["complete"])
        for r in result["rows"]:
            if r["firstHit"] is None:
                continue
            t = {2:.602, 4:.302}[r["a"]]
            self.assertTrue(r["possibleFrom"] <= t <= r["firstHit"])
            guard = self.command("guard", self.model, self.clip, r["a"], r["b"], 0, .1, 512)
            self.assertEqual(guard["firstHit"], r["firstHit"])
            self.assertGreater(r["overlapMm3"], 0.)
        self.command("sample", "shuttle", "sample.zasm")
        other = self.command("audit", "sample.zasm", "default", "moving", 0, .1, 512, 8192)
        self.assertEqual(other["rows"], result["rows"])

    def test_scopes_and_positive_clearance(self):
        full = self.audit("all")
        self.assertEqual((full["selected"], full["firstHit"], full["violations"]), (15, 0, 5))
        rev = self.audit("5,3:4,2", mm=1)
        self.assertEqual(rev["rows"], self.audit("2,4:3,5", mm=1)["rows"])
        self.assertEqual((rev["scope"],rev["selected"],rev["violations"]), ("cross",4,2))
        self.assertTrue(rev["possibleFrom"] <= .301 <= rev["firstHit"])
        self.assertEqual(next(r for r in rev["rows"] if r["a"] == 4)["state"], "Near")

    def test_no_false_global_first_hit_when_truncated(self):
        report = self.audit(budget=8)
        self.assertTrue(report["exhausted"])
        self.assertFalse(report["resolved"] or report["complete"])
        self.assertEqual(report["possibleFrom"], 0)
        self.assertEqual((report["skipped"], report["checks"]), (1,8))
        # The second lane was not visited. The first witness is not the first real collision.
        self.assertGreater(report["firstHit"], .6)
        for budget in (13,14,25):
            limited = self.audit(budget=budget)
            self.assertFalse(limited["complete"])
            self.assertEqual(limited["checks"], budget)
        capped = self.audit(pair=8)
        self.assertTrue(capped["exhausted"])
        self.assertEqual((capped["checks"],capped["skipped"]), (16,0))
        all_pairs = self.audit("all", budget=8)
        self.assertTrue(all_pairs["resolved"])  # t=0 witness
        self.assertFalse(all_pairs["complete"])

    def test_reversal_and_common_ancestor(self):
        parts = [cube("Base"), slider(), cube("Stop",42), cube("Child",100,parent=1)]
        self.configure(parts,{2:[(0,0),(1.001,0),(1.003,20),(1.005,0),(4,0)]})
        out = self.audit(ms=.01)
        self.assertNotIn((2,4), [(r["a"],r["b"]) for r in out["rows"]])
        self.assertTrue(out["possibleFrom"] <= 1.0022 <= out["firstHit"])
        self.configure(parts,{2:[(0,0),(4,0)]})
        empty = self.audit()
        self.assertFalse(empty["resolved"])
        self.assertEqual((empty["selected"],empty["status"]), (0,"Unresolved"))
        self.assertTrue(self.audit("all")["complete"])

    def test_hinge_and_slider_bounds(self):
        self.configure([cube("Base"),hinge(),cube("Tip",195,parent=1),cube("Stop",100,200)],
                       {2:[(0,0),(4,360)]})
        out = self.audit("3:4")
        expected = 4*(math.pi/2-2*math.atan(1/39))/(2*math.pi)
        self.assertTrue(out["possibleFrom"] <= expected <= out["firstHit"])
        self.configure([cube("Left"),slider(),cube("Right",96,angles=[0,0,180]),slider("Return",2)],
                       {2:[(0,0),(4,40)],4:[(0,0),(4,40)]})
        out = self.audit("2:4")
        self.assertTrue(out["possibleFrom"] <= 2.3 <= out["firstHit"])

    def test_96_parts_bounds(self):
        parts = [cube("Base"),slider()] + [cube(f"Body {i}",20,30*i) for i in range(1,95)]
        self.configure(parts,{2:[(0,0),(4,1)]})
        full = self.audit("all",budget=8)
        self.assertEqual((full["totalPairs"],full["culled"],full["checks"]), (4560,4560,0))
        self.assertEqual(full["status"], "Clear")
        self.assertEqual(self.audit()["selected"],95)

    def test_invalid_and_overwrite(self):
        inputs = {path:path.read_bytes() for path in self.root.iterdir()}
        for scope in ("unknown","cross","1,2:2,3","2,2:4","1:","1::3","0:2","7:4","1:2.5","3:,5"):
            self.command("audit", self.model, self.clip, scope, 0, .1, 512, 8192, "bad.json", valid=False)
        for args in [(-1,.1,8,8),("nan",.1,8,8),(0,0,8,8),(0,.1,7,8),(0,.1,8,100001)]:
            self.command("audit", self.model, self.clip, "all", *args, "bad.json", valid=False)
        self.assertEqual(inputs, {p:p.read_bytes() for p in self.root.iterdir()})
        for name in ("bad.csv", "keep.json"):
            (self.root/"keep.json").write_text("keep")
            self.command("audit", self.model, self.clip, "moving", 0, .1, 512,8192,name,valid=False)
        self.assertFalse((self.root/"bad.csv").exists())
        self.assertEqual((self.root/"keep.json").read_text(), "keep")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=[__file__],verbosity=2)
