"""Reproduce the geometry and cache comparison for the archived Linux demo meshes.

Usage: python -B tests/cache_comparison.py build/zerix-cli
Use the original OCCT 7.8 build. A change to tessellation can alter the vertex
buffers before the optimizer runs, invalidating a direct comparison.
"""
import argparse
from collections import deque
from pathlib import Path
import struct
import subprocess
import tempfile

from motion_glb import glb


def inspect(path):
    model, data = glb(path)

    def buffer(index):
        accessor = model["accessors"][index]
        view = model["bufferViews"][accessor["bufferView"]]
        start = view.get("byteOffset", 0)
        return data[start:start + view["byteLength"]]

    for mesh in model["meshes"]:
        primitive, = mesh["primitives"]
        index = primitive["indices"]
        if model["accessors"][index]["componentType"] != 5125:
            raise ValueError("Expected uint32 triangle indices")
        triangles = list(struct.iter_unpack("<III", buffer(index)))
        cache = deque(maxlen=16)
        misses = 0
        for triangle in triangles:
            for vertex in triangle:
                if vertex not in cache:
                    cache.append(vertex)
                    misses += 1
        # The exporter interleaves position and normal in this buffer view.
        yield buffer(primitive["attributes"]["POSITION"]), sorted(triangles), misses


def compare(cli, folder, name):
    examples = Path(__file__).resolve().parents[1] / "examples"
    revised = folder / (name + ".glb")
    subprocess.run([cli, "convert", examples / (name + ".zasm"), revised],
                   stdout=subprocess.DEVNULL, check=True, timeout=180)
    before, after = list(inspect(examples/revised.name)), list(inspect(revised))
    if len(before) != len(after):
        raise ValueError("Mesh count changed")
    for i, (old, new) in enumerate(zip(before, after)):
        if old[:2] != new[:2]:
            raise ValueError(f"{name} mesh {i} has different vertex or oriented triangle data")
        if new[2] > old[2]:
            raise ValueError(f"{name} mesh {i} has more simulated misses")
    print(name, sum(row[2] for row in before), "->", sum(row[2] for row in after))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cli", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as output:
        for example in ("stage", "drive", "bearing", "duct"):
            compare(args.cli.resolve(strict=True), Path(output), example)
