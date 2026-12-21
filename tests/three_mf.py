"""Read exported 3MF models with the 3MF Consortium's strict reader."""

import argparse
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest
import zipfile

import lib3mf


def run_cli(*args):
    result = subprocess.run([CLI, *args], capture_output=True, check=True, timeout=60)
    return json.loads(result.stdout)


def determinant(a, b, c):
    return (a[0] * (b[1] * c[2] - b[2] * c[1]) +
            a[1] * (b[2] * c[0] - b[0] * c[2]) +
            a[2] * (b[0] * c[1] - b[1] * c[0]))


class ThreeMFTests(unittest.TestCase):
    def check_model(self, path, source, holes, exact=False):
        with zipfile.ZipFile(path) as archive:
            self.assertIsNone(archive.testzip())
            self.assertCountEqual(archive.namelist(),
                                  ["[Content_Types].xml", "_rels/.rels", "3D/3dmodel.model"])
        wrapper = lib3mf.get_wrapper()
        model = wrapper.CreateModel()
        reader = model.QueryReader("3mf")
        reader.SetStrictModeActive(True)
        reader.ReadFromFile(str(path))
        self.assertEqual(reader.GetWarningCount(), 0)
        self.assertEqual(model.GetUnit(), lib3mf.ModelUnit.MilliMeter)
        self.assertEqual(model.GetBuildItems().Count(), 1)
        meshes = model.GetMeshObjects()
        self.assertTrue(meshes.MoveNext())
        mesh = meshes.GetCurrentMeshObject()
        self.assertFalse(meshes.MoveNext())
        self.assertTrue(mesh.IsManifoldAndOriented())

        points = [v.Coordinates[:] for v in mesh.GetVertices()]
        triangles = [t.Indices[:] for t in mesh.GetTriangleIndices()]
        # Closed, connected, orientable surface with one handle per through hole.
        self.assertEqual(len(points) - len(triangles) // 2, 2 - 2 * holes)
        for coords, expected in zip(zip(*points), source["sizeMm"]):
            self.assertAlmostEqual(max(coords) - min(coords), expected, delta=0.01)
        volume = math.fsum(determinant(*(points[i] for i in t)) for t in triangles) / 6
        expected = source["volumeMm3"]
        self.assertAlmostEqual(volume, expected, delta=1e-6 if exact else expected * .002)
        if exact:
            self.assertEqual((len(points), len(triangles)), (8, 12))

    def test_touching_assembly(self):
        with tempfile.TemporaryDirectory() as work:
            output = Path(work) / "table.3mf"
            run_cli("assembly", "sample", "stage", output)
            wrapper = lib3mf.get_wrapper()
            model = wrapper.CreateModel()
            reader = model.QueryReader("3mf")
            reader.SetStrictModeActive(True)
            reader.ReadFromFile(str(output))
            self.assertEqual(reader.GetWarningCount(), 0)
            self.assertEqual(model.GetBuildItems().Count(), 15)
            objects = model.GetMeshObjects()
            self.assertEqual(objects.Count(), 15)
            while objects.MoveNext():
                self.assertTrue(objects.GetCurrentMeshObject().IsManifoldAndOriented())

    def test_box(self):
        with tempfile.TemporaryDirectory() as work:
            part = Path(work) / "plate.3mf"
            self.check_model(part, run_cli("create", part), 0, exact=True)

    def test_central_bore(self):
        with tempfile.TemporaryDirectory() as work:
            part = Path(work) / "bushing.3mf"
            source = run_cli("create", part, "--profile", "cylinder", "--length", "40",
                             "--thickness", "16", "--holes", "1", "--diameter", "12")
            self.check_model(part, source, 1)

    def test_native_and_step(self):
        with tempfile.TemporaryDirectory() as work:
            for ext in ("zirex", "step"):
                with self.subTest(ext=ext):
                    original = Path(work) / f"part.{ext}"
                    target = Path(work) / f"mount {ext}.3mf"
                    run_cli("create", original, "--fillet", "6", "--holes", "3",
                            "--diameter", "9", "--pitch", "21")
                    source = run_cli("convert", original, target)["source"]
                    self.check_model(target, source, 3)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    CLI = parser.parse_args().executable.resolve(strict=True)
    unittest.main(argv=["three_mf.py"])
