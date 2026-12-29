"""Contract checks shared by the Windows and Linux Zerix automation builds."""
import argparse
import base64
import csv
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "services" / "ai"))
sys.dont_write_bytecode = True
from zerix_ai import Zerix, ZerixError


class AgentContract(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Zerix ")
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name) / "طرح"
        self.folder.mkdir()
        self.command = [AGENT, "--workspace", self.folder]
        self.client = Zerix(self.folder, agent=AGENT)

    def test_api_surface(self):
        actual = self.client.tools()
        manifest = json.loads((ROOT / "schemas/tools-v1.json").read_bytes())
        self.assertEqual(actual, manifest["tools"], "Update and review the published tool manifest.")
        names = {t["name"] for t in actual}
        self.assertEqual(len(names), len(actual))
        for tool in actual:
            schema = tool["inputSchema"]
            self.assertFalse(schema["additionalProperties"])
            self.assertEqual(tool["annotations"]["readOnlyHint"], "output" not in schema["properties"])
            self.assertTrue(set(schema.get("required", [])) <= set(schema["properties"]))
        live = Zerix(self.folder, agent=AGENT, live="0"*32)
        live_tools = live.tools()
        published = json.loads((ROOT / "schemas/tools-live-v1.json").read_bytes())
        self.assertEqual(live_tools, published["tools"])
        self.assertEqual([t for t in live_tools if not t["name"].startswith("zerix_live_")], actual)
        view = next(t for t in live_tools if t["name"] == "zerix_live_view")
        self.assertTrue(view["annotations"]["destructiveHint"])
        bookmark = view["inputSchema"]["properties"]["bookmark"]
        self.assertFalse(bookmark["additionalProperties"])
        self.assertEqual(set(bookmark["required"]), {"slot", "action"})
        fields = bookmark["properties"]
        self.assertEqual(set(fields["action"]["enum"]), {"save", "recall", "delete"})
        self.assertEqual((fields["slot"]["minimum"], fields["slot"]["maximum"]), (1, 9))
        self.assertEqual(fields["label"]["maxLength"], 40)
        readonly = Zerix(self.folder, agent=AGENT, live="0"*32, read_only=True).tools()
        self.assertEqual(readonly, [t for t in live_tools if t["annotations"]["readOnlyHint"]])
        kinds = (ROOT / "ports/Mechanics.h").read_text(encoding="utf-8")
        declared = re.search(r"enum class Kind\s*\{([^}]+)", kinds).group(1)
        native = {k.strip() for k in declared.split(",")} - {"Step"}
        catalog = self.client.call("zerix_catalog")
        self.assertEqual({p["shape"]["kind"] for p in catalog["presets"]}, native)
        # Each new assembly command must get an automation entry, or an explicit mapping.
        source = (ROOT / "adapters/Assembly.cpp").read_text(encoding="utf-8")
        commands = set(re.findall(r'\bop\s*==\s*"([a-z]+)"', source))
        self.assertTrue(commands)
        # The CLI uses optional output files, MCP splits analysis from publication.
        mapping = {"audit": {"zerix_audit", "zerix_audit_export"},
                   "guard": {"zerix_guard", "zerix_guard_export"},
                   "sweep": {"zerix_sweep", "zerix_sweep_export"},
                   "sequence": {"zerix_sequence", "zerix_sequence_export", "zerix_keyframes", "zerix_trace", "zerix_trace_export"},
                   "unfold": {"zerix_unfold", "zerix_unfold_export"},
                   "section": {"zerix_section", "zerix_section_export"},
                   "sections": {"zerix_section_study", "zerix_section_study_export"}}
        self.assertTrue(mapping.keys() <= commands)
        for command in commands:
            required = mapping.get(command, {"zerix_" + command})
            self.assertEqual(required - names, set(), command)
        allowed = {t["name"] for t in readonly}
        for read in ("zerix_audit", "zerix_guard", "zerix_sweep", "zerix_sequence", "zerix_trace", "zerix_unfold", "zerix_section", "zerix_section_study"):
            self.assertIn(read, allowed)
            self.assertNotIn(read + "_export", allowed)

    def test_independent_readers_and_revision_conflict(self):
        a = self.client.call("zerix_sample", {"name": "duct", "output": "پایه.zasm"})
        read = Zerix(self.folder, agent=AGENT, read_only=True)
        self.assertTrue(all(t["annotations"]["readOnlyHint"] for t in read.tools()))
        self.assertEqual(read.call("zerix_files")["files"][0]["name"], a["output"])
        before = (self.folder / a["output"]).read_bytes()
        request = {"input": a["output"], "output": "new.zasm", "expectedSha256": "0"*64,
                   "parts": [{"id": 2, "shape": {"height": 96}}]}
        with self.assertRaises(ZerixError):
            self.client.call("zerix_edit", request)
        request["expectedSha256"] = a["sha256"]
        blocked = subprocess.run([*self.command, "--read-only", "call", "zerix_edit"],
                                 input=json.dumps(request).encode(), capture_output=True, timeout=60)
        self.assertNotEqual(blocked.returncode, 0)
        self.assertFalse((self.folder / "new.zasm").exists())
        self.client.call("zerix_edit", request)
        with self.assertRaises(ZerixError):
            self.client.call("zerix_edit", request)
        self.assertEqual((self.folder / a["output"]).read_bytes(), before)
        change = read.call("zerix_compare", {"input": a["output"], "candidate": "new.zasm"})
        self.assertEqual([r["slot"] for r in change["changes"]], [2,3,12,13,14,15,16,17])

    def test_confined_inputs_and_outputs(self):
        original = self.folder.parent / "outside.zasm"
        shutil.copyfile(ROOT / "examples/stage.zasm", original)
        try:
            (self.folder / "alias.zasm").symlink_to(original)
        except OSError:
            pass
        for name in ("../outside.zasm", "alias.zasm", str(original), "..\\outside.zasm"):
            with self.assertRaises(ZerixError, msg=name):
                self.client.call("zerix_inspect", {"input": name})
        for name in ("../lost.zasm", "a/b.zasm", "a:b.zasm", "NUL.zasm", "COM1.ZASM",
                     " bad.zasm", "test.exe", ".secret.zasm", "path\\test.zasm"):
            with self.assertRaises(ZerixError, msg=name):
                self.client.call("zerix_sample", {"name":"stage", "output":name})
        self.assertFalse((self.folder.parent / "lost.zasm").exists())

    def test_job_reports_and_image(self):
        job = (ROOT / "examples/ai-job.json").read_bytes()
        p = subprocess.run([*self.command, "batch"], input=job, capture_output=True, timeout=120)
        result = json.loads(p.stdout)
        self.assertTrue(result["ok"], result.get("error"))
        rows = [s["result"] for s in result["steps"]]
        self.assertAlmostEqual(rows[1]["distanceMm"], 60)
        self.assertGreater(rows[3]["massChangeG"], 0)
        self.assertAlmostEqual(rows[2]["parts"][1]["originMm"][2], 20)
        report = json.loads((self.folder / "mass.json").read_bytes())
        self.assertAlmostEqual(report["massG"], rows[2]["massG"])
        self.assertEqual(report["inputSha256"], rows[2]["sha256"])
        image = self.client.call("zerix_image", {"input":"taller.png"})
        self.assertEqual(hashlib.sha256(base64.b64decode(image["data"])).hexdigest(), rows[-1]["sha256"])
        with (self.folder / "contacts.csv").open(encoding="utf-8-sig", newline="") as f:
            self.assertEqual(next(csv.DictReader(f))["State"], "Contact")

    def test_travel_report(self):
        shutil.copyfile(ROOT / "examples/stage.zasm", self.folder / "table.zasm")
        self.client.call("zerix_report", {"input":"table.zasm","report":"study","output":"motion.csv",
                                         "joint":6,"moving":6,"fixed":5})
        with (self.folder / "motion.csv").open(encoding="utf-8-sig", newline="") as f:
            rows = list(csv.DictReader(f))
        self.assertEqual(len(rows), 12)
        self.assertEqual(rows[-2]["State"], "Contact")
        self.assertAlmostEqual(float(rows[-1]["Overlap mm3"]),6961.37167,places=4)

    def test_provider_dispatch(self):
        z = Zerix(self.folder, agent=AGENT, only=["zerix_capabilities"])
        name = "zerix_capabilities"
        self.assertEqual(z.tools("responses")[0]["name"], name)
        self.assertEqual(z.tools("chat")[0]["function"]["name"], name)
        self.assertIn("input_schema", z.tools("anthropic")[0])
        self.assertEqual(z.tools("gemini")[0]["functionDeclarations"][0]["name"], name)
        a = z.dispatch("responses", {"type":"function_call","call_id":"01","name":name,"arguments":"{}"})
        b = z.dispatch("chat", {"type":"function","id":"02","function":{"name":name,"arguments":"{}"}})
        c = z.dispatch("anthropic", {"type":"tool_use","id":"03","name":name,"input":{}})
        d = z.dispatch("gemini", {"functionCall":{"id":"04","name":name,"args":{}}})
        for reply in (json.loads(a["output"]),json.loads(b["content"]),json.loads(c["content"]),
                      d["functionResponse"]["response"]):
            self.assertTrue(reply["ok"])
            self.assertEqual(reply["contract"], "zerix.tools/1")
        with self.assertRaises(ZerixError):
            z.call("zerix_design", {})

    def test_preflight_and_failure_boundaries(self):
        steps = [{"name":"zerix_part","arguments":{"output":"saved.zirex"}},
                 {"name":"zerix_part","arguments":{"output":"next.zirex","extra":True}}]
        def run():
            reply = subprocess.run([*self.command,"batch"], input=json.dumps({"steps":steps}).encode(),
                                   capture_output=True,timeout=60)
            self.assertNotEqual(reply.returncode,0)
            return json.loads(reply.stdout)
        self.assertFalse(run()["ok"])
        self.assertFalse((self.folder / "saved.zirex").exists())
        steps[1]["arguments"] = {"output":"saved.zirex"}
        self.assertEqual(run()["failedStep"],2)
        self.assertTrue((self.folder / "saved.zirex").exists())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path)
    AGENT = parser.parse_args().agent.resolve(strict=True)
    unittest.main(argv=[__file__],verbosity=2)
