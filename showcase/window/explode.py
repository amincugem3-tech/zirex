"""Add an axial disassembly and reassembly loop to the Zerix thermal fit example.

    python showcase/window/explode.py labs/window/example/after.glb Zerix-fit-motion.glb

The existing meshes, materials and assembly transforms are preserved. Distances
are for the exploded view only. They do not represent expansion or fit errors.
"""
import argparse
import json
from pathlib import Path
import struct

FPS = 24
LAST = 5 * FPS
# Signed travel (mm), first frame, last outward frame. At maximum travel the
# shaft clears the washer. The fasteners leave from below in circular order.
TRAVEL = {
    "Output shaft": (72, 3, 54),
    "Bronze thrust washer": (19, 14, 52),
    **{f"M8 fixing {i+1}": (-29, 10 + 3*i, 40 + 3*i) for i in range(6)},
}


def progress(frame, start, end):
    # Mirror the outward keys exactly. Frames 55 through 65 hold all eight
    # moving parts still. Speed and acceleration vanish at both ends.
    t = min(1., max(0., (min(frame, LAST-frame) - start) / (end-start)))
    return t**3 * (10 + t * (6*t - 15))


def chunk(tag, data):
    return struct.pack("<I4s", len(data), tag) + data


def explode(source, output):
    data = source.read_bytes()
    if len(data) < 28 or data[:12] != struct.pack("<4sII", b"glTF", 2, len(data)):
        raise ValueError("Expected a complete GLB 2.0 file.")
    size, tag = struct.unpack_from("<I4s", data, 12)
    if tag != b"JSON" or size % 4 or size + 28 > len(data):
        raise ValueError("Expected a padded GLB JSON chunk.")
    model = json.loads(data[20:20+size])
    length, kind = struct.unpack_from("<I4s", data, 20+size)
    payload = bytearray(data[28+size:])
    if (kind != b"BIN\0" or length != len(payload) or length % 4 or model.get("animations")
            or len(model["buffers"]) != 1 or "uri" in model["buffers"][0]
            or not 0 <= length - model["buffers"][0]["byteLength"] <= 3):
        raise ValueError("Choose a static, self-contained Zerix assembly GLB.")
    nodes = model["nodes"]
    if (len(nodes) != 9 or {n.get("name") for n in nodes} != set(TRAVEL) | {"Bearing housing"}
            or any("mesh" not in n or "children" in n or "matrix" in n for n in nodes)
            or sorted(model["scenes"][model.get("scene", 0)]["nodes"]) != list(range(9))):
        raise ValueError("Expected the nine separate parts of the Zerix shaft and housing example.")

    def floats(rows):
        offset = len(payload)
        layout = struct.Struct("<" + "f" * len(rows[0]))
        for row in rows:
            payload.extend(layout.pack(*row))
        # Measure the actual float32 values stored in the buffer.
        columns = list(zip(*layout.iter_unpack(payload[offset:])))
        model["bufferViews"].append({"buffer": 0, "byteOffset": offset, "byteLength": len(payload)-offset})
        model["accessors"].append({
            "componentType": 5126, "bufferView": len(model["bufferViews"])-1,
            "count": len(rows), "type": "SCALAR" if len(columns) == 1 else "VEC3",
            "min": list(map(min, columns)), "max": list(map(max, columns))
        })
        return len(model["accessors"])-1

    track = {"name": "Zerix - shaft and housing", "channels": [], "samplers": []}
    frames = range(LAST+1)
    times = floats([(i/FPS,) for i in frames])
    for index, node in enumerate(nodes):
        if node["name"] not in TRAVEL:
            continue
        travel, start, end = TRAVEL[node["name"]]
        x, y, z = node.get("translation", [0., 0., 0.])
        # Zerix Z maps to glTF Y. glTF translations are absolute in metres.
        poses = [(x, y + travel/1000 * progress(i, start, end), z) for i in frames]
        track["channels"].append({
            "sampler": len(track["samplers"]), "target": {"node": index, "path": "translation"}
        })
        track["samplers"].append({"input": times, "output": floats(poses), "interpolation": "LINEAR"})
    model["animations"] = [track]
    model["buffers"][0]["byteLength"] = len(payload)
    meta = json.dumps(model, separators=(",", ":"), allow_nan=False).encode()
    body = chunk(b"JSON", meta + b" " * (-len(meta) % 4)) + chunk(b"BIN\0", payload)
    with output.open("xb") as file:
        file.write(struct.pack("<4sII", b"glTF", 2, len(body)+12))
        file.write(body)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    explode(args.source, args.output)
