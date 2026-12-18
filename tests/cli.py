"""Public CLI checks, using a fresh temporary directory for each case.

Run with Python 3.9+ and no extra packages:
    python tests/cli.py path/to/zirex-cli
"""

import argparse
import json
import math
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path


SCHEMA = json.loads((Path(__file__).resolve().parents[1] /
                     "schemas/command-v1.schema.json").read_text(encoding="utf-8"))
PROPOSAL = SCHEMA["examples"][0]


class CommandLine(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zirex CLI ")
        self.addCleanup(tmp.cleanup)
        self.directory = Path(tmp.name)

    def cli(self, *args, data=b"", success=True):
        if isinstance(data, dict):
            data = json.dumps(data, ensure_ascii=False).encode("utf-8")
        run = subprocess.run(
            [CLI, *args], input=data, capture_output=True, timeout=60, cwd=self.directory
        )
        self.assertEqual(run.returncode, 0 if success else 1, (args, run.stdout, run.stderr))
        result = json.loads(run.stdout.decode("utf-8"))
        self.assertIs(result["ok"], success, (args, result))
        if not success:
            self.assertTrue(result["error"])
        return result

    def test_version_help_and_bad_arguments(self):
        self.assertEqual(self.cli("version")["protocol"], PROPOSAL["schema"])
        self.assertIn("propose", self.cli("--help")["usage"])
        for args in [(), ("bogus",), ("inspect", "missing.step"), ("create", "part.bad"),
                     ("create", "test.zirex", "--length"),
                     ("create", "test.zirex", "--thickness", "1", "--thickness", "3"),
                     ("create", "test.zirex", "--unit", "123"),
                     ("create", "test.zirex", "--holes", "1.5"),
                     ("create", "test.zirex", "--holes", "2", "--pitch", "8"),
                     ("create", "test.zirex", "--fillet", "25"),
                     ("create", "test.zirex", "--thickness", "NaN"),
                     ("create", "test.zirex", "--thickness", "0"),
                     ("create", "test.zirex", "--profile", "cylinder", "--width", "20")]:
            with self.subTest(args=args):
                self.cli(*args, success=False)
        self.assertEqual(list(self.directory.iterdir()), [])

    def check_preview(self, result):
        self.assertEqual(result["status"], "needs_review")
        self.assertIs(result["sourceChanged"], False)
        self.assertIs(result["geometryValid"], True)
        self.assertEqual(result["baseRevision"], 0)
        self.assertAlmostEqual(result["thicknessMm"], 12)
        self.assertAlmostEqual(result["percentChange"], 20)
        for key, value in [("before", 40000), ("after", 48000), ("delta", 8000)]:
            self.assertAlmostEqual(result["volumeMm3"][key], value)

    def test_project_review_and_step_roundtrip(self):
        model = "plate.zirex"
        self.cli("create", model)
        source = self.directory / model
        saved = source.read_bytes()
        plate = self.cli("inspect", model)
        self.assertEqual(plate["revision"], 0)
        self.assertIs(plate["editable"], True)
        self.assertEqual(plate["sizeMm"], [80, 50, 10])
        self.assertEqual(plate["faces"], 6)
        self.assertAlmostEqual(plate["areaMm2"], 10600)
        self.assertAlmostEqual(plate["volumeMm3"], 40000)
        for text in ["Set thickness to 12mm", "ضخامت را به ۱۲ میلی‌متر برسان"]:
            self.check_preview(self.cli("preview", model, text))
        for value, unit in [(12, "mm"), (1.2, "cm"), (0.012, "m"), (12 / 25.4, "in")]:
            proposal = dict(PROPOSAL, args=dict(PROPOSAL["args"], value=value, unit=unit))
            response = self.cli("propose", model, data=proposal)
            self.check_preview(response)
            self.assertEqual(response["id"], proposal["id"])
            self.assertEqual(response["doc"], "plate")
        self.cli("convert", model, "original.step")
        imported = self.cli("inspect", "original.step")
        self.assertFalse(imported["editable"])
        self.assertTrue(imported["geometryValid"])
        self.assertEqual(imported["solids"], 1)
        self.assertAlmostEqual(imported["volumeMm3"], 40000)
        for output in ["copy.zirex", "cut.dxf", "cut.svg"]:
            self.cli("convert", "original.step", output, success=False)
            self.assertFalse((self.directory / output).exists())
        self.cli("propose", "original.step", data=PROPOSAL, success=False)
        self.assertEqual(source.read_bytes(), saved)

    def test_invalid_requests_preserve_project(self):
        model = "plate.zirex"
        self.cli("create", model)
        source = self.directory / model
        original = source.read_bytes()
        args = PROPOSAL["args"]
        requests = [
            b"", b"[]", b"{", b'{"a":1}', b"x" * 4097,
            json.dumps(PROPOSAL).encode() + b" " * 4096,
            json.dumps(PROPOSAL).replace('"value": 12', '"value": 3, "value": 12').encode(),
            json.dumps(PROPOSAL).replace('"cmd-07"', '"other", "id": "cmd-07"').encode(),
            dict(PROPOSAL, schema="zenix.command/2"), dict(PROPOSAL, op="commit"),
            dict(PROPOSAL, command="approve"), dict(PROPOSAL, doc="other"),
            dict(PROPOSAL, doc="plate.zirex"), dict(PROPOSAL, baseRevision=-1),
            dict(PROPOSAL, baseRevision=0.5), dict(PROPOSAL, baseRevision=1),
            dict(PROPOSAL, baseRevision="0"), dict(PROPOSAL, baseRevision=False),
            dict(PROPOSAL, id=" "), dict(PROPOSAL, id=22), dict(PROPOSAL, id="a" * 129),
            dict(PROPOSAL, args=[]), dict(PROPOSAL, args=dict(args, unit="s")),
            dict(PROPOSAL, args=dict(args, path="Pad.2.length")),
            dict(PROPOSAL, args=dict(args, extra=True)),
            {k: v for k, v in PROPOSAL.items() if k != "op"},
        ]
        for value in [None, False, "12", 0, -1, 0.001, 10001, float("inf")]:
            requests.append(dict(PROPOSAL, args=dict(args, value=value)))
        for index, request in enumerate(requests):
            with self.subTest(index=index):
                self.cli("propose", model, data=request, success=False)
        self.cli("preview", model, "change thickness from 55 to 12", success=False)
        self.cli("create", model, "--thickness", "12", success=False)
        self.assertEqual(source.read_bytes(), original)
        self.assertEqual(list(self.directory.iterdir()), [source])

    def test_cylinder_exports_and_output_protection(self):
        name = "قطعه 1.test.zirex"
        self.cli("create", name, "--profile", "cylinder", "--length", "40",
                 "--holes", "1", "--diameter", "8")
        project = self.cli("inspect", name)
        self.assertAlmostEqual(project["volumeMm3"], math.pi * (20**2 - 4**2) * 10, places=5)
        self.assertEqual(project["part"]["profile"], "cylinder")
        proposal = dict(PROPOSAL, doc=Path(name).stem)
        self.assertEqual(self.cli("propose", name, data=proposal)["doc"], proposal["doc"])
        for ext in ["stl", "glb", "dxf", "svg", "stp", "zirex"]:
            target = self.directory / f"part copy.{ext}"
            self.cli("convert", name, target.name)
            content = target.read_bytes()
            self.assertGreater(len(content), 84)
            if ext == "stl":
                self.assertEqual(len(content), 84 + 50 * struct.unpack_from("<I", content, 80)[0])
            if ext == "glb":
                self.assertEqual(struct.unpack_from("<4sII", content), (b"glTF", 2, len(content)))
            if ext in ("stp", "zirex"):
                self.assertAlmostEqual(self.cli("inspect", target.name)["volumeMm3"],
                                       project["volumeMm3"], places=5)
            self.cli("convert", name, target.name, success=False)
            self.assertEqual(target.read_bytes(), content)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=["cli.py"], verbosity=2)
