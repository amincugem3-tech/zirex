"""Integration tests with the installed Blender command-line executable."""

import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

BLENDER = os.environ.get("BLENDER", "blender")
WORKER = Path(__file__).resolve().parents[2] / "services/blender/studio.py"
FLAGS = ["--background", "--factory-startup", "--disable-autoexec", "--python-exit-code", "1"]


def plate():
    """A watertight 80 x 50 x 10 mm Zirex plate with the lower corner at zero."""
    vertices = [(x, y, z) for z in (0, 10) for y in (0, 50) for x in (0, 80)]
    sides = [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4),
             (1, 3, 7, 5), (3, 2, 6, 7), (2, 0, 4, 6)]
    result = struct.pack("<80sI", b"Zirex test solid", 12)
    for a, b, c, d in sides:
        for i, j, k in [(a, b, c), (a, c, d)]:
            result += struct.pack("<12fH", 0, 0, 0, *vertices[i], *vertices[j], *vertices[k], 0)
    return result


class StudioTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="Zirex CAD ")
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)
        self.source = self.directory / "plate.stl"
        self.source.write_bytes(plate())

    def export(self, suffix, success=True):
        target = self.directory / ("قطعه آزمایشی" + suffix)
        args = [BLENDER, *FLAGS, "--python", str(WORKER), "--", "--input", str(self.source),
                "--output", str(target), "--color", "#2168AB"]
        result = subprocess.run(args, capture_output=True, timeout=180)
        diagnostic = (result.stdout + result.stderr).decode(errors="replace")[-3000:]
        if success:
            self.assertEqual(result.returncode, 0, diagnostic)
            self.assertIn("ZIREX_OK", diagnostic)
            self.assertGreater(target.stat().st_size, 200)
        else:
            self.assertNotEqual(result.returncode, 0, diagnostic)
            self.assertIn("ZIREX_ERROR", diagnostic)
        return target

    def test_blend_round_trip(self):
        output = self.export(".blend")
        verify = """
import bpy
scene = bpy.context.scene
assert scene.camera and scene.unit_settings.system == 'METRIC'
assert abs(scene.unit_settings.scale_length - 1) < 1e-6
part = bpy.data.objects['Zirex Part']
assert len(part.data.polygons) == 12
assert all(abs(a - b) < 1e-6 for a,b in zip(part.dimensions, (0.08,0.05,0.01)))
assert len([o for o in scene.objects if o.type == 'LIGHT']) == 3
assert part.active_material.diffuse_color[2] > part.active_material.diffuse_color[0]
"""
        result = subprocess.run([BLENDER, *FLAGS, str(output), "--python-expr", verify],
                                capture_output=True, timeout=90)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_glb_product_only(self):
        blob = self.export(".glb").read_bytes()
        self.assertEqual(struct.unpack_from("<4sII", blob), (b"glTF", 2, len(blob)))
        size, kind = struct.unpack_from("<I4s", blob, 12)
        self.assertEqual(kind, b"JSON")
        model = json.loads(blob[20:20+size])
        self.assertEqual(len(model["meshes"]), 1)
        self.assertNotIn("cameras", model)
        primitive = model["meshes"][0]["primitives"][0]
        acc = model["accessors"][primitive["attributes"]["POSITION"]]
        for lo, hi, length in zip(acc["min"], acc["max"], (0.08, 0.01, 0.05)):
            self.assertAlmostEqual(hi - lo, length, places=6)
        color = model["materials"][0]["pbrMetallicRoughness"]["baseColorFactor"]
        self.assertAlmostEqual(color[0], ((33/255 + .055) / 1.055)**2.4, places=5)

    def test_png_render(self):
        image = self.export(".png").read_bytes()
        self.assertTrue(image.startswith(b"\x89PNG\r\n\x1a\n"))
        self.assertEqual(struct.unpack_from(">II", image, 16), (1200, 900))
        self.assertGreater(len(image), 20_000)

    def test_bad_geometry_does_not_replace_existing_file(self):
        old = self.directory / "قطعه آزمایشی.glb"
        old.write_bytes(b"untouched")
        self.source.write_bytes(plate()[:-1])
        self.export(".glb", success=False)
        self.assertEqual(old.read_bytes(), b"untouched")


if __name__ == "__main__":
    unittest.main()
