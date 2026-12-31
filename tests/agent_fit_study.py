"""Verify matching design choices, export, revision checks and read-only study access."""
import csv
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

AGENT, CLI = sys.argv[1:3]
ROOT = Path(__file__).resolve().parents[1]
REQUEST = ROOT / "examples/fit-study.json"
STUDY = json.loads(REQUEST.read_bytes())


def invoke(command, args=None, fail=False):
    data = None if args is None else json.dumps(args).encode()
    process = subprocess.run(command, input=data, capture_output=True, timeout=150)
    result = json.loads(process.stdout)
    if process.returncode != int(fail) or result["ok"] == fail:
        raise AssertionError((process.returncode, str(result)[-500:], process.stderr[-300:]))
    return result


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


class FitStudy(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.folder = Path(temp.name) / "طرح‌های قابل ساخت"
        cls.folder.mkdir()
        cls.model = cls.folder / "housing.zasm"
        cls.agent = [AGENT, "--workspace", cls.folder]
        cls.cli = [CLI, "fit-study", cls.model, REQUEST]
        cls.save = [CLI, "fit-study-save", cls.model, REQUEST]
        invoke([CLI, "assembly", "sample", "parameters", cls.model])
        cls.study = dict(STUDY, input=cls.model.name)
        cls.report = invoke(cls.agent + ["--read-only", "call", "zerix_fit_study"], cls.study)
        cls.req = dict(cls.study, expectedSha256=cls.report["inputSha256"])

    def call(self, operation="", write=False, fail=False, **changes):
        command = self.agent + ([] if write else ["--read-only"])
        return invoke(command + ["call", "zerix_fit_study" + operation], {**self.req, **changes}, fail)

    def test_study_and_export(self):
        out = self.folder / "گزینه‌ها.csv"
        cli = invoke(self.cli + [out])
        self.assertEqual(cli["rows"], self.report["rows"])
        self.assertEqual((cli["eligibleCount"], cli["nearestIndex"], cli["balancedIndex"]), (3, 3, 4))
        self.assertEqual([r["index"] for r in cli["rows"] if r["eligible"]], [3, 4, 5])
        self.assertTrue(cli["complete"])
        invoke(self.cli + [out], fail=True)
        for ext, mime in (("json", "application/json"), ("csv", "text/csv")):
            name = "results." + ext
            saved = self.call("_export", write=True, output=name)
            self.assertEqual(saved["mimeType"], mime)
            self.assertEqual(saved["rows"], cli["rows"])
            self.assertEqual(saved["sha256"], digest(self.folder / name))
            self.call("_export", write=True, output=name, fail=True)
        self.assertEqual(out.read_bytes(), (self.folder / "results.csv").read_bytes())
        exported = json.loads((self.folder / "results.json").read_bytes())
        self.assertEqual(exported, {k: v for k, v in self.report.items() if k != "ok"})
        with out.open(newline="", encoding="utf-8-sig") as file:
            table = list(csv.DictReader(file))
        self.assertEqual(len(table), 6)
        for i, row in enumerate(table):
            hole = 24 + 2 * STUDY["values"][i]
            lo = ((hole - .02) - 24.01 * 1.00096) / 2
            hi = ((hole + .02) * 1.00046 - 23.99) / 2
            self.assertAlmostEqual(float(row["worstMarginMm"]), min(lo - .13, .18 - hi), places=11)
            self.assertEqual(row["eligible"], str(.13 <= lo and hi <= .18).lower())
            self.assertEqual(row["index"], str(i+1))
            self.assertEqual(int(row["interferences"]), 0)

    def test_save_rebuild_and_reopen(self):
        index = self.report["balancedIndex"]
        target = self.folder / "بهینه.zasm"
        model = self.call("_save", write=True, index=index, output=target.name)
        self.assertEqual(model["index"], index)
        self.assertAlmostEqual(model["value"], .158)
        self.assertEqual(model["sha256"], digest(target))
        self.call("_save", write=True, index=index, output=target.name, fail=True)
        out = self.folder / "copy.zasm"
        invoke(self.save + [str(index), out])
        invoke(self.save + [str(index), out], fail=True)
        self.assertEqual(out.read_bytes(), target.read_bytes())
        # Exercise the existing file tools against the actual saved geometry.
        ref = dict(input=model["output"], expectedSha256=model["sha256"])
        data = invoke(self.agent + ["call", "zerix_parameters"], ref)
        for i in (1, 2):
            self.assertAlmostEqual(data["parts"][i]["fields"]["bore"], 24.316)
        report = self.call(**ref, values=[.158])
        self.assertAlmostEqual(report["baseValue"], .158)
        self.assertAlmostEqual(report["rows"][0]["changeMm"], 0)
        self.assertTrue(report["rows"][0]["eligible"])
        self.assertEqual(digest(self.model), self.req["expectedSha256"])

    def test_unavailable_candidates(self):
        mixed = self.call(values=[-100., .16, .157])
        self.assertFalse(mixed["complete"])
        self.assertEqual(mixed["failed"], 1)
        self.assertTrue(mixed["rows"][0]["error"])
        self.assertFalse(mixed["rows"][1]["eligible"])
        self.assertEqual((mixed["nearestIndex"], mixed["balancedIndex"]), (3, 3))
        none = self.call(values=[.16, .155])
        self.assertTrue(none["complete"])
        self.assertIsNone(none["nearestIndex"])
        self.assertIsNone(none["balancedIndex"])
        for index in (0, 1, 6, 7):
            self.call("_save", write=True, index=index, output="blocked.zasm", fail=True)
            invoke(self.save + [str(index), self.folder / "blocked.zasm"], fail=True)
        self.assertFalse((self.folder / "blocked.zasm").exists())

    def test_permissions_revision_and_input_errors(self):
        blocked = dict(index=3, output="blocked.zasm")
        self.call("_save", fail=True, **blocked)
        self.call("_export", output="blocked.csv", fail=True)
        invoke(self.agent + ["call", "zerix_fit_study_save"], {**self.study, **blocked}, fail=True)
        self.call("_save", write=True, expectedSha256="0"*64, fail=True, **blocked)
        self.call("_save", write=True, output="blocked.csv", index=3, fail=True)
        self.call("_export", write=True, output="blocked.zasm", fail=True, values=[.158])
        for bad in (dict(parameter="bore_d"), dict(holeId=1), dict(expectedSha256="0"*64),
                    dict(values=[]), dict(values=[1, 1]), dict(values=list(range(17))),
                    dict(values=[".158"]), dict(settings={}), dict(index=3)):
            self.call(fail=True, **bad)
        invalid = self.folder / "unknown.json"
        invalid.write_text(json.dumps(dict(STUDY, unexpected=True)), encoding="utf-8")
        invoke(self.cli[:-1] + [invalid], fail=True)
        self.assertFalse(any(self.folder.glob("blocked.*")))
        self.assertEqual(digest(self.model), self.req["expectedSha256"])

    def test_mcp_readonly(self):
        args = dict(self.req, values=[.159, .155, .158])
        calls = [
            {"id": 0, "method": "initialize", "params": {"protocolVersion": "2025-06-18",
              "capabilities": {}, "clientInfo": {"name": "fit-study-tests", "version": "1"}}},
            {"method": "notifications/initialized"},
            {"id": 1, "method": "tools/list"},
            {"id": 2, "method": "tools/call", "params": {"name": "zerix_fit_study", "arguments": args}}]
        payload = "".join(json.dumps({"jsonrpc": "2.0", **call}) + "\n" for call in calls).encode()
        raw = subprocess.check_output(self.agent + ["--read-only", "stdio"], input=payload, timeout=150)
        replies = {r["id"]: r for r in map(json.loads, raw.splitlines())}
        tools = {t["name"] for t in replies[1]["result"]["tools"]}
        self.assertIn("zerix_fit_study", tools)
        self.assertNotIn("zerix_fit_study_export", tools)
        self.assertNotIn("zerix_fit_study_save", tools)
        result = replies[2]["result"]["structuredContent"]
        self.assertEqual((result["nearestIndex"], result["balancedIndex"]), (3, 3))


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
