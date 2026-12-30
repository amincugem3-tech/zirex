"""Add a five-second exploded view to a full scene from zerix_delta_export.

Only translation tracks are added. Mesh data and materials stay intact.
This optional example accepts a Zerix GLB with world Z up (stored as glTF Y).
"""
import argparse
import json
import math
from pathlib import Path
import struct


def chunk(tag, data):
    return struct.pack("<I4s", len(data), tag) + data


def animate(source, output, added_mm=24., removed_mm=33.):
    lifts = {"added": added_mm / 1000, "removed": removed_mm / 1000}
    if not all(math.isfinite(x) and 0 < x <= 1e5 for x in lifts.values()):
        raise ValueError("Choose positive, finite distances in mm.")
    data = source.read_bytes()
    if data[:12] != struct.pack("<4sII", b"glTF", 2, len(data)):
        raise ValueError("Expected a complete Zerix comparison GLB.")
    size, tag = struct.unpack_from("<I4s", data, 12)
    model = json.loads(data[20:20+size])
    length, kind = struct.unpack_from("<I4s", data, 20+size)
    payload = bytearray(data[28+size:])
    if (tag != b"JSON" or kind != b"BIN\0" or length != len(payload)
            or len(model["buffers"]) != 1 or "uri" in model["buffers"][0]
            or model.get("animations") or length % 4):
        raise ValueError("Use a static two-chunk GLB from Zerix.")
    nodes = model["nodes"]
    if (set(n.get("name") for n in nodes) != {"added", "removed", "common"}
            or len(nodes) != 3 or any("matrix" in n or "children" in n for n in nodes)):
        raise ValueError("Choose a full scene with all three material regions.")

    def floats(rows):
        cols = list(zip(*rows))
        start = len(payload)
        for row in rows:
            payload.extend(struct.pack("<" + "f" * len(cols), *row))
        view = {"buffer": 0, "byteOffset": start, "byteLength": len(payload) - start}
        model["bufferViews"].append(view)
        model["accessors"].append({
            "componentType": 5126, "bufferView": len(model["bufferViews"]) - 1,
            "count": len(rows), "type": "SCALAR" if len(cols) == 1 else "VEC3",
            "min": list(map(min, cols)), "max": list(map(max, cols))
        })
        return len(model["accessors"]) - 1

    def ease(frame):
        # Aligned -> lift -> hold -> return. Endpoint repeats at t = 5 seconds.
        t = min(1., max(0., (min(frame, 120-frame) - 11)/40))
        return t*t*(3-2*t)

    track = {"name": "Zerix - material changes", "channels": [], "samplers": []}
    time = floats([(i / 24.,) for i in range(121)])
    for index, node in enumerate(nodes):
        if node["name"] not in lifts:
            continue
        x, y, z = node.get("translation", [0., 0., 0.])
        poses = [(x, y + lifts[node["name"]] * ease(i), z) for i in range(121)]
        track["channels"].append({
            "sampler": len(track["samplers"]), "target": {"node": index, "path": "translation"}
        })
        track["samplers"].append({"input": time, "output": floats(poses), "interpolation": "LINEAR"})
    model["animations"] = [track]
    model["buffers"][0]["byteLength"] = len(payload)
    meta = json.dumps(model, separators=(",", ":"), allow_nan=False).encode()
    body = chunk(b"JSON", meta + b" "*(-len(meta) % 4)) + chunk(b"BIN\0", payload)
    with output.open("xb") as file:
        file.write(struct.pack("<4sII", b"glTF", 2, len(body)+12))
        file.write(body)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--added-mm", type=float, default=24.)
    parser.add_argument("--removed-mm", type=float, default=33.)
    args = parser.parse_args()
    animate(args.source, args.output, args.added_mm, args.removed_mm)
