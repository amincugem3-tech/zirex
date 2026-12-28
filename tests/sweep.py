"""Whole-assembly motion sweeps, with analytic and static B-rep cross-checks.

Set ZERIX_SWEEP_STRESS=1 to also check truncation on a 65-component model.
"""
import argparse
from collections import Counter
import csv
import json
import math
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


EXAMPLES = Path(__file__).resolve().parents[1] / "examples"
STATES = {"Near": "near", "Contact": "contacts", "Interference": "interferences", "Error": "errors"}


def cube(name, x=0, y=0, z=0, **extra):
    return {"name": name, "shape": {"kind": "Plate", "length": 10, "width": 10,
            "height": 10, "fillet": 0, "count": 0}, "offset": [x, y, z], "angles": [0, 0, 0],
            "parent": -1, "mate": 0, "hole": 0, "rgb": "789abc", "density": 2.7, **extra}


def slider():
    return cube("کشویی", 20, parent=0, mate=5, source="Origin", target="Origin", axis="X",
                lower=0, upper=20, travel=7)


def track(part, number, positions):
    return {"joint": number, "type": "Hinge" if part["mate"] == 4 else "Slider",
            "axis": part["axis"], "name": part["name"],
            "keys": [{"time": t, "value": v} for t, v in positions]}


