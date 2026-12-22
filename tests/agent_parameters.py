#!/usr/bin/env python3
"""Check named dimensions, single-copy edits and independent CAD variant studies."""

import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest


def resolved(row):
    return {entry["name"]: entry["value"] for entry in row["parameters"]}


class Parameters(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="Zerix parameters ")
        self.addCleanup(folder.cleanup)
        self.workspace = Path(folder.name)
        self.command = [AGENT, "--workspace", self.workspace]

    def call(self, tool, *, read=False, fail=False, **args):
        command = self.command + (["--read-only"] if read else [])
        p = subprocess.run([*command, "call", "zerix_" + tool], input=json.dumps(args).encode(),
                           capture_output=True, timeout=210)
        result = json.loads(p.stdout)
        self.assertEqual(p.returncode, int(fail), result)
        self.assertEqual(result["ok"], not fail, result)
        if fail:
            self.assertTrue(result["error"])
        elif "output" in args:
            data = (self.workspace / args["output"]).read_bytes()
            self.assertEqual(hashlib.sha256(data).hexdigest(), result["sha256"])
        return result

    def link(self):
        self.call("design", output="raw.zasm", parts=[
            {"shape": {"kind": "Cylinder", "length": 10, "height": 30, "bore": 0}},
            {"shape": {"kind": "Cylinder", "length": 30, "height": 20, "bore": 12}},
        ])
        return self.call("configure", input="raw.zasm", output="fit.zasm", parameters=[
            {"name": "inner", "expression": "pin + 2 * gap"},
            {"name": "pin", "value": 12}, {"name": "gap", "value": 0.25}
        ], bindings=[{"id": 1, "field": "length", "expression": "pin"},
                     {"id": 2, "field": "bore", "expression": "inner"}])

    def test_persistence_and_unbind(self):
        job = self.link()
        read = self.call("parameters", input="fit.zasm", id=2, read=True, expectedSha256=job["sha256"])
        self.assertEqual(resolved(read), {"inner": 12.5, "pin": 12, "gap": 0.25})
        self.assertEqual(read["parts"], job["parts"][1:])
        sleeve = read["parts"][0]
        self.assertEqual(sleeve["fields"], {"length": 30, "height": 20, "bore": 12.5})
        self.assertEqual(sleeve["bindings"], [{"field": "bore", "expression": "inner", "value": 12.5}])
        self.assertFalse(self.call("parameters", input="raw.zasm")["parameters"])

        changed = self.call("configure", input="fit.zasm", output="new.zasm",
                            parameters=[{"name": "pin", "value": 14}])
        self.assertEqual(changed["parts"][0]["fields"]["length"], 14)
        self.assertEqual(changed["parts"][1]["fields"]["bore"], 14.5)
        self.assertGreater(changed["massG"], job["massG"])
        self.call("edit", fail=True, input="new.zasm", output="blocked.zasm",
                  parts=[{"id": 2, "shape": {"bore": 16}}])

        # Delete an equation and detach the field in one transaction. The old
        # dimension must remain editable without changing the saved source.
        result = self.call("configure", input="new.zasm", output="detached.zasm",
                           parameters=[{"name": "inner", "remove": True}, {"name": "gap", "remove": True}],
                           bindings=[{"id": 2, "field": "bore", "remove": True}])
        self.assertEqual(resolved(result), {"pin": 14})
        self.assertFalse(result["parts"][1]["bindings"])
        self.assertEqual(result["parts"][1]["fields"]["bore"], 14.5)
        self.call("edit", input="detached.zasm", output="manual.zasm", parts=[{"id": 2, "shape": {"bore": 16}}])
        self.assertEqual(self.call("parameters", input="fit.zasm")["inputSha256"], job["sha256"])

    def test_formula_only_comparison(self):
        self.link()
        # Equivalent at the current gap, but a future gap change will propagate differently.
        self.call("configure", input="fit.zasm", output="alternate.zasm",
                  bindings=[{"id": 1, "field": "length", "expression": "inner - 0.5"}])
        diff = self.call("compare", read=True, input="fit.zasm", candidate="alternate.zasm")
        self.assertAlmostEqual(diff["massChangeG"], 0)
        self.assertEqual(diff["equationChanges"], [
            {"slot": 1, "field": "length", "before": {"expression": "pin"},
             "after": {"expression": "inner - 0.5"}}
        ])
        self.assertEqual([(r["slot"], r["change"]) for r in diff["changes"]], [(1, "Dimension links")])

    def test_reindexed_links_and_binding_only_changes(self):
        self.link()
        # A copied pin takes slot 2 after removing the original pin.
        self.call("edit", input="fit.zasm", output="copy.zasm", remove=[1],
                  parts=[{"copyId": 1, "offset": [50, 0, 0]}])
        data = self.call("configure", input="copy.zasm", output="copied.zasm",
                         parameters=[{"name": "pin", "value": 20}])
        self.assertEqual(data["parts"][0]["fields"]["bore"], 20.5)
        self.assertEqual(data["parts"][1]["fields"]["length"], 20)
        data = self.call("configure", input="copied.zasm", output="bound.zasm",
                         bindings=[{"id": 2, "field": "height", "expression": "pin * 2"},
                                   {"id": 1, "field": "bore", "expression": "inner + 1"}])
        self.assertEqual(data["parts"][0]["fields"]["bore"], 21.5)
        self.assertEqual(data["parts"][1]["fields"]["height"], 40)
        study = self.call("variants", read=True, input="bound.zasm",
                          variants=[{"name": "Short", "values": [{"name": "pin", "value": 10}]}])
        self.assertTrue(study["complete"])
        self.assertNotIn("pair", study["rows"][0])
        self.assertAlmostEqual(study["rows"][0]["sizeMm"][2], 20, places=5)

    def test_independent_variants(self):
        job = self.link()
        files = set(self.workspace.iterdir())
        study = self.call("variants", read=True, input="fit.zasm", expectedSha256=job["sha256"],
                          variants=[
                              {"name": "Press", "values": [{"name": "gap", "value": -0.5}]},
                              {"name": "Impossible", "values": [{"name": "pin", "value": 35}]},
                              {"name": "Derived", "values": [{"name": "inner", "value": 14}]},
                              {"name": "Missing", "values": [{"name": "unused", "value": 1}]},
                              {"name": "Duplicate", "values": [{"name": "pin", "value": 13},
                                                               {"name": "pin", "value": 14}]},
                              {"name": "آزاد", "values": [{"name": "pin", "value": 16}]},
                          ], pair={"a": 1, "b": 2})
        self.assertFalse(study["complete"])
        self.assertEqual((study["succeeded"], study["failed"]), (2, 4))
        rows = study["rows"]
        self.assertEqual([r["ok"] for r in rows], [True, False, False, False, False, True])
        self.assertEqual(rows[0]["pair"]["state"], "Interference")
        self.assertAlmostEqual(rows[0]["pair"]["overlapMm3"], math.pi * (36 - 5.5**2) * 20, places=4)
        for row in rows[1:-1]:
            self.assertTrue(row["error"])
            self.assertNotIn("massG", row)
            self.assertNotIn("pair", row)
        wide = rows[-1]
        self.assertEqual(wide["name"], "آزاد")
        self.assertAlmostEqual(wide["pair"]["gapMm"], 0.25, places=6)
        self.assertEqual(wide["pair"]["state"], "Clearance")
        self.assertEqual(resolved(wide), {"inner": 16.5, "pin": 16, "gap": 0.25})
        volume = math.pi * (8**2 * 30 + (15**2 - 8.25**2) * 20)
        self.assertAlmostEqual(wide["volumeSumMm3"], volume, places=4)
        for lo, hi, size in zip(wide["lowMm"], wide["highMm"], wide["sizeMm"]):
            self.assertAlmostEqual(hi - lo, size)
            self.assertAlmostEqual(size, 30, places=5)
        self.assertEqual(set(self.workspace.iterdir()), files)
        self.assertEqual(self.call("parameters", read=True, input="fit.zasm")["inputSha256"], job["sha256"])

    def test_variant_report_files(self):
        job = self.link()
        request = {
            "input": "fit.zasm", "expectedSha256": job["sha256"],
            "report": "variants", "pair": {"a": 1, "b": 2},
            "variants": [
                {"name": "آزاد, 1", "values": [{"name": "pin", "value": 16}]},
                {"name": "Unknown input", "values": [{"name": "absent", "value": 2}]},
                {"name": "Tight", "values": [{"name": "gap", "value": -0.5}]}
            ]
        }
        for ext in ["json", "csv"]:
            summary = self.call("report", output="variants." + ext, **request)
            self.assertFalse(summary["complete"])
            self.assertEqual((summary["succeeded"], summary["failed"]), (2, 1))
        data = json.loads((self.workspace / "variants.json").read_bytes())
        self.assertEqual(data["inputSha256"], job["sha256"])
        self.assertFalse(data["complete"])
        self.assertEqual([row["ok"] for row in data["rows"]], [True, False, True])
        self.assertAlmostEqual(data["rows"][0]["pair"]["gapMm"], 0.25, places=6)
        self.assertTrue(data["rows"][1]["error"])
        self.assertGreater(data["rows"][2]["pair"]["overlapMm3"], 0)
        with (self.workspace / "variants.csv").open(encoding="utf-8-sig", newline="") as file:
            table = csv.DictReader(file)
            self.assertEqual(table.fieldnames[:2], ["Name", "Status"])
            self.assertEqual(table.fieldnames[-3:], ["Gap mm", "Overlap mm3", "Error"])
            rows = list(table)
        self.assertEqual([row["Name"] for row in rows], [v["name"] for v in request["variants"]])
        self.assertNotEqual(rows[0]["Status"], rows[1]["Status"])
        self.assertAlmostEqual(float(rows[0]["Gap mm"]), 0.25, places=6)
        self.assertTrue(rows[1]["Error"])
        self.assertFalse(rows[1]["Gap mm"])
        self.assertFalse(rows[1]["Overlap mm3"])
        self.assertAlmostEqual(float(rows[2]["Overlap mm3"]), data["rows"][2]["pair"]["overlapMm3"], places=4)

        for invalid in [
            dict(request, read=True), dict(request, limitMm=1), dict(request, samples=2),
            dict(request, report="scan"), dict(request, report="mass"),
            {"input": "fit.zasm", "report": "variants"},
            {"input": "fit.zasm", "report": "scan", "pair": request["pair"]},
        ]:
            with self.subTest(invalid=invalid):
                self.call("report", fail=True, output="blocked.json", **invalid)
                self.assertFalse((self.workspace / "blocked.json").exists())

    def test_reject_invalid_edits_and_studies(self):
        self.link()
        pin = {"name": "pin", "value": 15}
        change = {"parameters": [pin]}
        link = {"id": 1, "field": "height", "expression": "pin"}
        for request in [
            {}, {"parameters": [pin, pin]}, {"parameters": [dict(pin, expression="2 * gap")]},
            {"parameters": [{"name": "gap", "remove": True}]},
            {"parameters": [{"name": "pin", "expression": "inner"}]},
            {"parameters": [{"name": "pin", "value": 40}]},
            {"bindings": [link, link]}, {"bindings": [dict(link, field="twist")]},
            {"bindings": [dict(link, id=3)]}, {"bindings": [dict(link, expression="1 / (pin - 12)")]},
            {"bindings": [{"id": 1, "field": "height", "remove": True}]},
            dict(change, read=True), dict(change, expectedSha256="0"*64)
        ]:
            with self.subTest(request=request):
                self.call("configure", fail=True, input="fit.zasm", output="bad.zasm", **request)
                self.assertFalse((self.workspace / "bad.zasm").exists())
        self.call("configure", fail=True, input="fit.zasm", output="raw.zasm", **change)
        candidate = {"name": "Fit", "values": [pin]}
        for variants in [[], [candidate] * 2, [dict(candidate, name=str(i)) for i in range(17)]]:
            self.call("variants", fail=True, input="fit.zasm", variants=variants)
        self.call("variants", fail=True, input="fit.zasm", variants=[candidate], pair={"a": 1, "b": 1})

    def test_example_batch(self):
        path = Path(__file__).resolve().parents[1] / "examples/parameters-job.json"
        p = subprocess.run([*self.command, "batch"], input=path.read_bytes(), capture_output=True, timeout=300)
        reply = json.loads(p.stdout)
        self.assertTrue(reply["ok"], reply.get("error"))
        rows = [step["result"] for step in reply["steps"]]
        self.assertTrue(rows[2]["complete"], rows[2])
        wide = rows[2]["rows"][2]
        self.assertAlmostEqual(resolved(wide)["bore_d"], 28.4)
        self.assertAlmostEqual(wide["massG"], rows[3]["massG"])
        self.assertTrue(rows[4]["changes"])
        formula = "shaft_d + 2 * clearance"
        self.assertCountEqual(rows[4]["equationChanges"], [
            {"name": "shaft_d", "before": {"value": 24}, "after": {"value": 28}},
            {"name": "clearance", "before": {"value": 0.15}, "after": {"value": 0.2}},
            {"name": "bore_d", "before": {"value": 24.3, "expression": formula},
             "after": {"value": 28.4, "expression": formula}},
        ])
        self.assertTrue(rows[5]["complete"])
        self.assertTrue((self.workspace / "housing-wide.step").is_file())
        self.assertTrue((self.workspace / "housing-wide.png").is_file())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path)
    AGENT = parser.parse_args().agent.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
