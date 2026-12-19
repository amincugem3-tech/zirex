"""GLB assembly transfer, scene round-trip and Cycles smoke test."""
import argparse
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

BLENDER = os.environ.get("BLENDER", "blender")
WORKER = Path(__file__).resolve().parents[1] / "services/blender/assembly.py"
FLAGS = ["--background", "--factory-startup", "--disable-autoexec", "--python-exit-code", "1"]


def linear(channel):
    n = channel / 255
    return n / 12.92 if n <= .04045 else ((n + .055) / 1.055) ** 2.4


def run(cmd, ok=True):
    process = subprocess.run(cmd, capture_output=True, timeout=180)
    if (process.returncode == 0) != ok:
        raise AssertionError((process.stdout + process.stderr).decode(errors="replace")[-2000:])
    return process.stdout


class SceneTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory(prefix="Zerix Scene ")
        cls.addClassCleanup(temp.cleanup)
        cls.folder = Path(temp.name)
        source = cls.folder / "سازه.zasm"
        cls.glb = cls.folder / "قطعه.glb"
        run([CLI, "assembly", "sample", "flange", source])
        spec = json.loads(source.read_text(encoding="utf-8"))
        cls.parts = spec["parts"]
        cls.parts[0]["name"] = cls.parts[1]["name"] = "فلنج A"
        source.write_text(json.dumps(spec, ensure_ascii=False), encoding="utf-8")
        cls.original = json.loads(run([CLI, "inspect", source]))["parts"]
        run([CLI, "convert", source, cls.glb])
        cls.blob = cls.glb.read_bytes()
        count = struct.unpack_from("<I", cls.blob, 12)[0]
        cls.model = json.loads(cls.blob[20:20+count])
        cls.binary = cls.blob[28+count:]

    def test_components(self):
        self.assertEqual(struct.unpack_from("<4sII", self.blob), (b"glTF", 2, len(self.blob)))
        self.assertEqual(len(self.model["nodes"]), len(self.parts))
        self.assertEqual(self.model["scenes"][0]["nodes"], list(range(len(self.parts))))
        for i, node in enumerate(self.model["nodes"]):
            self.assertEqual(node["name"], self.parts[i]["name"])
            self.assertEqual(node["extras"], {"zirex_name": node["name"], "zirex_index": i})
            primitive = self.model["meshes"][node["mesh"]]["primitives"][0]
            material = self.model["materials"][primitive["material"]]["pbrMetallicRoughness"]
            color = bytes.fromhex(self.parts[i]["rgb"])
            for c, value in zip(color, material["baseColorFactor"]):
                self.assertAlmostEqual(linear(c), value, places=6)
            positions = self.model["accessors"][primitive["attributes"]["POSITION"]]
            indices = self.model["accessors"][primitive["indices"]]
            index_data = self.model["bufferViews"][indices["bufferView"]]
            self.assertEqual(indices["componentType"], 5125)
            self.assertEqual(indices["count"] % 3, 0)
            for value, in struct.iter_unpack("<I", self.binary[index_data["byteOffset"]:][:index_data["byteLength"]]):
                self.assertLess(value, positions["count"])
            low = self.original[i]["lowMm"]
            high = self.original[i]["highMm"]
            offset = node.get("translation", [0, 0, 0])
            for j, (axis, sign) in enumerate(((0, 1), (2, 1), (1, -1))):
                midpoint = .5 * (low[axis]+high[axis])
                self.assertAlmostEqual(offset[j], midpoint*sign*.001, places=6)
                # The triangle mesh may be slightly smaller than the analytic OCCT bounds.
                measured = (positions["max"][j] - positions["min"][j])*1000
                self.assertTrue(math.isclose(measured, high[axis]-low[axis], abs_tol=.12))

    def export(self, source, target, ok=True):
        return run([BLENDER, *FLAGS, "--python", WORKER, "--", "--input", source,
                    "--output", target, "--samples", "2"], ok=ok)

    def test_blend(self):
        target = self.folder / "آزمون.blend"
        self.assertIn(b"ZIREX_OK", self.export(self.glb, target))
        # Open in a fresh process. Labels including duplicates survive via extras.
        check = """
import bpy, json, struct, sys
s = bpy.context.scene
blob = open(sys.argv[-1], "rb").read()
model = json.loads(blob[20:20+struct.unpack_from("<I",blob,12)[0]])
assert s.camera and len([o for o in s.objects if o.type=="LIGHT"])==3
parts = {o["zirex_index"]: o for o in s.objects if "zirex_index" in o}
assert len(parts)==len(model["nodes"])
for i,node in enumerate(model["nodes"]):
    o = parts[i]
    assert o["zirex_name"]==node["name"]
    assert o.type=="MESH" and len(o.data.polygons)>0
    x,y,z = node.get("translation",[0,0,0])
    assert max(abs(a-b) for a,b in zip(o.location,(x,-z,y)))<1e-6
    rgba = model["materials"][i]["pbrMetallicRoughness"]["baseColorFactor"]
    assert max(abs(a-b) for a,b in zip(o.active_material.diffuse_color,rgba))<1e-6
"""
        run([BLENDER, *FLAGS, target, "--python-expr", check, "--", self.glb])

    def test_png(self):
        target = self.folder / "studio.png"
        self.assertIn(b"ZIREX_OK", self.export(self.glb, target))
        image = target.read_bytes()
        self.assertTrue(image.startswith(b"\x89PNG\r\n\x1a\n"))
        self.assertEqual(struct.unpack_from(">II", image, 16), (1200, 900))
        self.assertGreater(len(image), 20_000)

    def test_truncation(self):
        source = self.folder / "broken.glb"
        source.write_bytes(self.blob[:-1])
        target = self.folder / "old.blend"
        target.write_bytes(b"untouched")
        self.export(source, target, ok=False)
        self.assertEqual(target.read_bytes(), b"untouched")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=["scene.py"], verbosity=2)
