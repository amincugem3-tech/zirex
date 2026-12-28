"""Regression tests for the Zerix guard tools on real motion files."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "services" / "ai"))
sys.dont_write_bytecode = True
from zerix_ai import Zerix, ZerixError


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


class GuardTools(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Zerix فاصله ")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.z = Zerix(self.root, agent=AGENT)
        self.read = Zerix(self.root, agent=AGENT, read_only=True)

    def test_subframe_and_guards(self):
        for f in ("dash.zasm", "dash.zmotion"):
            shutil.copyfile(ROOT/"examples"/f, self.root/f)
        src = dict(input="dash.zasm", clip="dash.zmotion", a=2, b=3,
                   expectedSha256=digest(self.root/"dash.zasm"),
                   expectedClipSha256=digest(self.root/"dash.zmotion"))
        result = self.read.call("zerix_guard", dict(src, toleranceMs=.1))
        self.assertEqual(result["status"], "Violation")
        self.assertTrue(result["resolved"])
        self.assertLessEqual(result["possibleFrom"], .602)
        self.assertGreaterEqual(result["firstHit"], .602-1e-8)
        self.assertLessEqual(result["bracketMs"], .1)
        self.assertLess(result["checks"], 121)
        self.assertEqual(result["clipSha256"], src["expectedClipSha256"])
        limited = self.read.call("zerix_guard", dict(src, toleranceMs=.01, budget=8))
        self.assertTrue(limited["exhausted"])
        self.assertFalse(limited["resolved"])
        self.assertNotEqual(limited["status"], "Clear")
        destination = "بررسی.json"
        request = dict(src, output=destination, toleranceMs=.1)
        with self.assertRaises(ZerixError):
            self.read.call("zerix_guard_export", request)
        for override in (dict(a=3), dict(b=100), dict(toleranceMs=.001), dict(budget=8.5),
                         dict(budget=4097), dict(clearanceMm=-1), dict(output="bad.csv"),
                         dict(output="../bad.json"), dict(expectedSha256="0"*64),
                         dict(expectedClipSha256="0"*64)):
            with self.assertRaises(ZerixError):
                self.z.call("zerix_guard_export", {**request, **override})
        self.assertFalse((self.root/destination).exists())
        exported = self.z.call("zerix_guard_export", request)
        report = json.loads((self.root/destination).read_bytes())
        self.assertEqual(report["inputSha256"], src["expectedSha256"])
        self.assertEqual(report["clipSha256"], src["expectedClipSha256"])
        self.assertEqual(report["probes"], result["probes"])
        with self.assertRaises(ZerixError):
            self.z.call("zerix_guard_export", dict(request, toleranceMs=1))
        self.assertEqual(exported["sha256"], digest(self.root/destination))
        self.assertEqual(src["expectedSha256"], digest(self.root/src["input"]))
        self.assertEqual(src["expectedClipSha256"], digest(self.root/src["clip"]))

    def test_builtin_dash(self):
        self.z.call("zerix_sample", dict(name="dash", output="fast.zasm"))
        clip = self.z.call("zerix_keyframes", dict(input="fast.zasm", output="fast.zmotion"))
        self.assertEqual(clip["seconds"], 1.2)
        self.assertEqual(clip["tracks"][0]["keys"],
                         json.loads((ROOT/"examples/dash.zmotion").read_bytes())["tracks"][0]["keys"])
        request = dict(input="fast.zasm", a=2, b=3, toleranceMs=.1)
        result = self.read.call("zerix_guard", request)
        self.assertEqual(result["status"], "Violation")
        self.assertTrue(result["possibleFrom"] <= .602 <= result["firstHit"])
        self.assertEqual(result["probes"], self.read.call("zerix_guard", dict(request, clip="fast.zmotion"))["probes"])

    def test_robot_job(self):
        job = (ROOT/"examples/guard-job.json").read_bytes()
        p = subprocess.run([AGENT, "--workspace", self.root, "batch"], input=job,
                           capture_output=True, timeout=240)
        self.assertEqual(p.returncode, 0, (p.stdout[-800:], p.stderr))
        rows = [s["result"] for s in json.loads(p.stdout)["steps"]]
        self.assertEqual(len(rows), 7)
        for row in rows:
            self.assertEqual(row["sha256"], digest(self.root/row["output"]))
        source, clip, hit, selected, left, right, scene = rows
        self.assertEqual(hit["inputSha256"], source["sha256"])
        self.assertEqual(hit["status"], "Violation")
        self.assertTrue(hit["resolved"])
        self.assertLess(hit["firstHit"], 1.)
        self.assertEqual((left["a"], right["a"]), (15, 16))
        for report in (left, right):
            self.assertEqual(report["status"], "Clear")
            self.assertIsNone(report["firstHit"])
            self.assertIsNone(report["possibleFrom"])
            self.assertTrue(report["resolved"])
            self.assertGreater(report["lowerBoundMm"], 4.99)
            self.assertLessEqual(report["lowerBoundMm"], 5.)
            self.assertEqual(report["clipSha256"], clip["sha256"])
            self.assertEqual(report["inputSha256"], selected["sha256"])
        self.assertEqual((self.root/scene["output"]).read_bytes()[:4], b"glTF")
        uncertain = self.read.call("zerix_guard", dict(input=selected["output"], a=15, b=20,
                                                      clearanceMm=4.9999999, budget=8))
        self.assertEqual(uncertain["status"], "Unresolved")
        self.assertTrue(uncertain["exhausted"])
        self.assertFalse(uncertain["resolved"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path)
    AGENT = parser.parse_args().agent.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
