"""Image and scene tool integration checks for an installed Zerix agent."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest


EXAMPLES = Path(__file__).resolve().parents[1] / "examples"


class AgentRender(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix views ")
        self.addCleanup(tmp.cleanup)
        self.workspace = Path(tmp.name)
        for name in ("duct.zasm", "plate.zirex", "duct.step"):
            shutil.copyfile(EXAMPLES / name, self.workspace / name)

    def call(self, operation, *, success=True, blender=False, **args):
        command = [AGENT, "--workspace", str(self.workspace)]
        if blender:
            if not BLENDER:
                self.skipTest("Pass --blender to run the studio tests.")
            command.extend(["--blender", BLENDER])
        command.extend(["call", "zerix_" + operation])
        proc = subprocess.run(command, input=json.dumps(args, ensure_ascii=False).encode(),
                              cwd=self.workspace, capture_output=True, timeout=330)
        result = json.loads(proc.stdout)
        self.assertEqual(proc.returncode == 0, success, (result, proc.stderr[:150]))
        self.assertIs(result["ok"], success)
        if not success:
            self.assertTrue(result["error"])
            return
        self.assertEqual(result["output"], args["output"])
        data = (self.workspace / result["output"]).read_bytes()
        self.assertEqual(result["bytes"], len(data))
        self.assertEqual(result["sha256"], hashlib.sha256(data).hexdigest())
        if args["output"].endswith(".png"):
            self.assertEqual(result["mimeType"], "image/png")
            self.assertEqual(data[:8], b"\x89PNG\r\n\x1a\n")
            self.assertEqual(data[-8:-4], b"IEND")
            self.assertEqual(struct.unpack_from(">II", data, 16), (args["width"], args["height"]))
        return data

    def test_native_section(self):
        full = dict(input="duct.zasm", camera="front", width=680, height=440, grid=False)
        image = self.call("viewport", **full, output="نمای کامل.png")
        cut = self.call("viewport", **full, output="cut.png", section="x", fraction=.6, flip=True)
        self.assertNotEqual(cut, image)
        self.assertEqual((self.workspace / "duct.zasm").read_bytes(), (EXAMPLES / "duct.zasm").read_bytes())
        self.call("viewport", **full, output="solo.png", isolate=2, highlight=2, dimensions=True)

    def test_part_and_step(self):
        self.call("viewport", input="plate.zirex", output="wire.png", wire=True, width=450,
                  height=600, camera="top", color="C48629", dimensions=True)
        self.call("viewport", input="duct.step", output="side.png", camera="right",
                  perspective=True, width=640, height=400)

    def test_failure_leaves_no_image(self):
        for bad in ({"camera": "invalid"}, {"width": 100000}, {"highlight": 94},
                    {"isolate": 2, "highlight": 3}, {"fraction": .5}, {"color": "#ffffff"}):
            self.call("viewport", input="duct.zasm", output="invalid.png", success=False, **bad)
        self.call("render", input="duct.zasm", output="invalid.png", success=False)
        self.assertFalse((self.workspace / "invalid.png").exists())
        self.call("render", input="duct.zasm", output="invalid.blend", success=False, blenderPath="ignored")
        self.assertFalse((self.workspace / "invalid.blend").exists())

    def test_transparent_studio(self):
        data = self.call("render", input="duct.zasm", output="مجرای شفاف.png", blender=True,
                         isolate=2, samples=2, camera="bottom", transparent=True, width=350, height=500)
        self.assertEqual(data[25], 6)  # PNG RGBA colour type.

    def test_reopen_scene(self):
        self.call("render", input="duct.zasm", output="rig.blend", blender=True,
                  camera="front", width=680, height=480, samples=3, explodeMm=5)
        check = """
import bpy
scene = bpy.context.scene
assert scene.camera and scene.camera.data.type == "ORTHO"
assert scene.cycles.samples == 3
assert (scene.render.resolution_x, scene.render.resolution_y) == (680, 480)
assert len([o for o in scene.objects if "zirex_index" in o]) == 17
"""
        subprocess.run([BLENDER, "--background", "--factory-startup", "--disable-autoexec",
                        "--python-exit-code", "1", self.workspace / "rig.blend", "--python-expr", check],
                       check=True, capture_output=True, timeout=120)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path)
    parser.add_argument("--blender", type=Path)
    args = parser.parse_args()
    AGENT = args.agent.resolve(strict=True)
    BLENDER = args.blender.resolve(strict=True) if args.blender else None
    unittest.main(argv=[__file__], verbosity=2)
