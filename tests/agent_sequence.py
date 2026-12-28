"""Cross-check motion authoring, trajectory measurements and export through the agent and CLI."""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "services" / "ai"))
sys.dont_write_bytecode = True
from zerix_ai import Zerix, ZerixError


class SequenceTools(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Zerix ربات ")
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.z = Zerix(self.folder, agent=AGENT)
        self.read = Zerix(self.folder, agent=AGENT, read_only=True)
        base = self.z.call("zerix_sample", {"name":"stage", "output":"stage.zasm"})
        self.src = {"input":"stage.zasm", "expectedSha256":base["sha256"]}

    def test_motion_authoring(self):
        keys = [{"time":0, "value":10}, {"time":1, "value":110}, {"time":2, "value":10}]
        clip = {"seconds":2, "tracks":[{"joint":6, "keys":keys}], "output":"مسیر.zmotion"}
        saved = self.z.call("zerix_keyframes", {**self.src, **clip})
        src = dict(self.src, clip=clip["output"], expectedClipSha256=saved["sha256"].upper())
        p = self.read.call("zerix_sequence", dict(src, time=.25))
        self.assertEqual(p["pose"]["parts"][5]["travel"], 35)
        self.assertEqual(p["pose"]["parts"][7]["travel"], 42)
        self.assertEqual(p["tracks"][0]["keys"], keys)
        self.assertEqual(p["clipSha256"], saved["sha256"])
        data = self.read.call("zerix_trace", dict(src, id=6, samples=21, other=5))
        self.assertAlmostEqual(data["sampledLengthMm"], 200)
        self.assertEqual((data["contacts"], data["interferences"]), (2,1))
        # Two outside corners have a 3 mm radius.
        self.assertAlmostEqual(data["maxOverlapMm3"], (10*70 - 2*3**2*(1-math.pi/4))*10, places=4)
        self.assertEqual(data["rows"][10]["state"], "Interference")
        self.assertAlmostEqual(data["rows"][0]["gapMm"], 90)
        out = self.z.call("zerix_trace_export", dict(src, id=6, samples=21, other=5, output="حرکت.csv"))
        with (self.folder/out["output"]).open(newline="", encoding="utf-8-sig") as file:
            table = list(csv.reader(file))
        self.assertEqual(len(table), 22)
        self.assertEqual(table[11][5], "Interference")
        self.assertAlmostEqual(float(table[11][7]), data["maxOverlapMm3"])
        self.assertAlmostEqual(float(table[-1][4]), 200)
        p = subprocess.run([CLI, "assembly", "sequence", "stage.zasm", clip["output"], "trace",
                            "6", "21", "5"], cwd=self.folder, capture_output=True, timeout=100)
        self.assertEqual(p.returncode, 0, (p.stdout, p.stderr))
        self.assertEqual(json.loads(p.stdout)["rows"], data["rows"])
        self.assertIn(clip["output"], {row["name"] for row in self.read.call("zerix_files")["files"]})

    def test_conflicts_and_permissions(self):
        clip = self.z.call("zerix_keyframes", dict(self.src, seconds=7.5, output="key.zmotion"))
        self.assertTrue(all(t["keys"][-1]["time"] == 7.5 for t in clip["tracks"]))
        self.assertEqual([t["joint"] for t in clip["tracks"]], [6,8])
        src = dict(self.src, clip="key.zmotion", expectedClipSha256=clip["sha256"])
        with self.assertRaises(ZerixError):
            self.read.call("zerix_keyframes", dict(self.src, output="blocked.zmotion"))
        for props in ({"clip":"../bad.zmotion"}, {"time":7.6}, {"time":-1},
                      {"expectedClipSha256":"a"*64}, {"expectedSha256":"a"*64}):
            with self.assertRaises(ZerixError):
                self.z.call("zerix_sequence_export", {**src, "output":"blocked.zasm", "time":0, **props})
        for props in ({"output":"key.zmotion"}, {"output":"../out.glb"}, {"output":"bad.zasm"},
                      {"output":"bad.glb", "time":1}):
            with self.assertRaises(ZerixError):
                self.z.call("zerix_sequence_export", {**src, **props})
        with self.assertRaises(ZerixError):
            self.read.call("zerix_sequence", dict(self.src, expectedClipSha256=clip["sha256"]))
        with self.assertRaises(ZerixError):
            self.z.call("zerix_keyframes", dict(self.src, output="key.zmotion"))
        for props in ({"id":0}, {"id":6, "other":6}, {"id":6, "samples":122}, {"id":1, "samples":1}):
            with self.assertRaises(ZerixError):
                self.z.call("zerix_trace_export", {**src, "output":"out.csv", **props})
        keys = [{"time":0,"value":10},{"time":4,"value":30}]
        lane = {"joint":6, "keys":keys}
        for tracks in ([lane,lane], [dict(lane,joint=1)], [dict(lane,keys=keys[::-1])],
                       [dict(lane,keys=[keys[0],{"time":4,"value":111}])], [dict(lane,unknown=0)]):
            with self.assertRaises(ZerixError):
                self.z.call("zerix_keyframes", dict(self.src, tracks=tracks, output="bad.zmotion"))
        self.assertEqual({p.name for p in self.folder.iterdir()}, {"stage.zasm","key.zmotion"})
        self.assertEqual(hashlib.sha256((self.folder/"key.zmotion").read_bytes()).hexdigest(), clip["sha256"])

    def test_robot_job(self):
        job = (ROOT/"examples/sequence-job.json").read_bytes()
        p = subprocess.run([AGENT, "--workspace", self.folder, "batch"], input=job,
                           capture_output=True, timeout=180)
        self.assertEqual(p.returncode, 0, (p.stdout[-800:], p.stderr))
        steps = [s["result"] for s in json.loads(p.stdout)["steps"]]
        self.assertEqual(len(steps), 7)
        self.assertEqual([t["joint"] for t in steps[1]["tracks"]], [5,9,13,14])
        self.assertEqual(steps[2]["pose"], steps[4]["pose"])
        self.assertAlmostEqual(math.dist(steps[2]["pose"]["parts"][13]["originMm"], [185,0,74]), 0)
        self.assertEqual((self.folder/"cycle.glb").read_bytes()[:4], b"glTF")
        self.assertEqual((self.folder/"reach.png").read_bytes()[:8], b"\x89PNG\r\n\x1a\n")
        report = steps[5]
        self.assertEqual((report["interferences"], report["contacts"]), (0,0))
        self.assertAlmostEqual(report["sampledLengthMm"], 385.045024, places=5)
        self.assertAlmostEqual(report["minGapMm"], 94.415749, places=5)
        self.assertEqual(report["rows"][0]["originMm"], report["rows"][-1]["originMm"])
        self.assertEqual(len(report["rows"]), 81)
        for row in report["rows"]:
            t = row["time"]
            t = min(t, 4-t)
            a = math.radians(-45+90*min(1,max(0,(t-.5)/1.3)))
            z = 74-35*max(0,1-t/.5,1-(2-t)/.2)
            xyz = [100*math.cos(a)+85*math.cos(-a/3),100*math.sin(a)+85*math.sin(-a/3),z]
            self.assertLess(math.dist(xyz,row["originMm"]),1e-6)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path)
    parser.add_argument("cli", type=Path)
    options = parser.parse_args()
    AGENT = options.agent.resolve(strict=True)
    CLI = options.cli.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
