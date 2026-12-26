#!/usr/bin/env python3
"""Exercise ordered machining, keyed anchors and sketch links through the native agent."""

import argparse
import hashlib
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest


def add(key, kind="Hole", **params):
    return {"op": "add", "key": key, "kind": kind, **params}


class Machining(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="Zerix cuts ")
        self.addCleanup(folder.cleanup)
        self.workspace = Path(folder.name)

    def call(self, tool, *, read=False, fail=False, **args):
        command = [AGENT, "--workspace", self.workspace]
        if read:
            command.append("--read-only")
        process = subprocess.run([*command, "call", "zerix_" + tool], input=json.dumps(args).encode(),
                                 timeout=210, capture_output=True)
        data = json.loads(process.stdout)
        self.assertEqual(process.returncode, int(fail), data)
        self.assertIs(data["ok"], not fail, data)
        if fail:
            self.assertTrue(data["error"])
        elif "output" in args:
            saved = (self.workspace / args["output"]).read_bytes()
            self.assertEqual(hashlib.sha256(saved).hexdigest(), data["sha256"])
        return data

    def stock(self):
        self.call("design", output="stock.zasm", parts=[
            {"density": 7.85, "shape": {"kind": "Plate", "length": 120, "width": 80, "height": 16,
                                        "fillet": 0, "count": 0}},
            {"offset": [200, 0, 0], "shape": {"kind": "Cylinder"}}
        ])

    def test_example_batch(self):
        path = Path(__file__).resolve().parents[1] / "examples/machining-job.json"
        run = subprocess.run([AGENT, "--workspace", self.workspace, "batch"], input=path.read_bytes(),
                             timeout=300, capture_output=True)
        reply = json.loads(run.stdout)
        self.assertEqual(run.returncode, 0, reply.get("error"))
        self.assertTrue(reply["ok"])
        steps = [step["result"] for step in reply["steps"]]
        self.assertEqual(len(steps), 11)
        self.assertEqual(len(steps[1]["cuts"]), 6)
        self.assertAlmostEqual(steps[3]["massG"], 557.41311, places=4)
        self.assertAlmostEqual(steps[4]["distanceMm"], 120)
        changes = {c["key"]: c for c in steps[5]["cutChanges"]}
        self.assertEqual(changes["guide"]["after"]["angle"], 12)
        self.assertEqual(changes["oil"]["after"]["position"], 2)
        self.assertEqual(changes["mount1"]["before"]["x"], -48)
        self.assertEqual(changes["mount1"]["after"]["x"], -60)
        scan = steps[6]
        self.assertTrue(scan["complete"])
        self.assertEqual((scan["pairs"], scan["contacts"], scan["interferences"]), (10, 4, 0))
        self.assertEqual(steps[9]["activeCuts"], 7)
        for step, filename in zip(steps[7:], ["base-only.step", "wide.step", "layout.dxf", "wide.png"]):
            data = (self.workspace / filename).read_bytes()
            self.assertTrue(data)
            self.assertEqual(hashlib.sha256(data).hexdigest(), step["sha256"])
        layers = (self.workspace / "layout.dxf").read_bytes().splitlines()
        self.assertIn(b"OP02_Hole_oil_THRU", layers)
        self.assertIn(b"OP03_Slot_guide_THRU", layers)

    def test_ordered_history_and_volume(self):
        self.stock()
        base = self.call("features", input="stock.zasm", id=1, read=True)
        self.assertEqual(base["cuts"], [])
        self.assertEqual(base["availableKinds"], ["Hole", "Pocket", "Slot"])
        self.assertAlmostEqual(base["volumeMm3"], 120 * 80 * 16)
        actions = [
            add("left", x=-35, width=8),
            add("feed", "Slot", x=35, width=6, length=24, angle=90),
            add("seat", "Pocket", width=16, length=32, angle=22.5, depth=4, position=2),
        ]
        first = self.call("machine", input="stock.zasm", id=1, output="v1.zasm", actions=actions,
                          expectedSha256=base["inputSha256"])
        self.assertEqual([c["key"] for c in first["cuts"]], ["left", "seat", "feed"])
        self.assertEqual([c["toPosition"] for c in first["changes"]], [1, 2, 2])
        self.assertIn("cut.feed.length", first["linkFields"])
        self.assertNotIn("cut.left.length", first["linkFields"])
        self.assertNotIn("cut.seat.angle", first["linkFields"])
        removed = (math.pi * 4**2 + (24 - 6) * 6 + math.pi * 3**2) * 16 + 32 * 16 * 4
        self.assertAlmostEqual(first["beforeVolumeMm3"], first["baseVolumeMm3"])
        self.assertAlmostEqual(first["volumeMm3"], base["volumeMm3"] - removed, places=5)
        self.assertAlmostEqual(first["removedVolumeMm3"], removed, places=5)
        self.assertAlmostEqual(first["beforeMassG"], base["massG"])
        self.assertAlmostEqual(first["massG"], first["volumeMm3"] * .00785)
        self.assertAlmostEqual(first["assemblyMassG"], base["assemblyMassG"] - removed * .00785)
        loaded = self.call("features", input="v1.zasm", id=1, read=True, expectedSha256=first["sha256"])
        self.assertEqual(loaded["cuts"], first["cuts"])
        revised = self.call("machine", input="v1.zasm", id=1, output="v2.zasm", actions=[
            {"op": "suppress", "key": "seat", "suppressed": True},
            {"op": "move", "key": "left", "position": 3},
            {"op": "update", "key": "left", "width": 10},
            {"op": "remove", "key": "feed"},
        ])
        self.assertEqual([c["key"] for c in revised["cuts"]], ["seat", "left"])
        self.assertNotIn("CutTop.seat", revised["anchors"])
        self.assertEqual(revised["changes"][1]["fromPosition"], 1)
        self.assertEqual(revised["changes"][2]["before"]["width"], 8)
        self.assertEqual(revised["changes"][2]["after"]["width"], 10)
        self.assertNotIn("after", revised["changes"][3])
        self.assertAlmostEqual(revised["removedVolumeMm3"], math.pi * 5**2 * 16, places=5)
        again = self.call("machine", input="v2.zasm", id=1, output="v3.zasm",
                          actions=[{"op": "suppress", "key": "seat", "suppressed": False}])
        self.assertAlmostEqual(again["removedVolumeMm3"], math.pi * 5**2 * 16 + 32 * 16 * 4, places=5)
        self.assertEqual(self.call("features", input="v1.zasm", id=1)["inputSha256"], first["sha256"])

    def test_sketch_and_cut_links(self):
        self.call("sample", name="bracket", output="base.zasm")
        self.call("machine", input="base.zasm", output="holes.zasm", id=1,
                  actions=[add("edge", x=52, y=5, width=6), add("fixed", x=5, y=25, width=4)])
        links = [{"id": 1, "field": name, "expression": formula} for name, formula in (
            ("constraint.3", "span"), ("cut.edge.x", "span - 8"), ("cut.edge.width", "bore")
        )]
        linked = self.call("configure", input="holes.zasm", output="linked.zasm",
                           parameters=[{"name": "span", "value": 60}, {"name": "bore", "value": 6}],
                           bindings=links)
        initial = self.call("features", input="linked.zasm", id=1, read=True)
        self.assertAlmostEqual(initial["baseVolumeMm3"], (60 * 10 + 30 * 10) * 25, places=5)
        moved = self.call("machine", input="linked.zasm", output="moved.zasm", id=1, actions=[
            {"op": "move", "key": "edge", "position": 2},
            {"op": "update", "key": "edge", "y": 5.5},
        ])
        self.assertEqual(moved["bindings"], initial["bindings"])
        self.assertEqual(moved["cuts"][1]["key"], "edge")
        wide = self.call("configure", input="moved.zasm", output="wide.zasm",
                         parameters=[{"name": "span", "value": 80}, {"name": "bore", "value": 7}])
        actual = self.call("features", input="wide.zasm", id=1, read=True)
        self.assertEqual(actual["cuts"][1]["x"], 72)
        self.assertEqual(actual["cuts"][1]["width"], 7)
        self.assertEqual(actual["cuts"][0]["x"], 5)
        self.assertAlmostEqual(actual["baseVolumeMm3"], (80 * 10 + 30 * 10) * 25, places=5)
        self.assertAlmostEqual(actual["removedVolumeMm3"], math.pi * (3.5**2 + 2**2) * 25, places=5)
        self.assertAlmostEqual(actual["massG"], wide["massG"])
        self.assertAlmostEqual(wide["sizeMm"][0], 80, places=4)
        delta = self.call("compare", input="linked.zasm", candidate="wide.zasm", read=True)
        self.assertAlmostEqual(delta["massChangeG"], wide["massG"] - linked["massG"])
        self.assertEqual([item["slot"] for item in delta["changes"]], [1])
        for edit in [{"op": "remove"}, {"op": "update", "x": 61}, {"op": "update", "width": 7}]:
            self.call("machine", fail=True, input="wide.zasm", id=1, output="bad.zasm",
                      actions=[dict(edit, key="edge")])
        self.call("dimension", fail=True, input="wide.zasm", id=1, rule=3, value=70, output="bad.zasm")
        self.assertFalse((self.workspace / "bad.zasm").exists())
        self.call("pattern", input="wide.zasm", output="pair.zasm", id=1, mode="grid", columns=2, dx=100)
        pair = self.call("configure", input="pair.zasm", output="pair90.zasm",
                         parameters=[{"name": "span", "value": 90}])
        for part in pair["parts"]:
            self.assertEqual(part["fields"]["cut.edge.x"], 82)
            self.assertEqual(part["fields"]["constraint.3"], 90)

    def test_cut_anchors_follow_the_key(self):
        self.stock()
        self.call("machine", input="stock.zasm", output="plate.zasm", id=1,
                  actions=[add("seat", "Pocket", x=15, width=20, length=24, depth=4), add("dowel", x=-25)])
        def measure(path):
            return self.call("measure", read=True, input=path, **{
                "from": {"id": 1, "anchor": "CutTop.seat"},
                "to": {"id": 1, "anchor": "CutFloor.seat"},
            })
        self.assertAlmostEqual(measure("plate.zasm")["distanceMm"], 4, places=5)
        self.call("edit", input="plate.zasm", output="assembly.zasm", parts=[
            {"parentId": 1, "mate": "Fixed", "target": "CutTop.seat", "source": "Bottom",
             "shape": {"kind": "Cylinder", "height": 10, "length": 12, "bore": 0}}
        ])
        self.call("machine", input="assembly.zasm", output="revised.zasm", id=1, actions=[
            {"op": "move", "key": "seat", "position": 2},
            {"op": "update", "key": "seat", "x": 26, "y": 6, "depth": 7},
        ])
        after = self.call("inspect", input="revised.zasm")
        for actual, expected in zip(after["parts"][2]["originMm"], [26, 6, 16]):
            self.assertAlmostEqual(actual, expected, places=5)
        self.assertAlmostEqual(measure("revised.zasm")["distanceMm"], 7, places=5)
        for action in [{"op": "suppress", "suppressed": True}, {"op": "remove"}]:
            self.call("machine", fail=True, input="revised.zasm", id=1, output="broken.zasm",
                      actions=[dict(action, key="seat")])
        # A new hole must not silently inherit the pocket's attached cylinder.
        reply = self.call("machine", fail=True, input="revised.zasm", id=1, output="broken.zasm",
                          actions=[{"op": "remove", "key": "seat"}, add("seat", x=35)])
        self.assertIn("fresh key", reply["error"])
        self.assertFalse((self.workspace / "broken.zasm").exists())

    def test_bad_history_never_publishes(self):
        self.stock()
        self.assertFalse(self.call("features", input="stock.zasm", id=2)["availableKinds"])
        self.call("features", fail=True, input="stock.zasm", id=3)
        first = add("first", x=-20)
        normal = {"input": "stock.zasm", "id": 1, "output": "bad.zasm", "actions": [first]}
        before = (self.workspace / "stock.zasm").read_bytes()
        for patch in [{"read": True}, {"id": 2}, {"expectedSha256": "0"*64}, {"output": "stock.zasm"},
                      {"output": "bad.step"}, {"actions": []}]:
            self.call("machine", fail=True, **{**normal, **patch})
        for action in [first, add("2bad"), add("long" * 9), add("cut", angle=5), add("tiny", depth=.01),
                       add("deep", depth=16), add("off", x=1000), add("same", x=-20), add("flat", "Slot", length=8),
                       {"op": "add", "key": "other"}, {"op": "update", "key": "first", "kind": "Pocket"},
                       {"op": "remove", "key": "missing"}, {"op": "remove", "key": "first", "x": 1},
                       {"op": "move", "key": "first", "position": 2}, {"op": "suppress", "key": "first"}]:
            with self.subTest(action=action):
                self.call("machine", fail=True, **{**normal, "actions": [first, action]})
                self.assertFalse((self.workspace / "bad.zasm").exists())
        self.assertEqual((self.workspace / "stock.zasm").read_bytes(), before)
        self.assertEqual(list(self.workspace.iterdir()), [self.workspace / "stock.zasm"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path)
    AGENT = parser.parse_args().agent.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