class Sweep(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix motion sweep ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.model = self.root / "مونتاژ.zasm"
        self.plan = self.root / "حرکت.zmotion"
        self.write([cube("Base"), slider(), cube("Stop", 42)])

    def write(self, parts, tracks=None):
        self.model.write_text(json.dumps({"schema":"zirex.assembly/1", "title":"Test cell",
                                         "parts":parts}), encoding="utf-8")
        if tracks is None:
            tracks = [track(parts[1], 2, [(0, 0), (2, 20), (4, 0)])]
        self.plan.write_text(json.dumps({"schema":"zerix.motion/1", "seconds":4,
                                        "tracks":tracks}), encoding="utf-8")

    def command(self, *args, success=True):
        before = [f.read_bytes() for f in (self.model, self.plan)]
        p = subprocess.run([CLI, "assembly", *map(str, args)], cwd=self.root, timeout=180,
                           stdin=subprocess.DEVNULL, capture_output=True)
        self.assertEqual(before, [f.read_bytes() for f in (self.model, self.plan)])
        self.assertEqual(p.returncode, 0 if success else 1, (p.stderr[-400:], p.stdout[:400]))
        data = json.loads(p.stdout)
        self.assertIs(data["ok"], success)
        if not success:
            self.assertTrue(data["error"])
        return data

    def sweep(self, count, limit, *output, default=False):
        result = self.command("sweep", self.model.name, "default" if default else self.plan.name,
                              count, limit, *output)
        parts = json.loads(self.model.read_bytes())["parts"]
        n = len(parts)
        self.assertEqual(result["pairs"], n*(n-1)//2)
        self.assertEqual([(p["id"], p["name"]) for p in result["parts"]],
                         [(i, p["name"]) for i, p in enumerate(parts, 1)])
        self.assertEqual((result["samples"], result["seconds"], result["clearanceMm"]), (count, 4, limit))
        self.assertEqual(result["schema"], "zerix.sweep/1")
        self.assertTrue(result["sampledOnly"])
        self.assertTrue(result["complete"])
        self.assertFalse(result["truncated"])
        self.assertEqual(result["errors"], 0)
        self.assertEqual(sum(result[k] for k in ("skipped", "checked", "reused")), count*result["pairs"])
        self.assertEqual(result["eventCount"], len(result["events"]))
        self.assertEqual(len(result["frames"]), count)
        # Reconstruct each frame from the runs. A gap in a run must break it
        # even if the same pair enters the same state again later.
        frames = [{} for _ in range(count)]
        step = 4/(count-1)
        for event in result["events"]:
            a, b = event["a"], event["b"]
            self.assertTrue(1 <= a < b <= n)
            self.assertIn(event["state"], STATES)
            start, end, worst = [round(event[k]/step) for k in ("first", "last", "time")]
            self.assertTrue(0 <= start <= worst <= end < count)
            for i, k in zip((start, end, worst), ("first", "last", "time")):
                self.assertAlmostEqual(event[k], i*step)
            self.assertEqual(event["hits"], end-start+1)
            for i in range(start, end+1):
                self.assertNotIn((a,b), frames[i])
                frames[i][a,b] = event["state"]
        for i, frame in enumerate(result["frames"]):
            self.assertAlmostEqual(frame["time"], i*step)
            totals = Counter(frames[i].values())
            for state, field in STATES.items():
                self.assertEqual(frame[field], totals[state])
        for field in STATES.values():
            self.assertEqual(result[field], sum(frame[field] for frame in result["frames"]))
        return result, frames

    @staticmethod
    def events(result, pair):
        return sorted((e for e in result["events"] if (e["a"], e["b"]) == pair),
                      key=lambda e:e["first"])

    def test_returning_slider_and_report_formats(self):
        # The 10 mm cube travels from x=20 to 40 and back, moving 2 mm per
        # sample on the outward leg. The stationary cube is centered at x=42.
        report, frames = self.sweep(21, 4, "بررسی.json")
        self.assertEqual((report["near"], report["contacts"], report["interferences"]), (4, 2, 7))
        expected = [None]*4+["Near"]*2+["Contact"]+["Interference"]*7+["Contact"]+["Near"]*2+[None]*4
        self.assertEqual([frame.get((2,3)) for frame in frames], expected)
        events = self.events(report, (2,3))
        self.assertEqual([e["state"] for e in events], ["Near","Contact","Interference","Contact","Near"])
        for event, time, gap in zip(events, [1, 1.2, 2, 2.8, 3], [2, 0, 0, 0, 2]):
            self.assertAlmostEqual(event["time"], time)
            self.assertAlmostEqual(event["gapMm"], gap)
            self.assertAlmostEqual(event["overlapMm3"], 800 if time == 2 else 0)
        saved = json.loads((self.root / "بررسی.json").read_bytes())
        for field in ("events", "parts", "frames", "samples", "complete"):
            self.assertEqual(report[field], saved[field])
        self.sweep(21, 4, "events.csv")
        with (self.root / "events.csv").open(newline="", encoding="utf-8-sig") as file:
            table = sorted(csv.DictReader(file), key=lambda row:float(row["First s"]))
        self.assertEqual(len(table), len(events))
        for row, event in zip(table, events):
            self.assertEqual((row["A"], row["B"], row["State"]), ("2", "3", event["state"]))
            self.assertEqual((row["Complete"], row["Truncated"]), ("true", "false"))
            self.assertEqual(int(row["Event count"]), len(events))
            self.assertEqual(int(row["Hits"]), event["hits"])
            for column, key in [("First s", "first"), ("Last s", "last"), ("Worst s", "time"),
                                ("Gap mm", "gapMm"), ("Overlap mm3", "overlapMm3")]:
                self.assertAlmostEqual(float(row[column]), event[key])

    def test_equal_threshold_separated_by_clear_samples(self):
        # A diagonal fixture gives a 0.2 mm gap only at the two endpoints.
        # The intervening clear samples separate the two Near events.
        self.write([cube("Base"), slider(), cube("Stop", 10, 10.2)])
        tight, frames = self.sweep(5, .199)
        self.assertFalse(tight["events"])
        self.assertEqual(frames, [{}]*5)
        report, frames = self.sweep(5, .2)
        events = self.events(report, (2,3))
        self.assertEqual([(e["first"], e["last"], e["hits"]) for e in events], [(0,0,1), (4,4,1)])
        self.assertEqual([frame.get((2,3)) for frame in frames], ["Near", None, None, None, "Near"])
        for event in events:
            self.assertAlmostEqual(event["gapMm"], .2)

    def test_disconnected_static_and_moving_rigid_pairs(self):
        # Two independent roots touch. Another touching pair translates as a
        # single rigid group and must remain visible for all 121 samples.
        self.write([cube("Base"), slider(), cube("Cap", z=10, parent=1),
                    cube("Bench", 200), cube("Clamp", 210)])
        report, frames = self.sweep(121, 0)
        self.assertGreaterEqual(report["reused"], 2*120)
        self.assertEqual(report["contacts"], 242)
        self.assertEqual(frames, [{(2,3):"Contact", (4,5):"Contact"}]*121)
        self.assertEqual(sorted(e["hits"] for e in report["events"]), [121,121])

    def test_nested_off_center_hinge_matches_static_scans(self):
        # Positive local X travel is world +Y. The hinge rotates at its left
        # face. At t=2 the tip's center is (80,60,5), 1 mm off the obstacle.
        parts = [cube("Bed", 100, 20, angles=[0,0,90]), slider(),
                 cube("Arm", 10, 0, 5, parent=1, mate=4, target="Origin", source="Left",
                      axis="Z", lower=0, upper=180, travel=0),
                 cube("Tip", 15, parent=2), cube("Obstacle", 81, 60)]
        self.write(parts, [track(parts[2], 3, [(0,0), (4,180)]),
                           track(parts[1], 2, [(0,0), (4,20)])])
        report, frames = self.sweep(5, 6)
        tip, = self.events(report, (4,5))
        self.assertEqual((tip["state"], tip["time"]), ("Interference", 2))
        self.assertAlmostEqual(tip["overlapMm3"], 900)
        for i, states in enumerate(frames):
            path = f"pose{i}.zasm"
            self.command("sequence", self.model.name, self.plan.name, i, path)
            static = self.command("scan", path, 6)
            self.assertTrue(static["complete"])
            by_pair = {(e["a"], e["b"]): e for e in static["findings"]}
            self.assertEqual(states, {key:e["state"] for key,e in by_pair.items()})
            for event in report["events"]:
                if event["time"] == i:
                    row = by_pair[event["a"],event["b"]]
                    for key in ("gapMm", "overlapMm3"):
                        self.assertAlmostEqual(event[key], row[key], delta=1e-5)

    def test_stage_and_sparse_sampling(self):
        self.model.write_bytes((EXAMPLES / "stage.zasm").read_bytes())
        plan = json.loads((EXAMPLES / "stage.zmotion").read_bytes())
        lane = next(t for t in plan["tracks"] if t["joint"] == 6)
        lane["keys"] = [{"time":0, "value":10}, {"time":2, "value":110}, {"time":4, "value":10}]
        self.plan.write_text(json.dumps(plan), encoding="utf-8")
        report, _ = self.sweep(21, 12)
        events = self.events(report, (5,6))
        self.assertEqual([e["state"] for e in events], ["Near","Contact","Interference","Contact","Near"])
        self.assertEqual(events[2]["time"], 2)
        # Two carriage corners have fillet radius 3 mm.
        self.assertAlmostEqual(events[2]["overlapMm3"], (700-18*(1-math.pi/4))*10, delta=1e-4)
        sparse, _ = self.sweep(2, 0)
        self.assertFalse(self.events(sparse, (5,6)))

    @unittest.skipUnless(os.environ.get("ZERIX_SWEEP_STRESS"), "Set ZERIX_SWEEP_STRESS=1 for the event cap check.")
    def test_event_cap_preserves_frame_totals(self):
        # 64 spaced, unconnected cubes have 2,016 distinct pair runs within
        # 1 metre. A remote slider provides motion outside that group.
        carriage = slider()
        carriage["offset"][0] = 2000
        self.write([cube("Base"), carriage] + [cube(f"Block {i}", 11*i) for i in range(1, 64)])
        result = self.command("sweep", self.model.name, self.plan.name, 2, 1000)
        self.assertTrue(result["truncated"])
        self.assertEqual(result["errors"], 0)
        self.assertEqual(result["eventCount"], 2016)
        self.assertEqual(result["near"], 4032)
        self.assertEqual([frame["near"] for frame in result["frames"]], [2016, 2016])
        self.assertEqual(len(result["events"]), 2000)

    def test_default_and_invalid_inputs_preserve_destination(self):
        default, _ = self.sweep(2, 1000, default=True)
        self.assertEqual(default["near"], 6)
        original = self.root / "keep.csv"
        original.write_bytes(b"untouched")
        for args in [(1,0), (122,0), ("2.5",1), (2,-1), (2,1000.1), (2,"nan"), (2,"inf")]:
            with self.subTest(args=args):
                self.command("sweep", self.model.name, self.plan.name, *args, "bad.csv", success=False)
                self.assertFalse((self.root/"bad.csv").exists())
        for path in (original.name, "bad.step"):
            self.command("sweep", self.model.name, self.plan.name, 2, 0, path, success=False)
        self.assertEqual(original.read_bytes(), b"untouched")
        self.assertFalse((self.root/"bad.step").exists())
        plan = json.loads(self.plan.read_bytes())
        plan["tracks"][0]["axis"] = "Y"
        self.plan.write_text(json.dumps(plan), encoding="utf-8")
        self.command("sweep", self.model.name, self.plan.name, 2, 0, "bad.csv", success=False)
        self.assertFalse((self.root/"bad.csv").exists())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
