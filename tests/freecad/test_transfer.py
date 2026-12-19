"""Integration with a separate FreeCADCmd 1.0+ installation."""

import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
MACRO = ROOT / "services/freecad/part.FCMacro"
CLI = os.environ.get("ZIREX_CLI", str(ROOT / "build/zerix-cli"))
FREECAD = os.environ.get("FREECAD_CMD", "FreeCADCmd.exe" if os.name == "nt" else "freecadcmd")


# Exercise a saved document in another process, with no transfer macro loaded.
REOPEN = """
import os
from pathlib import Path
import json
import FreeCAD as App
import Part

out = os.environ["ZIREX_OUTPUT"]
doc = App.openDocument(out)
try:
    shape = doc.Pocket if hasattr(doc, "Pocket") else doc.Corners if hasattr(doc, "Corners") else doc.Pad
    initial = shape.Shape.Volume
    visible = [obj.Name for obj in doc.Objects if obj.Visibility]
    doc.Dimensions.Thickness = doc.Dimensions.Thickness.Value * 1.2
    doc.recompute()
    data = {"before":initial, "after":shape.Shape.Volume,
            "valid":shape.Shape.isValid() and len(shape.Shape.Solids) == 1,
            "visible":visible, "tip":shape.Name}
    Path(out + ".check").write_text(json.dumps(data), encoding="utf-8")
finally:
    App.closeDocument(doc.Name)
"""


class Transfer(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory(prefix="zx freecad ")
        self.addCleanup(work.cleanup)
        self.folder = Path(work.name).resolve()
        self.source = self.folder / "inspect.json"
        self.output = self.folder / "part.FCStd"

    def cli(self, *args):
        return json.loads(subprocess.check_output([CLI, *args], timeout=30))

    def worker(self, macro):
        env = dict(os.environ, ZIREX_INPUT=str(self.source), ZIREX_OUTPUT=str(self.output))
        proc = subprocess.run(
            [FREECAD, "-u", str(self.folder / "user.cfg"), "-s", str(self.folder / "system.cfg"),
             str(macro)], env=env, stdin=subprocess.DEVNULL,
            capture_output=True, timeout=60, cwd=self.folder)
        return proc

    def transfer(self, data, ok=True):
        self.source.write_text(json.dumps(data), encoding="utf-8")
        proc = self.worker(MACRO)
        status = Path(str(self.output) + ".status.json")
        self.assertTrue(status.is_file(), proc.stderr)
        result = json.loads(status.read_text(encoding="utf-8"))
        self.assertEqual(result["ok"], ok, result)
        if ok:
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertAlmostEqual(result["volumeMm3"], data["volumeMm3"], places=6)
        else:
            self.assertTrue(result["error"])
        return result

    def validate(self, data):
        self.transfer(data)
        check = self.folder / "verify.FCMacro"
        check.write_text(REOPEN, encoding="utf-8")
        proc = self.worker(check)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        report = json.loads(Path(str(self.output) + ".check").read_text(encoding="utf-8"))
        self.assertTrue(report["valid"])
        self.assertEqual(report["visible"], [report["tip"]])
        self.assertAlmostEqual(report["before"], data["volumeMm3"], places=6)
        self.assertAlmostEqual(report["after"], data["volumeMm3"] * 1.2, places=6)

    def test_examples(self):
        for name in ("plate", "mount", "bushing"):
            with self.subTest(name=name):
                self.output = self.folder / (name + ".FCStd")
                self.validate(self.cli("inspect", ROOT / "examples" / (name + ".zirex")))

    def test_even_pattern(self):
        project = self.folder / "pattern.zirex"
        self.cli("create", project, "--holes", "4", "--fillet", "6", "--pitch", "18")
        self.validate(self.cli("inspect", project))

    def test_rejects_bad_volume_and_step(self):
        data = self.cli("inspect", ROOT / "examples/plate.zirex")
        data["volumeMm3"] *= 1.1
        self.transfer(data, False)
        self.assertFalse(self.output.exists())
        self.output = self.folder / "fromstep.FCStd"
        self.transfer(self.cli("inspect", ROOT / "examples/mount.step"), False)
        self.assertFalse(self.output.exists())

    def test_preserves_existing_file(self):
        self.output.write_bytes(b"existing")
        self.transfer(self.cli("inspect", ROOT / "examples/plate.zirex"), False)
        self.assertEqual(self.output.read_bytes(), b"existing")


if __name__ == "__main__":
    unittest.main()
