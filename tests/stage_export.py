"""Check the actual exported geometry of the linear stage across transform tools."""
import itertools
import json
import math
import struct


class StageExportChecks:
    def mesh_points(self, filename):
        """Decode the static GLB exporter's Y-up metres as Z-up millimetres."""
        data = (self.root / filename).read_bytes()
        header, version, size, length, chunk_type = struct.unpack_from("<4sIII4s", data)
        self.assertEqual((header, version, size, chunk_type), (b"glTF", 2, len(data), b"JSON"))
        doc = json.loads(data[20:20+length])
        buf = memoryview(data)[28+length:]
        self.assertEqual(len(doc["nodes"]), 15)
        for node in doc["nodes"]:
            primitive = doc["meshes"][node["mesh"]]["primitives"][0]
            pos = doc["accessors"][primitive["attributes"]["POSITION"]]
            self.assertEqual((pos["type"], pos["componentType"]), ("VEC3", 5126))
            view = doc["bufferViews"][pos["bufferView"]]
            start = view.get("byteOffset", 0) + pos.get("byteOffset", 0)
            points = []
            for idx in range(pos["count"]):
                raw = struct.unpack_from("<fff", buf, start + idx*view.get("byteStride", 12))
                x, z, neg_y = [(v+t)*1000 for v, t in zip(raw, node["translation"])]
                points.append([x, -neg_y, z])
            yield points

    def compare_positions(self, expected, actual, component):
        # OCCT may enumerate the same face vertices in a different order on
        # another platform. Consume each expected vertex exactly once. Search
        # neighboring bins so that a rounding boundary cannot split a match.
        tolerance = 0.0001  # mm for this fixture
        def cell(point):
            return tuple(math.floor(v/tolerance) for v in point)

        bins = {}
        for point in expected:
            bins.setdefault(cell(point), []).append(point)
        offsets = list(itertools.product((0, -1, 1), repeat=3))
        for point in actual:
            x, y, z = cell(point)
            for dx, dy, dz in offsets:
                key = (x+dx, y+dy, z+dz)
                candidates = bins.get(key)
                if candidates:
                    match = min(candidates, key=lambda p: math.dist(p, point))
                    if math.dist(match, point) < tolerance:
                        candidates.remove(match)
                        if not candidates:
                            del bins[key]
                        break
            else:
                self.fail(f"Component {component} has an unexpected vertex at {point}")
        self.assertEqual(len(bins), 0, component)

    def verify_stage(self, before, after, name, transform):
        self.assertAlmostEqual(before["massG"], after["massG"], places=6)
        step = self.call("inspect", input=name+".step", read=True)
        self.assertTrue(step["geometryValid"])
        self.assertEqual(step["solids"], 15)
        self.assertTrue(math.isclose(step["volumeMm3"], sum(p["volumeMm3"] for p in before["parts"]),
                                     rel_tol=1e-8))
        self.call("convert", input="stage.zasm", output="original.glb")
        meshes = zip(self.mesh_points("original.glb"), self.mesh_points(name+".glb"))
        for index, (prior, current) in enumerate(meshes, 1):
            self.assertEqual(len(prior), len(current))
            self.assertTrue(prior)
            self.compare_positions([transform(index, point) for point in prior], current, index)
