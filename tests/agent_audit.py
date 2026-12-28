"""Integration tests for adaptive multi-pair analysis through the native Zerix tools."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "services" / "ai"))
sys.dont_write_bytecode = True
import audit
from zerix_ai import Zerix, ZerixError


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


class MotionAudit(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Zerix بازبینی ")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.z = Zerix(self.root, agent=AGENT)
        self.read = Zerix(self.root, agent=AGENT, read_only=True)

    def test_compare_scopes_job(self):
        job = (ROOT / "examples/audit-job.json").read_bytes()
        p = subprocess.run([AGENT, "--workspace", self.root, "batch"], input=job,
                           capture_output=True, timeout=240)
        self.assertEqual(p.returncode, 0, (p.stdout[-800:], p.stderr))
        results = [s["result"] for s in json.loads(p.stdout)["steps"]]
        self.assertEqual(len(results), 7)
        for r in results:
            self.assertEqual(r["sha256"], digest(self.root / r["output"]))
        base, clip, moving, cross, full, pose, animation = results
        for report, count in [(moving, 9), (cross, 4), (full, 15)]:
            self.assertTrue(report["complete"] and report["resolved"])
            self.assertEqual(report["schema"], "zerix.audit/1")
            self.assertEqual((report["selected"], report["totalPairs"]), (count, 15))
            self.assertEqual(len(report["rows"]), count)
            self.assertEqual(report["errors"], 0)
            saved = json.loads((self.root / report["output"]).read_bytes())
            self.assertEqual(saved["rows"], report["rows"])
            self.assertEqual(saved["inputSha256"], base["sha256"])
            self.assertEqual(saved["clipSha256"], clip["sha256"])
        for report in (moving, cross):
            self.assertEqual(report["violations"], 2)
            self.assertEqual((report["firstA"], report["firstB"]), (4, 5))
            self.assertTrue(report["possibleFrom"] <= .302 <= report["firstHit"])
            self.assertLessEqual(report["bracketMs"], .1)
        self.assertEqual(full["firstHit"], 0.)
        self.assertEqual(pose["time"], .305)
        pair = self.read.call("zerix_pair", dict(input=pose["output"], a=4, b=5))
        self.assertGreater(pair["overlapMm3"], 0.)
        self.assertEqual((self.root / animation["output"]).read_bytes()[:4], b"glTF")

    def test_summary_permissions_and_hashes(self):
        model = self.z.call("zerix_sample", dict(name="shuttle", output="حرکت.zasm"))
        src = dict(input=model["output"], expectedSha256=model["sha256"])
        clip = self.z.call("zerix_keyframes", dict(src, output="حرکت.zmotion"))
        call = dict(src, clip=clip["output"], expectedClipSha256=clip["sha256"].upper())
        baseline = self.read.call("zerix_audit", src)
        self.assertEqual(baseline["rows"], self.read.call("zerix_audit", call)["rows"])
        summary = self.read.call("zerix_audit", dict(call, summaryOnly=True))
        self.assertTrue(summary["rowsOmitted"])
        self.assertNotIn("rows", summary)
        self.assertEqual(summary["firstHit"], baseline["firstHit"])
        limited = self.read.call("zerix_audit", dict(call, budget=8, toleranceMs=.01))
        self.assertFalse(limited["complete"])
        self.assertNotEqual(limited["status"], "Clear")
        self.assertLessEqual(limited["checks"], 8)
        out = dict(call, output="مسیر.json", summaryOnly=True)
        with self.assertRaises(ZerixError):
            self.read.call("zerix_audit_export", out)
        for invalid in [dict(scope="cross"), dict(scope="cross", groupA=[2], groupB=[2]),
                        dict(scope="cross", groupA=[2, 2], groupB=[5]),
                        dict(scope="cross", groupA=[2.5], groupB=[5]),
                        dict(scope="cross", groupA=[2], groupB=[96]), dict(groupA=[2]),
                        dict(scope="all", groupA=[2], groupB=[5]), dict(scope="unknown"),
                        dict(expectedSha256="0"*64), dict(expectedClipSha256="0"*64),
                        dict(clearanceMm=-1), dict(toleranceMs=0), dict(pairBudget=7),
                        dict(budget=100001), dict(summaryOnly=1), dict(output="bad.csv"),
                        dict(output="../bad.json")]:
            with self.subTest(invalid=invalid), self.assertRaises(ZerixError):
                self.z.call("zerix_audit_export", {**out, **invalid})
        with self.assertRaises(ZerixError):
            self.read.call("zerix_audit", dict(src, expectedClipSha256=clip["sha256"]))
        self.assertEqual({p.name for p in self.root.iterdir()}, {model["output"], clip["output"]})
        exported = self.z.call("zerix_audit_export", out)
        self.assertNotIn("rows", exported)
        self.assertTrue(exported["rowsOmitted"])
        saved = json.loads((self.root / out["output"]).read_bytes())
        self.assertNotIn("rowsOmitted", saved)
        self.assertEqual(saved["rows"], baseline["rows"])
        with self.assertRaises(ZerixError):
            self.z.call("zerix_audit_export", dict(out, scope="all"))
        for item in (exported, model, clip):
            self.assertEqual(item["sha256"], digest(self.root / item["output"]))

    def test_shorter_motion(self):
        result = audit.study(self.z)
        self.assertEqual(result["firstPair"], [4, 5])
        self.assertEqual((result["checkedPairs"], result["clearPairs"]), (9, 9))
        before = json.loads((self.root / result["before"]).read_bytes())
        after = json.loads((self.root / result["after"]).read_bytes())
        self.assertEqual(before["inputSha256"], after["inputSha256"])
        self.assertNotEqual(before["clipSha256"], after["clipSha256"])
        self.assertEqual(before["clipSha256"], digest(self.root / result["originalClip"]))
        self.assertEqual(after["clipSha256"], digest(self.root / result["revisedClip"]))
        self.assertEqual((self.root / result["animation"]).read_bytes()[:4], b"glTF")
        for r in before["rows"]:
            if r["status"] == "Violation":
                self.assertAlmostEqual(result["stopTimes"][r["a"]], r["possibleFrom"] - .001)
        for invalid in (dict(errors=1), dict(complete=False), dict(selected=8), dict(resolved=False)):
            with self.assertRaises(ZerixError):
                audit.checked({**before, **invalid})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path)
    AGENT = parser.parse_args().agent.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
