"""Integration tests for collision reports, design changes and guarded agent jobs."""
import argparse
import csv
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
import fixture_study
from zerix_ai import Zerix, ZerixError


class MotionScan(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Zerix بازو ")
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.z = Zerix(self.folder, agent=AGENT)
        self.reader = Zerix(self.folder, agent=AGENT, read_only=True)

    def test_select_and_recheck(self):
        result = fixture_study.study(self.z)
        self.assertEqual([c["heightMm"] for c in result["candidates"] if c["qualifies"]], [40, 38])
        selected = result["selected"]
        self.assertEqual(selected["heightMm"], 40)
        self.assertEqual(selected["minJawGapsMm"], [5, 5])
        self.assertEqual(len(selected["jawLowerBoundsMm"]), 2)
        self.assertTrue(all(4.99 < gap <= 5 for gap in selected["jawLowerBoundsMm"]))
        self.assertEqual((self.folder/selected["animation"]).read_bytes()[:4], b"glTF")
        report = json.loads((self.folder/selected["report"]).read_bytes())
        self.assertEqual((report["samples"], report["interferences"]), (121, 0))
        self.assertEqual(report["inputSha256"], hashlib.sha256((self.folder/selected["input"]).read_bytes()).hexdigest())
        with self.assertRaises(ZerixError):
            fixture_study.evaluate(dict(report, truncated=True), 121, 4)
        with self.assertRaises(ValueError):
            fixture_study.study(self.z, float("nan"))

    def test_job(self):
        job = (ROOT / "examples/sweep-job.json").read_bytes()
        p = subprocess.run([AGENT, "--workspace", self.folder, "batch"], input=job,
                           capture_output=True, timeout=240)
        self.assertEqual(p.returncode, 0, (p.stdout[-800:], p.stderr))
        steps = [s["result"] for s in json.loads(p.stdout)["steps"]]
        self.assertEqual(len(steps), 8)
        for step in steps:
            data = (self.folder/step["output"]).read_bytes()
            self.assertEqual(step["sha256"], hashlib.sha256(data).hexdigest())
        base, clip, before, lower, after, pose, _, _ = steps
        self.assertEqual([x["parameters"][0]["value"] for x in (base, lower)], [51, 42])
        for model, report in [(base, before), (lower, after)]:
            self.assertEqual(report["inputSha256"], model["sha256"])
            self.assertEqual(report["clipSha256"], clip["sha256"])
            self.assertTrue(report["complete"] and report["sampledOnly"])
            self.assertFalse(report["truncated"])
            self.assertEqual((report["pairs"], report["samples"], report["errors"]), (190, 41, 0))
            self.assertEqual(report["checked"] + report["skipped"] + report["reused"], 190*41)
        self.assertEqual((before["interferences"], after["interferences"]), (16, 0))
        file = json.loads((self.folder/"conflicts.json").read_bytes())
        for key in ("events", "frames", "inputSha256", "clipSha256"):
            self.assertEqual(file[key], before[key])
        hits = [e for e in file["events"] if e["state"] == "Interference"]
        self.assertEqual(sorted((e["a"], e["b"], e["hits"], e["time"]) for e in hits),
                         [(i, 20, 4, t) for i in [15,16] for t in (1.1, 2.9)])
        self.assertEqual(pose["time"], 1.1)
        self.assertEqual((self.folder/"first-peak.png").read_bytes()[:8], b"\x89PNG\r\n\x1a\n")
        self.assertEqual((self.folder/"revised.glb").read_bytes()[:4], b"glTF")
        with (self.folder/"recheck.csv").open(newline="", encoding="utf-8-sig") as file:
            rows = list(csv.DictReader(file))
        self.assertEqual(len(rows), after["eventCount"])
        events = [e for e in rows if e["B"] == "20" and e["A"] in {"15", "16"}]
        self.assertEqual(len(events), 4)
        self.assertTrue(all(e["State"] == "Near" and float(e["Gap mm"]) == 3 for e in events))

    def test_read_only_and_guards(self):
        sample = self.z.call("zerix_sample", dict(name="fixture", output="بازو.zasm"))
        src = dict(input=sample["output"], expectedSha256=sample["sha256"])
        default = self.reader.call("zerix_sweep", src)
        self.assertEqual((default["samples"], default["clearanceMm"], default["interferences"]), (17, .2, 8))
        motion = self.z.call("zerix_keyframes", dict(src, output="حرکت.zmotion"))
        source = dict(src, clip=motion["output"], expectedClipSha256=motion["sha256"].upper())
        fine = self.reader.call("zerix_sweep", dict(source, samples=81))
        self.assertEqual(fine["clipSha256"], motion["sha256"])
        self.assertAlmostEqual(max(e["overlapMm3"] for e in fine["events"]), 504, places=5)
        for props in ({"samples":1}, {"samples":122}, {"samples":4.5}, {"clearanceMm":-1},
                      {"clearanceMm":1001}, {"expectedSha256":"a"*64}, {"expectedClipSha256":"b"*64},
                      {"clip":"../other.zmotion"}, {"output":"../other.json"}, {"output":"bad.txt"}):
            with self.assertRaises(ZerixError):
                self.z.call("zerix_sweep_export", {**source, "output":"bad.json", **props})
        with self.assertRaises(ZerixError):
            self.reader.call("zerix_sweep", dict(src, expectedClipSha256=motion["sha256"]))
        args = dict(source, output="بازبینی.json", samples=2)
        with self.assertRaises(ZerixError):
            self.reader.call("zerix_sweep_export", args)
        out = self.z.call("zerix_sweep_export", args)
        self.assertEqual(out["interferences"], 0)
        with self.assertRaises(ZerixError):
            self.z.call("zerix_sweep_export", dict(args, samples=3))
        self.assertEqual({p.name for p in self.folder.iterdir()}, {item["output"] for item in [out, motion, sample]})
        for item in [out, motion, sample]:
            self.assertEqual(hashlib.sha256((self.folder/item["output"]).read_bytes()).hexdigest(), item["sha256"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path)
    AGENT = parser.parse_args().agent.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
